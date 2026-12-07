#pragma once
#include "Classic.h"

namespace lr
{
/** Window content of the master bus compressor (opens with the COMP button).
    Classic stepped controls (RATIO / ATTACK / RELEASE incl. AUTO) like the famous VCA bus
    compressors, plus transfer curve, live input dot, gain-reduction meter and history. */
class CompressorPanel : public juce::Component, private juce::Timer
{
public:
    explicit CompressorPanel (BindingHub& hub);
    ~CompressorPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    static void open (BindingHub& hub);

private:
    void timerCallback() override;
    void paintCurve (juce::Graphics&, juce::Rectangle<float>);
    void paintHistory (juce::Graphics&, juce::Rectangle<float>);
    void paintGrMeter (juce::Graphics&, juce::Rectangle<float>);
    BusCompressor::Settings currentSettings() const;
    void preset (float thr, int ratio, int att, int rel, float knee, float makeup, float mix, int hpf);

    BindingHub& hub;
    MaxButton power;
    MaxSlider thr, knee, makeup, mix;
    NumBox thrBox, kneeBox, makeupBox, mixBox;
    ChoiceGrid ratio, attack, release, hpf;
    PlainButton glue { "GLUE" }, punch { "PUNCH" }, live { "LIVE SAFE" }, parallel { "PARALLEL" };

    juce::Rectangle<int> curveArea, historyArea, grArea;
    float shownGr = 0.0f, shownIn = -120.0f, grPeak = 0.0f;
    int grPeakHold = 0;
};

} // namespace lr
