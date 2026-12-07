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

class MasterLimiter
{
public:
    void prepare (double sampleRate);
    void process (float* l, float* r, int n, bool enabled) noexcept;
    float getGainReductionDb() const noexcept { return grDb; }

private:
    double sr = 48000.0;
    float env = 1.0f, attackCoef = 0.0f, releaseCoef = 0.0f, grDb = 0.0f;
    std::vector<float> lookL, lookR;
    int lookPos = 0, lookLen = 64;
};

} // namespace lr
