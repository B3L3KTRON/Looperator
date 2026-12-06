#pragma once
#include "Widgets.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace lr
{
/** Opens the M-Audio UC-33 setup assistant. */
void openControllerWizard (Engine& engine);

/** Audio/MIDI devices, MIDI clock out, OSC, mappings. */
class SettingsPanel : public juce::Component
{
public:
    explicit SettingsPanel (Engine& e);
    ~SettingsPanel() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    void childBoundsChanged (juce::Component* c) override { if (c == &devices) layoutBelowDevices(); }

private:
    void layoutBelowDevices();
    juce::Rectangle<int> capClock, capOsc;
    void applyOsc();
    Engine& engine;
    juce::AudioDeviceSelectorComponent devices;
    juce::ComboBox clockOut;
    juce::Array<juce::MidiDeviceInfo> outputs;
    juce::TextEditor oscPort, fbHost, fbPort;
    juce::ToggleButton fbEnabled { "Feedback an Controller senden (Lemur / TouchOSC)" };
    juce::TextButton applyOscBtn { U8 ("OSC übernehmen") }, clearMaps { U8 ("Alle MIDI-Zuordnungen löschen") },
                     exportMaps { U8 ("Mapping exportieren …") }, importMaps { U8 ("Mapping importieren …") },
                     openFolder { U8 ("Looperat-Ordner öffnen") }, uc33 { U8 ("UC-33 einrichten …") };
    juce::Label info;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace lr
