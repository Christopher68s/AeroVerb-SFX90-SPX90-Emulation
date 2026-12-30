#pragma once

#include "Spx90Types.h"
#include "Spx90Decoded.h"
#include "ConverterEngine.h"
#include <array>
#include <atomic>
#include <cmath>
#include <algorithm>

namespace aero {

// Reverb (#1-4, #20), early reflections (#5, #6) and gate reverbs (#16, #17), built on the
// structures measured from real units (Spx90Decoded.h). All are mono in, stereo out.
class ReverbEngine {
public:
    void reset() {
        for (auto& v : reverbs_) v.clear();
        for (auto& v : reflections_) v.clear();
        preDelay_.clear();
        hpf_.reset();
        lpf_.reset();
        gateEnv_ = 0.0f;
        gateTimer_ = 0.0f;
        lastReverb_ = lastReflection_ = -1;
        midiTriggered_.store(false, std::memory_order_relaxed);
    }

    void setLatencyTicks(float ticks) { latencyTicks_ = ticks; }
    void triggerMidiNote(int, int velocity) {
        if (velocity > 0) midiTriggered_.store(true, std::memory_order_relaxed);
    }

    void processTick(AlgorithmType alg,
                     const std::array<float, kMaxProgramParams>& p,
                     float& l, float& r, float sr = 31250.0f) {
        switch (alg) {
            case AlgorithmType::RevHall:       processReverb(0, p, l, r, sr); break;
            case AlgorithmType::RevRoom:       processReverb(1, p, l, r, sr); break;
            case AlgorithmType::RevVocal:      processReverb(2, p, l, r, sr); break;
            case AlgorithmType::RevPlate:      processReverb(3, p, l, r, sr); break;
            case AlgorithmType::EarlyRef1:     processReflections(false, p, l, r, sr); break;
            case AlgorithmType::EarlyRef2:
            case AlgorithmType::GateReverb:
            case AlgorithmType::ReverseGate:   processReflections(true, p, l, r, sr); break;
            case AlgorithmType::ReverbAndGate: processReverbAndGate(p, l, r, sr); break;
            default: break;
        }
        midiTriggered_.store(false, std::memory_order_relaxed);
    }

private:
    // DELAY, HPF and LPF act on the input, as the decoded structures expect.
    float conditionInput(float x, float delayMs, float hpfHz, float lpfHz, float sr) {
        if (hpfHz > 25.0f) {
            hpf_.setHighPass(sr, hpfHz, 0.707);
            x = hpf_.processL(x);
        }
        if (lpfHz < 11500.0f) {
            lpf_.setLowPass(sr, lpfHz, 0.707);
            x = lpf_.processL(x);
        }
        preDelay_.write(x);
        const float ticks = std::clamp(delayMs * 0.001f * sr - latencyTicks_, 0.0f, 20000.0f);
        const float y = preDelay_.readFrac(ticks);
        preDelay_.advance();
        return y;
    }

    void runReverb(int index, float time, float high, float x, float& l, float& r) {
        auto& rev = reverbs_[static_cast<size_t>(index)];
        if (index != lastReverb_) {
            if (lastReverb_ >= 0) rev.clear();
            lastReverb_ = index;
            cachedTime_ = -1.0f;
        }
        if (time != cachedTime_ || high != cachedHigh_) {
            cachedTime_ = time;
            cachedHigh_ = high;
            rev.setTime(time);
            // PROVISIONAL: the table value was fitted at the factory HIGH. Away from it, damping
            // rises as HIGH falls.
            static constexpr float kFactoryHigh[5] = {0.6f, 0.7f, 0.5f, 0.7f, 0.6f};
            static constexpr float kFittedDamping[5] = {0.35f, 0.30f, 0.385f, 0.33f, 0.40f};
            rev.setDamping(kFittedDamping[index] + (kFactoryHigh[index] - high) * 0.6f);
        }
        rev.tick(x, l, r);
        l *= kReverbLevel[index];
        r *= kReverbLevel[index];
    }

    // #1-4: [0] Rev Time, [1] High, [2] Delay, [3] HPF, [4] LPF
    void processReverb(int index, const std::array<float, kMaxProgramParams>& p,
                       float& l, float& r, float sr) {
        const float x = conditionInput(0.5f * (l + r), std::clamp(p[2], 0.1f, 50.0f), p[3], p[4], sr);
        runReverb(index, std::clamp(p[0], 0.3f, 99.0f), std::clamp(p[1], 0.1f, 1.0f), x, l, r);
    }

    // #20: [0] Time, [1] High, [2] Delay, [3] HPF, [4] LPF, [5] Trg Level, [6] Hold, [7] Release, [8] MIDI
    void processReverbAndGate(const std::array<float, kMaxProgramParams>& p,
                              float& l, float& r, float sr) {
        const float in = 0.5f * (l + r);
        const bool midi = p[8] >= 0.5f;
        const bool trig = midi ? midiTriggered_.load(std::memory_order_relaxed)
                               : std::abs(in) > triggerThreshold(p[5]);
        if (trig) {
            gateEnv_ = 1.0f;
            gateTimer_ = std::clamp(p[6], 1.0f, 32000.0f) * 0.001f * sr;
        } else if (gateTimer_ > 0.0f) {
            gateTimer_ -= 1.0f;
        } else {
            gateEnv_ = std::max(0.0f, gateEnv_ - 1.0f / std::max(1.0f, std::clamp(p[7], 1.0f, 32000.0f) * 0.001f * sr));
        }
        const float x = conditionInput(in, std::clamp(p[2], 0.1f, 50.0f), p[3], p[4], sr);
        runReverb(4, std::clamp(p[0], 0.3f, 99.0f), std::clamp(p[1], 0.1f, 1.0f), x, l, r);
        l *= gateEnv_;
        r *= gateEnv_;
    }

    // #5, #6, #16, #17: [0] Type, [1] Room Size, [2] Liveness, [3] Delay, [4] HPF, [5] LPF
    void processReflections(bool diffuse, const std::array<float, kMaxProgramParams>& p,
                            float& l, float& r, float sr) {
        const int type = std::clamp(static_cast<int>(std::round(p[0])), 0, 3);
        // PLATE was not recorded. PROVISIONAL: the HALL pattern, tightened.
        const int table = (type == 3) ? 0 : type;
        const float size = std::clamp(p[1], 0.1f, 20.0f) * (type == 3 ? 0.72f : 1.0f);
        const float liveness = std::clamp(p[2], 0.0f, 10.0f);
        const int index = table * 2 + (diffuse ? 1 : 0);
        auto& refl = reflections_[static_cast<size_t>(index)];
        if (index != lastReflection_) {
            if (lastReflection_ >= 0) refl.clear();
            lastReflection_ = index;
            cachedSize_ = -1.0f;
        }
        if (size != cachedSize_ || liveness != cachedLiveness_) {
            cachedSize_ = size;
            cachedLiveness_ = liveness;
            refl.setRoomSize(size);
            refl.setLiveness(liveness);
        }
        const float x = conditionInput(0.5f * (l + r), std::clamp(p[3], 0.1f, 400.0f), 20.0f /* no HPF */, p[5], sr);
        refl.tick(x, l, r);
        l *= kReflectionLevel;
        r *= kReflectionLevel;
    }

    static float triggerThreshold(float level) {
        // PROVISIONAL mapping of TRG LEVEL: even steps in dB, -58 dBFS at 1 up to -4 dBFS at 100
        return std::pow(10.0f, ((std::clamp(level, 1.0f, 100.0f) - 100.0f) * 0.55f - 4.0f) / 20.0f);
    }

    // Output trims so each structure sits near unity broadband level
    static constexpr float kReverbLevel[5] = {0.20f, 0.20f, 0.20f, 0.25f, 0.15f};
    static constexpr float kReflectionLevel = 0.30f;

    std::array<decoded::Reverb, 5> reverbs_{
        decoded::Reverb(decoded::kHall), decoded::Reverb(decoded::kRoom), decoded::Reverb(decoded::kVocal),
        decoded::Reverb(decoded::kPlate), decoded::Reverb(decoded::kReverbAndGate)};
    // [table * 2 + diffuse]
    std::array<decoded::Reflections, 6> reflections_{
        decoded::Reflections(decoded::kReflHall, false),    decoded::Reflections(decoded::kReflHall, true),
        decoded::Reflections(decoded::kReflRandom, false),  decoded::Reflections(decoded::kReflRandom, true),
        decoded::Reflections(decoded::kReflReverse, false), decoded::Reflections(decoded::kReflReverse, true)};

    decoded::DelayLine preDelay_{24000};
    BiquadFilter hpf_{}, lpf_{};
    float latencyTicks_ = 0.0f;
    float gateEnv_ = 0.0f, gateTimer_ = 0.0f;
    float cachedTime_ = -1.0f, cachedHigh_ = -1.0f, cachedSize_ = -1.0f, cachedLiveness_ = -1.0f;
    int lastReverb_ = -1, lastReflection_ = -1;
    std::atomic<bool> midiTriggered_{false};
};

} // namespace aero
