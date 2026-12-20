// The GPU renderer's Backend on xsdk (gpu_xenos.hpp). A pass: xsdk_gpu_set_target over eDRAM, the draws, then
// xsdk_gpu_resolve_texture into the pass's picture texture (eDRAM cleared after), as xsdk's tests/test_render.c
// renders into a texture and samples it in a later pass. Each draw: the one vertex shader (gpu_quad.vert) and the
// program's pixel shader, their literals, the quad's place and the program's uniforms as constants, its textures
// point sampled and clamped, and blending as the Draw says (gpu.hpp, Blend).
//
// Textures the CPU writes while frames are queued come in sets: each frame's event textures (tile RAM, text RAM,
// the road's lines, MAX_EVENTS of each) and palette in one of two sets, a frame's set free again once
// x360_video_begin has returned two frames on (docs/GUIDE.md, "Memory the GPU reads", as video_xenos.c's screen
// textures). The ROM textures change only with the tile ROM (patch_tiles), and then after the GPU is idle.
#include "gpu_xenos.hpp"

#include <cstring>

extern "C" {
#ifndef CANNONBALL_SHADERS_HEADER
#define CANNONBALL_SHADERS_HEADER "default_shaders.h"
#endif
#include CANNONBALL_SHADERS_HEADER
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/shader.h"
#include "xsdk/texture.h"
}

namespace {

constexpr int SETS = 2;
constexpr uint32_t FENCE_TIMEOUT_MS = 1000;
constexpr uint32_t QUAD_BYTES = 4 * 2 * 4; // 4 corners, x and y

struct Program {
	const XsdkBuiltShader *built;
	uint32_t uniform;     // the Params block's first constant
	uint32_t sampler[3];  // fetch constant of binding 0, 1, 2
};

const Program PROGRAMS[gpu::PROGRAMS] = {
	{ &gpu_start_frag, GPU_START_FRAG_UNIFORM_1_0, { GPU_START_FRAG_SAMPLER_0_0, GPU_START_FRAG_SAMPLER_0_1, 0 } },
	{ &gpu_tiles_frag, GPU_TILES_FRAG_UNIFORM_1_0, { GPU_TILES_FRAG_SAMPLER_0_0, GPU_TILES_FRAG_SAMPLER_0_1, 0 } },
	{ &gpu_text_frag, GPU_TEXT_FRAG_UNIFORM_1_0, { GPU_TEXT_FRAG_SAMPLER_0_0, GPU_TEXT_FRAG_SAMPLER_0_1, 0 } },
	{ &gpu_road_frag, GPU_ROAD_FRAG_UNIFORM_1_0,
		{ GPU_ROAD_FRAG_SAMPLER_0_0, GPU_ROAD_FRAG_SAMPLER_0_1, GPU_ROAD_FRAG_SAMPLER_0_2 } },
	{ &gpu_sprite_frag, GPU_SPRITE_FRAG_UNIFORM_1_0, { GPU_SPRITE_FRAG_SAMPLER_0_0, GPU_SPRITE_FRAG_SAMPLER_0_1, 0 } },
	{ &gpu_view_frag, GPU_VIEW_FRAG_UNIFORM_1_0, { GPU_VIEW_FRAG_SAMPLER_0_0, 0, 0 } },
	{ &gpu_rgb_frag, GPU_RGB_FRAG_UNIFORM_1_0,
		{ GPU_RGB_FRAG_SAMPLER_0_0, GPU_RGB_FRAG_SAMPLER_0_1, GPU_RGB_FRAG_SAMPLER_0_2 } },
};


struct State {
	bool open;
	XsdkShader vertex;
	XsdkShader pixel[gpu::PROGRAMS];
	bool loaded[gpu::PROGRAMS + 1];
	// The ROM textures and the pictures, by gpu::Texture; the event textures and the palette in their sets
	XsdkTexture texture[gpu::TEXTURES];
	XsdkTexture tile_ram[SETS][gpu::MAX_EVENTS], text_ram[SETS][gpu::MAX_EVENTS], lines[SETS][gpu::MAX_EVENTS];
	XsdkTexture palette[SETS];
	int set;    // this frame's
	int event;  // the event drawn now
	bool drawn; // a frame has drawn since open: uploads of the ROM textures wait for the GPU
	XsdkSamplerState point;
	XsdkBlendState none, layer;
	volatile uint32_t *quad;
} s;

uint32_t format_of(gpu::Format f)
{
	return f == gpu::FORMAT_R8 ? XSDK_FORMAT_R8 : f == gpu::FORMAT_R32F ? XSDK_FORMAT_R32F : XSDK_FORMAT_A8R8G8B8;
}

uint32_t texel_bytes(gpu::Format f)
{
	return f == gpu::FORMAT_R8 ? 1 : 4;
}

bool create(XsdkTexture *t, gpu::Texture kind)
{
	const gpu::TextureInfo &info = gpu::texture_info(kind);
	const NTSTATUS status = xsdk_texture_create(t, format_of(info.format), (uint32_t)info.width,
		(uint32_t)info.height, 1, true);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("gpu: xsdk_texture_create (%d, %dx%d) failed: 0x%08X", (int)kind, info.width, info.height,
			(unsigned)status);
		return false;
	}
	return true;
}

void fill(XsdkTexture *t, gpu::Texture kind, const void *data)
{
	const gpu::TextureInfo &info = gpu::texture_info(kind);
	xsdk_texture_upload(t, 0, data, (uint32_t)info.width * texel_bytes(info.format));
	xsdk_gpu_invalidate(t->address, t->size_bytes);
}

// GPU memory takes 32-bit stores (xsdk docs/PITFALLS.md, "Plain stores to GPU memory")
void write_gpu(volatile uint32_t *memory, const float *data, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++) {
		uint32_t word;
		std::memcpy(&word, &data[i], 4);
		memory[i] = word;
	}
	xsdk_gpu_invalidate(xsdk_gpu_address(memory), count * 4);
}

const XsdkTexture *texture_for(gpu::Texture t)
{
	switch (t) {
	case gpu::TEX_TILE_RAM: return &s.tile_ram[s.set][s.event];
	case gpu::TEX_TEXT_RAM: return &s.text_ram[s.set][s.event];
	case gpu::TEX_LINES: return &s.lines[s.set][s.event];
	case gpu::TEX_PALETTE: return &s.palette[s.set];
	default: return &s.texture[t];
	}
}

} // namespace

bool XenosBackend::open()
{
	if (s.open)
		return true;
	std::memset(&s, 0, sizeof s);
	NTSTATUS status = xsdk_shader_load(&s.vertex, gpu_quad_vert.container, gpu_quad_vert.container_bytes);
	if (NT_SUCCESS(status)) {
		s.loaded[gpu::PROGRAMS] = true;
		XsdkVertexElement corner;
		std::memset(&corner, 0, sizeof corner);
		corner.usage = XSDK_USAGE_POSITION;
		corner.format = XSDK_VERTEX_FLOAT2;
		const uint32_t strides[] = { 8 };
		status = xsdk_shader_set_vertex_layout(&s.vertex, &corner, 1, strides);
	}
	for (int p = 0; p < gpu::PROGRAMS && NT_SUCCESS(status); p++) {
		status = xsdk_shader_load(&s.pixel[p], PROGRAMS[p].built->container, PROGRAMS[p].built->container_bytes);
		s.loaded[p] = NT_SUCCESS(status);
	}
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("gpu: loading the shaders failed: 0x%08X", (unsigned)status);
		close();
		return false;
	}

	bool ok = true;
	for (int t = 0; t < gpu::TEXTURES && ok; t++) {
		const gpu::Texture kind = (gpu::Texture)t;
		if (kind == gpu::TEX_TILE_RAM || kind == gpu::TEX_TEXT_RAM || kind == gpu::TEX_LINES || kind == gpu::TEX_PALETTE)
			continue;
		ok = create(&s.texture[t], kind);
	}
	for (int set = 0; set < SETS && ok; set++) {
		ok = create(&s.palette[set], gpu::TEX_PALETTE);
		for (int e = 0; e < gpu::MAX_EVENTS && ok; e++)
			ok = create(&s.tile_ram[set][e], gpu::TEX_TILE_RAM) && create(&s.text_ram[set][e], gpu::TEX_TEXT_RAM) &&
				create(&s.lines[set][e], gpu::TEX_LINES);
	}
	s.quad = xsdk_gpu_alloc(QUAD_BYTES);
	if (!ok || !s.quad) {
		xsdk_log_write("gpu: out of GPU memory for the textures");
		close();
		return false;
	}
	const float corners[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	write_gpu(s.quad, corners, 8);

	XsdkSampler point;
	std::memset(&point, 0, sizeof point);
	point.mag_filter = point.min_filter = point.mip_filter = XSDK_FILTER_POINT;
	point.address_u = point.address_v = XSDK_ADDRESS_CLAMP;
	xsdk_texture_sampler_state(&s.point, &point);
	XsdkBlend none;
	std::memset(&none, 0, sizeof none);
	none.color_source = none.alpha_source = XSDK_BLEND_ONE;
	none.color_dest = none.alpha_dest = XSDK_BLEND_ZERO;
	none.color_op = none.alpha_op = XSDK_BLEND_OP_ADD;
	none.write_mask = XSDK_WRITE_ALL;
	// colour = source + destination * source alpha; alpha as it was (gpu.hpp, BLEND_LAYER)
	XsdkBlend layer = none;
	layer.color_dest = XSDK_BLEND_SRC_ALPHA;
	layer.alpha_source = XSDK_BLEND_ZERO;
	layer.alpha_dest = XSDK_BLEND_ONE;
	layer.write_mask = XSDK_WRITE_RED | XSDK_WRITE_GREEN | XSDK_WRITE_BLUE;
	xsdk_gpu_blend_state(&s.none, &none);
	xsdk_gpu_blend_state(&s.layer, &layer);
	s.open = true;
	xsdk_log_write("gpu: the GPU renderer is ready");
	return true;
}

void XenosBackend::close()
{
	if (s.drawn)
		xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	for (int t = 0; t < gpu::TEXTURES; t++)
		if (s.texture[t].texels)
			xsdk_texture_free(&s.texture[t]);
	for (int set = 0; set < SETS; set++) {
		if (s.palette[set].texels)
			xsdk_texture_free(&s.palette[set]);
		for (int e = 0; e < gpu::MAX_EVENTS; e++) {
			if (s.tile_ram[set][e].texels) xsdk_texture_free(&s.tile_ram[set][e]);
			if (s.text_ram[set][e].texels) xsdk_texture_free(&s.text_ram[set][e]);
			if (s.lines[set][e].texels) xsdk_texture_free(&s.lines[set][e]);
		}
	}
	if (s.quad)
		xsdk_gpu_free(s.quad);
	if (s.loaded[gpu::PROGRAMS])
		xsdk_shader_free(&s.vertex);
	for (int p = 0; p < gpu::PROGRAMS; p++)
		if (s.loaded[p])
			xsdk_shader_free(&s.pixel[p]);
	std::memset(&s, 0, sizeof s);
}

void XenosBackend::begin_frame()
{
	s.set ^= 1;
	s.event = 0;
}

const void *XenosBackend::screen() const
{
	return &s.texture[gpu::TEX_SCREEN];
}

void XenosBackend::upload(gpu::Texture t, const void *data)
{
	if (t == gpu::TEX_PALETTE) {
		fill(&s.palette[s.set], t, data);
		return;
	}
	// A ROM texture: after the frames that may read it
	if (s.drawn)
		xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	fill(&s.texture[t], t, data);
}

void XenosBackend::upload_event(int index, const gpu::Event &e)
{
	s.event = index < 0 ? 0 : index >= gpu::MAX_EVENTS ? gpu::MAX_EVENTS - 1 : index;
	fill(&s.tile_ram[s.set][s.event], gpu::TEX_TILE_RAM, e.tile_ram);
	fill(&s.text_ram[s.set][s.event], gpu::TEX_TEXT_RAM, e.text_ram);
	fill(&s.lines[s.set][s.event], gpu::TEX_LINES, e.lines);
}

void XenosBackend::begin_pass()
{
	xsdk_gpu_set_target(gpu::TARGET_W, gpu::TARGET_H);
	s.drawn = true;
}

void XenosBackend::draw(const gpu::Draw &d)
{
	const Program &p = PROGRAMS[d.program];
	// Clip space is y up and texture row 0 the top (docs/GUIDE.md): pixel (0, 0) at (-1, 1)
	const float quad[8] = { d.rect[0], d.rect[1], d.rect[2], d.rect[3],
		-1.0f, 1.0f, 2.0f / gpu::TARGET_W, -2.0f / gpu::TARGET_H };
	xsdk_gpu_set_shaders(&s.vertex, &s.pixel[d.program]);
	xsdk_built_shader_set_literals(&gpu_quad_vert);
	xsdk_built_shader_set_literals(p.built);
	xsdk_gpu_set_vertex_constants(GPU_QUAD_VERT_UNIFORM_1_0, quad, 2);
	xsdk_gpu_set_pixel_constants(p.uniform, &d.u[0][0], gpu::UNIFORMS);
	for (int i = 0; i < d.textures && i < 3; i++)
		xsdk_gpu_set_texture(p.sampler[i], texture_for(d.texture[i]), &s.point);
	xsdk_gpu_set_blend(d.blend == gpu::BLEND_LAYER ? &s.layer : &s.none);
	xsdk_gpu_set_vertices(0, xsdk_gpu_address(s.quad), QUAD_BYTES);
	xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_STRIP, 4);
}

void XenosBackend::end_pass(gpu::Texture dest)
{
	xsdk_gpu_resolve_texture(&s.texture[dest], 0);
}
