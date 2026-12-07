#include "Classic.h"

namespace lr
{
using namespace MaxColours;

juce::Font maxFont (float h, bool bold)
{
#if JUCE_MAC
    return juce::Font (juce::FontOptions ("Geneva", h, bold ? juce::Font::bold : juce::Font::plain));
#else
    return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
#endif
}

void maxLabel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, juce::Justification j, float h)
{
    g.setColour (text);
    g.setFont (maxFont (h, true));
    g.drawFittedText (t, r, j, 1, 0.75f);
}

static void maxBox (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill = box)
{
    g.setColour (fill);
    g.fillRect (r);
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
}

static void triangle (juce::Graphics& g, juce::Rectangle<float> r)
{
    juce::Path p;
    const float cy = r.getCentreY(), x = r.getX() + 3.0f;
    p.addTriangle (x, cy - 3.5f, x, cy + 3.5f, x + 4.0f, cy);
    g.setColour (text);
    g.fillPath (p);
}

static juce::String maxNumber (float v)
{
    // Max float number box style: "1." "0.75" "130."
    if (std::abs (v - std::round (v)) < 1.0e-4f)
        return juce::String ((int) std::round (v)) + ".";
    auto s = juce::String (v, 2);
    while (s.endsWithChar ('0'))
        s = s.dropLastCharacters (1);
    return s;
}

//==============================================================================
NumBox::NumBox (BindingHub& h, Param& p, bool ro) : Bound (h, p), readOnly (ro)
{
    setTooltip (p.name + (ro ? juce::String() : U8 ("  ·  ziehen = ändern, Doppelklick = tippen")));
}

juce::String NumBox::text() const
{
    if (format)
        return format (param.get());
    if (param.kind == ParamKind::Choice)
        return param.choices[param.getIndex()];
    if (param.kind == ParamKind::Toggle)
        return param.on() ? "1" : "0";
    return maxNumber (param.get() * displayScale);
}

void NumBox::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    maxBox (g, r);
    triangle (g, r);
    g.setColour (MaxColours::text);
    g.setFont (maxFont (10.5f));
    g.drawFittedText (text(), getLocalBounds().withTrimmedLeft (10).withTrimmedRight (2), juce::Justification::centredLeft, 1, 0.7f);
    paintLearnOutline (g, r);
}

void NumBox::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param) || readOnly)
        return;
    startValue = param.get();
}

void NumBox::mouseDrag (const juce::MouseEvent& e)
{
    if (readOnly || hub.learnMode || e.mods.isPopupMenu())
        return;
    const float dy = (float) -e.getDistanceFromDragStartY();
    float v;
    if (param.kind == ParamKind::Choice)
        v = startValue + std::round (dy / 8.0f);
    else
    {
        const float range = param.max - param.min;
        v = startValue + dy * range / (e.mods.isShiftDown() ? 1000.0f : 200.0f);
    }
    hub.engine.params.set (param, v);
    repaint();
}

void NumBox::mouseDoubleClick (const juce::MouseEvent&)
{
    if (readOnly || param.kind == ParamKind::Choice)
        return;
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont (maxFont (10.5f));
    editor->setText (maxNumber (param.get() * displayScale), false);
    editor->setColour (juce::TextEditor::backgroundColourId, box);
    editor->setColour (juce::TextEditor::textColourId, MaxColours::text);
    addAndMakeVisible (*editor);
    editor->setBounds (getLocalBounds());
    editor->grabKeyboardFocus();
    editor->selectAll();
    auto done = [this] (bool commit)
    {
        if (commit)
            hub.engine.params.set (param, editor->getText().replaceCharacter (',', '.').getFloatValue() / displayScale);
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<NumBox> (this)] { if (sp) sp->editor.reset(); });
    };
    editor->onReturnKey = [done] { done (true); };
    editor->onFocusLost = [done] { done (true); };
    editor->onEscapeKey = [done] { done (false); };
}

void NumBox::refresh()
{
    if (param.get() != shown)
    {
        shown = param.get();
        repaint();
    }
}

//==============================================================================
void InfoBox::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    maxBox (g, r);
    triangle (g, r);
    g.setColour (text);
    g.setFont (maxFont (10.5f));
    g.drawFittedText (shown, getLocalBounds().withTrimmedLeft (10), juce::Justification::centredLeft, 1, 0.7f);
}

void InfoBox::tick()
{
    auto s = source ? source() : juce::String();
    if (s != shown)
    {
        shown = s;
        repaint();
    }
}

//==============================================================================
static void paintUMenu (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t, bool hot)
{
    maxBox (g, r, hot ? juce::Colour (0xfffff3c4) : box);
    g.setColour (text);
    g.setFont (maxFont (10.5f));
    g.drawFittedText (t, r.toNearestInt().withTrimmedLeft (5).withTrimmedRight (14), juce::Justification::centredLeft, 1, 0.7f);
    // ⬍ arrows
    juce::Path p;
    const float x = r.getRight() - 8.0f, cy = r.getCentreY();
    p.addTriangle (x - 3.0f, cy - 1.5f, x + 3.0f, cy - 1.5f, x, cy - 5.0f);
    p.addTriangle (x - 3.0f, cy + 1.5f, x + 3.0f, cy + 1.5f, x, cy + 5.0f);
    g.fillPath (p);
}

UMenu::UMenu (BindingHub& h, Param& p) : Bound (h, p) { setTooltip (p.name); }

void UMenu::paint (juce::Graphics& g)
{
    paintUMenu (g, getLocalBounds().toFloat(), param.choices[param.getIndex()], false);
    paintLearnOutline (g, getLocalBounds().toFloat());
}

void UMenu::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;
    juce::PopupMenu m;
    for (int i = 0; i < param.choices.size(); ++i)
        m.addItem (i + 1, param.choices[i], true, i == param.getIndex());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r)
    {
        if (r > 0)
            hub.engine.params.set (param, (float) (r - 1));
    });
}

void UMenu::refresh()
{
    if (param.getIndex() != shown)
    {
        shown = param.getIndex();
        repaint();
    }
}

void FreeMenu::paint (juce::Graphics& g)
{
    paintUMenu (g, getLocalBounds().toFloat(), shown, hot);
}

void FreeMenu::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && onRightClick)
        return onRightClick (e);
    if (! fillMenu)
        return;
    juce::PopupMenu m;
    fillMenu (m);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r) { if (r != 0 && onPick) onPick (r); });
}

//==============================================================================
static void paintMaxButton (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t, bool on, bool dark)
{
    auto fill = dark ? juce::Colour (0xff3d3a33) : juce::Colour (0xffdedad0);
    if (on)
        fill = dark ? juce::Colour (0xfff2d24a) : juce::Colour (0xff2b2a26);
    g.setColour (fill);
    g.fillRoundedRectangle (r.reduced (0.5f), 3.0f);
    g.setColour (boxEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
    g.setColour ((on != dark) ? juce::Colour (0xfff2f0ea) : text);
    if (dark && on)
        g.setColour (text);
    g.setFont (maxFont (10.0f, true));
    g.drawFittedText (t, r.toNearestInt().reduced (2, 0), juce::Justification::centred, 1, 0.6f);
}

MaxButton::MaxButton (BindingHub& h, Param& p, const juce::String& t, bool d) : Bound (h, p), label (t), dark (d)
{
    setTooltip (p.name);
}

void MaxButton::paint (juce::Graphics& g)
{
    const bool on = pressed || (param.kind != ParamKind::Action && param.on());
    paintMaxButton (g, getLocalBounds().toFloat(), label, on, dark);
    paintLearnOutline (g, getLocalBounds().toFloat());
}

void MaxButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;
    pressed = true;
    auto& reg = hub.engine.params;
    if (param.kind == ParamKind::Toggle) reg.set (param, param.on() ? 0.0f : 1.0f);
    else reg.set (param, 1.0f);
    repaint();
}

void MaxButton::mouseUp (const juce::MouseEvent&)
{
    pressed = false;
    if (param.kind == ParamKind::Momentary)
        hub.engine.params.set (param, 0.0f);
    repaint();
}

void MaxButton::refresh()
{
    if (param.on() != shownOn)
    {
        shownOn = param.on();
        repaint();
    }
}

void PlainButton::paint (juce::Graphics& g)
{
    paintMaxButton (g, getLocalBounds().toFloat(), label, pressed || toggled, dark);
}

//==============================================================================
RoundButton::RoundButton (BindingHub& h, Param& p, juce::Colour c) : Bound (h, p), onColour (c) { setTooltip (p.name); }

void RoundButton::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.5f);
    r = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight()));
    bool lit = isLit ? isLit() : param.on();
    if (isBlink && isBlink())
        lit = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
    g.setColour (lit ? onColour : juce::Colour (0xffdedad0));
    g.fillEllipse (r);
    g.setColour (boxEdge);
    g.drawEllipse (r, 1.0f);
    if (lit)
    {
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillEllipse (r.reduced (r.getWidth() * 0.28f).translated (-1.5f, -1.5f));
    }
    paintLearnOutline (g, getLocalBounds().toFloat());
}

void RoundButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;
    auto& reg = hub.engine.params;
    if (param.kind == ParamKind::Toggle) reg.set (param, param.on() ? 0.0f : 1.0f);
    else reg.set (param, 1.0f);
    repaint();
}

void RoundButton::mouseUp (const juce::MouseEvent&)
{
    if (param.kind == ParamKind::Momentary)
        hub.engine.params.set (param, 0.0f);
}

void RoundButton::refresh()
{
    bool lit = isLit ? isLit() : param.on();
    const int st = (lit ? 1 : 0) + ((isBlink && isBlink()) ? 2 + (int) ((juce::Time::getMillisecondCounter() / 250) % 2) : 0);
    if (st != shownState)
    {
        shownState = st;
        repaint();
    }
}

//==============================================================================
void IconButton::drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour c, const juce::String& letter)
{
    g.setColour (c);
    const auto cx = r.getCentreX(), cy = r.getCentreY();
    const float s = juce::jmin (r.getWidth(), r.getHeight()) * 0.36f;
    juce::Path p;
    switch (icon)
    {
        case Star:
            p.addStar ({ cx, cy }, 8, s * 0.45f, s * 1.25f);
            g.fillPath (p);
            break;
        case Move:
            g.drawLine (cx - s, cy, cx + s, cy, 1.4f);
            g.drawLine (cx, cy - s, cx, cy + s, 1.4f);
            p.addTriangle (cx + s + 2, cy, cx + s - 2, cy - 3, cx + s - 2, cy + 3);
            p.addTriangle (cx - s - 2, cy, cx - s + 2, cy - 3, cx - s + 2, cy + 3);
            g.fillPath (p);
            break;
        case Hand:
            for (int f = 0; f < 4; ++f)
                g.fillRoundedRectangle (cx - s + f * s * 0.5f, cy - s, s * 0.38f, s * 1.3f, 1.0f);
            g.fillRoundedRectangle (cx - s, cy, s * 1.9f, s * 0.9f, 2.0f);
            g.fillRoundedRectangle (cx + s * 0.8f, cy - s * 0.1f, s * 0.35f, s * 0.8f, 1.0f);
            break;
        case Pencil:
            p.startNewSubPath (cx - s, cy + s);
            p.lineTo (cx - s * 0.6f, cy + s * 0.2f);
            p.lineTo (cx + s * 0.6f, cy - s);
            p.lineTo (cx + s, cy - s * 0.6f);
            p.lineTo (cx - s * 0.2f, cy + s * 0.6f);
            p.closeSubPath();
            g.fillPath (p);
            break;
        case Cross:
            g.drawLine (cx - s, cy - s, cx + s, cy + s, 1.6f);
            g.drawLine (cx - s, cy + s, cx + s, cy - s, 1.6f);
            break;
        case Reverse:
            g.drawLine (cx - s, cy, cx + s, cy, 1.4f);
            p.addTriangle (cx - s - 2, cy, cx - s + 3, cy - 4, cx - s + 3, cy + 4);
            g.fillPath (p);
            g.drawLine (cx + s, cy - s * 0.8f, cx + s, cy + s * 0.8f, 1.4f);
            break;
        case Box:
            g.drawRect (r.reduced (r.getWidth() * 0.28f), 1.2f);
            break;
        case Power:
            g.drawEllipse (r.reduced (r.getWidth() * 0.27f), 1.4f);
            g.drawLine (cx, cy - s * 1.1f, cx, cy, 1.6f);
            break;
        case Dice:
        {
            // a die showing five
            const float side = juce::jmin (r.getWidth(), r.getHeight()) * 0.72f;
            auto b = juce::Rectangle<float> (side, side).withCentre (r.getCentre());
            g.drawRoundedRectangle (b, side * 0.2f, 1.2f);
            const float dot = juce::jmax (1.8f, side * 0.17f);
            auto pip = [&] (float fx, float fy)
            { g.fillEllipse (b.getX() + b.getWidth() * fx - dot * 0.5f, b.getY() + b.getHeight() * fy - dot * 0.5f, dot, dot); };
            pip (0.27f, 0.27f); pip (0.73f, 0.27f); pip (0.5f, 0.5f); pip (0.27f, 0.73f); pip (0.73f, 0.73f);
            break;
        }
        case Letter:
            g.setFont (maxFont (r.getHeight() * 0.62f, true));
            g.drawText (letter, r, juce::Justification::centred);
            break;
    }
}

IconButton::IconButton (BindingHub& h, Param& p, Icon i, const juce::String& l) : Bound (h, p), icon (i), letter (l)
{
    setTooltip (p.name);
}

void IconButton::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = pressed || (param.kind != ParamKind::Action && param.on());
    g.setColour (on ? juce::Colour (0xff2b2a26) : box);
    g.fillRect (r);
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
    drawIcon (g, icon, r, on ? box : text, letter);
    paintLearnOutline (g, r);
}

void IconButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;
    pressed = true;
    auto& reg = hub.engine.params;
    if (param.kind == ParamKind::Toggle) reg.set (param, param.on() ? 0.0f : 1.0f);
    else reg.set (param, 1.0f);
    repaint();
}

void IconButton::mouseUp (const juce::MouseEvent&)
{
    pressed = false;
    if (param.kind == ParamKind::Momentary)
        hub.engine.params.set (param, 0.0f);
    repaint();
}

void IconButton::refresh()
{
    if (param.on() != shownOn)
    {
        shownOn = param.on();
        repaint();
    }
}

void PlainIcon::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (box);
    g.fillRect (r);
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
    IconButton::drawIcon (g, icon, r, text);
}

//==============================================================================
MaxSlider::MaxSlider (BindingHub& h, Param& p, bool v) : Bound (h, p), vertical (v)
{
    setTooltip (p.name + U8 ("  ·  Doppelklick = Standard"));
}

void MaxSlider::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (box);
    g.fillRect (r);
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
    const float n = param.getNorm();
    auto inner = r.reduced (2.0f);
    if (vertical)
    {
        const float th = juce::jlimit (6.0f, 14.0f, inner.getHeight() * 0.12f);
        const float y = inner.getBottom() - th - n * (inner.getHeight() - th);
        // subtle fill below thumb (Max 4 "slider" had none – kept very light for readability on stage)
        g.setColour (juce::Colour (0xffe4e1d8));
        g.fillRect (inner.withTop (y + th));
        auto t = juce::Rectangle<float> (inner.getX(), y, inner.getWidth(), th);
        g.setColour (juce::Colour (0xff8c8880));
        g.fillRect (t);
        g.setColour (boxEdge);
        g.drawRect (t, 1.0f);
        for (int i = 1; i < 3; ++i)
            g.drawHorizontalLine ((int) (t.getY() + t.getHeight() * i / 3.0f), t.getX() + 2, t.getRight() - 2);
    }
    else if (readout)
    {
        const float tw = 12.0f;
        const float x = inner.getX() + n * (inner.getWidth() - tw);
        g.setColour (juce::Colours::black);
        g.fillRect (inner.withRight (x));
        g.setColour (juce::Colours::white);
        g.fillRect (juce::Rectangle<float> (x, inner.getY(), tw, inner.getHeight()));
        auto numBox = inner.removeFromRight (22.0f);
        if (numBox.getX() > x + tw)
        {
            g.setColour (juce::Colours::black);
            g.fillRect (numBox);
        }
        g.setColour (juce::Colours::white);
        g.setFont (maxFont (11.0f, true));
        g.drawText (param.getText(), numBox.reduced (2.0f, 0.0f), juce::Justification::centredRight);
    }
    else
    {
        const float tw = juce::jlimit (6.0f, 14.0f, inner.getWidth() * 0.1f);
        const float x = inner.getX() + n * (inner.getWidth() - tw);
        g.setColour (juce::Colour (0xffe4e1d8));
        g.fillRect (inner.withRight (x));
        auto t = juce::Rectangle<float> (x, inner.getY(), tw, inner.getHeight());
        g.setColour (juce::Colour (0xff8c8880));
        g.fillRect (t);
        g.setColour (boxEdge);
        g.drawRect (t, 1.0f);
    }
    paintLearnOutline (g, r);
}

void MaxSlider::setFrom (juce::Point<float> p)
{
    auto r = getLocalBounds().toFloat().reduced (4.0f);
    const float n = vertical ? (r.getBottom() - p.y) / r.getHeight() : (p.x - r.getX()) / r.getWidth();
    hub.engine.params.setNorm (param, juce::jlimit (0.0f, 1.0f, n));
    repaint();
}

void MaxSlider::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;
    setFrom (e.position);
}

void MaxSlider::mouseDrag (const juce::MouseEvent& e)
{
    if (! hub.learnMode && ! e.mods.isPopupMenu())
        setFrom (e.position);
}

void MaxSlider::mouseDoubleClick (const juce::MouseEvent&)
{
    hub.engine.params.set (param, param.def);
}

void MaxSlider::refresh()
{
    if (param.get() != shown)
    {
        shown = param.get();
        repaint();
    }
}

//==============================================================================
void LedMeter::tick()
{
    const float v = source != nullptr ? source->load() : 0.0f;
    const float db = juce::Decibels::gainToDecibels (v, -48.0f);
    const float lvl = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
    if (lvl >= peak) { peak = lvl; peakAge = 0; }
    else if (++peakAge > 45) peak = juce::jmax (lvl, peak - 0.02f);
    if (std::abs (lvl - level) > 0.004f || peakAge < 50)
    {
        level = lvl;
        repaint();
    }
}

void LedMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff2a2824));
    g.fillRect (r);
    const int segs = vertical ? juce::jmax (6, (int) (r.getHeight() / 4.0f)) : juce::jmax (6, (int) (r.getWidth() / 4.0f));
    const int lit = (int) std::round (level * segs);
    const int pk = (int) std::round (peak * segs);
    for (int i = 0; i < segs; ++i)
    {
        const float frac = (float) i / (float) segs;
        auto c = frac > 0.9f ? ledRed : frac > 0.7f ? ledYellow : ledGreen;
        const bool on = i < lit || i == pk - 1;
        g.setColour (on ? c : c.withAlpha (0.13f));
        if (vertical)
        {
            const float h = r.getHeight() / segs;
            g.fillRect (r.getX() + 1.0f, r.getBottom() - (i + 1) * h + 0.5f, r.getWidth() - 2.0f, h - 1.0f);
        }
        else
        {
            const float w = r.getWidth() / segs;
            g.fillRect (r.getX() + i * w + 0.5f, r.getY() + 1.0f, w - 1.0f, r.getHeight() - 2.0f);
        }
    }
}

//==============================================================================
ChoiceGrid::ChoiceGrid (BindingHub& h, Param& p, int c) : Bound (h, p), cols (c) {}

void ChoiceGrid::paint (juce::Graphics& g)
{
    const int n = param.choices.size();
    const int rows = (n + cols - 1) / cols;
    const float w = getWidth() / (float) cols, h = getHeight() / (float) rows;
    for (int i = 0; i < n; ++i)
    {
        auto cell = juce::Rectangle<float> ((i % cols) * w, (i / cols) * h, w, h);
        const bool on = i == param.getIndex();
        g.setColour (on ? juce::Colour (0xfff0d48a) : box);
        g.fillRect (cell);
        g.setColour (boxEdge);
        g.drawRect (cell, 1.0f);
        g.setColour (text);
        g.setFont (maxFont (10.0f));
        g.drawFittedText (param.choices[i], cell.toNearestInt(), juce::Justification::centred, 1, 0.6f);
    }
    paintLearnOutline (g, getLocalBounds().toFloat());
}

void ChoiceGrid::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.handleLearnClick (param))
        return;
    const int n = param.choices.size();
    const int rows = (n + cols - 1) / cols;
    const int c = juce::jlimit (0, cols - 1, (int) (e.x / (getWidth() / (float) cols)));
    const int r = juce::jlimit (0, rows - 1, (int) (e.y / (getHeight() / (float) rows)));
    const int idx = r * cols + c;
    if (idx < n)
        hub.engine.params.set (param, (float) idx);
}

void ChoiceGrid::refresh()
{
    if (param.getIndex() != shown)
    {
        shown = param.getIndex();
        repaint();
    }
}

//==============================================================================
EqKill::EqKill (BindingHub& h, Param& g, Param& k, const juce::String& l) : Bound (h, g), kill (k), label (l)
{
    setTooltip (label + U8 (": ziehen = Pegel (links KILL … Mitte 0 dB … rechts +6 dB), Klick = KILL an/aus, Doppelklick = 0 dB"));
}

void EqKill::refresh()
{
    if (param.get() != shownGain || kill.on() != shownKill)
    {
        shownGain = param.get();
        shownKill = kill.on();
        repaint();
    }
}

void EqKill::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool killed = kill.on();
    g.setColour (killed ? ledRed : box);
    g.fillRect (r);
    if (! killed)
    {
        // bar from the centre: left = cut (to KILL), right = boost
        const float v = param.get();
        auto inner = r.reduced (2.0f);
        const float cx = inner.getCentreX(), x = inner.getX() + v * inner.getWidth();
        g.setColour (v < 0.5f ? hot.withAlpha (0.55f) : moduleSel.withAlpha (0.8f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (cx, x), inner.getBottom() - 4.0f, juce::jmax (cx, x), inner.getBottom()));
        g.setColour (boxEdge.withAlpha (0.5f));
        g.drawVerticalLine ((int) cx, inner.getBottom() - 5.0f, inner.getBottom());
    }
    g.setColour (killed ? juce::Colours::white : text);
    g.setFont (maxFont (9.0f, true));
    g.drawText (killed ? "KILL " + label : label, r.withTrimmedBottom (3.0f), juce::Justification::centred);
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
    paintLearnOutline (g, r);
}

void EqKill::mouseDown (const juce::MouseEvent& e)
{
    dragged = false;
    learnClick = false;
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (e.mods.isShiftDown() ? kill : param, this);
    if (hub.learnMode)
    {
        learnClick = hub.handleLearnClick (e.mods.isShiftDown() ? kill : param);
        return;
    }
    startValue = param.get();
}

void EqKill::mouseDrag (const juce::MouseEvent& e)
{
    if (hub.learnMode || e.mods.isPopupMenu() || learnClick)
        return;
    const float d = (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY());
    if (! dragged && std::abs (d) < 3.0f)
        return;
    dragged = true;
    float v = juce::jlimit (0.0f, 1.0f, startValue + d / (e.mods.isShiftDown() ? 600.0f : 120.0f));
    if (std::abs (v - 0.5f) < 0.02f)
        v = 0.5f; // detent
    hub.engine.params.set (param, v);
}

void EqKill::mouseUp (const juce::MouseEvent& e)
{
    if (dragged || hub.learnMode || learnClick || e.mods.isPopupMenu() || e.getNumberOfClicks() > 1)
        return;
    hub.engine.params.set (kill, kill.on() ? 0.0f : 1.0f);
}

void EqKill::mouseDoubleClick (const juce::MouseEvent&)
{
    if (hub.learnMode)
        return;
    hub.engine.params.set (param, 0.5f);
    hub.engine.params.set (kill, 0.0f);
}

} // namespace lr

