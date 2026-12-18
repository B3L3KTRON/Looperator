#include "MainComponent.h"
#include "CompressorPanel.h"
#include "LimiterPanel.h"
#include "SettingsPanel.h"
#include "ControllerWizard.h"

namespace lr
{
using namespace MaxColours;

juce::String maxNumberText (double v);
static juce::String chParam (int ch, const char* n) { return "ch" + juce::String (ch + 1) + "." + n; }

static void paintModule (juce::Graphics& g, juce::Rectangle<float> r, bool selected = false)
{
    g.setColour (selected ? moduleSel : module);
    g.fillRect (r);
    g.setColour (edge);
    g.drawRect (r, 1.0f);
    // light top/left bevel like the Max 4 panels
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 1, r.getRight() - 1);
    g.drawVerticalLine ((int) r.getX() + 1, r.getY() + 1, r.getBottom() - 1);
}

//==============================================================================
//==============================================================================
PresetTile::PresetTile (BindingHub& h, Param& action, int ch, juce::String l) : Bound (h, action), channel (ch), label (std::move (l)) {}

void PresetTile::refresh()
{
    const int p = hub.engine.getPickedScene(), c = hub.engine.scenes.current;
    if (p != shownPick || c != shownCurrent)
    {
        shownPick = p;
        shownCurrent = c;
        repaint();
    }
}

void PresetTile::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (down ? MaxColours::moduleSel : juce::Colour (0xff2b2a26));
    g.fillRect (r);
    // orange frame: a preset other than the playing one is picked -> click loads this track from it
    const int p = hub.engine.getPickedScene();
    if (p >= 0 && p != hub.engine.scenes.current)
    {
        g.setColour (MaxColours::moduleSel);
        g.drawRect (r, 1.5f);
    }
    g.setColour (juce::Colours::white);
    g.setFont (maxFont (12.0f, true));
    g.drawText (label, getLocalBounds(), juce::Justification::centred);
    paintLearnOutline (g, r);
}

juce::String PresetTile::getTooltip()
{
    auto& e = hub.engine;
    const int i = e.getPickedScene() >= 0 ? e.getPickedScene() : e.scenes.current;
    if (! juce::isPositiveAndBelow (i, (int) e.scenes.scenes.size()))
        return U8 ("Erst ein Preset wählen (RECALL PRESET / SETLIST), dann hier klicken = nur diese Spur laden");
    const auto& sc = e.scenes.scenes[(size_t) i];
    juce::String what;
    if (channel < 0)
        what = "Drums (Pattern + Samples)";
    else
    {
        const auto f = sc.slots[(size_t) channel].file;
        what = f.isEmpty() ? juce::String (U8 ("leer – Spur wird geleert"))
                           : f.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf (":", false, false);
    }
    return "Klick = " + (channel < 0 ? juce::String ("D") : "Spur " + juce::String (channel + 1)) + U8 (" laden aus „")
           + juce::String (i + 1) + " - " + sc.name + U8 ("“: ") + what;
}

void PresetTile::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return hub.showParamMenu (param, this);
    if (hub.learnMode)
    {
        hub.handleLearnClick (param);
        return;
    }
    down = true;
    repaint();
    hub.engine.params.set (param, 1.0f);
}

void PresetTile::mouseUp (const juce::MouseEvent&)
{
    down = false;
    repaint();
}

void MainComponent::applyApcSettings()
{
    auto& p = engine.params;
    const bool apcActive = p["ctl.profile"].getIndex() == 1;
    apc->setEnabled (apcActive && p["apc.on"].on(), p["apc.model"].getIndex() == 1 ? Apc40::Model::Mk2 : Apc40::Model::Mk1, p["apc.flip"].on());
    uc33.label = apcActive ? juce::String (p["apc.model"].getIndex() == 1 ? "APC40 mkII" : "APC40") : juce::String ("UC-33");
    uc33.toggled = apcActive;
    uc33.repaint();
}

juce::File MainComponent::controllerFile (int profile, bool mk2)
{
    return SceneStore::baseDir().getChildFile (profile == 0 ? "Controller-UC-33.json"
                                                             : (mk2 ? "Controller-APC40mkII.json" : "Controller-APC40.json"));
}

void MainComponent::switchController (int profile)
{
    auto& p = engine.params;
    const int cur = p["ctl.profile"].getIndex();
    const bool mk2 = p["apc.model"].getIndex() == 1;
    if (engine.midiMap.getNumMappings() > 0)
        engine.midiMap.saveTo (controllerFile (cur, mk2)); // keep the current controller's mapping
    p.set ("ctl.profile", (float) profile);
    const auto f = controllerFile (profile, mk2);
    if (f.existsAsFile())
        engine.midiMap.loadFrom (f);
    else if (profile == 1)
        Apc40::installMapping (engine, mk2 ? Apc40::Model::Mk2 : Apc40::Model::Mk1, p["apc.flip"].on());
    else
        engine.midiMap.clear();
    if (profile == 1)
        p.set ("apc.on", 1.0f);
    applyApcSettings();
    engine.saveSettings();
    if (engine.onStatus)
        engine.onStatus (profile == 0 && ! f.existsAsFile()
                             ? juce::String (U8 ("UC-33 ist noch nicht eingerichtet – ▾ → UC-33-Assistent"))
                             : U8 ("Controller: ") + uc33.label + U8 (" aktiv (") + juce::String (engine.midiMap.getNumMappings()) + " Zuordnungen)");
}

void MainComponent::showControllerMenu()
{
    auto& p = engine.params;
    Apc40::Model detected = Apc40::Model::Mk2;
    const bool found = Apc40::detect (detected);
    juce::PopupMenu m;
    m.addSectionHeader ("Controller");
    m.addItem (7, U8 ("Aktiv: M-Audio UC-33"), true, p["ctl.profile"].getIndex() == 0);
    m.addItem (8, U8 ("Aktiv: Akai APC40"), true, p["ctl.profile"].getIndex() == 1);
    m.addSeparator();
    m.addItem (1, U8 ("M-Audio UC-33 – Assistent …"));
    m.addSeparator();
    m.addSectionHeader (found ? U8 ("Akai APC40 – erkannt: ") + juce::String (detected == Apc40::Model::Mk2 ? "APC40 mkII" : "APC40")
                              : U8 ("Akai APC40 – nicht angeschlossen"));
    m.addItem (2, U8 ("APC40 mkII einrichten (Belegung + LEDs)"));
    m.addItem (3, U8 ("APC40 (erstes Modell) einrichten (Belegung + LEDs)"));
    m.addItem (4, U8 ("APC40-LEDs aktiv"), true, p["apc.on"].on());
    m.addItem (5, U8 ("mkII: Clip-Raster umdrehen (falls Reihen vertauscht)"), p["apc.model"].getIndex() == 1, p["apc.flip"].on());
    m.addItem (6, U8 ("Belegung anzeigen …"));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&uc33), [this, found, detected] (int r)
    {
        auto& prm = engine.params;
        auto install = [this] (Apc40::Model model)
        {
            auto& q = engine.params;
            if (engine.midiMap.getNumMappings() > 0) // keep what was there (UC-33 …) for switching back
                engine.midiMap.saveTo (controllerFile (q["ctl.profile"].getIndex(), q["apc.model"].getIndex() == 1));
            q.set ("apc.model", model == Apc40::Model::Mk2 ? 1.0f : 0.0f);
            q.set ("apc.on", 1.0f);
            q.set ("ctl.profile", 1.0f);
            Apc40::installMapping (engine, model, q["apc.flip"].on());
            applyApcSettings();
            engine.saveSettings();
            if (engine.onStatus)
                engine.onStatus (uc33.label + U8 (" eingerichtet – zurück zum UC-33 mit Klick auf den Controller-Knopf"));
        };
        if (r == 1)
        {
            if (prm["ctl.profile"].getIndex() != 0)
                switchController (0);
            openControllerWizard (engine);
        }
        else if (r == 2) install (Apc40::Model::Mk2);
        else if (r == 3) install (Apc40::Model::Mk1);
        else if (r == 4) { prm.set ("apc.on", prm["apc.on"].on() ? 0.0f : 1.0f); applyApcSettings(); engine.saveSettings(); }
        else if (r == 5)
        {
            prm.set ("apc.flip", prm["apc.flip"].on() ? 0.0f : 1.0f);
            if (prm["ctl.profile"].getIndex() == 1)
                Apc40::installMapping (engine, Apc40::Model::Mk2, prm["apc.flip"].on());
            applyApcSettings();
        }
        else if (r == 7 || r == 8) switchController (r - 7);
        else if (r == 6)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Akai APC40 – Belegung",
                                                    Apc40::describeLayout().replace (" · ", "\n"));
        juce::ignoreUnused (found, detected);
    });
}

void LoopIndex::rescan (const juce::File& root, juce::AudioFormatManager& formats)
{
    files.clear();
    if (! root.isDirectory())
        return;
    for (const auto& entry : juce::RangedDirectoryIterator (root, true, formats.getWildcardForAllFormats(), juce::File::findFiles))
    {
        files.add (entry.getFile());
        if (files.size() >= 2000)
            break;
    }
    struct ByPath { static int compareElements (const juce::File& a, const juce::File& b) { return a.getFullPathName().compareNatural (b.getFullPathName()); } };
    ByPath cmp;
    files.sort (cmp);
}

//==============================================================================
void ClassicWave::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto* d = engine.getLoop (ch);
    auto& chan = engine.getChannel (ch);
    const auto state = chan.recState.load();

    g.setColour (cold);
    g.fillRect (r);

    if (d != nullptr && ! d->peaks.empty())
    {
        // orange = selected grid parts (click/drag to choose); during RND/stutter the part that plays
        const float pos = chan.playPosition.load();
        const int grid = LoopChannel::gridDivisions[juce::jlimit (0, 6, chan.p.stutLen->getIndex())];
        const float sA = std::floor (chan.p.selA->get() * grid + 1.0e-4f) / grid;
        const float sB = juce::jmax (sA + 1.0f / grid, std::ceil (chan.p.selB->get() * grid - 1.0e-4f) / grid);
        const bool playingPart = pos >= 0.0f && (chan.p.rnd->on() || chan.p.stut->on() || chan.p.phDiv->get() >= LoopChannel::phaseDivOff);
        float hotStart = sA, hotEnd = juce::jmin (1.0f, sB);
        if (playingPart)
        {
            hotStart = juce::jlimit (0.0f, 1.0f, chan.hotStart.load());
            hotEnd = juce::jlimit (hotStart, 1.0f, chan.hotEnd.load());
        }
        const float x0 = r.getX() + r.getWidth() * hotStart, x1 = r.getX() + r.getWidth() * hotEnd;
        g.setColour (hot);
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x0, r.getY(), x1, r.getBottom()));

        const int n = (int) d->peaks.size();
        const float mid = r.getCentreY(), half = r.getHeight() * 0.46f;
        for (int px = 0; px < (int) r.getWidth(); ++px)
        {
            const int bin = juce::jlimit (0, n - 1, px * n / juce::jmax (1, (int) r.getWidth()));
            const float h = juce::jmax (0.5f, d->peaks[(size_t) bin] * half);
            const float x = r.getX() + px;
            g.setColour (x >= x0 && x < x1 ? hotWave : coldWave);
            g.drawVerticalLine ((int) x, mid - h, mid + h);
        }
        // grid lines
        if (grid > 1 && r.getWidth() / grid >= 4.0f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.18f));
            for (int k = 1; k < grid; ++k)
                g.drawVerticalLine ((int) (r.getX() + r.getWidth() * k / grid), r.getY(), r.getY() + 5.0f);
        }
        if (playingPart)
        {
            // keep the chosen selection visible as a frame while RND/stutter jump around inside it
            g.setColour (hot.darker (0.35f));
            g.drawRect (juce::Rectangle<float>::leftTopRightBottom (r.getX() + r.getWidth() * sA, r.getY(),
                                                                   r.getX() + r.getWidth() * juce::jmin (1.0f, sB), r.getBottom()), 1.5f);
        }
        if (chan.p.stut->on())
        {
            g.setColour (juce::Colours::white);
            g.drawRect (juce::Rectangle<float>::leftTopRightBottom (x0, r.getY(), x1, r.getBottom()), 2.0f);
        }
        if (pos >= 0.0f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.drawVerticalLine ((int) (r.getX() + r.getWidth() * pos), r.getY(), r.getBottom());
        }
    }
    else
    {
        g.setColour (coldWave.withAlpha (0.55f));
        g.setFont (maxFont (11.0f));
        g.drawText (engine.isLoading (ch) ? U8 ("lädt …") : U8 ("Loop hierher ziehen · Rechtsklick = Menü"), r, juce::Justification::centred);
    }

    if (state != LoopChannel::Idle)
    {
        const bool blink = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
        g.setColour (recRed.withAlpha (state == LoopChannel::Armed ? (blink ? 0.45f : 0.15f) : 0.3f));
        g.fillRect (r);
        if (state == LoopChannel::Recording)
        {
            g.setColour (recRed);
            g.fillRect (r.getX(), r.getBottom() - 5.0f, r.getWidth() * chan.recProgress.load(), 5.0f);
        }
        g.setColour (juce::Colours::white);
        g.setFont (maxFont (12.0f, true));
        g.drawText (state == LoopChannel::Armed ? "REC: WARTET AUF TAKT" : (chan.recFromMaster.load() ? "RESAMPLE" : "REC"),
                    r, juce::Justification::centred);
    }

    g.setColour (dragOver ? ledYellow : boxEdge);
    g.drawRect (r, dragOver ? 2.0f : 1.0f);
}

int ClassicWave::partAt (float x) const
{
    const int grid = LoopChannel::gridDivisions[juce::jlimit (0, 6, engine.getChannel (ch).p.stutLen->getIndex())];
    return juce::jlimit (0, grid - 1, (int) std::floor (x / juce::jmax (1.0f, (float) getWidth()) * grid));
}

void ClassicWave::selectParts (int a, int b)
{
    auto& p = engine.getChannel (ch).p;
    const int grid = LoopChannel::gridDivisions[juce::jlimit (0, 6, p.stutLen->getIndex())];
    const int lo = juce::jmin (a, b), hi = juce::jmax (a, b);
    engine.params.set (*p.selA, (float) lo / grid);
    engine.params.set (*p.selB, (float) (hi + 1) / grid);
    repaint();
}

void ClassicWave::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        WaveView::mouseDown (e); // menu: load / save / length …
        return;
    }
    if (onInteraction)
        onInteraction();
    if (engine.getLoop (ch) == nullptr)
    {
        dragAnchor = -1;         // empty channel: just select it (loading = drag & drop or right-click)
        return;
    }
    dragAnchor = partAt ((float) e.x);
    selectParts (dragAnchor, dragAnchor);
}

void ClassicWave::mouseDrag (const juce::MouseEvent& e)
{
    if (dragAnchor >= 0 && ! e.mods.isPopupMenu())
        selectParts (dragAnchor, partAt ((float) e.x));
}

void ClassicWave::mouseDoubleClick (const juce::MouseEvent&)
{
    auto& p = engine.getChannel (ch).p;
    engine.params.set (*p.selA, 0.0f);
    engine.params.set (*p.selB, 1.0f);
    dragAnchor = -1;
    repaint();
}

//==============================================================================
void PosBar::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colours::black);
    g.fillRect (r);
    if (shown >= 0.0f)
    {
        g.setColour (box);
        g.fillRect (r.withTrimmedLeft (r.getWidth() * shown));
    }
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
}

void PosBar::tick()
{
    auto p = engine.getChannel (ch).playPosition.load();
    if (std::abs (p - shown) > 0.004f)
    {
        shown = p;
        repaint();
    }
}

//==============================================================================
ClassicStrip::ClassicStrip (BindingHub& h, int channel, LoopIndex& idx)
    : wave (h.engine, channel), hub (h), ch (channel), index (idx),
      rec (h, h.engine.params[chParam (channel, "rec")], recRed),
      half (h, p ("half"), IconButton::Letter, U8 ("½")),
      dbl (h, p ("dbl"), IconButton::Letter, U8 ("2×")),
      gridSize (h, p ("stutLen")),
      grid (h, p ("stut"), "grid"),
      pos (h.engine, channel),
      pan (h, p ("pan")),
      syncBtn (h, p ("sync"), IconButton::Move),
      revBtn (h, p ("rev"), IconButton::Reverse),
      dubBtn (h, p ("dub"), IconButton::Hand),
      rndBtn (h, p ("rnd"), IconButton::Dice),
      clear (h, p ("clear"), IconButton::Cross),
      pat (h, p ("pat"), IconButton::Box),
      speed (h, p ("speed")),
      recLen (h, p ("recLen")),
      fltMode (h, p ("fltMode")),
      drive (h, p ("drive")),
      crush (h, p ("crush")),
      phase (h, p ("phDiv"), false),
      keyLock (h, p ("keyLock"), "KEY"),
      eqLo (h, p ("eqLo"), p ("killLo"), "LO"), eqMid (h, p ("eqMid"), p ("killMid"), "MID"), eqHi (h, p ("eqHi"), p ("killHi"), "HI"),
      vol (h, p ("vol"), true),
      meter (&h.engine.getChannel (channel).meter),
      sCut (h, p ("fltX"), true), sRes (h, p ("fltY"), true),
      sRnd (h, p ("sendA"), true), sBand (h, p ("sendB"), true), sHall (h, p ("sendC"), true),
      mute (h, p ("mute"), IconButton::Letter, "M"),
      solo (h, p ("solo"), IconButton::Letter, "S")
{
    auto& chan = hub.engine.getChannel (ch);
    rec.isLit = [&chan] { return chan.recState.load() != LoopChannel::Idle; };
    rec.isBlink = [&chan] { return chan.recState.load() == LoopChannel::Armed; };
    rec.setTooltip (U8 ("REC: Live-Aufnahme ab nächstem Takt · nochmal = am Takt beenden"));

    beats.source = [this] { auto* d = hub.engine.getLoop (ch); return d ? maxNumberText (d->numBeats) : juce::String (U8 ("–")); };
    lenInfo.source = [this]
    {
        auto* d = hub.engine.getLoop (ch);
        if (d == nullptr) return juce::String (U8 ("–"));
        return juce::String (d->numBeats * 60.0 / juce::jmax (20.0, hub.engine.clock.getTempo()), 2);
    };
    pan.format = [] (float v) { return juce::String (v, 2); };
    recLen.format = [this] (float v) { auto i = (int) v; return i == 0 ? juce::String ("frei") : juce::String (LoopChannel::recBars[i]) + "T"; };
    speed.format = [] (float v) { static const char* s[] = { "0.25", "0.5", "1.", "2.", "4." }; return juce::String (s[juce::jlimit (0, 4, (int) v)]); };

    fileMenu.getText = [this] { auto* d = hub.engine.getLoop (ch); return d ? d->name + (d->file.existsAsFile() ? "." + d->file.getFileExtension().trimCharactersAtStart (".") : juce::String()) : juce::String ("(leer)"); };
    fileMenu.fillMenu = [this] (juce::PopupMenu& m)
    {
        m.addItem (-1, U8 ("Datei wählen …"));
        m.addItem (-2, U8 ("Kanal leeren"));
        m.addSeparator();
        juce::String lastDir;
        juce::PopupMenu sub;
        auto flush = [&]
        {
            if (sub.getNumItems() > 0)
                m.addSubMenu (lastDir, sub);
            sub = {};
        };
        for (int i = 0; i < index.files.size(); ++i)
        {
            auto f = index.files[i];
            auto dir = f.getParentDirectory().getRelativePathFrom (hub.engine.loopsRoot);
            if (dir == ".")
            {
                m.addItem (i + 1, f.getFileName());
                continue;
            }
            if (dir != lastDir)
            {
                flush();
                lastDir = dir;
            }
            sub.addItem (i + 1, f.getFileName());
        }
        flush();
    };
    fileMenu.onPick = [this] (int r)
    {
        select();
        if (r == -1) wave.openChooser();
        else if (r == -2) hub.engine.clearChannel (ch);
        else if (juce::isPositiveAndBelow (r - 1, index.files.size())) hub.engine.loadFile (ch, index.files[r - 1]);
    };
    fileMenu.setTooltip (U8 ("Loop aus dem Loop-Ordner wählen (wie das Dschihad-Menü)"));
    star.onClick = [this] { select(); wave.openChooser(); };
    star.setTooltip (U8 ("Loop laden …"));
    wave.onInteraction = [this] { select(); };

    syncBtn.setTooltip (U8 ("SYNC: phasenstarr zur Master-Phase (aus = frei laufender Diskplayer)"));
    revBtn.setTooltip ("Reverse");
    dubBtn.setTooltip (U8 ("Overdub: Eingang in den laufenden Loop mischen"));
    rndBtn.setTooltip (U8 ("RND: springt bei jedem Grid-Schritt zufällig zwischen den Grid-Teilen der Auswahl (Vocal-Cuts)"));
    editPattern.setTooltip (U8 ("Pattern-Editor: Slices zeichnen (CYCLE, SPEED, würfeln)"));
    editPattern.onClick = [this]
    {
        select();
        auto editor = std::make_unique<PatternEditor> (hub, ch);
        editor->setSize (560, 230);
        juce::CallOutBox::launchAsynchronously (std::move (editor), editPattern.getScreenBounds(), nullptr);
    };
    clear.setTooltip (U8 ("Kanal leeren"));
    pat.setTooltip ("Rasta-Pattern an/aus (CYCLE)");
    grid.setTooltip (U8 ("grid: aktuelles Grid-Segment halten (Stutter), solange gedrückt"));
    gridSize.setTooltip (U8 ("GRID SIZ: Loop in N Segmente teilen (grid hält das laufende Segment)"));
    speed.setTooltip (U8 ("Tempo-Teiler: Geschwindigkeit relativ zur Master-Phase"));
    recLen.setTooltip (U8 ("Aufnahmelänge in Takten"));
    phase.setTooltip (U8 ("PHASE /: macht den orangen Bereich stufenlos kleiner (startet stets von vorne) – 0 = aus, ca. 8 = drrrr, 15 = Ton (1 ms). Ideal für einen Drehknopf."));
    phase.setValueReadout (true);
    keyLock.setTooltip (U8 ("KEY: Key-Lock – Tempo ändern ohne Tonhöhe (Time-Stretch). Aus = wie im Original (Tonhöhe folgt dem Tempo)"));
    sCut.setTooltip ("Filter Cutoff"); sRes.setTooltip ("Filter Resonanz");
    sRnd.setTooltip ("Send Random Delay"); sBand.setTooltip ("Send Band Delay"); sHall.setTooltip ("Send Hall");
    vol.setTooltip ("Volume Kanal " + juce::String (ch + 1));
    pan.setTooltip ("Pan");
    beats.setTooltip (U8 ("Loop-Länge in Beats (½ / 2× zum Korrigieren)"));
    lenInfo.setTooltip (U8 ("Loop-Länge in Sekunden beim aktuellen Tempo"));

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &star, &fileMenu, &rec, &half, &dbl, &beats, &gridSize, &grid, &lenInfo, &pos, &pan,
             &syncBtn, &revBtn, &dubBtn, &rndBtn, &wave, &editPattern, &clear, &pat, &speed, &recLen, &fltMode, &drive, &crush,
             &phase, &keyLock, &eqLo, &eqMid, &eqHi, &vol, &meter, &sCut, &sRes, &sRnd, &sBand, &sHall, &mute, &solo })
        addAndMakeVisible (c);
}

void ClassicStrip::select()
{
    hub.engine.params.set ("sel", (float) ch);
}

void ClassicStrip::mouseDown (const juce::MouseEvent&)
{
    select();
}

void ClassicStrip::tick()
{
    wave.tick();
    pos.tick();
    beats.tick();
    lenInfo.tick();
    fileMenu.tick();
    meter.tick();
    const bool sel = hub.engine.getSelectedChannel() == ch;
    if (sel != shownSelected)
    {
        shownSelected = sel;
        repaint();
    }
}

void ClassicStrip::paint (juce::Graphics& g)
{
    paintModule (g, getLocalBounds().toFloat(), shownSelected);
    maxLabel (g, { 350, 3, 52, 18 }, "GRID SIZ");
    maxLabel (g, { 229, 109, 16, 18 }, "CL");
    maxLabel (g, { 287, 109, 21, 18 }, "BIT");
    maxLabel (g, { 350, 109, 46, 18 }, "PHASE /");
    static const char* lbl[] = { "CUT", "RES", "RND", "BND", "HAL" };
    for (int i = 0; i < 5; ++i)
        maxLabel (g, { 548 + i * 28, 75, 24, 11 }, lbl[i], juce::Justification::centred, 8.5f);
}

void ClassicStrip::resized()
{
    star.setBounds (3, 3, 20, 18);
    fileMenu.setBounds (26, 3, 220, 18);
    rec.setBounds (250, 3, 18, 18);
    half.setBounds (271, 3, 16, 18);
    dbl.setBounds (289, 3, 16, 18);
    beats.setBounds (308, 3, 38, 18);
    gridSize.setBounds (404, 3, 44, 18);
    grid.setBounds (452, 3, 46, 18);
    lenInfo.setBounds (512, 3, 52, 18);
    pos.setBounds (568, 3, 58, 18);
    pan.setBounds (630, 3, 56, 18);

    syncBtn.setBounds (3, 24, 20, 19);
    revBtn.setBounds (3, 45, 20, 19);
    dubBtn.setBounds (3, 66, 20, 19);
    rndBtn.setBounds (3, 87, 20, 19);
    wave.setBounds (26, 24, 478, 82);

    editPattern.setBounds (3, 109, 20, 18);
    clear.setBounds (26, 109, 20, 18);
    pat.setBounds (49, 109, 20, 18);
    speed.setBounds (72, 109, 40, 18);
    recLen.setBounds (115, 109, 44, 18);
    fltMode.setBounds (162, 109, 64, 18);
    drive.setBounds (246, 109, 38, 18);
    crush.setBounds (308, 109, 38, 18);
    phase.setBounds (396, 109, 70, 18);
    keyLock.setBounds (469, 109, 35, 18);

    vol.setBounds (512, 24, 20, 103);
    meter.setBounds (535, 24, 9, 103);
    MaxSlider* s[] = { &sCut, &sRes, &sRnd, &sBand, &sHall };
    for (int i = 0; i < 5; ++i)
        s[i]->setBounds (548 + i * 28, 24, 24, 50);
    eqLo.setBounds (548, 88, 44, 18);
    eqMid.setBounds (595, 88, 44, 18);
    eqHi.setBounds (642, 88, 44, 18);
    mute.setBounds (548, 109, 66, 18);
    solo.setBounds (618, 109, 68, 18);
}

juce::String maxNumberText (double v)
{
    if (std::abs (v - std::round (v)) < 1.0e-6)
        return juce::String ((int) std::round (v));
    return juce::String (v, 2);
}

//==============================================================================
void StepLanes::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (drumBg);
    g.fillRect (r);
    auto& dp = engine.getDrums().p;
    const float laneH = r.getHeight() / DrumSeq::numVoices;
    const float cellW = r.getWidth() / DrumSeq::numSteps;
    const int cur = engine.getDrums().currentStep.load();

    for (int st = 0; st < DrumSeq::numSteps; ++st)
    {
        if (st == cur)
        {
            g.setColour (juce::Colours::white.withAlpha (0.12f));
            g.fillRect (r.getX() + st * cellW, r.getY(), cellW, r.getHeight());
        }
        if (st % 4 == 0 && st > 0)
        {
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.drawVerticalLine ((int) (r.getX() + st * cellW), r.getY(), r.getBottom());
        }
    }
    for (int v = 0; v < DrumSeq::numVoices; ++v)
    {
        auto laneRect = juce::Rectangle<float> (r.getX(), r.getY() + v * laneH, r.getWidth(), laneH);
        for (int st = 0; st < DrumSeq::numSteps; ++st)
        {
            const float vel = dp.steps[v][st]->get();
            if (vel <= 0.001f)
                continue;
            auto cell = juce::Rectangle<float> (laneRect.getX() + st * cellW + 1.5f, laneRect.getY() + 1.0f, cellW - 3.0f, laneH - 2.0f);
            g.setColour (MaxColours::lane[v].withAlpha (st == cur ? 1.0f : 0.92f));
            g.fillRect (cell.withTop (cell.getBottom() - cell.getHeight() * vel));
        }
        // level line (as in the original)
        const float ly = laneRect.getBottom() - 1.0f - (laneH - 2.0f) * dp.level[v]->get();
        g.setColour (MaxColours::lane[v]);
        g.drawLine (laneRect.getX(), ly, laneRect.getRight(), ly, 1.6f);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.drawHorizontalLine ((int) laneRect.getBottom(), laneRect.getX(), laneRect.getRight());
    }
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
}

void StepLanes::edit (const juce::MouseEvent& e, bool start)
{
    auto r = getLocalBounds().toFloat();
    const float laneH = r.getHeight() / DrumSeq::numVoices;
    const float cellW = r.getWidth() / DrumSeq::numSteps;
    if (start)
    {
        dragLane = juce::jlimit (0, DrumSeq::numVoices - 1, (int) (e.position.y / laneH));
        erase = e.mods.isPopupMenu() || e.mods.isAltDown();
    }
    const int st = juce::jlimit (0, DrumSeq::numSteps - 1, (int) (e.position.x / cellW));
    const float laneTop = dragLane * laneH;
    float vel = juce::jlimit (0.0f, 1.0f, 1.0f - (e.position.y - laneTop) / laneH);
    if (erase || vel < 0.08f)
        vel = 0.0f;
    engine.params.set (*engine.getDrums().p.steps[dragLane][st], vel);
    repaint();
}

void StepLanes::mouseDown (const juce::MouseEvent& e) { edit (e, true); }
void StepLanes::mouseDrag (const juce::MouseEvent& e) { edit (e, false); }

void StepLanes::tick()
{
    const int cur = engine.getDrums().currentStep.load();
    const auto changes = engine.params.changeCounter.load();
    if (cur != shownStep || changes != shownChanges)
    {
        shownStep = cur;
        shownChanges = changes;
        repaint();
    }
}

//==============================================================================
DrumPanel::DrumPanel (BindingHub& h)
    : hub (h), lanes (h.engine),
      swing (h, h.engine.params["drum.swing"]),
      midiBtn (h, h.engine.params["drum.midiOn"], "MIDI"),
      fltMode (h, h.engine.params["drum.fltMode"]),
      drive (h, h.engine.params["drum.drive"]),
      crush (h, h.engine.params["drum.crush"]),
      vol (h, h.engine.params["drum.vol"], true),
      meter (&h.engine.getDrums().meter),
      sCut (h, h.engine.params["drum.fltX"], true), sRes (h, h.engine.params["drum.fltY"], true),
      sRnd (h, h.engine.params["drum.sendA"], true), sBand (h, h.engine.params["drum.sendB"], true),
      sHall (h, h.engine.params["drum.sendC"], true),
      mute (h, h.engine.params["drum.mute"], IconButton::Letter, "M"),
      power (h, h.engine.params["drum.on"], IconButton::Power)
{
    for (int v = 0; v < 4; ++v)
    {
        auto m = std::make_unique<FreeMenu>();
        m->getText = [this, v] { auto* d = hub.engine.getDrums().samples[(size_t) v].load(); return d ? d->name : juce::String (U8 ("–")); };
        m->fillMenu = [] (juce::PopupMenu& pm) { pm.addItem (1, U8 ("Sample wählen …")); pm.addItem (2, U8 ("Eingebauter Sound")); };
        m->onPick = [this, v] (int r) { if (r == 1) chooseSample (v); else hub.engine.setBuiltinDrum (v); };
        m->setTooltip (U8 ("Sample für Spur ") + juce::String (v + 1) + U8 (" · Datei hierher ziehen"));
        addAndMakeVisible (*m);
        names[(size_t) v] = std::move (m);
        auto lv = std::make_unique<NumBox> (h, *h.engine.getDrums().p.level[v]);
        addAndMakeVisible (*lv);
        levels[(size_t) v] = std::move (lv);
    }
    star.onClick = [this] { for (int v = 0; v < 4; ++v) hub.engine.setBuiltinDrum (v); };
    star.setTooltip (U8 ("Eingebautes Kit laden (BD · Clap · Rim · Hat)"));
    clearBtn.onClick = [this]
    {
        for (int v = 0; v < DrumSeq::numVoices; ++v)
            for (int s = 0; s < DrumSeq::numSteps; ++s)
                hub.engine.params.set (*hub.engine.getDrums().p.steps[v][s], 0.0f);
    };
    clearBtn.setTooltip (U8 ("Pattern löschen"));
    diceBtn.onClick = [this] { hub.engine.randomiseDrums(); };
    midiBtn.setTooltip (U8 ("MIDI: das Pattern spielt zusätzlich eine externe Drum-Machine (z. B. TR-8) per MIDI-Noten – "
                            "Ausgang wie MIDI Clock (SETUP). ▾ = Kanal, Noten, nur MIDI"));
    midiMenu.setTooltip (U8 ("MIDI-Kanal, Noten pro Spur, interne Sounds stumm"));
    midiMenu.onClick = [this] { showMidiMenu(); };
    diceBtn.setTooltip (U8 ("Würfeln: bei jedem Klick ein neues Drum-Pattern (Kick auf der 1, Clap auf 2 und 4, zufällige Hats/Rims)"));
    stepInfo.source = [this] { auto s = hub.engine.getDrums().currentStep.load(); return s < 0 ? juce::String (U8 ("–")) : juce::String (s + 1); };
    swing.setTooltip ("Swing");
    power.setTooltip (U8 ("Step-Sequencer an/aus"));
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &star, &lanes, &clearBtn, &diceBtn, &midiBtn, &midiMenu, &swing, &fltMode, &drive, &crush, &stepInfo, &vol, &meter,
             &sCut, &sRes, &sRnd, &sBand, &sHall, &mute, &power })
        addAndMakeVisible (c);
}

void DrumPanel::chooseSample (int v)
{
    chooser = std::make_unique<juce::FileChooser> ("Drum-Sample " + juce::String (v + 1), hub.engine.loopsRoot,
                                                   hub.engine.formats.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, v] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) hub.engine.loadDrumSample (v, fc.getResult()); });
}

void DrumPanel::filesDropped (const juce::StringArray& files, int x, int y)
{
    // drop on a name box -> that voice; elsewhere -> fill voices from the first
    int voice = 0;
    for (int v = 0; v < 4; ++v)
        if (names[(size_t) v]->getBounds().expanded (2).contains (x, y))
            voice = v;
    for (auto& f : files)
        if (voice < 4)
            hub.engine.loadDrumSample (voice++, juce::File (f));
}

void DrumPanel::tick()
{
    lanes.tick();
    meter.tick();
    stepInfo.tick();
    for (auto& n : names)
        n->tick();
}

void DrumPanel::paint (juce::Graphics& g)
{
    paintModule (g, getLocalBounds().toFloat());
    maxLabel (g, { 229, 155, 14, 18 }, "C");
    maxLabel (g, { 287, 155, 21, 18 }, "BIT");
    maxLabel (g, { 350, 155, 46, 18 }, "STEP");
    static const char* lbl[] = { "CUT", "RES", "RND", "BND", "HAL" };
    for (int i = 0; i < 5; ++i)
        maxLabel (g, { 548 + i * 28, 141, 24, 11 }, lbl[i], juce::Justification::centred, 8.5f);
}

void DrumPanel::showMidiMenu()
{
    auto& e = hub.engine;
    auto& prm = e.params;
    juce::PopupMenu m;
    m.addSectionHeader (U8 ("Drums → externe Drum-Machine (MIDI)"));
    m.addItem (1, U8 ("MIDI-Noten senden"), true, prm["drum.midiOn"].on());
    m.addItem (2, U8 ("Nur MIDI – interne Sounds stumm"), true, prm["drum.midiOnly"].on());
    juce::PopupMenu ch;
    for (int k = 1; k <= 16; ++k)
        ch.addItem (100 + k, "Kanal " + juce::String (k) + (k == 10 ? U8 (" (TR-8 / GM-Drums)") : juce::String()), true,
                    prm["drum.midiCh"].getIndex() + 1 == k);
    m.addSubMenu ("MIDI-Kanal: " + juce::String (prm["drum.midiCh"].getIndex() + 1), ch);
    m.addSeparator();
    const char* laneNames[4] = { "Spur 1 (Kick)", "Spur 2 (Clap)", "Spur 3 (Rim)", "Spur 4 (Hat)" };
    // TR-8 note map (= General MIDI drums)
    const std::pair<int, const char*> tr8[] = { { 36, "BD Bass Drum" }, { 38, "SD Snare" }, { 43, "LT Low Tom" }, { 47, "MT Mid Tom" },
                                                { 50, "HT High Tom" }, { 37, "RS Rimshot" }, { 39, "HC Hand Clap" }, { 42, "CH Closed Hat" },
                                                { 46, "OH Open Hat" }, { 49, "CC Crash" }, { 51, "RC Ride" } };
    for (int v = 0; v < 4; ++v)
    {
        juce::PopupMenu nm;
        const int cur = juce::roundToInt (prm["drum.v" + juce::String (v + 1) + ".note"].get());
        for (auto& [note, name] : tr8)
            nm.addItem (1000 + v * 200 + note, juce::String (name) + "  (" + juce::String (note) + ")", true, cur == note);
        juce::PopupMenu all;
        for (int n = 24; n <= 84; ++n)
            all.addItem (1000 + v * 200 + n, juce::MidiMessage::getMidiNoteName (n, true, true, 3) + "  (" + juce::String (n) + ")", true, cur == n);
        nm.addSubMenu ("Andere Note", all);
        m.addSubMenu (juce::String (laneNames[v]) + ": " + juce::MidiMessage::getMidiNoteName (cur, true, true, 3) + " (" + juce::String (cur) + ")", nm);
    }
    m.addItem (3, U8 ("Noten zurücksetzen (TR-8: BD · HC · RS · CH)"));
    m.addSeparator();
    const bool hasOut = e.getMidiClockOutputId().isNotEmpty();
    m.addItem (4, hasOut ? U8 ("Ausgang: wie MIDI Clock (SETUP) – ändern …") : U8 ("Kein MIDI-Ausgang gewählt – SETUP öffnen …"));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&midiMenu), [this] (int r)
    {
        auto& p = hub.engine.params;
        if (r == 1) p.set ("drum.midiOn", p["drum.midiOn"].on() ? 0.0f : 1.0f);
        else if (r == 2) p.set ("drum.midiOnly", p["drum.midiOnly"].on() ? 0.0f : 1.0f);
        else if (r == 3) for (int v = 0; v < 4; ++v) p.set ("drum.v" + juce::String (v + 1) + ".note", (float) DrumSeq::defaultNotes[v]);
        else if (r == 4) { if (onOpenSetup) onOpenSetup(); }
        else if (r > 100 && r <= 116) p.set ("drum.midiCh", (float) (r - 101));
        else if (r >= 1000) p.set ("drum.v" + juce::String ((r - 1000) / 200 + 1) + ".note", (float) ((r - 1000) % 200));
    });
}

void DrumPanel::resized()
{
    star.setBounds (3, 3, 20, 18);
    for (int v = 0; v < 4; ++v)
        names[(size_t) v]->setBounds (26 + v * 120, 3, 116, 18);
    for (int v = 0; v < 4; ++v)
        levels[(size_t) v]->setBounds (3, 24 + v * 32 + 7, 22, 18);
    lanes.setBounds (26, 24, 478, 128);
    clearBtn.setBounds (3, 155, 20, 18);
    diceBtn.setBounds (26, 155, 20, 18);
    swing.setBounds (72, 155, 40, 18);
    fltMode.setBounds (162, 155, 64, 18);
    drive.setBounds (246, 155, 38, 18);
    crush.setBounds (308, 155, 38, 18);
    stepInfo.setBounds (396, 155, 50, 18);
    midiBtn.setBounds (450, 155, 34, 18);
    midiMenu.setBounds (486, 155, 18, 18);

    vol.setBounds (512, 24, 20, 149);
    meter.setBounds (535, 24, 9, 149);
    MaxSlider* s[] = { &sCut, &sRes, &sRnd, &sBand, &sHall };
    for (int i = 0; i < 5; ++i)
        s[i]->setBounds (548 + i * 28, 24, 24, 115);
    mute.setBounds (548, 155, 66, 18);
    power.setBounds (618, 155, 68, 18);
}

//==============================================================================
RecRow::RecRow (BindingHub& h, bool rs)
    : hub (h), resample (rs),
      rec (h, h.engine.params[rs ? "rec.master" : "rec.in"], recRed),
      meter (rs ? &h.engine.meterL : &h.engine.inputMeter, false)
{
    rec.isLit = [this]
    {
        auto& c = hub.engine.getChannel (hub.engine.getSelectedChannel());
        return c.recState.load() != LoopChannel::Idle && c.recFromMaster.load() == resample;
    };
    rec.isBlink = [this]
    {
        auto& c = hub.engine.getChannel (hub.engine.getSelectedChannel());
        return c.recState.load() == LoopChannel::Armed && c.recFromMaster.load() == resample;
    };
    rec.setTooltip (resample ? U8 ("RESAMPLE: Summe ab nächstem Takt in den gewählten Kanal aufnehmen · nochmal = am Takt beenden")
                             : U8 ("REC: Eingang ab nächstem Takt in den gewählten Kanal aufnehmen · nochmal = am Takt beenden"));
    target.getText = [this]
    {
        const int ch = hub.engine.getSelectedChannel();
        auto& p = hub.engine.params[chParam (ch, "recLen")];
        return juce::String (resample ? U8 ("SUMME") : U8 ("INPUT")) + U8 (" → Kanal ") + juce::String (ch + 1) + "   (" + p.getText() + ")";
    };
    target.fillMenu = [this] (juce::PopupMenu& m)
    {
        const int cur = hub.engine.getSelectedChannel();
        for (int c = 0; c < 8; ++c)
            m.addItem (c + 1, U8 ("Ziel: Kanal ") + juce::String (c + 1), true, c == cur);
        m.addSeparator();
        auto& p = hub.engine.params[chParam (cur, "recLen")];
        for (int i = 0; i < p.choices.size(); ++i)
            m.addItem (100 + i, U8 ("Länge: ") + p.choices[i], true, i == p.getIndex());
    };
    target.onPick = [this] (int r)
    {
        if (r >= 100) hub.engine.params.set (chParam (hub.engine.getSelectedChannel(), "recLen"), (float) (r - 100));
        else hub.engine.params.set ("sel", (float) (r - 1));
    };
    stateInfo.source = [this]
    {
        auto& c = hub.engine.getChannel (hub.engine.getSelectedChannel());
        if (c.recFromMaster.load() != resample) return juce::String ("bereit");
        switch (c.recState.load())
        {
            case LoopChannel::Armed: return U8 ("wartet auf Takt");
            case LoopChannel::Recording: return "REC " + juce::String ((int) (c.recProgress.load() * 100)) + "%";
            default: return juce::String ("bereit");
        }
    };
    cancel.onClick = [this]
    {
        const int ch = hub.engine.getSelectedChannel();
        if (hub.engine.getChannel (ch).recState.load() == LoopChannel::Armed)
            hub.engine.armOrStopRecording (ch, resample);
    };
    cancel.setTooltip (U8 ("Scharfgeschaltete Aufnahme abbrechen"));

    if (! resample)
    {
        a = std::make_unique<NumBox> (h, h.engine.params["in.sendA"]);
        b = std::make_unique<NumBox> (h, h.engine.params["in.sendB"]);
        c = std::make_unique<NumBox> (h, h.engine.params["in.sendC"]);
        gain = std::make_unique<NumBox> (h, h.engine.params["in.mon"]);
        for (auto* nb : { a.get(), b.get(), c.get(), gain.get() })
            addAndMakeVisible (nb);
    }
    for (juce::Component* comp : std::initializer_list<juce::Component*> { &rec, &target, &stateInfo, &meter, &cancel })
        addAndMakeVisible (comp);
}

void RecRow::tick()
{
    target.tick();
    stateInfo.tick();
    meter.tick();
    rec.refresh();
}

void RecRow::paint (juce::Graphics& g)
{
    paintModule (g, getLocalBounds().toFloat());
    if (! resample)
    {
        maxLabel (g, { 392, 3, 12, 18 }, "A");
        maxLabel (g, { 452, 3, 12, 18 }, "B");
        maxLabel (g, { 512, 3, 12, 18 }, "C");
        maxLabel (g, { 26, 25, 40, 18 }, "GAIN");
        maxLabel (g, { 120, 25, 400, 18 }, U8 ("A/B/C = Eingang in Random Delay / Band Delay / Hall · GAIN = Monitor"));
    }
    else
        maxLabel (g, { 26, 25, 500, 18 }, U8 ("Resampling: nimmt die Summe (inkl. Effekte) in den gelben Kanal auf"));
}

void RecRow::resized()
{
    rec.setBounds (3, 3, 18, 18);
    target.setBounds (26, 3, 240, 18);
    stateInfo.setBounds (270, 3, 116, 18);
    if (! resample)
    {
        a->setBounds (404, 3, 44, 18);
        b->setBounds (464, 3, 44, 18);
        c->setBounds (524, 3, 44, 18);
        gain->setBounds (68, 25, 44, 18);
        meter.setBounds (576, 4, 110, 16);
    }
    else
        meter.setBounds (392, 4, 294, 16);
    cancel.setBounds (3, 25, 18, 18);
}

//==============================================================================
BeigeTable::BeigeTable (const juce::String& t) : title (t)
{
    list.setRowHeight (17);
    list.setColour (juce::ListBox::backgroundColourId, beige);
    list.setColour (juce::ListBox::outlineColourId, boxEdge);
    list.setOutlineThickness (1);
    list.setWantsKeyboardFocus (false);
    addAndMakeVisible (list);
}

void BeigeTable::paint (juce::Graphics& g)
{
    maxLabel (g, getLocalBounds().removeFromTop (14), title, juce::Justification::centredLeft, 9.5f);
}

void BeigeTable::resized()
{
    list.setBounds (getLocalBounds().withTrimmedTop (14));
}

void BeigeTable::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    g.setColour (selected ? juce::Colour (0xfff0d48a) : beige);
    g.fillRect (0, 0, w, h);
    g.setColour (beigeLine);
    g.drawHorizontalLine (h - 1, 0.0f, (float) w);
    if (rowMark)
        if (auto c = rowMark (row); ! c.isTransparent())
        {
            g.setColour (c);
            g.fillRect (0, 0, 5, h);
        }
    g.setColour (text);
    g.setFont (maxFont (10.5f));
    g.drawFittedText (rowText ? rowText (row) : juce::String(), juce::Rectangle<int> (8, 0, w - 10, h), juce::Justification::centredLeft, 1, 0.8f);
}

//==============================================================================
void SelectedXY::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (box);
    g.fillRect (r);
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
    const int ch = hub.engine.getSelectedChannel();
    auto& px = hub.engine.params[chParam (ch, "fltX")];
    auto& py = hub.engine.params[chParam (ch, "fltY")];
    auto& pm = hub.engine.params[chParam (ch, "fltMode")];
    g.setColour (juce::Colours::black.withAlpha (0.12f));
    for (int i = 1; i < 4; ++i)
    {
        g.drawVerticalLine ((int) (r.getX() + r.getWidth() * i / 4), r.getY(), r.getBottom());
        g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * i / 4), r.getX(), r.getRight());
    }
    auto area = r.reduced (8.0f);
    auto pt = juce::Point<float> (area.getX() + px.get() * area.getWidth(), area.getBottom() - py.get() * area.getHeight());
    g.setColour (text);
    g.drawLine (pt.x, r.getY(), pt.x, r.getBottom(), 0.6f);
    g.drawLine (r.getX(), pt.y, r.getRight(), pt.y, 0.6f);
    g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (pt));
    maxLabel (g, getLocalBounds().reduced (6, 3).removeFromTop (14),
              "FILTER XY  Kanal " + juce::String (ch + 1) + "  (" + pm.getText() + ")  X = Cutoff  Y = Resonanz", juce::Justification::centredLeft, 9.5f);
}

void SelectedXY::set (juce::Point<float> p)
{
    auto area = getLocalBounds().toFloat().reduced (8.0f);
    const int ch = hub.engine.getSelectedChannel();
    hub.engine.params.set (chParam (ch, "fltX"), juce::jlimit (0.0f, 1.0f, (p.x - area.getX()) / area.getWidth()));
    hub.engine.params.set (chParam (ch, "fltY"), juce::jlimit (0.0f, 1.0f, (area.getBottom() - p.y) / area.getHeight()));
}

void SelectedXY::mouseDown (const juce::MouseEvent& e) { set (e.position); }

void SelectedXY::mouseDoubleClick (const juce::MouseEvent&)
{
    const int ch = hub.engine.getSelectedChannel();
    const int mode = hub.engine.params[chParam (ch, "fltMode")].getIndex();
    hub.engine.params.set (chParam (ch, "fltX"), mode == 3 ? 0.5f : (mode == 1 ? 0.0f : 1.0f));
    hub.engine.params.set (chParam (ch, "fltY"), 0.0f);
}

void SelectedXY::tick()
{
    const int ch = hub.engine.getSelectedChannel();
    const float x = hub.engine.params[chParam (ch, "fltX")].get(), y = hub.engine.params[chParam (ch, "fltY")].get();
    if (x != sx || y != sy || ch != sch)
    {
        sx = x; sy = y; sch = ch;
        repaint();
    }
}

//==============================================================================
PatternEditor::PatternEditor (BindingHub& h, int channel)
    : hub (h), ch (channel),
      cycle (h, h.engine.params["ch" + juce::String (channel + 1) + ".pat"], "CYCLE"),
      dice (h, h.engine.params["ch" + juce::String (channel + 1) + ".dice"], U8 ("würfeln")),
      speed (h, h.engine.params["ch" + juce::String (channel + 1) + ".patSpeed"]),
      rnd (h, h.engine.params["ch" + juce::String (channel + 1) + ".rnd"], "RND"),
      amount (h, h.engine.params["ch" + juce::String (channel + 1) + ".patAmt"])
{
    linear.onClick = [this] { hub.engine.resetPattern (ch); };
    reverse.onClick = [this]
    {
        for (int i = 0; i < LoopChannel::patternSteps; ++i)
            hub.engine.params.set (p ("s" + juce::String (i + 1)), (float) (LoopChannel::patternSteps - 1 - i));
    };
    cycle.setTooltip ("CYCLE: Pattern an/aus");
    rnd.setTooltip (U8 ("RND: Grid-Teile springen zufällig hin und her (hat Vorrang vor CYCLE)"));
    speed.setTooltip (U8 ("SPEED: Schrittlänge ½ / 1 / 2"));
    amount.setTooltip (U8 ("Menge für würfeln (0 = linear, 1 = komplett zufällig)"));
    for (juce::Component* c : std::initializer_list<juce::Component*> { &cycle, &rnd, &dice, &speed, &amount, &linear, &reverse })
        addAndMakeVisible (c);
    startTimerHz (30);
}

void PatternEditor::resized()
{
    auto r = getLocalBounds().reduced (10).removeFromTop (20);
    r.removeFromLeft (90);
    cycle.setBounds (r.removeFromLeft (56)); r.removeFromLeft (4);
    rnd.setBounds (r.removeFromLeft (44)); r.removeFromLeft (8);
    speed.setBounds (r.removeFromLeft (56)); r.removeFromLeft (8);
    dice.setBounds (r.removeFromLeft (64)); r.removeFromLeft (4);
    amount.setBounds (r.removeFromLeft (52)); r.removeFromLeft (8);
    linear.setBounds (r.removeFromLeft (56)); r.removeFromLeft (4);
    reverse.setBounds (r.removeFromLeft (70));
}

void PatternEditor::paint (juce::Graphics& g)
{
    g.fillAll (MaxColours::beige.darker (0.08f));
    maxLabel (g, getLocalBounds().reduced (10).removeFromTop (20).removeFromLeft (88), "RASTA  Kanal " + juce::String (ch + 1));
    auto area = barArea().toFloat();
    g.setColour (MaxColours::drumBg);
    g.fillRect (area);
    const int n = LoopChannel::patternSteps;
    const float w = area.getWidth() / n;
    const int cur = hub.engine.getChannel (ch).currentPatternStep.load();
    const bool on = p ("pat").on();
    for (int i = 0; i < n; ++i)
    {
        const int v = p ("s" + juce::String (i + 1)).getIndex();
        const float h = area.getHeight() * (v + 1) / (float) n;
        auto bar = juce::Rectangle<float> (area.getX() + i * w + 1.0f, area.getBottom() - h, w - 2.0f, h);
        g.setColour (i == cur ? juce::Colours::white : (on ? juce::Colour (0xfff2b630) : juce::Colour (0xffb8a060)));
        g.fillRect (bar);
        if (i % 8 == 0 && i > 0)
        {
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.drawVerticalLine ((int) (area.getX() + i * w), area.getY(), area.getBottom());
        }
    }
    g.setColour (MaxColours::boxEdge);
    g.drawRect (area, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    g.setFont (maxFont (9.5f));
    g.drawText (U8 ("zeichnen: Balkenhöhe = welches Slice auf diesem Schritt spielt"), area.reduced (4).toNearestInt(),
                juce::Justification::topLeft);
}

void PatternEditor::edit (juce::Point<float> pt)
{
    auto area = barArea().toFloat();
    const int n = LoopChannel::patternSteps;
    const int step = juce::jlimit (0, n - 1, (int) ((pt.x - area.getX()) / (area.getWidth() / n)));
    const int value = juce::jlimit (0, n - 1, (int) std::floor ((area.getBottom() - pt.y) / area.getHeight() * n));
    hub.engine.params.set (p ("s" + juce::String (step + 1)), (float) value);
    if (! p ("pat").on())
        hub.engine.params.set (p ("pat"), 1.0f);
    repaint();
}

void PatternEditor::mouseDown (const juce::MouseEvent& e) { if (barArea().contains (e.getPosition())) edit (e.position); }
void PatternEditor::mouseDrag (const juce::MouseEvent& e) { edit (e.position); }

void PatternEditor::timerCallback()
{
    const int cur = hub.engine.getChannel (ch).currentPatternStep.load();
    const auto changes = hub.engine.params.changeCounter.load();
    if (cur != shownStep || changes != shownChanges)
    {
        shownStep = cur;
        shownChanges = changes;
        repaint();
    }
}

//==============================================================================
DelayPad::DelayPad (BindingHub& h) : hub (h)
{
    setTooltip (U8 ("DELAY-PAD: hineinmalen = Summe ins Delay (X = Cut, Y = Feedback). Loslassen = Echos klingen aus. Doppelklick löscht die Spur."));
}

void DelayPad::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xffd9d5ca));
    g.fillRect (r);
    g.setColour (MaxColours::boxEdge);
    g.drawRect (r, 1.0f);
    auto area = r.reduced (4.0f);
    const auto act = hub.engine.padActivity.load();
    if (act > 0.002f)
    {
        g.setColour (juce::Colour (0xffe8933a).withAlpha (juce::jmin (0.25f, act)));
        g.fillRect (area);
    }
    for (size_t s = 0; s < strokes.size(); ++s)
    {
        const auto& st = strokes[s];
        if (st.size() < 2)
            continue;
        juce::Path p;
        p.startNewSubPath (area.getX() + st[0].x * area.getWidth(), area.getBottom() - st[0].y * area.getHeight());
        for (size_t i = 1; i < st.size(); ++i)
            p.lineTo (area.getX() + st[i].x * area.getWidth(), area.getBottom() - st[i].y * area.getHeight());
        const float age = (float) (strokes.size() - 1 - s) / 12.0f; // older strokes fade a little
        g.setColour (juce::Colour (0xffe8933a).withAlpha (juce::jlimit (0.35f, 1.0f, 1.0f - age)));
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    const float x = hub.engine.params["pad.x"].get(), y = hub.engine.params["pad.y"].get();
    const bool active = hub.engine.params["pad.touch"].on() || hub.engine.params["pad.hold"].on();
    auto pt = juce::Point<float> (area.getX() + x * area.getWidth(), area.getBottom() - y * area.getHeight());
    g.setColour (active ? juce::Colour (0xffc8452a) : MaxColours::boxEdge.withAlpha (0.5f));
    g.drawEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (pt), 1.5f);
}

void DelayPad::set (juce::Point<float> p)
{
    auto area = getLocalBounds().toFloat().reduced (4.0f);
    hub.engine.params.set ("pad.x", juce::jlimit (0.0f, 1.0f, (p.x - area.getX()) / area.getWidth()));
    hub.engine.params.set ("pad.y", juce::jlimit (0.0f, 1.0f, (area.getBottom() - p.y) / area.getHeight()));
}

void DelayPad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (1, "PAD X (Cut): MIDI/OSC …");
        m.addItem (2, "PAD Y (Feedback): MIDI/OSC …");
        m.addItem (3, U8 ("PAD berühren: MIDI/OSC …"));
        m.addItem (4, "Spur löschen");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r)
        {
            if (r == 1) hub.showParamMenu (hub.engine.params["pad.x"], this);
            if (r == 2) hub.showParamMenu (hub.engine.params["pad.y"], this);
            if (r == 3) hub.showParamMenu (hub.engine.params["pad.touch"], this);
            if (r == 4) { strokes.clear(); repaint(); }
        });
        return;
    }
    if (hub.handleLearnClick (hub.engine.params["pad.touch"]))
        return;
    mouseActive = true;
    set (e.position);
    hub.engine.params.set ("pad.touch", 1.0f);
}

void DelayPad::mouseDrag (const juce::MouseEvent& e)
{
    if (mouseActive)
        set (e.position);
}

void DelayPad::mouseUp (const juce::MouseEvent&)
{
    if (mouseActive)
        hub.engine.params.set ("pad.touch", 0.0f);
    mouseActive = false;
}

void DelayPad::tick()
{
    const int rc = hub.engine.padResetCounter.load();
    if (rc != shownReset)
    {
        shownReset = rc;
        strokes.clear();
        wasActive = false;
        repaint();
    }
    // trail is drawn from the parameters, so MIDI/OSC gestures draw too
    const float x = hub.engine.params["pad.x"].get(), y = hub.engine.params["pad.y"].get();
    const bool active = hub.engine.params["pad.touch"].on() || hub.engine.params["pad.hold"].on();
    if (active && ! wasActive)
    {
        strokes.emplace_back();
        if (strokes.size() > 24)
            strokes.erase (strokes.begin());
    }
    if (active && (x != lastX || y != lastY) && ! strokes.empty())
    {
        strokes.back().push_back ({ x, y });
        if (strokes.back().size() > 600)
            strokes.back().erase (strokes.back().begin());
    }
    if (active || wasActive || x != lastX || y != lastY || hub.engine.padActivity.load() > 0.002f)
        repaint();
    wasActive = active;
    lastX = x;
    lastY = y;
}

//==============================================================================
void PhaseBox::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (box);
    g.fillRect (r);
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
    // the original "X": diagonals; while playing a bar sweeps the phase of the current bar
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.drawLine (r.getX(), r.getY(), r.getRight(), r.getBottom(), 1.0f);
    g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f);
    if (engine.clock.isPlaying())
    {
        const double beat = engine.clock.getBeat();
        const float ph = (float) (std::fmod (beat, 4.0) / 4.0);
        g.setColour (hot);
        g.fillRect (r.reduced (2.0f).withWidth ((r.getWidth() - 4.0f) * ph));
        g.setColour (text);
        g.setFont (maxFont (12.0f, true));
        g.drawText (juce::String ((int) std::floor (beat / 4.0) + 1) + "." + juce::String ((int) std::fmod (beat, 4.0) + 1),
                    r, juce::Justification::centred);
    }
}

void PhaseBox::mouseDown (const juce::MouseEvent&)
{
    engine.params.set ("play", engine.params["play"].on() ? 0.0f : 1.0f);
}

//==============================================================================
MainComponent::MainComponent (Engine& e)
    : engine (e),
      recIn (hub, false), recMaster (hub, true), drums (hub),
      master (hub, e.params["master"], true),
      meterL (&e.meterL), meterR (&e.meterR),
      friction (hub, e.params["friction"], false),
      quant (hub, e.params["quant"]), clockSrc (hub, e.params["clock"]),
      limiter (hub, e.params["limiter"], "LIMIT"), clockOut (hub, e.params["clockOut"], "CLK OUT"),
      tap (hub, e.params["tap"], "tap"), panic (hub, e.params["panic"], "PANIK!", true),
      muteAll (hub, e.params["muteAll"], "ALL MUTE"),
      recOut (hub, e.params["recOut"], recRed), play (hub, e.params["play"], ledGreen),
      recStems (hub, e.params["recStems"], "STEMS"),
      tempo (hub, e.params["tempo"]),
      phaseBox (e),
      bdlTime (hub, e.params["bdl.time"], 4),
      bdlFreq (hub, e.params["bdl.freq"]), bdlFb (hub, e.params["bdl.fb"]), bdlRet (hub, e.params["bdl.ret"]),
      rdlFb (hub, e.params["rdl.fb"]), rdlRand (hub, e.params["rdl.rand"]), rdlRet (hub, e.params["rdl.ret"]),
      rdlFreeze (hub, e.params["rdl.freeze"], "FREEZE"), rdlNoTrip (hub, e.params["rdl.noTrip"], "NO TRIPLETS"),
      revSize (hub, e.params["rev.size"]), revDamp (hub, e.params["rev.damp"]), revRet (hub, e.params["rev.ret"]),
      padTime (hub, e.params["pad.time"], 8), pad (hub),
      padDel (hub, e.params["pad.time"]), padFeed (hub, e.params["pad.y"]), padPan (hub, e.params["pad.pan"]),
      padCut (hub, e.params["pad.x"]), padVol (hub, e.params["pad.vol"]), padHold (hub, e.params["pad.hold"], "HOLD"),
      padClr (hub, e.params["pad.reset"], "CLR"),
      inMon (hub, e.params["in.mon"]), inA (hub, e.params["in.sendA"]), inB (hub, e.params["in.sendB"]), inC (hub, e.params["in.sendC"]),
      declick (hub, e.params["declick"], "DECLICK"),
      lockBtn (hub, e.params["lock"], "LOCK", true)
{
    setOpaque (true);
    loopIndex.rescan (engine.loopsRoot, engine.formats);

    for (int c = 0; c < Engine::numChannels; ++c)
    {
        auto* s = strips.add (new ClassicStrip (hub, c, loopIndex));
        s->wave.getBrowserSelection = [this]
        {
            auto r = loopTable.getSelectedRow();
            return juce::isPositiveAndBelow (r, loopIndex.files.size()) ? loopIndex.files[r] : juce::File();
        };
        addAndMakeVisible (s);
    }
    addAndMakeVisible (recIn);
    addAndMakeVisible (recMaster);
    addAndMakeVisible (drums);

    // ---- tables ------------------------------------------------------------
    setTable.numRows = [this] { return (int) engine.scenes.scenes.size(); };
    setTable.rowText = [this] (int r)
    {
        const auto& s = engine.scenes.scenes[(size_t) r];
        return juce::String (r + 1) + " - " + s.name + (s.tempo > 0.0 ? "   " + juce::String (s.tempo, 1) : juce::String());
    };
    setTable.rowMark = [this] (int r)
    {
        if (r == engine.scenes.current) return hot;
        if (r == engine.scenes.queued) return (juce::Time::getMillisecondCounter() / 250) % 2 ? ledYellow : juce::Colours::transparentBlack;
        return juce::Colours::transparentBlack;
    };
    setTable.onDoubleClick = [this] (int r) { engine.pickScene (r); }; // only selects – LOAD ALL / tiles load
    setTable.onSelect = [this] (int r) { if (r != engine.getPickedScene()) engine.pickScene (r); };

    loopTable.numRows = [this] { return loopIndex.files.size(); };
    loopTable.rowText = [this] (int r) { return loopIndex.files[r].getRelativePathFrom (engine.loopsRoot); };
    loopTable.onDoubleClick = [this] (int r) { engine.loadFile (engine.getSelectedChannel(), loopIndex.files[r]); };
    loopTable.dragDescription = [this] (int r) { return "loopfile:" + loopIndex.files[r].getFullPathName(); };

    logTable.numRows = [this] { return logLines.size(); };
    logTable.rowText = [this] (int r) { return logLines[r]; };

    loopRead.onClick = [this] { loopIndex.rescan (engine.loopsRoot, engine.formats); loopTable.update(); log (juce::String (loopIndex.files.size()) + " Loops gefunden"); };
    loopRead.setTooltip ("Loop-Ordner neu einlesen");
    loopFolder.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (U8 ("Loop-Ordner wählen"), engine.loopsRoot);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult().isDirectory())
                                  {
                                      engine.loopsRoot = fc.getResult();
                                      loopRead.onClick();
                                  }
                              });
    };
    loopFolder.setTooltip (U8 ("Loop-Ordner wählen (z. B. dein alter Dschihad-LOOPS-Ordner)"));
    for (juce::Component* c : std::initializer_list<juce::Component*> { &setTable, &loopTable, &logTable, &loopFolder, &loopRead })
        addAndMakeVisible (c);

    // ---- tempo buttons -----------------------------------------------------
    for (int i = 0; i < (int) engine.tempoPresets.size(); ++i)
    {
        auto* b = tempoButtons.add (new PlainButton (juce::String (engine.tempoPresets[(size_t) i], 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")));
        b->onClick = [this, i]
        {
            if (juce::ModifierKeys::currentModifiers.isShiftDown())
            {
                engine.tempoPresets[(size_t) i] = engine.params["tempo"].get();
                tempoButtons[i]->label = juce::String (engine.tempoPresets[(size_t) i], 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
                tempoButtons[i]->repaint();
                engine.saveSettings();
            }
            else
                engine.params.set ("tempo", engine.tempoPresets[(size_t) i]);
        };
        b->setTooltip (U8 ("Klick = Tempo setzen · Shift+Klick = aktuelles Tempo hier speichern"));
        addAndMakeVisible (b);
    }

    // ---- master panel ------------------------------------------------------
    openMix.onClick = [] { SceneStore::mixdownDir().startAsProcess(); };
    openMix.setTooltip (U8 ("Mitschnitt-Ordner öffnen"));
    recStems.setTooltip (U8 ("STEMS: beim Mitschnitt zusätzlich jede Spur einzeln (Kanal 1–8, Drums, Input, FX) als WAV – "
                             "alle in einem Ordner, gleich lang und sample-genau, zum Nachbearbeiten in Ableton/Cubase. "
                             "Vor dem Start von RECORD einschalten."));
    recOut.setTooltip ("RECORD: Summe als WAV mitschneiden");
    play.setTooltip ("ON/OFF: Master-Phase starten/stoppen (Leertaste)");
    friction.setTooltip (U8 ("FRICTION: Bandbremse – alle Loops langsamer, beim Loslassen zurück in Sync (Taste F)"));
    master.setTooltip ("Master");
    linkInfo.source = [this]
    {
        const int s = engine.clock.getSource();
        return s == Clock::Link ? juce::String (engine.clock.getNumLinkPeers()) + " Peers" : s == Clock::MidiIn ? juce::String ("extern") : juce::String ("intern");
    };
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &master, &meterL, &meterR, &friction, &quant, &clockSrc, &limiter, &clockOut, &tap, &panic, &muteAll,
             &recOut, &play, &openMix, &recStems, &tempo, &linkInfo, &phaseBox })
        addAndMakeVisible (c);

    // ---- preset panel ------------------------------------------------------
    sceneMenu.getText = [this]
    {
        const int i = engine.getPickedScene() >= 0 ? engine.getPickedScene() : engine.scenes.current;
        if (! juce::isPositiveAndBelow (i, (int) engine.scenes.scenes.size()))
            return juce::String (U8 ("– keine Szene –"));
        return juce::String (i + 1) + " - " + engine.scenes.scenes[(size_t) i].name;
    };
    sceneMenu.fillMenu = [this] (juce::PopupMenu& m)
    {
        for (int i = 0; i < (int) engine.scenes.scenes.size(); ++i)
            m.addItem (i + 1, juce::String (i + 1) + " - " + engine.scenes.scenes[(size_t) i].name, true, i == engine.scenes.current);
    };
    sceneMenu.onPick = [this] (int r) { engine.pickScene (r - 1); setTable.selectRow (r - 1); };
    sceneMenu.setTooltip (U8 ("RECALL PRESET: Preset nur auswählen. Laden mit LOAD ALL (alles) oder mit den Spur-Nummern 1–8 / D (einzeln)."));
    sceneIndex.source = [this] { return engine.scenes.current >= 0 ? juce::String (engine.scenes.current + 1) : juce::String (U8 ("–")); };
    store.onClick = [this] { storeScene(); };
    store.setTooltip ("PRES. STORE: aktuellen Zustand als neue Szene speichern (Cmd+S)");
    overwrite.onClick = [this] { if (engine.getPickedScene() >= 0) engine.overwriteScene (engine.getPickedScene()); };
    overwrite.setTooltip (U8 ("Gewählte Szene überschreiben"));
    loadAll.onClick = [this] { engine.params.set ("scene.load", 1.0f); };
    loadAll.setTooltip (U8 ("LOAD ALL: gewähltes Preset komplett laden (Enter) – am nächsten Quantisierungspunkt. "
                            "Per MIDI: in den MIDI-Einstellungen „LOAD ALL“ zuweisen."));
    prev.setTooltip (U8 ("Voriges Preset wählen (lädt noch nicht)"));
    next.setTooltip (U8 ("Nächstes Preset wählen (lädt noch nicht)"));
    prev.onClick = [this] { engine.params.set ("scene.prev", 1.0f); };
    next.onClick = [this] { engine.params.set ("scene.next", 1.0f); };
    delScene.onClick = [this]
    {
        if (engine.getPickedScene() < 0) return;
        const int row = engine.getPickedScene();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, U8 ("Szene löschen"),
                                            "\"" + engine.scenes.scenes[(size_t) row].name + U8 ("\" löschen?"), U8 ("Löschen"), "Abbrechen", this,
                                            juce::ModalCallbackFunction::create ([this, row] (int r) { if (r == 1) { engine.deleteScene (row); engine.pickScene (-1); } }));
    };
    newSet.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Neue Setlist", SceneStore::setsDir().getChildFile ("Neue Setlist.json"), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) engine.newSetlist (fc.getResult().withFileExtension ("json")); });
    };
    openSet.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (U8 ("Setlist öffnen – auch .looperat-Pakete und alte DSCHIHAD-Sets"), SceneStore::setsDir(), "*");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) engine.openSetlist (fc.getResult()); });
    };
    saveSet.onClick = [this]
    {
        auto start = engine.scenes.file != juce::File() ? engine.scenes.file : SceneStore::setsDir().getChildFile ("Mastercomp.json");
        chooser = std::make_unique<juce::FileChooser> ("Setlist speichern unter (write mastercomp)", start, "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) engine.saveSetlistAs (fc.getResult().withFileExtension ("json")); });
    };
    newSet.setTooltip ("Neue, leere Setlist (Sammlung von Kompositionen)");
    openSet.setTooltip (U8 ("read mastercomp: Setlist mit allen Kompositionen öffnen – fehlende Loops werden im Loop-Ordner gesucht"));
    saveSet.setTooltip ("Sichern unter: alle Kompositionen in eine Setlist-Datei (write mastercomp)");
    packSet.setTooltip (U8 ("PACKEN: Setlist + alle benutzten Loops und Drum-Samples (auch Live-Aufnahmen) in EINE .looperat-Datei – "
                            "zum Mitnehmen auf einen anderen Mac. Laden mit „öffnen“."));
    packSet.onClick = [this]
    {
        auto name = engine.scenes.file != juce::File() ? engine.scenes.file.getFileNameWithoutExtension() : juce::String ("Looperat Set");
        chooser = std::make_unique<juce::FileChooser> (U8 ("Set packen (alle Samples in eine Datei)"),
                                                       juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (name + ".looperat"), "*.looperat");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult() == juce::File()) return;
                                  juce::String report;
                                  engine.exportPackage (fc.getResult(), report);
                              });
    };
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &sceneMenu, &sceneIndex, &store, &overwrite, &loadAll, &prev, &next, &newSet, &openSet, &saveSet, &packSet, &delScene })
        addAndMakeVisible (c);

    // ---- delay / fx panels -------------------------------------------------
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &bdlTime, &bdlFreq, &bdlFb, &bdlRet, &rdlFb, &rdlRand, &rdlRet, &rdlFreeze, &rdlNoTrip,
             &revSize, &revDamp, &revRet, &inMon, &inA, &inB, &inC,
             &padTime, &pad, &padDel, &padFeed, &padPan, &padCut, &padVol, &padHold, &padClr })
        addAndMakeVisible (c);

    // ---- system panel ------------------------------------------------------
    learn.onClick = [this] { hub.setLearnMode (! hub.learnMode); };
    learn.setTooltip ("MIDI-Learn (L): Element anklicken, dann Controller bewegen");
    setup.onClick = [this] { openSettings(); };
    drums.onOpenSetup = [this] { openSettings(); };
    uc33.onClick = [this] { switchController (engine.params["ctl.profile"].getIndex() == 0 ? 1 : 0); };
    uc33.setTooltip (U8 ("Klick = Controller umschalten: M-Audio UC-33 ⇄ Akai APC40. Jeder behält seine eigene Belegung. ▾ = einrichten"));
    ctlMenu.onClick = [this] { showControllerMenu(); };
    ctlMenu.setTooltip (U8 ("Controller einrichten: UC-33-Assistent, APC40 / APC40 mkII, LEDs, Raster umdrehen"));
    addAndMakeVisible (ctlMenu);
    apc = std::make_unique<Apc40Feedback> (engine);
    applyApcSettings();
    declick.setTooltip (U8 ("Loop-Declick: 1,5 ms Micro-Fade an der Loop-Grenze gegen Knackser"));
    compBtn.onClick = [this] { CompressorPanel::open (hub); };
    compBtn.setTooltip (U8 ("Master-Kompressor öffnen (für Live-Gigs)"));
    limBtn.onClick = [this] { LimiterPanel::open (hub); };
    limBtn.setTooltip (U8 ("Master-Limiter öffnen: Ceiling, True Peak, Lautheit (LUFS)"));
    lockBtn.setTooltip (U8 ("LOCK für die Bühne: Laden, Leeren, Löschen und Setlist-Wechsel per Maus gesperrt; Beenden fragt nach. "
                            "Spielen, Aufnehmen, Effekte und MIDI/OSC funktionieren weiter."));
    for (juce::Component* c : std::initializer_list<juce::Component*> { &learn, &setup, &uc33, &declick, &compBtn, &limBtn, &lockBtn })
        addAndMakeVisible (c);

    // ---- engine callbacks ----------------------------------------------------
    engine.onStatus = [this] (const juce::String& s) { log (s); };
    for (int c = 0; c < Engine::numChannels; ++c)
        tiles.push_back (std::make_unique<PresetTile> (hub, e.params["ch" + juce::String (c + 1) + ".loadPreset"], c, juce::String (c + 1)));
    tiles.push_back (std::make_unique<PresetTile> (hub, e.params["drum.loadPreset"], -1, "D"));
    for (auto& t : tiles)
        addAndMakeVisible (*t);
    engine.onContentChanged = [this]
    {
        refreshContent();
        // keep the SETLIST selection on the picked preset (also when picked via MIDI ◀ ▶)
        const int p = engine.getPickedScene();
        if (p >= 0 && setTable.getSelectedRow() != p)
            setTable.selectRow (p);
    };
    engine.midiMap.onLearned = [this] (Param* p, const juce::String& d) { log ("Gelernt: " + p->name + U8 (" ← ") + d); hub.repaintAll(); };
    hub.onExtraTick = [this] { tick(); };
    setWantsKeyboardFocus (true);
    setTable.update();
    loopTable.update();
    log ("Looperat bereit. " + juce::String (loopIndex.files.size()) + " Loops in " + engine.loopsRoot.getFileName());

    // UC-33 plugged in but nothing mapped yet -> offer the setup assistant right away
    juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (sp == nullptr || sp->engine.midiMap.getNumMappings() > 0)
            return;
        for (auto& d : juce::MidiInput::getAvailableDevices())
            if (d.name.toUpperCase().removeCharacters (" -").contains ("UC33"))
            {
                openControllerWizard (sp->engine);
                return;
            }
    });
}

MainComponent::~MainComponent()
{
    engine.onStatus = nullptr;
    engine.onContentChanged = nullptr;
    engine.midiMap.onLearned = nullptr;
}

void MainComponent::log (const juce::String& s)
{
    logLines.add (juce::Time::getCurrentTime().formatted ("%H:%M:%S  ") + s);
    while (logLines.size() > 200)
        logLines.remove (0);
    logTable.update();
    logTable.scrollToEnd();
}

void MainComponent::refreshContent()
{
    setTable.update();
    repaint();
}

void MainComponent::storeScene()
{
    auto* w = new juce::AlertWindow ("PRES. STORE", "Name der Szene (z. B. Track-Titel):", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", juce::String ((int) engine.scenes.scenes.size() + 1) + " - ");
    w->addButton ("Speichern", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Abbrechen", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
    {
        if (r == 1)
        {
            auto name = w->getTextEditorContents ("name").trim();
            engine.storeNewScene (name.isEmpty() ? "Szene" : name);
            engine.pickScene (engine.scenes.current);
            setTable.selectRow (engine.scenes.current);
        }
    }), true);
}

void MainComponent::tick()
{
    for (auto* s : strips)
        s->tick();
    recIn.tick();
    recMaster.tick();
    drums.tick();
    meterL.tick();
    meterR.tick();
    linkInfo.tick();
    sceneMenu.tick();
    sceneIndex.tick();
    pad.tick();
    phaseBox.tick();
    learn.toggled = hub.learnMode;
    learn.repaint();
    if (compBtn.toggled != engine.params["comp.on"].on())
    {
        compBtn.toggled = ! compBtn.toggled;
        compBtn.repaint();
    }
    if (juce::Time::getMillisecondCounter() - lastAutosave > 30000)
    {
        lastAutosave = juce::Time::getMillisecondCounter();
        engine.autosave(); // crash safety: every 30 s
    }
    if (limBtn.toggled != engine.params["limiter"].on())
    {
        limBtn.toggled = ! limBtn.toggled;
        limBtn.repaint();
    }
    if (engine.scenes.queued >= 0)
        setTable.update();
    static int slow = 0;
    if (++slow % 15 == 0)
        repaint (1216, 790, 242, 200); // system info text
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    // title
    g.setColour (juce::Colours::white);
    g.setFont (maxFont (11.5f, true));
    g.drawFittedText (U8 ("KEEP IT BROWN! >>LOOPERAT<<  nach !DSCHIHAD 3.0 by APPARAT 2004"), juce::Rectangle<int> (366, 770, 372, 18),
                juce::Justification::centredLeft, 1, 0.85f);

    // bottom panels
    const juce::Rectangle<int> panels[] = { { 12, 790, 300, 200 }, { 318, 790, 200, 200 }, { 524, 790, 202, 200 },
                                            { 740, 790, 300, 200 }, { 1046, 790, 164, 200 }, { 1216, 790, 242, 200 } };
    for (auto& p : panels)
        paintModule (g, p.toFloat());

    // master panel labels
    maxLabel (g, { 82, 794, 120, 14 }, "FRICTION  (MAIN POSITION)");
    maxLabel (g, { 82, 832, 40, 18 }, "QUANT");
    maxLabel (g, { 82, 856, 52, 18 }, "RECORD");
    maxLabel (g, { 82, 880, 60, 18 }, "TCP SYNC");
    maxLabel (g, { 82, 904, 50, 18 }, "TEMPO");
    maxLabel (g, { 82, 928, 70, 14 }, "MASTER PHASE");
    maxLabel (g, { 168, 966, 50, 18 }, "ON/OFF");

    // preset panel labels
    maxLabel (g, { 326, 794, 120, 14 }, "RECALL PRESET");
    maxLabel (g, { 326, 838, 120, 14 }, "PRES. STORE");
    maxLabel (g, { 326, 882, 120, 14 }, "LOAD ALL");
    maxLabel (g, { 326, 940, 120, 14 }, "SETLIST");

    // delay panel labels
    maxLabel (g, { 532, 794, 120, 14 }, "BAND DELAY");
    maxLabel (g, { 532, 852, 40, 14 }, "FREQ");
    maxLabel (g, { 594, 852, 40, 14 }, "FEED");
    maxLabel (g, { 656, 852, 40, 14 }, "GAIN");
    maxLabel (g, { 532, 892, 120, 14 }, "RANDOM DELAY");
    maxLabel (g, { 532, 908, 40, 14 }, "FEED");
    maxLabel (g, { 594, 908, 40, 14 }, "RAND");
    maxLabel (g, { 656, 908, 40, 14 }, "GAIN");

    // delay pad labels
    maxLabel (g, { 962, 822, 70, 12 }, "DEL", juce::Justification::centredLeft, 9.5f);
    maxLabel (g, { 962, 854, 70, 12 }, "FEED", juce::Justification::centredLeft, 9.5f);
    maxLabel (g, { 962, 886, 70, 12 }, "PAN", juce::Justification::centredLeft, 9.5f);
    maxLabel (g, { 962, 918, 70, 12 }, "CUT", juce::Justification::centredLeft, 9.5f);
    maxLabel (g, { 962, 950, 70, 12 }, "VOL", juce::Justification::centredLeft, 9.5f);

    // hall / input labels
    maxLabel (g, { 1054, 794, 120, 14 }, "HALL");
    maxLabel (g, { 1054, 810, 40, 16 }, "SIZE");
    maxLabel (g, { 1054, 832, 40, 16 }, "DAMP");
    maxLabel (g, { 1054, 854, 40, 16 }, "VOL");
    maxLabel (g, { 1054, 884, 120, 14 }, "LIVE INPUT");
    maxLabel (g, { 1054, 900, 40, 16 }, "MON");
    maxLabel (g, { 1054, 922, 40, 16 }, U8 ("→ RND"));
    maxLabel (g, { 1054, 944, 40, 16 }, U8 ("→ BND"));
    maxLabel (g, { 1054, 966, 40, 16 }, U8 ("→ HAL"));

    // system panel
    maxLabel (g, { 1224, 794, 200, 14 }, "SYSTEM");
    g.setColour (text);
    g.setFont (maxFont (10.0f));
    juce::StringArray info;
    info.add ("CPU " + juce::String ((int) (engine.deviceManager.getCpuUsage() * 100.0)) + " %");
    {
        juce::String dyn;
        dyn << "COMP " << (engine.params["comp.on"].on() ? juce::String (engine.compressor.getGainReductionDb(), 1) + " dB" : juce::String ("aus"))
            << "  ·  LIMIT " << (engine.params["limiter"].on() ? juce::String (engine.limiter.getGainReductionDb(), 1) + " dB" : juce::String ("aus"));
        const float lufs = engine.limiter.getShortTermLufs();
        if (lufs > -69.0f)
            dyn << "  ·  " << juce::String (lufs, 1) << " LUFS";
        info.add (dyn);
    }
    if (auto* dev = engine.deviceManager.getCurrentAudioDevice())
    {
        info.add (dev->getName());
        info.add (juce::String ((int) dev->getCurrentSampleRate()) + " Hz / " + juce::String (dev->getCurrentBufferSizeSamples()) + " Samples");
    }
    else
        info.add (U8 ("kein Audio-Gerät – SETUP"));
    info.add ("OSC Port " + juce::String (engine.osc.getPort()) + "   MIDI-Maps " + juce::String (engine.midiMap.getNumMappings()));
    info.add (U8 ("Kanal wählen: Klick auf Modul / Tab"));
    g.drawMultiLineText (info.joinIntoString ("\n"), 1224, 924, 226);
    {
        // dropouts: device xruns + blocks that nearly missed their deadline
        const int xr = juce::jmax (0, engine.deviceManager.getXRunCount());
        const int ov = engine.overloadCount.load();
        g.setFont (maxFont (9.5f, xr + ov > 0));
        g.setColour (xr + ov > 0 ? recRed : text.withAlpha (0.7f));
        g.drawText (U8 ("Aussetzer ") + juce::String (xr) + U8 (" · Überlast ") + juce::String (ov),
                    1340, 888, 112, 20, juce::Justification::centredLeft);
    }

    if (engine.params["lock"].on())
    {
        g.setColour (recRed);
        g.fillRect (1290, 793, 160, 15);
        g.setColour (juce::Colours::white);
        g.setFont (maxFont (10.0f, true));
        g.drawText (U8 ("GESPERRT – LIVE-MODUS"), 1290, 793, 160, 15, juce::Justification::centred);
    }
}

void MainComponent::resized()
{
    for (int c = 0; c < Engine::numChannels; ++c)
    {
        const int col = c / 4, row = c % 4;
        strips[c]->setBounds (12 + col * 728, 8 + row * (ClassicStrip::H + 4), ClassicStrip::W, ClassicStrip::H);
    }
    recIn.setBounds (12, 544, ClassicStrip::W, 46);
    setTable.setBounds (12, 596, 228, 150);
    loopTable.setBounds (243, 596, 228, 150);
    logTable.setBounds (474, 596, 228, 150);
    loopFolder.setBounds (243, 748, 70, 16);
    loopRead.setBounds (316, 748, 40, 16);

    drums.setBounds (740, 544, DrumPanel::W, DrumPanel::H);
    for (int c = 0; c < Engine::numChannels && c < (int) tiles.size(); ++c)
    {
        auto b = strips[c]->getBounds();
        tiles[(size_t) c]->setBounds (b.getRight() + 4, b.getBottom() - 20, 16, 18);
    }
    if (tiles.size() > (size_t) Engine::numChannels)
        tiles.back()->setBounds (drums.getRight() + 4, drums.getBottom() - 20, 16, 18);
    recMaster.setBounds (740, 724, ClassicStrip::W, 46);

    for (int i = 0; i < tempoButtons.size(); ++i)
        tempoButtons[i]->setBounds (12 + i * 50, 770, 48, 18);

    // master panel (12,790)
    master.setBounds (20, 798, 22, 184);
    meterL.setBounds (46, 798, 12, 184);
    meterR.setBounds (60, 798, 12, 184);
    friction.setBounds (82, 810, 220, 16);
    quant.setBounds (136, 832, 80, 18);
    limiter.setBounds (222, 832, 80, 18);
    recOut.setBounds (136, 856, 18, 18);
    openMix.setBounds (158, 856, 26, 18);
    recStems.setBounds (186, 856, 32, 18);
    clockOut.setBounds (222, 856, 80, 18);
    clockSrc.setBounds (136, 880, 80, 18);
    linkInfo.setBounds (222, 880, 80, 18);
    tempo.setBounds (136, 904, 64, 18);
    tap.setBounds (204, 904, 44, 18);
    panic.setBounds (252, 904, 50, 18);
    phaseBox.setBounds (82, 944, 80, 40);
    play.setBounds (218, 966, 18, 18);
    muteAll.setBounds (240, 966, 62, 18);

    // preset panel (318,790)
    sceneMenu.setBounds (326, 810, 140, 18);
    sceneIndex.setBounds (470, 810, 40, 18);
    store.setBounds (326, 854, 60, 18);
    overwrite.setBounds (390, 854, 70, 18);
    delScene.setBounds (464, 854, 46, 18);
    loadAll.setBounds (326, 898, 90, 20);
    prev.setBounds (420, 898, 44, 20);
    next.setBounds (466, 898, 44, 20);
    newSet.setBounds (326, 956, 40, 18);
    openSet.setBounds (370, 956, 50, 18);
    saveSet.setBounds (424, 956, 46, 18);
    packSet.setBounds (474, 956, 46, 18);

    // delay panel (524,790)
    bdlTime.setBounds (532, 810, 186, 38);
    bdlFreq.setBounds (532, 866, 58, 18);
    bdlFb.setBounds (594, 866, 58, 18);
    bdlRet.setBounds (656, 866, 58, 18);
    rdlFb.setBounds (532, 922, 58, 18);
    rdlRand.setBounds (594, 922, 58, 18);
    rdlRet.setBounds (656, 922, 58, 18);
    rdlFreeze.setBounds (532, 948, 70, 18);
    rdlNoTrip.setBounds (606, 948, 108, 18);

    // delay pad panel (740,790,300,200)
    padTime.setBounds (748, 798, 206, 18);
    padClr.setBounds (962, 798, 70, 18);
    pad.setBounds (748, 822, 206, 160);
    padDel.setBounds (962, 836, 70, 18);
    padFeed.setBounds (962, 868, 70, 18);
    padPan.setBounds (962, 900, 70, 18);
    padCut.setBounds (962, 932, 70, 18);
    padVol.setBounds (962, 964, 34, 18);
    padHold.setBounds (998, 964, 34, 18);

    // hall / input panel (1046,790,164,200)
    revSize.setBounds (1096, 810, 106, 18);
    revDamp.setBounds (1096, 832, 106, 18);
    revRet.setBounds (1096, 854, 106, 18);
    inMon.setBounds (1096, 900, 106, 18);
    inA.setBounds (1096, 922, 106, 18);
    inB.setBounds (1096, 944, 106, 18);
    inC.setBounds (1096, 966, 106, 18);

    // system panel (1216,790)
    learn.setBounds (1224, 810, 110, 20);
    setup.setBounds (1338, 810, 112, 20);
    uc33.setBounds (1224, 836, 88, 20);
    ctlMenu.setBounds (1314, 836, 20, 20);
    declick.setBounds (1338, 836, 112, 20);
    compBtn.setBounds (1224, 862, 110, 20);
    limBtn.setBounds (1338, 862, 112, 20);
    lockBtn.setBounds (1224, 888, 110, 20);
}

void MainComponent::openSettings()
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new SettingsPanel (engine));
    o.content->setSize (660, 720);
    o.dialogTitle = "Looperat Setup";
    o.dialogBackgroundColour = Colours::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

//==============================================================================
// Keyboard:  Space = Play · 1–8 = Mute · Shift+1–8 = Solo · Q W E R T Z U I = Stutter (halten) · Tab = Kanal wählen
//            P = PANIK · L = Learn · ↑/↓ = Szene wählen · Enter = LOAD ALL · ←/→ = vorige/nächste Szene
//            Cmd+S = PRES. STORE · F = Friction halten · M = Alle stumm · R = Rec in gewählten Kanal
static const juce::juce_wchar stutterKeys[8] = { 'q', 'w', 'e', 'r', 't', 'z', 'u', 'i' };

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    auto& p = engine.params;
    const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
    const auto code = k.getKeyCode();

    if (code == juce::KeyPress::spaceKey) { p.set ("play", p["play"].on() ? 0.0f : 1.0f); return true; }
    if (k.getModifiers().isCommandDown() && (c == 's' || code == 'S')) { storeScene(); return true; }
    if (code == juce::KeyPress::tabKey)
    {
        const int dir = k.getModifiers().isShiftDown() ? 7 : 1;
        p.set ("sel", (float) ((engine.getSelectedChannel() + dir) % 8));
        return true;
    }
    for (int i = 0; i < 8; ++i)
    {
        if (code == '1' + i)
        {
            auto id = chParam (i, k.getModifiers().isShiftDown() ? "solo" : "mute");
            p.set (id, p[id].on() ? 0.0f : 1.0f);
            return true;
        }
        if (c == stutterKeys[i] || (i == 5 && c == 'y'))
            return true; // handled in keyStateChanged
    }
    if (c == 'p') { p.set ("panic", 1.0f); return true; }
    if (c == 'l') { hub.setLearnMode (! hub.learnMode); return true; }
    if (c == 'm') { p.set ("muteAll", 1.0f); return true; }
    if (c == 'a') { p.set ("rec.in", 1.0f); return true; }
    if (code == juce::KeyPress::upKey)    { setTable.selectRow (juce::jmax (0, setTable.getSelectedRow() - 1)); return true; }
    if (code == juce::KeyPress::downKey)  { setTable.selectRow (juce::jmin ((int) engine.scenes.scenes.size() - 1, setTable.getSelectedRow() + 1)); return true; }
    if (code == juce::KeyPress::returnKey) { loadAll.onClick(); return true; }
    if (code == juce::KeyPress::leftKey)  { p.set ("scene.prev", 1.0f); return true; }
    if (code == juce::KeyPress::rightKey) { p.set ("scene.next", 1.0f); return true; }
    if (code == juce::KeyPress::escapeKey && hub.learnMode) { hub.setLearnMode (false); return true; }
    return false;
}

bool MainComponent::keyStateChanged (bool)
{
    bool handled = false;
    for (int i = 0; i < 8; ++i)
    {
        const bool down = juce::KeyPress::isKeyCurrentlyDown (stutterKeys[i])
                          || juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toUpperCase (stutterKeys[i]))
                          || (i == 5 && (juce::KeyPress::isKeyCurrentlyDown ('y') || juce::KeyPress::isKeyCurrentlyDown ('Y')));
        if (down != stutterKeysDown[(size_t) i])
        {
            stutterKeysDown[(size_t) i] = down;
            engine.params.set (chParam (i, "stut"), down ? 1.0f : 0.0f);
            handled = true;
        }
    }
    const bool f = juce::KeyPress::isKeyCurrentlyDown ('f') || juce::KeyPress::isKeyCurrentlyDown ('F');
    if (f != fWasDown)
    {
        fWasDown = f;
        engine.params.set ("friction", f ? 0.75f : 0.0f);
        handled = true;
    }
    return handled;
}

} // namespace lr
