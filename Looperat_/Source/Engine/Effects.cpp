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
const float MasterLimiter::releasesMs[6]   = { 10.0f, 30.0f, 100.0f, 300.0f, 1000.0f, -1.0f };
const float MasterLimiter::lookaheadsMs[3] = { 0.5f, 1.5f, 5.0f };

void MasterLimiter::prepare (double sampleRate)
{
    sr = sampleRate;
    maxLook = (int) std::ceil (sampleRate * 0.0055) + 2 + tpDelay;

    // 4x polyphase interpolator for true-peak detection (48-tap windowed sinc, as in ITU-R BS.1770 annex 2)
    {
        constexpr int N = tpTaps * tpPhases;
        const double centre = (N - 1) * 0.5;
        for (int k = 0; k < N; ++k)
        {
            const double x = (k - centre) / tpPhases;
            const double sinc = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
            const double w = 0.42 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (k + 0.5) / N)
                           + 0.08 * std::cos (4.0 * juce::MathConstants<double>::pi * (k + 0.5) / N); // Blackman
            tpCoef[k % tpPhases][k / tpPhases] = (float) (sinc * w);
        }
        for (int p = 0; p < tpPhases; ++p) // unity DC gain per phase
        {
            float sum = 0.0f;
            for (float c : tpCoef[p]) sum += c;
            for (float& c : tpCoef[p]) c /= sum;
        }
    }
    lookLen = juce::jmax (4, (int) (sampleRate * 0.0015));
    for (auto& c : ch)
    {
        c.delay.assign ((size_t) maxLook, 0.0f);
        c.holdVal.assign ((size_t) maxLook + 1, 1.0f);
        c.holdIdx.assign ((size_t) maxLook + 1, 0);
        c.box.assign ((size_t) maxLook, 1.0f);
    }
    blockLen = juce::jmax (1, (int) (sampleRate * 0.1));

    // ITU-R BS.1770 K-weighting for any sample rate (stage 1: high shelf, stage 2: RLB high-pass)
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
        const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        s1b0 = (float) ((Vh + Vb * K / Q + K * K) / a0);
        s1b1 = (float) (2.0 * (K * K - Vh) / a0);
        s1b2 = (float) ((Vh - Vb * K / Q + K * K) / a0);
        s1a1 = (float) (2.0 * (K * K - 1.0) / a0);
        s1a2 = (float) ((1.0 - K / Q + K * K) / a0);
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
        const double a0 = 1.0 + K / Q + K * K;
        s2a1 = (float) (2.0 * (K * K - 1.0) / a0);
        s2a2 = (float) ((1.0 - K / Q + K * K) / a0);
    }
    reset();
}

void MasterLimiter::reset()
{
    for (auto& c : ch)
    {
        std::fill (c.delay.begin(), c.delay.end(), 0.0f);
        std::fill (c.box.begin(), c.box.end(), 1.0f);
        c.boxSum = (double) lookLen;
        c.boxPos = 0;
        c.holdHead = c.holdTail = 0;
        c.env = 1.0f;
        std::fill (std::begin (c.hist), std::end (c.hist), 0.0f);
        c.histPos = 0;
        c.k1[0] = c.k1[1] = c.k2[0] = c.k2[1] = 0.0f;
    }
    writePos = 0;
    sampleIndex = 0;
    blockSum = 0.0; blockCount = 0; blockPos = 0; blocksFilled = 0;
    blocks.fill (0.0);
    grDb.store (0.0f);
}

float MasterLimiter::truePeak (Chan& c, float x) noexcept
{
    // 4x oversampled peak of the last tpTaps input samples (centred tpDelay samples back)
    c.hist[c.histPos] = x;
    c.histPos = (c.histPos + 1) % tpTaps;
    float pk = std::abs (c.hist[(c.histPos + tpTaps - 1 - tpDelay) % tpTaps]);
    for (int p = 0; p < tpPhases; ++p)
    {
        float acc = 0.0f;
        for (int j = 0; j < tpTaps; ++j)
            acc += tpCoef[p][j] * c.hist[(c.histPos + j) % tpTaps]; // oldest .. newest
        pk = juce::jmax (pk, std::abs (acc));
    }
    return pk;
}

float MasterLimiter::holdMin (Chan& c, float v, int idx) noexcept
{
    // sliding-window minimum over lookLen+1 samples (monotonic deque, O(1) amortised)
    const int cap = (int) c.holdVal.size();
    while (c.holdHead != c.holdTail)
    {
        const int last = (c.holdTail - 1 + cap) % cap;
        if (c.holdVal[(size_t) last] >= v) c.holdTail = last;
        else break;
    }
    c.holdVal[(size_t) c.holdTail] = v;
    c.holdIdx[(size_t) c.holdTail] = idx;
    c.holdTail = (c.holdTail + 1) % cap;
    while (c.holdIdx[(size_t) c.holdHead] <= idx - lookLen - 1)
        c.holdHead = (c.holdHead + 1) % cap;
    return c.holdVal[(size_t) c.holdHead];
}

float MasterLimiter::kWeight (Chan& c, float x) noexcept
{
    // transposed direct form II
    const float y1 = s1b0 * x + c.k1[0];
    c.k1[0] = s1b1 * x - s1a1 * y1 + c.k1[1];
    c.k1[1] = s1b2 * x - s1a2 * y1;
    const float y2 = y1 + c.k2[0];
    c.k2[0] = -2.0f * y1 - s2a1 * y2 + c.k2[1];
    c.k2[1] = y1 - s2a2 * y2;
    return y2;
}

void MasterLimiter::process (float* l, float* r, int n, const Settings& s) noexcept
{
    const float fs = (float) sr;
    const int wantLook = juce::jlimit (4, maxLook - 1, (int) (s.lookMs * 0.001f * fs));
    if (wantLook != lookLen)
    {
        lookLen = wantLook; // rare (user changes LOOKAHEAD): restart the gain chain cleanly
        for (auto& c : ch)
        {
            std::fill (c.box.begin(), c.box.end(), c.env);
            c.boxSum = (double) c.env * lookLen;
            c.boxPos = 0;
            c.holdHead = c.holdTail = 0;
        }
    }
    const float ceiling = juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 0.0f, s.ceilingDb));
    const float targetGain = s.enabled ? juce::Decibels::decibelsToGain (s.gainDb) : 1.0f;
    const float gainCoef = 1.0f - std::exp (-1.0f / (0.02f * fs));
    const bool autoRel = s.releaseMs < 0.0f;
    const float fixedRel = std::exp (-1.0f / (juce::jmax (1.0f, s.releaseMs) * 0.001f * fs));
    const float sustainCoef = 1.0f - std::exp (-1.0f / (0.5f * fs));
    const float link = juce::jlimit (0.0f, 1.0f, s.link);
    float* io[2] = { l, r };

    float minGain = 1.0f, outPeak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        gainS += (targetGain - gainS) * gainCoef;
        const int idx = sampleIndex++;
        float target[2], in[2];
        for (int c = 0; c < 2; ++c)
        {
            in[c] = io[c][i] * gainS;
            const float pk = truePeak (ch[(size_t) c], in[c]);
            target[c] = pk > ceiling ? ceiling / pk : 1.0f;
        }
        const float both = juce::jmin (target[0], target[1]);
        float relCoef = fixedRel;
        if (autoRel)
            relCoef = std::exp (-1.0f / ((0.03f + 0.37f * sustain) * fs)); // 30 ms transients … 400 ms dense
        float chanGainMin = 1.0f;
        for (int c = 0; c < 2; ++c)
        {
            auto& C = ch[(size_t) c];
            const float t = s.enabled ? link * both + (1.0f - link) * target[c] : 1.0f;
            const float held = holdMin (C, t, idx);
            // boxcar over the look-ahead: the gain reaches the target exactly when the peak leaves the delay
            C.boxSum += held - C.box[(size_t) C.boxPos];
            C.box[(size_t) C.boxPos] = held;
            if (++C.boxPos >= lookLen) C.boxPos = 0;
            const float g = juce::jlimit (0.0f, 1.0f, (float) (C.boxSum / lookLen));
            C.env = g < C.env ? g : g + (C.env - g) * relCoef;

            const int rp = (writePos - lookLen - tpDelay + 2 * maxLook) % maxLook; // detector lags tpDelay
            const float delayed = C.delay[(size_t) rp];
            C.delay[(size_t) writePos] = in[c];
            float y = delayed * C.env;
            if (s.enabled)
                y = juce::jlimit (-ceiling, ceiling, y); // final safety
            else
                y = juce::jlimit (-1.0f, 1.0f, y);
            io[c][i] = y;
            chanGainMin = juce::jmin (chanGainMin, C.env);
            outPeak = juce::jmax (outPeak, std::abs (y));
            const float kw = kWeight (C, y);
            blockSum += (double) kw * kw;
        }
        writePos = (writePos + 1) % maxLook;
        sustain += ((chanGainMin < 0.89f ? 1.0f : 0.0f) - sustain) * sustainCoef;
        minGain = juce::jmin (minGain, chanGainMin);

        if (++blockCount >= blockLen)
        {
            blocks[(size_t) blockPos] = blockSum / blockLen;
            blockPos = (blockPos + 1) % (int) blocks.size();
            blocksFilled = juce::jmin ((int) blocks.size(), blocksFilled + 1);
            blockSum = 0.0;
            blockCount = 0;
            auto lufsOf = [this] (int count)
            {
                count = juce::jmin (count, blocksFilled);
                if (count == 0) return -70.0f;
                double sum = 0.0;
                for (int k = 1; k <= count; ++k)
                    sum += blocks[(size_t) ((blockPos - k + (int) blocks.size()) % (int) blocks.size())];
                const double ms = sum / count;
                return ms > 1.0e-10 ? (float) (-0.691 + 10.0 * std::log10 (ms)) : -70.0f;
            };
            lufsM.store (lufsOf (4));
            lufsS.store (lufsOf (30));
        }
    }
    const float gr = juce::Decibels::gainToDecibels (minGain);
    grDb.store (gr, std::memory_order_relaxed);
    const float tp = juce::Decibels::gainToDecibels (outPeak, -120.0f);
    tpDb.store (tp, std::memory_order_relaxed);
    if (tp > tpMax.load (std::memory_order_relaxed))
        tpMax.store (tp, std::memory_order_relaxed);

    histGrMin = juce::jmin (histGrMin, gr);
    histOutMax = juce::jmax (histOutMax, tp);
    historyCounter += n;
    if (historyCounter >= (int) (0.02 * sr))
    {
        historyCounter = 0;
        const int p = (historyPos.load (std::memory_order_relaxed) + 1) % historySize;
        historyGr[(size_t) p].store (histGrMin, std::memory_order_relaxed);
        historyOut[(size_t) p].store (histOutMax, std::memory_order_relaxed);
        historyPos.store (p, std::memory_order_release);
        histGrMin = 0.0f;
        histOutMax = -120.0f;
    }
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

//==============================================================================
void KillEq::Svf::setup (double sr, double f)
{
    g = (float) std::tan (juce::MathConstants<double>::pi * f / sr);
    k = 1.41421356f; // Butterworth (Q = 0.7071): two in series = Linkwitz-Riley 4th order
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    ic1 = ic2 = 0.0f;
}

void KillEq::Svf::tick (float x, float& lp, float& hp) noexcept
{
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    lp = v2;
    hp = x - k * v1 - v2;
}

void KillEq::Lr4::split (float x, float& lo, float& hi) noexcept
{
    float l1, h1, l2, h2, dump;
    a.tick (x, l1, dump);
    b.tick (l1, l2, dump);
    c.tick (x, dump, h1);
    d.tick (h1, dump, h2);
    lo = l2;
    hi = h2;
}

void KillEq::prepare (double sr)
{
    for (int c = 0; c < 2; ++c)
    {
        x1[(size_t) c].setup (sr, 250.0);
        x2[(size_t) c].setup (sr, 2500.0);
        ap[(size_t) c].setup (sr, 2500.0);
    }
    coef = 1.0f - std::exp (-1.0f / (0.01f * (float) sr));
    engageCoef = 1.0f - std::exp (-1.0f / (0.008f * (float) sr));
    reset();
}

void KillEq::reset()
{
    for (auto* arr : { &x1, &x2, &ap })
        for (auto& f : *arr)
            for (auto* s : { &f.a, &f.b, &f.c, &f.d })
                s->ic1 = s->ic2 = 0.0f;
    gLo = tLo; gMid = tMid; gHi = tHi;
    engage = (tLo == 1.0f && tMid == 1.0f && tHi == 1.0f) ? 0.0f : 1.0f;
}

float KillEq::knobToGain (float v, bool kill) noexcept
{
    if (kill)
        return 0.0f;
    v = juce::jlimit (0.0f, 1.0f, v);
    if (std::abs (v - 0.5f) < 0.01f)
        return 1.0f; // detent at 0 dB
    if (v < 0.5f)
    {
        const float t = v / 0.5f;
        return t * t * t; // -inf … 0 dB, most travel in the musical range
    }
    return juce::Decibels::decibelsToGain (6.0f * (v - 0.5f) / 0.5f);
}

void KillEq::process (float& l, float& r) noexcept
{
    gLo += (tLo - gLo) * coef;
    gMid += (tMid - gMid) * coef;
    gHi += (tHi - gHi) * coef;
    const bool flat = std::abs (gLo - 1.0f) < 1.0e-4f && std::abs (gMid - 1.0f) < 1.0e-4f && std::abs (gHi - 1.0f) < 1.0e-4f
                   && tLo == 1.0f && tMid == 1.0f && tHi == 1.0f;
    engage += ((flat ? 0.0f : 1.0f) - engage) * engageCoef;
    if (flat && engage < 1.0e-4f)
    {
        if (engage != 0.0f)
        {
            engage = 0.0f;
            for (auto* arr : { &x1, &x2, &ap })
                for (auto& f : *arr)
                    for (auto* s : { &f.a, &f.b, &f.c, &f.d })
                        s->ic1 = s->ic2 = 0.0f;
        }
        return; // asleep: zero cost, bit-exact
    }
    float* io[2] = { &l, &r };
    for (int c = 0; c < 2; ++c)
    {
        const float x = *io[c];
        float lo, rest, mid, hi, apLo, apHi;
        x1[(size_t) c].split (x, lo, rest);
        x2[(size_t) c].split (rest, mid, hi);
        ap[(size_t) c].split (lo, apLo, apHi); // LR allpass at 2.5 kHz keeps the low band in phase with mid+high
        lo = apLo + apHi;
        const float y = lo * gLo + mid * gMid + hi * gHi;
        *io[c] = x + (y - x) * engage;
    }
}

} // namespace lr

