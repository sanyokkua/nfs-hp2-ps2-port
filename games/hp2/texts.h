// SPDX-License-Identifier: MIT
// The game's six languages, and the port's few words in each.
#pragma once
#include <string>
#include <vector>

#include "ps2.h"

struct Language {
    const char *key;                        // hp2.ini's
    const char *name;                       // UTF-8
};
// in the game's order
inline const Language LANGUAGES[6] = {{"ENGLISH", "English"}, {"FRENCH", "Français"}, {"GERMAN", "Deutsch"},
                               {"ITALIAN", "Italiano"}, {"SPANISH", "Español"}, {"SWEDISH", "Svenska"}};

enum Text { EXIT, CANCEL, CLOSE_THE_GAME, LEAVE_THE_GAME, PRESS_ENTER, PRESS_START, TYPE_THE_NAME, NAME_IS_SET, NAME_STAYS, SAVE_PROBLEM, SAVED, TEXT_COUNT };
std::string text(Text which);               // in the game's language and letters (Latin-1)

int language_now();
void language_choose(int language);         // on the game's thread, in the menus: at once, and kept in hp2.ini
void language_start();                      // the menus are up: the game to hp2.ini's language, once
void title_text(Text which);                // the title's line: which button to press
