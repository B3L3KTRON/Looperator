#include "MidiMap.h"

namespace lr
{
juce::String MidiMap::describe (const Mapping& m)
{
    return (m.type == CC ? "CC " : "Note ") + juce::String (m.number) + " / Kanal " + juce::String (m.channel);
}

void MidiMap::apply (Mapping& m, int value, bool isNoteOff)
{
    auto& p = *m.param;
    const bool high = ! isNoteOff && value >= 64;
    const bool noteOn = m.type == Note && ! isNoteOff;

    if (m.relStep > 0.0f && m.type == CC && (p.kind == ParamKind::Continuous || p.kind == ParamKind::Choice))
    {
        const int ticks = value < 64 ? value : value - 128; // two's complement style
        if (ticks != 0)
            reg.set (p, p.get() + (float) ticks * m.relStep);
        return;
    }
    if (m.hold && p.kind == ParamKind::Toggle)
    {
        reg.set (p, m.type == Note ? (noteOn ? 1.0f : 0.0f) : (high ? 1.0f : 0.0f));
        return;
    }

    switch (p.kind)
    {
        case ParamKind::Continuous:
        case ParamKind::Choice:
            if (m.type == CC)
                reg.setNorm (p, value / 127.0f);
            else if (noteOn) // notes step through choices / jump continuous to velocity
                reg.setNorm (p, p.kind == ParamKind::Choice ? (p.getNorm() >= 0.999f ? 0.0f : p.toNorm (p.get() + 1.0f))
                                                            : value / 127.0f);
            break;

        case ParamKind::Toggle:
            if (m.type == CC && m.absolute)
                reg.set (p, high ? 1.0f : 0.0f);
            else if (m.type == Note ? noteOn : (high && ! m.lastHigh))
                reg.set (p, p.on() ? 0.0f : 1.0f);
            break;

        case ParamKind::Momentary:
            reg.set (p, m.type == Note ? (noteOn ? 1.0f : 0.0f) : (high ? 1.0f : 0.0f));
            break;

        case ParamKind::Action:
            if (m.type == CC && m.absolute)
                reg.set (p, 1.0f); // latching button: every press sends a new value
            else if (m.type == Note ? noteOn : (high && ! m.lastHigh))
                reg.set (p, 1.0f);
            break;
    }
    if (m.type == CC)
        m.lastHigh = high;
}

bool MidiMap::handle (const juce::MidiMessage& msg)
{
    const bool isCC = msg.isController();
    const bool isNoteOn = msg.isNoteOn();
    const bool isNoteOff = msg.isNoteOff();
    if (! isCC && ! isNoteOn && ! isNoteOff)
        return false;

    const int type = isCC ? CC : Note;
    const int number = isCC ? msg.getControllerNumber() : msg.getNoteNumber();
    const int channel = msg.getChannel();
    const int value = isCC ? msg.getControllerValue() : msg.getVelocity();

    // observe the most recently learned control (wizard uses this to detect button behaviour)
    if (channel == obsChannel.load() && type == obsType.load() && number == obsNumber.load())
    {
        if (isNoteOff || value < 64) obsLow.store (true);
        else obsHigh.store (true);
    }

    if (auto* target = learnTarget.load(); target != nullptr && (isCC || isNoteOn))
    {
        Mapping m;
        m.channel = channel; m.type = type; m.number = number; m.param = target;
        {
            const juce::ScopedLock sl (lock);
            Param* replaced = nullptr;
            for (auto& x : mappings)
                if (x.channel == channel && x.type == type && x.number == number && x.param != target)
                    replaced = x.param;
            lastReplaced.store (replaced);
            mappings.erase (std::remove_if (mappings.begin(), mappings.end(),
                                            [&] (const Mapping& x) { return x.channel == channel && x.type == type && x.number == number; }),
                            mappings.end());
            mappings.push_back (m);
        }
        obsChannel.store (channel); obsType.store (type); obsNumber.store (number);
        obsHigh.store (value >= 64); obsLow.store (value < 64); obsNote.store (type == Note);
        learnTarget.store (nullptr);
        learnCounter.fetch_add (1);
        auto desc = describe (m);
        juce::MessageManager::callAsync ([this, target, desc, guard = alive]
        {
            if (*guard && onLearned) // the map may be gone by the time the message arrives
                onLearned (target, desc);
        });
        return true;
    }

    bool consumed = false;
    const juce::ScopedLock sl (lock);
    for (auto& m : mappings)
    {
        if (m.channel == channel && m.type == type && m.number == number)
        {
            apply (m, value, isNoteOff);
            consumed = true;
        }
    }
    return consumed;
}

void MidiMap::addMapping (Param& p, bool isNote, int channel, int number, bool hold, float relStep)
{
    Mapping m;
    m.param = &p;
    m.type = isNote ? Note : CC;
    m.channel = juce::jlimit (1, 16, channel);
    m.number = juce::jlimit (0, 127, number);
    m.hold = hold;
    m.relStep = relStep;
    const juce::ScopedLock sl (lock);
    mappings.erase (std::remove_if (mappings.begin(), mappings.end(),
                                    [&] (const Mapping& x) { return x.channel == m.channel && x.type == m.type && x.number == m.number; }),
                    mappings.end());
    mappings.push_back (m);
}

void MidiMap::setAbsolute (const Param* p, bool absolute)
{
    const juce::ScopedLock sl (lock);
    for (auto& m : mappings)
        if (m.param == p)
            m.absolute = absolute;
}

void MidiMap::removeMappingsFor (const Param* p)
{
    const juce::ScopedLock sl (lock);
    mappings.erase (std::remove_if (mappings.begin(), mappings.end(), [p] (const Mapping& m) { return m.param == p; }),
                    mappings.end());
}

juce::String MidiMap::describeMappingFor (const Param* p) const
{
    const juce::ScopedLock sl (lock);
    juce::StringArray parts;
    for (auto& m : mappings)
        if (m.param == p)
            parts.add (describe (m));
    return parts.joinIntoString (", ");
}

int MidiMap::getNumMappings() const
{
    const juce::ScopedLock sl (lock);
    return (int) mappings.size();
}

void MidiMap::clear()
{
    const juce::ScopedLock sl (lock);
    mappings.clear();
}

juce::var MidiMap::toVar() const
{
    const juce::ScopedLock sl (lock);
    juce::Array<juce::var> arr;
    for (auto& m : mappings)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("param", m.param->id);
        o->setProperty ("type", m.type == CC ? "cc" : "note");
        o->setProperty ("number", m.number);
        o->setProperty ("channel", m.channel);
        if (m.absolute)
            o->setProperty ("absolute", true);
        if (m.hold)
            o->setProperty ("hold", true);
        if (m.relStep > 0.0f)
            o->setProperty ("relStep", m.relStep);
        arr.add (juce::var (o));
    }
    return arr;
}

void MidiMap::fromVar (const juce::var& v)
{
    const juce::ScopedLock sl (lock);
    mappings.clear();
    if (auto* arr = v.getArray())
    {
        for (auto& item : *arr)
        {
            auto* p = reg.find (item["param"].toString());
            if (p == nullptr)
                continue;
            Mapping m;
            m.param = p;
            m.type = item["type"].toString() == "note" ? Note : CC;
            m.number = juce::jlimit (0, 127, (int) item["number"]);
            m.channel = juce::jlimit (1, 16, (int) item["channel"]);
            m.absolute = (bool) item["absolute"];
            m.hold = (bool) item["hold"];
            m.relStep = (float) (double) item.getProperty ("relStep", 0.0);
            mappings.push_back (m);
        }
    }
}

bool MidiMap::saveTo (const juce::File& f) const
{
    f.getParentDirectory().createDirectory();
    return f.replaceWithText (juce::JSON::toString (toVar()));
}

bool MidiMap::loadFrom (const juce::File& f)
{
    if (! f.existsAsFile())
        return false;
    auto v = juce::JSON::parse (f);
    if (! v.isArray())
        return false;
    fromVar (v);
    return true;
}

} // namespace lr
