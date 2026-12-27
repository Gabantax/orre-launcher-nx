#!/bin/sh
# Builds the Switch port from scratch, or again after a change. Needs git, podman and node (pins.js).
#
#   ./setup.sh            all of it: fetch, image, mesa, build
#   ./setup.sh fetch      the pins (pins.js: PORT_CHANNEL=switch keeps pins.env's own, stable moves them to the launcher's newest release), then the PC port and the decomp at those pins, into work/
#   ./setup.sh image      the build container (localhost/colo-switch-build, or COLO_IMAGE) from games/Containerfile
#   ./setup.sh mesa       Mesa 20.1 with the port's shader cache patch, into work/deps/mesa
#   ./setup.sh build      the launcher's data (launcher/gen.js), then games/work/colosseum/tree/build/colosseum.nro
#   ./setup.sh orre       the Orre Launcher -> launcher/orre/work/orre-launcher.nro (both games built first)
#   COLO_GAME=xd ./setup.sh [step]   Pokémon XD instead: on work/pokemon-colosseum-xd -> games/work/xd/tree/build/xd-game/xd.nro
#
# work/pokemon-colosseum is the PC port, never changed; its switch/ folder is a link to games/ (XD's checkout too: one folder for both games), so what the
# build or games/refresh-patches.py changes lands in this folder. Nothing here needs the game's files: the
# disc image is only needed on the Switch, to play.
set -e
H=$(cd "$(dirname "$0")" && pwd)
W=$H/work
STEP=${1:-all}
# the game pins (pins.js): PORT_CHANNEL=switch = pins.env's own (the Switch's release schedule), stable = the launcher's newest release; checked at build
case $STEP in
    all|fetch) node "$H/pins.js" ;;
    orre) node "$H/pins.js" --check ;;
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
    echo "== the launcher (from ../src, launcher/switch.json)"
    command -v node >/dev/null 2>&1 || { echo "setup.sh: node is needed: the launcher is built from its own files" >&2; exit 1; }
    # the launcher's sources at LAUNCHER_COMMIT (pins.env), else the repo's own as they are
    LREPO=$(dirname "$H")
    if [ -n "$LAUNCHER_COMMIT" ]; then
        LREPO=$W/launcher-src
        if [ "$(cat "$LREPO/.commit" 2>/dev/null)" != "$LAUNCHER_COMMIT" ]; then
            rm -rf "${LREPO:?}" && mkdir -p "$LREPO"
            git -C "$(dirname "$H")" archive "$LAUNCHER_COMMIT" src build package.json changelog.json | tar -C "$LREPO" -xf - || exit 1
            echo "$LAUNCHER_COMMIT" > "$LREPO/.commit"
        fi
    fi
    LAUNCHER_REPO=$LREPO node "$H/launcher/gen.js" "$H/games/work/$GAME/launcher" "$PORT"
    # the NRO's icon: the launcher's own (build/icon.png), 256x256 JPEG on the launcher's backdrop colour
    ICON_SRC=$LREPO/build/icon.png ICON=$H/games/work/$GAME/launcher/icon.jpg
    if [ ! -f "$ICON" ] || [ "$ICON_SRC" -nt "$ICON" ]; then
        if command -v magick >/dev/null 2>&1; then IM=magick; elif command -v convert >/dev/null 2>&1; then IM=convert; else IM=; fi
        if [ -n "$IM" ]; then $IM "$ICON_SRC" -resize 256x256 -background '#420d2b' -flatten -quality 92 "$ICON"
        else echo "setup.sh: no ImageMagick (magick or convert): the NRO keeps the default icon" >&2; fi
    fi
    echo "== the launcher's language catalog"
    LAUNCHER_REPO=$LREPO node "$H/launcher/lang-catalog.js" "$H/games/work/colosseum/launcher"
    echo "== the port"
    (cd "$PORT" && COLO_GAME=${COLO_GAME:-colosseum} ./switch/run-in-container.sh ./switch/build.sh)
    if [ "$COLO_GAME" = xd ]; then echo "built: $H/games/work/xd/tree/build/xd-game/xd.nro"
    else echo "built: $H/games/work/colosseum/tree/build/colosseum.nro"; fi
fi
if [ "$STEP" = orre ] || { [ "$STEP" = all ] && [ -f "$H/games/work/colosseum/launcher/launcher_data.c" ] && [ -f "$H/games/work/xd/launcher/launcher_data.c" ]; }; then
    echo "== the Orre Launcher (both games' launcher data)"
    LREPO=$W/launcher-src; [ -f "$LREPO/src/language-packs.json" ] || LREPO=$(dirname "$H")
    LAUNCHER_REPO=$LREPO node "$H/launcher/lang-catalog.js" "$H/games/work/colosseum/launcher"
    (cd "$H/games" && ./run-in-container.sh "LAUNCHER_GL=${LAUNCHER_GL:-0} $H/launcher/orre/build.sh")   # (1: the OpenGL NRO)
fi
