# P3a fact sheet: the sound chip (SPU2) and the driver library's calls (libsd)

Written 2026-12-24 before our code, by the session that writes the code. Tags as in P1. Public descriptions: psx-spx ("Sound Processing Unit"), ps2sdk's
libsd header for the numbers of the entries.

## What the game's sound driver uses
- GAME The driver (STREAM.IRX) reaches the chip only through libsd: Init, Set/GetParam, Set/GetSwitch, Set/GetAddr, Set/GetCoreAttr, ProcBatch, VoiceTrans and its
  status, BlockTrans (once, needs no answer), SetEffectAttr, ClearEffectWorkArea, SetTransIntrHandler.
- HW An entry number: bit 0 core, bits 1-5 voice, bits 8-15 register. Voice parameters 0-7: VOLL VOLR PITCH ADSR1 ADSR2 ENVX VOLXL VOLXR. Core parameters: 0x08 MMIX,
  0x09/0A MVOL, 0B/0C EVOL, 0D/0E AVOL, 0F/10 BVOL, 11/12 MVOLX (read only). Switches: 13 PMON, 14 NON, 15 KON, 16 KOFF, 17 ENDX (written: cleared), 18 VMIXL,
  19 VMIXEL, 1A VMIXR, 1B VMIXER. Addresses: 1C ESA, 1D EEA (the low 17 bits are ones), 20 SSA, 21 LSAX, 22 NAX. Core attributes: 2 effect on, 8 noise clock.
- HW A batch is a list of {u16 function, u16 entry, u32 value}: 1 2 3 set a parameter, switch, address; 11 12 13 (hex) get one. It returns the count.
- PORT Transfers are done at once; the channel's handler is then called as an interrupt with (channel, its argument). Status: always done.
- HW EffectAttr: {int core, mode, s16 depth left, depth right, int delay, feedback}, mode + 0x100 clears the work area.

## The chip
- HW 2 MB of sound memory, two cores of 24 voices, 48,000 samples a second.
- HW ADPCM block: 16 bytes, 28 samples. Byte 0: shift (low nibble; above 12 it acts as 9), filter (high nibble, 0-4) with weights 0 60 115 98 122 and 0 0 -52 -55 -60 in
  64ths of the last two samples. Byte 1: 1 the last block, 2 repeat, 4 loop start (sets LSAX). After a last block: ENDX, on at LSAX; without "repeat" the voice is silent.
- HW Four samples are weighed by the 512-entry Gaussian table (psx-spx), index from the counter's bits 4-11; each product is cut to 16 bits by itself.
  The pitch is 4.12, at most 0x3FFF; with PMON it is scaled by the voice before: pitch * (out + 0x8000) >> 15.
- HW Envelope: a rate of 7 bits is shift << 2 | step. The level moves by (7 - step) or -(8 - step), shifted left by 11 - shift, once in 2^(shift - 11) samples. Exponential
  rise: four times slower above 0x6000. Exponential fall: the step in proportion to the level. Attack ADSR1 8-14, exponential bit 15; decay bits 4-7 (always exponential) down
  to (bits 0-3 + 1) << 11; sustain ADSR2 6-12, fall bit 14, exponential bit 15; release bits 0-4, exponential bit 5.
- HW A volume with bit 15 clear is a 15-bit number doubled; with it set a sweep with the same rates: bit 14 exponential, 13 fall, 12 negative.
- HW Noise: a 16-bit shift register, new bit = 15 ^ 12 ^ 11 ^ 10 ^ 1, clocked by a timer: minus (step + 4) a sample, plus 0x20000 >> shift (twice at most) when below zero.
- HW Mix, a core: voices to dry (VMIXL/R) and wet (VMIXEL/ER), each cut to 16 bits; MMIX lets through 0x800/0x400 dry left/right, 0x200/0x100 wet, 8/4 the outside input dry,
  2/1 wet. Core 0's output is core 1's outside input, times BVOL. The effect's output times EVOL is added, then the master volume.
- HW The effect is the PS1's reverb formula (psx-spx) at 24 kHz in its work area; a register counts 8 bytes. Ten presets with their area sizes (psx-spx has their values).
  libsd fits echo and delay to its delay and feedback arguments.
- PORT Input to the effect: the mean of two samples; output between the last two results. The work area is the core's own buffer, not sound memory.
- PORT ENVX is 1 right at the key-on: the driver takes 0 for a voice that has ended, and the host asks for samples up to 10 ms later.
- PORT Not there: the chip's interrupt address, and sound fed as plain samples (this game uses neither).
- FREE Everything about how it is written. Check: the same register trace of a race gives the same samples as the version before.

## Result, 2026-12-24
Two races' register traces and 60,000 made-up register writes, played by the version before and by ours: 17.7 million samples and 2.4 million register values, none differs.
