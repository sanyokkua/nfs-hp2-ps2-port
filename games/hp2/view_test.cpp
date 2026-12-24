// SPDX-License-Identifier: MIT
// ClassifyAABB (0x10ccb0) is asked for every object and every piece of the track. The game puts the box's eight corners through the
// matrix and tests each against its own |w|.
//
// The quick way needs no corners. While w is positive all over the box, "corner x > w" is a sum over the three axes, so its largest and
// smallest value come from the box's middle and its half size: two sums a side of the view, by the Mac's own arithmetic. Every number in it
// is a sum of at most fourteen terms no larger than `most`, and the PS2's arithmetic and the Mac's each lose less than two units in 2^23
// of that a step: together under 2^-17.  A sum further than 2^-15 of `most` from zero has the sign the PS2's would have. Any that is
// nearer: the game's own arithmetic (view_test_exact).
#include "view_test.h"

using ee::Four;
using ee::FourBits;
using ee::FourInts;

template <int LANE> static inline Four lane(Four v) { return __builtin_shufflevector(v, v, LANE, LANE, LANE, LANE); }
static inline Four size_of(Four v) { return (Four)((FourBits)v & ~ee::SIGN); }
static inline Four quad(u32 at) { VF v; v.q = LQ(at); return v.v; }

ViewMatrix view_matrix(u32 at) { return {{quad(at), quad(at + 16), quad(at + 32), quad(at + 48)}}; }

// a vector through a matrix in the game's order of sums
static inline Four through(const ViewMatrix &m, Four v)
{
    const Four xy = ee::add(ee::mul(m.row[0], lane<0>(v)), ee::mul(m.row[1], lane<1>(v)));
    return ee::add(xy, ee::mul(m.row[2], lane<2>(v)));
}
ViewMatrix view_product(const ViewMatrix &a, const ViewMatrix &b)
{
    ViewMatrix out;
    for (int i = 0; i < 4; i++) out.row[i] = ee::add(through(b, a.row[i]), ee::mul(b.row[3], lane<3>(a.row[i])));
    return out;
}

int view_test_quick(Four low, Four high, const ViewMatrix &m)
{
    const Four middle = (low + high) * 0.5f, half = size_of(high - low) * 0.5f, reach = size_of(low) + size_of(high);
    const Four at = m.row[0] * lane<0>(middle) + m.row[1] * lane<1>(middle) + m.row[2] * lane<2>(middle) + m.row[3];
    Four most = size_of(m.row[3]), more = {}, less = {};
    // how far x - w, and -x - w, can move from the middle to a corner
    const auto axis = [&](Four row, Four h, Four r) {
        const Four w = lane<3>(row);
        most += size_of(row) * r;
        more += size_of(row - w) * h;
        less += size_of(row + w) * h;
    };
    axis(m.row[0], lane<0>(half), lane<0>(reach));
    axis(m.row[1], lane<1>(half), lane<1>(reach));
    axis(m.row[2], lane<2>(half), lane<2>(reach));
    const Four near = (most + lane<3>(most)) * 0x1p-15f + 1e-30f;
    // in the last lane of `less` is twice what w moves by
    if (!(at[3] - less[3] * 0.5f > near[3]) || !(near[3] < 1e25f)) return -1;
    const Four over = at - lane<3>(at), under = -at - lane<3>(at);
    const Four sides[4] = {over + more, over - more, under + less, under - less};
    const FourInts xyz = {-1, -1, -1, 0};
    FourInts unsure = {};
    for (const Four &s : sides) unsure |= ~(size_of(s) > near);
    if (ee::any(unsure & xyz)) return -1;
    if (ee::any(((sides[1] > 0) | (sides[3] > 0)) & xyz)) return 0;
    return ee::any(((sides[0] > 0) | (sides[2] > 0)) & xyz) ? 1 : 2;
}

u32 view_test_exact(Four low, Four high, const ViewMatrix &m)
{
    const Four size = ee::sub(high, low);
    const Four x = ee::mul(m.row[0], lane<0>(size)), y = ee::mul(m.row[1], lane<1>(size)), z = ee::mul(m.row[2], lane<2>(size));
    Four corner[8];
    corner[0] = ee::add(through(m, low), m.row[3]);
    corner[1] = ee::add(corner[0], x);
    corner[2] = ee::add(corner[1], y);
    corner[3] = ee::add(corner[0], y);
    for (int i = 0; i < 4; i++) corner[4 + i] = ee::add(corner[i], z);
    FourInts some = {}, every_over = {-1, -1, -1, 0}, every_under = every_over;
    for (const Four &c : corner) {
        const Four w = size_of(lane<3>(c));
        const FourInts over = c > w, under = c < -w;
        some |= over | under;
        every_over &= over;
        every_under &= under;
    }
    if (ee::any(every_over | every_under)) return 0;
    some[3] = 0;
    return ee::any(some) ? 1 : 2;
}

static u32 test(Four low, Four high, const ViewMatrix &m)
{
    const int quick = view_test_quick(low, high, m);
    return quick >= 0 ? (u32)quick : view_test_exact(low, high, m);
}
u32 view_test(const float low[3], const float high[3], const ViewMatrix &m)
{
    return test(Four{low[0], low[1], low[2], 0}, Four{high[0], high[1], high[2], 0}, m);
}

void HOOK_ClassifyAABB__FPC8bVector4T0PC8bMatrix4(Ctx &c, void (*)(Ctx &))
{
    if (g_irq_pending) ps2_take_interrupts(c);
    c.r[2].d[0] = test(quad(c.r[4].w[0]), quad(c.r[5].w[0]), view_matrix(c.r[6].w[0]));
}
