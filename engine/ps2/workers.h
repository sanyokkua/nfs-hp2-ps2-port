// SPDX-License-Identifier: MIT
// Threads: what kind each one is, and work that splits into pieces.
#pragma once
#include <type_traits>

// The system keeps threads the player waits for on the fast cores. A thread says once, at its start, what it is; its name shows in
// profiles. `sums`: it does the game's float arithmetic (ee_float.h).
enum class ThreadIs { on_time, background };
void thread_start(const char *name, ThreadIs kind, bool sums = false);

// Runs work(index, slot) for every index below count, on as many fast cores as there are, and returns when all are done. No order. `slot`
// is below run_slots() and belongs to one core at a time: for a buffer of its own. Not from inside a piece.
int run_slots();
void run_pieces(int count, void (*work)(void *what, int index, int slot), void *what);
template <class F> void run_pieces(int count, F &&work)
{
    run_pieces(count, [](void *what, int index, int slot) { (*(std::remove_reference_t<F> *)what)(index, slot); }, (void *)&work);
}
