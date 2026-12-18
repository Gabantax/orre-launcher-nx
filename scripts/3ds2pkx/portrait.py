"""A Pokémon's menu pictures drawn from its own converted 3D model, as Colosseum's are.

Colosseum's body sprites (poke_body.fsys, 64x64) and faces (poke_face.fsys, 42x42) are renders of its models:
the whole Pokémon turned a little to the side, and a close-up of its head on black. The 3DS games have no such
pictures (their 128x128 menu portraits are small, soft and framed loosely, and a crop of one isn't a face), so
these are drawn here from the same meshes and textures convert.py writes into the .pkx: a small software
renderer (no Blender, GPU or numpy), textured, smooth-shaded and lit from the upper front, drawn at twice the
size and averaged down.

render(parts, head) -> (body PNG, face PNG)
"""
import math

import gftexture

BODY, FACE = 128, 128          # the PNGs' sizes (the launcher fits them to the game's 64 and 42)
SUPER = 2                      # drawn at this many times the size, then averaged down
YAW, PITCH = math.radians(28), math.radians(10)    # turned to face the picture's left, seen a little from above
LIGHT = (-0.35, 0.55, 0.76)    # towards the light, in view space: upper left, in front
AMBIENT, DIFFUSE = 0.45, 0.75
MARGIN = 0.05                  # of the body picture, on each side
EYES_SPAN = 2.0                # the face picture is this many times as wide as its eyes span
FACE_FILL = 1.1                # the face picture is this many times the head's width or height
SPREAD_EYES = 0.5              # a Pokémon with no head whose eyes span more of the body picture than this (Stakataka's
SPREAD_FACE = 0.7              # stones, Claydol's ring): its face is its top, this much of the body picture


def _norm(v):
    n = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    return (v[0] / n, v[1] / n, v[2] / n) if n > 1e-12 else (0.0, 0.0, 1.0)


LIGHT = _norm(LIGHT)
_LX, _LY, _LZ = LIGHT


def _viewed(turned=0.0, tilted=0.0):
    """Model space (Y up, the Pokémon facing +Z) to view space: X right, Y up, Z towards the viewer. `turned` and
    `tilted` (towards the viewer) are degrees more than the usual view's."""
    yaw, pitch = YAW + math.radians(turned), PITCH + math.radians(tilted)
    cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)

    def view(p):
        x, y, z = p
        nx = x * cy + z * sy
        nz = -x * sy + z * cy
        return nx, y * cp - nz * sp, y * sp + nz * cp
    return view


_view = _viewed()


def _wrap(t, mode):
    if mode == 'CLAMP':
        return 0.0 if t < 0.0 else 0.999999 if t > 0.999999 else t
    if mode == 'MIRROR':
        t = t % 2.0
        return 2.0 - t - 1e-6 if t >= 1.0 else t
    return t % 1.0


def _sampler(image, wrap):
    if image is None:
        return lambda u, v, *_: (255, 255, 255, 255)
    w, h, px = image.width, image.height, image.pixels
    ws, wt = wrap

    def sample(u, v, *_):
        if ws == 'CLAMP':
            u = 0.0 if u < 0.0 else 0.999999 if u > 0.999999 else u
        elif ws == 'MIRROR':
            u = u % 2.0
            if u >= 1.0: u = 2.0 - u - 1e-6
        else:
            u = u % 1.0
        if wt == 'CLAMP':
            v = 0.0 if v < 0.0 else 0.999999 if v > 0.999999 else v
        elif wt == 'MIRROR':
            v = v % 2.0
            if v >= 1.0: v = 2.0 - v - 1e-6
        else:
            v = v % 1.0
        o = (int(v * h) * w + int(u * w)) * 4
        return px[o], px[o + 1], px[o + 2], px[o + 3]
    return sample


def _masked(sample, mask, adds=False, over=False, times=False):
    def both(u, v, mu, mv, *rest):
        r, g, b, a = sample(u, v, *rest)
        if times:
            mr, mg, mb, _ = mask(mu, mv)
            return r * mr // 255, g * mg // 255, b * mb // 255, a
        if over:
            mr, mg, mb, m = mask(mu, mv)
            im = 255 - m
            return ((r * im + mr * m) // 255, (g * im + mg * m) // 255, (b * im + mb * m) // 255, a)
        m = mask(mu, mv)[3]
        return r, g, b, min(255, a + m) if adds else a * m // 255
    return both


def _tinted(sample):
    def tinted(*args):
        r, g, b, a = sample(*args[:-3])
        tr, tg, tb = args[-3:]
        return int(r * tr), int(g * tg), int(b * tb), a
    return tinted


def _raster_fast_solid(ax, ay, az, bx, by, bz, cx, cy, cz, n0, n1, n2, t0, t1, t2,
                       size, depth, color, lit, is_cut, img_w, img_h, img_px, ws_code, wt_code, flat):
    """Fast scanline rasterizer for opaque/cutout triangles with plain texture or flat colour."""
    area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
    minx = int(ax if ax <= bx and ax <= cx else bx if bx <= cx else cx)
    maxx = int(ax if ax >= bx and ax >= cx else bx if bx >= cx else cx) + 1
    miny = int(ay if ay <= by and ay <= cy else by if by <= cy else cy)
    maxy = int(ay if ay >= by and ay >= cy else by if by >= cy else cy) + 1
    if minx < 0: minx = 0
    if maxx >= size: maxx = size - 1
    if miny < 0: miny = 0
    if maxy >= size: maxy = size - 1
    if minx > maxx or miny > maxy:
        return

    inv = 1.0 / area
    dw0_dx = (by - cy) * inv
    dw0_dy = (cx - bx) * inv
    dw1_dx = (cy - ay) * inv
    dw1_dy = (ax - cx) * inv
    dw2_dx = -(dw0_dx + dw1_dx)

    px0 = minx + 0.5
    py0 = miny + 0.5
    w0_start = ((bx - px0) * (cy - py0) - (by - py0) * (cx - px0)) * inv
    w1_start = ((cx - px0) * (ay - py0) - (cy - py0) * (ax - px0)) * inv

    u0, v0 = t0
    u1, v1 = t1
    u2, v2 = t2
    du0 = u0 - u2; du1 = u1 - u2
    dv0 = v0 - v2; dv1 = v1 - v2
    dz0 = az - cz; dz1 = bz - cz

    if lit:
        n0x, n0y, n0z = n0
        n1x, n1y, n1z = n1
        n2x, n2y, n2z = n2
        dnx0 = n0x - n2x; dnx1 = n1x - n2x
        dny0 = n0y - n2y; dny1 = n1y - n2y
        dnz0 = n0z - n2z; dnz1 = n1z - n2z

    sqrt = math.sqrt
    lx, ly, lz = _LX, _LY, _LZ
    amb, diff = AMBIENT, DIFFUSE

    if flat is not None:
        fr, fg, fb, fa = flat
        if is_cut and fa < 128:
            return
        flat_out = (fr, fg, fb, 255)

    span_w = maxx - minx
    for y in range(miny, maxy + 1):
        # Narrow horizontal interval [xs, xe] in O(1) using the 3 linear edge inequalities
        lo_x = 0.0
        hi_x = float(span_w)
        # w0 >= 0
        if dw0_dx > 1e-12:
            t = -w0_start / dw0_dx
            if t > lo_x: lo_x = t
        elif dw0_dx < -1e-12:
            t = -w0_start / dw0_dx
            if t < hi_x: hi_x = t
        elif w0_start < 0.0:
            w0_start += dw0_dy; w1_start += dw1_dy
            continue
        # w1 >= 0
        if dw1_dx > 1e-12:
            t = -w1_start / dw1_dx
            if t > lo_x: lo_x = t
        elif dw1_dx < -1e-12:
            t = -w1_start / dw1_dx
            if t < hi_x: hi_x = t
        elif w1_start < 0.0:
            w0_start += dw0_dy; w1_start += dw1_dy
            continue
        # w2 = 1 - w0 - w1 >= 0
        w2_start = 1.0 - w0_start - w1_start
        if dw2_dx > 1e-12:
            t = -w2_start / dw2_dx
            if t > lo_x: lo_x = t
        elif dw2_dx < -1e-12:
            t = -w2_start / dw2_dx
            if t < hi_x: hi_x = t
        elif w2_start < 0.0:
            w0_start += dw0_dy; w1_start += dw1_dy
            continue

        if lo_x <= hi_x + 1e-9:
            xs = int(lo_x)
            if xs < 0: xs = 0
            xe = int(hi_x) + 1
            if xe > span_w: xe = span_w
            w0 = w0_start + xs * dw0_dx
            w1 = w1_start + xs * dw1_dx
            row_i = y * size + minx + xs
            for _ in range(xe - xs + 1):
                w2 = 1.0 - w0 - w1
                if w0 >= 0.0 and w1 >= 0.0 and w2 >= 0.0:
                    z = cz + w0 * dz0 + w1 * dz1
                    if z > depth[row_i]:
                        if flat is not None:
                            if not lit:
                                depth[row_i] = z
                                color[row_i] = flat_out
                            else:
                                nx = n2x + w0 * dnx0 + w1 * dnx1
                                ny = n2y + w0 * dny0 + w1 * dny1
                                nz = n2z + w0 * dnz0 + w1 * dnz1
                                ln = sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                                dot = (nx * lx + ny * ly + nz * lz) / ln
                                s = amb + diff * (dot if dot > 0.0 else 0.0)
                                r = int(fr * s); g = int(fg * s); b = int(fb * s)
                                depth[row_i] = z
                                color[row_i] = (255 if r > 255 else r, 255 if g > 255 else g, 255 if b > 255 else b, 255)
                        else:
                            u = u2 + w0 * du0 + w1 * du1
                            v = v2 + w0 * dv0 + w1 * dv1
                            if ws_code == 0:
                                u = u % 1.0
                            elif ws_code == 1:
                                u = 0.0 if u < 0.0 else 0.999999 if u > 0.999999 else u
                            else:
                                u = u % 2.0
                                if u >= 1.0: u = 2.0 - u - 1e-6
                            if wt_code == 0:
                                v = v % 1.0
                            elif wt_code == 1:
                                v = 0.0 if v < 0.0 else 0.999999 if v > 0.999999 else v
                            else:
                                v = v % 2.0
                                if v >= 1.0: v = 2.0 - v - 1e-6
                            o = (int(v * img_h) * img_w + int(u * img_w)) * 4
                            if not is_cut or img_px[o + 3] >= 128:
                                r = img_px[o]; g = img_px[o + 1]; b = img_px[o + 2]
                                if lit:
                                    nx = n2x + w0 * dnx0 + w1 * dnx1
                                    ny = n2y + w0 * dny0 + w1 * dny1
                                    nz = n2z + w0 * dnz0 + w1 * dnz1
                                    ln = sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                                    dot = (nx * lx + ny * ly + nz * lz) / ln
                                    s = amb + diff * (dot if dot > 0.0 else 0.0)
                                    r = int(r * s); g = int(g * s); b = int(b * s)
                                    if r > 255: r = 255
                                    if g > 255: g = 255
                                    if b > 255: b = 255
                                depth[row_i] = z
                                color[row_i] = (r, g, b, 255)
                w0 += dw0_dx
                w1 += dw1_dx
                row_i += 1
        w0_start += dw0_dy
        w1_start += dw1_dy


def _raster_general(tri, size, depth, color, solid):
    (ax, ay, az), (bx, by, bz), (cx, cy, cz), ns, uvs, part, sample = tri
    area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
    if abs(area) < 1e-9:
        return
    if part['cull'] and area > 0 or part.get('cull_front') and area < 0:
        return
    minx = max(int(min(ax, bx, cx)), 0)
    maxx = min(int(max(ax, bx, cx)) + 1, size - 1)
    miny = max(int(min(ay, by, cy)), 0)
    maxy = min(int(max(ay, by, cy)) + 1, size - 1)
    if minx > maxx or miny > maxy:
        return

    inv = 1.0 / area
    dw0_dx = (by - cy) * inv
    dw0_dy = (cx - bx) * inv
    dw1_dx = (cy - ay) * inv
    dw1_dy = (ax - cx) * inv
    dw2_dx = -(dw0_dx + dw1_dx)
    px0 = minx + 0.5
    py0 = miny + 0.5
    w0_start = ((bx - px0) * (cy - py0) - (by - py0) * (cx - px0)) * inv
    w1_start = ((cx - px0) * (ay - py0) - (cy - py0) * (ax - px0)) * inv

    (n0, n1, n2), (t0, t1, t2) = ns, uvs
    nt = len(t0)
    lit, kind = part['lit'], part['kind']
    sqrt = math.sqrt
    lx, ly, lz = _LX, _LY, _LZ
    amb, diff = AMBIENT, DIFFUSE
    span_w = maxx - minx

    for y in range(miny, maxy + 1):
        lo_x = 0.0
        hi_x = float(span_w)
        if dw0_dx > 1e-12:
            t = -w0_start / dw0_dx
            if t > lo_x: lo_x = t
        elif dw0_dx < -1e-12:
            t = -w0_start / dw0_dx
            if t < hi_x: hi_x = t
        elif w0_start < 0.0:
            w0_start += dw0_dy; w1_start += dw1_dy
            continue
        if dw1_dx > 1e-12:
            t = -w1_start / dw1_dx
            if t > lo_x: lo_x = t
        elif dw1_dx < -1e-12:
            t = -w1_start / dw1_dx
            if t < hi_x: hi_x = t
        elif w1_start < 0.0:
            w0_start += dw0_dy; w1_start += dw1_dy
            continue
        w2_start = 1.0 - w0_start - w1_start
        if dw2_dx > 1e-12:
            t = -w2_start / dw2_dx
            if t > lo_x: lo_x = t
        elif dw2_dx < -1e-12:
            t = -w2_start / dw2_dx
            if t < hi_x: hi_x = t
        elif w2_start < 0.0:
            w0_start += dw0_dy; w1_start += dw1_dy
            continue

        if lo_x <= hi_x + 1e-9:
            xs = int(lo_x)
            if xs < 0: xs = 0
            xe = int(hi_x) + 1
            if xe > span_w: xe = span_w
            w0 = w0_start + xs * dw0_dx
            w1 = w1_start + xs * dw1_dx
            i = y * size + minx + xs
            for _ in range(xe - xs + 1):
                w2 = 1.0 - w0 - w1
                if w0 >= 0.0 and w1 >= 0.0 and w2 >= 0.0:
                    z = w0 * az + w1 * bz + w2 * cz
                    if kind == 'through':
                        ok = color[i] is not None
                    else:
                        ok = z > depth[i]
                    if ok:
                        if nt == 2:
                            r, g, b, a = sample(w0 * t0[0] + w1 * t1[0] + w2 * t2[0],
                                                w0 * t0[1] + w1 * t1[1] + w2 * t2[1])
                        elif nt == 4:
                            r, g, b, a = sample(w0 * t0[0] + w1 * t1[0] + w2 * t2[0],
                                                w0 * t0[1] + w1 * t1[1] + w2 * t2[1],
                                                w0 * t0[2] + w1 * t1[2] + w2 * t2[2],
                                                w0 * t0[3] + w1 * t1[3] + w2 * t2[3])
                        else:
                            r, g, b, a = sample(*(w0 * t0[k] + w1 * t1[k] + w2 * t2[k] for k in range(nt)))
                        if kind != 'cut' or a >= 128:
                            if lit:
                                nx = w0 * n0[0] + w1 * n1[0] + w2 * n2[0]
                                ny = w0 * n0[1] + w1 * n1[1] + w2 * n2[1]
                                nz = w0 * n0[2] + w1 * n1[2] + w2 * n2[2]
                                ln = sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                                dot = (nx * lx + ny * ly + nz * lz) / ln
                                s = amb + diff * (dot if dot > 0.0 else 0.0)
                                r = int(r * s); g = int(g * s); b = int(b * s)
                                if r > 255: r = 255
                                if g > 255: g = 255
                                if b > 255: b = 255
                            if solid:
                                depth[i] = z
                                color[i] = (r, g, b, 255)
                            else:
                                under = color[i] or (0, 0, 0, 0)
                                if kind == 'mul':
                                    color[i] = (under[0] * r // 255, under[1] * g // 255, under[2] * b // 255, under[3])
                                elif kind == 'add':
                                    k = a / 255.0
                                    nr = under[0] + int(r * k); ng = under[1] + int(g * k); nb = under[2] + int(b * k)
                                    color[i] = (255 if nr > 255 else nr, 255 if ng > 255 else ng, 255 if nb > 255 else nb,
                                                a if a > under[3] else under[3])
                                else:
                                    k = a / 255.0
                                    ik = 1.0 - k
                                    color[i] = (int(under[0] * ik + r * k), int(under[1] * ik + g * k),
                                                int(under[2] * ik + b * k), a if a > under[3] else under[3])
                w0 += dw0_dx
                w1 += dw1_dx
                i += 1
        w0_start += dw0_dy
        w1_start += dw1_dy


_WRAP_CODE = {'REPEAT': 0, 'CLAMP': 1, 'MIRROR': 2}


def _draw(parts, size, window):
    """RGBA (top-down rows) of the parts seen through `window` ((x0, y0, side) in view space)."""
    x0, y0, side = window
    scale = size / side
    y_top = y0 + side
    depth = [-1e30] * (size * size)
    color = [None] * (size * size)
    late = []

    for part in parts:
        kind = part['kind']
        is_late = kind in ('blend', 'add', 'mul', 'through')
        mc = part.get('mat_color')
        ma = part.get('mat_alpha', 1.0)
        has_mod = bool((mc and mc != (1.0, 1.0, 1.0)) or ma < 0.999)
        simple_solid = (not is_late) and (not part.get('mask')) and (not part.get('tint')) and (not has_mod)

        # Reuse precomputed view-space points/normals when attached by render()
        pts = part.get('_vpts')
        if pts is None:
            pts = [_view(v) for v in part['vertices']]
        scr = [((p[0] - x0) * scale, (y_top - p[1]) * scale, p[2]) for p in pts]
        nrm = part.get('_vnrm')
        if nrm is None:
            nrm = [_view(n) for n in part['normals']]

        hidden = part.get('hidden') or ()
        cull = part['cull']
        cull_front = part.get('cull_front')
        lit = part['lit']

        if simple_solid:
            flat = part.get('flat')
            img = part['image']
            if flat is None and img is None:
                flat = (255, 255, 255, 255)
            img_w = img.width if img is not None else 0
            img_h = img.height if img is not None else 0
            img_px = img.pixels if img is not None else b''
            ws_code = _WRAP_CODE.get(part['wrap'][0], 0)
            wt_code = _WRAP_CODE.get(part['wrap'][1], 0)
            is_cut = (kind == 'cut')
            uvs = part['uvs']
            corner = 0
            for fi, f in enumerate(part['faces']):
                if fi in hidden:
                    corner += len(f)
                    continue
                ax, ay, az = scr[f[0]]
                bx, by, bz = scr[f[1]]
                cx, cy, cz = scr[f[2]]
                area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
                if abs(area) >= 1e-9 and not (cull and area > 0 or cull_front and area < 0):
                    _raster_fast_solid(
                        ax, ay, az, bx, by, bz, cx, cy, cz,
                        nrm[corner], nrm[corner + 1], nrm[corner + 2],
                        uvs[corner], uvs[corner + 1], uvs[corner + 2],
                        size, depth, color, lit, is_cut, img_w, img_h, img_px, ws_code, wt_code, flat,
                    )
                corner += len(f)
            continue

        sample = _sampler(part['image'], part['wrap'])
        if part.get('flat'):
            sample = lambda *_, c=part['flat']: c
        uvs = part['uvs']
        if part.get('mask'):
            sample = _masked(sample, _sampler(*part['mask']), part.get('mask_adds'), part.get('mask_over'),
                             part.get('mask_times'))
            uvs = [tuple(t) + tuple(m) for t, m in zip(uvs, part['mask_uvs'])]
        if part.get('tint'):
            sample = _tinted(sample)
            uvs = [tuple(t) + tuple(c[:3]) for t, c in zip(uvs, part['tint'])]
        if has_mod:
            mr, mg, mb = mc or (1.0, 1.0, 1.0)
            prev = sample
            sample = lambda *args, f=prev, r0=mr, g0=mg, b0=mb, a0=ma: (
                lambda r, g, b, a: (int(r * r0), int(g * g0), int(b * b0), int(a * a0))
            )(*f(*args))

        corner = 0
        for fi, f in enumerate(part['faces']):
            if fi in hidden:
                corner += len(f)
                continue
            a, b, c = f[0], f[1], f[2]
            sa, sb, sc = scr[a], scr[b], scr[c]
            tri = (sa, sb, sc, nrm[corner:corner + 3], uvs[corner:corner + 3], part, sample)
            corner += len(f)
            if is_late:
                late.append(((sa[2] + sb[2] + sc[2]) / 3.0 + (1e9 if kind == 'through' else 0.0), tri))
            else:
                _raster_general(tri, size, depth, color, True)

    if late:
        late.sort(key=lambda t: t[0])
        for _, tri in late:
            _raster_general(tri, size, depth, color, False)

    out = bytearray(size * size * 4)
    for i, c in enumerate(color):
        if c:
            o = i * 4
            out[o] = c[0]; out[o + 1] = c[1]; out[o + 2] = c[2]; out[o + 3] = c[3]
    return out


def _down(rgba, size, by, background=None):
    """Average `by` x `by` blocks (colour weighted by alpha); `background` fills what is see-through."""
    out_size = size // by
    out = bytearray(out_size * out_size * 4)
    n = by * by
    if by == 2:
        stride = size * 4
        inv_255n = 1.0 / (255.0 * 4.0)
        if background is not None:
            bg0, bg1, bg2 = background
            for oy in range(out_size):
                r0 = (oy * 2) * stride
                r1 = r0 + stride
                o = oy * out_size * 4
                for ox in range(out_size):
                    i0 = r0 + ox * 8
                    i1 = r1 + ox * 8
                    a0 = rgba[i0 + 3]; a1 = rgba[i0 + 7]; a2 = rgba[i1 + 3]; a3 = rgba[i1 + 7]
                    a = a0 + a1 + a2 + a3
                    if a:
                        r = rgba[i0] * a0 + rgba[i0 + 4] * a1 + rgba[i1] * a2 + rgba[i1 + 4] * a3
                        g = rgba[i0 + 1] * a0 + rgba[i0 + 5] * a1 + rgba[i1 + 1] * a2 + rgba[i1 + 5] * a3
                        b = rgba[i0 + 2] * a0 + rgba[i0 + 6] * a1 + rgba[i1 + 2] * a2 + rgba[i1 + 6] * a3
                        k = a * inv_255n
                        ik = 1.0 - k
                        ia = k / a
                        out[o] = int(r * ia + bg0 * ik)
                        out[o + 1] = int(g * ia + bg1 * ik)
                        out[o + 2] = int(b * ia + bg2 * ik)
                    else:
                        out[o] = bg0; out[o + 1] = bg1; out[o + 2] = bg2
                    out[o + 3] = 255
                    o += 4
        else:
            for oy in range(out_size):
                r0 = (oy * 2) * stride
                r1 = r0 + stride
                o = oy * out_size * 4
                for ox in range(out_size):
                    i0 = r0 + ox * 8
                    i1 = r1 + ox * 8
                    a0 = rgba[i0 + 3]; a1 = rgba[i0 + 7]; a2 = rgba[i1 + 3]; a3 = rgba[i1 + 7]
                    a = a0 + a1 + a2 + a3
                    if a:
                        r = rgba[i0] * a0 + rgba[i0 + 4] * a1 + rgba[i1] * a2 + rgba[i1 + 4] * a3
                        g = rgba[i0 + 1] * a0 + rgba[i0 + 5] * a1 + rgba[i1 + 1] * a2 + rgba[i1 + 5] * a3
                        b = rgba[i0 + 2] * a0 + rgba[i0 + 6] * a1 + rgba[i1 + 2] * a2 + rgba[i1 + 6] * a3
                        out[o] = r // a; out[o + 1] = g // a; out[o + 2] = b // a; out[o + 3] = a >> 2
                    o += 4
        return out

    for oy in range(out_size):
        for ox in range(out_size):
            r = g = b = a = 0
            for dy in range(by):
                row = ((oy * by + dy) * size + ox * by) * 4
                for dx in range(by):
                    o = row + dx * 4
                    al = rgba[o + 3]
                    r += rgba[o] * al
                    g += rgba[o + 1] * al
                    b += rgba[o + 2] * al
                    a += al
            o = (oy * out_size + ox) * 4
            if background is not None:
                k = a / (255.0 * n)
                bg = background
                out[o] = int((r / a if a else 0) * k + bg[0] * (1 - k))
                out[o + 1] = int((g / a if a else 0) * k + bg[1] * (1 - k))
                out[o + 2] = int((b / a if a else 0) * k + bg[2] * (1 - k))
                out[o + 3] = 255
            elif a:
                out[o] = r // a; out[o + 1] = g // a; out[o + 2] = b // a; out[o + 3] = a // n
    return out


def _box(points):
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    return min(xs), min(ys), max(xs), max(ys)


def _framed_points(parts, near=0.15, much=1.5):
    pieces = []
    for part in parts:
        pts = part.get('_vpts')
        if pts is None:
            pts = [_view(v) for v in part['vertices']]
        if not pts:
            continue
        root = list(range(len(pts)))

        def find(i):
            while root[i] != i:
                root[i] = root[root[i]]
                i = root[i]
            return i
        for f in part['faces']:
            f0 = f[0]
            for a in f[1:]:
                ra, rb = find(f0), find(a)
                if ra != rb:
                    root[ra] = rb
        groups = {}
        for i in range(len(pts)):
            groups.setdefault(find(i), []).append(pts[i])
        pieces += [(_box(g), g) for g in groups.values()]
    every = [p for _, g in pieces for p in g]
    if len(pieces) < 2:
        return every
    pieces.sort(key=lambda piece: -len(piece[1]))
    kept, box = [False] * len(pieces), list(pieces[0][0])
    kept[0] = grown = True
    while grown:
        grown = False
        pad = near * max(box[2] - box[0], box[3] - box[1])
        for i, (b, _) in enumerate(pieces):
            if not kept[i] and b[0] <= box[2] + pad and b[2] >= box[0] - pad and b[1] <= box[3] + pad and b[3] >= box[1] - pad:
                kept[i] = grown = True
                box = [min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3])]
    whole = _box(every)
    if max(whole[2] - whole[0], whole[3] - whole[1]) < much * max(box[2] - box[0], box[3] - box[1]):
        return every
    return [p for i, (_, g) in enumerate(pieces) if kept[i] for p in g]


EYE_MARK = (255, 0, 255, 255)
UNBLOCK_GAIN = 0.25


def _eyes_seen(parts, window, size=64):
    """How many pixels of its eyes the parts show through `window`: drawn alone, and with every part."""
    marked = [dict(p, flat=EYE_MARK, lit=False, kind='opaque', mask=None, tint=None, mat_color=None, mat_alpha=1.0)
              if p.get('eye') else p for p in parts]

    def count(drawn):
        px = _draw(drawn, size, window)
        c = 0
        for i in range(0, len(px), 4):
            if px[i] == 255 and px[i + 1] == 0 and px[i + 2] == 255 and px[i + 3] == 255:
                c += 1
        return c
    return count([p for p in marked if p.get('eye')]), count(marked)


def _unblocked(parts, eyes, window):
    if len(eyes) < 4 or not any(p.get('limb') for p in parts):
        return parts, None
    front = max(p[2] for p in eyes)
    out = []
    hidden_map = []
    any_hidden = False
    for part in parts:
        limb = part.get('limb')
        if not limb:
            out.append(part)
            hidden_map.append(None)
            continue
        vpts = part.get('_vpts') or [_view(v) for v in part['vertices']]
        hidden = {fi for fi, f in enumerate(part['faces'])
                  if all(limb[i] >= 0.5 for i in f) and sum(vpts[i][2] for i in f) / len(f) > front}
        if hidden:
            any_hidden = True
            out.append(dict(part, hidden=hidden))
            hidden_map.append(hidden)
        else:
            out.append(part)
            hidden_map.append(None)
    if not any_hidden:
        return parts, None
    alone, seen = _eyes_seen(parts, window)
    if not alone or _eyes_seen(out, window)[1] - seen < UNBLOCK_GAIN * alone:
        return parts, None
    return out, hidden_map


def render(parts, has_head=True, layout_cache=None, turned=0.0, tilted=0.0, crop=None, mirror=False, only=None):
    """(body PNG, face PNG) of the model's parts; `only` ('body' or 'face') draws just that one, None for the other.

    If `layout_cache` is a dict, view-space vertices/normals, camera windows, and limb-unblocking
    decisions are computed once and reused for the matching shiny variant (same geometry).
    `turned`, `tilted`: the view's (_viewed). `crop`: (size, right, up) moves the face picture's frame: its size times this, its middle moved by
    these shares of it. `mirror`: the face picture the other way round. (A filled `layout_cache` keeps its own view and crop.)
    """
    if layout_cache and 'vpts' in layout_cache and len(layout_cache['vpts']) == len(parts):
        work_parts = [dict(p, _vpts=vp, _vnrm=vn) for p, vp, vn in zip(parts, layout_cache['vpts'], layout_cache['vnrm'])]
        body_window = layout_cache['body_window']
        face_window = layout_cache['face_window']
        hidden_map = layout_cache['hidden_map']
        if hidden_map is not None:
            face_parts = [dict(p, hidden=h) if h else p for p, h in zip(work_parts, hidden_map)]
        else:
            face_parts = work_parts
    else:
        view = _viewed(turned, tilted)
        vpts_list = [[view(v) for v in p['vertices']] for p in parts]
        vnrm_list = [[view(n) for n in p['normals']] for p in parts]
        work_parts = [dict(p, _vpts=vp, _vnrm=vn) for p, vp, vn in zip(parts, vpts_list, vnrm_list)]

        framed = [p for p in work_parts if p['kind'] != 'add'] or work_parts
        seen = _framed_points(framed)
        if not seen:
            return None, None
        x0, y0, x1, y1 = _box(seen)
        side = max(x1 - x0, y1 - y0) / (1.0 - 2 * MARGIN)
        body_window = ((x0 + x1 - side) / 2, (y0 + y1 - side) / 2, side)

        eyes = [vp for p in framed if p.get('eye') for k, vp in enumerate(p['_vpts'])
                if not p.get('limb') or p['limb'][k] < 0.5]
        head = [vp for p in framed for vp, w in zip(p['_vpts'], p['head']) if w >= 0.5] if has_head else []
        ex0, ey0, ex1, ey1 = _box(eyes) if len(eyes) >= 4 else (0, 0, 0, 0)
        if len(head) < 8 and max(ex1 - ex0, ey1 - ey0) > side * SPREAD_EYES:   # eyes all over it aren't a face
            fside = side * SPREAD_FACE
            face_window = ((x0 + x1 - fside) / 2, y1 - fside * (1 - MARGIN), fside)   # (a window's y is its bottom)
        elif len(eyes) >= 4:
            fside = max((ex1 - ex0) * EYES_SPAN, (ey1 - ey0) * 3.0, side * 0.12)
            if len(head) >= 8:
                hx0, hy0, hx1, hy1 = _box(head)
                fside = min(fside, max(hx1 - hx0, hy1 - hy0) * FACE_FILL)
            face_window = ((ex0 + ex1 - fside) / 2, (ey0 + ey1) / 2 - fside * 0.6, fside)
        elif len(head) >= 8:
            hx0, hy0, hx1, hy1 = _box(head)
            fside = max(hx1 - hx0, hy1 - hy0) * FACE_FILL
            face_window = ((hx0 + hx1 - fside) / 2, (hy0 + hy1 - fside) / 2, fside)
        else:
            fside = max(x1 - x0, y1 - y0) * 0.7
            face_window = ((x0 + x1 - fside) / 2, (y0 + y1 - fside) / 2, fside)

        if crop:
            (fx, fy, fside), (size, right, up) = face_window, crop
            face_window = (fx + fside * (0.5 + right - size / 2), fy + fside * (0.5 + up - size / 2), fside * size)
        face_parts, hidden_map = _unblocked(work_parts, eyes, face_window)
        if layout_cache is not None:
            layout_cache['vpts'] = vpts_list
            layout_cache['vnrm'] = vnrm_list
            layout_cache['body_window'] = body_window
            layout_cache['face_window'] = face_window
            layout_cache['hidden_map'] = hidden_map

    body = None
    if only != 'face':
        body = _down(_draw(work_parts, BODY * SUPER, body_window), BODY * SUPER, SUPER)
        body = gftexture.encode_png(BODY, BODY, bytes(body))
    if only == 'body':
        return body, None
    face = _down(_draw(face_parts, FACE * SUPER, face_window), FACE * SUPER, SUPER, background=(0, 0, 0))
    if mirror:
        face = b''.join(face[i:i + 4] for row in range(0, len(face), FACE * 4) for i in range(row + FACE * 4 - 4, row - 1, -4))
    return body, gftexture.encode_png(FACE, FACE, bytes(face))
