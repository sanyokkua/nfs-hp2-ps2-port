// SPDX-License-Identifier: MIT
// The console's side without the game: the memory card's requests, the disc, a DMA chain, the sound chip against a sum of its own.
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "disc.h"
#include "hardware.h"
#include "library.h"
#include "memory_card.h"
#include "../pads.h"
#include "spu2.h"

namespace fs = std::filesystem;

extern const FuncEntry g_functable[] = {{0, nullptr}};
extern const int g_functable_size = 0;

// what iop.cpp and the pads' host would give library.cpp
namespace iop {
int start_module(const std::string &, const std::vector<u8> &) { return 0; }
bool serves(u32) { return false; }
bool call(u32, u32, u32, u32, u32, u32) { return false; }
void copy_in(u32, u32, u32) {}
}
PadReport pad_report(int)
{
    PadReport r;
    r.buttons = 0xBFFF;
    return memset(r.pressures, 7, sizeof r.pressures), r;
}
void pad_motors(int, bool, int) {}

#define LIBRARY(name) void HLE_##name(Ctx &);
LIBRARY(sceMcOpen) LIBRARY(sceMcClose) LIBRARY(sceMcRead) LIBRARY(sceMcWrite) LIBRARY(sceMcGetInfo) LIBRARY(sceMcGetDir) LIBRARY(sceMcMkdir) LIBRARY(sceMcDelete)
LIBRARY(sceMcSync) LIBRARY(sceCdSearchFile) LIBRARY(sceCdReadChain) LIBRARY(scePadRead)

static int wrong;
#define SAME(a, b) do { const long long a_ = (long long)(a), b_ = (long long)(b); if (a_ != b_) wrong++, printf("line %d: %s is %lld, not %lld\n", __LINE__, #a, a_, b_); } while (0)

static s32 ask(void (*f)(Ctx &), std::initializer_list<u32> arguments)
{
    static Ctx c;
    int n = 4;
    for (const u32 a : arguments) c.r[n++].d[0] = sx32(a);
    f(c);
    return (s32)c.r[2].w[0];
}
constexpr u32 TEXT = 0x1000, OUT = 0x2000, DATA = 0x10000;
static u32 text(const char *s) { return copy_to_guest(TEXT, s, (u32)strlen(s) + 1), TEXT; }
static s32 card(int command, void (*f)(Ctx &), std::initializer_list<u32> arguments)
{
    SAME(ask(f, arguments), 0);
    SAME(ask(HLE_sceMcSync, {1, OUT, OUT + 4}), 0);
    SAME(ask(HLE_sceMcSync, {1, OUT, OUT + 4}), 1);
    SAME(ask(HLE_sceMcSync, {1, OUT, OUT + 4}), -1);
    SAME(LW(OUT), command);
    return (s32)LW(OUT + 4);
}
static std::vector<char> bytes_of(const fs::path &p)
{
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

static void test_card(const fs::path &folder)
{
    const char *save = "/GAME/GAME";
    memory_card::insert(folder.string(), {"GAME", "GAME", "save.dat"});
    SAME(card(1, HLE_sceMcGetInfo, {0, 0, OUT + 16, OUT + 20, OUT + 24}), 0);
    SAME(LW(OUT + 16), 2);
    SAME(LW(OUT + 20), 8000);
    SAME(LW(OUT + 24), 1);
    SAME(card(1, HLE_sceMcGetInfo, {1, 0, 0, 0, 0}), -11);
    SAME(card(2, HLE_sceMcOpen, {0, 0, text(save), 1}), -4);
    SAME(card(3, HLE_sceMcClose, {0xAAAAAAAA}), -4);
    SAME(card(11, HLE_sceMcMkdir, {0, 0, text("/GAME")}), -4);
    SAME(card(2, HLE_sceMcOpen, {0, 0, text("GAME"), 1}), 0);       // a game opens the directory to see that it is there
    SAME(card(5, HLE_sceMcRead, {0, DATA, 4}), -5);
    SAME(card(3, HLE_sceMcClose, {0}), 0);
    SAME(card(2, HLE_sceMcOpen, {0, 0, text("/GAME"), 3}), -5);
    SAME(fs::exists(folder / "save.dat"), false);

    constexpr u32 SIZE = 0x114E0;
    for (u32 i = 0; i < SIZE; i++) SB(DATA + i, (u8)(i * 7 + (i >> 8)));
    SAME(card(2, HLE_sceMcOpen, {0, 0, text(save), 0x203}), 0);
    SAME(card(6, HLE_sceMcWrite, {0, DATA, 5000}), 5000);
    SAME(bytes_of(folder / "save.dat").size(), 0);                  // the old one stays until the new one is whole
    SAME(card(6, HLE_sceMcWrite, {0, DATA + 5000, SIZE - 5000}), SIZE - 5000);
    SAME(card(3, HLE_sceMcClose, {0}), 0);
    const std::vector<char> file = bytes_of(folder / "save.dat");
    SAME(file.size(), SIZE);
    SAME(memcmp(file.data(), g_ram + DATA, SIZE), 0);
    SAME(std::distance(fs::directory_iterator(folder), {}), 1);

    SAME(card(2, HLE_sceMcOpen, {0, 0, text("/GAME/icon.sys"), 0x203}), 0);
    SAME(card(6, HLE_sceMcWrite, {0, DATA, 964}), 964);
    SAME(card(3, HLE_sceMcClose, {0}), 0);
    SAME(std::distance(fs::directory_iterator(folder), {}), 1);     // an icon is not kept

    SAME(card(2, HLE_sceMcOpen, {0, 0, text(save), 1}), 0);
    SAME(card(6, HLE_sceMcWrite, {0, DATA, 4}), -5);
    SAME(card(5, HLE_sceMcRead, {0, DATA + 0x20000, SIZE + 100}), SIZE);
    SAME(memcmp(g_ram + DATA + 0x20000, g_ram + DATA, SIZE), 0);
    SAME(card(3, HLE_sceMcClose, {0}), 0);
    SAME(card(1, HLE_sceMcGetInfo, {0, 0, 0, OUT + 20, 0}), 0);
    SAME(LW(OUT + 20), 8000 - 70);

    SAME(card(13, HLE_sceMcGetDir, {0, 0, text("/GAME/*"), 0, 2, DATA}), 2);
    SAME(card(13, HLE_sceMcGetDir, {0, 0, text("/GAME/*"), 1, 2, DATA}), 1);
    SAME(LW(DATA + 16), SIZE);
    SAME(LH(DATA + 20), 0x8497);
    SAME(guest_text(DATA + 32) == "GAME", true);
    SAME(card(15, HLE_sceMcDelete, {0, 0, text("/GAME")}), -6);
    SAME(card(15, HLE_sceMcDelete, {0, 0, text(save)}), 0);
    SAME(fs::exists(folder / "save.dat"), false);
}

static void test_disc(const fs::path &root)
{
    fs::create_directories(root / "GAME" / "SUB");
    std::ofstream(root / "GAME" / "a.bin") << std::string(3000, 'a');
    std::ofstream(root / "GAME" / "SUB" / "B.BIN") << std::string(2048, 'b');
    SAME(disc::open(root.string(), "NONE"), false);
    SAME(disc::open(root.string(), "GAME"), true);
    SAME(ask(HLE_sceCdSearchFile, {OUT, text("cdrom0:\\GAME\\NO.BIN;1")}), 0);
    SAME(ask(HLE_sceCdSearchFile, {OUT, text("cdrom0:\\GAME\\A.BIN;1")}), 1);
    SAME(LW(OUT + 4), 3000);
    disc::File b;
    SAME(disc::find("\\game/sub/b.bin", b), true);
    memset(g_ram + DATA, 1, 0x4000);
    const u32 chain[] = {LW(OUT), 2, DATA, b.sector, 1, DATA + 0x1000, ~0u, ~0u, ~0u};
    copy_to_guest(OUT, chain, sizeof chain);
    SAME(ask(HLE_sceCdReadChain, {OUT}), 1);
    SAME(LB(DATA + 2999), 'a');
    SAME(LB(DATA + 3000), 0);
    SAME(LB(DATA + 0x1000), 'b');
    SAME(LB(DATA + 0x1800), 1);
    SAME(disc::read(b.sector, 2, g_ram + DATA), false);             // past the last file
}

static void test_dma()
{
    // a chain for the VIF1: a MARK in the tag, data by reference, and an interrupt at the end
    const u32 reference = DATA + 0x100, list[] = {0x30000001, reference, 0x07000123, 0, 0x70000000, 0, 0, 0x80000000 | 0x07000456};
    const u32 data[] = {0x50000000 | 1, 0, 0, 0};                   // DIRECT, one quadword: the rest of these and the first of what follows
    copy_to_guest(DATA, list, sizeof list);
    copy_to_guest(reference, data, sizeof data);
    u64 v = 0;
    hardware_store(0x10009030, DATA);
    hardware_store(0x10009000, 0x145);
    SAME(hardware_load(0x10009000, v), true);
    SAME(v & 0x100, 0);
    hardware_load(0x1000E010, v);
    SAME(v & 2, 2);
    hardware_store(0x1000E010, 2);
    hardware_load(0x1000E010, v);
    SAME(v & 2, 0);
    hardware_load(0x10003C30, v);
    SAME(v, 0x456);
    hardware_load(0x10003C00, v);
    SAME(v & 1 << 11, 1 << 11);
    SAME(hardware_load(0x10001810, v), false);

    memset(g_ram + DATA, 0x5A, 64);                                 // to the scratchpad and back
    hardware_store(0x1000D410, DATA), hardware_store(0x1000D420, 4), hardware_store(0x1000D480, 0x3FE0), hardware_store(0x1000D400, 0x100);
    SAME(g_spr[0x3FFF], 0x5A);
    SAME(g_spr[0x1F], 0x5A);                                        // it goes round
    SAME(g_spr[0x20], 0);
}

static void test_pad()
{
    SAME(ask(HLE_scePadRead, {0, 0, DATA}), 32);
    SAME(LW(DATA), 0xBFFF7900);
    SAME(LW(DATA + 4), 0x80808080);
    SAME(LB(DATA + 19), 7);
    SAME(LB(DATA + 20), 0);
}

static void test_sound()
{
    using namespace spu2;
    reset();
    std::vector<u8> sample(16 * 64);
    for (size_t i = 0; i < sample.size(); i++) sample[i] = i % 16 == 0 ? (u8)(0x20 + i / 16 % 9) : i % 16 == 1 ? (i / 16 == 0 ? 4 : i / 16 == 63 ? 3 : 0) : (u8)(i * 37);
    spu2::write(0x5000, sample.data(), (u32)sample.size());
    set_effect(1, {3, {0x3000, 0x2000}, 0, 0, true});
    set_attribute(1, EFFECT_ON, 1);
    for (int core = 0; core < 2; core++)
        for (int voice = 0; voice < 3; voice++) {
            set(entry(SSA, core, voice), 0x5000);
            set(entry(PITCH, core, voice), 0x700u + 0x300u * (u32)voice);
            set(entry(VOLL, core, voice), 0x1800), set(entry(VOLR, core, voice), voice == 2 ? 0x8020 : 0x2000);
            set(entry(ADSR1, core, voice), 0x20FF), set(entry(ADSR2, core, voice), 0x9FC8);
        }
    set(entry(VMIXEL, 1), 7), set(entry(VMIXER, 1), 7), set(entry(PMON, 0), 2), set(entry(NON, 1), 2), set_attribute(1, NOISE_CLOCK, 0x2C);
    set(entry(KON, 0), 7), set(entry(KON, 1), 7);
    u32 sum = 0x811C9DC5;
    for (int part = 0; part < 100; part++) {
        s16 out[2 * 333];
        render(out, 333);
        if (part == 60) set(entry(KOFF, 0), 5);
        for (const s16 s : out) sum = (sum ^ (u16)s) * 0x01000193;
    }
    SAME(sum, 0xefa8f7c6);                      // as the version proved sample by sample against two recorded races (P3a-sound-chip.md)
    SAME(get(entry(ENDX, 0)) != 0, true);
}

int main()
{
    ee::host_mode();
    const fs::path folder = fs::temp_directory_path() / ("library_test." + std::to_string(getpid()));
    test_card(folder / "card");
    test_disc(folder / "disc");
    test_dma();
    test_pad();
    test_sound();
    fs::remove_all(folder);
    puts(wrong ? "WRONG" : "all good");
    return wrong != 0;
}
