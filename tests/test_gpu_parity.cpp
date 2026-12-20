// The GPU renderer (src/main/gpu/) against the software renderer (src/main/hwvideo/): random ROMs and random
// sprite, tile, text, road and palette state, each frame drawn both ways, the index pictures and the colours
// compared pixel for pixel; in every screen mode (lo-res and hi-res, 4:3 and widescreen) and the 2 player mode's
// split pictures (side by side and stacked), several frames running so the pixels kept from frame to frame count.
// The GPU here is OpenGL (gpu_gl.cpp) running the Xbox 360's shaders; skipped where there's no OpenGL at all.
//
//   test_gpu_parity [frames per mode]     GPU_PROBE=file also writes the probe stream (gpu_gl.hpp) of the first
//                                         frames of each mode, for tests/xenos_sim_check.py
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "gpu_gl.hpp"
#include "gpu/gpu.hpp"
#include "port_null.hpp"
#include "video.hpp"
#include "roms.hpp"
#include "globals.hpp"
#include "frontend/config.hpp"
#include "engine/oroad.hpp"
#include "hwvideo/hwroad.hpp"
#include "main.hpp"
#include "engine/audio/osoundint.hpp"

int    cannonball::state       = cannonball::STATE_BOOT;
double cannonball::frame_ms    = 0;
int    cannonball::frame       = 0;
bool   cannonball::tick_frame  = true;
int    cannonball::fps_counter = 0;
Audio  cannonball::audio;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static std::mt19937 rng(12345);
static uint32_t rnd(uint32_t n) { return std::uniform_int_distribution<uint32_t>(0, n - 1)(rng); }
static bool chance(int percent) { return (int) rnd(100) < percent; }

// ROMs: random pixels, sprite rows of every length
static void make_roms()
{
    roms.sprites.init(0x100000);
    for (uint32_t i = 0; i < 0x100000; i += 4)
    {
        uint32_t v = rng();
        // Long rows here and there: no row end in the word
        if ((i >> 12) % 5 == 0) { v &= ~0x000000F0u; v &= ~0x0F000000u; }
        roms.sprites.rom[i + 0] = v & 0xff;
        roms.sprites.rom[i + 1] = (v >> 8) & 0xff;
        roms.sprites.rom[i + 2] = (v >> 16) & 0xff;
        roms.sprites.rom[i + 3] = v >> 24;
    }
    roms.tiles.init(0x30000);
    for (uint32_t i = 0; i < 0x30000; i++) roms.tiles.rom[i] = rng() & (chance(30) ? 0x0F : 0xFF);
    roms.road.init(0x10000);
    for (uint32_t i = 0; i < 0x10000; i++) roms.road.rom[i] = rng();
}

// One game's layers, at random
static void randomise_state()
{
    // Tile RAM: a third of the tiles drawn
    for (uint32_t a = 0; a < 0x10000; a += 2)
    {
        uint16_t d = chance(35) ? (uint16_t) rng() : 0;
        video.write_tile16(a, d);
    }
    // Text RAM: a fifth of the text, then the scroll and page registers, sometimes with row and column scroll
    for (uint32_t a = 0; a < 0xe80; a += 2)
        video.write_text16(a, chance(20) ? (uint16_t) (chance(80) ? rng() | 0x8000 : rng() & 0x7fff) : 0);
    for (uint32_t a = 0xe80; a < 0x1000; a += 2)
        video.write_text16(a, (uint16_t) rng() & (chance(80) ? 0x7fff : 0xffff));

    // Sprites
    const int count = 10 + rnd(110);
    for (int i = 0; i < 128; i++)
    {
        uint16_t w[8];
        w[0] = (uint16_t) ((rnd(0x200)) | (rnd(8) << 9) | (chance(8) ? 0x4000 : 0) | (chance(4) ? 0x1000 : 0));
        if (i == count) w[0] |= 0x8000;
        w[1] = (uint16_t) rng();
        w[2] = (uint16_t) rng();
        w[3] = (uint16_t) ((chance(85) ? 3 : rnd(4)) << 12 | (chance(30) ? 0x4000 : 0) |
                           (chance(50) ? 0x80 + rnd(0x300) : rnd(0x800)));
        w[4] = (uint16_t) ((rng() & 0xF000) | (chance(10) ? 0x0800 : 0) | (chance(50) ? 0x80 + rnd(0x300) : rnd(0x800)));
        w[5] = (uint16_t) ((chance(70) ? rnd(64) : rnd(256)) << 8 | rnd(128));
        w[6] = (uint16_t) rnd(0x300);
        w[7] = (uint16_t) rng();
        for (int k = 0; k < 8; k++) video.sprite_layer->write((uint16_t) ((i * 8 + k) * 2), w[k]);
    }
    video.sprite_layer->swap();

    // The road
    for (uint32_t a = 0; a < 0x1000; a += 2)
    {
        uint16_t d = (uint16_t) rng();
        if (a < 0x400 && chance(25)) d |= 0x800;   // a line's road low priority (the sky)
        hwroad.write16(a, d);
    }
    hwroad.read_road_control();
    hwroad.write_road_control((uint8_t) rnd(8));

    video.sprite_layer->set_x_clip(chance(50));
    video.tile_layer->set_x_clamp((uint16_t) rnd(3));
    config.engine.fix_bugs = chance(50);
    oroad.horizon_base = chance(20) ? ORoad::HORIZON_OFF : 0x100;
    video.enabled = !chance(5);
}

static void randomise_palette(int bank)
{
    video.palette_bank = bank;
    for (uint32_t a = 0; a < 0x2000; a += 2)
    {
        uint32_t adr = 0x120000 + a;
        video.write_pal16(&adr, (uint16_t) rng());
    }
    video.palette_bank = 0;
}

static double soft_us = 0, record_us = 0;
static int timed = 0;
static double now_us()
{
    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static GlBackend gl;
static gpu::Renderer renderer;

static uint16_t decode(const uint8_t* p) { return (uint16_t) (p[0] | (p[1] << 8) | ((p[2] > 127 ? 1 : 0) << 12)); }

// One frame (one game, or the split picture's two) both ways; true if they agree
static bool frame(bool split, int, int)
{
    for (int v = 0; v < (split ? 2 : 1); v++)
    {
        randomise_state();
        if (split)
        {
            config.video.gpu = 0;
            video.draw_view(v);
            config.video.gpu = 1;
            video.draw_view(v);
        }
        else
        {
            // The CPU's share each way: the software renderer's layers, or recording them for the GPU
            config.video.gpu = 0;
            double t = now_us();
            video.prepare_frame();
            soft_us += now_us() - t;
            config.video.gpu = 1;
            t = now_us();
            video.prepare_frame();
            record_us += now_us() - t;
            timed++;
        }
    }
    config.video.gpu = 0;
    video.render_frame();
    const uint32_t* soft = g_last_frame;
    const int fw = g_last_width, fh = g_last_height;
    config.video.gpu = 1;
    video.render_frame();
    CHECK(gpu::recorder.ready);

    renderer.render(gl, gpu::recorder.frame);
    CHECK(gl.ok());

    bool same = true;
    std::vector<uint8_t> rgba;
    // The index picture (the last game drawn's, as the software renderer's pixels)
    gl.read(renderer.index_texture(), rgba);
    int bad = 0;
    for (int y = 0; y < config.s16_height; y++)
        for (int x = 0; x < config.s16_width; x++)
        {
            const uint16_t want = video.pixels[y * config.s16_width + x];
            const uint16_t got = decode(&rgba[((size_t) y * gpu::TARGET_W + x) * 4]);
            if (want != got)
            {
                if (bad < 5) std::printf("  index at %d,%d: software %04X, GPU %04X\n", x, y, want, got);
                bad++;
            }
        }
    if (bad) { std::printf("  %d index pixels differ\n", bad); same = false; }

    // The colours shown
    CHECK(fw == gpu::recorder.frame.width && fh == gpu::recorder.frame.height);
    gl.read(gpu::TEX_SCREEN, rgba);
    bad = 0;
    for (int y = 0; y < fh; y++)
        for (int x = 0; x < fw; x++)
        {
            const uint32_t want = soft[y * fw + x] & 0xFFFFFF;
            const uint8_t* p = &rgba[((size_t) y * gpu::TARGET_W + x) * 4];
            const uint32_t got = (p[0] << 16) | (p[1] << 8) | p[2];
            if (want != got)
            {
                if (bad < 5) std::printf("  colour at %d,%d: software %06X, GPU %06X\n", x, y, want, got);
                bad++;
            }
        }
    if (bad) { std::printf("  %d colour pixels differ\n", bad); same = false; }
    return same;
}

int main(int argc, char** argv)
{
    const int frames = argc > 1 ? std::atoi(argv[1]) : 4;
    const char* shaders = std::getenv("GPU_SHADERS"); // another copy of them (the test's own mutation checks)
    if (!gl.open(shaders ? shaders : CANNONBALL_SHADERS))
    {
        std::printf("gpu parity: no OpenGL 4.5 here, skipped\n");
        return failures ? 1 : 0;
    }
    std::printf("gpu parity on %s\n", gl.renderer_name.c_str());
    gpu::recorder.set_backend(&gl);
    if (const char* probe = std::getenv("GPU_PROBE"))
        gl.probe = std::fopen(probe, "wb");

    int number = 0;
    for (int mode = 0; mode < 4; mode++)
    {
        config.video.hires = mode & 1;
        config.video.widescreen = (mode >> 1) & 1;
        make_roms();
        CHECK(video.init(&roms, &config.video));
        randomise_palette(0);
        randomise_palette(1);
        renderer.reset();
        std::memset(video.pixels, 0, sizeof(uint16_t) * config.s16_width * config.s16_height);

        for (int i = 0; i < frames; i++)
        {
            gl.probing = gl.probe && i >= 1 && i <= 2;
            const bool ok = frame(false, 0, number++);
            gl.probing = false;
            std::printf("%s %s frame %d: %s\n", config.video.hires ? "hi-res" : "lo-res",
                        config.video.widescreen ? "widescreen" : "4:3", i, ok ? "same" : "DIFFERENT");
            CHECK(ok);
        }
        for (int layout = 0; layout < 2; layout++)
        {
            video.start_split(layout);
            for (int i = 0; i < frames / 2 + 1; i++)
            {
                gl.probing = gl.probe && i == 1;
                const bool ok = frame(true, layout, number++);
                gl.probing = false;
                std::printf("  split %s frame %d: %s\n", layout ? "stacked" : "side by side", i,
                            ok ? "same" : "DIFFERENT");
                CHECK(ok);
            }
            video.end_split();
        }
    }
    std::printf("passes %d, draws %d\n", gl.passes, gl.draws);
    if (timed)
        std::printf("CPU a frame: software renderer %.0f us, recording for the GPU %.0f us\n", soft_us / timed,
                    record_us / timed);
    if (gl.probe) std::fclose(gl.probe);
    std::printf(failures ? "gpu parity: %d failures\n" : "gpu parity: ok\n", failures);
    return failures ? 1 : 0;
}
