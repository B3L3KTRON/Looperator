#include "ControllerWizard.h"

namespace lr
{
std::vector<ControllerWizard::Step> ControllerWizard::uc33Layout()
{
    std::vector<Step> s;
    const auto ch = [] (int i, const char* p) { return "ch" + juce::String (i + 1) + "." + p; };

    // 9 faders F1–F9
    for (int i = 0; i < 8; ++i)
        s.push_back ({ Kind::Fader, i, "Fader F" + juce::String (i + 1), ch (i, "vol"), U8 ("Lautstärke Kanal ") + juce::String (i + 1) });
    s.push_back ({ Kind::Fader, 8, "Fader F9", "friction", U8 ("FRICTION (Bandbremse) – unten = aus") });

    // 24 knobs C10–C33 in three rows of eight
    for (int i = 0; i < 8; ++i)
        s.push_back ({ Kind::Knob, i, "Regler C" + juce::String (10 + i), ch (i, "fltX"), "Filter (Cutoff) Kanal " + juce::String (i + 1) });
    for (int i = 0; i < 8; ++i)
        s.push_back ({ Kind::Knob, 8 + i, "Regler C" + juce::String (18 + i), ch (i, "phDiv"), "PHASE / (Loop verkleinern) Kanal " + juce::String (i + 1) });
    for (int i = 0; i < 8; ++i)
        s.push_back ({ Kind::Knob, 16 + i, "Regler C" + juce::String (26 + i), ch (i, "sendA"), "Random-Delay-Send Kanal " + juce::String (i + 1) });

    // 14 buttons B34–B47
    for (int i = 0; i < 8; ++i)
        s.push_back ({ Kind::Button, i, "Taste B" + juce::String (34 + i), ch (i, "mute"), "MUTE Kanal " + juce::String (i + 1) });
    const char* extra[][2] = { { "play", "PLAY / STOP" },
                               { "panic", "PANIK" },
                               { "scene.prev", "Vorige Szene" },
                               { "scene.next", "Nächste Szene" },
                               { "rdl.freeze", "Random Delay FREEZE" },
                               { "muteAll", "ALL MUTE" } };
    for (int i = 0; i < 6; ++i)
        s.push_back ({ Kind::Button, 8 + i, "Taste B" + juce::String (42 + i), extra[i][0], juce::String (juce::CharPointer_UTF8 (extra[i][1])) });
    return s;
}

ControllerWizard::ControllerWizard (Engine& e) : engine (e), steps (uc33Layout())
{
    done.assign (steps.size(), false);
    for (auto* b : { &startBtn, &skipBtn, &backBtn, &closeBtn })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }
    addAndMakeVisible (clearFirst);
    clearFirst.setToggleState (true, juce::dontSendNotification);
    startBtn.setColour (juce::TextButton::buttonColourId, Colours::accent.darker (0.3f));

    startBtn.onClick = [this] { start(); };
    skipBtn.onClick = [this] { goTo (current + 1); };
    backBtn.onClick = [this] { goTo (juce::jmax (0, current - 1)); };
    closeBtn.onClick = [this]
    {
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            dw->exitModalState (0), dw->setVisible (false);
        engine.midiMap.cancelLearn();
    };
    skipBtn.setVisible (false);
    backBtn.setVisible (false);
    startTimerHz (20);
}

ControllerWizard::~ControllerWizard()
{
    engine.midiMap.cancelLearn();
    engine.saveSettings();
}

bool ControllerWizard::uc33Connected() const
{
    for (auto& d : juce::MidiInput::getAvailableDevices())
    {
        auto n = d.name.toUpperCase().removeCharacters (" -");
        if (n.contains ("UC33"))
            return engine.deviceManager.isMidiInputDeviceEnabled (d.identifier);
    }
    return false;
}

void ControllerWizard::start()
{
    if (clearFirst.getToggleState())
        engine.midiMap.clear();
    // make sure every MIDI input is listening
    for (auto& d : juce::MidiInput::getAvailableDevices())
        engine.deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
    learnedCount = 0;
    std::fill (done.begin(), done.end(), false);
    startBtn.setVisible (false);
    clearFirst.setVisible (false);
    skipBtn.setVisible (true);
    backBtn.setVisible (true);
    goTo (0);
}

void ControllerWizard::goTo (int index)
{
    observeUntil = 0.0;
    note.clear();
    current = index;
    if (current >= (int) steps.size())
        return finish();
    if (auto* p = engine.params.find (steps[(size_t) current].paramId))
    {
        engine.midiMap.startLearn (p);
        learnedAtCounter = engine.midiMap.learnCounter.load();
    }
    repaint();
}

void ControllerWizard::finish()
{
    engine.midiMap.cancelLearn();
    current = (int) steps.size();
    auto f = SceneStore::baseDir().getChildFile ("Controller-UC-33.json");
    engine.midiMap.saveTo (f);
    engine.saveSettings();
    skipBtn.setVisible (false);
    backBtn.setVisible (false);
    if (engine.onStatus)
        engine.onStatus ("UC-33 eingerichtet: " + juce::String (learnedCount) + " Elemente belegt");
    repaint();
}

void ControllerWizard::timerCallback()
{
    if (current < 0 || current >= (int) steps.size())
    {
        if (current < 0)
            repaint(); // live "UC-33 gefunden" indicator
        return;
    }

    const auto& step = steps[(size_t) current];
    auto& mm = engine.midiMap;

    if (observeUntil > 0.0)
    {
        // button learned – wait a moment to see whether it sends press AND release
        if (juce::Time::getMillisecondCounterHiRes() >= observeUntil)
        {
            const bool momentary = mm.lastLearnedWasNote() || (mm.lastLearnedSentHigh() && mm.lastLearnedSentLow());
            mm.setAbsolute (engine.params.find (step.paramId), ! momentary);
            goTo (current + 1);
        }
        return;
    }

    if (mm.learnCounter.load() != learnedAtCounter)
    {
        learnedAtCounter = mm.learnCounter.load();
        if (! done[(size_t) current])
            ++learnedCount;
        done[(size_t) current] = true;

        if (auto* replaced = mm.lastReplaced.load())
        {
            // the same physical control was already used for an earlier step
            for (size_t i = 0; i < steps.size(); ++i)
                if (steps[i].paramId == replaced->id && done[i])
                {
                    done[i] = false;
                    --learnedCount;
                    if (engine.onStatus)
                        engine.onStatus (U8 ("Achtung: ") + step.control + U8 (" sendet dasselbe wie ") + steps[i].control
                                         + U8 (" – dort neu lernen oder ein anderes UC-33-Preset wählen"));
                }
        }

        if (step.kind == Kind::Button)
        {
            observeUntil = juce::Time::getMillisecondCounterHiRes() + 1200.0;
            note = U8 ("Erkannt! Taste kurz loslassen …");
            repaint();
        }
        else
            goTo (current + 1);
    }
}

void ControllerWizard::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    auto r = getLocalBounds().reduced (20);

    g.setColour (Colours::accent);
    g.setFont (LooperatLookAndFeel::uiFont (20.0f, true));
    g.drawText ("M-AUDIO UC-33  ->  LOOPERAT", r.removeFromTop (28), juce::Justification::centredLeft);

    const bool connected = uc33Connected();
    g.setFont (LooperatLookAndFeel::uiFont (12.5f, true));
    g.setColour (connected ? Colours::green : Colours::amber);
    g.drawText (connected ? U8 ("UC-33 gefunden ✓") : U8 ("Kein UC-33 als MIDI-Eingang gefunden – USB prüfen (oder per MIDI-Interface anschließen)"),
                r.removeFromTop (20), juce::Justification::centredLeft);
    r.removeFromTop (8);

    auto schematic = r.removeFromTop (250).toFloat();
    paintSchematic (g, schematic);
    r.removeFromTop (14);

    auto text = r.removeFromTop (110);
    if (current < 0)
    {
        g.setColour (Colours::text);
        g.setFont (LooperatLookAndFeel::uiFont (14.0f));
        g.drawFittedText (U8 ("Der Assistent geht alle 9 Fader, 24 Regler und 14 Tasten der Reihe nach durch. "
                             "Bewege jeweils das orange markierte Element am UC-33. Welches UC-33-Preset aktiv ist, ist egal – "
                             "wichtig ist nur, dass jedes Element etwas anderes sendet (sonst warnt der Assistent).\n"
                             "Belegung: F1–F8 Lautstärke, F9 Friction · Reihe 1 Filter · Reihe 2 PHASE / · Reihe 3 Random-Delay-Send · "
                             "Tasten: Mute 1–8, Play, PANIK, Szene ←/→, Freeze, All Mute. Stutter liegt auf Q W E R T Z U I."),
                          text, juce::Justification::topLeft, 6);
    }
    else if (current < (int) steps.size())
    {
        const auto& s = steps[(size_t) current];
        g.setColour (Colours::dim);
        g.setFont (LooperatLookAndFeel::uiFont (13.0f, true));
        g.drawText ("Schritt " + juce::String (current + 1) + " von " + juce::String ((int) steps.size()), text.removeFromTop (20),
                    juce::Justification::centredLeft);
        g.setColour (Colours::text);
        g.setFont (LooperatLookAndFeel::uiFont (24.0f, true));
        auto verb = s.kind == Kind::Button ? U8 ("Drücke ") : U8 ("Bewege ");
        g.drawText (verb + s.control, text.removeFromTop (34), juce::Justification::centredLeft);
        g.setColour (Colours::accent);
        g.setFont (LooperatLookAndFeel::uiFont (17.0f, true));
        g.drawText (U8 ("→ ") + s.function, text.removeFromTop (26), juce::Justification::centredLeft);
        g.setColour (Colours::amber);
        g.setFont (LooperatLookAndFeel::uiFont (13.0f));
        g.drawText (note, text, juce::Justification::topLeft);
    }
    else
    {
        g.setColour (Colours::green);
        g.setFont (LooperatLookAndFeel::uiFont (22.0f, true));
        g.drawText ("Fertig!", text.removeFromTop (32), juce::Justification::centredLeft);
        g.setColour (Colours::text);
        g.setFont (LooperatLookAndFeel::uiFont (14.0f));
        g.drawFittedText (juce::String (learnedCount) + " von " + juce::String ((int) steps.size())
                              + U8 (" Elementen belegt. Die Belegung ist aktiv und zusätzlich gesichert unter\n~/Music/Looperat/Controller-UC-33.json "
                                   "(SETUP → Mapping importieren). Einzelne Elemente kannst du jederzeit per LEARN ändern."),
                          text, juce::Justification::topLeft, 4);
    }
}

void ControllerWizard::paintSchematic (juce::Graphics& g, juce::Rectangle<float> area)
{
    g.setColour (Colours::bg);
    g.fillRoundedRectangle (area, 8.0f);
    g.setColour (Colours::line);
    g.drawRoundedRectangle (area, 8.0f, 1.0f);

    auto inner = area.reduced (16.0f, 14.0f);
    auto right = inner.removeFromRight (inner.getWidth() * 0.24f);
    inner.removeFromRight (12.0f);

    auto stateColour = [this] (Kind k, int idx)
    {
        for (size_t i = 0; i < steps.size(); ++i)
            if (steps[i].kind == k && steps[i].index == idx)
            {
                if ((int) i == current)
                    return Colours::accent;
                return done[i] ? Colours::green : Colours::dim.withAlpha (0.5f);
            }
        return Colours::line;
    };

    // 3 rows x 8 knobs
    auto knobs = inner.removeFromTop (inner.getHeight() * 0.48f);
    const float cw = knobs.getWidth() / 9.0f, rh = knobs.getHeight() / 3.0f;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 8; ++col)
        {
            auto c = juce::Point<float> (knobs.getX() + cw * (col + 0.5f), knobs.getY() + rh * (row + 0.5f));
            const float rad = juce::jmin (cw, rh) * 0.32f;
            g.setColour (stateColour (Kind::Knob, row * 8 + col));
            g.fillEllipse (c.x - rad, c.y - rad, rad * 2, rad * 2);
        }
    // 9 faders
    inner.removeFromTop (8.0f);
    for (int f = 0; f < 9; ++f)
    {
        auto x = inner.getX() + cw * (f + 0.5f);
        g.setColour (Colours::line);
        g.fillRoundedRectangle (x - 2.0f, inner.getY(), 4.0f, inner.getHeight() - 14.0f, 2.0f);
        g.setColour (stateColour (Kind::Fader, f));
        g.fillRoundedRectangle (x - 9.0f, inner.getY() + (inner.getHeight() - 14.0f) * 0.55f, 18.0f, 10.0f, 2.0f);
        g.setColour (Colours::dim);
        g.setFont (LooperatLookAndFeel::uiFont (9.5f, true));
        g.drawText ("F" + juce::String (f + 1), juce::Rectangle<float> (x - 12.0f, inner.getBottom() - 12.0f, 24.0f, 12.0f),
                    juce::Justification::centred);
    }
    // 14 buttons (2 columns x 7)
    const float bh = right.getHeight() / 7.0f;
    for (int b = 0; b < 14; ++b)
    {
        auto cell = juce::Rectangle<float> (right.getX() + (b / 7) * right.getWidth() * 0.5f, right.getY() + (b % 7) * bh,
                                            right.getWidth() * 0.5f, bh).reduced (5.0f, 3.0f);
        g.setColour (stateColour (Kind::Button, b));
        g.fillRoundedRectangle (cell, 3.0f);
        g.setColour (Colours::bg);
        g.setFont (LooperatLookAndFeel::uiFont (9.5f, true));
        g.drawText ("B" + juce::String (34 + b), cell, juce::Justification::centred);
    }
    g.setColour (Colours::dim);
    g.setFont (LooperatLookAndFeel::uiFont (9.5f));
    g.drawText (U8 ("Schema (nicht maßstabsgetreu)"), area.reduced (10.0f, 4.0f), juce::Justification::bottomRight);
}

void ControllerWizard::resized()
{
    auto r = getLocalBounds().reduced (20);
    auto bottom = r.removeFromBottom (32);
    closeBtn.setBounds (bottom.removeFromRight (110));
    bottom.removeFromRight (8);
    startBtn.setBounds (bottom.withWidth (180));
    backBtn.setBounds (bottom.removeFromLeft (100));
    bottom.removeFromLeft (8);
    skipBtn.setBounds (bottom.removeFromLeft (130));
    clearFirst.setBounds (r.removeFromBottom (28).withTrimmedBottom (4));
}

} // namespace lr
