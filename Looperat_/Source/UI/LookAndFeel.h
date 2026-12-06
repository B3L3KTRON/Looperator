#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace lr
{
/** "KEEP IT BROWN!" – dark brown stage theme with orange accents. */
namespace Colours
{
    const juce::Colour bg       { 0xff15100c };
    const juce::Colour panel    { 0xff1f1813 };
    const juce::Colour panel2   { 0xff2a2019 };
    const juce::Colour line     { 0xff3d2f25 };
    const juce::Colour text     { 0xffeadfce };
    const juce::Colour dim      { 0xff9c8b78 };
    const juce::Colour accent   { 0xffff6a1a };
    const juce::Colour amber    { 0xfff2b544 };
    const juce::Colour rec      { 0xffff3b30 };
    const juce::Colour green    { 0xff7bd88f };
    const juce::Colour blue     { 0xff6cc4ff };
}

class LooperatLookAndFeel : public juce::LookAndFeel_V4
{
public:
    LooperatLookAndFeel();

    static juce::Font uiFont (float h, bool bold = false);
    static juce::Font monoFont (float h);

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return uiFont (12.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return uiFont (juce::jmin (13.0f, h * 0.55f), true); }
    juce::Font getPopupMenuFont() override { return uiFont (14.0f); }
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
};

} // namespace lr
