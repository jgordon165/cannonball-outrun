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

    // The player's car sprite this tick. steer: the Ferrari code's steering for its frame choice, -0x20 (full left)
    // to 0x20 (full right), 0 at a standstill; OFerrari has set HFLIP for left. uphill: the road ahead climbs.
    // Returns the x offset to draw it at: the frame's opaque pixels centred, plus a lean with the steering.
    int16_t set_frame(oentry* sprite, int steer, bool uphill);
    // The palette, with the wheel animation (0 or 1) traffic cycles through
    void set_palette(oentry* sprite, int wheel);

    // Called for every sprite on its way to the screen (OSprites::do_spr_order_shadows).
    // Returns false for a sprite not to draw. Puts the chosen vehicle in place of a
    // Ferrari frame set elsewhere (the crash and ending sequences).
    bool filter(oentry* sprite);

    // Whether to draw a sprite upside down: the chosen vehicle tumbling in a flip crash (OSprites::build_hwsprite)
    bool vflip(const oentry* sprite) const;

    // The course map's car (OMap's minicar) as the chosen vehicle. minicar: the frame the map chose (its right, up
    // or down frame), drawn at minicar_zoom. Sets the sprite's frame, zoom, facing and colour; returns the x offset
    // that puts the vehicle's pixels where the minicar's would be. The vehicle is shrunk to the minicar's width.
    int16_t map_car(oentry* sprite, uint32_t minicar, uint8_t minicar_zoom);

    // The turning view shown (0 straight, 1 right, 2 rightmost) and the zoom the vehicle is drawn at
    int view() const { return level; }
    uint8_t vehicle_zoom() const { return car_zoom; }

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
    int ticks;

    // Size (the traffic code's alongside size) and centring (measured with the sprite renderer) for the current vehicle
    uint8_t car_zoom;
    bool fitted;
    int fitted_car;
    int16_t centre[4][2][2]; // [frame][uphill][mirrored]: x to add to centre its opaque pixels
    bool centred[4][2][2];

    // Turning: the view shown steps towards the steering's one view at a time
    int level;
    int level_ticks;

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
