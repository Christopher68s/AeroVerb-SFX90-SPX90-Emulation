#pragma once
// SPX90 effect structures measured from recordings of real units. No JUCE, no Yamaha ROM data.
//
// Sources: Sound Energy "SPX90 Factory Programs Impulse Response" (programs 1-6, 16, 17, 20)
//          Gearspace SPX90II clips with matching dry take (programs 15 and 23)
//
// Everything runs once per 31.25 kHz tick: one mono sample in, stereo out, effect only.
// Delays are in 31.25 kHz samples. Apply DELAY, HPF and LPF to the input before calling.
//
// CONFIRMED  tap positions, comb and all-pass lengths, pitch window and crossfade, Symphonic sweeps.
// FITTED     gains and damping, at the recorded settings only.
// PROVISIONAL  anything marked so below: a sensible guess for settings that were not recorded.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace aero::decoded {

constexpr float kTickRate = 31250.0f;

class DelayLine {
public:
    explicit DelayLine(int minWords = 1) {
        std::size_t n = 1;
        while (n < static_cast<std::size_t>(minWords) + 2) n <<= 1;
        buf_.assign(n, 0.0f);
        mask_ = n - 1;
    }
    void clear() { std::fill(buf_.begin(), buf_.end(), 0.0f); }
    void write(float x) { buf_[pos_ & mask_] = x; }
    void advance() { ++pos_; }
    // 0 = the sample written this tick
    float read(int delay) const { return buf_[(pos_ - static_cast<std::size_t>(delay)) & mask_]; }
    float readFrac(float delay) const {
        const int i = static_cast<int>(delay);
        const float f = delay - static_cast<float>(i);
        return read(i) * (1.0f - f) + read(i + 1) * f;
    }

private:
    std::vector<float> buf_;
    std::size_t mask_ = 0, pos_ = 0;
};

class AllPass {
public:
    AllPass(int length, float gain) : line_(length), length_(length), gain_(gain) {}
    void clear() { line_.clear(); }
    float tick(float x) {
        const float delayed = line_.read(length_);
        const float v = x + gain_ * delayed;
        line_.write(v);
        line_.advance();
        return delayed - gain_ * v;
    }

private:
    DelayLine line_;
    int length_;
    float gain_;
};

// ---------------------------------------------------------------------------------------------
// Reverbs: programs 1-4, and 20 (which uses the HALL structure)
// Two early reflections per side + four damped combs with separate L/R taps + series all-passes.
// ---------------------------------------------------------------------------------------------
struct ReverbTable {
    std::array<int, 2> secondEarly;                 // L, R. The first early reflection is at 0 on both sides
    std::array<int, 2> sharedAllPass;               // 0 = not used
    std::array<int, 2> sideAllPass;                 // L, R
    std::array<int, 4> combLength;
    std::array<std::array<int, 4>, 2> combTap;      // [side][comb]
    std::array<float, 2> secondEarlyGain;           // relative to the first
    std::array<float, 4> combGain;                  // relative to the first early reflection
    float damping;                                  // one-pole coefficient fitted at the recorded HIGH
};

inline constexpr ReverbTable kHall  {{343, 390}, {569, 388}, {512, 507}, {1793, 2262, 2642, 2924},
    {{{596, 882, 1231, 1738}, {622, 955, 1276, 1693}}}, {1.22f, 1.30f}, {1.07f, 1.18f, 1.25f, 1.27f}, 0.35f};
inline constexpr ReverbTable kRoom  {{344, 391}, {569, 388}, {512, 507}, {1175, 1354, 1584, 1876},
    {{{748, 1168, 1429, 1658}, {749, 1234, 1376, 1660}}}, {1.25f, 1.34f}, {1.50f, 1.57f, 1.65f, 1.75f}, 0.30f};
inline constexpr ReverbTable kVocal {{500, 532}, {692, 0}, {610, 587}, {1720, 2149, 2344, 2558},
    {{{667, 853, 1101, 1437}, {677, 919, 1173, 1388}}}, {1.07f, 1.16f}, {1.24f, 1.34f, 1.39f, 1.43f}, 0.385f};
inline constexpr ReverbTable kPlate {{156, 187}, {480, 446}, {263, 274}, {765, 856, 1175, 1395},
    {{{460, 495, 700, 821}, {421, 526, 654, 850}}}, {1.06f, 1.12f}, {0.68f, 0.72f, 0.80f, 0.86f}, 0.33f};
// Program 20 as recorded: same delays as HALL, combs louder against the early reflections
inline constexpr ReverbTable kReverbAndGate {{343, 390}, {569, 388}, {512, 507}, {1793, 2262, 2642, 2924},
    {{{596, 882, 1231, 1738}, {622, 955, 1276, 1693}}}, {1.21f, 1.31f}, {1.92f, 2.12f, 2.24f, 2.33f}, 0.40f};

class Reverb {
public:
    explicit Reverb(const ReverbTable& t)
        : t_(t), early_(600), sideL_(t.sideAllPass[0], kGain), sideR_(t.sideAllPass[1], kGain) {
        for (int len : t.sharedAllPass)
            if (len > 0) shared_.emplace_back(len, kGain);
        for (int len : t.combLength) combs_.emplace_back(len);
        damping_ = t.damping;
        setTime(2.0f);
    }
    void clear() {
        early_.clear(); sideL_.clear(); sideR_.clear();
        for (auto& a : shared_) a.clear();
        for (auto& c : combs_) c.clear();
        lp_.fill(0.0f);
    }
    void setTime(float seconds) {
        for (std::size_t i = 0; i < 4; ++i)
            feedback_[i] = std::pow(10.0f, -3.0f * static_cast<float>(t_.combLength[i]) / (kTickRate * std::max(0.1f, seconds)));
    }
    // One-pole damping, 0 = none. The tables hold the values fitted to the recordings.
    // How the HIGH parameter maps to this is NOT solved yet.
    void setDamping(float p) { damping_ = std::clamp(p, 0.0f, 0.95f); }

    void tick(float x, float& left, float& right) {
        early_.write(x);
        const float eL = x + t_.secondEarlyGain[0] * early_.read(t_.secondEarly[0]);
        const float eR = x + t_.secondEarlyGain[1] * early_.read(t_.secondEarly[1]);
        early_.advance();

        float d = x;
        for (auto& a : shared_) d = a.tick(d);

        float sL = 0.0f, sR = 0.0f;
        for (std::size_t i = 0; i < 4; ++i) {
            const float in = d + feedback_[i] * combs_[i].read(t_.combLength[i]);
            lp_[i] += (1.0f - damping_) * (in - lp_[i]);
            combs_[i].write(lp_[i]);
            sL += t_.combGain[i] * combs_[i].read(t_.combTap[0][i]);
            sR += t_.combGain[i] * combs_[i].read(t_.combTap[1][i]);
            combs_[i].advance();
        }
        left  = eL + sideL_.tick(sL);
        right = eR + sideR_.tick(sR);
    }

private:
    static constexpr float kGain = 0.70f;
    const ReverbTable t_;
    DelayLine early_;
    std::vector<AllPass> shared_;
    AllPass sideL_, sideR_;
    std::vector<DelayLine> combs_;
    std::array<float, 4> feedback_{}, lp_{};
    float damping_ = 0.35f;
};

// ---------------------------------------------------------------------------------------------
// Early reflections: programs 5, 6, 16, 17. 13 taps per side.
// EARLY REF 1 is the taps alone. EARLY REF 2, GATE REVERB and REVERSE GATE add two all-passes.
// GATE REVERB and REVERSE GATE have no envelope gate: the pattern simply ends.
// ---------------------------------------------------------------------------------------------
struct ReflectionTable {
    std::array<std::array<int, 13>, 2> time;
    std::array<std::array<float, 13>, 2> gain;
    float recordedRoomSize;
    int sharedAllPass;
    std::array<int, 2> sideAllPass;
};

inline constexpr ReflectionTable kReflHall {
    {{{0, 136, 286, 456, 663, 986, 1190, 1518, 1717, 2006, 2329, 2792, 2998},
      {0, 162, 319, 448, 686, 954, 1230, 1558, 1686, 2049, 2312, 2778, 3030}}},
    {{{1.00f, 0.97f, 0.92f, -0.89f, 0.85f, -0.83f, -0.79f, 0.75f, -0.70f, 0.65f, 0.61f, 0.59f, -0.53f},
      {1.00f, 0.97f, 0.91f, -0.89f, 0.84f, -0.82f, -0.79f, 0.74f, -0.69f, 0.65f, 0.60f, 0.58f, -0.52f}}},
    2.0f, 656, {414, 420}};
inline constexpr ReflectionTable kReflRandom {
    {{{0, 656, 1030, 1592, 1891, 2342, 2666, 3124, 3500, 3906, 4567, 4986, 5297},
      {0, 673, 1052, 1587, 1906, 2321, 2692, 3151, 3480, 3934, 4556, 4977, 5318}}},
    {{{1.00f, 0.93f, 0.85f, -0.95f, 0.74f, 0.79f, -0.68f, -0.82f, -0.59f, -0.66f, -0.74f, 0.65f, 0.53f},
      {1.00f, 0.93f, 0.85f, -0.93f, 0.74f, 0.79f, -0.68f, -0.82f, -0.58f, -0.66f, -0.74f, 0.65f, 0.52f}}},
    2.0f, 181, {270, 275}};
inline constexpr ReflectionTable kReflReverse {
    {{{0, 566, 866, 1184, 1503, 1876, 2290, 2598, 3021, 3144, 3511, 3732, 3958},
      {0, 592, 899, 1176, 1526, 1844, 2330, 2638, 2990, 3187, 3494, 3718, 3990}}},
    {{{0.04f, 0.06f, -0.10f, -0.11f, 0.16f, 0.20f, 0.27f, -0.34f, 0.38f, 0.47f, 0.60f, -0.85f, 1.00f},
      {0.04f, 0.06f, -0.09f, -0.12f, 0.16f, 0.20f, 0.26f, -0.36f, 0.39f, 0.48f, 0.61f, -0.86f, 1.00f}}},
    3.3f, 181, {270, 275}};

class Reflections {
public:
    // diffuse = false for EARLY REF 1, true for programs 6, 16 and 17
    Reflections(const ReflectionTable& t, bool diffuse)
        : t_(t), diffuse_(diffuse), line_(65536),
          shared_(t.sharedAllPass, kGain), sideL_(t.sideAllPass[0], kGain), sideR_(t.sideAllPass[1], kGain) {
        setRoomSize(t.recordedRoomSize);
    }
    void clear() { line_.clear(); shared_.clear(); sideL_.clear(); sideR_.clear(); }
    // PROVISIONAL away from the recorded size: straight-line scaling, as Yamaha's manual graph suggests
    void setRoomSize(float size) {
        const float k = size / t_.recordedRoomSize;
        for (std::size_t s = 0; s < 2; ++s)
            for (std::size_t i = 0; i < 13; ++i)
                pos_[s][i] = std::min(65000, static_cast<int>(std::lround(static_cast<float>(t_.time[s][i]) * k)));
    }
    // PROVISIONAL: only LIVENESS 5 was recorded. 5 leaves the measured gains alone; higher
    // values lift the later reflections and lower values pull them down.
    void setLiveness(float liveness) {
        for (std::size_t i = 0; i < 13; ++i) {
            const float pos = static_cast<float>(t_.time[0][i]) / static_cast<float>(t_.time[0][12]);
            trim_[i] = std::pow(10.0f, 0.06f * (liveness - 5.0f) * (pos - 0.5f));
        }
    }
    void tick(float x, float& left, float& right) {
        line_.write(diffuse_ ? shared_.tick(x) : x);
        std::array<float, 2> out{};
        for (std::size_t s = 0; s < 2; ++s)
            for (std::size_t i = 0; i < 13; ++i) out[s] += t_.gain[s][i] * trim_[i] * line_.read(pos_[s][i]);
        line_.advance();
        left  = diffuse_ ? sideL_.tick(out[0]) : out[0];
        right = diffuse_ ? sideR_.tick(out[1]) : out[1];
    }

private:
    static constexpr float kGain = 0.60f;
    const ReflectionTable t_;
    bool diffuse_;
    DelayLine line_;
    AllPass shared_, sideL_, sideR_;
    std::array<std::array<int, 13>, 2> pos_{};
    std::array<float, 13> trim_{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
};

// ---------------------------------------------------------------------------------------------
// Pitch change voice: programs 21-24. One read head at a time with a short linear crossfade.
// Measured on PITCH CHANGE C at +8 and -8 cents.
// ---------------------------------------------------------------------------------------------
class PitchVoice {
public:
    static constexpr float kHop = 806.0f;        // 25.8 ms between splices
    static constexpr float kFade = 70.0f;        // about 2.2 ms crossfade
    static constexpr float kMinDelay = 381.0f;   // 12.2 ms, may include a little recording latency

    void clear() { phase_ = 0.0f; }
    // Call after writing this tick's input to 'line'. extraDelay = the DELAY parameter in samples.
    float tick(const DelayLine& line, float cents, float extraDelay = 0.0f) {
        phase_ += (1.0f - std::pow(2.0f, cents / 1200.0f)) / kHop;
        phase_ -= std::floor(phase_);
        return head(line, phase_ * kHop, extraDelay) + head(line, (phase_ + 1.0f) * kHop, extraDelay);
    }

private:
    static float head(const DelayLine& line, float offset, float extraDelay) {
        const float rise = offset / kFade, fall = (kHop + kFade - offset) / kFade;
        const float g = std::clamp(std::min(rise, fall), 0.0f, 1.0f);
        return g > 0.0f ? g * line.readFrac(kMinDelay + extraDelay + offset) : 0.0f;
    }
    float phase_ = 0.0f;
};

// ---------------------------------------------------------------------------------------------
// SYMPHONIC: program 15. Three voices: one in both outputs, one left only, one right only.
// Each voice's delay = centre + fast sine + slow sine. The side voices sit exactly 3/8 of a cycle
// before and after the shared voice, on both sines. Measured on patch 15 of an SPX90II.
// ---------------------------------------------------------------------------------------------
class Symphonic {
public:
    // The unit's modulation chip steps its rates in units of 31250 / 2^20 Hz.
    static constexpr float kRateUnit = kTickRate / 1048576.0f;   // 0.0298 Hz
    static constexpr float kFastHz   = 22.0f * kRateUnit;        // 0.656 Hz with MOD.FRQ at 0.7
    static constexpr float kSlowHz   = 2.0f * kRateUnit;         // 0.060 Hz, 11 times slower

    Symphonic() : line_(1024) {}
    void clear() { line_.clear(); fast_ = slow_ = 0.0; }
    void setPhases(double fast, double slow) { fast_ = fast; slow_ = slow; }

    // rate and depth: 1.0 = as recorded. How the panel's MOD.FRQ and MOD.DEPTH map to them is
    // PROVISIONAL, because only one setting was recorded.
    void tick(float x, float rate, float depth, float& left, float& right) {
        line_.write(x);
        const float shared = voice(0.0, depth);
        left  = kVoiceGain * (shared + voice(-0.375, depth));
        right = kVoiceGain * (shared + voice(0.375, depth));
        line_.advance();
        fast_ += static_cast<double>(rate * kFastHz) / kTickRate;
        slow_ += static_cast<double>(rate * kSlowHz) / kTickRate;
        fast_ -= std::floor(fast_);
        slow_ -= std::floor(slow_);
    }

private:
    static constexpr float kVoiceGain = 0.577f;
    static constexpr float kCentreMs = 4.43f;    // includes roughly 0.3 ms of converter latency
    static constexpr float kFastMs = 1.55f;
    static constexpr float kSlowMs = 2.625f;
    float voice(double offset, float depth) const {
        constexpr double kTwoPi = 6.283185307179586;
        const float ms = kCentreMs + depth * (kFastMs * static_cast<float>(std::sin(kTwoPi * (fast_ + offset)))
                                            + kSlowMs * static_cast<float>(std::sin(kTwoPi * (slow_ + offset))));
        return line_.readFrac(std::max(0.032f, ms) * 0.001f * kTickRate);
    }
    DelayLine line_;
    double fast_ = 0.0, slow_ = 0.0;
};

} // namespace aero::decoded
