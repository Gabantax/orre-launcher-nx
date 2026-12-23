#!/bin/sh
# Gate test of port patch 200-host-switch-card-writes-beside (host/card.c's writes on a thread of their own):
#   run.sh [tree's host/]   (default: games/work/colosseum/tree/host)
# Builds host/card.c as patched and as before the patch, both as for the Switch (__SWITCH__), on the PC under ASan and
# TSan, runs a save as Colosseum makes it with each, and compares the card files they leave (byte for byte), what the
# game saw while the card was written (busy, then ready, the callback only after), a read right after a write, the exit
# while a write is still held, and COLO_CARD_ASYNC=0.
set -e
export ASAN_OPTIONS=detect_leaks=0
D=$(cd "$(dirname "$0")" && pwd)
H=${1:-$D/../../work/colosseum/tree/host}
P=$D/../../port-patches/200-host-switch-card-writes-beside.patch
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/new/host" "$T/old/host"
cp "$H/card.c" "$H/saveslots.h" "$T/new/host/"; cp "$H/card.c" "$H/saveslots.h" "$T/old/host/"
if grep -q cq_main "$H/card.c"; then patch -s -R -p1 -d "$T/old" -i "$P"
else patch -s -p1 -d "$T/new" -i "$P"; fi
grep -q cq_main "$T/old/host/card.c" && { echo "cardasync: FAIL: the old card.c still has the patch"; exit 1; }
CC=${CC:-cc}
for san in address,undefined thread; do
    for v in new old; do
        $CC -std=gnu11 -O1 -g -w -D__SWITCH__ -fsanitize=$san -fno-sanitize-recover=all -I"$D/include" -I"$T/$v/host" \
            "$T/$v/host/card.c" "$D/harness.c" -o "$T/$v/run" -lpthread
    done
    for v in new old; do
        mkdir -p "$T/$v/data"
        rm -rf "$T/$v/data/"*
        XDG_DATA_HOME=$T/$v/data "$T/$v/run" ops > "$T/$v/ops.txt" 2> "$T/$v/log.txt" || { cat "$T/$v/ops.txt" "$T/$v/log.txt"; echo "cardasync: FAIL ($v, $san)"; exit 1; }
    done
    echo "cardasync ($san): before: $(head -1 "$T/old/ops.txt")"
    echo "cardasync ($san): patched: $(head -1 "$T/new/ops.txt")"
    grep -q "^asked 0, busy while written 1, status 0, callback before written 0, after 1 (result 0)$" "$T/new/ops.txt" \
        || { cat "$T/new/ops.txt"; echo "cardasync: FAIL: the game's view while the card is written"; exit 1; }
    grep -q "^read after write same, asked 0$" "$T/new/ops.txt" || { cat "$T/new/ops.txt"; echo "cardasync: FAIL: read after write"; exit 1; }
    [ "$(tail -1 "$T/old/ops.txt")" = "$(tail -1 "$T/new/ops.txt")" ] || { echo "cardasync: FAIL: other save bytes than before"; exit 1; }
    (cd "$T/old/data" && find . -type f | sort | xargs md5sum) > "$T/old.sum"
    (cd "$T/new/data" && find . -type f | sort | xargs md5sum) > "$T/new.sum"
    cmp "$T/old.sum" "$T/new.sum" || { diff "$T/old.sum" "$T/new.sum"; echo "cardasync: FAIL: other card files than before"; exit 1; }
    grep -q "card: wrote pokemon_colosseum, 112 KiB at 0x6000" "$T/new/log.txt" || { cat "$T/new/log.txt"; echo "cardasync: FAIL: no write time logged"; exit 1; }
    # the exit while the card's thread still holds a write
    rm -rf "$T/new/data/"*
    XDG_DATA_HOME=$T/new/data "$T/new/run" exit > "$T/exit.txt" 2>/dev/null
    want=$(sed -n 's/^expect //p' "$T/exit.txt")
    got=$(XDG_DATA_HOME=$T/new/data "$T/new/run" check 2>/dev/null | sed -n 's/^slot //p')
    [ -n "$want" ] && [ "$want" = "$got" ] || { echo "cardasync: FAIL: a write asked for before the exit was lost ($want / $got)"; exit 1; }
    # COLO_CARD_ASYNC=0: written at the call, as before
    rm -rf "$T/new/data/"*
    COLO_CARD_ASYNC=0 XDG_DATA_HOME=$T/new/data "$T/new/run" ops > "$T/sync.txt" 2>/dev/null
    grep -q "busy while written 0" "$T/sync.txt" && [ "$(tail -1 "$T/sync.txt")" = "$(tail -1 "$T/old/ops.txt")" ] \
        || { cat "$T/sync.txt"; echo "cardasync: FAIL: COLO_CARD_ASYNC=0"; exit 1; }
done
echo "cardasync: PASS (the same card files as before the patch; busy while written, the callback after; a read waits for the write; the exit waits; COLO_CARD_ASYNC=0 as before; ASan+UBSan and TSan)"
