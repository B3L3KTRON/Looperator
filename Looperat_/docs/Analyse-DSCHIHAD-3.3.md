# Analyse: DSCHIHAD3.3_BELEKTRON (Max 4, binäres .pat)

Die hochgeladene Datei ist nur der **Hauptpatch** (Format `pmax`, Max 4.x).
Die Unterpatches wie `d_chan`, `d_elect`, `diskplayer`, `random_delay`, `banddelay` und `snow2` werden als bpatcher
von der Festplatte nachgeladen und sind nicht in der Datei enthalten. Ihr genaues DSP wurde deshalb aus den
Objektnamen, den Parameter-Adressen und öffentlichen Beschreibungen rekonstruiert.

## Gefundene Bausteine
| Element im Patch | Bedeutung | Umsetzung in Looperat |
|---|---|---|
| `bpatcher d_chan` ch1–ch8 | 8 Loop-Kanäle | LoopChannel ×8 |
| `bpatcher d_elect` ch9, `KAOSPHASE`, `kaosmode` | Kaos-/Elektronik-Kanal | Live-Input mit FX-Sends |
| `bpatcher diskplayer` ch10 | freier Player | SYNC aus |
| `random_delay` efx1, `banddelay` efx2, `snow2` efx3 | 3 Effekt-Busse (`effectbus_L/R`) | RND, BAND, HALL |
| `vst~` + `PLUGIN FX1` | Plugin-Slot | Roadmap |
| `/chN_Filter.x` (Default 1.), `/chN_Filter.y` (0.) | XY-Filter pro Kanal | XY-Pad, gleiche OSC-Namen |
| `/chN_PhaseDiv.x`, `LinkPhaseDivs.x` | Geschwindigkeitsteiler pro Kanal | PhaseDiv ¼–4 |
| `/Friction.x`, `/PANIK.x` | globale Performance-Regler | Friction, PANIK |
| `udpsend 192.168.100.90`, `JazzClient/JazzServer`, `/interface FX/Patterns/Load/Filter/Rastas/Mixer` | JazzMutant-Lemur-Steuerung mit Seiten | OSC mit Feedback |
| `midiout "TASCAM US-428 Port 1"`, `ctlin` | US-428-Mappings | MIDI-Learn |
| `MASTER PHASE`, `MasterTempo.val`, `masterquant`, `quant1/2`, `pow(2,$f1)`, `remotetempo`, `TCP SYNC`, `sync~`, `rate~` | Master-Phasor, Quantisierung in Zweierpotenzen, externer Sync | Clock: intern, Link, MIDI |
| `MIDISTEPSEQENCER`, `MOTION REC` | Sequencer, Reglerbewegungen aufnehmen | Roadmap |
| `RECALL PRESET`, `STORE!`, `LOAD ALL`, `coll p-loops`, `chN_recall/save_preset_loops`, umenu mit ~50 Tracknamen | Preset- und Setlist-System | Setlist mit Szenen |
| `sfrecord~`, `RECORD` | Mitschnitt | MITSCHNITT |
| `tapin~/tapout~ syncdelay`, `fuzz`, `clip~`, `gain~`, `meter~` | Sync-Delay, Verzerrung, Master | Drive, Limiter, Meter |
| `pictctrl butonALL/buton1–8.PCT` | Mute-Buttons, ALL | MUTE, ALL MUTE |

## Warum das Original auf neuen Macs nicht mehr läuft
- Der Patch braucht 32-Bit-Externals für PowerPC/Intel: `alea`, `munger`, `dcblock~`, `otudp`, `OpenSoundControl`,
  `sahx~`, `wrap~` sowie eigene Objekte wie `16stepcore` und `pushkeys`.
- Die Lemur-Hardware und der US-428-Treiber werden nicht mehr unterstützt.
