# Updates since v0.1.0

**SDK 1.46 · 15 December 2026.** The combined OP-XY build passed the MicTriggs menu and Print Player retest. K1 opens the menu directly from Mod. The [build guide](docs/BUILDING.md#sdk-146-hardware-check) explains how to check the shared encoder registration.

- **Hum scales** — Choose among 17 scales and 12 roots, or leave Scale off for chromatic playing. Transposition happens before snapping.
- **Hum harmony** — Play single notes, build chords from sung roots, or advance through six progressions with separate syllables. Chords record as three editable notes. See the [player guide](docs/MANUAL.md#scales-and-harmony).
- **Instrument menu** — Turn K1 from **settings** through **mod** to **MicTriggs**. All three labels use the stock instrument menu’s font and size. The selection moves one row per detent. The sound map uses the native settings rows.
- **Hit** — Teaching a slot reads the physical key and octave. Each learned sound previews and records its assigned note, including on a drum track without an active player.
- **Players** — Mic notes use the instrument’s held-key path with active players such as Hocket. Hum sustains through release. Note-off follows the route used for note-on.
- **Build and stage** — Verification accounts for the modified stock controller source and uses the matching build’s source generator when checking an earlier installation.

The integrated source retains v0.1.0’s same-pitch Hum articulation and Record + Play standby. The host checks exercise both alongside distinct Hit assignments, player gates and the native menu. The animations show v0.1.0. The illustrated PDF includes a new progression reference.

## Mic Trigger v0.1.0

First public source release for the OP-XY OS 1.2.1 Sweep2 build. Eren reported a full pass on XY2 for the Record Arm kit. The recognizer, platform code and build scripts in this release match that kit byte for byte.

- **Hit** learns up to eight sounds per instrument track. Each accepted hit plays its assigned key with attack-derived velocity.
- **Hum** tracks one vocal line. Repeated same-pitch syllables produce separate note gates. Pitch lock is adjustable in 5% steps. Transpose spans −48 to +48 semitones.
- **Recording** uses the stock Record + Play gesture from Stop. A learned Hit or recognized Hum starts the take on step 1. A keyboard note can also start the take. A second Play press selects the stock count-in.
- **Monitoring** offers Live and Next Pass. The **MicTrig** tab fits the native sidebar. The lips indicator shows when the mic is listening and when a sound is recognized.

The confirmed build kit was `Mic-Triggers-XY2-Record-Arm.zip`, SHA-256 `065f1a2b893b6af02605d727e45a2f8f48ce7523a9d0b21f0bf8bf764bd65458`. The public source archive adds the manual, animations, release notes and license. The [v0.1.0 build guide](https://github.com/erhenius/OP-XY-Mic-Trigger/blob/d730cfffeda26552edbae465445ca842dfaab0b0/docs/BUILDING.md) records the setup and staging instructions for that release.
