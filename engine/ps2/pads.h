// SPDX-License-Identifier: MIT
// The two pads as the game reads them; the port answers (games/<id>/controls.cpp). The game's thread.
#pragma once
#include "ps2.h"

struct PadReport {
    u16 buttons = 0xFFFF;                               // 0: down
    u8 sticks[4] = {0x80, 0x80, 0x80, 0x80};            // right x, y, left x, y; up and left are less
    u8 pressures[12] = {};                              // right, left, up, down, triangle, circle, cross, square, L1, R1, L2, R2
};
PadReport pad_report(int port);
void pad_motors(int port, bool small, int large);       // large: to 255
