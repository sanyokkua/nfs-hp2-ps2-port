# SPDX-License-Identifier: MIT
"""The DMG check finds what it must: a made-up disc and a made-up DMG, clean and then with one thing wrong at a time."""
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import dmg_contents as d


def elf(code):
    names = b"\0.text\0"
    head = 52
    table = head + len(code) + len(names)
    out = bytearray(head) + code + names
    struct.pack_into("<I", out, 32, table)
    struct.pack_into("<HH", out, 48, 3, 2)
    return bytes(out + bytes(40) + struct.pack("<10I", 1, 1, 0, 0, head, len(code), 0, 0, 0, 0)
                 + struct.pack("<10I", 0, 3, 0, 0, head + len(code), len(names), 0, 0, 0, 0))


with tempfile.TemporaryDirectory() as folder:
    disc, dmg = Path(folder) / "disc", Path(folder) / "dmg"
    kit = dmg / "A Game - Installer 1.0.app/Contents/Resources/kit"
    code = random.Random(1).randbytes(100_000)
    for path, data in {disc / "data/SLUS_203.62": elf(code), disc / "NFSHP2/MUSIC.AST": b"music" * 99}.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    for need in d.KIT_NEEDS:
        path = kit / need
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"kit")
    assert list(d.problems(dmg, disc)) == []
    for name, data, says in [("a.dat", b"music" * 99, "the disc's MUSIC.AST"), ("b.dat", b"x" + code[:5000], "pieces of the program"),
                             ("ZZDATA.BIN", b"1", "file of the disc"), ("code_001.cpp", b"1", "translated code"),
                             ("c.txt", str(Path.home()).encode(), "home folder")]:
        (dmg / name).write_bytes(data)
        found = list(d.problems(dmg, disc))
        assert len(found) == 1 and says in found[0], (name, found)
        (dmg / name).unlink()
    icon, port = kit.parent / "icon.icns", Path(folder) / "port"
    drawing = port / "installer/icon.svg"
    drawing.parent.mkdir(parents=True)
    drawing.write_text('<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024"><rect width="1024" height="1024" fill="blue"/></svg>')
    icon.write_bytes(b"another")
    assert len(list(d.problems(dmg, disc, port))) == 1
    subprocess.run(["/bin/bash", d.ROOT / "installer/dmg/make_icon.sh", drawing, icon], check=True)
    assert list(d.problems(dmg, disc, port)) == []
    icon.unlink()
    (kit / "VERSION").unlink()
    assert list(d.problems(dmg, disc)) == ["the kit lacks VERSION"]
    assert list(d.problems(dmg, dmg))[0].endswith("cannot be compared")
    kit.rename(dmg / "kit")
    assert list(d.problems(dmg, disc)) == ["0 apps with a kit, not one"]
print("OK")
