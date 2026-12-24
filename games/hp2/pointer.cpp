// SPDX-License-Identifier: MIT
// The mouse in the menus. It has no way of its own into the game: it presses the pad's buttons, so the game chooses, sounds and skips as ever.
#include <algorithm>
#include <atomic>
#include <cmath>

#include "hw.h"
#include "menu_objects.h"
#include "menus.h"
#include "settings.h"

using namespace game;
using menu::Object;
using menu::Screen;

bool window_mouse(float &x, float &y, bool &left);      // in the game's 512 x 448; false: not over the picture
int window_wheel();

static std::atomic<int> held;                           // a bit for each Button
static int frames_left;                                 // two frames down, two up: the game acts on the change
static void press(int button) { held = 1 << button, frames_left = 4; }
int pointer_buttons() { return held; }

namespace {
struct Mouse {
    float x = -1, y = -1;
    bool over = false, down = false, clicked = false, moved = false;
    bool in(float left, float top, float right, float bottom) const { return over && x >= left && x < right && y >= top && y < bottom; }
    bool near(float cx, float cy, float dx, float dy) const { return over && std::fabs(x - cx) < dx && std::fabs(y - cy) < dy; }

    void read()
    {
        const bool was_down = down;
        float new_x = x, new_y = y;
        over = window_mouse(new_x, new_y, down);
        clicked = down && !was_down;
        moved = over && (new_x != x || new_y != y);
        if (over) x = new_x, y = new_y;
    }
} mouse;

// Where the selection is to go: a row of one menu
struct Walk {
    u32 menu = 0, item = 0;
    int presses_left = 0;
    bool then_choose = false;
    void forget() { *this = {}; }
} walk;

constexpr float LINE_MIDDLE = 15;                       // from a text's place to the middle of its line
float object_x(Object o) { return o.x() * menu::PICTURE_X; }
float object_y(Object o) { return o.y() * menu::PICTURE_Y; }

// ---- a replay's bar and its help ----
void replay_bar()
{
    static const struct { float x; int button; bool winds; } SYMBOLS[] = {
        {60.4f, BUTTON_LEFT, true}, {95.2f, BUTTON_SQUARE, false}, {132.0f, BUTTON_CROSS, false}, {166.8f, BUTTON_TRIANGLE, false},
        {202.4f, BUTTON_CIRCLE, false}, {236.0f, BUTTON_RIGHT, true}, {271.6f, BUTTON_SELECT, false}, {308.8f, BUTTON_START, false}};
    const u32 list = LW(gp() - 21324), help = list ? LW(list + 0x1C4) : 0, place = help ? LW(help + 0x14) : 0;
    if (place && real(place + 8) < 640) {               // the help lies over the picture: the button that opened it closes it
        if (mouse.clicked && mouse.over && !frames_left) press(BUTTON_CIRCLE);
        return;
    }
    for (const auto &s : SYMBOLS)
        if (mouse.near(s.x, 396, 15, 30) && (mouse.clicked || (s.winds && mouse.down && held == 1 << s.button))) press(s.button);
}

// ---- a question's two or three buttons, side by side ----
bool question_box()
{
    constexpr u32 UNHIGHLIGHT = 0x16B5F0, HIGHLIGHT = 0x16B618, BUTTON_NAMES = 0xE0105663;
    const u32 list = LW(gp() - 21324);
    for (const u32 slot : {392u, 396u}) {
        const u32 box = list ? LW(list + slot) : 0;
        if (!box || !LB(box)) continue;
        const Screen screen = menu::screen(LW(box + 16));
        const u32 buttons = std::min(LW(box + 4), 3u);
        for (u32 b = 0; b < buttons && screen; b++) {
            const u32 item = LW(box + 76 + 4 * b);
            Object o = item ? screen.named(LW(item + 12)) : Object{};
            if (!o) o = screen.named(BUTTON_NAMES + b);
            if (!o || !o.visible() || !mouse.near(object_x(o), object_y(o) + LINE_MIDDLE, 80, 24)) continue;
            if ((mouse.moved || mouse.clicked) && b != LW(box + 92)) {
                call(UNHIGHLIGHT, box);
                SW(box + 92, b);
                call(HIGHLIGHT, box);
            }
            if (mouse.clicked && !frames_left) press(BUTTON_CROSS);
        }
        return true;
    }
    return false;
}

// ---- a menu's rows ----
bool can_be_chosen(u32 item) { return LW(item + 8) & 1; }

u32 row_under_mouse(u32 ring, Screen screen)
{
    u32 found = 0;
    float nearest = 22;
    for (u32 item = LW(ring); mouse.over && item && item != ring; item = LW(item)) {
        const Object o = can_be_chosen(item) ? screen.named(LW(item + 12)) : Object{};
        if (!o || !o.visible() || mouse.x < object_x(o) - 24) continue;
        const float away = std::fabs(mouse.y - object_y(o) - LINE_MIDDLE);
        if (away < nearest) nearest = away, found = item;
    }
    return found;
}

// one press toward the row, the shorter way round; the game steps over what cannot be chosen
void step(u32 ring)
{
    const u32 now = LW(ring + 8);
    int count = 0, rows_before = 0, from = -1, to = -1;
    for (u32 item = LW(ring); item && item != ring; item = LW(item), count++) {
        if (item == now) from = rows_before;
        if (item == walk.item) to = rows_before;
        rows_before += can_be_chosen(item);
    }
    if (from < 0 || to < 0) return walk.forget();       // not on this menu any more
    if (now == walk.item) {
        if (walk.then_choose) press(BUTTON_CROSS);
        return walk.forget();
    }
    if (walk.presses_left < 0) walk.presses_left = count + 2;
    if (!walk.presses_left--) return walk.forget();
    const int down = (to - from + rows_before) % std::max(rows_before, 1);
    press(down <= rows_before - down ? BUTTON_DOWN : BUTTON_UP);
}

void menu_rows()
{
    const u32 ring = menu_list(), hash = menu_hash();
    const Screen screen = ring ? menu::screen(hash) : Screen{};
    if (walk.item && walk.menu != hash) walk.forget();
    const u32 row = screen ? row_under_mouse(ring, screen) : 0;

    // the word Help at the bottom, with its icon to the left
    const Object help = screen ? screen.find([](Object o) { return o.kind() == Object::TEXT && o.text_id() == 12000 && o.visible(); }) : Object{};
    const bool on_help = help && mouse.in(object_x(help) - 30, object_y(help) - 8, object_x(help) + 40, object_y(help) + 20);
    if (help) help.colour(on_help ? 0x80004080 : 0x80808080);

    if (mouse.moved && row && row != walk.item) walk = {hash, row, -1, false};
    if (mouse.clicked && mouse.over) {
        static const u32 ARROWS[2] = {name_hash("LEFT_ARROW"), name_hash("RIGHT_ARROW")};
        int button = on_help ? BUTTON_CIRCLE : -1;
        for (int side = 0; side < 2 && screen; side++)
            if (const Object arrow = screen.named(ARROWS[side]))
                if (arrow.visible() && mouse.near(object_x(arrow) + 4, object_y(arrow) + 6, 20, 16)) button = side ? BUTTON_RIGHT : BUTTON_LEFT;
        if (button >= 0) {
            if (!frames_left) press(button), walk.forget();
        } else if (row) {
            walk = {hash, row, -1, true};
        } else if (!ring && !frames_left) {
            press(BUTTON_CROSS);                        // "press Start", a film: a click goes on
        }
    }
    if (frames_left) return;
    if (const int wheel = window_wheel()) {
        walk.forget();
        press(wheel > 0 ? BUTTON_UP : BUTTON_DOWN);
    } else if (walk.item) {
        step(ring);
    }
}
}   // namespace

void pointer_frame()
{
    mouse.read();
    if (frames_left && --frames_left <= 2) held = 0;
    if (replay_on() && !menu_list()) return walk.forget(), replay_bar();
    if (drives(0)) return walk.forget();
    if (question_box()) return walk.forget();
    menu_rows();
}
