// NFS Hot Pursuit 2. GPL-3.0-or-later.
//
// The game's table for the settings menu: the kit's rules for rows, every setting of 0.2.0 is there and reaches g_cfg, and the
// controls table and hp2.ini keep one set of keys (key_sync.h).
#include "core/overlay_core.h"
#include "key_sync.h"
#include "keys.h"
#include "overlay.h"
#include "pcconfig.h"
#include "pclang.h"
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
void window_view_size(int &w, int &h) { w = 1600, h = 1000; }
void window_set_fullscreen(bool on) { g_cfg.fullscreen = on; }
bool native_vk_limits(int &aa, int &aniso) { aa = 4, aniso = 16; return true; }
void host_display_pixels(int &w, int &h) { w = 3456, h = 2234; }
void host_view_pixels(int &w, int &h) { w = 1600, h = 1000; }
int host_refresh_hz() { return 120; }
void pc_game_job(std::function<void()> f) { g_jobs++; f(); }
bool pc_cheats_on(int s) { return g_cheats[s]; }
static int g_eggs[9];
FILE *g_hle_log = stderr;
bool pc_cheat_on(int entry) { return g_eggs[entry] != 0; }
void pc_cheat_set(int entry, bool on) { g_eggs[entry] = on; }
void pc_cheats_set(int s, bool on) { g_cheats[s] = on; }
const std::vector<PcLanguage> &pc_languages()
{
    static const std::vector<PcLanguage> l = {{"ENGLISH", "English", 0}, {"FRENCH", "French", 1}};
    return l;
}
bool pc_racing() { return false; }
void pc_retranslate() {}
int pc_language_index() { return g_language; }
void pc_language_choose(int i) { g_language = i; }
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
    pc_config_init();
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
                          "Zone Zoom / Road Block", "Player 1's keys", "Language", "Debug Menu", "Motion Blur", "Black & White", "Heavy Fog", "R/C Car",
                          "Video Mode", "Pet Helicopter", "Chrome Cars", "Championship Bonus", "Ultimate Racer Bonus", "Cars", "Cop Cars", "Tracks"})
        if (!by.count(l)) { CHECK(!"a row is missing"); printf("  %s\n", l); }
    CHECK((int)by.size() == 45);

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
    // each easter egg has a row of its own: one on leaves the others off
    by["Video Mode"]->set(1);
    CHECK(g_eggs[4] == 1);
    for (int i = 0; i < 9; i++) CHECK(i == 4 || g_eggs[i] == 0);
    by["Video Mode"]->set(0);
    CHECK(g_eggs[4] == 0);
    CHECK(g_jobs > 0);                                          // the cheats and the language went to the game's thread

    // ---- the keys ----
    const PcConfig fresh;
    int lines = 0;
    const OverlayControl *controls = overlay_game_controls(&lines);
    CHECK(lines == 13);
    for (int i = 0; i < lines; i++) CHECK(controls[i].default_key && controls[i].function && *controls[i].function);
    CHECK(table_key(PS_CROSS) == "Up" && table_key(PS_R3) == "Left Shift" && table_key(PS_START).empty());
    for (int vk : {0x0D, 0x20, 0x25, 0xA0, 0xA3, 0x41, 0x31, 0x70, 0xBC}) CHECK(vk_of_name(name_of_vk(vk)) == vk);
    CHECK(vk_of_name("") == 0 && name_of_vk(0).empty());

    input_map_bind(*overlay_input_map(), PS_CROSS, "W");        // W was player 2's accelerator
    key_sync();
    CHECK(g_cfg.key[PCB_CROSS][0] == 'W' && g_cfg.key2[PCB_CROSS][0] == 0);
    input_map_bind(*overlay_input_map(), PS_CROSS, "Down");     // the table swaps: Brake gets W
    key_sync();
    CHECK(g_cfg.key[PCB_CROSS][0] == 0x28 && g_cfg.key[PCB_SQUARE][0] == 'W');
    input_map_bind(*overlay_input_map(), PS_CROSS, "F");        // Zone Freeze's: it leaves it
    key_sync();
    CHECK(g_cfg.key[PCB_CROSS][0] == 'F' && g_cfg.key_zone[0][0] == 0);
    input_map_bind(*overlay_input_map(), PS_CROSS, "Escape");   // pauses, always: refused
    key_sync();
    CHECK(g_cfg.key[PCB_CROSS][0] == 'F' && table_key(PS_CROSS) == "F");

    PcConfig kept = g_cfg;                                      // saved: read again as at the next start
    g_cfg = PcConfig();
    pc_config_init();
    CHECK(!memcmp(kept.key, g_cfg.key, sizeof kept.key) && !memcmp(kept.key_zone, g_cfg.key_zone, sizeof kept.key_zone));

    CHECK(access(ini.c_str(), R_OK) == 0 && access((ini + ".new").c_str(), F_OK) != 0);     // saved whole, nothing left beside it
    CHECK(mkdir((ini + ".new").c_str(), 0700) == 0);            // it cannot be written now: the file of before stays
    g_cfg.volume = 30;
    pc_config_save();
    CHECK(rmdir((ini + ".new").c_str()) == 0);
    g_cfg = PcConfig();
    pc_config_init();
    CHECK(g_cfg.volume == 100 && g_cfg.key[PCB_CROSS][0] == 'F');

    by["Player 1's keys"]->action();                            // changed elsewhere: the table follows
    key_sync();
    CHECK(!memcmp(g_cfg.key, fresh.key, sizeof fresh.key) && !memcmp(g_cfg.key_zone, fresh.key_zone, sizeof fresh.key_zone));
    CHECK(table_key(PS_CROSS) == "Up" && table_key(PS_SQUARE) == "Down");

    by["Zone Zoom / Road Block"]->set(0);                       // None
    CHECK(g_cfg.key_zone[1][0] == 0);

    const std::string cmd = "rm -r '" + top + "'";
    CHECK(system(cmd.c_str()) == 0);
    return TEST_RESULT();
}
