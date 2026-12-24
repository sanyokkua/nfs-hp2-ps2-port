// SPDX-License-Identifier: MIT
// The players' names. The game has a letter grid for them, and each row hears its own player's pad only. Here the keyboard types them, a gamepad
// gets the grid, and either sets either name. Both ways work on the text the game's grid holds, and one can take over from the other.
#include <algorithm>

#include "hw.h"
#include "library.h"
#include "menu_objects.h"
#include "menus.h"
#include "texts.h"

using namespace game;
using menu::Object;

namespace {
constexpr int CHOSEN = 1, LAST_BUTTON = 10, BACK = 17, TICK = 18;           // messages to a screen; up to LAST_BUTTON with a row and a pad
constexpr size_t LONGEST = 7;                                               // what the race's list has room for
constexpr u32 GRID_KEYS = 0x670B6FDD, GRID_OWNER = 0x31A6E8;
constexpr u32 NAME_OBJECT[2] = {0x71450A81, 0x71572302};
constexpr u32 name_of(int player) { return 0x2FC050 + 0x10D90 + (u32)player * 1744; }

struct Typing {
    bool on = false;
    int player = 0;
    std::string name;
    size_t cursor = 0;

    void key(int ch)
    {
        enum { LEFT = 1, RIGHT, HOME, END, BACKSPACE = 8, DELETE = 127 };
        if (ch == LEFT) cursor -= cursor > 0;
        else if (ch == RIGHT) cursor += cursor < name.size();
        else if (ch == HOME) cursor = 0;
        else if (ch == END) cursor = name.size();
        else if (ch == BACKSPACE && cursor > 0) name.erase(--cursor, 1);
        else if (ch == DELETE && cursor < name.size()) name.erase(cursor, 1);
        else if (ch >= ' ' && ch < DELETE && name.size() < LONGEST && (ch != ' ' || cursor > 0)) name.insert(cursor++, 1, (char)ch);
    }
} typing;
bool grid_up;

struct Entry {                              // the game's NameEntry screen
    u32 at;
    u32 grid() const { return at + 8; }
    bool grid_has_input() const { return LW(at) != 0; }
    void grid_has_input(bool yes) const
    {
        SW(at, yes);
        call(0x16D448, yes ? GRID_OWNER : 0);
    }
    void show_keys(bool yes) const { call(0x1454E8, LW(grid()), GRID_KEYS, yes); }
    void open(int player) const { call(0x24C708, grid(), (u32)player); }
    void close(int player) const { call(0x24C5D0, grid(), (u32)player, 0); }
    void say(Text what) const
    {
        menu_help(at + 356, text(what));
        call(0x249348, at + 356);
    }
    void show_typed() const                 // into the grid's own text and cursor
    {
        char letters[LONGEST + 1] = {};
        typing.name.copy(letters, LONGEST);
        copy_to_guest(grid() + 0x84, letters, sizeof letters);
        SW(grid() + 0x7C, (u32)std::min(typing.cursor, LONGEST - 1));
        call(0x24CD40, grid());
    }
    void show_name(int player) const        // the player's name on the screen, as it now is
    {
        const Object o = menu::screen(LW(at + 4)).named(NAME_OBJECT[player], Object::TEXT);
        if (o) o.say(guest_text(name_of(player)));
    }

    void type(int player, const std::string &from) const
    {
        typing = {true, player, from.substr(0, LONGEST), std::min(from.size(), LONGEST)};
        show_keys(false);
        show_typed();
        say(TYPE_THE_NAME);
    }
    void typed_frame() const
    {
        if (window_input_kind() == 1) {     // a gamepad: the grid, with what is typed so far
            typing.on = false;
            window_text_end();
            typing.cursor = typing.name.size();
            show_typed();
            show_keys(true);
            return grid_has_input(true);
        }
        call(0x24CA60, grid());             // the cursor's pulse: the game's screen does this only while its grid has the input
        constexpr int ENTER = 13, ESCAPE = 27;
        while (const int ch = window_text_next()) {
            if (ch != ENTER && ch != ESCAPE) {
                typing.key(ch);
                show_typed();
                continue;
            }
            typing.on = false;
            window_text_end();
            close(typing.player);
            typing.name.erase(typing.name.find_last_not_of(' ') + 1);
            const bool keep = ch == ENTER && !typing.name.empty();
            if (keep) {
                char room[11] = {};
                typing.name.copy(room, LONGEST);
                copy_to_guest(name_of(typing.player), room, sizeof room);
            }
            show_name(typing.player);
            return say(keep ? NAME_IS_SET : NAME_STAYS);
        }
    }
};
}   // namespace

bool name_typing_wanted() { return typing.on || grid_up; }

void HOOK_HandleEvent__9NameEntry13ScreenMessageP18ScreenCallbackData(Ctx &c, void (*orig)(Ctx &))
{
    const Inside inside(c);
    const Entry entry{c.r[4].w[0]};
    const int message = (int)c.r[5].w[0];
    const u32 data = c.r[6].w[0];
    const auto done_with = [&] {            // the screen need not do anything about this button
        if (message <= LAST_BUTTON) SW(data + 8, 1);
    };
    const bool keyboard = window_input_kind() != 1;
    grid_up = entry.grid_has_input();

    if (typing.on) {
        if (message != TICK) return done_with();
        orig(c);
        return entry.typed_frame();
    }
    if (grid_up && keyboard) {              // a key while the grid is up: the keyboard takes over at the next tick
        if (message != TICK) return done_with();
        orig(c);
        entry.grid_has_input(false);
        window_text_begin(true);
        return entry.type((int)LW(entry.grid() + 4), guest_text(entry.grid() + 0x84));
    }
    if (grid_up && message == BACK) {       // the game takes the name by it; here it leaves the name as it was
        constexpr u32 SOUND_BACK = 0x1D;
        const int player = (int)LW(entry.grid() + 4);
        entry.close(player);
        entry.grid_has_input(false);
        entry.show_name(player);
        entry.say(NAME_STAYS);
        SW(data + 8, 0), SW(data + 12, SOUND_BACK);
        return;
    }
    if (message <= LAST_BUTTON) {
        const u32 row = LW(data) - menu::item_name(1);      // a player's name and, below it, the voice
        if (grid_up) {
            SW(data + 4, (u32)typing.player);
        } else if (row < 4) {
            const int player = (int)row / 2;
            SW(data + 4, (u32)player);
            if (message == CHOSEN && row % 2 == 0) {
                typing.player = player;
                if (keyboard) {
                    entry.open(player);
                    window_text_begin();
                    return entry.type(player, "");
                }
            }
        }
    }
    orig(c);
}
