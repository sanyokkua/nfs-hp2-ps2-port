# Game notes: Need for Speed: Hot Pursuit 2 (PlayStation 2)

Facts about this game for developers and AI agents. Causes and evidence: [how the port was made](../PORTING-hp2.md).

## The game

| | |
|---|---|
| Developer, publisher | EA Black Box, Electronic Arts ([reference](https://en.wikipedia.org/wiki/Need_for_Speed:_Hot_Pursuit_2)) |
| Year | 2002 |
| Engine | EA Black Box, `bWare` (porting kit: `docs/engines/nfs-blackbox.md`) |
| Original picture and speed | 512 x 448, of which a television shows 444 lines; 30 frames per second |
| Files on the disc | `SLUS_203.62` (the program), `NFSHP2/` (all data, movies and music), `NFSHP2/IRX253/STREAM.IRX` (the sound driver) |

The versions for other systems were made by another studio and are another game inside. Nothing here is valid for them.

## Supported discs

| Version | Works | Program | SHA-1 or SHA-256 of the program |
|---|---|---|---|
| USA, SLUS-20362, version 1.00 | yes | `SLUS_203.62` | SHA-1 `6397d4425d55056678ed5a405cc81542f7d4d2ee`, SHA-256 `7335b8ed479481082c648958f4b5be4da65b74d042d0ab2f5237df801eafacc2` |
| any other | not supported | | the installer refuses a disc whose program has another sum |

The SHA-1 of the whole USA disc image is `6a9335758f8faa1bd9e910eb4db40b5aa279e968` (the value in `.recomp.json`). The installer does not
check it.

How the installer recognises the disc: `installer/probe.py` reads the list of files with macOS's `bsdtar`. `SYSTEM.CNF`, the program and the
needed data files must be there, and the program must have the SHA-1 above. The installer's window accepts `.iso` files only.

## What is special in this game

- **Steps:** a race step takes the time that has passed, so 30 and 60 steps a second both work. Some places count steps instead; `steps.cpp`
  has them. Above 60 the renderer draws between two steps.
- **Recorded races:** the disc has five, for the title screen. The game checks a sum of its world at each step. The port checks that all
  five replay with no difference: `tools/demo_check.sh`.
- **Reset in a chase:** the game takes a car that was put back on the road for caught, however far the police are. The port keeps this. The
  setting Reset in a Chase can ask for a police car near (`steps.cpp`, `HOOK_JoyHandler_ResetCar`).
- **Saves:** one memory card, `saves/save.dat`. Leaving the game from the menus writes it as the game's own save would. During a race and
  in its pause menu it does not.
- **Easter eggs:** the game's codes 0 to 8, one row each in the settings menu. The game shows one look at a time.
- **Controller layouts:** a table of 53 lines at 0x2DD49C. The port writes its own table with the game's layouts and four with the triggers.
- **Languages:** the USA disc holds the texts of six languages.

## Traps

| What happens | Why | What to do |
|---|---|---|
| Two runs of a race differ in light and weather | Quick Race takes a sunny, overcast or sunset version at random | compare recorded races at the same steps (`HP2_SHOTSTEPS`) |
| A test in the background runs at about 15 pictures a second | macOS slows covered apps | `-NSAppSleepDisabled YES` |
| The names `CALL_HELICOPTER` and `CALL_ROAD_BLOCK` in `layouts.cpp` do not match the buttons | the two names are swapped; the numbers are right | L2 with Triangle calls the helicopter, R2 with Triangle the road block, as the game's own help says |
| The Debug page does not close | no key for it was found | F1, **Exit Game** |

## Addresses and hooks

Valid only for the program above. How we know: read in the code, seen in a run, or concluded. All hooks, with names and
addresses: `games/hp2/program.txt`. More addresses are in the fact sheets (`docs/clean-room/`).

| What | Address | How we know |
|---|---|---|
| `PrepareRealTimestep`, the length of a race step | 0x1A33F0 | read, and measured in runs |
| `VerifyDebugChecksums`, the check of a recorded race | 0x14E300 | read, and seen in runs |
| `ServiceResourceLoading`, loading a piece of a file | 0x199788 | read, and seen in runs |
| Table of controller layouts, 53 lines of 36 bytes | 0x2DD49C | read, and seen in runs |
| State of the player's progress, the content of the save | 0x2FC050 | read, and seen in runs |
| `SetInputMode`, what the player's input goes to | 0x1776B0 | read |

## Fixes

| Problem | Cause | Fix | More |
|---|---|---|---|
| Every save from the Options failed | the game first opens the save's folder as a file; the port refused | a folder opens for reading | [Saving](../PORTING-hp2.md#saving) |
| Races ran fast and by fits at 60 | the game rounds a short step up to 1/60 s | the step is evened out | [Races](../PORTING-hp2.md#races-at-the-right-speed) |
| Slow with smoke and fire | the GS's texture filter was computed in the shader | the graphics chip's own filter, cut to the GS's steps | [Smoke and fire](../PORTING-hp2.md#smoke-and-fire) |
| The map's line vanished with Anisotropic Filtering | the filter blurs a line one texel wide | flat drawing keeps the original sampling | [settings audit](../settings-audit-hp2.md#graphics) |
| Chrome Cars did nothing | the renderer did not read the game's blend for reflections | it reads it | [settings audit](../settings-audit-hp2.md#tweaks-other) |
| The brake on the left trigger was uneven | a table read the pressure one bit off | an own table | [The engine](../PORTING-hp2.md#the-engine) |
