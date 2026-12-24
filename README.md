# OP-XY Mic Trigger

## SDK 2 development on main

[Open-XY SDK 2 · 387f6132](https://github.com/etcetc000/open-xy/commit/387f61321ff725949a370529003f1bffd57339d8) · [SDK 1.46 source](https://github.com/erhenius/OP-XY-Mic-Trigger/tree/4d5750f5c58a03e24e1557e0579b481947faa79b)

Host tests cover pitch, note release, menu handling and WAV conversion. This repository still requires a device integration for the microphone and the live menu. The existing standalone firmware package stays on SDK 1.46.

This repository tracks the independent Mic Trigger port. Morph R31 integrates Hum, Hit and track routing under Shift + Tempo. [R31 controls](https://github.com/erhenius/OP-XY-MORPH/blob/main/docs/QUICK_REFERENCE.md#5-mic-triggers) · [Build Morph with this feature](https://github.com/erhenius/OP-XY-MORPH/blob/main/docs/INSTALLATION.md#build-a-local-reference-package).

With the pinned SDK in a sibling folder named `open-xy`, run this check from the repository root.

```sh
python3.12 -B tools/check.py --sdk ../open-xy
```

Play an OP-XY instrument track with the internal microphone. **Hit** maps a sound you teach it to a key. **Hum** turns a sung line into pitched notes with their own attacks and lengths. Both can start an armed take on the first sound. The instrument on the track supplies the sound you hear. [How Hum detects pitch](docs/MANUAL.md#how-hum-finds-a-note)

![Four same-pitch syllables produce four attacks, followed by one held note. The pitch and timing strip follow the recognizer.](docs/images/hum.gif)

**[Illustrated player manual (PDF)](docs/Mic-Trigger-Manual.pdf)** · **[Text manual and controls](docs/MANUAL.md)** · **[Build requirements and verification](docs/BUILDING.md)** · **[Release notes](RELEASE.md)**

**[SDK 1.46 companion sources](https://github.com/erhenius/OP-XY-Mic-Trigger/archive/refs/heads/sdk-1.46.zip)** · [Build guide and checks](docs/BUILDING.md#sdk-146-host-verification)

Mic Trigger shares the audio input, display, event and transport services with AUX Modulation, Bar Controls and Print Player. It needs all three sources. Host checks passed with Open-XY v0.0.8.5. The combined development build linked and reproduced its output. **OP-XY hardware pass · 15 December 2026.** Turning K1 past **mod** opened **MicTriggs**, and Print Player continued to work in the same build. The older SDK 1.42 collection remains a separate target.

**SDK compatibility.** The Hum Chords collection kit integrates Mic Trigger with Open-XY 0.0.8 / SDK 1.42 on Apple Silicon. It requires the matching beta collection and adds scales, sung-root chords and progressions. [Collection build and verification](https://github.com/erhenius/OP-XY-Mic-Trigger/blob/c6eddfa88a5ca1095d13f3c20a773ff55aa68e36/docs/BUILDING.md#sdk-142-collection-build)

## Play your first note

1. Select the internal mic as the input. Choose an instrument track and a patch that sustains when you hold a key.
2. Open **Shift + Instrument**. Turn **K1** through **settings** and **mod** to **MicTriggs**. **K2** selects a row and **K3** or **K4** changes its value.
3. Set **active → on**, **mode → Hum** and **hear → live**. Hum a steady note, then stop. Try singing **bo-bo-bo-bo** on the same pitch, followed by one long **boooo**.
4. To record, stop the sequencer, hold **Record**, tap **Play once**, then release Record. Step 1 flashes red. The first recognized sound starts the transport and lands on step 1. Stop and press Play to hear it back.

## Teach a hit

Choose **Hit**, select **sound map** and click **K3**. Pick a slot with **K2** and click **K3** again. At **make the sound**, make one tap. At **press the note to bind**, play its destination key. Click **K2** to return and try the tap again. Each instrument track has eight slots.

![The v0.1.0 menu opens the sound map, learns a tap and binds it to C2.](docs/images/hit.gif)

An active player such as Hocket receives the mic note as a held key. A learned Hit uses its assigned key, including on tracks with the player bypassed.

## Start a take

**Live** sounds the instrument immediately, including while stopped. **Next pass** writes the recognized notes when recording and plays them as the loop comes around. You can close the menu and keep performing. One of the eight instrument tracks owns the mic at a time.

![Record and one Play press arm the sequencer. Step 1 blinks until a recognized sound starts the take.](docs/images/record-arm.gif)

## Hum scales and chords

In **MicTriggs → Hum**, choose **scale** and **root** to snap live and recorded notes to the nearest note in that scale after transposition. Equal distances resolve upward. Scale defaults to **Off**. **Pitch lock** still controls how steadily Hum tracks pitch changes.

Scroll down in **Hum** to **harmony**. **Single** plays the detected note. **Sung roots** harmonizes each detected root with two more notes from the selected scale, using Major when Scale is Off. **Progression** advances one chord per sung attack and loops the chosen preset. The Root setting transposes the progression. The preset supplies its scale, and the first sung pitch sets its register. Slides and vibrato within a syllable sustain the chord. Successive chords use nearby inversions. Each chord records as three editable notes. To restart the progression, turn Active off and on.

| Progression | Scale |
|---|---|
| I–V–vi–IV | Major |
| ii–V–I | Major |
| I–vi–ii–V | Major |
| i–VI–III–VII | Natural minor |
| i–IV | Dorian |
| I–IV–V | Major |

![One syllable per chord in C major, showing the four attacks and their chord tones.](docs/images/hum-progression.png)

Recorded notes save with the project. Mic settings and learned hit maps last for the current project session. The GIFs and original PDF walkthrough show v0.1.0. The final PDF page covers Hum progressions. The current menu uses the instrument’s native type and spacing. The captions, step lights and note strip illustrate the gestures. The Hum note timings come from the recognizer processing a synthesized phrase.

## Compatibility

The SDK 1.46 hardware test used **OP-XY OS 1.2.1** with Print Player, AUX Modulation and Bar Controls. The earlier Morph Sweep2 test covered its own collection. The current source includes the recognition engine, platform integration and desktop checks. A native firmware build requires the matching collection. See the [build requirements and SDK verification](docs/BUILDING.md).

## Development and credits

Run `python3 tools/check.py` for the recognition, transport, recording and MIDI checks. The desktop exporter and a sample MIDI file are described in the [player manual](docs/MANUAL.md#desktop-midi).

Mic Trigger is released under [GPLv3](LICENSE). The native services and audio headers use the [Open-XY SDK](https://github.com/etcetc000/open-xy). The pitch tracker and note-period table derive from kristapskristaps' [Auto Tune v0.2.2](https://github.com/kristapskristaps/xy-machines/tree/autotune-v0.2.2/extensions/autotune). Both carry the [Open-XY MIT notice](third_party/Open-XY-LICENSE.txt). The archived v0.1.0 illustrations use [Liberation Sans under the SIL Open Font License](third_party/Menu-Font-LICENSE.txt).
