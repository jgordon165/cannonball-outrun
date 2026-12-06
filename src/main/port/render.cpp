/***************************************************************************
    Rendering without SDL (port/render.hpp).

    sdl2/renderbase.cpp's palette conversion and rendersurface.cpp's frame
    copy, into a buffer of 0x00RRGGBB words the frontend shows.

    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#include <cmath>
#include <cstring>

#include "port/render.hpp"

Render::Render()
{
    screen_pixels = nullptr;
    src_width = src_height = 0;
    shadow_multi = 0;
    std::memset(rgb, 0, sizeof(rgb));
}

Render::~Render()
{
    delete[] screen_pixels;
}

bool Render::init(int src_width, int src_height, int /*scale*/, int /*video_mode*/, int /*scanlines*/)
{
    if (!screen_pixels || src_width != this->src_width || src_height != this->src_height)
    {
        delete[] screen_pixels;
        screen_pixels = new uint32_t[src_width * src_height];
        std::memset(screen_pixels, 0, sizeof(uint32_t) * src_width * src_height);
    }
    this->src_width  = src_width;
    this->src_height = src_height;
    return true;
}

void Render::disable()
{
}

bool Render::start_frame()
{
    return true;
}

bool Render::finalize_frame()
{
    port_present(screen_pixels, src_width, src_height);
    return true;
}

void Render::draw_frame(uint16_t* pixels)
{
    uint32_t* spix = screen_pixels;
    // Lookup real RGB value from rgb array for backbuffer
    for (int i = 0; i < (src_width * src_height); i++)
        *(spix++) = rgb[*(pixels++)];
}

void Render::convert_palette(uint32_t adr, uint32_t r1, uint32_t g1, uint32_t b1)
{
    adr >>= 1;

    uint32_t r = r1 * 8;
    uint32_t g = g1 * 8;
    uint32_t b = b1 * 8;
    rgb[adr] = (r << 16) | (g << 8) | b;

    // Create shadow colours at end of RGB array
    r = r1 * shadow_multi / 31;
    g = g1 * shadow_multi / 31;
    b = b1 * shadow_multi / 31;
    rgb[adr + S16_PALETTE_ENTRIES] = (r << 16) | (g << 8) | b;
}

void Render::set_shadow_intensity(float f)
{
    shadow_multi = (int) std::round(255.0f * f);
}
