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
      - Then the Best OutRunners screen, split again: both scores are in the
        table, and each player enters their initials on their own half at
        the same time (a player without a high score sees their score).

    See license.txt for more details.
***************************************************************************/

#pragma once

#include "stdint.hpp"
#include "engine/ohiscore.hpp"

struct oentry;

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
    // GS_INIT_BEST2 after a 2 player game: both scores into the table; the name entry splits at the end of the frame
    void setup_hiscore();
    // GS_BEST2 in a split game, in place of its timer: waits there for the other player
    void hiscore_tick();

    // ---------------------------------------------------------------------------------------------
    // The frontend's hooks (main.cpp, port/engine.cpp)
    // ---------------------------------------------------------------------------------------------

    // The game's tick in place of outrun.tick(), input.frame_done() and osoundint.tick() (the caller has run
    // oinputs.tick() for player 1, as before)
    void frame(bool tick_frame);
    // Back to one game, player 1's (the menu, a new game)
    void stop();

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

private:
    // 1 or 2, highlighted on the attract screens
    int choice;
    int wheel_was;
    bool choice_shown;

    // A 2 player game chosen, not yet at the start line
    bool starting;
    // Requests made during a tick, done at the end of the frame
    bool split_race;
    bool split_hiscore;

    // Start line: both on it, then the lights for both at once
    bool ready[2];
    bool go;
    bool waiting_shown[2];
    int waited[2];
    // Time up (or the goal), and name entry over, per player
    bool over[2];
    bool done[2];

    bool results;
    Result res[2];
    int win;
    int hiscore_pos[2];

    void begin_split(bool race);
    void end_split();
    void finish_race();
    void finish_hiscore();
    void capture(int player);
    void swap_input();
    void draw_choice(bool clear);
    int start_wanted(bool held);
    void waiting_text(bool show);
};

extern OTwoPlayer otwoplayer;
