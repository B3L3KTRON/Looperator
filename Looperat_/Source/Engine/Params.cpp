#include "Params.h"

namespace lr
{
float Param::toNorm (float v) const noexcept
{
    if (max <= min)
        return 0.0f;
    return juce::jlimit (0.0f, 1.0f, (v - min) / (max - min));
}

float Param::fromNorm (float n) const noexcept
{
    n = juce::jlimit (0.0f, 1.0f, n);
    auto v = min + n * (max - min);
    if (kind == ParamKind::Choice)
        return (float) juce::roundToInt (v);
    if (kind == ParamKind::Toggle || kind == ParamKind::Momentary || kind == ParamKind::Action)
        return n > 0.5f ? 1.0f : 0.0f;
    return v;
}

juce::String Param::getText() const
{
    if (toText)
        return toText (get());
    switch (kind)
    {
        case ParamKind::Choice:    return choices[juce::jlimit (0, choices.size() - 1, getIndex())];
        case ParamKind::Toggle:
        case ParamKind::Momentary:
        case ParamKind::Action:    return on() ? "ON" : "OFF";
        case ParamKind::Continuous:
        default:                   return juce::String (get(), 2);
    }
}

Param& ParamRegistry::add (std::unique_ptr<Param> p)
{
    p->value.store (p->def);
    auto* raw = p.get();
    jassert (byId.find (raw->id.toStdString()) == byId.end());
    byId[raw->id.toStdString()] = raw;
    params.push_back (std::move (p));
    return *raw;
}

Param& ParamRegistry::addContinuous (const juce::String& id, const juce::String& name, float mn, float mx, float def)
{
    auto p = std::make_unique<Param>();
    p->id = id; p->name = name; p->kind = ParamKind::Continuous;
    p->min = mn; p->max = mx; p->def = def;
    return add (std::move (p));
}

Param& ParamRegistry::addChoice (const juce::String& id, const juce::String& name, const juce::StringArray& ch, int def)
{
    auto p = std::make_unique<Param>();
    p->id = id; p->name = name; p->kind = ParamKind::Choice;
    p->choices = ch; p->min = 0.0f; p->max = (float) juce::jmax (1, ch.size() - 1); p->def = (float) def;
    return add (std::move (p));
}

Param& ParamRegistry::addToggle (const juce::String& id, const juce::String& name, bool def)
{
    auto p = std::make_unique<Param>();
    p->id = id; p->name = name; p->kind = ParamKind::Toggle; p->def = def ? 1.0f : 0.0f;
    return add (std::move (p));
}

Param& ParamRegistry::addMomentary (const juce::String& id, const juce::String& name)
{
    auto p = std::make_unique<Param>();
    p->id = id; p->name = name; p->kind = ParamKind::Momentary; p->storedInScene = false;
    return add (std::move (p));
}

Param& ParamRegistry::addAction (const juce::String& id, const juce::String& name)
{
    auto p = std::make_unique<Param>();
    p->id = id; p->name = name; p->kind = ParamKind::Action; p->storedInScene = false;
    return add (std::move (p));
}

Param* ParamRegistry::find (const juce::String& id) const
{
    auto it = byId.find (id.toStdString());
    return it == byId.end() ? nullptr : it->second;
}

Param& ParamRegistry::operator[] (const juce::String& id) const
{
    auto* p = find (id);
    jassert (p != nullptr);
    return *p;
}

void ParamRegistry::set (const juce::String& id, float v)
{
    if (auto* p = find (id))
        set (*p, v);
}

void ParamRegistry::set (Param& p, float v)
{
    if (p.kind == ParamKind::Action)
    {
        if (v > 0.5f && onAction != nullptr)
        {
            auto id = p.id;
            if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
                && juce::MessageManager::getInstance()->isThisTheMessageThread())
                onAction (id);
            else
                juce::MessageManager::callAsync ([this, id, guard = alive] { if (*guard && onAction) onAction (id); });
        }
        return;
    }

    v = juce::jlimit (p.min, p.max, v);
    if (p.kind == ParamKind::Choice)
        v = (float) juce::roundToInt (v);
    p.value.store (v, std::memory_order_relaxed);
    changeCounter.fetch_add (1, std::memory_order_relaxed);
}

void ParamRegistry::resetToDefaults (bool sceneParamsOnly)
{
    for (auto& p : params)
        if (p->kind != ParamKind::Action && (! sceneParamsOnly || p->storedInScene))
            p->value.store (p->def);
    changeCounter.fetch_add (1);
}

} // namespace lr
