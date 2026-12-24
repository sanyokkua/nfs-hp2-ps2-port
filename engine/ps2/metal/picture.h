// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sanyokkua and contributors
//
// The picture's parts that need no GPU (tests: engine/ps2/tests/picture_test.mm): its size, when it is shown, its textures' levels.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace picture {
// The picture for a window of w x h pixels: as many lines as its 4:3 box has, of the GS's 448 the TV shows 444. narrow: 4:3 over
// the race's shape, 1 or less; scale in percent.
struct Size {
    int w = 0, h = 0, w43 = 0;              // the race's picture, the 4:3 middle of it
    int lines = 0;
    bool operator==(const Size &o) const { return w == o.w && h == o.h && w43 == o.w43; }
};
inline int lines_for(int w, int h, int scale) { return std::clamp((std::min(h, w * 3 / 4) * std::clamp(scale, 20, 200) + 50) / 100, 224, 4320); }
inline Size size_for(int lines, float narrow)
{
    Size s;
    s.lines = lines;
    s.h = (lines * 448 + 443) / 444;
    s.w43 = (lines * 4 / 3 + 1) & ~1;
    s.w = (int)((float)s.w43 / narrow + 0.5f) & ~1;
    return s;
}

struct Rect {
    int x, y, w, h;
};
// where the picture goes in a window of w x h: the largest box of its shape, in the middle; pixel for pixel where the two are within
// a pixel's rounding
inline Rect box_in(int w, int h, int across, int rows, float shape)
{
    int bw = w, bh = h;
    if ((float)w > (float)h * shape) bw = (int)((float)h * shape + 0.5f);
    else bh = (int)((float)w / shape + 0.5f);
    if (std::abs(bw - across) <= 2 && across <= w) bw = across;
    if (std::abs(bh - rows) <= 2 && rows <= h) bh = rows;
    return {(w - bw) / 2, (h - bh) / 2, bw, bh};
}

// The levels the game does not have, down to one texel (levels: how many are there; px: one after another, RGBA with alpha 0x80 = 1).
// Returns how many there are then.
int add_levels(std::vector<uint32_t> &px, int w, int h, int levels);

// The pictures of a frame at `rate` a second above the game's 60: their places between the last frame (0) and this one (1), 60 / rate
// apart whatever frame they fall in. The frame itself is not always among them.
class Places {
public:
    // the places in this frame, in order
    const std::vector<double> &next(int rate)
    {
        const double step = 60.0 / rate;
        if (rate != rate_ || at_ <= 0 || at_ > step + 1e-6) at_ = step, rate_ = rate;
        out_.clear();
        for (; at_ <= 1.0 + 1e-6; at_ += step) out_.push_back(at_ > 1.0 - 1e-6 ? 1.0 : at_);
        at_ -= 1.0;
        if (at_ < 1e-6) at_ = step;
        return out_;
    }
    void reset() { at_ = 0; }

private:
    double at_ = 0;
    int rate_ = 0;
    std::vector<double> out_;
};
// Unlimited: when the sixtieth of a second begins that a frame is shown for. A frame that comes while the last one's pictures are still being
// made follows straight on it. One that the drawing had to wait for begins as it comes: counted from the old time it would be late, and so
// would all after it, with no time for more than one picture each.
class Spans {
public:
    double begin(double now)
    {
        if (now - done_ > 0.001 || now - begin_ > 2 * LONG || begin_ - now > LONG) begin_ = now;
        return begin_;
    }
    void end(double now) { done_ = now, begin_ += LONG; }
    static constexpr double LONG = 1.0 / 60;

private:
    double begin_ = -1, done_ = -1;
};
// the rate that is drawn: with VSync no more than the screen has; 0: the game's own frames alone
inline int rate_for(int asked, int screen_hz, bool vsync)
{
    // unlimited too: more would only wait for the screen
    if (vsync && screen_hz > 0) asked = std::min(asked, screen_hz);
    if (asked >= 1000) return asked;        // unlimited: as many as there is time for
    return asked > 60 ? asked : 0;
}
}   // namespace picture
