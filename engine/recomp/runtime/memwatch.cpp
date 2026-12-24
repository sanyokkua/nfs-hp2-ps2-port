// memwatch.h
#include "memwatch.h"
#include "ps2.h"

#include <atomic>
#include <cstdlib>

uint32_t g_memwatch_gen[8192];


bool memwatch_watch(uint32_t, uint32_t) { return false; }
bool memwatch_watch_range(uint32_t, uint32_t) { return false; }
void memwatch_frame() {}
void memwatch_stats(uint64_t *faults, uint32_t *watched, uint32_t *busy) { *faults = 0, *watched = 0, *busy = 0; }

