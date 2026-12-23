#!/bin/sh
# Gate tests, on the PC, of COLO_NATIVE_FX (docs/native-fx.md). No build needed, < 2 s. scope_test with ASan + UBSan;
# fx_test is arithmetic on fixed arrays, built plain -O2 (with the sanitizers it alone took 1.5 s).
#  scope_test: games/src/host/nativefx.cpp itself, with a stand-in GX thread queue (include/): unset = nothing queued or
#              called (the old way, byte for byte); =1 = the marks queued 1 then 0 in order; no GX thread = called at once
#  fx_test:    a software MODEL of patch 133's stage-3 layer (fx3Begin, the draw's factors, fx3End's composite), not the
#              patched gx_render.cpp: the same particle draws the old way (frame, scale 1.5) and the new way (1x layer)
set -e
D=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -f "$T"/fx_test "$T"/scope_test; rmdir "$T"' EXIT
F="-std=gnu++17 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all"
${CXX:-c++} $F -I"$D/include" -o "$T/scope_test" "$D/scope_test.cpp" & a=$!
${CXX:-c++} -std=gnu++17 -O2 -Wall -Wextra -Werror -o "$T/fx_test" "$D/fx_test.cpp" & b=$!
wait $a; wait $b
env -u COLO_NATIVE_FX NFX_CASE=off NFX_FORWARD=1 "$T/scope_test"
COLO_NATIVE_FX=1 NFX_CASE=queued NFX_FORWARD=1 "$T/scope_test"
COLO_NATIVE_FX=1 NFX_CASE=direct NFX_FORWARD=0 "$T/scope_test"
"$T/fx_test"
