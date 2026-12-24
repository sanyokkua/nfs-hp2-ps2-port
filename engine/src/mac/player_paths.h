// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2.
// Where the player's files are: paths.ini in the player's folder (the installer writes it) says it, else they are beside it.
#pragma once
#include <string>

struct PlayerPaths { std::string game, saves, logs; };
// top: the player's folder. A line that is missing, empty or no absolute path leaves <top>/game, <top>/saves, <top>/logs.
PlayerPaths player_paths(const std::string &top);
