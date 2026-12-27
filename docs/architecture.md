# Architecture

How the port works. Building it: [Development](development.md). Facts about one game: [game notes](games/hp2.md).

## In short

The game's program was written for the PlayStation 2's processor, the Emotion Engine (EE). The installer translates it once, on the player's
Mac, into C++ and compiles it with Apple's compiler. A second small program, the sound driver for the console's I/O processor (IOP), is
translated the same way. The runtime in `engine/ps2/` answers what both ask of the console: system calls, files, the memory card, pads and the
sound chip. The drawing of the console's graphics chip (GS) is not imitated: the port reads the game's own drawing lists and draws them with Metal.
Hand-written code in `games/hp2/` changes only what a Mac needs. The game's arithmetic follows the EE's rules, which are not the usual ones,
so the disc's recorded races play back exactly.

## From your disc to the app

Once, when the player installs:

```mermaid
flowchart LR
    ISO["disc image<br/>(PlayStation 2)"] -->|"check, copy"| GAME["the disc's files"]
    GAME -->|"SLUS_203.62"| EE["ee.py"]
    GAME -->|"STREAM.IRX"| IOP["iop.py"]
    EE --> SRC["the programs as C++"]
    IOP --> SRC
    SRC --> CLANG["clang<br/>(Command Line Tools)"]
    KIT["from the installer: runtime, renderer,<br/>settings menu as source, SDL"] --> CLANG
    CLANG --> APP["the app"]
```

The download holds no translated code. The app's icon is drawn by the port (`mac/icon/`).

## While you play

```mermaid
flowchart TB
    INPUT["controller, keyboard"] --> WIN["main thread:<br/>window, input"]
    WIN --> CODE["game thread:<br/>the game's program and hand-written parts"]
    CODE --> SYS["system: files, memory card, pads"]
    CODE -->|"drawing lists as a frame"| GFX["renderer thread:<br/>Metal, settings menu"]
    CODE --> DRV["sound driver thread:<br/>STREAM.IRX"]
    DRV --> SND["sound thread:<br/>the sound chip, SDL"]
    WIN -->|"keys for the settings menu"| GFX
    GFX --> SCREEN["screen"]
```

One more thread gives the 59.94 vertical blanks a second that the game counts, and one prepares tables for the arithmetic at the start. The
game thread reads the drawing lists itself.

## Parts

| Part | Where | What it does |
|---|---|---|
| Translator | `engine/ps2/translate/` | Python. Each function of the game's program becomes a C++ function on the EE's registers and 32 MB of memory. The sound driver becomes C++ page by page |
| System | `engine/ps2/` (`ee_core`, `hardware`, `library`, `disc`, `memory_card`, `iop`) | registers, interrupts, system calls, Sony's libraries, files |
| Arithmetic | `engine/ps2/ee_float.*` | the EE's floating-point numbers, bit by bit |
| Graphics | `games/hp2/draw/`, `engine/ps2/metal/` | the first reads the game's drawing lists into a frame; the second draws a frame |
| Sound | `engine/ps2/spu2.*`, `sound_out.*` | the sound chip in software, played through SDL |
| Window and input | `engine/src/mac/`, `games/hp2/controls.cpp`, `layouts.cpp` | window, keys, controllers, vibration, the player's folder |
| Menus and race time | `games/hp2/menus.cpp`, `race_time.cpp`, `steps.cpp` | Exit in the main menu; races at an even, right speed |
| Settings menu | `overlay/`, `games/hp2/options.cpp` | the rows of this game are in `options.cpp` |
| Installer | `installer/`, `mac/` | disc check, copy, translation, build, update, remove |

The files listed in `kit.lock` are the porting kit's and are not changed here. Each port names the version of the kit it uses.

### Hooks

`games/hp2/program.txt` lists what the translator cannot see. A `hook` line names a function of the game and its address. The translator then
sends the game's calls through the C++ function `HOOK_<name>`, which can call the original. A `replace` line gives a function of Sony's
libraries to the runtime. An `idle` line marks a loop that only waits: for the vertical blank, the renderer or the next step.

## Different from the console

- Above 60 pictures a second the race still takes 60 steps a second. The renderer draws the pictures between two steps.
- The race's step is evened out (`engine/src/mac/even_step.h`), so the race runs at the right speed at 60.
- Files load without the pace of the console's drive.
- The picture can be wider and finer, with more scenery. The menus stay 4:3.
- The lists are drawn, not the GS's memory. A game that uses the GS in another way needs its own reader.
