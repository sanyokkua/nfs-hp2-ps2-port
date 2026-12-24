// SPDX-License-Identifier: MIT
// The console's libraries as the game calls them: the I/O processor's side, the disc, files, the pads. (The memory card: memory_card.cpp.)
#include "library.h"

#include <ctime>
#include <map>
#include <set>
#include <vector>

#include "disc.h"
#include "iop.h"

#define NOTE(...) fprintf(g_hle_log, __VA_ARGS__)

// ---- the I/O processor ----------------------------------------------------------------------------------------------------------

ANSWERS(sceSifExitCmd, 0)
ANSWERS(sceSifAddCmdHandler, 0)
ANSWERS(sceSifSendCmd, 1)
ANSWERS(sceSifInitRpc, 0)
ANSWERS(sceSifCheckStatRpc, 0)                  // no call is under way
ANSWERS(sceSifDmaStat, -1)                      // nor a transfer
ANSWERS(sceSifSyncIop, 1)
ANSWERS(sceSifRebootIop, 1)

void HLE_sceSifSetDma(Ctx &c)                   // ({from, to, size, mode} *, count)
{
    for (u32 i = 0; i < argument(c, 1); i++) {
        const u32 d = argument(c, 0) + 16 * i;
        iop::copy_in(LW(d + 4), LW(d), LW(d + 8));
    }
    answer(c, 1);
}

// The sound driver runs; the others' work is done here, at their libraries, so they only have to seem loaded.
void HLE_sceSifLoadModule(Ctx &c)
{
    static int modules;
    const std::string name = guest_text(argument(c, 0));
    disc::File file;
    if (name.find("STREAM.IRX") != std::string::npos && disc::find(name, file)) {
        std::vector<u8> bytes(file.size);
        disc::read(file, 0, file.size, bytes.data());
        const int result = iop::start_module(name, bytes);
        NOTE("%s: started, %d\n", name.c_str(), result);
    }
    answer(c, ++modules);
}

static std::map<u32, u32> bound;                // the game's client data -> the server's number

void HLE_sceSifBindRpc(Ctx &c)                  // (client, server, mode)
{
    constexpr u32 SERVER = 36, SOUND = 0x12345;
    const u32 client = argument(c, 0), server = argument(c, 1);
    bound[client] = server;
    SW(client + SERVER, server != SOUND || iop::serves(server));    // the game asks again until it is there
    answer(c, 0);
}

void HLE_sceSifCallRpc(Ctx &c)                  // (client, function, mode, send, size, receive, size, then, argument)
{
    const u32 server = bound[argument(c, 0)], function = argument(c, 1), receive = argument(c, 5), size = argument(c, 6), then = argument(c, 7);
    const u32 then_argument = LW(c.r[29].w[0]);
    if (!iop::call(server, function, argument(c, 3), argument(c, 4), receive, size)) {
        static std::set<u64> said;
        if (said.insert((u64)server << 32 | function).second) NOTE("server %08x, function %u: answered with zeros\n", server, function);
        if (receive) copy_to_guest(receive, std::vector<u8>(size).data(), size);
    }
    if (then) {
        const Ctx before = c;
        c.r[4].d[0] = sx32(then_argument);
        c.r[29].d[0] = sx32(c.r[29].w[0] - 0x100);
        ps2_call(c, then);
        c = before;
    }
    answer(c, 0);
}

// ---- the disc -------------------------------------------------------------------------------------------------------------------

static bool disc_failed;
constexpr int DISC_READ_ERROR = 0x32, GAME_DISC = 0x14;

ANSWERS(sceCdInit, 1)
ANSWERS(sceCdMmode, 1)
ANSWERS(sceCdSync, 0)
ANSWERS(sceCdSyncS, 0)
ANSWERS(sceCdGetDiskType, GAME_DISC)
ANSWERS(sceCdGetError, disc_failed ? DISC_READ_ERROR : 0)
ANSWERS(sceScfGetLocalTimefromRTC, 0)           // the Mac's clock is the local time already

static bool read_sectors(u32 sector, u32 count, u32 to)
{
    std::vector<u8> bytes((size_t)count * disc::SECTOR);
    const bool ok = disc::read(sector, count, bytes.data());
    copy_to_guest(to, bytes.data(), (u32)bytes.size());
    return ok;
}

void HLE_sceCdRead(Ctx &c)                      // (sector, count, to, mode)
{
    disc_failed = !read_sectors(argument(c, 0), argument(c, 1), argument(c, 2));
    answer(c, !disc_failed);
}

void HLE_sceCdReadChain(Ctx &c)                 // ({sector, count, to} *, mode)
{
    disc_failed = false;
    for (u32 item = argument(c, 0); LW(item) != ~0u && LW(item + 4) != ~0u; item += 12)
        disc_failed |= !read_sectors(LW(item), LW(item + 4), LW(item + 8));
    answer(c, !disc_failed);
}

void HLE_sceCdSearchFile(Ctx &c)                // ({sector, size, ...} *, name)
{
    const std::string name = guest_text(argument(c, 1));
    disc::File file;
    const bool there = disc::find(name, file);
    if (there) {
        SW(argument(c, 0), file.sector);
        SW(argument(c, 0) + 4, file.size);
    } else {
        NOTE("disc: there is no %s\n", name.c_str());
    }
    answer(c, there);
}

void HLE_sceCdReadClock(Ctx &c)
{
    const time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    const int fields[8] = {0, t.tm_sec, t.tm_min, t.tm_hour, 0, t.tm_mday, t.tm_mon + 1, t.tm_year % 100};
    for (u32 i = 0; i < 8; i++) SB(argument(c, 0) + i, (u8)(fields[i] / 10 * 16 + fields[i] % 10));
    answer(c, 1);
}

// ---- files, all of them on the disc ---------------------------------------------------------------------------------------------

struct OpenFile {
    disc::File file;
    u32 at;
};
static std::map<u32, OpenFile> open_files;
constexpr int NO_SUCH_FILE = -2, NOT_OPEN = -9;

ANSWERS(sceFsInit, 0)
ANSWERS(sceFsReset, 0)
ANSWERS(sceWrite, argument(c, 2))
ANSWERS(sceIoctl, 0)

void HLE_sceOpen(Ctx &c)                        // (name, flags)
{
    static u32 last = 2;
    const std::string name = guest_text(argument(c, 0));
    disc::File file;
    if (!disc::find(name, file)) {
        NOTE("disc: there is no %s\n", name.c_str());
        return answer(c, NO_SUCH_FILE);
    }
    open_files[++last] = {file, 0};
    answer(c, last);
}

void HLE_sceClose(Ctx &c)
{
    open_files.erase(argument(c, 0));
    answer(c, 0);
}

void HLE_sceRead(Ctx &c)                        // (file, to, size)
{
    const auto f = open_files.find(argument(c, 0));
    if (f == open_files.end()) return answer(c, NOT_OPEN);
    std::vector<u8> bytes(argument(c, 2));
    const u32 got = disc::read(f->second.file, f->second.at, (u32)bytes.size(), bytes.data());
    copy_to_guest(argument(c, 1), bytes.data(), got);
    f->second.at += got;
    answer(c, got);
}

void HLE_sceLseek(Ctx &c)                       // (file, offset, from the start, here, the end)
{
    const auto f = open_files.find(argument(c, 0));
    if (f == open_files.end()) return answer(c, NOT_OPEN);
    const u32 from[3] = {0, f->second.at, f->second.file.size};
    f->second.at = from[argument(c, 2) % 3] + argument(c, 1);
    answer(c, f->second.at);
}

// ---- the pads: two DualShock 2, always there (the keyboard plays for a missing one) ---------------------------------------------

u16 window_pad(u8 sticks[4], u8 pressure[12]);  // buttons, 0: down
u16 window_pad2(u8 sticks[4], u8 pressure[12]);
void window_rumble_port(int port, int small, int large);

constexpr int READY = 6, DIGITAL = 4, ANALOG = 7;

ANSWERS(scePadInit, 1)
ANSWERS(scePadPortOpen, argument(c, 0) < 2)
ANSWERS(scePadGetState, argument(c, 0) < 2 ? READY : 0)
ANSWERS(scePadGetReqState, 0)
ANSWERS(scePadSetMainMode, 1)
ANSWERS(scePadInfoAct, argument(c, 3) == ~0u ? 2 : 1)      // two motors
ANSWERS(scePadSetActAlign, 1)
ANSWERS(scePadInfoPressMode, 1)
ANSWERS(scePadEnterPressMode, 1)
ANSWERS(scePadSetButtonInfo, 1)
ANSWERS(scePadGetButtonMask, 0xFFFF)

void HLE_scePadInfoMode(Ctx &c)                 // (port, slot, what, index)
{
    enum { NOW = 1, NOW_EXTENDED, NOW_INDEX, TABLE };
    const u32 what = argument(c, 2), index = argument(c, 3);
    answer(c, what == NOW ? ANALOG : what == NOW_EXTENDED || what == NOW_INDEX ? 1 : what != TABLE ? 0 : index == ~0u ? 2 : index ? ANALOG : DIGITAL);
}

void HLE_scePadRead(Ctx &c)                     // (port, slot, to)
{
    const u32 port = argument(c, 0);
    if (port > 1) return answer(c, 0);
    struct {
        u8 status = 0, kind = ANALOG << 4 | 9;
        u16 buttons = 0xFFFF;
        u8 sticks[4], pressures[12], none[12] = {};
    } pad;
    static_assert(sizeof pad == 32);
    pad.buttons = (port ? window_pad2 : window_pad)(pad.sticks, pad.pressures);
    copy_to_guest(argument(c, 2), &pad, sizeof pad);
    answer(c, sizeof pad);
}

void HLE_scePadSetActDirect(Ctx &c)             // (port, slot, {small, large, ...})
{
    if (argument(c, 0) < 2) window_rumble_port((int)argument(c, 0), LB(argument(c, 2)), LB(argument(c, 2) + 1));
    answer(c, 1);
}
