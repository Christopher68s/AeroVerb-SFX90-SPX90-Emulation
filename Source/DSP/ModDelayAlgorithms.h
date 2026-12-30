#pragma once

#include "Spx90Types.h"
#include "Ym3807LfoBank.h"
#include "DramBuffer.h"
#include "ConverterEngine.h"
#include "Spx90Decoded.h"
#include <array>
#include <atomic>
#include <cmath>
#include <algorithm>

namespace aero {

class ModDelayEngine {
public:
    void reset() {
        dram_.clear();
        symphonic_.clear();
        lfoBank_.reset();
        // Configure 6 multi-phase LFOs for Symphonic / Chorus / Flanger
        lfoBank_.setLfoConfig(0, 0.7f, 0.000f, LfoWaveform::Sine);
        lfoBank_.setLfoConfig(1, 0.7f, 0.333f, LfoWaveform::Sine);
        lfoBank_.setLfoConfig(2, 0.7f, 0.667f, LfoWaveform::Sine);
        lfoBank_.setLfoConfig(3, 0.7f, 0.167f, LfoWaveform::Sine);
        lfoBank_.setLfoConfig(4, 0.7f, 0.500f, LfoWaveform::Sine);
        lfoBank_.setLfoConfig(5, 0.7f, 0.833f, LfoWaveform::Sine);
        // Triangle LFOs for Phasing / Flange B
        lfoBank_.setLfoConfig(6, 0.5f, 0.000f, LfoWaveform::Triangle);
        lfoBank_.setLfoConfig(7, 0.5f, 0.250f, LfoWaveform::Triangle);

        fbStateL_ = fbStateR_ = 0.0f;
        lpDampL_ = lpDampR_ = 0.0f;
        vibEnv_ = 0.0f;
        vibRampSamples_ = 0.0f;
        lowEq_.reset();
        highEq_.reset();
        for (auto& s : phaserStateL_) s = 0.0f;
        for (auto& s : phaserStateR_) s = 0.0f;
    }

    void setLatencyTicks(float ticks) { latencyTicks_ = ticks; }

    void setConfig(BitDepthMode bitMode, RamModel ramModel) {
        dram_.setConfig(bitMode, ramModel);
        ramModel_ = ramModel;
    }

    void triggerMidiNote(int, int velocity) {
        if (velocity > 0) midiTriggered_.store(true, std::memory_order_relaxed);
    }

    // Process one stereo sample at 31.25 kHz (returns wet signal in l, r)
    void processTick(AlgorithmType alg,
                     const std::array<float, kMaxProgramParams>& params,
                     float& l,
                     float& r,
                     float sampleRate = 31250.0f) {
        const float ramScale = (ramModel_ == RamModel::Spx90_MkII) ? 4.0f : 1.0f;

        switch (alg) {
            case AlgorithmType::Symphonic:
                processSymphonic(params, l, r, sampleRate);
                break;
            case AlgorithmType::ChorusA:
            case AlgorithmType::ChorusB:
                processChorus(alg == AlgorithmType::ChorusB, params, l, r, sampleRate);
                break;
            case AlgorithmType::StereoFlangeA:
            case AlgorithmType::StereoFlangeB:
                processFlanger(alg == AlgorithmType::StereoFlangeB, params, l, r, sampleRate);
                break;
            case AlgorithmType::StereoPhasing:
                processPhaser(params, l, r, sampleRate);
                break;
            case AlgorithmType::Tremolo:
                processTremolo(params, l, r, sampleRate);
                break;
            case AlgorithmType::DelayVibrato:
                processDelayVibrato(params, l, r, sampleRate);
                break;
            case AlgorithmType::DelayLR:
                processDelayLR(params, l, r, sampleRate, ramScale, false);
                break;
            case AlgorithmType::StereoEcho:
                processDelayLR(params, l, r, sampleRate, ramScale, true);
                break;
            default:
                break;
        }
    }

private:
    // #15 SYMPHONIC: [0] Mod Freq, [1] Mod Depth. 0.7 Hz / 50 % is the recorded setting;
    // how other settings scale the two sweeps is PROVISIONAL.
    void processSymphonic(const std::array<float, kMaxProgramParams>& p,
                          float& l, float& r, float) {
        const float rate  = std::clamp(p[0], 0.1f, 20.0f) / 0.7f;
        const float depth = std::clamp(p[1], 0.0f, 100.0f) / 50.0f;
        symphonic_.tick(0.5f * (l + r), rate, depth, l, r);
    }

    // #11 CHORUS A & #12 CHORUS B
    void processChorus(bool isChorusB,
                       const std::array<float, kMaxProgramParams>& p,
                       float& l, float& r, float sr) {
        const float modFreq = std::clamp(p[0], 0.1f, 20.0f);
        const float dmDepth = std::clamp(p[1], 0.0f, 100.0f) * 0.01f;
        const float baseDly = std::clamp(p[2], 0.1f, 50.0f);
        const float amDepth = std::clamp(p[3], 0.0f, 100.0f) * 0.01f;
        const float lowG    = std::clamp(p[4], -15.0f, 15.0f);
        const float highG   = std::clamp(p[5], -15.0f, 15.0f);

        lfoBank_.setLfoFrequency(0, modFreq);
        lfoBank_.setLfoFrequency(1, modFreq * (isChorusB ? 1.08f : 1.0f));
        lfoBank_.setLfoFrequency(2, modFreq * 0.93f);
        lfoBank_.tick(sr);

        dram_.writeStereo(l, r);

        float sweepMs = std::min(baseDly * 0.85f, 6.0f) * dmDepth;
        const auto& lfo0 = lfoBank_.getOutput(0);
        const auto& lfo1 = lfoBank_.getOutput(1);
        const auto& lfo2 = lfoBank_.getOutput(2);

        float dlyL1 = baseDly + lfo0.bipolar * sweepMs;
        float dlyR1 = baseDly - lfo0.bipolar * sweepMs; // Quadrature/inverted stereo
        float dlyL2 = baseDly * 1.35f + lfo1.bipolar * sweepMs * 0.8f;
        float dlyR2 = baseDly * 1.35f + lfo2.bipolar * sweepMs * 0.8f;

        float amL = 1.0f - amDepth * 0.5f * lfo0.unipolar;
        float amR = 1.0f - amDepth * 0.5f * (1.0f - lfo0.unipolar);

        const float directL = l, directR = r;
        float wetL = isChorusB
            ? 0.55f * (dram_.readL(DramBuffer::msToSamples(dlyL1, sr)) + dram_.readL(DramBuffer::msToSamples(dlyL2, sr))) * amL
            : dram_.readL(DramBuffer::msToSamples(dlyL1, sr)) * amL;
        float wetR = isChorusB
            ? 0.55f * (dram_.readR(DramBuffer::msToSamples(dlyR1, sr)) + dram_.readR(DramBuffer::msToSamples(dlyR2, sr))) * amR
            : dram_.readR(DramBuffer::msToSamples(dlyR1, sr)) * amR;

        dram_.advanceWriteHead();

        // BALANCE is 100 % at the factory, so the program carries its own direct sound
        wetL = 0.5f * (directL + wetL);
        wetR = 0.5f * (directR + wetR);

        if (std::abs(lowG) > 0.1f || std::abs(highG) > 0.1f) {
            lowEq_.setLowShelf(sr, 200.0, lowG);
            highEq_.setHighShelf(sr, 4000.0, highG);
            lowEq_.processStereo(wetL, wetR);
            highEq_.processStereo(wetL, wetR);
        }

        l = wetL;
        r = wetR;
    }

    // #9 STEREO FLANGE A & #10 STEREO FLANGE B
    void processFlanger(bool isFlangeB,
                        const std::array<float, kMaxProgramParams>& p,
                        float& l, float& r, float sr) {
        const float modFreq  = std::clamp(p[0], 0.1f, 20.0f);
        const float modDepth = std::clamp(p[1], 0.0f, 100.0f) * 0.01f;
        const float modDelay = std::clamp(p[2], 0.1f, 50.0f);
        const float fbGain   = std::clamp(p[3], -99.0f, 99.0f) * 0.0095f;

        int lfoIdxL = isFlangeB ? 6 : 0;
        int lfoIdxR = isFlangeB ? 7 : 3;
        lfoBank_.setLfoFrequency(lfoIdxL, modFreq);
        lfoBank_.setLfoFrequency(lfoIdxR, modFreq);
        lfoBank_.tick(sr);

        float inL = std::clamp(l + fbStateL_ * fbGain, -1.5f, 1.5f);
        float inR = std::clamp(r + fbStateR_ * fbGain, -1.5f, 1.5f);
        dram_.writeStereo(inL, inR);

        float sweepMs = std::max(0.2f, modDelay * 2.5f) * modDepth;
        float dlyL = std::max(0.1f, modDelay + lfoBank_.getOutput(lfoIdxL).unipolar * sweepMs);
        float dlyR = std::max(0.1f, modDelay + (1.0f - lfoBank_.getOutput(lfoIdxR).unipolar) * sweepMs);

        float wetL = dram_.readL(DramBuffer::msToSamples(dlyL, sr));
        float wetR = dram_.readR(DramBuffer::msToSamples(dlyR, sr));
        dram_.advanceWriteHead();

        fbStateL_ = wetL;
        fbStateR_ = wetR;

        if (isFlangeB) {
            const float lowG  = std::clamp(p[4], -15.0f, 15.0f);
            const float highG = std::clamp(p[5], -15.0f, 15.0f);
            if (std::abs(lowG) > 0.1f || std::abs(highG) > 0.1f) {
                lowEq_.setLowShelf(sr, 200.0, lowG);
                highEq_.setHighShelf(sr, 4000.0, highG);
                lowEq_.processStereo(wetL, wetR);
                highEq_.processStereo(wetL, wetR);
            }
        }

        l = wetL;
        r = wetR;
    }

    // #13 STEREO PHASING: [0] Mod Freq, [1] Mod Depth, [2] Mod Delay. A short swept delay against
    // the direct sound, the two sides in opposite directions.
    void processPhaser(const std::array<float, kMaxProgramParams>& p,
                       float& l, float& r, float sr) {
        const float modFreq  = std::clamp(p[0], 0.1f, 20.0f);
        const float modDepth = std::clamp(p[1], 0.0f, 100.0f) * 0.01f;
        const float modDelay = std::clamp(p[2], 0.1f, 8.0f);

        lfoBank_.setLfoFrequency(6, modFreq);
        lfoBank_.tick(sr);
        const float sweep = (2.0f * lfoBank_.getOutput(6).unipolar - 1.0f) * modDepth * 0.9f;

        dram_.writeStereo(l, r);
        const float wetL = dram_.readL(DramBuffer::msToSamples(modDelay * (1.0f + sweep), sr));
        const float wetR = dram_.readR(DramBuffer::msToSamples(modDelay * (1.0f - sweep), sr));
        dram_.advanceWriteHead();
        l = 0.5f * (l + wetL);
        r = 0.5f * (r + wetR);
    }

    // #14 TREMOLO: [0] Mod Freq, [1] Mod Depth, [2] Low G, [3] High G
    void processTremolo(const std::array<float, kMaxProgramParams>& p,
                        float& l, float& r, float sr) {
        const float modFreq = std::clamp(p[0], 0.1f, 20.0f);
        const float depth   = std::clamp(p[1], 0.0f, 100.0f) * 0.01f;
        const float lowG    = std::clamp(p[2], -15.0f, 15.0f);
        const float highG   = std::clamp(p[3], -15.0f, 15.0f);

        lfoBank_.setLfoFrequency(0, modFreq);
        lfoBank_.tick(sr);
        const float gain = 1.0f - depth * lfoBank_.getOutput(0).unipolar;
        l *= gain;
        r *= gain;

        if (std::abs(lowG) > 0.1f || std::abs(highG) > 0.1f) {
            lowEq_.setLowShelf(sr, 200.0, lowG);
            highEq_.setHighShelf(sr, 4000.0, highG);
            lowEq_.processStereo(l, r);
            highEq_.processStereo(l, r);
        }
    }

    // #29 DELAY VIBRATO: [0] Trg Level, [1] Delay, [2] Rise Time, [3] Speed, [4] Depth, [5] MIDI
    void processDelayVibrato(const std::array<float, kMaxProgramParams>& p,
                             float& l, float& r, float sr) {
        const float level = std::clamp(p[0], 1.0f, 100.0f) * 0.01f;
        const float delay = std::clamp(p[1], 0.0f, 30000.0f) * 0.001f * sr;
        const float rise  = std::max(1.0f, std::clamp(p[2], 1.0f, 32000.0f) * 0.001f * sr);
        const float speed = std::clamp(p[3], 0.1f, 20.0f);
        const float depth = std::clamp(p[4], 0.0f, 100.0f) * 0.01f;
        const bool midi   = p[5] >= 0.5f;

        const float peak = std::max(std::abs(l), std::abs(r));
        const bool above = peak > 0.25f * level * level;
        const bool start = midi ? midiTriggered_.exchange(false) : (above && vibEnv_ < 0.5f * peak);
        vibEnv_ = std::max(peak, 0.999f * vibEnv_);
        if (start) vibRampSamples_ = 0.0f;
        else vibRampSamples_ = std::min(vibRampSamples_ + 1.0f, delay + rise);
        const float ramp = std::clamp((vibRampSamples_ - delay) / rise, 0.0f, 1.0f);

        lfoBank_.setLfoFrequency(0, speed);
        lfoBank_.tick(sr);

        dram_.writeStereo(l, r);
        constexpr float kBaseMs = 2.5f;
        const float dlyMs = kBaseMs + lfoBank_.getOutput(0).bipolar * (kBaseMs * 0.7f * depth * ramp);
        const float samples = DramBuffer::msToSamples(dlyMs, sr);
        l = dram_.readL(samples);
        r = dram_.readR(samples);
        dram_.advanceWriteHead();
    }

    // #7 DELAY L,R & #8 STEREO ECHO
    void processDelayLR(const std::array<float, kMaxProgramParams>& p,
                        float& l, float& r, float sr, float ramScale, bool isEcho) {
        const float maxMs = (isEcho ? 250.0f : 500.0f) * ramScale;
        const float dlyL_ms = std::clamp(p[0] * ramScale, 0.1f, maxMs);
        const float fbL     = std::clamp(p[1], -99.0f, 99.0f) * 0.0095f;
        const float dlyR_ms = std::clamp(p[2] * ramScale, 0.1f, maxMs);
        const float fbR     = std::clamp(p[3], -99.0f, 99.0f) * 0.0095f;
        const float highDamp = std::clamp(p[4], 0.1f, 1.0f);

        // The converters add their own delay, so take it out of the programmed time
        float tapL = dram_.readL(DramBuffer::msToSamples(dlyL_ms, sr) - latencyTicks_);
        float tapR = dram_.readR(DramBuffer::msToSamples(dlyR_ms, sr) - latencyTicks_);

        // 1-pole high-frequency damping filter inside the delay feedback loop (HIGH = 0.1 dark .. 1.0 bright)
        float dampCoeff = 0.12f + 0.86f * highDamp;
        lpDampL_ += dampCoeff * (tapL - lpDampL_);
        lpDampR_ += dampCoeff * (tapR - lpDampR_);

        // Stereo Echo has subtle cross-coupling between L and R feedback loops
        float fbSigL = isEcho ? (0.90f * lpDampL_ + 0.10f * lpDampR_) : lpDampL_;
        float fbSigR = isEcho ? (0.90f * lpDampR_ + 0.10f * lpDampL_) : lpDampR_;

        dram_.writeStereo(std::clamp(l + fbSigL * fbL, -1.5f, 1.5f),
                          std::clamp(r + fbSigR * fbR, -1.5f, 1.5f));
        dram_.advanceWriteHead();

        l = lpDampL_;
        r = lpDampR_;
    }

    DramBuffer dram_;
    decoded::Symphonic symphonic_;
    float latencyTicks_ = 0.0f;
    std::atomic<bool> midiTriggered_{false};
    Ym3807LfoBank lfoBank_;
    RamModel ramModel_ = RamModel::Spx90_MkI;

    float fbStateL_ = 0.0f, fbStateR_ = 0.0f;
    float lpDampL_ = 0.0f, lpDampR_ = 0.0f;
    float vibEnv_ = 0.0f;
    float vibRampSamples_ = 0.0f;
    BiquadFilter lowEq_{};
    BiquadFilter highEq_{};
    std::array<float, 6> phaserStateL_{};
    std::array<float, 6> phaserStateR_{};
};

} // namespace aero
