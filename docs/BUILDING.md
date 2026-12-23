# Building and checking Mic Trigger

> For current development, use the [SDK 2 checks on main](../README.md). The packaging and device instructions below refer to earlier releases. For the 1.46 build, start from the [matching source](https://github.com/erhenius/OP-XY-Mic-Trigger/tree/4d5750f5c58a03e24e1557e0579b481947faa79b).

## SDK 1.46 hardware check

On 15 December 2026, the combined Open-XY v0.0.8.5 build passed the OP-XY menu retest. With an instrument track selected, press **Shift + Instrument** and turn **K1** through **settings** and **mod**. **MicTriggs** should open without a click. Check that Print Player still responds after leaving the menu.

If the label appears but the page stays closed, check the shared encoder registration. The display can draw the label even if knob events never reach Mic Trigger. In the tested collection, the Print Player service profile registered `pp_turn` after the shared player and display services were configured. Verify that `pp_turn` appears in the active callbacks in the SDK compile report. An entry for `pp_turn.o` in the object list alone only confirms compilation.

## SDK 1.42 collection build

The Apple Silicon collection uses Open-XY 0.0.8, SDK API 1.42 and stock OP-XY OS 1.2.1. Its baseline linked 55 machines with seven extensions. Rebuilding the baseline from source reproduced its firmware digest. This verifies the collection build; individual TE Builder downloads keep their own SDK requirements.

| Component | Evidence in the collection |
| --- | --- |
| Morph, Hocket, KILN, matriXY, Septet | The native link includes `morphcapture`, `hocket`, `kiln`, `matrixy` and `septet`. |
| Trine and TOPO | The link includes Trine as `m3probe` and TOPO as `userwt`. |
| AUX Modulation and Bar Controls | The compiler inputs include the `aux_lfo` and `bar_controls` extensions. |
| Print Player | The platform compiles its `pp_probe.cpp` integration. |
| Mic Trigger | The subsequent Hum Chords overlay adds the mic service to this baseline. Its 35 source entries passed checksum verification. Host checks covered hook selection and simulated staging. |

The baseline build receipt records offline verification. An on-device pass for an earlier SDK or standalone package applies to that build. Upstream staging subsequently declared API 1.43; this collection record covers 1.42. [Upstream SDK declaration at the checked revision](https://github.com/etcetc000/open-xy/blob/1059d7ae510f6615bb988b99433f5817a9c36d83/tooling/machines.py)

## SDK 1.46 host verification

Use Open-XY [v0.0.8.5](https://github.com/etcetc000/open-xy/tree/v0.0.8.5) at `2c4c7f426c7e9ca7e0c123f6551c1a3f0d4053ae`. Run `python3 tools/check.py --sdk ../open-xy` from this repository. The checks passed for first-note timing, note recognition, player passthrough, menu handling and WAV conversion at 44.1 and 48 kHz. These checks cover the SDK headers and host logic. The hardware result above covers the combined collection.

To test the integration with the three companion extensions, use a local Open-XY clone containing the pinned revision, the `sdk-1.46` branches of AUX Modulation, Bar Controls and Print Player. From Mic Trigger, run the following command.

```sh
python3 tools/check_sdk146.py --sdk ../open-xy --aux ../OP-XY-AUX-Modulation --bar ../OP-XY-Bar-Controls --player ../OP-XY-Print-Player
```

The check creates disposable local SDK clones, validates each patch digest, then composes the display, controller and audio sources. It checks input forwarding, unchanged mic samples, recorder ownership, stale patterns, full patterns and velocity limits. It leaves the native target manifest and existing checkouts unchanged.

## Export SDK 1.46 companion sources

Add `--output ../mic-146-sources` to the integration check above. Use a new directory. The check runs the composed controller callbacks and packet dispatch with simulated transport before it exports the platform sources and the Print Player header. The generated source adapts the note activity callback, handles Stop and pairs press and release events. It uses a single SDK telemetry dispatcher and forwards other services' packets.

The output is for collection maintainers. It depends on the three companion extension recipes and on the SDK telemetry service. Register `mt_core` and `mt_runtime` with that collection, enable the matching Print Player service profile and compile the shared units once. Keep any unrelated player or controller changes in your collection when merging the generated source. This export cannot be installed on its own. It contains no OS, machine assignments or device configuration.

## SDK 1.43 host verification

With Open-XY checked out at `1059d7ae510f6615bb988b99433f5817a9c36d83`, run `python3 tools/check.py --sdk /path/to/open-xy` from this repository. The checks passed with the 1.43 headers, including recognition, first-note timing, player input and WAV-to-MIDI conversion. The older native collection used SDK 1.42.

## Native integration requirements

Mic Trigger uses the OS 1.2.1 platform adapter and shares collection sources with Print Player, Bar Controls and AUX Modulation. A native build needs those matching sources, the original stock OS image and the pinned Blackfin toolchain. The [target manifest](../firmware/target.json) identifies the earlier baseline. For SDK 1.46, use the [companion source instructions](#export-sdk-146-companion-sources). The [source integration check](../tools/check_xy2_sources.py) compiles the composed units against a prepared collection.

## Run the checks

Double-click **Check-Mic-Triggers.command** on your Mac, or run these from the repository root.

```sh
python3 tools/check.py
python3 tools/check.py --sanitize
```

The tests cover recognition, linked syllables, hold and release, learned hits, first-note timing, native record arm, count-in and cancellation, audio/GUI delivery and WAV-to-MIDI export. The platform adapter and its source pins are under [firmware](../firmware/target.json).
