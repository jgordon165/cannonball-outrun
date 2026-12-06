#!/usr/bin/env python3
"""Fetch and build xsdk for the Xbox 360 build: pinned, inside the project.

  python3 scripts/setup_xsdk.py [--toolchain DIR] [--no-toolchain] [--jobs N]

xsdk (github.com/xenosworks/xsdk, MIT) is cloned at the commit pinned below into extern/xsdk/, which is
git-ignored, and built there: libxsdk.a, the SDK a title links, and build/host/libxsc.so, xost's shader compiler
for the PC.

Its cross toolchain (GCC 15, binutils and newlib for powerpc-xsdk-elf) is xsdk's own tools/toolchain/build.sh, run
once into --toolchain (default $XSDK_TOOLCHAIN, else ~/xsdk-gcc, where xsdk's CMake toolchain file looks). It
downloads GNU's sources and takes about an hour on four cores; once the compiler is there it is not built again.
--no-toolchain only checks for it.

Linux only (Debian or Ubuntu, or WSL): build-essential ninja-build cmake python3 curl xz-utils bzip2 texinfo bison
flex libgmp-dev libmpfr-dev libmpc-dev glslang-tools. The same pin and toolchain as jgordon165/daytona-arcade-recomp,
so one ~/xsdk-gcc serves both.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
EXTERN = ROOT / "extern"

# platform/xbox360/THIRD_PARTY.md, "xsdk".
XSDK = ("https://github.com/xenosworks/xsdk.git", "9e6de98f6b5d737bce0fecd2864edae94bdd2637")
TARGET = "powerpc-xsdk-elf"


def default_toolchain():
    return Path(os.environ.get("XSDK_TOOLCHAIN") or Path.home() / "xsdk-gcc")


def compiler(prefix):
    return Path(prefix) / "bin" / f"{TARGET}-gcc"


def run(command, **kwargs):
    print("+ " + " ".join(map(str, command)), flush=True)
    subprocess.run(list(map(str, command)), check=True, **kwargs)


def fetch(url, commit, name):
    """A clone of url at commit in extern/<name>, fetched once and checked out at the pin every time."""
    dest = EXTERN / name
    if not (dest / ".git").is_dir():
        shutil.rmtree(dest, ignore_errors=True)
        run(["git", "init", "-q", dest])
        run(["git", "-C", dest, "remote", "add", "origin", url])
    have = subprocess.run(["git", "-C", dest, "cat-file", "-e", f"{commit}^{{commit}}"],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
    if not have:
        run(["git", "-C", dest, "fetch", "-q", "--depth", "1", "origin", commit])
    run(["git", "-C", dest, "checkout", "-q", "--force", commit])
    return dest


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--toolchain", type=Path, default=default_toolchain(),
                    help="where the powerpc-xsdk-elf toolchain is, or goes (default $XSDK_TOOLCHAIN or ~/xsdk-gcc)")
    ap.add_argument("--no-toolchain", action="store_true", help="never build the toolchain; fail if it is missing")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    args = ap.parse_args(argv)
    if os.name == "nt":
        sys.exit("setup_xsdk: xsdk builds on Linux (or WSL): run this there")
    prefix = args.toolchain.expanduser().resolve()

    EXTERN.mkdir(exist_ok=True)
    print(f"== Fetching xsdk {XSDK[1][:10]} (the Xbox 360 SDK)", flush=True)
    xsdk = fetch(*XSDK, "xsdk")

    if not compiler(prefix).is_file():
        if args.no_toolchain:
            sys.exit(f"setup_xsdk: no {compiler(prefix)}; run without --no-toolchain to build it")
        print(f"== Building the {TARGET} toolchain into {prefix} (once; about an hour)", flush=True)
        env = dict(os.environ, PREFIX=str(prefix), JOBS=str(args.jobs))
        run(["bash", xsdk / "tools/toolchain/build.sh"], env=env)
    if not compiler(prefix).is_file():
        sys.exit(f"setup_xsdk: the toolchain build left no {compiler(prefix)}")

    print("== Building libxsdk.a and xost's shader compiler for the PC", flush=True)
    run(["make", "-C", xsdk, f"-j{args.jobs}", f"TOOLCHAIN={prefix}/bin/{TARGET}-",
         "build/libxsdk.a", "build/host/libxsc.so"])

    if not shutil.which("glslang"):
        print("setup_xsdk: warning: no glslang on PATH; the shaders need it (Debian/Ubuntu: apt install glslang-tools)")
    print(f"\nxsdk is ready: {xsdk}\ntoolchain: {prefix}\nNext: python3 scripts/build_xbox360.py --package")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, subprocess.CalledProcessError) as error:
        print(f"setup_xsdk: {error}", file=sys.stderr)
        sys.exit(1)
