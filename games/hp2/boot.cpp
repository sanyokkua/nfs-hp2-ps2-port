// SPDX-License-Identifier: MIT
// The game's thread: the program from the player's disc into memory, then the program.
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "disc.h"
#include "hw.h"
#include "layouts_patch.h"
#include "memory_card.h"
#include "settings.h"
#include "ps2.h"
#include "setup_iso.h"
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
    const std::string sum = sha1_hex(file.data(), file.size());
    for (const KnownDisc &disc : kKnownDiscs)
        if (sum == disc.elf_sha1) return true;
    return false;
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
    // eight gamepad layouts instead of four, the new ones with the throttle and the brake on the triggers (layouts_patch.h)
    for (const auto &word : kLayoutsPatch) SW(word[0], word[1]);

#ifndef HP2_HOST_MAIN
    settings_load();
#endif
    memory_card::insert(card ? card : "saves", {"BASLUS-20362HP2", "BASLUS-20362HP2", "save.dat"});
    sound_start(settings.volume);
    if (!getenv("HP2_NOWINDOW")) window_start();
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
