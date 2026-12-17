// Car Select's crash sequences (OCarSelect::swap, sequence_for, vflip, and the upside-down drawing in
// OSprites::build_hwsprite), on a synthetic ROM:
//   - flip: side on to the road, facing the way the crash goes (as the Ferrari is faced), turning over and over,
//     then upright and still facing that way on landing
//   - spin (hitting traffic, or a medium collision): round through every view, both sides
//   - bump: a wobble either side of straight
//   - a pose per frame change of the Ferrari's crash animation; held while it holds; a new crash starts afresh
//   - upside down really is drawn upside down by the sprite renderer, in the same rows of the screen
#include <cstdio>
#include <cstring>
#include <vector>

// The crash type is the crash code's own (private): this test sets it directly
#include "stdint.hpp"
#define private public
#include "engine/ocrash.hpp"
#undef private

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

static const int WORDS = 4, ROWS = 64;
// Rows: opaque at 4..7 in the top half of the box, at 24..27 below it (so turned over, the right-hand pixels are on top)
static void put_sprite(uint32_t word_offset)
{
    const uint32_t TOP[WORDS]    = { 0x0F002222, 0x00000000, 0x00000000, 0x000000F0 };
    const uint32_t BOTTOM[WORDS] = { 0x0F000000, 0x00000000, 0x00000000, 0x2222F0F0 };
    for (int r = 0; r < ROWS; r++)
        for (int w = 0; w < WORDS; w++)
        {
            const uint32_t v = (r < 16 ? TOP : BOTTOM)[w];
            const uint32_t i = (word_offset + r * WORDS + w) * 4;
            roms.sprites.rom[i + 0] = v & 0xff;
            roms.sprites.rom[i + 1] = (v >> 8) & 0xff;
            roms.sprites.rom[i + 2] = (v >> 16) & 0xff;
            roms.sprites.rom[i + 3] = v >> 24;
        }
}

static void put_header(uint32_t addr, uint16_t word_offset)
{
    for (uint32_t size = 0; size <= 0x28; size += 0xA)
    {
        const uint32_t h = addr + size;
        for (int i = 0; i < 10; i++) put8(h + i, 0);
        put8(h + 5, WORDS);
        put16(h + 8, word_offset);
    }
}

// Views: slot 1 straight, 2 part turned, 3 fully turned, each its own header
// A sprite whose every row is this one
static void put_block(uint32_t word_offset, const uint32_t row[WORDS])
{
    for (int r = 0; r < ROWS; r++)
        for (int w = 0; w < WORDS; w++)
        {
            const uint32_t v = row[w];
            const uint32_t i = (word_offset + r * WORDS + w) * 4;
            roms.sprites.rom[i + 0] = v & 0xff;
            roms.sprites.rom[i + 1] = (v >> 8) & 0xff;
            roms.sprites.rom[i + 2] = (v >> 16) & 0xff;
            roms.sprites.rom[i + 3] = v >> 24;
        }
}

// The middle of a frame's opaque pixels relative to the sprite's x, and their width
static bool body(uint32_t addr, uint8_t zoom, bool mirrored, int& mid, int& width)
{
    oentry e;
    std::memset(&e, 0, sizeof(e));
    e.addr = addr;
    e.zoom = zoom;
    e.draw_props = oentry::BOTTOM;
    if (mirrored) e.control |= OSprites::HFLIP;
    int16_t l, r;
    if (!osprites.measure(e, l, r)) return false;
    mid = (l + r) / 2;
    width = r - l + 1;
    return true;
}

// For following the Ferrari's crash frames: the vehicle's views 12, 15 and 18 pixels wide (left of centre, as
// traffic frames are drawn); the Ferrari straight 20 pixels (centred), crash frames 25 and 28 pixels, off centre
static void put_crash_sprites()
{
    const uint32_t V_STRAIGHT[WORDS] = { 0x0F002222, 0x22222222, 0x00000000, 0x000000F0 };
    const uint32_t V_TURNED[WORDS]   = { 0x0F002222, 0x22222222, 0x22200000, 0x000000F0 };
    const uint32_t V_SIDE[WORDS]     = { 0x0F002222, 0x22222222, 0x22222200, 0x000000F0 };
    const uint32_t F_STRAIGHT[WORDS] = { 0x0F000033, 0x33333333, 0x33333333, 0x330000F0 };
    const uint32_t F_WIDER[WORDS]    = { 0x0F333333, 0x33333333, 0x33333333, 0x333000F0 };
    const uint32_t F_WIDEST[WORDS]   = { 0x0F333333, 0x33333333, 0x33333333, 0x333333F0 };
    put_block(0x900, V_STRAIGHT);
    put_block(0xA00, V_TURNED);
    put_block(0xB00, V_SIDE);
    put_block(0xC00, F_STRAIGHT);
    put_block(0xD00, F_WIDER);
    put_block(0xE00, F_WIDEST);
}

static const uint32_t VIEW[4] = { 0x30000, 0x30000, 0x30100, 0x30200 };
static int view_of(uint32_t addr)
{
    for (int v = 1; v <= 3; v++) if (VIEW[v] == addr) return v;
    return -1;
}

struct Seen { int view; bool mirror; bool upside_down; };

// The crash code puts a new Ferrari frame in its sprite; the filter makes it a pose of the vehicle
static Seen crash_frame(oentry* wreck, uint32_t ferrari_frame)
{
    wreck->addr = ferrari_frame;
    wreck->zoom = 0x80;
    wreck->pal_src = oferrari.ferrari_pal;
    CHECK(ocarselect.filter(wreck));
    return { view_of(wreck->addr), (wreck->control & OSprites::HFLIP) != 0, ocarselect.vflip(wreck) };
}

int main(int, char**)
{
    roms.rom0.init(0x40000);
    std::memset(roms.rom0.rom, 0, 0x40000);
    roms.rom0.loaded = true;
    roms.rom0p = &roms.rom0;
    outrun.adr.traffic_props = TRAFFIC_PROPS;
    outrun.adr.traffic_data  = TRAFFIC_DATA;
    for (uint32_t a = WH_TABLE; a < WH_TABLE + 0x10000; a++) put8(a, 32);

    for (int e = 0; e < OCarSelect::PROPS_ENTRIES; e++)
    {
        const uint32_t p = outrun.adr.traffic_props + e * 8;
        put8(p + 4, 0x40);
        put8(p + 6, 0);
        put8(p + 7, 0);
    }
    for (int slot = 0; slot < 8; slot++)
        put32(outrun.adr.traffic_data + (slot << 2), VIEW[slot & 3]);
    for (int v = 1; v <= 3; v++) put_header(VIEW[v], 0x100);

    roms.tiles.init(0x30000);
    roms.sprites.init(0x100000);
    roms.road.init(0x10000);
    std::memset(roms.tiles.rom, 0, 0x30000);
    std::memset(roms.sprites.rom, 0, 0x100000);
    std::memset(roms.road.rom, 0, 0x10000);
    put_sprite(0x100);
    put_crash_sprites();
    config.video.widescreen = 0;
    config.video.hires = 0;
    CHECK(video.init(&roms, &config.video));
    osprites.init();

    ocarselect.reset();
    ocarselect.active = true;
    ocarselect.choose(1, 0);
    CHECK(ocarselect.custom());
    oentry* wreck = ocrash.spr_ferrari;
    wreck->control = 0;

    // Flip: in the air (crash state 2), a pose per crash frame: side on (the full-turn view), facing the crash's
    // side (mirrored for the side the Ferrari's flip frames are mirrored), upright then upside down, over and over
    ocrash.crash_type = OCrash::CRASH_FLIP;
    ocrash.spin_control1 = 0;
    for (int side = 0; side < 2; side++)
    {
        ocrash.crash_state = 1;                  // the collision, then up into the air: a fresh tumble
        crash_frame(wreck, 0x00D00080u + side);
        ocrash.crash_side = (int16_t) side;
        ocrash.crash_state = 2;
        for (int i = 0; i < 8; i++)
        {
            const Seen s = crash_frame(wreck, 0x00D00000u + side * 0x10 + i);
            CHECK(s.view == 3);                  // perpendicular to the road throughout
            CHECK(s.mirror == (side != 0));      // turned toward the crash
            CHECK(s.upside_down == ((i & 1) != 0));
        }
        // The mirror option (vehicles whose frames face the other way) turns it the other way
        config.engine.car_select_mirror = true;
        {
            const Seen s = crash_frame(wreck, 0x00D00040u + side);
            CHECK(s.view == 3 && s.mirror == (side == 0));
        }
        config.engine.car_select_mirror = false;
    }
    ocrash.crash_side = 0;
    // The crash animation holding its frame: the pose holds
    {
        const Seen before = { view_of(wreck->addr), (wreck->control & OSprites::HFLIP) != 0, ocarselect.vflip(wreck) };
        const Seen again = crash_frame(wreck, 0x00D00041u);   // the last frame the crash code set, again
        CHECK(again.view == before.view && again.upside_down == before.upside_down);
    }
    // Landed (states 3 to 7): upright, still side on and facing the crash's side, whatever pose it was in
    for (int side = 0; side < 2; side++)
    {
        ocrash.crash_side = (int16_t) side;
        for (int state = 3; state <= 7; state++)
        {
            ocrash.crash_state = state;
            const Seen s = crash_frame(wreck, 0x00D00100u + side * 0x10 + state);
            CHECK(s.view == 3 && s.mirror == (side != 0) && !s.upside_down);
        }
    }
    ocrash.crash_side = 0;

    // Spin: from hitting traffic (no crash state, spin control set), round every view, both sides, upright
    ocrash.crash_type = OCrash::CRASH_SPIN;
    ocrash.crash_state = 0;
    ocrash.spin_control1 = 2;
    const Seen spin[] = { { 1, false, false }, { 2, false, false }, { 3, false, false },
                          { 3, true, false }, { 2, true, false }, { 1, true, false } };
    for (int i = 0; i < 12; i++)
    {
        const Seen s = crash_frame(wreck, 0x00E00000u + i);
        const Seen& want = spin[i % 6];
        CHECK(s.view == want.view && s.mirror == want.mirror && !s.upside_down);
    }

    // Bump: a wobble either side of straight, upright
    ocrash.crash_type = OCrash::CRASH_BUMP;
    ocrash.spin_control1 = 0;
    ocrash.crash_state = 1;
    const Seen wobble[] = { { 1, false, false }, { 2, false, false }, { 1, false, false }, { 2, true, false } };
    for (int i = 0; i < 8; i++)
    {
        const Seen s = crash_frame(wreck, 0x00F00000u + i);
        const Seen& want = wobble[i % 4];
        CHECK(s.view == want.view && s.mirror == want.mirror && !s.upside_down);
    }

    // A new crash starts its sequence from the first pose
    ocrash.crash_type = OCrash::CRASH_FLIP;
    ocrash.crash_state = 2;
    {
        const Seen s = crash_frame(wreck, 0x00D10000u);
        CHECK(s.view == 3 && !s.mirror && !s.upside_down);
    }

    // Upside down is drawn upside down: the sprite renderer puts the bottom half's pixels (right) on top, in the
    // same rows of the screen. The tumble's first and second poses, at the hardware's 1:1 zoom.
    auto draw = [&](bool upside_down, int& top_x, int& bottom_x, int& first_row, int& last_row)
    {
        // the pose: side on, upright or upside down (the tumble's first and second)
        ocrash.crash_state = 2;
        crash_frame(wreck, 0x00D20000u);           // pose 0: upright (a new kind resets the sequence)
        if (upside_down)
            crash_frame(wreck, 0x00D20001u);       // pose 1: upside down
        CHECK(ocarselect.vflip(wreck) == upside_down);
        oentry e = *wreck;
        wreck->zoom = 0x7F;                         // 1:1
        wreck->x = 0;
        wreck->y = 200;
        wreck->draw_props = oentry::BOTTOM;
        wreck->road_priority = 0x1FF;
        osprite out;
        out.init();
        CHECK(osprites.build_hwsprite(wreck, &out));
        out.data[3] &= ~0x4000;
        *wreck = e;
        std::vector<uint16_t> saved(video.pixels, video.pixels + config.s16_width * config.s16_height);
        std::fill(video.pixels, video.pixels + config.s16_width * config.s16_height, 0);
        video.sprite_layer->render_single(out.data);
        first_row = -1, last_row = -1, top_x = -1, bottom_x = -1;
        for (int y = 0; y < config.s16_height; y++)
            for (int x = 0; x < config.s16_width; x++)
                if (video.pixels[y * config.s16_width + x])
                {
                    if (first_row < 0) { first_row = y; top_x = x; }
                    last_row = y;
                    bottom_x = x;
                }
        std::copy(saved.begin(), saved.end(), video.pixels);
    };
    int up_top, up_bottom, up_first, up_last, down_top, down_bottom, down_first, down_last;
    // The tumble's poses are reached from a fresh sequence each time: start from another kind
    ocrash.crash_type = OCrash::CRASH_BUMP; ocrash.crash_state = 1; crash_frame(wreck, 0x00F10000u);
    ocrash.crash_type = OCrash::CRASH_FLIP;
    draw(false, up_top, up_bottom, up_first, up_last);
    ocrash.crash_type = OCrash::CRASH_BUMP; ocrash.crash_state = 1; crash_frame(wreck, 0x00F10001u);
    ocrash.crash_type = OCrash::CRASH_FLIP;
    draw(true, down_top, down_bottom, down_first, down_last);
    std::printf("upright: rows %d..%d, top pixels from x %d, bottom to x %d\n", up_first, up_last, up_top, up_bottom);
    std::printf("upside down: rows %d..%d, top pixels from x %d, bottom to x %d\n", down_first, down_last, down_top, down_bottom);
    CHECK(up_first >= 0 && down_first >= 0);
    CHECK(up_top < up_bottom);       // upright: left pixels on top, right ones below
    CHECK(down_top > down_bottom);   // turned over: right pixels on top, left ones below
    CHECK(down_first >= up_first - 1 && down_last <= up_last + 1); // the same rows of the screen

    // ---------------------------------------------------------------------------------------------
    // Following the Ferrari's own crash frames (when they can be measured): the vehicle's view as wide, for it, as
    // the frame is for the Ferrari (the wider, the more of the side shows), facing as the frame faces, its body where
    // the frame's body is, scaled to the vehicle; the x the game gives the sprite kept underneath
    // ---------------------------------------------------------------------------------------------
    {
        // (the sprites: put_crash_sprites, before the sprite ROM is converted)
        put_header(VIEW[1], 0x900);
        put_header(VIEW[2], 0xA00);
        put_header(VIEW[3], 0xB00);
        const uint32_t F_STRAIGHT_H = 0x30300, F_WIDER_H = 0x30400, F_WIDEST_H = 0x30500, F_CRASH_STRAIGHT_H = 0x30600;
        put_header(F_STRAIGHT_H, 0xC00);
        put_header(F_WIDER_H, 0xD00);
        put_header(F_WIDEST_H, 0xE00);
        put_header(F_CRASH_STRAIGHT_H, 0xC00);
        outrun.adr.sprite_ferrari_frames = 0x31000;
        put32(outrun.adr.sprite_ferrari_frames + 8, F_STRAIGHT_H);

        ocarselect.reset();
        ocarselect.active = true;
        ocarselect.choose(2, 0);
        ocarselect.choose(1, 0); // fitted again, with these frames
        CHECK(ocarselect.custom());
        int vm, vw, fm, fw;
        CHECK(body(VIEW[1], ocarselect.vehicle_zoom(), false, vm, vw));
        CHECK(body(F_STRAIGHT_H, 0x7F, false, fm, fw));

        ocrash.crash_type = OCrash::CRASH_SPIN;
        ocrash.crash_state = 1;
        ocrash.spin_control1 = 1;
        wreck->control = 0;
        wreck->x = 0;

        struct Case { uint32_t frame; bool mirrored; int view; };
        const Case cases[] = {
            { F_CRASH_STRAIGHT_H, false, 1 },  // as wide as the straight Ferrari: straight
            { F_WIDER_H,          false, 2 },  // 1.25 times: the turned view (1.25 times the vehicle's straight)
            { F_WIDEST_H,         false, 3 },  // 1.4 times: nearer the side view (1.5) than the turned
            { F_WIDER_H,          true,  2 },  // facing as the frame faces
            { F_WIDEST_H,         true,  3 },
        };
        for (const Case& c : cases)
        {
            wreck->x = 0;
            if (c.mirrored) wreck->control |= OSprites::HFLIP;
            else            wreck->control &= ~OSprites::HFLIP;
            int cm, cw;
            CHECK(body(c.frame, 0x7F, c.mirrored, cm, cw));
            const Seen s = crash_frame(wreck, c.frame);
            CHECK(s.view == c.view);
            CHECK(s.mirror == c.mirrored);
            // The vehicle's body where the Ferrari frame's is (the crash's zoom 0x80 counts as full size), scaled to
            // the vehicle: the Ferrari's straight width to the vehicle's
            int bm, bw;
            CHECK(body(wreck->addr, wreck->zoom, s.mirror, bm, bw));
            const double expect = cm * (double) vw / fw;
            std::printf("crash frame %d pixels%s: view %d, body at %+d (Ferrari's %+d, scaled %+.1f)\n",
                cw, c.mirrored ? " mirrored" : "", s.view, wreck->x + bm, cm, expect);
            CHECK(wreck->x + bm >= expect - 2 && wreck->x + bm <= expect + 2);

            // Drawn again with nothing changed: no second offset
            const int16_t x = wreck->x;
            CHECK(ocarselect.filter(wreck) && wreck->x == x);
            // The game moving the car: the offset follows from its new x
            wreck->x = (int16_t) (x - (x - 0) + 10);   // the game's x was 0, now 10
            CHECK(ocarselect.filter(wreck) && wreck->x == x + 10);
        }

        // The tumble still turns over: upside down, upright, as before, in the view the frame's width gives
        ocrash.crash_type = OCrash::CRASH_FLIP;
        ocrash.spin_control1 = 0;
        ocrash.crash_state = 1;
        crash_frame(wreck, F_CRASH_STRAIGHT_H);
        ocrash.crash_state = 2;
        const Seen t0 = crash_frame(wreck, F_WIDEST_H);
        const Seen t1 = crash_frame(wreck, F_WIDER_H);
        CHECK(t0.view == 3 && t1.view == 2);
        CHECK(t0.upside_down != t1.upside_down);

        // Out of the crash: the game places the car itself again
        ocrash.crash_state = 0;
        ocrash.crash_type = OCrash::CRASH_BUMP;
    }

    std::printf(failures ? "car select crash: %d failures\n" : "car select crash: ok\n", failures);
    return failures ? 1 : 0;
}
