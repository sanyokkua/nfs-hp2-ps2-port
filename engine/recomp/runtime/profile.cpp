// HP2_PROFRIP=<seconds>,<start>,<file>: where the game's thread really is, sampled by the instruction pointer every 1 to 3 ms.
// Written every 10 seconds, so closing the game loses little, and apart for what the game is doing: <file> all of it, <file>.drive the race itself,
// <file>.replay30 and <file>.replay60 a replay at that frame rate, <file>.other the rest.
// Unlike HP2_PROFILE it sees the runtime, the driver and the waiting too. The file has "<hits> <module> <rva>" lines; tools/recomp/profrip.py names them
// from the linker's map. The game goes on running.
#include "stall.h"
void profile_start() {}
void stall_watch_start() {}
void stall_render_thread() {}
void stall_frame() {}
void stall_test() {}
StallTimer::StallTimer(std::atomic<int> &t) : to(t), from(0) {}
StallTimer::~StallTimer() {}
