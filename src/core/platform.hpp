#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace vx {

struct TouchPoint {
    int32_t id = -1;
    float x = 0.0f;
    float y = 0.0f;
    bool down = false;
};

struct TapPoint {
    float x = 0.0f;
    float y = 0.0f;
};

struct InputState {
    static constexpr int kMaxTouches = 8;
    TouchPoint touches[kMaxTouches]{};
    TapPoint pendingTaps[kMaxTouches]{};
    int pendingTapCount = 0;
    bool keyLeft = false;
    bool keyRight = false;
    bool keyUp = false;
    bool keyDown = false;
    bool keySpace = false;
    bool keyFire = false;
    bool keyNitro = false;
    bool keyPausePressed = false;
    bool keyBackPressed = false;
    float tiltSteer = 0.0f; // [-1, 1] from accelerometer
};

class IPlatform {
public:
    virtual ~IPlatform() = default;
    virtual bool readAssetBytes(const std::string& relativePath, std::vector<uint8_t>& outBytes) = 0;
    virtual std::string getWritableSaveDir() const = 0;
    virtual void vibrateMs(int durationMs) = 0;
    virtual void requestExit() = 0;
    virtual double nowSeconds() const = 0;
    virtual void logInfo(const char* msg) const = 0;
    virtual void logError(const char* msg) const = 0;
};

} // namespace vx
