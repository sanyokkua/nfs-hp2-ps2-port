# How the port was made

Each problem, its cause, the fix and what was learned. Version 0.3.1, playable. For the parts of the port see the
[architecture](architecture.md), for the build [development](development.md).

## The disc
`SLUS_203.62` SHA-1 `6397d4425d55056678ed5a405cc81542f7d4d2ee`, SHA-256
`7335b8ed479481082c648958f4b5be4da65b74d042d0ab2f5237df801eafacc2`. The game folder (`HP2_DATA`): `NFSHP2/` as on the disc and
`data/SLUS_203.62` (`mac/copy_disc.py`; for developers `game/extracted`, `tools/install_disc.sh`).

## The check that guards every step
`tools/demo_check.sh <hp2_headless>`: the game's 5 recorded demo races replay with 0 differing world checksums (5125, 3125, 3170, 3927 and
2980 steps, 18,327 together). Switches: `HP2_KEYSCRIPT` (frame-timed keys through the first screens), `HP2_DEMOREPLAY=n`, `HP2_DEMOQUIT=1`.

## The installer
- The DMG holds the installer app with a kit: the engine's sources (no generated code), SDL3, headers, licences. On the
  player's Mac the disc is checked (SHA-1), the program is translated by the Command Line Tools' Python and compiled with their clang.
  From an ISO to the game on an M1 Pro: 35 s on an idle Mac, 92 s on a busy one.
- `tests/dmg_no_game_code.sh` looks in the DMG for the disc's files (names, SHA-256), translated code, 256 pieces of the program, and this
  Mac's paths; `tests/test_dmg_contents.py` proves that it finds each of them.
- An update keeps the save and the settings: seen from 0.3.0.

## The engine
Each part follows a fact sheet of what the console, the game and the players' files demand (`docs/clean-room/`):
- **Translators, processor, sound chip, disc, memory card** (`engine/ps2/`): sheets P1 to P3.
- **Settings, texts, menus, race time** (`games/hp2/`): sheet P4.
- **Picture on Metal** (`engine/ps2/metal/`): sheet P5a. Speed: [settings audit](settings-audit-hp2.md#frame-rates).
- **Display-list reader** (`games/hp2/draw/`): sheet P5b.
- **Window, controls, layouts** (`engine/src/mac/window.cpp`, `games/hp2/controls.cpp`, `layouts.cpp`): sheet P6. The four layouts with the
  triggers brake evenly over the trigger's whole way: the table must read the pressure at the right bit. The steering setting works per player.

## Comparing two builds
What two builds with the same renderer, sound and engine look like in a comparison, four runs of each:
- **Steps** of the five recorded races: no difference at all. This is the only exact check.
- **Pictures** at equal steps can differ: the replay camera picks its view at random. Hold each picture against the closest one of several runs.
  Of 580 pictures, 43 had none within 1 of 255 in the other build, and 58 had none in other runs of their own build.
- **Sound** of one race: likeness 0.93 to 0.98 between the builds and between runs of one build.
- **Speed** without a limit, race 2 at 2560x1920, MSAA 4x, three runs by turns: 107.9 and 107.7 pictures a second.

## Saving
Before a save the game opens the save's folder for reading, by its bare name, to see that it is there; only on "no such entry" does it make
one. A memory card that refuses that open and also says that the folder exists makes every save from the Options, and Autosave, end in
"The game could not be saved" (the save written on quitting goes another way). So a folder opens for reading
(`engine/ps2/tests/library_test.cpp`). Checked in the game: Save on an empty card and over a save, Load, Autosave on and off, still on after a
restart. Autosave after an event: a test build ended a quick race in 1st place through the game's own finish function; on Quit Race the game
wrote `save.dat` with the 10,000 points and showed no error, in 2 of 2 runs. A race driven to its finish line is not part of this check.

## A reset in a chase
The game takes a car that was put back on the road during a chase for caught, however far the police are. This is the default. With
**Police near** the port asks the game's own function whether a police car is near and otherwise leaves the car's mark as it was
(`games/hp2/steps.cpp`). Evidence: [settings audit](settings-audit-hp2.md#tweaks-other).

## Races at the right speed
- **Forward and back.** `PrepareRealTimestep` makes a race's step from the main loop's last turn and rounds a short one up to 1/60 s. At
  30 FPS no turn is short; at 60 every second one is, by a hair (12 ms, then 21), so the race would run 3 to 8 % fast, by fits.
  `even_step.h`: the mean of the last eight turns, balanced against what the game took of the time that passed. The game counts the
  EE's 294.912 MHz as 300 and corrects it by 1.0167 (gp-29432) with a remainder (gp-19584): the evening is done in the time after both.
  Measured over 5 s stretches: 1.004 of real time. Recordings carry their steps: the demo check is not touched.
- **Pictures at even times.** A picture shown as soon as it is ready stands for one refresh of a 120 Hz screen or for three. So pictures go to
  the screen by a clock at every rate. How far the race on the screen is off an even motion (`<trace>.shown`, the window system's times): about
  2.0 ms at 60, 2.5 at 30, 1.4 at 120. The runs were on a Mac with other work, so take them as sizes, not as exact values.

## Smoke and fire
The GS's texture filter, computed in a shader in integers, needs up to 8 texel reads a pixel and makes a forest fire (Scenic Drive) too slow for
60 pictures a second. The GPU's own filter reads the texture and the result is cut to the GS's 1/255 steps; the exact way stays where a step
decides something (the alpha test's edge, the sphere map). Against the exact way everywhere: 94.3 % of the pixels the same, 5.5 % off by 1 of
255, none by more than 5.

## Pitfalls
- **Symlinked game folder:** `disc.cpp`'s `recursive_directory_iterator` doesn't follow a symlinked `NFSHP2`; use APFS clones
  (`cp -Rc`).
- **CLT clang can't find the SDK** when called directly: pass `-isysroot $(xcrun --show-sdk-path)`.
- **`ls` + `pipefail`** kills a script when no objects exist yet: use `find`.
- **Spaces in paths** (the installer app's name): tab-separated job lines read with `IFS=$'\t' read`, flags through a file.
- **The no-game-code test:** compare the disc's own files; check for `$HOME`, not "/Users/"
  (SDL headers have it in a comment); skip `__pycache__`.
- **A development run can write `hp2.ini` and `saves/` into the repository:** use `tools/play.sh`.
- **The demo check needs the headless build:** in a real window scripted Enter presses land in other menus (timing). Check windowed
  builds with frame dumps (`HP2_NATIVESHOT=<path%03d.bmp> HP2_NATIVESHOTN=<frames>`).
- **`HP2_MEMCARD=<folder>`** puts the save elsewhere, for tests.
