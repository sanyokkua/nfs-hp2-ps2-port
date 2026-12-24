// SPDX-License-Identifier: MIT
// How wide, how far and how finely the game draws, and room for what that takes. Facts: docs/clean-room/P5b-display-lists.md, 13.
#include <algorithm>
#include <cmath>
#include <vector>

#include "library.h"
#include "lists.h"
#include "settings.h"

using namespace game;
using Original = void (*)(Ctx &);

namespace lists {
namespace {
enum : u32 { PLAYER_1 = 1, PLAYER_2 = 2, MIRROR = 3 };      // eView's numbers
bool a_drivers_view(u32 view) { return view && LW(view) >= PLAYER_1 && LW(view) <= MIRROR; }
u32 view_of_cull(u32 info) { return LW(info + 128); }
float farther() { return (float)settings.draw_distance / 100; }

class Changed {                             // a word of the game's for as long as this lives
    u32 at, was;
public:
    Changed(u32 address, u32 value) : at(address), was(LW(address)) { SW(at, value); }
    ~Changed() { SW(at, was); }
};
u32 bits(float v)
{
    u32 b;
    memcpy(&b, &v, 4);
    return b;
}

// Every car in its best model, its driver in it
void set_car_detail()
{
    constexpr u32 FORCE_CAR = 0x32FC60, FORCE_TYRE = 0x32FC64, DRIVER_AT_ANY_SIZE = 0x32FC30, BY_SIZE = ~0u;
    static bool forced;                     // the car screens force what they need themselves
    SW(DRIVER_AT_ANY_SIZE, settings.max_detail ? 1 : 0);
    if (settings.max_detail ? LW(FORCE_CAR) == BY_SIZE && LW(FORCE_TYRE) == BY_SIZE : forced) {
        forced = settings.max_detail;
        SW(FORCE_CAR, forced ? 0 : BY_SIZE), SW(FORCE_TYRE, forced ? 0 : BY_SIZE);
    }
}
// The game draws the views round the car in turns, by a table with a row for each frame of a round
void set_reflections()
{
    constexpr u32 TABLE = 0x2D6FD0, WORDS = 72;
    static std::vector<u32> turns;
    static bool all;
    if (turns.empty())
        for (u32 i = 0; i < WORDS; i++) turns.push_back(LW(TABLE + i * 4));
    if (all == (settings.reflections > 0)) return;
    all = !all;
    for (u32 i = 0; i < WORDS; i++) SW(TABLE + i * 4, all ? 1 : turns[i]);
}
}   // namespace

void views_begin_frame() { set_car_detail(), set_reflections(); }

// ---- the memory past the PS2's 32 MB ----
namespace {
constexpr u32 MB = 1 << 20;
constexpr u32 HALF_START = 64 * MB, HALF_MOST = 96 * MB;    // a frame's lists: two halves, each with the addresses for the most
constexpr u32 SCENERY = 2 * HALF_MOST, SCENERY_ROOM = 8 * MB;
bool frame_memory_ours;
bool make_room(u32 half) { return ext_commit(0, half) && ext_commit(HALF_MOST, half); }
}   // namespace
}   // namespace lists

using namespace lists;

// ---- hooks: the view ----
void HOOK_CreateViewMatricies__FP5eViewP8bMatrix4T1T1T1T1T1fff(Ctx &c, Original orig)
{
    const Inside inside(c);
    const u32 view = c.r[4].w[0], target = view ? LW(view + 48) : 0, camera = view ? LW(view + 56) : 0;
    // the mirror's camera ends at 192 m, the others' at 10000
    if (settings.draw_distance != 100 && view && LW(view) == MIRROR && camera && c.f[13].f == 0) {
        const float end = real(camera + 128) * farther();
        if (end > 0 && end < 10000) c.f[13].f = end;
    }
    const float narrower = picture_narrow();
    if (narrower >= 1 || !target || LW(target) > PLAYER_2 || !racing()) return orig(c);
    // a wider target: the culling and the projection both go by it
    const Changed width(target + 0x1C, (u32)((float)LW(target + 0x1C) / narrower + 0.5f)), aspect(target + 0x58, bits(real(target + 0x58) * narrower));
    orig(c);
}

// ---- hooks: how far. The game leaves out what is under a few pixels high: things count as so much larger ----
void HOOK_TreeCull__20ScenerySectionHeaderP15SceneryCullInfo(Ctx &c, Original orig)
{
    const u32 info = c.r[5].w[0], HEIGHT = info + 192;
    if (settings.draw_distance == 100 || !a_drivers_view(view_of_cull(info))) return orig(c);
    const Changed height(HEIGHT, bits(real(HEIGHT) * farther()));
    orig(c);
}
// The track's zones list the sections seen from them on a PS2. Further, or far to the side: all that are loaded, for the culling to look at
void HOOK_WhatSectionsShouldWeDraw__20GrandSceneryCullInfoPsiP15SceneryCullInfo(Ctx &c, Original orig)
{
    constexpr u32 LOADED = 0x2F8FE8, SECTIONS = 90;
    constexpr float VERY_WIDE = 0.74f;
    const u32 out = c.r[5].w[0], most = c.r[6].w[0], view = view_of_cull(c.r[7].w[0]);
    orig(c);
    if ((settings.draw_distance == 100 && !(racing() && picture_narrow() < VERY_WIDE)) || !a_drivers_view(view)) return;
    u32 count = c.r[2].w[0];
    bool listed[SECTIONS] = {};
    for (u32 i = 0; i < count; i++)
        if (const u32 section = LH(out + i * 2); section < SECTIONS) listed[section] = true;
    for (u32 section = 0; section < SECTIONS && count < most; section++)
        if (!listed[section] && LW(LOADED + section * 4)) SH(out + count++ * 2, (u16)section);
    c.r[2].d[0] = count;
}
// All views' scenery goes into one table of 4200 entries: with more of it the last view, the mirror, got none
void HOOK_CullView__20GrandSceneryCullInfoP15SceneryCullInfo(Ctx &c, Original orig)
{
    constexpr u32 PS2_TABLE = 0x2F0CA8, TABLE = EXT_BASE + SCENERY;
    static const bool ready = ext_commit(SCENERY, SCENERY_ROOM);
    const u32 info = c.r[5].w[0], FIRST = info + 136, NEXT = info + 140, END = info + 144;
    if (ready) {
        if (LW(NEXT) == PS2_TABLE) SW(FIRST, TABLE), SW(NEXT, TABLE);       // the frame's first view
        if (LW(NEXT) >= TABLE) SW(END, TABLE + SCENERY_ROOM);
    }
    orig(c);
}

// ---- hooks: how finely ----
void HOOK_DrawAScenery__20ScenerySectionHeaderiP15SceneryCullInfoi(Ctx &c, Original orig)
{
    const u32 section = c.r[4].w[0], kinds = LW(section + 20), things = LW(section + 28);
    const u32 kind = kinds && things ? kinds + LH(things + c.r[5].w[0] * 48 + 12) * 40 : 0, BEST_FROM = kind + 12, BEST_MODEL = kind + 20;
    if (!settings.max_detail || !kind || !LW(BEST_MODEL)) return orig(c);
    const u16 was = LH(BEST_FROM);
    SH(BEST_FROM, 0);                       // pixels: at any size
    orig(c);
    SH(BEST_FROM, was);
}

static bool in_car, car_asked_plain, size_is_cars;
void HOOK_Render__13CarRenderInfoP5eViewPC8bVector3PC8bMatrix4P8bMatrix4T4Uii(Ctx &c, Original orig)
{
    const CarRender adds(c);
    car_asked_plain = c.r[10].w[0] & 1;
    in_car = size_is_cars = true;
    orig(c);
    in_car = size_is_cars = false;
}
void HOOK_GetPixelSize__5eViewPC8bVector3f(Ctx &c, Original orig)
{
    const bool of_car = size_is_cars && settings.draw_distance != 100 && a_drivers_view(c.r[4].w[0]);
    size_is_cars = false;                   // the first one in a car's rendering is the car's
    orig(c);
    if (of_car) c.r[2].d[0] = sx32((u32)((s64)(s32)c.r[2].w[0] * settings.draw_distance / 100));
}
// A car under 18 pixels goes without its reflections: 43 lines of 1080
void HOOK_Render__6eModelP8bMatrix4P13eLightContextUi(Ctx &c, Original orig)
{
    constexpr u32 PLAIN = 1;
    if (in_car && !car_asked_plain && settings.max_detail) c.r[7].d[0] = c.r[7].w[0] & ~PLAIN;
    orig(c);
}

// ---- hooks: a frame's lists. A half that is full drops what comes ----
enum : u32 { HALF_1 = 19320, HALF_2 = 19316, HALF_SIZE = 19392, HALF_AT = 19388, HALF_END = 19384, ALLOCATIONS = 19376, RAN_OUT = 19372, SHORT_BY = 19368 };     // before gp
void HOOK_eAllocateFrameMallocBuffers__FUi(Ctx &c, Original orig)
{
    const Inside inside(c);
    if (!make_room(HALF_START)) return orig(c);
    SW(gp() - HALF_1, EXT_BASE), SW(gp() - HALF_2, EXT_BASE + HALF_MOST), SW(gp() - HALF_SIZE, HALF_START);
    SW(gp() - HALF_AT, EXT_BASE), SW(gp() - HALF_END, EXT_BASE + HALF_START), SW(gp() - ALLOCATIONS, 0);
    frame_memory_ours = true;
}
void HOOK_eFreeFrameMallocBuffers__Fv(Ctx &c, Original orig)
{
    const Inside inside(c);
    if (!frame_memory_ours) return orig(c);
    for (u32 word : {HALF_1, HALF_2, HALF_SIZE, HALF_AT, HALF_END, ALLOCATIONS}) SW(gp() - word, 0);
    frame_memory_ours = false;
}
void HOOK_eSwapFrameMallocBuffers__Fv(Ctx &c, Original orig)
{
    const Inside inside(c);
    if (frame_memory_ours && LW(gp() - RAN_OUT)) {
        const u32 size = LW(gp() - HALF_SIZE), wanted = std::min(std::max(size * 2, size + LW(gp() - SHORT_BY) * 2), HALF_MOST);
        if (wanted > size && make_room(wanted)) SW(gp() - HALF_SIZE, wanted);
    }
    orig(c);
}
