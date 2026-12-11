#include "DrumSeq.h"
#include <cmath>

namespace lr
{
juce::String DrumSeq::builtinName (int type)
{
    static const char* names[] = { "BD_deep_lo", "CLP_808", "RIM_kurz", "HH_noise" };
    return names[juce::jlimit (0, 3, type)];
}

std::unique_ptr<LoopData> DrumSeq::makeBuiltinSample (int type, double sampleRate)
{
    const double lengths[] = { 0.45, 0.35, 0.09, 0.12 };
    const int n = (int) (lengths[juce::jlimit (0, 3, type)] * sampleRate);
    auto d = std::make_unique<LoopData>();
    d->buffer.setSize (2, n);
    d->numFrames = n;
    d->sampleRate = sampleRate;
    d->numBeats = 1.0;
    d->name = builtinName (type);

    juce::Random rng (1234 + type);
    auto* L = d->buffer.getWritePointer (0);
    double phase = 0.0;
    float hp = 0.0f, lpState = 0.0f, prev = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sampleRate;
        float v = 0.0f;
        switch (type)
        {
            case 0: // deep kick: sine sweep 160 -> 42 Hz, soft click, exponential decay
            {
                const double f = 42.0 + 118.0 * std::exp (-t * 28.0);
                phase += juce::MathConstants<double>::twoPi * f / sampleRate;
                v = (float) (std::sin (phase) * std::exp (-t * 6.5));
                v += (float) (std::exp (-t * 900.0) * 0.35);
                v = std::tanh (v * 1.6f) * 0.9f;
                break;
            }
            case 1: // 808-ish clap: three noise bursts + band-passed tail
            {
                const float noise = rng.nextFloat() * 2.0f - 1.0f;
                lpState += 0.35f * (noise - lpState);
                const float band = noise - lpState;
                double env = std::exp (-t * 22.0);
                for (double b : { 0.0, 0.011, 0.022 })
                    if (t >= b && t < b + 0.008)
                        env = juce::jmax (env, std::exp (-(t - b) * 300.0));
                v = (float) (band * env * 1.4);
                break;
            }
            case 2: // rim: short pitched click
                phase += juce::MathConstants<double>::twoPi * 1750.0 / sampleRate;
                v = (float) ((std::sin (phase) * 0.8 + std::sin (phase * 0.53) * 0.4) * std::exp (-t * 70.0));
                break;
            default: // hihat: high-passed noise
            {
                const float noise = rng.nextFloat() * 2.0f - 1.0f;
                hp = 0.85f * (hp + noise - prev);
                prev = noise;
                v = hp * (float) std::exp (-t * 38.0) * 0.6f;
                break;
            }
        }
        L[i] = v;
    }
    // 2 ms fade out
    const int fade = juce::jmin (n, (int) (sampleRate * 0.002));
    for (int i = 0; i < fade; ++i)
        L[n - 1 - i] *= (float) i / fade;
    d->buffer.copyFrom (1, 0, d->buffer, 0, 0, n);
    d->computePeaks (64);
    return d;
}

void DrumSeq::prepare (double sampleRate)
{
    sr = sampleRate;
    filter.prepare (sampleRate);
    reset();
}

void DrumSeq::reset()
{
    for (auto& v : voices)
        v.pos = -1.0;
    lastStepIndex = -1;
    filter.reset();
}

void DrumSeq::flushNotes (juce::MidiBuffer& out, int pos) noexcept
{
    for (int v = 0; v < numVoices; ++v)
        if (noteOffIn[(size_t) v] >= 0)
        {
            out.addEvent (juce::MidiMessage::noteOff (sentCh[(size_t) v], sentNote[(size_t) v]), pos);
            noteOffIn[(size_t) v] = -1;
        }
}

void DrumSeq::process (double beatStart, double bps, bool playing, int n, const LoopChannel::Outputs& out,
                       juce::MidiBuffer* midiOut) noexcept
{
    const bool midi = midiOut != nullptr && p.midiOn != nullptr && p.midiOn->on();
    const bool internalSound = ! (midi && p.midiOnly->on());
    const int midiCh = p.midiCh != nullptr ? juce::jlimit (1, 16, p.midiCh->getIndex() + 1) : 10;
    const int gateSamples = (int) (0.03 * sr); // 30 ms notes: drum machines trigger on note-on
    if (midiOut != nullptr && midiWasOn && (! midi || ! playing))
        flushNotes (*midiOut, 0); // never leave hanging notes behind
    midiWasOn = midi && playing;
    const bool on = p.on->on() && playing;
    const float targetGain = (p.mute->on() ? 0.0f : p.vol->get() * p.vol->get() * 1.2f);
    const float crush = p.crush->get(), drive = p.drive->get();
    const int fmode = p.fltMode->getIndex();
    const float tx = p.fltX->get(), ty = p.fltY->get();
    const float sA = p.sendA->get(), sB = p.sendB->get(), sC = p.sendC->get();
    const float swing = p.swing->get() * 0.5f; // delay of odd 16ths in fractions of a 16th
    const float gCoef = 1.0f - std::exp (-1.0f / (0.006f * (float) sr));
    const float cCoef = 1.0f - std::exp (-1.0f / (0.02f * (float) sr));
    float peak = 0.0f;

    if (! playing)
    {
        lastStepIndex = -1;
        currentStep.store (-1, std::memory_order_relaxed);
    }

    for (int i = 0; i < n; ++i)
    {
        if (midi)
            for (int v = 0; v < numVoices; ++v)
                if (auto& off = noteOffIn[(size_t) v]; off >= 0 && --off < 0)
                    midiOut->addEvent (juce::MidiMessage::noteOff (sentCh[(size_t) v], sentNote[(size_t) v]), i);

        // ---- sequencing --------------------------------------------------------
        if (on && bps > 0.0)
        {
            const double sixteenths = (beatStart + bps * i) * 4.0;
            const auto idx = (long long) std::floor (sixteenths + 1.0e-7); // tolerate rounding: never a sample late
            const double frac = juce::jmax (0.0, sixteenths - (double) idx);
            const bool odd = (idx & 1) != 0;
            // swing: odd steps start a little later
            if (idx != lastStepIndex && (! odd || frac >= swing))
            {
                lastStepIndex = idx;
                const int step = (int) (((idx % numSteps) + numSteps) % numSteps);
                currentStep.store (step, std::memory_order_relaxed);
                for (int v = 0; v < numVoices; ++v)
                {
                    const float vel = p.steps[v][step]->get();
                    if (midi && vel > 0.001f)
                    {
                        auto& off = noteOffIn[(size_t) v];
                        if (off >= 0) // retrigger: close the previous note first
                            midiOut->addEvent (juce::MidiMessage::noteOff (sentCh[(size_t) v], sentNote[(size_t) v]), i);
                        sentNote[(size_t) v] = juce::jlimit (0, 127, juce::roundToInt (p.note[v]->get()));
                        sentCh[(size_t) v] = midiCh;
                        const auto velocity = (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (vel * p.level[v]->get() * 127.0f));
                        midiOut->addEvent (juce::MidiMessage::noteOn (midiCh, sentNote[(size_t) v], velocity), i);
                        off = gateSamples;
                    }
                    if (internalSound && vel > 0.001f && samples[(size_t) v].load (std::memory_order_relaxed) != nullptr)
                    {
                        voices[(size_t) v].pos = 0.0;
                        voices[(size_t) v].gain = vel * p.level[v]->get();
                        voices[(size_t) v].fadeIn = 16;
                        voiceFlash[(size_t) v].store (vel, std::memory_order_relaxed);
                    }
                }
            }
        }

        // ---- voices ------------------------------------------------------------
        float l = 0.0f, r = 0.0f;
        for (int v = 0; v < numVoices; ++v)
        {
            auto& vc = voices[(size_t) v];
            if (vc.pos < 0.0)
                continue;
            auto* d = samples[(size_t) v].load (std::memory_order_relaxed);
            if (d == nullptr || vc.pos >= d->numFrames - 1)
            {
                vc.pos = -1.0;
                continue;
            }
            const auto i0 = (int) vc.pos;
            const auto t = (float) (vc.pos - i0);
            float g = vc.gain;
            if (vc.fadeIn > 0)
                g *= 1.0f - vc.fadeIn-- / 16.0f;
            const auto* dl = d->buffer.getReadPointer (0);
            const auto* dr = d->buffer.getReadPointer (1);
            l += (dl[i0] + t * (dl[i0 + 1] - dl[i0])) * g;
            r += (dr[i0] + t * (dr[i0 + 1] - dr[i0])) * g;
            vc.pos += d->sampleRate / sr;
        }

        // ---- strip fx (same character as the loop channels) ---------------------
        sGain += (targetGain - sGain) * gCoef;
        sX += (tx - sX) * cCoef;
        sY += (ty - sY) * cCoef;

        if (crush > 0.005f)
        {
            const float step = 1.0f + crush * crush * 40.0f;
            holdPhase += 1.0f;
            if (holdPhase >= step)
            {
                holdPhase -= step;
                const float q = std::pow (2.0f, 15.0f - crush * 13.0f);
                holdL = std::round (l * q) / q;
                holdR = std::round (r * q) / q;
            }
            l = holdL;
            r = holdR;
        }

        if ((filterCounter++ & 31) == 0)
        {
            filterActive = true;
            if (fmode == 0 && sX > 0.995f && sY < 0.02f) filterActive = false;
            else if (fmode == 1 && sX < 0.005f && sY < 0.02f) filterActive = false;
            else if (fmode == 3 && std::abs (sX - 0.5f) < 0.03f) filterActive = false;
            else
            {
                const auto type = fmode == 1 ? MorphFilter::HighPass : fmode == 2 ? MorphFilter::BandPass : MorphFilter::LowPass;
                float hz = 20.0f * std::pow (1000.0f, sX);
                if (fmode == 3)
                    hz = sX < 0.5f ? 30.0f * std::pow (600.0f, sX / 0.47f) : 20.0f * std::pow (400.0f, (sX - 0.53f) / 0.47f);
                filter.set (fmode == 3 ? (sX < 0.5f ? MorphFilter::LowPass : MorphFilter::HighPass) : type, hz, sY);
            }
            if (! filterActive)
                filter.reset();
        }
        if (filterActive)
            filter.process (l, r);

        if (drive > 0.005f)
        {
            const float g = 1.0f + drive * 14.0f, comp = 1.0f / (1.0f + drive * 1.5f);
            l = std::tanh (l * g) * comp;
            r = std::tanh (r * g) * comp;
        }

        l *= sGain;
        r *= sGain;
        out.mixL[i] += l;
        out.mixR[i] += r;
        out.aL[i] += l * sA; out.aR[i] += r * sA;
        out.bL[i] += l * sB; out.bR[i] += r * sB;
        out.cL[i] += l * sC; out.cR[i] += r * sC;
        peak = juce::jmax (peak, std::abs (l), std::abs (r));
    }
    meter.store (juce::jmax (peak, meter.load (std::memory_order_relaxed) * 0.85f), std::memory_order_relaxed);
}

} // namespace lr
