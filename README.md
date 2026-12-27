<p align="center"><img src="docs/screenshots/hp2/logo.webp" alt="Need for Speed: Hot Pursuit 2 title screen" width="640"></p>

# Need for Speed: Hot Pursuit 2 for Mac

*Need for Speed: Hot Pursuit 2* (PlayStation 2, 2002) as a native app for Apple Silicon Macs.

**[Download](https://github.com/sanyokkua/nfs-hp2-ps2-port/releases/latest)** · [Install](#install) · [Controls and settings](#controls-and-settings) · [Player guide](docs/player-guide.md) · [Problems?](docs/troubleshooting.md)

More games ported to the Mac are on this site: **[Mac Game Ports](https://sanyokkua.github.io/porting-kit/)**

> [!IMPORTANT]
> This is an unofficial fan project, made in free time. No game files are included: you need your own copy of the game.

| | |
|---|---|
| Game | Need for Speed: Hot Pursuit 2 |
| Developer, publisher | EA Black Box, Electronic Arts |
| Year, genre | 2002, racing |
| Ported from | PlayStation 2, USA (SLUS-20362), version 1.00 |
| Runs on | Macs with Apple Silicon (M1 or newer), macOS 15 or newer |
| Status | **Playable**, version 0.3.1. Not yet played from start to finish |

## About

You race sports cars on long open roads, with or without the police behind you, or drive the police car yourself. There are championships, single races and races for two players on one screen.

This port turns the original program into a Mac program. It is not an emulator. An installer builds the game from your own disc image. The cars, tracks, music and movies come from your disc, and the races follow the original rules.

What is added:

- 60 pictures a second or more, where the PlayStation 2 had 30;
- a sharper picture, up to twice the resolution of your screen;
- wide pictures: 16:9, 16:10, 21:9 or the shape of your window or screen;
- scenery that shows from farther away, finer shadows and reflections, smoother edges;
- a settings menu over the game;
- modern controllers (Xbox, PlayStation and others), or the keyboard.

The project is worked on when there is free time, so answers and fixes can take a while.

## Screenshots

| | |
|---|---|
| ![The main menu with Hot Pursuit, World Racing, Options and Exit](docs/screenshots/hp2/03-menu-main.webp) | ![A black sports car on the coast road, high above the sea](docs/screenshots/hp2/01-gameplay-coast-chase.webp) |
| Main menu | Hot Pursuit, on the coast |
| ![A red Jaguar drifts through a bend at sunset, tires smoking](docs/screenshots/hp2/02-gameplay-world-racing.webp) | ![The settings menu open over the game](docs/screenshots/hp2/04-settings-graphics.webp) |
| World Racing, without police | Settings menu |

**The macOS security warning.** It comes once, when you open the installer ([what to do](docs/troubleshooting.md#macos-blocks-the-installer)). The picture is an example: your installer has another name.

<img src="docs/screenshots/macos/2-open-anyway.webp" width="260" alt="macOS asks whether to open the installer, with the buttons Open Anyway and Done">

**Render Scale**, the same moment. At 20% the picture is about as fine as on the PlayStation 2:

| 20% | 100% (the window's size) | 200% |
|---|---|---|
| ![The race at 20%: rough edges](docs/screenshots/hp2/compare-scale-0.2x.webp) | ![The race at 100%: clear edges](docs/screenshots/hp2/compare-scale-1x.webp) | ![The race at 200%: the smoothest edges](docs/screenshots/hp2/compare-scale-2x.webp) |

**Aspect Ratio**, the same moment:

| 4:3 (original) | 16:9 | 16:10 (MacBook screen) |
|---|---|---|
| ![The race in 4:3](docs/screenshots/hp2/compare-picture-4x3.webp) | ![The race in 16:9, with more to see on both sides](docs/screenshots/hp2/compare-picture-16x9.webp) | ![The race in 16:10](docs/screenshots/hp2/compare-picture-16x10.webp) |

## Install

**You need:**

- a Mac with Apple Silicon and macOS 15 or newer;
- your own disc image (`.iso`) of the **USA** PlayStation 2 version (SLUS-20362, version 1.00). Other versions are not supported;
- about 3.6 GB of free disk space;
- Apple's free Command Line Tools. The installer tells you if they are missing and how to get them.

**Steps:**

1. Download [`NFS-Hot-Pursuit-2.dmg`](https://github.com/sanyokkua/nfs-hp2-ps2-port/releases/latest/download/NFS-Hot-Pursuit-2.dmg), always the newest version, and open it. What is new and the checksum: [Releases](https://github.com/sanyokkua/nfs-hp2-ps2-port/releases/latest).
2. Open the installer in the window that appears. macOS blocks it the first time, because the app is not checked by Apple. Close the message, open **System Settings > Privacy & Security**, scroll down and click **Open Anyway** ([steps with pictures](docs/troubleshooting.md#macos-blocks-the-installer)).
3. Drop your disc image on the window. The installer shows which game it found. Click **Continue**.
4. Check the folders and click **Install**. It takes about 35 seconds on an idle M1 Pro; a busy Mac takes longer.
5. Play. **NFS Hot Pursuit 2** is in your Applications folder.

To update, download the new installer, open it and choose **Rebuild**. To remove the game, open the installer and choose **Remove**. Your saves are kept unless you choose to delete them. More: [Player guide](docs/player-guide.md#update-and-remove).

## Controls and settings

| Action | Controller (Xbox / PlayStation) | Keyboard |
|---|---|---|
| Accelerate, brake | A, X (Cross, Square) | Up, Down |
| Steer | left stick or D-pad | Left, Right |
| Handbrake | RB (R1) | Space |
| Speed boost, as a cop | press the right stick (R3) | Left Shift |
| Shift up, shift down | RT, LT (R2, L2) | X, Z |
| Change view, look back | Y, LB (Triangle, L1) | C, Q |
| Horn or siren | B (Circle) | H |
| Pause | Menu (Options) | Esc |
| **Open the settings menu** | **Back + Start** (Share + Options) | **F1** or **Cmd+,** |

On a MacBook, press **fn+F1**. In the game's own menus, Enter accepts and Esc goes back.

The game has more controller layouts, also with the throttle and brake on the triggers. Choose one in the game: **Options > Controller**.

The settings menu opens over the game, and most changes work at once. Each setting has a short explanation.

| Section | What you can change |
|---|---|
| Graphics | window, picture shape, resolution, frame rate, view distance, shadows, reflections, smoother edges, brightness |
| Sound | the overall volume |
| Controls | keys, the stick, button icons, what player 2 drives with |
| Tweaks | the game's cheats and easter eggs |
| Other | language; open the folders with game files, saves and logs; reset all settings |

All settings, saves and folders are described in the [Player guide](docs/player-guide.md).

## Known issues

- The language does not change during a race. Change it in the game's menus.
- The game's menus stay 4:3. Only races use the wider picture.
- No key was found that leaves the **Debug Menu**. Press F1 and choose **Exit Game**.
- The game can slow down while another window covers it completely.
- When a stuck car spins its wheels, dust fills the screen and the game can slow down to 30 to 40 FPS in full screen. Drive on, or lower **Render Scale**.

Full list and solutions: [Troubleshooting](docs/troubleshooting.md).

## Build the installer yourself

You need the items from [Install](#install), plus [Homebrew](https://brew.sh).

```sh
git clone https://github.com/sanyokkua/nfs-hp2-ps2-port.git
cd nfs-hp2-ps2-port
brew install cmake ninja
tools/install_disc.sh <your disc image>
tools/deps.sh
tools/build_release.sh
tools/make_dmg.sh
```

The last command writes the installer (`.dmg`) into `build/dmg/`. Each step, tests and debugging: [Development](docs/development.md).

## What is in this repository

| Folder | What is inside |
|---|---|
| `games/hp2/` | code and settings made for this game |
| `engine/` | the replacement for the PlayStation 2: system, graphics, sound, controllers |
| `overlay/` | the settings menu |
| `installer/`, `mac/` | the installer and the steps it runs on your Mac |
| `tools/`, `tests/` | build tools and checks |
| `docs/` | documentation |

| Document | For |
|---|---|
| [Player guide](docs/player-guide.md) | all controls and settings, saves, folders, update, remove |
| [Troubleshooting](docs/troubleshooting.md) | known issues, solutions, how to report a problem |
| [Architecture](docs/architecture.md) | how the port works |
| [Development](docs/development.md) | build, run, test, release |
| [Game notes](docs/games/hp2.md) | supported disc and checksums, facts about the game, fixes |
| [All documents](docs/README.md) | the full list |
| [Changelog](CHANGELOG.md) | what changed in each version |

This port is made with the [porting kit](https://github.com/sanyokkua/porting-kit), shared by all ports in this series.

## Credits

| Project | Author | Used for | License |
|---|---|---|---|
| [SDL](https://github.com/libsdl-org/SDL) | SDL team | window, sound, controllers | Zlib |
| [Dear ImGui](https://github.com/ocornut/imgui) | Omar Cornut | drawing the settings menu | MIT |
| [Roboto](https://fonts.google.com/specimen/Roboto) | Google | font of the settings menu | Apache-2.0 |
| [SMAA](https://github.com/iryoku/smaa) | Jorge Jimenez and others | one of the choices for smoother edges | MIT |

Full list with license texts: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

This project is under the [MIT license](LICENSE). Details: [NOTICE](NOTICE). The license covers this project's code only, not the game.

## Legal notice

This project is not affiliated with or endorsed by Electronic Arts or Sony Interactive Entertainment. *Need for Speed* and *Hot Pursuit* are trademarks of Electronic Arts Inc. PlayStation is a trademark of Sony Interactive Entertainment Inc. All other trademarks belong to their owners.

This repository and its downloads contain no game code and no game files. You need your own legally obtained copy of the game. Please do not ask for game files.
