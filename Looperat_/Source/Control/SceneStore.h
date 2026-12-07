#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <map>
#include <vector>

namespace lr
{
/** A snapshot of all 8 channels: which loop is in which slot + every scene parameter.
    Equivalent to a Dschihad preset ("RECALL PRESET" / "STORE!"). */
struct Scene
{
    juce::String name;
    double tempo = 0.0; // 0 = keep current tempo
    struct Slot
    {
        juce::String file;  // absolute path (empty = empty slot)
        double beats = 0.0; // musical length override (0 = auto)
    };
    std::array<Slot, 8> slots;
    std::array<juce::String, 4> drums; // drum sample files ("" = built-in kit)
    std::map<juce::String, float> params;

    juce::var toVar() const;
    static Scene fromVar (const juce::var& v);
};

/** Reads old !DSCHIHAD set/composition files (Max "coll" text: `1, name 130 info;`).
    Entries that name audio files become full compositions (first 8 = channels, next 4 = drums);
    entries with only a name (+ tempo) are looked up as composition files of that name next to
    the set file. */
struct DschihadImport
{
    struct Entry { int index = 0; juce::String name; double tempo = 0.0; juce::StringArray audio; };
    static std::vector<Entry> parseColl (const juce::String& text);
    static std::vector<Scene> toScenes (const juce::File& setFile, juce::String& report);
    static bool isAudioName (const juce::String& t);
};

/** A setlist: ordered list of scenes in one JSON file (Dschihad's track menu). */
class SceneStore
{
public:
    std::vector<Scene> scenes;
    juce::File file;
    int current = -1;
    int queued = -1;

    bool load (const juce::File& f);
    bool save() const;
    bool saveAs (const juce::File& f);

    static juce::File baseDir();        // ~/Music/Looperat
    static juce::File loopsDir();       // ~/Music/Looperat/Loops
    static juce::File setsDir();        // ~/Music/Looperat/Sets
    static juce::File recordingsDir();  // ~/Music/Looperat/Recordings (live recorded loops)
    static juce::File mixdownDir();     // ~/Music/Looperat/Mixdowns  (output recordings)
    static juce::File settingsDir();    // ~/Library/Application Support/Looperat
    static void createFolders();
};

} // namespace lr
