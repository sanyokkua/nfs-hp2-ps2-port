// SPDX-License-Identifier: MIT
#include "spu2.h"

#include <algorithm>
#include <cstdlib>
#include <mutex>

namespace spu2 {
namespace {

constexpr int VOICES = 24;
constexpr int RUN = 128;                        // samples made at a time, voice after voice
constexpr u32 AREA = 0x10000;                   // the largest effect work area, in samples

const s16 gauss[512] = {
#include "spu2_gauss.inc"
};

// The effect's registers, in the chip's order.
enum { APF1_SIZE, APF2_SIZE, IIR, COMB1, COMB2, COMB3, COMB4, WALL, APF1, APF2,
       L_SAME, R_SAME, L_COMB1, R_COMB1, L_COMB2, R_COMB2, L_SAME_FROM, R_SAME_FROM, L_DIFF, R_DIFF,
       L_COMB3, R_COMB3, L_COMB4, R_COMB4, L_DIFF_FROM, R_DIFF_FROM, L_APF1, R_APF1, L_APF2, R_APF2, L_IN, R_IN, EFFECT_REGISTERS };

struct Preset { u32 size; u16 reg[EFFECT_REGISTERS]; };     // size in bytes
const Preset presets[10] = {
#include "spu2_effects.inc"
};

s32 clamp16(s32 v) { return std::clamp(v, -32768, 32767); }
s32 scale(s32 v, s32 by) { return v * by >> 15; }

// A level that moves by itself: an envelope or a volume sweep. rate = shift << 2 | step.
struct Ramp {
    u32 waited = 0;

    s32 next(s32 level, u32 rate, bool falls, bool exponential)
    {
        const int shift = (int)(rate >> 2), step = (int)(rate & 3);
        u32 wait = 1u << std::max(0, shift - 11);
        if (exponential && !falls && level > 0x6000) wait *= 4;
        if (++waited < wait) return level;
        waited = 0;
        s32 by = (falls ? step - 8 : 7 - step) * (1 << std::max(0, 11 - shift));
        if (exponential && falls) by = scale(by, level);
        return std::clamp(level + by, 0, 0x7FFF);
    }
};

struct Volume {
    u16 set_to = 0;
    s32 level = 0;
    Ramp ramp;

    void set(u16 value)
    {
        set_to = value;
        ramp.waited = 0;
        if (!sweeps()) level = (s16)(value << 1);
    }
    bool sweeps() const { return set_to & 0x8000; }
    s32 next()
    {
        if (sweeps()) {
            const s32 size = ramp.next(std::abs(level), set_to & 0x7F, set_to & 0x2000, set_to & 0x4000);
            level = set_to & 0x1000 ? -size : size;
        }
        return level;
    }
};

enum class Stage { silent, attack, decay, sustain, release };

struct Voice {
    bool started = false;                       // a voice never keyed on costs nothing
    Volume volume[2];
    u32 pitch = 0;
    u16 adsr[2] = {};
    u32 start = 0, loop = 0, block = 0;         // addresses in sound memory

    s16 samples[28] = {};                       // the block being played, and the next of its samples
    int next_sample = 0;
    u8 flags = 0;
    s32 last[2] = {};                           // what the next block's filter builds on
    s32 window[4] = {};                         // the four samples around the place, oldest first
    u32 place = 0;                              // 4.12

    Stage stage = Stage::silent;
    s32 envelope = 0;
    Ramp ramp;
};

struct Core {
    Voice voice[VOICES];
    Volume master[2];
    u32 mask[VMIXER - PMON + 1] = {};           // PMON to VMIXER, a bit for each voice; KON and KOFF hold nothing
    u16 param[BVOLR - MMIX + 1] = {};           // MMIX to BVOLR; MVOL is in `master`

    u32 noise_clock = 0;
    s32 noise_timer = 0;
    u16 noise = 1;

    bool effect_on = false;
    u32 area_start = 0, area_end = 0;           // bytes, the end included
    u16 effect[EFFECT_REGISTERS] = {};
    u32 length = 1;                             // of the work area, in samples
    u32 at = 0;                                 // the place in it that moves on with each step
    bool second = false;                        // the effect takes one step for two samples
    s32 first_in[2] = {}, now[2] = {}, before[2] = {};
    s16 area[AREA] = {};

    u32 &masks(u32 reg) { return mask[reg - PMON]; }
    u16 &params(u32 reg) { return param[reg - MMIX]; }
    bool lets(u32 bit) { return params(MMIX) & bit; }
    bool in(u32 reg, int voice) { return masks(reg) >> voice & 1; }
};

u8 memory[MEMORY];
Core cores[2];
std::mutex lock;
using Guard = std::lock_guard<std::mutex>;

// ---- voices ---------------------------------------------------------------------------------------------------------------------

void decode_block(Voice &v)
{
    static const int weights[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    const u8 *b = memory + (v.block & (MEMORY - 16));
    int shift = b[0] & 15;
    if (shift > 12) shift = 9;
    const int *weight = weights[std::min(b[0] >> 4, 4)];
    s32 newer = v.last[0], older = v.last[1];
    for (int i = 0; i < 28; i++) {
        const int nibble = b[2 + i / 2] >> (i & 1 ? 4 : 0) & 15;
        const s32 sample = clamp16(((s16)(nibble << 12) >> shift) + ((newer * weight[0] + older * weight[1]) >> 6));
        older = newer;
        newer = sample;
        v.samples[i] = (s16)sample;
    }
    v.last[0] = newer;
    v.last[1] = older;
    v.next_sample = 0;
    v.flags = b[1];
    if (v.flags & 4) v.loop = v.block;
}

void next_block(Core &c, int n)
{
    Voice &v = c.voice[n];
    if (v.flags & 1) {
        c.masks(ENDX) |= 1u << n;
        v.block = v.loop;
        if (!(v.flags & 2)) {
            v.stage = Stage::silent;
            v.envelope = 0;
        }
    } else {
        v.block = (v.block + 16) & (MEMORY - 1);
    }
    decode_block(v);
}

void key_on(Core &c, int n)
{
    Voice &v = c.voice[n];
    v.started = true;
    v.block = v.loop = v.start;
    v.place = 0;
    std::fill(v.last, v.last + 2, 0);
    std::fill(v.window, v.window + 4, 0);
    v.stage = Stage::attack;
    v.envelope = 1;                             // not 0: the game takes a voice at 0 for one that has ended
    v.ramp.waited = 0;
    c.masks(ENDX) &= ~(1u << n);
    decode_block(v);
}

void key_off(Voice &v)
{
    if (v.stage == Stage::silent) return;
    v.stage = Stage::release;
    v.ramp.waited = 0;
}

void next_envelope(Voice &v)
{
    const u32 a = v.adsr[0], b = v.adsr[1];
    switch (v.stage) {
    case Stage::silent:
        v.envelope = 0;
        break;
    case Stage::attack:
        v.envelope = v.ramp.next(v.envelope, a >> 8 & 0x7F, false, a & 0x8000);
        if (v.envelope == 0x7FFF) v.stage = Stage::decay;
        break;
    case Stage::decay:
        v.envelope = v.ramp.next(v.envelope, (a >> 4 & 15) << 2, true, true);
        if (v.envelope <= (s32)((a & 15) + 1) << 11) v.stage = Stage::sustain;
        break;
    case Stage::sustain:
        v.envelope = v.ramp.next(v.envelope, b >> 6 & 0x7F, b & 0x4000, b & 0x8000);
        break;
    case Stage::release:
        v.envelope = v.ramp.next(v.envelope, (b & 31) << 2, true, b & 0x20);
        if (v.envelope == 0) v.stage = Stage::silent;
        break;
    }
}

s32 interpolate(const s32 *w, u32 place)
{
    const u32 i = place >> 4 & 0xFF;
    return clamp16(scale(w[0], gauss[0xFF - i]) + scale(w[1], gauss[0x1FF - i]) + scale(w[2], gauss[0x100 + i]) + scale(w[3], gauss[i]));
}

// One voice's next samples into `out`. `out` comes in with those of the voice before it, which may bend this one's pitch.
void run_voice(Core &c, int n, const s16 *noise, s32 *out, int count)
{
    Voice &v = c.voice[n];
    const bool bent = n && c.in(PMON, n), noisy = c.in(NON, n);
    for (int i = 0; i < count; i++) {
        u32 step = std::min<u32>(v.pitch, 0x3FFF);
        if (bent) step = std::min<u32>(step * (u32)(out[i] + 0x8000) >> 15, 0x3FFF);
        const s32 sample = noisy ? noise[i] : v.stage == Stage::silent ? 0 : interpolate(v.window, v.place);
        for (v.place += step; v.place >= 0x1000; v.place -= 0x1000) {
            v.window[0] = v.window[1], v.window[1] = v.window[2], v.window[2] = v.window[3];
            v.window[3] = v.samples[v.next_sample];
            if (++v.next_sample == 28) next_block(c, n);
        }
        next_envelope(v);
        out[i] = scale(sample, v.envelope);
    }
}

void run_noise(Core &c, s16 *out, int count)
{
    const s32 step = (s32)(c.noise_clock & 3) + 4, period = 0x20000 >> (c.noise_clock >> 2 & 15);
    for (int i = 0; i < count; i++) {
        c.noise_timer -= step;
        if (c.noise_timer < 0) {
            const u32 r = c.noise;
            c.noise = (u16)(r << 1 | ((r >> 15 ^ r >> 12 ^ r >> 11 ^ r >> 10 ^ 1) & 1));
            c.noise_timer += period;
            if (c.noise_timer < 0) c.noise_timer += period;
        }
        out[i] = (s16)c.noise;
    }
}

// ---- the effect -----------------------------------------------------------------------------------------------------------------

void measure_area(Core &c)
{
    c.length = std::clamp<u32>((c.area_end + 1 - c.area_start) / 2, 1, AREA);
    c.at %= c.length;
}

void step_effect(Core &c, s32 left, s32 right)
{
    const s32 length = (s32)c.length;
    auto cell = [&](s32 offset) -> s16 & {
        s32 i = ((s32)c.at + offset) % length;
        return c.area[i < 0 ? i + length : i];
    };
    auto offset = [&](int reg) { return c.effect[reg] * 4; };
    auto amount = [&](int reg) { return (s32)(s16)c.effect[reg]; };

    auto reflect = [&](int to, int from, s32 in) {
        const s32 old = cell(offset(to) - 1);
        cell(offset(to)) = (s16)clamp16(scale(in + scale(cell(offset(from)), amount(WALL)) - old, amount(IIR)) + old);
    };
    const s32 in[2] = {scale(left, amount(L_IN)), scale(right, amount(R_IN))};
    reflect(L_SAME, L_SAME_FROM, in[0]);
    reflect(R_SAME, R_SAME_FROM, in[1]);
    reflect(L_DIFF, R_DIFF_FROM, in[0]);
    reflect(R_DIFF, L_DIFF_FROM, in[1]);

    auto all_pass = [&](s32 v, int place, int size, int gain) {
        const s32 echo = cell(offset(place) - offset(size));
        v -= scale(echo, amount(gain));
        cell(offset(place)) = (s16)clamp16(v);
        return scale(v, amount(gain)) + echo;
    };
    s32 v[2];                                   // a right register follows its left one
    for (int side = 0; side < 2; side++)
        v[side] = scale(cell(offset(L_COMB1 + side)), amount(COMB1)) + scale(cell(offset(L_COMB2 + side)), amount(COMB2)) +
                  scale(cell(offset(L_COMB3 + side)), amount(COMB3)) + scale(cell(offset(L_COMB4 + side)), amount(COMB4));
    for (int side = 0; side < 2; side++) v[side] = all_pass(v[side], L_APF1 + side, APF1_SIZE, APF1);
    for (int side = 0; side < 2; side++) v[side] = all_pass(v[side], L_APF2 + side, APF2_SIZE, APF2);
    for (int side = 0; side < 2; side++) c.now[side] = clamp16(v[side]);
    c.at = (c.at + 1) % c.length;
}

void run_effect(Core &c, s32 left, s32 right, s32 out[2])
{
    if (!c.second) {
        c.first_in[0] = left, c.first_in[1] = right;
        for (int side = 0; side < 2; side++) out[side] = (c.before[side] + c.now[side]) / 2;
    } else {
        for (int side = 0; side < 2; side++) out[side] = c.before[side] = c.now[side];
        step_effect(c, (c.first_in[0] + left) / 2, (c.first_in[1] + right) / 2);
    }
    c.second = !c.second;
}

void empty_area(Core &c)
{
    std::fill(std::begin(c.area), std::end(c.area), (s16)0);
    c.at = 0;
    for (int side = 0; side < 2; side++) c.now[side] = c.before[side] = 0;
}

// ---- mixing ---------------------------------------------------------------------------------------------------------------------

// `sound` comes in with the outside input (the other core's output) and leaves with this core's.
void run_core(Core &c, s32 (*sound)[2], int count)
{
    s16 noise[RUN];
    s32 voice[RUN] = {}, dry[RUN][2] = {}, wet[RUN][2] = {};
    run_noise(c, noise, count);
    for (int n = 0; n < VOICES; n++) {
        Voice &v = c.voice[n];
        if (!v.started) {
            std::fill(voice, voice + count, 0);
            continue;
        }
        run_voice(c, n, noise, voice, count);
        const s32 to_dry[2] = {-(s32)c.in(VMIXL, n), -(s32)c.in(VMIXR, n)}, to_wet[2] = {-(s32)c.in(VMIXEL, n), -(s32)c.in(VMIXER, n)};
        for (int side = 0; side < 2; side++)
            for (int i = 0; i < count; i++) {
                const s32 part = scale(voice[i], v.volume[side].next());
                dry[i][side] += part & to_dry[side];
                wet[i][side] += part & to_wet[side];
            }
    }
    for (int i = 0; i < count; i++) {
        s32 out[2], send[2];
        for (int side = 0; side < 2; side++) {
            const s32 outside = scale(sound[i][side], (s16)c.params(BVOLL + (u32)side));
            out[side] = (c.lets(0x800u >> side) ? clamp16(dry[i][side]) : 0) + (c.lets(0x8u >> side) ? outside : 0);
            send[side] = (c.lets(0x200u >> side) ? clamp16(wet[i][side]) : 0) + (c.lets(0x2u >> side) ? outside : 0);
        }
        if (c.effect_on) {
            s32 back[2];
            run_effect(c, clamp16(send[0]), clamp16(send[1]), back);
            for (int side = 0; side < 2; side++) out[side] += scale(back[side], (s16)c.params(EVOLL + (u32)side));
        }
        for (int side = 0; side < 2; side++)
            sound[i][side] = (s32)std::clamp<s64>((s64)out[side] * c.master[side].next() >> 15, -32768, 32767);
    }
}

}   // namespace

// ---- registers ------------------------------------------------------------------------------------------------------------------

void reset()
{
    Guard guard(lock);
    for (int i = 0; i < 2; i++) {
        Core &c = cores[i];
        c = Core();
        c.masks(VMIXL) = c.masks(VMIXR) = 0xFFFFFF;
        c.params(MMIX) = 0xFFF;                 // until the driver says otherwise everything is heard, without an effect
        for (u32 reg = AVOLL; reg <= BVOLR; reg++) c.params(reg) = 0x7FFF;
        for (Volume &v : c.master) v.set(0x3FFF);
        c.area_end = i ? 0x1FFFFF : 0x1DFFFF;
        c.area_start = c.area_end + 1 - presets[0].size;
        std::copy(std::begin(presets[0].reg), std::end(presets[0].reg), c.effect);
        measure_area(c);
    }
}

void set(u32 entry, u32 value)
{
    Guard guard(lock);
    Core &c = cores[entry & 1];
    const u32 n = entry >> 1 & 31, reg = entry >> 8 & 0xFF;
    if (reg < MMIX || reg >= SSA) {
        if (n >= VOICES) return;
        Voice &v = c.voice[n];
        const u32 address = value & (MEMORY - 16);
        switch (reg) {
        case VOLL: case VOLR: v.volume[reg].set((u16)value); break;
        case PITCH: v.pitch = value & 0xFFFF; break;
        case ADSR1: case ADSR2: v.adsr[reg - ADSR1] = (u16)value; break;
        case SSA: v.start = address; break;
        case LSAX: v.loop = address; break;
        case NAX: v.block = address; break;
        }
        return;
    }
    switch (reg) {
    case MVOLL: case MVOLR: c.master[reg - MVOLL].set((u16)value); break;
    case MMIX: case EVOLL: case EVOLR: case AVOLL: case AVOLR: case BVOLL: case BVOLR: c.params(reg) = (u16)value; break;
    case PMON: case NON: case VMIXL: case VMIXEL: case VMIXR: case VMIXER: c.masks(reg) = value & 0xFFFFFF; break;
    case ENDX: c.masks(ENDX) = 0; break;
    case KON:
        for (int i = 0; i < VOICES; i++) if (value >> i & 1) key_on(c, i);
        break;
    case KOFF:
        for (int i = 0; i < VOICES; i++) if (value >> i & 1) key_off(c.voice[i]);
        break;
    case ESA: case EEA:
        if (reg == ESA) c.area_start = value & (MEMORY - 2);
        else c.area_end = (value | 0x1FFFF) & (MEMORY - 1);
        if (c.area_end >= c.area_start) measure_area(c);
        break;
    }
}

u32 get(u32 entry)
{
    Guard guard(lock);
    Core &c = cores[entry & 1];
    const u32 n = entry >> 1 & 31, reg = entry >> 8 & 0xFF;
    if (reg < MMIX || reg >= SSA) {
        if (n >= VOICES) return 0;
        const Voice &v = c.voice[n];
        switch (reg) {
        case VOLL: case VOLR: return v.volume[reg].set_to;
        case PITCH: return v.pitch;
        case ADSR1: case ADSR2: return v.adsr[reg - ADSR1];
        case ENVX: return (u32)v.envelope;
        case VOLXL: case VOLXR: return (u16)v.volume[reg - VOLXL].level;
        case SSA: return v.start;
        case LSAX: return v.loop;
        case NAX: return v.block;
        }
        return 0;
    }
    switch (reg) {
    case MMIX: case EVOLL: case EVOLR: case AVOLL: case AVOLR: case BVOLL: case BVOLR: return c.params(reg);
    case MVOLXL: case MVOLXR: return (u16)c.master[reg - MVOLXL].level;
    case PMON: case NON: case ENDX: case VMIXL: case VMIXEL: case VMIXR: case VMIXER: return c.masks(reg);
    case ESA: return c.area_start;
    case EEA: return c.area_end;
    }
    return 0;
}

void set_attribute(int core, u32 attribute, u32 value)
{
    Guard guard(lock);
    if (attribute == EFFECT_ON) cores[core & 1].effect_on = value != 0;
    else if (attribute == NOISE_CLOCK) cores[core & 1].noise_clock = value & 0x3F;
}

void set_effect(int core, const Effect &e)
{
    if (e.mode < 0 || e.mode > 9) return;
    Guard guard(lock);
    Core &c = cores[core & 1];
    const Preset &preset = presets[e.mode];
    u16 *r = c.effect;
    std::copy(std::begin(preset.reg), std::end(preset.reg), r);
    if (e.mode == 7 || e.mode == 8) {           // echo and delay are fitted to the delay and the feedback
        const int d = (e.delay + 1) * 32;
        r[WALL] = (u16)(e.feedback * 0x102);
        r[L_SAME] = (u16)(2 * d - r[APF1_SIZE]);
        r[R_SAME] = (u16)(d - r[APF2_SIZE]);
        r[L_SAME_FROM] = (u16)(r[R_SAME_FROM] + d);
        r[L_COMB1] = (u16)(r[R_COMB1] + d);
        r[R_APF1] = (u16)(r[R_APF2] + d);
        r[L_APF1] = (u16)(r[L_APF2] + d);
    }
    c.params(EVOLL) = (u16)e.depth[0];
    c.params(EVOLR) = (u16)e.depth[1];
    c.area_start = c.area_end - (preset.size - 2);
    c.at = 0;
    measure_area(c);
    if (e.clear) empty_area(c);
}

void clear_effect(int core)
{
    Guard guard(lock);
    empty_area(cores[core & 1]);
}

void write(u32 address, const u8 *from, u32 size)
{
    Guard guard(lock);
    for (u32 i = 0; i < size; i++) memory[(address + i) & (MEMORY - 1)] = from[i];
}

void read(u32 address, u8 *to, u32 size)
{
    Guard guard(lock);
    for (u32 i = 0; i < size; i++) to[i] = memory[(address + i) & (MEMORY - 1)];
}

void render(s16 *stereo, int frames)
{
    Guard guard(lock);
    while (frames > 0) {
        const int count = std::min(frames, RUN);
        s32 sound[RUN][2] = {};
        run_core(cores[0], sound, count);
        run_core(cores[1], sound, count);
        for (int i = 0; i < count; i++) {
            *stereo++ = (s16)sound[i][0];
            *stereo++ = (s16)sound[i][1];
        }
        frames -= count;
    }
}

}   // namespace spu2
