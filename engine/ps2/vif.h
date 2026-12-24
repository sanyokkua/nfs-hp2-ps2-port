// SPDX-License-Identifier: MIT
// Packets for VU1 read on the Mac's side: what a VIF packet leaves in the VU's memory (EE User's Manual, chapter 6).
#pragma once
#include <cstring>

#include "ps2.h"

namespace vif {
template <class T> inline void vectors(const u8 *from, u32 count, u32 numbers, u32 (*to)[4])
{
    for (u32 i = 0; i < count; i++)
        for (u32 n = 0; n < numbers; n++, from += sizeof(T)) {
            T v;
            memcpy(&v, from, sizeof v);
            to[i][n] = (u32)(s32)v;
        }
}

// Runs the packet's UNPACKs up to its MSCAL into `memory`. Masks, STCYCL and the double buffer are not followed. False: it does not fit or ends early.
inline bool unpack(const u8 *p, u32 bytes, u32 (*memory)[4], u32 quads)
{
    const u8 *const end = p + bytes;
    while (p + 4 <= end) {
        u32 code;
        memcpy(&code, p, 4);
        p += 4;
        const u32 command = code >> 24 & 0x7F, at = code & 0x3FF, count = (code >> 16 & 0xFF) ? code >> 16 & 0xFF : 256;
        if (command == 0x14 || command == 0x15 || command == 0x17) return true;     // MSCAL, MSCALF, MSCNT
        if (command < 0x60) continue;
        const u32 numbers = (command >> 2 & 3) + 1, size = command & 3;             // size: 0 words, 1 halves, 2 bytes, 3 the 5551 colour
        const bool is_unsigned = code >> 14 & 1;
        const u32 packed = size == 3 ? count * 2 : count * numbers * (4 >> size), taken = (packed + 3) & ~3u;
        if (p + taken > end || at + count > quads) return false;
        u32 (*to)[4] = memory + at;
        if (size == 3)
            for (u32 i = 0; i < count; i++) {
                u16 c;
                memcpy(&c, p + i * 2, 2);
                to[i][0] = (c & 31) << 3, to[i][1] = (c >> 5 & 31) << 3, to[i][2] = (c >> 10 & 31) << 3, to[i][3] = (u32)(c >> 15) << 7;
            }
        else if (size == 0 && numbers == 4) memcpy(to, p, packed);
        else if (size == 0) vectors<u32>(p, count, numbers, to);
        else if (size == 1) is_unsigned ? vectors<u16>(p, count, numbers, to) : vectors<s16>(p, count, numbers, to);
        else is_unsigned ? vectors<u8>(p, count, numbers, to) : vectors<s8>(p, count, numbers, to);
        if (numbers == 1 && size != 3)                                              // one number fills the quad
            for (u32 i = 0; i < count; i++) to[i][1] = to[i][2] = to[i][3] = to[i][0];
        p += taken;
    }
    return true;
}
}   // namespace vif
