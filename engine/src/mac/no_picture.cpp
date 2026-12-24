// SPDX-License-Identifier: MIT
// The headless build's renderer: draws nothing. With HP2_FRAMESUM=<file> it writes a line of checksums for every frame it is given, so that a
// change to the code that reads the game's lists can be held against what it made before (tools/frame_check.py).
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "native.h"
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

void take(Sum &s, const NativeTexture *t) { t ? s.bytes(t->name, strlen(t->name)) : s.take(0); }

void write(FILE *out, NativeFrame &f)
{
    Sum state, mid, strips, sprites, lights, laid, textures;
    for (const NativeDraw &d : f.draws) {
        state.bytes(d.clip, sizeof d.clip);
        state.take(d.count), state.take(d.depth_write), state.take(d.alpha_test), state.take(d.blend), state.take(d.blend_fix), state.take(d.scroll_s);
        state.take(d.scroll_t), state.take(d.tex_mode), state.take(d.rt), state.take(d.depth_test), state.take(d.snap_x), state.take(d.snap_y);
        state.bytes(d.view, sizeof d.view), state.take(d.tfx), state.take(d.lod_l), state.take(d.target), state.take(d.flags), state.take(d.light);
        take(state, d.tex);
        mid.take(d.has_mid), mid.take(d.mid_verts);
        if (d.has_mid) mid.bytes(d.clip_mid, sizeof d.clip_mid);
        if (d.mid_verts) mid.bytes(&f.vertices[d.mid_first], d.count * sizeof(NativeVertex));
        if (!d.indexed) sprites.bytes(f.vertices.data() + d.first, d.count * sizeof(NativeVertex));
        for (uint32_t i = 0; d.indexed && i < d.ranges; i++) {
            const NativeRange &r = f.ranges.data()[d.first + i];
            strips.bytes(&f.vertices[r.first - f.dyn_base], r.count * sizeof(NativeVertex));
        }
    }
    for (const NativeLight &l : f.lights) lights.take(l);
    for (const NativeFx &x : f.fx) {
        laid.take(x.at), laid.take(x.kind), laid.bytes(x.rect, sizeof x.rect);
        if (x.kind == FX_FOG || x.kind == FX_DOF) laid.bytes(x.palette, sizeof x.palette), laid.take(x.darken);
        if (x.kind == FX_AO) laid.bytes(x.m, sizeof x.m);
    }
    for (const NativeShadowCaster &c : f.casters) laid.take(c.draw), laid.take(c.cell), laid.take(c.glass), laid.bytes(c.clip, sizeof c.clip);
    for (const NativeShadow &w : f.shadows) {
        laid.take(w.kind), laid.take(w.target), laid.take(w.cell), laid.take(w.has_mid), laid.bytes(w.to, sizeof w.to), laid.bytes(w.view, sizeof w.view);
        if (w.has_mid) laid.bytes(w.to_mid, sizeof w.to_mid);
        laid.bytes(w.colour, sizeof w.colour), laid.take(w.base), laid.take(w.low), laid.take(w.high), laid.take(w.size), laid.bytes(w.box, sizeof w.box);
        laid.bytes(w.metres, sizeof w.metres), laid.take(w.soft), take(laid, w.tex);
    }
    laid.take(f.rvm_shadow_at), laid.take(f.env_linear), laid.take(f.wide), laid.take(f.doubled), take(laid, f.road_specular), take(laid, f.env_override);
    laid.bytes(f.samples, sizeof f.samples), laid.bytes(f.back_samples, sizeof f.back_samples);
    for (const NativeTexUpload &u : f.uploads) take(textures, u.tex), textures.take(u.w), textures.take(u.h), textures.take(u.levels), textures.bytes(u.px.data(), u.px.size() * 4);
    fprintf(out, "%.5f %zu draws %08x between %08x strips %08x sprites %08x lights %08x laid %08x textures %08x\n", f.world_now, f.draws.size(), state.end(), mid.end(),
            strips.end(), sprites.end(), lights.end(), laid.end(), textures.end());
}

}  // namespace

NativeLimit g_native_limits[NL_COUNT];
std::atomic<uint32_t> g_native_epoch{0};

bool native_vk_draw(NativeFrame &frame)
{
    static FILE *const out = getenv("HP2_FRAMESUM") ? fopen(getenv("HP2_FRAMESUM"), "w") : nullptr;
    if (out) write(out, frame), fflush(out);
    static uint64_t frames;
    if (++frames % 600 == 0) fprintf(stderr, "no picture: %llu frames, %zu draws in this one\n", (unsigned long long)frames, frame.draws.size());
    frame.uploads.clear();                  // the textures count as loaded and are never let go
    return true;
}
uint32_t native_vk_cache_vertices() { return 0; }
bool native_vk_limits(int &aa, int &aniso) { aa = 0, aniso = 16; return true; }
bool native_vk_depth(const NativeDepthRect &, uint32_t *) { return false; }
void native_notice_saved() {}
bool sound_device_open(SoundFill) { return false; }
