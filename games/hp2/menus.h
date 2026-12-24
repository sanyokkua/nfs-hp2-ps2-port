// SPDX-License-Identifier: MIT
// What the port adds to the game's menus.
#pragma once
#include <string>

#include "ps2.h"

bool cheats_on(int kind);                   // any thread: 0 effects, 1 cars, 2 cop cars, 3 tracks
bool cheat_on(int code);                    // by its place in the game's table
void cheats_set(int kind, bool on);         // the game's thread (game::later)
void cheat_set(int code, bool on);

void save_when_leaving();                   // the window's thread, as the game is closed from its menus
void set_script_tick();                     // the window's thread: a test's changes of settings (options.cpp)
void exit_in_language();                    // the game's thread: the main menu's Exit, after the language changed
void menu_help(u32 blurb, const std::string &words);        // a screen's help line

void pointer_frame();                       // the game's thread, once a frame of the menus
int pointer_buttons();                      // the buttons the mouse holds: a bit for each Button
bool name_typing_wanted();                  // the player names' screen: the keyboard's letters are the name's
