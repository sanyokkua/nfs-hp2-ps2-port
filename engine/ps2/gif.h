// SPDX-License-Identifier: MIT
// GIF packets as the drawing registers they write (GS User's Manual, chapters 3 and 7; EE User's Manual, chapter 7).
#pragma once
#include <cstring>

#include "ps2.h"

namespace gif {
// What `Drawing` has to have:
//   void primitive(u32 prim)                 PRIM, by the register or a tag
//   void blend(u32 bits, u32 fixed)          ALPHA_1: the low byte and FIX
//   void colour(u8 r, u8 g, u8 b, u8 a)
//   void place_in_texture(float s, float t, float q)
//   void texel(u32 u, u32 v)                 sixteenths
//   void vertex(u32 x, u32 y, u32 z)         sixteenths of a pixel; XYZF2's z has 24 bits
template <class Drawing> class Reader {
    Drawing &out;
    float q = 1;

    void as_register(u32 reg, u64 v)
    {
        const u32 low = (u32)v, high = (u32)(v >> 32);
        float a, b;
        memcpy(&a, &low, 4), memcpy(&b, &high, 4);
        switch (reg) {
        case 0x00: out.primitive(low & 0x7FF); break;
        case 0x01: out.colour((u8)low, (u8)(low >> 8), (u8)(low >> 16), (u8)(low >> 24)), q = b; break;
        case 0x02: out.place_in_texture(a, b, q); break;
        case 0x03: out.texel(low & 0x3FFF, low >> 16 & 0x3FFF); break;
        case 0x04: out.vertex(low & 0xFFFF, low >> 16, high & 0xFFFFFF); break;
        case 0x05: out.vertex(low & 0xFFFF, low >> 16, high); break;
        case 0x42: out.blend(low & 0xFF, high & 0xFF); break;
        }
    }
    void as_quad(u32 reg, const u8 *p)
    {
        u32 w[4];
        memcpy(w, p, 16);
        float st[3];
        memcpy(st, p, 12);
        switch (reg) {
        case 0x0: out.primitive(w[0] & 0x7FF); break;
        case 0x1: out.colour((u8)w[0], (u8)w[1], (u8)w[2], (u8)w[3]); break;
        case 0x2: q = st[2], out.place_in_texture(st[0], st[1], q); break;
        case 0x3: out.texel(w[0] & 0x3FFF, w[1] & 0x3FFF); break;
        case 0x4: out.vertex(w[0] & 0xFFFF, w[1] & 0xFFFF, w[2] >> 4 & 0xFFFFFF); break;
        case 0x5: out.vertex(w[0] & 0xFFFF, w[1] & 0xFFFF, w[2]); break;
        case 0xE: as_register(w[2] & 0xFF, (u64)w[1] << 32 | w[0]); break;
        }
    }

public:
    explicit Reader(Drawing &o) : out(o) {}
    void read(const u8 *p, u32 quads)
    {
        const u8 *const end = p + (size_t)quads * 16;
        for (bool last = false; !last && p + 16 <= end;) {
            u64 tag, registers;
            memcpy(&tag, p, 8), memcpy(&registers, p + 8, 8);
            p += 16;
            const u32 loops = tag & 0x7FFF, format = tag >> 58 & 3, each = (tag >> 60) ? (u32)(tag >> 60) : 16;
            last = tag >> 15 & 1;
            if (tag >> 46 & 1) out.primitive(tag >> 47 & 0x7FF);
            const auto reg = [&](u32 i) { return (u32)(registers >> i % each * 4) & 15; };
            if (format == 0) {
                for (u32 i = 0; i < loops * each && p + 16 <= end; i++, p += 16) as_quad(reg(i), p);
            } else if (format == 1) {
                const u32 count = loops * each;
                for (u32 i = 0; i < count && p + 8 <= end; i++, p += 8) {
                    u64 v;
                    memcpy(&v, p, 8);
                    as_register(reg(i), v);
                }
                p += count % 2 * 8;
            } else p += (size_t)loops * 16;                             // an image
        }
    }
};
}   // namespace gif
