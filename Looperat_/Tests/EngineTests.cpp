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

    std::cout << "\n[6] Stutter 1/4 Beat\n";
    resetEngine (e);
    e.setLoop (0, makeClickLoop (2.0, 120.0));
    e.params.set ("play", 1.0f);
    {
        Renderer r (e);
        r.render (0.01);
        e.params.set ("ch1.stutLen", 3.0f); // GRID SIZ 8 -> 2-beat loop / 8 = 1/4 beat
        e.params.set ("ch1.stut", 1.0f);
        r.render (2.0);
        auto on = r.onsets (0, r.out.getNumSamples());
        // a click every 1/4 beat = 125 ms -> ~16 in 2 s, but onset detector needs 2000 quiet samples (41 ms) -> ok
        CHECK (on.size() >= 14, "Stutter wiederholt den Anfang: " + std::to_string (on.size()) + " Klicks in 2 s");
        e.params.set ("ch1.stut", 0.0f);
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
