// SPDX-License-Identifier: MIT
// The reader of the game's draw lists: their nodes set a state, the strips and packets between become draws. And the frame around it: what the
// renderer needs of the game's memory at its end, the hand-over to the renderer's thread, what is laid over a view.
// Facts: docs/clean-room/P5b-display-lists.md, 3, 9, 10, 12, 15.
#include "lists.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "button_icons.h"
#include "gs_layout.h"
#include "controls.h"
#include "hardware.h"
#include "library.h"
#include "settings.h"
#include "steps.h"
#include "workers.h"

using namespace game;
using Original = void (*)(Ctx &);

namespace lists {
draw::Frame frame;
u32 frame_number;
Now now;

// ---- matrices ----
bool inverse(const Precise &m, Precise &out)            // by the 2 x 2 determinants of its upper and its lower half
{
    const auto pair = [&](int a, int b, int r, int s) { return m[a * 4 + r] * m[b * 4 + s] - m[b * 4 + r] * m[a * 4 + s]; };
    constexpr int SIDE[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};
    double up[6], down[6];                  // of the columns' first two numbers, and of their last two
    for (int i = 0; i < 6; i++) up[i] = pair(SIDE[i][0], SIDE[i][1], 0, 1), down[i] = pair(SIDE[i][0], SIDE[i][1], 2, 3);
    const double all = up[0] * down[5] - up[1] * down[4] + up[2] * down[3] + up[3] * down[2] - up[4] * down[1] + up[5] * down[0];
    if (all == 0) return false;
    const auto of = [&](int c, int r) { return m[c * 4 + r]; };
    const auto three = [&](int r, const double (&d)[6], int a, int b, int c, int ab, int ac, int bc) { return of(a, r) * d[bc] - of(b, r) * d[ac] + of(c, r) * d[ab]; };
    // row r of the inverse is column r of the cofactors: the three columns left when column r is out
    constexpr int LEFT[4][6] = {{1, 2, 3, 3, 4, 5}, {0, 2, 3, 1, 2, 5}, {0, 1, 3, 0, 2, 4}, {0, 1, 2, 0, 1, 3}};
    for (int r = 0; r < 4; r++) {
        const int *const l = LEFT[r];
        const double sign = (r % 2 ? -1 : 1) / all;
        out[r] = sign * three(1, down, l[0], l[1], l[2], l[3], l[4], l[5]);
        out[4 + r] = -sign * three(0, down, l[0], l[1], l[2], l[3], l[4], l[5]);
        out[8 + r] = sign * three(3, up, l[0], l[1], l[2], l[3], l[4], l[5]);
        out[12 + r] = -sign * three(2, up, l[0], l[1], l[2], l[3], l[4], l[5]);
    }
    return true;
}

float Target::depth_scale() const
{
    constexpr float WHOLE = 16777216;
    const float top = real(at + 0x74);
    return top > 0 && top < 1e6f ? WHOLE / top * 1.000001f : 1;         // a hair over: the 2D over a mirror lies at its very top
}
void Target::corner(u32 mode, float &x, float &y) const
{
    constexpr u32 XYOFFSET = 0x18;
    x = 2048 - (float)width() / 2, y = 2048 - (float)height() / 2;
    const u32 block = LW(at + 0x7C + (mode & 3) * 4);
    if (!block) return;
    for (u32 pair = block + 16; pair < block + 14 * 16; pair += 16) {
        if (LB(pair + 8) != XYOFFSET) continue;
        x = (float)LH(pair) / 16 + (float)left(), y = (float)LH(pair + 4) / 16 + (float)top();
        return;
    }
}

// ---- the state ----
namespace {
bool new_call_due, matrices_old;
Pack pack;
Matrix model;
int light = -1;
u32 light_of[2];                            // the context and the material `light` was made of

struct RendersPicture { u32 texture = 0; Target target{0}; } mirror, previous;

const Car *drawn_car;                       // of the last draw of strips
u32 drawn_flags;

void read_matrices()
{
    if (!matrices_old) return;
    matrices_old = false;
    pack = read<Pack>(now.pack_at), model = read<Matrix>(now.model_at);
}
void matrices_change()
{
    if (now.target && now.pack_at && now.model_at) matrices_old = new_call_due = true;
}
int light_now()
{
    if (!now.light_context || !now.light_material) return light = -1;
    if (light >= 0 && light_of[0] == now.light_context && light_of[1] == now.light_material) return light;
    light_of[0] = now.light_context, light_of[1] = now.light_material;
    draw::Light l;
    memcpy(l.q[0], host(now.light_context), 18 * 16), memcpy(l.q[18], host(now.light_material), 4 * 16);
    frame.lights.push_back(l);
    return light = (int)frame.lights.size() - 1;
}
RendersPicture picture_of(Target t)
{
    constexpr u32 TEXTURE_OF_TARGET = 0x105AA0;
    return {t ? call(TEXTURE_OF_TARGET, t.at) : 0, t};
}
}   // namespace

const Pack &pack_now() { return read_matrices(), pack; }
const float *model_now() { return read_matrices(), model.data(); }
void next_call_is_new() { new_call_due = true; }
u32 mirror_texture() { return mirror.texture; }
Target mirror_target() { return mirror.target; }
u32 previous_texture() { return previous.texture; }
Target previous_target() { return previous.target; }
bool named(u32 texture, const char *beginning) { return texture && !strncmp((const char *)host(texture + 8), beginning, strlen(beginning)); }
s8 level_of(u32 k) { return (s8)std::clamp((s32)(k << 20) >> 20, -127, 127); }       // 12 bits; past eight levels is the last one

void set_blend(draw::Call &d, u32 bits, u32 fixed)
{
    // (A - B) C + D, two bits each. A, B, D: the source, the target, zero. C: the source's alpha, the target's, FIX
    enum { SOURCE, TARGET, ZERO };
    const u32 a = bits & 3, b = bits >> 2 & 3, by = bits >> 4 & 3, plus = bits >> 6 & 3;
    d.blend = draw::OPAQUE;
    if (plus == TARGET) {
        if (a == b) d.blend = draw::BLEND_KEEP;
        else if (a == SOURCE && b == TARGET) d.blend = by == 1 ? draw::BLEND_OVER_BY_TARGET : draw::BLEND_ALPHA;
        else if (a == SOURCE && b == ZERO) d.blend = by == 1 ? draw::BLEND_ADD_BY_TARGET : draw::BLEND_ADD;
        else if (a == ZERO && b == SOURCE) d.blend = draw::BLEND_SUBTRACT;
    }
    d.blend_fix = by == 2 ? (float)fixed / 128 : -1;
}

draw::Call new_call()
{
    draw::Call d;
    const u32 t = now.texture;
    d.count = 0;
    now.target.rectangle(d.view);
    d.target = (u8)now.target.id();
    d.depth_test = now.target.tests_depth(), d.depth_write = now.mode & 2, d.alpha_test = !(now.mode & 1);
    if (!t) return d;
    d.tfx = LB(t + 0x4E), d.lod_l = LB(t + 0x71);
    set_blend(d, LB(t + 0x76), LB(t + 0x77));
    if (const u32 kind = LB(t + 0x79)) {    // it scrolls, in steps or evenly
        const float step = real(t + 0x84);
        float time = real(gp() - 32704) * (float)(s32)LW(gp() - 19576);
        if (kind == 2 && step != 0) time = std::trunc(time / step);
        const float s = time * real(t + 0x7C), v = time * real(t + 0x80);
        d.scroll_s = s - std::trunc(s), d.scroll_t = v - std::trunc(v);
    }
    if (t == mirror.texture) d.rt = draw::PICTURE_MIRROR;
    else if (t == previous.texture) d.rt = draw::PICTURE_PREVIOUS;
    else if ((d.tex = texture_of(t))) d.tex_mode = texture_mode(*d.tex), d.tex_min_linear = d.tex->min_linear;
    return d;
}

// ---- the lists ----
namespace {
struct Node {                               // eDmaDataList's
    u32 at;
    enum Type { STRIPS = 0, SET_TARGET = 1, SET_MATERIAL = 2, SET_LIGHT = 3, PACKET = 4, POLYGONS = 5, SET_PACK = 9, SET_MODEL = 12 };
    u32 next() const { return LW(at); }
    u32 type() const { return LH(at + 4); }
    u32 parameter() const { return LH(at + 6); }
    u32 count() const { return LH(at + 8); }
    u32 quads(u32 i = 0) const { return LH(at + 10 + i * 8); }
    u32 data(u32 i = 0) const { return LW(at + 12 + i * 8); }
};

void add_strips(const Node &node)
{
    if (!now.target.is_drawn() || !now.pack_at || !now.model_at) return;
    now.polygons = node.type() == Node::POLYGONS;
    if (now.polygons && replaces_shadow(node.at)) return;
    const u32 count = node.count(), flags = node.parameter();
    if (!count) return;
    const int lit_by = light_now();
    const bool same = !new_call_due && !frame.draws.empty() && frame.draws.back().indexed && frame.draws.back().light == lit_by && drawn_flags == flags && drawn_car == now.car;
    if (!same) {
        draw::Call d = new_call();
        const Matrix clip = to_clip<float>(pack_now(), model_now(), now.target);
        std::copy(clip.begin(), clip.end(), d.clip);
        d.indexed = true, d.first = (u32)frame.ranges.size();
        d.flags = drawn_flags = flags, d.light = lit_by;
        d.snap_x = (float)(now.target.width() / 2), d.snap_y = (float)(now.target.height() / 2);
        drawn_car = now.car;
        note_pack();
        if (halves) halve_strip(d, node.data());
        frame.draws.push_back(d);
        new_call_due = false;
        if (now.car) cast(d);
    }
    draw::Call &d = frame.draws.back();
    for (u32 i = 0; i < count; i++) {
        // a heavy frame's strips lie all over the game's memory: the next one is fetched while this one is worked on
        if (i + 1 < count) __builtin_prefetch(host(node.data(i + 1)));
        add_strip(node.data(i), node.quads(i), d);
    }
}

void read_list(u32 list)
{
    const bool cars = draws_cars();
    for (Node node{LW(list)}; node.at; node.at = node.next()) {
        const u32 data = node.data();
        now.car = cars ? car_of(node.at) : nullptr;
        switch (node.type()) {
        case Node::SET_TARGET:
            now.target.at = data, now.mode = node.parameter();
            matrices_change();
            new_call_due = true;
            break;
        case Node::SET_PACK: now.pack_at = data, matrices_change(); break;
        case Node::SET_MODEL: now.model_at = data, matrices_change(); break;
        case Node::SET_LIGHT: now.light_context = data; break;
        case Node::SET_MATERIAL: now.light_material = data ? data + (LW(gp() - 21424) ? 256 : 192) : 0; break;    // a race's numbers, the menus'
        case Node::PACKET:
            if (!now.target.is_drawn()) break;
            if (!add_sprites(data)) add_packet(data, node.quads());
            new_call_due = true;
            break;
        case Node::STRIPS:
        case Node::POLYGONS: add_strips(node); break;
        }
    }
}

// ---- the renderer's thread: one frame in its hand at most ----
class HandOver {
    draw::Frame theirs;
    std::mutex mutex;
    std::condition_variable changed;
    bool busy = false, started = false;

    void work()
    {
        thread_start("renderer", ThreadIs::on_time);
        ee::host_mode();
        std::unique_lock<std::mutex> hold(mutex);
        for (;;) {
            changed.wait(hold, [&] { return busy; });
            hold.unlock();
            picture_draw(theirs);
            hold.lock();
            busy = false;
            changed.notify_all();
        }
    }

public:
    void wait()
    {
        std::unique_lock<std::mutex> hold(mutex);
        changed.wait(hold, [&] { return !busy; });
    }
    void give(draw::Frame &f)               // and get an old one's memory back
    {
        std::unique_lock<std::mutex> hold(mutex);
        changed.wait(hold, [&] { return !busy; });
        std::swap(f, theirs);
        busy = true;
        if (!started) std::thread([this] { work(); }).detach();
        started = true;
        changed.notify_all();
    }
};
HandOver &renderer()                        // its thread runs till the program ends
{
    static HandOver &one = *new HandOver;
    return one;
}

std::atomic<int> shape = -1;                             // picture_aspect, taken once a frame: the window changes on its own thread
u32 save_at = ~0u;

// ---- the end of a frame ----
constexpr u32 GET_TARGET = 0x105848;
bool in_the_menus() { return LW(0x330544) == 3; }


void ask_for_depth()                        // the rectangles the sun's flare will look at in the next frame
{
    frame.depth_rects.clear();
    const u32 ring = LW(gp() - 24684) + 2128;
    for (u32 n = LW(ring); n != ring && frame.depth_rects.size() < 16; n = LW(n)) frame.depth_rects.push_back({LH(n + 20), LH(n + 22), LH(n + 24), LH(n + 26)});
}
void note_the_race()
{
    static float before;
    const bool race = racing() && LW(gp() - 22120);
    frame.world_was = before, frame.world_now = before = race ? real(gp() - 19572) : 0;

    static const bool trace = getenv("HP2_PRESENTTRACE");               // tools/motion_report.py
    if (!trace) return;
    std::fill(std::begin(frame.trace), std::end(frame.trace), 0.0f);
    const u32 world = race ? LW(gp() - 22120) : 0, car = world && LW(world + 28) ? LW(world + 44) : 0;
    if (!car) return;
    float *const t = frame.trace;
    t[0] = frame.world_now, t[1] = real(gp() - 19596);
    for (u32 i = 0; i < 3; i++) t[2 + i] = real(car + 0x60 + i * 4);
    t[5] = real(car + 960);
    if (const Pack *view = first_pack(1)) memcpy(t + 6, view, sizeof *view);
}

void end_frame()
{
    mirror = picture_of(Target{call(GET_TARGET, 7)});
    previous = picture_of(Target{LW(gp() - 24920)});
    const auto texture = [](u32 info, u16 &mode) {
        draw::Texture *const t = info ? texture_of(info) : nullptr;
        mode = t ? texture_mode(*t) : 0;
        return t;
    };
    frame.road_specular = texture(LW(0x32F6D0), frame.road_mode);
    frame.env_override = texture(in_the_menus() ? LW(0x32F6D8) : 0, frame.env_mode);
    frame.env_covers = LW(0x32F70C) == LW(0x32F710);        // its blend (A - B) C + D, the game's variables: Chrome Cars has A = B, D the reflection
    const u32 reflections = picture_of(Target{call(GET_TARGET, 8)}).texture;
    frame.env_linear = !reflections || LB(reflections + 0x6F);
    memcpy(frame.samples, host(0x2D7130), sizeof frame.samples);
    memcpy(frame.back_samples, host(0x2D9158), sizeof frame.back_samples);
    ask_for_depth();

    between_end();
    flat_end();
    shadows_end();
    occlusion_end();
    controls_frame();
    take_uploads(frame.uploads);
    note_the_race();
    frame.number = frame_number;
    frame.dumping = frame_number == save_at;
    renderer().give(frame);

    frame_number++;
    shape = race_aspect();
    frame.uploads.clear(), frame.vertices.clear(), frame.ranges.clear(), frame.fresh.clear(), frame.fresh_runs.clear(), frame.draws.clear();
    frame.lights.clear(), frame.fx.clear(), frame.casters.clear(), frame.shadows.clear();
    strips_begin_frame();
    flat_begin_frame();
    now = {};
    light = -1, new_call_due = true, matrices_old = false;
}
}   // namespace

draw::Over &lay_over(int kind, Target target)
{
    draw::Over &o = frame.fx.emplace_back();
    o.at = (u32)frame.draws.size(), o.kind = (u8)kind, o.target = (u8)target.id();
    target.rectangle(o.rect);
    return o;
}

namespace {
struct View {
    static constexpr u32 GET_VIEW = 0x107C90;
    u32 at;
    static View of(u32 id) { return {call(GET_VIEW, id)}; }
    Target target() const { return {at ? LW(at + 48) : 0}; }
    bool shown() const { return target() && LB(at + 4) && LW(target().at + 8); }
    bool grey() const { return LW(at + 116); }
};
void read_palette(draw::Over &o, u32 at)
{
    for (u32 i = 0; i < 256; i++) o.palette[i] = LW(at + gs::palette_place(i) * 4);
}
}   // namespace
}   // namespace lists

using namespace lists;

int picture_aspect()
{
    if (shape < 0) shape = race_aspect();
    return shape;
}
float picture_narrow()
{
    constexpr int NARROWEST = 13334;        // 4:3 and a hair
    return picture_aspect() > NARROWEST ? 4.0f / 3 / ((float)picture_aspect() * 0.0001f) : 1;
}
void frame_wait() { renderer().wait(); }
void frame_save_next() { save_at = frame_number + 2; }     // the step just made is shown by then

// ---- hooks ----
void HOOK_AttachDmaDataListMain__FP9eDmaChainP12eDmaDataListP8DMAState(Ctx &c, Original)
{
    const Inside inside(c);
    read_list(c.r[5].w[0]);                 // the original would make packets for VU1 and the GS of it
}
void HOOK_AttachTextureEnvDirect__FP9eDmaChainP11TextureInfo(Ctx &c, Original orig)
{
    now.texture = c.r[5].w[0];
    next_call_is_new();
    orig(c);
}
void HOOK_eDisplayFrame__Fv(Ctx &c, Original orig)
{
    const Inside inside(c);
    steps_set_rate();
    button_icons_frame();
    views_begin_frame();
    frame.wide = racing() && picture_narrow() < 1;
    between_begin_frame();
    particles_begin_frame();
    shadows_begin_frame();
    orig(c);
    end_frame();
}

// A race with fewer than two lights near leaves the others' places as they were on the stack: anything. Their colour is zero, which hides it on a PS2,
// but not where anything times zero can be no number.
void HOOK_elSetupLightContext__FP13eLightContextP8bMatrix4T1P8bVector4P5eView(Ctx &c, Original orig)
{
    const u32 context = c.r[4].w[0], COLOURS = context, WAYS = context + 0x40, PLACES = context + 0x80;
    orig(c);
    if (!context) return;
    for (u32 i = 1; i < 3; i++) {
        if (LW(COLOURS + i * 16) || LW(COLOURS + i * 16 + 4) || LW(COLOURS + i * 16 + 8)) continue;
        for (u32 k = 0; k < 3; k++) SW(WAYS + k * 16 + i * 4, 0), SW(PLACES + i * 16 + k * 4, 0);
    }
}

void HOOK_eAttachFog__FP9eDmaChainUi(Ctx &c, Original orig)
{
    const Inside inside(c);
    orig(c);
    if (!LW(0x32FAA0)) return;
    for (u32 id : {0u, 1u}) {
        const View view = View::of(id + 1);
        if (!view.shown()) continue;
        draw::Over &fog = lay_over(draw::OVER_FOG, view.target());
        fog.darken = LW(0x32FA98 + id * 4) == 1;
        read_palette(fog, 0x2DA780 + id * 1024);
    }
}
void HOOK_eAttachDepthOfField__FP9eDmaChainUiUi(Ctx &c, Original orig)
{
    const Inside inside(c);
    orig(c);
    if (!c.r[2].w[0]) return;               // all of it is sharp
    for (u32 id : {0u, 1u})
        if (const View view = View::of(id + 1); view.shown()) read_palette(lay_over(draw::OVER_FOCUS, view.target()), 0x2DB380 + id * 1024);
}
void HOOK_eAttachBlackAndWhite__FP9eDmaChainUiUi(Ctx &c, Original orig)
{
    const Inside inside(c);
    orig(c);
    const bool all_of_it = LW(gp() - 24048);
    for (u32 id : {1u, 2u}) {
        const View view = View::of(id);
        if (view.target() && (all_of_it || (view.shown() && view.grey()))) lay_over(draw::OVER_GREY, view.target());
    }
}

// The sun's flare looks at the depth where the sun stands. It gets the last frame's, as it did on a PS2.
void HOOK_FetchVRAM__FP12eRenderStage(Ctx &c, Original)
{
    static std::vector<u32> words;
    const u32 waiting = c.r[4].w[0] + 80, done = c.r[4].w[0] + 88;
    for (u32 node = LW(waiting); node != waiting; node = LW(waiting)) {
        const u32 next = LW(node), before = LW(node + 4), last = LW(done + 4);
        SW(before, next), SW(next + 4, before);
        SW(last, node), SW(node + 4, last), SW(node, done), SW(done + 4, node);
        const draw::DepthRect r = {LH(node + 20), LH(node + 22), LH(node + 24), LH(node + 26)};
        words.resize((size_t)r.w * r.h);
        frame_wait();
        if (!words.empty() && picture_depth(r, words.data())) memcpy(host(LW(node + 8)), words.data(), words.size() * 4);
    }
}
