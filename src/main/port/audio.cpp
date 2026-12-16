/***************************************************************************
    Audio without SDL (port/audio.hpp): the chips' output mixed into one
    frame of 16-bit stereo per engine tick, handed to the frontend.

    sdl2/audio.cpp's mix, without its SDL ring buffer: the frontend owns
    buffering and pacing. Custom .wav tracks are read here (PCM, 8 or 16 bit,
    mono or stereo, any rate), at half volume as on the desktop.

    See license.txt for more details.
***************************************************************************/

#include <cstdio>
#include <cstring>
#include <iostream>
#include <vector>

#include "port/audio.hpp"
#include "frontend/config.hpp"
#include "engine/audio/osoundint.hpp"
#include "engine/otwoplayer.hpp"

Audio::Audio()
{
    sound_enabled = false;
    mix_buffer    = nullptr;
    mix_capacity  = 0;
    mix_samples   = 0;
    wav_data      = nullptr;
    wav_length    = 0;
    wav_pos       = 0;
}

Audio::~Audio()
{
    delete[] mix_buffer;
    delete[] wav_data;
}

void Audio::init()
{
    if (config.sound.enabled)
        start_audio();
}

void Audio::start_audio()
{
    if (sound_enabled) return;
    // One engine frame of stereo, with room for rounding
    const int samples = (config.sound.rate / config.fps + 2) * 2;
    if (samples > mix_capacity)
    {
        delete[] mix_buffer;
        mix_buffer   = new int16_t[samples];
        mix_capacity = samples;
    }
    std::memset(mix_buffer, 0, sizeof(int16_t) * mix_capacity);
    mix_samples = 0;
    port_audio_open(config.sound.rate);
    sound_enabled = true;
}

void Audio::stop_audio()
{
    if (!sound_enabled) return;
    sound_enabled = false;
    port_audio_close();
}

double Audio::adjust_speed()
{
    return sound_enabled ? port_audio_speed() : 1.0;
}

// Called every frame to update the audio
void Audio::tick()
{
    if (!sound_enabled) return;

    // Update audio streams from PCM & YM Devices
    osoundint.pcm->stream_update();
    osoundint.ym->stream_update();

    const int16_t* pcm_buffer = osoundint.pcm->get_buffer();
    const int16_t* ym_buffer  = osoundint.ym->get_buffer();

    // 2 player mode: player 2's engine and effects
    SegaPCM* pcm2 = otwoplayer.second_pcm();
    const int16_t* pcm2_buffer = NULL;
    if (pcm2 && pcm2->buffer_size == osoundint.pcm->buffer_size)
    {
        pcm2->stream_update();
        pcm2_buffer = pcm2->get_buffer();
    }

    int samples = (int) osoundint.pcm->buffer_size;
    if (samples > mix_capacity) samples = mix_capacity;

    for (int i = 0; i < samples; i++)
    {
        int32_t mix = pcm_buffer[i] + ym_buffer[i];
        if (pcm2_buffer) mix += pcm2_buffer[i];
        if (wav_data)
        {
            mix += wav_data[wav_pos];
            if (++wav_pos >= wav_length) wav_pos = 0; // Loop wav files
        }
        if (mix > INT16_MAX) mix = INT16_MAX;
        else if (mix < INT16_MIN) mix = INT16_MIN;
        mix_buffer[i] = (int16_t) mix;
    }
    mix_samples = samples;
    port_audio_push(mix_buffer, samples / 2);
}

// ------------------------------------------------------------------------------------------------
// WAV files
// ------------------------------------------------------------------------------------------------

static uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24); }
static uint16_t le16(const uint8_t* p) { return (uint16_t) (p[0] | (p[1] << 8)); }

void Audio::load_wav(const char* filename)
{
    if (!sound_enabled) return;
    clear_wav();

    FILE* f = std::fopen(filename, "rb");
    if (!f)
    {
        std::cout << "Could not load wav: " << filename << std::endl;
        return;
    }
    std::vector<uint8_t> file;
    uint8_t chunk[4096];
    size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0) file.insert(file.end(), chunk, chunk + n);
    std::fclose(f);

    if (file.size() < 12 || std::memcmp(&file[0], "RIFF", 4) || std::memcmp(&file[8], "WAVE", 4))
    {
        std::cout << "Not a wav file: " << filename << std::endl;
        return;
    }

    int channels = 0, rate = 0, bits = 0;
    const uint8_t* data = nullptr;
    uint32_t data_bytes = 0;
    for (size_t p = 12; p + 8 <= file.size();)
    {
        const uint32_t size = le32(&file[p + 4]);
        const size_t body = p + 8;
        if (body + size > file.size()) break;
        if (!std::memcmp(&file[p], "fmt ", 4) && size >= 16)
        {
            if (le16(&file[body]) != 1) break; // PCM only
            channels = le16(&file[body + 2]);
            rate     = (int) le32(&file[body + 4]);
            bits     = le16(&file[body + 14]);
        }
        else if (!std::memcmp(&file[p], "data", 4))
        {
            data       = &file[body];
            data_bytes = size;
        }
        p = body + size + (size & 1);
    }
    if (!data || (channels != 1 && channels != 2) || (bits != 8 && bits != 16) || rate <= 0)
    {
        std::cout << "Unsupported wav (PCM, 8 or 16 bit, mono or stereo): " << filename << std::endl;
        return;
    }

    const int bytes_per_frame = channels * bits / 8;
    const uint32_t in_frames  = data_bytes / bytes_per_frame;
    if (!in_frames) return;
    auto sample = [&](uint32_t frame, int ch) -> int
    {
        const uint8_t* s = data + frame * bytes_per_frame + (channels == 2 ? ch : 0) * (bits / 8);
        return bits == 8 ? ((int) s[0] - 128) << 8 : (int16_t) le16(s);
    };

    // Linear resample to the output rate, half volume
    const double step = (double) rate / config.sound.rate;
    const uint32_t out_frames = (uint32_t) (in_frames / step);
    if (!out_frames) return;
    wav_data   = new int16_t[out_frames * 2];
    wav_length = out_frames * 2;
    wav_pos    = 0;
    for (uint32_t i = 0; i < out_frames; i++)
    {
        const double pos = i * step;
        const uint32_t a = (uint32_t) pos;
        const uint32_t b = a + 1 < in_frames ? a + 1 : a;
        const double t = pos - a;
        for (int ch = 0; ch < 2; ch++)
        {
            const double v = sample(a, ch) * (1.0 - t) + sample(b, ch) * t;
            wav_data[i * 2 + ch] = (int16_t) (v / 2);
        }
    }
}

void Audio::clear_wav()
{
    delete[] wav_data;
    wav_data   = nullptr;
    wav_length = 0;
    wav_pos    = 0;
}
