// The engine's hardware layers on random data, without a ROM set: a hash that must be the same on a little-endian
// PC and on big-endian PowerPC (the Xbox 360's byte order), CI running this under qemu-ppc.
//
//   video   random tile, sprite and road ROMs through the layers' converters; random palette, tile, text, sprite
//           and road RAM through Video's and HWRoad's write paths; frames rendered in each resolution mode
//   sound   random YM2151 register writes, random SegaPCM RAM over a random sample ROM, and the sound driver
//           (osound) run on random commands over a random Z80 ROM
//   roms    RomLoader's word and long reads
//
// Prints one line per part and "parity <hash>"; the console's build must print the same lines.
#include <cstdio>
#include <cstring>

#include "port_null.hpp"
#include "video.hpp"
#include "roms.hpp"
#include "main.hpp"
#include "frontend/config.hpp"
#include "hwvideo/hwroad.hpp"
#include "engine/audio/osoundint.hpp"

// The engine's globals that port/engine.cpp defines for a real build (main.cpp's).
int    cannonball::state       = cannonball::STATE_BOOT;
double cannonball::frame_ms    = 0;
int    cannonball::frame       = 0;
bool   cannonball::tick_frame  = true;
int    cannonball::fps_counter = 0;
Audio  cannonball::audio;

namespace
{
struct Rng
{
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed) {}
    uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    uint8_t byte() { return (uint8_t) (next() >> 24); }
    uint16_t word() { return (uint16_t) (next() >> 16); }
};

void fill(RomLoader& rom, uint32_t length, Rng& rng)
{
    if (rom.rom) rom.unload();
    rom.init(length);
    for (uint32_t i = 0; i < length; i++) rom.rom[i] = rng.byte();
    rom.loaded = true;
}

void random_vram(Rng& rng)
{
    for (uint32_t a = 0; a < 0x2000; a += 2)
    {
        uint32_t adr = S16_PALETTE_BASE + a;
        video.write_pal16(&adr, rng.word());
    }
    for (uint32_t a = 0; a < 0x10000; a += 4) video.write_tile32(a, rng.next());
    for (uint32_t a = 0; a < 0x1000; a += 2) video.write_text16(a, rng.word());
    // Sprites
    for (uint32_t a = 0; a < 0x800; a += 2) // 128 entries of 8 words (hwsprites::SPRITE_RAM_SIZE)
    {
        uint32_t adr = a;
        video.write_sprite16(&adr, rng.word());
    }
    video.sprite_layer->swap();
    for (uint32_t a = 0; a < 0x1000; a += 2) hwroad.write16(a, rng.word());
    hwroad.read_road_control(); // swaps the halves: what was written is drawn
    hwroad.write_road_control(rng.byte() & 7);
}

uint64_t render(Rng& rng, int frames, Hash& part)
{
    for (int f = 0; f < frames; f++)
    {
        random_vram(rng);
        video.tile_layer->set_x_clamp(rng.next() % 3);
        video.sprite_layer->set_x_clip(rng.next() & 1);
        video.prepare_frame();
        video.render_frame();
        part.frame(g_last_frame, g_last_width, g_last_height);
        for (int i = 0; i < config.s16_width * config.s16_height; i++) part.u16(video.pixels[i]);
    }
    return part.h;
}
}

int main(int, char**)
{
    Rng rng(0x7a2b1u + 0x1986);
    Hash all;

    // ROMs (random), as roms.cpp sizes them
    fill(roms.tiles, 0x30000, rng);
    fill(roms.sprites, 0x100000, rng);
    fill(roms.road, 0x10000, rng);
    fill(roms.pcm, 0x60000, rng);
    fill(roms.z80, 0x10000, rng);
    fill(roms.rom0, 0x40000, rng);

    // RomLoader reads
    {
        Hash part;
        for (uint32_t i = 0; i < 4096; i++)
        {
            uint32_t a = (rng.next() % (0x40000 - 4)) & ~1u;
            part.u32(roms.rom0.read32(a));
            part.u16(roms.rom0.read16(a));
            part.byte(roms.rom0.read8(a));
            uint32_t p = a;
            part.u32(roms.rom0.read32(&p));
            part.u16(roms.rom0.read16(&p));
            part.u32(p);
            uint16_t s = (uint16_t) (a & 0xfffe);
            part.u16(roms.rom0.read16(&s));
        }
        std::printf("roms %016llx\n", (unsigned long long) part.h);
        all.u32((uint32_t) part.h);
        all.u32((uint32_t) (part.h >> 32));
    }

    // Video, in each mode: original, widescreen, hi-res, both (video.init converts the ROMs once and frees them;
    // a mode change after that is set_video_mode, as the menu does)
    config.video.widescreen = 0;
    config.video.hires = 0;
    config.video.shadow = 0;
    config.video.scale = 1;
    if (!video.init(&roms, &config.video))
    {
        std::printf("video.init failed\n");
        return 1;
    }
    const int modes[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
    for (const auto& m : modes)
    {
        config.video.widescreen = m[0];
        config.video.hires = m[1];
        video.set_video_mode(&config.video);
        delete[] video.pixels;
        video.pixels = new uint16_t[config.s16_width * config.s16_height];
        // The layers pick their lores or hires paths at init; re-run with fresh random ROMs for this mode
        fill(roms.tiles, 0x30000, rng);
        fill(roms.sprites, 0x100000, rng);
        fill(roms.road, 0x10000, rng);
        video.tile_layer->init(roms.tiles.rom, config.video.hires != 0);
        video.sprite_layer->init(roms.sprites.rom);
        hwroad.init(roms.road.rom, config.video.hires != 0);
        Hash part;
        render(rng, 3, part);
        std::printf("video wide=%d hires=%d %dx%d %016llx\n", m[0], m[1], config.s16_width, config.s16_height,
            (unsigned long long) part.h);
        all.u32((uint32_t) part.h);
        all.u32((uint32_t) (part.h >> 32));
    }

    // Sound
    config.sound.enabled = 1;
    config.sound.rate = 48000;
    config.fps = 60;
    osoundint.init();
    cannonball::audio.start_audio();
    {
        Hash part, ym, pcm;
        for (int f = 0; f < 120; f++)
        {
            // YM2151: random registers (key-ons, envelopes, frequencies, LFO, noise)
            // (register then value, drawn in that order: argument evaluation order differs between compilers)
            for (int i = 0; i < 24; i++)
            {
                const int reg = rng.byte();
                const int value = rng.byte();
                osoundint.ym->write_reg(reg, value);
            }
            // SegaPCM: random channel registers in its RAM
            // (the flags register's bank bits kept 0: with a random bank the chip reads past a 0x60000 ROM, as it
            // would on the board; the game's sound data never selects one)
            for (int i = 0; i < 16; i++)
            {
                const uint32_t r = rng.next() % 0x100;
                const uint8_t v = rng.byte();
                osoundint.get_pcm_ram()[r] = (r & 0x87) == 0x86 ? (v & 3) : v;
            }
            osoundint.pcm->stream_update();
            osoundint.ym->stream_update();
            const int n = (int) osoundint.pcm->buffer_size;
            part.samples(osoundint.pcm->get_buffer(), (size_t) n);
            part.samples(osoundint.ym->get_buffer(), (size_t) n);
            pcm.samples(osoundint.pcm->get_buffer(), (size_t) n);
            ym.samples(osoundint.ym->get_buffer(), (size_t) n);
        }
        std::printf("chips ym %016llx pcm %016llx\n", (unsigned long long) ym.h, (unsigned long long) pcm.h);
        all.u32((uint32_t) part.h);
        all.u32((uint32_t) (part.h >> 32));
    }
    {
        // The sound driver on random commands, mixed as a frame of the game is (port/audio.cpp)
        osoundint.init();
        g_audio.clear();
        Hash part;
        for (int f = 0; f < 240; f++)
        {
            if ((f % 20) == 0) osoundint.queue_sound(rng.byte());
            osoundint.tick();
            cannonball::audio.tick();
        }
        part.samples(g_audio.data(), g_audio.size());
        std::printf("driver %016llx (%zu samples)\n", (unsigned long long) part.h, g_audio.size());
        all.u32((uint32_t) part.h);
        all.u32((uint32_t) (part.h >> 32));
    }

    std::printf("parity %016llx\n", (unsigned long long) all.h);
    return 0;
}
