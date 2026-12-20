// The GPU renderer's Backend on OpenGL, for the tests (gpu_gl.cpp)
#pragma once

#include <string>
#include <vector>

#include "gpu/gpu.hpp"

class GlBackend : public gpu::Backend
{
public:
    GlBackend();
    ~GlBackend();
    // A headless context and the shaders from shader_dir; false if either isn't to be had
    bool open(const std::string& shader_dir);
    std::string renderer_name;

    void upload(gpu::Texture t, const void* data) override;
    void upload_event(int index, const gpu::Event& e) override;
    void begin_pass() override;
    void draw(const gpu::Draw& d) override;
    void end_pass(gpu::Texture dest) override;

    // A picture texture's texels, R, G, B, A bytes, TARGET_W x TARGET_H
    void read(gpu::Texture t, std::vector<uint8_t>& rgba);
    bool ok() const;

    int passes = 0, draws = 0;
    std::vector<gpu::Draw>* trace = nullptr;

    // The probe stream (tests/xenos_sim_check.py): every upload, and for each probed draw the pictures it reads,
    // then the draw alone, unblended, on a cleared target: its output at some of its pixels ('T' and 'D' records)
    FILE* probe = nullptr;
    bool probing = false;      // probe the draws from now on
    int probe_every_sprite = 4;

private:
    struct Impl;
    Impl* impl;
};
