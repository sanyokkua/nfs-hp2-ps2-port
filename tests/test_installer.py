#!/usr/bin/env python3
# NFS Hot Pursuit 2. GPL-3.0-or-later.
"""The installer's own parts, with small stand-in files (no game data): the probe, the copy step, the install steps."""
import hashlib
import io
import json
import os
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile
import time
import unittest

ROOT = os.path.join(os.path.dirname(os.path.realpath(__file__)), "..")
PY = "/usr/bin/python3"
PROGRAM = b"\x7fELF the stand-in program"


def write(path, data=b""):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def read(path):
    with open(path, "rb") as f:
        return f.read()


DISC = {"SYSTEM.CNF": b"BOOT2", "SLUS_203.62": PROGRAM, "NFSHP2/ZZDATA.BIN": b"new zz", "NFSHP2/ZDIR.BIN": b"dir",
        "NFSHP2/IRX253/STREAM.IRX": b"irx"}


class Base(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory(prefix="hp2 installer ")         # with spaces, as the player's folders have
        self.addCleanup(t.cleanup)
        self.t = os.path.realpath(t.name)
        # a kit with the scripts as they are, but for the program's SHA-1: the stand-in's
        self.kit = os.path.join(self.t, "kit")
        for src, to in (("installer/probe.py", "bin/probe"), ("installer/install_steps.sh", "bin/install_steps.sh"),
                        ("mac/copy_disc.py", "mac/copy_disc.py"), ("mac/hp2_disc.py", "mac/hp2_disc.py"),
                        ("mac/assemble_app.sh", "mac/assemble_app.sh"), ("games/hp2/game.json", "games/hp2/game.json"), ("VERSION", "VERSION")):
            os.makedirs(os.path.dirname(os.path.join(self.kit, to)), exist_ok=True)
            shutil.copy(os.path.join(ROOT, src), os.path.join(self.kit, to))
        path = os.path.join(self.kit, "mac/hp2_disc.py")
        text = read(path).decode()
        real = "6397d4425d55056678ed5a405cc81542f7d4d2ee"
        self.assertIn(real, text)
        write(path, text.replace(real, hashlib.sha1(PROGRAM).hexdigest()).encode())
        self.port = os.path.join(self.kit, "build/engine/recomp/data")
        write(os.path.join(self.port, "lang/GERMAN.txt"), b"new text")
        self.game = os.path.join(self.t, "player folder", "game")

    def disc(self, files=None, name="disc.iso"):
        """bsdtar reads any archive it knows: a tar stands in for the ISO"""
        path = os.path.join(self.t, name)
        with tarfile.open(path, "w") as tar:
            for rel, data in (DISC if files is None else files).items():
                info = tarfile.TarInfo(rel)
                info.size, info.mode = len(data), 0o444
                tar.addfile(info, io.BytesIO(data))
        return path

    def run_py(self, script, *args):
        r = subprocess.run([PY, "-IB", os.path.join(self.kit, script)] + list(args), capture_output=True, text=True)
        return r.returncode, r.stdout

    def old_install(self):
        """what 0.2.0's installer left, with a file of the player's own beside it"""
        write(os.path.join(self.game, "NFSHP2/ZZDATA.BIN"), b"old zz")
        write(os.path.join(self.game, "NFSHP2/ZDIR.BIN"), b"dir")
        write(os.path.join(self.game, "NFSHP2/IRX253/STREAM.IRX"), b"irx")
        write(os.path.join(self.game, "data/SLUS_203.62"), PROGRAM)
        write(os.path.join(self.game, "data/lang/GERMAN.txt"), b"old text")
        write(os.path.join(self.game, ".installed"), b"/x.iso\n")
        write(os.path.join(self.game, "mine.txt"), b"mine")


class Probe(Base):
    def verdict(self, path):
        code, out = self.run_py("bin/probe", path)
        self.assertEqual(code, 0)
        a = json.loads(out)
        self.assertEqual(a["game_id"], "hp2")
        self.assertTrue(a["verdict"] == "ok" or a["message"])
        return a["verdict"]

    def test_verdicts(self):
        without = lambda *names: {k: v for k, v in DISC.items() if k not in names}  # noqa: E731
        self.assertEqual(self.verdict(self.disc()), "ok")
        self.assertEqual(self.verdict(self.disc(without("SYSTEM.CNF"))), "not_platform")
        self.assertEqual(self.verdict(self.disc({"SYSTEM.CNF": b"", "SLUS_999.99": b"x"})), "wrong_game")
        self.assertEqual(self.verdict(self.disc(dict(without("SLUS_203.62"), **{"SLES_508.80": b"x"}))), "wrong_edition")
        self.assertEqual(self.verdict(self.disc(dict(DISC, **{"SLUS_203.62": b"other"}))), "wrong_edition")
        self.assertEqual(self.verdict(self.disc(without("NFSHP2/ZZDATA.BIN"))), "incomplete")
        write(os.path.join(self.t, "text.iso"), b"not an image" * 400)
        self.assertEqual(self.verdict(os.path.join(self.t, "text.iso")), "unreadable")
        self.assertEqual(self.verdict(self.t), "unreadable")
        self.assertEqual(self.verdict(os.path.join(self.t, "gone.iso")), "unreadable")


class Copy(Base):
    def leftovers(self):
        return [n for n in os.listdir(os.path.dirname(self.game)) if n != "game"]

    def test_first_install(self):
        code, out = self.run_py("mac/copy_disc.py", self.disc(), self.game, self.port)
        self.assertEqual(code, 0, out)
        self.assertEqual(sorted(os.listdir(self.game)), ["NFSHP2", "data"])
        self.assertEqual(read(os.path.join(self.game, "data/SLUS_203.62")), PROGRAM)
        self.assertEqual(read(os.path.join(self.game, "data/lang/GERMAN.txt")), b"new text")
        self.assertTrue(os.access(os.path.join(self.game, "NFSHP2/ZZDATA.BIN"), os.W_OK))
        self.assertEqual(self.leftovers(), [])

    def test_over_an_old_install_keeps_what_is_not_the_games(self):
        self.old_install()
        code, out = self.run_py("mac/copy_disc.py", self.disc(), self.game, self.port)
        self.assertEqual(code, 0, out)
        self.assertEqual(read(os.path.join(self.game, "NFSHP2/ZZDATA.BIN")), b"new zz")
        self.assertEqual(read(os.path.join(self.game, "mine.txt")), b"mine")
        self.assertEqual(self.leftovers(), [])

    def test_a_bad_disc_leaves_the_old_files(self):
        self.old_install()
        code, out = self.run_py("mac/copy_disc.py", self.disc(dict(DISC, **{"SLUS_203.62": b"other"})), self.game, self.port)
        self.assertEqual(code, 1)
        self.assertEqual(sum(l.startswith("ERROR ") for l in out.splitlines()), 1)
        self.assertEqual(read(os.path.join(self.game, "NFSHP2/ZZDATA.BIN")), b"old zz")
        self.assertEqual(self.leftovers(), [])

    def test_a_swap_cut_short_is_undone_by_the_next_check(self):
        self.old_install()
        os.makedirs(self.game + ".old")
        os.rename(os.path.join(self.game, "NFSHP2"), os.path.join(self.game + ".old", "NFSHP2"))
        write(os.path.join(self.game, "NFSHP2/half"), b"")
        code, out = self.run_py("mac/copy_disc.py", "--check", self.game)
        self.assertEqual(code, 0, out)
        self.assertEqual(read(os.path.join(self.game, "NFSHP2/ZZDATA.BIN")), b"old zz")
        self.assertFalse(os.path.exists(os.path.join(self.game, "NFSHP2/half")))
        self.assertEqual(self.leftovers(), [])

    def test_check_names_what_is_missing(self):
        for name in ("NFSHP2/ZZDATA.BIN", "NFSHP2/IRX253/STREAM.IRX", "data/SLUS_203.62"):
            with self.subTest(name):
                self.old_install()
                os.remove(os.path.join(self.game, name))
                code, out = self.run_py("mac/copy_disc.py", "--check", self.game)
                self.assertEqual(code, 1)
                self.assertIn(os.path.basename(name), out)

    def test_port_files_alone(self):
        self.old_install()
        self.assertEqual(self.run_py("mac/copy_disc.py", "--port-files", self.game, self.port)[0], 0)
        self.assertEqual(read(os.path.join(self.game, "data/lang/GERMAN.txt")), b"new text")
        self.assertEqual(read(os.path.join(self.game, "NFSHP2/ZZDATA.BIN")), b"old zz")


class Steps(Base):
    """the whole script, with a build_game.sh that makes a stand-in program"""

    def setUp(self):
        super().setUp()
        write(os.path.join(self.kit, "mac/build_game.sh"), b'''#!/bin/bash
[ "$1" = translate ] && { [ -z "${SLOW:-}" ] || sleep 30; exit 0; }
[ -z "${FAIL_BUILD:-}" ] || { echo "ERROR no luck"; exit 1; }
printf '#!/bin/bash\\n' > "$5"; chmod +x "$5"
''')
        shutil.copy("/bin/echo", os.path.join(self.t, "lib"))
        for lib in ("libSDL3.0.dylib", "libMoltenVK.dylib"):
            write(os.path.join(self.kit, "libs", lib), read("/bin/echo"))
        write(os.path.join(self.kit, "hp2.icns"), b"icns")
        self.app = os.path.join(self.t, "Apps", "NFS Hot Pursuit 2.app")
        os.makedirs(os.path.dirname(self.app))
        self.env = dict(os.environ, HOME=os.path.join(self.t, "home"), PORT_KIT=self.kit, PORT_GAME="hp2", PORT_MODE="install", PORT_JOBS="2",
                        PORT_SOURCE=self.disc(), PORT_APP=self.app, PORT_DATA=self.game, PORT_SAVES=os.path.join(self.t, "player folder/saves"),
                        PORT_LOGS=os.path.join(self.t, "player folder/logs"), PORT_WORK=os.path.join(self.t, "player folder/build"))

    def steps(self, **env):
        r = subprocess.run(["/bin/bash", os.path.join(self.kit, "bin/install_steps.sh")], env=dict(self.env, **env), capture_output=True, text=True)
        return r.returncode, r.stdout.splitlines()

    def test_install(self):
        code, out = self.steps()
        self.assertEqual(code, 0, out)
        self.assertEqual([l for l in out if l.startswith("DONE")], ["DONE " + s for s in ("clt", "disc", "copy", "translate", "compile", "app", "finish")])
        self.assertEqual([l for l in out if l.startswith("CREATED")][0], "CREATED " + self.game)
        self.assertEqual([l for l in out if l.startswith("CREATED")][-1], "CREATED " + self.app)
        self.assertEqual(sorted(os.listdir(os.path.join(self.app, "Contents/Frameworks"))), ["libMoltenVK.dylib", "libSDL3.0.dylib"])
        self.assertTrue(os.path.isfile(os.path.join(self.app, "Contents/MacOS/hp2")))
        self.assertFalse(os.path.exists(self.env["PORT_WORK"]))

    def test_rebuild_of_an_old_install_announces_nothing_of_the_players(self):
        self.old_install()
        write(os.path.join(self.app, "Contents/MacOS/old"))
        code, out = self.steps(PORT_MODE="rebuild", PORT_SOURCE="")
        self.assertEqual(code, 0, out)
        self.assertNotIn("CREATED " + self.game, out)
        self.assertEqual(read(os.path.join(self.game, "NFSHP2/ZZDATA.BIN")), b"old zz")
        self.assertEqual(read(os.path.join(self.game, "data/lang/GERMAN.txt")), b"new text")
        self.assertFalse(os.path.exists(os.path.join(self.app, "Contents/MacOS/old")))

    def test_reinstall_without_the_disc_uses_the_installed_files(self):
        self.old_install()
        code, out = self.steps(PORT_MODE="reinstall", PORT_SOURCE=os.path.join(self.t, "moved.iso"))
        self.assertEqual(code, 0, out)
        self.assertEqual(read(os.path.join(self.game, "NFSHP2/ZZDATA.BIN")), b"old zz")

    def test_a_failed_build_leaves_the_old_app(self):
        self.old_install()
        write(os.path.join(self.app, "Contents/MacOS/old"))
        code, out = self.steps(PORT_MODE="rebuild", FAIL_BUILD="1")
        self.assertEqual((code, out[-1]), (1, "ERROR no luck"))
        self.assertTrue(os.path.exists(os.path.join(self.app, "Contents/MacOS/old")))

    def test_a_wrong_disc_stops_before_anything_is_made(self):
        code, out = self.steps(PORT_SOURCE=self.disc({"SYSTEM.CNF": b"", "SLUS_999.99": b"x"}))
        self.assertEqual(code, 1)
        self.assertFalse(os.path.exists(self.game))
        self.assertFalse([l for l in out if l.startswith("CREATED")])

    def test_stop_ends_the_run_and_leaves_the_old_app(self):
        self.old_install()
        write(os.path.join(self.app, "Contents/MacOS/old"))
        p = subprocess.Popen(["/bin/bash", os.path.join(self.kit, "bin/install_steps.sh")], env=dict(self.env, PORT_MODE="rebuild", SLOW="1"),
                             stdout=subprocess.PIPE, text=True, start_new_session=True)
        for line in p.stdout:
            if line.startswith("STEP translate"):
                break
        time.sleep(0.3)
        os.killpg(p.pid, signal.SIGTERM)                  # as the installer's Stop does
        p.stdout.close()
        self.assertNotEqual(p.wait(10), 0)
        self.assertTrue(os.path.exists(os.path.join(self.app, "Contents/MacOS/old")))


class Config(unittest.TestCase):
    def test_the_files_agree(self):
        load = lambda p: json.loads(read(os.path.join(ROOT, p)))  # noqa: E731
        ins, game = load("installer/installer.json"), load("games/hp2/game.json")
        self.assertEqual(ins["version"], read(os.path.join(ROOT, "VERSION")).decode().strip())
        for key in ("id", "title", "prefix", "bundle_id"):
            self.assertEqual(ins["games"][0][key], game[key])
        self.assertEqual(ins["games"][0]["legacy_install"]["sha1"], game["program"]["sha1"])
        self.assertIn(game["program"]["sha1"], read(os.path.join(ROOT, "mac/hp2_disc.py")).decode())


if __name__ == "__main__":
    sys.exit(unittest.main())
