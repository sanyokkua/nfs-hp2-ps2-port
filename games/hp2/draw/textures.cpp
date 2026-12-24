// SPDX-License-Identifier: MIT
// The game's textures (TextureInfo) as RGBA with the GS's bytes: alpha 0x80 is one, the shaders do the GS's sums on them.
// Facts: docs/clean-room/P5b-display-lists.md, 1.
#include <algorithm>
#include <chrono>
#include <cstring>
#include <unordered_map>

#include "button_icons.h"
#include "gs_layout.h"
#include "native.h"
#include "ps2.h"

std::mutex g_native_tex_mutex;

namespace {

struct Info {                               // what is read of a TextureInfo
    u32 at;
    const char *name() const { return (const char *)host(at + 8); }
    int width() const { return LH(at + 0x24); }
    int height() const { return LH(at + 0x26); }
    int depth() const { return LB(at + 0x28); }
    int full_width() const { return 1 << (LB(at + 0x48) & 15); }        // what 1.0 of a texture's coordinate means
    int full_height() const { return 1 << (LB(at + 0x49) & 15); }
    u32 tiling() const { return LB(at + 0x4C); }
    bool swizzled(int level) const { return LB(at + 0x55 + level * 4) == 1; }
    int more_levels() const { return (s8)LB(at + 0x6E); }
    bool smooth() const { return LB(at + 0x6F); }
    u32 smaller() const { return LB(at + 0x70); }                       // the GS's MMIN
    u32 image() const { return LW(at + 0x90); }
    u32 palette() const { return LW(at + 0x94); }
};

std::vector<NativeTexUpload> s_decoded;
double s_time;
u32 s_count;

inline u64 stir(u64 h, u64 w)
{
    h = (h ^ w) * 0x9E3779B97F4A7C15ull;
    return h ^ h >> 32;
}
// Textures change in place now and then. All of a small one is summed, of a large one some 512 places; their distance is odd, as one that
// divides the width would look at a single column.
u64 sum_of(const u8 *p, size_t bytes, bool whole)
{
    const size_t words = bytes / 8, step = whole || words <= 512 ? 1 : words / 512 | 1;
    u64 h = bytes;
    for (size_t i = 0; i < words; i += step) {
        u64 w;
        memcpy(&w, p + i * 8, 8);
        h = stir(h, w);
    }
    return h;
}

struct Side { int image, full; };           // of a level: the picture, and the power of two it lies in the corner of
Side at_level(int image, int full, int level) { return {std::max(image >> level, 1), std::max(full >> level, 1)}; }

void decode(u32 *out, Side w, Side h, const u8 *from, const u32 *palette, int depth, bool swizzled)
{
    const u32 bytes = (u32)(w.image * h.image * depth / 8);
    for (int y = 0; y < h.image; y++) {
        u32 *row = out + (size_t)y * w.full;
        if (depth == 32) memcpy(row, from + (size_t)y * w.image * 4, (size_t)w.image * 4);
        else
            for (u32 x = 0; x < (u32)w.image; x++) {
                const u32 plain = (u32)(y * w.image) + x;
                u32 at, index;
                if (depth == 8) {
                    at = swizzled ? gs::byte_sent_as_32(w.image, x, y) : plain;
                    index = at < bytes ? gs::palette_place(from[at]) : 0;
                } else {
                    at = swizzled ? gs::nibble_sent_as_32(w.image, x, y) : plain;
                    index = at / 2 < bytes ? from[at / 2] >> at % 2 * 4 & 15 : 0;
                }
                row[x] = palette[index];
            }
        std::fill(row + w.image, row + w.full, row[w.image - 1]);       // past the picture only the filter at its edge looks
    }
    for (int y = h.image; y < h.full; y++) memcpy(out + (size_t)y * w.full, out + (size_t)(h.image - 1) * w.full, (size_t)w.full * 4);
}

bool begins(const char *name, const char *with) { return !strncmp(name, with, strlen(with)); }
// The track's map in a race is shown several times larger than it is, and the game asks for its nearest pixels: squares. Smooth here.
bool track_map(const char *name) { return begins(name, "TRACK") && strlen(name) >= 11 && !strcmp(name + 7, "_MAP"); }

NativeTexture *look(const Info &t, u32 frame)
{
    static std::unordered_map<u64, NativeTexture> all;
    const int depth = t.depth(), w = t.width(), h = t.height();
    const bool has_palette = depth == 4 || depth == 8;
    if (!t.image() || !(depth == 32 || (has_palette && t.palette())) || !w || !h || w > 2048 || h > 2048) return nullptr;
    NativeTexture &tex = all[(u64)t.image() << 32 | (has_palette ? t.palette() : 0)];
    if (tex.frame == frame && tex.w) return &tex;
    bool on_gpu;
    {
        std::lock_guard<std::mutex> hold(g_native_tex_mutex);           // the renderer lets a texture go by this frame number
        tex.frame = frame;
        on_gpu = tex.loaded;
    }
    const char *const name = t.name();
    const u8 *const image = host(t.image());
    const u32 *const palette = has_palette ? (const u32 *)host(t.palette()) : nullptr;
    const bool replay_bar = !strcmp(name, "REPLAYBOTTOM_NEW");
    u64 sum = sum_of(image, (size_t)w * h * depth / 8, begins(name, "MOVIE_"));
    if (palette) sum = stir(sum, sum_of((const u8 *)palette, depth == 8 ? 1024 : 64, true));
    if (replay_bar || !strcmp(name, "BUTTONSOUT")) sum = stir(sum, button_icons_version());

    const u32 smaller = t.smaller();
    tex.repeat_s = t.tiling() & 1, tex.repeat_t = t.tiling() & 2;
    tex.mag_linear = t.smooth(), tex.min_linear = smaller == 1 || smaller == 4 || smaller == 5, tex.mip_linear = smaller == 3 || smaller == 5;
    if (track_map(name)) tex.mag_linear = tex.min_linear = true;
    if (on_gpu && tex.sum == sum && tex.image_w == w && tex.image_h == h) return &tex;

    const auto start = std::chrono::steady_clock::now();
    const int fw = t.full_width(), fh = t.full_height();
    if (fw < w || fh < h) return nullptr;
    tex.sum = sum;
    tex.image_w = w, tex.image_h = h, tex.w = fw, tex.h = fh;
    const int most = 32 - __builtin_clz((u32)std::max(fw, fh));
    tex.levels = smaller >= 2 ? std::clamp(1 + t.more_levels(), 1, most) : 1;
    snprintf(tex.name, sizeof tex.name, "%s", name);

    NativeTexUpload up;
    size_t size = 0;
    for (int l = 0; l < tex.levels; l++) size += (size_t)at_level(w, fw, l).full * at_level(h, fh, l).full;
    up.px.resize(size);
    u32 *out = up.px.data();
    const u8 *from = image;
    for (int l = 0; l < tex.levels; l++) {
        const Side lw = at_level(w, fw, l), lh = at_level(h, fh, l);
        decode(out, lw, lh, from, palette, depth, t.swizzled(l));
        out += (size_t)lw.full * lh.full, from += (size_t)lw.image * lh.image * depth / 8;
    }
    if (replay_bar && w == 640 && h >= 62) replay_bar_icons(up.px.data(), fw);
    if (begins(name, "FONT_")) {
        tex.font_alpha.resize((size_t)fw * fh);
        for (size_t i = 0; i < tex.font_alpha.size(); i++) tex.font_alpha[i] = (u8)(up.px[i] >> 24);
    }
    up.tex = &tex, up.w = fw, up.h = fh, up.levels = tex.levels;
    up.repeat_s = tex.repeat_s, up.repeat_t = tex.repeat_t, up.mag_linear = tex.mag_linear, up.min_linear = tex.min_linear, up.mip_linear = tex.mip_linear;
    s_decoded.push_back(std::move(up));
    {
        std::lock_guard<std::mutex> hold(g_native_tex_mutex);
        tex.loaded = true;
    }
    s_time += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), s_count++;
    return &tex;
}

}   // namespace

NativeTexture *native_texture(u32 info, u32 frame)
{
    if (!info) return nullptr;
    // every draw asks, mostly for a texture this frame has looked at already
    struct Last {
        u32 info, image, palette, frame;
        NativeTexture *tex;
    };
    static Last last[1024];
    const Info t{info};
    Last &l = last[info >> 4 & 1023];
    if (l.tex && l.info == info && l.frame == frame && l.image == t.image() && l.palette == t.palette()) return l.tex;
    NativeTexture *const tex = look(t, frame);
    l = {info, t.image(), t.palette(), frame, tex};
    return tex;
}

void native_texture_take_uploads(std::vector<NativeTexUpload> &out)
{
    std::move(s_decoded.begin(), s_decoded.end(), std::back_inserter(out));
    s_decoded.clear();
}
void native_texture_take_time(double &ms, u32 &decoded)
{
    ms = s_time, decoded = s_count;
    s_time = 0, s_count = 0;
}
u16 native_tex_mode(const NativeTexture &t)
{
    return (u16)(t.repeat_s | t.repeat_t << 1 | t.mag_linear << 2 | t.min_linear << 3 | t.mip_linear << 4 | (t.levels - 1) << 8);
}
