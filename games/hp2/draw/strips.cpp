// SPDX-License-Identifier: MIT
// The models' strips. A strip is a VIF packet; what the game's vertex program would make of it depends on its bytes alone, so the renderer keeps
// the triangles and a frame only names them. Facts: docs/clean-room/P5b-display-lists.md, 2.
#include <algorithm>

#include "lists.h"
#include "vif.h"

namespace lists {
namespace {
constexpr u32 MEMORY = 128;                 // quads of the VU's memory a strip fills
enum : u32 { HEADER = 0, SEEDS = 1, PLACES = 2, TEXTURE = 32, COLOURS = 52, NORMALS = 92 };

// The game tells its vertex program which corners end no triangle by the seeds of a shift register: bit 15 of it, before each vertex.
// The program makes twelve calls of four vertices for the longest strip and the last loops + 1 of them for this one, the first of which looks
// three vertices ahead. The register is seeded anew before calls 0, 4 and 8.
void corners(const u32 (*vu)[4], u32 loops, Strip &s)
{
    u32 bits = vu[SEEDS][0], v = 0;
    const int first = 11 - (int)loops;
    for (int call = first; call < 12 && v < s.count; call++) {
        if (call == 4) bits = vu[SEEDS][2];
        if (call == 8) bits = vu[SEEDS][3];
        for (int i = call == first ? 7 : 4; i && v < s.count; i--) {
            bits = bits << 1 | ((bits >> 22 ^ bits >> 4) & 1);
            s.draws[v++] = !(bits >> 15 & 1);
        }
    }
    std::fill(s.draws + v, s.draws + s.count, false);
}
}   // namespace

bool read_strip(u32 data, u32 quads, Strip &s)
{
    u32 vu[MEMORY][4] = {};
    if (!vif::unpack(host(data), quads * 16, vu, MEMORY)) return false;
    s.count = vu[HEADER][0] & 0xFF;
    if (s.count < 3 || s.count > 30) return false;
    const s8 k = level_of(vu[SEEDS][1]);
    for (u32 i = 0; i < s.count; i++) {
        const u32 four = i / 4 * 3, lane = i % 4;       // four vertices lie in three quads: x, y, z
        const float (*const f)[4] = (const float (*)[4])vu;
        const float *const st = f[TEXTURE + i / 2];
        const u32 *const c = vu[COLOURS + i], (*const n)[4] = vu + NORMALS + four;
        s.vertex[i] = {f[PLACES + four][lane], f[PLACES + four + 1][lane], f[PLACES + four + 2][lane], (u8)c[0], (u8)c[1], (u8)c[2], (u8)c[3],
                       i % 2 ? st[3] : st[0], i % 2 ? st[2] : st[1], (s8)n[0][lane], (s8)n[1][lane], (s8)n[2][lane], k, 1};
    }
    corners(vu, vu[HEADER][1] & 0xFF, s);
    return true;
}

namespace {
u32 triangles(const Strip &s, draw::Vertex *out)
{
    u32 n = 0, from = 0;
    for (u32 i = 2; i < s.count; i++) {
        if (!s.draws[i]) {
            from = i;
            continue;
        }
        const u32 turned = (i - from) & 1;
        out[n++] = s.vertex[i - 2], out[n++] = s.vertex[i - 1 + turned], out[n++] = s.vertex[i - turned];
    }
    return n;
}

// ---- what the renderer keeps, by the strip's address ----
// A strip of a loaded model stays as it is till its section of the track makes room for another. To see that without reading all of it each
// frame, a few of its words are looked at every time and the whole of it now and then. Strips made this frame are not kept.
struct Sums { u64 few, all; };
inline u64 stir(u64 h, u64 w)
{
    h = (h ^ w) * 0x9E3779B97F4A7C15ull;
    return h ^ h >> 32;
}
inline u64 word(const u8 *p)
{
    u64 v;
    memcpy(&v, p, 8);
    return v;
}
u64 few_of(const u8 *p, u32 bytes)          // its header, and two of its places
{
    return stir(stir(word(p + 16), word(p + 40)), word(p + (bytes / 2 & ~7u)));
}
u64 all_of(const u8 *p, u32 bytes)
{
    u64 a = bytes, b = 1;
    for (u32 i = 0; i < bytes; i += 16) a = stir(a, word(p + i)), b = stir(b, word(p + i + 8));
    return stir(a, b);
}
struct Kept {
    u32 at, quads, first, count;
    Sums sums;
    u32 generation, looked;                 // `looked`: the frame all of it was read in
};
constexpr u32 LOOK_EVERY = 64;

class Shelf {
    std::vector<Kept> slots = std::vector<Kept>(1 << 16);
    u32 used = 0, generation = 1;
    Kept &slot(u32 at)
    {
        const size_t mask = slots.size() - 1;
        for (size_t i = (at >> 4) * 0x9E3779B1u >> 7 & mask;; i = (i + 1) & mask)
            if (slots[i].generation != generation || slots[i].at == at) return slots[i];
    }

public:
    u32 room = 0, top = 0;
    void empty() { generation++, used = 0, top = 0; }
    // the strip's triangles in the renderer's buffer; null: not there and no room
    const Kept *find(u32 at, u32 quads)
    {
        const u8 *const p = host(at);
        const u32 bytes = quads * 16;
        Kept *k = &slot(at);
        const bool known = k->generation == generation && k->quads == quads;
        const u64 few = few_of(p, bytes);
        const bool look = !known || k->sums.few != few || frame_number - k->looked >= LOOK_EVERY;
        if (!look) return k;
        const u64 all = all_of(p, bytes);
        if (known && k->sums.all == all) {
            k->sums.few = few, k->looked = frame_number - (at >> 4 & 7);     // not all of them in the same frame again
            return k;
        }
        Strip s;
        draw::Vertex made[84];
        const u32 count = read_strip(at, quads, s) ? triangles(s, made) : 0;
        if (top + count > room) {
            frame.cache_short += count;
            return nullptr;
        }
        if (k->generation != generation && ++used * 2 > slots.size()) {
            std::vector<Kept> old(slots.size() * 2);
            old.swap(slots);
            for (const Kept &o : old)
                if (o.generation == generation) slot(o.at) = o;
            k = &slot(at);
        }
        *k = {at, quads, top, count, {few, all}, generation, frame_number - (at >> 4) % LOOK_EVERY};
        if (count) {
            if (!frame.fresh_runs.empty() && frame.fresh_runs.back().dst + frame.fresh_runs.back().count == top) frame.fresh_runs.back().count += count;
            else frame.fresh_runs.push_back({top, (u32)frame.fresh.size(), count});
            frame.fresh.insert(frame.fresh.end(), made, made + count);
        }
        top += count;
        return k;
    }
} shelf;
u32 epoch;
}   // namespace

void add_strip(u32 data, u32 quads, draw::Call &to)
{
    u32 first, count;
    const Kept *const kept = shelf.room && !now.polygons && data < EXT_BASE && quads >= 4 ? shelf.find(data, quads) : nullptr;
    if (kept) first = kept->first, count = kept->count;
    else {
        Strip s;
        if (!read_strip(data, quads, s)) return;
        const size_t at = frame.vertices.size();
        frame.vertices.resize(at + 84);
        count = triangles(s, &frame.vertices[at]);
        frame.vertices.resize(at + count);
        first = frame.dyn_base + (u32)at;
    }
    if (!count) return;
    if (to.ranges && frame.ranges.back().first + frame.ranges.back().count == first) frame.ranges.back().count += count;
    else frame.ranges.push_back({first, count}), to.ranges++;
    to.count += count;
}

void strips_begin_frame()
{
    constexpr u32 A_HEAVY_FRAME = 1536 * 1024;          // vertices one frame may add: the shelf is emptied before that is not left
    const u32 lost = picture_epoch.load(), room = picture_cache_vertices();
    frame.cache_short = 0;
    if (lost != epoch || room != shelf.room) {
        epoch = lost, shelf.room = room;
        shelf.empty();
    } else if (room && shelf.top + std::min(A_HEAVY_FRAME, room / 2) > room) {
        frame.cache_short = shelf.top;
        shelf.empty();
    }
    frame.dyn_base = shelf.room, frame.epoch = epoch;
}
}   // namespace lists
