#include "SceneStore.h"

namespace lr
{
juce::var Scene::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("name", name);
    o->setProperty ("tempo", tempo);

    juce::Array<juce::var> slotArr;
    for (auto& s : slots)
    {
        auto* so = new juce::DynamicObject();
        so->setProperty ("file", s.file);
        so->setProperty ("beats", s.beats);
        slotArr.add (juce::var (so));
    }
    o->setProperty ("slots", slotArr);
    juce::Array<juce::var> drumArr;
    for (auto& d : drums)
        drumArr.add (d);
    o->setProperty ("drums", drumArr);

    auto* po = new juce::DynamicObject();
    for (auto& [k, v] : params)
        po->setProperty (juce::Identifier (k), v);
    o->setProperty ("params", juce::var (po));
    return juce::var (o);
}

Scene Scene::fromVar (const juce::var& v)
{
    Scene s;
    s.name = v["name"].toString();
    s.tempo = (double) v["tempo"];
    if (auto* arr = v["slots"].getArray())
        for (int i = 0; i < juce::jmin (8, arr->size()); ++i)
        {
            s.slots[(size_t) i].file = (*arr)[i]["file"].toString();
            s.slots[(size_t) i].beats = (double) (*arr)[i]["beats"];
        }
    if (auto* da = v["drums"].getArray())
        for (int i = 0; i < juce::jmin (4, da->size()); ++i)
            s.drums[(size_t) i] = (*da)[i].toString();
    if (auto* po = v["params"].getDynamicObject())
        for (auto& prop : po->getProperties())
            s.params[prop.name.toString()] = (float) prop.value;
    return s;
}

bool SceneStore::load (const juce::File& f)
{
    if (! f.existsAsFile())
        return false;
    auto v = juce::JSON::parse (f);
    auto* arr = v["scenes"].getArray();
    if (arr == nullptr)
        return false;
    scenes.clear();
    for (auto& item : *arr)
        scenes.push_back (Scene::fromVar (item));
    file = f;
    current = queued = -1;
    return true;
}

bool SceneStore::save() const
{
    if (file == juce::File())
        return false;
    juce::Array<juce::var> arr;
    for (auto& s : scenes)
        arr.add (s.toVar());
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "looperat-setlist");
    root->setProperty ("version", 1);
    root->setProperty ("scenes", arr);
    file.getParentDirectory().createDirectory();
    return file.replaceWithText (juce::JSON::toString (juce::var (root)));
}

bool SceneStore::saveAs (const juce::File& f)
{
    file = f;
    return save();
}

juce::File SceneStore::baseDir()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Looperat");
}
juce::File SceneStore::loopsDir()      { return baseDir().getChildFile ("Loops"); }
juce::File SceneStore::setsDir()       { return baseDir().getChildFile ("Sets"); }
juce::File SceneStore::recordingsDir() { return baseDir().getChildFile ("Recordings"); }
juce::File SceneStore::mixdownDir()    { return baseDir().getChildFile ("Mixdowns"); }
juce::File SceneStore::settingsDir()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
#if JUCE_MAC
        .getChildFile ("Application Support")
#endif
        .getChildFile ("Looperat");
}

void SceneStore::createFolders()
{
    for (auto d : { loopsDir(), setsDir(), recordingsDir(), mixdownDir(), settingsDir() })
        d.createDirectory();
}

} // namespace lr
