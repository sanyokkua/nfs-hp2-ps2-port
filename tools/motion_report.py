#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# NFS Hot Pursuit 2.
"""How evenly a race moved on the screen, from a HP2_PRESENTTRACE file (native_vk.cpp, trace_picture).

    tools/motion_report.py <trace file> [--skip SECONDS]

Only pictures of a running race count (the world's time moves). For each run it prints: pictures shown a second, pictures made and
not shown, the spacing of the shown ones, the place on the world's clock each showed against when it was shown (the error a player
sees as uneven motion), pictures that went back in the world's time, and where the time of the slowest pictures went.
"""
import argparse
import os
import statistics


def read(path):
    rows = []
    with open(path) as f:
        for line in f:
            v = line.split()
            if len(v) == 41:
                rows.append([float(x) for x in v])
    return rows


def pct(values, p):
    s = sorted(values)
    return s[min(len(s) - 1, int(len(s) * p / 100.0))] if s else 0.0


def report(rows, skip=0.0):
    """dict of numbers; None when no race moved"""
    clock = {}
    for r in rows:
        clock[int(r[2])] = r[11]                      # frame -> the world's time as it was made
    made = []
    for r in rows:
        now, before = r[11], clock.get(int(r[2]) - 1)
        if now <= 0 or before is None or not 0 < now - before < 0.5:
            continue
        made.append((r[0] / 1000.0, r[1] > 0, before + (now - before) * r[3], r))
    if made:
        start = made[0][0] + skip
        made = [m for m in made if m[0] >= start]
    shown = [m for m in made if m[1]]
    if len(shown) < 10:
        return None
    gaps, errors, back = [], [], 0
    for a, b in zip(shown, shown[1:]):
        dt, dw = b[0] - a[0], b[2] - a[2]
        if not 0 < dt < 1:
            continue
        gaps.append(dt * 1000)
        errors.append((dw - dt) * 1000)
        back += dw < 0
    long = sorted(made, key=lambda m: -sum(m[3][4:8]))[:max(1, len(made) // 100)]
    return {
        "pictures": len(shown), "not_shown": len(made) - len(shown),
        "fps": 1000.0 * len(gaps) / sum(gaps),
        "gap_median": statistics.median(gaps), "gap_p99": pct(gaps, 99), "gap_max": max(gaps),
        "motion_error_p50": pct([abs(e) for e in errors], 50), "motion_error_p95": pct([abs(e) for e in errors], 95),
        "went_back": back,
        "standing": sum(m[3][10] for m in made if m[3][3] < 1) / max(1, sum(m[3][9] for m in made if m[3][3] < 1)),
        "gpu_median": statistics.median(m[3][8] for m in made), "gpu_p99": pct([m[3][8] for m in made], 99),
        "slowest": [statistics.mean(m[3][k] for m in long) for k in (4, 5, 6, 7)],
    }


def on_screen(rows, skip=0.0):
    """dict of numbers from <trace>.shown (number, the world's time, when it appeared); None when no race moved. Uneven: how far a
    picture's world time is off the line of the 13 pictures around it, in milliseconds; back and stood count pairs of pictures."""
    rows = [r for r in rows if r[1] > 0 and r[2] > 0]
    rows = [r for r in rows if r[2] / 1000 >= rows[0][2] / 1000 + skip]
    pairs = [(b[2] - a[2], (b[1] - a[1]) * 1000) for a, b in zip(rows, rows[1:])]
    if len(rows) < 30:
        return None
    k, off = 6, []
    apart = [r[2] - r[1] * 1000 for r in rows]
    for i in range(k, len(rows) - k):
        near = apart[i - k:i + k + 1]
        if max(near) - min(near) < 250:                       # not over a pause or a load
            off.append(abs(apart[i] - sum(near) / len(near)))
    gaps = [t for t, _ in pairs if 0 < t < 250]
    return {"pictures": len(rows), "fps": 1000.0 * len(gaps) / sum(gaps), "gap_p99": pct(gaps, 99),
            "uneven": (sum(e * e for e in off) / max(1, len(off))) ** 0.5, "uneven_p99": pct(off, 99),
            "back": sum(w < 0 for _, w in pairs), "stood": sum(w == 0 for _, w in pairs)}


def main():
    p = argparse.ArgumentParser()
    p.add_argument("trace")
    p.add_argument("--skip", type=float, default=0.0)
    a = p.parse_args()
    r = report(read(a.trace), a.skip)
    if not r:
        print("motion_report: no moving race in the file")
        return 1
    print("%(pictures)d pictures shown (%(fps).1f a second), %(not_shown)d made and not shown" % r)
    print("spacing: median %(gap_median).1f ms, p99 %(gap_p99).1f, longest %(gap_max).1f" % r)
    print("motion against the clock: median error %(motion_error_p50).1f ms, p95 %(motion_error_p95).1f; went back %(went_back)d times" % r)
    print("draws left standing in pictures between frames: %.1f %%" % (100 * r["standing"]))
    print("GPU a picture: median %(gpu_median).1f ms, p99 %(gpu_p99).1f" % r)
    print("the slowest 1 %%: game %.1f ms, wait for the GPU %.1f, recording %.1f, submit and present %.1f" % tuple(r["slowest"]))
    if os.path.isfile(a.trace + ".shown"):
        with open(a.trace + ".shown") as f:
            s = on_screen([[float(x) for x in line.split()] for line in f if len(line.split()) == 3], a.skip)
        if s:
            print("on the screen: %(fps).1f a second, longest 1 %% %(gap_p99).1f ms; uneven motion %(uneven).2f ms, worst 1 %% %(uneven_p99).1f; "
                  "went back %(back)d, stood %(stood)d of %(pictures)d" % s)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
