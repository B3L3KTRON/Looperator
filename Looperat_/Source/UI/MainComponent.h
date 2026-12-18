#pragma once
#include "Control/Apc40.h"
#include "ChannelStrip.h"
#include "Classic.h"

namespace lr
{
/** Shared list of audio files in the loop folder (for strip umenus and the LOOPS table). */
/** Black number tile right of a module (1-8, D). Click = load just this track (or the drums)
    from the preset picked in RECALL PRESET / SETLIST. Orange frame = a different preset is picked. */
class PresetTile : public juce::Component, public juce::SettableTooltipClient, public Bound
{
public:
    PresetTile (BindingHub& h, Param& action, int channel /* -1 = drums */, juce::String label);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    void refresh() override;
    void repaintBound() override { repaint(); }
private:
    int channel;
    juce::String label;
    bool down = false;
    int shownPick = -2, shownCurrent = -2;
};

struct LoopIndex
{
    juce::Array<juce::File> files;
    void rescan (const juce::File& root, juce::AudioFormatManager& formats);
};

/** Waveform in the original look: the grid segment that is playing is red/yellow, the rest brown/white. */
class ClassicWave : public WaveView
{
public:
    ClassicWave (Engine& e, int ch) : WaveView (e, ch) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    int partAt (float x) const;
    void selectParts (int a, int b);
    int dragAnchor = -1;
};

/** Small black/white bar showing the play position (top row of each strip). */
class PosBar : public juce::Component
{
public:
    PosBar (Engine& e, int ch) : engine (e), ch (ch) {}
    void paint (juce::Graphics&) override;
    void tick();
private:
    Engine& engine;
    int ch;
    float shown = -2.0f;
};

/** One channel of the original layout (horizontal module). */
class ClassicStrip : public juce::Component
{
public:
    ClassicStrip (BindingHub& h, int channel, LoopIndex& index);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void tick();

    static constexpr int W = 690, H = 130;
    ClassicWave wave;

private:
    Param& p (const char* n) const { return hub.engine.params["ch" + juce::String (ch + 1) + "." + n]; }
    void select();

    BindingHub& hub;
    const int ch;
    LoopIndex& index;
    bool shownSelected = false;

    PlainIcon star { IconButton::Star };
    FreeMenu fileMenu;
    RoundButton rec;
    IconButton half, dbl;
    InfoBox beats, lenInfo;
    NumBox gridSize;
    MaxButton grid;
    PosBar pos;
    NumBox pan;
    IconButton syncBtn, revBtn, dubBtn, rndBtn;
    PlainIcon editPattern { IconButton::Pencil };
    IconButton clear, pat;
    NumBox speed, recLen;
    UMenu fltMode;
    NumBox drive, crush;
    MaxSlider phase;
    MaxButton keyLock;
    EqKill eqLo, eqMid, eqHi;
    MaxSlider vol;
    LedMeter meter;
    MaxSlider sCut, sRes, sRnd, sBand, sHall;
    IconButton mute, solo;
};

/** 4-lane step grid of the drum sequencer. */
class StepLanes : public juce::Component
{
public:
    explicit StepLanes (Engine& e) : engine (e) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void tick();
private:
    void edit (const juce::MouseEvent&, bool start);
    Engine& engine;
    int shownStep = -2;
    juce::uint32 shownChanges = 0;
    int dragLane = -1;
    bool erase = false;
};

class DrumPanel : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    explicit DrumPanel (BindingHub& h);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    static constexpr int W = 690, H = 176;

private:
    void chooseSample (int voice);
    BindingHub& hub;
    PlainIcon star { IconButton::Star };
    std::array<std::unique_ptr<FreeMenu>, 4> names;
    std::array<std::unique_ptr<NumBox>, 4> levels;
    StepLanes lanes;
    PlainIcon clearBtn { IconButton::Cross }, diceBtn { IconButton::Dice };
    MaxButton midiBtn;
    PlainButton midiMenu { U8 ("▾") };
    void showMidiMenu();
public:
    std::function<void()> onOpenSetup;
private:
    NumBox swing;
    UMenu fltMode;
    NumBox drive, crush;
    InfoBox stepInfo;
    MaxSlider vol;
    LedMeter meter;
    MaxSlider sCut, sRes, sRnd, sBand, sHall;
    IconButton mute, power;
    std::unique_ptr<juce::FileChooser> chooser;
};

/** Record rows (live input / resampling into the selected channel). */
class RecRow : public juce::Component
{
public:
    RecRow (BindingHub& h, bool resample);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
private:
    BindingHub& hub;
    bool resample;
    RoundButton rec;
    FreeMenu target;
    InfoBox stateInfo;
    std::unique_ptr<NumBox> a, b, c, gain;
    LedMeter meter;
    PlainIcon cancel { IconButton::Cross };
};

/** Beige table (Max coll look) used for setlist, loops and the message log. */
class BeigeTable : public juce::Component, private juce::ListBoxModel
{
public:
    explicit BeigeTable (const juce::String& title);
    std::function<int()> numRows;
    std::function<juce::String (int)> rowText;
    std::function<juce::Colour (int)> rowMark;  // transparent = none
    std::function<void (int)> onDoubleClick;
    std::function<void (int)> onSelect;
    std::function<juce::String (int)> dragDescription;
    void update() { list.updateContent(); list.repaint(); }
    int getSelectedRow() const { return list.getSelectedRow(); }
    void selectRow (int r) { list.selectRow (r); }
    void scrollToEnd() { list.scrollToEnsureRowIsOnscreen (juce::jmax (0, getNumRows() - 1)); }
    void resized() override;
    void paint (juce::Graphics&) override;
private:
    int getNumRows() override { return numRows ? numRows() : 0; }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick (row); }
    void selectedRowsChanged (int row) override { if (onSelect) onSelect (row); }
    void returnKeyPressed (int row) override { if (onDoubleClick) onDoubleClick (row); }
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        return dragDescription && ! rows.isEmpty() ? juce::var (dragDescription (rows[0])) : juce::var();
    }
    juce::String title;
    juce::ListBox list { {}, this };
};

/** Lemur-style XY filter pad for the selected channel. */
class SelectedXY : public juce::Component
{
public:
    explicit SelectedXY (BindingHub& h) : hub (h) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override { set (e.position); }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void tick();
private:
    void set (juce::Point<float>);
    BindingHub& hub;
    float sx = -1, sy = -1;
    int sch = -1;
};

/** Slice-pattern editor (pencil): 32 yellow bars = which slice plays on each step. */
class PatternEditor : public juce::Component, private juce::Timer
{
public:
    PatternEditor (BindingHub& h, int channel);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void edit (juce::Point<float>);
    juce::Rectangle<int> barArea() const { return getLocalBounds().reduced (10).withTrimmedTop (30); }
    Param& p (const juce::String& n) const { return hub.engine.params["ch" + juce::String (ch + 1) + "." + n]; }
    BindingHub& hub;
    const int ch;
    MaxButton cycle, dice, rnd;
    UMenu speed;
    NumBox amount;
    PlainButton linear { "linear" }, reverse { U8 ("rückwärts") };
    int shownStep = -2;
    juce::uint32 shownChanges = 0;
    int lastEditStep = -1;
};

/** Performance delay pad: draw into it – the orange trail stays like on the original LCD. */
class DelayPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit DelayPad (BindingHub& h);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override { strokes.clear(); repaint(); }
    void tick();
    void clearTrail() { strokes.clear(); repaint(); }
private:
    void set (juce::Point<float>);
    BindingHub& hub;
    std::vector<std::vector<juce::Point<float>>> strokes; // normalised 0..1
    float lastX = -1, lastY = -1;
    int shownReset = 0;
    bool wasActive = false, mouseActive = false;
};

/** Master phase box (the "X" box of the original) – click toggles play. */
class PhaseBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit PhaseBox (Engine& e) : engine (e) { setTooltip ("MASTER PHASE: Klick = Start/Stop"); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void tick() { repaint(); }
private:
    Engine& engine;
};

//==============================================================================
/** The complete stage UI in the layout of !DSCHIHAD 3.x (designed at 1470 x 1000, scaled to the window). */
class MainComponent : public juce::Component, public juce::DragAndDropContainer
{
public:
    explicit MainComponent (Engine& e);
    ~MainComponent() override;

    static constexpr int designW = 1470, designH = 1000;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    void openSettings();

private:
    void tick();
    void log (const juce::String& s);
    void storeScene();
    void refreshContent();

    Engine& engine;
    BindingHub hub { engine };
    LoopIndex loopIndex;

    juce::OwnedArray<ClassicStrip> strips;
    RecRow recIn, recMaster;
    DrumPanel drums;
    BeigeTable setTable { "SETLIST" }, loopTable { "LOOPS" }, logTable { "LOG" };
    PlainButton loopFolder { U8 ("ordner …") }, loopRead { "read" };
    juce::OwnedArray<PlainButton> tempoButtons;

    // master panel
    MaxSlider master;
    LedMeter meterL, meterR;
    MaxSlider friction;
    UMenu quant, clockSrc;
    MaxButton limiter, clockOut, tap, panic, muteAll;
    RoundButton recOut, play;
    PlainButton openMix { "open" };
    MaxButton recStems;
    NumBox tempo;
    InfoBox linkInfo;
    PhaseBox phaseBox;

    // preset panel
    FreeMenu sceneMenu;
    InfoBox sceneIndex;
    PlainButton store { "store" }, overwrite { U8 ("überschr.") }, loadAll { "LOAD ALL", true },
                prev { U8 ("◀") }, next { U8 ("▶") }, newSet { "neu" }, openSet { U8 ("öffnen") }, saveSet { "sichern" }, packSet { "packen" }, delScene { U8 ("löschen") };
    std::vector<std::unique_ptr<PresetTile>> tiles;

    // delay panel
    ChoiceGrid bdlTime;
    NumBox bdlFreq, bdlFb, bdlRet, rdlFb, rdlRand, rdlRet;
    MaxButton rdlFreeze, rdlNoTrip;

    // delay pad panel
    ChoiceGrid padTime;
    DelayPad pad;
    NumBox padDel, padFeed, padPan, padCut, padVol;
    MaxButton padHold, padClr;

    // hall / input panel
    NumBox revSize, revDamp, revRet, inMon, inA, inB, inC;

    // system panel
    PlainButton learn { "MIDI LEARN" }, setup { "SETUP" }, uc33 { "UC-33" }, ctlMenu { U8 ("▾") }, compBtn { "COMP" }, limBtn { "LIMITER" };
    MaxButton declick, lockBtn;
    juce::uint32 lastAutosave = 0;
    std::unique_ptr<Apc40Feedback> apc;
    void showControllerMenu();
    void applyApcSettings();
    /** UC-33 <-> APC40: saves the active controller's mapping and loads the other one */
    void switchController (int profile);
    static juce::File controllerFile (int profile, bool mk2);
    juce::StringArray logLines;
    std::unique_ptr<juce::FileChooser> chooser;

    std::array<bool, 8> stutterKeysDown {};
    bool fWasDown = false;
    juce::TooltipWindow tooltips { this, 600 };
};

/** Scales the fixed-size stage UI to whatever window size the user picks. */
class ScalingRoot : public juce::Component
{
public:
    explicit ScalingRoot (Engine& e) : main (e)
    {
        addAndMakeVisible (main);
        main.setSize (MainComponent::designW, MainComponent::designH);
    }
    void resized() override
    {
        const float s = juce::jmin (getWidth() / (float) MainComponent::designW, getHeight() / (float) MainComponent::designH);
        const float ox = (getWidth() - MainComponent::designW * s) * 0.5f;
        const float oy = (getHeight() - MainComponent::designH * s) * 0.5f;
        main.setTransform (juce::AffineTransform::scale (s).translated (ox, oy));
    }
    void paint (juce::Graphics& g) override { g.fillAll (MaxColours::bg); }
    MainComponent main;
};

} // namespace lr
