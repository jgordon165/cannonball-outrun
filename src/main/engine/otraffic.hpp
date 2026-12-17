/***************************************************************************
    Traffic Routines.

    - Traffic spawning.
    - Traffic logic, lane changing & movement.
    - Collisions.
    - Traffic panning and volume control to pass to sound program.

    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#pragma once

#include "outrun.hpp"

class OTraffic
{
public:
    // AI: Set to denote enemy traffic is close to car.
    uint8_t ai_traffic;

    // Set to denote we should go to LHS of road on bonus
    uint8_t bonus_lhs;

    // Logic for traffic based on road split
    int8_t traffic_split;

    // Denotes Collision With Other Traffic
    //
    // 0 = No Collision
    // 1 = Init Collision Sequence
    // 2 = Collision Sequence In Progress
    uint16_t collision_traffic;

    uint16_t collision_mask;

    OTraffic(void);
    ~OTraffic(void);
    void init();
    void init_stage1_traffic();
    void tick();
    void disable_traffic();
    void set_max_traffic();
    void traffic_logic();
    void traffic_sound();

    // A vehicle's zoom from its size class (traffic props +6) and the zoom of its depth (0..0x7F)
    static uint8_t scale_zoom(uint8_t zoom_lookup, uint16_t road_priority);

    // 2 player mode: the other player's car on this player's road, as traffic (drawn in its own look, run into
    // as traffic is, and taken into account by the traffic around it)
    struct Rival
    {
        bool show;           // on the same road
        int64_t distance;    // its road position less this player's (ORoad::road_pos units): ahead > 0
        int16_t car_x;       // its OInitEngine::car_x_pos
        uint16_t speed;      // its OInitEngine::car_increment >> 16
        uint32_t addr;       // its car's sprite: frame, palette, facing, zoom as drawn at its own place
        uint16_t pal;
        bool hflip;
        uint8_t zoom;
        bool ferrari;        // the Ferrari (its frames have only their largest size), not a Car Select vehicle
        const char* tag;     // shown above it on this player's screen ("1P", "2P"), or NULL
    };
    void tick_rival(const Rival& r);
    // Below this zoom the other player's Ferrari is shrunk past the arcade hardware's quarter (hwsprites'
    // EXTENDED_ZOOM), on to the horizon
    static const uint8_t RIVAL_MIN_ZOOM = 0x20;
    // The last tick_rival's new collision: 0 none, -1 the other car was on this player's left, 1 on the right
    // The tag above the other player's car: the two text cells it's written over (their address, what they held
    // and what the tag put there), put back as the car moves
    bool tag_shown;
    uint32_t tag_addr;
    uint16_t tag_under[2], tag_text[2];
    void tag_clear();
    void tag_draw(const oentry* sprite, const char* tag);
    int8_t rival_hit;
    // This player's car bumped by the other's (it ran into this one): a skid away from the side it came from
    void rival_bumped(int8_t from_side);
    // The start line's traffic (init_stage1_traffic, waiting on the right-hand road) moved further down the
    // road by this distance (road_pos units), their spacing kept: the 2 player mode's player 2 starts on that side
    void push_start_traffic(int64_t distance);
    void hide_rival();
    // Depth (z >> 16, 0x200 at the player's car) of a car the distance ahead: traffic closes on the player as
    // z * (speed difference) / 2048 a tick while the road moves CAR_BASE_INC * speed, so depth falls by e for
    // every CAR_BASE_INC * 2048 of road
    static int32_t rival_depth(int64_t distance);
    // How far behind the other car is still shown alongside (a car's length or so: road_pos units)
    static const int32_t RIVAL_ALONGSIDE = 0x12F * 2048 / 4;

private:
	// -------------------------------------------------------------------------
	// Function Holders
	// -------------------------------------------------------------------------
    enum
    {
        TRAFFIC_INIT = 0x10,       // Initalize Traffic Object
        TRAFFIC_ENTRY = 0x11,      // First 0x80 Positions Of Road
        TRAFFIC_TICK = 0x12        // Tick Normally
    };

    // Onscreen traffic objects
    oentry* traffic_adr[10]; // 8 traffic, the 2 player mode's other player, spare

    uint8_t rival_fx;

    // Maximum number of on-screen enemies
    uint8_t max_traffic;

    // Total speed of all traffic combined
    int16_t traffic_speed_total;

    // Average speed of traffic. Used to control wheel frames of traffic sprites.
    int16_t traffic_speed_avg;

    // Traffic Palette Cycle. This alternates between 0 and 1.
    // Essentially changes the palette, so that the wheels on the traffic appear to be in motion.
    uint8_t traffic_pal_cycle;

    // Number of traffic spawned
    int16_t traffic_count;

    // +1E [Word] Spawn Tick Counter. Used as a somewhat unrandom way of spawning cars.
    int16_t spawn_counter;

    // +20 [Word] Left Hand / Right Hand Spawn Control. Controls where next car should spawn.
    int16_t spawn_location;

    // +22 [Word] Wheel Animation Reset Value
    int16_t wheel_reset;

    // +24 [Word] Wheel Animation Counter
    int16_t wheel_counter;

    void spawn_car(oentry* sprite);
    void spawn_traffic();
    void tick_spawned_sprite(oentry* sprite);
    void move_spawned_sprite(oentry* sprite);
    void update_props(oentry* sprite);
    void set_zoom_lookup(oentry* sprite);
    void calculate_avg_speed(uint16_t);
    void check_collision(oentry* sprite);
};

extern OTraffic otraffic;