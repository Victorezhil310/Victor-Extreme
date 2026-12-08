#include "../src/core/math.hpp"
#include "../src/core/save_system.hpp"
#include "../src/core/audio_synth.hpp"
#include "../src/game/game_world.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

#define VX_CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__, __LINE__, #cond); std::exit(1); } } while (0)

namespace {

class HeadlessTestPlatform : public vx::IPlatform {
public:
    explicit HeadlessTestPlatform(std::string dir) : saveDir_(std::move(dir)) {
        std::filesystem::create_directories(saveDir_);
    }
    bool readAssetBytes(const std::string&, std::vector<uint8_t>&) override { return false; }
    std::string getWritableSaveDir() const override { return saveDir_; }
    void vibrateMs(int) override {}
    void requestExit() override {}
    double nowSeconds() const override { return 0.0; }
    void logInfo(const char*) const override {}
    void logError(const char*) const override {}
private:
    std::string saveDir_;
};

void testSaveSystemPersistenceAndBackup() {
    const std::string tmpDir = "test_save_tmp";
    std::filesystem::remove_all(tmpDir);
    std::filesystem::create_directories(tmpDir);

    vx::SaveData s1{};
    s1.highestScore = 12650;
    s1.bestDistanceKm = 4.82f;
    s1.bestRaceTimeSec = 142.5f;
    s1.walletCoins = 2340;
    s1.walletGems = 45;
    s1.soundEnabled = false;
    s1.musicEnabled = true;
    s1.vibrationEnabled = false;
    s1.graphicsQuality = 3;
    s1.steeringMode = 2;
    s1.steeringSensitivity = 1.65f;

    VX_CHECK(vx::SaveSystem::save(tmpDir, s1));

    vx::SaveData loaded{};
    VX_CHECK(vx::SaveSystem::load(tmpDir, loaded));
    VX_CHECK(loaded.highestScore == 12650);
    VX_CHECK(loaded.walletCoins == 2340);
    VX_CHECK(loaded.walletGems == 45);
    VX_CHECK(loaded.soundEnabled == false);
    VX_CHECK(loaded.musicEnabled == true);
    VX_CHECK(loaded.vibrationEnabled == false);
    VX_CHECK(loaded.graphicsQuality == 3);
    VX_CHECK(loaded.steeringMode == 2);
    VX_CHECK(std::abs(loaded.steeringSensitivity - 1.65f) < 0.001f);

    // Corrupt primary save file -> verify automatic self-heal from .bak
    {
        std::ofstream corrupt(tmpDir + "/victor_extreme_save.dat", std::ios::binary | std::ios::trunc);
        corrupt << "CORRUPT_BYTES_TEST";
    }
    vx::SaveData healed{};
    VX_CHECK(vx::SaveSystem::load(tmpDir, healed));
    VX_CHECK(healed.highestScore == 12650);
    std::filesystem::remove_all(tmpDir);
    std::printf("  [PASS] SaveSystem persistence, CRC32 & backup self-heal\n");
}

void testAudioSynthFiniteOutput() {
    vx::AudioSynth synth;
    synth.setSettings(true, true);
    vx::AudioTelemetry tel{};
    tel.playing = true;
    tel.speedKmh = 185.0f;
    tel.nitroActive = true;
    tel.chopperProximity = 0.8f;
    synth.updateTelemetry(tel);
    synth.playCannon();
    synth.playExplosion(1.0f);
    synth.playCoin();
    synth.playGem();

    float buf[1024]{};
    synth.mixInterleavedFloat(buf, 512);
    float energy = 0.0f;
    for (float v : buf) {
        VX_CHECK(std::isfinite(v));
        VX_CHECK(v >= -1.0f && v <= 1.0f);
        energy += v * v;
    }
    VX_CHECK(energy > 0.01f);
    std::printf("  [PASS] AudioSynth stereo mixing, clipping bounds & multi-voice mix\n");
}

void testGameplayProgressionPauseAndRestart() {
    const std::string tmpDir = "test_world_tmp";
    std::filesystem::remove_all(tmpDir);
    HeadlessTestPlatform plat(tmpDir);

    vx::GameWorld world;
    VX_CHECK(world.init(&plat, nullptr));
    VX_CHECK(world.screen() == vx::GameScreen::MainMenu);

    world.startNewRace();
    VX_CHECK(world.screen() == vx::GameScreen::Playing);

    vx::InputState inp{};
    // Simulate 11 seconds (660 fixed steps @ 60Hz)
    for (int i = 0; i < 660; ++i) {
        if (i == 60) inp.keyNitro = true; else inp.keyNitro = false;
        if (i > 120 && i < 180) inp.keyLeft = true; else inp.keyLeft = false;
        world.simulateFixedStep(1.0f / 60.0f, inp);
    }

    VX_CHECK(world.raceTimeSec() > 10.9f && world.raceTimeSec() < 11.1f);
    VX_CHECK(world.fiveSecTier() == 2); // 0..5s tier 0, 5..10s tier 1, 10..15s tier 2
    VX_CHECK(world.scoreMultiplier() > 1.25f);
    VX_CHECK(world.currentScore() > 200);
    VX_CHECK(world.highestScore() >= world.currentScore());
    VX_CHECK(world.distanceKm() > 0.25f);
    VX_CHECK(world.currentSpeedKmh() > 110.0f);

    // Pause freeze verification
    int64_t scoreBeforePause = world.currentScore();
    float timeBeforePause = world.raceTimeSec();
    float zBeforePause = world.playerZ();
    world.togglePause();
    VX_CHECK(world.screen() == vx::GameScreen::Paused);
    for (int i = 0; i < 120; ++i) {
        world.simulateFixedStep(1.0f / 60.0f, inp);
    }
    VX_CHECK(world.currentScore() == scoreBeforePause);
    VX_CHECK(world.raceTimeSec() == timeBeforePause);
    VX_CHECK(world.playerZ() == zBeforePause);

    // Resume + Restart preserves highest score while resetting current score & timer
    int64_t bestRecorded = world.highestScore();
    world.startNewRace();
    VX_CHECK(world.screen() == vx::GameScreen::Playing);
    VX_CHECK(world.currentScore() == 0);
    VX_CHECK(world.raceTimeSec() == 0.0f);
    VX_CHECK(world.highestScore() == bestRecorded);

    world.shutdown();
    std::filesystem::remove_all(tmpDir);
    std::printf("  [PASS] Gameplay physics, 5s progression, pause freeze & restart high-score retention\n");
}

void testVariableFpsDeterminism() {
    // Verify 30Hz, 60Hz, and 120Hz render cadences produce consistent fixed-step results
    auto runAtHz = [](int hz) -> float {
        const std::string dir = "test_fps_tmp";
        std::filesystem::remove_all(dir);
        HeadlessTestPlatform plat(dir);
        vx::GameWorld w;
        w.init(&plat, nullptr);
        w.startNewRace();
        vx::InputState inp{};
        int totalFrames = hz * 4;
        float dt = 1.0f / static_cast<float>(hz);
        for (int f = 0; f < totalFrames; ++f) {
            w.stepAndRender(dt, inp);
        }
        float dist = w.distanceKm();
        w.shutdown();
        std::filesystem::remove_all(dir);
        return dist;
    };

    float d30 = runAtHz(30);
    float d60 = runAtHz(60);
    float d120 = runAtHz(120);
    VX_CHECK(std::abs(d30 - d60) < 0.01f);
    VX_CHECK(std::abs(d60 - d120) < 0.01f);
    std::printf("  [PASS] 30/60/120 Hz fixed-timestep parity (dist=%.4f km)\n", d60);
}

} // namespace

int main() {
    std::printf("Running VICTOR EXTREME Unit & Simulation Tests...\n");
    testSaveSystemPersistenceAndBackup();
    testAudioSynthFiniteOutput();
    testGameplayProgressionPauseAndRestart();
    testVariableFpsDeterminism();
    std::printf("ALL UNIT TESTS PASSED!\n");
    return 0;
}
