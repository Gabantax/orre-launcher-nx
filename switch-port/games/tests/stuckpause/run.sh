#!/bin/sh
# Gate test, on the PC: when the stuck check pauses (src/host/stuckpause.h, port patch 99zzzzi-host-switch-stuck-check-paused),
# and that host/os.c still decides as test.c copies it. $1: the patched tree's host/os.c (default: XD's, after a build).
set -e
D=$(cd "$(dirname "$0")" && pwd)
OS=${1:-$D/../../work/xd/tree/host/os.c}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
for want in 'if (colo_switch_stuck_paused(now, wait_quiet)) { changed = now; continue; }' 'if (r != last) {' 'last = r; changed = now; logged = 0;' \
    '(r && still >= 2)' 'const int due = r ? still >= limit : still >= never_limit' 'never_limit = 6 * limit' \
    'struct timespec w = {0, 250000000}; nanosleep(&w, NULL);'; do
    grep -qF "$want" "$OS" || { echo "FAIL: host/os.c no longer has '$want': test.c's copy of the stuck check is out of date"; exit 1; }
done
${CC:-cc} -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I"$D/../../src/host" -o "$T/test" "$D/test.c"
"$T/test"
