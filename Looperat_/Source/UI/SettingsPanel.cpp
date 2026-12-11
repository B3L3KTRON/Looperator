#include "SettingsPanel.h"
#include "ControllerWizard.h"

namespace lr
{
SettingsPanel::SettingsPanel (Engine& e)
    : engine (e),
      devices (e.deviceManager, 0, 2, 0, 2, true, false, false, false)
{
    addAndMakeVisible (devices);

    outputs = juce::MidiOutput::getAvailableDevices();
    clockOut.addItem (U8 ("– kein MIDI-Clock-Ausgang –"), 1);
    for (int i = 0; i < outputs.size(); ++i)
    {
        clockOut.addItem (outputs[i].name, i + 2);
        if (outputs[i].identifier == engine.getMidiClockOutputId())
            clockOut.setSelectedId (i + 2, juce::dontSendNotification);
    }
    if (clockOut.getSelectedId() == 0)
        clockOut.setSelectedId (1, juce::dontSendNotification);
    clockOut.onChange = [this]
    {
        auto idx = clockOut.getSelectedId() - 2;
        engine.setMidiClockOutput (juce::isPositiveAndBelow (idx, outputs.size()) ? outputs[idx].identifier : juce::String());
    };
    addAndMakeVisible (clockOut);

    oscPort.setText (juce::String (engine.osc.getPort()));
    oscPort.setInputRestrictions (5, "0123456789");
    fbHost.setText (engine.osc.getFeedbackHost());
    fbPort.setText (juce::String (engine.osc.getFeedbackPort()));
    fbPort.setInputRestrictions (5, "0123456789");
    fbEnabled.setToggleState (engine.osc.isFeedbackEnabled(), juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &oscPort, &fbHost, &fbPort, &fbEnabled, &applyOscBtn, &clearMaps, &exportMaps, &importMaps, &openFolder, &uc33, &info })
        addAndMakeVisible (c);

    applyOscBtn.onClick = [this] { applyOsc(); };
    clearMaps.onClick = [this]
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "MIDI-Zuordnungen",
                                            U8 ("Wirklich alle MIDI-Zuordnungen löschen?"), U8 ("Löschen"), "Abbrechen", this,
                                            juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) engine.midiMap.clear(); }));
    };
    exportMaps.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Mapping exportieren", SceneStore::baseDir().getChildFile ("Controller.json"), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) engine.midiMap.saveTo (fc.getResult().withFileExtension ("json")); });
    };
    importMaps.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Mapping importieren", SceneStore::baseDir(), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) engine.midiMap.loadFrom (fc.getResult()); });
    };
    openFolder.onClick = [] { SceneStore::baseDir().startAsProcess(); };
    uc33.setColour (juce::TextButton::buttonColourId, Colours::accent.darker (0.3f));
    uc33.onClick = [this] { openControllerWizard (engine); };

    juce::StringArray ips;
    for (auto& ip : juce::IPAddress::getAllAddresses())
        if (ip != juce::IPAddress::local() && ! ip.isIPv6)
            ips.add (ip.toString());
    info.setText ("OSC-Empfang auf diesem Mac: " + (ips.isEmpty() ? juce::String ("(keine Netzwerkadresse)") : ips.joinIntoString (", "))
                      + " Port " + juce::String (engine.osc.getPort())
                      + U8 ("\nAdressen: /ch1/vol, /ch1/fltX, /ch1/stut … (Werte 0..1). Alte Dschihad-Lemur-Namen wie /ch1_Filter.x, ")
                        + "/Friction.x und /PANIK.x funktionieren auch.\nRechtsklick auf einen Regler zeigt seine OSC-Adresse.",
                  juce::dontSendNotification);
    info.setFont (LooperatLookAndFeel::uiFont (12.0f));
    info.setColour (juce::Label::textColourId, Colours::dim);
    info.setJustificationType (juce::Justification::topLeft);
}

SettingsPanel::~SettingsPanel()
{
    engine.saveSettings();
}

void openControllerWizard (Engine& engine)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new ControllerWizard (engine));
    o.content->setSize (760, 580);
    o.dialogTitle = U8 ("UC-33 einrichten");
    o.dialogBackgroundColour = Colours::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void SettingsPanel::applyOsc()
{
    const int port = juce::jlimit (1024, 65535, oscPort.getText().getIntValue());
    if (! engine.osc.start (port) && engine.onStatus)
        engine.onStatus ("OSC-Port " + juce::String (port) + " ist belegt");
    engine.osc.setFeedbackTarget (fbHost.getText().trim(), juce::jlimit (1, 65535, fbPort.getText().getIntValue()),
                                  fbEnabled.getToggleState());
    engine.saveSettings();
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    drawCaption (g, capClock, U8 ("MIDI-Ausgang (Clock + Drum-Noten)"), juce::Justification::centredLeft, Colours::accent);
    drawCaption (g, capOsc, U8 ("OSC  (Port · Feedback-Host · Feedback-Port)"), juce::Justification::centredLeft, Colours::accent);
}

void SettingsPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    devices.setBounds (r.withHeight (juce::jmax (devices.getHeight(), 200)));
    layoutBelowDevices();
}

void SettingsPanel::layoutBelowDevices()
{
    auto r = getLocalBounds().reduced (16).withTop (devices.getBottom() + 10);
    capClock = r.removeFromTop (18);
    clockOut.setBounds (r.removeFromTop (26).withWidth (320));
    r.removeFromTop (10);
    capOsc = r.removeFromTop (18);
    auto row = r.removeFromTop (26);
    oscPort.setBounds (row.removeFromLeft (70)); row.removeFromLeft (8);
    fbHost.setBounds (row.removeFromLeft (150)); row.removeFromLeft (8);
    fbPort.setBounds (row.removeFromLeft (70)); row.removeFromLeft (8);
    applyOscBtn.setBounds (row.removeFromLeft (130));
    r.removeFromTop (6);
    fbEnabled.setBounds (r.removeFromTop (24));
    r.removeFromTop (6);
    info.setBounds (r.removeFromTop (70));
    r.removeFromTop (6);
    auto b = r.removeFromTop (28);
    clearMaps.setBounds (b.removeFromLeft (220)); b.removeFromLeft (8);
    exportMaps.setBounds (b.removeFromLeft (160)); b.removeFromLeft (8);
    importMaps.setBounds (b.removeFromLeft (160));
    r.removeFromTop (8);
    auto b2 = r.removeFromTop (28);
    openFolder.setBounds (b2.removeFromLeft (220)); b2.removeFromLeft (8);
    uc33.setBounds (b2.removeFromLeft (200));
    repaint();
}

} // namespace lr
