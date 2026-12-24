// SPDX-License-Identifier: MIT
// Boxes against a view, as the game's ClassifyAABB answers: 0 wholly outside one side of it, 1 across, 2 wholly inside. From any thread.
#pragma once
#include "ps2.h"

struct ViewMatrix { ee::Four row[4]; };
ViewMatrix view_matrix(u32 at);                                             // the game's, at an address
ViewMatrix view_product(const ViewMatrix &a, const ViewMatrix &b);          // eMulMatrix: every row of a through b
u32 view_test(const float low[3], const float high[3], const ViewMatrix &m);

// the two ways it is worked out, for the test: the quick one says -1 when it cannot be sure
int view_test_quick(ee::Four low, ee::Four high, const ViewMatrix &m);
u32 view_test_exact(ee::Four low, ee::Four high, const ViewMatrix &m);
