#!/bin/sh
# Builds the Orre Launcher's NRO (orre/work/orre-launcher.nro), in the Switch build container: launcher.c from Colosseum's
# tree (ORRE_LAUNCHER) with both games' launcher_data.c (their names prefixed colo_ and xd_), SDL2 and the portlibs.
# Needs both games' launcher data: setup.sh build and COLO_GAME=xd setup.sh build first (setup.sh orre runs this).
set -e
H=$(cd "$(dirname "$0")/.." && pwd)
O=$H/orre/work
mkdir -p "$O"
DKP=${DEVKITPRO:-/opt/devkitpro}
PORTLIBS=$DKP/portlibs/switch
CC="$DKP/devkitA64/bin/aarch64-none-elf-gcc"
OBJCOPY="$DKP/devkitA64/bin/aarch64-none-elf-objcopy"
ARCH="-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE"
TREE=$H/port/work/tree
CFLAGS="$ARCH -O2 -g -std=gnu11 -ffunction-sections -fdata-sections -D__SWITCH__ -I$DKP/libnx/include -I$PORTLIBS/include -I$PORTLIBS/include/SDL2 -I$TREE/host"
for f in "$TREE/host/launcher.c" "$H/port/work/launcher/launcher_data.c" "$H/port-xd/work/launcher/launcher_data.c"; do
    [ -f "$f" ] || { echo "orre/build.sh: $f is missing: build both games first (setup.sh build, COLO_GAME=xd setup.sh build)" >&2; exit 1; }
done
$CC $CFLAGS -DORRE_LAUNCHER -c "$TREE/host/launcher.c" -o "$O/launcher.o"
$CC $CFLAGS -DINTER_TTF="\"$TREE/ext/inter/Inter-SemiBold.ttf\"" -c "$H/orre/main.c" -o "$O/main.o"
$CC $CFLAGS -c "$H/port/work/launcher/launcher_data.c" -o "$O/data-colo.o"
$CC $CFLAGS -c "$H/port-xd/work/launcher/launcher_data.c" -o "$O/data-xd.o"
$OBJCOPY --prefix-symbols=colo_ "$O/data-colo.o" "$O/data-colo-p.o"
$OBJCOPY --prefix-symbols=xd_ "$O/data-xd.o" "$O/data-xd-p.o"
LIBS=$("$PORTLIBS/bin/aarch64-none-elf-pkg-config" --libs --static sdl2 egl glapi 2>/dev/null || echo "-lSDL2 -lEGL -lglapi -ldrm_nouveau -lnx")
# (devkitPro's Mesa: the launcher's few shaders need no cache of their own; Mesa is C++, so g++ links)
"$DKP/devkitA64/bin/aarch64-none-elf-g++" -specs=$DKP/libnx/switch.specs -g $ARCH -Wl,--gc-sections -o "$O/orre-launcher.elf" \
    "$O/main.o" "$O/launcher.o" "$O/data-colo-p.o" "$O/data-xd-p.o" -L$PORTLIBS/lib -L$DKP/libnx/lib $LIBS -lz -lnx -lm
VERSION=$(cat "$H/port/work/launcher/version.txt" 2>/dev/null || echo 0.1.0)
"$DKP/tools/bin/nacptool" --create "Orre Launcher" "Colosseum + XD" "$VERSION" "$O/orre-launcher.nacp"
ICON=$H/port/work/launcher/icon.jpg
"$DKP/tools/bin/elf2nro" "$O/orre-launcher.elf" "$O/orre-launcher.nro" --nacp="$O/orre-launcher.nacp" $( [ -f "$ICON" ] && echo --icon="$ICON" )
echo "built: $O/orre-launcher.nro ($(du -k "$O/orre-launcher.nro" | cut -f1) KiB)"
