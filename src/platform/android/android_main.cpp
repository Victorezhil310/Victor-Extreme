#include <android_native_app_glue.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android/sensor.h>
#include <android/window.h>
#include <aaudio/AAudio.h>
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <jni.h>

#include "../../core/platform.hpp"
#include "../../core/audio_synth.hpp"
#include "../../render/renderer.hpp"
#include "../../game/game_world.hpp"

#include <chrono>
#include <cstring>
#include <string>
#include <vector>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VictorExtreme", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VictorExtreme", __VA_ARGS__)

namespace {

class AndroidPlatform : public vx::IPlatform {
public:
    explicit AndroidPlatform(android_app* app) : app_(app) {
        start_ = std::chrono::steady_clock::now();
        if (app_ && app_->activity && app_->activity->internalDataPath) {
            saveDir_ = app_->activity->internalDataPath;
        }
    }

    bool readAssetBytes(const std::string& relativePath, std::vector<uint8_t>& outBytes) override {
        if (!app_ || !app_->activity || !app_->activity->assetManager) return false;
        AAsset* asset = AAssetManager_open(app_->activity->assetManager, relativePath.c_str(), AASSET_MODE_BUFFER);
        if (!asset) return false;
        off_t len = AAsset_getLength(asset);
        if (len <= 0) { AAsset_close(asset); return false; }
        outBytes.resize(static_cast<size_t>(len));
        int readRes = AAsset_read(asset, outBytes.data(), static_cast<size_t>(len));
        AAsset_close(asset);
        return readRes == len;
    }

    std::string getWritableSaveDir() const override { return saveDir_; }

    void vibrateMs(int durationMs) override {
        if (!app_ || !app_->activity || durationMs <= 0) return;
        JNIEnv* env = nullptr;
        bool detach = false;
        if (app_->activity->vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
            if (app_->activity->vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
            detach = true;
        }
        jclass cls = env->GetObjectClass(app_->activity->clazz);
        if (cls) {
            jmethodID mid = env->GetMethodID(cls, "vibrateDevice", "(I)V");
            if (mid) env->CallVoidMethod(app_->activity->clazz, mid, static_cast<jint>(durationMs));
            env->DeleteLocalRef(cls);
        }
        if (detach) app_->activity->vm->DetachCurrentThread();
    }

    void requestExit() override {
        exitFlag_ = true;
        if (app_ && app_->activity) {
            JNIEnv* env = nullptr;
            bool detach = false;
            if (app_->activity->vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
                if (app_->activity->vm->AttachCurrentThread(&env, nullptr) == JNI_OK) detach = true;
            }
            if (env) {
                jclass cls = env->GetObjectClass(app_->activity->clazz);
                if (cls) {
                    jmethodID mid = env->GetMethodID(cls, "finishGame", "()V");
                    if (mid) env->CallVoidMethod(app_->activity->clazz, mid);
                    env->DeleteLocalRef(cls);
                }
            }
            if (detach) app_->activity->vm->DetachCurrentThread();
        }
    }

    bool exitRequested() const { return exitFlag_; }

    double nowSeconds() const override {
        auto dur = std::chrono::steady_clock::now() - start_;
        return std::chrono::duration<double>(dur).count();
    }

    void logInfo(const char* msg) const override { LOGI("%s", msg); }
    void logError(const char* msg) const override { LOGE("%s", msg); }

private:
    android_app* app_ = nullptr;
    std::string saveDir_;
    std::chrono::steady_clock::time_point start_;
    bool exitFlag_ = false;
};

struct AppContext {
    android_app* app = nullptr;
    AndroidPlatform* platform = nullptr;
    vx::Renderer renderer;
    vx::GameWorld world;
    bool worldInited = false;

    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    EGLConfig config = nullptr;
    int width = 1280;
    int height = 720;
    bool hasWindow = false;
    bool resumed = false;

    vx::InputState input{};

    // AAudio
    AAudioStream* audioStream = nullptr;

    // Accelerometer for Tilt steering
    ASensorManager* sensorMgr = nullptr;
    const ASensor* accelSensor = nullptr;
    ASensorEventQueue* sensorQueue = nullptr;
};

aaudio_data_callback_result_t aaudioCallback(AAudioStream* /*stream*/, void* userData, void* audioData, int32_t numFrames) {
    auto* ctx = static_cast<AppContext*>(userData);
    if (!ctx || !ctx->worldInited) {
        std::memset(audioData, 0, static_cast<size_t>(numFrames) * 2 * sizeof(float));
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    ctx->world.audio().mixInterleavedFloat(static_cast<float*>(audioData), numFrames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void startAudio(AppContext* ctx) {
    if (ctx->audioStream) return;
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) return;
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setSampleRate(builder, vx::AudioSynth::kSampleRate);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(builder, aaudioCallback, ctx);

    AAudioStream* stream = nullptr;
    if (AAudioStreamBuilder_openStream(builder, &stream) == AAUDIO_OK && stream) {
        if (AAudioStream_requestStart(stream) == AAUDIO_OK) {
            ctx->audioStream = stream;
        } else {
            AAudioStream_close(stream);
        }
    }
    AAudioStreamBuilder_delete(builder);
}

void stopAudio(AppContext* ctx) {
    if (ctx->audioStream) {
        AAudioStream_requestStop(ctx->audioStream);
        AAudioStream_close(ctx->audioStream);
        ctx->audioStream = nullptr;
    }
}

void initDisplay(AppContext* ctx) {
    if (!ctx->app->window) return;
    if (ctx->display == EGL_NO_DISPLAY) {
        ctx->display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        eglInitialize(ctx->display, nullptr, nullptr);
        const EGLint attribs[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
            EGL_DEPTH_SIZE, 24,
            EGL_NONE
        };
        EGLint numConfigs = 0;
        eglChooseConfig(ctx->display, attribs, &ctx->config, 1, &numConfigs);
        if (numConfigs == 0) {
            const EGLint fallback[] = {
                EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                EGL_DEPTH_SIZE, 16,
                EGL_NONE
            };
            eglChooseConfig(ctx->display, fallback, &ctx->config, 1, &numConfigs);
        }
    }

    if (ctx->context == EGL_NO_CONTEXT) {
        const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        ctx->context = eglCreateContext(ctx->display, ctx->config, EGL_NO_CONTEXT, ctxAttribs);
    }

    if (ctx->surface != EGL_NO_SURFACE) {
        eglMakeCurrent(ctx->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(ctx->display, ctx->surface);
        ctx->surface = EGL_NO_SURFACE;
    }

    ctx->surface = eglCreateWindowSurface(ctx->display, ctx->config, ctx->app->window, nullptr);
    eglMakeCurrent(ctx->display, ctx->surface, ctx->surface, ctx->context);
    eglSwapInterval(ctx->display, 1);

    eglQuerySurface(ctx->display, ctx->surface, EGL_WIDTH, &ctx->width);
    eglQuerySurface(ctx->display, ctx->surface, EGL_HEIGHT, &ctx->height);
    ctx->hasWindow = true;

    if (!ctx->worldInited) {
        if (ctx->renderer.init(ctx->platform, ctx->width, ctx->height)) {
            ctx->world.init(ctx->platform, &ctx->renderer);
            ctx->worldInited = true;
            LOGI("VICTOR EXTREME initialized at %dx%d", ctx->width, ctx->height);
        } else {
            LOGE("Renderer init failed!");
        }
    } else {
        ctx->renderer.resize(ctx->width, ctx->height);
    }
}

void termDisplay(AppContext* ctx) {
    if (ctx->display != EGL_NO_DISPLAY) {
        eglMakeCurrent(ctx->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (ctx->surface != EGL_NO_SURFACE) {
            eglDestroySurface(ctx->display, ctx->surface);
            ctx->surface = EGL_NO_SURFACE;
        }
    }
    ctx->hasWindow = false;
}

void handleCmd(android_app* app, int32_t cmd) {
    auto* ctx = static_cast<AppContext*>(app->userData);
    if (!ctx) return;

    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        LOGI("APP_CMD_INIT_WINDOW");
        initDisplay(ctx);
        break;
    case APP_CMD_TERM_WINDOW:
        LOGI("APP_CMD_TERM_WINDOW");
        termDisplay(ctx);
        break;
    case APP_CMD_WINDOW_RESIZED:
        if (ctx->display != EGL_NO_DISPLAY && ctx->surface != EGL_NO_SURFACE) {
            eglQuerySurface(ctx->display, ctx->surface, EGL_WIDTH, &ctx->width);
            eglQuerySurface(ctx->display, ctx->surface, EGL_HEIGHT, &ctx->height);
            if (ctx->worldInited) ctx->renderer.resize(ctx->width, ctx->height);
        }
        break;
    case APP_CMD_RESUME:
        LOGI("APP_CMD_RESUME");
        ctx->resumed = true;
        startAudio(ctx);
        if (ctx->sensorQueue && ctx->accelSensor) {
            ASensorEventQueue_enableSensor(ctx->sensorQueue, ctx->accelSensor);
            ASensorEventQueue_setEventRate(ctx->sensorQueue, ctx->accelSensor, 16666);
        }
        break;
    case APP_CMD_PAUSE:
        LOGI("APP_CMD_PAUSE");
        ctx->resumed = false;
        if (ctx->worldInited) {
            if (ctx->world.screen() == vx::GameScreen::Playing) {
                ctx->world.togglePause();
            }
            vx::SaveSystem::save(ctx->platform->getWritableSaveDir(), ctx->world.saveData());
        }
        stopAudio(ctx);
        if (ctx->sensorQueue && ctx->accelSensor) {
            ASensorEventQueue_disableSensor(ctx->sensorQueue, ctx->accelSensor);
        }
        break;
    case APP_CMD_SAVE_STATE:
        if (ctx->worldInited) ctx->world.shutdown();
        break;
    default:
        break;
    }
}

int32_t handleInput(android_app* app, AInputEvent* event) {
    auto* ctx = static_cast<AppContext*>(app->userData);
    if (!ctx) return 0;

    int32_t type = AInputEvent_getType(event);
    if (type == AINPUT_EVENT_TYPE_MOTION) {
        int32_t action = AMotionEvent_getAction(event);
        int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
        int32_t ptrIdx = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
        size_t count = AMotionEvent_getPointerCount(event);

        if ((masked == AMOTION_EVENT_ACTION_DOWN || masked == AMOTION_EVENT_ACTION_POINTER_DOWN) &&
            ptrIdx >= 0 && static_cast<size_t>(ptrIdx) < count &&
            ctx->input.pendingTapCount < vx::InputState::kMaxTouches) {
            ctx->input.pendingTaps[ctx->input.pendingTapCount++] = {
                AMotionEvent_getX(event, static_cast<size_t>(ptrIdx)),
                AMotionEvent_getY(event, static_cast<size_t>(ptrIdx))
            };
        }

        // Rebuild active touches cleanly from current pointer snapshot
        for (int i = 0; i < vx::InputState::kMaxTouches; ++i) ctx->input.touches[i].down = false;

        int slot = 0;
        for (size_t i = 0; i < count && slot < vx::InputState::kMaxTouches; ++i) {
            bool isReleased = (masked == AMOTION_EVENT_ACTION_UP || masked == AMOTION_EVENT_ACTION_CANCEL ||
                               (masked == AMOTION_EVENT_ACTION_POINTER_UP && static_cast<int32_t>(i) == ptrIdx));
            if (isReleased) continue;
            ctx->input.touches[slot].id = AMotionEvent_getPointerId(event, i);
            ctx->input.touches[slot].x = AMotionEvent_getX(event, i);
            ctx->input.touches[slot].y = AMotionEvent_getY(event, i);
            ctx->input.touches[slot].down = true;
            ++slot;
        }
        return 1;
    }

    if (type == AINPUT_EVENT_TYPE_KEY) {
        int32_t code = AKeyEvent_getKeyCode(event);
        int32_t act = AKeyEvent_getAction(event);
        bool down = (act == AKEY_EVENT_ACTION_DOWN);
        if (code == AKEYCODE_BACK) {
            ctx->input.keyBackPressed = down;
            return 1;
        }
        if (code == AKEYCODE_DPAD_LEFT || code == AKEYCODE_A) { ctx->input.keyLeft = down; return 1; }
        if (code == AKEYCODE_DPAD_RIGHT || code == AKEYCODE_D) { ctx->input.keyRight = down; return 1; }
        if (code == AKEYCODE_SPACE) { ctx->input.keySpace = down; return 1; }
    }
    return 0;
}

} // namespace

void android_main(struct android_app* state) {
    AppContext ctx;
    ctx.app = state;
    AndroidPlatform platform(state);
    ctx.platform = &platform;

    state->userData = &ctx;
    state->onAppCmd = handleCmd;
    state->onInputEvent = handleInput;

    ctx.sensorMgr = ASensorManager_getInstanceForPackage("com.victorextreme.racer");
    if (ctx.sensorMgr) {
        ctx.accelSensor = ASensorManager_getDefaultSensor(ctx.sensorMgr, ASENSOR_TYPE_ACCELEROMETER);
        if (ctx.accelSensor) {
            ctx.sensorQueue = ASensorManager_createEventQueue(ctx.sensorMgr, state->looper, LOOPER_ID_USER, nullptr, nullptr);
        }
    }

    double prevT = platform.nowSeconds();
    while (!platform.exitRequested()) {
        int ident = 0;
        int events = 0;
        android_poll_source* source = nullptr;
        int timeoutMs = (ctx.hasWindow && ctx.resumed) ? 0 : -1;
        int pollGuard = 0;
        while ((ident = ALooper_pollOnce(timeoutMs, nullptr, &events, reinterpret_cast<void**>(&source))) >= 0) {
            if (source) source->process(state, source);
            if (ident == LOOPER_ID_USER && ctx.sensorQueue) {
                ASensorEvent ev;
                while (ASensorEventQueue_getEvents(ctx.sensorQueue, &ev, 1) > 0) {
                    if (ev.type == ASENSOR_TYPE_ACCELEROMETER) {
                        // Landscape orientation: acceleration.y corresponds to left/right tilt
                        ctx.input.tiltSteer = vx::clamp(ev.acceleration.y / 4.2f, -1.2f, 1.2f);
                    }
                }
            }
            if (state->destroyRequested) goto cleanup;
            timeoutMs = 0;
            if (++pollGuard >= 32) break;
        }

        if (ctx.sensorQueue) {
            ASensorEvent ev;
            while (ASensorEventQueue_getEvents(ctx.sensorQueue, &ev, 1) > 0) {
                if (ev.type == ASENSOR_TYPE_ACCELEROMETER) {
                    ctx.input.tiltSteer = vx::clamp(ev.acceleration.y / 4.2f, -1.2f, 1.2f);
                }
            }
        }

        double nowT = platform.nowSeconds();
        float dt = static_cast<float>(nowT - prevT);
        prevT = nowT;

        if (ctx.hasWindow && ctx.worldInited) {
            if (ctx.width > 0 && ctx.height > 0) {
                int cw = 0, ch = 0;
                eglQuerySurface(ctx.display, ctx.surface, EGL_WIDTH, &cw);
                eglQuerySurface(ctx.display, ctx.surface, EGL_HEIGHT, &ch);
                if (cw != ctx.width || ch != ctx.height) {
                    ctx.width = cw;
                    ctx.height = ch;
                    ctx.renderer.resize(cw, ch);
                }
            }
            ctx.world.stepAndRender(dt, ctx.input);
            ctx.input.pendingTapCount = 0;
            EGLBoolean swapped = eglSwapBuffers(ctx.display, ctx.surface);
            static bool loggedFirstFrame = false;
            if (!loggedFirstFrame) {
                loggedFirstFrame = true;
                LOGI("First frame rendered (%dx%d), glErr=0x%x, swap=%d, renderer=%s",
                     ctx.width, ctx.height, glGetError(), swapped,
                     reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
            }
        }
    }

cleanup:
    stopAudio(&ctx);
    if (ctx.sensorMgr && ctx.sensorQueue) ASensorManager_destroyEventQueue(ctx.sensorMgr, ctx.sensorQueue);
    if (ctx.worldInited) ctx.world.shutdown();
    ctx.renderer.shutdown();
    termDisplay(&ctx);
    if (ctx.display != EGL_NO_DISPLAY) {
        if (ctx.context != EGL_NO_CONTEXT) eglDestroyContext(ctx.display, ctx.context);
        eglTerminate(ctx.display);
    }
}
