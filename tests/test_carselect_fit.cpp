// Car Select's placement (OCarSelect::set_frame), course map car (map_car) and the sprite measurement they use (OSprites::measure,
// hwsprites::render_single), on synthetic sprites drawn by the real sprite renderer:
//   - a vehicle frame whose opaque pixels sit left of its box's centre (as traffic frames are drawn off centre)
//   - a wider, centred block
// Checks: measurement finds the opaque pixels, mirrored or not, and follows the sprite's x both ways (the renderer
// draws sprites left of centre right to left); set_frame's x puts the chosen vehicle's body where the Ferrari frame's
// body would be, following the Ferrari's own x offset; measuring leaves the frame as it was.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port_null.hpp"
#include "video.hpp"
#include "roms.hpp"
#include "main.hpp"
#include "frontend/config.hpp"
#include "engine/outrun.hpp"
#include "engine/ocarselect.hpp"
#include "engine/oferrari.hpp"
#include "engine/osprites.hpp"
#include "engine/otraffic.hpp"
#include "engine/oaddresses.hpp"
#include "engine/data/ozoom_lookup.hpp"

int    cannonball::state       = cannonball::STATE_BOOT;
double cannonball::frame_ms    = 0;
int    cannonball::frame       = 0;
bool   cannonball::tick_frame  = true;
int    cannonball::fps_counter = 0;
Audio  cannonball::audio;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static void put8(uint32_t a, uint8_t v) { roms.rom0.rom[a] = v; }
static void put16(uint32_t a, uint16_t v) { put8(a, v >> 8); put8(a + 1, v & 0xff); }
static void put32(uint32_t a, uint32_t v) { put16(a, v >> 16); put16(a + 2, v & 0xffff); }

// Sprite data: words of 8 pixels, a row of WORDS words. A row ends at a 0xF pixel: second-to-last when drawn
// forwards (bits 4-7 of the last word), second when mirrored (bits 24-27 of the first).
static const int WORDS = 4, ROWS = 64;
static void put_sprite(uint32_t word_offset, const uint32_t row[WORDS])
{
    for (int r = 0; r < ROWS; r++)
        for (int w = 0; w < WORDS; w++)
        {
            const uint32_t v = row[w];
            const uint32_t i = (word_offset + r * WORDS + w) * 4;
            roms.sprites.rom[i + 0] = v & 0xff;          // hwsprites::init reads each word's bytes reversed
            roms.sprites.rom[i + 1] = (v >> 8) & 0xff;
            roms.sprites.rom[i + 2] = (v >> 16) & 0xff;
            roms.sprites.rom[i + 3] = v >> 24;
        }
}

// A frame header: the same block for each of the 5 sizes (+1/+3 size lookups, +4/+5 row length in words, +7 bank,
// +8 offset of the first word)
static void put_header(uint32_t addr, uint16_t word_offset)
{
    for (uint32_t size = 0; size <= 0x28; size += 0xA)
    {
        const uint32_t h = addr + size;
        for (int i = 0; i < 10; i++) put8(h + i, 0);
        put8(h + 5, WORDS);
        put8(h + 7, 0);
        put16(h + 8, word_offset);
    }
}

static bool centre(uint32_t addr, uint8_t zoom, bool mirrored, int16_t x, int& mid, int& width)
{
    oentry e;
    std::memset(&e, 0, sizeof(e));
    e.addr = addr;
    e.zoom = zoom;
    e.x = x;
    e.draw_props = oentry::BOTTOM;
    if (mirrored) e.control |= OSprites::HFLIP;
    int16_t l, r;
    if (!osprites.measure(e, l, r)) return false;
    mid = (l + r) / 2;
    width = r - l + 1;
    return true;
}

int main(int, char**)
{
    roms.rom0.init(0x40000);
    std::memset(roms.rom0.rom, 0, 0x40000);
    roms.rom0.loaded = true;
    roms.rom0p = &roms.rom0;
    outrun.adr.traffic_props = TRAFFIC_PROPS;
    outrun.adr.traffic_data  = TRAFFIC_DATA;
    outrun.adr.sprite_ferrari_frames = 0x31000;

    // Width/height table, as the ROM's: each zoom's box as wide as the hardware draws a 32-pixel row at that zoom.
    // (The hardware places sprites drawn right to left, left of centre, by this width, so it has to match.)
    // The index is worked out as OSprites::build_hwsprite does, for these frames' headers (size lookups 0).
    for (uint32_t a = WH_TABLE; a < WH_TABLE + 0x10000; a++) put8(a, 32);
    int clashes = 0;
    std::vector<int> wh(0x10000, -1);
    for (int z = 1; z < 0x100; z++)
    {
        const uint16_t* zl = &ZOOM_LOOKUP[z * 4];
        uint16_t d0 = (uint16_t) (oentry::BOTTOM | (z << 8));
        const bool top = d0 & 0x8000;
        d0 &= 0x7FFF;
        if (!top) { if (zl[2] != SIZE1) d0 = (uint16_t) (zl[1] + 0x4000); }
        else d0 &= 0x7C00;
        const int index = d0 & 0xFF00;
        int hz = zl[0] < 0x40 ? 0x40 : zl[0];
        int drawn = 0, xacc = 0;
        for (int px = 0; px < 32; px++)
        {
            while (xacc < 0x200) { drawn++; xacc += hz; }
            xacc -= 0x200;
        }
        if (wh[index] >= 0 && wh[index] != drawn) clashes++;
        wh[index] = drawn;
        put8(WH_TABLE + index, (uint8_t) drawn);
    }
    std::printf("width table: %d zooms sharing an entry with a different width\n", clashes);

    // Vehicle pixels: opaque at 4..15 of a 32-pixel row (left of centre). The other: opaque at 6..25 (centred)
    const uint32_t VEHICLE[WORDS] = { 0x0F002222, 0x22222222, 0x00000000, 0x000000F0 };
    const uint32_t FERRARI[WORDS] = { 0x0F000033, 0x33333333, 0x33333333, 0x330000F0 };
    roms.sprites.init(0x100000);
    std::memset(roms.sprites.rom, 0, 0x100000);
    put_sprite(0x100, VEHICLE);
    put_sprite(0x400, FERRARI);
    // The map's minicar: smaller than the vehicle (opaque at 12..19, centred), as the ROM's is beside a traffic
    // frame. (These test sprites have no real smaller versions, so the renderer can only halve them: the ROM's
    // smaller versions shrink further.)
    const uint32_t MINICAR[WORDS] = { 0x0F000000, 0x00004444, 0x44440000, 0x000000F0 };
    put_sprite(0x700, MINICAR);
    const uint32_t VEHICLE_HEADER = 0x30000, FERRARI_HEADER = 0x30100;
    put_header(VEHICLE_HEADER, 0x100);
    put_header(FERRARI_HEADER, 0x400);
    put32(outrun.adr.sprite_ferrari_frames + 8, FERRARI_HEADER);

    // Traffic: three vehicles, size classes 0, 2, 4 (the traffic code draws them x1.125, x1.25, x1.5 when alongside),
    // all with the same frames
    for (int e = 0; e < OCarSelect::PROPS_ENTRIES; e++)
    {
        const uint32_t p = outrun.adr.traffic_props + e * 8;
        const int gfx = e % 3;
        put8(p + 4, 0x40 + e * 2);
        put8(p + 6, (uint8_t) (gfx * 2));
        put8(p + 7, (uint8_t) gfx);
    }
    // (the part- and full-turn views, slots 2 and 3, are copies at their own addresses, to tell the views apart)
    const uint32_t VEHICLE_PART = 0x30700, VEHICLE_FULL = 0x30200;
    put_header(VEHICLE_PART, 0x100);
    put_header(VEHICLE_FULL, 0x100);
    for (int gfx = 0; gfx < 3; gfx++)
        for (int slot = 0; slot < 8; slot++)
            put32(outrun.adr.traffic_data + (gfx << 5) + (slot << 2),
                (slot & 3) == 3 ? VEHICLE_FULL : (slot & 3) == 2 ? VEHICLE_PART : VEHICLE_HEADER);

    // The course map's minicar, one header per direction
    outrun.adr.sprite_minicar_right = 0x30300;
    outrun.adr.sprite_minicar_up    = 0x30400;
    outrun.adr.sprite_minicar_down  = 0x30500;
    put_header(outrun.adr.sprite_minicar_right, 0x700);
    put_header(outrun.adr.sprite_minicar_up, 0x700);
    put_header(outrun.adr.sprite_minicar_down, 0x700);

    roms.tiles.init(0x30000);
    roms.road.init(0x10000);
    config.video.widescreen = 0;
    config.video.hires = 0;
    config.engine.car_select_mirror = false;
    CHECK(video.init(&roms, &config.video));
    osprites.init();

    // Measurement: the vehicle's pixels left of its x, mirrored to the right; nothing left behind
    std::vector<uint16_t> before(video.pixels, video.pixels + config.s16_width * config.s16_height);
    for (size_t i = 0; i < before.size(); i++) video.pixels[i] = before[i] = (uint16_t) (i * 7);
    int mid = 0, width = 0, mid_m = 0, width_m = 0;
    CHECK(centre(VEHICLE_HEADER, 0x7F, false, 0, mid, width));
    CHECK(centre(VEHICLE_HEADER, 0x7F, true, 0, mid_m, width_m));
    std::printf("vehicle at 0x7F: centre %d (mirrored %d), width %d\n", mid, mid_m, width);
    CHECK(mid < -2 && mid_m > 2);
    CHECK(width == width_m && width >= 3);
    CHECK(std::memcmp(before.data(), video.pixels, before.size() * 2) == 0);
    int fmid = 0, fwidth = 0;
    CHECK(centre(FERRARI_HEADER, 0x7F, false, 0, fmid, fwidth));
    CHECK(fwidth > width && fmid >= -1 && fmid <= 1);
    // Wider at a bigger zoom
    int mid2, width2;
    CHECK(centre(VEHICLE_HEADER, 0xC0, false, 0, mid2, width2) && width2 > width);

    // At a zoom drawing the box at its own size (hzoom 0x200: this test's 32-pixel box is then 32 drawn pixels, as
    // the ROM's box widths match their sprites), the pixels keep their place relative to the sprite's x wherever it is
    // drawn, left or right of centre (left of centre the hardware draws right to left: a pixel's difference)
    int unity = -1;
    for (int z = 0x40; z < 0x100 && unity < 0; z++)
        if (ZOOM_LOOKUP[z * 4] == 0x200) unity = z;
    CHECK(unity > 0);
    for (int mirrored = 0; mirrored < 2 && unity > 0; mirrored++)
    {
        int at0, w0;
        CHECK(centre(VEHICLE_HEADER, (uint8_t) unity, mirrored != 0, 0, at0, w0));
        const int16_t shifts[] = { -10, -3, 7, 6 };
        for (int16_t dx : shifts)
        {
            int m, w;
            CHECK(centre(VEHICLE_HEADER, (uint8_t) unity, mirrored != 0, dx, m, w));
            CHECK(m >= at0 - 1 && m <= at0 + 1 && w == w0);
        }
        // So drawn at minus its centre, its pixels sit on the car's centre
        int m, w;
        CHECK(centre(VEHICLE_HEADER, (uint8_t) unity, mirrored != 0, (int16_t) -at0, m, w));
        CHECK(-at0 + m >= -1 && -at0 + m <= 1);
    }

    // The Ferrari stand-in frames: centred (the block), and one whose body sits right of its x (the vehicle's
    // pattern mirrored), as a turned Ferrari frame's might
    const uint32_t FERRARI_OFF = 0x30600;
    put_header(FERRARI_OFF, 0x100);
    int fc, fw, oc, ow;
    CHECK(centre(FERRARI_HEADER, 0x7F, false, 0, fc, fw));
    CHECK(centre(FERRARI_OFF, 0x7F, true, 0, oc, ow));
    CHECK(oc > 2);

    // The chosen vehicle: its body lands where the Ferrari frame's body would, as a shift from the car's centre scaled
    // by the vehicle's width over the Ferrari's (so a smaller car slides less, the same amount for its size), at the
    // vehicle's zoom (the traffic code's alongside size), mirrored or not, in each view
    oentry* car = oferrari.spr_ferrari;
    ocarselect.reset();
    ocarselect.active = true;
    struct Case { uint32_t ferrari; bool mirrored; int turn; int16_t x_off; int body; };
    const Case cases[] = {
        { FERRARI_HEADER, false, 0, 0, fc },       // straight ahead, as when chosen: dead centre
        { FERRARI_HEADER, true,  0, 0, fc },
        { FERRARI_HEADER, false, 1, 6, 6 + fc },   // the Ferrari's frame shifted by its x offset
        { FERRARI_OFF,    true,  2, -9, -9 + oc }, // a frame whose body is off centre: the vehicle's body follows it
        { FERRARI_OFF,    true,  3, 4, 4 + oc },   // a hard skid (the rightmost view)
    };
    int slid[4] = {};
    for (int vehicle = 1; vehicle <= 3; vehicle++)
    {
        ocarselect.choose(vehicle, 0);
        int sm, vw;
        CHECK(centre(VEHICLE_HEADER, ocarselect.vehicle_zoom(), false, 0, sm, vw));
        for (const Case& c : cases)
        {
            car->control = c.mirrored ? OSprites::HFLIP : 0;
            const int16_t x = ocarselect.set_frame(car, c.turn, false, c.ferrari, c.x_off);
            CHECK(ocarselect.view() == OCarSelect::view_for(c.turn));
            CHECK(car->zoom == ocarselect.vehicle_zoom());
            int m, w;
            CHECK(centre(car->addr, car->zoom, c.mirrored, x, m, w));
            const double expect = c.body * (double) vw / fw;
            std::printf("vehicle %d (width %d, Ferrari %d), view %d%s: x %+d, body at %+d (Ferrari's %+d, scaled %+.1f)\n",
                vehicle, vw, fw, c.turn, c.mirrored ? " mirrored" : "", x, x + m, c.body, expect);
            CHECK(x + m >= expect - 1.5 && x + m <= expect + 1.5);
            if (c.x_off == 6) slid[vehicle] = x + m;
        }
    }
    // Bigger vehicles slide further for the same Ferrari frame
    CHECK(slid[1] <= slid[2] && slid[2] <= slid[3] && slid[1] < slid[3]);

    // The course map: the chosen vehicle in the minicar's place, as wide as it, centred where it is, in its colour;
    // a view per direction (full turn right, part turn up, straight down), so it changes as the minicar does, and
    // back again. Ferrari: the minicar left alone.
    {
        oentry mini;
        std::memset(&mini, 0, sizeof(mini));
        mini.draw_props = oentry::BOTTOM;
        const uint8_t MINI_ZOOM = 0x7F;
        int mm, mw;
        CHECK(centre(outrun.adr.sprite_minicar_right, MINI_ZOOM, false, 0, mm, mw));
        const uint32_t dirs[3] = { outrun.adr.sprite_minicar_right, outrun.adr.sprite_minicar_up, outrun.adr.sprite_minicar_down };
        for (int vehicle = 1; vehicle <= 3; vehicle++)
        {
            ocarselect.choose(vehicle, 1);
            for (int d = 0; d < 3; d++)
            {
                mini.addr = dirs[d];
                mini.zoom = MINI_ZOOM;
                const int16_t dx = ocarselect.map_car(&mini, dirs[d], MINI_ZOOM);
                CHECK(mini.addr == (d == 0 ? VEHICLE_FULL : d == 1 ? VEHICLE_PART : VEHICLE_HEADER));
                CHECK(mini.zoom < MINI_ZOOM);
                int vm, vw;
                CHECK(centre(mini.addr, mini.zoom, false, dx, vm, vw));
                std::printf("map, vehicle %d, direction %d: zoom 0x%02X, width %d (minicar %d), centre %+d (minicar %+d)\n",
                    vehicle, d, mini.zoom, vw, mw, dx + vm, mm);
                CHECK(vw >= mw && vw <= mw + 1);
                CHECK(dx + vm >= mm - 1 && dx + vm <= mm + 1);
                CHECK(mini.pal_src == 0x40 + 2 * (vehicle - 1 + 3)); // its second colour
            }
        }
        // Along a route: right, up, right, down, right: the vehicle's view follows every change, each centred
        ocarselect.choose(2, 0);
        const int route[] = { 0, 1, 0, 2, 0 };
        uint32_t last = 0;
        for (int d : route)
        {
            mini.addr = dirs[d];
            mini.zoom = MINI_ZOOM;
            const int16_t dx = ocarselect.map_car(&mini, dirs[d], MINI_ZOOM);
            CHECK(mini.addr != last);
            last = mini.addr;
            int vm, vw;
            CHECK(centre(mini.addr, mini.zoom, false, dx, vm, vw) && dx + vm >= mm - 1 && dx + vm <= mm + 1);
        }

        ocarselect.choose(0, 0);
        mini.addr = outrun.adr.sprite_minicar_up;
        mini.zoom = MINI_ZOOM;
        CHECK(ocarselect.map_car(&mini, mini.addr, MINI_ZOOM) == 0);
        CHECK(mini.addr == outrun.adr.sprite_minicar_up && mini.zoom == MINI_ZOOM);
    }

    // A frame with only its largest size (FULL_FRAME: the 2 player mode's other player's Ferrari) keeps shrinking
    // with its zoom, past the arcade hardware's quarter (hwsprites' EXTENDED_ZOOM), until it's a few pixels
    {
        int last = 1000;
        const uint8_t zooms[] = { 0x7F, 0x40, 0x20, 0x10, 0x08 };
        for (uint8_t z : zooms)
        {
            oentry e;
            std::memset(&e, 0, sizeof(e));
            e.addr = FERRARI_HEADER;
            e.zoom = z;
            e.draw_props = oentry::BOTTOM;
            e.control = OSprites::FULL_FRAME;
            int16_t l, r;
            const bool drawn = osprites.measure(e, l, r);
            const int w = drawn ? r - l + 1 : 0;
            std::printf("full frame at zoom 0x%02X: %d pixels wide\n", z, w);
            CHECK(w < last);
            if (z == 0x08) CHECK(w <= 4);
            last = w;
        }
    }

    std::printf(failures ? "car select fit: %d failures\n" : "car select fit: ok\n", failures);
    return failures ? 1 : 0;
}
