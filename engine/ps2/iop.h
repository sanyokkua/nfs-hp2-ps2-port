// SPDX-License-Identifier: MIT
// The PS2's second processor (IOP), which runs the game's sound driver: its memory and registers, as the driver's translated code
// (translate/iop.py) sees them, and what the main processor asks of it. Facts: docs/clean-room/P3b-system-side.md.
#pragma once
#include <string>
#include <vector>

#include "ps2.h"

namespace iop {

// ---- for the main processor's side
// Loads and starts a module; what its start function said, or -1.
int start_module(const std::string &name, const std::vector<u8> &file);
bool serves(u32 server);
bool call(u32 server, u32 function, u32 send, u32 send_size, u32 receive, u32 receive_size);     // false: no such server
void copy_in(u32 to, u32 from, u32 size);       // from the main memory

// ---- memory
constexpr u32 MEMORY = 0x200000;
extern u8 g_memory[MEMORY];

inline u8 *at(u32 a) { return (a & 0x1FFFFFFF) < MEMORY ? g_memory + (a & 0x1FFFFFFF) : nullptr; }
u32 unanswered(const char *what, u32 a);
template <class T> inline T load(u32 a)
{
    const u8 *p = at(a);
    if (!p) return (T)unanswered("load", a);
    T v;
    memcpy(&v, p, sizeof v);
    return v;
}
template <class T> inline void store(u32 a, T v)
{
    if (u8 *p = at(a)) memcpy(p, &v, sizeof v);
    else unanswered("store", a);
}
inline u8 lb(u32 a) { return load<u8>(a); }
inline u16 lh(u32 a) { return load<u16>(a); }
inline u32 lw(u32 a) { return load<u32>(a); }
inline void sb(u32 a, u8 v) { store(a, v); }
inline void sh(u32 a, u16 v) { store(a, v); }
inline void sw(u32 a, u32 v) { store(a, v); }
std::string text(u32 a);

// ---- the processor
struct Registers {
    u32 r[32];
    u32 hi, lo, pc;
};
inline u32 argument(const Registers &c, int n) { return n < 4 ? c.r[4 + n] : lw(c.r[29] + 4 * (u32)n); }

// The kernel's functions, by the names the module's import tables give them; the result is $v0.
typedef u32 (*Service)(Registers &);
void add_service(const char *name, Service service);
void raise(u32 handler, u32 a0, u32 a1);        // handler(a0, a1) as an interrupt, before the next thread's turn

// ---- what the translated code calls
u32 kernel_call(Registers &c, u32 pc);          // an import, or one of the kernel's return addresses; where to go on
u32 no_code(u32 pc, u32 word);                  // no instruction is there: said, and the thread's turn ends

inline void divide(Registers &c, s32 a, s32 b)
{
    if (b == 0) c.lo = a < 0 ? 1 : ~0u, c.hi = (u32)a;
    else if (b == -1) c.lo = 0 - (u32)a, c.hi = 0;
    else c.lo = (u32)(a / b), c.hi = (u32)(a % b);
}
inline void divide(Registers &c, u32 a, u32 b)
{
    if (b == 0) c.lo = ~0u, c.hi = a;
    else c.lo = a / b, c.hi = a % b;
}
// The four instructions for words that lie across two: `off` bits of the word at the address belong to the lower part.
inline u32 lwl(u32 reg, u32 a) { const u32 off = (a & 3) * 8; return (reg & 0x00FFFFFFu >> off) | lw(a & ~3u) << (24 - off); }
inline u32 lwr(u32 reg, u32 a) { const u32 off = (a & 3) * 8; return (reg & ~(~0u >> off)) | lw(a & ~3u) >> off; }
inline void swl(u32 a, u32 v) { const u32 off = (a & 3) * 8; sw(a & ~3u, (lw(a & ~3u) & ~(~0u >> (24 - off))) | v >> (24 - off)); }
inline void swr(u32 a, u32 v) { const u32 off = (a & 3) * 8; sw(a & ~3u, (lw(a & ~3u) & ~(~0u << off)) | v << off); }

void add_sound_services();                      // the sound library, on the chip (iop_sound.cpp)

}   // namespace iop
