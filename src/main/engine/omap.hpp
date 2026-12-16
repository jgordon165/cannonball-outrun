/***************************************************************************
    Course Map Logic & Rendering. 
    
    This is the full-screen map that is displayed at the end of the game. 
    
    The logo is built from multiple sprite components.
    
    The course map itself is made up of sprites and pieced together. 
    It's not a tilemap.
    
    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#pragma once

#include "outrun.hpp"

class OMap
{
public:
    // Load Sprites Needed for Course Map
    bool init_sprites;

    OMap(void);
    ~OMap(void);

    void init();
    void tick();
    void blit();
    void load_sprites();
    void draw_course_map();
    void position_ferrari(uint8_t index);

    // 2 player mode: player 2's car on the map too, following player 2's route (set before the map starts)
    struct Route
    {
        uint16_t routes[8];  // OStats::routes
        int8_t cur_stage;    // OStats::cur_stage
        uint32_t road_pos;   // ORoad::road_pos
        bool split_road;     // OInitEngine::rd_split_state set (in the road split at the end of a stage)
    };
    void set_rival(const Route& route);
    void clear_rival();
    // The sprite (jump table entry) player 2's car is drawn with: the one after the map's pieces
    static const uint8_t SPRITE_RIVAL = 0x3D;

private:
    // Total sprite pieces that comprise course map. 3c
    const static uint8_t MAP_PIECES = 0x3C;

    uint8_t map_state;

    enum
    {
        MAP_INIT  = 0,
        // Do Route [Note map is displayed from this point on]
        MAP_ROUTE = 0x4,
        // Do Final Segment Of Route [Car still moving]
        MAP_ROUTE_FINAL = 0x08,
        // Route Concluded
        MAP_ROUTE_DONE = 0x0C,
        // Init Delay Counter For Map Display
        MAP_INIT_DELAY = 0x10,
        // Display Map
        MAP_DISPLAY = 0x14,
        // Clear Course Map
        MAP_CLEAR = 0x18,
    };

    // Direction to move on mini-map

    // Bit 0: 0 = Up   (Left Route)
    //        1 = Down (Right Route)
    uint8_t map_route;

    // Minimap Position (Per Segment Basis)
    int16_t map_pos;

    // Minimap Position (Final Segment)
    int16_t map_pos_final;

    // Map Delay Counter
    int16_t map_delay;

    // Stage counter for course map screen. [Increments]
    int16_t map_stage1;

    // Stage counter for course map screen. [Decrements]
    // Loaded with stage, then counts down as course map logic runs.
    int16_t map_stage2;

    // Minicar Movement Enabled (set = enabled)
    uint8_t minicar_enable;

    // The minicar as the game sets it (frame, zoom, colour, facing), kept apart from what Car Select draws in its
    // place, and the x offset Car Select added (taken off before the minicar moves on)
    uint32_t minicar_frame;
    uint8_t minicar_zoom;
    uint16_t minicar_pal;
    uint8_t minicar_control;
    int16_t minicar_adjust;

    void draw_horiz_end(oentry*);
    void draw_vert_bottom(oentry*);
    void draw_vert_top(oentry*);
    void draw_piece(oentry*, uint32_t);
    void do_route_final();
    void end_route();
    void init_map_delay();
    void map_display();
    void move_mini_car(oentry*);  ;

    // Player 2's car: its progress along its route, as the minicar's above, and its look
    bool rival;
    Route rival_route;
    enum { R_INIT, R_ROUTE, R_FINAL, R_DONE, R_FINISHED };
    struct Runner
    {
        uint8_t state;
        uint8_t route;
        int16_t pos, pos_final;
        int16_t stage1, stage2;
        uint8_t enable;
        uint32_t frame;
        uint8_t zoom;
        uint16_t pal;
        uint8_t control;
        int16_t adjust;
    } runner;
    bool rival_running() const { return rival && runner.state != R_FINISHED; }
    void rival_tick();
    void rival_final();
    void rival_end();
    void move_rival(oentry*);
};

extern OMap omap;