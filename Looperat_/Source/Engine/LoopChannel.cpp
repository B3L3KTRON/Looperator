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
    eq.prepare (sampleRate);
    sr = sampleRate;
    grainLen = juce::jmax (256, (int) (0.04 * sampleRate));
    grainWindow.resize ((size_t) grainLen);
    for (int k = 0; k < grainLen; ++k)
        grainWindow[(size_t) k] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) k / (float) grainLen);
    filter.prepare (sampleRate);
    reset();
}

void LoopChannel::reset()
{
    eq.reset();
    for (auto& gr : grains) gr.on = false;
    klRunning = false;
    klMix = 0.0f;
    filter.reset();
    smoothedGain = 0.0f;
    sSendA = sSendB = sSendC = 0.0f;
    holdL = holdR = 0.0f;
    stutWas = false;
    xfCount = 0;
    prevFrame = -1.0;
    freeFrame = 0.0;
}

const double LoopChannel::patternSpeeds[3] = { 0.5, 1.0, 2.0 };

std::array<int, LoopChannel::patternSteps> LoopChannel::makeRandomPattern (float amount, juce::Random& rng)
{
    std::array<int, patternSteps> pat {};
    int prev = 0;
    for (int i = 0; i < patternSteps; ++i)
    {
        int v = i;
        if (rng.nextFloat() < amount)
        {
            const auto r = rng.nextFloat();
            if (r < 0.35f && i > 0)  v = prev;                 // repeat -> roll
            else if (r < 0.5f)       v = (i / 8) * 8;          // jump to beat start
            else                     v = rng.nextInt (patternSteps);
        }
        pat[(size_t) i] = v;
        prev = v;
    }
    return pat;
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
    const double patSpeed = patternSpeeds[juce::jlimit (0, 2, p.patSpeed->getIndex())];
    const bool rndOn = p.rnd->on();
    const bool keyLockOn = p.keyLock->on();
    const float phaseAmount = p.phDiv->get();
    const bool phaseOn = phaseAmount >= phaseDivOff;
    const double selA = juce::jlimit (0.0, 1.0, (double) p.selA->get());
    const double selB = juce::jlimit (0.0, 1.0, (double) p.selB->get());
    const bool synced = p.sync->on();
    const bool overdub = p.dub->on();

    eq.setTargets (KillEq::knobToGain (p.eqLo->get(), p.killLo->on()),
                   KillEq::knobToGain (p.eqMid->get(), p.killMid->on()),
                   KillEq::knobToGain (p.eqHi->get(), p.killHi->on()));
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

        // ---- grid selection (orange region in the waveform) -----------------
        const double seg = L / gridDiv;  // GRID SIZ: loop divided into N parts (as in Dschihad)
        const double R0 = juce::jlimit (0, gridDiv - 1, (int) std::floor (selA * gridDiv + 1.0e-6)) * seg;
        const double R1 = juce::jlimit (R0 + seg, L, std::ceil (selB * gridDiv - 1.0e-6) * seg);
        const double RL = juce::jmax (seg, R1 - R0);
        const int parts = juce::jmax (1, (int) std::lround (RL / seg));

        const double basePos = R0 + wrapPositive (lbRaw, RL); // runs in time, inside the selection
        double pos = basePos;
        double hotA = R0, hotB = R0 + RL;

        if (rndOn && parts > 1)
        {
            // RND: on every grid step jump to a random part of the selection (vocal cuts)
            const auto segIdx = (long long) std::floor (lbRaw / seg);
            if (segIdx != rndLastSeg)
            {
                rndLastSeg = segIdx;
                rngState = rngState * 1664525u + 1013904223u;
                rndPart = (int) ((rngState >> 8) % (juce::uint32) parts);
            }
            pos = R0 + rndPart * seg + wrapPositive (lbRaw, seg);
            hotA = R0 + rndPart * seg;
            hotB = hotA + seg;
        }
        else
        {
            rndLastSeg = LLONG_MIN;
        }

        if (patOn && ! rndOn)
        {
            // 32-step slice pattern inside the selection; SPEED changes the step length
            const double stepLen = RL / patternSteps / patSpeed;
            const auto stepIdx = (long long) std::floor (lbRaw / stepLen);
            const int step = (int) (((stepIdx % patternSteps) + patternSteps) % patternSteps);
            const int src = juce::jlimit (0, patternSteps - 1, p.steps[step]->getIndex());
            pos = R0 + wrapPositive (src * stepLen + (lbRaw - (double) stepIdx * stepLen), RL);
            if (i == 0)
                currentPatternStep.store (step, std::memory_order_relaxed);
        }
        else if (i == 0)
            currentPatternStep.store (-1, std::memory_order_relaxed);

        const double beatsPerSec = ctx.masterBps * sr;
        double repeatBeats = 0.0; // > 0 while a short repeat is running (for the crossfade length)
        if (phaseOn)
        {
            // PHASE /: the playing region shrinks, always restarting at its beginning, locked to the
            // master phase (phase mod len) – continuously down to 1 ms, where the repeat becomes a tone
            const double len = phaseDivLength (hotB - hotA, phaseAmount, beatsPerSec);
            repeatBeats = len;
            const double rel = (rndOn && parts > 1) ? wrapPositive (lbRaw, seg)
                                                   : (patOn ? pos - hotA : wrapPositive (lbRaw, RL));
            pos = hotA + wrapPositive (rel, len);
            hotB = hotA + len;
        }

        if (stutOn)
        {
            // Stutter roll: restart at the beginning of the current grid part, repeat,
            // then halve the length again and again until it buzzes ("drrrr").
            const double beatInc = synced ? ctx.playBps * speed : (d->sampleRate / sr * speed) / N * L;
            if (! stutWas)
            {
                stutWas = true;
                stutAnchor = std::floor (pos / seg + 1.0e-9) * seg;
                stutPhase = 0.0;
                stutCur = seg;
                stutRepeats = 0;
            }
            else
            {
                stutPhase += beatInc;
            }
            const double minLen = beatsPerSec > 0.0 ? minRepeatSeconds * beatsPerSec : seg / 512.0;
            while (stutPhase >= stutCur)
            {
                stutPhase -= stutCur;
                ++stutRepeats;
                const int needed = (stutCur >= seg * 0.999) ? 2 : 1; // full part twice, then accelerate
                if (stutRepeats >= needed && stutCur * 0.5 >= minLen)
                {
                    stutCur *= 0.5;
                    stutRepeats = 0;
                    stutPhase = std::fmod (stutPhase, stutCur);
                }
            }
            pos = wrapPositive (stutAnchor + stutPhase, L);
            repeatBeats = stutCur;
            hotA = stutAnchor;
            hotB = stutAnchor + stutCur;
        }
        else
        {
            stutWas = false;
        }

        if (i == 0)
        {
            hotStart.store ((float) (hotA / L), std::memory_order_relaxed);
            hotEnd.store ((float) (hotB / L), std::memory_order_relaxed);
        }

        if (reverse)
        {
            pos = L - pos;
            inc = -inc;
        }

        double frame = wrapPositive (pos / L * N, (double) N);

        // ---- overdub (writes at the un-manipulated position) --------------
        if (overdub && ctx.playing && ctx.inL != nullptr && ! stutOn && ! patOn && ! rndOn && ! phaseOn && ! reverse && ! d->isRecording)
        {
            const auto wf = (int) wrapPositive (basePos / L * N, (double) N);
            auto* wl = d->buffer.getWritePointer (0);
            auto* wr = d->buffer.getWritePointer (1);
            wl[wf] = juce::jlimit (-2.0f, 2.0f, wl[wf] + ctx.inL[i]);
            wr[wf] = juce::jlimit (-2.0f, 2.0f, wr[wf] + ctx.inR[i]);
        }

        // ---- declick: crossfade on discontinuities ------------------------
        bool jumped = false;
        if (prevFrame >= 0.0)
        {
            const double expected = wrapPositive (prevFrame + prevInc, (double) N);
            double diff = frame - expected;
            if (diff > N * 0.5) diff -= N;
            if (diff < -N * 0.5) diff += N;
            if (std::abs (diff) > 2.0 + std::abs (inc) * 2.0)
            {
                xfFrom = expected;
                // very short repeats (tone range): shorter crossfade so the waveform stays intact
                const double perSample = std::abs (inc) / N * L; // loop beats per output sample
                const int repeatSamples = (repeatBeats > 0.0 && perSample > 0.0) ? (int) (repeatBeats / perSample) : xfLen * 4;
                xfCur = juce::jlimit (4, xfLen, repeatSamples / 4);
                xfCount = xfCur;
                jumped = true;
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

        // micro-fade (1.5 ms) at the loop boundary: removes clicks from loops that are not cut on
        // zero crossings – applied to every read, including the crossfade tail
        const double fadeLen = juce::jmax (8.0, d->sampleRate * 0.0015);
        auto edgeGain = [&] (double fr)
        {
            if (! ctx.loopDeclick)
                return 1.0f;
            const double edge = juce::jmin (fr, (double) N - fr);
            return edge < fadeLen ? (float) (edge / fadeLen) : 1.0f;
        };

        float l, r;
        readStereo (frame, l, r);
        {
            const float g = edgeGain (frame);
            l *= g;
            r *= g;
        }
        if (xfCount > 0)
        {
            float ol, orr;
            readStereo (xfFrom, ol, orr);
            // the old trajectory must not run across the loop end into the next slice's attack
            const bool crossesEnd = (inc >= 0.0) ? (xfFrom < frame - N * 0.5 || xfFrom + std::abs (inc) * xfCount >= N)
                                                 : (xfFrom - std::abs (inc) * xfCount < 0.0);
            const float og = crossesEnd ? 0.0f : edgeGain (xfFrom);
            const float t = 1.0f - (float) xfCount / (float) xfCur;
            const float tailGain = (1.0f - t) * og;
            l = l * t + ol * tailGain;
            r = r * t + orr * tailGain;
            xfFrom = wrapPositive (xfFrom + inc, (double) N);
            --xfCount;
        }

        // ---- key-lock: play grains at the natural rate, placed on the beat-locked position --------
        {
            const double natRate = d->sampleRate / sr;
            const double beatsPerOut = std::abs (inc) / N * L;
            const bool shortRepeat = repeatBeats > 0.0 && beatsPerOut > 0.0 && repeatBeats / beatsPerOut < 2.0 * grainLen;
            const bool klWant = keyLockOn && N > 4 * grainLen && ! shortRepeat && std::abs (std::abs (inc) / natRate - 1.0) > 0.002;
            if (klWant || klMix > 0.0f)
            {
                const double dir = inc < 0.0 ? -natRate : natRate;
                if (klWant && ! klRunning)
                {
                    for (auto& gr : grains) gr.on = false;
                    grains[0] = { frame, grainLen / 2, true, 1.0f }; // start at full weight: no dip
                    grainTimer = grainLen / 2;
                    klRunning = true;
                }
                else if (jumped && klRunning)
                {
                    // hard cut (stutter, RND, pattern): running grains fade out fast, a new one starts here
                    for (auto& gr : grains)
                        if (gr.on && gr.tail >= 1.0f) gr.tail = 0.999f;
                    for (auto& gr : grains)
                        if (! gr.on) { gr = { frame, grainLen / 2, true, 1.0f }; break; }
                    grainTimer = grainLen / 2;
                }
                if (klRunning && --grainTimer <= 0)
                {
                    const int g = nextGrain (frame, *d);
                    grains[(size_t) g].pos = wrapPositive (grains[(size_t) g].pos, (double) N);
                    grainTimer = grainLen / 2;
                }
                float gl = 0.0f, gr2 = 0.0f;
                const float tailStep = 1.0f / (float) xfLen;
                for (auto& gr : grains)
                {
                    if (! gr.on) continue;
                    float a, b;
                    readStereo (gr.pos, a, b);
                    float w = grainWindow[(size_t) juce::jlimit (0, grainLen - 1, gr.age)];
                    if (gr.tail < 1.0f)
                    {
                        w *= gr.tail;
                        gr.tail -= tailStep;
                    }
                    w *= edgeGain (gr.pos);
                    gl += a * w;
                    gr2 += b * w;
                    gr.pos = wrapPositive (gr.pos + dir, (double) N);
                    if (++gr.age >= grainLen || gr.tail <= 0.0f)
                        gr.on = false;
                }
                klMix += ((klWant ? 1.0f : 0.0f) - klMix) * (1.0f - std::exp (-1.0f / (0.01f * (float) sr)));
                if (! klWant && klMix < 1.0e-4f)
                {
                    klMix = 0.0f;
                    klRunning = false;
                }
                l += (gl - l) * klMix;
                r += (gr2 - r) * klMix;
            }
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

        // ---- DJ kill EQ ---------------------------------------------------
        eq.process (l, r);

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

int LoopChannel::nextGrain (double target, const LoopData& d) noexcept
{
    // WSOLA: place the new grain near the beat-locked target where it best continues the grain
    // that is fading out (cross-correlation search ±6 ms) – keeps sines and pads free of phasing
    const int N = d.numFrames;
    const auto* L0 = d.buffer.getReadPointer (0);
    const auto* R0 = d.buffer.getReadPointer (1);
    auto wrapIdx = [N] (long long k) { return (int) (((k % N) + N) % N); };

    const Grain* ref = nullptr;
    for (auto& gr : grains)
        if (gr.on && gr.tail >= 1.0f && (ref == nullptr || gr.age > ref->age))
            ref = &gr;

    double best = target;
    if (ref != nullptr)
    {
        // reference: what the fading grain is about to play (mono, decimated by 2)
        constexpr int maxWin = 128;
        float refBuf[maxWin];
        const int win = juce::jmin (maxWin, (int) (0.004 * d.sampleRate) / 2);
        int ri = wrapIdx ((long long) std::floor (ref->pos));
        for (int k = 0; k < win; ++k)
        {
            refBuf[k] = L0[ri] + R0[ri];
            ri += 2; if (ri >= N) ri -= N;
        }
        auto score = [&] (long long cand)
        {
            int ci = wrapIdx (cand);
            float num = 0.0f, en = 1.0e-9f;
            for (int k = 0; k < win; ++k)
            {
                const float b = L0[ci] + R0[ci];
                num += refBuf[k] * b;
                en += b * b;
                ci += 2; if (ci >= N) ci -= N;
            }
            return num / std::sqrt (en);
        };
        // coarse-to-fine search ±6 ms around the beat-locked target
        const int search = (int) (0.006 * d.sampleRate);
        const long long t0 = (long long) std::floor (target);
        long long bestC = t0;
        float bestS = -1.0e30f;
        for (int off = -search; off <= search; off += 4)
            if (const float sc = score (t0 + off); sc > bestS) { bestS = sc; bestC = t0 + off; }
        const long long coarse = bestC;
        for (int off = -3; off <= 3; ++off)
            if (const float sc = score (coarse + off); sc > bestS) { bestS = sc; bestC = coarse + off; }
        best = target + (double) (bestC - t0);
    }

    int slot = 0;
    for (int g = 0; g < (int) grains.size(); ++g)
        if (! grains[(size_t) g].on) { slot = g; break; }
    grains[(size_t) slot] = { best, 0, true, 1.0f };
    return slot;
}

} // namespace lr

