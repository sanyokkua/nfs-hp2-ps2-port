// SPDX-License-Identifier: MIT
// The buttons in the game's texts and in a replay's bar, drawn as the keys or the gamepad's buttons of the device in use.
#pragma once
#include "ps2.h"

void button_icons_frame();                          // the game's thread
u32 button_icons_version();                         // changes with them: the renderer's textures of them are old then
void replay_bar_icons(u32 *pixels, int pitch);      // onto the bar's picture, 640 wide (RGBA, alpha 128 = opaque)

extern bool playstation_pad;                        // the gamepad in use has PlayStation's buttons (kept by window_host.cpp)
extern bool playstation_layouts;                    // the layouts' screen shows PlayStation's
