#pragma once
#include "Params.h"
#include "LoopData.h"
#include "LoopChannel.h"
#include "Effects.h"
#include <array>
#include <atomic>

namespace lr
{
/** 4-voice, 16-step sample sequencer (the drum lane under channels 5–8 in Dschihad 3.x).
    Steps carry a velocity (0 = off). Output has its own crush/filter/drive/volume/sends. */
class DrumSeq
{
public:
    static constexpr int numVoices = 4;
    static constexpr int numSteps = 16;

    struct Params
    {
        Param* steps[numVoices][numSteps] {};
        Param* level[numVoices] {};
        Param *on {}, *vol {}, *mute {}, *crush {}, *drive {}, *fltX {}, *fltY {}, *fltMode {},
              *sendA {}, *sendB {}, *sendC {}, *swing {};
        // MIDI note out (e.g. to play a TR-8 from the pattern)
        Param *midiOn {}, *midiOnly {}, *midiCh {}, *note[numVoices] {};
    };
    /** TR-8 / General-MIDI defaults for the 4 lanes: kick, clap, rim, closed hat */
    static constexpr int defaultNotes[numVoices] = { 36, 39, 37, 42 };
    Params p;

    std::array<std::atomic<LoopData*>, numVoices> samples {};

    void prepare (double sampleRate);
    void reset();

    /** Adds the sequencer's output to the busses (audio thread). */
    void process (double beatStart, double beatsPerSample, bool playing, int n, const LoopChannel::Outputs& out,
                  juce::MidiBuffer* midiOut = nullptr) noexcept;

    std::atomic<int> currentStep { -1 };
    std::atomic<float> meter { 0.0f };
    std::array<std::atomic<float>, numVoices> voiceFlash {};

private:
    std::array<int, numVoices> noteOffIn { { -1, -1, -1, -1 } }; // samples until note-off (-1 = none)
    std::array<int, numVoices> sentNote {}, sentCh {};
    bool midiWasOn = false;
    void flushNotes (juce::MidiBuffer& out, int pos) noexcept;
public:

    /** Synthesised default kit: 0 = BD, 1 = clap, 2 = rim, 3 = hihat. */
    static std::unique_ptr<LoopData> makeBuiltinSample (int type, double sampleRate);
    static juce::String builtinName (int type);

private:
    struct Voice
    {
        double pos = -1.0;   // < 0 = silent
        float gain = 0.0f;
        int fadeIn = 0;
    };
    std::array<Voice, numVoices> voices {};
    double sr = 48000.0;
    long long lastStepIndex = -1;
    MorphFilter filter;
    float sGain = 0.0f, sX = 1.0f, sY = 0.0f, holdL = 0, holdR = 0, holdPhase = 0;
    int filterCounter = 0;
    bool filterActive = false;
};

} // namespace lr
