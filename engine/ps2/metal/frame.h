// SPDX-License-Identifier: MIT
// A frame of the game as the renderer gets it: what to draw, in order, with nothing of the game's memory in it. The game's thread makes it
// (games/<id>/draw), the renderer's draws it (picture.mm). Places are GS pixels, colours have the GS's bytes (128 is one).
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace draw {

struct Vertex {
    float x, y, z;
    uint8_t r, g, b, a;
    float s, t;
    int8_t nx, ny, nz;                      // 127 is one
    int8_t k;                               // TEX1's K, sixteenths of a level
    float w;                                // 2D: 1 / Q, as the race's map lies in perspective. A soft sprite: its radius in metres
};

struct Texture {
    int w = 0, h = 0;                       // the GS's, powers of two: what 1.0 means
    int image_w = 0, image_h = 0;           // the picture in its corner
    int levels = 1;
    std::vector<uint8_t> font_alpha;        // a font's: to look for the edges of its letters
    uint64_t sum = 0;                       // of what it was made of
    uint32_t frame = 0;                     // last asked for in
    bool repeat_s = false, repeat_t = false, mag_linear = true, min_linear = true, mip_linear = false;
    bool loaded = false;                    // given to the renderer, which has not let go of it since
    void *vk = nullptr;                     // the renderer's own
    char name[28] = {};
};
extern std::mutex textures_mutex;           // guards `frame` and `loaded`

struct Upload {                             // a texture's pixels on their way to the renderer
    Texture *tex = nullptr;
    std::vector<uint32_t> px;               // the levels one after another
    int w = 0, h = 0, levels = 1;
    bool repeat_s = false, repeat_t = false, mag_linear = true, min_linear = true, mip_linear = false;
};

enum Blend {
    OPAQUE,
    BLEND_ALPHA,                            // over what is there, by the source's alpha
    BLEND_ADD,
    BLEND_SUBTRACT,
    BLEND_ADD_BY_TARGET,                    // added, by the target's alpha
    BLEND_OVER_BY_TARGET,                   // over, by the target's alpha
    BLEND_KEEP,                             // the colour stays, the alpha is written
    BLEND_COUNT
};
enum { PICTURE_MIRROR = 7, PICTURE_PREVIOUS = 100 };     // a draw that reads a picture of the renderer's: the mirror's, the last frame's

// Call::flags: the low half is the game's vertex program's, the high half ours
enum : uint32_t { LIT = 0x80, ROAD = 0x40, SPHERE_MAP = 0x100, GLOSS_MAP = 4, SOFT_SPRITE = 0x40000 };

struct Call {                               // triangles with one state
    float clip[16];                         // columns
    uint32_t first, count;                  // a strip's: first of Frame::ranges, and the vertices in all; else into Frame::vertices
    uint32_t ranges = 0;
    bool indexed = false;                   // it is a strip's
    bool depth_write = false, depth_test = true, alpha_test = false;
    uint8_t blend = OPAQUE;
    float blend_fix = -1;                   // ALPHA's FIX over 128, or -1: by an alpha
    float scroll_s = 0, scroll_t = 0;
    Texture *tex = nullptr;
    uint16_t tex_mode = 0;                  // its sampling when the draw was read (texture_mode)
    bool tex_min_linear = false;
    int rt = -1;                            // PICTURE_*
    float snap_x = 0, snap_y = 0;           // half the target for what the vertex program transforms, else 0
    float view[4] = {0, 0, 512, 448};       // the target in the picture: x, y, w, h
    uint8_t tfx = 0, lod_l = 0;             // TEX0's TFX, TEX1's L
    uint8_t target = 0;                     // 0, 3 the 2D; 1, 2 the players; 7 the mirror; 8 to 13 the reflections
    uint32_t flags = 0;
    int light = -1;                         // of Frame::lights
    // the picture halfway from the frame before
    bool has_mid = false, mid_verts = false;
    float clip_mid[16];
    uint32_t mid_first = 0;                 // with mid_verts: its vertices, as many
};

struct Range { uint32_t first, count; };    // of the renderer's buffer: the kept vertices, then this frame's from Frame::dyn_base
struct FreshRun { uint32_t dst, src, count; };  // Frame::fresh[src ...] is to be kept from dst on

struct Light { float q[22][4]; };           // the game's light context (18) and material (4), or a soft sprite's numbers

enum OverKind { OVER_FOG, OVER_GREY, OVER_FOCUS, OVER_SHADOWS, OVER_OCCLUSION };
struct Over {                               // laid over a view between two draws
    uint32_t at = 0;                        // after so many draws
    uint8_t kind = 0, target = 0;
    bool darken = false;                    // the fog's second way
    float rect[4] = {};
    uint32_t palette[256] = {};             // by the depth's upper 16 bits
    float m[16] = {};                       // occlusion: the picture's point to the world, the camera at 0
};

struct Caster {                             // a car's draw again, as the sun sees it
    uint32_t draw;
    uint16_t cell, glass;
    float clip[16];
};
struct Shadow {
    uint8_t kind;                           // 0 the dark patch under a car; 1 its outline from the sun
    uint8_t target;
    uint16_t cell;
    bool has_mid;
    float to[16], to_mid[16];               // the picture's point to the shadow's own space
    float view[4], colour[4];
    float base, low, high;                  // 0: the ground's height and what is still on it. 1: the softness at least, and more of it by the height
    float size;                             // the car's length over the view's width
    Texture *tex;
    float box[4];                           // where on the picture it can be, -1 to 1
    float metres[2];                        // 0: the patch's sides
    float soft;                             // 1: the softness at most
};

struct DepthRect { int x, y, w, h; };

struct Frame {
    std::vector<Vertex> vertices;           // this frame's own
    std::vector<Range> ranges;
    std::vector<Vertex> fresh;              // to be kept by the renderer
    std::vector<FreshRun> fresh_runs;
    uint32_t dyn_base = 0;                  // the size of the kept part, as the ranges were made
    uint32_t epoch = 0;                     // which kept part this frame was made for (picture_epoch)
    uint32_t cache_short = 0;               // it had no room for so many: it should grow
    std::vector<Upload> uploads;
    std::vector<Call> draws;
    std::vector<Light> lights;
    std::vector<Over> fx;
    std::vector<Caster> casters;
    std::vector<Shadow> shadows;
    std::vector<DepthRect> depth_rects;     // the depth the game will ask for
    uint32_t rvm_shadow_at = ~0u;           // the mirror's shadows come before this draw
    uint8_t shadow_level = 0;
    uint32_t number = 0;
    float world_was = 0, world_now = 0;     // the race's clock in the frame before and now, seconds
    Texture *road_specular = nullptr, *env_override = nullptr;     // the road's shine; the cars' surroundings in the menus
    bool env_covers = false;                // chrome: the surroundings in place of a glossy strip's own colour, not added to it
    uint16_t road_mode = 0, env_mode = 0;
    bool env_linear = true;
    uint8_t samples[6 * 49 * 28], back_samples[4 * 49 * 28];        // the grids that bend the six reflections into one
    bool wide = false;                      // fills a wide picture; else 4:3 in its middle
    bool doubled = false;                   // more pictures than frames: `pictures` a second are asked for
    int pictures = 0;
    bool mid_views = false;                 // and the mirror and the reflections in each
    bool dumping = false;                   // tests: its picture is to be saved
    float trace[30] = {};                   // tools/motion_report.py: clock, step, the first car's place and speed, the view
};
}   // namespace draw

// ---- the renderer ----
bool picture_draw(draw::Frame &frame);      // drawn and shown; takes its uploads
extern std::atomic<uint32_t> picture_epoch; // counts up when the kept vertices are lost
uint32_t picture_cache_vertices();          // the room for kept vertices, 0: none yet
bool picture_depth(const draw::DepthRect &r, uint32_t *out);    // the last frame's, as the GS's words
bool picture_limits(int &samples, int &anisotropy);
int picture_screen_hz();                    // 0: not known
void picture_note_saved();                  // "SAVED" over the picture for a moment

// ---- what it asks the game ----
float picture_narrow();                     // 4:3 over the shape of a wide picture, 1 at most; any thread
