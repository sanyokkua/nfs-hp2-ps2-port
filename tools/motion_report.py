#!/usr/bin/env python3
# NFS Hot Pursuit 2. GPL-3.0-or-later.
"""How evenly a race moved on the screen, from a HP2_PRESENTTRACE file (native_vk.cpp, trace_picture).

    tools/motion_report.py <trace file> [--skip SECONDS]

Only pictures of a running race count (the world's time moves). For each run it prints: pictures shown a second, pictures made and
not shown, the spacing of the shown ones, the place on the world's clock each showed against when it was shown (the error a player
sees as uneven motion), pictures that went back in the world's time, and where the time of the slowest pictures went.
"""
import argparse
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
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
