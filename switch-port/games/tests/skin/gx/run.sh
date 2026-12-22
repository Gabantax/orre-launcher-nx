#!/bin/sh
# Gate tests, on the PC, of sms_gx's native skin (port patch 99zzzzzk, docs/native-skin.md 2.4). ASan + UBSan, < 2 s.
# $1: the patched tree's ext/sms_gx/src (default: games/work/colosseum/tree/ext/sms_gx/src, after a build)
#  stream_test: parse() taken out of the patched gx_fifo.cpp: the 0x50 commands at every split, `need`, bad headers,
#               none run inside a display list
#  mesh_test:   games/src's gx_skin.cpp with the patched gx_internal.h: BUILD, PALETTE, DRAW, FREE, rebake, emit
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=$D/../../..
X=${1:-$G/work/colosseum/tree/ext/sms_gx/src}
grep -q 'skinHeaderOk' "$X/gx_internal.h" || { echo "FAIL: $X has no port patch 99zzzzzk (build first, or give a patched tree)"; exit 1; }
T=$(mktemp -d); trap 'rm -f "$T"/*; rmdir "$T"' EXIT
python3 -I - "$X/gx_fifo.cpp" > "$T/parse_extract.inc" <<'PY'
import sys
src = open(sys.argv[1]).read()
def func(head):
    i = src.index(head)
    return src[i:src.index('\n}\n', i) + 3]
def block(head, tail):
    i = src.index(head)
    return src[i:src.index(tail, i) + len(tail)]
print(func('static inline uint16_t be16(const uint8_t* p)').split('\n')[0])
print(func('static inline uint32_t be32(const uint8_t* p) {'))
print(block('static int s_whole = 0;', '~WholeScope() { s_whole--; s_wholeBroken = outer; }\n};\n'))
print(func('static uint32_t parse(const uint8_t* p, uint32_t n, uint32_t* need) {'))
# (a list called directly, GXCallDisplayList, is at depth 0: only callDisplayListAt's scope keeps skin commands out of it)
if 'ListScope inList;' not in func('static void callDisplayListAt(const uint8_t* key, const uint8_t* data, uint32_t size, uint32_t copyClock) {'):
    sys.exit('FAIL: callDisplayListAt has no ListScope (a skin command would run inside a list)')
PY
F="-std=gnu++20 -O0 -Wall -Wextra -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -D__SWITCH__"
# (the three units at once: the gate stays near 2 s)
${CXX:-c++} $F -I"$T" -I"$X" -o "$T/stream" "$D/stream_test.cpp" & a=$!
${CXX:-c++} $F -I"$X" -c -o "$T/mesh_test.o" "$D/mesh_test.cpp" & b=$!
${CXX:-c++} $F -I"$X" -I"$G/src/ext/sms_gx/src" -c -o "$T/gx_skin.o" "$G/src/ext/sms_gx/src/gx_skin.cpp" & c=$!
wait $a; wait $b; wait $c
${CXX:-c++} $F -o "$T/mesh" "$T/mesh_test.o" "$T/gx_skin.o"
"$T/stream"
"$T/mesh"
