"""Verify Mic Triggers against the AUX, Print Player and Bar Controls sources used by a collection."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import compose_xy2

ROOT=Path(__file__).resolve().parents[1]


def verify(generated, public, sdk):
    with tempfile.TemporaryDirectory() as tmp:
        work=Path(tmp)
        out=work/"composed"
        compose_xy2.compose(generated,out,sdk)
        compiler=[os.environ.get("CXX","c++"),"-std=c++11"]
        common=["-I",ROOT/"firmware","-I",ROOT/"xy2","-I",public,"-I",sdk/"sdk/platform/opxy-1.2.1","-I",sdk/"sdk/include"]
        # Host-only replacement of the Blackfin memory barrier in the SDK headers.
        subprocess.run(compiler+["-fsyntax-only","-D__builtin_bfin_ssync()=((void)0)",*common,
                       out/"pp_device.cpp",out/"bar_controls_display.cpp",out/"aux_lfo_element.cpp"],check=True)
        subprocess.run(compiler+["-fsyntax-only","-D__builtin_bfin_ssync()=((void)0)",*common,
                       out/"track_control.cpp"],check=True)
        print("PASS composed Print Player, Bar Controls, AUX and native preview translation units",flush=True)
        doubles=ROOT/"tests/xy2_stock"
        target=work/"stock-input"
        subprocess.run(compiler+["-O2","-I",doubles,*common,doubles/"capture.cpp",out/"aux_lfo_element.cpp",
                       ROOT/"xy2/collection.cpp",ROOT/"core/mic_triggers.cpp","-o",target],check=True)
        subprocess.run([target],check=True)
        recorder=work/"stock-recorder"
        subprocess.run(compiler+["-O2",*common,"-I",sdk/"sdk/platform",doubles/"recorder.cpp","-o",recorder],
                       check=True)
        subprocess.run([recorder],check=True)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("generated",type=Path,help="The three collection C++ sources after Print Player composition")
    p.add_argument("public",type=Path,help="The collection's platform include directory")
    p.add_argument("sdk",type=Path,help="The Open-XY checkout")
    args=p.parse_args()
    verify(args.generated,args.public,args.sdk)
