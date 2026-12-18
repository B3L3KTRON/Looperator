#pragma once
#include "Engine/Params.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>

namespace lr
{
/** MIDI learn + mapping table. Any CC or note can drive any parameter. */
class MidiMap
{
public:
    explicit MidiMap (ParamRegistry& r) : reg (r) {}
    ~MidiMap() { *alive = false; }

    /** MIDI thread. Returns true if the message was consumed (learn or mapping). */
    bool handle (const juce::MidiMessage& m);

    void startLearn (Param* target) { learnTarget.store (target); }
    void cancelLearn()              { learnTarget.store (nullptr); }
    Param* getLearnTarget() const   { return learnTarget.load(); }

    /** Message thread: called after a mapping was learned. */
    std::function<void (Param*, const juce::String& description)> onLearned;

    void removeMappingsFor (const Param* p);

    // ---- support for the controller wizard ---------------------------------
    /** Incremented every time a mapping is learned. */
    std::atomic<int> learnCounter { 0 };
    /** Param that lost its mapping because the same control was learned again (or nullptr). */
    std::atomic<Param*> lastReplaced { nullptr };
    /** Since the last learn: did the learned control send a high (>=64) and/or a low value? */
    bool lastLearnedSentHigh() const { return obsHigh.load(); }
    bool lastLearnedSentLow() const  { return obsLow.load(); }
    bool lastLearnedWasNote() const  { return obsNote.load(); }
    /** Switch the mapping(s) of `p` between edge mode (press/release buttons) and absolute mode (latching buttons). */
    void setAbsolute (const Param* p, bool absolute);
    juce::String describeMappingFor (const Param* p) const;
    int getNumMappings() const;
    void clear();

    /** Fixed mapping from a controller profile (e.g. APC40).
        hold: toggle params follow the button (on while pressed). relStep: relative CC encoder,
        each tick moves the parameter by relStep (in its own units). */
    void addMapping (Param& p, bool isNote, int channel, int number, bool hold = false, float relStep = 0.0f);

    juce::var toVar() const;
    void fromVar (const juce::var& v);
    bool saveTo (const juce::File& f) const;
    bool loadFrom (const juce::File& f);

private:
    enum Type { CC = 0, Note = 1 };
    struct Mapping
    {
        int channel = 1, type = CC, number = 0;
        Param* param = nullptr;
        bool lastHigh = false;
        bool absolute = false; // latching hardware buttons: value itself is the state
        bool hold = false;     // toggle param on only while the button is held
        float relStep = 0.0f;  // > 0: relative encoder (1..63 up, 65..127 down)
    };

    static juce::String describe (const Mapping& m);
    void apply (Mapping& m, int value, bool isNoteOff);

    ParamRegistry& reg;
    std::vector<Mapping> mappings;
    juce::CriticalSection lock;
    std::atomic<Param*> learnTarget { nullptr };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<int> obsChannel { -1 }, obsType { -1 }, obsNumber { -1 };
    std::atomic<bool> obsHigh { false }, obsLow { false }, obsNote { false };
};

} // namespace lr
