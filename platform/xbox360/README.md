# Xbox 360

A `.xex` for a homebrew-enabled Xbox 360 (RGH/JTAG, or a softmod such as BadUpdate with its unsigned-code
patches), built with [xsdk](https://github.com/xenosworks/xsdk), an open homebrew SDK for the retail kernel. It is
Cannonball's engine without SDL (`src/main/port/`) and a small frontend here. The build pipeline is the one in
[jgordon165/daytona-arcade-recomp](https://github.com/jgordon165/daytona-arcade-recomp)'s Xbox 360 port: the same
xsdk pin and toolchain, the same script names.

This is also the dry run for a later Sega Saturn port: the same SDL-free engine, on another big-endian CPU.

| Piece | File | What it does |
| --- | --- | --- |
| Main loop | `main.cpp` | one engine frame per vblank, the Guide, the error screen, QUIT to `dashboard.txt` |
| Display | `video_xenos.c`, `shaders/blit.*` | the engine's screen as one textured quad at the arcade monitor's shape, centred on 720p |
| GPU renderer | `gpu_xenos.cpp`, `shaders/gpu_*` | with Enhancements > GPU RENDERER on, the arcade screen drawn by the GPU (`src/main/gpu/`) |
| Controls | `pad_map.h` | controllers 1 and 2 (`XamInputGetState`) to the engine's `input` and `input2`, in SDL GameController numbering |
| Sound | `audio_queue.h` | the engine's 48 kHz stereo to xsdk's audio driver, paced against the display's clock |
| Settings | `config.xml` | `res/config.xml` with the console's defaults (full screen) |
| Build | `CMakeLists.txt`, `../../scripts/setup_xsdk.py`, `../../scripts/build_xbox360.py` | |

The `.xex` contains no ROM data: like the desktop build, it reads the player's own OutRun Rev. B ROM files at run
time. So the build and its releases need no ROM set, and CI uploads the package.

## The engine without SDL

`src/main/port/` is the platform layer a non-SDL frontend implements, chosen by `CANNONBALL_PORT`:

* `port/input.*`: the same `Input` class as `sdl2/input.*`, fed by `Input::set_pad` (a controller's buttons and
  axes in SDL GameController numbering), so `config.xml`'s `padconfig`/`axis` entries, the defaults and the
  menu's REDEFINE GAMEPAD work unchanged. `CANNONBALL_NO_KEYBOARD` hides REDEFINE KEYS.
* `port/render.*`: `sdl2/renderbase.cpp`'s palette conversion; the frame goes to `port_present`.
* `port/audio.*`: `sdl2/audio.cpp`'s mix of the YM2151 and SegaPCM into one frame of stereo per tick, to
  `port_audio_push`; custom `.wav` tracks read without SDL.
* `port/engine.*`: `main.cpp`'s start-up and `tick()`, for a frontend that owns its loop.

Two changes reach every build: Boost is gone (`frontend/ptree.hpp` reads and writes the same `config.xml` and
hiscore files; `Utils::crc32`, `starts_with`, `ends_with`; `static_assert`), and SegaPCM's per-channel fraction
array is zeroed at start (it was read uninitialised, so the first samples of a sound differed run to run).

## Byte order

The Xbox 360's PowerPC is big-endian; the PC is little-endian. Cannonball reads ROMs and writes its video RAM a
byte at a time with explicit shifts, so the engine needed no byte-order changes, and the tests show it:

`tests/test_endian_parity.cpp` drives the engine without a ROM set from a fixed pseudo-random sequence (random
tile, sprite and road ROMs through the layers' converters; random palette, tile, text, sprite and road RAM; frames
in all four resolution modes; random YM2151 register writes; SegaPCM over a random sample ROM; the sound driver on
random commands; `RomLoader`'s reads) and prints a hash per part. CI builds it for the PC and as 32-bit big-endian
PowerPC (`tests/cmake/ppc-linux-qemu.cmake`), runs the latter under qemu, and requires the same lines:

```
roms fc65756c6841d8b7
video wide=0 hires=0 320x224 aeb7385d58e2b1e6
video wide=1 hires=0 398x224 7721e66fa6d54309
video wide=0 hires=1 640x448 868f619dd7d1b76e
video wide=1 hires=1 796x448 aa3bf682a5ac55e5
chips ym 154bee96772d8e2b pcm 432563788286a377
driver 5fa1d8354110f14a (384000 samples)
parity 85e0d650003e16e7
```

`tests/test_gpu_parity.cpp` checks the GPU renderer against the software renderer: random ROMs and random layer
state, every screen mode and both split layouts, several frames running, drawn both ways and compared pixel for
pixel (palette indices and colours), the GPU being OpenGL (Mesa's llvmpipe will do) running `shaders/gpu_*` as
written. `tests/xenos_sim_check.py` then runs the same shaders as xost compiles them for the console, on its Xenos
simulator, against OpenGL's output for each draw (with `GPU_PROBE=file test_gpu_parity 6` writing what it reads).

The same tests run under AddressSanitizer and UBSan on the PC. With a ROM set, `tests/cbrun.cpp` runs the whole
game headless (coin, start, a race, 3,600 frames) and hashes every 100th frame and all the sound; CI's
`rom-parity` job runs it on both byte orders when a private ROM repository is configured (below).

## You need

- Linux (Debian, Ubuntu, or WSL) for the toolchain: `build-essential ninja-build cmake python3 curl xz-utils bzip2
  texinfo bison flex libgmp-dev libmpfr-dev libmpc-dev glslang-tools`.
- For the big-endian tests: `g++-powerpc-linux-gnu qemu-user-static`.

## Build

```sh
python3 scripts/setup_xsdk.py                 # once: xsdk (pinned) and its GCC 15 toolchain into ~/xsdk-gcc (~1 hour)
python3 scripts/build_xbox360.py --package
```

`build/xbox360/default.xex`, and with `--package` the folder to copy, `build/xbox360/package/Cannonball/`, zipped
beside it. If you already built the toolchain for the Daytona port, `~/xsdk-gcc` is the same one.

Tests:

```sh
cmake -S tests -B build/le -G Ninja && cmake --build build/le && ctest --test-dir build/le
cmake -S tests -B build/be -G Ninja -DCMAKE_TOOLCHAIN_FILE="$PWD/tests/cmake/ppc-linux-qemu.cmake" && cmake --build build/be
ctest --test-dir build/be
```

## On the console

1. Copy `Cannonball/` to a USB drive or the hard disk.
2. Put your OutRun Revision B ROM files (MAME's `outrun` set, unzipped) in `Cannonball/roms/`. They're found by
   CRC, so their names don't matter.
3. Start `default.xex` from Aurora or any dashboard.

| Controller | Game |
| --- | --- |
| left stick (or D-pad) | steer |
| right / left trigger | accelerate / brake (analog) |
| RB / LB | accelerate / brake (digital) |
| A (B with separate gears) | gear |
| Start | start |
| Y | coin |
| X | change view |
| Back | Cannonball's menu: settings, time trial, continuous mode, QUIT |

**2 Player Mode** (Settings > Engine > Enhancements > 2 PLAYER MODE): the second controller is player 2's, with
the same layout (its Back doesn't open the menu). On the attract screens, left/right picks 1 PLAYER or 2 PLAYERS and
Start begins; player 2's Start picks 2 players. The two races share the screen, side by side or one above the other
(2 PLAYER SCREENS), each at the arcade's resolution (hi-res is halved for it). The second controller is only read
with the mode on, and while it's unplugged only once a second.

**GPU Renderer** (Settings > Engine > Enhancements > GPU RENDERER, or `<gpu>1</gpu>` under `<video>`): the GPU
draws the arcade screen in place of the software renderer, the same picture pixel for pixel, leaving the CPU the
game, the sound and the 2 player mode's second game. The engine records each frame's layers (sprites as the sprite
hardware decodes them, tile and text RAM, the road line by line, the palette) and `gpu_xenos.cpp` replays them on
the GPU: the road's background, the two tile layers, the road, each sprite with its shadows, the text, into a
picture of palette indices kept from frame to frame as the software renderer's pixels are, then through the
palette. Every screen mode and the split screen. Off by default until it has run on a console.

Settings live in `config.xml` beside the `.xex`; the menu saves there, and high scores go beside it. A
`dashboard.txt` beside `default.xex` holding a `.xex` path (for example `usb:\Aurora\Aurora.xex`) makes QUIT start
it; otherwise QUIT returns to the default dashboard. If Aurora won't start from homebrew because it's unsigned, set
DashLaunch's default to Aurora and leave `dashboard.txt` out.

With the menu's FPS counter on (or `<fps_counter>1</fps_counter>`), the bottom of the screen and the log
(xsdk's `<title>.log` beside the `.xex`) show frames per second, the audio queue's depth and any sound gaps.

**Status.** Engine and frontend compile against xsdk's headers; the engine is checked big-endian. Not yet run on
a console.

## CI

`.github/workflows/xbox360.yml`, on every push touching the engine or this port:

- `big-endian`: the tests above, PC and qemu-ppc, and under sanitizers;
- `xex`: xsdk and its toolchain (cached by the pin in `scripts/setup_xsdk.py`), then the packaged folder,
  uploaded as the `cannonball-xbox360` artifact; then the GPU renderer's shaders as xost compiles them for the
  console, run on its Xenos simulator against OpenGL's pixels (`tests/xenos_sim_check.py`);
- `rom-parity`: only with the variable `OUTRUN_ROMS_REPO` (a **private** repository holding your ROM files or
  `outrun.zip`) and the secret `OUTRUN_ROMS_TOKEN` (Contents read on it): `cbrun` on both byte orders.

## Releases

`.github/workflows/xbox360-release.yml`: push a tag `xbox360-v1.2.3` (or run it by hand). It runs the checks
above, then publishes `cannonball-xbox360.zip` as a release of this repository. To publish to another repository
of yours instead, set the variable `CANNONBALL_RELEASE_REPO` and the secret `CANNONBALL_RELEASE_TOKEN` (Contents read
and write on it).
