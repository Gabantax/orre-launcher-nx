#!/bin/sh
# Gate tests of the load-spike patches (2026-12-21, console profile of build 56027084: title -> save list):
#   173-host-switch-language-ahead      lang.c   the language members' overlays the same, made ahead or in place
#   174-host-switch-pack-sprites-into-tail packs.c poke_face/poke_body's added entries byte for byte the same
#   175-host-switch-fairy-picture-runs  fairy.c  the Fairy type's pictures the same (Colosseum and XD, real font)
#   176-host-switch-orre-gradient-same  panel.c  the panels' shades and gradients the same
# Each harness is built from the files as patched ($1: a patched tree's host/, default games/work/colosseum/tree/host after
# a build) and from a copy with the patch taken back out (patch -R: the code as it was), for the Switch (-D__SWITCH__),
# under ASan/UBSan; run.sh compares what both made. Needs cc and the PC port's checkout (work/pokemon-colosseum).
set -e
D=$(cd "$(dirname "$0")" && pwd)
SW=$D/../../..
H=${1:-$D/../../work/colosseum/tree/host}
CO=${COLO_CHECKOUT:-$SW/work/pokemon-colosseum}
P=$D/../../port-patches
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/new/host" "$T/new/ext"
for f in hdmodels.c language.c pokemonpacks.c types.c orrepanel.c; do
    [ -f "$H/$f" ] || { echo "loadspikes: no $H/$f"; exit 1; }
    cp "$H/$f" "$T/new/host/"
done
for f in colo.h game.h hdfont.c typeicons.h shadowmoves.h shadowmoves.inc; do cp "$CO/host/$f" "$T/new/host/"; done
for f in orrepanel.h orrelook.h i18n.h packsd.h packnames.h; do cp "$SW/games/src/host/$f" "$T/new/host/"; done
cp -r "$CO/ext/stb" "$T/new/ext/"; cp "$CO/ext/inter/Inter-SemiBold.ttf" "$T/new/host/"
grep -q lang_ahead_take "$T/new/host/hdmodels.c" || { echo "loadspikes: $H/hdmodels.c hasn't the patches"; exit 1; }
cp -r "$T/new" "$T/old"
for p in 176-host-switch-orre-gradient-same 175-host-switch-fairy-picture-runs \
         174-host-switch-pack-sprites-into-tail 173-host-switch-language-ahead; do
    patch -s -R -p1 -d "$T/old" -i "$P/$p.patch"
done
# LOADSPIKES_MUTATE='<file>|<sed script>': a change to the patched copy only, to see the test catch it
if [ -n "$LOADSPIKES_MUTATE" ]; then
    mf=${LOADSPIKES_MUTATE%%|*}; ms=${LOADSPIKES_MUTATE#*|}
    cp "$T/new/host/$mf" "$T/m"; sed -i "$ms" "$T/new/host/$mf"
    cmp -s "$T/m" "$T/new/host/$mf" && { echo "loadspikes: the mutation changed nothing"; exit 2; }
fi
CC=${CC:-cc}
export ASAN_OPTIONS=detect_leaks=0   # (the overlays are kept, as the real colo_disc_overlay keeps them)
F="-std=gnu11 -O1 -g -w -fno-common -fsanitize=address,undefined -fno-sanitize-recover=all -D__SWITCH__ -pthread"
# every other function a file names: one that stops the test if it is ever called
stubs() {
    python3 -I - "$@" <<'PY'
import subprocess, sys
out, objs = sys.argv[1], sys.argv[2:]
nm = lambda *a: subprocess.run(['nm', *a], capture_output=True, text=True).stdout.split('\n')
defined = {l.split()[-1] for l in nm('--defined-only', *objs) if len(l.split()) >= 3}
libc = set()
for f in ('/usr/lib/libc.so.6', '/lib/x86_64-linux-gnu/libc.so.6', '/lib64/libc.so.6', '/usr/lib/libm.so.6', '/lib/x86_64-linux-gnu/libm.so.6'):
    try: libc |= {l.split()[-1].split('@')[0] for l in nm('-D', '--defined-only', f) if l.strip()}
    except Exception: pass
missing = sorted({l.split()[-1] for l in nm('-u', *objs) if l.strip() and not l.endswith(':') and l.split()[0] == 'U'} - defined - libc)
missing = [n for n in missing if not n.startswith('_') or n.startswith('__real_')]
with open(out, 'w') as o:
    o.write('#include <stdio.h>\n#include <stdlib.h>\n')
    for n in missing: o.write('void %s(void) { fprintf(stderr, "loadspikes: %s called\\n"); abort(); }\n' % (n, n))
PY
}
build() {   # build <old|new> <name> <harness.c> <extra flags...>: $T/<v>/<name>
    v=$1; n=$2; src=$3; shift 3
    C=$T/$v/host; B=$T/$v/$n; mkdir -p "$B"
    $CC $F -I"$C" "$@" -c "$D/$src" -o "$B/h.o"
    case $n in fairy|fairyxd) $CC $F -I"$C" -Wa,-I"$C" "$@" -c "$C/hdfont.c" -o "$B/font.o" ;; esac
    case $n in panel) $CC $F -I"$C" -c "$C/orrepanel.c" -o "$B/panel.o"; $CC $F -I"$C" -Wa,-I"$C" -c "$C/hdfont.c" -o "$B/font.o" ;; esac
    stubs "$B/stubs.c" "$B"/*.o
    $CC $F -c "$B/stubs.c" -o "$B/stubs.o"
    $CC $F -o "$B/run" "$B"/*.o -lm
}
for v in old new; do
    X=; [ $v = new ] && X=-DLANG_AHEAD
    build $v lang lang.c $X
    build $v packs packs.c
    build $v fairy fairy.c -DCOLO_XD=0
    build $v fairyxd fairy.c -DCOLO_XD=1
    build $v fairynoise fairy.c -DCOLO_XD=0 -DFAIRY_NOISE
    build $v panel panel.c
done
fail() { echo "loadspikes: FAIL: $*"; exit 1; }

# language members: the same overlays, the first archive before the thread made anything, the rest after
for v in old new; do mkdir "$T/$v/lang/out"; "$T/$v/lang/run" "$T/$v/lang/pack" "$T/$v/lang/out" 2> "$T/$v/lang/err" || { cat "$T/$v/lang/err"; fail "lang ($v)"; }; done
grep 'lang:' "$T/new/lang/err" || true
for a in topmenu common title; do cmp "$T/old/lang/out/$a.fsys.bin" "$T/new/lang/out/$a.fsys.bin" || fail "the overlay of $a.fsys differs"; done
# the thread's results are what the later archives took: spoilt, they must change those (and not the first one's members
# the thread hadn't made, nor common.fsys's m4, which the pack folder lacks)
mkdir "$T/new/lang/poison"; rm -rf "$T/new/lang/pack"
LANG_POISON=1 "$T/new/lang/run" "$T/new/lang/pack" "$T/new/lang/poison" 2>/dev/null || fail "lang (poisoned)"
for a in common title; do cmp -s "$T/old/lang/out/$a.fsys.bin" "$T/new/lang/poison/$a.fsys.bin" && fail "$a.fsys didn't take the thread's members"; done

# pack sprites
for v in old new; do mkdir "$T/$v/packs/out"; "$T/$v/packs/run" "$T/$v/packs/out" 2> "$T/$v/packs/err" || { cat "$T/$v/packs/err"; fail "packs ($v)"; }; done
grep 'entries added' "$T/new/packs/err"
for a in face body; do cmp "$T/old/packs/out/$a.bin" "$T/new/packs/out/$a.bin" || fail "poke_$a.fsys's rebuild differs"; done

# the Fairy type's pictures
for n in fairy fairyxd fairynoise; do
    for v in old new; do "$T/$v/$n/run" > "$T/$v/$n/out.bin" 2> "$T/$v/$n/err" || { cat "$T/$v/$n/err"; fail "$n ($v)"; }; done
    cmp "$T/old/$n/out.bin" "$T/new/$n/out.bin" || fail "the $n pictures differ"
    echo "$n: $(wc -c < "$T/new/$n/out.bin") bytes of pictures the same"
done

# the panels' shades and gradients
for v in old new; do "$T/$v/panel/run" > "$T/$v/panel/out.bin" 2> "$T/$v/panel/err" || { cat "$T/$v/panel/err"; fail "panel ($v)"; }; done
cmp "$T/old/panel/out.bin" "$T/new/panel/out.bin" || fail "the panels differ"
echo "panel: $(wc -c < "$T/new/panel/out.bin") bytes of pictures the same"
echo "loadspikes: PASS"
