"""The 3DS models' colours, made as rich as the GameCube's own models'.

A 3DS Pokémon's texture is pale: the 3DS draws it cel-shaded, with its own shadow colours, a rim light and black
outlines, and that look gives it its colour (Charmeleon's skin is 238 138 119, a salmon pink). Lit as the GameCube
lights a model, the texture alone looked washed out beside the disc's own models: drawn the same way in the
Pokédex, the disc's Pokémon are about as light as the same Pokémon's 3DS models but 1.42 times as colourful (the
median over 81 of them of the OKLab chroma of what is drawn), and their most colourful parts 1.5 times.

vivid() multiplies each texel's chroma by CHROMA in OKLab, keeping its hue: greys (masks, white and black) don't
change. A pale red or orange has no room in sRGB to be that colourful as light as it is, so it comes out a little
darker as well (_vivid). With 1.5, the 81 come out as colourful as the disc's (median 0.97 of them) and as light.

The textures paint their shading in: Fennekin's yellow fur has tan patches under its tail, legs and ears, a darker
and warmer yellow. Pale, they read as shade; 1.5 times as colourful, they read as orange-gold patches. So a colour
that is a shade of another in its texture, painted in another hue (_gain: darker than a colour the texture has much
of, no more colourful, up to SHADE_HUE degrees of hue from it and off its hue by SHADE_SAME to SHADE_WARM in chroma),
gets less: the full CHROMA down to SHADE_FROM darker than that colour in OKLab, nothing more from SHADE_TO darker.
A darker tone of the very colour it shades gets the full change: held back too, Furret's painted throat came out a
greyer cream than the fur round it (a patch under its chin). The hue gap counts as chroma times its sine, so a pale
colour's few degrees of noise aren't taken for another hue. Only clear shades: Pikachu's face texture has a little of
a brighter yellow, and its fur, a shade of that by a hair, came out paler than the same fur on its body (a ring round
the cheeks).
"""
import math

CHROMA = 1.5
DARKER = 0.1
STEPS = 10
LIGHTNESS = 0.5
SHADE_HUE = 25.0
SHADE_FROM = 0.06
SHADE_TO = 0.22
SHADE_SHARE = 0.002
SHADE_GREY = 0.03
SHADE_SAME = 0.01
SHADE_WARM = 0.02
_CBRT = 1.0 / 3.0
_INV_GAMMA = 1.0 / 2.4


def _linear(c):
    c /= 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def _encoded(c):
    c = 12.92 * c if c <= 0.0031308 else 1.055 * c ** _INV_GAMMA - 0.055
    return c * 255.0


LINEAR = tuple(_linear(float(c)) for c in range(256))


def _oklab(r, g, b):
    lr, lg, lb = LINEAR[r], LINEAR[g], LINEAR[b]
    l = (0.4122214708 * lr + 0.5363325363 * lg + 0.0514459929 * lb) ** _CBRT
    m = (0.2119034982 * lr + 0.6806995451 * lg + 0.1073969566 * lb) ** _CBRT
    s = (0.0883024619 * lr + 0.2817188376 * lg + 0.6299787005 * lb) ** _CBRT
    return (0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
            1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s)


def _rgb(L, a, b):
    """linear RGB of an OKLab colour (may be outside 0..1)"""
    l_ = L + 0.3963377774 * a + 0.2158037573 * b
    m_ = L - 0.1055613458 * a - 0.0638541728 * b
    s_ = L - 0.0894841775 * a - 1.2914855480 * b
    l = l_ * l_ * l_
    m = m_ * m_ * m_
    s = s_ * s_ * s_
    return (4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
            -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
            -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s)


def _srgb(L, a, b):
    rr, gg, bb = _rgb(L, a, b)
    c0 = 0.0 if rr < 0.0 else 1.0 if rr > 1.0 else rr
    c1 = 0.0 if gg < 0.0 else 1.0 if gg > 1.0 else gg
    c2 = 0.0 if bb < 0.0 else 1.0 if bb > 1.0 else bb
    r = int(round(_encoded(c0)))
    g = int(round(_encoded(c1)))
    bl = int(round(_encoded(c2)))
    return (0 if r < 0 else 255 if r > 255 else r,
            0 if g < 0 else 255 if g > 255 else g,
            0 if bl < 0 else 255 if bl > 255 else bl)


def _vivid(r, g, b, chroma):
    if r == g == b:
        return r, g, b
    L, a, bb = _oklab(r, g, b)
    c2 = a * a + bb * bb
    if c2 < 1e-8:
        return r, g, b
    # Precompute OKLab->LMS direction coefficients along (a, bb)
    dl = 0.3963377774 * a + 0.2158037573 * bb
    dm = -0.1055613458 * a - 0.0638541728 * bb
    ds = -0.0894841775 * a - 1.2914855480 * bb

    l_ = L + dl * chroma
    m_ = L + dm * chroma
    s_ = L + ds * chroma
    l = l_ * l_ * l_
    m = m_ * m_ * m_
    s = s_ * s_ * s_
    rr = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s
    gg = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s
    bl = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s
    if -1e-6 <= rr <= 1.000001 and -1e-6 <= gg <= 1.000001 and -1e-6 <= bl <= 1.000001:
        return _srgb(L, a * chroma, bb * chroma)

    # Too colourful for sRGB this light: search over darkened lightness levels
    best_cost = 1e30
    best_L2 = L
    best_f = 0.0
    step_d = DARKER / STEPS
    for i in range(STEPS + 1):
        L2 = L - step_d * i
        lo, hi = 0.0, chroma
        for _ in range(14):
            mid = (lo + hi) * 0.5
            l_ = L2 + dl * mid
            m_ = L2 + dm * mid
            s_ = L2 + ds * mid
            l = l_ * l_ * l_
            m = m_ * m_ * m_
            s = s_ * s_ * s_
            rr = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s
            if -1e-6 <= rr <= 1.000001:
                gg = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s
                if -1e-6 <= gg <= 1.000001:
                    bl = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s
                    if -1e-6 <= bl <= 1.000001:
                        lo = mid
                        continue
            hi = mid
        dl_cost = (L - L2) * LIGHTNESS
        df = chroma - lo
        cost = dl_cost * dl_cost + df * df * c2
        if cost < best_cost:
            best_cost = cost
            best_L2 = L2
            best_f = lo
    return _srgb(best_L2, a * best_f, bb * best_f)


def _lch(r, g, b):
    L, a, bb = _oklab(r, g, b)
    return L, math.hypot(a, bb), math.degrees(math.atan2(bb, a))


def bases(pixels):
    """The colours a texture (RGBA bytes) has much of, as OKLab (lightness, chroma, hue in degrees): what _gain
    takes a colour to be a shade of. Texels with no alpha aren't counted."""
    counts = {}
    for i in range(0, len(pixels), 4):
        if pixels[i + 3]:
            key = (pixels[i] << 16) | (pixels[i + 1] << 8) | pixels[i + 2]
            counts[key] = counts.get(key, 0) + 1
    least = max(16, sum(counts.values()) * SHADE_SHARE)
    out = []
    for key, n in counts.items():
        r, g, b = key >> 16, (key >> 8) & 255, key & 255
        if n >= least and not r == g == b:
            lch = _lch(r, g, b)
            if lch[1] >= SHADE_GREY:
                out.append(lch)
    return out


def _gain(r, g, b, of, chroma):
    """The chroma to give a colour in a texture whose bases() are `of`: less than `chroma` for a shade of one painted
    in another hue."""
    if chroma <= 1.0:
        return chroma
    L, c, h = _lch(r, g, b)
    if c < SHADE_GREY:
        return chroma
    held = 0.0
    for bl, bc, bh in of:
        turn = abs((bh - h + 180.0) % 360.0 - 180.0)
        if bl - L > SHADE_FROM and bc >= c and turn <= SHADE_HUE:
            # how much darker, and how far off the base's hue (its chroma times the sine of the turn, so a pale
            # colour's few degrees of noise count for little)
            dark = min(1.0, (bl - L - SHADE_FROM) / (SHADE_TO - SHADE_FROM))
            warm = min(1.0, max(0.0, (c * math.sin(math.radians(turn)) - SHADE_SAME) / (SHADE_WARM - SHADE_SAME)))
            held = max(held, dark * warm)
    return chroma - (chroma - 1.0) * held


# Persist colour mapping across textures within each worker process
_CACHE = {}


def vivid(pixels, chroma=None, of=None):
    """RGBA bytes with each pixel's chroma times `chroma` (CHROMA when None; alpha kept), less for shades of the
    texture's own bases (`of`: bases(pixels) when None)"""
    chroma = CHROMA if chroma is None else chroma
    if len(_CACHE) > 400000:
        _CACHE.clear()
    out = bytearray(pixels)
    of = bases(out) if of is None else of
    gains = {}
    get = _CACHE.get
    for i in range(0, len(out), 4):
        r = out[i]
        g = out[i + 1]
        b = out[i + 2]
        if r == g == b:
            continue
        key = (r << 16) | (g << 8) | b
        k = gains.get(key)
        if k is None:
            k = gains[key] = round(_gain(r, g, b, of, chroma), 3)
        to = get((key, k))
        if to is None:
            to = _CACHE[(key, k)] = bytes(_vivid(r, g, b, k))
        out[i:i + 3] = to
    return out
