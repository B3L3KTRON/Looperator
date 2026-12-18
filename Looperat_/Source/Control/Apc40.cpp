#include "Apc40.h"

namespace lr
{
namespace
{
    // inbound / outbound note numbers (both models, from the Akai communication protocols)
    constexpr int recArm = 0x30, solo = 0x31, activator = 0x32, trackSelect = 0x33, clipStop = 0x34;
    constexpr int clipRow1Mk1 = 0x35; // APC40: rows 1-5 = notes 0x35..0x39 on the track channel
    constexpr int sceneLaunch1 = 0x52, stopAll = 0x51, playBtn = 0x5B, recordBtn = 0x5D, tapTempo = 0x63;
    constexpr int ccFader = 0x07, ccMaster = 0x0E, ccCrossfader = 0x0F, ccDeviceKnob = 0x10, ccTrackKnob = 0x30;
    constexpr int ccTempoMk2 = 0x0D, ccCueLevel = 0x2F;

    /** mkII grid: notes 0..39, bottom row 0-7 … top row 32-39 (flip = the other way round) */
    int gridNoteMk2 (int row /* 0 = top */, int track, bool flip)
    {
        return (flip ? row : 4 - row) * 8 + track;
    }

    bool isApcName (const juce::String& n, bool& mk2)
    {
        const auto u = n.toUpperCase().removeCharacters (" -_");
        if (! u.contains ("APC40"))
            return false;
        mk2 = u.contains ("MKII") || u.contains ("MK2");
        return true;
    }
}

bool Apc40::detect (Model& model)
{
    for (auto& d : juce::MidiInput::getAvailableDevices())
    {
        bool mk2 = false;
        if (isApcName (d.name, mk2))
        {
            model = mk2 ? Model::Mk2 : Model::Mk1;
            return true;
        }
    }
    return false;
}

void Apc40::installMapping (Engine& e, Model model, bool flipGrid)
{
    auto& map = e.midiMap;
    auto& p = e.params;
    map.clear();
    const auto ch = [] (int t, const char* name) { return "ch" + juce::String (t + 1) + "." + name; };
    const char* gridTargets[5] = { "selQ1", "selQ2", "selQ3", "selQ4", "selAll" };

    for (int t = 0; t < 8; ++t)
    {
        const int midiCh = t + 1;
        map.addMapping (p[ch (t, "vol")], false, midiCh, ccFader);
        map.addMapping (p[ch (t, "mute")], true, midiCh, activator);
        map.addMapping (p[ch (t, "solo")], true, midiCh, solo);
        map.addMapping (p[ch (t, "rec")], true, midiCh, recArm);
        map.addMapping (p[ch (t, "loadPreset")], true, midiCh, trackSelect);
        map.addMapping (p[ch (t, "stut")], true, midiCh, clipStop, true); // hold = stutter roll
        // knobs: Mode 2 sends them unbanked on channel 1; accept every channel to be safe
        for (int c = 1; c <= 9; ++c)
        {
            map.addMapping (p[ch (t, "fltX")], false, c, ccTrackKnob + t);
            map.addMapping (p[ch (t, "phDiv")], false, c, ccDeviceKnob + t);
        }
        for (int r = 0; r < 5; ++r)
        {
            if (model == Model::Mk1)
                map.addMapping (p[ch (t, gridTargets[r])], true, midiCh, clipRow1Mk1 + r);
            else
                map.addMapping (p[ch (t, gridTargets[r])], true, 1, gridNoteMk2 (r, t, flipGrid));
        }
    }
    const char* scenes[5] = { "scene.prev", "scene.next", "scene.load", "drum.dice", "drum.loadPreset" };
    for (int s = 0; s < 5; ++s)
        map.addMapping (p[scenes[s]], true, 1, sceneLaunch1 + s);
    map.addMapping (p["muteAll"], true, 1, stopAll);
    map.addMapping (p["play"], true, 1, playBtn);
    map.addMapping (p["recOut"], true, 1, recordBtn);
    map.addMapping (p["tap"], true, 1, tapTempo);
    map.addMapping (p["master"], false, 1, ccMaster);
    map.addMapping (p["friction"], false, 1, ccCrossfader);
    map.addMapping (p["tempo"], false, 1, model == Model::Mk2 ? ccTempoMk2 : ccCueLevel, false, 0.5f); // 0.5 BPM per tick
    if (model == Model::Mk2)
        map.addMapping (p["tempo"], false, 1, ccCueLevel, false, 0.1f); // cue knob: fine tempo

    map.saveTo (SceneStore::baseDir().getChildFile (model == Model::Mk2 ? "Controller-APC40mkII.json" : "Controller-APC40.json"));
    e.saveSettings();
}

juce::String Apc40::describeLayout()
{
    return U8 ("Fader = Lautstärke · obere Regler = Filter · Device-Regler = PHASE / · "
               "Activator = MUTE · Solo = SOLO · Rec-Arm = REC · Clip Stop = Stutter (halten) · "
               "Track Select = Spur aus gewähltem Preset laden · Clip-Raster Reihe 1–4 = Viertel 1–4, Reihe 5 = ganzer Loop · "
               "Scene 1/2 = Preset wählen, 3 = LOAD ALL, 4 = Drum-Würfel, 5 = Drums laden · Stop All = ALL MUTE · "
               "Play · Record = Mitschnitt · Tap · Master · Crossfader = FRICTION · Tempo-Regler");
}

//==============================================================================
Apc40Feedback::Apc40Feedback (Engine& e) : engine (e) {}

Apc40Feedback::~Apc40Feedback()
{
    stopTimer();
    if (out != nullptr)
    {
        allOff();
        // back to generic mode so the controller behaves normally for other software
        const juce::uint8 generic[] = { 0xF0, 0x47, 0x7F, (juce::uint8) (model == Apc40::Model::Mk2 ? 0x29 : 0x73),
                                        0x60, 0x00, 0x04, 0x40, 0x01, 0x00, 0x00, 0xF7 };
        out->sendMessageNow (juce::MidiMessage (generic, (int) sizeof (generic)));
    }
}

void Apc40Feedback::setEnabled (bool on, Apc40::Model m, bool flipGrid)
{
    if (! on && out != nullptr)
        allOff();
    enabled = on;
    model = m;
    flip = flipGrid;
    out.reset();
    sent.clear();
    reconnectCountdown = 0;
    if (on)
        startTimerHz (25);
    else
        stopTimer();
}

void Apc40Feedback::connect()
{
    for (auto& d : juce::MidiOutput::getAvailableDevices())
    {
        bool mk2 = false;
        if (isApcName (d.name, mk2) && (mk2 == (model == Apc40::Model::Mk2)))
        {
            out = juce::MidiOutput::openDevice (d.identifier);
            if (out == nullptr)
                return;
            outId = d.identifier;
            // Introduction message: Mode 2 = Alternate Ableton Live (momentary buttons, host-driven LEDs)
            const juce::uint8 sysex[] = { 0xF0, 0x47, 0x7F, (juce::uint8) (mk2 ? 0x29 : 0x73), 0x60, 0x00, 0x04, 0x42, 0x01, 0x00, 0x00, 0xF7 };
            out->sendMessageNow (juce::MidiMessage (sysex, (int) sizeof (sysex)));
            sent.clear();
            if (engine.onStatus)
                engine.onStatus (juce::String (mk2 ? "APC40 mkII" : "APC40") + U8 (" verbunden – LEDs aktiv"));
            return;
        }
    }
}

void Apc40Feedback::send (int channel, int note, int velocity)
{
    const int key = (channel << 8) | note;
    if (auto it = sent.find (key); it != sent.end() && it->second == velocity)
        return;
    sent[key] = velocity;
    if (out != nullptr)
        out->sendMessageNow (velocity > 0 ? juce::MidiMessage::noteOn (channel, note, (juce::uint8) velocity)
                                          : juce::MidiMessage::noteOff (channel, note));
}

void Apc40Feedback::allOff()
{
    for (auto& [key, vel] : sent)
        if (vel != 0 && out != nullptr)
            out->sendMessageNow (juce::MidiMessage::noteOff (key >> 8, key & 0xff));
    sent.clear();
}

void Apc40Feedback::timerCallback()
{
    if (! enabled)
        return;
    if (out == nullptr)
    {
        // (re)connect every 2 s – the controller can be plugged in at any time
        if (--reconnectCountdown <= 0)
        {
            reconnectCountdown = 50;
            connect();
        }
        if (out == nullptr)
            return;
    }
    else if (--reconnectCountdown <= 0)
    {
        reconnectCountdown = 50;
        bool present = false;
        for (auto& d : juce::MidiOutput::getAvailableDevices())
            present = present || d.identifier == outId;
        if (! present)
        {
            out.reset();
            sent.clear();
            return;
        }
    }

    const bool mk2 = model == Apc40::Model::Mk2;
    // colours: APC40 grid 1 = green, 3 = red, 5 = yellow; mkII palette 9 = orange, 3 = white
    const int colSel = mk2 ? 9 : 5, colPlay = mk2 ? 3 : 1;
    auto& p = engine.params;
    const int picked = engine.getPickedScene();
    const bool otherPicked = picked >= 0 && picked != engine.scenes.current;

    for (int t = 0; t < 8; ++t)
    {
        auto& c = engine.getChannel (t);
        const int midiCh = t + 1;
        const bool hasLoop = engine.getLoop (t) != nullptr;
        send (midiCh, activator, ! c.p.mute->on() ? 1 : 0);  // lit = channel plays (as in Live)
        send (midiCh, solo, c.p.solo->on() ? 1 : 0);
        send (midiCh, recArm, c.recState.load() != LoopChannel::Idle ? 1 : 0);
        send (midiCh, clipStop, c.p.stut->on() ? 1 : 0);
        send (midiCh, trackSelect, otherPicked ? 1 : 0);  // lit = pressing loads from another preset

        // grid: selected quarters orange/yellow, the quarter that plays white/green
        const float sA = c.p.selA->get(), sB = c.p.selB->get();
        const float pos = c.playPosition.load();
        for (int r = 0; r < 5; ++r)
        {
            int v = 0;
            if (hasLoop)
            {
                if (r < 4)
                {
                    const float qa = r / 4.0f, qb = (r + 1) / 4.0f;
                    const bool selected = sA < qb - 1.0e-3f && sB > qa + 1.0e-3f;
                    const bool playing = pos >= qa && pos < qb && p["play"].on();
                    v = playing && selected ? colPlay : (selected ? colSel : 0);
                }
                else
                {
                    v = (sA <= 1.0e-3f && sB >= 0.999f) ? colSel : 0;
                }
            }
            if (mk2)
                send (1, gridNoteMk2 (r, t, flip), v);
            else
                send (midiCh, clipRow1Mk1 + r, v);
        }
    }
    send (1, playBtn, p["play"].on() ? 1 : 0);
    send (1, recordBtn, p["recOut"].on() ? 1 : 0);
    // scene buttons: 1/2 always dim as "select", 3 (LOAD ALL) lights when another preset waits
    const int sceneOn = mk2 ? 21 : 1, sceneWait = mk2 ? 9 : 5;
    send (1, sceneLaunch1 + 0, sceneOn);
    send (1, sceneLaunch1 + 1, sceneOn);
    send (1, sceneLaunch1 + 2, otherPicked ? sceneWait : 0);
}

} // namespace lr
