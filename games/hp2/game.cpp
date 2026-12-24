// SPDX-License-Identifier: MIT
#include "game.h"

#include "library.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

namespace game {
Ctx *context;

// ---- calls ----
constexpr u32 MALLOC = 0x2577C0, FREE = 0x257850, STRING_HASH = 0x2534A8, SOME_NAME = 0x2B9BB0;      // the last is a string of the game's, for its heap's list

u32 call(u32 function, u32 a0, u32 a1, u32 a2, u32 a3)
{
    Ctx &c = *context;
    const Ctx before = c;
    const u32 arguments[] = {a0, a1, a2, a3};
    for (int i = 0; i < 4; i++) c.r[4 + i].d[0] = sx32(arguments[i]);
    c.r[29].d[0] -= 0x200;                  // room for what the caller of now keeps below its stack pointer
    ps2_call(c, function);
    const u32 result = c.r[2].w[0];
    c = before;
    return result;
}

float real(u32 address)
{
    float value;
    copy_from_guest(&value, address, 4);
    return value;
}
void set_real(u32 address, float value) { copy_to_guest(address, &value, 4); }

u32 allocate(u32 size)
{
    const u32 block = call(MALLOC, size, SOME_NAME, 0, 16);
    if (block) memset(host(block), 0, size);
    return block;
}
void release(u32 block)
{
    if (block) call(FREE, block);
}

u32 lend_text(const std::string &text)
{
    constexpr u32 ROOM = 256, SLOTS = 16;
    static const u32 slots = allocate(ROOM * SLOTS);
    static u32 turn;
    const u32 at = slots + turn++ % SLOTS * ROOM, length = (u32)std::min<size_t>(text.size(), ROOM - 1);
    copy_to_guest(at, text.data(), length);
    SB(at + length, 0);
    return at;
}
u32 name_hash(const std::string &name) { return call(STRING_HASH, lend_text(name)); }

static std::mutex later_lock;
static std::vector<std::function<void()>> later_work;
void later(std::function<void()> work)
{
    const std::lock_guard<std::mutex> hold(later_lock);
    later_work.push_back(std::move(work));
}
void run_later_work()
{
    std::vector<std::function<void()>> now;
    {
        const std::lock_guard<std::mutex> hold(later_lock);
        now.swap(later_work);
    }
    for (const auto &work : now) work();
}

// ---- what it is doing ----
constexpr u32 COP_RACE = 0x31AB0C;
constexpr int FLOW_RACING = 6, TITLE_FILM = 2;
static std::atomic<int> mode_of[2], mode;
static std::atomic<bool> both_choose;

// a word at an offset from the program's data pointer, or behind that pointer; 0 while there is no game yet
static u32 word(int from_gp) { return context ? LW(gp() + (u32)from_gp) : 0; }
static u32 behind(u32 pointer, u32 offset) { return pointer ? LW(pointer + offset) : 0; }

bool racing() { return (int)word(-21420) == FLOW_RACING; }
int input_mode() { return mode; }
bool two_drivers() { return racing() && word(-20920) == 2; }
bool two_choose() { return both_choose; }
bool player_is_cop() { return racing() && LW(COP_RACE) != 0; }
bool waits_for_cross() { return racing() && (mode == BEFORE_RACE || mode == FINISH); }

static u32 screen_node() { return behind(word(-21324), 412); }
u32 menu_list()
{
    const u32 node = screen_node(), screens = node ? node + 8 : 0, first = behind(screens, 0);
    const u32 menu = first == screens ? 0 : behind(first, 8), item = behind(menu, 0);
    return item && item != menu ? menu : 0;
}
u32 menu_hash() { return behind(menu_list(), 20); }
static std::string screen_name() { return guest_text(behind(behind(screen_node(), 16), 8)); }

static bool a_menus(int m) { return m == NO_INPUT || m == PAUSED || m == FINISH; }
bool drives(int player)
{
    // with two drivers one may be busted while the other goes on
    return racing() && !a_menus(two_drivers() ? mode_of[player & 1] : mode) && !menu_list();
}
bool menu_over_race() { return racing() && (mode == NO_INPUT || mode == FINISH || (mode != PAUSED && menu_list())); }
bool pause_menu() { return racing() && menu_list() && screen_name() == "Pause Menu"; }
bool hud_up() { return racing() && (mode == DRIVING || mode == FROZEN_ZONE) && !menu_list(); }

bool replay_on()
{
    using clock = std::chrono::steady_clock;
    static std::atomic<clock::rep> last_seen{0};
    if (!racing()) return last_seen = 0, false;
    const clock::rep now = clock::now().time_since_epoch().count();
    if (behind(word(-22440), 0)) last_seen = now;          // set in every other frame only
    return last_seen && clock::duration(now - last_seen) < std::chrono::milliseconds(250);
}

bool wants_pointer()
{
    if (behind(word(-21156), 12) == TITLE_FILM) return false;
    if (racing()) return mode == PAUSED || mode == FINISH || menu_list() || replay_on();
    const std::string screen = screen_name();
    return !screen.empty() && screen != "BootAutoload";
}
}   // namespace game

using namespace game;

void HOOK_SetInputMode__6Player16PlayerInputModes(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    const u32 player = LW(c.r[4].w[0] + 88) & 1;
    int now = (int)c.r[5].w[0];
    mode_of[player] = now;
    if (two_drivers()) {                    // the mode of one who drives, if one does
        now = mode_of[0];
        for (const auto &theirs : mode_of)
            if (theirs == DRIVING || theirs == FROZEN_ZONE) now = theirs;
    }
    mode = now;
    orig(c);
}

void HOOK_SetTwoPlayerScreenMode__Fi(Ctx &c, void (*orig)(Ctx &))
{
    both_choose = c.r[4].w[0] != 0;
    orig(c);
}
