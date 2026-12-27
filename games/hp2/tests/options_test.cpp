// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2.
//
// The game's table for the settings menu: the kit's rules for rows, every setting of 0.2.0 is there and reaches settings, and the
// controls table and hp2.ini keep one set of keys (key_sync.h).
#include "core/overlay_core.h"
#include "game.h"
#include "key_sync.h"
#include "keys.h"
#include "overlay.h"
#include "settings.h"
#include "menus.h"
#include "texts.h"
#include "tests/null_draw.h"
#include "tests/test.h"

#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace ov;

// ---- the runtime and the host, as far as the table needs them ----
static int g_jobs, g_language;
static bool g_cheats[4];
bool picture_limits(int &aa, int &aniso) { aa = 4, aniso = 16; return true; }
void screen_pixels(int &w, int &h) { w = 3456, h = 2234; }
void window_pixels(int &w, int &h) { w = 1600, h = 1000; }
int screen_hz() { return 120; }
void game::later(std::function<void()> f) { g_jobs++; f(); }
bool cheats_on(int s) { return g_cheats[s]; }
static int g_eggs[9];
FILE *g_hle_log = stderr;
bool cheat_on(int entry) { return g_eggs[entry] != 0; }
void cheat_set(int entry, bool on) { g_eggs[entry] = on; }
void cheats_set(int s, bool on) { g_cheats[s] = on; }
bool game::racing() { return false; }
int language_now() { return g_language; }
void language_choose(int i) { g_language = i; }
extern "C" void overlay_host_quit(void) {}
extern "C" void overlay_host_fullscreen(int) {}

static std::string table_key(int control) { return input_map_first_key(*overlay_input_map(), control); }

int main()
{
    char tmpl[] = "/tmp/hp2_options_test_XXXXXX";
    if (!mkdtemp(tmpl)) return 2;
    const std::string top = tmpl, ini = top + "/hp2.ini";
    setenv("HOME", tmpl, 1);
    setenv("HP2_PLAYER_DIR", tmpl, 1);
    setenv("HP2_INI", ini.c_str(), 1);
    settings_load();
    core_load();
    core_init(0);
    key_sync();

    // ---- the rows ----
    int n = 0;
    const OverlayRow *rows = overlay_game_rows(&n);
    std::map<std::string, const OverlayRow *> by;
    for (int i = 0; i < n; i++) {
        const OverlayRow &r = rows[i];
        CHECK(by.emplace(r.label, &r).second);
        CHECK(r.what && *r.what && r.see && *r.see && r.risk && *r.risk);
        CHECK(!r.key);                                          // hp2.ini holds the settings, not settings.ini
        CHECK(r.tweak == (r.section == OV_TWEAKS));
        if (r.action) { CHECK(r.action_label && *r.action_label); continue; }
        CHECK(r.get && r.set && r.choices && r.n > 0 && r.def >= 0 && r.def < r.n);
        if (const char *why = row_order_problem(&r)) { CHECK(!"order"); printf("  %s: %s\n", r.label, why); }
    }
    // every row 0.2.0 had (its 13 driving keys are the controls table's, its Logs row is the menu's own)
    for (const char *l : {"Window", "Aspect Ratio", "Resolution", "Render Scale", "VSync", "Frame Rate", "Show FPS", "FPS Corner", "FPS Size", "Draw Distance",
                          "Level of Detail", "Reflections", "Shadows", "Particles", "Anti-aliasing", "Anisotropic Filtering",
                          "Ambient Occlusion", "Dithering", "Brightness", "Contrast", "Gamma", "Picture defaults", "Master Volume",
                          "Stick Dead Zone", "Steering", "Button Icons", "Player 2", "Gamepad defaults", "Zone Freeze / Helicopter",
                          "Zone Zoom / Road Block", "Player 1's keys", "Language", "Debug Menu", "Reset in a Chase", "Motion Blur", "Black & White", "Heavy Fog", "R/C Car",
                          "Video Mode", "Pet Helicopter", "Chrome Cars", "Championship Bonus", "Ultimate Racer Bonus", "Cars", "Cop Cars", "Tracks"})
        if (!by.count(l)) { CHECK(!"a row is missing"); printf("  %s\n", l); }
    CHECK((int)by.size() == 46);

    // every choice of every row is kept: set, then get gives it back; and the default is what a new hp2.ini has
    for (auto &[label, r] : by) {
        if (r->action || label == "Resolution" || strstr(r->risk, "passed over")) continue;
        const int was = r->get();
        if (was != r->def) { CHECK(!"the default is not the settings file's"); printf("  %s: %d, table %d\n", r->label, was, r->def); }
        for (int c = 0; c < r->n; c++) {
            r->set(c);
            if (r->get() != c) { CHECK(!"a choice is not kept"); printf("  %s: %d, got %d\n", r->label, c, r->get()); }
        }
        r->set(was);
    }
    CHECK(by.count("Reset in a Chase") && settings.reset_near_police == 0);         // the PS2's rule unless the player asks
    // each easter egg has a row of its own: one on leaves the others off
    by["Video Mode"]->set(1);
    CHECK(g_eggs[4] == 1);
    for (int i = 0; i < 9; i++) CHECK(i == 4 || g_eggs[i] == 0);
    by["Video Mode"]->set(0);
    CHECK(g_eggs[4] == 0);
    CHECK(g_jobs > 0);                                          // the cheats and the language went to the game's thread

    // ---- the keys ----
    const Settings fresh;
    int lines = 0;
    const OverlayControl *controls = overlay_game_controls(&lines);
    CHECK(lines == 13);
    for (int i = 0; i < lines; i++) CHECK(controls[i].default_key && controls[i].function && *controls[i].function);
    CHECK(table_key(PS_CROSS) == "Up" && table_key(PS_R3) == "Left Shift" && table_key(PS_START).empty());
    for (int vk : {0x0D, 0x20, 0x25, 0xA0, 0xA3, 0x41, 0x31, 0x70, 0xBC}) CHECK(vk_of_name(name_of_vk(vk)) == vk);
    CHECK(vk_of_name("") == 0 && name_of_vk(0).empty());

    input_map_bind(*overlay_input_map(), PS_CROSS, "W");        // W was player 2's accelerator
    key_sync();
    CHECK(settings.keys[0].of[BUTTON_CROSS] == 'W' && settings.keys[1].of[BUTTON_CROSS] == 0);
    input_map_bind(*overlay_input_map(), PS_CROSS, "Down");     // the table swaps: Brake gets W
    key_sync();
    CHECK(settings.keys[0].of[BUTTON_CROSS] == 0x28 && settings.keys[0].of[BUTTON_SQUARE] == 'W');
    input_map_bind(*overlay_input_map(), PS_CROSS, "F");        // Zone Freeze's: it leaves it
    key_sync();
    CHECK(settings.keys[0].of[BUTTON_CROSS] == 'F' && settings.keys[0].of[ZONE_FREEZE] == 0);
    input_map_bind(*overlay_input_map(), PS_CROSS, "Escape");   // pauses, always: refused
    key_sync();
    CHECK(settings.keys[0].of[BUTTON_CROSS] == 'F' && table_key(PS_CROSS) == "F");

    Settings kept = settings;                                      // saved: read again as at the next start
    settings = Settings();
    settings_load();
    CHECK(!memcmp(kept.keys, settings.keys, sizeof kept.keys));

    by["Reset in a Chase"]->set(1);                             // kept over a restart
    settings = Settings();
    settings_load();
    CHECK(settings.reset_near_police == 1);
    by["Reset in a Chase"]->set(0);

    CHECK(access(ini.c_str(), R_OK) == 0 && access((ini + ".new").c_str(), F_OK) != 0);     // saved whole, nothing left beside it
    CHECK(mkdir((ini + ".new").c_str(), 0700) == 0);            // it cannot be written now: the file of before stays
    settings.volume = 30;
    ::settings_save();
    CHECK(rmdir((ini + ".new").c_str()) == 0);
    settings = Settings();
    settings_load();
    CHECK(settings.volume == 100 && settings.keys[0].of[BUTTON_CROSS] == 'F');

    by["Player 1's keys"]->action();                            // changed elsewhere: the table follows
    key_sync();
    CHECK(!memcmp(&settings.keys[0], &fresh.keys[0], sizeof(Keys)));
    CHECK(table_key(PS_CROSS) == "Up" && table_key(PS_SQUARE) == "Down");

    by["Zone Zoom / Road Block"]->set(0);                       // None
    CHECK(settings.keys[0].of[ZONE_ZOOM] == 0);

    // ---- a file of 0.2.0: every value is read, and stays through a save ----
    setenv("HP2_INI", (top + "/old.ini").c_str(), 1);
    CHECK(system(("cp '" OLD_SETTINGS "' '" + top + "/old.ini'").c_str()) == 0);
    for (int pass = 0; pass < 2; pass++) {
        settings = Settings();
        settings_load();
        const Settings &s = settings;
        CHECK(s.fullscreen == 1 && s.window_w == 1280 && s.window_h == 800 && s.full_w == 1920 && s.full_h == 1200);
        CHECK(s.render_scale == 160 && s.aspect == 3 && s.aa_mode == 1 && s.aa_level == 2 && s.aniso == 16 && s.dithering == 1);
        CHECK(s.ambient_occlusion == 1 && s.occlusion_reach == 200 && s.occlusion_strength == 90 && s.shadow_softness == 50);
        CHECK(s.brightness == 10 && s.contrast == 110 && s.gamma == 120 && s.frame_rate == 120 && s.vsync == 0 && s.draw_distance == 300);
        CHECK(s.max_detail == 0 && s.particles == 1 && s.shadows == 2 && s.reflections == 1 && s.show_fps == 1 && s.fps_corner == 3 && s.fps_size == 2);
        CHECK(s.volume == 70 && s.debug_menu == 1 && s.language == "GERMAN" && s.second_player == 1);
        CHECK(s.reset_near_police == 0);                         // 0.2.0 had no such line
        CHECK(s.dead_zone == 10 && s.steering == 130 && s.icons == 2);
        CHECK(s.keys[0].of[BUTTON_CROSS] == 73 && s.keys[0].of[ZONE_FREEZE] == 70 && s.keys[1].of[BUTTON_L2] == 51 && s.keys[1].of[BUTTON_R3] == 162);
        ::settings_save();
    }

    const std::string cmd = "rm -r '" + top + "'";
    CHECK(system(cmd.c_str()) == 0);
    return TEST_RESULT();
}
