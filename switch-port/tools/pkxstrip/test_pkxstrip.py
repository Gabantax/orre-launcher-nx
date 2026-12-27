#!/usr/bin/env python3
# why: gate test for pkxstrip.py on small synthetic models made here (no game or ROM data): the strips draw exactly the
# triangles of the original lists (winding included), the file keeps its length and changes only display lists and
# block counts, order-sensitive (translucent / blended) and unknown lists stay byte for byte, and a winding error is caught.
import os, random, struct, sys
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pkxstrip as P

FAILS = []


def ok(cond, what):
    print(('ok   ' if cond else 'FAIL ') + what)
    if not cond: FAILS.append(what)


# ---- meshes: a grid of quads split into triangles (GX winding as the lists give it), with options
def grid(w, h, flip=0.0, drop=0.0, seam=False, seed=0):
    r = random.Random(seed)
    rec = lambda x, y, s=0: (0, (y * (w + 1) + x) | (s << 12), (x * 7 + y) & 0xFF)   # (matrix index, position, uv)
    tris = []
    for y in range(h):
        for x in range(w):
            s = 1 if seam and x >= w // 2 and x == w // 2 else 0   # (a column whose corners carry other uv records)
            a, b, c, d = rec(x, y, s), rec(x + 1, y), rec(x + 1, y + 1), rec(x, y + 1, s)
            for t in ((a, b, c), (a, c, d)):
                if r.random() < drop: continue
                tris.append(t[::-1] if r.random() < flip else t)
    r.shuffle(tris)
    return tris


def pack(v): return struct.pack('>BHB', *v)   # 4-byte records: PNMTXIDX direct u8, POS index16, TEX0 index8
STRIDE = 4


def list_dl(tris, extra=b''):
    out = bytearray()
    out += bytes([0x90]) + struct.pack('>H', len(tris) * 3) + b''.join(pack(v) for t in tris for v in t)
    out += extra
    out += bytes(-len(out) % 32)
    return bytes(out)


# ---- 1. stripify on many meshes: decoded triangles == input (winding kept), fewer vertices
for seed in range(40):
    r = random.Random(seed)
    T = grid(r.randint(1, 12), r.randint(1, 12), flip=r.choice([0, 0.1, 0.5]), drop=r.choice([0, 0.1]), seam=seed % 3 == 0, seed=seed)
    T += [T[0]] * (seed % 2)                 # (a triangle twice)
    T += [((0, 1, 1), (0, 1, 1), (0, 2, 2))] * (seed % 5 == 0)   # (a degenerate one)
    if not T: continue
    dl = list_dl(T)
    new, why = P.strip_dl(dl, STRIDE)       # (raises when the strips would draw other triangles)
    if new is None: ok(why == 'longer', 'seed %d left as it is only because not shorter (%s)' % (seed, why)); continue
    prims, _ = P.parse_dl(new, STRIDE)
    same = P.tri_set(prims) == Counter(P.canon(tuple(pack(v) for v in t)) for t in T)
    if not same: ok(False, 'seed %d: same triangles' % seed)
ok(not FAILS, 'stripify: 40 random meshes (flipped, missing, seams, doubles, degenerate) draw the same triangles')

T = grid(16, 16)
new, _ = P.strip_dl(list_dl(T), STRIDE)
prims, _ = P.parse_dl(new, STRIDE)
v = sum(len(x) for _, _, x in prims)
ok(v / len(T) < 1.5, 'a 16x16 grid: %.2f vertices per triangle (was 3.00)' % (v / len(T)))

# ---- 2. the strip decode is the GX one (gx_render.cpp primitiveIndices: odd triangles (i-1, i-2, i))
s = [b'A', b'B', b'C', b'D', b'E']
ok(P.triangles(0x98, s) == [(b'A', b'B', b'C'), (b'C', b'B', b'D'), (b'C', b'D', b'E')], 'strip decode: (0,1,2) (2,1,3) (2,3,4)')
ok(P.triangles(0xA0, s) == [(b'A', b'B', b'C'), (b'A', b'C', b'D'), (b'A', b'D', b'E')], 'fan decode: (0,1,2) (0,2,3) (0,3,4)')
ok(P.canon((b'A', b'B', b'C')) == P.canon((b'B', b'C', b'A')) != P.canon((b'A', b'C', b'B')), 'rotations equal, the reversed winding not')

# ---- 3. regression: a strip grown backwards over an odd number of triangles flips them (the reversal is only exact for an
# even count); a long ribbon seeded in its middle makes the backward growth run
rib = []
for i in range(20):
    a, b, c, d = (0, 2 * i, 0), (0, 2 * i + 1, 0), (0, 2 * i + 3, 0), (0, 2 * i + 2, 0)
    rib += [(a, b, c), (a, c, d)]
good = True
for k in range(len(rib)):
    T = [rib[(k + i) % len(rib)] for i in range(len(rib))]
    new, _ = P.strip_dl(list_dl(T), STRIDE)       # (raises on a flipped triangle)
    prims, _ = P.parse_dl(new, STRIDE)
    good &= P.tri_set(prims) == Counter(P.canon(tuple(pack(v) for v in t)) for t in rib) and sum(len(x) for _, _, x in prims) <= 44
ok(good, 'a 40-triangle ribbon, every start: same triangles, at most 44 vertices (one strip of 42 at best)')

# ---- 4. a whole synthetic pkx: Colosseum header, DAT with scene_data -> ModelSet -> JObj -> DObj -> MObj/PObj
def make_pkx(pobj_lists):
    """pobj_lists: [(display list bytes, translucent)]: one DObj each under one joint."""
    data = bytearray(0x20)              # (offset 0 unused: null pointers)
    def put(b, align=4):
        while len(data) % align: data.append(0)
        at = len(data); data.extend(b); return at
    desc = lambda attr, typ, cnt, ct, stride: struct.pack('>4IBxHI', attr, typ, cnt, ct, 0, stride, 0)   # (HSD vertex desc, 0x18)
    vdesc = put(desc(0, 1, 0, 0, 0) + desc(9, 3, 1, 3, 6) + desc(13, 2, 1, 3, 4) + struct.pack('>I20x', 0xFF))
    dobj_prev = 0
    dobjs = []
    for dl, xlu in pobj_lists:
        dla = put(dl, 32)
        pobj = put(struct.pack('>IIIHHII', 0, 0, vdesc, 0x2000, len(dl) // 32, dla, 0))
        pe = put(bytes([0x31, 0, 0, 0, 1, 1, 0, 3, 3, 4, 0, 7])) if xlu == 'one-zero' else \
             put(bytes([0x31, 0, 0, 0, 1, 4, 5, 3, 3, 4, 0, 7])) if xlu == 'alpha' else 0
        mobj = put(struct.pack('>6I', 0, (1 << 30) if xlu is True else 0, 0, 0, 0, pe))
        dobjs.append((mobj, pobj))
    nxt = 0
    for mobj, pobj in reversed(dobjs):
        nxt = put(struct.pack('>4I', 0, nxt, mobj, pobj))
    jobj = put(struct.pack('>5I', 0, 0, 0, 0, nxt) + bytes(0x40 - 0x14))
    mset = put(struct.pack('>I', jobj) + bytes(12))
    arr = put(struct.pack('>II', mset, 0))
    scene = put(struct.pack('>I', arr))
    while len(data) % 32: data.append(0)
    strings = b'scene_data\0'
    tail = struct.pack('>II', scene, 0) + strings
    size = 0x20 + len(data) + len(tail)
    dat = struct.pack('>5I12x', size, len(data), 0, 1, 0) + bytes(data) + tail
    head = struct.pack('>I', len(dat)) + bytes(0x3C)
    return head + dat


opaque = list_dl(grid(10, 10, flip=0.2, seed=7))
xlu = list_dl(grid(6, 6, seed=8))
odd = list_dl(grid(3, 3, seed=9), extra=b'\x08\x30\x00\x00\x00\x00')   # (a CP write after the triangles: not ours to read)
blend = list_dl(grid(5, 5, seed=10))
onezero = list_dl(grid(5, 6, seed=11))
pkx = make_pkx([(opaque, False), (xlu, True), (odd, False), (blend, 'alpha'), (onezero, 'one-zero')])
new, st = P.strip_pkx(pkx)
ok(len(new) == len(pkx), 'pkx keeps its length')
ok(st['stripped'] == 2 and st['skip_xlu'] == 2 and st['skip_unknown'] == 1,
   'opaque and ONE/ZERO-blended PObjs stripped; translucent, alpha-blended and unknown left (%s)' % dict(st))
ta, tb = P.pkx_tris(pkx), P.pkx_tris(new)
ok(ta == tb, 'pkx draws the same triangles in every PObj')
ok(P.vertex_count(new) < P.vertex_count(pkx), 'pkx: vertices %d -> %d' % (P.vertex_count(pkx), P.vertex_count(new)))
xa, oa, ba = pkx.index(xlu), pkx.index(odd), pkx.index(blend)
ok(new[xa:xa + len(xlu)] == xlu and new[oa:oa + len(odd)] == odd and new[ba:ba + len(blend)] == blend,
   'translucent, blended and unknown lists byte for byte as they were')
ok(P.strip_pkx(new)[0] == P.strip_pkx(P.strip_pkx(new)[0])[0], 'stripping again changes nothing more')

# changed bytes only in the display lists and block counts (verify.py's rule)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import verify as V
ok(V.diff_outside(pkx, new, V.allowed_ranges(pkx)) is None, 'no byte changed outside the display lists')

# ---- 5. the check catches a winding error: two vertices of the first strip swapped
bad = bytearray(new)
base = P.dat_offset(bytes(bad)) + 0x20
k = bytes(bad).index(bytes([0x98]), base)
n = struct.unpack_from('>H', bad, k + 1)[0]
r0, r1 = k + 3, k + 3 + STRIDE
bad[r0:r0 + STRIDE], bad[r1:r1 + STRIDE] = bytes(bad[r1:r1 + STRIDE]), bytes(bad[r0:r0 + STRIDE])
ok(n >= 3 and P.pkx_tris(bytes(bad)) != ta, 'a strip with two vertices swapped is found out')

print('PASS' if not FAILS else 'FAIL: %d' % len(FAILS))
sys.exit(1 if FAILS else 0)
