# AGENTS.md: NFS Hot Pursuit 2 (PS2) for Mac

*Need for Speed: Hot Pursuit 2* (PS2, USA, SLUS-20362) as a native Apple Silicon macOS app, by static recompilation: nfshp2-port-win's
translator turns the game's program into C++, its runtime stands in for the PS2, a Mac host (SDL3, MoltenVK) runs it. The player supplies
their own disc image; the DMG holds no game code. Read [README.md](README.md), then [docs/PORTING.md](docs/PORTING.md) (how it was made,
causes and evidence). Method and platform notes: the porting kit (https://github.com/sanyokkua/porting-kit):
`docs/games/nfs-hot-pursuit-2-ps2.md`, `docs/platforms/ps2.md`, `docs/engines/nfs-blackbox.md`.

## Status (0.3.0, unreleased)

| Area | Status |
|---|---|
| Boot, menus, races, saves | work on an M1 Pro |
| Simulation | the 5 recorded demo races replay bit-exact (`tools/demo_check.sh`) |
| Frame rate | 30, 60, or more with pictures drawn between the game's 60 frames |
| Settings menu, installer | the porting kit's; update from 0.2.0 keeps settings and saves |
| Not done | the game was not played to the end; lighting not compared with a PS2 |
| Licence, open | nfshp2-port-win 0.14 (`da838179`), our base, has no licence file. Since 0.16 (2026-11-27) upstream is PolyForm Strict: take nothing from 0.15 or later, and ask its author before a release |

## Build, test, DMG

- `tools/deps.sh`, `tools/install_disc.sh <iso>`, `tools/build_release.sh`; `tools/play.sh` plays it in its own player folder.
- Tests: `ctest --test-dir build/release`, `for t in tests/test_*.py; do python3 $t; done`, `installer/test.sh`,
  `tools/demo_check.sh build/release/hp2_headless` (about 4 minutes; after every change to `engine/`).
- A new hook is a line in `games/hp2/program.txt` (name and address), then `tools/gen.sh`.
- DMG: `tools/make_dmg.sh` (from a clean tree), checked by `tests/dmg_no_game_code.sh`. Before a push: `tools/publish_check.sh`.

## Rules

- `overlay/`, `installer/` (but `installer.json`, `probe.py`, `install_steps.sh`) and the kit's tools are shared code: change them in the
  porting kit, then pull. `tools/kit_check.py` must pass.
- No game code or data in a commit or release. No change to the game's physics: the demo gate stays 5 of 5.
- Every run with a throwaway `HOME` or `HP2_USER_DIR`; never the player's own folder.
- Push, tag and release only with the owner's explicit OK.
