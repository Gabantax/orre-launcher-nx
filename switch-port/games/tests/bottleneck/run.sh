#!/bin/sh
# Gate test, on the PC: the bottleneck counter's verdicts and lines (src/host/bottleneck_line.h), and that
# bottleneck_summary.py reads what they print.
set -e
D=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -o "$T/test" "$D/test.c"
"$T/test" > "$T/log"
python3 -I "$D/../../bottleneck_summary.py" "$T/log" > "$T/out"
for want in 'frames 600, slow 60 (10.0 %)' 'GPU              45        75.0%         7.5%' 'loading           5         8.3%' \
    'hitches (over 25 ms): 3 printed, 3 more not printed' '140.0 ms  loading  shader compiles 1x 118.0 ms' \
    'GPU draws                                   300.0' \
    '48.0 ms  loading  file reads 3x 31.0 ms 2048 KiB, decompression 2x 6.0 ms' '33.4 ms  GPU      GPU 31.0 ms'; do
    grep -qF "$want" "$T/out" || { echo "FAIL: no '$want' in:"; cat "$T/out"; exit 1; }
done
[ "${1:-}" = -v ] && cat "$T/log" "$T/out"
echo "bottleneck: PASS"
