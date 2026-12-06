"""Build Mic Triggers from the owner's verified Sweep2 collection on Apple Silicon."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile

from xy2_target import SERVICE, apply, digest, require

KIT=Path(__file__).resolve().parents[1]
RUNS=Path.home()/"Developer/projects/Print-Player/runs"
BASE_IMAGE="72aedda61eafaef5e24de9216859cfbbb03b0e42f5b766710f806af5ae36b7e8"
STOCK="60358afdaa9b58ed40411602f6d5d4e1e3e02553ff2da7e25038e71dd002b52f"
LAYOUT="b41a7ec5b6de4e17908ce6a8d2ef6f3719c86611680a3b372fd772977e8e1177"
DEVICE_LAYOUT="6f4eb3bf451d26d38ac74c8f4d883612a209c51c6c8ff5eda3312075754c3caa"
TARGET="opxy-1.2.1"


def read(path):
    return json.loads(path.read_bytes())


def hash_bytes(data):
    return hashlib.sha256(data).hexdigest()


def choose(kind,prompt):
    command="POSIX path of (choose "+kind+' with prompt "'+prompt+'")'
    result=subprocess.run(["/usr/bin/osascript","-e",command],text=True,capture_output=True)
    require(result.returncode==0,"Cancelled.")
    return Path(result.stdout.strip())


def baseline(specified=None):
    if specified: return specified.expanduser().resolve()
    known=RUNS/"morph-sweep2-sfyepleu"
    for run in dict.fromkeys([known,*sorted(RUNS.glob("morph-sweep2-*"),reverse=True)]):
        image=run/"package/candidate/os.ldr"
        if image.is_file() and digest(image)==BASE_IMAGE: return run
    return choose("folder","Choose your previously tested Morph Sweep2 build run.")


def package(run):
    folder=run/"package"
    m=read(folder/"manifest.json"); v=read(folder/"verification.json")
    require(m["target"]==v["target"]==TARGET and v["fresh_source_rebuild_matches"] is True,
            "The SDK verification record is missing or incomplete.")
    require(digest(folder/"layout.json")==LAYOUT,"The collection layout has changed.")
    image=digest(folder/"candidate/os.ldr")
    require(image==v["os_sha256"]==m["files"]["candidate/os.ldr"],"The candidate differs from the verified image.")
    require(digest(folder/"analysis/compile-report.json")==m["files"]["analysis/compile-report.json"],
            "The compile report differs from the manifest.")
    return m,read(folder/"analysis/compile-report.json"),image


def toolchain(sdk,specified=None):
    profile=read(sdk/"profiles/toolchains.json")["hosts"]["darwin-arm64"]
    hashes={**profile["compiler"],**{"bin/bfin-elf-"+name:value for name,value in profile["tools"].items()}}
    key=hash_bytes(json.dumps(hashes,sort_keys=True).encode())
    def valid(path):
        return all((path/name).is_file() and digest(path/name)==value for name,value in hashes.items())
    candidates=([specified] if specified else [Path.home()/"Documents/TE_Builder/XY/Runtime/Blackfin"/key,
                                               *sorted(RUNS.glob("*/sdk/local/toolchain"))])
    for path in candidates:
        if valid(path): return path.resolve()
    if specified: raise ValueError("The chosen toolchain differs from the tested Apple Silicon compiler.")
    path=choose("folder","Choose the Apple Silicon Blackfin toolchain folder containing bin.")
    require(valid(path),"Compiler or assembler checksum differs from the original SDK.")
    return path.resolve()


def original_os(specified):
    path=specified or Path.home()/"Downloads/os.ldr"
    if not specified and (not path.is_file() or digest(path)!=STOCK):
        path=choose("file","Choose your original stock OP-XY 1.2.1 os.ldr.")
    require(path.is_file() and digest(path)==STOCK,"Stock OP-XY 1.2.1 checksum mismatch.")
    return path.resolve()


def machine_args(run,manifest):
    args=[]
    for entry in manifest["collection"]:
        require(isinstance(entry,dict) and set(entry) in ({"path"},{"extension"}),"Unknown collection entry.")
        kind=next(iter(entry)); original=Path(entry[kind]).expanduser()
        for folder in (original if original.is_absolute() else run/original,
                       run/"collection"/kind/original.parent.name/"source",
                       run/"collection"/kind/original.name/"source"):
            marker="extension.json" if kind=="extension" else "machine.json"
            if (folder/marker).is_file(): break
        else: raise ValueError("Missing selected "+kind+" source folder: "+str(original))
        args.extend(["--extension" if kind=="extension" else "--machine",str(folder.resolve())])
    return args


def comparison(old,new,old_manifest,new_manifest,planned):
    require(len(old["linked"])==55 and len(old["extension_memory"])==6,"Unexpected Sweep2 collection.")
    for key in ("linked","module_bytes","reserved_bytes","trine_display_pages","profiling"):
        require(old[key]==new[key],"The candidate changed "+key)
    require(set(old["extension_memory"])==set(new["extension_memory"]),"The catalog extension selection changed.")
    require(set(new["services"])==set(old["services"])|{SERVICE},"Unexpected SDK services in the new build.")
    for bucket,keys in (("dsp_bank",("base","reserved","machines")),("sample_offload",("profile","budget_bytes","requested_bytes"))):
        for key in keys: require(old[bucket][key]==new[bucket][key],bucket+"/"+key+" changed.")
    def assets(m): return {k:v for k,v in m["files"].items() if k.startswith("candidate/") and k!="candidate/os.ldr"}
    require(assets(old_manifest)==assets(new_manifest),"An installed content asset changed.")
    expected=dict(old["sources"])
    expected.update(planned)
    actual=new["sources"]
    differences=sorted(name for name in expected.keys()|actual.keys() if actual.get(name)!=expected.get(name))
    require(not differences,"Unexpected compiler input: "+", ".join(differences[:8]))
    require(new["sizes"]["allocated_span_bytes"]<=new["module_bytes"],"The complete collection does not fit.")


def build_source_hashes(base,run):
    # Each run retains both source generators. Import them together in a fresh
    # interpreter so a newer staging kit cannot change an older build's plan.
    kit=(run/"kit").resolve()
    for module in ("xy2_target.py","compose_xy2.py"):
        require((kit/"tools"/module).is_file(),f"Missing build generator in {kit}: {module}")
    script = """import hashlib, json, sys
from pathlib import Path
kit, sdk = map(Path, sys.argv[1:])
sys.path.insert(0, str(kit / 'tools'))
from xy2_target import source_plan
files = source_plan(sdk, kit)
print(json.dumps({name: hashlib.sha256(data).hexdigest() for name, data in files.items()}))
"""
    result=subprocess.run([sys.executable,"-I","-B","-c",script,str(kit),str((base/"sdk").resolve())],
                          text=True,capture_output=True)
    require(result.returncode==0,f"Could not reproduce compiler inputs for {run}: {result.stderr.strip()}")
    return json.loads(result.stdout)


def checked_build(base,run):
    before,old,old_image=package(base); after,new,new_image=package(run)
    require(old_image==BASE_IMAGE and old_image!=new_image,"The candidate or baseline is incorrect.")
    planned=build_source_hashes(base,run)
    comparison(old,new,before,after,planned)
    for name,value in planned.items():
        require(digest(run/"sdk"/name)==value,"A source changed after the build: "+name)
    return old,new,new_image


def launcher(run,image):
    require(len(image)==64 and all(ch in "0123456789abcdef" for ch in image),"Invalid build checksum.")
    app=run/"Stage-Mic-Triggers-XY2.command"
    app.write_text('#!/bin/bash\nset -eu\ncd "$(dirname "$0")"\n'
                   'exec /bin/bash kit/tools/run-python.sh kit/tools/xy2_mac.py --stage "$PWD" --expected '+image+'\n')
    app.chmod(0o755)
    return app


def build(args):
    base=baseline(args.baseline); manifest,report,image=package(base)
    require(image==BASE_IMAGE and len(report["linked"])==55 and len(report["extension_memory"])==6,
            "Select the Sweep2 run that passed on XY2.")
    compiler=toolchain(base/"sdk",args.toolchain); stock=original_os(args.stock)
    selection=machine_args(base,manifest)
    run=Path(tempfile.mkdtemp(prefix="mic-triggers-xy2-",dir=base.parent))
    print("New build folder",run,flush=True)
    shutil.copytree(KIT,run/"kit",ignore=shutil.ignore_patterns("__pycache__",".git"))
    sdk=run/"sdk"
    shutil.copytree(base/"sdk",sdk,ignore=shutil.ignore_patterns(".git","__pycache__","toolchain"))
    apply(sdk,run/"kit")
    (run/"baseline.json").write_text(json.dumps({"run":str(base),"firmware_sha256":BASE_IMAGE})+"\n")
    log=run/"build.log"
    cmd=[sys.executable,"-B",str(sdk/"sdk.py"),"build","--layout",str(base/"package/layout.json"),
         "--stock-os",str(stock),"--profiling","off","--toolchain",str(compiler/"bin"),
         "--compiler",str(compiler),"--out",str(run/"package"),*selection]
    print("Building the full collection and running the SDK's independent source rebuild.",flush=True)
    with log.open("w") as stream:
        print("Python",platform.python_version(),platform.machine(),sys.executable,file=stream,flush=True)
        result=subprocess.run(cmd,cwd=sdk,stdout=stream,stderr=subprocess.STDOUT,
                              env=dict(os.environ,TMPDIR=str(run),PYTHONDONTWRITEBYTECODE="1"))
    if result.returncode:
        print(log.read_text(errors="replace")[-3500:])
        raise ValueError("Build failed. Full log: "+str(log))
    _,new,new_image=checked_build(base,run)
    stage=launcher(run,new_image)
    print("Verified",new_image,"with",len(new["linked"]),"machines. Stage when ready:",stage,flush=True)
    subprocess.run(["/usr/bin/open","-R",str(stage)],check=False)


def previous_mic_run(base, image):
    """Find the verified local build corresponding to the firmware already on XY2."""
    failures=[]
    for run in sorted(base.parent.glob("mic-triggers-xy2-*"),reverse=True):
        verification=run/"package/verification.json"
        if not verification.is_file(): continue
        try:
            matches=read(verification).get("os_sha256")==image
        except (OSError,ValueError):
            continue
        if not matches: continue
        try:
            baseline_info=read(run/"baseline.json")
            require(baseline_info.get("firmware_sha256")==BASE_IMAGE,"Previous run uses a different Sweep2 baseline.")
            _,installed,verified=checked_build(base,run)
            require(verified==image,"Previous Mic Triggers image changed since verification.")
            return verified,installed
        except (OSError,ValueError,KeyError) as error:
            failures.append(f"{run}: {error}")
    if failures:
        raise ValueError("Could not verify the installed Mic Triggers build.\n"+"\n".join(failures))
    raise ValueError("No verified local Mic Triggers build matches the firmware on XY2. Keep the previous build run beside Sweep2.")


def staged_record(before,previous,report,image,layout,installed=None):
    device_layout=json.loads(before["layout.json"]); record=json.loads(before["build.json"])
    current=hash_bytes(before["os.ldr"])
    if current==BASE_IMAGE: current_report=previous
    elif current==image: current_report=report
    else:
        require(installed is not None and current==installed[0],
                "The connected unit does not match a verified XY2 build.")
        current_report=installed[1]
    require(current==record["firmware_sha256"],"The firmware and build record on XY2 disagree.")
    require(hash_bytes(before["layout.json"])==DEVICE_LAYOUT and all(device_layout.get(k)==v for k,v in layout.items()),
            "The connected unit's layout differs from XY2.")
    require(device_layout["selected"]==report["linked"]==record["machines"] and record["format"]=="xy-native-bundle-build/1",
            "The connected unit's selection differs from the verified build.")
    ids=[e["id"] for e in record["extensionRecords"]]
    require(ids==device_layout["extensions"] and len(ids)==6 and set(ids)==set(report["extension_memory"]),
            "The device's catalog extension records changed.")
    def size(row): return row["initialized_bytes"]+row["state_bytes"]
    def sizes(data):
        machines={n:size(data["memory"][n]) for n in data["linked"]}
        memory={"reserved_bytes":data["reserved_bytes"],"available_bytes":data["module_bytes"]-data["sizes"]["allocated_span_bytes"]}
        extensions={n:size(v) for n,v in data["extension_memory"].items()}
        return machines,memory,extensions
    machines,memory,extensions=sizes(current_report)
    require(record["machineBytes"]==machines and record["memory"]==memory and
            all(e["size"]==extensions[e["id"]] for e in record["extensionRecords"]),
            "The connected unit's build record differs from its verified collection.")
    if current==image:
        return before["build.json"]
    record["firmware_sha256"]=image
    record["machineBytes"],record["memory"],extensions=sizes(report)
    for entry in record["extensionRecords"]: entry["size"]=extensions[entry["id"]]
    return json.dumps(record,separators=(",",":")).encode()


def stage(run,expected):
    run=run.resolve(); base=Path(read(run/"baseline.json")["run"])
    previous,report,image=checked_build(base,run); layout=read(run/"package/layout.json")
    require(image==expected,"Candidate differs from the one that generated this staging launcher.")
    payload=(run/"package/candidate/os.ldr").read_bytes()
    require(hash_bytes(payload)==image,"Candidate changed before transfer.")
    sys.path.insert(0,str(run/"sdk"))
    from tooling import device
    print("Connect only XY2 in TE-boot file-transfer mode.",flush=True)
    with device.open_device() as xy:
        def snapshot():
            listing=device.Listings(xy); files={}
            for name in ("os.ldr","layout.json","build.json"):
                item=listing.child(xy.root(),name)
                require(item and not item.folder and 0<item.size<=32*1024*1024,"Unexpected /"+name)
                files[name]=listing.read(item)
            return files
        before=snapshot()
        installed_hash=hash_bytes(before["os.ldr"])
        installed=None if installed_hash in (BASE_IMAGE,image) else previous_mic_run(base,installed_hash)
        record=staged_record(before,previous,report,image,layout,installed)
        if before["os.ldr"]!=payload or before["build.json"]!=record:
            answer=subprocess.run(["/usr/bin/osascript","-e",
                'display dialog "Back up the current XY2 files and stage this verified Mic Triggers build on XY2?" '
                'buttons {"Cancel","Stage XY2"} default button "Cancel" cancel button "Cancel"'],capture_output=True)
            require(answer.returncode==0,"Staging cancelled.")
            require(snapshot()==before,"XY2 changed during confirmation.")
            root=device.private_root()/"Mic-Triggers-XY2"; root.mkdir(parents=True,exist_ok=True)
            backup=Path(tempfile.mkdtemp(prefix="xy2-",dir=root))/"transfer"
            print("Transfer backup:",backup,flush=True)
            device.push(xy,{("build.json",):record,("os.ldr",):payload},backup)
            require(snapshot()==dict(before,**{"build.json":record,"os.ldr":payload}),"XY2 readback differs.")
    print("XY2 staging verified. In TE-boot press track 2 to exit file transfer, then track 5 to write. "
          "Wait for firmware written ok before restarting.",flush=True)


def retry_stage(run):
    saved=run/"Stage-Mic-Triggers-XY2.command"
    matches=re.findall(r'^exec [^\n]+ --stage "\$PWD" --expected ([a-f0-9]{64})$',saved.read_text(),re.M)
    require(len(matches)==1,f"Could not identify the verified image in {saved}")
    stage(run,matches[0])


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--baseline",type=Path); p.add_argument("--stock",type=Path); p.add_argument("--toolchain",type=Path)
    p.add_argument("--retry-stage",type=Path); p.add_argument("--stage",type=Path); p.add_argument("--expected"); args=p.parse_args()
    require(sys.version_info>=(3,11) and platform.system()=="Darwin" and platform.machine()=="arm64",
            "Open the .command launcher on Apple Silicon with native Python 3.11 or newer.")
    print("Using Python",platform.python_version(),platform.machine(),sys.executable,flush=True)
    if args.retry_stage: retry_stage(args.retry_stage)
    elif args.stage: stage(args.stage,args.expected)
    else: build(args)


if __name__=="__main__":
    try: main()
    except (OSError,ValueError,KeyError,TypeError,subprocess.CalledProcessError,KeyboardInterrupt) as e:
        raise SystemExit("Stopped — "+str(e))
