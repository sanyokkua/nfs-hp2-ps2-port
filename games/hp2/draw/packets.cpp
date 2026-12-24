// SPDX-License-Identifier: MIT
// The GIF packets of the lists: the 2D, the sun, sparks, the game's own particles. Their vertices are places on the target.
// Facts: docs/clean-room/P5b-display-lists.md, 5.
#include "gif.h"
#include "lists.h"

namespace lists {
draw::Call flat_call()
{
    float x, y;
    now.target.corner(now.mode, x, y);
    const float w = (float)now.target.width(), h = (float)now.target.height();
    draw::Call d = new_call();
    const float clip[16] = {2 / w, 0, 0, 0, 0, 2 / h, 0, 0, 0, 0, now.target.depth_scale(), 0, -1 - 2 * x / w, -1 - 2 * y / h, 0, 1};
    memcpy(d.clip, clip, sizeof clip);
    d.first = (u32)frame.vertices.size();
    return d;
}

namespace {
class Drawing {
    enum Shape { TRIANGLES = 3, STRIP = 4, FAN = 5, SPRITE = 6 };
    enum : u32 { SMOOTH = 8, TEXTURED = 16, BLENDS = 64 };
    const u32 texture = now.texture;
    u32 prim = 0, blend_bits = texture ? LB(texture + 0x76) : 0, blend_fixed = texture ? LB(texture + 0x77) : 0x80;
    float wide = 1, high = 1, texel_s = 0, texel_t = 0;     // 1.0 of the texture, in 1.0 of what the renderer has
    draw::Vertex next = {0, 0, 0, 0x80, 0x80, 0x80, 0x80, 0, 0, 0, 0, 0, 0, 1}, held[2];
    int holds = 0;
    bool new_state = true;

    void triangle(draw::Vertex a, draw::Vertex b, const draw::Vertex &c)
    {
        if (new_state) {
            new_state = false;
            if (!(prim & TEXTURED)) now.texture = 0;
            draw::Call d = flat_call();
            now.texture = texture;
            d.blend = draw::OPAQUE, d.blend_fix = -1;
            if (prim & BLENDS) set_blend(d, blend_bits, blend_fixed);
            frame.draws.push_back(d);
        }
        if (!(prim & SMOOTH)) memcpy(&a.r, &c.r, 4), memcpy(&b.r, &c.r, 4);
        frame.vertices.insert(frame.vertices.end(), {a, b, c});
        frame.draws.back().count += 3;
    }
    void sprite(draw::Vertex a, draw::Vertex b)
    {
        // the GS fills a sprite's pixels by their corners, a triangle's by their middles
        a.x += 0.5f, a.y += 0.5f, b.x += 0.5f, b.y += 0.5f;
        a.z = b.z, a.w = b.w = 1;
        memcpy(&a.r, &b.r, 4);
        draw::Vertex across = a, below = a;
        across.x = b.x, across.s = b.s, below.y = b.y, below.t = b.t;
        triangle(a, across, below), triangle(below, across, b);
    }

public:
    Drawing()
    {
        if (!texture) return;
        next.k = level_of(LH(texture + 0x72));
        const float w = (float)(1 << LB(texture + 0x48)), h = (float)(1 << LB(texture + 0x49));
        const Target of = texture == mirror_texture() ? mirror_target() : texture == previous_texture() ? previous_target() : Target{0};
        if (of) wide = w / (float)of.width(), high = h / (float)of.height();
        texel_s = wide / w / 16, texel_t = high / h / 16;
    }
    void primitive(u32 p) { new_state |= p != prim, prim = p, holds = 0; }
    void blend(u32 bits, u32 fixed) { new_state |= bits != blend_bits || fixed != blend_fixed, blend_bits = bits, blend_fixed = fixed; }
    void colour(u8 r, u8 g, u8 b, u8 a) { next.r = r, next.g = g, next.b = b, next.a = a; }
    void place_in_texture(float s, float t, float q)
    {
        if (q == 0) q = 1;
        next.s = s / q * wide, next.t = t / q * high, next.w = 1 / q;
    }
    void texel(u32 u, u32 v) { next.s = (float)u * texel_s, next.t = (float)v * texel_t; }
    void vertex(u32 x, u32 y, u32 z)
    {
        next.x = (float)x / 16, next.y = (float)y / 16, next.z = (float)z / 16777216;
        const u32 shape = prim & 7;
        if (shape < TRIANGLES || shape > SPRITE) return;
        const int needs = shape == SPRITE ? 1 : 2;
        if (holds < needs) {
            held[holds++] = next;
            return;
        }
        if (shape == SPRITE) sprite(held[0], next), holds = 0;
        else {
            triangle(held[0], held[1], next);
            if (shape == TRIANGLES) holds = 0;
            else if (shape == STRIP) held[0] = held[1];
            held[1] = next;
        }
    }
};
}   // namespace

void add_packet(u32 data, u32 quads)
{
    constexpr u32 MIRROR = 7;
    if (now.target.id() == MIRROR && named(now.texture, "XETT_GRAVEL")) return;     // stones the wheels throw: seen in a mirror they fly backwards
    const u32 first_vertex = (u32)frame.vertices.size();
    const size_t first_draw = frame.draws.size();
    Drawing drawing;
    gif::Reader<Drawing>(drawing).read(host(data), quads);
    if (first_draw == frame.draws.size()) return;
    clean_edges(first_vertex);
    if (frame.wide) {
        float x, y;
        now.target.corner(now.mode, x, y);
        narrow(first_vertex, data, x);
    }
    if (halves)
        for (size_t i = first_draw; i < frame.draws.size(); i++)
            if (!halve_sprites(frame.draws[i], data)) halve_packet(frame.draws[i]);
}
}   // namespace lists
