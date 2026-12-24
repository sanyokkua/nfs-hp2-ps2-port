// SPDX-License-Identifier: MIT
// Where the Graphics Synthesizer keeps a texture's pixels (the GS User's Manual, "Details of GS Local Memory").
// A texture of 4 or 8 bits is often sent to the GS as if it had 32-bit pixels, which is quicker: in main memory its pixels then lie where the
// 32-bit layout would have put them.
#pragma once
#include "ps2.h"

namespace gs {
// the 32-bit pixel (x, y) that holds word `word` of a column of 64 bytes, for the block and the column it is in
struct Pixel32 { u32 x, y; };
constexpr Pixel32 as_32(u32 page_x, u32 page_y, u32 block, u32 column, u32 word)
{
    return {page_x * 64 + ((block & 1) | (block >> 1 & 2) | (block >> 2 & 4)) * 8 + ((word & 1) | (word >> 1 & 6)),
            page_y * 32 + ((block >> 1 & 1) | (block >> 2 & 2)) * 8 + column * 2 + (word >> 1 & 1)};
}
// A block has 4 columns of 4 rows of pixels each; rows 2 and 3 lie half a row aside, in every other column rows 0 and 1 do. So a pixel's
// place in its group of eight:
constexpr u32 in_eight(u32 x, u32 y) { return x % 8 ^ ((y % 4 >> 1 ^ y % 16 / 4) & 1) << 2; }

// The place of pixel (x, y) of a 4-bit texture `width` wide, counted in halves of a byte. A page: 128 x 128 pixels, 32 blocks of 32 x 16
constexpr u32 nibble_sent_as_32(u32 width, u32 x, u32 y)
{
    const u32 block_x = x % 128 / 32, block_y = y % 128 / 16, row = y % 4, e = in_eight(x, y);
    const u32 block = (block_y & 1) | (block_x & 1) << 1 | (block_y & 2) << 1 | (block_x & 2) << 2 | (block_y & 4) << 2;
    const u32 nibble = (row >> 1) | x % 32 / 8 << 1 | (e & 1) << 3 | (row & 1) << 4 | (e & 6) << 4;
    const Pixel32 at = as_32(x / 128, y / 128, block, y % 16 / 4, nibble / 8);
    return (at.y * (width / 2) + at.x) * 8 + nibble % 8;
}
// The same of an 8-bit one, counted in bytes. A page: 128 x 64 pixels, 32 blocks of 16 x 16
constexpr u32 byte_sent_as_32(u32 width, u32 x, u32 y)
{
    const u32 block_x = x % 128 / 16, block_y = y % 64 / 16, row = y % 4, e = in_eight(x, y);
    const u32 block = (block_x & 1) | (block_y & 1) << 1 | (block_x & 2) << 1 | (block_y & 2) << 2 | (block_x & 4) << 2;
    const u32 byte = (row >> 1) | x % 16 / 8 << 1 | (e & 1) << 2 | (row & 1) << 3 | (e & 6) << 3;
    const Pixel32 at = as_32(x / 128, y / 64, block, y % 16 / 4, byte / 4);
    return (at.y * (width / 2) + at.x) * 4 + byte % 4;
}
// a palette of 256 is kept with entries 8 to 15 and 16 to 23 of every 32 in each other's place (CSM1)
constexpr u32 palette_place(u32 index) { return (index & ~0x18u) | (index & 8) << 1 | (index & 16) >> 1; }
}   // namespace gs
