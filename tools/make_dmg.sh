#!/bin/bash
# The players' DMG: "NFS Hot Pursuit 2 Installer.app" (the porting kit's SwiftUI installer) with its kit: the sources of the runtime,
# the macOS host, the settings menu and the generator, compiled shaders, SDL3 + MoltenVK + headers for macOS 15+. No game code and no
# game data: the installer builds the game on the player's Mac from their own disc. tests/dmg_no_game_code.sh checks the result.
#   tools/make_dmg.sh            -> build/dmg/NFS-Hot-Pursuit-2-<version>.dmg (+ .sha256)
# Needs: tools/deps.sh (build/deps), the release build (tools/build_release.sh), game/extracted (for the check).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
export PATH="/opt/homebrew/bin:$PATH"
json() { /usr/bin/python3 -IB -c 'import json,sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' "$1" "$2"; }
VERSION="$(cat VERSION)"; NAME="$(json installer/installer.json title)"
[ "$(json installer/installer.json version)" = "$VERSION" ] || { echo "installer/installer.json and VERSION differ: make them the same"; exit 1; }
[ -z "$(git status --porcelain -- engine games mac installer overlay tools LICENSES docs/dmg VERSION CHANGELOG.md LICENSE NOTICE \
        THIRD_PARTY_NOTICES.md)" ] || { echo "uncommitted changes in the kit's sources: commit them first"; exit 1; }
/usr/bin/python3 -IB tools/kit_check.py || exit 1           # the shared code is the porting kit's (kit.lock)
[ -f build/deps/lib/libSDL3.0.dylib ] || { echo "run tools/deps.sh first"; exit 1; }
[ -f game/extracted/data/SLUS_203.62 ] || { echo "game/extracted is missing (tools/install_disc.sh): the check for game code needs it"; exit 1; }
cmake --build build/release --target hp2_shaders >/dev/null
REV="$(git rev-parse --short HEAD)"
OUT="$ROOT/build/dmg"; STAGE="$OUT/stage"; KIT="$OUT/kit"; DMG="$OUT/${NAME// /-}-$VERSION.dmg"
rm -rf "$OUT"
tools/pack_kit.sh "$KIT"
cp -R LICENSES/. "$KIT/licenses/"
cp -R build/deps/share/licenses/. "$KIT/licenses/"
cp LICENSE NOTICE THIRD_PARTY_NOTICES.md "$KIT/"
echo "$NAME for Mac $VERSION ($REV): the source of everything in this kit is $(json installer/installer.json source)/tree/v$VERSION (engine/ = nfshp2-port-win 0.14 da838179 by ZloiKILLER, https://github.com/ZloiKILLER/nfshp2-port-win, with nfshp2-web's patch and this project's changes)" > "$KIT/SOURCE.txt"
mkdir -p "$STAGE"
installer/build_installer.sh "$STAGE" --config "$ROOT/installer/installer.json" --changelog "$ROOT/CHANGELOG.md" --kit "$KIT"
cp docs/dmg/read-me-first.txt "$STAGE/Read me first.txt"
cp THIRD_PARTY_NOTICES.md "$STAGE/Third-party notices.md"
ln -s /Applications "$STAGE/Applications"
hdiutil create -quiet -volname "$NAME" -srcfolder "$STAGE" -fs HFS+ -format UDZO "$DMG"
(cd "$OUT" && shasum -a 256 "$(basename "$DMG")" > "$(basename "$DMG").sha256")
tests/dmg_no_game_code.sh "$DMG"
echo "dmg: $DMG ($(du -h "$DMG" | cut -f1))"
