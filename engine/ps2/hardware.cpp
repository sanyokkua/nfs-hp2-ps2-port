// SPDX-License-Identifier: MIT
// A transfer is over as soon as it is started. What goes to the VIF1 is only read for its interrupts and its MARK, by which the game knows
// how far its picture is; the renderer has taken the picture itself from the game's lists before.
#include "hardware.h"

#include <algorithm>
#include <atomic>

namespace {

// ---- VIF1 -----------------------------------------------------------------------------------------------------------------------

struct Vif {
    enum : u32 { STATUS = 0x10003C00, RESET = 0x10003C10, MARK = 0x10003C30, CYCLE = 0x10003C40, CODE = 0x10003C80, END = 0x10003E00 };
    static constexpr u32 INTERRUPTED = 1 << 11;
    u32 status = 0, mark = 0, cycle = 0x0101, code = 0;
    u32 data = 0;                               // words of the code's data still to come

    static u32 data_words(u32 code, u32 cycle)
    {
        const u32 command = code >> 24 & 0x7F, count = (code >> 16 & 0xFF) ?: 256, immediate = code & 0xFFFF;
        switch (command) {
        case 0x20: return 1;
        case 0x30: case 0x31: return 4;
        case 0x4A: return count * 2;
        case 0x50: case 0x51: return (immediate ?: 0x10000) * 4;
        }
        if (command < 0x60) return 0;
        const u32 parts = (command >> 2 & 3) + 1, size = command & 3, bits = size == 3 ? 16 : (32 >> size) * parts;
        const u32 step = cycle & 0xFF, written = cycle >> 8;
        const u32 vectors = written && written < step ? count / written * written : count;
        return (vectors * bits + 31) / 32;
    }

    void done()
    {
        if (!(code >> 31)) return;
        status |= INTERRUPTED;
        raise_intc(INTC_VIF1);
    }

    void take(const u32 *words, size_t count)
    {
        for (size_t i = 0; i < count;) {
            if (data) {
                const u32 n = (u32)std::min<size_t>(data, count - i);
                i += n;
                data -= n;
            } else {
                code = words[i++];
                const u32 command = code >> 24 & 0x7F;
                if (command == 0x01) cycle = code & 0xFFFF;
                if (command == 0x07) mark = code & 0xFFFF;
                data = data_words(code, cycle);
            }
            if (!data) done();
        }
    }
} vif;

// ---- DMA ------------------------------------------------------------------------------------------------------------------------

enum { VIF0, VIF1, GIF, FROM_IPU, TO_IPU, SIF0, SIF1, SIF2, FROM_PAD, TO_PAD, CHANNELS };
const u32 channel_at[CHANNELS] = {0x10008000, 0x10009000, 0x1000A000, 0x1000B000, 0x1000B400, 0x1000C000, 0x1000C400, 0x1000C800, 0x1000D000, 0x1000D400};

struct Channel {
    u32 control, address, count, tag, saved[2], pad;

    u32 *reg(u32 offset)
    {
        switch (offset) {
        case 0x00: return &control;
        case 0x10: return &address;
        case 0x20: return &count;
        case 0x30: return &tag;
        case 0x40: case 0x50: return &saved[(offset - 0x40) / 0x10];
        case 0x80: return &pad;
        }
        return nullptr;
    }
} channels[CHANNELS];
enum : u32 { TAG_TO_VIF = 1 << 6, STOP_AT_INTERRUPT = 1 << 7, STARTED = 1 << 8 };

std::atomic<u32> finished;                      // D_STAT: the channels that are, and above them those that interrupt
u32 plain_registers[7];                         // the controller's others only keep what is written
u32 enabled = 0x1201;

const u8 *source(u32 a)
{
    if (a >> 31) return g_spr + (a & (SCRATCHPAD_SIZE - 16));
    const u32 place = a & (BLOCK_SIZE - 16);
    return g_ram + (place - EXT_BASE < g_ext_size ? place : place & (MAIN_SIZE - 16));
}

void send(int n, u32 from, u32 quads)
{
    if (!quads) return;
    if (n == VIF1) {
        vif.take((const u32 *)source(from), quads * 4);
    } else if (n == TO_PAD) {
        u32 &pad = channels[n].pad;
        for (u32 i = 0; i < quads; i++, pad = (pad + 16) & (SCRATCHPAD_SIZE - 16)) memcpy(g_spr + pad, source(from + i * 16), 16);
    }
}

void run_chain(int n)
{
    enum { REFE, CNT, NEXT, REF, REFS, CALL, RET, END };
    Channel &c = channels[n];
    u32 returns[2];
    int depth = 0;
    for (int tags = 0; tags < 1 << 20; tags++) {
        u32 tag[4];
        memcpy(tag, source(c.tag), 16);
        const u32 quads = tag[0] & 0xFFFF, kind = tag[0] >> 28 & 7, address = tag[1], behind = c.tag + 16, after = behind + quads * 16;
        c.control = (c.control & 0xFFFF) | (tag[0] & 0xFFFF0000);
        if (n == VIF1 && c.control & TAG_TO_VIF) vif.take(tag + 2, 2);
        send(n, kind == REFE || kind == REF || kind == REFS ? address : behind, quads);
        bool last = kind == REFE || kind == END;
        switch (kind) {
        case CNT: c.tag = after; break;
        case NEXT: c.tag = address; break;
        case REF: case REFS: c.tag = behind; break;
        case CALL:
            if (depth < 2) returns[depth++] = after;
            c.tag = address;
            break;
        case RET:
            if (depth) c.tag = returns[--depth];
            else last = true;
            break;
        }
        if (last || (tag[0] >> 31 && c.control & STOP_AT_INTERRUPT)) return;
    }
}

void start(int n)
{
    Channel &c = channels[n];
    if (n == FROM_PAD) {
        for (u32 i = 0; i < c.count; i++) SQ(c.address + i * 16, LQ(SCRATCHPAD | ((c.pad + i * 16) & (SCRATCHPAD_SIZE - 16))));
    } else {
        send(n, c.address, c.count);
    }
    c.address += c.count * 16;
    c.count = 0;
    if (n != FROM_PAD && (c.control >> 2 & 3) == 1) run_chain(n);
    c.control &= ~(u32)STARTED;
    const u32 before = finished.fetch_or(1u << n);
    if (before >> (16 + n) & 1) raise_dmac(n);
}

u32 *channel_register(u32 a, int &n)
{
    for (n = 0; n < CHANNELS; n++)
        if (a - channel_at[n] < 0x100) return channels[n].reg(a & 0xFF);
    return nullptr;
}

// ---- GS -------------------------------------------------------------------------------------------------------------------------

enum : u32 { GS = 0x12000000, GS_END = 0x12002000, GS_STATUS = 0x12001000, GS_MASK = 0x12001010, GIF_START = 0x10003000, GIF_END = 0x10003800, GIF_FIFO = 0x10006000 };
std::atomic<u32> gs_events;
u32 gs_mask = 0xFF00;
std::atomic<bool> odd_field;

enum : u32 { D_STAT = 0x1000E010, D_FIRST = 0x1000E000, D_LAST = 0x1000E060, D_ENABLE_READ = 0x1000F520, D_ENABLE_WRITE = 0x1000F590 };

}   // namespace

bool hardware_load(u32 a, u64 &v)
{
    int n;
    if (const u32 *reg = channel_register(a, n)) v = *reg;
    else if (a == D_STAT) v = finished;
    else if (a >= D_FIRST && a <= D_LAST) v = plain_registers[(a - D_FIRST) / 16];
    else if (a == D_ENABLE_READ) v = enabled;
    else if (a == Vif::STATUS) v = vif.status;
    else if (a == Vif::MARK) v = vif.mark;
    else if (a == Vif::CYCLE) v = vif.cycle;
    else if (a == Vif::CODE) v = vif.code;
    else if (a == GS_STATUS) v = gs_events | 2 /* FINISH: nothing is ever left to do */ | (u32)odd_field << 13 | 0x551B0000;
    else if (a == GS_MASK) v = gs_mask;
    else if ((a >= GS && a < GS_END) || (a >= GIF_START && a < GIF_END) || (a >= Vif::STATUS && a < Vif::END)) v = 0;
    else return false;
    return true;
}

bool hardware_store(u32 a, u64 wide)
{
    const u32 v = (u32)wide;
    int n;
    if (u32 *reg = channel_register(a, n)) {
        *reg = reg == &channels[n].count ? v & 0xFFFF : reg == &channels[n].pad ? v & (SCRATCHPAD_SIZE - 16) : v;
        if (reg == &channels[n].control && v & STARTED) start(n);
    } else if (a == D_STAT) {
        for (u32 old = finished; !finished.compare_exchange_weak(old, (old & ~(v & 0xFFFF)) ^ (v & 0xFFFF0000));) {}
    } else if (a >= D_FIRST && a <= D_LAST) {
        plain_registers[(a - D_FIRST) / 16] = v;
    } else if (a == D_ENABLE_WRITE) {
        enabled = v;
    } else if (a == Vif::RESET) {
        if (v & 8) vif.status &= ~Vif::INTERRUPTED;
        if (v & 1) vif.data = 0;
    } else if (a == Vif::MARK) {
        vif.mark = v;
    } else if (a == GS_STATUS) {
        gs_events &= ~(v & 0x1F);
    } else if (a == GS_MASK) {
        gs_mask = v;
    } else {
        return (a >= GS && a < GS_END) || (a >= GIF_START && a < GIF_END) || (a >= Vif::STATUS && a < Vif::END) || a == GIF_FIFO;
    }
    return true;
}

bool hardware_store_quad(u32 a, u128 v)
{
    if (a == 0x10005000) vif.take((const u32 *)&v, 4);
    return a == 0x10005000 || a == GIF_FIFO;
}

void hardware_vblank()
{
    odd_field = !odd_field;
    gs_events |= 8;
}
