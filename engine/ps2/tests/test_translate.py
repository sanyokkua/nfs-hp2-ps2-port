#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The translator on small programs written here: function discovery, slots, likely branches, stores and loads of the context."""
import os
import re
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.realpath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "translate"))
import ee  # noqa: E402
from program import Program  # noqa: E402
from r5900 import decode, target  # noqa: E402

BASE = 0x100000


def i_type(op, rs, rt, imm):
    return op << 26 | rs << 21 | rt << 16 | imm & 0xFFFF


def addiu(rt, rs, imm): return i_type(9, rs, rt, imm)
def beq(rs, rt, words): return i_type(4, rs, rt, words)
def bnel(rs, rt, words): return i_type(0x15, rs, rt, words)
def lw(rt, off, rs): return i_type(0x23, rs, rt, off)
def sw(rt, off, rs): return i_type(0x2B, rs, rt, off)
def jal(addr): return 3 << 26 | addr >> 2


JR_RA, NOP = 0x03E00008, 0


def program(words, rodata=(), notes=""):
    """a Program from words of code and of constant data, through a real ELF file"""
    text, data = struct.pack(f"<{len(words)}I", *words), struct.pack(f"<{len(rodata)}I", *rodata)
    names = b"\0.text\0.rodata\0.names\0"
    body = 52 + len(text) + len(data) + len(names)
    head = b"\x7fELF\x01\x01\x01" + bytes(9) + struct.pack("<HHIIIIIHHHHHH", 2, 8, 1, BASE, 0, body, 0, 52, 32, 0, 40, 4, 3)
    rows = [(0,) * 10, (1, 1, 6, BASE, 52, len(text), 0, 0, 4, 0), (7, 1, 2, 0x300000, 52 + len(text), len(data), 0, 0, 4, 0),
            (15, 3, 0, 0, 52 + len(text) + len(data), len(names), 0, 0, 1, 0)]
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "elf"), "wb") as f:
            f.write(head + text + data + names + b"".join(struct.pack("<10I", *r) for r in rows))
        with open(os.path.join(d, "notes"), "w") as f:
            f.write(notes)
        return Program(os.path.join(d, "elf"), os.path.join(d, "notes"))


def code(p, entry=BASE):
    entries = p.entries()
    return "\n".join(ee.function(p, entry, entries[entry], entries))


class Translate(unittest.TestCase):
    def test_decoder(self):
        for word, name in ((0, "nop"), (JR_RA, "jr"), (0x4A0002FF, "vnop"), (0x46020018, "adda.s"), (0x70851CE9, "pnor"), (0x7085001F, "unknown"), (0x70621B89, "pcpyld")):
            self.assertEqual(decode(word).name, name)
        self.assertEqual(target(decode(beq(0, 0, -1)), 0x100), 0x100)
        self.assertEqual(target(decode(jal(0x123450)), 0x100000), 0x123450)

    def test_a_branch_is_decided_before_its_slot(self):
        # beq r4,r5,+2 ; addiu r4,r4,1 : the slot changes what is tested
        text = code(program([beq(4, 5, 2), addiu(4, 4, 1), addiu(2, 0, 7), JR_RA, NOP]))
        self.assertLess(text.index("go = r4 == r5"), text.index("r4 = ee::sx("))

    def test_a_likely_slot_runs_only_when_taken(self):
        text = code(program([bnel(4, 0, 2), addiu(2, 0, 5), addiu(2, 0, 7), JR_RA, NOP]))
        self.assertRegex(text, r"if \(r4 != 0\) \{ r2 = ee::sx\(0x5u\);")

    def test_only_what_changed_is_stored_and_what_is_needed_loaded(self):
        text = code(program([jal(BASE + 24), addiu(4, 0, 1), sw(16, 0, 17), JR_RA, NOP, NOP, JR_RA, NOP]))
        call = next(l for l in text.splitlines() if "F_00100018(c)" in l)
        self.assertEqual(set(re.findall(r"c\.r\[(\d+)\]\.d\[0\] = r", call)), {"4", "31"})
        self.assertEqual(set(re.findall(r"= c\.r\[(\d+)\]", call)), {"16", "17"})

    def test_interrupts_at_the_entry_and_at_jumps_back(self):
        text = code(program([lw(2, 0, 4), beq(2, 0, -2), NOP, JR_RA, NOP]))
        self.assertEqual(text.count("ps2_take_interrupts"), 2)
        text = code(program([lw(2, 0, 4), beq(2, 0, -2), NOP, JR_RA, NOP], notes=f"idle {BASE:#x}\n"))
        self.assertEqual(text.count("ps2_idle(c);"), 1)

    def test_a_waiting_loop_sleeps_only_when_it_repeats(self):
        # the loop's head is reached from above first: what it waits for may have happened already
        text = code(program([addiu(3, 0, 1), beq(5, 0, 1), NOP, lw(2, 0, 4), beq(2, 0, -2), NOP, JR_RA, NOP], notes=f"idle {BASE + 12:#x}\n"))
        self.assertEqual(text.count("ps2_idle(c);"), 1)
        self.assertRegex(text, r"if \(r2 == 0\) \{.*ps2_idle\(c\);")

    def test_a_jump_into_a_slot(self):
        # 0: beq r4,0,+3 -> 0x10 (the slot of the branch at 0xc)
        p = program([beq(4, 0, 3), NOP, addiu(2, 0, 1), beq(5, 0, 2), addiu(3, 0, 9), NOP, JR_RA, NOP])
        text = code(p)
        self.assertIn("L_100010:;", text)
        self.assertEqual(text.count("r3 = ee::sx(0x9u);"), 2)

    def test_tables_and_virtual_methods(self):
        frame, back = addiu(29, 29, -16), addiu(29, 29, 16)
        words = [frame, lw(2, 0, 4), 0x00400008, NOP,       # 0: a switch: jr r2
                 addiu(2, 0, 1), JR_RA, back,               # 0x10: a case
                 JR_RA, addiu(2, 0, 3)]                     # 0x1c: a small method
        p = program(words, rodata=[BASE + 0x10, BASE + 0x1C])
        found = p.entries()
        self.assertEqual(sorted(found), [BASE, BASE + 0x1C])
        self.assertIn(BASE + 0x10, found[BASE])
        self.assertIn("case 0x100010: goto L_100010;", code(p))

    def test_a_callback_put_together_in_a_jumps_slot(self):
        words = [i_type(15, 0, 4, 0x10), 2 << 26 | BASE >> 2, addiu(4, 4, 0x10), NOP, addiu(2, 0, 1), JR_RA, NOP]
        self.assertIn(BASE + 0x10, program(words).entries())

    def test_larger_frames(self):
        ld, sd = lambda rt, off: i_type(0x37, 29, rt, off), lambda rt, off: i_type(0x3F, 29, rt, off)
        words = [addiu(29, 29, -0xD0), sd(31, 0x80), sd(4, 0x10), ld(31, 0x80), JR_RA, addiu(29, 29, 0xD0)]
        note = f"frame {BASE:#x} {BASE + 24:#x} 0xd0 0x150\n"
        got = [decode(w).simm for w in program(words, notes=note).words]
        self.assertEqual([got[k] for k in (0, 1, 2, 3, 5)], [-0x150, 0x100, 0x10, 0x100, 0x150])
        with self.assertRaises(SystemExit):
            program([addiu(29, 29, -0x20), JR_RA, NOP], notes=note.replace(f"{BASE + 24:#x}", f"{BASE + 12:#x}"))

    def test_replaced_and_hooked(self):
        p = program([addiu(29, 29, -16), JR_RA, addiu(29, 29, 16), addiu(29, 29, -16), JR_RA, addiu(29, 29, 16)],
                    notes=f"replace One {BASE:#x}\nhook Two {BASE + 12:#x}\n")
        self.assertIn("HLE_One(c);", code(p))
        self.assertIn("HOOK_Two(c, F_0010000c_orig);", code(p, BASE + 12))


if __name__ == "__main__":
    unittest.main()
