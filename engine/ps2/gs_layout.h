// SPDX-License-Identifier: MIT
// Where the Graphics Synthesizer keeps a texture's pixels (the GS User's Manual, "Details of GS Local Memory").
#pragma once
#include "ps2.h"

namespace gs {
// A 4-bit texture is usually sent to the GS as if it had 32-bit pixels, which is quicker: in main memory its pixels lie where the 32-bit
// layout would have put them. The place of pixel (x, y) of a texture `width` wide, counted in halves of a byte.
constexpr u32 nibble_sent_as_32(u32 width, u32 x, u32 y)
{
    // a page: 128 x 128 pixels of 4 bits, 32 blocks of 32 x 16 pixels, or 64 x 32 of 32 bits in blocks of 8 x 8
    const u32 block_x = x % 128 / 32, block_y = y % 128 / 16;
    const u32 block = (block_y & 1) | (block_x & 1) << 1 | (block_y & 2) << 1 | (block_x & 2) << 2 | (block_y & 4) << 2;
    // a block: 4 columns of 64 bytes, each 4 rows of pixels; rows 2 and 3 lie half a row aside, in every other column rows 0 and 1 do
    const u32 column = y % 16 / 4, row = y % 4, aside = (row >> 1 ^ column) & 1, in_eight = x % 8 ^ aside << 2;
    const u32 nibble = (row >> 1) | x % 32 / 8 << 1 | (in_eight & 1) << 3 | (row & 1) << 4 | (in_eight & 6) << 4;
    // the word that nibble is in, as a 32-bit pixel
    const u32 word = nibble / 8;
    const u32 x32 = x / 128 * 64 + ((block & 1) | (block >> 1 & 2) | (block >> 2 & 4)) * 8 + ((word & 1) | (word >> 1 & 6));
    const u32 y32 = y / 128 * 32 + ((block >> 1 & 1) | (block >> 2 & 2)) * 8 + column * 2 + (word >> 1 & 1);
    return (y32 * (width / 2) + x32) * 8 + nibble % 8;
}
}   // namespace gs
