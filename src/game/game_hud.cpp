#include "game_world.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vx {

namespace {
// Map screen pixels to virtual layout units (height = 900.0f)
struct UiLayout {
    float scale = 1.0f;
    float w = 1600.0f;
    float h = 900.0f;

    explicit UiLayout(int pixW, int pixH) {
        scale = std::max(0.25f, static_cast<float>(pixH) / 900.0f);
        w = static_cast<float>(pixW) / scale;
        h = 900.0f;
    }
    float px(float u) const { return u * scale; }
};

std::string formatTime(float sec) {
    int total = std::max(0, static_cast<int>(sec));
    int m = total / 60;
    int s = total % 60;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", m, s);
    return buf;
}
} // namespace

bool GameWorld::hitTest(float px, float py, float x, float y, float w, float h) const {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}

void GameWorld::processUiInput(const InputState& input) {
    if (!renderer_) return;
    UiLayout ui(renderer_->width(), renderer_->height());

    // Helper: check freshly tapped touch/mouse points (both held-transition and fast latched taps)
    auto onTap = [&](float x, float y, float w, float h) -> bool {
        float rx = ui.px(x), ry = ui.px(y), rw = ui.px(w), rh = ui.px(h);
        for (int i = 0; i < input.pendingTapCount && i < InputState::kMaxTouches; ++i) {
            if (hitTest(input.pendingTaps[i].x, input.pendingTaps[i].y, rx, ry, rw, rh)) {
                return true;
            }
        }
        for (int i = 0; i < InputState::kMaxTouches; ++i) {
            if (input.touches[i].down && !prevTouchDown_[i]) {
                if (hitTest(input.touches[i].x, input.touches[i].y, rx, ry, rw, rh)) {
                    return true;
                }
            }
        }
        return false;
    };

    auto isHeldIn = [&](float x, float y, float w, float h) -> bool {
        float rx = ui.px(x), ry = ui.px(y), rw = ui.px(w), rh = ui.px(h);
        for (int i = 0; i < InputState::kMaxTouches; ++i) {
            if (input.touches[i].down && hitTest(input.touches[i].x, input.touches[i].y, rx, ry, rw, rh)) {
                return true;
            }
        }
        return false;
    };

    if (screen_ == GameScreen::MainMenu) {
        if ((input.keySpace && !prevKeySpace_) || onTap(64.0f, 355.0f, 350.0f, 82.0f)) {
            startNewRace();
        } else if (onTap(64.0f, 455.0f, 350.0f, 70.0f)) {
            audio_.playClick();
            settingsReturnScreen_ = GameScreen::MainMenu;
            screen_ = GameScreen::Settings;
        } else if (onTap(64.0f, 542.0f, 350.0f, 70.0f)) {
            audio_.playClick();
            screen_ = GameScreen::About;
        } else if (onTap(64.0f, 629.0f, 350.0f, 70.0f)) {
            audio_.playClick();
            exitRequested_ = true;
            if (platform_) platform_->requestExit();
        }
    } else if (screen_ == GameScreen::Playing) {
        // Top-left pause button
        if (onTap(26.0f, 22.0f, 84.0f, 84.0f)) {
            togglePause();
        }

        // Right-side combat/boost/brake touch controls
        touchFireHeld_ = isHeldIn(ui.w - 208.0f, 500.0f, 174.0f, 174.0f);
        touchBrakeHeld_ = isHeldIn(ui.w - 370.0f, 735.0f, 132.0f, 132.0f);
        if (onTap(ui.w - 216.0f, 690.0f, 188.0f, 188.0f)) {
            touchNitroTriggered_ = true;
        }

        // Left-side steering controls based on active mode
        touchLeftHeld_ = false;
        touchRightHeld_ = false;
        if (save_.steeringMode == static_cast<int32_t>(SteeringMode::Buttons)) {
            touchLeftHeld_ = isHeldIn(28.0f, 692.0f, 178.0f, 178.0f);
            touchRightHeld_ = isHeldIn(226.0f, 692.0f, 178.0f, 178.0f);
        } else if (save_.steeringMode == static_cast<int32_t>(SteeringMode::Swipe)) {
            // Track drag delta in left 60% of screen
            bool foundActive = false;
            for (int i = 0; i < InputState::kMaxTouches; ++i) {
                const auto& tp = input.touches[i];
                if (!tp.down) continue;
                if (tp.id == swipeTouchId_) {
                    float dx = (tp.x - swipeLastX_) / std::max(40.0f, ui.px(120.0f));
                    swipeSteerInput_ = clamp(dx * 3.8f, -1.3f, 1.3f);
                    swipeLastX_ = tp.x;
                    foundActive = true;
                    break;
                }
            }
            if (!foundActive) {
                swipeTouchId_ = -1;
                for (int i = 0; i < InputState::kMaxTouches; ++i) {
                    const auto& tp = input.touches[i];
                    if (tp.down && !prevTouchDown_[i] && tp.x < ui.px(ui.w * 0.65f) && tp.y > ui.px(130.0f)) {
                        swipeTouchId_ = tp.id;
                        swipeLastX_ = tp.x;
                        break;
                    }
                }
            }
        }
    } else if (screen_ == GameScreen::Paused) {
        float cx = ui.w * 0.5f;
        if (onTap(cx - 170.0f, 320.0f, 340.0f, 74.0f)) {
            togglePause();
        } else if (onTap(cx - 170.0f, 412.0f, 340.0f, 74.0f)) {
            startNewRace();
        } else if (onTap(cx - 170.0f, 504.0f, 340.0f, 74.0f)) {
            audio_.playClick();
            settingsReturnScreen_ = GameScreen::Paused;
            screen_ = GameScreen::Settings;
        } else if (onTap(cx - 170.0f, 596.0f, 340.0f, 74.0f)) {
            audio_.playClick();
            if (platform_) SaveSystem::save(platform_->getWritableSaveDir(), save_);
            resetWorldState();
            screen_ = GameScreen::MainMenu;
        }
    } else if (screen_ == GameScreen::GameOver) {
        float cx = ui.w * 0.5f;
        if ((input.keySpace && !prevKeySpace_) || onTap(cx - 250.0f, 650.0f, 235.0f, 78.0f)) {
            startNewRace();
        } else if (onTap(cx + 15.0f, 650.0f, 235.0f, 78.0f)) {
            audio_.playClick();
            resetWorldState();
            screen_ = GameScreen::MainMenu;
        }
    } else if (screen_ == GameScreen::Settings) {
        float cx = ui.w * 0.5f;
        float rowX = cx + 60.0f;
        bool changed = false;

        if (onTap(rowX, 238.0f, 210.0f, 56.0f)) {
            save_.soundEnabled = !save_.soundEnabled;
            changed = true;
        } else if (onTap(rowX, 310.0f, 210.0f, 56.0f)) {
            save_.musicEnabled = !save_.musicEnabled;
            changed = true;
        } else if (onTap(rowX, 382.0f, 210.0f, 56.0f)) {
            save_.vibrationEnabled = !save_.vibrationEnabled;
            if (save_.vibrationEnabled && platform_) platform_->vibrateMs(40);
            changed = true;
        } else if (onTap(rowX, 454.0f, 210.0f, 56.0f)) {
            save_.graphicsQuality = (save_.graphicsQuality + 1) % 4;
            renderer_->setQuality(save_.graphicsQuality);
            changed = true;
        } else if (onTap(rowX, 526.0f, 210.0f, 56.0f)) {
            save_.steeringMode = (save_.steeringMode + 1) % 3;
            changed = true;
        } else if (isHeldIn(rowX - 10.0f, 594.0f, 230.0f, 64.0f)) {
            // Interactive sensitivity bar (0.5 .. 2.0)
            for (int i = 0; i < InputState::kMaxTouches; ++i) {
                if (input.touches[i].down) {
                    float t = clamp((input.touches[i].x - ui.px(rowX)) / ui.px(210.0f), 0.0f, 1.0f);
                    save_.steeringSensitivity = 0.5f + t * 1.5f;
                    changed = true;
                    break;
                }
            }
        } else if (onTap(cx - 140.0f, 705.0f, 280.0f, 70.0f)) {
            audio_.playClick();
            screen_ = settingsReturnScreen_;
        }

        if (changed) {
            audio_.setSettings(save_.soundEnabled, save_.musicEnabled);
            audio_.playClick();
            if (platform_) SaveSystem::save(platform_->getWritableSaveDir(), save_);
        }
    } else if (screen_ == GameScreen::About) {
        if (onTap(ui.w * 0.5f - 140.0f, 700.0f, 280.0f, 70.0f) || (input.keySpace && !prevKeySpace_)) {
            audio_.playClick();
            screen_ = GameScreen::MainMenu;
        }
    }

    for (int i = 0; i < InputState::kMaxTouches; ++i) {
        prevTouchDown_[i] = input.touches[i].down;
    }
    prevKeySpace_ = input.keySpace;
}

void GameWorld::renderHudAndMenus(const InputState& /*input*/) {
    UiLayout ui(renderer_->width(), renderer_->height());
    renderer_->beginHud();

    const Vec4 panelDark{0.04f, 0.06f, 0.11f, 0.80f};
    const Vec4 panelBorder{0.92f, 0.95f, 1.0f, 0.85f};
    const Vec4 white{0.98f, 0.99f, 1.0f, 1.0f};
    const Vec4 gold{1.0f, 0.78f, 0.16f, 1.0f};
    const Vec4 cyan{0.25f, 0.86f, 1.0f, 1.0f};
    const Vec4 crimson{0.95f, 0.24f, 0.22f, 1.0f};

    auto drawBtn = [&](float x, float y, float w, float h, const std::string& label, const Vec4& bg, const Vec4& fg = {1, 1, 1, 1}, float fontSize = 34.0f) {
        renderer_->drawRect(ui.px(x - 2), ui.px(y - 2), ui.px(w + 4), ui.px(h + 4), {1.0f, 1.0f, 1.0f, 0.25f}, ui.px(16));
        renderer_->drawRect(ui.px(x), ui.px(y), ui.px(w), ui.px(h), bg, ui.px(14));
        renderer_->drawText(label, ui.px(x + w * 0.5f), ui.px(y + h * 0.5f - fontSize * 0.52f), ui.px(fontSize), fg, 1);
    };

    if (screen_ == GameScreen::Playing || screen_ == GameScreen::Paused || screen_ == GameScreen::GameOver) {
        // 1) Top-Left: Pause Button + SCORE / BEST / DISTANCE & TIME / TIER
        renderer_->drawRect(ui.px(26), ui.px(22), ui.px(84), ui.px(84), panelDark, ui.px(42));
        renderer_->drawRingArc(ui.px(68), ui.px(64), ui.px(40), ui.px(3), 0, 360, panelBorder);
        renderer_->drawIcon(0, ui.px(34), ui.px(30), ui.px(68), ui.px(68), white);

        char buf[64];
        // Score & Best pill
        renderer_->drawRect(ui.px(126), ui.px(18), ui.px(310), ui.px(52), panelDark, ui.px(14));
        renderer_->drawText("SCORE", ui.px(144), ui.px(28), ui.px(24), {0.82f, 0.88f, 0.96f, 1.0f}, 0);
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(score_));
        renderer_->drawText(buf, ui.px(418), ui.px(24), ui.px(34), gold, 2);

        renderer_->drawRect(ui.px(126), ui.px(76), ui.px(310), ui.px(44), panelDark, ui.px(14));
        renderer_->drawText("BEST", ui.px(144), ui.px(84), ui.px(21), {0.82f, 0.88f, 0.96f, 1.0f}, 0);
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(save_.highestScore));
        renderer_->drawText(buf, ui.px(418), ui.px(82), ui.px(26), white, 2);

        // Distance & Race Time pill
        renderer_->drawRect(ui.px(126), ui.px(126), ui.px(310), ui.px(44), panelDark, ui.px(14));
        std::snprintf(buf, sizeof(buf), "%.1f km   %s", distanceKm(), formatTime(raceTime_).c_str());
        renderer_->drawText(buf, ui.px(144), ui.px(134), ui.px(22), cyan, 0);

        // 5-second multiplier pill
        std::snprintf(buf, sizeof(buf), "TIER %d  x%.1f", fiveSecTier_ + 1, scoreMult_);
        renderer_->drawRect(ui.px(126), ui.px(176), ui.px(188), ui.px(36), {0.10f, 0.18f, 0.32f, 0.85f}, ui.px(12));
        renderer_->drawText(buf, ui.px(220), ui.px(181), ui.px(21), gold, 1);

        // 2) Top-Center: Speedometer Arc (KM/H) + Helicopter HP
        float cx = ui.w * 0.5f;
        renderer_->drawRect(ui.px(cx - 110), ui.px(16), ui.px(220), ui.px(108), panelDark, ui.px(22));
        renderer_->drawRingArc(ui.px(cx), ui.px(84), ui.px(76), ui.px(10), 195, 345, {0.25f, 0.30f, 0.40f, 0.7f});
        float spdFrac = clamp(currentSpeedKmh() / 280.0f, 0.0f, 1.0f);
        Vec4 spdCol = (nitroActiveTimer_ > 0.0f) ? cyan : gold;
        renderer_->drawRingArc(ui.px(cx), ui.px(84), ui.px(76), ui.px(10), 195, 195 + 150.0f * spdFrac, spdCol);
        renderer_->drawText("KM/H", ui.px(cx), ui.px(26), ui.px(18), cyan, 1);
        std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::round(currentSpeedKmh())));
        renderer_->drawText(buf, ui.px(cx), ui.px(52), ui.px(50), white, 1);

        if (chopper_.active && (chopper_.locking || chopper_.firingBurst || chopper_.hp < chopper_.maxHp)) {
            float hpFrac = clamp(chopper_.hp / chopper_.maxHp, 0.0f, 1.0f);
            renderer_->drawRect(ui.px(cx - 95), ui.px(134), ui.px(190), ui.px(18), panelDark, ui.px(6));
            renderer_->drawRect(ui.px(cx - 92), ui.px(137), ui.px(184 * hpFrac), ui.px(12), crimson, ui.px(4));
            renderer_->drawText("CHOPPER", ui.px(cx), ui.px(156), ui.px(16), crimson, 1);
        }

        // 3) Top-Right: Wallet Coins + Gems + 5 Hull Hearts
        renderer_->drawRect(ui.px(ui.w - 430), ui.px(20), ui.px(194), ui.px(54), panelDark, ui.px(26));
        renderer_->drawIcon(5, ui.px(ui.w - 424), ui.px(23), ui.px(48), ui.px(48));
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(save_.walletCoins));
        renderer_->drawText(buf, ui.px(ui.w - 254), ui.px(32), ui.px(28), white, 2);

        renderer_->drawRect(ui.px(ui.w - 220), ui.px(20), ui.px(194), ui.px(54), panelDark, ui.px(26));
        renderer_->drawIcon(6, ui.px(ui.w - 214), ui.px(23), ui.px(48), ui.px(48));
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(save_.walletGems));
        renderer_->drawText(buf, ui.px(ui.w - 44), ui.px(32), ui.px(28), white, 2);

        int hearts = hullHearts();
        for (int h = 0; h < 5; ++h) {
            Vec4 hc = (h < hearts) ? Vec4{1, 1, 1, 1} : Vec4{0.28f, 0.28f, 0.34f, 0.65f};
            renderer_->drawIcon(7, ui.px(ui.w - 252 + h * 44), ui.px(84), ui.px(40), ui.px(40), hc);
        }

        if (comboCount_ >= 2 && comboTimer_ > 0.0f) {
            std::snprintf(buf, sizeof(buf), "COMBO x%d!", comboCount_);
            renderer_->drawText(buf, ui.px(ui.w - 135), ui.px(145), ui.px(38), gold, 1);
        }

        // Floating combat callout toasts with crisp dark pill backing
        for (size_t i = 0; i < toasts_.size(); ++i) {
            float a = clamp(toasts_[i].life / 0.45f, 0.0f, 1.0f);
            float ty = 205.0f + static_cast<float>(i) * 46.0f;
            float tw = renderer_->measureTextWidth(toasts_[i].text, ui.px(28)) / ui.scale + 44.0f;
            renderer_->drawRect(ui.px(cx - tw * 0.5f), ui.px(ty - 6.0f), ui.px(tw), ui.px(40.0f), {0.03f, 0.05f, 0.10f, 0.72f * a}, ui.px(12));
            Vec4 col = toasts_[i].color;
            col.w *= a;
            renderer_->drawText(toasts_[i].text, ui.px(cx), ui.px(ty), ui.px(28), col, 1);
        }
    }

    // 4) On-Screen Touch Controls (Active Play only)
    if (screen_ == GameScreen::Playing) {
        if (save_.steeringMode == static_cast<int32_t>(SteeringMode::Buttons)) {
            auto drawCircleCtrl = [&](float x, float y, float sz, int iconIdx, bool held) {
                Vec4 fill = held ? Vec4{0.20f, 0.42f, 0.72f, 0.88f} : panelDark;
                renderer_->drawRect(ui.px(x), ui.px(y), ui.px(sz), ui.px(sz), fill, ui.px(sz * 0.5f));
                renderer_->drawRingArc(ui.px(x + sz * 0.5f), ui.px(y + sz * 0.5f), ui.px(sz * 0.5f - 3), ui.px(3.5f), 0, 360, panelBorder);
                renderer_->drawIcon(iconIdx, ui.px(x + sz * 0.16f), ui.px(y + sz * 0.16f), ui.px(sz * 0.68f), ui.px(sz * 0.68f));
            };
            drawCircleCtrl(28, 692, 178, 1, touchLeftHeld_);
            drawCircleCtrl(226, 692, 178, 2, touchRightHeld_);
        } else if (save_.steeringMode == static_cast<int32_t>(SteeringMode::Swipe)) {
            renderer_->drawRect(ui.px(28), ui.px(770), ui.px(320), ui.px(66), panelDark, ui.px(20));
            renderer_->drawText("<  SWIPE TO STEER  >", ui.px(188), ui.px(788), ui.px(25), cyan, 1);
        } else {
            renderer_->drawRect(ui.px(28), ui.px(760), ui.px(260), ui.px(82), panelDark, ui.px(20));
            renderer_->drawIcon(10, ui.px(42), ui.px(768), ui.px(64), ui.px(64));
            renderer_->drawText("TILT STEER", ui.px(185), ui.px(786), ui.px(24), gold, 1);
        }

        // Right-hand Brake, Fire & Nitro N2O buttons
        renderer_->drawRect(ui.px(ui.w - 370), ui.px(735), ui.px(132), ui.px(132), touchBrakeHeld_ ? Vec4{0.68f, 0.18f, 0.18f, 0.9f} : panelDark, ui.px(28));
        renderer_->drawIcon(9, ui.px(ui.w - 354), ui.px(748), ui.px(100), ui.px(104));

        // Fire Button (Rocket icon + infinity)
        renderer_->drawRect(ui.px(ui.w - 208), ui.px(500), ui.px(174), ui.px(174), touchFireHeld_ ? Vec4{0.72f, 0.34f, 0.10f, 0.9f} : panelDark, ui.px(87));
        renderer_->drawRingArc(ui.px(ui.w - 121), ui.px(587), ui.px(84), ui.px(3.5f), 0, 360, panelBorder);
        renderer_->drawIcon(3, ui.px(ui.w - 180), ui.px(526), ui.px(118), ui.px(118));

        // Nitro N2O Bottle Button + Charge Ring
        renderer_->drawRect(ui.px(ui.w - 216), ui.px(690), ui.px(188), ui.px(188), panelDark, ui.px(94));
        renderer_->drawRingArc(ui.px(ui.w - 122), ui.px(784), ui.px(90), ui.px(6), -90, -90 + 360.0f * (nitro_ / 100.0f), nitro_ >= 20.0f ? cyan : Vec4{0.4f, 0.4f, 0.45f, 0.6f});
        renderer_->drawIcon(4, ui.px(ui.w - 188), ui.px(716), ui.px(132), ui.px(132), nitro_ >= 20.0f ? white : Vec4{0.6f, 0.6f, 0.6f, 0.6f});
    }

    // 5) Main Menu (Rendered over Live 3D Supercar & Coastal Highway!)
    if (screen_ == GameScreen::MainMenu) {
        renderer_->drawRect(ui.px(0), ui.px(0), ui.px(ui.w), ui.px(ui.h), {0.02f, 0.04f, 0.09f, 0.18f});
        renderer_->drawRect(ui.px(44), ui.px(48), ui.px(660), ui.px(180), {0.03f, 0.05f, 0.10f, 0.62f}, ui.px(22));
        renderer_->drawText("VICTOR EXTREME", ui.px(70), ui.px(62), ui.px(78), gold, 0);
        renderer_->drawText("COASTAL HIGHWAY COMBAT RACER  |  v1.0", ui.px(74), ui.px(158), ui.px(24), white, 0);

        char statsBuf[128];
        std::snprintf(statsBuf, sizeof(statsBuf), "BEST: %lld   |   COINS: %lld   |   GEMS: %lld",
                      static_cast<long long>(save_.highestScore),
                      static_cast<long long>(save_.walletCoins),
                      static_cast<long long>(save_.walletGems));
        renderer_->drawRect(ui.px(64), ui.px(268), ui.px(520), ui.px(54), panelDark, ui.px(16));
        renderer_->drawText(statsBuf, ui.px(84), ui.px(281), ui.px(22), cyan, 0);

        drawBtn(64, 355, 350, 82, "PLAY", {0.84f, 0.16f, 0.14f, 0.95f}, white, 40);
        drawBtn(64, 455, 350, 70, "SETTINGS", panelDark, white, 30);
        drawBtn(64, 542, 350, 70, "ABOUT", panelDark, white, 30);
        drawBtn(64, 629, 350, 70, "EXIT", {0.16f, 0.18f, 0.24f, 0.90f}, {0.85f, 0.88f, 0.94f, 1.0f}, 30);
    }

    // 6) Pause Menu
    if (screen_ == GameScreen::Paused) {
        float cx = ui.w * 0.5f;
        renderer_->drawRect(0, 0, ui.px(ui.w), ui.px(ui.h), {0.01f, 0.02f, 0.05f, 0.72f});
        renderer_->drawRect(ui.px(cx - 240), ui.px(180), ui.px(480), ui.px(540), {0.06f, 0.09f, 0.16f, 0.94f}, ui.px(24));
        renderer_->drawText("PAUSED", ui.px(cx), ui.px(220), ui.px(54), gold, 1);
        drawBtn(cx - 170, 320, 340, 74, "RESUME", {0.14f, 0.58f, 0.30f, 0.95f}, white, 32);
        drawBtn(cx - 170, 412, 340, 74, "RESTART", {0.82f, 0.36f, 0.12f, 0.95f}, white, 32);
        drawBtn(cx - 170, 504, 340, 74, "SETTINGS", panelDark, white, 32);
        drawBtn(cx - 170, 596, 340, 74, "HOME", {0.20f, 0.22f, 0.28f, 0.95f}, white, 32);
    }

    // 7) Game Over Screen
    if (screen_ == GameScreen::GameOver) {
        float cx = ui.w * 0.5f;
        renderer_->drawRect(0, 0, ui.px(ui.w), ui.px(ui.h), {0.03f, 0.01f, 0.02f, 0.78f});
        renderer_->drawRect(ui.px(cx - 320), ui.px(140), ui.px(640), ui.px(620), {0.07f, 0.09f, 0.15f, 0.95f}, ui.px(26));
        renderer_->drawText("CRASHED  -  GAME OVER", ui.px(cx), ui.px(180), ui.px(48), crimson, 1);
        if (newHighScoreThisRun_) {
            renderer_->drawText("NEW HIGH SCORE RECORD!", ui.px(cx), ui.px(245), ui.px(28), gold, 1);
        }

        char line[96];
        std::snprintf(line, sizeof(line), "FINAL SCORE:   %lld", static_cast<long long>(score_));
        renderer_->drawText(line, ui.px(cx), ui.px(310), ui.px(34), white, 1);
        std::snprintf(line, sizeof(line), "HIGHEST SCORE: %lld", static_cast<long long>(save_.highestScore));
        renderer_->drawText(line, ui.px(cx), ui.px(368), ui.px(32), gold, 1);
        std::snprintf(line, sizeof(line), "RACE DURATION: %s", formatTime(raceTime_).c_str());
        renderer_->drawText(line, ui.px(cx), ui.px(426), ui.px(30), cyan, 1);
        std::snprintf(line, sizeof(line), "DISTANCE: %.2f km   |   COINS: +%d   |   GEMS: +%d", distanceKm(), runCoins_, runGems_);
        renderer_->drawText(line, ui.px(cx), ui.px(484), ui.px(25), {0.86f, 0.90f, 0.98f, 1.0f}, 1);

        drawBtn(cx - 250, 650, 235, 78, "RESTART", {0.84f, 0.18f, 0.14f, 0.96f}, white, 32);
        drawBtn(cx + 15,  650, 235, 78, "HOME", {0.20f, 0.24f, 0.34f, 0.96f}, white, 32);
    }

    // 8) Settings Screen
    if (screen_ == GameScreen::Settings) {
        float cx = ui.w * 0.5f;
        renderer_->drawRect(0, 0, ui.px(ui.w), ui.px(ui.h), {0.01f, 0.02f, 0.06f, 0.84f});
        renderer_->drawRect(ui.px(cx - 340), ui.px(110), ui.px(680), ui.px(690), {0.06f, 0.09f, 0.16f, 0.96f}, ui.px(26));
        renderer_->drawText("SETTINGS", ui.px(cx), ui.px(142), ui.px(48), gold, 1);

        auto drawSettingRow = [&](float y, const char* label, const char* value, const Vec4& valCol) {
            renderer_->drawText(label, ui.px(cx - 280), ui.px(y + 12), ui.px(28), white, 0);
            drawBtn(cx + 60, y, 210, 56, value, {0.14f, 0.20f, 0.34f, 0.95f}, valCol, 24);
        };

        drawSettingRow(238, "SOUND EFFECTS", save_.soundEnabled ? "ON" : "OFF", save_.soundEnabled ? cyan : crimson);
        drawSettingRow(310, "MUSIC", save_.musicEnabled ? "ON" : "OFF", save_.musicEnabled ? cyan : crimson);
        drawSettingRow(382, "VIBRATION", save_.vibrationEnabled ? "ON" : "OFF", save_.vibrationEnabled ? cyan : crimson);

        static constexpr const char* kQualNames[4] = {"LOW", "MEDIUM", "HIGH", "ULTRA"};
        drawSettingRow(454, "GRAPHICS QUALITY", kQualNames[clamp(save_.graphicsQuality, 0, 3)], gold);

        static constexpr const char* kSteerNames[3] = {"BUTTONS", "SWIPE", "TILT"};
        drawSettingRow(526, "STEERING MODE", kSteerNames[clamp(save_.steeringMode, 0, 2)], gold);

        // Steering sensitivity slider
        renderer_->drawText("STEER SENSITIVITY", ui.px(cx - 280), ui.px(612), ui.px(28), white, 0);
        renderer_->drawRect(ui.px(cx + 60), ui.px(618), ui.px(210), ui.px(18), {0.16f, 0.20f, 0.28f, 1.0f}, ui.px(9));
        float normSens = clamp((save_.steeringSensitivity - 0.5f) / 1.5f, 0.0f, 1.0f);
        renderer_->drawRect(ui.px(cx + 60), ui.px(618), ui.px(210 * normSens), ui.px(18), cyan, ui.px(9));
        renderer_->drawRect(ui.px(cx + 60 + 210 * normSens - 12), ui.px(609), ui.px(24), ui.px(36), gold, ui.px(12));
        char sbuf[16];
        std::snprintf(sbuf, sizeof(sbuf), "%.2fx", save_.steeringSensitivity);
        renderer_->drawText(sbuf, ui.px(cx + 286), ui.px(612), ui.px(22), white, 0);

        drawBtn(cx - 140, 705, 280, 70, "BACK", {0.82f, 0.20f, 0.16f, 0.95f}, white, 30);
    }

    // 9) About Screen
    if (screen_ == GameScreen::About) {
        float cx = ui.w * 0.5f;
        renderer_->drawRect(0, 0, ui.px(ui.w), ui.px(ui.h), {0.01f, 0.02f, 0.06f, 0.84f});
        renderer_->drawRect(ui.px(cx - 380), ui.px(120), ui.px(760), ui.px(670), {0.06f, 0.09f, 0.16f, 0.96f}, ui.px(26));
        renderer_->drawText("ABOUT VICTOR EXTREME", ui.px(cx), ui.px(160), ui.px(44), gold, 1);
        renderer_->drawText("Version 1.0  |  3D Endless Coastal Combat Racing", ui.px(cx), ui.px(230), ui.px(26), cyan, 1);
        renderer_->drawText("Dodge highway traffic, outmaneuver police patrols,", ui.px(cx), ui.px(310), ui.px(25), white, 1);
        renderer_->drawText("evade helicopter attacks, and blast ahead with Nitro!", ui.px(cx), ui.px(350), ui.px(25), white, 1);
        renderer_->drawText("MOBILE: Tap Left/Right, Swipe, or Tilt (in Settings)", ui.px(cx), ui.px(430), ui.px(24), gold, 1);
        renderer_->drawText("KEYBOARD: A/D or Arrows Steer, F Fire, Shift Nitro, S Brake", ui.px(cx), ui.px(470), ui.px(23), white, 1);
        renderer_->drawText("100% OFFLINE  -  AD-FREE  -  NO TRACKING", ui.px(cx), ui.px(560), ui.px(26), {0.35f, 1.0f, 0.55f, 1.0f}, 1);
        drawBtn(cx - 140, 700, 280, 70, "BACK", {0.82f, 0.20f, 0.16f, 0.95f}, white, 30);
    }

    renderer_->endHud();
}

} // namespace vx
