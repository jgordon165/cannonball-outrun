/***************************************************************************
    GPU renderer: recording the layers, and the passes that draw them
    (gpu.hpp).

    What's recorded follows hwvideo/ line for line: Recorder::sprites is
    hwsprites::render(8)'s decoding, Recorder::road_lines hwroad's
    render_background and render_foreground (lo-res and hi-res) without
    their pixel loops, the tile parameters hwtiles::render_tile_layer's.
    The shaders do the pixel loops.

    See license.txt for more details.
***************************************************************************/

#include <cstring>
#include <vector>

#include "gpu/gpu.hpp"
#include "globals.hpp"
#include "video.hpp"
#include "frontend/config.hpp"
#include "engine/oroad.hpp"
#include "hwvideo/hwroad.hpp"
#include "hwvideo/hwsprites.hpp"
#include "hwvideo/hwtiles.hpp"

// The hardware layers' state, for the recorder (each class names it a friend)
struct GpuAccess
{
    static const uint16_t* sprite_ram()      { return video.sprite_layer->ramBuff; }
    static uint16_t sprite_x1()              { return video.sprite_layer->x1; }
    static uint16_t sprite_x2()              { return video.sprite_layer->x2; }
    static const uint32_t* sprite_rom()      { return video.sprite_layer->sprites; }
    static uint32_t sprite_version()         { return video.sprite_layer->version; }
    static uint32_t sprite_words()           { return hwsprites::SPRITES_LENGTH; }
    static uint16_t sprite_color_base()      { return hwsprites::COLOR_BASE; }

    static const hwtiles* tiles()            { return video.tile_layer; }
    static const uint32_t* tile_rom()        { return video.tile_layer->tiles; }
    static uint32_t tile_version()           { return video.tile_layer->version; }
    static int16_t x_clamp()                 { return video.tile_layer->x_clamp; }
    static uint16_t page(int i)              { return video.tile_layer->page[i]; }
    static uint16_t scroll_x(int i)          { return video.tile_layer->scroll_x[i]; }
    static uint16_t scroll_y(int i)          { return video.tile_layer->scroll_y[i]; }
    static uint8_t tile_bank(int i)          { return video.tile_layer->tile_banks[i]; }

    static const uint16_t* road_ram()        { return hwroad.ramBuff; }
    static uint8_t road_control()            { return hwroad.road_control; }
    static uint16_t color_offset1()          { return hwroad.color_offset1; }
    static uint16_t color_offset2()          { return hwroad.color_offset2; }
    static uint16_t color_offset3()          { return hwroad.color_offset3; }
    static int32_t road_x_offset()           { return hwroad.x_offset; }
    static const uint8_t* road_rom()         { return hwroad.roads; }
};

namespace gpu
{

Recorder recorder;

const TextureInfo& texture_info(Texture t)
{
    static const TextureInfo info[TEXTURES] =
    {
        { FORMAT_R8,   2048, 1024 },   // TEX_SPRITE_PIX
        { FORMAT_R32F, 512,  1024 },   // TEX_SPRITE_END
        { FORMAT_R8,   1024, 512 },    // TEX_TILE_PIX
        { FORMAT_R8,   512,  1024 },   // TEX_ROAD_PIX
        { FORMAT_R8,   32,   32 },     // TEX_PMAP
        { FORMAT_R8,   256,  256 },    // TEX_TILE_RAM
        { FORMAT_R8,   64,   64 },     // TEX_TEXT_RAM
        { FORMAT_R32F, LINE_FLOATS, MAX_LINES }, // TEX_LINES
        { FORMAT_ARGB, 128,  128 },    // TEX_PALETTE
        { FORMAT_ARGB, TARGET_W, TARGET_H },
        { FORMAT_ARGB, TARGET_W, TARGET_H },
        { FORMAT_ARGB, TARGET_W, TARGET_H },
        { FORMAT_ARGB, TARGET_W, TARGET_H },
        { FORMAT_ARGB, TARGET_W, TARGET_H },
    };
    return info[t];
}

// ------------------------------------------------------------------------------------------------
// The sprites' row ends: for each word of the sprite ROM, how many words on its row's last word is (the word
// whose second-to-last pixel is 0xF, going forward; whose second pixel is, going backward), within its bank of
// 0x10000 words, which a row's address wraps around. 0x10000 where no word of the bank ends a row.
// ------------------------------------------------------------------------------------------------
static const uint32_t BANK_WORDS = 0x10000;
static const uint32_t NO_END = 0x10000;

static std::vector<uint32_t>& sprite_end_table()
{
    static std::vector<uint32_t> table;
    static uint32_t version = 0xFFFFFFFF;
    const uint32_t words = GpuAccess::sprite_words();
    if (version == GpuAccess::sprite_version() && table.size() == words * 2)
        return table;
    version = GpuAccess::sprite_version();
    table.assign(words * 2, NO_END);
    const uint32_t* rom = GpuAccess::sprite_rom();
    for (uint32_t bank = 0; bank < words / BANK_WORDS; bank++)
    {
        const uint32_t* w = rom + bank * BANK_WORDS;
        uint32_t* fwd = &table[bank * BANK_WORDS];
        uint32_t* bwd = &table[words + bank * BANK_WORDS];
        // Forward: two passes from the end, so the wrap around is counted
        uint32_t d = NO_END;
        for (int pass = 0; pass < 2; pass++)
            for (int32_t i = BANK_WORDS - 1; i >= 0; i--)
            {
                if ((w[i] & 0x000000F0) == 0x000000F0) d = 0;
                else if (d != NO_END) d++;
                if (d > NO_END) d = NO_END;
                fwd[i] = d;
            }
        d = NO_END;
        for (int pass = 0; pass < 2; pass++)
            for (uint32_t i = 0; i < BANK_WORDS; i++)
            {
                if ((w[i] & 0x0F000000) == 0x0F000000) d = 0;
                else if (d != NO_END) d++;
                if (d > NO_END) d = NO_END;
                bwd[i] = d;
            }
    }
    return table;
}

// ------------------------------------------------------------------------------------------------
// Recorder
// ------------------------------------------------------------------------------------------------

Recorder::Recorder() : ready(false), backend(NULL)
{
    std::memset(&frame, 0, sizeof(frame));
}

bool Recorder::active() const
{
    return backend != NULL && config.video.gpu != 0;
}

void Recorder::record(bool enabled, int view)
{
    if (ready)
    {
        frame.events = 0;
        ready = false;
    }
    // More draws than a frame takes (not seen): the oldest goes
    if (frame.events == MAX_EVENTS)
    {
        for (int i = 1; i < MAX_EVENTS; i++)
            std::memcpy(&frame.event[i - 1], &frame.event[i], sizeof(Event));
        frame.events--;
    }
    Event& e = frame.event[frame.events++];
    e.enabled = enabled;
    e.view = view;
    e.road_foreground = false;
    e.sprites = 0;
    if (!enabled)
        return;

    // draw_layers' first step
    video.tile_layer->update_tile_values();
    const hwtiles* t = GpuAccess::tiles();
    std::memcpy(e.tile_ram, t->tile_ram, sizeof(e.tile_ram));
    std::memcpy(e.text_ram, t->text_ram, sizeof(e.text_ram));

    // The tile layers, as render_tile_layer places them: background (page 1), then foreground (page 0)
    const float scale = config.video.hires ? 0.5f : 1.0f;
    for (int layer = 0; layer < 2; layer++)
    {
        const int pi = layer == 0 ? 1 : 0;
        const uint16_t eff_page = GpuAccess::page(pi);
        uint16_t x_scroll = GpuAccess::scroll_x(pi);
        uint16_t y_scroll = GpuAccess::scroll_y(pi);
        if ((x_scroll & 0x8000) != 0)
            x_scroll = (t->text_ram[0xf80 + (0x40 * pi) + 0] << 8) | t->text_ram[0xf80 + (0x40 * pi) + 1];
        if ((y_scroll & 0x8000) != 0)
            y_scroll = (t->text_ram[0xf16 + (0x40 * pi) + 0] << 8) | t->text_ram[0xf16 + (0x40 * pi) + 1];
        float (*u)[4] = e.tiles[layer];
        u[0][0] = (float) ((GpuAccess::x_clamp() - x_scroll) & 0x3ff);
        u[0][1] = (float) (y_scroll & 0x1ff);
        u[0][2] = scale;
        u[0][3] = 0;
        u[1][0] = (float) ((eff_page >> 0) & 0x0f);
        u[1][1] = (float) ((eff_page >> 4) & 0x0f);
        u[1][2] = (float) ((eff_page >> 8) & 0x0f);
        u[1][3] = (float) ((eff_page >> 12) & 0x0f);
        u[2][0] = (float) GpuAccess::tile_bank(0);
        u[2][1] = (float) GpuAccess::tile_bank(1);
        u[2][2] = 0;
        u[2][3] = 0;
    }
    e.text[0] = (float) config.s16_x_off;
    e.text[1] = (float) GpuAccess::tile_bank(0);
    e.text[2] = scale;
    e.text[3] = 0;

    road_lines(e.lines);
    e.road_foreground = !config.engine.fix_bugs || oroad.horizon_base != ORoad::HORIZON_OFF;
    sprites(e);
}

void Recorder::finish(int width, int height, bool split, bool stacked, int view_w, int view_h)
{
    if (ready)
    {
        frame.events = 0; // a frame with nothing drawn: the picture as it was
    }
    frame.width = width;
    frame.height = height;
    frame.src_width = config.s16_width;
    frame.src_height = config.s16_height;
    frame.hires = config.video.hires != 0;
    frame.split = split;
    frame.stacked = stacked;
    frame.view_w = view_w;
    frame.view_h = view_h;
    frame.palette = video.palette_rgb();
    frame.tiles_version = GpuAccess::tile_version();
    ready = true;
}

// hwsprites::render(8)'s decoding of each sprite; the pixels are the shader's (gpu_sprite.frag)
void Recorder::sprites(Event& e)
{
    const uint16_t* ram = GpuAccess::sprite_ram();
    const uint32_t numbanks = GpuAccess::sprite_words() / BANK_WORDS;
    const std::vector<uint32_t>& ends = sprite_end_table();
    const int width = config.s16_width, height_px = config.s16_height;
    const int clip_x1 = GpuAccess::sprite_x1(), clip_x2 = GpuAccess::sprite_x2();

    e.sprites = 0;
    for (uint16_t data = 0; data < 128 * 8; data += 8)
    {
        if ((ram[data + 0] & 0x8000) != 0) break;

        const uint32_t sprpri = 1 << ((ram[data + 3] >> 12) & 3);
        if (sprpri != 8) continue;

        const int16_t hide = (ram[data + 0] & 0x5000);
        const int32_t height = (ram[data + 5] >> 8) + 1;
        if (hide != 0 || height == 0) continue;

        int16_t bank   = (ram[data + 0] >> 9) & 7;
        int32_t top    = (ram[data + 0] & 0x1ff) - 0x100;
        const uint32_t addr = ram[data + 1];
        const int32_t pitch = ((ram[data + 2] >> 1) | ((ram[data + 4] & 0x1000) << 3)) >> 8;
        int32_t xpos   = ram[data + 6];
        const uint8_t shadow = (ram[data + 3] >> 14) & 1;
        int32_t vzoom  = ram[data + 3] & 0x7ff;
        const int32_t ydelta = ((ram[data + 4] & 0x8000) != 0) ? 1 : -1;
        const int32_t flip   = (~ram[data + 4] >> 14) & 1;
        const int32_t xdelta = ((ram[data + 4] & 0x2000) != 0) ? 1 : -1;
        int32_t hzoom  = ram[data + 4] & 0x7ff;
        const int32_t color = GpuAccess::sprite_color_base() + ((ram[data + 5] & 0x7f) << 4);

        if (xpos < 0x80 && xdelta < 0)
            xpos += 0x200;
        xpos -= 0xbe;
        if (numbanks)
            bank %= numbanks;
        if (vzoom < 0x40) vzoom = 0x40;
        if (hzoom < 0x40) hzoom = 0x40;
        if (ram[data + 4] & hwsprites::EXTENDED_ZOOM)
        {
            hzoom <<= 3;
            vzoom <<= 3;
        }
        int32_t ytarget = top + ydelta * height;
        xpos += config.s16_x_off;
        if (config.video.hires)
        {
            xpos *= 2;     // hwsprites' <<= 1, of negative values too
            top *= 2;
            ytarget *= 2;
            hzoom >>= 1;
            vzoom >>= 1;
        }
        const int32_t rows = (ytarget - top) * ydelta;

        // The rows on screen
        int32_t y0 = ydelta > 0 ? top : top - rows + 1;
        int32_t y1 = ydelta > 0 ? top + rows : top + 1;
        if (y0 < 0) y0 = 0;
        if (y1 > height_px) y1 = height_px;
        if (y0 >= y1) continue;

        // The widest of them: each row's words to its end, at the zoom
        int64_t steps = 0;
        const uint32_t* end = &ends[(flip ? GpuAccess::sprite_words() : 0) + bank * BANK_WORDS];
        for (int32_t y = y0; y < y1; y++)
        {
            const int32_t r = (y - top) * ydelta;
            const uint32_t w0 = (addr + pitch * ((int64_t) r * vzoom >> 9)) & 0xffff;
            const int64_t pixels = 8 * ((int64_t) end[w0] + 1);
            const int64_t k = (512 * pixels + hzoom - 1) / hzoom;
            if (k > steps) steps = k;
            if (steps > 2 * width) break; // past the screen whatever the row
        }
        int64_t x0 = xdelta > 0 ? xpos : xpos - steps + 1;
        int64_t x1 = xdelta > 0 ? xpos + steps : xpos + 1;
        if (x0 < clip_x1) x0 = clip_x1;
        if (x1 > clip_x2) x1 = clip_x2;
        if (x0 < 0) x0 = 0;
        if (x1 > width) x1 = width;
        if (x0 >= x1) continue;

        Sprite& s = e.sprite[e.sprites++];
        s.u[0][0] = (float) top;
        s.u[0][1] = (float) ydelta;
        s.u[0][2] = (float) xpos;
        s.u[0][3] = (float) xdelta;
        s.u[1][0] = (float) addr;
        s.u[1][1] = (float) pitch;
        s.u[1][2] = (float) vzoom;
        s.u[1][3] = (float) hzoom;
        s.u[2][0] = (float) (bank * BANK_WORDS * 8);
        s.u[2][1] = (float) flip;
        s.u[2][2] = (float) color;
        s.u[2][3] = (float) shadow;
        s.u[3][0] = (float) ((flip ? GpuAccess::sprite_words() : 0) + bank * BANK_WORDS);
        s.u[3][1] = 0;
        s.u[3][2] = 0;
        s.u[3][3] = 0;
        s.u[4][0] = (float) x0;
        s.u[4][1] = (float) x1;
        s.u[4][2] = (float) y0;
        s.u[4][3] = (float) y1;
        s.rect[0] = (float) x0;
        s.rect[1] = (float) y0;
        s.rect[2] = (float) x1;
        s.rect[3] = (float) y1;
        if (e.sprites == MAX_SPRITES) break;
    }
}

// ------------------------------------------------------------------------------------------------
// The road, line by line: hwroad's render_background_* and render_foreground_*, recording what each line's
// pixel loop would draw with
// ------------------------------------------------------------------------------------------------
static const uint8_t PRIORITY_MAP[2][8] =
{
    { 0x80,0x81,0x81,0x87,0,0,0,0x00 },
    { 0x81,0x81,0x81,0x8f,0,0,0,0x80 }
};

static int32_t sky(int32_t data0, int32_t data1, uint8_t road_control)
{
    int color = -1;
    switch (road_control & 3)
    {
        case 0:
            if (data0 & 0x800) color = data0 & 0x7f;
            break;
        case 1:
            if (data0 & 0x800) color = data0 & 0x7f;
            else if (data1 & 0x800) color = data1 & 0x7f;
            break;
        case 2:
            if (data1 & 0x800) color = data1 & 0x7f;
            else if (data0 & 0x800) color = data0 & 0x7f;
            break;
        case 3:
            if (data1 & 0x800) color = data1 & 0x7f;
            break;
    }
    return color;
}

static void colour_tables(float* l, const uint16_t* t)
{
    for (int i = 0; i < 8; i++)
    {
        l[8 + i] = (float) t[0x00 + i];
        l[16 + i] = (float) t[0x10 + i];
    }
}

static void make_tables(uint16_t* color_table, int32_t color0, int32_t color1, uint32_t data0, uint32_t data1)
{
    const uint16_t color_offset1 = GpuAccess::color_offset1();
    const uint16_t color_offset2 = GpuAccess::color_offset2();
    int32_t bgcolor;
    color_table[0x00] = color_offset1 ^ 0x00 ^ ((color0 >> 0) & 1);
    color_table[0x01] = color_offset1 ^ 0x02 ^ ((color0 >> 1) & 1);
    color_table[0x02] = color_offset1 ^ 0x04 ^ ((color0 >> 2) & 1);
    bgcolor = (color0 >> 8) & 0xf;
    color_table[0x03] = ((data0 & 0x200) != 0) ? color_table[0x00] : (color_offset2 ^ 0x00 ^ bgcolor);
    color_table[0x07] = color_offset1 ^ 0x06 ^ ((color0 >> 3) & 1);

    color_table[0x10] = color_offset1 ^ 0x08 ^ ((color1 >> 4) & 1);
    color_table[0x11] = color_offset1 ^ 0x0a ^ ((color1 >> 5) & 1);
    color_table[0x12] = color_offset1 ^ 0x0c ^ ((color1 >> 6) & 1);
    bgcolor = (color1 >> 8) & 0xf;
    color_table[0x13] = ((data1 & 0x200) != 0) ? color_table[0x10] : (color_offset2 ^ 0x10 ^ bgcolor);
    color_table[0x17] = color_offset1 ^ 0x0e ^ ((color1 >> 7) & 1);
}

void Recorder::road_lines(float* lines)
{
    const uint16_t* roadram = GpuAccess::road_ram();
    const uint8_t road_control = GpuAccess::road_control();
    const uint16_t color_offset3 = GpuAccess::color_offset3();
    const int32_t x_offset = GpuAccess::road_x_offset();
    const int h = config.s16_height;
    const uint16_t s16_x = 0x5f8 + config.s16_x_off;

    std::memset(lines, 0, sizeof(float) * MAX_LINES * LINE_FLOATS);
    for (int y = 0; y < MAX_LINES; y++)
    {
        lines[y * LINE_FLOATS + 0] = -1;
        lines[y * LINE_FLOATS + 1] = (float) y;
        lines[y * LINE_FLOATS + 2] = -1;
    }

    // Background
    if (!config.video.hires)
    {
        for (int y = 0; y < S16_HEIGHT; y++)
        {
            int32_t color = sky(roadram[0x000 + y], roadram[0x100 + y], road_control);
            if (color != -1) lines[y * LINE_FLOATS + 0] = (float) (color | color_offset3);
        }
    }
    else
    {
        for (int y = 0; y < h; y += 2)
        {
            int32_t color = sky(roadram[0x000 + (y >> 1)], roadram[0x100 + (y >> 1)], road_control);
            if (color != -1)
            {
                lines[y * LINE_FLOATS + 0] = (float) (color | color_offset3);
                lines[(y + 1) * LINE_FLOATS + 0] = (float) (color | color_offset3);
            }
            // The next line copies this one, whatever it holds
            lines[(y + 1) * LINE_FLOATS + 1] = (float) y;
        }
    }

    // Foreground
    if (!config.video.hires)
    {
        for (int y = 0; y < S16_HEIGHT; y++)
        {
            float* l = lines + y * LINE_FLOATS;
            uint16_t color_table[32] = { 0 };
            const uint32_t data0 = roadram[0x000 + y];
            const uint32_t data1 = roadram[0x100 + y];

            if (((data0 & 0x800) != 0) && ((data1 & 0x800) != 0))
                continue;

            const int32_t control = road_control & 3;
            const int32_t row0 = ((data0 & 0x800) != 0) ? 512 : (0x000 + ((data0 >> 1) & 0xff));
            int32_t hpos0 = roadram[0x200 + (((road_control & 4) != 0) ? y : (data0 & 0x1ff))] & 0xfff;
            const int32_t color0 = roadram[0x600 + (((road_control & 4) != 0) ? y : (data0 & 0x1ff))];
            const int32_t row1 = ((data1 & 0x800) != 0) ? 512 : (0x100 + ((data1 >> 1) & 0xff));
            int32_t hpos1 = roadram[0x400 + (((road_control & 4) != 0) ? (0x100 + y) : (data1 & 0x1ff))] & 0xfff;
            const int32_t color1 = roadram[0x600 + (((road_control & 4) != 0) ? (0x100 + y) : (data1 & 0x1ff))];
            make_tables(color_table, color0, color1, data0, data1);

            if (control == 0 && (data0 & 0x800)) continue;
            if (control == 3 && (data1 & 0x800)) continue;
            hpos0 = (hpos0 - (s16_x + x_offset)) & 0xfff;
            hpos1 = (hpos1 - (s16_x + x_offset)) & 0xfff;
            l[2] = (float) control;
            l[3] = (float) row0;
            l[4] = (float) hpos0;
            l[5] = (float) row1;
            l[6] = (float) hpos1;
            colour_tables(l, color_table);
        }
    }
    else
    {
        uint16_t color_table[32] = { 0 };
        int32_t color0, color1;
        for (int y = 0; y < h; y++)
        {
            const int yy = y >> 1;
            uint32_t data0 = roadram[0x000 + yy];
            uint32_t data1 = roadram[0x100 + yy];

            if (((data0 & 0x800) != 0) && ((data1 & 0x800) != 0))
            {
                y++;
                continue;
            }

            int32_t row0 = -1, row1 = -1;
            int32_t hpos0 = roadram[0x200 + (((road_control & 4) != 0) ? yy : (data0 & 0x1ff))] & 0xfff;
            int32_t hpos1 = roadram[0x400 + (((road_control & 4) != 0) ? (0x100 + yy) : (data1 & 0x1ff))] & 0xfff;

            if (y & 1 && yy < S16_HEIGHT - 1)
            {
                uint32_t data0_next = roadram[0x000 + yy + 1];
                uint32_t data1_next = roadram[0x100 + yy + 1];
                int32_t hpos0_next = roadram[0x200 + (((road_control & 4) != 0) ? yy + 1 : (data0_next & 0x1ff))] & 0xfff;
                int32_t hpos1_next = roadram[0x400 + (((road_control & 4) != 0) ? yy + 1 : (data1_next & 0x1ff))] & 0xfff;

                if (((data0 & 0x800) == 0) && (data0_next & 0x800) == 0)
                {
                    data0      = (data0      >> 1) & 0xFF;
                    data0_next = (data0_next >> 1) & 0xFF;
                    int32_t diff = (data0 + ((data0_next - data0) >> 1)) & 0xFF;
                    row0 = 0x000 + diff;
                    hpos0 = (hpos0 + ((hpos0_next - hpos0) >> 1)) & 0xFFF;
                }
                if (((data1 & 0x800) == 0) && (data1_next & 0x800) == 0)
                {
                    data1      = (data1      >> 1) & 0xFF;
                    data1_next = (data1_next >> 1) & 0xFF;
                    int32_t diff = (data1 + ((data1_next - data1) >> 1)) & 0xFF;
                    row1 = 0x100 + diff;
                    hpos1 = (hpos1 + ((hpos1_next - hpos1) >> 1)) & 0xFFF;
                }
            }
            else
            {
                color0 = roadram[0x600 + (((road_control & 4) != 0) ? yy :           (data0 & 0x1ff))];
                color1 = roadram[0x600 + (((road_control & 4) != 0) ? (0x100 + yy) : (data1 & 0x1ff))];
                make_tables(color_table, color0, color1, data0, data1);
            }

            if (row0 == -1)
                row0 = ((data0 & 0x800) != 0) ? 512 : (0x000 + ((data0 >> 1) & 0xff));
            if (row1 == -1)
                row1 = ((data1 & 0x800) != 0) ? 512 : (0x100 + ((data1 >> 1) & 0xff));

            const int32_t control = road_control & 3;
            if (control == 0 && (data0 & 0x800)) continue;
            if (control == 3 && (data1 & 0x800)) continue;
            hpos0 = (hpos0 - (s16_x + x_offset)) & 0xfff;
            hpos1 = (hpos1 - (s16_x + x_offset)) & 0xfff;
            float* l = lines + y * LINE_FLOATS;
            l[2] = (float) control;
            l[3] = (float) row0;
            l[4] = (float) hpos0;
            l[5] = (float) row1;
            l[6] = (float) hpos1;
            colour_tables(l, color_table);
        }
    }
}

// ------------------------------------------------------------------------------------------------
// The ROM tables
// ------------------------------------------------------------------------------------------------
void Renderer::sprite_pixels(uint8_t* out)
{
    const uint32_t* rom = GpuAccess::sprite_rom();
    const uint32_t words = GpuAccess::sprite_words();
    for (uint32_t i = 0; i < words; i++)
        for (int j = 0; j < 8; j++)
            out[i * 8 + j] = (rom[i] >> (28 - 4 * j)) & 0xf;
}

void Renderer::sprite_ends(float* out)
{
    const std::vector<uint32_t>& ends = sprite_end_table();
    for (size_t i = 0; i < ends.size(); i++)
        out[i] = (float) ends[i];
}

void Renderer::tile_pixels(uint8_t* out)
{
    const uint32_t* rom = GpuAccess::tile_rom();
    for (uint32_t i = 0; i < 0x10000; i++)
        for (int j = 0; j < 8; j++)
            out[i * 8 + j] = (rom[i] >> (28 - 4 * j)) & 0xf;
}

void Renderer::road_pixels(uint8_t* out)
{
    std::memset(out, 0, 512 * 1024);
    std::memcpy(out, GpuAccess::road_rom(), 513 * 512);
}

void Renderer::priority_map(uint8_t* out)
{
    std::memset(out, 0, 32 * 32);
    for (int m = 0; m < 2; m++)
        for (int p0 = 0; p0 < 8; p0++)
            for (int p1 = 0; p1 < 8; p1++)
                out[(m * 8 + p0) * 32 + p1] = ((PRIORITY_MAP[m][p0] >> p1) & 1) ? 255 : 0;
}

// ------------------------------------------------------------------------------------------------
// Renderer: the passes
// ------------------------------------------------------------------------------------------------
Renderer::Renderer()
{
    reset();
}

void Renderer::reset()
{
    uploaded = false;
    tiles_version = 0;
    current = 0;
    last_w = last_h = 0;
    last_split = false;
}

static Draw quad(Program p, float x0, float y0, float x1, float y1, Blend blend)
{
    Draw d;
    std::memset(&d, 0, sizeof(d));
    d.program = p;
    d.rect[0] = x0;
    d.rect[1] = y0;
    d.rect[2] = x1;
    d.rect[3] = y1;
    d.blend = blend;
    return d;
}

static void bind(Draw& d, Texture a, Texture b = TEXTURES, Texture c = TEXTURES)
{
    d.texture[0] = a;
    d.textures = 1;
    if (b != TEXTURES) { d.texture[1] = b; d.textures = 2; }
    if (c != TEXTURES) { d.texture[2] = c; d.textures = 3; }
}

// The whole target black (index 0)
void Renderer::clear(Backend& b, Texture t)
{
    b.begin_pass();
    Draw d = quad(PROG_START, 0, 0, TARGET_W, TARGET_H, BLEND_NONE);
    bind(d, TEX_LINES, TEX_INDEX0);
    d.u[0][0] = 0; // not enabled: 0 everywhere
    b.draw(d);
    b.end_pass(t);
}

void Renderer::draw_event(Backend& b, const Frame& f, const Event& e)
{
    const Texture prev = current ? TEX_INDEX1 : TEX_INDEX0;
    const Texture dest = current ? TEX_INDEX0 : TEX_INDEX1;
    const float w = (float) f.src_width, h = (float) f.src_height;

    b.begin_pass();

    // The road's background, else what the picture held (all 0 when the screen is off)
    Draw start = quad(PROG_START, 0, 0, TARGET_W, TARGET_H, BLEND_NONE);
    bind(start, TEX_LINES, prev);
    start.u[0][0] = e.enabled ? 1.0f : 0.0f;
    start.u[0][1] = w;
    start.u[0][2] = h;
    b.draw(start);

    if (e.enabled)
    {
        for (int layer = 0; layer < 2; layer++)
        {
            Draw d = quad(PROG_TILES, 0, 0, w, h, BLEND_LAYER);
            bind(d, TEX_TILE_RAM, TEX_TILE_PIX);
            std::memcpy(d.u, e.tiles[layer], sizeof(e.tiles[layer]));
            b.draw(d);
        }
        if (e.road_foreground)
        {
            Draw d = quad(PROG_ROAD, 0, 0, w, h, BLEND_LAYER);
            bind(d, TEX_LINES, TEX_ROAD_PIX, TEX_PMAP);
            d.u[0][0] = f.hires ? 0.5f : 1.0f;
            b.draw(d);
        }
        for (int i = 0; i < e.sprites; i++)
        {
            const Sprite& s = e.sprite[i];
            Draw d = quad(PROG_SPRITE, s.rect[0], s.rect[1], s.rect[2], s.rect[3], BLEND_LAYER);
            bind(d, TEX_SPRITE_PIX, TEX_SPRITE_END);
            std::memcpy(d.u, s.u, sizeof(s.u));
            b.draw(d);
        }
        Draw d = quad(PROG_TEXT, 0, 0, w, h, BLEND_LAYER);
        bind(d, TEX_TEXT_RAM, TEX_TILE_PIX);
        std::memcpy(d.u[0], e.text, sizeof(e.text));
        b.draw(d);
    }

    b.end_pass(dest);
    current ^= 1;

    // A 2 player view: the picture at the original resolution (hi-res halved), as Video::draw_view copies it
    if (e.view == 0 || e.view == 1)
    {
        b.begin_pass();
        Draw v = quad(PROG_VIEW, 0, 0, (float) f.view_w, (float) f.view_h, BLEND_NONE);
        bind(v, dest);
        v.u[0][0] = f.hires ? 2.0f : 1.0f;
        b.draw(v);
        b.end_pass(e.view ? TEX_VIEW1 : TEX_VIEW0);
    }
}

void Renderer::render(Backend& b, const Frame& f)
{
    std::vector<uint8_t> bytes;
    if (!uploaded)
    {
        bytes.resize(2048 * 1024);
        sprite_pixels(bytes.data());
        b.upload(TEX_SPRITE_PIX, bytes.data());
        std::vector<float> floats(512 * 1024);
        sprite_ends(floats.data());
        b.upload(TEX_SPRITE_END, floats.data());
        tile_pixels(bytes.data());
        b.upload(TEX_TILE_PIX, bytes.data());
        road_pixels(bytes.data());
        b.upload(TEX_ROAD_PIX, bytes.data());
        priority_map(bytes.data());
        b.upload(TEX_PMAP, bytes.data());
        tiles_version = f.tiles_version;
        clear(b, TEX_INDEX0);
        clear(b, TEX_INDEX1);
        clear(b, TEX_VIEW0);
        clear(b, TEX_VIEW1);
        clear(b, TEX_SCREEN);
        current = 0;
        last_w = f.src_width;
        last_h = f.src_height;
        uploaded = true;
    }
    if (tiles_version != f.tiles_version)
    {
        bytes.resize(2048 * 1024);
        tile_pixels(bytes.data());
        b.upload(TEX_TILE_PIX, bytes.data());
        tiles_version = f.tiles_version;
    }
    // A new screen size: the software renderer's pixels start again from 0 (Video::init)
    if (f.src_width != last_w || f.src_height != last_h)
    {
        clear(b, TEX_INDEX0);
        clear(b, TEX_INDEX1);
        clear(b, TEX_VIEW0);
        clear(b, TEX_VIEW1);
        last_w = f.src_width;
        last_h = f.src_height;
    }
    if (f.split && !last_split)
    {
        clear(b, TEX_VIEW0);
        clear(b, TEX_VIEW1);
    }
    last_split = f.split;

    if (f.palette)
        b.upload(TEX_PALETTE, f.palette);

    for (int i = 0; i < f.events; i++)
    {
        b.upload_event(i, f.event[i]);
        draw_event(b, f, f.event[i]);
    }

    // The colours
    b.begin_pass();
    Draw d = quad(PROG_RGB, 0, 0, (float) f.width, (float) f.height, BLEND_NONE);
    if (f.split)
        bind(d, TEX_VIEW0, TEX_VIEW1, TEX_PALETTE);
    else
        bind(d, index_texture(), index_texture(), TEX_PALETTE);
    d.u[0][0] = f.split ? 1.0f : 0.0f;
    d.u[0][1] = f.stacked ? 1.0f : 0.0f;
    d.u[0][2] = (float) f.view_w;
    d.u[0][3] = (float) f.view_h;
    b.draw(d);
    b.end_pass(TEX_SCREEN);
}

}
