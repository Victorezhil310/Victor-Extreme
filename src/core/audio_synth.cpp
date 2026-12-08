#include "audio_synth.hpp"
#include "math.hpp"
#include <algorithm>
#include <cmath>

namespace vx {

AudioSynth::AudioSynth() = default;

void AudioSynth::setSettings(bool soundOn, bool musicOn) {
    soundOn_.store(soundOn, std::memory_order_relaxed);
    musicOn_.store(musicOn, std::memory_order_relaxed);
}

void AudioSynth::updateTelemetry(const AudioTelemetry& t) {
    std::lock_guard<std::mutex> lock(mutex_);
    telemetry_ = t;
}

void AudioSynth::spawnVoice(VoiceType type, float duration, float intensity) {
    if (!soundOn_.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_) {
        if (!v.active) {
            v.active = true;
            v.type = type;
            v.t = 0.0f;
            v.duration = duration;
            v.intensity = intensity;
            v.phase = 0.0f;
            return;
        }
    }
    // Overwrite oldest voice
    voices_[0] = Voice{true, type, 0.0f, duration, intensity, 0.0f};
}

void AudioSynth::playCannon()    { spawnVoice(VoiceType::Cannon, 0.14f, 0.72f); }
void AudioSynth::playExplosion(float intensity) { spawnVoice(VoiceType::Explosion, 0.85f, clamp(intensity, 0.4f, 1.4f)); }
void AudioSynth::playCoin()      { spawnVoice(VoiceType::Coin, 0.22f, 0.65f); }
void AudioSynth::playGem()       { spawnVoice(VoiceType::Gem, 0.34f, 0.75f); }
void AudioSynth::playNearMiss()  { spawnVoice(VoiceType::NearMiss, 0.26f, 0.68f); }
void AudioSynth::playHit()       { spawnVoice(VoiceType::Hit, 0.32f, 0.90f); }
void AudioSynth::playClick()     { spawnVoice(VoiceType::Click, 0.06f, 0.48f); }
void AudioSynth::playWarning()   { spawnVoice(VoiceType::Warning, 0.20f, 0.55f); }

float AudioSynth::nextNoise() {
    uint32_t x = rng_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_ = x;
    return (static_cast<float>(x & 0xFFFFu) / 32768.0f) - 1.0f;
}

void AudioSynth::mixInterleavedFloat(float* outStereo, int numFrames) {
    const bool sOn = soundOn_.load(std::memory_order_relaxed);
    const bool mOn = musicOn_.load(std::memory_order_relaxed);

    AudioTelemetry tel{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        tel = telemetry_;
    }

    const float dt = 1.0f / static_cast<float>(kSampleRate);

    // 6-gear virtual transmission RPM curve for authentic V8 shift sound
    float spdNorm = clamp(tel.speedKmh / 280.0f, 0.0f, 1.0f);
    float gearPhase = std::fmod(spdNorm * 5.2f, 1.0f);
    float targetRpm = tel.playing ? (0.34f + 0.50f * gearPhase + 0.28f * spdNorm + (tel.nitroActive ? 0.24f : 0.0f)) : 0.20f;
    if (tel.paused) targetRpm = 0.0f;

    for (int i = 0; i < numFrames; ++i) {
        float L = 0.0f;
        float R = 0.0f;
        float noise = nextNoise();
        lpNoise1_ = lerp(lpNoise1_, noise, 0.08f);
        lpNoise2_ = lerp(lpNoise2_, noise, 0.25f);

        // 1) Engine + Wind + Tire Screech + Nitro + Helicopter Rotor (when Sound On)
        if (sOn && !tel.paused) {
            engineSmoothRpm_ = lerp(engineSmoothRpm_, targetRpm, 0.0008f);
            float engVol = tel.playing ? 0.20f : 0.08f;
            float baseHz = 44.0f + engineSmoothRpm_ * 145.0f;
            enginePhase_ += static_cast<double>(baseHz * dt);
            engineSubPhase_ += static_cast<double>((baseHz * 0.5f) * dt);
            if (enginePhase_ > 1.0) enginePhase_ -= 1.0;
            if (engineSubPhase_ > 1.0) engineSubPhase_ -= 1.0;

            float p1 = static_cast<float>(enginePhase_ * kTwoPi);
            float p0 = static_cast<float>(engineSubPhase_ * kTwoPi);
            float engWave = 0.45f * std::sin(p0)
                          + 0.35f * std::sin(p1)
                          + 0.22f * std::sin(p1 * 2.0f + 0.3f)
                          + 0.14f * std::tanh(1.8f * std::sin(p1 * 3.0f))
                          + 0.10f * lpNoise1_;
            L += engWave * engVol;
            R += engWave * engVol;

            // Nitro jet plasma roar + turbo whistle
            float nitroTarget = (tel.playing && tel.nitroActive) ? 1.0f : 0.0f;
            nitroEnv_ = lerp(nitroEnv_, nitroTarget, 0.002f);
            if (nitroEnv_ > 0.01f) {
                float turboWhine = std::sin(p1 * 12.0f) * 0.05f;
                float roar = (lpNoise2_ * 0.28f + lpNoise1_ * 0.22f + turboWhine) * nitroEnv_;
                L += roar;
                R += roar;
            }

            // Road / coastal wind ambience
            if (tel.playing) {
                float windVol = 0.04f + 0.09f * spdNorm;
                L += lpNoise1_ * windVol;
                R += lpNoise1_ * windVol * 0.94f;
            }

            // Tire screech on sharp steering swerves or braking
            float slipTarget = (tel.playing && (std::abs(tel.lateralSteer) > 0.55f || tel.braking)) ? 1.0f : 0.0f;
            screechEnv_ = lerp(screechEnv_, slipTarget, 0.0015f);
            if (screechEnv_ > 0.02f) {
                float squeal = std::sin(static_cast<float>(musicTime_) * kTwoPi * 960.0f + lpNoise2_ * 3.0f) * 0.06f;
                L += squeal * screechEnv_;
                R += squeal * screechEnv_;
            }

            // Spatial Attack Helicopter rotor chop
            if (tel.playing && tel.chopperProximity > 0.02f) {
                rotorPhase_ += static_cast<double>(16.5f * dt);
                if (rotorPhase_ > 1.0) rotorPhase_ -= 1.0;
                float chopPulse = std::pow(0.5f + 0.5f * std::sin(static_cast<float>(rotorPhase_ * kTwoPi)), 3.0f);
                float rotorSig = (lpNoise1_ * 0.55f + std::sin(static_cast<float>(rotorPhase_ * kTwoPi) * 2.0f) * 0.25f) * chopPulse * tel.chopperProximity * 0.26f;
                float panL = clamp(0.5f - tel.chopperPan * 0.4f, 0.1f, 0.9f);
                float panR = 1.0f - panL;
                L += rotorSig * panL * 1.4f;
                R += rotorSig * panR * 1.4f;
            }
        }

        // 2) Active One-Shot SFX Voices
        if (sOn) {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto& v : voices_) {
                if (!v.active) continue;
                v.t += dt;
                if (v.t >= v.duration) {
                    v.active = false;
                    continue;
                }
                float env = 1.0f - (v.t / v.duration);
                float s = 0.0f;
                switch (v.type) {
                case VoiceType::Cannon: {
                    float f = lerp(460.0f, 110.0f, v.t / v.duration);
                    v.phase += f * dt;
                    s = (std::sin(v.phase * kTwoPi) * 0.45f + lpNoise2_ * 0.65f) * std::pow(env, 1.8f);
                    break;
                }
                case VoiceType::Explosion: {
                    float f = lerp(115.0f, 32.0f, clamp(v.t / 0.35f, 0.0f, 1.0f));
                    v.phase += f * dt;
                    s = (std::sin(v.phase * kTwoPi) * 0.65f + lpNoise1_ * 0.85f + lpNoise2_ * 0.35f) * std::pow(env, 1.5f);
                    break;
                }
                case VoiceType::Coin: {
                    float f = (v.t < 0.07f) ? 1046.5f : 1567.98f;
                    v.phase += f * dt;
                    s = std::sin(v.phase * kTwoPi) * std::pow(env, 1.3f) * 0.42f;
                    break;
                }
                case VoiceType::Gem: {
                    float f = (v.t < 0.09f) ? 1174.6f : ((v.t < 0.18f) ? 1480.0f : 1975.5f);
                    v.phase += f * dt;
                    s = (std::sin(v.phase * kTwoPi) + 0.35f * std::sin(v.phase * kTwoPi * 2.0f)) * std::pow(env, 1.2f) * 0.35f;
                    break;
                }
                case VoiceType::NearMiss: {
                    float f = lerp(680.0f, 220.0f, v.t / v.duration);
                    v.phase += f * dt;
                    s = (lpNoise2_ * 0.55f + std::sin(v.phase * kTwoPi) * 0.25f) * std::sin(env * kPi);
                    break;
                }
                case VoiceType::Hit: {
                    float f = lerp(180.0f, 48.0f, v.t / v.duration);
                    v.phase += f * dt;
                    s = (std::tanh(std::sin(v.phase * kTwoPi) * 2.5f) * 0.55f + lpNoise2_ * 0.65f) * env;
                    break;
                }
                case VoiceType::Click: {
                    v.phase += 880.0f * dt;
                    s = std::sin(v.phase * kTwoPi) * std::pow(env, 2.2f) * 0.35f;
                    break;
                }
                case VoiceType::Warning: {
                    float f = (std::fmod(v.t, 0.10f) < 0.05f) ? 1320.0f : 990.0f;
                    v.phase += f * dt;
                    s = std::sin(v.phase * kTwoPi) * env * 0.32f;
                    break;
                }
                }
                s *= v.intensity;
                L += s;
                R += s;
            }
        }

        // 3) Synthesized High-Energy Synthwave Racing Music (136 BPM, pause-softened)
        musicTime_ += static_cast<double>(dt);
        if (mOn) {
            float mVol = tel.paused ? 0.04f : (tel.playing ? 0.14f : 0.11f);
            const double beatLen = 60.0 / 136.0; // ~0.441s per beat
            double beatPos = std::fmod(musicTime_, beatLen * 16.0);
            int step = static_cast<int>(beatPos / (beatLen * 0.25)); // 16th-note index [0..63]
            double stepT = std::fmod(beatPos, beatLen * 0.25) / (beatLen * 0.25);

            // Driving Minor Pentatonic / Synthwave Progression (E minor -> C -> D -> B)
            static constexpr float kRoots[4] = { 82.41f, 65.41f, 73.42f, 61.74f };
            static constexpr float kArpMul[8] = { 2.0f, 2.5f, 3.0f, 4.0f, 3.0f, 2.5f, 3.56f, 3.0f };
            int bar = (step / 16) & 3;
            float root = kRoots[bar];

            // Punchy pulsing synth bass on every 16th note
            float bassEnv = std::pow(1.0f - static_cast<float>(stepT), 1.6f);
            float bassFreq = root * ((step & 1) ? 1.0f : 1.0f);
            float bass = std::tanh(2.1f * std::sin(static_cast<float>(musicTime_ * kTwoPi * bassFreq))) * bassEnv * 0.42f;

            // Arpeggiated lead
            float arpFreq = root * kArpMul[step & 7] * 2.0f;
            float arpEnv = std::pow(1.0f - static_cast<float>(stepT), 1.15f);
            float arp = (std::sin(static_cast<float>(musicTime_ * kTwoPi * arpFreq)) * 0.6f
                       + std::sin(static_cast<float>(musicTime_ * kTwoPi * arpFreq * 2.0f)) * 0.2f) * arpEnv * 0.24f;

            // Four-on-the-floor kick + offbeat hi-hat
            float beatFrac = static_cast<float>(std::fmod(musicTime_, beatLen) / beatLen);
            float kickEnv = std::exp(-beatFrac * 16.0f);
            float kickFreq = lerp(130.0f, 44.0f, clamp(beatFrac * 4.5f, 0.0f, 1.0f));
            float kick = std::sin(static_cast<float>(beatFrac * beatLen * kTwoPi * kickFreq)) * kickEnv * 0.55f;
            float hat = ((step % 4) == 2) ? (noise - lpNoise2_) * std::exp(-static_cast<float>(stepT) * 14.0f) * 0.18f : 0.0f;

            float musicL = (bass + kick + arp * 1.10f + hat * 0.8f) * mVol;
            float musicR = (bass + kick + arp * 0.90f + hat * 1.2f) * mVol;
            L += musicL;
            R += musicR;
        }

        // Soft limiter to prevent clipping
        outStereo[i * 2 + 0] = std::tanh(L);
        outStereo[i * 2 + 1] = std::tanh(R);
    }
}

void AudioSynth::mixInterleavedInt16(int16_t* outStereo, int numFrames) {
    float buf[512];
    int offset = 0;
    while (offset < numFrames) {
        int chunk = std::min(256, numFrames - offset);
        mixInterleavedFloat(buf, chunk);
        for (int i = 0; i < chunk * 2; ++i) {
            float s = clamp(buf[i], -1.0f, 1.0f);
            outStereo[(offset * 2) + i] = static_cast<int16_t>(s * 32760.0f);
        }
        offset += chunk;
    }
}

} // namespace vx
