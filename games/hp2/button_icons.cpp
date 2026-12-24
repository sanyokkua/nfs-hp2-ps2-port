// SPDX-License-Identifier: MIT
#include "button_icons.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <vector>

#include "game.h"
#include "gs_layout.h"
#include "hw.h"
#include "settings.h"
#include "texts.h"

bool playstation_pad, playstation_layouts = true;

namespace {
struct Colour { float r, g, b, a; };                // 0..255, alpha to 128
constexpr Colour WHITE = {255, 255, 255, 128}, FACE = {38, 38, 42, 128}, RIM = {184, 184, 188, 128};
constexpr u8 PALETTE[16][4] = {{0, 0, 0, 0},         {38, 38, 42, 64},     {38, 38, 42, 128},   {76, 76, 80, 128},   {112, 112, 116, 128}, {148, 148, 152, 128},
                               {184, 184, 188, 128}, {184, 184, 188, 64},  {220, 220, 222, 128}, {255, 255, 255, 128}, {52, 158, 60, 128},   {204, 52, 48, 128},
                               {44, 104, 210, 128},  {208, 168, 24, 128},  {150, 200, 160, 128}, {236, 180, 150, 128}};
enum { ICON_WIDTH = 26, MIDDLE_X = 13, MIDDLE_Y = 14 };

// ---- a font of the game: a sheet of 16 colours and a record for each letter ----
struct Font {
    u32 at, pixels = 0, colours = 0, width = 0;
    explicit Font(const char *name) : at(game::call(0x13FE18, game::name_hash(name)))
    {
        const u32 sheet = at ? game::call(0x1400F8, at) : 0;
        if (!sheet || LB(sheet + 0x28) != 4) return;
        pixels = LW(sheet + 0x90), colours = LW(sheet + 0x94), width = LH(sheet + 0x24);
    }
    bool loaded() const { return pixels && colours; }
    int get(int x, int y) const
    {
        const u32 n = gs::nibble_sent_as_32(width, (u32)x, (u32)y);
        return LB(pixels + n / 2) >> (n & 1) * 4 & 15;
    }
    void set(int x, int y, int colour) const
    {
        const u32 n = gs::nibble_sent_as_32(width, (u32)x, (u32)y), shift = (n & 1) * 4;
        SB(pixels + n / 2, (u8)((LB(pixels + n / 2) & ~(15 << shift)) | colour << shift));
    }
};
struct Letter {
    float x = 0, y = 0, w = 0, h = 0, advance = 0;
    Letter(const Font &font, u8 ch)
    {
        const u32 at = LW(font.at + 8 + ch * 4u);
        if (at) x = game::real(at + 4), y = game::real(at + 8), w = game::real(at + 12), h = game::real(at + 16), advance = game::real(at + 20);
    }
};

// ---- drawing: a shape is its distance from a point, negative inside ----
struct Icon {
    int w, h;
    std::vector<Colour> pixels;                     // premultiplied
    Icon(int w, int h) : w(w), h(h), pixels((size_t)(w * h), Colour{}) {}

    template <class Cover> void paint(Colour c, Cover cover)
    {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const float share = std::clamp(cover(x + 0.5f, y + 0.5f), 0.0f, 1.0f);
                Colour &under = pixels[(size_t)(y * w + x)];
                const auto over = [&](float now, float was) { return now * share + was * (1 - share); };
                under = {over(c.r, under.r), over(c.g, under.g), over(c.b, under.b), over(c.a, under.a)};
            }
    }
    void box(float half_w, float half_h, float round, Colour c, float cx = MIDDLE_X, float cy = MIDDLE_Y)
    {
        paint(c, [=](float x, float y) {
            const float dx = std::fabs(x - cx) - half_w + round, dy = std::fabs(y - cy) - half_h + round;
            return 0.5f - (std::hypot(std::fmax(dx, 0.0f), std::fmax(dy, 0.0f)) + std::fmin(std::fmax(dx, dy), 0.0f) - round);
        });
    }
    enum Direction { UP, DOWN, LEFT, RIGHT };
    void arrow(int direction, float cx, float cy, float size)
    {
        paint(WHITE, [=](float x, float y) {
            const float dx = x - cx, dy = y - cy;
            const float along = direction == UP ? -dy : direction == DOWN ? dy : direction == LEFT ? -dx : dx;      // to the point
            const float across = std::fabs(direction <= DOWN ? dx : dy);
            return 0.5f - std::fmax(-along - size * 0.8f, (across * 1.8f + along - size) / 2.06f);
        });
    }
    void words(const Font &font, const std::string &text, float room, float largest)
    {
        float length = 0;
        for (const char ch : text) length += Letter(font, (u8)ch).advance;
        if (length <= 0) return;
        const float scale = std::min(largest, room / length);
        float pen = MIDDLE_X - length * scale / 2;
        for (const char ch : text) {
            const Letter l(font, (u8)ch);
            const float top = MIDDLE_Y - l.h * scale / 2;
            paint(WHITE, [&](float x, float y) {
                float sum = 0;                      // the sheet's letters have a black rim: what is light counts
                constexpr int FINE = 4;
                for (int i = 0; i < FINE * FINE; i++) {
                    const float u = (x - 0.5f + (i % FINE + 0.5f) / FINE - pen) / scale, v = (y - 0.5f + (i / FINE + 0.5f) / FINE - top) / scale;
                    if (u < 0 || v < 0 || u >= l.w || v >= l.h) continue;
                    const u32 colour = font.colours + 4 * (u32)font.get((int)(l.x + u), (int)(l.y + v));
                    sum += std::min(LB(colour) / 220.0f, 1.0f) * LB(colour + 3) / 128.0f;
                }
                return sum / (FINE * FINE);
            });
            pen += l.advance * scale;
        }
    }

    void key(const Font &font, int code)
    {
        box(12, 11, 4, RIM), box(11, 10, 3, FACE);
        if (code >= 0x25 && code <= 0x28) return arrow(std::array{LEFT, UP, RIGHT, DOWN}[(size_t)(code - 0x25)], MIDDLE_X, MIDDLE_Y, 6);
        static const struct { int code; const char *name; } SHORT[] = {
            {0x08, "Bksp"}, {0x0D, "Ent"}, {0x20, "Spc"}, {0x21, "PgUp"}, {0x22, "PgDn"}, {0x2D, "Ins"}, {0x2E, "Del"}, {0xA0, "Shft"}, {0xA1, "Shft"},
            {0xA2, "Ctrl"}, {0xA3, "Ctrl"}, {0xA4, "Opt"}, {0xA5, "Opt"}};
        std::string name = key_label(code).substr(0, 4);
        for (const auto &s : SHORT)
            if (s.code == code) name = s.name;
        if (code >= 0x60 && code <= 0x69) name = "N" + std::to_string(code - 0x60);
        words(font, name, 20, 0.9f);
    }
    void pad(const Font &font, int bit)
    {
        static const struct { int bit; const char *name; Colour colour; } ROUND[] = {
            {PAD_A, "A", {52, 158, 60, 128}}, {PAD_B, "B", {204, 52, 48, 128}}, {PAD_X, "X", {44, 104, 210, 128}}, {PAD_Y, "Y", {208, 168, 24, 128}}};
        for (const auto &r : ROUND)
            if (bit == r.bit) return box(11.5f, 11.5f, 11.5f, r.colour), words(font, r.name, 16, 0.9f);
        static const struct { int bit; float x, y; } CROSS[] = {{PAD_UP, 13, 7.5f}, {PAD_DOWN, 13, 20.5f}, {PAD_LEFT, 6.5f, 14}, {PAD_RIGHT, 19.5f, 14}};
        for (int d = UP; d <= RIGHT; d++)
            if (bit == CROSS[d].bit) {
                box(4, 11, 2, RIM), box(11, 4, 2, RIM), box(3, 10, 1, FACE), box(10, 3, 1, FACE);
                return arrow(d, CROSS[d].x, CROSS[d].y, 3);
            }
        static const struct { int bit; const char *name; } LONG[] = {
            {PAD_LB, "LB"}, {PAD_RB, "RB"}, {PAD_LT, "LT"}, {PAD_RT, "RT"}, {PAD_L3, "LS"}, {PAD_R3, "RS"}, {PAD_START, "Menu"}, {PAD_BACK, "View"}};
        box(12, 8, 7, RIM), box(11, 7, 6, FACE);
        for (const auto &l : LONG)
            if (bit == l.bit) words(font, l.name, 19, 0.75f);
    }
    void arrow_keys()
    {
        box(12, 11, 4, RIM), box(11, 10, 3, FACE);
        arrow(UP, 13, 8.5f, 3), arrow(DOWN, 13, 19.5f, 3), arrow(LEFT, 7.5f, 14, 3), arrow(RIGHT, 18.5f, 14, 3);
    }

    int nearest(int x, int y) const
    {
        const Colour &c = pixels[(size_t)(y * w + x)];
        int best = 0;
        float least = 1e9f;
        for (int i = 0; i < 16; i++) {
            const float share = PALETTE[i][3] / 128.0f;             // premultiplied too: a clear pixel's colour does not count
            const float off = std::hypot(std::hypot(c.r - PALETTE[i][0] * share, c.g - PALETTE[i][1] * share), std::hypot(c.b - PALETTE[i][2] * share, 2 * (c.a - PALETTE[i][3])));
            if (off < least) least = off, best = i;
        }
        return best;
    }
};

// ---- which icon shows what ----
constexpr u32 ICON_LETTERS = 0x2F09C0, LAYOUTS_SCREEN = 0xB6657464;
constexpr int ICONS = 30, L3 = 14, LEFT_STICK = 16, RIGHT_STICK = 21, STICKS_END = 25;
constexpr int BUTTON_OF[16] = {BUTTON_START, BUTTON_SELECT, BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT, BUTTON_CROSS, BUTTON_TRIANGLE,
                               BUTTON_SQUARE, BUTTON_CIRCLE, BUTTON_L1, BUTTON_R1, BUTTON_L2, BUTTON_R2, -1, BUTTON_R3};

struct Looks {
    bool pad = false, driving = false, playstation = false;
    Keys keys = {};
    bool operator==(const Looks &o) const { return pad == o.pad && driving == o.driving && playstation == o.playstation && std::equal(keys.of, keys.of + ACTION_COUNT, o.keys.of); }

    // Cross goes on and Start pauses in a race too, whatever they are bound to
    bool of_race(int button) const { return driving && button != BUTTON_CROSS && button != BUTTON_START; }
    int pad_bit(int icon) const { return icon == L3 ? PAD_L3 : of_race(BUTTON_OF[icon]) ? race_pad_bit(BUTTON_OF[icon]) : menu_pad_bit(BUTTON_OF[icon]); }
    int key(int icon) const
    {
        const int button = BUTTON_OF[icon];
        if (button < 0) return 0;
        return of_race(button) ? keys.of[button] : driving && button == BUTTON_START ? KEY_ESCAPE : menu_key(button);
    }
};
// the disc's icon of a PlayStation pad's button: its button's own
int icon_of_bit(int bit)
{
    for (int icon = 0; icon < 16; icon++)
        if ((icon == L3 ? PAD_L3 : race_pad_bit(BUTTON_OF[icon])) == bit) return icon;
    return -1;
}

// ---- the replay's bar: a flat band with a PS2 button under each symbol ----
constexpr struct { int left, right, button; } BAR[] = {{16, 39, BUTTON_L1}, {62, 89, BUTTON_LEFT}, {107, 131, BUTTON_SQUARE}, {153, 177, BUTTON_CROSS},
    {196, 221, BUTTON_TRIANGLE}, {241, 265, BUTTON_CIRCLE}, {281, 309, BUTTON_RIGHT}, {325, 354, BUTTON_SELECT}, {373, 399, BUTTON_START}};
struct Picture {
    int w = 0, h = 0;
    std::vector<u8> rgba;
};
std::mutex bar_lock;                                // the renderer may take them on another thread
Picture bar_pictures[std::size(BAR)];
std::atomic<u32> version{1};

void repaint(const Looks &looks, const Font &icons, const Font &letters)
{
    // the disc's own sheet, before the first change
    constexpr int SHEET_HEIGHT = 256;
    static std::vector<u8> disc;
    static u8 disc_colours[16][4];
    if (disc.empty()) {
        for (int y = 0; y < SHEET_HEIGHT; y++)
            for (int x = 0; x < (int)icons.width; x++) disc.push_back((u8)icons.get(x, y));
        copy_from_guest(disc_colours, icons.colours, sizeof disc_colours);
    }
    const auto place = [&](int icon) { return Letter(icons, LB(ICON_LETTERS + (u32)icon)); };
    for (int i = 0; i < ICONS; i++) {
        const Letter to = place(i);
        const int left = (int)to.x, top = (int)to.y, w = (int)to.w, h = (int)to.h;
        const bool stick = i >= LEFT_STICK && i < STICKS_END;
        if (looks.playstation) {
            const int same = i < 16 ? icon_of_bit(looks.pad_bit(i)) : -1;
            const Letter from = place(same >= 0 ? same : i);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) icons.set(left + x, top + y, disc[(size_t)(((int)from.y + y) * (int)icons.width + (int)from.x + x)]);
        } else if (i < 16 || stick) {
            Icon icon(w, h);
            if (stick && !looks.pad && i < RIGHT_STICK) icon.arrow_keys();
            else if (stick) icon.pad(letters, i < RIGHT_STICK ? PAD_L3 : PAD_R3);
            else if (looks.pad) icon.pad(letters, looks.pad_bit(i));
            else icon.key(letters, looks.key(i));
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) icons.set(left + x, top + y, icon.nearest(x, y));
        }
    }
    const auto &colours = looks.playstation ? disc_colours : PALETTE;
    copy_to_guest(icons.colours, colours, sizeof PALETTE);

    const std::lock_guard<std::mutex> hold(bar_lock);
    for (size_t b = 0; b < std::size(BAR); b++) {
        const Letter from = place((int)(std::find(BUTTON_OF, BUTTON_OF + 16, BAR[b].button) - BUTTON_OF));
        Picture &p = bar_pictures[b];
        p = {(int)from.w, (int)from.h, {}};
        for (int y = 0; y < p.h; y++)
            for (int x = 0; x < p.w; x++) {
                const u8 *colour = colours[icons.get((int)from.x + x, (int)from.y + y)];
                p.rgba.insert(p.rgba.end(), colour, colour + 4);
            }
    }
}
}   // namespace

void button_icons_frame()
{
    // The layouts' screen shows what a gamepad's buttons do in a race, whatever is in use
    const bool layouts = game::menu_hash() == LAYOUTS_SCREEN, pad_in_use = window_input_kind() == 1;
    Looks now;
    now.pad = pad_in_use || layouts;
    now.driving = layouts || (game::racing() && !game::menu_over_race());
    now.playstation = layouts ? playstation_layouts : pad_in_use && playstation_pad;
    now.keys = settings.keys[0];
    static Looks shown;
    static bool any;
    if (any && now == shown) return;
    const Font icons("BUTTONSOUT"), letters("FONT_A");
    if (!icons.loaded() || !letters.loaded()) return;
    repaint(now, icons, letters);
    shown = now, any = true;
    version++;
    title_text(now.pad ? PRESS_START : PRESS_ENTER);
}

u32 button_icons_version() { return version; }

void replay_bar_icons(u32 *pixels, int pitch)
{
    constexpr int TOP = 29, BOTTOM = 60, MIDDLE = 45;
    const std::lock_guard<std::mutex> hold(bar_lock);
    for (size_t b = 0; b < std::size(BAR); b++) {
        for (int y = TOP; y <= BOTTOM; y++) {               // the old button out: the band's colour beside it
            u32 *row = pixels + y * pitch;
            std::fill(row + BAR[b].left - 2, row + BAR[b].right + 3, row[BAR[b].left - 3]);
        }
        const Picture &p = bar_pictures[b];
        const int left = (BAR[b].left + BAR[b].right + 1 - p.w) / 2, top = MIDDLE - p.h / 2;
        for (int i = 0; i < p.w * p.h; i++) {
            const u8 *from = &p.rgba[(size_t)i * 4];
            u8 *to = (u8 *)(pixels + (top + i / p.w) * pitch + left + i % p.w);
            for (int k = 0; k < 3; k++) to[k] = (u8)(to[k] + (from[k] - to[k]) * from[3] / 128);
        }
    }
}
