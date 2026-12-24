// NFS Hot Pursuit 2. GPL-3.0-or-later.
#include "key_sync.h"

#include "core/overlay_core.h"
#include "keys.h"
#include "overlay.h"

#include <mutex>
#include <string>

namespace {
struct Line { int control, button; const char *action; };
// the rows of the game's own keyboard page, in its order (pcsettings.cpp's kDriving). Not here: Start, which is Esc, always
const Line kLines[] = {
    {ov::PS_CROSS, PCB_CROSS, nullptr},      {ov::PS_SQUARE, PCB_SQUARE, nullptr}, {ov::PS_LEFT, PCB_LEFT, nullptr},
    {ov::PS_RIGHT, PCB_RIGHT, nullptr},      {ov::PS_R1, PCB_R1, nullptr},         {ov::PS_R3, PCB_R3, "Speed Boost (cop)"},
    {ov::PS_L1, PCB_L1, nullptr},            {ov::PS_TRIANGLE, PCB_TRIANGLE, nullptr},
    {ov::PS_CIRCLE, PCB_CIRCLE, "Horn / Siren / Next suspect"},                    {ov::PS_R2, PCB_R2, nullptr},
    {ov::PS_L2, PCB_L2, nullptr},            {ov::PS_SELECT, PCB_SELECT, nullptr}, {ov::PS_UP, PCB_UP, nullptr}};
const int kLineCount = sizeof kLines / sizeof kLines[0];

int g_last[kLineCount];             // the keys both sides had after the last sync
bool g_synced;

// keys that are not the game's to have: Esc pauses, F1 is the menu, Cmd is the Mac's
bool usable(int vk) { return vk && vk != PC_BACK_KEY && vk != 0x70 && vk != 0x5B && vk != 0x5C; }

void table_from_config()            // under the menu's lock
{
    ov::InputMap &m = *overlay_input_map();
    for (int i = 0; i < kLineCount; i++) {
        g_last[i] = g_cfg.key[kLines[i].button][0];
        const std::string name = name_of_vk(g_last[i]);
        ov::input_map_set_keys(m, kLines[i].control, &name, nullptr);
    }
}
}   // namespace

int *key_row(PcConfig &cfg, bool p2, int row)
{
    if (row < PCB_COUNT) return (p2 ? cfg.key2 : cfg.key)[row];
    return (p2 ? cfg.key2_zone : cfg.key_zone)[row - PCB_COUNT];
}

void key_bind(int row, int vk)
{
    for (int who = 0; vk && who < 2; who++)
        for (int r = 0; r < kKeyRows; r++)
            for (int k = 0; k < 2; k++)
                if (key_row(g_cfg, who != 0, r)[k] == vk) key_row(g_cfg, who != 0, r)[k] = 0;
    int *mine = key_row(g_cfg, false, row);
    mine[0] = vk;
    mine[1] = 0;
}

const OverlayControl *key_controls(int *count)
{
    static OverlayControl table[kLineCount];
    static std::string keys[kLineCount];
    if (!table[0].function) {
        static const PcConfig fresh;            // the defaults
        for (int i = 0; i < kLineCount; i++) {
            const Line &l = kLines[i];
            keys[i] = name_of_vk(fresh.key[l.button][0]);
            table[i] = {l.control, l.action ? l.action : pc_button_action(l.button), keys[i].c_str(), nullptr};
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
        for (int i = 0; i < kLineCount; i++) elsewhere |= g_cfg.key[kLines[i].button][0] != g_last[i];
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
    if (save) pc_config_save();
}
