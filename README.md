Cannonball - OutRun Engine
==========================

CannonBall is an souped up game engine for the OutRun arcade game. The original 68000 and Z80 assembler code has been rewritten in C++. This makes it possible to make improvements suitable for modern platforms, including a higher frame-rate and widescreen support. It requires the original ROMs, as these contain elements including the graphics and audio data. 

* For an overview of CannonBall and its features, please read the [manual](https://github.com/djyt/cannonball/wiki).
* [Reassembler Blog](http://reassembler.blogspot.co.uk/)
* [Twitter](https://twitter.com/djyt)

Please note that I  maintain the Windows build of CannonBall. Whilst I strive to ensure this is a fully cross-platform project that compiles across Linux, Wii, Mac, Pi4 etc. I do not maintain those ports. Port specific issues should be raised with the respective person. 

Thank you! 
Chris White (Project Creator). 


Getting Started
---------------

CannonBall is coded in C++ and makes use of the SDL 2 library. (This fork no longer needs Boost: `src/main/frontend/ptree.hpp` reads and writes the same config.xml.)

**Car Select:** an enhancement (Settings > Engine > Enhancements > CAR SELECT, or `<car_select>1</car_select>` in config.xml). After music selection, the start line waits while you choose what to drive: the Ferrari or any traffic vehicle, in any of the colours traffic uses. Steer (or left/right) for the car, gear (or up/down) for the colour, Start to race; it goes by itself after 30 seconds. The vehicles and colours come from the ROM's traffic tables; the Ferrari's handling is unchanged.

**Vehicle Speeds:** an enhancement for Car Select (Settings > Engine > Enhancements > VEHICLE SPEEDS, or `<car_performance>1</car_performance>`). The chosen vehicle gets its own top speed and acceleration against the Ferrari's: the semi truck 30% less top speed and 50% less acceleration, the pickup truck 20% and 30% less, the Beetle 50% and 50% less; the BMW 1% more top speed and 1% less acceleration; the Corvette 1% more top speed, 2% more acceleration and 3% less steering; the Porsche 1% less top speed with 3% more steering. The Car Select screen shows each vehicle's top speed, acceleration and steering as percentages of the Ferrari's under the colour.

**GPU Renderer:** an enhancement on the Xbox 360 (Settings > Engine > Enhancements > GPU RENDERER, or `<gpu>1</gpu>` under `<video>`): the GPU draws the arcade screen instead of the CPU, the same picture pixel for pixel, so the CPU has more time for the game (and the 2 player mode's second game). See [platform/xbox360/README.md](platform/xbox360/README.md).

**2 Player Mode:** an enhancement (Settings > Engine > Enhancements > 2 PLAYER MODE, or `<two_player>1</two_player>` in config.xml), for the Arcade mode. The attract screens offer 1 PLAYER or 2 PLAYERS: left/right to choose, Start to begin (player 2's Start picks 2 players; a credit each, or free play). Player 1 chooses the music, then the screen splits (side by side, or one above the other with 2 PLAYER SCREENS) and each player races their own OutRun on their own controller, player 1 starting in the middle of the left-hand road and player 2 of the right-hand road, held there until the lights go green (the start line's traffic waiting further down the road, and the START banner stretched into one banner over both screens side by side, or edge to edge on each screen one above the other), with the same traffic to begin with. Split, both games run at the arcade's 30 ticks a second, on alternate frames, each half drawn after its own game's tick: whoever gets furthest before their time runs out wins. When both are on the same stage and route (from the start line on, apart from the forks themselves), each sees the other's car on the road as traffic, ahead or alongside, in its own car and colour, and runs into it as into traffic: both cars feel the bump. With Car Select on, both players pick a car and colour and the lights wait for both; otherwise player 2's Ferrari is blue. A player whose time is up waits at GAME OVER for the other. Then the course map shows both cars driving their routes, in their own cars and colours, and who won; then the Best OutRunners screen takes each player's initials in turn, player 1 then player 2 (on player 2's controller). Player 2's game has its own engine, traffic and effect sounds, mixed in (the music and voices are player 1's). On the desktop player 2 uses the second controller (`<pad_id2>`), no keyboard.

**Xbox 360:** this fork adds an Xbox 360 port, built with xsdk, plus big-endian tests run under qemu. See [platform/xbox360/README.md](platform/xbox360/README.md).

CannonBall has been successfully built for Windows, Mac OS X, Linux, Open Pandora and the Raspberry Pi.

CannonBall can use OpenGL, OpenGLES (mobile platforms) or plain SDL2 for rendering. 

I have recently deprecated support for SDL 1, to focus on SDL 2. But feel free to grab an older version from github if you need it. 

* Install your favourite C++11 environment (e.g. GCC, Visual Studio, Xcode, MingGW etc.)
* Install [CMake](http://www.cmake.org/). This generates your platform and compiler build files. 
* (No longer needed in this fork: Boost.)
* Extract the [SDL Development Library](https://www.libsdl.org/download-2.0.php) somewhere, for example: c:\coding\lib\SDL2-2.0.12
* Read the SDL documentation & build the SDL Library for your system.
* Windows only: I needed to copy cannonball/cmake/windows_copy_to_sdl2_lib_directory/sdl2-config.cmake to c:\coding\lib\SDL2-2.0.12
* Windows only: download and install the [Direct 8.1 SDK](https://archive.org/details/dx81sdk_full). This is used for force-feedback and a legacy from when I was using SDL 1. I should update it sometime to use SDL 2 instead. 
* Extract the Cannonball code somewhere, for example: c:\coding\cannonball
* You may need to create a .cmake file for your system to configure specific options. See the cmake subdirectory for more details.

Build
-----

* Run CMake to generate the relevant build files for your compiler. You can optionally pass -DTARGET=filename to pass a custom .cmake file
* Compile using your chosen compiler. Further details below.

### Visual Studio 2019 Community Edition

* Create to the sub-directory you want to create your build files in (e.g. or vs_build)

    cmake -G "Visual Studio 16 2019" ../cmake

* Open the created CannonBall solution in VS 2019. 
* Right click and choose 'Set as StartUp project'. 
* Set working directory to something sensible. Right click -> Configuration properties -> Debugging
* Ensure config.xml is in the working directory. _You can specify an alternate location on the command line_
* Edit config.xml to reflect the paths of your roms and res directories. By default, they should be in the working directory.
* Copy the OutRun revision B romset to the roms subdirectory. 
* You can then compile, debug and run from Visual Studio as expected.
