#pragma once

#include "Spx90Types.h"
#include "ConverterEngine.h"
#include "Spx90Decoded.h"
#include <array>
#include <atomic>
#include <cmath>
#include <algorithm>

namespace aero {

class PitchChangeEngine {
public:
    void reset() {
        lineL_.clear();
        lineR_.clear();
        voice1_.clear();
        voice2_.clear();
        fbL_ = fbR_ = 0.0f;
    }

    void setLatencyTicks(float ticks) { latencyTicks_ = ticks; }

    void setMidiNote(int midiNote, int velocity) {
        if (velocity > 0) {
            activeMidiNote_.store(midiNote, std::memory_order_relaxed);
        }
    }

    void processTick(AlgorithmType alg,
                     const std::array<float, kMaxProgramParams>& p,
                     float& l,
                     float& r,
                     float sampleRate = 31250.0f) {
        switch (alg) {
            case AlgorithmType::PitchChangeA:
            case AlgorithmType::PitchChangeD:   // Yamaha lists the same five parameters as A
                processPitchA(p, l, r, sampleRate);
                break;
            case AlgorithmType::PitchChangeB:
                processPitchB(p, l, r, sampleRate);
                break;
            case AlgorithmType::PitchChangeC:
                processPitchC(p, l, r, sampleRate);
                break;
            default:
                break;
        }
    }

private:
    // DELAY in samples. The voice's own minimum delay comes from the recording.
    float extraDelay(float ms, float sr) const {
        return std::max(-300.0f, (ms - 0.1f) * 0.001f * sr - latencyTicks_);
    }

    // #21 / #24: [0] Pitch, [1] Fine, [2] Delay, [3] Feedback, [4] Base Key
    void processPitchA(const std::array<float, kMaxProgramParams>& p,
                       float& l, float& r, float sr) {
        float semi         = std::clamp(p[0], -12.0f, 12.0f);
        const float fine   = std::clamp(p[1], -100.0f, 100.0f);
        const float dlyMs  = std::clamp(p[2], 0.1f, 400.0f);
        const float fbGain = std::clamp(p[3], -99.0f, 99.0f) * 0.009f;
        const int baseKey  = static_cast<int>(std::round(p[4]));

        const int midiNote = activeMidiNote_.load(std::memory_order_relaxed);
        if (baseKey >= 36 && midiNote >= 0) {
            semi = std::clamp(static_cast<float>(midiNote - baseKey), -24.0f, 24.0f);
        }

        lineL_.write(std::clamp(0.5f * (l + r) + fbL_ * fbGain, -1.5f, 1.5f));
        const float shifted = voice1_.tick(lineL_, semi * 100.0f + fine, extraDelay(dlyMs, sr));
        lineL_.advance();
        fbL_ = shifted;
        l = r = shifted;
    }

    // #22 PITCH CHANGE B: two voices, summed to mono
    void processPitchB(const std::array<float, kMaxProgramParams>& p,
                       float& l, float& r, float sr) {
        lineL_.write(0.5f * (l + r));
        const float v1 = voice1_.tick(lineL_, std::clamp(p[0], -12.0f, 12.0f) * 100.0f + std::clamp(p[1], -100.0f, 100.0f),
                                      extraDelay(std::clamp(p[2], 0.1f, 400.0f), sr));
        const float v2 = voice2_.tick(lineL_, std::clamp(p[3], -12.0f, 12.0f) * 100.0f + std::clamp(p[4], -100.0f, 100.0f),
                                      extraDelay(std::clamp(p[5], 0.1f, 400.0f), sr));
        lineL_.advance();
        l = r = 0.65f * (v1 + v2);
    }

    // #23 PITCH CHANGE C: voice L to the left, voice R to the right
    void processPitchC(const std::array<float, kMaxProgramParams>& p,
                       float& l, float& r, float sr) {
        lineL_.write(l);
        lineR_.write(r);
        l = voice1_.tick(lineL_, std::clamp(p[0], -12.0f, 12.0f) * 100.0f + std::clamp(p[1], -100.0f, 100.0f),
                         extraDelay(std::clamp(p[2], 0.1f, 400.0f), sr));
        r = voice2_.tick(lineR_, std::clamp(p[3], -12.0f, 12.0f) * 100.0f + std::clamp(p[4], -100.0f, 100.0f),
                         extraDelay(std::clamp(p[5], 0.1f, 400.0f), sr));
        lineL_.advance();
        lineR_.advance();
    }

    decoded::DelayLine lineL_{24000}, lineR_{24000};
    decoded::PitchVoice voice1_{}, voice2_{};
    float fbL_ = 0.0f, fbR_ = 0.0f;
    float latencyTicks_ = 0.0f;
    std::atomic<int> activeMidiNote_{-1};
};

} // namespace aero
