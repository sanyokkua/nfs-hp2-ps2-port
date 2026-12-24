// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2.
// The Mac's keys as the Windows virtual-key codes the runtime and hp2.ini use, and SDL's names of them (the settings menu's).
#pragma once
#include <SDL3/SDL_scancode.h>
#include <string>

int vk_of(SDL_Scancode sc);                 // 0: a key the game has no code for
int vk_of_name(const std::string &name);    // SDL_GetScancodeName's name -> code; 0 for "" and for an unknown name
std::string name_of_vk(int vk);             // code -> SDL's name; "" for 0 and for an unknown code
