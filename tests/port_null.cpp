// The frontend hooks of a CANNONBALL_PORT build without a screen or a sound device (port/render.hpp,
// port/audio.hpp): the tests and cbrun look at what the engine made through these.
#include "port_null.hpp"

const uint32_t* g_last_frame = nullptr;
int g_last_width = 0;
int g_last_height = 0;
uint64_t g_frames_presented = 0;
std::vector<int16_t> g_audio;

void port_present(const uint32_t* pixels, int width, int height)
{
    g_last_frame  = pixels;
    g_last_width  = width;
    g_last_height = height;
    g_frames_presented++;
}

void port_audio_open(int) { g_audio.clear(); }
void port_audio_close() {}
void port_audio_push(const int16_t* stereo, int frames) { g_audio.insert(g_audio.end(), stereo, stereo + frames * 2); }
double port_audio_speed() { return 1.0; }
