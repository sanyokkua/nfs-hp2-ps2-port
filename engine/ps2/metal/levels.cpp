// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sanyokkua and contributors
//
// A texture's missing levels, for the anisotropic filter (docs/clean-room/P5a-picture.md, 5).
#include "picture.h"

namespace {
constexpr uint32_t PASS = 48;           // the GS's alpha test: greater
uint32_t alpha(uint32_t t) { return t >> 24; }

// a cut-out: nearly all of it clearly gone or clearly there
bool is_cutout(const uint32_t *px, size_t n)
{
    size_t gone = 0, there = 0;
    for (size_t i = 0; i < n; i++) gone += alpha(px[i]) <= PASS, there += alpha(px[i]) >= 2 * PASS;
    return gone * 50 >= n && there * 50 >= n && (gone + there) * 100 >= n * 85;
}
size_t passing(const uint32_t *px, size_t n, double scale)
{
    size_t c = 0;
    for (size_t i = 0; i < n; i++) c += alpha(px[i]) * scale > PASS;
    return c;
}

// four texels' mean; a cut-out's colours count by their alpha, so what is cut away does not darken the edge
uint32_t mean(const uint32_t (&t)[4], bool cutout)
{
    uint32_t a = 0, out = 0;
    for (uint32_t x : t) a += alpha(x);
    for (int shift = 0; shift < 24; shift += 8) {
        uint32_t sum = 0;
        for (uint32_t x : t) sum += (x >> shift & 255) * (cutout && a ? alpha(x) : 1);
        const uint32_t by = cutout && a ? a : 4;
        out |= (sum + by / 2) / by << shift;
    }
    return out | (a + 2) / 4 << 24;
}
}   // namespace

int picture::add_levels(std::vector<uint32_t> &px, int w, int h, int levels)
{
    const auto side = [](int size, int level) { return (size_t)std::max(size >> level, 1); };
    int full = 1;
    while (std::max(w, h) >> full) full++;
    size_t have = 0, all = 0;
    for (int l = 0; l < full; l++) {
        const size_t n = side(w, l) * side(h, l);
        all += n;
        if (l < levels) have += n;
    }
    if (w <= 0 || h <= 0 || levels >= full || px.size() == all) return px.size() == all && w > 0 ? full : levels;
    if (px.size() != have) return levels;               // not laid out as it says
    px.resize(all);
    const size_t base = (size_t)w * h;
    const bool cutout = is_cutout(px.data(), base);
    const double share = (double)passing(px.data(), base, 1.0) / (double)base;
    uint32_t *to = px.data() + have;
    for (int l = levels; l < full; l++) {
        const size_t sw = side(w, l - 1), sh = side(h, l - 1), dw = side(w, l), dh = side(h, l), n = dw * dh;
        const uint32_t *from = to - sw * sh;
        for (size_t y = 0; y < dh; y++)
            for (size_t x = 0; x < dw; x++) {
                const size_t x0 = std::min(2 * x, sw - 1), x1 = std::min(2 * x + 1, sw - 1), y0 = std::min(2 * y, sh - 1) * sw, y1 = std::min(2 * y + 1, sh - 1) * sw;
                to[y * dw + x] = mean({from[y0 + x0], from[y0 + x1], from[y1 + x0], from[y1 + x1]}, cutout);
            }
        if (cutout) {
            // thin parts average away: the alpha is scaled till as many texels pass as in the first level
            double low = 0.25, high = 8.0;
            for (int i = 0; i < 12; i++) {
                const double s = (low + high) / 2;
                ((double)passing(to, n, s) > share * (double)n ? high : low) = s;
            }
            // where many texels share one alpha there is no such scale: the side that is nearer, and rather too much than nothing
            const double want = share * (double)n, s = (double)passing(to, n, high) - want <= want - (double)passing(to, n, low) ? high : low;
            for (size_t i = 0; i < n; i++) to[i] = (to[i] & 0xffffff) | (uint32_t)std::min(std::ceil(alpha(to[i]) * s), 255.0) << 24;
        }
        to += n;
    }
    return full;
}
