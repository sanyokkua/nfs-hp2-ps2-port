#!/bin/bash
# The installer's kit folder (tools/make_dmg.sh; tests install from it without a DMG): what the player's Mac needs to build the game.
#   tools/pack_kit.sh <new folder>       Needs build/deps.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
KIT="${1:?usage: tools/pack_kit.sh <new folder>}"
[ ! -e "$KIT" ] || { echo "$KIT is there already"; exit 1; }
mkdir -p "$KIT"/{bin,mac,libs,licenses,games/hp2,build/games}; KIT="$(cd "$KIT" && pwd)"; cd "$ROOT"
cp installer/probe.py "$KIT/bin/probe"
cp installer/install_steps.sh "$KIT/bin/install_steps.sh"
chmod 755 "$KIT/bin/probe" "$KIT/bin/install_steps.sh"
cp mac/build_game.sh mac/assemble_app.sh mac/copy_disc.py mac/hp2_disc.py "$KIT/mac/"
cp games/hp2/game.json "$KIT/games/hp2/"
cp VERSION "$KIT/"
tools/make_icon.sh "$KIT/hp2.icns"
cp build/deps/lib/libSDL3.0.dylib "$KIT/libs/"
# build/: the sources in the places sources.txt names, no generated code (build_game.sh makes it from the player's disc)
rsync -a --exclude work --exclude __pycache__ --exclude headless_stubs.cpp --exclude native_vk.cpp --exclude shaders engine "$KIT/build/"
rsync -a --exclude tests --exclude vulkan --exclude 'imgui_impl_vulkan.*' --exclude __pycache__ overlay "$KIT/build/"
rsync -a --exclude tests --exclude game.json games/hp2 "$KIT/build/games/"
cp VERSION "$KIT/build/"
mkdir -p "$KIT/build/include" && rsync -a build/deps/include/SDL3 "$KIT/build/include/"
