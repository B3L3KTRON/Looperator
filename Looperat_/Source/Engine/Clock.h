#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <memory>

namespace lr
{
/** Master clock ("MASTER PHASE" in Dschihad).
    Sources: internal, Ableton Link, or incoming MIDI clock.
    Also generates outgoing MIDI clock. */
class Clock
{
public:
    enum Source { Internal = 0, Link = 1, MidiIn = 2 };

    Clock();
    ~Clock();

    void prepare (double sampleRate);

    struct Block
    {
        double beatStart = 0.0;      // master beat at first sample
        double beatsPerSample = 0.0; // 0 while stopped
        double tempo = 120.0;
        bool playing = false;
        bool justStarted = false;
        bool justStopped = false;
    };

    /** Audio thread: advance by numSamples and report the beat range of this block. */
    Block advance (int numSamples, double outputLatencySeconds);

    /** Audio thread: write 24-ppqn clock (and start/stop) into `out` for this block. */
    void renderMidiClock (const Block& b, int numSamples, juce::MidiBuffer& out);

    // ---- control (any thread) --------------------------------------------
    void requestTempo (double bpm)      { requestedTempo.store (bpm); }
    void requestPlaying (bool shouldPlay) { requestedPlaying.store (shouldPlay ? 1 : 0); }
    void setSource (int s);
    int getSource() const               { return source.load(); }
    void tap();                          // tap tempo (message thread)

    // ---- MIDI clock input (MIDI thread) ------------------------------------
    void handleMidiClockMessage (const juce::MidiMessage& m);

    // ---- state for UI ------------------------------------------------------
    double getTempo() const             { return currentTempo.load(); }
    bool isPlaying() const              { return playingNow.load(); }
    double getBeat() const              { return displayBeat.load(); }
    int getNumLinkPeers() const;

private:
    struct LinkState;
    std::unique_ptr<LinkState> linkState;

    double sampleRate = 48000.0;
    double beat = 0.0;
    bool playing = false;
    juce::int64 sampleTime = 0;

    std::atomic<int> source { Internal };
    std::atomic<double> requestedTempo { 120.0 };
    std::atomic<int> requestedPlaying { -1 };
    std::atomic<double> currentTempo { 120.0 };
    std::atomic<bool> playingNow { false };
    std::atomic<double> displayBeat { 0.0 };
    double appliedTempo = 120.0;
    int lastSource = Internal;

    // MIDI clock in
    std::atomic<juce::int64> midiTicks { 0 };
    std::atomic<double> midiLastTickMs { 0.0 };
    std::atomic<double> midiTickIntervalMs { 500.0 / 24.0 };
    std::atomic<bool> midiRunning { false };

    // MIDI clock out
    double lastClockOutBeat = -1.0;

    // tap tempo
    double lastTapMs = 0.0;
    juce::Array<double> tapIntervals;
};

} // namespace lr
