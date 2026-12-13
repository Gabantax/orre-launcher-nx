#!/bin/sh
# The Switch's Story editor against the PC launcher's: storyedit-test.sh <Colosseum .iso> <XD .iso> [out dir]
# (node runs on the host: flatpak-spawn --host when there is no node here)
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${3:-$here/../../work/storyedit-test}
rm -rf "$out"; mkdir -p "$out"
node=node; command -v node >/dev/null || node="flatpak-spawn --host node"
$node "$here/storyedit-test.js" "$out" "$1" "$2"
cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$out/storyedit_test" "$here/storyedit_test.c" "$here/../src/host/storyedit.c"
for g in colosseum xd; do
    mkdir -p "$out/$g/c"
    "$out/storyedit_test" "$out/$g" "$out/$g/c"
    rm "$out/$g/c/versions-saved.txt"
    diff -r "$out/$g/js" "$out/$g/c" >/dev/null || { echo "FAIL: $g differs (diff -r $out/$g/js $out/$g/c)"; exit 1; }
done
echo "PASS: the Switch compiles every version as the PC launcher does"
