// SPDX-License-Identifier: MIT
// The PS2's main processor (EE) as the translated program and the port's own code see it: its registers, its memory, its system calls.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "ee_float.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef unsigned __int128 u128;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

// ---- registers
union GPR { u128 q; u64 d[2]; u32 w[4]; u16 h[8]; u8 b[16]; };
union FPR { float f; u32 u; };
union VF { u128 q; ee::Four v; float f[4]; u32 u[4]; };

struct Ctx {
    GPR r[32];
    FPR f[32];
    VF vf[32], vacc;                // VU0's vectors and their accumulator
    u64 hi, lo, hi1, lo1, sa;
    float acc, vq, vi_i;            // the FPU's accumulator, VU0's Q and I
    u32 condition;                  // what the last float comparison said
    u32 vstatus, vclip;
    u16 vi[16];
};

// ---- memory
// One block for the 32 MB and, right behind them, the port's own buffers that the game's code must reach (frame lists, model data), so an
// address is an offset. The 16 KB scratchpad, where this game has its stack, is the other place nearly every access goes to. The two are
// tested for here; the mirrors, VU0's memory and the hardware's registers are one call away.
const u32 MAIN_SIZE = 0x02000000, BLOCK_SIZE = 0x10000000, SCRATCHPAD = 0x70000000, SCRATCHPAD_SIZE = 0x4000;
extern u8 g_ram[BLOCK_SIZE + 64], g_spr[SCRATCHPAD_SIZE + 64];

u8 *host_far(u32 a);                // null: a register of the hardware
static inline bool in_scratchpad(u32 a) { return (a & ~(SCRATCHPAD_SIZE - 1)) == SCRATCHPAD; }
static inline u8 *host(u32 a)
{
    if (__builtin_expect(a < BLOCK_SIZE, 1)) return g_ram + a;
    return in_scratchpad(a) ? g_spr + (a - SCRATCHPAD) : host_far(a);
}

u64 load_far(u32 a, int bytes);
void store_far(u32 a, u64 v, int bytes);
template <class T> static inline T guest_load(u32 a)
{
    T v;
    if (__builtin_expect(a < BLOCK_SIZE, 1)) memcpy(&v, g_ram + a, sizeof v);
    else if (in_scratchpad(a)) memcpy(&v, g_spr + (a - SCRATCHPAD), sizeof v);
    else v = (T)load_far(a, sizeof v);
    return v;
}
template <class T> static inline void guest_store(u32 a, T v)
{
    if (__builtin_expect(a < BLOCK_SIZE, 1)) memcpy(g_ram + a, &v, sizeof v);
    else if (in_scratchpad(a)) memcpy(g_spr + (a - SCRATCHPAD), &v, sizeof v);
    else store_far(a, v, sizeof v);
}
static inline u8 LB(u32 a) { return guest_load<u8>(a); }
static inline u16 LH(u32 a) { return guest_load<u16>(a); }
static inline u32 LW(u32 a) { return guest_load<u32>(a); }
static inline u64 LD(u32 a) { return guest_load<u64>(a); }
static inline void SB(u32 a, u8 v) { guest_store(a, v); }
static inline void SH(u32 a, u16 v) { guest_store(a, v); }
static inline void SW(u32 a, u32 v) { guest_store(a, v); }
static inline void SD(u32 a, u64 v) { guest_store(a, v); }

// 16 bytes at once: the processor ignores the address's low four bits
void store_far_quad(u32 a, u128 v);
static inline u128 LQ(u32 a)
{
    u128 v = 0;
    if (const u8 *p = host(a & ~15u)) memcpy(&v, p, 16);
    return v;
}
static inline void SQ(u32 a, u128 v)
{
    if (u8 *p = host(a & ~15u)) memcpy(p, &v, 16);
    else store_far_quad(a & ~15u, v);
}

// a piece of the game's memory at once, wherever it lies
void copy_to_guest(u32 to, const void *from, u32 size);
void copy_from_guest(void *to, u32 from, u32 size);

// The port's buffers behind the 32 MB: port_memory makes the bytes from `from` on usable for the game's DMA as well; false when there is
// no room for them.
const u32 EXT_BASE = MAIN_SIZE, EXT_MAX = BLOCK_SIZE - MAIN_SIZE;
extern u32 g_ext_size;              // how much of it is in use
bool ext_commit(u32 from, u32 bytes);

// ---- functions
struct FuncEntry {
    u32 addr;
    void (*fn)(Ctx &);
};
extern const FuncEntry g_functable[];
extern const int g_functable_size;
void ps2_call(Ctx &c, u32 addr);    // the function at an address of the game's

static inline u64 sx32(u32 v) { return (u64)(s64)(s32)v; }      // a 32-bit value as a register holds it

// ---- interrupts
// Bits 0 to 15: a cause of the interrupt controller waits; bit 31: a channel of the DMA (its bit is in g_dmac_pending). The game's thread
// takes them at a function's start and when a loop goes back. Any thread may raise one.
extern volatile u32 g_irq_pending, g_dmac_pending;
void raise_intc(int cause);
void raise_dmac(int channel);
void ps2_take_interrupts(Ctx &c);
void ps2_idle(Ctx &c);              // in a loop that waits for an interrupt: takes it, or sleeps until one comes
void ps2_interrupts_on(Ctx &c);
void ps2_interrupts_off();
extern bool g_interrupts_off;

// ---- the system
void ps2_syscall(Ctx &c, u32 pc);
[[noreturn]] void ps2_break(Ctx &c, u32 pc);
[[noreturn]] void ps2_unimpl(Ctx &c, u32 pc, u32 word);
[[noreturn]] void ps2_fatal(const char *what, const Ctx &c, u32 pc);
u32 ps2_mfc0(int reg);
u32 ps2_cfc2(const Ctx &c, int reg);
void ps2_ctc2(Ctx &c, int reg, u32 v);

// the program into memory; its entry, or 0 when it is not such a file
u32 ps2_load_elf(const u8 *file, size_t size);
// the picture's clock: 59.94 vertical blanks a second (HP2_VBLANKUS: another period in microseconds, for checking runs)
void ps2_start_vblank();
// the registers the program starts with
void ps2_reset(Ctx &c);

extern FILE *g_hle_log;             // where the runtime's notes go
