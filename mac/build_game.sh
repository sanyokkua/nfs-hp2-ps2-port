#!/bin/bash
# NFS Hot Pursuit 2. GPL-3.0-or-later.
# Builds the game's binary on the player's Mac from their own disc's files (Apple's Command Line Tools only):
#   build_game.sh translate <kit> <game folder> <work>          the program and the sound driver to C++ (CLT python3)
#   build_game.sh compile   <kit> <libs> <work> <out binary>    compile on the performance cores, link
# kit (tools/make_dmg.sh): build/ has the repository's sources in their places (engine/, overlay/, games/hp2/, VERSION) and
# include/ (SDL3). Output: `PROGRESS <0-100> <text>` lines, on failure one `ERROR <message>` line and exit 1.
# Objects newer than their source are kept (a run again goes on). HP2_BUILD_JOBS=<n> sets the jobs.
set -euo pipefail
die() { echo "ERROR $1"; exit 1; }
usage() { sed -n '3,6p' "$0" >&2; exit 2; }
[ $# -ge 4 ] || usage
MODE="$1" KIT="$2"

translate() {      # <game folder> <work>
  local game="$1" src="$2/src" gen="$2/src/engine/work/recomp/gen"
  [ ! -f "$gen/.done" ] || return 0
  echo "PROGRESS 5 Translating the game's program to C++"
  rm -rf "$src" && mkdir -p "$2" && cp -R "$KIT/build" "$src"          # a copy: the translated program goes beside the sources
  /usr/bin/python3 -I "$src/engine/ps2/translate/ee.py" --elf "$game/data/SLUS_203.62" --game "$src/games/hp2/program.txt" --out "$gen" >&2 || die "The game's program could not be translated."
  echo "PROGRESS 80 Translating the sound driver"
  /usr/bin/python3 -I "$src/engine/ps2/translate/iop.py" --irx "$game/NFSHP2/IRX253/STREAM.IRX" --out "$gen" >&2 || die "The sound driver could not be translated."
  touch "$gen/.done"
}

compile_one() {     # one job line: "<-O level>\t<extra flag or ->\t<object>\t<source>" (paths may have spaces)
  local opt extra o src l flags=()
  IFS=$'\t' read -r opt extra o src <<< "$1"
  while IFS= read -r l; do flags+=("$l"); done < "$OBJ/flags.txt"
  [ "$OBJ/$o" -nt "$src" ] && return 0
  [ "$extra" = - ] && extra=
  nice -n 10 "$CXX" "${flags[@]}" $opt $extra -c "$src" -o "$OBJ/$o.part" 2>>"$OBJ/compile.log" && mv "$OBJ/$o.part" "$OBJ/$o"
}

compile() {        # <libs> <work> <out>
  local libs="$1" work="$2" out="$3" src="$2/src" jobs n f o extra pid sdk made
  CXX="$(xcrun -f clang++)" || die "No clang++ was found (Command Line Tools)."
  sdk="$(xcrun --sdk macosx --show-sdk-path)" || die "No macOS SDK was found (Command Line Tools)."
  [ -f "$src/engine/work/recomp/gen/.done" ] || die "The game's program has not been translated."
  OBJ="$work/obj"
  export OBJ CXX
  mkdir -p "$OBJ/generated" "$(dirname "$out")"
  jobs="${HP2_BUILD_JOBS:-$(/usr/sbin/sysctl -n hw.perflevel0.physicalcpu 2>/dev/null || /usr/sbin/sysctl -n hw.ncpu)}"
  # the settings menu's font, compiled in: the .ttf's bytes as "0x.., " text (overlay/overlay.cmake makes the same file)
  /usr/bin/xxd -i < "$src/overlay/fonts/Roboto-Medium.ttf" > "$OBJ/generated/overlay_font.inc" || die "The settings menu's font could not be read."
  # one flag a line, as engine/CMakeLists.txt has them for the hp2 target (tests/test_build_game.py compares)
  printf '%s\n' -isysroot "$sdk" -std=c++17 -arch arm64 -mmacosx-version-min=15.0 -w -fno-strict-aliasing -ffp-contract=off -frounding-math \
    -include "$src/engine/src/mac/web/compat_posix.h" -DHP2_HOST_MAIN '-DOVERLAY_PREFIX="HP2"' \
    "-DOVERLAY_PORT_VERSION=\"$(head -1 "$src/VERSION")\"" \
    "-I$src/engine/src/mac" "-I$src/engine/src/mac/web" "-I$src/engine/recomp/runtime" "-I$src/engine/ps2" "-I$src/engine/ps2/metal" "-I$src/engine/work/recomp/gen" \
    "-I$src/include" "-I$src/overlay" "-I$src/overlay/third_party/imgui" "-I$src/overlay/third_party/imgui/backends" \
    "-I$src/games/hp2" "-I$OBJ/generated" > "$OBJ/flags.txt"
  : > "$OBJ/jobs.txt"; : > "$OBJ/compile.log"
  for f in "$src"/engine/work/recomp/gen/*.cpp; do printf -- '-O1\t-\tgen_%s.o\t%s\n' "$(basename "$f")" "$f" >> "$OBJ/jobs.txt"; done
  while IFS= read -r f; do
    case "$f" in ''|'#'*) continue ;; *native_movie.cpp) extra=-fwrapv ;; *.mm) extra=-fobjc-arc ;; *) extra=- ;; esac
    o="${f//\//_}.o"
    printf -- '-O2\t%s\t%s\t%s\n' "$extra" "$o" "$src/$f" >> "$OBJ/jobs.txt"
  done < "$src/engine/src/mac/sources.txt"
  n=$(wc -l < "$OBJ/jobs.txt" | tr -d ' ')
  export -f compile_one
  ( tr '\n' '\0' < "$OBJ/jobs.txt" | xargs -0 -P "$jobs" -n 1 /bin/bash -c 'compile_one "$0"' ) &
  pid=$!
  trap 'pkill -TERM -P $pid 2>/dev/null; kill $pid 2>/dev/null; exit 143' TERM INT
  while kill -0 $pid 2>/dev/null; do
    made=$(find "$OBJ" -maxdepth 1 -name '*.o' | wc -l | tr -d ' ')
    echo "PROGRESS $((95 * made / n)) Compiling: $made of $n"
    sleep 2
  done
  wait $pid || { tail -20 "$OBJ/compile.log" >&2; die "Compiling the game failed (the log has the compiler's message)."; }
  trap - TERM INT
  echo "PROGRESS 96 Linking"
  cut -f3 "$OBJ/jobs.txt" | sed "s|^|$(printf '%s' "$OBJ" | sed 's/[&|\\]/\\&/g')/|" > "$OBJ/link.txt"
  sed -i '' 's/\(.*\)/"\1"/' "$OBJ/link.txt"
  "$CXX" -isysroot "$sdk" -arch arm64 -mmacosx-version-min=15.0 -o "$out" "@$OBJ/link.txt" "$libs/libSDL3.0.dylib" \
    -framework Metal -framework QuartzCore -framework Foundation -framework CoreGraphics \
    -Wl,-rpath,@executable_path/../Frameworks -Wl,-headerpad_max_install_names >&2 || die "Linking the game failed."
  echo "PROGRESS 100 Built"
}

case "$MODE" in
  translate) [ $# -eq 4 ] || usage; translate "$3" "$4" ;;
  compile) [ $# -eq 5 ] || usage; compile "$3" "$4" "$5" ;;
  *) usage ;;
esac
