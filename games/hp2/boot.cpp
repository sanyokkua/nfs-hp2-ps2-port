// SPDX-License-Identifier: MIT
// The game's thread: the program from the player's disc into memory, then the program.
#include <CommonCrypto/CommonDigest.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "disc.h"
#include "layouts.h"
#include "memory_card.h"
#include "settings.h"
#include "ps2.h"
#include "sound_out.h"
#include "workers.h"

void F_00100008(Ctx &c);

static std::vector<u8> read_file(const std::string &path)
{
    std::vector<u8> bytes;
    if (FILE *f = fopen(path.c_str(), "rb")) {
        fseek(f, 0, SEEK_END);
        bytes.resize((size_t)std::max(0L, ftell(f)));
        rewind(f);
        if (fread(bytes.data(), 1, bytes.size(), f) != bytes.size()) bytes.clear();
        fclose(f);
    }
    return bytes;
}

static bool known_program(const std::vector<u8> &file)
{
    static constexpr u8 SLUS_20362[CC_SHA1_DIGEST_LENGTH] = {0x63, 0x97, 0xd4, 0x42, 0x5d, 0x55, 0x05, 0x66, 0x78, 0xed,
                                                             0x5a, 0x40, 0x5c, 0xc8, 0x15, 0x42, 0xf7, 0xd4, 0xd2, 0xee};
    u8 sum[CC_SHA1_DIGEST_LENGTH];
    CC_SHA1(file.data(), (CC_LONG)file.size(), sum);
    return std::equal(std::begin(sum), std::end(sum), SLUS_20362);
}

static int stop(const char *why)
{
    fprintf(stderr, "%s\n", why);
    fflush(stderr);
    return 1;
}

#ifdef HP2_HOST_MAIN
int hp2_game_main()                 // the window has the process's first thread, and has read the settings (host_sdl.cpp)
#else
int main()
#endif
{
    const char *folder = getenv("HP2_DATA"), *card = getenv("HP2_MEMCARD");
    if (!folder) folder = ".";
    if (!disc::open(folder, "NFSHP2")) return stop("The game's data was not found. Install the game again from the disc image.");
    const std::vector<u8> program = read_file(std::string(folder) + "/data/SLUS_203.62");
    if (program.empty() || !known_program(program) || ps2_load_elf(program.data(), program.size()) != 0x100008)
        return stop("The game's program is missing or is not one this port knows. Install the game again from the disc image.");
    layouts_install();

#ifndef HP2_HOST_MAIN
    settings_load();
#endif
    memory_card::insert(card ? card : "saves", {"BASLUS-20362HP2", "BASLUS-20362HP2", "save.dat"});
    sound_start(settings.volume);
    thread_start("game", ThreadIs::on_time, true);
    std::thread([] {
        thread_start("float tables", ThreadIs::background, true);
        ee::last_unit_tables();
    }).detach();
    ps2_start_vblank();
    static Ctx c;
    ps2_reset(c);
    F_00100008(c);
    return stop("The game's program came to its end.");
}
