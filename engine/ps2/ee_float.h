// SPDX-License-Identifier: MIT
// The arithmetic of the PS2's main processor and of VU0, exact to the bit. The recorded races of the game depend on it.
//
// The numbers look like IEEE floats, but: every exponent is a number's (no infinity, no NaN), denormals are zero, everything is cut toward
// zero, and three circuits are simpler than IEEE asks for:
//   adder        the smaller operand loses its low bits before the addition, all but one of those the shift would push out
//   multiplier   leaves out carries of the lowest partial products: now and then the product is one unit of bit 15 short
//   divider,     find one digit a step (SRT, IEEE ARITH 1995, DOI 10.1109/ARITH.1995.465363) and never correct the last one: the result
//   square root  is the true one cut, or one unit more. Which of the two depends on the mantissas alone.
// So each operation is the Mac's own in the right rounding mode (host_mode), and a correction of one unit in the few cases that need it.
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ee {

static inline uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float number(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

const uint32_t SIGN = 0x80000000u, EXPONENT = 0x7F800000u, MANTISSA = 0x007FFFFFu, LARGEST = 0x7F7FFFFFu;

// Every thread that runs the game's code: round toward zero, denormals are zero. Returns the mode there was.
static inline void restore_mode(uint64_t mode) { __asm__ volatile("msr fpcr, %0" : : "r"(mode)); }
static inline uint64_t host_mode()
{
    uint64_t mode;
    __asm__ volatile("mrs %0, fpcr" : "=r"(mode));
    restore_mode(mode | 3ull << 22 | 1ull << 24);
    return mode;
}

// a result the Mac calls infinite is the largest number, one it calls no number is zero
static inline float settle(float f)
{
    const uint32_t u = bits(f);
    if (__builtin_expect((u & EXPONENT) != EXPONENT, 1)) return f;
    return number(u & MANTISSA ? 0 : (u & SIGN) | LARGEST);
}

// ---- add, subtract
// what the adder leaves of the smaller operand when its exponent is `gap` below the other's
static inline uint32_t shifted_out(uint32_t u, int gap)
{
    const uint32_t kept = gap > 24 ? SIGN : ~0u << (gap - 1 & 31);
    return gap > 0 ? u & kept : u;
}
static inline float add(float a, float b)
{
    const uint32_t x = bits(a), y = bits(b);
    const int gap = (int)(x >> 23 & 255) - (int)(y >> 23 & 255);
    return settle(number(shifted_out(x, -gap)) + number(shifted_out(y, gap)));
}
static inline float sub(float a, float b) { return add(a, number(bits(b) ^ SIGN)); }

// ---- multiply
struct TwoWords { uint32_t sum, carry; };
static inline TwoWords three_to_two(uint32_t a, uint32_t b, uint32_t c) { return {a ^ b ^ c, ((a & b) | (c & (a ^ b))) << 1}; }

// Whether the multiplier's product of two 24-bit mantissas misses one unit of bit 15. It recodes b into digits of -2..2 (Booth, two bits a
// digit) and adds the rows in a tree. Only the low half of the first eight rows matters here. The circuit cuts rows 4 and 5 short, brings
// two of the lost bits back in at other places, forgets the +1 of the negative rows 0 to 4, and drops the low 15 bits of the last two
// words without their carry.
static inline bool product_short(uint32_t a, uint32_t b)
{
    uint32_t row[8], plus_one[8];
    for (int i = 0; i < 8; i++) {
        const uint32_t three = (b << 1) >> 2 * i & 7, ones = ~0u << 2 * i;
        const bool negative = three >= 4 && three <= 6;
        const uint32_t size = three == 0 || three == 7 ? 0 : three == 3 || three == 4 ? 2 * a : a;
        row[i] = size << 2 * i ^ (negative ? ones : 0);
        plus_one[i] = negative ? 1u << 2 * i : 0;
    }
    const TwoWords low = three_to_two(row[1], row[2], row[3]);
    TwoWords high = three_to_two(row[4] & ~0x7FFu, row[5] & ~0xFFFu, row[6]);
    high.carry |= plus_one[6] | (row[5] & 0x800);
    const uint32_t last = row[7] | ((row[5] & 0x400) + plus_one[5]);
    const TwoWords a1 = three_to_two(row[0], low.sum, low.carry), a2 = three_to_two(last, high.sum, high.carry);
    const TwoWords b1 = three_to_two(a1.carry, a2.sum, a2.carry), end = three_to_two(a1.sum, b1.sum, b1.carry);
    return ((end.sum ^ (end.carry + plus_one[7]) ^ a * b) & 0x8000) != 0;
}

// The same where the low 16 bits of a are zero, as in every power of two: the rows are nothing but their signs. The unit is missing when one
// of the negative rows 0 to 4 forgot its +1, or when one of the rows 5 and 7 is negative without the other.
static inline bool plain_product_short(uint32_t b)
{
    const uint32_t negative = b >> 1 & ~(b & b << 1) & 0x5555;      // row i at bit 2 i
    return ((negative & 0x155) | ((negative >> 10 ^ negative >> 14) & 1)) != 0;
}

// The product with that unit taken off; r is the Mac's result. It shows only where the unit is borrowed from the bits that are kept: all of
// the product's bits 15 to 22 are zero, which the caller has looked at.
static inline float shorter_product(uint32_t x, uint32_t y, float r)
{
    const uint32_t a = (x & MANTISSA) | 0x800000, b = (y & MANTISSA) | 0x800000;
    if (!(b & 0xFFFF) || !(x & EXPONENT) || !(y & EXPONENT)) return r;
    uint64_t product = (uint64_t)a * b;
    if (product >> 47 && product & 0x800000) return r;              // bit 23 is cut off too, and lends the unit
    if (a & 0xFFFF ? product_short(a, b) : plain_product_short(b)) product -= 0x8000;
    const int large = (int)(product >> 47), exponent = (int)(x >> 23 & 255) + (int)(y >> 23 & 255) - 127 + large;
    if (exponent < 1 || exponent > 254) return r;
    return number(((x ^ y) & SIGN) | (uint32_t)exponent << 23 | ((uint32_t)(product >> (23 + large)) & MANTISSA));
}
static inline float mul(float a, float b)
{
    const uint32_t x = bits(a), y = bits(b);
    const float r = settle(a * b);
    return __builtin_expect(((x * y) & 0x7F8000) == 0, 0) ? shorter_product(x, y, r) : r;
}
static inline float madd(float acc, float a, float b) { return add(acc, mul(a, b)); }
static inline float msub(float acc, float a, float b) { return sub(acc, mul(a, b)); }

// ---- divide, square root
// the quotient's (root's) 24 bits as the circuit leaves them. Mantissas with their leading one
uint32_t divide_digits(uint32_t a, uint32_t b);
uint32_t root_digits(uint32_t a, bool odd);

// Answers already found. For 1/b and for roots there is one bit for each mantissa, filled by a thread at the start (last_unit_tables);
// other quotients are remembered, both mantissas and the answer in one word, so threads need no lock.
extern uint8_t g_reciprocal_up[1 << 20], g_root_up[1 << 21];
extern std::atomic<bool> g_last_unit_tables;
extern std::atomic<uint64_t> g_quotients[4096];
void last_unit_tables();

static inline bool quotient_up(uint32_t a, uint32_t b)
{
    if (a == 0 && g_last_unit_tables.load(std::memory_order_acquire)) return g_reciprocal_up[b >> 3] >> (b & 7) & 1;
    const uint64_t key = (uint64_t)1 << 47 | (uint64_t)a << 24 | (uint64_t)b << 1;
    std::atomic<uint64_t> &known = g_quotients[(key * 0x9E3779B97F4A7C15ull) >> 52];
    const uint64_t was = known.load(std::memory_order_relaxed);
    if ((was | 1) == (key | 1)) return was & 1;
    const uint32_t x = a | 0x800000, y = b | 0x800000;
    const uint64_t exact = ((uint64_t)x << (x >= y ? 23 : 24)) / y;
    const bool up = divide_digits(x, y) != exact;
    known.store(key | up, std::memory_order_relaxed);
    return up;
}

static inline float div(float a, float b)
{
    const uint32_t x = bits(a), y = bits(b), sign = (x ^ y) & SIGN;
    if (!(y & EXPONENT)) return number(sign | LARGEST);
    if (!(x & EXPONENT)) return number(sign);
    const uint32_t ex = x & EXPONENT, ey = y & EXPONENT;
    if (__builtin_expect(ex == EXPONENT || ey == EXPONENT, 0)) {      // numbers here, not to the Mac
        const uint32_t q = divide_digits((x & MANTISSA) | 0x800000, (y & MANTISSA) | 0x800000);
        const int exponent = (int)(ex >> 23) - (int)(ey >> 23) + ((x & MANTISSA) >= (y & MANTISSA) ? 127 : 126) + (int)(q >> 24);
        if (exponent < 1) return number(sign);
        return number(exponent > 254 ? sign | LARGEST : sign | (uint32_t)exponent << 23 | (q >> 24 ? 0 : q & MANTISSA));
    }
    const float r = a / b;
    const uint32_t u = bits(r);
    if (!(u & EXPONENT)) return r;
    // What is left over after the cut decides. The last digit can only be one too many where the rest is large: from here on (with a
    // margin), else the cut quotient is right. That answers nearly half of them with one more division.
    const double d = 1.0 + (y & MANTISSA) * 0x1p-23, exact = (double)a / (double)b;
    uint64_t wide;
    memcpy(&wide, &exact, 8);
    const double rest = (double)(wide & 0x1FFFFFFF) * 0x1p-29 * d;
    const double from = (x & MANTISSA) >= (y & MANTISSA) ? d - 0.5 : d < 1.5 ? d - 1.0 : 0.5;
    if (rest < from - 0.02) return r;
    if (!quotient_up(x & MANTISSA, y & MANTISSA)) return r;
    return (u & ~SIGN) >= LARGEST ? r : number(u + 1);
}

// of the magnitude; the processor only flags a negative operand
static inline float sqrt(float a)
{
    const uint32_t x = bits(a) & ~SIGN;
    if (!(x & EXPONENT)) return 0.0f;
    const uint32_t i = x & 0xFFFFFF;                                // the mantissa and whether the exponent is odd
    if (__builtin_expect(g_last_unit_tables.load(std::memory_order_acquire) && x < EXPONENT, 1))
        return number(bits(std::sqrt(number(x))) + (g_root_up[i >> 3] >> (i & 7) & 1));
    return number((((x >> 23) + 127) >> 1) << 23 | (root_digits((x & MANTISSA) | 0x800000, !(x & 0x800000)) & MANTISSA));
}
static inline float rsqrt(float a, float b) { return div(a, sqrt(b)); }

// ---- four numbers at once, as VU0 has them: the same results as above, one by one
typedef float Four __attribute__((vector_size(16)));
typedef uint32_t FourBits __attribute__((vector_size(16)));
typedef int32_t FourInts __attribute__((vector_size(16)));

static inline bool any(FourInts v) { return __builtin_reduce_or(v) != 0; }
static inline Four settle(Four f)
{
    if (__builtin_expect(any(((FourBits)f & EXPONENT) == EXPONENT), 0))
        for (int i = 0; i < 4; i++) f[i] = settle(f[i]);
    return f;
}
static inline Four add(Four a, Four b)
{
    const FourBits x = (FourBits)a, y = (FourBits)b;
    const FourInts gap = (FourInts)(x >> 23 & 255) - (FourInts)(y >> 23 & 255);
    const auto kept = [](FourInts g) {                              // a mask as in shifted_out
        const FourBits mask = ~0u << (FourBits)((g - 1) & 31);
        return (FourBits)((g > 24) & (FourInts)(mask * 0 + SIGN)) | (FourBits)((g > 0) & (g <= 24) & (FourInts)mask) | (FourBits)(g <= 0);
    };
    return settle((Four)(x & kept(-gap)) + (Four)(y & kept(gap)));
}
static inline Four sub(Four a, Four b) { return add(a, (Four)((FourBits)b ^ SIGN)); }
static inline Four mul(Four a, Four b)
{
    const FourBits x = (FourBits)a, y = (FourBits)b;
    Four r = settle(a * b);
    const FourInts look = (((x * y) & 0x7F8000) == 0) & ((y & 0xFFFF) != 0);
    if (__builtin_expect(any(look), 0))
        for (int i = 0; i < 4; i++)
            if (look[i]) r[i] = shorter_product(x[i], y[i], r[i]);
    return r;
}

}  // namespace ee
