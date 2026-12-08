#include "game_world.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vx {

namespace {
const Vec4 kTrafficPalette[6] = {
    {0.84f, 0.86f, 0.90f, 1.0f}, // Pearl silver
    {0.16f, 0.24f, 0.42f, 1.0f}, // Deep slate blue
    {0.78f, 0.22f, 0.16f, 1.0f}, // Sport ruby
    {0.24f, 0.26f, 0.30f, 1.0f}, // Graphite
    {0.72f, 0.56f, 0.28f, 1.0f}, // Champagne bronze
    {0.92f, 0.92f, 0.94f, 1.0f}, // Metallic white
};
} // namespace

bool GameWorld::init(IPlatform* platform, Renderer* renderer) {
    platform_ = platform;
    renderer_ = renderer;

    SaveSystem::load(platform_ ? platform_->getWritableSaveDir() : "", save_);
    if (renderer_) {
        renderer_->setQuality(save_.graphicsQuality);
    }
    audio_.setSettings(save_.soundEnabled, save_.musicEnabled);

    traffic_.resize(24);
    collectibles_.resize(48);
    projectiles_.resize(64);
    particles_.reserve(2048);

    // Preload all meshes so gameplay has zero runtime disk hitches
    if (renderer_) {
        const char* preload[] = {
            "player_body", "player_wheel", "player_gun",
            "sedan_car", "police_car", "armored_suv", "cargo_truck", "traffic_wheel",
            "chopper_body", "chopper_main_rotor", "chopper_tail_rotor",
            "palm_tree", "street_lamp", "ferris_base", "ferris_rim",
            "crate", "coin", "gem", "building_tall", "boardwalk_shop",
            "sailboat", "beach_umbrella", "mountain_ridge", "coastal_barrier"
        };
        for (const char* m : preload) renderer_->getMesh(m);
    }

    resetWorldState();
    screen_ = GameScreen::MainMenu;
    return true;
}

void GameWorld::shutdown() {
    if (platform_) {
        SaveSystem::save(platform_->getWritableSaveDir(), save_);
    }
}

void GameWorld::resetWorldState() {
    playerX_ = 1.75f;
    playerZ_ = 0.0f;
    playerVelX_ = 0.0f;
    playerSpeedMs_ = 32.0f; // 115 km/h
    playerRoll_ = 0.0f;
    playerPitch_ = 0.0f;
    playerSteerVisual_ = 0.0f;
    playerWheelRot_ = 0.0f;
    suspPhase_ = 0.0f;
    health_ = 100.0f;
    invulnTimer_ = 0.0f;
    nitro_ = 100.0f;
    nitroActiveTimer_ = 0.0f;
    fireCooldown_ = 0.0f;
    gunRecoil_ = 0.0f;
    braking_ = false;
    cameraShake_ = 0.0f;
    crashSlowMoTimer_ = 0.0f;

    scoreAccum_ = 0.0;
    score_ = 0;
    bonusScore_ = 0;
    distanceMeters_ = 0.0f;
    raceTime_ = 0.0f;
    fiveSecTier_ = 0;
    scoreMult_ = 1.0f;
    runCoins_ = 0;
    runGems_ = 0;
    comboCount_ = 0;
    comboTimer_ = 0.0f;
    newHighScoreThisRun_ = false;

    for (auto& t : traffic_) t.active = false;
    for (auto& c : collectibles_) c.active = false;
    for (auto& p : projectiles_) p.active = false;
    particles_.clear();
    toasts_.clear();

    chopper_ = ChopperState{};
    chopper_.pos = {6.0f, 13.5f, -55.0f};
    chopper_.attackTimer = 4.5f;

    nextTrafficSpawnZ_ = -85.0f;
    nextCollectibleZ_ = -42.0f;
    sunsetCycle_ = 0.18f;

    for (int i = 0; i < kNumChunks; ++i) {
        chunks_[i].zCenter = (1 - i) * kChunkLength; // starts +30m behind player -> -480m ahead
        chunks_[i].seed = static_cast<uint32_t>(i * 7919 + 131);
        chunks_[i].hasFerris = (i == 6 || i == 15);
        chunks_[i].hasShop = (i % 2 == 0);
        chunks_[i].hasTallBldg = (i % 2 == 1 || i % 3 == 0);
        chunks_[i].hasSailboat = (i % 3 == 1);
        chunks_[i].bldgHeightScale = 0.85f + (chunks_[i].seed % 5) * 0.16f;
        chunks_[i].ferrisSideOffset = 34.0f;
    }
}

void GameWorld::startNewRace() {
    resetWorldState();
    screen_ = GameScreen::Playing;
    audio_.playClick();
    addToast("RACE STARTED! DODGE & BLAST!", {1.0f, 0.85f, 0.25f, 1.0f});
}

void GameWorld::togglePause() {
    if (screen_ == GameScreen::Playing) {
        screen_ = GameScreen::Paused;
        audio_.playClick();
    } else if (screen_ == GameScreen::Paused) {
        screen_ = GameScreen::Playing;
        audio_.playClick();
    }
}

void GameWorld::setScreen(GameScreen s) {
    screen_ = s;
}

void GameWorld::addToast(const std::string& text, const Vec4& color) {
    FloatingToast t;
    t.text = text;
    t.color = color;
    t.life = 1.35f;
    t.maxLife = 1.35f;
    if (toasts_.size() >= 4) toasts_.erase(toasts_.begin());
    toasts_.push_back(std::move(t));
}

void GameWorld::stepAndRender(float frameDt, const InputState& input) {
    float clampedDt = clamp(frameDt, 0.0f, 0.05f);

    // Handle hardware Back / Pause key edges
    if (input.keyPausePressed && !prevKeyPause_) {
        if (screen_ == GameScreen::Playing || screen_ == GameScreen::Paused) togglePause();
    }
    if (input.keyBackPressed && !prevKeyBack_) {
        if (screen_ == GameScreen::Playing) screen_ = GameScreen::Paused;
        else if (screen_ == GameScreen::Paused) screen_ = GameScreen::Playing;
        else if (screen_ == GameScreen::Settings) screen_ = settingsReturnScreen_;
        else if (screen_ == GameScreen::About) screen_ = GameScreen::MainMenu;
        else if (screen_ == GameScreen::GameOver) screen_ = GameScreen::MainMenu;
    }
    prevKeyPause_ = input.keyPausePressed;
    prevKeyBack_ = input.keyBackPressed;

    processUiInput(input);

    constexpr float kFixedDt = 1.0f / 60.0f;
    fixedAccum_ += clampedDt;
    int subSteps = 0;
    while (fixedAccum_ >= kFixedDt && subSteps < 4) {
        simulateFixedStep(kFixedDt, input);
        fixedAccum_ -= kFixedDt;
        ++subSteps;
    }

    // Update live audio state
    AudioTelemetry tel{};
    tel.speedKmh = currentSpeedKmh();
    tel.lateralSteer = playerSteerVisual_;
    tel.nitroActive = (nitroActiveTimer_ > 0.0f);
    tel.braking = braking_;
    tel.playing = (screen_ == GameScreen::Playing);
    tel.paused = (screen_ == GameScreen::Paused);
    if (chopper_.active && screen_ == GameScreen::Playing) {
        float dz = std::abs(chopper_.pos.z - playerZ_);
        tel.chopperProximity = clamp(1.0f - dz / 85.0f, 0.0f, 1.0f);
        tel.chopperPan = clamp((chopper_.pos.x - playerX_) / 12.0f, -1.0f, 1.0f);
    }
    audio_.updateTelemetry(tel);

    if (renderer_) {
        renderWorld();
        renderHudAndMenus(input);
    }
}

void GameWorld::simulateFixedStep(float dt, const InputState& input) {
    if (screen_ == GameScreen::Paused) {
        return; // Freeze simulation, traffic, timer, and scoring completely!
    }

    worldTime_ += dt;
    ferrisSpin_ += dt * 0.22f;

    if (screen_ == GameScreen::MainMenu || screen_ == GameScreen::Settings || screen_ == GameScreen::About) {
        // Live cruising coastal highway attract mode behind the menu
        playerSpeedMs_ = 30.0f;
        playerZ_ -= playerSpeedMs_ * dt;
        playerX_ = std::sin(worldTime_ * 0.45f) * 2.2f;
        playerSteerVisual_ = std::cos(worldTime_ * 0.45f) * 0.25f;
        playerRoll_ = -playerSteerVisual_ * 0.06f;
        playerWheelRot_ += (playerSpeedMs_ / 0.35f) * dt;
        suspPhase_ += dt * 7.5f;
        sunsetCycle_ = 0.48f + 0.38f * std::sin(worldTime_ * 0.04f - 0.3f);
        updateChunks();
        updateParticles(dt);
        return;
    }

    if (screen_ == GameScreen::GameOver) {
        if (crashSlowMoTimer_ > 0.0f) {
            crashSlowMoTimer_ = std::max(0.0f, crashSlowMoTimer_ - dt);
            float slowDt = dt * 0.35f;
            playerSpeedMs_ = std::max(0.0f, playerSpeedMs_ - 28.0f * slowDt);
            playerZ_ -= playerSpeedMs_ * slowDt;
            updateParticles(slowDt);
        } else {
            updateParticles(dt * 0.5f);
        }
        return;
    }

    // Active Gameplay (GameScreen::Playing)
    raceTime_ += dt;
    int newTier = static_cast<int>(raceTime_ / 5.0f);
    if (newTier > fiveSecTier_) {
        fiveSecTier_ = newTier;
        scoreMult_ = std::min(5.0f, 1.0f + fiveSecTier_ * 0.15f);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "SPEED SURGE! TIER %d  (x%.1f)", fiveSecTier_ + 1, scoreMult_);
        addToast(buf, {0.35f, 0.92f, 1.0f, 1.0f});
    }

    // Dynamic lighting shift from crisp coastal day (Image 1) to dramatic golden sunset (Image 2)
    float distFactor = clamp(distanceMeters_ / 1600.0f, 0.0f, 1.0f);
    sunsetCycle_ = clamp(0.12f + 0.86f * (0.5f - 0.5f * std::cos(distFactor * kPi)), 0.10f, 0.96f);

    updatePlayer(dt, input);
    updateChunks();
    updateTraffic(dt);
    updateChopper(dt);
    updateProjectiles(dt);
    updateCollectibles(dt);
    updateParticles(dt);

    for (auto it = toasts_.begin(); it != toasts_.end();) {
        it->life -= dt;
        if (it->life <= 0.0f) it = toasts_.erase(it);
        else ++it;
    }

    // Score calculation (§6): continuous driving + distance + bonuses scaled by multiplier
    float stepDist = playerSpeedMs_ * dt;
    distanceMeters_ += stepDist;
    scoreAccum_ += static_cast<double>(stepDist * 1.25f + dt * 4.0f) * static_cast<double>(scoreMult_);
    score_ = static_cast<int64_t>(scoreAccum_) + bonusScore_;
    if (score_ > save_.highestScore) {
        save_.highestScore = score_;
        newHighScoreThisRun_ = true;
    }
    if (comboTimer_ > 0.0f) {
        comboTimer_ -= dt;
        if (comboTimer_ <= 0.0f) comboCount_ = 0;
    }
}

void GameWorld::updatePlayer(float dt, const InputState& input) {
    if (invulnTimer_ > 0.0f) invulnTimer_ = std::max(0.0f, invulnTimer_ - dt);
    if (cameraShake_ > 0.0f) cameraShake_ = std::max(0.0f, cameraShake_ - dt * 2.5f);
    if (fireCooldown_ > 0.0f) fireCooldown_ = std::max(0.0f, fireCooldown_ - dt);
    if (gunRecoil_ > 0.0f) gunRecoil_ = std::max(0.0f, gunRecoil_ - dt * 7.0f);

    // Target speed ramps smoothly with score tiers + 5-second progression
    float scoreTargetBonus = 0.0f;
    if (score_ >= 500) scoreTargetBonus = 24.0f;
    else if (score_ >= 300) scoreTargetBonus = 18.0f;
    else if (score_ >= 200) scoreTargetBonus = 12.0f;
    else if (score_ >= 100) scoreTargetBonus = 6.5f;

    float tierBonus = std::min(16.0f, fiveSecTier_ * 1.35f);
    float baseTargetMs = 32.0f + scoreTargetBonus + tierBonus; // ~115 -> 260 km/h

    braking_ = input.keyDown || touchBrakeHeld_;
    if (input.keyNitro || touchNitroTriggered_) {
        activateNitro();
        touchNitroTriggered_ = false;
    }

    if (nitroActiveTimer_ > 0.0f) {
        nitroActiveTimer_ = std::max(0.0f, nitroActiveTimer_ - dt);
        baseTargetMs += 20.0f; // +72 km/h Nitro burst
    } else {
        nitro_ = std::min(100.0f, nitro_ + dt * 6.5f);
    }

    if (braking_) {
        baseTargetMs = std::max(18.0f, baseTargetMs * 0.52f);
    } else if (input.keyUp) {
        baseTargetMs += 5.0f;
    }

    float accelRate = (baseTargetMs > playerSpeedMs_) ? (nitroActiveTimer_ > 0.0f ? 28.0f : 12.0f) : 26.0f;
    playerSpeedMs_ = lerp(playerSpeedMs_, baseTargetMs, clamp(accelRate * dt * 0.28f, 0.0f, 1.0f));
    playerZ_ -= playerSpeedMs_ * dt;

    // Combine steering inputs cleanly based on Settings SteeringMode (and keep keyboard working always)
    float steer = 0.0f;
    if (input.keyLeft || touchLeftHeld_) steer -= 1.0f;
    if (input.keyRight || touchRightHeld_) steer += 1.0f;

    if (save_.steeringMode == static_cast<int32_t>(SteeringMode::Swipe)) {
        steer += clamp(swipeSteerInput_, -1.4f, 1.4f);
        swipeSteerInput_ *= std::exp(-12.0f * dt);
    } else if (save_.steeringMode == static_cast<int32_t>(SteeringMode::Tilt)) {
        steer += clamp(input.tiltSteer, -1.2f, 1.2f);
    }

    steer = clamp(steer * save_.steeringSensitivity, -1.25f, 1.25f);
    float targetVelX = steer * (10.5f + playerSpeedMs_ * 0.095f);
    playerVelX_ = lerp(playerVelX_, targetVelX, clamp(12.5f * dt, 0.0f, 1.0f));
    playerX_ += playerVelX_ * dt;

    // Road curb limits (-6.15m .. +6.15m)
    if (playerX_ < -6.15f) {
        playerX_ = -6.15f;
        playerVelX_ = std::max(0.0f, playerVelX_);
    } else if (playerX_ > 6.15f) {
        playerX_ = 6.15f;
        playerVelX_ = std::min(0.0f, playerVelX_);
    }

    playerSteerVisual_ = lerp(playerSteerVisual_, clamp(playerVelX_ / 13.0f, -1.0f, 1.0f), clamp(14.0f * dt, 0.0f, 1.0f));
    playerRoll_ = -playerSteerVisual_ * 0.095f;
    float targetPitch = braking_ ? -0.045f : (nitroActiveTimer_ > 0.0f ? 0.038f : 0.0f);
    playerPitch_ = lerp(playerPitch_, targetPitch, clamp(8.0f * dt, 0.0f, 1.0f));
    playerWheelRot_ += (playerSpeedMs_ / 0.35f) * dt;
    suspPhase_ += dt * (8.0f + playerSpeedMs_ * 0.25f);

    // Weapons
    if (input.keyFire || touchFireHeld_) {
        firePlayerWeapons();
    }

    // Twin Cyan-Violet Nitro Exhaust Flame Particles
    if (nitroActiveTimer_ > 0.0f) {
        for (float ex : {-0.56f, 0.56f}) {
            if (particles_.size() < 2000) {
                Particle p;
                p.pos = {playerX_ + ex, 0.26f, playerZ_ + 2.35f};
                p.vel = {rng_.range(-0.6f, 0.6f), rng_.range(0.1f, 0.7f), rng_.range(12.0f, 22.0f)};
                bool violet = (rng_.next01() > 0.5f);
                p.color = violet ? Vec4{0.55f, 0.35f, 2.5f, 0.95f} : Vec4{0.25f, 1.45f, 3.2f, 0.95f};
                p.size = rng_.range(0.45f, 0.85f);
                p.grow = 0.45f;
                p.life = p.maxLife = rng_.range(0.10f, 0.20f);
                particles_.push_back(p);
            }
        }
    }
}

void GameWorld::activateNitro() {
    if (nitro_ < 20.0f || nitroActiveTimer_ > 0.1f) return;
    nitro_ = std::max(0.0f, nitro_ - 32.0f);
    nitroActiveTimer_ = 2.4f;
    audio_.playNearMiss();
    if (save_.vibrationEnabled && platform_) platform_->vibrateMs(45);
    addToast("NITRO BOOST!", {0.25f, 0.85f, 1.0f, 1.0f});
}

void GameWorld::firePlayerWeapons() {
    if (fireCooldown_ > 0.0f) return;
    fireCooldown_ = 0.13f;
    gunRecoil_ = 1.0f;
    audio_.playCannon();

    // Auto-assist aim slightly toward nearest threat ahead or chopper if lined up
    for (float side : {-1.16f, 1.16f}) {
        Vec3 muzzle{playerX_ + side, 0.74f, playerZ_ - 0.95f};
        Vec3 dir{0.0f, 0.0f, -1.0f};

        float bestDist = 110.0f;
        for (const auto& t : traffic_) {
            if (!t.active) continue;
            float dz = playerZ_ - t.z;
            if (dz > 5.0f && dz < bestDist && std::abs(t.x - playerX_) < 3.1f) {
                bestDist = dz;
                dir = (Vec3{t.x, 0.75f, t.z} - muzzle).normalized();
            }
        }
        // Also allow locking upward at the helicopter when within lateral window!
        if (chopper_.active && (playerZ_ - chopper_.pos.z) > 15.0f && (playerZ_ - chopper_.pos.z) < 90.0f &&
            std::abs(chopper_.pos.x - playerX_) < 4.5f) {
            dir = (chopper_.pos - muzzle).normalized();
        }

        for (auto& pr : projectiles_) {
            if (!pr.active) {
                pr.active = true;
                pr.fromChopper = false;
                pr.pos = muzzle;
                pr.vel = dir * (playerSpeedMs_ + 145.0f);
                pr.life = 1.1f;
                break;
            }
        }

        // Bright muzzle flash particle
        if (particles_.size() < 2000) {
            Particle f;
            f.pos = muzzle;
            f.vel = {0, 0, -playerSpeedMs_};
            f.color = {3.2f, 1.6f, 0.35f, 1.0f};
            f.size = 0.78f;
            f.grow = 0.35f;
            f.life = f.maxLife = 0.06f;
            particles_.push_back(f);
        }
    }
}

void GameWorld::updateChunks() {
    float minAllowedZ = playerZ_ + 60.0f;
    float furthestZ = playerZ_;
    for (const auto& c : chunks_) {
        if (c.zCenter < furthestZ) furthestZ = c.zCenter;
    }
    for (auto& c : chunks_) {
        if (c.zCenter > minAllowedZ) {
            furthestZ -= kChunkLength;
            c.zCenter = furthestZ;
            c.seed = rng_.nextU32();
            c.hasFerris = (c.seed % 11 == 0);
            c.hasShop = (c.seed % 2 == 0);
            c.hasTallBldg = (c.seed % 3 != 0);
            c.hasSailboat = (c.seed % 5 == 0);
            c.bldgHeightScale = 0.85f + (c.seed % 6) * 0.14f;
        }
    }
}

void GameWorld::updateTraffic(float dt) {
    // 1) Recycle traffic behind camera & check overtakes / collisions
    for (auto& t : traffic_) {
        if (!t.active) continue;
        if (t.hitFlash > 0.0f) t.hitFlash = std::max(0.0f, t.hitFlash - dt * 5.0f);

        if (t.kind != VehicleKind::Crate) {
            t.z -= t.speed * dt;
            t.wheelAngle += (t.speed / 0.34f) * dt;
        }

        // Recycle behind player
        if (t.z > playerZ_ + 22.0f) {
            t.active = false;
            continue;
        }

        // Near-miss & safe pass checks
        if (!t.passedAwarded && t.z > playerZ_ + 2.8f) {
            t.passedAwarded = true;
            bonusScore_ += static_cast<int64_t>(35 * scoreMult_);
        }
        if (!t.nearMissAwarded && std::abs(t.z - playerZ_) < 3.0f && std::abs(t.x - playerX_) < 2.75f && std::abs(t.x - playerX_) > 1.75f) {
            t.nearMissAwarded = true;
            ++comboCount_;
            comboTimer_ = 3.5f;
            int64_t pts = static_cast<int64_t>((120 + comboCount_ * 30) * scoreMult_);
            bonusScore_ += pts;
            nitro_ = std::min(100.0f, nitro_ + 10.0f);
            audio_.playNearMiss();
            char buf[48];
            std::snprintf(buf, sizeof(buf), "NEAR MISS! +%lld", static_cast<long long>(pts));
            addToast(buf, {0.35f, 1.0f, 0.55f, 1.0f});
        }

        // Collision AABB check
        float halfW = (t.kind == VehicleKind::CargoTruck) ? 1.15f : 0.94f;
        float halfL = (t.kind == VehicleKind::CargoTruck) ? 3.55f : (t.kind == VehicleKind::Crate ? 1.25f : 2.30f);
        if (std::abs(playerX_ - t.x) < (0.94f + halfW) * 0.88f &&
            std::abs(playerZ_ - t.z) < (2.20f + halfL) * 0.88f) {
            spawnExplosion({(playerX_ + t.x) * 0.5f, 0.8f, t.z}, 1.3f, true);
            applyPlayerDamage(t.kind == VehicleKind::CargoTruck ? 34.0f : 20.0f, {t.x, 0.8f, t.z});
            t.active = false;
        }
    }

    // 2) Fair dynamic traffic spawning ahead of player
    float spawnGap = clamp(44.0f - fiveSecTier_ * 1.4f - (score_ > 300 ? 6.0f : 0.0f), 24.0f, 46.0f);
    while (nextTrafficSpawnZ_ > playerZ_ - 260.0f) {
        nextTrafficSpawnZ_ -= rng_.range(spawnGap * 0.78f, spawnGap * 1.25f);

        // Pick 1 or 2 lanes while strictly guaranteeing at least 1 completely open escape corridor!
        int spawnCount = (rng_.next01() < clamp(0.28f + fiveSecTier_ * 0.04f, 0.28f, 0.60f)) ? 2 : 1;
        int openLane = rng_.rangeInt(0, 3);

        for (int s = 0; s < spawnCount; ++s) {
            int lane = rng_.rangeInt(0, 3);
            if (lane == openLane) lane = (lane + 1) % 4;

            // Check no overlapping entity in same lane within 26m and at most 3 occupied lanes in 30m band
            bool blocked = false;
            bool laneUsed[4]{};
            for (const auto& e : traffic_) {
                if (!e.active) continue;
                if (e.lane == lane && std::abs(e.z - nextTrafficSpawnZ_) < 26.0f) { blocked = true; break; }
                if (std::abs(e.z - nextTrafficSpawnZ_) < 28.0f) laneUsed[e.lane] = true;
            }
            int occCount = (laneUsed[0] ? 1 : 0) + (laneUsed[1] ? 1 : 0) + (laneUsed[2] ? 1 : 0) + (laneUsed[3] ? 1 : 0);
            if (blocked || occCount >= 3) continue;

            for (auto& slot : traffic_) {
                if (slot.active) continue;
                slot = TrafficEntity{};
                slot.active = true;
                slot.lane = lane;
                slot.x = kLaneX[lane];
                slot.z = nextTrafficSpawnZ_;

                float roll = rng_.next01();
                if (roll < 0.20f && score_ >= 120) {
                    slot.kind = VehicleKind::Police;
                    slot.speed = rng_.range(24.0f, 31.0f);
                    slot.hp = slot.maxHp = 70.0f;
                } else if (roll < 0.38f && score_ >= 180) {
                    slot.kind = VehicleKind::ArmoredSuv;
                    slot.speed = rng_.range(21.0f, 27.0f);
                    slot.hp = slot.maxHp = 100.0f;
                } else if (roll < 0.52f) {
                    slot.kind = VehicleKind::CargoTruck;
                    slot.speed = rng_.range(16.0f, 22.0f);
                    slot.hp = slot.maxHp = 130.0f;
                } else if (roll < 0.62f) {
                    slot.kind = VehicleKind::Crate;
                    slot.speed = 0.0f;
                    slot.hp = slot.maxHp = 30.0f;
                } else {
                    slot.kind = VehicleKind::Sedan;
                    slot.speed = rng_.range(19.0f, 28.0f);
                    slot.hp = slot.maxHp = 50.0f;
                    slot.color = kTrafficPalette[rng_.rangeInt(0, 5)];
                }
                break;
            }
        }
    }
}

void GameWorld::updateChopper(float dt) {
    if (!chopper_.active) {
        chopper_.respawnTimer -= dt;
        if (chopper_.respawnTimer <= 0.0f) {
            chopper_.active = true;
            chopper_.hp = chopper_.maxHp = 120.0f + fiveSecTier_ * 12.0f;
            chopper_.pos = {0.0f, 16.0f, playerZ_ - 95.0f};
            chopper_.attackTimer = 4.0f;
            chopper_.locking = false;
            chopper_.firingBurst = false;
            addToast("ENEMY CHOPPER INBOUND!", {1.0f, 0.35f, 0.25f, 1.0f});
        }
        return;
    }

    chopper_.rotorSpin += dt * 28.0f;
    float desiredZ = playerZ_ - (chopper_.locking || chopper_.firingBurst ? 38.0f : 54.0f);
    chopper_.pos.z = lerp(chopper_.pos.z, desiredZ, clamp(6.0f * dt, 0.0f, 1.0f));

    if (!chopper_.locking && !chopper_.firingBurst) {
        // Patrol overhead swaying side to side
        float patrolX = std::sin(worldTime_ * 0.9f) * 6.5f;
        chopper_.pos.x = lerp(chopper_.pos.x, patrolX, clamp(2.5f * dt, 0.0f, 1.0f));
        chopper_.pos.y = lerp(chopper_.pos.y, 13.5f + std::sin(worldTime_ * 1.8f) * 0.8f, clamp(3.0f * dt, 0.0f, 1.0f));

        chopper_.attackTimer -= dt;
        if (chopper_.attackTimer <= 0.0f) {
            // Lock onto the lane closest to the player right now so the player must swerve to escape!
            int nearestLane = 0;
            float bestD = 1e9f;
            for (int l = 0; l < 4; ++l) {
                float d = std::abs(playerX_ - kLaneX[l]);
                if (d < bestD) { bestD = d; nearestLane = l; }
            }
            chopper_.targetLane = nearestLane;
            chopper_.targetX = kLaneX[nearestLane];
            chopper_.locking = true;
            chopper_.lockTimer = clamp(1.45f - fiveSecTier_ * 0.03f, 0.95f, 1.45f);
            audio_.playWarning();
            addToast("CHOPPER LOCK! SWERVE!", {1.0f, 0.30f, 0.22f, 1.0f});
        }
    } else if (chopper_.locking) {
        // Swoop lower and align above targeted lane
        chopper_.pos.x = lerp(chopper_.pos.x, chopper_.targetX, clamp(5.0f * dt, 0.0f, 1.0f));
        chopper_.pos.y = lerp(chopper_.pos.y, 8.2f, clamp(4.5f * dt, 0.0f, 1.0f));
        chopper_.lockTimer -= dt;
        if (chopper_.lockTimer <= 0.0f) {
            chopper_.locking = false;
            chopper_.firingBurst = true;
            chopper_.burstShots = 5;
            chopper_.burstTimer = 0.0f;
        }
    } else if (chopper_.firingBurst) {
        chopper_.burstTimer -= dt;
        if (chopper_.burstTimer <= 0.0f && chopper_.burstShots > 0) {
            chopper_.burstTimer = 0.14f;
            --chopper_.burstShots;
            audio_.playCannon();

            Vec3 targetRoad{chopper_.targetX, 0.35f, playerZ_ - 14.0f};
            Vec3 muzzle = chopper_.pos + Vec3{0.0f, -1.0f, 1.5f};
            Vec3 dir = (targetRoad - muzzle).normalized();

            for (auto& pr : projectiles_) {
                if (!pr.active) {
                    pr.active = true;
                    pr.fromChopper = true;
                    pr.pos = muzzle;
                    pr.vel = dir * 95.0f + Vec3{0.0f, 0.0f, -playerSpeedMs_ * 0.45f};
                    pr.life = 1.0f;
                    break;
                }
            }
        }
        if (chopper_.burstShots <= 0) {
            chopper_.firingBurst = false;
            chopper_.attackTimer = clamp(4.6f - fiveSecTier_ * 0.12f, 2.5f, 4.8f);
            if (std::abs(playerX_ - chopper_.targetX) > 2.2f) {
                int64_t pts = static_cast<int64_t>(220 * scoreMult_);
                bonusScore_ += pts;
                audio_.playNearMiss();
                char buf[48];
                std::snprintf(buf, sizeof(buf), "CHOPPER EVADED! +%lld", static_cast<long long>(pts));
                addToast(buf, {0.35f, 0.95f, 1.0f, 1.0f});
            }
        }
    }
}

void GameWorld::updateProjectiles(float dt) {
    for (auto& pr : projectiles_) {
        if (!pr.active) continue;
        pr.life -= dt;
        if (pr.life <= 0.0f) { pr.active = false; continue; }
        pr.pos += pr.vel * dt;

        // Glowing tracer particle trail
        if (particles_.size() < 2000) {
            Particle tr;
            tr.pos = pr.pos;
            tr.vel = {0, 0, 0};
            tr.color = pr.fromChopper ? Vec4{3.2f, 0.35f, 0.25f, 0.95f} : Vec4{3.4f, 1.45f, 0.25f, 0.95f};
            tr.size = pr.fromChopper ? 0.55f : 0.42f;
            tr.grow = -0.15f;
            tr.life = tr.maxLife = 0.07f;
            particles_.push_back(tr);
        }

        if (pr.fromChopper) {
            if (pr.pos.y <= 0.35f) {
                spawnExplosion({pr.pos.x, 0.5f, pr.pos.z}, 0.95f, false);
                if (std::abs(pr.pos.x - playerX_) < 1.55f && std::abs(pr.pos.z - playerZ_) < 2.8f) {
                    applyPlayerDamage(20.0f, pr.pos);
                }
                pr.active = false;
            }
        } else {
            // Check traffic hit
            bool hit = false;
            for (auto& t : traffic_) {
                if (!t.active) continue;
                float hitW = (t.kind == VehicleKind::CargoTruck) ? 1.5f : 1.25f;
                float hitL = (t.kind == VehicleKind::CargoTruck) ? 4.0f : 2.6f;
                if (std::abs(pr.pos.x - t.x) < hitW && std::abs(pr.pos.z - t.z) < hitL && pr.pos.y < 3.0f) {
                    t.hp -= 28.0f;
                    t.hitFlash = 1.0f;
                    pr.active = false;
                    hit = true;
                    if (t.hp <= 0.0f) {
                        spawnExplosion({t.x, 1.1f, t.z}, t.kind == VehicleKind::CargoTruck ? 2.1f : 1.5f, true);
                        audio_.playExplosion(1.0f);
                        int64_t pts = static_cast<int64_t>((t.kind == VehicleKind::ArmoredSuv || t.kind == VehicleKind::Police ? 320 : 180) * scoreMult_);
                        bonusScore_ += pts;
                        nitro_ = std::min(100.0f, nitro_ + 18.0f);
                        t.active = false;
                        char buf[48];
                        std::snprintf(buf, sizeof(buf), "TAKEDOWN! +%lld", static_cast<long long>(pts));
                        addToast(buf, {1.0f, 0.65f, 0.15f, 1.0f});
                    } else {
                        spawnExplosion(pr.pos, 0.45f, false);
                    }
                    break;
                }
            }
            if (!hit && chopper_.active) {
                if ((pr.pos - chopper_.pos).len() < 3.6f) {
                    chopper_.hp -= 18.0f;
                    pr.active = false;
                    spawnExplosion(pr.pos, 0.85f, false);
                    if (chopper_.hp <= 0.0f) {
                        spawnExplosion(chopper_.pos, 2.8f, true);
                        audio_.playExplosion(1.3f);
                        chopper_.active = false;
                        chopper_.respawnTimer = 8.0f;
                        int64_t pts = static_cast<int64_t>(1000 * scoreMult_);
                        bonusScore_ += pts;
                        nitro_ = 100.0f;
                        char buf[48];
                        std::snprintf(buf, sizeof(buf), "CHOPPER DOWN! +%lld", static_cast<long long>(pts));
                        addToast(buf, {1.0f, 0.88f, 0.20f, 1.0f});
                    }
                }
            }
        }
    }
}

void GameWorld::updateCollectibles(float dt) {
    for (auto& c : collectibles_) {
        if (!c.active) continue;
        c.spin += dt * 3.2f;
        if (c.z > playerZ_ + 16.0f) {
            c.active = false;
            continue;
        }
        if (std::abs(c.x - playerX_) < 1.75f && std::abs(c.z - playerZ_) < 2.6f) {
            c.active = false;
            if (c.isGem) {
                ++runGems_;
                ++save_.walletGems;
                bonusScore_ += static_cast<int64_t>(200 * scoreMult_);
                nitro_ = std::min(100.0f, nitro_ + 25.0f);
                audio_.playGem();
            } else {
                ++runCoins_;
                ++save_.walletCoins;
                bonusScore_ += static_cast<int64_t>(50 * scoreMult_);
                nitro_ = std::min(100.0f, nitro_ + 8.0f);
                audio_.playCoin();
            }
        }
    }

    while (nextCollectibleZ_ > playerZ_ - 220.0f) {
        nextCollectibleZ_ -= rng_.range(32.0f, 54.0f);
        int lane = rng_.rangeInt(0, 3);
        int count = rng_.rangeInt(3, 5);
        bool makeGem = (rng_.next01() < 0.20f);
        for (int k = 0; k < count; ++k) {
            float cz = nextCollectibleZ_ - k * 4.5f;
            for (auto& slot : collectibles_) {
                if (slot.active) continue;
                slot.active = true;
                slot.isGem = (makeGem && k == count / 2);
                slot.x = kLaneX[lane];
                slot.y = 0.85f;
                slot.z = cz;
                slot.spin = k * 0.4f;
                break;
            }
        }
    }
}

void GameWorld::updateParticles(float dt) {
    for (size_t i = 0; i < particles_.size();) {
        Particle& p = particles_[i];
        p.life -= dt;
        if (p.life <= 0.0f) {
            particles_[i] = particles_.back();
            particles_.pop_back();
            continue;
        }
        p.pos += p.vel * dt;
        ++i;
    }
}

void GameWorld::spawnExplosion(const Vec3& pos, float scale, bool big) {
    int count = big ? 28 : 10;
    for (int i = 0; i < count && particles_.size() < 2000; ++i) {
        Particle p;
        p.pos = pos + Vec3{rng_.range(-0.6f, 0.6f), rng_.range(0.0f, 0.8f), rng_.range(-0.6f, 0.6f)} * scale;
        p.vel = {rng_.range(-6.0f, 6.0f) * scale, rng_.range(2.0f, 11.0f) * scale, rng_.range(-6.0f, 6.0f) * scale};
        bool flash = (i < count / 2);
        p.color = flash ? Vec4{3.8f, rng_.range(1.1f, 2.4f), 0.25f, 1.0f} : Vec4{1.6f, 0.45f, 0.15f, 0.85f};
        p.size = rng_.range(0.9f, 2.4f) * scale;
        p.grow = rng_.range(1.2f, 3.2f) * scale;
        p.life = p.maxLife = rng_.range(0.28f, big ? 0.72f : 0.35f);
        particles_.push_back(p);
    }
    if (big) {
        cameraShake_ = std::max(cameraShake_, 0.65f);
        audio_.playExplosion(scale * 0.75f);
    }
}

void GameWorld::applyPlayerDamage(float dmg, const Vec3& hitPos) {
    if (invulnTimer_ > 0.0f) return;
    health_ = std::max(0.0f, health_ - dmg);
    invulnTimer_ = 0.85f;
    cameraShake_ = 1.0f;
    audio_.playHit();
    if (save_.vibrationEnabled && platform_) platform_->vibrateMs(130);
    spawnExplosion(hitPos, 1.4f, true);
    addToast("COLLISION!", {1.0f, 0.25f, 0.25f, 1.0f});

    if (health_ <= 0.0f) {
        triggerGameOver();
    }
}

void GameWorld::triggerGameOver() {
    screen_ = GameScreen::GameOver;
    crashSlowMoTimer_ = 1.4f;
    spawnExplosion({playerX_, 0.9f, playerZ_}, 2.4f, true);
    if (score_ > save_.highestScore) {
        save_.highestScore = score_;
        newHighScoreThisRun_ = true;
    }
    if (distanceKm() > save_.bestDistanceKm) save_.bestDistanceKm = distanceKm();
    if (raceTime_ > save_.bestRaceTimeSec) save_.bestRaceTimeSec = raceTime_;
    if (platform_) SaveSystem::save(platform_->getWritableSaveDir(), save_);
}

// ---------------------------------------------------------------------------
// 3D Scene Submission
// ---------------------------------------------------------------------------

void GameWorld::renderWorld() {
    float aspect = static_cast<float>(renderer_->width()) / std::max(1, renderer_->height());
    float fovDeg = 60.0f + (nitroActiveTimer_ > 0.0f ? 10.5f : 0.0f) + clamp(playerSpeedMs_ / 75.0f, 0.0f, 1.0f) * 4.0f;
    Mat4 proj = Mat4::perspective(fovDeg * kDeg2Rad, aspect, 0.4f, 620.0f);

    Vec3 camPos, camTarget;
    if (screen_ == GameScreen::MainMenu || screen_ == GameScreen::Settings || screen_ == GameScreen::About) {
        float orbit = std::sin(worldTime_ * 0.45f) * 1.4f;
        camPos = {playerX_ + orbit - 1.2f, 2.55f, playerZ_ + 6.2f};
        camTarget = {playerX_ + 0.6f, 1.15f, playerZ_ - 22.0f};
    } else {
        float shakeX = (cameraShake_ > 0.0f) ? (std::sin(worldTime_ * 48.0f) * cameraShake_ * 0.18f) : 0.0f;
        float shakeY = (cameraShake_ > 0.0f) ? (std::cos(worldTime_ * 56.0f) * cameraShake_ * 0.12f) : 0.0f;
        camPos = {playerX_ * 0.85f + shakeX, 2.75f + shakeY, playerZ_ + 6.45f};
        camTarget = {playerX_ * 0.92f, 1.20f, playerZ_ - 26.0f};
    }

    Mat4 view = Mat4::lookAt(camPos, camTarget, {0.0f, 1.0f, 0.0f});
    Vec3 camForward = (camTarget - camPos).normalized();
    Vec3 camRight = camForward.cross({0.0f, 1.0f, 0.0f}).normalized();
    Vec3 camUp = camRight.cross(camForward).normalized();

    SceneEnvironment env;
    env.timeSec = worldTime_;
    env.sunsetMix = sunsetCycle_;
    env.nitroAmount = (nitroActiveTimer_ > 0.0f) ? 1.0f : 0.0f;
    env.speedNorm = clamp((playerSpeedMs_ - 25.0f) / 50.0f, 0.0f, 1.0f);
    env.crashFade = (screen_ == GameScreen::GameOver) ? 1.0f : 0.0f;
    env.playerPos = {playerX_, 0.0f, playerZ_};

    // Blend coastal afternoon (Image 1) <-> golden sunset (Image 2)
    env.sunDir = lerp3({0.42f, 0.58f, -0.68f}, {0.65f, 0.20f, -0.74f}, sunsetCycle_).normalized();
    env.sunColor = lerp3({0.92f, 0.86f, 0.76f}, {1.22f, 0.54f, 0.22f}, sunsetCycle_);
    env.skyTop = lerp3({0.06f, 0.30f, 0.78f}, {0.18f, 0.12f, 0.40f}, sunsetCycle_);
    env.skyHorizon = lerp3({0.38f, 0.64f, 0.88f}, {0.88f, 0.42f, 0.22f}, sunsetCycle_);

    // Dynamic lights: Nitro underglow underneath rear axle (illuminates road, not plate!), Headlights, Police sirens
    if (nitroActiveTimer_ > 0.0f || screen_ == GameScreen::MainMenu) {
        env.pointLights.push_back({{playerX_, 0.14f, playerZ_ + 1.8f}, {0.35f, 0.85f, 2.8f}, 6.5f});
    }
    env.pointLights.push_back({{playerX_, 0.65f, playerZ_ - 6.0f}, {1.8f, 1.7f, 1.4f}, 14.0f});

    for (const auto& t : traffic_) {
        if (t.active && t.kind == VehicleKind::Police && env.pointLights.size() < 5) {
            bool redOn = (std::fmod(worldTime_ * 6.0f, 2.0f) < 1.0f);
            Vec3 c = redOn ? Vec3{3.5f, 0.25f, 0.25f} : Vec3{0.25f, 0.95f, 3.8f};
            env.pointLights.push_back({{t.x, 1.6f, t.z}, c, 10.0f});
        }
    }
    if (chopper_.active && (chopper_.locking || chopper_.firingBurst) && env.pointLights.size() < 6) {
        env.pointLights.push_back({{chopper_.targetX, 0.8f, playerZ_ - 14.0f}, {4.0f, 0.35f, 0.25f}, 12.0f});
    }

    renderer_->beginFrame(view, proj, camPos, env);
    renderer_->submitOcean(playerZ_);

    // Fetch meshes
    const Mesh* mPlayerBody = renderer_->getMesh("player_body");
    const Mesh* mPlayerWheel = renderer_->getMesh("player_wheel");
    const Mesh* mPlayerGun = renderer_->getMesh("player_gun");
    const Mesh* mSedan = renderer_->getMesh("sedan_car");
    const Mesh* mPolice = renderer_->getMesh("police_car");
    const Mesh* mSuv = renderer_->getMesh("armored_suv");
    const Mesh* mTruck = renderer_->getMesh("cargo_truck");
    const Mesh* mTWheel = renderer_->getMesh("traffic_wheel");
    const Mesh* mCrate = renderer_->getMesh("crate");
    const Mesh* mChopper = renderer_->getMesh("chopper_body");
    const Mesh* mMainRotor = renderer_->getMesh("chopper_main_rotor");
    const Mesh* mTailRotor = renderer_->getMesh("chopper_tail_rotor");
    const Mesh* mPalm = renderer_->getMesh("palm_tree");
    const Mesh* mLamp = renderer_->getMesh("street_lamp");
    const Mesh* mFerrisBase = renderer_->getMesh("ferris_base");
    const Mesh* mFerrisRim = renderer_->getMesh("ferris_rim");
    const Mesh* mShop = renderer_->getMesh("boardwalk_shop");
    const Mesh* mTower = renderer_->getMesh("building_tall");
    const Mesh* mSailboat = renderer_->getMesh("sailboat");
    const Mesh* mUmbrella = renderer_->getMesh("beach_umbrella");
    const Mesh* mMountain = renderer_->getMesh("mountain_ridge");
    const Mesh* mBarrier = renderer_->getMesh("coastal_barrier");
    const Mesh* mCoin = renderer_->getMesh("coin");
    const Mesh* mGem = renderer_->getMesh("gem");

    // 1) Render Pooled Highway & Coastal Scenery
    for (const auto& c : chunks_) {
        renderer_->submitRoadChunk(c.zCenter, kChunkLength, true);

        // Open coastal guardrail posts & rail on right shoulder
        if (mBarrier) {
            renderer_->submitMesh({mBarrier, Mat4::TRS({7.65f, 0.0f, c.zCenter}, {0, 0, 0}, {1, 1, 1})});
        }

        // Side street light poles (left & right sides!)
        if (mLamp) {
            renderer_->submitMesh({mLamp, Mat4::TRS({-8.1f, 0.0f, c.zCenter}, {0, 0, 0}, {1, 1, 1})});
            renderer_->submitMesh({mLamp, Mat4::TRS({8.1f, 0.0f, c.zCenter - 15.0f}, {0, kPi, 0}, {1, 1, 1})});
        }

        // Palm trees swaying gently in ocean breeze
        if (mPalm) {
            float sway = std::sin(worldTime_ * 1.6f + c.zCenter * 0.1f) * 0.035f;
            float pScale = 0.92f + (c.seed % 3) * 0.12f;
            renderer_->submitMesh({mPalm, Mat4::TRS({-9.5f, 0.25f, c.zCenter + 6.0f}, {0, 0.5f, sway}, {pScale, pScale, pScale})});
            renderer_->submitMesh({mPalm, Mat4::TRS({10.6f, 0.1f, c.zCenter - 7.0f}, {0, 2.4f, -sway}, {pScale, pScale, pScale})});
        }

        // Left Boardwalk Shops + Downtown Skyscrapers + Distant Coastal Mountains (strictly x <= -75m!)
        if (mShop && c.hasShop) {
            renderer_->submitMesh({mShop, Mat4::TRS({-16.5f, 0.2f, c.zCenter}, {0, 0, 0}, {1.0f, 1.0f, 1.0f})});
        }
        if (mTower && c.hasTallBldg) {
            float s = c.bldgHeightScale;
            renderer_->submitMesh({mTower, Mat4::TRS({-34.0f - (c.seed % 12), 0.0f, c.zCenter - 4.0f}, {0, 0, 0}, {s, s, s})});
        }
        if (mMountain && (c.seed % 3 == 0)) {
            renderer_->submitMesh({mMountain, Mat4::TRS({-132.0f, -1.0f, c.zCenter - 20.0f}, {0, 0.1f, 0}, {1.35f, 1.35f, 1.35f}), {1, 1, 1, 1}, 1.0f, false, false});
        }

        // Right Sandy Beach Umbrellas, Sailboats & Giant Rotating Coastal Ferris Wheel over the ocean
        if (mUmbrella && (c.seed % 2 == 1)) {
            renderer_->submitMesh({mUmbrella, Mat4::TRS({15.0f + (c.seed % 5), -0.25f, c.zCenter + 3.0f}, {0, 0.3f, 0}, {1, 1, 1})});
        }
        if (mSailboat && c.hasSailboat) {
            float bob = std::sin(worldTime_ * 1.4f + c.zCenter * 0.05f) * 0.05f;
            renderer_->submitMesh({mSailboat, Mat4::TRS({48.0f + (c.seed % 35), -0.52f, c.zCenter}, {bob, 0.4f, bob}, {1.15f, 1.15f, 1.15f}), {1, 1, 1, 1}, 1.0f, false, false});
        }
        if (mFerrisBase && mFerrisRim && c.hasFerris) {
            Vec3 fp{35.0f, -0.5f, c.zCenter};
            renderer_->submitMesh({mFerrisBase, Mat4::TRS(fp, {0, -0.28f, 0}, {1, 1, 1})});
            renderer_->submitMesh({mFerrisRim, Mat4::TRS(fp + Vec3{0, 23.0f, 0}, {0, -0.28f, ferrisSpin_}, {1, 1, 1})});
        }
    }

    // 2) Render Player Red Widebody Supercar + Rotating/Steering Wheels + Dual Side Guns
    bool invulnBlink = (invulnTimer_ > 0.0f) && (std::fmod(invulnTimer_ * 18.0f, 2.0f) < 1.0f);
    if (mPlayerBody && !invulnBlink) {
        float suspY = std::sin(suspPhase_) * 0.015f;
        Vec3 pPos{playerX_, suspY, playerZ_};
        Vec3 pRot{playerPitch_, -playerSteerVisual_ * 0.14f, playerRoll_};
        Mat4 bodyMat = Mat4::TRS(pPos, pRot, {1, 1, 1});
        renderer_->submitMesh({mPlayerBody, bodyMat, {1, 1, 1, 1}, braking_ ? 2.4f : 1.0f});

        if (mPlayerWheel) {
            struct WOff { float x, z; bool front, left; };
            WOff woffs[4] = {
                {-0.93f, -1.45f, true, true},
                { 0.93f, -1.45f, true, false},
                {-0.95f,  1.45f, false, true},
                { 0.95f,  1.45f, false, false},
            };
            for (const auto& wo : woffs) {
                float steerYaw = wo.front ? -playerSteerVisual_ * 0.36f : 0.0f;
                Mat4 wm = bodyMat * Mat4::translate({wo.x, 0.35f, wo.z})
                        * Mat4::rotateY(steerYaw + (wo.left ? kPi : 0.0f))
                        * Mat4::rotateX(wo.left ? playerWheelRot_ : -playerWheelRot_);
                renderer_->submitMesh({mPlayerWheel, wm});
            }
        }

        if (mPlayerGun) {
            for (float sx : {-1.12f, 1.12f}) {
                Mat4 gm = bodyMat * Mat4::translate({sx, 0.72f, -0.35f + gunRecoil_ * 0.12f})
                        * Mat4::scale({sx < 0 ? -1.0f : 1.0f, 1.0f, 1.0f});
                renderer_->submitMesh({mPlayerGun, gm, {1, 1, 1, 1}, 1.0f + gunRecoil_ * 2.0f});
            }
        }
    }

    // 3) Render Dynamic Traffic & Police & Armored SUVs & Crates
    for (const auto& t : traffic_) {
        if (!t.active) continue;
        const Mesh* tm = mSedan;
        bool overridePaint = true;
        if (t.kind == VehicleKind::Police) { tm = mPolice; overridePaint = false; }
        else if (t.kind == VehicleKind::ArmoredSuv) { tm = mSuv; overridePaint = false; }
        else if (t.kind == VehicleKind::CargoTruck) { tm = mTruck; overridePaint = false; }
        else if (t.kind == VehicleKind::Crate) { tm = mCrate; overridePaint = false; }

        if (tm) {
            Mat4 m = Mat4::TRS({t.x, 0.0f, t.z}, {0, 0, 0}, {1, 1, 1});
            float em = (t.hitFlash > 0.0f) ? 3.5f : 1.0f;
            renderer_->submitMesh({tm, m, t.color, em, overridePaint});

            if (mTWheel && t.kind != VehicleKind::Crate) {
                float axZ = (t.kind == VehicleKind::CargoTruck) ? 2.4f : 1.40f;
                float axX = (t.kind == VehicleKind::CargoTruck) ? 1.02f : 0.84f;
                for (float wz : {-axZ, axZ}) {
                    for (float wx : {-axX, axX}) {
                        Mat4 wm = m * Mat4::translate({wx, 0.34f, wz})
                                * Mat4::rotateY(wx < 0 ? kPi : 0.0f)
                                * Mat4::rotateX(wx < 0 ? t.wheelAngle : -t.wheelAngle);
                        renderer_->submitMesh({mTWheel, wm});
                    }
                }
            }
        }
    }

    // 4) Render Attack Helicopter + Main & Tail Rotors + Laser Warning
    if (chopper_.active && mChopper) {
        float bankZ = clamp((chopper_.pos.x - chopper_.targetX) * 0.04f, -0.28f, 0.28f);
        Mat4 cm = Mat4::TRS(chopper_.pos, {0.14f, 0.0f, bankZ}, {1, 1, 1});
        renderer_->submitMesh({mChopper, cm});
        if (mMainRotor) {
            renderer_->submitMesh({mMainRotor, cm * Mat4::translate({0.0f, 1.08f, -0.15f}) * Mat4::rotateY(chopper_.rotorSpin)});
        }
        if (mTailRotor) {
            renderer_->submitMesh({mTailRotor, cm * Mat4::translate({0.18f, 0.52f, 4.95f}) * Mat4::rotateX(chopper_.rotorSpin * 1.8f)});
        }

        // Render warning laser beam onto road during target lock
        if (chopper_.locking) {
            for (int seg = 0; seg < 10; ++seg) {
                float f = static_cast<float>(seg) / 9.0f;
                Vec3 beamPt = lerp3(chopper_.pos + Vec3{0, -0.6f, 0}, {chopper_.targetX, 0.25f, playerZ_ - 14.0f}, f);
                if (particles_.size() < 2000) {
                    Particle bp;
                    bp.pos = beamPt;
                    bp.vel = {0, 0, 0};
                    bp.color = {3.8f, 0.22f, 0.18f, 0.88f};
                    bp.size = (seg == 9) ? 2.6f : 0.38f;
                    bp.life = bp.maxLife = 0.035f;
                    particles_.push_back(bp);
                }
            }
        }
    }

    // 5) Render Collectibles (Gold Star Coins & Purple Gems)
    for (const auto& c : collectibles_) {
        if (!c.active) continue;
        const Mesh* cm = c.isGem ? mGem : mCoin;
        if (cm) {
            float bob = std::sin(c.spin * 1.3f) * 0.16f;
            renderer_->submitMesh({cm, Mat4::TRS({c.x, c.y + bob, c.z}, {0, c.spin, 0}, {1, 1, 1}), {1, 1, 1, 1}, 1.35f, false, false});
        }
    }

    renderer_->submitParticles(particles_, camRight, camUp);
    renderer_->endWorldAndPostProcess();
}

} // namespace vx
