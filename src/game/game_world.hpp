#pragma once

#include "../core/audio_synth.hpp"
#include "../core/math.hpp"
#include "../core/platform.hpp"
#include "../core/save_system.hpp"
#include "../render/renderer.hpp"
#include <array>
#include <string>
#include <vector>

namespace vx {

enum class GameScreen {
    MainMenu,
    Playing,
    Paused,
    GameOver,
    Settings,
    About,
};

enum class VehicleKind : uint8_t {
    Sedan,
    Police,
    ArmoredSuv,
    CargoTruck,
    Crate,
};

struct TrafficEntity {
    bool active = false;
    VehicleKind kind = VehicleKind::Sedan;
    int lane = 0;
    float x = 0.0f;
    float z = 0.0f;
    float speed = 20.0f; // m/s forward (-Z)
    float hp = 40.0f;
    float maxHp = 40.0f;
    float wheelAngle = 0.0f;
    Vec4 color{0.8f, 0.8f, 0.85f, 1.0f};
    bool nearMissAwarded = false;
    bool passedAwarded = false;
    float hitFlash = 0.0f;
};

struct Collectible {
    bool active = false;
    bool isGem = false;
    float x = 0.0f;
    float y = 0.8f;
    float z = 0.0f;
    float spin = 0.0f;
};

struct Projectile {
    bool active = false;
    bool fromChopper = false;
    Vec3 pos;
    Vec3 vel;
    float life = 0.0f;
};

struct ChopperState {
    bool active = true;
    Vec3 pos{6.0f, 13.5f, -45.0f};
    float targetX = 0.0f;
    float swoopY = 13.5f;
    float rotorSpin = 0.0f;
    float hp = 120.0f;
    float maxHp = 120.0f;
    float attackTimer = 4.0f;
    float lockTimer = 0.0f;
    int targetLane = 1;
    bool locking = false;
    bool firingBurst = false;
    float burstTimer = 0.0f;
    int burstShots = 0;
    float respawnTimer = 0.0f;
};

struct RoadChunk {
    float zCenter = 0.0f;
    uint32_t seed = 1;
    bool hasFerris = false;
    bool hasShop = false;
    bool hasTallBldg = false;
    bool hasSailboat = false;
    float bldgHeightScale = 1.0f;
    float ferrisSideOffset = 0.0f;
};

struct FloatingToast {
    std::string text;
    Vec4 color{1.0f, 0.88f, 0.25f, 1.0f};
    float life = 0.0f;
    float maxLife = 1.2f;
};

class GameWorld {
public:
    static constexpr int kNumLanes = 4;
    static constexpr float kLaneX[4] = {-5.25f, -1.75f, 1.75f, 5.25f};
    static constexpr float kChunkLength = 30.0f;
    static constexpr int kNumChunks = 18; // 540m visible road

    bool init(IPlatform* platform, Renderer* renderer);
    void shutdown();

    void stepAndRender(float frameDt, const InputState& input);

    GameScreen screen() const { return screen_; }
    bool shouldExit() const { return exitRequested_; }
    const SaveData& saveData() const { return save_; }
    AudioSynth& audio() { return audio_; }

    // Public state queries for automated tests & telemetry
    int64_t currentScore() const { return score_; }
    int64_t highestScore() const { return save_.highestScore; }
    float currentSpeedKmh() const { return playerSpeedMs_ * 3.6f; }
    float raceTimeSec() const { return raceTime_; }
    float distanceKm() const { return distanceMeters_ * 0.001f; }
    int fiveSecTier() const { return fiveSecTier_; }
    float scoreMultiplier() const { return scoreMult_; }
    float playerX() const { return playerX_; }
    float playerZ() const { return playerZ_; }
    int hullHearts() const { return clamp(static_cast<int>(std::ceil(health_ / 20.0f)), 0, 5); }

    void startNewRace();
    void togglePause();
    void setScreen(GameScreen s);
    void simulateFixedStep(float dt, const InputState& input); // exposed for deterministic unit tests

private:
    void resetWorldState();
    void updateEnvironment(float dt);
    void updatePlayer(float dt, const InputState& input);
    void updateChunks();
    void updateTraffic(float dt);
    void updateChopper(float dt);
    void updateProjectiles(float dt);
    void updateCollectibles(float dt);
    void updateParticles(float dt);
    void spawnExplosion(const Vec3& pos, float scale, bool big);
    void firePlayerWeapons();
    void activateNitro();
    void applyPlayerDamage(float dmg, const Vec3& hitPos);
    void triggerGameOver();

    void renderWorld();
    void renderHudAndMenus(const InputState& input);
    void processUiInput(const InputState& input);

    void addToast(const std::string& text, const Vec4& color);
    bool hitTest(float px, float py, float x, float y, float w, float h) const;

    IPlatform* platform_ = nullptr;
    Renderer* renderer_ = nullptr;
    AudioSynth audio_;
    SaveData save_{};
    Rng rng_{0x56453130u};

    GameScreen screen_ = GameScreen::MainMenu;
    GameScreen settingsReturnScreen_ = GameScreen::MainMenu;
    bool exitRequested_ = false;

    // Player state
    float playerX_ = 1.75f;
    float playerZ_ = 0.0f;
    float playerVelX_ = 0.0f;
    float playerSpeedMs_ = 32.0f; // 115 km/h initial
    float playerRoll_ = 0.0f;
    float playerPitch_ = 0.0f;
    float playerSteerVisual_ = 0.0f;
    float playerWheelRot_ = 0.0f;
    float suspPhase_ = 0.0f;
    float health_ = 100.0f;
    float invulnTimer_ = 0.0f;
    float nitro_ = 100.0f;
    float nitroActiveTimer_ = 0.0f;
    float fireCooldown_ = 0.0f;
    float gunRecoil_ = 0.0f;
    bool braking_ = false;
    float cameraShake_ = 0.0f;
    float crashSlowMoTimer_ = 0.0f;

    // Scoring & progression
    double scoreAccum_ = 0.0;
    int64_t score_ = 0;
    int64_t bonusScore_ = 0;
    float distanceMeters_ = 0.0f;
    float raceTime_ = 0.0f;
    int fiveSecTier_ = 0;
    float scoreMult_ = 1.0f;
    int runCoins_ = 0;
    int runGems_ = 0;
    int comboCount_ = 0;
    float comboTimer_ = 0.0f;
    bool newHighScoreThisRun_ = false;

    // World & entities
    float worldTime_ = 0.0f;
    float sunsetCycle_ = 0.15f;
    float ferrisSpin_ = 0.0f;
    std::array<RoadChunk, kNumChunks> chunks_{};
    std::vector<TrafficEntity> traffic_;
    std::vector<Collectible> collectibles_;
    std::vector<Projectile> projectiles_;
    std::vector<Particle> particles_;
    std::vector<FloatingToast> toasts_;
    ChopperState chopper_;
    float nextTrafficSpawnZ_ = -85.0f;
    float nextCollectibleZ_ = -45.0f;

    // Touch / pointer tracking for buttons & swipe
    bool prevTouchDown_[InputState::kMaxTouches]{};
    bool prevKeyPause_ = false;
    bool prevKeyBack_ = false;
    bool prevKeySpace_ = false;
    int swipeTouchId_ = -1;
    float swipeLastX_ = 0.0f;
    float swipeSteerInput_ = 0.0f;
    bool touchLeftHeld_ = false;
    bool touchRightHeld_ = false;
    bool touchBrakeHeld_ = false;
    bool touchFireHeld_ = false;
    bool touchNitroTriggered_ = false;

    double fixedAccum_ = 0.0;
};

} // namespace vx
