// What the null frontend (port_null.cpp) last saw, and a hash that is the same on either byte order.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "port/audio.hpp"
#include "port/render.hpp"

extern const uint32_t* g_last_frame;
extern int g_last_width, g_last_height;
extern uint64_t g_frames_presented;
extern std::vector<int16_t> g_audio; // every sample pushed since port_audio_open

// FNV-1a over values, fed a byte at a time from the value (not from memory): the same on any host.
struct Hash
{
    uint64_t h = 1469598103934665603ull;
    void byte(uint8_t b) { h = (h ^ b) * 1099511628211ull; }
    void u16(uint16_t v) { byte(v & 0xff); byte(v >> 8); }
    void u32(uint32_t v) { u16(v & 0xffff); u16(v >> 16); }
    void frame(const uint32_t* p, int w, int h)
    {
        u32((uint32_t) w);
        u32((uint32_t) h);
        for (int i = 0; i < w * h; i++) u32(p[i]);
    }
    void samples(const int16_t* s, size_t n)
    {
        u32((uint32_t) n);
        for (size_t i = 0; i < n; i++) u16((uint16_t) s[i]);
    }
};
