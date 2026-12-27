#!/bin/sh
# Gate test, on the PC, of COLO_PARTICLE_BULK (decomp patch 9981-switch-particle-bulk-vertices, psbulk.h): the
# particles' pipe bytes with the block path are the old ones, byte for byte, with the same GX calls between them.
# $1: the game's mirror with the patches applied (default games/work/colosseum/tree/build/mirror, after a build).
#  old:     psdisp.c with patch 9981's psdisp.c part taken back (every value its own pipe store, as GXVert.h)
#  bulk:    psdisp.c as patched, COLO_PARTICLE_BULK on: one call per primitive (or per PS_BULK_CAP bytes)
#  off:     as patched, COLO_PARTICLE_BULK=0
#  pc:      as patched, without COLO_SWITCH (the PC port's build: the GXVert.h writers)
# 6000 random particles through psDispSubMakePolygon (all four branches, forms of up to 255 vertices),
# psDispSubPointTrail and psDispSubAPPSRTPoint; trail alpha past 1 too. ASan + UBSan.
#  host:    games/src/host/particlebulk.cpp itself (host_test.cpp, stand-ins in include/): the switch read once, a
#           block to the GX thread's pipe or, not forwarded, to the pipe itself, whole
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=$D/../..
M=${1:-$G/work/colosseum/tree/build/mirror}
P=$G/decomp-patches/9981-switch-particle-bulk-vertices.patch
grep -q 'psbulk.h' "$M/src/game/psdisp.c" || { echo "FAIL: $M has no decomp patch 9981 (build first, or give a patched mirror)"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir "$T/old"
# (only psdisp.c's part, taken back from the patched file: the old file as the patches before 9981 leave it)
python3 -I - "$P" > "$T/psdisp.patch" <<'PY'
import sys
t = open(sys.argv[1]).read()
i = t.index('diff --git a/src/game/psdisp.c')
j = t.find('\ndiff --git', i + 1)
print(t[i:] if j < 0 else t[i:j + 1], end='')
PY
patch -s -R -o "$T/old/psdisp.c" "$M/src/game/psdisp.c" "$T/psdisp.patch"
! grep -q 'psbulk' "$T/old/psdisp.c" || { echo "FAIL: taking patch 9981 back left psbulk in psdisp.c"; exit 1; }
F="-std=gnu99 -fno-builtin -O2 -g -fsigned-char -fno-strict-aliasing -fwrapv -w -fgnu89-inline -fsanitize=address,undefined -fno-sanitize-recover=all"
L="-no-pie -Wl,--unresolved-symbols=ignore-all -lm"
I="-include $D/mock_gx.h -I$M/include -I$M/src -I$M"
${CC:-cc} $F $I -DCOLO_SWITCH=1 -DPSDISP_C="\"$T/old/psdisp.c\"" -o "$T/t_old" "$D/bulk_test.c" "$D/stubs.c" $L & a=$!
${CC:-cc} $F $I -DCOLO_SWITCH=1 -DPB_PATCHED -DPSDISP_C="\"$M/src/game/psdisp.c\"" -o "$T/t_new" "$D/bulk_test.c" "$D/stubs.c" $L & b=$!
${CC:-cc} $F $I -DPSDISP_C="\"$M/src/game/psdisp.c\"" -o "$T/t_pc" "$D/bulk_test.c" "$D/stubs.c" $L & c=$!
${CXX:-c++} -std=gnu++17 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -D__SWITCH__ \
    -I"$D/include" -o "$T/t_host" "$D/host_test.cpp" & h=$!
wait $a; wait $b; wait $c; wait $h
env -u COLO_PARTICLE_BULK PB_WANT=1 "$T/t_host"
COLO_PARTICLE_BULK=0 PB_ENV=0 PB_WANT=0 "$T/t_host"
COLO_PARTICLE_BULK=1 PB_ENV=1 PB_WANT=1 "$T/t_host"
printf 'old:  '; "$T/t_old" "$T/old.log"
printf 'bulk: '; "$T/t_new" "$T/bulk.log" 1
printf 'off:  '; "$T/t_new" "$T/off.log" 0
printf 'pc:   '; "$T/t_pc" "$T/pc.log"
r=0
for k in bulk off pc; do
    if cmp -s "$T/old.log" "$T/$k.log"; then echo "PASS $k = old ($(wc -c < "$T/old.log") log bytes, $(grep -c '^P' "$T/old.log") pipe runs)"
    else echo "FAIL $k differs from old:"; diff "$T/old.log" "$T/$k.log" | head -5; r=1; fi
done
exit $r
