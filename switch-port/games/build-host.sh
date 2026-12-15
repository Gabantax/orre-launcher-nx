#!/bin/sh
# The Switch port's host side: sms_gx (the renderer) with devkitPro's toolchain, then the link
# (tools/link.py -> tools/link_switch.py): build/colosseum.nro. switch/build.sh runs it.
set -e
P=$(cd "$(dirname "$0")/.." && pwd)
export COLO_TARGET=switch
. "$P/tools/env.sh"
# our Mesa with its shader cache, when switch/build-mesa.sh has built it
M=${COLO_DEPS:-$(dirname "$P")/deps}/mesa/install/opt/devkitpro/portlibs/switch/lib
[ -z "$COLO_MESA_LIB" ] && [ -f "$M/libEGL.a" ] && export COLO_MESA_LIB="$M"
# SMS_GX_BACKEND=deko3d (src/gldk): uam as one object with three visible symbols (build-uam.sh); COLO_GLDK=0 builds without
if [ "${COLO_GLDK:-1}" != 0 ]; then
    export COLO_GLDK_UAM=$("$P/switch/build-uam.sh" | tail -1)
    export GLDK_UAM_DIR=$(dirname "$COLO_GLDK_UAM")/uam
fi
# (configured each time: the deko3d backend comes from the environment above)
cmake -G Ninja -S "$P/ext/sms_gx" -B "$P/build/sms_gx" \
    -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake" -DCMAKE_BUILD_TYPE=Release -DSMS_GX_BUILD_TESTS=OFF -DSMS_GX_VULKAN=OFF > /dev/null
ninja -C "$P/build/sms_gx" -j"$JOBS"
# the GBA core (mGBA, ext/gba_link), for host/gba.c: mGBA as on a Unix (its POSIX file and thread code, which libnx has)
[ -f "$P/build/gba_link/build.ninja" ] || cmake -G Ninja -S "$P/ext/gba_link" -B "$P/build/gba_link" \
    -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake" -DCMAKE_BUILD_TYPE=Release -DUNIX=ON \
    -DCMAKE_C_FLAGS="-D_GNU_SOURCE -D_DEFAULT_SOURCE -DDISABLE_ANON_MMAP -fPIE -I$P/ext/gba_link/switch"
ninja -C "$P/build/gba_link" -j"$JOBS" colo_gba mgba
$PY -I "$P/tools/link.py"
