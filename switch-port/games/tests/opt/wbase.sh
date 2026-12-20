#!/bin/sh
# Gate test of port patch 99zi: needs a built Colosseum tree (its IR). Compiles hsd/aobj and hsd/jobj without and with the
# aligned colo_wbase in the build container and runs both under qemu (tests/opt/wbase_test.c).
set -e
D=$(cd "$(dirname "$0")" && pwd); G=$(cd "$D/../.." && pwd)
P=$(command -v podman >/dev/null && echo "" || echo "flatpak-spawn --host")
O=$D/.wbase; rm -rf "$O"; mkdir "$O"; trap 'rm -rf "$O"' EXIT
$P podman run --rm --userns=keep-id -v "$G:/g" localhost/colo-switch-build sh -c '
  for u in aobj jobj; do for v in base align; do
    s="s/x/x/"; [ $v = align ] && s="s/\(@colo_wbase = external dso_local global i8\), align 1\$/\1, align 4294967296/"
    [ $v = base ] && s="s/\(@colo_wbase = external dso_local global i8\), align 4294967296\$/\1, align 1/"
    sed "$s" /g/work/colosseum/tree/build/obj/hsd/$u.be.ll > /tmp/$u.ll
    zig clang --target=arm64-apple-macos11.0-elf -mcpu=cortex-a57 -fno-pic -O2 -ffp-contract=off -Wno-everything -c /tmp/$u.ll -o /g/tests/opt/.wbase/$u-$v.o || exit 1
  done; done'
$P podman run --rm -v "$G:/g:ro" localhost/colo-a64-test sh -c '
  for v in base align; do
    aarch64-linux-gnu-gcc -O2 -static -no-pie -w -Wl,--defsym=colo_wbase=0x100000000 -Wl,--unresolved-symbols=ignore-all \
      -o /tmp/$v /g/tests/opt/wbase_test.c /g/tests/opt/.wbase/aobj-$v.o /g/tests/opt/.wbase/jobj-$v.o || exit 1
    qemu-aarch64 /tmp/$v > /tmp/$v.out || { cat /tmp/$v.out; echo "wbase: $v failed"; exit 1; }
  done
  cmp -s /tmp/base /tmp/align && { echo "wbase: the two builds are the same, nothing tested"; exit 1; }
  cat /tmp/base.out /tmp/align.out; cmp /tmp/base.out /tmp/align.out && echo "wbase: ok"'
