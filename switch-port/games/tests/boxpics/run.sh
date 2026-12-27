#!/bin/sh
# Gate test, on the PC, of host/boxpics.h: the PC box's pictures unpacked as the game's decoder does, and nothing read
# outside a broken archive (ASan + UBSan). $@: poke_body.fsys / poke_dance.fsys of the player's own discs, every
# picture of them compared too.
set -e
D=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=gnu99 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/t" "$D/test.c"
"$T/t" "$@"
