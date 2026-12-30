#pragma once

#include "Spx90Types.h"
#include "ConverterEngine.h"
#include "Spx90Decoded.h"
#include "Ym3807LfoBank.h"
#include <vector>
#include <array>
#include <atomic>
#include <cmath>
#include <algorithm>

namespace aero {

class EqPanFreezeEngine {
public:
    static constexpr size_t kMaxFreezeSamples = 65536; // >2000 ms at 31.25 kHz
    static constexpr size_t kLookaheadSize = 8192;     // >170 ms at 48 kHz
    static constexpr size_t kLookaheadMask = kLookaheadSize - 1;

    EqPanFreezeEngine() {
        freezeBufL_.resize(kMaxFreezeSamples, 0.0f);
        freezeBufR_.resize(kMaxFreezeSamples, 0.0f);
        lookaheadBufL_.resize(kLookaheadSize, 0.0f);
        lookaheadBufR_.resize(kLookaheadSize, 0.0f);
    }

    void reset() {
        hpf_.reset();
        midPeak_.reset();
        highPeak_.reset();
        lpf_.reset();
        panLowEq_.reset();
        panHighEq_.reset();
        lfo_.reset();

        std::fill(freezeBufL_.begin(), freezeBufL_.end(), 0.0f);
        std::fill(freezeBufR_.begin(), freezeBufR_.end(), 0.0f);
        std::fill(lookaheadBufL_.begin(), lookaheadBufL_.end(), 0.0f);
        std::fill(lookaheadBufR_.begin(), lookaheadBufR_.end(), 0.0f);
        lookaheadWrite_ = 0;

        compEnv_ = 0.0f;
        sinceTrigger_ = 1.0e9f;
        adr_ = {};
        pan_ = {};
        eqDelayL_.clear();
        eqDelayR_.clear();
        freezeCountdown_ = -1;

        isRecordingFreeze_ = false;
        hasFrozenAudio_ = false;
        freezeWriteIdx_ = 0;
        freezeReadPos_ = 0.0;
        prevManualTrig_ = false;
        midiTriggered_.store(false, std::memory_order_relaxed);
    }

    void setConfig(BitDepthMode bitMode, RamModel ramModel) {
        bitMode_ = bitMode;
        ramModel_ = ramModel;
    }

    void triggerMidiNote(int midiNote, int velocity) {
        if (velocity > 0) {
            lastMidiNote_.store(midiNote, std::memory_order_relaxed);
            midiTriggered_.store(true, std::memory_order_relaxed);
        }
    }

    void processTick(AlgorithmType alg,
                     const std::array<float, kMaxProgramParams>& params,
                     float& l,
                     float& r,
                     float sampleRate = 31250.0f) {
        switch (alg) {
            case AlgorithmType::ParametricEQ:
                processParametricEq(params, l, r, sampleRate);
                break;
            case AlgorithmType::AutoPan:
                processAutoPan(params, l, r, sampleRate);
                break;
            case AlgorithmType::TriggeredPan:
                processTriggeredPan(params, l, r, sampleRate);
                break;
            case AlgorithmType::AdrNoiseGate:
                processAdrGate(params, l, r, sampleRate);
                break;
            case AlgorithmType::Compressor:
                processCompressor(params, l, r, sampleRate);
                break;
            case AlgorithmType::FreezeA:
                processFreeze(false, params, l, r, sampleRate);
                break;
            case AlgorithmType::FreezeB:
                processFreeze(true, params, l, r, sampleRate);
                break;
            default:
                break;
        }
        midiTriggered_.store(false, std::memory_order_relaxed);
    }

private:
    // #30: [0] HPF, [1] Mid Freq, [2] Mid G, [3] Mid Q, [4] Hi Freq, [5] Hi G, [6] Hi Q, [7] LPF, [8] Delay
    void processParametricEq(const std::array<float, kMaxProgramParams>& p,
                             float& l, float& r, float sr) {
        const float hpfFreq  = std::clamp(p[0], 20.0f, 1000.0f);
        const float midFreq  = std::clamp(p[1], 315.0f, 4000.0f);
        const float midGain  = std::clamp(p[2], -15.0f, 15.0f);
        const float midQ     = std::clamp(p[3], 0.5f, 5.0f);
        const float highFreq = std::clamp(p[4], 800.0f, 11000.0f);
        const float highGain = std::clamp(p[5], -15.0f, 15.0f);
        const float highQ    = std::clamp(p[6], 0.5f, 5.0f);
        const float lpfFreq  = std::clamp(p[7], 1000.0f, 12000.0f);
        const float delayMs  = std::clamp(p[8], 0.1f, 500.0f);

        if (hpfFreq > 25.0f) {
            hpf_.setHighPass(sr, hpfFreq, 0.707);
            hpf_.processStereo(l, r);
        }
        if (std::abs(midGain) > 0.1f) {
            midPeak_.setPeakingEq(sr, midFreq, midQ, midGain);
            midPeak_.processStereo(l, r);
        }
        if (std::abs(highGain) > 0.1f) {
            highPeak_.setPeakingEq(sr, highFreq, highQ, highGain);
            highPeak_.processStereo(l, r);
        }
        if (lpfFreq < 11500.0f) {
            lpf_.setLowPass(sr, lpfFreq, 0.707);
            lpf_.processStereo(l, r);
        }
        // 0.1 ms is the minimum setting and means no added delay
        const float ticks = std::clamp((delayMs - 0.1f) * 0.001f * sr, 0.0f, 24000.0f);
        eqDelayL_.write(l);
        eqDelayR_.write(r);
        l = eqDelayL_.readFrac(ticks);
        r = eqDelayR_.readFrac(ticks);
        eqDelayL_.advance();
        eqDelayR_.advance();
    }

    // #27 AUTO PAN
    void processAutoPan(const std::array<float, kMaxProgramParams>& p,
                        float& l, float& r, float sr) {
        const float speed = std::clamp(p[0], 0.1f, 20.0f);
        const int dir     = std::clamp(static_cast<int>(std::round(p[1])), 0, 2);
        const float depth = std::clamp(p[2], 0.0f, 100.0f) * 0.01f;
        const float lowG  = std::clamp(p[3], -15.0f, 15.0f);
        const float highG = std::clamp(p[4], -15.0f, 15.0f);

        LfoWaveform wave = LfoWaveform::Triangle;
        if (dir == 0) wave = LfoWaveform::SawUp;     // L -> R
        else if (dir == 1) wave = LfoWaveform::SawDown; // L <- R

        lfo_.setLfoConfig(0, speed, -1.0f, wave);
        lfo_.tick(sr);

        float panBipolar = lfo_.getOutput(0).bipolar * depth; // [-depth, +depth]
        float pan01 = 0.5f * (panBipolar + 1.0f);             // 0 = full L, 1 = full R

        float mono = 0.5f * (l + r);
        l = mono * std::cos(pan01 * 1.5707963f) * 1.414f;
        r = mono * std::sin(pan01 * 1.5707963f) * 1.414f;

        if (std::abs(lowG) > 0.1f || std::abs(highG) > 0.1f) {
            panLowEq_.setLowShelf(sr, 200.0, lowG);
            panHighEq_.setHighShelf(sr, 4000.0, highG);
            panLowEq_.processStereo(l, r);
            panHighEq_.processStereo(l, r);
        }
    }

    // Trigger level to linear threshold. PROVISIONAL mapping.
    static float triggerThreshold(float level) {
        // Same PROVISIONAL mapping as REVERB & GATE: even steps in dB, up to -4 dBFS at 100
        return std::pow(10.0f, ((std::clamp(level, 1.0f, 100.0f) - 100.0f) * 0.55f - 4.0f) / 20.0f);
    }

    // Shared trigger path: negative TRG DELAY delays the audio (look-ahead), positive delays the
    // trigger, and MASK blocks a new trigger for that long after the last one.
    bool detectTrigger(float& l, float& r, float level, float trgDlyMs, float maskMs, bool midi, float sr,
                       bool& held) {
        const float d = std::clamp(trgDlyMs, -100.0f, 100.0f);
        lookaheadBufL_[lookaheadWrite_] = l;
        lookaheadBufR_[lookaheadWrite_] = r;
        const auto audioDly = static_cast<size_t>(std::max(0.0f, -d) * 0.001f * sr);
        const auto trigDly  = static_cast<size_t>(std::max(0.0f, d) * 0.001f * sr);
        const size_t audioIdx = (lookaheadWrite_ - audioDly) & kLookaheadMask;
        const size_t trigIdx  = (lookaheadWrite_ - trigDly) & kLookaheadMask;
        lookaheadWrite_ = (lookaheadWrite_ + 1) & kLookaheadMask;

        const float det = std::max(std::abs(lookaheadBufL_[trigIdx]), std::abs(lookaheadBufR_[trigIdx]));
        held = !midi && det > triggerThreshold(level);
        const bool wants = midi ? midiTriggered_.load(std::memory_order_relaxed) : held;
        l = lookaheadBufL_[audioIdx];
        r = lookaheadBufR_[audioIdx];

        sinceTrigger_ = std::min(sinceTrigger_ + 1.0f, 1.0e9f);
        if (wants && sinceTrigger_ >= std::clamp(maskMs, 1.0f, 30000.0f) * 0.001f * sr) {
            sinceTrigger_ = 0.0f;
            return true;
        }
        return false;
    }

    static float stepFor(float ms, float sr) {
        return 1.0f / std::max(1.0f, std::clamp(ms, 1.0f, 32000.0f) * 0.001f * sr);
    }

    struct Envelope {
        int stage = 0;          // 0 idle, 1 attack, 2 decay / pan, 3 hold, 4 release
        float value = 0.0f;
        float position = 0.0f;
        float timer = 0.0f;
    };

    // #28: [0] Trg Level, [1] Trg Delay, [2] Mask, [3] Attack, [4] Panning, [5] Release,
    //      [6] Direction, [7] L/R Balance, [8] MIDI
    // PROVISIONAL behaviour: from the resting position (L/R Balance) move to the start side in ATTACK,
    // sweep across in PANNING, return to rest in RELEASE.
    void processTriggeredPan(const std::array<float, kMaxProgramParams>& p,
                             float& l, float& r, float sr) {
        bool held = false;
        if (detectTrigger(l, r, p[0], p[1], p[2], p[8] >= 0.5f, sr, held)) {
            pan_.stage = 1;
            pan_.value = 0.0f;
        }
        const int dir = std::clamp(static_cast<int>(std::round(p[6])), 0, 2);
        const float rest = std::clamp(p[7], 0.0f, 100.0f) * 0.01f;
        const float from = (dir == 1) ? 1.0f : 0.0f;
        const float to = 1.0f - from;

        float pos = rest;
        if (pan_.stage == 1) {
            pan_.value += stepFor(p[3], sr);
            pos = rest + (from - rest) * std::min(1.0f, pan_.value);
            if (pan_.value >= 1.0f) { pan_.stage = 2; pan_.value = 0.0f; }
        } else if (pan_.stage == 2) {
            pan_.value += stepFor(p[4], sr);
            const float x = std::min(1.0f, pan_.value);
            // L<->R goes across and back
            pos = (dir == 2) ? from + (to - from) * (1.0f - std::abs(2.0f * x - 1.0f)) : from + (to - from) * x;
            if (pan_.value >= 1.0f) { pan_.stage = 4; pan_.value = 0.0f; pan_.position = pos; }
        } else if (pan_.stage == 4) {
            pan_.value += stepFor(p[5], sr);
            pos = pan_.position + (rest - pan_.position) * std::min(1.0f, pan_.value);
            if (pan_.value >= 1.0f) pan_.stage = 0;
        }

        const float mono = 0.5f * (l + r);
        l = mono * std::cos(pos * 1.5707963f) * 1.414f;
        r = mono * std::sin(pos * 1.5707963f) * 1.414f;
    }

    // #18: [0] Trg Level, [1] Trg Delay, [2] Mask, [3] Attack, [4] Decay, [5] Decay Level,
    //      [6] Hold, [7] Release, [8] MIDI
    void processAdrGate(const std::array<float, kMaxProgramParams>& p,
                        float& l, float& r, float sr) {
        bool held = false;
        if (detectTrigger(l, r, p[0], p[1], p[2], p[8] >= 0.5f, sr, held)) {
            if (adr_.stage == 0 || adr_.stage == 4) adr_.stage = 1;
        }
        const float level = std::clamp(p[5], 0.0f, 100.0f) * 0.01f;
        const float holdSamples = std::clamp(p[6], 1.0f, 32000.0f) * 0.001f * sr;
        switch (adr_.stage) {
            case 1:
                adr_.value += stepFor(p[3], sr);
                if (adr_.value >= 1.0f) { adr_.value = 1.0f; adr_.stage = 2; }
                break;
            case 2:
                adr_.value -= stepFor(p[4], sr) * (1.0f - level);
                if (adr_.value <= level + 1.0e-6f || level >= 1.0f) {
                    adr_.value = level;
                    adr_.stage = 3;
                    adr_.timer = holdSamples;
                }
                break;
            case 3:
                if (held) adr_.timer = holdSamples;
                else if ((adr_.timer -= 1.0f) <= 0.0f) adr_.stage = 4;
                break;
            case 4:
                adr_.value -= stepFor(p[7], sr);
                if (adr_.value <= 0.0f) { adr_.value = 0.0f; adr_.stage = 0; }
                break;
            default:
                adr_.value = 0.0f;
                break;
        }
        l *= adr_.value;
        r *= adr_.value;
    }

    // #19 COMPRESSOR
    void processCompressor(const std::array<float, kMaxProgramParams>& p,
                           float& l, float& r, float sr) {
        const float sens   = std::clamp(p[0], 1.0f, 100.0f) * 0.01f;
        const float trgDly = std::clamp(p[1], -100.0f, 100.0f);
        const float atkMs  = std::clamp(p[2], 5.0f, 200.0f);
        const float relMs  = std::clamp(p[3], 10.0f, 2000.0f);

        lookaheadBufL_[lookaheadWrite_] = l;
        lookaheadBufR_[lookaheadWrite_] = r;
        int audioDlySamples = (trgDly < 0.0f) ? static_cast<int>(std::clamp(-trgDly, 0.0f, 100.0f) * 0.001f * sr) : 0;
        int trigDlySamples  = (trgDly > 0.0f) ? static_cast<int>(std::clamp( trgDly, 0.0f, 100.0f) * 0.001f * sr) : 0;
        size_t audioReadIdx = (lookaheadWrite_ - static_cast<size_t>(audioDlySamples)) & kLookaheadMask;
        size_t trigReadIdx  = (lookaheadWrite_ - static_cast<size_t>(trigDlySamples))  & kLookaheadMask;
        lookaheadWrite_ = (lookaheadWrite_ + 1) & kLookaheadMask;

        float peak = std::max(std::abs(lookaheadBufL_[trigReadIdx]), std::abs(lookaheadBufR_[trigReadIdx]));
        float atkCoeff = std::exp(-1.0f / std::max(1.0f, atkMs * 0.001f * sr));
        float relCoeff = std::exp(-1.0f / std::max(1.0f, relMs * 0.001f * sr));

        if (peak > compEnv_)
            compEnv_ = atkCoeff * compEnv_ + (1.0f - atkCoeff) * peak;
        else
            compEnv_ = relCoeff * compEnv_ + (1.0f - relCoeff) * peak;

        float thresh = std::max(0.05f, 0.65f * (1.0f - 0.8f * sens));
        float gain = 1.0f;
        if (compEnv_ > thresh) {
            float over = compEnv_ / thresh;
            gain = std::pow(over, -0.70f); // ~3.3:1 vintage digital compression curve
        }
        float makeup = 1.0f + 0.85f * sens;
        l = std::clamp(lookaheadBufL_[audioReadIdx] * gain * makeup, -1.0f, 1.0f);
        r = std::clamp(lookaheadBufR_[audioReadIdx] * gain * makeup, -1.0f, 1.0f);
    }

    // #25 FREEZE A: [0] Rec Mode, [1] Trg Delay, [2] Start, [3] End, [4] Input Trg, [5] Manual Trg
    // #26 FREEZE B: [0] Rec Mode, [1] Trg Delay, [2] Pitch, [3] Fine, [4] Base Key, [5] Manual Trg
    void processFreeze(bool isFreezeB,
                       const std::array<float, kMaxProgramParams>& p,
                       float& l, float& r, float sr) {
        const float ramScale = (ramModel_ == RamModel::Spx90_MkII) ? 4.0f : 1.0f;
        const bool autoMode  = (p[0] >= 0.5f);
        const float trgDly   = std::clamp(p[1], -100.0f, 100.0f);
        const bool inputTrg  = !isFreezeB && p[4] >= 0.5f;
        const bool manualTrg = (p[5] >= 0.5f);

        // A negative trigger delay records audio from just before the trigger
        lookaheadBufL_[lookaheadWrite_] = l;
        lookaheadBufR_[lookaheadWrite_] = r;
        const size_t preRoll = (lookaheadWrite_ - static_cast<size_t>(std::max(0.0f, -trgDly) * 0.001f * sr)) & kLookaheadMask;
        lookaheadWrite_ = (lookaheadWrite_ + 1) & kLookaheadMask;

        size_t maxBufSamples = static_cast<size_t>(std::min<double>(kMaxFreezeSamples - 2, 0.500 * ramScale * sr));
        size_t startIdx = 0;
        size_t endIdx = maxBufSamples;
        float pitchRatio = 1.0f;

        if (!isFreezeB) {
            float startMs = std::clamp(p[2], 0.0f, 450.0f) * ramScale;
            float endMs   = std::clamp(p[3], 10.0f, 500.0f) * ramScale;
            if (endMs <= startMs + 5.0f) endMs = startMs + 10.0f;
            startIdx = std::min(maxBufSamples - 16, static_cast<size_t>(startMs * 0.001f * sr));
            endIdx   = std::clamp(static_cast<size_t>(endMs * 0.001f * sr), startIdx + 16, maxBufSamples);
        } else {
            float semi = std::clamp(p[2], -12.0f, 12.0f);
            float fine = std::clamp(p[3], -100.0f, 100.0f);
            int baseKey = static_cast<int>(std::round(p[4]));
            int midiNote = lastMidiNote_.load(std::memory_order_relaxed);
            if (baseKey >= 36 && midiNote >= 0) {
                semi += static_cast<float>(midiNote - baseKey);
            }
            pitchRatio = std::pow(2.0f, (semi + fine * 0.01f) / 12.0f);
            pitchRatio = std::clamp(pitchRatio, 0.25f, 4.0f);
        }

        float peak = std::max(std::abs(l), std::abs(r));
        const bool midiTrig = midiTriggered_.load(std::memory_order_relaxed);
        const bool trigger = (manualTrg && !prevManualTrig_) || midiTrig ||
                             (inputTrg && autoMode && !isRecordingFreeze_ && !hasFrozenAudio_ && peak > 0.06f);
        prevManualTrig_ = manualTrg;
        if (trigger) freezeCountdown_ = static_cast<int>(std::max(0.0f, trgDly) * 0.001f * sr);

        if (freezeCountdown_ >= 0 && freezeCountdown_-- == 0) {
            isRecordingFreeze_ = true;
            freezeWriteIdx_ = 0;
            freezeReadPos_ = static_cast<double>(startIdx);
        }

        if (isRecordingFreeze_) {
            freezeBufL_[freezeWriteIdx_] = lookaheadBufL_[preRoll];
            freezeBufR_[freezeWriteIdx_] = lookaheadBufR_[preRoll];
            ++freezeWriteIdx_;
            if (freezeWriteIdx_ >= endIdx) {
                isRecordingFreeze_ = false;
                hasFrozenAudio_ = true;
            }
        }

        if (hasFrozenAudio_ || isRecordingFreeze_) {
            size_t validEnd = hasFrozenAudio_ ? endIdx : std::max<size_t>(startIdx + 1, freezeWriteIdx_);
            size_t i0 = static_cast<size_t>(freezeReadPos_);
            if (i0 >= validEnd) i0 = startIdx;
            size_t i1 = (i0 + 1 < validEnd) ? (i0 + 1) : startIdx;
            float frac = static_cast<float>(freezeReadPos_ - std::floor(freezeReadPos_));

            l = freezeBufL_[i0] * (1.0f - frac) + freezeBufL_[i1] * frac;
            r = freezeBufR_[i0] * (1.0f - frac) + freezeBufR_[i1] * frac;

            freezeReadPos_ += pitchRatio;
            if (freezeReadPos_ >= static_cast<double>(validEnd)) {
                freezeReadPos_ = static_cast<double>(startIdx) +
                                 std::fmod(freezeReadPos_ - static_cast<double>(startIdx),
                                           static_cast<double>(std::max<size_t>(1, validEnd - startIdx)));
            }
        }
    }

    BiquadFilter hpf_{}, midPeak_{}, highPeak_{}, lpf_{};
    BiquadFilter panLowEq_{}, panHighEq_{};
    Ym3807LfoBank lfo_;

    std::vector<float> freezeBufL_;
    std::vector<float> freezeBufR_;
    std::vector<float> lookaheadBufL_;
    std::vector<float> lookaheadBufR_;
    size_t lookaheadWrite_ = 0;

    float sinceTrigger_ = 1.0e9f;
    Envelope adr_{}, pan_{};
    decoded::DelayLine eqDelayL_{24000}, eqDelayR_{24000};
    int freezeCountdown_ = -1;
    float compEnv_ = 0.0f;

    bool isRecordingFreeze_ = false;
    bool hasFrozenAudio_ = false;
    size_t freezeWriteIdx_ = 0;
    double freezeReadPos_ = 0.0;
    bool prevManualTrig_ = false;

    std::atomic<int> lastMidiNote_{60};
    std::atomic<bool> midiTriggered_{false};
    BitDepthMode bitMode_ = BitDepthMode::Linear16Bit;
    RamModel ramModel_ = RamModel::Spx90_MkI;
};

} // namespace aero
