"""Run Mic Triggers' native engine on a PCM WAV and write an editable MIDI performance."""
import argparse
import array
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import wave

ROOT = Path(__file__).resolve().parents[1]
RATE = 44100
PPQN = 960
BEND_RANGE = 48

def build(source, executable, sdk_include=None, extra=()):
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++11", "-O2", "-Wall", "-Wextra",
                    "-Werror", "-pedantic", *extra, "-I", str(ROOT / "core"), "-I",
                    str(sdk_include or ROOT / "third_party/sdk"), str(ROOT / "core/mic_triggers.cpp"),
                    str(ROOT / "core/settings.cpp"), str(source), "-o", str(executable)], check=True)

def pcm_for_engine(source, output):
    with wave.open(str(source), "rb") as wav, Path(output).open("wb") as target:
        ch, width, freq = wav.getnchannels(), wav.getsampwidth(), wav.getframerate()
        if wav.getcomptype() != "NONE" or ch not in (1, 2) or width not in (1, 2, 3, 4) or freq <= 0:
            raise ValueError(f"{source} must be a mono or stereo integer PCM WAV")
        prev = None
        index = position = 0
        while True:
            data = wav.readframes(4096)
            if not data:
                break
            if len(data) % (width * ch):
                raise ValueError(f"Incomplete WAV frame in {source}")
            converted = array.array("h")
            for offset in range(0, len(data), width * ch):
                pair = []
                for i in range(ch):
                    at = offset + i * width
                    sample = ((data[at] - 128) << 8 if width == 1
                              else int.from_bytes(data[at:at + width], "little", signed=True) >> (8 * width - 16))
                    pair.append(sample)
                if ch == 1:
                    pair.append(pair[0])
                if prev is None:
                    prev = pair
                # Linear sample-rate conversion in the desktop fixture; the device feeds 44.1 kHz directly.
                while position <= index * RATE:
                    fraction = RATE if index == 0 else position - (index - 1) * RATE
                    for a, b in zip(prev, pair):
                        converted.append((a * (RATE - fraction) + b * fraction + RATE // 2) // RATE)
                    position += freq
                index += 1
                prev = pair
            if sys.byteorder == "big":
                converted.byteswap()
            target.write(converted.tobytes())
        if not index:
            raise ValueError(f"Empty WAV in {source}")

def take(engine, source, mode, transpose, training, scratch):
    raw = scratch / "take.pcm"
    pcm_for_engine(source, raw)
    command = [str(engine), mode, str(transpose), str(raw)]
    for index, (key, clip) in enumerate(training):
        destination = scratch / f"learn-{index}.pcm"
        pcm_for_engine(clip, destination)
        command.extend((str(key), str(destination)))
    result = subprocess.run(command, stdout=subprocess.PIPE, text=True, check=True)
    events = []
    for line in result.stdout.splitlines():
        at, available, kind, key, vel, cents = line.split()
        events.append((int(at), int(available), kind, int(key), int(vel), int(cents)))
    return events

def vlq(value):
    out = bytearray([value & 127])
    value >>= 7
    while value:
        out.insert(0, (value & 127) | 128)
        value >>= 7
    return bytes(out)

def midi(events):
    # A single monophonic performance channel. Set pitch-wheel range using standard RPN 0.
    track = bytearray(b"\x00\xff\x51\x03\x07\xa1\x20")
    for cc, value in [(101, 0), (100, 0), (6, BEND_RANGE), (38, 0), (101, 127), (100, 127)]:
        track.extend(bytes([0, 0xb0, cc, value]))
    last = 0
    def push(tick, payload):
        nonlocal last
        track.extend(vlq(tick - last) + bytes(payload))
        last = tick
    def wheel(tick, cents):
        value = max(0, min(16383, 8192 + round(cents * 8192 / (BEND_RANGE * 100))))
        push(tick, (0xe0, value & 127, value >> 7))
    for at, _, kind, key, velocity, cents in sorted(events, key=lambda e: e[0]):
        tick = (at * PPQN * 2 + RATE // 2) // RATE
        if kind == "on":
            wheel(tick, cents)
            push(tick, (0x90, key, velocity))
        elif kind == "off":
            push(tick, (0x80, key, 0))
        else:
            wheel(tick, cents)
    wheel(last, 0)
    track.extend(b"\x00\xff\x2f\x00")
    return b"MThd" + struct.pack(">IHHH", 6, 0, 1, PPQN) + b"MTrk" + struct.pack(">I", len(track)) + track

def demo(path, sample_rate=RATE):
    samples = array.array("h")
    phase = 0
    parts = [(0.23, None), (0.77, "vibrato"), (0.19, None), (0.77, "slide"),
             (0.16, None), (0.22, "short"), (0.075, None), (0.22, "short"), (0.17, None)]
    for duration, kind in parts:
        count = round(sample_rate * duration)
        for n in range(count):
            if kind is None:
                samples.append(0)
                continue
            t = n / sample_rate
            if kind == "vibrato":
                freq = 220 * 2 ** (0.025 * math.sin(2 * math.pi * 5 * t))
            elif kind == "slide":
                freq = 261.625565 * 2 ** (max(0, min(1, (t-.15)/.4))/3)
            else:
                freq = 329.627557
            phase += 2 * math.pi * freq / sample_rate
            envelope = min(1, (n+1)/(sample_rate*.003), (count-n)/(sample_rate*.006))
            samples.append(round(12000 * envelope * math.sin(phase)))
    if sys.byteorder == "big":
        samples.byteswap()
    with wave.open(str(path), "wb") as f:
        f.setparams((1, 2, sample_rate, len(samples), "NONE", "not compressed"))
        f.writeframes(samples.tobytes())

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav", type=Path, nargs="?")
    parser.add_argument("--demo", action="store_true", help="use a synthesized vibrato, slide and repeated note")
    parser.add_argument("--out", type=Path, required=True, help="new .mid file to create")
    parser.add_argument("--pitch", choices=["notes", "bends"], default="bends")
    parser.add_argument("--transpose", type=int, default=0, choices=range(-48,49), metavar="SEMITONES")
    parser.add_argument("--hit", action="append", default=[], metavar="MIDI_NOTE=WAV",
                        help="train one slot from its own clip; repeat for up to eight slots")
    args = parser.parse_args()
    if args.demo == bool(args.wav) or (args.demo and args.hit) or len(args.hit)>8:
        parser.error("Choose either a WAV or --demo. Hit mode takes a WAV and one to eight --hit examples.")
    if args.out.exists():
        parser.error(f"{args.out} already exists. Choose a new output name.")
    training = []
    for item in args.hit:
        try:
            key, clip = item.split("=", 1)
            key = int(key)
            if not 0 <= key <= 127 or not clip:
                raise ValueError()
        except ValueError:
            parser.error("--hit takes a MIDI note from 0 to 127 followed by = and a WAV path")
        training.append((key, Path(clip)))
    try:
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            engine = work / "take-reader"
            build(ROOT / "tools/take_reader.cpp", engine)
            source = args.wav
            if args.demo:
                source = work / "phrase.wav"
                demo(source)
            events = take(engine, source, "hit" if training else args.pitch, args.transpose, training, work)
            content = midi(events)
            with args.out.open("xb") as target:
                target.write(content)
            print(f"{sum(e[2]=='on' for e in events)} notes, {sum(e[2]=='bend' for e in events)} bend updates")
            print(args.out)
    except (OSError, ValueError, wave.Error, subprocess.CalledProcessError) as err:
        parser.exit(1, f"Could not render take: {err}\n")

if __name__ == "__main__":
    main()
