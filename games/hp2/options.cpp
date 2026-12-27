// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2.
//
// options.cpp: this game's rows in the settings menu (overlay/overlay_options.h). Every row is the game's
// own (key NULL): get and set read and write settings, and set saves hp2.ini (settings_save); settings.ini holds nothing of this game's.
//
// Threads: get and set run on the render thread (the menu's). They only store ints, which the renderer reads where it makes the
// frame (settings_key) and the game where it needs them. What calls into the game or writes its memory (the language, the cheats)
// is handed to the game's thread (game::later), which runs it at the frontend's next frame.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "frame.h"
#include "settings.h"
#include "texts.h"
#include "game.h"
#include "menus.h"
#include "overlay_options.h"
#include "overlay.h"
#include "window.h"
#include "key_sync.h"

extern FILE *g_hle_log;

namespace
{
// ---- choice lists ------------------------------------------------------------------------------
// A list of labels that lives as long as the program: the table points into it.
struct Labels
{
    std::vector<std::string> text;
    std::vector<const char *> ptr;
    void add(const std::string &s) { text.push_back(s); }
    const char *const *done()
    {
        ptr.clear();
        for (const std::string &s : text) ptr.push_back(s.c_str());
        return ptr.data();
    }
};
// (a deque would do as well: Labels are made once, in the table's order, and never move after done())
std::vector<Labels *> g_labels;

Labels &new_labels()
{
    g_labels.push_back(new Labels);
    return *g_labels.back();
}

// lo..hi by step, each shown by fmt
const char *const *range_labels(int lo, int hi, int step, std::string (*fmt)(int))
{
    Labels &l = new_labels();
    for (int v = lo; v <= hi; v += step) l.add(fmt(v));
    return l.done();
}

int step_index(int v, int lo, int hi, int step) { return (std::min(std::max(v, lo), hi) - lo + step / 2) / step; }

const char *const k_onoff[] = {"Off", "On"};

void save() { settings_save(); }

int gpu_limit(int what)     // the most the graphics card has: 0 multisampling, 1 anisotropy
{
    int aa = 8, aniso = 16;
    picture_limits(aa, aniso);
    return what ? aniso : aa;
}

// ---- Graphics: the display -----------------------------------------------------------------------
const char *const k_window[] = {"Windowed", "Fullscreen"};
int get_window() { return settings.fullscreen ? 1 : 0; }
void set_window(int c) { settings.fullscreen = c != 0, save(); }     // the window follows it

// Aspect Ratio (settings.aspect, race_aspect): the race's picture. A shape other than the screen's gets black bars; the menus stay 4:3.
const char *const k_aspect[] = {"4:3 (PS2)", "Screen", "16:10", "16:9", "21:9"};
int get_aspect() { return std::min(std::max(settings.aspect, 0), 4); }

// Resolution (fs_w, fs_h): in fullscreen, the size the picture is drawn at before it is scaled to the screen. The renderer takes the
// smaller of it and the screen (picture.mm, follow_window), so only sizes that fit the screen are offered, and only those of the
// chosen shape. 0, 0 is the screen's own size: the sharpest without Render Scale, which is what draws above the screen's size.
struct Size { int w, h; };
const Size k43[] = {{800, 600}, {960, 720}, {1024, 768}, {1280, 960}, {1440, 1080}, {1600, 1200}, {1920, 1440}, {2048, 1536}, {2880, 2160}};
const Size k1610[] = {{1280, 800}, {1440, 900}, {1680, 1050}, {1920, 1200}, {2304, 1440}, {2560, 1600}, {2880, 1800}, {3024, 1890}, {3456, 2160}, {3840, 2400}};
const Size k169[] = {{1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3200, 1800}, {3840, 2160}, {5120, 2880}};
const Size k219[] = {{1720, 720}, {2560, 1080}, {3440, 1440}, {3840, 1600}, {5120, 2160}};

struct ResList
{
    std::vector<Size> sizes;            // the last is 0, 0: the screen
    std::vector<std::string> text;
    std::vector<const char *> ptr;
};
ResList g_res;
int g_res_row = -1;                     // its row in g_table (the choices change with the shape and the screen)
std::vector<OverlayRow> g_table;

void display_size(int &w, int &h)
{
    // in fullscreen the window's own: beside a notch macOS keeps a strip of the screen
    if (settings.fullscreen) window_pixels(w, h);
    else screen_pixels(w, h);
    if (w <= 0 || h <= 0) window_pixels(w, h);
}

// The sizes for the shape chosen now, smallest first, then the screen's own. Render thread (the menu's), as get and set.
void res_refresh()
{
    int dw = 0, dh = 0;
    display_size(dw, dh);
    const Size *list = nullptr;
    int n = 0;
    switch (get_aspect()) {
    case 0: list = k43, n = (int)(sizeof k43 / sizeof k43[0]); break;
    case 2: list = k1610, n = (int)(sizeof k1610 / sizeof k1610[0]); break;
    case 3: list = k169, n = (int)(sizeof k169 / sizeof k169[0]); break;
    case 4: list = k219, n = (int)(sizeof k219 / sizeof k219[0]); break;
    default: break;                     // Screen: its own size only
    }
    g_res.sizes.clear();
    g_res.text.clear();
    for (int i = 0; i < n; i++)
        if (list[i].w <= dw && list[i].h <= dh && !(list[i].w == dw && list[i].h == dh)) {
            g_res.sizes.push_back(list[i]);
            g_res.text.push_back(std::to_string(list[i].w) + "x" + std::to_string(list[i].h));
        }
    g_res.sizes.push_back({0, 0});
    g_res.text.push_back(dw > 0 ? "Screen (" + std::to_string(dw) + "x" + std::to_string(dh) + ")" : std::string("Screen"));
    g_res.ptr.clear();
    for (const std::string &s : g_res.text) g_res.ptr.push_back(s.c_str());
    if (g_res_row >= 0) {
        g_table[(size_t)g_res_row].choices = g_res.ptr.data();
        g_table[(size_t)g_res_row].n = (int)g_res.ptr.size();
        g_table[(size_t)g_res_row].def = (int)g_res.ptr.size() - 1;
    }
}
int get_res()
{
    res_refresh();
    for (size_t i = 0; i + 1 < g_res.sizes.size(); i++)
        if (g_res.sizes[i].w == settings.full_w && g_res.sizes[i].h == settings.full_h) return (int)i;
    return (int)g_res.sizes.size() - 1;     // the screen's own, or a size of another shape from before
}
void set_res(int c)
{
    if (c < 0 || c >= (int)g_res.sizes.size()) return;
    settings.full_w = g_res.sizes[(size_t)c].w;
    settings.full_h = g_res.sizes[(size_t)c].h;
    save();
}

void set_aspect(int c)
{
    settings.aspect = c;
    // a size of the old shape would draw the new one squeezed into it: back to the screen's own, the new list's default
    settings.full_w = settings.full_h = 0;
    save();
    res_refresh();
}

// Render Scale, and how high the picture is drawn with it now (the renderer's lines_now: the screen or the resolution, the smaller,
// as a 4:3 box's height, times the scale)
int g_scale_row = -1;
std::string g_scale_see;
void scale_where_refresh()
{
    int w = 0, h = 0;
    window_pixels(w, h);
    if (w <= 0 || h <= 0 || g_scale_row < 0) return;
    const int screen_h = h;
    if (settings.fullscreen && settings.full_w > 0 && settings.full_h > 0) w = std::min(w, settings.full_w), h = std::min(h, settings.full_h);
    const int lines = std::clamp((std::min(h, w * 3 / 4) * std::clamp(settings.render_scale, 20, 200) + 50) / 100, 224, 4320);
    g_scale_see = "Everything the game draws, at once. Drawn now " + std::to_string(lines) + " pixels high, shown " +
                    std::to_string(screen_h) + (settings.fullscreen ? " high on the screen" : " high in the window") + (lines > screen_h ? ": drawn larger, then scaled down." : ".");
    g_table[(size_t)g_scale_row].see = g_scale_see.c_str();
}
int get_scale()
{
    scale_where_refresh();
    return step_index(settings.render_scale, 20, 200, 20);
}
void set_scale(int c) { settings.render_scale = 20 + c * 20; save(); }

const char *const k_onoff_vsync[] = {"Off", "On"};
int get_vsync() { return settings.vsync ? 1 : 0; }
void set_vsync(int c) { settings.vsync = c; save(); }

// 1000 is Unlimited: as many pictures as the card makes. Above 60 the world still runs at 60, with pictures drawn in between.
const int kRates[] = {30, 60, 120, 144, 180, 240, 300, 360, 500, 1000};
const char *const k_rates[] = {"30 FPS", "60 FPS", "120 FPS", "144 FPS", "180 FPS", "240 FPS", "300 FPS", "360 FPS", "500 FPS", "Unlimited"};
int get_rate()
{
    int at = 0;
    for (int i = 0; i < 10; i++)
        if (kRates[i] <= settings.frame_rate) at = i;
    return at;
}
void set_rate(int c)
{
    settings.frame_rate = kRates[c];
    save();
}

int get_fps() { return settings.show_fps ? 1 : 0; }
void set_fps(int c) { settings.show_fps = c; save(); }
const char *const k_corners[] = {"Top left", "Top right", "Bottom left", "Bottom right"};
int get_fps_corner() { return settings.fps_corner; }
void set_fps_corner(int c) { settings.fps_corner = c; save(); }
const char *const k_fps_sizes[] = {"Small", "Medium", "Large"};
int get_fps_size() { return settings.fps_size; }
void set_fps_size(int c) { settings.fps_size = c; save(); }

// ---- Graphics: the world and the effects -----------------------------------------------------------
const int kDraw[] = {100, 200, 400, 600};
const char *const k_draw[] = {"Original", "Advanced", "High", "Maximum"};
int get_draw()
{
    int at = 0;
    for (int i = 0; i < 4; i++)
        if (kDraw[i] <= settings.draw_distance) at = i;
    return at;
}
void set_draw(int c) { settings.draw_distance = kDraw[c]; save(); }

const char *const k_lod[] = {"Original", "Maximum"};
int get_lod() { return settings.max_detail ? 1 : 0; }
void set_lod(int c) { settings.max_detail = c; save(); }

const char *const k_refl[] = {"PS2", "Advanced", "High"};
int get_refl() { return settings.reflections; }
void set_refl(int c) { settings.reflections = c; save(); }

const char *const k_shadows[] = {"PS2", "High", "Maximum", "Ultra"};
int get_shadows() { return settings.shadows; }
void set_shadows(int c) { settings.shadows = c; save(); }

const char *const k_particles[] = {"Original", "Advanced"};
int get_particles() { return settings.particles ? 1 : 0; }
void set_particles(int c) { settings.particles = c; save(); }

// Antialiasing's two rows (the way, its quality) as one: Off, MSAA 2x/4x, SMAA 2x/4x
const char *const k_aa[] = {"Off", "MSAA 2x", "MSAA 4x", "SMAA 2x", "SMAA 4x"};
int get_aa()
{
    if (settings.aa_mode == 1) return settings.aa_level == 2 ? 1 : 2;
    if (settings.aa_mode == 2) return settings.aa_level == 2 ? 3 : 4;
    return 0;
}
void set_aa(int c)
{
    const int mode = c == 0 ? 0 : c <= 2 ? 1 : 2, level = c == 1 || c == 3 ? 2 : 4;
    if (mode == 1 && gpu_limit(0) < level) {    // what the card has, no more (it has 2 or none)
        fprintf(stderr, "[overlay] this graphics card has no MSAA %dx\n", level);
        return;
    }
    settings.aa_mode = mode;
    if (mode) settings.aa_level = level;
    save();
}

const char *const k_aniso[] = {"Off", "2x", "4x", "8x", "16x"};
int get_aniso()
{
    const int v = std::min(settings.aniso, gpu_limit(1));
    return v >= 16 ? 4 : v >= 8 ? 3 : v >= 4 ? 2 : v >= 2 ? 1 : 0;
}
void set_aniso(int c)
{
    const int want = c ? 1 << c : 0;
    settings.aniso = std::min(want, gpu_limit(1));
    save();
}

int get_ao() { return settings.ambient_occlusion ? 1 : 0; }
void set_ao(int c) { settings.ambient_occlusion = c; save(); }
int get_deband() { return settings.dithering ? 1 : 0; }
void set_deband(int c) { settings.dithering = c; save(); }

std::string fmt_signed(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }
std::string fmt_pct(int v) { return std::to_string(v) + "%"; }
std::string fmt_gamma(int v)
{
    char s[16];
    snprintf(s, sizeof s, "%d.%02d", v / 100, v % 100);
    return s;
}
int get_bright() { return step_index(settings.brightness, -50, 50, 5); }
void set_bright(int c) { settings.brightness = -50 + 5 * c; save(); }
int get_contrast() { return step_index(settings.contrast, 50, 150, 5); }
void set_contrast(int c) { settings.contrast = 50 + 5 * c; save(); }
int get_gamma() { return step_index(settings.gamma, 50, 200, 5); }
void set_gamma(int c) { settings.gamma = 50 + 5 * c; save(); }
void picture_defaults()
{
    settings.brightness = 0;
    settings.contrast = settings.gamma = 100;
    save();
}

// ---- Sound -------------------------------------------------------------------------------------
int get_volume() { return step_index(settings.volume, 0, 100, 10); }
void set_volume(int c) { settings.volume = c * 10; save(); }

// ---- Controls ----------------------------------------------------------------------------------
int get_dead() { return step_index(settings.dead_zone, 0, 50, 2); }
void set_dead(int c)
{
    settings.dead_zone = c * 2;
    overlay_set_dead_zone(settings.dead_zone / 100.0f);     // the menu's input test shows it too
    save();
}
int get_steer() { return step_index(settings.steering, 50, 200, 10); }
void set_steer(int c) { settings.steering = 50 + c * 10; save(); }
const char *const k_icons[] = {"Auto", "Xbox", "PlayStation"};
int get_icons() { return settings.icons; }
void set_icons(int c) { settings.icons = c; save(); }
const char *const k_p2[] = {"Second gamepad", "First gamepad"};
int get_p2() { return settings.second_player ? 1 : 0; }
void set_p2(int c) { settings.second_player = c; save(); }
void pad_defaults()
{
    const Settings fresh;
    settings.dead_zone = fresh.dead_zone, settings.steering = fresh.steering;
    set_dead(get_dead());
}
void key_defaults() { settings.keys[0] = DEFAULT_KEYS[0]; save(); }

// The two zone cameras' keys (no button of the pad's own, so not in the controls table; key_sync.cpp has the rest): a fixed list of the keys the Mac's keyboard gives (window.cpp has their numbers), by key_label's names.
// Esc pauses, F1 is this menu, Cmd is the Mac's: not among them.
std::vector<int> g_key_vk;
const char *const *key_labels()
{
    Labels &l = new_labels();
    g_key_vk.push_back(0);
    l.add("None");
    auto add = [&l](int vk) {
        g_key_vk.push_back(vk);
        l.add(key_label(vk));
    };
    for (int c = 'A'; c <= 'Z'; c++) add(c);
    for (int c = '0'; c <= '9'; c++) add(c);
    for (int vk : {0x26, 0x28, 0x25, 0x27, 0x20, 0x0D, 0x09, 0x08, 0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0x14, 0x21, 0x22, 0x24, 0x23,
                   0x2D, 0x2E})
        add(vk);
    for (int vk = 0x60; vk <= 0x69; vk++) add(vk);
    for (int vk : {0x6A, 0x6B, 0x6D, 0x6E, 0x6F, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xC0, 0xDB, 0xDC, 0xDD, 0xDE}) add(vk);
    for (int vk = 0x71; vk <= 0x7B; vk++) add(vk);      // F2..F12
    return l.done();
}

int key_choice(int vk)
{
    for (size_t i = 0; i < g_key_vk.size(); i++)
        if (g_key_vk[i] == vk) return (int)i;
    return 0;                           // a key the list has not (only hp2.ini can hold one) shows as None
}
bool key_taken(int vk, int action)      // by another action, of either player
{
    for (int who = 0; who < 2; who++)
        for (int a = 0; a < ACTION_COUNT; a++)
            if ((who || a != action) && settings.keys[who].of[a] == vk) return true;
    return false;
}
// An action has one key, and a key one action (as binding a key does): stepping through the list passes over the keys that
// another action has, so nothing is taken from it by the way. A jump (the menu's reset to the default) takes the key.
template <int Row> int get_key() { return key_choice(settings.keys[0].of[Row]); }
template <int Row> void set_key(int c)
{
    const int now = get_key<Row>(), d = c < now ? -1 : 1;
    if (c == now + d)
        while (c > 0 && c < (int)g_key_vk.size() && key_taken(g_key_vk[(size_t)c], Row)) c += d;
    if (c < 0 || c >= (int)g_key_vk.size()) return;
    key_bind(Row, g_key_vk[(size_t)c]);
    save();
}

// ---- Other and Tweaks ---------------------------------------------------------------------------
const char *const *language_labels()
{
    Labels &l = new_labels();
    for (const Language &one : LANGUAGES) l.add(one.name);
    return l.done();
}
int get_lang() { return language_now(); }
void set_lang(int c)
{
    // the game's own calls: on its thread, in the frontend (a race has its texts loaded)
    game::later([c] {
        if (game::racing()) {
            fprintf(stderr, "[overlay] the language changes in the menus, not in a race\n");
            return;
        }
        if (c == language_now()) return;
        language_choose(c);
    });
}

int get_debug() { return settings.debug_menu ? 1 : 0; }
void set_debug(int c) { settings.debug_menu = c; save(); }
const char *const k_reset[] = {"Caught (PS2)", "Police near"};
int get_reset() { return settings.reset_near_police; }
void set_reset(int c) { settings.reset_near_police = c; save(); }

template <int Section> int get_cheats() { return cheats_on(Section) ? 1 : 0; }
template <int Section> void set_cheats(int c)
{
    game::later([c] { cheats_set(Section, c != 0); });     // the game's table of codes: its memory, its thread
}

// One of the game's easter eggs, by its number in the table of codes (0 to 8 are the easter eggs)
template <int Entry> int get_egg() { return cheat_on(Entry) ? 1 : 0; }
template <int Entry> void set_egg(int c)
{
    game::later([c] { cheat_set(Entry, c != 0); });
}

// ---- the table -------------------------------------------------------------------------------
const char *g_group;                    // the title over the next row that is added
struct Help { const char *what, *see, *risk; };

OverlayRow &add(int section, const char *label, const Help &h)
{
    OverlayRow o = {};
    o.section = section, o.group = g_group, o.label = label;
    o.what = h.what, o.see = h.see, o.risk = h.risk;
    o.tweak = section == OV_TWEAKS;
    g_group = nullptr;
    g_table.push_back(o);
    return g_table.back();
}
void row(int section, const char *label, const Help &h, const char *const *choices, int n, int def, int (*get)(void), void (*set)(int))
{
    OverlayRow &o = add(section, label, h);
    o.choices = choices, o.n = n, o.def = def, o.get = get, o.set = set;
}
void action(int section, const char *label, const Help &h, void (*fn)(void), const char *value)
{
    OverlayRow &o = add(section, label, h);
    o.action = fn, o.action_label = value;
}
#define CHOICES(a) a, (int)(sizeof a / sizeof a[0])

void build()
{
    static Settings fresh;                  // the defaults

    g_group = "Display";
    row(OV_GRAPHICS, "Window", {"Shows the game in a window or on the whole screen.", "The window changes at once.",
        "None. Cmd+Enter switches it too."}, CHOICES(k_window), 0, get_window, set_window);
    row(OV_GRAPHICS, "Aspect Ratio", {"The shape of the race's picture. 4:3 is the PS2's; Screen is your screen's own shape.",
        "Races change at once. The menus stay 4:3.", "A shape other than your screen's has black bars. It puts Resolution back to Screen."},
        CHOICES(k_aspect), 0, get_aspect, set_aspect);
    g_res_row = (int)g_table.size();
    row(OV_GRAPHICS, "Resolution", {"In fullscreen: the size the picture is drawn at before it is scaled to the screen. Only sizes of the chosen "
        "shape that fit your screen.", "Fullscreen changes at once. A window uses its own size. Screen is the sharpest.",
        "Smaller sizes are softer. For more than the screen's own, raise Render Scale."}, nullptr, 1, 0, get_res, set_res);
    res_refresh();
    g_scale_row = (int)g_table.size();
    row(OV_GRAPHICS, "Render Scale", {"How finely the picture is drawn. 100% is the resolution; above it the picture is drawn larger, then scaled "
        "down.", "Everything the game draws, at once.", "Above 100% costs the graphics chip more; below it is faster and softer."},
        range_labels(20, 200, 20, fmt_pct), 10, 4, get_scale, set_scale);
    row(OV_GRAPHICS, "VSync", {"Each picture waits for the screen, so there are never more than it can show.", "Off lets Show FPS go above your screen's rate, at once.",
        "Off: in fullscreen pictures can tear, and those above the screen's rate are work for nothing."},
        CHOICES(k_onoff_vsync), 1, get_vsync, set_vsync);
    row(OV_GRAPHICS, "Frame Rate", {"How many pictures a second a race has. The PS2 had 30.", "Races change at once. The menus run at 60.",
        "With VSync on it stops at your screen's own rate. Above 60 the game still runs at 60, with pictures drawn in between."},
        CHOICES(k_rates), 0, get_rate, set_rate);
    row(OV_GRAPHICS, "Show FPS", {"Two numbers in a corner: the pictures shown each second, and the slowest picture of that second in milliseconds.",
        "Green from 29, yellow from 24, red below. At 60 the slowest should be about 17 ms.", "None."}, CHOICES(k_onoff), 0, get_fps, set_fps);
    row(OV_GRAPHICS, "FPS Corner", {"The corner the two numbers are in.", "The numbers move at once.", "None. It only matters while Show FPS is On."},
        CHOICES(k_corners), 0, get_fps_corner, set_fps_corner);
    row(OV_GRAPHICS, "FPS Size", {"How big the two numbers are.", "Small is the least in the way.", "None. It only matters while Show FPS is On."},
        CHOICES(k_fps_sizes), 1, get_fps_size, set_fps_size);

    g_group = "World";
    row(OV_GRAPHICS, "Draw Distance", {"How far away scenery still shows. Advanced is twice the PS2's, High four times, Maximum six times.",
        "Races: buildings and trees appear farther away.", "More scenery is more work for the Mac."}, CHOICES(k_draw), 1, get_draw, set_draw);
    row(OV_GRAPHICS, "Level of Detail", {"Which models scenery and cars use. Original is the PS2's choice by distance.",
        "Maximum: always the most detailed models, in races at once.", "A little more work for the Mac."}, CHOICES(k_lod), 1, get_lod, set_lod);
    row(OV_GRAPHICS, "Reflections", {"The reflections on the cars.", "Advanced: new in every frame. High: also at twice the resolution. Races, at once.",
        "More work for the graphics chip."}, CHOICES(k_refl), 0, get_refl, set_refl);
    row(OV_GRAPHICS, "Shadows", {"The shadows of the cars.", "High: the car's own outline on whatever is under it. Maximum and Ultra are finer. Races, at once.",
        "More work for the graphics chip; Ultra also uses 256 MB of graphics memory."}, CHOICES(k_shadows), 0, get_shadows, set_shadows);
    row(OV_GRAPHICS, "Particles", {"Smoke, sparks and dust.", "Advanced: the same particles with soft edges. Races, at once.",
        "A little more work for the graphics chip."}, CHOICES(k_particles), 0, get_particles, set_particles);

    g_group = "Picture";
    row(OV_GRAPHICS, "Anti-aliasing", {"Smooths edges. MSAA draws the scene in samples; SMAA smooths the finished picture.",
        "Fewer jagged edges in races, at once.", "More work for the graphics chip. A step your graphics chip does not have is not taken."},
        CHOICES(k_aa), 0, get_aa, set_aa);
    row(OV_GRAPHICS, "Anisotropic Filtering", {"Keeps textures sharp far away and at flat angles.", "Sharper roads in the distance, in races at once.",
        "A little more work for the graphics chip."}, CHOICES(k_aniso), 0, get_aniso, set_aniso);
    row(OV_GRAPHICS, "Ambient Occlusion", {"Adds soft shading where surfaces meet.", "Darker places under cars, by walls and kerbs. Races, at once.",
        "The PS2 had none of it. More work for the graphics chip."}, CHOICES(k_onoff), 0, get_ao, set_ao);
    row(OV_GRAPHICS, "Dithering", {"Breaks up the faint bands of colour in skies, fog and dark places with fine noise.",
        "A very small change, in the menus too, at once. Look at a dusk sky; a higher Gamma makes the bands easier to see.", "None."},
        CHOICES(k_onoff), 0, get_deband, set_deband);
    row(OV_GRAPHICS, "Brightness", {"Makes the picture lighter or darker, all over.", "The whole picture, at once.", "Far from 0, light or dark detail is lost."},
        range_labels(-50, 50, 5, fmt_signed), 21, 10, get_bright, set_bright);
    row(OV_GRAPHICS, "Contrast", {"The difference between light and dark.", "The whole picture, at once.", "Far from 100%, light and dark detail is lost."},
        range_labels(50, 150, 5, fmt_pct), 21, 10, get_contrast, set_contrast);
    row(OV_GRAPHICS, "Gamma", {"The brightness of the middle tones.", "Above 1.00 the dark parts get lighter, at once.", "High values look washed out."},
        range_labels(50, 200, 5, fmt_gamma), 31, 10, get_gamma, set_gamma);
    action(OV_GRAPHICS, "Picture defaults", {"Puts brightness, contrast and gamma back.", "The whole picture, at once.", "Your three values are lost."},
        picture_defaults, "Reset");

    row(OV_SOUND, "Master Volume", {"The loudness of all of the game's sound, before the Mac's volume.", "Music, speech, engines and effects, at once.",
        "None."}, range_labels(0, 100, 10, fmt_pct), 11, 10, get_volume, set_volume);

    // under the controls table (key_sync.cpp)
    g_group = "Gamepad";
    row(OV_CONTROLS, "Stick Dead Zone", {"How far the left stick moves before the car steers.", "Driving with a gamepad, at once.",
        "Too small: a worn stick steers by itself."}, range_labels(0, 50, 2, fmt_pct), 26, 12, get_dead, set_dead);
    row(OV_CONTROLS, "Steering", {"How strongly a small move of the stick steers.", "Above 100% the car turns sharper for it. Driving with a gamepad, at once.",
        "High values make small corrections harder."}, range_labels(50, 200, 10, fmt_pct), 16, 5, get_steer, set_steer);
    row(OV_CONTROLS, "Button Icons", {"Which gamepad's buttons the game shows. Auto goes by the gamepad.",
        "The game's menus and hints, at once.", "The menus' button layout goes with it."}, CHOICES(k_icons), 0, get_icons, set_icons);
    row(OV_CONTROLS, "Player 2", {"What player 2 drives with.", "Second gamepad (without one: half of the keyboard), or the first gamepad while player 1 has the "
        "keyboard. Two-player races.", "None."}, CHOICES(k_p2), 0, get_p2, set_p2);
    action(OV_CONTROLS, "Gamepad defaults", {"Puts the dead zone and the steering back.", "Driving with a gamepad, at once.", "Your two values are lost."},
        pad_defaults, "Reset");
    {
        const char *const *keys = key_labels();
        const int n = (int)g_key_vk.size();
        g_group = "More keys";
        row(OV_CONTROLS, "Zone Freeze / Helicopter", {"Player 1's key for Zone Freeze; as a cop, to call the helicopter.", "Driving with the keyboard, at once.",
            "Keys that another action has are passed over."}, keys, n, key_choice(DEFAULT_KEYS[0].of[ZONE_FREEZE]), get_key<ZONE_FREEZE>, set_key<ZONE_FREEZE>);
        row(OV_CONTROLS, "Zone Zoom / Road Block", {"Player 1's key for Zone Zoom; as a cop, to ask for a road block.", "Driving with the keyboard, at once.",
            "Keys that another action has are passed over."}, keys, n, key_choice(DEFAULT_KEYS[0].of[ZONE_ZOOM]), get_key<ZONE_ZOOM>, set_key<ZONE_ZOOM>);
        action(OV_CONTROLS, "Player 1's keys", {"Puts all of player 1's keys back, these two and the table's.", "The table above changes back.",
            "Your own key choices are lost."}, key_defaults, "Reset");
    }

    row(OV_TWEAKS, "Debug Menu", {"The developers' own Debug item in the pause menu.", "The pause menu of the next race.",
        "It was not made for players: a wrong choice there can break the race."}, CHOICES(k_onoff), 0, get_debug, set_debug);
    row(OV_TWEAKS, "Reset in a Chase", {"When a car that is put back on the road during a chase is caught: always, as on the PS2, or only with a police car near.",
        "The next reset in a chase.", "Police near makes it easier to get away than on the PS2."}, CHOICES(k_reset), 0, get_reset, set_reset);
    g_group = "Cheats";
    row(OV_TWEAKS, "Cars", {"Opens the cars that a code opens.", "The car lists, once you have been in the menus.", "Takes away the fun of winning them."},
        CHOICES(k_onoff), 0, get_cheats<1>, set_cheats<1>);
    row(OV_TWEAKS, "Cop Cars", {"Opens the cop cars for You're The Cop.", "The car lists, once you have been in the menus.", "Takes away the fun of winning them."},
        CHOICES(k_onoff), 0, get_cheats<2>, set_cheats<2>);
    row(OV_TWEAKS, "Tracks", {"Opens the tracks that a code opens.", "The track lists, once you have been in the menus.", "Takes away the fun of winning them."},
        CHOICES(k_onoff), 0, get_cheats<3>, set_cheats<3>);

    // the game's own easter eggs, each as if its code had been entered. The race reads some of them only as it starts
    // (SetHudFeatures reads Video Mode), so all are promised from the next race
    g_group = "Easter eggs";
    const char *const from = "The next race you start.", *const looks = "Races look different until you switch it off.",
        *const one = "The game shows one of these looks at a time: the highest in this list that is on. Pet Helicopter goes with any.";
    row(OV_TWEAKS, "Motion Blur", {"The picture smears as you move.", from, one}, CHOICES(k_onoff), 0, get_egg<0>, set_egg<0>);
    row(OV_TWEAKS, "Black & White", {"Races without colour.", from, one}, CHOICES(k_onoff), 0, get_egg<1>, set_egg<1>);
    row(OV_TWEAKS, "Heavy Fog", {"Thick fog on every track. You see much less of the road.", from, one}, CHOICES(k_onoff), 0, get_egg<2>, set_egg<2>);
    row(OV_TWEAKS, "R/C Car", {"Tiny toy cars, each with a big-headed driver.", from, "Races look or drive differently."}, CHOICES(k_onoff), 0, get_egg<3>, set_egg<3>);
    row(OV_TWEAKS, "Video Mode", {"Black and white with lines across, like an old security camera.", from, one}, CHOICES(k_onoff), 0, get_egg<4>, set_egg<4>);
    row(OV_TWEAKS, "Pet Helicopter", {"A helicopter that stays with you.", from, looks}, CHOICES(k_onoff), 0, get_egg<5>, set_egg<5>);
    row(OV_TWEAKS, "Chrome Cars", {"Cars with a chrome finish.", from, one}, CHOICES(k_onoff), 0, get_egg<8>, set_egg<8>);
    row(OV_TWEAKS, "Championship Bonus", {"Opens the bonus event of the Championship.", "The event list, once you have been in the menus.", "Takes away the fun of winning it."},
        CHOICES(k_onoff), 0, get_egg<6>, set_egg<6>);
    row(OV_TWEAKS, "Ultimate Racer Bonus", {"Opens the bonus event of Ultimate Racer.", "The event list, once you have been in the menus.", "Takes away the fun of winning it."},
        CHOICES(k_onoff), 0, get_egg<7>, set_egg<7>);

    g_group = "Game";
    row(OV_OTHER, "Language", {"The language of the game's texts and speech.", "The menus, at once.", "It does not change during a race."},
        language_labels(), (int)std::size(LANGUAGES), 0, get_lang, set_lang);
}

// the folders the menu's rows open, when this run has its own (HP2_DATA, HP2_MEMCARD); else paths.ini's
void paths(OverlayPaths *out)
{
    out->game = getenv("HP2_DATA");
    out->saves = getenv("HP2_MEMCARD");
}
}   // namespace

extern "C" const OverlayRow *overlay_game_rows(int *count)
{
    if (g_table.empty()) build();
    *count = (int)g_table.size();
    return g_table.data();
}

// A test's way to change settings while the game runs, by the rows themselves: HP2_SETSCRIPT="<seconds>:<row>=<choice>;..." (the choice's
// number, from 0). Each change is a line in the log, so that a setting's cost and effect are measured in one race.
void set_script_tick(void)
{
    struct Change { double at; std::string row; int choice; };
    static std::vector<Change> script = [] {
        std::vector<Change> v;
        std::stringstream all(getenv("HP2_SETSCRIPT") ? getenv("HP2_SETSCRIPT") : "");
        for (std::string one; std::getline(all, one, ';');) {
            const size_t colon = one.find(':'), equal = one.rfind('=');
            if (colon != std::string::npos && equal != std::string::npos && equal > colon)
                v.push_back({atof(one.c_str()), one.substr(colon + 1, equal - colon - 1), atoi(one.c_str() + equal + 1)});
        }
        return v;
    }();
    static size_t next = 0;
    static const auto start = std::chrono::steady_clock::now();
    while (next < script.size() && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= script[next].at) {
        const Change &c = script[next++];
        int n = 0, found = 0;
        const OverlayRow *rows = overlay_game_rows(&n);
        for (int i = 0; i < n; i++)
            if (c.row == rows[i].label && rows[i].set && c.choice >= 0 && c.choice < rows[i].n) { rows[i].set(c.choice); found = 1; }
        fprintf(g_hle_log, "setting: %s = %d%s\n", c.row.c_str(), c.choice, found ? "" : " (no such row or choice)");
    }
}

extern "C" const OverlayGameInfo *overlay_game_info(void)
{
    static const OverlayGameInfo info = {"NFS Hot Pursuit 2", "PlayStation 2", OV_PAD_PS, paths, 0};
    return &info;
}

extern "C" const OverlayControl *overlay_game_controls(int *count) { return key_controls(count); }

extern "C" const char *const *overlay_game_about(void)
{
    static const char *const lines[] = {
        "Free software under the MIT license, with no warranty. Uses SDL3, Dear ImGui, SMAA and Roboto.",
        "The settings are in player/hp2.ini. Not affiliated with Electronic Arts or Sony.",
        nullptr,
    };
    return lines;
}
