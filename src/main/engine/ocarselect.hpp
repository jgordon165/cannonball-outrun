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

    // The player's car sprite this tick, from the Ferrari code's choices:
    //   turn      0 straight, 1 right, 2 rightmost (OFerrari sets HFLIP for left)
    //   uphill    whether the road ahead climbs (the traffic's incline frames)
    void set_frame(oentry* sprite, int turn, bool uphill);
    // The palette, with the wheel animation (0 or 1) traffic cycles through
    void set_palette(oentry* sprite, int wheel);

    // Called for every sprite on its way to the screen (OSprites::do_spr_order_shadows).
    // Returns false for a sprite not to draw. Puts the chosen vehicle in place of a
    // Ferrari frame set elsewhere (the crash and ending sequences).
    bool filter(oentry* sprite);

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

    // What filter() last made a sprite, to spot frames set elsewhere: the player's car
    // (OFerrari's sprite) and the crash sequence's own copy of it (OCrash's sprite)
    struct Track
    {
        uint32_t addr;
        uint8_t zoom;
        uint16_t pal;
        uint32_t last_foreign;
        int spin;
    };
    Track player, crash;

    void swap(oentry* sprite, Track& track, bool turning);

    void build();
    uint32_t frame_addr(int frame, bool uphill) const;
    uint8_t zoom(uint8_t base) const;
    void apply_ferrari_colour();
    void draw_text();
    void clear_text();
};

extern OCarSelect ocarselect;
