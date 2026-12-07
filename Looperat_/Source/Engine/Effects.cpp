#include "Effects.h"
#include <cmath>

namespace lr
{
//==============================================================================
void StereoDelayLine::prepare (double sampleRate, double maxSeconds)
{
    size = juce::jmax (16, (int) (sampleRate * maxSeconds) + 4);
    bufL.assign ((size_t) size, 0.0f);
    bufR.assign ((size_t) size, 0.0f);
    writePos = 0;
}

void StereoDelayLine::clear()
{
    std::fill (bufL.begin(), bufL.end(), 0.0f);
    std::fill (bufR.begin(), bufR.end(), 0.0f);
}

void StereoDelayLine::write (float l, float r) noexcept
{
    bufL[(size_t) writePos] = l;
    bufR[(size_t) writePos] = r;
    if (++writePos >= size)
        writePos = 0;
}

void StereoDelayLine::read (double delay, float& l, float& r) const noexcept
{
    delay = juce::jlimit (1.0, (double) size - 3.0, delay);
    double rp = (double) writePos - delay;
    while (rp < 0.0)
        rp += size;
    auto i0 = (int) rp;
    auto frac = (float) (rp - i0);
    auto i1 = i0 + 1 >= size ? 0 : i0 + 1;
    l = bufL[(size_t) i0] + frac * (bufL[(size_t) i1] - bufL[(size_t) i0]);
    r = bufR[(size_t) i0] + frac * (bufR[(size_t) i1] - bufR[(size_t) i0]);
}

//==============================================================================
void MorphFilter::prepare (double sampleRate)
{
    sr = sampleRate;
    reset();
}

void MorphFilter::reset()
{
    ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f;
}

void MorphFilter::set (Type t, float cutoffHz, float resonance) noexcept
{
    type = t;
    cutoffHz = juce::jlimit (20.0f, (float) (sr * 0.45), cutoffHz);
    g = (float) std::tan (juce::MathConstants<double>::pi * cutoffHz / sr);
    // resonance 0..1 -> Q 0.6 .. 12
    auto q = 0.6f + resonance * resonance * 11.4f;
    k = 1.0f / q;
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void MorphFilter::process (float& l, float& r) noexcept
{
    float* io[2] = { &l, &r };
    for (int c = 0; c < 2; ++c)
    {
        auto v0 = *io[c];
        auto v3 = v0 - ic2[c];
        auto v1 = a1 * ic1[c] + a2 * v3;
        auto v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
        ic1[c] = 2.0f * v1 - ic1[c];
        ic2[c] = 2.0f * v2 - ic2[c];
        switch (type)
        {
            case LowPass:  *io[c] = v2; break;
            case HighPass: *io[c] = v0 - k * v1 - v2; break;
            case BandPass: *io[c] = v1 * k; break; // normalised: 0 dB at the centre frequency
            case Notch:    *io[c] = v0 - k * v1; break;
        }
    }
}

//==============================================================================
void RandomDelay::prepare (double sampleRate)
{
    sr = sampleRate;
    line.prepare (sampleRate, 4.5);
    filter.prepare (sampleRate);
    filter.set (MorphFilter::LowPass, 3000.0f, 0.3f);
    reset();
}

void RandomDelay::reset()
{
    line.clear();
    filter.reset();
    nextRollBeat = 0.0;
}

void RandomDelay::reroll (double tempo, const Settings& s) noexcept
{
    // Note values in beats. Triplets are optional (Dschihad had a "no triplets" switch).
    static const double straight[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };
    static const double triplets[] = { 1.0 / 6.0, 1.0 / 3.0, 2.0 / 3.0, 4.0 / 3.0 };
    const int numStraight = (int) std::size (straight);
    const int numTriplets = (int) std::size (triplets);
    const int total = s.noTriplets ? numStraight : numStraight + numTriplets;
    auto idx = rng.nextInt (total);
    double beats = idx < numStraight ? straight[idx] : triplets[idx - numStraight];

    targetDelay = juce::jlimit (16.0, sr * 4.0, beats * 60.0 / juce::jmax (20.0, tempo) * sr);
    feedback = (0.25f + 0.75f * rng.nextFloat()) * s.feedbackMax;

    auto ftype = (MorphFilter::Type) rng.nextInt (4);
    auto cutoff = 200.0f * std::pow (2.0f, rng.nextFloat() * 6.0f); // 200 Hz .. 12.8 kHz
    filter.set (ftype, cutoff, rng.nextFloat() * 0.6f);
    feedback /= filter.getPeakGain(); // keep loop gain < 1 even with a resonant filter

    auto pan = rng.nextFloat() * 2.0f - 1.0f; // full stereo range
    panL = std::sqrt (0.5f * (1.0f - pan)) * 1.4142f;
    panR = std::sqrt (0.5f * (1.0f + pan)) * 1.4142f;
}

void RandomDelay::process (const float* inL, const float* inR, float* outL, float* outR, int n,
                           double beatStart, double beatsPerSample, double tempo, const Settings& s) noexcept
{
    const double grid = 1.0; // re-roll decision once per beat
    if (beatsPerSample <= 0.0)
        tempo = juce::jmax (20.0, tempo);

    for (int i = 0; i < n; ++i)
    {
        if (beatsPerSample > 0.0)
        {
            auto b = beatStart + beatsPerSample * i;
            if (b >= nextRollBeat || nextRollBeat - b > 8.0)
            {
                nextRollBeat = (std::floor (b / grid) + 1.0) * grid;
                if (! s.freeze && rng.nextFloat() < s.randomness)
                    reroll (tempo, s);
            }
        }

        // glide towards target delay time -> the typical pitch "zips"
        currentDelay += (targetDelay - currentDelay) * 0.0015;

        float dl, dr;
        line.read (currentDelay, dl, dr);
        auto fbL = dl, fbR = dr;
        filter.process (fbL, fbR);

        float wl, wr;
        if (s.freeze)
        {
            wl = dl; wr = dr; // loop forever, no new input
        }
        else
        {
            wl = inL[i] + fbL * feedback;
            wr = inR[i] + fbR * feedback;
            // soft saturation in the loop keeps it musical at high feedback
            wl = std::tanh (wl);
            wr = std::tanh (wr);
        }
        line.write (wl, wr);

        outL[i] += fbL * panL * s.returnLevel;
        outR[i] += fbR * panR * s.returnLevel;
    }
}

//==============================================================================
void BandDelay::prepare (double sampleRate)
{
    sr = sampleRate;
    line.prepare (sampleRate, 4.5);
    filter.prepare (sampleRate);
    reset();
}

void BandDelay::reset()
{
    line.clear();
    filter.reset();
}

void BandDelay::process (const float* inL, const float* inR, float* outL, float* outR, int n,
                         double tempo, const Settings& s) noexcept
{
    auto target = juce::jlimit (16.0, sr * 4.0, s.timeBeats * 60.0 / juce::jmax (20.0, tempo) * sr);
    auto hz = 150.0f * std::pow (40.0f, s.freq);
    filter.set (MorphFilter::BandPass, hz, 0.45f);

    for (int i = 0; i < n; ++i)
    {
        currentDelay += (target - currentDelay) * 0.001;
        float dl, dr;
        line.read (currentDelay, dl, dr);
        auto fl = dl, fr = dr;
        filter.process (fl, fr);
        // ping-pong: cross feedback
        auto mono = 0.5f * (inL[i] + inR[i]);
        const float fb = juce::jlimit (0.0f, 0.95f, s.feedback) / filter.getPeakGain();
        line.write (std::tanh (mono + fr * fb), std::tanh (fl * fb));
        outL[i] += fl * s.returnLevel * 1.5f;
        outR[i] += fr * s.returnLevel * 1.5f;
    }
}

//==============================================================================
void PadDelay::prepare (double sampleRate)
{
    sr = sampleRate;
    line.prepare (sampleRate, 6.5);
    filter.prepare (sampleRate);
    reset();
}

void PadDelay::reset()
{
    line.clear();
    filter.reset();
    inGain = 0.0f;
}

void PadDelay::process (float* l, float* r, int n, double tempo, const Settings& s) noexcept
{
    const double target = juce::jlimit (16.0, sr * 6.0, s.timeBeats * 60.0 / juce::jmax (20.0, tempo) * sr);
    filter.set (MorphFilter::LowPass, 150.0f * std::pow (106.0f, s.cutoff), 0.0f);
    const float fb = juce::jlimit (0.0f, 0.97f, s.feedback * 0.97f) / filter.getPeakGain();
    const float width = juce::jlimit (0.0f, 1.0f, s.pan);
    const float inTarget = s.inputOpen ? 1.0f : 0.0f;
    const float coef = 1.0f - std::exp (-1.0f / (0.004f * (float) sr)); // 4 ms gate ramp, no clicks
    float peak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        inGain += (inTarget - inGain) * coef;
        currentDelay += (target - currentDelay) * 0.0008;

        float dl, dr;
        line.read (currentDelay, dl, dr);
        float fl = dl, fr = dr;
        filter.process (fl, fr);

        const float inL = l[i] * inGain, inR = r[i] * inGain;
        // ping-pong: width 0 = straight stereo echo, 1 = full cross-feedback
        const float nl = inL + (fl * (1.0f - width) + fr * width) * fb;
        const float nr = inR + (fr * (1.0f - width) + fl * width) * fb;
        line.write (std::tanh (nl), std::tanh (nr));

        l[i] += fl * s.volume;
        r[i] += fr * s.volume;
        peak = juce::jmax (peak, std::abs (fl), std::abs (fr));
    }
    activity = peak;
}

//==============================================================================
void ReverbFx::prepare (double sampleRate)
{
    reverb.setSampleRate (sampleRate);
    reverb.reset();
}

void ReverbFx::process (const float* inL, const float* inR, float* outL, float* outR, int n,
                        float size, float damping, float returnLevel, juce::AudioBuffer<float>& scratch) noexcept
{
    juce::Reverb::Parameters p;
    p.roomSize = size;
    p.damping = damping;
    p.wetLevel = 1.0f;
    p.dryLevel = 0.0f;
    p.width = 1.0f;
    reverb.setParameters (p);

    auto* l = scratch.getWritePointer (0);
    auto* r = scratch.getWritePointer (1);
    juce::FloatVectorOperations::copy (l, inL, n);
    juce::FloatVectorOperations::copy (r, inR, n);
    reverb.processStereo (l, r, n);
    juce::FloatVectorOperations::addWithMultiply (outL, l, returnLevel, n);
    juce::FloatVectorOperations::addWithMultiply (outR, r, returnLevel, n);
}

//==============================================================================
void MasterLimiter::prepare (double sampleRate)
{
    sr = sampleRate;
    lookLen = juce::jmax (8, (int) (sampleRate * 0.0015)); // 1.5 ms look-ahead
    lookL.assign ((size_t) lookLen, 0.0f);
    lookR.assign ((size_t) lookLen, 0.0f);
    lookPos = 0;
    attackCoef = (float) std::exp (-1.0 / (0.0008 * sampleRate));
    releaseCoef = (float) std::exp (-1.0 / (0.12 * sampleRate));
    env = 1.0f;
}

void MasterLimiter::process (float* l, float* r, int n, bool enabled) noexcept
{
    constexpr float ceiling = 0.966f; // about -0.3 dBFS
    float minGain = 1.0f;
    for (int i = 0; i < n; ++i)
    {
        auto inL = l[i], inR = r[i];
        // delayed signal
        auto dl = lookL[(size_t) lookPos], dr = lookR[(size_t) lookPos];
        lookL[(size_t) lookPos] = inL;
        lookR[(size_t) lookPos] = inR;
        if (++lookPos >= lookLen)
            lookPos = 0;

        if (! enabled)
        {
            l[i] = juce::jlimit (-1.0f, 1.0f, inL);
            r[i] = juce::jlimit (-1.0f, 1.0f, inR);
            continue;
        }

        auto peak = juce::jmax (std::abs (inL), std::abs (inR));
        auto target = peak > ceiling ? ceiling / peak : 1.0f;
        env = target < env ? target + (env - target) * attackCoef
                           : target + (env - target) * releaseCoef;
        minGain = juce::jmin (minGain, env);
        l[i] = juce::jlimit (-1.0f, 1.0f, dl * env);
        r[i] = juce::jlimit (-1.0f, 1.0f, dr * env);
    }
    grDb = juce::Decibels::gainToDecibels (minGain);
}

//==============================================================================
const float BusCompressor::ratios[4]    = { 1.5f, 2.0f, 4.0f, 10.0f };
const float BusCompressor::attacksMs[6] = { 0.1f, 0.3f, 1.0f, 3.0f, 10.0f, 30.0f };
const float BusCompressor::releasesS[5] = { 0.1f, 0.3f, 0.6f, 1.2f, -1.0f };
const float BusCompressor::hpfHz[4]     = { 0.0f, 60.0f, 90.0f, 150.0f };

void BusCompressor::prepare (double sampleRate)
{
    sr = sampleRate;
    reset();
}

void BusCompressor::reset()
{
    env = 0.0f;
    sustain = 0.0f;
    for (auto& c : hpfState)
        c[0] = c[1] = 0.0f;
    grMeter.store (0.0f);
    for (auto& h : history)
        h.store (0.0f);
}

float BusCompressor::curve (float x, const Settings& s) noexcept
{
    // soft-knee gain computer (Giannoulis/Massberg/Reiss)
    const float T = s.thresholdDb, R = juce::jmax (1.0f, s.ratio), W = juce::jmax (0.0f, s.kneeDb);
    const float over = x - T;
    if (2.0f * over < -W)
        return x;
    if (W > 0.0f && 2.0f * std::abs (over) <= W)
    {
        const float k = over + W * 0.5f;
        return x + (1.0f / R - 1.0f) * k * k / (2.0f * W);
    }
    return T + over / R;
}

void BusCompressor::process (float* l, float* r, int n, const Settings& s) noexcept
{
    const float fs = (float) sr;
    const float attCoef = std::exp (-1.0f / (juce::jmax (0.05f, s.attackMs) * 0.001f * fs));
    const float hpCoef = s.hpf > 0.0f ? std::exp (-2.0f * juce::MathConstants<float>::pi * s.hpf / fs) : 0.0f;
    const float bypassCoef = 1.0f - std::exp (-1.0f / (0.02f * fs));
    const float sustainCoef = 1.0f - std::exp (-1.0f / (0.8f * fs));
    const float targetWet = s.enabled ? 1.0f : 0.0f;
    const float targetMakeup = juce::Decibels::decibelsToGain (s.makeupDb);
    const bool autoRelease = s.releaseS < 0.0f;
    const float fixedRelCoef = std::exp (-1.0f / (juce::jmax (0.01f, s.releaseS) * fs));

    if (! s.enabled && wetGain < 1.0e-4f)
    {
        wetGain = 0.0f;
        env = 0.0f;
        grMeter.store (0.0f, std::memory_order_relaxed);
        return;
    }

    float minGr = 0.0f, inPeak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        inPeak = juce::jmax (inPeak, std::abs (l[i]), std::abs (r[i]));
        // sidechain: high-passed so the kick does not pump the whole mix
        float sl = l[i], sr2 = r[i];
        if (hpCoef > 0.0f)
        {
            auto hp = [hpCoef] (float x, float* st)
            {
                // two cascaded one-pole high-passes (12 dB/oct)
                st[0] = hpCoef * st[0] + (1.0f - hpCoef) * x;
                const float y1 = x - st[0];
                st[1] = hpCoef * st[1] + (1.0f - hpCoef) * y1;
                return y1 - st[1];
            };
            sl = hp (sl, hpfState[0]);
            sr2 = hp (sr2, hpfState[1]);
        }
        const float peak = juce::jmax (std::abs (sl), std::abs (sr2)); // stereo-linked
        const float xDb = juce::Decibels::gainToDecibels (peak, -120.0f);
        const float target = curve (xDb, s) - xDb; // <= 0

        if (target < env)
            env = attCoef * env + (1.0f - attCoef) * target;
        else
        {
            float relCoef = fixedRelCoef;
            if (autoRelease)
            {
                // AUTO: short transients release fast (~100 ms), sustained compression slowly (~1.2 s)
                const float relS = 0.1f + 1.1f * sustain;
                relCoef = std::exp (-1.0f / (relS * fs));
            }
            env = relCoef * env + (1.0f - relCoef) * target;
        }
        sustain += ((env < -1.0f ? 1.0f : 0.0f) - sustain) * sustainCoef;

        wetGain += (targetWet - wetGain) * bypassCoef;
        makeupLin += (targetMakeup - makeupLin) * bypassCoef;
        mixS += (s.mix - mixS) * bypassCoef;

        const float g = juce::Decibels::decibelsToGain (env) * makeupLin;
        const float wetAmt = wetGain * mixS;            // parallel compression + click-free bypass
        const float k = 1.0f - wetAmt + wetAmt * g;
        l[i] *= k;
        r[i] *= k;
        minGr = juce::jmin (minGr, env * wetGain);
    }
    grMeter.store (minGr, std::memory_order_relaxed);
    inMeter.store (juce::Decibels::gainToDecibels (inPeak, -120.0f), std::memory_order_relaxed);

    // history: one point every ~20 ms
    historyMin = juce::jmin (historyMin, minGr);
    historyCounter += n;
    if (historyCounter >= (int) (0.02 * sr))
    {
        historyCounter = 0;
        const int p = (historyPos.load (std::memory_order_relaxed) + 1) % historySize;
        history[(size_t) p].store (historyMin, std::memory_order_relaxed);
        historyPos.store (p, std::memory_order_release);
        historyMin = 0.0f;
    }
}

} // namespace lr

