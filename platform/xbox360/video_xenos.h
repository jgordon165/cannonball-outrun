// The display, through xsdk's GPU layer (video_xenos.c): the engine's screen as one textured quad at the
// arcade monitor's shape, centred on the 1280x720 display, and text over it (xsdk_text). Drawing thread only.
// Adapted from jgordon165/daytona-arcade-recomp's platform/xbox360/video_xenos.h (BSD-3-Clause, THIRD_PARTY.md).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opens the GPU, the display and the text; false (with the reason in the log) if any of them failed.
bool x360_video_open(uint32_t *width, uint32_t *height);
void x360_video_close(void);
// Starts a frame: waits for a front buffer to come off screen (that paces the loop to the display).
bool x360_video_begin(void);
// Copies the screen (width x height 0x00RRGGBB words, stride words apart) into the next screen texture and
// draws it, filtered or sharp. aspect: the picture's width / height as it should be seen (4:3 for the
// arcade's 320x224; wider for the widescreen mode); stretch: fill the display's width instead.
void x360_video_screen(const uint32_t *pixels, uint32_t width, uint32_t height, uint32_t stride, float aspect,
	bool smooth, bool stretch);
// The same for a screen the GPU drew (the GPU renderer's, gpu_xenos.hpp): a tiled TEXTURE_WIDTH x TEXTURE_HEIGHT
// A8R8G8B8 texture (an XsdkTexture), its top left width x height. Sets the display target again first, as the
// GPU renderer's passes left it on theirs.
void x360_video_screen_texture(const void *texture, uint32_t width, uint32_t height, float aspect, bool smooth,
	bool stretch);
void x360_video_text(int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *utf8);
// Ends the frame: shows it at the next vblank; the next frame starts on clear_argb.
void x360_video_end(uint32_t clear_argb);

#ifdef __cplusplus
}
#endif
