// SPDX-License-Identifier: MIT
// More pictures than frames: above 60 a second the renderer draws each frame twice, first halfway from the frame before. A draw's place halfway is
// the mean of its matrix now and the one it had then, made of the camera then and the thing's place then. What has no known past stands where it is.
// Facts: docs/clean-room/P5b-display-lists.md, 7.
#include <algorithm>
#include <cmath>

#include "lists.h"
#include "settings.h"

using namespace game;

namespace lists {
bool halves;

// ---- the views: a pack is known from one frame to the next by its target and its turn there ----
namespace {
constexpr u32 PACKS = 4;
struct Turn {
    u32 at = 0, frame = ~0u;
    bool pair = false;
    ViewPair view;
};
struct View {
    u32 frame = ~0u, count = 0, last = 0;   // last: the pack drawn with last, a turn of its own or not
    Target target{0};
    Turn turn[PACKS];
} views[16];
const ViewPair *pair_now;                   // of the pack of the last draw

View *view_now(u32 id)
{
    View &v = views[id & 15];
    return v.frame == frame_number ? &v : nullptr;
}
Turn *turn_of(View &v, u32 pack)
{
    for (u32 i = 0; i < v.count; i++)
        if (v.turn[i].at == pack) return &v.turn[i];
    return nullptr;
}
bool a_cut(const Pack &a, const Pack &b)
{
    float changed = 0, size = 0;
    for (int i = 0; i < 16; i++) changed += std::fabs(b.world[i] - a.world[i]), size += std::fabs(b.world[i]);
    return changed > size * 0.25f;
}
}   // namespace

void note_pack()
{
    View &v = views[now.target.id() & 15];
    if (v.frame != frame_number) v.frame = frame_number, v.count = 0;
    v.last = now.pack_at, v.target = now.target;
    Turn *t = turn_of(v, now.pack_at);
    if (!t && v.count < PACKS) {
        t = &v.turn[v.count++];
        t->at = now.pack_at;
        t->pair = t->frame + 1 == frame_number;
        t->frame = frame_number;
        t->view.before = t->view.now, t->view.now = pack_now();
        if (t->pair && a_cut(t->view.before, t->view.now)) t->pair = false;
    }
    pair_now = t && t->pair ? &t->view : nullptr;
}
const ViewPair *view_pair(Target target)
{
    View *const v = view_now(target.id());
    const Turn *const t = v ? turn_of(*v, v->last) : nullptr;
    return t && t->pair ? &t->view : nullptr;
}
const Pack *first_pack(u32 id)
{
    const View *const v = view_now(id);
    return v ? &v->turn[0].view.now : nullptr;
}
const Pack *last_pack(u32 id, Target &target)
{
    const View *const v = view_now(id);
    if (!v) return nullptr;
    target = v->target;
    return (const Pack *)host(v->last);
}

// ---- the cars: all that a car's rendering adds to the lists moves as one with it, the wheels and the polygons under it too ----
struct Car {
    u32 from, to;                           // the frame's memory its nodes lie in
    u32 info;                               // CarRenderInfo
    Matrix place;
    CarStep step;
    int shadow;
};
namespace {
constexpr u32 FRAME_MEMORY = 19388;         // before gp: how far the frame's memory is used
std::vector<Car> cars;                      // in the order of the memory
struct Place { u32 info; Matrix place; };
std::vector<Place> places_before;
const Car *last_car;

CarStep step_from_before(u32 info, const Matrix &place)
{
    constexpr float A_JUMP = 8;             // metres: it was put somewhere else
    const auto was = std::find_if(places_before.begin(), places_before.end(), [&](const Place &p) { return p.info == info; });
    if (was == places_before.end()) return {};
    float far = 0;
    for (int i = 12; i < 15; i++) far += (was->place[i] - place[i]) * (was->place[i] - place[i]);
    Precise there, back;
    std::copy(place.begin(), place.end(), there.begin());
    if (!(far < A_JUMP * A_JUMP) || !inverse(there, back)) return {};
    return {true, product<float>(was->place, rounded(back))};
}
}   // namespace

CarRender::CarRender(Ctx &c) : c(c), info(c.r[4].w[0]), from(0)
{
    const u32 position = c.r[6].w[0], turned = c.r[7].w[0];
    if ((!halves && !shadows_level()) || !position || !turned) return;
    place = read<Matrix>(turned);
    place[3] = place[7] = place[11] = 0, place[15] = 1;
    memcpy(&place[12], host(position), 12);
    from = LW(c.r[28].w[0] - FRAME_MEMORY);
}
CarRender::~CarRender()
{
    const u32 to = LW(c.r[28].w[0] - FRAME_MEMORY);
    if (!from || to <= from) return;
    Car car = {from, to, info, place, step_from_before(info, place), -1};
    if (shadows_level()) {
        const Inside inside(c);
        car.shadow = shadow_car(info, place, car.step);
    }
    const auto after = std::upper_bound(cars.begin(), cars.end(), from, [](u32 at, const Car &other) { return at < other.from; });
    cars.insert(after, car);
    last_car = nullptr;
}
bool draws_cars() { return !cars.empty(); }
const Car *car_of(u32 node)
{
    if (last_car && node >= last_car->from && node < last_car->to) return last_car;     // most often the same as the node before
    const auto after = std::upper_bound(cars.begin(), cars.end(), node, [](u32 at, const Car &car) { return at < car.from; });
    if (after == cars.begin() || node >= (after - 1)->to) return nullptr;
    return last_car = &*(after - 1);
}
const CarStep &step_of(const Car &car) { return car.step; }
int shadow_of(const Car &car) { return car.shadow; }
const CarStep *step_of_car(u32 car)
{
    for (const Car &c : cars)
        if (c.step.known && LW(c.info) == car) return &c.step;
    return nullptr;
}

// ---- the strips ----
namespace {
struct Thing {                              // a draw of the world's: known by its first strip, its target and its place
    u32 strip, target_id, call;
    bool taken;                             // it is a draw of the next frame's past
    const ViewPair *view;
    Target target;
    Matrix model;

    u64 kind() const { return (u64)strip << 8 | target_id; }
    std::array<u32, 3> place() const        // its bits: any order will do
    {
        std::array<u32, 3> bits;
        memcpy(bits.data(), &model[12], 12);
        return bits;
    }
    bool operator<(const Thing &o) const { return kind() != o.kind() ? kind() < o.kind() : place() < o.place(); }
    float far(const Thing &o) const         // squared
    {
        const float x = model[12] - o.model[12], y = model[13] - o.model[13], z = model[14] - o.model[14];
        return x * x + y * y + z * z;
    }
};
std::vector<Thing> things, things_before;   // the ones before are sorted

void halve(draw::Call &d, const ViewPair &view, const Matrix &model_then, Target target)
{
    const Matrix then = to_clip<float>(view.before, model_then.data(), target);
    for (int i = 0; i < 16; i++) d.clip_mid[i] = 0.5f * (then[i] + d.clip[i]);
    d.has_mid = true;
}
void came_from(const Thing &thing, const Thing &then)
{
    if (thing.view) halve(frame.draws[thing.call], *thing.view, then.model, thing.target);
}
bool turned_by_less_than_a_right_angle(const Matrix &a, const Matrix &b)
{
    for (int c = 0; c < 12; c += 4)
        if (a[c] * b[c] + a[c + 1] * b[c + 1] + a[c + 2] * b[c + 2] < 0) return false;
    return true;
}

using Things = std::vector<Thing>::iterator;
// All draws of one kind, now and in the frame before. The scenery is full of the same post or fence every few metres, so nothing is taken
// for a move that could be the next one of its kind coming into sight.
void match(Things from, Things to, Things before, Things before_end)
{
    static std::vector<const Thing *> left, left_before;
    left.clear(), left_before.clear();
    // the same place: it stands, or it turned there, as a tree in the wind
    for (Things thing = from; thing != to; ++thing) {
        while (before != before_end && before->place() < thing->place()) {
            if (!before->taken) left_before.push_back(&*before);
            ++before;
        }
        bool stands = false;
        Thing *turned = nullptr;
        for (Things b = before; b != before_end && b->place() == thing->place(); ++b) {
            if (b->model == thing->model) stands = b->taken = true;
            else if (!turned || (turned->taken && !b->taken)) turned = &*b;
        }
        if (stands) continue;
        if (!turned) {
            left.push_back(&*thing);
            continue;
        }
        turned->taken = true;               // turned further, it is another thing at the same place
        if (turned_by_less_than_a_right_angle(turned->model, thing->model)) came_from(*thing, *turned);
    }
    for (; before != before_end; ++before)
        if (!before->taken) left_before.push_back(&*before);

    constexpr size_t A_CROWD = 1024;        // too many to compare each with each
    constexpr float A_STEP = 3;             // metres in a frame: faster than anything in the game
    if (left_before.empty() || left.size() + left_before.size() > A_CROWD) return;
    for (const Thing *thing : left) {
        const Thing *nearest = nullptr;
        float least = A_STEP * A_STEP;
        for (const Thing *b : left_before)
            if (const float far = b->far(*thing); far < least) least = far, nearest = b;
        if (nearest && std::none_of(left.begin(), left.end(), [&](const Thing *other) { return other != thing && other->far(*nearest) < least; })) came_from(*thing, *nearest);
    }
}
}   // namespace

void halve_strip(draw::Call &d, u32 strip)
{
    const Matrix &model = *(const Matrix *)model_now();
    if (!now.car) things.push_back({strip, now.target.id(), (u32)frame.draws.size(), false, pair_now, now.target, model});
    if (!pair_now) return;
    const bool moved = now.car && now.car->step.known;
    halve(d, *pair_now, moved ? product<float>(now.car->step.back, model) : model, now.target);        // till between_end knows better
}

void between_end()
{
    if (!halves) return;
    std::sort(things.begin(), things.end());
    Things before = things_before.begin();
    for (Things from = things.begin(), to; from != things.end(); from = to) {
        const u64 kind = from->kind();
        const auto end_of_kind = [&](Things i, Things end) { return std::find_if(i, end, [&](const Thing &t) { return t.kind() != kind; }); };
        to = end_of_kind(from, things.end());
        while (before != things_before.end() && before->kind() < kind) ++before;
        const Things before_end = end_of_kind(before, things_before.end());
        match(from, to, before, before_end);
        before = before_end;
    }
}

// ---- the packets: places on the screen with a depth, so places in the world ----
void halve_packet(draw::Call &d)
{
    const u32 id = now.target.id();
    if (id < 1 || id > 4 || !d.depth_test || !d.count) return;
    const ViewPair *const view = view_pair(now.target);
    if (!view) return;
    float nearest = 0;
    for (u32 i = d.first; i < d.first + d.count; i++) nearest = std::max(nearest, frame.vertices[i].z);
    // A quarter of the depth is centimetres from the lens: a sheet laid over the view. The sun's turns with the camera, as something endlessly far
    const bool sheet = nearest > 0.25f, sun = sheet && named(now.texture, "SUN");
    if (sheet && !sun) return;

    const Precise to_now = to_clip<double>(view->now, nullptr, now.target);
    const Precise to_then = to_clip<double>(view->before, now.car && now.car->step.known ? now.car->step.back.data() : nullptr, now.target);
    Precise back, own;
    if (!inverse(to_now, back)) return;
    std::copy(d.clip, d.clip + 16, own.begin());
    if (sun) {
        // z = a w + b for all of the view, so far away z / w is a: taken where w changes most
        int axis = 0;
        for (int i = 1; i < 3; i++)
            if (std::fabs(to_now[3 + 4 * i]) > std::fabs(to_now[3 + 4 * axis])) axis = i;
        if (to_now[3 + 4 * axis] == 0) return;
        own[8] = own[9] = own[10] = own[11] = 0;
        own[14] = to_now[2 + 4 * axis] / to_now[3 + 4 * axis];
    }
    Precise mid = product(halfway(product(to_then, back), IDENTITY), own);
    if (sun)                                // drawn at the lens all the same
        for (int c = 0; c < 16; c += 4) mid[c + 2] = (double)nearest * d.clip[10] * mid[c + 3];
    const Matrix out = rounded(mid);
    std::copy(out.begin(), out.end(), d.clip_mid);
    d.has_mid = true;
}

void between_begin_frame()
{
    halves = settings.frame_rate > 60 && racing();
    frame.doubled = halves, frame.pictures = halves ? settings.frame_rate : 0;
    frame.mid_views = halves && settings.reflections == 2;
    things_before.swap(things);
    things.clear();
    places_before.clear();
    for (const Car &car : cars)
        if (std::none_of(places_before.begin(), places_before.end(), [&](const Place &p) { return p.info == car.info; })) places_before.push_back({car.info, car.place});
    cars.clear();
    cars.reserve(256);
    last_car = nullptr;
    pair_now = nullptr;
}
}   // namespace lists
