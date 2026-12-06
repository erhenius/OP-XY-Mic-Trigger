# Mic Trigger v0.1.0

First public source release for the OP-XY OS 1.2.1 Sweep2 build. Eren reported a full pass on XY2 for the Record Arm kit. The recognizer, platform code and build scripts in this release match that kit byte for byte.

- **Hit** learns up to eight sounds per instrument track. Each accepted hit plays its assigned key with attack-derived velocity.
- **Hum** tracks one vocal line. Repeated same-pitch syllables produce separate note gates. Pitch lock is adjustable in 5% steps. Transpose spans −48 to +48 semitones.
- **Recording** uses the stock Record + Play gesture from Stop. A learned Hit or recognized Hum starts the take on step 1. A keyboard note can also start the take. A second Play press selects the stock count-in.
- **Monitoring** offers Live and Next Pass. The **MicTrig** tab fits the native sidebar. The lips indicator shows when the mic is listening and when a sound is recognized.

The confirmed build kit was `Mic-Triggers-XY2-Record-Arm.zip`, SHA-256 `065f1a2b893b6af02605d727e45a2f8f48ce7523a9d0b21f0bf8bf764bd65458`. The public source archive adds the manual, animations, release notes and license. Setup requirements and staging instructions are in the [build guide](docs/BUILDING.md).
