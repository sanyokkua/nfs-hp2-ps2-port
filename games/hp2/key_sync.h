// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2.
// Player 1's driving keys in the settings menu's controls table (overlay/, its InputMap) and in hp2.ini (settings.keys): one set.
// hp2.ini is the one that counts. A key captured in the table goes to it, as the game's own binding pages did (the key leaves
// whatever action of either player had it); a change made elsewhere (Keyboard Defaults, a profile) shows in the table.
#pragma once
#include "overlay_options.h"
#include "settings.h"

const OverlayControl *key_controls(int *count);     // the table's lines: the PS2's buttons with their driving actions
void key_sync();                                    // main thread: once hp2.ini and the menu are loaded, then every tick

void key_bind(int action, int vk);                  // player 1's (enum Button, ZONE_FREEZE, ZONE_ZOOM); vk 0 = none
