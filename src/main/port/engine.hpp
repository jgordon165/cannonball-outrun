/***************************************************************************
    The engine's frame loop without SDL (CANNONBALL_PORT builds).

    main.cpp's start-up and tick(), for a frontend that owns its own loop and
    timing (the Xbox 360's waits on the display's vblank):

      port::boot()      config.xml, the ROMs, video, audio, controls, menu
      port::frame()     one engine frame: game or menu logic, the screen
                        (Render calls port_present), one frame of sound
      port::shutdown()

    The frontend feeds `input` (port/input.hpp) before each frame.

    See license.txt for more details.
***************************************************************************/

#pragma once

#include <string>

namespace port
{
    // cfg_file: config.xml's path. Returns false (with the reason on stdout) if the ROMs or video failed.
    bool boot(const std::string& cfg_file);
    // One engine frame. Returns false once the engine asked to quit (the menu's QUIT).
    bool frame();
    void shutdown();
    // config.fps: the frames per second frame() expects to be called at (30 or 60)
    int frames_per_second();
}
