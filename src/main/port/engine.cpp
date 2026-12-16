/***************************************************************************
    The engine's frame loop without SDL (port/engine.hpp).

    main.cpp's globals, start-up and tick(), minus SDL's events, window and
    timer: the frontend calls frame() at config.fps.

    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#include <iostream>

#include "port/engine.hpp"
#include "port/input.hpp"

#include "video.hpp"
#include "romloader.hpp"
#include "trackloader.hpp"
#include "stdint.hpp"
#include "main.hpp"
#include "engine/outrun.hpp"
#include "frontend/config.hpp"
#include "frontend/menu.hpp"

#include "engine/oinputs.hpp"
#include "engine/ooutputs.hpp"
#include "engine/omusic.hpp"
#include "engine/otwoplayer.hpp"
#include "engine/audio/osoundint.hpp"

// ------------------------------------------------------------------------------------------------
// Shared Variables (main.cpp's)
// ------------------------------------------------------------------------------------------------
using namespace cannonball;

int    cannonball::state       = STATE_BOOT;
double cannonball::frame_ms    = 0;
int    cannonball::frame       = 0;
bool   cannonball::tick_frame  = true;
int    cannonball::fps_counter = 0;

Audio cannonball::audio;

static Menu* menu;
static bool pause_engine;

static void tick()
{
    frame++;

    // Non standard FPS: Determine whether to tick certain logic for the current frame.
    if (config.fps == 60)
        tick_frame = frame & 1;
    else if (config.fps == 120)
        tick_frame = (frame & 3) == 1;

    if (tick_frame)
    {
        oinputs.tick();           // Do Controls
        oinputs.do_gear();        // Digital Gear
    }

    switch (state)
    {
        case STATE_GAME:
        {
            if (tick_frame)
            {
                if (input.has_pressed(Input::TIMER)) outrun.freeze_timer = !outrun.freeze_timer;
                if (input.has_pressed(Input::PAUSE)) pause_engine = !pause_engine;
                if (input.has_pressed(Input::MENU))  state = STATE_INIT_MENU;
            }

            if (!pause_engine || input.has_pressed(Input::STEP))
            {
                // The game: outrun.tick(), the controls' frame done, the sound (2 player mode: both games)
                otwoplayer.frame(tick_frame);
            }
            else
            {
                if (tick_frame) input.frame_done();
            }
        }
        break;

        case STATE_INIT_GAME:
            if (config.engine.jap && !roms.load_japanese_roms())
            {
                state = STATE_QUIT;
            }
            else
            {
                tick_frame = true;
                pause_engine = false;
                outrun.init();
                state = STATE_GAME;
            }
            break;

        case STATE_MENU:
            menu->tick();
            input.frame_done();
            osoundint.tick();
            break;

        case STATE_INIT_MENU:
            otwoplayer.stop(); // one game again
            oinputs.init();
            outrun.outputs->init();
            menu->init();
            state = STATE_MENU;
            break;
    }

    // Map OutRun outputs to CannonBall devices (Controller Rumble)
    outrun.outputs->writeDigitalToConsole();
    if (tick_frame)
        input.set_rumble(outrun.outputs->is_set(OOutputs::D_MOTOR), config.controls.rumble);
}

bool port::boot(const std::string& cfg_file)
{
    config.set_config_file(cfg_file);
    config.load(); // Load config.XML file
    if (!roms.load_revb_roms(config.sound.fix_samples))
    {
        std::cout << "The OutRun Rev. B ROMs are missing or wrong: see " << config.data.rom_path << std::endl;
        return false;
    }

    // Load patched widescreen tilemaps
    if (!omusic.load_widescreen_map(config.data.res_path))
        std::cout << "Unable to load widescreen tilemaps" << std::endl;

    config.set_fps(config.video.fps);
    if (!video.init(&roms, &config.video))
        return false;

    audio.init();

    state = config.menu.enabled ? STATE_INIT_MENU : STATE_INIT_GAME;

    input.init(config.controls.pad_id,
               config.controls.keyconfig, config.controls.padconfig,
               config.controls.analog,    config.controls.axis, config.controls.invert, config.controls.asettings);
    // Player 2 (2 player mode): the next controller, the same layout
    input2.init(config.controls.pad_id2 >= 0 ? config.controls.pad_id2 : config.controls.pad_id + 1,
                config.controls.keyconfig, config.controls.padconfig,
                config.controls.analog,    config.controls.axis, config.controls.invert, config.controls.asettings);

    menu = new Menu();
    menu->populate();
    return true;
}

bool port::frame()
{
    if (state == STATE_QUIT) return false;
    tick();
    video.prepare_frame();
    video.render_frame();
    audio.tick();
    return state != STATE_QUIT;
}

void port::shutdown()
{
    audio.stop_audio();
    input.close_joy();
    delete menu;
    menu = nullptr;
}

int port::frames_per_second()
{
    return config.fps;
}
