#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The PS2 program as C++.   ee.py --elf <program> --game <games/x/program.txt> --out <folder>

A function becomes `void F_<address>(Ctx &)`. While it runs, the processor's registers are its own variables. The context (Ctx) has them
wherever something else can look: at calls, system calls, interrupts and returns. Two analyses over the function's blocks keep that cheap:
what has changed since the context last had it (only that is stored), and what is still going to be read (only that is loaded).

Interrupts are taken at a function's beginning and at jumps backwards."""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elf import read  # noqa: E402
from program import Program  # noqa: E402
from r5900 import CONTROL, LIKELY, decode, target  # noqa: E402

CHUNK = 500_000                 # characters in a file: many of about one size, so that the compiler's jobs end together
FLOAT = 32                      # registers in the masks: 0..31 general, 32..63 floating point


class Step:
    """Text and what it does to the registers (masks). `sync`: it sees the whole context, which has to be up to date and is new after it."""
    __slots__ = ("text", "reads", "writes", "sync")

    def __init__(self, text, reads=0, writes=0, sync=False):
        self.text, self.reads, self.writes, self.sync = text, reads & ~1, writes & ~1, sync


SIGNED_LOAD = {"lb": ("LB", "s8"), "lh": ("LH", "s16"), "lw": ("LW", "s32")}
PLAIN_LOAD = {"lbu": "LB", "lhu": "LH", "lwu": "LW", "ld": "LD"}
STORE = {"sb": ("SB", "u8"), "sh": ("SH", "u16"), "sw": ("SW", "u32"), "sd": ("SD", "u64")}
SIZE = {"LB": "u8", "LH": "u16", "LW": "u32", "LD": "u64", "LQ": "u128"}
SHIFT = {"sll": "<<", "srl": ">>", "sra": ">>", "dsll": "<<", "dsrl": ">>", "dsra": ">>"}
LOGIC = {"and": "&", "or": "|", "xor": "^", "add": "+", "addu": "+", "sub": "-", "subu": "-", "dadd": "+", "daddu": "+", "dsub": "-", "dsubu": "-"}
NOTHING = frozenset("nop sync pref cache teq tne tge tgeu tlt tltu".split())
FPU_NO_RESULT = frozenset("adda.s suba.s mula.s madda.s msuba.s c.f.s c.eq.s c.lt.s c.le.s".split())
FPU_ONE = frozenset("abs.s mov.s neg.s cvt.w.s cvt.s.w".split())
# a and b: the operands as floats; c: the condition. The integer results go to the register's bits
FLOAT_OP = {
    "add.s": "ee::add({a}, {b})", "sub.s": "ee::sub({a}, {b})", "mul.s": "ee::mul({a}, {b})", "div.s": "ee::div({a}, {b})",
    "sqrt.s": "ee::sqrt({b})", "rsqrt.s": "ee::rsqrt({a}, {b})", "abs.s": "std::fabs({a})", "mov.s": "ee::bits({a})",
    "neg.s": "ee::bits({a}) ^ ee::SIGN", "cvt.w.s": "ee::to_int({a})", "cvt.s.w": "ee::from_int(ee::bits({a}))",
    "max.s": "ee::larger({a}, {b})", "min.s": "ee::smaller({a}, {b})", "madd.s": "ee::madd(c.acc, {a}, {b})", "msub.s": "ee::msub(c.acc, {a}, {b})",
    "adda.s": "c.acc = ee::add({a}, {b});", "suba.s": "c.acc = ee::sub({a}, {b});", "mula.s": "c.acc = ee::mul({a}, {b});",
    "madda.s": "c.acc = ee::madd(c.acc, {a}, {b});", "msuba.s": "c.acc = ee::msub(c.acc, {a}, {b});",
    "c.f.s": "{c} = 0;", "c.eq.s": "{c} = {a} == {b};", "c.lt.s": "{c} = {a} < {b};", "c.le.s": "{c} = {a} <= {b};",
}
# the 128-bit integer instructions there are functions for (ee_ops.h)
WIDE = frozenset("""pand por pxor pnor psubw psubb pmaxw pminw pextlw pextuw pcpyld pcpyud pcpyh prot3w pexew pexcw pmfhi pmflo pmulth
                 qfsrv""".split())
ZERO_TESTS = {"blez": "<=", "bgtz": ">", "bltz": "<", "bgez": ">="}


class Function:
    def __init__(self, program, entry, labels, entries):
        self.p, self.entry, self.entries = program, entry, entries
        self.reached, self.table = program.body(entry, labels)
        self.labels = [a for a in labels if a in self.reached] if self.table else []
        self.wide = 0           # the general registers that are used whole, 128 bits
        for a in self.reached:
            i = program.at(a)
            if i.name in ("lq", "sq", "qmfc2", "qmtc2"):
                self.wide |= 1 << i.rt
            elif self.is_multimedia(i):
                self.wide |= 1 << i.rs | 1 << i.rt | 1 << i.rd
        self.frame = False

    @staticmethod
    def is_multimedia(i):
        return i.name[0] == "p" and i.name != "pref" or i.name == "qfsrv"

    # ---- registers as C++
    def d(self, n):
        return "0" if n == 0 else f"r{n}.d[0]" if self.wide >> n & 1 else f"r{n}"

    def s(self, n):
        return f"(s64){self.d(n)}" if n else "(s64)0"

    def w(self, n):
        return "0u" if n == 0 else f"r{n}.w[0]" if self.wide >> n & 1 else f"(u32)r{n}"

    def set(self, n, value, *reads):
        if n == 0:
            return Step("")
        mask = sum(1 << r for r in set(reads))
        return Step(f"{self.d(n)} = {value};", mask, 1 << n)

    def set_word(self, n, value, *reads):
        return self.set(n, f"ee::sx({value})", *reads)

    # ---- memory
    def address(self, i):
        if i.rs == 0:
            return f"{i.simm & 0xFFFFFFFF:#x}u"
        return f"{self.w(i.rs)} + {i.simm & 0xFFFFFFFF:#x}u" if i.simm else self.w(i.rs)

    def load(self, i, how):
        if i.rs == 29:
            self.frame = True
            return f"ee::frame_get<{SIZE[how]}>(frame + {i.simm})"
        return f"{how}({self.address(i)})"

    def store(self, i, how, value):
        if i.rs == 29:
            self.frame = True
            return f"ee::frame_put<{SIZE['L' + how[1]]}>(frame + {i.simm}, {value});"
        return f"{how}({self.address(i)}, {value});"

    # ---- one instruction that is no jump
    def step(self, a):
        i = self.p.at(a)
        s = self.translate(a, i)
        if i.name not in ("lq", "qmfc2") and not self.is_multimedia(i):
            s.reads |= s.writes & self.wide & 0xFFFFFFFF        # half of a register written: the other half stays
        if s.writes >> 29 & 1 and not s.sync:
            s.text += " FRAME"
        return s

    def translate(self, a, i):
        n, rs, rt, rd, sa = i.name, i.rs, i.rt, i.rd, i.sa
        d, w, S, T, D = self.d, self.w, 1 << i.rs, 1 << i.rt, 1 << i.rd
        if n in NOTHING:
            return Step("")
        # constants, moves, sums: most of a program
        if n in ("addiu", "addi"):
            return self.set_word(rt, f"{w(rs)} + {i.simm & 0xFFFFFFFF:#x}u" if rs else f"{i.simm & 0xFFFFFFFF:#x}u", rs)
        if n == "lui":
            return self.set_word(rt, f"{i.uimm << 16:#x}u")
        if n in ("daddiu", "daddi"):
            return self.set(rt, f"{d(rs)} + (u64)(s64){i.simm}", rs)
        if n in ("andi", "ori", "xori"):
            return self.set(rt, f"{d(rs)} {LOGIC[n[:-1]]} {i.uimm:#x}u", rs)
        if n in ("daddu", "or") and 0 in (rs, rt):
            return self.set(rd, f"(u64){d(rs or rt)}", rs or rt)
        if n in LOGIC:
            if n in ("add", "addu", "sub", "subu"):
                return self.set_word(rd, f"{w(rs)} {LOGIC[n]} {w(rt)}", rs, rt)
            return self.set(rd, f"(u64){d(rs)} {LOGIC[n]} (u64){d(rt)}", rs, rt)
        if n == "nor":
            return self.set(rd, f"~((u64){d(rs)} | (u64){d(rt)})", rs, rt)
        if n in ("slt", "sltu"):
            view = self.s if n == "slt" else lambda r: "(u64)" + d(r)
            return self.set(rd, f"{view(rs)} < {view(rt)}", rs, rt)
        if n in ("slti", "sltiu"):
            return self.set(rt, f"{self.s(rs)} < {i.simm}" if n == "slti" else f"(u64){d(rs)} < (u64)(s64){i.simm}", rs)
        if n in ("movz", "movn"):
            if rd == 0:
                return Step("")
            return Step(f"if ({d(rt)} {'==' if n == 'movz' else '!='} 0) {d(rd)} = {d(rs)};", S | T | D, D)
        if n.rstrip("v").replace("32", "") in SHIFT:
            kind = n.rstrip("v").replace("32", "") if n not in ("srav", "dsrav") else n[:-1]
            double = n[0] == "d"
            by = f"({w(rs)} & {63 if double else 31})" if n[-1] == "v" else str(sa + 32 * n.endswith("32"))
            reads = (rs, rt) if n[-1] == "v" else (rt,)
            if double:
                value = f"{self.s(rt) if 'sra' in n else '(u64)' + d(rt)} {SHIFT[kind]} {by}"
                return self.set(rd, value, *reads)
            return self.set_word(rd, f"{'(s32)' if 'sra' in n else ''}{w(rt) if 'sra' not in n else '(' + w(rt) + ')'} {SHIFT[kind]} {by}", *reads)
        # memory
        if n in SIGNED_LOAD:
            how, kind = SIGNED_LOAD[n]
            return Step(f"{self.d(rt)} = (u64)(s64)({kind}){self.load(i, how)};" if rt else f"(void){self.load(i, how)};", S, T)
        if n in PLAIN_LOAD:
            return Step(f"{self.d(rt)} = {self.load(i, PLAIN_LOAD[n])};" if rt else f"(void){self.load(i, PLAIN_LOAD[n])};", S, T)
        if n in STORE:
            how, kind = STORE[n]
            return Step(self.store(i, how, f"({kind}){d(rt)}"), S | T)
        if n == "lq":
            return Step(f"r{rt}.q = {self.load(i, 'LQ')};" if rt else "", S, T)
        if n == "sq":
            return Step(self.store(i, "SQ", f"r{rt}.q" if rt else "(u128)0"), S | T)
        if n == "lwc1":
            return Step(f"f{rt}.u = {self.load(i, 'LW')};", S, T << FLOAT)
        if n == "swc1":
            return Step(self.store(i, "SW", f"f{rt}.u"), S | T << FLOAT)
        if n in ("lwl", "lwr", "ldl", "ldr"):
            return Step(f"{d(rt)} = ee::{n}({d(rt)}, {self.address(i)});" if rt else "", S | T, T)
        if n in ("swl", "swr", "sdl", "sdr"):
            return Step(f"ee::{n}({self.address(i)}, {w(rt) if n[1] == 'w' else d(rt)});", S | T)
        if n == "lqc2":
            return Step(f"c.vf[{rt}].q = LQ({self.address(i)});" if rt else "", S)
        if n == "sqc2":
            return Step(self.store(i, "SQ", f"c.vf[{rt}].q"), S)
        # multiply, divide and their registers
        kind, pipe = (n[:-1], 1) if n.endswith("1") else (n, 0)
        if kind in ("mult", "multu", "madd", "maddu"):
            call = f"ee::{kind}(c, {w(rs)}, {w(rt)}, {pipe})"
            return Step(f"{d(rd)} = {call};" if rd else f"{call};", S | T, D)
        if kind in ("div", "divu"):
            return Step(f"ee::{kind}(c, {w(rs)}, {w(rt)}, {pipe});", S | T)
        if kind in ("mfhi", "mflo", "mfsa"):
            return self.set(rd, f"c.{n[2:]}")
        if kind in ("mthi", "mtlo", "mtsa"):
            return Step(f"c.{n[2:]} = {d(rs)};", S)
        if n in ("mtsab", "mtsah"):
            top, bits = (15, 8) if n == "mtsab" else (7, 16)
            return Step(f"c.sa = (({w(rs)} ^ {i.uimm}u) & {top}) * {bits};", S)
        # coprocessors
        if n == "mfc1":
            return Step(f"{d(rt)} = ee::sx(f{rd}.u);" if rt else "", D << FLOAT, T)
        if n == "mtc1":
            return Step(f"f{rd}.u = {w(rt)};", T, D << FLOAT)
        if n in ("cfc2", "mfc0"):
            return self.set_word(rt, f"ps2_cfc2(c, {rd})" if n == "cfc2" else f"ps2_mfc0({rd})")
        if n == "ctc2":
            return Step(f"ps2_ctc2(c, {rd}, {w(rt)});", T)
        if n == "qmfc2":
            return Step(f"r{rt}.q = c.vf[{rd}].q;" if rt else "", 0, T)
        if n == "qmtc2":
            return Step(f"c.vf[{rd}].q = {f'r{rt}.q' if rt else '0'};" if rd else "", T)
        if n.endswith(".s") or n == "cvt.s.w":
            reads = D << FLOAT | (0 if n in FPU_ONE else T << FLOAT)
            if n == "sqrt.s":
                reads = T << FLOAT
            fd, fs, ft = sa, rd, rt
            a, b = f"f{fs}.f", f"f{ft}.f"
            result = FLOAT_OP[n].format(a=a, b=b, c="c.condition")
            if n in FPU_NO_RESULT:
                return Step(result, reads)
            return Step(f"f{fd}.{'u' if n in ('cvt.w.s', 'mov.s', 'neg.s') else 'f'} = {result};", reads, 1 << fd + FLOAT)
        if n[0] == "v":
            text = self.vector(i)
            return Step(text) if text is not None else Step(f"ps2_unimpl(c, {a:#x}, {i.word:#010x});", sync=True)
        if n in WIDE:
            reads = (S if rs else 0) | T
            values = ", ".join(f"r{r}.q" if r else "(u128)0" for r in (rs, rt))
            call = f"ee::{n}(c)" if n in ("pmfhi", "pmflo") else f"ee::{n}({'c, ' if n in ('qfsrv', 'pmulth') else ''}{values})"
            return Step(f"r{rd}.q = {call};" if rd else f"{call};", 0 if n in ("pmfhi", "pmflo") else reads, D)
        # what the system sees
        if n in ("ei", "di"):
            return Step("ps2_interrupts_on(c);" if n == "ei" else "ps2_interrupts_off();", sync=n == "ei")
        if n == "mtc0":
            return Step("", T)
        if n in ("syscall", "break"):
            return Step(f"ps2_{n}(c, {a:#x});", sync=True)
        return Step(f"ps2_unimpl(c, {a:#x}, {i.word:#010x});", sync=True)

    # VU0's instructions: the lanes and the registers are in the word
    def vector(self, i):
        lanes, ft, fs, fd = i.word >> 21 & 15, i.rt, i.rd, i.sa
        n, a, b = i.name[1:], f"c.vf[{fs}]", f"c.vf[{ft}]"
        if n in ("nop", "waitq"):
            return ""
        # the four-lane ones: of two registers, or of a register and one number for all lanes (a lane, Q or I)
        op = re.fullmatch(r"(add|sub|mul|madd|msub|max|mini)(a?)([xyzwqi]?)", n)
        if op:
            kind, accumulator, one = op.groups()
            right = {"": f"{b}.v", "q": "ee::all(c.vq)", "i": "ee::all(c.vi_i)"}.get(one) or f"ee::all({b}.f[{'xyzw'.index(one)}])"
            value = {"add": "ee::add({0}, {1})", "sub": "ee::sub({0}, {1})", "mul": "ee::mul({0}, {1})", "max": "ee::larger({0}, {1})",
                     "mini": "ee::smaller({0}, {1})", "madd": "ee::add(c.vacc.v, ee::mul({0}, {1}))",
                     "msub": "ee::sub(c.vacc.v, ee::mul({0}, {1}))"}[kind].format(f"{a}.v", right)
            return self.lanes("c.vacc" if accumulator else f"c.vf[{fd}]" if fd else None, lanes, value)
        if n == "opmula":
            return self.lanes("c.vacc", 14, f"ee::mul(ee::yzx({a}.v), ee::zxy({b}.v))")
        if n == "opmsub":
            return self.lanes(f"c.vf[{fd}]" if fd else None, 14, f"ee::sub(c.vacc.v, ee::mul(ee::yzx({a}.v), ee::zxy({b}.v)))")
        to = b if ft else None
        if n in ("move", "mr32", "abs"):
            return self.lanes(to, lanes, {"move": "{0}", "mr32": "ee::turned({0})", "abs": "ee::magnitude({0})"}[n].format(f"{a}.v"))
        fixed = re.fullmatch(r"(ftoi|itof)(\d+)", n)
        if fixed:
            return self.lanes(to, lanes, f"ee::{'to' if fixed[1] == 'ftoi' else 'from'}_fixed<{fixed[2]}>({a}.v)")
        top, bottom = f"{a}.f[{lanes & 3}]", f"{b}.f[{lanes >> 2}]"
        if n in ("div", "sqrt", "rsqrt"):
            return f"c.vq = ee::{n}({bottom if n == 'sqrt' else f'{top}, {bottom}'});"
        if n == "clipw":
            return f"ee::clip(c, {a}, {b}.f[3]);"
        if n == "lqi":
            return self.lanes(to, lanes, f"VF{{LQ(ee::vu_data(c.vi[{fs}]))}}.v") + (f" c.vi[{fs}]++;" if fs else "")
        if n == "sqi":
            return f"SQ(ee::vu_data(c.vi[{ft}]), {a}.q);" + (f" c.vi[{ft}]++;" if ft else "")
        if n in ("callms", "callmsr"):
            return ""                       # the one microprogram this game starts leaves nothing that anything reads
        return None

    @staticmethod
    def lanes(to, lanes, value):
        return f"ee::put<{lanes}>({to}, {value});" if to and lanes else ""

    # ---- the function
    def condition(self, i):
        n, d = i.name[:-1] if i.name in LIKELY else i.name, self.d
        if n in ("beq", "bne"):
            if i.rs == i.rt:
                return ("true" if n == "beq" else "false"), 0
            a, b = (i.rs, i.rt) if i.rs else (i.rt, i.rs)
            return f"{d(a)} {'==' if n == 'beq' else '!='} {d(b)}", 1 << a | 1 << b
        if n in ZERO_TESTS:
            return f"{self.s(i.rs)} {ZERO_TESTS[n]} 0", 1 << i.rs
        if n in ("bc1t", "bc1f"):
            return f"{'' if n == 'bc1t' else '!'}c.condition", 0
        fixed = {"bc0t": "true", "bc0f": "false", "bc2t": "false", "bc2f": "true"}      # DMA done: always. VU0 busy: never
        if n in fixed:
            return fixed[n], 0
        sys.exit(f"branch {i.name} is not translated")

    def call(self, addr):
        return f"F_{addr:08x}(c);" if addr in self.entries else f"ps2_call(c, {addr:#x});"

    def leaders(self):
        found = {self.entry, *self.labels}
        for a in self.reached:
            i = self.p.at(a)
            if i.name not in CONTROL or a + 4 not in self.reached:
                continue
            if i.name not in ("j", "jr", "jal", "jalr"):
                found.add(target(i, a))
            if i.name == "j":
                found.add(target(i, a))
        # a jump into the slot of another: the slot stands alone there, and the code after it is a block
        for a in list(found):
            if a in self.reached and a - 4 in self.reached and self.p.at(a - 4).name in CONTROL:
                found.add(a + 4)
        return {a for a in found if a in self.reached}

    def blocks(self):
        """[(address, steps, ways out)]; a way out is (condition or None, kind, where)"""
        heads, out, done = self.leaders(), [], set()
        todo = sorted(heads)
        while todo:
            a = head = todo.pop(0)
            if head in done:
                continue
            done.add(head)
            steps, ways = [], []

            def go(to, src=None):
                """a way to `to`: a block here, else the function there"""
                if to in self.reached:
                    if to not in heads:
                        heads.add(to)
                        todo.append(to)
                    if src is None or to > src:
                        return ("to", to)
                    return ("idle" if to in self.p.idle else "back", to)
                return ("leave", to)

            while True:
                if a != head and a in heads or a not in self.reached:
                    ways.append((None, *go(a)))
                    break
                i = self.p.at(a)
                if i.name not in CONTROL:
                    steps.append(self.step(a))
                    a += 4
                    continue
                slot = self.step(a + 4)
                if i.name in ("jal", "jalr"):
                    link = self.set(31 if i.name == "jal" else i.rd, f"{a + 8:#x}u")
                    if i.name == "jal":
                        call = Step(self.call(target(i, a)), sync=True)
                        steps += [link, slot, call]
                    else:
                        steps += [Step(f"to = {self.w(i.rs)};", 1 << i.rs), link, slot, Step("ps2_call(c, to);", sync=True)]
                        self.computed = True
                    a += 8
                elif i.name == "jr":
                    if i.rs == 31:
                        steps.append(slot)
                        ways.append((None, "return", 0))
                    else:
                        steps += [Step(f"to = {self.w(i.rs)};", 1 << i.rs), slot]
                        self.computed = True
                        ways += [("case", *go(x)) for x in self.labels] + [(None, "computed", 0)]
                    break
                elif i.name == "j":
                    steps.append(slot)
                    ways.append((None, *go(target(i, a), a)))
                    break
                else:
                    if "al" in i.name:
                        sys.exit(f"branch {i.name} is not translated")
                    text, reads = self.condition(i)
                    if i.name in LIKELY:            # the slot belongs to the jump alone
                        ways += [((text, reads, slot), *go(target(i, a), a)), (None, *go(a + 8))]
                    elif text == "true":
                        steps.append(slot)
                        ways.append((None, *go(target(i, a), a)))
                    else:
                        # tested before the slot runs; a variable is needed only if the slot changes what is tested
                        if slot.writes & reads or slot.sync or "c.condition" in text and self.p.at(a + 4).name.startswith("c."):
                            steps += [Step(f"go = {text};", reads), slot]
                            self.flag = True
                            text, reads = "go", 0
                        else:
                            steps.append(slot)
                        ways += [((text, reads, None), *go(target(i, a), a)), (None, *go(a + 8))]
                    break
            out.append((head, steps, ways))
            todo.sort()
        return sorted(out, key=lambda b: b[0])

    @staticmethod
    def dirty_masks(blocks):
        """for each block, the registers that may be newer than the context at its beginning"""
        at = {b[0]: 0 for b in blocks}
        changed = True
        while changed:
            changed = False
            for head, steps, ways in blocks:
                now = at[head]
                for s in steps:
                    now = 0 if s.sync else now | s.writes
                for cond, kind, to in ways:
                    if kind not in ("to", "back", "idle"):
                        continue
                    out = now | (cond[2].writes if isinstance(cond, tuple) and cond[2] else 0)
                    out = 0 if kind == "idle" or isinstance(cond, tuple) and cond[2] and cond[2].sync else out
                    if out & ~at[to]:
                        at[to] |= out
                        changed = True
        return at

    def lines(self):
        self.computed = self.flag = False
        blocks = self.blocks()
        dirty = self.dirty_masks(blocks)

        # backwards: what is read before it is written. Storing a register reads it.
        live = {b[0]: 0 for b in blocks}

        def way_reads(cond, kind, to, now):
            """(mask read by going this way, given `now` = newer than the context)"""
            slot = cond[2] if isinstance(cond, tuple) else None
            after = now if not slot else 0 if slot.sync else now | slot.writes
            need = live[to] if kind in ("to", "back") else 0
            need |= after if kind in ("back", "leave", "return", "computed", "idle") else 0
            if slot:
                need = slot.reads | (now if slot.sync else need & ~slot.writes)
            return need | (cond[1] if isinstance(cond, tuple) else 0)

        changed = True
        while changed:
            changed = False
            for head, steps, ways in reversed(blocks):
                now, before = dirty[head], []
                for s in steps:
                    before.append(now)
                    now = 0 if s.sync else now | s.writes
                need = 0
                for way in ways:
                    need |= way_reads(*way, now)
                for s, was in zip(reversed(steps), reversed(before)):
                    need = s.reads | (was if s.sync else need & ~s.writes)
                if need & ~live[head]:
                    live[head] |= need
                    changed = True

        used = 0

        def names(mask):
            nonlocal used
            used |= mask
            return [n for n in range(1, 64) if mask >> n & 1]

        def one(n, store):
            if n >= FLOAT:
                return f"c.f[{n - FLOAT}].u = f{n - FLOAT}.u;" if store else f"f{n - FLOAT}.u = c.f[{n - FLOAT}].u;"
            here, there = (f"r{n}.q", f"c.r[{n}].q") if self.wide >> n & 1 else (f"r{n}", f"c.r[{n}].d[0]")
            return f"{there} = {here};" if store else f"{here} = {there};"

        def put(mask):
            return "".join(one(n, True) + " " for n in names(mask))

        def take(mask):
            text = "".join(" " + one(n, False) for n in names(mask))
            return text + (" FRAME" if mask >> 29 & 1 else "")

        def emit(s, now, after):
            nonlocal used
            used |= s.reads | s.writes
            return f"    {put(now)}{s.text}{take(after)}" if s.sync else f"    {s.text}"

        def leave(kind, to, now, following):
            if kind == "to":
                return "" if to == following else f"goto L_{to:x};"
            if kind == "back":
                stored = put(now)
                return f"if (g_irq_pending) {{ {stored}ps2_take_interrupts(c);{take(live[to])} }} goto L_{to:x};"
            if kind == "idle":
                return f"{put(now)}ps2_idle(c);{take(live[to])} goto L_{to:x};"
            return put(now) + {"return": "return;", "computed": "ps2_call(c, to); return;"}.get(kind, f"{self.call(to)} return;")

        out = []
        for k, (head, steps, ways) in enumerate(blocks):
            following = blocks[k + 1][0] if k + 1 < len(blocks) else None
            now, marks = dirty[head], []
            for s in steps:
                marks.append(now)
                now = 0 if s.sync else now | s.writes
            need = 0
            for way in ways:
                need |= way_reads(*way, now)
            text = []
            for s, was in zip(reversed(steps), reversed(marks)):
                if s.text:
                    text.append(emit(s, was, need))
                need = s.reads | (was if s.sync else need & ~s.writes)
            out.append(f"L_{head:x}:;")
            out += reversed(text)
            cases = "".join(f" case {to:#x}: {leave(kind, to, now, None)}" for cond, kind, to in ways if cond == "case")
            if cases:
                out.append(f"    switch (to) {{{cases} }}")
            for cond, kind, to in ways:
                if cond == "case":
                    continue
                if cond is None:
                    text = leave(kind, to, now, following)
                    if text:
                        out.append("    " + text)
                    continue
                test, reads, slot = cond
                used |= reads
                inner, then = "", now
                if slot:
                    then = 0 if slot.sync else now | slot.writes
                    inner = emit(slot, now, live[to] if kind in ("to", "back") else 0).strip() + " " if slot.text else ""
                out.append(f"    if ({test}) {{ {inner}{leave(kind, to, then, None)} }}")

        first = take(live[self.entry]).strip()
        kinds = {"u64": [], "GPR": [], "FPR": []}
        for n in names(used):
            kinds["FPR" if n >= FLOAT else "GPR" if self.wide >> n & 1 else "u64"].append(f"f{n - FLOAT}" if n >= FLOAT else f"r{n}")
        head = [f"    {t} {', '.join(v)};" for t, v in kinds.items() if v]
        if self.frame:
            head.append("    u8 *frame;")
        if self.computed:
            head.append("    u32 to;")
        if self.flag:
            head.append("    bool go;")
        frame = "frame = host((u32)" + self.d(29) + ");" if self.frame else ""
        start = blocks[0][0]
        jump = [] if start == self.entry else [f"    goto L_{self.entry:x};"]
        return [f"#define FRAME {frame}", "@", "{", "    if (g_irq_pending) ps2_take_interrupts(c);", *head, "    " + first, *jump, *out, "}", "#undef FRAME", ""]


def function(program, entry, labels, entries):
    if entry in program.replaced:
        return [f"void F_{entry:08x}(Ctx &c) {{ HLE_{program.replaced[entry]}(c); }}", ""]
    lines = Function(program, entry, labels, entries).lines()
    hook = program.hooked.get(entry)
    lines[lines.index("@")] = f"void F_{entry:08x}{'_orig' if hook else ''}(Ctx &__restrict c)"
    if hook:
        lines += [f"void HOOK_{hook}(Ctx &, void (*)(Ctx &));", f"void F_{entry:08x}(Ctx &c) {{ HOOK_{hook}(c, F_{entry:08x}_orig); }}", ""]
    return lines


def write(path, text):
    """a file that would not change keeps its time, and is not compiled again"""
    if not os.path.exists(path) or read(path) != text.encode():
        with open(path, "w") as f:
            f.write(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--elf", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    program = Program(args.elf, args.game)
    entries = program.entries()
    head = '#include "ee_ops.h"\n#include "funcs.h"\n#pragma clang diagnostic ignored "-Wparentheses"\n'
    parts, size = [[]], 0
    for entry, labels in entries.items():
        text = "\n".join(function(program, entry, labels, entries))
        if size > CHUNK:
            parts.append([])
            size = 0
        parts[-1].append(text)
        size += len(text)
    wanted = set()
    for k, part in enumerate(parts):
        wanted.add(f"code_{k:03d}.cpp")
        write(os.path.join(args.out, f"code_{k:03d}.cpp"), head + "\n".join(part))
    for name in os.listdir(args.out):
        if name.startswith("code_") and name not in wanted:
            os.remove(os.path.join(args.out, name))
    declared = [f"void F_{a:08x}(Ctx &c);" for a in entries] + [f"void HLE_{n}(Ctx &c);" for n in sorted(set(program.replaced.values()))]
    write(os.path.join(args.out, "funcs.h"), '#pragma once\n#include "ps2.h"\n' + "\n".join(declared) + "\n")
    rows = "\n".join(f"    {{{a:#x}, F_{a:08x}}}," for a in entries)
    write(os.path.join(args.out, "functable.cpp"),
          f'#include "funcs.h"\nconst FuncEntry g_functable[] = {{\n{rows}\n}};\nconst int g_functable_size = {len(entries)};\n')
    print(f"{len(entries)} functions in {len(parts)} files")


if __name__ == "__main__":
    main()
