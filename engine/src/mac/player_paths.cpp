// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2.
#include "player_paths.h"

#include <fstream>

PlayerPaths player_paths(const std::string &top)
{
    const std::string base = !top.empty() && top.back() == '/' ? top : top + "/";
    PlayerPaths p = {base + "game", base + "saves", base + "logs"};
    std::ifstream f(base + "paths.ini");
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq + 1 >= line.size() || line[eq + 1] != '/') continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "game") p.game = value;
        else if (key == "saves") p.saves = value;
        else if (key == "logs") p.logs = value;
    }
    return p;
}
