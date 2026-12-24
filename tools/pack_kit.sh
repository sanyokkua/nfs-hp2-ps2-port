#!/bin/bash
# The installer's kit folder (tools/make_dmg.sh; tests install from it without a DMG): what the player's Mac needs to build the game.
#   tools/pack_kit.sh <new folder>       Needs build/deps and the compiled shaders (build/release/shaders).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
KIT="${1:?usage: tools/pack_kit.sh <new folder>}"
[ ! -e "$KIT" ] || { echo "$KIT is there already"; exit 1; }
mkdir -p "$KIT"/{bin,mac,libs,licenses,games/hp2,build/{shaders,games}}; KIT="$(cd "$KIT" && pwd)"; cd "$ROOT"
cp installer/probe.py "$KIT/bin/probe"
cp installer/install_steps.sh "$KIT/bin/install_steps.sh"
chmod 755 "$KIT/bin/probe" "$KIT/bin/install_steps.sh"
cp mac/build_game.sh mac/assemble_app.sh mac/copy_disc.py mac/hp2_disc.py "$KIT/mac/"
cp games/hp2/game.json "$KIT/games/hp2/"
cp VERSION "$KIT/"
tools/make_icon.sh "$KIT/hp2.icns"
cp build/deps/lib/libSDL3.0.dylib build/deps/lib/libMoltenVK.dylib "$KIT/libs/"
# build/: the sources in the places sources.txt names, no generated code (build_game.sh makes it from the player's disc)
rsync -a --exclude work --exclude __pycache__ --exclude headless_stubs.cpp --exclude eefloat_soft_test.cpp engine "$KIT/build/"
rsync -a --exclude tests --exclude metal --exclude __pycache__ overlay "$KIT/build/"
rsync -a --exclude tests --exclude game.json games/hp2 "$KIT/build/games/"
cp VERSION "$KIT/build/"
cp build/release/shaders/*.spv.h "$KIT/build/shaders/"
rsync -a build/deps/include "$KIT/build/"
