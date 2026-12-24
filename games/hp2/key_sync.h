// NFS Hot Pursuit 2. GPL-3.0-or-later.
// Player 1's driving keys in the settings menu's controls table (overlay/, its InputMap) and in hp2.ini (g_cfg.key): one set.
// hp2.ini is the one that counts. A key captured in the table goes to it, as the game's own binding pages did (the key leaves
// whatever action of either player had it); a change made elsewhere (Keyboard Defaults, a profile) shows in the table.
#pragma once
#include "overlay_options.h"
#include "pcconfig.h"

const OverlayControl *key_controls(int *count);     // the table's lines: the PS2's buttons with their driving actions
void key_sync();                                    // main thread: once hp2.ini and the menu are loaded, then every tick

// the key of a driving action, or of a zone camera (rows PCB_COUNT and PCB_COUNT + 1), of either player: a pair, the first is used
int *key_row(PcConfig &cfg, bool p2, int row);
const int kKeyRows = PCB_COUNT + 2;
void key_bind(int row, int vk);                     // player 1's; vk 0 = none
