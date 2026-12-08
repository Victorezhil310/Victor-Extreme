#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>

namespace vx {

struct AudioTelemetry {
    float speedKmh = 0.0f;
    float lateralSteer = 0.0f;
    bool nitroActive = false;
    bool braking = false;
    bool playing = false;
    bool paused = false;
    float chopperProximity = 0.0f; // 0..1
    float chopperPan = 0.0f;       // -1..1
};

class AudioSynth {
public:
    static constexpr int kSampleRate = 44100;

    AudioSynth();

    void setSettings(bool soundOn, bool musicOn);
    void updateTelemetry(const AudioTelemetry& t);

    void playCannon();
    void playExplosion(float intensity = 1.0f);
    void playCoin();
    void playGem();
    void playNearMiss();
    void playHit();
    void playClick();
    void playWarning();

    // Thread-safe audio callback mixer (interleaved float stereo [-1, 1])
    void mixInterleavedFloat(float* outStereo, int numFrames);
    void mixInterleavedInt16(int16_t* outStereo, int numFrames);

private:
    enum class VoiceType : uint8_t {
        Cannon,
        Explosion,
        Coin,
        Gem,
        NearMiss,
        Hit,
        Click,
        Warning,
    };

    struct Voice {
        bool active = false;
        VoiceType type = VoiceType::Click;
        float t = 0.0f;
        float duration = 0.2f;
        float intensity = 1.0f;
        float phase = 0.0f;
    };

    void spawnVoice(VoiceType type, float duration, float intensity);
    float nextNoise();

    std::atomic<bool> soundOn_{true};
    std::atomic<bool> musicOn_{true};

    std::mutex mutex_;
    AudioTelemetry telemetry_{};
    Voice voices_[20]{};
    uint32_t rng_ = 0x91A2B3C4u;

    // Continuous oscillators
    double enginePhase_ = 0.0;
    double engineSubPhase_ = 0.0;
    double rotorPhase_ = 0.0;
    double musicTime_ = 0.0;
    float lpNoise1_ = 0.0f;
    float lpNoise2_ = 0.0f;
    float screechEnv_ = 0.0f;
    float nitroEnv_ = 0.0f;
    float engineSmoothRpm_ = 0.2f;
};

} // namespace vx
