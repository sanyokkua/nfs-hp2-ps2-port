#!/usr/bin/python3 -IB
# SPDX-License-Identifier: MIT
# NFS Hot Pursuit 2.
"""The installer's probe: `probe <disc image>` prints one JSON object that says what the image is (porting kit,
docs/release-and-installer.md section 2.3). It writes nothing. It ships as kit/bin/probe. Exit 0 whatever the answer."""
import json
import os
import sys

HERE = os.path.dirname(os.path.realpath(__file__))
for folder in ("mac", os.path.join("..", "mac")):        # the kit (kit/bin/probe) and the repo (installer/probe.py)
    sys.path.insert(0, os.path.join(HERE, "..", folder))
import hp2_disc as disc  # noqa: E402

GAME = "Need for Speed: Hot Pursuit 2"
EXPECTED = ["SYSTEM.CNF", disc.PROGRAM] + list(disc.NEEDED)


def answer(verdict, message="", **more):
    out = {"verdict": verdict, "game_id": "hp2", "game": GAME, "platform": "PlayStation 2", "region": "", "edition": "",
           "kind": "image", "size_bytes": 0, "hash": None, "message": message, "expected": EXPECTED, "missing": []}
    out.update(more)
    return out


def probe(path):
    if os.path.isdir(path):
        return answer("unreadable", "Choose the disc image itself (an .iso file), not a folder.", kind="folder")
    try:
        size = os.path.getsize(path)
        with open(path, "rb") as f:
            f.read(1)
    except OSError:
        return answer("unreadable", "This file could not be opened. Check that it is still there and that you may read it.")
    names = disc.listing(path)
    if names is None:
        return answer("unreadable", "This file is not a disc image that can be read.", size_bytes=size)
    if "SYSTEM.CNF" not in names:
        return answer("not_platform", "This is not a PlayStation 2 disc image.", size_bytes=size)
    missing = [n for n in EXPECTED if n not in names]
    if disc.PROGRAM not in names and any(n.startswith("NFSHP2") for n in names):
        return answer("wrong_edition", "This is Hot Pursuit 2, but another edition. Supported: USA, SLUS-20362 (version 1.00).",
                      size_bytes=size, missing=missing)
    if disc.PROGRAM not in names:
        return answer("wrong_game", "This is a PlayStation 2 disc, but not Hot Pursuit 2.", size_bytes=size)
    if missing:
        return answer("incomplete", "This disc image is not complete: files are missing.", size_bytes=size, missing=missing)
    digest = disc.program_sha1(path)
    known = {"file": disc.PROGRAM, "algo": "sha1", "value": digest}
    if digest != disc.PROGRAM_SHA1:
        return answer("wrong_edition", "The program on this disc is not the one the port is made for. Supported: USA, SLUS-20362 "
                      "(version 1.00).", size_bytes=size, hash=known)
    return answer("ok", region="USA (NTSC-U)", edition="SLUS-20362", size_bytes=size, hash=known)


def main(argv):
    try:
        out = probe(argv[1]) if len(argv) == 2 else answer("unreadable", "No disc image was given.")
    except OSError:
        out = answer("unreadable", "This file could not be read.")
    print(json.dumps(out))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
