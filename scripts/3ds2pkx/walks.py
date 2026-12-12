"""Every Pokémon's walk and run from the player's own 3DS ROM, for the launcher's walking Pokémon.

usage: walks.py ROM OUT [NATIONAL...]

Each Pokémon's model in the 3DS games comes with a set of field motions (its slot's seventh archive in /a/0/9/4): a
standing one (0), a walk (2) and a run (3), which they never show. This reads them all, every form and female model
with a set of its own too, into one file the launcher (src/walk-motions.js) reads:

  'PKWK', u32 the header's length (little-endian, as everything here), the header (JSON), then each Pokémon's bytes.
  The header: {version, pokemon: [{n: National Dex number, f: form, w: 1 for a female model, at, size}]}, `at` counted
  from the header's end. The bytes are zlib's, of:
    u16 bones, u16 points, u16 walk frames, u16 run frames, u16 standing frames
    each bone, parents first in the order convert.py gives the model's joints: i16 its parent (-1), u8 its name's
      length, the name, 9 f32 at rest (scale, rotation, translation), 9 f32 as it stands, as the model's joints have
      them (the translation in the model's units, a scale with its parent's undone where the bone compensates for it)
    each point, some of its model's vertices as it stands: u16 the bone that moves it most, 3 f32
    the walk, then the run, then standing: for each bone a u16 of which of its nine values move, then each value: 2 f32 (the lowest,
      and the step) and a u16 a frame (how many steps up from the lowest, then how many more each frame, modulo 65536)
      for one that moves, its f32 for one that doesn't
Nothing of it goes anywhere but the player's own data folder.
"""
import json
import math
import os
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor, as_completed

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gfmodel     # noqa: E402
import gfmotion    # noqa: E402
import rom3ds      # noqa: E402

VERSION = 2
UNIT = 0.1         # 3DS centimetres to the model's units (convert.py's UNIT, ten times over as its scene composer does)
STAND, WALK, RUN = 0, 2, 3
POINTS = 600
MOST = 150   # frames of standing
STEP = [1e-3] * 6 + [2e-3] * 3   # what a value is kept to: scales, turns (radians), places (the model's units)

_PACK_5H = struct.Struct('<5H')
_PACK_HB = struct.Struct('<hB')
_PACK_18F = struct.Struct('<18f')
_PACK_H3F = struct.Struct('<H3f')
_PACK_H = struct.Struct('<H')
_PACK_F = struct.Struct('<f')
_PACK_2F = struct.Struct('<2f')
_PI = math.pi
_TWOPI = 2.0 * math.pi
_INV_TWOPI = 1.0 / _TWOPI


def order_of(skeleton):
    """The bones' order as the converter's _prepare_skeleton has it (depth first), and each one's parent's place."""
    by_name = {b['name']: i for i, b in enumerate(skeleton)}
    children, roots = [[] for _ in skeleton], []
    for i, b in enumerate(skeleton):
        p = by_name.get(b['parent']) if b['parent'] else None
        (children[p] if p is not None and p != i else roots).append(i)
    order, seen = [], set()

    def walk(i):
        if i in seen:
            return
        seen.add(i)
        order.append(i)
        for c in children[i]:
            walk(c)
    for r in roots + list(range(len(skeleton))):
        walk(r)
    place = {i: k for k, i in enumerate(order)}
    parents = []
    for i in order:
        p = by_name.get(skeleton[i]['parent']) if skeleton[i]['parent'] else None
        parents.append(place[p] if p is not None and p != i else -1)
    return order, parents


def _rest_pose(skeleton, order, parents):
    """Each bone's 9 rest values (scale, rotation, translation) as the model's joints have them."""
    raw_scales = [skeleton[i]['scale'] for i in order]
    out = []
    for k, i in enumerate(order):
        b, p = skeleton[i], parents[k]
        s = raw_scales[k]
        if p >= 0 and b.get('flags', 0) & 1:
            ps = raw_scales[p]
            s = [sv / pv if abs(pv) > 1e-4 else sv for sv, pv in zip(s, ps)]
        else:
            s = list(s)
        t = b['translation']
        out.append(s + list(b['rotation']) + [t[0] * UNIT, t[1] * UNIT, t[2] * UNIT])
    return out


def sample(skeleton, order, parents, motion, frames):
    """Each bone's nine values on each frame, as the model's joints have them."""
    moved = motion['bones'] if motion else {}
    tl = [float(f) for f in range(frames)]
    eval_tl = gfmotion.evaluate_timeline
    aa_to_euler = gfmotion.axis_angle_to_euler_xyz
    raw = []
    rot_varies = []
    scale_varies = []
    for i in order:
        b = skeleton[i]
        mb = moved.get(b['name'])
        s0, s1, s2 = b['scale']
        r0, r1, r2 = b['rotation']
        t0, t1, t2 = b['translation']
        if not mb:
            raw.append(([s0] * frames, [s1] * frames, [s2] * frames,
                        [r0] * frames, [r1] * frames, [r2] * frames,
                        [t0] * frames, [t1] * frames, [t2] * frames))
            rot_varies.append(False)
            scale_varies.append(False)
            continue
        tracks = mb['tracks']
        sv = (eval_tl(tracks[0], tl, s0), eval_tl(tracks[1], tl, s1), eval_tl(tracks[2], tl, s2))
        s_var = len(tracks[0]) > 1 or len(tracks[1]) > 1 or len(tracks[2]) > 1
        t3, t4, t5 = tracks[3], tracks[4], tracks[5]
        if t3 or t4 or t5:
            r_var = len(t3) > 1 or len(t4) > 1 or len(t5) > 1
            if mb['is_axis_angle']:
                if not r_var:
                    ax = t3[0][1] if t3 else 0.0
                    ay = t4[0][1] if t4 else 0.0
                    az = t5[0][1] if t5 else 0.0
                    ex, ey, ez = aa_to_euler(ax, ay, az)
                    rv = ([ex] * frames, [ey] * frames, [ez] * frames)
                else:
                    a0 = eval_tl(t3, tl, 0.0)
                    a1 = eval_tl(t4, tl, 0.0)
                    a2 = eval_tl(t5, tl, 0.0)
                    rx_l = [0.0] * frames
                    ry_l = [0.0] * frames
                    rz_l = [0.0] * frames
                    for f in range(frames):
                        ex, ey, ez = aa_to_euler(a0[f], a1[f], a2[f])
                        rx_l[f], ry_l[f], rz_l[f] = ex, ey, ez
                    rv = (rx_l, ry_l, rz_l)
            else:
                rv = (eval_tl(t3, tl, r0), eval_tl(t4, tl, r1), eval_tl(t5, tl, r2))
        else:
            r_var = False
            rv = ([r0] * frames, [r1] * frames, [r2] * frames)
        tv = (eval_tl(tracks[6], tl, t0), eval_tl(tracks[7], tl, t1), eval_tl(tracks[8], tl, t2))
        raw.append(sv + rv + tv)
        rot_varies.append(r_var)
        scale_varies.append(s_var)
    out = []
    for k, i in enumerate(order):
        values, p = raw[k], parents[k]
        if p >= 0 and skeleton[i].get('flags', 0) & 1:   # (it compensates its parent's scale: convert.py _uncompensated)
            if not scale_varies[k] and not scale_varies[p]:
                scale = [
                    [values[c][0] / raw[p][c][0] if abs(raw[p][c][0]) > 1e-4 else values[c][0]] * frames
                    for c in range(3)
                ]
            else:
                scale = [[s / q if abs(q) > 1e-4 else s for s, q in zip(values[c], raw[p][c])] for c in range(3)]
        else:
            scale = [values[0], values[1], values[2]]
        if rot_varies[k] and frames > 1:
            tx, ty, tz = list(values[3]), list(values[4]), list(values[5])
            lx, ly, lz = tx[0], ty[0], tz[0]
            for f in range(1, frames):   # (each turn on from the last, so that the keys between them don't spin)
                x, y, z = tx[f], ty[f], tz[f]
                dx, dy, dz = x - lx, y - ly, z - lz
                if -1.0 < dx < 1.0 and -1.0 < dy < 1.0 and -1.0 < dz < 1.0:
                    lx, ly, lz = x, y, z
                    continue
                a0 = x + _TWOPI * round((lx - x) * _INV_TWOPI)
                a1 = y + _TWOPI * round((ly - y) * _INV_TWOPI)
                a2 = z + _TWOPI * round((lz - z) * _INV_TWOPI)
                fa = (a0 - lx) * (a0 - lx) + (a1 - ly) * (a1 - ly) + (a2 - lz) * (a2 - lz)
                fx, fy, fz = x + _PI, _PI - y, z + _PI
                b0 = fx + _TWOPI * round((lx - fx) * _INV_TWOPI)
                b1 = fy + _TWOPI * round((ly - fy) * _INV_TWOPI)
                b2 = fz + _TWOPI * round((lz - fz) * _INV_TWOPI)
                fb = (b0 - lx) * (b0 - lx) + (b1 - ly) * (b1 - ly) + (b2 - lz) * (b2 - lz)
                if fb < fa:
                    tx[f] = lx = b0
                    ty[f] = ly = b1
                    tz[f] = lz = b2
                else:
                    tx[f] = lx = a0
                    ty[f] = ly = a1
                    tz[f] = lz = a2
            turns = [tx, ty, tz]
        else:
            turns = [values[3], values[4], values[5]]
        trans = [[v * UNIT for v in values[6]], [v * UNIT for v in values[7]], [v * UNIT for v in values[8]]]
        out.append(scale + turns + trans)
    return out


def local(v):
    s, r, t = v[:3], v[3:6], v[6:]
    sx, cx, sy, cy, sz, cz = math.sin(r[0]), math.cos(r[0]), math.sin(r[1]), math.cos(r[1]), math.sin(r[2]), math.cos(r[2])
    return [[cz * cy * s[0], (cz * sy * sx - sz * cx) * s[1], (cz * sy * cx + sz * sx) * s[2], t[0]],
            [sz * cy * s[0], (sz * sy * sx + cz * cx) * s[1], (sz * sy * cx - cz * sx) * s[2], t[1]],
            [-sy * s[0], cy * sx * s[1], cy * cx * s[2], t[2]]]


def mul(a, b):
    return [[a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + (a[r][3] if c == 3 else 0.0) for c in range(4)] for r in range(3)]


def worlds(parents, values):
    out = []
    for p, v in zip(parents, values):
        out.append(mul(out[p], local(v)) if p >= 0 else local(v))
    return out


def inverse(m):
    (a, b, c, x), (d, e, f, y), (g, h, i, z) = m
    det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    if abs(det) < 1e-12:
        return None
    r = [[(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det],
         [(f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det],
         [(d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det]]
    return [row + [-(row[0] * x + row[1] * y + row[2] * z)] for row in r]


def points_from_sampled(sampled, order, parents, rest, stand):
    """Skin pre-sampled (position, weights) vertices where they are as it stands, each with the bone that moves it most."""
    skins = [None if q is None else mul(w, q) for w, q in zip(worlds(parents, stand), (inverse(m) for m in worlds(parents, rest)))]
    place = {i: k for k, i in enumerate(order)}
    out = []
    for position, raw_weights in sampled:
        weights = [(place[b], w) for b, w in raw_weights if b in place and skins[place[b]]]
        if not weights:
            continue
        x, y, z = position[0] * UNIT, position[1] * UNIT, position[2] * UNIT
        if len(weights) == 1:
            b0 = weights[0][0]
            m = skins[b0]
            m0, m1, m2 = m[0], m[1], m[2]
            out.append((b0, (m0[0] * x + m0[1] * y + m0[2] * z + m0[3],
                             m1[0] * x + m1[1] * y + m1[2] * z + m1[3],
                             m2[0] * x + m2[1] * y + m2[2] * z + m2[3])))
        else:
            total = sum(w for _, w in weights) or 1.0
            inv_t = 1.0 / total
            ax = ay = az = 0.0
            best_b, best_w = weights[0]
            for b, w in weights:
                m = skins[b]
                m0, m1, m2 = m[0], m[1], m[2]
                ax += w * (m0[0] * x + m0[1] * y + m0[2] * z + m0[3])
                ay += w * (m1[0] * x + m1[1] * y + m1[2] * z + m1[3])
                az += w * (m2[0] * x + m2[1] * y + m2[2] * z + m2[3])
                if w > best_w:
                    best_b, best_w = b, w
            out.append((best_b, (ax * inv_t, ay * inv_t, az * inv_t)))
    return out


def pokemon(rom, garc, national, form, female, cache=None):
    slot, flags, target = rom.resolve_model_slot(national, form, female)
    asset = target if flags == 7 else slot

    def read(s, k):
        idx = 1 + s * 9 + k
        if cache is not None and idx in cache:
            return cache[idx]
        entries = (rom3ds.parse_mini(garc.get_entry(idx)) or (None, []))[1]
        if cache is not None:
            if len(cache) >= 32:
                cache.clear()
            cache[idx] = entries
        return entries

    motions = {}
    sources = [asset] + ([target] if target != asset else [])
    if national == 774:   # (Minior's shells have none: its core's)
        sources.append(slot + 7 - form if form < 7 else slot)
    for s in sources:
        archive = read(s, 6)
        for k in (STAND, WALK, RUN):
            if k not in motions and k < len(archive) and archive[k]:
                m = gfmotion.read_gfmotion(archive[k])
                if m and m['bones']:
                    motions[k] = m
    if WALK not in motions:
        return None
    if STAND not in motions:
        archive = read(asset, 4)
        m = gfmotion.read_gfmotion(archive[0]) if archive and archive[0] else None
        motions[STAND] = m or motions[WALK]
    skeleton, sampled = gfmodel.read_gfmodel_points(read(asset, 0)[0], POINTS)
    order, parents = order_of(skeleton)
    rest = _rest_pose(skeleton, order, parents)
    stand_motion = motions[STAND]
    stand_frames = stand_motion['frames']
    sample_stand_frames = MOST // 2 if stand_frames > MOST else stand_frames
    clips = [
        sample(skeleton, order, parents, motions[WALK], motions[WALK]['frames']),
        sample(skeleton, order, parents, motions[RUN], motions[RUN]['frames']) if RUN in motions else None,
        sample(skeleton, order, parents, stand_motion, sample_stand_frames),
    ]
    stand = [[bone[c][0] for c in range(9)] for bone in clips[2]]
    if stand_frames > MOST:   # (a long one's is its start and back again)
        clips[2] = [[v + v[-2:0:-1] for v in bone] for bone in clips[2]]
    cloud = points_from_sampled(sampled, order, parents, rest, stand)
    parts = [_PACK_5H.pack(len(order), len(cloud), *(len(c[0][0]) if c else 0 for c in clips))]
    append = parts.append
    for k, i in enumerate(order):
        name = skeleton[i]['name'].encode('ascii', 'replace')[:255]
        append(_PACK_HB.pack(parents[k], len(name)))
        append(name)
        append(_PACK_18F.pack(*rest[k], *stand[k]))
    for bone, at in cloud:
        append(_PACK_H3F.pack(bone, at[0], at[1], at[2]))
    for clip in clips:
        if not clip:
            continue
        n_frames = len(clip[0][0])
        pack_u16s = struct.Struct('<%dH' % n_frames).pack
        for bone in clip:
            bounds = []
            mask = 0
            for c in range(9):
                col = bone[c]
                lo = min(col)
                hi = max(col)
                bounds.append((lo, hi))
                if hi - lo > STEP[c]:
                    mask |= 1 << c
            append(_PACK_H.pack(mask))
            for c in range(9):
                if not (mask & (1 << c)):
                    append(_PACK_F.pack(bone[c][0]))
                    continue
                lo, hi = bounds[c]
                step = max((hi - lo) / 65535, STEP[c])
                inv_step = 1.0 / step
                at = [int(round((v - lo) * inv_step)) for v in bone[c]]
                append(_PACK_2F.pack(lo, step))
                append(pack_u16s(at[0], *((b - a) & 0xFFFF for a, b in zip(at, at[1:]))))
    return zlib.compress(b''.join(parts), 6)


def every_look(rom, garc, national, cache=None):
    """Each of a Pokémon's looks with motions: [(form, female, its bytes)]"""
    out = []
    for form, female in [(0, False)] + [(f, w) for f, w, _ in rom.variations(national)]:
        try:
            data = pokemon(rom, garc, national, form, female, cache)
        except (ValueError, IndexError, KeyError, struct.error) as e:
            print('  #%d form %d: %s' % (national, form, e), flush=True)
            continue
        if data:
            out.append((form, female, data))
    return out


_WORKER = {}


def _worker_init(path):
    rom = rom3ds.Rom3DS(path)
    _WORKER['rom'] = rom
    _WORKER['garc'] = rom.garc('/a/0/9/4')
    _WORKER['cache'] = {}


def _worker_run(numbers):
    rom, garc, cache = _WORKER['rom'], _WORKER['garc'], _WORKER['cache']
    return [(n, every_look(rom, garc, n, cache)) for n in numbers]


def main(argv):
    rom_path = argv[0]
    with rom3ds.Rom3DS(rom_path) as rom:
        wanted = [int(a) for a in argv[2:]] or list(range(1, len(rom.model_index()[0]) + 1))
        weights = {n: 1 + len(rom.variations(n)) for n in wanted}
    # Match model-making worker sizing (WALKS_JOBS set by port.withConverterJobs, capped by cores & free memory)
    count = int(os.environ.get('WALKS_JOBS') or 0) or min(16, os.cpu_count() or 1)
    # Heavy multi-form Pokémon first so workers stay balanced to the end
    ordered = sorted(wanted, key=lambda n: -weights.get(n, 1))
    chunk = 4 if len(ordered) > 32 else 1
    shares = [ordered[i:i + chunk] for i in range(0, len(ordered), chunk)]
    jobs = max(1, min(count, len(shares)))
    read = {}
    if jobs > 1:
        with ProcessPoolExecutor(jobs, initializer=_worker_init, initargs=(rom_path,)) as pool:
            futures = [pool.submit(_worker_run, share) for share in shares]
            for fut in as_completed(futures):
                read.update(fut.result())
                print('Read %d of %d walks' % (len(read), len(wanted)), flush=True)
    else:
        _worker_init(rom_path)
        for share in shares:
            read.update(_worker_run(share))
            print('Read %d of %d walks' % (len(read), len(wanted)), flush=True)
    rows, blobs, at = [], [], 0
    for national in wanted:
        for form, female, data in read.get(national, []):
            rows.append({'n': national, 'f': form, 'w': int(bool(female)), 'at': at, 'size': len(data)})
            blobs.append(data)
            at += len(data)
    if not rows:
        raise SystemExit('The ROM has no walks in it.')
    header = json.dumps({'version': VERSION, 'pokemon': rows}, separators=(',', ':')).encode()
    part = argv[1] + '.part'
    with open(part, 'wb') as f:
        f.write(b'PKWK' + struct.pack('<I', len(header)) + header)
        for blob in blobs:
            f.write(blob)
    os.replace(part, argv[1])
    print('Read %d of %d walks' % (len(wanted), len(wanted)), flush=True)


if __name__ == '__main__':
    main(sys.argv[1:])
