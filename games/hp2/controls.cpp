// SPDX-License-Identifier: MIT
// The keyboard, the mouse and the gamepads (engine/src/mac/input.h) as the game's two pads. Facts: docs/clean-room/P6-window-and-controls.md.
#include "controls.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <vector>

#include "button_icons.h"
#include "frame.h"
#include "game.h"
#include "input.h"
#include "menus.h"
#include "pads.h"
#include "settings.h"
#include "window.h"

namespace {
constexpr int FULL = 0xFF;                  // a key's pressure

std::atomic<bool> gamepad{false};           // the device used last

// ---- the pointer shows for a while after the mouse was used ----
using Clock = std::chrono::steady_clock;
constexpr std::chrono::seconds POINTER_STAYS{3};
Clock::time_point mouse_used_at;
bool mouse_used = false;
void use_mouse() { mouse_used = true, mouse_used_at = Clock::now(); }
void use_keyboard() { gamepad = false, mouse_used = false; }
void use_gamepad() { gamepad = true, mouse_used = false; }

// ---- typing ----
struct Typing {
    bool on = false, listening = false;
    bool all_up_first = false;              // after it: what ended it is no button of the game's
    bool enter_was_up = true, escape_was_up = true;
    bool left_shift = false, right_shift = false;
    std::deque<int> waiting;

    // by the key, not by the layout: names have Latin letters only
    int letter(int key) const
    {
        const bool shift = left_shift || right_shift;
        if (key >= 'A' && key <= 'Z') return shift != input.caps_lock ? key : key + 32;
        if (key >= '0' && key <= '9') return !shift ? key : key == '1' ? '!' : key == '3' ? '#' : 0;
        if (key >= KEY_PAD_0 && key <= KEY_PAD_9) return '0' + key - KEY_PAD_0;
        switch (key) {
        case KEY_SPACE: return ' ';
        case KEY_POINT:
        case KEY_PAD_POINT: return shift ? 0 : '.';
        case KEY_LEFT: return TYPED_LEFT;
        case KEY_RIGHT: return TYPED_RIGHT;
        case KEY_HOME: return TYPED_HOME;
        case KEY_END: return TYPED_END;
        case KEY_BACKSPACE: return TYPED_BACKSPACE;
        case KEY_DELETE: return TYPED_DELETE;
        case KEY_ENTER: return enter_was_up ? TYPED_ENTER : 0;
        case KEY_ESCAPE: return escape_was_up ? TYPED_ESCAPE : 0;
        }
        return 0;
    }
    void key(const KeyPress &p)
    {
        if (p.key == KEY_LEFT_SHIFT) left_shift = p.down;
        if (p.key == KEY_RIGHT_SHIFT) right_shift = p.down;
        if (!p.down) {
            if (p.key == KEY_ENTER) enter_was_up = true;
            if (p.key == KEY_ESCAPE) escape_was_up = true;
            return;
        }
        const int ch = letter(p.key);
        if (on ? ch != 0 : listening && !p.repeat && ch >= ' ' && ch < TYPED_DELETE) waiting.push_back(ch);
    }
} typing;

// ---- a test's keys: HP2_KEYSCRIPT names a file of lines "<read, or +reads after the one before> <key, hex> [reads held]" ----
class Script {
    struct Line { long from, held; int key; };
    std::vector<Line> lines;
    long read = -1;

public:
    static constexpr int AS_GAMEPAD = 0xFF, AS_PLAYSTATION = 0xFE;
    bool keys[256] = {};

    Script()
    {
        const char *const name = getenv("HP2_KEYSCRIPT");
        FILE *const file = name ? fopen(name, "r") : nullptr;
        if (!file) return;
        char text[128], when[32];
        while (fgets(text, sizeof text, file)) {
            Line l = {0, 6, 0};
            if (sscanf(text, "%31s %x %ld", when, (unsigned *)&l.key, &l.held) < 2 || when[0] == '#') continue;
            l.key &= 255;
            l.from = when[0] == '+' ? atol(when + 1) + (lines.empty() ? 0 : lines.back().from) : atol(when);
            lines.push_back(l);
        }
        fclose(file);
    }
    bool on() const { return !lines.empty(); }
    template <class Press> void next(Press press)
    {
        read++;
        bool now[256] = {};
        for (const Line &l : lines) now[l.key] |= read >= l.from && read < l.from + l.held;
        for (int k = 0; k < 256; k++) {
            if (now[k] == keys[k]) continue;
            keys[k] = now[k];
            if (k < AS_PLAYSTATION) press(KeyPress{k, now[k], false});
        }
    }
} script;

bool down(int key) { return key && (script.on() ? script.keys[key & 255] : input.keys[key & 255].load()); }
bool has_input() { return script.on() || input.in_front; }

void key_event(const KeyPress &p)
{
    if (p.down && !p.repeat && p.key != KEY_LEFT_CMD && p.key != KEY_RIGHT_CMD) use_keyboard();
    typing.key(p);
}

int wheel_left;
void follow_events()
{
    for (const KeyPress &p : input.take_presses())
        if (!script.on()) key_event(p);

    static int moves = input.mouse_moves, wheel = input.wheel;
    static bool was_down;
    if (const int now = input.mouse_moves; now != moves) moves = now, use_mouse();
    if (const bool now = input.mouse_down; now != was_down) {
        was_down = now;
        if (now) use_keyboard(), use_mouse();
    }
    if (const int now = input.wheel; now != wheel) {
        wheel_left = std::clamp(wheel_left + now - wheel, -4, 4);
        wheel = now;
        use_keyboard(), use_mouse();
    }
}

// ---- gamepads ----
int pad_of(int port) { return settings.second_player ? 1 - port : port; }

struct PadNow {
    bool there = false;
    int buttons = 0;                        // PadBit's
    int left_trigger = 0, right_trigger = 0;            // to 255
    u8 sticks[4] = {0x80, 0x80, 0x80, 0x80};
    int pressure(int bit) const { return bit == PAD_LT ? left_trigger : bit == PAD_RT ? right_trigger : FULL; }
};

u8 stick(int v, int dead, int steering)
{
    if (std::abs(v) < dead) return 0x80;
    float far = (float)(std::abs(v) - dead) / (float)(32768 - dead);
    if (steering != 100) far = std::pow(far, 100.0f / (float)steering);
    const int steps = (int)(far * 128);
    return (u8)std::clamp(v < 0 ? 0x80 - steps : 0x80 + steps, 0, 255);
}

PadNow read_pad(int port, bool driving)
{
    constexpr int RIGHT_DEAD = 8689, TRIGGER_DOWN = 30;
    const Gamepad &g = input.pads[pad_of(port)];
    PadNow now;
    if (!g.there) return now;
    now.there = true;
    now.buttons = g.buttons;
    now.left_trigger = std::clamp(g.triggers[0].load(), 0, 32767) * 255 / 32767, now.right_trigger = std::clamp(g.triggers[1].load(), 0, 32767) * 255 / 32767;
    if (now.left_trigger > TRIGGER_DOWN) now.buttons |= PAD_LT;
    if (now.right_trigger > TRIGGER_DOWN) now.buttons |= PAD_RT;
    const int left_dead = settings.dead_zone * 32768 / 100;
    for (int i = 0; i < 4; i++) now.sticks[i] = stick(g.sticks[i], i < 2 ? RIGHT_DEAD : left_dead, i == 2 && driving ? settings.steering : 100);
    return now;
}
bool any_pad_button() { return read_pad(0, false).buttons || read_pad(1, false).buttons; }

// ---- one pad of the game's ----
struct Report : PadReport {
    void press(int button, int pressure = FULL)
    {
        static constexpr struct { int bit, pressure; } PLACES[BUTTON_COUNT] = {
            {4, 2}, {6, 3}, {7, 1}, {5, 0}, {14, 6}, {15, 7}, {13, 5}, {12, 4}, {10, 8}, {11, 9}, {8, 10}, {9, 11}, {2, -1}, {3, -1}, {0, -1}};
        const auto &to = PLACES[button];
        buttons &= (u16)~(1 << to.bit);
        if (to.pressure >= 0) pressures[to.pressure] = (u8)std::max<int>(pressures[to.pressure], pressure);
    }
    void press_in_menu(int button)          // a direction is the stick's too
    {
        press(button);
        if (button == BUTTON_LEFT) sticks[2] = 0;
        if (button == BUTTON_RIGHT) sticks[2] = 0xFF;
        if (button == BUTTON_UP) sticks[3] = 0;
        if (button == BUTTON_DOWN) sticks[3] = 0xFF;
    }
    void add(const PadNow &pad, bool driving)
    {
        if (!pad.there) return;
        for (int b = 0; b < BUTTON_COUNT; b++)
            if (const int bit = (driving ? race_pad_bit(b) : menu_pad_bit(b)) & pad.buttons) press(b, pad.pressure(bit));
        for (int i = 0; i < 4; i++)
            if (pad.sticks[i] != 0x80) sticks[i] = pad.sticks[i];
    }
};

// A zone camera's key plays a hand on the pad: Triangle, two reads later the second button with it. For a cop these call for help, and Triangle held for
// longer than a second would also change the view when it goes up: there the key is a short press, however long it is held.
struct ZoneKey {
    int reads = 0;
    void follow(bool is_down, int second, Report &to)
    {
        constexpr int ALONE = 2, COP_LIMIT = 6;
        if (!is_down) reads = 0;
        if (!is_down || (reads >= COP_LIMIT && game::player_is_cop())) return;
        to.press(BUTTON_TRIANGLE);
        if (reads++ >= ALONE) to.press(second);
    }
} zone_keys[2][2];

// The keys of a player's own table. not_these: another player's, null without one
void press_actions(int player, Report &to, const Keys *not_these = nullptr)
{
    const auto action = [&](int a) {
        const int key = settings.keys[player].of[a];
        return down(key) && !(not_these && std::find(std::begin(not_these->of), std::end(not_these->of), key) != std::end(not_these->of));
    };
    for (int b = 0; b < BUTTON_COUNT; b++)
        if (action(b)) to.press(b);
    zone_keys[player][0].follow(action(ZONE_FREEZE), BUTTON_L2, to);
    zone_keys[player][1].follow(action(ZONE_ZOOM), BUTTON_R2, to);
}

bool enter_down()                           // with Option it is the window's
{
    return down(KEY_ENTER) && !down(KEY_LEFT_ALT) && !down(KEY_RIGHT_ALT);
}

// Is the keyboard two players' now? Then player 2 has the half that is theirs.
bool one_keyboard_for_two() { return !settings.second_player && !(input.pads[0].there && input.pads[1].there); }
bool two_drive() { return one_keyboard_for_two() && game::drives(0) && game::two_drivers(); }
bool two_choose() { return one_keyboard_for_two() && !game::drives(0) && game::two_choose(); }

// Which device player 1 uses. Only what is new counts: a stick that drifts or a pedal that rests does not take the hints from the keyboard.
void watch_gamepad(const PadNow &pad)
{
    static bool was_there, was_pushed;
    static int held;
    const bool pushed = std::any_of(pad.sticks, pad.sticks + 4, [](u8 v) { return v < 0x40 || v > 0xC0; });
    if (pad.there && (!was_there || pad.buttons & ~held || (pushed && !was_pushed))) use_gamepad();
    if (!pad.there && was_there) gamepad = false;
    was_there = pad.there, was_pushed = pushed, held = pad.buttons;

    const bool scripted = script.keys[Script::AS_PLAYSTATION];
    if (scripted || script.keys[Script::AS_GAMEPAD]) use_gamepad();
    const bool playstation = input.pads[pad_of(0)].playstation;
    playstation_pad = settings.icons ? settings.icons == 2 : playstation || scripted;
    playstation_layouts = settings.icons ? settings.icons == 2 : !pad.there || playstation;
}

bool all_up()
{
    for (int k = KEY_BACKSPACE; k < Script::AS_PLAYSTATION; k++)
        if (down(k)) return false;
    return !any_pad_button();
}

Report first_pad()
{
    Report to;
    if (script.on()) script.next(key_event);
    follow_events();
    if (!has_input()) return to;
    const bool driving = game::drives(0);
    const PadNow pad = read_pad(0, driving);
    watch_gamepad(pad);
    if (typing.on) {
        if (any_pad_button()) use_gamepad();            // whoever types is given the pad's own way
        return to;
    }
    if (typing.all_up_first && !all_up()) return to;
    typing.all_up_first = false;

    keyboard_layout(0, driving && !gamepad);
    if (driving) {
        // Left and Right are the D-pad's alone: the game's own digital steering. A stick at its end would be full lock at once.
        press_actions(0, to, two_drive() ? &settings.keys[1] : nullptr);
        if (enter_down() && game::waits_for_cross()) to.press(BUTTON_CROSS);
    } else {
        const bool shared = two_choose();
        for (int b = 0; b < BUTTON_COUNT; b++) {
            if (b == BUTTON_TRIANGLE || b == BUTTON_START) continue;        // Esc's, below
            const int key = shared ? menu_key_shared(0, b) : menu_key(b);
            if (key == KEY_ENTER ? enter_down() : down(key)) to.press_in_menu(b);
        }
    }
    if (!driving || game::replay_on())
        for (int b = 0, held = pointer_buttons(); b < BUTTON_COUNT; b++)
            if (held >> b & 1) to.press_in_menu(b);
    if (down(KEY_ESCAPE)) {
        if (game::racing() && (!game::menu_over_race() || game::pause_menu())) to.press(BUTTON_START);
        if (!driving) to.press(BUTTON_TRIANGLE);
    }
    to.add(pad, driving);
    return to;
}

Report second_pad()
{
    Report to;
    if (!has_input() || typing.on || typing.all_up_first) return to;
    const bool driving = game::drives(1), drive_by_keys = two_drive();
    keyboard_layout(1, driving && drive_by_keys);
    if (drive_by_keys) {
        press_actions(1, to);
        if (enter_down() && game::waits_for_cross()) to.press(BUTTON_CROSS);
    } else if (two_choose()) {
        for (int b = 0; b < BUTTON_COUNT; b++)
            if (down(menu_key_shared(1, b))) to.press_in_menu(b);
    }
    to.add(read_pad(1, driving), driving);
    return to;
}
}   // namespace

PadReport pad_report(int port) { return port ? second_pad() : first_pad(); }

void pad_motors(int port, bool small, int large)
{
    const bool holds_it = port == 1 || gamepad || game::two_drivers();      // not a pad on the desk while the keyboard drives
    Gamepad &g = input.pads[pad_of(port)];
    g.small_motor = holds_it && small, g.large_motor = holds_it ? large : 0;
}

bool gamepad_in_use() { return gamepad; }

void controls_frame()
{
    follow_events();
    input.pointer = mouse_used && Clock::now() - mouse_used_at < POINTER_STAYS && game::wants_pointer();
}

bool mouse_on_picture(float &x, float &y, bool &is_down)
{
    constexpr float WIDTH = 512, HEIGHT = 444;
    follow_events();
    is_down = false;
    int w = 0, h = 0;
    window_pixels(w, h);
    const float at_x = input.mouse_x, at_y = input.mouse_y;
    if (!input.in_front || w <= 0 || h <= 0 || at_x < 0) return false;
    is_down = input.mouse_down;
    // the picture is as large as the window lets it be, in its middle; a wide one shows more than the 512 at both sides
    const float narrower = game::racing() ? picture_narrow() : 1, shape = 4.0f / 3 / narrower, window_shape = (float)w / (float)h;
    const float across = 0.5f + (at_x - 0.5f) * std::max(window_shape / shape, 1.0f), along = 0.5f + (at_y - 0.5f) * std::max(shape / window_shape, 1.0f);
    x = WIDTH / 2 + (across - 0.5f) * WIDTH / narrower, y = along * HEIGHT;
    return across >= 0 && across <= 1 && along >= 0 && along <= 1;
}

int wheel_notch()
{
    const int one = (wheel_left > 0) - (wheel_left < 0);
    wheel_left -= one;
    return one;
}

void typing_listen(bool on)
{
    if (on && !typing.listening) typing.waiting.clear();
    typing.listening = on;
}
void typing_begin(bool with_kept)
{
    if (!with_kept) typing.waiting.clear();
    typing.enter_was_up = !down(KEY_ENTER), typing.escape_was_up = !down(KEY_ESCAPE);
    typing.on = true;
}
void typing_end() { typing.on = false, typing.all_up_first = true; }
int typing_next()
{
    follow_events();
    if (typing.waiting.empty()) return 0;
    const int ch = typing.waiting.front();
    typing.waiting.pop_front();
    return ch;
}
