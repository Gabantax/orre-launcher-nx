#!/bin/sh
# Gate test, on the PC, of the two files sd-extras.js makes for both games, read by the games' own code (port patches 218 and 219;
# needs a prepared games/work/colosseum/tree): every walk found by its skeleton as the PC's reader finds it, every picture drawn, broken
# files refused (ASan + UBSan). $1: pokemon-walks.bin, $2: item-pictures.bin.
set -e
D=$(cd "$(dirname "$0")" && pwd)
HOST=${HOST:-$D/../../work/colosseum/tree/host}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
sed -n '/^enum { BLOB_HEAD/,/^\/\* ---- the lead.s model/p' "$HOST/follower.c" | sed '$d' > "$T/walks.inc"
sed -n '/^static u8\* pack_load/,/^}/p' "$HOST/itemsprites.c" > "$T/items.inc"
grep -q walk_read "$T/walks.inc" && [ -s "$T/items.inc" ]
F="-std=gnu99 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=all -I$T -I$HOST/../ext/sms_gx/src/third_party"
${CC:-cc} $F -D__SWITCH__ -o "$T/t" "$D/test.c" -lm
${CC:-cc} $F -o "$T/pc" "$D/test.c" -lm
ASAN_OPTIONS=detect_leaks=0 "$T/t" "$1" "$2" "$T" > "$T/switch.txt"
ASAN_OPTIONS=detect_leaks=0 "$T/pc" "$1" "$2" "$T" > "$T/pc.txt"
grep '^walk ' "$T/switch.txt" > "$T/a"; grep '^walk ' "$T/pc.txt" > "$T/b"
cmp "$T/a" "$T/b"
grep -v '^walk ' "$T/switch.txt"
echo "PASS: $(wc -l < "$T/a") walks as the PC's reader finds them"
