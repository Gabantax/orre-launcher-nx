#!/bin/sh
# Gate test, on the PC: port patch 99zzzzzzzc (gldk's command lists in rotation, SMS_GX_DK_SEGMENTS). Applies the patch
# to a copy of games/src's gldk files (nothing built needed), checks that gldk_device.cpp turns the ring by the runtime
# count and guards both present returns, then runs test.cpp on the patched gldk_ring.h (the setting, PresentRing, and
# models of the ring behind a parked GPU and of the stream ring's four-presents rule). ASan/UBSan.
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=$D/../..
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/ext/sms_gx/src"
cp -r "$G/src/ext/sms_gx/src/gldk" "$T/ext/sms_gx/src/"
patch -s -p1 -N -d "$T" -i "$G/port-patches/99zzzzzzzc-sms-gx-switch-dk-lists-past-park.patch"
K=$T/ext/sms_gx/src/gldk
grep -q 'D.cur = (D.cur + 1) % D.segs;' "$K/gldk_device.cpp" || { echo "FAIL: the ring does not turn by D.segs"; exit 1; }
grep -q 'kSegments\b' "$K/gldk_device.cpp" "$K/gldk_impl.h" && { echo "FAIL: kSegments (the old fixed count) still used"; exit 1; }
[ "$(grep -c 'waitSerial(D.presents.sent(g_stats.frames, D.serialNext - 1));' "$K/gldk_device.cpp")" = 2 ] \
    || { echo "FAIL: not both present returns wait for the present three before"; exit 1; }
grep -q 'ringSegments(getenv("SMS_GX_DK_SEGMENTS"))' "$K/gldk_device.cpp" || { echo "FAIL: SMS_GX_DK_SEGMENTS not read"; exit 1; }
# the lists past the third after the image heap (they must not take its memory)
h=$(grep -n 'D.heap = newMem' "$K/gldk_device.cpp" | cut -d: -f1); r=$(grep -n 'ringSegments(getenv' "$K/gldk_device.cpp" | cut -d: -f1)
[ -n "$h" ] && [ -n "$r" ] && [ "$r" -gt "$h" ] || { echo "FAIL: the extra lists are made before the image heap"; exit 1; }
${CXX:-c++} -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -I"$K" -o "$T/test" "$D/test.cpp"
"$T/test"
