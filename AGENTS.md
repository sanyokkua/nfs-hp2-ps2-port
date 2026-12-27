# AGENTS.md: Need for Speed: Hot Pursuit 2 (PlayStation 2) for Mac

Instructions for AI agents and developers. Players: see [README.md](README.md).

## This port

| | |
|---|---|
| Game ids | `hp2` |
| Platform, engine | PlayStation 2, EA Black Box `bWare` |
| Version, state | see `VERSION` and `CHANGELOG.md`; the newest tag is the newest release |
| Default branch | `master` |
| Variables | `HP2_*`, also in `engine/ps2/` |
| Sibling ports | the kit's other ports share the settings menu and the installer. Games of the same engine family: `nfsu-xbox-port`, `nfsu2-xbox-port` |
| GitHub description | Need for Speed: Hot Pursuit 2 (PlayStation 2) as a native Apple Silicon Mac app. Unofficial, no game files. |
| GitHub topics | `macos` `apple-silicon` `static-recompilation` `recompilation` `game-port` `ps2` `playstation-2` `need-for-speed` `nfs` `need-for-speed-hot-pursuit-2` `metal` |

## Read before you work

1. [docs/README.md](docs/README.md): all documents. Always read the notes of the game you work on (`docs/games/<id>.md`): disc,
   traps, addresses.
2. [docs/troubleshooting.md](docs/troubleshooting.md): what is known to be broken.
3. [docs/development.md](docs/development.md): build, test, diagnostics. [docs/architecture.md](docs/architecture.md): how it works.
4. For the cause and evidence of a fix: `docs/PORTING-<id>.md`. For a setting: `docs/settings-audit-<id>.md`.
5. The porting kit (https://github.com/sanyokkua/porting-kit): `docs/shared-code.md`, `docs/documentation-standard.md`,
   the files for this platform, engine and game in `docs/platforms/`, `docs/engines/` and `docs/games/`; when something fails,
   `docs/top-issues.md` and `docs/pitfalls.md`.

## Rules

- No game code or data in any commit or release (discs, executables, game files, recompiler output).
- No physics or gameplay change in the default. A setting may only make the game better; what cannot be proven is off by
  default and marked experimental. Choices rise from left to right, the original first.
- A change that can touch logic, clock, input or graphics commands: the five recorded races (`tools/demo_check.sh`) must stay
  identical, and pictures at the same steps must match or each difference be explained.
- Throwaway `HOME` for every run of a built game or the installer. Never touch real saves. Never run Windows
  executables. Stop only your own processes, by id, never by name pattern.
- Own code only: no code from other ports; ideas and facts may be used. Draw with Metal directly.
- Small commits on a feature branch. No push, tag, release or repository change without explicit approval, each time. No
  attribution lines in commits.
- Licence: MIT. Take nothing from another port of this game. See LICENSE, NOTICE and THIRD_PARTY_NOTICES.md; keep every
  licence and credit.

## Shared code

- The files listed in `kit.lock` are the porting kit's and are **never edited here**.
- A shared fix goes into the kit first, with its test, then to all ports in batches (the kit's `tools/kit_sync.py pull`).
  `tools/publish_check.sh` and `tools/make_dmg.sh` stop while a shared file differs.
- This repo owns: `games/<id>/`, `installer/installer.json`, `docs/`, README, CHANGELOG, VERSION, licences and notices.
- It also owns `installer/probe.py`, `installer/install_steps.sh`, `engine/src/mac/` and its own files in `mac/`, `tools/` and `tests/`, next to the
  kit's. `engine/ps2/` is the kit's.

## Commands

From the repo root; disc files go to an ignored folder. More: [docs/development.md](docs/development.md).

```sh
tools/install_disc.sh <disc image>                           # the disc's files into game/extracted
tools/deps.sh                                                # SDL into build/deps
tools/build_release.sh                                       # translate and build
tools/gen.sh                                                 # translate again, after a change to games/hp2/program.txt
HOME=<scratch> tools/play.sh                                 # play this build
ctest --test-dir build/release
tools/demo_check.sh build/release/hp2_headless               # the recorded races: about 1 minute
for t in tests/test_*.py; do python3 "$t"; done
installer/test.sh
tools/make_dmg.sh                                            # installer DMG, checked for game code; needs committed sources
python3 tools/kit_check.py
tools/publish_check.sh                                       # before every push
```

## Traps

- Look at the pictures of a run (`HP2_NATIVESHOT`): a run can pass and still draw the wrong picture.
- A replay counts as progress only while it is identical to its recording.
- The demo check needs `hp2_headless`: in a window the scripted keys can land in another menu.
- A covered window runs at about 15 pictures a second. Start `build/release/hp2` with `-NSAppSleepDisabled YES`.
- `tools/play.sh` writes to a `dev` folder in the player's real folder unless `HOME` is a throwaway one.
- Linked folders inside the game's folder are not followed; links to files are.
- Traps of the game itself: [docs/games/hp2.md](docs/games/hp2.md#traps).

## Done means

Go through this list before you say that a piece of work is done:

- [ ] **Proven:** the problem was reproduced before the fix and is gone after it, at the reported place, in several runs. The evidence
      is in `docs/PORTING-<id>.md`.
- [ ] **Checked:** tests, `tools/kit_check.py` and `tools/publish_check.sh` pass.
- [ ] **This repo's docs are right:** changelog, player guide, troubleshooting, game notes, settings audit, `.recomp*.json`; the
      README only when a player notices the change. Which file for what: the kit's `docs/documentation-standard.md`, section 10.
- [ ] **The porting kit has what you learned:** each finding and fix another port can use, in the kit's `docs/games/`,
      `docs/engines/`, `docs/platforms/`, `docs/top-issues.md` or `docs/lessons-learned.md`. Do it now, not at the end of the project.
- [ ] **Cleaned up:** your build folders, logs, captures, copies of game files, worktrees and merged branches are gone, and
      `git status` is empty. Not yours, or not sure: leave it and say so. Never delete disc images, saves or recordings.
- [ ] **Reported:** what was not checked, and which branches are not pushed.
