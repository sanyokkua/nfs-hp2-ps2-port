// SPDX-License-Identifier: MIT
// Smoke, dust, sparks. With Particles: Advanced their sprites are made here by the game's own rules, in whole numbers no more and with soft edges
// where they meet something solid; the particles themselves stay the game's. And each sprite's way from the frame before.
// Facts: docs/clean-room/P5b-display-lists.md, 7, 8.
#include <algorithm>
#include <cmath>

#include "lists.h"
#include "settings.h"

using namespace game;
using Original = void (*)(Ctx &);

namespace lists {
namespace {
struct Particle {
    u32 at;
    std::array<float, 3> place;
    s16 life;
    u32 car;                                // its group's
};
template <class Do> void ring(u32 head, u32 most, Do work)
{
    for (u32 n = LW(head); n && n != head && most; n = LW(n), most--) work(n);
}
constexpr u32 MOST = 16384;

// ---- the particles of this frame and of the one before ----
std::vector<Particle> particles, particles_before;
std::vector<u32> systems;                   // read this frame

void note_particles(u32 system)
{
    if (!halves || !system || std::find(systems.begin(), systems.end(), system) != systems.end()) return;
    systems.push_back(system);
    ring(system, MOST, [&](u32 group) {
        const u32 car = LW(group + 16);
        ring(group + 20, MOST, [&](u32 p) { particles.push_back({p, read<std::array<float, 3>>(p + 16), (s16)LH(p + 8), car}); });
    });
}
const Particle *before(const Particle &p)   // null: born since
{
    const auto was = std::lower_bound(particles_before.begin(), particles_before.end(), p.at, [](const Particle &a, u32 at) { return a.at < at; });
    if (was == particles_before.end() || was->at != p.at || was->life < p.life) return nullptr;
    double far = 0;
    for (int i = 0; i < 3; i++) far += ((double)was->place[i] - p.place[i]) * ((double)was->place[i] - p.place[i]);
    return far < 9 ? &*was : nullptr;       // three metres in a frame: another one in its slot
}

// ---- the way of a sprite ----
class Halving {
    draw::Call &d;
    draw::Vertex *out;

public:
    Precise to_now, to_then;
    bool good;
    explicit Halving(draw::Call &call) : d(call)
    {
        const u32 id = now.target.id();
        const ViewPair *const view = (id >= 1 && id <= 4) || id == 7 ? view_pair(now.target) : nullptr;
        good = view;
        if (!good) return;
        to_now = to_clip<double>(view->now, nullptr, now.target), to_then = to_clip<double>(view->before, nullptr, now.target);
    }
    void begin()                            // the draw's vertices once more, to be moved
    {
        const u32 first = (u32)frame.vertices.size();
        frame.vertices.resize(first + d.count);
        std::copy_n(&frame.vertices[d.first], d.count, &frame.vertices[first]);
        out = &frame.vertices[first];
        d.mid_first = first, d.mid_verts = true;
    }
    void move(u32 sprite, const Particle &p, bool in_depth)
    {
        using Place = std::array<double, 4>;
        const auto at = [](const Precise &m, const std::array<float, 3> &v) { return through<double>(m, v[0], v[1], v[2]); };
        const Place here = at(to_now, p.place);
        Place then;
        if (const Particle *was = before(p)) then = at(to_then, was->place);
        else if (const CarStep *step = p.car ? step_of_car(p.car) : nullptr) {      // new at the wheel of a car that moved
            const auto place = through<double>(step->back, p.place[0], p.place[1], p.place[2]);
            then = through<double>(to_then, place[0], place[1], place[2]);
        } else then = at(to_then, p.place);
        Place half;
        for (int i = 0; i < 4; i++) half[i] = 0.5 * (then[i] + here[i]);
        if (half[3] < 1e-6 || here[3] < 1e-6) return;       // behind the camera
        const auto way = [&](int axis) { return (float)((half[axis] / half[3] - here[axis] / here[3]) / d.clip[axis * 5]); };
        const float x = way(0), y = way(1), z = in_depth ? way(2) : 0;
        if (!(std::fabs(x) < 4096 && std::fabs(y) < 4096)) return;
        for (draw::Vertex *v = out + sprite * 6, *end = v + 6; v < end; v++) v->x += x, v->y += y, v->z = std::clamp(v->z + z, 0.0f, 1.0f);
    }
};

// ---- the game's sprites: which particle is each? ----
struct Span { u32 from, to; };
std::vector<Span> game_packets;             // the frame's memory they are in

struct Match { const Particle *particle; bool by_depth; };
Match find_particle(const draw::Call &d, const Precise &back, const Precise &to_now, const draw::Vertex *v)
{
    float x0 = v->x, x1 = x0, y0 = v->y, y1 = y0, z = 0;
    for (int i = 0; i < 6; i++) x0 = std::min(x0, v[i].x), x1 = std::max(x1, v[i].x), y0 = std::min(y0, v[i].y), y1 = std::max(y1, v[i].y), z += v[i].z;
    const double x = 0.5 * (x0 + x1), y = 0.5 * (y0 + y1);
    const auto world = through<double>(back, d.clip[0] * x + d.clip[12], d.clip[5] * y + d.clip[13], d.clip[10] * (z / 6.0) + d.clip[14]);
    if (std::fabs(world[3]) < 1e-30) return {};
    // by its place in the world: the further off, the coarser the depth is
    const double off = 0.05 / std::fabs(world[3]);
    double least = std::clamp(off * off, 4.0, 400.0);
    const Particle *mine = nullptr;
    for (const Particle &p : particles) {
        double far = 0;
        for (int i = 0; i < 3; i++) far += (p.place[i] - world[i] / world[3]) * (p.place[i] - world[i] / world[3]);
        if (far < least) least = far, mine = &p;
    }
    if (mine) return {mine, true};
    // or by where it is on the screen, within a pixel and a half
    least = 2.25;
    for (const Particle &p : particles) {
        const auto at = through<double>(to_now, p.place[0], p.place[1], p.place[2]);
        if (at[3] <= 1e-6) continue;
        const double dx = (at[0] / at[3] - d.clip[12]) / d.clip[0] - x, dy = (at[1] / at[3] - d.clip[13]) / d.clip[5] - y;
        if (dx * dx + dy * dy < least) least = dx * dx + dy * dy, mine = &p;
    }
    return {mine, false};
}
}   // namespace

bool halve_sprites(draw::Call &d, u32 packet)
{
    if (std::none_of(game_packets.begin(), game_packets.end(), [&](const Span &s) { return packet >= s.from && packet < s.to; })) return false;
    if (!d.count || d.count % 6 || d.clip[0] == 0 || d.clip[5] == 0 || d.clip[10] == 0) return false;
    Halving halving(d);
    Precise back;
    if (!halving.good || !inverse(halving.to_now, back)) return true;
    halving.begin();
    for (u32 sprite = 0; sprite < d.count / 6; sprite++) {
        const Match m = find_particle(d, back, halving.to_now, &frame.vertices[d.first + sprite * 6]);
        if (m.particle) halving.move(sprite, *m.particle, m.by_depth);
    }
    return true;
}

// ---- our sprites ----
namespace {
struct Batch {                              // of a group in a view. The game sorts it by an empty packet, and there it is drawn
    u32 packet, first, count;
    int light;
};
std::vector<Batch> batches;
std::vector<draw::Vertex> sprites;          // six each
std::vector<Particle> sprite_of;            // one each

u32 attach_empty_packet(u32 texture, float depth)       // 0: the frame's memory is full
{
    constexpr u32 ATTACH_DIRECT_DATA = 0x110378, AT = 19388, END = 19384, LAST_PACKET = 0x8000;
    const u32 packet = (LW(gp() - AT) + 15) & ~15u;
    if (packet < 16 || LW(gp() - END) < packet + 256) return 0;
    SW(packet, LAST_PACKET), SW(packet + 4, 0), SW(packet + 8, 0), SW(packet + 12, 0);
    SW(gp() - AT, packet + 16);
    const float kept = context->f[12].f;
    context->f[12].f = depth;
    call(ATTACH_DIRECT_DATA, texture, packet, 1);
    context->f[12].f = kept;
    return packet;
}

struct SpriteView {
    u32 id, camera, own_car;
    Matrix to_camera, to_clip, to_screen;
    float focal;
    u32 depth_shift;
    int light;                              // for the soft edges
};

// How the depth and W of the screen go with the metres ahead of the camera: straight lines, both. The renderer turns a depth back into metres by them
int soft_edges(const SpriteView &v)
{
    int axis = 0;
    for (int i = 1; i < 3; i++)
        if (std::fabs(v.to_camera[i * 4 + 2]) > std::fabs(v.to_camera[axis * 4 + 2])) axis = i;
    const float ahead = v.to_camera[axis * 4 + 2];
    if (std::fabs(ahead) <= 1e-12f) return -1;
    const float z = v.to_screen[axis * 4 + 2] / ahead, w = v.to_screen[axis * 4 + 3] / ahead;
    const float z0 = v.to_screen[14] - z * v.to_camera[14], w0 = v.to_screen[15] - w * v.to_camera[14];
    const float at_most = 4 * w - z;        // Z / W is 4 where the depth ends
    draw::Light l = {};
    l.q[0][0] = z, l.q[0][1] = z0, l.q[0][2] = w, l.q[0][3] = w0;
    l.q[1][0] = std::fabs(at_most) > 1e-20f ? std::max((z0 - 4 * w0) / at_most, 0.0f) : 0;
    l.q[1][1] = (float)(4u << v.depth_shift), l.q[1][2] = (float)v.depth_shift;
    frame.lights.push_back(l);
    return (int)frame.lights.size() - 1;
}

struct Emitter {                            // EmitterData
    u32 texture, across, down;              // its sheet has 2^across by 2^down pictures
    float life, most_pixels, far;
    Matrix colour, shape;                   // by the age: a t^3 + b t^2 + c t + d, a row each. shape: size, turn
    explicit Emitter(u32 at) : texture(LW(at + 20)), across(LB(at + 25) & 31), down(LB(at + 26) & 31), life(real(at + 56)), most_pixels(real(at + 140)), far(real(at + 128)),
                               colour(read<Matrix>(at + 256)), shape(read<Matrix>(at + 320))
    {
        if (most_pixels == 0) most_pixels = 512;
    }
};
float at_age(const Matrix &curves, int which, float t)
{
    const float t2 = t * t, t3 = t2 * t;
    return curves[which] * t3 + curves[4 + which] * t2 + curves[8 + which] * t + curves[12 + which];
}
s32 whole(float v) { return v > -2e9f && v < 2e9f ? (s32)v : 0; }

bool add_sprite(const SpriteView &view, const Emitter &e, u32 p, u32 car, float &metres)
{
    const Particle particle = {p, read<std::array<float, 3>>(p + 16), (s16)LH(p + 8), car};
    const auto seen_by = [&](const Matrix &m) { return through<float>(m, particle.place[0], particle.place[1], particle.place[2]); };
    const auto clip = seen_by(view.to_clip), camera = seen_by(view.to_camera), screen = seen_by(view.to_screen);
    if (!(std::fabs(clip[2]) <= std::fabs(clip[3])) || screen[3] == 0) return false;     // only by its depth: half a sprite at the edge is still seen
    const float q = 1 / screen[3], x = screen[0] * q, y = screen[1] * q, z = screen[2] * q;
    if (!(std::fabs(x) < 16384 && std::fabs(y) < 16384)) return false;

    const float age = 1 - (float)particle.life * (1.0f / 1024) * (1 / e.life);
    const float size = at_age(e.shape, 0, age);
    const float pixels = std::min(size > 0 ? size * view.focal / camera[2] : 0, e.most_pixels);
    if (!(pixels > 1) || !(camera[2] < e.far)) return false;
    metres = camera[2];

    const u32 angle = LH(p + 10), turned = (u32)whole(at_age(e.shape, 1, age));
    const u32 turn = (angle & 1 ? angle - turned : angle + turned) & 0xFFFF;             // every other one the other way round
    const float radians = (float)turn * real(gp() - 32080), sine = std::sin(radians), cosine = std::sin(radians + real(gp() - 32076));
    const u32 picture = LB(p + 31);
    const float w = 1 / (float)(1u << e.across), h = 1 / (float)(1u << e.down);
    const float s = (float)(picture & ((1u << e.across) - 1)) * w, t = (float)(picture >> e.across & ((1u << e.down) - 1)) * h;

    draw::Vertex v = {};
    u32 bits;                               // the GS's depth is the number's own bits
    memcpy(&bits, &z, 4);
    v.z = (float)((bits & 0x0FFFFFFF) >> view.depth_shift & 0xFFFFFF) / 16777216;
    u8 rgba[4];
    for (int i = 0; i < 4; i++) {
        const float c = at_age(e.colour, i, age);
        rgba[i] = c > 0 ? (u8)std::min(c, 255.0f) : 0;
    }
    v.r = rgba[0], v.g = rgba[1], v.b = rgba[2], v.a = rgba[3];
    v.w = view.light >= 0 ? 0.5f * pixels * camera[2] / view.focal : 1;
    draw::Vertex corner[4];
    for (int i = 0; i < 4; i++) {
        const bool right = i & 1, low = i & 2;
        const float px = right ? pixels : -pixels, py = low ? pixels : -pixels;
        corner[i] = v;
        corner[i].x = x + (cosine * px - sine * py) * 0.5f, corner[i].y = y + (sine * px + cosine * py) * 0.4375f;
        corner[i].s = s + (right ? w : 0), corner[i].t = t + (low ? h : 0);
        if (view.light >= 0) corner[i].nx = right ? 127 : -127, corner[i].ny = low ? 127 : -127;
    }
    sprites.insert(sprites.end(), {corner[0], corner[1], corner[2], corner[1], corner[2], corner[3]});
    sprite_of.push_back(particle);
    return true;
}

// The game's rule for an emitter on a car, by where on the car it is
bool shows(const SpriteView &view, u32 car, u32 emitter)
{
    constexpr u32 RULES = 0x2AD3B0, PLACES = 26, OUTSIDE_ONLY = 0x128F78, INSIDE_IN_MIRROR = 0x128F94, INSIDE_UNLESS = 0x128FB0, MIRROR = 3;
    if (!car) return true;
    if (!(LW(car + 1300) >> (view.id & 31) & 1)) return false;
    const u32 place = LW(emitter + 88) - 1, rule = place < PLACES ? LW(RULES + place * 4) : 0;
    const bool own = car == view.own_car;
    if (rule == OUTSIDE_ONLY) return view.id != MIRROR && !own;
    if (rule == INSIDE_IN_MIRROR) return view.id == MIRROR || !own;
    if (rule == INSIDE_UNLESS) return !(own && LW(view.camera + 448));
    return true;
}

void make_sprites(u32 system, u32 at)
{
    const u32 camera = LW(at + 56), matrices[3] = {LW(at + 68), LW(at + 72), LW(at + 76)};
    if (!camera || !matrices[0] || !matrices[1] || !matrices[2]) return;
    SpriteView view = {LW(at), camera, LW(camera + 444), read<Matrix>(matrices[0]), read<Matrix>(matrices[1]), read<Matrix>(matrices[2]), 10, LW(gp() - 23440) & 31, -1};
    constexpr float TURN = 6.28318530718f / 65536;
    if (const float tangent = std::tan((float)(LH(camera + 132) >> 1) * TURN); tangent != 0) view.focal = (float)((s32)LW(gp() - 25108) >> 1) / tangent;
    view.light = soft_edges(view);
    const u32 only = (s8)LB(system + 77) ? LW(system + 64) : 0;
    bool full = false;
    ring(system, MOST, [&](u32 group) {
        const u32 car = LW(group + 16), data = LW(group + 8);
        if (full || !data || !shows(view, car, data) || !LW(data + 20) || (only && LW(group + 12) != only)) return;
        const Emitter emitter(data);
        Batch batch = {0, (u32)sprite_of.size(), 0, view.light};
        double all_metres = 0;
        ring(group + 20, MOST, [&](u32 p) {
            float metres;
            if (add_sprite(view, emitter, p, car, metres)) batch.count++, all_metres += whole(metres);
        });
        if (!batch.count) return;
        batch.packet = attach_empty_packet(emitter.texture, (float)(all_metres / batch.count));
        if (batch.packet) batches.push_back(batch);
        else full = true;
    });
}
}   // namespace

bool add_sprites(u32 packet)
{
    const auto batch = std::find_if(batches.begin(), batches.end(), [&](const Batch &b) { return b.packet == packet; });
    if (batch == batches.end()) return false;
    draw::Call d = flat_call();
    d.count = batch->count * 6;
    if (batch->light >= 0) d.light = batch->light, d.flags = draw::SOFT_SPRITE;
    const float narrower = frame.wide && now.target.id() < 7 ? picture_narrow() : 1;
    const s8 k = now.texture ? level_of(LH(now.texture + 0x72)) : 0;
    const auto from = sprites.begin() + batch->first * 6;
    frame.vertices.insert(frame.vertices.end(), from, from + d.count);
    for (draw::Vertex *v = &frame.vertices[d.first], *end = v + d.count; v < end; v += 6) {
        const float middle = (v[0].x + v[5].x) * 0.5f;
        for (int i = 0; i < 6; i++) {
            v[i].k = k;
            if (narrower != 1) v[i].x = middle + (v[i].x - middle) * narrower;
        }
    }
    if (halves)
        if (Halving halving(d); halving.good) {
            halving.begin();
            for (u32 i = 0; i < batch->count; i++) halving.move(i, sprite_of[batch->first + i], true);
        }
    frame.draws.push_back(d);
    return true;
}

void particles_begin_frame()
{
    particles_before.swap(particles);
    std::sort(particles_before.begin(), particles_before.end(), [](const Particle &a, const Particle &b) { return a.at < b.at; });
    particles.clear(), systems.clear(), game_packets.clear();
    batches.clear(), sprites.clear(), sprite_of.clear();
}
}   // namespace lists

using namespace lists;

void HOOK_RenderEffects__16AcidEffectSystemP5eView(Ctx &c, Original orig)
{
    const Inside inside(c);
    const u32 system = c.r[4].w[0], view = c.r[5].w[0];
    note_particles(system);
    if (settings.particles && system && view) {
        make_sprites(system, view);
        return;
    }
    const auto used = [&] { return LW(c.r[28].w[0] - 19388); };
    const u32 from = used();
    orig(c);
    if (halves && used() > from) game_packets.push_back({from, used()});
}
