/***************************************************************************
    GPU renderer (Enhancements > GPU RENDERER): the arcade's video hardware
    drawn by a GPU instead of the software renderer (hwvideo/), pixel for
    pixel the same picture.

    The engine records each draw_layers (Video) as an Event: the layers'
    state at that moment (tile and text RAM, the road's lines worked out as
    hwroad does, each sprite's parameters as hwsprites decodes them). At the
    frame's end the frontend's Backend replays the events with the shaders
    (platform/xbox360/shaders/gpu_*.frag), in the software renderer's order:

      start    each line's road background colour, else last frame's pixel
      tiles    background layer, then foreground layer (priority 0 tiles)
      road     the road's foreground (2 roads, priority between them)
      sprites  each priority 8 sprite in list order, shadows included
      text     the text layer (priority 1 tiles)

    into an index picture: the palette index of each pixel, as the software
    renderer's 16-bit pixels hold it (red: bits 0-7, green: bits 8-11,
    blue: the shadow bit, 12). Like the software renderer's pixels it is
    kept from frame to frame, as lines the road doesn't fill show what was
    there. The last pass turns indices into colours through the palette
    (the shadow colours and the 2 player mode's second bank included).

    The Backend only creates textures, uploads, draws a quad with a program
    and resolves; what to draw, in what order, is here, so the tests run it
    on the PC (tests/test_gpu_parity.cpp, OpenGL) against the software
    renderer.

    See license.txt for more details.
***************************************************************************/

#pragma once

#include "stdint.hpp"

namespace gpu
{

// Every picture texture (index pictures, views, the screen) is this size, the target drawn into too; the
// largest picture (hi-res widescreen, 796x448) fits
const int TARGET_W = 1024;
const int TARGET_H = 512;

const int MAX_SPRITES = 128;
const int MAX_LINES   = 512;   // road lines texture rows (hi-res: 448 used)
const int LINE_FLOATS = 32;    // see Recorder::road_lines
const int MAX_EVENTS  = 4;     // draws recorded in one frame (the 2 player mode draws 2)
const int UNIFORMS    = 6;     // vec4s a program takes

enum Program
{
    PROG_START,   // road background and last frame's pixels
    PROG_TILES,   // a tile layer
    PROG_TEXT,    // the text layer
    PROG_ROAD,    // the road
    PROG_SPRITE,  // one sprite
    PROG_VIEW,    // a 2 player view, from the index picture
    PROG_RGB,     // indices to colours
    PROGRAMS
};

enum Texture
{
    // From the ROMs (Renderer::upload_static)
    TEX_SPRITE_PIX,   // R8   2048x1024 sprite pixels, one a texel: bank * 0x80000 + word * 8 + pixel
    TEX_SPRITE_END,   // R32F 512x1024 per sprite word, the words to its row's end: forward, then backward
    TEX_TILE_PIX,     // R8   1024x512 tile pixels: tile * 64 + row * 8 + column
    TEX_ROAD_PIX,     // R8   512x1024 the road's decoded pixels (rows 0-512, 512 the dummy row)
    TEX_PMAP,         // R8   32x32 the priority between the two roads: (map * 8 + pixel 0) row, pixel 1 column
    // Each event's (Backend::upload_event)
    TEX_TILE_RAM,     // R8   256x256 tile RAM bytes
    TEX_TEXT_RAM,     // R8   64x64 text RAM bytes
    TEX_LINES,        // R32F 32x512 the road's lines
    // Each frame's
    TEX_PALETTE,      // A8R8G8B8 128x128 the palette, as Render's rgb[] (0x00RRGGBB)
    // Pictures, TARGET_W x TARGET_H, A8R8G8B8, drawn into and resolved
    TEX_INDEX0,
    TEX_INDEX1,
    TEX_VIEW0,
    TEX_VIEW1,
    TEX_SCREEN,       // the colours, for the frontend's blit
    TEXTURES
};

enum Format { FORMAT_R8, FORMAT_R32F, FORMAT_ARGB };

enum Blend
{
    BLEND_NONE,   // the program's colour, every channel
    BLEND_LAYER   // colour = source + destination * source alpha, alpha kept: a shadow (0, 0, 1, 1) sets blue alone
};

struct TextureInfo { Format format; int width, height; };
const TextureInfo& texture_info(Texture t);

struct Draw
{
    Program program;
    int textures;
    Texture texture[4];   // sampler binding i
    float rect[4];        // pixels covered: x0, y0, x1, y1 (the quad goes a pixel past each side)
    float u[UNIFORMS][4]; // the program's uniform block
    Blend blend;
};

// A sprite as the GPU draws it: hwsprites::render's values for it
struct Sprite
{
    float u[5][4];
    float rect[4];
};

// One draw_layers: what the layers held then
struct Event
{
    bool enabled;                       // Video::enabled; else the picture is cleared to 0
    bool road_foreground;               // draw_layers' condition for the road's foreground
    int view;                           // -1 the screen; 0 or 1, a 2 player view drawn after
    uint8_t tile_ram[0x10000];
    uint8_t text_ram[0x1000];
    float lines[MAX_LINES * LINE_FLOATS];
    float tiles[2][3][4];               // background (page 1), foreground (page 0)
    float text[4];
    int sprites;
    Sprite sprite[MAX_SPRITES];
};

// What a frame shows
struct Frame
{
    int width, height;                  // the picture (the split picture in the 2 player mode)
    int src_width, src_height;          // the engine's screen (config.s16_width, s16_height)
    bool hires;
    bool split;
    bool stacked;
    int view_w, view_h;
    int events;
    Event event[MAX_EVENTS];
    const uint32_t* palette;            // 0x4000 entries
    uint32_t tiles_version;             // the tile ROM's, changed by hwtiles::patch_tiles and restore_tiles
};

// The frontend's GPU
class Backend
{
public:
    virtual ~Backend() {}
    // A texture's whole contents (formats as texture_info): R8 bytes, R32F floats, ARGB 0x00RRGGBB words
    virtual void upload(Texture t, const void* data) = 0;
    // An event's textures (TEX_TILE_RAM, TEX_TEXT_RAM, TEX_LINES), for the draws until the next call
    virtual void upload_event(int index, const Event& e) = 0;
    // Draws into the TARGET_W x TARGET_H target, then copies it into dest
    virtual void begin_pass() = 0;
    virtual void draw(const Draw& d) = 0;
    virtual void end_pass(Texture dest) = 0;
};

// The engine's side: Video records into the frame; once ready, the frontend draws it with a Renderer
class Recorder
{
public:
    Recorder();
    Frame frame;

    // The frontend's GPU, or none (then the software renderer draws, whatever the setting)
    void set_backend(Backend* b) { backend = b; }
    bool has_backend() const { return backend != nullptr; }
    bool active() const;

    // Video::draw_layers and its clear: an event for the current game's layers
    void record(bool enabled, int view);
    // Video::render_frame: the frame is complete (ready), for the frontend to draw; the next record starts the next
    void finish(int width, int height, bool split, bool stacked, int view_w, int view_h);
    bool ready;

    // The road's lines for the GPU (exposed for the tests): LINE_FLOATS a line,
    //   0 background colour or -1, 1 the line whose pixels show where it's -1, 2 the foreground: -1 none, else
    //   road_control & 3; 3 road 0's row (512 the dummy row), 4 its first position, 5 road 1's row, 6 its first
    //   position, 8-15 road 0's colours by pixel, 16-23 road 1's
    static void road_lines(float* lines);
    // The sprites drawn (render(8)'s), into e
    static void sprites(Event& e);

private:
    Backend* backend;
};

// Replays frames on a Backend (the frontend's, or the tests')
class Renderer
{
public:
    Renderer();
    // Textures from the ROMs and the palette, then every event, then the screen into TEX_SCREEN
    void render(Backend& b, const Frame& f);
    // Forget what's uploaded and drawn (a new Backend)
    void reset();

    // The current index picture, for the tests
    Texture index_texture() const { return current ? TEX_INDEX1 : TEX_INDEX0; }

    // The ROM tables (exposed for the tests)
    static void sprite_pixels(uint8_t* out);   // 2048 x 1024
    static void sprite_ends(float* out);       // 512 x 1024
    static void tile_pixels(uint8_t* out);     // 1024 x 512
    static void road_pixels(uint8_t* out);     // 512 x 1024
    static void priority_map(uint8_t* out);    // 32 x 32 (a tiled texture's smallest)

private:
    bool uploaded;
    uint32_t tiles_version;
    int current;            // the index picture last drawn
    int last_w, last_h;     // the engine's screen last drawn: a change starts from black
    bool last_split;        // the split picture's start, from black views (Video::start_split)
    void clear(Backend& b, Texture t);
    void draw_event(Backend& b, const Frame& f, const Event& e);
};

extern Recorder recorder;

}
