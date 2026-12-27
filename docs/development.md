# Development

Build, run, test and release. How the parts fit together: [Architecture](architecture.md). Rules: [AGENTS.md](../AGENTS.md).

## What you need

- A Mac with Apple Silicon, macOS 15 or newer, Apple's Command Line Tools and [Homebrew](https://brew.sh).
- Your own disc image of a supported version ([game notes](games/hp2.md#supported-discs)).

## Build and run

From the root of the repository. The disc's files go to the ignored folder `game/extracted/`.

```sh
brew install cmake ninja
tools/install_disc.sh <disc image>      # NFSHP2/ and data/SLUS_203.62 into game/extracted
tools/deps.sh                           # SDL into build/deps, from pinned source
tools/build_release.sh                  # translate, then build build/release/hp2 and hp2_headless
HOME=<throwaway folder> tools/play.sh   # play this build
```

`build_release.sh` translates only when `engine/work/recomp/gen/functable.cpp` is missing. After a change to `games/hp2/program.txt` or to the
translator run `tools/gen.sh` first.

## Tests

```sh
ctest --test-dir build/release                         # runtime, picture, settings, menu
tools/demo_check.sh build/release/hp2_headless         # the disc's 5 recorded races play back exactly: about 1 minute
for t in tests/test_*.py; do python3 "$t"; done        # scripts
installer/test.sh                                      # installer
```

Run the demo check after every change to `engine/` or `games/hp2/`. It needs `hp2_headless`: in a window the scripted keys can land in another menu.

## Diagnostics

| Variable | What it does |
|---|---|
| `HP2_NO_UI=1` | the installer without a window |
| `HP2_IMPORT_ISO`, `HP2_INSTALL_DIR`, `HP2_DATA_DIR` | its disc image, app folder, data folder |
| `HP2_ACTION` | `install`, `rebuild` (reinstalls when the version is the same) or `remove` |
| `HP2_DELETE_SAVES=1` | `remove` also deletes saves and settings |
| `HP2_STOP_AFTER=<step>` | stop after an install step, while the installer can be stopped |
| `HP2_BUILD_JOBS=<n>` | how many files `mac/build_game.sh` compiles at once when you run it yourself; the installer sets its own number |
| `HP2_OVERLAY_SCRIPT="<seconds>:<action>,..."` | drive the settings menu |
| `HP2_OVERLAY_SHOT=<prefix>` | the start of the file names for the pictures of its `shot` action |
| `HP2_DATA`, `HP2_USER_DIR`, `HP2_INI`, `HP2_MEMCARD` | the game's files, the player's folder, the settings file, the folder of the save |
| `HP2_KEYSCRIPT=<file>` | scripted keys: lines of start, key number in hex, length; both counted in reads of player 1's pad |
| `HP2_SETSCRIPT="<seconds>:<row>=<choice>;..."` | change settings while the game runs |
| `HP2_DEMOREPLAY=<1 to 5>`, `HP2_DEMOQUIT=1` | play this recorded race when the main menu is left alone; quit after any replay |
| `HP2_REPLAYNOWAIT=1`, `HP2_VBLANKUS=<microseconds>` | recorded races as fast as they go; the time between vertical blanks |
| `HP2_NATIVESHOT=<path%d.bmp>`, `HP2_NATIVESHOTN=<n>` | save every n-th frame's picture |
| `HP2_SHOTSTEPS=<step>,...` | with `HP2_NATIVESHOT`: a picture for each of these steps of a recorded race, two frames later. Leave a few steps between them |
| `HP2_NATIVESIZE=<w>x<h>` | a fixed size of the 4:3 picture |
| `HP2_NATIVELOG=1`, `HP2_GPUPARTS=1` | the renderer's log; the graphics chip's time by pass |
| `HP2_PRESENTTRACE=<file>` | when each picture was made; `<file>.shown` has when it reached the screen. `tools/motion_report.py` reads both |
| `HP2_NOAUDIO=1`, `HP2_WAVOUT=<file>`, `HP2_SPULOG=1` | no sound device; the sound before Master Volume as a WAV file; what the driver sets |

With a throwaway `HOME` the installer refuses `/Applications`: set `HP2_INSTALL_DIR` too. macOS can slow a game whose window is covered. For a
test behind other windows, start `build/release/hp2` itself with the arguments `-NSAppSleepDisabled YES`.

## Make the installer

```sh
tools/make_dmg.sh   # into build/dmg/; needs committed sources and game/extracted; checks that no game code is inside
```

## Release

1. Change `VERSION`, `installer/installer.json` and `CHANGELOG.md`.
2. `python3 tools/kit_check.py` and `tools/publish_check.sh`.
3. In the porting kit: `/usr/bin/python3 -IB tools/docs_check.py --release <this repo>`.
4. Make the installer, install from it with a throwaway `HOME` and `HP2_INSTALL_DIR`, play.
5. Push, tag and release only after explicit approval.

The full list: the porting kit's [release-and-installer.md](https://github.com/sanyokkua/porting-kit/blob/main/docs/release-and-installer.md).
