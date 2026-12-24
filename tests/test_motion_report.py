#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# NFS Hot Pursuit 2.
import importlib.util
import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("motion_report", os.path.join(HERE, "..", "tools", "motion_report.py"))
mr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mr)


def row(ms, shown, frame, at, world, standing=0):
    return [ms, shown, frame, at, 1, 2, 3, 4, 5, 100, standing, world] + [0.0] * 29


class MotionReport(unittest.TestCase):
    def test_on_the_screen(self):
        even = [[i, 1 + i / 60, 5000 + i * 1000 / 60] for i in range(200)]
        r = mr.on_screen(even)
        self.assertAlmostEqual(r["fps"], 60, places=3)
        self.assertLess(r["uneven"], 0.01)
        self.assertEqual((r["back"], r["stood"]), (0, 0))
        late = [[n, w, at + (8 if n % 10 == 0 else 0)] for n, w, at in even]     # every tenth a refresh late
        self.assertAlmostEqual(mr.on_screen(late)["uneven"], 2.4, delta=0.3)
        self.assertIsNone(mr.on_screen(even[:20]))

    def test_even_motion_has_no_error(self):
        r = mr.report([row(i * 16, 1, i, 1.0, 1 + i * 0.016) for i in range(100)])
        self.assertAlmostEqual(r["fps"], 62.5, places=3)
        self.assertLess(r["motion_error_p95"], 0.001)
        self.assertEqual((r["went_back"], r["not_shown"]), (0, 0))

    def test_a_picture_of_an_earlier_time_goes_back(self):
        rows = [row(i * 16, 1, i, 1.0, 1 + i * 0.016) for i in range(50)]
        rows.insert(30, row(29 * 16 + 8, 1, 29, 0.2, 1 + 29 * 0.016))
        self.assertEqual(mr.report(rows)["went_back"], 1)

    def test_dropped_pictures_and_standing_draws_are_counted(self):
        rows = []
        for i in range(60):
            rows.append(row(i * 16, 1, i, 0.5, 1 + i * 0.016, standing=25))
            rows.append(row(i * 16 + 8, i % 2, i, 1.0, 1 + i * 0.016))
        r = mr.report(rows)
        self.assertEqual(r["not_shown"], 29)            # the first frame has none before it
        self.assertAlmostEqual(r["standing"], 0.25)

    def test_menus_and_pause_do_not_count(self):
        self.assertIsNone(mr.report([row(i * 16, 1, i, 1.0, 0) for i in range(50)] + [row(900 + i, 1, 90 + i, 1.0, 5.0) for i in range(50)]))


if __name__ == "__main__":
    unittest.main()
