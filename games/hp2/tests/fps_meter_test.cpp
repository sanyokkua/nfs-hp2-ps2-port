// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sanyokkua and contributors
#include "fps_meter.h"
#include <cstdio>
static int g_failed;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); g_failed++; } } while (0)

int main()
{
    {   // 60 a second, with one picture 50 ms late
        FpsMeter m;
        double t = 5;
        m.shown(t);
        for (int i = 0; i < 58; i++) m.shown(t += 1.0 / 60);
        CHECK(m.rate == 0);                     // no whole second yet
        m.shown(t += 0.05);
        CHECK(m.rate == 58 && m.slowest_ms == 50);
        for (int i = 0; i < 61; i++) m.shown(t += 1.0 / 60);
        CHECK(m.rate == 60 && m.slowest_ms == 17);      // the late one is forgotten
    }
    {   // a stop of three seconds is one slow picture, not a wrong rate
        FpsMeter m;
        m.shown(0);
        m.shown(3);
        CHECK(m.rate == 0 && m.slowest_ms == 3000);
    }
    CHECK(fps_rate_colour(29) == fps_rate_colour(240) && fps_rate_colour(28) == fps_rate_colour(24) && fps_rate_colour(23) != fps_rate_colour(24));
    const FpsBox pic = {100, 20, 1600, 1200};
    for (int corner = 0; corner < 4; corner++)
        for (int size = 0; size < 3; size++)
            for (int rate : {0, 7, 60, 999, 5000}) {
                const FpsLayout l = fps_layout(rate, 3000, corner, size, pic);
                CHECK(!l.rate.empty() && !l.time.empty() && l.edge.size() == l.rate.size() + l.time.size());
                CHECK(l.edge.size() <= 6 * 15);
                for (const FpsBox &b : l.edge) {
                    CHECK(b.x >= pic.x && b.y >= pic.y && b.x + b.w <= pic.x + pic.w && b.y + b.h <= pic.y + pic.h);
                    CHECK((b.x > pic.x + pic.w / 2) == (corner & 1) && (b.y > pic.y + pic.h / 2) == (corner >> 1));
                }
            }
    CHECK(fps_layout(60, 17, 0, 0, pic).cell == 5 && fps_layout(60, 17, 0, 1, pic).cell == 7 && fps_layout(60, 17, 0, 2, pic).cell == 10);
    printf("%s\n", g_failed ? "failed" : "ok");
    return g_failed != 0;
}
