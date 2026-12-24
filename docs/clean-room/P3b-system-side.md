# P3b fact sheet: the I/O processor's kernel, the disc, the memory card, the pads, DMA

Written 2026-12-24 before our code, by the session that writes the code. Tags as in P1. Public descriptions: ps2sdk's headers, ps2tek.

## The sound driver's processor (IOP)
- GAME One module runs on it: STREAM.IRX, translated ahead of time for the address 0x60000. Its entry gets priority 8 and a 16 KB stack; it starts an RPC thread
  (priority 30, server 0x12345) and a sound thread (29) and a timer of 16,665 us. Everything else the game loads there only has to seem loaded.
- HW An IRX is an ELF of type 0xFF80. Segment 0x70000080 is .iopmod: +4 entry, +8 gp, +12 size of the code. Relocations without symbols, relative to the load address:
  2 a word, 4 a 26-bit jump, 5/6 high and low halves (the high ones wait for their low one), 0/7 nothing.
- HW Import table in the code: 0x41E00000, 0, version, 8 letters of the library's name, then pairs `jr ra` / `li zero, number`. The file's symbols name the stubs.
- HW Kernel calls: threads by priority (lower number first; among equals in turn), a thread runs until it waits or a stronger one is ready. ThreadParam: attributes, option,
  entry, stack size, priority. SemaParam: attributes, option, first count, most. Errors: unknown thread -407, semaphore -408, timer -151, interrupts already off -102.
- HW The clock is 36.864 MHz. A hard timer's handler returns its next period, 0 to stop. AllocSysMemory(kind 0 lowest, 1 highest, 2 at the address), in blocks of 256 bytes.
- HW SifRegisterRpc(data, server, function, buffer, _, _, queue); the queue's thread serves in SifRpcLoop: function(number, buffer, size) returns the answer's address.
- PORT The game's thread runs the processor itself for the length of a call when it is free: no two threads that wake each other (0.85 -> 0.14 ms a frame, 2026-11-14).
- PORT The driver's waits inside a call are tens of microseconds: up to 0.3 ms the clock is watched instead of sleeping.
- GAME The driver also reads the disc itself (sceCdRead, SCECdCallback 1 read, 4 seek) and writes the game's memory with SifSetDma {from, to, size, mode}.

## The game's side of the libraries
- GAME Of the libraries' functions 55 are called by the game; the rest need no answer. Loading modules gives 1, 2, 3...; an unknown RPC server's answer is zeros.
- HW sceCdRChain: {sector, count, address} until sector 0xFFFFFFFF. sceCdlFILE: sector, size. The clock: status, second, minute, hour, 0, day, month, year in BCD.
- GAME Files are asked for by their place on the disc, always relative to a search result: any layout of sectors will do.
- HW Pad: 32 bytes: 0, 0x79 (DualShock 2, pressures), buttons (0 = down) low and high, right x y, left x y, then 12 pressures: right left up down, triangle circle cross square,
  L1 R1 L2 R2. States: 6 ready. Mode table: 4 digital, 7 analog. Motors: byte 0 small on/off, byte 1 large.

## The memory card
- HW Every call starts a request, sceMcSync(1 = only ask, command*, result*) ends it: 1 done, 0 running, -1 none. Commands: 1 info, 2 open, 3 close, 5 read, 6 write, 11 make directory,
  13 list, 15 delete, 16 format, 17 unformat. Results: -2 not formatted, -3 full, -4 no entry, -5 denied, -7 too many files, -11 (this game's reading of) no card.
- HW A listing's entry, 64 bytes: created, changed (each: 0, second, minute, hour, day, month, year in 2 bytes, Japan's time), size, attributes (directory 0x8427, file 0x8497), +32 the name.
- GAME One directory, BASLUS-20362HP2, with the save of the same name (0x114E0 bytes) and icons. A new player's first calls: info, open -> -4, close of a file that is none -> -4.
- PORT The save is the file save.dat in the player's folder; the icons are taken and not kept. The card in port 1 is missing.

## DMA, VIF1, GS registers
- HW Channels at 0x10008000 VIF0, 9000 VIF1, A000 GIF, B000/B400 IPU, C000/C400/C800 SIF, D000 from and D400 to the scratchpad; +0 CHCR +10 MADR +20 QWC +30 TADR +40/50 ASR +80 SADR.
  CHCR: mode bits 2-3 (0 normal, 1 chain), 6 tag to VIF, 7 stop at a tag's interrupt, 8 start. Tags: 0 refe 1 cnt 2 next 3 ref 4 refs 5 call 6 ret 7 end. Bit 31 of an address: scratchpad.
- HW D_STAT 0x1000E010: low half finished (write 1 clears), high half masks (write 1 toggles). D_ENABLE is read at F520 and written at F590 (0x1201 at the start).
- HW VIFcodes: 01 STCYCL, 07 MARK, 20 STMASK 1 word, 30/31 STROW/STCOL 4, 4A MPG 2 per count, 50/51 DIRECT 4 per count, 60-7F UNPACK; bit 31 raises the interrupt when done.
- GAME The game waits on VIF1's interrupt and reads MARK for its render stages; what goes to the GS is never looked at (the renderer reads the lists before).
- HW GS CSR 0x12001000: 2 FINISH, 8 VSYNC (written 1 clears), bit 13 the field, 0x551B in bits 16-31. IMR 0x12001010.
