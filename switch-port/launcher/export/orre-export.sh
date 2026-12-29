#!/bin/sh
# Makes everything the Orre Launcher reads from the player's own discs, on a PC, for the SD card, in one run:
#   sh orre-export.sh <colosseum iso> <xd iso or -> <the SD card's switch folder, or one to copy onto it> [sd-extras.js options]
# It builds orre-bake (export.c says what it makes) and has sd-extras.js run it beside its own work. Players use the SD
# Maker (tools/sdmaker), which has both. Needs a C and C++ compiler and node (on a desktop sandbox run it on the host).
set -e
H=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 3 ] || { sed -n 2,6p "$0" >&2; exit 2; }
CISO=$1; XISO=$2; OUT=$3; shift 3
B=$H/../../work/orre-bake
mkdir -p "$B"
sh "$H/build.sh" "$B/orre-bake"
[ "$XISO" = - ] || set -- --xd "$XISO" "$@"
exec node "$H/../../sd-extras.js" --colosseum "$CISO" --sd "$OUT" --bake "$B/orre-bake" "$@"
