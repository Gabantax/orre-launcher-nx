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
$PY -I "$P/tools/link.py"
