"""Run the Mic Trigger host integration against three SDK 1.46 source bundles."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import check_xy2_sources

REVISION = "2c4c7f426c7e9ca7e0c123f6551c1a3f0d4053ae"
PLATFORM = Path("sdk/platform/opxy-1.2.1")


HERE = Path(__file__).resolve().parents[1] / "tests/sdk146"


def check_source(condition, message):
    if not condition:
        raise ValueError(message)


def controller_test(dest, platform, compiler):
    source = (platform / "extension_stock.cpp").read_text()
    ranges = {
        "update": ("    pp_update();", "#ifdef OPXY_PLAIN_EXTENSIONS"),
        "stop": ("    pp_stopped();", "    // Observe Stop"),
        "note": ("    if (sdk_control_activity) sdk_control_activity(track, note, velocity, true);",
                 "    const LiveInput previous = live_input;"),
        "key": ("    if (!pp_key(event,eligible))", "\n}\nvoid pp_forward(const u32* event) {"),
    }
    for name, (start, end) in ranges.items():
        check_source(source.count(start) == 1, "Missing " + name)
        begin = source.index(start)
        (dest / (name + ".inc")).write_text(source[begin:source.index(end, begin)] + "\n")
    subprocess.run([*compiler, "-O2", "-Wall", "-Werror", "-I", dest, HERE / "mic_controls.cpp",
            "-o", dest / "controls"], check=True)
    subprocess.run([dest / "controls"], check=True)


def packet_test(dest, platform, compiler, sdk):
    # Compile the exact queue implementation and the public dispatch tail.
    # The clock and the physical queue are simulated in this host translation unit.
    receiver = (platform / "mic_triggers/firmware/device121.cpp").read_text()
    start, end = "struct Incoming {", "void mt_telemetry_audio_service() {"
    check_source(receiver.count(start) == receiver.count(end) == 1, "Changed Mic Trigger receiver")
    (dest / "receiver.inc").write_text(receiver[receiver.index(start):receiver.index(end)])
    dispatch = (platform / "telemetry_native.cpp").read_text()
    key = 'extern "C" {\nvoid mt_telemetry_audio_service()'
    check_source(dispatch.count(key) == 1, "Changed dispatch boundary")
    (dest / "dispatch.inc").write_text(dispatch[dispatch.index(key):])
    subprocess.run([*compiler, "-O2", "-Wall", "-Werror", "-I", HERE.parent / "xy2_stock",
            "-I", platform, "-I", sdk / PLATFORM, "-I", sdk / PLATFORM.parent, "-I", sdk / "sdk/include", "-I", dest, HERE / "mic_packet.cpp",
            sdk / PLATFORM / "telemetry/protocol.cpp", "-o", dest / "packet"], check=True)
    subprocess.run([dest / "packet"], check=True)


def prepare(sdk, repo, machine, target):
    manifest = json.loads((repo / "extension-bundle.json").read_bytes())
    if manifest["id"] != machine or manifest["sdkCommit"] != REVISION or not manifest["patches"]:
        raise ValueError(f"{repo} must provide {machine} for Open-XY v0.0.8.5")
    subprocess.run(["git", "clone", "--local", "--no-hardlinks", "--quiet", "--no-checkout", sdk, target], check=True)
    subprocess.run(["git", "-C", target, "checkout", "--quiet", "--detach", REVISION], check=True)
    for entry in manifest["patches"]:
        patch = (repo / entry["path"]).resolve()
        if not patch.is_relative_to(repo) or hashlib.sha256(patch.read_bytes()).hexdigest() != entry["sha256"]:
            raise ValueError(f"Check the bundle path and checksum for {patch}")
        subprocess.run(["git", "-C", target, "apply", "--index", patch], check=True)
    return target


def compose(sdk, bar, player, generated, units, target):
    # Produce the shared platform units in a clean source directory.
    from compose_xy2 import compose as compose_performance
    base = Path(__file__).resolve().parents[1]
    platform = sdk / PLATFORM
    compose_performance(generated, target, sdk)
    for name in ("extension_stock", "players", "bar_dense_probe", "drum_controls_stock"):
        src = units.source(bar / PLATFORM if name == "bar_dense_probe" else platform, generated, name)
        shutil.copyfile(src, target / (name + ".cpp"))
    for name in ("pp_delivery.cpp", "pp_turn.s", "pp_display.inc", "pp_writer.hpp", "pp_engine.hpp"):
        shutil.copyfile(player / PLATFORM / name, target / name)
    shutil.copyfile(platform / "telemetry_native.cpp", target / "telemetry_native.cpp")
    for group in ("core", "firmware", "xy2"):
        dest = target / "mic_triggers" / group
        dest.mkdir(parents=True)
        for src in (base / group).iterdir():
            if src.is_file() and src.suffix in (".hpp", ".cpp"):
                shutil.copyfile(src, dest / src.name)
    patch = base / "integration/sdk-1.46/shared-services.patch"
    subprocess.run(["git", "apply", "--no-index", "--whitespace=error", patch],
                   cwd=target, check=True)
    for path in ("mt_runtime.cpp", "mt_core.cpp", "telemetry_native.cpp", "extension_stock.cpp"):
        if not (target / path).is_file():
            raise ValueError(f"Missing composed source {path}")
    print("PASS SDK 1.46 shared service composition", flush=True)


def check(args, work):
    aux = prepare(args.sdk, args.aux.resolve(), "aux_lfo", work / "aux")
    bar = prepare(args.sdk, args.bar.resolve(), "bar_controls", work / "bar")
    player = prepare(args.sdk, args.player.resolve(), "print_player", work / "player")
    sys.path.insert(0, str(player))
    from tooling import print_player_units

    generated, public = work / "generated", work / "include"
    generated.mkdir()
    public.mkdir()
    for repo, files in ((aux, ("aux_lfo_element.cpp", "track_control.cpp")), (player, ("pp_device.cpp",))):
        for name in files:
            shutil.copyfile(repo / PLATFORM / name, generated / name)
    print_player_units.source(bar / PLATFORM, generated, "bar_controls_display")
    for repo in (bar, player):
        for folder, include in ((PLATFORM, public), (Path("sdk/include/opxy"), public / "opxy")):
            include.mkdir(exist_ok=True)
            for path in (repo / folder).iterdir():
                if path.suffix not in (".hpp", ".inc", ".h") or (aux / folder / path.name).exists():
                    continue
                dest = include / path.name
                if dest.exists() and dest.read_bytes() != path.read_bytes():
                    raise ValueError(f"Conflicting source headers for {dest.name}")
                shutil.copyfile(path, dest)
    check_xy2_sources.verify(generated, public, aux)
    final = work / "composed-146"
    compose(aux, bar, player, generated, print_player_units, final)
    compiler = [os.environ.get("CXX", "c++"), "-std=c++17"]
    controller_test(work, final, compiler)
    packet_test(work, final, compiler, aux)
    if args.output:
        shutil.copytree(final, args.output / PLATFORM)
        include = args.output / "sdk/include/opxy"
        include.mkdir(parents=True)
        shutil.copyfile(player / "sdk/include/opxy/print_player.hpp", include / "print_player.hpp")
        print("Shared platform source files", args.output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("sdk", "aux", "bar", "player"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--output", type=Path, help="Export composed platform sources to a new directory")
    options = parser.parse_args()
    if options.output and options.output.exists():
        parser.error("Choose a new, empty output path")
    with tempfile.TemporaryDirectory() as temp:
        check(options, Path(temp))
