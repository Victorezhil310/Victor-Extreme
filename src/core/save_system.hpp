#pragma once

#include "platform.hpp"
#include <cstdint>
#include <string>

namespace vx {

enum class GraphicsQuality : int32_t {
    Low = 0,
    Medium = 1,
    High = 2,
    Ultra = 3,
};

enum class SteeringMode : int32_t {
    Buttons = 0,
    Swipe = 1,
    Tilt = 2,
};

struct SaveData {
    static constexpr uint32_t kMagic = 0x56585331u; // "VXS1"
    static constexpr uint32_t kVersion = 1u;

    int64_t highestScore = 0;
    float bestDistanceKm = 0.0f;
    float bestRaceTimeSec = 0.0f;
    int64_t walletCoins = 0;
    int64_t walletGems = 0;

    bool soundEnabled = true;
    bool musicEnabled = true;
    bool vibrationEnabled = true;
    int32_t graphicsQuality = static_cast<int32_t>(GraphicsQuality::High);
    int32_t steeringMode = static_cast<int32_t>(SteeringMode::Buttons);
    float steeringSensitivity = 1.0f;
};

class SaveSystem {
public:
    static bool load(const std::string& dir, SaveData& outData);
    static bool save(const std::string& dir, const SaveData& data);
    static uint32_t computeCrc32(const uint8_t* data, size_t len);
};

} // namespace vx
