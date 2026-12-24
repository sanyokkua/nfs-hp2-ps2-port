// SPDX-License-Identifier: MIT
#include "menus.h"

#include <atomic>
#include <fstream>
#include <vector>
#include <unistd.h>

#include "button_icons.h"
#include "frame.h"
#include "controls.h"
#include "window.h"
#include "memory_card.h"
#include "menu_objects.h"
#include "settings.h"
#include "texts.h"

using namespace game;

// ---- the objects of the screens ----
namespace menu {
u32 project(u32 hash)
{
    const u32 ring = gp() - 22424;
    for (u32 p = LW(ring); p && p != ring; p = LW(p))
        if (LW(p + 8) == hash) return p;
    return 0;
}
Screen screen(u32 hash, u32 in_project)
{
    const u32 projects = gp() - 22424;
    for (u32 p = in_project ? in_project : LW(projects); p && p != projects; p = in_project ? 0 : LW(p))
        for (u32 s = LW(p + 12); s && s != p + 12; s = LW(s))
            if (LW(s + 8) == hash) return {s};
    return {};
}

static std::vector<u32> front_end_blocks;   // go back with the front end: a race needs its heap in one piece
Object Screen::copy(Object of, u32 text_room) const
{
    const u32 size = LW(of.at - 4), room = of.kind() == Object::TEXT && text_room > LW(of.at + 84) ? (100 + text_room + 3) & ~3u : size;
    const Object made{allocate(room)};
    if (!made) return {};
    front_end_blocks.push_back(made.at);
    memcpy(host(made.at), host(of.at), std::min(size, room));
    if (room != size) SW(made.at + 84, text_room);
    SW(made.at + 44, 0);                    // what it was last drawn as
    made.redraw();
    const u32 ring = at + 32, last = LW(ring + 4);
    SW(last, made.at), SW(made.at + 4, last), SW(made.at, ring), SW(ring + 4, made.at);
    SH(at + 28, (u16)(LH(at + 28) + 1));
    return made;
}
}   // namespace menu
using menu::Object;
using menu::Screen;

constexpr u32 MAIN_MENU = 0xAE0F8AA1, POPUP = 0x0CE3F7CE, GRAY_ITEM = 0x16D198;
constexpr int CHOSEN = 1, HIGHLIGHTED = 4, ANSWERED = 21, TICK = 18;       // messages to a screen

void menu_help(u32 blurb, const std::string &words) { call(0x249518, blurb, lend_text(words)); }

// ---- the main menu's fourth row: Exit ----
// The game finds a row's parts by their names, and its table of rows already knows a fourth.
static void add_exit(u32 project)
{
    const Screen s = menu::screen(MAIN_MENU, project);
    const Object text = s.named(menu::item_name(3), Object::TEXT), mask = s.named(name_hash("MI_3_MASK"), Object::PICTURE);
    if (!text || !mask || s.named(menu::item_name(4))) return;
    const u32 group = name_hash("MENUITEM_4_GROUP");
    const Object row = s.copy(text), its_mask = s.copy(mask);
    row.rename(menu::item_name(4), group);
    row.move(152, 236);
    row.say(::text(EXIT));
    its_mask.rename(name_hash("MI_4_MASK"), group);
    its_mask.move(its_mask.x(), 238);
    // the panel under the third row, 16 pixels stretched, goes under the fourth; a bar stays where it was
    const Object panel = s.find([](Object o) { return o.hash() == 0xAA5D7D3F && o.kind() == Object::PICTURE && o.scale_y() > 1; });
    if (!panel) return;
    const Object lower = s.copy(panel);
    lower.move(lower.x(), 283);
    lower.scale_y(panel.scale_y() - 55 / 16.0f);
    panel.scale_y(10 / 16.0f);
}

void exit_in_language()
{
    if (const Object row = menu::screen(MAIN_MENU).named(menu::item_name(4), Object::TEXT)) row.say(::text(EXIT));
}

void HOOK_LoaderFlailerChunk__FP6bChunk(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    orig(c);
    const u32 newest = LW(gp() - 22420);
    if (c.r[2].w[0] == 1 && LW(newest + 8) == menu::FRONT_END) add_exit(newest);
}
void HOOK_UnloaderFlailerChunk__FP6bChunk(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    orig(c);
    if (menu::project(menu::FRONT_END)) return;
    for (const u32 block : menu::front_end_blocks) release(block);
    menu::front_end_blocks.clear();
}

// ---- "Leave the game?": the game's own question box ----
static u32 question;                        // its settings, while it is up
static std::vector<Object> behind_question; // the main menu's rows, which would show through it

static void ask_to_leave()
{
    constexpr u32 SUMMON = 0x16CD68, SETTINGS = 72, YES = 150103, NO = 150104, TITLE = 150004;
    const u32 list = LW(gp() - 21324);
    if (question || !list || !(question = allocate(SETTINGS + 256))) return;
    const std::string words = text(LEAVE_THE_GAME);
    copy_to_guest(question + SETTINGS, words.c_str(), (u32)words.size() + 1);
    // buttons; flags (Back cancels); the screen that gets the answer; the box's screen; the words; the buttons' texts; ...
    const u32 fields[] = {2, 7, LW(list + 412), POPUP, question + SETTINGS, YES, NO, 0, /* answers */ 1, 2, 0, /* Back */ 2, 2, /* first on */ 1,
                          /* any pad */ ~0u, 0, 0, TITLE};
    copy_to_guest(question, fields, sizeof fields);
    if ((s32)call(SUMMON, list, question) < 0) {
        release(question);
        question = 0;
        return;
    }
    menu::screen(MAIN_MENU).find([](Object o) {
        if (o.visible()) behind_question.push_back(o);
        return false;
    });
    for (const Object o : behind_question) o.show(false);
    menu::screen(POPUP).find([=](Object o) {
        if (o.kind() == Object::TEXT)
            for (const auto &[id, ours] : {std::pair{TITLE, EXIT}, {YES, EXIT}, {NO, CANCEL}})
                if (o.text_id() == id) o.say(text(ours));
        return false;
    });
}
static void answered(bool leave)
{
    for (const Object o : behind_question) o.show(true);
    behind_question.clear();
    release(question);
    question = 0;
    if (leave) window_quit();
}

static std::atomic<bool> save_is_loaded;
void HOOK_HandleEvent__11NewMainMenu13ScreenMessageP18ScreenCallbackData(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    const u32 self = c.r[4].w[0], message = c.r[5].w[0], data = c.r[6].w[0];
    save_is_loaded = true;
    const bool on_exit = (message == CHOSEN || message == HIGHLIGHTED) && LW(data) == menu::item_name(4);
    if (message == ANSWERED && question) {
        answered(LW(data + 8) == 1);
    } else if (!on_exit) {
        orig(c);
    } else if (message == CHOSEN) {
        ask_to_leave();
    } else {
        call(0x2488D0, self + 424, LW(data));                                   // the highlight's animation
        call(0x216880, self, name_hash("MI_4_MASK"), 10009);                    // the menu's own: any help text, replaced at once
        menu_help(self + 4, text(CLOSE_THE_GAME));
    }
}

// ---- the pause menu's Debug row, which the released game hides ----
void HOOK_Activate__9PauseMenuUi(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    const u32 screen = c.r[5].w[0];
    orig(c);
    if (settings.debug_menu) call(GRAY_ITEM, menu::item_name(8), 1, screen);
}

// ---- cheats: the game's table of button codes, as if they had been entered ----
struct Code {
    u32 at;
    int kind() const { return (int)std::min(LW(at + 32), 3u); }
    void entered(bool on) const { SW(at + 48, on); }
};
constexpr int MOST_CODES = sizeof settings.cheats;
static std::atomic<int> kind_of_code[MOST_CODES];       // plus one: 0 is no code

static int code_count()
{
    const u32 n = LW(0x31D7E8 + 16);
    return LW(0x31D7E8 + 12) && n <= MOST_CODES ? (int)n : 0;
}
static Code code(int i) { return {LW(0x31D7E8 + 12) + 56 * (u32)i}; }

bool cheat_on(int i) { return settings.cheats[i] != 0; }
bool cheats_on(int kind)
{
    for (int i = 0; i < MOST_CODES; i++)
        if (kind_of_code[i] == kind + 1 && cheat_on(i)) return true;
    return false;
}
static void keep_cheats()
{
    settings.cheat_menu = std::any_of(std::begin(settings.cheats), std::end(settings.cheats), [](u8 on) { return on != 0; });
    settings_save();
}
void cheat_set(int i, bool on)
{
    settings.cheats[i] = on;
    if (i < code_count()) code(i).entered(on);
    keep_cheats();
}
void cheats_set(int kind, bool on)
{
    for (int i = 0; i < code_count(); i++)
        if (code(i).kind() == kind) settings.cheats[i] = on, code(i).entered(on);
    keep_cheats();
}
static void cheats_frame()
{
    for (int i = 0; i < code_count(); i++) {
        kind_of_code[i] = code(i).kind() + 1;
        if (settings.cheat_menu && cheat_on(i)) code(i).entered(true);
    }
}

// ---- the memory card's screens, without their waits for a card ----
constexpr int LONG_AGO = 40000;
static void timer_ran_out(Ctx &c)
{
    if (c.r[5].w[0] == TICK) SW(c.r[4].w[0] + 12, LW(gp() - 19608) - LONG_AGO);
}
void HOOK_HandleEvent__12MemcardSaver13ScreenMessageP18ScreenCallbackData(Ctx &c, void (*orig)(Ctx &))
{
    constexpr u32 ASKS_TO_OVERWRITE = 7, OVERWRITE = 0x246B10;
    const Inside inside(c);
    const u32 self = c.r[4].w[0];
    timer_ran_out(c);
    orig(c);
    if (LW(self + 16) == ASKS_TO_OVERWRITE) call(OVERWRITE, self);
}
void HOOK_HandleEvent__13MemcardLoader13ScreenMessageP18ScreenCallbackData(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    timer_ran_out(c);
    orig(c);
}
void HOOK_DisplayMessage__15MemcardPrompteriii(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    const u32 id = c.r[5].w[0];
    if (id == 151005) picture_note_saved();
    const bool only_says_what_goes_on = (id >= 151001 && id <= 151005) || id == 151013;
    if (!only_says_what_goes_on) orig(c);
}
void HOOK_DisplayYesNoMessage__15MemcardPrompteriiiii(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    if (c.r[5].w[0] != 151020) orig(c);     // overwrite the save? There is one, and it is this player's
}

// ---- the save, as the game is left ----
// The game saves after a race and from its Options. What was chosen in the menus since is saved here, in the form SetupForSave (0x245738) gives it.
void save_when_leaving()
{
    constexpr u32 STATE = 0x2FC050, SIZE = 0x114E0;
    if (!save_is_loaded || racing()) return;
    std::vector<u32> image(SIZE / 4);
    copy_from_guest(image.data(), STATE, SIZE);
    image.front() = SIZE;
    image.back() = 0;
    for (size_t i = 0; i + 1 < image.size(); i++) image.back() += image[i];

    const std::string file = memory_card::folder() + "/save.dat", part = file + ".part";
    std::ofstream out(part, std::ios::binary);
    out.write((const char *)image.data(), SIZE);
    out.close();
    const bool saved = out && rename(part.c_str(), file.c_str()) == 0;
    if (!saved) unlink(part.c_str());
    fprintf(stderr, "save: %s as the game is left\n", saved ? "written" : "could not be written");
}

// ---- every frame of the menus ----
void HOOK_Tick__17FlailerScreenList(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    orig(c);
    language_start();
    button_icons_frame();
    pointer_frame();
    cheats_frame();
    typing_listen(name_typing_wanted());
    run_later_work();
}
