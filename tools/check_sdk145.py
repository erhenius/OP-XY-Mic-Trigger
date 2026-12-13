"""Run the Mic Trigger host integration against three SDK 1.45 source bundles."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import check_xy2_sources

REVISION = "a87ae1662429d27744a6ec8d82a89a70ff5445ff"
PLATFORM = Path("sdk/platform/opxy-1.2.1")


def prepare(sdk, repo, machine, target):
    manifest = json.loads((repo / "extension-bundle.json").read_bytes())
    if manifest["id"] != machine or manifest["sdkCommit"] != REVISION or not manifest["patches"]:
        raise ValueError(f"{repo} must provide {machine} for Open-XY v0.0.8.2")
    subprocess.run(["git", "clone", "--local", "--no-hardlinks", "--quiet", "--no-checkout", sdk, target], check=True)
    subprocess.run(["git", "-C", target, "checkout", "--quiet", "--detach", REVISION], check=True)
    for entry in manifest["patches"]:
        patch = (repo / entry["path"]).resolve()
        if not patch.is_relative_to(repo) or hashlib.sha256(patch.read_bytes()).hexdigest() != entry["sha256"]:
            raise ValueError(f"Check the bundle path and checksum for {patch}")
        subprocess.run(["git", "-C", target, "apply", "--index", patch], check=True)
    return target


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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("sdk", "aux", "bar", "player"):
        parser.add_argument("--" + name, type=Path, required=True)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        check(options, Path(temp))
