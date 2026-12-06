#include "Widgets.h"

namespace lr
{
void drawCaption (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text, juce::Justification j, juce::Colour c)
{
    g.setColour (c);
    g.setFont (LooperatLookAndFeel::uiFont (10.5f, true));
    g.drawFittedText (text.toUpperCase(), r, j, 1, 0.8f);
}

//==============================================================================
BindingHub::BindingHub (Engine& e) : engine (e)
{
    startTimerHz (30);
}

BindingHub::~BindingHub()
{
    stopTimer();
}

void BindingHub::timerCallback()
{
    for (auto* w : widgets)
        w->refresh();
    if (onExtraTick)
        onExtraTick();
}

void BindingHub::setLearnMode (bool on)
{
    learnMode = on;
    if (! on)
        engine.midiMap.cancelLearn();
    repaintAll();
}

void BindingHub::repaintAll()
{
    for (auto* w : widgets)
        w->repaintBound();
}

bool BindingHub::handleLearnClick (Param& p)
{
    if (! learnMode)
        return false;
    engine.midiMap.startLearn (&p);
    if (engine.onStatus)
        engine.onStatus ("MIDI Learn: \"" + p.name + U8 ("\" – jetzt Regler/Taste am Controller bewegen"));
    repaintAll();
    return true;
}

void BindingHub::showParamMenu (Param& p, juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader (p.name);
    m.addItem (1, "MIDI Learn");
    auto desc = engine.midiMap.describeMappingFor (&p);
    m.addItem (2, "MIDI-Zuordnung entfernen" + (desc.isNotEmpty() ? " (" + desc + ")" : juce::String()), desc.isNotEmpty());
    if (p.kind != ParamKind::Action && p.kind != ParamKind::Momentary)
        m.addItem (3, U8 ("Auf Standard zurücksetzen"));
    m.addSeparator();
    m.addItem (4, "OSC-Adresse kopieren: /" + p.id.replace (".", "/"));

    auto& reg = engine.params;
    auto* mm = &engine.midiMap;
    auto* self = this;
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&p, &reg, mm, self] (int r)
    {
        if (r == 1)
        {
            mm->startLearn (&p);
            if (self->engine.onStatus)
                self->engine.onStatus ("MIDI Learn: \"" + p.name + U8 ("\" – jetzt Controller bewegen"));
            self->repaintAll();
        }
        else if (r == 2) mm->removeMappingsFor (&p);
        else if (r == 3) reg.set (p, p.def);
        else if (r == 4) juce::SystemClipboard::copyTextToClipboard ("/" + p.id.replace (".", "/"));
    });
}

void Bound::paintLearnOutline (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const bool isTarget = hub.engine.midiMap.getLearnTarget() == &param;
    if (! hub.learnMode && ! isTarget)
        return;
    const bool mapped = hub.engine.midiMap.describeMappingFor (&param).isNotEmpty();
    g.setColour (isTarget ? Colours::amber : (mapped ? Colours::green : Colours::blue.withAlpha (0.6f)));
    g.drawRoundedRectangle (r.reduced (1.0f), 4.0f, isTarget ? 2.5f : 1.5f);
}

//==============================================================================
ParamKnob::ParamKnob (BindingHub& h, Param& p, const juce::String& l, juce::Colour colour)
    : Bound (h, p), label (l)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange (p.min, p.max, p.kind == ParamKind::Choice ? 1.0 : 0.0);
    slider.setDoubleClickReturnValue (false, p.def);
    slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
    slider.setMouseDragSensitivity (180);
    slider.setValue (p.get(), juce::dontSendNotification);
    slider.onValueChange = [this]
    {
        if (! updating)
            hub.engine.params.set (param, (float) slider.getValue());
    };
    slider.setTooltip (p.name);
    addAndMakeVisible (slider);
}

void ParamKnob::KnobSlider::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return owner.hub.showParamMenu (owner.param, this);
    if (owner.hub.handleLearnClick (owner.param))
        return;
    juce::Slider::mouseDown (e);
}

void ParamKnob::KnobSlider::mouseDoubleClick (const juce::MouseEvent&)
{
    owner.hub.engine.params.set (owner.param, owner.param.def);
}

void ParamKnob::resized()
{
    slider.setBounds (getLocalBounds().withTrimmedBottom (13));
}

void ParamKnob::paint (juce::Graphics& g)
{
    drawCaption (g, getLocalBounds().removeFromBottom (13), label);
}

void ParamKnob::paintOverChildren (juce::Graphics& g)
{
    paintLearnOutline (g, getLocalBounds().toFloat());
}

void ParamKnob::refresh()
{
    if (slider.isMouseButtonDown())
        return;
    const auto v = (double) param.get();
    if (std::abs (slider.getValue() - v) > 1.0e-6)
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        slider.setValue (v, juce::dontSendNotification);
    }
}

//==============================================================================
ParamFader::ParamFader (BindingHub& h, Param& p, std::atomic<float>* m) : Bound (h, p), meter (m)
{
    slider.setSliderStyle (juce::Slider::LinearVertical);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange (p.min, p.max);
    slider.setColour (juce::Slider::trackColourId, Colours::accent.withAlpha (0.65f));
    slider.setValue (p.get(), juce::dontSendNotification);
    slider.onValueChange = [this]
    {
        if (! updating)
            hub.engine.params.set (param, (float) slider.getValue());
    };
    addAndMakeVisible (slider);
}

void ParamFader::FaderSlider::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return owner.hub.showParamMenu (owner.param, this);
    if (owner.hub.handleLearnClick (owner.param))
        return;
    juce::Slider::mouseDown (e);
}

void ParamFader::FaderSlider::mouseDoubleClick (const juce::MouseEvent&)
{
    owner.hub.engine.params.set (owner.param, owner.param.def);
}

void ParamFader::resized()
{
    auto r = getLocalBounds();
    r.removeFromRight (10);
    slider.setBounds (r);
}

void ParamFader::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().removeFromRight (7).reduced (0, 7).toFloat();
    g.setColour (Colours::bg);
    g.fillRoundedRectangle (r, 2.0f);
    auto lvl = juce::jlimit (0.0f, 1.0f, juce::Decibels::gainToDecibels (shownMeter, -60.0f) / 60.0f + 1.0f);
    auto filled = r.withTop (r.getBottom() - r.getHeight() * lvl);
    g.setGradientFill (juce::ColourGradient (Colours::rec, r.getX(), r.getY(), Colours::green, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (filled, 2.0f);
}

void ParamFader::paintOverChildren (juce::Graphics& g)
{
    paintLearnOutline (g, getLocalBounds().toFloat());
}

void ParamFader::refresh()
{
    if (meter != nullptr)
    {
        auto m = meter->load();
        if (std::abs (m - shownMeter) > 0.001f)
        {
            shownMeter = m;
            repaint (getLocalBounds().removeFromRight (10));
        }
    }
    if (slider.isMouseButtonDown())
        return;
    const auto v = (double) param.get();
    if (std::abs (slider.getValue() - v) > 1.0e-6)
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        slider.setValue (v, juce::dontSendNotification);
    }
}

//==============================================================================
ParamButton::ParamButton (BindingHub& h, Param& p, const juce::String& text, juce::Colour onColour)
    : juce::TextButton (text), Bound (h, p)
{
    setColour (juce::TextButton::buttonOnColourId, onColour);
    setTooltip (p.name);
    setWantsKeyboardFocus (false);
}

void ParamButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;

    auto& reg = hub.engine.params;
    switch (param.kind)
    {
        case ParamKind::Toggle:    reg.set (param, param.on() ? 0.0f : 1.0f); break;
        case ParamKind::Momentary: reg.set (param, 1.0f); break;
        case ParamKind::Action:    reg.set (param, 1.0f); break;
        case ParamKind::Choice:
        case ParamKind::Continuous:
            reg.setNorm (param, param.getNorm() > 0.5f ? 0.0f : 1.0f); break;
    }
    refresh();
    juce::TextButton::mouseDown (e);
}

void ParamButton::mouseUp (const juce::MouseEvent& e)
{
    if (param.kind == ParamKind::Momentary)
        hub.engine.params.set (param, 0.0f);
    juce::TextButton::mouseUp (e);
    refresh();
}

void ParamButton::refresh()
{
    if (param.kind == ParamKind::Action)
        return;
    const bool on = param.on();
    if (getToggleState() != on)
        setToggleState (on, juce::dontSendNotification);
}

void ParamButton::paintOverChildren (juce::Graphics& g)
{
    paintLearnOutline (g, getLocalBounds().toFloat());
}

//==============================================================================
ParamSegment::ParamSegment (BindingHub& h, Param& p, const juce::StringArray& l)
    : Bound (h, p), labels (l.isEmpty() ? p.choices : l)
{
    setTooltip (p.name);
}

void ParamSegment::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const int n = labels.size();
    const float w = r.getWidth() / (float) n;
    g.setColour (Colours::panel2);
    g.fillRoundedRectangle (r, 4.0f);
    for (int i = 0; i < n; ++i)
    {
        auto cell = juce::Rectangle<float> (r.getX() + i * w, r.getY(), w, r.getHeight()).reduced (1.0f);
        const bool on = i == param.getIndex();
        if (on)
        {
            g.setColour (Colours::accent);
            g.fillRoundedRectangle (cell, 3.0f);
        }
        g.setColour (on ? juce::Colours::black : Colours::text.withAlpha (0.8f));
        g.setFont (LooperatLookAndFeel::uiFont (11.5f, true));
        g.drawFittedText (labels[i], cell.toNearestInt(), juce::Justification::centred, 1, 0.6f);
    }
    g.setColour (Colours::line);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    paintLearnOutline (g, r);
}

void ParamSegment::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;
    const int idx = juce::jlimit (0, labels.size() - 1, (int) (e.x / ((float) getWidth() / labels.size())));
    hub.engine.params.set (param, (float) idx);
    refresh();
}

void ParamSegment::refresh()
{
    if (param.getIndex() != shown)
    {
        shown = param.getIndex();
        repaint();
    }
}

//==============================================================================
ParamCombo::ParamCombo (BindingHub& h, Param& p) : Bound (h, p)
{
    for (int i = 0; i < p.choices.size(); ++i)
        addItem (p.choices[i], i + 1);
    setSelectedId (p.getIndex() + 1, juce::dontSendNotification);
    onChange = [this] { hub.engine.params.set (param, (float) (getSelectedId() - 1)); };
    setTooltip (p.name);
    setWantsKeyboardFocus (false);
}

void ParamCombo::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;
    juce::ComboBox::mouseDown (e);
}

void ParamCombo::refresh()
{
    if (getSelectedId() != param.getIndex() + 1)
        setSelectedId (param.getIndex() + 1, juce::dontSendNotification);
}

//==============================================================================
XYPad::XYPad (BindingHub& h, Param& x, Param& y, Param& mode) : Bound (h, x), py (y), pmode (mode)
{
    setTooltip (U8 ("Filter: X = Cutoff, Y = Resonanz. Doppelklick = offen. Rechtsklick X/Y für MIDI."));
}

void XYPad::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Colours::bg);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (Colours::line);
    for (int i = 1; i < 4; ++i)
    {
        g.drawVerticalLine ((int) (r.getX() + r.getWidth() * i / 4.0f), r.getY(), r.getBottom());
        g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * i / 4.0f), r.getX(), r.getRight());
    }
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    const int mode = pmode.getIndex();
    static const char* names[] = { "LOWPASS", "HIGHPASS", "BANDPASS", "DJ  LP | HP" };
    drawCaption (g, getLocalBounds().reduced (5, 3).removeFromTop (12), names[juce::jlimit (0, 3, mode)],
                 juce::Justification::topLeft, Colours::dim.withAlpha (0.8f));

    const float x = param.get(), y = py.get();
    auto area = r.reduced (7.0f);
    auto pt = juce::Point<float> (area.getX() + x * area.getWidth(), area.getBottom() - y * area.getHeight());
    const bool neutral = (mode == 0 && x > 0.99f) || (mode == 1 && x < 0.01f) || (mode == 3 && std::abs (x - 0.5f) < 0.03f);
    auto col = neutral ? Colours::dim : Colours::accent;
    g.setColour (col.withAlpha (0.25f));
    g.drawVerticalLine ((int) pt.x, r.getY(), r.getBottom());
    g.drawHorizontalLine ((int) pt.y, r.getX(), r.getRight());
    g.setColour (col);
    g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (pt));
    g.setColour (Colours::text);
    g.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (pt), 1.0f);

    paintLearnOutline (g, r);
    if (hub.learnMode || hub.engine.midiMap.getLearnTarget() == &py)
    {
        g.setColour (hub.engine.midiMap.getLearnTarget() == &py ? Colours::amber : Colours::blue.withAlpha (0.4f));
        g.drawLine (r.getX() + 4, r.getBottom() - 4, r.getX() + 4, r.getY() + 16, 2.0f);
    }
}

void XYPad::setFrom (juce::Point<float> p)
{
    auto r = getLocalBounds().toFloat().reduced (7.0f);
    hub.engine.params.set (param, juce::jlimit (0.0f, 1.0f, (p.x - r.getX()) / r.getWidth()));
    hub.engine.params.set (py, juce::jlimit (0.0f, 1.0f, (r.getBottom() - p.y) / r.getHeight()));
    repaint();
}

void XYPad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (1, U8 ("Filter X (Cutoff): MIDI/OSC …"));
        m.addItem (2, U8 ("Filter Y (Resonanz): MIDI/OSC …"));
        m.addItem (3, U8 ("Filtertyp: MIDI/OSC …"));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r)
        {
            if (r == 1) hub.showParamMenu (param, this);
            if (r == 2) hub.showParamMenu (py, this);
            if (r == 3) hub.showParamMenu (pmode, this);
        });
        return;
    }
    if (hub.learnMode)
    {
        // left half -> learn X, bottom-left strip -> learn Y
        hub.handleLearnClick (e.x < 14 ? py : param);
        return;
    }
    setFrom (e.position);
}

void XYPad::mouseDrag (const juce::MouseEvent& e)
{
    if (! hub.learnMode && ! e.mods.isPopupMenu())
        setFrom (e.position);
}

void XYPad::mouseDoubleClick (const juce::MouseEvent&)
{
    const int mode = pmode.getIndex();
    hub.engine.params.set (param, mode == 3 ? 0.5f : (mode == 1 ? 0.0f : 1.0f));
    hub.engine.params.set (py, 0.0f);
}

void XYPad::refresh()
{
    if (param.get() != sx || py.get() != sy || pmode.getIndex() != smode)
    {
        sx = param.get();
        sy = py.get();
        smode = pmode.getIndex();
        repaint();
    }
}

//==============================================================================
void LevelMeter::tick()
{
    auto l = left != nullptr ? left->load() : 0.0f;
    auto r = right != nullptr ? right->load() : l;
    if (std::abs (l - sl) > 0.001f || std::abs (r - sr) > 0.001f)
    {
        sl = l;
        sr = r;
        repaint();
    }
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const bool stereo = right != nullptr;
    const bool vertical = b.getHeight() > b.getWidth();
    auto drawBar = [&] (juce::Rectangle<float> r, float v)
    {
        g.setColour (Colours::bg);
        g.fillRoundedRectangle (r, 2.0f);
        auto lvl = juce::jlimit (0.0f, 1.0f, juce::Decibels::gainToDecibels (v, -60.0f) / 60.0f + 1.0f);
        auto f = vertical ? r.withTop (r.getBottom() - r.getHeight() * lvl) : r.withWidth (r.getWidth() * lvl);
        g.setColour (v > 0.95f ? Colours::rec : (v > 0.5f ? Colours::amber : Colours::green));
        g.fillRoundedRectangle (f, 2.0f);
    };
    if (stereo)
    {
        auto half = vertical ? b.removeFromLeft (b.getWidth() * 0.5f) : b.removeFromTop (b.getHeight() * 0.5f);
        drawBar (half.reduced (0.5f), sl);
        drawBar (b.reduced (0.5f), sr);
    }
    else
        drawBar (b, sl);
}

} // namespace lr
