#include "SceneStore.h"
#include "../Engine/LoopData.h"
#include "../Engine/Params.h"
#include <algorithm>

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

//==============================================================================
bool DschihadImport::isAudioName (const juce::String& t)
{
    const auto ext = t.fromLastOccurrenceOf (".", false, false).toLowerCase();
    return t.containsChar ('.') && (ext == "aif" || ext == "aiff" || ext == "wav" || ext == "mp3" || ext == "sd2" || ext == "caf");
}

std::vector<DschihadImport::Entry> DschihadImport::parseColl (const juce::String& text)
{
    // Max coll text: entries end with ';', key and data separated by ','; symbols may be quoted
    // or contain backslash-escaped spaces.
    std::vector<Entry> out;
    juce::String cur;
    bool inQuote = false;
    auto flush = [&out] (const juce::String& raw)
    {
        auto e = raw.trim();
        if (e.isEmpty() || ! e.containsChar (','))
            return;
        Entry en;
        en.index = e.upToFirstOccurrenceOf (",", false, false).trim().getIntValue();
        const auto data = e.fromFirstOccurrenceOf (",", false, false);
        // tokenise
        juce::StringArray tok;
        juce::String t;
        bool q = false, esc = false;
        for (auto c : data)
        {
            if (esc) { t << juce::String::charToString (c); esc = false; continue; }
            if (c == '\\') { esc = true; continue; }
            if (c == '"') { q = ! q; continue; }
            if (! q && (c == ' ' || c == '\t' || c == '\n' || c == '\r'))
            {
                if (t.isNotEmpty()) tok.add (t);
                t.clear();
                continue;
            }
            t << juce::String::charToString (c);
        }
        if (t.isNotEmpty()) tok.add (t);
        for (auto& x : tok)
        {
            const bool numeric = x.containsOnly ("-0123456789.,");
            if (isAudioName (x))
                en.audio.add (x);
            else if (! numeric && en.name.isEmpty())
                en.name = x;
            else if (numeric && en.tempo == 0.0 && en.name.isNotEmpty())
            {
                const double v = x.replaceCharacter (',', '.').getDoubleValue();
                if (v >= 40.0 && v <= 300.0)
                    en.tempo = v;
            }
        }
        if (en.name.isNotEmpty() || ! en.audio.isEmpty())
            out.push_back (en);
    };
    for (auto c : text)
    {
        if (c == '"') inQuote = ! inQuote;
        if (c == ';' && ! inQuote) { flush (cur); cur.clear(); continue; }
        cur << juce::String::charToString (c);
    }
    flush (cur);
    return out;
}

std::vector<Scene> DschihadImport::toScenes (const juce::File& setFile, juce::String& report)
{
    std::vector<Scene> scenes;
    const auto entries = parseColl (setFile.loadFileAsString());
    if (setFile.getSize() == 0)
    {
        report = U8 ("Die Datei ist leer (0 Byte) – beim Kopieren vom alten Mac ging der Inhalt verloren. "
                     "Bitte die Datei auf dem alten Mac zuerst als ZIP komprimieren.");
        return scenes;
    }
    auto scenesFromAudio = [] (const juce::String& name, double tempo, const juce::StringArray& audio)
    {
        Scene sc;
        sc.name = name;
        sc.tempo = tempo;
        for (int k = 0; k < juce::jmin (8, audio.size()); ++k)
            sc.slots[(size_t) k].file = audio[k];        // file names: resolved on load (loop folder search)
        for (int k = 8; k < juce::jmin (12, audio.size()); ++k)
            sc.drums[(size_t) (k - 8)] = audio[k];
        if (sc.tempo <= 0.0)
            sc.tempo = LoopData::detectBpmFromName (name);
        return sc;
    };

    int full = 0, byName = 0, missing = 0;
    // one file = one composition (all audio names of all entries in order)
    juce::StringArray allAudio;
    for (auto& e : entries) allAudio.addArray (e.audio);
    const bool singleComposition = ! allAudio.isEmpty() && std::all_of (entries.begin(), entries.end(), [] (const Entry& e) { return e.name.isEmpty(); });
    if (singleComposition)
    {
        scenes.push_back (scenesFromAudio (setFile.getFileNameWithoutExtension(), 0.0, allAudio));
        report = "1 Komposition importiert";
        return scenes;
    }

    for (auto& e : entries)
    {
        if (! e.audio.isEmpty())
        {
            scenes.push_back (scenesFromAudio (e.name.isNotEmpty() ? e.name : juce::String (e.index), e.tempo, e.audio));
            ++full;
            continue;
        }
        if (e.name.isEmpty() || e.name == "0")
            continue;
        // set list entry: look for a composition file with this name next to the set file
        juce::File comp;
        for (const auto& it : juce::RangedDirectoryIterator (setFile.getParentDirectory(), true, "*", juce::File::findFiles))
            if (it.getFile().getFileNameWithoutExtension().equalsIgnoreCase (e.name)) { comp = it.getFile(); break; }
        juce::StringArray audio;
        if (comp.existsAsFile())
            for (auto& ce : parseColl (comp.loadFileAsString()))
                audio.addArray (ce.audio);
        scenes.push_back (scenesFromAudio (e.name, e.tempo, audio));
        if (audio.isEmpty()) ++missing; else ++byName;
    }
    report = juce::String ((int) scenes.size()) + " Kompositionen importiert";
    if (missing > 0)
        report << U8 (" – bei ") << missing << U8 (" fehlen die Loop-Angaben (nur Name/Tempo)");
    juce::ignoreUnused (full, byName);
    return scenes;
}

} // namespace lr

