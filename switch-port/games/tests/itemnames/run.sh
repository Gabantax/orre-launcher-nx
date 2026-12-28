#!/bin/sh
# Gate test of port patch 234: host/language.c's colo_language_disc_text finds the disc's own text under a language pack's,
# for both games' message lists. Needs a prepared games/work/colosseum/tree.
set -e
D=$(cd "$(dirname "$0")" && pwd)
HOST=${HOST:-$D/../../work/colosseum/tree/host}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
sed -n '/^gptr colo_language_disc_text/,/^}/p' "$HOST/language.c" > "$T/cut.inc"
grep -q rd16 "$T/cut.inc"
grep -q 'gptr s = colo_language_disc_text(key);' "$HOST/itemsprites.c"
for xd in 0 1; do
  ${CC:-cc} -std=gnu99 -O1 -g -Wall -fsanitize=address,undefined -fno-sanitize-recover=all -DCOLO_XD=$xd -I"$T" -o "$T/t" "$D/test.c"
  "$T/t"
done
