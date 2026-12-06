/***************************************************************************
    Audio without SDL (CANNONBALL_PORT builds).

    The interface main.hpp's cannonball::audio has on the desktop
    (sdl2/audio.hpp). tick() is called once per engine frame; the shared part
    (port/audio.cpp) runs the chips and mixes them into one frame of 16-bit
    stereo at config.sound.rate, then hands it to the frontend's sink:

      void port_audio_open(int rate);                       start_audio
      void port_audio_close();                              stop_audio
      void port_audio_push(const int16_t* stereo, int frames);
      double port_audio_speed();                            adjust_speed

    A build without a sound device (the headless tests) links port/audio_null.cpp.

    See license.txt for more details.
***************************************************************************/

#pragma once

#include "../globals.hpp"

void   port_audio_open(int rate);
void   port_audio_close();
void   port_audio_push(const int16_t* stereo, int frames);
double port_audio_speed();

class Audio
{
public:
    // Enable/Disable Sound
    bool sound_enabled;

    Audio();
    ~Audio();

    void init();
    void tick();
    void start_audio();
    void stop_audio();
    double adjust_speed();
    void load_wav(const char* filename);
    void clear_wav();

    // The last frame tick() mixed (16-bit stereo), for tests
    const int16_t* last_frame() const { return mix_buffer; }
    int last_frame_samples() const { return mix_samples; }

private:
    int16_t* mix_buffer;
    int mix_capacity;
    int mix_samples; // interleaved samples (frames * 2)

    // A custom music track (config.xml's .wav tracks): 16-bit stereo at config.sound.rate
    int16_t* wav_data;
    uint32_t wav_length; // samples
    uint32_t wav_pos;
};
