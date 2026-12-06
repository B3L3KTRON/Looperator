#pragma once
#include "Widgets.h"

namespace lr
{
/** Guided setup for the M-Audio UC-33 / UC-33e: walks through every fader, knob and
    button and learns it. Works with any UC-33 preset because the actual messages are learned. */
class ControllerWizard : public juce::Component, private juce::Timer
{
public:
    explicit ControllerWizard (Engine& e);
    ~ControllerWizard() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    enum class Kind { Fader, Knob, Button };
    struct Step
    {
        Kind kind;
        int index;            // 0-based position within its group (fader 0..8, knob 0..23, button 0..13)
        juce::String control; // "Fader F1", "Regler C10", "Taste B34"
        juce::String paramId;
        juce::String function;
    };

    static std::vector<Step> uc33Layout();

private:
    void timerCallback() override;
    void start();
    void goTo (int index);
    void finish();
    void paintSchematic (juce::Graphics&, juce::Rectangle<float> area);
    bool uc33Connected() const;

    Engine& engine;
    std::vector<Step> steps;
    int current = -1;           // -1 = intro, steps.size() = done
    int learnedAtCounter = 0;
    double observeUntil = 0.0;  // button behaviour detection
    int learnedCount = 0;
    juce::String note;          // warnings for the current step

    juce::TextButton startBtn { "Assistent starten" }, skipBtn { U8 ("Überspringen") }, backBtn { U8 ("Zurück") },
                     closeBtn { U8 ("Schließen") };
    juce::ToggleButton clearFirst { U8 ("Bisherige MIDI-Zuordnungen vorher löschen") };
    std::vector<bool> done;
};

} // namespace lr
