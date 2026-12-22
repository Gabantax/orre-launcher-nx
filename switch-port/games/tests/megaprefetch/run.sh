#!/bin/sh
# Gate test, on the PC, of port patch 99zzzzzp-host-switch-mega-effect-prefetch (harness.c says what it runs). $1: the
# patched tree's host/gen6_mega.inc (default: Colosseum's, after a build). Builds g6m_fx as patched and as it was (patch -R),
# both as for the Switch, for both games (COLO_XD 0 and 1), and runs each on the same files: a good one (versions 2 to 4),
# none named, a name with no file, too small, a wrong mark, a wrong version, over 16 MiB, XD without room for the
# textures, and the file taken away right after the prefetch started. The two builds must leave the same low memory and
# say the same, and the good files must have come by the thread. Then the real mega-evolution.bin if switch-sd has it.
set -e
D=$(cd "$(dirname "$0")" && pwd)
INC=${1:-$D/../../work/colosseum/tree/host/gen6_mega.inc}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
grep -q colo_switch_mega_prefetch "$INC" || { echo "megaprefetch: $INC hasn't the patch"; exit 1; }
mkdir -p "$T/new/host" "$T/was/host"
cp "$INC" "$T/new/host/gen6_mega.inc"; cp "$INC" "$T/was/host/gen6_mega.inc"
# (the patch also touches host/dvd.c: only its gen6_mega.inc part is taken back)
python3 -I - "$D/../../port-patches/99zzzzzp-host-switch-mega-effect-prefetch.patch" "$T/mega.patch" <<'PY'
import sys
t = open(sys.argv[1]).read().split('diff --git ')
open(sys.argv[2], 'w').write(''.join('diff --git ' + p for p in t[1:] if p.startswith('a/host/gen6_mega.inc')))
PY
patch -s -R -p1 -d "$T/was" -i "$T/mega.patch"
CC=${CC:-cc}
F="-std=gnu11 -O1 -Wall -Wno-unused-function -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -pthread"
for v in new was; do
    # the file part: from its heading to colo_megafx_file (the rest of the .inc needs the battle code)
    awk '/^\/\* ---- the 3DS games. Mega Evolution effect/ {on = 1} /^void\* colo_megafx_file/ {on = 0} on' "$T/$v/host/gen6_mega.inc" > "$T/$v/chunk.inc"
    # MEGA_MUTATE=<sed expression>: changes the patched part only, to see the test catch it (the check of the check)
    [ $v = new ] && [ -n "$MEGA_MUTATE" ] && sed -i "$MEGA_MUTATE" "$T/new/chunk.inc"
    grep -q "static gptr g6m_fx(void)" "$T/$v/chunk.inc" || { echo "megaprefetch: g6m_fx not found in $v"; exit 1; }
    P=; [ $v = new ] && P=-DMEGA_PATCHED
    for xd in 0 1; do $CC $F $P -D__SWITCH__ -DCOLO_XD=$xd -I"$T/$v" -o "$T/$v/run$xd" "$D/harness.c"; done
done
grep -q colo_switch_mega_prefetch "$T/was/chunk.inc" && { echo "megaprefetch: FAIL: patch -R left the prefetch in"; exit 1; }
# test files: the mark MGFX, a version, 2 texture records (u32 at 0x10 count, 0x14 table, 0x24 end of the textures)
mk() {   # $1 name, $2 size, $3 mark, $4 version
    python3 -I - "$T/$1" "$2" "$3" "$4" <<'PY'
import sys, struct
path, size, mark, ver = sys.argv[1], int(sys.argv[2]), sys.argv[3].encode(), int(sys.argv[4])
b = bytearray((i * 7 + 3) & 0xFF for i in range(size))
b[0:4] = mark; b[4:8] = struct.pack('>I', ver)
if size >= 0x80:
    b[0x10:0x14] = struct.pack('>I', 2); b[0x14:0x18] = struct.pack('>I', 0x40); b[0x24:0x28] = struct.pack('>I', size - 0x10)
    for i, off in enumerate((0x100, 0x200)): b[0x40 + 16 * i + 12:0x40 + 16 * i + 16] = struct.pack('>I', off)
open(path, 'wb').write(b)
PY
}
mk good2 300000 MGFX 2; mk good3 300001 MGFX 3; mk good4 65536 MGFX 4; mk small 32 MGFX 2; mk mark 4096 XGFM 2; mk ver5 4096 MGFX 5
mk big 4096 MGFX 2; truncate -s 16777216 "$T/big"
n=0
one() {   # $1 label, then env assignments
    l=$1; shift
    for xd in 0 1; do
        env "$@" "$T/was/run$xd" > "$T/was.txt"
        env "$@" "$T/new/run$xd" > "$T/new.txt" 2>/dev/null
        cmp -s "$T/was.txt" "$T/new.txt" || { echo "megaprefetch: FAIL: $l (COLO_XD=$xd)"; echo "as it was:"; cat "$T/was.txt"; echo "patched:"; cat "$T/new.txt"; exit 1; }
        n=$((n + 1))
    done
    echo "  $l: $(tail -n 1 "$T/new.txt" | cut -c1-40)"
}
for f in good2 good3 good4 small mark ver5 big; do one "$f" COLO_MEGA_EFFECT="$T/$f"; done
one "none named" -u COLO_MEGA_EFFECT
one "empty name" COLO_MEGA_EFFECT=
one "no file" COLO_MEGA_EFFECT="$T/missing"
one "XD textures without room" COLO_MEGA_EFFECT="$T/good3" MEGA_XD_NO_ROOM=1
# the good files came by the thread, not by g6m_fx's own read
for f in good2 good4; do
    env COLO_MEGA_EFFECT="$T/$f" "$T/new/run1" 2>&1 >/dev/null | grep -q "^prefetched $(wc -c < "$T/$f") bytes, 0 opens on the game thread" || { echo "megaprefetch: FAIL: $f was not prefetched"; exit 1; }
done
# taken away after the start: the prefetch has it (or opens nothing and g6m_fx finds nothing, as before): only patched
cp "$T/good2" "$T/gone"; env COLO_MEGA_EFFECT="$T/gone" MEGA_GONE=1 "$T/new/run0" > "$T/gone.txt" 2>/dev/null
grep -q "^file there" "$T/gone.txt" || grep -q "^file none" "$T/gone.txt" || { echo "megaprefetch: FAIL: file taken away"; exit 1; }
REAL=$D/../../../../../switch-sd/switch/orre-launcher/generations/mega-evolution.bin
[ -f "$REAL" ] && one "the real mega-evolution.bin" COLO_MEGA_EFFECT="$REAL"
grep -q "file there" "$T/new.txt" || [ ! -f "$REAL" ] || { echo "megaprefetch: FAIL: the real file was not taken"; exit 1; }
echo "megaprefetch: PASS ($n runs: the same low memory, XD textures and log as without the patch)"
