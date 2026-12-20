#!/bin/sh
# Builds the Nintendo Switch (homebrew, libnx) port in the tree switch/prepare.py made (switch/work/<game>/tree):
# its build/colosseum.nro, or with COLO_GAME=xd Pokémon XD's build/xd.nro. switch/build.sh runs it, inside the
# build container (switch/Containerfile; switch/run-in-container.sh starts it). The game's steps are the port's
# own build.sh's; the host side is switch/build-host.sh.
#   COLO_GAME=xd                    Pokémon XD (its decomp at ../deps/pkmn-xd)
#   DECOMP=path/to/the decomp       (default ../deps/pkmn-colosseum, or pkmn-xd)
#   JOBS=n
set -e
P=$(cd "$(dirname "$0")/.." && pwd)
export COLO_TARGET=switch
export COLO_DEPS=${COLO_DEPS:-$(dirname "$P")/deps}
. "$P/tools/env.sh"
DECOMP=${COLO_DECOMP:-$COLO_DEPS/$GAME_DECOMP}
export DECOMP COLO_REGION=$GAME_ID
mkdir -p "$P/build" "$GB"
if [ ! -f "$DECOMP/build.ninja" ]; then
    echo "== preparing the decomp's build.ninja"
    (cd "$DECOMP" && python3 configure.py > /dev/null)
fi
$PY -I "$P/tools/cflags.py"
[ "$COLO_GAME" = xd ] || $PY -I "$P/tools/colo-tools/manifest.py" "$DECOMP" "$P/manifest.json" > /dev/null
$PY -I "$P/tools/symbols.py" "$DECOMP/config/$GAME_ID" "$GB/syms_main.json" $([ "$COLO_GAME" = xd ] && echo --cxx)
[ "$COLO_GAME" = xd ] || $PY -I "$P/tools/rels.py" > /dev/null
$PY -I "$P/tools/units.py" > /dev/null
$PY -I "$P/tools/unit_cache.py" id
$PY -I "$P/tools/decomp_patch.py" apply
$PY -I "$P/tools/gen_build.py"
# COLO_GAME_INLINE (default 1; 0: as before): game functions inlined within their units (tools/cc_unit.py, port patch 99zya); the objects are
# made again when the mode changes (ninja does not see the setting)
want=${COLO_GAME_INLINE:-1}
if [ -d "$GB/obj" ] && [ "$(cat "$GB/game-inline.mode" 2>/dev/null || echo 0)" != "$want" ]; then
    echo "== game inline mode $want: the game objects are made again"
    find "$GB/obj" -name '*.be.ll' -exec touch {} +
fi
echo "$want" > "$GB/game-inline.mode"
ninja -C "$GB" -f build.ninja -j"$JOBS" game
$PY -I "$P/tools/check_calls.py"
[ -n "$COLO_GAME_ONLY" ] && exit 0
"$P/switch/build-host.sh"
