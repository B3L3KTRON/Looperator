#pragma once
#include "Widgets.h"

namespace lr
{
/** Waveform display: loop overview, playhead, recording progress; drop target for files. */
class WaveView : public juce::Component,
                 public juce::SettableTooltipClient,
                 public juce::FileDragAndDropTarget,
                 public juce::DragAndDropTarget
{
public:
    WaveView (Engine& e, int channel);
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void tick();

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }

    bool isInterestedInDragSource (const SourceDetails& d) override;
    void itemDropped (const SourceDetails& d) override;
    void itemDragEnter (const SourceDetails&) override { dragOver = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dragOver = false; repaint(); }

    std::function<juce::File()> getBrowserSelection;
    std::function<void()> onInteraction; // e.g. select this channel
    void openChooser() { chooseFile(); }

protected:
    void chooseFile();
    void saveAs();
    Engine& engine;
    const int ch;
    float shownPos = -2.0f, shownRec = -1.0f, shownSel = -1.0f;
    int shownState = -1;
    const LoopData* shownData = nullptr;
    double shownBeats = 0.0;
    bool dragOver = false, shownLoading = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace lr
