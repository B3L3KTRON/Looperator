#pragma once
#include "Params.h"
#include "Clock.h"
#include "LoopChannel.h"
#include "Effects.h"
#include "DrumSeq.h"
#include "Control/MidiMap.h"
#include "Control/OscControl.h"
#include "Control/SceneStore.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace lr
{
/** The whole looper: 8 channels, clock, FX busses, recording, control, scenes. */
class Engine : public juce::AudioIODeviceCallback,
               public juce::MidiInputCallback,
               private juce::Timer
{
public:
    static constexpr int numChannels = 8;

    Engine();
    ~Engine() override;

    // ---- core objects --------------------------------------------------------
    ParamRegistry params;
    Clock clock;
    MidiMap midiMap { params };
    OscControl osc { params };
    SceneStore scenes;
    juce::AudioDeviceManager deviceManager;
    juce::AudioFormatManager formats;

    /** App start: opens audio/MIDI devices (restoring saved state) and loads settings. */
    void initialiseDevices();
    void saveSettings();

    // ---- audio (also usable offline for tests) ------------------------------
    void prepare (double sampleRate, int maxBlockSize);
    void processBlock (const float* const* in, int numIn, float* const* out, int numOut, int numSamples);
    double getSampleRate() const { return sampleRate; }

    // ---- channel operations (message thread) ---------------------------------
    void loadFile (int ch, const juce::File& f, double beatsOverride = 0.0);
    void resetPad();
    // ---- live safety ----------------------------------------------------------------
    bool autosave();              // current state -> autosave.json (message thread)
    bool restoreAutosave();       // load the autosaved state
    bool markRunning();           // true = the previous session crashed
    void markCleanExit();
    static juce::File autosaveFile();
    static juce::File runningFlagFile();
    std::atomic<int> overloadCount { 0 }; // audio blocks that (nearly) missed their deadline
    bool blockedByLock();         // LOCK on: refuses destructive actions (load / clear / delete)
    void randomiseDrums(); // drum dice: new groove on every press // PAD CLR: drawn trail, X/Y and echoes back to zero
    bool saveSetlistAs (const juce::File& f); // "write mastercomp"
    /** Collect all: setlist + every loop / drum sample it uses (incl. live recordings and the
        current state) -> one .looperat file (zip) with relative paths. */
    bool exportPackage (const juce::File& dest, juce::String& report);
    /** Unpacks a .looperat file into Sets/<name>/ and opens its setlist – samples load from there. */
    bool importPackage (const juce::File& pkg, juce::String& report);
    void randomisePattern (int ch);
    void resetPattern (int ch);
    void setLoop (int ch, std::unique_ptr<LoopData> d) { channels[(size_t) ch]->active.store (adopt (std::move (d))); }
    void armOrStopRecording (int ch, bool fromMaster = false);
    void loadDrumSample (int voice, const juce::File& f);
    void setBuiltinDrum (int voice);
    DrumSeq& getDrums() { return drums; }
    int getSelectedChannel() const { return juce::jlimit (0, numChannels - 1, params["sel"].getIndex()); }

    /** Tempo shortcut buttons (as in the original: 77.875 · 111 · 126 · 127 · 130 · 142.8 · 154.75). */
    std::array<float, 7> tempoPresets { 77.875f, 111.0f, 126.0f, 127.0f, 130.0f, 142.8f, 154.75f };
    void clearChannel (int ch);
    void changeLength (int ch, double factor);
    bool saveChannelLoop (int ch, const juce::File& f);
    LoopChannel& getChannel (int ch) { return *channels[(size_t) ch]; }
    LoopData* getLoop (int ch) const { return channels[(size_t) ch]->active.load(); }
    bool isLoading (int ch) const { return loadingCount[(size_t) ch].load() > 0; }

    // ---- scenes -----------------------------------------------------------------
    Scene captureScene (const juce::String& name);
    void storeNewScene (const juce::String& name);
    void overwriteScene (int index);
    void launchScene (int index);
    /** what to take from a scene: bits 0-7 = channels, bit 8 = drums, bit 9 = tempo + global FX */
    static constexpr juce::uint32 loadAllMask = 0x3ff, loadDrumsBit = 1u << 8, loadGlobalsBit = 1u << 9;
    void launchSceneData (const Scene& sc, int index, juce::uint32 mask = loadAllMask);
    /** preset browser: picking only selects; LOAD ALL or a channel tile (1-8, D) loads */
    void pickScene (int index);
    int getPickedScene() const noexcept { return pickedScene; }
    void loadPicked (juce::uint32 mask);
    void deleteScene (int index);
    void moveScene (int index, int delta);
    void newSetlist (const juce::File& f);
    bool openSetlist (const juce::File& f);

    // ---- misc -------------------------------------------------------------------
    void panic();
    bool startOutputRecording();
    void stopOutputRecording();
    bool isOutputRecording() const { return outputRecording.load(); }
    juce::File getLastMixdown() const { return lastMixdown; }
    /** Stems: 8 channels + Drums + Input + FX returns, pre master (comp/limiter/fader).
        Their sum equals the mix before the master section. */
    static constexpr int numStems = 11;
    static juce::String stemName (int i);

    juce::File loopsRoot = SceneStore::loopsDir(); // loop browser root (persisted)

    /** Finds a loop stored in a composition even if it was moved (new Mac, other disk):
        same path → same file name next to the setlist → in the loop browser folder → in ~/Music/Looperat.
        Also accepts the same name with another audio extension (.aif ↔ .wav). */
    juce::File resolveAudioFile (const juce::String& storedPath);

    void setMidiClockOutput (const juce::String& deviceIdentifier);
    juce::String getMidiClockOutputId() const { return clockOutId; }

    /** Status / error messages for the UI (message thread). */
    std::function<void (const juce::String&)> onStatus;
    /** Something about loops or scenes changed (message thread). */
    std::function<void()> onContentChanged;

    // ---- meters -----------------------------------------------------------------
    std::atomic<float> meterL { 0.0f }, meterR { 0.0f }, inputMeter { 0.0f };
    std::atomic<float> limiterGr { 0.0f };
    std::atomic<float> padActivity { 0.0f };
    BusCompressor compressor; // master bus compressor (UI reads GR / history)
    MasterLimiter limiter;    // master limiter (UI reads GR / true peak / loudness)
    std::atomic<bool> sceneSwapPending { false };

    // ---- AudioIODeviceCallback ----------------------------------------------------
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    // ---- MidiInputCallback ------------------------------------------------------
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m) override;

    /** Message-thread housekeeping (also called by tests). */
    void runHousekeeping();

private:
    void defineParams();
    void handleAction (const juce::String& id);
    void timerCallback() override { runHousekeeping(); }
    LoopData* adopt (std::unique_ptr<LoopData> d);
    void collectGarbage();
    void status (const juce::String& s) { if (onStatus) onStatus (s); }
    void processChunk (const float* const* in, int numIn, float* const* out, int numOut, int n);
    void applyClockSettings();

    double sampleRate = 48000.0;
    int maxBlock = 512;
    double outputLatency = 0.0;

    std::array<std::unique_ptr<LoopChannel>, numChannels> channels;
    std::array<std::atomic<int>, numChannels> loadingCount {};
    std::array<int, numChannels> loadGeneration {};

    DrumSeq drums;
    juce::AudioBuffer<float> prevMaster;
    int prevMasterSamples = 0, inputLatencySamples = 0, outputLatencySamples = 0;
    std::array<juce::String, DrumSeq::numVoices> drumFiles; // empty = built-in sound

    PadDelay padDelay;
    RandomDelay randomDelay;
    BandDelay bandDelay;
    ReverbFx reverb;

    juce::AudioBuffer<float> mixBus, sendA, sendB, sendC, scratch, inputBuf;
    juce::MidiBuffer clockOutBuffer;

    // playback clock with "friction" (tape-brake)
    double playBeat = 0.0, frictionRate = 1.0;
    bool frictionActive = false;
    float lastPlayParam = -1.0f, lastTempoParam = -1.0f;

    // loop memory management
    struct Owned
    {
        std::unique_ptr<LoopData> data;
        juce::int64 retiredAtBlock = -1;
    };
    std::vector<Owned> pool;
    std::atomic<juce::int64> blockCounter { 0 };

    // scene swap prepared by the message thread, executed by the audio thread
    std::vector<std::pair<Param*, float>> pendingSceneParams;
    std::atomic<bool> pendingSceneParamsReady { false };
    int pendingSceneIndex = -1;
    int sceneLoadsOutstanding = 0;
    int sceneLoadGeneration = 0;
    std::array<int, 8> chanLoadGen {};      // per channel: newest load wins
    std::array<bool, 8> chanLoading {};
    int pickedScene = -1;
    std::atomic<bool> sceneSwappedFlag { false };

    // output recording
    juce::TimeSliceThread writerThread { "Looperat Recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> threadedWriter;
    std::array<std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>, numStems> stemWriters;
    std::atomic<bool> stemsActive { false };
    juce::AudioBuffer<float> stemBuf; // numStems * 2 channels
    juce::SpinLock writerLock;
    std::atomic<bool> outputRecording { false };
    juce::File lastMixdown;

    // MIDI clock out
    std::unique_ptr<juce::MidiOutput> clockOut;
    juce::MidiBuffer drumMidiBuffer; // drum notes of the current block (audio thread)
    juce::SpinLock clockOutLock;
    juce::String clockOutId;

    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> audioRunning { false };
    std::atomic<bool> fxResetRequested { false };
    std::atomic<bool> padResetRequested { false };
public:
    std::atomic<int> padResetCounter { 0 }; // UI watches this to clear the drawn trail
private:
    juce::SpinLock sceneLock;
    int housekeepingTick = 0;

    // cached parameters used on the audio thread (no map lookups there)
    Param* g_declick = nullptr;
    Param *g_pad_time = nullptr, *g_pad_x = nullptr, *g_pad_y = nullptr, *g_pad_pan = nullptr,
          *g_pad_vol = nullptr, *g_pad_touch = nullptr, *g_pad_hold = nullptr;
    Param *g_lim_gain = nullptr, *g_lim_ceil = nullptr, *g_lim_rel = nullptr, *g_lim_look = nullptr, *g_lim_link = nullptr;
    Param *g_comp_on = nullptr, *g_comp_thr = nullptr, *g_comp_ratio = nullptr, *g_comp_att = nullptr, *g_comp_rel = nullptr,
          *g_comp_knee = nullptr, *g_comp_makeup = nullptr, *g_comp_mix = nullptr, *g_comp_hpf = nullptr;
    Param *g_bdl_fb = nullptr, *g_bdl_freq = nullptr, *g_bdl_ret = nullptr, *g_bdl_time = nullptr, *g_clockOut = nullptr, *g_friction = nullptr, *g_in_mon = nullptr, *g_in_sendA = nullptr, *g_in_sendB = nullptr, *g_in_sendC = nullptr, *g_limiter = nullptr, *g_master = nullptr, *g_play = nullptr, *g_quant = nullptr, *g_rdl_fb = nullptr, *g_rdl_freeze = nullptr, *g_rdl_noTrip = nullptr, *g_rdl_rand = nullptr, *g_rdl_ret = nullptr, *g_rev_damp = nullptr, *g_rev_ret = nullptr, *g_rev_size = nullptr, *g_tempo = nullptr;

    juce::ThreadPool loaderPool { 2 };
    juce::Random rng;
    int lastClockSource = -1;
    bool lastRecOut = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Engine)
};

} // namespace lr
