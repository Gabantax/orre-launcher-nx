#!/bin/sh
# Gate test, on the PC, of the in-game settings menu's renderer rows (ext/sms_gx/src/gx_settings.cpp as the port patches
# leave it; 99zzzzzr: their GL work through the GX thread while it runs, 1.5x listed). ThreadSanitizer.
# $1: the patched tree's ext/sms_gx/src (default: games/work/xd/tree/ext/sms_gx/src, after a build)
# $2: the gx_settings.cpp to test (default: the one in $1)
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=$D/../..
X=${1:-$G/work/xd/tree/ext/sms_gx/src}
F=${2:-$X/gx_settings.cpp}
grep -q '99zzzzzr' "$F" || { echo "FAIL: $F has no port patch 99zzzzzr (build first, or give a patched file)"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# (the test's own main and stubs, then the file itself: its anonymous namespace stays its own)
${CXX:-c++} -std=gnu++20 -O1 -g -Wall -Wextra -Wno-unused-parameter -Werror -fsanitize=thread -D__SWITCH__ \
    -I"$X" -I"$X/../include" -I"$X/../../port_headers/port_include" -o "$T/settings" "$D/settings_test.cpp" "$F" -pthread
timeout 30 "$T/settings" || { echo "FAIL settings_test: exit $? (124: a wait never ended)"; exit 1; }
