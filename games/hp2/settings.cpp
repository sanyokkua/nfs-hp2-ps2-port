// SPDX-License-Identifier: MIT
#include "settings.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unistd.h>
#include <vector>

#include "window.h"

constexpr int TAB = 0x09, SPACE = 0x20, LEFT = 0x25, UP = 0x26, RIGHT = 0x27, DOWN = 0x28, LEFT_SHIFT = 0xA0, LEFT_CONTROL = 0xA2;
//                             up   down left  right  cross square circle triangle L1   R1     L2   R2   R3            start select freeze zoom
const Keys DEFAULT_KEYS[2] = {{{TAB, 0, LEFT, RIGHT, UP, DOWN, 'H', 'C', 'Q', SPACE, 'Z', 'X', LEFT_SHIFT, 0, 'R', 'F', 'G'}},
                              {{'T', 0, 'A', 'D', 'W', 'S', 'G', 'V', 'E', 'F', '1', '2', LEFT_CONTROL, 0, 'B', 0, 0}}};
Settings settings;

// ---- the file: each row is read and written by the same line of this table ----
namespace {
struct Row {
    const char *section, *key;
    int Settings::*value;
    int low, high;
    const char *help;
};
const Row ROWS[] = {
    {"video", "fullscreen", &Settings::fullscreen, 0, 1, "1 = fullscreen"},
    {"video", "render_scale", &Settings::render_scale, 20, 200, "percent, in steps of 20"},
    {"video", "aspect", &Settings::aspect, 0, 4, "a race's picture: 0 = 4:3, 1 = the screen's shape, 2 = 16:10, 3 = 16:9, 4 = 21:9"},
    {"video", "aa_mode", &Settings::aa_mode, 0, 2, "anti-aliasing: 0 = off, 1 = MSAA, 2 = SMAA"},
    {"video", "aa_level", &Settings::aa_level, 2, 4, "2 or 4"},
    {"video", "aniso", &Settings::aniso, 0, 16, "anisotropic filtering: 0, 2, 4, 8, 16"},
    {"video", "dithering", &Settings::dithering, 0, 1, "1 = on"},
    {"video", "ambient_occlusion", &Settings::ambient_occlusion, 0, 1, "1 = on, in races"},
    {"video", "ambient_occlusion_reach", &Settings::occlusion_reach, 20, 400, "centimetres"},
    {"video", "ambient_occlusion_strength", &Settings::occlusion_strength, 10, 300, "percent"},
    {"video", "shadow_softness", &Settings::shadow_softness, 25, 200, "percent, for shadows 1 and 2"},
    {"video", "monitor", &Settings::monitor, 0, 16, "0 = where the window is, 1 and up = that screen"},
    {"video", "brightness", &Settings::brightness, -50, 50, "percent"},
    {"video", "contrast", &Settings::contrast, 50, 150, "percent"},
    {"video", "gamma", &Settings::gamma, 50, 200, "percent, above 100 is lighter"},
    {"video", "frame_rate", &Settings::frame_rate, 30, 1000, "30, 60, or more pictures: 120, 240 ...; 1000 = no limit"},
    {"video", "vsync", &Settings::vsync, 0, 1, "1 = pictures wait for the screen"},
    {"video", "draw_distance", &Settings::draw_distance, 100, 600, "percent of the PS2's"},
    {"video", "max_detail", &Settings::max_detail, 0, 1, "1 = always the most detailed models"},
    {"video", "particles", &Settings::particles, 0, 1, "smoke, sparks, dust: 1 = soft edges"},
    {"video", "shadows", &Settings::shadows, 0, 3, "the cars': 0 = the PS2's, 1 = high, 2 = maximum, 3 = ultra"},
    {"video", "reflections", &Settings::reflections, 0, 2, "the cars': 0 = the PS2's, 1 = advanced, 2 = high"},
    {"video", "show_fps", &Settings::show_fps, 0, 1, ""},
    {"video", "fps_corner", &Settings::fps_corner, 0, 3, "0 = top left, 1 = top right, 2 = bottom left, 3 = bottom right"},
    {"video", "fps_size", &Settings::fps_size, 0, 2, "0 = small, 1 = medium, 2 = large"},
    {"audio", "volume", &Settings::volume, 0, 100, "percent"},
    {"extras", "debug_menu", &Settings::debug_menu, 0, 1, "1 = the developers' Debug row in the pause menu"},
    {"extras", "reset_near_police", &Settings::reset_near_police, 0, 1, "a car reset in a chase is caught: 0 = always, as on the PS2, 1 = only with police near"},
    {"extras", "cheat_menu", &Settings::cheat_menu, 0, 1, "1 = the cheats below are on"},
    {"gamepad", "deadzone", &Settings::dead_zone, 0, 50, "the left stick's, percent"},
    {"gamepad", "steering", &Settings::steering, 50, 200, "percent, above 100 is sharper near the middle"},
    {"gamepad", "icons", &Settings::icons, 0, 2, "0 = by the gamepad, 1 = Xbox, 2 = PlayStation"},
    {"gamepad", "player2", &Settings::second_player, 0, 1, "0 = the second gamepad or half of the keyboard, 1 = the first gamepad"},
};
const char *const ACTIONS[ACTION_COUNT] = {"up", "down", "left", "right", "cross", "square", "circle", "triangle", "l1", "r1",
                                           "l2", "r2", "r3", "start", "select", "zone_freeze", "zone_zoom"};

std::string path()
{
    const char *named = getenv("HP2_INI");
    return named ? named : "hp2.ini";
}
std::string trimmed(const std::string &s)
{
    const size_t from = s.find_first_not_of(" \t\r\n"), to = s.find_last_not_of(" \t\r\n");
    return from == std::string::npos ? "" : s.substr(from, to - from + 1);
}
std::string in_case(std::string s, int (*change)(int))
{
    for (char &ch : s) ch = (char)change((unsigned char)ch);
    return s;
}
std::vector<int> numbers(const std::string &text)
{
    std::vector<int> all;
    std::stringstream list(text);
    for (std::string part; std::getline(list, part, ',');) {
        char *end = nullptr;
        const long n = strtol(part.c_str(), &end, 10);
        if (end != part.c_str()) all.push_back((int)n);
    }
    return all;
}
bool is_off(const std::string &value)
{
    const std::string v = in_case(value, tolower);
    return v == "off" || v == "no" || v == "0";
}

void read_line(Settings &s, const std::string &key, const std::string &value)
{
    const std::vector<int> list = numbers(value);
    const int n = list.empty() ? 0 : list[0];
    for (const Row &row : ROWS)
        if (key == row.key) {
            s.*row.value = std::clamp(n, row.low, row.high);
            return;
        }
    for (int player = 0; player < 2; player++)
        for (int a = 0; a < ACTION_COUNT; a++)
            if (key == (player ? "key2_" : "key_") + std::string(ACTIONS[a]))
                s.keys[player].of[a] = n || list.size() < 2 ? n : list[1];      // older files have pairs
    if (key == "window" && list.size() == 2) s.window_w = list[0], s.window_h = list[1];
    if (key == "fullscreen_size" && list.size() == 2) s.full_w = std::max(0, list[0]), s.full_h = std::max(0, list[1]);
    if (key == "aa") s.aa_mode = n >= 2, s.aa_level = n == 2 ? 2 : 4;           // before 0.2.0
    if (key == "log") s.log = !is_off(value);
    if (key == "language" && !value.empty()) s.language = in_case(value, toupper);
    if (key == "cheats") {
        std::fill(std::begin(s.cheats), std::end(s.cheats), 0);
        for (const int i : list)
            if (i >= 0 && i < (int)sizeof s.cheats) s.cheats[i] = 1;
    }
}

// what the ranges alone do not say
void make_valid(Settings &s)
{
    s.render_scale = (s.render_scale + 10) / 20 * 20;
    s.aa_level = s.aa_level >= 4 ? 4 : 2;
    int steps = 0;
    for (const int step : {2, 4, 8, 16})
        if (s.aniso >= step) steps = step;
    s.aniso = steps;
    if (s.frame_rate < 60) s.frame_rate = 30;
    if (s.window_w < 320 || s.window_h < 240) s.window_w = Settings().window_w, s.window_h = Settings().window_h;
    for (int &theirs : s.keys[1].of)            // a key is one player's
        if (theirs && std::count(s.keys[0].of, s.keys[0].of + BUTTON_COUNT, theirs)) theirs = 0;
}

std::string as_text(const Settings &s)
{
    std::ostringstream out;
    out << "; Need for Speed: Hot Pursuit 2 for Mac: settings. The menu in the game (F1) changes them.\n";
    const char *section = "";
    const auto line = [&](const std::string &key, const std::string &value, const std::string &help) {
        std::string text = key + "=" + value;
        if (!help.empty()) text.resize(std::max<size_t>(text.size() + 1, 32), ' '), text += "; " + help;
        out << text << "\n";
    };
    const auto pair = [](int a, int b) { return std::to_string(a) + "," + std::to_string(b); };
    for (const Row &row : ROWS) {
        if (std::string(section) != row.section) {
            section = row.section;
            out << "\n[" << section << "]\n";
            if (section == ROWS[0].section) {
                line("window", pair(s.window_w, s.window_h), "the window's size");
                line("fullscreen_size", pair(s.full_w, s.full_h), "the picture's size in fullscreen, 0,0 = the screen's");
            }
        }
        line(row.key, std::to_string(s.*row.value), row.help);
    }
    out << "\n[game]\n";
    std::string on;
    for (int i = 0; i < (int)sizeof s.cheats; i++)
        if (s.cheats[i]) on += (on.empty() ? "" : ",") + std::to_string(i);
    line("cheats", on, "the numbers of the game's codes that are on");
    line("language", s.language, "");
    line("log", s.log ? "on" : "off", "");
    for (int player = 0; player < 2; player++) {
        out << "\n[keyboard, player " << player + 1 << "]\n";
        for (int a = 0; a < ACTION_COUNT; a++) {
            const int key = s.keys[player].of[a];
            line((player ? "key2_" : "key_") + std::string(ACTIONS[a]), std::to_string(key), std::string(button_job(a)) + ": " + key_label(key));
        }
    }
    return out.str();
}
}   // namespace

void settings_save()
{
    static std::mutex one_at_a_time;
    const std::lock_guard<std::mutex> hold(one_at_a_time);
    const std::string to = path(), beside = to + ".new";
    std::ofstream file(beside, std::ios::binary);
    file << as_text(settings);
    file.close();
    if (!file || rename(beside.c_str(), to.c_str()) != 0) unlink(beside.c_str());
}

void settings_load()
{
    std::ifstream file(path());
    if (!file) return settings_save();
    for (std::string line; std::getline(file, line);) {
        line = line.substr(0, line.find(';'));
        const size_t equals = line.find('=');
        if (equals != std::string::npos) read_line(settings, trimmed(line.substr(0, equals)), trimmed(line.substr(equals + 1)));
    }
    make_valid(settings);
}

// ---- names and fixed keys ----
std::string key_label(int key)
{
    if (!key) return "-";
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return std::string(1, (char)key);
    if (key >= 0x60 && key <= 0x69) return "Num " + std::to_string(key - 0x60);
    if (key >= 0x70 && key <= 0x87) return "F" + std::to_string(key - 0x6F);
    static const struct { int key; const char *name; } NAMED[] = {
        {0x08, "Backspace"}, {TAB, "Tab"}, {0x0D, "Enter"}, {0x14, "Caps Lock"}, {KEY_ESCAPE, "Esc"}, {SPACE, "Space"}, {0x21, "Page Up"},
        {0x22, "Page Down"}, {0x23, "End"}, {0x24, "Home"}, {LEFT, "Left"}, {UP, "Up"}, {RIGHT, "Right"}, {DOWN, "Down"}, {0x2D, "Insert"},
        {0x2E, "Delete"}, {0x5B, "Cmd"}, {0x5C, "Cmd"}, {0x6A, "Num *"}, {0x6B, "Num +"}, {0x6D, "Num -"}, {0x6E, "Num ."}, {0x6F, "Num /"},
        {LEFT_SHIFT, "L Shift"}, {0xA1, "R Shift"}, {LEFT_CONTROL, "L Ctrl"}, {0xA3, "R Ctrl"}, {0xA4, "L Alt"}, {0xA5, "R Alt"}, {0xBA, ";"},
        {0xBB, "="}, {0xBC, ","}, {0xBD, "-"}, {0xBE, "."}, {0xBF, "/"}, {0xC0, "`"}, {0xDB, "["}, {0xDC, "\\"}, {0xDD, "]"}, {0xDE, "'"}};
    for (const auto &named : NAMED)
        if (named.key == key) return named.name;
    return "Key " + std::to_string(key);
}

const char *button_job(int button)
{
    static const char *const JOBS[ACTION_COUNT] = {
        "Cycle HUD", "-", "Steer Left", "Steer Right", "Accelerate", "Brake / Reverse", "Horn / Siren", "Change View", "Look Back", "Handbrake",
        "Shift Down", "Shift Up", "Speed Boost", "Pause", "Reset Car", "Zone Freeze / Helicopter", "Zone Zoom / Road Block"};
    return JOBS[button];
}

int menu_key(int button)
{
    static const int KEYS[BUTTON_COUNT] = {UP, DOWN, LEFT, RIGHT, 0x0D, SPACE, TAB, KEY_ESCAPE, 'Q', 'E', '1', '2', 0, 0x0D, 0x08};
    return KEYS[button];
}
int menu_key_shared(int player, int button)
{
    static const int KEYS[2][BUTTON_COUNT] = {{UP, DOWN, LEFT, RIGHT, 0x0D, 0xA3, TAB, KEY_ESCAPE, 0xBC, 0xBE, 0, 0, 0, 0x0D, 0x08},
                                              {'W', 'S', 'A', 'D', SPACE, 'F', 0x71, 'C', 'Q', 'E', '1', '2', 0, SPACE, 'R'}};
    return KEYS[player][button];
}
// Every button where any pad has it. In the menus B goes back and Y is Help, as Mac players expect; the PS2 has Triangle and Circle.
int race_pad_bit(int button)
{
    static const int BITS[BUTTON_COUNT] = {PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_A, PAD_X, PAD_B, PAD_Y, PAD_LB, PAD_RB, PAD_LT, PAD_RT, PAD_R3,
                                           PAD_START, PAD_BACK};
    return BITS[button];
}
int menu_pad_bit(int button)
{
    return button == BUTTON_TRIANGLE ? PAD_B : button == BUTTON_CIRCLE ? PAD_Y : button == BUTTON_R3 ? 0 : race_pad_bit(button);
}

int race_aspect()
{
    static const int FIXED[] = {0, 0, 16000, 17778, 23704};
    if (settings.aspect != 1) return FIXED[settings.aspect];
    int w = 0, h = 0;
    window_pixels(w, h);
    if (w <= 0 || h <= 0) return 17778;
    const double shape = (double)w / h;
    return shape < 1.58 ? 0 : (int)(std::min(shape, 4.0) * 10000 + 0.5);       // 16:10 and wider; narrower screens have 4:3
}
