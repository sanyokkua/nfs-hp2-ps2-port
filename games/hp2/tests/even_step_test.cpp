// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2 for Mac.
// engine/src/mac/even_step.h: a race lasts as long as the clock says, in even steps.
#include <cmath>
#include <cstdlib>
#include "even_step.h"
#include "tests/test.h"

// the game: counted in 1/3600 s, never under 1/60
static double game_step(EvenStep &e, double passed)
{
    const double step = std::max(60.0, std::floor(e.next(passed) * 3600 + 0.5)) / 3600;
    e.took(step);
    return step;
}

int main()
{
    const double field = 1.001 / 60;
    {   // 60 frames a second whose turns are 10 to 23 ms long: the game's own rule runs fast, this does not
        EvenStep e;
        srand(1);
        double passed = 0, given = 0, games = 0, least = 1, most = 0, was = 0;
        for (int i = 1; i <= 6000; i++) {
            const double now = i * field + 0.006 * (rand() % 1000) / 1000.0, took = now - was;
            was = now, passed += took, games += std::max(took, 1.0 / 60);
            const double s = game_step(e, took);
            given += s;
            if (i > 60) least = std::min(least, s), most = std::max(most, s);
        }
        CHECK(games / passed > 1.03);
        CHECK(std::fabs(given - passed) < 0.05);
        CHECK(most - least < 0.003);
    }
    {   // the PS2's 30: the same, and even turns are given back as they are
        EvenStep e;
        for (int i = 0; i < 300; i++) CHECK(std::fabs(game_step(e, 2 * field) - 2 * field) < 0.0003);
    }
    {   // from 60 to 40 frames a second and back: caught up with in time, and never a step the game would not take
        EvenStep e;
        double passed = 0, given = 0;
        for (int i = 0; i < 900; i++) {
            const double took = i / 300 == 1 ? 0.025 : field, s = game_step(e, took);
            passed += took, given += s;
            CHECK(s > 0.0166 && s < 0.03);
        }
        CHECK(std::fabs(given - passed) < 0.02);
    }
    {   // a load: given as it is, nothing of it made up for later
        EvenStep e;
        for (int i = 0; i < 100; i++) game_step(e, field);
        CHECK(e.next(3.0) == 3.0);
        e.took(0.05);
        CHECK(std::fabs(e.next(field) - field) < 1e-9);
        CHECK(e.next(0) == 0);
    }
    return TEST_RESULT();
}
