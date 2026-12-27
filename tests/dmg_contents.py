# SPDX-License-Identifier: MIT
"""What a mounted DMG may not hold (the disc's files, the translated program, the builder's paths) and must hold (the kit).

    dmg_contents.py <mounted DMG> <the extracted disc>        prints each problem; exit code 1 when there is one
"""
import fnmatch
import hashlib
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "installer" / "dmg"))
import own_icon  # noqa: E402

KIT = "*.app/Contents/Resources/kit"         # the installer's name holds its version
KIT_NEEDS = """bin/probe bin/install_steps.sh mac/build_game.sh mac/copy_disc.py mac/hp2_disc.py mac/assemble_app.sh
    games/hp2/game.json VERSION hp2.icns libs/libSDL3.0.dylib build/engine/src/mac/sources.txt build/engine/ps2/translate/ee.py
    build/engine/ps2/metal/picture.mm build/overlay/overlay.h build/games/hp2/options.cpp build/include/SDL3/SDL.h build/VERSION
    SOURCE.txt""".split()
FROM_THE_DISC = ["slus_*", "zzdata.bin", "zdir.bin", "*.irx", "*.img", "system.cnf", "*.iso", "*.bin"]
TRANSLATED = ["code_*.cpp", "functable.cpp", "funcs.h", "iop_stream_*.cpp", "*.o", "hp2"]
PIECE, PIECES = 64, 256         # bytes in a piece of the program, how many are looked for
CHANCE = 1                      # so many may be found in a file by chance


def files(top):
    return [p for p in sorted(top.rglob("*")) if p.is_file() and not p.is_symlink()]


def code_of(program):
    """The bytes of an ELF's .text."""
    table, = struct.unpack_from("<I", program, 32)
    count, names_at = struct.unpack_from("<HH", program, 48)
    sections = [struct.unpack_from("<6I", program, table + 40 * i) for i in range(count)]
    names = sections[names_at][4]
    for name, _, _, _, start, size in sections:
        if program[names + name:].startswith(b".text\0"):
            return program[start:start + size]
    raise ValueError("the program has no .text")


def pieces_of(code):
    """Pieces from all over the code; those of a few different bytes only (padding) say nothing and are left out."""
    found = []
    for start in range(0, len(code) - PIECE, len(code) // PIECES):
        piece = code[start:start + PIECE]
        if len(set(piece)) >= 16:
            found.append(piece)
    return found


def problems(dmg, disc, port=ROOT):
    program = disc / "data" / "SLUS_203.62"
    if not program.is_file():
        yield f"{disc} has no disc: its files cannot be compared"
        return
    of_the_disc = {hashlib.sha256(p.read_bytes()).digest(): p.name for p in files(disc) if 0 < p.stat().st_size < 1 << 29}
    pieces = pieces_of(code_of(program.read_bytes()))
    if len(pieces) < PIECES // 2:
        yield f"only {len(pieces)} pieces of the program to look for"
    home = str(Path.home()).encode()
    kits = list(dmg.glob(KIT))
    if len(kits) != 1:
        yield f"{len(kits)} apps with a kit, not one"
        return
    icon = own_icon.find(str(dmg), str(port))
    for need in KIT_NEEDS:
        path = kits[0] / need
        if not path.is_file() or not path.stat().st_size:
            yield f"the kit lacks {need}"
    for path in files(dmg):
        name, data = path.relative_to(dmg), path.read_bytes()
        if path.suffix.lower() == ".icns" and str(name) != icon and path != kits[0] / "hp2.icns":
            yield f"an icon that is not the installer's own: {name}"
        if any(fnmatch.fnmatch(path.name.lower(), p) for p in FROM_THE_DISC):
            yield f"named like a file of the disc: {name}"
        if any(fnmatch.fnmatchcase(path.name, p) for p in TRANSLATED):
            yield f"named like translated code: {name}"
        same = of_the_disc.get(hashlib.sha256(data).digest())
        if same:
            yield f"the disc's {same}: {name}"
        hits = sum(piece in data for piece in pieces)
        if hits > CHANCE:
            yield f"{hits} pieces of the program's code in {name}"
        if home in data:
            yield f"the builder's home folder is named in {name}"


if __name__ == "__main__":
    all_of_them = list(problems(Path(sys.argv[1]), Path(sys.argv[2])))
    for problem in all_of_them:
        print("FAIL:", problem)
    sys.exit(bool(all_of_them))
