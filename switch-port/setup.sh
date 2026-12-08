#!/bin/sh
# Builds the Switch port from scratch, or again after a change. Needs git, podman and node (the launcher's own
# files are read by launcher/gen.js, as the launcher reads them), and ImageMagick for the NRO's icon.
#
#   ./setup.sh            all of it: fetch, image, mesa, build
#   ./setup.sh fetch      the PC port and the decomp at their pins (pins.env), into work/
#   ./setup.sh image      the build container (localhost/colo-switch-build, or COLO_IMAGE) from port/Containerfile
#   ./setup.sh mesa       Mesa 20.1 with the port's shader cache patch, into work/deps/mesa
#   ./setup.sh build      the launcher's data (launcher/gen.js), then the port: port/work/tree/build/colosseum.nro
#   COLO_GAME=xd ./setup.sh [step]   Pokémon XD instead: port-xd/ on work/pokemon-colosseum-xd -> port-xd/work/tree/build/xd-game/xd.nro
#   ./setup.sh orre       the Orre Launcher (one Homebrew Menu entry for both games) -> orre/work/orre-launcher.nro;
#                         both games built first
#
# work/pokemon-colosseum is the PC port, never changed; its switch/ folder is a link to port/, so what the
# build or port/refresh-patches.py changes lands in this folder. Nothing here needs the game's files: the
# disc image is only needed on the Switch, to play.
set -e
H=$(cd "$(dirname "$0")" && pwd)
. "$H/pins.env"
W=$H/work
# Colosseum: port/ on the PC port at PORT_COMMIT; XD (COLO_GAME=xd): port-xd/ on its own checkout at XD_PORT_COMMIT
if [ "$COLO_GAME" = xd ]; then
    PORT=$W/pokemon-colosseum-xd SW=port-xd PIN=$XD_PORT_COMMIT
else
    PORT=$W/pokemon-colosseum SW=port PIN=$PORT_COMMIT
fi
export COLO_MOUNT=$H   # (the container mounts this folder, so that the switch/ link resolves in it)
export COLO_IMAGE=${COLO_IMAGE:-localhost/colo-switch-build}
STEP=${1:-all}

fetch_repo() {   # dir repo commit
    [ -d "$1/.git" ] || git clone -q "$2" "$1"
    git -C "$1" cat-file -e "$3^{commit}" 2>/dev/null || git -C "$1" fetch -q origin
    git -C "$1" checkout -q "$3"
}

if [ "$STEP" = all ] || [ "$STEP" = fetch ]; then
    mkdir -p "$W/deps"
    echo "== the PC port at ${PIN%${PIN#????????}} ($SW)"
    fetch_repo "$PORT" "$PORT_REPO" "$PIN"
    echo "== the decomp at ${DECOMP_COMMIT%${DECOMP_COMMIT#????????}}"
    fetch_repo "$W/deps/pkmn-colosseum" "$DECOMP_REPO" "$DECOMP_COMMIT"
    if [ "$COLO_GAME" = xd ]; then
        echo "== XD's decomp at ${XD_DECOMP_COMMIT%${XD_DECOMP_COMMIT#????????}}"
        fetch_repo "$W/deps/pkmn-xd" "$XD_DECOMP_REPO" "$XD_DECOMP_COMMIT"
    fi
    if [ ! -L "$PORT/switch" ]; then
        [ -e "$PORT/switch" ] && { echo "setup.sh: $PORT/switch is there and not the link to $SW/: move it away first" >&2; exit 1; }
        ln -s "../../$SW" "$PORT/switch"
    fi
fi
if [ "$STEP" = all ] || [ "$STEP" = image ]; then
    if [ -n "$FORCE_IMAGE" ] || ! podman image exists "$COLO_IMAGE"; then
        echo "== the build image"
        podman build -t "$COLO_IMAGE" -f "$H/port/Containerfile" "$H/port"
    fi
fi
if [ "$STEP" = all ] || [ "$STEP" = mesa ]; then
    if [ ! -f "$W/deps/mesa/install/opt/devkitpro/portlibs/switch/lib/libEGL.a" ] || [ "$STEP" = mesa ]; then
        echo "== Mesa"
        (cd "$PORT" && ./switch/run-in-container.sh ./switch/build-mesa.sh)
    fi
fi
if [ "$STEP" = all ] || [ "$STEP" = build ]; then
    echo "== the launcher (from ../src, launcher/switch.json)"
    command -v node >/dev/null 2>&1 || { echo "setup.sh: node is needed: the launcher is built from its own files" >&2; exit 1; }
    node "$H/launcher/gen.js" "$H/$SW/work/launcher" "$PORT"
    # the NRO's icon: the launcher's own (build/icon.png), 256x256 JPEG on the launcher's backdrop colour
    ICON_SRC=$(dirname "$H")/build/icon.png ICON=$H/$SW/work/launcher/icon.jpg
    if [ ! -f "$ICON" ] || [ "$ICON_SRC" -nt "$ICON" ]; then
        if command -v magick >/dev/null 2>&1; then IM=magick; elif command -v convert >/dev/null 2>&1; then IM=convert; else IM=; fi
        if [ -n "$IM" ]; then $IM "$ICON_SRC" -resize 256x256 -background '#420d2b' -flatten -quality 92 "$ICON"
        else echo "setup.sh: no ImageMagick (magick or convert): the NRO keeps the default icon" >&2; fi
    fi
    echo "== the port"
    (cd "$PORT" && COLO_GAME=${COLO_GAME:-colosseum} ./switch/run-in-container.sh ./switch/build.sh)
    if [ "$COLO_GAME" = xd ]; then echo "built: $H/port-xd/work/tree/build/xd-game/xd.nro"
    else echo "built: $H/port/work/tree/build/colosseum.nro"; fi
fi
if [ "$STEP" = orre ] || { [ "$STEP" = all ] && [ -f "$H/port/work/launcher/launcher_data.c" ] && [ -f "$H/port-xd/work/launcher/launcher_data.c" ]; }; then
    echo "== the Orre Launcher (both games' launcher data)"
    (cd "$H/port" && ./run-in-container.sh "$H/orre/build.sh")
fi
