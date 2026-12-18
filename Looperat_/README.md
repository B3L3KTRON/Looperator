# LOOPERAT – Live-Looper für den Mac (Neubau nach !DSCHIHAD)

Looperat ist ein eigenständiger 8-Kanal-Live-Looper für aktuelle Macs (Apple Silicon und Intel, ab macOS 12).
Er baut das Bedienkonzept von Apparats Max/MSP-Patch **!DSCHIHAD 3.x** nach: acht phasenstarre Loop-Kanäle,
PhaseDiv, XY-Filter, Stutter, Slice-Patterns, Random Delay, Setlist und Lemur-Steuerung.
Max wird dafür nicht mehr gebraucht. Es gibt keine Externals und keinen 32-Bit-Ballast.

---

## 1. Bauen

### Variante A: Skript (empfohlen)
```bash
cd Looperat
chmod +x build-mac.sh
./build-mac.sh
```
Das Skript prüft Xcode und CMake und lädt beim ersten Mal JUCE 8 und Ableton Link automatisch herunter.
Am Ende liegt `dist/Looperat.app` bereit. Diese App einfach in den Programme-Ordner ziehen.

Voraussetzungen:
- **Xcode** aus dem App Store, oder nur die Command Line Tools (`xcode-select --install`)
- **CMake**, am einfachsten mit `brew install cmake`

### Variante B: Xcode-Projekt
```bash
cmake -S . -B build-mac -G Xcode
open build-mac/Looperat.xcodeproj
```
Danach in Xcode das Scheme **Looperat** wählen und ▶ drücken.

### Variante C: GitHub baut für dich
Wenn du den Ordner als Repository auf GitHub hochlädst, baut `.github/workflows/build-macos.yml`
bei jedem Push automatisch eine Universal-App und lässt die Tests laufen.
Die fertige App findest du unter **Actions → Build macOS app → Artifacts → Looperat-macOS.zip**.

> Beim ersten Start fragt macOS nach **Mikrofon** (für Live-Aufnahme) und **lokalem Netzwerk** (für Link und OSC).
> Beides bitte erlauben. Falls eine selbst gebaute App blockiert wird: Rechtsklick auf die App → Öffnen.

---

## 2. Erste Schritte
1. **SETUP** öffnen und dein Audio-Interface sowie die MIDI-Controller auswählen.
2. Loops nach `~/Music/Looperat/Loops` kopieren. Erlaubt sind WAV, AIFF, FLAC, MP3 und OGG.
   Deine alten Dschihad-AIFFs funktionieren direkt.
3. Einen Loop aus dem Browser rechts auf einen Kanal ziehen. Alternativ: Doppelklick (landet im ersten freien Kanal)
   oder ein Klick auf die Wellenform eines Kanals.
4. **PLAY** drücken (oder die Leertaste).
5. Mit **STORE!** speicherst du den aktuellen Zustand als Szene. Die Setlist ersetzt das alte Track-Menü.

### Wie das Tempo eines Loops erkannt wird
Steht eine Zahl zwischen 60 und 200 im Dateinamen (`BOSE-RMX-131`, `li_booty_144`), gilt sie als BPM des Loops.
Aus Länge und BPM wird dann die Beat-Anzahl berechnet und auf 1, 2, 4, 8, 16 … Beats gerundet.
Ohne Zahl im Namen wird das aktuelle Master-Tempo angenommen.
Liegt die Erkennung daneben, korrigierst du sie mit **÷2** oder **×2** oder per Rechtsklick auf die Wellenform (Länge = 1/2/4 Takte).

Die Wiedergabe ist **phasenstarr wie bei Dschihad**: Ändert sich das Tempo, wird der Loop schneller oder langsamer
abgespielt (Repitch) und bleibt dabei immer exakt auf dem Takt.

---

## 3. Oberfläche (Layout wie !DSCHIHAD 3.x)
- **Kanäle 1–4 links, 5–8 rechts.** Jeder Kanal ist ein horizontales Modul. Ein Klick darauf wählt den Kanal
  (gelber Rahmen); Tab wechselt den Kanal per Tastatur.
- **Kopfzeile:** ★ Laden · Loop-Menü (listet den Loop-Ordner) · ○ REC · ½ / 2× · Beats · GRID SIZ · grid · Länge in Sekunden · Positionsbalken · Pan.
- **Wellenform:** Das gerade spielende Grid-Segment ist rot/gelb, der Rest braun/weiß.
  Loops lassen sich direkt aus dem Finder auf die Wellenform ziehen.
- **Linke Iconspalte:** ⤧ SYNC · ⟵ Reverse · ✋ Overdub.
- **Fußzeile:** ✎ Pattern-Editor · ✕ leeren · □ Pattern an · PhaseDiv · Rec-Länge · lowpass-Menü · CL (Drive) · BIT (Crush) · PHASE / (Loop verkleinern, 0–15) · Startversatz.
- **Pattern-Editor (✎):** 32 gelbe Balken, jeder Balken ist ein Schritt. Die Höhe bestimmt, welches der 32 Loop-Stücke auf diesem Schritt spielt.
  Wer hineinzeichnet, schaltet das Pattern ein. CYCLE schaltet es an und aus, SPEED setzt die Schrittlänge (½ / 1 / 2).
  „würfeln“ erzeugt ein Zufalls-Pattern, die Zahl daneben bestimmt, wie stark. „linear“ setzt zurück, „rückwärts“ spielt den Loop in Stücken rückwärts.
  Das Pattern wird in den Szenen gespeichert.
- **Rechte Seite jedes Kanals:** Volume, LED-Meter, CUT / RES / RND / BND / HAL, Mute, Solo.
- **Mitte links:** INPUT-Rec-Zeile, darunter die Tabellen SETLIST, LOOPS und LOG.
- **Mitte rechts:** Drum-Step-Sequencer mit 4 Spuren, darunter die RESAMPLE-Zeile.
- **Unten:**
  - Tempo-Tasten; Shift+Klick speichert das aktuelle Tempo auf eine Taste.
  - Master (FRICTION, QUANT, RECORD, TCP SYNC, TEMPO, MASTER PHASE).
  - RECALL PRESET / PRES. STORE / LOAD ALL.
  - Band Delay und Random Delay.
  - **Delay-Pad:** Wie im Original malst du mit der Maus hinein. Solange du drückst, läuft die Summe in ein Delay im Tempo:
    X steuert den Cutoff, Y das Feedback, und die Zeit-Tasten 0.25 bis 3 setzen die Delayzeit in Beats.
    Beim Loslassen klingen die Echos aus. Die orange Spur bleibt stehen, ein Doppelklick löscht sie.
    HOLD hält den Eingang offen. DEL, FEED, PAN, CUT und VOL lassen sich auch direkt einstellen.
  - Hall und Live-Input.
  - SYSTEM (MIDI LEARN, SETUP, UC-33).

## 4. Funktionen

| Bereich | Looperat | Entsprechung in Dschihad 3.3 |
|---|---|---|
| Kanäle | 8 Loop-Kanäle, jeder mit eigener Effektkette | `d_chan` ch1–ch8 |
| Live-Aufnahme | **REC** in jeden Kanal; Start am Takt, Länge 1–16 Takte oder frei; **DUB** für Overdub | – (neu) |
| Diskplayer | **SYNC** aus: Loop läuft frei, ohne Phasenbindung | `diskplayer` ch10 |
| PhaseDiv | ¼ · ½ · 1 · 2 · 4 pro Kanal | `/chN_PhaseDiv.x` |
| Startversatz | in 16teln | MAIN POSITION |
| Reverse | pro Kanal | |
| GRID SIZ / grid | Loop in 1–64 Segmente teilen; **grid** hält das laufende Segment (Stutter), solange gedrückt | GRID SIZ, grid |
| Slice-Patterns | **RASTA** an/aus, **WÜRFELN** für ein neues Zufalls-Pattern (16 Slices) | „Rastas“ |
| Filter | XY-Pad mit X = Cutoff und Y = Resonanz; Modi LP / HP / BP / DJ | `/chN_Filter.x/.y` |
| Crush, Drive | Downsampling + Bitreduktion, Sättigung | Downsampling/Clip |
| Random Delay | Delay im Tempo; Zeit, Feedback, Filter und Panorama werden zufällig gewählt; FREEZE, NO TRIPLETS | `random_delay` (efx1) |
| Band Delay | Ping-Pong mit Bandpass im Feedback | `banddelay` (efx2) |
| Hall | Send-Hall | `snow2` (efx3) |
| Friction | Bandbremse: alle Loops werden langsamer und springen beim Loslassen zurück in den Sync | `/Friction.x` |
| PANIK | setzt alle Effekte zurück | `/PANIK.x` |
| Live-Input | Monitor plus Sends auf alle drei Effekte (Vocals „Kaoss-mäßig“ glitchen) | ch9 „Kaos“ |
| Drum-Step-Sequencer | 4 Spuren × 16 Steps mit Velocity, Pegel pro Spur, Swing, eigene Crush/Filter/Drive/Sends; eingebautes Kit (BD · Clap · Rim · Hat) oder eigene Samples | Drum-Lane unter Kanal 5–8 |
| Resampling | Summe inklusive Effekte ab dem nächsten Takt in den gewählten Kanal aufnehmen | 2. Rec-Zeile |
| Latenzausgleich | Aufnahmen werden um Ein- und Ausgangslatenz korrigiert und sitzen damit sample-genau auf dem Raster | – (neu) |
| Loop-Declick | 1,5 ms Micro-Fade an der Loop-Grenze gegen Knackser bei schlecht geschnittenen Loops | – (neu) |
| Parameter-Glättung | Volume, Pan, Sends und Filter ohne Zipper-Geräusche | – (neu) |
| Pattern-Editor | 32 Schritte von Hand zeichnen, CYCLE, SPEED, würfeln | Rasta-Pattern-Fenster |
| Delay-Pad | Zeichen-Pad mit Delay im Tempo, Spur bleibt sichtbar | Pad unten rechts |
| Stabile Rückkopplungen | Alle Delays begrenzen ihre Schleifenverstärkung und können sich nie selbst aufschaukeln | – (neu) |
| Setlist / Szenen | Szenenwechsel am Takt (quantisiert), Parameter werden mitgespeichert; Live-Aufnahmen werden dabei automatisch als WAV gesichert | Preset-Menü, STORE!, RECALL |
| Sync | intern, **Ableton Link**, externe MIDI Clock (inkl. Song Position); MIDI Clock senden | TCP SYNC, `sync~` |
| Mitschnitt | Summe als 24-Bit-WAV nach `~/Music/Looperat/Mixdowns` | RECORD (`sfrecord~`) |
| Master | Lookahead-Limiter, Pegelanzeigen | `clip~` |
| Steuerung | MIDI-Learn für **jedes** Bedienelement, OSC (TouchOSC, Lemur, Open Stage Control) mit Rückmeldung | US-428, Lemur |

---

## 5. Tastatur
| Taste | Funktion |
|---|---|
| Leertaste | Play / Stop |
| 1–8 | Mute Kanal 1–8 |
| Shift + 1–8 | Solo |
| Q W E R T Z U I | grid/Stutter Kanal 1–8 (gedrückt halten; Y geht auch statt Z) |
| Tab / Shift+Tab | nächsten / vorigen Kanal wählen |
| A | Input-Aufnahme in den gewählten Kanal |
| F | Friction (gedrückt halten) |
| P | PANIK |
| M | Alle stumm / alle an |
| L | MIDI-Learn an/aus |
| ↑ / ↓ | Szene auswählen |
| Enter | LOAD ALL: ausgewählte Szene laden (am nächsten Quantisierungspunkt) |
| ← / → | vorige / nächste Szene |
| Cmd + S | neue Szene speichern |

---

## 6. MIDI-Learn
- **LEARN** drücken. Alle lernbaren Elemente werden blau umrandet; bereits zugeordnete sind grün.
- Ein Element anklicken, dann am Controller einen Fader, Knopf oder Pad bewegen. Fertig.
- Alternativ: **Rechtsklick** auf ein Element → MIDI Learn oder Zuordnung entfernen.
- So verhalten sich die verschiedenen Elemente:
  - Fader und Knöpfe folgen dem CC-Wert.
  - Taster schalten bei Note oder CC ≥ 64 um.
  - **Stutter** ist nur aktiv, solange die Taste gehalten wird.
  - Auswahlfelder schalten per Note weiter.
- Mappings werden automatisch gespeichert. Unter SETUP kannst du sie exportieren und importieren,
  zum Beispiel als eigene Datei pro Controller.

### M-Audio UC-33 / UC-33e (Controller-Assistent)
Ist ein UC-33 angeschlossen und noch nichts belegt, öffnet Looperat beim Start automatisch den Assistenten.
Später findest du ihn unter **SETUP → UC-33 einrichten …**.
Der Assistent zeigt nacheinander jedes Element im Schema orange an. Du bewegst es am Gerät, fertig.
Welches UC-33-Preset aktiv ist, spielt keine Rolle. Wichtig ist nur, dass jedes Element eine eigene Nachricht sendet.
Schicken zwei Elemente dasselbe, warnt der Assistent.

| UC-33 | Looperat |
|---|---|
| Fader F1–F8 | Lautstärke Kanal 1–8 |
| Fader F9 | Friction (Bandbremse; ganz unten = aus) |
| Regler-Reihe 1 (C10–C17) | Filter-Cutoff Kanal 1–8 |
| Regler-Reihe 2 (C18–C25) | PHASE / Kanal 1–8 (Loop verkleinern bis „drrrr“) |
| Regler-Reihe 3 (C26–C33) | Random-Delay-Send Kanal 1–8 |
| Tasten B34–B41 | Mute Kanal 1–8 |
| Tasten B42–B47 | Play/Stop · PANIK · Szene zurück · Szene vor · RND Freeze · All Mute |

Stutter liegt auf der Mac-Tastatur (Q W E R T Z U I, gedrückt halten). Das UC-33 hat zu wenige Tasten,
um Stutter zusätzlich pro Kanal zu belegen.

Der Assistent erkennt selbst, ob eine Taste beim Loslassen etwas sendet (Taster) oder ob sie rastet.
Bei rastenden Tasten folgt der Schalter in Looperat dem Zustand der Taste.
Die Belegung wird zusätzlich als `~/Music/Looperat/Controller-UC-33.json` gesichert.

Wird das UC-33 nicht als MIDI-Eingang erkannt, kannst du es über seinen MIDI-Ausgang (5-Pol-DIN) an ein beliebiges
MIDI-Interface anschließen. Das funktioniert immer.

### Tascam US-428
Für das US-428 gibt es keinen Treiber für Apple Silicon. Der letzte Mac-Treiber (3.4.0) unterstützt nur Mac OS X
auf PowerPC und Intel. Auf einem aktuellen Mac wird es weder als Audio-Interface noch als Controller erkannt.

---

## 7. OSC (TouchOSC, Lemur, Open Stage Control)
- Looperat empfängt standardmäßig auf **Port 8000**. Die IP-Adresse des Macs steht im SETUP.
- Adressen: `/<parameter>` mit Werten zwischen 0 und 1. Beispiele:
  `/ch1/vol`, `/ch1/fltX`, `/ch1/fltY`, `/ch1/stut`, `/ch1/speed`, `/ch1/rec`, `/friction`, `/panic`, `/scene/next`.
  Das Präfix `/looperat/…` funktioniert ebenfalls.
- **Alte Dschihad-Lemur-Templates** funktionieren weiter: `/ch1_Filter.x`, `/ch1_Filter.y`, `/ch1_PhaseDiv.x`,
  `/Friction.x`, `/PANIK.x` werden erkannt.
- Feedback (Motorfader, LEDs am Tablet): Im SETUP Host und Port des Tablets eintragen und „Feedback senden“ einschalten.
- Ein Rechtsklick auf ein Element kopiert seine OSC-Adresse.

---

## 8. Sync
- **Intern**: Tempo per Ziehen auf der BPM-Anzeige, Doppelklick zum Eintippen, oder TAP.
- **Link**: Tempo und Start/Stop laufen synchron mit Ableton Live und allen Link-Apps im gleichen Netzwerk.
- **MIDI Clock**: folgt einer externen Clock (Start, Stop, Continue, Song Position).
- **CLK OUT**: sendet MIDI Clock an den Ausgang, der im SETUP gewählt ist (für Drummachines, Synths, Kaoss Pad).

---

## 9. Ordner
```
~/Music/Looperat/Loops        deine Loops (der Browser-Ordner lässt sich ändern)
~/Music/Looperat/Sets         Setlists (*.json)
~/Music/Looperat/Recordings   live aufgenommene Loops, die in Szenen gespeichert wurden
~/Music/Looperat/Mixdowns     Mitschnitte der Summe
~/Library/Application Support/Looperat   Einstellungen und MIDI-Mappings
```

---

## 10. Projektstruktur
```
Source/Engine     Audio-Engine: Clock (Link/MIDI), LoopChannel, Effekte, Szenen-Swap
Source/Control    MIDI-Learn, OSC, Setlist-Dateien
Source/UI         Oberfläche (JUCE)
Tests             Offline-Tests der Engine (Timing, Stutter, Aufnahme, MIDI, Szenen …)
```
Die Tests baust und startest du so: `cmake --build build-mac --config Release --target LooperatTests`,
danach `build-mac/LooperatTests_artefacts/Release/LooperatTests`.

---

## 11. Noch nicht drin (Ideen für die nächste Runde)
- VST/AU-Plugin-Slot im Effektweg (im Original: PLUGIN FX1)
- Motion-Recording von Reglerbewegungen (MOTION REC) und MIDI-Ausgabe des Step-Sequencers
- Looperat selbst als AU/VST3-Plugin für Ableton (JUCE kann das, ist im Projekt aber noch nicht aktiviert)
- Time-Stretch ohne Tonhöhenänderung als Alternative zum Repitch

---

## Lizenzen
- **JUCE 8**: AGPLv3 oder kommerzielle JUCE-Lizenz.
- **Ableton Link**: GPLv2 oder kommerzielle Lizenz von Ableton.

Für den eigenen Gebrauch spielt das keine Rolle. Wer Looperat weitergibt, muss den Quellcode unter GPL/AGPL
offenlegen oder die kommerziellen Lizenzen erwerben.

„!DSCHIHAD“ ist ein Werk von Sascha Ring (Apparat). Looperat ist ein unabhängiger Neubau
und enthält keinen Code aus dem Original-Patch.

## Neu in dieser Version

- **Wellenform = Grid-Auswahl:** Klick wählt einen Grid-Teil, Ziehen mehrere, Doppelklick den ganzen Loop. Nur der orange Bereich läuft – im Takt. Laden nur noch per Drag & Drop oder Rechtsklick.
- **PHASE /** (wie im Original, aber stufenlos): macht den orangen Bereich immer kürzer und startet dabei stets von vorne – über Stutter und „drrrr“ bis zum Ton (15 = 1 ms ≈ 1 kHz). Liegt beim UC-33 auf Regler-Reihe 2 (128 Stufen).
- **grid (Stutter):** startet am Anfang des aktuellen Grid-Teils, spielt ihn zweimal und halbiert dann die Länge bei jeder Wiederholung – bis hinunter zu 1 ms, also bis zum Ton.
- **RND (Würfel-Symbol im Kanal, auch im Pattern-Editor):** springt bei jedem Grid-Schritt zufällig zwischen den Teilen der Auswahl – Vocal-Cuts.
- **Delay-Pad CLR:** löscht Zeichnung, setzt X/Y zurück und stoppt die Echos.
- **Drum-Würfel** (Würfel-Symbol unten links im Drum-Modul): jeder Klick würfelt ein neues Pattern – Kick auf der 1, Clap auf 2 und 4, Hats als 8tel, 16tel oder Offbeats, Rims synkopiert. Per MIDI-Learn auf eine Taste legbar (`drum.dice`).
- **Master-Kompressor** (Knopf **COMP** im SYSTEM-Feld öffnet das Fenster): Bus-Kompressor im Stil der klassischen VCA-Summenkompressoren mit festen Stufen für RATIO (1,5/2/4/10:1), ATTACK (0,1–30 ms) und RELEASE (0,1–1,2 s oder AUTO), dazu Soft-Knee, Sidechain-Hochpass gegen Pumpen durch die Kick, MAKEUP und MIX für Parallel-Kompression. Übertragungskurve mit Live-Punkt, GR-Meter und Verlauf, Presets GLUE · PUNCH · LIVE SAFE · PARALLEL. Ohne Latenz, klickfrei schaltbar, sitzt vor Master-Fader und Limiter; die Einstellungen bleiben gespeichert.
- **Master-Limiter** (Knopf **LIMITER** im SYSTEM-Feld; **LIMIT** im Friction-Feld schaltet ihn weiterhin an/aus): Brickwall-Limiter mit Look-ahead (0,5 / 1,5 / 5 ms) und True-Peak-Erkennung (4-fach überabgetastet nach ITU-R BS.1770), dadurch kein Überschwingen. GAIN (lauter machen), CEILING in dBTP, RELEASE 10 ms – 1 s oder AUTO, Stereo-LINK. Anzeige: Pegel- und GR-Verlauf, GR- und Ausgangsmeter, Lautheit Momentary/Short-Term in LUFS (EBU R128) und gehaltener True-Peak-Max. Presets LIVE SAFE · LOUD · TRANSPARENT. Konstante Latenz (~1,6 ms), auch im Bypass – Umschalten springt nicht; das Resampling gleicht sie automatisch aus.
- **Kill-EQ pro Kanal** (LO · MID · HI unter den Send-Fadern): wie am DJ-Mixer, Trennung bei 250 Hz und 2,5 kHz (Linkwitz-Riley, 24 dB/Okt., phasenkorrigiert – alle Bänder auf 0 dB = unverändert). Ziehen = Pegel (links KILL, Mitte 0 dB, rechts +6 dB), Klick = KILL an/aus, Doppelklick = 0 dB. Per MIDI-Learn: Klick lernt den Regler, Shift+Klick die Kill-Taste.
- **KEY (Key-Lock) pro Kanal**: Tempo ändern ohne Tonhöhe. Granularer Time-Stretch (WSOLA, 40-ms-Körner mit Kreuzkorrelation) – der Loop bleibt phasenstarr zur Master-Phase, Stutter/RND/PHASE/Pattern funktionieren weiter. Aus = wie im Original (Tonhöhe folgt dem Tempo). Den Startversatz gibt es jetzt im Rechtsklick-Menü der Wellenform.
- **Live-Sicherheit**:
  - Autosave alle 30 s (Loops inkl. Live-Aufnahmen, Effekte, Pattern, Auswahl). Nach einem Absturz fragt der Looperat beim Start, ob der letzte Stand wiederhergestellt werden soll.
  - **LOCK** (SYSTEM-Feld): sperrt Laden, Leeren, Löschen und Setlist-Wechsel per Maus, Beenden fragt nach. Spielen, Aufnehmen, Effekte, MIDI und OSC laufen weiter. Rotes „GESPERRT“ zeigt den Zustand.
  - Anzeige **Aussetzer · Überlast**: Audio-Dropouts des Geräts und Blöcke, die fast zu spät fertig wurden (rot, sobald einer passiert).
- **Import alter DSCHIHAD-Sets**: „öffnen“ im SETLIST-Feld nimmt auch die alten Set-Dateien (Max-coll-Text: `1, name 130 info;`). Einträge mit Loop-Dateien werden komplette Kompositionen (8 Kanäle + 4 Drums), reine Namen werden als gleichnamige Kompositions-Datei im selben Ordner gesucht. Ergebnis: neue Setlist „Dschihad <Name>.json“.
- **Set packen** (SETLIST → „packen“): die ganze Setlist mit allen benutzten Loops und Drum-Samples – auch Live-Aufnahmen und der aktuelle Stand – in **eine** Datei `Name.looperat`. Gleichnamige Samples aus verschiedenen Ordnern werden sauber getrennt, fehlende Dateien gemeldet. **Laden** mit „öffnen“: das Paket wird nach `~/Music/Looperat/Sets/<Name>/` entpackt und die Setlist geöffnet – die Kompositionen laden die Samples von dort, egal auf welchem Mac. Manipulierte Pakete (Pfade außerhalb des Ordners) werden abgelehnt.
- **Mitschnitt mit Einzelspuren (STEMS)**: STEMS neben RECORD einschalten, dann RECORD. Es entsteht ein Ordner `Mixdowns/Looperat_<Datum>/` mit `00 Master.wav` (fertige Summe mit Kompressor/Limiter) und 11 Spuren: `01–08 Kanal 1–8`, `09 Drums`, `10 Input`, `11 FX (Delays, Hall, Pad)` – alle 24 Bit, exakt gleich lang und sample-genau ausgerichtet. Die Spuren sind vor der Master-Sektion abgegriffen (mit Kanal-Effekten, Fader, Pan); ihre Summe ergibt genau die Summe vor Kompressor/Limiter. Einfach alle Dateien in Ableton/Cubase ab Takt 1 ziehen.
- **Presets erst auf Knopfdruck laden**: Auswählen in RECALL PRESET, in der SETLIST (auch Doppelklick) oder mit ◀ ▶ (auch per MIDI) **wählt nur aus** – nichts wird geladen. Laden:
  - **LOAD ALL** (oder Enter): das gewählte Preset komplett, am nächsten Quantisierungspunkt.
  - **Spur-Nummern 1–8** rechts neben den Modulen: nur diese Spur (Loop + ihre Einstellungen) aus dem gewählten Preset; die anderen Spuren, das Tempo und das laufende Preset bleiben.
  - **D** neben dem Drumcomputer: nur die Drums (Samples + Pattern) aus dem gewählten Preset.
  - Orange Rahmen um die Nummern = ein anderes Preset ist gewählt; Tooltip zeigt, welcher Loop geladen würde. Alle Lade-Knöpfe sind per MIDI-Learn zuweisbar.
- **Drum-Machine spielt externe Drum-Machine (MIDI)**: **MIDI** im Drum-Modul einschalten – das Pattern sendet zusätzlich MIDI-Noten (sample-genau, mit Swing und Anschlagstärke = Step-Wert × Spur-Level) über den MIDI-Ausgang aus SETUP (derselbe wie MIDI Clock). **▾** daneben: MIDI-Kanal (Standard 10 = TR-8/GM-Drums), Note pro Spur (TR-8-Liste: BD, SD, Toms, RS, HC, CH, OH, Crash, Ride oder frei), „Nur MIDI“ = interne Sounds stumm. Standard: Kick 36, Clap 39, Rim 37, Hat 42. Zusammen mit CLK OUT läuft die externe Maschine auch im Tempo mit; Würfel und Presets steuern sie gleich mit.
- **Akai APC40 / APC40 mkII**: SYSTEM → **CONTROLLER** → „APC40 mkII einrichten“ bzw. „APC40 (erstes Modell) einrichten“. Fertige Belegung, kein Anlernen nötig; der Controller wird automatisch in den Modus „Alternate Ableton Live“ geschaltet und alle LEDs zeigen den Zustand des Looperat (wird beim Beenden zurückgesetzt). Die 8 APC-Spuren = die 8 Looperat-Kanäle:

  | APC40 | Looperat |
  |---|---|
  | Fader 1–8 | Lautstärke |
  | obere Regler (Track/Pan) 1–8 | Filter CUT |
  | Device-Regler 1–8 | PHASE / (Loop verkleinern bis zum Ton) |
  | Activator (Spur-Nummer) | MUTE – leuchtet, wenn die Spur spielt |
  | Solo / Record-Arm | SOLO / Aufnahme in die Spur |
  | Clip Stop | Stutter – solange gedrückt |
  | Track Select | diese Spur aus dem gewählten Preset laden (leuchtet, wenn ein anderes Preset gewählt ist) |
  | Clip-Raster Reihe 1–4 | Viertel 1–4 des Loops wählen (orange = gewählt, weiß/grün = läuft gerade) |
  | Clip-Raster Reihe 5 | ganzer Loop |
  | Scene Launch 1 / 2 | Preset zurück / vor (nur auswählen) |
  | Scene Launch 3 | LOAD ALL (leuchtet, wenn ein anderes Preset wartet) |
  | Scene Launch 4 / 5 | Drum-Würfel / Drums aus Preset laden |
  | Stop All Clips | ALL MUTE |
  | Play / Record / Tap Tempo | PLAY / Mitschnitt / TAP |
  | Master-Fader / Crossfader | MASTER / FRICTION |
  | Tempo-Regler (mkII) bzw. Cue-Level (APC40) | Tempo ±0,5 BPM pro Raste (mkII Cue-Level: fein ±0,1) |

  Falls beim mkII die Raster-Reihen vertauscht sind: ▾ → „Clip-Raster umdrehen“.
- **Controller umschalten mit einem Klick**: Der Knopf im SYSTEM-Feld zeigt den aktiven Controller (**UC-33** oder **APC40 / APC40 mkII**, dunkel = APC). Klick = umschalten – jeder Controller behält seine eigene Belegung (gesichert unter `~/Music/Looperat/Controller-*.json`), die APC-LEDs laufen nur, wenn der APC aktiv ist. **▾** daneben: einrichten (UC-33-Assistent, APC40 / mkII, LEDs, Raster umdrehen, Belegung anzeigen).
