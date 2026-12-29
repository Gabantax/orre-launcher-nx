#!/bin/sh
# Test of the index orre-bake makes on a PC (host/packsd.c colo_packsd_export, launcher/export): the console's own read of
# a generations file takes it whatever time the copy of the file got, gives the same image as its own walk, and takes
# neither one of another file nor a damaged one.   export.sh <a generations file>   (gcc, g++; ./setup.sh build once)
set -e
D=$(cd "$(dirname "$0")" && pwd)
P=$D/../../..
[ -f "$1" ] || { sed -n 5p "$0"; exit 2; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir "$T/inc" "$T/gen" "$T/game"
cp "$P/games/src/host/packsd.h" "$T/inc/"
gcc -std=gnu11 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=all -DCOLO_XD=0 -DCOLO_PACKSD_TEST -I"$T/inc" \
    -I"${HOST:-$P/games/work/colosseum/tree/host}" -o "$T/read" "$D/export.c" "$P/games/src/host/packsd.c" -lpthread
sh "$P/launcher/export/build.sh" "$T/orre-bake"
F=$T/gen/rules7.bin
cp "$1" "$F"
[ "$(stat -c %s "$F")" -ge 16777216 ] || head -c 16777216 /dev/zero >> "$F"   # (big enough for an index)
"$T/read" "$F" "$T/own.img" 2> "$T/own.log"
grep -q 'index made' "$T/own.log" || { cat "$T/own.log"; echo "FAIL no index of its own"; exit 1; }
rm "$F.index"
"$T/orre-bake" packs "$T/gen" "$T/game" > "$T/bake.log" || { cat "$T/bake.log"; exit 1; }
takes() { "$T/read" "$F" "$T/pc.img" 2> "$T/pc.log"; cmp "$T/own.img" "$T/pc.img"; grep -q 'read from the index' "$T/pc.log"; }
touch -d '2001-02-03' "$F"; takes || { echo "FAIL the PC's index isn't taken"; exit 1; }
echo "PASS taken with another time, the same image"
cp "$F.index" "$T/good"
printf x | dd of="$F" bs=1 seek=$(($(stat -c %s "$F") - 9)) conv=notrunc 2> /dev/null
"$T/read" "$F" "$T/x.img" 2> "$T/pc.log"; grep -q 'read from the index' "$T/pc.log" && { echo "FAIL another file's index is taken"; exit 1; }
echo "PASS not taken for another file"
cp "$1" "$F"; [ "$(stat -c %s "$F")" -ge 16777216 ] || head -c 16777216 /dev/zero >> "$F"
cp "$T/good" "$F.index"; printf x | dd of="$F.index" bs=1 seek=5000 conv=notrunc 2> /dev/null
if takes; then echo "FAIL a damaged index is taken"; exit 1; fi
echo "PASS a damaged one is made again, the same image"
