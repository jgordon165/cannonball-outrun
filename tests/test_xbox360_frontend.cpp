// The Xbox 360 frontend's parts that need no console (platform/xbox360/pad_map.h, audio_queue.h), on the PC and
// big-endian under qemu: the controller's mapping into the engine's Input, through to its analog values, and
// the audio queue's pacing, underrun and backlog handling.
#include <cmath>
#include <cstdio>
#include <vector>

#include "audio_queue.h"
#include "pad_map.h"
#include "port/input.hpp"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static void pad_tests()
{
    // Triggers and sticks
    CHECK(x360::trigger_axis(0) == 0);
    CHECK(x360::trigger_axis(8) == 0);
    CHECK(x360::trigger_axis(255) == 32767);
    CHECK(x360::trigger_axis(128) > 15000 && x360::trigger_axis(128) < 17000);
    CHECK(x360::stick_axis(1000, 3276) == 0);
    CHECK(x360::stick_axis(32767, 3276) == 32767);
    CHECK(x360::stick_axis(-32768, 3276) == -32767);

    // Into the engine, with config.xml's defaults (every padconfig and axis -1, analog on, wheel zone 75)
    int keyconfig[12] = {}, padconfig[15], axis[4] = { -1, -1, -1, -1 }, asettings[2] = { 75, 0 };
    bool invert[3] = {};
    for (int& p : padconfig) p = -1;
    input.init(0, keyconfig, padconfig, 1, axis, invert, asettings);
    CHECK(padconfig[0] == Input::PAD_RB && padconfig[4] == Input::PAD_START && padconfig[6] == Input::PAD_BACK);
    CHECK(axis[0] == Input::AXIS_LEFTX && axis[1] == Input::AXIS_TRIGGERRIGHT && axis[2] == Input::AXIS_TRIGGERLEFT);

    bool buttons[Input::PAD_BUTTONS];
    int16_t axes[Input::PAD_AXES];
    x360::Pad pad;
    pad.buttons = x360::kStart | x360::kY | x360::kDpadLeft | x360::kGuide;
    pad.right_trigger = 255;
    pad.lx = -32768;
    x360::map_pad(pad, buttons, axes);
    input.set_pad(true, buttons, axes);
    CHECK(input.gamepad);
    CHECK(input.is_pressed(Input::START) && input.has_pressed(Input::START));
    CHECK(input.is_pressed(Input::COIN));
    CHECK(input.is_pressed(Input::LEFT));
    CHECK(!input.is_pressed(Input::MENU)); // the Guide button is not Back
    CHECK(input.a_accel == 0xff);
    CHECK(input.a_wheel == 0x40); // hard left
    CHECK(input.joy_button >= 0);
    input.frame_done();
    CHECK(!input.has_pressed(Input::START));

    // Release everything: centre wheel, no throttle
    x360::map_pad(x360::Pad{}, buttons, axes);
    input.set_pad(true, buttons, axes);
    CHECK(!input.is_pressed(Input::START) && !input.is_pressed(Input::LEFT));
    CHECK(input.a_accel == 0);
    CHECK(input.a_wheel == 0x80);

    // Unplugged: nothing held
    pad.buttons = x360::kA;
    x360::map_pad(pad, buttons, axes);
    input.set_pad(false, buttons, axes);
    CHECK(!input.gamepad && !input.is_pressed(Input::GEAR1));

    uint16_t l, r;
    x360::rumble_speeds(0.f, l, r);
    CHECK(l == 0 && r == 0);
    x360::rumble_speeds(1.f, l, r);
    CHECK(l == 65535 && r > 0);

    // The picture's shape keeps the arcade's pixel shape: 320x224 on 4:3, whatever is added or doubled
    auto near = [](float a, float b) { return a > b - 0.001f && a < b + 0.001f; };
    CHECK(near(x360::screen_aspect(320, 224), 4.0f / 3.0f));
    CHECK(near(x360::screen_aspect(640, 448), 4.0f / 3.0f));      // hi-res
    CHECK(near(x360::screen_aspect(398, 224), 4.0f / 3.0f * 398.0f / 320.0f)); // widescreen
    CHECK(near(x360::screen_aspect(640, 224), 8.0f / 3.0f));      // 2 players side by side
    CHECK(near(x360::screen_aspect(320, 448), 2.0f / 3.0f));      // 2 players stacked
    CHECK(near(x360::screen_aspect(796, 224), 4.0f / 3.0f * 796.0f / 320.0f));
}

static void audio_tests()
{
    using Q = x360::AudioQueue;
    float left[Q::kBlock], right[Q::kBlock];

    // Silence until the cushion is queued, then the samples as pushed (scaled to -1..1)
    {
        Q q;
        std::vector<int16_t> frame(800 * 2);
        for (int i = 0; i < 800; i++) { frame[i * 2] = 16384; frame[i * 2 + 1] = -16384; }
        q.push(frame.data(), 800);
        q.fill(left, right);
        CHECK(left[0] == 0.f && right[0] == 0.f); // 800 < cushion
        q.push(frame.data(), 800);
        q.push(frame.data(), 800);
        q.fill(left, right);
        CHECK(std::fabs(left[10] - 0.5f) < 1e-4f && std::fabs(right[10] + 0.5f) < 1e-4f);
        CHECK(q.underruns() == 0);
    }

    // The game at 60 frames a second against the driver's 187.5 blocks a second, with the game a little slow
    // (59.94 Hz, an NTSC display): the queue settles near its cushion, plays slower to hold it, no gaps.
    {
        Q q;
        std::vector<int16_t> frame(800 * 2, 1000);
        double game_clock = 0.0, audio_clock = 0.0;
        const double game_period = 1.0 / 59.94, block_period = double(Q::kBlock) / Q::kRate;
        for (double t = 0.0; t < 60.0; t += 0.0005)
        {
            if (t >= game_clock) { q.push(frame.data(), 800); game_clock += game_period; }
            if (t >= audio_clock) { q.fill(left, right); audio_clock += block_period; }
        }
        std::printf("audio: level %d frames, ratio %.5f, %u underruns\n", q.level(), q.ratio(), q.underruns());
        CHECK(q.underruns() <= 1); // the start may count one while priming
        CHECK(q.ratio() < 1.0);
        CHECK(q.level() > Q::kCushion / 2 && q.level() < Q::kCushion * 2);
    }

    // A backlog (the Guide open while the game ran) is dropped, not played late
    {
        Q q;
        std::vector<int16_t> frame(800 * 2, 1);
        for (int i = 0; i < 30; i++) q.push(frame.data(), 800); // half a second
        CHECK(q.dropped() == 1);
        CHECK(q.level() < Q::kBacklog);
    }
}

int main(int, char**)
{
    pad_tests();
    audio_tests();
    std::printf(failures ? "xbox360 frontend: %d failures\n" : "xbox360 frontend: ok\n", failures);
    return failures ? 1 : 0;
}
