// SPDX-License-Identifier: MIT
// NFS Hot Pursuit 2 for Mac.
// The time a race's step is given. The game steps its world by what the last turn of its main loop took and rounds a short one up to
// 1/60 s (PrepareRealTimestep). At 30 frames a second, the PS2's, no turn is that short. At 60 every second one is, by a hair: 12 ms
// and then 21 became 16.7 and 21, and the race ran 3 to 8 % fast, by fits. Here a step is the mean of the last turns, never under
// 1/60 s, and what the race took of it is kept equal to what has passed: it lasts as long as the clock says, at every frame rate.
#pragma once
#include <algorithm>

class EvenStep {
public:
    // passed: the last turn, seconds. A long one (a load, a pause) is given back as it is, and the count starts anew.
    double next(double passed)
    {
        if (!(passed > 0) || passed > kBreak) {
            *this = EvenStep();
            return passed;
        }
        last_[count_++ % kTurns] = passed;
        const int n = std::min(count_, kTurns);
        double mean = 0;
        for (int i = 0; i < n; i++) mean += last_[i] / n;
        owed_ += passed;
        const double most = mean * kShare;                  // what is made up in one step, of what was given too much or too little
        return std::max(kLeast, mean + std::clamp((owed_ - mean) * kShare, -most, most));
    }
    // the step the game made of it: it counts in 1/3600 s
    void took(double step) { if (count_) owed_ -= step; }

private:
    static constexpr int kTurns = 8;
    static constexpr double kBreak = 0.05;                  // the game's own longest step: what a turn took above it was never made up
    static constexpr double kShare = 0.1, kLeast = 1.0 / 60;
    double last_[kTurns] = {}, owed_ = 0;
    int count_ = 0;
};
