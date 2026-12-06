// The engine's sound to the console's audio driver, without xsdk so the host tests run it
// (tests/test_xbox360_frontend.cpp). The game thread pushes each engine frame's 16-bit stereo at 48 kHz (800
// frames at 60 fps); the audio thread takes 256-frame float blocks, as xsdk's driver wants them (xsdk/audio.h).
//
// The display paces the engine, and a 720p display's 60 Hz is the console's clock, not the audio driver's, so the
// two drift a little. The queue is held near a cushion by playing up to 0.5% faster or slower (linear
// interpolation, inaudible at that ratio); after an underrun it stays silent until the cushion is back, one short
// gap instead of a crackle on every block. A backlog (the Guide open, a slow load) is dropped, not played late.
#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <mutex>

namespace x360 {

class AudioQueue {
public:
    static constexpr int kRate = 48000;
    static constexpr int kBlock = 256;              // frames per driver block (xsdk/audio.h)
    static constexpr int kCushion = kRate * 40 / 1000; // 40 ms kept queued
    static constexpr int kBacklog = kRate / 4;       // more than 250 ms queued: drop it
    static constexpr double kMaxAdjust = 0.005;      // +-0.5% speed

    // Game thread: frames of interleaved stereo.
    void push(const int16_t* stereo, int frames) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (int(queue_.size() / 2) > kBacklog) {
            queue_.clear();
            primed_ = false;
            ++dropped_;
        }
        queue_.insert(queue_.end(), stereo, stereo + frames * 2);
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.clear();
        primed_ = false;
        pos_ = 0.0;
    }

    // Audio thread: the next block, kBlock frames into left and right (-1..1).
    void fill(float* left, float* right) {
        std::lock_guard<std::mutex> lock(mutex_);
        const int level = int(queue_.size() / 2);
        if (!primed_) {
            if (level < kCushion) {
                std::fill(left, left + kBlock, 0.f);
                std::fill(right, right + kBlock, 0.f);
                return;
            }
            primed_ = true;
            pos_ = 0.0;
        }
        // Faster when above the cushion, slower when below, in proportion, within kMaxAdjust.
        const double error = double(level - kCushion) / double(kCushion);
        ratio_ = 1.0 + std::clamp(error * kMaxAdjust, -kMaxAdjust, kMaxAdjust);
        // Frames this block reads: positions pos_ .. pos_ + (kBlock-1)*ratio_, and the one after for interpolation.
        const int need = int(pos_ + (kBlock - 1) * ratio_) + 2;
        if (need > level) {
            ++underruns_;
            primed_ = false;
            std::fill(left, left + kBlock, 0.f);
            std::fill(right, right + kBlock, 0.f);
            return;
        }
        constexpr float kScale = 1.f / 32768.f;
        double p = pos_;
        for (int i = 0; i < kBlock; i++) {
            const size_t a = size_t(p);
            const float t = float(p - double(a));
            const float l0 = queue_[a * 2], r0 = queue_[a * 2 + 1];
            const float l1 = queue_[a * 2 + 2], r1 = queue_[a * 2 + 3];
            left[i] = (l0 + (l1 - l0) * t) * kScale;
            right[i] = (r0 + (r1 - r0) * t) * kScale;
            p += ratio_;
        }
        const size_t consumed = size_t(p);
        pos_ = p - double(consumed);
        queue_.erase(queue_.begin(), queue_.begin() + std::ptrdiff_t(consumed * 2));
    }

    unsigned underruns() { std::lock_guard<std::mutex> lock(mutex_); return underruns_; }
    unsigned dropped() { std::lock_guard<std::mutex> lock(mutex_); return dropped_; }
    double ratio() { std::lock_guard<std::mutex> lock(mutex_); return ratio_; }
    int level() { std::lock_guard<std::mutex> lock(mutex_); return int(queue_.size() / 2); }

private:
    std::mutex mutex_;
    std::deque<int16_t> queue_;
    bool primed_ = false;
    double pos_ = 0.0;   // fractional read position into the queue's first frames
    double ratio_ = 1.0;
    unsigned underruns_ = 0, dropped_ = 0;
};

} // namespace x360
