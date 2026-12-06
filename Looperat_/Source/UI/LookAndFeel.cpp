#include "LookAndFeel.h"

namespace lr
{
LooperatLookAndFeel::LooperatLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, Colours::bg);
    setColour (juce::DocumentWindow::backgroundColourId, Colours::bg);
    setColour (juce::TextButton::buttonColourId, Colours::panel2);
    setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setColour (juce::ComboBox::backgroundColourId, Colours::panel2);
    setColour (juce::ComboBox::textColourId, Colours::text);
    setColour (juce::ComboBox::outlineColourId, Colours::line);
    setColour (juce::ComboBox::arrowColourId, Colours::dim);
    setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
    setColour (juce::PopupMenu::textColourId, Colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accent);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
    setColour (juce::Label::textColourId, Colours::text);
    setColour (juce::ListBox::backgroundColourId, Colours::panel);
    setColour (juce::ListBox::outlineColourId, Colours::line);
    setColour (juce::TextEditor::backgroundColourId, Colours::panel2);
    setColour (juce::TextEditor::textColourId, Colours::text);
    setColour (juce::TextEditor::outlineColourId, Colours::line);
    setColour (juce::TextEditor::focusedOutlineColourId, Colours::accent);
    setColour (juce::Slider::textBoxTextColourId, Colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ScrollBar::thumbColourId, Colours::line);
    setColour (juce::TreeView::backgroundColourId, Colours::panel);
    setColour (juce::DirectoryContentsDisplayComponent::highlightColourId, Colours::accent.withAlpha (0.6f));
    setColour (juce::DirectoryContentsDisplayComponent::textColourId, Colours::text);
    setColour (juce::AlertWindow::backgroundColourId, Colours::panel);
    setColour (juce::AlertWindow::textColourId, Colours::text);
    setColour (juce::ToggleButton::textColourId, Colours::text);
    setColour (juce::ToggleButton::tickColourId, Colours::accent);
    setColour (juce::ToggleButton::tickDisabledColourId, Colours::dim);
    setColour (juce::CaretComponent::caretColourId, Colours::accent);
    setColour (juce::TooltipWindow::backgroundColourId, Colours::panel2);
    setColour (juce::TooltipWindow::textColourId, Colours::text);
    setColour (juce::TooltipWindow::outlineColourId, Colours::line);
}

juce::Font LooperatLookAndFeel::uiFont (float h, bool bold)
{
    return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font LooperatLookAndFeel::monoFont (float h)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, juce::Font::bold));
}

void LooperatLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                            float start, float end, juce::Slider& s)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    auto r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    auto c = bounds.getCentre();
    auto angle = start + pos * (end - start);
    auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);

    juce::Path track;
    track.addCentredArc (c.x, c.y, r - 2.0f, r - 2.0f, 0.0f, start, end, true);
    g.setColour (Colours::line);
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    auto from = bipolar ? (start + end) * 0.5f : start;
    juce::Path val;
    val.addCentredArc (c.x, c.y, r - 2.0f, r - 2.0f, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
    g.setColour (accent);
    g.strokePath (val, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour (Colours::panel2);
    g.fillEllipse (c.x - r + 6.0f, c.y - r + 6.0f, (r - 6.0f) * 2.0f, (r - 6.0f) * 2.0f);
    juce::Path needle;
    needle.addRoundedRectangle (-1.25f, -(r - 6.0f), 2.5f, r * 0.55f, 1.0f);
    g.setColour (Colours::text);
    g.fillPath (needle, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
}

void LooperatLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                            juce::Slider::SliderStyle style, juce::Slider& s)
{
    auto accent = s.findColour (juce::Slider::trackColourId);
    if (style == juce::Slider::LinearVertical)
    {
        auto track = juce::Rectangle<float> ((float) x + w * 0.5f - 3.0f, (float) y, 6.0f, (float) h);
        g.setColour (Colours::line);
        g.fillRoundedRectangle (track, 3.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (track.withTop (pos), 3.0f);
        auto thumb = juce::Rectangle<float> ((float) x + 2.0f, pos - 7.0f, (float) w - 4.0f, 14.0f);
        g.setColour (Colours::text);
        g.fillRoundedRectangle (thumb, 3.0f);
        g.setColour (Colours::bg);
        g.fillRect (thumb.withSizeKeepingCentre (thumb.getWidth() - 8.0f, 2.0f));
    }
    else
    {
        auto track = juce::Rectangle<float> ((float) x, (float) y + h * 0.5f - 3.0f, (float) w, 6.0f);
        g.setColour (Colours::line);
        g.fillRoundedRectangle (track, 3.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (track.withRight (pos), 3.0f);
        g.setColour (Colours::text);
        g.fillRoundedRectangle (pos - 5.0f, (float) y + h * 0.5f - 9.0f, 10.0f, 18.0f, 3.0f);
    }
}

void LooperatLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                                bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto on = b.getToggleState();
    auto base = on ? b.findColour (juce::TextButton::buttonOnColourId) : b.findColour (juce::TextButton::buttonColourId);
    if (down) base = base.brighter (0.25f);
    else if (highlighted) base = base.brighter (0.08f);
    g.setColour (base);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (on ? base.brighter (0.3f) : Colours::line);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
}

void LooperatLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (2, 1), juce::Justification::centred, 1, 0.7f);
}

void LooperatLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    juce::Path arrow;
    auto ax = (float) w - 10.0f, ay = h * 0.5f;
    arrow.addTriangle (ax - 3.5f, ay - 2.0f, ax + 3.5f, ay - 2.0f, ax, ay + 2.5f);
    g.setColour (Colours::dim);
    g.fillPath (arrow);
}

void LooperatLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (4, 0, box.getWidth() - 18, box.getHeight());
    label.setFont (getComboBoxFont (box));
}

} // namespace lr
