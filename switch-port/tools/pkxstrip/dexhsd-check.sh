#!/bin/sh
# why: pkxstrip's proof with the Switch launcher's own model loader (dexhsd.c, through dexhsd_check.c): for each pair of
# an original .pkx and its stripped copy, the shapes it reads hold the same triangles (by decoded values, winding kept).
#
#   switch-port/tools/pkxstrip/dexhsd-check.sh <original.pkx> <stripped.pkx> [<original> <stripped> ...]
#   switch-port/tools/pkxstrip/dexhsd-check.sh --tree <models folder> <stripped mirror>   (every .pkx in it)
set -e
H=$(cd "$(dirname "$0")" && pwd)
SP=$(cd "$H/../.." && pwd)
S=$SP/launcher/src/host
OUT=${OUT:-${TMPDIR:-/tmp}/pkxstrip-dexhsd}
mkdir -p "$OUT/inc"
[ -f "$OUT/inc/launcher_text.h" ] || node "$SP/launcher/gen.js" "$OUT/inc" >/dev/null
INC="-I$OUT/inc"
for d in "$S" "$S"/*/; do INC="$INC -I${d%/}"; done
gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -Wno-unused-function $INC -o "$OUT/dexhsd_check" "$H/dexhsd_check.c" \
    "$S"/model/disc.c "$S"/model/dexdisc.c "$S"/model/heroretarget.c "$S"/model/dexwalk.c -lm -lpthread
export ASAN_OPTIONS=detect_leaks=0
if [ "$1" = --tree ]; then
  SRC=$2 DST=$3
  (cd "$SRC" && find . -name '*.pkx' | sort) | {
    n=0 bad=0
    while read -r f; do
      a=$("$OUT/dexhsd_check" "$SRC/$f" 2>&1); b=$("$OUT/dexhsd_check" "$DST/$f" 2>&1); n=$((n + 1))
      if [ "$a" != "$b" ] || ! echo "$a" | head -n 1 | grep -q '^shapes'; then echo "DIFFERENT: $f"; bad=$((bad + 1)); fi
    done
    echo "dexhsd.c: $((n - bad)) of $n models read with the same triangles"
    [ "$bad" = 0 ]
  }
  exit
fi
fail=0
while [ $# -ge 2 ]; do
  a=$("$OUT/dexhsd_check" "$1"); b=$("$OUT/dexhsd_check" "$2")
  if [ "$a" = "$b" ] && [ -n "$a" ]; then echo "same  $(echo "$a" | head -n 1), $(echo "$a" | awk '{t += $6} END {print t}') triangles: $1"
  else echo "DIFFERENT: $1"; fail=1; fi
  shift 2
done
exit $fail
