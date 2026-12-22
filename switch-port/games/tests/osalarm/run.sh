#!/bin/sh
# Gate test of port patch 99zzzzzzs-host-switch-alarm-next-fire (tests/osalarm/harness.c says what it runs).
# $1: the patched tree's host/ (default: games/work/colosseum/tree/host, after a build). Builds host/os.c's alarms as
# patched and with the patch taken back out (patch -R: the code as it was), both for the Switch, drives both the same
# way and compares every step's line; then the patched build with alarm_next spoiled once, which must differ.
# $2 (optional): the old os.c to compare with, in place of patch -R (to try a changed os.c against the one before).
set -e
D=$(cd "$(dirname "$0")" && pwd)
H=${1:-$D/../../work/colosseum/tree/host}
P=$D/../../port-patches/99zzzzzzs-host-switch-alarm-next-fire.patch
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/new" "$T/old/host" "$T/bin"
for f in os.c colo.h game.h horizon.h; do
    [ -f "$H/$f" ] || { echo "osalarm: no $H/$f"; exit 1; }
    cp "$H/$f" "$T/new/"
done
grep -q alarms_may_be_due "$T/new/os.c" || { echo "osalarm: $H/os.c hasn't the patch"; exit 1; }
if [ -n "$2" ]; then cp "$2" "$T/old/host/os.c"
else cp "$T/new/os.c" "$T/old/host/os.c"; patch -s -R -p1 -d "$T/old" -i "$P"; fi
CC=${CC:-cc}
F="-std=gnu11 -O1 -w -D__SWITCH__ -fsanitize=undefined -fno-sanitize-recover=all -I$D/include -I$T/new"
for v in new old; do
    C=$T/new/os.c; [ $v = old ] && C=$T/old/host/os.c
    $CC $F -DOS_C="\"$C\"" -c "$D/harness.c" -o "$T/$v.o"
    # every other function os.c names: one that stops the test if the alarms ever call it
    python3 -I - "$T/$v.o" "$T/$v-stubs.c" <<'PY'
import subprocess, sys
o, out = sys.argv[1], sys.argv[2]
nm = lambda *a: subprocess.run(['nm', *a], capture_output=True, text=True).stdout.split('\n')
libc = set()
for f in ('/lib/x86_64-linux-gnu/libc.so.6', '/usr/lib/libc.so.6', '/lib64/libc.so.6'):
    libc |= {l.split()[-1].split('@')[0] for l in nm('-D', '--defined-only', f) if l.strip()}
und = sorted({l.split()[-1] for l in nm('-u', o) if l.strip()} - libc)
und = [n for n in und if not n.startswith('_')]
with open(out, 'w') as f:
    f.write('#include <stdio.h>\n#include <stdlib.h>\n')
    for n in und: f.write('void %s(void) { fprintf(stderr, "osalarm: %s called\\n"); abort(); }\n' % (n, n))
PY
    $CC -w -c "$T/$v-stubs.c" -o "$T/$v-stubs.o"
    $CC -fsanitize=undefined -o "$T/bin/$v" "$T/$v.o" "$T/$v-stubs.o" -lpthread
done
"$T/bin/old" > "$T/old.txt" 2>/dev/null
"$T/bin/new" > "$T/new.txt" 2> "$T/new.err" || { cat "$T/new.err"; echo "osalarm: FAIL: the patched build stopped"; exit 1; }
cat "$T/new.err"
cmp "$T/old.txt" "$T/new.txt" || { echo "osalarm: FAIL: the patched alarms did something else (first differing step above)"; diff "$T/old.txt" "$T/new.txt" | head -5; exit 1; }
grep -q "steps, [1-9][0-9]* with an alarm due, [1-9][0-9]* deliveries, [1-9][0-9]* handlers run" "$T/new.err" || { echo "osalarm: FAIL: the run hardly used the alarms"; exit 1; }
OSALARM_STRAY=1 "$T/bin/new" 2>/dev/null | cmp -s - "$T/old.txt" && { echo "osalarm: FAIL: a spoiled alarm_next left both builds the same: the comparison sees nothing"; exit 1; }
echo "osalarm: PASS ($(grep -c '^[0-9]' "$T/old.txt") steps, $(grep -c 'fire ' "$T/old.txt") handlers: the same with the patch and without; a spoiled alarm_next is told apart)"
