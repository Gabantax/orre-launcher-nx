#!/usr/bin/env python3
# why: the PC launcher's 3DS converter (scripts/3ds2pkx, through the addon's exporter stripify) leaves the later
# generations' models with short triangle strips and long plain triangle lists: ~1.95 vertices sent per triangle,
# against ~1.27 in the disc's own models. On the Switch a double battle of two such models sent ~100 000 vertices a
# frame (36-48 fps). The PC converter is not ours to change, so the Switch's SD files (sd-extras.js --models) get the
# models through this tool: each PObj's display list is drawn again as longer triangle strips, with exactly the same
# triangles (same vertex records byte for byte: matrix index, position, normal, colour and UV indices; same winding),
# written in place over the old list (it only ever gets shorter: the rest is zero, the GX NOP), with the PObj's size
# in 32-byte blocks set to the new list's. Nothing else in the file moves, so no offset or relocation changes.
#
#   pkxstrip.py IN.pkx OUT.pkx                 one model
#   pkxstrip.py --tree SRC DST [-j N]          a models folder: DST mirrors SRC (hard links), every *.pkx stripped
#                                              (the other files are SRC's own through the links: edit none in DST)
#   pkxstrip.py --check A.pkx B.pkx            exit 0 when B draws the same triangles as A in every PObj
#
# Every rewritten PObj is decoded again and compared with the original (multiset of triangles, each a cyclic rotation
# of its three vertex records) before it is written; a mismatch is a hard error. Left as they are: PObjs drawn
# translucent or blended (MObj RENDER_XLU, or a pixel engine blend other than ONE/ZERO: their triangles' order is what
# blending shows; the order stays as the converter wrote it), lists with anything but quads,
# triangles, strips and fans, mixed vertex formats, and lists that would not get shorter.
import hashlib, os, shutil, struct, sys
from collections import Counter

RENDER_XLU = 1 << 30
COMP = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4}
CLR = {0: 2, 1: 3, 2: 4, 3: 2, 4: 3, 5: 4}
TRI_OPS = (0x90, 0x98, 0xA0)


def u32(d, o): return struct.unpack_from('>I', d, o)[0]
def u16(d, o): return struct.unpack_from('>H', d, o)[0]


def dat_offset(raw):
    """Where the HSD DAT starts in a PKX (shared/helpers/pkx.py PKXContainer): Colosseum 0x40, XD after its header."""
    if len(raw) < 0x44: raise ValueError('too small for a pkx')
    if u32(raw, 0) == u32(raw, 0x40): return 0x40
    base = (0x84 + u32(raw, 0x10) * 0xD0 + 31) & ~31
    gpt1 = u32(raw, 8)
    return base + ((gpt1 + 31) & ~31 if gpt1 else 0)


def attr_size(attr, typ, cnt, ct):
    """Bytes of one attribute in a display-list vertex (GX vertex descriptor: none, direct, index8, index16)."""
    if typ == 0: return 0
    if typ == 2: return 1
    if typ == 3: return 2
    if typ != 1: raise ValueError('attribute type %d' % typ)
    if attr <= 8: return 1                                  # PNMTXIDX, TEXnMTXIDX
    if attr == 9: return (2 if cnt == 0 else 3) * COMP[ct]  # POS
    if attr == 10: return (3 if cnt == 0 else 9) * COMP[ct]  # NRM / NBT
    if attr in (11, 12): return CLR[ct]
    if 13 <= attr <= 20: return (1 if cnt == 0 else 2) * COMP[ct]
    if attr == 25: return 9 * COMP[ct]
    raise ValueError('attribute %d' % attr)


def pobjs(D):
    """Every PObj the models' joints reach: [(pobj offset, translucent)] in the DAT's data section D."""
    fsize, dsize, nrel, nroot, nref = struct.unpack_from('>5I', D, 0)
    data = memoryview(D)[0x20:0x20 + dsize]
    root_at = 0x20 + dsize + nrel * 4
    strtab = root_at + (nroot + nref) * 8
    out, seen_j, seen_p = [], set(), set()

    def dobj(d):
        while d and d not in seen_p:
            seen_p.add(d)
            m = u32(data, d + 8)
            xlu = bool(m and (u32(data, m + 4) & RENDER_XLU or blends(data, u32(data, m + 0x14))))
            p = u32(data, d + 0xC)
            while p and ('p', p) not in seen_p:
                seen_p.add(('p', p)); out.append((p, xlu)); p = u32(data, p + 4)
            d = u32(data, d + 4)

    def joint(j):
        stack = [j]
        while stack:
            j = stack.pop()
            if not j or j in seen_j: continue
            seen_j.add(j)
            flags = u32(data, j + 4)
            if not flags & (1 << 21) and not flags & (1 << 14) and u32(data, j + 0x10): dobj(u32(data, j + 0x10))  # not PTCL / SPLINE
            stack.append(u32(data, j + 0xC)); stack.append(u32(data, j + 8))

    for i in range(nroot):
        off, name = struct.unpack_from('>II', D, root_at + i * 8)
        tail = bytes(D[strtab + name:strtab + name + 256])
        nm = tail[:tail.index(b'\0')].decode('latin1')
        if nm == 'scene_data':
            ms = u32(data, off)
            while u32(data, ms): joint(u32(data, u32(data, ms))); ms += 4
        elif nm.endswith('_joint') and not any(k in nm for k in ('anim', 'matanim', 'shapeanim')):
            joint(off)
    return data, out


def blends(data, pe):
    """True when a pixel engine desc (MObj +0x14: flags, ref0, ref1, dst alpha, type, src factor, dst factor, logic op...)
    mixes a triangle with what is drawn already, so the order of its triangles shows. GX_BM_BLEND with source ONE and
    destination ZERO (the converter's opaque parts) writes the triangle's colour as it is: no blending."""
    if not pe: return False
    typ, src, dst = data[pe + 4], data[pe + 5], data[pe + 6]
    return typ != 0 and not (typ == 1 and src == 1 and dst == 0)


def stride_of(data, vtx):
    s, q = 0, vtx
    while u32(data, q) != 0xFF:
        attr, typ, cnt, ct = struct.unpack_from('>4I', data, q)
        s += attr_size(attr, typ, cnt, ct); q += 0x18
    return s


def parse_dl(dl, stride):
    """[(op, vat, [record bytes])] and the byte length the primitives use; None when the list holds anything else."""
    prims, o, n = [], 0, len(dl)
    while o < n:
        b = dl[o]
        if b == 0: break
        op, vat = b & 0xF8, b & 7
        if op < 0x80 or o + 3 > n: return None
        cnt = u16(dl, o + 1); o += 3
        if o + cnt * stride > n: return None
        prims.append((op, vat, [bytes(dl[o + i * stride:o + (i + 1) * stride]) for i in range(cnt)]))
        o += cnt * stride
    if any(dl[o:]): return None   # (only the NOP padding may follow)
    return prims, o


def triangles(op, v):
    """The triangles a primitive draws, as GX (and the port's gx_render.cpp primitiveIndices) makes them."""
    if op == 0x90: return [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v) - 2, 3)]
    if op == 0x98: return [(v[i + 1], v[i], v[i + 2]) if i & 1 else (v[i], v[i + 1], v[i + 2]) for i in range(len(v) - 2)]
    if op == 0xA0: return [(v[0], v[i - 1], v[i]) for i in range(2, len(v))]
    if op in (0x80, 0x88): return [t for i in range(0, len(v) - 3, 4) for t in ((v[i], v[i + 1], v[i + 2]), (v[i], v[i + 2], v[i + 3]))]
    return []


def canon(t):
    """A triangle up to cyclic rotation (the same face, same winding)."""
    a, b, c = t
    return min((a, b, c), (b, c, a), (c, a, b))


def tri_set(prims):
    return Counter(canon(t) for op, _, v in prims for t in triangles(op, v))


def stripify(tris):
    """Triangles (vertex ids, GX winding) -> (strips, loose). A strip [w0..wn] draws (w[k], w[k+1], w[k+2]) for even k
    and (w[k+1], w[k], w[k+2]) for odd k; each strip only ever takes a triangle whose winding is exactly that. Greedy:
    seed at the unused triangle with the fewest unused neighbours, start it at whichever of its three corners grows
    the longest strip, then grow forward, preferring the neighbour with the fewest unused neighbours itself."""
    n = len(tris)
    used = [False] * n
    edge = {}                                        # directed edge (u, v) -> triangles winding through u then v
    loose = []
    for i, (a, b, c) in enumerate(tris):
        if a == b or b == c or a == c: used[i] = True; loose.append(tris[i]); continue   # degenerate: as it was
        for e in ((a, b), (b, c), (c, a)): edge.setdefault(e, []).append(i)

    def third(i, p, q):
        a, b, c = tris[i]
        return c if (a, b) == (p, q) else a if (b, c) == (p, q) else b

    def neighbours(i):
        a, b, c = tris[i]
        out = []
        for u, v in ((a, b), (b, c), (c, a)):
            out.extend(j for j in edge.get((v, u), ()) if j != i)   # (a neighbour across an edge runs it the other way)
        return out

    deg = [0] * n
    for i in range(n):
        if not used[i]: deg[i] = sum(1 for j in neighbours(i) if not used[j])
    buckets = [set() for _ in range(64)]
    for i in range(n):
        if not used[i]: buckets[min(deg[i], 63)].add(i)

    def take(i):
        used[i] = True
        buckets[min(deg[i], 63)].discard(i)
        for j in neighbours(i):
            if not used[j]:
                buckets[min(deg[j], 63)].discard(j); deg[j] -= 1; buckets[min(deg[j], 63)].add(j)

    def pick(e, mine):
        best = None
        for j in edge.get(e, ()):
            if used[j] or j in mine: continue
            if best is None or deg[j] < deg[best]: best = j
        return best

    def forward(strip, mine):
        while len(strip) < 0xFFFF:
            p, q = strip[-2], strip[-1]
            want = (p, q) if len(strip) % 2 == 0 else (q, p)   # (the next vertex makes triangle len - 2: even or odd)
            j = pick(want, mine)
            if j is None: return
            strip.append(third(j, *want)); mine.add(j)

    def grow(seed, rot, commit):
        a, b, c = tris[seed][rot:] + tris[seed][:rot]
        strip, mine = [a, b, c], {seed}
        forward(strip, mine)
        # then backward: a strip of an even number of triangles drawn the other way round draws them with the same
        # winding, so it grows on from its first vertex; else two triangles at a time go in front (parity kept)
        while len(strip) < 0xFFFF - 2:
            if len(strip) % 2 == 0:
                r = strip[::-1]
                forward(r, mine)
                if len(r) > len(strip): strip = r; continue
            w0, w1 = strip[0], strip[1]
            t1 = pick((w1, w0), mine)                 # becomes triangle 1: (w0, y1, w1)
            if t1 is None: break
            y1 = third(t1, w1, w0)
            mine.add(t1)
            t0 = pick((y1, w0), mine)                 # becomes triangle 0: (y2, y1, w0)
            if t0 is None: mine.discard(t1); break
            strip[:0] = [third(t0, y1, w0), y1]; mine.add(t0)
        if commit:
            for i in mine: take(i)
        return strip

    strips = []
    while True:
        seed = next((next(iter(bk)) for bk in buckets if bk), None)
        if seed is None: break
        rot = max(range(3), key=lambda r: (len(grow(seed, r, False)), -r))
        s = grow(seed, rot, True)
        if len(s) > 3: strips.append(s)
        else: loose.append(tuple(s))
    return strips, loose


def build_dl(head, strips, loose, vat, rec, stride):
    """The new list: the primitives kept (quads) first, then the strips, then one list of the loose triangles."""
    out = bytearray()
    for op, v, recs in head:
        out.append(op | v); out += struct.pack('>H', len(recs)); out += b''.join(recs)
    for s in strips:
        if len(s) > 0xFFFF: raise ValueError('strip of %d vertices' % len(s))
        out.append(0x98 | vat); out += struct.pack('>H', len(s)); out += b''.join(rec[x] for x in s)
    for i in range(0, len(loose), 0xFFFF // 3):
        part = loose[i:i + 0xFFFF // 3]
        out.append(0x90 | vat); out += struct.pack('>H', len(part) * 3); out += b''.join(rec[x] for t in part for x in t)
    return out


def strip_dl(dl, stride):
    """A display list's bytes -> the new list's bytes (unpadded), or (None, why)."""
    parsed = parse_dl(dl, stride)
    if parsed is None: return None, 'unknown'
    prims, used_bytes = parsed
    if not prims: return None, 'empty'
    vats = {v for _, v, _ in prims}
    if len(vats) != 1: return None, 'vat'
    if any(op not in TRI_OPS + (0x80, 0x88) for op, _, _ in prims): return None, 'other'
    vat = vats.pop()
    head = [(op, v, r) for op, v, r in prims if op in (0x80, 0x88)]
    ids, rec, tris = {}, [], []
    for op, _, recs in prims:
        if op not in TRI_OPS: continue
        for t in triangles(op, recs):
            tri = []
            for r in t:
                k = ids.get(r)
                if k is None: k = ids[r] = len(rec); rec.append(r)
                tri.append(k)
            tris.append(tuple(tri))
    strips, loose = stripify(tris)
    new = build_dl(head, strips, loose, vat, rec, stride)
    if len(new) >= used_bytes: return None, 'longer'
    again = parse_dl(bytes(new), stride)
    if again is None or tri_set(again[0]) != tri_set(prims):   # (the proof, for every list written)
        raise AssertionError('stripped list draws other triangles')
    return bytes(new), None


def strip_pkx(raw, cache=None):
    """A PKX's bytes -> (new bytes, stats). Same length; only display lists and their PObjs' block counts change."""
    out = bytearray(raw)
    base = dat_offset(raw)
    D = memoryview(out)[base:]
    data, found = pobjs(D)
    st = Counter()
    done = {}
    for p, xlu in found:
        vtx, nch, dl = u32(data, p + 8), u16(data, p + 0xE), u32(data, p + 0x10)
        st['pobjs'] += 1
        if not dl or not vtx or not nch: st['skip_none'] += 1; continue
        if xlu: st['skip_xlu'] += 1; continue
        if dl in done:   # (two PObjs drawing one list: written once, each gets its size)
            if done[dl][0] == nch: struct.pack_into('>H', data, p + 0xE, done[dl][1]); st['shared'] += 1
            continue
        stride = stride_of(data, vtx)
        old = bytes(data[dl:dl + nch * 32])
        key = hashlib.sha1(old + struct.pack('>I', stride)).digest()
        hit = cache.get(key) if cache is not None else None
        new, why = hit if hit else strip_dl(old, stride)
        if cache is not None and not hit: cache[key] = (new, why)
        if new is None: st['skip_' + why] += 1; continue
        blocks = (len(new) + 31) // 32
        data[dl:dl + nch * 32] = new + bytes(nch * 32 - len(new))
        struct.pack_into('>H', data, p + 0xE, blocks)
        done[dl] = (nch, blocks)
        st['stripped'] += 1
    return bytes(out), st


def pkx_tris(raw):
    """{pobj offset: Counter of triangles} as the file draws them (for --check and the tests)."""
    D = memoryview(raw)[dat_offset(raw):]
    data, found = pobjs(D)
    out = {}
    for p, _ in found:
        vtx, nch, dl = u32(data, p + 8), u16(data, p + 0xE), u32(data, p + 0x10)
        if not dl or not vtx: out[p] = Counter(); continue
        parsed = parse_dl(bytes(data[dl:dl + nch * 32]), stride_of(data, vtx))
        out[p] = tri_set(parsed[0]) if parsed else None
    return out


def vertex_count(raw):
    D = memoryview(raw)[dat_offset(raw):]
    data, found = pobjs(D)
    n = 0
    for p, _ in found:
        vtx, nch, dl = u32(data, p + 8), u16(data, p + 0xE), u32(data, p + 0x10)
        if dl and vtx:
            parsed = parse_dl(bytes(data[dl:dl + nch * 32]), stride_of(data, vtx))
            if parsed: n += sum(len(r) for _, _, r in parsed[0])
    return n


def one(src, dst, cache):
    raw = open(src, 'rb').read()
    new, st = strip_pkx(raw, cache)
    tmp = dst + '.tmp'
    with open(tmp, 'wb') as f: f.write(new)
    os.replace(tmp, dst)
    return st


def _tree_job(job):
    src, dst = job
    return src, one(src, dst, {})


def tree(src, dst, jobs):
    """DST mirrors SRC: its folders, every file a hard link to SRC's (a copy across file systems) but *.pkx, which are
    stripped copies. A stripped pkx newer than SRC's is kept when this tool is the same (its sha1 in .pkxstrip-version);
    SRC itself is only read."""
    src, dst = os.path.abspath(src), os.path.abspath(dst)
    me = hashlib.sha1(open(os.path.abspath(__file__), 'rb').read()).hexdigest()
    stamp = os.path.join(dst, '.pkxstrip-version')
    fresh = os.path.exists(stamp) and open(stamp).read().strip() == me
    if os.path.exists(stamp): os.unlink(stamp)   # (written again only when every file is done)
    todo = []
    for root, dirs, files in os.walk(src):
        rel = os.path.relpath(root, src)
        to = os.path.join(dst, rel) if rel != '.' else dst
        os.makedirs(to, exist_ok=True)
        for f in files:
            a, b = os.path.join(root, f), os.path.join(to, f)
            if f.endswith('.pkx'):
                if fresh and os.path.isfile(b) and os.path.getmtime(b) >= os.path.getmtime(a): continue
                if os.path.lexists(b): os.unlink(b)
                todo.append((a, b))
            elif not (os.path.exists(b) and os.path.samefile(a, b)):
                if os.path.lexists(b): os.unlink(b)
                try: os.link(a, b)
                except OSError: shutil.copy2(a, b)
    total = Counter()
    if todo:
        if jobs > 1:
            from multiprocessing import Pool
            with Pool(jobs) as pool:
                for i, (f, st) in enumerate(pool.imap_unordered(_tree_job, todo, chunksize=4)):
                    total += st
                    if (i + 1) % 20 == 0 or i + 1 == len(todo): print('pkxstrip: %d/%d' % (i + 1, len(todo)), flush=True)
        else:
            for job in todo: total += _tree_job(job)[1]
    with open(stamp, 'w') as f: f.write(me + '\n')
    print('pkxstrip: %d models stripped into %s %s' % (len(todo), dst, dict(total)), flush=True)
    return total


def main(argv):
    if len(argv) >= 3 and argv[0] == '--tree':
        jobs = min(os.cpu_count() or 1, 60)   # (Windows waits on 63 processes at most)
        if '-j' in argv: jobs = int(argv[argv.index('-j') + 1])
        tree(argv[1], argv[2], jobs); return 0
    if len(argv) == 3 and argv[0] == '--check':
        a, b = (open(f, 'rb').read() for f in argv[1:])
        ta, tb = pkx_tris(a), pkx_tris(b)
        same = len(a) == len(b) and ta == tb and None not in ta.values()
        print('same triangles' if same else 'DIFFERENT', '(%d PObjs, vertices %d -> %d)' % (len(ta), vertex_count(a), vertex_count(b)))
        return 0 if same else 1
    if len(argv) == 2:
        st = one(argv[0], argv[1], {})
        print(dict(st)); return 0
    print('usage: pkxstrip.py IN.pkx OUT.pkx | --tree SRC DST [-j N] | --check A.pkx B.pkx', file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
