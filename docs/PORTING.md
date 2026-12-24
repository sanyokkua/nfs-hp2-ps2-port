# How the port was made

Step by step, with what was checked at each step. For the shape of the repository and the build, see the README.

## The disc
`SLUS_203.62` SHA-1 `6397d4425d55056678ed5a405cc81542f7d4d2ee`, SHA-256
`7335b8ed479481082c648958f4b5be4da65b74d042d0ab2f5237df801eafacc2`. The game folder (`HP2_DATA`): `NFSHP2/` as on the disc and
`data/SLUS_203.62` (`mac/copy_disc.py`; for developers `game/extracted`, `tools/install_disc.sh`).

## Dates
| When | What |
|---|---|
| 2026-11-18 | 0.1.0: the game in a Mac window; an installer that builds it on the player's Mac |
| 2026-11-19 | 0.2.0: the PS2's own menus, the settings in a menu over the game, one memory card |
| 2026-12-24 | 0.3.0: the porting kit's menu and installer, every part of the engine written anew, Metal, even race speed |

## The check that guards every step
`tools/demo_check.sh <hp2_headless>`: the game's 5 recorded demo races replay with 0 differing world checksums (5125, 3125, 3170, 3927 and
2980 steps, 18,327 together). Switches: `HP2_KEYSCRIPT` (frame-timed keys through the first screens), `HP2_DEMOREPLAY=n`, `HP2_DEMOQUIT=1`.

## The installer
- The DMG holds `NFS Hot Pursuit 2 Installer.app` with a kit: the engine's sources (no generated code), SDL3, headers, licences. On the
  player's Mac the disc is checked (SHA-1), the program is translated by the Command Line Tools' Python and compiled with their clang.
  From an ISO to the game on an M1 Pro: 29 s; Rebuild 31 s.
- `tests/dmg_no_game_code.sh` looks in the DMG for the disc's files (names, SHA-256), translated code, 256 pieces of the program, and this
  Mac's paths; `tests/test_dmg_contents.py` proves that it finds each of them.

## Own engine (0.3.0)
Part by part: a fact sheet of what the console, the game and the players' files force (`docs/clean-room/`), then code written from the
sheet, then the demo check. One session read the code before, wrote the sheets and the new code, which is weaker than two people.
- **Translators, processor, sound chip, disc, memory card** (`engine/ps2/`): sheets P1 to P3.
- **Settings, texts, menus, race time** (`games/hp2/`): sheet P4. `hp2.ini` of 0.2.0 is read as before (`games/hp2/tests/settings_0.2.ini`).
- **Picture on Metal** (`engine/ps2/metal/`): sheet P5a. Against the Vulkan renderer before it, at equal steps of the demos, the mean
  difference is 0.03 to 0.4 of 255. Everything at its maximum: 21.8 pictures a second before, 90.8 now (`docs/settings-audit.md`).
- **Display-list reader** (`games/hp2/draw/`): sheet P5b.
- **Window, controls, layouts** (`engine/src/mac/window.cpp`, `games/hp2/controls.cpp`, `layouts.cpp`): sheet P6. The four layouts with the
  triggers brake evenly over the trigger's whole way; the steering setting works per player.

## Saving (0.3.0)
Before a save the game opens the save's folder for reading, by its bare name, to see that it is there; only on "no such entry" does it make
one. The new memory card refused that open and also said that the folder existed, so every save from the Options, and Autosave, ended in
"The game could not be saved" (the save written on quitting goes another way and worked). A folder now opens for reading
(`engine/ps2/tests/library_test.cpp`). Checked in the game: Save on an empty card and over a save, Load, Autosave on and off, still on after a
restart. Not checked: the save Autosave makes after a finished event (it goes through the same code).

## Races at the right speed, smoke and fire (0.3.0)
- **Slow with much smoke and fire.** The first renderer's fragment shader did the GS's texture filter itself, in integers, up to 8 texel reads a pixel. In
  a forest fire (Scenic Drive) the scene took 36 to 54 ms and a race fell from 60 to 26 FPS. Now the GPU's filter reads the texture and
  the result is cut to the GS's 1/255 steps; the exact way stays where a step decides something (the alpha test's edge, the sphere map).
  Alternate frames of the same race (`HP2_PERFAB=1`, `HP2_ABFRAG=<old shader>`), new and old ms: 7.3 and 32.2, 8.3 and 14.5, 13.7 and
  34.4, 5.5 and 19.5, 3.0 and 6.5. Pixels: 94.3 % the same, 5.5 % off by 1 of 255, none by more than 5.
- **Forward and back.** `PrepareRealTimestep` makes a race's step from the main loop's last turn and rounds a short one up to 1/60 s. At
  30 FPS no turn is short; at 60 every second one is, by a hair (12 ms, then 21), so the race ran 3 to 8 % fast, by fits.
  `even_step.h`: the mean of the last eight turns, balanced against what the game took of the time that passed. The game counts the
  EE's 294.912 MHz as 300 and corrects it by 1.0167 (gp-29432) with a remainder (gp-19584): the evening is done in the time after both.
  Measured over 5 s stretches: 1.08 of real time before, 1.004 now. Recordings carry their steps: the demo gate is not touched.
- **Pictures at even times.** At 60 and 30 a picture went to the screen when it was ready, 10 to 23 ms after the last, and stood for one
  refresh of a 120 Hz screen or for three. Now they go by the clock that the rates above 60 had. How far the race on the screen is
  off an even motion (`<trace>.shown`, the window system's times): at 60 about 3.3 ms before and 2.0 now, at 30 4.4 and 2.5; at 120
  6.2 and 1.4, with 72 and 116 pictures a second. The runs were on a Mac with other work, so take them as sizes, not as exact values.
- **Tried and left out:** giving each picture a time to appear (`VK_GOOGLE_display_timing`): little gain for up to a refresh of delay.

## Pitfalls (each cost a run)
- **Symlinked game folder:** `disc.cpp`'s `recursive_directory_iterator` doesn't follow a symlinked `NFSHP2`; use APFS clones
  (`cp -Rc`).
- **CLT clang can't find the SDK** when called directly: pass `-isysroot $(xcrun --show-sdk-path)`.
- **`ls` + `pipefail`** kills a script when no objects exist yet: use `find`.
- **Spaces in paths** (the installer app's name): tab-separated job lines read with `IFS=$'\t' read`, flags through a file.
- **The no-game-code test:** compare the disc's own files; check for `$HOME`, not "/Users/"
  (SDL headers have it in a comment); skip `__pycache__`.
- **Dev runs wrote `hp2.ini` and `saves/` into the repository** (and one was released in 0.1.0): use `tools/play.sh`.
- **The demo gate needs the headless build:** in a real window scripted Enter presses land in other menus (timing). Check windowed
  builds with frame dumps (`HP2_NATIVESHOT=<path%03d.bmp> HP2_NATIVESHOTN=<frames>`).
- **`HP2_MEMCARD=<folder>`** puts the save elsewhere, for tests.
