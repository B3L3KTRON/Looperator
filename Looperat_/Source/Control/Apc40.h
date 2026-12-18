#pragma once
#include "Engine/Engine.h"

namespace lr
{
/** Akai APC40 / APC40 mkII support: fixed mapping (no learning needed) + LED feedback.

    The controller is switched to "Alternate Ableton Live" mode (Mode 2) by SysEx: buttons are
    momentary, knobs are not banked and every LED is driven by Looperat.

    Layout (8 APC tracks = 8 Looperat channels):
      fader            -> volume            track knob (top)   -> filter CUT
      device knob      -> PHASE / (shrink)  activator (1..8)   -> MUTE
      solo             -> SOLO              record arm         -> REC (record into the channel)
      clip stop        -> stutter (hold)    track select       -> load this track from the picked preset
      clip grid rows 1-4 -> quarter 1-4 of the loop (orange part), row 5 -> whole loop
      scene 1/2 -> preset back / forward (select)   scene 3 -> LOAD ALL   scene 4 -> drum dice
      scene 5 -> drums from picked preset (D)   stop all clips -> ALL MUTE
      play -> PLAY/STOP   record -> mixdown RECORD   tap tempo -> TAP   master -> MASTER
      crossfader -> FRICTION   tempo knob (mkII) / cue level (APC40) -> TEMPO */
class Apc40
{
public:
    enum class Model { Mk1, Mk2 };

    /** Detects a connected APC40 by its MIDI port name. Returns false if none. */
    static bool detect (Model& model);
    /** Replaces the MIDI mapping with the APC40 layout. flipGrid: mkII grid rows upside down. */
    static void installMapping (Engine& e, Model model, bool flipGrid);
    static juce::String describeLayout();
};

/** Message thread: drives the LEDs (and sets the controller mode) while an APC40 is connected. */
class Apc40Feedback : private juce::Timer
{
public:
    explicit Apc40Feedback (Engine& e);
    ~Apc40Feedback() override;

    void setEnabled (bool on, Apc40::Model model, bool flipGrid);
    bool isConnected() const noexcept { return out != nullptr; }

private:
    void timerCallback() override;
    void connect();
    void send (int channel, int note, int velocity);
    void allOff();

    Engine& engine;
    bool enabled = false, flip = false;
    Apc40::Model model = Apc40::Model::Mk2;
    std::unique_ptr<juce::MidiOutput> out;
    juce::String outId;
    int reconnectCountdown = 0;
    std::map<int, int> sent; // (channel << 8 | note) -> velocity last sent
};

} // namespace lr
