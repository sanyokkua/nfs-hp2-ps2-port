// SPDX-License-Identifier: MIT
// The headless build's renderer: draws nothing. With HP2_FRAMESUM=<file> it writes a line of checksums for every frame it is given, so that a
// change to the code that reads the game's lists can be held against what it made before (tools/frame_check.py).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "frame.h"
#include "window.h"
#include <unistd.h>
#include "sound_out.h"

namespace {

struct Sum {
    uint64_t h = 0xCBF29CE484222325ull;
    void bytes(const void *at, size_t n)
    {
        const uint8_t *p = (const uint8_t *)at;
        for (; n >= 8; p += 8, n -= 8) {
            uint64_t w;
            memcpy(&w, p, 8);
            h = (h ^ w) * 0x9E3779B97F4A7C15ull;
            h ^= h >> 32;
        }
        for (; n; p++, n--) h = (h ^ *p) * 0x100000001B3ull;
    }
    template <class T> void take(const T &v) { bytes(&v, sizeof v); }
    uint32_t end() const { return (uint32_t)(h ^ h >> 32); }
};

void take(Sum &s, const draw::Texture *t) { t ? s.bytes(t->name, strlen(t->name)) : s.take(0); }

std::vector<draw::Vertex> kept;             // the strips the game's thread wants kept
const draw::Vertex *vertices_of(const draw::Frame &f, uint32_t at) { return at < f.dyn_base ? &kept[at] : &f.vertices[at - f.dyn_base]; }

void write(FILE *out, draw::Frame &f)
{
    // the order of the draws follows the addresses of the game's heap, which are not the same in every run: each draw is summed alone
    uint64_t states = 0, mids = 0, strips = 0, sprites = 0, lights = 0;
    uint64_t faces = 0;                     // the cars' reflections, whose turn goes by a count that runs on from the menus
    Sum laid, textures;
    const auto half = [](uint64_t h) { return (uint32_t)(h ^ h >> 32); };
    static const double list_at = getenv("HP2_FRAMELIST") ? atof(getenv("HP2_FRAMELIST")) : -1;    // the draws of this moment's frame one by one
    const bool list = std::fabs(f.world_now - list_at) < 1e-4;
    for (const draw::Call &d : f.draws) {
        Sum state, mid, verts, light;
        state.bytes(d.clip, sizeof d.clip);
        state.take(d.count), state.take(d.depth_write), state.take(d.alpha_test), state.take(d.blend), state.take(d.blend_fix), state.take(d.scroll_s);
        state.take(d.scroll_t), state.take(d.tex_mode), state.take(d.rt), state.take(d.depth_test), state.take(d.snap_x), state.take(d.snap_y);
        state.bytes(d.view, sizeof d.view), state.take(d.tfx), state.take(d.lod_l), state.take(d.target), state.take(d.flags), state.take(d.light >= 0);
        take(state, d.tex);
        mid.take(d.has_mid), mid.take(d.mid_verts);
        if (d.has_mid) mid.bytes(d.clip_mid, sizeof d.clip_mid);
        if (d.mid_verts) mid.bytes(&f.vertices[d.mid_first], d.count * sizeof(draw::Vertex));
        for (uint32_t i = 0; d.indexed && i < d.ranges; i++) {
            const draw::Range &r = f.ranges.data()[d.first + i];
            verts.bytes(vertices_of(f, r.first), r.count * sizeof(draw::Vertex));
        }
        if (!d.indexed) verts.bytes(f.vertices.data() + d.first, d.count * sizeof(draw::Vertex));
        if (d.light >= 0) light.take(f.lights[d.light]);
        if (d.target >= 8) faces += state.h + mid.h * 3 + verts.h * 5 + light.h * 7;
        else states += state.h, mids += mid.h, (d.indexed ? strips : sprites) += verts.h, lights += light.h;
        if (list)
            fprintf(out, "  view %d %s %s blend %d flags %x mode %x count %u state %08x mid %08x verts %08x light %08x clip %.4f %.4f %.4f %.4f\n", d.target, d.indexed ? "strip" : "own",
                    d.tex ? d.tex->name : "-", d.blend, d.flags, d.tex_mode, d.count, half(state.h), half(mid.h), half(verts.h), half(light.h), d.clip[12], d.clip[13], d.clip[14], d.clip[15]);
    }
    for (const draw::Over &x : f.fx) {
        laid.take(x.kind), laid.bytes(x.rect, sizeof x.rect);
        if (x.kind == draw::OVER_FOG || x.kind == draw::OVER_FOCUS) laid.bytes(x.palette, sizeof x.palette), laid.take(x.darken);
        if (x.kind == draw::OVER_OCCLUSION) laid.bytes(x.m, sizeof x.m);
    }
    for (const draw::Caster &c : f.casters) laid.take(c.cell), laid.take(c.glass), laid.bytes(c.clip, sizeof c.clip);
    for (const draw::Shadow &w : f.shadows) {
        laid.take(w.kind), laid.take(w.target), laid.take(w.cell), laid.take(w.has_mid), laid.bytes(w.to, sizeof w.to), laid.bytes(w.view, sizeof w.view);
        if (w.has_mid) laid.bytes(w.to_mid, sizeof w.to_mid);
        laid.bytes(w.colour, sizeof w.colour), laid.take(w.base), laid.take(w.low), laid.take(w.high), laid.take(w.size), laid.bytes(w.box, sizeof w.box);
        laid.bytes(w.metres, sizeof w.metres), laid.take(w.soft), take(laid, w.tex);
    }
    laid.take(f.env_linear), laid.take(f.wide), laid.take(f.doubled), take(laid, f.road_specular), take(laid, f.env_override);
    laid.bytes(f.samples, sizeof f.samples), laid.bytes(f.back_samples, sizeof f.back_samples);
    for (const draw::Upload &u : f.uploads) take(textures, u.tex), textures.take(u.w), textures.take(u.h), textures.take(u.levels), textures.bytes(u.px.data(), u.px.size() * 4);
    fprintf(out, "%.5f %zu draws %08x between %08x strips %08x sprites %08x lights %08x laid %08x textures %08x faces %08x\n", f.world_now, f.draws.size(), half(states), half(mids),
            half(strips), half(sprites), half(lights), laid.end(), textures.end(), half(faces));
}

}  // namespace

std::atomic<uint32_t> picture_epoch{0};

bool picture_draw(draw::Frame &frame)
{
    static FILE *const out = getenv("HP2_FRAMESUM") ? fopen(getenv("HP2_FRAMESUM"), "w") : nullptr;
    kept.resize(frame.dyn_base);
    for (const draw::FreshRun &r : frame.fresh_runs) std::copy_n(&frame.fresh[r.src], r.count, &kept[r.dst]);
    if (out) write(out, frame), fflush(out);
    static uint64_t frames;
    if (++frames % 600 == 0) fprintf(stderr, "no picture: %llu frames, %zu draws in this one\n", (unsigned long long)frames, frame.draws.size());
    frame.uploads.clear();                  // the textures count as loaded and are never let go
    return true;
}
uint32_t picture_cache_vertices() { return 2 << 20; }
bool picture_limits(int &aa, int &aniso) { aa = 0, aniso = 16; return true; }
bool picture_depth(const draw::DepthRect &, uint32_t *) { return false; }
void picture_note_saved() {}
bool sound_device_open(SoundFill) { return false; }
void window_pixels(int &w, int &h) { w = 1280, h = 720; }
void window_quit() { _exit(0); }
