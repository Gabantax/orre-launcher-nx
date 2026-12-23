#!/bin/sh
# Gate test of port patches 160-host-switch-packs-sync-on-change and -box-walk (tests/packsync/harness.c says what it runs).
# $1: the patched tree's host/ (default: games/work/colosseum/tree/host, after a build). Builds the syncs as patched
# and with the two patches taken back out (patch -R: the code as it was), both for the Switch, runs both on the same game
# and compares every pad read's memory; then the patched build with COLO_PACKS_SYNC_ALWAYS=1, and with stray writes that
# must make the builds differ, and with COLO_MOVE_CHECK_FAST=0. Every build fills its locals with a pattern
# (-ftrivial-auto-var-init=pattern), as the console's stack holds old data: the gate's first version compared a word it
# never wrote, passed here with -O0's zeroed stack, and never closed on the console.
set -e
D=$(cd "$(dirname "$0")" && pwd)
H=${1:-$D/../../work/colosseum/tree/host}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
for f in pokemonpacks.c mechanics.c types.c species.c evolutions.c rel.c gen6_moves.inc mechanics.h partymoves.h trtext.h i18n.h envonce.h; do
    for from in "$H" "$D/../../src/host" "$D/../../work/colosseum/tree/host"; do [ -f "$from/$f" ] && { cp "$from/$f" "$T/"; break; }; done
    [ -f "$T/$f" ] || { echo "packsync: no $f"; exit 1; }
done
cp "$D/include/colo.h" "$T/colo.h"   # (the stand-in: next to the files, so their "colo.h" is it)
grep -q colo_packs_tables_settled "$T/pokemonpacks.c" || { echo "packsync: $H/pokemonpacks.c hasn't the patch"; exit 1; }
# the code as it was: the patches taken back out of a copy
mkdir -p "$T/was/host"; cp "$T"/*.c "$T"/*.inc "$T/was/host/"
for p in 160-host-switch-packs-sync-on-change 159-host-switch-packs-sync-box-walk; do patch -s -R -p1 -d "$T/was" -i "$D/../../port-patches/$p.patch"; done
CC=${CC:-cc}
F="-ftrivial-auto-var-init=pattern -std=gnu11 -O0 -w -fpermissive -fno-common -fsanitize=address,undefined -fno-sanitize-recover=all"
for v in new old; do
    C=$T; [ $v = old ] && C=$T/was/host
    mkdir "$T/$v"
    for f in pokemonpacks mechanics types species evolutions; do $CC $F -D__SWITCH__ -I"$T" -c "$C/$f.c" -o "$T/$v/$f.o"; done
    $CC $F -D__SWITCH__ -I"$T" -c "$D/harness.c" -o "$T/$v/harness.o"
    # every other function the five files name: one that stops the test if a sync ever calls it
    python3 -I - "$T/$v" <<'EOF'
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
    for n in missing: o.write('void %s(void) { fprintf(stderr, "packsync: %s called\\n"); abort(); }\n' % (n, n))
EOF
    $CC $F -c "$T/$v/stubs.c" -o "$T/$v/stubs.o"
    $CC $F -o "$T/$v/run" "$T/$v"/*.o
done
"$T/old/run" "$T" > "$T/old.txt" 2>/dev/null
"$T/new/run" "$T" > "$T/new.txt" 2> "$T/new.err"
cat "$T/new.err"
cmp "$T/old.txt" "$T/new.txt" || { echo "packsync: FAIL: the patch's syncs left other memory than before (first differing pad read above)"; exit 1; }
# the gate must close on most pad reads (the run's changes come every ~10 reads): two thirds at least
settled=$(sed -n 's/.* pad reads, \([0-9]*\) with the rows settled.*/\1/p' "$T/new.err"); reads=$(wc -l < "$T/old.txt")
[ -n "$settled" ] && [ $((settled * 3)) -ge $((reads * 2)) ] || { echo "packsync: FAIL: the gate skipped only ${settled:-0} of $reads pad reads"; exit 1; }
COLO_PACKS_SYNC_ALWAYS=1 "$T/new/run" "$T" 2>/dev/null | cmp - "$T/old.txt" || { echo "packsync: FAIL with COLO_PACKS_SYNC_ALWAYS=1"; exit 1; }
COLO_MOVE_CHECK_FAST=0 "$T/old/run" "$T" > "$T/old-slow.txt" 2>/dev/null
COLO_MOVE_CHECK_FAST=0 "$T/new/run" "$T" 2>/dev/null | cmp - "$T/old-slow.txt" || { echo "packsync: FAIL with COLO_MOVE_CHECK_FAST=0"; exit 1; }
PACKSYNC_STRAY=1 "$T/old/run" "$T" > "$T/old-stray.txt" 2>/dev/null
PACKSYNC_STRAY=1 "$T/new/run" "$T" 2>/dev/null | cmp -s - "$T/old-stray.txt" && { echo "packsync: FAIL: stray writes left both builds the same: the comparison sees nothing"; exit 1; }
echo "packsync: PASS ($reads pad reads, $settled settled: the same memory after each with the gate and without; stray writes the gate can't know are told apart)"
