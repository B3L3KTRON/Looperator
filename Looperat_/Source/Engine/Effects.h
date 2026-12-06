#pragma once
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
