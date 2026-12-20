// The GPU renderer's Backend (src/main/gpu/gpu.hpp) on the Xbox 360's GPU, through xsdk: textures in GPU
// memory, the target in eDRAM (TARGET_W x TARGET_H), each pass resolved into its picture texture. Drawing thread
// only, between x360_video_begin and x360_video_end.
#pragma once

#include "gpu/gpu.hpp"

class XenosBackend : public gpu::Backend
{
public:
    // After x360_video_open; false (the reason in the log) if a shader or a texture wasn't to be had
    bool open();
    void close();
    // Before each frame's Renderer::render: the next frame's set of event and palette textures (the frame two
    // before, which last used them, is off screen once x360_video_begin returns)
    void begin_frame();
    // The colours of the last frame drawn (gpu::TEX_SCREEN), a tiled A8R8G8B8 TARGET_W x TARGET_H texture
    const void* screen() const;

    void upload(gpu::Texture t, const void* data) override;
    void upload_event(int index, const gpu::Event& e) override;
    void begin_pass() override;
    void draw(const gpu::Draw& d) override;
    void end_pass(gpu::Texture dest) override;
};
