#include "ChannelStrip.h"

namespace lr
{
//==============================================================================
WaveView::WaveView (Engine& e, int channel) : engine (e), ch (channel)
{
    setTooltip (U8 ("Klick/Ziehen: Grid-Teile wählen · Doppelklick: ganzer Loop · Loop hierher ziehen · Rechtsklick: Laden & Optionen"));
}

void WaveView::tick()
{
    auto& c = engine.getChannel (ch);
    auto pos = c.playPosition.load();
    auto rec = c.recProgress.load();
    auto state = c.recState.load();
    auto* d = engine.getLoop (ch);
    auto beats = d != nullptr ? d->numBeats : 0.0;
    auto loading = engine.isLoading (ch);
    const float sel = c.p.selA->get() * 1000.0f + c.p.selB->get() + (float) c.p.stutLen->getIndex() * 3.0e4f
                    + (c.p.rnd->on() ? 5.0e5f : 0.0f) + (c.p.stut->on() ? 1.0e6f : 0.0f);
    if (sel != shownSel)
    {
        shownSel = sel;
        repaint();
    }
    if (std::abs (pos - shownPos) > 0.002f || rec != shownRec || state != shownState || d != shownData
        || beats != shownBeats || loading != shownLoading || state == LoopChannel::Armed)
    {
        shownPos = pos; shownRec = rec; shownState = state; shownData = d; shownBeats = beats; shownLoading = loading;
        repaint();
    }
}

void WaveView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::bg);
    g.fillRoundedRectangle (r, 5.0f);

    auto* d = engine.getLoop (ch);
    auto inner = r.reduced (4.0f, 16.0f).withTrimmedBottom (-12.0f);

    if (d != nullptr && ! d->peaks.empty())
    {
        const int n = (int) d->peaks.size();
        const float mid = inner.getCentreY();
        const float half = inner.getHeight() * 0.5f;
        juce::Path wave;
        for (int i = 0; i < n; ++i)
        {
            const float x = inner.getX() + inner.getWidth() * i / (float) n;
            const float h = juce::jmax (0.5f, d->peaks[(size_t) i] * half);
            wave.addRectangle (x, mid - h, juce::jmax (1.0f, inner.getWidth() / n), h * 2.0f);
        }
        g.setColour (Colours::accent.withAlpha (0.55f));
        g.fillPath (wave);

        // beat grid
        const int beats = (int) std::round (d->numBeats);
        if (beats > 0 && beats <= 64)
            for (int b = 1; b < beats; ++b)
            {
                g.setColour (b % 4 == 0 ? Colours::line.brighter (0.4f) : Colours::line);
                g.drawVerticalLine ((int) (inner.getX() + inner.getWidth() * b / (float) beats), inner.getY(), inner.getBottom());
            }

        auto pos = engine.getChannel (ch).playPosition.load();
        if (pos >= 0.0f)
        {
            g.setColour (Colours::text);
            g.fillRect (inner.getX() + inner.getWidth() * pos - 1.0f, inner.getY(), 2.0f, inner.getHeight());
        }
    }

    // header text: number, name, beats
    auto top = getLocalBounds().reduced (6, 2).removeFromTop (14);
    g.setFont (LooperatLookAndFeel::monoFont (12.0f));
    g.setColour (Colours::accent);
    g.drawText (juce::String (ch + 1), top.removeFromLeft (12), juce::Justification::centredLeft);
    g.setFont (LooperatLookAndFeel::uiFont (11.0f, true));
    g.setColour (Colours::text);
    juce::String name = d != nullptr ? d->name : (engine.isLoading (ch) ? U8 ("lädt …") : U8 ("– leer –"));
    if (d != nullptr)
    {
        auto beatsText = juce::String (d->numBeats, d->numBeats == std::floor (d->numBeats) ? 0 : 2);
        g.setColour (Colours::dim);
        g.drawText (beatsText, top.removeFromRight (28), juce::Justification::centredRight);
    }
    g.setColour (d != nullptr ? Colours::text : Colours::dim);
    g.drawFittedText (name, top, juce::Justification::centredLeft, 1, 0.7f);

    // recording overlay
    auto& c = engine.getChannel (ch);
    const auto state = c.recState.load();
    if (state != LoopChannel::Idle)
    {
        const bool blink = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
        g.setColour (Colours::rec.withAlpha (state == LoopChannel::Armed ? (blink ? 0.35f : 0.1f) : 0.25f));
        g.fillRoundedRectangle (r, 5.0f);
        if (state == LoopChannel::Recording)
        {
            g.setColour (Colours::rec);
            g.fillRect (r.getX(), r.getBottom() - 4.0f, r.getWidth() * c.recProgress.load(), 4.0f);
        }
        g.setColour (Colours::text);
        g.setFont (LooperatLookAndFeel::uiFont (12.0f, true));
        g.drawText (state == LoopChannel::Armed ? "WARTET AUF TAKT" : "REC", r, juce::Justification::centred);
    }

    g.setColour (dragOver ? Colours::amber : Colours::line);
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, dragOver ? 2.0f : 1.0f);
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    if (onInteraction)
        onInteraction();
    // left click no longer opens a file dialog (loading = drag & drop or this menu)
    auto* d = engine.getLoop (ch);
    juce::PopupMenu m;
    m.addItem (1, U8 ("Loop laden …"));
    m.addItem (2, "Im Browser markierten Loop laden", getBrowserSelection != nullptr && getBrowserSelection().existsAsFile());
    m.addItem (3, U8 ("Loop speichern als WAV …"), d != nullptr);
    m.addSeparator();
    m.addItem (4, U8 ("Länge halbieren (÷2)"), d != nullptr);
    m.addItem (5, U8 ("Länge verdoppeln (×2)"), d != nullptr);
    m.addItem (8, U8 ("Länge = 1 Takt"), d != nullptr);
    m.addItem (9, U8 ("Länge = 2 Takte"), d != nullptr);
    m.addItem (10, U8 ("Länge = 4 Takte"), d != nullptr);
    {
        juce::PopupMenu off;
        const int cur = engine.getChannel (ch).p.offset->getIndex();
        for (int k = 0; k < 16; ++k)
            off.addItem (100 + k, k == 0 ? juce::String (U8 ("kein Versatz")) : "+" + juce::String (k) + "/16", true, k == cur);
        m.addSubMenu ("Startversatz (16tel)", off, d != nullptr);
    }
    m.addSeparator();
    m.addItem (6, "Im Finder zeigen", d != nullptr && d->file.existsAsFile());
    m.addItem (7, "Kanal leeren", d != nullptr);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r)
    {
        auto* dd = engine.getLoop (ch);
        switch (r)
        {
            case 1: chooseFile(); break;
            case 2: engine.loadFile (ch, getBrowserSelection()); break;
            case 3: saveAs(); break;
            case 4: engine.changeLength (ch, 0.5); break;
            case 5: engine.changeLength (ch, 2.0); break;
            case 6: if (dd) dd->file.revealToUser(); break;
            case 7: engine.clearChannel (ch); break;
            case 8: case 9: case 10:
                if (dd) engine.changeLength (ch, (r == 8 ? 4.0 : r == 9 ? 8.0 : 16.0) / dd->numBeats);
                break;
            default:
                if (r >= 100 && r < 116)
                    engine.params.set (*engine.getChannel (ch).p.offset, (float) (r - 100));
                break;
        }
    });
}

void WaveView::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> (U8 ("Loop für Kanal ") + juce::String (ch + 1),
                                                   SceneStore::loopsDir(), engine.formats.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (fc.getResult().existsAsFile())
                                  engine.loadFile (ch, fc.getResult());
                          });
}

void WaveView::saveAs()
{
    auto* d = engine.getLoop (ch);
    if (d == nullptr)
        return;
    chooser = std::make_unique<juce::FileChooser> ("Loop speichern", SceneStore::loopsDir().getChildFile (d->name + ".wav"), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f != juce::File())
                                  engine.saveChannelLoop (ch, f.withFileExtension ("wav"));
                          });
}

bool WaveView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (engine.formats.findFormatForFileExtension (juce::File (f).getFileExtension()) != nullptr)
            return true;
    return false;
}

void WaveView::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    // multiple files fill this and the following channels
    int target = ch;
    for (auto& f : files)
    {
        if (target >= Engine::numChannels)
            break;
        juce::File file (f);
        if (engine.formats.findFormatForFileExtension (file.getFileExtension()) != nullptr)
            engine.loadFile (target++, file);
    }
    repaint();
}

bool WaveView::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("loopfile:");
}

void WaveView::itemDropped (const SourceDetails& d)
{
    dragOver = false;
    engine.loadFile (ch, juce::File (d.description.toString().fromFirstOccurrenceOf ("loopfile:", false, false)));
    repaint();
}

} // namespace lr
