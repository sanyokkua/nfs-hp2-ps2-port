// SPDX-License-Identifier: MIT
// The game from the outside: calling its functions, and what it is doing now (addresses of SLUS-20362; docs/clean-room/P4-settings-and-menus.md).
#pragma once
#include <functional>
#include <string>

#include "ps2.h"

namespace game {
// ---- calls: only on the game's thread, inside a hook ----
extern Ctx *context;                        // the hook the game's thread is in
struct Inside {                             // a hook that calls the game starts with one of these
    explicit Inside(Ctx &c) { context = &c; }
};
u32 call(u32 function, u32 a0 = 0, u32 a1 = 0, u32 a2 = 0, u32 a3 = 0);
inline u32 gp() { return context->r[28].w[0]; }
float real(u32 address);
void set_real(u32 address, float value);

u32 allocate(u32 size);                     // from the game's heap, zeroed
void release(u32 block);
u32 name_hash(const std::string &name);
u32 lend_text(const std::string &text);     // for a call: good until sixteen more were lent

void later(std::function<void()> work);     // from any thread: run by the game's thread in the menus' next frame
void run_later_work();

// ---- what it is doing: from any thread ----
bool racing();                              // a race, from its loading screen's end to its last menu
int input_mode();                           // enum Mode
enum Mode { NO_INPUT, PAUSED, DRIVING, FROZEN_ZONE, DEMO, BEFORE_RACE, FINISH, INSTANT_REPLAY };
bool drives(int player);                    // the buttons are a car's
bool menu_over_race();
bool pause_menu();
bool waits_for_cross();                     // before a race and after it
bool two_drivers();
bool two_choose();                          // a screen where both players choose at once
bool player_is_cop();
bool replay_on();
bool hud_up();                              // the 2D is the race's own, not a menu's
bool wants_pointer();
u32 menu_hash();                            // of the menu that is up, 0 without one
u32 menu_list();                            // its ring of items, 0 without one
}   // namespace game

void keyboard_layout(int port, bool keyboard);      // the game's thread: the player drives with the keyboard, so has the first gamepad layout (race_time.cpp)
