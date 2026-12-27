#!/bin/sh
# Gate tests, on the PC, of the game-thread savings (port patches 118-128). The NEON ones need AArch64: they run
# in an ubuntu:24.04 container with qemu (network for apt the first time; image localhost/colo-a64-test is kept).
# $1: the patched tree's host/types.c (default: games/work/colosseum/tree/host/types.c, after a build)
# $2: XD's patched ext/sms_gx/src/gx_fifo.cpp (patch 124's test; default: games/work/xd/tree/..., after a build of XD)
set -e
D=$(cd "$(dirname "$0")" && pwd)
S=$D/../../src/host
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=gnu11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -I"$S" -o "$T/hdkeep" "$D/hdkeep_test.c"
"$T/hdkeep"
python3 -I "$D/movecheck_test.py" "${1:-$D/../../work/colosseum/tree/host/types.c}" > "$T/movecheck.c"
${CC:-cc} -std=gnu11 -O2 -w -fsanitize=address,undefined -o "$T/movecheck" "$T/movecheck.c"
"$T/movecheck"
# (the container sees only the project folder, not /tmp)
P=$(command -v podman >/dev/null && echo "" || echo "flatpak-spawn --host")
$P podman image exists localhost/colo-a64-test || printf 'FROM docker.io/library/ubuntu:24.04\nRUN apt-get update && apt-get install -y --no-install-recommends gcc-aarch64-linux-gnu libc6-dev-arm64-cross qemu-user\n' |
    $P podman build -t localhost/colo-a64-test -f - "$D"
$P podman run --rm -v "$D/../..:/g:ro" localhost/colo-a64-test sh -c 'aarch64-linux-gnu-gcc -O2 -static -ffp-contract=off -march=armv8-a -Wall -Werror -I/g/src/host -o /tmp/t /g/tests/opt/mtxneon_test.c && qemu-aarch64 /tmp/t && aarch64-linux-gnu-gcc -O2 -static -march=armv8-a -Wall -Werror -I/g/src/host -o /tmp/l /g/tests/opt/ldfneon_test.c && qemu-aarch64 /tmp/l && aarch64-linux-gnu-gcc -O2 -static -march=armv8-a -Wall -Werror -I/g/src/ext/sms_gx/src -o /tmp/d /g/tests/opt/dlfind_test.c && qemu-aarch64 /tmp/d'
"$D/wbase.sh"
# XD's FIFO ring writes (patch 124), from XD's patched tree (after a build of XD)
python3 -I "$D/pipering_test.py" "${2:-$D/../../work/xd/tree/ext/sms_gx/src/gx_fifo.cpp}" > "$T/pipering.cpp"
${CXX:-c++} -std=gnu++20 -O2 -w -fsanitize=address,undefined -o "$T/pipering" "$T/pipering.cpp"
"$T/pipering"
SMS_GX_PIPE_STORE=0 "$T/pipering"
# XD's API commands stored straight into its FIFO ring (patch 128): same output with SMS_GX_XF_DIRECT on and off
X=$D/../../work/xd/tree/ext/sms_gx/src
python3 -I "$D/xfdirect_test.py" "$X/gx_api.cpp" "$X/gx_fifo.cpp" > "$T/xfdirect.cpp"
${CXX:-c++} -std=gnu++20 -O2 -w -fsanitize=address,undefined -o "$T/xfdirect" "$T/xfdirect.cpp"
"$T/xfdirect" > "$T/xf-off.txt"
SMS_GX_XF_DIRECT=1 "$T/xfdirect" | cmp - "$T/xf-off.txt" && echo "PASS xfdirect: on = off"
