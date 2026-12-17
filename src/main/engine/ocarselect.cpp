/***************************************************************************
    Car Select (enhancement). See ocarselect.hpp.

    See license.txt for more details.
***************************************************************************/

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "engine/ocarselect.hpp"
#include "engine/outrun.hpp"
#include "engine/oferrari.hpp"
#include "engine/ocrash.hpp"
#include "engine/ohud.hpp"
#include "engine/oinputs.hpp"
#include "engine/otraffic.hpp"
#include "engine/osprites.hpp"
#include "frontend/config.hpp"

OCarSelect ocarselect;

// Ticks of the 30 Hz logic before the choice confirms itself (30 seconds), and before inputs count
// (so the Start that left the music screen doesn't also confirm the car)
static const int TIMEOUT_TICKS = 30 * 30;
static const int INPUT_DELAY   = 10;

// Text rows on the start line: clear of the HUD and of time trial's rows 4 and 7
static const int ROW_TITLE  = 10;
static const int ROW_CAR    = 12;
static const int ROW_COLOUR = 13;
static const int ROW_PERF   = 14;
static const int ROW_HELP1  = 15;
static const int ROW_HELP2  = 16;
static const int TEXT_WIDTH = 32;

// Crash sequences. The vehicles have three rear views (straight, part turned, fully turned) and no crash frames,
// so each kind of crash is made from those views, mirrored and turned over (the sprite hardware can draw a sprite
// upside down). A sequence steps each time the Ferrari's crash animation changes frame, so it keeps that
// animation's pace, and the crash code's own position, height and zoom carry the car along as they would the
// Ferrari.
// toward: face the way the crash goes, as the crash code faces the Ferrari (mirror is then ignored)
struct Pose { int8_t frame; bool mirror; bool upside_down; bool toward; };

// Spin (hitting traffic, or a medium-speed collision): round through every view, one way then the other side
static const Pose SPIN[] =
{
    { 1, false, false }, { 2, false, false }, { 3, false, false }, { 3, true, false }, { 2, true, false }, { 1, true, false },
};
// Flip (hitting scenery fast): side on to the road, facing the way it's crashing, turning over and over in the air
static const Pose TUMBLE[] =
{
    { 3, false, false, true }, { 3, false, true, true },
};
// Down again after a flip: upright, still turned the way it went, as it slides to a stop
static const Pose LANDED[] =
{
    { 3, false, false, true },
};
// Bump (a slow knock): a wobble either side of straight
static const Pose WOBBLE[] =
{
    { 1, false, false }, { 2, false, false }, { 1, false, false }, { 2, true, false },
};

static const Pose* sequence_poses(int kind, int& count)
{
    switch (kind)
    {
        case 1: count = (int) (sizeof(SPIN) / sizeof(SPIN[0]));     return SPIN;
        case 2: count = (int) (sizeof(TUMBLE) / sizeof(TUMBLE[0])); return TUMBLE;
        case 3: count = (int) (sizeof(LANDED) / sizeof(LANDED[0])); return LANDED;
        case 4: count = (int) (sizeof(WOBBLE) / sizeof(WOBBLE[0])); return WOBBLE;
    }
    count = 0;
    return nullptr;
}

OCarSelect::OCarSelect()
{
    active = selecting = built = false;
    count = 1;
    car = colour = 0;
    steer_frac = 0;
    ticks = 0;
    std::memset(&player, 0, sizeof(player));
    std::memset(&crash, 0, sizeof(crash));
    std::memset(list, 0, sizeof(list));
    std::memset(centre, 0, sizeof(centre));
    std::memset(centred, 0, sizeof(centred));
    std::memset(map_fit, 0, sizeof(map_fit));
    std::memset(ferrari_fit, 0, sizeof(ferrari_fit));
    car_zoom = 0x7F;
    slide_num = slide_den = 1;
    fitted = false;
    fitted_car = -1;
    level = 0;
    ferrari_count = 0;
    std::memset(ferrari_frames, 0, sizeof(ferrari_frames));
}

// The vehicles and their colours, from the traffic property table:
//   +4 [Byte] Palette   +6 [Byte] Zoom lookup (size)   +7 [Byte] Traffic type (TRAFFIC_DATA set)
// In the order the graphics sets are numbered.
void OCarSelect::build()
{
    count = 1;
    for (int gfx = 0; gfx < 0x100 && count < MAX_VEHICLES; gfx++)
    {
        Vehicle v;
        std::memset(&v, 0, sizeof(v));
        bool found = false;
        for (int e = 0; e < PROPS_ENTRIES; e++)
        {
            const uint32_t props = outrun.adr.traffic_props + (e << 3);
            if (roms.rom0p->read8(props + 7) != gfx) continue;
            if (!found)
            {
                found = true;
                v.gfx = (uint8_t) gfx;
                v.zoom_lookup = roms.rom0p->read8(props + 6);
            }
            const uint8_t pal = roms.rom0p->read8(props + 4);
            bool have = false;
            for (int c = 0; c < v.colours; c++)
                if (v.pal[c] == pal) have = true;
            if (!have && v.colours < MAX_COLOURS)
                v.pal[v.colours++] = pal;
        }
        if (found) list[count++] = v;
    }
    built = true;
}

// ------------------------------------------------------------------------------------------------
// Vehicle speeds
// ------------------------------------------------------------------------------------------------

OCarSelect::Performance OCarSelect::performance_of(uint8_t gfx)
{
    switch (gfx)
    {
        case 0:  return { 70, 50, 100 };   // Semi truck (lorry)
        case 1:  return { 80, 70, 100 };   // Pickup truck
        case 2:  return { 50, 50, 100 };   // Beetle
        case 3:  return { 101, 99, 100 };  // BMW
        case 4:  return { 101, 102, 97 };  // Corvette
        case 5:  return { 99, 100, 103 };  // Porsche
        default: return { 100, 100, 100 };
    }
}

OCarSelect::Performance OCarSelect::performance() const
{
    if (!config.engine.car_performance || !custom() || car >= count) return { 100, 100, 100 };
    return performance_of(list[car].gfx);
}

int32_t OCarSelect::scale_speed(int32_t speed) const
{
    const Performance p = performance();
    if (p.top == 100) return speed;
    return (int32_t) (((int64_t) speed * p.top) / 100);
}

int32_t OCarSelect::scale_rev_gain(int32_t gain) const
{
    const Performance p = performance();
    if (gain <= 0 || p.accel == p.top) return gain;
    return (int32_t) (((int64_t) gain * p.accel) / p.top);
}

int16_t OCarSelect::scale_steering(int16_t move)
{
    const Performance p = performance();
    if (p.steer == 100) { steer_frac = 0; return move; }
    const int32_t total = (int32_t) move * p.steer + steer_frac;
    steer_frac = total % 100;
    return (int16_t) (total / 100);
}

int OCarSelect::colours(int vehicle) const
{
    if (vehicle <= 0) return OFerrari::COLOURS;
    if (vehicle >= count) return 1;
    return list[vehicle].colours ? list[vehicle].colours : 1;
}

void OCarSelect::choose(int vehicle, int c)
{
    if (!built) build();
    if (vehicle < 0 || vehicle >= count) vehicle = 0;
    if (c < 0 || c >= colours(vehicle)) c = 0;
    car = vehicle;
    colour = c;
    steer_frac = 0;
    config.engine.player_car = car;
    config.engine.player_car_colour = colour;
    if (car == 0) apply_ferrari_colour();
    std::memset(&player, 0, sizeof(player));
    std::memset(&crash, 0, sizeof(crash));
    if (vehicle != fitted_car) fitted = false;
    level = 0; // shown facing straight ahead
}

void OCarSelect::apply_ferrari_colour()
{
    oferrari.set_colour(colour);
}

void OCarSelect::reset()
{
    active = false;
    selecting = false;
}

void OCarSelect::begin()
{
    if (!built) build();
    active = true;
    selecting = true;
    ticks = 0;
    // Start from the last choice; a Ferrari colour set in the handling menu is the Ferrari's start
    const int last_car = config.engine.player_car;
    choose(last_car, last_car == 0 ? config.engine.car_pal : config.engine.player_car_colour);
    draw_text();
}

bool OCarSelect::tick()
{
    if (!selecting) return false;
    ticks++;

    if (ticks > INPUT_DELAY)
    {
        // Steer (wheel or stick flick, D-pad) for the vehicle
        if (input.has_pressed(Input::LEFT) || oinputs.is_analog_l())
            choose(car > 0 ? car - 1 : count - 1, 0);
        else if (input.has_pressed(Input::RIGHT) || oinputs.is_analog_r())
            choose(car + 1 < count ? car + 1 : 0, 0);

        // Gear (or up/down) for the colour
        const int n = colours(car);
        if (input.has_pressed(Input::GEAR1) || input.has_pressed(Input::GEAR2) || input.has_pressed(Input::UP))
            choose(car, colour + 1 < n ? colour + 1 : 0);
        else if (input.has_pressed(Input::DOWN))
            choose(car, colour > 0 ? colour - 1 : n - 1);

        if (input.has_pressed(Input::START) || ticks >= TIMEOUT_TICKS)
        {
            selecting = false;
            clear_text();
            return false;
        }
    }
    draw_text();
    return true;
}

// ------------------------------------------------------------------------------------------------
// Drawing the player's vehicle
// ------------------------------------------------------------------------------------------------

// Traffic frame table (TRAFFIC_DATA): per graphics set, 0x20 bytes
//   +0 straight, +4 straight, +8 right, +C rightmost; +10..+1C the same, uphill
// The traffic code picks the uphill set when the road's rise is under 0x12 (otraffic.cpp).
static uint32_t vehicle_frame(uint8_t gfx, int frame, bool uphill)
{
    const uint32_t entry = (gfx << 5) + (frame << 2) + (uphill ? 0x10 : 0);
    return roms.rom0p->read32(outrun.adr.traffic_data + entry);
}

uint32_t OCarSelect::frame_addr(int frame, bool uphill) const
{
    return vehicle_frame(list[car].gfx, frame, uphill);
}

// The vehicle's size: the traffic code's own size for it when alongside the player
void OCarSelect::fit()
{
    if (fitted) return;
    fitted = true;
    fitted_car = car;
    std::memset(centred, 0, sizeof(centred));
    car_zoom = OTraffic::scale_zoom(list[car].zoom_lookup, 0x7F);

    // The slide scale: the vehicle's straight frame against the Ferrari's straight, level frame
    slide_num = slide_den = 1;
    views_measured = false;
    oentry e;
    std::memset(&e, 0, sizeof(e));
    e.draw_props = oentry::BOTTOM;
    int16_t fl, fr, vl, vr;
    e.addr = roms.rom0p->read32(outrun.adr.sprite_ferrari_frames + 8);
    e.zoom = 0x7F;
    if (!osprites.measure(e, fl, fr)) return;
    e.addr = frame_addr(1, false);
    e.zoom = car_zoom;
    if (!osprites.measure(e, vl, vr)) return;
    slide_num = vr - vl + 1;
    slide_den = fr - fl + 1;

    // Each view's width, for following the Ferrari's crash frames
    view_width[0] = (int16_t) slide_num;
    for (int v = 1; v < 3; v++)
    {
        e.addr = frame_addr(1 + v, false);
        if (!osprites.measure(e, vl, vr)) return;
        view_width[v] = (int16_t) (vr - vl + 1);
    }
    views_measured = true;
}

int OCarSelect::crash_view(int16_t ferrari_width) const
{
    if (!views_measured || slide_den <= 0 || view_width[0] <= 0) return -1;
    // Compare width / straight width, in whole numbers: ferrari_width / slide_den against view_width[v] / view_width[0]
    int best = 0;
    long best_diff = -1;
    for (int v = 0; v < 3; v++)
    {
        const long diff = std::labs((long) ferrari_width * view_width[0] - (long) view_width[v] * slide_den);
        if (best_diff < 0 || diff < best_diff)
        {
            best = v;
            best_diff = diff;
        }
    }
    return best;
}

// x to add so a frame's opaque pixels sit centred on the sprite's x (the Ferrari's frames are offset by their own
// table; traffic frames are drawn for cars beside the player, with the body off centre in the image)
int16_t OCarSelect::centre_of(int frame, bool uphill, bool mirrored, uint32_t addr)
{
    if (!centred[frame][uphill][mirrored])
    {
        centred[frame][uphill][mirrored] = true;
        oentry e;
        std::memset(&e, 0, sizeof(e));
        e.addr = addr;
        e.zoom = car_zoom;
        e.draw_props = oentry::BOTTOM;
        if (mirrored) e.control |= OSprites::HFLIP;
        int16_t left, right;
        centre[frame][uphill][mirrored] = osprites.measure(e, left, right) ? (int16_t) -((left + right) / 2) : 0;
    }
    return centre[frame][uphill][mirrored];
}

uint8_t OCarSelect::zoom(uint8_t base) const
{
    // The crash's zoom, scaled as the traffic code scales this vehicle
    if (base > 0x7F) base = 0x7F;
    return OTraffic::scale_zoom(list[car].zoom_lookup, base);
}

bool OCarSelect::ferrari_centre(uint32_t frame, bool mirrored, int16_t& centre)
{
    int16_t width;
    return ferrari_body(frame, mirrored, centre, width);
}

bool OCarSelect::ferrari_body(uint32_t frame, bool mirrored, int16_t& centre, int16_t& width)
{
    for (int i = 0; i < ferrari_count; i++)
        if (ferrari_frames[i].addr == frame && ferrari_frames[i].mirrored == mirrored)
        {
            centre = ferrari_frames[i].centre;
            width  = ferrari_frames[i].width;
            return ferrari_frames[i].measured;
        }

    oentry e;
    std::memset(&e, 0, sizeof(e));
    e.addr = frame;
    e.zoom = 0x7F; // the Ferrari's zoom
    e.draw_props = oentry::BOTTOM;
    if (mirrored) e.control |= OSprites::HFLIP;
    int16_t left = 0, right = 0;
    const bool measured = osprites.measure(e, left, right);
    centre = measured ? (int16_t) ((left + right) / 2) : 0;
    width  = measured ? (int16_t) (right - left + 1) : 0;
    if (ferrari_count < FERRARI_FRAMES)
        ferrari_frames[ferrari_count++] = { frame, mirrored, measured, centre, width };
    return measured;
}

int16_t OCarSelect::set_frame(oentry* sprite, int turn, bool uphill, uint32_t ferrari_frame, int16_t ferrari_x)
{
    if (!custom()) return 0;
    fit();

    level = view_for(turn);
    const bool ferrari_mirrored = (sprite->control & OSprites::HFLIP) != 0;

    const int frame = 1 + level;
    sprite->addr = frame_addr(frame, uphill);
    sprite->zoom = car_zoom;
    // Traffic frames face right unmirrored, as the Ferrari's do; config.xml's
    // <car_select_mirror>1</car_select_mirror> swaps them if a set turns the other way.
    if (config.engine.car_select_mirror)
        sprite->control ^= OSprites::HFLIP;
    player.addr = sprite->addr;
    player.zoom = sprite->zoom;

    // Where the Ferrari's body would be for this frame (its x offset plus where the body sits in its image), as a
    // shift from the car's centre scaled to the vehicle's size; the vehicle's own body centred there. Without sprite
    // data to measure, centred.
    const bool mirrored = (sprite->control & OSprites::HFLIP) != 0;
    const int16_t to_centre = centre_of(frame, uphill, mirrored, sprite->addr);
    int16_t body;
    if (ferrari_centre(ferrari_frame, ferrari_mirrored, body))
    {
        const int shift = ferrari_x + body;
        const int scaled = (shift * slide_num + (shift >= 0 ? slide_den / 2 : -(slide_den / 2))) / slide_den;
        return (int16_t) (scaled + to_centre);
    }
    return to_centre;
}

int OCarSelect::view_for(int turn)
{
    static const int VIEW[4] = { 0, 0, 1, 2 };
    if (turn < 0) turn = 0;
    if (turn > 3) turn = 3;
    return VIEW[turn];
}

void OCarSelect::set_palette(oentry* sprite, int wheel)
{
    if (!custom()) return;
    sprite->pal_src = list[car].pal[colour] + (wheel & 1);
    player.pal = sprite->pal_src;
}

bool OCarSelect::filter(oentry* sprite)
{
    if (!custom()) return true;

    // The passengers ride in the Ferrari only; in the ending they still get out
    const bool ending = oferrari.state == OFerrari::FERRARI_END_SEQ;
    if (!ending && (sprite == oferrari.spr_pass1 || sprite == oferrari.spr_pass2 ||
                    sprite == ocrash.spr_pass1 || sprite == ocrash.spr_pass2 ||
                    sprite == ocrash.spr_pass1s || sprite == ocrash.spr_pass2s))
        return false;

    // The player's car: frames set by the ending (or by the crash while it was still this sprite)
    if (sprite == oferrari.spr_ferrari)
        swap(sprite, player, ocrash.crash_state != 0);
    // The crash sequence's car: a sprite of its own (SPRITE_CRASH), always the Ferrari's crash frames
    else if (sprite == ocrash.spr_ferrari)
        swap(sprite, crash, true);
    return true;
}

// Which sequence fits the crash under way. A spin from hitting traffic happens with no crash state set.
int OCarSelect::sequence_for(bool crashing) const
{
    if (!crashing) return SEQ_NONE;
    if (ocrash.is_flip_crash())
    {
        if (ocrash.crash_state == 2) return SEQ_TUMBLE;   // in the air
        if (ocrash.crash_state >= 3) return SEQ_LANDED;   // sliding, smoke, the pan back to the road
    }
    if (ocrash.is_bump() && ocrash.crash_state != 0 && ocrash.spin_control1 == 0) return SEQ_WOBBLE;
    return SEQ_SPIN;
}

bool OCarSelect::vflip(const oentry* sprite) const
{
    if (!custom()) return false;
    if (sprite == ocrash.spr_ferrari)   return crash.vflip;
    if (sprite == oferrari.spr_ferrari) return player.vflip;
    return false;
}

// Puts the chosen vehicle in place of a Ferrari frame set elsewhere. In a crash (crashing), it plays the sequence
// for the kind of crash, a pose each time the crash code changes the Ferrari's frame; otherwise (the ending) it
// faces ahead as the code has it facing. The other code's zoom (a crash grows and shrinks the car) is kept, scaled
// to the vehicle's size.
void OCarSelect::swap(oentry* sprite, Track& track, bool crashing)
{
    fit(); // the vehicle's size and views measured (a crash can come before it's drawn driving)
    bool remap = false;
    const int kind = sequence_for(crashing);
    const bool new_kind = kind != track.kind;
    if (new_kind)
    {
        track.kind = kind;
        track.spin = 0;
    }

    if (kind == SEQ_NONE)
        track.x_set = false; // the game places the car itself again

    if (new_kind || sprite->addr != track.addr)
    {
        int frame = 1;
        bool mirror = (sprite->control & OSprites::HFLIP) != 0; // the ending sets its own facing
        bool upside_down = false;
        int count = 0;
        const Pose* poses = sequence_poses(kind, count);
        track.follow = false;
        if (poses)
        {
            // A new frame from the crash code: the next pose
            const uint32_t ferrari_frame = sprite->addr;
            if (sprite->addr != track.addr && sprite->addr != track.last_foreign)
            {
                track.last_foreign = sprite->addr;
                if (!new_kind) track.spin = (track.spin + 1) % count;
            }
            frame = poses[track.spin].frame;
            mirror = poses[track.spin].mirror;
            upside_down = poses[track.spin].upside_down;
            if (poses[track.spin].toward)
                mirror = ocrash.flips_mirrored() != config.engine.car_select_mirror;

            // Following the Ferrari's own crash frame (when it can be measured): the view as wide for the vehicle
            // as the frame is for the Ferrari, facing as it faces, the body where its body is. The tumble's turns
            // over (upside down, upright) stay the sequence's.
            const bool ferrari_mirrored = (sprite->control & OSprites::HFLIP) != 0;
            int16_t fc = 0, fw = 0;
            if (ferrari_frame != track.addr && ferrari_body(ferrari_frame, ferrari_mirrored, fc, fw))
            {
                const int view = crash_view(fw);
                if (view >= 0)
                {
                    frame  = 1 + view;
                    mirror = ferrari_mirrored != config.engine.car_select_mirror;
                    const int scaled = (fc * slide_num + (fc >= 0 ? slide_den / 2 : -(slide_den / 2))) / slide_den;
                    track.x_off  = (int16_t) (scaled + centre_of(frame, false, mirror, frame_addr(frame, false)));
                    track.follow = true;
                }
            }
        }
        sprite->addr = frame_addr(frame, false);
        if (mirror) sprite->control |= OSprites::HFLIP;
        else        sprite->control &= ~OSprites::HFLIP;
        track.vflip = upside_down;
        track.addr = sprite->addr;
        remap = true;
    }
    if (sprite->zoom != track.zoom)
    {
        track.base_zoom = sprite->zoom > 0x7F ? 0x7F : sprite->zoom;
        sprite->zoom = zoom(sprite->zoom);
        track.zoom = sprite->zoom;
    }

    // The body where the Ferrari frame's is, at the crash's zoom, from the x the game gave the sprite
    if (kind != SEQ_NONE)
    {
        const int16_t base = (track.x_set && sprite->x == track.x_out) ? track.x_base : sprite->x;
        const int16_t off  = track.follow ? (int16_t) (track.x_off * track.base_zoom / 0x7F) : 0;
        sprite->x = base + off;
        track.x_base = base;
        track.x_out  = sprite->x;
        track.x_set  = true;
    }
    if (sprite->pal_src != track.pal)
    {
        sprite->pal_src = list[car].pal[colour];
        track.pal = sprite->pal_src;
        remap = true;
    }
    if (remap) osprites.map_palette(sprite);
}

// ------------------------------------------------------------------------------------------------
// The course map
// ------------------------------------------------------------------------------------------------

static bool measure_frame(uint32_t addr, uint8_t zoom, uint8_t draw_props, bool mirrored, int16_t& left, int16_t& right)
{
    oentry e;
    std::memset(&e, 0, sizeof(e));
    e.addr = addr;
    e.zoom = zoom;
    e.draw_props = draw_props;
    if (mirrored) e.control |= OSprites::HFLIP;
    return osprites.measure(e, left, right);
}

int16_t OCarSelect::map_car(oentry* sprite, uint32_t minicar, uint8_t minicar_zoom)
{
    if (!custom()) return 0;

    // The minicar has right, up and down frames; the vehicle has three rear views, one per direction so every turn
    // on the map shows: fully turned for heading right (side on), part turned for heading up (away and to the
    // right), straight for heading down (no front view to use)
    const int dir = minicar == outrun.adr.sprite_minicar_right ? 0 : minicar == outrun.adr.sprite_minicar_down ? 2 : 1;
    const int frame = dir == 0 ? 3 : dir == 1 ? 2 : 1;
    const uint32_t addr = frame_addr(frame, false);
    const bool mirrored = config.engine.car_select_mirror && frame != 1;
    fit_minicar(sprite, minicar, minicar_zoom, addr, mirrored, car, map_fit[dir]);
    const MapFit& f = map_fit[dir];

    sprite->addr = addr;
    sprite->zoom = f.zoom;
    if (mirrored) sprite->control |= OSprites::HFLIP;
    else          sprite->control &= ~OSprites::HFLIP;
    sprite->pal_src = list[car].pal[colour];
    osprites.map_palette(sprite);
    return f.x;
}

int16_t OCarSelect::map_ferrari(oentry* sprite, uint32_t minicar, uint8_t minicar_zoom, uint16_t pal)
{
    // Right: fully turned; up: part turned; down: straight. Level frames (+8), turning right unmirrored.
    const int dir = minicar == outrun.adr.sprite_minicar_right ? 0 : minicar == outrun.adr.sprite_minicar_down ? 2 : 1;
    const uint32_t turn = dir == 0 ? 0x30 : dir == 1 ? 0x18 : 0;
    const uint32_t addr = roms.rom0p->read32(outrun.adr.sprite_ferrari_frames + turn + 8);
    fit_minicar(sprite, minicar, minicar_zoom, addr, false, -1, ferrari_fit[dir]);
    const MapFit& f = ferrari_fit[dir];

    sprite->addr = addr;
    sprite->zoom = f.zoom;
    sprite->control &= ~OSprites::HFLIP;
    sprite->pal_src = pal;
    osprites.map_palette(sprite);
    return f.x;
}

// The zoom giving a frame (addr) the minicar's width, and the x offset matching their centres; kept in f for the
// same frame, minicar and key (the vehicle)
void OCarSelect::fit_minicar(oentry* sprite, uint32_t minicar, uint8_t minicar_zoom, uint32_t addr, bool mirrored,
                             int key, MapFit& f)
{
    if (!f.valid || f.vehicle != key || f.minicar != minicar)
    {
        f.valid = true;
        f.vehicle = key;
        f.minicar = minicar;
        f.zoom = minicar_zoom >= 0x20 ? (uint8_t) (minicar_zoom / 3) : minicar_zoom; // without sprite data
        f.x = 0;

        // The minicar's width and centre; the zoom giving the vehicle the same width; the offset matching centres
        int16_t ml, mr;
        if (measure_frame(minicar, minicar_zoom, sprite->draw_props, (sprite->control & OSprites::HFLIP) != 0, ml, mr))
        {
            const int target = mr - ml + 1;
            int lo = 1, hi = 0xFF;
            int16_t l, r;
            while (lo < hi)
            {
                const int mid = (lo + hi) / 2;
                if (measure_frame(addr, (uint8_t) mid, sprite->draw_props, mirrored, l, r) && r - l + 1 >= target)
                    hi = mid;
                else
                    lo = mid + 1;
            }
            f.zoom = (uint8_t) lo;
            if (measure_frame(addr, f.zoom, sprite->draw_props, mirrored, l, r))
                f.x = (int16_t) ((ml + mr) / 2 - (l + r) / 2);
        }
    }
}

// ------------------------------------------------------------------------------------------------
// Text
// ------------------------------------------------------------------------------------------------

static void text_line(int row, const char* text, uint16_t pal)
{
    // Padded to the full width, so a shorter line covers a longer one before it
    char line[TEXT_WIDTH + 1];
    std::memset(line, ' ', TEXT_WIDTH);
    line[TEXT_WIDTH] = 0;
    int len = (int) std::strlen(text);
    if (len > TEXT_WIDTH) len = TEXT_WIDTH;
    std::memcpy(line + (TEXT_WIDTH - len) / 2, text, (size_t) len);
    ohud.blit_text_new((40 - TEXT_WIDTH) / 2, row, line, pal);
}

void OCarSelect::draw_text()
{
    char text[TEXT_WIDTH + 1];
    text_line(ROW_TITLE, "CHOOSE YOUR CAR", OHud::PINK);
    if (car == 0)
        std::snprintf(text, sizeof text, "< FERRARI >");
    else
        std::snprintf(text, sizeof text, "< VEHICLE %d OF %d >", car, count - 1);
    text_line(ROW_CAR, text, OHud::GREEN);
    std::snprintf(text, sizeof text, "COLOUR %d OF %d", colour + 1, colours(car));
    text_line(ROW_COLOUR, text, OHud::GREY);
    const Performance p = config.engine.car_performance && car > 0 ? performance_of(list[car].gfx)
                                                                   : Performance{100, 100, 100};
    // Against the Ferrari (100), e.g. "SPEED 101 ACCEL 101 STEER 98 PCT" (no '+' in the arcade font)
    // ("PCT" left off if it wouldn't fit the line)
    char stats[48] = "";
    if (p.top != 100 || p.accel != 100 || p.steer != 100)
    {
        std::snprintf(stats, sizeof stats, "SPEED %d ACCEL %d STEER %d PCT", p.top, p.accel, p.steer);
        if (std::strlen(stats) > TEXT_WIDTH) stats[std::strlen(stats) - 4] = 0;
    }
    std::snprintf(text, sizeof text, "%.32s", stats);
    text_line(ROW_PERF, text, OHud::GREY);
    text_line(ROW_HELP1, "STEER CAR - GEAR COLOUR", OHud::GREY);
    const int seconds = (TIMEOUT_TICKS - ticks) / 30;
    std::snprintf(text, sizeof text, "START TO RACE  %2d", seconds < 0 ? 0 : seconds);
    text_line(ROW_HELP2, text, OHud::GREY);
}

void OCarSelect::clear_text()
{
    const int rows[] = { ROW_TITLE, ROW_CAR, ROW_COLOUR, ROW_PERF, ROW_HELP1, ROW_HELP2 };
    for (int row : rows) text_line(row, "", OHud::GREY);
}
