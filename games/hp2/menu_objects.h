// SPDX-License-Identifier: MIT
// The screens the game's menus are made of ("Flailer"): projects hold screens, screens hold texts and pictures. All in rings.
#pragma once
#include "game.h"

namespace menu {
struct Object {                             // a text or a picture on a screen
    u32 at = 0;
    enum Kind { TEXT = 1, PICTURE = 2 };

    explicit operator bool() const { return at != 0; }
    Object next() const { return {LW(at)}; }
    u32 hash() const { return LW(at + 8); }
    Kind kind() const { return (Kind)LB(at + 40); }
    bool visible() const { return LB(at + 41) == 1; }
    float x() const { return game::real(at + 48); }
    float y() const { return game::real(at + 52); }
    u32 text_id() const { return LW(at + 96); }
    void rename(u32 hash, u32 group) const { SW(at + 8, hash), SW(at + 12, group); }
    void move(float x, float y) const { game::set_real(at + 48, x), game::set_real(at + 52, y), redraw(); }
    float scale_y() const { return game::real(at + 60); }
    void scale_y(float s) const { game::set_real(at + 60, s), redraw(); }
    void redraw() const { SB(at + 43, 5); }
    void colour(u32 rgba) const
    {
        if (LW(at + 92) != rgba) SW(at + 92, rgba), SB(at + 43, 7);
    }
    void say(const std::string &text) const { game::call(0x140E20, at, game::lend_text(text)); }
    void show(bool on) const { game::call(0x140728, at, on); }
};

struct Screen {
    u32 at = 0;
    explicit operator bool() const { return at != 0; }
    template <class Test> Object find(Test test) const
    {
        const u32 ring = at + 32;
        for (Object o{at ? LW(ring) : 0}; o && o.at != ring; o = o.next())
            if (test(o)) return o;
        return {};
    }
    Object named(u32 hash) const { return find([=](Object o) { return o.hash() == hash; }); }
    Object named(u32 hash, Object::Kind kind) const { return find([=](Object o) { return o.hash() == hash && o.kind() == kind; }); }
    Object copy(Object of, u32 text_room = 0) const;       // appended: drawn over the rest
};

u32 project(u32 hash);                      // 0: not loaded
Screen screen(u32 hash, u32 in_project = 0);    // of any project, unless one is named
constexpr u32 FRONT_END = 0x255842FD;       // the project of the menus before a race

inline u32 item_name(int row) { return 0x52E039F2u + (u32)row; }    // the hash of MENUITEM_<row>, rows 1 to 9
constexpr float PICTURE_X = 0.8f, PICTURE_Y = 448.0f / 480.0f;      // the menus' 640 x 480 in the picture's 512 x 448
}   // namespace menu
