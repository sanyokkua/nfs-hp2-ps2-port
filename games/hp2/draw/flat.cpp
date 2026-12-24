// SPDX-License-Identifier: MIT
// The 2D. The game lays it out for 4:3; on a wider picture each piece keeps its shape and its side of the screen.
// Facts: docs/clean-room/P5b-display-lists.md, 4, 16.
#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_map>

#include "lists.h"

using namespace game;
using Original = void (*)(Ctx &);

namespace lists {
namespace {
struct Box {
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    void take(float x, float y) { x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y); }
    void take(const Box &b) { x0 = std::min(x0, b.x0), x1 = std::max(x1, b.x1), y0 = std::min(y0, b.y0), y1 = std::max(y1, b.y1); }
    float width() const { return x1 - x0; }
    float height() const { return y1 - y0; }
    float middle() const { return (x0 + x1) / 2; }
    bool a_letter(float most) const { return width() <= most && height() <= most; }
    bool same_row(const Box &b) const { return b.y0 <= y1 + 4 && y0 <= b.y1 + 4; }
};
Box box_of(const draw::Vertex *v, u32 count)
{
    Box b;
    for (u32 i = 0; i < count; i++) b.take(v[i].x, v[i].y);
    return b;
}

// Boxes that belong together, two at a time: root() is the same for all of one group
class Groups {
    std::vector<int> up;

public:
    explicit Groups(size_t n) : up(n) { std::iota(up.begin(), up.end(), 0); }
    int root(int i)
    {
        while (up[i] != i) i = up[i] = up[up[i]];
        return i;
    }
    void join(int a, int b) { up[root(b)] = root(a); }
};
// Letters beside each other are a line. `gap(a, b)`: how far apart two of them may be, never more than `most_gap`
template <class Item, class Gap> Groups lines_of(const std::vector<Item> &all, float most_letter, float most_gap, Gap gap)
{
    Groups groups(all.size());
    std::vector<int> letters;
    for (int i = 0; i < (int)all.size(); i++)
        if (all[i].box.a_letter(most_letter)) letters.push_back(i);
    std::sort(letters.begin(), letters.end(), [&](int a, int b) { return all[a].box.x0 < all[b].box.x0; });
    for (size_t i = 0; i < letters.size(); i++)
        for (size_t j = i + 1; j < letters.size(); j++) {
            const Box &a = all[letters[i]].box, &b = all[letters[j]].box;
            if (b.x0 - a.x1 >= most_gap) break;
            if (b.x0 - a.x1 < gap(a, b) && a.same_row(b)) groups.join(letters[i], letters[j]);
        }
    return groups;
}

// ---- the game's own pieces: the parts of a strip, and the line each is of ----
struct Part { float x0, x1, whole; };       // whole: the middle of what goes together with it
struct Polygon { u32 at; Box box; };
template <class Do> void ring(u32 head, Do work)
{
    int most = 4096;
    for (u32 n = LW(head); n && n != head && most; n = LW(n), most--) work(n);
}
Polygon polygon(u32 at)
{
    Polygon p{at, {}};
    for (u32 corner = at + 16; corner < at + 80; corner += 16) p.box.take(real(corner), real(corner + 4));
    return p;
}
constexpr u32 POLYGONS = 36;                // in a strip
constexpr float PART_GAP = 32;
std::unordered_map<u32, float> line_of;     // a polygon's
u32 lines_from = ~0u;                       // the frame they were found in
std::vector<Part> strip_parts;              // of the strip being drawn
std::unordered_map<u32, std::vector<Part>> packet_parts;

void find_lines(u32 manager)
{
    constexpr int LAYERS = 29;
    std::vector<Polygon> all;
    for (u32 layer = 0; layer < LAYERS; layer++)
        ring(manager + layer * 8, [&](u32 strip) { ring(strip + POLYGONS, [&](u32 p) { all.push_back(polygon(p)); }); });
    constexpr float LETTER = 40;
    Groups groups = lines_of(all, LETTER, PART_GAP, [](const Box &, const Box &) { return PART_GAP; });
    std::vector<Box> lines(all.size());
    for (size_t i = 0; i < all.size(); i++) lines[groups.root((int)i)].take(all[i].box);
    line_of.clear();
    for (size_t i = 0; i < all.size(); i++)
        if (all[i].box.a_letter(LETTER)) line_of[all[i].at] = lines[groups.root((int)i)].middle();
}
std::vector<Part> parts_of(u32 strip)
{
    std::vector<Part> all, parts;
    constexpr float UNKNOWN = 1e9f;
    ring(strip + POLYGONS, [&](u32 at) {
        const Box b = polygon(at).box;
        const auto line = line_of.find(at);
        all.push_back({b.x0, b.x1, line == line_of.end() ? UNKNOWN : line->second});
    });
    std::sort(all.begin(), all.end(), [](const Part &a, const Part &b) { return a.x0 < b.x0; });
    for (const Part &p : all) {
        if (parts.empty() || p.x0 - parts.back().x1 >= PART_GAP) {
            parts.push_back(p);
            continue;
        }
        parts.back().x1 = std::max(parts.back().x1, p.x1);
        if (parts.back().whole == UNKNOWN) parts.back().whole = p.whole;
    }
    for (Part &p : parts)
        if (p.whole == UNKNOWN) p.whole = (p.x0 + p.x1) / 2;
    return parts;
}

// ---- the pieces of the 2D layer, put in their places at the end of the frame ----
struct Piece {
    Box box;                                // without the target's corner
    u32 first, count, packet, look;         // look: what it shows
    float left;
    bool sides;                             // the race's own 2D: it keeps to the sides
};
std::vector<Piece> pieces;

// Where the middle of a line goes. A line that slides in crosses from one place to the next over 64 pixels instead of jumping.
float place(float m, bool sides, bool moves, float narrower)
{
    constexpr float LEFT = 150, RIGHT = 352, HALF = 32;
    const float left = m * narrower, middle = 256 + (m - 256) * narrower, right = 512 - (512 - m) * narrower;
    if (!sides) return middle;
    if (!moves) return m < LEFT ? left : m > RIGHT ? right : middle;
    const float from_left = std::clamp((m - (LEFT - HALF)) / (2 * HALF), 0.0f, 1.0f), to_right = std::clamp((m - (RIGHT - HALF)) / (2 * HALF), 0.0f, 1.0f);
    return to_right > 0 ? middle + (right - middle) * to_right : left + (middle - left) * from_left;
}

void put_in_places()
{
    if (pieces.empty()) return;
    constexpr float LETTER = 64;
    Groups groups = lines_of(pieces, LETTER, LETTER, [](const Box &a, const Box &b) { return std::max(32.0f, 0.9f * std::max(a.height(), b.height())); });
    struct Line {
        Box box;
        int letters = 0;
        float first_x = 1e9f;
        u32 first_look = 0;
        bool moves = false;
    };
    std::vector<Line> lines(pieces.size());
    for (size_t i = 0; i < pieces.size(); i++) {
        Line &l = lines[groups.root((int)i)];
        const Piece &p = pieces[i];
        l.box.take(p.box), l.letters++;
        if (p.box.x0 < l.first_x) l.first_x = p.box.x0, l.first_look = p.look;
    }
    // a line that was seen moving counts as moving till it is gone: it does not jump where it comes to rest
    struct Seen { float middle; bool moves; };
    static std::unordered_map<u64, Seen> before;
    std::unordered_map<u64, Seen> seen;
    for (Line &l : lines) {
        if (l.letters < 2) continue;
        const u64 name = (u64)l.first_look << 32 | (u32)l.letters << 8 | ((u32)(l.box.y0 / 64) & 0xFF);
        const auto was = before.find(name);
        l.moves = was != before.end() && (was->second.moves || std::fabs(was->second.middle - l.box.middle()) > 0.25f);
        seen[name] = {l.box.middle(), l.moves};
    }
    before.swap(seen);
    const float narrower = picture_narrow();
    for (size_t i = 0; i < pieces.size(); i++) {
        const Piece &p = pieces[i];
        const Line &l = lines[groups.root((int)i)];
        float whole = p.box.middle();
        if (l.letters > 1) whole = l.box.middle();
        else if (const auto parts = packet_parts.find(p.packet); parts != packet_parts.end())
            for (const Part &part : parts->second)
                if (p.box.middle() >= part.x0 && p.box.middle() <= part.x1) whole = part.whole;
        const float to = place(whole, p.sides, l.moves, narrower);
        for (draw::Vertex *v = &frame.vertices[p.first], *end = v + p.count; v < end; v++) v->x = p.left + to + (v->x - p.left - whole) * narrower;
    }
}

// ---- edges ----
// A letter's cell is a column too wide on some fonts and shows the edge of its neighbour: a lone dark column with nothing between it and the letter
void clean_letter(const draw::Texture &font, draw::Vertex *v)
{
    float x0 = v[0].x, x1 = x0, s0 = v[0].s, s1 = s0, t0 = v[0].t, t1 = t0;
    for (int i = 1; i < 6; i++) {
        x0 = std::min(x0, v[i].x), x1 = std::max(x1, v[i].x);
        s0 = std::min(s0, v[i].s), s1 = std::max(s1, v[i].s), t0 = std::min(t0, v[i].t), t1 = std::max(t1, v[i].t);
    }
    const int left = (int)(s0 * (float)font.w), right = (int)(s1 * (float)font.w - 0.01f), top = (int)(t0 * (float)font.h), bottom = std::min((int)(t1 * (float)font.h), font.h - 1);
    if (right - left < 3 || x1 <= x0 || left < 0 || top < 0 || right >= font.w) return;
    const auto inked = [&](int column, int row) { return font.font_alpha[(size_t)row * font.w + column] > 8; };
    const auto lone = [&](int column, int beside) {
        bool ink = false;
        for (int row = top; row <= bottom; row++) {
            if (!inked(column, row)) continue;
            if (inked(beside, row)) return false;
            ink = true;
        }
        return ink;
    };
    constexpr float CUT = 1.5f;             // texels: the column, and half the next for the filter
    const float x = CUT * (x1 - x0) / ((s1 - s0) * (float)font.w), s = CUT / (float)font.w;
    const bool cut_left = lone(left, left + 1), cut_right = lone(right, right - 1);
    for (int i = 0; i < 6; i++) {
        if (cut_right && v[i].x == x1) v[i].x -= x, v[i].s -= s;
        else if (cut_left && v[i].x == x0) v[i].x += x, v[i].s += s;
    }
}
// The first two columns of the mirror's target are not drawn on. They are the right edge of its picture: it ends short of them
void clean_mirror(draw::Vertex *v)
{
    const Box b = box_of(v, 6);
    float s_left = 0, s_right = 0;
    for (int i = 0; i < 6; i++) (v[i].x == b.x1 ? s_right : s_left) = v[i].s;
    const float part = 2 / (float)mirror_target().width();
    if (b.width() <= 0) return;
    for (int i = 0; i < 6; i++)
        if (v[i].x == b.x1) v[i].s += (s_left - s_right) * part, v[i].x -= b.width() * part;
}

// ---- the 2D in the pictures between two frames ----
// A draw is known again by what it shows; if it moved less than this it goes half the way
void halve_flat()
{
    constexpr float A_JUMP = 40;
    struct Seen { u64 look; u32 first, count; bool taken; };
    static std::vector<Seen> before, seen;
    static std::vector<draw::Vertex> vertices_before, vertices;
    seen.clear(), vertices.clear();
    for (size_t i = 0; halves && i < frame.draws.size(); i++) {
        draw::Call &d = frame.draws[i];
        if ((d.target != 0 && d.target != 3) || !d.count || d.indexed || d.mid_verts) continue;
        u64 look = ((u64)(uintptr_t)d.tex ^ (u64)(d.rt + 1) << 56) * 0x9E3779B97F4A7C15ull + d.count;
        for (u32 k = 0; k < d.count; k++) {
            u64 st;
            memcpy(&st, &frame.vertices[d.first + k].s, 8);
            look = (look ^ st) * 0x100000001B3ull;
            look ^= look >> 32;
        }
        Seen *nearest = nullptr;
        float least = A_JUMP;
        for (Seen &s : before) {
            if (s.look != look || s.count != d.count || s.taken) continue;
            float far = 0;
            for (u32 k = 0; k < d.count; k++) {
                const draw::Vertex &a = vertices_before[s.first + k], &b = frame.vertices[d.first + k];
                far = std::max({far, std::fabs(a.x - b.x), std::fabs(a.y - b.y)});
            }
            if (far < least) least = far, nearest = &s;
        }
        seen.push_back({look, (u32)vertices.size(), d.count, false});
        vertices.insert(vertices.end(), frame.vertices.begin() + d.first, frame.vertices.begin() + d.first + d.count);
        if (!nearest || least < 0.01f) continue;
        nearest->taken = true;
        d.mid_verts = true, d.mid_first = (u32)frame.vertices.size();
        for (u32 k = 0; k < d.count; k++) {
            draw::Vertex v = frame.vertices[d.first + k];
            const draw::Vertex &was = vertices_before[nearest->first + k];
            v.x = 0.5f * (was.x + v.x), v.y = 0.5f * (was.y + v.y);
            frame.vertices.push_back(v);
        }
    }
    before.swap(seen), vertices_before.swap(vertices);
}
}   // namespace

void clean_edges(u32 first)
{
    if (frame.vertices.size() != first + 6) return;
    const draw::Texture *const t = frame.draws.back().tex;
    if (t && !t->font_alpha.empty()) clean_letter(*t, &frame.vertices[first]);
    if (now.texture && now.texture == mirror_texture() && now.target.id() != 7) clean_mirror(&frame.vertices[first]);
}

void narrow(u32 first, u32 packet, float left)
{
    if (now.target.id() >= 7) return;       // the mirror and the reflections are as wide as they were
    const bool layer = now.target.is_flat_layer();
    const u32 t = now.texture, radial_blur = LW(gp() - 25124), total = (u32)frame.vertices.size() - first;
    if (!layer && t && (t == radial_blur || t == previous_texture())) return;       // all of the view, in pieces
    const float narrower = picture_narrow();
    const u32 each = total % 6 ? total : 6;
    for (u32 at = first; at < first + total; at += each) {
        draw::Vertex *const v = &frame.vertices[at];
        Box b = box_of(v, each);
        b.x0 -= left, b.x1 -= left;
        const bool plain = !t || LH(t + 0x24) <= 64;
        if ((b.width() >= 400 && plain) || (layer && b.x0 <= 0.5f && b.x1 >= 511.5f)) continue;     // a fade, a backdrop: over all of the wide picture
        if (layer) {
            u32 s, w;
            memcpy(&s, &v->s, 4), memcpy(&w, &v->t, 4);
            pieces.push_back({b, at, each, packet, t ^ s * 31 ^ w * 131, left, hud_up()});
        } else {                            // the sun, a spark: where it is
            const float middle = left + b.middle();
            for (u32 i = 0; i < each; i++) v[i].x = middle + (v[i].x - middle) * narrower;
        }
    }
}
void flat_end() { put_in_places(), halve_flat(); }
void flat_begin_frame() { pieces.clear(), packet_parts.clear(); }
}   // namespace lists

using namespace lists;

void HOOK_RenderLayer__20FlailerRenderManageriP5eView(Ctx &c, Original orig)
{
    if (lines_from != frame_number) {       // the frame's first layer
        lines_from = frame_number;
        line_of.clear();
        if (frame.wide) find_lines(c.r[4].w[0]);
    }
    orig(c);
}
void HOOK_Render__12FlailerStripP5eView(Ctx &c, Original orig)
{
    if (frame.wide) strip_parts = parts_of(c.r[4].w[0]);
    orig(c);
    strip_parts.clear();
}
void HOOK_AddData__12eDmaDataListUsPvUsUs(Ctx &c, Original orig)
{
    constexpr u32 PACKET = 4;
    if (!strip_parts.empty() && (c.r[5].w[0] & 0xFFFF) == PACKET) packet_parts[c.r[6].w[0]] = strip_parts;
    orig(c);
}
