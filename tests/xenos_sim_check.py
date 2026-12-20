#!/usr/bin/env python3
"""The GPU renderer's shaders as the Xbox 360 runs them: each compiled by xost, as the Xbox 360 build does
(xsdk's tools/build_shaders.py), and its microcode run on xost's Xenos simulator (xdis/simulate.py, the ALU,
texture fetches and kills as Xenia runs them), against what OpenGL drew for the same draw (test_gpu_parity's
probe stream, gpu_gl.hpp): each sampled pixel killed or not alike, and its colour the same bytes whether the
console's target rounds or truncates the shader's floats.

    GPU_PROBE=/tmp/probe.bin test_gpu_parity 6
    xenos_sim_check.py /tmp/probe.bin --xsdk extern/xsdk [--shaders platform/xbox360/shaders] [--limit N]

The pixel's coordinates go in as the rasteriser would give them at its centre, x + 0.5 (OpenGL's and D3D10's
convention) and x (D3D9's), each run.
"""
import argparse
import math
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

PROGRAMS = ["gpu_start.frag", "gpu_tiles.frag", "gpu_text.frag", "gpu_road.frag", "gpu_sprite.frag",
            "gpu_view.frag", "gpu_rgb.frag"]
# gpu.hpp's Texture: id -> (format, width, height); formats: 0 R8, 1 R32F, 2 ARGB
TEXTURES = [(0, 2048, 1024), (1, 512, 1024), (0, 1024, 512), (0, 512, 1024), (0, 32, 32), (0, 256, 256),
            (0, 64, 64), (1, 32, 512), (2, 128, 128)] + [(2, 1024, 512)] * 5


def compile_all(xsdk, shaders):
    sys.path.insert(0, str(xsdk / "xenos-toolchain"))
    import xsc.native as native
    from xasm.program import XSDK_REGISTERS
    out = []
    with tempfile.TemporaryDirectory() as d:
        for name in PROGRAMS:
            spv = Path(d) / "s.spv"
            subprocess.run(["glslangValidator", "-V", str(shaders / name), "-o", str(spv)], check=True,
                           capture_output=True)
            container, manifest, resources = native.compile_spirv(spv.read_bytes(), XSDK_REGISTERS.pixel,
                                                                  XSDK_REGISTERS.vertex, optimize=True)
            constants = {}
            for need in manifest:
                if len(need) == 2:
                    constants[need[0]] = list(need[1])
            uniform = next(r for k, s, b, r, n in resources if k == "uniform")
            samplers = {b: r for k, s, b, r, n in resources if k == "sampler"}
            out.append((container, constants, uniform, samplers))
    return out


def texel_reader(kind, data, fmt, w, h):
    """The texture's texels as a fetch returns them: (h, w, 4) floats."""
    if kind == 1:  # a picture read back: R, G, B, A bytes
        return np.frombuffer(data, np.uint8).reshape(h, w, 4).astype(np.float32) / 255.0
    if fmt == 0:
        a = np.frombuffer(data, np.uint8).reshape(h, w).astype(np.float32) / 255.0
        return np.stack([a, np.zeros_like(a), np.zeros_like(a), np.ones_like(a)], -1)
    if fmt == 1:
        a = np.frombuffer(data, np.float32).reshape(h, w)
        return np.stack([a, np.zeros_like(a), np.zeros_like(a), np.ones_like(a)], -1)
    words = np.frombuffer(data, np.uint32).reshape(h, w)  # 0x00RRGGBB
    return np.stack([(words >> 16) & 255, (words >> 8) & 255, words & 255, (words >> 24) & 255], -1).astype(
        np.float32) / 255.0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("probe", type=Path)
    parser.add_argument("--xsdk", type=Path, required=True)
    parser.add_argument("--shaders", type=Path, default=Path(__file__).resolve().parent.parent / "platform" /
                        "xbox360" / "shaders")
    parser.add_argument("--limit", type=int, default=0, help="stop after this many draws")
    args = parser.parse_args()

    programs = compile_all(args.xsdk, args.shaders)
    sys.path.insert(0, str(args.xsdk / "xenos-toolchain"))
    import xdis.simulate as simulate

    textures = {}
    stats = {name: [0, 0] for name in PROGRAMS}  # pixels checked, pixels killed
    failures = 0
    draws = 0
    data = args.probe.read_bytes()
    pos = 0
    while pos < len(data):
        tag = struct.unpack_from("<I", data, pos)[0]
        if tag == ord("T"):
            _, t, kind, n = struct.unpack_from("<4I", data, pos)
            pos += 16
            fmt, w, h = TEXTURES[t]
            textures[t] = texel_reader(kind, data[pos:pos + n], fmt, w, h)
            pos += n
            continue
        if tag != ord("D"):
            sys.exit(f"probe stream: unknown record at {pos}")
        _, program, count = struct.unpack_from("<3I", data, pos)
        pos += 12
        rect = struct.unpack_from("<4f", data, pos)
        pos += 16
        u = struct.unpack_from("<24f", data, pos)
        pos += 96
        bound = struct.unpack_from("<4I", data, pos)
        pos += 16
        n = struct.unpack_from("<I", data, pos)[0]
        pos += 4
        samples = struct.unpack_from(f"<{3 * n}I", data, pos)
        pos += 12 * n

        container, literals, uniform, samplers = programs[program]
        constants = dict(literals)
        for i in range(6):
            constants[uniform + i] = list(u[i * 4:i * 4 + 4])
        slot_texture = {samplers[b]: textures[bound[b]] for b in range(count)}

        def fetch(slot, uv):
            tex = slot_texture[slot]
            h, w = tex.shape[:2]
            x = min(max(int(math.floor(uv[0] * w)), 0), w - 1)
            y = min(max(int(math.floor(uv[1] * h)), 0), h - 1)
            return [float(v) for v in tex[y, x]]

        for s in range(n):
            x, y, want = samples[3 * s], samples[3 * s + 1], samples[3 * s + 2]
            want_killed = (want >> 24) == 0x5A
            want_bytes = [(want >> (8 * c)) & 255 for c in range(4)]
            for centre in (0.5, 0.0):
                r = simulate.run(container, registers={0: [x + centre, y + centre, 0.0, 0.0]},
                                 constants=constants, texture_fetch=fetch)
                stats[PROGRAMS[program]][0] += 1
                if r.killed:
                    stats[PROGRAMS[program]][1] += 1
                problem = None
                if r.killed != want_killed:
                    problem = f"killed {r.killed}, OpenGL {want_killed}"
                elif not r.killed:
                    out = r.exports.get(0)
                    rounded = [min(255, max(0, int(math.floor(v * 255.0 + 0.5)))) for v in out]
                    truncated = [min(255, max(0, int(math.floor(v * 255.0)))) for v in out]
                    if rounded != want_bytes or truncated != want_bytes:
                        problem = f"out {out} -> {rounded} / {truncated}, OpenGL {want_bytes}"
                if problem:
                    failures += 1
                    if failures <= 20:
                        print(f"{PROGRAMS[program]} draw {draws} pixel {x},{y} centre +{centre}: {problem}")
        draws += 1
        if args.limit and draws >= args.limit:
            break

    for name, (checked, killed) in stats.items():
        print(f"{name:16} {checked:6} pixels run, {killed:6} killed")
    print(f"{draws} draws, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
