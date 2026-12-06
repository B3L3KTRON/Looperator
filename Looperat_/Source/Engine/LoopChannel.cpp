#include "LoopChannel.h"
#include <algorithm>
#include <cmath>

namespace lr
{
const double LoopChannel::speedFactors[5] = { 0.25, 0.5, 1.0, 2.0, 4.0 };
const int LoopChannel::gridDivisions[7] = { 1, 2, 4, 8, 16, 32, 64 };
const int LoopChannel::recBars[6] = { 0, 1, 2, 4, 8, 16 };

static inline double wrapPositive (double x, double len) noexcept
{
    auto r = std::fmod (x, len);
    return r < 0.0 ? r + len : r;
}

void LoopChannel::prepare (double sampleRate)
{
    sr = sampleRate;
    filter.prepare (sampleRate);
    for (auto& s : pattern)
        s.store (-1);
    reset();
}

void LoopChannel::reset()
{
    filter.reset();
    smoothedGain = 0.0f;
    stutWas = false;
    xfCount = 0;
    prevFrame = -1.0;
    freeFrame = 0.0;
}

void LoopChannel::clearPattern()
{
    for (auto& s : pattern)
        s.store (-1);
}

void LoopChannel::randomisePattern (float amount, juce::Random& rng)
{
    // "Rastas": re-order 1/16 slices. Steps either keep their slice, jump to a random
    // slice, or repeat the previous step's slice (classic glitch roll).
    int prev = 0;
    for (int i = 0; i < 16; ++i)
    {
        int v = -1;
        if (rng.nextFloat() < amount)
        {
            auto r = rng.nextFloat();
            if (r < 0.35f && i > 0)
                v = prev;                       // repeat
            else if (r < 0.5f)
                v = (i / 4) * 4;                // jump to beat start
            else
                v = rng.nextInt (16);           // anywhere
        }
        pattern[(size_t) i].store (v);
        prev = v < 0 ? i : v;
    }
}

void LoopChannel::armRecording (LoopData* target, bool freeLength)
{
    recFreeLength.store (freeLength);
    recStopRequested.store (false);
    recTarget.store (target);
    recState.store (Armed);
}

void LoopChannel::processRecording (const Context& ctx, int i, double masterBeat) noexcept
{
    auto state = recState.load (std::memory_order_relaxed);
    if (state == Idle)
        return;

    auto* rt = recTarget.load (std::memory_order_acquire);
    if (rt == nullptr)
    {
        recState.store (Idle);
        return;
    }

    if (state == Armed)
    {
        if (! ctx.playing)
            return;
        const double prevBeat = masterBeat - ctx.masterBps;
        const bool barCrossed = std::floor (masterBeat / 4.0) != std::floor (prevBeat / 4.0)
                                || (ctx.justStarted && i == 0);
        if (! barCrossed)
            return;
        recPos = 0;
        recStartBeat = std::round (masterBeat / 4.0) * 4.0;
        recEndBeat = recFreeLength.load() ? -1.0 : recStartBeat + rt->numBeats;
        recState.store (Recording);
        state = Recording;
        if (recFromMaster.load())
            recLatency.store (ctx.masterLatency);
    }

    if (state == Recording)
    {
        if (recStopRequested.exchange (false))
        {
            // finish at the next bar boundary after the stop press (at least one bar);
            // for fixed lengths this shortens the take
            auto barsSoFar = std::ceil ((masterBeat - recStartBeat) / 4.0 - 1.0e-6);
            auto end = recStartBeat + juce::jmax (1.0, barsSoFar) * 4.0;
            recEndBeat = recEndBeat > 0.0 ? juce::jmin (recEndBeat, end) : end;
        }

        const int capacity = rt->buffer.getNumSamples();
        bool finished = false;

        if (recPos < capacity)
        {
            const bool fromMaster = recFromMaster.load (std::memory_order_relaxed);
            const float* srcL = fromMaster ? ctx.masterL : ctx.inL;
            const float* srcR = fromMaster ? ctx.masterR : ctx.inR;
            rt->buffer.setSample (0, recPos, srcL != nullptr ? srcL[i] : 0.0f);
            rt->buffer.setSample (1, recPos, srcR != nullptr ? srcR[i] : 0.0f);
            ++recPos;
        }
        else
        {
            finished = true;
        }

        if (recEndBeat > 0.0)
        {
            const double total = recEndBeat - recStartBeat;
            recProgress.store ((float) juce::jlimit (0.0, 1.0, (masterBeat - recStartBeat) / total));
            if (masterBeat + ctx.masterBps >= recEndBeat)
                finished = true;
        }
        else
        {
            recProgress.store ((float) juce::jlimit (0.0, 1.0, (double) recPos / capacity));
        }

        if (finished)
        {
            rt->numFrames = juce::jmax (1, recPos);
            if (recEndBeat > 0.0)
                rt->numBeats = recEndBeat - recStartBeat;
            else // capacity exhausted in free mode: round to whole bars
                rt->numBeats = juce::jmax (4.0, std::round ((masterBeat - recStartBeat) / 4.0) * 4.0);
            rt->anchorBeat = wrapPositive (recStartBeat, rt->numBeats);

            // latency compensation: what we captured arrives `recLatency` samples late
            // (input + output latency, or one block for resampling). The loop is cyclic,
            // so rotating it by that amount puts every hit exactly back on the grid.
            if (const int lat = recLatency.load() % rt->numFrames; lat > 0)
                for (int c = 0; c < 2; ++c)
                {
                    auto* data = rt->buffer.getWritePointer (c);
                    std::rotate (data, data + lat, data + rt->numFrames);
                }
            rt->isRecording = false;
            active.store (rt, std::memory_order_release);
            recTarget.store (nullptr);
            recState.store (Idle);
            recProgress.store (0.0f);
            recJustFinished.store (true);
            xfCount = 0;
            prevFrame = -1.0;
        }
    }
}

void LoopChannel::process (const Context& ctx, int n, const Outputs& out) noexcept
{
    auto* d = active.load (std::memory_order_acquire);

    // ---- parameters (block rate) -------------------------------------------
    const bool muted = p.mute->on() || (ctx.anySolo && ! p.solo->on());
    const float vol = p.vol->get();
    const float targetGain = (muted || ! ctx.playing || d == nullptr) ? 0.0f : vol * vol * 1.2f;
    const float pan = p.pan->get();
    const float tPanL = std::cos ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.41421f;
    const float tPanR = std::sin ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.41421f;
    const float tA = p.sendA->get(), tB = p.sendB->get(), tC = p.sendC->get();

    const double speed = speedFactors[juce::jlimit (0, 4, p.speed->getIndex())];
    const double offsetBeats = p.offset->getIndex() * 0.25;
    const bool reverse = p.rev->on();
    const bool stutOn = p.stut->on();
    const int gridDiv = gridDivisions[juce::jlimit (0, 6, p.stutLen->getIndex())];
    const bool patOn = p.pat->on();
    const bool synced = p.sync->on();
    const bool overdub = p.dub->on();

    const float crush = p.crush->get();
    const float drive = p.drive->get();
    const int fmode = p.fltMode->getIndex();
    const float fx = p.fltX->get(), fy = p.fltY->get();

    const float gainCoef = 1.0f - std::exp (-1.0f / (0.006f * (float) sr));
    const float ctlCoef = 1.0f - std::exp (-1.0f / (0.02f * (float) sr));

    if (d != prevData)
    {
        prevData = d;
        prevFrame = -1.0;
        xfCount = 0;
        freeFrame = 0.0;
    }
    if (ctx.justStarted)
        freeFrame = 0.0;

    float blockPeak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const double masterBeat = ctx.masterBeatStart + ctx.masterBps * i;
        processRecording (ctx, i, masterBeat);

        smoothedGain += (targetGain - smoothedGain) * gainCoef;
        sPanL += (tPanL - sPanL) * gainCoef;
        sPanR += (tPanR - sPanR) * gainCoef;
        sSendA += (tA - sSendA) * gainCoef;
        sSendB += (tB - sSendB) * gainCoef;
        sSendC += (tC - sSendC) * gainCoef;
        smoothedX += (fx - smoothedX) * ctlCoef;
        smoothedY += (fy - smoothedY) * ctlCoef;

        if (d == nullptr || d->numFrames < 4 || (smoothedGain < 1.0e-5f && targetGain == 0.0f))
        {
            if (d == nullptr)
                playPosition.store (-1.0f, std::memory_order_relaxed);
            continue;
        }

        const double L = juce::jmax (0.125, d->numBeats);
        const int N = d->numFrames;

        // ---- where in the loop are we (in loop beats)? --------------------
        double lbRaw;
        double inc; // frames per sample (for declick prediction)
        if (synced)
        {
            const double pb = ctx.playBeatStart + ctx.playBps * i;
            lbRaw = (pb - d->anchorBeat) * speed + offsetBeats;
            inc = ctx.playBps * speed / L * N;
        }
        else
        {
            if (ctx.playing)
                freeFrame += d->sampleRate / sr * speed;
            freeFrame = wrapPositive (freeFrame, (double) N);
            lbRaw = freeFrame / N * L + offsetBeats;
            inc = d->sampleRate / sr * speed;
        }

        double pos = wrapPositive (lbRaw, L);
        const double stutLen = L / gridDiv; // GRID SIZ: loop divided into N segments (as in Dschihad)

        if (patOn)
        {
            const double sliceLen = L / 16.0;
            const int step = juce::jlimit (0, 15, (int) (pos / sliceLen));
            const int src = pattern[(size_t) step].load (std::memory_order_relaxed);
            if (src >= 0)
                pos = src * sliceLen + std::fmod (pos, sliceLen);
        }

        if (stutOn)
        {
            if (! stutWas)
            {
                stutWas = true;
                stutAnchor = std::floor (pos / stutLen) * stutLen;
                stutEngage = lbRaw;
            }
            pos = wrapPositive (stutAnchor + std::fmod (juce::jmax (0.0, lbRaw - stutEngage), stutLen), L);
        }
        else
        {
            stutWas = false;
        }

        if (reverse)
        {
            pos = L - pos;
            inc = -inc;
        }

        double frame = wrapPositive (pos / L * N, (double) N);

        // ---- overdub (writes at the un-manipulated position) --------------
        if (overdub && ctx.playing && ctx.inL != nullptr && ! stutOn && ! patOn && ! reverse && ! d->isRecording)
        {
            const auto wf = (int) wrapPositive (wrapPositive (lbRaw, L) / L * N, (double) N);
            auto* wl = d->buffer.getWritePointer (0);
            auto* wr = d->buffer.getWritePointer (1);
            wl[wf] = juce::jlimit (-2.0f, 2.0f, wl[wf] + ctx.inL[i]);
            wr[wf] = juce::jlimit (-2.0f, 2.0f, wr[wf] + ctx.inR[i]);
        }

        // ---- declick: crossfade on discontinuities ------------------------
        if (prevFrame >= 0.0)
        {
            const double expected = wrapPositive (prevFrame + prevInc, (double) N);
            double diff = frame - expected;
            if (diff > N * 0.5) diff -= N;
            if (diff < -N * 0.5) diff += N;
            if (std::abs (diff) > 2.0 + std::abs (inc) * 2.0)
            {
                xfFrom = expected;
                xfCount = xfLen;
            }
        }
        prevFrame = frame;
        prevInc = inc;

        // ---- read --------------------------------------------------------
        auto readStereo = [&d] (double fr, float& l, float& r)
        {
            const int nn = d->numFrames;
            auto i1 = (int) std::floor (fr);
            auto t = (float) (fr - i1);
            auto idx = [nn] (int k) { k %= nn; return k < 0 ? k + nn : k; };
            const int a = idx (i1 - 1), b = idx (i1), c = idx (i1 + 1), e = idx (i1 + 2);
            auto herm = [t] (const float* s, int ia, int ib, int ic, int ie)
            {
                auto c0 = s[ib];
                auto c1 = 0.5f * (s[ic] - s[ia]);
                auto c2 = s[ia] - 2.5f * s[ib] + 2.0f * s[ic] - 0.5f * s[ie];
                auto c3 = 0.5f * (s[ie] - s[ia]) + 1.5f * (s[ib] - s[ic]);
                return ((c3 * t + c2) * t + c1) * t + c0;
            };
            l = herm (d->buffer.getReadPointer (0), a, b, c, e);
            r = herm (d->buffer.getReadPointer (1), a, b, c, e);
        };

        float l, r;
        readStereo (frame, l, r);

        // micro-fade (1.5 ms) at the loop boundary: removes clicks from loops that are not cut on zero crossings
        if (ctx.loopDeclick)
        {
            const double fadeLen = juce::jmax (8.0, d->sampleRate * 0.0015);
            const double edge = juce::jmin (frame, (double) N - frame);
            if (edge < fadeLen)
            {
                const auto g = (float) (edge / fadeLen);
                l *= g;
                r *= g;
            }
        }
        if (xfCount > 0)
        {
            float ol, orr;
            readStereo (xfFrom, ol, orr);
            const float t = 1.0f - (float) xfCount / (float) xfLen;
            l = ol + (l - ol) * t;
            r = orr + (r - orr) * t;
            xfFrom = wrapPositive (xfFrom + inc, (double) N);
            --xfCount;
        }

        if (i == 0)
            playPosition.store ((float) (frame / N), std::memory_order_relaxed);

        // ---- crusher (downsample + bit reduction) -------------------------
        if (crush > 0.005f)
        {
            const float step = 1.0f + crush * crush * 40.0f;
            holdPhase += 1.0f;
            if (holdPhase >= step)
            {
                holdPhase -= step;
                const float bits = 16.0f - crush * 13.0f;
                const float q = std::pow (2.0f, bits - 1.0f);
                holdL = std::round (l * q) / q;
                holdR = std::round (r * q) / q;
            }
            l = holdL;
            r = holdR;
        }

        // ---- filter (X = cutoff, Y = resonance) ---------------------------
        if ((filterCounter++ & 31) == 0)
        {
            filterActive = true;
            const float x = smoothedX, y = smoothedY;
            switch (fmode)
            {
                case 0: // LP
                    if (x > 0.995f && y < 0.02f) filterActive = false;
                    else filter.set (MorphFilter::LowPass, 20.0f * std::pow (1000.0f, x), y);
                    break;
                case 1: // HP
                    if (x < 0.005f && y < 0.02f) filterActive = false;
                    else filter.set (MorphFilter::HighPass, 20.0f * std::pow (1000.0f, x), y);
                    break;
                case 2: // BP
                    filter.set (MorphFilter::BandPass, 40.0f * std::pow (300.0f, x), y);
                    break;
                default: // DJ: left = LP, right = HP, centre = open
                    if (x < 0.47f)
                        filter.set (MorphFilter::LowPass, 30.0f * std::pow (600.0f, x / 0.47f), y);
                    else if (x > 0.53f)
                        filter.set (MorphFilter::HighPass, 20.0f * std::pow (400.0f, (x - 0.53f) / 0.47f), y);
                    else
                        filterActive = false;
                    break;
            }
            if (! filterActive)
                filter.reset();
        }
        if (filterActive)
            filter.process (l, r);

        // ---- drive / clip ------------------------------------------------
        if (drive > 0.005f)
        {
            const float g = 1.0f + drive * 14.0f;
            const float comp = 1.0f / (1.0f + drive * 1.5f);
            l = std::tanh (l * g) * comp;
            r = std::tanh (r * g) * comp;
        }

        // ---- level, pan, sends -------------------------------------------
        const float ol = l * smoothedGain * sPanL;
        const float orr = r * smoothedGain * sPanR;
        const float sA = sSendA, sB = sSendB, sC = sSendC;
        out.mixL[i] += ol;
        out.mixR[i] += orr;
        if (sA > 1.0e-5f) { out.aL[i] += ol * sA; out.aR[i] += orr * sA; }
        if (sB > 1.0e-5f) { out.bL[i] += ol * sB; out.bR[i] += orr * sB; }
        if (sC > 1.0e-5f) { out.cL[i] += ol * sC; out.cR[i] += orr * sC; }
        blockPeak = juce::jmax (blockPeak, std::abs (ol), std::abs (orr));
    }

    meter.store (juce::jmax (blockPeak, meter.load (std::memory_order_relaxed) * 0.85f), std::memory_order_relaxed);
    if (d == nullptr)
        playPosition.store (-1.0f, std::memory_order_relaxed);
}

} // namespace lr
