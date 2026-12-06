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
