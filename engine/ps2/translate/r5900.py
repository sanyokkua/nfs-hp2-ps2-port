# SPDX-License-Identifier: MIT
"""Instruction decoder for the PS2's main processor, from the EE Core and VU instruction set manuals.

Each opcode map is written as in the manuals: rows of eight, '-' where there is no instruction."""
from collections import namedtuple
from functools import lru_cache


def _map(rows):
    return {i: n for i, n in enumerate(rows.split()) if n != "-"}


_MAJOR = _map("""
 - - j jal beq bne blez bgtz            addi addiu slti sltiu andi ori xori lui
 - - - - beql bnel blezl bgtzl          daddi daddiu ldl ldr - - lq sq
 lb lh lwl lw lbu lhu lwr lwu           sb sh swl sw sdl sdr swr cache
 - lwc1 - pref - - lqc2 ld              - swc1 - - - - sqc2 sd""")
_SPECIAL = _map("""
 sll - srl sra sllv - srlv srav         jr jalr movz movn syscall break - sync
 mfhi mthi mflo mtlo dsllv - dsrlv dsrav  mult multu div divu - - - -
 add addu sub subu and or xor nor       mfsa mtsa slt sltu dadd daddu dsub dsubu
 tge tgeu tlt tltu teq - tne -          dsll - dsrl dsra dsll32 - dsrl32 dsra32""")
_REGIMM = _map("""
 bltz bgez bltzl bgezl - - - -          - - - - - - - -
 bltzal bgezal bltzall bgezall - - - -  mtsab mtsah - - - - - -""")
_MMI = _map("""
 madd maddu - - plzcw - - -             - - - - - - - -
 mfhi1 mthi1 mflo1 mtlo1 - - - -        mult1 multu1 div1 divu1 - - - -
 madd1 maddu1 - - - - - -               - - - - - - - -
 pmfhl pmthl - - psllh - psrlh psrah    - - - - psllw - psrlw psraw""")
_MMI_SUB = {
    0x08: _map("""paddw psubw pcgtw pmaxw paddh psubh pcgth pmaxh   paddb psubb pcgtb - - - - -
                  paddsw psubsw pextlw ppacw paddsh psubsh pextlh ppach  paddsb psubsb pextlb ppacb - - pext5 ppac5"""),
    0x28: _map("""- pabsw pceqw pminw padsbh pabsh pceqh pminh      - - pceqb - - - - -
                  padduw psubuw pextuw - padduh psubuh pextuh -     paddub psubub pextub qfsrv - - - -"""),
    0x09: _map("""pmaddw - psllvw psrlvw pmsubw - - -               pmfhi pmflo pinth - pmultw pdivw pcpyld -
                  pmaddh phmadh pand pxor pmsubh phmsbh - -         - - pexeh prevh pmulth pdivbw pexew prot3w"""),
    0x29: _map("""pmadduw - - psravw - - - -                        pmthi pmtlo pinteh - pmultuw pdivuw pcpyud -
                  - - por pnor - - - -                              - - pexch pcpyh - - pexcw -"""),
}
_FPU = _map("""
 add.s sub.s mul.s div.s sqrt.s abs.s mov.s neg.s   - - - - - - - -
 - - - - - - rsqrt.s -                              adda.s suba.s mula.s - madd.s msub.s madda.s msuba.s
 - - - - cvt.w.s - - -                              max.s min.s - - - - - -
 c.f.s - c.eq.s - c.lt.s - c.le.s -                 - - - - - - - -""")


def _lanes(*names):
    return " ".join(n + lane for n in names for lane in "xyzw")


_VU = _map(_lanes("vadd", "vsub", "vmadd", "vmsub", "vmax", "vmini", "vmul") + """
 vmulq vmaxi vmuli vminii                           vaddq vmaddq vaddi vmaddi vsubq vmsubq vsubi vmsubi
 vadd vmadd vmul vmax vsub vmsub vopmsub vmini      viadd visub viaddi - viand vior - -   vcallms vcallmsr - -""")
_VU_WIDE = _map(_lanes("vadda", "vsuba", "vmadda", "vmsuba") + """
 vitof0 vitof4 vitof12 vitof15 vftoi0 vftoi4 vftoi12 vftoi15 """ + _lanes("vmula") + """ vmulaq vabs vmulai vclipw
 vaddaq vmaddaq vaddai vmaddai vsubaq vmsubaq vsubai vmsubai   vadda vmadda vmula - vsuba vmsuba vopmula vnop
 vmove vmr32 - - vlqi vsqi vlqd vsqd vdiv vsqrt vrsqrt vwaitq vmtir vmfir vilwr viswr   vrnext vrget vrinit vrxor""")

Insn = namedtuple("Insn", "name rs rt rd sa word")
Insn.uimm = property(lambda i: i.word & 0xFFFF)
Insn.simm = property(lambda i: (i.word & 0xFFFF) - ((i.word & 0x8000) << 1))

BRANCHES = frozenset("""beq bne blez bgtz bltz bgez bc1f bc1t bc0f bc0t bc2f bc2t
 beql bnel blezl bgtzl bltzl bgezl bc1fl bc1tl bc0fl bc0tl bc2fl bc2tl bltzal bgezal bltzall bgezall""".split())
LIKELY = frozenset(n for n in BRANCHES if n.endswith("l") and n not in ("bltzal", "bgezal"))
JUMPS = frozenset(("j", "jal", "jr", "jalr"))
CONTROL = BRANCHES | JUMPS


def _condition_branch(unit, rt):
    return f"bc{unit}" + ("f", "t", "fl", "tl")[rt & 3]


def _name(word):
    major, sub, rs, rt, sa = word >> 26, word & 63, word >> 21 & 31, word >> 16 & 31, word >> 6 & 31
    if word == 0:
        return "nop"
    if major == 0x00:
        return _SPECIAL.get(sub)
    if major == 0x01:
        return _REGIMM.get(rt)
    if major == 0x1C:
        return _MMI_SUB[sub].get(sa) if sub in _MMI_SUB else _MMI.get(sub)
    if major == 0x10:
        if rs == 0x10:
            return {0x18: "eret", 0x38: "ei", 0x39: "di"}.get(sub)
        return _condition_branch(0, rt) if rs == 8 else {0: "mfc0", 4: "mtc0"}.get(rs)
    if major == 0x11:
        if rs == 0x10:
            return _FPU.get(sub)
        if rs == 0x14:
            return "cvt.s.w" if sub == 0x20 else None
        return _condition_branch(1, rt) if rs == 8 else {0: "mfc1", 2: "cfc1", 4: "mtc1", 6: "ctc1"}.get(rs)
    if major == 0x12:
        if rs & 0x10:
            return _VU_WIDE.get(sa << 2 | sub & 3) if sub >= 0x3C else _VU.get(sub)
        return _condition_branch(2, rt) if rs == 8 else {1: "qmfc2", 2: "cfc2", 5: "qmtc2", 6: "ctc2"}.get(rs)
    return _MAJOR.get(major)


@lru_cache(maxsize=None)
def decode(word):
    return Insn(_name(word) or "unknown", word >> 21 & 31, word >> 16 & 31, word >> 11 & 31, word >> 6 & 31, word)


def target(insn, pc):
    """where a branch or a direct jump at pc goes"""
    if insn.name in ("j", "jal"):
        return (pc + 4) & 0xF0000000 | (insn.word & 0x3FFFFFF) << 2
    return pc + 4 + insn.simm * 4 & 0xFFFFFFFF
