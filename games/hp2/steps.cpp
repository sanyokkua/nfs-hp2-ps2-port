// SPDX-License-Identifier: MIT
// The race at more than 30 steps a second. The game goes by the time a step took nearly everywhere; here are the places that count
// steps instead. Facts: docs/clean-room/P5b-display-lists.md, 14.
#include "steps.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game.h"
#include "settings.h"

using namespace game;
using Original = void (*)(Ctx &);

namespace {
constexpr int PS2_STEPS = 30;
bool attract_demo()                         // a recording made on a PS2: everything as it was there
{
    constexpr u32 DEMO_REPLAY = 9;
    const u32 coordinator = LW(gp() - 22216);
    return coordinator && LW(coordinator) == DEMO_REPLAY;
}
bool as_on_ps2() { return settings.race_steps() == PS2_STEPS || attract_demo(); }

// ---- the race's clock in thirtieths ----
struct Thirtieths {
    s32 loop = -1;                          // the world's pass it was last looked at in
    long long before = 0, now = 0;

    const Thirtieths &look()
    {
        const s32 pass = (s32)LW(gp() - 19552);
        if (pass == loop) return *this;
        loop = pass, before = now;
        now = (long long)(real(gp() - 19572) * (float)PS2_STEPS);
        return *this;
    }
    // One of every `of` thirtieths is `mine`: is it among those that began in this step?
    bool turn_of(int mine, int of) const
    {
        if (now < before) return now % of == mine;                      // the clock went back: another race
        const auto turns = [&](long long t) { return (t - mine + of) / of; };   // t is never below 0
        return turns(now) > turns(before);
    }
} clock_;

// The game gives a driver its turn by the count of the world's passes. For the length of the call that count says `turn`.
void think_at(Ctx &c, Original orig, int turn, int of)
{
    const u32 at = gp() - 19552;
    const s32 pass = (s32)LW(at);
    s32 shown = pass - (pass % of - turn + of) % of;
    if (shown < 0) shown += of;
    SW(at, (u32)shown);
    orig(c);
    SW(at, (u32)pass);
}

struct World {
    u32 at = LW(gp() - 22120);
    int cars() const { return (int)LW(at + 28); }
    int first_racer() const { return (int)LW(at + 32); }
    int past_racers() const { return (int)LW(at + 36); }
    int first_traffic() const { return (int)LW(at + 40); }
    int place(u32 car, int from, int count, int most) const             // among those cars, -1: not one of them
    {
        for (int i = 0; i < count && i < most; i++)
            if (LW(at + 44 + (u32)(from + i) * 4) == car) return i;
        return -1;
    }
};
}   // namespace

long long race_thirtieth() { return clock_.now; }
void race_thirtieth_restore(long long count) { clock_.now = count, clock_.loop = -1; }

void steps_set_rate()
{
    const u32 waits_for_two_blanks = gp() - 25272;
    static const u32 retail = LW(waits_for_two_blanks);
    SW(waits_for_two_blanks, settings.race_steps() > PS2_STEPS ? 0 : retail);
}

// ---- the racers and the traffic think in turns ----
void HOOK_Think__15AICarControllerf(Ctx &c, Original orig)
{
    constexpr int TURNS = 8;
    const Inside inside(c);
    if (as_on_ps2()) return orig(c);
    const World world;
    const int me = world.place(LW(c.r[4].w[0]), world.first_racer(), world.past_racers() - world.first_racer(), TURNS);
    if (me < 0) return orig(c);
    think_at(c, orig, clock_.look().turn_of(me, TURNS) ? me : (me + 1) % TURNS, TURNS);
}

void HOOK_Think__13TrafficDriverf(Ctx &c, Original orig)
{
    constexpr int TURNS = 12;
    constexpr u32 TRAFFIC = 3;              // the class of a driver
    const Inside inside(c);
    const u32 car = LW(c.r[4].w[0]), info = car ? LW(car + 20) : 0;
    if (as_on_ps2() || !info || LW(info + 8) != TRAFFIC) return orig(c);
    const World world;
    const int me = world.place(car, world.first_traffic(), world.cars() - world.first_traffic(), TURNS / 2);
    if (me < 0) return orig(c);
    const int mine = me * 2 + 1;            // an even turn is nobody's
    think_at(c, orig, clock_.look().turn_of(mine, TURNS) ? mine : 0, TURNS);
}

// ---- the player's steering ----
// It moves toward the stick by at least so much a step: that least is made for a thirtieth. And each step begins by reading the wheel back with the
// car's own steering scale still in it, which pushes it outward (or back) once more: that is let through once a thirtieth.
void HOOK_DoSteering__10RealDriverf12JoystickPort(Ctx &c, Original orig)
{
    const Inside inside(c);
    if (as_on_ps2()) return orig(c);
    const u32 driver = c.r[4].w[0], least_at = gp() - 31548, least = LW(least_at);
    set_real(least_at, std::min(real(least_at), real(least_at) * (c.f[12].f * (float)PS2_STEPS)));
    const Thirtieths &t = clock_.look();
    const u32 car = LW(driver + 560), info = car ? LW(car + 12) : 0, wheel = driver + 528;
    if (t.now == t.before && info) {
        const float scale = real(info + 768);
        if (scale > 0.1f && scale < 10) SH(wheel, (u16)(s16)((float)(s16)LH(wheel) / scale));
    }
    orig(c);
    SW(least_at, least);
}

// ---- the racers' averages ----
// PsychoDriver steers by averages of its last N steps: at more steps they hold as many more, so that they reach back as long. The rings are made
// with room for that; N itself stays in a byte the game leaves unused.
namespace {
constexpr u32 MOST_TIMES = 8, OWN_LENGTH = 3;
struct Ring {                               // the game's Average
    u32 at;
    u32 length() const { return LB(at); }
    u32 next() const { return LB(at + 1); }
    u32 held() const { return LB(at + 2); }
    u32 numbers() const { return LW(at + 12); }

    void resize(u32 wanted) const           // keeps the newest
    {
        const u32 old = length(), kept = std::min(held(), wanted);
        if (!old || !numbers() || wanted > LB(at + OWN_LENGTH) * MOST_TIMES) return;
        float newest[256];
        float total = 0;
        for (u32 i = 0; i < kept; i++) total += newest[i] = real(numbers() + (next() + 2 * old - kept + i) % old * 4);
        memset(host(numbers()), 0, LB(at + OWN_LENGTH) * MOST_TIMES * 4);
        memcpy(host(numbers()), newest, kept * 4);
        SB(at, (u8)wanted), SB(at + 1, (u8)(kept % wanted)), SB(at + 2, (u8)kept);
        set_real(at + 4, total), set_real(at + 8, kept ? total / (float)kept : 0);
    }
};
}   // namespace

void HOOK___7Averagei(Ctx &c, Original orig)
{
    constexpr u32 PSYCHO_DRIVER = 0x139760, ITS_END = 0x1398C8;         // the constructor that makes the rings
    const u32 self = c.r[4].w[0], length = c.r[5].w[0], caller = c.r[31].w[0];
    if (caller < PSYCHO_DRIVER || caller >= ITS_END || length < 1 || length * MOST_TIMES > 255) return orig(c);
    c.r[5].d[0] = length * MOST_TIMES;
    orig(c);
    SB(self, (u8)length), SB(self + OWN_LENGTH, (u8)length);
}

void HOOK_Record__8PidErrorff(Ctx &c, Original orig)
{
    const Inside inside(c);
    const u32 times = as_on_ps2() ? 1 : std::min((u32)(settings.race_steps() / PS2_STEPS), MOST_TIMES), self = c.r[4].w[0];
    for (const Ring ring : {Ring{self}, Ring{self + 16}}) {
        const u32 wanted = LB(ring.at + OWN_LENGTH) * times;
        if (wanted && ring.length() != wanted) ring.resize(wanted);
    }
    orig(c);
}

// ---- a reset in a chase ----
// The PS2 takes a car that was put back on the road for caught, however far the police are. A setting asks for a police car about; without one
// the car's mark is left as it was: the car goes back, the chase goes on.
void HOOK_JoyHandler_ResetCar__10RealDriver12JoystickPort8JoyEventUcPv(Ctx &c, Original orig)
{
    if (!settings.reset_near_police) return orig(c);
    constexpr u32 IS_COP_NEARBY = 0x225D30, JUST_RESET = 2140;
    const Inside inside(c);
    const u32 police = LW(gp() - 15620), driver = c.r[7].w[0], car = driver ? LW(driver + 560) : 0;
    const bool will_reset = (c.r[6].w[0] & 0xFF) && car && !LW(driver + 572) && LW(car + 24);
    if (!will_reset || !police || attract_demo()) return orig(c);
    Ctx ask = c;
    ask.r[4].d[0] = police, ask.r[5].d[0] = car;
    ask.f[12].f = real(gp() - 15592);
    ask.r[29].d[0] -= 0x200;
    ps2_call(ask, IS_COP_NEARBY);
    const u32 mark = LW(car + JUST_RESET);
    orig(c);
    if (!ask.r[2].w[0]) SW(car + JUST_RESET, mark);
}

// ---- the driver's figure and the people of the scenes: 30 pictures a second ----
// The game cuts the moment of an animation to a whole picture. In between, the pose is a mix of two.
namespace {
bool drawing_driver, drawing_scene;
float driver_past;                          // how far past its whole picture the driver's next pose is

struct Between {
    int whole;
    float part = 0;
    Between(u32 solid, float moment) : whole((int)moment)
    {
        const float past = drawing_driver ? driver_past : drawing_scene ? moment - (float)whole : 0;
        if (past > 0 && past < 1 && whole >= 0 && whole + 1 < (int)LH(solid + 68)) part = past;
    }
};
struct Turn {                               // a quaternion
    float v[4];
    Turn toward(const Turn &to, float part) const
    {
        float along = 0, size = 0;
        for (int i = 0; i < 4; i++) along += v[i] * to.v[i];
        Turn mix;
        for (int i = 0; i < 4; i++) mix.v[i] = v[i] + ((along < 0 ? -to.v[i] : to.v[i]) - v[i]) * part, size += mix.v[i] * mix.v[i];
        if (size < 1e-12f) return *this;
        const float shorter = 1 / std::sqrt(size);
        for (float &f : mix.v) f *= shorter;
        return mix;
    }
};
// the original once for this picture and once for the next; `mix(first, second, part)` leaves the result in the game's memory
template <class Pose, class Mix> void pose_between(Ctx &c, Original orig, u32 count, Mix mix)
{
    static Pose first[256];
    const Between b(c.r[4].w[0], c.f[12].f);
    if (b.part == 0 || count > 256) return orig(c);
    const u32 out = c.r[5].w[0];
    const Ctx asked = c;
    orig(c);
    memcpy(first, host(out), count * sizeof(Pose));
    for (int r : {4, 5, 6}) c.r[r] = asked.r[r];
    c.f[12].f = (float)(b.whole + 1);
    orig(c);
    Pose *const second = (Pose *)host(out);
    for (u32 i = 0; i < count; i++) second[i] = mix(first[i], second[i], b.part);
}
Turn mix_turns(const Turn &a, const Turn &b, float part) { return a.toward(b, part); }
}   // namespace

void HOOK_GetRotation__15eAnimationSolidP11bQuaternionif(Ctx &c, Original orig) { pose_between<Turn>(c, orig, 1, mix_turns); }
void HOOK_GetRotations__15eAnimationSolidP11bQuaternionf(Ctx &c, Original orig) { pose_between<Turn>(c, orig, LH(c.r[4].w[0] + 70), mix_turns); }
void HOOK_GetTranslation__15eAnimationSolidP8bVector3f(Ctx &c, Original orig)
{
    struct Place { float v[3]; };
    pose_between<Place>(c, orig, 1, [](const Place &a, const Place &b, float part) {
        Place mix;
        for (int i = 0; i < 3; i++) mix.v[i] = a.v[i] + (b.v[i] - a.v[i]) * part;
        return mix;
    });
}

void HOOK_BuildQuaternionTable__14AnimatedDriverP10eAnimationP11bQuaternionP8bVector3(Ctx &c, Original orig)
{
    drawing_driver = settings.race_steps() > PS2_STEPS, driver_past = 0;
    orig(c);
    drawing_driver = false;
}
void HOOK_CalculateSteeringFrameNumber__14AnimatedDriver(Ctx &c, Original orig)
{
    const u32 self = c.r[4].w[0];
    orig(c);
    if (drawing_driver) driver_past = real(LW(self + 28)) - (float)(s32)c.r[2].w[0];
}
void HOOK_GetFrameNumber__15AnimationPlayer(Ctx &c, Original orig)
{
    const Inside inside(c);
    const u32 self = c.r[4].w[0];
    orig(c);
    if (!drawing_driver) return;
    const s32 sixtieths = (s32)(LW(gp() - 19568) - LW(self + 4)), last = (s32)LW(self + 12);
    driver_past = sixtieths > 0 && sixtieths % 2 && (last == -1 || (s32)c.r[2].w[0] < last) ? 0.5f : 0;
}

void HOOK_Render__10NisManagerP5eView(Ctx &c, Original orig)
{
    drawing_scene = settings.race_steps() > PS2_STEPS;
    orig(c);
    drawing_scene = false;
}
void HOOK_SetupForRendering__10NisManager(Ctx &c, Original orig)
{
    const Inside inside(c);
    const u32 self = c.r[4].w[0];
    orig(c);
    const s32 sixtieths = (s32)(LW(gp() - 19564) - LW(self + 72));
    if (!drawing_scene || sixtieths <= 0 || sixtieths % 2 == 0) return;
    for (const u32 person : {LW(self + 128), LW(self + 176)}) {
        const u32 solid = person ? LW(person + 40) : 0;
        if (!solid) continue;
        const int picture = (int)real(person + 48);
        if (picture >= 0 && picture + 1 < (int)LH(solid + 68)) set_real(person + 48, (float)picture + 0.5f);
    }
}
