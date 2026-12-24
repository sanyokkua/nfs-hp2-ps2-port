// SPDX-License-Identifier: MIT
// The hardware's registers that the game still talks to itself: DMA, the VIF1 and the GS's. Facts: docs/clean-room/P3b-system-side.md.
#pragma once
#include "ps2.h"

// causes of the interrupt controller
enum { INTC_GS = 0, INTC_VBLANK_START = 2, INTC_VBLANK_END = 3, INTC_VIF1 = 5 };

bool hardware_load(u32 a, u64 &v);              // false: no such register
bool hardware_store(u32 a, u64 v);
bool hardware_store_quad(u32 a, u128 v);         // the queues
void hardware_vblank();
