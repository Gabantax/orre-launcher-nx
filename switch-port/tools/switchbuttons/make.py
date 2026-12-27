#!/usr/bin/env python3
"""Switch buttons for the games' menu pictures (port patch 210, gx_switchbuttons.cpp).

Colosseum and XD paint a GameCube controller's buttons into their menu pictures. This draws a Switch
controller's buttons in the two looks the games use (Colosseum: glossy domes; XD: flat with a thick black
edge) and writes, for each menu picture, the patches the renderer puts over the old buttons:

    make.py [--out gx_switchbuttons_data.inc] [--icons DIR] [--font Inter-SemiBold.ttf]

The output holds only these drawings and where they go (a picture is known by the hash texture packs name
it by, and its size); nothing of the games' own art. Needs Pillow. Which button stands for which is the
default bindings.txt: A B X Y as named, Z = R, L = ZL, R = ZR, START = +, C-stick = right stick.
"""
import argparse, os, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
S = 512                # an icon is drawn this large, then cut to its own edge and fitted
SCALE = 2              # the renderer's picture is this many times the game's (gx_switchbuttons.cpp kScale)
INK, EDGE = (255, 255, 255), (20, 22, 28)
FONT = None

# ------------------------------------------------------------------ Colosseum's look: glossy domes
def vgrad(top, bot):
    g = Image.new('RGBA', (1, S))
    for y in range(S):
        t = y / (S - 1)
        g.putpixel((0, y), tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3)) + (255,))
    return g.resize((S, S))

def erode(mask, r):
    return mask.filter(ImageFilter.GaussianBlur(r)).point(lambda v: 255 if v > 215 else 0).filter(ImageFilter.GaussianBlur(1.5))

def gloss_shape(kind):
    m = Image.new('L', (S, S), 0)
    d = ImageDraw.Draw(m)
    if kind == 'round':
        d.ellipse((56, 48, 456, 448), fill=255)
    elif kind == 'stick':
        d.ellipse((66, 58, 446, 438), fill=255)
    elif kind == 'trigger':   # a curved top over a flatter bottom
        a = Image.new('L', (S, S), 0)
        ImageDraw.Draw(a).ellipse((24, 96, 488, 560), fill=255)
        b = Image.new('L', (S, S), 0)
        ImageDraw.Draw(b).rounded_rectangle((24, 96, 488, 372), radius=70, fill=255)
        m = ImageChops.multiply(a, b)
    elif kind == 'dpad':
        d.rounded_rectangle((186, 56, 326, 440), radius=26, fill=255)
        d.rounded_rectangle((64, 178, 448, 318), radius=26, fill=255)
    return m.filter(ImageFilter.GaussianBlur(1.2))

def dome(mask, top, bot, rim, gloss=150):
    im = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    sh = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    sh.paste((0, 0, 0, 120), (0, 18), mask)
    im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(10)))
    im.paste(Image.new('RGBA', (S, S), rim + (255,)), (0, 0), mask)
    inner = erode(mask, 9)
    im.paste(vgrad(top, bot), (0, 0), inner)
    core = erode(mask, 34).filter(ImageFilter.GaussianBlur(26))     # darker toward the lower edge
    dark = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    dark.paste((0, 0, 0, 95), (0, 0), ImageChops.subtract(inner, core))
    cut = Image.new('L', (S, S), 0)
    ImageDraw.Draw(cut).rectangle((0, S // 2, S, S), fill=255)
    dark.putalpha(ImageChops.multiply(dark.getchannel('A'), cut.filter(ImageFilter.GaussianBlur(60))))
    im.alpha_composite(dark)
    x0, y0, x1, y1 = inner.getbbox()
    w, h = x1 - x0, y1 - y0
    hl = Image.new('L', (S, S), 0)                                   # the light on its upper half
    ImageDraw.Draw(hl).ellipse((x0 + w * .14, y0 + h * .05, x1 - w * .14, y0 + h * .52), fill=gloss)
    fade = Image.new('L', (1, S))
    for y in range(S):
        fade.putpixel((0, y), max(0, min(255, int(255 * (1 - (y - y0) / (h * .52))))) if y >= y0 else 255)
    hl = ImageChops.multiply(ImageChops.multiply(hl, fade.resize((S, S))), inner).filter(ImageFilter.GaussianBlur(5))
    g = Image.new('RGBA', (S, S), (255, 255, 255, 0))
    g.putalpha(hl)
    im.alpha_composite(g)
    return im

def letter(im, box, text, size, ink=INK, edge=EDGE, dy=0, shadow=True, sw=None):
    f = ImageFont.truetype(FONT, size)
    d = ImageDraw.Draw(im)
    sw = sw or max(8, size // 11)
    cx, cy = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2 + dy
    if shadow:
        d.text((cx, cy + 5), text, font=f, anchor='mm', fill=(0, 0, 0, 90), stroke_width=sw, stroke_fill=(0, 0, 0, 90))
    d.text((cx, cy), text, font=f, anchor='mm', fill=ink, stroke_width=sw, stroke_fill=edge)

DARK = dict(top=(92, 96, 106), bot=(30, 32, 38), rim=(12, 13, 16))
LITE = dict(top=(236, 238, 242), bot=(150, 154, 164), rim=(60, 63, 72))
GLOSS = {'A': dict(top=(64, 196, 150), bot=(8, 96, 84), rim=(4, 52, 48)), 'B': dict(top=(232, 84, 84), bot=(140, 24, 30), rim=(84, 10, 16)),
         'X': dict(top=(96, 156, 236), bot=(28, 70, 150), rim=(14, 36, 88)), 'Y': dict(top=(246, 206, 84), bot=(176, 120, 14), rim=(104, 66, 6))}
ARMS = {'up': (186, 56, 326, 190), 'down': (186, 306, 326, 440), 'left': (64, 178, 198, 318), 'right': (314, 178, 448, 318)}

def gloss_icons():
    out = {}
    for c in 'ABXY':
        m = gloss_shape('round')
        im = dome(m, **GLOSS[c])
        letter(im, m.getbbox(), c, 250)
        out[c] = im
    for n in ('ZL', 'ZR'):
        m = gloss_shape('trigger')
        im = dome(m, **LITE)
        letter(im, m.getbbox(), n, 170, ink=(250, 250, 252), edge=(40, 43, 52), dy=10)
        out[n] = im
    for n in ('L', 'R'):
        m = gloss_shape('stick')
        im = dome(m, **DARK)
        r = Image.new('L', (S, S), 0)
        ImageDraw.Draw(r).ellipse((116, 108, 396, 388), outline=255, width=10)
        ring = Image.new('RGBA', (S, S), (0, 0, 0, 0))
        ring.paste((0, 0, 0, 70), (0, 0), r.filter(ImageFilter.GaussianBlur(2)))
        im.alpha_composite(ring)
        letter(im, m.getbbox(), n, 170)
        out['stick' + n] = im
    for way, box in ARMS.items():      # the Control Pad with one arm red, as the games show a direction
        m = gloss_shape('dpad')
        im = dome(m, **LITE)
        arm = Image.new('L', (S, S), 0)
        ImageDraw.Draw(arm).rounded_rectangle(box, radius=26, fill=255)
        red = dome(ImageChops.multiply(arm.filter(ImageFilter.GaussianBlur(1.2)), m), top=(236, 70, 70), bot=(150, 20, 28), rim=(60, 63, 72))
        red.putalpha(ImageChops.multiply(red.getchannel('A'), erode(arm, 9)))
        im.alpha_composite(red)
        out['dpad_' + way] = im
    return out

# ------------------------------------------------------------------ XD's look: flat, a thick black edge
K = (16, 16, 18)
FLAT = {'A': (38, 168, 150), 'B': (196, 34, 40), 'X': (60, 120, 214), 'Y': (232, 178, 30)}
GREY, PALE = (74, 78, 88), (150, 154, 162)

def flat_base(kind, fill, hi=None):
    im = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    E = 26
    def two(fn, box, **kw):
        fn(box, fill=K, **kw)
        x0, y0, x1, y1 = box
        fn((x0 + E, y0 + E, x1 - E, y1 - E), fill=fill, **{k: max(4, v - E) for k, v in kw.items()})
    if kind == 'round':
        two(d.ellipse, (56, 56, 456, 456))
    elif kind == 'pill':
        two(d.rounded_rectangle, (24, 150, 488, 362), radius=106)
    elif kind == 'trigger':
        for e, c in ((0, K), (E, fill)):
            a = Image.new('L', (S, S), 0)
            ImageDraw.Draw(a).ellipse((24 + e, 110 + e, 488 - e, 574 - e), fill=255)
            b = Image.new('L', (S, S), 0)
            ImageDraw.Draw(b).rounded_rectangle((24 + e, 110 + e, 488 - e, 386 - e), radius=max(8, 64 - e), fill=255)
            im.paste(Image.new('RGBA', (S, S), c + (255,)), (0, 0), ImageChops.multiply(a, b))
    elif kind == 'stick':
        two(d.ellipse, (56, 56, 456, 456))
        d.ellipse((132, 132, 380, 380), fill=K)
        d.ellipse((152, 152, 360, 360), fill=(210, 212, 218))
    elif kind == 'dpad':
        for e, c in ((0, K), (E, fill)):
            d.rounded_rectangle((176 + e, 40 + e, 336 - e, 472 - e), radius=max(6, 30 - e), fill=c)
            d.rounded_rectangle((40 + e, 176 + e, 472 - e, 336 - e), radius=max(6, 30 - e), fill=c)
        if hi:
            box = {'up': (176 + E, 40 + E, 336 - E, 190), 'down': (176 + E, 322, 336 - E, 472 - E),
                   'left': (40 + E, 176 + E, 190, 336 - E), 'right': (322, 176 + E, 472 - E, 336 - E)}[hi]
            d.rounded_rectangle(box, radius=8, fill=(214, 40, 48))
    return im

def flat_icons():
    out = {}
    for c in 'ABXY':
        im = flat_base('round', FLAT[c])
        letter(im, im.getbbox(), c, 250, edge=K, shadow=False, sw=28)
        out[c] = im
    for n in ('ZL', 'ZR'):
        im = flat_base('trigger', PALE)
        letter(im, im.getbbox(), n, 170, edge=K, dy=14, shadow=False, sw=20)
        out[n] = im
    im = flat_base('pill', PALE)
    letter(im, im.getbbox(), 'R', 170, edge=K, shadow=False, sw=20)
    out['R'] = im
    for n in ('ZL', 'ZR'):                       # on the orange arrows XD puts behind L and R where they turn a page
        W = int(S * 1.55)
        im = Image.new('RGBA', (W, S), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        for tip, base in ((16, 210), (W - 16, W - 210)):
            d.polygon([(tip, 270), (base, 270 - 150), (base, 270 + 150)], fill=K)
            e = 34 if tip < base else -34
            d.polygon([(tip + e * 1.5, 270), (base, 270 - 150 + 44), (base, 270 + 150 - 44)], fill=(226, 110, 40))
        im.alpha_composite(out[n], ((W - S) // 2, 0))
        out[n + '_arrows'] = im
    im = flat_base('round', GREY)                # START is the + button
    d = ImageDraw.Draw(im)
    for g, c in ((16, K), (0, INK)):
        d.rounded_rectangle((256 - 96 - g, 256 - 30 - g, 256 + 96 + g, 256 + 30 + g), radius=8 + g, fill=c)
        d.rounded_rectangle((256 - 30 - g, 256 - 96 - g, 256 + 30 + g, 256 + 96 + g), radius=8 + g, fill=c)
    out['plus'] = im
    for n in ('L', 'R'):
        im = flat_base('stick', GREY)
        letter(im, im.getbbox(), n, 150, ink=K, edge=(210, 212, 218), shadow=False, sw=2)
        out['stick' + n] = im
    for way in ARMS:
        out['dpad_' + way] = flat_base('dpad', PALE, way)
    return out

# ------------------------------------------------------------------ where they go
# A picture: the hash and size texture packs name it by (tex1_<w>x<h>_<hash>), the look, then each button's
# rectangle in the picture's own texels (x, y, w, h) and the icon. 'over' paints on top of what is there (a button
# that sits on other art); the others clear their rectangle first. A second rectangle is where the icon goes inside
# the cleared one (the old button was larger than the new, or off the line of its neighbour).
G, F = 'gloss', 'flat'
PICTURES = [
    # both games: the blue bar's A and B
    (0x2e3dce6145065035, 230, 100, G, [(150, 70, 27, 27, 'A'), (121, 72, 25, 25, 'B')]),
    (0x73c3297df3685676, 94, 114, G, [(63, 1, 25, 26, 'B'), (64, 28, 27, 28, 'A')]),
    # both games: the item and moves menu
    (0x2edf701e2d2c73e9, 329, 486, G, [(130, 456, 27, 28, 'A'), (171, 454, 25, 26, 'B')]),
    # both games: the Game Boy Advance connection screen's 1P B
    (0xd18705658d249259, 640, 347, G, [(308, 5, 26, 26, 'B')]),
    # Colosseum: name entry, mail, the PC's boxes, the PC's list
    (0x2d757bb0abfae2d9, 616, 62, G, [(141, 17, 27, 28, 'A')]),
    (0x4a8ef9cee26b2a4b, 546, 336, G, [(173, 239, 34, 35, 'A')]),
    (0x473dd8e84cb9d101, 558, 601, G, [(266, 430, 25, 25, 'B'), (413, 554, 52, 34, 'ZL'), (473, 553, 52, 35, 'ZR')]),
    (0x10947ef916567b0c, 451, 370, G, [(386, 3, 62, 41, 'ZL'), (353, 51, 61, 41, 'ZR'), (354, 99, 47, 51, 'stickR'),
                                        (294, 309, 41, 41, 'A', 'over')]),
    # Colosseum: the battle screens' Control Pad directions, and B and X
    (0x592cd77b475e4a80, 256, 239, G, [(219, 5, 34, 34, 'dpad_left'), (219, 55, 34, 34, 'dpad_right'), (219, 93, 34, 34, 'dpad_up')]),
    (0x799f46b5d19db07f, 640, 176, F, [(397, 106, 25, 26, 'B'), (430, 102, 26, 33, 'X', (431, 106, 25, 26))]),
    # XD: its sheet of buttons
    (0xc7bbd6ae01cc8a7d, 242, 54, F, [(2, 1, 84, 21, 'plus'), (88, 2, 24, 19, 'ZL'), (115, 2, 24, 19, 'ZR'), (141, 2, 28, 28, 'dpad_up'),
                                       (171, 2, 28, 28, 'dpad_left'), (203, 1, 38, 27, 'plus'), (3, 25, 24, 24, 'A'), (30, 26, 22, 22, 'B'),
                                       (54, 26, 23, 22, 'X'), (79, 26, 23, 22, 'Y'), (106, 25, 24, 24, 'stickL'), (175, 35, 34, 16, 'R')]),
    (0x8641347219b4738c, 78, 55, F, [(1, 1, 72, 17, 'plus'), (0, 20, 24, 17, 'ZR'), (37, 20, 17, 17, 'stickR'), (56, 20, 21, 17, 'ZL'),
                                      (38, 37, 16, 18, 'X')]),
    # XD: the Pokemon pages' X, R, A and B, each on the black end of its label ('disc': a black disc under the icon,
    # over the old button, so the label's own shape stays)
    (0xce9c1876be60b66f, 81, 55, F, [(2, 2, 24, 24, 'X', 'disc'), (55, 2, 24, 24, 'ZR', 'disc'), (2, 28, 24, 24, 'A', 'disc'),
                                      (29, 28, 24, 24, 'B', 'disc')]),
    # XD: the battle and party panels' Control Pad directions, L and R on their arrows, B, X and START
    (0xfcfd2cdc711495be, 306, 222, F, [(38, 169, 26, 27, 'dpad_left'), (38, 196, 26, 26, 'dpad_up')]),
    (0x3675ab08ff7642dd, 310, 105, F, [(99, 69, 51, 33, 'ZL_arrows'), (153, 69, 51, 33, 'ZR_arrows')]),
    (0x196c5c4983995e96, 516, 162, F, [(467, 2, 45, 29, 'ZL_arrows'), (466, 34, 45, 29, 'ZR_arrows')]),
    (0x391062ebb460d03d, 371, 240, F, [(6, 175, 30, 31, 'B'), (112, 134, 27, 37, 'X', (112, 139, 27, 27)), (45, 175, 38, 30, 'plus')]),
    (0xc96e96cab44e06eb, 450, 207, F, [(265, 37, 32, 20, 'ZL', 'over'), (330, 37, 32, 20, 'ZR', 'over')]),
    # XD: the monitors' L, R, C and A
    (0xf8bf80969f7d7848, 512, 230, F, [(278, 152, 22, 18, 'ZL'), (278, 174, 22, 18, 'ZR'), (363, 147, 23, 22, 'stickR'), (363, 169, 23, 22, 'A')]),
]

# Colosseum's language packs (COLO_LANGUAGE) bring some of these pictures with their words translated, so under hashes
# of their own: German, French, Spanish, Italian (release language-packs-1.0.0; the Japanese one brings none of them).
# The buttons are where the US disc's are but in the Spanish and Italian item and moves menu, whose place is given.
MOVED = {'A': (122, 449, 27, 28), 'B': (260, 420, 25, 26)}
PACKS = {
    0x2edf701e2d2c73e9: [(0x0753d25a69e169a3,), (0x655c8dd4a2af8f41,), (0x7af9c6f61472fe40, MOVED), (0xf8c06add0b582dfc, MOVED)],
    0xd18705658d249259: [(0x1a2c9b52bbeb7a6d,), (0x96a07dad51f1591a,), (0x6ecc9275b06703d7,), (0x05c6066be280d5f9,)],
    0x4a8ef9cee26b2a4b: [(0x131ebbc3d4576ea4,), (0x91aeab21d7c04a48,), (0x28679ec1d18d08d2,), (0xe3c96560c36de5a1,)],
    0x473dd8e84cb9d101: [(0x0f80e9eceb14df2c,), (0x776a697c3cafbc8c,), (0xa19396107a9943ec,), (0xb0a95a460790dc6f,)],
    0x10947ef916567b0c: [(0xba8ca53e90cb120a,), (0xcba40e5cb7c60922,), (0xbb1f3b9500572790,), (0xe37fb80fd044391f,)],
    0x592cd77b475e4a80: [(0xa8aa1f9c1196722e,), (0xe80bdceb267a5661,), (0xcf69e0e0a6389f6d,), (0xcf1d12886d0f748c,)],
}

def with_packs(pictures):
    out = list(pictures)
    for hash_, w, h, look, spots in pictures:
        for pack, *moved in PACKS.get(hash_, ()):
            out.append((pack, w, h, look, [moved[0][s[4]] + s[4:] for s in spots] if moved else spots))
    return out

def fit(icon, w, h):
    """the icon, cut to its own edge, as large as fits in w x h, centred"""
    t = icon.crop(icon.getbbox())
    k = min(w / t.width, h / t.height)
    tw, th = max(1, round(t.width * k)), max(1, round(t.height * k))
    out = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    out.alpha_composite(t.resize((tw, th), Image.LANCZOS), ((w - tw) // 2, (h - th) // 2))
    return out

def rle(im):
    """runs of equal pixels: a count (1-255), then R G B A"""
    out = bytearray()
    px = list(im.getdata())
    i = 0
    while i < len(px):
        p = px[i] if px[i][3] else (0, 0, 0, 0)
        n = 1
        while i + n < len(px) and n < 255 and (px[i + n] if px[i + n][3] else (0, 0, 0, 0)) == p:
            n += 1
        out += bytes((n,) + p)
        i += n
    return bytes(out)

def patches(icons):
    """every picture's patches at the renderer's scale: (hash, w, h, [(x, y, image, over)])"""
    out = []
    for hash_, w, h, look, spots in with_packs(PICTURES):
        ps = []
        for s in spots:
            x, y, sw, sh, name = s[:5]
            assert 0 <= x and 0 <= y and x + sw <= w and y + sh <= h, (hex(hash_), s)
            opt = s[5] if len(s) > 5 else None
            if isinstance(opt, tuple):
                ix, iy, iw, ih = opt
                assert x <= ix and y <= iy and ix + iw <= x + sw and iy + ih <= y + sh, (hex(hash_), s)
                im = Image.new('RGBA', (sw * SCALE, sh * SCALE), (0, 0, 0, 0))
                im.alpha_composite(fit(icons[look][name], iw * SCALE, ih * SCALE), ((ix - x) * SCALE, (iy - y) * SCALE))
            elif opt == 'disc':
                im = Image.new('RGBA', (sw * SCALE * 4, sh * SCALE * 4), (0, 0, 0, 0))
                ImageDraw.Draw(im).ellipse((SCALE * 4, SCALE * 4, im.width - SCALE * 4 - 1, im.height - SCALE * 4 - 1), fill=(0, 0, 0, 255))
                im = im.resize((sw * SCALE, sh * SCALE), Image.LANCZOS)
                im.alpha_composite(fit(icons[look][name], (sw - 2) * SCALE, (sh - 2) * SCALE), (SCALE, SCALE))
            else:
                im = fit(icons[look][name], sw * SCALE, sh * SCALE)
            ps.append((x * SCALE, y * SCALE, im, opt in ('over', 'disc')))
        out.append((hash_, w, h, ps))
    return out

def write_inc(path, pics):
    data = bytearray()
    spots, atlases, drawn, places = [], [], {}, {}   # (a drawing, and a picture's places, are written once)
    for hash_, w, h, ps in pics:
        rows = []
        for x, y, im, over in ps:
            r = rle(im)
            if (im.width, r) not in drawn:
                drawn[im.width, r] = len(data)
                data += r
            rows.append('    {%d, %d, %d, %d, %d, %d, %d},' % (x, y, im.width, im.height, drawn[im.width, r], len(r), int(over)))
        if tuple(rows) not in places:
            places[tuple(rows)] = len(spots)
            spots += rows
        atlases.append('    {0x%016xull, %d, %d, %d, %d},' % (hash_, w, h, places[tuple(rows)], len(rows)))
    with open(path, 'w') as f:
        f.write('// Made by switch-port/tools/switchbuttons/make.py: do not edit. The Switch buttons drawn over the games\' menu\n'
                '// pictures (gx_switchbuttons.cpp): our own drawings and their places, nothing of the games\' art.\n')
        f.write('static const int kSwBtnScale = %d;\n' % SCALE)
        f.write('static const SwBtnAtlas kSwBtnAtlases[] = {  // hash, width, height, first spot, spots\n%s\n};\n' % '\n'.join(atlases))
        f.write('static const SwBtnSpot kSwBtnSpots[] = {  // x, y, w, h (scaled), data offset, data bytes, over\n%s\n};\n' % '\n'.join(spots))
        f.write('static const uint8_t kSwBtnData[] = {')
        for i in range(0, len(data), 32):
            f.write('\n    ' + ','.join(str(b) for b in data[i:i + 32]) + ',')
        f.write('\n};\n')
    return len(data), len(spots)

def main():
    global FONT
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=os.path.join(HERE, '../../games/src/ext/sms_gx/src/gx_switchbuttons_data.inc'))
    ap.add_argument('--icons', help='also write each icon as a PNG into this folder')
    ap.add_argument('--font', default=os.path.join(HERE, '../../work/pokemon-colosseum/ext/inter/Inter-SemiBold.ttf'))
    a = ap.parse_args()
    FONT = a.font
    if not os.path.exists(FONT):
        sys.exit('make.py: no font at %s (run ./setup.sh fetch, or give --font)' % FONT)
    icons = {G: gloss_icons(), F: flat_icons()}
    if a.icons:
        os.makedirs(a.icons, exist_ok=True)
        for look in icons:
            for n, im in icons[look].items():
                im.resize((128, 128), Image.LANCZOS).save(os.path.join(a.icons, '%s-%s.png' % (look, n)))
    nbytes, nspots = write_inc(a.out, patches(icons))
    print('make.py: %d pictures, %d buttons, %d bytes -> %s' % (len(with_packs(PICTURES)), nspots, nbytes, os.path.normpath(a.out)))

if __name__ == '__main__':
    main()
