#pragma once
#include "Classic.h"

namespace lr
{
/** Window of the master limiter (opens with the LIMITER button): GAIN / CEILING / RELEASE /
    LOOKAHEAD / LINK, level + gain-reduction history, GR and true-peak meters, loudness (LUFS). */
class LimiterPanel : public juce::Component, private juce::Timer
{
public:
    explicit LimiterPanel (BindingHub& hub);
    ~LimiterPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    static void open (BindingHub& hub);

private:
    void timerCallback() override;
    void paintHistory (juce::Graphics&, juce::Rectangle<float>);
    void paintMeter (juce::Graphics&, juce::Rectangle<float>, float value, float range, bool fromTop, const juce::String& label);
    void paintLoudness (juce::Graphics&, juce::Rectangle<float>);
    void preset (float gain, float ceil, int rel, int look, float link);

    BindingHub& hub;
    MaxButton power;
    MaxSlider gain, ceiling, link;
    NumBox gainBox, ceilBox, linkBox;
    ChoiceGrid release, look;
    PlainButton safe { "LIVE SAFE" }, loud { "LOUD" }, clean { "TRANSPARENT" }, resetPeak { "Peak-Reset" };

    juce::Rectangle<int> historyArea, grArea, tpArea, loudArea;
    float shownGr = 0.0f, shownTp = -120.0f, shownM = -70.0f, shownS = -70.0f, shownMax = -120.0f;
};

} // namespace lr
