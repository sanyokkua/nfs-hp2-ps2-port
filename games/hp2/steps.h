// SPDX-License-Identifier: MIT
// What the game made for 30 steps a second and what keeps it the same at 60 (steps.cpp).
#pragma once
#include "ps2.h"

void steps_set_rate();                      // a frame begins: how many steps a second a race may have

// The race's clock in thirtieths of a second. The drivers think by it; a replay has to go on from the count its recording had.
long long race_thirtieth();
void race_thirtieth_restore(long long count);
