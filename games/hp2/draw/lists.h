// SPDX-License-Identifier: MIT
// From the game's draw lists to the frame (engine/ps2/metal/frame.h). Everything here runs on the game's thread, inside its hooks.
// Facts: docs/clean-room/P5b-display-lists.md.
//   lists.cpp      the lists' nodes, a draw's state, the end of a frame
//   strips.cpp     the strips of the models and which of them the renderer keeps
//   packets.cpp    the GIF packets: the 2D, the sun, the game's own particles
//   flat.cpp       the 2D on a wide picture
//   between.cpp    the picture halfway between two frames
//   particles.cpp  the particles
//   shadows.cpp    the cars' shadows from the sun, the ambient occlusion
//   views.cpp      how far and how finely the game draws, and the memory that takes
#pragma once
#include <array>
#include <cstring>

#include "frame.h"
#include "game.h"
#include "ps2.h"

namespace lists {
extern draw::Frame frame;                   // being made
extern u32 frame_number;

template <class T> inline T read(u32 at)
{
    T v;
    memcpy(&v, host(at), sizeof v);
    return v;
}

// ---- matrices: columns, as the game has them ----
using Matrix = std::array<float, 16>;
using Precise = std::array<double, 16>;

template <class T, class A, class B> std::array<T, 16> product(const A &a, const B &b)
{
    std::array<T, 16> out;
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) out[c * 4 + r] = (T)a[r] * b[c * 4] + (T)a[4 + r] * b[c * 4 + 1] + (T)a[8 + r] * b[c * 4 + 2] + (T)a[12 + r] * b[c * 4 + 3];
    return out;
}
inline Precise product(const Precise &a, const Precise &b) { return product<double>(a, b); }
template <class T, class M> std::array<T, 4> through(const M &m, T x, T y, T z)
{
    std::array<T, 4> out;
    for (int r = 0; r < 4; r++) out[r] = m[r] * x + m[4 + r] * y + m[8 + r] * z + m[12 + r];
    return out;
}
bool inverse(const Precise &m, Precise &out);
template <class M> Matrix rounded(const M &m)
{
    Matrix out;
    for (int i = 0; i < 16; i++) out[i] = (float)m[i];
    return out;
}
inline Precise halfway(const Precise &a, const Precise &b)
{
    Precise out;
    for (int i = 0; i < 16; i++) out[i] = 0.5 * (a[i] + b[i]);
    return out;
}
constexpr Precise IDENTITY = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// ---- the game's things ----
struct Target {                             // eRenderTarget
    u32 at;
    explicit operator bool() const { return at; }
    u32 id() const { return LW(at); }
    int left() const { return (s32)LW(at + 0x14); }
    int top() const { return (s32)LW(at + 0x18); }
    int width() const { return (s32)LW(at + 0x1C); }
    int height() const { return (s32)LW(at + 0x20); }
    bool tests_depth() const { return LW(at + 0x44) != 1; }
    float depth_scale() const;              // to the whole range where the Z buffer has 16 bits
    void corner(u32 mode, float &x, float &y) const;    // where a packet's (0, 0) of the target is
    bool is_drawn() const { return at && (id() <= 4 || (id() >= 6 && id() <= 13)); }
    bool is_flat_layer() const { return id() == 0 || id() == 3; }
    void rectangle(float (&out)[4]) const { out[0] = (float)left(), out[1] = (float)top(), out[2] = (float)width(), out[3] = (float)height(); }
};
struct Pack {                               // the matrices of a view
    float world[16], scale[4], offset[4];
};
// a point (of a model, or without one of the world) to the renderer's clip space
template <class T> std::array<T, 16> to_clip(const Pack &pack, const float *model, Target target)
{
    std::array<T, 16> m, out;
    if (model) m = product<T>(pack.world, *(const Matrix *)model);
    else std::copy(pack.world, pack.world + 16, m.begin());
    const T half_w = (T)(target.width() / 2), half_h = (T)(target.height() / 2), depth = target.depth_scale();
    for (int c = 0; c < 16; c += 4) {
        const T w = m[c + 3], q = pack.scale[3] * w + pack.offset[3] * w;
        out[c] = pack.scale[0] * m[c] / half_w;
        out[c + 1] = pack.scale[1] * m[c + 1] / half_h;
        out[c + 2] = (pack.scale[2] * m[c + 2] + pack.offset[2] * w - 2 * q) / 64 * depth;     // Z / W lies in [2, 4): its bits are the GS's Z
        out[c + 3] = q;
    }
    return out;
}

// ---- where the reader is ----
struct Car;                                 // between.cpp: one of the cars this frame draws
struct Now {
    Target target{0};
    u32 mode, pack_at, model_at, texture, light_context, light_material;
    const Car *car;                         // the node is of this car's
    bool polygons;                          // the node's strips were made this frame (type 5)
};
extern Now now;
const Pack &pack_now();                     // of now.pack_at and now.model_at, read once
const float *model_now();

draw::Call new_call();                      // with the state of the target, the mode and the texture
void set_blend(draw::Call &d, u32 bits, u32 fixed);
s8 level_of(u32 k);                         // TEX1's K as a vertex has it
u32 mirror_texture();                       // the TextureInfo and the target of pictures the renderer has
Target mirror_target();
u32 previous_texture();
Target previous_target();
bool named(u32 texture, const char *beginning);
draw::Over &lay_over(int kind, Target target);
void next_call_is_new();                    // the strip to come starts a draw of its own

// ---- textures.cpp ----
draw::Texture *texture_of(u32 texture_info);
u16 texture_mode(const draw::Texture &t);
void take_uploads(std::vector<draw::Upload> &out);

// ---- strips.cpp ----
struct Strip {                              // unpacked
    u32 count;
    draw::Vertex vertex[30];
    bool draws[30];                         // a vertex that ends a triangle
};
bool read_strip(u32 data, u32 quads, Strip &out);
void add_strip(u32 data, u32 quads, draw::Call &to);
void strips_begin_frame();                  // after the frame before was handed over

// ---- packets.cpp ----
draw::Call flat_call();                     // a draw of places on the target
void add_packet(u32 data, u32 quads);

// ---- flat.cpp ----
void clean_edges(u32 first_vertex);         // of a letter, of the mirror's frame
void narrow(u32 first_vertex, u32 packet, float left);
void flat_end();
void flat_begin_frame();

// ---- between.cpp ----
extern bool halves;                         // this frame gets pictures halfway
struct ViewPair { Pack before, now; };
const ViewPair *view_pair(Target target);   // of the pack a target's strips were last drawn with; null: not both frames have it, or a cut
void note_pack();                           // a draw of strips begins: its pack
const Pack *first_pack(u32 target_id);      // of this frame, null: nothing drawn there yet
const Pack *last_pack(u32 target_id, Target &target);
void halve_strip(draw::Call &d, u32 strip);
void halve_packet(draw::Call &d);
const Car *car_of(u32 node);
bool draws_cars();
struct CarStep { bool known; Matrix back; };        // a place now to the place a frame before
class CarRender {                           // around the game's own rendering of a car for a view: what it adds to the lists is the car's
    Ctx &c;
    u32 info, from;
    Matrix place;
public:
    explicit CarRender(Ctx &c);
    ~CarRender();
};
const CarStep &step_of(const Car &car);
const CarStep *step_of_car(u32 car);        // by the game's Car
int shadow_of(const Car &car);
void between_end();
void between_begin_frame();

// ---- particles.cpp ----
bool add_sprites(u32 packet);               // the packet stands for sprites made here
bool halve_sprites(draw::Call &d, u32 packet);      // or the game made it of particles
void particles_begin_frame();

// ---- shadows.cpp ----
int shadows_level();
int shadow_car(u32 info, const Matrix &place, const CarStep &step);
void cast(const draw::Call &d);             // the call just added is of a car
bool replaces_shadow(u32 node);             // the game's polygons for a shadow
void shadows_end();
void occlusion_end();
void shadows_begin_frame();

// ---- views.cpp ----
void views_begin_frame();
}   // namespace lists

// The race's picture: its shape, and what is narrowed by it
int picture_aspect();                       // width over height * 10000, 0: 4:3; the same all through a frame
void frame_wait();                          // until the renderer has no frame in hand
void frame_save_next();                     // tests: the next frame's picture is saved
