#!/usr/bin/env python3
# NFS Hot Pursuit 2. GPL-3.0-or-later.
"""The players' build (mac/build_game.sh) and the developer's (engine/CMakeLists.txt) make one game: the same sources and flags."""
import os
import re
import unittest

ROOT = os.path.join(os.path.dirname(os.path.realpath(__file__)), "..")


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as f:
        return f.read()


class SameBuild(unittest.TestCase):
    def test_every_source_is_there_and_named_once(self):
        names = [l for l in read("engine/src/mac/sources.txt").splitlines() if l and not l.startswith("#")]
        self.assertEqual(len(names), len(set(names)))
        for n in names:
            self.assertTrue(os.path.isfile(os.path.join(ROOT, n)), n)

    def test_the_overlay_sources_are_the_kits_own_list(self):
        cmake = read("overlay/overlay.cmake").replace("overlay_sdl${OVERLAY_SDL}", "overlay_sdl3")
        for n in read("engine/src/mac/sources.txt").splitlines():
            if n.startswith("overlay/"):
                self.assertIn(os.path.basename(n), cmake)

    def test_the_flags(self):
        cmake, sh = read("engine/CMakeLists.txt"), read("mac/build_game.sh")
        common = re.search(r"set\(HP2_FLAGS ([^)]*?) -include", cmake).group(1)
        self.assertIn(common, sh)
        for d in ("HP2_HOST_MAIN", 'OVERLAY_PREFIX="HP2"'):
            self.assertIn(d, cmake)
            self.assertIn("-D" + d, sh)
        self.assertIn("-fwrapv", cmake)
        self.assertIn("native_movie.cpp) extra=-fwrapv", sh)
        self.assertIn("OBJCXX>:-fobjc-arc", cmake)
        self.assertIn("*.mm) extra=-fobjc-arc", sh)

    def test_the_frameworks(self):
        cmake, sh = read("engine/CMakeLists.txt"), read("mac/build_game.sh")
        named = re.search(r"set\(HP2_FRAMEWORKS (.*)\)", cmake).group(1).replace('"', "")
        self.assertIn(named, sh)


if __name__ == "__main__":
    unittest.main()
