// SPDX-License-Identifier: MIT
// The parts of ee_float.h that are too long to be inline: the divider's and the root's digits, and the tables made from them.
#include "ee_float.h"

namespace ee {

uint8_t g_reciprocal_up[1 << 20], g_root_up[1 << 21];
std::atomic<bool> g_last_unit_tables;
std::atomic<uint64_t> g_quotients[4096];

// The next digit comes from the remainder, which is kept as two words. The circuit looks at a rough sum: only the low 24 bits of the carry
// word can still carry into the top.
static int next_digit(TwoWords r)
{
    const uint32_t low = 0xFFFFFF;
    const int32_t rough = (int32_t)(((r.sum & ~low) + r.carry) | (r.sum & low));
    return rough >= 1 << 23 ? 1 : rough < -(1 << 24) ? -1 : 0;
}

// takes digit times `what` off the remainder, moves on to the next place, and gives that place's digit
static int step_on(TwoWords &rest, int digit, uint32_t what)
{
    const TwoWords left = digit > 0 ? three_to_two(rest.sum, rest.carry + 1, ~what) : three_to_two(rest.sum, rest.carry, digit ? what : 0);
    const int next = next_digit(digit ? left : rest);       // after a zero the words are looked at as they were
    rest = {left.sum << 1, left.carry << 1};
    return next;
}

// 25 digits, then the 24 bits that are kept. The first digit is always 1.
uint32_t divide_digits(uint32_t a, uint32_t b)
{
    TwoWords rest = {a << 2, 0};
    uint32_t quotient = 0;
    int digit = 1;
    for (int step = 0; step < 25; step++) {
        quotient = 2 * quotient + (uint32_t)digit;
        digit = step_on(rest, digit, b << 2);
    }
    return quotient >> (quotient >> 24 & 1);
}

// The same with the root itself as what is taken off: adding n to the root r adds n (2 r + n) to its square.
uint32_t root_digits(uint32_t a, bool odd)
{
    TwoWords rest = {a << (odd ? 2 : 1), 0};
    uint32_t root = 0;
    int digit = 1;
    for (int step = 0; step < 25; step++) {
        const uint32_t unit = 1u << (24 - step), n = digit > 0 ? unit : digit < 0 ? 0u - unit : 0;
        const uint32_t what = root + n;
        root += 2 * n;
        digit = step_on(rest, digit, what);
    }
    return root >> 2;
}

void last_unit_tables()
{
    host_mode();
    for (uint32_t b = 0; b < 1u << 23; b++) {
        const uint32_t exact = bits(1.0f / number(0x3F800000 | b)) & MANTISSA;
        if ((divide_digits(0x800000, 0x800000 | b) & MANTISSA) != exact) g_reciprocal_up[b >> 3] |= 1 << (b & 7);
    }
    for (uint32_t i = 0; i < 1u << 24; i++) {
        const uint32_t exponent = i >> 23 ? 127 : 128;
        const uint32_t exact = bits(std::sqrt(number(exponent << 23 | (i & MANTISSA)))) & MANTISSA;
        if ((root_digits(0x800000 | (i & MANTISSA), exponent == 128) & MANTISSA) != exact) g_root_up[i >> 3] |= 1 << (i & 7);
    }
    g_last_unit_tables.store(true, std::memory_order_release);
}

}  // namespace ee
