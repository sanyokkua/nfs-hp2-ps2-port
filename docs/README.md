# Documentation

## For players

| Document | What is inside |
|---|---|
| [README](../README.md) | what this is, install, main controls |
| [Player guide](player-guide.md) | all controls and settings, speed, saves, folders, update, remove |
| [Troubleshooting](troubleshooting.md) | problems and solutions, known issues, how to report a problem |
| [Changelog](../CHANGELOG.md) | what changed in each version |

## For developers and AI agents

| Document | What is inside |
|---|---|
| [AGENTS.md](../AGENTS.md) | rules, commands, traps, what "done" means |
| [Architecture](architecture.md) | how the port works |
| [Development](development.md) | build, run, test, make the installer, release |
| [Game notes: Need for Speed: Hot Pursuit 2](games/hp2.md) | supported disc and checksums, what is special, traps, addresses, fixes |
| [The PlayStation 2 part](../engine/ps2/README.md) | what each file of `engine/ps2/` does |
| [Porting kit](https://github.com/sanyokkua/porting-kit) | the method and the shared code of all ports |

## Records

Causes, measurements and evidence.

| Document | What is inside |
|---|---|
| [PORTING-hp2.md](PORTING-hp2.md) | each problem, its cause, the fix, the evidence |
| [settings-audit-hp2.md](settings-audit-hp2.md) | how each setting was checked, and what was not seen |
| [clean-room/](clean-room/) | fact sheets: what the port's code has to follow |

The fact sheets say what the console, the game and the players' files demand:
[P1 translator](clean-room/P1-translator.md), [P2 processor](clean-room/P2-ee-core.md), [P3a sound chip](clean-room/P3a-sound-chip.md),
[P3b system side](clean-room/P3b-system-side.md), [P4 settings and menus](clean-room/P4-settings-and-menus.md),
[P5a picture](clean-room/P5a-picture.md), [P5b display lists](clean-room/P5b-display-lists.md),
[P6 window and controls](clean-room/P6-window-and-controls.md).
