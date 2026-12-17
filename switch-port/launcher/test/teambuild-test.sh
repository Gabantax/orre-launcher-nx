#!/bin/sh
# The Switch's team builder and room rules against the PC launcher's: teambuild-test.sh <Colosseum .iso> [out dir]
# (node runs on the host: flatpak-spawn --host when there is no node here). The out dir holds data made from the disc:
# it is removed at the end unless KEEP=1.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${2:-$here/../../work/teambuild-test}
rm -rf "$out"; mkdir -p "$out"
node=node; command -v node >/dev/null || node="flatpak-spawn --host node"
$node "$here/teambuild-test.js" "$out" "$1"
cc -std=gnu11 -I"$out" -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$out/teambuild_test" "$here/teambuild_test.c" "$here/../src/host/teambuild.c"
"$out/teambuild_test" "$out" "$out/c.txt"
if ! diff "$out/js.txt" "$out/c.txt" > "$out/diff.txt"; then echo "FAIL: $(grep -c '^<' "$out/diff.txt") lines differ ($out/diff.txt)"; exit 1; fi
echo "PASS: $(wc -l < "$out/js.txt") lines alike (wires, rules lines, summaries, problems, Showdown text both ways)"
[ "$KEEP" = 1 ] || rm -rf "$out"
