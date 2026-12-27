#!/bin/sh
# Gate test, on the PC, of XD's decomp patch 9996-switch-ai-lookups-direct: the AI's lookups give the same results
# written out (COLO_SWITCH) as through the game's own functions, for every target slot, battle type and place in the
# battle's memory, for every encounter shape, every attest pattern and every species number, and for 200,000 random
# battles' trainers and Pokemon (the validity checks, and whom the loop over the field reaches). The game's own files are
# compiled twice, with and without COLO_SWITCH, and the two programs' results compared.
# $1: XD's mirror with the patches applied (default games/work/xd/tree/build/xd-game/mirror, after a build).
set -e
D=$(cd "$(dirname "$0")" && pwd)
M=${1:-$D/../../work/xd/tree/build/xd-game/mirror}
A=$M/src/game/pxdvs/app
P=$D/../../work/xd/tree/port_include   # what the port puts before each of the game's files
grep -q "typeOf" "$A/fight/fightTarget.cpp" || { echo "FAIL: $M has no decomp patch 9996 (build first, or give a patched mirror)"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# The game's code has 32-bit pointers in 64-bit code, as the port's own PC build makes it: compiled for x32, assembled for
# x86-64, and run on a stack below 4 GiB (main.c).
X="-S -mx32 -maddress-mode=long -O1 -w -fpermissive -fno-pie -fno-builtin -fcf-protection=none -fno-stack-protector -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -std=gnu++20 -D__MWERKS__=0x2407 -DCOLO_XD=1 -DBUILD_VERSION=0 -DVERSION_GXXE01 -DNDEBUG=1 -fms-extensions -fshort-wchar"
mkdir "$T/gnu"; : > "$T/gnu/stubs-x32.h"   # (glibc has it only with its x32 build)
# (what is missing is at address 0: a test that got there would crash)
build() { # NAME FLAGS: only what the test reaches is linked, the rest of each file is dropped
    mkdir "$T/$1"
    for f in "$A"/fight/fightTarget "$A"/fight/fightType "$A"/fight/fightEncountBios "$A"/fight/fightFloorDB "$A"/fight/fightSideDB \
             "$A"/fight/fightTrainerDB "$A"/gamedata/gamedata "$A"/gamedata/gamedataBios "$A"/pokemon/pokemonDB "$A"/pokemon/pokemonBios \
             "$A"/pokemon/pokemon "$A"/fight/fight "$A"/fight/fightFloor "$A"/fight/fightFloorBios "$A"/fight/fightSide \
             "$A"/fight/fightTrainer "$A"/fight/fightPokemon "$A"/hero/hero "$A"/hero/heroBios \
             "$M"/src/game/pxdvs/GSAPI/GSmsg/GSmsg "$D/test"; do
        o=$T/$1/$(basename "$f")
        { ${CXX:-g++} $X $2 -U__SIZE_TYPE__ "-D__SIZE_TYPE__=unsigned long" -I"$T" -include "$P/colo_compat.h" -include "$P/xd_compat.h" -I"$M/include" -I"$M/geninclude" -o "$o.s" "$f.cpp" && as --64 -o "$o.o" "$o.s" || echo "$f" >> "$T/failed"; } &
    done
    wait
    [ ! -e "$T/failed" ] || { echo "FAIL: did not compile: $(cat "$T/failed")"; exit 1; }
    ${CC:-gcc} -O1 -no-pie -Wl,--gc-sections,--unresolved-symbols=ignore-all -o "$T/$1.x" "$D/main.c" "$T/$1"/*.o -lpthread
}
build old "-UCOLO_SWITCH"
build new "-DCOLO_SWITCH=1"
"$T/old.x" > "$T/old.txt"; "$T/new.x" > "$T/new.txt"
cmp "$T/old.txt" "$T/new.txt" || { echo "FAIL: results differ"; diff "$T/old.txt" "$T/new.txt" | head; exit 1; }
cat "$T/new.txt"
echo "PASS: ai lookups"
