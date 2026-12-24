# The PlayStation 2 for a static recompilation

Everything of a PS2 port that knows no game. First used by `nfs-hp2-ps2-port` 0.3.0.

| Path | What |
|---|---|
| `translate/` | Python: the game's program (EE, `ee.py`) and its sound driver (IOP, `iop.py`) into C++ |
| `ps2.h`, `ee_core.cpp`, `ee_float.*`, `ee_ops.h`, `workers.*` | the processor's registers and memory, its floats bit by bit, system calls, threads, interrupts |
| `hardware.*`, `library.*`, `disc.*`, `memory_card.*`, `pads.h` | the hardware registers, Sony's library calls, the disc's files, the memory card, the pads |
| `iop.*`, `iop_sound.cpp`, `spu2.*`, `sound_out.*` | the second processor and the sound chip |
| `gif.h`, `vif.h`, `gs_layout.h` | the formats of what a game sends to the graphics chip |
| `metal/` | the renderer on Metal: scene, shadows, reflections, ambient occlusion, MSAA, SMAA, scaling, the picture's pacing |
| `tests/` | floats, library, picture, translators |

**The port gives:** `games/<id>/program.txt` (names, addresses, hooks), `settings.h` (the picture's settings), `texts.h`, the reader that
turns the game's own display lists into a `draw::Frame` (`metal/frame.h`), `pad_report` and `pad_motors` (`pads.h`), and the window
(`engine/src/mac/window.h`). There is no model of the GS's drawing: a game is drawn from its engine's lists, not from GS primitives.

Test switches keep the prefix of the first port (`HP2_NOAUDIO`, `HP2_GPUPARTS`, ...).
