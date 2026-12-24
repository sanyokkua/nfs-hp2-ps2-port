// SPDX-License-Identifier: MIT
// The float unit and the box test. The sums at the end stand for millions of results that were right in the game's five recorded races
// (tools/demo_check.sh), whose checksums a PS2 made: a change that alters any one of them shows here in a second instead of minutes.
#include <chrono>
#include <cstdio>
#include <random>

#include "view_test.h"
#include "workers.h"

volatile u32 g_irq_pending;
u8 g_ram[BLOCK_SIZE + 64], g_spr[SCRATCHPAD_SIZE + 64];
u8 *host_far(u32) { return nullptr; }
void ps2_take_interrupts(Ctx &) {}

static int g_failed;
static void check(bool good, const char *what) { if (!good) g_failed++, printf("FAILED: %s\n", what); }
static void equal(float got, u32 want, const char *what)
{
    if (ee::bits(got) != want) g_failed++, printf("FAILED: %s: %08x, not %08x\n", what, ee::bits(got), want);
}

int main()
{
    ee::host_mode();
    using ee::number;
    // what makes these numbers different from IEEE's
    equal(ee::add(number(0x7F7FFFFF), number(0x7F7FFFFF)), 0x7F7FFFFF, "a sum too large is the largest number");
    equal(ee::mul(number(0xFF7FFFFF), 2.0f), 0xFF7FFFFF, "a product too large keeps its sign");
    equal(ee::div(-1.0f, 0.0f), 0xFF7FFFFF, "a division by zero is the largest number");
    equal(ee::add(1.0f, number(0x33FFFFFF)), 0x3F800000, "sums are cut");
    equal(ee::sub(1.0f, number(0x33800000)), 0x3F7FFFFF, "of a much smaller operand one bit is left");
    equal(ee::sub(1.0f, number(0x33000000)), 0x3F800000, "or its sign");
    volatile float tiny = number(1);            // the compiler must not work it out
    equal(ee::add(tiny, tiny), 0, "denormals are zero");
    equal(ee::mul(1.0f, number(0x40490FDB)), 0x40490FDA, "one times a number can be a unit short");
    equal(ee::mul(number(0x40490FDB), 1.0f), 0x40490FDB, "a number times one is not");
    equal(ee::sqrt(-4.0f), 0x40000000, "the root of the magnitude");
    equal(ee::sqrt(4.0f), 0x40000000, "a root before the tables are there");

    std::mt19937 random(20362);
    const auto any_float = [&] { return number((random() & 0x807FFFFF) | (64 + random() % 128) << 23); };
    u32 sum[5] = {};
    const auto take = [&](int k, float f) { sum[k] = (sum[k] << 5 | sum[k] >> 27) ^ ee::bits(f); };
    // roots and reciprocals are the same with the tables and without
    float roots[2000];
    for (int i = 0; i < 2000; i++) roots[i] = std::fabs(any_float());
    u32 before = 0, after = 0;
    for (float f : roots) before = before * 31 + ee::bits(ee::sqrt(f)) * 7 + ee::bits(ee::div(1.0f, f));
    ee::last_unit_tables();
    for (float f : roots) after = after * 31 + ee::bits(ee::sqrt(f)) * 7 + ee::bits(ee::div(1.0f, f));
    check(before == after, "the tables say what the digits say");
    for (int i = 0; i < 2000000; i++) {
        const float a = any_float(), b = any_float();
        take(0, ee::add(a, b)), take(1, ee::mul(a, b)), take(3, ee::sqrt(a));
        if (i < 200000) take(2, ee::div(a, b));
        const ee::Four x = {a, b, b, a}, y = {b, a, 1.0f, a}, p = ee::mul(x, y), s = ee::sub(x, y);
        check(ee::bits(p[0]) == ee::bits(ee::mul(a, b)) && ee::bits(p[1]) == ee::bits(ee::mul(b, a)) && ee::bits(p[3]) == ee::bits(ee::mul(a, a)) &&
              ee::bits(s[0]) == ee::bits(ee::sub(a, b)) && ee::bits(s[2]) == ee::bits(ee::sub(b, 1.0f)), "four at once are the same as one by one");
        if (g_failed > 5) return 1;
    }
    printf("sums: %08x %08x %08x %08x\n", sum[0], sum[1], sum[2], sum[3]);
    const u32 want[4] = {0x2ee8f5b1, 0xcb8d1d8b, 0x22f0aa53, 0x73408701};
    for (int i = 0; i < 4; i++) check(sum[i] == want[i], "the sum of many results");

    int unlike = 0;
    for (u32 b = 0; b < 0x10000; b++) unlike += ee::product_short(0x800000, 0x800000 | b) != ee::plain_product_short(b);
    check(!unlike, "the short rule for a power of two is the multiplier's");

    // the box test: whenever the quick way answers, it is the game's answer; half of the boxes have a corner within a hair of a side
    const auto real = [&](float size) { return ((float)(random() >> 8) * 0x1p-23f - 1.0f) * size; };
    int quick_n = 0, wrong = 0, of[3] = {};
    const int BOXES = 1000000;
    for (int i = 0; i < BOXES; i++) {
        const float sizes[4] = {1, 40, 600, 5000}, size = sizes[random() & 3];
        ViewMatrix m;
        for (int r = 0; r < 4; r++) m.row[r] = r < 3 ? ee::Four{real(2), real(2), real(1), real(1)} : ee::Four{real(size), real(size), real(size), std::fabs(real(size))};
        const ee::Four low = {real(size), real(size), real(size * 0.1f), 1}, high = low + ee::Four{real(1) + 1, real(1) + 1, real(1) + 1, 0} * size * 0.04f;
        if (i & 1) {
            const int side = random() % 3;
            ee::Four p = m.row[3];
            for (int k = 0; k < 3; k++) p = ee::add(p, ee::mul(m.row[k], ee::Four{1, 1, 1, 1} * (random() & 1 ? low[k] : high[k])));
            const float to = m.row[3][side] + ((random() & 1 ? 1 : -1) * std::fabs(p[3]) - p[side]);
            m.row[3][side] = number(ee::bits(to) + ((int)(random() % 9) - 4) * (1 << random() % 14));
        }
        const int quick = view_test_quick(low, high, m);
        const u32 exact = view_test_exact(low, high, m);
        of[exact]++;
        quick_n += quick >= 0;
        wrong += quick >= 0 && (u32)quick != exact;
    }
    printf("boxes: %d outside, %d across, %d inside; the quick way answered %d %%, %d wrong\n", of[0], of[1], of[2], quick_n / (BOXES / 100), wrong);
    check(wrong == 0 && of[0] > 1000 && of[1] > 1000 && of[2] > 1000 && quick_n > BOXES / 5, "the box test");

    // pieces: each once, a slot never twice at a time
    std::atomic<int> runs[500] = {}, busy[16] = {}, twice{0};
    run_pieces(500, [&](int i, int slot) {
        if (busy[slot]++) twice++;
        runs[i]++;
        busy[slot]--;
    });
    bool once = !twice;
    for (const auto &r : runs) once &= r == 1;
    check(once, "every piece once");
    printf(g_failed ? "%d failed\n" : "all good\n", g_failed);
    return g_failed != 0;
}
