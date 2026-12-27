#!/bin/sh
# Builds the Orre Launcher's NRO (launcher/orre/work/orre-launcher.nro), in the Switch build container: launcher.c from Colosseum's
# tree (ORRE_LAUNCHER) with both games' launcher_data.c (their names prefixed colo_ and xd_), SDL2 and the portlibs.
# Needs both games' launcher data: setup.sh build and COLO_GAME=xd setup.sh build first (setup.sh orre runs this).
# It draws with deko3d, as the games do: every launcher source gets -include gfx/lgfx_remap.h (SDL's 2D renderer calls become
# lgfx's, on gldk), linked with gldk (games/src/ext/sms_gx/src/gldk), uam (Colosseum's build: tree/build/gldk/uam_hidden.o)
# and libdeko3d. LAUNCHER_GL=1: the OpenGL NRO as before (SDL's GLES2 renderer on Mesa), the fallback.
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
# (the launcher's sources include each other by bare name, from whatever folder; its generated headers come from Colosseum's gen.js run,
# horizon.h and frametap.h from games/src, "ext/..." from the game's tree)
GEN=$H/games/work/colosseum/launcher
SRC=$H/launcher/src/host
INC="-I$SRC -I$GEN -I$H/games/src/host -I$TREE -I$TREE/host"
for d in "$SRC"/*/; do INC="$INC -I${d%/}"; done
# (whether XD's game takes the Story editor's quotes, shiny, chests, TMs and Poké Spots: its own gen.js header, as the header
# included is Colosseum's; storyedit.h SE_XD_GAME_EXTRAS; not found: off)
XD_EXTRAS=$(sed -n 's/^#define LNC_GAME_STORYEXTRAS \([01]\)$/\1/p' "$H/games/work/xd/launcher/launcher_text.h" 2>/dev/null)
INC="$INC -DSE_XD_GAME_EXTRAS=${XD_EXTRAS:-0}"
# (no path of the building machine in the NRO: __FILE__ in the single-file libraries' asserts carried it)
NOPATH="-ffile-prefix-map=$H=. -ffile-prefix-map=$(realpath "$H")=."
CFLAGS="$ARCH $NOPATH -O2 -g -std=gnu11 -ffunction-sections -fdata-sections -D__SWITCH__ -I$DKP/libnx/include -I$PORTLIBS/include -I$PORTLIBS/include/SDL2 $INC"
CXXFLAGS="$ARCH $NOPATH -O2 -g -std=gnu++17 -ffunction-sections -fdata-sections -D__SWITCH__ $INC"
# why: gldk from Colosseum's prepared tree, not games/src: the game's gldk patches (games/port-patches, e.g. patch 178's
# command list ring, patch 184's SMS_GX_DK_PRESENT_TIMES) are applied there only, so the launcher drew with an older gldk.
# The tree is needed anyway (uam_hidden.o below). The launcher asks for 3 lists (launcher.c video_up, SMS_GX_DK_SEGMENTS).
GLDK=$TREE/ext/sms_gx/src/gldk
REMAP=
DKOBJS=
if [ "${LAUNCHER_GL:-0}" = 1 ]; then
    echo "launcher/orre/build.sh: the OpenGL NRO (LAUNCHER_GL=1)"
else
    UAMO=$H/games/work/colosseum/tree/build/gldk/uam_hidden.o
    [ -f "$GLDK/gldk_device.cpp" ] || { echo "launcher/orre/build.sh: $GLDK is missing: build Colosseum first (setup.sh build), or LAUNCHER_GL=1" >&2; exit 1; }
    [ -f "$UAMO" ] || { echo "launcher/orre/build.sh: $UAMO is missing: build Colosseum first (setup.sh build), or LAUNCHER_GL=1" >&2; exit 1; }
    REMAP="-include $SRC/gfx/lgfx_remap.h"
    mkdir -p "$O/gldk"
    for f in gldk_device gldk_draw gldk_objects gldk_rewrite gldk_shader; do
        "$DKP/devkitA64/bin/aarch64-none-elf-g++" $ARCH $NOPATH -O2 -g -std=gnu++17 -ffunction-sections -fdata-sections -D__SWITCH__ \
            -I$DKP/libnx/include -I$PORTLIBS/include -I"$(dirname "$UAMO")/uam" -c "$GLDK/$f.cpp" -o "$O/gldk/$f.o"
        DKOBJS="$DKOBJS $O/gldk/$f.o"
    done
    DKOBJS="$DKOBJS $UAMO -L$DKP/libnx/lib -ldeko3d"
fi
for f in "$TREE/ext/inter/Inter-SemiBold.ttf" "$H/games/work/colosseum/launcher/launcher_data.c" "$H/games/work/xd/launcher/launcher_data.c"; do
    [ -f "$f" ] || { echo "launcher/orre/build.sh: $f is missing: build both games first (setup.sh build, COLO_GAME=xd setup.sh build)" >&2; exit 1; }
done
# Every source of the launcher (launcher/src/host and its folders: core/, ui/ ...), built from its copy in the tree (prepare.py puts
# them there, with the generated launcher_text.h beside). A new file needs no line here; its object is named for it, so file names stay
# unique across the folders. launcher.c gets ORRE_LAUNCHER; .cpp go through g++.
OBJS=
for s in $(cd "$SRC" && find . \( -name '*.c' -o -name '*.cpp' \) | sed 's#^\./##' | sort); do
    n=$(basename "$s"); n=${n%.*}
    case "$s" in
        *.cpp) "$DKP/devkitA64/bin/aarch64-none-elf-g++" $CXXFLAGS -I$PORTLIBS/include -I$PORTLIBS/include/SDL2 $REMAP -c "$SRC/$s" -o "$O/$n.o" ;;
        gfx/lgfx.c) $CC $CFLAGS -c "$SRC/$s" -o "$O/$n.o" ;;   # (lgfx itself calls SDL's own GL functions: no remap)
        *) case $n in launcher) def=-DORRE_LAUNCHER ;; *) def= ;; esac
           $CC $CFLAGS $def $REMAP -c "$SRC/$s" -o "$O/$n.o" ;;
    esac
    OBJS="$OBJS $O/$n.o"
done
$CC $CFLAGS -DINTER_TTF="\"$TREE/ext/inter/Inter-SemiBold.ttf\"" -c "$H/launcher/orre/main.c" -o "$O/main.o"
$CC $CFLAGS -c "$H/games/work/colosseum/launcher/launcher_data.c" -o "$O/data-colo.o"
$CC $CFLAGS -c "$H/games/work/xd/launcher/launcher_data.c" -o "$O/data-xd.o"
$OBJCOPY --prefix-symbols=colo_ "$O/data-colo.o" "$O/data-colo-p.o"
$OBJCOPY --prefix-symbols=xd_ "$O/data-xd.o" "$O/data-xd-p.o"
LIBS=$("$PORTLIBS/bin/aarch64-none-elf-pkg-config" --libs --static libcurl sdl2 egl glapi 2>/dev/null || echo "-lcurl -lSDL2 -lEGL -lglapi -ldrm_nouveau -lnx")
# (devkitPro's Mesa: the launcher's few shaders need no cache of their own; Mesa is C++, so g++ links)
"$DKP/devkitA64/bin/aarch64-none-elf-g++" -specs=$DKP/libnx/switch.specs -g $ARCH -Wl,--gc-sections -o "$O/orre-launcher.elf" \
    "$O/main.o"$OBJS "$O/data-colo-p.o" "$O/data-xd-p.o"$DKOBJS -L$PORTLIBS/lib -L$DKP/libnx/lib $LIBS -lz -lnx -lm
VERSION=""   # no version shown
"$DKP/tools/bin/nacptool" --create "Orre Launcher" "Colosseum + XD" "$VERSION" "$O/orre-launcher.nacp"
ICON=$H/games/work/colosseum/launcher/icon.jpg
"$DKP/tools/bin/elf2nro" "$O/orre-launcher.elf" "$O/orre-launcher.nro" --nacp="$O/orre-launcher.nacp" $( [ -f "$ICON" ] && echo --icon="$ICON" )
echo "built: $O/orre-launcher.nro ($(du -k "$O/orre-launcher.nro" | cut -f1) KiB, $([ "${LAUNCHER_GL:-0}" = 1 ] && echo OpenGL || echo deko3d))"
