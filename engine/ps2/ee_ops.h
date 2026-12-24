// SPDX-License-Identifier: MIT
// What the translated program calls for the instructions that are more than one expression (engine/ps2/translate/ee.py writes the calls).
// Results are as the EE Core instruction set manual has them. Values in and out: the translated code keeps the registers itself.
#pragma once
#include <arm_neon.h>

#include <cmath>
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

// ---- the float unit. An integer that does not fit becomes the nearest that does
static inline u32 to_int(float f) { return (u32)vcvts_s32_f32(f); }
static inline float from_int(u32 u) { return vcvts_f32_s32((s32)u); }
static inline float larger(float a, float b) { return a > b ? a : b; }
static inline float smaller(float a, float b) { return a < b ? a : b; }

// ---- VU0. The translated code names the lanes: LANES has 8 for x, 4 for y, 2 for z, 1 for w, as the instruction does
template <int LANES> static inline void put(VF &to, Four v)
{
    if (LANES == 15) to.v = v;
    else to.v = __builtin_shufflevector(to.v, v, LANES & 8 ? 4 : 0, LANES & 4 ? 5 : 1, LANES & 2 ? 6 : 2, LANES & 1 ? 7 : 3);
}
static inline Four all(float f) { return Four{f, f, f, f}; }
static inline Four larger(Four a, Four b) { return settle((Four)((FourInts)a & (a > b) | (FourInts)b & ~(a > b))); }
static inline Four smaller(Four a, Four b) { return settle((Four)((FourInts)a & (a < b) | (FourInts)b & ~(a < b))); }
static inline Four magnitude(Four a) { return settle((Four)((FourBits)a & ~SIGN)); }
static inline Four yzx(Four a) { return __builtin_shufflevector(a, a, 1, 2, 0, 3); }
static inline Four zxy(Four a) { return __builtin_shufflevector(a, a, 2, 0, 1, 3); }
static inline Four turned(Four a) { return __builtin_shufflevector(a, a, 1, 2, 3, 0); }

// fixed point with BITS bits after the point
template <int BITS> static inline Four to_fixed(Four a)
{
    if constexpr (BITS == 0) return (Four)vcvtq_s32_f32((float32x4_t)a);
    else return (Four)vcvtq_n_s32_f32((float32x4_t)a, BITS);
}
template <int BITS> static inline Four from_fixed(Four a)
{
    if constexpr (BITS == 0) return (Four)vcvtq_f32_s32((int32x4_t)a);
    else return (Four)vcvtq_n_f32_s32((int32x4_t)a, BITS);
}

// Six bits for the point against a cube of size |w|: +x -x +y -y +z -z from the lowest. The last four answers are kept
static inline void clip(Ctx &c, const VF &point, float w)
{
    const float size = std::fabs(w);
    u32 out = 0;
    for (int i = 0; i < 3; i++) out |= ((u32)(point.f[i] > size) | (u32)(point.f[i] < -size) << 1) << 2 * i;
    c.vclip = (c.vclip << 6 | out) & 0xFFFFFF;
}
// VU0's own data memory, 4 KB: loads and stores that move their address register on
static inline u32 vu_data(u16 quad) { return 0x11004000u + (quad & 255) * 16; }

// ---- 128-bit integers. a and b are the instruction's rs and rt
typedef u32 W4 __attribute__((vector_size(16)));
typedef s32 S4 __attribute__((vector_size(16)));
typedef u16 H8 __attribute__((vector_size(16)));
typedef u8 B16 __attribute__((vector_size(16)));
typedef u64 D2 __attribute__((vector_size(16)));
static inline u128 pand(u128 a, u128 b) { return a & b; }
static inline u128 por(u128 a, u128 b) { return a | b; }
static inline u128 pxor(u128 a, u128 b) { return a ^ b; }
static inline u128 pnor(u128 a, u128 b) { return ~(a | b); }
static inline u128 psubw(u128 a, u128 b) { return (u128)((W4)a - (W4)b); }
static inline u128 psubb(u128 a, u128 b) { return (u128)((B16)a - (B16)b); }
static inline u128 pmaxw(u128 a, u128 b) { return (u128)vmaxq_s32((int32x4_t)a, (int32x4_t)b); }
static inline u128 pminw(u128 a, u128 b) { return (u128)vminq_s32((int32x4_t)a, (int32x4_t)b); }
static inline u128 pextlw(u128 a, u128 b) { return (u128)__builtin_shufflevector((W4)b, (W4)a, 0, 4, 1, 5); }
static inline u128 pextuw(u128 a, u128 b) { return (u128)__builtin_shufflevector((W4)b, (W4)a, 2, 6, 3, 7); }
static inline u128 pcpyld(u128 a, u128 b) { return (u128)__builtin_shufflevector((D2)b, (D2)a, 0, 2); }
static inline u128 pcpyud(u128 a, u128 b) { return (u128)__builtin_shufflevector((D2)a, (D2)b, 1, 3); }
static inline u128 pcpyh(u128, u128 b) { return (u128)__builtin_shufflevector((H8)b, (H8)b, 0, 0, 0, 0, 4, 4, 4, 4); }
static inline u128 prot3w(u128, u128 b) { return (u128)__builtin_shufflevector((W4)b, (W4)b, 1, 2, 0, 3); }
static inline u128 pexew(u128, u128 b) { return (u128)__builtin_shufflevector((W4)b, (W4)b, 2, 1, 0, 3); }
static inline u128 pexcw(u128, u128 b) { return (u128)__builtin_shufflevector((W4)b, (W4)b, 0, 2, 1, 3); }
static inline u128 pmfhi(const Ctx &c) { return (u128)c.hi1 << 64 | c.hi; }
static inline u128 pmflo(const Ctx &c) { return (u128)c.lo1 << 64 | c.lo; }
// a and b as one number, moved right by the shift register's bits
static inline u128 qfsrv(const Ctx &c, u128 a, u128 b)
{
    const int by = (int)(c.sa & 127);
    return by ? b >> by | a << (128 - by) : b;
}
// eight products of halfwords: 0 1 4 5 to lo, 2 3 6 7 to hi, the even ones are the result
static inline u128 pmulth(Ctx &c, u128 a, u128 b)
{
    const S4 low = (S4)vmull_s16(vget_low_s16((int16x8_t)a), vget_low_s16((int16x8_t)b)), high = (S4)vmull_high_s16((int16x8_t)a, (int16x8_t)b);
    c.lo = ((D2)low)[0], c.hi = ((D2)low)[1], c.lo1 = ((D2)high)[0], c.hi1 = ((D2)high)[1];
    return (u128)__builtin_shufflevector(low, high, 0, 2, 4, 6);
}

}  // namespace ee
