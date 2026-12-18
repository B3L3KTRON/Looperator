#include <tuple>
#include "Control/Apc40.h"
#include <set>
// Headless tests: render the engine offline and check timing, DSP and control logic.
#include "Engine/Engine.h"
#include <juce_events/juce_events.h>
#include <cmath>
#include <iostream>

using namespace lr;

static int failures = 0, checks = 0;
#define CHECK(cond, msg) do { ++checks; if (! (cond)) { ++failures; std::cout << "  FAIL: " << msg << "  (" #cond ")\n"; } else std::cout << "  ok:   " << msg << "\n"; } while (0)

static constexpr double SR = 48000.0;
static constexpr int BS = 256;

struct Renderer
{
    Engine& e;
    juce::AudioBuffer<float> out { 2, 0 };
    juce::AudioBuffer<float> in { 2, BS };
    std::function<float (juce::int64)> inputFn;
    juce::int64 pos = 0;

    explicit Renderer (Engine& en) : e (en) {}

    void render (double seconds)
    {
        const int total = (int) (seconds * SR);
        const int start = out.getNumSamples();
        out.setSize (2, start + total, true, true);
        int done = 0;
        while (done < total)
        {
            const int n = juce::jmin (BS, total - done);
            for (int i = 0; i < n; ++i)
            {
                auto v = inputFn ? inputFn (pos + i) : 0.0f;
                in.setSample (0, i, v);
                in.setSample (1, i, v);
            }
            const float* ins[2] = { in.getReadPointer (0), in.getReadPointer (1) };
            float* outs[2] = { out.getWritePointer (0, start + done), out.getWritePointer (1, start + done) };
            e.processBlock (ins, 2, outs, 2, n);
            done += n;
            pos += n;
        }
        e.runHousekeeping();
    }

    /** steady level of a click (skips the first samples, where the crossfade ramps in) */
    float level (int onset) const { return out.getMagnitude (0, onset + 90, 50); }

    bool finite() const
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < out.getNumSamples(); ++i)
                if (! std::isfinite (out.getSample (c, i)))
                    return false;
        return true;
    }

    /** sample indices where the signal jumps above threshold after being quiet */
    std::vector<int> onsets (int from, int to, float thr = 0.12f) const
    {
        std::vector<int> r;
        int quiet = 1000, riseStart = -1;
        for (int i = from; i < juce::jmin (to, out.getNumSamples()); ++i)
        {
            auto v = std::abs (out.getSample (0, i));
            if (v > 0.05f && quiet > 2000)
                riseStart = i;                 // start of a new event
            if (v > thr && riseStart >= 0)
            {
                r.push_back (riseStart);
                riseStart = -1;
            }
            quiet = v > 0.05f ? 0 : quiet + 1;
        }
        return r;
    }
};

/** 2-beat loop with a short click at each beat start. */
static std::unique_ptr<LoopData> makeClickLoop (double beats, double bpm, float amp = 0.8f)
{
    auto d = std::make_unique<LoopData>();
    const int frames = (int) std::round (beats * 60.0 / bpm * SR);
    d->buffer.setSize (2, frames);
    d->buffer.clear();
    const int beatLen = frames / (int) beats;
    for (int b = 0; b < (int) beats; ++b)
        for (int i = 0; i < 200; ++i)
            for (int c = 0; c < 2; ++c)
                d->buffer.setSample (c, b * beatLen + i, amp * (b == 0 ? 1.0f : 0.6f));
    d->numFrames = frames;
    d->numBeats = beats;
    d->sampleRate = SR;
    d->name = "click";
    return d;
}

/** n-beat loop, one click per beat; each beat has its own level so tests can tell the parts apart. */
static std::unique_ptr<LoopData> makeStepLoop (int beats, double bpm)
{
    auto d = std::make_unique<LoopData>();
    const int beatLen = (int) std::round (60.0 / bpm * SR);
    d->buffer.setSize (2, beatLen * beats);
    d->buffer.clear();
    for (int b = 0; b < beats; ++b)
        for (int i = 0; i < 200; ++i)
            for (int c = 0; c < 2; ++c)
                d->buffer.setSample (c, b * beatLen + i, 0.25f + 0.15f * b);
    d->numFrames = beatLen * beats;
    d->numBeats = beats;
    d->sampleRate = SR;
    d->name = "steps";
    return d;
}

/** plays 2.5 s of a 4-beat step loop and returns the click level of each part (index = part) */
template <typename R>
static std::vector<float> referenceLevels (R& r)
{
    const int s0 = r.out.getNumSamples();
    r.render (2.5);
    std::vector<float> lv (4, -1.0f);
    for (auto o : r.onsets (s0, r.out.getNumSamples()))
        lv[(size_t) ((int) std::lround (o / SR * 2.0) % 4)] = r.level (o);
    for (auto v : lv)
        if (v < 0.0f)
            return {};
    return lv;
}

/** n-beat loop of a stereo sine (whole number of cycles, so it loops seamlessly) */
static std::unique_ptr<LoopData> makeSineLoop (int beats, double bpm, double hz, float amp = 0.5f)
{
    auto d = std::make_unique<LoopData>();
    const int frames = (int) std::round (beats * 60.0 / bpm * SR);
    const double cycles = std::round (hz * frames / SR);
    d->buffer.setSize (2, frames);
    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < 2; ++c)
            d->buffer.setSample (c, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * cycles * i / frames));
    d->numFrames = frames;
    d->numBeats = beats;
    d->sampleRate = SR;
    d->name = "sine";
    return d;
}

static double zeroCrossHz (const juce::AudioBuffer<float>& b, int from, int len)
{
    int zc = 0;
    for (int i = from + 1; i < from + len; ++i)
        if ((b.getSample (0, i - 1) < 0.0f) != (b.getSample (0, i) < 0.0f)) ++zc;
    return zc * 0.5 * SR / len;
}

static void resetEngine (Engine& e)
{
    e.params.set ("play", 0.0f);
    float silence[BS] = {};
    float* o[2] = { silence, silence };
    const float* i[2] = { silence, silence };
    e.processBlock (i, 2, o, 2, BS);
    for (int c = 0; c < Engine::numChannels; ++c)
        e.clearChannel (c);
    e.params.resetToDefaults (false);
    e.params.set ("limiter", 0.0f);
    e.prepare (SR, BS);
    e.runHousekeeping();
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    Engine e;
    e.prepare (SR, BS);

    std::cout << "\n[1] Parameter\n";
    CHECK (e.params.all().size() > 200, "Parameter registriert: " + std::to_string (e.params.all().size()));
    CHECK (e.params.find ("ch8.fltX") != nullptr, "ch8.fltX existiert");
    CHECK (e.params["ch3.fltX"].get() == 1.0f, "Filter X default offen (wie Dschihad /chN_Filter.x 1.)");

    std::cout << "\n[2] BPM aus Dateinamen (Original-Setlist)\n";
    CHECK (LoopData::detectBpmFromName ("BOSE-RMX-131") == 131.0, "BOSE-RMX-131");
    CHECK (LoopData::detectBpmFromName ("TONKA2008-130") == 130.0, "TONKA2008-130");
    CHECK (LoopData::detectBpmFromName ("li_booty_144") == 144.0, "li_booty_144");
    CHECK (LoopData::detectBpmFromName ("PARARMXbelektron125") == 125.0, "PARARMXbelektron125");
    CHECK (LoopData::detectBpmFromName ("GASTRODOSE") == 0.0, "GASTRODOSE -> unbekannt");
    CHECK (LoopData::guessBeats (60.0 / 131.0 * 8.0 * 1.02, 131.0) == 8.0, "8 Beats mit 2% Toleranz erkannt");

    std::cout << "\n[3] Phasenstarre Wiedergabe @120 BPM\n";
    resetEngine (e);
    e.params.set ("tempo", 120.0f);
    e.setLoop (0, makeClickLoop (2.0, 120.0));
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        r.render (4.0);
        CHECK (r.finite(), "keine NaN/Inf");
        auto on = r.onsets (0, r.out.getNumSamples());
        CHECK (on.size() >= 7, "Klicks gefunden: " + std::to_string (on.size()));
        bool aligned = true;
        for (auto s : on)
        {
            const double beat = s / (SR * 0.5);
            aligned = aligned && std::abs (beat - std::round (beat)) < 0.01;
        }
        CHECK (aligned, "alle Klicks liegen auf dem Beat-Raster (< 5 ms)");
    }

    std::cout << "\n[4] Tempo 90 BPM -> Loop folgt (Repitch)\n";
    resetEngine (e);
    e.params.set ("tempo", 90.0f);
    e.setLoop (0, makeClickLoop (2.0, 120.0));
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        r.render (4.0);
        auto on = r.onsets (0, r.out.getNumSamples());
        std::cout << "  (peak " << r.out.getMagnitude (0, 0, r.out.getNumSamples()) << ")\n";
        bool aligned = on.size() >= 5;
        for (auto s : on)
        {
            const double beat = s / (SR * 60.0 / 90.0);
            aligned = aligned && std::abs (beat - std::round (beat)) < 0.015;
        }
        CHECK (aligned, "Klicks im 90-BPM-Raster (" + std::to_string (on.size()) + ")");
    }

    std::cout << "\n[5] PhaseDiv 1/2 (halbe Geschwindigkeit)\n";
    resetEngine (e);
    e.setLoop (0, makeClickLoop (2.0, 120.0));
    e.params.set ("ch1.speed", 1.0f);
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        r.render (4.0);
        auto on = r.onsets (0, r.out.getNumSamples());
        bool ok = on.size() >= 3;
        for (size_t i = 1; i < on.size(); ++i)
            ok = ok && std::abs ((on[i] - on[i - 1]) - SR) < SR * 0.01; // 1 s apart
        CHECK (ok, "Klickabstand 1 s statt 0,5 s");
    }

    std::cout << "\n[6] Stutter-Roll: Grid-Teil wiederholen, immer schneller\n";
    resetEngine (e);
    e.setLoop (0, makeStepLoop (4, 120.0)); // 4 beats, 1 click per beat
    e.params.set ("ch1.stutLen", 2.0f);     // GRID 4 -> 1 part = 1 beat = 500 ms
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        r.render (0.01);
        e.params.set ("ch1.stut", 1.0f);
        r.render (1.6);
        auto on = r.onsets (0, r.out.getNumSamples());
        std::vector<double> iv;
        for (size_t k = 1; k < on.size(); ++k)
            iv.push_back ((on[k] - on[k - 1]) / SR);
        auto near = [] (double a, double b) { return std::abs (a - b) < 0.02; };
        // engage at 10 ms: the part plays twice in full (until 1.01 s), then the length halves each repeat
        CHECK (on.size() >= 4 && near (on[0] / SR, 0.51) && near (iv[0], 0.5) && near (iv[1], 0.25) && near (iv[2], 0.125),
               "Abstände 500/500/250/125 ms (startet am Grid-Teil und beschleunigt)");
        std::vector<float> pk;
        for (auto o : on) pk.push_back (r.level (o));
        bool sameStart = ! pk.empty();
        for (auto v : pk) sameStart = sameStart && std::abs (v - pk[0]) < 0.05f;
        CHECK (sameStart, "jede Wiederholung startet am Anfang desselben Grid-Teils");
        const int s0 = r.out.getNumSamples();
        r.render (1.0);
        CHECK (r.out.getRMSLevel (0, s0, r.out.getNumSamples() - s0) > 0.02f, "gehaltener Stutter brummt weiter (drrrr)");
        CHECK (e.getChannel (0).hotEnd.load() - e.getChannel (0).hotStart.load() < 0.02f, "Stutter-Länge ist auf wenige ms geschrumpft");
        e.params.set ("ch1.stut", 0.0f);
        CHECK (r.finite(), "Stutter: keine NaN");
    }

    std::cout << "\n[6b] Grid-Auswahl in der Wellenform\n";
    resetEngine (e);
    e.setLoop (0, makeStepLoop (4, 120.0));
    e.params.set ("ch1.stutLen", 2.0f); // GRID 4
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        auto beatPeak = referenceLevels (r);
        CHECK (beatPeak.size() == 4, "ohne Auswahl laufen alle 4 Teile");
        e.params.set ("ch1.selA", 0.5f);  // only part 3
        e.params.set ("ch1.selB", 0.75f);
        const int s0 = r.out.getNumSamples();
        r.render (2.0);
        auto on2 = r.onsets (s0, r.out.getNumSamples());
        bool allPart3 = on2.size() >= 3 && beatPeak.size() == 4;
        bool inTime = true;
        for (auto o : on2)
        {
            allPart3 = allPart3 && std::abs (r.level (o) - beatPeak[2]) < 0.03f;
            const double beat = o / SR * 2.0;
            inTime = inTime && std::abs (beat - std::round (beat)) < 0.02;
        }
        CHECK (allPart3, "nur der gewählte Teil 3 läuft (" + std::to_string (on2.size()) + " Klicks)");
        CHECK (inTime, "Auswahl bleibt im Takt");
        e.params.set ("ch1.selA", 0.25f); // parts 2..3 (drag)
        e.params.set ("ch1.selB", 0.75f);
        const int s1 = r.out.getNumSamples();
        r.render (2.0);
        auto on3 = r.onsets (s1, r.out.getNumSamples());
        bool seen2 = false, seen3 = false, other = false;
        for (auto o : on3)
        {
            auto v = r.level (o);
            if (std::abs (v - beatPeak[1]) < 0.03f) seen2 = true;
            else if (std::abs (v - beatPeak[2]) < 0.03f) seen3 = true;
            else other = true;
        }
        CHECK (seen2 && seen3 && ! other, "gezogene Auswahl 2–3 läuft im Wechsel");
    }

    std::cout << "\n[6d] PHASE / verkleinert den Loop\n";
    resetEngine (e);
    e.setLoop (0, makeStepLoop (4, 120.0));
    e.params.set ("ch1.stutLen", 2.0f); // GRID 4
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        auto beatPeak = referenceLevels (r); // ends at 2.5 s
        e.params.set ("ch1.selA", 0.5f);     // part 3 = 1 beat
        e.params.set ("ch1.selB", 0.75f);
        // exponential knob: amount for exactly half the region (1 beat -> 1/2 beat = 250 ms)
        const float half = (float) (15.0 * std::log (0.5) / std::log (0.001 * 2.0 / 1.0));
        e.params.set ("ch1.phDiv", half);
        r.render (0.5);
        const int s0 = r.out.getNumSamples();
        r.render (2.0);
        auto on = r.onsets (s0, r.out.getNumSamples());
        bool every250 = on.size() >= 7, allPart3 = beatPeak.size() == 4;
        for (size_t k = 1; k < on.size(); ++k)
            every250 = every250 && std::abs ((on[k] - on[k - 1]) / SR - 0.25) < 0.01;
        for (auto o : on)
            allPart3 = allPart3 && std::abs (r.level (o) - beatPeak[2]) < 0.03f;
        CHECK (every250 && allPart3, "PHASE / halbe Länge: Teil 3 startet alle 250 ms von vorne (" + std::to_string (on.size()) + " Klicks)");
        CHECK (std::abs (e.getChannel (0).hotEnd.load() - e.getChannel (0).hotStart.load() - 0.125f) < 0.001f, "oranger Bereich zeigt die verkleinerte Länge");
        e.params.set ("ch1.phDiv", 15.0f); // 1 ms repeat = tone
        r.render (0.3);
        const float tl = e.getChannel (0).hotEnd.load() - e.getChannel (0).hotStart.load();
        CHECK (std::abs (tl * 4.0f * 0.5f - 0.001f) < 0.0001f, "PHASE / 15 = 1 ms Wiederholung (Ton ~1 kHz)");
        const int s1 = r.out.getNumSamples();
        r.render (1.0);
        CHECK (r.out.getRMSLevel (0, s1, r.out.getNumSamples() - s1) > 0.02f && r.finite(), "PHASE / 15 klingt weiter (Ton)");
        CHECK (e.params["ch1.phDiv"].getText() == "15.0" && e.params["ch1.phDiv"].kind == ParamKind::Continuous,
               "PHASE / stufenlos (128 Schritte am Drehknopf)");
        CHECK (e.params.find ("ch1.phDiv")->oscAliases.contains ("/ch1_PhaseDiv.x"), "OSC /ch1_PhaseDiv.x steuert PHASE /");
    }

    std::cout << "\n[6e] Kompositionen: verschobene Loops wiederfinden\n";
    resetEngine (e);
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("looperat-test-set");
        dir.deleteRecursively();
        dir.getChildFile ("Loops/sub").createDirectory();
        auto loop = makeStepLoop (4, 120.0);
        auto wav = dir.getChildFile ("Loops/sub/debu_beat_32_71.wav");
        CHECK (loop->saveToWav (wav), "Test-Loop geschrieben");
        auto oldSet = e.scenes.file;
        e.saveSetlistAs (dir.getChildFile ("Mastercomp.json"));
        auto f1 = e.resolveAudioFile ("/Volumes/AlteFestplatte/Dschihad/debu_beat_32_71.aif");
        CHECK (f1 == wav, "alter Pfad (anderer Mac, .aif) findet die .wav im Setlist-Ordner");
        auto f2 = e.resolveAudioFile ("Macintosh HD:Loops:debu_beat_32_71.wav");
        CHECK (f2 == wav, "Mac-OS-9-Pfad mit Doppelpunkten wird aufgelöst");
        CHECK (e.resolveAudioFile (wav.getFullPathName()) == wav, "vorhandener Pfad bleibt");
        Scene sc;
        sc.name = "debu_142,8";
        sc.slots[0].file = "/alt/debu_beat_32_71.aif";
        e.scenes.scenes.push_back (sc);
        e.params.set ("play", 1.0f);
        e.launchScene ((int) e.scenes.scenes.size() - 1);
        const int want = (int) e.scenes.scenes.size() - 1;
        for (int k = 0; k < 400 && e.scenes.current != want; ++k)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            float silence[BS] = {};
            float* o[2] = { silence, silence };
            const float* in[2] = { silence, silence };
            e.processBlock (in, 2, o, 2, BS);
            e.runHousekeeping();
        }
        CHECK (e.getLoop (0) != nullptr && e.getLoop (0)->file == wav, "Komposition lädt den verschobenen Loop in Kanal 1");
        e.scenes.scenes.clear();
        e.scenes.file = oldSet;
        dir.deleteRecursively();
    }

    std::cout << "\n[6f] Master-Kompressor\n";
    {
        BusCompressor c;
        c.prepare (SR);
        auto run = [&] (BusCompressor::Settings st, float amp, double secs)
        {
            const int total = (int) (secs * SR);
            std::vector<float> l ((size_t) BS), r ((size_t) BS);
            float lastPeak = 0.0f;
            for (int pos = 0; pos < total; pos += BS)
            {
                for (int i = 0; i < BS; ++i)
                    l[(size_t) i] = r[(size_t) i] = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * (pos + i) / SR);
                c.process (l.data(), r.data(), BS, st);
                if (pos > total - (int) SR / 10)
                    for (auto v : l) lastPeak = juce::jmax (lastPeak, std::abs (v));
            }
            return lastPeak;
        };
        BusCompressor::Settings st;
        st.enabled = false;
        CHECK (std::abs (run (st, 0.5f, 0.3) - 0.5f) < 1.0e-3f, "aus = Signal unverändert");
        st.enabled = true; st.thresholdDb = -20.0f; st.ratio = 4.0f; st.kneeDb = 0.0f; st.attackMs = 1.0f;
        st.releaseS = 0.1f; st.hpf = 0.0f; st.makeupDb = 0.0f; st.mix = 1.0f;
        const float outPk = run (st, 0.5f, 1.0);
        const float outDb = juce::Decibels::gainToDecibels (outPk);
        // -6 dB in, threshold -20, 4:1 -> -20 + 14/4 = -16.5 dB
        CHECK (std::abs (outDb - (-16.5f)) < 1.0f, "4:1 ab -20 dB: -6 dB -> " + juce::String (outDb, 1).toStdString() + " dB (soll -16,5)");
        CHECK (std::abs (c.getGainReductionDb() - (-10.5f)) < 1.0f, "GR-Anzeige ~ -10,5 dB");
        st.mix = 0.0f;
        CHECK (std::abs (run (st, 0.5f, 0.5) - 0.5f) < 0.01f, "MIX 0 % = trocken (parallel)");
        st.mix = 1.0f; st.releaseS = -1.0f; st.hpf = 90.0f; st.makeupDb = 6.0f; st.kneeDb = 6.0f;
        const float a = run (st, 0.5f, 1.0);
        CHECK (std::isfinite (a) && a > 0.1f && a < 0.5f, "AUTO-Release + Sidechain-HPF + Makeup stabil");
        CHECK (std::abs (BusCompressor::curve (-30.0f, st) + 30.0f) < 1.0e-4f, "unter dem Threshold: 1:1");
    }

    std::cout << "\n[6h] Master-Limiter (True Peak, Look-ahead, Lautheit)\n";
    {
        MasterLimiter lim;
        lim.prepare (SR);
        MasterLimiter::Settings ls;
        ls.ceilingDb = -1.0f;
        auto run = [&] (std::function<float (int)> fn, double secs, float& outPeak)
        {
            const int total = (int) (secs * SR);
            std::vector<float> l ((size_t) BS), r ((size_t) BS);
            outPeak = 0.0f;
            for (int pos = 0; pos < total; pos += BS)
            {
                for (int i = 0; i < BS; ++i) l[(size_t) i] = r[(size_t) i] = fn (pos + i);
                lim.process (l.data(), r.data(), BS, ls);
                for (auto v : l) outPeak = juce::jmax (outPeak, std::abs (v));
            }
        };
        const float ceil = juce::Decibels::decibelsToGain (-1.0f);
        float pk = 0.0f;
        run ([] (int k) { return 2.0f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * k / SR); }, 1.0, pk);
        CHECK (pk <= ceil + 1.0e-4f, "+6 dB Sinus: Ausgang bleibt unter -1 dB (" + juce::String (juce::Decibels::gainToDecibels (pk), 2).toStdString() + " dB)");
        CHECK (lim.getGainReductionDb() < -6.0f, "GR ~ -7 dB angezeigt");
        lim.reset();
        // transient after silence: look-ahead must catch it without the safety clipper doing the work
        int clipped = 0;
        {
            std::vector<float> l ((size_t) BS), r ((size_t) BS);
            for (int b = 0; b < 40; ++b)
            {
                for (int i = 0; i < BS; ++i)
                {
                    const int k = b * BS + i;
                    l[(size_t) i] = r[(size_t) i] = (k >= 4800 && k < 4900) ? 1.6f * (float) std::sin (k * 0.3) : 0.0f;
                }
                lim.process (l.data(), r.data(), BS, ls);
                for (auto v : l) clipped += std::abs (v) >= ceil * 0.9999f ? 1 : 0;
            }
        }
        CHECK (clipped <= 2, "Transient wird per Look-ahead abgefangen, nicht geclippt (" + std::to_string (clipped) + " Samples am Limit)");
        lim.reset();
        // inter-sample peak: fs/4 sine at 45 degrees -> samples only 0.707, real peak 1.0
        ls.ceilingDb = -0.5f;
        run ([] (int k) { return (float) std::sin (juce::MathConstants<double>::halfPi * k + juce::MathConstants<double>::pi * 0.25); }, 0.5, pk);
        CHECK (lim.getGainReductionDb() < -0.2f, "True Peak erkannt: Samples 0,707, echter Peak 1,0 -> wird reduziert");
        lim.reset();
        ls.enabled = false;
        run ([] (int k) { return 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 997.0 * k / SR); }, 3.2, pk);
        CHECK (std::abs (lim.getShortTermLufs() - (-20.0f)) < 0.4f, "Lautheit: 997 Hz, -20 dBFS stereo = -20 LUFS (" + juce::String (lim.getShortTermLufs(), 2).toStdString() + ")");
        CHECK (lim.getLatency() == (int) (SR * 0.0015) + 6, "konstante Latenz ~1,6 ms (auch im Bypass)");
    }

    std::cout << "\n[6i] Kill-EQ\n";
    for (auto [hz, band, other] : { std::tuple<double, const char*, const char*> { 80.0, "killLo", "killHi" },
                                    { 1000.0, "killMid", "killLo" }, { 8000.0, "killHi", "killMid" } })
    {
        resetEngine (e);
        e.setLoop (0, makeSineLoop (4, 120.0, hz));
        e.params.set ("play", 1.0f);
        Renderer r (e);
        r.render (0.5);
        const float ref = r.out.getRMSLevel (0, r.out.getNumSamples() - (int) SR / 4, (int) SR / 4);
        e.params.set (juce::String ("ch1.") + other, 1.0f);
        r.render (0.4);
        const float keep = r.out.getRMSLevel (0, r.out.getNumSamples() - (int) SR / 4, (int) SR / 4);
        e.params.set (juce::String ("ch1.") + band, 1.0f);
        r.render (0.4);
        const float killed = r.out.getRMSLevel (0, r.out.getNumSamples() - (int) SR / 4, (int) SR / 4);
        CHECK (std::abs (juce::Decibels::gainToDecibels (keep / ref)) < 1.0f && killed < ref * 0.06f,
               std::to_string ((int) hz) + " Hz: anderes Band unberührt (" + juce::String (juce::Decibels::gainToDecibels (keep / ref), 2).toStdString()
               + " dB), eigenes Band gekillt (" + juce::String (juce::Decibels::gainToDecibels (killed / ref + 1.0e-9f), 1).toStdString() + " dB)");
        CHECK (r.finite(), "EQ: keine NaN");
    }
    {
        resetEngine (e);
        e.setLoop (0, makeSineLoop (4, 120.0, 500.0));
        e.params.set ("play", 1.0f);
        Renderer r (e);
        r.render (0.5);
        const float ref = r.out.getRMSLevel (0, r.out.getNumSamples() - (int) SR / 4, (int) SR / 4);
        for (auto id : { "ch1.eqLo", "ch1.eqMid", "ch1.eqHi" }) e.params.set (id, 1.0f); // all +6 dB
        r.render (0.4);
        const float up = r.out.getRMSLevel (0, r.out.getNumSamples() - (int) SR / 4, (int) SR / 4);
        CHECK (std::abs (juce::Decibels::gainToDecibels (up / ref) - 6.0f) < 0.6f, "alle Bänder +6 dB = +6 dB (Bänder summieren sauber)");
        CHECK (e.params["ch1.eqLo"].getText() == "6.0 dB" && KillEq::knobToGain (0.5f, false) == 1.0f && KillEq::knobToGain (0.0f, false) == 0.0f,
               "Regler: Mitte = 0 dB, links = KILL, rechts = +6 dB");
    }

    std::cout << "\n[6j] Key-Lock: Tempo ohne Tonhöhe\n";
    {
        resetEngine (e);
        e.setLoop (0, makeSineLoop (4, 120.0, 440.0));
        e.params.set ("tempo", 150.0f);
        e.params.set ("play", 1.0f);
        Renderer r (e);
        r.render (1.2);
        const double repitch = zeroCrossHz (r.out, r.out.getNumSamples() - (int) SR, (int) SR);
        CHECK (std::abs (repitch - 550.0) < 6.0, "ohne Key-Lock: 150 statt 120 BPM -> 440 Hz klingt als " + juce::String (repitch, 1).toStdString() + " Hz");
        e.params.set ("ch1.keyLock", 1.0f);
        r.render (1.2);
        const int s0 = r.out.getNumSamples() - (int) SR;
        const double locked = zeroCrossHz (r.out, s0, (int) SR);
        CHECK (std::abs (locked - 440.0) < 4.0, "mit Key-Lock bleibt die Tonhöhe: " + juce::String (locked, 1).toStdString() + " Hz");
        float lo = 10.0f, hi = 0.0f;
        for (int k = 0; k < 40; ++k)
        {
            const float v = r.out.getRMSLevel (0, s0 + k * (int) (SR / 40), (int) (SR / 40));
            lo = juce::jmin (lo, v); hi = juce::jmax (hi, v);
        }
        CHECK (juce::Decibels::gainToDecibels (hi / lo) < 1.5f, "Pegel gleichmäßig, kein Flattern (" + juce::String (juce::Decibels::gainToDecibels (hi / lo), 2).toStdString() + " dB)");
        const float posBefore = e.getChannel (0).playPosition.load();
        juce::ignoreUnused (posBefore);
        CHECK (r.finite(), "Key-Lock: keine NaN");
        e.params.set ("tempo", 90.0f); // slower than the loop
        r.render (1.2);
        const double slow = zeroCrossHz (r.out, r.out.getNumSamples() - (int) SR, (int) SR);
        CHECK (std::abs (slow - 440.0) < 4.0, "auch langsamer (90 BPM): " + juce::String (slow, 1).toStdString() + " Hz");
        e.params.set ("ch1.rnd", 1.0f);  // hard cuts with key-lock
        e.params.set ("ch1.stutLen", 3.0f);
        r.render (2.0);
        e.params.set ("ch1.stut", 1.0f);
        r.render (1.0);
        e.params.set ("ch1.stut", 0.0f);
        e.params.set ("ch1.rnd", 0.0f);
        CHECK (r.finite() && r.out.getMagnitude (0, r.out.getNumSamples() - (int) SR, (int) SR) <= 0.6f, "Key-Lock + RND + Stutter stabil");
        e.params.set ("ch1.keyLock", 0.0f);
        r.render (0.2);
        e.params.set ("tempo", 120.0f);
    }

    std::cout << "\n[6k] Import alter DSCHIHAD-Sets (coll)\n";
    {
        auto en = DschihadImport::parseColl ("1, lime 130 info;\n2, bastard 27;\n3, 0;\n"
                                            "4, sehnsucht 126 debu_beat_32_71.aif \"my loop.wav\" bass\\ 2.aif;");
        CHECK (en.size() == 3, "3 Einträge erkannt (leerer Eintrag 0 übersprungen): " + std::to_string (en.size()));
        if (en.size() == 3)
        {
            CHECK (en[0].name == "lime" && en[0].tempo == 130.0, "Name + Tempo: lime 130");
            CHECK (en[2].audio.size() == 3 && en[2].audio[1] == "my loop.wav" && en[2].audio[2] == "bass 2.aif",
                   "Loop-Dateien inkl. Leerzeichen erkannt");
        }
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("looperat-import");
        dir.deleteRecursively();
        dir.createDirectory();
        dir.getChildFile ("set_rave").replaceWithText ("1, jet 130;\n2, under 128;\n");
        dir.getChildFile ("jet").replaceWithText ("1, JET_bass_64.aif;\n2, JET_pad_128.aif;\n3, JET_nord_64.aif;\n");
        juce::String report;
        auto sc = DschihadImport::toScenes (dir.getChildFile ("set_rave"), report);
        CHECK (sc.size() == 2 && sc[0].name == "jet" && sc[0].tempo == 130.0 && sc[0].slots[1].file == "JET_pad_128.aif",
               "Set -> Kompositionen, Loops aus der Kompositions-Datei: " + report.toStdString());
        dir.getChildFile ("leer").create();
        DschihadImport::toScenes (dir.getChildFile ("leer"), report);
        CHECK (report.contains ("0 Byte"), "leere Datei (verlorener Inhalt) wird klar gemeldet");
        dir.deleteRecursively();
    }

    std::cout << "\n[6l] Live-Sicherheit\n";
    resetEngine (e);
    {
        e.setLoop (0, makeStepLoop (4, 120.0));
        e.params.set ("lock", 1.0f);
        e.clearChannel (0);
        CHECK (e.getLoop (0) != nullptr, "LOCK: Kanal leeren per Maus blockiert");
        e.params.set ("lock", 0.0f);
        // autosave round trip uses the real settings folder: keep a copy of any existing one
        auto f = Engine::autosaveFile();
        juce::MemoryBlock backup;
        const bool had = f.existsAsFile() && f.loadFileAsData (backup);
        e.params.set ("ch1.eqLo", 0.2f);
        CHECK (e.autosave() && f.existsAsFile(), "Autosave geschrieben (inkl. Aufnahme als WAV)");
        e.params.set ("ch1.eqLo", 0.5f);
        e.params.set ("play", 1.0f);
        CHECK (e.restoreAutosave(), "Autosave wiederhergestellt");
        for (int k = 0; k < 100 && std::abs (e.params["ch1.eqLo"].get() - 0.2f) > 1.0e-4f; ++k)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            float silence[BS] = {};
            float* o[2] = { silence, silence };
            const float* in[2] = { silence, silence };
            e.processBlock (in, 2, o, 2, BS);
            e.runHousekeeping();
        }
        CHECK (std::abs (e.params["ch1.eqLo"].get() - 0.2f) < 1.0e-4f && e.getLoop (0) != nullptr, "Zustand (EQ, Loop) ist zurück");
        if (had) f.replaceWithData (backup.getData(), backup.getSize()); else f.deleteFile();
    }

    std::cout << "\n[6n] Set packen und wieder laden (.looperat)\n";
    resetEngine (e);
    {
        auto src = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("looperat-pack-src");
        src.deleteRecursively();
        src.getChildFile ("a").createDirectory();
        src.getChildFile ("b").createDirectory();
        auto wav1 = src.getChildFile ("a/beat_4_120.wav"), wav2 = src.getChildFile ("b/beat_4_120.wav"); // same name, different files
        makeStepLoop (4, 120.0)->saveToWav (wav1);
        makeSineLoop (4, 120.0, 330.0)->saveToWav (wav2);
        auto oldSet = e.scenes.file;
        auto oldScenes = e.scenes.scenes;
        e.saveSetlistAs (src.getChildFile ("Gig.json"));
        Scene s1; s1.name = "eins"; s1.tempo = 120.0; s1.slots[0].file = wav1.getFullPathName(); s1.slots[1].file = wav2.getFullPathName();
        e.scenes.scenes = { s1 };
        e.setLoop (2, makeSineLoop (4, 120.0, 550.0)); // live recording, never saved
        auto pkg = src.getChildFile ("Gig.looperat");
        juce::String report;
        CHECK (e.exportPackage (pkg, report) && pkg.existsAsFile(), "gepackt: " + report.toStdString());
        juce::ZipFile z (pkg);
        CHECK (z.getEntry ("setlist.json") != nullptr && z.getNumEntries() == 4,
               "Paket enthält Setlist + 3 Samples (gleiche Namen getrennt, Live-Aufnahme dabei): " + std::to_string (z.getNumEntries()));
        // simulate another Mac: originals gone
        src.getChildFile ("a").deleteRecursively();
        src.getChildFile ("b").deleteRecursively();
        resetEngine (e);
        CHECK (e.importPackage (pkg, report), "geladen: " + report.toStdString());
        const int idx = 0;
        e.params.set ("play", 1.0f);
        e.launchScene (idx);
        for (int k = 0; k < 400 && e.scenes.current != idx; ++k)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            float silence[BS] = {};
            float* o[2] = { silence, silence };
            const float* in[2] = { silence, silence };
            e.processBlock (in, 2, o, 2, BS);
            e.runHousekeeping();
        }
        auto* l0 = e.getLoop (0);
        auto* l1 = e.getLoop (1);
        CHECK (l0 != nullptr && l1 != nullptr && l0->file.isAChildOf (e.scenes.file.getParentDirectory())
                   && l0->file != l1->file,
               "Komposition lädt die Samples aus dem entpackten Paket (Originale gelöscht)");
        CHECK (e.scenes.scenes.size() == 2 && e.scenes.scenes[1].name.contains ("Aktueller Stand"), "aktueller Stand als eigene Komposition mitgepackt");
        {
            auto bad = src.getChildFile ("evil.looperat");
            auto t = src.getChildFile ("x.txt");
            t.replaceWithText ("x");
            juce::ZipFile::Builder b;
            b.addFile (t, 0, "setlist.json");
            b.addFile (t, 0, "../../evil.txt");
            { juce::FileOutputStream os (bad); b.writeToStream (os, nullptr); }
            juce::String rep;
            CHECK (! e.importPackage (bad, rep) && ! SceneStore::setsDir().getSiblingFile ("evil.txt").exists(),
                   "manipuliertes Paket mit ../-Pfaden wird abgelehnt");
        }
        auto unpacked = e.scenes.file.getParentDirectory();
        e.scenes.scenes = oldScenes;
        e.scenes.file = oldSet;
        resetEngine (e);
        unpacked.deleteRecursively();
        src.deleteRecursively();
    }

    std::cout << "\n[6o] Mitschnitt mit Einzelspuren (Stems)\n";
    resetEngine (e);
    {
        e.setLoop (0, makeSineLoop (4, 120.0, 220.0, 0.2f));
        e.setLoop (1, makeStepLoop (4, 120.0));
        e.params.set ("ch2.vol", 0.3f);
        e.params.set ("ch1.sendC", 0.5f);       // hall -> FX stem
        e.params.set ("drum.on", 1.0f);
        // deterministic drums (the dice would make the level random): kick on 1 and 3, hat on the offbeats
        for (int v = 0; v < DrumSeq::numVoices; ++v)
            for (int st = 0; st < DrumSeq::numSteps; ++st)
                e.params.set (*e.getDrums().p.steps[v][st], (v == 0 && st % 8 == 0) || (v == 3 && st % 4 == 2) ? 0.5f : 0.0f);
        e.params.set ("master", std::sqrt (0.8f)); // master gain = 1.0 (mg^2 * 1.25)
        e.params.set ("limiter", 0.0f);             // stems are taken before the master section: compare without limiting
        e.params.set ("play", 1.0f);
        e.params.set ("recStems", 1.0f);
        Renderer r (e);
        r.render (0.2);
        CHECK (e.startOutputRecording(), "Mitschnitt mit Stems gestartet");
        r.render (2.0);
        e.stopOutputRecording();
        const auto folder = e.getLastMixdown();
        auto files = folder.findChildFiles (juce::File::findFiles, false, "*.wav");
        CHECK (folder.isDirectory() && files.size() == 12, "Ordner mit Master + 11 Spuren: " + std::to_string (files.size()) + " Dateien");
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        auto read = [&] (const juce::String& name)
        {
            juce::AudioBuffer<float> b;
            if (std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (folder.getChildFile (name))); rd != nullptr)
            {
                b.setSize (2, (int) rd->lengthInSamples);
                rd->read (&b, 0, (int) rd->lengthInSamples, 0, true, true);
            }
            return b;
        };
        auto master = read ("00 Master.wav");
        juce::AudioBuffer<float> sum (2, master.getNumSamples());
        sum.clear();
        bool sameLen = master.getNumSamples() > (int) SR;
        for (int i = 0; i < Engine::numStems; ++i)
        {
            auto st = read (juce::String (i + 1).paddedLeft ('0', 2) + " " + Engine::stemName (i) + ".wav");
            sameLen = sameLen && st.getNumSamples() == master.getNumSamples();
            for (int c = 0; c < 2; ++c)
                sum.addFrom (c, 0, st, c, 0, juce::jmin (st.getNumSamples(), sum.getNumSamples()));
        }
        CHECK (sameLen, "alle Dateien exakt gleich lang");
        double err = 0.0, ref = 0.0;
        for (int i = (int) SR / 2; i < master.getNumSamples() - e.limiter.getLatency(); ++i) // tail: still in the limiter
        {
            const double d = master.getSample (0, i) - sum.getSample (0, i);
            err += d * d;
            ref += (double) master.getSample (0, i) * master.getSample (0, i);
        }
        const double db = 10.0 * std::log10 ((err + 1.0e-20) / (ref + 1.0e-20));
        CHECK (master.getMagnitude (0, 0, master.getNumSamples()) < 0.99f, "Testsignal bleibt unter 0 dBFS");
        CHECK (db < -60.0, "Summe der Spuren = Master, sample-genau (Abweichung " + juce::String (db, 1).toStdString() + " dB)");
        auto fx = read ("11 FX (Delays, Hall, Pad).wav");
        CHECK (fx.getRMSLevel (0, 0, fx.getNumSamples()) > 1.0e-3f, "Hall landet in der FX-Spur");
        folder.deleteRecursively();
        e.params.set ("limiter", 1.0f);
        e.params.set ("recStems", 0.0f);
        e.params.set ("master", 0.8f);
    }

    std::cout << "\n[6p] Presets: auswählen ≠ laden, einzelne Spuren laden (1–8, D)\n";
    resetEngine (e);
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("looperat-presets");
        dir.deleteRecursively();
        dir.createDirectory();
        juce::StringArray f;
        for (int k = 0; k < 4; ++k)
        {
            auto w = dir.getChildFile ("loop" + juce::String (k) + ".wav");
            makeSineLoop (4, 120.0, 200.0 + 100.0 * k, 0.1f)->saveToWav (w);
            f.add (w.getFullPathName());
        }
        auto oldScenes = e.scenes.scenes;
        auto oldFile = e.scenes.file;
        Scene a; a.name = "A"; a.tempo = 120.0; a.slots[0].file = f[0]; a.slots[1].file = f[1];
        a.params = { { "ch1.vol", 0.5f }, { "ch2.vol", 0.5f } };
        Scene b; b.name = "B"; b.tempo = 140.0; b.slots[0].file = f[2]; b.slots[1].file = f[3]; b.slots[2].file = f[3];
        b.params = { { "ch1.vol", 0.9f }, { "ch2.vol", 0.3f }, { "ch3.vol", 0.7f } };
        for (int st = 0; st < DrumSeq::numSteps; ++st)
            b.params["drum.v1.s" + juce::String (st + 1)] = st == 3 ? 0.77f : 0.0f;
        e.scenes.scenes = { a, b };
        e.params.set ("play", 1.0f);
        auto pump = [&] (int blocks)
        {
            for (int k = 0; k < blocks; ++k)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
                float silence[BS] = {};
                float* o[2] = { silence, silence };
                const float* in[2] = { silence, silence };
                e.processBlock (in, 2, o, 2, BS);
                e.runHousekeeping();
            }
        };
        auto fileOf = [&] (int c) { auto* d = e.getLoop (c); return d != nullptr ? d->file.getFileName() : juce::String ("-"); };
        // loads are asynchronous and land on the next bar: pump until done (or give up after ~10 s of audio)
        auto pumpUntil = [&] (std::function<bool()> done) { for (int k = 0; k < 1000 && ! done(); ++k) pump (1); return done(); };
        e.params.set ("scene.load", 1.0f); // nothing picked yet -> message only
        e.pickScene (0);
        e.params.set ("scene.load", 1.0f);
        CHECK (pumpUntil ([&] { return fileOf (0) == "loop0.wav" && fileOf (1) == "loop1.wav" && e.scenes.current == 0; }),
               "LOAD ALL lädt Preset A komplett");

        e.pickScene (1);
        pump (300);
        CHECK (fileOf (0) == "loop0.wav" && e.scenes.current == 0 && std::abs (e.params["tempo"].get() - 120.0f) < 0.01f,
               "Preset B nur ausgewählt: nichts geladen, Tempo bleibt");
        e.params.set ("scene.next", 1.0f); // MIDI ◀ ▶ only select as well
        CHECK (pumpUntil ([&] { return e.getPickedScene() == 0; }) && fileOf (0) == "loop0.wav", "▶ (auch per MIDI) wählt nur aus");
        e.pickScene (1);

        e.params.set ("ch2.loadPreset", 1.0f);  // tile "2"
        e.params.set ("ch3.loadPreset", 1.0f);  // tile "3" right after (both must arrive)
        CHECK (pumpUntil ([&] { return fileOf (1) == "loop3.wav" && fileOf (2) == "loop3.wav"; }) && fileOf (0) == "loop0.wav",
               "Spur 2 und 3 einzeln aus B geladen, Spur 1 bleibt A");
        pumpUntil ([&] { return std::abs (e.params["ch3.vol"].get() - 0.7f) < 1.0e-4f; });
        CHECK (std::abs (e.params["ch2.vol"].get() - 0.3f) < 1.0e-4f && std::abs (e.params["ch3.vol"].get() - 0.7f) < 1.0e-4f
                   && std::abs (e.params["ch1.vol"].get() - 0.5f) < 1.0e-4f,
               "Einstellungen nur der geladenen Spuren übernommen");
        CHECK (std::abs (e.params["tempo"].get() - 120.0f) < 0.01f && e.scenes.current == 0, "Tempo und aktuelles Preset unverändert");

        e.params.set ("drum.loadPreset", 1.0f); // tile "D"
        CHECK (pumpUntil ([&] { return std::abs (e.getDrums().p.steps[0][3]->get() - 0.77f) < 1.0e-4f; }) && fileOf (0) == "loop0.wav",
               "D lädt nur die Drums aus B");

        e.params.set ("scene.load", 1.0f);
        CHECK (pumpUntil ([&] { return fileOf (0) == "loop2.wav" && e.scenes.current == 1 && std::abs (e.params["tempo"].get() - 140.0f) < 0.01f; }),
               "LOAD ALL lädt B komplett inkl. Tempo");
        e.scenes.scenes = oldScenes;
        e.scenes.file = oldFile;
        e.pickScene (-1);
        resetEngine (e);
        e.params.set ("tempo", 120.0f);
        dir.deleteRecursively();
    }

    std::cout << "\n[6q] Drum-Machine spielt externe Drum-Machine (MIDI-Noten, z. B. TR-8)\n";
    resetEngine (e);
    {
        auto& d = e.getDrums();
        for (int v = 0; v < DrumSeq::numVoices; ++v)
            for (int st = 0; st < DrumSeq::numSteps; ++st)
                e.params.set (*d.p.steps[v][st], (v == 0 && st % 4 == 0) ? 1.0f : (v == 3 && st % 2 == 1) ? 0.5f : 0.0f);
        e.params.set ("drum.on", 1.0f);
        e.params.set ("drum.swing", 0.0f);
        e.params.set ("drum.midiOn", 1.0f);
        std::vector<float> L ((size_t) BS), R ((size_t) BS), z ((size_t) BS);
        LoopChannel::Outputs o { L.data(), R.data(), z.data(), z.data(), z.data(), z.data(), z.data(), z.data() };
        juce::MidiBuffer mb;
        mb.ensureSize (4096);
        const double bps = 2.0 / SR; // 120 BPM
        std::vector<std::tuple<long long, int, int, int>> ons; // sample, note, vel, channel
        int offs = 0;
        float audioPeak = 0.0f;
        auto run = [&] (double seconds, long long& pos)
        {
            for (int b = 0; b < (int) (seconds * SR / BS); ++b, pos += BS)
            {
                std::fill (L.begin(), L.end(), 0.0f); std::fill (R.begin(), R.end(), 0.0f);
                mb.clear();
                d.process (pos * bps, bps, true, BS, o, &mb);
                for (const auto meta : mb)
                {
                    const auto m = meta.getMessage();
                    if (m.isNoteOn()) ons.emplace_back (pos + meta.samplePosition, m.getNoteNumber(), m.getVelocity(), m.getChannel());
                    else if (m.isNoteOff()) ++offs;
                }
                for (auto v : L) audioPeak = juce::jmax (audioPeak, std::abs (v));
            }
        };
        long long pos = 0;
        run (2.0, pos); // one bar
        int kicks = 0, hats = 0;
        bool timing = true, chan = true;
        for (auto& [smp, note, vel, ch] : ons)
        {
            if (note == 36) ++kicks;
            if (note == 42) ++hats;
            chan = chan && ch == 10;
            const double sixteenth = smp / (SR / 8.0);
            timing = timing && std::abs (sixteenth - std::round (sixteenth)) < 1.0e-6;
        }
        CHECK (kicks == 4 && hats == 8, "1 Takt: 4 Kicks (Note 36) und 8 Hats (Note 42): " + std::to_string (kicks) + "/" + std::to_string (hats));
        CHECK (timing && chan, "sample-genau auf dem 16tel-Raster, MIDI-Kanal 10");
        CHECK (offs >= (int) ons.size() - 2, "zu jeder Note ein Note-Off");
        CHECK (audioPeak > 0.01f, "interne Sounds spielen weiter mit");
        // velocities follow step value x lane level
        bool velOk = true;
        for (auto& [smp, note, vel, ch] : ons)
            if (note == 42) velOk = velOk && std::abs (vel - juce::roundToInt (0.5f * d.p.level[3]->get() * 127.0f)) <= 1;
        CHECK (velOk, "Anschlagstärke = Step-Wert × Spur-Level");
        e.params.set ("drum.midiOnly", 1.0f);
        e.params.set ("drum.v1.note", 35.0f);
        ons.clear(); audioPeak = 0.0f;
        run (1.0, pos);
        int k35 = 0;
        for (auto& t : ons) k35 += std::get<1> (t) == 35 ? 1 : 0;
        CHECK (k35 >= 2 && audioPeak < 1.0e-4f, "nur MIDI: interne Sounds stumm, eigene Note (35) gesendet");
        // stop right after a kick: its note must be closed
        pos = (pos / 24000 + 1) * 24000; // next beat
        mb.clear();
        d.process (pos * bps, bps, true, BS, o, &mb); // kick at sample 0 of this block
        pos += BS;
        mb.clear();
        offs = 0;
        d.process (pos * bps, bps, false, BS, o, &mb);
        for (const auto meta : mb) offs += meta.getMessage().isNoteOff() ? 1 : 0;
        CHECK (offs >= 1, "Stop schließt hängende Noten");
        e.params.set ("drum.midiOn", 0.0f);
        e.params.set ("drum.midiOnly", 0.0f);
        e.params.set ("drum.v1.note", 36.0f);
    }

    std::cout << "\n[6r] Akai APC40 / APC40 mkII Belegung\n";
    resetEngine (e);
    {
        auto pumpMsgs = [&] { for (int k = 0; k < 20; ++k) juce::MessageManager::getInstance()->runDispatchLoopUntil (2); };
        auto cc = [&] (int ch, int num, int val) { e.midiMap.handle (juce::MidiMessage::controllerEvent (ch, num, val)); };
        auto on = [&] (int ch, int note) { e.midiMap.handle (juce::MidiMessage::noteOn (ch, note, (juce::uint8) 127)); };
        auto off = [&] (int ch, int note) { e.midiMap.handle (juce::MidiMessage::noteOff (ch, note)); };
        auto backup = e.midiMap.toVar();

        Apc40::installMapping (e, Apc40::Model::Mk2, false);
        CHECK (e.midiMap.getNumMappings() > 150, "mkII-Belegung angelegt: " + std::to_string (e.midiMap.getNumMappings()) + " Zuordnungen");
        cc (3, 0x07, 127);
        CHECK (e.params["ch3.vol"].getNorm() > 0.99f, "Fader 3 -> Lautstärke Kanal 3");
        on (1, 0x32); off (1, 0x32);
        CHECK (e.params["ch1.mute"].on(), "Activator 1 -> MUTE Kanal 1 (Umschalten)");
        on (1, 0x32); off (1, 0x32);
        on (5, 0x34);
        const bool held = e.params["ch5.stut"].on();
        off (5, 0x34);
        CHECK (held && ! e.params["ch5.stut"].on(), "Clip Stop 5 -> Stutter nur solange gedrückt");
        cc (1, 0x10 + 5, 127);
        CHECK (e.params["ch6.phDiv"].get() > 14.9f, "Device-Regler 6 -> PHASE / Kanal 6");
        cc (1, 0x30 + 1, 0);
        CHECK (e.params["ch2.fltX"].getNorm() < 0.01f, "oberer Regler 2 -> Filter Kanal 2");
        on (1, 32 + 1); off (1, 32 + 1); // mkII: top row, track 2
        pumpMsgs();
        CHECK (std::abs (e.params["ch2.selA"].get()) < 1.0e-4f && std::abs (e.params["ch2.selB"].get() - 0.25f) < 1.0e-4f,
               "Raster Reihe 1, Spur 2 -> erstes Viertel (orange)");
        on (1, 0 + 1); off (1, 0 + 1); // bottom row = whole loop
        pumpMsgs();
        CHECK (e.params["ch2.selB"].get() > 0.999f, "Raster Reihe 5 -> ganzer Loop");
        const float t0 = e.params["tempo"].get();
        cc (1, 0x0D, 2);
        const float t1 = e.params["tempo"].get();
        cc (1, 0x0D, 127);
        CHECK (std::abs (t1 - t0 - 1.0f) < 1.0e-3f && std::abs (e.params["tempo"].get() - t0 - 0.5f) < 1.0e-3f,
               "Tempo-Regler relativ: +2 Ticks = +1 BPM, -1 Tick = -0,5 BPM");
        cc (1, 0x0F, 0);
        CHECK (e.params["friction"].getNorm() < 0.01f, "Crossfader -> FRICTION");

        Apc40::installMapping (e, Apc40::Model::Mk1, false);
        on (4, 0x35 + 2); off (4, 0x35 + 2); // APC40: row 3 on track channel 4
        pumpMsgs();
        CHECK (std::abs (e.params["ch4.selA"].get() - 0.5f) < 1.0e-4f && std::abs (e.params["ch4.selB"].get() - 0.75f) < 1.0e-4f,
               "APC40 (erstes Modell): Reihe 3, Spur 4 -> drittes Viertel");
        {
            Apc40Feedback fb (e); // no device attached: must stay quiet and safe
            fb.setEnabled (true, Apc40::Model::Mk2, false);
            pumpMsgs();
            CHECK (! fb.isConnected(), "LED-Rückmeldung ohne Gerät: kein Fehler");
        }
        e.midiMap.fromVar (backup);
        e.params.set ("tempo", 120.0f);
    }

    std::cout << "\n[6m] CPU-Last (Benchmark)\n";
    {
        auto bench = [&] (const char* what, std::function<void()> setup)
        {
            resetEngine (e);
            for (int c = 0; c < Engine::numChannels; ++c)
                e.setLoop (c, makeSineLoop (4, 120.0, 220.0 + 55.0 * c, 0.15f));
            e.params.set ("play", 1.0f);
            setup();
            Renderer r (e);
            r.render (0.5); // warm up
            const double secs = 6.0;
            const auto t0 = juce::Time::getHighResolutionTicks();
            r.render (secs);
            const double used = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
            const double pct = 100.0 * used / secs;
            std::cout << "    " << what << ": " << juce::String (pct, 1) << " % eines CPU-Kerns\n";
            return pct;
        };
        bench ("8 Kanaele, nur Wiedergabe", [] {});
        const double worst = bench ("8 Kanaele, ALLES an (Key-Lock, EQ, Filter, Crush, Drive, Sends, Drums, Comp, Limiter 5 ms, Pad)", [&]
        {
            for (int c = 1; c <= 8; ++c)
            {
                auto id = [c] (const char* n) { return "ch" + juce::String (c) + "." + n; };
                e.params.set (id ("keyLock"), 1.0f);
                e.params.set (id ("eqLo"), 0.3f); e.params.set (id ("eqHi"), 0.7f);
                e.params.set (id ("fltX"), 0.5f); e.params.set (id ("fltY"), 0.5f);
                e.params.set (id ("crush"), 0.3f); e.params.set (id ("drive"), 0.3f);
                e.params.set (id ("sendA"), 0.5f); e.params.set (id ("sendB"), 0.5f); e.params.set (id ("sendC"), 0.5f);
            }
            e.params.set ("tempo", 135.0f);
            e.params.set ("comp.on", 1.0f);
            e.params.set ("lim.look", 2.0f);
            e.params.set ("pad.hold", 1.0f);
            e.params.set ("drum.on", 1.0f);
        });
        bench ("  davon nur Key-Lock (8 Kanaele)", [&] { for (int c = 1; c <= 8; ++c) e.params.set ("ch" + juce::String (c) + ".keyLock", 1.0f); e.params.set ("tempo", 135.0f); });
        bench ("  davon nur Filter (8 Kanaele)", [&] { for (int c = 1; c <= 8; ++c) { e.params.set ("ch" + juce::String (c) + ".fltX", 0.5f); e.params.set ("ch" + juce::String (c) + ".fltY", 0.5f); } });
        bench ("  davon nur Kill-EQ (8 Kanaele)", [&] { for (int c = 1; c <= 8; ++c) e.params.set ("ch" + juce::String (c) + ".eqLo", 0.3f); });
        bench ("  davon nur Sends + FX", [&] { for (int c = 1; c <= 8; ++c) for (auto n : { ".sendA", ".sendB", ".sendC" }) e.params.set ("ch" + juce::String (c) + n, 0.5f); });
        bench ("  davon nur Comp + Limiter + Pad", [&] { e.params.set ("comp.on", 1.0f); e.params.set ("lim.look", 2.0f); e.params.set ("pad.hold", 1.0f); });
       #ifdef NDEBUG
        CHECK (worst < 35.0, "Worst Case bleibt deutlich unter einem Kern");
       #else
        juce::ignoreUnused (worst); // debug/ASan builds are not representative
       #endif
        e.params.set ("pad.hold", 0.0f);
        e.params.set ("tempo", 120.0f);
    }

    std::cout << "\n[6g] Drum-Würfel\n";
    resetEngine (e);
    {
        auto snapshot = [&]
        {
            std::vector<float> v;
            for (int a = 0; a < DrumSeq::numVoices; ++a)
                for (int b = 0; b < DrumSeq::numSteps; ++b)
                    v.push_back (e.getDrums().p.steps[a][b]->get());
            return v;
        };
        e.randomiseDrums();
        auto p1 = snapshot();
        e.randomiseDrums();
        auto p2 = snapshot();
        CHECK (p1 != p2, "jeder Klick ergibt ein neues Pattern");
        CHECK (e.getDrums().p.steps[0][0]->get() > 0.5f, "Kick immer auf der 1");
        int hats = 0;
        for (int b = 0; b < DrumSeq::numSteps; ++b) hats += e.getDrums().p.steps[3][b]->get() > 0.0f ? 1 : 0;
        CHECK (hats >= 2, "Hi-Hats gesetzt (" + std::to_string (hats) + ")");
    }

    std::cout << "\n[6c] RND: Grid-Teile springen zufällig\n";
    resetEngine (e);
    e.setLoop (0, makeStepLoop (4, 120.0));
    e.params.set ("ch1.stutLen", 2.0f);
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        auto beatPeak = referenceLevels (r);
        CHECK (beatPeak.size() == 4, "Referenz: 4 Teile");
        e.params.set ("ch1.rnd", 1.0f);
        const int s0 = r.out.getNumSamples();
        r.render (8.0);
        auto on2 = r.onsets (s0, r.out.getNumSamples());
        std::vector<int> seq;
        for (auto o : on2)
        {
            auto v = r.level (o);
            int best = 0;
            for (int k = 1; k < (int) beatPeak.size(); ++k)
                if (std::abs (v - beatPeak[(size_t) k]) < std::abs (v - beatPeak[(size_t) best])) best = k;
            seq.push_back (best);
        }
        int jumps = 0;
        std::set<int> used (seq.begin(), seq.end());
        for (size_t k = 1; k < seq.size(); ++k)
            if (seq[k] != (seq[k - 1] + 1) % 4) ++jumps;
        CHECK (seq.size() >= 14, "ein Teil pro Grid-Schritt (" + std::to_string (seq.size()) + ")");
        CHECK (jumps >= 5 && used.size() >= 3, "springt hin und her (" + std::to_string (jumps) + " Sprünge, " + std::to_string (used.size()) + " Teile)");
        e.params.set ("ch1.selA", 0.0f);
        e.params.set ("ch1.selB", 0.5f);
        const int s1 = r.out.getNumSamples();
        r.render (4.0);
        bool inside = true;
        for (auto o : r.onsets (s1, r.out.getNumSamples()))
        {
            auto v = r.level (o);
            inside = inside && (std::abs (v - beatPeak[0]) < 0.03f || std::abs (v - beatPeak[1]) < 0.03f);
        }
        CHECK (inside, "RND bleibt innerhalb der Auswahl");
        e.params.set ("ch1.rnd", 0.0f);
    }

    std::cout << "\n[7] Live-Aufnahme 1 Takt\n";
    resetEngine (e);
    e.params.set ("ch2.recLen", 1.0f); // 1 bar
    e.params.set ("in.mon", 0.0f);
    e.armOrStopRecording (1);
    CHECK (e.getChannel (1).recState.load() == LoopChannel::Armed, "Kanal 2 scharf");
    {
        Renderer r (e);
        r.inputFn = [] (juce::int64 s) { return 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * s / SR); };
        r.render (0.1);
        CHECK (e.getChannel (1).recState.load() == LoopChannel::Recording, "Aufnahme läuft ab Beat 0");
        r.render (2.1);
        auto* d = e.getLoop (1);
        CHECK (d != nullptr, "Aufnahme ist jetzt der aktive Loop");
        if (d != nullptr)
        {
            CHECK (std::abs (d->numBeats - 4.0) < 1e-9, "Länge = 4 Beats");
            CHECK (std::abs (d->numFrames - 96000) < 300, "~96000 Frames (2 s): " + std::to_string (d->numFrames));
            CHECK (d->buffer.getMagnitude (0, 0, d->numFrames) > 0.4f, "Signal aufgenommen");
        }
        r.inputFn = nullptr;
        const int before = r.out.getNumSamples();
        r.render (1.0);
        CHECK (r.out.getMagnitude (0, before, r.out.getNumSamples() - before) > 0.2f, "Aufnahme wird abgespielt");
    }

    std::cout << "\n[8] Freie Aufnahmelänge -> endet am Takt\n";
    resetEngine (e);
    e.params.set ("ch3.recLen", 0.0f);
    e.armOrStopRecording (2);
    {
        Renderer r (e);
        r.inputFn = [] (juce::int64) { return 0.1f; };
        r.render (2.6); // 1.3 bars
        e.armOrStopRecording (2); // stop -> should end at bar 2
        r.render (2.0);
        auto* d = e.getLoop (2);
        CHECK (d != nullptr && std::abs (d->numBeats - 8.0) < 1e-9, "auf 2 Takte (8 Beats) gerundet");
    }

    std::cout << "\n[9] Alle Effekte gleichzeitig, Stabilität\n";
    resetEngine (e);
    e.params.set ("limiter", 1.0f);
    juce::Random rnd (42);
    for (int c = 0; c < 8; ++c)
        e.setLoop (c, makeClickLoop (c % 2 == 0 ? 2.0 : 4.0, 120.0, 1.0f));
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        for (int step = 0; step < 40; ++step)
        {
            for (int c = 1; c <= 8; ++c)
            {
                auto id = "ch" + juce::String (c) + ".";
                e.params.set (id + "crush", rnd.nextFloat());
                e.params.set (id + "drive", rnd.nextFloat());
                e.params.set (id + "fltX", rnd.nextFloat());
                e.params.set (id + "fltY", rnd.nextFloat());
                e.params.set (id + "fltMode", (float) rnd.nextInt (4));
                e.params.set (id + "rev", rnd.nextBool() ? 1.0f : 0.0f);
                e.params.set (id + "stut", rnd.nextBool() ? 1.0f : 0.0f);
                e.params.set (id + "stutLen", (float) rnd.nextInt (7));
                e.params.set (id + "speed", (float) rnd.nextInt (5));
                e.params.set (id + "sendA", rnd.nextFloat());
                e.params.set (id + "sendB", rnd.nextFloat());
                e.params.set (id + "sendC", rnd.nextFloat());
                e.params.set (id + "sync", rnd.nextFloat() < 0.8f ? 1.0f : 0.0f);
                e.params.set (id + "patAmt", rnd.nextFloat());
                e.randomisePattern (c - 1);
                e.params.set (id + "patSpeed", (float) rnd.nextInt (3));
                e.params.set (id + "pat", rnd.nextBool() ? 1.0f : 0.0f);
            }
            e.params.set ("rdl.freeze", rnd.nextFloat() < 0.2f ? 1.0f : 0.0f);
            e.params.set ("pad.touch", rnd.nextBool() ? 1.0f : 0.0f);
            e.params.set ("pad.x", rnd.nextFloat());
            e.params.set ("pad.y", rnd.nextFloat());
            e.params.set ("pad.time", (float) rnd.nextInt (8));
            e.params.set ("friction", rnd.nextFloat() < 0.3f ? rnd.nextFloat() : 0.0f);
            e.params.set ("tempo", 60.0f + rnd.nextFloat() * 140.0f);
            r.render (0.25);
        }
        CHECK (r.finite(), "10 s Zufallsautomation: keine NaN/Inf");
        CHECK (r.out.getMagnitude (0, r.out.getNumSamples()) <= 1.0f, "Limiter hält Ausgang <= 0 dBFS");
        CHECK (r.out.getRMSLevel (0, 0, r.out.getNumSamples()) > 0.01f, "es kommt Signal raus");
    }

    std::cout << "\n[9b] Slice-Pattern (Stift-Editor)\n";
    resetEngine (e);
    {
        // identity pattern = unchanged playback; pattern "all slice 1" = only the first slice repeats
        e.setLoop (0, makeClickLoop (2.0, 120.0)); // clicks at beat 0 (loud) and beat 1 (quieter)
        e.params.set ("play", 1.0f);
        e.params.set ("ch1.pat", 1.0f);
        Renderer r (e);
        r.render (2.0);
        auto on = r.onsets (0, r.out.getNumSamples());
        bool aligned = true;
        for (auto o : on)
            aligned = aligned && std::abs (o / (SR * 0.5) - std::round (o / (SR * 0.5))) < 0.01;
        CHECK (aligned, "lineares Pattern: Klicks exakt auf den Beats");
        CHECK (on.size() >= 3, "lineares Pattern spielt normal (" + std::to_string (on.size()) + " Klicks)");
        for (int st = 1; st <= 32; ++st)
            e.params.set ("ch1.s" + juce::String (st), (st - 1) % 16 == 0 ? 0.0f : 31.0f); // step 1 & 17 -> slice 1, rest -> last (silent) slice
        const int before = r.out.getNumSamples();
        r.render (2.0);
        auto on2 = r.onsets (before, r.out.getNumSamples());
        bool onlyLoud = on2.size() >= 3;
        for (auto o : on2)
        {
            onlyLoud = onlyLoud && r.out.getMagnitude (0, o, 300) > 0.4f; // only the loud first click is played
        }
        bool alignedDrawn = ! on2.empty();
        for (auto o : on2)
        {
            const double beat = (o - before) / (SR * 0.5);
            alignedDrawn = alignedDrawn && std::abs (beat - std::round (beat)) < 0.01;
        }
        CHECK (alignedDrawn, "gezeichnetes Pattern: Schläge exakt auf dem Raster");
        CHECK (onlyLoud, "gezeichnetes Pattern greift (nur Slice 1 erklingt, " + std::to_string (on2.size()) + "x)");
        CHECK (e.getChannel (0).currentPatternStep.load() >= 0, "Editor sieht den laufenden Schritt");
    }

    std::cout << "\n[9c] Delay-Pad\n";
    resetEngine (e);
    {
        e.setLoop (0, makeClickLoop (2.0, 120.0));
        e.params.set ("play", 1.0f);
        e.params.set ("pad.time", 1.0f); // 0.5 beat = 250 ms
        e.params.set ("pad.y", 0.6f);
        Renderer r (e);
        r.render (0.6);
        e.params.set ("pad.touch", 1.0f);
        r.render (0.4);
        e.params.set ("pad.touch", 0.0f);
        e.params.set ("ch1.mute", 1.0f); // dry signal off -> only echoes may remain
        r.render (0.15);
        const int s0 = r.out.getNumSamples();
        r.render (1.0);
        CHECK (r.out.getMagnitude (0, s0, r.out.getNumSamples() - s0) > 0.05f, "nach dem Loslassen klingen Echos nach");
        CHECK (r.finite(), "Pad: keine NaN");
        const int before = e.padResetCounter.load();
        e.params.set ("pad.x", 0.2f);
        e.resetPad();
        r.render (0.05);
        const int s1 = r.out.getNumSamples();
        r.render (0.5);
        CHECK (r.out.getMagnitude (0, s1, r.out.getNumSamples() - s1) < 1.0e-4f, "CLR: Echos sofort weg");
        CHECK (e.params["pad.x"].get() == 0.7f && e.padResetCounter.load() == before + 1, "CLR: X/Y zurück, Spur wird gelöscht");
    }

    std::cout << "\n[9d] Rückkopplungen bleiben stabil (kein Aufschaukeln)\n";
    resetEngine (e);
    {
        e.setLoop (0, makeClickLoop (2.0, 120.0));
        e.params.set ("play", 1.0f);
        for (auto id : { "ch1.sendA", "ch1.sendB" })
            e.params.set (id, 1.0f);
        e.params.set ("bdl.fb", 0.95f);   // maximum feedback
        e.params.set ("rdl.fb", 0.95f);
        e.params.set ("pad.y", 1.0f);
        e.params.set ("pad.touch", 1.0f);
        Renderer r (e);
        r.render (1.0);
        e.params.set ("pad.touch", 0.0f);
        e.params.set ("ch1.mute", 1.0f);  // remove the source, only feedback remains
        r.render (2.0);
        const int s0 = r.out.getNumSamples();
        r.render (6.0);
        const float early = r.out.getRMSLevel (0, s0, (int) SR);
        const float late = r.out.getRMSLevel (0, r.out.getNumSamples() - (int) SR, (int) SR);
        CHECK (late <= early * 1.05f + 1.0e-4f, "Echos klingen aus statt sich aufzuschaukeln (RMS " + juce::String (early, 4).toStdString() + " -> " + juce::String (late, 4).toStdString() + ")");
        CHECK (r.out.getMagnitude (0, s0, r.out.getNumSamples() - s0) < 0.99f, "kein Clipping durch Rückkopplung");
    }

    std::cout << "\n[10] MIDI Learn\n";
    {
        auto& p = e.params["ch5.vol"];
        e.midiMap.startLearn (&p);
        e.midiMap.handle (juce::MidiMessage::controllerEvent (1, 21, 10));
        CHECK (e.midiMap.describeMappingFor (&p).contains ("CC 21"), "CC 21 gelernt");
        e.midiMap.handle (juce::MidiMessage::controllerEvent (1, 21, 127));
        CHECK (std::abs (p.get() - 1.0f) < 1e-6, "CC 127 -> Vol 1.0");
        auto& m = e.params["ch5.mute"];
        e.midiMap.startLearn (&m);
        e.midiMap.handle (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100));
        const bool before = m.on();
        e.midiMap.handle (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100));
        CHECK (m.on() != before, "Note toggelt Mute");
        auto& st = e.params["ch5.stut"];
        e.midiMap.startLearn (&st);
        e.midiMap.handle (juce::MidiMessage::noteOn (10, 37, (juce::uint8) 100));
        e.midiMap.handle (juce::MidiMessage::noteOn (10, 37, (juce::uint8) 100));
        CHECK (st.on(), "Stutter an solange Taste gehalten");
        e.midiMap.handle (juce::MidiMessage::noteOff (10, 37));
        CHECK (! st.on(), "Stutter aus beim Loslassen");
        auto v = e.midiMap.toVar();
        MidiMap copy (e.params);
        copy.fromVar (v);
        CHECK (copy.getNumMappings() == 3, "Mappings als JSON speicher- und ladbar");
    }

    std::cout << "\n[10b] UC-33: rastende Tasten, Doppelbelegung\n";
    {
        MidiMap mm (e.params);
        auto& mute = e.params["ch6.mute"];
        e.params.set (mute, 0.0f);
        mm.startLearn (&mute);
        mm.handle (juce::MidiMessage::controllerEvent (1, 80, 127)); // latching button, first press
        CHECK (mm.lastLearnedSentHigh() && ! mm.lastLearnedSentLow(), "rastende Taste: nur High gesehen");
        mm.setAbsolute (&mute, true);
        mm.handle (juce::MidiMessage::controllerEvent (1, 80, 127));
        CHECK (mute.on(), "rastend: 127 = Mute an");
        mm.handle (juce::MidiMessage::controllerEvent (1, 80, 0));
        CHECK (! mute.on(), "rastend: 0 = Mute aus");

        auto& play = e.params["ch7.mute"];
        e.params.set (play, 0.0f);
        mm.startLearn (&play);
        mm.handle (juce::MidiMessage::controllerEvent (1, 81, 127));
        mm.handle (juce::MidiMessage::controllerEvent (1, 81, 0));
        CHECK (mm.lastLearnedSentHigh() && mm.lastLearnedSentLow(), "Taster: Drücken + Loslassen erkannt");
        mm.handle (juce::MidiMessage::controllerEvent (1, 81, 127));
        mm.handle (juce::MidiMessage::controllerEvent (1, 81, 0));
        CHECK (play.on(), "Taster schaltet pro Druck um");

        auto& a = e.params["ch1.crush"];
        auto& b = e.params["ch2.crush"];
        mm.startLearn (&a);
        mm.handle (juce::MidiMessage::controllerEvent (1, 30, 10));
        mm.startLearn (&b);
        mm.handle (juce::MidiMessage::controllerEvent (1, 30, 20));
        CHECK (mm.lastReplaced.load() == &a, "gleicher Regler zweimal gelernt -> Warnung möglich");
        MidiMap copy (e.params);
        copy.fromVar (mm.toVar());
        copy.handle (juce::MidiMessage::controllerEvent (1, 80, 127));
        CHECK (e.params["ch6.mute"].on(), "Rastmodus bleibt nach Speichern/Laden erhalten");
    }

    std::cout << "\n[11] MIDI Clock Out: 24 ppqn\n";
    {
        Clock c;
        c.prepare (SR);
        c.requestTempo (120.0);
        c.requestPlaying (true);
        juce::MidiBuffer mb;
        int clocks = 0, starts = 0;
        for (int b = 0; b < (int) (SR * 2.0 / BS); ++b) // 2 s = 4 beats
        {
            mb.clear();
            auto blk = c.advance (BS, 0.0);
            c.renderMidiClock (blk, BS, mb);
            for (auto meta : mb)
            {
                auto msg = meta.getMessage();
                clocks += msg.isMidiClock() ? 1 : 0;
                starts += msg.isMidiStart() ? 1 : 0;
            }
        }
        CHECK (starts == 1, "ein Start-Befehl");
        CHECK (std::abs (clocks - 96) <= 1, "96 Clocks in 4 Beats: " + std::to_string (clocks));
    }

    std::cout << "\n[12] Szenen: speichern, laden, Swap am Takt\n";
    resetEngine (e);
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("looperat-test");
        tmp.deleteRecursively();
        tmp.createDirectory();
        auto loopA = makeClickLoop (4.0, 120.0);
        loopA->saveToWav (tmp.getChildFile ("A-120.wav"));
        e.newSetlist (tmp.getChildFile ("set.json"));

        e.loadFile (0, tmp.getChildFile ("A-120.wav"));
        for (int i = 0; i < 100 && e.getLoop (0) == nullptr; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        CHECK (e.getLoop (0) != nullptr && e.getLoop (0)->numBeats == 4.0, "WAV geladen, 4 Beats aus Name+Länge");
        e.params.set ("ch1.fltX", 0.3f);
        e.storeNewScene ("Eins");
        e.clearChannel (0);
        e.params.set ("ch1.fltX", 1.0f);
        e.storeNewScene ("Leer");
        CHECK (e.scenes.scenes.size() == 2, "2 Szenen in der Setlist");

        SceneStore reloaded;
        CHECK (reloaded.load (tmp.getChildFile ("set.json")) && reloaded.scenes.size() == 2, "Setlist-JSON wieder lesbar");

        e.params.set ("play", 1.0f);
        Renderer r (e);
        r.render (0.6); // beat ~1.2
        e.launchScene (0);
        for (int i = 0; i < 100 && ! e.sceneSwapPending.load(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        for (int i = 0; i < 50; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
        r.render (0.5); // beat ~2.2, before bar
        CHECK (e.getLoop (0) == nullptr, "noch nicht gewechselt (wartet auf Takt)");
        r.render (1.5); // past beat 4
        CHECK (e.getLoop (0) != nullptr, "am Taktanfang gewechselt");
        CHECK (std::abs (e.params["ch1.fltX"].get() - 0.3f) < 1e-6, "Szenen-Parameter übernommen");
        CHECK (e.scenes.current == 0, "aktuelle Szene = 0");
        tmp.deleteRecursively();
    }

    std::cout << "\n[12b] Drum-Sequencer\n";
    resetEngine (e);
    {
        for (int v = 1; v <= 4; ++v)
            for (int st = 1; st <= 16; ++st)
                e.params.set ("drum.v" + juce::String (v) + ".s" + juce::String (st), 0.0f);
        e.params.set ("drum.v1.s1", 1.0f); // kick on every bar start
        e.params.set ("drum.v1.s9", 1.0f); // and on beat 3
        e.params.set ("drum.on", 1.0f);
        e.params.set ("play", 1.0f);
        Renderer r (e);
        r.render (4.0); // 2 bars @120
        auto on = r.onsets (0, r.out.getNumSamples(), 0.1f);
        bool aligned = on.size() >= 3;
        for (auto s0 : on)
        {
            const double beat = s0 / (SR * 0.5);
            aligned = aligned && std::abs (beat / 2.0 - std::round (beat / 2.0)) < 0.02;
        }
        CHECK (aligned, "Kick auf Beat 1 und 3 (" + std::to_string (on.size()) + " Schläge)");
        CHECK (r.finite(), "Drums: keine NaN");
        e.params.set ("drum.on", 0.0f);
    }

    std::cout << "\n[12c] Resampling mit Latenzausgleich\n";
    resetEngine (e);
    {
        e.setLoop (0, makeClickLoop (4.0, 120.0));
        e.params.set ("ch2.recLen", 1.0f);
        e.params.set ("sel", 1.0f); // channel 2
        e.params.set ("rec.master", 1.0f);
        Renderer r (e);
        r.render (4.4);
        auto* d = e.getLoop (1);
        CHECK (d != nullptr && d->name.startsWith ("Resample"), "Summe in Kanal 2 resampelt");
        if (d != nullptr)
        {
            // the click of channel 1 at beat 0 must sit at frame 0 of the take (latency compensated)
            int firstLoud = -1;
            for (int i = 0; i < d->numFrames; ++i)
                if (std::abs (d->buffer.getSample (0, i)) > 0.1f) { firstLoud = i; break; }
            CHECK (firstLoud >= 0 && firstLoud < 120, "erster Klick am Loop-Anfang (Frame " + std::to_string (firstLoud) + ")");
        }
    }

    std::cout << "\n[13] Demo-Render für Hörtest\n";
    resetEngine (e);
    {
        e.params.set ("limiter", 1.0f);
        e.setLoop (0, makeClickLoop (4.0, 120.0));
        e.params.set ("ch1.sendA", 0.6f);
        e.params.set ("play", 1.0f);
        Renderer r (e);
        r.render (4.0);
        e.params.set ("ch1.stut", 1.0f);
        r.render (1.0);
        e.params.set ("ch1.stut", 0.0f);
        e.params.set ("friction", 0.7f);
        r.render (2.0);
        e.params.set ("friction", 0.0f);
        r.render (2.0);
        auto f = juce::File::getCurrentWorkingDirectory().getChildFile ("demo_render.wav");
        LoopData out;
        out.buffer = r.out;
        out.numFrames = r.out.getNumSamples();
        out.sampleRate = SR;
        CHECK (out.saveToWav (f), "demo_render.wav geschrieben");
    }

    std::cout << "\n" << (checks - failures) << "/" << checks << " Checks bestanden\n";
    return failures == 0 ? 0 : 1;
}
