// SPDX-License-Identifier: MIT
// What the window's thread (window.cpp) and the game's (games/hp2/controls.cpp) tell each other: the keyboard, the mouse and two gamepads as they
// are now, and what the game wants of the motors and the pointer.
#pragma once
#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

// Keys are Windows' virtual-key numbers: hp2.ini has them (keys.h: from SDL's)
enum Key {
    KEY_MOUSE_LEFT = 0x01, KEY_BACKSPACE = 0x08, KEY_TAB = 0x09, KEY_ENTER = 0x0D, KEY_CAPS_LOCK = 0x14, KEY_SPACE = 0x20, KEY_END = 0x23, KEY_HOME = 0x24, KEY_LEFT = 0x25,
    KEY_UP = 0x26, KEY_RIGHT = 0x27, KEY_DOWN = 0x28, KEY_DELETE = 0x2E, KEY_LEFT_CMD = 0x5B, KEY_RIGHT_CMD = 0x5C, KEY_PAD_0 = 0x60, KEY_PAD_9 = 0x69,
    KEY_PAD_POINT = 0x6E, KEY_LEFT_SHIFT = 0xA0, KEY_RIGHT_SHIFT = 0xA1, KEY_LEFT_ALT = 0xA4, KEY_RIGHT_ALT = 0xA5, KEY_POINT = 0xBE
};

struct Gamepad {
    std::atomic<bool> there{false}, playstation{false};
    std::atomic<int> buttons{0};            // PadBit's (settings.h) but for the triggers
    std::atomic<int> sticks[4] = {};        // right x, y, left x, y: -32768 to 32767, down and right are more
    std::atomic<int> triggers[2] = {};      // to 32767
    std::atomic<int> small_motor{0}, large_motor{0};        // the game's wish: on or off; to 255
};

struct KeyPress { int key; bool down, repeat; };

struct Input {
    std::atomic<bool> in_front{false}, caps_lock{false};
    std::atomic<bool> keys[256] = {};
    std::atomic<float> mouse_x{-1}, mouse_y{-1};            // 0 to 1 of the window; below 0 outside
    std::atomic<int> mouse_moves{0}, wheel{0};              // both count on; the wheel up and down
    std::atomic<bool> mouse_down{false};
    std::atomic<bool> pointer{false};                       // the game's wish
    Gamepad pads[2];

    void press(KeyPress p)
    {
        keys[p.key & 255] = p.down;
        const std::lock_guard<std::mutex> hold(lock);
        if (presses.size() < 256) presses.push_back(p);
    }
    void let_all_go()
    {
        for (int k = 0; k < 256; k++)
            if (keys[k]) press({k, false, false});
        mouse_down = false;
    }
    std::vector<KeyPress> take_presses()                    // since the last time, in order
    {
        const std::lock_guard<std::mutex> hold(lock);
        return std::exchange(presses, {});
    }

private:
    std::mutex lock;
    std::vector<KeyPress> presses;
};
inline Input input;
