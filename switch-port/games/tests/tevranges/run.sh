#!/bin/sh
# Equivalence check of patches 99zzzzzq (SMS_GX_TEV_RANGES) and 99zzzzzr (SMS_GX_COPY_PER_MODE), on the PC.
#   run.sh [TREE] [rounds]     TREE: a prepared game tree (default games/work/xd/tree), built with both patches
# - tev ranges: sms_gx's own generator (make_dump.py cuts it out of TREE's gx_shader.cpp) writes every program of both
#   games' shipped key seeds twice, SMS_GX_TEV_RANGES=0 (the old programs) and default (ranges on); fseq draws each pair
#   on host GL (llvmpipe) with edge-heavy random varyings, uniforms and textures and compares every output float and
#   discard. A negative control first: one program with a clamp made 254 must be caught.
# - copy programs: kCopyFs from TREE's gx_render.cpp, the shared program vs the const-mode one, all 64 modes (copyeq).
# Needs gcc, g++, libEGL/libGL with Mesa's surfaceless platform on the host (in the sandbox it goes via flatpak-spawn).
# Not a gate test: ~2 min per game at 2 rounds.
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=$(dirname "$(dirname "$D")")
TREE=${1:-$G/work/xd/tree}
ROUNDS=${2:-2}
W=${TEVRANGES_TMP:-$G/work/tevranges-test}
rm -rf "$W"; mkdir -p "$W"
host() { if command -v flatpak-spawn >/dev/null 2>&1 && [ -f /.flatpak-info ]; then flatpak-spawn --host sh -c "$1"; else sh -c "$1"; fi; }
python3 "$D/make_dump.py" "$TREE" "$W/dump.cpp"
grep -q tevRangesOn "$TREE/ext/sms_gx/src/gx_shader.cpp" || { echo "FAIL: $TREE has no 99zzzzzq (tevRangesOn)"; exit 1; }
host "g++ -std=c++17 -O1 -w -I'$TREE/ext/sms_gx/src' -I'$TREE/ext/sms_gx/include' '$W/dump.cpp' -o '$W/dump' &&
      gcc -O1 -o '$W/fseq' '$D/fseq.c' -lEGL -lGL && gcc -O1 -o '$W/copyeq' '$D/copyeq.c' -lEGL -lGL"
fail=0
for seed in "$G/shader-keys-seed-xd.bin" "$G/shader-keys-seed.bin"; do
    n=$(basename "$seed" .bin)
    mkdir -p "$W/$n/old" "$W/$n/new"
    host "SMS_GX_TEV_RANGES=0 '$W/dump' '$seed' '$W/$n/old' >/dev/null && '$W/dump' '$seed' '$W/$n/new' >/dev/null"
    rm -f "$W/$n"/*/*.vert
    if [ "$n" = shader-keys-seed-xd ]; then  # the negative control
        f=$(grep -l 'clamp(r, 0, 255)' "$W/$n/old"/*.frag | head -1)
        mkdir -p "$W/neg/a" "$W/neg/b"; cp "$f" "$W/neg/a/x.frag"
        sed 's/clamp(r, 0, 255)/clamp(r, 0, 254)/' "$f" > "$W/neg/b/x.frag"
        if host "LIBGL_ALWAYS_SOFTWARE=1 '$W/fseq' '$W/neg/a' '$W/neg/b' 2" >/dev/null 2>&1; then
            echo "FAIL: the negative control was not caught"; exit 1
        fi
        echo "negative control caught"
    fi
    echo "$n: $(ls "$W/$n/new" | wc -l) programs, $(cd "$W/$n" && for f in new/*.frag; do cmp -s "$f" "old/${f#new/}" || echo x; done | wc -l) changed"
    host "LIBGL_ALWAYS_SOFTWARE=1 '$W/fseq' '$W/$n/old' '$W/$n/new' $ROUNDS > '$W/out.txt' 2>&1" || fail=1
    grep -v '^renderer' "$W/out.txt"
done
python3 - "$TREE/ext/sms_gx/src/gx_render.cpp" "$W" <<'PY'
import re, sys
s = open(sys.argv[1]).read()
for n in ('kCopyVs', 'kCopyFs'):
    open('%s/%s.glsl' % (sys.argv[2], n), 'w').write(re.search(r'static const char\* %s = R"\((.*?)\)";' % n, s, re.S).group(1))
PY
host "LIBGL_ALWAYS_SOFTWARE=1 '$W/copyeq' '$W/kCopyVs.glsl' '$W/kCopyFs.glsl'" 2>&1 || fail=1
rm -rf "$W"
[ $fail = 0 ] && echo PASS || { echo FAIL; exit 1; }
