"""The 3DS games' Mega Evolution effect (em000) and Primal Reversion effects (ee027, ee028), from a decrypted Sun / Moon / Ultra Sun / Ultra Moon ROM, as one file
the game plays when a Pokemon Mega Evolves (port_src/megafx_core.inc in the game has the player).

usage: megafx.py ROM_3DS OUT_FILE   (make_models.py makes it as models/mega-evolution.bin)

The effect's models sit in the battle effect archive (/a/0/8/7 in Ultra Sun and Ultra Moon), each a GF model pack
(magic 0x00010000: models, textures, shaders) named em000_cNN_..., and after the last of them their seven motions
(GFMotion 0x00060000) in the same order:

  c01 aurastart01_root   a ring of smoke rising from the ground about the Pokemon
  c02 lineroll01_in      four ribbons of light winding up about it
  c02 bg_wind01_in       a funnel of streaks rushing in to it (turned to the camera)
  c03 ball_start01       a ball of light closing on it
  c04 ball_break01       the shell of the ball, which cracks and breaks apart, with two slashes of light
  c02 bg_wind01_out      the streaks rushing out again
  c06 megamark01         the Mega Evolution mark, with lines behind it

The 3DS's own cut-scene (its camera and its particles, em000's SPBD files) is not here: each part plays where the battle's
camera already looks, at the Pokemon, at the times of SETS, which follow the cut numbers.

Each frame of each part is baked at 60 frames a second (the motions are 30): every bone's skinning matrix, every
material's six constant colours and every texture unit's coordinate matrix. A material's PICA200 combiner (its shader's
texture environment, registers 0xC0-0xFF) is turned into GameCube TEV stages (pica_to_tev); fragment lighting, which
the effect uses only for the shell's toon shading, is taken as full on.

The file also has what the game's move window draws its Mega Evolution and Z-Move switch with (host/movecategory.c: a tab
of the window's own beside the Pokemon's name): the 3DS's Mega Evolution symbol as its button draws it (dark, with
rainbow stripes, in a white outline: drawn from the shape of BG_Logo_Mega, in the battle menu's layout archive, an ALYT
holding a SARC of BFLIM pictures), the
Z-Power button's emblem (Grpfont_Battle_Zenryoku, cut from its gold), and the two surfaces the tab takes switched on:
the Mega Evolution button's pearly rainbow and the Z-Power button's gold.

The file is big-endian, as the game reads it:
  header  'MGFX', version, part count, parts offset, texture count, textures offset, effect count, effects offset,
          picture count, pictures offset
  texture u16 width, u16 height, u32 GX format (RGBA8), u8 wrap s, u8 wrap t, u16 0, u32 data offset (32-aligned)
  picture u16 width, u16 height, u16 x, y, width, height of what's drawn in it, u32 data offset (GX RGBA8,
          32-aligned): UI_PICTURES' order
  part    see write_part
"""
import math
import os
import struct
import sys

import gfmodel
import gfmotion
import gftexture
import mat4
import rom3ds

VERSION = 4
ARCHIVES = ('/a/0/8/7',)
# The effects, in the file's order (the game asks for one by its number, host/gen6_mega.inc): each its parts, where
# each part plays (and when the Pokemon is hidden, changes and shows again): (model, its first frame (of 60 a second), at the Pokemon's feet (0) or its middle (1), turned as
# the battle has it (0) or to the camera (1), how long it plays (None: its motion's length; a part with no motion
# shows still, a looping motion goes round), and the frame the model changes on, under the effect.
#   0  Mega Evolution (em000, Sun / Moon's own)
#   1  Primal Reversion, Kyogre's (ee027: the Blue Orb's jewel with the Alpha mark, which cracks and breaks)
#   2  Primal Reversion, Groudon's (ee028: the Red Orb's, with the Omega mark)
SETS = [
    # The shell swells until frame 258. Its pieces fly apart from 260 and clear the centre at 266.
    dict(name='Mega Evolution', guess=4646, cover=150, swap=230, reveal=266, parts=[
        ('em000_c01_aurastart01_root', 0, 0, 0, None),
        ('em000_c02_lineroll01_in', 30, 0, 0, None),
        ('em000_c02_bg_wind01_in', 40, 1, 1, None),
        ('em000_c03_ball_start01', 130, 1, 1, None),
        ('em000_c04_ball_break01', 200, 1, 1, None),
        ('em000_c02_bg_wind01_out', 262, 1, 1, None),
        ('em000_c06_megamark01', 262, 1, 1, None)]),
]
for _code, _guess in (('027', 4305), ('028', 4317)):
    _jewel = 'jewel03' if _code == '027' else 'jewel02'
    _colour = 'blue' if _code == '027' else 'red'
    # Both jewels stay solid until about 314. Show the new form as the pieces move apart.
    SETS.append(dict(name='Primal Reversion ' + _code, guess=_guess, cover=115, swap=250, reveal=324, parts=[
        ('ee%s_under02' % _code, 0, 0, 0, 400),
        ('ee%s_cyclon01' % _code, 0, 0, 0, None),
        ('ee%s_ghater01' % _code, 30, 1, 1, 150),
        ('ee%s_%s_%s' % (_code, _jewel, _colour), 90, 1, 1, None),
        ('ee%s_%s_black' % (_code, _jewel), 200, 1, 1, None),
        ('ee%s_splash01' % _code, 260, 1, 1, None)]))
UNIT = 0.1   # 3DS centimetres to GameCube units (decimetres)


# ---- the archive ----
def model_pack(d):
    """A GF model pack -> five lists of (name, offset): models, textures, (two unknown), shaders."""
    counts = struct.unpack_from('<5I', d, 4)
    out = [[] for _ in range(5)]
    pp = 0x18
    for s in range(5):
        for e in range(counts[s]):
            a = struct.unpack_from('<I', d, pp + e * 4)[0]
            n = d[a]
            name = d[a + 1:a + 1 + n].decode('ascii', 'replace')
            out[s].append((name, struct.unpack_from('<I', d, a + 1 + n)[0]))
        pp += counts[s] * 4
    return out


def motion_names(mo):
    return set(mo['bones']) | set(mo['uv']) | set(mo['constants']) | set(mo['visibility'])


def model_names(gf):
    return set(b['name'] for b in gf['skeleton']) | set(m['name'] for m in gf['materials']) | set(m['name'] for m in gf['meshes'])


def find_set(g, effect):
    """{part name: (model pack bytes, motion bytes or None)} for one effect: its packs by their models' names, and each
    one's motion (GFMotion 0x00060000, after the packs) by the bones, materials and meshes it moves."""
    wanted = [p[0] for p in effect['parts']]
    names = {}
    guess = effect['guess']
    for start, stop in ((guess, guess + len(wanted) + 2), (0, g.entry_cnt)):
        if start >= g.entry_cnt:
            continue
        for i in range(start, min(stop, g.entry_cnt)):
            try:
                d = g.get_entry(i)
            except Exception:
                continue
            if len(d) < 0x20 or struct.unpack_from('<I', d, 0)[0] != 0x00010000:
                continue
            try:
                models = model_pack(d)[0]
            except Exception:
                continue
            if models and models[0][0] in wanted:
                names[models[0][0]] = (i, d)
        if len(names) == len(wanted):
            break
    if len(names) != len(wanted):
        raise ValueError('no %s effect (%s)' % (effect['name'], ', '.join(n for n in wanted if n not in names)))
    gfs = {n: gfmodel.read_gfmodel(d[model_pack(d)[0][0][1]:]) for n, (_, d) in names.items()}
    motions = []
    for i in range(max(i for i, _ in names.values()) + 1, g.entry_cnt):
        d = g.get_entry(i)
        if len(d) < 8 or struct.unpack_from('<I', d, 0)[0] != 0x00060000:
            break
        mo = gfmotion.read_gfmotion(d)
        if mo:
            motions.append((d, motion_names(mo)))
    out = {n: (d, None) for n, (_, d) in names.items()}
    order = sorted(names, key=lambda n: names[n][0])
    if len(motions) == len(order) and all(moved & model_names(gfs[n]) for n, (_, moved) in zip(order, motions)):
        for n, (d, _) in zip(order, motions):   # one each, in the packs' order (Mega Evolution's)
            out[n] = (out[n][0], d)
        return out
    # fewer: each to the pack whose bones, materials and meshes it moves most, of those with none yet (Primal
    # Reversion's: its backboard and ground circle stand still)
    for d, moved in sorted(motions, key=lambda m: -max(len(m[1] & model_names(g)) for g in gfs.values())):
        free = [n for n in order if out[n][1] is None and moved & model_names(gfs[n])]
        if free:
            best = max(free, key=lambda n: len(moved & model_names(gfs[n])))
            out[best] = (out[best][0], d)
    return out


def find_parts(rom):
    """For each effect of SETS, {part name: (model pack bytes, motion bytes or None)}, from the ROM's battle effect
    archive."""
    for path in ARCHIVES:
        if path not in rom.files:
            continue
        g = rom.garc(path)
        return [find_set(g, effect) for effect in SETS]
    raise ValueError('This ROM has no battle effect archive')


# ---- PICA200 combiner -> GX TEV ----
SRC = {0: 'vtx', 1: 'lit', 2: 'lit2', 3: 't0', 4: 't1', 5: 't2', 6: 't3', 13: 'buf', 14: 'k', 15: 'prev'}
COLOUR_OPERAND = {0: ('rgb', 0), 1: ('rgb', 1), 2: ('a', 0), 3: ('a', 1), 4: ('r', 0), 5: ('r', 1), 8: ('g', 0),
                  9: ('g', 1), 12: ('b', 0), 13: ('b', 1)}
ALPHA_OPERAND = {0: ('a', 0), 1: ('a', 1), 2: ('r', 0), 3: ('r', 1), 4: ('g', 0), 5: ('g', 1), 6: ('b', 0), 7: ('b', 1)}
STAGE_REGS = (0xC0, 0xC8, 0xD0, 0xD8, 0xF0, 0xF8)

# GX: colour inputs, alpha inputs, konst selections, registers
CC = dict(CPREV=0, APREV=1, C0=2, A0=3, C1=4, A1=5, C2=6, A2=7, TEXC=8, TEXA=9, RASC=10, RASA=11, ONE=12, HALF=13,
          KONST=14, ZERO=15)
CA = dict(APREV=0, A0=1, A1=2, A2=3, TEXA=4, RASA=5, KONST=6, ZERO=7)
PREV, REG0, REG1, REG2 = 0, 1, 2, 3
KC = {'rgb': 0x0C, 'r': 0x10, 'g': 0x14, 'b': 0x18, 'a': 0x1C}   # + konst register
KA = {'r': 0x10, 'g': 0x14, 'b': 0x18, 'a': 0x1C}
SCALE = {1: 0, 2: 1, 4: 2}


def shader_regs(blob):
    """The PICA registers a GF shader sets (its command list holds the texture environment)."""
    regs = {}
    for o in range(0, len(blob) - 8, 4):
        hdr = struct.unpack_from('<I', blob, o + 4)[0]
        if (hdr & 0xFFFF) == 0xC0 and ((hdr >> 16) & 0xF) == 0xF:
            for reg, val, _ in gfmodel._read_pica_commands(blob, o, (len(blob) - o) // 4):
                regs[reg] = val
            break
    return regs


class Tev:
    """GX TEV stages being made for one material: each [texcoord/map or 0xFF, swap, kc, ka, colour (a, b, c, d, op,
    bias, scale, out), alpha (a, b, c, d, op, bias, scale, out)]."""

    def __init__(self, konst_of):
        self.stages = []
        self.konst = []           # material constant index of each GX konst register (at most 4)
        self.konst_of = konst_of  # PICA stage -> material constant index
        self.warnings = []

    def konst_reg(self, constant):
        if constant not in self.konst:
            if len(self.konst) == 4:
                raise ValueError('more than four constant colours')
            self.konst.append(constant)
        return self.konst.index(constant)

    def stage(self, tex, swap, kc, ka, colour, alpha):
        self.stages.append([tex, swap, kc, ka, colour, alpha])


def operand_input(op, alpha, ctx):
    """A GX input for one PICA operand in the stage being made, or None when it needs a temporary register first.
    ctx: the stage's texture (index or None), its swap ('rgba' / 'rgbr'), its konst register and the PICA stage."""
    src, comp, inv = op
    if inv:
        return None
    if src == 'one':
        if alpha:
            return ('KONST_ONE',)
        return CC['ONE']
    if src == 'zero':
        return CA['ZERO'] if alpha else CC['ZERO']
    if src in ('prev', 'buf', 'vtx', 'reg0', 'reg1'):
        if alpha:
            if comp != 'a':
                return None
            return CA[{'prev': 'APREV', 'buf': 'A2', 'vtx': 'RASA', 'reg0': 'A0', 'reg1': 'A1'}[src]]
        if comp == 'rgb':
            return CC[{'prev': 'CPREV', 'buf': 'C2', 'vtx': 'RASC', 'reg0': 'C0', 'reg1': 'C1'}[src]]
        if comp == 'a':
            return CC[{'prev': 'APREV', 'buf': 'A2', 'vtx': 'RASA', 'reg0': 'A0', 'reg1': 'A1'}[src]]
        return None
    if src == 'k':
        return ('KONST', comp)
    if src.startswith('t'):
        unit = int(src[1])
        if ctx['tex'] is None:
            ctx['tex'] = unit
        if ctx['tex'] != unit:
            return None
        if alpha:
            want = 'rgbr' if comp == 'r' else 'rgba' if comp == 'a' else None
        else:
            want = None if comp == 'rgb' else 'rgba' if comp == 'a' else False
        if want is False:
            return None
        if want:
            if ctx['swap'] not in (None, want):
                return None
            ctx['swap'] = want
        return CA['TEXA'] if alpha else (CC['TEXA'] if comp == 'a' else CC['TEXC'])
    return None


def pica_to_tev(regs, constant_of, has_colours):
    """The material's six PICA stages as GX TEV stages (Tev), with the buffer kept in REG2 and complements, a second
    texture or a swizzle a stage can't read directly made first in REG0 / REG1."""
    tev = Tev(constant_of)
    buf_bits = (regs.get(0xE0, 0) >> 8) & 0xF
    buf_value = ('static', regs.get(0xFD, 0))   # what REG2 holds: a fixed colour, a constant, or a stage's output
    reads_buf = []
    stages = []
    for s, base in enumerate(STAGE_REGS):
        src, opd, cmb, _, sc = (regs.get(base + k, 0) for k in range(5))
        colour = [(SRC.get((src >> (4 * i)) & 0xF, 'zero'), *COLOUR_OPERAND.get((opd >> (4 * i)) & 0xF, ('rgb', 0))) for i in range(3)]
        alpha = [(SRC.get((src >> (16 + 4 * i)) & 0xF, 'zero'), *ALPHA_OPERAND.get((opd >> (12 + 4 * i)) & 7, ('a', 0))) for i in range(3)]
        stages.append((colour, alpha, cmb & 0xF, (cmb >> 16) & 0xF, 1 << (sc & 3), 1 << ((sc >> 16) & 3)))
        reads_buf.append(any(o[0] == 'buf' for o in colour[:OPERANDS[cmb & 0xF]] + alpha[:OPERANDS[(cmb >> 16) & 0xF]]))

    def lit(o):   # fragment lighting, which the shell's toon shading uses: as if lit full on (both white)
        return ('one', o[1], o[2]) if o[0] in ('lit', 'lit2') else o

    prev_const = None   # the PICA 'previous' while it is a material constant not yet put in PREV
    for s, (colour, alpha, cop, aop, cscale, ascale) in enumerate(stages):
        cop, colour = simplify(cop, [lit(o) for o in colour[:OPERANDS[cop]]], 'rgb')
        aop, alpha = simplify(aop, [lit(o) for o in alpha[:OPERANDS[aop]]], 'a')
        passthrough = cop == 0 and aop == 0 and colour[0] == ('prev', 'rgb', 0) and alpha[0] == ('prev', 'a', 0)
        constant = cop == 0 and aop == 0 and colour[0] == ('k', 'rgb', 0) and alpha[0] == ('k', 'a', 0)
        reads_prev = any(o[0] == 'prev' for o in colour + alpha)
        if prev_const is not None and reads_prev and not passthrough:
            k = tev.konst_reg(prev_const)
            tev.stage(0xFF, 'rgba', KC['rgb'] + k, KA['a'] + k, (15, 15, 15, 14, 0, 0, 0, PREV), (7, 7, 7, 6, 0, 0, 0, PREV))
            prev_const = None
        if constant:
            prev_const = constant_of[s]
        elif not passthrough:
            prev_const = None
            emit_stage(tev, s, colour, alpha, cop, aop, cscale, ascale)
        # the buffer after this stage (PICA updates it from stages 0-3 for the stage after the next)
        if s < 4 and buf_bits & (1 << s) and any(reads_buf[s + 1:]):
            if s + 1 < 6 and reads_buf[s + 1]:
                tev.warnings.append('stage %d reads the buffer stage %d writes' % (s + 1, s))
            if constant:
                buf_value = ('konst', constant_of[s])
            else:
                if prev_const is not None:
                    buf_value = ('konst', prev_const)
                else:
                    tev.stage(0xFF, 'rgba', 0x0C, 0x1C, (15, 15, 15, 0, 0, 0, 0, REG2), (7, 7, 7, 3, 0, 0, 0, REG2))
                    buf_value = ('stage',)
    if prev_const is not None or not tev.stages:   # the result is a constant
        k = tev.konst_reg(prev_const if prev_const is not None else constant_of[5])
        tev.stage(0xFF, 'rgba', KC['rgb'] + k, KA['a'] + k, (15, 15, 15, 14, 0, 0, 0, PREV), (7, 7, 7, 6, 0, 0, 0, PREV))
    first_buf = ('static', regs.get(0xFD, 0))
    return tev, first_buf if buf_value[0] == 'stage' or buf_value == first_buf else buf_value


OPERANDS = {0: 1, 1: 2, 2: 2, 3: 2, 4: 3, 5: 2, 6: 2, 7: 2, 8: 3, 9: 3}


def simplify(op, ops, comp):
    """A combiner with a zero or one among its operands as the simpler one it is (a lerp between two equal values is
    that value, a product with zero is zero, ...): what fragment lighting left out leaves."""
    zero = lambda o: o[0] == 'zero' and not o[2] or o[0] == 'one' and o[2]
    one = lambda o: o[0] == 'one' and not o[2] or o[0] == 'zero' and o[2]
    z = ('zero', comp, 0)
    ops = [(o[0], comp, o[2]) if o[0] in ('zero', 'one') else o for o in ops]
    if op == 4 and ops[0] == ops[1]:
        return 0, [ops[0]]
    if op == 1:
        if zero(ops[0]) or zero(ops[1]):
            return 0, [z]
        if one(ops[0]):
            return 0, [ops[1]]
        if one(ops[1]):
            return 0, [ops[0]]
    if op == 2:
        if zero(ops[1]):
            return 0, [ops[0]]
        if zero(ops[0]):
            return 0, [ops[1]]
    if op == 8:
        if zero(ops[0]) or zero(ops[1]):
            return 0, [ops[2]]
        if zero(ops[2]):
            return simplify(1, ops[:2], comp)
        if one(ops[0]):
            return simplify(2, [ops[1], ops[2]], comp)
        if one(ops[1]):
            return simplify(2, [ops[0], ops[2]], comp)
    return op, ops


def emit_stage(tev, s, colour, alpha, cop, aop, cscale, ascale):
    """One PICA stage: its temporaries, then the stage itself, which leaves its result in PREV."""
    for attempt in range(3):
        ctx = {'tex': None, 'swap': None}
        temps = {}
        kc = ka = None
        need = []
        cin = []
        for o in colour:
            v = operand_input(o, False, ctx)
            if v is None:
                need.append(('c', o))
            cin.append(v)
        ain = []
        for o in alpha:
            v = operand_input(o, True, ctx)
            if v is None:
                need.append(('a', o))
            ain.append(v)
        if not need:
            break
        # make the operands the stage can't read in REG0 / REG1 (a colour one in a register's colour, an alpha one in
        # its alpha), then read them from there
        regs_used = {'c': 0, 'a': 0}
        for which, o in need:
            r = regs_used[which]
            if r > 1:
                raise ValueError('stage %d needs more than two temporaries' % s)
            regs_used[which] += 1
            reg = 'reg%d' % r
            make_temp(tev, s, o, which == 'a', REG0 + r)
            temps[(which, o)] = reg
        colour = [((temps[('c', o)], 'rgb', 0) if ('c', o) in temps else o) for o in colour]
        alpha = [((temps[('a', o)], 'a', 0) if ('a', o) in temps else o) for o in alpha]
    else:
        raise ValueError('stage %d cannot be made' % s)

    def konst(v, alpha):
        nonlocal kc, ka
        if v == ('KONST_ONE',):
            if ka not in (None, 0):
                raise ValueError('stage %d wants two alpha constants' % s)
            ka = 0
            return CA['KONST']
        if isinstance(v, tuple):
            k = tev.konst_reg(tev.konst_of[s])
            comp = v[1]
            if alpha:
                sel = KA['a' if comp == 'a' else comp] + k
                if ka not in (None, sel):
                    raise ValueError('stage %d wants two alpha constants' % s)
                ka = sel
                return CA['KONST']
            sel = (KC['rgb'] if comp == 'rgb' else KC[comp]) + k
            if kc not in (None, sel):
                raise ValueError('stage %d wants two colour constants' % s)
            kc = sel
            return CC['KONST']
        return v

    cin = [konst(v, False) for v in cin]
    ain = [konst(v, True) for v in ain]
    zc, za = CC['ZERO'], CA['ZERO']
    colour_stage = combine(cop, cin, zc, cscale)
    alpha_stage = combine(aop, ain, za, ascale)
    if colour_stage is None or alpha_stage is None:
        tev.warnings.append('stage %d: combiner %d/%d made as modulate' % (s, cop, aop))
        colour_stage = colour_stage or combine(1, (cin + [zc, zc])[:2], zc, cscale)
        alpha_stage = alpha_stage or combine(1, (ain + [za, za])[:2], za, ascale)
    tex = ctx['tex']
    tev.stage(0xFF if tex is None else tex, ctx['swap'] or 'rgba', kc if kc is not None else 0x0C,
              ka if ka is not None else 0x1C, colour_stage, alpha_stage)


def combine(op, i, zero, scale):
    """GX's d + (1 - c) a + c b (or d minus it) for a PICA combiner on inputs i: (a, b, c, d, op, bias, scale, PREV)."""
    sc = SCALE.get(scale, 0)
    if op == 0:
        return (zero, zero, zero, i[0], 0, 0, sc, PREV)
    if op == 1:
        return (zero, i[0], i[1], zero, 0, 0, sc, PREV)
    if op == 2:
        return (i[1], zero, zero, i[0], 0, 0, sc, PREV)
    if op == 3:
        return (i[1], zero, zero, i[0], 0, 2, sc, PREV)
    if op == 4:
        return (i[1], i[0], i[2], zero, 0, 0, sc, PREV)
    if op == 5:
        return (i[1], zero, zero, i[0], 1, 0, sc, PREV)
    if op == 8:
        return (zero, i[0], i[1], i[2], 0, 0, sc, PREV)
    return None


def make_temp(tev, s, o, alpha, reg):
    """REG0 / REG1 = one operand (its complement, its swizzle, or another texture's), in its colour or its alpha."""
    src, comp, inv = o
    ctx = {'tex': None, 'swap': None}
    plain = (src, comp if not alpha or comp in 'argb' else 'a', 0)
    kc, ka = 0x0C, 0x1C
    if src.startswith('t'):
        ctx['tex'] = int(src[1])
        if alpha:
            ctx['swap'] = 'rgbr' if comp == 'r' else 'rgba'
            v = CA['TEXA']
        else:
            if comp not in ('rgb', 'a'):
                tev.warnings.append('stage %d: texture .%s read as .rgb' % (s, comp))
            v = CC['TEXA'] if comp == 'a' else CC['TEXC']
    elif src == 'k':
        k = tev.konst_reg(tev.konst_of[s])
        if alpha:
            ka = KA[comp] + k
            v = CA['KONST']
        else:
            kc = (KC['rgb'] if comp == 'rgb' else KC[comp]) + k
            v = CC['KONST']
    else:
        v = operand_input((src, 'a' if alpha or comp == 'a' else 'rgb', 0), alpha, ctx)
        if v is None:
            raise ValueError('stage %d: cannot read %s.%s' % (s, src, comp))
        if not alpha and comp not in ('rgb', 'a'):
            tev.warnings.append('stage %d: %s.%s read as .rgb' % (s, src, comp))
    if alpha:
        if inv:   # 1 - x: (1 - x) * 1 + x * 0, the 1 a konst of 1
            if src == 'k':
                raise ValueError('stage %d: 1 - constant alpha' % s)
            ka = 0
            v = v if src != 'k' else v
            a = (CA['KONST'], CA['ZERO'], v, CA['ZERO'], 0, 0, 0, reg)
        else:
            a = (CA['ZERO'], CA['ZERO'], CA['ZERO'], v, 0, 0, 0, reg)
        c = (CC['ZERO'], CC['ZERO'], CC['ZERO'], CC['C0' if reg == REG0 else 'C1'], 0, 0, 0, reg)
    else:
        if inv:
            c = (CC['ONE'], CC['ZERO'], v, CC['ZERO'], 0, 0, 0, reg)
        else:
            c = (CC['ZERO'], CC['ZERO'], CC['ZERO'], v, 0, 0, 0, reg)
        a = (CA['ZERO'], CA['ZERO'], CA['ZERO'], CA['A0' if reg == REG0 else 'A1'], 0, 0, 0, reg)
    tev.stage(0xFF if ctx['tex'] is None else ctx['tex'], ctx['swap'] or 'rgba', kc, ka, c, a)


# ---- textures ----
def gx_rgba8(w, h, rgba):
    """Rows of RGBA bytes (row 0 the GameCube's t = 0) as GX RGBA8: 4x4 tiles, each 16 AR pairs then 16 GB pairs."""
    out = bytearray()
    for ty in range(0, h, 4):
        for tx in range(0, w, 4):
            ar, gb = bytearray(), bytearray()
            for y in range(ty, ty + 4):
                for x in range(tx, tx + 4):
                    if x < w and y < h:
                        o = (y * w + x) * 4
                        r, g, b, a = rgba[o:o + 4]
                    else:
                        r = g = b = a = 0
                    ar += bytes((a, r))
                    gb += bytes((g, b))
            out += ar + gb
    return bytes(out)


WRAP = {0: 0, 1: 0, 2: 1, 3: 2}   # PICA clamp to edge / to border / repeat / mirror -> GX clamp / repeat / mirror


# ---- a part ----
def skeleton(bones):
    """Each bone's parent index (or None) and inverse bind matrix, in centimetres, in the model's order (GF lists a
    parent before its children)."""
    by_name = {b['name']: i for i, b in enumerate(bones)}
    parents, world = [], []
    if not bones:   # (a model of one mesh may have none: it stands at the origin)
        return [None], [mat4.eye()]
    for i, b in enumerate(bones):
        p = by_name.get(b['parent']) if b['parent'] else None
        p = p if p is not None and p < i else None
        local = mat4.mul(mat4.translation(b['translation']), mat4.euler(b['rotation']), mat4.scaling(b['scale']))
        parents.append(p)
        world.append(mat4.mul(world[p], local) if p is not None else local)
    return parents, [mat4.inv(w) for w in world]


def posed(bones, parents, inverse, motion, frame):
    """Each bone's skinning matrix (posed world x inverse bind) at a frame of a parsed GFMotion, in centimetres."""
    tracks = motion.get('bones', {}) if motion else {}
    world, skin = [], []
    if not bones:
        return [mat4.eye()]
    for i, b in enumerate(bones):
        t, r, sc = b['translation'], b['rotation'], b['scale']
        mb = tracks.get(b['name'])
        if mb:
            tr = mb['tracks']
            sc = tuple(gfmotion.evaluate_track(tr[k], frame, sc[k]) for k in range(3))
            if any(tr[3 + k] for k in range(3)):
                if mb['is_axis_angle']:
                    r = gfmotion.axis_angle_to_euler_xyz(*(gfmotion.evaluate_track(tr[3 + k], frame, 0.0) for k in range(3)))
                else:
                    r = tuple(gfmotion.evaluate_track(tr[3 + k], frame, r[k]) for k in range(3))
            t = tuple(gfmotion.evaluate_track(tr[6 + k], frame, t[k]) for k in range(3))
        local = mat4.mul(mat4.translation(t), mat4.euler(r), mat4.scaling(sc))
        w = mat4.mul(world[parents[i]], local) if parents[i] is not None else local
        world.append(w)
        skin.append(mat4.mul(w, inverse[i]))
    return skin


def uv_matrix(tc, track, frame):
    """A texture unit's coordinate matrix (2x3) at a frame: GF's (Maya's) scale, rotation about the middle and
    translation (convert._apply_uv_transform), with the motion's channels over the material's own values."""
    sx, sy = tc['scale']
    rot = tc['rotation']
    tx, ty = tc['translation']
    if track:
        sx = gfmotion.evaluate_track(track[0], frame, sx)
        sy = gfmotion.evaluate_track(track[1], frame, sy)
        rot = gfmotion.evaluate_track(track[2], frame, rot)
        tx = gfmotion.evaluate_track(track[3], frame, tx)
        ty = gfmotion.evaluate_track(track[4], frame, ty)
    c, s = math.cos(rot), math.sin(rot)
    return (sx * c, -sx * s, sx * (0.5 * s - 0.5 * c + 0.5 - tx),
            sy * s, sy * c, sy * (-0.5 * s - 0.5 * c + 0.5 - ty))


def bake_part(name, pack_bytes, motion_bytes, textures, warnings, length=None):
    secs = model_pack(pack_bytes)
    gf = gfmodel.read_gfmodel(pack_bytes[secs[0][0][1]:])
    ends = sorted([o for s in secs for _, o in s] + [len(pack_bytes)])
    shaders = {nm: shader_regs(pack_bytes[o:ends[ends.index(o) + 1]]) for nm, o in secs[4]}
    texs = {}
    for nm, o in secs[1]:
        t = gftexture.read_gftexture(pack_bytes[o:])
        if t:
            texs[t['name'].lower()] = t
    motion = gfmotion.read_gfmotion(motion_bytes) if motion_bytes else None
    frames = motion['frames'] if motion else 0
    n60 = length or frames * 2 + 1

    def at(f):   # the motion's frame for frame f of 60 a second: round again when it loops, else held at its end
        t = f / 2.0
        if frames and t > frames:
            t = t % frames if motion['loop'] else frames
        return t

    parents, inverse = skeleton(gf['skeleton'])
    skins = [posed(gf['skeleton'], parents, inverse, motion, at(f)) for f in range(n60)]

    mats = []
    for m in gf['materials']:
        regs = shaders.get(m['fsh']) or {}
        tev, buf = pica_to_tev(regs, list(m['constant_of']), True)
        warnings += ['%s %s: %s' % (name, m['name'], w) for w in tev.warnings]
        units = []
        for tc in m['tex_coords'][:3]:
            t = texs.get(tc['name'].lower())
            if not t:
                raise ValueError('%s: no texture %s' % (name, tc['name']))
            key = (tc['name'].lower(), WRAP.get(tc['wrap_u'], 0), WRAP.get(tc['wrap_v'], 0))
            if key not in textures:
                textures[key] = (t['width'], t['height'], gx_rgba8(t['width'], t['height'], t['rgba_flipped']))
            units.append((list(textures).index(key), tc))
        consts = (motion or {}).get('constants', {}).get(m['name'], {})
        uvs = (motion or {}).get('uv', {}).get(m['name'], {})
        konst_frames = []
        uv_frames = []
        for f in range(n60):
            row = []
            for ci in range(6):
                base = m['constants'][ci]
                ch = consts.get(ci) or consts.get(str(ci))
                vals = [gfmotion.evaluate_track(ch[k], at(f), base[k]) if ch else base[k] for k in range(4)]
                row.append(bytes(max(0, min(255, int(round(v * 255)))) for v in vals))
            konst_frames.append(b''.join(row))
            uv_frames.append([uv_matrix(tc, uvs.get(tc['unit']) or uvs.get(str(tc['unit'])), at(f)) for _, tc in units])
        mats.append(dict(m=m, tev=tev, buf=buf, units=units, konst=konst_frames, uv=uv_frames))

    batches = []
    for mesh in gf['meshes']:
        for sm in mesh['submeshes']:
            mi = next((i for i, x in enumerate(gf['materials']) if x['name'] == sm['name']), None)
            if mi is None:
                continue
            groups = {}
            for tri in sm['triangles']:
                w = sm['weights'][tri[0]]
                bone = max(w, key=lambda e: e[1])[0] if w else 0
                groups.setdefault(bone, []).append(tri)
            for bone, tris in sorted(groups.items()):
                verts = bytearray()
                for tri in tris:
                    for v in tri:
                        p = sm['positions'][v]
                        col = sm['colors'][v] if sm.get('has_color') and sm['colors'] else (1.0, 1.0, 1.0, 1.0)
                        uv = [sm['uv0'][v]]
                        uv.append(sm['uv1'][v] if sm.get('uv1') else sm['uv0'][v])
                        uv.append(sm['uv2'][v] if sm.get('uv2') else sm['uv0'][v])
                        verts += struct.pack('>3f', *(x * UNIT for x in p))
                        verts += bytes(max(0, min(255, int(round(c * 255)))) for c in col)
                        verts += struct.pack('>6f', *(c for t in uv for c in t))
                batches.append(dict(material=mi, bone=bone, count=len(tris) * 3, verts=bytes(verts),
                                    layer=gf['materials'][mi]['render_layer']))
    batches.sort(key=lambda b: b['layer'])

    # every bone's skinning matrix in GameCube units (the same turn, a tenth of the move)
    bone_frames = []
    for f in range(n60):
        for skin in skins[f]:
            bone_frames.append(struct.pack('>12f', *(skin[r][c] * (UNIT if c == 3 else 1.0) for r in range(3) for c in range(4))))
    return dict(name=name, frames=n60, nbones=len(parents), bones=b''.join(bone_frames), mats=mats, batches=batches)


BLEND = {0: 0, 1: 1, 2: 2, 3: 3, 6: 4, 7: 5, 8: 6, 9: 7}   # PICA blend factors -> GX (zero, one, colours, alphas)
ALPHA_FUNC = {0: 0, 1: 7, 2: 2, 3: 5, 4: 1, 5: 3, 6: 4, 7: 6}   # PICA -> GX compare
SWIZZLE = {'rgba': 0, 'rgbr': 1}


def write_material(mat):
    """A material, 0x100 bytes then its frames:
      +0x00 u8 blend (0 none, 1 blended), u8 src, u8 dst, u8 depth write, u8 alpha compare, u8 alpha ref, u8 cull,
            u8 layer, u8 stage count, u8 unit count, u8 konst count, u8 buffer kind (0 fixed, 1 a constant), u8 buffer
            constant, pad
      +0x10 u32 buffer colour, u8 konst constants[4], u32 frames offset (from the part), u32 frame size
      +0x20 units[3]: u16 texture, u16 pad
      +0x2C pad, +0x30 stages[12] of 16 bytes: u8 texmap (0xFF none), u8 swap, u8 kc, u8 ka, u8 colour a b c d,
            u8 colour op/bias/scale/out packed (op | bias << 1 | scale << 3 | out << 5), u8 alpha a b c d, u8 alpha
            op/bias/scale/out, 4 pad
    A frame: six RGBA constants (24 bytes), then each unit's 2x3 matrix (24 bytes)."""
    m, tev = mat['m'], mat['tev']
    if len(tev.stages) > 12:
        raise ValueError('%s: %d TEV stages' % (m['name'], len(tev.stages)))
    head = bytearray(0x100)
    blended = 1 if m['blend_enabled'] else 0
    struct.pack_into('>12B', head, 0, blended, BLEND.get(m['blend_src'], 4), BLEND.get(m['blend_dst'], 5),
                     1 if m['depth_write'] else 0, ALPHA_FUNC.get(m['alpha_func'], 7) if m['alpha_test'] else 7,
                     m['alpha_ref'] & 0xFF, 0, m['render_layer'] & 0xFF, len(tev.stages), len(mat['units']),
                     len(tev.konst), 1 if mat['buf'][0] == 'konst' else 0)
    head[12] = mat['buf'][1] if mat['buf'][0] == 'konst' else 0
    bc = mat['buf'][1] if mat['buf'][0] == 'static' else 0
    struct.pack_into('>I', head, 0x10, ((bc & 0xFF) << 24) | (((bc >> 8) & 0xFF) << 16) | (((bc >> 16) & 0xFF) << 8) | (bc >> 24))
    for i, k in enumerate(tev.konst):
        head[0x14 + i] = k
    for i, (tex, _) in enumerate(mat['units']):
        struct.pack_into('>H', head, 0x20 + 4 * i, tex)
    for i, (tex, swap, kc, ka, c, a) in enumerate(tev.stages):
        o = 0x30 + 16 * i
        head[o:o + 4] = bytes((tex, SWIZZLE[swap], kc, ka))
        head[o + 4:o + 8] = bytes(c[:4])
        head[o + 8] = c[4] | (c[5] << 1) | (c[6] << 3) | (c[7] << 5)
        head[o + 9:o + 13] = bytes(a[:4])
        head[o + 13] = a[4] | (a[5] << 1) | (a[6] << 3) | (a[7] << 5)
    frames = bytearray()
    for k, uv in zip(mat['konst'], mat['uv']):
        frames += k
        for mtx in uv:
            frames += struct.pack('>6f', *mtx)
    return head, bytes(frames), 24 + 24 * len(mat['units'])


def align(b, n=32):
    b += bytes(-len(b) % n)
    return b


def write_part(part, start, anchor, facing):
    """A part: +0x00 name[32], u16 frames, u16 bones, u16 materials, u16 batches, u16 start frame, u8 anchor, u8 facing,
    u32 bones offset (frames x bones x 3x4 floats), u32 materials offset (0x100 each), u32 batches offset (16 each:
    u16 material, u16 bone, u32 vertex count, u32 vertices offset, pad), all from the part's start. A vertex: position
    (3 floats), colour (RGBA8), three texture coordinates (6 floats)."""
    head = bytearray(0x50)
    nm = part['name'].encode()[:31]
    head[0:len(nm)] = nm
    struct.pack_into('>5H2B', head, 0x20, part['frames'], part['nbones'], len(part['mats']), len(part['batches']),
                     start, anchor, facing)
    body = bytearray(head)
    align(body)
    bones_off = len(body)
    body += part['bones']
    align(body)
    mats_off = len(body)
    mat_heads, mat_frames = [], []
    for mat in part['mats']:
        h, fr, size = write_material(mat)
        mat_heads.append((h, size))
        mat_frames.append(fr)
    body += bytes(0x100 * len(mat_heads))
    for i, ((h, size), fr) in enumerate(zip(mat_heads, mat_frames)):
        align(body)
        struct.pack_into('>II', h, 0x18, len(body), size)
        body[mats_off + 0x100 * i:mats_off + 0x100 * (i + 1)] = h
        body += fr
    align(body)
    batches_off = len(body)
    body += bytes(16 * len(part['batches']))
    for i, b in enumerate(part['batches']):
        align(body)
        struct.pack_into('>HHII', body, batches_off + 16 * i, b['material'], b['bone'], b['count'], len(body))
        body += b['verts']
    struct.pack_into('>3I', body, 0x30, bones_off, mats_off, batches_off)
    return bytes(align(body))


# ---- the battle menu's buttons ----
UI_LAYOUTS = (('/a/0/6/7', 8),)   # (archive, entry) of the battle menu's touch-screen layout in Ultra Sun and Ultra Moon
UI_ART = ('timg/BG_Logo_Mega.bflim', 'timg/Grpfont_Battle_Zenryoku.bflim')
UI_PICTURES = ('mega symbol', 'z symbol', 'pearl', 'gold')   # the file's pictures, in order
SYMBOL, SURFACE_W, SURFACE_H = 128, 128, 32
Z_EMBLEM = (14, 70, 118, 142)   # the Z-Power button's emblem in its picture (above its words)
# BFLIM formats -> PICA200 GFTexture formats (gftexture's)
FLIM_FORMAT = {0: gftexture.FMT_L8, 1: gftexture.FMT_A8, 2: gftexture.FMT_LA4, 3: gftexture.FMT_LA8, 4: gftexture.FMT_HILO8,
               5: gftexture.FMT_RGB565, 6: gftexture.FMT_RGB8, 7: gftexture.FMT_RGBA5551, 8: gftexture.FMT_RGBA4,
               9: gftexture.FMT_RGBA8, 10: gftexture.FMT_ETC1, 11: gftexture.FMT_ETC1A4, 12: gftexture.FMT_L4, 13: gftexture.FMT_A4}


def sarc_files(d):
    """{name: bytes} of the SARC inside an ALYT layout archive."""
    at = d.find(b'SARC')
    if d[:4] != b'ALYT' or at < 0:
        return {}
    head, _bom, _size, data = struct.unpack_from('<HHII', d, at + 4)
    sfat = at + head
    count = struct.unpack_from('<H', d, sfat + 6)[0]
    names = sfat + 12 + 16 * count + 8
    out = {}
    for i in range(count):
        _hash, attr, start, end = struct.unpack_from('<IIII', d, sfat + 12 + 16 * i)
        if attr & 0x01000000:
            o = names + (attr & 0xFFFF) * 4
            out[d[o:d.index(b'\0', o)].decode('ascii', 'replace')] = d[at + data + start:at + data + end]
    return out


def flim_rgba(b):
    """A BFLIM picture -> (width, height, RGBA rows top to bottom). Its texels are stored turned (the footer's swizzle
    4 or 8: as the 3DS's screens are, sideways), in a texture of powers of two."""
    f = len(b) - 0x28
    if b[f:f + 4] != b'FLIM':
        raise ValueError('not a BFLIM picture')
    w, h, _align, fmt, turn, size = struct.unpack_from('<HHHBBI', b, f + 0x14 + 8)
    pw, ph = 8, 8
    while pw < w:
        pw *= 2
    while ph < h:
        ph *= 2
    if turn in (4, 8):
        pw, ph = ph, pw
    raw = gftexture.decode_pica_texture(b[:size], pw, ph, FLIM_FORMAT[fmt])
    out = bytearray(w * h * 4)
    for y in range(h):
        for x in range(w):
            sx, sy = (y, x) if turn in (4, 8) else (x, y)   # (transposed back)
            o = (sy * pw + sx) * 4
            out[(y * w + x) * 4:(y * w + x) * 4 + 4] = raw[o:o + 4]
    return w, h, bytes(out)


def find_ui(rom):
    """The symbol's and the Z-Power button's BFLIM pictures, from the battle menu's layout archive (its usual place, else any ALYT that has
    them)."""
    places = [(p, e) for p, e in UI_LAYOUTS if p in rom.files]
    places += [(p, None) for p in sorted(rom.files) if p.startswith('/a/0/') and len(p) == 8]
    for path, entry in places:
        try:
            g = rom.garc(path)
        except Exception:
            continue
        for i in ([entry] if entry is not None else range(min(g.entry_cnt, 64))):
            try:
                d = g.get_entry(i)
            except Exception:
                continue
            if d[:4] != b'ALYT':
                continue
            files = sarc_files(d)
            if all(n in files for n in UI_ART):
                return [files[n] for n in UI_ART]
    raise ValueError("This ROM's battle menu has no Mega Evolution symbol")


def fill_holes(alpha, w, h):
    """The alpha with its holes filled: what can't be reached from the edge through clear texels is solid."""
    outside = bytearray(w * h)
    todo = [i for i in range(w * h) if (i % w in (0, w - 1) or i // w in (0, h - 1)) and alpha[i] < 128]
    for i in todo:
        outside[i] = 1
    while todo:
        i = todo.pop()
        x, y = i % w, i // w
        for j in ((i - 1) if x else -1, (i + 1) if x < w - 1 else -1, (i - w) if y else -1, (i + w) if y < h - 1 else -1):
            if j >= 0 and not outside[j] and alpha[j] < 128:
                outside[j] = 1
                todo.append(j)
    return [255 if not outside[i] else alpha[i] for i in range(w * h)]


def largest(alpha, w, h):
    """The alpha with only its largest solid piece (the emblem, not bits of the button's edge or words)."""
    seen = bytearray(w * h)
    best = []
    for start in range(w * h):
        if seen[start] or alpha[start] < 128:
            continue
        piece, todo = [], [start]
        seen[start] = 1
        while todo:
            i = todo.pop()
            piece.append(i)
            x, y = i % w, i // w
            for j in ((i - 1) if x else -1, (i + 1) if x < w - 1 else -1, (i - w) if y else -1, (i + w) if y < h - 1 else -1):
                if j >= 0 and not seen[j] and alpha[j] >= 128:
                    seen[j] = 1
                    todo.append(j)
        if len(piece) > len(best):
            best = piece
    out = [0] * (w * h)
    for i in best:
        out[i] = alpha[i]
    return out


def grow(alpha, w, h, by):
    """The alpha grown by `by` texels (a square max)."""
    a = list(alpha)
    for horizontal in (True, False):
        b = [0] * (w * h)
        for y in range(h):
            for x in range(w):
                lo, hi = (max(0, x - by), min(w - 1, x + by)) if horizontal else (max(0, y - by), min(h - 1, y + by))
                b[y * w + x] = max(a[y * w + k] if horizontal else a[k * w + x] for k in range(lo, hi + 1))
        a = b
    return a


def fit(rgba, w, h, size, margin):
    """rgba (w x h) scaled into a size-square picture, `margin` texels clear about it, its aspect kept (box filter)."""
    k = (size - 2 * margin) / max(w, h)
    ow, oh = max(1, int(w * k)), max(1, int(h * k))
    ox, oy = (size - ow) // 2, (size - oh) // 2
    out = bytearray(size * size * 4)
    for y in range(oh):
        for x in range(ow):
            x0, x1 = int(x / k), max(int(x / k) + 1, int((x + 1) / k))
            y0, y1 = int(y / k), max(int(y / k) + 1, int((y + 1) / k))
            acc = [0, 0, 0, 0]
            n = 0
            for sy in range(y0, min(y1, h)):
                for sx in range(x0, min(x1, w)):
                    o = (sy * w + sx) * 4
                    a = rgba[o + 3]
                    acc[0] += rgba[o] * a; acc[1] += rgba[o + 1] * a; acc[2] += rgba[o + 2] * a; acc[3] += a
                    n += 1
            if n and acc[3]:
                o = ((oy + y) * size + ox + x) * 4
                out[o:o + 4] = bytes((acc[0] // acc[3], acc[1] // acc[3], acc[2] // acc[3], acc[3] // n))
    return bytes(out)


def outlined(rgba, size, by, colour):
    """A dark outline `by` texels wide about what rgba (size square) shows, behind it."""
    alpha = [rgba[i * 4 + 3] for i in range(size * size)]
    ring = grow(alpha, size, size, by)
    out = bytearray(size * size * 4)
    for i in range(size * size):
        a, ra = rgba[i * 4 + 3], ring[i]
        r, g, b = rgba[i * 4:i * 4 + 3]
        t = a / 255.0
        out[i * 4:i * 4 + 4] = bytes((int(r * t + colour[0] * (1 - t)), int(g * t + colour[1] * (1 - t)),
                                      int(b * t + colour[2] * (1 - t)), max(a, ra)))
    return bytes(out)


def ui_pictures(rom_path):
    """UI_PICTURES: each (x, y, width, height of what's drawn, width, height, RGBA rows top to bottom)."""
    import colorsys
    with rom3ds.Rom3DS(rom_path) as rom:
        logo, zbutton = find_ui(rom)
    out = []
    # the Mega Evolution symbol as the 3DS's button draws it: a dark drop and its Key Stone in a white outline, the drop's
    # stripes and triangles in a rainbow (orange at the top to violet at the bottom). Drawn from the shape of the 3DS's
    # background logo (pastel, its stripes cut out of it, its edge soft), at twice its size so the edge comes out smooth
    w, h, rgba = flim_rgba(logo)
    k2 = 2
    W, H = w * k2, h * k2

    def alpha_at(x, y):   # (bilinear)
        x0, y0 = min(int(x), w - 1), min(int(y), h - 1)
        x1, y1 = min(x0 + 1, w - 1), min(y0 + 1, h - 1)
        fx, fy = x - x0, y - y0
        a = lambda xx, yy: rgba[(yy * w + xx) * 4 + 3]
        return (a(x0, y0) * (1 - fx) + a(x1, y0) * fx) * (1 - fy) + (a(x0, y1) * (1 - fx) + a(x1, y1) * fx) * fy
    body = [255 if alpha_at(max(0.0, (i % W + 0.5) / k2 - 0.5), max(0.0, (i // W + 0.5) / k2 - 0.5)) >= 150 else 0 for i in range(W * H)]
    filled = fill_holes(body, W, H)
    holes = [255 if filled[i] and not body[i] else 0 for i in range(W * H)]
    rows = [any(filled[y * W:(y + 1) * W]) for y in range(H)]
    solid = [y for y in range(H) if rows[y]]
    top = solid[0]
    gap = next((y for y in range(top + 20, solid[-1]) if not rows[y]), H)   # (the row between the drop and the stone)
    holed = [y for y in range(gap) if any(holes[y * W:(y + 1) * W])]
    hy0, hy1 = (holed[0], holed[-1]) if holed else (0, 1)
    ring = grow(filled, W, H, 5)
    big = bytearray(W * H * 4)
    for y in range(H):
        t = min(1.0, max(0.0, (y - hy0) / max(1, hy1 - hy0)))
        rr, gg, bb = colorsys.hsv_to_rgb(0.09 + 0.66 * t, 0.85, 1.0)
        stripe = (int(rr * 255), int(gg * 255), int(bb * 255)) if y < gap else (255, 255, 255)
        for x in range(W):
            i = y * W + x
            if holes[i]:
                c = stripe
            elif filled[i]:
                c = (30, 32, 38)
            elif ring[i]:
                c = (255, 255, 255)
            else:
                continue
            big[i * 4:i * 4 + 4] = bytes(c) + b'\xff'
    xs = [i % W for i in range(W * H) if big[i * 4 + 3]]
    ys = [i // W for i in range(W * H) if big[i * 4 + 3]]
    x0, x1, y0, y1 = min(xs), max(xs) + 1, min(ys), max(ys) + 1
    crop = b''.join(bytes(big[(y * W + x0) * 4:(y * W + x1) * 4]) for y in range(y0, y1))
    out.append((0, 0, SYMBOL, SYMBOL, SYMBOL, SYMBOL, fit(crop, x1 - x0, y1 - y0, SYMBOL, 4)))
    # the Z-Power emblem: cut from the button's gold (its cream faces and dark lines kept, its holes filled)
    w, h, rgba = flim_rgba(zbutton)
    zx0, zy0, zx1, zy1 = Z_EMBLEM
    cw, ch = zx1 - zx0, zy1 - zy0
    cut = bytearray()
    alpha = []
    for y in range(zy0, zy1):
        for x in range(zx0, zx1):
            r, g, b, _a = rgba[(y * w + x) * 4:(y * w + x) * 4 + 4]
            alpha.append(255 if (b > 150 or (r + g + b) / 3 < 95) else 0)
            cut += bytes((r, g, b, 0))
    alpha = fill_holes(largest(alpha, cw, ch), cw, ch)
    for i in range(cw * ch):
        cut[i * 4 + 3] = alpha[i]
    pic = outlined(fit(bytes(cut), cw, ch, SYMBOL, 8), SYMBOL, 3, (70, 44, 10))
    out.append((0, 0, SYMBOL, SYMBOL, SYMBOL, SYMBOL, pic))
    # the surfaces: the Mega Evolution button's pearl (soft rainbow bands over silver-white, lighter at the top), and
    # the Z-Power button's gold
    pearl, gold = bytearray(SURFACE_W * SURFACE_H * 4), bytearray(SURFACE_W * SURFACE_H * 4)
    for y in range(SURFACE_H):
        top = 1.0 - 0.25 * y / (SURFACE_H - 1)
        for x in range(SURFACE_W):
            hue = ((x * 0.9 + y * 1.6) / 70.0) % 1.0
            r, g, b = colorsys.hsv_to_rgb(hue, 0.42, 1.0)
            k = 0.70 + 0.30 * top
            o = (y * SURFACE_W + x) * 4
            pearl[o:o + 4] = bytes(int(min(255, (c * 0.55 + 0.45) * 255 * k)) for c in (r, g, b)) + b'\xff'
            shine = 0.18 * max(0.0, 1.0 - abs(((x + y * 2) % 96) - 48) / 14.0)   # (a band of light across it)
            gold[o:o + 4] = bytes(int(min(255, c * (0.80 + 0.30 * top) + 255 * shine)) for c in (236, 178, 40)) + b'\xff'
    out.append((0, 0, SURFACE_W, SURFACE_H, SURFACE_W, SURFACE_H, bytes(pearl)))
    out.append((0, 0, SURFACE_W, SURFACE_H, SURFACE_W, SURFACE_H, bytes(gold)))
    return out


def make(rom_path):
    """The file: header 'MGFX', version, part count, parts offset, texture count, textures offset, effect count, effects
    offset; each effect 16 bytes (u16 first part, u16 parts, u16 frame the model changes on, u16 last frame, u16 frame the
    Pokemon is hidden from (the ball or the jewel covers it), u16 frame its new form shows from (it breaks)); then the
    parts (write_part) and the textures."""
    with rom3ds.Rom3DS(rom_path) as rom:
        found = find_parts(rom)
    textures, warnings, blobs, sets = {}, [], [], []
    for effect, parts in zip(SETS, found):
        baked = []
        for name, start, anchor, facing, length in effect['parts']:
            part = bake_part(name, parts[name][0], parts[name][1], textures, warnings, length)
            baked.append((start, part, anchor, facing))
        baked.sort(key=lambda b: b[0])
        sets.append((len(blobs), len(baked), effect['swap'], max(start + part['frames'] for start, part, _, _ in baked),
                     effect['cover'], effect['reveal']))
        blobs += [write_part(part, start, anchor, facing) for start, part, anchor, facing in baked]
    out = bytearray(0x40)
    sets_off = len(out)
    out += bytes(16 * len(sets))
    align(out)
    parts_off = len(out)
    out += bytes(4 * len(blobs))
    align(out)
    tex_off = len(out)
    out += bytes(16 * len(textures))
    align(out)
    for i, (first, count, swap, end, cover, reveal) in enumerate(sets):
        struct.pack_into('>6H', out, sets_off + 16 * i, first, count, swap, end, cover, reveal)
    for i, blob in enumerate(blobs):
        struct.pack_into('>I', out, parts_off + 4 * i, len(out))
        out += blob
        align(out)
    for i, ((_, ws, wt), (w, h, data)) in enumerate(textures.items()):
        align(out)
        struct.pack_into('>HHIBBHI', out, tex_off + 16 * i, w, h, 6, ws, wt, 0, len(out))
        out += data
    pictures = ui_pictures(rom_path)
    align(out)
    ui_off = len(out)
    out += bytes(16 * len(pictures))
    for i, (x, y, w, h, tw, th, rgba) in enumerate(pictures):
        align(out)
        struct.pack_into('>6HI', out, ui_off + 16 * i, tw, th, x, y, w, h, len(out))
        out += gx_rgba8(tw, th, rgba)
    struct.pack_into('>4s9I', out, 0, b'MGFX', VERSION, len(blobs), parts_off, len(textures), tex_off, len(sets), sets_off,
                     len(pictures), ui_off)
    return bytes(align(out)), warnings


FILE = 'mega-evolution.bin'   # in the launcher's 3DS models folder (make_models.py), which names it to the game


def made(path):
    """Whether path is this version's effect already."""
    try:
        with open(path, 'rb') as f:
            head = f.read(8)
    except OSError:
        return False
    return len(head) == 8 and head[:4] == b'MGFX' and struct.unpack('>I', head[4:])[0] == VERSION


def write(rom_path, out):
    blob, warnings = make(rom_path)
    with open(out + '.part', 'wb') as f:
        f.write(blob)
    os.replace(out + '.part', out)
    return len(blob), warnings


def main():
    size, warnings = write(sys.argv[1], sys.argv[2])
    for w in warnings:
        print('megafx: ' + w, file=sys.stderr)
    print('Mega Evolution effect: %d bytes' % size)


if __name__ == '__main__':
    main()
