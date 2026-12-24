#!/usr/bin/python3 -IB
# SPDX-License-Identifier: MIT
# NFS Hot Pursuit 2.
"""What the installer knows of the game's disc: read a disc image with macOS's bsdtar, and check installed game files.
Used by installer/probe.py (kit/bin/probe) and mac/copy_disc.py. Python 3.9 standard library only; reads, never writes."""
import hashlib
import os
import subprocess

BSDTAR = "/usr/bin/bsdtar"
PROGRAM = "SLUS_203.62"
PROGRAM_SHA1 = "6397d4425d55056678ed5a405cc81542f7d4d2ee"     # USA v1.00 (Europe v1.00 has the same program)
# what the build and the game cannot be without; IRX253/STREAM.IRX is translated along with the program
NEEDED = ("NFSHP2/ZZDATA.BIN", "NFSHP2/ZDIR.BIN", "NFSHP2/IRX253/STREAM.IRX")


def listing(image):
    """The paths in a disc image; None when it is not one that can be read."""
    r = subprocess.run([BSDTAR, "-tf", image], capture_output=True)
    if r.returncode != 0:
        return None
    return {n.rstrip("/") for n in r.stdout.decode("utf-8", "replace").splitlines()}


def sha1(stream):
    h = hashlib.sha1()
    for chunk in iter(lambda: stream.read(1 << 20), b""):
        h.update(chunk)
    return h.hexdigest()


def program_sha1(image):
    p = subprocess.Popen([BSDTAR, "-xOf", image, PROGRAM], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    digest = sha1(p.stdout)
    p.stdout.close()
    return digest if p.wait() == 0 else ""


def installed_problem(game):
    """Why the game files in `game` cannot be built from; "" when they can."""
    program = os.path.join(game, "data", PROGRAM)
    try:
        with open(program, "rb") as f:
            if sha1(f) != PROGRAM_SHA1:
                return "%s is damaged" % PROGRAM
        for name in NEEDED:
            if os.path.getsize(os.path.join(game, *name.split("/"))) == 0:
                return "%s is empty" % name
    except OSError as e:
        return "%s is missing" % os.path.basename(e.filename or PROGRAM)
    return ""
