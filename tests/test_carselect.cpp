// The Car Select enhancement (engine/ocarselect.*) against a synthetic ROM whose traffic tables are known: the vehicle
// and colour lists, the frames and sizes drawn for each turn and slope, the wheel palettes, the passengers hidden,
// crash frames replaced, the choice made with the controls and its timeout. No ROM set needed; runs big-endian too.
#include <cstdio>
#include <cstring>

#include "port_null.hpp"
#include "video.hpp"
#include "roms.hpp"
#include "main.hpp"
#include "frontend/config.hpp"
#include "engine/outrun.hpp"
#include "engine/ocarselect.hpp"
#include "engine/oferrari.hpp"
#include "engine/ocrash.hpp"
#include "engine/oinputs.hpp"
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
static void put32(uint32_t a, uint32_t v)
{
    put8(a, v >> 24); put8(a + 1, (v >> 16) & 0xff); put8(a + 2, (v >> 8) & 0xff); put8(a + 3, v & 0xff);
}
// A frame address that says what it is: graphics set, frame slot, slope
static uint32_t fake_frame(int gfx, int frame, int uphill) { return 0x00F00000u | (gfx << 8) | (frame << 4) | uphill; }

// The traffic property table: vehicle sets 3, 1, 5 (in that order of appearance), colours by palette
struct Prop { uint8_t pal, zoom, gfx; };
static const Prop PROPS[OCarSelect::PROPS_ENTRIES] = {
    { 0x40, 4, 3 }, { 0x42, 4, 3 }, { 0x40, 4, 3 }, { 0x44, 4, 3 }, // set 3: 3 colours (one repeated)
    { 0x50, 0, 1 }, { 0x52, 0, 1 },                                 // set 1: 2 colours
    { 0x60, 6, 5 }, { 0x60, 6, 5 }, { 0x60, 6, 5 }, { 0x60, 6, 5 }, // set 5: 1 colour
    { 0x62, 6, 5 }, { 0x62, 6, 5 }, { 0x50, 0, 1 }, { 0x52, 0, 1 },
    { 0x50, 0, 1 }, { 0x54, 0, 1 }, { 0x40, 4, 3 }, { 0x42, 4, 3 }, // set 1 gains 0x54; set 5 has 0x62
    { 0x46, 4, 3 }, { 0x48, 4, 3 },                                 // set 3: 5 colours in all
};

static void press(Input::presses p)
{
    input.keys[p] = true;
    ocarselect.tick();
    input.frame_done();
    input.keys[p] = false;
    ocarselect.tick();
    input.frame_done();
}

int main(int, char**)
{
    // ROMs: zeros, then the traffic tables
    roms.rom0.init(0x40000);
    std::memset(roms.rom0.rom, 0, 0x40000);
    roms.rom0.loaded = true;
    // The world ROM's table addresses (Outrun::select_course also loads tracks, which a blank ROM hasn't)
    roms.rom0p = &roms.rom0;
    outrun.adr.traffic_props = TRAFFIC_PROPS;
    outrun.adr.traffic_data  = TRAFFIC_DATA;
    for (int e = 0; e < OCarSelect::PROPS_ENTRIES; e++)
    {
        const uint32_t p = outrun.adr.traffic_props + e * 8;
        put32(p, 0);
        put8(p + 4, PROPS[e].pal);
        put8(p + 6, PROPS[e].zoom);
        put8(p + 7, PROPS[e].gfx);
    }
    for (int gfx = 0; gfx < 8; gfx++)
        for (int frame = 0; frame < 4; frame++)
            for (int up = 0; up < 2; up++)
                put32(outrun.adr.traffic_data + (gfx << 5) + (frame << 2) + (up ? 0x10 : 0), fake_frame(gfx, frame, up));

    // The text the selector writes needs video RAM
    roms.tiles.init(0x30000);
    roms.sprites.init(0x100000);
    roms.road.init(0x10000);
    std::memset(roms.tiles.rom, 0, 0x30000);
    std::memset(roms.sprites.rom, 0, 0x100000); // no sprite pixels: nothing measures
    std::memset(roms.road.rom, 0, 0x10000);
    config.video.widescreen = 0;
    config.video.hires = 0;
    CHECK(video.init(&roms, &config.video));
    osprites.init();

    // Lists: Ferrari, then sets 1, 3, 5 by number
    ocarselect.choose(0, 0);
    CHECK(ocarselect.vehicles() == 4);
    CHECK(ocarselect.colours(0) == OFerrari::COLOURS);
    CHECK(ocarselect.colours(1) == 3);  // set 1: 0x50 0x52 0x54
    CHECK(ocarselect.colours(2) == 5);  // set 3: 0x40 0x42 0x44 0x46 0x48
    CHECK(ocarselect.colours(3) == 2);  // set 5: 0x60 0x62

    oentry* car = oferrari.spr_ferrari;
    CHECK(car != nullptr);

    // Ferrari (choice 0): nothing changes
    ocarselect.reset();
    ocarselect.active = true;
    CHECK(!ocarselect.custom());
    car->addr = 0x1234;
    CHECK(ocarselect.set_frame(car, 2, false, 0x1234, 9) == 0);
    CHECK(car->addr == 0x1234);
    CHECK(ocarselect.filter(oferrari.spr_pass1));

    // Set 3 (choice 2), colour 2: the Ferrari's turn level and slope, size, wheel palettes. Without sprite data to
    // measure (this ROM has none), the size is the traffic code's alongside size and the vehicle is drawn centred.
    ocarselect.choose(2, 1);
    CHECK(ocarselect.custom());
    car->control &= ~OSprites::HFLIP;
    CHECK(ocarselect.set_frame(car, 0, false, 0x1234, 0) == 0);   // straight ahead, centred
    CHECK(car->addr == fake_frame(3, 1, 0));
    CHECK(car->zoom == OTraffic::scale_zoom(4, 0x7F) && car->zoom == ocarselect.vehicle_zoom());
    CHECK(ocarselect.view() == 0);
    ocarselect.set_frame(car, 0, true, 0x1234, 0);
    CHECK(car->addr == fake_frame(3, 1, 1));
    // The view follows the Ferrari's turn level at once, both ways, with no steps or delay of its own, a step
    // gentler than traffic's (traffic's views show a car beside the player): part turned stays straight, fully
    // turned is the turned view, only a hard skid the rightmost
    ocarselect.set_frame(car, 2, false, 0x1234, 0);
    CHECK(ocarselect.view() == 1 && car->addr == fake_frame(3, 2, 0));
    ocarselect.set_frame(car, 1, false, 0x1234, 0);
    CHECK(ocarselect.view() == 0 && car->addr == fake_frame(3, 1, 0));
    ocarselect.set_frame(car, 3, false, 0x1234, 0);
    CHECK(ocarselect.view() == 2 && car->addr == fake_frame(3, 3, 0));
    ocarselect.set_frame(car, 0, false, 0x1234, 0);
    CHECK(ocarselect.view() == 0 && car->addr == fake_frame(3, 1, 0));
    ocarselect.set_frame(car, 2, false, 0x1234, 0);
    CHECK(ocarselect.view() == 1);
    CHECK(!(car->control & OSprites::HFLIP));
    ocarselect.set_frame(car, 9, false, 0x1234, 0); // clamped: the hardest
    CHECK(car->addr == fake_frame(3, 3, 0));
    CHECK(OCarSelect::view_for(-1) == 0 && OCarSelect::view_for(0) == 0 && OCarSelect::view_for(1) == 0 &&
          OCarSelect::view_for(2) == 1 && OCarSelect::view_for(3) == 2);
    ocarselect.set_palette(car, 0);
    CHECK(car->pal_src == 0x42);
    ocarselect.set_palette(car, 3);
    CHECK(car->pal_src == 0x43);

    // Mirror option
    config.engine.car_select_mirror = true;
    ocarselect.set_frame(car, 1, false, 0x1234, 0);
    CHECK(car->control & OSprites::HFLIP);
    config.engine.car_select_mirror = false;
    car->control &= ~OSprites::HFLIP;

    // The sprite hand-off: our frame passes untouched; passengers hidden; crash frames become the vehicle, turning
    ocarselect.set_frame(car, 0, false, 0x1234, 0);
    ocarselect.set_palette(car, 0);
    const uint32_t ours = car->addr;
    CHECK(ocarselect.filter(car) && car->addr == ours);
    CHECK(!ocarselect.filter(oferrari.spr_pass1));
    CHECK(!ocarselect.filter(oferrari.spr_pass2));
    CHECK(ocarselect.filter(&osprites.jump_table[OSprites::SPRITE_TRAFF1]));
    oferrari.state = OFerrari::FERRARI_END_SEQ;   // the ending: they still get out
    CHECK(ocarselect.filter(oferrari.spr_pass1));
    oferrari.state = 0;

    ocrash.crash_state = 2;
    uint32_t seen[8]; // address, with the mirror in the top bit
    int frames_seen = 0;
    for (int i = 0; i < 6; i++)
    {
        car->addr = 0x00C00000u + i;  // the crash code's Ferrari frame
        car->zoom = 0x80;
        car->pal_src = oferrari.ferrari_pal;
        CHECK(ocarselect.filter(car));
        CHECK((car->addr & 0xFFFF0000u) == 0x00F00000u); // a vehicle frame
        CHECK(((car->addr >> 8) & 0xFF) == 3);
        CHECK(car->zoom == ocarselect.vehicle_zoom()); // 0x80, the car at rest: the vehicle's size
        CHECK(car->pal_src == 0x42);
        seen[frames_seen++] = car->addr | ((car->control & OSprites::HFLIP) ? 0x80000000u : 0);
    }
    for (int i = 1; i < frames_seen; i++) CHECK(seen[i] != seen[i - 1]); // it turns, a view each frame
    const uint32_t held = car->addr;
    CHECK(ocarselect.filter(car) && car->addr == held); // the crash frame not changing: the view holds
    ocrash.crash_state = 0;
    car->addr = 0x00C00099u;                          // ending frame: straight
    CHECK(ocarselect.filter(car) && car->addr == fake_frame(3, 1, 0));
    car->zoom = 0x40;                                 // the crash's zoom out scales the vehicle too
    CHECK(ocarselect.filter(car) && car->zoom == OTraffic::scale_zoom(4, 0x40));

    // The crash sequence draws its own copy of the car (OCrash's sprite, SPRITE_CRASH) with the Ferrari's crash
    // frames: it must be the vehicle too, turning as the crash frames change, and its passengers hidden
    {
        oentry* wreck = ocrash.spr_ferrari;
        CHECK(wreck != nullptr && wreck != car);
        CHECK(!ocarselect.filter(ocrash.spr_pass1));
        CHECK(!ocarselect.filter(ocrash.spr_pass2s));
        ocrash.crash_state = 2;
        uint32_t views[6];
        for (int i = 0; i < 6; i++)
        {
            wreck->addr = 0x00D00000u + i;   // a Ferrari crash frame
            wreck->zoom = 0x80 - i * 8;      // the crash's own zoom
            wreck->pal_src = oferrari.ferrari_pal;
            CHECK(ocarselect.filter(wreck));
            CHECK(((wreck->addr >> 8) & 0xFF) == 3 && (wreck->addr & 0xFFFF0000u) == 0x00F00000u);
            CHECK(wreck->zoom == OTraffic::scale_zoom(4, (0x80 - i * 8) > 0x7F ? 0x7F : (0x80 - i * 8)));
            CHECK(wreck->pal_src == 0x42);
            views[i] = wreck->addr | ((wreck->control & OSprites::HFLIP) ? 0x80000000u : 0);
        }
        for (int i = 1; i < 6; i++) CHECK(views[i] != views[i - 1]);
        // The same frame next tick (the crash code sets it again): the same view, the vehicle's palette kept
        const uint32_t view = wreck->addr;
        wreck->pal_src = oferrari.ferrari_pal;
        CHECK(ocarselect.filter(wreck) && wreck->addr == view && wreck->pal_src == 0x42);
        ocrash.crash_state = 0;
        // Driving the Ferrari: the crash sprite is left alone
        ocarselect.choose(0, 0);
        wreck->addr = 0x00D00042u;
        CHECK(ocarselect.filter(wreck) && wreck->addr == 0x00D00042u);
        CHECK(ocarselect.filter(ocrash.spr_pass1));
        ocarselect.choose(2, 1);
    }

    // Choosing with the controls (the wheel centred: off centre reads as held steering)
    oinputs.input_steering = 0x80; // OInputs::STEERING_CENTRE
    config.engine.player_car = 1;
    config.engine.player_car_colour = 2;
    ocarselect.begin();
    CHECK(ocarselect.selecting && ocarselect.active);
    CHECK(ocarselect.current_vehicle() == 1 && ocarselect.current_colour() == 2); // the last choice
    // The first ticks ignore input: the Start that left the music screen
    input.keys[Input::START] = true;
    ocarselect.tick();
    input.frame_done();
    input.keys[Input::START] = false;
    CHECK(ocarselect.selecting);
    for (int i = 0; i < 12; i++) { ocarselect.tick(); input.frame_done(); }

    press(Input::RIGHT);
    CHECK(ocarselect.current_vehicle() == 2 && ocarselect.current_colour() == 0);
    press(Input::RIGHT);
    press(Input::RIGHT);
    CHECK(ocarselect.current_vehicle() == 0); // wraps to the Ferrari
    press(Input::LEFT);
    CHECK(ocarselect.current_vehicle() == 3);
    press(Input::GEAR1);
    CHECK(ocarselect.current_colour() == 1);
    press(Input::GEAR1);
    CHECK(ocarselect.current_colour() == 0); // set 5 has two
    press(Input::DOWN);
    CHECK(ocarselect.current_colour() == 1);
    press(Input::START);
    CHECK(!ocarselect.selecting);
    CHECK(ocarselect.custom());
    CHECK(config.engine.player_car == 3 && config.engine.player_car_colour == 1);

    // Ferrari colours go to the Ferrari's palette
    ocarselect.begin();
    for (int i = 0; i < 12; i++) { ocarselect.tick(); input.frame_done(); }
    press(Input::RIGHT);   // 3 -> 0
    CHECK(ocarselect.current_vehicle() == 0);
    press(Input::GEAR1);
    press(Input::GEAR1);
    CHECK(config.engine.car_pal == 2);
    CHECK(oferrari.ferrari_pal == OFerrari::PAL_YELLOW);

    // Nobody touches the controls: it goes after 30 seconds of 30 Hz ticks
    int ticks = 0;
    while (ocarselect.selecting && ticks < 2000) { ocarselect.tick(); input.frame_done(); ticks++; }
    CHECK(!ocarselect.selecting);
    CHECK(ticks > 880 && ticks < 905);

    ocarselect.reset();
    CHECK(!ocarselect.custom() && !ocarselect.selecting);

    // Vehicle speeds: the semi truck (set 0) 70% top speed / 50% acceleration, the pickup (set 1) 80/70, the Beetle
    // (set 2) 50/50, the rest as the Ferrari
    CHECK(OCarSelect::performance_of(0).top == 70 && OCarSelect::performance_of(0).accel == 50);
    CHECK(OCarSelect::performance_of(1).top == 80 && OCarSelect::performance_of(1).accel == 70);
    CHECK(OCarSelect::performance_of(2).top == 50 && OCarSelect::performance_of(2).accel == 50);
    CHECK(OCarSelect::performance_of(3).top == 101 && OCarSelect::performance_of(3).accel == 99 &&
          OCarSelect::performance_of(3).steer == 100);                       // BMW
    CHECK(OCarSelect::performance_of(4).top == 101 && OCarSelect::performance_of(4).accel == 102 &&
          OCarSelect::performance_of(4).steer == 97);                        // Corvette
    CHECK(OCarSelect::performance_of(5).top == 99 && OCarSelect::performance_of(5).accel == 100 &&
          OCarSelect::performance_of(5).steer == 103);                       // Porsche
    for (int g = 0; g < 3; g++) CHECK(OCarSelect::performance_of(g).steer == 100);
    {
        ocarselect.active = true;                         // racing in it
        ocarselect.choose(1, 0);                          // set 1: the pickup
        CHECK(ocarselect.custom());
        config.engine.car_performance = false;            // off: as the Ferrari
        CHECK(ocarselect.scale_speed(0x1000000) == 0x1000000 && ocarselect.scale_rev_gain(0x10000) == 0x10000);
        config.engine.car_performance = true;
        CHECK(ocarselect.scale_speed(0x1000000) == 0x1000000 * 80 / 100);
        // Revs climb at 70/80 of the rate, so speed (scaled by 80%) gains at 70% of the Ferrari's
        CHECK(ocarselect.scale_rev_gain(0x10000) == 0x10000 * 70 / 80);
        CHECK(ocarselect.scale_rev_gain(-0x10000) == -0x10000);   // slowing and braking: unchanged
        const int32_t gain = ocarselect.scale_rev_gain(0x80000);
        const int64_t speed_gain = (int64_t) gain * 80 / 100;
        CHECK(speed_gain >= (0x80000 * 70 / 100) - 1 && speed_gain <= (0x80000 * 70 / 100) + 1);
        CHECK(ocarselect.scale_steering(7) == 7);                 // the pickup steers as the Ferrari
        ocarselect.choose(3, 0);                          // set 5: the Porsche
        CHECK(ocarselect.scale_speed(0x1000000) == 0x1000000 * 99 / 100);
        CHECK(ocarselect.scale_rev_gain(0x10000) == 0x10000 * 100 / 99);  // speed gained as fast as the Ferrari
        // Steering 3% more: over 100 ticks of 5 units, 515 (the fractions carried, both ways)
        int moved = 0;
        for (int i = 0; i < 100; i++) moved += ocarselect.scale_steering(5);
        CHECK(moved == 515);
        moved = 0;
        for (int i = 0; i < 100; i++) moved += ocarselect.scale_steering(-5);
        CHECK(moved == -515);
        ocarselect.choose(2, 0);                          // set 3: the BMW, 1% faster, 1% slower to gain speed
        CHECK(ocarselect.scale_speed(0x1000000) == 0x1000000 * 101 / 100);
        CHECK(ocarselect.scale_rev_gain(0x10000) == 0x10000 * 99 / 101);
        CHECK(ocarselect.scale_steering(7) == 7);
        ocarselect.choose(0, 0);                          // the Ferrari: unchanged
        CHECK(ocarselect.scale_speed(0x1000000) == 0x1000000);
        config.engine.car_performance = false;
        ocarselect.reset();
    }

    std::printf(failures ? "car select: %d failures\n" : "car select: ok\n", failures);
    return failures ? 1 : 0;
}
