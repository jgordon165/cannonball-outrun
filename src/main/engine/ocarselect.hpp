/***************************************************************************
    Car Select (enhancement).

    Drive one of the traffic vehicles instead of the Ferrari. With
    config.engine.car_select on, the start line holds after music selection
    while the player picks a vehicle and a colour; the countdown starts once
    they confirm.

    The vehicles and their colours come from the ROM's traffic property
    table (TRAFFIC_PROPS): every entry names a graphics set (+7) and a
    palette (+4), so a vehicle's colours are the palettes its entries use.
    Choice 0 is the Ferrari, with Cannonball's existing car colours.

    The chosen vehicle is drawn with its traffic frames: straight, right and
    rightmost (mirrored for left), flat and uphill, scaled as traffic is when
    alongside the player. The Ferrari's handling and collision box are
    unchanged. The passengers are hidden, except in the ending, where they
    still step out of the car.

    See license.txt for more details.
***************************************************************************/

#pragma once

#include "stdint.hpp"

struct oentry;

class OCarSelect
{
public:
    // Traffic property table entries (TRAFFIC_PROPS, 8 bytes each)
    static const int PROPS_ENTRIES = 0x14;
    static const int MAX_VEHICLES  = 12;
    static const int MAX_COLOURS   = 8;

    // True from confirming until the game ends: the player drives cars[car]
    bool active;
    // True while the start line is held for the choice
    bool selecting;

    OCarSelect();

    // Back to the Ferrari (attract mode, the start of a new game)
    void reset();
    // Start line loaded: hold it for the choice (config.engine.car_select on)
    void begin();
    // Once per logic tick while selecting. Returns false once the player confirmed.
    bool tick();

    // Is the player in a traffic vehicle (not the Ferrari)?
    bool custom() const { return active && car > 0; }

    // The player's car sprite this tick, following the Ferrari's frame as OFerrari chose it:
    //   turn           the Ferrari's turn level: 0 straight, 1 part turned, 2 fully turned, 3 a hard skid
    //                  (HFLIP set for left); shown as view_for(turn)
    //   uphill         the road ahead climbs (the vehicle's uphill frames)
    //   ferrari_frame  the Ferrari frame it would draw, and ferrari_x the x offset it would draw it at
    // Returns the x offset for the vehicle: the Ferrari body's shift from the car's centre for this frame, scaled to
    // the vehicle's size (so a smaller car slides the same amount relative to its width), then the vehicle's own
    // body centred on that. Dead centre straight ahead.
    int16_t set_frame(oentry* sprite, int turn, bool uphill, uint32_t ferrari_frame, int16_t ferrari_x);
    // The palette, with the wheel animation (0 or 1) traffic cycles through
    void set_palette(oentry* sprite, int wheel);

    // Called for every sprite on its way to the screen (OSprites::do_spr_order_shadows).
    // Returns false for a sprite not to draw. Puts the chosen vehicle in place of a
    // Ferrari frame set elsewhere (the crash and ending sequences).
    bool filter(oentry* sprite);

    // Whether to draw a sprite upside down: the chosen vehicle tumbling in a flip crash (OSprites::build_hwsprite)
    bool vflip(const oentry* sprite) const;

    // The course map's car (OMap's minicar) as the chosen vehicle. minicar: the frame the map chose (its right, up
    // or down frame), drawn at minicar_zoom; each direction has its own view of the vehicle (full turn, part turn,
    // straight), so it changes with every change of direction as the minicar does. Sets the sprite's frame, zoom, facing and colour; returns the x offset
    // that puts the vehicle's pixels where the minicar's would be. The vehicle is shrunk to the minicar's width.
    int16_t map_car(oentry* sprite, uint32_t minicar, uint8_t minicar_zoom);
    // The same for the Ferrari in another colour (palette pal, OFerrari::ferrari_pal), whose minicar is always red:
    // its own turning frames, shrunk to the minicar's width (the 2 player mode's results map)
    int16_t map_ferrari(oentry* sprite, uint32_t minicar, uint8_t minicar_zoom, uint16_t pal);

    // The turning view shown (0 straight, 1 right, 2 rightmost) and the zoom the vehicle is drawn at
    int view() const { return level; }
    // The view for a Ferrari turn level (set_frame's turn). Traffic's views are chosen by how far to the side of the
    // player a car is (turned frames from 0x10 off, rightmost from 0x30), so they show far more of its side than
    // the Ferrari's turning frames show of its: a step gentler. Straight and part turned: straight; fully turned:
    // turned; only a hard skid: the rightmost.
    static int view_for(int turn);
    // The centre of a Ferrari frame's body relative to its x, as measured (false if it couldn't be)
    bool ferrari_centre(uint32_t frame, bool mirrored, int16_t& centre);
    // The same, with the width of its body (its opaque pixels) at full size
    bool ferrari_body(uint32_t frame, bool mirrored, int16_t& centre, int16_t& width);
    // In a crash: the vehicle's view (0 straight, 1 turned, 2 rightmost) whose width against its straight view's
    // is nearest a Ferrari frame's body width against the straight Ferrari's (the wider, the more of its side
    // shows); -1 if the frames couldn't be measured
    int crash_view(int16_t ferrari_width) const;
    uint8_t vehicle_zoom() const { return car_zoom; }

    // Vehicle speeds (config.engine.car_performance): the chosen vehicle's top speed, acceleration and steering, as
    // percentages of the Ferrari's. By traffic graphics set, in the ROM's order (Lorry, Pickup, Beetle, BMW,
    // Corvette, Porsche): the semi truck 70/50/100, the pickup 80/70/100, the Beetle 50/50/100, the BMW
    // 101/99/100, the Corvette 101/102/97, the Porsche 99/100/103 (the Ferrari 100/100/100).
    struct Performance { int top, accel, steer; };
    static Performance performance_of(uint8_t gfx);
    // What the player drives now: 100/100/100 unless the option is on and they're in a traffic vehicle
    Performance performance() const;
    // OFerrari::move's speed (car_increment units) from revs: scaled to the top speed (after the Ferrari's own
    // limit, so a top speed over 100 goes past it)
    int32_t scale_speed(int32_t speed) const;
    // OFerrari::move's rev gain while accelerating: speed is scaled by top, so revs climb at accel / top of the
    // Ferrari's rate to gain speed at accel of its rate
    int32_t scale_rev_gain(int32_t gain) const;
    // OFerrari's sideways movement this tick from steering: scaled by steer, the fractions carried to the next tick
    // (moves are a few units a tick, so 2% would otherwise round away)
    int16_t scale_steering(int16_t move);

    // Choices, for tests and the HUD
    int vehicles() const { return count; }
    int colours(int vehicle) const;
    int current_vehicle() const { return car; }
    int current_colour() const { return colour; }
    void choose(int vehicle, int colour);

private:
    struct Vehicle
    {
        uint8_t gfx;          // TRAFFIC_DATA set (props +7)
        uint8_t zoom_lookup;  // size class (props +6)
        uint8_t colours;
        uint8_t pal[MAX_COLOURS];
    };

    Vehicle list[MAX_VEHICLES]; // [0] unused: the Ferrari
    int count;                  // choices, Ferrari included
    bool built;

    int car, colour;
    int32_t steer_frac; // scale_steering's remainder (hundredths of a unit)
    int ticks;

    // Size (the traffic code's alongside size) and centring (measured with the sprite renderer) for the current vehicle
    uint8_t car_zoom;
    // The Ferrari's sideways shift as it turns, scaled to this vehicle: its straight frame's visible width over the
    // Ferrari's (1/1 when they couldn't be measured)
    int slide_num, slide_den;
    // The vehicle's views' body widths at its size (index: view), measured with the slide scale
    int16_t view_width[3];
    bool views_measured;
    bool fitted;
    int fitted_car;
    int16_t centre[4][2][2]; // [frame][uphill][mirrored]: x to add to centre its opaque pixels
    bool centred[4][2][2];

    // The view shown (view_for the Ferrari's turn level)
    int level;

    // Ferrari frames measured so far: where their bodies sit
    struct FerrariFrame
    {
        uint32_t addr;
        bool mirrored;
        bool measured;
        int16_t centre;
        int16_t width;
    };
    // Every turn, incline and wheel frame both ways round, and the crash's frames
    static const int FERRARI_FRAMES = 192;
    FerrariFrame ferrari_frames[FERRARI_FRAMES];
    int ferrari_count;

    // What filter() last made a sprite, to spot frames set elsewhere: the player's car
    // (OFerrari's sprite) and the crash sequence's own copy of it (OCrash's sprite)
    struct Track
    {
        uint32_t addr;
        uint8_t zoom;
        uint16_t pal;
        uint32_t last_foreign;
        int spin;
        int kind;    // the crash sequence playing (Sequence)
        bool vflip;  // drawn upside down
        // Following the Ferrari's crash frame: the vehicle's body moved to where that frame's body is (x_off at full
        // size, scaled by the crash's zoom base_zoom), from the x the game gave the sprite (x_base; x_out is the
        // x it was left at, so the offset is never added twice)
        bool follow;
        int16_t x_off;
        uint8_t base_zoom;
        bool x_set;
        int16_t x_base, x_out;
    };
    Track player, crash;

    // Crash sequences for the vehicles, which have no crash frames of their own (ocarselect.cpp)
    enum Sequence { SEQ_NONE, SEQ_SPIN, SEQ_TUMBLE, SEQ_LANDED, SEQ_WOBBLE };
    int sequence_for(bool crashing) const;

    void swap(oentry* sprite, Track& track, bool turning);

    // map_car's size and placement per map direction (right, up, down), for one vehicle
    struct MapFit
    {
        bool valid;
        int vehicle;
        uint32_t minicar;
        uint8_t zoom;
        int16_t x;
    };
    MapFit map_fit[3];
    MapFit ferrari_fit[3];
    void fit_minicar(oentry* sprite, uint32_t minicar, uint8_t minicar_zoom, uint32_t addr, bool mirrored, int key,
                     MapFit& f);

    void build();
    void fit();
    int16_t centre_of(int frame, bool uphill, bool mirrored, uint32_t addr);
    uint32_t frame_addr(int frame, bool uphill) const;
    uint8_t zoom(uint8_t base) const;
    void apply_ferrari_colour();
    void draw_text();
    void clear_text();
};

extern OCarSelect ocarselect;
