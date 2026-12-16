/***************************************************************************
    2 Player Mode (enhancement). See otwoplayer.hpp.

    See license.txt for more details.
***************************************************************************/

#include <cstdio>
#include <cstring>

#include "engine/otwoplayer.hpp"

#include "trackloader.hpp"
#include "video.hpp"
#include "frontend/config.hpp"
#include "engine/oanimseq.hpp"
#include "engine/oattractai.hpp"
#include "engine/obonus.hpp"
#include "engine/ocarselect.hpp"
#include "engine/ocrash.hpp"
#include "engine/oferrari.hpp"
#include "engine/ohiscore.hpp"
#include "engine/ohud.hpp"
#include "engine/oinitengine.hpp"
#include "engine/oinputs.hpp"
#include "engine/olevelobjs.hpp"
#include "engine/ologo.hpp"
#include "engine/omap.hpp"
#include "engine/omusic.hpp"
#include "engine/ooutputs.hpp"
#include "engine/opalette.hpp"
#include "engine/oroad.hpp"
#include "engine/osmoke.hpp"
#include "engine/osprites.hpp"
#include "engine/ostats.hpp"
#include "engine/otiles.hpp"
#include "engine/otraffic.hpp"
#include "engine/outils.hpp"
#include "engine/outrun.hpp"
#include "engine/audio/osoundint.hpp"

OTwoPlayer otwoplayer;

// ------------------------------------------------------------------------------------------------
// A player's game: a copy of every engine object, and of the hardware the game writes to
// ------------------------------------------------------------------------------------------------

// An object's bytes. The engine's objects hold numbers, arrays and pointers into each other or into data that
// doesn't change during a game (the ROMs, the track): copied whole, they come back as they were.
template <typename T>
struct Blob
{
    alignas(T) unsigned char bytes[sizeof(T)];
    void save(const T& o)       { std::memcpy(bytes, (const void*) &o, sizeof(T)); }
    void load(T& o) const       { std::memcpy((void*) &o, bytes, sizeof(T)); }
    T& get()                    { return *reinterpret_cast<T*>(bytes); }
};

struct Context
{
    Blob<Outrun>      outrun;
    Blob<ORoad>       road;
    Blob<OFerrari>    ferrari;
    Blob<OSprites>    sprites;
    Blob<OTraffic>    traffic;
    Blob<OCrash>      crash;
    Blob<OInitEngine> initengine;
    Blob<OLevelObjs>  levelobjs;
    Blob<OSmoke>      smoke;
    Blob<OHud>        hud;
    Blob<OMap>        map;
    Blob<OStats>      stats;
    Blob<OInputs>     inputs;
    Blob<OBonus>      bonus;
    Blob<OAnimSeq>    animseq;
    Blob<OAttractAI>  attractai;
    Blob<OLogo>       logo;
    Blob<OMusic>      music;
    Blob<OPalette>    palette;
    Blob<OTiles>      tiles;
    Blob<OHiScore>    hiscore;
    Blob<OCarSelect>  carselect;
    Blob<OSoundInt>   soundint;
    Blob<TrackLoader> track;
    Video::State      video;
    uint32_t          seed;
    // The car choice lives in config (and is saved from player 1's)
    int car_pal, player_car, player_car_colour;
};

static Context contexts[2];
// Player 2's game's outputs (rumble, lamps): its own, so player 1's controller doesn't rumble for player 2
static OOutputs outputs2;

void OTwoPlayer::save(int player)
{
    Context& c = contexts[player];
    c.outrun.save(outrun);
    c.road.save(oroad);
    c.ferrari.save(oferrari);
    c.sprites.save(osprites);
    c.traffic.save(otraffic);
    c.crash.save(ocrash);
    c.initengine.save(oinitengine);
    c.levelobjs.save(olevelobjs);
    c.smoke.save(osmoke);
    c.hud.save(ohud);
    c.map.save(omap);
    c.stats.save(ostats);
    c.inputs.save(oinputs);
    c.bonus.save(obonus);
    c.animseq.save(oanimseq);
    c.attractai.save(oattractai);
    c.logo.save(ologo);
    c.music.save(omusic);
    c.palette.save(opalette);
    c.tiles.save(otiles);
    c.hiscore.save(ohiscore);
    c.carselect.save(ocarselect);
    c.soundint.save(osoundint);
    c.track.save(trackloader);
    video.save(c.video);
    c.seed              = outils::get_random_seed();
    c.car_pal           = config.engine.car_pal;
    c.player_car        = config.engine.player_car;
    c.player_car_colour = config.engine.player_car_colour;
}

void OTwoPlayer::load(int player)
{
    const Context& c = contexts[player];
    c.outrun.load(outrun);
    c.road.load(oroad);
    c.ferrari.load(oferrari);
    c.sprites.load(osprites);
    c.traffic.load(otraffic);
    c.crash.load(ocrash);
    c.initengine.load(oinitengine);
    c.levelobjs.load(olevelobjs);
    c.smoke.load(osmoke);
    c.hud.load(ohud);
    c.map.load(omap);
    c.stats.load(ostats);
    c.inputs.load(oinputs);
    c.bonus.load(obonus);
    c.animseq.load(oanimseq);
    c.attractai.load(oattractai);
    c.logo.load(ologo);
    c.music.load(omusic);
    c.palette.load(opalette);
    c.tiles.load(otiles);
    c.hiscore.load(ohiscore);
    c.carselect.load(ocarselect);
    c.soundint.load(osoundint);
    c.track.load(trackloader);
    video.load(c.video);
    outils::set_random_seed(c.seed);
    config.engine.car_pal           = c.car_pal;
    config.engine.player_car        = c.player_car;
    config.engine.player_car_colour = c.player_car_colour;
    video.palette_bank = player;
    current = player;
}

// Player 1's game as it stands becomes player 2's too: its own outputs, its colours in the second palette bank
void OTwoPlayer::clone()
{
    save(0);
    std::memcpy((void*) &contexts[1], (const void*) &contexts[0], sizeof(Context));
    load(1);
    outputs2 = *outrun.outputs;
    outrun.outputs = &outputs2;
    video.refresh_all_palette();
    save(1);
    load(0);
}

// ------------------------------------------------------------------------------------------------

static const int ROW_CHOICE  = 23; // attract screens: 1 PLAYER  2 PLAYERS
static const int ROW_WAITING = 19; // start line and game over: WAITING FOR PLAYER n
static const int ROW_RESULT  = 22; // course map: the result

static void text_centred(int row, const char* text, uint16_t pal)
{
    const int len = (int) std::strlen(text);
    ohud.blit_text_new((uint16_t) ((40 - len) / 2), (uint16_t) row, text, pal);
}

static void text_clear(int row)
{
    ohud.blit_text_new(0, (uint16_t) row, "                                        ", OHud::GREY);
}

OTwoPlayer::OTwoPlayer()
{
    split = false;
    current = 0;
    starting = false;
    choice = 1;
    wheel_was = 0;
    choice_shown = false;
    split_race = split_hiscore = false;
    go = false;
    results = false;
    win = -1;
    for (int p = 0; p < 2; p++)
    {
        ready[p] = over[p] = done[p] = waiting_shown[p] = false;
        waited[p] = 0;
        hiscore_pos[p] = -1;
    }
    std::memset(res, 0, sizeof(res));
}

bool OTwoPlayer::enabled() const
{
    return config.engine.two_player && outrun.cannonball_mode == Outrun::MODE_ORIGINAL;
}

// ------------------------------------------------------------------------------------------------
// Attract screens
// ------------------------------------------------------------------------------------------------

void OTwoPlayer::draw_choice(bool clear)
{
    if (clear)
    {
        if (choice_shown) text_clear(ROW_CHOICE);
        choice_shown = false;
        return;
    }
    // "1 PLAYER     2 PLAYERS", the choice green
    const int x = (40 - 22) / 2;
    ohud.blit_text_new((uint16_t) x,        ROW_CHOICE, "1 PLAYER", choice == 1 ? OHud::GREEN : OHud::GREY);
    ohud.blit_text_new((uint16_t) (x + 13), ROW_CHOICE, "2 PLAYERS", choice == 2 ? OHud::GREEN : OHud::GREY);
    choice_shown = true;
}

// START pressed: the players wanted (player 2's START: 2), if there are credits for them (free play: always)
int OTwoPlayer::start_wanted(bool held)
{
    int want = 0;
    if (held ? input2.is_pressed(Input::START) : input2.has_pressed(Input::START))     want = 2;
    else if (held ? input.is_pressed(Input::START) : input.has_pressed(Input::START))  want = choice;
    if (!want) return 0;
    if (config.engine.freeplay)
        ostats.credits = (uint8_t) want;
    else if (ostats.credits < want)
        return 0;
    return want;
}

bool OTwoPlayer::title_tick()
{
    if (!enabled())
        return ostats.credits != 0; // the original: a credit starts the game

    // Player 2's coins count too
    if (input2.has_pressed(Input::COIN) && !config.engine.freeplay && ostats.credits < 9)
    {
        ostats.credits++;
        osoundint.queue_sound(sound::COIN_IN);
    }

    // Left / up: 1 player; right / down: 2 players. D-pad, keys, or a steering push from centre, either controller.
    const int wheel = input.a_wheel < 0x80 - 0x30 ? -1 : input.a_wheel > 0x80 + 0x30 ? 1 : 0;
    const bool left  = input.has_pressed(Input::LEFT)  || input.has_pressed(Input::UP)   ||
                       input2.has_pressed(Input::LEFT) || input2.has_pressed(Input::UP)  || (wheel < 0 && wheel_was >= 0);
    const bool right = input.has_pressed(Input::RIGHT) || input.has_pressed(Input::DOWN) ||
                       input2.has_pressed(Input::RIGHT)|| input2.has_pressed(Input::DOWN)|| (wheel > 0 && wheel_was <= 0);
    wheel_was = wheel;
    if (left)  choice = 1;
    if (right) choice = 2;

    const int want = start_wanted(false);
    if (!want)
    {
        draw_choice(false);
        return false;
    }

    draw_choice(true);
    split_race = false;
    results = false;
    omap.clear_rival();
    if (want == 2) choice = 2;
    starting = want == 2;
    return true;
}

bool OTwoPlayer::continue_start()
{
    if (!enabled())
        return ostats.credits && input.is_pressed_clear(Input::START);
    if (split) return false;
    // A START held (this runs between logic ticks, after the press's tick): player 1's for 1 player, player 2's
    // for 2 (no choice shown on this screen)
    choice = 1;
    const int want = start_wanted(true);
    if (!want) return false;
    results = false;
    omap.clear_rival();
    choice = want;
    starting = want == 2;
    return true;
}

// ------------------------------------------------------------------------------------------------
// The race
// ------------------------------------------------------------------------------------------------

void OTwoPlayer::game_starting()
{
    if (starting && enabled() && !split)
        split_race = true;
}

void OTwoPlayer::waiting_text(bool show)
{
    if (show)
    {
        char text[32];
        std::snprintf(text, sizeof text, "WAITING FOR PLAYER %d", current == 0 ? 2 : 1);
        text_centred(ROW_WAITING, text, OHud::PINK);
        waiting_shown[current] = true;
    }
    else if (waiting_shown[current])
    {
        text_clear(ROW_WAITING);
        waiting_shown[current] = false;
    }
}

bool OTwoPlayer::hold_start()
{
    if (!split) return false;
    ready[current] = true;
    if (go)
    {
        waiting_text(false);
        return false;
    }
    // (a tick or two of waiting is just the other game's turn in the frame)
    waiting_text(!ready[current ^ 1] && ++waited[current] > 2);
    return true;
}

void OTwoPlayer::game_over_tick()
{
    if (!over[current])
    {
        if (outrun.decrement_timers())
            over[current] = true;
    }
    else
        waiting_text(!over[current ^ 1]);
}

// ------------------------------------------------------------------------------------------------
// Results
// ------------------------------------------------------------------------------------------------

uint32_t OTwoPlayer::progress_of(const Result& r)
{
    if (r.completed) return 0xFFFFFFFFu;
    // Along the stage as the course map measures it (the road split at a stage's end comes after the stage)
    uint32_t pos = r.road_pos >> 16;
    if (r.split_road) pos += 0x79C;
    if (pos > 0xFFFF) pos = 0xFFFF;
    const uint32_t stage = r.cur_stage < 0 ? 0 : (uint32_t) r.cur_stage;
    return (stage << 16) | pos;
}

// > 0: a went further (or, as far, scored more); < 0: b; 0: a draw
int OTwoPlayer::compare(const Result& a, const Result& b)
{
    if (a.progress != b.progress) return a.progress > b.progress ? 1 : -1;
    if (a.score != b.score)       return a.score > b.score ? 1 : -1;
    return 0;
}

void OTwoPlayer::capture(int player)
{
    Result& r = res[player];
    r.score       = ostats.score;
    r.cur_stage   = ostats.cur_stage;
    for (int i = 0; i < 8; i++) r.routes[i] = ostats.routes[i];
    r.road_pos    = oroad.road_pos;
    r.split_road  = oinitengine.rd_split_state != 0;
    r.completed   = ostats.game_completed != 0;
    r.progress    = progress_of(r);
    r.entry       = ohiscore.make_entry();
    r.custom      = ocarselect.custom();
    r.ferrari_pal = oferrari.ferrari_pal;
}

void OTwoPlayer::finish_race()
{
    // Player 1's game is in the objects: read player 2's, then back
    capture(0);
    save(0);
    load(1);
    capture(1);
    save(1);
    load(0);

    const int c = compare(res[0], res[1]);
    win = c > 0 ? 0 : c < 0 ? 1 : -1;
    results = true;

    OMap::Route route;
    for (int i = 0; i < 8; i++) route.routes[i] = res[1].routes[i];
    route.cur_stage  = res[1].cur_stage;
    route.road_pos   = res[1].road_pos;
    route.split_road = res[1].split_road;
    omap.set_rival(route);

    end_split();
    outrun.game_state = GS_INIT_MAP;
}

void OTwoPlayer::draw_results()
{
    if (!results) return;
    const char* text = win == 0 ? "PLAYER 1 WINS" : win == 1 ? "PLAYER 2 WINS" : "DRAW";
    text_centred(ROW_RESULT, text, OHud::GREEN);

    char line[48];
    char s1[16], s2[16];
    if (res[0].completed) std::snprintf(s1, sizeof s1, "GOAL"); else std::snprintf(s1, sizeof s1, "STAGE %d", res[0].cur_stage + 1);
    if (res[1].completed) std::snprintf(s2, sizeof s2, "GOAL"); else std::snprintf(s2, sizeof s2, "STAGE %d", res[1].cur_stage + 1);
    std::snprintf(line, sizeof line, "1P %s   2P %s", s1, s2);
    text_centred(ROW_RESULT + 2, line, OHud::GREY);
}

int16_t OTwoPlayer::map_look(int player, oentry* sprite, uint32_t minicar, uint8_t zoom)
{
    if (player == 0)
    {
        // Player 1's game is the one running the map
        if (ocarselect.custom())
            return ocarselect.map_car(sprite, minicar, zoom);
        if (oferrari.ferrari_pal != OFerrari::PAL_RED)
            return ocarselect.map_ferrari(sprite, minicar, zoom, oferrari.ferrari_pal);
        osprites.map_palette(sprite);
        return 0;
    }

    // Player 2's car: player 2's Car Select (its choice and its fitting cache) in for the call
    Blob<OCarSelect> mine;
    mine.save(ocarselect);
    contexts[1].carselect.load(ocarselect);
    const int car_pal = config.engine.car_pal, player_car = config.engine.player_car,
              player_car_colour = config.engine.player_car_colour;
    config.engine.car_pal           = contexts[1].car_pal;
    config.engine.player_car        = contexts[1].player_car;
    config.engine.player_car_colour = contexts[1].player_car_colour;

    int16_t x = 0;
    if (res[1].custom)
        x = ocarselect.map_car(sprite, minicar, zoom);
    else if (res[1].ferrari_pal != OFerrari::PAL_RED)
        x = ocarselect.map_ferrari(sprite, minicar, zoom, res[1].ferrari_pal);
    else
        osprites.map_palette(sprite);

    contexts[1].carselect.save(ocarselect);
    mine.load(ocarselect);
    config.engine.car_pal           = car_pal;
    config.engine.player_car        = player_car;
    config.engine.player_car_colour = player_car_colour;
    return x;
}

// ------------------------------------------------------------------------------------------------
// Best OutRunners
// ------------------------------------------------------------------------------------------------

void OTwoPlayer::insert_both(OHiScore& table, const score_entry& e0, const score_entry& e1, int& pos0, int& pos1)
{
    // The higher score goes in first; the other, as high or lower, can't go above it
    const bool first0 = e0.score >= e1.score;
    int a = table.insert_entry(first0 ? e0 : e1);
    int b = table.insert_entry(first0 ? e1 : e0);
    if (a >= 0 && b >= 0 && b <= a) a++;
    if (a >= OHiScore::NO_SCORES) a = -1;
    pos0 = first0 ? a : b;
    pos1 = first0 ? b : a;
}

void OTwoPlayer::setup_hiscore()
{
    if (!results) return;

    insert_both(ohiscore, res[0].entry, res[1].entry, hiscore_pos[0], hiscore_pos[1]);
    ohiscore.preset_entry(hiscore_pos[0]);
    ohiscore.defer_save = true;
    ostats.score = res[0].score;

    // A high score for player 2 only: the tune player 1's game would have played
    if (hiscore_pos[0] < 0 && hiscore_pos[1] >= 0)
    {
        osoundint.queue_sound(sound::PCM_WAVE);
        osoundint.queue_sound(sound::MUSIC_LASTWAVE);
    }
    split_hiscore = true;
}

void OTwoPlayer::hiscore_tick()
{
    if (!done[current])
    {
        if (outrun.decrement_timers())
            done[current] = true;
    }
}

void OTwoPlayer::finish_hiscore()
{
    // Player 2's initials into player 1's table, which is saved
    save(0);
    load(1);
    const int p2 = hiscore_pos[1];
    score_entry e2;
    std::memset(&e2, 0, sizeof(e2));
    if (p2 >= 0) e2 = ohiscore.scores[p2];
    load(0);
    if (p2 >= 0)
    {
        ohiscore.scores[p2].initial1 = e2.initial1;
        ohiscore.scores[p2].initial2 = e2.initial2;
        ohiscore.scores[p2].initial3 = e2.initial3;
    }
    ohiscore.defer_save = false;
    if (hiscore_pos[0] >= 0 || p2 >= 0)
        config.save_scores(true);

    results = false;
    omap.clear_rival();
    end_split();
    outrun.leave_best2();
}

// ------------------------------------------------------------------------------------------------
// The frame
// ------------------------------------------------------------------------------------------------

static void swap_bytes(Input& a, Input& b)
{
    Blob<Input> t;
    t.save(a);
    std::memcpy((void*) &a, (const void*) &b, sizeof(Input));
    t.load(b);
}

void OTwoPlayer::swap_input()
{
    swap_bytes(input, input2);
}

void OTwoPlayer::begin_split(bool race)
{
    clone();
    // Player 2's game: its own car colour (no Car Select: blue, or red if player 1's is blue), its score
    load(1);
    if (race)
    {
        const int colour = config.engine.car_pal == 1 ? 0 : 1;
        if (config.engine.car_select)
            ocarselect.choose(0, colour);
        else
            oferrari.set_colour(colour);
    }
    else
    {
        // The name entry: player 2's own, from the start
        ohiscore.init();
        ohiscore.preset_entry(hiscore_pos[1]);
        ohiscore.defer_save = true;
        ostats.score = res[1].score;
        ostats.time_counter = config.engine.hiscore_timer;
        ostats.frame_counter = ostats.frame_reset;
    }
    save(1);
    load(0);

    // Player 2 used a credit too
    if (race && ostats.credits > 0 && !config.engine.freeplay)
        ostats.credits--;
    if (race && config.engine.freeplay)
        ostats.credits = 0;

    for (int p = 0; p < 2; p++)
    {
        ready[p] = over[p] = done[p] = waiting_shown[p] = false;
        waited[p] = 0;
    }
    go = false;
    split = true;
    starting = false;
    video.start_split(config.engine.split_layout);

    // Both halves for this frame
    video.draw_view(0);
    save(0);
    load(1);
    video.draw_view(1);
    save(1);
    load(0);
}

void OTwoPlayer::end_split()
{
    if (!split) return;
    split = false;
    if (current != 0) load(0);
    video.end_split();
    video.palette_bank = 0;
}

void OTwoPlayer::stop()
{
    if (split)
    {
        if (current != 0) load(0);
        split = false;
        video.end_split();
    }
    video.palette_bank = 0;
    ohiscore.defer_save = false;
    omap.clear_rival();
    split_race = split_hiscore = false;
    starting = false;
    results = false;
    go = false;
}

void OTwoPlayer::frame(bool tick_frame)
{
    if (!split)
    {
        outrun.tick(tick_frame);
        if (tick_frame)
        {
            input.frame_done();
            input2.frame_done(); // player 2's presses on the attract screens
        }
        osoundint.tick();
    }
    else
    {
        // Player 1 (its controls read already)
        outrun.tick(tick_frame);
        if (tick_frame) input.frame_done();
        osoundint.tick();
        video.draw_view(0);
        save(0);

        // Player 2, on the second controller
        load(1);
        swap_input();
        if (tick_frame)
        {
            oinputs.tick();
            oinputs.do_gear();
        }
        outrun.tick(tick_frame);
        if (tick_frame)
        {
            input.set_rumble(outrun.outputs->is_set(OOutputs::D_MOTOR), config.controls.rumble);
            input.frame_done();
        }
        osoundint.queue_clear(); // player 2's game is silent
        video.draw_view(1);
        swap_input();
        save(1);
        load(0);

        // Coins on player 2's controller during the race: player 1's game keeps the credits
        {
            Context& c2 = contexts[1];
            OStats& s2 = c2.stats.get();
            if (s2.credits != ostats.credits)
            {
                if (s2.credits > ostats.credits) ostats.credits = s2.credits;
                s2.credits = ostats.credits;
            }
        }

        if (ready[0] && ready[1]) go = true;
    }

    // Requests from the ticks
    if (split_race)
    {
        split_race = false;
        begin_split(true);
    }
    else if (split_hiscore)
    {
        split_hiscore = false;
        begin_split(false);
    }
    else if (split)
    {
        const int state0 = outrun.game_state;
        const int state1 = contexts[1].outrun.get().game_state;
        if (over[0] && over[1] && state0 == GS_GAMEOVER && state1 == GS_GAMEOVER)
            finish_race();
        else if (done[0] && done[1] && state0 == GS_BEST2 && state1 == GS_BEST2)
            finish_hiscore();
    }
}
