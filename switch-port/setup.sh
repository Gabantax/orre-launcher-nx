#!/bin/sh
# Builds the Switch port from scratch, or again after a change. Needs git, podman and node (pins.js).
#
#   ./setup.sh            all of it: fetch, image, mesa, build
#   ./setup.sh fetch      pins.env moved to the newest stable release (pins.js), then the PC port and the decomp at those pins, into work/
#   ./setup.sh image      the build container (localhost/colo-switch-build, or COLO_IMAGE) from games/Containerfile
#   ./setup.sh mesa       Mesa 20.1 with the port's shader cache patch, into work/deps/mesa
#   ./setup.sh build      games/work/colosseum/tree/build/colosseum.nro
#   COLO_GAME=xd ./setup.sh [step]   Pokémon XD instead: on work/pokemon-colosseum-xd -> games/work/xd/tree/build/xd-game/xd.nro
#
# work/pokemon-colosseum is the PC port, never changed; its switch/ folder is a link to games/ (XD's checkout too: one folder for both games), so what the
# build or games/refresh-patches.py changes lands in this folder. Nothing here needs the game's files: the
# disc image is only needed on the Switch, to play.
set -e
H=$(cd "$(dirname "$0")" && pwd)
W=$H/work
STEP=${1:-all}
# the game pins follow the launcher's newest stable release (pins.js): written at fetch, checked at build
case $STEP in
    all|fetch) node "$H/pins.js" ;;
esac
. "$H/pins.env"
# Colosseum: the PC port at PORT_COMMIT; XD (COLO_GAME=xd): its own checkout at XD_PORT_COMMIT; games/ serves both
if [ "$COLO_GAME" = xd ]; then
    PORT=$W/pokemon-colosseum-xd GAME=xd PIN=$XD_PORT_COMMIT
else
    PORT=$W/pokemon-colosseum GAME=colosseum PIN=$PORT_COMMIT
fi
export COLO_MOUNT=$H   # (the container mounts this folder, so that the switch/ link resolves in it)
export COLO_IMAGE=${COLO_IMAGE:-localhost/colo-switch-build}

fetch_repo() {   # dir repo commit
    [ -d "$1/.git" ] || git clone -q "$2" "$1"
    git -C "$1" cat-file -e "$3^{commit}" 2>/dev/null || git -C "$1" fetch -q origin
    git -C "$1" checkout -q "$3"
}

if [ "$STEP" = all ] || [ "$STEP" = fetch ]; then
    mkdir -p "$W/deps"
    echo "== the PC port at ${PIN%${PIN#????????}} ($GAME)"
    fetch_repo "$PORT" "$PORT_REPO" "$PIN"
    echo "== the decomp at ${DECOMP_COMMIT%${DECOMP_COMMIT#????????}}"
    fetch_repo "$W/deps/pkmn-colosseum" "$DECOMP_REPO" "$DECOMP_COMMIT"
    if [ "$COLO_GAME" = xd ]; then
        echo "== XD's decomp at ${XD_DECOMP_COMMIT%${XD_DECOMP_COMMIT#????????}}"
        fetch_repo "$W/deps/pkmn-xd" "$XD_DECOMP_REPO" "$XD_DECOMP_COMMIT"
    fi
    if [ ! -L "$PORT/switch" ]; then
        [ -e "$PORT/switch" ] && { echo "setup.sh: $PORT/switch is there and not the link to games/: move it away first" >&2; exit 1; }
        ln -s "../../games" "$PORT/switch"
    fi
fi
if [ "$STEP" = all ] || [ "$STEP" = image ]; then
    if [ -n "$FORCE_IMAGE" ] || ! podman image exists "$COLO_IMAGE"; then
        echo "== the build image"
        podman build -t "$COLO_IMAGE" -f "$H/games/Containerfile" "$H/games"
    fi
fi
if [ "$STEP" = all ] || [ "$STEP" = mesa ]; then
    if [ ! -f "$W/deps/mesa/install/opt/devkitpro/portlibs/switch/lib/libEGL.a" ] || [ "$STEP" = mesa ]; then
        echo "== Mesa"
        (cd "$PORT" && ./switch/run-in-container.sh ./switch/build-mesa.sh)
    fi
fi
if [ "$STEP" = all ] || [ "$STEP" = build ]; then
    # STOPS (set -e) when the pins aren't the newest stable release's, the checkout isn't at its pin or the battle version differs
    echo "== the pins (pins.js --check)"
    node "$H/pins.js" --check
    echo "== the port"
    (cd "$PORT" && COLO_GAME=${COLO_GAME:-colosseum} ./switch/run-in-container.sh ./switch/build.sh)
    if [ "$COLO_GAME" = xd ]; then echo "built: $H/games/work/xd/tree/build/xd-game/xd.nro"
    else echo "built: $H/games/work/colosseum/tree/build/colosseum.nro"; fi
fi
