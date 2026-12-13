#!/bin/sh
# Builds the Switch port: switch/prepare.py puts the port (this checkout, never changed) and the Switch port's
# changes (all in this folder: port-patches/, src/, decomp-patches/) together in switch/work/<game>/tree, and
# build-impl.sh builds there: switch/work/<game>/tree/build/colosseum.nro. Runs inside the build container
# (switch/run-in-container.sh ./switch/build.sh). After a `git pull` of the port it is run as before; a patch
# that no longer applies is named and nothing is built.
#   COLO_DEPS=path   the deps folder (default ../deps beside this checkout: pkmn-colosseum, mesa)
#   DECOMP, COLO_REGION, JOBS as build-impl.sh
set -e
S=$(cd "$(dirname "$0")" && pwd)
R=$(dirname "$S")
export COLO_DEPS=${COLO_DEPS:-$(dirname "$R")/deps}
# (DECOMP: build-impl.sh picks the game's decomp, COLO_DECOMP to name another)
python3 -I "$S/prepare.py"
exec "$S/work/${COLO_GAME:-colosseum}/tree/switch/build-impl.sh"
