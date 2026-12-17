// The 2 player mode (engine/otwoplayer.*) without a ROM set: each player's game kept apart (engine objects, video
// RAM, palette, the random generator, the car choice), the split picture with each half in its own colours (side by
// side, stacked, hi-res halved), both scores into the Best OutRunners table, the winner, the 1 or 2 player choice
// with its credits, the other player's car on the road (depth, side, running into it) and player 2's sound
// filter. Runs big-endian too.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "port_null.hpp"
#include "video.hpp"
#include "roms.hpp"
#include "main.hpp"
#include "globals.hpp"
#include "frontend/config.hpp"
#include "engine/outrun.hpp"
#include "engine/otwoplayer.hpp"
#include "engine/ohiscore.hpp"
#include "engine/oroad.hpp"
#include "engine/ostats.hpp"
#include "engine/outils.hpp"
#include "engine/oinputs.hpp"
#include "engine/oinitengine.hpp"
#include "engine/osprites.hpp"
#include "engine/otraffic.hpp"
#include "engine/ocrash.hpp"
#include "engine/ohud.hpp"
#include "trackloader.hpp"
#include "engine/audio/osoundint.hpp"

int    cannonball::state       = cannonball::STATE_BOOT;
double cannonball::frame_ms    = 0;
int    cannonball::frame       = 0;
bool   cannonball::tick_frame  = true;
int    cannonball::fps_counter = 0;
Audio  cannonball::audio;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static void fill(RomLoader& rom, uint32_t length, uint8_t value)
{
    if (rom.rom) rom.unload();
    rom.init(length);
    std::memset(rom.rom, value, length);
    rom.loaded = true;
}

// Palette entry 0 (what a blank screen shows) as an S16 colour word
static void set_colour0(uint16_t word)
{
    uint32_t adr = S16_PALETTE_BASE;
    video.write_pal16(&adr, word);
}

static uint32_t pixel(int x, int y) { return g_last_frame[y * g_last_width + x]; }

static void press(Input& in, Input::presses p)
{
    in.keys[p] = true;
}

static void release_all()
{
    std::memset(input.keys, 0, sizeof(input.keys));
    std::memset(input2.keys, 0, sizeof(input2.keys));
    input.frame_done();
    input2.frame_done();
}

int main(int, char**)
{
    fill(roms.tiles, 0x30000, 0);
    fill(roms.sprites, 0x100000, 0);
    fill(roms.road, 0x10000, 0);
    fill(roms.rom0, 0x40000, 0);
    roms.rom0p = &roms.rom0;
    config.video.widescreen = 0;
    config.video.hires = 0;
    config.video.shadow = 0;
    config.video.scale = 1;
    if (!video.init(&roms, &config.video))
    {
        std::printf("video.init failed\n");
        return 1;
    }

    // ---------------------------------------------------------------------------------------------
    // Each player's game kept apart
    // ---------------------------------------------------------------------------------------------
    {
        ostats.score = 0x123400;
        oroad.road_pos = 0x00450000;
        video.write_text16(0x110100u, 0x4141);
        video.write_tile16(0x200u, 0x1234);
        hwroad.write16(0x10u, 0x5a5a);
        config.engine.car_pal = 0;
        config.engine.player_car = 3;
        outils::set_random_seed(0xCAFEu);
        set_colour0(0x000F); // red

        otwoplayer.clone(); // player 2's game: a copy of player 1's
        CHECK(otwoplayer.current == 0);

        otwoplayer.load(1);
        CHECK(otwoplayer.current == 1);
        CHECK(video.palette_bank == 1);
        CHECK(ostats.score == 0x123400);           // a copy
        CHECK(oroad.road_pos == 0x00450000);
        CHECK(video.read_text8(0x110100u) == 0x41);
        CHECK(outils::get_random_seed() == 0xCAFEu);
        CHECK(config.engine.player_car == 3);
        ostats.score = 0x999900;                   // player 2's own from here
        oroad.road_pos = 0x00010000;
        video.write_text16(0x110100u, 0x4242);
        video.write_tile16(0x200u, 0x7777);
        config.engine.car_pal = 1;
        config.engine.player_car = 5;
        outils::set_random_seed(0xBEEFu);
        set_colour0(0x0F00); // blue, into bank 1
        otwoplayer.save(1);

        otwoplayer.load(0);
        CHECK(video.palette_bank == 0);
        CHECK(ostats.score == 0x123400);
        CHECK(oroad.road_pos == 0x00450000);
        CHECK(video.read_text8(0x110100u) == 0x41);
        CHECK(video.read_tile8(0x200u) == 0x12);
        CHECK(config.engine.car_pal == 0);
        CHECK(config.engine.player_car == 3);
        CHECK(outils::get_random_seed() == 0xCAFEu);
        CHECK(video.read_pal16(S16_PALETTE_BASE) == 0x000F);
        otwoplayer.save(0);

        otwoplayer.load(1);
        CHECK(ostats.score == 0x999900);
        CHECK(video.read_text8(0x110100u) == 0x42);
        CHECK(video.read_tile8(0x200u) == 0x77);
        CHECK(config.engine.car_pal == 1);
        CHECK(outils::get_random_seed() == 0xBEEFu);
        CHECK(video.read_pal16(S16_PALETTE_BASE) == 0x0F00);
        otwoplayer.save(1);
        otwoplayer.load(0);
    }

    // ---------------------------------------------------------------------------------------------
    // The split picture: each half through its own game's colours
    // ---------------------------------------------------------------------------------------------
    {
        // Blank screens show palette entry 0: player 1's red, player 2's blue
        video.enabled = false;
        otwoplayer.save(0);
        otwoplayer.load(1);
        video.enabled = false;
        otwoplayer.save(1);
        otwoplayer.load(0);

        const int layouts[2] = { Video::SPLIT_SIDE, Video::SPLIT_STACKED };
        for (int l = 0; l < 2; l++)
        {
            video.start_split(layouts[l]);
            CHECK(video.is_split());
            video.draw_view(0);
            otwoplayer.save(0);
            otwoplayer.load(1);
            video.draw_view(1);
            otwoplayer.save(1);
            otwoplayer.load(0);
            video.prepare_frame();
            video.render_frame();

            if (l == 0) { CHECK(g_last_width == 640); CHECK(g_last_height == 224); }
            else        { CHECK(g_last_width == 320); CHECK(g_last_height == 448); }
            const uint32_t p1 = pixel(10, 10);
            const uint32_t p2 = l == 0 ? pixel(330, 10) : pixel(10, 234);
            CHECK((p1 & 0xFF0000) != 0 && (p1 & 0x0000FF) == 0); // red
            CHECK((p2 & 0x0000FF) != 0 && (p2 & 0xFF0000) == 0); // blue
            // Player 1 changing colour doesn't touch player 2's half
            set_colour0(0x00F0); // green
            video.draw_view(0);
            video.render_frame();
            CHECK((pixel(10, 10) & 0x00FF00) != 0);
            CHECK((l == 0 ? pixel(330, 10) : pixel(10, 234)) == p2);
            set_colour0(0x000F);
            video.end_split();
            CHECK(!video.is_split());
            video.prepare_frame();
            video.render_frame();
            CHECK(g_last_width == 320 && g_last_height == 224);
        }

        // Hi-res: each view halved to the original size, side by side
        config.video.hires = 1;
        video.set_video_mode(&config.video);
        delete[] video.pixels;
        video.pixels = new uint16_t[config.s16_width * config.s16_height];
        video.start_split(Video::SPLIT_SIDE);
        video.draw_view(0);
        otwoplayer.save(0);
        otwoplayer.load(1);
        video.draw_view(1);
        otwoplayer.save(1);
        otwoplayer.load(0);
        video.render_frame();
        CHECK(g_last_width == 640 && g_last_height == 224);
        CHECK((pixel(10, 10) & 0x0000FF) == 0);
        CHECK((pixel(330, 10) & 0x0000FF) != 0);
        video.end_split();
        config.video.hires = 0;
        video.set_video_mode(&config.video);
        delete[] video.pixels;
        video.pixels = new uint16_t[config.s16_width * config.s16_height];
    }

    // ---------------------------------------------------------------------------------------------
    // Both scores into the table
    // ---------------------------------------------------------------------------------------------
    {
        OHiScore t;
        auto reset = [&]() {
            for (int i = 0; i < OHiScore::NO_SCORES; i++)
            {
                std::memset(&t.scores[i], 0, sizeof(score_entry));
                t.scores[i].score = (uint32_t) (2000 - i * 100); // 2000 .. 100
            }
        };
        score_entry a, b;
        std::memset(&a, 0, sizeof(a));
        std::memset(&b, 0, sizeof(b));
        int p0, p1;

        // Both high: the higher first, the other below it
        reset();
        a.score = 1550; b.score = 1850;
        OTwoPlayer::insert_both(t, a, b, p0, p1);
        CHECK(p1 == 2 && p0 == 6);
        CHECK(t.scores[p0].score == 1550 && t.scores[p1].score == 1850);
        CHECK(t.scores[OHiScore::NO_SCORES - 1].score == 300); // two pushed off the end

        // The same score: player 1's first (it went in first)
        reset();
        a.score = 1550; b.score = 1550;
        OTwoPlayer::insert_both(t, a, b, p0, p1);
        CHECK(p0 == 5 && p1 == 6);

        // One high, one not
        reset();
        a.score = 50; b.score = 1050;
        OTwoPlayer::insert_both(t, a, b, p0, p1);
        CHECK(p0 == -1 && p1 == 10);

        // The lower one only just in, then pushed off by the higher
        reset();
        a.score = 150; b.score = 1950;
        OTwoPlayer::insert_both(t, a, b, p0, p1);
        CHECK(p1 == 1);
        CHECK(p0 == -1);
        for (int i = 0; i < OHiScore::NO_SCORES; i++) CHECK(t.scores[i].score != 150);

        // Neither
        reset();
        a.score = 10; b.score = 20;
        OTwoPlayer::insert_both(t, a, b, p0, p1);
        CHECK(p0 == -1 && p1 == -1);
    }

    // ---------------------------------------------------------------------------------------------
    // The winner: further (stage, then along it), a goal beats everything, then the score
    // ---------------------------------------------------------------------------------------------
    {
        OTwoPlayer::Result a, b;
        std::memset(&a, 0, sizeof(a));
        std::memset(&b, 0, sizeof(b));
        a.cur_stage = 2; a.road_pos = 0x100u << 16;
        b.cur_stage = 1; b.road_pos = 0x900u << 16;
        a.progress = OTwoPlayer::progress_of(a);
        b.progress = OTwoPlayer::progress_of(b);
        CHECK(OTwoPlayer::compare(a, b) > 0);  // a stage further on
        b.cur_stage = 2;
        b.progress = OTwoPlayer::progress_of(b);
        CHECK(OTwoPlayer::compare(a, b) < 0);  // the same stage, b further along
        a.road_pos = b.road_pos;
        a.progress = OTwoPlayer::progress_of(a);
        a.score = 5; b.score = 3;
        CHECK(OTwoPlayer::compare(a, b) > 0);  // as far: the score
        b.score = 5;
        CHECK(OTwoPlayer::compare(a, b) == 0); // a draw
        a.split_road = true;                   // in the road split at the end of the stage: past its road
        a.progress = OTwoPlayer::progress_of(a);
        CHECK(OTwoPlayer::compare(a, b) > 0);
        b.completed = true;
        b.progress = OTwoPlayer::progress_of(b);
        CHECK(OTwoPlayer::compare(a, b) < 0);  // the goal
    }

    // ---------------------------------------------------------------------------------------------
    // 1 or 2 players, and the credits for them
    // ---------------------------------------------------------------------------------------------
    {
        outrun.cannonball_mode = Outrun::MODE_ORIGINAL;
        config.engine.freeplay = 0;

        // Off: the original, a credit starts the game
        config.engine.two_player = 0;
        ostats.credits = 1;
        CHECK(otwoplayer.title_tick());
        ostats.credits = 0;
        CHECK(!otwoplayer.title_tick());

        config.engine.two_player = 1;
        CHECK(otwoplayer.enabled());
        release_all();

        // A credit no longer starts it: START does
        ostats.credits = 1;
        CHECK(!otwoplayer.title_tick());
        press(input, Input::START);
        CHECK(otwoplayer.title_tick());        // 1 player (the choice starts on 1)
        release_all();

        // Player 2's START: 2 players, which needs 2 credits
        ostats.credits = 1;
        press(input2, Input::START);
        CHECK(!otwoplayer.title_tick());
        release_all();
        ostats.credits = 2;
        press(input2, Input::START);
        CHECK(otwoplayer.title_tick());
        release_all();

        // Right chooses 2 players, left 1, on either controller; then player 1's START
        ostats.credits = 2;
        press(input, Input::RIGHT);
        CHECK(!otwoplayer.title_tick());
        release_all();
        press(input, Input::START);
        CHECK(otwoplayer.title_tick());        // 2 players
        release_all();
        press(input2, Input::LEFT);
        CHECK(!otwoplayer.title_tick());
        release_all();
        ostats.credits = 1;
        press(input, Input::START);
        CHECK(otwoplayer.title_tick());        // 1 player: one credit is enough
        release_all();

        // Player 2's coins count
        ostats.credits = 0;
        press(input2, Input::COIN);
        CHECK(!otwoplayer.title_tick());
        CHECK(ostats.credits == 1);
        release_all();

        // Free play: START is enough, and gives the credits the game takes
        config.engine.freeplay = 1;
        ostats.credits = 0;
        press(input2, Input::START);
        CHECK(otwoplayer.title_tick());
        CHECK(ostats.credits == 2);
        release_all();
        config.engine.freeplay = 0;

        // Not in the other modes
        outrun.cannonball_mode = Outrun::MODE_CONT;
        CHECK(!otwoplayer.enabled());
        outrun.cannonball_mode = Outrun::MODE_ORIGINAL;
        config.engine.two_player = 0;
    }

    // ---------------------------------------------------------------------------------------------
    // The other player's car on the road, as traffic
    // ---------------------------------------------------------------------------------------------
    {
        // Depth: alongside at 0x200, then smaller the further ahead, by e every CAR_BASE_INC * 2048 of road
        CHECK(OTraffic::rival_depth(0) == 0x200);
        const int64_t k = 0x12F * 2048;
        const int32_t one_e = OTraffic::rival_depth(k);
        CHECK(one_e >= 187 && one_e <= 189);                  // 512 / e
        CHECK(OTraffic::rival_depth(k / 4) > OTraffic::rival_depth(k / 2));
        CHECK(OTraffic::rival_depth(10 * k) == 0);            // past the horizon

        osprites.init();                                      // as init_jump_table does for each game
        outrun.game_state = GS_INGAME;
        outrun.tick_frame = true;
        oroad.road_width = 0xB0 << 16;
        oroad.road_pos = 0x200 << 16;                         // past the stage's start (no bumps before 0x80)
        oinitengine.car_increment = 0x100 << 16;
        oinitengine.car_x_pos = 0x40;
        oentry& rv = osprites.jump_table[OSprites::SPRITE_RIVAL];
        // The roads' centres on screen at each depth, relative to this player's car (the screen's centre): the
        // left road at car_x_pos - width, the right at car_x_pos + width, scaled by depth (as the road code
        // leaves them on a straight road)
        for (int z = 0; z < 0x200; z++)
        {
            oroad.road0_h[z] = (int16_t) (((oinitengine.car_x_pos - (oroad.road_width >> 16)) * z) >> 9);
            oroad.road1_h[z] = (int16_t) (((oinitengine.car_x_pos + (oroad.road_width >> 16)) * z) >> 9);
        }

        OTraffic::Rival r;
        std::memset(&r, 0, sizeof(r));
        r.show = true;
        r.speed = 0xA0;
        r.addr = 0x1000;
        r.pal = 3;
        r.zoom = 0x7F;

        // Left of centre (car_x_pos > 0): the left road; in line with this player when xw1 + car_x - width is 0
        r.distance = k / 2;
        r.car_x = 0x40;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::ENABLE) != 0);
        CHECK((rv.control & OSprites::TRAFFIC_RHS) == 0);
        CHECK(rv.xw1 + oinitengine.car_x_pos - (oroad.road_width >> 16) == 0);
        CHECK((rv.z >> 16) == OTraffic::rival_depth(k / 2));
        CHECK(rv.zoom < 0x7F && rv.zoom > 0);                  // smaller than alongside
        CHECK(rv.addr == 0x1000 && rv.pal_src == 3);

        // Right of centre: the right road, the same relation (car_x + width + xw1 is the difference)
        r.car_x = -0x30;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::TRAFFIC_RHS) != 0);
        CHECK(oinitengine.car_x_pos + (oroad.road_width >> 16) + rv.xw1 == oinitengine.car_x_pos - r.car_x);

        // Level, or up to a car's length behind: alongside, at this player's depth (side by side on the start line)
        r.distance = 0;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::ENABLE) != 0 && (rv.z >> 16) == 0x1FF);
        r.distance = -OTraffic::RIVAL_ALONGSIDE;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::ENABLE) != 0 && (rv.z >> 16) == 0x1FF);

        // Further behind, beyond the horizon, or on another road: not drawn
        r.distance = -OTraffic::RIVAL_ALONGSIDE - 1;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::ENABLE) == 0);
        r.distance = 20 * k;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::ENABLE) == 0);
        r.distance = k / 2;
        r.show = false;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::ENABLE) == 0);

        // Drawn: the sprite order lists it under its own entry (not another sprite's)
        CHECK(rv.jump_index == OSprites::SPRITE_RIVAL);
        r.show = true;
        r.car_x = 0x40;
        r.distance = k / 2;
        osprites.spr_cnt_main = 0;
        otraffic.tick_rival(r);
        CHECK(osprites.spr_cnt_main == 1);

        // The Ferrari: its one size, shrunk by the hardware, not drawn smaller than a quarter; a Car Select vehicle,
        // the game's sizes
        r.ferrari = true;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::FULL_FRAME) != 0 && (rv.control & OSprites::ENABLE) != 0);
        r.distance = 4 * k;                                   // far: smaller than a quarter, still in sight
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::ENABLE) != 0 && rv.zoom < OTraffic::RIVAL_MIN_ZOOM);
        const uint8_t far_zoom = rv.zoom;
        r.distance = 5 * k;                                   // near the horizon: smaller still, then gone past it
        otraffic.tick_rival(r);
        CHECK(OTraffic::rival_depth(5 * k) >= 2);
        CHECK((rv.control & OSprites::ENABLE) != 0 && rv.zoom < far_zoom);
        r.distance = 7 * k;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::ENABLE) == 0);
        r.ferrari = false;
        r.distance = k / 2;
        otraffic.tick_rival(r);
        CHECK((rv.control & OSprites::FULL_FRAME) == 0 && (rv.control & OSprites::ENABLE) != 0);
        {
            // The largest frame (no smaller size's offset), the hardware zoom for the size: 0x10000 / zoom
            oentry e = rv;
            e.control |= OSprites::FULL_FRAME;
            e.zoom = 0x30;
            e.addr = 0x1000;
            osprite out;
            out.init();
            osprites.build_hwsprite(&e, &out);
            CHECK((out.data[4] & 0x7FF) == 0x10000 / 0x30);
            CHECK((out.data[3] & 0x7FF) == 0x10000 / 0x30);
            e.zoom = 0x10;                                    // past the hardware's quarter: steps in eighths
            out.init();
            osprites.build_hwsprite(&e, &out);
            CHECK((out.data[4] & 0x7FF) == (0x10000 / 0x10) >> 3);
            CHECK((out.data[4] & hwsprites::EXTENDED_ZOOM) != 0);
            e.zoom = 0x30;                                    // within it: as the hardware has it
            out.init();
            osprites.build_hwsprite(&e, &out);
            CHECK((out.data[4] & hwsprites::EXTENDED_ZOOM) == 0);
        }

        // The other player's tag ("2P" on player 1's screen) in the text layer just above the car, centred, over
        // whatever text was there; put back as the car moves, and when it's out of sight
        {
            r.show = true;
            r.ferrari = false;
            r.car_x = 0x40;
            r.distance = k / 2;
            r.tag = "2P";
            rv.width = 40;
            rv.height = 32;
            for (uint32_t a = 0; a < 0x1000; a += 2) video.write_text16(0x110000 + a, 0x0041);   // 'A' everywhere
            otraffic.tick_rival(r);
            const int col = (rv.x + 352 - 8) / 8, row = (rv.y - 32) / 8 - 1;
            const uint32_t at = 0x110000 + ((col + row * 64) << 1);
            CHECK(otraffic.tag_shown && otraffic.tag_addr == at);
            CHECK(video.read_text16(at) == ((OHud::PINK << 8) | '2'));
            CHECK(video.read_text16(at + 2) == ((OHud::PINK << 8) | 'P'));
            CHECK(video.read_text16(at - 2) == 0x0041 && video.read_text16(at + 4) == 0x0041);
            r.car_x = 0x40 - 0x60;                            // across the road: the old cells put back
            otraffic.tick_rival(r);
            CHECK(otraffic.tag_shown && otraffic.tag_addr != at);
            CHECK(video.read_text16(at) == 0x0041 && video.read_text16(at + 2) == 0x0041);
            const uint32_t at2 = otraffic.tag_addr;
            r.tag = "1P";                                     // player 2's screen
            otraffic.tick_rival(r);
            CHECK(video.read_text16(otraffic.tag_addr) == ((OHud::PINK << 8) | '1'));
            video.write_text16(otraffic.tag_addr + 2, 0x0042); // the game writes over it: its text stays
            r.car_x = 0x40;
            r.distance = 20 * k;                              // out of sight: gone
            otraffic.tick_rival(r);
            CHECK(!otraffic.tag_shown);
            CHECK(video.read_text16(at2) == 0x0041 && video.read_text16(at2 + 2) == 0x0042);
            r.distance = k / 2;                               // over the HUD's rows or off the screen: not drawn
            rv.height = 0x100;
            otraffic.tick_rival(r);
            CHECK(!otraffic.tag_shown);
            rv.height = 32;
            otraffic.tick_rival(r);
            CHECK(otraffic.tag_shown);
            otraffic.hide_rival();
            CHECK(!otraffic.tag_shown && video.read_text16(at) == 0x0041);
            r.tag = NULL;
            for (uint32_t a = 0; a < 0x1000; a += 2) video.write_text16(0x110000 + a, 0);
        }

        // Right in front, in line: run into it as into traffic (this car slowed to its speed less 80, a bump)
        r.show = true;
        r.car_x = 0x40;
        r.distance = 1000;                                    // depth over 0x1D8
        rv.width = 40;
        otraffic.collision_traffic = 0;
        otraffic.tick_rival(r);
        CHECK((rv.z >> 16) >= 0x1D8);
        CHECK(otraffic.collision_traffic == 1);
        CHECK((oinitengine.car_increment >> 16) == 0xA0 - 80);
        CHECK(otraffic.rival_hit != 0);                       // a new collision: the other player feels it too
        otraffic.tick_rival(r);
        CHECK(otraffic.rival_hit == 0);                       // the same collision held: once
        // The other player's bump: a skid away from the side the car came from
        ocrash.skid_counter = 0;
        otraffic.rival_bumped(-1);
        CHECK(ocrash.skid_counter > 0);
        ocrash.skid_counter = 0;
        otraffic.rival_bumped(1);
        CHECK(ocrash.skid_counter < 0);
        ocrash.skid_counter = 0;
        // To one side: no bump
        oinitengine.car_increment = 0x100 << 16;
        otraffic.collision_traffic = 0;
        r.car_x = 0x40 + 0x400;
        otraffic.tick_rival(r);
        CHECK(otraffic.collision_traffic == 0);
        // Not before the stage's first stretch of road (as traffic)
        r.car_x = 0x40;
        oroad.road_pos = 0x10 << 16;
        otraffic.tick_rival(r);
        CHECK(otraffic.collision_traffic == 0);
        otraffic.hide_rival();
        outrun.game_state = GS_INIT;

        // The start line's traffic (waiting on the right-hand road, where player 2 starts) further down the road,
        // spaced as before
        osprites.init();
        otraffic.init_stage1_traffic();
        uint32_t before[8];
        for (int i = 0; i < 8; i++) before[i] = osprites.jump_table[OSprites::SPRITE_TRAFF1 + i].z;
        otraffic.push_start_traffic((int64_t) 12 << 16);
        const double factor = std::exp(-(double) (12 << 16) / (0x12F * 2048.0));
        int moved = 0;
        for (int i = 0; i < 8; i++)
        {
            const oentry& t = osprites.jump_table[OSprites::SPRITE_TRAFF1 + i];
            if (!(t.control & OSprites::ENABLE)) continue;
            moved++;
            CHECK(t.z < before[i]);
            const double want = before[i] * factor;
            CHECK(t.z >= 0x10000 && (t.z >= want - 2 || t.z == 0x10000) && t.z <= want + 2 + 0x10000);
        }
        CHECK(moved >= 2);

        // Until the lights go green, each car is held in the middle of its own road: player 1 the left (car_x_pos
        // plus the road's width), player 2 the right; once racing, left to the player
        oroad.road_width = 0xC0 << 16;
        outrun.game_state = GS_START2;
        oinitengine.car_x_pos = 5;
        otwoplayer.hold_start_place(0);
        CHECK(oinitengine.car_x_pos == 0xC0 && oroad.car_x_bak == 0xC0);
        otwoplayer.hold_start_place(1);
        CHECK(oinitengine.car_x_pos == -0xC0 && oroad.car_x_bak == -0xC0);
        outrun.game_state = GS_INGAME;
        oinitengine.car_x_pos = 5;
        otwoplayer.hold_start_place(1);
        CHECK(oinitengine.car_x_pos == 5);
        outrun.game_state = GS_INIT;
    }

    // ---------------------------------------------------------------------------------------------
    // Player 2's sound: effects only (its music, voices, crowd and coin would repeat player 1's)
    // ---------------------------------------------------------------------------------------------
    {
        CHECK(OSoundInt::is_effect(sound::CRASH1));
        CHECK(OSoundInt::is_effect(sound::REBOUND));
        CHECK(OSoundInt::is_effect(sound::INIT_SLIP));
        CHECK(OSoundInt::is_effect(sound::STOP_SLIP));
        CHECK(!OSoundInt::is_effect(sound::MUSIC_BREEZE));
        CHECK(!OSoundInt::is_effect(sound::MUSIC_LASTWAVE));
        CHECK(!OSoundInt::is_effect(sound::VOICE_GETREADY));
        CHECK(!OSoundInt::is_effect(sound::INIT_CHEERS));
        CHECK(!OSoundInt::is_effect(sound::COIN_IN));
        CHECK(!OSoundInt::is_effect(sound::PCM_WAVE));
        CHECK(otwoplayer.second_pcm() == NULL);               // nothing to mix with one game
    }

    // ---------------------------------------------------------------------------------------------
    // The start banner across the split screen
    // ---------------------------------------------------------------------------------------------
    {
        trackloader.display_start_line = true;
        osprites.init();
        oentry& h46 = osprites.jump_table[46];
        oentry& h47 = osprites.jump_table[47];
        h46.control = h47.control = OSprites::ENABLE;
        h46.addr = 0x2000; h46.x = 40;   // the right half
        h47.addr = 0x3000; h47.x = -40;  // the left half
        otwoplayer.find_banner();
        otwoplayer.clone();                                          // both players' games have the start line
        int16_t left = -1, span = -1;
        CHECK(otwoplayer.banner_span(&h47, left, span) == 0);     // no split: as the game draws it

        const int16_t w = (int16_t) config.s16_width;
        otwoplayer.split = true;
        config.engine.split_layout = Video::SPLIT_SIDE;
        otwoplayer.load(0);                                          // player 1's screen: the left half, all of it
        CHECK(otwoplayer.banner_span(&h47, left, span) == 1 && left == 0 && span == w);
        CHECK(otwoplayer.banner_span(&h46, left, span) == -1);
        otwoplayer.load(1);                                          // player 2's: the right half
        CHECK(otwoplayer.banner_span(&h46, left, span) == 1 && left == 0 && span == w);
        CHECK(otwoplayer.banner_span(&h47, left, span) == -1);

        config.engine.split_layout = Video::SPLIT_STACKED;           // each screen: both halves, edge to edge
        CHECK(otwoplayer.banner_span(&h47, left, span) == 1 && left == 0 && span == w / 2);
        CHECK(otwoplayer.banner_span(&h46, left, span) == 1 && left == w / 2 && span == w - w / 2);

        // Other scenery in those entries later on, and other entries: as the game draws them
        oentry other = h46;
        CHECK(otwoplayer.banner_span(&osprites.jump_table[45], left, span) == 0);
        h46.addr = 0x4444;
        CHECK(otwoplayer.banner_span(&h46, left, span) == 0);
        (void) other;
        otwoplayer.load(0);
        otwoplayer.split = false;
        config.engine.split_layout = Video::SPLIT_SIDE;
    }

    otwoplayer.stop();
    CHECK(!video.is_split() && video.palette_bank == 0);

    if (failures)
    {
        std::printf("2 player mode: %d failures\n", failures);
        return 1;
    }
    std::printf("2 player mode: ok\n");
    return 0;
}
