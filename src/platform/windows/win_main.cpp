#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <GL/gl.h>

#include "../../core/platform.hpp"
#include "../../core/audio_synth.hpp"
#include "../../render/renderer.hpp"
#include "../../game/game_world.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "winmm.lib")

// WGL OpenGL 3.3 Core Context creation constants
#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB  0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
using PFNWGLCREATECONTEXTATTRIBSARBPROC = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
using PFNWGLSWAPINTERVALEXTPROC = BOOL(WINAPI*)(int);

namespace {

class WinPlatform : public vx::IPlatform {
public:
    WinPlatform() {
        char exeBuf[MAX_PATH]{};
        GetModuleFileNameA(nullptr, exeBuf, MAX_PATH);
        std::filesystem::path exeDir = std::filesystem::path(exeBuf).parent_path();
        // Locate assets/ folder relative to working dir or exe (supports running directly from releases/)
        if (std::filesystem::exists("assets")) {
            assetRoot_ = std::filesystem::absolute("assets").string();
        } else if (std::filesystem::exists(exeDir / "assets")) {
            assetRoot_ = (exeDir / "assets").string();
        } else if (std::filesystem::exists(exeDir.parent_path() / "assets")) {
            assetRoot_ = (exeDir.parent_path() / "assets").string();
        } else if (std::filesystem::exists(exeDir.parent_path().parent_path() / "assets")) {
            assetRoot_ = (exeDir.parent_path().parent_path() / "assets").string();
        } else {
            assetRoot_ = "assets";
        }
        saveDir_ = (std::filesystem::path(assetRoot_).parent_path() / "save_win").string();
        std::filesystem::create_directories(saveDir_);
        start_ = std::chrono::steady_clock::now();
    }

    bool readAssetBytes(const std::string& relativePath, std::vector<uint8_t>& outBytes) override {
        std::filesystem::path p = std::filesystem::path(assetRoot_) / relativePath;
        std::ifstream f(p, std::ios::binary | std::ios::ate);
        if (!f.is_open()) return false;
        std::streamsize sz = f.tellg();
        if (sz < 0) return false;
        f.seekg(0, std::ios::beg);
        outBytes.resize(static_cast<size_t>(sz));
        return static_cast<bool>(f.read(reinterpret_cast<char*>(outBytes.data()), sz));
    }

    std::string getWritableSaveDir() const override { return saveDir_; }
    void vibrateMs(int /*durationMs*/) override {}
    void requestExit() override { exitFlag_ = true; }
    bool exitRequested() const { return exitFlag_; }

    double nowSeconds() const override {
        auto dur = std::chrono::steady_clock::now() - start_;
        return std::chrono::duration<double>(dur).count();
    }

    void logInfo(const char* msg) const override { std::fprintf(stdout, "[INFO] %s\n", msg); }
    void logError(const char* msg) const override { std::fprintf(stderr, "[ERROR] %s\n", msg); }

private:
    std::string assetRoot_;
    std::string saveDir_;
    std::chrono::steady_clock::time_point start_;
    bool exitFlag_ = false;
};

struct WinAudioPlayer {
    HWAVEOUT hWaveOut = nullptr;
    std::atomic<bool> running{false};
    std::thread thread;
    vx::AudioSynth* synth = nullptr;

    void start(vx::AudioSynth* s) {
        synth = s;
        WAVEFORMATEX wf{};
        wf.wFormatTag = WAVE_FORMAT_PCM;
        wf.nChannels = 2;
        wf.nSamplesPerSec = vx::AudioSynth::kSampleRate;
        wf.wBitsPerSample = 16;
        wf.nBlockAlign = 4;
        wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;
        if (waveOutOpen(&hWaveOut, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            return;
        }
        running = true;
        thread = std::thread([this]() {
            constexpr int kBufFrames = 512;
            constexpr int kNumBufs = 3;
            std::vector<int16_t> buffers[kNumBufs];
            WAVEHDR hdrs[kNumBufs]{};
            for (int i = 0; i < kNumBufs; ++i) {
                buffers[i].resize(kBufFrames * 2, 0);
                hdrs[i].lpData = reinterpret_cast<LPSTR>(buffers[i].data());
                hdrs[i].dwBufferLength = static_cast<DWORD>(buffers[i].size() * sizeof(int16_t));
                waveOutPrepareHeader(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
                synth->mixInterleavedInt16(buffers[i].data(), kBufFrames);
                waveOutWrite(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
            }
            while (running) {
                bool fed = false;
                for (int i = 0; i < kNumBufs; ++i) {
                    if (hdrs[i].dwFlags & WHDR_DONE) {
                        synth->mixInterleavedInt16(buffers[i].data(), kBufFrames);
                        waveOutWrite(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
                        fed = true;
                    }
                }
                if (!fed) Sleep(4);
            }
            waveOutReset(hWaveOut);
            for (int i = 0; i < kNumBufs; ++i) {
                waveOutUnprepareHeader(hWaveOut, &hdrs[i], sizeof(WAVEHDR));
            }
            waveOutClose(hWaveOut);
        });
    }

    void stop() {
        running = false;
        if (thread.joinable()) thread.join();
    }
};

// Save current OpenGL backbuffer as TGA (zero dependencies, viewable directly or converted by Python!)
void captureTga(const std::string& path, int w, int h) {
    std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    // Swap RGB -> BGR for TGA
    for (size_t i = 0; i < rgb.size(); i += 3) {
        std::swap(rgb[i], rgb[i + 2]);
    }
    uint8_t hdr[18]{};
    hdr[2] = 2; // uncompressed true-color
    hdr[12] = static_cast<uint8_t>(w & 0xFF);
    hdr[13] = static_cast<uint8_t>((w >> 8) & 0xFF);
    hdr[14] = static_cast<uint8_t>(h & 0xFF);
    hdr[15] = static_cast<uint8_t>((h >> 8) & 0xFF);
    hdr[16] = 24;
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(hdr), 18);
    out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
}

int gWinW = 1280;
int gWinH = 720;
bool gMouseDown = false;
float gMouseX = 0.0f;
float gMouseY = 0.0f;
bool gResized = false;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        gWinW = LOWORD(lp);
        gWinH = HIWORD(lp);
        gResized = true;
        return 0;
    case WM_LBUTTONDOWN:
        gMouseDown = true;
        gMouseX = static_cast<float>(static_cast<short>(LOWORD(lp)));
        gMouseY = static_cast<float>(static_cast<short>(HIWORD(lp)));
        SetCapture(hwnd);
        return 0;
    case WM_MOUSEMOVE:
        if (gMouseDown) {
            gMouseX = static_cast<float>(static_cast<short>(LOWORD(lp)));
            gMouseY = static_cast<float>(static_cast<short>(HIWORD(lp)));
        }
        return 0;
    case WM_LBUTTONUP:
        gMouseDown = false;
        gMouseX = static_cast<float>(static_cast<short>(LOWORD(lp)));
        gMouseY = static_cast<float>(static_cast<short>(HIWORD(lp)));
        ReleaseCapture();
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

} // namespace

int main(int argc, char** argv) {
    int smokeFrames = 0;
    std::string perfCsvPath;
    std::string shotDir;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--smoke-frames") == 0 && i + 1 < argc) {
            smokeFrames = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--perf-csv") == 0 && i + 1 < argc) {
            perfCsvPath = argv[++i];
        } else if (std::strcmp(argv[i], "--shots") == 0 && i + 1 < argc) {
            shotDir = argv[++i];
        }
    }

    SetProcessDPIAware();
    HINSTANCE hInst = GetModuleHandleA(nullptr);
    WNDCLASSA wc{};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "VictorExtremeWnd";
    RegisterClassA(&wc);

    RECT rc{0, 0, gWinW, gWinH};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "VICTOR EXTREME v1.0",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, hInst, nullptr);

    HDC hdc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(hdc, &pfd);
    SetPixelFormat(hdc, pf, &pfd);

    HGLRC tempCtx = wglCreateContext(hdc);
    wglMakeCurrent(hdc, tempCtx);
    auto wglCreateContextAttribsARB = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(
        wglGetProcAddress("wglCreateContextAttribsARB"));
    HGLRC glCtx = tempCtx;
    if (wglCreateContextAttribsARB) {
        int attribs[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
            WGL_CONTEXT_MINOR_VERSION_ARB, 3,
            WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
            0
        };
        HGLRC core = wglCreateContextAttribsARB(hdc, nullptr, attribs);
        if (core) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(tempCtx);
            wglMakeCurrent(hdc, core);
            glCtx = core;
        }
    }

    auto wglSwapIntervalEXT = reinterpret_cast<PFNWGLSWAPINTERVALEXTPROC>(wglGetProcAddress("wglSwapIntervalEXT"));
    if (wglSwapIntervalEXT) {
        wglSwapIntervalEXT(smokeFrames > 0 ? 0 : 1); // uncapped benchmark during smoke run, VSync during interactive play
    }

    WinPlatform platform;
    vx::Renderer renderer;
    if (!renderer.init(&platform, gWinW, gWinH)) {
        platform.logError("Renderer init failed");
        return 1;
    }

    vx::GameWorld world;
    world.init(&platform, &renderer);

    WinAudioPlayer audioPlayer;
    if (smokeFrames == 0) {
        audioPlayer.start(&world.audio());
    }

    std::ofstream perfCsv;
    if (!perfCsvPath.empty()) {
        perfCsv.open(perfCsvPath, std::ios::trunc);
        perfCsv << "frame,frame_ms,cpu_ms\n";
    }
    if (!shotDir.empty()) {
        std::filesystem::create_directories(shotDir);
    }

    double prevT = platform.nowSeconds();
    int frameIdx = 0;
    MSG msg{};
    bool running = true;

    while (running && !platform.exitRequested()) {
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { running = false; break; }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!running) break;

        if (gResized) {
            renderer.resize(gWinW, gWinH);
            gResized = false;
        }

        double nowT = platform.nowSeconds();
        float dt = static_cast<float>(nowT - prevT);
        prevT = nowT;
        if (smokeFrames > 0) dt = 1.0f / 60.0f;

        vx::InputState inp{};
        inp.touches[0] = {0, gMouseX, gMouseY, gMouseDown};
        inp.keyLeft = (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0 || (GetAsyncKeyState('A') & 0x8000) != 0;
        inp.keyRight = (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0 || (GetAsyncKeyState('D') & 0x8000) != 0;
        inp.keyUp = (GetAsyncKeyState(VK_UP) & 0x8000) != 0 || (GetAsyncKeyState('W') & 0x8000) != 0;
        inp.keyDown = (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0 || (GetAsyncKeyState('S') & 0x8000) != 0;
        inp.keySpace = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
        inp.keyFire = (GetAsyncKeyState('F') & 0x8000) != 0 || (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        inp.keyNitro = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        inp.keyPausePressed = (GetAsyncKeyState('P') & 0x8000) != 0;
        inp.keyBackPressed = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;

        // Scripted automated gameplay smoke test actions
        if (smokeFrames > 0) {
            if (frameIdx == 35 && !shotDir.empty()) captureTga(shotDir + "/01_main_menu.tga", gWinW, gWinH);
            if (frameIdx == 45) world.startNewRace();
            if (frameIdx >= 60 && frameIdx <= 180) {
                inp.keyFire = (frameIdx % 12 < 4);
                if (frameIdx == 80) inp.keyNitro = true;
                if (frameIdx > 100 && frameIdx < 130) inp.keyLeft = true;
                if (frameIdx >= 130 && frameIdx < 165) inp.keyRight = true;
            }
            if (frameIdx == 170 && !shotDir.empty()) captureTga(shotDir + "/02_gameplay_combat.tga", gWinW, gWinH);
            if (frameIdx == 360) inp.keyNitro = true;
            if (frameIdx == 420 && !shotDir.empty()) captureTga(shotDir + "/03_gameplay_sunset.tga", gWinW, gWinH);
            if (frameIdx == 440) world.togglePause();
            if (frameIdx == 450 && !shotDir.empty()) captureTga(shotDir + "/04_pause_menu.tga", gWinW, gWinH);
            if (frameIdx == 460) world.togglePause();
        }

        double workStart = platform.nowSeconds();
        world.stepAndRender(dt, inp);
        SwapBuffers(hdc);
        double workEnd = platform.nowSeconds();

        if (perfCsv.is_open()) {
            double ms = (workEnd - workStart) * 1000.0;
            perfCsv << frameIdx << "," << ms << "," << ms << "\n";
        }

        ++frameIdx;
        if (smokeFrames > 0 && frameIdx >= smokeFrames) break;
    }

    audioPlayer.stop();
    world.shutdown();
    renderer.shutdown();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(glCtx);
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    return 0;
}
