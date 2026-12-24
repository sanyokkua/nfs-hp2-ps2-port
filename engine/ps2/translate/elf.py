# SPDX-License-Identifier: MIT
"""The little of ELF32 (little-endian) that a console program needs: its sections."""
import struct
from collections import namedtuple

Section = namedtuple("Section", "addr data")


def read(path):
    with open(path, "rb") as f:
        return f.read()


def entry(path):
    """where the program starts"""
    return struct.unpack_from("<I", read(path), 24)[0]


def sections(path):
    """{name: Section}; a section without bytes in the file (.bss) is left out"""
    blob = read(path)
    if blob[:6] != b"\x7fELF\x01\x01":
        raise ValueError(f"{path}: not a 32-bit little-endian ELF file")
    table, = struct.unpack_from("<I", blob, 32)
    size, count, names_at = struct.unpack_from("<HHH", blob, 46)
    heads = [struct.unpack_from("<10I", blob, table + size * i) for i in range(count)]
    strings = heads[names_at][4]
    found = {}
    for name, kind, _flags, addr, offset, length, *_ in heads:
        if kind == 8:
            continue
        start = strings + name
        found[blob[start:blob.index(b"\0", start)].decode()] = Section(addr, blob[offset:offset + length])
    return found


def words(section):
    n = len(section.data) // 4
    return list(struct.unpack_from(f"<{n}I", section.data))
