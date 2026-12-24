// SPDX-License-Identifier: MIT
// The PS2's sound chip: 2 MB of sound memory, two cores of 24 voices, 48,000 stereo samples a second.
// Facts: docs/clean-room/P3a-sound-chip.md. Every register is named by the number the console's sound library gives it.
#pragma once
#include "ps2.h"

namespace spu2 {

constexpr u32 MEMORY = 0x200000;
constexpr int RATE = 48000;

// The register part (bits 8-15) of an entry; bit 0 is the core, bits 1-5 the voice.
enum Register : u32 {
    VOLL = 0x00, VOLR, PITCH, ADSR1, ADSR2, ENVX, VOLXL, VOLXR,
    MMIX = 0x08, MVOLL, MVOLR, EVOLL, EVOLR, AVOLL, AVOLR, BVOLL, BVOLR, MVOLXL, MVOLXR,
    PMON = 0x13, NON, KON, KOFF, ENDX, VMIXL, VMIXEL, VMIXR, VMIXER,
    ESA = 0x1C, EEA,
    SSA = 0x20, LSAX, NAX,
};
constexpr u32 entry(u32 reg, int core, int voice = 0) { return reg << 8 | (u32)voice << 1 | (u32)core; }

enum Attribute : u32 { EFFECT_ON = 0x2, NOISE_CLOCK = 0x8 };

struct Effect {
    int mode;                       // 0-9: off, room, studio 1-3, hall, space, echo, delay, pipe
    s16 depth[2];
    int delay, feedback;            // echo and delay only
    bool clear;                     // empty the work area too
};

void reset();
void set(u32 entry, u32 value);
u32 get(u32 entry);
void set_attribute(int core, u32 attribute, u32 value);
void set_effect(int core, const Effect &effect);
void clear_effect(int core);
void write(u32 address, const u8 *from, u32 size);
void read(u32 address, u8 *to, u32 size);

void render(s16 *stereo, int frames);          // the next samples; from any thread

}   // namespace spu2
