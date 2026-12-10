# Mic Trigger player manual

OP-XY OS 1.2.1 · Sweep2 edition

Mic Trigger lets the internal mic play the instrument on a track. A tap can play a drum key. A sung note can play a synth with the length and phrasing of your voice. The sequencer records ordinary editable notes. The [illustrated manual](Mic-Trigger-Manual.pdf) includes the original menu walkthrough and a Hum progression reference on the final page.

## Get sound in a minute

1. Select the internal mic as the OP-XY input. Choose one of the eight instrument tracks. A patch with a sustained envelope makes it easy to hear where a Hum note ends.
2. Hold **Shift** and press **Instrument** to open the preset settings. Turn **K1** through **settings** and **mod** to **MicTriggs**.
3. Turn **K2** to select a row. Set **active → on**, **mode → Hum** and **hear → live** with **K3** or **K4**.
4. Hum a steady pitch, then stop. The lips indicator opens when a sound is recognized. The panel reports **input pitch** and **velocity**. You can leave the panel and keep playing. Headphones help when your instrument sound is loud enough to enter the microphone.

## Hit

Use a distinct short sound such as a table tap or a rim knock. Each instrument track has eight sound-map slots. A slot links a learned acoustic fingerprint to a key. The velocity comes from each new attack.

1. With the track active, choose **mode → Hit**. Use **K2** to select **sound map**, then click **K3** to open it.
2. Select a slot with **K2**. Click and release **K3**, wait for **make the sound**, then make one tap.
3. At **press the note to bind**, press a physical keyboard key. Its note name appears beside the slot. Click **K2** to return, or select another slot to teach a second sound.
4. Try the tap with **hear → live**. To change only the destination, select the learned slot and turn **K3** or **K4**. To teach it again, click **K3** on that slot. During a lesson, **K2** cancels.

![Hit learning, from the sound map to a tap bound to C2](images/hit.gif)

## Hum

Sing or hum one pitch at a time. Hold a vowel to sustain. A brief closure and fresh vowel can retrigger the same pitch, so **bo-bo-bo-bo** gives four attacks and **boooo** gives one held note. A small dip in volume or vibrato can stay inside the same note. For a clear first test, use **hear → live** with the sequencer stopped.

| Setting | Range | How to use it |
| --- | --- | --- |
| **pitch lock** | 0–100%, in 5% steps. Starts at 60%. | Lower it to follow small pitch changes sooner. Raise it when a held note crosses into its neighbour too easily. Pitch lock governs pitch changes. Use syllable articulation for another attack at the same pitch. |
| **transpose** | −48 to +48 semitones | Move the played and recorded note into the instrument’s useful register. |
| **hear** | **live** / **next pass** | Choose immediate instrument sound or hear the recorded part when the loop returns. |

![A synthesized phrase gives four short G3 notes followed by one long G3](images/hum.gif)

### How Hum finds a note

Hum listens for one voice. It averages groups of eight samples on each input channel, taking 44.1 kHz down to 5,512.5 Hz. For each snapshot it picks the channel with the greater peak-to-peak range. It compares a 96-sample window with delayed copies and sums the squared differences using fixed-point arithmetic.

The first confident minimum gives a candidate period. If a vocal resonance makes part of the cycle look like a full cycle, a substantially better match near twice or three times the delay can replace it. Parabolic interpolation refines the period between samples. A clean recent cycle can finish the search early. Hum checks up to 12 delays per 64-frame audio block and completes a full 81-delay sweep in seven blocks, about 10.2 ms. Detecting a fresh note also takes enough voiced input and attack evidence.

![Difference curve for a 220.5 Hz example tone with equally good matches at delays of 25, 50, and 75 samples. The first match gives the pitch.](images/hum-period.svg)

The period becomes a note for the selected instrument. Transpose, scale and harmony determine which notes play and record. The track synthesizes the sound. Pitch lock controls how readily a held note moves to another key. Overlapping voices can give the tracker competing periods.

### Scales and harmony

Turn **K2** to scroll to **scale**, **root** or **harmony**. Turn **K3** or **K4** to change the value. For a first scale test, use **Single**, transpose **0**, root **C** and scale **Major**. Sing F♯. It lands on G because F and G are equally close and ties resolve upward. **Off** keeps chromatic pitches.

| Harmony | What to sing | What the track plays and records |
| --- | --- | --- |
| Single | A melody | One note at a time, transposed and then snapped to the selected scale. |
| Sung roots | The root of each chord | Three notes built on each sung root by taking alternate scale tones. With C Major, singing C then D gives C–E–G then D–F–A. Scale Off uses Major for these chords. |
| Progression | One syllable per chord, even on the same pitch | The preset chooses the scale and chord order. Root sets the key. The first sung pitch sets the register, and later chords use nearby inversions. |

![Four sung attacks in C advance through C, G, A minor and F. A held vowel sustains its chord.](images/hum-progression.png)

Try **ii–V–I** for a three-attack loop or **i–IV** for a two-attack Dorian loop. Turn **active** off and back on to restart from the first chord. For the full preset list, see the [README](../README.md#hum-scales-and-chords).

## Players

Choose a player such as Hocket on the mic track and set **hear → live**. Hits send the assigned key. A Hum holds the detected pitch until release or a pitch change.

## Recording and playback

| Starting point | Action | Result |
| --- | --- | --- |
| Stopped | Hold **Record**, tap **Play once**, then release both. | Step 1 flashes red. MicTriggs shows **waiting for first hit** or **waiting for first note**. |
| Waiting | Make a learned hit or hum a note. | The transport starts at once. The first attack lands on step 1. A Hum note keeps its gate until release or Stop. |
| Waiting | Play a keyboard note first. | Stock starts the take from the keyboard. |
| Waiting | Press **Play** again, or press **Stop**. | Play selects the stock count-in. Stop cancels the waiting take. |
| Playing | Hold **Record** to punch in at the current position. | Recognized sounds go to the active mic track while recording is armed. |

With **next pass**, finish the note before the loop comes back to its attack to hear it on that pass. After a take, stop and press Play to hear it back. Save the project normally to keep the notes.

![Record arming, the first recognized note and the saved first step](images/record-arm.gif)

## Controls and status

| Control | Function |
| --- | --- |
| **Shift + Instrument** | Open the preset settings for the selected instrument track. |
| **K1 turn** | Move through **settings**, **mod** and **MicTriggs**. |
| **K2 turn** | Select a setting or one of eight hit slots. |
| **K3 / K4 turn** | Edit the selected value or change the note assigned to a learned hit. |
| **K3 / K4 click** | Open the selected sound map or start learning the selected slot. |
| **K2 click** | Cancel the current lesson or return from the sound map. |
| **Keyboard key** | Assign the key while **press the note to bind** is showing. |

| What you see | What it means |
| --- | --- |
| Closed lips / open lips | The mic is listening / a sound was recognized. |
| **waiting for mic** | Check the stock input selection. The active track is waiting for fresh internal mic input. |
| **waiting for first hit / note** | Recording is armed from Stop. Play the first sound. |
| **record armed** | The transport is running and mic notes can be written. |
| **note saved** | The sequencer accepted the note. |
| **note not saved** | The write failed. Check whether the pattern is full or its edit bank is in use. |

Only one track listens at a time. Setting **active → on** on a different instrument track transfers the mic to it. Learned maps and settings last for the current project session. Loading a project clears the maps and turns the mic off. Raw mic audio is not stored.

## Desktop MIDI

The hardware writes semitone notes. The desktop tool also supports continuous pitch bends. For a preview, play [Hum-Dev1.mid](../examples/Hum-Dev1.mid) with a ±48-semitone bend range. To convert a mono or stereo integer PCM WAV, run the appropriate command from the repository root.

```sh
python3 tools/audition.py hum.wav --pitch notes --out hum-notes.mid
python3 tools/audition.py hum.wav --pitch bends --out hum-bends.mid
python3 tools/audition.py taps.wav --hit 36=table.wav --hit 38=rim.wav --out hits.mid
```

See the [build requirements and verification record](BUILDING.md) for the supported firmware and collection.
