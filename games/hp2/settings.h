// SPDX-License-Identifier: MIT
// The port's settings: hp2.ini in the player's folder (HP2_INI names another file). The settings menu (options.cpp) changes them.
#pragma once
#include <string>

// The PS2 pad's buttons, in the order hp2.ini has them
enum Button {
    BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT, BUTTON_CROSS, BUTTON_SQUARE, BUTTON_CIRCLE, BUTTON_TRIANGLE,
    BUTTON_L1, BUTTON_R1, BUTTON_L2, BUTTON_R2, BUTTON_R3, BUTTON_START, BUTTON_SELECT, BUTTON_COUNT,
    ZONE_FREEZE = BUTTON_COUNT, ZONE_ZOOM, ACTION_COUNT         // the two zone cameras: two buttons at once on a pad, a key of its own here
};
constexpr int KEY_ESCAPE = 0x1B;            // keys are Windows' virtual-key numbers, which existing files hold

// A gamepad's buttons as bits
enum PadBit {
    PAD_UP = 1, PAD_DOWN = 2, PAD_LEFT = 4, PAD_RIGHT = 8, PAD_START = 0x10, PAD_BACK = 0x20, PAD_L3 = 0x40, PAD_R3 = 0x80,
    PAD_LB = 0x100, PAD_RB = 0x200, PAD_A = 0x1000, PAD_B = 0x2000, PAD_X = 0x4000, PAD_Y = 0x8000, PAD_LT = 0x10000, PAD_RT = 0x20000
};

struct Keys {
    int of[ACTION_COUNT];                   // 0: none
};
extern const Keys DEFAULT_KEYS[2];

struct Settings {
    // picture
    int fullscreen = 0, window_w = 960, window_h = 720;
    int full_w = 0, full_h = 0;             // the picture's size in fullscreen, 0: the screen's
    int render_scale = 100;                 // percent
    int aspect = 0;                         // 4:3, the screen's, 16:10, 16:9, 21:9
    int aa_mode = 0, aa_level = 4;          // off, MSAA, SMAA; 2 or 4
    int aniso = 0;                          // 0, 2, 4, 8, 16
    int dithering = 0;
    int ambient_occlusion = 0, occlusion_reach = 150, occlusion_strength = 100;     // on/off, centimetres, percent
    int shadow_softness = 100;
    int monitor = 0;                        // 0: where the window is
    int brightness = 0, contrast = 100, gamma = 100;
    int frame_rate = 30;                    // 30; 60; above it 60 steps of the race a second and this many pictures, 1000: no limit
    int vsync = 1;
    int draw_distance = 200;                // percent of the PS2's
    int max_detail = 1;
    int particles = 0, shadows = 0, reflections = 0;
    int show_fps = 0, fps_corner = 0, fps_size = 1;
    // the rest
    int volume = 100;
    int debug_menu = 0, cheat_menu = 0;
    int reset_near_police = 0;              // a car put back on the road in a chase is caught: 0 always, as on the PS2, 1 only with police near
    unsigned char cheats[96] = {};          // by the place in the game's table of codes
    std::string language = "ENGLISH";
    int log = 1;
    // controls
    Keys keys[2] = {DEFAULT_KEYS[0], DEFAULT_KEYS[1]};
    int second_player = 0;                  // 0: the second gamepad or half of the keyboard; 1: the first gamepad
    int dead_zone = 24, steering = 100;     // percent
    int icons = 0;                          // by the gamepad, Xbox, PlayStation

    int samples() const { return aa_mode == 1 ? aa_level : 0; }
    int race_steps() const { return frame_rate >= 60 ? 60 : 30; }       // the race's steps a second: everything that depends on them asks here
    int pictures() const { return frame_rate > 60 ? frame_rate : 0; }   // more pictures than steps: how many a second
};
extern Settings settings;

void settings_load();                       // a missing file is written with the defaults
void settings_save();                       // from any thread; whole or not at all

std::string key_label(int key);             // "Space"
const char *button_job(int button);         // "Accelerate": in the game's first gamepad layout, which the keyboard always has
int menu_key(int button);                   // the menus' keys and gamepad buttons are fixed
int menu_key_shared(int player, int button);    // where both players choose at once on one keyboard
int menu_pad_bit(int button);
int race_pad_bit(int button);
int race_aspect();                          // width over height * 10000, 0: 4:3
