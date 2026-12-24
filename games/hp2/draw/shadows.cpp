// SPDX-License-Identifier: MIT
// The cars' shadows. The game has two sets of polygons for a car, its shadow from the sun and the dark patch under it, each laid on the road as the
// physics knows it. With Shadows at High the renderer lays both on the picture itself, by its depth: the first from the car's outline as the sun
// sees it, the second from the game's own texture. And the ambient occlusion, which needs the way from the picture back to the world too.
// Facts: docs/clean-room/P5b-display-lists.md, 11.
#include <algorithm>
#include <cmath>

#include "library.h"
#include "lists.h"
#include "settings.h"

using namespace game;

namespace lists {
namespace {
enum : u32 { PLAYER_1 = 1, PLAYER_2 = 2, MIRROR = 7 };
constexpr int CELLS = 32;                   // in the renderer's map, a car each
bool has_shadows(u32 id) { return id == PLAYER_1 || id == PLAYER_2 || id == MIRROR; }

using Point = std::array<double, 3>;
double dot(const Point &a, const Point &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Caster {
    u32 info;
    Matrix place;
    CarStep step;
    int cell;                               // -1: none was left
    double reach, deep;                     // the cell takes so many metres to each side of the car, and along the ray
    Precise to_cell;                        // from the world: x, y -1 to 1, z 0 to 1 away from the sun
    float strength = -1;                    // below 0: not known yet
    u32 drawn_from = 0;                     // the target whose draws go into the map
    u32 outlined = 0;                       // a bit for each target that has its shadow from the sun
    std::array<int, 16> patch;              // by target, of frame.shadows
};
std::vector<Caster> casters;
struct Way { Precise now, mid; bool has_mid; };     // from a shadow's space to the picture
std::vector<Way> ways;                      // of frame.shadows
bool laid[16];                              // the view's shadows have their turn among its draws

Caster *caster_now()
{
    const int i = now.car ? shadow_of(*now.car) : -1;
    return i >= 0 ? &casters[i] : nullptr;
}

// ---- the sun's view of a car ----
Point sun_ray(const Matrix &place)          // down
{
    constexpr u32 FIND_SUN = 0x120D60, RAY = 0x332920;
    const u32 at = (context->r[29].w[0] - 0x100) & ~15u;
    memcpy(host(at), &place[12], 16);
    call(FIND_SUN, at);
    Point ray = {real(RAY), real(RAY + 4), real(RAY + 8)};
    double length = std::sqrt(dot(ray, ray));
    if (!(length > 1e-6 && length < 1e12)) ray = {0.5, 0, -1}, length = std::sqrt(1.25);
    if (ray[2] > 0) length = -length;
    for (double &x : ray) x /= length;
    return ray;
}
void fit(Caster &car)                       // a truck needs more of the map than a car: by its collision box
{
    car.reach = 3.4, car.deep = 4;
    const auto follow = [](u32 at, u32 offset) { return at >= 0x100000 && at < 0x1FFFFC0 && !(at & 3) ? LW(at + offset) : 0; };
    const u32 box = follow(follow(follow(car.info, 0), 52), 8), points = follow(box, 32);
    const u32 count = follow(box, 16) & 0xFFFF;
    if (count < 4 || count > 64 || !follow(points, 0)) return;
    double across = 0, tall = 0;
    for (u32 i = 0; i < count; i++) {
        const auto p = read<std::array<float, 3>>(points + i * 20 + 4);
        for (float x : p)
            if (!(std::fabs(x) < 40)) return;
        across = std::max(across, std::sqrt((double)p[0] * p[0] + (double)p[1] * p[1])), tall = std::max(tall, std::fabs((double)p[2] - 0.5));
    }
    car.reach = std::clamp(across + tall + 0.3, car.reach, 16.0);
    car.deep = std::clamp(std::sqrt(across * across + tall * tall) + 1.2, car.deep, 18.0);
}

// ---- from the picture to a shadow's space ----
bool lay(draw::Shadow &s, Way &way, const Precise &space, const Caster &car)
{
    const Target target = now.target;
    if (target.width() < 2 || target.height() < 2) return false;
    const Precise view = to_clip<double>(pack_now(), nullptr, target);
    Precise view_back, space_back;
    if (!inverse(view, view_back) || !inverse(space, space_back)) return false;
    const auto put = [](const Precise &m, float (&to)[16]) { std::copy(m.begin(), m.end(), to); };
    put(product(space, view_back), s.to);
    way = {product(view, space_back), {}, false};
    s.has_mid = false, s.target = (u8)target.id();
    target.rectangle(s.view);
    constexpr double CAR_LENGTH = 4.5;
    const double w = through<double>(view, car.place[12], car.place[13], car.place[14])[3];
    s.size = w > 1e-6 ? (float)(CAR_LENGTH * std::sqrt(view[0] * view[0] + view[4] * view[4] + view[8] * view[8]) / w / 2) : 1;

    const ViewPair *const pair = halves ? view_pair(target) : nullptr;
    if (!pair) return true;
    // halfway the shadow is where the car is halfway
    const Precise mid = halfway(to_clip<double>(pair->before, nullptr, target), view);
    Precise step = IDENTITY, mid_back, step_back;
    if (car.step.known) std::copy(car.step.back.begin(), car.step.back.end(), step.begin());
    step = halfway(IDENTITY, step);
    if (!inverse(mid, mid_back) || !inverse(step, step_back)) return true;
    put(product(product(space, step_back), mid_back), s.to_mid);
    way.mid = product(product(mid, step), space_back);
    s.has_mid = way.has_mid = true;
    return true;
}
void take_turn(u32 id)                      // a view's shadows go over what is drawn so far
{
    if (id == MIRROR) {
        if (frame.rvm_shadow_at == ~0u) frame.rvm_shadow_at = (u32)frame.draws.size();
        return;
    }
    if (!laid[id]) lay_over(draw::OVER_SHADOWS, now.target);
    laid[id] = true;
}

// ---- the shadow from the sun ----
void add_outline(Caster &car, u32 id)
{
    if (car.outlined >> id & 1 || car.cell < 0 || car.strength < 0) return;
    if (car.strength > 0) {
        constexpr double SOFT_A_METRE = 0.07, SOFT_LEAST = 0.012, SOFT_MOST = 0.12;     // metres
        const double softer = std::clamp(settings.shadow_softness, 25, 200) * 0.01, cell = 2 * car.reach;
        Precise space = car.to_cell;        // x and y 0 to 1, as a texture's
        for (int c = 0; c < 16; c += 4)
            for (int r = 0; r < 2; r++) space[c + r] = 0.5 * space[c + r] + 0.5 * space[c + 3];
        draw::Shadow s = {};
        Way way;
        s.kind = 1, s.cell = (u16)car.cell, s.colour[3] = car.strength;
        s.soft = (float)(SOFT_MOST * softer / cell), s.low = (float)(SOFT_LEAST / cell), s.high = (float)(SOFT_A_METRE * softer * car.deep / car.reach);
        if (!lay(s, way, space, car)) return;
        frame.shadows.push_back(s), ways.push_back(way);
    }
    car.outlined |= 1u << id;
}

// ---- the patch under the car ----
struct Corner { float x, y, z, u, v; };
u32 corners_of(u32 node, std::vector<Corner> &out)      // their colour
{
    u32 colour = 0x80808080;
    Strip strip;
    for (u32 i = 0; i < LH(node + 8); i++) {
        if (!read_strip(LW(node + 12 + i * 8), LH(node + 10 + i * 8), strip)) continue;
        if (out.empty()) memcpy(&colour, &strip.vertex[0].r, 4);
        for (u32 v = 0; v < strip.count; v++) out.push_back({strip.vertex[v].x, strip.vertex[v].y, strip.vertex[v].z, strip.vertex[v].s, strip.vertex[v].t});
    }
    return colour;
}
struct Patch {                              // the one being read: a car's in a view, a polygon at a time
    int shadow = -1;
    std::vector<Corner> corners;
    double u[3], v[3];                      // = [0] x + [1] y + [2]
} patch;

bool map_texture(const std::vector<Corner> &c)          // by three corners far from each other
{
    const auto farthest = [&](auto measure) {
        size_t best = 1;
        for (size_t i = 2; i < c.size(); i++)
            if (measure(c[i]) > measure(c[best])) best = i;
        return c[best];
    };
    const Corner a = c[0];
    const auto x = [&](const Corner &p) { return (double)(p.x - a.x); };
    const auto y = [&](const Corner &p) { return (double)(p.y - a.y); };
    const Corner b = farthest([&](const Corner &p) { return x(p) * x(p) + y(p) * y(p); });
    const auto area = [&](const Corner &p) { return x(b) * y(p) - x(p) * y(b); };
    const Corner d = farthest([&](const Corner &p) { return std::fabs(area(p)); });
    const double whole = area(d);
    if (std::fabs(whole) < 1e-4) return false;
    const auto solve = [&](float Corner::*t, double (&to)[3]) {
        const double tb = b.*t - a.*t, td = d.*t - a.*t;
        to[0] = (tb * y(d) - td * y(b)) / whole, to[1] = (x(b) * td - x(d) * tb) / whole;
        to[2] = a.*t - to[0] * a.x - to[1] * a.y;
    };
    solve(&Corner::u, patch.u), solve(&Corner::v, patch.v);
    return true;
}
struct Plane { double x, y, z, dx, dy, low, high; };    // through the middle x, y, z; how far the corners are from it
Plane plane_through(const std::vector<Corner> &all)     // least squares
{
    Plane p = {};
    for (const Corner &c : all) p.x += c.x, p.y += c.y, p.z += c.z;
    const double n = (double)all.size();
    p.x /= n, p.y /= n, p.z /= n;
    double xx = 0, xy = 0, yy = 0, xz = 0, yz = 0;
    for (const Corner &c : all) {
        const double x = c.x - p.x, y = c.y - p.y, z = c.z - p.z;
        xx += x * x, xy += x * y, yy += y * y, xz += x * z, yz += y * z;
    }
    const double det = xx * yy - xy * xy;
    if (det > 1e-9 && det > 1e-6 * (xx + yy) * (xx + yy)) {
        p.dx = (xz * yy - yz * xy) / det, p.dy = (yz * xx - xz * xy) / det;
        if (!(std::fabs(p.dx) < 1 && std::fabs(p.dy) < 1)) p.dx = p.dy = 0;       // no road is so steep
    }
    for (const Corner &c : all) {
        const double off = c.z - (p.z + p.dx * (c.x - p.x) + p.dy * (c.y - p.y));
        p.low = std::min(p.low, off), p.high = std::max(p.high, off);
    }
    return p;
}

bool add_patch(Caster &car, u32 id, u32 node)
{
    std::vector<Corner> corners;
    const u32 colour = corners_of(node, corners);
    if (corners.size() < 3) return false;
    int &mine = car.patch[id];
    const bool more = mine >= 0;
    if (more && patch.shadow != mine) return true;      // another car's came between: it stays as it is
    draw::Shadow s = {};
    if (more) s = frame.shadows[mine];
    else {
        patch.shadow = -1, patch.corners.clear();
        if (!map_texture(corners)) return false;
        for (int i = 0; i < 4; i++) s.colour[i] = (float)(colour >> i * 8 & 0xFF) / 128;
        if (!(s.tex = texture_of(now.texture))) return false;
    }
    patch.corners.insert(patch.corners.end(), corners.begin(), corners.end());
    const Plane road = plane_through(patch.corners);
    const Precise space = {patch.u[0], patch.v[0], -road.dx, 0, patch.u[1], patch.v[1], -road.dy, 0, 0, 0, 1, 0, patch.u[2], patch.v[2], -(road.z - road.dx * road.x - road.dy * road.y), 1};
    s.base = (float)road.z, s.low = (float)road.low - 1, s.high = (float)road.high + 0.1f;
    const auto side = [](const double (&t)[3]) { const double a = std::hypot(t[0], t[1]); return a > 1e-6 ? (float)(1 / a) : 0; };
    s.metres[0] = side(patch.u), s.metres[1] = side(patch.v);
    Way way;
    if (!lay(s, way, space, car)) return more;
    if (more) frame.shadows[mine] = s, ways[mine] = way;
    else {
        patch.shadow = mine = (int)frame.shadows.size();
        frame.shadows.push_back(s), ways.push_back(way);
    }
    return true;
}

// ---- where on the picture ----
struct Rect { double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30; };
bool box_of(const Precise &way, double z0, double z1, Rect &r)      // false: part of it is behind the camera
{
    for (int i = 0; i < 8; i++) {
        const auto p = through<double>(way, i & 1, i >> 1 & 1, i & 4 ? z1 : z0);
        if (!(p[3] > 0)) return false;
        const double x = p[0] / p[3], y = p[1] / p[3];
        r.x0 = std::min(r.x0, x), r.x1 = std::max(r.x1, x), r.y0 = std::min(r.y0, y), r.y1 = std::max(r.y1, y);
    }
    return true;
}
void find_box(draw::Shadow &s, const Way &way)
{
    s.box[0] = s.box[1] = -1, s.box[2] = s.box[3] = 1;
    constexpr double BELOW_THE_CELL = 1.75;             // so far a shadow goes on past it
    const double z0 = s.kind ? 0 : s.low, z1 = s.kind ? BELOW_THE_CELL : s.high;
    Rect r, mid;
    if (!box_of(way.now, z0, z1, r) || (way.has_mid && !box_of(way.mid, z0, z1, mid))) return;
    if (way.has_mid) {                      // and as far again back, where the frame before had it
        r.x0 = std::min({r.x0, mid.x0, 2 * mid.x0 - r.x0}), r.x1 = std::max({r.x1, mid.x1, 2 * mid.x1 - r.x1});
        r.y0 = std::min({r.y0, mid.y0, 2 * mid.y0 - r.y0}), r.y1 = std::max({r.y1, mid.y1, 2 * mid.y1 - r.y1});
    }
    const double x = 0.02 + 0.05 * (r.x1 - r.x0), y = 0.02 + 0.05 * (r.y1 - r.y0);
    s.box[0] = (float)std::max(r.x0 - x, -1.0), s.box[1] = (float)std::max(r.y0 - y, -1.0);
    s.box[2] = (float)std::min(r.x1 + x, 1.0), s.box[3] = (float)std::min(r.y1 + y, 1.0);
}
template <class Which> u32 after_last_draw(Which which) // 0: there is none
{
    for (size_t i = frame.draws.size(); i; i--)
        if (frame.draws[i - 1].count && which(frame.draws[i - 1])) return (u32)i;
    return 0;
}
void move_last_over(u32 at, bool before_others)
{
    draw::Over o = frame.fx.back();
    frame.fx.pop_back();
    o.at = at;
    const auto place = std::find_if(frame.fx.begin(), frame.fx.end(), [&](const draw::Over &other) { return before_others ? other.at >= at : other.at > at; });
    frame.fx.insert(place, o);
}
}   // namespace

int shadows_level() { return racing() ? settings.shadows : 0; }

int shadow_car(u32 info, const Matrix &place, const CarStep &step)
{
    constexpr size_t MOST = 64;
    for (size_t i = 0; i < casters.size(); i++)
        if (casters[i].info == info) return (int)i;     // another view has it
    if (casters.size() >= MOST) return -1;
    Caster car = {info, place, step, casters.size() < CELLS ? (int)casters.size() : -1};
    car.patch.fill(-1);
    fit(car);
    const Point ray = sun_ray(place), middle = {place[12], place[13], place[14] + 0.5};
    const double level = std::hypot(ray[0], ray[1]);
    const Point right = level < 1e-6 ? Point{1, 0, 0} : Point{-ray[1] / level, ray[0] / level, 0};
    const Point up = {right[1] * ray[2], -right[0] * ray[2], right[0] * ray[1] - right[1] * ray[0]};
    const double along = 2 * car.deep;
    for (int k = 0; k < 3; k++)
        car.to_cell[k * 4] = right[k] / car.reach, car.to_cell[k * 4 + 1] = up[k] / car.reach, car.to_cell[k * 4 + 2] = ray[k] / along, car.to_cell[k * 4 + 3] = 0;
    car.to_cell[12] = -dot(middle, right) / car.reach, car.to_cell[13] = -dot(middle, up) / car.reach;
    car.to_cell[14] = (car.deep - dot(middle, ray)) / along, car.to_cell[15] = 1;
    casters.push_back(car);
    return (int)casters.size() - 1;
}

void cast(const draw::Call &d)
{
    Caster *const car = now.polygons ? nullptr : caster_now();
    const u32 id = now.target.id();
    if (!car || !has_shadows(id)) return;
    if (car->strength < 0 && now.light_context) {
        const float sunlight = real(now.light_context + 212);
        car->strength = 90.0f * (sunlight >= 0.4f ? std::min((sunlight - 0.4f) / 0.6f, 1.0f) : 0) / 128;
    }
    add_outline(*car, id);
    const bool glass = d.blend == draw::BLEND_ALPHA;
    if (car->cell < 0 || (d.blend != draw::OPAQUE && !glass)) return;
    if (!car->drawn_from) car->drawn_from = id;
    if (car->drawn_from != id) return;
    Precise model;
    std::copy(model_now(), model_now() + 16, model.begin());
    draw::Caster c = {(u32)frame.draws.size() - 1, (u16)car->cell, glass, {}};
    const Matrix clip = rounded(product(car->to_cell, model));
    std::copy(clip.begin(), clip.end(), c.clip);
    frame.casters.push_back(c);
}

bool replaces_shadow(u32 node)
{
    if (!shadows_level() || !now.texture) return false;
    Caster *const car = caster_now();
    const u32 id = now.target.id();
    if (!car || !has_shadows(id)) return false;
    const std::string name = guest_text(now.texture + 8);
    static const std::string PATCH = "_SHADOWIG";
    if (name == "SHADOWRAMP") {
        if (!(car->outlined >> id & 1)) return false;
    } else if (name.size() <= PATCH.size() || name.compare(name.size() - PATCH.size(), PATCH.size(), PATCH) || !add_patch(*car, id, node)) return false;
    take_turn(id);
    return true;
}

void shadows_end()
{
    frame.shadow_level = (u8)shadows_level();
    if (frame.rvm_shadow_at == ~0u) {
        const auto clear = std::find_if(frame.draws.begin(), frame.draws.end(), [](const draw::Call &d) { return d.target == MIRROR && d.count && d.blend != draw::OPAQUE && !d.depth_write; });
        frame.rvm_shadow_at = (u32)(clear - frame.draws.begin());
    }
    for (size_t i = 0; i < frame.shadows.size(); i++) find_box(frame.shadows[i], ways[i]);
    for (u32 id : {PLAYER_1, PLAYER_2}) {   // a view without the game's polygons: last of all
        if (laid[id] || std::none_of(frame.shadows.begin(), frame.shadows.end(), [&](const draw::Shadow &s) { return s.target == id; })) continue;
        const u32 at = after_last_draw([&](const draw::Call &d) { return d.target == id; });
        Target target{0};
        if (!at || !last_pack(id, target)) continue;
        lay_over(draw::OVER_SHADOWS, target);
        move_last_over(at, false);
    }
}

// Over what is solid, under the shadows and all that is clear
void occlusion_end()
{
    if (!settings.ambient_occlusion || !racing()) return;
    for (u32 id : {PLAYER_1, PLAYER_2}) {
        u32 at = after_last_draw([&](const draw::Call &d) { return d.target == id && d.depth_write && d.blend == draw::OPAQUE; });
        Target target{0};
        const Pack *const pack = last_pack(id, target);
        if (!at || !pack || target.width() < 2 || target.height() < 2) continue;
        for (const draw::Over &o : frame.fx)
            if (o.kind == draw::OVER_SHADOWS && o.target == id) at = std::min(at, o.at);
        Precise back;
        if (!inverse(to_clip<double>(*pack, nullptr, target), back) || std::fabs(back[11]) <= 1e-30) continue;
        // the world about the camera, where all the picture's rays meet: metres, not thousands of them
        Precise about = IDENTITY;
        for (int i = 0; i < 3; i++) about[12 + i] = -(back[8 + i] / back[11]);
        const Matrix to = rounded(product(about, back));
        std::copy(to.begin(), to.end(), lay_over(draw::OVER_OCCLUSION, target).m);
        move_last_over(at, true);
    }
}

void shadows_begin_frame()
{
    casters.clear(), ways.clear();
    patch.shadow = -1, patch.corners.clear();
    frame.rvm_shadow_at = ~0u;
    std::fill(std::begin(laid), std::end(laid), false);
}
}   // namespace lists
