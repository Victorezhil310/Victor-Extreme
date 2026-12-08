#include "save_system.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <vector>

namespace vx {

namespace {
#pragma pack(push, 1)
struct DiskRecord {
    uint32_t magic;
    uint32_t version;
    int64_t highestScore;
    float bestDistanceKm;
    float bestRaceTimeSec;
    int64_t walletCoins;
    int64_t walletGems;
    uint8_t soundEnabled;
    uint8_t musicEnabled;
    uint8_t vibrationEnabled;
    uint8_t reserved;
    int32_t graphicsQuality;
    int32_t steeringMode;
    float steeringSensitivity;
    uint32_t crc32;
};
#pragma pack(pop)

bool tryReadFile(const std::string& path, SaveData& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    DiskRecord rec{};
    in.read(reinterpret_cast<char*>(&rec), sizeof(rec));
    if (!in || in.gcount() != sizeof(rec)) return false;
    if (rec.magic != SaveData::kMagic || rec.version != SaveData::kVersion) return false;

    uint32_t expected = SaveSystem::computeCrc32(reinterpret_cast<const uint8_t*>(&rec), sizeof(DiskRecord) - sizeof(uint32_t));
    if (rec.crc32 != expected) return false;

    out.highestScore = std::max<int64_t>(0, rec.highestScore);
    out.bestDistanceKm = std::max(0.0f, rec.bestDistanceKm);
    out.bestRaceTimeSec = std::max(0.0f, rec.bestRaceTimeSec);
    out.walletCoins = std::max<int64_t>(0, rec.walletCoins);
    out.walletGems = std::max<int64_t>(0, rec.walletGems);
    out.soundEnabled = rec.soundEnabled != 0;
    out.musicEnabled = rec.musicEnabled != 0;
    out.vibrationEnabled = rec.vibrationEnabled != 0;
    out.graphicsQuality = std::clamp(rec.graphicsQuality, 0, 3);
    out.steeringMode = std::clamp(rec.steeringMode, 0, 2);
    out.steeringSensitivity = std::clamp(rec.steeringSensitivity, 0.5f, 2.0f);
    return true;
}

bool writeFileAtomic(const std::string& path, const DiskRecord& rec) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.write(reinterpret_cast<const char*>(&rec), sizeof(rec));
        out.flush();
        if (!out.good()) return false;
    }
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}
} // namespace

uint32_t SaveSystem::computeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (crc & 1u) ? 0xFFFFFFFFu : 0u;
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

bool SaveSystem::load(const std::string& dir, SaveData& outData) {
    outData = SaveData{};
    if (dir.empty()) return false;
    const std::string primary = dir + "/victor_extreme_save.dat";
    const std::string backup = dir + "/victor_extreme_save.dat.bak";
    if (tryReadFile(primary, outData)) return true;
    if (tryReadFile(backup, outData)) {
        save(dir, outData); // self-heal corrupted primary from valid backup
        return true;
    }
    return false;
}

bool SaveSystem::save(const std::string& dir, const SaveData& data) {
    if (dir.empty()) return false;
    DiskRecord rec{};
    rec.magic = SaveData::kMagic;
    rec.version = SaveData::kVersion;
    rec.highestScore = std::max<int64_t>(0, data.highestScore);
    rec.bestDistanceKm = std::max(0.0f, data.bestDistanceKm);
    rec.bestRaceTimeSec = std::max(0.0f, data.bestRaceTimeSec);
    rec.walletCoins = std::max<int64_t>(0, data.walletCoins);
    rec.walletGems = std::max<int64_t>(0, data.walletGems);
    rec.soundEnabled = data.soundEnabled ? 1 : 0;
    rec.musicEnabled = data.musicEnabled ? 1 : 0;
    rec.vibrationEnabled = data.vibrationEnabled ? 1 : 0;
    rec.graphicsQuality = std::clamp(data.graphicsQuality, 0, 3);
    rec.steeringMode = std::clamp(data.steeringMode, 0, 2);
    rec.steeringSensitivity = std::clamp(data.steeringSensitivity, 0.5f, 2.0f);
    rec.crc32 = computeCrc32(reinterpret_cast<const uint8_t*>(&rec), sizeof(DiskRecord) - sizeof(uint32_t));

    const std::string primary = dir + "/victor_extreme_save.dat";
    const std::string backup = dir + "/victor_extreme_save.dat.bak";
    bool ok1 = writeFileAtomic(primary, rec);
    bool ok2 = writeFileAtomic(backup, rec);
    return ok1 || ok2;
}

} // namespace vx
