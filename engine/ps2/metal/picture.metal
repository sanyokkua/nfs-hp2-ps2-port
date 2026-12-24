// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sanyokkua and contributors
//
// The PS2's drawing on Metal (docs/clean-room/P5a-picture.md): VU1's strips, the GS's pixels, and what is laid over a view.
// Compiled when the game starts: players have no Metal compiler. Every kind of draw is its own pipeline by the constants below,
// so a pixel pays only for what its draw does.
#include <metal_stdlib>
using namespace metal;

// ---- shared with picture.mm (PictureTypes there) ----
struct Vertex {
    packed_float3 at;
    uchar4 colour;
    packed_float2 st;
    char4 normal;           // xyz: 127 is 1; w: K, or a particle's corner
    float w;                // 1 / Q
};
struct Draw {
    float4x4 clip;
    float2 scroll;
    float2 snap;            // half the target in GS pixels; 0: not on the GS's grid
    float factor;           // the blend's fixed factor
    float lod_scale;        // 2 ^ L
    int light;
    uint sampling;          // SAMPLE_* below, the last level from bit 8
    int mid;                // the copy of the vertices halfway from the last frame: so many further on
    float when;             // the picture's place between the last frame (0) and this one (1)
    float2 spare;
};
struct Cover {              // a pass over a view
    float4x4 to;
    float4 rect, colour, view;
    float2 size, origin, scale;
    float low, high, texel, level;
    int row, mode;
};

constant uint SAMPLE_REPEAT_S = 1, SAMPLE_REPEAT_T = 2, SAMPLE_MAG = 4, SAMPLE_MIN = 8, SAMPLE_MIP = 16;

// ---- what kind of draw a pipeline is for ----
constant int kPass [[function_constant(0)]];            // 0 the strip, 1 the road's shine, 2 the sphere map
constant int kTexel [[function_constant(1)]];           // 0 no texture, 1 the GPU's filter at the GS's level, 2 the GS's own sums, 3 anisotropic
constant int kFunction [[function_constant(2)]];        // TFX: 0 modulate, 1 decal, 2 highlight, 3 highlight2
constant bool kAlphaTest [[function_constant(3)]];
constant int kFactor [[function_constant(4)]];          // 0 none, 1 As, 2 fixed, 3 the target's alpha, 4 As for the target's alpha alone
constant bool k16Bit [[function_constant(5)]];
constant bool kLit [[function_constant(6)]];
constant bool kRoad [[function_constant(7)]];
constant bool kGloss [[function_constant(8)]];
constant int kShape [[function_constant(9)]];           // 0 strips and 2D, 1 the GPU's own particles, 2 the game's as sprites with a corner
constant bool kBall [[function_constant(10)]];          // drawn as a ball of smoke
constant bool kOwnMap [[function_constant(11)]];        // the showroom's sphere map: 32 bits with an alpha of its own
constant bool kSamples [[function_constant(12)]];       // shadows on a picture of samples: once a pixel where they all lie on one surface,
constant bool kEdges [[function_constant(13)]];         // and by the sample where they do not
constant bool kEachSample = kSamples && kEdges;

constant bool kReadsLight = kLit || kRoad || kPass == 2;
constant bool kHasTexture = kTexel != 0;

struct Strip {
    float4 at [[position, invariant]];
    float inside [[clip_distance]] [1];
    float4 colour [[center_no_perspective]];
    float2 st;
    float k;
    float4 ball;                        // where in the sprite, -1..1; how far its middle is and its radius, metres (0: no ball)
    float4 cam [[flat]];                // Z / W at d metres: (x d + y) / (z d + w)
    float2 cam2 [[flat]];               // Z / W is 2 + depth times x; the nearest the view shows, metres
    float2 number [[flat]];             // the blend's factor, 2 ^ L
    uint sampling [[flat]];
};
// the same as a pixel gets it (the clipping is over)
struct StripIn {
    float4 at [[position]];
    float4 colour [[center_no_perspective]];
    float2 st;
    float k;
    float4 ball;                        // where in the sprite, -1..1; how far its middle is and its radius, metres (0: no ball)
    float4 cam [[flat]];                // Z / W at d metres: (x d + y) / (z d + w)
    float2 cam2 [[flat]];               // Z / W is 2 + depth times x; the nearest the view shows, metres
    float2 number [[flat]];             // the blend's factor, 2 ^ L
    uint sampling [[flat]];
};

// VU1's fast power: the float's bits as a number, scaled and moved
static float vu_pow(float x, float p, float b) { return as_type<float>(int(float(as_type<int>(x)) * p + b)); }
static float vu_inverse_root(float x) { return vu_pow(x, -0.5, as_type<float>(0x4ebe6189)); }

// the GS's depth of Z / W: 28 of the float's bits, shifted by the target's scale
static float gs_depth(float zw, int shift) { return float((as_type<int>(zw) & 0x0fffffff) >> shift & 0xffffff) / 16777216.0; }

// A ball is tested against the depth at its front: at its middle the ground would still cut it
static float ball_front(float4 cam, float nearest, float middle, float radius, int shift, float z)
{
    const float front = max(middle - radius * smoothstep(0.15, 0.6, radius), nearest);
    const float under = cam.z * front + cam.w;
    if (!(abs(under) > 1e-20)) return z;
    return max(gs_depth(clamp((cam.x * front + cam.y) / under, 2.0, 3.9999995), shift), z);
}

static float4x4 between(const device float4 *was, const device float4 *now, float f)
{
    return float4x4(mix(was[0], now[0], f), mix(was[1], now[1], f), mix(was[2], now[2], f), mix(was[3], now[3], f));
}
static float4x4 rows_at(const device float4 *q) { return float4x4(q[0], q[1], q[2], q[3]); }

// ---- the GPU's own particles: Particles, High ----
// A vertex is a particle at its birth and one corner of its sprite: st.x the clock then (16 bits of 1/1024 s), st.y its life; normal
// its direction, K the corner; w its speed (128 is 1 m/s); colour: its angle (2 bytes), its share of the car's way, its cell.
struct Emitter {                        // the block's quads, twice where a frame before is kept
    float4 clip_was[4], screen_was[4], ahead_was;
    float4 clip_now[4], screen_now[4], ahead_now;
    float4 colour[4], size_spin[4];     // cubics of the age
    float4 image;                       // the lens a step before and now, the most pixels, the far limit
    float4 nature;                      // life, gravity, drag, how much narrower on a wide picture
    float4 clock;                       // a frame before, ticks since, the sheet's ticks a cell, its cells less one
    float4 sheet;                       // powers of two across and down, the depth's shift, K
    float4 way_was, way_now;            // the car's way; w: a turn's unit, a quarter turn
    float4 steps;                       // where their lengths are, how many, how many of this frame, 1 / 127
    float4 share;
};

static Strip hidden()
{
    Strip o = {};
    o.at = float4(-2, -2, 0, 1);
    return o;
}

static Strip particle(Vertex v, constant Draw &d, const device float4 *quads)
{
    const device Emitter &e = *(const device Emitter *)(quads + d.light * 22);
    const float f = d.when, life = v.st[1];
    const float whole_age = fmod(e.clock.x + e.clock.y - v.st[0] + 65536.0, 65536.0);
    if (whole_age > 60000.0) return hidden();           // not born yet
    const float age = whole_age - (1.0 - f) * e.clock.y;
    if (age < 0.0 || age >= life) return hidden();

    // the steps it has lived through, the latest first in the table
    const int table = int(e.steps.x), have = int(e.steps.y), fresh = int(e.steps.z);
    const auto length_of = [&](int i) { return have > 0 ? quads[table + (min(i, have - 1) >> 2)][min(i, have - 1) & 3] : 1.0f / 60.0f; };
    int steps = 0;
    for (float ticks = 0.0; ticks + 0.5 < whole_age && steps < 4096; steps++) ticks += max(trunc(length_of(steps) * 1024.0), 1.0);
    float3 place = float3(v.at), before = place, toward = float3(v.normal.xyz);
    float speed = v.w;
    for (int i = steps - 1; i >= 0; i--) {
        if (i == fresh - 1) before = place;
        const float dt = length_of(i);
        float3 velocity = toward * (speed / 128.0 * e.steps.w);
        const float3 pull = -sign(velocity) * e.nature.z * velocity * velocity - float3(0, 0, e.nature.y);
        velocity += pull * dt;
        place += velocity * dt;
        const float fast = length(velocity);
        speed = float(int(fast * 128.0) & 0xffff);          // the game keeps a word and three bytes
        toward = fast > 0.0 ? trunc(velocity * (1.0 / fast) * 127.0) : float3(0);
    }
    if (fresh == 0) before = place;
    const int4 c = int4(v.colour);
    place = mix(before, place, f) + mix(e.way_was.xyz, e.way_now.xyz, f) * (float(c.z) * e.share.x);

    const float4 p = float4(place, 1);
    const float4 seen = between(e.clip_was, e.clip_now, f) * p;
    if (!(abs(seen.z) <= abs(seen.w))) return hidden();
    const float4 ahead = mix(e.ahead_was, e.ahead_now, f);
    const float metres = dot(ahead, p);
    const float4x4 screen = between(e.screen_was, e.screen_now, f);
    const float4 s = screen * p;
    if (s.w == 0.0) return hidden();
    const float3 middle = s.xyz / s.w;
    if (!(abs(middle.x) < 16384.0 && abs(middle.y) < 16384.0)) return hidden();

    const float t = 1.0 - (life - age) / 1024.0 / e.nature.x;
    const float4 cubic = float4(t * t * t, t * t, t, 1);
    const float4 size_spin = rows_at(e.size_spin) * cubic;
    const float lens = mix(e.image.x, e.image.y, f);
    const float pixels = min(size_spin.x > 0.0 ? size_spin.x * lens / metres : 0.0, e.image.z);
    if (!(pixels > 1.0) || !(metres < e.image.w)) return hidden();

    // the sprite's corner, turned by its angle
    const int which = int(v.normal.w), angle = c.x | c.y << 8;
    const int spin = abs(size_spin.y) < 2.0e9 ? int(size_spin.y) & 0xffff : 0;
    const int turn = (angle & 1 ? angle - spin : angle + spin) & 0xffff;
    const float2 side = float2(which & 1 ? 1 : -1, which & 2 ? 1 : -1);
    float2 off = side * pixels;
    if (turn) {
        const float a = float(turn) * e.way_was.w, sn = sin(a), cs = sin(a + e.way_now.w);
        off = float2(cs * off.x - sn * off.y, sn * off.x + cs * off.y);
    }
    off *= float2(0.5 * e.nature.w, 0.4375);

    Strip o = {};
    const int shift = int(e.sheet.z);
    const float z = gs_depth(middle.z, shift);
    o.at = d.clip * float4(middle.xy + off, z, 1);
    o.k = e.sheet.w / 16.0;
    o.colour = floor(clamp(rows_at(e.colour) * cubic, 0.0, 255.0));
    const int period = int(e.clock.z), across = int(e.sheet.x), down = int(e.sheet.y);
    const int cell = period > 0 ? (c.w + int(life) / period - (int(life) - int(age)) / period) & int(e.clock.w) : c.w;
    o.st = (float2(cell & ((1 << across) - 1), cell >> across & ((1 << down) - 1)) + float2(which & 1, which >> 1 & 1)) / float2(1 << across, 1 << down);

    // The screen's Z and W go by the distance ahead alone, as any projection's: so the depth buffer gives distances back
    const float3 lean = abs(ahead.xyz);
    const int axis = lean.x >= lean.y && lean.x >= lean.z ? 0 : lean.y >= lean.z ? 1 : 2;
    if (lean[axis] > 1e-12 && d.clip[2][2] > 0.0) {
        const float kz = screen[axis].z / ahead[axis], kw = screen[axis].w / ahead[axis];
        o.cam = float4(kz, screen[3].z - kz * ahead.w, kw, screen[3].w - kw * ahead.w);
        const float nearest = 4.0 * o.cam.z - o.cam.x;
        o.cam2 = float2(64.0 / d.clip[2][2], abs(nearest) > 1e-20 ? max((o.cam.y - 4.0 * o.cam.w) / nearest, 0.0) : 0.0);
        o.ball = float4(side, metres, 0.5 * pixels * metres / lens);
        if (kBall) o.at.z = ball_front(o.cam, o.cam2.y, metres, o.ball.w, shift, z) * d.clip[2][2] + d.clip[3][2];
    }
    return o;
}

// (discard_fragment() alone does not end a shader: what comes after it is still worked out, so each is a return)

// ---- the strips ----
vertex Strip strip_vertex(uint id [[vertex_id]], uint which [[instance_id]], const device Vertex *vertices [[buffer(0)]],
                          constant Draw *draws [[buffer(1)]], const device float4 *quads [[buffer(2)]])
{
    constant Draw &d = draws[which];
    const Vertex v = vertices[id];
    Strip o = {};
    if (kShape == 1) {
        o = particle(v, d, quads);
    } else {
        const float3 own = float3(v.at);
        const float3 place = d.mid ? mix(float3(vertices[int(id) + d.mid].at), own, 2.0 * d.when - 1.0) : own;
        const bool sprite = kShape == 2 && d.light >= 0;
        o.at = d.clip * float4(place, 1) * (sprite ? 1.0f : v.w);
        if (sprite && d.clip[2][2] > 0.0) {
            // the game's particle: how far its middle is, from its own depth and the view's numbers
            const float4 cam = quads[d.light * 22], more = quads[d.light * 22 + 1];     // more: the nearest, 2 ^ (shift + 2), the shift
            const float zw = 2.0 + place.z * more.y, under = zw * cam.z - cam.x;
            const float metres = abs(under) > 1e-20 ? (cam.y - zw * cam.w) / under : 0.0;
            if (metres > 0.0 && v.w > 0.0) {
                o.cam = cam;
                o.cam2 = float2(64.0 / d.clip[2][2], more.x);
                o.ball = float4(float2(v.normal.xy) / 127.0, metres, v.w);
                if (kBall) o.at.z = ball_front(cam, more.x, metres, v.w, int(more.z), place.z) * d.clip[2][2] + d.clip[3][2];
            }
        }
        if (d.snap.x > 0.0 && o.at.w > 0.0) {               // the GS's sixteenths of a pixel
            const float2 px = floor((o.at.xy / o.at.w + 1.0) * d.snap * 16.0 + 0.5) / 16.0;
            o.at.xy = (px / d.snap - 1.0) * o.at.w;
        }
        o.k = float(v.normal.w) / 16.0;
        float4 colour = float4(v.colour);
        o.st = float2(v.st) + (kPass == 2 ? float2(0) : d.scroll);
        if (kReadsLight && d.light >= 0) {
            const device float4 *q = quads + d.light * 22;
            const float4 nature = q[18], diffuse = q[19], specular = q[20], gloss = q[21];
            const float3 n = max(float3(v.normal.xyz) / 127.0, -1.0), seen = own - q[12].xyz;
            float3 r = seen - n * (2.0 * dot(seen, n));
            r *= vu_inverse_root(dot(r, r));
            const float3 to_light = q[4].xyz * n.x + q[5].xyz * n.y + q[6].xyz * n.z;
            const float3 to_shine = max(q[4].xyz * r.x + q[5].xyz * r.y + q[6].xyz * r.z, float3(nature.z));
            const float2 power = kGloss ? gloss.xy : nature.xy;
            float3 lit = colour.rgb;
            if (kLit) {
                const float3 share = max(to_light, 0.0);
                float3 sum = q[3].xyz;
                float alpha = q[3].w, first = 0;
                for (int i = 0; i < 3; i++) {
                    const float shine = vu_pow(to_shine[i], power.x, power.y);
                    if (i == 0) first = shine;
                    sum += q[i].xyz * (diffuse.xyz * share[i] + specular.xyz * shine);
                    alpha += q[i].w * share[i];
                }
                lit = floor(clamp(sum * (1.0 + (colour.rgb - 255.0) * nature.w), 0.0, 255.0));
                colour = float4(lit, floor(clamp(kGloss ? gloss.z + gloss.w * first : alpha, 0.0, 255.0)));
            }
            if (kRoad) colour.a = floor(clamp(gloss.z + gloss.w * vu_pow(to_shine.x, gloss.x, gloss.y), 0.0, 255.0));
            if (kPass == 2) {
                const float3 turn = float3(-1, 1, -1);
                const float3 m = q[14].xyz * turn * r.x + q[15].xyz * turn * r.y + q[16].xyz * turn * r.z, h = m + float3(0, 0, 1);
                o.st = m.xy * vu_inverse_root(dot(h, h)) * 0.5 + 0.5;
                colour = float4(kGloss ? lit : float3(128), float(int(diffuse.w + specular.w * m.z) & 255));
            }
        }
        o.colour = colour;
    }
    o.inside[0] = o.at.z;
    o.at.y = -o.at.y;                                       // the GS counts lines down, Metal's clip space up
    o.number = float2(d.factor, d.lod_scale);
    o.sampling = d.sampling;
    return o;
}

// The GS's sums, whole numbers held in floats
static float4 gs_texel(texture2d<float> tex, uint how, int level, int2 at, int2 size)
{
    at.x = how & SAMPLE_REPEAT_S ? at.x & (size.x - 1) : clamp(at.x, 0, size.x - 1);
    at.y = how & SAMPLE_REPEAT_T ? at.y & (size.y - 1) : clamp(at.y, 0, size.y - 1);
    float4 t = floor(tex.read(uint2(at), level) * 255.0 + 0.5);
    if (kPass == 2 && !kOwnMap) t.rgb = floor(t.rgb / 8.0) * 8.0;       // the game's map keeps 5 bits
    return t;
}
static float4 gs_level(texture2d<float> tex, uint how, int level, float2 uv, bool linear)
{
    const int2 size = int2(tex.get_width(level), tex.get_height(level));
    uv /= float(1 << level);
    if (!linear) return gs_texel(tex, how, level, int2(floor(uv)), size);
    uv -= 0.5;
    const float2 whole = floor(uv), w = floor((uv - whole) * 256.0) / 256.0;
    const int2 i = int2(whole);
    const float4 a = gs_texel(tex, how, level, i, size), b = gs_texel(tex, how, level, i + int2(1, 0), size);
    const float4 c = gs_texel(tex, how, level, i + int2(0, 1), size), d = gs_texel(tex, how, level, i + int2(1, 1), size);
    const float4 top = a + floor((b - a) * w.x), bottom = c + floor((d - c) * w.x);
    return top + floor((bottom - top) * w.y);
}
static float4 gs_sample(texture2d<float> tex, uint how, float2 st, float level)
{
    const float2 uv = st * float2(tex.get_width(), tex.get_height());
    const int last = int(how >> 8);
    const bool small = how & SAMPLE_MIN;
    if (level <= 0.0) return gs_level(tex, how, 0, uv, how & SAMPLE_MAG);
    if (last == 0) return gs_level(tex, how, 0, uv, small);
    if (!(how & SAMPLE_MIP)) return gs_level(tex, how, min(int(level + 0.5), last), uv, small);
    const int l = min(int(level), last);
    const float4 t = gs_level(tex, how, l, uv, small);
    if (l == last) return t;
    return t + floor((gs_level(tex, how, l + 1, uv, small) - t) * (floor((level - float(l)) * 256.0) / 256.0));
}

// how much of the ball lies in front of what the picture has behind it
static float ball_share(StripIn in, depth2d<float> behind_it)
{
    if (!(in.ball.w > 0.0)) return 1.0;
    const float zw = 2.0 + behind_it.read(uint2(in.at.xy)) * in.cam2.x, under = zw * in.cam.z - in.cam.x;
    float behind = abs(under) > 1e-20 ? (in.cam.y - zw * in.cam.w) / under : 1e9;
    if (!(behind > 0.0)) behind = 1e9;
    const float out = dot(in.ball.xy, in.ball.xy), half_thick = in.ball.w * sqrt(max(1.0 - out, 0.0625));
    float share = saturate((behind - in.ball.z + half_thick) / (2.0 * half_thick));
    share *= saturate((in.ball.z - in.cam2.y) / in.ball.w);         // thins out as the camera comes into it
    share *= 1.0 - smoothstep(0.7, 1.0, sqrt(out));                 // and has no corners
    return mix(1.0, share, smoothstep(0.15, 0.6, in.ball.w));       // small ones (sparks, stones) stay flat
}

static float4 strip_pixel(StripIn in, texture2d<float> tex, sampler filter, depth2d<float> behind_it)
{
    const float4 c = floor(in.colour + 0.01);
    float3 rgb = c.rgb;
    float a = c.a;
    if (kHasTexture) {
        const float level = kPass == 2 ? 0.0 : log2(1.0 / in.at.w) * in.number.y + (kPass == 0 ? in.k : 0.0);
        float4 t;
        if (kTexel == 3) {
            t = tex.sample(filter, in.st) * 255.0;
        } else if (kTexel == 2) {
            t = gs_sample(tex, in.sampling, in.st, level);
        } else {
            // (never past the game's own last level: the anisotropic filter's textures have more)
            t = floor(tex.sample(filter, in.st, metal::level(min(level, float(in.sampling >> 8)))) * 255.0 + 0.0625);
            // near the alpha test's edge the filter's rounding would show: the GS's own sums there
            if (kAlphaTest && abs(floor(a * t.a / 128.0) - 48.0) < 6.0) t = gs_sample(tex, in.sampling, in.st, level);
        }
        if (kPass == 2 && !kOwnMap) t.a = 128.0;
        const float3 product = floor(c.rgb * t.rgb / 128.0);
        if (kFunction == 1) {
            rgb = t.rgb, a = t.a;
        } else if (kFunction >= 2) {
            rgb = min(product + c.a, 255.0);
            a = kFunction == 2 ? min(t.a + c.a, 255.0) : t.a;
        } else {
            rgb = min(product, 255.0);
            a = min(floor(c.a * t.a / 128.0), 255.0);
        }
    }
    if (kAlphaTest && a <= 48.0) return discard_fragment(), float4(0);
    if (k16Bit) {
        rgb = floor(rgb / 8.0 + 1e-3) * 8.0;
        if (kFactor == 0 || kFactor == 4) a = 128.0;                // what is drawn there sets the alpha bit
    }
    switch (kFactor) {
    case 0: return float4(rgb, a) / 255.0;
    case 3: return float4(rgb / 256.0, 0);                          // Cs Ad is half of it: drawn twice
    case 4: return float4(rgb / 255.0, min(a / 128.0, 1.0));
    }
    float f = kFactor == 1 ? a / 128.0 : in.number.x;               // may pass 1: the colour takes it whole
    if (kBall) f *= ball_share(in, behind_it);
    return float4(max(rgb * f - 0.49, 0.0) / 255.0, min(f, 1.0));   // the GS cuts, the blender rounds
}

fragment float4 strip_fragment(StripIn in [[stage_in]], texture2d<float> tex [[texture(0), function_constant(kHasTexture)]],
                               depth2d<float> behind_it [[texture(1), function_constant(kBall)]], sampler filter [[sampler(0)]])
{
    return strip_pixel(in, tex, filter, behind_it);
}

// ---- the sphere map: a view laid on by its grid, with the GS's sums on 5 bits; the map so far is the tile's own colour ----
struct Fold {
    float4 at [[position]];
    float2 uv;
};
vertex Fold fold_vertex(uint id [[vertex_id]], const device float4 *grid [[buffer(0)]])
{
    const float4 v = grid[id];
    return {float4(v.x * 2.0 - 1.0, 1.0 - v.y * 2.0, 0, 1), v.zw};
}
static int4 fold_texel(texture2d<float> view, int2 at)
{
    at = clamp(at, int2(0), int2(view.get_width(), view.get_height()) - 1);
    const float4 t = view.read(uint2(at));
    return int4(int3(t.rgb * 255.0 + 0.5) / 8 * 8, t.a > 0.25 ? 128 : 0);
}
fragment float4 fold_fragment(Fold in [[stage_in]], float4 under [[color(0)]], texture2d<float> view [[texture(0)]], constant int &linear [[buffer(0)]])
{
    float2 uv = in.uv * float2(view.get_width(), view.get_height());
    int4 c;
    if (linear) {
        uv -= 0.5;
        const float2 whole = floor(uv);
        const int2 i = int2(whole), w = int2((uv - whole) * 256.0);
        const int4 a = fold_texel(view, i), b = fold_texel(view, i + int2(1, 0)), e = fold_texel(view, i + int2(0, 1)), g = fold_texel(view, i + int2(1, 1));
        const int4 top = a + ((b - a) * w.x >> 8), bottom = e + ((g - e) * w.x >> 8);
        c = top + ((bottom - top) * w.y >> 8);
    } else {
        c = fold_texel(view, int2(floor(uv)));
    }
    const int3 cs = c.rgb * 96 >> 7, cd = int3(under.rgb * 255.0 + 0.5);
    const int3 o = ((cs - cd) * (64 * c.a >> 7) >> 7) + cd;
    return float4(float3(o / 8 * 8) / 255.0, 1);
}

// ---- over a whole view ----
struct Whole {
    float4 at [[position]];
};
vertex Whole whole_vertex(uint id [[vertex_id]]) { return {float4(float2(id & 1, id >> 1) * 4.0 - 1.0, 0, 1)}; }

// fog, by the depth's high bytes
fragment float4 fog_fragment(Whole in [[stage_in]], constant Cover &u [[buffer(0)]], depth2d<float> depth [[texture(0)]], constant uchar4 *palette [[buffer(1)]])
{
    const float z = depth.read(uint2(in.at.xy)) * 16777216.0;
    const float4 p = float4(palette[z > 65535.0 ? 255 : int(z) >> 8]);
    const float a = min(p.a / 128.0, 1.0);
    return float4(max(p.rgb * a - 0.49, 0.0) / 255.0, a);
}
fragment float4 grey_fragment(Whole in [[stage_in]], float4 under [[color(0)]]) { return float4(under.ggg, under.a); }

constexpr sampler smooth_clamp(filter::linear, mip_filter::linear, address::clamp_to_edge);

// depth of field: the picture blurred as the GS's half-size copy blurs it, a Gaussian of 1.41 GS pixels, by the palette's amount
fragment float4 blur_fragment(Whole in [[stage_in]], constant Cover &u [[buffer(0)]], depth2d<float> depth [[texture(0)]],
                              texture2d<float> scene [[texture(1)]], constant uchar4 *palette [[buffer(1)]])
{
    const float z = depth.read(uint2(in.at.xy)) * 16777216.0;
    const int i = z > 65535.0 ? 255 : int(z) >> 8;
    const float amount = mix(float(palette[i].a), float(palette[min(i + 1, 255)].a), z > 65535.0 ? 0.0 : fract(z / 256.0));
    const float a = min(amount / 128.0, 1.0);
    float3 sum = 0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            const float2 at = clamp(in.at.xy + float2(x, y) * 1.3208 * u.scale, u.rect.xy + 0.5, u.rect.zw - 0.5);
            sum += scene.sample(smooth_clamp, at / u.size, level(u.level)).rgb * (x ? 0.3482 : 0.3036) * (y ? 0.3482 : 0.3036);
        }
    return float4(sum * a, a);
}

// with MSAA: an effect was drawn on the resolved picture, back into its samples
fragment float4 restore_fragment(Whole in [[stage_in]], texture2d<float> scene [[texture(0)]]) { return scene.read(uint2(in.at.xy)); }

// a pixel's place by its depth, in the space the matrix leads to; far off where nothing is drawn
static float3 place_of(constant Cover &u, float2 pixel, float d)
{
    const float4 h = u.to * float4((pixel - u.view.xy) / u.view.zw * 2.0 - 1.0, d, 1);
    return d > 0.0 && h.w != 0.0 ? h.xyz / h.w : float3(1e9);
}

// ---- ambient occlusion, at every second pixel ----
static float3 ao_place(constant Cover &u, depth2d<float> depth, int2 c)
{
    c = clamp(c, int2(0), int2(depth.get_width(), depth.get_height()) - 1);
    return place_of(u, float2(c) + 0.5, depth.read(uint2(c)));
}
fragment float4 occlusion_fragment(Whole in [[stage_in]], constant Cover &u [[buffer(0)]], depth2d<float> depth [[texture(0)]])
{
    const int2 c = int2(in.at.xy * 2.0);
    const float3 here = ao_place(u, depth, c);
    if (here.x > 1e8) return 0;
    // the surface, by the nearer neighbour on each side: at an edge the other is something else's
    const float3 right = ao_place(u, depth, c + int2(1, 0)) - here, left = here - ao_place(u, depth, c - int2(1, 0));
    const float3 below = ao_place(u, depth, c + int2(0, 1)) - here, above = here - ao_place(u, depth, c - int2(0, 1));
    const float across = min(dot(right, right), dot(left, left));
    float3 n = cross(dot(right, right) < dot(left, left) ? right : left, dot(below, below) < dot(above, above) ? below : above);
    const float size = length(n), far = 1.0 - smoothstep(50.0, 90.0, length(here));
    if (!(size > 1e-12 && size < 1e12) || far <= 0.0) return 0;
    n /= dot(n, here) > 0.0 ? -size : size;
    const float reach = clamp(u.rect.x / max(sqrt(across), 1e-5), 3.0, 72.0);
    const int2 cell = int2(in.at.xy) & 3;
    const float turn = float((cell.x + cell.y * 4) * 7 & 15) * (M_PI_F / 8.0);
    float lost = 0.0;
    for (int i = 0; i < 10; i++) {
        const float angle = turn + float(i) * 2.3999632;
        const float3 v = ao_place(u, depth, c + int2(rint(float2(cos(angle), sin(angle)) * reach * (float(i) + 0.5) / 10.0))) - here;
        const float d2 = dot(v, v);
        if (d2 > 1e-8 && d2 < 1e10) lost += max(dot(n, v) * rsqrt(d2) - 0.08, 0.0) * max(1.0 - d2 / (u.rect.x * u.rect.x), 0.0);
    }
    return saturate(lost * 0.36) * far;
}
fragment float4 occlusion_over_fragment(Whole in [[stage_in]], constant Cover &u [[buffer(0)]], depth2d<float> depth [[texture(0)]], texture2d<float> shade [[texture(1)]])
{
    const int2 last = int2(depth.get_width(), depth.get_height()) - 1, most = int2(shade.get_width(), shade.get_height()) - 1;
    const float own = depth.read(uint2(in.at.xy));
    if (own <= 0.0) return discard_fragment(), float4(0);
    const int2 base = int2(floor(in.at.xy / 2.0 - 0.5)) - 1;
    float sum = 0.0, weights = 0.0;
    for (int i = 0; i < 16; i++) {
        const int2 q = clamp(base + int2(i & 3, i >> 2), int2(0), most);
        const float apart = abs(depth.read(uint2(clamp(q * 2 + 1, int2(0), last))) - own) / max(own, 1e-7);
        const float w = 1.0 / (1.0 + apart * apart * 4.0e4);        // half a percent apart is another surface
        sum += w * shade.read(uint2(q)).r, weights += w;
    }
    const float a = sum / weights * u.rect.y;
    if (!(a > 0.004)) return discard_fragment(), float4(0);
    return float4(0, 0, 0, a);
}

// ---- shadows by the picture's depth ----
struct SceneDepth {
    depth2d<float> flat;
    depth2d_ms<float> samples;
    uint sample;
    int2 size() const { return kSamples ? int2(samples.get_width(), samples.get_height()) : int2(flat.get_width(), flat.get_height()); }
    float at(int2 c) const
    {
        c = clamp(c, int2(0), size() - 1);
        return kSamples ? samples.read(uint2(c), sample) : flat.read(uint2(c));
    }
    // The pixel's depth; false: the pixel is not this pass's. On a plane the four samples' depths, which lie evenly round the
    // middle, add up crosswise; two surfaces can do so by chance, but are further apart then
    bool here(int2 c, thread float &d) const
    {
        d = at(c);
        if (!kSamples) return true;
        const int count = samples.get_num_samples();
        float4 z = 0;
        for (int i = 0; i < 4; i++) z[i] = samples.read(uint2(c), min(i, count - 1));
        const float low = min(min(z.x, z.y), min(z.z, z.w)), high = max(max(z.x, z.y), max(z.z, z.w)), apart = high - low;
        const bool one = apart <= high * 0.003 || (count == 4 && apart <= high * 0.03 && abs(z.x + z.w - z.y - z.z) <= apart * 0.05);
        if (one == kEdges) return false;
        if (one) d = count == 4 ? dot(z, 0.25) : (z.x + z.y) * 0.5;
        return true;
    }
};
constant bool kNoSamples = !kSamples;
constant int kDiscTaps = 32, kSeekTaps = 16;
// the taps lie on a spiral, no two in a line with an edge
static float2 spiral(int i, int count)
{
    const float a = float(i) * 2.3999632;
    return float2(cos(a), sin(a)) * sqrt((float(i) + 0.5) / float(count));
}

// 1 where the surface lies as the ground plane does, 0 on a wall: the patch under a car is the ground's
static float lies_flat(constant Cover &u, SceneDepth depth, int2 c)
{
    const auto at = [&](int2 off) { return place_of(u, float2(c + off) + 0.5, depth.at(c + off)); };
    const float3 here = at(int2(0));
    const float3 right = at(int2(1, 0)) - here, left = here - at(int2(-1, 0)), below = at(int2(0, 1)) - here, above = here - at(int2(0, -1));
    const float3 dx = abs(right.z) < abs(left.z) ? right : left, dy = abs(below.z) < abs(above.z) ? below : above;
    const float3 n = cross(float3(dx.xy * u.rect.xy, dx.z), float3(dy.xy * u.rect.xy, dy.z));
    const float size = length(n);
    return size > 1e-20 && size < 1e15 ? abs(n.z) / size : 1.0;
}
fragment float4 patch_fragment(Whole in [[stage_in]], constant Cover &u [[buffer(0)]], depth2d<float> flat [[texture(0), function_constant(kNoSamples)]],
                               depth2d_ms<float> samples [[texture(2), function_constant(kSamples)]], texture2d<float> tex [[texture(1)]],
                               uint sample [[sample_id, function_constant(kEachSample)]])
{
    SceneDepth depth;
    if (kSamples) depth.samples = samples, depth.sample = kEachSample ? sample : 0; else depth.flat = flat;
    float d;
    if (!depth.here(int2(in.at.xy), d)) return discard_fragment(), float4(0);
    const float3 p = place_of(u, in.at.xy, d);
    if (!(all(p.xy >= 0.0) && all(p.xy <= 1.0) && p.z >= u.low && p.z <= u.high)) return discard_fragment(), float4(0);
    const float4 t = tex.sample(smooth_clamp, p.xy, level(0));
    float a = min(t.a * (255.0 / 128.0) * u.colour.a, 1.0) * smoothstep(u.low, u.low + 0.3, p.z) * (1.0 - smoothstep(u.high - 0.05, u.high, p.z));
    if (a > 0.0 && u.rect.x > 0.0) a *= smoothstep(0.45, 0.75, lies_flat(u, depth, int2(in.at.xy)));
    if (!(a > 0.0)) return discard_fragment(), float4(0);
    return float4(min(t.rgb * u.colour.rgb, 1.0) * a, a);
}
fragment float4 outline_fragment(Whole in [[stage_in]], constant Cover &u [[buffer(0)]], depth2d<float> flat [[texture(0), function_constant(kNoSamples)]],
                                 depth2d_ms<float> samples [[texture(2), function_constant(kSamples)]], depth2d<float> map [[texture(1)]],
                                 uint sample [[sample_id, function_constant(kEachSample)]])
{
    SceneDepth depth;
    if (kSamples) depth.samples = samples, depth.sample = kEachSample ? sample : 0; else depth.flat = flat;
    float d;
    if (!depth.here(int2(in.at.xy), d)) return discard_fragment(), float4(0);
    const float3 p = place_of(u, in.at.xy, d);
    if (!(all(p.xy > 0.0) && all(p.xy < 1.0) && p.z > 0.0 && p.z < 1.75)) return discard_fragment(), float4(0);
    const float2 size = float2(map.get_width(), map.get_height());
    const float cell = 1.0 / u.texel;
    const int2 corner = int2(u.rect.xy * size + 0.5), last = int2(int(cell + 0.5) - 1), glass = int2(0, int(size.y) / 2);
    const auto far_at = [&](int2 t) { return map.read(uint2(corner + clamp(t, int2(0), last))); };

    // how far the car is above this place, about it: the shadow's edge is as wide
    float most = 0.0, sum = 0.0, found = 0.0;
    for (int i = 0; i < kSeekTaps; i++) {
        const int2 t = clamp(int2(floor((p.xy + spiral(i, kSeekTaps) * u.low) * cell)), int2(0), last);
        float far = map.read(uint2(corner + t));
        most = max(most, far);
        if (far <= 0.0) {
            far = map.read(uint2(corner + t + glass));
            if (!(far > 0.0 && p.z > far + 0.006)) continue;
        }
        sum += far, found += 1.0;
    }
    if (found <= 0.0) return discard_fragment(), float4(0);
    const float wide = clamp((p.z - sum / found) * u.colour.r, u.high, u.low);

    constexpr sampler four(filter::nearest, address::clamp_to_edge);
    float body = 0.0, tint = 0.0;
    for (int i = 0; i < kDiscTaps; i++) {
        const float2 q = clamp(p.xy + spiral(i, kDiscTaps) * wide, u.texel, 1.0 - u.texel) * cell - 0.5;
        const int2 at = clamp(int2(floor(q)), int2(0), last - 1);
        const float2 w = saturate(q - float2(at));
        const float4 share = float4((1.0 - w.x) * w.y, w.x * w.y, w.x * (1.0 - w.y), (1.0 - w.x) * (1.0 - w.y));     // gather's order
        const float4 far = map.gather(four, (float2(corner + at) + 1.0) / size), car = float4(far > 0.0);
        body += dot(car, share);
        most = max(most, max(max(far.x, far.y), max(far.z, far.w)));
        if (dot(car, 1.0) < 3.5) {
            const float4 pane = map.gather(four, (float2(corner + at + glass) + 1.0) / size);
            tint += dot(float4(pane > 0.0) * float4(p.z > pane + 0.006) * (1.0 - car), share);
        }
    }
    // only behind the car's own surface on this ray: a plane between the four texels, else the furthest of them
    const float2 at4 = p.xy * cell - 0.5, w4 = fract(at4);
    const int2 i4 = int2(floor(at4));
    const float a = far_at(i4), b = far_at(i4 + int2(1, 0)), c = far_at(i4 + int2(0, 1)), e = far_at(i4 + int2(1, 1));
    const float furthest = max(max(a, b), max(c, e));
    const bool plane = min(min(a, b), min(c, e)) > 0.0 && abs(a + e - c - b) < 0.0006;
    const float surface = plane ? mix(mix(a, b, w4.x), mix(c, e, w4.x), w4.y) : furthest > 0.0 ? furthest : most;
    if (!(p.z > surface + 0.0012)) body = 0.0;
    const float shade = u.colour.a * (body + 0.6 * tint) / float(kDiscTaps) * (1.0 - smoothstep(1.0, 1.75, p.z));
    if (!(shade > 0.0)) return discard_fragment(), float4(0);
    return float4(0, 0, 0, shade);
}

// ---- the finished picture into the window ----
constant bool kScaled [[function_constant(20)]];
constant bool kGraded [[function_constant(21)]];
constant bool kDithered [[function_constant(22)]];
struct Finish {
    float4 box;             // the picture's place in the target, pixels: x, y, w, h
    float4 from;            // what of the picture goes there: x, y, w, h
    float2 size;            // the picture
    float brightness, contrast, gamma;
    float frame, grain;     // the noise's step; a GS line in the target's pixels
    float spare;
};
static float3 finish_at(texture2d<float> picture, constant Finish &u, float2 at)
{
    at = clamp(at, u.box.xy + 0.5, u.box.xy + u.box.zw - 0.5);
    const float2 p = u.from.xy + (at - u.box.xy) * u.from.zw / u.box.zw;
    float3 c = kScaled ? picture.sample(smooth_clamp, p / u.size, level(0)).rgb : picture.read(uint2(p)).rgb;
    if (kGraded) c = pow(saturate((c - 0.5) * u.contrast + 0.5 + u.brightness), 1.0 / u.gamma);
    return c;
}
static float noise(float2 p)
{
    float3 q = fract(float3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
fragment float4 finish_fragment(Whole in [[stage_in]], constant Finish &u [[buffer(0)]], texture2d<float> picture [[texture(0)]])
{
    const float2 at = in.at.xy;
    float3 c = finish_at(picture, u, at);
    if (kDithered) {
        // on a gradient, where all about the pixel is within a few steps of it, their mean; then a step's worth of noise
        const float n1 = noise(at + u.frame * 7.31), n2 = noise(at * 1.37 + 91.7 + u.frame * 3.17);
        const float2 o = float2(cos(n1 * 2.0 * M_PI_F), sin(n1 * 2.0 * M_PI_F)) * (3.0 + n2 * 13.0) * u.grain;
        const float3 a = finish_at(picture, u, at + o), b = finish_at(picture, u, at - o);
        const float3 d = finish_at(picture, u, at + float2(-o.y, o.x)), e = finish_at(picture, u, at + float2(o.y, -o.x));
        const float3 apart = max(max(abs(a - c), abs(b - c)), max(abs(d - c), abs(e - c)));
        if (max(apart.r, max(apart.g, apart.b)) < 3.5 / 255.0) c = (a + b + d + e) * 0.25;
        c += (n1 + n2 - 1.0) / 255.0;
    }
    return float4(c, 1);
}

// boxes of one colour: the FPS meter, the word after a save
struct Box {
    float4 at;              // x, y, w, h in pixels
    float4 colour;
};
struct BoxOut {
    float4 at [[position]];
    float4 colour [[flat]];
};
vertex BoxOut box_vertex(uint id [[vertex_id]], uint which [[instance_id]], constant Box *boxes [[buffer(0)]], constant float2 &size [[buffer(1)]])
{
    constant Box &b = boxes[which];
    const float2 p = (b.at.xy + b.at.zw * float2(id & 1, id >> 1)) / size;
    return {float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0, 1), b.colour};
}
fragment float4 box_fragment(BoxOut in [[stage_in]]) { return in.colour; }
