#!/bin/sh
# Gate test of host/packsd.c and port patches 197-host-switch-disc-overlay-swap, patch 198-host-switch-
# packs-models-on-sd and 196-host-switch-pack-models-literal (tests/packsd/harness.c says what it runs).
#   run.sh <colosseum|xd> <disc image> <generations file> [patched tree's host/]
# Builds the start and the model files as patched and as before the patches (patch -R), both for the Switch, on the PC
# under ASan, opens every pack model's file and compares what the game would read (each archive's header and its model,
# unpacked); then the patched build again with a small cache, a file let go and made again as it's opened, while a
# second thread reads the files. Prints the start's time and memory of both.
set -e
D=$(cd "$(dirname "$0")" && pwd)
GAME=${1:?colosseum or xd}; DISC=${2:?disc image}; PACKS=${3:?generations file}
H=${4:-$D/../../work/$GAME/tree/host}
PP=$D/../../port-patches
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
XD=0; [ "$GAME" = xd ] && XD=1
FILES="dvd.c packlooks.c packanims.c packsd.c packsd.h packnames.h"
[ $XD = 1 ] && FILES="$FILES xd/packs.c" || FILES="$FILES pokemonpacks.c shadowmoves.inc shadowmoves.h"
mkdir -p "$T/new/host/xd"
for f in $FILES; do cp "$H/$f" "$T/new/host/$f"; done
# the code as it was: the patches taken back out of a copy (OLD_HOST: a folder of it instead)
mkdir -p "$T/old/host/xd"
for f in $FILES; do s=${OLD_HOST:-$H}/$f; [ -f "$s" ] || s=$H/$f; cp "$s" "$T/old/host/$f"; done
if [ -z "$OLD_HOST" ]; then
    for p in $(ls "$PP" | grep -E '^19[678]-' | LC_ALL=C sort -r); do patch -s -R -p1 -d "$T/old" -i "$PP/$p" --no-backup-if-mismatch >/dev/null 2>&1 || true; done
fi
rm -f "$T/old/host/packsd.c"
# colo.h: the game's memory a buffer of the test's (as tests/packsync's), and the tree's own declarations
{
    sed -n '1,/^gptr colo_low_alloc/p' "$D/../packsync/include/colo.h" | grep -v '^gptr colo_low_alloc\|^void colo_log'
    echo '#include <signal.h>'
    echo "#define GAME_ID \"$([ $XD = 1 ] && echo GXXE01 || echo GC6E01)\""
    # (its declarations, from colo_log's to the end, less its closing extern "C" and #endif)
    sed -n '/^void colo_log(const char\* fmt/,$p' "$H/colo.h" | head -n -4 | grep -v 'COLO_PACKS_FILE_MIB'
    echo '#endif'
} > "$T/colo.h"
# the game's LZSS writer, which the build from before the patches makes Colosseum's archives with (host/hdmodels.c)
{
    echo '#include "colo.h"'; echo '#include <stdlib.h>'
    echo 'static void put_be32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }'
    sed -n '/^#define RING 4096u/,/^#define MATCH_MAX/p' "$H/hdmodels.c"
    sed -n '/^\/\* Greedy, through chains/,/^\/\* ---- finding and caching/p' "$H/hdmodels.c" | grep -v '^/\* ---- finding'
} > "$T/lzss.c"
CC=${CC:-cc}
F="-std=gnu11 -O1 -g -w -fpermissive -fno-common -fsanitize=address,undefined -fno-sanitize-recover=all -DCOLO_XD=$XD -I$T"
for v in new old; do
    O=$T/$v/o; mkdir -p "$O"
    cp "$T/colo.h" "$T/$v/host/colo.h"
    for f in $(cd "$T/$v/host" && ls *.c xd/*.c 2>/dev/null); do
        case $f in dvd.c) X=-DCOLO_DISC_SWAP;; *) X=-D__SWITCH__;; esac
        $CC $F $X -I"$T/$v/host" -c "$T/$v/host/$f" -o "$O/$(echo $f | tr / _).o"
    done
    $CC $F -I"$T/$v/host" -c "$D/harness.c" -o "$O/harness.o"
    $CC $F -I"$T/$v/host" -c "$T/lzss.c" -o "$O/lzss.o"
    # every other function the files name: one that stops the test if it's ever called
    prlimit --as=4000000000 -- python3 -I - "$O" <<'EOF'
import subprocess, sys, glob
d = sys.argv[1]
objs = glob.glob(d + '/*.o')
nm = lambda *a: subprocess.run(['nm', *a], capture_output=True, text=True).stdout.split('\n')
defined = {l.split()[-1] for l in nm('--defined-only', *objs) if len(l.split()) >= 3}
libc = {l.split()[-1].split('@')[0] for f in ('/lib/x86_64-linux-gnu/libc.so.6', '/usr/lib/libc.so.6', '/lib64/libc.so.6')
        for l in nm('-D', '--defined-only', f) if l.strip()}
missing = sorted({l.split()[-1] for l in nm('-u', *objs) if l.strip() and not l.endswith(':') and l.split()[0] == 'U'} - defined - libc)
missing = [n for n in missing if not n.startswith('_') or n.startswith('__real_')]
with open(d + '/stubs.c', 'w') as o:
    o.write('#include <stdio.h>\n#include <stdlib.h>\n')
    for n in missing: o.write('void %s(void) { fprintf(stderr, "packsd: %s called\\n"); abort(); }\n' % (n, n))
EOF
    $CC $F -c "$O/stubs.c" -o "$O/stubs.oo"
    $CC $F -o "$T/$v/run" "$O"/*.o "$O/stubs.oo" -lpthread
done
export ASAN_OPTIONS=detect_leaks=0
# (the file by a link in the test's folder: its index, <file>.index, is made there)
ln -s "$(readlink -f "$PACKS")" "$T/gen.bin"; PACKS=$T/gen.bin
echo "packsd: before the patches:"; "$T/old/run" "$DISC" "$PACKS" "$T/old.txt"
n=$(wc -l < "$T/old.txt")
[ "$n" -gt 0 ] || { echo "packsd: FAIL: no model files"; exit 1; }
same() {   # $1: what was run
    cmp "$T/old.txt" "$T/new.txt" || { diff "$T/old.txt" "$T/new.txt" | head; echo "packsd: FAIL ($1): the game would read other models than before"; exit 1; }
    grep -q ' model 0000000000000000$' "$T/new.txt" && { echo "packsd: FAIL ($1): a model can't be read"; exit 1; }
    return 0
}
echo "packsd: patched, no index yet:"; "$T/new/run" "$DISC" "$PACKS" "$T/new.txt" 2>&1 | tee "$T/log1"; same "no index"
grep -q "index made" "$T/log1" && [ -s "$PACKS.index" ] || { echo "packsd: FAIL: no index made"; exit 1; }
echo "packsd: patched, from the index:"; "$T/new/run" "$DISC" "$PACKS" "$T/new.txt" 2>&1 | tee "$T/log2"; same "index"
grep -q "read from the index" "$T/log2" || { echo "packsd: FAIL: the index wasn't read"; exit 1; }
# a broken index (a byte changed in its image; then cut short; then another file's key): walked again, made again
printf 'X' | dd of="$PACKS.index" bs=1 seek=$(( $(stat -c %s "$PACKS.index") / 2 )) conv=notrunc status=none
echo "packsd: patched, a byte of the index changed:"; "$T/new/run" "$DISC" "$PACKS" "$T/new.txt" 2>&1 | tee "$T/log3"; same "changed index"
grep -q "read from the index" "$T/log3" && { echo "packsd: FAIL: a changed index was read"; exit 1; }
truncate -s -1000 "$PACKS.index"
"$T/new/run" "$DISC" "$PACKS" "$T/new.txt" 2>"$T/log4"; same "short index"
grep -q "read from the index" "$T/log4" && { echo "packsd: FAIL: a short index was read"; exit 1; }
printf 'Z' | dd of="$PACKS.index" bs=1 seek=8 conv=notrunc status=none   # (the file's size in the key)
"$T/new/run" "$DISC" "$PACKS" "$T/new.txt" 2>"$T/log5"; same "other file's index"
grep -q "read from the index" "$T/log5" && { echo "packsd: FAIL: another file's index was read"; exit 1; }
"$T/new/run" "$DISC" "$PACKS" "$T/new.txt" 2>"$T/log6"; same "index made again"
grep -q "read from the index" "$T/log6" || { echo "packsd: FAIL: the index wasn't made again"; exit 1; }
echo "packsd: patched, a 8 MiB cache, every file let go and made again, read by a second thread meanwhile:"
COLO_PACK_MODEL_CACHE_MB=8 COLO_PACK_MODEL_KEEP_S=0 PACKSD_TEST_CYCLE=1 "$T/new/run" "$DISC" "$PACKS" "$T/cycle.txt"
sort -n "$T/cycle.txt" | cmp - "$T/old.txt" || { echo "packsd: FAIL: a model made again isn't the same"; exit 1; }
echo "packsd: PASS ($n model files, each the same as before the patches: without the index, from it, with a broken one, and made again after being let go)"
