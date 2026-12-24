// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2.
#include "player_paths.h"
#include "tests/test.h"

#include <cstdlib>
#include <fstream>
#include <unistd.h>

int main()
{
    char tmpl[] = "/tmp/hp2_paths_test_XXXXXX";
    if (!mkdtemp(tmpl)) return 2;
    const std::string top = tmpl;
    PlayerPaths p = player_paths(top);          // no paths.ini: beside it, as 0.2.0 had it
    CHECK(p.game == top + "/game" && p.saves == top + "/saves" && p.logs == top + "/logs");
    CHECK(player_paths(top + "/").game == top + "/game");
    std::ofstream(top + "/paths.ini") << "app=/Applications/X.app\r\ngame=/Volumes/My Games/hp2=1\r\nsaves=relative/x\nlogs=\n";
    p = player_paths(top);
    CHECK(p.game == "/Volumes/My Games/hp2=1");  // spaces, an equals sign and a CR
    CHECK(p.saves == top + "/saves");            // not absolute
    CHECK(p.logs == top + "/logs");              // empty
    remove((top + "/paths.ini").c_str());
    rmdir(top.c_str());
    return TEST_RESULT();
}
