// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sanyokkua and contributors
//
// A frame of the game's drawn with Metal and shown (docs/clean-room/P5a-picture.md). On the renderer's thread but for the few functions
// marked. Up to two pictures are with the GPU at once; what changes from picture to picture lies in a slot of its own, and all of it is
// written straight into memory the GPU reads.
#import "pipelines.h"
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../../src/mac/fps_meter.h"
#include "../ps2.h"
#include "hw.h"
#include "native.h"
#include "host_mac.h"
#include "overlay.h"
#include "picture.h"
#include "settings.h"
#include "texts.h"

std::atomic<uint32_t> g_native_epoch{0};
NativeLimit g_native_limits[NL_COUNT];

namespace {
using picture::Rect;
using picture::Size;
using Clock = std::chrono::steady_clock;
double seconds() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }
const bool g_log = getenv("HP2_NATIVELOG") != nullptr;

// ---- shared with picture.metal ----
struct Draw {
    float clip[16];
    float scroll[2], snap[2];
    float factor, lod_scale;
    int light;
    uint32_t sampling;
    int mid;
    float when;
    float spare[2];
};
struct Cover {
    float to[16];
    float rect[4], colour[4], view[4];
    float size[2], origin[2], scale[2];
    float low, high, texel, level;
    int row, mode;
};
struct Finish {
    float box[4], from[4];
    float size[2];
    float brightness, contrast, gamma, frame, grain, spare;
};
struct Box {
    float at[4], colour[4];
};
static_assert(sizeof(Draw) == 112 && sizeof(Cover) == 160 && sizeof(Finish) == 64 && sizeof(NativeVertex) == 32 && sizeof(NativeLight) == 352, "as picture.metal has them");

constexpr int PICTURES = 2;                             // with the GPU at once: one being drawn, one being made. More would only add delay
constexpr int CELLS_ACROSS = 8, CELLS_DOWN = 4;         // the shadow map's cars; its lower half has their glass
constexpr uint32_t PARTICLE = 0x10000, SPRITE = 0x40000;        // NativeDraw::flags
constexpr size_t CACHE_START = 8u << 20, CACHE_MOST = 32u << 20;     // the strips' vertices: 256 MB, up to 1 GB; memory is taken as it fills

// ---- what a picture brings with it ----
struct Texture {
    id<MTLTexture> image;
    NativeTexture *owner;
    uint32_t used, born;
};
struct Slot {
    id<MTLBuffer> vertices, lights, draws, depth;
    size_t draw_count = 0;
    std::vector<NativeDepthRect> rects;                 // the depth the game asks for: where each lies
    std::vector<size_t> places;
    float left = 0, scale_x = 1, scale_y = 1;
    Size size;
    uint32_t number = 0;                                // the picture's, 0: none with depth yet
    id<MTLCommandBuffer> commands;
};
Slot g_slots[PICTURES];
std::mutex g_depth_mutex;                               // the slots' depth: written here, read by the game's thread
dispatch_semaphore_t g_free = dispatch_semaphore_create(PICTURES);
uint32_t g_picture;                                     // counts them

id<MTLBuffer> g_cache;
size_t g_cache_room, g_cache_end;                       // vertices: its size, how far it has been written
std::atomic<uint32_t> g_cache_said{0};                  // what the game's thread is told of it
std::vector<Texture *> g_textures;
std::vector<NativeTexUpload> g_waiting;                 // decoded, not on the GPU yet

// ---- the targets ----
struct Targets {
    Size size;
    int samples = 1;
    id<MTLTexture> colour[4];                           // finished pictures and what they are made in, by turns
    id<MTLTexture> depth, depth_seen;                   // and the copy the soft sprites read
    id<MTLTexture> colour_ms, depth_ms;
    id<MTLTexture> blurred, shade;                      // the picture with its levels; the occlusion, half size
    id<MTLTexture> edges, weights;
    id<MTLTexture> mirror, mirror_depth;
    int env_size = 0;
    id<MTLTexture> env[6], env_depth, sphere;
    int cell = 0;
    id<MTLTexture> shadow_map;
} t;
int g_now = 0, g_previous = -1;                         // t.colour: the picture being made; the last frame's, if the game asked for it
bool g_mirror_ready, g_sphere_ready, g_shadow_ready;
int g_anisotropy;
int g_lines;                                            // the picture's, as the window last held still

id<MTLTexture> target(MTLPixelFormat format, int w, int h, bool read = true, int samples = 1, bool levels = false)
{
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:std::max(w, 1) height:std::max(h, 1) mipmapped:levels];
    d.storageMode = MTLStorageModePrivate;
    d.usage = MTLTextureUsageRenderTarget | (read ? MTLTextureUsageShaderRead : 0);
    if (samples > 1) d.textureType = MTLTextureType2DMultisample, d.sampleCount = samples;
    return [gpu::device() newTextureWithDescriptor:d];
}
id<MTLBuffer> buffer(size_t bytes) { return [gpu::device() newBufferWithLength:std::max<size_t>(bytes, 256) options:MTLResourceStorageModeShared]; }
void room(id<MTLBuffer> __strong &b, size_t bytes)
{
    if (b.length < bytes) b = buffer(std::max(bytes * 3 / 2, (size_t)1 << 20));
}

// the window's size as the picture follows it: one that holds for a quarter of a second counts, a window being dragged does not
void follow_window()
{
    int w = 0, h = 0;
    host_view_pixels(w, h);
    if (w <= 0 || h <= 0) return;                       // minimised: what there was stays
    if (settings.fullscreen && settings.full_w > 0 && settings.full_h > 0) w = std::min(w, settings.full_w), h = std::min(h, settings.full_h);
    static int seen;
    static double since;
    const int now = picture::lines_for(w, h, settings.render_scale);
    if (now != seen) seen = now, since = seconds();
    if (!g_lines || (now != g_lines && seconds() - since >= 0.25)) g_lines = now;
}

void drop_textures()
{
    std::lock_guard<std::mutex> hold(g_native_tex_mutex);
    for (Texture *x : g_textures) {
        if (x->owner) x->owner->vk = nullptr, x->owner->loaded = false;
        delete x;
    }
    g_textures.clear();
}

// Everything the settings and the window decide; made again where they changed
void make_targets()
{
    Size size = picture::size_for(g_lines, native_narrow());
    if (const char *fixed = getenv("HP2_NATIVESIZE")) {
        sscanf(fixed, "%dx%d", &size.w43, &size.h);
        size.w = (int)((float)size.w43 / native_narrow() + 0.5f) & ~1;
    }
    int samples = std::max(settings.samples(), 1);
    while (samples > 1 && ![gpu::device() supportsTextureSampleCount:samples]) samples /= 2;
    if (!(size == t.size) || samples != t.samples || !t.depth) {
        t.size = size, t.samples = samples;
        for (auto &c : t.colour) c = nil;
        t.colour[0] = target(gpu::COLOUR, size.w, size.h);
        t.depth = target(gpu::DEPTH, size.w, size.h);
        t.depth_seen = t.blurred = t.shade = t.edges = t.weights = nil;
        t.colour_ms = samples > 1 ? target(gpu::COLOUR, size.w, size.h, true, samples) : nil;
        t.depth_ms = samples > 1 ? target(gpu::DEPTH, size.w, size.h, true, samples) : nil;
        t.mirror = target(gpu::COLOUR, size.w43 / 2, size.h / 7);
        t.mirror_depth = target(gpu::DEPTH, size.w43 / 2, size.h / 7);
        g_now = 0, g_previous = -1, g_mirror_ready = false;
    }
    const int env = settings.reflections == 2 ? 128 : 64;
    if (env != t.env_size) {
        t.env_size = env;
        for (auto &e : t.env) e = target(gpu::COLOUR, env, env);
        t.env_depth = target(gpu::DEPTH, env, env, false);
        t.sphere = target(gpu::COLOUR, env * 4, env * 4);
        g_sphere_ready = false;
    }
    const int cell = settings.shadows >= 3 ? 1024 : settings.shadows == 2 ? 512 : settings.shadows ? 256 : 0;
    if (cell != t.cell) {
        t.cell = cell;
        t.shadow_map = cell ? target(gpu::DEPTH, cell * CELLS_ACROSS, cell * CELLS_DOWN * 2) : nil;
        g_shadow_ready = false;
    }
    if ((settings.aniso != 0) != (g_anisotropy != 0)) drop_textures();      // they come back with the levels it needs, or without
    g_anisotropy = settings.aniso;
}

// where the frame's 512 x 448 lie in the picture
struct Place {
    float left, x, y;
};
Place place_of(const NativeFrame &f)
{
    const int w = f.wide ? t.size.w : t.size.w43;
    return {(float)((t.size.w - w) / 2), (float)w / 512.0f, (float)t.size.h / 448.0f};
}
MTLScissorRect cut(float x0, float y0, float x1, float y1, int w, int h)
{
    const int l = std::clamp((int)x0, 0, w - 1), u = std::clamp((int)y0, 0, h - 1);
    return {(NSUInteger)l, (NSUInteger)u, (NSUInteger)std::clamp((int)x1 - l, 1, w - l), (NSUInteger)std::clamp((int)y1 - u, 1, h - u)};
}
int unused_colour()                                     // a picture nothing reads now
{
    for (int i = 0; i < 4; i++)
        if (i != g_now && i != g_previous) {
            if (!t.colour[i]) t.colour[i] = target(gpu::COLOUR, t.size.w, t.size.h);
            return i;
        }
    return 0;
}

// ---- textures ----
void upload(NativeTexUpload &u)
{
    Texture *const old = (Texture *)u.tex->vk;
    const bool moving = old && g_picture - old->born < 120;     // a film, a screen: 2D, and its levels would be made each time
    const int levels = g_anisotropy && !moving ? picture::add_levels(u.px, u.w, u.h, u.levels) : u.levels;
    if (old) {
        g_textures.erase(std::find(g_textures.begin(), g_textures.end(), old));
        delete old;                                     // the pictures with the GPU keep the image as long as they need it
    }
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:u.w height:u.h mipmapped:NO];
    d.mipmapLevelCount = levels;
    d.storageMode = MTLStorageModeShared;
    d.usage = MTLTextureUsageShaderRead;
    Texture *x = new Texture{[gpu::device() newTextureWithDescriptor:d], u.tex, g_picture, g_picture};
    const uint32_t *px = u.px.data();
    for (int l = 0; l < levels; l++) {
        const int w = std::max(u.w >> l, 1), h = std::max(u.h >> l, 1);
        [x->image replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:l withBytes:px bytesPerRow:w * 4];
        px += (size_t)w * h;
    }
    u.tex->vk = x;
    g_textures.push_back(x);
}
void uploads()
{
    for (size_t i = 0; i < g_waiting.size(); i++) {
        // frames that were not drawn leave theirs: of a texture that changes every frame only the newest counts
        const bool newer = std::any_of(g_waiting.begin() + i + 1, g_waiting.end(), [&](const NativeTexUpload &o) { return o.tex == g_waiting[i].tex; });
        if (!newer && g_waiting[i].w > 0 && g_waiting[i].h > 0) upload(g_waiting[i]);
    }
    g_waiting.clear();
}
// what has not been drawn for a quarter of a minute goes, a few a picture; the game's thread decodes it again if it comes back
void forget_textures(const NativeFrame &f)
{
    static size_t at;
    for (int looked = 0; looked < 64 && !g_textures.empty(); looked++) {
        if (at >= g_textures.size()) at = 0;
        Texture *const x = g_textures[at];
        bool go = g_picture - x->used > 900;
        if (go) {
            std::lock_guard<std::mutex> hold(g_native_tex_mutex);
            // the game's thread runs ahead: not one it has asked for since
            go = f.number >= x->owner->frame && f.number - x->owner->frame > 900;
            if (go) x->owner->vk = nullptr, x->owner->loaded = false;
        }
        if (!go) {
            at++;
            continue;
        }
        delete x;
        g_textures[at] = g_textures.back();
        g_textures.pop_back();
    }
}
id<MTLTexture> image_of(const NativeTexture *n)
{
    Texture *x = n ? (Texture *)n->vk : nullptr;
    if (!x) return nil;
    x->used = g_picture;
    return x->image;
}

// ---- one picture ----
// HP2_GPUPARTS=1, for tests: the GPU's time by the kind of pass, in the log every two seconds
class Parts {
public:
    static bool on()
    {
        static const bool asked = getenv("HP2_GPUPARTS") != nullptr;
        return asked;
    }
    void watch(MTLRenderPassDescriptor *pass, const char *name)
    {
        if (!on() || names_.size() >= MOST) return;
        if (!samples_) {
            MTLCounterSampleBufferDescriptor *d = [MTLCounterSampleBufferDescriptor new];
            for (id<MTLCounterSet> set in gpu::device().counterSets)
                if ([set.name isEqualToString:MTLCommonCounterSetTimestamp]) d.counterSet = set;
            d.storageMode = MTLStorageModeShared;
            d.sampleCount = MOST * 4;
            samples_ = [gpu::device() newCounterSampleBufferWithDescriptor:d error:nil];
            if (!samples_) return;
        }
        const NSUInteger i = names_.size() * 4;
        MTLRenderPassSampleBufferAttachmentDescriptor *a = pass.sampleBufferAttachments[0];
        a.sampleBuffer = samples_;
        a.startOfVertexSampleIndex = i, a.endOfVertexSampleIndex = i + 1, a.startOfFragmentSampleIndex = i + 2, a.endOfFragmentSampleIndex = i + 3;
        names_.push_back(name);
    }
    void collect()                                      // when the GPU is done with the slot
    {
        static std::vector<std::pair<std::string, double>> sums;
        static int pictures;
        static double since = seconds();
        if (!samples_ || names_.empty()) return;
        NSData *data = [samples_ resolveCounterRange:NSMakeRange(0, names_.size() * 4)];
        const MTLCounterResultTimestamp *t = (const MTLCounterResultTimestamp *)data.bytes;
        for (size_t i = 0; t && i < names_.size(); i++, t += 4)
            for (int half = 0; half < 2; half++) {
                const std::string name = std::string(names_[i]) + (half ? "" : " (vertices)");
                const auto known = std::find_if(sums.begin(), sums.end(), [&](const auto &x) { return x.first == name; });
                const double ms = (double)(t[half * 2 + 1].timestamp - t[half * 2].timestamp) * 1e-6;
                if (ms < 0 || ms > 1000) continue;
                if (known == sums.end()) sums.push_back({name, ms});
                else known->second += ms;
            }
        names_.clear();
        pictures++;
        if (seconds() - since < 2) return;
        fprintf(stderr, "gpu parts, ms a picture:");
        for (const auto &x : sums) fprintf(stderr, " %s %.2f,", x.first.c_str(), x.second / pictures);
        fprintf(stderr, " %d pictures\n", pictures);
        sums.clear(), pictures = 0, since = seconds();
    }

private:
    static constexpr size_t MOST = 48;
    id<MTLCounterSampleBuffer> samples_;
    std::vector<const char *> names_;
} g_parts[PICTURES];

class Painter {
public:
    Painter(const NativeFrame &frame, Slot &slot, id<MTLCommandBuffer> commands, float when, bool last)
        : f(frame), s(slot), cb(commands), when_(when), between_(when < 1.0f), last_(last), place_(place_of(frame))
    {
        cache_ = f.dyn_base;
    }
    void draw()
    {
        shadow_map();
        // the pictures between two frames keep the mirror and the reflections of the frame before, unless the frame has them drawn too
        if (last_ || f.mid_views) mirror(), reflections();
        main_view();
        const bool wanted = std::any_of(f.draws.begin(), f.draws.end(), [](const NativeDraw &d) { return d.rt == NATIVE_RT_PREVIOUS; });
        if (last_) g_previous = wanted ? g_now : -1;
        if (last_) read_depth();
        smoothed_ = smooth_edges();
    }
    void finish(id<MTLTexture> to, const Rect &box, bool with_notes);

private:
    const NativeFrame &f;
    Slot &s;
    id<MTLCommandBuffer> cb;
    float when_;
    bool between_, last_;
    Place place_;
    uint32_t cache_;                                    // vertices from here on are the frame's own
    id<MTLRenderCommandEncoder> enc = nil;
    bool balls_ = false;                                // there is a depth to read: sprites are drawn as balls
    id<MTLTexture> smoothed_;

    // what the encoder has already
    id<MTLRenderPipelineState> pipeline_;
    id<MTLDepthStencilState> depth_;
    id<MTLTexture> image_;
    id<MTLSamplerState> sampler_;

    void begin(MTLRenderPassDescriptor *pass, const char *name)
    {
        if (Parts::on()) g_parts[&s - g_slots].watch(pass, name);
        enc = [cb renderCommandEncoderWithDescriptor:pass];
        pipeline_ = nil, depth_ = nil, image_ = nil, sampler_ = nil;
    }
    void end()
    {
        [enc endEncoding];
        enc = nil;
    }
    void begin_strips(MTLRenderPassDescriptor *pass, const char *name)
    {
        begin(pass, name);
        [enc setDepthClipMode:MTLDepthClipModeClamp];
        [enc setVertexBuffer:s.draws offset:0 atIndex:1];
        [enc setVertexBuffer:s.lights offset:0 atIndex:2];
        own_bound_ = -1;
    }
    int own_bound_;                                     // which vertices buffer 0 has: 0 the cache, 1 the frame's own
    void triangles(uint32_t first, uint32_t count, uint32_t entry)
    {
        const int own = first >= cache_;
        if (own != own_bound_) {
            [enc setVertexBuffer:own ? s.vertices : g_cache offset:0 atIndex:0];
            own_bound_ = own;
        }
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:own ? first - cache_ : first vertexCount:count instanceCount:1 baseInstance:entry];
    }
    void geometry(const NativeDraw &d, uint32_t entry)
    {
        if (!d.ranges) return triangles(cache_ + d.first, d.count, entry);
        const NativeRange *r = f.ranges.data() + d.first, *const stop = r + d.ranges;
        while (r < stop) {
            const uint32_t first = r->first;
            uint32_t count = r->count;
            for (r++; r < stop && r->first == first + count && (first < cache_) == (r->first < cache_); r++) count += r->count;
            if (count) triangles(first, count, entry);
        }
    }
    void state(id<MTLRenderPipelineState> p, id<MTLDepthStencilState> depth)
    {
        if (p != pipeline_) [enc setRenderPipelineState:pipeline_ = p];
        if (depth != depth_) [enc setDepthStencilState:depth_ = depth];
    }
    void on_line(float *out, const float *mid, const float *own) const      // the line through the place halfway and its own
    {
        const float k = 2.0f * when_ - 1.0f;
        for (int i = 0; i < 16; i++) out[i] = when_ == 0.5f ? mid[i] : mid[i] * (1.0f - k) + own[i] * k;
    }

    // One pass of a draw. which: 0 the strip, 1 the road's shine, 2 the sphere map
    void pass(const NativeDraw &d, int target, int which, int blend, bool alpha_only, id<MTLTexture> image)
    {
        const bool textured = which || d.tex || d.rt >= 0, showroom = which == 2 && f.env_override;
        const bool lights = d.light >= 0 && d.flags & 0x1c0 && !(d.flags & (PARTICLE | SPRITE));
        gpu::Kind k;
        k.pass = which;
        k.function = which ? 0 : d.tfx & 3;
        k.alpha_test = d.alpha_test;
        k.bits16 = target >= 8 && target <= 13;
        k.lit = lights && d.flags & 0x80;
        k.road = lights && d.flags & 0x40;
        k.gloss = lights && d.flags & 4 && (k.lit || which == 2);
        k.shape = d.flags & PARTICLE ? gpu::PARTICLES : d.flags & SPRITE ? gpu::SPRITES : gpu::STRIPS;
        k.own_map = showroom;
        k.samples = target == 1 ? t.samples : 1;
        k.alpha_only = alpha_only;
        const bool depth_write = d.depth_write && !which && !alpha_only;
        k.ball = balls_ && target == 1 && k.shape != gpu::STRIPS && !d.depth_write && d.blend != NB_OPAQUE;
        k.blend = alpha_only ? NB_OPAQUE : blend;
        k.factor = alpha_only || blend == NB_OPAQUE ? gpu::WHOLE : blend == NB_KEEP ? gpu::KEEP_COLOUR : blend == NB_DEST || blend == NB_LERP_DEST ? gpu::BY_TARGET
                 : which || d.blend_fix < 0 ? gpu::BY_ALPHA : gpu::FIXED;
        // the anisotropic filter is for what VU1 transforms: the 2D (the map's thin line) and the reflections keep the GS's sampling
        const bool anisotropic = !which && d.tex && (d.tex_upscaled || (g_anisotropy && d.snap_x != 0 && target < 8));
        k.texel = !textured ? gpu::NO_TEXTURE : which == 2 ? gpu::GS_SUMS : anisotropic ? gpu::ANISOTROPIC : gpu::GPU_FILTER;

        const uint32_t how = showroom ? f.env_mode : which == 1 ? f.road_mode : which == 2 || d.rt >= 0 || !d.tex ? 4 | 8 : d.tex_mode;
        Draw &e = ((Draw *)s.draws.contents)[s.draw_count];
        if (between_ && d.has_mid) on_line(e.clip, d.clip_mid, d.clip);
        else memcpy(e.clip, d.clip, sizeof e.clip);
        memcpy(e.scroll, &d.scroll_s, sizeof e.scroll);
        e.snap[0] = d.snap_x, e.snap[1] = d.snap_y;
        e.factor = d.blend_fix;
        e.lod_scale = which ? 1.0f : (float)(1 << (d.lod_l & 3));
        e.light = d.light;
        e.sampling = how;
        e.mid = between_ && d.mid_verts ? (int)d.mid_first - (int)d.first : 0;
        e.when = when_;

        id<MTLRenderPipelineState> p = gpu::strip(k);
        if (!p) return;
        state(p, gpu::depth_state(depth_write, d.depth_test));
        if (textured) {
            if (image != image_) [enc setFragmentTexture:image_ = image atIndex:0];
            id<MTLSamplerState> filter = gpu::sampler(how & 31, anisotropic ? g_anisotropy : 0);
            if (filter != sampler_) [enc setFragmentSamplerState:sampler_ = filter atIndex:0];
        }
        geometry(d, (uint32_t)s.draw_count++);
    }

    // the draws [first, last) of a target. main: the players' views and the 2D share the picture, in the game's order
    void strips(int target, int w, int h, size_t first, size_t last)
    {
        id<MTLTexture> road = image_of(f.road_specular), showroom = image_of(f.env_override);
        const float *view = nullptr;
        if (target != 1) [enc setViewport:{0, 0, (double)w, (double)h, 0, 1}];
        for (size_t i = first; i < std::min(last, f.draws.size()); i++) {
            const NativeDraw &d = f.draws[i];
            if (!d.count || !on(d, target)) continue;
            if (target == 1 && (!view || memcmp(view, d.view, sizeof d.view))) {
                view = d.view;
                const float x = place_.left + view[0] * place_.x, y = view[1] * place_.y, vw = view[2] * place_.x, vh = view[3] * place_.y;
                [enc setViewport:{x, y, vw, vh, 0, 1}];
                [enc setScissorRect:cut(x, y, x + vw, y + vh, w, h)];
            }
            id<MTLTexture> image = d.tex ? image_of(d.tex) : d.rt == NATIVE_RT_MIRROR ? (g_mirror_ready ? t.mirror : nil)
                                 : d.rt == NATIVE_RT_PREVIOUS ? (g_previous >= 0 ? t.colour[g_previous] : nil) : nil;
            if ((d.tex || d.rt >= 0) && !image) continue;       // not there yet
            const bool shine = d.light >= 0 && d.flags & 0x40 && road, sphere = d.light >= 0 && d.flags & 0x100 && (showroom || g_sphere_ready);
            const bool gloss = d.flags & 4, by_target = d.blend == NB_DEST || d.blend == NB_LERP_DEST;
            pass(d, target, 0, d.blend, false, image);
            if (d.blend == NB_DEST) pass(d, target, 0, d.blend, false, image);      // the target's alpha is a half of the GS's factor
            // the target keeps the pixel's alpha, not the blend's factor: written where a later pass or the mirror reads it
            const bool read = target == 7 || shine || (sphere && gloss);
            if (read && !by_target && d.blend != NB_OPAQUE && d.blend != NB_KEEP) pass(d, target, 0, NB_OPAQUE, true, image);
            if (shine) {
                pass(d, target, 1, NB_DEST, false, road), pass(d, target, 1, NB_DEST, false, road);
                if (target == 7 || (sphere && gloss)) pass(d, target, 1, NB_OPAQUE, true, road);
            }
            if (sphere) {
                id<MTLTexture> map = showroom ? showroom : t.sphere;
                if (gloss && !showroom) pass(d, target, 2, NB_DEST, false, map), pass(d, target, 2, NB_DEST, false, map);
                else pass(d, target, 2, NB_ADD, false, map);
                if (target == 7) pass(d, target, 2, NB_OPAQUE, true, map);
            }
        }
    }
    // Target 6 is the showroom's car a second time, half a line off, which the GS averages with the first: its antialiasing. Not drawn here
    bool on(const NativeDraw &d, int target) const { return target == 1 ? d.target <= 4 || (d.target == 6 && !f.env_override) : d.target == target; }
    bool any_on(int target) const
    {
        return std::any_of(f.draws.begin(), f.draws.end(), [&](const NativeDraw &d) { return d.count && d.target == target; });
    }

    static MTLRenderPassDescriptor *into(id<MTLTexture> colour, MTLLoadAction load, id<MTLTexture> depth = nil, bool keep_depth = false)
    {
        MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor];
        p.colorAttachments[0].texture = colour;
        p.colorAttachments[0].loadAction = load;
        p.colorAttachments[0].storeAction = MTLStoreActionStore;
        if (depth) {
            p.depthAttachment.texture = depth;
            p.depthAttachment.loadAction = load;
            p.depthAttachment.clearDepth = 0;
            p.depthAttachment.storeAction = keep_depth ? MTLStoreActionStore : MTLStoreActionDontCare;
        }
        return p;
    }
    void whole(id<MTLRenderPipelineState> p)
    {
        [enc setRenderPipelineState:pipeline_ = p];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }

    // ---- the views that are drawn first ----
    void shadow_map()
    {
        if (!t.shadow_map || !f.shadow_level || (f.casters.empty() && f.shadows.empty())) return;
        MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor];
        p.depthAttachment.texture = t.shadow_map;
        p.depthAttachment.loadAction = MTLLoadActionClear;
        p.depthAttachment.clearDepth = 0;
        p.depthAttachment.storeAction = MTLStoreActionStore;
        begin_strips(p, "shadow map");
        state(gpu::over(gpu::SHADOW_CASTER), gpu::depth_state(true, true));     // the furthest along the sun's ray stays
        for (const NativeShadowCaster &c : f.casters) {
            if (c.draw >= f.draws.size() || c.cell >= CELLS_ACROSS * CELLS_DOWN || !f.draws[c.draw].count) continue;
            const int x = c.cell % CELLS_ACROSS * t.cell, y = (c.cell / CELLS_ACROSS + (c.glass ? CELLS_DOWN : 0)) * t.cell;
            [enc setViewport:{(double)x, (double)y, (double)t.cell, (double)t.cell, 0, 1}];
            [enc setScissorRect:{(NSUInteger)x, (NSUInteger)y, (NSUInteger)t.cell, (NSUInteger)t.cell}];
            Draw &e = ((Draw *)s.draws.contents)[s.draw_count] = {};
            memcpy(e.clip, c.clip, sizeof e.clip);
            e.light = -1, e.when = 1;
            geometry(f.draws[c.draw], (uint32_t)s.draw_count++);
        }
        end();
        g_shadow_ready = true;
    }
    void mirror()
    {
        if (!any_on(7)) return;
        const int w = (int)t.mirror.width, h = (int)t.mirror.height;
        const bool shaded = std::any_of(f.shadows.begin(), f.shadows.end(), [](const NativeShadow &x) { return x.target == 7; });
        // its shadows go over the road and the cars and under the smoke, the sparks and the flares
        const size_t shadows_at = shaded ? std::min<size_t>(f.rvm_shadow_at, f.draws.size()) : f.draws.size();
        MTLRenderPassDescriptor *p = into(t.mirror, MTLLoadActionClear, t.mirror_depth, shaded);
        p.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 128 / 255.0);
        begin_strips(p, "mirror");
        strips(7, w, h, 0, shadows_at);
        end();
        g_mirror_ready = true;
        if (!shaded) return;
        begin(into(t.mirror, MTLLoadActionLoad), "mirror");
        shadows(7, w, h, t.mirror_depth, nil);
        end();
        if (shadows_at < f.draws.size()) {
            begin_strips(into(t.mirror, MTLLoadActionLoad, t.mirror_depth), "mirror");
            strips(7, w, h, shadows_at, f.draws.size());
            end();
        }
    }
    void reflections()
    {
        const int size = t.env_size;
        bool drawn[6];
        for (int i = 0; i < 6; i++) {
            if (!(drawn[i] = any_on(8 + i))) continue;
            MTLRenderPassDescriptor *p = into(t.env[i], MTLLoadActionClear, t.env_depth);
            const double grey = ((96 + 16 * i) & 0xf8) / 255.0;
            p.colorAttachments[0].clearColor = MTLClearColorMake(grey, grey, grey, 0);      // the alpha bit clear: not drawn
            begin_strips(p, "reflections");
            strips(8 + i, size, size, 0, f.draws.size());
            end();
        }
        if (g_sphere_ready && std::none_of(drawn, drawn + 6, [](bool x) { return x; })) return;
        // each view over the map as the one before left it; the tile's own colour is that map, so one pass does for all
        MTLRenderPassDescriptor *p = into(t.sphere, g_sphere_ready ? MTLLoadActionLoad : MTLLoadActionClear);
        begin(p, "sphere map");
        [enc setRenderPipelineState:pipeline_ = gpu::over(gpu::FOLD)];
        const int linear = f.env_linear;
        [enc setFragmentBytes:&linear length:4 atIndex:0];
        const auto fold = [&](int view, const uint8_t *grid) {
            float corners[150][4];
            int n = 0;
            const auto corner = [&](int row, int column) {
                float q[7];                             // x y z, where on the map, where in the view
                memcpy(q, grid + (row * 7 + column) * 28, sizeof q);
                const float at[4] = {std::floor(q[3] * 256.0f) / 256.0f, std::floor(q[4] * 256.0f) / 256.0f, q[5], q[6]};
                memcpy(corners[n++], at, sizeof at);
            };
            for (int r = 0; r < 5; r++)
                for (int c = 0; c < 5; c++) corner(r, c), corner(r, c + 1), corner(r + 1, c), corner(r + 1, c), corner(r, c + 1), corner(r + 1, c + 1);
            [enc setVertexBytes:corners length:sizeof corners atIndex:0];
            [enc setFragmentTexture:t.env[view] atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:n];
        };
        for (int i = 0; i < 6; i++)
            if (i != 2 && drawn[i]) fold(i, f.samples + (size_t)i * 49 * 28);
        for (int i = 0; i < 4 && drawn[2]; i++) fold(2, f.back_samples + (size_t)i * 49 * 28);      // the third view round the rim
        end();
        g_sphere_ready = true;
    }

    // ---- the picture, cut where something is laid over it ----
    // A pass that ends and begins again moves the picture out of the GPU's tiles and back, four times as much with MSAA: so as few as can be.
    struct Cut {
        size_t at;
        const NativeFx *fx;                             // null: from here on the soft sprites need the depth to read
    };
    bool by_samples(const NativeFx *fx) const { return t.samples > 1 && fx && fx->kind == FX_SHADOW; }
    bool on_resolved(const NativeFx *fx) const { return fx && !by_samples(fx); }

    // With MSAA the picture is in its samples, and resolved for what is laid over it whole; which of the two has what was drawn last
    enum { BOTH, SAMPLES, RESOLVED } newest_ = BOTH;
    void restore(bool with_depth)                       // the resolved picture into its samples, in the pass that is open
    {
        [enc setRenderPipelineState:pipeline_ = gpu::over(with_depth ? gpu::RESTORE : gpu::RESTORE_ALONE, t.samples)];
        if (with_depth) [enc setDepthStencilState:depth_ = gpu::depth_state(false, false)];
        [enc setFragmentTexture:image_ = t.colour[g_now] atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
    // The strips from..to into the picture. next: what comes after
    void picture_pass(bool first, size_t from, size_t to, const Cut *next)
    {
        const bool writes_depth = first || std::any_of(f.draws.begin() + from, f.draws.begin() + to, [&](const NativeDraw &d) { return d.count && d.depth_write && on(d, 1); });
        const bool depth_later = next || (last_ && !f.depth_rects.empty());
        MTLRenderPassDescriptor *p = into(t.colour[g_now], first ? MTLLoadActionClear : MTLLoadActionLoad, t.depth, true);
        MTLRenderPassColorAttachmentDescriptor *c = p.colorAttachments[0];
        c.clearColor = MTLClearColorMake(0, 0, 0, 128 / 255.0);
        p.depthAttachment.storeAction = depth_later ? MTLStoreActionStore : MTLStoreActionDontCare;
        const bool put_back = t.samples > 1 && newest_ == RESOLVED;
        const int drawn = g_now;
        if (t.samples > 1) {
            c.texture = t.colour_ms;
            if (put_back) c.loadAction = MTLLoadActionDontCare;
            if (next && !on_resolved(next->fx)) {
                c.storeAction = MTLStoreActionStore;
            } else {
                if (put_back) g_now = unused_colour();
                c.resolveTexture = t.colour[g_now];
                c.storeAction = MTLStoreActionMultisampleResolve;
            }
            p.depthAttachment.texture = t.depth_ms;
            if (depth_later && writes_depth) {
                p.depthAttachment.resolveTexture = t.depth;
                p.depthAttachment.depthResolveFilter = MTLMultisampleDepthResolveFilterSample0;
                p.depthAttachment.storeAction = next ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionMultisampleResolve;
            }
        }
        begin_strips(p, first ? "scene" : "scene again");
        if (put_back) {
            const int now = g_now;
            g_now = drawn;
            restore(true);
            g_now = now;
        }
        newest_ = c.storeAction == MTLStoreActionStore ? SAMPLES : RESOLVED;
        if (balls_) [enc setFragmentTexture:t.samples > 1 ? t.depth : t.depth_seen atIndex:1];
        strips(1, t.size.w, t.size.h, from, to);
        end();
    }
    void main_view()
    {
        std::vector<Cut> cuts;
        for (const NativeFx &x : f.fx)
            if (cuts.empty() || x.at >= cuts.back().at) cuts.push_back({std::min<size_t>(x.at, f.draws.size()), &x});
        for (size_t i = 0; i < f.draws.size(); i++) {
            const NativeDraw &d = f.draws[i];
            if (!d.count || !(d.flags & (PARTICLE | SPRITE)) || d.target > 4 || d.depth_write || d.blend == NB_OPAQUE) continue;
            const auto after = std::find_if(cuts.begin(), cuts.end(), [&](const Cut &c) { return c.at > i; });
            // back to where the picture is cut anyway, if nothing has written depth since
            size_t at = i;
            if (after != cuts.begin()) {
                const size_t before = (after - 1)->at;
                if (std::none_of(f.draws.begin() + before, f.draws.begin() + i, [&](const NativeDraw &x) { return x.count && x.depth_write && on(x, 1); })) at = before;
            }
            cuts.insert(after, {at, nullptr});
            break;
        }
        const auto draws_in = [&](size_t from, size_t to) {
            return std::any_of(f.draws.begin() + from, f.draws.begin() + to, [&](const NativeDraw &d) { return d.count && on(d, 1); });
        };
        size_t at = 0;
        bool first = true;
        for (size_t c = 0; c <= cuts.size(); c++) {
            const Cut *const cut = c < cuts.size() ? &cuts[c] : nullptr;
            const size_t stop = cut ? cut->at : f.draws.size();
            // nothing between two effects: the one goes on where the other ended, unless it needs what only the samples have
            if (first || draws_in(at, stop) || (newest_ == SAMPLES && (!cut || on_resolved(cut->fx)))) {
                if (enc) end();
                picture_pass(first, at, stop, cut);
                first = false;
            }
            at = stop;
            if (!cut) break;
            if (!cut->fx) {
                if (enc) end();
                if (t.samples == 1) copy_depth();
                balls_ = true;
            } else if (by_samples(cut->fx)) {
                if (enc) end();
                const bool put_back = newest_ == RESOLVED;
                begin(into(t.colour_ms, put_back ? MTLLoadActionDontCare : MTLLoadActionLoad), "shadows");
                if (put_back) restore(false);
                shadows(cut->fx->target, t.size.w, t.size.h, nil, t.depth_ms);
                end();
                newest_ = SAMPLES;
            } else {
                effect(*cut->fx);
                newest_ = RESOLVED;
            }
        }
        if (enc) end();
    }

    void copy_depth()
    {
        if (!t.depth_seen) t.depth_seen = target(gpu::DEPTH, t.size.w, t.size.h);
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromTexture:t.depth toTexture:t.depth_seen];
        [blit endEncoding];
    }
    void over_picture()                                 // a pass for effects over the resolved picture, the depth being read
    {
        if (!enc) begin(into(t.colour[g_now], MTLLoadActionLoad), "effects");
    }
    void effect(const NativeFx &x)
    {
        const float left = place_.left + x.rect[0] * place_.x, top = x.rect[1] * place_.y, w = x.rect[2] * place_.x, h = x.rect[3] * place_.y;
        if (x.kind == FX_SHADOW) {
            over_picture();
            shadows(x.target, t.size.w, t.size.h, t.depth, nil);
            return;
        }
        if (!(w >= 1 && h >= 1)) return;
        Cover u = {};
        memcpy(u.to, x.m, sizeof u.to);
        const float view[4] = {left, top, w, h}, rect[4] = {left, top, left + w, top + h}, size[2] = {(float)t.size.w, (float)t.size.h}, scale[2] = {place_.x, place_.y};
        memcpy(u.view, view, sizeof view), memcpy(u.size, size, sizeof size), memcpy(u.scale, scale, sizeof scale);
        const MTLScissorRect all = cut(rect[0], rect[1], rect[2], rect[3], t.size.w, t.size.h);
        gpu::Over which = x.kind == FX_GREY ? gpu::GREY : x.kind == FX_DOF ? gpu::BLUR : x.kind == FX_AO ? gpu::OCCLUSION_OVER : x.darken ? gpu::FOG_DARKEN : gpu::FOG;
        if (x.kind == FX_AO) {
            u.rect[0] = settings.occlusion_reach * 0.01f, u.rect[1] = settings.occlusion_strength * 0.01f;
            if (!t.shade) t.shade = target(MTLPixelFormatR8Unorm, (t.size.w + 1) / 2, (t.size.h + 1) / 2);
            if (enc) end();
            begin(into(t.shade, MTLLoadActionClear), "occlusion");
            [enc setScissorRect:cut(rect[0] / 2, rect[1] / 2, rect[2] / 2 + 0.999f, rect[3] / 2 + 0.999f, (int)t.shade.width, (int)t.shade.height)];
            [enc setFragmentBytes:&u length:sizeof u atIndex:0];
            [enc setFragmentTexture:t.depth atIndex:0];
            whole(gpu::over(gpu::OCCLUSION));
            end();
        } else {
            memcpy(u.rect, rect, sizeof rect);
        }
        if (x.kind == FX_DOF) {
            if (enc) end();
            if (!t.blurred) t.blurred = target(gpu::COLOUR, t.size.w, t.size.h, true, 1, true);
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit copyFromTexture:t.colour[g_now] sourceSlice:0 sourceLevel:0 toTexture:t.blurred destinationSlice:0 destinationLevel:0 sliceCount:1 levelCount:1];
            [blit generateMipmapsForTexture:t.blurred];
            [blit endEncoding];
            u.level = std::max(std::log2(place_.y), 0.0f);
        }
        over_picture();
        [enc setScissorRect:all];
        [enc setFragmentBytes:&u length:sizeof u atIndex:0];
        [enc setFragmentBytes:x.palette length:sizeof x.palette atIndex:1];
        [enc setFragmentTexture:t.depth atIndex:0];
        if (x.kind == FX_DOF || x.kind == FX_AO) [enc setFragmentTexture:x.kind == FX_AO ? t.shade : t.blurred atIndex:1];
        whole(gpu::over(which));
    }

    // a view's shadows, by the picture's depth (depth) or its samples' (samples)
    void shadows(int view, int w, int h, id<MTLTexture> depth, id<MTLTexture> samples)
    {
        const bool of_mirror = view == 7;
        for (const NativeShadow &x : f.shadows) {
            if (x.target != view) continue;
            float v[4] = {0, 0, (float)w, (float)h};
            if (!of_mirror) v[0] = place_.left + x.view[0] * place_.x, v[1] = x.view[1] * place_.y, v[2] = x.view[2] * place_.x, v[3] = x.view[3] * place_.y;
            if (!(v[2] >= 1 && v[3] >= 1)) continue;
            // only where it can fall
            const float x0 = std::max(v[0] + (x.box[0] * 0.5f + 0.5f) * v[2] - 2, std::max(v[0], 0.0f)), x1 = std::min(v[0] + (x.box[2] * 0.5f + 0.5f) * v[2] + 2, v[0] + v[2]);
            const float y0 = std::max(v[1] + (x.box[1] * 0.5f + 0.5f) * v[3] - 2, std::max(v[1], 0.0f)), y1 = std::min(v[1] + (x.box[3] * 0.5f + 0.5f) * v[3] + 2, v[1] + v[3]);
            if (!(x1 - x0 >= 1 && y1 - y0 >= 1)) continue;
            Cover u = {};
            memcpy(u.view, v, sizeof v);
            if (between_ && x.has_mid) on_line(u.to, x.to_mid, x.to);
            else memcpy(u.to, x.to, sizeof u.to);
            id<MTLTexture> other;
            if (x.kind == 1) {
                // it fades as the car gets small on the picture: whole from 36 pixels of its length, gone at 12
                const float fade = std::clamp((x.size * v[2] - 12.0f) / 24.0f, 0.0f, 1.0f);
                if (!g_shadow_ready || !t.shadow_map || x.cell >= CELLS_ACROSS * CELLS_DOWN || !(fade > 0)) continue;
                other = t.shadow_map;
                u.texel = 1.0f / t.cell;
                u.low = std::max(x.soft > 0 ? x.soft : 1.5f * u.texel, u.texel);        // the edge at its widest
                u.high = std::min(std::max(x.low, u.texel), u.low);                     // and at its narrowest
                u.colour[0] = x.high, u.colour[3] = x.colour[3] * fade;
                u.rect[0] = (float)(x.cell % CELLS_ACROSS) / CELLS_ACROSS, u.rect[1] = (float)(x.cell / CELLS_ACROSS) / (CELLS_DOWN * 2);
            } else {
                other = image_of(x.tex);
                if (!other) continue;
                memcpy(u.colour, x.colour, sizeof u.colour);
                u.low = x.low, u.high = x.high;
                u.rect[0] = x.metres[0], u.rect[1] = x.metres[1];
            }
            [enc setScissorRect:cut(x0, y0, x1 + 0.999f, y1 + 0.999f, w, h)];
            [enc setFragmentBytes:&u length:sizeof u atIndex:0];
            [enc setFragmentTexture:samples ? samples : depth atIndex:samples ? 2 : 0];
            [enc setFragmentTexture:other atIndex:1];
            whole(gpu::over(x.kind == 1 ? gpu::OUTLINE : gpu::PATCH, samples ? t.samples : 1));
            if (samples) whole(gpu::over(x.kind == 1 ? gpu::OUTLINE_EDGES : gpu::PATCH_EDGES, t.samples));
        }
    }

    // the parts of the depth the game asks for (the sun's glare), for its next frames
    void read_depth()
    {
        std::lock_guard<std::mutex> hold(g_depth_mutex);
        s.rects.clear(), s.places.clear(), s.number = 0;
        if (f.depth_rects.empty()) return;
        s.left = place_.left, s.scale_x = place_.x, s.scale_y = place_.y, s.size = t.size;
        size_t bytes = 0;
        for (const NativeDepthRect &r : f.depth_rects) {
            const Rect p = pixels_of(r, s);
            s.rects.push_back(r), s.places.push_back(bytes);
            bytes += (size_t)p.w * p.h * 4;
        }
        room(s.depth, bytes);
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        for (size_t i = 0; i < s.rects.size(); i++) {
            const Rect p = pixels_of(s.rects[i], s);
            [blit copyFromTexture:t.depth sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(p.x, p.y, 0) sourceSize:MTLSizeMake(p.w, p.h, 1)
                          toBuffer:s.depth destinationOffset:s.places[i] destinationBytesPerRow:p.w * 4 destinationBytesPerImage:(size_t)p.w * p.h * 4];
        }
        [blit endEncoding];
        s.number = g_picture;
        s.commands = cb;
    }

    // SMAA on the finished picture: the edges by brightness, their weights, the blend
    id<MTLTexture> smooth_edges()
    {
        if (settings.aa_mode != 2) return t.colour[g_now];
        gpu::smaa_size(t.size.w, t.size.h, settings.aa_level >= 4);
        if (!t.edges) t.edges = target(MTLPixelFormatRG8Unorm, t.size.w, t.size.h), t.weights = target(MTLPixelFormatRGBA8Unorm, t.size.w, t.size.h);
        begin(into(t.edges, MTLLoadActionClear), "smaa");
        [enc setFragmentTexture:t.colour[g_now] atIndex:0];
        whole(gpu::over(gpu::SMAA_EDGES));
        end();
        begin(into(t.weights, MTLLoadActionClear), "smaa");
        [enc setFragmentTexture:t.edges atIndex:0];
        [enc setFragmentTexture:gpu::smaa_area() atIndex:1];
        [enc setFragmentTexture:gpu::smaa_search() atIndex:2];
        whole(gpu::over(gpu::SMAA_WEIGHTS));
        end();
        const int to = unused_colour();
        begin(into(t.colour[to], MTLLoadActionDontCare), "smaa");
        [enc setFragmentTexture:t.colour[g_now] atIndex:0];
        [enc setFragmentTexture:t.weights atIndex:1];
        whole(gpu::over(gpu::SMAA_BLEND));
        end();
        return t.colour[to];
    }

public:
    static Rect pixels_of(const NativeDepthRect &r, const Slot &s)
    {
        const int x = std::clamp((int)(s.left + r.x * s.scale_x), 0, s.size.w - 1), y = std::clamp((int)(r.y * s.scale_y), 0, s.size.h - 1);
        return {x, y, std::clamp((int)std::ceil(r.w * s.scale_x), 1, s.size.w - x), std::clamp((int)std::ceil(r.h * s.scale_y), 1, s.size.h - y)};
    }
};

// ---- the FPS meter and the word after a save, over the picture's box ----
FpsMeter g_meter;
std::mutex g_meter_mutex;
std::atomic<double> g_note_until{0};

void add_box(std::vector<Box> &to, int x, int y, int w, int h, uint32_t argb)
{
    to.push_back({{(float)x, (float)y, (float)w, (float)h}, {(argb >> 16 & 255) / 255.0f, (argb >> 8 & 255) / 255.0f, (argb & 255) / 255.0f, 1}});
}
void note_boxes(std::vector<Box> &to, const Rect &pic)
{
    if (seconds() >= g_note_until) return;
    // capitals, 5 x 7, a row a digit of base 32; accents are left out
    static const char *const letters[26] = {"EHHVHHH", "UHHUHHU", "EHGGGHE", "UHHHHHU", "VGGUGGV", "VGGUGGG", "EHGNHHF", "HHHVHHH", "E44444E",
                                            "72222IC", "HIKOKIH", "GGGGGGV", "HRLLHHH", "HHPLJHH", "EHHHHHE", "UHHUGGG", "EHHHLID", "UHHUKIH",
                                            "FGGE11U", "V444444", "HHHHHHE", "HHHHHA4", "HHHLLLA", "HHA4AHH", "HHHA444", "V1248GV"};
    static const char plain[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs";
    std::string word;
    for (unsigned char c : text(SAVED)) {
        const int up = c >= 0xc0 ? plain[c & 31] : toupper(c);
        if ((up >= 'A' && up <= 'Z') || up == ' ') word += (char)up;
    }
    const int cell = std::max(pic.h / 270, 1), w = ((int)word.size() * 6 + 2) * cell, h = 9 * cell, x = pic.x + pic.w - w - 8, y = pic.y + pic.h - h - 8;
    add_box(to, x, y, w, h, 0);
    for (size_t i = 0; i < word.size(); i++)
        for (int row = 0; row < 7 && word[i] != ' '; row++) {
            const char v = letters[word[i] - 'A'][row];
            const int bits = v <= '9' ? v - '0' : v - 'A' + 10;
            for (int column = 0; column < 5; column++)
                if (bits >> (4 - column) & 1) add_box(to, x + ((int)i * 6 + 1 + column) * cell, y + (row + 1) * cell, cell, cell, 0xffffff);
        }
}

// the finished picture into a texture: scaled into its box, graded, dithered; the notes on it
void Painter::finish(id<MTLTexture> to, const Rect &box, bool with_notes)
{
    const int across = f.wide ? t.size.w : t.size.w43, rows = with_notes ? t.size.h * 444 / 448 : t.size.h;
    Finish u = {{(float)box.x, (float)box.y, (float)box.w, (float)box.h}, {(float)((t.size.w - across) / 2), 0, (float)across, (float)rows}, {(float)t.size.w, (float)t.size.h}};
    if (!with_notes) u.from[0] = 0, u.from[2] = (float)t.size.w;
    u.brightness = settings.brightness / 100.0f, u.contrast = settings.contrast / 100.0f, u.gamma = settings.gamma / 100.0f;
    u.frame = (float)(f.number & 255);
    u.grain = (float)box.h / 448.0f;
    const bool scaled = box.w != (int)u.from[2] || box.h != rows, graded = settings.brightness || settings.contrast != 100 || settings.gamma != 100;
    MTLRenderPassDescriptor *p = into(to, MTLLoadActionClear);
    p.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    begin(p, "window");
    [enc setScissorRect:cut(box.x, box.y, box.x + box.w, box.y + box.h, (int)to.width, (int)to.height)];
    [enc setFragmentBytes:&u length:sizeof u atIndex:0];
    [enc setFragmentTexture:smoothed_ atIndex:0];
    whole(gpu::finish(scaled, graded, settings.dithering != 0));
    if (with_notes) {
        std::vector<Box> boxes;
        if (settings.show_fps) {
            std::lock_guard<std::mutex> hold(g_meter_mutex);
            const FpsLayout l = fps_layout(g_meter.rate, g_meter.slowest_ms, settings.fps_corner, settings.fps_size, {box.x, box.y, box.w, box.h});
            for (const FpsBox &b : l.edge) add_box(boxes, b.x, b.y, b.w, b.h, 0);
            for (const FpsBox &b : l.rate) add_box(boxes, b.x, b.y, b.w, b.h, fps_rate_colour(g_meter.rate));
            for (const FpsBox &b : l.time) add_box(boxes, b.x, b.y, b.w, b.h, 0xffffff);
        }
        note_boxes(boxes, box);
        if (!boxes.empty()) {
            const float size[2] = {(float)to.width, (float)to.height};
            [enc setScissorRect:{0, 0, to.width, to.height}];
            [enc setRenderPipelineState:gpu::over(gpu::BOXES)];
            [enc setVertexBuffer:[gpu::device() newBufferWithBytes:boxes.data() length:boxes.size() * sizeof(Box) options:MTLResourceStorageModeShared] offset:0 atIndex:0];
            [enc setVertexBytes:size length:sizeof size atIndex:1];
            [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:boxes.size()];
        }
    }
    end();
}

// ---- pictures written to files, for tests: HP2_NATIVESHOT=<file with %d>, every HP2_NATIVESHOTN pictures (150) ----
// n<file> the picture, s<file> the sphere map, r<file> the mirror
struct Shot {
    std::string path;
    int w, h;
    id<MTLBuffer> bytes;
};
std::vector<Shot> g_shots;
void write_bmp(const Shot &s)
{
    FILE *out = fopen(s.path.c_str(), "wb");
    if (!out) return;
    const uint32_t size = (uint32_t)s.w * s.h * 4, head[] = {size + 54, 0, 54, 40, (uint32_t)s.w, (uint32_t)-s.h, 1u | 32u << 16, 0, size, 0, 0, 0, 0};
    fwrite("BM", 1, 2, out), fwrite(head, 1, sizeof head, out), fwrite(s.bytes.contents, 1, size, out);
    fclose(out);
}
void shoot(id<MTLCommandBuffer> cb, id<MTLTexture> from, std::string path, char first)
{
    const size_t slash = path.find_last_of('/');
    path[slash == std::string::npos ? 0 : slash + 1] = first;
    const int w = (int)from.width, h = (int)from.height;
    Shot s = {path, w, h, buffer((size_t)w * h * 4)};
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    [blit copyFromTexture:from sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
                 toBuffer:s.bytes destinationOffset:0 destinationBytesPerRow:w * 4 destinationBytesPerImage:(size_t)w * h * 4];
    [blit endEncoding];
    g_shots.push_back(s);
}
std::string shot_wanted(bool asked)
{
    static const char *const path = getenv("HP2_NATIVESHOT"), *const n = getenv("HP2_NATIVESHOTN");
    static const int every = std::max(n ? atoi(n) : 150, 1);
    static int seen, by_hand;
    if (!path) return "";
    ++seen;
    if (seen % every && !asked) return "";
    char name[1024];
    snprintf(name, sizeof name, path, asked ? 900 + by_hand++ : seen / every);
    return name;
}

// ---- what the log and the tests are told ----
struct Times {
    std::mutex mutex;
    double gpu = 0, gpu_most = 0, gpu_last = 0, gpu_end = 0;       // ms, from the pictures' completion
    int gpu_n = 0;
    double game = 0, lists = 0, wait = 0, record = 0, longest = 0;
    int made = 0, shown = 0;
    double since = 0;
} g_times;

void trace(const NativeFrame &f, float when, bool shown, double game, double wait, double record, double present)
{
    static FILE *const out = getenv("HP2_PRESENTTRACE") ? fopen(getenv("HP2_PRESENTTRACE"), "w") : nullptr;
    if (!out) return;
    unsigned draws = 0, standing = 0;
    for (const NativeDraw &d : f.draws)
        if (d.target == 1 && d.count) draws++, standing += when < 1 && !d.has_mid;
    fprintf(out, "%.3f %d %u %.4f %.2f %.2f %.2f %.2f %.2f %u %u", seconds() * 1000, shown, f.number, when, game, wait, record, present, g_times.gpu_last, draws, standing);
    for (float v : f.trace) fprintf(out, " %.6g", v);
    fputc('\n', out);
}
void on_screen_at(uint32_t id, double world, double at)     // from Metal's own thread
{
    static FILE *const out = fopen((std::string(getenv("HP2_PRESENTTRACE")) + ".shown").c_str(), "w");
    if (out && at > 0) fprintf(out, "%u %.5f %.3f\n", id, world, at * 1000), fflush(out);
}
void log_second(const NativeFrame &f, int w, int h)
{
    Times &n = g_times;
    const double now = seconds();
    if (!n.since) n.since = now;
    if (now - n.since < 1) return;
    std::lock_guard<std::mutex> hold(n.mutex);
    if (g_log && n.made) {
        fprintf(g_hle_log, "native: %d frames in the last second, %d shown, window %dx%d, worst %.1f ms, t %.0f | gpu %.2f ms (max %.2f), %zu vertices, %zu draws, %zu passes\n",
                n.made, n.shown, w, h, n.longest, now, n.gpu / std::max(n.gpu_n, 1), n.gpu_most, f.strip_vertices + f.vertices.size(), f.draws.size(), g_slots[g_picture % PICTURES].draw_count);
        fprintf(g_hle_log, "native: cpu a frame: game %.2f ms (lists %.2f), wait for the gpu %.2f, recording %.2f\n", n.game / n.made, n.lists / n.made, n.wait / n.made, n.record / n.made);
    }
    n.gpu = n.gpu_most = n.game = n.lists = n.wait = n.record = n.longest = 0;
    n.gpu_n = n.made = n.shown = 0;
    n.since = now;
}

// ---- the window ----
CAMetalLayer *window_layer()
{
    static CAMetalLayer *layer;
    if (!layer) {
        layer = (__bridge CAMetalLayer *)host_metal_layer();
        if (!layer) return nil;
        layer.device = gpu::device();
        layer.pixelFormat = gpu::COLOUR;
        layer.maximumDrawableCount = 3;
        layer.framebufferOnly = getenv("HP2_OVERLAY_SHOT") == nullptr;      // a test's shot of the menu reads it
        CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        layer.colorspace = srgb;
        CGColorSpaceRelease(srgb);
        layer.opaque = YES;
    }
    const BOOL sync = settings.vsync != 0;
    if (layer.displaySyncEnabled != sync) layer.displaySyncEnabled = sync;
    return layer;
}

void wait_idle()                                        // till the GPU has every picture done
{
    for (int i = 0; i < PICTURES; i++) dispatch_semaphore_wait(g_free, DISPATCH_TIME_FOREVER);
    for (int i = 0; i < PICTURES; i++) dispatch_semaphore_signal(g_free);
}

// The strips' vertices. The game's thread gives each a place of its own till it empties the lot and starts again from the front:
// then the pictures still with the GPU read what is about to be written over.
void fill_cache(const NativeFrame &f)
{
    if (f.fresh_runs.empty()) return;
    if (f.fresh_runs.front().dst < g_cache_end) wait_idle();
    NativeVertex *const to = (NativeVertex *)g_cache.contents;
    for (const NativeFreshRun &r : f.fresh_runs) memcpy(to + r.dst, f.fresh.data() + r.src, r.count * sizeof(NativeVertex));
    g_cache_end = f.fresh_runs.back().dst + f.fresh_runs.back().count;
}
void size_cache(uint32_t was_short)
{
    size_t want = g_cache_room ? g_cache_room : CACHE_START;
    if (was_short && want < CACHE_MOST) want *= 2;
    if (want == g_cache_room) return;
    if (g_cache_room) fprintf(g_hle_log, "metal: the vertex cache grows to %zu MB\n", want * sizeof(NativeVertex) >> 20);
    g_cache = buffer(want * sizeof(NativeVertex));
    g_cache_room = want, g_cache_end = 0;
    g_cache_said = (uint32_t)want;
    g_native_epoch++;                                   // what the game's thread put there is gone
}

double g_last_picture;                                  // when the last one was handed over

// one picture of a frame, at `when` between the last frame and it; last: the frame's own
void draw_one(const NativeFrame &f, float when, bool last)
{
    @autoreleasepool {
        const double start = seconds();
        const double game = g_last_picture ? (start - g_last_picture) * 1000 : 0;
        dispatch_semaphore_wait(g_free, DISPATCH_TIME_FOREVER);
        const double free = seconds();
        Slot &s = g_slots[++g_picture % PICTURES];
        if (Parts::on()) g_parts[&s - g_slots].collect();
        room(s.vertices, f.vertices.size() * sizeof(NativeVertex));
        if (!f.vertices.empty()) memcpy(s.vertices.contents, f.vertices.data(), f.vertices.size() * sizeof(NativeVertex));
        room(s.lights, f.lights.size() * sizeof(NativeLight));
        if (!f.lights.empty()) memcpy(s.lights.contents, f.lights.data(), f.lights.size() * sizeof(NativeLight));
        room(s.draws, (f.draws.size() * 9 + f.casters.size() + 1) * sizeof(Draw));       // nine passes at most
        s.draw_count = 0;
        native_limit(NL_OWN_VERTS, f.vertices.size() * sizeof(NativeVertex), s.vertices.length);
        native_limit(NL_LIGHTS, f.lights.size(), s.lights.length / sizeof(NativeLight));
        native_limit(NL_TEXTURES, g_textures.size(), g_textures.size());

        id<MTLCommandBuffer> cb = [gpu::queue() commandBuffer];
        Painter p(f, s, cb, when, last);
        p.draw();
        const std::string shot = last ? shot_wanted(f.dumping) : "";
        if (!shot.empty()) {
            id<MTLTexture> whole = target(gpu::COLOUR, t.size.w, t.size.h);
            p.finish(whole, {0, 0, t.size.w, t.size.h}, false);
            shoot(cb, whole, shot, 'n'), shoot(cb, t.sphere, shot, 's'), shoot(cb, t.mirror, shot, 'r');
        }
        const double recorded = seconds();

        // the window last: what waits for the screen waits here
        id<CAMetalDrawable> drawable = nil;
        CAMetalLayer *const layer = window_layer();
        int w = 0, h = 0;
        host_view_pixels(w, h);
        if (layer && w > 0 && h > 0) drawable = [layer nextDrawable];
        if (drawable) {
            w = (int)drawable.texture.width, h = (int)drawable.texture.height;
            const float shape = 4.0f / 3.0f / (f.wide ? native_narrow() : 1.0f);
            p.finish(drawable.texture, picture::box_in(w, h, f.wide ? t.size.w : t.size.w43, t.size.h * 444 / 448, shape), true);
            overlay_present_metal((__bridge void *)cb, (__bridge void *)drawable.texture);      // the menu; it also takes its input here
            static const bool traced = getenv("HP2_PRESENTTRACE") != nullptr;
            const uint32_t number = g_picture;
            const double world = f.world_was > 0 && f.world_now > 0 ? f.world_was + (double)(f.world_now - f.world_was) * when : 0;
            [drawable addPresentedHandler:^(id<MTLDrawable> d) {
                const double at = d.presentedTime;          // 0: this one never reached the screen
                {
                    static double known;                    // where the system tells no times at all, a picture counts as it comes back
                    std::lock_guard<std::mutex> hold(g_meter_mutex);
                    const double now = CACurrentMediaTime();
                    if (at > 0) g_meter.shown(at), known = now;
                    else if (now - known > 1) g_meter.shown(now);
                }
                if (traced) on_screen_at(number, world, at);
            }];
            [cb presentDrawable:drawable];
        }
        [cb addCompletedHandler:^(id<MTLCommandBuffer> c) {
            {
                std::lock_guard<std::mutex> hold(g_times.mutex);
                // its own time: two pictures' work overlaps, and what the one before still had counts as that one's
                const double ms = (c.GPUEndTime - std::max(c.GPUStartTime, g_times.gpu_end)) * 1000;
                g_times.gpu_end = c.GPUEndTime;
                g_times.gpu += ms, g_times.gpu_last = ms, g_times.gpu_n++;
                g_times.gpu_most = std::max(g_times.gpu_most, ms);
            }
            if (c.error) {
                static std::atomic<int> told{0};
                if (told++ < 5) fprintf(stderr, "metal: a picture failed: %s\n", c.error.localizedDescription.UTF8String);
            }
            dispatch_semaphore_signal(g_free);
        }];
        [cb commit];
        if (!g_shots.empty()) {
            [cb waitUntilCompleted];
            for (const Shot &x : g_shots) write_bmp(x);
            g_shots.clear();
        }
        const double end = seconds();
        trace(f, when, drawable != nil, game, (free - start) * 1000, (recorded - free) * 1000, (end - recorded) * 1000);
        {
            std::lock_guard<std::mutex> hold(g_times.mutex);
            g_times.game += game, g_times.lists += f.list_ms, g_times.wait += (free - start) * 1000, g_times.record += (recorded - free) * 1000;
            if (g_last_picture) g_times.longest = std::max(g_times.longest, (end - g_last_picture) * 1000);
            g_times.made++, g_times.shown += drawable != nil;
        }
        g_last_picture = end;
        log_second(f, w, h);
    }
}

// ---- when the pictures are made ----
double g_due;                                           // the next one's time by the clock; 0: at once
// waits till then and sets the time of the one after
void wait_due(double period)
{
    double left = g_due - seconds();
    if (g_due <= 0 || left <= 0 || left > 0.05) {
        g_due = seconds() + period;                     // late, or the first: from now
        return;
    }
    if (left > 0.0015) std::this_thread::sleep_for(std::chrono::duration<double>(left - 0.001));
    while (seconds() < g_due) std::this_thread::yield();
    g_due += period;
}

// As many as the GPU makes in the sixtieth of a second the frame is shown for, each where the clock will have it; the frame itself is the last
void draw_unlimited(const NativeFrame &f)
{
    static double begin, took = 0.004;
    const double span = 1.0 / 60, now = seconds();
    if (now - begin > 2 * span || begin - now > span) begin = now;
    double at = 0;
    for (int i = 0; at < 1; i++) {
        const double start = seconds();
        at = std::max((start - begin + took) / span, at + 0.01);
        if (at >= 1 - took / span / 2 || i >= 64) at = 1;
        draw_one(f, (float)at, at >= 1);
        took = std::max(took * 0.9 + (seconds() - start) * 0.1, 0.0002);
    }
    begin += span;
}

void draw_frame(const NativeFrame &f)
{
    static picture::Places places;
    const int rate = f.doubled ? picture::rate_for(f.pictures, native_vk_screen_hz(), settings.vsync != 0) : 0;
    if (rate >= 1000) return draw_unlimited(f);
    if (!rate) {
        places.reset();
        if (f.world_now > 0) wait_due(1.0 / settings.race_steps());         // a race's frames at even times, not as they come
        else g_due = 0;
        return draw_one(f, 1, true);
    }
    const std::vector<double> &at = places.next(rate);
    for (size_t i = 0; i < at.size(); i++) {
        const bool last = i + 1 == at.size();
        // more than a picture late: left out, so the game is never held back. The frame's last is always drawn
        if (!last && g_due > 0 && seconds() > g_due + 1.0 / rate) {
            g_due += 1.0 / rate;
            continue;
        }
        wait_due(1.0 / rate);
        draw_one(f, (float)at[i], last);
    }
}
}   // namespace

// ---- the renderer as the rest sees it (native.h) ----
bool native_vk_draw(NativeFrame &frame)
{
    static bool ready, failed;
    for (NativeTexUpload &u : frame.uploads) g_waiting.push_back(std::move(u));     // the game's thread counts them as loaded, whatever comes of the frame
    frame.uploads.clear();
    if (failed) return false;
    if (!ready) {
        if (!host_metal_layer()) return false;          // no window yet
        if (!gpu::start()) {
            failed = true;
            return false;
        }
        ready = true;
    }
    @autoreleasepool {
        follow_window();
        if (!g_lines) return false;
        make_targets();
        size_cache(frame.cache_short);
        if (frame.epoch != g_native_epoch || frame.dyn_base != g_cache_room) return false;      // made for a cache that is no more
        fill_cache(frame);
        uploads();
        forget_textures(frame);
    }
    draw_frame(frame);
    return true;
}

uint32_t native_vk_cache_vertices() { return g_cache_said; }        // the game's thread

int native_vk_screen_hz() { return std::max(host_refresh_hz(), 0); }

bool native_vk_limits(int &aa, int &aniso)              // any thread
{
    aa = 4, aniso = 16;                                 // every Apple GPU
    return true;
}

void native_notice_saved() { g_note_until = seconds() + 1.5; }      // any thread

// The game's thread, for the sun's glare: the depth of the newest picture that is done. It is a frame or two old then; waiting for the
// last one would hold the game back for as long as the GPU takes.
bool native_vk_depth(const NativeDepthRect &r, uint32_t *out)
{
    std::lock_guard<std::mutex> hold(g_depth_mutex);
    const Slot *best = nullptr;
    size_t which = 0;
    bool best_done = false;
    for (const Slot &s : g_slots) {
        if (!s.number) continue;
        for (size_t i = 0; i < s.rects.size(); i++) {
            const NativeDepthRect &q = s.rects[i];
            if (q.x != r.x || q.y != r.y || q.w != r.w || q.h != r.h) continue;
            const bool done = s.commands.status >= MTLCommandBufferStatusCompleted;
            if (!best || (done && !best_done) || (done == best_done && s.number > best->number)) best = &s, which = i, best_done = done;
        }
    }
    if (!best) return false;
    if (!best_done) [best->commands waitUntilCompleted];
    const picture::Rect p = Painter::pixels_of(r, *best);
    const float *depth = (const float *)((const char *)best->depth.contents + best->places[which]);
    for (int y = 0; y < r.h; y++)
        for (int x = 0; x < r.w; x++) {
            const int px = std::clamp((int)(best->left + (r.x + x + 0.5f) * best->scale_x) - p.x, 0, p.w - 1);
            const int py = std::clamp((int)((r.y + y + 0.5f) * best->scale_y) - p.y, 0, p.h - 1);
            out[(size_t)y * r.w + x] = (uint32_t)(depth[(size_t)py * p.w + px] * 16777216.0f);
        }
    return true;
}
