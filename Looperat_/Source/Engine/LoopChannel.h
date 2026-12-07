#pragma once
#include <climits>
#include "Params.h"
#include "LoopData.h"
#include "Effects.h"
#include <array>
#include <atomic>

namespace lr
{
/** Parameters of one channel, resolved once from the registry. */
struct ChannelParams
{
    Param *vol {}, *pan {}, *mute {}, *solo {}, *speed {}, *offset {}, *rev {}, *stut {}, *stutLen {},
          *pat {}, *patAmt {}, *crush {}, *drive {}, *fltX {}, *fltY {}, *fltMode {},
          *sendA {}, *sendB {}, *sendC {}, *sync {}, *dub {}, *recLen {}, *patSpeed {},
          *selA {}, *selB {}, *rnd {}, *phDiv {},
          *eqLo {}, *eqMid {}, *eqHi {}, *killLo {}, *killMid {}, *killHi {}, *keyLock {};
    Param* steps[32] {}; // slice pattern: which of 32 slices plays on each step
};

/** One of the eight loop channels (Dschihad "d_chan"). */
class LoopChannel
{
public:
    static const double speedFactors[5];   // PhaseDiv: 1/4 1/2 1 2 4
    static const int gridDivisions[7];     // GRID SIZ: 1 2 4 8 16 32 64 segments per loop
    static const int recBars[6];           // 0 = free length
    static constexpr float phaseDivOff = 0.05f;   // PHASE / below this = off
    static constexpr double minRepeatSeconds = 0.001; // shortest repeat (PHASE / 15, stutter end) = 1 kHz tone
    /** PHASE / 0..15 -> repeat length: exponential from the full region down to minRepeatSeconds */
    static double phaseDivLength (double regionBeats, float amount, double beatsPerSec) noexcept
    {
        const double minLen = beatsPerSec > 0.0 ? minRepeatSeconds * beatsPerSec : regionBeats / 1024.0;
        if (amount < phaseDivOff || regionBeats <= minLen)
            return regionBeats;
        return regionBeats * std::pow (minLen / regionBeats, juce::jlimit (0.0, 1.0, (double) amount / 15.0));
    }

    void prepare (double sampleRate);
    void reset();

    struct Context
    {
        double playBeatStart = 0.0;   // beat used for playback (after friction)
        double playBps = 0.0;         // beats per sample for playback
        double masterBeatStart = 0.0; // real clock (used for recording)
        double masterBps = 0.0;
        bool playing = false;
        bool justStarted = false;
        bool anySolo = false;
        const float* inL = nullptr;   // live input (for recording / overdub)
        const float* inR = nullptr;
        const float* masterL = nullptr; // previous block of the master output (resampling)
        const float* masterR = nullptr;
        bool loopDeclick = true;
        int masterLatency = 0;          // samples the master copy is behind (one block)
    };

    struct Outputs
    {
        float *mixL, *mixR, *aL, *aR, *bL, *bR, *cL, *cR;
    };

    /** Audio thread. Adds the channel's output to the busses. */
    void process (const Context& ctx, int n, const Outputs& out) noexcept;

    // ---- recording control (message thread) --------------------------------
    /** Arms recording into `target` (allocated by the engine). */
    void armRecording (LoopData* target, bool freeLength);
    void requestStopRecording() { recStopRequested.store (true); }

    static constexpr int patternSteps = 32;
    static const double patternSpeeds[3];  // SPEED: 1/2, 1, 2
    /** "Rastas": random slice order – steps keep their slice, jump, or repeat the previous one. */
    static std::array<int, patternSteps> makeRandomPattern (float amount, juce::Random& rng);
    std::atomic<int> currentPatternStep { -1 };
    std::atomic<float> hotStart { 0.0f }, hotEnd { 1.0f }; // part currently playing (0..1), for the UI

    ChannelParams p;

    // ---- shared state ------------------------------------------------------
    std::atomic<LoopData*> active { nullptr };
    std::atomic<LoopData*> pending { nullptr };   // swapped in at next quantise boundary
    std::atomic<LoopData*> recTarget { nullptr };

    enum RecState { Idle = 0, Armed, Recording };
    std::atomic<int> recState { Idle };
    std::atomic<bool> recStopRequested { false };
    std::atomic<bool> recJustFinished { false };
    std::atomic<bool> recFreeLength { false };
    std::atomic<bool> recFromMaster { false }; // resample the master instead of the input
    std::atomic<int> recLatency { 0 };         // samples to compensate when a take finishes

    std::atomic<float> playPosition { -1.0f }; // 0..1 for UI, -1 = none
    std::atomic<float> recProgress { 0.0f };
    std::atomic<float> meter { 0.0f };

private:
    void processRecording (const Context& ctx, int i, double masterBeat) noexcept;

    double sr = 48000.0;
    MorphFilter filter;
    KillEq eq;
    float smoothedGain = 0.0f, smoothedX = 1.0f, smoothedY = 0.0f;
    float sPanL = 1.0f, sPanR = 1.0f, sSendA = 0.0f, sSendB = 0.0f, sSendC = 0.0f;
    int filterCounter = 0;
    bool filterActive = false;

    // crusher
    float holdL = 0, holdR = 0, holdPhase = 1.0f;

    // stutter
    bool stutWas = false;
    double stutAnchor = 0.0, stutPhase = 0.0, stutCur = 0.0, prevLb = 0.0;
    int stutRepeats = 0;
    // RND grid jumping
    long long rndLastSeg = LLONG_MIN;
    int rndPart = 0;
    juce::uint32 rngState = 0x9E3779B9u;

    // key-lock (tempo without pitch): WSOLA-style granular stretch
    struct Grain { double pos = 0.0; int age = 0; bool on = false; float tail = 1.0f; };
    std::array<Grain, 4> grains {};       // 2 overlapping + up to 2 fading tails after a jump
    int grainLen = 1920, grainTimer = 0;
    std::vector<float> grainWindow;      // precomputed Hann window (no cos() per sample)
    float klMix = 0.0f;
    bool klRunning = false;
    int nextGrain (double target, const LoopData& d) noexcept;

    // free-running (unsynced) mode
    double freeFrame = 0.0;

    // declick crossfade
    double prevFrame = -1.0, xfFrom = 0.0, prevInc = 0.0;
    int xfCount = 0, xfCur = 96;
    static constexpr int xfLen = 96;
    const LoopData* prevData = nullptr;

    // recording
    int recPos = 0;
    double recStartBeat = 0.0, recEndBeat = -1.0;
};

} // namespace lr
