#!/bin/sh
# The Switch's Story party against the PC launcher's: storyparty-test.sh <save folder> <colosseum|xd> [out dir]
# (the folder holds pokemon_colosseum.dat or PokemonXD.dat; node runs on the host: flatpak-spawn --host when there is no
# node here). The out dir is removed at the end unless KEEP=1.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${3:-$here/../../work/storyparty-test}
file=pokemon_colosseum.dat; [ "$2" = xd ] && file=PokemonXD.dat
rm -rf "$out"; mkdir -p "$out"
node=node; command -v node >/dev/null || node="flatpak-spawn --host node"
$node "$here/storyparty-test.js" "$1" "$2" > "$out/js.txt"
cc -std=gnu11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$out/storyparty_test" "$here/storyparty_test.c" "$here/../src/host/teambuild.c"
"$out/storyparty_test" "$1/$file" "$2" > "$out/c.txt"
if ! diff "$out/js.txt" "$out/c.txt" > "$out/diff.txt"; then echo "FAIL: $out/diff.txt"; cat "$out/diff.txt"; exit 1; fi
echo "PASS: $(wc -l < "$out/js.txt") lines alike"; cat "$out/c.txt"
[ "$KEEP" = 1 ] || rm -rf "$out"
