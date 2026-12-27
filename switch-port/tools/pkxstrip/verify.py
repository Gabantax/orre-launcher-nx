#!/usr/bin/env python3
# why: the proof that pkxstrip.py changed nothing a model draws, over a whole models folder and its stripped mirror
# (pkxstrip.py --tree SRC DST), with a second decoder that is not ours: for every *.pkx pair
#   1. same length; every byte that differs lies in a PObj's display list or its 32-byte block count (nothing else moved)
#   2. per PObj the same multiset of triangles (vertex records byte for byte, winding kept: cyclic rotations only),
#      decoded by pkxstrip.py's own reader, for every PObj (also the ones left as they were)
#   3. with --addon <the PC launcher's addon folder> (run with the build-tools python and scripts/3ds2pkx/stubs on
#      PYTHONPATH): the addon's own importer (importer.phases, PObject.read_geometry) reads both files without an error,
#      finds the same PObjs and per PObj the same multiset of faces, each corner its decoded attribute values
#   4. vertices sent before and after: totals, median and P90 per file, for the non-shiny files and for all
# Exit 1 when any file fails (each named).
#
#   verify.py SRC DST [--addon ADDON] [-j N] [--show 448/model.pkx ...]
import hashlib, os, struct, sys
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pkxstrip as P

ADDON = None


def allowed_ranges(raw):
    """Byte ranges a strip may change: each PObj's display list (its old size) and block count field."""
    base = P.dat_offset(raw)
    D = memoryview(raw)[base:]
    data, found = P.pobjs(D)
    out = []
    for p, _ in found:
        nch, dl = P.u16(data, p + 0xE), P.u32(data, p + 0x10)
        at = base + 0x20
        out.append((at + p + 0xE, at + p + 0x10))
        if dl: out.append((at + dl, at + dl + nch * 32))
    return sorted(out)


def diff_outside(a, b, ranges):
    """The first differing byte offset that no range covers, or None (both copies with the ranges blanked)."""
    x, y = bytearray(a), bytearray(b)
    for s, e in ranges: x[s:e] = y[s:e] = bytes(e - s)
    if x == y: return None
    return next(k for k in range(len(x)) if x[k] != y[k])


def value(v):
    """A decoded attribute value, comparable (an object such as the addon's RGBAColor by its fields, not its address)."""
    if hasattr(v, '__dict__'): return repr(sorted((k, value(x)) for k, x in vars(v).items()))
    if isinstance(v, (list, tuple)): return repr([value(x) for x in v])
    return repr(v)


def addon_faces(raw, name):
    """[Counter of faces] per PObject the addon's importer finds, in its walk order."""
    from importer.phases.extract.extract import extract_dat
    from importer.phases.route.route import route_sections
    from importer.phases.parse.parse import parse_sections
    from shared.Nodes.Classes.Mesh.PObject import PObject
    import logging
    logging.disable(logging.CRITICAL)
    dat, _ = extract_dat(raw, name, options={})[0]
    secs = parse_sections(dat, route_sections(dat), {})
    seen, found = set(), []

    def walk(o, depth=0):
        if id(o) in seen or depth > 200: return
        seen.add(id(o))
        if isinstance(o, PObject): found.append(o)
        if isinstance(o, (list, tuple)):
            for x in o: walk(x, depth + 1)
        elif hasattr(o, '__dict__'):
            for v in vars(o).values():
                if hasattr(v, '__dict__') or isinstance(v, (list, tuple)): walk(v, depth + 1)
    for s in secs: walk(s)
    out = []
    for po in found:
        fl, src = po.face_lists, po.sources
        c = Counter()
        if fl:
            for f in range(len(fl[0])):
                corners = tuple(tuple(value(src[k][fl[k][f][ci]]) for k in range(len(fl))) for ci in range(len(fl[0][f])))
                if len(corners) == 3: c[P.canon(corners)] += 1
                else: c[('quad',) + corners] += 1
        out.append(c)
    return out


def check(job):
    a_path, b_path = job
    a, b = open(a_path, 'rb').read(), open(b_path, 'rb').read()
    if len(a) != len(b): return a_path, 'length %d -> %d' % (len(a), len(b)), None
    k = diff_outside(a, b, allowed_ranges(a))
    if k is not None: return a_path, 'byte 0x%x changed outside the display lists' % k, None
    ta, tb = P.pkx_tris(a), P.pkx_tris(b)
    if None in ta.values() or None in tb.values(): return a_path, 'a display list not read', None
    if ta != tb: return a_path, 'other triangles', None
    if ADDON:
        fa, fb = addon_faces(a, os.path.basename(a_path)), addon_faces(b, os.path.basename(b_path))
        if len(fa) != len(fb) or not fa: return a_path, "the addon's importer finds %d / %d PObjs" % (len(fa), len(fb)), None
        if fa != fb: return a_path, "the addon's importer reads other faces", None
    tris = sum(sum(c.values()) for c in ta.values())
    return a_path, None, (P.vertex_count(a), P.vertex_count(b), tris, len(ta))


def q(xs, p):
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(round(p / 100 * (len(xs) - 1))))]


def main(argv):
    global ADDON
    src, dst = argv[0], argv[1]
    jobs, show = os.cpu_count() or 1, []
    i = 2
    while i < len(argv):
        if argv[i] == '--addon': ADDON = argv[i + 1]; i += 2
        elif argv[i] == '-j': jobs = int(argv[i + 1]); i += 2
        elif argv[i] == '--show': show = argv[i + 1:]; break
        else: print('verify.py: unknown option ' + argv[i], file=sys.stderr); return 2
    if ADDON:
        sys.path.insert(0, ADDON)
        os.environ['PYTHONPATH'] = ADDON + os.pathsep + os.environ.get('PYTHONPATH', '')
    pairs = []
    for root, _, files in os.walk(src):
        for f in sorted(files):
            if f.endswith('.pkx'):
                a = os.path.join(root, f)
                pairs.append((a, os.path.join(dst, os.path.relpath(a, src))))
    pairs.sort()
    res = {}
    if jobs > 1:
        from multiprocessing import Pool
        with Pool(jobs) as pool: it = list(pool.imap_unordered(check, pairs, chunksize=4))
    else:
        it = [check(p) for p in pairs]
    fails = 0
    for a, err, st in sorted(it):
        if err: print('FAIL %s: %s' % (os.path.relpath(a, src), err)); fails += 1
        else: res[os.path.relpath(a, src)] = st
    if fails: print('%d of %d models FAIL' % (fails, len(it))); return 1
    print('%d models: same triangles in every PObj%s, no byte changed outside the display lists' %
          (len(res), " (and in the addon's importer)" if ADDON else ''))
    for label, keep in (('non-shiny', lambda r: '-shiny' not in r), ('all', lambda r: True)):
        rows = [v for r, v in res.items() if keep(r)]
        b, a, t = [x[0] for x in rows], [x[1] for x in rows], [x[2] for x in rows]
        print('%-9s %4d files  vertices %9d -> %9d (%.1f %% fewer)  per triangle %.3f -> %.3f  median %d -> %d  P90 %d -> %d' %
              (label, len(rows), sum(b), sum(a), 100 * (1 - sum(a) / sum(b)), sum(b) / sum(t), sum(a) / sum(t),
               q(b, 50), q(a, 50), q(b, 90), q(a, 90)))
    for s in show:
        if s in res:
            b, a, t, n = res[s]
            print('  %-40s %3d PObjs %6d triangles  vertices %6d -> %6d (%.1f %% fewer)' % (s, n, t, b, a, 100 * (1 - a / b)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
