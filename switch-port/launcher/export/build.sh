#!/bin/sh
# Builds the PC program orre-bake (export.c): build.sh <the program to write>
# CC, CXX: the compilers (cc, c++), CFLAGS, LDFLAGS: more for them; SYSTEM: windows or mac (none: this one); WINDRES
# GEN: the folder with hero-colors-data.h, which gen.js writes at a Switch build (the newest one's when not given)
set -e
OUT=${1:?the program to write}
H=$(cd "$(dirname "$0")" && pwd)
P=$(cd "$H/../.." && pwd)
S=$H/../src/host
GAME=${GAME:-$P/work/pokemon-colosseum}
[ -n "$GEN" ] || GEN=$P/games/work/colosseum/launcher
[ -f "$GEN/hero-colors-data.h" ] || { echo "orre-bake: no $GEN/hero-colors-data.h: run ./setup.sh build once, or set GEN" >&2; exit 1; }
[ -d "$GAME/ext/sms_gx" ] || { echo "orre-bake: no $GAME: run ./setup.sh fetch first" >&2; exit 1; }
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
INC="-include $H/compat.h -I$H -I$GEN -I$S/model -I$S/core -I$P/games/src/host -I$GAME -D_FILE_OFFSET_BITS=64 -D_GNU_SOURCE -DCOLO_PACKSD_EXPORT"
[ "$SYSTEM" = mac ] && INC="$INC -I$H/include-mac"
[ "$SYSTEM" = windows ] && INC="$INC -D__USE_MINGW_ANSI_STDIO=1"
for f in "$H/export.c" "$P/games/src/host/packsd.c" "$S"/core/*.c "$S"/model/titlebake.c "$S"/model/titlemodels.c "$S"/model/titlejuke.c \
         "$S"/model/logobake.c "$S"/model/shadowanim.c "$S"/model/dexpacks.c "$S"/model/dexdisc.c "$S"/model/dexhsd.c "$S"/model/dexwalk.c \
         "$S"/model/heroretarget.c "$S"/model/disc.c; do
    ${CC:-cc} -std=gnu11 -O2 -w $CFLAGS $INC -c "$f" -o "$B/$(basename "$f").o" &
done
${CXX:-c++} -std=gnu++17 -O2 -w $CFLAGS $INC -c "$S/model/title_logo.cpp" -o "$B/title_logo.cpp.o" &
wait   # (a source that didn't compile leaves no object: the link names what it lacks)
if [ "$SYSTEM" = windows ]; then   # (paths with any letters: the program's code page is UTF-8)
    cp "$H/utf8.manifest" "$B/"
    (cd "$B" && echo '1 24 "utf8.manifest"' > m.rc && ${WINDRES:-windres} m.rc -o m.o)
fi
${CXX:-c++} -o "$OUT" "$B"/*.o $LDFLAGS -lm -lpthread
