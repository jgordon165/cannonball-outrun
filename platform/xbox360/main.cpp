// Cannonball for the Xbox 360 (xsdk): the engine without SDL (src/main/port/), its screen through the GPU
// (video_xenos.c), controller 1 through XamInputGetState (pad_map.h), sound through xsdk's audio driver
// (audio_queue.h).
//
// Threads, by hardware thread (xsdk places a new thread on its creator's, so each moves itself; xsdk
// docs/GUIDE.md, "Threads and where they run"):
//   0  main: the engine (game logic, the sound chips, the software renderer), the GPU (and with
//      Enhancements > GPU RENDERER on, the GPU renderer's passes in place of the software renderer, gpu_xenos.hpp)
//   4  audio: feeding the kernel's driver, which calls back on hardware thread 4 too
//
// Pacing: one engine frame per vblank (config.xml's fps 2, the default: 60 fps), the display's swap interval
// holding the loop to it; fps 0 or 1 (30 fps logic) runs the engine every other vblank.
//
// Files are beside the .xex, on game: (the folder it was started from), as on the desktop:
//   config.xml        settings; the menu saves to it
//   roms/             the OutRun Rev. B ROM files (not included)
//   res/              tilemap.bin, tilepatch.bin (the widescreen tilemaps)
//   hiscores*.xml     written by the game
//   dashboard.txt     optional: the .xex QUIT goes to, e.g. usb:\Aurora\Aurora.xex
#include "audio_queue.h"
#include "gpu_xenos.hpp"
#include "pad_map.h"
#include "video_xenos.h"

#include "port/engine.hpp"
#include "port/input.hpp"
#include "port/audio.hpp"
#include "port/render.hpp"
#include "frontend/config.hpp"
#include "engine/otwoplayer.hpp"

#include "xsdk/audio.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"
#include "xsdk/xam.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace {

constexpr uint32_t kMainThread = 0;

XenosBackend g_gpu;           // the GPU renderer's backend (Enhancements > GPU RENDERER)
gpu::Renderer g_gpu_renderer;
bool g_gpu_screen = false;    // the last screen shown came from it
bool g_gpu_drawn = false;     // the frame recorded has been drawn
constexpr uint32_t kAudioThread = 4;

x360::AudioQueue g_audio_queue;

// ---------------------------------------------------------------------------------------------------------------
// Sound: the audio thread fills each 256-frame block the kernel's driver takes (every 5.33 ms) from the queue.
// ---------------------------------------------------------------------------------------------------------------
class AudioOut {
public:
    ~AudioOut() { close(); }
    bool open() {
        if (running_) return true;
        const NTSTATUS status = xsdk_audio_open(0);
        if (!NT_SUCCESS(status)) {
            xsdk_log_write("audio: xsdk_audio_open failed: 0x%08X", (unsigned)status);
            return false;
        }
        running_ = true;
        thread_ = std::thread([this] { run(); });
        return true;
    }
    void close() {
        if (!running_) return;
        running_ = false;
        xsdk_audio_close(); // wakes the feeder in xsdk_audio_next_frame
        if (thread_.joinable()) thread_.join();
    }

private:
    void run() {
        xsdk_thread_move(kAudioThread);
        float left[x360::AudioQueue::kBlock], right[x360::AudioQueue::kBlock];
        while (running_) {
            float *frame = nullptr;
            const NTSTATUS status = xsdk_audio_next_frame(100, &frame);
            if (status == STATUS_IO_TIMEOUT) continue;
            if (!NT_SUCCESS(status) || !frame) break;
            g_audio_queue.fill(left, right);
            // Six channels, a channel after another; all six each time, as slots are reused (xsdk/audio.h).
            std::memset(frame, 0, sizeof(float) * XSDK_AUDIO_FRAME_FLOATS);
            std::memcpy(frame + kLeft, left, sizeof left);
            std::memcpy(frame + kRight, right, sizeof right);
            xsdk_audio_queue_frame();
        }
    }
    static constexpr int kLeft = int(XSDK_AUDIO_FRONT_LEFT) * int(XSDK_AUDIO_FRAME_SAMPLES);
    static constexpr int kRight = int(XSDK_AUDIO_FRONT_RIGHT) * int(XSDK_AUDIO_FRAME_SAMPLES);
    std::atomic<bool> running_{false};
    std::thread thread_;
};

AudioOut g_audio_out;

// What the engine drew last (port_present), shown by the main loop.
const uint32_t *g_screen = nullptr;
int g_screen_width = 0, g_screen_height = 0;

bool read_pad(uint32_t user, x360::Pad &pad) {
    INPUT_STATE state{};
    if (XamInputGetState(user, 0, &state) != ERROR_SUCCESS) return false;
    pad.buttons = state.gamepad.buttons;
    pad.left_trigger = state.gamepad.left_trigger;
    pad.right_trigger = state.gamepad.right_trigger;
    pad.lx = state.gamepad.thumb_lx;
    pad.ly = state.gamepad.thumb_ly;
    pad.rx = state.gamepad.thumb_rx;
    pad.ry = state.gamepad.thumb_ry;
    return true;
}

// pad: the controller (Input's pad_id: 0 player 1, 1 player 2)
void rumble(int pad, float strength) {
    INPUT_VIBRATION vibration{};
    x360::rumble_speeds(strength, vibration.left_motor_speed, vibration.right_motor_speed);
    XamInputSetState(uint32_t(pad), 0, &vibration);
}

// The picture's shape as seen: the arcade's 320x224 fills a 4:3 monitor, so its pixels are wider than tall
// (x360::screen_aspect): the widescreen mode adds columns, hi-res doubles both, the 2 player mode puts two
// screens side by side or one above the other, all at the same pixel shape.
float screen_aspect(int width, int height) {
    return x360::screen_aspect(width, height);
}

std::string read_dashboard() {
    std::string dashboard;
    if (std::FILE *file = std::fopen("game:/dashboard.txt", "rb")) {
        char line[512] = "";
        if (std::fgets(line, sizeof line, file)) dashboard = line;
        std::fclose(file);
        while (!dashboard.empty() && (dashboard.back() == '\n' || dashboard.back() == '\r' || dashboard.back() == ' '))
            dashboard.pop_back();
    }
    return dashboard;
}

// A message on screen until Back or Start: the ROMs are missing, say.
void show_error(const char *title, const char *detail) {
    for (;;) {
        x360::Pad pad;
        const bool connected = read_pad(0, pad);
        if (!x360_video_begin()) return;
        x360_video_text(120, 260, 3, 0xFFFFFFFF, title);
        x360_video_text(120, 340, 2, 0xFFCCCCCC, detail);
        x360_video_text(120, 460, 2, 0xFF999999, "Press BACK or START to return to the dashboard.");
        x360_video_end(0xFF101010);
        if (connected && (pad.buttons & (x360::kBack | x360::kStart))) return;
    }
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// The engine's frontend hooks (port/render.hpp, port/audio.hpp)
// ---------------------------------------------------------------------------------------------------------------
void port_present(const uint32_t *pixels, int width, int height) {
    g_screen = pixels;
    g_screen_width = width;
    g_screen_height = height;
}

void port_audio_open(int rate) {
    if (rate != x360::AudioQueue::kRate)
        xsdk_log_write("audio: config.xml's sound rate is %d; the console plays 48000 (set <rate>48000</rate>)", rate);
    g_audio_queue.clear();
    g_audio_out.open();
}

void port_audio_close() {
    g_audio_queue.clear();
}

void port_audio_push(const int16_t *stereo, int frames) {
    g_audio_queue.push(stereo, frames);
}

double port_audio_speed() { return 1.0; }

int main() {
    xsdk_thread_move(kMainThread);
    xsdk_log_write("cannonball: Xbox 360, built %s", __DATE__);

    uint32_t width = 0, height = 0;
    if (!x360_video_open(&width, &height)) {
        x360_video_close();
        return 1;
    }

    // The GPU renderer, offered in the menu where its shaders and textures load (before boot builds the menu)
    if (g_gpu.open())
        gpu::recorder.set_backend(&g_gpu);

    input.rumble_hook = rumble;
    input.rumble_supported = 1;
    input2.rumble_hook = rumble;
    input2.rumble_supported = 1;

    if (!port::boot("config.xml")) {
        show_error("OutRun ROMs not found",
                   "Copy the OutRun Revision B ROM files into the roms folder beside default.xex.");
        x360_video_close();
        return 1;
    }
    // The console's audio driver plays 48 kHz; older config.xml files say 44100.
    if (config.sound.rate != x360::AudioQueue::kRate) {
        config.sound.rate = x360::AudioQueue::kRate;
        config.set_fps(config.video.fps); // re-initialises the chips at the new rate
    }

    using clock = std::chrono::steady_clock;
    auto fps_start = clock::now();
    int fps_frames = 0;
    char fps_text[96] = "";
    uint64_t vblank = 0;
    bool was_ui_open = false;

    for (;;) {
        // The Guide or another system screen: hold the engine (XAM keeps Back from the title meanwhile).
        const bool ui_open = xsdk_system_ui_open();
        if (ui_open && !was_ui_open) { rumble(0, 0.f); rumble(1, 0.f); }
        if (!ui_open && was_ui_open) g_audio_queue.clear();
        was_ui_open = ui_open;

        // 30 fps logic (config fps 0 or 1) runs every other vblank; 60 fps every one.
        const bool run_frame = !ui_open && (port::frames_per_second() >= 60 || (vblank & 1) == 0);
        vblank++;
        if (run_frame) {
            bool buttons[Input::PAD_BUTTONS];
            int16_t axes[Input::PAD_AXES];
            x360::Pad pad;
            const bool connected = read_pad(0, pad);
            x360::map_pad(pad, buttons, axes);
            input.set_pad(connected, buttons, axes);
            // Player 2 (2 player mode): the second controller. Only with the mode on, and while it's unplugged
            // only once a second (asking an empty port every frame costs time)
            static bool connected2 = false;
            static int recheck2 = 0;
            if (otwoplayer.wants_pad2() && (connected2 || --recheck2 <= 0))
            {
                x360::Pad pad2;
                connected2 = read_pad(1, pad2);
                if (!connected2) recheck2 = 60;
                x360::map_pad(pad2, buttons, axes);
                input2.set_pad(connected2, buttons, axes);
            }
            else if (!connected2)
            {
                x360::map_pad(x360::Pad{}, buttons, axes);
                input2.set_pad(false, buttons, axes);
            }
            if (!port::frame()) break; // the menu's QUIT
            g_gpu_drawn = false;       // a new frame recorded, if the GPU renderer is on
            fps_frames++;
        }

        if (!x360_video_begin()) break;
        if (gpu::recorder.active()) {
            // A frame the engine recorded is drawn by the GPU; else the last one shown again
            if (gpu::recorder.ready && !g_gpu_drawn) {
                g_gpu.begin_frame();
                g_gpu_renderer.render(g_gpu, gpu::recorder.frame);
                g_gpu_drawn = true;
                g_gpu_screen = true;
            }
            const gpu::Frame &f = gpu::recorder.frame;
            if (g_gpu_screen)
                x360_video_screen_texture(g_gpu.screen(), uint32_t(f.width), uint32_t(f.height),
                                          screen_aspect(f.width, f.height), config.video.filtering != 0,
                                          config.video.mode == video_settings_t::MODE_STRETCH);
        } else if (g_screen)
            x360_video_screen(g_screen, uint32_t(g_screen_width), uint32_t(g_screen_height), uint32_t(g_screen_width),
                              screen_aspect(g_screen_width, g_screen_height), config.video.filtering != 0,
                              config.video.mode == video_settings_t::MODE_STRETCH);
        if (config.video.fps_count) {
            const auto now = clock::now();
            const double seconds = std::chrono::duration<double>(now - fps_start).count();
            if (seconds >= 1.0) {
                std::snprintf(fps_text, sizeof fps_text, "%.1f fps  audio %d ms  %u gaps",
                              fps_frames / seconds, g_audio_queue.level() * 1000 / x360::AudioQueue::kRate,
                              g_audio_queue.underruns());
                xsdk_log_write("perf: %s", fps_text);
                fps_frames = 0;
                fps_start = now;
            }
            x360_video_text(24, 680, 1, 0xFFFFFF00, fps_text);
        }
        x360_video_end(0xFF000000);
    }

    rumble(0, 0.f);
    rumble(1, 0.f);
    port::shutdown();
    g_audio_out.close();
    gpu::recorder.set_backend(nullptr);
    g_gpu.close();
    x360_video_close();
    const std::string dashboard = read_dashboard();
    if (!dashboard.empty()) {
        xsdk_log_write("cannonball: back to %s", dashboard.c_str());
        xsdk_launch(dashboard.c_str(), nullptr, 0); // returns only if it can't: then the default dashboard
        xsdk_log_write("cannonball: could not launch %s", dashboard.c_str());
    }
    return 0;
}
