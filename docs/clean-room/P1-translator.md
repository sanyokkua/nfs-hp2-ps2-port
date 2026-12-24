# P1 fact sheet: the translator (EE program and IOP sound driver)

Written 2026-12-24, before our code. One session read the old generator, wrote this sheet and then writes the new code from it: weaker than two
separate people, so the names and structure are checked by script afterwards. Tags: HW = the console, GAME = this game, PORT = must stay,
FREE = ours to design, DROP = not carried over.

## Input
- GAME The EE program is `SLUS_203.62` (USA v1.00, SHA-1 6397d442...), a 32-bit little-endian MIPS ELF; entry 0x100008. Code in `.text`; words that
  may point at code in `.rodata`, `.data`, `.sdata`.
- GAME The sound driver is `STREAM.IRX`, a relocatable IOP module (ELF type 0xFF80).
- PORT Two screens' constructors (0x1de568..0x1de6a4 and 0x1de6a8..0x1de788) need 128 bytes more stack for longer texts; the Europe v2.00 program has
  this. As a rule: in both ranges every stack-pointer adjustment grows by 0x80, and saves/restores of registers at sp+0x80 or higher move up by 0x80.
  21 words change. A program where these words are neither the small nor the large form must be refused.

## What must hold for the result
- HW A branch's condition and a register jump's target are read before the delay slot runs. A likely branch runs its slot only when taken.
  Link registers get the address after the slot. A slot can itself be a jump target: it then runs alone and goes on after the branch.
- HW 32-bit results are sign-extended to 64 bits. Register 0 stays 0. 128-bit registers: normal instructions change the low 64 bits only.
- PORT Interrupts are taken only at a function's entry and on a backward jump inside a function. The demos' checksums depend on it: these places stay.
- GAME Four loops only wait for an interrupt: heads 0x111d90, 0x111e00, 0x111f0c, 0x12f648. There the thread sleeps instead of spinning.
- HW/PORT A register jump: with `ra` it is a return; else a switch over the function's jump-table labels, any other target through the dispatcher.
- PORT Code that runs past a function's end continues in the next function. A branch out of a function is a call and then a return.
- PORT Before anything that can see the whole register context (a call, syscall, interrupt, return) the context is up to date; after it, registers are
  read again. Registers may live in locals between those points: the compiler cannot keep context fields in machine registers across stores to game memory.
- PORT Replaced functions: `HLE_<name>` instead of the body; `HOOK_<name>(ctx, original)` around the body. The list names them.
- HW The coprocessor-0 condition is "DMA done": always true. The VU0 busy condition is always false.
- HW sync, pref, cache and the conditional traps do nothing here. ei/di must reach the runtime.

## Finding functions
- Sure starts: the entry, every `jal` target, a data word that points at a stack-frame setup (`addiu sp,sp,-N`).
- Every stack-frame setup is a start: this compiler emits it only there.
- Addresses built with lui+addiu (callbacks, interrupt handlers) are starts if they look like an entry: a frame setup, or right after a return and its slot,
  or right after an unconditional jump when the code from there is a short body without a frame.
- `.rodata` holds jump tables and also vtables. A word there that points right after a jump at a frameless body is either: it must not split the function around it
  (that broke a memory-card function's switch), so it becomes an additional entry with its own copy of the body.
- Every branch must stay inside its function: a guessed start between a branch and its target is false; a far `j` is a tail call and makes a start.
- Data words that point inside a function are its jump-table labels.
- FREE The old generator also took starts from a symbol list of 8,696 names. Ours finds starts from the program alone; names are needed only for the
  replaced and hooked functions, so our list gives name and address. Check: every address reachable by pointer or call is an entry.

## Sound driver
- HW MIPS I. Relocation types 2 (word), 4 (jump), 5/6 (high/low pair), 0 and 7 nothing. Import tables start with 0x41E00000, 20 bytes of header, then pairs
  `jr ra` + ordinal.
- PORT Loaded at 0x60000. Any word can be a jump target. Threads are register sets that switch when an instruction budget is spent; the budget is counted
  at branches, by instructions passed. The exact counts decide when threads switch: keep them.
- PORT An import stub calls the runtime's kernel, which returns to ra. The runtime checks an FNV-1a hash of the relocated code.

## Dropped
The mode without register locals, the modes for untested memory access and its list of instructions, Europe and prototype program handling, the compile-and-compare tool.

## Interface while the runtime is still the old one
Emitted text uses the context's register fields, memory accessors, `op_*`/`FPU_*`/`VU_*`/`MMI_*` helpers, `funcs.h` and the function table as the runtime declares them.
P2 replaces these; they are interface, not design.

## Proof
Entries: ours against today's list, each difference explained. 5 demos with 0 differ. A race, menus, save and sound. Generation time and program size.

## Instructions the two programs use (counted by script)
EE: 431681 words, 190 kinds: addiu 57887, daddu 47305, lw 36260, nop 26847, ld 25628, jal 24018, sw 22750, sd 21832, beq 18748, lui 15725, lwc1 12819, jr 9205, swc1 9183, bne 7421, addu 7382, mtc1 5723, mul.s 4289, ori 4169, sll 3932, j 3196, mov.s 2733, lqc2 2699, andi 2380, slt 2361, add.s 2230, sub.s 2171, beql 2135, bnel 2045, sb 1990, lbu 1899, c.lt.s 1884, sqc2 1865, lhu 1718, lb 1694, lh 1585, mult 1571, sh 1492, cvt.s.w 1376, subu 1372, slti 1369, bc1f 1269, sltu 1097, or 1094, dsll32 1025, mfc1 1021, blez 914, sltiu 903, sra 817, ldl 760, ldr 760, sdl 700, sdr 700, jalr 690, xori 668, div.s 643, cvt.w.s 626, srl 622, dsra32 618, and 583, movn 563, bc1t 541, movz 499, bgez 490, bc1tl 437, c.le.s 423, bc1fl 378, xor 357, c.eq.s 340, vmul 336, bltz 334, daddiu 333, vaddz 331, vmulx 330, vaddy 330, sqrt.s 329, abs.s 319, neg.s 318, sq 308, dsll 302, qmfc2 298, lq 295, qmtc2 290, vsub 273, break 268, dsubu 231, vadd 221, mflo 199, vnop 183, dsrl32 174, syscall 168, pextlw 165, mfhi 159, sllv 156, max.s 145, div 130, mult1 109, min.s 106, divu 97, pcpyld 92, srlv 90, sync 82, bgtz 81, srav 79, bgezl 74, nor 69, vopmula 65, vopmsub 65, vwaitq 64, vrsqrt 62, vaddq 62, dsrl 57, pmaxw 52, vmove 48, cfc2 47, vmulax 46, vmadday 46, ctc2 45, vmaddw 45, vmaddaz 44, dsra 36, mfc0 31, bltzl 31, lwl 31, lwr 31, blezl 28, swl 28, swr 28, mflo1 27, mfhi1 24, pref 22, lwu 20, pcpyud 19, mtc0 18, mtlo 18, madd 17, prot3w 17, cache 17, bgtzl 16, pand 16, vsubx 15, pminw 15, ei 13, pextuw 13, vclipw 11, por 10, dsllv 9, pnor 9, bc0 8, pmulth 8, pmflo 8, pmfhi 8, psubb 8, dsrlv 6, vmuli 6, multu 6, vftoi0 5, di 4, div1 4, divu1 4, vaddx 4, vmini 4, vmax 4, dadd 3, mtsab 3, qfsrv 3, vaddw 3, eret 3, vmuly 2, vmaddz 2, vmulq 2, mtlo1 2, mfsa 2, pxor 2, pcpyh 2, psubw 2, add 1, vmulz 1, vabs 1, vadday 1, vaddaz 1, vdiv 1, vsqrt 1, pexew 1, pexcw 1, vcallmsr 1, vsqi 1, vlqi 1, mthi 1, mthi1 1, mtsa 1
