/***************************************************************************
    2 Player Mode (enhancement).

    Two games of OutRun at once, split screen: whoever gets furthest before
    their time runs out wins.

    With config.engine.two_player on (Arcade mode), the attract screens offer
    1 PLAYER or 2 PLAYERS (left and right choose, START starts; player 2's
    START starts a 2 player game). Player 1 picks the music. At the start
    line the game becomes two: player 2's is a copy of player 1's, so both
    races begin alike (the same traffic), and from then on each runs on its
    own, player 2's on the second controller.

    The engine is a set of global objects (the arcade's RAM), so each
    player's game is a copy of all of them (a Context): every frame player
    1's game ticks and is drawn as the left (or top) half of the picture,
    is put away, player 2's is put in its place, ticks and is drawn as the
    other half, then player 1's comes back. Player 2's palette goes to a
    second bank of the renderer's colours, so both halves keep their own.
    Sound is player 1's game's.

      - Car Select on: each player picks a car and colour on their half,
        and the lights wait for both. Off: player 2's Ferrari is blue (red
        if player 1's is blue).
      - A player whose time runs out (or who reaches the goal) waits at
        GAME OVER for the other.
      - Then one screen again: the course map with both cars driving their
        routes, in their own cars and colours, and the result.
      - Then the Best OutRunners screen: both scores are in the table, and
        each player enters their initials in turn, player 1 then player 2,
        on player 2's controller for player 2 (a player without a high
        score sees their score).
      - Both races are on the same roads: when both players are on the same
        stage and route, each sees the other's car on the road ahead as
        traffic (in the other's car and colour), and runs into it as into
        traffic.
      - Player 2's game has a sound program and PCM chip of its own, mixed
        in: its engine, traffic noise and effects (no music or voices,
        which player 1's game plays).

    See license.txt for more details.
***************************************************************************/

#pragma once

#include "stdint.hpp"
#include "engine/ohiscore.hpp"

struct oentry;
class SegaPCM;

class OTwoPlayer
{
public:
    // Results of each player's race
    struct Result
    {
        uint32_t score;
        int8_t cur_stage;          // stages passed (0: the first)
        uint16_t routes[8];
        uint32_t road_pos;
        bool split_road;
        bool completed;            // reached a goal
        uint32_t progress;         // how far: compared to find the winner
        score_entry entry;         // the Best OutRunners entry for this game
        bool custom;               // Car Select: driving a traffic vehicle
        uint16_t ferrari_pal;      // the Ferrari's colour (OFerrari::ferrari_pal)
    };

    // Two games running, split screen
    bool split;
    // Whose game is in the engine's objects (0: player 1, 1: player 2)
    int current;

    OTwoPlayer();

    // Is the mode on: the enhancement, in the Arcade mode
    bool enabled() const;

    // ---------------------------------------------------------------------------------------------
    // The engine's hooks (engine/outrun.cpp)
    // ---------------------------------------------------------------------------------------------

    // The attract screens, each logic tick, in place of the original start on a credit: the 1 or 2 player choice.
    // Returns true when a game starts (a credit for each player; with free play, START).
    bool title_tick();
    // The Best OutRunners screen after a game: START (player 2's: a 2 player game) with the credits for it
    bool continue_start();
    // Free play's START: left to title_tick when the mode is on
    bool owns_start() const { return enabled(); }

    // Start line (GS_INIT_GAME): a 2 player game splits here, at the end of the frame
    void game_starting();
    // GS_START1 once the car is chosen: true to hold the start until both players are on the line
    bool hold_start();
    // GS_GAMEOVER in a split game, in place of its timer: waits there for the other player
    void game_over_tick();
    // GS_INIT_MAP: the result, over the map
    bool has_results() const { return results; }
    void draw_results();
    // The course map's cars in the results: sets the sprite's look for a player's car (their vehicle, or their
    // Ferrari in its colour) and returns the x offset that puts it where the minicar would be
    int16_t map_look(int player, oentry* sprite, uint32_t minicar, uint8_t zoom);
    // GS_INIT_BEST2 after a 2 player game: both scores into the table, then player 1's name entry
    void setup_hiscore();
    // GS_BEST2 after a 2 player game: each player's turn, in place of its timer
    bool hiscore_active() const { return hs_turn >= 0; }
    void hiscore_tick();
    // The other player's car on this player's road (after the traffic, each tick of a race in a split game)
    void rival_tick();
    // The start banner across the split screen, as a sprite is built: 0 not the banner (or no split), -1 not on this
    // player's screen, 1 drawn across the screen columns left .. left + span (lo-res pixels). Side by side its left
    // half fills player 1's screen and its right half player 2's: one banner over both; one above the other,
    // each screen has both halves, edge to edge.
    int banner_span(const oentry* sprite, int16_t& left, int16_t& span) const;

    // Player 2's sound chip, to mix in (NULL when it's not playing)
    SegaPCM* second_pcm() const;

    // ---------------------------------------------------------------------------------------------
    // The frontend's hooks (main.cpp, port/engine.cpp)
    // ---------------------------------------------------------------------------------------------

    // The game's tick in place of outrun.tick(), input.frame_done() and osoundint.tick() (the caller has run
    // oinputs.tick() for player 1, as before)
    void frame(bool tick_frame);
    // Back to one game, player 1's (the menu, a new game)
    void stop();
    // Player 2's controller is read this frame (player 2's name entry): the frontends poll it
    bool wants_pad2() const;

    // For the tests: who won (0, 1; -1 a draw) and each player's result
    int winner() const { return win; }
    const Result& result(int player) const { return res[player]; }
    static uint32_t progress_of(const Result& r);
    static int compare(const Result& a, const Result& b);
    // Both entries into a table: positions (-1 off the table), higher score first
    static void insert_both(OHiScore& table, const score_entry& e0, const score_entry& e1, int& pos0, int& pos1);
    // The game in the engine's objects now goes away and the other's comes in (tests)
    void save(int player);
    void load(int player);
    // Player 1's game as it stands becomes player 2's too (tests)
    void clone();
    // The start banner's halves, from the start line as set up (the race's split; tests)
    void find_banner();
    // Before the lights go green, each car is held in the middle of its own road: player 1 the left-hand road,
    // player 2 the right-hand (road0 and road1 are car_x_pos plus and minus the road's width from the car)
    void hold_start_place(int player);

private:
    // 1 or 2, highlighted on the attract screens
    int choice;
    int wheel_was;
    bool choice_shown;

    // A 2 player game chosen, not yet at the start line
    bool starting;
    // Requests made during a tick, done at the end of the frame
    bool split_race;

    // Start line: both on it, then the lights for both at once
    bool ready[2];
    bool go;
    bool waiting_shown[2];
    int waited[2];
    // Time up (or the goal), per player
    bool over[2];

    bool results;
    Result res[2];
    int win;
    int hiscore_pos[2];
    // Whose name entry is on screen (-1: not a 2 player game's)
    int hs_turn;

    // Each player's car as the other sees it: where it is and how it looks, after its last tick
    struct Peer
    {
        bool racing;         // in the race, not in a road split
        int8_t stage;
        uint16_t route;      // OStats::route_info
        uint32_t road_pos;
        int16_t car_x;       // OInitEngine::car_x_pos
        uint16_t speed;      // OInitEngine::car_increment >> 16
        uint32_t addr;       // the car's sprite as drawn
        uint16_t pal;
        bool hflip;
        uint8_t zoom;
        bool ferrari;        // the Ferrari, not a Car Select vehicle
    } peer[2];

    void capture_peer(int player);
    // A bump for a player from the other's car running into theirs (side it came from), applied on their next tick
    int8_t bump_pending[2];

    bool sound2;
    void start_sound2();

    // config.tick_fps before the split (the split runs at 30), 0 for none
    int saved_tick_fps;

    // The start banner's two halves: their jump table entries (OLevelObjs::init_startline_sprites' 46 and 47) and
    // frames, left half first, while the race's start line is set up
    bool banner_on;
    uint8_t banner_entry[2];
    uint32_t banner_addr[2];
    // The start line: player 2 on the right-hand road (when the road's width isn't known, this far right:
    // car_x_pos), player 1 in the middle as the game puts it, and the start line's traffic this much further down
    // the road (12 lengths of road: road_pos units)
    static const int16_t START_OFFSET = 0xB0;
    static const int64_t START_TRAFFIC_PUSH = (int64_t) 12 << 16;
    static bool on_road();

    void begin_split(bool race);
    void end_split();
    void finish_race();
    void start_turn(int player);
    void capture(int player);
    void swap_input();
    void draw_choice(bool clear);
    int start_wanted(bool held);
    void waiting_text(bool show);
};

extern OTwoPlayer otwoplayer;
