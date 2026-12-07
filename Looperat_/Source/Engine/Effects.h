#pragma once
#include <array>
#include <atomic>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <vector>

namespace lr
{
/** Simple fractional stereo delay line. */
class StereoDelayLine
{
public:
    void prepare (double sampleRate, double maxSeconds);
    void clear();
    void write (float l, float r) noexcept;
    /** delayInSamples >= 1 */
    void read (double delayInSamples, float& l, float& r) const noexcept;

private:
    std::vector<float> bufL, bufR;
    int size = 1, writePos = 0;
};

/** DJ-mixer style 3-band kill EQ: Linkwitz-Riley 24 dB/oct crossovers at 250 Hz and 2.5 kHz
    (phase-compensated, so all bands at 0 dB sum flat), each band from full kill (-inf) to +6 dB.
    Sleeps when all bands sit at 0 dB and engages with a short crossfade (no clicks). */
class KillEq
{
public:
    void prepare (double sampleRate);
    void reset();
    /** band gains as linear factors (0 = kill, 1 = flat, 2 = +6 dB) */
    void setTargets (float lo, float mid, float hi) noexcept { tLo = lo; tMid = mid; tHi = hi; }
    void process (float& l, float& r) noexcept;
    static float knobToGain (float knob01, bool kill) noexcept; // 0 = kill, 0.5 = 0 dB, 1 = +6 dB

private:
    struct Svf { float g = 0, k = 1.41421f, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
                 void setup (double sr, double f);
                 void tick (float x, float& lp, float& hp) noexcept; };
    struct Lr4 { Svf a, b, c, d; // LP cascade (a,b) and HP cascade (c,d)
                 void setup (double sr, double f) { a.setup (sr, f); b.setup (sr, f); c.setup (sr, f); d.setup (sr, f); }
                 void split (float x, float& lo, float& hi) noexcept; };
    std::array<Lr4, 2> x1, x2, ap; // per channel: crossover 1, crossover 2, allpass for the low band
    float tLo = 1, tMid = 1, tHi = 1, gLo = 1, gMid = 1, gHi = 1, coef = 0.001f, engage = 0.0f, engageCoef = 0.001f;
};

/** Chamberlin/TPT style filter with switchable type, used inside delays and channels. */
class MorphFilter
{
public:
    enum Type { LowPass = 0, HighPass, BandPass, Notch };
    void prepare (double sampleRate);
    void reset();
    void set (Type t, float cutoffHz, float resonance) noexcept; // resonance 0..1
    void process (float& l, float& r) noexcept;
    /** Highest gain the current setting applies at any frequency (resonance peak).
        Feedback loops divide by this so they can never run away. */
    float getPeakGain() const noexcept { return (type == LowPass || type == HighPass) ? juce::jmax (1.0f, 1.0f / k) : 1.0f; }

private:
    double sr = 48000.0;
    Type type = LowPass;
    float g = 0.5f, k = 1.4f, a1 = 0, a2 = 0, a3 = 0;
    float ic1[2] {}, ic2[2] {};
};

/** The Dschihad "random delay" (efx1): tempo-synced single tap whose time, feedback,
    filter and pan are re-rolled on the beat grid. Freeze holds the buffer. */
class RandomDelay
{
public:
    void prepare (double sampleRate);
    void reset();

    struct Settings
    {
        float feedbackMax = 0.6f; // 0..0.95
        float randomness = 0.6f;  // probability of re-roll per grid step
        bool freeze = false;
        bool noTriplets = true;
        float returnLevel = 0.8f;
    };

    /** Adds the wet signal to outL/outR. inL/inR are the send bus. */
    void process (const float* inL, const float* inR, float* outL, float* outR, int n,
                  double beatStart, double beatsPerSample, double tempo, const Settings& s) noexcept;

private:
    void reroll (double tempo, const Settings& s) noexcept;
    StereoDelayLine line;
    MorphFilter filter;
    juce::Random rng;
    double sr = 48000.0;
    double targetDelay = 12000.0, currentDelay = 12000.0;
    float feedback = 0.4f, panL = 1.0f, panR = 1.0f;
    double nextRollBeat = 0.0;
};

/** "banddelay" (efx2): tempo-synced ping-pong delay with a band-pass in the feedback path. */
class BandDelay
{
public:
    void prepare (double sampleRate);
    void reset();
    struct Settings
    {
        double timeBeats = 0.75;
        float feedback = 0.6f;
        float freq = 0.5f; // 0..1 -> 150 Hz .. 6 kHz
        float returnLevel = 0.8f;
    };
    void process (const float* inL, const float* inR, float* outL, float* outR, int n,
                  double tempo, const Settings& s) noexcept;

private:
    StereoDelayLine line;
    MorphFilter filter;
    double sr = 48000.0, currentDelay = 12000.0;
};

/** Performance delay pad (Kaoss style): while the pad is touched (or HOLD is on) the master
    signal is fed into a tempo-synced ping-pong delay; on release only the echoes keep ringing.
    X = cutoff of the feedback filter, Y = feedback. */
class PadDelay
{
public:
    void prepare (double sampleRate);
    void reset();
    struct Settings
    {
        double timeBeats = 0.5;
        float feedback = 0.5f; // 0..1 (mapped to 0..0.97)
        float cutoff = 0.7f;   // 0..1 -> 150 Hz .. 16 kHz
        float pan = 0.5f;      // ping-pong width 0..1
        float volume = 0.8f;   // wet level
        bool inputOpen = false;
    };
    /** In-place on the master bus: adds the echoes to l/r. */
    void process (float* l, float* r, int n, double tempo, const Settings& s) noexcept;
    float getActivity() const noexcept { return activity; }

private:
    StereoDelayLine line;
    MorphFilter filter;
    double sr = 48000.0, currentDelay = 12000.0;
    float inGain = 0.0f, activity = 0.0f;
};

/** Reverb send (efx3 replacement for "snow"). */
class ReverbFx
{
public:
    void prepare (double sampleRate);
    void reset() { reverb.reset(); }
    void process (const float* inL, const float* inR, float* outL, float* outR, int n,
                  float size, float damping, float returnLevel, juce::AudioBuffer<float>& scratch) noexcept;

private:
    juce::Reverb reverb;
};

/** Brick-wall-ish master limiter with soft knee clip as last stage. */
/** Master bus compressor for live gigs – modelled on the classic VCA "bus glue" compressor
    (stepped ratio / attack / release incl. AUTO release) with the conveniences of modern
    mastering compressors: soft knee, sidechain high-pass, parallel MIX, makeup, GR history.
    Feed-forward, stereo-linked, zero latency (no look-ahead: it is played live). */
class BusCompressor
{
public:
    static const float ratios[4];        // 1.5 2 4 10
    static const float attacksMs[6];     // 0.1 0.3 1 3 10 30
    static const float releasesS[5];     // 0.1 0.3 0.6 1.2 AUTO(<0)
    static const float hpfHz[4];         // off 60 90 150

    struct Settings
    {
        bool enabled = false;
        float thresholdDb = -10.0f, ratio = 2.0f, attackMs = 10.0f, releaseS = -1.0f /* auto */;
        float kneeDb = 6.0f, makeupDb = 0.0f, mix = 1.0f, hpf = 90.0f;
    };

    void prepare (double sampleRate);
    void reset();
    void process (float* l, float* r, int n, const Settings& s) noexcept;

    float getGainReductionDb() const noexcept { return grMeter.load (std::memory_order_relaxed); }
    float getInputDb() const noexcept { return inMeter.load (std::memory_order_relaxed); }
    /** static curve (input dB -> output dB) for the UI */
    static float curve (float inDb, const Settings& s) noexcept;

    // GR history for the window (written on the audio thread, read by the UI)
    static constexpr int historySize = 256;
    std::array<std::atomic<float>, historySize> history {};
    std::atomic<int> historyPos { 0 };

private:
    double sr = 48000.0;
    float env = 0.0f;           // smoothed gain reduction (dB, <= 0)
    float sustain = 0.0f;       // auto release: how long we have been compressing
    float hpfState[2][2] {};    // sidechain 2-pole HP (two 1-pole stages) per channel
    float wetGain = 0.0f;       // smoothed on/off (click-free bypass)
    float makeupLin = 1.0f, mixS = 1.0f;
    int historyCounter = 0;
    float historyMin = 0.0f;
    std::atomic<float> grMeter { 0.0f }, inMeter { -120.0f };
};

/** Brickwall master limiter for live sets (modern mastering-limiter design):
    look-ahead with peak-hold + boxcar attack (no overshoot by design), inter-sample (true) peak
    detection, AUTO release, stereo link, input GAIN and output CEILING. Measures true peak and
    loudness (EBU R128 / ITU-R BS.1770 K-weighting: momentary 400 ms, short-term 3 s). */
class MasterLimiter
{
public:
    static const float releasesMs[6];   // 10 30 100 300 1000 AUTO(<0)
    static const float lookaheadsMs[3]; // 0.5 1.5 5

    struct Settings
    {
        bool enabled = true;
        float gainDb = 0.0f, ceilingDb = -0.5f, releaseMs = -1.0f, lookMs = 1.5f, link = 1.0f;
    };

    void prepare (double sampleRate);
    void reset();
    void process (float* l, float* r, int n, const Settings& s) noexcept;

    /** constant latency (samples) – the signal is always delayed, also in bypass (no jumps) */
    int getLatency() const noexcept { return lookLen + tpDelay; }
    float getGainReductionDb() const noexcept { return grDb.load (std::memory_order_relaxed); }
    float getTruePeakDb() const noexcept { return tpDb.load (std::memory_order_relaxed); }
    float getMomentaryLufs() const noexcept { return lufsM.load (std::memory_order_relaxed); }
    float getShortTermLufs() const noexcept { return lufsS.load (std::memory_order_relaxed); }
    float getMaxTruePeakDb() const noexcept { return tpMax.load (std::memory_order_relaxed); }
    void resetPeakHold() noexcept { tpMax.store (-120.0f); }

    static constexpr int historySize = 256;
    std::array<std::atomic<float>, historySize> historyGr {}, historyOut {};
    std::atomic<int> historyPos { 0 };

private:
    struct Chan
    {
        std::vector<float> delay;
        std::vector<float> holdVal; std::vector<int> holdIdx; int holdHead = 0, holdTail = 0;
        std::vector<float> box; double boxSum = 0.0; int boxPos = 0;
        float env = 1.0f;
        float hist[12] {}; int histPos = 0; // last input samples for the 4x true-peak interpolator
        // K-weighting biquads (state)
        float k1[2] {}, k2[2] {};
    };
    float truePeak (Chan& c, float x) noexcept;
    float holdMin (Chan& c, float v, int idx) noexcept;
    float kWeight (Chan& c, float x) noexcept;

    double sr = 48000.0;
    std::array<Chan, 2> ch;
    static constexpr int tpTaps = 12, tpPhases = 4;
    static constexpr int tpDelay = tpTaps / 2;   // group delay of the interpolator (input samples)
    float tpCoef[tpPhases][tpTaps] {};
    int lookLen = 72, maxLook = 512, writePos = 0, sampleIndex = 0;
    float gainS = 1.0f, sustain = 0.0f;
    // K-weighting coefficients
    float s1b0 = 1, s1b1 = 0, s1b2 = 0, s1a1 = 0, s1a2 = 0, s2a1 = 0, s2a2 = 0;
    // loudness: 100 ms blocks
    double blockSum = 0.0; int blockCount = 0, blockLen = 4800;
    std::array<double, 30> blocks {}; int blockPos = 0, blocksFilled = 0;
    int historyCounter = 0; float histGrMin = 0.0f, histOutMax = -120.0f;
    std::atomic<float> grDb { 0.0f }, tpDb { -120.0f }, tpMax { -120.0f }, lufsM { -70.0f }, lufsS { -70.0f };
};

} // namespace lr
