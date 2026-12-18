#include "Engine.h"
#include <map>
#include <algorithm>
#include <cmath>

namespace lr
{
namespace
{
    // Marker meaning "empty this slot" for scene swaps
    LoopData& clearMarker()
    {
        static LoopData marker;
        return marker;
    }

    const double quantBeatsTable[4] = { 1.0, 4.0, 8.0, 16.0 };
    const double bandDelayBeats[8] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0 };

    juce::String chId (int ch, const char* name) { return "ch" + juce::String (ch + 1) + "." + name; }
}

//==============================================================================
Engine::Engine()
{
    formats.registerBasicFormats();
    for (auto& c : channels)
        c = std::make_unique<LoopChannel>();
    for (auto& l : loadingCount)
        l.store (0);

    defineParams();
    g_bdl_fb = &params["bdl.fb"];
    g_bdl_freq = &params["bdl.freq"];
    g_bdl_ret = &params["bdl.ret"];
    g_bdl_time = &params["bdl.time"];
    g_clockOut = &params["clockOut"];
    g_declick = &params["declick"];
    g_pad_time = &params["pad.time"]; g_pad_x = &params["pad.x"]; g_pad_y = &params["pad.y"];
    g_pad_pan = &params["pad.pan"]; g_pad_vol = &params["pad.vol"];
    g_pad_touch = &params["pad.touch"]; g_pad_hold = &params["pad.hold"];
    g_friction = &params["friction"];
    g_in_mon = &params["in.mon"];
    g_in_sendA = &params["in.sendA"];
    g_in_sendB = &params["in.sendB"];
    g_in_sendC = &params["in.sendC"];
    g_limiter = &params["limiter"];
    g_lim_gain = &params["lim.gain"]; g_lim_ceil = &params["lim.ceil"]; g_lim_rel = &params["lim.rel"];
    g_lim_look = &params["lim.look"]; g_lim_link = &params["lim.link"];
    g_comp_on = &params["comp.on"]; g_comp_thr = &params["comp.thr"]; g_comp_ratio = &params["comp.ratio"];
    g_comp_att = &params["comp.att"]; g_comp_rel = &params["comp.rel"]; g_comp_knee = &params["comp.knee"];
    g_comp_makeup = &params["comp.makeup"]; g_comp_mix = &params["comp.mix"]; g_comp_hpf = &params["comp.hpf"];
    g_master = &params["master"];
    g_play = &params["play"];
    g_quant = &params["quant"];
    g_rdl_fb = &params["rdl.fb"];
    g_rdl_freeze = &params["rdl.freeze"];
    g_rdl_noTrip = &params["rdl.noTrip"];
    g_rdl_rand = &params["rdl.rand"];
    g_rdl_ret = &params["rdl.ret"];
    g_rev_damp = &params["rev.damp"];
    g_rev_ret = &params["rev.ret"];
    g_rev_size = &params["rev.size"];
    g_tempo = &params["tempo"];
    params.onAction = [this] (const juce::String& id) { handleAction (id); };
    SceneStore::createFolders();
    prepare (48000.0, 512);
    for (int v = 0; v < DrumSeq::numVoices; ++v)
        drums.samples[(size_t) v].store (adopt (DrumSeq::makeBuiltinSample (v, 48000.0)));
}

Engine::~Engine()
{
    stopTimer();
    *alive = false;
    deviceManager.removeAudioCallback (this);
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    loaderPool.removeAllJobs (true, 4000);
    stopOutputRecording();
    {
        const juce::SpinLock::ScopedLockType sl (clockOutLock);
        clockOut.reset();
    }
}

//==============================================================================
void Engine::defineParams()
{
    for (int c = 0; c < numChannels; ++c)
    {
        auto n = juce::String (c + 1);
        auto& cp = channels[(size_t) c]->p;
        cp.vol    = &params.addContinuous (chId (c, "vol"), "Vol " + n, 0.0f, 1.0f, 0.8f);
        cp.pan    = &params.addContinuous (chId (c, "pan"), "Pan " + n, -1.0f, 1.0f, 0.0f);
        cp.mute   = &params.addToggle (chId (c, "mute"), "Mute " + n);
        cp.solo   = &params.addToggle (chId (c, "solo"), "Solo " + n);
        cp.speed  = &params.addChoice (chId (c, "speed"), "Tempo-Teiler " + n, { "1/4", "1/2", "1x", "2x", "4x" }, 2);
        cp.offset = &params.addChoice (chId (c, "offset"), "Offset " + n,
                                       { "Start +0/16", "+1/16", "+2/16", "+3/16", "+4/16", "+5/16", "+6/16", "+7/16",
                                         "+8/16", "+9/16", "+10/16", "+11/16", "+12/16", "+13/16", "+14/16", "+15/16" }, 0);
        cp.rev     = &params.addToggle (chId (c, "rev"), "Reverse " + n);
        cp.stut    = &params.addMomentary (chId (c, "stut"), "Stutter " + n);
        cp.stutLen = &params.addChoice (chId (c, "stutLen"), "GRID SIZ " + n, { "1", "2", "4", "8", "16", "32", "64" }, 2);
        cp.pat     = &params.addToggle (chId (c, "pat"), "Pattern " + n);
        cp.patAmt  = &params.addContinuous (chId (c, "patAmt"), "Pattern-Menge " + n, 0.0f, 1.0f, 0.5f);
        cp.patSpeed = &params.addChoice (chId (c, "patSpeed"), "Pattern SPEED " + n, { "1/2", "1", "2" }, 1);
        cp.selA    = &params.addContinuous (chId (c, "selA"), "Auswahl Start " + n, 0.0f, 1.0f, 0.0f);
        cp.selB    = &params.addContinuous (chId (c, "selB"), "Auswahl Ende " + n, 0.0f, 1.0f, 1.0f);
        cp.rnd     = &params.addToggle (chId (c, "rnd"), U8 ("RND Springen ") + n);
        {
            // PHASE / (Dschihad "chN_PhaseDiv"): shrinks the playing region – restarts at its start,
            // continuously from the full region (0) down to 1 ms (15): stutter -> buzz -> tone.
            cp.phDiv = &params.addContinuous (chId (c, "phDiv"), "PHASE / " + n, 0.0f, 15.0f, 0.0f);
            cp.phDiv->toText = [] (float v) { return v < LoopChannel::phaseDivOff ? juce::String ("0") : juce::String (v, 1); };
            cp.phDiv->oscAliases.add ("/ch" + n + "_PhaseDiv.x");
        }
        {
            juce::StringArray sliceNames;
            for (int k = 1; k <= LoopChannel::patternSteps; ++k)
                sliceNames.add (juce::String (k));
            for (int st = 0; st < LoopChannel::patternSteps; ++st)
                cp.steps[st] = &params.addChoice (chId (c, "s") + juce::String (st + 1),
                                                  "Kanal " + n + " Pattern-Schritt " + juce::String (st + 1), sliceNames, st);
        }
        cp.eqLo    = &params.addContinuous (chId (c, "eqLo"), "EQ Bass " + n, 0.0f, 1.0f, 0.5f);
        cp.eqMid   = &params.addContinuous (chId (c, "eqMid"), "EQ Mitte " + n, 0.0f, 1.0f, 0.5f);
        cp.eqHi    = &params.addContinuous (chId (c, "eqHi"), U8 ("EQ Höhen ") + n, 0.0f, 1.0f, 0.5f);
        cp.killLo  = &params.addToggle (chId (c, "killLo"), "Kill Bass " + n);
        cp.killMid = &params.addToggle (chId (c, "killMid"), "Kill Mitte " + n);
        cp.killHi  = &params.addToggle (chId (c, "killHi"), U8 ("Kill Höhen ") + n);
        for (auto* q : { cp.eqLo, cp.eqMid, cp.eqHi })
            q->toText = [] (float v)
            {
                const float g = KillEq::knobToGain (v, false);
                return g <= 1.0e-4f ? juce::String ("KILL") : (g == 1.0f ? juce::String ("0 dB") : juce::String (juce::Decibels::gainToDecibels (g), 1) + " dB");
            };
        cp.keyLock = &params.addToggle (chId (c, "keyLock"), U8 ("Key-Lock (Tempo ohne Tonhöhe) ") + n);
        cp.crush   = &params.addContinuous (chId (c, "crush"), "Crush " + n, 0.0f, 1.0f, 0.0f);
        cp.drive   = &params.addContinuous (chId (c, "drive"), "Drive " + n, 0.0f, 1.0f, 0.0f);
        cp.fltX    = &params.addContinuous (chId (c, "fltX"), "Filter X " + n, 0.0f, 1.0f, 1.0f);
        cp.fltX->oscAliases.add ("/ch" + n + "_Filter.x");
        cp.fltY    = &params.addContinuous (chId (c, "fltY"), "Filter Y " + n, 0.0f, 1.0f, 0.0f);
        cp.fltY->oscAliases.add ("/ch" + n + "_Filter.y");
        cp.fltMode = &params.addChoice (chId (c, "fltMode"), "Filtertyp " + n, { "lowpass", "highpass", "bandpass", "dj" }, 0);
        cp.sendA   = &params.addContinuous (chId (c, "sendA"), "Send RND " + n, 0.0f, 1.0f, 0.0f);
        cp.sendB   = &params.addContinuous (chId (c, "sendB"), "Send BAND " + n, 0.0f, 1.0f, 0.0f);
        cp.sendC   = &params.addContinuous (chId (c, "sendC"), "Send HALL " + n, 0.0f, 1.0f, 0.0f);
        cp.sync    = &params.addToggle (chId (c, "sync"), "Sync " + n, true);
        cp.dub     = &params.addToggle (chId (c, "dub"), "Overdub " + n);
        cp.dub->storedInScene = false;
        cp.recLen  = &params.addChoice (chId (c, "recLen"), U8 ("Rec-Länge ") + n,
                                        { "Frei", "1 Takt", "2 Takte", "4 Takte", "8 Takte", "16 Takte" }, 2);
        params.addAction (chId (c, "rec"), "Rec " + n);
        params.addAction (chId (c, "clear"), "Leeren " + n);
        params.addAction (chId (c, "dice"), U8 ("Pattern würfeln ") + n);
        params.addAction (chId (c, "selAll"), U8 ("Ganzen Loop wählen ") + n);
        for (int q = 1; q <= 4; ++q)
            params.addAction (chId (c, ("selQ" + juce::String (q)).toRawUTF8()), U8 ("Viertel ") + juce::String (q) + U8 (" wählen ") + n);
        params.addAction (chId (c, "half"), U8 ("Länge ÷2 ") + n);
        params.addAction (chId (c, "dbl"), U8 ("Länge ×2 ") + n);
    }

    // ---- drum step sequencer --------------------------------------------------
    {
        auto& dp = drums.p;
        dp.on = &params.addToggle ("drum.on", "Drums an");
        dp.vol = &params.addContinuous ("drum.vol", "Drums Vol", 0.0f, 1.0f, 0.8f);
        dp.mute = &params.addToggle ("drum.mute", "Drums Mute");
        dp.crush = &params.addContinuous ("drum.crush", "Drums Crush", 0.0f, 1.0f, 0.0f);
        dp.drive = &params.addContinuous ("drum.drive", "Drums Drive", 0.0f, 1.0f, 0.0f);
        dp.fltX = &params.addContinuous ("drum.fltX", "Drums Filter X", 0.0f, 1.0f, 1.0f);
        dp.fltY = &params.addContinuous ("drum.fltY", "Drums Filter Y", 0.0f, 1.0f, 0.0f);
        dp.fltMode = &params.addChoice ("drum.fltMode", "Drums Filtertyp", { "lowpass", "highpass", "bandpass", "dj" }, 0);
        dp.sendA = &params.addContinuous ("drum.sendA", "Drums Send RND", 0.0f, 1.0f, 0.0f);
        dp.sendB = &params.addContinuous ("drum.sendB", "Drums Send BAND", 0.0f, 1.0f, 0.0f);
        dp.sendC = &params.addContinuous ("drum.sendC", "Drums Send HALL", 0.0f, 1.0f, 0.0f);
        dp.swing = &params.addContinuous ("drum.swing", "Drums Swing", 0.0f, 1.0f, 0.0f);
        dp.midiOn   = &params.addToggle ("drum.midiOn", U8 ("Drums: MIDI-Noten senden"));
        dp.midiOnly = &params.addToggle ("drum.midiOnly", U8 ("Drums: nur MIDI (interne Sounds stumm)"));
        {
            juce::StringArray chans;
            for (int k = 1; k <= 16; ++k) chans.add (juce::String (k));
            dp.midiCh = &params.addChoice ("drum.midiCh", U8 ("Drums: MIDI-Kanal"), chans, 9); // TR-8 / GM drums: channel 10
        }
        // default groove: kick on the beat, clap on 2 & 4, offbeat hats
        const float bd[16] = { .9f,0,0,0, .9f,0,0,.35f, .9f,0,0,0, .9f,0,.5f,0 };
        const float cl[16] = { 0,0,0,0, .8f,0,0,0, 0,0,0,0, .8f,0,0,0 };
        const float rm[16] = { 0,0,0,.4f, 0,0,.3f,0, 0,0,0,.4f, 0,.3f,0,0 };
        const float hh[16] = { 0,0,.6f,0, 0,0,.6f,0, 0,0,.6f,0, 0,0,.6f,.3f };
        const float* defaults[4] = { bd, cl, rm, hh };
        for (int v = 0; v < DrumSeq::numVoices; ++v)
        {
            dp.level[v] = &params.addContinuous ("drum.v" + juce::String (v + 1) + ".level", "Drum " + juce::String (v + 1) + " Level", 0.0f, 1.0f, 0.8f);
            dp.note[v] = &params.addContinuous ("drum.v" + juce::String (v + 1) + ".note", "Drum " + juce::String (v + 1) + " MIDI-Note",
                                                0.0f, 127.0f, (float) DrumSeq::defaultNotes[v]);
            dp.note[v]->toText = [] (float x) { return juce::MidiMessage::getMidiNoteName (juce::roundToInt (x), true, true, 3)
                                                       + " (" + juce::String (juce::roundToInt (x)) + ")"; };
            for (int st = 0; st < DrumSeq::numSteps; ++st)
                dp.steps[v][st] = &params.addContinuous ("drum.v" + juce::String (v + 1) + ".s" + juce::String (st + 1),
                                                         "Drum " + juce::String (v + 1) + " Step " + juce::String (st + 1),
                                                         0.0f, 1.0f, defaults[v][st]);
        }
    }

    params.addChoice ("sel", U8 ("Gewählter Kanal"), { "1", "2", "3", "4", "5", "6", "7", "8" }, 0).storedInScene = false;
    params.addAction ("rec.in", U8 ("Input-Aufnahme in gewählten Kanal"));
    params.addAction ("rec.master", U8 ("Resample (Summe) in gewählten Kanal"));
    params.addToggle ("declick", "Loop-Declick", true).storedInScene = false;

    params.addContinuous ("tempo", "Tempo", 60.0f, 200.0f, 120.0f).storedInScene = false;
    params.addToggle ("play", "Play").storedInScene = false;
    params.addChoice ("clock", "Clock-Quelle", { "Intern", "Link", "MIDI Clock" }, 0).storedInScene = false;
    params.addToggle ("clockOut", "MIDI Clock senden").storedInScene = false;
    params.addChoice ("quant", "Quantisierung", { "1 Beat", "1 Takt", "2 Takte", "4 Takte" }, 1).storedInScene = false;
    auto& fr = params.addContinuous ("friction", "Friction", 0.0f, 1.0f, 0.0f);
    fr.storedInScene = false;
    fr.oscAliases.add ("/Friction.x");
    params.addAction ("panic", "PANIK").oscAliases.add ("/PANIK.x");
    params.addContinuous ("master", "Master", 0.0f, 1.0f, 0.8f).storedInScene = false;
    params.addToggle ("limiter", "Limiter", true).storedInScene = false;
    params.addContinuous ("lim.gain", "LIMIT Gain", 0.0f, 18.0f, 0.0f).storedInScene = false;
    params.addContinuous ("lim.ceil", "LIMIT Ceiling", -6.0f, 0.0f, -0.5f).storedInScene = false;
    params.addChoice ("lim.rel", "LIMIT Release", { "10 ms", "30 ms", "100 ms", "300 ms", "1 s", "AUTO" }, 5).storedInScene = false;
    params.addChoice ("lim.look", "LIMIT Lookahead", { "0.5 ms", "1.5 ms", "5 ms" }, 1).storedInScene = false;
    params.addContinuous ("lim.link", "LIMIT Stereo-Link", 0.0f, 1.0f, 1.0f).storedInScene = false;
    // master bus compressor (live)
    params.addToggle ("comp.on", "COMP an").storedInScene = false;
    params.addContinuous ("comp.thr", "COMP Threshold", -40.0f, 0.0f, -10.0f).storedInScene = false;
    params.addChoice ("comp.ratio", "COMP Ratio", { "1.5:1", "2:1", "4:1", "10:1" }, 1).storedInScene = false;
    params.addChoice ("comp.att", "COMP Attack", { "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms" }, 4).storedInScene = false;
    params.addChoice ("comp.rel", "COMP Release", { "0.1 s", "0.3 s", "0.6 s", "1.2 s", "AUTO" }, 4).storedInScene = false;
    params.addContinuous ("comp.knee", "COMP Knee", 0.0f, 12.0f, 6.0f).storedInScene = false;
    params.addContinuous ("comp.makeup", "COMP Makeup", 0.0f, 20.0f, 0.0f).storedInScene = false;
    params.addContinuous ("comp.mix", "COMP Mix", 0.0f, 1.0f, 1.0f).storedInScene = false;
    params.addChoice ("comp.hpf", "COMP Sidechain-HPF", { "Aus", "60 Hz", "90 Hz", "150 Hz" }, 2).storedInScene = false;
    params.addToggle ("recOut", "Mitschnitt").storedInScene = false;
    params.addToggle ("recStems", U8 ("Mitschnitt: jede Spur einzeln (Stems)")).storedInScene = false;
    params.addAction ("muteAll", "Alle stumm");
    params.addAction ("tap", "Tap Tempo");
    params.addAction ("scene.next", U8 ("Nächste Szene"));
    params.addAction ("scene.prev", "Vorige Szene");
    params.addAction ("scene.relaunch", "Szene neu laden");
    params.addAction ("scene.load", U8 ("LOAD ALL: gewähltes Preset komplett laden"));
    params.addAction ("drum.loadPreset", U8 ("Drums aus gewähltem Preset laden"));
    for (int c = 1; c <= numChannels; ++c)
        params.addAction ("ch" + juce::String (c) + ".loadPreset", "Spur " + juce::String (c) + U8 (" aus gewähltem Preset laden"));

    for (auto id : { "in.mon", "in.sendA", "in.sendB", "in.sendC" })
        params.addContinuous (id, juce::String (id) == "in.mon" ? "Input Monitor"
                                                              : "Input " + juce::String (id).fromLastOccurrenceOf ("send", false, false),
                              0.0f, 1.0f, 0.0f).storedInScene = false;

    params.addChoice ("pad.time", "PAD Zeit", { "0.25", "0.5", "0.75", "1.25", "1.5", "1.75", "2", "3" }, 1);
    params.addContinuous ("pad.x", "PAD X (Cut)", 0.0f, 1.0f, 0.7f);
    params.addContinuous ("pad.y", "PAD Y (Feed)", 0.0f, 1.0f, 0.5f);
    params.addContinuous ("pad.pan", "PAD Pan-Breite", 0.0f, 1.0f, 0.6f);
    params.addContinuous ("pad.vol", "PAD Vol", 0.0f, 1.0f, 0.8f);
    params.addMomentary ("pad.touch", "PAD berühren");
    params.addToggle ("pad.hold", "PAD Hold").storedInScene = false;
    params.addAction ("pad.reset", U8 ("PAD zurücksetzen"));
    params.addAction ("drum.dice", U8 ("Drum-Pattern würfeln"));
    params.addToggle ("lock", U8 ("LOCK (Schutz gegen Fehlklicks)")).storedInScene = false;
    params.addToggle ("apc.on", "APC40 aktiv").storedInScene = false;
    params.addChoice ("apc.model", "APC40 Modell", { "APC40", "APC40 mkII" }, 1).storedInScene = false;
    params.addToggle ("apc.flip", "APC40 Raster umdrehen").storedInScene = false;
    params.addChoice ("ctl.profile", "Aktiver Controller", { "UC-33", "APC40" }, 0).storedInScene = false;

    params.addContinuous ("rdl.fb", "RND Feedback", 0.0f, 0.95f, 0.55f);
    params.addContinuous ("rdl.rand", "RND Zufall", 0.0f, 1.0f, 0.6f);
    params.addToggle ("rdl.freeze", "RND Freeze");
    params.addToggle ("rdl.noTrip", "Keine Triolen", true);
    params.addContinuous ("rdl.ret", "RND Return", 0.0f, 1.0f, 0.8f);
    params.addChoice ("bdl.time", "BAND Zeit", { "1/16", "1/8", "3/16", "1/4", "3/8", "1/2", "3/4", "1" }, 2);
    params.addContinuous ("bdl.fb", "BAND Feedback", 0.0f, 0.95f, 0.6f);
    params.addContinuous ("bdl.freq", "BAND Frequenz", 0.0f, 1.0f, 0.5f);
    params.addContinuous ("bdl.ret", "BAND Return", 0.0f, 1.0f, 0.8f);
    params.addContinuous ("rev.size", U8 ("HALL Größe"), 0.0f, 1.0f, 0.75f);
    params.addContinuous ("rev.damp", U8 ("HALL Dämpfung"), 0.0f, 1.0f, 0.4f);
    params.addContinuous ("rev.ret", "HALL Return", 0.0f, 1.0f, 0.6f);
}

//==============================================================================
void Engine::prepare (double sr, int block)
{
    sampleRate = sr;
    maxBlock = juce::jmax (32, block);
    stemBuf.setSize (numStems * 2, maxBlock, false, true, false);
    drumMidiBuffer.ensureSize (4096);
    clockOutBuffer.ensureSize (8192);
    stemBuf.clear();
    for (auto* b : { &mixBus, &sendA, &sendB, &sendC, &scratch, &inputBuf })
        b->setSize (2, maxBlock, false, true, false);
    clockOutBuffer.ensureSize (2048);

    clock.prepare (sr);
    for (auto& c : channels)
        c->prepare (sr);
    drums.prepare (sr);
    prevMaster.setSize (2, maxBlock, false, true, false);
    prevMaster.clear();
    prevMasterSamples = 0;
    padDelay.prepare (sr);
    randomDelay.prepare (sr);
    bandDelay.prepare (sr);
    reverb.prepare (sr);
    limiter.prepare (sr);
    compressor.prepare (sr);
    pendingSceneParams.reserve (2048);
}

void Engine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    prepare (device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
    outputLatency = device->getOutputLatencyInSamples() / juce::jmax (1.0, device->getCurrentSampleRate());
    inputLatencySamples = device->getInputLatencyInSamples();
    outputLatencySamples = device->getOutputLatencyInSamples();
    audioRunning.store (true);
}

void Engine::audioDeviceStopped()
{
    audioRunning.store (false);
}

void Engine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                               int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    const auto t0 = juce::Time::getHighResolutionTicks();
    processBlock (in, numIn, out, numOut, numSamples);
    const double used = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
    if (sampleRate > 0.0 && used > 0.85 * numSamples / sampleRate)
        overloadCount.fetch_add (1, std::memory_order_relaxed); // the block nearly missed its deadline
}

void Engine::processBlock (const float* const* in, int numIn, float* const* out, int numOut, int numSamples)
{
    const juce::ScopedNoDenormals noDenormals;
    int done = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin (maxBlock, numSamples - done);
        const float* inPtrs[2] = { numIn > 0 && in[0] != nullptr ? in[0] + done : nullptr,
                                   numIn > 1 && in[1] != nullptr ? in[1] + done : nullptr };
        float* outPtrs[16] = {};
        for (int c = 0; c < juce::jmin (numOut, 16); ++c)
            outPtrs[c] = out[c] != nullptr ? out[c] + done : nullptr;
        processChunk (inPtrs, numIn, outPtrs, juce::jmin (numOut, 16), n);
        done += n;
    }
    for (int c = 16; c < numOut; ++c)
        if (out[c] != nullptr)
            juce::FloatVectorOperations::clear (out[c], numSamples);
}

void Engine::processChunk (const float* const* in, int numIn, float* const* out, int numOut, int n)
{
    // ---- input -------------------------------------------------------------------
    auto* inL = inputBuf.getWritePointer (0);
    auto* inR = inputBuf.getWritePointer (1);
    const float* srcL = numIn > 0 ? in[0] : nullptr;
    const float* srcR = numIn > 1 && in[1] != nullptr ? in[1] : srcL;
    if (srcL != nullptr) juce::FloatVectorOperations::copy (inL, srcL, n); else juce::FloatVectorOperations::clear (inL, n);
    if (srcR != nullptr) juce::FloatVectorOperations::copy (inR, srcR, n); else juce::FloatVectorOperations::clear (inR, n);
    inputMeter.store (juce::jmax (inputBuf.getMagnitude (0, 0, n), inputBuf.getMagnitude (1, 0, n),
                                  inputMeter.load() * 0.85f));

    // ---- clock -------------------------------------------------------------------
    const float tp = (*g_tempo).get();
    if (std::abs (tp - lastTempoParam) > 0.005f)
    {
        lastTempoParam = tp;
        if (std::abs (tp - clock.getTempo()) > 0.01)
            clock.requestTempo (tp);
    }
    const float pp = (*g_play).get();
    if (pp != lastPlayParam)
    {
        lastPlayParam = pp;
        if ((pp > 0.5f) != clock.isPlaying())
            clock.requestPlaying (pp > 0.5f);
    }

    const auto blk = clock.advance (n, outputLatency);

    // ---- friction (tape brake): playback clock slows down, snaps back on release --
    double playStart, playBps;
    const float fr = (*g_friction).get();
    if (fr > 0.001f && blk.playing)
    {
        if (! frictionActive)
        {
            frictionActive = true;
            playBeat = blk.beatStart;
            frictionRate = 1.0;
        }
        const double target = 1.0 - fr;
        frictionRate += (target - frictionRate) * (1.0 - std::exp (-n / (0.15 * sampleRate)));
        playStart = playBeat;
        playBps = blk.beatsPerSample * frictionRate;
        playBeat += playBps * n;
    }
    else
    {
        frictionActive = false;
        playStart = blk.beatStart;
        playBps = blk.beatsPerSample;
    }

    // ---- scene swap at the quantise boundary --------------------------------------
    if (pendingSceneParamsReady.load (std::memory_order_acquire))
    {
        const double q = quantBeatsTable[juce::jlimit (0, 3, (*g_quant).getIndex())];
        const double endBeat = blk.beatStart + blk.beatsPerSample * n;
        const bool crosses = ! blk.playing || blk.justStarted
                             || std::floor (endBeat / q) != std::floor (blk.beatStart / q);
        const juce::SpinLock::ScopedTryLockType sl (sceneLock);
        if (crosses && sl.isLocked())
        {
            for (auto& c : channels)
            {
                auto* p = c->pending.exchange (nullptr);
                if (p == &clearMarker())
                    c->active.store (nullptr);
                else if (p != nullptr)
                    c->active.store (p);
            }
            for (auto& [param, value] : pendingSceneParams)
                params.set (*param, value);
            pendingSceneParams.clear(); // keeps its capacity: no deallocation on the audio thread
            pendingSceneParamsReady.store (false);
            sceneSwappedFlag.store (true);
        }
    }

    drumMidiBuffer.clear();

    // ---- channels -----------------------------------------------------------------
    for (auto* b : { &mixBus, &sendA, &sendB, &sendC })
        b->clear (0, n);

    bool anySolo = false;
    for (auto& c : channels)
        anySolo = anySolo || c->p.solo->on();

    LoopChannel::Context ctx;
    ctx.playBeatStart = playStart;
    ctx.playBps = playBps;
    ctx.masterBeatStart = blk.beatStart;
    ctx.masterBps = blk.beatsPerSample;
    ctx.playing = blk.playing;
    ctx.justStarted = blk.justStarted;
    ctx.anySolo = anySolo;
    ctx.inL = inL;
    ctx.inR = inR;
    if (prevMasterSamples >= n)
    {
        ctx.masterL = prevMaster.getReadPointer (0);
        ctx.masterR = prevMaster.getReadPointer (1);
    }
    ctx.loopDeclick = g_declick->on();
    ctx.masterLatency = n + limiter.getLatency(); // master copy lags one block + the limiter look-ahead

    LoopChannel::Outputs bus { mixBus.getWritePointer (0), mixBus.getWritePointer (1),
                               sendA.getWritePointer (0), sendA.getWritePointer (1),
                               sendB.getWritePointer (0), sendB.getWritePointer (1),
                               sendC.getWritePointer (0), sendC.getWritePointer (1) };
    const bool stems = stemsActive.load (std::memory_order_acquire);
    if (! stems)
    {
        for (auto& c : channels)
            c->process (ctx, n, bus);
        drums.process (playStart, playBps, blk.playing, n, bus, &drumMidiBuffer);
    }
    else
    {
        // each source renders into its own stem buffer, which is then added to the sum
        for (int ch = 0; ch < stemBuf.getNumChannels(); ++ch)
            juce::FloatVectorOperations::clear (stemBuf.getWritePointer (ch), n);
        auto stemOut = [&] (int i)
        {
            auto o = bus;
            o.mixL = stemBuf.getWritePointer (i * 2);
            o.mixR = stemBuf.getWritePointer (i * 2 + 1);
            return o;
        };
        for (int i = 0; i < numChannels; ++i)
            channels[(size_t) i]->process (ctx, n, stemOut (i));
        drums.process (playStart, playBps, blk.playing, n, stemOut (8), &drumMidiBuffer);
        for (int i = 0; i < 9; ++i)
            for (int c = 0; c < 2; ++c)
                mixBus.addFrom (c, 0, stemBuf, i * 2 + c, 0, n);
    }

    // ---- live input: monitoring and FX sends (vocal "Kaoss" treatment) ------------
    const float mon = (*g_in_mon).get();
    const float iA = (*g_in_sendA).get(), iB = (*g_in_sendB).get(), iC = (*g_in_sendC).get();
    if (mon > 0.0f)
    {
        mixBus.addFrom (0, 0, inL, n, mon); mixBus.addFrom (1, 0, inR, n, mon);
        if (stems) { stemBuf.addFrom (18, 0, inL, n, mon); stemBuf.addFrom (19, 0, inR, n, mon); }
    }
    if (stems) // FX stem = what the effects add to the sum (computed as after - before)
        for (int c = 0; c < 2; ++c)
            juce::FloatVectorOperations::copy (stemBuf.getWritePointer (20 + c), mixBus.getReadPointer (c), n);
    if (iA > 0.0f)  { sendA.addFrom (0, 0, inL, n, iA);   sendA.addFrom (1, 0, inR, n, iA); }
    if (iB > 0.0f)  { sendB.addFrom (0, 0, inL, n, iB);   sendB.addFrom (1, 0, inR, n, iB); }
    if (iC > 0.0f)  { sendC.addFrom (0, 0, inL, n, iC);   sendC.addFrom (1, 0, inR, n, iC); }

    // ---- FX ---------------------------------------------------------------------------
    if (padResetRequested.exchange (false))
        padDelay.reset();
    if (fxResetRequested.exchange (false))
    {
        randomDelay.reset();
        padDelay.reset();
        bandDelay.reset();
        compressor.reset();
        reverb.reset();
    }

    RandomDelay::Settings rs;
    rs.feedbackMax = (*g_rdl_fb).get();
    rs.randomness = (*g_rdl_rand).get();
    rs.freeze = (*g_rdl_freeze).on();
    rs.noTriplets = (*g_rdl_noTrip).on();
    rs.returnLevel = (*g_rdl_ret).get();
    randomDelay.process (sendA.getReadPointer (0), sendA.getReadPointer (1),
                         mixBus.getWritePointer (0), mixBus.getWritePointer (1), n,
                         blk.beatStart, blk.beatsPerSample, blk.tempo, rs);

    BandDelay::Settings bs;
    bs.timeBeats = bandDelayBeats[juce::jlimit (0, 7, (*g_bdl_time).getIndex())];
    bs.feedback = (*g_bdl_fb).get();
    bs.freq = (*g_bdl_freq).get();
    bs.returnLevel = (*g_bdl_ret).get();
    bandDelay.process (sendB.getReadPointer (0), sendB.getReadPointer (1),
                       mixBus.getWritePointer (0), mixBus.getWritePointer (1), n, blk.tempo, bs);

    reverb.process (sendC.getReadPointer (0), sendC.getReadPointer (1),
                    mixBus.getWritePointer (0), mixBus.getWritePointer (1), n,
                    (*g_rev_size).get(), (*g_rev_damp).get(), (*g_rev_ret).get(), scratch);

    // ---- performance delay pad (insert on the sum) -------------------------------------
    {
        static const double padBeats[8] = { 0.25, 0.5, 0.75, 1.25, 1.5, 1.75, 2.0, 3.0 };
        PadDelay::Settings ps;
        ps.timeBeats = padBeats[juce::jlimit (0, 7, g_pad_time->getIndex())];
        ps.cutoff = g_pad_x->get();
        ps.feedback = g_pad_y->get();
        ps.pan = g_pad_pan->get();
        ps.volume = g_pad_vol->get();
        ps.inputOpen = g_pad_touch->on() || g_pad_hold->on();
        padDelay.process (mixBus.getWritePointer (0), mixBus.getWritePointer (1), n, blk.tempo, ps);
        padActivity.store (padDelay.getActivity());
    }

    if (stems)
        for (int c = 0; c < 2; ++c)
        {
            auto* fx = stemBuf.getWritePointer (20 + c);
            juce::FloatVectorOperations::subtract (fx, mixBus.getReadPointer (c), fx, n); // after - before
        }

    // ---- master -------------------------------------------------------------------------
    {
        BusCompressor::Settings cs;
        cs.enabled = g_comp_on->on();
        cs.thresholdDb = g_comp_thr->get();
        cs.ratio = BusCompressor::ratios[juce::jlimit (0, 3, g_comp_ratio->getIndex())];
        cs.attackMs = BusCompressor::attacksMs[juce::jlimit (0, 5, g_comp_att->getIndex())];
        cs.releaseS = BusCompressor::releasesS[juce::jlimit (0, 4, g_comp_rel->getIndex())];
        cs.kneeDb = g_comp_knee->get();
        cs.makeupDb = g_comp_makeup->get();
        cs.mix = g_comp_mix->get();
        cs.hpf = BusCompressor::hpfHz[juce::jlimit (0, 3, g_comp_hpf->getIndex())];
        compressor.process (mixBus.getWritePointer (0), mixBus.getWritePointer (1), n, cs);
    }
    const float mg = (*g_master).get();
    mixBus.applyGain (0, n, mg * mg * 1.25f);
    {
        MasterLimiter::Settings ls;
        ls.enabled = g_limiter->on();
        ls.gainDb = g_lim_gain->get();
        ls.ceilingDb = g_lim_ceil->get();
        ls.releaseMs = MasterLimiter::releasesMs[juce::jlimit (0, 5, g_lim_rel->getIndex())];
        ls.lookMs = MasterLimiter::lookaheadsMs[juce::jlimit (0, 2, g_lim_look->getIndex())];
        ls.link = g_lim_link->get();
        limiter.process (mixBus.getWritePointer (0), mixBus.getWritePointer (1), n, ls);
    }
    limiterGr.store (limiter.getGainReductionDb());
    prevMaster.copyFrom (0, 0, mixBus, 0, 0, n);
    prevMaster.copyFrom (1, 0, mixBus, 1, 0, n);
    prevMasterSamples = n;
    meterL.store (juce::jmax (mixBus.getMagnitude (0, 0, n), meterL.load() * 0.85f));
    meterR.store (juce::jmax (mixBus.getMagnitude (1, 0, n), meterR.load() * 0.85f));

    for (int c = 0; c < numOut; ++c)
    {
        if (out[c] == nullptr)
            continue;
        if (c < 2)
            juce::FloatVectorOperations::copy (out[c], mixBus.getReadPointer (c), n);
        else
            juce::FloatVectorOperations::clear (out[c], n);
    }

    // ---- output recording ---------------------------------------------------------------
    {
        const juce::SpinLock::ScopedTryLockType sl (writerLock);
        // with stems: write all files in the same blocks or none (sample-exact alignment)
        if (sl.isLocked() && threadedWriter != nullptr && (stemWriters[0] == nullptr || stems))
        {
            const float* chans[2] = { mixBus.getReadPointer (0), mixBus.getReadPointer (1) };
            threadedWriter->write (chans, n);
            if (stems)
                for (int i = 0; i < numStems; ++i)
                    if (stemWriters[(size_t) i] != nullptr)
                    {
                        const float* sc[2] = { stemBuf.getReadPointer (i * 2), stemBuf.getReadPointer (i * 2 + 1) };
                        stemWriters[(size_t) i]->write (sc, n);
                    }
        }
    }

    // ---- MIDI out: clock + drum notes (same device, sample-accurate, aligned to the audio) -
    if ((*g_clockOut).on() || blk.justStopped || ! drumMidiBuffer.isEmpty())
    {
        clockOutBuffer.clear();
        if ((*g_clockOut).on() || blk.justStopped)
            clock.renderMidiClock (blk, n, clockOutBuffer);
        clockOutBuffer.addEvents (drumMidiBuffer, 0, n, 0);
        if (! clockOutBuffer.isEmpty())
        {
            const juce::SpinLock::ScopedTryLockType sl (clockOutLock);
            if (sl.isLocked() && clockOut != nullptr)
                clockOut->sendBlockOfMessages (clockOutBuffer,
                                               juce::Time::getMillisecondCounterHiRes() + outputLatency * 1000.0,
                                               sampleRate);
        }
    }

    blockCounter.fetch_add (1, std::memory_order_release);
}

//==============================================================================
void Engine::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    if (m.isMidiClock() || m.isMidiStart() || m.isMidiStop() || m.isMidiContinue() || m.isSongPositionPointer())
    {
        clock.handleMidiClockMessage (m);
        return;
    }
    midiMap.handle (m);
}

//==============================================================================
LoopData* Engine::adopt (std::unique_ptr<LoopData> d)
{
    auto* raw = d.get();
    pool.push_back ({ std::move (d), -1 });
    return raw;
}

void Engine::collectGarbage()
{
    std::vector<const LoopData*> referenced;
    for (auto& c : channels)
        for (auto* p : { c->active.load(), c->pending.load(), c->recTarget.load() })
            if (p != nullptr)
                referenced.push_back (p);

    for (auto& d : drums.samples)
        if (auto* p = d.load())
            referenced.push_back (p);

    const auto now = blockCounter.load();
    const bool running = audioRunning.load();
    pool.erase (std::remove_if (pool.begin(), pool.end(), [&] (Owned& o)
    {
        if (std::find (referenced.begin(), referenced.end(), o.data.get()) != referenced.end())
        {
            o.retiredAtBlock = -1;
            return false;
        }
        if (o.data->isRecording) // still owned by an armed recorder that was cancelled
            o.data->isRecording = false;
        if (! running)
            return true;
        if (o.retiredAtBlock < 0)
        {
            o.retiredAtBlock = now;
            return false;
        }
        return now - o.retiredAtBlock > 4;
    }), pool.end());
}

//==============================================================================
void Engine::loadFile (int ch, const juce::File& f, double beatsOverride)
{
    if (blockedByLock())
        return;

    if (! juce::isPositiveAndBelow (ch, numChannels))
        return;
    loadingCount[(size_t) ch].fetch_add (1);
    const int gen = ++loadGeneration[(size_t) ch];
    const double tempo = clock.getTempo();
    auto aliveFlag = alive;

    loaderPool.addJob ([this, ch, f, gen, tempo, beatsOverride, aliveFlag]
    {
        juce::String error;
        auto d = LoopData::loadFromFile (f, formats, tempo, error);
        if (d != nullptr && beatsOverride > 0.0)
            d->numBeats = beatsOverride;
        auto* raw = d.release();
        juce::MessageManager::callAsync ([this, ch, gen, raw, error, aliveFlag]
        {
            std::unique_ptr<LoopData> data (raw);
            if (! *aliveFlag)
                return;
            loadingCount[(size_t) ch].fetch_sub (1);
            if (data == nullptr)
            {
                status (error);
                return;
            }
            if (gen != loadGeneration[(size_t) ch])
                return; // a newer load for this channel superseded this one
            auto name = data->name;
            auto beats = data->numBeats;
            channels[(size_t) ch]->active.store (adopt (std::move (data)));
            status ("Kanal " + juce::String (ch + 1) + ": " + name + " (" + juce::String (beats, 0) + " Beats)");
            if (onContentChanged)
                onContentChanged();
        });
    });
}

void Engine::armOrStopRecording (int ch, bool fromMaster)
{
    auto& c = *channels[(size_t) ch];
    const auto state = c.recState.load();

    if (state == LoopChannel::Armed)
    {
        c.recState.store (LoopChannel::Idle);
        c.recTarget.store (nullptr);
        status ("Kanal " + juce::String (ch + 1) + ": Aufnahme abgebrochen");
        return;
    }
    if (state == LoopChannel::Recording)
    {
        c.requestStopRecording();
        status ("Kanal " + juce::String (ch + 1) + U8 (": Aufnahme endet am nächsten Takt"));
        return;
    }

    const int bars = LoopChannel::recBars[juce::jlimit (0, 5, c.p.recLen->getIndex())];
    const bool freeLength = bars == 0;
    const double tempo = juce::jmax (20.0, clock.getTempo());
    const double beats = freeLength ? 64.0 : bars * 4.0;
    const int capacity = (int) (beats * 60.0 / tempo * sampleRate + sampleRate * 0.5);

    auto d = std::make_unique<LoopData>();
    d->buffer.setSize (2, capacity);
    d->buffer.clear();
    d->numFrames = capacity;
    d->numBeats = beats;
    d->sampleRate = sampleRate;
    d->isRecording = true;
    d->name = "Live " + juce::String (ch + 1) + " " + juce::Time::getCurrentTime().formatted ("%H:%M:%S");
    c.recFromMaster.store (fromMaster);
    // resampling reads the previous block of the master; input takes arrive after input+output latency
    c.recLatency.store (fromMaster ? juce::jmax (0, prevMasterSamples) : inputLatencySamples + outputLatencySamples);
    if (fromMaster)
        d->name = "Resample " + juce::String (ch + 1) + " " + juce::Time::getCurrentTime().formatted ("%H:%M:%S");
    c.armRecording (adopt (std::move (d)), freeLength);

    if (! params["play"].on())
        params.set ("play", 1.0f);

    status ("Kanal " + juce::String (ch + 1) + U8 (": Aufnahme startet am nächsten Takt")
            + (freeLength ? U8 (" (frei – nochmal drücken zum Beenden)") : " (" + juce::String (bars) + " Takte)"));
}

void Engine::clearChannel (int ch)
{
    if (blockedByLock())
        return;

    auto& c = *channels[(size_t) ch];
    c.active.store (nullptr);
    resetPattern (ch);
    params.set (*c.p.selA, 0.0f);
    params.set (*c.p.selB, 1.0f);
    params.set (*c.p.rnd, 0.0f);
    params.set (*c.p.phDiv, 0.0f);
    ++loadGeneration[(size_t) ch];
    if (onContentChanged)
        onContentChanged();
}

void Engine::changeLength (int ch, double factor)
{
    if (auto* d = getLoop (ch))
    {
        d->numBeats = juce::jlimit (0.25, 256.0, d->numBeats * factor);
        status ("Kanal " + juce::String (ch + 1) + ": " + juce::String (d->numBeats, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " Beats");
        if (onContentChanged)
            onContentChanged();
    }
}

bool Engine::saveChannelLoop (int ch, const juce::File& f)
{
    if (auto* d = getLoop (ch))
    {
        if (d->saveToWav (f))
        {
            d->file = f;
            d->name = f.getFileNameWithoutExtension();
            return true;
        }
    }
    return false;
}

//==============================================================================
Scene Engine::captureScene (const juce::String& name)
{
    Scene s;
    s.name = name;
    s.tempo = params["tempo"].get();
    for (auto& p : params.all())
        if (p->storedInScene && p->kind != ParamKind::Action)
            s.params[p->id] = p->get();

    for (int v = 0; v < DrumSeq::numVoices; ++v)
        s.drums[(size_t) v] = drumFiles[(size_t) v];

    for (int c = 0; c < numChannels; ++c)
    {
        auto* d = getLoop (c);
        if (d == nullptr)
            continue;
        if (d->file == juce::File() || ! d->file.existsAsFile())
        {
            auto safe = juce::File::createLegalFileName (name.isEmpty() ? "Szene" : name);
            auto f = SceneStore::recordingsDir().getChildFile (safe + "_ch" + juce::String (c + 1) + "_"
                                                              + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".wav");
            if (! saveChannelLoop (c, f))
                status ("Konnte Aufnahme von Kanal " + juce::String (c + 1) + " nicht speichern");
        }
        s.slots[(size_t) c].file = d->file.getFullPathName();
        s.slots[(size_t) c].beats = d->numBeats;
    }
    return s;
}

void Engine::storeNewScene (const juce::String& name)
{
    if (scenes.file == juce::File())
        scenes.file = SceneStore::setsDir().getChildFile ("Default.json");
    scenes.scenes.push_back (captureScene (name));
    scenes.current = (int) scenes.scenes.size() - 1;
    scenes.save();
    status ("Szene gespeichert: " + name);
    if (onContentChanged)
        onContentChanged();
}

void Engine::overwriteScene (int index)
{
    if (blockedByLock())
        return;

    if (! juce::isPositiveAndBelow (index, (int) scenes.scenes.size()))
        return;
    auto name = scenes.scenes[(size_t) index].name;
    scenes.scenes[(size_t) index] = captureScene (name);
    scenes.save();
    status (U8 ("Szene überschrieben: ") + name);
    if (onContentChanged)
        onContentChanged();
}

void Engine::deleteScene (int index)
{
    if (blockedByLock())
        return;

    if (! juce::isPositiveAndBelow (index, (int) scenes.scenes.size()))
        return;
    scenes.scenes.erase (scenes.scenes.begin() + index);
    if (scenes.current >= (int) scenes.scenes.size())
        scenes.current = -1;
    scenes.save();
    if (onContentChanged)
        onContentChanged();
}

void Engine::moveScene (int index, int delta)
{
    const int target = index + delta;
    if (! juce::isPositiveAndBelow (index, (int) scenes.scenes.size())
        || ! juce::isPositiveAndBelow (target, (int) scenes.scenes.size()))
        return;
    std::swap (scenes.scenes[(size_t) index], scenes.scenes[(size_t) target]);
    if (scenes.current == index) scenes.current = target;
    else if (scenes.current == target) scenes.current = index;
    scenes.save();
    if (onContentChanged)
        onContentChanged();
}

void Engine::newSetlist (const juce::File& f)
{
    if (blockedByLock())
        return;

    scenes.scenes.clear();
    scenes.current = scenes.queued = -1;
    scenes.saveAs (f);
    if (onContentChanged)
        onContentChanged();
}

juce::File Engine::resolveAudioFile (const juce::String& storedPath)
{
    if (storedPath.isEmpty())
        return {};
    juce::File direct (juce::File::isAbsolutePath (storedPath) ? storedPath
                                                              : scenes.file.getParentDirectory().getChildFile (storedPath).getFullPathName());
    if (direct.existsAsFile())
        return direct;

    // the old path may come from another Mac (or from Mac OS 9 style "Disk:Folder:file")
    const auto name = storedPath.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf (":", false, false)
                                .fromLastOccurrenceOf ("\\", false, false);
    const auto stem = name.upToLastOccurrenceOf (".", false, false);
    if (stem.isEmpty())
        return direct;

    auto matches = [&] (const juce::File& f)
    {
        return f.getFileName().equalsIgnoreCase (name)
            || (f.getFileNameWithoutExtension().equalsIgnoreCase (stem) && formats.findFormatForFileExtension (f.getFileExtension()) != nullptr);
    };
    juce::Array<juce::File> roots;
    if (scenes.file != juce::File())
        roots.addIfNotAlreadyThere (scenes.file.getParentDirectory());
    roots.addIfNotAlreadyThere (loopsRoot);
    roots.addIfNotAlreadyThere (SceneStore::loopsDir());
    roots.addIfNotAlreadyThere (SceneStore::baseDir());
    for (auto& root : roots)
    {
        if (! root.isDirectory())
            continue;
        for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*", juce::File::findFiles))
            if (matches (entry.getFile()))
                return entry.getFile();
    }
    return direct;
}

bool Engine::exportPackage (const juce::File& dest, juce::String& report)
{
    // 1) what to pack: the setlist, plus the current state if it uses loops no scene knows
    std::vector<Scene> list = scenes.scenes;
    {
        auto now = captureScene (U8 ("Aktueller Stand"));
        juce::StringArray known;
        for (auto& sc : list)
            for (auto& sl : sc.slots) known.addIfNotAlreadyThere (sl.file);
        bool extra = list.empty();
        for (auto& sl : now.slots)
            extra = extra || (sl.file.isNotEmpty() && ! known.contains (sl.file));
        if (extra)
            list.push_back (now);
    }

    // 2) collect the files (unique names inside the package)
    std::map<juce::String, juce::String> mapping; // original path -> "Samples/<name>"
    std::map<juce::String, juce::File> files;     // package path -> file
    juce::StringArray missing;
    auto add = [&] (juce::String& path)
    {
        if (path.isEmpty())
            return;
        if (auto it = mapping.find (path); it != mapping.end()) { path = it->second; return; }
        const auto f = resolveAudioFile (path);
        if (! f.existsAsFile()) { missing.addIfNotAlreadyThere (path); return; }
        juce::String name = f.getFileName();
        for (int k = 2; files.count ("Samples/" + name) > 0 && files["Samples/" + name] != f; ++k)
            name = f.getFileNameWithoutExtension() + " (" + juce::String (k) + ")" + f.getFileExtension();
        const auto rel = "Samples/" + name;
        files[rel] = f;
        mapping[path] = rel;
        path = rel;
    };
    for (auto& sc : list)
    {
        for (auto& sl : sc.slots) add (sl.file);
        for (auto& dr : sc.drums) add (dr);
    }

    // 3) write setlist.json + samples into the zip
    auto tmpDir = juce::File::createTempFile ("looperat-pack");
    tmpDir.createDirectory();
    SceneStore packed;
    packed.scenes = list;
    const auto json = tmpDir.getChildFile ("setlist.json");
    packed.saveAs (json);

    juce::ZipFile::Builder zip;
    zip.addFile (json, 6, "setlist.json");
    int64_t bytes = 0;
    for (auto& [rel, f] : files)
    {
        zip.addFile (f, 0, rel); // audio hardly compresses: store (fast)
        bytes += f.getSize();
    }
    auto target = dest.withFileExtension ("looperat");
    auto tmpZip = target.getSiblingFile (target.getFileNameWithoutExtension() + ".tmp");
    bool ok = false;
    {
        juce::FileOutputStream out (tmpZip);
        if (out.openedOk())
        {
            out.setPosition (0);
            out.truncate();
            ok = zip.writeToStream (out, nullptr);
        }
    }
    ok = ok && tmpZip.moveFileTo (target);
    tmpDir.deleteRecursively();

    report = ok ? juce::String ((int) list.size()) + " Kompositionen, " + juce::String ((int) files.size()) + " Samples ("
                    + juce::File::descriptionOfSizeInBytes (bytes) + ") -> " + target.getFileName()
                : "Konnte nicht schreiben: " + target.getFullPathName();
    if (! missing.isEmpty())
        report << " – nicht gefunden: " << missing.joinIntoString (", ");
    status ("Paket: " + report);
    return ok;
}

bool Engine::importPackage (const juce::File& pkg, juce::String& report)
{
    if (blockedByLock())
        return false;
    juce::ZipFile zip (pkg);
    if (zip.getNumEntries() == 0 || zip.getEntry ("setlist.json") == nullptr)
    {
        report = "Kein Looperat-Paket: " + pkg.getFileName();
        status (report);
        return false;
    }
    auto dir = SceneStore::setsDir().getChildFile (pkg.getFileNameWithoutExtension());
    for (int k = 2; dir.exists(); ++k)
        dir = SceneStore::setsDir().getChildFile (pkg.getFileNameWithoutExtension() + " " + juce::String (k));
    dir.createDirectory();
    // refuse entries that would escape the folder ("../")
    for (int i = 0; i < zip.getNumEntries(); ++i)
        if (auto* en = zip.getEntry (i); en != nullptr && (en->filename.contains ("..") || juce::File::isAbsolutePath (en->filename)))
        {
            report = U8 ("Paket enthält ungültige Pfade – abgebrochen");
            status (report);
            dir.deleteRecursively();
            return false;
        }
    const auto res = zip.uncompressTo (dir, true);
    if (res.failed())
    {
        report = "Entpacken fehlgeschlagen: " + res.getErrorMessage();
        status (report);
        return false;
    }
    const auto setlist = dir.getChildFile ("setlist.json");
    const auto named = dir.getChildFile (pkg.getFileNameWithoutExtension() + ".json");
    setlist.moveFileTo (named);
    const bool ok = openSetlist (named); // relative "Samples/..." paths resolve next to the setlist
    report = ok ? juce::String ((int) scenes.scenes.size()) + " Kompositionen geladen aus " + pkg.getFileName()
                : "Setlist im Paket nicht lesbar";
    status (report);
    return ok;
}

bool Engine::saveSetlistAs (const juce::File& f)
{
    const bool ok = scenes.saveAs (f);
    status (ok ? "Setlist gespeichert: " + f.getFileNameWithoutExtension() : "Konnte nicht speichern: " + f.getFullPathName());
    if (onContentChanged)
        onContentChanged();
    return ok;
}

bool Engine::openSetlist (const juce::File& f)
{
    if (blockedByLock())
        return false;
    if (f.hasFileExtension ("looperat"))
    {
        juce::String report;
        return importPackage (f, report);
    }
    if (! f.hasFileExtension ("json"))
    {
        // old !DSCHIHAD set / composition file -> new setlist next to the others
        juce::String report;
        auto imported = DschihadImport::toScenes (f, report);
        status ("Import " + f.getFileName() + ": " + report);
        if (imported.empty())
            return false;
        scenes.scenes = std::move (imported);
        scenes.current = scenes.queued = -1;
        scenes.saveAs (SceneStore::setsDir().getChildFile ("Dschihad " + f.getFileNameWithoutExtension() + ".json"));
        if (onContentChanged)
            onContentChanged();
        return true;
    }

    const bool ok = scenes.load (f);
    status (ok ? "Setlist geladen: " + f.getFileNameWithoutExtension() : "Setlist nicht lesbar: " + f.getFileName());
    if (onContentChanged)
        onContentChanged();
    return ok;
}

void Engine::launchScene (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) scenes.scenes.size()))
        return;
    pickedScene = index;
    launchSceneData (scenes.scenes[(size_t) index], index, loadAllMask);
}

void Engine::launchSceneData (const Scene& sceneIn, int index, juce::uint32 mask)
{
    const Scene sc = sceneIn; // copy: the setlist may change while loads are running
    const bool full = mask == loadAllMask;
    auto inScope = [mask] (const juce::String& id)
    {
        if (id.startsWith ("ch"))
        {
            const int c = id.substring (2).getIntValue() - 1;
            return juce::isPositiveAndBelow (c, numChannels) && (mask & (1u << c)) != 0;
        }
        if (id.startsWith ("drum."))
            return (mask & loadDrumsBit) != 0;
        return (mask & loadGlobalsBit) != 0;
    };

    {
        const juce::SpinLock::ScopedLockType sl (sceneLock);
        pendingSceneParamsReady.store (false);
        // keep what earlier (partial) loads queued for other channels, replace the rest
        pendingSceneParams.erase (std::remove_if (pendingSceneParams.begin(), pendingSceneParams.end(),
                                                  [&] (const auto& pv) { return full || inScope (pv.first->id) || (pv.first->id == "tempo" && (mask & loadGlobalsBit) != 0); }),
                                  pendingSceneParams.end());
        for (auto& [id, value] : sc.params)
            if (auto* p = params.find (id); p != nullptr && p->storedInScene && inScope (id))
                pendingSceneParams.emplace_back (p, value);
        if ((mask & loadGlobalsBit) != 0 && sc.tempo > 0.0 && params["clock"].getIndex() == Clock::Internal)
            pendingSceneParams.emplace_back (&params["tempo"], (float) sc.tempo);
        for (int c = 0; c < numChannels; ++c)
            if ((mask & (1u << c)) != 0)
                channels[(size_t) c]->pending.store (nullptr);
    }

    // drum samples are small: swap them right away
    if ((mask & loadDrumsBit) != 0)
        for (int v = 0; v < DrumSeq::numVoices; ++v)
        {
            const auto& df = sc.drums[(size_t) v];
            if (df == drumFiles[(size_t) v])
                continue;
            const auto dfile = df.isEmpty() ? juce::File() : resolveAudioFile (df);
            if (! dfile.existsAsFile())
                setBuiltinDrum (v);
            else
                loadDrumSample (v, dfile);
        }

    if (full)
    {
        pendingSceneIndex = index;
        scenes.queued = index; // -1 for a restored autosave (not part of the setlist)
    }
    else if (! sceneSwapPending.load())
    {
        pendingSceneIndex = scenes.current; // single tracks: the current scene stays the current one
    }
    sceneSwapPending.store (true);

    auto checkReady = [this]
    {
        for (bool b : chanLoading)
            if (b) return;
        pendingSceneParamsReady.store (true, std::memory_order_release);
    };

    for (int c = 0; c < numChannels; ++c)
    {
        if ((mask & (1u << c)) == 0)
            continue;
        const int gen = ++chanLoadGen[(size_t) c];
        chanLoading[(size_t) c] = false;
        const auto& slot = sc.slots[(size_t) c];
        auto& chan = *channels[(size_t) c];
        if (slot.file.isEmpty())
        {
            chan.pending.store (&clearMarker());
            continue;
        }
        juce::File f = resolveAudioFile (slot.file);
        if (auto* cur = chan.active.load(); cur != nullptr && cur->file == f)
        {
            if (slot.beats > 0.0)
                cur->numBeats = slot.beats; // reuse loaded audio
            continue;
        }
        if (! f.existsAsFile())
        {
            status ("Fehlt: " + slot.file + U8 (" (auch im Loop-Ordner nicht gefunden)"));
            continue;
        }

        chanLoading[(size_t) c] = true;
        const double tempo = sc.tempo > 0.0 ? sc.tempo : clock.getTempo();
        const double beats = slot.beats;
        auto aliveFlag = alive;
        loaderPool.addJob ([this, c, f, gen, tempo, beats, aliveFlag, checkReady]
        {
            juce::String error;
            auto d = LoopData::loadFromFile (f, formats, tempo, error);
            if (d != nullptr && beats > 0.0)
                d->numBeats = beats;
            auto* raw = d.release();
            juce::MessageManager::callAsync ([this, c, gen, raw, error, aliveFlag, checkReady]
            {
                std::unique_ptr<LoopData> data (raw);
                if (! *aliveFlag || gen != chanLoadGen[(size_t) c])
                    return; // a newer load for this channel took over
                if (data != nullptr)
                    channels[(size_t) c]->pending.store (adopt (std::move (data)));
                else
                    status (error);
                chanLoading[(size_t) c] = false;
                checkReady();
            });
        });
    }
    checkReady();

    status ((full ? "Szene vorgemerkt: " : U8 ("Spur vorgemerkt aus: ")) + sc.name);
    if (onContentChanged)
        onContentChanged();
}

void Engine::pickScene (int index)
{
    const int n = (int) scenes.scenes.size();
    pickedScene = (n == 0 || index < 0) ? -1 : juce::jmin (n - 1, index);
    if (pickedScene >= 0)
        status (U8 ("Gewählt: ") + juce::String (pickedScene + 1) + " - " + scenes.scenes[(size_t) pickedScene].name
                + U8 (" – LOAD ALL lädt alles, Spur-Nummer (1–8, D) lädt einzeln"));
    if (onContentChanged)
        onContentChanged();
}

void Engine::loadPicked (juce::uint32 mask)
{
    const int i = pickedScene >= 0 ? pickedScene : scenes.current;
    if (! juce::isPositiveAndBelow (i, (int) scenes.scenes.size()))
    {
        status (U8 ("Erst ein Preset auswählen"));
        return;
    }
    launchSceneData (scenes.scenes[(size_t) i], i, mask);
}

//==============================================================================
void Engine::panic()
{
    for (auto& c : channels)
    {
        auto& p = c->p;
        params.set (*p.stut, 0.0f);
        params.set (*p.pat, 0.0f);
        params.set (*p.rev, 0.0f);
        params.set (*p.crush, 0.0f);
        params.set (*p.drive, 0.0f);
        params.set (*p.speed, 2.0f);
        params.set (*p.offset, 0.0f);
        params.set (*p.dub, 0.0f);
        params.set (*p.fltY, 0.0f);
        const int mode = p.fltMode->getIndex();
        params.set (*p.fltX, mode == 3 ? 0.5f : (mode == 1 ? 0.0f : 1.0f));
    }
    params.set ("friction", 0.0f);
    params.set ("rdl.freeze", 0.0f);
    fxResetRequested.store (true);
    status (U8 ("PANIK: Effekte zurückgesetzt"));
}

bool Engine::blockedByLock()
{
    if (! params["lock"].on())
        return false;
    status (U8 ("GESPERRT – erst LOCK lösen (Schutz gegen Fehlklicks)"));
    return true;
}

juce::File Engine::autosaveFile()  { return SceneStore::settingsDir().getChildFile ("autosave.json"); }
juce::File Engine::runningFlagFile() { return SceneStore::settingsDir().getChildFile ("running.flag"); }

bool Engine::autosave()
{
    bool any = false;
    for (int c = 0; c < numChannels; ++c)
        any = any || getLoop (c) != nullptr;
    if (! any)
        return false;
    auto sc = captureScene ("Autosave " + juce::Time::getCurrentTime().formatted ("%H:%M:%S"));
    auto* o = new juce::DynamicObject();
    o->setProperty ("scene", sc.toVar());
    o->setProperty ("setlist", scenes.file.getFullPathName());
    o->setProperty ("sceneIndex", scenes.current);
    o->setProperty ("time", juce::Time::getCurrentTime().toMilliseconds());
    SceneStore::settingsDir().createDirectory();
    auto tmp = autosaveFile().getSiblingFile ("autosave.tmp");
    if (! tmp.replaceWithText (juce::JSON::toString (juce::var (o))))
        return false;
    return tmp.moveFileTo (autosaveFile()); // atomic: never a half-written autosave
}

bool Engine::restoreAutosave()
{
    const auto v = juce::JSON::parse (autosaveFile());
    if (! v.isObject())
        return false;
    const auto setlist = juce::File (v["setlist"].toString());
    if (setlist.existsAsFile() && setlist != scenes.file)
        scenes.load (setlist);
    launchSceneData (Scene::fromVar (v["scene"]), -1);
    status (U8 ("Letzter Stand wiederhergestellt"));
    if (onContentChanged)
        onContentChanged();
    return true;
}

bool Engine::markRunning()
{
    // returns true if the previous session did not end cleanly (flag still there)
    SceneStore::settingsDir().createDirectory();
    const bool crashed = runningFlagFile().existsAsFile();
    runningFlagFile().replaceWithText (juce::Time::getCurrentTime().toISO8601 (true));
    return crashed;
}

void Engine::markCleanExit()
{
    runningFlagFile().deleteFile();
}

void Engine::randomiseDrums()
{
    // groove-aware dice: lane 1 = kick, 2 = clap/snare, 3 = rim/perc, 4 = hat (as in the built-in kit)
    constexpr int S = DrumSeq::numSteps;
    float pat[DrumSeq::numVoices][S] {};
    auto chance = [this] (float p) { return rng.nextFloat() < p; };
    auto vel = [this] (float lo, float hi) { return lo + rng.nextFloat() * (hi - lo); };

    // kick: always on the one, often on 3, sometimes on 8ths / syncopated 16ths
    int kicks = 0;
    for (int s = 0; s < S; ++s)
    {
        float p = (s == 0) ? 1.0f : (s == 8 ? 0.65f : (s % 4 == 0 ? 0.35f : (s % 2 == 0 ? 0.22f : 0.1f)));
        if (chance (p)) { pat[0][s] = s % 4 == 0 ? vel (0.85f, 1.0f) : vel (0.55f, 0.85f); ++kicks; }
    }
    if (kicks < 2) pat[0][8] = vel (0.8f, 0.95f);

    // clap/snare: backbeat 2 and 4, rare ghost notes, sometimes a pickup before the 1
    for (int s = 0; s < S; ++s)
    {
        if ((s == 4 || s == 12) && chance (0.88f)) pat[1][s] = vel (0.8f, 1.0f);
        else if (s == 15 && chance (0.2f))       pat[1][s] = vel (0.4f, 0.6f);
        else if (chance (0.05f))                 pat[1][s] = vel (0.25f, 0.45f);
    }

    // rim/perc: sparse syncopation, avoid the backbeat
    for (int s = 0; s < S; ++s)
        if (pat[1][s] == 0.0f && chance (s % 2 == 1 ? 0.2f : 0.12f))
            pat[2][s] = vel (0.4f, 0.85f);

    // hat: pick a feel – straight 8ths, 16ths or offbeats
    const int feel = rng.nextInt (3);
    for (int s = 0; s < S; ++s)
    {
        float p = feel == 0 ? (s % 2 == 0 ? 0.92f : 0.08f)
                : feel == 1 ? 0.78f
                            : (s % 4 == 2 ? 0.95f : 0.07f);
        if (chance (p))
            pat[3][s] = (s % 4 == 2 || (feel == 0 && s % 2 == 0)) ? vel (0.65f, 0.95f) : vel (0.3f, 0.6f);
    }

    for (int v = 0; v < DrumSeq::numVoices; ++v)
        for (int s = 0; s < S; ++s)
            params.set (*drums.p.steps[v][s], pat[v][s]);
    status (U8 ("Drums gewürfelt"));
}

void Engine::resetPad()
{
    params.set ("pad.x", 0.7f);
    params.set ("pad.y", 0.5f);
    params.set ("pad.hold", 0.0f);
    params.set ("pad.touch", 0.0f);
    padResetRequested.store (true);
    padResetCounter.fetch_add (1);
    status (U8 ("PAD zurückgesetzt"));
}

void Engine::handleAction (const juce::String& id)
{
    if (id.startsWith ("ch"))
    {
        const int ch = id.substring (2).getIntValue() - 1;
        const auto what = id.fromFirstOccurrenceOf (".", false, false);
        if (! juce::isPositiveAndBelow (ch, numChannels))
            return;
        if (what == "rec")        armOrStopRecording (ch);
        else if (what == "clear") clearChannel (ch);
        else if (what == "dice")
        {
            randomisePattern (ch);
            params.set (*channels[(size_t) ch]->p.pat, 1.0f);
        }
        else if (what == "selAll")
        {
            params.set (*channels[(size_t) ch]->p.selA, 0.0f);
            params.set (*channels[(size_t) ch]->p.selB, 1.0f);
        }
        else if (what == "half")  changeLength (ch, 0.5);
        else if (what == "dbl")   changeLength (ch, 2.0);
        else if (what == "loadPreset") loadPicked (1u << ch); // tile 1-8: just this track from the picked preset
        else if (what.startsWith ("selQ"))                    // controller grid: quarter 1-4 of the loop
        {
            const int q = juce::jlimit (1, 4, what.getTrailingIntValue());
            params.set (*channels[(size_t) ch]->p.selA, (q - 1) / 4.0f);
            params.set (*channels[(size_t) ch]->p.selB, q / 4.0f);
        }
        return;
    }

    if (id == "rec.in")      armOrStopRecording (getSelectedChannel(), false);
    else if (id == "rec.master") armOrStopRecording (getSelectedChannel(), true);
    else if (id == "panic") panic();
    else if (id == "pad.reset") resetPad();
    else if (id == "drum.dice") randomiseDrums();
    else if (id == "tap") clock.tap(), params.set ("tempo", (float) clock.getTempo());
    else if (id == "muteAll")
    {
        bool anyOpen = false;
        for (auto& c : channels)
            anyOpen = anyOpen || ! c->p.mute->on();
        for (auto& c : channels)
            params.set (*c->p.mute, anyOpen ? 1.0f : 0.0f);
    }
    else if (id == "scene.next" || id == "scene.prev")
    {
        const int n = (int) scenes.scenes.size();
        if (n == 0)
            return;
        // only selects (as in the preset browser); LOAD ALL / a channel tile loads
        const int base = pickedScene >= 0 ? pickedScene : scenes.current;
        const int next = id == "scene.next" ? (base + 1) % n : (base <= 0 ? n - 1 : base - 1);
        pickScene (next);
    }
    else if (id == "scene.load") loadPicked (loadAllMask);
    else if (id == "drum.loadPreset") loadPicked (loadDrumsBit);
    else if (id == "scene.relaunch")
    {
        if (scenes.current >= 0)
            launchScene (scenes.current);
    }
}

//==============================================================================
juce::String Engine::stemName (int i)
{
    if (i < 8) return "Kanal " + juce::String (i + 1);
    return i == 8 ? juce::String ("Drums") : i == 9 ? juce::String ("Input") : juce::String ("FX (Delays, Hall, Pad)");
}

bool Engine::startOutputRecording()
{
    stopOutputRecording();
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S");
    const bool withStems = params["recStems"].on();
    // with stems everything goes into one session folder, ready to drag into a DAW
    const auto folder = withStems ? SceneStore::mixdownDir().getChildFile ("Looperat_" + stamp) : SceneStore::mixdownDir();
    folder.createDirectory();
    auto makeWriter = [this] (const juce::File& f) -> std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>
    {
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream());
        if (stream == nullptr)
            return {};
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                       .withSampleRate (sampleRate)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (24));
        if (writer == nullptr)
            return {};
        return std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), writerThread, 65536);
    };

    auto f = withStems ? folder.getChildFile ("00 Master.wav") : folder.getChildFile ("Looperat_" + stamp + ".wav");
    auto master = makeWriter (f);
    if (master == nullptr)
        return false;
    std::array<std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>, numStems> stemW;
    if (withStems)
        for (int i = 0; i < numStems; ++i)
        {
            stemW[(size_t) i] = makeWriter (folder.getChildFile (juce::String (i + 1).paddedLeft ('0', 2) + " " + stemName (i) + ".wav"));
            if (stemW[(size_t) i] == nullptr)
                return false;
            // the master runs through the limiter look-ahead: pre-roll the stems by the same amount,
            // so every file lines up sample-exactly with "00 Master.wav"
            const int lat = limiter.getLatency();
            juce::HeapBlock<float> zeros ((size_t) juce::jmax (1, lat), true);
            const float* z[2] = { zeros.get(), zeros.get() };
            if (lat > 0)
                stemW[(size_t) i]->write (z, lat);
        }

    writerThread.startThread();
    stemsActive.store (withStems, std::memory_order_release); // before the writers: no block is half-written
    {
        const juce::SpinLock::ScopedLockType sl (writerLock);
        threadedWriter = std::move (master);
        stemWriters = std::move (stemW);
    }
    lastMixdown = withStems ? folder : f;
    outputRecording.store (true);
    status (U8 ("Mitschnitt läuft: ") + lastMixdown.getFileName() + (withStems ? U8 (" (Master + 11 Spuren)") : juce::String()));
    return true;
}

void Engine::stopOutputRecording()
{
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
    std::array<std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>, numStems> oldStems;
    stemsActive.store (false, std::memory_order_release);
    {
        const juce::SpinLock::ScopedLockType sl (writerLock);
        old = std::move (threadedWriter);
        oldStems = std::move (stemWriters);
    }
    if (old != nullptr)
    {
        if (oldStems[0] != nullptr)
        {
            // the last look-ahead samples of the master are still inside the limiter:
            // pad the master so that all files end on the same sample as well
            const int lat = limiter.getLatency();
            juce::HeapBlock<float> zeros ((size_t) juce::jmax (1, lat), true);
            const float* z[2] = { zeros.get(), zeros.get() };
            if (lat > 0)
                old->write (z, lat);
        }
        old.reset(); // flushes to disk
        for (auto& w : oldStems) w.reset();
        status ("Mitschnitt gespeichert: " + lastMixdown.getFileName());
    }
    outputRecording.store (false);
}

void Engine::setMidiClockOutput (const juce::String& id)
{
    std::unique_ptr<juce::MidiOutput> newOut;
    if (id.isNotEmpty())
    {
        newOut = juce::MidiOutput::openDevice (id);
        if (newOut != nullptr)
            newOut->startBackgroundThread();
        else
            status (U8 ("MIDI-Ausgang nicht verfügbar"));
    }
    {
        const juce::SpinLock::ScopedLockType sl (clockOutLock);
        std::swap (clockOut, newOut);
    }
    clockOutId = id;
}

//==============================================================================
void Engine::runHousekeeping()
{
    // finished live recordings
    for (int c = 0; c < numChannels; ++c)
    {
        auto& chan = *channels[(size_t) c];
        if (chan.recJustFinished.exchange (false))
        {
            if (auto* d = chan.active.load())
            {
                d->computePeaks();
                status ("Kanal " + juce::String (c + 1) + ": Aufnahme fertig (" + juce::String ((int) d->numBeats) + " Beats)");
            }
            if (onContentChanged)
                onContentChanged();
        }
    }

    // keep overdub waveforms fresh
    if (++housekeepingTick % 10 == 0)
        for (auto& c : channels)
            if (c->p.dub->on())
                if (auto* d = c->active.load())
                    d->computePeaks();

    // clock source
    const int src = params["clock"].getIndex();
    if (src != lastClockSource)
    {
        lastClockSource = src;
        clock.setSource (src);
        status (src == Clock::Link ? "Ableton Link aktiv" : src == Clock::MidiIn ? "Folge externer MIDI Clock" : "Interne Clock");
    }
    if (src != Clock::Internal)
    {
        if (std::abs (params["tempo"].get() - clock.getTempo()) > 0.01)
            params.set ("tempo", (float) clock.getTempo());
        if (params["play"].on() != clock.isPlaying())
            params.set ("play", clock.isPlaying() ? 1.0f : 0.0f);
    }

    // output recording toggle
    const bool recOut = params["recOut"].on();
    if (recOut != lastRecOut)
    {
        lastRecOut = recOut;
        if (recOut)
        {
            if (! startOutputRecording())
            {
                params.set ("recOut", 0.0f);
                lastRecOut = false;
                status ("Mitschnitt konnte nicht gestartet werden");
            }
        }
        else
            stopOutputRecording();
    }

    // scene swap happened
    if (sceneSwappedFlag.exchange (false))
    {
        scenes.current = pendingSceneIndex;
        scenes.queued = -1;
        sceneSwapPending.store (false);
        if (juce::isPositiveAndBelow (scenes.current, (int) scenes.scenes.size()))
            status ("Szene: " + scenes.scenes[(size_t) scenes.current].name);
        if (onContentChanged)
            onContentChanged();
    }

    collectGarbage();
}

//==============================================================================
void Engine::initialiseDevices()
{
    auto settingsFile = SceneStore::settingsDir().getChildFile ("settings.json");
    auto settings = juce::JSON::parse (settingsFile);

    std::unique_ptr<juce::XmlElement> audioXml;
    if (settings["audio"].toString().isNotEmpty())
        audioXml = juce::parseXML (settings["audio"].toString());

    auto err = deviceManager.initialise (2, 2, audioXml.get(), true);
    if (err.isNotEmpty())
        status ("Audio: " + err);

    // first start: enable every MIDI input
    if (audioXml == nullptr)
        for (auto& dev : juce::MidiInput::getAvailableDevices())
            deviceManager.setMidiInputDeviceEnabled (dev.identifier, true);

    deviceManager.addMidiInputDeviceCallback ({}, this);
    deviceManager.addAudioCallback (this);

    // MIDI mappings
    if (! midiMap.loadFrom (SceneStore::settingsDir().getChildFile ("midimap.json")))
        status (U8 ("Tipp: LEARN drücken, Regler anklicken, Controller bewegen"));

    // OSC
    const int oscPort = settings["oscPort"].isVoid() ? 8000 : (int) settings["oscPort"];
    if (! osc.start (oscPort))
        status ("OSC-Port " + juce::String (oscPort) + " belegt");
    osc.setFeedbackTarget (settings["oscFbHost"].isVoid() ? "127.0.0.1" : settings["oscFbHost"].toString(),
                           settings["oscFbPort"].isVoid() ? 9000 : (int) settings["oscFbPort"],
                           (bool) settings["oscFbEnabled"]);

    // MIDI clock out
    setMidiClockOutput (settings["clockOut"].toString());

    // global settings
    if (! settings["quant"].isVoid())  params.set ("quant", (float) settings["quant"]);
    if (! settings["tempo"].isVoid())  params.set ("tempo", (float) settings["tempo"]);
    if (! settings["clock"].isVoid())  params.set ("clock", (float) settings["clock"]);
    if (! settings["master"].isVoid()) params.set ("master", (float) settings["master"]);
    if (auto* comp = settings["compressor"].getDynamicObject())
        for (auto& prop : comp->getProperties())
            if (auto* p = params.find (prop.name.toString());
                p != nullptr && (p->id.startsWith ("comp.") || p->id.startsWith ("lim.") || p->id.startsWith ("apc.") || p->id.startsWith ("ctl.") || p->id == "limiter" || p->id == "recStems"))
                params.set (*p, (float) prop.value);

    if (juce::File root (settings["loopsRoot"].toString()); settings["loopsRoot"].toString().isNotEmpty() && root.isDirectory())
        loopsRoot = root;

    if (auto* tp = settings["tempoPresets"].getArray())
        for (int i = 0; i < juce::jmin ((int) tempoPresets.size(), tp->size()); ++i)
            tempoPresets[(size_t) i] = (float) (*tp)[i];

    // setlist
    juce::File set (settings["setlist"].toString());
    if (! set.existsAsFile())
        set = SceneStore::setsDir().getChildFile ("Default.json");
    if (! scenes.load (set))
        newSetlist (set);

    startTimerHz (30);
}

void Engine::saveSettings()
{
    auto* o = new juce::DynamicObject();
    if (auto xml = deviceManager.createStateXml())
        o->setProperty ("audio", xml->toString());
    o->setProperty ("oscPort", osc.getPort());
    o->setProperty ("oscFbHost", osc.getFeedbackHost());
    o->setProperty ("oscFbPort", osc.getFeedbackPort());
    o->setProperty ("oscFbEnabled", osc.isFeedbackEnabled());
    o->setProperty ("clockOut", clockOutId);
    o->setProperty ("quant", params["quant"].get());
    o->setProperty ("tempo", params["tempo"].get());
    o->setProperty ("clock", params["clock"].get());
    o->setProperty ("master", params["master"].get());
    {
        auto* comp = new juce::DynamicObject();
        for (auto& p : params.all())
            if (p->id.startsWith ("comp.") || p->id.startsWith ("lim.") || p->id.startsWith ("apc.") || p->id.startsWith ("ctl.") || p->id == "limiter" || p->id == "recStems")
                comp->setProperty (p->id, p->get());
        o->setProperty ("compressor", juce::var (comp));
    }
    o->setProperty ("setlist", scenes.file.getFullPathName());
    o->setProperty ("loopsRoot", loopsRoot.getFullPathName());
    juce::Array<juce::var> tp;
    for (auto t : tempoPresets)
        tp.add (t);
    o->setProperty ("tempoPresets", tp);

    auto dir = SceneStore::settingsDir();
    dir.createDirectory();
    dir.getChildFile ("settings.json").replaceWithText (juce::JSON::toString (juce::var (o)));
    midiMap.saveTo (dir.getChildFile ("midimap.json"));
}

//==============================================================================
void Engine::setBuiltinDrum (int v)
{
    drums.samples[(size_t) v].store (adopt (DrumSeq::makeBuiltinSample (v, sampleRate)));
    drumFiles[(size_t) v].clear();
    if (onContentChanged)
        onContentChanged();
}

void Engine::loadDrumSample (int v, const juce::File& f)
{
    juce::String error;
    auto d = LoopData::loadFromFile (f, formats, clock.getTempo(), error);
    if (d == nullptr)
    {
        status (error);
        return;
    }
    d->computePeaks (64);
    drums.samples[(size_t) v].store (adopt (std::move (d)));
    drumFiles[(size_t) v] = f.getFullPathName();
    status ("Drum " + juce::String (v + 1) + ": " + f.getFileNameWithoutExtension());
    if (onContentChanged)
        onContentChanged();
}

//==============================================================================
void Engine::randomisePattern (int ch)
{
    auto& c = *channels[(size_t) ch];
    const auto pat = LoopChannel::makeRandomPattern (c.p.patAmt->get(), rng);
    for (int i = 0; i < LoopChannel::patternSteps; ++i)
        params.set (*c.p.steps[i], (float) pat[(size_t) i]);
}

void Engine::resetPattern (int ch)
{
    auto& c = *channels[(size_t) ch];
    for (int i = 0; i < LoopChannel::patternSteps; ++i)
        params.set (*c.p.steps[i], (float) i);
}

} // namespace lr
