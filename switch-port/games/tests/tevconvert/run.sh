#!/bin/sh
# Equivalence of a TEV generator switch, on the PC (patches 99zzzzzt SMS_GX_TEV_CONVERT, 99zzzzzv SMS_GX_IND_FLOAT).
#   run.sh TREE "OLD_ENV" "NEW_ENV" NEG_FROM NEG_TO [rounds]
# TREE: a prepared game tree (ext/sms_gx/src with the patches). Every program of both games' key seeds is written by
# sms_gx's own generator (tevranges/make_dump.py) with OLD_ENV and with NEW_ENV; fseq draws each pair that differs on
# host GL (llvmpipe) with edge-heavy random varyings, uniforms and textures (odd rounds: linear filtering) and compares
# every output float and discard. Negative control first: in one changed program NEG_FROM made NEG_TO must be caught
# (NEG_IN: a text that program must also have, e.g. a call of the changed function).
# FSEQ_Z1=1: every coordinate's z is 1.0 (for 99zzzzzw SMS_GX_TEX_AFFINE, which is the same only then).
# The runs of 2026-12-21 (TREE = games/work/xd/tree, all PASS):
#   NEG_IN='D = tex.rgb;' run.sh TREE SMS_GX_TEV_CONVERT=0 SMS_GX_TEV_CONVERT=1 'min(c * 255.0, 255.0)' 'min(c * 255.0 - 0.001, 255.0)'
#   NEG_IN="vec3 fv" run.sh TREE SMS_GX_IND_FLOAT=0 SMS_GX_IND_FLOAT=1 '- 0x4B400000) >> 3;' '- 0x4B400000) >> 2;'
#   FSEQ_Z1=1 run.sh TREE SMS_GX_TEX_AFFINE=0 SMS_GX_TEX_AFFINE=1 v_tc0.xy v_tc0.yx 2
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=${GAMES:-$(cd "$D/../.." && pwd)}
TREE=$1; OLD=$2; NEW=$3; NEGF=$4; NEGT=$5; ROUNDS=${6:-4}
W=${TEST_TMP:-$D/work}
rm -rf "$W"; mkdir -p "$W"
host() { if command -v flatpak-spawn >/dev/null 2>&1 && [ -f /.flatpak-info ]; then flatpak-spawn --host sh -c "$1"; else sh -c "$1"; fi; }
python3 "$G/tests/tevranges/make_dump.py" "$TREE" "$W/dump.cpp"
host "g++ -std=c++17 -O1 -w -I'$TREE/ext/sms_gx/src' -I'$TREE/ext/sms_gx/include' '$W/dump.cpp' -o '$W/dump' &&
      gcc -O1 -o '$W/fseq' '$D/fseq.c' -lEGL -lGL"
fail=0; neg=0
for seed in "$G/shader-keys-seed-xd.bin" "$G/shader-keys-seed.bin"; do
    n=$(basename "$seed" .bin)
    mkdir -p "$W/$n/old" "$W/$n/new"
    host "env $OLD '$W/dump' '$seed' '$W/$n/old' >/dev/null && env $NEW '$W/dump' '$seed' '$W/$n/new' >/dev/null"
    rm -f "$W/$n"/*/*.vert
    if [ $neg = 0 ]; then
        f=$(grep -l -F -e "$NEGF" "$W/$n/new"/*.frag | xargs grep -l -F -e "${NEG_IN:-$NEGF}" 2>/dev/null | head -1)
        [ -n "$f" ] || { echo "FAIL: no program has '$NEGF' for the negative control"; exit 1; }
        mkdir -p "$W/neg/a" "$W/neg/b"; cp "$W/$n/old/$(basename "$f")" "$W/neg/a/x.frag"
        python3 -c "import sys; s=open(sys.argv[1]).read(); open(sys.argv[2],'w').write(s.replace(sys.argv[3], sys.argv[4], 1))" "$f" "$W/neg/b/x.frag" "$NEGF" "$NEGT"
        if host "LIBGL_ALWAYS_SOFTWARE=1 ${FSEQ_Z1:+FSEQ_Z1=1 }'$W/fseq' '$W/neg/a' '$W/neg/b' $ROUNDS" >/dev/null 2>&1; then
            echo "FAIL: the negative control ($(basename "$f"): '$NEGF' -> '$NEGT') was not caught"; exit 1
        fi
        echo "negative control caught ($(basename "$f"): '$NEGF' -> '$NEGT')"; neg=1
    fi
    echo "$n: $(ls "$W/$n/new" | wc -l) programs, $(cd "$W/$n" && for f in new/*.frag; do cmp -s "$f" "old/${f#new/}" || echo x; done | wc -l) changed"
    host "LIBGL_ALWAYS_SOFTWARE=1 ${FSEQ_Z1:+FSEQ_Z1=1 }'$W/fseq' '$W/$n/old' '$W/$n/new' $ROUNDS > '$W/out.txt' 2>&1" || fail=1
    grep -v '^renderer' "$W/out.txt" | tail -5
done
rm -rf "$W"
[ $fail = 0 ] && echo PASS || { echo FAIL; exit 1; }
