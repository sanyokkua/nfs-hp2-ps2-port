# How the port was made

Step by step, with what was checked at each step. For the shape of the repository and the build, see the README.

Sections 1 to 6 are history: the engine they speak of, nfshp2-port-win 0.14 (`da838179`) with host files of nfshp2-web, was in this
repository from 0.1.0 to 0.2.0 and is replaced since (section 7). Their files and patches are in the git history before `2d8e734`.

## The disc
`SLUS_203.62` SHA-1 `6397d4425d55056678ed5a405cc81542f7d4d2ee`, SHA-256
`7335b8ed479481082c648958f4b5be4da65b74d042d0ab2f5237df801eafacc2`. The game folder (`HP2_DATA`): `NFSHP2/` as on the disc and
`data/SLUS_203.62` (`mac/copy_disc.py`; for developers `game/extracted`, `tools/install_disc.sh`).

## 1. A headless arm64 build that is bit-exact (2026-11-18)
- `gen.py`: 9,433 functions (+951 leaf entries), 25 files, 226 jump-table functions, 11 s. `gen_iop.py`: STREAM.IRX, 28 functions.
- `tools/demo_check.sh <hp2_headless>`: all 5 attract recordings replay with 0 differing world checksums (5125, 3125, 3170, 3927,
  2980 steps), 60 game frames/s headless. Test switches: `HP2_KEYSCRIPT` (frame-timed
  Enter through the language and title screens), `HP2_DEMOREPLAY=n`, `HP2_DEMOQUIT=1`, `HP2_DIAG=1`. This gate guards every later step.

## 2. The game in a Mac window on MoltenVK (2026-11-18)
- **Rebase onto 0.14:** nfshp2-web's patch applied 3-way; `window_host.cpp` conflicts taken from the patch, plus 0.14's monitor
  API as a one-screen version. 0.14 gaps: `__rdtsc` on arm64 (`__builtin_readcyclecounter`), `stall.h` in `profile.cpp`,
  `phase.cpp` and `cores.cpp` added to the build. Result: `upstream-patches/0001`.
- **Host (`engine/src/mac/host_sdl.cpp`):** SDL3 owns the main thread (AppKit); the game runs on a 64 MB-stack thread through
  `hp2_game_main` (`games/hp2/boot.cpp` with `HP2_HOST_MAIN`). The host fills nfshp2-web's input block (`host_input.h`): keys as Windows
  virtual keys, mouse, two SDL gamepads (XInput mask, PlayStation detection, rumble), view size. Cmd+Enter / Cmd+F: full screen.
- **Sound (`audio_sdl.cpp`):** an SDL3 audio stream pulling the SPU2 at 48 kHz.
- **Renderer (`native_vk.cpp`):** MoltenVK from `@executable_path/../Frameworks` (then Homebrew, then a Vulkan loader with
  `VK_KHR_portability_enumeration`), `VK_EXT_metal_surface` on the SDL Metal view's layer, `VK_KHR_portability_subset`, the
  window size and refresh rate from the host. Shaders: `glslangValidator -x` wrapped in braces (`engine/src/mac/spv_wrap.cmake`).
- **Exit saves:** `window_quit` just did `_exit`; it now stops the motors and calls `pc_save_on_exit` first, as Windows does on
  close (`upstream-patches/0002`).
- **Checked:** the demo gate on 0.14; a windowed run on the M1 Pro (title, an attract race: car, track, sky, HUD, mirror).

## 3. The installer: the game is built on the player's Mac (v0.1.0, 2026-11-18)
NFSU2Deadware's model, not SpeedBreaker's: the DMG holds no game code or data.
- **DMG** (`tools/make_dmg.sh`): `NFS Hot Pursuit 2 Installer.app` = `installer/install.sh` + a kit: `engine/`'s sources (no
  generated code), compiled SPIR-V shaders, SDL3 built for macOS 15 (`tools/build_deps.sh`), MoltenVK, headers, licenses.
- **Installer:** Command Line Tools (`installer/clt.sh`), the disc (`mac/import_disc.py`: bsdtar + SHA-1), `mac/build_game.sh`
  (CLT `/usr/bin/python3` 3.9 runs the generator, whose output is byte-identical to Python 3.14's; plain clang++ with `xargs -P` on
  the performance cores; sources from `engine/src/mac/sources.txt`, shared with CMake), `mac/assemble_app.sh`, then
  `/Applications/NFS Hot Pursuit 2.app`. A JXA progress window (`installer/progress.js`); Play / Rebuild when run again.
- **Checks:** `tests/dmg_no_game_code.sh` (disc file names and SHA-1s, generated code, 64 windows of the program's `.text`, this
  Mac's paths; a DMG with 1.2 MB of the program fails with 46 windows) and `tools/publish_check.sh`. Install from the DMG with the
  real ISO in a throwaway HOME: 40 s on the M1 Pro.

## 4. The same shape as the NFS Underground ports (0.2.0, 2026-11-19)
The user's ports share one layout, release model and settings menu (NFSU2 is the reference).
- **Self-contained repository:** upstream is in `engine/` (from `git archive` of the old `upstream/` branch `mac`, without SDL3's
  15 MB tarball and the Windows PGO profile); `tools/fetch.sh`, `patches/` and the mirror bundle are gone, the patches are a record
  in `docs/upstream-patches/`. The Mac host moved to `engine/src/mac/`, CMake to `engine/CMakeLists.txt` (`build/release`,
  `tools/build_release.sh`).
- **One disc import** (`mac/import_disc.py`, exit codes 0/3/4/5 as NFSU2's) for the installer and `tools/install_disc.sh`; the
  app's own first-run installer (`installer.cpp`) is gone: the app says to run the installer when `game/` is missing.
- **Player folder** (`engine/src/mac/player.cpp`): `game/`, `player/` (cwd: `hp2.ini`), `saves/` (the memory card), `logs/`
  (`hp2.log` + `.1`-`.5`). One memory card as on a PS2: `HP2_MEMCARD=<folder>/saves` turns PC Profiles off. 0.1.0's layout is
  moved once: `hp2.ini` into `player/`, the last profile's `saves/<name>/save.dat` copied to `saves/save.dat` (the others stay).
  Exit's save then goes to that card (`pc_profile_loaded` knew only profiles).
- **Scripts as NFSU2's:** `build_game.sh <kit> <game> <frameworks> <work> <out> [progress]` (it runs the generator itself),
  `assemble_app.sh <bin> <libs> <icon> <app> <ver>`, `tools/play.sh` (own player folder, `HP2_USER_DIR`), `make_dmg.sh` with
  NOTICE and `SOURCE.txt` in the kit.
- **Checked:** the demo gate on the moved tree: 5 of 5.

## 5. The PS2's own menus, the settings in an overlay (0.2.0, 2026-11-19)
Upstream rewrote the menus for the PC: a nine-row Options with its own pages, Master Volume, Display renamed HUD, Calibrate
Display and the DualShock pictures gone, a PC Profiles screen, a centred pause menu. The user wants the PS2's look, with every
extra in the overlay that the other ports have.
- **One switch** (gone with the PC menus in 0.3.0, section 7): `pc_ps2_menus()`, on unless `HP2_PC_MENUS=1`. Every upstream menu edit is a `hook` in
  `games/hp2/program.txt` or a change made to the screens in memory as `FRONTB` loads (`port_edits`), so off means the hook calls the
  game's own function. Off: the Options rewrite and its pages, Audio's Master Volume, the Back/Delete hints, the HUD rename and
  Calibrate's removal, the controller pictures, the pause menu's centring, the forced language screen and the Options help-line
  texts (`kText` 100004, 100021-100026), the Cheat Menu's F8 pages. Kept: the main menu's **Exit** row (user's choice), the
  memory card's quick screens (no waits, "Saved" in the corner), the button icons drawn for the keyboard and Xbox pads, typing in
  name entry, the mouse in menus, every non-menu hook.
- **Keys:** the menus' Circle (help) moved from F1 to Tab: F1 opens the overlay, as in the other ports.
- **Overlay:** NFSU2's `engine/src/overlay/` design on Vulkan (see the README's settings table); every row reads and writes
  `g_cfg` and saves `hp2.ini`. Guest calls (language, cheats) run on the game's thread.
- **Checked:** the demo gate with the PS2 menus on: 5 of 5 (its key script lost one Enter: the port's forced language screen is
  gone). Frame dumps of the installed app: the PS2's Main Menu (Hot Pursuit, World Racing, Options) with Exit below, the Exit
  question, the PS2's Options (Audio, Controller, Display, Save/Load, Player Names, Credits), help shown as Tab. Overlay shots
  (`HP2_OVERLAY_SCRIPT`/`HP2_OVERLAY_SHOT`): pages, a change saved to `hp2.ini`, language and cheats run on the game's thread,
  full screen on and off with the menu open, Quit Game exits through the save. Install from the DMG with the real ISO: 40 s;
  a copy of a 0.1.0 folder with a profile moved to the new layout with that profile's save as the card.
- **Overlay design:** NFSU2's `overlay.mm` split into `overlay_core.cpp` (the same code, SDL3) and `overlay_vk.cpp` (a render pass
  with LOAD on the swapchain image after the picture and the FPS counter, so the swapchain also has COLOR_ATTACHMENT and
  TRANSFER_SRC usage; nothing runs while the menu is closed). The font is compiled in (`overlay_font.inc`: CMake, or `xxd -i` in
  `build_game.sh`). `settings_save` holds a lock: the render thread and the game's both save `hp2.ini`.

## 6. The porting kit's menu and installer, smoother races (0.3.0, 2026-12-24)
- **Shared code:** `overlay/`, `installer/` and some of `tools/` come from the porting kit (`kit.lock`; `tools/kit_check.py` compares). The
  game's part is `games/hp2/`: every setting of 0.2.0 is a row there and still lives in `hp2.ini` (written to a new file, then moved).
- **Slow with much smoke and fire.** `native.frag` did the GS's texture filter itself, in integers, up to 8 texel reads a pixel. In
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
- **Checked:** the demo gate 5 of 5; the update from a 0.2.0 folder, Stop, Rebuild and Remove with the installer from the DMG.

## 7. Our own code in place of nfshp2-port-win's (0.3.0, from 2026-12-24)
Part by part: a fact sheet of what the console, the game and the players' files force (`docs/clean-room/`), then code written from the
sheet. One session wrote both, which is weaker than two people. Every part passes the demo gate (5 of 5, 18,327 steps).
- **Translators, processor core, sound, disc, card** (`engine/ps2/`): sheets P1 to P3.
- **Settings, texts, menus, race time** (`games/hp2/`, sheet P4): 5,400 lines became 2,000. Gone with the PC menu pages: profiles, the
  language files (`data/lang/`; the port's few words are in `texts.cpp`) and languages of a player's own.
  `hp2.ini` of 0.2.0 is read as before (`games/hp2/tests/settings_0.2.ini`).
- **Checked for P4** against the build before it, the same keys in both: title, main menu, Exit's question, Options, Controller, layouts,
  Player Names (typed and on the grid), pause with Debug, replay bar, a race; English and German. The save written by Exit is the same
  but for the test profile's name and the sum over it.
- **Picture on Metal** (`engine/ps2/metal/`, sheet P5a): against the Vulkan renderer at equal steps of the demos the mean difference is
  0.03 to 0.4 of 255, also with MSAA 4x, ambient occlusion, shadows Ultra and reflections High. GPU time of demo 3 at 2980x2234 with
  everything high (the Mac's screen was locked, so clocks were low: only the ratio counts): MSAA 4x 67.7 to 17.8 ms, no anti-aliasing 18.4
  to 10.8. The MSAA cost came from shadows shaded once per sample and from `discard_fragment()`, which does not end a shader.
- **Display-list reader** (`games/hp2/draw/`, sheet P5b): the frames it makes match the old reader's in six settings within what two runs of
  the old one differ by (30 and 120 FPS, wide, original particles, defaults, 240).
- **Window, controls, layouts** (`engine/src/mac/window.cpp`, `games/hp2/controls.cpp`, `layouts.cpp`, sheet P6). Changed on purpose: in the
  four layouts with the triggers the brake is now even over the trigger's whole way (the old table read the pressure one bit off: full at
  half, nothing just after); the names of those layouts say what their buttons do; the steering setting works per player.
  Checked in a window with scripted keys: names typed and on the grid, layouts, a race, pause.
- **Icon:** drawn by our own code (`mac/icon/draw_icon.swift`). The game folder holds only the disc's files.
- **Copy check:** every line of the code was compared with nfshp2-port-win's and nfshp2-web's imported tree (`cd84c7a`), spaces and comments
  aside. 190 of them are equal: the game's and Sony's own function names with their addresses, and common one-liners. No equal blocks.
- **GPL blockers:** none left, so the project is MIT since 0.3.0. What stays weaker than a true clean room: one session read the old code, wrote
  the sheets and then the new code.

## Pitfalls (each cost a run)
- **Symlinked game folder:** `disc.cpp`'s `recursive_directory_iterator` doesn't follow a symlinked `NFSHP2`; use APFS clones
  (`cp -Rc`).
- **CLT clang can't find the SDK** when called directly: pass `-isysroot $(xcrun --show-sdk-path)`.
- **`ls` + `pipefail`** kills a script when no objects exist yet: use `find`.
- **Spaces in paths** (the installer app's name): tab-separated job lines read with `IFS=$'\t' read`, flags through a file.
- **The no-game-code test:** compare only the disc's own files (`data/` also holds upstream's); check for `$HOME`, not "/Users/"
  (SDL headers have it in a comment); skip `__pycache__`.
- **Dev runs wrote `hp2.ini` and `saves/` into the repository** (and one was released in 0.1.0): use `tools/play.sh`.
- **The demo gate needs the headless build:** in a real window scripted Enter presses land in other menus (timing). Check windowed
  builds with frame dumps (`HP2_NATIVESHOT=<path%03d.bmp> HP2_NATIVESHOTN=<frames>`).
- **`HP2_MEMCARD=<folder>`** puts the save elsewhere, for tests.
