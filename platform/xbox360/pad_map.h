// Xbox 360 controller to the engine's Input (port/input.hpp), without xsdk so the host tests run it
// (tests/test_xbox360_frontend.cpp). The pad is XamInputGetState's: buttons are its INPUT_GAMEPAD_* bits, sticks
// signed 16 bits, triggers 0..255. The engine sees SDL GameController numbering, so config.xml's padconfig and
// the menu's REDEFINE GAMEPAD work as on the desktop.
//
// Default layout (the desktop's GameController defaults, Input::open_joy):
//   left stick: steer            right / left trigger: accelerate / brake (analog)
//   RB / LB: accelerate / brake (digital)    A: gear (B: high gear when gears are separate)
//   Start: start   Y: coin   X: view   Back: menu   D-pad: steer and menus
#pragma once
#include <cstdint>

#include "port/input.hpp"

namespace x360 {

// XamInputGetState's button bits (xsdk/kernel.h, INPUT_GAMEPAD_*).
enum PadBit : uint16_t {
    kDpadUp = 0x0001, kDpadDown = 0x0002, kDpadLeft = 0x0004, kDpadRight = 0x0008,
    kStart = 0x0010, kBack = 0x0020, kLeftThumb = 0x0040, kRightThumb = 0x0080,
    kLeftShoulder = 0x0100, kRightShoulder = 0x0200, kGuide = 0x0400,
    kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000
};

struct Pad {
    uint16_t buttons = 0;
    uint8_t left_trigger = 0, right_trigger = 0;
    int16_t lx = 0, ly = 0, rx = 0, ry = 0;
};

// A trigger, 0..255, to a GameController trigger axis, 0..32767: a little dead zone at rest (they read slightly
// above 0), then the rest of the travel spread over the whole range.
inline int16_t trigger_axis(uint8_t value) {
    constexpr int kRest = 8;
    if (value <= kRest) return 0;
    return int16_t((int(value) - kRest) * 32767 / (255 - kRest));
}

// A stick's axis with a dead zone (fraction of full travel, in 1/32768ths), the rest rescaled to full range.
inline int16_t stick_axis(int16_t value, int dead) {
    const int v = value;
    const int magnitude = v < 0 ? -v : v;
    if (magnitude <= dead) return 0;
    const int full = v < 0 ? 32768 : 32767; // each side's whole travel reaches the end of the range
    const int scaled = (magnitude - dead) * 32767 / (full - dead);
    const int clamped = scaled > 32767 ? 32767 : scaled;
    return int16_t(v < 0 ? -clamped : clamped);
}

// The pad's state to the engine's buttons and axes (Input::set_pad's arguments).
inline void map_pad(const Pad& pad, bool buttons[Input::PAD_BUTTONS], int16_t axes[Input::PAD_AXES]) {
    static const struct { uint16_t bit; int button; } kMap[] = {
        { kA, Input::PAD_A }, { kB, Input::PAD_B }, { kX, Input::PAD_X }, { kY, Input::PAD_Y },
        { kBack, Input::PAD_BACK }, { kStart, Input::PAD_START }, { kLeftThumb, Input::PAD_LSTICK },
        { kRightThumb, Input::PAD_RSTICK }, { kLeftShoulder, Input::PAD_LB }, { kRightShoulder, Input::PAD_RB },
        { kDpadUp, Input::PAD_DPAD_UP }, { kDpadDown, Input::PAD_DPAD_DOWN }, { kDpadLeft, Input::PAD_DPAD_LEFT },
        { kDpadRight, Input::PAD_DPAD_RIGHT },
    };
    for (int b = 0; b < Input::PAD_BUTTONS; b++) buttons[b] = false;
    for (const auto& m : kMap) buttons[m.button] = (pad.buttons & m.bit) != 0;
    // The Guide button is XAM's: never the game's.
    constexpr int kStickDead = 32768 / 10; // sticks read a little off centre at rest (xsdk docs/GUIDE.md)
    axes[Input::AXIS_LEFTX] = stick_axis(pad.lx, kStickDead);
    // GameController's Y axes are down-positive; XInput's are up-positive
    axes[Input::AXIS_LEFTY] = stick_axis(pad.ly == -32768 ? 32767 : int16_t(-pad.ly), kStickDead);
    axes[Input::AXIS_RIGHTX] = stick_axis(pad.rx, kStickDead);
    axes[Input::AXIS_RIGHTY] = stick_axis(pad.ry == -32768 ? 32767 : int16_t(-pad.ry), kStickDead);
    axes[Input::AXIS_TRIGGERLEFT] = trigger_axis(pad.left_trigger);
    axes[Input::AXIS_TRIGGERRIGHT] = trigger_axis(pad.right_trigger);
}

// The shape of the engine's picture (width x height pixels) on screen: the arcade's 320x224 fills a 4:3 monitor, so
// every mode keeps that pixel shape (widescreen's extra columns, hi-res's doubled pixels, the 2 player mode's two
// screens side by side or one above the other).
inline float screen_aspect(int width, int height) {
    if (width <= 0 || height <= 0) return 4.0f / 3.0f;
    return (4.0f * 224.0f) / (3.0f * 320.0f) * float(width) / float(height);
}

// The engine's motor (0..1) to the controller's two motors.
inline void rumble_speeds(float strength, uint16_t& left, uint16_t& right) {
    if (strength <= 0.f) { left = right = 0; return; }
    if (strength > 1.f) strength = 1.f;
    left = uint16_t(strength * 65535.f);
    right = uint16_t(strength * 32767.f);
}

} // namespace x360
