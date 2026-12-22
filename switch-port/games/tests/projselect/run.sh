#!/bin/sh
# Gate test of port patch 99zzzzzzzb-sms-gx-switch-proj-select (SMS_GX_PROJ_SELECT), on the PC, ~2 s.
#   run.sh [TREE]     TREE: a prepared game tree with the patch (default games/work/xd/tree; Colosseum's is the same file)
# - generator: sms_gx's own genFS (tevranges/make_dump.py cuts it out of TREE's gx_shader.cpp) and the one before the
#   patch (the patch taken back from that file) write every program of both games' seeds:
#     SMS_GX_PROJ_SELECT=0: byte for byte the old sources, with 99zzzzzt/v/w off and on;
#     default: each program differs from the old one only in proj()'s line, and no program keeps the `?:` one.
# - GL (llvmpipe, tevranges/fseq.c, every output float and discard compared): the arena floor's programs (Colosseum
#   seed 732 731 961 1428 1429) and a program reading v_tc7, whose q fseq's vertex shader makes 0 (the case the
#   select exists for), old vs new, with 99zzzzzt/v/w off and on. Negative control: proj() without its q == 0 case
#   must be caught on the v_tc7 program.
# Needs gcc, g++, patch, python3, libEGL/libGL with Mesa's surfaceless platform on the host; from the VS Code
# sandbox it runs itself on the host (flatpak-spawn), its files in a temporary folder there (tmpfs: ~25000 files).
set -e
if command -v flatpak-spawn >/dev/null 2>&1 && [ -f /.flatpak-info ]; then exec flatpak-spawn --host sh "$0" "$@"; fi
D=$(cd "$(dirname "$0")" && pwd)
G=$(dirname "$(dirname "$D")")
TREE=${1:-$G/work/xd/tree}
P=$G/port-patches/99zzzzzzzb-sms-gx-switch-proj-select.patch
SRC=$TREE/ext/sms_gx/src/gx_shader.cpp
W=${PROJSELECT_TMP:-$(mktemp -d)}
grep -q projSelectOn "$SRC" || { echo "FAIL: $TREE has no 99zzzzzzzb (projSelectOn)"; exit 1; }
host() { sh -c "$1"; }
rm -rf "$W"; mkdir -p "$W/old/ext/sms_gx/src"
patch -s -R -o "$W/old/ext/sms_gx/src/gx_shader.cpp" "$SRC" "$P"
! grep -q projSelectOn "$W/old/ext/sms_gx/src/gx_shader.cpp" || { echo "FAIL: taking the patch back left projSelectOn"; exit 1; }
python3 "$G/tests/tevranges/make_dump.py" "$TREE" "$W/new.cpp" >/dev/null
python3 "$G/tests/tevranges/make_dump.py" "$W/old" "$W/old.cpp" >/dev/null
I="-I'$TREE/ext/sms_gx/src' -I'$TREE/ext/sms_gx/include'"
host "g++ -std=c++17 -O0 -w $I '$W/new.cpp' -o '$W/new' & g++ -std=c++17 -O0 -w $I '$W/old.cpp' -o '$W/old_gen' &
      gcc -O1 -o '$W/fseq' '$G/tests/tevranges/fseq.c' -lEGL -lGL & wait"
[ -x "$W/new" ] && [ -x "$W/old_gen" ] && [ -x "$W/fseq" ] || { echo "FAIL: a tool did not build"; exit 1; }
TVW="SMS_GX_TEV_CONVERT=1 SMS_GX_IND_FLOAT=1 SMS_GX_TEX_AFFINE=1"
cmd=""
for g in c x; do
  s=$G/shader-keys-seed.bin; [ $g = x ] && s=$G/shader-keys-seed-xd.bin
  for v in old off new oldtvw offtvw newtvw; do mkdir -p "$W/$g/$v"; done
  cmd="$cmd '$W/old_gen' '$s' '$W/$g/old' & SMS_GX_PROJ_SELECT=0 '$W/new' '$s' '$W/$g/off' & '$W/new' '$s' '$W/$g/new' &
       $TVW '$W/old_gen' '$s' '$W/$g/oldtvw' & $TVW SMS_GX_PROJ_SELECT=0 '$W/new' '$s' '$W/$g/offtvw' & $TVW '$W/new' '$s' '$W/$g/newtvw' &"
done
host "$cmd wait" >/dev/null
fail=0
python3 -I - "$W" <<'PY' || fail=1
import os, sys
w = sys.argv[1]
OLD = 'vec2 proj(vec3 t) { return t.xy / (t.z == 0.0 ? 1.0 : t.z); }\n'
NEW = 'vec2 proj(vec3 t) { return t.xy / (t.z + float(t.z == 0.0)); }\n'
bad = 0
for g in 'cx':
    for o, f, n in (('old', 'off', 'new'), ('oldtvw', 'offtvw', 'newtvw')):
        names = sorted(os.listdir('%s/%s/%s' % (w, g, o)))
        if not names or names != sorted(os.listdir('%s/%s/%s' % (w, g, n))):
            print('FAIL: %s %s: no programs or not the same ones' % (g, n)); bad += 1; continue
        changed = 0
        for x in names:
            a = open('%s/%s/%s/%s' % (w, g, o, x)).read()
            if open('%s/%s/%s/%s' % (w, g, f, x)).read() != a:
                print('FAIL: %s %s/%s: SMS_GX_PROJ_SELECT=0 is not the old source' % (g, f, x)); bad += 1
            b = open('%s/%s/%s/%s' % (w, g, n, x)).read()
            if x.endswith('.frag'):
                if OLD in b or (OLD in a) != (NEW in b) or b.replace(NEW, OLD) != a:
                    print('FAIL: %s %s/%s: more than proj() changed' % (g, n, x)); bad += 1
                changed += a != b
            elif a != b:
                print('FAIL: %s %s/%s: a vertex shader changed' % (g, n, x)); bad += 1
        print('%s %s: %d programs, %d fragment programs with the new proj()' % (g, n, len(names) // 2, changed))
        if not changed: print('FAIL: nothing changed'); bad += 1
sys.exit(1 if bad else 0)
PY
# GL: the floor family and a v_tc7 reader, old vs new
for v in old new oldtvw newtvw neg; do mkdir -p "$W/gl/$v"; done
q7=$(grep -l 'proj(v_tc7)' "$W"/c/old/*.frag | head -1)
[ -n "$q7" ] || { echo "FAIL: no seed program reads proj(v_tc7)"; exit 1; }
for k in 00732 00731 00961 01428 01429 $(basename "$q7" .frag); do
  for v in old new oldtvw newtvw; do cp "$W/c/$v/$k.frag" "$W/gl/$v/"; done
done
sed 's|return t.xy / (t.z + float(t.z == 0.0));|return t.xy / t.z;|' "$W/c/new/$(basename "$q7")" > "$W/gl/neg/$(basename "$q7")"
mkdir -p "$W/gl/negold"; cp "$W/c/old/$(basename "$q7")" "$W/gl/negold/"
if host "LIBGL_ALWAYS_SOFTWARE=1 '$W/fseq' '$W/gl/negold' '$W/gl/neg' 2" >/dev/null 2>&1; then
  echo "FAIL: the negative control (no q == 0 case) was not caught"; fail=1
else
  echo "negative control caught"
fi
host "LIBGL_ALWAYS_SOFTWARE=1 '$W/fseq' '$W/gl/old' '$W/gl/new' 4 && LIBGL_ALWAYS_SOFTWARE=1 '$W/fseq' '$W/gl/oldtvw' '$W/gl/newtvw' 4" \
  > "$W/gl.txt" 2>&1 || fail=1
grep -v '^renderer' "$W/gl.txt"
rm -rf "$W"
[ $fail = 0 ] && echo PASS || { echo FAIL; exit 1; }
