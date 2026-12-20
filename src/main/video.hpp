/***************************************************************************
    Video Rendering. 
    
    - Renders the System 16 Video Layers
    - Handles Reads and Writes to these layers from the main game code
    - Interfaces with platform specific rendering code

    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#pragma once

#include "stdint.hpp"
#include "globals.hpp"
#include "roms.hpp"
#include "hwvideo/hwtiles.hpp"
#include "hwvideo/hwsprites.hpp"
#include "hwvideo/hwroad.hpp"

namespace shadow
{
    const static float ORIGINAL = 0.63f; // Hardware Intensity (63%)
    const static float MAME = 0.78f;     // Mame Intensity (78%)
};

class hwsprites;
#ifdef CANNONBALL_PORT
class Render;
typedef Render RenderBase;
#else
class RenderBase;
#endif
struct video_settings_t;

class Video
{
public:
	hwsprites* sprite_layer;
    hwtiles* tile_layer;
	uint16_t *pixels;

    bool enabled;

	Video();
    ~Video();
    
	int init(Roms* roms, video_settings_t* settings);
    void disable();
    int set_video_mode(video_settings_t* settings);
    void set_shadow_intensity(float);
    void prepare_frame();
    void render_frame();
    bool supports_window();
    bool supports_vsync();

    void clear_text_ram();
    void write_text8(uint32_t, const uint8_t);
	void write_text16(uint32_t*, const uint16_t);
	void write_text16(uint32_t, const uint16_t);
    void write_text32(uint32_t*, const uint32_t);
    void write_text32(uint32_t, const uint32_t);
    uint8_t read_text8(uint32_t);
    uint16_t read_text16(uint32_t);

    void clear_tile_ram();    
    void write_tile8(uint32_t, const uint8_t);
	void write_tile16(uint32_t*, const uint16_t);
	void write_tile16(uint32_t, const uint16_t);
    void write_tile32(uint32_t*, const uint32_t);
    void write_tile32(uint32_t, const uint32_t);
    uint8_t read_tile8(uint32_t);

	void write_sprite16(uint32_t*, const uint16_t);

	void write_pal8(uint32_t*, const uint8_t);
	void write_pal16(uint32_t*, const uint16_t);
	void write_pal32(uint32_t*, const uint32_t);
	void write_pal32(uint32_t, const uint32_t);
	uint8_t read_pal8(uint32_t);
	uint16_t read_pal16(uint32_t*);
	uint16_t read_pal16(uint32_t);
    uint32_t read_pal32(uint32_t*);

    // --------------------------------------------------------------------------------------------
    // 2 player mode (engine/otwoplayer.hpp)
    // --------------------------------------------------------------------------------------------

    // Which colours palette writes set: bank 0 for player 1's game, bank 1 for player 2's. Pixels drawn from a
    // bank 1 game are shown through bank 1 (their index + PALETTE_BANK_STEP).
    static const uint16_t PALETTE_BANK_STEP = S16_PALETTE_ENTRIES * 2;
    int palette_bank;
    // Every colour of the current bank again, from palette RAM (after a game's palette RAM is put back)
    void refresh_all_palette();

    // The video state of a game in progress: palette RAM, tile, text, sprite and road RAM and registers
    struct State
    {
        bool enabled;
        uint8_t palette[S16_PALETTE_ENTRIES * 2];
        hwtiles::State tiles;
        hwsprites::State sprites;
        HWRoad::State road;
    };
    void save(State& s) const;
    void load(const State& s);

    // Split screen: two games' views in one picture, side by side (layout 0) or one above the other (1), each
    // at the original resolution (hi-res views are halved). The renderer is set up for the whole picture.
    enum { SPLIT_SIDE = 0, SPLIT_STACKED = 1 };
    void start_split(int layout);
    void end_split();
    bool is_split() const { return split; }
    // Draw the current game's screen as view 0 or 1 of the split picture (before render_frame)
    void draw_view(int view);
    // The split picture: indexed pixels, view 1's through palette bank 1
    const uint16_t* split_pixels() const { return composite; }
    int split_width() const  { return comp_w; }
    int split_height() const { return comp_h; }

    // The renderer's palette (0x4000 colours: the shadows, the second bank), for the GPU renderer (gpu/gpu.hpp);
    // NULL where the renderer keeps none (SDL)
    const uint32_t* palette_rgb() const;

private:
    // SDL Renderer
    RenderBase* renderer;
    
	uint8_t palette[S16_PALETTE_ENTRIES * 2]; // 2 Bytes Per Palette Entry
    void refresh_palette(uint32_t);

    bool split;
    int split_layout;
    uint16_t* composite;
    int comp_w, comp_h;
    void draw_layers();
    void renderer_size(int width, int height);
};

extern Video video;