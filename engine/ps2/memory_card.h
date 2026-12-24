// SPDX-License-Identifier: MIT
// The memory card in the first port: one directory of the game's with one save, kept as a plain file in a folder of the player's.
#pragma once
#include <string>

namespace memory_card {

struct Save {
    std::string directory, name;                // on the card
    std::string file;                           // in the folder
};
void insert(const std::string &folder, const Save &save);          // also another folder in place of the first
const std::string &folder();                                        // empty: no card

}   // namespace memory_card
