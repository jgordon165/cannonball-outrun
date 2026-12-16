/***************************************************************************
    Input without SDL (CANNONBALL_PORT builds: Xbox 360, the headless tests).

    The same Input class the engine sees in sdl2/input.hpp, fed by the
    frontend instead of SDL's events. Buttons and axes keep SDL's
    GameController numbering, so config.xml's padconfig and axis entries, the
    defaults and the menu's gamepad redefine work unchanged:

      buttons  A 0, B 1, X 2, Y 3, BACK 4, GUIDE 5, START 6, LSTICK 7,
               RSTICK 8, LB 9, RB 10, DPAD up 11, down 12, left 13, right 14
      axes     LEFTX 0, LEFTY 1, RIGHTX 2, RIGHTY 3, TRIGGERLEFT 4,
               TRIGGERRIGHT 5; sticks -32768..32767, triggers 0..32767

    See license.txt for more details.
***************************************************************************/

#pragma once

#include "../stdint.hpp"

class Input
{
public:
    enum presses
    {
        LEFT  = 0,
        RIGHT = 1,
        UP    = 2,
        DOWN  = 3,
        ACCEL = 4,
        BRAKE = 5,
        GEAR1 = 6,
        GEAR2 = 7,

        START = 8,
        COIN  = 9,
        VIEWPOINT = 10,

        PAUSE = 11,
        STEP  = 12,
        TIMER = 13,
        MENU = 14,
    };

    enum pad_buttons
    {
        PAD_A = 0, PAD_B, PAD_X, PAD_Y, PAD_BACK, PAD_GUIDE, PAD_START, PAD_LSTICK, PAD_RSTICK,
        PAD_LB, PAD_RB, PAD_DPAD_UP, PAD_DPAD_DOWN, PAD_DPAD_LEFT, PAD_DPAD_RIGHT, PAD_BUTTONS
    };

    enum pad_axes
    {
        AXIS_LEFTX = 0, AXIS_LEFTY, AXIS_RIGHTX, AXIS_RIGHTY, AXIS_TRIGGERLEFT, AXIS_TRIGGERRIGHT, PAD_AXES
    };

    bool keys[15];
    bool keys_old[15];

    enum limits
    {
        SW_LEFT   = 0,
        SW_CENTRE = 1,
        SW_RIGHT  = 2,
    };
    bool motor_limits[3];

    // Has gamepad been found?
    bool gamepad;

    // Gamepad supports rumble?
    int rumble_supported;

    // Use analog controls
    int analog;

    // Latch last key press for redefines (no keyboard: stays -1)
    int key_press;

    // Latch last joystick button press for redefines
    int16_t joy_button;

    // Analog Controls
    int wheel, a_wheel;
    int a_accel;
    int a_brake;
    int a_motor;

    // Called with the controller (init's pad_id) and the motor strength (0 stops it) when the engine asks for rumble
    void (*rumble_hook)(int pad, float strength);

    Input(void);
    ~Input(void);

    void init(int, int*, int*, const int, int*, bool*, int*);
    void open_joy();
    void close_joy();

    // The frontend: a controller's state, once per frame. Changes become presses and axis moves.
    void set_pad(bool connected, const bool buttons[PAD_BUTTONS], const int16_t axes[PAD_AXES]);
    // Function presses that have no gamepad binding (pause, step, timer)
    void set_key(presses p, bool pressed);

    void frame_done();
    bool is_pressed(presses p);
    bool is_pressed_clear(presses p);
    bool has_pressed(presses p);
    void reset_axis_config();
    int get_axis_config();
    void set_rumble(bool, float strength = 1.0f);

private:
    static const int CENTRE = 0x80;

    // Configurations for joypad
    int pad_id;
    int* pad_config;
    int* key_config;
    int* axis;
    bool* invert;

    int wheel_zone;
    int wheel_dead;

    // Last axis used
    int axis_last, axis_counter, axis_config;

    // The pad as last seen, to turn its state into events
    bool last_buttons[PAD_BUTTONS];
    int16_t last_axes[PAD_AXES];

    void bind_axis(int ax, int offset);
    void bind_button(int button, int offset);
    void handle_joy(const uint8_t, const bool);
    void handle_axis(const uint8_t axis, const int16_t value);
    void store_last_axis(const uint8_t axis, const int16_t value);
    int scale_trigger(const int);
};

extern Input input;
// Player 2's controller (2 player mode)
extern Input input2;
