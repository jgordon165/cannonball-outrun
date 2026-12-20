// The GPU renderer's Backend (src/main/gpu/gpu.hpp) on OpenGL 4.5, headless (EGL, surfaceless): the Xbox 360's
// shaders (platform/xbox360/shaders/gpu_*), as written, on the PC's GPU or Mesa's llvmpipe, for the parity tests.
// The shaders' Vulkan bindings become OpenGL's: sets dropped, the vertex shader's block at binding 1 (OpenGL's
// blocks share their bindings between stages). The target is a framebuffer texture, copied into the destination
// at the pass's end as the Xbox 360 resolves eDRAM.
#include "gpu_gl.hpp"

#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <regex>
#include <sstream>
#include <vector>

namespace
{
const char* const PROGRAM_FILES[gpu::PROGRAMS] =
{
    "gpu_start.frag", "gpu_tiles.frag", "gpu_text.frag", "gpu_road.frag", "gpu_sprite.frag", "gpu_view.frag",
    "gpu_rgb.frag",
};

std::string read_file(const std::string& path)
{
    std::ifstream f(path);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// Vulkan GLSL to OpenGL GLSL: the sets go, and the vertex shader's block moves to binding 1
std::string to_opengl(std::string src, bool vertex)
{
    src = std::regex_replace(src, std::regex("set = [0-9]+, "), "");
    if (vertex)
        src = std::regex_replace(src, std::regex("binding = 0, std140"), "binding = 1, std140");
    return src;
}

GLuint compile(GLenum type, const std::string& src, const std::string& name)
{
    GLuint s = glCreateShader(type);
    const char* p = src.c_str();
    glShaderSource(s, 1, &p, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[4096];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "gpu_gl: %s didn't compile:\n%s\n", name.c_str(), log);
        return 0;
    }
    return s;
}
}

struct GlBackend::Impl
{
    GLuint probe_target = 0, probe_fbo = 0;
    uint32_t version[gpu::TEXTURES] = {}, emitted[gpu::TEXTURES] = {};
    uint32_t sprite_count = 0, sample_seed = 1;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    GLuint programs[gpu::PROGRAMS] = {};
    GLuint textures[gpu::TEXTURES] = {};
    GLuint target = 0, fbo = 0, vao = 0, quad = 0, ubo_vertex = 0, ubo_pixel = 0;
};

GlBackend::GlBackend() : impl(new Impl) {}

GlBackend::~GlBackend()
{
    if (impl->context != EGL_NO_CONTEXT)
    {
        eglMakeCurrent(impl->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(impl->display, impl->context);
        eglTerminate(impl->display);
    }
    delete impl;
}

bool GlBackend::open(const std::string& shader_dir)
{
    auto get_display = (PFNEGLGETPLATFORMDISPLAYEXTPROC) eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (!get_display) return false;
    impl->display = get_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    EGLint major, minor;
    if (impl->display == EGL_NO_DISPLAY || !eglInitialize(impl->display, &major, &minor)) return false;
    eglBindAPI(EGL_OPENGL_API);
    const EGLint attributes[] = { EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
    impl->context = eglCreateContext(impl->display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attributes);
    if (impl->context == EGL_NO_CONTEXT) return false;
    if (!eglMakeCurrent(impl->display, EGL_NO_SURFACE, EGL_NO_SURFACE, impl->context)) return false;
    renderer_name = (const char*) glGetString(GL_RENDERER);

    const std::string vsrc = to_opengl(read_file(shader_dir + "/gpu_quad.vert"), true);
    GLuint vs = compile(GL_VERTEX_SHADER, vsrc, "gpu_quad.vert");
    if (!vs) return false;
    for (int p = 0; p < gpu::PROGRAMS; p++)
    {
        const std::string fsrc = read_file(shader_dir + "/" + PROGRAM_FILES[p]);
        if (fsrc.empty()) { std::fprintf(stderr, "gpu_gl: no %s\n", PROGRAM_FILES[p]); return false; }
        GLuint fs = compile(GL_FRAGMENT_SHADER, to_opengl(fsrc, false), PROGRAM_FILES[p]);
        if (!fs) return false;
        GLuint prog = glCreateProgram();
        glAttachShader(prog, vs);
        glAttachShader(prog, fs);
        glLinkProgram(prog);
        GLint ok = 0;
        glGetProgramiv(prog, GL_LINK_STATUS, &ok);
        if (!ok)
        {
            char log[4096];
            glGetProgramInfoLog(prog, sizeof log, nullptr, log);
            std::fprintf(stderr, "gpu_gl: %s didn't link:\n%s\n", PROGRAM_FILES[p], log);
            return false;
        }
        impl->programs[p] = prog;
    }

    glGenTextures(gpu::TEXTURES, impl->textures);
    for (int t = 0; t < gpu::TEXTURES; t++)
    {
        const gpu::TextureInfo& info = gpu::texture_info((gpu::Texture) t);
        glBindTexture(GL_TEXTURE_2D, impl->textures[t]);
        const GLenum internal = info.format == gpu::FORMAT_R8 ? GL_R8 : info.format == gpu::FORMAT_R32F ? GL_R32F : GL_RGBA8;
        glTexStorage2D(GL_TEXTURE_2D, 1, internal, info.width, info.height);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glGenTextures(1, &impl->target);
    glBindTexture(GL_TEXTURE_2D, impl->target);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, gpu::TARGET_W, gpu::TARGET_H);
    glGenFramebuffers(1, &impl->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, impl->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, impl->target, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;

    const float corners[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
    glGenTextures(1, &impl->probe_target);
    glBindTexture(GL_TEXTURE_2D, impl->probe_target);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, gpu::TARGET_W, gpu::TARGET_H);
    glGenFramebuffers(1, &impl->probe_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, impl->probe_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, impl->probe_target, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;

    glGenVertexArrays(1, &impl->vao);
    glBindVertexArray(impl->vao);
    glGenBuffers(1, &impl->quad);
    glBindBuffer(GL_ARRAY_BUFFER, impl->quad);
    glBufferData(GL_ARRAY_BUFFER, sizeof corners, corners, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glEnableVertexAttribArray(0);
    glGenBuffers(1, &impl->ubo_vertex);
    glGenBuffers(1, &impl->ubo_pixel);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    return glGetError() == GL_NO_ERROR;
}

static void upload_texture(GLuint tex, gpu::Texture t, const void* data)
{
    const gpu::TextureInfo& info = gpu::texture_info(t);
    glBindTexture(GL_TEXTURE_2D, tex);
    if (info.format == gpu::FORMAT_R8)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, info.width, info.height, GL_RED, GL_UNSIGNED_BYTE, data);
    else if (info.format == gpu::FORMAT_R32F)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, info.width, info.height, GL_RED, GL_FLOAT, data);
    else // 0x00RRGGBB words: B, G, R, A in memory on the PC
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, info.width, info.height, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, data);
}

static size_t texture_bytes(gpu::Texture t)
{
    const gpu::TextureInfo& info = gpu::texture_info(t);
    return (size_t) info.width * info.height * (info.format == gpu::FORMAT_R8 ? 1 : 4);
}

// A 'T' record: texture, its bytes (R8 bytes, R32F floats, ARGB 0x00RRGGBB words, pictures R, G, B, A bytes)
static void emit_texture(FILE* f, uint32_t t, uint32_t kind, const void* data, size_t bytes)
{
    const uint32_t head[4] = { 'T', t, kind, (uint32_t) bytes };
    std::fwrite(head, 4, 4, f);
    std::fwrite(data, 1, bytes, f);
}

void GlBackend::upload(gpu::Texture t, const void* data)
{
    upload_texture(impl->textures[t], t, data);
    if (probe) emit_texture(probe, t, 0, data, texture_bytes(t));
}

void GlBackend::upload_event(int, const gpu::Event& e)
{
    upload_texture(impl->textures[gpu::TEX_TILE_RAM], gpu::TEX_TILE_RAM, e.tile_ram);
    upload_texture(impl->textures[gpu::TEX_TEXT_RAM], gpu::TEX_TEXT_RAM, e.text_ram);
    upload_texture(impl->textures[gpu::TEX_LINES], gpu::TEX_LINES, e.lines);
    if (probe)
    {
        emit_texture(probe, gpu::TEX_TILE_RAM, 0, e.tile_ram, sizeof e.tile_ram);
        emit_texture(probe, gpu::TEX_TEXT_RAM, 0, e.text_ram, sizeof e.text_ram);
        emit_texture(probe, gpu::TEX_LINES, 0, e.lines, sizeof e.lines);
    }
}

void GlBackend::begin_pass()
{
    glBindFramebuffer(GL_FRAMEBUFFER, impl->fbo);
    glViewport(0, 0, gpu::TARGET_W, gpu::TARGET_H);
    passes++;
}

static void issue(GLuint* programs, GLuint* textures, GLuint ubo_vertex, GLuint ubo_pixel, const gpu::Draw& d,
                  bool blend);

void GlBackend::draw(const gpu::Draw& d)
{
    bool probed = probe && probing;
    if (probed && d.program == gpu::PROG_SPRITE)
        probed = (impl->sprite_count++ % probe_every_sprite) == 0;
    if (probed)
    {
        // The pictures it reads, as they are now
        for (int i = 0; i < d.textures; i++)
        {
            const gpu::Texture t = d.texture[i];
            if (t >= gpu::TEX_INDEX0 && impl->emitted[t] != impl->version[t] + 1)
            {
                std::vector<uint8_t> rgba;
                read(t, rgba);
                emit_texture(probe, t, 1, rgba.data(), rgba.size());
                impl->emitted[t] = impl->version[t] + 1;
            }
        }
        // The draw alone, on 0x5A everywhere (no output of these shaders has alpha 0x5A)
        glBindFramebuffer(GL_FRAMEBUFFER, impl->probe_fbo);
        glViewport(0, 0, gpu::TARGET_W, gpu::TARGET_H);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearColor(0x5A / 255.0f, 0x5A / 255.0f, 0x5A / 255.0f, 0x5A / 255.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        issue(impl->programs, impl->textures, impl->ubo_vertex, impl->ubo_pixel, d, false);
        std::vector<uint8_t> out((size_t) gpu::TARGET_W * gpu::TARGET_H * 4);
        glBindTexture(GL_TEXTURE_2D, impl->probe_target);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
        // Pixels: the corners and edges of its rectangle, and some at random
        std::vector<int32_t> samples;
        const int x0 = (int) d.rect[0], y0 = (int) d.rect[1], x1 = (int) d.rect[2], y1 = (int) d.rect[3];
        auto add = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= gpu::TARGET_W || y >= gpu::TARGET_H) return;
            const uint8_t* p = &out[((size_t) y * gpu::TARGET_W + x) * 4];
            samples.push_back(x);
            samples.push_back(y);
            samples.push_back(p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24));
        };
        add(x0, y0); add(x1 - 1, y1 - 1); add(x0 - 1, y0); add(x1, y1 - 1);
        const int count = d.program == gpu::PROG_SPRITE ? 12 : 40;
        for (int i = 0; i < count && x1 > x0 && y1 > y0; i++)
        {
            impl->sample_seed = impl->sample_seed * 1103515245u + 12345u;
            const uint32_t r = impl->sample_seed >> 8;
            add(x0 + (int) (r % (uint32_t) (x1 - x0)), y0 + (int) ((r / 4096) % (uint32_t) (y1 - y0)));
        }
        // 'D': program, rect, uniforms, textures, samples (x, y, RGBA)
        const uint32_t head[3] = { 'D', (uint32_t) d.program, (uint32_t) d.textures };
        std::fwrite(head, 4, 3, probe);
        std::fwrite(d.rect, 4, 4, probe);
        std::fwrite(d.u, 4, gpu::UNIFORMS * 4, probe);
        for (int i = 0; i < 4; i++)
        {
            const uint32_t t = i < d.textures ? (uint32_t) d.texture[i] : 0xFFFFFFFF;
            std::fwrite(&t, 4, 1, probe);
        }
        const uint32_t n = (uint32_t) samples.size() / 3;
        std::fwrite(&n, 4, 1, probe);
        std::fwrite(samples.data(), 4, samples.size(), probe);
        glBindFramebuffer(GL_FRAMEBUFFER, impl->fbo);
    }
    issue(impl->programs, impl->textures, impl->ubo_vertex, impl->ubo_pixel, d, d.blend == gpu::BLEND_LAYER);
    draws++;
    if (trace) trace->push_back(d);
}

static void issue(GLuint* programs, GLuint* textures, GLuint ubo_vertex, GLuint ubo_pixel, const gpu::Draw& d,
                  bool blend)
{
    // OpenGL's framebuffer row 0 is clip space's bottom, so y goes up from -1: row y lands in texture row y
    const float place[8] = { d.rect[0], d.rect[1], d.rect[2], d.rect[3],
                             -1.0f, -1.0f, 2.0f / gpu::TARGET_W, 2.0f / gpu::TARGET_H };
    glBindBuffer(GL_UNIFORM_BUFFER, ubo_vertex);
    glBufferData(GL_UNIFORM_BUFFER, sizeof place, place, GL_STREAM_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, ubo_vertex);
    glBindBuffer(GL_UNIFORM_BUFFER, ubo_pixel);
    glBufferData(GL_UNIFORM_BUFFER, sizeof d.u, d.u, GL_STREAM_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ubo_pixel);
    glUseProgram(programs[d.program]);
    for (int i = 0; i < d.textures; i++)
    {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, textures[d.texture[i]]);
    }
    if (blend)
    {
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_SRC_ALPHA);
        glBlendEquation(GL_FUNC_ADD);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    }
    else
    {
        glDisable(GL_BLEND);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GlBackend::end_pass(gpu::Texture dest)
{
    glCopyImageSubData(impl->target, GL_TEXTURE_2D, 0, 0, 0, 0, impl->textures[dest], GL_TEXTURE_2D, 0, 0, 0, 0,
                       gpu::TARGET_W, gpu::TARGET_H, 1);
    impl->version[dest]++;
}

void GlBackend::read(gpu::Texture t, std::vector<uint8_t>& rgba)
{
    rgba.resize((size_t) gpu::TARGET_W * gpu::TARGET_H * 4);
    glBindTexture(GL_TEXTURE_2D, impl->textures[t]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
}

bool GlBackend::ok() const
{
    return glGetError() == GL_NO_ERROR;
}
