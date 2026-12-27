#!/bin/sh
# Gate test, on the PC, of decomp patch 45-switch-lzss-job-slices: the game's LZSS decoder (gs_range_8017F2C4.c as
# patched) gives the same bytes with the job's time slices as without, also when the window and the header are
# overwritten while the job waits (a file decoded outside the job), and never slices outside the job. ASan + UBSan.
# $1: the game's mirror with the patches applied (default games/work/colosseum/tree/build/mirror, after a build).
set -e
D=$(cd "$(dirname "$0")" && pwd)
M=${1:-$D/../../work/colosseum/tree/build/mirror}
grep -q colo_lzss_job "$M/src/game/gs_range_8017F2C4.c" || { echo "FAIL: $M has no decomp patch 45 (build first, or give a patched mirror)"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 -I "$D/mkdata.py" "$T"
${CC:-cc} -std=gnu99 -O1 -g -w -fno-builtin -fsanitize=address,undefined -fno-sanitize-recover=all -I"$M/include" \
    -DLZSS_C="\"$M/src/game/gs_range_8017F2C4.c\"" -o "$T/t" "$D/slice_test.c"
set --
for f in "$T"/*.lzss; do set -- "$@" "$f" "${f%.lzss}.bin"; done
"$T/t" "$@"
