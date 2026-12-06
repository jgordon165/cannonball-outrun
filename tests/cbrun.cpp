// The whole game, headless, with your ROM set: frames and sound hashed, for comparing two builds of the engine
// (the PC's and big-endian PowerPC's under qemu, or before and after a change).
//
//   cbrun [--config FILE] [--frames N] [--every K] [--script FILE] [--dump DIR]
//
// --config     config.xml (default: res/config.xml beside the run, as the desktop build copies it); rompath in it
//              must reach the OutRun Rev. B ROMs
// --frames     engine frames to run (default 3600: a minute at 60 fps)
// --every      print a frame hash every K frames (default 100)
// --script     controller input by frame range, one line each:  FIRST LAST BUTTON... [AXIS=VALUE]...
//              buttons A B X Y BACK START LB RB UP DOWN LEFT RIGHT; axes LX LY LT RT (sticks +-32767, triggers
//              0..32767). Lines starting with # are comments. Default: scripts/inputs/attract_race.txt's input.
// --dump DIR   also write each hashed frame as DIR/frame_NNNNNN.ppm
//
// Output: "frame N <hash>" lines, then "sound <hash> (<samples>)", then "run <hash>" over all of it.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "port_null.hpp"
#include "port/engine.hpp"
#include "port/input.hpp"
#include "frontend/config.hpp"

namespace
{
struct Step
{
    int first, last;
    bool buttons[Input::PAD_BUTTONS] = {};
    int16_t axes[Input::PAD_AXES] = {};
};

// Coin, start, then full throttle in the middle of the road with a nudge left and right: through the start of
// stage 1 and its first bends.
const char* DEFAULT_SCRIPT =
    "120 125 Y\n"         // coin
    "200 205 START\n"     // start
    "260 266 START\n"     // past the music select
    "400 3600 RT=32767\n"
    "900 980 RT=32767 LX=-20000\n"
    "1400 1480 RT=32767 LX=20000\n";

bool parse(std::istream& in, std::vector<Step>& steps)
{
    std::string line;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream words(line);
        Step s;
        if (!(words >> s.first >> s.last)) continue;
        std::string w;
        while (words >> w)
        {
            static const char* names[] = { "A", "B", "X", "Y", "BACK", "GUIDE", "START", "LSTICK", "RSTICK",
                                           "LB", "RB", "UP", "DOWN", "LEFT", "RIGHT" };
            static const char* axes[] = { "LX", "LY", "RX", "RY", "LT", "RT" };
            bool known = false;
            const size_t eq = w.find('=');
            if (eq != std::string::npos)
            {
                for (int a = 0; a < Input::PAD_AXES; a++)
                    if (w.compare(0, eq, axes[a]) == 0) { s.axes[a] = (int16_t) std::atoi(w.c_str() + eq + 1); known = true; }
            }
            else
            {
                for (int b = 0; b < Input::PAD_BUTTONS; b++)
                    if (w == names[b]) { s.buttons[b] = true; known = true; }
            }
            if (!known) { std::fprintf(stderr, "cbrun: unknown input '%s'\n", w.c_str()); return false; }
        }
        steps.push_back(s);
    }
    return true;
}

void dump(const std::string& dir, int frame)
{
    char name[64];
    std::snprintf(name, sizeof name, "/frame_%06d.ppm", frame);
    FILE* f = std::fopen((dir + name).c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", g_last_width, g_last_height);
    for (int i = 0; i < g_last_width * g_last_height; i++)
    {
        const uint32_t c = g_last_frame[i];
        const unsigned char rgb[3] = { (unsigned char) (c >> 16), (unsigned char) (c >> 8), (unsigned char) c };
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}
}

int main(int argc, char** argv)
{
    std::string cfg = "res/config.xml", script, dump_dir;
    int frames = 3600, every = 100;
    for (int i = 1; i < argc; i++)
    {
        const std::string a = argv[i];
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "cbrun: %s needs a value\n", a.c_str()); std::exit(2); }
            return argv[++i];
        };
        if (a == "--config") cfg = value();
        else if (a == "--frames") frames = std::atoi(value());
        else if (a == "--every") every = std::atoi(value());
        else if (a == "--script") script = value();
        else if (a == "--dump") dump_dir = value();
        else { std::fprintf(stderr, "cbrun: unknown option %s\n", a.c_str()); return 2; }
    }
    if (every < 1) every = 1;

    std::vector<Step> steps;
    if (script.empty())
    {
        std::istringstream in(DEFAULT_SCRIPT);
        parse(in, steps);
    }
    else
    {
        std::ifstream in(script);
        if (!in) { std::fprintf(stderr, "cbrun: cannot read %s\n", script.c_str()); return 2; }
        if (!parse(in, steps)) return 2;
    }

    if (!port::boot(cfg)) return 1;

    Hash run;
    for (int f = 1; f <= frames; f++)
    {
        bool buttons[Input::PAD_BUTTONS] = {};
        int16_t axes[Input::PAD_AXES] = {};
        for (const Step& s : steps)
            if (f >= s.first && f <= s.last)
            {
                for (int b = 0; b < Input::PAD_BUTTONS; b++) buttons[b] |= s.buttons[b];
                for (int a = 0; a < Input::PAD_AXES; a++) if (s.axes[a]) axes[a] = s.axes[a];
            }
        input.set_pad(true, buttons, axes);
        if (!port::frame()) break;
        if (f % every == 0 && g_last_frame)
        {
            Hash h;
            h.frame(g_last_frame, g_last_width, g_last_height);
            std::printf("frame %d %016llx\n", f, (unsigned long long) h.h);
            run.u32((uint32_t) h.h);
            run.u32((uint32_t) (h.h >> 32));
            if (!dump_dir.empty()) dump(dump_dir, f);
        }
    }
    Hash sound;
    sound.samples(g_audio.data(), g_audio.size());
    std::printf("sound %016llx (%zu)\n", (unsigned long long) sound.h, g_audio.size());
    run.u32((uint32_t) sound.h);
    run.u32((uint32_t) (sound.h >> 32));
    std::printf("run %016llx\n", (unsigned long long) run.h);
    port::shutdown();
    return 0;
}
