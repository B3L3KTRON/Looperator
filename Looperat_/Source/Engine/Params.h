#pragma once
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

/** UTF-8 string literal -> juce::String (plain char* literals are treated as ASCII by JUCE). */
#define U8(s) juce::String (juce::CharPointer_UTF8 (s))

namespace lr
{
/** How a parameter behaves when controlled from UI, MIDI or OSC. */
enum class ParamKind
{
    Continuous, // knob / fader
    Choice,     // integer index into `choices`
    Toggle,     // latching on/off
    Momentary,  // on while held (stutter etc.)
    Action      // one-shot trigger (panic, rec, next scene ...)
};

struct Param
{
    juce::String id, name;
    ParamKind kind = ParamKind::Continuous;
    float min = 0.0f, max = 1.0f, def = 0.0f;
    juce::StringArray choices;
    juce::StringArray oscAliases; // e.g. legacy Dschihad/Lemur addresses
    bool storedInScene = true;
    std::function<juce::String (float)> toText; // optional display format

    std::atomic<float> value { 0.0f };

    float get() const noexcept { return value.load (std::memory_order_relaxed); }
    bool on() const noexcept { return get() > 0.5f; }
    int getIndex() const noexcept { return juce::roundToInt (get()); }

    float toNorm (float v) const noexcept;
    float fromNorm (float n) const noexcept;
    float getNorm() const noexcept { return toNorm (get()); }
    juce::String getText() const;
};

/** Central, thread-safe parameter registry.
    Values are atomics so audio, MIDI, OSC and UI threads can all read/write them.
    Actions are delivered to `onAction` on the message thread. */
class ParamRegistry
{
public:
    ParamRegistry() = default;
    ~ParamRegistry() { *alive = false; }
    Param& addContinuous (const juce::String& id, const juce::String& name, float min, float max, float def);
    Param& addChoice (const juce::String& id, const juce::String& name, const juce::StringArray& choices, int def);
    Param& addToggle (const juce::String& id, const juce::String& name, bool def = false);
    Param& addMomentary (const juce::String& id, const juce::String& name);
    Param& addAction (const juce::String& id, const juce::String& name);

    Param* find (const juce::String& id) const;
    Param& operator[] (const juce::String& id) const;

    /** Set a plain value (any thread). Actions fire when v > 0.5. */
    void set (Param& p, float v);
    void set (const juce::String& id, float v);
    void setNorm (Param& p, float norm) { set (p, p.fromNorm (norm)); }

    void resetToDefaults (bool sceneParamsOnly);

    const std::vector<std::unique_ptr<Param>>& all() const noexcept { return params; }

    /** Called on the message thread whenever an Action param is triggered. */
    std::function<void (const juce::String& actionId)> onAction;

    /** Monotonic counter bumped by every set(); UIs can use it to skip work. */
    std::atomic<uint32_t> changeCounter { 0 };

private:
    Param& add (std::unique_ptr<Param> p);
    std::vector<std::unique_ptr<Param>> params;
    std::unordered_map<std::string, Param*> byId;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

} // namespace lr
