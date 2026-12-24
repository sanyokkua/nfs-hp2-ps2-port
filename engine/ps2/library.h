// SPDX-License-Identifier: MIT
// For our versions of the console's library functions (HLE_...): their arguments, their answer, and the game's memory in one piece.
#pragma once
#include <string>

#include "ps2.h"

inline u32 argument(const Ctx &c, int n) { return c.r[4 + n].w[0]; }           // the first eight
inline void answer(Ctx &c, s64 v) { c.r[2].d[0] = sx32((u32)v); }
inline std::string guest_text(u32 a)
{
    std::string s;
    for (char ch; a && s.size() < 256 && (ch = (char)LB(a)); a++) s += ch;
    return s;
}
#define ANSWERS(name, value) void HLE_##name(Ctx &c) { answer(c, value); }
