# SPDX-License-Identifier: MIT
"""A game's program: its code, its pointers, and where its functions begin.

A function here is an entry and everything that can be reached from it by branches, jumps and jump tables. Code that two functions share
is simply in both. So a wrong guess can only cost space: an entry too many is never harmful, and no function has to be cut anywhere.

The game's own file (games/<id>/program.txt) says what the program alone does not tell:
  replace <name> <address>              the runtime's HLE_<name> stands for the function
  hook <name> <address>                 the runtime's HOOK_<name> gets the function to call
  idle <address>                        a loop that only waits for an interrupt
  frame <first> <last> <size> <larger>  the functions in first..last get stack frames larger by the difference"""
import bisect
import sys

import elf
from r5900 import CONTROL, decode, target

RETURN = 0x03E00008


def frame_size(word):
    """n if the word is `addiu sp,sp,-n`: the compiler emits it only where a function begins"""
    return 0x10000 - (word & 0xFFFF) if word >> 16 == 0x27BD and word & 0x8000 else 0


class Program:
    def __init__(self, path, notes):
        parts = elf.sections(path)
        self.base, self.words = parts[".text"].addr, elf.words(parts[".text"])
        self.end = self.base + 4 * len(self.words)
        self.replaced, self.hooked, self.idle = {}, {}, set()
        for line in elf.read(notes).decode().splitlines():
            f = line.split("#")[0].split()
            if not f:
                continue
            if f[0] in ("replace", "hook"):
                (self.replaced if f[0] == "replace" else self.hooked)[int(f[2], 16)] = f[1]
            elif f[0] == "idle":
                self.idle.add(int(f[1], 16))
            elif f[0] == "frame":
                self._larger_frames(*(int(x, 16) for x in f[1:]))
            else:
                sys.exit(f"{notes}: '{f[0]}' is not known")
        self.sure = self._sure(elf.entry(path))
        self.pointers = {n: {w for w in elf.words(parts[n]) if self.has(w)} for n in (".rodata", ".data", ".sdata") if n in parts}
        self.labels = sorted(self.pointers.get(".rodata", ()))

    def has(self, addr):
        return self.base <= addr < self.end and addr & 3 == 0

    def at(self, addr):
        return decode(self.words[(addr - self.base) >> 2])

    def word(self, addr):
        return self.words[(addr - self.base) >> 2]

    def _larger_frames(self, first, last, size, larger):
        have = {frame_size(self.word(a)) for a in range(first, last, 4)} - {0}
        if have == {larger}:
            return
        if have != {size}:
            sys.exit(f"the functions at {first:#x} have stack frames of {sorted(have)}, not {size}: another version of the program?")
        more = larger - size
        for a in range(first, last, 4):
            i = self.at(a)
            if i.rs != 29 or i.name not in ("addiu", "sd", "ld"):
                continue
            if i.name == "addiu" and i.rt == 29:
                value = i.simm + (more if i.simm > 0 else -more)
            elif i.name != "addiu" and i.simm >= 0x80:       # the saved registers lie above the texts
                value = i.simm + more
            else:
                continue
            self.words[(a - self.base) >> 2] = i.word & 0xFFFF0000 | value & 0xFFFF

    def _sure(self, start):
        entry = {start} | {self.base + 4 * k for k, w in enumerate(self.words) if frame_size(w)}
        entry |= {target(decode(w), self.base + 4 * k) for k, w in enumerate(self.words) if w >> 26 == 3}
        entry |= set(self.replaced) | set(self.hooked)
        return {a for a in entry if self.has(a)}

    def after_exit(self, addr):
        """the code before addr cannot run on into it: a return or a jump, its slot, and perhaps padding"""
        a = addr - 4
        while a - 4 >= self.base and addr - a <= 16:
            before = self.word(a - 4)
            if before >> 26 == 2 or before >> 16 == 0x1000 or before & 0xFC1FFFFF == 8:
                return True
            if self.word(a):
                return False
            a -= 4
        return False

    def body(self, entry, labels=()):
        """addresses reached from entry (delay slots too), and whether a register jump is among them"""
        seen, todo, table = set(), [entry, *labels], False
        while todo:
            a = todo.pop()
            while self.has(a) and a not in seen and (a == entry or a not in self.sure):
                seen.add(a)
                i = self.at(a)
                if i.name not in CONTROL:
                    a += 4
                    continue
                seen.add(a + 4)
                if i.name in ("jal", "jalr"):
                    a += 8
                elif i.name == "jr":
                    table |= i.rs != 31
                    break
                else:
                    t = target(i, a)
                    if i.name == "j":
                        # near: a loop or a shared end of this function. Far: a call in the place of a return
                        if abs(t - a) < 0x4000:
                            todo.append(t)
                        break
                    todo.append(t)
                    if i.word >> 16 == 0x1000:
                        break
                    a += 8
        return seen, table

    def entries(self):
        """{entry: its jump table's labels}"""
        found = set(self.sure)
        found |= {a for n, s in self.pointers.items() if n != ".rodata" for a in s}
        found |= set(self._made_in_code())
        found |= {a for a in self.labels if a not in found and self._frameless(a)}
        # a direct jump to code far away needs an entry there
        while True:
            jumps = set()
            for a in found:
                for b in self.body(a)[0]:
                    i = self.at(b)
                    if i.name == "j" and abs(target(i, b) - b) >= 0x4000:
                        jumps.add(target(i, b))
            jumps = {a for a in jumps if self.has(a)} - found
            if not jumps:
                break
            found |= jumps
        order, tables = sorted(self.sure) + [self.end], {}
        for a in found:
            if self.body(a)[1]:
                k = bisect.bisect_right(order, a)
                low, high = order[max(k - 1, 0)], order[k]
                tables[a] = [x for x in self.labels if low < x < high]
        return {a: tables.get(a, []) for a in sorted(found)}

    def _made_in_code(self):
        """addresses put together from two halves: callbacks, interrupt handlers, threads. The second half can stand in a jump's slot
        or behind a branch, so an old first half is not forgotten; what is paired by mistake is an entry too many."""
        high = {}
        for k, w in enumerate(self.words):
            i = decode(w)
            if i.name == "lui":
                high[i.rt] = i.uimm << 16
            elif i.name == "addiu" and i.rs in high:
                a = high[i.rs] + i.simm & 0xFFFFFFFF
                if self.has(a):
                    yield a

    def _frameless(self, addr):
        """a small method without a stack frame, as tables of virtual functions point at. A case of a switch ends in its function's
        way out instead, which gives the stack back."""
        if not self.after_exit(addr):
            return False
        seen, _table = self.body(addr)
        return len(seen) <= 512 and not any(self.at(a).name == "addiu" and self.at(a).rt == 29 for a in seen)
