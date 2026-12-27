#!/bin/sh
# Makes everything the Orre Launcher reads from the player's own discs, on a PC, for the SD card, in one run:
#   sh orre-export.sh <colosseum iso or -> <xd iso or -> <the SD card's switch folder, or one to copy onto it> [sd-extras.js options]
# 1. export.c: what the console otherwise converts at its first start, by the same C code into the same files:
#    orre-launcher/<game>/cache/ (title-models.bin, pokedex.bin; Colosseum's title-music-30.bin, 14 MB, 20-30 s on the
#    console). ALL_POKEMON=1 adds every Pokémon's model (pokemon/<n>.bin, ~150 MB a game), so a party on the title is
#    never converted on the console, not even the first time.
# 2. ../../sd-extras.js (node): what only the PC can make: battle/data.txt (the Pokémon editor), <game>/story/data.txt,
#    the later generations, language packs, heroes, walks (its own options after the third argument, e.g. --languages
#    none). NO_EXTRAS=1 leaves it out.
# Needs a C compiler, SDL2 and node (on a desktop sandbox run it on the host). The console still converts whatever it
# lacks, or what is of another disc or version. Then copy <out>/orre-launcher onto the SD card (FTP, or the card in the PC).
set -e
H=$(cd "$(dirname "$0")" && pwd)
S=$H/../src/host
[ $# -ge 3 ] || { sed -n 2,13p "$0" >&2; exit 2; }
CISO=$1; XISO=$2; OUT=$3; shift 3
B=${TMPDIR:-/tmp}/orre-export-build
mkdir -p "$B/stub"
if [ -z "$GEN" ]; then   # (the launcher's generated headers: a Switch build makes them)
    f=$(find "$H/../.." -name hero-colors-data.h -path '*work*' -exec ls -t {} + 2>/dev/null | head -1)
    [ -n "$f" ] || { echo "no hero-colors-data.h: build the launcher once, or set GEN=<dir>" >&2; exit 1; }
    GEN=$(dirname "$f")
fi
echo 'void colo_log(const char*, ...);' > "$B/stub/colo.h"
INC="-I$B/stub -I$GEN -I$S -I$S/model -I$S/core -I$S/ui -I$S/team -I$S/save $(pkg-config --cflags sdl2)"
SRC="$S/model/mapbg.c $S/model/dexpacks.c $S/team/teambuild.c $S/model/titlemodels.c $S/model/dexmodel.c $S/model/dexdisc.c $S/model/dexhsd.c $S/model/dexwalk.c $S/model/disc.c $S/model/heroretarget.c $S/model/titlejuke.c"
for f in "$S"/core/*.c; do SRC="$SRC $f"; done
${CC:-cc} -std=gnu11 -O2 -w $INC -o "$B/orre-export" "$H/export.c" $SRC $(pkg-config --libs sdl2) -lz -lm -lpthread
"$B/orre-export" "$CISO" "$XISO" "$OUT"
[ -n "$NO_EXTRAS" ] && exit 0
[ "$CISO" != - ] || { echo "sd-extras.js needs the Colosseum disc: left out" >&2; exit 0; }
if [ "$XISO" != - ]; then node "$H/../../sd-extras.js" --colosseum "$CISO" --xd "$XISO" --sd "$OUT" "$@"
else node "$H/../../sd-extras.js" --colosseum "$CISO" --sd "$OUT" "$@"; fi
