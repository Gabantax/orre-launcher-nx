#!/bin/sh
# Gate test (<1 s): port patch 201-host-switch-widescreen-848-screens. src/host/ws848.h holds the 16:9
# patch's data values: well formed, the 2D x scale 1.0 -> 640/848 among them, and, given the USA disc and the
# patched one, exactly what games/ws848_table.py makes from them.
# usage: run.sh [GC6E01.iso patched.iso]
set -e
G=$(cd "$(dirname "$0")/../.." && pwd)
python3 - "$G/src/host/ws848.h" <<'PY'
import re, struct, sys
rows = [tuple(int(x, 16) for x in m) for m in re.findall(r'\{0x([0-9A-F]{8}),0x([0-9A-F]{4}),0x([0-9A-F]{4})\}', open(sys.argv[1]).read())]
n = int(re.search(r'#define WS848_ROWS (\d+)', open(sys.argv[1]).read()).group(1))
assert len(rows) == n, 'row count %d != WS848_ROWS %d' % (len(rows), n)
addrs = [r[0] for r in rows]
assert addrs == sorted(set(addrs)), 'addresses not sorted or repeated'
assert all(a % 2 == 0 and 0x8027A500 <= a < 0x8047E700 for a in addrs), 'an address outside .data/.sdata/.sdata2'
assert all(w != v for _, w, v in rows), 'a row that changes nothing'
d = {a: (w, v) for a, w, v in rows}
scale = (d[0x80478B10][1] << 16) | d[0x80478B12][1]
assert d[0x80478B10][0] == 0x3F80 and abs(struct.unpack('>f', struct.pack('>I', scale))[0] - 640 / 848) < 1e-6, '2D scale'
items = [a for a in addrs if 0x802EF0A8 <= a < 0x802EF0A8 + 4818 * 0x1C]
xw = sum((a - 0x802EF0A8) % 0x1C in (2, 6) for a in items)
assert xw > 0.95 * len(items), 'mostly x (+2) and width (+6) expected, got %d of %d' % (xw, len(items))
# the pages the community patch forgot (0x55, 0x56): their right edge pieces are at 848's, as the summary's
for piece in (346, 359, 360, 1376, 1385, 1401):
    at = 0x802EF0A8 + piece * 0x1C
    w, v = d.get(at + 2) or d[at + 6]
    assert v - w == 208, 'item %d: %d -> %d' % (piece, w, v)
print('ws848: header OK (%d values, %d of them menu items)' % (n, len(items)))
PY
if [ -n "$2" ]; then
    T=$(mktemp); trap 'rm -f "$T"' EXIT
    python3 "$G/ws848_table.py" "$1" "$2" "$T" >/dev/null
    cmp -s "$T" "$G/src/host/ws848.h" || { echo "FAIL: ws848.h is not what the patch gives"; exit 1; }
    echo "ws848: matches the patched disc"
fi
echo "ws848: PASS"
