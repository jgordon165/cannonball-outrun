/***************************************************************************
    Course Map Logic & Rendering. 
    
    This is the full-screen map that is displayed at the end of the game. 
    
    The logo is built from multiple sprite components.
    
    The course map itself is made up of sprites and pieced together. 
    It's not a tilemap.
    
    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#include <cstring>
#include "engine/otwoplayer.hpp"
#include "engine/ocarselect.hpp"
#include "engine/oferrari.hpp"
#include "engine/omap.hpp"
#include "engine/otiles.hpp"
#include "engine/otraffic.hpp"
#include "engine/ostats.hpp"

OMap omap;

// Position of Ferrari in Jump Table
const uint8_t SPRITE_FERRARI = 25;

OMap::OMap(void)
{
    minicar_enable  = 0;
    minicar_frame   = 0;
    minicar_zoom    = 0;
    minicar_pal     = 0;
    minicar_control = 0;
    minicar_adjust  = 0;
    rival           = false;
    memset(&rival_route, 0, sizeof(rival_route));
    memset(&runner, 0, sizeof(runner));
}


OMap::~OMap(void)
{
}

void OMap::init()
{
    oferrari.car_ctrl_active = false; // -1
    video.clear_text_ram();
    osprites.disable_sprites();
    otraffic.disable_traffic();
    osprites.clear_palette_data();
    oinitengine.car_increment = 0;
    oferrari.car_inc_old      = 0;
    osprites.spr_cnt_main     = 0;
    osprites.spr_cnt_shadow   = 0;
    oroad.road_ctrl           = ORoad::ROAD_BOTH_P0;
    oroad.horizon_base        = ORoad::HORIZON_OFF;
    otiles.fill_tilemap_color(0xABD); //  Paint pinkish colour on tilemap 16
    init_sprites = true;
}

// Process route through levels
// Process end position on final level
// Source: 0x345E
void OMap::tick()
{
    // 60 FPS Code to simply render sprites
    if (!outrun.tick_frame)
    {
        blit();
        return;
    }

    // Initialize Course Map Sprites if necessary
    if (init_sprites)
    {
        load_sprites();
        init_sprites = false;
        return;
    }

    switch (map_state)
    {
        // Initialise Route Info
        case MAP_INIT:
            video.sprite_layer->set_x_clip(false); // Don't clip the area in wide-screen mode
            map_route  = roms.rom0.read8(MAP_ROUTE_LOOKUP + ostats.routes[1]);
            map_pos    = 0;
            map_stage1 = 0;
            map_stage2 = ostats.cur_stage;
            if (map_stage2 > 0)
                map_state = MAP_ROUTE;
            else
            {
                map_state = MAP_ROUTE_FINAL;
                do_route_final();
                break;
            }

        // Do Route [Note map is displayed from this point on]
        case MAP_ROUTE:
            if (++map_pos > 0x1B)
            {
                if (--map_stage2 <= 0)
                {   //map_end_route
                    map_pos = 0;
                    map_stage1++;
                    uint16_t route_info = ostats.routes[1 + map_stage1];
                    if (route_info)
                    {
                        map_route = roms.rom0.read8(MAP_ROUTE_LOOKUP + route_info);                      
                    }
                    else
                    {
                        map_route = roms.rom0.read8(MAP_ROUTE_LOOKUP + ostats.routes[0 + map_stage1] + 0x10);
                    }

                    map_state = MAP_ROUTE_FINAL;
                    do_route_final();
                }
                else
                {
                    map_pos = 0;
                    map_stage1++;
                    map_route = roms.rom0.read8(MAP_ROUTE_LOOKUP + ostats.routes[1 + map_stage1]);
                }
            }
            break;
        
        // Do Final Segment Of Route [Car still moving]
        case MAP_ROUTE_FINAL:
            do_route_final();
            break;

        // Route Concluded       
        case MAP_ROUTE_DONE:
            end_route();
            break;
        
        // Init Delay Counter For Map Display (2 player mode: once player 2's car has arrived too)
        case MAP_INIT_DELAY:
            if (!rival_running())
                init_map_delay();
            break;

        // Display Map
        case MAP_DISPLAY:
            map_display();
            break;

        // Clear Course Map        
        case MAP_CLEAR:
            outrun.init_best_outrunners();
            return;
    }

    if (rival)
        rival_tick();

    draw_course_map();
}

// Render sprites only. No Logic
void OMap::blit()
{
    for (uint8_t i = 0; i <= MAP_PIECES; i++)
    {
        oentry* sprite = &osprites.jump_table[i];
        if (sprite->control & OSprites::ENABLE)
            osprites.do_spr_order_shadows(sprite);
    }
    if (rival)
        osprites.do_spr_order_shadows(&osprites.jump_table[SPRITE_RIVAL]);
}

void OMap::draw_course_map()
{
    oentry* sprite = osprites.jump_table;

    // Draw Road Components
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_vert_bottom(sprite++);
    draw_vert_top   (sprite++);
    draw_horiz_end  (sprite++);
    draw_horiz_end  (sprite++);
    draw_horiz_end  (sprite++);
    draw_horiz_end  (sprite++);
    draw_horiz_end  (sprite++);

    // Draw Mini Car
    move_mini_car   (sprite++);

    // 2 player mode: player 2's car
    if (rival)
        move_rival(&osprites.jump_table[SPRITE_RIVAL]);

    // Draw Backdrop Map Pieces
    for (uint8_t i = 26; i <= MAP_PIECES; i++)
    {
        if (sprite->control & OSprites::ENABLE)
            osprites.do_spr_order_shadows(sprite++);
    }
}


void OMap::position_ferrari(uint8_t index)
{
    minicar_adjust = 0; // placed afresh
    oentry* segment = &osprites.jump_table[index];
    osprites.jump_table[SPRITE_FERRARI].x = segment->x - 8;
    osprites.jump_table[SPRITE_FERRARI].y = segment->y;
}

// Initalize Course Map Sprites
// 
// Notes: Index 26 is start of water that needs to be changed for widescreen
// 
// Source: 0x33F4
void OMap::load_sprites()
{
    // hacks
    /*ostats.cur_stage = 4;
    ostats.routes[0] = 4;
    ostats.routes[1] = 0x08;
    ostats.routes[2] = 0x18;
    ostats.routes[3] = 0x28;
    ostats.routes[4] = 0x38;
    oinitengine.rd_split_state = 0x16;
    oroad.road_pos = 0x192 << 16;*/
    // end hacks

    uint32_t adr = outrun.adr.sprite_coursemap;

    for (uint8_t i = 0; i <= MAP_PIECES; i++)
    {
        oentry* sprite     = &osprites.jump_table[i];
        sprite->id         = i+1;
        sprite->control    = roms.rom0p->read8(&adr);
        sprite->draw_props = roms.rom0p->read8(&adr);
        sprite->shadow     = roms.rom0p->read8(&adr);
        sprite->zoom       = roms.rom0p->read8(&adr);
        sprite->pal_src    = (uint8_t) roms.rom0p->read16(&adr);
        sprite->priority   = sprite->road_priority = roms.rom0p->read16(&adr);
        sprite->x          = roms.rom0p->read16(&adr);
        sprite->y          = roms.rom0p->read16(&adr);
        sprite->addr       = roms.rom0p->read32(&adr);
        sprite->counter    = 0;  
        
        adr += 4; // throw this address away

        osprites.map_palette(sprite);
    }

    // Wide-screen hack to extend sea to edge of screen.
    if (config.s16_x_off != 0 || config.engine.fix_bugs)
    {
        for (uint8_t i = 26; i <= 30; i++)
        {
            oentry* sprite = &osprites.jump_table[i];
            sprite->addr   = osprites.jump_table[31].addr;
            sprite->x      -= 64;
            sprite->zoom   = 0x7F;
        }
    }

    // Minicar initalization moved here
    minicar_enable = 0;
    {
        const oentry& minicar = osprites.jump_table[SPRITE_FERRARI];
        minicar_frame   = minicar.addr;
        minicar_zoom    = minicar.zoom;
        minicar_pal     = minicar.pal_src;
        minicar_control = minicar.control;
        minicar_adjust  = 0;
    }
    osprites.jump_table[SPRITE_FERRARI].x = -0x80;
    osprites.jump_table[SPRITE_FERRARI].y = 0x78;
    map_state = MAP_INIT;

    // 2 player mode: player 2's car starts where the minicar does, as it does
    if (rival)
    {
        oentry& r = osprites.jump_table[SPRITE_RIVAL];
        r = osprites.jump_table[SPRITE_FERRARI];
        r.id         = SPRITE_RIVAL + 1;
        r.jump_index = SPRITE_RIVAL; // the sprite order lists entries by this: its own
        memset(&runner, 0, sizeof(runner));
        runner.state   = R_INIT;
        runner.frame   = minicar_frame;
        runner.zoom    = minicar_zoom;
        runner.pal     = minicar_pal;
        runner.control = minicar_control;
    }
}

// Source: 0x355A
void OMap::do_route_final()
{
    int16_t pos = oroad.road_pos >> 16;
    if (oinitengine.rd_split_state)
        pos += 0x79C;   

    pos = (pos * 0x1B) / 0x94D;
    map_pos_final = pos;

    map_state = MAP_ROUTE_DONE;
    end_route();
}

// Source: 0x3584
void OMap::end_route()
{
    map_pos++;

    if (map_pos_final < map_pos)
    {
        // 359C
        map_pos = map_pos_final;
        minicar_enable = 1;
        map_state = MAP_INIT_DELAY;
        if (!rival_running()) // 2 player mode: wait for player 2's car
            init_map_delay();
    }
}

// Source: 0x35B6
void OMap::init_map_delay()
{
    map_route = 0;
    map_delay = 0x80;
    map_state = MAP_DISPLAY;
    map_display();
}

// Source: 0x35CC
void OMap::map_display()
{
    // Init Best OutRunners
    if (--map_delay <= 0)
    {
        map_state = MAP_CLEAR;
        outrun.init_best_outrunners();
    }
}

// ------------------------------------------------------------------------------------------------
// Colour sprite based road as car moves over it on mini-map
// ------------------------------------------------------------------------------------------------

// Source: 0x3740
void OMap::draw_vert_top(oentry* sprite)
{
    if (sprite->control & OSprites::ENABLE)
        draw_piece(sprite, outrun.adr.sprite_coursemap_top);
}

// Source: 0x3736
void OMap::draw_vert_bottom(oentry* sprite)
{
    if (sprite->control & OSprites::ENABLE)
        draw_piece(sprite, outrun.adr.sprite_coursemap_bot);
}

// Source: 0x372C
void OMap::draw_horiz_end(oentry* sprite)
{
    if (sprite->control & OSprites::ENABLE)
        draw_piece(sprite, outrun.adr.sprite_coursemap_end);
}

// Source: 0x3746
void OMap::draw_piece(oentry* sprite, uint32_t adr)
{
    // Update palette of background piece, to highlight route as minicar passes over it (and player 2's car, in
    // the 2 player mode: the further of the two on the same piece)
    int16_t pos = -1;
    if (map_route == sprite->id)
        pos = map_pos;
    if (rival && runner.route == sprite->id && runner.pos > pos)
        pos = runner.pos;

    if (pos >= 0)
    {
        sprite->priority = 0x102;
        sprite->road_priority = 0x102;

        adr += (pos << 3);

        sprite->addr    = roms.rom0p->read32(adr);
        sprite->pal_src = roms.rom0p->read8(4 + adr);
        osprites.map_palette(sprite);
    }

    osprites.do_spr_order_shadows(sprite);
}

// Move mini car sprite on Course Map Screen
// Source: 0x3696
void OMap::move_mini_car(oentry* sprite)
{
    // The minicar as the game left it (Car Select may have drawn the chosen vehicle in its place)
    sprite->x      -= minicar_adjust;
    minicar_adjust  = 0;
    sprite->addr    = minicar_frame;
    sprite->zoom    = minicar_zoom;
    sprite->pal_src = minicar_pal;
    sprite->control = (sprite->control & ~OSprites::HFLIP) | (minicar_control & OSprites::HFLIP);

    // Move Mini Car
    if (!minicar_enable)
    {
        // Remember that the minimap is angled, so we still need to adjust both the x and y positions
        uint32_t movement_table = (map_route & 1) ? MAP_MOVEMENT_RIGHT : MAP_MOVEMENT_LEFT;
        
        int16_t pos = (map_stage1 < 4) ? map_pos : map_pos >> 1;
        pos <<= 1; // do not try to merge with previous line

        sprite->x += roms.rom0.read16(movement_table + pos);
        int16_t y_change = roms.rom0.read16(movement_table + pos + 0x40);
        sprite->y -= y_change;

        if (y_change == 0)
            sprite->addr = outrun.adr.sprite_minicar_right;
        else if (y_change < 0)
            sprite->addr = outrun.adr.sprite_minicar_down;
        else
            sprite->addr = outrun.adr.sprite_minicar_up;
    }
    minicar_frame = sprite->addr;

    // Car Select enhancement: the chosen vehicle, at the minicar's size and place, in its colour
    if (ocarselect.custom())
    {
        minicar_adjust = ocarselect.map_car(sprite, minicar_frame, minicar_zoom);
        sprite->x += minicar_adjust;
    }
    // 2 player mode: player 1's Ferrari in its colour
    else if (rival)
    {
        minicar_adjust = otwoplayer.map_look(0, sprite, minicar_frame, minicar_zoom);
        sprite->x += minicar_adjust;
    }
    else
        osprites.map_palette(sprite);

    osprites.do_spr_order_shadows(sprite);
}
// ------------------------------------------------------------------------------------------------
// 2 player mode: player 2's car on the map. Its progress follows the minicar's code above (MAP_INIT to
// MAP_ROUTE_DONE), from player 2's route and position.
// ------------------------------------------------------------------------------------------------

void OMap::set_rival(const Route& route)
{
    rival       = true;
    rival_route = route;
    memset(&runner, 0, sizeof(runner));
}

void OMap::clear_rival()
{
    rival = false;
}

void OMap::rival_tick()
{
    Runner& r = runner;
    const Route& rt = rival_route;

    switch (r.state)
    {
        case R_INIT:
            r.route  = roms.rom0.read8(MAP_ROUTE_LOOKUP + rt.routes[1]);
            r.pos    = 0;
            r.stage1 = 0;
            r.stage2 = rt.cur_stage;
            if (r.stage2 > 0)
                r.state = R_ROUTE;
            else
            {
                r.state = R_FINAL;
                rival_final();
                break;
            }
            // fall through

        case R_ROUTE:
            if (++r.pos > 0x1B)
            {
                r.pos = 0;
                r.stage1++;
                if (--r.stage2 <= 0)
                {
                    const uint16_t route_info = r.stage1 + 1 < 8 ? rt.routes[1 + r.stage1] : 0;
                    if (route_info)
                        r.route = roms.rom0.read8(MAP_ROUTE_LOOKUP + route_info);
                    else
                        r.route = roms.rom0.read8(MAP_ROUTE_LOOKUP + rt.routes[r.stage1 < 8 ? r.stage1 : 7] + 0x10);
                    r.state = R_FINAL;
                    rival_final();
                }
                else
                    r.route = roms.rom0.read8(MAP_ROUTE_LOOKUP + rt.routes[r.stage1 + 1 < 8 ? 1 + r.stage1 : 7]);
            }
            break;

        case R_FINAL:
            rival_final();
            break;

        case R_DONE:
            rival_end();
            break;

        case R_FINISHED:
            break;
    }
}

void OMap::rival_final()
{
    int16_t pos = rival_route.road_pos >> 16;
    if (rival_route.split_road)
        pos += 0x79C;
    runner.pos_final = (pos * 0x1B) / 0x94D;
    runner.state = R_DONE;
    rival_end();
}

void OMap::rival_end()
{
    runner.pos++;
    if (runner.pos_final < runner.pos)
    {
        runner.pos    = runner.pos_final;
        runner.enable = 1;
        runner.route  = 0; // the route stays lit as it is
        runner.state  = R_FINISHED;
    }
}

void OMap::move_rival(oentry* sprite)
{
    Runner& r = runner;

    // As the game left it, before its look was applied
    sprite->x      -= r.adjust;
    r.adjust        = 0;
    sprite->addr    = r.frame;
    sprite->zoom    = r.zoom;
    sprite->pal_src = r.pal;
    sprite->control = (sprite->control & ~OSprites::HFLIP) | (r.control & OSprites::HFLIP);

    if (!r.enable)
    {
        const uint32_t movement_table = (r.route & 1) ? MAP_MOVEMENT_RIGHT : MAP_MOVEMENT_LEFT;
        int16_t pos = (r.stage1 < 4) ? r.pos : r.pos >> 1;
        pos <<= 1;

        sprite->x += roms.rom0.read16(movement_table + pos);
        const int16_t y_change = roms.rom0.read16(movement_table + pos + 0x40);
        sprite->y -= y_change;

        if (y_change == 0)
            sprite->addr = outrun.adr.sprite_minicar_right;
        else if (y_change < 0)
            sprite->addr = outrun.adr.sprite_minicar_down;
        else
            sprite->addr = outrun.adr.sprite_minicar_up;
    }
    r.frame = sprite->addr;

    // Player 2's car and colour
    r.adjust = otwoplayer.map_look(1, sprite, r.frame, r.zoom);
    sprite->x += r.adjust;

    osprites.do_spr_order_shadows(sprite);
}
