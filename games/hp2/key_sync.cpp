// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2.
#include "key_sync.h"

#include "core/overlay_core.h"
#include "keys.h"
#include "overlay.h"

#include <algorithm>
#include <mutex>
#include <string>

namespace {
struct Line { int control, button; const char *action; };
// the rows of the game's own keyboard page, in its order. Not here: Start, which is Esc, always
const Line kLines[] = {
    {ov::PS_CROSS, BUTTON_CROSS, nullptr},      {ov::PS_SQUARE, BUTTON_SQUARE, nullptr}, {ov::PS_LEFT, BUTTON_LEFT, nullptr},
    {ov::PS_RIGHT, BUTTON_RIGHT, nullptr},      {ov::PS_R1, BUTTON_R1, nullptr},         {ov::PS_R3, BUTTON_R3, "Speed Boost (cop)"},
    {ov::PS_L1, BUTTON_L1, nullptr},            {ov::PS_TRIANGLE, BUTTON_TRIANGLE, nullptr},
    {ov::PS_CIRCLE, BUTTON_CIRCLE, "Horn / Siren / Next suspect"},                    {ov::PS_R2, BUTTON_R2, nullptr},
    {ov::PS_L2, BUTTON_L2, nullptr},            {ov::PS_SELECT, BUTTON_SELECT, nullptr}, {ov::PS_UP, BUTTON_UP, nullptr}};
const int kLineCount = sizeof kLines / sizeof kLines[0];

int g_last[kLineCount];             // the keys both sides had after the last sync
bool g_synced;

// keys that are not the game's to have: Esc pauses, F1 is the menu, Cmd is the Mac's
bool usable(int vk) { return vk && vk != KEY_ESCAPE && vk != 0x70 && vk != 0x5B && vk != 0x5C; }

void table_from_config()            // under the menu's lock
{
    ov::InputMap &m = *overlay_input_map();
    for (int i = 0; i < kLineCount; i++) {
        g_last[i] = settings.keys[0].of[kLines[i].button];
        const std::string name = name_of_vk(g_last[i]);
        ov::input_map_set_keys(m, kLines[i].control, &name, nullptr);
    }
}
}   // namespace

void key_bind(int action, int vk)
{
    if (vk)
        for (Keys &player : settings.keys) std::replace(std::begin(player.of), std::end(player.of), vk, 0);
    settings.keys[0].of[action] = vk;
}

const OverlayControl *key_controls(int *count)
{
    static OverlayControl table[kLineCount];
    static std::string keys[kLineCount];
    if (!table[0].function) {
        for (int i = 0; i < kLineCount; i++) {
            const Line &l = kLines[i];
            keys[i] = name_of_vk(DEFAULT_KEYS[0].of[l.button]);
            table[i] = {l.control, l.action ? l.action : button_job(l.button), keys[i].c_str(), nullptr};
        }
    }
    *count = kLineCount;
    return table;
}

void key_sync()
{
    bool save = false;
    {
        std::lock_guard<std::mutex> hold(ov::core().lock);
        bool elsewhere = !g_synced;
        for (int i = 0; i < kLineCount; i++) elsewhere |= settings.keys[0].of[kLines[i].button] != g_last[i];
        if (!elsewhere) {
            int now[kLineCount];
            bool changed = false, refused = false;
            for (int i = 0; i < kLineCount; i++) {
                const std::string name = ov::input_map_first_key(*overlay_input_map(), kLines[i].control);
                now[i] = vk_of_name(name);
                changed |= now[i] != g_last[i];
                refused |= !name.empty() && !usable(now[i]);
            }
            if (!changed && !refused) return;
            if (!refused) {
                // two changed at once when the table swapped two actions' keys: all of them go first, then each gets its own
                for (int i = 0; i < kLineCount; i++)
                    if (now[i] != g_last[i]) key_bind(kLines[i].button, 0);
                for (int i = 0; i < kLineCount; i++)
                    if (now[i] != g_last[i]) key_bind(kLines[i].button, now[i]);
                save = true;
            }
        }
        table_from_config();
        g_synced = true;
    }
    if (save) settings_save();
}
