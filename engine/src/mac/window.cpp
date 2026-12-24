// SPDX-License-Identifier: MIT
// The program: a window with a Metal layer on the main thread, as macOS wants it, and the game on a thread of its own. The window's events and the
// gamepads go to Input, the settings menu's first to that. Facts: docs/clean-room/P6-window-and-controls.md.
#include "window.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>
#include <pthread.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "input.h"
#include "key_sync.h"
#include "keys.h"
#include "menus.h"
#include "overlay.h"
#include "player.h"
#include "settings.h"

int hp2_game_main();

namespace {
SDL_Window *window;
std::atomic<void *> layer{nullptr};
std::atomic<int> width{0}, height{0}, screen_width{0}, screen_height{0}, refresh_rate{0};

void measure()
{
    int w = 0, h = 0;
    if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) SDL_GetWindowSizeInPixels(window, &w, &h);
    width = w, height = h;
    const SDL_DisplayID screen = SDL_GetDisplayForWindow(window);
    if (const SDL_DisplayMode *now = SDL_GetCurrentDisplayMode(screen)) refresh_rate = (int)(now->refresh_rate + 0.5f);
    if (const SDL_DisplayMode *whole = SDL_GetDesktopDisplayMode(screen)) {
        const float density = whole->pixel_density > 0 ? whole->pixel_density : 1;
        screen_width = (int)((float)whole->w * density + 0.5f), screen_height = (int)((float)whole->h * density + 0.5f);
    }
}

// ---- the pointer: the settings menu's while that is open, else the game's ----
bool pointer_shown = true, menu_has_pointer = false;
void show_pointer(bool on)
{
    if (on == pointer_shown) return;
    pointer_shown = on;
    on ? SDL_ShowCursor() : SDL_HideCursor();
}

void mouse_at(float x, float y)
{
    int w = 0, h = 0;
    SDL_GetWindowSize(window, &w, &h);
    const bool inside = x >= 0 && y >= 0 && x < (float)w && y < (float)h;
    input.mouse_x = inside ? x / (float)w : -1, input.mouse_y = inside ? y / (float)h : -1;
    input.mouse_moves++;
}

// ---- gamepads ----
class Pads {
    struct Slot {
        SDL_Gamepad *pad = nullptr;
        int motors = 0;                     // as last told
        Uint64 told_at = 0;
    } slots[2];
    static constexpr Uint32 SHAKE_FOR = 1000, TELL_AGAIN = 900;     // milliseconds: SDL stops a motor by itself

    bool in_use(SDL_JoystickID id) const
    {
        for (const Slot &s : slots)
            if (s.pad && SDL_GetGamepadID(s.pad) == id) return true;
        return false;
    }
    static int buttons_of(SDL_Gamepad *pad)
    {
        static constexpr struct { SDL_GamepadButton sdl; int bit; } BUTTONS[] = {
            {SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT},
            {SDL_GAMEPAD_BUTTON_START, PAD_START}, {SDL_GAMEPAD_BUTTON_BACK, PAD_BACK}, {SDL_GAMEPAD_BUTTON_LEFT_STICK, PAD_L3}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, PAD_R3},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_LB}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_RB}, {SDL_GAMEPAD_BUTTON_SOUTH, PAD_A}, {SDL_GAMEPAD_BUTTON_EAST, PAD_B},
            {SDL_GAMEPAD_BUTTON_WEST, PAD_X}, {SDL_GAMEPAD_BUTTON_NORTH, PAD_Y}};
        int bits = 0;
        for (const auto &b : BUTTONS)
            if (SDL_GetGamepadButton(pad, b.sdl)) bits |= b.bit;
        return bits;
    }
    static void shake(Slot &s, int small, int large)
    {
        const int motors = (small ? 256 : 0) | large;
        const Uint64 now = SDL_GetTicks();
        if (motors == s.motors && !(motors && now - s.told_at > TELL_AGAIN)) return;
        s.motors = motors, s.told_at = now;
        SDL_RumbleGamepad(s.pad, (Uint16)(large * 257), small ? 0xFFFF : 0, motors ? SHAKE_FOR : 0);
    }

public:
    void find()                             // one came or went
    {
        int count = 0;
        SDL_JoystickID *const all = SDL_GetGamepads(&count);
        for (int i = 0; i < 2; i++) {
            Slot &s = slots[i];
            if (s.pad && !SDL_GamepadConnected(s.pad)) SDL_CloseGamepad(s.pad), s = {};
            for (int k = 0; !s.pad && k < count; k++)
                if (!in_use(all[k]) && (s.pad = SDL_OpenGamepad(all[k]))) fprintf(stderr, "window: gamepad %d is %s\n", i + 1, SDL_GetGamepadName(s.pad));
            const SDL_GamepadType kind = s.pad ? SDL_GetGamepadType(s.pad) : SDL_GAMEPAD_TYPE_UNKNOWN;
            input.pads[i].playstation = kind == SDL_GAMEPAD_TYPE_PS3 || kind == SDL_GAMEPAD_TYPE_PS4 || kind == SDL_GAMEPAD_TYPE_PS5;
            input.pads[i].there = s.pad != nullptr;
        }
        SDL_free(all);
    }
    void read(bool at_rest)                 // at rest: the settings menu has them
    {
        static constexpr SDL_GamepadAxis STICKS[4] = {SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY};
        static constexpr SDL_GamepadAxis TRIGGERS[2] = {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
        for (int i = 0; i < 2; i++) {
            Slot &s = slots[i];
            Gamepad &to = input.pads[i];
            if (!s.pad) continue;
            to.buttons = at_rest ? 0 : buttons_of(s.pad);
            for (int k = 0; k < 4; k++) to.sticks[k] = at_rest ? 0 : SDL_GetGamepadAxis(s.pad, STICKS[k]);
            for (int k = 0; k < 2; k++) to.triggers[k] = at_rest ? 0 : SDL_GetGamepadAxis(s.pad, TRIGGERS[k]);
            const bool may = input.in_front;
            shake(s, may ? to.small_motor.load() : 0, may ? to.large_motor.load() : 0);
        }
    }
    void still()
    {
        for (Slot &s : slots)
            if (s.pad && s.motors) SDL_RumbleGamepad(s.pad, 0, 0, 0);
    }
} pads;

void toggle_fullscreen()
{
    settings.fullscreen = !settings.fullscreen;
    settings_save();
}

void handle(const SDL_Event &e)
{
    switch (e.type) {
    case SDL_EVENT_QUIT: window_quit();
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (e.key.down && overlay_input_blocked()) break;   // not till all keys that closed the menu are up
        if (e.key.down && e.key.mod & SDL_KMOD_GUI && (e.key.scancode == SDL_SCANCODE_RETURN || e.key.scancode == SDL_SCANCODE_F)) {
            if (!e.key.repeat) toggle_fullscreen();
            break;
        }
        input.caps_lock = e.key.mod & SDL_KMOD_CAPS;
        if (const int key = vk_of(e.key.scancode)) input.press({key, e.key.down, e.key.repeat});
        break;
    case SDL_EVENT_MOUSE_MOTION: mouse_at(e.motion.x, e.motion.y); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) input.mouse_down = e.button.down;
        mouse_at(e.button.x, e.button.y);
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (e.wheel.y != 0) input.wheel += (e.wheel.y > 0) == (e.wheel.direction == SDL_MOUSEWHEEL_NORMAL) ? 1 : -1;
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: input.in_front = true; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        input.in_front = false;
        input.let_all_go();                 // their releases go to another window
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED: measure(); break;
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED: pads.find(); break;
    }
}

int fail(const char *what)
{
    fprintf(stderr, "window: %s: %s\n", what, SDL_GetError());
    return 1;
}

bool start_game()
{
    constexpr size_t STACK = 64 << 20;      // the game's calls nest deep
    pthread_attr_t with;
    pthread_attr_init(&with);
    pthread_attr_setstacksize(&with, STACK);
    pthread_t thread;
    return !pthread_create(&thread, &with, [](void *) -> void * {
        const int code = hp2_game_main();
        fprintf(stderr, "window: the game ended (%d)\n", code);
        fflush(nullptr);
        _exit(code);
    }, nullptr);
}
}   // namespace

void *window_metal_layer() { return layer; }
void window_pixels(int &w, int &h) { w = width, h = height; }
void screen_pixels(int &w, int &h) { w = screen_width, h = screen_height; }
int screen_hz() { return refresh_rate; }
void window_quit()
{
    pads.still();
    save_when_leaving();
    fflush(nullptr);
    _exit(0);                               // the game's threads are in the middle of a frame: nothing is taken down
}

// ---- what the settings menu asks (overlay.h) ----
void overlay_host_fullscreen(int on)
{
    settings.fullscreen = on != 0;
    settings_save();
}
void overlay_host_quit() { window_quit(); }
void overlay_host_cursor(int shown)
{
    menu_has_pointer = shown;
    show_pointer(shown);
}

int main(int, char **)
{
    SDL_SetHint(SDL_HINT_MAC_SCROLL_MOMENTUM, "0");
    SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return fail("SDL does not start");
    window = SDL_CreateWindow("Need for Speed: Hot Pursuit 2", 1280, 960, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_METAL);
    const SDL_MetalView view = window ? SDL_Metal_CreateView(window) : nullptr;
    if (!view) return fail("no window");
    layer = SDL_Metal_GetLayer(view);

    const std::string game = player_setup();
    if (game.empty()) return 0;             // not installed: the player was told
    setenv("HP2_DATA", game.c_str(), 1);
    setenv("HP2_PLAYER_DIR", user_dir().c_str(), 1);
    fprintf(stderr, "window: game %s, player's folder %s\n", game.c_str(), user_dir().c_str());
    measure();
    input.in_front = true;
    pads.find();
    settings_load();                        // before the menu and the game: both use them, and a change saves them all
    overlay_settings_load();
    key_sync();
    overlay_set_dead_zone((float)settings.dead_zone / 100);
    overlay_init(window);
    if (!start_game()) return fail("no thread for the game");

    constexpr int WAIT = 4;                 // milliseconds: so often the gamepads are read
    bool fullscreen = false, menu_had_input = false;
    for (;;) {
        SDL_Event e;
        for (bool any = SDL_WaitEventTimeout(&e, WAIT); any; any = SDL_PollEvent(&e))
            if (!overlay_sdl_event(&e)) handle(e);
        overlay_main_tick();
        set_script_tick();
        key_sync();
        const bool menu_has_input = overlay_input_blocked();
        if (menu_has_input && !menu_had_input) input.let_all_go();
        menu_had_input = menu_has_input;
        pads.read(menu_has_input);
        if (!menu_has_pointer) show_pointer(input.pointer);
        if (fullscreen != (settings.fullscreen != 0)) SDL_SetWindowFullscreen(window, fullscreen = !fullscreen);
    }
}
