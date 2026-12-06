# Xbox 360 target dependency record

Cannonball's own licence (`docs/license.txt`) covers the engine and this port. What else the Xbox 360 build uses:

## xsdk

Upstream: https://github.com/xenosworks/xsdk, commit `9e6de98f6b5d737bce0fecd2864edae94bdd2637` (MIT, copyright
2026 Mena). Fetched by `scripts/setup_xsdk.py` into git-ignored `extern/xsdk` and built there unmodified:
`libxsdk.a` is linked into `default.xex`; its CMake toolchain file, `xsdk_add_shaders` and `xsdk_add_xex` build
it. A few of xsdk's files carry BSD-3-Clause code from libxenon and Xenia; its `THIRD_PARTY_NOTICES.md` has their
notices and what a game built with it ships, and both that file and xsdk's `LICENSE` go into each package's
`licenses/`.

The toolchain (GCC 15.3.0, binutils 2.47, newlib 4.6.0.20260123 for `powerpc-xsdk-elf`) is built by xsdk's own
`tools/toolchain/build.sh` from GNU's release archives, which that script checks by SHA-256, with xsdk's patches,
which are under the licences of GCC, binutils and newlib; GCC's runtime libraries linked into the game are under the
GCC Runtime Library Exception (xsdk's notices, "The toolchain").

## daytona-arcade-recomp

`video_xenos.c` and `video_xenos.h` are adapted from jgordon165/daytona-arcade-recomp's
`platform/xbox360/video_xenos.*`:

> BSD 3-Clause License
>
> Copyright (c) 2026, Ben Templeman and contributors
>
> Redistribution and use in source and binary forms, with or without modification, are permitted provided that
> the following conditions are met:
>
> 1. Redistributions of source code must retain the above copyright notice, this list of conditions and the
>    following disclaimer.
> 2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
>    following disclaimer in the documentation and/or other materials provided with the distribution.
> 3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote
>    products derived from this software without specific prior written permission.
>
> THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
> WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
> PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
> INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
> SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
> THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
> IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## Test-only

Ubuntu's `g++-powerpc-linux-gnu` cross compiler and `qemu-user-static` build and run the big-endian tests in CI.
Neither is part of the game.

## Not included

No OutRun ROM data is in this repository, its builds or its releases. Players supply their own ROM files.
