#pragma once
#include "Widgets.h"

/*  Widgets in the style of the original !DSCHIHAD 3.x patch (Max 4 / Mac OS X 10.4 era):
    taupe background, light grey modules, white number boxes with ▸, umenus with ⬍,
    red/yellow waveforms, LED meters, yellow frame on the selected channel. */

namespace lr
{
namespace MaxColours
{
    const juce::Colour bg        { 0xff8f8a7c };
    const juce::Colour module    { 0xffc6c2b7 };
    const juce::Colour moduleSel { 0xffe9a23b }; // selected channel: orange as in the original
    const juce::Colour edge      { 0xff5d594f };
    const juce::Colour box       { 0xfff7f7f2 };
    const juce::Colour boxEdge   { 0xff3a3a36 };
    const juce::Colour text      { 0xff141412 };
    const juce::Colour hot       { 0xffc8452a };
    const juce::Colour hotWave   { 0xfff2d24a };
    const juce::Colour cold      { 0xff5b4f3e };
    const juce::Colour coldWave  { 0xfff2f0ea };
    const juce::Colour beige     { 0xffeadcbf };
    const juce::Colour beigeLine { 0xffc9b994 };
    const juce::Colour drumBg    { 0xff574b39 };
    const juce::Colour lane[4]   { juce::Colour (0xfff2d24a), juce::Colour (0xffe8933a), juce::Colour (0xffd5e05a), juce::Colour (0xff6fb8e8) };
    const juce::Colour ledGreen  { 0xff59c24a };
    const juce::Colour ledYellow { 0xfff2d24a };
    const juce::Colour ledRed    { 0xffd9352b };
    const juce::Colour recRed    { 0xffd8241c };
}

juce::Font maxFont (float h = 10.5f, bool bold = false);
void maxLabel (juce::Graphics&, juce::Rectangle<int>, const juce::String&, juce::Justification = juce::Justification::centredLeft,
               float h = 10.0f);

//==============================================================================
/** Max number box: drag up/down, double-click to type, right-click for MIDI/OSC. */
class NumBox : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    NumBox (BindingHub& h, Param& p, bool readOnly = false);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void refresh() override;
    void repaintBound() override { repaint(); }

    std::function<juce::String (float)> format;      // optional custom display
    float displayScale = 1.0f;                       // e.g. 100 for 0..1 -> 0..100

private:
    juce::String text() const;
    float startValue = 0.0f, shown = -9999.0f;
    bool readOnly;
    std::unique_ptr<juce::TextEditor> editor;
};

/** Read-only number box with a custom value source (loop length, current step …). */
class InfoBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<juce::String()> source;
    void paint (juce::Graphics&) override;
    void tick();
private:
    juce::String shown;
};

/** Max umenu bound to a Choice param. */
class UMenu : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    UMenu (BindingHub& h, Param& p);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void refresh() override;
    void repaintBound() override { repaint(); }
private:
    int shown = -1;
};

/** Free umenu (text + popup supplied by owner). */
class FreeMenu : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<juce::String()> getText;
    std::function<void (juce::PopupMenu&)> fillMenu;
    std::function<void (int)> onPick;
    std::function<void (const juce::MouseEvent&)> onRightClick;
    bool hot = false;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void tick() { auto t = getText ? getText() : juce::String(); if (t != shown) { shown = t; repaint(); } }
private:
    juce::String shown;
};

/** Grey Max button / toggle ("grid", "sync", "open", "LOAD ALL"). */
class MaxButton : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    MaxButton (BindingHub& h, Param& p, const juce::String& text, bool dark = false);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void refresh() override;
    void repaintBound() override { repaint(); }
    juce::String label;
private:
    bool dark, shownOn = false, pressed = false;
};

/** Plain clickable Max-style button (no parameter). */
class PlainButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    PlainButton (const juce::String& t, bool dark = false) : label (t), dark (dark) {}
    std::function<void()> onClick;
    bool toggled = false;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { pressed = true; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { pressed = false; repaint(); if (getLocalBounds().contains (e.getPosition()) && onClick) onClick(); }
    juce::String label;
private:
    bool dark, pressed = false;
};

/** Round button (○ / ●) – record arm, toggles. */
class RoundButton : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    RoundButton (BindingHub& h, Param& p, juce::Colour onColour = MaxColours::text);
    std::function<bool()> isLit;   // optional override (e.g. recording state)
    std::function<bool()> isBlink;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void refresh() override;
    void repaintBound() override { repaint(); }
private:
    juce::Colour onColour;
    int shownState = -1;
};

/** Small square icon toggles of the Dschihad strips. */
class IconButton : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    enum Icon { Star, Move, Hand, Pencil, Cross, Reverse, Box, Power, Letter, Dice };
    IconButton (BindingHub& h, Param& p, Icon icon, const juce::String& letter = {});
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void refresh() override;
    void repaintBound() override { repaint(); }
    static void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour, const juce::String& letter = {});
private:
    Icon icon;
    juce::String letter;
    bool shownOn = false, pressed = false;
};

/** Icon button without parameter. */
class PlainIcon : public juce::Component, public juce::SettableTooltipClient
{
public:
    PlainIcon (IconButton::Icon i) : icon (i) {}
    std::function<void()> onClick;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent& e) override { if (getLocalBounds().contains (e.getPosition()) && onClick) onClick(); }
private:
    IconButton::Icon icon;
};

/** Max 4 slider (white trough, dark thumb). Vertical or horizontal. */
class MaxSlider : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    MaxSlider (BindingHub& h, Param& p, bool vertical);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void refresh() override;
    void repaintBound() override { repaint(); }
    /** Max-4 "PHASE /" look: black bar up to the thumb, value printed at the right */
    void setValueReadout (bool b) { readout = b; repaint(); }
private:
    void setFrom (juce::Point<float>);
    bool vertical, readout = false;
    float shown = -1.0f;
};

/** One band of the DJ kill EQ: drag = gain (-inf … 0 … +6 dB), click = KILL on/off,
    double-click = 0 dB. Learn mode: click learns the gain, Shift+click learns the kill button. */
class EqKill : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    EqKill (BindingHub& h, Param& gain, Param& kill, const juce::String& label);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void refresh() override;
    void repaintBound() override { repaint(); }
private:
    Param& kill;
    juce::String label;
    float startValue = 0.5f, shownGain = -1.0f;
    bool dragged = false, shownKill = false, learnClick = false;
};

/** Segmented LED meter (green/yellow/red) with peak hold. */
class LedMeter : public juce::Component
{
public:
    LedMeter (std::atomic<float>* src, bool vertical = true) : source (src), vertical (vertical) {}
    void paint (juce::Graphics&) override;
    void tick();
private:
    std::atomic<float>* source;
    bool vertical;
    float level = 0.0f, peak = 0.0f;
    int peakAge = 0;
};

/** Grid of small value buttons (delay times "0.25 0.5 0.75 …") bound to a Choice param. */
class ChoiceGrid : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    ChoiceGrid (BindingHub& h, Param& p, int columns);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void refresh() override;
    void repaintBound() override { repaint(); }
private:
    int cols, shown = -1;
};

} // namespace lr
