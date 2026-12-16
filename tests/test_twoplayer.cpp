// The 2 player mode (engine/otwoplayer.*) without a ROM set: each player's game kept apart (engine objects, video
// RAM, palette, the random generator, the car choice), the split picture with each half in its own colours (side by
// side, stacked, hi-res halved), both scores into the Best OutRunners table, the winner, and the 1 or 2 player
// choice with its credits. Runs big-endian too.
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
