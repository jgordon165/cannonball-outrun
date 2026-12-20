/***************************************************************************
    Rendering without SDL (CANNONBALL_PORT builds).

    The Render class video.cpp drives (sdl2/renderbase.hpp's interface): the
    engine's 16-bit palette-indexed screen turned into 0x00RRGGBB words,
    which the frontend shows:

      void port_present(const uint32_t* pixels, int width, int height);

    called from finalize_frame. The headless tests link one that hashes the
    frame (tests/).

    See license.txt for more details.
***************************************************************************/

#pragma once

#include "../stdint.hpp"
#include "../globals.hpp"

void port_present(const uint32_t* pixels, int width, int height);

class Render
{
public:
    Render();
    ~Render();

    bool init(int src_width, int src_height, int scale, int video_mode, int scanlines);
    void disable();
    bool start_frame();
    bool finalize_frame();
    void draw_frame(uint16_t* pixels);
    void convert_palette(uint32_t adr, uint32_t r1, uint32_t g1, uint32_t b1);
    void set_shadow_intensity(float f);
    bool supports_window() { return false; }
    bool supports_vsync()  { return true; }

    const uint32_t* frame() const { return screen_pixels; }
    // The palette (with the shadow colours and the 2 player mode's second bank), for the GPU renderer
    const uint32_t* palette() const { return rgb; }
    int width() const  { return src_width; }
    int height() const { return src_height; }

private:
    // Palette Lookup, extended to hold shadow colours, then a second bank (shadows too) for the 2 player mode's
    // second screen
    uint32_t rgb[S16_PALETTE_ENTRIES * 4];
    uint32_t* screen_pixels;
    int src_width, src_height;
    int shadow_multi;
};
