#!/usr/bin/env python3
"""Cross-compile the Xbox 360 build (default.xex).

  python3 scripts/build_xbox360.py [--package] [--version 1.2.3.4] [--jobs N]

Run scripts/setup_xsdk.py once first for xsdk and its toolchain. The .xex is built in build/xbox360/default.xex.
It contains no ROM data: the player's own OutRun Rev. B ROM files go in the roms folder beside it.

--package also lays out the folder as it goes on the console, with its settings, the widescreen tilemaps and the
notices, in build/xbox360/package/Cannonball/, and zips it as build/xbox360/package/cannonball-xbox360.zip.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import setup_xsdk  # noqa: E402

FOLDER = "Cannonball"
FILES = [  # (source in the repository, path in the package)
    ("platform/xbox360/config.xml", "config.xml"),
    ("res/tilemap.bin", "res/tilemap.bin"),
    ("res/tilepatch.bin", "res/tilepatch.bin"),
    ("docs/license.txt", "licenses/cannonball-license.txt"),
    ("platform/xbox360/THIRD_PARTY.md", "licenses/XBOX360.md"),
]

README = """Cannonball (the enhanced OutRun engine) for the Xbox 360, version {version}.
Built from {source}.

1. Copy this {folder} folder to the console (a USB drive or the hard disk).
2. Put your own OutRun Revision B ROM files in {folder}/roms/ (the game is not included; the files
   are checked by CRC, so their names don't matter: epr-10187.88, epr-10327a.76, epr-10328a.75 and the rest
   of the MAME "outrun" set, unzipped).
3. Start default.xex from your dashboard (Aurora, XeXMenu, ...).

Controls: left stick steer, right / left trigger accelerate / brake (RB / LB digital), A gear,
Start start, Y coin, X change view, Back the menu (settings, time trial, continuous mode, quit).

Settings are in config.xml (the menu saves to it); high scores go beside it. Optional: a file
dashboard.txt beside default.xex holding the path of a .xex (for example usb:\\Aurora\\Aurora.xex)
makes the menu's QUIT start it.
"""


def run(command, env=None):
    print("+ " + " ".join(map(str, command)), flush=True)
    subprocess.run(list(map(str, command)), cwd=ROOT, env=env, check=True)


def source_line():
    try:
        commit = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"], capture_output=True,
                                text=True, check=True).stdout.strip()
        return f"jgordon165/cannonball@{commit}"
    except (OSError, subprocess.CalledProcessError):
        return "jgordon165/cannonball"


def package(build, xsdk, version):
    out = build / "package"
    stage = out / FOLDER
    shutil.rmtree(out, ignore_errors=True)
    (stage / "roms").mkdir(parents=True)
    (stage / "licenses").mkdir()
    (stage / "res").mkdir()
    shutil.copy2(build / "default.xex", stage / "default.xex")
    for source, name in FILES:
        shutil.copy2(ROOT / source, stage / name)
    # What a game built with xsdk ships for xsdk's own notices (xsdk README.md, "Licence").
    shutil.copy2(xsdk / "LICENSE", stage / "licenses/xsdk-LICENSE.txt")
    shutil.copy2(xsdk / "THIRD_PARTY_NOTICES.md", stage / "licenses/xsdk-THIRD_PARTY_NOTICES.md")
    (stage / "roms" / "PUT_OUTRUN_REVB_ROMS_HERE.txt").write_text(
        "Copy your OutRun Revision B ROM files (MAME's outrun set, unzipped) into this folder.\n", newline="\r\n")
    (stage / "README.txt").write_text(README.format(version=version, folder=FOLDER, source=source_line()),
                                      newline="\r\n")
    archive = out / "cannonball-xbox360.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(stage.rglob("*")):
            if path.is_file():
                z.write(path, path.relative_to(out))
    return archive


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build-dir", type=Path, default=Path("build/xbox360"))
    ap.add_argument("--xsdk", type=Path, default=Path("extern/xsdk"), help="xsdk, as scripts/setup_xsdk.py built it")
    ap.add_argument("--toolchain", type=Path, default=setup_xsdk.default_toolchain())
    ap.add_argument("--jobs", type=int, default=min(os.cpu_count() or 2, 8))
    ap.add_argument("--package", action="store_true", help="also lay out and zip the folder for the console")
    ap.add_argument("--version", default="1.0.0.0", help="the .xex's version, four numbers")
    args = ap.parse_args(argv)
    if args.jobs < 1:
        ap.error("--jobs must be positive")
    if len(args.version.split(".")) != 4 or not all(p.isdigit() for p in args.version.split(".")):
        ap.error("--version takes four numbers, as 1.2.3.4")
    xsdk = (ROOT / args.xsdk).resolve()
    toolchain = args.toolchain.expanduser().resolve()
    for need, fix in ((xsdk / "cmake/xsdk.cmake", "python3 scripts/setup_xsdk.py"),
                      (xsdk / "build/libxsdk.a", "python3 scripts/setup_xsdk.py"),
                      (setup_xsdk.compiler(toolchain), "python3 scripts/setup_xsdk.py (or --toolchain DIR)")):
        if not need.is_file():
            ap.error(f"missing {need}: run {fix}")

    build = (ROOT / args.build_dir).resolve()
    env = os.environ.copy()
    env["PATH"] = str(toolchain / "bin") + os.pathsep + env.get("PATH", "")
    run(["cmake", "-S", ROOT / "platform/xbox360", "-B", build, "-G", "Ninja",
         f"-DCMAKE_TOOLCHAIN_FILE={xsdk / 'cmake/xsdk.cmake'}", f"-DXSDK_TOOLCHAIN={toolchain}",
         "-DCMAKE_BUILD_TYPE=Release", f"-DCANNONBALL_X360_VERSION={args.version}"], env)
    run(["cmake", "--build", build, "--parallel", str(args.jobs)], env)
    xex = build / "default.xex"
    if not xex.is_file():
        raise RuntimeError(f"the build made no {xex}")
    print(f"\n{xex} ({xex.stat().st_size // 1024} KB)")
    if args.package:
        print(f"package: {package(build, xsdk, args.version)}")
    print("\nOn the console: copy the Cannonball folder, then put your own OutRun Rev. B ROM files in its roms folder.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, subprocess.CalledProcessError, RuntimeError) as error:
        print(f"build_xbox360: {error}", file=sys.stderr)
        sys.exit(1)
