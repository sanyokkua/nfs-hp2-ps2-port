# NFS Hot Pursuit 2 for Mac

*Need for Speed: Hot Pursuit 2* (EA Black Box, 2002), the PlayStation 2 version, running natively on Apple Silicon Macs.

## What it is

The game's own program, translated from the PS2's MIPS code into C++ and compiled for your Mac. It is not an emulator: there is
no virtual PS2, the game runs as a normal Mac app with the disc's own cars, tracks, music and menus, which look and work as they
do on the PS2. On top of that, a settings menu over the game (as in the other ports in this series) gives what makes it play well
on a Mac: 60 fps or more, a 16:9 or 16:10 picture, a higher resolution, anti-aliasing, keys and controllers.

The translator, the PlayStation 2 runtime, the renderer (on Apple's Metal) and the rest are this project's own code. The first two
versions were built on [nfshp2-port-win](https://github.com/ZloiKILLER/nfshp2-port-win) by **ZloiKILLER**, the port for Windows of this
game by static recompilation: thank you.

Its style is that of the other ports in this series ([NFS Underground 2](https://github.com/sanyokkua/nfsu2-xbox-port),
[NFS Underground](https://github.com/sanyokkua/nfsu-xbox-port), [ProStreet](https://github.com/sanyokkua/speedbreaker-prostreet)).

**Status:** races, the menus and saves work at 60 fps on an M1 Pro with a gamepad.

- It is an experiment, worked on when time allows; it is **not actively supported**.
- The game has **not been played from start to finish** on it.
- Apple Silicon and **macOS 15 or newer** only, and only the **USA release (SLUS-20362)** (Europe v1.00 has the same program).
- Lighting may look a little darker than in PCSX2; it hasn't been compared frame by frame. The renderer draws what the game asks
  for; it is not an emulation of the PS2's graphics chip.

How it was made, step by step: [docs/PORTING.md](docs/PORTING.md). Changes per version: [CHANGELOG.md](CHANGELOG.md).

## Install and play

You need an **Apple Silicon Mac with macOS 15 or newer** and your own disc image (ISO) of the **USA PlayStation 2 release** of
*Need for Speed: Hot Pursuit 2* (SLUS-20362). Nothing of the game is included: the installer builds it on your Mac from your disc.

1. Download `NFS-Hot-Pursuit-2-<version>.dmg` from [Releases](https://github.com/sanyokkua/nfs-hp2-ps2-port/releases/latest),
   open it. **NFS Hot Pursuit 2 Installer** runs right from the disk image: copying it to Applications is not
   needed. It is not a launcher: once the game is installed you can delete it; open it from the DMG again to update or
   remove the game.
2. **Open it.** The installer isn't notarized by Apple, so the first time macOS refuses. Close that message (don't move it to the
   Trash), go to **System Settings > Privacy & Security**, scroll to the message about it, click **Open Anyway** and confirm.
3. **Apple's Command Line Tools.** The game is compiled with them. If they aren't installed, macOS offers to install them: click
   Install, and the installer goes on by itself when they are there.
4. **Choose your disc image.** The installer checks it (the program `SLUS_203.62` must be the USA release's), copies the game's
   files (2.9 GB) into `~/Library/Application Support/NFS Hot Pursuit 2`, translates the game's program to C++ and compiles it. On
   an M1 Pro that takes under a minute, once. A window shows how far it is.
5. **NFS Hot Pursuit 2** is put in Applications (in `~/Applications` when Applications isn't writable). Play it from there. You can
   delete the disc image and the installer afterwards. The installer lets you choose other places for the app, the game's files,
   the saves and the logs.

**Updating from 0.2.0:** open the new installer. It finds the game and offers **Rebuild**: your settings and saves stay, and the
disc image isn't needed. Opened again, the installer also offers **Remove**, which keeps your saves unless you tick them.

### Controls

**A controller** works as a DualShock 2: anything macOS knows (Xbox, PlayStation, MFi), with rumble. A PlayStation controller
shows the disc's own button icons; other controllers and the keyboard get theirs drawn in.

**The keyboard**, in the menus: arrows, **Enter** (Cross), **Esc** (Triangle, back), **Tab** (Circle, help), **Space** (Square),
**Q / E** (L1 / R1), **1 / 2** (L2 / R2), **Backspace** (Select). Driving: W/S or the arrows, Space handbrake, C camera, H horn,
R reset; the driving keys can be changed in the settings menu (Controls).

### The settings menu

| | Controller | Keyboard and mouse |
|---|---|---|
| Open and close | **Back + Start** together | **F1** (on a MacBook **fn+F1**, unless the F-keys are set as standard keys) or **Cmd+,** |
| Move | D-pad or left stick | arrows, or the mouse |
| Change a setting | left/right, or **A** | left/right, Enter, or click its arrows |
| To the sections, to Exit and Close | **LB / RB** | Q / E |
| Back, then close | **B** | Esc |

While the menu is open the game gets no input. Beside the list, the chosen setting says what it does, where you will see it and what
to watch out for. **Exit Game** and **Close Menu** are at the bottom. Every change applies at once and is saved in `hp2.ini`.

| Section | Settings |
|---|---|
| Graphics | Window; Aspect Ratio (4:3 as on the PS2, your screen's shape, 16:10, 16:9, 21:9, with black bars where the screen differs); Resolution; Render Scale (above 100% the picture is drawn larger than the screen and scaled down); VSync; Frame Rate (30 as on the PS2, 60, 120 and more); Show FPS; Draw Distance; Level of Detail; Reflections; Shadows; Particles; Anti-aliasing; Anisotropic Filtering; Ambient Occlusion; Dithering; Brightness; Contrast; Gamma |
| Sound | Master Volume (the game's own sliders are in its Options > Audio) |
| Controls | the driving keys, Stick Dead Zone, Steering, Button Icons, Player 2 |
| Tweaks | the developers' Debug Menu (in the pause menu), the game's cheats: Effects, Cars, Cop Cars, Tracks |
| Other | Language, the game's folders, about |

### Saving and quitting

The game saves the way it does on a PS2: to its memory card, from its menus (Options > Load/Save, and when it asks). The card is
`saves/` in your folder. To quit: **Exit** in the main menu, **Exit Game** in the settings menu (both ask first), **Cmd+Q**, or
close the window; the game's progress is written to the card first. **Cmd+Enter** or **Cmd+F** switches full screen.

### Your files

Everything is in `~/Library/Application Support/NFS Hot Pursuit 2/`:

| Folder | What |
|---|---|
| `game/` | the disc's files |
| `player/` | `hp2.ini`: every setting |
| `saves/` | the memory card (`save.dat`) |
| `logs/` | `hp2.log` (the last five runs) and `install.log` |

The installer also writes `install.json` (what it made, for Rebuild and Remove) and `paths.ini` (where the folders are). To remove the
game, open the installer and choose **Remove**. Version 0.1.0's files (`hp2.ini` at the top, PC Profiles in `saves/<name>/`) are moved
on the first start: the last profile's save becomes the memory card.

## Screenshots

| | |
|---|---|
| ![The start of a race, tire smoke](docs/screenshots/race-start-smoke.webp) | ![A corner by the lighthouse](docs/screenshots/lighthouse-corner.webp) |
| The start of a race | A corner by the lighthouse |
| ![A mountain road](docs/screenshots/mountain-road.webp) | ![The coast with sailboats](docs/screenshots/coast-sailboats.webp) |
| A mountain road | The coast with sailboats |

## How it works

The PS2 runs the game's program, a MIPS file called `SLUS_203.62`, on its Emotion Engine with Sony's system software, a sound
processor (the IOP) and a graphics chip (the GS). A Mac has none of these, so:

- **The program is translated once.** A translator (Python, `engine/ps2/translate/`) turns each of the game's 9,433 functions into a C++
  function on the PS2's registers and 32 MB of memory. Apple's compiler turns that into ARM code for your Mac. This happens on your
  Mac, from your disc, when you install: the download holds none of the game. The EE's floats, which are not IEEE's, are
  done in software, so the game computes exactly what it does on a PS2: its recorded demo races replay with every world checksum
  matching (`tools/demo_check.sh`).
- **A runtime stands in for the PS2:** system calls, the IOP's files, the memory card and the pads are done by `engine/ps2/`
  with macOS.
- **Graphics:** instead of emulating the GS and the vector units, the renderer reads the game's own display lists and draws them
  with Metal, at a higher resolution and in a wider picture, and between the game's steps when you ask for more than 60 FPS.
- **Sound:** the IOP's sound driver (`STREAM.IRX`) is translated too and plays through a software SPU2, then SDL.
- **Menus:** the game's own, as on the PS2, plus **Exit** in the main menu; the Mac's settings live in the menu over the game.

## Architecture

### From your disc to the app (once, when you install)

```mermaid
flowchart LR
    ISO["your disc image<br/>(SLUS-20362)"] -->|"import, SHA-1 check"| GAME["NFSHP2/ + SLUS_203.62<br/>Application Support"]
    GAME -->|"ee.py, iop.py<br/>(the translators)"| CPP["the game's code as C++<br/>9,433 functions + the sound driver"]
    CPP --> CLANG["clang++<br/>(Command Line Tools)"]
    KIT["installer kit: the runtime, renderer, Mac window<br/>and settings menu as source, SDL3"] --> CLANG
    CLANG --> APP["NFS Hot Pursuit 2.app"]
```

### While you play

```mermaid
flowchart TB
    subgraph mac["Mac host (engine/src/mac, overlay)"]
        EV["main thread: window, keyboard,<br/>mouse, controllers (SDL3)"]
        MENU["settings menu (Dear ImGui)"]
        PLAYER["player folder, hp2.ini"]
    end
    subgraph game["the game (translated to C++)"]
        EE["EE code (the game's thread)"]
    end
    subgraph runtime["PS2 runtime (engine/ps2)"]
        HLE["system calls, IOP and files,<br/>memory card, pads"]
        SPU["STREAM.IRX translated, software SPU2"]
        NAT["display-list reader (games/hp2/draw):<br/>what the game draws, not the GS"]
    end
    EV --> HLE --> EE
    EV -->|"Back+Start, F1"| MENU
    EE --> SPU --> OUT["SDL sound"]
    EE --> NAT --> VK["renderer on Metal (engine/ps2/metal)"]
    MENU -->|"drawn over the frame"| VK
    VK --> SCREEN["your screen"]
```

### The repository

| Folder | What |
|---|---|
| `engine/ps2/` | the PS2: translators (`translate/`), processor, system calls, sound chip, disc, memory card, and the renderer (`metal/`). Nothing of this game is in it |
| `engine/src/mac/` | the Mac: window, keys, gamepads, sound output, the player's folder |
| `overlay/`, `installer/` | the settings menu and the installer app, shared with the other ports: they come from the [porting kit](https://github.com/sanyokkua/porting-kit) (`kit.lock`, `tools/kit_check.py`) and are not changed here |
| `games/hp2/` | this game: its addresses (`program.txt`), what it draws (`draw/`), its menus and race clock, the settings rows (`options.cpp`), tests |
| `mac/` | the scripts the installer runs on the player's Mac (disc check, copy, build, app) |
| `tools/` | for developers: dependencies, release build, the demo check, play, the installer DMG, measuring, publish check |
| `tests/` | tests of the scripts, and `dmg_no_game_code.sh`: the DMG holds no game code or data |
| `docs/` | how the port was made, what each part of our code was written from (`clean-room/`), what each setting does and how it was checked (`settings-audit.md`), screenshots |

Everything the port is built from is in this repository; nothing is downloaded at build time but SDL's pinned source. The
repository and the DMG hold no game files and no translated code.

### Build from source (macOS, Apple Silicon)

```sh
brew install cmake ninja
tools/install_disc.sh <your .iso>     # game/extracted: NFSHP2/ + data/SLUS_203.62
tools/deps.sh                         # SDL3 (macOS 15+) -> build/deps
tools/build_release.sh                # translate (engine/work) + build -> build/release/hp2, hp2_headless
tools/demo_check.sh build/release/hp2_headless   # the 5 demo races replay bit-exact (1 to 2 minutes)
tools/play.sh                         # play this build (its own player folder)
tools/make_dmg.sh                     # the installer DMG, checked by tests/dmg_no_game_code.sh
```

**Diagnostics.** Environment variables: `HP2_DATA=<folder>` (the game's files), `HP2_USER_DIR=<folder>` (another player
folder), `HP2_NATIVESHOT=<path%03d.bmp>` with
`HP2_NATIVESHOTN=<frames>` (frame dumps), `HP2_NATIVELOG=1` (renderer log), `HP2_DEMOREPLAY=<1..5>` with `HP2_DEMOQUIT=1` (play a
demo recording and check it), `HP2_KEYSCRIPT=<file>` (scripted keys), `HP2_OVERLAY_SCRIPT="<s>:open,<s>:next,..."` with
`HP2_OVERLAY_SHOT=<prefix>` (scripted settings-menu steps and screenshots). `HP2_PRESENTTRACE=<file>` writes every picture's times
(`tools/motion_report.py` reads it: pictures a second, how evenly the race moves). `HP2_RAWSTEP=1` and `HP2_NOPACE=1` switch 0.3.0's
even steps and even pictures off, to compare. The installer without a window: `HP2_NO_UI=1` with `HP2_ACTION=install|rebuild|remove`,
`HP2_IMPORT_ISO=<iso>`, `HP2_INSTALL_DIR=<folder>`.

## Thanks

| Project | Author | What it gives this port | License |
|---|---|---|---|
| [SDL3](https://github.com/libsdl-org/SDL) | SDL team | window, input, controllers, sound | Zlib |
| [Dear ImGui](https://github.com/ocornut/imgui) | Omar Cornut | draws the settings menu | MIT |
| [Roboto](https://fonts.google.com/specimen/Roboto) | Google | the settings menu's font | Apache-2.0 |
| [SMAA](https://github.com/iryoku/smaa) | Jorge Jimenez et al. | one of the anti-aliasing choices | MIT |
| [NFSU2Deadware](https://github.com/LeoDeadware/NFSU2Deadware) | LeoDeadware | the "build it on the player's Mac" idea and the no-game-code test | MIT |

For ideas: [nfshp2-port-win](https://github.com/ZloiKILLER/nfshp2-port-win) by ZloiKILLER,
[nfshp2-web](https://github.com/vitorinii/nfshp2-web) by Vitorini, [PCSX2](https://github.com/PCSX2/pcsx2), Silent's PCSX2 patch with
the trigger layouts, and [SpeedBreaker](https://github.com/SpeedBreakerProject) for the style of these ports.

The license texts are in [LICENSES/](LICENSES/) and in the installer (`Contents/Resources/kit/licenses/`); details in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

MIT ([LICENSE](LICENSE), [NOTICE](NOTICE)). Versions 0.1.0 and 0.2.0 were GPL-3.0-or-later and held nfshp2-port-win's and
nfshp2-web's files; they are in this repository's history with their authorship.

## Legal notice

Unofficial fan project, not affiliated with or endorsed by Electronic Arts or Sony Interactive Entertainment. *Need for Speed* and
*Hot Pursuit* are trademarks of Electronic Arts Inc. This repository and its releases contain no game code and no game data: you
need your own legally obtained copy of the game, and the game is built from it on your own Mac.
