#!/bin/sh
# Test of host/packsd.c's looks files (COLO_POKEMON_LOOKS) and sd-extras.js's files for them: what the game gets on the
# Switch, against the one file the PC launcher makes for the same settings (looks.js says how).
#   looks.sh <Colosseum disc> <3DS models> <Battle Revolution models> <packs>
# The models folders: the launcher's (usum-models/models, battle-revolution/models), best copies of a few Pokemon: the
# files are made in a folder of the test's (no strips redrawn: the PC's are as they are). gcc, node.
set -e
D=$(cd "$(dirname "$0")" && pwd)
[ $# = 4 ] || { sed -n '4p' "$0"; exit 2; }
H=${HOST:-$D/../../work/colosseum/tree/host}
T=${OUT:-$(mktemp -d)}; [ -n "$OUT" ] || trap 'rm -rf "$T"' EXIT
mkdir -p "$T/inc"
cp "$D/../../src/host/packsd.h" "$T/inc/"
gcc -std=gnu11 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=all -DCOLO_XD=0 -DCOLO_PACKSD_TEST -I"$T/inc" -I"$H" -o "$T/looks" "$D/looks.c" "$D/../../src/host/packsd.c" -lpthread
node "$D/../../../sd-extras.js" --colosseum "$1" --sd "$T/sd" --generations-only --models "$2" --no-strips --pbr "$3" --packs "$4" > "$T/sd-extras.log" 2>&1 || { tail -5 "$T/sd-extras.log"; exit 1; }
node "$D/looks.js" "$T/looks" "$1" "$T/sd/orre-launcher/generations" "$2" "$3" "$4" "$T"
