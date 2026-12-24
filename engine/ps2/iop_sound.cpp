// SPDX-License-Identifier: MIT
// The sound library the driver calls (libsd), on the sound chip. HP2_SPULOG=1 writes down what the driver sets.
#include <cstdlib>
#include <utility>

#include "iop.h"
#include "spu2.h"

namespace iop {
namespace {

const bool logs = getenv("HP2_SPULOG") != nullptr;

void set(u32 entry, u32 value)
{
    if (logs) fprintf(g_hle_log, "spu2: %04x = %x\n", entry, value);
    spu2::set(entry & 0xFFFF, value);
}

u32 set_register(Registers &c)
{
    set(c.r[4], c.r[5]);
    return 0;
}
u32 get_register(Registers &c) { return spu2::get(c.r[4] & 0xFFFF); }

u32 attributes[2][8];                           // as last set, by core

struct Channel { u32 handler, argument; } channels[2];

// {function, entry, value} by the list, the values read to `answers`
u32 batch(Registers &c)
{
    const u32 list = c.r[4], answers = c.r[5], count = c.r[6];
    for (u32 i = 0; i < count; i++) {
        const u32 item = list + 8 * i, function = lh(item), entry = lh(item + 2);
        u32 answer = 0;
        if (function >= 0x01 && function <= 0x03) set(entry, lw(item + 4));
        else if (function >= 0x11 && function <= 0x13) answer = spu2::get(entry);
        if (answers) sw(answers + 4 * i, answer);
    }
    return count;
}

u32 transfer(Registers &c)
{
    const u32 channel = c.r[4] & 1, size = argument(c, 4);
    if (u8 *p = at(c.r[6]); p && (size_t)(p - g_memory) + size <= MEMORY) {
        const u32 mode = c.r[5] & 3;
        if (mode == 0) spu2::write(c.r[7], p, size);
        else if (mode == 1) spu2::read(c.r[7], p, size);
    }
    raise(channels[channel].handler, channel, channels[channel].argument);
    return size;
}

u32 set_effect(Registers &c)
{
    const u32 p = c.r[5], mode = lw(p + 4);
    if ((mode & 0xFF) > 9) return (u32)-1;
    spu2::set_effect((int)c.r[4], {(int)(mode & 0xFF), {(s16)lh(p + 8), (s16)lh(p + 10)}, (int)lw(p + 12), (int)lw(p + 16), (mode & 0x100) != 0});
    return 0;
}

}   // namespace

void add_sound_services()
{
    add_service("sceSdInit", [](Registers &) {
        spu2::reset();
        return 0u;
    });
    for (const char *name : {"sceSdSetParam", "sceSdSetSwitch", "sceSdSetAddr"}) add_service(name, set_register);
    for (const char *name : {"sceSdGetParam", "sceSdGetSwitch", "sceSdGetAddr"}) add_service(name, get_register);
    add_service("sceSdProcBatch", batch);
    add_service("sceSdSetCoreAttr", [](Registers &c) {
        attributes[c.r[4] & 1][c.r[4] >> 1 & 7] = c.r[5];
        spu2::set_attribute((int)(c.r[4] & 1), c.r[4] & 0xE, c.r[5]);
        return 0u;
    });
    add_service("sceSdGetCoreAttr", [](Registers &c) { return attributes[c.r[4] & 1][c.r[4] >> 1 & 7]; });
    add_service("sceSdVoiceTrans", transfer);
    add_service("sceSdVoiceTransStatus", [](Registers &) { return 1u; });
    add_service("sceSdBlockTrans", [](Registers &) { return 0u; });             // plain samples: the game has none
    add_service("sceSdBlockTransStatus", [](Registers &) { return 0u; });
    add_service("sceSdSetEffectAttr", set_effect);
    add_service("sceSdClearEffectWorkArea", [](Registers &c) {
        spu2::clear_effect((int)c.r[4]);
        return 0u;
    });
    add_service("sceSdSetTransIntrHandler", [](Registers &c) {
        Channel &channel = channels[c.r[4] & 1];
        channel.argument = c.r[6];
        return std::exchange(channel.handler, c.r[5]);
    });
}

}   // namespace iop
