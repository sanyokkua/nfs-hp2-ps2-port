# P2 fact sheet: the EE core (processor state, memory, floats, system calls)

Written 2026-12-24 before our code, by the session that writes the code. Tags as in P1.

## Memory
- HW 32 MB main memory at 0, mirrored at 0x2... and 0x3... (uncached) and in kseg0/kseg1 (0x8..., 0xA...). 16 KB scratchpad at 0x70000000: this game's stack lives there.
  VU memories at 0x11000000..0x1100FFFF. Hardware registers at 0x10000000 up and 0x12000000 up. 128-bit accesses ignore the address's low 4 bits.
- PORT Buffers of the port (frame lists, model data) sit in one block right behind main memory, up to 0x0FFFFFFF, reached by the game with ordinary addresses.
- Speed: nearly every access is main memory, then the stack in the scratchpad. These two are tested inline, the rest is one call.
- The DMA start registers, VIF1 FIFO (0x10005000), GIF FIFO (0x10006000) and GS privileged registers are what the game writes.

## Processor facts the program sees
- HW COP0 Count (register 9) runs at 294.912 MHz. Status bit 16 = interrupts enabled. PRId 0x2E20.
- HW MULT/DIV results as in the instruction manual; division by zero: quotient -1 or 1, remainder the dividend.
- HW VU0 control registers: 16 status, 17 MAC, 18 clip, 21 I, 22 Q, 27 CMSAR0, 29 VPU-STAT (idle = 0). vf0 = (0,0,0,1).
- GAME The one VU0 microprogram call has no effect that anything reads: counted, ignored.

## Floats: exact to the bit, or the recorded demos drift
- HW No NaN and no infinity: exponent 255 is an ordinary large number; results that overflow become the largest value. Denormals are zero in and out. Round toward zero.
  PORT Largest here is 0x7F7FFFFF (the EE has 0x7FFFFFFF); the demos pass with this.
- HW Add/subtract: before adding, the smaller operand loses its low (d-1) mantissa bits, d = exponent difference; from d = 25 on only its sign is left. Then exact, cut.
- HW Multiply: radix-4 Booth multiplier whose low partial products are cut. The product equals the exact one except that bit 15 can be off by one; it reaches the
  result only as a borrow when product bits 15..22 are all zero, and never when the second mantissa's low 16 bits are zero.
- HW Divide and square root: radix-2 SRT, 25 steps with carry-save remainder (IEEE ARITH 1995, DOI 10.1109/ARITH.1995.465363). The last digit is not corrected, so the
  result is the true one cut toward zero or one unit more. For 1/y and for roots this depends on one mantissa only: it can be tabulated.
- HW Division by zero gives the largest value with the operands' sign. Square root takes the magnitude.
- HW MADD/MSUB: the product rounded as MUL, then ADD.
- Public descriptions: the EE Core manual, PCSX2's soft-float notes. Golden data: the five recorded demos (18,327 world steps with checksums made on a PS2).
- FREE How it is computed. Arm has the round-toward-zero and flush-to-zero modes per thread: every thread that runs game code must set them.

## System
- HW System call number in v1 (negative = from an interrupt), arguments a0..a3, t0; result v0.
- GAME Used: 0x3C SetupThread, 0x3D SetupHeap, 0x3E EndOfHeap, 0x2F GetThreadId, 0x64/0x68 FlushCache, 0x74 SetSyscall, 0x7A/0x79 SifGetReg/SifSetReg,
  0x7C Deci2Call, 0x10/0x12 AddIntc/DmacHandler, 0x14..0x17 and 0x1A..0x1D enable/disable. One game thread.
- GAME The library looks for the kernel's system call table by scanning kernel memory for a handler it has just set: a table at 0x80010000 must hold what SetSyscall stores.
  Handlers copied into kernel memory cannot run; their system calls are answered by the runtime.
- PORT SifGetReg(4) = 0x70000 (I/O processor started). Deci2Call = -1.
- HW Interrupts 2 and 3 are the vertical blank's start and end, 59.94 a second. DMA interrupts by channel. A handler gets the cause in a0 and its argument in a1, runs with all
  registers saved, and does not nest. PORT It runs on the game's stack 0x400 below sp.
- PORT Loading: the segments of the ELF file, then the gamepad setups' table words, then the entry with sp = 0x01FFFF00.

## This game's fixes that live in the core today and move to games/hp2
- bAssertFail (0x250ac0): the log gets the expression, the file and the line.
- bSnd_LockChannels (0x2638a0; result 0xfffc = no free run of voices): asked from 0x273388..0x273468 it asserts and stops the game. A Mac loads faster than a PS2, so the
  menu's sounds may still be ending: wait up to 0.5 s with the driver's update (0x25f418) and ask again. The table of kept voices is at 0x322490 (48 bytes).

## Dropped
Windows parts, the site list and its accessors, comparing and counting builds, the software float mode for the web, test-only variables except the replay's.
