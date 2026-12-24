#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A module of the PS2's I/O processor as C++.   iop.py --irx <module> --out <folder>

The runtime has one such module, the game's sound driver, at a fixed place. Its threads are sets of registers and may stop at any branch, so
the code is not cut into functions of C: every word is a case of a switch over the program counter, a page of 1,024 words in each C++
function. A page returns the address to go on from. `budget` is what is left of the thread's turn, in instructions; branches count it."""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elf import read  # noqa: E402
from r5900 import decode, target  # noqa: E402

PLACE, PAGE, PAGES_IN_FILE = 0x60000, 4096, 7
RETURN, IMPORTS = 0x03E00008, 0x41E00000
KERNEL_CALL = 0x3F                      # the major opcode the runtime writes over the import stubs


class Module:
    def __init__(self, path):
        blob = read(path)
        if blob[:4] != b"\x7fELF" or struct.unpack_from("<H", blob, 16)[0] != 0xFF80:
            sys.exit(f"{path}: not a module of the I/O processor")
        programs, tables = struct.unpack_from("<II", blob, 28)
        n_programs, _, n_tables = struct.unpack_from("<HHH", blob, 44)
        self.image, info = bytearray(), None
        for k in range(n_programs):
            kind, at, addr, _, stored, size = struct.unpack_from("<6I", blob, programs + 32 * k)
            if kind == 0x70000080:
                info = at
            elif kind == 1:
                self.image.extend(bytes(max(0, addr + size - len(self.image))))
                self.image[addr:addr + stored] = blob[at:at + stored]
        self.code, = struct.unpack_from("<I", blob, info + 12)
        for k in range(n_tables):
            head = struct.unpack_from("<10I", blob, tables + 40 * k)
            if head[1] == 9:
                self._place(struct.iter_unpack("<II", blob[head[4]:head[4] + head[5]]))
        self.stubs = set()
        for a in range(0, self.code, 4):
            if self.word(a) == IMPORTS:
                a += 20
                while self.word(a) == RETURN:
                    self.stubs.add(a)
                    a += 8

    def word(self, a):
        return struct.unpack_from("<I", self.image, a)[0]

    def _put(self, a, value):
        struct.pack_into("<I", self.image, a, value & 0xFFFFFFFF)

    def _place(self, entries):
        """the relocations of MIPS: a word, a jump's target, and an address in two halves (the high ones wait for the low one's sign)"""
        waiting = []
        for at, info in entries:
            w, kind = self.word(at), info & 0xFF
            if kind == 2:
                self._put(at, w + PLACE)
            elif kind == 4:
                self._put(at, w & ~0x3FFFFFF | w + (PLACE >> 2) & 0x3FFFFFF)
            elif kind == 5:
                waiting.append(at)
            elif kind == 6:
                low = (w & 0xFFFF ^ 0x8000) - 0x8000
                for h in waiting:
                    high = self.word(h)
                    self._put(h, high & ~0xFFFF | ((high << 16) + low + PLACE + 0x8000 >> 16) & 0xFFFF)
                waiting = []
                self._put(at, w & ~0xFFFF | w + PLACE & 0xFFFF)
            elif kind not in (0, 7):
                sys.exit(f"a relocation of type {kind} is not known")

    def hash(self):
        """FNV-1a of the code: the runtime compares it with what it has loaded"""
        h = 0x811C9DC5
        for b in self.image[:self.code]:
            h = (h ^ b) * 0x01000193 & 0xFFFFFFFF
        return h


THREE = {"add": "{s} + {t}", "addu": "{s} + {t}", "sub": "{s} - {t}", "subu": "{s} - {t}", "and": "{s} & {t}", "or": "{s} | {t}",
         "xor": "{s} ^ {t}", "nor": "~({s} | {t})", "slt": "(s32){s} < (s32){t}", "sltu": "{s} < {t}",
         "sll": "{t} << {sa}", "srl": "{t} >> {sa}", "sra": "(u32)((s32){t} >> {sa})",
         "sllv": "{t} << ({s} & 31)", "srlv": "{t} >> ({s} & 31)", "srav": "(u32)((s32){t} >> ({s} & 31))", "mfhi": "c.hi", "mflo": "c.lo"}
IMMEDIATE = {"addi": "{s} + {k}", "addiu": "{s} + {k}", "slti": "(s32){s} < (s32){k}", "sltiu": "{s} < {k}", "andi": "{s} & {u}",
             "ori": "{s} | {u}", "xori": "{s} ^ {u}", "lui": "{u} << 16",
             "lb": "(u32)(s8)iop_lb({m})", "lh": "(u32)(s16)iop_lh({m})", "lw": "iop_lw({m})", "lbu": "iop_lb({m})", "lhu": "iop_lh({m})"}
EFFECT = {"sb": "iop_sb({m}, (u8){t});", "sh": "iop_sh({m}, (u16){t});", "sw": "iop_sw({m}, {t});",
          "swl": "iop_gen_swl({m}, {t});", "swr": "iop_gen_swr({m}, {t});", "mthi": "c.hi = {s};", "mtlo": "c.lo = {s};",
          "mult": "{{ const s64 p = (s64)(s32){s} * (s32){t}; c.lo = (u32)p; c.hi = (u32)(p >> 32); }}",
          "multu": "{{ const u64 p = (u64){s} * {t}; c.lo = (u32)p; c.hi = (u32)(p >> 32); }}",
          "div": "iop_gen_div(c, {s}, {t});", "divu": "iop_gen_divu(c, {s}, {t});",
          "syscall": "iop_gen_syscall({pc:#x});", "break": "iop_gen_break({pc:#x}); return {after:#x};", "mtc0": "", "nop": ""}
TEST = {"beq": "{s} == {t}", "bne": "{s} != {t}", "blez": "(s32){s} <= 0", "bgtz": "(s32){s} > 0",
        "bltz": "(s32){s} < 0", "bgez": "(s32){s} >= 0", "bltzal": "(s32){s} < 0", "bgezal": "(s32){s} >= 0"}
JUMP = ("j", "jal", "jr", "jalr")


def plain(word, pc):
    """the C++ of an instruction that is no jump; None if there is no such instruction on this processor"""
    i = decode(word)
    words = dict(s=f"r[{i.rs}]", t=f"r[{i.rt}]", sa=i.sa, k=f"{i.simm & 0xFFFFFFFF:#x}u", u=f"{i.uimm:#x}u", pc=pc, after=pc + 4,
                 m=f"r[{i.rs}] + {i.simm & 0xFFFFFFFF:#x}u")
    if i.name in EFFECT:
        return EFFECT[i.name].format(**words)
    if i.name in ("lwl", "lwr"):
        return f"iop_gen_{i.name}(r[{i.rt}], {words['m']});" if i.rt else ""
    if i.name == "mfc0":
        return f"r[{i.rt}] = 0;" if i.rt else ""
    if i.name in THREE:
        return f"r[{i.rd}] = {THREE[i.name].format(**words)};" if i.rd else ""
    if i.name in IMMEDIATE:
        value = IMMEDIATE[i.name].format(**words)
        return f"r[{i.rt}] = {value};" if i.rt else f"(void)({value});" if i.name[0] == "l" and i.name != "lui" else ""
    return None


def jump(module, a, count, first, last):
    """a branch with its slot, which runs after the decision; `count`: the instructions since the last count, with both"""
    pc, i = PLACE + a, decode(module.word(a))
    slot = None if a + 4 in module.stubs else plain(module.word(a + 4), pc + 4)
    if slot is None:
        return f"return iop_gen_bad({pc:#x}, {module.word(a):#x}u);"
    text = []
    if i.name in ("jr", "jalr"):
        text.append(f"const u32 to = r[{i.rs}];")
        to = None
    else:
        to = target(i, pc)
    if i.name in TEST:
        text.append(f"const bool go = {TEST[i.name].format(s=f'r[{i.rs}]', t=f'r[{i.rt}]')};")
    link = 31 if i.name in ("jal", "bltzal", "bgezal") else i.rd if i.name == "jalr" else 0
    if link:
        text.append(f"r[{link}] = {pc + 8:#x};")
    text += [slot, f"budget -= {count};"]
    away = f"return {'to' if to is None else f'{to:#x}'};"
    if to is not None and first <= to < last:
        away = f"if (budget <= 0) return {to:#x}; goto L{to:x};"
    if i.name in TEST:
        on = pc + 8
        text += [f"if (go) {{ {away} }}", f"goto L{on:x};" if on < last else f"return {on:#x};"]
    else:
        text.append(away)
    return "{ " + " ".join(t for t in text if t) + " }"


def page(module, number):
    first = PLACE + number * PAGE
    last = min(first + PAGE, PLACE + module.code)
    out = [f"u32 iop_gen_chunk_{number}(IopRegs &c, u32 pc, int &budget)", "{", "    u32 *const r = c.r;", "    switch (pc) {"]
    count = 0
    for pc in range(first, last, 4):
        a, count = pc - PLACE, count + 1
        word = module.word(a)
        i = decode(word)
        if a in module.stubs or word >> 26 == KERNEL_CALL:
            text, count = f"return iop_hle_call(c, {pc:#x});", 0
        elif i.name in TEST or i.name in JUMP:
            text, count = jump(module, a, count + 1, first, last), 0
        else:
            text = plain(word, pc)
            if text is None:
                text, count = f"return iop_gen_bad({pc:#x}, {word:#x}u);", 0
        out.append(f"    case {pc:#x}: L{pc:x}: {text or ';'}")
    return out + ["        break;", "    default:", "        return iop_gen_bad(pc, 0);", "    }", f"    return {last:#x};", "}", ""]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--irx", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    module = Module(args.irx)
    pages = (module.code + PAGE - 1) // PAGE
    for k in range(0, pages, PAGES_IN_FILE):
        text = ['#include "iop_gen.h"', ""]
        for number in range(k, min(k + PAGES_IN_FILE, pages)):
            text += page(module, number)
        with open(os.path.join(args.out, f"iop_stream_{k // PAGES_IN_FILE:02d}.cpp"), "w") as f:
            f.write("\n".join(text))
    names = [f"iop_gen_chunk_{n}" for n in range(pages)]
    with open(os.path.join(args.out, "iop_gen_table.h"), "w") as f:
        f.write(f"static const u32 kIopGenBase = {PLACE:#x}, kIopGenTextSize = {module.code:#x}, kIopGenTextHash = {module.hash():#x};\n"
                f"static const int kIopGenChunkShift = {PAGE.bit_length() - 1};\n"
                + "".join(f"u32 {n}(IopRegs &c, u32 pc, int &budget);\n" for n in names)
                + f"static u32 (*const kIopGenChunks[])(IopRegs &, u32, int &) = {{{', '.join(names)}}};\n")
    print(f"{module.code // 4} words in {pages} pages, {len(module.stubs)} calls to the kernel")


if __name__ == "__main__":
    main()
