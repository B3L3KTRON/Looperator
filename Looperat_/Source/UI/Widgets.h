#pragma once
#include "Engine/Engine.h"
#include "LookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace lr
{
class Bound;

/** Keeps every parameter-bound widget in sync (one timer for all) and handles learn mode. */
class BindingHub : private juce::Timer
{
public:
    explicit BindingHub (Engine& e);
    ~BindingHub() override;

    Engine& engine;
    bool learnMode = false;

    void add (Bound* b)    { widgets.addIfNotAlreadyThere (b); }
    void remove (Bound* b) { widgets.removeAllInstancesOf (b); }
    void setLearnMode (bool on);
    void repaintAll();

    /** Shows the right-click menu (MIDI learn, reset, OSC address). */
    void showParamMenu (Param& p, juce::Component* target);

    /** Returns true if the click was consumed by learn mode. */
    bool handleLearnClick (Param& p);

    std::function<void()> onExtraTick;

private:
    void timerCallback() override;
    juce::Array<Bound*> widgets;
};

/** Base for widgets bound to a parameter. */
class Bound
{
public:
    Bound (BindingHub& h, Param& p) : hub (h), param (p) { hub.add (this); }
    virtual ~Bound() { hub.remove (this); }
    virtual void refresh() = 0;
    virtual void repaintBound() = 0;

    BindingHub& hub;
    Param& param;

protected:
    void paintLearnOutline (juce::Graphics& g, juce::Rectangle<float> r) const;
};

//==============================================================================
class ParamKnob : public juce::Component, public Bound
{
public:
    ParamKnob (BindingHub& h, Param& p, const juce::String& label, juce::Colour colour = Colours::accent);
    void resized() override;
    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void refresh() override;
    void repaintBound() override { repaint(); }
    void setTooltip (const juce::String& t) { slider.setTooltip (t); }

private:
    struct KnobSlider : public juce::Slider
    {
        explicit KnobSlider (ParamKnob& o) : owner (o) {}
        void mouseDown (const juce::MouseEvent& e) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        ParamKnob& owner;
    };
    KnobSlider slider { *this };
    juce::String label;
    bool updating = false;
};

//==============================================================================
class ParamFader : public juce::Component, public Bound
{
public:
    ParamFader (BindingHub& h, Param& p, std::atomic<float>* meterSource);
    void resized() override;
    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void refresh() override;
    void repaintBound() override { repaint(); }

private:
    struct FaderSlider : public juce::Slider
    {
        explicit FaderSlider (ParamFader& o) : owner (o) {}
        void mouseDown (const juce::MouseEvent& e) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        ParamFader& owner;
    };
    FaderSlider slider { *this };
    std::atomic<float>* meter;
    float shownMeter = 0.0f;
    bool updating = false;
};

//==============================================================================
class ParamButton : public juce::TextButton, public Bound
{
public:
    ParamButton (BindingHub& h, Param& p, const juce::String& text, juce::Colour onColour = Colours::accent);
    void refresh() override;
    void repaintBound() override { repaint(); }
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void paintOverChildren (juce::Graphics& g) override;
};

//==============================================================================
/** Row of buttons for a Choice parameter (PhaseDiv, stutter length, filter mode ...). */
class ParamSegment : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    ParamSegment (BindingHub& h, Param& p, const juce::StringArray& labels = {});
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void refresh() override;
    void repaintBound() override { repaint(); }

private:
    juce::StringArray labels;
    int shown = -1;
};

//==============================================================================
class ParamCombo : public juce::ComboBox, public Bound
{
public:
    ParamCombo (BindingHub& h, Param& p);
    void refresh() override;
    void repaintBound() override { repaint(); }
    void mouseDown (const juce::MouseEvent& e) override;
};

//==============================================================================
/** XY filter pad (Dschihad /chN_Filter.x /chN_Filter.y – Lemur-style). */
class XYPad : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    XYPad (BindingHub& h, Param& x, Param& y, Param& mode);
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void refresh() override;
    void repaintBound() override { repaint(); }

private:
    void setFrom (juce::Point<float> p);
    Param& py;
    Param& pmode;
    float sx = -1.0f, sy = -1.0f;
    int smode = -1;
};

//==============================================================================
/** Simple stereo/mono level meter fed from atomics. */
class LevelMeter : public juce::Component
{
public:
    LevelMeter (std::atomic<float>* l, std::atomic<float>* r = nullptr) : left (l), right (r) {}
    void paint (juce::Graphics& g) override;
    void tick();

private:
    std::atomic<float>* left;
    std::atomic<float>* right;
    float sl = 0, sr = 0;
};

/** Small caption text helper */
void drawCaption (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text,
                  juce::Justification j = juce::Justification::centred, juce::Colour c = Colours::dim);

} // namespace lr
