"""Host regression checks. Optional --sdk points to an Open-XY checkout."""
import argparse
import array
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import wave

sys.dont_write_bytecode = True
import audition

def require(ok, message):
    if not ok:
        raise ValueError(message)

def read_midi(data):
    require(data[:14] == b"MThd" + struct.pack(">IHHH", 6, 0, 1, 960), "MIDI header")
    require(data[14:18] == b"MTrk" and int.from_bytes(data[18:22], "big") == len(data)-22, "Track length")
    pos, time, notes, controls = 22, 0, [], []
    while pos < len(data):
        delay = 0
        while True:
            byte = data[pos]
            pos += 1
            delay = 128*delay+(byte & 127)
            if byte < 128:
                break
        time += delay
        status = data[pos]
        pos += 1
        if status == 0xff:
            tag, length = data[pos:pos+2]
            pos += length+2
            if tag == 0x2f:
                require(pos == len(data), "Data after end of track")
                return notes, controls
        else:
            a, b = data[pos:pos+2]
            pos += 2
            require(status in (0x80, 0x90, 0xb0, 0xe0) and max(a,b)<128, "Invalid MIDI message")
            if status in (0x80, 0x90):
                notes.append((time,status,a,b))
            else:
                controls.append((time,status,a,b))
    raise ValueError("Missing end of track")

def taps(path, sequence):
    rate=44100
    pcm=array.array("h")
    for shape in sequence:
        for i in range(6000):
            freq = 210 if shape==0 else 3900
            decay = 210 if shape==0 else 410
            val = math.exp(-i/decay)*math.cos(i*2*math.pi*freq/rate)
            pcm.append(round(15000*val))
    if sys.byteorder=="big":
        pcm.byteswap()
    with wave.open(str(path),"wb") as w:
        w.setparams((1,2,rate,len(pcm),"NONE","not compressed"))
        w.writeframes(pcm.tobytes())

def end_to_end(work, sdk):
    reader=work/"reader"
    audition.build(audition.ROOT/"tools/take_reader.cpp", reader, sdk)
    for rate in (44100, 48000):
        wav=work/"hum.wav"
        audition.demo(wav,rate)
        events=audition.take(reader,wav,"bends",0,[],work)
        midi=audition.midi(events)
        notes,controls=read_midi(midi)
        attacks=[v for v in notes if v[1]==0x90]
        endings=[v for v in notes if v[1]==0x80]
        require([v[2] for v in attacks]==[57,60,64,64],"Expected A3, C4 and two attacks on E4")
        require([v[2] for v in endings]==[57,60,64,64],"Expected four matching releases")
        require(abs(attacks[0][0]-round(.23*1920))<=2,"Pitch delay shifted MIDI onset")
        require(any(v[1:]==(0xb0,6,48) for v in controls),"Pitch sensitivity RPN")
        middle=[(b*128+a-8192)*4800/8192 for time,status,a,b in controls
                if status==0xe0 and attacks[1][0]<=time<endings[1][0]]
        require(395<=max(middle)<=420 and any(130<b<270 for b in middle),"Continuous slide in MIDI")
        require(all(at<=ready for at,ready,*_ in events),"Decision before the recorded event")
        print(f"PASS WAV {rate} Hz to editable MIDI with bends")
    low,ring,recording=work/"tap.wav",work/"rim.wav",work/"take.wav"
    taps(low,[0]); taps(ring,[1]); taps(recording,[0,1,1,0])
    events=audition.take(reader,recording,"hit",0,[(36,low),(38,ring)],work)
    notes,_=read_midi(audition.midi(events))
    ons=[(time,key) for time,status,key,_ in notes if status==0x90]
    require([key for _,key in ons]==[36,38,38,36],"Hit map did not survive WAV to MIDI")
    require(all(abs(time - round(i*6000*1920/44100))<=1 for i,(time,_) in enumerate(ons)),
            "Hit classification delay shifted MIDI")
    print("PASS two trained sounds to four timed MIDI notes")

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk",type=Path)
    parser.add_argument("--sanitize",action="store_true",help="also check the native tests with address and UB sanitizers")
    args=parser.parse_args()
    inc=args.sdk.resolve()/"sdk/include" if args.sdk else None
    with tempfile.TemporaryDirectory() as tmp:
        work=Path(tmp)
        test=work/"recognition"
        flags=("-O1","-g","-fsanitize=address,undefined","-fno-sanitize-recover=all") if args.sanitize else ()
        audition.build(audition.ROOT/"tests/recognition.cpp",test,inc,flags)
        subprocess.run([str(test)],check=True)
        xy2=work/"xy2"
        audition.build(audition.ROOT/"tests/xy2.cpp",xy2,inc,flags)
        subprocess.run([str(xy2)],check=True)
        firmware=work/"xy2-firmware"
        protocol=audition.ROOT/"firmware/sdk/telemetry/protocol.cpp"
        audition.build(audition.ROOT/"tests/xy2_firmware.cpp",firmware,inc,(*flags,str(protocol),
                       "-I",str(audition.ROOT/"tests/xy2_stock")))
        subprocess.run([str(firmware)],check=True)
        stock=audition.ROOT/"tests/xy2_stock"
        start=work/"stock-first-note"
        audition.build(stock/"start.cpp",start,inc,(*flags,"-I",str(stock)))
        subprocess.run([str(start)],check=True)
        player=work/"player-input"
        audition.build(audition.ROOT/"tests/player_input.cpp",player,inc,
                       (*flags,"-I",str(audition.ROOT/"tests/xy2_stock")))
        subprocess.run([str(player)],check=True)
        menu=work/"stock-menu"
        audition.build(audition.ROOT/"tests/stock_menu.cpp",menu,inc,
                       (*flags,"-I",str(audition.ROOT/"tests/xy2_stock")))
        subprocess.run([str(menu)],check=True)
        end_to_end(work,inc)
    subprocess.run([sys.executable,"-B",str(audition.ROOT/"tests/xy2_package.py")],check=True)

if __name__=="__main__":
    main()
