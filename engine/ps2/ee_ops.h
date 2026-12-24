// SPDX-License-Identifier: MIT
// What the translated program calls for the instructions that are more than one expression (engine/ps2/translate/ee.py writes the calls).
// Results are as the EE Core instruction set manual has them. Values in and out: the translated code keeps the registers itself.
#pragma once
#include <cstring>

#include "ps2.h"

namespace ee {

static inline u64 sx(u32 v) { return (u64)(s64)(s32)v; }        // a 32-bit result in a 64-bit register

// ---- the stack frame: one piece of memory, found once
template <class T> static inline T frame_get(const u8 *at) { T v; memcpy(&v, at, sizeof v); return v; }
template <class T> static inline void frame_put(u8 *at, T v) { memcpy(at, &v, sizeof v); }

// ---- multiply and divide: pipe 0 has hi and lo, pipe 1 hi1 and lo1. The low word is also the result
static inline u64 set_product(Ctx &c, u64 p, int pipe)
{
    u64 &hi = pipe ? c.hi1 : c.hi, &lo = pipe ? c.lo1 : c.lo;
    hi = sx((u32)(p >> 32));
    return lo = sx((u32)p);
}
static inline u64 old_product(const Ctx &c, int pipe) { return pipe ? c.hi1 << 32 | (u32)c.lo1 : c.hi << 32 | (u32)c.lo; }
static inline u64 mult(Ctx &c, u32 a, u32 b, int pipe) { return set_product(c, (u64)((s64)(s32)a * (s32)b), pipe); }
static inline u64 multu(Ctx &c, u32 a, u32 b, int pipe) { return set_product(c, (u64)a * b, pipe); }
static inline u64 madd(Ctx &c, u32 a, u32 b, int pipe) { return set_product(c, old_product(c, pipe) + (u64)((s64)(s32)a * (s32)b), pipe); }
static inline u64 maddu(Ctx &c, u32 a, u32 b, int pipe) { return set_product(c, old_product(c, pipe) + (u64)a * b, pipe); }

static inline void set_quotient(Ctx &c, u32 quotient, u32 rest, int pipe)
{
    (pipe ? c.lo1 : c.lo) = sx(quotient);
    (pipe ? c.hi1 : c.hi) = sx(rest);
}
// Dividing by zero traps nowhere: the quotient is 1 or -1 against the dividend's sign, the rest is the dividend
static inline void div(Ctx &c, u32 a, u32 b, int pipe)
{
    if (b == 0) set_quotient(c, (s32)a < 0 ? 1u : ~0u, a, pipe);
    else if (b == ~0u) set_quotient(c, 0u - a, 0, pipe);        // the most negative number stays itself
    else set_quotient(c, (u32)((s32)a / (s32)b), (u32)((s32)a % (s32)b), pipe);
}
static inline void divu(Ctx &c, u32 a, u32 b, int pipe)
{
    if (b == 0) set_quotient(c, ~0u, a, pipe);
    else set_quotient(c, a / b, a % b, pipe);
}

// ---- unaligned words and doublewords, a part at a time. The memory is little-endian: "left" is the part up to the address
static inline u64 lwl(u64 old, u32 at)
{
    const u32 keep = 24 - 8 * (at & 3);                         // bits of the register that stay
    return sx((u32)old & ((1u << keep) - 1) | LW(at & ~3u) << keep);
}
static inline u64 lwr(u64 old, u32 at)
{
    const u32 skip = 8 * (at & 3);
    if (!skip) return sx(LW(at));
    const u32 low = (u32)old & ~(~0u >> skip) | LW(at & ~3u) >> skip;
    return old >> 32 << 32 | low;                               // a part of a word leaves the upper half alone
}
static inline u64 ldl(u64 old, u32 at)
{
    const u32 keep = 56 - 8 * (at & 7);
    return old & (((u64)1 << keep) - 1) | LD(at & ~7u) << keep;
}
static inline u64 ldr(u64 old, u32 at)
{
    const u32 skip = 8 * (at & 7);
    return old & ~(~(u64)0 >> skip) | LD(at & ~7u) >> skip;
}
static inline void swl(u32 at, u32 v)
{
    const u32 shift = 24 - 8 * (at & 3), word = at & ~3u;
    SW(word, LW(word) & ~(~0u >> shift) | v >> shift);
}
static inline void swr(u32 at, u32 v)
{
    const u32 shift = 8 * (at & 3), word = at & ~3u;
    SW(word, LW(word) & ((1u << shift) - 1) | v << shift);
}
static inline void sdl(u32 at, u64 v)
{
    const u32 shift = 56 - 8 * (at & 7), word = at & ~7u;
    SD(word, LD(word) & ~(~(u64)0 >> shift) | v >> shift);
}
static inline void sdr(u32 at, u64 v)
{
    const u32 shift = 8 * (at & 7), word = at & ~7u;
    SD(word, LD(word) & (((u64)1 << shift) - 1) | v << shift);
}

}  // namespace ee
