#!/bin/sh
# Gate tests of host/nativeskin.c (COLO_NATIVE_SKIN, docs/native-skin.md 2.3; the game's side is decomp patch
# 49-switch-native-skin, XD's 9990-switch-native-skin): its palette against the game's SetupEnvelopeModelMtx
# (Colosseum and XD's threshold; main and shadow pass, each with its own vmtx), and its check of a DObj each call
# (Colosseum, and XD's with the list hash a call; one PObj's envelope slots whole a call; the joints handed to the game). On the PC, ASan + UBSan, built as the Switch's host code (-ffp-contract=off), with
# the patched tree's colo.h, so a changed accessor breaks the test.
# $1: the patched tree's host/ (default: games/work/colosseum/tree/host, after a build)
set -e
D=$(cd "$(dirname "$0")" && pwd)
H=${1:-$D/../../../work/colosseum/tree/host}
[ -f "$H/colo.h" ] || { echo "skin: no $H/colo.h (build Colosseum once, or give the tree's host/)"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F="-std=gnu11 -O1 -g -ffp-contract=off -Wall -Wextra -Werror -Wno-unused-function -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined"
# (one compile at a time: ASan builds are large, and the machine may be building the port beside it)
${CC:-cc} $F -DCOLO_XD=0 -I"$H" -o "$T/palette0" "$D/palette_test.c" -lm
${CC:-cc} $F -DCOLO_XD=1 -I"$H" -o "$T/palette1" "$D/palette_test.c" -lm
${CC:-cc} $F -DCOLO_XD=0 -I"$H" -o "$T/validity0" "$D/validity_test.c" -lm
${CC:-cc} $F -DCOLO_XD=1 -I"$H" -o "$T/validity1" "$D/validity_test.c" -lm
"$T/palette0"
"$T/palette1"
"$T/validity0"
"$T/validity1"
# the same on AArch64 (the console's CPU; gcc there would fuse a*b+c without -ffp-contract=off), under qemu in the
# image games/tests/opt/run.sh makes (localhost/colo-a64-test); SKIN_NO_A64=1 skips it
[ -n "$SKIN_NO_A64" ] && exit 0
P=$(command -v podman >/dev/null && echo "" || echo "flatpak-spawn --host")
G=$(cd "$D/../../.." && pwd)
case "$H" in "$G"/*) ;; *) echo "skin: the tree's host/ must lie under $G for the AArch64 run"; exit 1 ;; esac
HC=/g/${H#"$G"/}
$P podman image exists localhost/colo-a64-test || { echo "skin: no localhost/colo-a64-test (games/tests/opt/run.sh makes it)"; exit 1; }
$P podman run --rm -v "$G:/g:ro" localhost/colo-a64-test sh -c "set -e
  for xd in 0 1; do aarch64-linux-gnu-gcc -O2 -static -ffp-contract=off -std=gnu11 -Wall -Werror -Wno-unused-function -DCOLO_XD=\$xd -I$HC -o /tmp/p /g/tests/skin/host/palette_test.c -lm; qemu-aarch64 /tmp/p | tail -2; done
  for xd in 0 1; do aarch64-linux-gnu-gcc -O2 -static -ffp-contract=off -std=gnu11 -Wall -Werror -Wno-unused-function -DCOLO_XD=\$xd -I$HC -o /tmp/v /g/tests/skin/host/validity_test.c -lm; qemu-aarch64 /tmp/v | sed 's/^/aarch64 /'; done"
