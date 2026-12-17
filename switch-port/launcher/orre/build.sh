#!/bin/sh
# Builds the Orre Launcher's NRO (launcher/orre/work/orre-launcher.nro), in the Switch build container: launcher.c from Colosseum's
# tree (ORRE_LAUNCHER) with both games' launcher_data.c (their names prefixed colo_ and xd_), SDL2 and the portlibs.
# Needs both games' launcher data: setup.sh build and COLO_GAME=xd setup.sh build first (setup.sh orre runs this).
set -e
H=$(cd "$(dirname "$0")/../.." && pwd)
O=$H/launcher/orre/work
mkdir -p "$O"
DKP=${DEVKITPRO:-/opt/devkitpro}
PORTLIBS=$DKP/portlibs/switch
CC="$DKP/devkitA64/bin/aarch64-none-elf-gcc"
OBJCOPY="$DKP/devkitA64/bin/aarch64-none-elf-objcopy"
ARCH="-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE"
TREE=$H/games/work/colosseum/tree
# (the launcher's sources include each other by bare name, from whatever folder: -I for host/ and each of its launcher folders; -I $TREE
# for "ext/..." includes of the port's files)
INC="-I$TREE -I$TREE/host"
for d in "$H"/launcher/src/host/*/; do [ -d "$d" ] && INC="$INC -I$TREE/host/$(basename "$d")"; done
CFLAGS="$ARCH -O2 -g -std=gnu11 -ffunction-sections -fdata-sections -D__SWITCH__ -I$DKP/libnx/include -I$PORTLIBS/include -I$PORTLIBS/include/SDL2 $INC"
for f in "$TREE/host/launcher.c" "$H/games/work/colosseum/launcher/launcher_data.c" "$H/games/work/xd/launcher/launcher_data.c"; do
    [ -f "$f" ] || { echo "launcher/orre/build.sh: $f is missing: build both games first (setup.sh build, COLO_GAME=xd setup.sh build)" >&2; exit 1; }
done
# Every source of the launcher (launcher/src/host and its folders: core/, net/, ui/ ...), built from its copy in the tree (prepare.py puts
# them there, with the generated launcher_text.h beside). A new file needs no line here; its object is named for it, so file names stay
# unique across the folders. launcher.c and swonline.c get ORRE_LAUNCHER (the room server without the game's part); .cpp go through g++.
SRC=$H/launcher/src/host
OBJS=
for s in $(cd "$SRC" && find . \( -name '*.c' -o -name '*.cpp' \) | sed 's#^\./##' | sort); do
    n=$(basename "$s"); n=${n%.*}
    case "$s" in
        *.cpp) "$DKP/devkitA64/bin/aarch64-none-elf-g++" $ARCH -O2 -g -std=gnu++17 -ffunction-sections -fdata-sections -D__SWITCH__ $INC -c "$TREE/host/$s" -o "$O/$n.o" ;;
        *) case $n in launcher|swonline) def=-DORRE_LAUNCHER ;; *) def= ;; esac
           $CC $CFLAGS $def -c "$TREE/host/$s" -o "$O/$n.o" ;;
    esac
    OBJS="$OBJS $O/$n.o"
done
$CC $CFLAGS -DINTER_TTF="\"$TREE/ext/inter/Inter-SemiBold.ttf\"" -c "$H/launcher/orre/main.c" -o "$O/main.o"
$CC $CFLAGS -c "$H/games/work/colosseum/launcher/launcher_data.c" -o "$O/data-colo.o"
$CC $CFLAGS -c "$H/games/work/xd/launcher/launcher_data.c" -o "$O/data-xd.o"
$OBJCOPY --prefix-symbols=colo_ "$O/data-colo.o" "$O/data-colo-p.o"
$OBJCOPY --prefix-symbols=xd_ "$O/data-xd.o" "$O/data-xd-p.o"
LIBS=$("$PORTLIBS/bin/aarch64-none-elf-pkg-config" --libs --static sdl2 egl glapi 2>/dev/null || echo "-lSDL2 -lEGL -lglapi -ldrm_nouveau -lnx")
# (devkitPro's Mesa: the launcher's few shaders need no cache of their own; Mesa is C++, so g++ links)
"$DKP/devkitA64/bin/aarch64-none-elf-g++" -specs=$DKP/libnx/switch.specs -g $ARCH -Wl,--gc-sections -o "$O/orre-launcher.elf" \
    "$O/main.o"$OBJS "$O/data-colo-p.o" "$O/data-xd-p.o" -L$PORTLIBS/lib -L$DKP/libnx/lib $LIBS -lmbedtls -lmbedx509 -lmbedcrypto -lz -lnx -lm
VERSION=$(cat "$H/games/work/colosseum/launcher/version.txt" 2>/dev/null || echo 0.1.0)
"$DKP/tools/bin/nacptool" --create "Orre Launcher" "Colosseum + XD" "$VERSION" "$O/orre-launcher.nacp"
ICON=$H/games/work/colosseum/launcher/icon.jpg
"$DKP/tools/bin/elf2nro" "$O/orre-launcher.elf" "$O/orre-launcher.nro" --nacp="$O/orre-launcher.nacp" $( [ -f "$ICON" ] && echo --icon="$ICON" )
echo "built: $O/orre-launcher.nro ($(du -k "$O/orre-launcher.nro" | cut -f1) KiB)"
