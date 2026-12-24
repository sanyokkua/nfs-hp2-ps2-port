// SPDX-License-Identifier: MIT
// The race's time: even steps, loading at the speed of the Mac's disk, and replays that stay with their recording.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <thread>
#include <vector>

#include "even_step.h"
#include "game.h"
#include "settings.h"

using namespace game;
using Clock = std::chrono::steady_clock;

static u32 world_timer() { return LW(gp() - 19576); }
static bool asked(const char *variable) { return getenv(variable) != nullptr; }

// ---- the step of the frame to come ----
// The game corrects the time it measured by a factor and carries a remainder; what is evened is the time after both.
void HOOK_PrepareRealTimestep__Ff(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    static EvenStep even;
    if (!racing()) {
        even = EvenStep();
        return orig(c);
    }
    const double factor = real(gp() - 29432), remainder = real(gp() - 19584);
    c.f[12].f = (float)((even.next(c.f[12].f * factor) - remainder) / factor);
    orig(c);
    even.took(real(gp() - 19596));
}

// ---- a replay waits for its next step's time by reading the clock over and over; here the thread sleeps until just before ----
static bool in_get_timestep;
void HOOK_GetTimestep__5World(Ctx &c, void (*orig)(Ctx &))
{
    in_get_timestep = true;
    orig(c);
    in_get_timestep = false;
}
void HOOK_bGetTickerDifference__FUiUi(Ctx &c, void (*orig)(Ctx &))
{
    static const bool no_wait = asked("HP2_REPLAYNOWAIT");      // tests: as fast as it goes, the steps are the same
    orig(c);
    if (!in_get_timestep) return;
    if (no_wait) {
        c.f[0].f = 1e9f;
        return;
    }
    const float seconds_left = c.f[20].f - c.f[0].f * c.f[22].f;       // the loop's own test: difference * f22 < f20
    if (seconds_left > 0.0025f && seconds_left < 1) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

// ---- loading: one piece of a file a frame was the pace of a PS2's drive ----
struct LoadingState {
    u32 files_wanted, read, state, left;
    bool operator==(const LoadingState &o) const { return files_wanted == o.files_wanted && read == o.read && state == o.state && left == o.left; }
    bool busy() const { return files_wanted || read; }
    static LoadingState now()
    {
        const u32 ring = gp() - 14696, first = LW(ring);
        if (first == ring) return {LW(gp() - 19944), 0, 0, 0};
        return {LW(gp() - 19944), first, LW(first + 12), LW(first + 24)};
    }
};
void HOOK_ServiceResourceLoading__Fv(Ctx &c, void (*orig)(Ctx &))
{
    constexpr auto SHARE_OF_FRAME = std::chrono::milliseconds(8);       // the loading screen keeps moving
    constexpr int GIVE_UP = 3;
    const Inside inside(c);
    const auto until = Clock::now() + SHARE_OF_FRAME;
    orig(c);
    LoadingState was = LoadingState::now();
    for (int still = 0; was.busy() && still < GIVE_UP && Clock::now() < until;) {
        orig(c);                            // a whole service each time: the game's callers count on a read ending in a later one
        const LoadingState now = LoadingState::now();
        still = now == was ? still + 1 : 0;
        was = now;
    }
}
void HOOK_BeginRead__10QueuedFile(Ctx &c, void (*orig)(Ctx &))
{
    constexpr u32 PIECE = 72;
    SW(c.r[4].w[0] + PIECE, 0x7FFFFFFF);    // the whole file at once, into the buffer that waits for all of it
    orig(c);
}

// ---- replays: every step is checked against the recording ----
enum { RACE_REPLAY = 4, RACE_REPLAY_2 = 5, DEMO_REPLAY = 9 };           // the race coordinator's states
static bool is_replay(u32 state) { return state == RACE_REPLAY || state == RACE_REPLAY_2 || state == DEMO_REPLAY; }
static u32 steps, steps_wrong;
static bool in_check, told_it_left;

void native_dump_next();                    // the renderer: a picture of the next frame

void HOOK_VerifyDebugChecksums__5World(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    const u32 replays = LW(gp() - 22440);
    const u32 differed = replays ? LW(replays + 12) : 0;
    in_check = true;
    orig(c);
    in_check = false;
    if (!replays || !LW(replays) || LW(replays + 4)) return;            // not playing one back
    steps++;
    if (LW(replays + 12) != differed && !steps_wrong++)
        fprintf(stderr, "replay: first difference at step %u, timer %u\n", steps, world_timer());

    static const char *const pictures_at = getenv("HP2_SHOTSTEPS");     // tests: step,step,...
    static const std::string list = "," + std::string(pictures_at ? pictures_at : "") + ",";
    if (pictures_at && list.find("," + std::to_string(steps) + ",") != std::string::npos) native_dump_next();
}

void HOOK_PostMessage__15RaceCoordinator9RCMessagei(Ctx &c, void (*orig)(Ctx &))
{
    constexpr u32 SKIP_REPLAY = 11;
    const Inside inside(c);
    const u32 coordinator = LW(gp() - 22216);
    if (!in_check || c.r[5].w[0] != SKIP_REPLAY || (coordinator && LW(coordinator) == DEMO_REPLAY)) return orig(c);
    // A demo that left its recording is ended, as on a PS2. A replay of the player's own race goes on: they asked to see it.
    if (!told_it_left) fprintf(stderr, "replay: left its recording at step %u (timer %u); it plays on\n", steps + 1, world_timer());
    told_it_left = true;
}

void HOOK_ChangeState__15RaceCoordinator7RCState(Ctx &c, void (*orig)(Ctx &))
{
    static const bool quit_after = asked("HP2_DEMOQUIT");               // tools/demo_check.sh
    static u32 state;
    const u32 next = c.r[5].w[0];
    if (is_replay(state) && next != state) {
        fprintf(stderr, "replay: %u steps in all, %u differ\n", steps, steps_wrong);
        if (quit_after) {
            fflush(stderr);
            _Exit(0);
        }
    }
    if (is_replay(next)) steps = steps_wrong = 0, told_it_left = false;
    state = next;
    orig(c);
}

void HOOK_ChangeGameFlow__F13GameFlowStateT0(Ctx &c, void (*orig)(Ctx &))
{
    // How a demo ended decides where the menus open: played out means the title and its films again. Here they always open where they were left.
    constexpr u32 DEMO_ENDED = 0x2FC1D0, PLAYED_OUT = 1, STOPPED = 2, TO_THE_MENUS = 7;
    if (c.r[4].w[0] == TO_THE_MENUS && LW(DEMO_ENDED) == PLAYED_OUT) SW(DEMO_ENDED, STOPPED);
    orig(c);
}

constexpr u32 WHICH_DEMO = 36;              // in the attract mode's state
void HOOK_ConsiderLaunching__14DemoModeReplay(Ctx &c, void (*orig)(Ctx &))
{
    static const char *const wanted = getenv("HP2_DEMOREPLAY");         // tests: 1 to 5 instead of a random one
    if (wanted) SW(c.r[4].w[0] + WHICH_DEMO, (u32)atoi(wanted));
    orig(c);
}

// ---- what the game's snapshots leave out ----
// The game takes a snapshot of the world twice a second and goes on from it itself, so that a replay can start there. A road block comes out of it
// without its gap, the point the cars steer for, and the racers' turns to think (HOOK_Think) are not in it either. Both are kept here.
long long native_think_state();
void native_think_restore(long long turn);

struct RoadBlock {
    u32 at;
    static constexpr u32 PLACE = 68, GAP = 92;
    struct Point {
        u32 x, y;                           // the floats' words
        bool operator==(const Point &o) const { return x == o.x && y == o.y; }
    };
    Point point(u32 offset) const { return {LW(at + offset), LW(at + offset + 4)}; }
    void gap(Point p) const { SW(at + GAP, p.x), SW(at + GAP + 4, p.y); }
};
static std::vector<RoadBlock> road_blocks()
{
    std::vector<RoadBlock> all;
    const u32 cops = LW(gp() - 15620), count = cops ? std::min(LW(cops + 316), 64u) : 0;
    for (u32 i = 0; i < count; i++) all.push_back({cops + 320 + 120 * i});
    return all;
}
struct LeftOut {
    u32 timer = 0;
    long long turn = 0;
    struct Gap { RoadBlock::Point place, gap; };
    std::vector<Gap> gaps;

    static LeftOut now()
    {
        LeftOut left{world_timer(), native_think_state(), {}};
        for (const RoadBlock block : road_blocks()) left.gaps.push_back({block.point(RoadBlock::PLACE), block.point(RoadBlock::GAP)});
        return left;
    }
    void put_gaps_back() const
    {
        for (const RoadBlock block : road_blocks())
            for (const Gap &g : gaps)
                if (g.place == block.point(RoadBlock::PLACE)) {
                    block.gap(g.gap);
                    break;
                }
    }
};
static std::deque<LeftOut> kept;            // by the snapshots' timers
constexpr size_t MOST_KEPT = 4096;
static bool taking;

void HOOK_TakeSnapshot__13ReplayManagerPCc(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    LeftOut left = LeftOut::now();
    const bool was_taking = taking;
    taking = true;
    orig(c);                                // which also starts from it
    taking = was_taking;
    left.put_gaps_back();
    left.timer = world_timer();
    kept.erase(std::remove_if(kept.begin(), kept.end(), [&](const LeftOut &k) { return k.timer == left.timer; }), kept.end());
    if (kept.size() >= MOST_KEPT) kept.pop_front();
    kept.push_back(std::move(left));
}

void HOOK_RestoreSnapshot__13ReplayManagerP14ReplaySnapshot(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    orig(c);
    const u32 timer = world_timer();
    if (!taking)
        for (const LeftOut &k : kept)
            if (k.timer == timer) native_think_restore(k.turn), k.put_gaps_back();

    // The disc's fourth demo starts a scene from a snapshot with a road block in it. This is the gap that block has when the recording is played
    // through from its start; with it every step of the scene is the recording's.
    constexpr u32 DEMO_STATE = 0x2F0960, THAT_DEMO = 4, THAT_TIMER = 1328074;
    constexpr RoadBlock::Point ITS_GAP = {0xC35C400B, 0x451EFE57};
    if (LW(DEMO_STATE + WHICH_DEMO) != THAT_DEMO || timer != THAT_TIMER) return;
    for (const RoadBlock block : road_blocks())
        if (std::fabs(real(block.at + RoadBlock::PLACE) + 211.068f) < 0.01f && std::fabs(real(block.at + RoadBlock::PLACE + 4) - 2533.61f) < 0.01f) block.gap(ITS_GAP);
}

// ---- which gamepad layout a player has ----
// The keyboard's keys are named by what they do in the first layout, so a player on the keyboard has that one; the layout chosen for the gamepad
// comes back with the gamepad. The game looks at the layout only when a handler is tied to its buttons, so after a change they are tied again.
constexpr u32 KEYBOARD_LAYOUT = 0x1E;
static struct Port {
    bool keyboard, changed;
    u32 chosen;
} ports[2];
static constexpr u32 joystick(int port) { return 0x2F9530 + (u32)port * 0xCC; }
static constexpr u32 LAYOUT = 0xC8;

void keyboard_layout(int port, bool keyboard)
{
    Port &p = ports[port];
    if (p.keyboard == keyboard) {
        if (keyboard && LW(joystick(port) + LAYOUT) != KEYBOARD_LAYOUT) SW(joystick(port) + LAYOUT, KEYBOARD_LAYOUT), p.changed = true;
        return;
    }
    const u32 now = LW(joystick(port) + LAYOUT);
    if (keyboard) p.chosen = now;
    const u32 next = keyboard ? KEYBOARD_LAYOUT : p.chosen;
    p.keyboard = keyboard;
    p.changed |= next != now;
    SW(joystick(port) + LAYOUT, next);
}

void HOOK_GenerateJoyEvents__Fv(Ctx &c, void (*orig)(Ctx &))
{
    constexpr u32 TIE_HANDLER = 0x153C50;
    const Inside inside(c);
    for (int port = 0; port < 2; port++) {
        if (!ports[port].changed) continue;
        ports[port].changed = false;
        const u32 ring = joystick(port);
        for (u32 handler = LW(ring); handler && handler != ring; handler = LW(handler)) call(TIE_HANDLER, ring, handler);
    }
    orig(c);
}
