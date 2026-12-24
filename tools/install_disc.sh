#!/bin/bash
# SPDX-License-Identifier: MIT
# Your disc image (.iso, USA SLUS-20362) into game/extracted, as the installer does it for players (mac/copy_disc.py):
# NFSHP2/ as on the disc, data/ = the program.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
ISO="${1:?usage: tools/install_disc.sh <disc image .iso>}"
mkdir -p game
/usr/bin/python3 -IB mac/copy_disc.py "$ISO" game/extracted
echo "game: game/extracted ($(du -sh game/extracted | cut -f1))"
