// SPDX-License-Identifier: MIT
// The game's disc: the files the installer took from it, at sectors of our own choosing (the game asks where a file is and counts from there).
#pragma once
#include <string>

#include "ps2.h"

namespace disc {

constexpr u32 SECTOR = 2048;
struct File { u32 sector, size; };

bool open(const std::string &root, const std::string &folder);     // root/folder and all in it; false: nothing is there
bool find(const std::string &name, File &file);                    // "cdrom0:\FOLDER\FILE.BIN;1"
bool read(u32 sector, u32 count, void *to);                        // from any thread
u32 read(const File &file, u32 from, u32 bytes, void *to);         // how many bytes there were

}   // namespace disc
