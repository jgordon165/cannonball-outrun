/***************************************************************************
    Input without SDL (port/input.hpp).

    sdl2/input.cpp's handling of a GameController, driven by set_pad instead
    of SDL's events: same bindings, same analog scaling, same redefine
    latches.

    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#include <cstdlib>
#include <cstring>

#include "port/input.hpp"

Input input;
Input input2;

Input::Input(void)
{
    gamepad          = false;
    rumble_supported = false;
    rumble_hook      = nullptr;
    analog           = 0;
    key_press        = -1;
    joy_button       = -1;
    wheel = a_wheel  = CENTRE;
    a_accel = a_brake = a_motor = 0;
    pad_config = key_config = axis = nullptr;
    invert = nullptr;
    wheel_zone = wheel_dead = 0;
    pad_id = 0;
    memset(keys, 0, sizeof(keys));
    memset(keys_old, 0, sizeof(keys_old));
    memset(motor_limits, 0, sizeof(motor_limits));
    memset(last_buttons, 0, sizeof(last_buttons));
    memset(last_axes, 0, sizeof(last_axes));
    reset_axis_config();
}

Input::~Input(void)
{
}

void Input::init(int pad_id, int* key_config, int* pad_config, int analog, int* axis, bool* invert, int* analog_settings)
{
    this->pad_id      = pad_id;
    this->key_config  = key_config;
    this->pad_config  = pad_config;
    this->analog      = analog;
    this->axis        = axis;
    this->invert      = invert;
    this->wheel_zone  = analog_settings[0];
    this->wheel_dead  = analog_settings[1];
    motor_limits[0] = motor_limits[1] = motor_limits[2] = 0;
    open_joy();
}

// The same defaults as a recognised SDL GameController (sdl2/input.cpp)
void Input::open_joy()
{
    bind_axis(AXIS_LEFTX, 0);          // Analog: Default Steering Axis
    bind_axis(AXIS_TRIGGERRIGHT, 1);   // Analog: Default Accelerate Axis
    bind_axis(AXIS_TRIGGERLEFT, 2);    // Analog: Default Brake Axis
    bind_button(PAD_RB, 0);            // Digital Controls. Map 'Right Shoulder' to Accelerate
    bind_button(PAD_LB, 1);            // Digital Controls. Map 'Left Shoulder' to Brake
    bind_button(PAD_A, 2);             // Digital Controls. Map 'A' to Gear 1
    bind_button(PAD_B, 3);             // Digital Controls. Map 'B' to Gear 2 (has to be enabled)
    bind_button(PAD_START, 4);         // Digital Controls. Map 'START'
    bind_button(PAD_Y, 5);             // Digital Controls. Map 'Y' to Coin
    bind_button(PAD_BACK, 6);          // Digital Controls. Map 'Back' to Menu Button
    bind_button(PAD_X, 7);             // Digital Controls. Map 'X' to Change View
    bind_button(PAD_DPAD_UP, 8);       // Digital Controls. Map D-Pad
    bind_button(PAD_DPAD_DOWN, 9);
    bind_button(PAD_DPAD_LEFT, 10);
    bind_button(PAD_DPAD_RIGHT, 11);

    reset_axis_config();
    wheel = a_wheel = CENTRE;
}

void Input::bind_axis(int ax, int offset)
{
    if (axis && axis[offset] == -1) axis[offset] = ax;
}

void Input::bind_button(int button, int offset)
{
    if (pad_config && pad_config[offset] == -1) pad_config[offset] = button;
}

void Input::close_joy()
{
    set_rumble(false);
    gamepad = false;
}

void Input::set_pad(bool connected, const bool buttons[PAD_BUTTONS], const int16_t axes[PAD_AXES])
{
    gamepad = connected;
    if (!pad_config || !axis) return;

    for (int b = 0; b < PAD_BUTTONS; b++)
    {
        const bool down = connected && buttons[b];
        if (down == last_buttons[b]) continue;
        last_buttons[b] = down;
        if (down) joy_button = b; // Latch joystick button presses for redefines
        handle_joy(b, down);
    }

    for (int a = 0; a < PAD_AXES; a++)
    {
        const int16_t value = connected ? axes[a] : 0;
        if (value == last_axes[a]) continue;
        last_axes[a] = value;
        handle_axis(a, value);
    }
}

void Input::set_key(presses p, bool pressed)
{
    keys[p] = pressed;
}

// Detect whether a key press change has occurred
bool Input::has_pressed(presses p)
{
    return keys[p] && !keys_old[p];
}

// Detect whether key is still pressed
bool Input::is_pressed(presses p)
{
    return keys[p];
}

// Detect whether pressed and clear the press
bool Input::is_pressed_clear(presses p)
{
    bool pressed = keys[p];
    keys[p] = false;
    return pressed;
}

// Denote that a frame has been done by copying key presses into previous array
void Input::frame_done()
{
    memcpy(&keys_old, &keys, sizeof(keys));
}

void Input::handle_axis(const uint8_t ax, const int16_t value)
{
    // Analog Controls
    if (analog)
    {
        int workingv = value;
        store_last_axis(ax, value);

        // Steering
        // OutRun requires values between 0x48 and 0xb8.
        if (ax == axis[0])
        {
            wheel = ((value + 0x8000) / 0x100); // Back up this value for cab diagnostics only

            int percentage_adjust = ((wheel_zone) << 8) / 100;
            int adjusted = value + ((value * percentage_adjust) >> 8);

            // Make 0 hard left, and 0x80 centre value.
            adjusted = ((adjusted + (1 << 15)) >> 9);
            adjusted += 0x40; // Centre

            if (adjusted < 0x40)
                adjusted = 0x40;
            else if (adjusted > 0xC0)
                adjusted = 0xC0;

            // Remove Dead Zone
            if (wheel_dead)
            {
                if (std::abs(CENTRE - adjusted) <= wheel_dead)
                    adjusted = CENTRE;
            }

            a_wheel = adjusted;
        }
        // Accelerator [Single Axis]
        else if (ax == axis[1])
        {
            a_accel = scale_trigger(invert[1] ? -workingv : workingv);
            if (a_accel > 0xff) a_accel = 0xff;
        }

        // Brake [Single Axis]
        else if (ax == axis[2])
        {
            a_brake = scale_trigger(invert[2] ? -workingv : workingv);
            if (a_brake > 0xff) a_brake = 0xff;
        }

        // Motor Banking (Moving Cabient Only with SmartyPi)
        else if (ax == axis[3])
        {
            a_motor = scale_trigger(workingv);
        }
    }
}

// Controller triggers range from 0 to 32767: scale to 0..0xFF
int Input::scale_trigger(const int value)
{
    return value / 0x80;
}

// ------------------------------------------------------------------------------------------------
// Store the last analog axis to be pressed and depressed beyond the cap value for config purposes
// ------------------------------------------------------------------------------------------------
void Input::store_last_axis(const uint8_t ax, const int16_t value)
{
    const static int CAP = 32767 / 4;

    if (std::abs(value) > CAP)
        axis_last = ax;
    else if (ax == axis_last)
    {
        axis_last = -1;
        axis_counter = 0;
    }

    if (ax == axis_last)
    {
        if (value > CAP*2 && axis_counter == 0) axis_counter = 1;
        if (value < CAP*2 && axis_counter == 1) axis_counter = 2;
        if (axis_counter == 2)                  axis_config = ax; // Store the axis
    }
}

int Input::get_axis_config()
{
    if (axis_counter == 2)
    {
        int value = axis_config;
        reset_axis_config();
        return value;
    }
    return -1;
}

void Input::reset_axis_config()
{
    axis_config = -1;
    axis_last = -1;
    axis_counter = 0;
}

void Input::handle_joy(const uint8_t button, const bool is_pressed)
{
    if (button == pad_config[0])   keys[ACCEL]     = is_pressed;
    if (button == pad_config[1])   keys[BRAKE]     = is_pressed;
    if (button == pad_config[2])   keys[GEAR1]     = is_pressed;
    if (button == pad_config[3])   keys[GEAR2]     = is_pressed;
    if (button == pad_config[4])   keys[START]     = is_pressed;
    if (button == pad_config[5])   keys[COIN]      = is_pressed;
    if (button == pad_config[6])   keys[MENU]      = is_pressed;
    if (button == pad_config[7])   keys[VIEWPOINT] = is_pressed;
    if (button == pad_config[8])   keys[UP]        = is_pressed;
    if (button == pad_config[9])   keys[DOWN]      = is_pressed;
    if (button == pad_config[10])  keys[LEFT]      = is_pressed;
    if (button == pad_config[11])  keys[RIGHT]     = is_pressed;

    // Limit Input Switches
    if (button == pad_config[12])  motor_limits[SW_LEFT]   = is_pressed;
    if (button == pad_config[13])  motor_limits[SW_CENTRE] = is_pressed;
    if (button == pad_config[14])  motor_limits[SW_RIGHT]  = is_pressed;
}

void Input::set_rumble(bool enable, float strength)
{
    if (!rumble_hook || !rumble_supported) return;
    rumble_hook(pad_id, enable ? strength : 0.0f);
}
