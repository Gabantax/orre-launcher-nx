"""A 3DS Gen 7 Pokémon GFModel + GFTexture + GFMotion, as a Colosseum .pkx, without Blender.

Reads the parsed GFModel, GFTexture packs (normal & shiny), and Battle GFMotion bank from a
decrypted 3DS Pokémon ROM (Ultra Sun / Ultra Moon / Sun / Moon), turns them into the IR of
StarsMmd's Blender-Addon-Gamecube-Models (GPL-3.0), and writes the .pkx via that add-on's
compose, serialize and package phases.

Coordinate & unit conventions:
  - 3DS GFModel is right-handed, +X left, +Y up, +Z forward, in centimetres.
  - GameCube IR is right-handed, +X left, +Y up, +Z forward, in metres (compose_scene scales x10
    to GameCube decimetres). So UNIT = 0.01 matches Battle Revolution and Colosseum 1:1.
  - 3DS meshes are stored in world/bind space; each bone's rest transform is its local TRS
    (scale -> Euler XYZ -> translate), chained from root to leaf.
  - 3DS GFMotion animations run at 30 fps (matching HSD's 30 fps) with Axis-Angle or Euler XYZ
    rotations and per-mesh visibility bitmasks.
"""
import bisect
import collections
import copy
import math
import os
import re
import struct
import sys

import colour
import mat4

ADDON = os.environ.get('GAMECUBE_ADDON') or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'addon')
if ADDON not in sys.path:
    sys.path.insert(0, ADDON)
STUBS = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'stubs')
if STUBS not in sys.path:
    sys.path.insert(0, STUBS)
import sitecustomize  # noqa: E402,F401

from shared.IR.scene import IRScene                                                       # noqa: E402
from shared.IR.skeleton import IRModel, IRBone                                            # noqa: E402
from shared.IR.geometry import IRMesh, IRUVLayer, IRColorLayer, IRBoneWeights             # noqa: E402
from shared.IR.material import IRMaterial, IRTextureLayer, IRImage, FragmentBlending      # noqa: E402
from shared.IR.animation import IRKeyframe, IRBoneTrack, IRBoneAnimationSet, IRMaterialTrack, IRTextureUVTrack  # noqa: E402
from shared.IR.enums import (SkinType, ScaleInheritance, Interpolation, CoordType, WrapMode, LayerBlendMode,  # noqa: E402
                             LightmapChannel, ColorSource, LightingModel, OutputBlendEffect, BlendFactor)
from shared.IR.material import GXTextureFormat                                           # noqa: E402
from shared.Constants.hsd import (RENDER_NO_ZUPDATE, JOBJ_XLU, JOBJ_TEXEDGE,               # noqa: E402
                                  JOBJ_ROOT_XLU, JOBJ_ROOT_TEXEDGE, JOBJ_BILLBOARD)
from shared.helpers.pkx_header import PKXHeader, AnimMetadataEntry, SubAnim, BODY_MAP_KEYS  # noqa: E402
from shared.helpers.logger import StubLogger                                              # noqa: E402
from exporter.phases.plan.helpers.scene import refine_bone_flags                          # noqa: E402
from exporter.phases.compose.compose import compose_scene                                 # noqa: E402
import exporter.phases.compose.compose as compose_phase                                   # noqa: E402
import exporter.phases.compose.helpers.materials as compose_materials                     # noqa: E402
import exporter.phases.compose.helpers.meshes as compose_meshes                           # noqa: E402
from exporter.phases.serialize.serialize import serialize                                 # noqa: E402
from exporter.phases.package.package import package_output                                # noqa: E402

import boundbox                                                                           # noqa: E402
import fast_addon                                                                         # noqa: E402
import portrait                                                                           # noqa: E402
import textures                                                                           # noqa: E402
import shared.texture_encoder                                                             # noqa: E402
import gfmodel                                                                            # noqa: E402
import gfmotion                                                                           # noqa: E402
import tev                                                                               # noqa: E402
import gftexture                                                                          # noqa: E402

boundbox.install(compose_phase)
textures.install(shared.texture_encoder)
fast_addon.install()


def _render_mode(ir_mat, build=compose_materials._build_render_mode):
    """Set RENDER_NO_ZUPDATE on translucent materials whose 3DS shader disables depth writes (e.g. Reuniclus's jelly,
    Avalugg's ice visor, Chandelure's flames, Zygarde's glow). HSD panics if RENDER_NO_ZUPDATE is set without
    RENDER_XLU, so only set it on translucent materials."""
    mode = build(ir_mat)
    if ir_mat.is_translucent and getattr(ir_mat, 'no_depth_update', False):
        mode |= RENDER_NO_ZUPDATE
    return mode


compose_materials._build_render_mode = _render_mode


def _pixel_engine(fragment_blending, build=compose_materials._build_pixel_engine):
    """Ensure PE flags enable colour update + depth test + depth update on alpha-tested cutouts, and disable depth
    update on translucent materials with depth_write=False. A material whose depth test always passes (ALWAYS, 7:
    _through_material) neither tests nor writes depth: drawn over what is in front of it, as the 3DS draws a part
    seen through another."""
    pe = build(fragment_blending)
    if pe is not None:
        if fragment_blending.depth_compare == 7:
            pe.flags = 0x01
        elif getattr(fragment_blending, 'no_depth_update', False):
            pe.flags = 0x01 | 0x10
        else:
            pe.flags = 0x01 | 0x10 | 0x20
    return pe


compose_materials._build_pixel_engine = _pixel_engine


def _xlu_flags(bones, meshes):
    """Split translucent bones between JOBJ_TEXEDGE (depth-writing cutouts / hideable parts) and JOBJ_XLU
    (RENDER_XLU | RENDER_NO_ZUPDATE parts). GameCube HSD puts RENDER_XLU|RENDER_NO_ZUPDATE DObjs in the XLU pass
    (drawn last, after all opaque and cutout meshes), so joints owning them must carry JOBJ_XLU / JOBJ_ROOT_XLU."""
    texedge, xlu = set(), set()
    for m in meshes:
        bi = m.parent_bone_index
        mat = m.material
        if bi >= len(bones) or mat is None or not getattr(mat, 'is_translucent', False):
            continue
        if getattr(mat, 'no_depth_update', False):
            xlu.add(bi)
        else:
            texedge.add(bi)
    texedge_anc, xlu_anc = set(texedge), set(xlu)
    for i in range(len(bones) - 1, -1, -1):
        pi = bones[i].parent_index
        if pi is not None:
            if i in texedge_anc:
                texedge_anc.add(pi)
            if i in xlu_anc:
                xlu_anc.add(pi)
    clear = JOBJ_TEXEDGE | JOBJ_XLU | JOBJ_ROOT_TEXEDGE | JOBJ_ROOT_XLU
    for i, bone in enumerate(bones):
        flags = bone.flags & ~clear
        if i in texedge:
            flags |= JOBJ_TEXEDGE
        if i in xlu:
            flags |= JOBJ_XLU
        if i in texedge_anc:
            flags |= JOBJ_ROOT_TEXEDGE
        if i in xlu_anc:
            flags |= JOBJ_ROOT_XLU
        bone.flags = flags


def _display_list(faces, vertices, vertex_descs, vertex_buffers, *rest, encode=compose_meshes._encode_display_list, **named):
    """Write each point's attributes in the GameCube's order (position, normal, colours, then texture coordinates),
    as it reads them. Compose writes them in the order it made them, colours after texture coordinates, so a mesh
    with both (a flame's core: _stencil_fires) had its colours read from its texture coordinates' indices, and
    showed every colour of the rainbow. The game sets each attribute up on its own, so the mesh's attribute list
    can stay as it is (the envelope splitter reads it beside its own buffers for every part)."""
    order = sorted(range(len(vertex_descs)), key=lambda i: vertex_descs[i].attribute)
    return encode(faces, vertices, [vertex_descs[i] for i in order], [vertex_buffers[i] for i in order], *rest, **named)


compose_meshes._encode_display_list = _display_list

UNIT = 0.01  # 3DS centimetres -> IR metres (compose_scene scales x10 to GameCube decimetres)
FPS = 30
TOLERANCE = {'location': 0.0005, 'rotation': 0.003, 'scale': 0.003}

# 3DS bone name priority list for Colosseum's 16-entry body map
BODY_MAP_PRIORITY = {
    'origin': ['origin', 'root'],
    'mouth': ['jaw', 'mouth', 'head', 'neck', 'spine3', 'spine2', 'spine1', 'waist', 'origin'],
    'chest': ['spine2', 'spine1', 'chest', 'spine', 'waist', 'hips', 'origin'],
    'tail': ['tail10', 'tail9', 'tail8', 'tail7', 'tail6', 'tail5', 'tail4', 'tail3', 'tail2', 'tail1', 'tail', 'waist', 'origin'],
    'eye_left': ['leye', 'l_eye', 'eye_l', 'head', 'origin'],
    'eye_right': ['reye', 'r_eye', 'eye_r', 'head', 'origin'],
    'hand_left': ['lhand', 'l_hand', 'lforearm', 'larm', 'l_arm', 'lwing', 'lfoot', 'lleg', 'origin'],
    'hand_right': ['rhand', 'r_hand', 'rforearm', 'rarm', 'r_arm', 'rwing', 'rfoot', 'rleg', 'origin'],
    'additional_1': ['origin'],
    'additional_2': ['origin'],
    'additional_3': ['origin'],
    'additional_4': ['origin'],
    'foot_left': ['lfoot', 'l_foot', 'ltoe', 'lleg', 'l_leg', 'lthigh', 'lhand', 'larm', 'origin'],
    'foot_right': ['rfoot', 'r_foot', 'rtoe', 'rleg', 'r_leg', 'rthigh', 'rhand', 'rarm', 'origin'],
    'center': ['waist', 'hips', 'pelvis', 'spine1', 'spine', 'origin'],
    'additional_5': ['origin'],
}

# Battle motion indices inside /a/0/9/4 slot +4 (PC[32])
IDLE_SLOTS = [0, 1]
PHYSICAL_SLOTS = [8, 9, 10, 11, 12, 0]
SPECIAL_SLOTS = [12, 13, 14, 15, 8, 0]
DAMAGE_SLOTS = [16, 17, 0]
FAINT_SLOTS = [17, 16, 0]

# The 3DS hit reaction (motion 16) is a flinch of about 20 frames: recoil, then straight back. Colosseum starts a
# Pokémon's hit animation as the move's hit lands, under the move's flash and dust, and goes back to the idle when it
# ends, so the flinch was over before anything could be seen of it ("no animation when hit"). The game's own hit
# animations recoil, linger hurt and then recover, over 84 frames or more for three Pokémon in four (102 the median),
# and never stand still while they linger: their joints turn about twice as much each frame as in the Pokémon's idle.
# So the converter draws the flinch out to HIT_FRAMES frames (_hit_timeline): it recoils at its own speed, lingers
# near its strongest pose, rocking out of it and back as it creeps on, and recovers through the rest of the flinch at
# HIT_RECOVER_SPEED, which it speeds up to smoothly over HIT_RAMP frames as the rocking ends. The rocking is measured
# in how far the joints turn, not in frames of the flinch, so it moves as much where the flinch itself pauses: about
# HIT_ROCK of what the recovery turns them each frame. Battles keep the pace they had with the hurt pose held still.
HIT_MOTION = 16
HIT_FRAMES = 84
HIT_LINGER = 1.5           # frames of the flinch past its strongest pose that it creeps through as it lingers
HIT_RECOVER_SPEED = 0.5    # of the flinch's own speed
HIT_RAMP = 12              # frames the speed takes to rise from the linger's to the recovery's
HIT_ROCK = 0.5             # how much the joints turn each frame as it rocks, of how much as it recovers
HIT_ROCK_PERIOD = 20.0     # frames: out of the strongest pose and back
HIT_ROCK_FADE = 90.0       # frames: how quickly the rocking dies away
HIT_ROCK_FLOOR = 0.25      # the least a frame of the flinch counts for in the rocking's distances, of its average

# A Pokémon its 3DS idle motion sinks into the floor: Ferroseed is made balancing on its bottom spike (its bind pose's
# lowest point is on the floor), but every one of its motions holds its body 18 cm lower, so its spike and the bottom of
# its body went under the battle field's floor, the spike and body cut off flat there. The 3DS's own box around its idle
# (the model's data, /a/0/9/4 file 8) says how far: 17.3 cm of its 58.7. Where the bind pose stands on the floor
# (FLOOR_SLACK) and the idle's box goes below it by more than FLOOR_SUNK of its height, the whole model (the bones on its
# root, its vertices and those bones' keys) is raised so its idle's lowest point is on the floor. A part only hanging
# below (Marill's tail ball, Ferrothorn's spikes, Hoopa Unbound's ring: they are under the floor in the bind pose too) or
# one only dipping under it as it moves (Manaphy, 8%) stays as the 3DS has it; only Ferroseed is that far under.
FLOOR_SLACK = 1.0    # cm: the bind pose's lowest point at least this far down still stands on the floor
FLOOR_SUNK = 0.1     # of the idle's height


# A faint's times (the faint slot's, and the faint half of the damage-then-faint slot's): both games cut to the fainting
# Pokémon under a black screen that fades in over 40 frames (a screen filter in the faint's sequence), and the faint
# motion plays from the cut. The faint's effect (the Pokémon darkening, the lightning, then the sparkles it vanishes in)
# starts from the faint's times, measured in each game's battle with 3DS Timburr at several times:
#   - Colosseum: at the cut plus its end minus 99 frames (the disc's Machop, end 268, the same); its hit doesn't move it;
#   - XD: at the cut plus its hit minus 76 frames (the disc's Pokémon of test battle 219 the same); its end doesn't.
# The disc's Pokémon end their faints at 132 frames or later in Colosseum, and have their hit at 76 or later in XD (the
# median 180), so the effect comes once the screen is back, or nearly. The 3DS faint motions are 40 to 160 frames long,
# with the hit at 0.45 of them, so the effect began under the black screen, or before the cut, which then blacked out
# the screen in the middle of it ("the screen flashes black when a 3DS Pokémon is KO'd"). So a faint's hit and end are
# at least FAINT_HIT and FAINT_END: in both games the effect starts FAINT_EFFECT frames after the cut, just after the
# fade, and a Pokémon whose motion is over by then lies in its last pose until the effect takes it (the games hold a
# faint motion's last frame).
FAINT_SLOT, DAMAGE_FAINT_SLOT = 10, 9
FAINT_EFFECT = 52                       # frames after the cut (the fade takes 40)
FAINT_HIT = (FAINT_EFFECT + 76) / 60.0  # seconds (the header's timings are seconds; Colosseum's pkx keeps frames at 60)
FAINT_END = (FAINT_EFFECT + 99) / 60.0

# The 3DS games' face tables, battle motions 19, 20 and 21 (both eyes, then each eye alone): 80 frames that walk the eye
# sheet's eight expressions, ten frames each, with no joints. The games sample them to set a face, and blink with them
# from code, so no idle animation has a blink in it. HALF_SHUT and SHUT are the frames of the half-closed and closed eyes.
FACE_TABLES = (19, 20, 21)
MOUTH_TABLE = 22   # (the mouth's, the same way)
HALF_SHUT, SHUT = 15, 25
# Colosseum's three eye animations (pkx header 0x18 falling asleep, 0x1C waking, 0x20 a blink when idle), which XD plays
# as its part animations too: (frame, face table frame, or None for the eyes as they rest). Falling asleep ends shut, as
# the game leaves an eye animation's last frame on until the body's next animation.
EYE_ACTIONS = (
    ((0, HALF_SHUT), (2, SHUT), (3, SHUT)),
    ((0, SHUT), (2, HALF_SHUT), (4, None), (5, None)),
    ((0, HALF_SHUT), (1, SHUT), (3, HALF_SHUT), (4, None), (5, None)),
)

# Colosseum's 17 animation slots: (anim_type, [candidate index lists])
SLOTS = [
    (2, [IDLE_SLOTS]),
    (4, [SPECIAL_SLOTS]),
    (4, [PHYSICAL_SLOTS]),
    (4, [PHYSICAL_SLOTS]),
    (4, [PHYSICAL_SLOTS]),
    (4, [PHYSICAL_SLOTS]),
    (4, [SPECIAL_SLOTS]),
    (4, [PHYSICAL_SLOTS]),
    (3, [DAMAGE_SLOTS]),
    (5, [DAMAGE_SLOTS, FAINT_SLOTS]),
    (3, [FAINT_SLOTS]),
    (2, None),
    (4, [SPECIAL_SLOTS]),
    (4, [SPECIAL_SLOTS]),
    (4, None),
    (4, [PHYSICAL_SLOTS]),
    (2, None),
]

# PICA200 wrap modes: 0=ClampToEdge, 1=ClampToBorder, 2=Repeat, 3=MirroredRepeat
PICA_WRAP = {
    0: WrapMode.CLAMP,
    1: WrapMode.CLAMP,
    2: WrapMode.REPEAT,
    3: WrapMode.MIRROR,
}

# PICA200 non-albedo texture suffixes to skip if accidentally listed first
SKIP_TEX_SUFFIXES = ('nor.tga', 'mask.tga', 'lta.tga', 'hta.tga', 'linertable.tga')


def take_apart(m, near=None):
    """Decompose 4x4 matrix into (translate, euler_xyz, scale), staying continuous with `near`."""
    t = [m[0][3], m[1][3], m[2][3]]
    s = mat4.column_lengths(m)
    r = [[m[i][j] / (s[j] if s[j] > 1e-12 else 1.0) for j in range(3)] for i in range(3)]
    if mat4.det3(r) < 0:
        s[0] = -s[0]
        for i in range(3):
            r[i][0] = -r[i][0]
    sy = -r[2][0]
    if abs(sy) < 0.999999:
        a = (math.atan2(r[2][1], r[2][2]), math.asin(max(-1.0, min(1.0, sy))), math.atan2(r[1][0], r[0][0]))
        b = (a[0] + math.pi, math.pi - a[1], a[2] + math.pi)
        choices = [a, b]
    else:
        choices = [(math.atan2(-r[1][2], r[1][1]), math.copysign(math.pi / 2, sy), 0.0)]
    if near is None:
        e = choices[0]
    else:
        def closest(angles):
            return tuple(x + 2 * math.pi * round((p - x) / (2 * math.pi)) for x, p in zip(angles, near))
        choices = [closest(c) for c in choices]
        e = min(choices, key=lambda c: sum((x - p) ** 2 for x, p in zip(c, near)))
    return t, e, s


def as_list(m):
    return [[float(x) for x in row] for row in m]


def trs_matrix(t, r, s, unit=1.0):
    return mat4.mul(mat4.translation([t[0] * unit, t[1] * unit, t[2] * unit]), mat4.euler(r), mat4.scaling(s))


def _compensates_scale(bone):
    """A 3DS bone with flag 1 compensates its parent's scale (Maya's segment scale compensate, on every joint the
    games animate): it isn't scaled with its parent, though where it sits still is. The games squash a Pokémon's
    body by scaling its spine (the Pikachu in caps: 0.8 on each spine bone); passed on, that flattened the head and
    the cap on it to two-thirds of their height."""
    return bool(bone.get('flags', 0) & 1)


def _own_scale(gf_skel, orig, motion_bones, frame):
    """A bone's own scale at a frame of a motion (its rest scale where the motion leaves it)."""
    b = gf_skel[orig]
    mb = motion_bones.get(b['name']) if motion_bones else None
    if not mb:
        return tuple(b['scale'])
    return tuple(gfmotion.evaluate_track(mb['tracks'][k], frame, b['scale'][k]) for k in range(3))


def _uncompensated(scale, parent_scale):
    """The scale a bone that compensates its parent's (`parent_scale`, the parent's own) is given in the game, whose
    joints pass their scale on to their children: its own over its parent's, so it ends up the size the 3DS draws."""
    return tuple(s / p if abs(p) > 1e-4 else s for s, p in zip(scale, parent_scale))


def thin(values, tolerance):
    """Keep only keyframes needed so linear interpolation stays within `tolerance`."""
    n = len(values)
    if n <= 2:
        return list(range(n))
    keep = [0]
    start = 0
    while start < n - 1:
        end = start + 1
        v_start = values[start]
        while end + 1 < n:
            nxt = end + 1
            slope = (values[nxt] - v_start) / (nxt - start)
            ok = True
            for i in range(start + 1, nxt):
                diff = v_start + slope * (i - start) - values[i]
                if diff > tolerance or diff < -tolerance:
                    ok = False
                    break
            if not ok:
                break
            end = nxt
        keep.append(end)
        start = end
    return keep


def channel_keys(values, tolerance, rest, needed=False):
    if max(values) - min(values) <= tolerance:
        if abs(values[0] - rest) <= tolerance and not needed:
            return []
        return [
            IRKeyframe(frame=0.0, value=float(values[0]), interpolation=Interpolation.LINEAR),
            IRKeyframe(frame=float(len(values) - 1), value=float(values[0]), interpolation=Interpolation.LINEAR),
        ]
    return [IRKeyframe(frame=float(f), value=float(values[f]), interpolation=Interpolation.LINEAR) for f in thin(values, tolerance)]


def pick_bone(names, candidates):
    lower = {n.lower(): n for n in names}
    for c in candidates:
        if c in lower:
            return lower[c]
    # Substring fallback (e.g. 'TailA1' matches 'tail', 'L_Hand' matches 'lhand')
    for c in candidates:
        for lo, orig in lower.items():
            if c in lo:
                return orig
    return None


def limit_weights(weights, bone_names, most=4, step=0.1):
    w = sorted(((bone_names[b], x) for b, x in weights if x > 0 and 0 <= b < len(bone_names)), key=lambda p: -p[1])[:most]
    if not w:
        return [(bone_names[0], 1.0)]
    total = sum(x for _, x in w) or 1.0
    q = [(n, round(x / total / step) * step) for n, x in w]
    q = [(n, x) for n, x in q if x > 0] or [(w[0][0], 1.0)]
    q[0] = (q[0][0], q[0][1] + 1.0 - sum(x for _, x in q))
    merged = {}
    for n, x in q:
        merged[n] = merged.get(n, 0.0) + x
    return [(n, round(x, 6)) for n, x in merged.items()]


class _LazyTexDict(dict):
    """Lazily decodes GFTexture blobs on first lookup so unused normal/mask/LUT maps are never decoded."""

    def __init__(self, tex_blobs):
        super().__init__()
        self._blobs = {}
        for blob in tex_blobs:
            hdr = gftexture.read_gftexture_header(blob)
            if hdr:
                self._blobs[hdr['name'].lower()] = blob

    def __contains__(self, key):
        return key in self._blobs or super().__contains__(key)

    def __getitem__(self, key):
        if super().__contains__(key):
            return super().__getitem__(key)
        blob = self._blobs.get(key)
        if blob is None:
            raise KeyError(key)
        tex = gftexture.read_gftexture(blob)
        if tex is None:
            raise KeyError(key)
        super().__setitem__(key, tex)
        return tex

    def get(self, key, default=None):
        if super().__contains__(key):
            return super().__getitem__(key)
        blob = self._blobs.get(key)
        if blob is None:
            return default
        tex = gftexture.read_gftexture(blob)
        if tex is None:
            return default
        super().__setitem__(key, tex)
        return tex

    def keys(self):
        return self._blobs.keys()

    def __iter__(self):
        return iter(self._blobs)

    def __len__(self):
        return len(self._blobs)


def _decode_texture_pack(tex_blobs):
    """Index all GFTexture blobs in a pack lazily -> dict-like(name_lower -> decoded_tex)."""
    return _LazyTexDict(tex_blobs)


ALPHA_KIND = {}


def _make_ir_image(tex, image_id, max_size):
    """Build an IRImage (bottom-up RGBA, resized to <= max_size) and classify its alpha."""
    w, h = tex['width'], tex['height']
    # IRImage expects bottom-to-top rows (OpenGL/Blender convention)
    px = tex['rgba_flipped']
    alpha = px[3::4]
    see_through = sum(1 for a in alpha if a < 240)
    kind = 'opaque' if not see_through else 'blend' if sum(1 for a in alpha if 16 <= a < 240) > len(alpha) // 100 else 'cut'
    ALPHA_KIND[(tex['name'], image_id)] = kind
    while max(w, h) > max_size and w >= 8 and h >= 8:
        px, w, h = textures.shrink(px, w, h), w // 2, h // 2
    px = colour.vivid(px)
    grey = (px[0::4] == px[1::4] == px[2::4])
    alpha_now = px[3::4]
    fmt = GXTextureFormat.AUTO
    if grey and alpha_now.count(255) != len(alpha_now) and alpha_now != px[0::4]:
        fmt = GXTextureFormat.IA8
    elif kind == 'blend' and not grey:
        fmt = GXTextureFormat.RGB5A3
    return IRImage(name=tex['name'], width=w, height=h, pixels=px, image_id=image_id, palette_id=0, gx_format_override=fmt)


def _pick_diffuse_texcoord(gf_mat, tex_dict):
    """Pick the primary albedo texture coordinate unit on a GFMaterial."""
    if not gf_mat or not gf_mat.get('tex_coords'):
        return None, None
    # Prefer the first unit whose texture exists in tex_dict and isn't a normal/mask/LUT map
    for tc in gf_mat['tex_coords']:
        nm = tc['name'].lower()
        if nm in tex_dict and not any(nm.endswith(suf) for suf in SKIP_TEX_SUFFIXES):
            return tc, tex_dict[nm]
    for tc in gf_mat['tex_coords']:
        nm = tc['name'].lower()
        if nm in tex_dict:
            return tc, tex_dict[nm]
    return gf_mat['tex_coords'][0], None


def _iris_mask(gf_mat, tex_dict):
    """(texture coordinate, texture) of the mask an iris is seen through, or None. A 3DS iris is its own mesh over
    the eye, drawn see-through (render layer 1) and multiplied by the alpha of its material's third texture: the
    eye's ...EyeNor.tga, whose alpha is where the eye is open, read as the eye's own material reads it. Without it,
    an iris was drawn over the eyelid (Zorua's red lid, Tepig's orange one)."""
    if not gf_mat or 'iris' not in gf_mat.get('shader', '').lower() or not gf_mat.get('blend_enabled'):
        return None
    units = gf_mat.get('tex_coords') or []
    if len(units) < 3:
        return None
    tex = tex_dict.get(units[2]['name'].lower())
    if not tex or all(a == 255 for a in tex['rgba_flipped'][3::4]):
        return None
    return units[2], tex


def _iris_hole(gf_mat, tex_dict):
    """(texture coordinate, texture) of an iris's second texture, whose alpha the iris is also multiplied by, or None.
    Its alpha is a hole where the pupil is (Pancham's: an oval), through which the dark eye under the iris shows: drawn
    without it, the iris covered the pupil, and Pancham's eyes were blank white. Only where it reads the iris's own
    coordinates (every 3DS iris that has one does), so the colour's coordinates serve both."""
    if not gf_mat or 'iris' not in gf_mat.get('shader', '').lower() or not gf_mat.get('blend_enabled'):
        return None
    units = gf_mat.get('tex_coords') or []
    if len(units) < 2 or units[1]['name'].lower().startswith('dummytex'):
        return None
    if any(units[0].get(k) != units[1].get(k) for k in ('scale', 'rotation', 'translation', 'wrap_u', 'wrap_v', 'mapping')):
        return None
    tex = tex_dict.get(units[1]['name'].lower())
    if not tex or all(a >= 128 for a in tex['rgba_flipped'][3::4]):
        return None
    return units[1], tex


IRIS_OVER = '#iris'   # an eye's iris, drawn over it as a part of its own (_iris_eyes)


def _iris_eyes(gf_mats, tex_dict, regs):
    """gf_mats with each eye that draws its iris itself split in two. Such an eye (Watchog's, Bronzor's and Unown's,
    PDC_Iris_OpaALW and pm_unknown_IrisALW) is one solid part whose combiner starts with lerp(t0, t1, t2's alpha): its
    iris (Iris1, its own small repeat of the eye's coordinates) where the eye is open (EyeNor's alpha), its eye sheet
    (Eye1, the lids) elsewhere; the face tables move the sheet and the mask, not the iris. Drawn from its first texture
    alone, the eye was the iris all over: it never closed, and its blinks only took away what was over it (Watchog's
    glowing pupils), which showed the bare iris's rings. Now the eye is its sheet, and its iris is NAME + IRIS_OVER, an
    iris as the other Pokémon have them (_iris_mask): see-through, seen through the mask, which moves with the sheet
    (`faces_of` names the eye, whose tracks those are)."""
    out = dict(gf_mats)
    for name, m in gf_mats.items():
        units = m.get('tex_coords') or []
        r = (regs or {}).get(m.get('fsh'))
        if (not r or m.get('blend_enabled') or 'iris' not in (m.get('shader') or '').lower() or len(units) < 3
                or any(u['mapping'] != 0 or u['name'].lower() not in tex_dict for u in units[:3])):
            continue
        src, op, cmb = tev.program(r, m)[0][0][:3]
        if (cmb & 15) != 4 or (src & 0xFFF) != 0x543 or (op >> 8 & 15) != 2:   # stage 0: lerp(t0, t1, t2 alpha)
            continue
        iris, eye, mask = units[:3]
        out[name] = dict(m, tex_coords=[eye])
        out[name + IRIS_OVER] = dict(m, name=name + IRIS_OVER, faces_of=name, blend_enabled=True, blend_src=6,
                                     blend_dst=7, alpha_test=True, alpha_func=6, alpha_ref=0, depth_write=False,
                                     tex_coords=[iris, dict(iris, name='DummyTex.tga', unit=1), mask])
    return out


def _draw_order(geometry, gf_mats):
    """The see-through parts that write no depth (the game's XLU pass, which draws a joint's parts in their order) put
    in the order the 3DS draws them, by their material's render layer and then priority, each where one of them was;
    the rest stay as they are. In the file's order Venomoth's eyes were drawn over their pupils (its eye shell,
    priority 1, is on the eyeball and its pupils, priority 2, in front of it, and nothing of them writes depth): its
    eyes were blank pale blue balls."""
    def see_through(m):
        return bool(m) and m.get('blend_enabled') and not m.get('depth_write', True)
    def key(g):
        return gf_mats[g[1]].get('render_layer', 0), gf_mats[g[1]].get('render_priority', 0)
    slots = [i for i, (_mn, mat_name, _f) in enumerate(geometry) if see_through(gf_mats.get(mat_name))]
    parts = sorted((geometry[i] for i in slots), key=key)
    out = list(geometry)
    for i, part in zip(slots, parts):
        out[i] = part
    # The game draws a joint's parts, then its children's (parts on many joints, weighted, are the root's): where that
    # still puts them out of order, those on a joint of their own go on the root too (weighted wholly to their joint),
    # so that their order here is the order they are drawn in (Venomoth's eye shells are its head's, its pupils the root's).
    drawn = sorted(slots, key=lambda i: (out[i][2]['parent_bone_index'], i))
    if [key(out[i]) for i in drawn] != sorted(key(out[i]) for i in drawn):
        for i in slots:
            mn, mat_name, fields = out[i]
            if fields['bone_weights'].type == SkinType.RIGID and fields['parent_bone_index'] != 0:
                bone = fields['bone_weights'].bone_name
                out[i] = (mn, mat_name, dict(fields, parent_bone_index=0, bone_weights=IRBoneWeights(
                    type=SkinType.WEIGHTED, assignments=[(vi, [(bone, 1.0)]) for vi in range(len(fields['vertices']))])))
    return out


def _chandela_fire_mask(gf_mat, tex_dict):
    """(texture coordinate, texture) of the flame mask on Litwick, Lampent and Chandelure (PDC_pm_chandela_FireGRE).
    Their blended flame meshes use a solid flame-colour texture on u0 and a grayscale flame-shape mask on u2
    (...Mask.tga); without u2 as an alpha mask the flame draws as opaque purple/blue squares."""
    if not gf_mat or 'chandela_fire' not in gf_mat.get('shader', '').lower() or not gf_mat.get('blend_enabled'):
        return None
    units = gf_mat.get('tex_coords') or []
    if len(units) < 3:
        return None
    tex = tex_dict.get(units[2]['name'].lower())
    if not tex:
        return None
    return units[2], tex


def _apply_uv_transform(u, v, tc):
    """Apply a GFTextureCoord (scale, rotation, translation) to (u, v) as the 3DS games do (Maya's texture matrix,
    SPICA's DccMaya): the translation is taken away before the scale, u' = scale * (u - translation), and a rotation
    turns about the texture's middle (no Pokémon's material has one). An eye or mouth texture is a sheet of
    expressions, two across (mirrored) and four down, and its translation picks one: added instead, every eye
    showed the sheet's other column, the narrowed, angry-looking eyes."""
    if not tc:
        return (float(u), float(v))
    sx, sy = tc['scale']
    tx, ty = tc['translation']
    rot = tc['rotation']
    if abs(rot) > 1e-6:
        c, s = math.cos(rot), math.sin(rot)
        u2 = sx * (u * c - v * s) + sx * (0.5 * s - 0.5 * c + 0.5 - tx)
        v2 = sy * (u * s + v * c) + sy * (-0.5 * s - 0.5 * c + 0.5 - ty)
        return (float(u2), float(v2))
    return (float(sx * (u - tx)), float(sy * (v - ty)))


# A fire's shell is lit from inside as if this much of its own colour were added (the 3DS shader adds the vertex
# shader's alpha times its first colour's alpha; that alpha changes with the view, so half is the middle of it).
FIRE_GLOW = 0.5


def _sample(tex, tc, u, v):
    """RGBA (0..1) of a decoded texture at raw coordinates (u, v), read through its texture coordinate's transform
    and wrap, nearest texel, as the IR keeps rows (bottom up)."""
    u, v = _apply_uv_transform(u, v, tc)
    w, h, px = tex['width'], tex['height'], tex['rgba_flipped']

    def wrap(t, mode):
        if mode == 2:
            return t - math.floor(t)
        if mode == 3:
            t = abs(t) % 2.0
            return 2.0 - t if t > 1.0 else t
        return min(max(t, 0.0), 1.0)
    x = min(int(wrap(u, tc['wrap_u']) * w), w - 1)
    y = min(int(wrap(v, tc['wrap_v']) * h), h - 1)
    o = (y * w + x) * 4
    return tuple(px[o + k] / 255.0 for k in range(4))


def _nearest_on_triangle(p, a, b, c):
    """Barycentric weights (wa, wb, wc) of the point of triangle abc nearest p (Ericson, Real-Time Collision
    Detection, 5.1.5)."""
    sub = lambda x, y: (x[0] - y[0], x[1] - y[1], x[2] - y[2])
    dot = lambda x, y: x[0] * y[0] + x[1] * y[1] + x[2] * y[2]
    ab, ac, ap = sub(b, a), sub(c, a), sub(p, a)
    d1, d2 = dot(ab, ap), dot(ac, ap)
    if d1 <= 0 and d2 <= 0:
        return 1.0, 0.0, 0.0
    bp = sub(p, b)
    d3, d4 = dot(ab, bp), dot(ac, bp)
    if d3 >= 0 and d4 <= d3:
        return 0.0, 1.0, 0.0
    vc = d1 * d4 - d3 * d2
    if vc <= 0 and d1 >= 0 and d3 <= 0:
        t = d1 / (d1 - d3)
        return 1.0 - t, t, 0.0
    cp = sub(p, c)
    d5, d6 = dot(ab, cp), dot(ac, cp)
    if d6 >= 0 and d5 <= d6:
        return 0.0, 0.0, 1.0
    vb = d5 * d2 - d1 * d6
    if vb <= 0 and d2 >= 0 and d6 <= 0:
        t = d2 / (d2 - d6)
        return 1.0 - t, 0.0, t
    va = d3 * d6 - d5 * d4
    if va <= 0 and d4 - d3 >= 0 and d5 - d6 >= 0:
        t = (d4 - d3) / ((d4 - d3) + (d5 - d6))
        return 0.0, 1.0 - t, t
    den = 1.0 / (va + vb + vc)
    wb, wc = vb * den, vc * den
    return 1.0 - wb - wc, wb, wc


# Shells (FireSten shaders) whose colour _stencil_fires works out by hand: the fire of Charizard and the rest
# ('lizardon'), and Gastly's gas ('ghos'). The others, Torkoal's and Koffing's and Weezing's smoke, are run through
# their own combiner (tev.py).
HAND_SHELLS = ('lizardon', 'ghos')


def _smoke_colour(prog, shell, tex_dict, u, v, prim):
    """A smoke shell's colour at its coordinates (u, v): its combiner (tev.run) with its two scrolling noise textures
    at their average and its mask where it is, and `prim` as the vertex colour."""
    units = shell['tex_coords']
    noise = [_average(tex_dict[units[k]['name'].lower()], sphere=False) for k in (0, 1)]
    mask = _sample(tex_dict[units[2]['name'].lower()], units[2], u, v)
    c = tev.run(prog, [noise[0], noise[1], mask], prim=prim)
    return (c[0], c[1], c[2], 1.0)


def _stencil_fires(gf, gf_mats, tex_dict, shader_regs=None):
    """The 3DS games' fire (Mega Charizard X and Y, Mega Blaziken, Alolan Marowak, Braixen, Delphox...), which the
    GameCube can't draw as they do: it has no stencil buffer. A flame's core (a FireCore shader) is drawn cut out
    where its two textures' red adds up to more than nothing, and marks the stencil with a number; then a shell
    around it (FireSten), drawn only where the stencil holds that number, colours it: its first colour where the
    flame is faint, its second where it is strong, how strong being the shell's two scrolling noise textures under
    its mask's alpha, plus the mask's red. Drawn as they are, the shell was a sheet of black and white streaks and
    the core flat white.

    Here the shell isn't drawn, and its colour goes on the core's points: each takes the shell's at the point of
    the shell nearest it, with the noise at its average (it scrolls). Returns (the shells' material names, the
    core submeshes' point colours by (mesh index, submesh index)).

    Smoke (a shell not in HAND_SHELLS) takes its combiner's colour instead (_smoke_colour, with `shader_regs`, its
    shaders' registers), which mixes a pale colour and a dark one by how thick the smoke is. The shell has no vertex
    colours of its own to say that; its core does, light in the middle and dark at the edges, and stands in for them.
    Drawn by the fire's formula, Torkoal's smoke was a flat white shape."""
    shells = {}
    for name, m in gf_mats.items():
        st, units = m.get('stencil'), m.get('tex_coords') or []
        if st and st[0] == 2 and m['shader'].lower().startswith('firesten') and len(units) >= 3 \
                and all(u['name'].lower() in tex_dict for u in units[:3]):
            shells.setdefault(st[1], name)
    cores = {name: shells[m['stencil'][1]] for name, m in gf_mats.items()
             if m.get('stencil') and m['stencil'][0] == 1 and m['stencil'][2] == 2 and m['stencil'][1] in shells
             and 'firecore' in m['shader'].lower()}
    if not cores:
        return set(), {}
    triangles = {}
    for mesh in gf['meshes']:
        for sm in mesh['submeshes']:
            if sm['name'] in shells.values() and sm['positions'] and sm['uv0']:
                pos, uv = sm['positions'], sm['uv0']
                triangles.setdefault(sm['name'], []).extend(
                    (pos[a], pos[b], pos[c], uv[a], uv[b], uv[c]) for a, b, c in sm['triangles']
                    if max(a, b, c) < min(len(pos), len(uv)))

    def average_red(tex):
        reds = tex['rgba_flipped'][0::4]
        return sum(reds) / (255.0 * len(reds))

    def shell_colour(shell, u, v):
        m = gf_mats[shell]
        units = m['tex_coords']
        noise = sum(average_red(tex_dict[units[k]['name'].lower()]) for k in (0, 1))
        mask = _sample(tex_dict[units[2]['name'].lower()], units[2], u, v)
        strength = min(1.0, min(1.0, noise * (1.0 - mask[3])) + mask[0])
        faint, strong = (m['constants'][m['constant_of'][k]] for k in (0, 1))
        # (the shader also adds its colour's alpha times the vertex shader's alpha, which changes with the view: taken at
        # its middle, FIRE_GLOW, every flame came out salmon pink, Monferno's tail and Infernape's head, where the 3DS
        # games show them deep red-orange; their colours alone match)
        faint, strong = list(faint[:3]), list(strong[:3])
        return tuple(strong[k] * strength + faint[k] * (1.0 - strength) for k in range(3)) + (1.0,)

    colours = {}
    for mi, mesh in enumerate(gf['meshes']):
        for si, sm in enumerate(mesh['submeshes']):
            shell = cores.get(sm['name'])
            tris = triangles.get(shell)
            if not tris:
                continue
            m = gf_mats[shell]
            regs = (shader_regs or {}).get(m.get('fsh'))
            smoke = (tev.program(regs, m) if regs and not any(h in m['shader'].lower() for h in HAND_SHELLS)
                     else None)
            core_colours = sm['colors'] if sm.get('has_color') and len(sm.get('colors') or []) == len(sm['positions']) \
                else None
            out = []
            for vi, p in enumerate(sm['positions']):
                best = None
                for a, b, c, ua, ub, uc in tris:
                    wa, wb, wc = _nearest_on_triangle(p, a, b, c)
                    q = [wa * a[k] + wb * b[k] + wc * c[k] for k in range(3)]
                    d = sum((q[k] - p[k]) ** 2 for k in range(3))
                    if best is None or d < best[0]:
                        best = (d, wa * ua[0] + wb * ub[0] + wc * uc[0], wa * ua[1] + wb * ub[1] + wc * uc[1])
                if smoke is not None:
                    prim = tuple(core_colours[vi]) if core_colours else (1.0, 1.0, 1.0, 0.5)
                    out.append(_smoke_colour(smoke, m, tex_dict, best[1], best[2], prim))
                else:
                    out.append(shell_colour(shell, best[1], best[2]))
            colours[(mi, si)] = out
    return set(cores.values()), colours


def _enclosing_cores(gf, gf_mats, fire):
    """The parts that are a cloud around a body, as Gastly's gas is around its ball, by (mesh index, submesh index):
    they write no depth, and their box holds a whole other part's. The 3DS draws such a part before the body, so the
    body covers it and the cloud shows only around it; drawn here in the see-through pass after the body, its near
    side hid the body. These draw only their far side, which the body is in front of, so the cloud still shows all
    around it.

    - Flame cores (_stencil_fires, `fire`) around any other part but a flame. (Weezing's smoke writes depth: a
      flame, not a cloud.)
    - See-through shells (alpha blended, as Spiritomb's swirl, nearly solid) around a solid part the 3DS draws after
      them (a later render layer or priority): Spiritomb's face, inside its swirl, didn't show."""
    def box(points):
        axes = list(zip(*points))
        return [min(a) for a in axes[:3]], [max(a) for a in axes[:3]]

    def order(m):
        return m.get('render_layer', 0), m.get('render_priority', 0)

    def encloses(mi, si, inside):
        lo, hi = box(gf['meshes'][mi]['submeshes'][si]['positions'])
        for mj, mesh in enumerate(gf['meshes']):
            for sj, sm in enumerate(mesh['submeshes']):
                if (mj, sj) == (mi, si) or not sm['positions'] or not inside(gf_mats.get(sm['name']) or {}):
                    continue
                inner_lo, inner_hi = box(sm['positions'])
                if all(lo[k] <= inner_lo[k] and inner_hi[k] <= hi[k] for k in range(3)):
                    return True
        return False

    out = set()
    for mi, si in fire:
        core = gf['meshes'][mi]['submeshes'][si]
        if not (gf_mats.get(core['name']) or {}).get('depth_write', True) and \
                encloses(mi, si, lambda m: 'fire' not in (m.get('shader') or '').lower()):
            out.add((mi, si))
    for mi, mesh in enumerate(gf['meshes']):
        for si, sm in enumerate(mesh['submeshes']):
            shell = gf_mats.get(sm['name']) or {}
            if (mi, si) in out or not sm['positions'] or shell.get('depth_write', True) \
                    or (shell.get('blend_src'), shell.get('blend_dst')) != (6, 7) \
                    or 'fire' in (shell.get('shader') or '').lower():
                continue
            if encloses(mi, si, lambda m: m.get('depth_write', True) and not m.get('blend_enabled')
                        and order(m) > order(shell)):
                out.add((mi, si))
    return out


def _alpha_image(tex, images, max_size):
    """The texture's red as the alpha of a white image (a flame's core is cut out by its textures' red)."""
    key = tex['name'].lower() + '#red'
    if key not in images:
        px = bytearray(tex['rgba_flipped'])
        px[3::4] = px[0::4]
        px[0::4] = px[1::4] = px[2::4] = b'\xff' * (len(px) // 4)
        images[key] = _make_ir_image(dict(tex, name=tex['name'][:-4] + 'Alpha.tga', rgba_flipped=px),
                                     0x7000 + len(images), max_size)
    return images[key]


def _off_seams(triangles, uvs, texel):
    """A flame core's coordinates with each edge of it that runs along a texture seam (a whole number, where the
    texture repeats) moved half a texel (`texel`: (u, v)) inside the part. The filter there mixed the seam's other
    side in, which its cut (over nothing) let through: a faint line along the core's edge, round Moltres's wings.
    A seam inside a core, or one that only crosses its edge, stays as it is."""
    edges = collections.Counter()
    for a, b, c in triangles:
        for e in ((a, b), (b, c), (c, a)):
            edges[(min(e), max(e))] += 1
    on_seam = collections.defaultdict(set)   # point -> the coordinates (0 u, 1 v) along whose seam an edge of it runs
    for (a, b), n in edges.items():
        if n != 1 or max(a, b) >= len(uvs):
            continue
        for k in (0, 1):
            x, y = uvs[a][k], uvs[b][k]
            if abs(x - y) < 1e-4 and abs(x - round(x)) < 1e-4:
                on_seam[a].add(k)
                on_seam[b].add(k)
    out = [tuple(uv) for uv in uvs]
    for vi, ks in on_seam.items():
        uv = list(uvs[vi])
        inside = [t for tri in triangles if vi in tri for t in tri if t != vi and t < len(uvs)]
        for k in ks:
            towards = sum(uvs[t][k] for t in inside) / len(inside) - uv[k] if inside else 0.0
            if abs(towards) > 1e-6:
                uv[k] += math.copysign(texel[k] * 0.5, towards)
        out[vi] = tuple(uv)
    return out


def _core_mask(gf_mat, tex_dict):
    """A flame core's third texture, which its alpha is multiplied by ((first + second) x third): Moltres's wings
    and tail, whose cores are cut to their flames' spiky edges by it. Without it each core showed to its mesh's edge,
    faint lines round the flames. (unit, texture), or None for the blank DummyTex."""
    units = (gf_mat or {}).get('tex_coords') or []
    if len(units) < 3 or units[2]['name'].lower().startswith('dummytex'):
        return None
    tex = tex_dict.get(units[2]['name'].lower())
    return (units[2], tex) if tex else None


def _fire_core_material(gf_mat, tex_dict, images, max_size, hideable, only=None):
    """A flame's core (_stencil_fires): unlit, coloured by its points, cut out where its first texture's red plus
    its second's is more than nothing. `only` (0 or 1): one of the two copies of a flame that motions hide, cut out
    by that texture's red times the material's alpha alone (added to the other's, the alpha that hides it was
    undone: Salandit's tail and Salazzle's claws burned at rest)."""
    units = gf_mat['tex_coords']
    layers = []
    for k, unit in enumerate(units[:2]):
        tex = tex_dict.get(unit['name'].lower())
        if not tex or (only is not None and k != only):
            continue
        layers.append(IRTextureLayer(
            image=_alpha_image(tex, images, max_size), coord_type=CoordType.UV, uv_index=k,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=PICA_WRAP.get(unit['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(unit['wrap_v'], WrapMode.REPEAT),
            repeat_s=1, repeat_t=1, interpolation=None,
            color_blend=LayerBlendMode.MULTIPLY if not layers else LayerBlendMode.PASS,
            alpha_blend=LayerBlendMode.MULTIPLY if not layers else LayerBlendMode.ADD,
            blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None,
        ))
    mask = _core_mask(gf_mat, tex_dict) if layers else None
    if mask:
        unit, tex = mask
        layers.append(IRTextureLayer(
            image=_alpha_image(tex, images, max_size), coord_type=CoordType.UV, uv_index=2,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=PICA_WRAP.get(unit['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(unit['wrap_v'], WrapMode.REPEAT),
            repeat_s=1, repeat_t=1, interpolation=None, color_blend=LayerBlendMode.PASS,
            alpha_blend=LayerBlendMode.MULTIPLY, blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE,
            is_bump=False, combiner=None,
        ))
    translucent = bool(hideable) and only is None
    cut = None if translucent else FragmentBlending(
        effect=OutputBlendEffect.OPAQUE, source_factor=BlendFactor.ONE, dest_factor=BlendFactor.ZERO,
        alpha_test_threshold_0=4, alpha_test_threshold_1=7, alpha_test_op=0, depth_compare=3,
    )
    return IRMaterial(
        diffuse_color=(1.0, 1.0, 1.0, 1.0), ambient_color=(1.0, 1.0, 1.0, 1.0), specular_color=(1.0, 1.0, 1.0, 1.0),
        alpha=1.0, shininess=50.0, color_source=ColorSource.VERTEX, alpha_source=ColorSource.MATERIAL,
        lighting=LightingModel.UNLIT, enable_specular=False, is_translucent=translucent, texture_layers=layers,
        fragment_blending=cut,
    )


def _idle_materials(gf_mats, parsed_motions, slot_actions):
    """The materials as the idle animation's first frame sets them: the 3DS animates some of their constant colours
    (GFMotion section 5), and what a glow shows at rest is what those make it; and their texture coordinates
    (section 3), which pick the face a Pokémon makes at rest from its eye and mouth sheets."""
    idle = slot_actions[0][1][0] if slot_actions and slot_actions[0][1] else None
    motion = parsed_motions.get(idle) or {}
    out = dict(gf_mats)
    for name, channels_of in (motion.get('constants') or {}).items():
        if name not in out or not out[name].get('constants'):
            continue
        m = dict(out[name])
        ks = list(m['constants'])
        for index, channels in channels_of.items():
            if 0 <= index < len(ks):
                ks[index] = tuple(gfmotion.evaluate_track(channels[k], 0, ks[index][k]) for k in range(4))
        m['constants'] = ks
        out[name] = m
    for name, channels_of in (motion.get('uv') or {}).items():
        if name not in out or not out[name].get('tex_coords'):
            continue
        m = dict(out[name])
        units = list(m['tex_coords'])
        for k, tc in enumerate(units):
            channels = channels_of.get(tc.get('unit', k))
            if not channels:
                continue
            at = [gfmotion.evaluate_track(channels[c], 0, rest) for c, rest in
                  enumerate(tc['scale'] + (tc['rotation'],) + tc['translation'])]
            units[k] = dict(tc, scale=(at[0], at[1]), rotation=at[2], translation=(at[3], at[4]))
        m['tex_coords'] = units
        out[name] = m
    return out


def _shiny_materials(gf_mats, shiny_constants):
    """The materials in a shiny's colours: what its own textures don't show, some of its materials' constant colours do
    (Ponyta's flames, Magcargo's lava, Reuniclus's jelly), each moved by what the ROM says (rom3ds.read_shiny_constants)."""
    out = dict(gf_mats)
    for name, index, by in shiny_constants or ():
        ks = list((out.get(name) or {}).get('constants') or ())
        if index < len(ks):
            ks[index] = tuple(min(1.0, max(0.0, ks[index][k] + by[k])) for k in range(4))
            out[name] = dict(out[name], constants=ks)
    return out


def _stage_constant(gf_mat, stage):
    """The constant colour (RGBA, 0..1) a texture combiner stage of the material reads."""
    return gf_mat['constants'][gf_mat['constant_of'][stage]]


def _plain_material(colour=(1.0, 1.0, 1.0, 1.0), blending=None, translucent=False):
    """An untextured, unlit material of one colour."""
    return IRMaterial(
        diffuse_color=tuple(colour[:3]) + (1.0,), ambient_color=(1.0, 1.0, 1.0, 1.0), specular_color=(1.0, 1.0, 1.0, 1.0),
        alpha=colour[3], shininess=50.0, color_source=ColorSource.MATERIAL, alpha_source=ColorSource.MATERIAL,
        lighting=LightingModel.UNLIT, enable_specular=False, is_translucent=translucent, texture_layers=[],
        fragment_blending=blending,
    )


def _drawn_as(effect, source, dest, depth_compare):
    return FragmentBlending(effect=effect, source_factor=source, dest_factor=dest, alpha_test_threshold_0=7,
                            alpha_test_threshold_1=7, alpha_test_op=0, depth_compare=depth_compare)


def _special_material(gf_mat, tex_dict=None, images=None, max_size=256):
    """A material the 3DS draws in a way the usual one can't stand for, or None:

    - Depth only (blended ZERO, ONE: Mega Gengar's mask, a sheet at its feet): writes depth and no colour, so what
      is below the ground stays hidden. The stage's own floor hides that in the game, so nothing is drawn: build
      leaves such parts out, as the game's shadow would still have the sheet's shape (a dark square). Drawn as a
      texture it was a white sheet.
    - Yveltal's markings, Mega Gallade's aura and Zygarde's glows (PDC_pm0769_Y_EffA, EffB and PDC_pm0770_Z_EffB
      shaders, added): glows whose strength is a constant the animations set; at rest it is 0, so nothing is drawn
      (and they are left out). Where EffA is lit at rest (Zygarde 50%'s green hexagonal glow), it tints its mask
      by stage 2's constant colour instead of drawing the raw white mask texture.
    - Primal Kyogre's glowing cores (kyogresp Lay1 Core, yellow and red): meshes inside its body, drawn see-through
      over it without a depth test, but only where its glass (Lay0 Shell) is (the stencil). Here: the same colour and
      see-through, laid on the glass by _window_cores and drawn with a depth test, so Kyogre's own fins and anything
      in front of it hide them. Drawn with no depth test they showed through everything, as white smears.
    """
    if not gf_mat or not gf_mat.get('constants'):
        return None
    shader = gf_mat['shader'].lower()
    nothing = _plain_material(blending=_drawn_as(OutputBlendEffect.INVISIBLE, BlendFactor.ZERO, BlendFactor.ONE, 7))
    if (gf_mat.get('blend_src'), gf_mat.get('blend_dst')) == (0, 1):
        return nothing
    if 'pm0769_y_effa' in shader:   # alpha: stage 4's constant; tint: stage 2's constant
        a = _stage_constant(gf_mat, 4)[3]
        if a <= 0:
            return nothing
        if tex_dict is None or images is None:
            return None
        units = gf_mat.get('tex_coords') or []
        tc = units[0] if units else None
        tex = tex_dict.get(tc['name'].lower()) if tc else None
        if not tex:
            return None
        key = tex['name'].lower()
        if key not in images:
            images[key] = _make_ir_image(tex, 0x7000 + len(images), max_size)
        tint = _stage_constant(gf_mat, 2)[:3] + (1.0,)
        layer = IRTextureLayer(
            image=images[key], coord_type=CoordType.UV, uv_index=0,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=PICA_WRAP.get(tc['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(tc['wrap_v'], WrapMode.REPEAT),
            repeat_s=1, repeat_t=1, interpolation=None,
            color_blend=LayerBlendMode.MULTIPLY, alpha_blend=LayerBlendMode.MULTIPLY,
            blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None,
        )
        fb = FragmentBlending(effect=OutputBlendEffect.ADDITIVE_ALPHA, source_factor=BlendFactor.SRC_ALPHA,
                              dest_factor=BlendFactor.ONE, alpha_test_threshold_0=4, alpha_test_threshold_1=7,
                              alpha_test_op=0, depth_compare=3)
        fb.no_depth_update = True
        mat = IRMaterial(
            diffuse_color=tint, ambient_color=(1.0, 1.0, 1.0, 1.0), specular_color=(1.0, 1.0, 1.0, 1.0),
            alpha=float(a), shininess=50.0, color_source=ColorSource.MATERIAL, alpha_source=ColorSource.MATERIAL,
            lighting=LightingModel.UNLIT, enable_specular=False, is_translucent=True, texture_layers=[layer],
            fragment_blending=fb,
        )
        mat.no_depth_update = True
        return mat
    if 'pm0769_y_effb' in shader or 'pm0770_z_effb' in shader:   # colour and alpha: times stage 0's constant's alpha
        return nothing if _stage_constant(gf_mat, 0)[3] <= 0 else None
    # Victini's V-aura (pm0150_51_neuron2), Tepig's tail flare (pm_pokabu_tail), Kyurem's glow (pm_chonchie_glow)
    # and Xerneas's back aura (pm0768_x_back) fade via stage 4's constant alpha; zebraika_thunder fades via stage 3 RGB.
    if any(k in shader for k in ('pm0150_51_neuron2', 'pm_pokabu_tail', 'pm_chonchie_glow', 'pm0768_x_back')):
        return nothing if _stage_constant(gf_mat, 4)[3] <= 0 else None
    if 'pm_zebraika_thunder' in shader:
        return nothing if max(_stage_constant(gf_mat, 3)[:3]) <= 0 else None
    if 'kyogresp_lay1_core' in shader:
        # stage 1: its colour; 2: toward its pale colour by the vertex shader's alpha (FIRE_GLOW, as for fire);
        # 3: plus a dark one times its alpha; 5: times (the buffer's alpha + white) clamped to 1, so unchanged (taken as
        # twice, the yellow and red came out white); alpha: stage 4's
        k1, k2, k3 = (_stage_constant(gf_mat, i) for i in (1, 2, 3))
        colour = [min(1.0, k2[c] * FIRE_GLOW + k1[c] * (1.0 - FIRE_GLOW) + k3[c] * k3[3]) for c in range(3)]
        mat = _plain_material(tuple(colour) + (_stage_constant(gf_mat, 4)[3],), translucent=True,
                              blending=_drawn_as(OutputBlendEffect.ALPHA_BLEND, BlendFactor.SRC_ALPHA, BlendFactor.INV_SRC_ALPHA, 3))
        mat.no_depth_update = True
        return mat
    return None


def _window_cores(gf, gf_mats):
    """Lay parts the 3DS draws only through glass onto that glass (Primal Kyogre's yellow and red cores, kyogresp Lay1
    Core, under the windows of its Lay0 Shell): changes `gf`'s submeshes in place.

    The 3DS draws such a part (stencil test 'equal') over everything, with no depth test, but only where the glass that
    writes its number was drawn; a part that tests the number another such part leaves (red under yellow: yellow
    counts the stencil down by one) goes through that one to its glass. The GameCube has no stencil, and drawn with no
    depth test they showed through Kyogre's fins and everything in front of it. So each of its points moves to the
    nearest point of its glass, a little in front of it, and only its triangles that face out through the glass are
    kept (the 3DS culls their backs); one that goes through another keeps only its triangles that land on that one's
    (Kyogre's red, over all of its back as a pink film otherwise). Drawn with a depth test, it is then seen only on
    the glass."""
    testers = {name: m['stencil'] for name, m in gf_mats.items()
               if m.get('stencil') and m['stencil'][0] == 2 and 'kyogresp_lay1_core' in m['shader'].lower()}
    if not testers:
        return
    writes = {}   # the stencil number a part leaves: glass replaces it (2) with its own; cores count it down (7) or up (6)
    for name, m in gf_mats.items():
        st = m.get('stencil')
        if st and st[0] == 1 and st[2] == 2:
            writes.setdefault(st[1], (name, 0))
    for _ in range(4):
        for name, st in testers.items():
            if st[1] in writes and st[2] in (6, 7):
                glass, depth = writes[st[1]]
                writes.setdefault(st[1] + (1 if st[2] == 6 else -1), (glass, depth + 1))
    sub = lambda x, y: (x[0] - y[0], x[1] - y[1], x[2] - y[2])
    cross = lambda x, y: (x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0])
    dot = lambda x, y: x[0] * y[0] + x[1] * y[1] + x[2] * y[2]
    glasses = {glass for glass, _depth in writes.values()}
    glass_tris = collections.defaultdict(list)   # by material: (a, b, c, unit normal, middle, radius)
    points = []
    for mesh in gf['meshes']:
        for sm in mesh['submeshes']:
            pos = sm['positions']
            points.extend(pos)
            for tri in (sm['triangles'] if sm['name'] in glasses else ()):
                if max(tri) < len(pos):
                    a, b, c = (pos[i] for i in tri)
                    n = cross(sub(b, a), sub(c, a))
                    length = math.sqrt(dot(n, n))
                    if length > 1e-12:
                        mid = tuple((a[k] + b[k] + c[k]) / 3.0 for k in range(3))
                        glass_tris[sm['name']].append((a, b, c, tuple(k / length for k in n), mid,
                                                       max(math.dist(mid, q) for q in (a, b, c))))
    if not points:
        return
    size = math.dist([min(p[k] for p in points) for k in range(3)], [max(p[k] for p in points) for k in range(3)])
    lift = size * 0.002   # (in front of the glass by this much per core it goes through: no flicker against it)

    def nearest(p, tris):
        best = None
        for a, b, c, n, mid, radius in tris:
            if best is not None and math.dist(p, mid) - radius >= best[0]:
                continue
            wa, wb, wc = _nearest_on_triangle(p, a, b, c)
            q = tuple(wa * a[k] + wb * b[k] + wc * c[k] for k in range(3))
            d = math.dist(p, q)
            if best is None or d < best[0]:
                best = (d, q, n)
        return best

    landed = collections.defaultdict(list)   # the triangles laid on the glass, by the stencil number they leave
    order = sorted(((writes.get(st[1], (None, 0))[1], mi, si) for mi, mesh in enumerate(gf['meshes'])
                    for si, sm in enumerate(mesh['submeshes']) for st in [testers.get(sm['name'])] if st))
    for _rank, mi, si in order:   # (a core another goes through first)
        sm = gf['meshes'][mi]['submeshes'][si]
        st = testers[sm['name']]
        glass, depth = writes.get(st[1], (None, 0))
        tris = sorted(glass_tris.get(glass, []), key=lambda t: t[4])
        if not tris or not sm['positions']:
            sm['triangles'] = []
            continue
        moved, outward = [], []
        for p in sm['positions']:
            _d, q, n = nearest(p, tris)
            # the glass's normal faces out of Kyogre (its back faces are culled, cull_mode 2, as the cores')
            moved.append(tuple(q[k] + n[k] * lift * (depth + 1) for k in range(3)))
            outward.append(n)
        pos = sm['positions']
        kept = []
        for tri in sm['triangles']:
            if max(tri) >= len(pos):
                continue
            a, b, c = (pos[i] for i in tri)
            facing = cross(sub(b, a), sub(c, a))
            out = tuple(sum(outward[i][k] for i in tri) for k in range(3))
            if dot(facing, out) > 0:
                kept.append(tri)
        if depth:   # only where the part it goes through landed
            under = [(a, b, c, None, tuple((a[k] + b[k] + c[k]) / 3.0 for k in range(3)),
                      max(math.dist(tuple((a[k] + b[k] + c[k]) / 3.0 for k in range(3)), q) for q in (a, b, c)))
                     for a, b, c in landed[st[1]]]
            near = [bool(under) and nearest(q, under)[0] < lift * 3 for q in moved]
            kept = [tri for tri in kept if all(near[i] for i in tri)]
        if st[2] in (6, 7):
            landed[st[1] + (1 if st[2] == 6 else -1)].extend(tuple(moved[i] for i in tri) for tri in kept)
        sm['positions'] = moved
        sm['triangles'] = kept


def _outlined(gf_mat, tex_dict):
    """A body coloured by its second texture with lines of one colour drawn over it where its first texture's alpha
    is (Alolan Muk's pm_AbetbetonALW: its stripes, BodyA2, read at its second coordinates, under dark blue lines,
    BodyA1, which is white lines in alpha on black): ((stripes' unit, texture), (lines' unit, texture), the lines'
    colour), or None. The lines' texture was taken for the colour, so Muk was black with white streaks."""
    if not gf_mat or 'pm_abetbeton' not in gf_mat['shader'].lower() or not gf_mat.get('constants'):
        return None
    units = gf_mat.get('tex_coords') or []
    if len(units) < 2:
        return None
    lines, stripes = (tex_dict.get(u['name'].lower()) for u in units[:2])
    if not lines or not stripes:
        return None
    return (units[1], stripes), (units[0], lines), _stage_constant(gf_mat, 0)[:3]


def _outlined_material(outlined, images, max_size):
    """_outlined's material: the stripes (first coordinates), then the lines' colour over them by the lines' alpha
    (second coordinates)."""
    (stc, stex), (ltc, ltex), colour = outlined
    key = stex['name'].lower()
    if key not in images:
        images[key] = _make_ir_image(stex, 0x7000 + len(images), max_size)
    lkey = ltex['name'].lower() + '#lines'
    if lkey not in images:
        px = bytearray(ltex['rgba_flipped'])
        for k in range(3):
            px[k::4] = bytes([int(round(colour[k] * 255))]) * (len(px) // 4)
        images[lkey] = _make_ir_image(dict(ltex, name=ltex['name'][:-4] + 'Lines.tga', rgba_flipped=px),
                                      0x7000 + len(images), max_size)
    layers = [
        IRTextureLayer(
            image=img, coord_type=CoordType.UV, uv_index=k,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=PICA_WRAP.get(tc['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(tc['wrap_v'], WrapMode.REPEAT),
            repeat_s=1, repeat_t=1, interpolation=None, color_blend=blend,
            alpha_blend=LayerBlendMode.NONE if k == 0 else LayerBlendMode.PASS,
            blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None,
        )
        for k, (img, tc, blend) in enumerate(((images[key], stc, LayerBlendMode.MIX),
                                              (images[lkey], ltc, LayerBlendMode.ALPHA_MASK)))
    ]
    return IRMaterial(
        diffuse_color=(1.0, 1.0, 1.0, 1.0), ambient_color=(0.5, 0.5, 0.5, 1.0), specular_color=(1.0, 1.0, 1.0, 1.0),
        alpha=1.0, shininess=50.0, color_source=ColorSource.MATERIAL, alpha_source=ColorSource.MATERIAL,
        lighting=LightingModel.LIT, enable_specular=False, is_translucent=False, texture_layers=layers,
        fragment_blending=None,
    )


def _detailed(gf_mat, tex_dict):
    """A body coloured by its second texture times its first (Marshadow's pm0883_mabo17: stage 0 is t0 x t1): the
    first is line art in white (BodyA1) or the blank DummyTex, the second the colours (BodyA2, read at the second
    coordinates where the part has them; BodyB1). ((colours' unit, texture), (lines' unit, texture) or None), or None.
    The first texture was taken for the colour, so Marshadow was white."""
    if not gf_mat or 'mabo17' not in gf_mat['shader'].lower():
        return None
    units = gf_mat.get('tex_coords') or []
    if len(units) < 2:
        return None
    colours = tex_dict.get(units[1]['name'].lower())
    if not colours or units[1]['name'].lower().startswith('dummytex'):
        return None
    lines = None if units[0]['name'].lower().startswith('dummytex') else tex_dict.get(units[0]['name'].lower())
    return (units[1], colours), ((units[0], lines) if lines else None)


def _detailed_material(detailed, images, max_size):
    """_detailed's material: the colours (first coordinates), times the lines (second coordinates) where it has them."""
    (ctc, ctex), lines = detailed
    use = [(ctex, ctc, LayerBlendMode.MIX)] + ([(lines[1], lines[0], LayerBlendMode.MULTIPLY)] if lines else [])
    layers = []
    for k, (tex, tc, blend) in enumerate(use):
        key = tex['name'].lower()
        if key not in images:
            images[key] = _make_ir_image(tex, 0x7000 + len(images), max_size)
        layers.append(IRTextureLayer(
            image=images[key], coord_type=CoordType.UV, uv_index=k,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=PICA_WRAP.get(tc['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(tc['wrap_v'], WrapMode.REPEAT),
            repeat_s=1, repeat_t=1, interpolation=None, color_blend=blend,
            alpha_blend=LayerBlendMode.NONE if k == 0 else LayerBlendMode.PASS,
            blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None,
        ))
    return IRMaterial(
        diffuse_color=(1.0, 1.0, 1.0, 1.0), ambient_color=(0.5, 0.5, 0.5, 1.0), specular_color=(1.0, 1.0, 1.0, 1.0),
        alpha=1.0, shininess=50.0, color_source=ColorSource.MATERIAL, alpha_source=ColorSource.MATERIAL,
        lighting=LightingModel.LIT, enable_specular=False, is_translucent=False, texture_layers=layers,
        fragment_blending=None,
    )


def _spots(gf_mat, tex_dict):
    """Spinda's spots (pm_patcheel ABCDPatch shaders): four copies of its body, each coloured by Patch.tga and seen
    only through a spot's shape, the red of its second texture, at that texture's coordinates (scaled 8 times and
    clamped, one spot each). ((colour unit, texture), (shape unit, texture)), or None. Drawn from the colour alone,
    every copy covered the cream body in red."""
    if not gf_mat or 'patcheel' not in gf_mat['shader'].lower() or 'patch' not in gf_mat['name'].lower():
        return None
    units = gf_mat.get('tex_coords') or []
    if len(units) < 2:
        return None
    colour, shape = (tex_dict.get(units[k]['name'].lower()) for k in (0, 1))
    return ((units[0], colour), (units[1], shape)) if colour and shape else None


def _spots_material(spots, images, max_size):
    """_spots' material: the colour, see-through but for the spot's shape (second coordinates)."""
    (ctc, ctex), (stc, stex) = spots
    key = ctex['name'].lower()
    if key not in images:
        images[key] = _make_ir_image(ctex, 0x7000 + len(images), max_size)
    layers = [IRTextureLayer(
        image=images[key], coord_type=CoordType.UV, uv_index=0,
        rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
        wrap_s=PICA_WRAP.get(ctc['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(ctc['wrap_v'], WrapMode.REPEAT),
        repeat_s=1, repeat_t=1, interpolation=None, color_blend=LayerBlendMode.MIX, alpha_blend=LayerBlendMode.NONE,
        blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None,
    ), IRTextureLayer(
        image=_alpha_image(stex, images, max_size), coord_type=CoordType.UV, uv_index=1,
        rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
        wrap_s=WrapMode.CLAMP, wrap_t=WrapMode.CLAMP, repeat_s=1, repeat_t=1, interpolation=None,
        color_blend=LayerBlendMode.PASS, alpha_blend=LayerBlendMode.MULTIPLY, blend_factor=1.0,
        lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None,
    )]
    mat = IRMaterial(
        diffuse_color=(1.0, 1.0, 1.0, 1.0), ambient_color=(0.5, 0.5, 0.5, 1.0), specular_color=(1.0, 1.0, 1.0, 1.0),
        alpha=1.0, shininess=50.0, color_source=ColorSource.MATERIAL, alpha_source=ColorSource.MATERIAL,
        lighting=LightingModel.LIT, enable_specular=False, is_translucent=True, texture_layers=layers,
        fragment_blending=None,
    )
    mat.no_depth_update = True
    return mat


def _multiplied(gf_mat):
    """The 3DS draws the material multiplied onto what is behind it (blended DST_COLOR, ZERO): Alolan Grimer's
    goo, a pale sheet with darker streaks over its body. Drawn solid, it hid the green body under a white one."""
    return bool(gf_mat and gf_mat.get('blend_enabled') and (gf_mat.get('blend_src'), gf_mat.get('blend_dst')) == (4, 0))


def _multiplied_material(gf_mat, tex_dict, images, max_size):
    """_multiplied's material, unlit and multiplied onto what is behind it. Alolan Grimer's goo (pm_betbeton_Beto):
    its streaks (unit 1's red, s) give s + K (1 - s), K stage 4's constant (a pale green), and white where its
    mask's red is (unit 2): two layers, the streaks' colours, then white over them by the mask. Any other: its
    texture as it is."""
    units = gf_mat.get('tex_coords') or []
    layers = []

    def layer(img, tc, k, blend):
        layers.append(IRTextureLayer(
            image=img, coord_type=CoordType.UV, uv_index=k,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=PICA_WRAP.get(tc['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(tc['wrap_v'], WrapMode.REPEAT),
            repeat_s=1, repeat_t=1, interpolation=None, color_blend=blend,
            alpha_blend=LayerBlendMode.NONE if k == 0 else LayerBlendMode.PASS,
            blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None,
        ))

    streaks = _goo_units(gf_mat, tex_dict)
    if streaks:
        (stc, stex), (mtc, mtex) = streaks
        konst = _stage_constant(gf_mat, 4)
        key = stex['name'].lower() + '#goo'
        if key not in images:
            src = stex['rgba_flipped']
            px = bytearray(len(src))
            for k in range(3):
                px[k::4] = bytes(int(round(s + konst[k] * (255 - s))) for s in src[0::4])
            px[3::4] = b'\xff' * (len(px) // 4)
            images[key] = _make_ir_image(dict(stex, name=stex['name'][:-4] + 'Goo.tga', rgba_flipped=px),
                                         0x7000 + len(images), max_size)
        layer(images[key], stc, 0, LayerBlendMode.MIX)
        mkey = mtex['name'].lower() + '#white'
        if mkey not in images:
            px = bytearray(mtex['rgba_flipped'])
            px[3::4] = px[0::4]
            px[0::4] = px[1::4] = px[2::4] = b'\xff' * (len(px) // 4)
            images[mkey] = _make_ir_image(dict(mtex, name=mtex['name'][:-4] + 'White.tga', rgba_flipped=px),
                                          0x7000 + len(images), max_size)
        layer(images[mkey], mtc, 1, LayerBlendMode.ALPHA_MASK)
    else:
        tc, tex = _pick_diffuse_texcoord(gf_mat, tex_dict)
        if tex:
            key = tex['name'].lower()
            if key not in images:
                images[key] = _make_ir_image(tex, 0x7000 + len(images), max_size)
            layer(images[key], tc, 0, LayerBlendMode.MIX)
    fb = FragmentBlending(effect=OutputBlendEffect.MULTIPLY, source_factor=BlendFactor.ZERO,
                          dest_factor=BlendFactor.SRC_COLOR, alpha_test_threshold_0=7, alpha_test_threshold_1=7,
                          alpha_test_op=0, depth_compare=3)
    fb.no_depth_update = True
    mat = IRMaterial(
        diffuse_color=(1.0, 1.0, 1.0, 1.0), ambient_color=(1.0, 1.0, 1.0, 1.0), specular_color=(1.0, 1.0, 1.0, 1.0),
        alpha=1.0, shininess=50.0, color_source=ColorSource.MATERIAL, alpha_source=ColorSource.MATERIAL,
        lighting=LightingModel.UNLIT, enable_specular=False, is_translucent=True, texture_layers=layers,
        fragment_blending=fb,
    )
    mat.no_depth_update = True
    return mat


def _goo_units(gf_mat, tex_dict):
    """Alolan Grimer's goo (pm_betbeton_Beto): ((its streaks' unit, texture), (its mask's unit, texture)), or None."""
    if not gf_mat or 'pm_betbeton_beto' not in gf_mat['shader'].lower() or not gf_mat.get('constants'):
        return None
    units = gf_mat.get('tex_coords') or []
    found = [(u, tex_dict.get(u['name'].lower())) for u in units[1:3]]
    return tuple(found) if len(found) == 2 and all(t for _, t in found) else None


# A smoke or gas puff (_puffs): its size per unit of its point's grey, and the frames each of its sheet's 8 pictures
# stays up for (a puff swells and fades in 8 pictures, so it lasts 8 times this).
PUFF_SIZE = 0.5
PUFF_STEP = 4


def _puffs(gf, gf_mats, tex_dict, skip):
    """The puffs a FireGeom shader makes of its points (Weezing's and Koffing's smoke, Torkoal's, Gastly's gas): the
    3DS's geometry shader draws each point of its triangles as a picture facing the view, one of the 8 on its sheet
    (FireGeomA: a puff swelling then fading), cut out by its red and coloured, through the stencil, by its smoke's
    shell. The GameCube has no geometry shader, and drawn as triangles they were streaks, so they were left out and
    Weezing's smoke stood still. [(mesh index, mesh name, material name, point (cm), its bone (the skeleton's index),
    size (cm), first picture 0-7, skin weights)]: the size by the point's grey, the first picture by its alpha (eighths), or by its
    U where its alpha is whole (B puffs: U in eighths). Meshes in `skip` (hidden in every motion) are left out.
    Additive sheets use their own colour and alpha rather than marking a stencil."""
    out = []
    for mi, mesh in enumerate(gf['meshes']):
        if mesh['name'] in skip:
            continue
        for sm in mesh['submeshes']:
            m = gf_mats.get(sm['name'])
            if not m or not (m.get('fsh') or '').lower().startswith('firegeom') or not sm.get('has_color'):
                continue
            additive = m.get('blend_enabled') and (m.get('blend_src'), m.get('blend_dst')) == (6, 1)
            if not additive and not (m.get('stencil') and m['stencil'][0] == 1):
                continue
            units = m.get('tex_coords') or []
            if not units or units[0]['name'].lower() not in tex_dict:
                continue
            # FireGeom consumes points, not triangles. Weezing's B1 and B2 have four and five indices.
            points = sorted({v for v in sm['point_indices'] if v < len(sm['positions'])})
            # Additive particles are sized relative to the local emitter.
            # A fixed half metre can cover the entire model on small emitters.
            size = PUFF_SIZE * 100.0
            if additive and points:
                span = max(max(axis) - min(axis) for axis in zip(*(sm['positions'][v] for v in points)))
                if span:
                    size = min(size, span)
            for v in points:
                weights = sm['weights'][v] if v < len(sm.get('weights') or []) else []
                if not weights:
                    continue
                bone = max(weights, key=lambda w: w[1])[0]
                c = sm['colors'][v]
                frame = int(round(c[3] * 8)) % 8 if c[3] < 0.99 else int(round(sm['uv0'][v][0] * 8)) % 8
                out.append((mi, mesh['name'], sm['name'], tuple(sm['positions'][v]), bone,
                            max(0.05, float(c[0])) * size, frame, tuple(tuple(w) for w in weights)))
    return out


def _idle_effect(blobs):
    """The parallel loop in battle slot 25 can contain only material keys.
    The main motion selector deliberately ignores those for body actions."""
    if len(blobs) > 25 and blobs[25]:
        clip = gfmotion.read_gfmotion(blobs[25])
        if clip and clip['loop'] and clip['frames'] > 0:
            return clip


def _vent_materials(points, effect):
    """A timed vent has both a visibility gate and a sheet animation.
    Clouds with no gate keep their enclosing core."""
    return {mat for _, mesh, mat, *_ in points
            if mesh in effect['visibility'] and mat in effect['uv']}


def _cloud_shading(gf, mats, textures):
    """Bake the shell's vertical mask and its light/dark colours onto both
    parts of the stencil. A single colour per puff leaves visible seams."""
    shell = mats.get('FireStenA')
    if not shell or len(shell['tex_coords']) < 3 or len(shell.get('constant_of') or []) < 4 or not shell.get('constants'):
        return None
    unit = shell['tex_coords'][2]
    mask = textures.get(unit['name'].lower())
    if not mask:
        return None
    # Fit a common height gradient through the vertical mask. Interpolating
    # independent colours at each overlapping quad would outline every puff.
    samples = [(pos[1], _sample(mask, unit, 0.5, uv[1])[0])
               for mesh in gf['meshes'] for part in mesh['submeshes'] if part['name'] == shell['name']
               for pos, uv in zip(part['positions'], part['uv0'])]
    if not samples:
        return None
    low = max((y for y, v in samples if v == 0), default=None)
    high = min((y for y, v in samples if v == 1), default=None)
    if low is None or high is None or low >= high:
        return None
    light, dark = (shell['constants'][shell['constant_of'][i]] for i in (2, 3))

    def shade(y):
        value = min(1.0, max(0.0, (y - low) / (high - low)))
        return tuple(a + (b - a) * value for a, b in zip(dark[:3], light[:3])) + (1.0,)
    return shade


def _effect_idle(body, effect):
    """Combine independently looping skeletal and visibility tracks without
    restarting the effect each time the body loops. Texture animations have
    their own end frame in HSD, so a UV-only effect needs no extra poses."""
    if not effect['bones'] and not effect['visibility']:
        return body
    a, b = body['frames'], effect['frames']
    duration = math.lcm(a, b)
    if duration > 1200:  # avoid unbounded expansion on malformed or custom clips
        return body

    def repeat(track, period):
        if len(track) < 2 or period == duration:
            return track
        # The terminal key at the seam belongs to both cycles.
        return [(f + offset, v, slope) for offset in range(0, duration, period)
                for f, v, slope in track if f < period or f + offset == duration]

    bones, visibility = {}, {}
    for clip, period in ((body, a), (effect, b)):
        for name, bone in clip['bones'].items():
            old = bones.get(name, {}).get('tracks', [[]] * 9)
            tracks = [repeat(t, period) if t else base for t, base in zip(bone['tracks'], old)]
            bones[name] = dict(bone, tracks=tracks)
        for mesh, values in clip['visibility'].items():
            if values:
                visibility[mesh] = [values[min(f % period, len(values) - 1)] for f in range(duration + 1)]
    return dict(body, frames=duration, bones=bones, visibility=visibility)


def _effect_tracks(layers, effect, motion, timeline, loop):
    """Map source units to the layers actually exported. Sheets change cells
    instantly. Scrolling textures interpolate. On leaving idle, use the action's
    own keys or reset that layer so the idle cannot keep playing over a hit."""
    tracks = []
    for mesh, mat, index, unit, sheet in layers:
        source = unit['unit']
        idle = effect['uv'].get(mat, {}).get(source)
        channels = motion.get('uv', {}).get(mat, {}).get(source)
        offsets = {}
        for axis, field in enumerate(('translation_u', 'translation_v')):
            k = 3 + axis
            if not ((idle and len(idle[k]) > 1) or (channels and len(channels[k]) > 1)):
                continue
            rest, scale = unit['translation'][axis], unit['scale'][axis]
            keys = channels[k] if channels else []
            if sheet:
                at = lambda f: scale * (_cell_value(keys, f, rest) - rest)
                offsets[field] = _uv_keys(_expression_keys(timeline)(at))
            else:
                values = [scale * (v - rest) for v in gfmotion.evaluate_timeline(keys, timeline, rest)]
                offsets[field] = channel_keys(values, 0.0001, 0.0, needed=True)
        if offsets:
            uv = IRTextureUVTrack(texture_index=index, **offsets)
            tracks.append(IRMaterialTrack(material_mesh_name=mesh, loop=loop, texture_uv_tracks=[uv]))
    return tracks


def _effect_colours(mats, effect, textures, shaders):
    """Translate animated combiner constants to GX material channels.
    An alpha constant can control RGB instead of opacity (e.g. a pulsing
    light). Evaluate the shader with representative texture samples, keeping
    per-pixel detail in the textures. Use white alpha to isolate opacity."""
    out = {}
    if not effect:
        return out
    for name, changes in effect.get('constants', {}).items():
        m = mats.get(name)
        regs = shaders.get(m['fsh']) if m else None
        if not regs or not m.get('constants'):
            continue
        samples = [(1.0,) * 4] * 3
        for unit in m['tex_coords'][:3]:
            tex = textures.get(unit['name'].lower())
            if tex and unit['unit'] < 3:
                samples[unit['unit']] = _average(tex)[:3] + (1.0,)
        colours = []
        for frame in range(effect['frames'] + 1):
            ks = list(m['constants'])
            for k, channels in changes.items():
                if 0 <= k < len(ks):
                    ks[k] = tuple(gfmotion.evaluate_track(c, frame, v) for c, v in zip(channels, ks[k]))
            colours.append(tev.run(tev.program(regs, dict(m, constants=ks)), samples))
        curves = {}
        for i, (attr, values) in enumerate(zip(('diffuse_r', 'diffuse_g', 'diffuse_b', 'alpha'), zip(*colours))):
            peak = max(values)
            if peak - min(values) < 1 / 255:
                continue
            if i == 3:
                if not m.get('blend_enabled'):
                    continue
                # HSD stores transparency. The exporter multiplies by 255.
                values = [(1.0 - v) / 255.0 for v in values]
            else:
                values = [v / peak for v in values]
            curves[attr] = channel_keys(values, 0.00001, 0.0, needed=True)
        if curves:
            out[name] = curves
    return out


def _effect_masks(mat, effect, used, textures, regs):
    """Secondary texture units discarded by a single-texture material.
    Approximate the combiner's response to a scrolling mask on GX. Measure
    the change from black to white with the other inputs held at mid-grey.
    Never slide the base texture to stand in for a moving highlight."""
    if not regs or not mat:
        return
    shader = regs.get(mat.get('fsh'))
    if not shader:
        return
    for tc in mat['tex_coords']:
        idx = tc['unit']
        channels = effect['uv'].get(mat['name'], {}).get(idx)
        if idx in used or idx >= 3 or not channels or not any(len(c) > 1 for c in channels[3:]):
            continue
        if tc['mapping'] != 0 or tc['name'].lower() not in textures:
            continue
        inputs = [(0.5,) * 4] * 3
        prog = tev.program(shader, mat)
        inputs[idx] = (0.0,) * 4
        low = tev.run(prog, inputs)
        inputs[idx] = (1.0,) * 4
        high = tev.run(prog, inputs)
        if max(high[:3]) < 0.001 and max(low[:3]) < 0.001:
            continue
        if high[3] > low[3] and low[3] < 0.001 and mat.get('blend_enabled'):
            yield tc, 'alpha'
        elif max(low[:3]) < 0.001:
            yield tc, None  # the mask gates the entire glow
        elif max(b - a for a, b in zip(low[:3], high[:3])) > 0.001:
            yield tc, tuple(max(0, b - a) for a, b in zip(low[:3], high[:3]))


def _mask_layer(tc, gain, index, textures, images, max_size):
    tex = textures[tc['name'].lower()]
    key = (tex['name'], gain)
    if key not in images:
        pixels = bytearray(tex['rgba_flipped'])
        if gain == 'alpha':
            pixels[3::4] = pixels[0::4]
        elif gain:
            for k in range(3):
                pixels[k::4] = pixels[k::4].translate(bytes(round(i * gain[k]) for i in range(256)))
        name = 'Moving%d.tga' % len(images)
        images[key] = _make_ir_image(dict(tex, name=name, rgba_flipped=pixels), 0x7000 + len(images), max_size)
    return IRTextureLayer(
        image=images[key], coord_type=CoordType.UV, uv_index=index,
        rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
        wrap_s=PICA_WRAP.get(tc['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(tc['wrap_v'], WrapMode.REPEAT),
        repeat_s=1, repeat_t=1, interpolation=None,
        color_blend=LayerBlendMode.PASS if gain == 'alpha' else LayerBlendMode.ADD if gain else LayerBlendMode.MULTIPLY,
        alpha_blend=LayerBlendMode.MULTIPLY if gain == 'alpha' else LayerBlendMode.PASS,
        blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None)


def _puff_scale(skin):
    """Billboards retain their world matrix's column lengths. Keep their area but undo the
    stretch of the smoke joint (almost 4:1 on Torkoal's idle). Leave collapsed puffs hidden."""
    x, y, _ = mat4.column_lengths(skin)
    if min(x, y) < 1e-4:
        return (1.0, 1.0)
    return (math.sqrt(y / x), math.sqrt(x / y))


def _puff_position(skin, fields, parent, point, weights):
    # A billboard has only one parent. Skin its centre with every original
    # weight, then express that centre in the animated parent's local space.
    world = mat4.mul(skin[parent], fields[parent]['world_matrix'])
    points = [(mat4.apply(skin[j], point), w) for j, w in weights]
    total = sum(w for _, w in points)
    center = [sum(v[k] * w for v, w in points) / total for k in range(3)]
    return mat4.apply(mat4.inv(world), center)


def _gas_billboards(points, vents):
    """Timed vent groups use crossed stencil triangles between
    each point and its vent. Retain their colours for the puffs, but omit
    the triangles themselves. The separate attack cloud keeps its core."""
    out, omit = [], set()
    for point in points:
        mi, mesh, mat, xyz, bone, size, first, weights = point
        if mat not in vents:
            out.append(point)
            continue
        omit.add(mat.replace('Geom', 'Core'))
        # Switch between the original eight masks on the skeletal timeline.
        out.extend((mi, mesh, mat, xyz, bone, size, cell, weights) for cell in range(8))
    return out, omit


def _gas_cells(motion, effect, mesh, material, timeline):
    """The puff picture to show on each skeletal frame, or None during a gap.
    XD can start a material animation at a different time from the idle pose.
    Keep the gas shape, position and visibility on the same clock."""
    visibility = motion['visibility'].get(mesh)
    clip = effect or motion
    channels = clip['uv'].get(material, {}).get(0)
    cells = []
    for f in timeline:
        if visibility and not visibility[min(int(f), len(visibility) - 1)]:
            cells.append(None)
            continue
        at = f % effect['frames'] if effect else f
        u = _cell_value(channels[3], at, 0.0) if channels else 0.0
        cells.append(round(-8 * u) % 8)
    return cells


def _round_puffs(skeleton, order, fields, sampled, motions, timelines, puffs, weighted, gas, effect):
    # The puff's bind world is a translation, so its animated axes are its parent's skinning
    # matrix columns. Sample once per parent, including neutral keys to reset between motions.
    parents = {fields[i]['parent_index'] for i in puffs}
    if not parents:
        return
    vents = {(mesh, mat) for mesh, mat, _ in gas.values()}
    for idx, timeline in timelines.items():
        scales = {p: [] for p in parents}
        cells = {(mesh, mat): _gas_cells(motions[idx], effect if idx in IDLE_SLOTS else None, mesh, mat, timeline)
                 for mesh, mat in vents}
        positions = {i: [] for i in weighted}
        for frame in timeline:
            skin = _posed(skeleton, order, fields, motions[idx], frame)
            for i, (point, weights) in weighted.items():
                positions[i].append(_puff_position(skin, fields, fields[i]['parent_index'], point, weights))
            for p in parents:
                scales[p].append(_puff_scale(skin[p]))
        for i in puffs:
            b = fields[i]
            if any(t.bone_index == i for t in sampled[idx]):
                continue  # _put_away already hid this puff
            xy = scales[b['parent_index']]
            if i in gas:
                mesh, mat, cell = gas[i]
                xy = [v if show == cell else (0.001, 0.001) for v, show in zip(xy, cells[mesh, mat])]
            keys = [channel_keys([v[k] * b['scale'][k] for v in xy], 0.001, b['scale'][k], needed=True)
                    for k in range(2)]
            if i in gas:
                # Switch masks without interpolating through two half-size puffs.
                for channel in keys:
                    for key in channel:
                        key.interpolation = Interpolation.CONSTANT
            loc = ([channel_keys(axis, 0.0001, rest, needed=True)
                    for axis, rest in zip(zip(*positions[i]), b['position'])] if i in positions else [[], [], []])
            sampled[idx].append(IRBoneTrack(
                bone_name=b['name'], bone_index=i, rotation=[[], [], []], location=loc,
                scale=keys + [[]], rest_local_matrix=b['local_matrix'], rest_rotation=b['rotation'],
                rest_position=b['position'], rest_scale=b['scale'], end_frame=float(len(timeline) - 1)))


def _puff_blending(mat, soft_edges):
    # Keep the puffs out of the shadow pass, where each would cast a square shadow.
    mat.is_translucent = True
    mat.no_depth_update = True
    if soft_edges:
        # Keep the original stencil mask and blend only its filtered edge.
        # The flame cutout treats every nonzero texel as solid. Other sheets (notably
        # Gastly's very faint gas) still need that cutout to remain visible.
        mat.fragment_blending = _drawn_as(OutputBlendEffect.ALPHA_BLEND, BlendFactor.SRC_ALPHA,
                                          BlendFactor.INV_SRC_ALPHA, 3)
    if mat.fragment_blending is not None:
        mat.fragment_blending.no_depth_update = True


def _puff_tracks(puff_ids, frames, loop):
    """Fallback for sheets without an imported effects animation."""
    tracks = []
    for mesh_id, material in puff_ids:
        keys = []
        for k, f in enumerate(range(0, max(frames, 2), PUFF_STEP)):
            keys.append(IRKeyframe(frame=float(f), value=-((k % 8) / 8.0), interpolation=Interpolation.CONSTANT))
        if len(keys) == 1:
            keys.append(IRKeyframe(frame=float(frames), value=keys[0].value, interpolation=Interpolation.CONSTANT))
        tracks.append(IRMaterialTrack(material_mesh_name=mesh_id, loop=loop,
                                      texture_uv_tracks=[IRTextureUVTrack(texture_index=0, translation_u=keys)]))
    return tracks


def _draws_nothing(gf_mat):
    """The material is one _special_material draws as nothing, or points a geometry shader makes puffs or twinkles
    of as it draws them, facing the view (Gastly's gas, Koffing's and Weezing's smoke, Cosmog's sparkles): the
    GameCube has no geometry shader, and drawn as triangles they were strips of black and white streaks."""
    if gf_mat and (gf_mat.get('fsh') or '').lower().startswith('firegeom'):
        return True
    special = _special_material(gf_mat)
    return special is not None and special.fragment_blending.effect == OutputBlendEffect.INVISIBLE



# The alpha test's functions (PICA200 GPUREG_FRAGOP_ALPHA_TEST): whether a fragment of this alpha (0-255) passes.
ALPHA_PASSES = {0: lambda a, ref: False, 1: lambda a, ref: True, 2: lambda a, ref: a == ref, 3: lambda a, ref: a != ref,
                4: lambda a, ref: a < ref, 5: lambda a, ref: a <= ref, 6: lambda a, ref: a > ref, 7: lambda a, ref: a >= ref}


def _tested_away(gf_mat, shader_regs, motions=()):
    """Whether the material's alpha test turns away every fragment its combiner makes, whatever its textures, vertex
    colour and light, at rest and on every frame of `motions` (parsed GFMotions, which animate its constants): a part
    the 3DS draws nothing of, not even its depth. Haunter's and Gengar's lids over their mouths, whose alpha is their
    constant's, 0, against "greater than 0": drawn from their texture, they hid the mouths. (Bronzor's irises, also
    0 at rest, light up in its attacks: those are drawn.)"""
    regs = shader_regs.get(gf_mat.get('fsh')) if gf_mat and gf_mat.get('alpha_test') else None
    passes = ALPHA_PASSES.get(gf_mat.get('alpha_func')) if regs else None
    if passes is None:
        return False

    def drawn(mat):
        prog = tev.program(regs, mat)
        for t in (0.0, 0.5, 1.0):
            for va in (0.0, 0.5, 1.0):
                for light in (0.0, 1.0):
                    rgba = tev.run(prog, [(t, t, t, t)] * 3, prim=(1.0, 1.0, 1.0, va), fprim=(light,) * 4, fsec=(light,) * 4)
                    if passes(round(max(0.0, min(1.0, rgba[3])) * 255), gf_mat.get('alpha_ref', 0)):
                        return True
        return False
    if drawn(gf_mat):
        return False
    for motion in motions:
        channels_of = (motion.get('constants') or {}).get(gf_mat['name'])
        if not channels_of or not gf_mat.get('constants'):
            continue
        for frame in range(int(motion.get('frames') or 0) + 1):
            ks = list(gf_mat['constants'])
            for index, channels in channels_of.items():
                if 0 <= index < len(ks):
                    ks[index] = tuple(gfmotion.evaluate_track(channels[k], frame, ks[index][k]) for k in range(4))
            if drawn(dict(gf_mat, constants=ks)):
                return False
    return True

# How far a lit material's colour, after the 3DS's combiner, may drift from its texture's before the bake is used:
# the distance between their average colours' shares of red, green and blue (Dusk Mane Necrozma's armour, cream
# texture tinted gold, is 0.2; plain bodies, only darkened, stay under 0.03).
TINT = 0.06
PLAIN = 0.3   # a texture this little saturated (its average colour's (max - min) / max) has little colour of its own
BAKE_GRID = 24


def _bake_plan(gf, gf_mats, tex_dict, shader_regs):
    """Which materials are drawn from their 3DS combiner's result (tev.py) baked into one texture, by name:
    (kind, the texture coordinate set it is laid out over, the sets its meshes have). Drawn as they were, each showed
    its first texture alone: a grey noise, a line drawing, a mask, a sphere map pasted on as a picture.
    - 'unlit': its colour doesn't come from the light, so its textures and constant colours say all of it (Lunala's
      and Solgaleo's faces, Incineroar's fire belt, Ultra Necrozma's body, Mimikyu's eye glint);
    - 'lit': its colour comes from the light too, but its constants give a plain texture its colour (Dusk Mane and
      Dawn Wings Necrozma's armour, in Solgaleo's and Lunala's colours; Ultra Necrozma's gold), it reads a sphere
      map (Lunala's wings), or it is see-through where its texture isn't (Stakataka's eyes): drawn lit;
    - 'nothing': blended and, at rest (its idle colours), clear everywhere, as Solgaleo's and Lunala's third eye until
      Sunsteel Strike and Moongeist Beam; or twinkles a geometry shader makes (Cosmog's): left out.
    Not where a hand-made rule here already draws the material, nor its alpha comes from the light or the view (the
    bake can't say how see-through it is), nor it has only sphere maps."""
    plan = {}
    uv_sets = {}   # the texture coordinate sets each material's meshes have (1, 2: uv1, uv2 besides uv0)
    corners = {}   # each material's triangles' corners and middles, by coordinate set (where it is seen)
    for mesh in gf['meshes']:
        for sm in mesh['submeshes']:
            if sm['positions'] and sm['triangles']:
                uv_sets.setdefault(sm['name'], {k for k in (1, 2) if sm.get('uv%d' % k)})
                for k in (0, 1, 2):
                    uv = sm.get('uv%d' % k) or []
                    points = corners.setdefault((sm['name'], k), [])
                    for tri in sm['triangles'][:256]:
                        if max(tri) < len(uv):
                            points.extend(uv[i] for i in tri)
                            points.append(tuple(sum(uv[i][j] for i in tri) / 3.0 for j in (0, 1)))
    for name, m in gf_mats.items():
        regs = shader_regs.get(m.get('fsh'))
        units = m.get('tex_coords') or []
        if name not in uv_sets or not regs or not units or any(u['mapping'] not in (0, 2) for u in units):
            continue
        sets = uv_sets[name] | {0}
        base = _bake_base(m, tex_dict, sets)
        if base is None:
            continue
        shader = (m.get('shader') or '').lower()
        if 'firecore' in shader or 'firesten' in shader or (m.get('stencil') and not _baked_anyway(m)):
            continue
        if (m.get('fsh') or '').lower().startswith('firegeom'):
            # twinkles a geometry shader makes of these points as it draws them, facing the view (Cosmog's and
            # Cosmoem's sparkles): the GameCube has none, and drawn as they are they were a sheet of white streaks
            plan[name] = ('nothing', 0, set())
            continue
        if (_special_material(m, tex_dict, {}, 8) is not None or _outlined(m, tex_dict) or _detailed(m, tex_dict)
                or _multiplied(m) or _iris_mask(m, tex_dict) or _chandela_fire_mask(m, tex_dict)):
            continue
        if not any(u['name'].lower() in tex_dict for u in units):
            continue
        prog = tev.program(regs, m)
        lit = tev.lit(prog)
        if m.get('blend_enabled') and tev.alpha_lit(prog):
            continue   # (see-through by the light or the view, as Cosmoem's shell: the bake can't say how much)
        tc, tex = _pick_diffuse_texcoord(m, tex_dict)
        baked, plain, clear, alpha_gap = [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], True, 0.0
        averages = {}
        for y in range(BAKE_GRID):
            for x in range(BAKE_GRID):
                u, v = (x + 0.5) / BAKE_GRID, (y + 0.5) / BAKE_GRID
                c = tev.run(prog, _unit_colours(m, tex_dict, u, v, base, sets, averages))
                clear = clear and c[3] < 2 / 255
                for k in range(3):
                    baked[k] += c[k]
                if tex:
                    t = _sample(tex, tc, u, v)
                    for k in range(3):
                        plain[k] += t[k]
                    alpha_gap += abs(c[3] - t[3]) / BAKE_GRID ** 2
        if m.get('blend_enabled') and tex:
            # how see-through it is where its triangles are, not over the whole texture: Dhelmise's glass lens is a
            # corner of its body texture, clear only where the lens is (a third opaque)
            seen = corners.get((name, base)) or []
            if seen:
                gap = 0.0
                for u, v in seen:
                    c = tev.run(prog, _unit_colours(m, tex_dict, u, v, base, sets, averages))
                    gap += abs(c[3] - _sample(tex, tc, u, v)[3])
                alpha_gap = max(alpha_gap, gap / len(seen))
        if m.get('blend_enabled') and clear:
            plan[name] = ('nothing', base, sets)
        elif not lit:
            plan[name] = ('unlit', base, sets)
        elif tex:
            # Drawn plain, a sphere map would be pasted on as a picture (Lunala's wings were a rainbow). Otherwise
            # baked only where the constants give a plain texture its colour (Dusk Mane's cream armour, gold): where
            # the texture has its own (Solgaleo's orange mane), the bake, without the rim light, only dulled it.
            share = lambda c: [k / max(sum(c), 1e-6) for k in c]
            saturation = lambda c: (max(c) - min(c)) / max(max(c), 1e-6)
            # A see-through one also where its texture's alpha isn't what it is seen through (Stakataka's eyes are cut
            # out by a mask, its eye texture is solid: they were lost in the dark).
            if (tc['mapping'] == 2 or (m.get('blend_enabled') and alpha_gap > 0.25)
                    or (saturation(plain) < PLAIN and saturation(baked) > saturation(plain) + 0.1
                        and max(abs(a - b) for a, b in zip(share(baked), share(plain))) > TINT)):
                plan[name] = ('lit', base, sets)
    return plan


# Materials drawn from their combiner's result whatever the Pokémon's generation (_bake_plan), by shader name: Primal
# Kyogre's body (kyogresp Lay2 BodyEnv: its blue body texture under a sphere map tinted by its constant colours, which
# alone was pasted on as a picture, a pale glassy white) and its glass (kyogresp Lay0 Shell: its lines and windows, a
# mask times its constant colours plus a sphere map, where the map alone was a white blob on its back)
BAKED_ANYWAY = ('pm_kyogresp_lay0_', 'pm_kyogresp_lay2_bodyenv')


def _baked_anyway(m):
    return any(k in (m.get('shader') or '').lower() for k in BAKED_ANYWAY)


# The lighting inputs the bake takes for these shaders, where tev.py's won't do: (the vertex shaders' alpha, which is the
# view, 0 where a part faces the camera and toward 1 at its edges; the fragment's secondary colour). Primal Kyogre's body
# adds the view to its blue before tinting its sphere map cyan, a rim: at tev.py's half all of it was the rim's cyan,
# where the 3DS games show it deep blue. And its texture, where its mask shows it (its lines and dark top), is lit by the
# secondary colour's red, which tev.py takes as nothing: the lines came out dull teal (green on the shiny).
BAKED_LIGHT = {'pm_kyogresp_lay2_bodyenv': (0.0, (1.0, 0.0, 0.0, 0.0))}


def _bake_light(m):
    """(primary vertex colour, fragment secondary colour) the bake runs the material's combiner with"""
    shader = (m.get('shader') or '').lower()
    view, fsec = next((v for k, v in BAKED_LIGHT.items() if k in shader), (0.5, (0.0, 0.0, 0.0, 0.0)))
    return (1.0, 1.0, 1.0, view), fsec


def _unit_set(unit, sets):
    """The texture coordinate set a unit reads: its own number's where the mesh has it, else the first (uv0); None for
    a sphere map (it reads the view)"""
    if unit['mapping'] == 2:
        return None
    return unit['unit'] if unit['unit'] in sets else 0


def _glows(gf_mats, tex_dict, shader_regs, names):
    """{name: strength 0..1} of the added glows (blended onto what is behind, ONE) whose colour is a sphere map: a
    soft spot the 3DS reads from the view, so the glow shows where its plates face the camera and fades at their
    rims. Pasted on as a picture, every plate showed the whole spot, a solid blue hexagon (Xurkitree's electric
    field). Their strength is their combiner's at rest, colour times alpha (Xurkitree's: 0.56 x 0.5)."""
    out = {}
    for name in names:
        m = gf_mats.get(name)
        regs = shader_regs.get(m.get('fsh')) if m else None
        if not regs or not m.get('blend_enabled') or m.get('blend_dst') != 1:
            continue
        tc, tex = _pick_diffuse_texcoord(m, tex_dict)
        if not tc or not tex or tc['mapping'] != 2:
            continue
        c = tev.run(tev.program(regs, m), [(1.0, 1.0, 1.0, 1.0)] * 3)
        out[name] = max(0.0, min(1.0, c[3] * max(c[0], c[1], c[2])))
    return out


def _added_strengths(gf_mats, tex_dict, shader_regs, names, idle=None):
    """{name: strength 0..1} of the added parts (blended onto what is behind, ONE) read at their own coordinates: how
    bright the 3DS adds them, their combiner's colour times alpha with white textures, averaged over the idle motion
    (`idle`, parsed: some flicker). Added at full strength, Duskull's faint eye glow (0.05) was a bright pink swirl
    over its eye, and Pumpkaboo's and Dusknoir's glows likewise."""
    out = {}
    for name in names:
        m = gf_mats.get(name)
        regs = shader_regs.get(m.get('fsh')) if m else None
        if not regs or not m.get('blend_enabled') or m.get('blend_dst') != 1 or _special_material(m) is not None:
            continue
        tc, tex = _pick_diffuse_texcoord(m, tex_dict)
        if not tc or not tex or tc['mapping'] == 2:
            continue
        channels_of = ((idle or {}).get('constants') or {}).get(name) if m.get('constants') else None
        frames = range(int((idle or {}).get('frames') or 0) + 1) if channels_of else [None]
        total = 0.0
        for frame in frames:
            mat = m
            if frame is not None:
                ks = list(m['constants'])
                for index, channels in channels_of.items():
                    if 0 <= index < len(ks):
                        ks[index] = tuple(gfmotion.evaluate_track(channels[k], frame, ks[index][k]) for k in range(4))
                mat = dict(m, constants=ks)
            c = tev.run(tev.program(regs, mat), [(1.0, 1.0, 1.0, 1.0)] * 3)
            total += max(0.0, min(1.0, c[3] * max(c[0], c[1], c[2])))
        out[name] = total / len(frames)
    return out


def _flat_plan(gf, gf_mats, tex_dict, shader_regs):
    """The unblended materials with no texture of their own (every unit the blank DummyTex), whose colour is all their
    combiner's constants: baked as _bake_plan's are, whatever the generation, by name: (kind, 0, set()). Drawn as they
    were, they showed the blank texture, white: Golett's and Golurk's glowing eyes, cracks and hand spirals, yellow on
    the 3DS. Unlit unless the colour reads the diffuse light or the vertex colour (a rim light alone doesn't count)."""
    plan = {}
    used = {sm['name'] for mesh in gf['meshes'] for sm in mesh['submeshes'] if sm['positions'] and sm['triangles']}
    for name, m in gf_mats.items():
        regs = shader_regs.get(m.get('fsh'))
        units = m.get('tex_coords') or []
        if (name not in used or not regs or m.get('blend_enabled')
                or any(u['name'].lower() in tex_dict and not u['name'].lower().startswith('dummytex') for u in units)):
            continue
        rgb, _a = tev.depends(tev.program(regs, m))
        light = any(s == 1 or (s == 0 and part == 'rgb') for s, part in rgb)
        plan[name] = ('lit' if light else 'unlit', 0, set())
    return plan


def _bake_base(gf_mat, tex_dict, sets):
    """The coordinate set a material's bake is laid out over: the one its last textured unit reads (a mask, when
    there is one: what says where things are). None when no unit has a texture there."""
    units = gf_mat['tex_coords'][:3]
    for unit in reversed(units):
        tex = tex_dict.get(unit['name'].lower())
        if tex and unit['mapping'] == 0 and not unit['name'].lower().startswith('dummytex'):
            return _unit_set(unit, sets)
    # (only sphere maps, as Xurkitree's glow: the bake would be one colour all over, their average, where pasted on
    # as a picture the map still shows its hexagons)
    return None


def _average(tex, sphere=False):
    """A texture's average RGBA (0..1); a sphere map's over its disc (what it can show)"""
    w, h, px = tex['width'], tex['height'], tex['rgba_flipped']
    total, count = [0.0, 0.0, 0.0, 0.0], 0
    for y in range(0, h, max(1, h // 64)):
        for x in range(0, w, max(1, w // 64)):
            if sphere and ((x + 0.5) / w - 0.5) ** 2 + ((y + 0.5) / h - 0.5) ** 2 > 0.25:
                continue
            o = (y * w + x) * 4
            for k in range(4):
                total[k] += px[o + k]
            count += 1
    return tuple(t / (255.0 * max(count, 1)) for t in total)


def _unit_colours(gf_mat, tex_dict, u, v, base, sets, averages):
    """The three texture units' RGBA (0..1) at raw coordinates (u, v) of the base set, each through its own
    transform and wrap; a unit that reads another set, or the view (a sphere map), gives its texture's average."""
    units = gf_mat.get('tex_coords') or []
    out = []
    for k in range(3):
        tex = tex_dict.get(units[k]['name'].lower()) if k < len(units) else None
        if not tex:
            out.append((1.0, 1.0, 1.0, 1.0))
            continue
        reads = _unit_set(units[k], sets)
        if reads == base:
            out.append(_sample(tex, units[k], u, v))
        else:
            if k not in averages:
                averages[k] = _average(tex, sphere=reads is None)
            out.append(averages[k])
    return out


def _wrap_coord(t, mode):
    if mode == 2:
        return t - math.floor(t)
    if mode == 3:
        t = abs(t) % 2.0
        return 2.0 - t if t > 1.0 else t
    return 0.0 if t < 0.0 else 1.0 if t > 1.0 else t


_INV255 = tuple(i / 255.0 for i in range(256))


def _baked_texture(gf_mat, regs, tex_dict, max_size, base, sets):
    """The material's combiner result over its texture coordinates 0..1, as a decoded texture (_bake_plan), as big
    as its biggest texture (up to max_size)."""
    size = 8
    units = gf_mat.get('tex_coords') or []
    for unit in units:
        tex = tex_dict.get(unit['name'].lower())
        if tex:
            size = max(size, tex['width'], tex['height'])
    size = min(size, max_size)
    prog = tev.program(regs, gf_mat)
    fn = tev.compile_program(prog)
    solid = not gf_mat.get('blend_enabled') and not gf_mat.get('alpha_test')
    prim, fsec = _bake_light(gf_mat)

    # Prepare the 3 texture units once (constant average vs separable X/Y table vs rotated UV sampler)
    unit_info = []
    any_rotated = False
    for k in range(3):
        tex = tex_dict.get(units[k]['name'].lower()) if k < len(units) else None
        if not tex:
            unit_info.append(('const', (1.0, 1.0, 1.0, 1.0)))
            continue
        reads = _unit_set(units[k], sets)
        if reads != base:
            unit_info.append(('const', _average(tex, sphere=reads is None)))
            continue
        tc = units[k]
        w, h, tpx = tex['width'], tex['height'], tex['rgba_flipped']
        if abs(tc['rotation']) > 1e-6:
            any_rotated = True
            unit_info.append(('rot', tex, tc))
        else:
            sx, sy = tc['scale']
            tx, ty = tc['translation']
            wu, wv = tc['wrap_u'], tc['wrap_v']
            xs = [min(int(_wrap_coord(sx * ((x + 0.5) / size - tx), wu) * w), w - 1) * 4 for x in range(size)]
            ys = [min(int(_wrap_coord(sy * ((y + 0.5) / size - ty), wv) * h), h - 1) * w * 4 for y in range(size)]
            unit_info.append(('sep', tpx, xs, ys))

    px = bytearray(size * size * 4)
    inv255 = _INV255
    cache = {}
    get_cache = cache.get

    def eval_bytes(t0, t1, t2):
        c = fn(t0, t1, t2, prim, (1.0, 1.0, 1.0, 1.0), fsec)
        if solid:
            return bytes((int(round(c[0] * 255)), int(round(c[1] * 255)), int(round(c[2] * 255)), 255))
        return bytes((int(round(c[0] * 255)), int(round(c[1] * 255)), int(round(c[2] * 255)), int(round(c[3] * 255))))

    if not any_rotated:
        u0, u1, u2 = unit_info
        c0 = u0[1] if u0[0] == 'const' else None
        c1 = u1[1] if u1[0] == 'const' else None
        c2 = u2[1] if u2[0] == 'const' else None
        if c0 is not None and c1 is not None and c2 is not None:
            b = eval_bytes(c0, c1, c2)
            px[:] = b * (size * size)
            return {'name': gf_mat['name'] + 'Baked.tga', 'width': size, 'height': size, 'rgba_flipped': px}

        # Specialize for 1, 2, or 3 varying separable texture units with pixel-bytes memoization
        varying = [k for k, u in enumerate(unit_info) if u[0] == 'sep']
        if len(varying) == 1:
            vk = varying[0]
            _, tpx, xs, ys = unit_info[vk]
            vals = [c0, c1, c2]
            for y in range(size):
                yo = ys[y]
                row_o = y * size * 4
                for x in range(size):
                    so = yo + xs[x]
                    key = tpx[so:so + 4]
                    out_b = get_cache(key)
                    if out_b is None:
                        vals[vk] = (inv255[key[0]], inv255[key[1]], inv255[key[2]], inv255[key[3]])
                        out_b = cache[key] = eval_bytes(vals[0], vals[1], vals[2])
                    o = row_o + x * 4
                    px[o:o + 4] = out_b
        elif len(varying) == 2:
            ka, kb = varying
            _, tpxa, xsa, ysa = unit_info[ka]
            _, tpxb, xsb, ysb = unit_info[kb]
            vals = [c0, c1, c2]
            for y in range(size):
                yoa = ysa[y]; yob = ysb[y]
                row_o = y * size * 4
                for x in range(size):
                    soa = yoa + xsa[x]; sob = yob + xsb[x]
                    ba = tpxa[soa:soa + 4]; bb = tpxb[sob:sob + 4]
                    key = ba + bb
                    out_b = get_cache(key)
                    if out_b is None:
                        vals[ka] = (inv255[ba[0]], inv255[ba[1]], inv255[ba[2]], inv255[ba[3]])
                        vals[kb] = (inv255[bb[0]], inv255[bb[1]], inv255[bb[2]], inv255[bb[3]])
                        out_b = cache[key] = eval_bytes(vals[0], vals[1], vals[2])
                    o = row_o + x * 4
                    px[o:o + 4] = out_b
        else:
            _, tpx0, xs0, ys0 = u0
            _, tpx1, xs1, ys1 = u1
            _, tpx2, xs2, ys2 = u2
            for y in range(size):
                y0o = ys0[y]; y1o = ys1[y]; y2o = ys2[y]
                row_o = y * size * 4
                for x in range(size):
                    s0 = y0o + xs0[x]; s1 = y1o + xs1[x]; s2 = y2o + xs2[x]
                    b0 = tpx0[s0:s0 + 4]; b1 = tpx1[s1:s1 + 4]; b2 = tpx2[s2:s2 + 4]
                    key = b0 + b1 + b2
                    out_b = get_cache(key)
                    if out_b is None:
                        out_b = cache[key] = eval_bytes(
                            (inv255[b0[0]], inv255[b0[1]], inv255[b0[2]], inv255[b0[3]]),
                            (inv255[b1[0]], inv255[b1[1]], inv255[b1[2]], inv255[b1[3]]),
                            (inv255[b2[0]], inv255[b2[1]], inv255[b2[2]], inv255[b2[3]]),
                        )
                    o = row_o + x * 4
                    px[o:o + 4] = out_b
        return {'name': gf_mat['name'] + 'Baked.tga', 'width': size, 'height': size, 'rgba_flipped': px}

    averages = {}
    for y in range(size):            # (rows bottom up, as _sample reads them)
        v = (y + 0.5) / size
        row_o = y * size * 4
        for x in range(size):
            cols = _unit_colours(gf_mat, tex_dict, (x + 0.5) / size, v, base, sets, averages)
            o = row_o + x * 4
            px[o:o + 4] = eval_bytes(cols[0], cols[1], cols[2])
    return {'name': gf_mat['name'] + 'Baked.tga', 'width': size, 'height': size, 'rgba_flipped': px}


def _material_of(gf_mat, tex_dict, images, max_size, hideable=False, fire=False, baked=None, glow=None, strength=None):
    mat = _drawn_material(gf_mat, tex_dict, images, max_size, hideable, fire, baked, glow, strength)
    if hideable and not mat.is_translucent and mat.fragment_blending is None:
        # A part shown only in some motions is hidden by its material's alpha (_sample_animations), which a solid
        # material ignores: Marshadow's Zenith flames, line art times colours (_detailed_material), stood round it at
        # rest, the background showing through them in the Pokédex (pink there).
        mat.is_translucent = True
    return mat


def _drawn_material(gf_mat, tex_dict, images, max_size, hideable, fire, baked, glow, strength=None):
    if fire is not False:
        return _fire_core_material(gf_mat, tex_dict, images, max_size, hideable, only=None if fire is True else fire)
    if baked is None:
        special = _special_material(gf_mat, tex_dict, images, max_size)
        if special is not None:
            return special
    else:
        return _generic_material(gf_mat, tex_dict, images, max_size, hideable, baked)
    spots = _spots(gf_mat, tex_dict)
    if spots:
        return _spots_material(spots, images, max_size)
    outlined = _outlined(gf_mat, tex_dict)
    if outlined:
        return _outlined_material(outlined, images, max_size)
    detailed = _detailed(gf_mat, tex_dict)
    if detailed:
        return _detailed_material(detailed, images, max_size)
    if _multiplied(gf_mat):
        return _multiplied_material(gf_mat, tex_dict, images, max_size)
    return _generic_material(gf_mat, tex_dict, images, max_size, hideable, glow=glow, strength=strength)


def _generic_material(gf_mat, tex_dict, images, max_size, hideable, baked=None, glow=None, strength=None):
    """A material drawn from its first texture, or (baked: (kind, its shader's registers, the coordinate set it is
    laid out over, the sets its meshes have)) from its combiner's result baked into one (_bake_plan). `glow`: how
    strongly an added glow read through a sphere map is added (_glows); the map is read from the view (reflection)."""
    if baked:
        name = gf_mat['name'] + 'Baked.tga'
        tex = {'name': name} if name.lower() in images else _baked_texture(gf_mat, baked[1], tex_dict, max_size, *baked[2:])
        tc = None
        tex_dict = {}   # (no masks: the bake has them)
    else:
        tc, tex = _pick_diffuse_texcoord(gf_mat, tex_dict)
    layers = []
    alpha = 'opaque'
    tex_alpha = 'opaque'
    mat_alpha = 1.0
    diffuse = (1.0, 1.0, 1.0, 1.0)
    ambient = (0.5, 0.5, 0.5, 1.0)
    lighting = LightingModel.LIT

    # Detect emissive / fire / eye-glow materials (common on 3DS: Fire, Flame, Glow, Beam, Inc)
    if gf_mat:
        em = gf_mat.get('emission', (0.0, 0.0, 0.0, 0.0))
        mat_lo = gf_mat['name'].lower()
        # PROTO: 'emission'/'diffuse' were Constant0/Constant2; only added (glowing) parts are unlit
        if gf_mat.get('blend_dst') == 1 or 'fire' in mat_lo or 'flame' in mat_lo:
            lighting = LightingModel.UNLIT
        if baked:
            lighting = LightingModel.UNLIT if baked[0] == 'unlit' else LightingModel.LIT

    if tex:
        key = tex['name'].lower()
        if key not in images:
            images[key] = _make_ir_image(tex, 0x7000 + len(images), max_size)
        ir_img = images[key]
        tex_alpha = ALPHA_KIND.get((ir_img.name, ir_img.image_id), 'opaque')
        alpha = tex_alpha
        wrap_s = PICA_WRAP.get(tc['wrap_u'], WrapMode.REPEAT) if tc else WrapMode.REPEAT
        wrap_t = PICA_WRAP.get(tc['wrap_v'], WrapMode.REPEAT) if tc else WrapMode.REPEAT
        # Materials with neither alpha blending nor alpha testing (ALW shaders, e.g. Scraggy's eyes sharing
        # Eye1.tga with its iris, Malamar's BodyAUniran01) draw opaque on 3DS regardless of texture alpha.
        if gf_mat and not gf_mat.get('blend_enabled') and not gf_mat.get('alpha_test'):
            alpha = 'opaque'
        elif alpha == 'opaque' and gf_mat and gf_mat.get('alpha_test'):
            alpha = 'cut'
        if glow is not None:
            mat_alpha = glow
            wrap_s = wrap_t = WrapMode.CLAMP
        elif strength is not None:   # an added part, as bright as its combiner adds it (_added_strengths)
            mat_alpha = strength
        layers.append(IRTextureLayer(
            image=ir_img, coord_type=CoordType.REFLECTION if glow is not None else CoordType.UV, uv_index=0,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=wrap_s, wrap_t=wrap_t, repeat_s=1, repeat_t=1, interpolation=None,
            color_blend=LayerBlendMode.MIX,
            alpha_blend=LayerBlendMode.NONE if alpha == 'opaque' else LayerBlendMode.MULTIPLY,
            blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE, is_bump=False, combiner=None,
        ))

    iris_mask = _iris_mask(gf_mat, tex_dict) if layers else None
    fire_mask = _chandela_fire_mask(gf_mat, tex_dict) if (layers and not iris_mask) else None
    mask = iris_mask or fire_mask
    if mask:
        mtc, mtex = mask
        if fire_mask:
            mimg = _alpha_image(mtex, images, max_size)
            alpha = 'blend'
            lighting = LightingModel.UNLIT
        else:
            key = mtex['name'].lower() + '#alpha'
            if key not in images:
                px = bytearray(mtex['rgba_flipped'])
                px[0::4] = px[1::4] = px[2::4] = b'\xff' * (len(px) // 4)
                images[key] = _make_ir_image(dict(mtex, name=mtex['name'][:-4] + 'Alpha.tga', rgba_flipped=px),
                                             0x7000 + len(images), max_size)
            mimg = images[key]
        layers.append(IRTextureLayer(
            image=mimg, coord_type=CoordType.UV, uv_index=1,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=PICA_WRAP.get(mtc['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(mtc['wrap_v'], WrapMode.REPEAT),
            repeat_s=1, repeat_t=1, interpolation=None, color_blend=LayerBlendMode.PASS,
            alpha_blend=LayerBlendMode.MULTIPLY, blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE,
            is_bump=False, combiner=None,
        ))

    hole = _iris_hole(gf_mat, tex_dict) if layers and not fire_mask else None
    if hole:
        htc, htex = hole
        key = htex['name'].lower() + '#alpha'
        if key not in images:
            px = bytearray(htex['rgba_flipped'])
            px[0::4] = px[1::4] = px[2::4] = b'\xff' * (len(px) // 4)
            images[key] = _make_ir_image(dict(htex, name=htex['name'][:-4] + 'Alpha.tga', rgba_flipped=px),
                                         0x7000 + len(images), max_size)
        layers.append(IRTextureLayer(
            image=images[key], coord_type=CoordType.UV, uv_index=0,
            rotation=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), translation=(0.0, 0.0, 0.0),
            wrap_s=PICA_WRAP.get(htc['wrap_u'], WrapMode.REPEAT), wrap_t=PICA_WRAP.get(htc['wrap_v'], WrapMode.REPEAT),
            repeat_s=1, repeat_t=1, interpolation=None, color_blend=LayerBlendMode.PASS,
            alpha_blend=LayerBlendMode.MULTIPLY, blend_factor=1.0, lightmap_channel=LightmapChannel.DIFFUSE,
            is_bump=False, combiner=None,
        ))

    # Translucent shaders with opaque textures whose opacity comes from stage 4's constant alpha
    # (e.g. Avalugg's BodyAIce01 visor over its eyes, Bergmite, Zekrom, Kyurem, Genesect, Diancie).
    if (gf_mat and not baked and gf_mat.get('blend_enabled') and (gf_mat.get('blend_src'), gf_mat.get('blend_dst')) == (6, 7)
            and tex_alpha == 'opaque' and not mask and gf_mat.get('constants')):
        c4 = _stage_constant(gf_mat, 4)[3]
        if 0.0 < c4 < 0.99:
            mat_alpha = float(c4)
            alpha = 'blend'
            if layers:
                layers[0].alpha_blend = LayerBlendMode.NONE

    added = bool(gf_mat and gf_mat.get('blend_dst') == 1)
    is_blend = (alpha == 'blend') or (gf_mat and gf_mat.get('blend_enabled') and alpha != 'opaque') or added
    translucent = bool(is_blend or hideable)
    no_zwrite = bool(is_blend and gf_mat and gf_mat.get('blend_enabled') and not gf_mat.get('depth_write'))
    cut = None if translucent or alpha != 'cut' else FragmentBlending(
        effect=OutputBlendEffect.OPAQUE, source_factor=BlendFactor.ONE, dest_factor=BlendFactor.ZERO,
        alpha_test_threshold_0=4, alpha_test_threshold_1=7, alpha_test_op=0, depth_compare=3,
    )
    if added:
        cut = FragmentBlending(effect=OutputBlendEffect.ADDITIVE_ALPHA, source_factor=BlendFactor.SRC_ALPHA,
                               dest_factor=BlendFactor.ONE, alpha_test_threshold_0=4, alpha_test_threshold_1=7,
                               alpha_test_op=0, depth_compare=3)
    if cut is not None:
        cut.no_depth_update = no_zwrite
    mat = IRMaterial(
        diffuse_color=diffuse, ambient_color=ambient, specular_color=(1.0, 1.0, 1.0, 1.0),
        alpha=mat_alpha, shininess=50.0, color_source=ColorSource.MATERIAL, alpha_source=ColorSource.MATERIAL,
        lighting=lighting, enable_specular=False, is_translucent=translucent, texture_layers=layers,
        fragment_blending=cut,
    )
    mat.no_depth_update = no_zwrite
    return mat


def idle_box(slot_data):
    """The 3DS's own box around the model in its idle motion, (lowest, highest) in cm, from the model's data (the first
    file of its slot's ninth archive, the box's corners at 16 and 28), or None."""
    meta = slot_data.get('meta') or []
    if not meta or len(meta[0]) < 40:
        return None
    low = struct.unpack_from('<f', meta[0], 20)[0]
    high = struct.unpack_from('<f', meta[0], 32)[0]
    return (low, high) if math.isfinite(low) and math.isfinite(high) and high > low else None


def _stand_on_floor(gf, parsed_motions, box, log):
    """Raise a model its idle motion sinks into the floor (FLOOR_SUNK) onto it, in place: the bones on its root, every
    vertex, and its motions' keys of those bones' height, by how far its idle's box goes under. Returns the height in cm (0 for
    a model left as it is)."""
    if not box:
        return 0.0
    low, high = box
    bind_low = min((p[1] for m in gf['meshes'] for sm in m['submeshes'] if sm['triangles'] for p in sm['positions']),
                   default=0.0)
    if bind_low < -FLOOR_SLACK or low >= -FLOOR_SUNK * (high - low):
        return 0.0
    lift = -low
    # (the bones on the root: the game puts the root joint where the Pokémon stands, over its own place, so a raised
    # root came down again with everything on it)
    names = {b['name'] for b in gf['skeleton']}
    roots = {b['name'] for b in gf['skeleton'] if not b['parent'] or b['parent'] not in names or b['parent'] == b['name']}
    raised = {b['name'] for b in gf['skeleton'] if b['parent'] in roots and b['name'] not in roots} or roots
    for b in gf['skeleton']:
        if b['name'] in raised:
            x, y, z = b['translation']
            b['translation'] = (x, y + lift, z)
    for m in gf['meshes']:
        for sm in m['submeshes']:
            sm['positions'] = [(x, y + lift, z) for x, y, z in sm['positions']]
    for mot in parsed_motions.values():
        for name, mb in mot['bones'].items():
            if name in raised and mb['tracks'][7]:
                mb['tracks'][7] = [(f, v + lift, slope) for f, v, slope in mb['tracks'][7]]
    log('  raised %.1f cm onto the floor (its idle sank it to %.1f)' % (lift, low))
    return lift


def _prepare_skeleton(gf_skel):
    """Order bones parent-before-child and compute world/local/inverse-bind matrices in IR metres."""
    if not gf_skel:
        gf_skel = [{'name': 'Origin', 'parent': '', 'flags': 0,
                    'scale': (1.0, 1.0, 1.0), 'rotation': (0.0, 0.0, 0.0), 'translation': (0.0, 0.0, 0.0)}]
    by_name = {b['name']: i for i, b in enumerate(gf_skel)}
    children = [[] for _ in gf_skel]
    roots = []
    for i, b in enumerate(gf_skel):
        p = by_name.get(b['parent']) if b['parent'] else None
        if p is not None and p != i:
            children[p].append(i)
        else:
            roots.append(i)
    order = []
    visited = set()

    def walk(idx):
        if idx in visited:
            return
        visited.add(idx)
        order.append(idx)
        for c in children[idx]:
            walk(c)

    for r in roots:
        walk(r)
    for i in range(len(gf_skel)):
        walk(i)

    orig_to_pos = {orig: pos for pos, orig in enumerate(order)}
    unique_names = []
    taken = set()
    for pos, orig in enumerate(order):
        nm = gf_skel[orig]['name'] or ('Bone_%d' % pos)
        if nm in taken:
            nm = '%s.%d' % (nm, pos)
            while nm in taken:
                nm += '_'
        taken.add(nm)
        unique_names.append(nm)

    world_mats = {}
    bone_fields = []
    for pos, orig in enumerate(order):
        b = gf_skel[orig]
        p_orig = by_name.get(b['parent']) if b['parent'] else None
        if p_orig == orig:
            p_orig = None
        parent_pos = orig_to_pos[p_orig] if p_orig is not None else None
        local = trs_matrix(b['translation'], b['rotation'], b['scale'], UNIT)
        parent_world = world_mats[parent_pos] if parent_pos is not None else mat4.eye()
        world = mat4.mul(parent_world, local)
        world_mats[pos] = world
        t, r, s = take_apart(local)
        bone_fields.append(dict(
            name=unique_names[pos],
            parent_index=parent_pos,
            position=tuple(float(x) for x in t),
            rotation=tuple(float(x) for x in r),
            scale=tuple(float(x) for x in s),
            inverse_bind_matrix=as_list(mat4.inv(world)),
            flags=0,
            is_hidden=False,
            inherit_scale=ScaleInheritance.ALIGNED,
            ik_shrink=False,
            world_matrix=as_list(world),
            local_matrix=as_list(local),
            normalized_world_matrix=as_list(world),
            normalized_local_matrix=as_list(local),
            scale_correction=as_list(mat4.eye()),
            accumulated_scale=(1.0, 1.0, 1.0),
        ))
    return order, orig_to_pos, unique_names, bone_fields


def _undeform_normals(mesh, bones):
    """Turn a mesh's normals as the add-on's compose turns its points, so the game turns both back alike."""
    if not mesh.normals or not mesh.faces:
        return
    bw = mesh.bone_weights
    if bw and bw.type == SkinType.WEIGHTED and bw.assignments:
        from shared.Constants.hsd import JOBJ_SKELETON_ROOT
        from shared.helpers.math_shim import Matrix
        names = {b.name: i for i, b in enumerate(bones)}
        emap = compose_meshes._build_envelope_map(bw.assignments, names)
        v2e = emap['vertex_to_env']
        coord = compose_meshes._envelope_coord_system(mesh.parent_bone_index, bones, JOBJ_SKELETON_ROOT)
        world_cache = {}
        ibm_cache = {}
        inv3 = []
        for weight_list in emap['envelopes']:
            if coord is None and len(weight_list) == 1 and abs(weight_list[0][1] - 1.0) < 1e-6:
                bi = names.get(weight_list[0][0], 0)
                matrix = world_cache.get(bi)
                if matrix is None:
                    matrix = world_cache[bi] = Matrix(bones[bi].world_matrix)
            else:
                rows = [[0.0, 0.0, 0.0, 0.0], [0.0, 0.0, 0.0, 0.0], [0.0, 0.0, 0.0, 0.0], [0.0, 0.0, 0.0, 0.0]]
                for bname, weight in weight_list:
                    bi = names.get(bname, 0)
                    bwm = world_cache.get(bi)
                    if bwm is None:
                        bwm = world_cache[bi] = Matrix(bones[bi].world_matrix)
                    ibm = ibm_cache.get(bi)
                    if ibm is None:
                        ibm = ibm_cache[bi] = compose_meshes._get_invbind_matrix(bi, bones)
                    contrib = bwm @ ibm
                    for r in range(4):
                        rr = rows[r]; cr = contrib[r]
                        rr[0] += weight * cr[0]; rr[1] += weight * cr[1]
                        rr[2] += weight * cr[2]; rr[3] += weight * cr[3]
                matrix = Matrix(rows)
                if coord:
                    matrix = matrix @ coord
            try:
                inv = matrix.inverted()
                inv3.append((inv[0][0], inv[0][1], inv[0][2],
                             inv[1][0], inv[1][1], inv[1][2],
                             inv[2][0], inv[2][1], inv[2][2]))
            except (ValueError, ZeroDivisionError):
                inv3.append((1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0))
        ident3 = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
        n_inv = len(inv3)
        norms = mesh.normals
        turned = []
        append = turned.append
        sqrt = math.sqrt
        corner = 0
        for face in mesh.faces:
            for v in face:
                ei = v2e.get(v)
                a0, a1, a2, a3, a4, a5, a6, a7, a8 = inv3[ei] if (ei is not None and ei < n_inv) else ident3
                nx, ny, nz = norms[corner]
                tx = a0 * nx + a1 * ny + a2 * nz
                ty = a3 * nx + a4 * ny + a5 * nz
                tz = a6 * nx + a7 * ny + a8 * nz
                ln = sqrt(tx * tx + ty * ty + tz * tz)
                append((tx / ln, ty / ln, tz / ln) if ln > 1e-12 else (tx, ty, tz))
                corner += 1
        mesh.normals = turned
    elif bw and bw.type in (SkinType.SINGLE_BONE, SkinType.RIGID) and bones[mesh.parent_bone_index].world_matrix:
        inv = mat4.inv(bones[mesh.parent_bone_index].world_matrix)
        a0, a1, a2 = inv[0][0], inv[0][1], inv[0][2]
        a3, a4, a5 = inv[1][0], inv[1][1], inv[1][2]
        a6, a7, a8 = inv[2][0], inv[2][1], inv[2][2]
        norms = mesh.normals
        turned = []
        append = turned.append
        sqrt = math.sqrt
        corner = 0
        for face in mesh.faces:
            for _ in face:
                nx, ny, nz = norms[corner]
                tx = a0 * nx + a1 * ny + a2 * nz
                ty = a3 * nx + a4 * ny + a5 * nz
                tz = a6 * nx + a7 * ny + a8 * nz
                ln = sqrt(tx * tx + ty * ty + tz * tz)
                append((tx / ln, ty / ln, tz / ln) if ln > 1e-12 else (tx, ty, tz))
                corner += 1
        mesh.normals = turned


def _posed(gf_skel, order, bone_fields, motion, frame):
    """Each bone's skinning matrix (posed world @ inverse bind) at a frame of a parsed GFMotion, as the IR's bones
    hold them (metres), by position in `order`."""
    mot_bones = motion.get('bones', {}) if motion else {}
    world, skin = [], []
    for pos, orig in enumerate(order):
        b = gf_skel[orig]
        mb = mot_bones.get(b['name'])
        t, r = b['translation'], b['rotation']
        sc = _own_scale(gf_skel, orig, mot_bones, frame)
        if mb:
            tr = mb['tracks']
            if any(tr[3 + k] for k in range(3)):
                if mb['is_axis_angle']:
                    r = gfmotion.axis_angle_to_euler_xyz(*(gfmotion.evaluate_track(tr[3 + k], frame, 0.0) for k in range(3)))
                else:
                    r = tuple(gfmotion.evaluate_track(tr[3 + k], frame, r[k]) for k in range(3))
            t = tuple(gfmotion.evaluate_track(tr[6 + k], frame, t[k]) for k in range(3))
        local = trs_matrix(t, r, sc, UNIT)
        parent = bone_fields[pos]['parent_index']
        if parent is not None and _compensates_scale(b):   # (its parent's scale undone after where it sits)
            ps = _own_scale(gf_skel, order[parent], mot_bones, frame)
            local = mat4.mul(mat4.translation([t[0] * UNIT, t[1] * UNIT, t[2] * UNIT]),
                             mat4.scaling([1.0 / p if abs(p) > 1e-4 else 1.0 for p in ps]), mat4.euler(r), mat4.scaling(sc))
        w = mat4.mul(world[parent], local) if parent is not None else local
        world.append(w)
        skin.append(mat4.mul(w, bone_fields[pos]['inverse_bind_matrix']))
    return skin


def _portraits(gf, order, meshes, geometry, bone_fields, parsed_motions, slot_actions, portrait_cache=None,
               pose=None, faces=(), eyes=None, crop=None, mirror=False, only=None, body_eye_center=None):
    """The model's body and face pictures (portrait.render), posed as its idle animation's first frame shows it
    (meshes it hides there, such as closed eyes, are left out). Its face is what its Head bone carries.
    `pose`: (battle motion, frame, degrees turned, degrees tilted towards the viewer) to draw it in instead, with the
    eyes and mouth that motion gives it there (`faces`, _face_layers'), or another does (`eyes`: its motion and frame);
    `crop`, `mirror` and `only`: portrait.render's."""
    if portrait_cache is not None and 'posed' in portrait_cache:
        posed_entries = portrait_cache['posed']
        has_head = portrait_cache['has_head']
        eyes_elsewhere = portrait_cache['eyes_elsewhere']
    else:
        names = [b['name'] for b in bone_fields]
        index = {nm: i for i, nm in enumerate(names)}
        heads = [i for i, nm in enumerate(names) if nm.lower() == 'head'] or \
                [i for i, nm in enumerate(names) if 'head' in nm.lower() and 'skin' not in nm.lower()]
        eyes_elsewhere = False
        if not heads and index.get('Jaw') is not None and bone_fields[index['Jaw']]['parent_index'] is not None:
            face = bone_fields[index['Jaw']]['parent_index']
            eye_bones = set()
            for (mn, mat_name, _fields), m in zip(geometry, meshes):
                if 'eye' in (mat_name or '').lower():
                    bw = m.bone_weights
                    eye_bones |= ({index[bn] for _vi, lw in bw.assignments for bn, _w in lw if bn in index}
                                  if bw.type == SkinType.WEIGHTED else {index.get(bw.bone_name, m.parent_bone_index)})

            def under_face(i):
                while i is not None and i != face:
                    i = bone_fields[i]['parent_index']
                return i == face

            # (eyes on a bone the face hangs from are on the face's own body, as Cutiefly's are: its jaw is only its
            # proboscis, so the eyes frame it; Weezing's other head is a branch of its own)
            above_face, at = set(), bone_fields[face]['parent_index']
            while at is not None:
                above_face.add(at)
                at = bone_fields[at]['parent_index']
            if eye_bones and not any(under_face(i) or i in above_face for i in eye_bones):
                heads, eyes_elsewhere = [face], True
        head = names[heads[0]] if heads else None
        has_head = bool(head)
        limbs = set()
        if heads:
            chain, at = set(), bone_fields[heads[0]]['parent_index']
            while at is not None:
                chain.add(at)
                at = bone_fields[at]['parent_index']
            for i in range(len(bone_fields)):
                at = i
                while at is not None and at not in chain and at != heads[0]:
                    at = bone_fields[at]['parent_index']
                if at != i and at in chain and bone_fields[at]['parent_index'] is not None:
                    limbs.add(i)
        idle = slot_actions[0][1][0] if slot_actions and slot_actions[0][1] else None
        motion = parsed_motions.get(idle) if idle is not None else None
        frame = 0
        if pose is not None:
            motion, frame = parsed_motions[pose[0]], pose[1]
        skin_raw = _posed(gf['skeleton'], order, bone_fields, motion, frame)
        skin = [
            (s[0][0], s[0][1], s[0][2], s[0][3],
             s[1][0], s[1][1], s[1][2], s[1][3],
             s[2][0], s[2][1], s[2][2], s[2][3])
            for s in skin_raw
        ]
        shown = motion.get('visibility', {}) if motion else {}
        sqrt = math.sqrt
        posed_entries = []
        for gi, ((mn, mat_name, _fields), m) in enumerate(zip(geometry, meshes)):
            if shown.get(mn) and not shown[mn][min(frame, len(shown[mn]) - 1)]:
                continue
            bw = m.bone_weights
            if bw.type == SkinType.WEIGHTED:
                weights = [[] for _ in m.vertices]
                for vi, lw in bw.assignments:
                    weights[vi] = [(index[bn], w) for bn, w in lw if bn in index]
                vertices = []
                for v, lw in zip(m.vertices, weights):
                    if not lw:
                        vertices.append(tuple(v))
                    elif len(lw) == 1:
                        bi, w = lw[0]
                        sm = skin[bi]
                        vx, vy, vz = v
                        vertices.append(((sm[0] * vx + sm[1] * vy + sm[2] * vz + sm[3]) * w,
                                         (sm[4] * vx + sm[5] * vy + sm[6] * vz + sm[7]) * w,
                                         (sm[8] * vx + sm[9] * vy + sm[10] * vz + sm[11]) * w))
                    else:
                        vx, vy, vz = v
                        px = py = pz = 0.0
                        for bi, w in lw:
                            sm = skin[bi]
                            px += w * (sm[0] * vx + sm[1] * vy + sm[2] * vz + sm[3])
                            py += w * (sm[4] * vx + sm[5] * vy + sm[6] * vz + sm[7])
                            pz += w * (sm[8] * vx + sm[9] * vy + sm[10] * vz + sm[11])
                        vertices.append((px, py, pz))
                normals, corner = [], 0
                m_norms = m.normals
                for f in m.faces:
                    for vi in f:
                        n = m_norms[corner] if m_norms else (0.0, 0.0, 1.0)
                        lw = weights[vi]
                        if lw:
                            nx, ny, nz = n
                            if len(lw) == 1:
                                bi, w = lw[0]
                                sm = skin[bi]
                                qx = w * (sm[0] * nx + sm[1] * ny + sm[2] * nz)
                                qy = w * (sm[4] * nx + sm[5] * ny + sm[6] * nz)
                                qz = w * (sm[8] * nx + sm[9] * ny + sm[10] * nz)
                            else:
                                qx = qy = qz = 0.0
                                for bi, w in lw:
                                    sm = skin[bi]
                                    qx += w * (sm[0] * nx + sm[1] * ny + sm[2] * nz)
                                    qy += w * (sm[4] * nx + sm[5] * ny + sm[6] * nz)
                                    qz += w * (sm[8] * nx + sm[9] * ny + sm[10] * nz)
                            ln = sqrt(qx * qx + qy * qy + qz * qz)
                            n = (qx / ln, qy / ln, qz / ln) if ln > 1e-12 else (qx, qy, qz)
                        normals.append(n)
                        corner += 1
                head_bi = index[head] if head else -1
                on_head = [sum(w for bi, w in lw if bi == head_bi) if head else 0.0 for lw in weights]
                on_limbs = [sum(w for bi, w in lw if bi in limbs) for lw in weights]
            else:
                bi = index.get(bw.bone_name, m.parent_bone_index)
                sm = skin[bi]
                s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11 = sm
                vertices = [(s0 * vx + s1 * vy + s2 * vz + s3,
                             s4 * vx + s5 * vy + s6 * vz + s7,
                             s8 * vx + s9 * vy + s10 * vz + s11) for vx, vy, vz in m.vertices]
                m_norms = m.normals
                if m_norms:
                    normals = []
                    for nx, ny, nz in m_norms:
                        qx = s0 * nx + s1 * ny + s2 * nz
                        qy = s4 * nx + s5 * ny + s6 * nz
                        qz = s8 * nx + s9 * ny + s10 * nz
                        ln = sqrt(qx * qx + qy * qy + qz * qz)
                        normals.append((qx / ln, qy / ln, qz / ln) if ln > 1e-12 else (qx, qy, qz))
                else:
                    qx, qy, qz = s2, s6, s10
                    ln = sqrt(qx * qx + qy * qy + qz * qz)
                    nn = (qx / ln, qy / ln, qz / ln) if ln > 1e-12 else (qx, qy, qz)
                    normals = [nn] * sum(len(f) for f in m.faces)
                on_head = [1.0 if (head and names[bi] == head) else 0.0] * len(m.vertices)
                on_limbs = [1.0 if bi in limbs else 0.0] * len(m.vertices)
            posed_entries.append((gi, mat_name, vertices, normals, on_head, on_limbs))
        if portrait_cache is not None:
            portrait_cache['posed'] = posed_entries
            portrait_cache['has_head'] = has_head
            portrait_cache['eyes_elsewhere'] = eyes_elsewhere

    slid = {}   # (mesh id, layer) -> how far its face's texture is slid for the pose's expression
    if pose is not None:
        face_motion, face_frame = eyes or pose[:2]
        uv = parsed_motions[face_motion].get('uv') or {}
        for mesh_id, layers in _faces_moved(faces, lambda key, unit: uv.get(key, {}).get(unit), shifted=False):
            for layer, offset in layers:
                slid[mesh_id, layer] = offset(face_frame)

    def uvs_of(gi, layer):
        uvs, by = meshes[gi].uv_layers[layer].uvs, slid.get((geometry[gi][2]['id'], layer))
        if body_eye_center is not None and by is not None:
            # Reflect the open half of Crabrawler’s idle eye and its iris masks across the tile center.
            uvs = [(body_eye_center + abs(u - body_eye_center), v) for u, v in uvs]
        return [(u - by[0], v - by[1]) for u, v in uvs] if by and any(by) else uvs

    parts = []
    for gi, mat_name, vertices, normals, on_head, on_limbs in posed_entries:
        m = meshes[gi]
        mat = m.material
        layer = mat.texture_layers[0] if mat.texture_layers else None
        fb = mat.fragment_blending
        flat = None
        if fb is not None and fb.effect == OutputBlendEffect.INVISIBLE:   # draws nothing (_special_material)
            continue
        elif fb is not None and fb.depth_compare == 7:   # seen through what is in front (_special_material)
            kind, flat = 'through', tuple(int(c * 255) for c in mat.diffuse_color[:3]) + (int(mat.alpha * 255),)
        elif fb is not None and fb.effect == OutputBlendEffect.ADDITIVE_ALPHA:
            kind = 'add'
        elif fb is not None and fb.effect == OutputBlendEffect.MULTIPLY:
            kind = 'mul'
        elif ((layer is not None and layer.alpha_blend != LayerBlendMode.NONE) or mat.alpha < 0.999
              or (len(mat.texture_layers) > 1
                  and mat.texture_layers[1].color_blend not in (LayerBlendMode.ALPHA_MASK, LayerBlendMode.MULTIPLY))):
            kind = 'cut' if fb is not None else 'blend'
        else:
            kind = 'opaque'
        seen = mat.texture_layers[1] if len(mat.texture_layers) > 1 and len(m.uv_layers) > 1 else None
        parts.append(dict(vertices=vertices, faces=m.faces, normals=normals, uvs=uvs_of(gi, 0),
                          image=layer.image if layer else None,
                          wrap=(layer.wrap_s.value, layer.wrap_t.value) if layer else ('REPEAT', 'REPEAT'),
                          kind=kind, lit=mat.lighting == LightingModel.LIT, cull=m.cull_back, cull_front=m.cull_front, head=on_head,
                          eye='eye' in (mat_name or '').lower() and not eyes_elsewhere, limb=on_limbs,
                          mask=(seen.image, (seen.wrap_s.value, seen.wrap_t.value)) if seen else None,
                          mask_uvs=uvs_of(gi, 1) if seen else None,
                          mask_adds=bool(seen and seen.alpha_blend == LayerBlendMode.ADD),
                          mask_over=bool(seen and seen.color_blend == LayerBlendMode.ALPHA_MASK),
                          mask_times=bool(seen and seen.color_blend == LayerBlendMode.MULTIPLY),
                          tint=m.color_layers[0].colors if m.color_layers else None, flat=flat,
                          mat_color=mat.diffuse_color[:3], mat_alpha=mat.alpha))
    layout = portrait_cache.setdefault('layout', {}) if portrait_cache is not None else None
    turned, tilted = pose[2:] if pose is not None else (0.0, 0.0)
    return portrait.render(parts, has_head=has_head, layout_cache=layout, turned=turned, tilted=tilted, crop=crop, mirror=mirror,
                           only=only)


def _pictured_names(hidden, parsed_motions, pose_motions):
    """The meshes of `hidden` (shown by no motion the game plays) that one of `pose_motions` shows: the pictures' own."""
    motions = [parsed_motions[i] for i in pose_motions if i in parsed_motions]
    return {mn for mn in hidden if any(any(motion['visibility'].get(mn, ())) for motion in motions)}


def _menu_pictures(draw, posed, portrait_cache, log):
    """{'body': PNG, 'face': PNG} as `draw` (_portraits, of the model) makes them: posed by hand (`posed`, of
    poses.PICTURES), or as usual without that or where it can't be drawn. {} if neither can: the 3DS's own pictures stay."""
    if posed:   # (without the cache, which is the usual pose's)
        try:
            body, face = draw(pose=posed['face'], crop=posed['crop'], mirror=posed['mirror'], eyes=posed['eyes'],
                              only='face' if posed['body'] else None)
            if posed['body']:
                center = posed.get('body_eye_center')
                body = draw(pose=posed['body'], eyes=(0, 0) if center is not None else posed['eyes'],
                            only='body', body_eye_center=center)[0]
            return {'body': body, 'face': face}
        except Exception as error:
            log('  posed portraits: %s' % error)
    try:
        body, face = draw(portrait_cache=portrait_cache)
        return {'body': body, 'face': face}
    except Exception as error:
        log('  portraits: %s' % error)
        return {}


def _select_battle_motions(battle_blobs, mega=False):
    """Parse available skeletal battle motions from slot +4 and map Colosseum's 17 slots."""
    parsed = {}
    for idx, blob in enumerate(battle_blobs):
        if not blob:
            continue
        mot = gfmotion.read_gfmotion(blob)
        if mot and mot['frames'] > 0 and (mot['bones'] or mot['visibility']):
            parsed[idx] = mot

    def pick_slot(candidates):
        for c in candidates:
            if c in parsed and parsed[c]['bones']:
                return c
        for c in candidates:
            if c in parsed:
                return c
        return next(iter(parsed), None)

    slot_actions = []
    used_indices = []
    for kind, lists in SLOTS:
        chosen = [pick_slot(cands) for cands in lists] if lists else None
        if chosen and None in chosen:
            chosen = None
        slot_actions.append((kind, chosen))
        for idx in chosen or []:
            if idx not in used_indices:
                used_indices.append(idx)
    # Mega and Primal forms have a one-shot reveal in battle motion 7. Give it its own section after the
    # game's 17 (including the alternate idle at 16), without taking a move's slot or guessing a
    # substitute when the motion is missing. Both games use the section count to recognise it.
    if mega and 7 in parsed and parsed[7]['bones']:
        slot_actions.append((4, [7]))
        if 7 not in used_indices:
            used_indices.append(7)
    return parsed, slot_actions, used_indices


def _smooth(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def _hit_timeline(mot):
    """The motion's frame (fractional) for each frame of the hit reaction the game plays (HIT_MOTION, HIT_FRAMES): its
    frames up to its strongest pose (the most rotation away from its first frame, summed over its joints, in its first
    two thirds), at its own speed; then the rest of it: lingering, creeping on HIT_LINGER frames of it while rocking
    out of that pose and back (HIT_ROCK), then recovering at HIT_RECOVER_SPEED (the speed rising smoothly over HIT_RAMP
    frames), ending on its last frame. The recovery is faster where the flinch is too long to recover at that speed
    and still linger for a third of the frames. None where the motion is already as long, or doesn't move."""
    last = int(mot['frames'])
    if last + 1 >= HIT_FRAMES or last < 3:
        return None
    tracks = [d['tracks'][k] for d in mot['bones'].values() for k in (3, 4, 5) if d['tracks'][k]]

    def pose(f):
        return [gfmotion.evaluate_track(t, f, 0.0) for t in tracks]
    first = pose(0)
    peak = max(range(1, last * 2 // 3 + 1), key=lambda f: sum(abs(a - b) for a, b in zip(pose(f), first)))
    if sum(abs(a - b) for a, b in zip(pose(peak), first)) < 1e-3:
        return None
    steps, rest = HIT_FRAMES - 1 - peak, last - peak
    # how far the joints have turned since the strongest pose, every quarter frame on, and the frame for a distance;
    # each quarter frame counts for at least HIT_ROCK_FLOOR of the flinch's average turning, so where the flinch stands
    # still (or only moves the Pokémon, not its joints) the distance still grows with the frames and maps back to them
    grid = [peak + i / 4 for i in range(4 * rest + 1)]
    steps_turned, before = [], pose(peak)
    for f in grid[1:]:
        now = pose(f)
        steps_turned.append(sum(abs(a - b) for a, b in zip(now, before)))
        before = now
    floor = HIT_ROCK_FLOOR * (sum(steps_turned) / len(steps_turned) or 1.0)
    turned = [0.0]
    for t in steps_turned:
        turned.append(turned[-1] + max(t, floor))

    def frame_at(distance):
        i = bisect.bisect_left(turned, distance)
        if i <= 0:
            return grid[0]
        if i >= len(turned):
            return grid[-1]
        span = turned[i] - turned[i - 1]
        return grid[i - 1] + (grid[i] - grid[i - 1]) * ((distance - turned[i - 1]) / span if span else 0.0)

    def distance_at(f):
        i = min(int((f - peak) * 4), len(grid) - 2)
        return turned[i] + (turned[i + 1] - turned[i]) * ((f - grid[i]) * 4)
    linger = min(HIT_LINGER, rest / 4)
    recover = min(round((rest - linger) / HIT_RECOVER_SPEED + HIT_RAMP / 2), steps * 2 // 3)
    lingering = steps - recover
    creep = linger / lingering
    # the recovery's speed is half up as the lingering ends
    rise = [_smooth((s - (lingering - HIT_RAMP / 2)) / HIT_RAMP) for s in range(1, steps + 1)]
    fast = creep + (rest - creep * steps) / sum(rise)
    # the rocking: out of the strongest pose by `reach` of joint turning and back, about each HIT_ROCK_PERIOD frames,
    # which turns them 2 * reach a period: HIT_ROCK of the recovery's turning a frame. It ends at its furthest, as the
    # recovery picks up speed, and that last reach out is let go of over the recovery, so the one carries on the other.
    recovery = (turned[-1] - distance_at(peak + linger)) / max(1, recover)
    reach = min(HIT_ROCK * recovery * HIT_ROCK_PERIOD / 2, turned[-1] / 2)
    period = lingering / (max(1, round(lingering / HIT_ROCK_PERIOD - 0.5)) + 0.5)
    held = reach * math.exp(-lingering / HIT_ROCK_FADE)
    timeline, at = [float(f) for f in range(peak + 1)], float(peak)
    for s, h in zip(range(1, steps + 1), rise):
        at += creep + (fast - creep) * h
        if s <= lingering:
            rock = reach * math.exp(-s / HIT_ROCK_FADE) * (1 - math.cos(2 * math.pi * s / period)) / 2
        else:
            rock = held * (1 - _smooth((s - lingering) / (steps - lingering)))
        timeline.append(min(frame_at(distance_at(at) + rock), float(last)) if rock > 0 else at)
    timeline[-1] = float(last)
    return timeline


def _sample_animations(gf_skel, order, bone_fields, unique_names, parsed_motions, used_indices, geometry, hideable,
                       hit_motion=None):
    """Sample all chosen GFMotion clips at 30 fps into IRBoneTrack & IRMaterialTrack lists. `hit_motion`, the index of
    the motion the hit reaction plays, is played drawn out (_hit_timeline)."""
    # Pre-check which bones/channels move across any animation
    curves = []  # (mot_idx, pos, series)
    lengths = {}
    timelines = {}   # mot_idx: the motion's frame for each frame sampled
    eval_tl = gfmotion.evaluate_timeline
    aa_to_euler = gfmotion.axis_angle_to_euler_xyz
    sin = math.sin
    pi = math.pi
    two_pi = 2.0 * pi
    unit = UNIT
    for mot_idx in used_indices:
        mot = parsed_motions[mot_idx]
        frames = max(2, int(mot['frames']) + 1)
        timeline = _hit_timeline(mot) if mot_idx == hit_motion else None
        tl = timeline or [float(f) for f in range(frames)]
        timelines[mot_idx] = tl
        frames = len(tl)
        lengths[mot_idx] = frames
        mot_bones = mot['bones']
        parent_scales = {}
        for pos, orig in enumerate(order):
            b = gf_skel[orig]
            mb = mot_bones.get(b['name'])
            parent = bone_fields[pos]['parent_index']
            # a bone that compensates its parent's scale: the parent's, whenever the motion scales it
            undo = None
            if parent is not None and _compensates_scale(b):
                pb = mot_bones.get(gf_skel[order[parent]]['name'])
                if pb and (pb['tracks'][0] or pb['tracks'][1] or pb['tracks'][2]):
                    undo = order[parent]
            if not mb and undo is None:
                continue
            if not mb:
                mb = {'is_axis_angle': False, 'tracks': [[] for _ in range(9)]}
            tracks = mb['tracks']
            is_aa = mb['is_axis_angle']
            rx0, ry0, rz0 = b['rotation']
            tx0, ty0, tz0 = b['translation']
            sx0, sy0, sz0 = b['scale']
            has_rot = bool(tracks[3] or tracks[4] or tracks[5])
            sxs = eval_tl(tracks[0], tl, sx0)
            sys_ = eval_tl(tracks[1], tl, sy0)
            szs = eval_tl(tracks[2], tl, sz0)
            if undo is not None:
                ps = parent_scales.get(undo)
                if ps is None:
                    pb_skel = gf_skel[undo]
                    pb_mot = mot_bones.get(pb_skel['name'])
                    psx0, psy0, psz0 = pb_skel['scale']
                    if pb_mot:
                        pt = pb_mot['tracks']
                        ps = (eval_tl(pt[0], tl, psx0), eval_tl(pt[1], tl, psy0), eval_tl(pt[2], tl, psz0))
                    else:
                        ps = ([psx0] * frames, [psy0] * frames, [psz0] * frames)
                    parent_scales[undo] = ps
                psx, psy, psz = ps
                sxs = [s / p if abs(p) > 1e-4 else s for s, p in zip(sxs, psx)]
                sys_ = [s / p if abs(p) > 1e-4 else s for s, p in zip(sys_, psy)]
                szs = [s / p if abs(p) > 1e-4 else s for s, p in zip(szs, psz)]
            if has_rot:
                if is_aa:
                    axs = eval_tl(tracks[3], tl, 0.0)
                    ays = eval_tl(tracks[4], tl, 0.0)
                    azs = eval_tl(tracks[5], tl, 0.0)
                    rxs = [0.0] * frames
                    rys = [0.0] * frames
                    rzs = [0.0] * frames
                    for i in range(frames):
                        rxs[i], rys[i], rzs[i] = aa_to_euler(axs[i], ays[i], azs[i])
                else:
                    rxs = eval_tl(tracks[3], tl, rx0)
                    rys = eval_tl(tracks[4], tl, ry0)
                    rzs = eval_tl(tracks[5], tl, rz0)
            else:
                rxs = [rx0] * frames
                rys = [ry0] * frames
                rzs = [rz0] * frames
            txs = eval_tl(tracks[6], tl, tx0)
            tys = eval_tl(tracks[7], tl, ty0)
            tzs = eval_tl(tracks[8], tl, tz0)

            loc0 = []; loc1 = []; loc2 = []
            rot0 = []; rot1 = []; rot2 = []
            scl0 = []; scl1 = []; scl2 = []
            p0, p1, p2 = bone_fields[pos]['rotation']
            for i in range(frames):
                sx = sxs[i]; sy = sys_[i]; sz = szs[i]
                rx = rxs[i]; ry = rys[i]; rz = rzs[i]
                tx = txs[i]; ty = tys[i]; tz = tzs[i]
                if sx > 1e-12 and sy > 1e-12 and sz > 1e-12 and abs(sin(ry)) < 0.999:
                    loc0.append(tx * unit); loc1.append(ty * unit); loc2.append(tz * unit)
                    scl0.append(float(sx)); scl1.append(float(sy)); scl2.append(float(sz))
                    a0 = rx + two_pi * round((p0 - rx) / two_pi)
                    a1 = ry + two_pi * round((p1 - ry) / two_pi)
                    a2 = rz + two_pi * round((p2 - rz) / two_pi)
                    bx = rx + pi; by = pi - ry; bz = rz + pi
                    b0 = bx + two_pi * round((p0 - bx) / two_pi)
                    b1 = by + two_pi * round((p1 - by) / two_pi)
                    b2 = bz + two_pi * round((p2 - bz) / two_pi)
                    da = (a0 - p0) ** 2 + (a1 - p1) ** 2 + (a2 - p2) ** 2
                    db = (b0 - p0) ** 2 + (b1 - p1) ** 2 + (b2 - p2) ** 2
                    if db < da:
                        p0, p1, p2 = b0, b1, b2
                    else:
                        p0, p1, p2 = a0, a1, a2
                    rot0.append(p0); rot1.append(p1); rot2.append(p2)
                else:
                    m = trs_matrix((tx, ty, tz), (rx, ry, rz), (sx, sy, sz), unit)
                    tt, rr, ss = take_apart(m, (p0, p1, p2))
                    p0, p1, p2 = float(rr[0]), float(rr[1]), float(rr[2])
                    loc0.append(float(tt[0])); loc1.append(float(tt[1])); loc2.append(float(tt[2]))
                    rot0.append(p0); rot1.append(p1); rot2.append(p2)
                    scl0.append(float(ss[0])); scl1.append(float(ss[1])); scl2.append(float(ss[2]))
            series = {'location': [loc0, loc1, loc2], 'rotation': [rot0, rot1, rot2], 'scale': [scl0, scl1, scl2]}
            curves.append((mot_idx, pos, series))

    rests = {'rotation': 'rotation', 'location': 'position', 'scale': 'scale'}
    keys = {}
    for mot_idx, pos, series in curves:
        bf = bone_fields[pos]
        for kind in rests:
            for k in range(3):
                keys[(mot_idx, pos, kind, k)] = channel_keys(series[kind][k], TOLERANCE[kind], bf[rests[kind]][k])
    needed = {(pos, kind, k) for (_, pos, kind, k), kf in keys.items() if kf}

    # Ensure every bone/channel animated by ANY clip is keyed in ALL clips so transitions reset cleanly
    sampled = {mot_idx: [] for mot_idx in used_indices}
    by_mot_pos = {(mot_idx, pos): series for mot_idx, pos, series in curves}
    animated_positions = sorted({pos for pos, _, _ in needed})
    for mot_idx in used_indices:
        frames = lengths[mot_idx]
        for pos in animated_positions:
            bf = bone_fields[pos]
            series = by_mot_pos.get((mot_idx, pos))
            made_keys = {}
            for kind in rests:
                ch_list = []
                for k in range(3):
                    if series is not None:
                        kf = keys.get((mot_idx, pos, kind, k))
                        if not kf and (pos, kind, k) in needed:
                            kf = channel_keys(series[kind][k], TOLERANCE[kind], bf[rests[kind]][k], True)
                    elif (pos, kind, k) in needed:
                        rest_val = float(bf[rests[kind]][k])
                        kf = [
                            IRKeyframe(frame=0.0, value=rest_val, interpolation=Interpolation.LINEAR),
                            IRKeyframe(frame=float(frames - 1), value=rest_val, interpolation=Interpolation.LINEAR),
                        ]
                    else:
                        kf = []
                    ch_list.append(kf or [])
                made_keys[kind] = ch_list
            if not any(made_keys['rotation'] + made_keys['location'] + made_keys['scale']):
                continue
            sampled[mot_idx].append(IRBoneTrack(
                bone_name=unique_names[pos],
                bone_index=pos,
                rotation=made_keys['rotation'],
                location=made_keys['location'],
                scale=made_keys['scale'],
                rest_local_matrix=bf['local_matrix'],
                rest_rotation=bf['rotation'],
                rest_position=bf['position'],
                rest_scale=bf['scale'],
                end_frame=float(frames - 1),
            ))

    _put_away(sampled, used_indices, parsed_motions, lengths, geometry, bone_fields, unique_names)

    # Material visibility tracks (alpha 0 = shown, 1/255 = hidden per HSD MObjUpdateFunc)
    mat_tracks = {}
    for mot_idx in used_indices:
        mot = parsed_motions[mot_idx]
        frames = lengths[mot_idx]
        vis_map = mot['visibility']
        loop = mot_idx in IDLE_SLOTS
        tracks = []
        for mesh_name, _mat_name, fields in geometry:
            if mesh_name not in hideable:
                continue
            vis = vis_map.get(mesh_name)
            if vis:
                vals = [1.0 if vis[min(int(f), len(vis) - 1)] else 0.0 for f in timelines[mot_idx]]
            else:
                vals = [1.0] * frames
            alpha = [
                IRKeyframe(frame=float(f), value=(1.0 - vals[f]) / 255.0, interpolation=Interpolation.LINEAR)
                for f in thin(vals, 0.01)
            ]
            tracks.append(IRMaterialTrack(material_mesh_name=fields['id'], alpha=alpha, loop=loop))
        mat_tracks[mot_idx] = tracks

    return sampled, mat_tracks, lengths, timelines


# The scale of a joint whose parts a motion never shows (_put_away)
PUT_AWAY = 0.01


def _put_away(sampled, used_indices, parsed_motions, lengths, geometry, bone_fields, unique_names):
    """Shrinks into the body what a motion hides from its first frame to its last: Snivy's vines, put away but for an
    attack, two joints of which the 3DS leaves 527 m off meanwhile. Nothing draws them, but the games measure a Pokémon
    by every point of its model, so the Strategy Memo looked past Snivy, and battles filmed it as one of the biggest.
    Their joints, which move nothing else, stay where they are at rest in that motion, small; their own in the others."""
    parents = [bf['parent_index'] for bf in bone_fields]
    place = {name: pos for pos, name in enumerate(unique_names)}
    moves = [set() for _ in bone_fields]   # the meshes each joint or one under it moves
    for mesh_name, _mat_name, fields in geometry:
        weights = fields['bone_weights']
        names = {weights.bone_name} if weights.assignments is None else {n for _, ws in weights.assignments for n, w in ws if w}
        at = {place[n] for n in names if n in place}
        if weights.assignments is None and not at and fields.get('parent_bone_index') is not None:
            at = {fields['parent_bone_index']}
        for pos in at:
            while pos is not None and pos >= 0:
                moves[pos].add(mesh_name)
                pos = parents[pos]
    away, under = {}, {}
    for mot_idx in used_indices:
        hides = {name for name, shown in parsed_motions[mot_idx]['visibility'].items() if shown and not any(shown)}
        only = [bool(m) and m <= hides for m in moves]
        away[mot_idx] = {pos for pos, yes in enumerate(only)
                         if yes and parents[pos] is not None and parents[pos] >= 0 and not only[parents[pos]]}
        under[mot_idx] = {pos for pos, yes in enumerate(only) if yes}
    for pos in sorted(set().union(*away.values())):
        bf = bone_fields[pos]
        for mot_idx in used_indices:
            track = next((t for t in sampled[mot_idx] if t.bone_index == pos), None)
            end = float(lengths[mot_idx] - 1)
            if track is None:
                track = IRBoneTrack(bone_name=unique_names[pos], bone_index=pos, rotation=[[], [], []], location=[[], [], []],
                                    scale=[[], [], []], rest_local_matrix=bf['local_matrix'], rest_rotation=bf['rotation'],
                                    rest_position=bf['position'], rest_scale=bf['scale'], end_frame=end)
                sampled[mot_idx].append(track)
            scale = list(track.scale)
            for k in range(3):
                if pos in away[mot_idx] or not scale[k]:
                    value = float(bf['scale'][k]) * (PUT_AWAY if pos in away[mot_idx] else 1.0)
                    scale[k] = [IRKeyframe(frame=f, value=value, interpolation=Interpolation.LINEAR) for f in (0.0, end)]
            track.scale = scale

    for mot_idx in used_indices:
        for track in sampled[mot_idx]:
            if track.bone_index in under[mot_idx]:
                rest = bone_fields[track.bone_index]['position']
                track.location = [[IRKeyframe(frame=k.frame, value=float(rest[c]), interpolation=Interpolation.LINEAR)
                                   for k in keys[:1] + keys[-1:]] for c, keys in enumerate(track.location)]


def _face_layers(geometry, gf_mats, tex_dict, battle_blobs):
    """The texture layers of the face, by mesh: [(mesh id, [(layer, unit, key, mirrored)])], those the face tables
    (FACE_TABLES, MOUTH_TABLE) walk. A layer is the eye's or mouth's texture (layer 0) or an iris's mask (layer 1: the
    eye's open part, which moves with the eye, so the pupil shows where the eye is open), as _material_of makes them;
    `unit` its 3DS texture coordinate and `key` the material whose tracks move it (an eye's own iris moves by the eye's:
    _iris_eyes). Returns the face tables' tracks too, as {material: {unit: channels}} each, for the blinks."""
    tables = []
    for index in FACE_TABLES + (MOUTH_TABLE,):
        blob = battle_blobs[index] if index < len(battle_blobs) else None
        motion = gfmotion.read_gfmotion(blob) if blob else None
        tables.append(motion['uv'] if motion and motion['uv'] else {})
    if not any(tables):
        return [], []
    out = []
    for mesh_name, mat_name, fields in geometry:
        gf_mat = gf_mats.get(mat_name)
        if not gf_mat or fields.get('color_layers') or _special_material(gf_mat) is not None:
            continue
        tc, tex = _pick_diffuse_texcoord(gf_mat, tex_dict)
        detailed = _detailed(gf_mat, tex_dict)
        if detailed:   # (Marshadow's mouth: its second texture moves, the first is blank)
            (tc, tex), lines = detailed
        if not tex:
            continue
        units = [tc]
        if detailed and detailed[1]:
            units.append(detailed[1][0])
        if _iris_mask(gf_mat, tex_dict):
            units.append(gf_mat['tex_coords'][2])
        if _iris_hole(gf_mat, tex_dict):   # (the pupil's hole: it moves with the iris's colour)
            units.append(gf_mat['tex_coords'][1])
        layers = []
        key = gf_mat.get('faces_of', mat_name)
        for layer, unit in enumerate(units):
            if not any(unit['unit'] in t.get(key, {}) for t in tables):
                continue
            # A layer mirrored up and down (Morelull's eyes): HSD adds its V scale over its repeat (1 here) to a
            # mirrored layer's V translation (MakeTextureMtx), and the exporter takes that into the layer's own
            # translation but not into an animation's keys, so whenever an animation held the face the sheet moved its
            # whole height, which the mirrored wrap shows upside down: Morelull's eyes rested squeezed shut (the
            # sheet's bottom row for its top one), and its blinks opened them. The keys carry it here instead.
            mirrored = 1.0 if PICA_WRAP.get(unit['wrap_v']) == WrapMode.MIRROR else 0.0
            layers.append((layer, unit, key, mirrored))
        if layers:
            out.append((fields['id'], layers))
    return out, tables[:len(FACE_TABLES)]


def _cell_value(kfs, frame, rest):
    """A face track's value at `frame`: its last key's at or before it. The sheets' cells are keyed a frame or two
    apart, and what lies between two keys is no cell (the curve between them drifts off it), so a cell holds until
    the next key."""
    if not kfs:
        return rest
    value = kfs[0][1]
    for f, v, _ in kfs:
        if f > frame + 1e-6:
            break
        value = v
    return value


def _face_offset(unit, channels, frame, mirrored):
    """Where a face layer reads its sheet at `frame` of the tracks `channels` (None: where it rests), as the HSD
    texture translation T: the model's UVs already read each texture where the idle puts it (_idle_materials), and T,
    read at UV - T, is scale * (translation at that frame - translation at rest), as u' = scale * (u - t)."""
    if channels is None or frame is None:
        return (0.0, mirrored)
    d = [_cell_value(channels[3 + k], frame, unit['translation'][k]) - unit['translation'][k] for k in range(2)]
    u, v = (0.0 if abs(v) < 1e-6 else unit['scale'][k] * v for k, v in enumerate(d))
    return (u, v + mirrored)


def _faces_moved(faces, channels_of, hold=False, shifted=True):
    """The face layers channels_of(key, unit index) gives tracks for, as (mesh id, [(layer, offset(frame))]); `hold`
    keeps the others too, where they rest. `shifted`: with a mirrored layer's shift (_face_layers), which the game's texture
    matrices need; the menu pictures read the sheet without them."""
    out = []
    for mesh_id, layers in faces:
        moved = []
        for layer, unit, key, mirrored in layers:
            channels = channels_of(key, unit['unit'])
            if channels is None and not hold:
                continue
            moved.append((layer, lambda frame, unit=unit, channels=channels, mirrored=mirrored if shifted else 0.0:
                          _face_offset(unit, channels, frame, mirrored)))
        if moved:
            out.append((mesh_id, moved))
    return out


def _expression_keys(timeline):
    """keys_of for _face_tracks over a body motion: the layer's place at each frame sampled (`timeline`, the motion's
    frame for each), where it changes, and at the end."""
    def keys_of(offset):
        keys = []
        for i, f in enumerate(timeline):
            at = offset(f)
            if not keys or keys[-1][1] != at:
                keys.append((i, at))
        if keys[-1][0] != len(timeline) - 1:
            keys.append((len(timeline) - 1, keys[-1][1]))
        return keys
    return keys_of


def _uv_keys(values):
    """Constant keys for (frame, value) pairs: an expression sheet's cells, not a slide between them. Always two or more
    (HSD writes no track of one key)."""
    if len(values) == 1:
        values = values + [(values[0][0] + 1, values[0][1])]
    return [IRKeyframe(frame=float(f), value=float(v), interpolation=Interpolation.CONSTANT) for f, v in values]


def _face_tracks(faces, keys_of, loop):
    """IRMaterialTracks moving each face layer: keys_of(offset) gives (frame, (u, v)) pairs."""
    tracks = []
    for mesh_id, layers in faces:
        uv = []
        for layer, offset in layers:
            keys = keys_of(offset)
            uv.append(IRTextureUVTrack(texture_index=layer, translation_u=_uv_keys([(f, o[0]) for f, o in keys]),
                                       translation_v=_uv_keys([(f, o[1]) for f, o in keys])))
        tracks.append(IRMaterialTrack(material_mesh_name=mesh_id, texture_uv_tracks=uv, loop=loop))
    return tracks


def _merged(tracks):
    """Combine each mesh’s visibility, tint and texture animation into one material track."""
    out = {}
    for t in tracks:
        if t.material_mesh_name in out:
            first = out[t.material_mesh_name]
            for attr in ('alpha', 'diffuse_r', 'diffuse_g', 'diffuse_b'):
                if not getattr(first, attr):
                    setattr(first, attr, getattr(t, attr))
            first.texture_uv_tracks = first.texture_uv_tracks + t.texture_uv_tracks
        else:
            out[t.material_mesh_name] = copy.copy(t)
    return list(out.values())


def _clone_bone_fields(bone_fields):
    out = []
    for bf in bone_fields:
        c = dict(bf)
        for k in ('inverse_bind_matrix', 'world_matrix', 'local_matrix',
                  'normalized_world_matrix', 'normalized_local_matrix', 'scale_correction'):
            m = c.get(k)
            if m is not None:
                c[k] = [row[:] for row in m]
        out.append(c)
    return out


def _clone_sampled(sampled):
    out = {}
    for mot_idx, tracks in sampled.items():
        clones = []
        for tr in tracks:
            c = copy.copy(tr)
            if c.rest_local_matrix is not None:
                c.rest_local_matrix = [row[:] for row in c.rest_local_matrix]
            clones.append(c)
        out[mot_idx] = clones
    return out


def build(model_data, tex_blobs, battle_blobs, name, max_texture=256, log=print, reuse=None, portraits=None, shader_regs=None,
          smoke_regs=None, idle_box=None, shiny_constants=None, mega=False, posed=None, pose_motions=()):
    """Build a Colosseum .pkx from GFModel bytes, texture pack blobs, and battle motion blobs.

    Returns (pkx_bytes, made_cache) where `made_cache` can be passed as `reuse=` when converting
    the matching shiny variant (3DS shiny Pokémon share 100% of geometry, skeleton, and motions).
    `portraits`, a dict, gets the model's menu pictures drawn from it (portrait.py): 'body' and 'face' PNGs.
    `shader_regs`: its shaders' registers (tev.shaders), for the materials drawn from their combiner (_bake_plan).
    `smoke_regs`: the same, for its smoke's colour (_stencil_fires) and its untextured materials (_flat_plan), whatever
    its generation.
    `idle_box`: the 3DS's box around its idle (idle_box(slot_data)), which raises a model its idle sinks into the floor
    (_stand_on_floor).
    `shiny_constants`: a shiny's colours that aren't in its textures (_shiny_materials).
    `posed`: how its menu pictures are posed (poses.PICTURES), where not as usual.
    `pose_motions`: the battle motions its pictures and its shiny's are posed in. A part only those show (Heatmor's
    tongue, out in a motion the game never plays) is drawn in the pictures, and left out of the model.
    """
    gf = reuse['gf'] if reuse else gfmodel.read_gfmodel(model_data)
    gf_mats = {m['name']: m for m in gf['materials']}
    if not reuse:
        _window_cores(gf, gf_mats)
    tex_dict = _decode_texture_pack(tex_blobs)

    if reuse:
        order = reuse['order']
        orig_to_pos = reuse['orig_to_pos']
        unique_names = reuse['unique_names']
        bone_fields = _clone_bone_fields(reuse['bone_fields'])
        parsed_motions = reuse['parsed_motions']
        slot_actions = reuse['slot_actions']
        gf_mats = _iris_eyes(_shiny_materials(_idle_materials(gf_mats, parsed_motions, slot_actions), shiny_constants), tex_dict,
                             smoke_regs)
        used_indices = reuse['used_indices']
        hideable = reuse['hideable']
        geometry = reuse['geometry']
        pictured = reuse['pictured']
        sampled = _clone_sampled(reuse['sampled'])
        mat_tracks = reuse['mat_tracks']
        lengths = reuse['lengths']
        timelines = reuse['timelines']
        plan = reuse['plan']
        fire_layers = reuse['fire_layers']
        soft_masks = reuse['soft_masks']
        extra_layers = reuse['extra_layers']
        curves = reuse['curves']
        gf_mats.update(reuse['lit_effects'])
        portrait_cache = reuse.get('portrait_cache')
    else:
        portrait_cache = {} if portraits is not None else None
        parsed_motions, slot_actions, used_indices = _select_battle_motions(battle_blobs, mega)
        effect = _idle_effect(battle_blobs)
        if effect:
            for idx in used_indices:
                if idx in IDLE_SLOTS:
                    parsed_motions[idx] = _effect_idle(parsed_motions[idx], effect)
        _stand_on_floor(gf, parsed_motions, idle_box, log)
        order, orig_to_pos, unique_names, bone_fields = _prepare_skeleton(gf['skeleton'])
        gf_mats = _iris_eyes(_shiny_materials(_idle_materials(gf_mats, parsed_motions, slot_actions), shiny_constants), tex_dict,
                             smoke_regs)
        curves = _effect_colours(gf_mats, effect, tex_dict, smoke_regs or shader_regs or {})
        lit_effects = {}
        for mat, channels in curves.items():
            if 'alpha' in channels and _draws_nothing(gf_mats[mat]):
                # A glow can be off in frame zero. Build it at peak intensity
                # and let its animation control visibility.
                m = gf_mats[mat]
                ks = list(m['constants'])
                for index, keys in effect['constants'][mat].items():
                    if 0 <= index < len(ks) and keys[3]:
                        ks[index] = ks[index][:3] + (max(v for _, v, _ in keys[3]),)
                lit_effects[mat] = dict(m, constants=ks)
        gf_mats.update(lit_effects)
        if not used_indices:
            # Create a minimal 2-frame static idle animation if a model has no motions
            parsed_motions = {0: {'frames': 1, 'loop': True, 'bones': {}, 'visibility': {}}}
            used_indices = [0]
            slot_actions = [(kind, [0] if lists else None) for kind, lists in SLOTS]

        # Classify mesh visibility across all used battle animations
        always_hidden = set()
        hideable = set()
        all_mesh_names = {m['name'] for m in gf['meshes']}
        for mn in all_mesh_names:
            seen_true = False
            seen_false = False
            for mot_idx in used_indices:
                vis = parsed_motions[mot_idx]['visibility'].get(mn)
                if not vis:
                    seen_true = True
                else:
                    if any(vis):
                        seen_true = True
                    if not all(vis):
                        seen_false = True
            if seen_false and not seen_true:
                always_hidden.add(mn)
            elif seen_false and seen_true:
                hideable.add(mn)
        pictured_names = _pictured_names(always_hidden, parsed_motions, pose_motions)

        geometry = []
        fire_layers = {}
        shells, fire = _stencil_fires(gf, gf_mats, tex_dict, smoke_regs)
        points = _puffs(gf, gf_mats, tex_dict, always_hidden)
        vents = _vent_materials(points, effect) if effect else set()
        shade = (_cloud_shading(gf, gf_mats, tex_dict) if effect and 'FireGeomA' in effect['uv']
                 and 'FireStenA' in effect['uv'] else None)
        soft_masks = vents | ({'FireGeomA'} if shade else set())
        if effect:
            for mi, si in fire:
                part = gf['meshes'][mi]['submeshes'][si]
                if part['name'].replace('Core', 'Geom') in vents:
                    # The gas uses one shell colour across its entire masked silhouette.
                    shell = gf_mats.get(part['name'].replace('Core', 'Sten'))
                    if shell:
                        color = tuple(shell['constants'][shell['constant_of'][0]][:3]) + (1.0,)
                        fire[mi, si] = [color] * len(part['positions'])
                if shade and part['name'] == 'FireCoreA':
                    fire[mi, si] = [shade(p[1]) for p in part['positions']]
        omit_cores = set()
        if effect:
            points = list(dict.fromkeys(points))  # the same point at a UV seam
            points, omit_cores = _gas_billboards(points, vents)
        clouds = _enclosing_cores(gf, gf_mats, fire)
        plan = _flat_plan(gf, gf_mats, tex_dict, smoke_regs or shader_regs or {})
        plan.update(_bake_plan(gf, {n: m for n, m in gf_mats.items() if _baked_anyway(m)}, tex_dict, smoke_regs or {}))
        plan.update(_bake_plan(gf, gf_mats, tex_dict, shader_regs or {}))
        effect_layers, extra_layers = [], {}
        for mi, mesh in enumerate(gf['meshes']):
            mn = mesh['name']
            if mn in always_hidden and mn not in pictured_names:
                continue
            for si, sm in enumerate(mesh['submeshes']):
                if sm['name'] in omit_cores:
                    continue
                # (a part that draws nothing is left out: the game's shadow would still have its shape, as Mega
                # Gengar's mask's square)
                if (not sm['triangles'] or not sm['positions'] or sm['name'] in shells or _draws_nothing(gf_mats.get(sm['name']))
                        or (plan.get(sm['name']) or ('',))[0] == 'nothing'
                        or _tested_away(gf_mats.get(sm['name']), smoke_regs or shader_regs or {},
                                        [parsed_motions[i] for i in used_indices] + ([effect] if effect else []))):
                    continue
                gf_mat = gf_mats.get(sm['name'])
                tc, _ = _pick_diffuse_texcoord(gf_mat, tex_dict)
                mask = _iris_mask(gf_mat, tex_dict) or _chandela_fire_mask(gf_mat, tex_dict)
                glow = fire.get((mi, si))
                if glow:   # a flame's core: its second texture's coordinates, and its colours (no normals: unlit)
                    tc = gf_mat['tex_coords'][0]
                    mask = (gf_mat['tex_coords'][1], None) if len(gf_mat['tex_coords']) > 1 else None
                outlined = _outlined(gf_mat, tex_dict)
                if outlined:   # the stripes at the second coordinates (texture unit 1 reads them), the lines at the first
                    tc, mask = outlined[0][0], outlined[1]
                goo = _goo_units(gf_mat, tex_dict) if _multiplied(gf_mat) else None
                if goo:
                    tc, mask = goo[0][0], goo[1]
                detailed = _detailed(gf_mat, tex_dict)
                if detailed:   # the colours at the second coordinates where there are some, the lines at the first
                    tc, mask = detailed[0][0], detailed[1]
                spots = _spots(gf_mat, tex_dict)
                if spots:   # each spot where its material puts it (the idle motion moves them all to the corner)
                    raw_units = {m['name']: m for m in gf['materials']}[sm['name']]['tex_coords']
                    tc, mask = spots[0][0], (raw_units[1], spots[1][1])
                if plan.get(sm['name']):   # baked over its base set's coordinates, untransformed
                    tc, mask = None, None
                colours = []
                mask_uvs = []
                n_verts = len(sm['positions'])
                vertices = [(float(x) * UNIT, float(y) * UNIT, float(z) * UNIT) for x, y, z in sm['positions']]
                raw_norms = sm['normals']
                raw_uv0 = sm['uv0']
                raw_mask_uv = raw_uv0
                if (outlined or detailed) and len(sm.get('uv1') or []) == n_verts:
                    raw_uv0, raw_mask_uv = sm['uv1'], sm['uv0']
                base_set = plan[sm['name']][1] if plan.get(sm['name']) else 0
                if base_set and len(sm.get('uv%d' % base_set) or []) == n_verts:
                    raw_uv0 = sm['uv%d' % base_set]
                faces = []
                normals = []
                uvs = []
                core_mask = _core_mask(gf_mat, tex_dict) if glow else None   # its third texture's (uv 0, as the others)
                core_mask_uvs = []
                if glow:
                    sizes = [tex_dict.get(u['name'].lower()) for u in gf_mat['tex_coords'][:3]]
                    sizes = [t for t in sizes if t]
                    if sizes:
                        raw_uv0 = raw_mask_uv = _off_seams(sm['triangles'], raw_uv0, (
                            1.0 / min(t['width'] for t in sizes), 1.0 / min(t['height'] for t in sizes)))
                for a, b, c in sm['triangles']:
                    if a == b or b == c or a == c or max(a, b, c) >= n_verts:
                        continue
                    # PICA200 triangles are CCW front-facing, matching Blender/IRMesh (compose reverses to GX CW)
                    faces.append([a, b, c])
                    for vi in (a, b, c):
                        nrm = raw_norms[vi] if vi < len(raw_norms) else (0.0, 1.0, 0.0)
                        normals.append((float(nrm[0]), float(nrm[1]), float(nrm[2])))
                        u, v = raw_uv0[vi] if vi < len(raw_uv0) else (0.0, 0.0)
                        uvs.append(_apply_uv_transform(u, v, tc))
                        if mask:
                            mu, mv = raw_mask_uv[vi] if vi < len(raw_mask_uv) else (0.0, 0.0)
                            mask_uvs.append(_apply_uv_transform(mu, mv, mask[0]))
                        if glow:
                            colours.append(glow[vi])
                        if core_mask:
                            core_mask_uvs.append(_apply_uv_transform(u, v, core_mask[0]))
                if not faces:
                    continue

                # Remap skin bone weights from original GF skeleton index -> ordered IR bone index
                raw_w = sm['weights']
                assignments = []
                rigid_bones = set()
                for vi in range(n_verts):
                    vw = raw_w[vi] if vi < len(raw_w) else []
                    mapped = [(orig_to_pos[bidx], w) for bidx, w in vw if bidx in orig_to_pos and w > 0]
                    lw = limit_weights(mapped, unique_names)
                    assignments.append((vi, lw))
                    if len(lw) == 1 and lw[0][1] >= 0.999:
                        rigid_bones.add(lw[0][0])
                    else:
                        rigid_bones.add(None)

                if len(rigid_bones) == 1 and None not in rigid_bones:
                    only_bone = next(iter(rigid_bones))
                    parent_bi = unique_names.index(only_bone)
                    weights = IRBoneWeights(type=SkinType.RIGID, bone_name=only_bone)
                else:
                    parent_bi = 0
                    weights = IRBoneWeights(type=SkinType.WEIGHTED, assignments=assignments)

                cull_back = (gf_mat.get('cull_mode', 2) != 0) if gf_mat else True
                cull_front = (mi, si) in clouds   # its far side only (_enclosing_cores)
                if cull_front:
                    cull_back = False
                mesh_id = '%s_%d_%d' % (mn or 'mesh', mi, si)
                fields = dict(
                    name=mesh_id,
                    id=mesh_id,
                    vertices=vertices,
                    faces=faces,
                    uv_layers=[IRUVLayer(name='UVMap', uvs=uvs)] + ([IRUVLayer(name='UVMap.1', uvs=mask_uvs)] if mask else [])
                    + ([IRUVLayer(name='UVMap.2', uvs=core_mask_uvs)] if core_mask and mask else []),
                    color_layers=[IRColorLayer(name='color_0', colors=colours)] if glow else [],
                    normals=None if glow else normals,
                    bone_weights=weights,
                    parent_bone_index=parent_bi,
                    cull_back=cull_back,
                    cull_front=cull_front,
                )
                split = glow and mn in hideable and len(gf_mat['tex_coords']) > 1
                if effect and sm['name'] in effect['uv'] and not spots:
                    # A split flame has one moving mask on each copy. Goo and
                    # outlined materials put the second source unit first.
                    for layer, unit in enumerate((tc, mask and mask[0])):
                        if unit and unit['unit'] in effect['uv'][sm['name']]:
                            target = '%s_f%d' % (mesh_id, layer) if split else mesh_id
                            effect_layers.append((target, sm['name'], 0 if split else layer, unit, False))
                    if not glow and not (goo or outlined or detailed):
                        used = {u['unit'] for u in (tc, mask and mask[0]) if u}
                        for unit, gain in _effect_masks(gf_mat, effect, used, tex_dict, smoke_regs or shader_regs):
                            layer = len(fields['uv_layers'])
                            raw = sm.get('uv%d' % unit['unit']) or sm['uv0']
                            if len(raw) != n_verts or layer >= 3:
                                continue
                            coords = [_apply_uv_transform(*raw[v], unit) for face in faces for v in face]
                            fields['uv_layers'].append(IRUVLayer(name='UVMap.%d' % layer, uvs=coords))
                            extra_layers.setdefault(mesh_id, []).append((unit, gain, layer))
                            effect_layers.append((mesh_id, sm['name'], layer, unit, False))
                if split:
                    # a flame shown only in some motions (Salandit's and Salazzle's): drawn twice, each cut out by
                    # one of its textures under the material's alpha, which hides it (_fire_core_material)
                    for k in (0, 1):
                        part = dict(fields, name='%s_f%d' % (mesh_id, k), id='%s_f%d' % (mesh_id, k))
                        fire_layers[part['id']] = k
                        geometry.append((mn, sm['name'], part))
                else:
                    geometry.append((mn, sm['name'], fields))
                over = gf_mats.get(sm['name'] + IRIS_OVER)
                if over:   # the eye's iris, over it (_iris_eyes): the iris's coordinates, and the mask's
                    corners = [vi for f in faces for vi in f]
                    at = [raw_uv0[vi] if vi < len(raw_uv0) else (0.0, 0.0) for vi in corners]
                    geometry.append((mn, sm['name'] + IRIS_OVER, dict(
                        fields, name=mesh_id + '_iris', id=mesh_id + '_iris', faces=[list(f) for f in faces],
                        uv_layers=[IRUVLayer(name='UVMap', uvs=[_apply_uv_transform(u, v, over['tex_coords'][0])
                                                                for u, v in at]),
                                   IRUVLayer(name='UVMap.1', uvs=[_apply_uv_transform(u, v, over['tex_coords'][2])
                                                                  for u, v in at])])))
        pictured = [g for g in geometry if g[0] in pictured_names]
        geometry = _draw_order([g for g in geometry if g[0] not in pictured_names], gf_mats)

        # The puffs (_puffs): each on a joint of its own at its point, turned to the camera (JOBJ_BILLBOARD), a square
        # picture coloured as its smoke's cores are
        core_colours = collections.defaultdict(list)
        for (mi, si), cols in fire.items():
            st = (gf_mats.get(gf['meshes'][mi]['submeshes'][si]['name']) or {}).get('stencil')
            if st:
                core_colours[st[1]] += cols
        puff_ids = []
        puff_start = len(bone_fields)
        weighted, gas = {}, {}
        for k, (mi, mn, mat_name, point, bone, size, first, weights) in enumerate(points):
            # Keep a timed sheet on the root. Baking its centre from the
            # vent's skin avoids multiplying an interpolated near-zero parent
            # scale by a stepped reciprocal during a cell change.
            parent = 0 if mat_name in vents else orig_to_pos.get(bone)
            if parent is None:
                continue
            world = mat4.translation([point[0] * UNIT, point[1] * UNIT, point[2] * UNIT])
            local = mat4.mul(mat4.inv(bone_fields[parent]['world_matrix']), world)
            t, r, sc = take_apart(local)
            if mat_name in vents or (effect and len(weights) > 1):
                weighted[len(bone_fields)] = ([v * UNIT for v in point], [(orig_to_pos[j], w) for j, w in weights])
            name_ = '%s_puff%d' % (mn, k)
            while name_ in unique_names:
                name_ += '_'
            unique_names.append(name_)
            bone_fields.append(dict(bone_fields[parent], name=name_, parent_index=parent,
                                    position=tuple(float(x) for x in t), rotation=tuple(float(x) for x in r),
                                    scale=tuple(float(x) for x in sc), inverse_bind_matrix=as_list(mat4.inv(world)),
                                    flags=JOBJ_BILLBOARD, world_matrix=as_list(world), local_matrix=as_list(local),
                                    normalized_world_matrix=as_list(world), normalized_local_matrix=as_list(local),
                                    scale_correction=as_list(mat4.eye()), accumulated_scale=(1.0, 1.0, 1.0)))
            st = (gf_mats.get(mat_name) or {}).get('stencil')
            cols = core_colours.get(st[1] if st else None) or [(0.6, 0.6, 0.6, 1.0)]
            # Preserve the source shading from the vent up to the lit cloud.
            colour = tuple(sum(c[i] for c in cols) / len(cols) for i in range(3)) + (1.0,)
            h = size * UNIT / 2
            if mat_name in soft_masks:
                # Approximate the geometry shader's expansion in view space.
                # Torkoal's sheet covers the cloud, Weezing's covers one vent.
                h *= 1.5 if mat_name in vents else 2
                if mat_name in vents:
                    gas[len(bone_fields) - 1] = (mn, mat_name, first)
            x, y, z = (point[0] * UNIT, point[1] * UNIT, point[2] * UNIT)
            u0, u1 = first / 8.0, (first + 1) / 8.0
            corners = [(x - h, y - h, z), (x + h, y - h, z), (x + h, y + h, z), (x - h, y + h, z)]
            uvc = [(u0, 0.0), (u1, 0.0), (u1, 1.0), (u0, 1.0)]
            faces = [[0, 1, 2], [0, 2, 3]]
            additive = gf_mats[mat_name].get('blend_dst') == 1
            shades = [colour] * 4
            if shade and mat_name == 'FireGeomA':
                shades = [shade(p[1] / UNIT) for p in corners]
            mesh_id = '%s_%d_puff%d' % (mn, mi, k)
            fields = dict(
                name=mesh_id, id=mesh_id, vertices=corners, faces=faces,
                uv_layers=[IRUVLayer(name='UVMap', uvs=[uvc[i] for f in faces for i in f])],
                color_layers=[] if additive else [IRColorLayer(name='color_0', colors=[shades[i] for f in faces for i in f])],
                normals=None, bone_weights=IRBoneWeights(type=SkinType.RIGID, bone_name=name_),
                parent_bone_index=len(bone_fields) - 1, cull_back=False, cull_front=False,
            )
            geometry.append((mn, mat_name, fields))
            puff_ids.append((mesh_id, mat_name))
            if effect and fields['parent_bone_index'] not in gas:
                unit = dict(unit=0, scale=(1, 1), translation=(0, 0))
                effect_layers.append((mesh_id, mat_name, 0, unit, True))
        if puff_ids:
            log('  puffs: %d, turned to the camera' % len(puff_ids))

        hit = slot_actions[8][1][0] if slot_actions[8][1] else None
        # XD's summary can hold the first material alpha. Gas visibility is
        # encoded on the billboard joints instead, including the idle gaps.
        sampled, mat_tracks, lengths, timelines = _sample_animations(
            gf['skeleton'], order, bone_fields, unique_names, parsed_motions, used_indices, geometry,
            hideable - {m for m, _, _ in gas.values()},
            hit_motion=hit if hit == HIT_MOTION else None
        )
        _round_puffs(gf['skeleton'], order, bone_fields, sampled, parsed_motions, timelines,
                     range(puff_start, len(bone_fields)), weighted, gas, effect)
        for mot_idx in used_indices:
            loop = mot_idx in IDLE_SLOTS
            if effect:
                motion = effect if loop else parsed_motions[mot_idx]
                timeline = range(effect['frames'] + 1) if loop else timelines[mot_idx]
                mat_tracks[mot_idx].extend(_effect_tracks(effect_layers, effect, motion, timeline, loop))
                for _, mat, fields in geometry:
                    if mat in curves:
                        keys = curves[mat]
                        if not loop:
                            keys = {k: channel_keys([v[0].value] * len(timeline), 0, 0, needed=True)
                                    for k, v in keys.items()}
                        mat_tracks[mot_idx].append(IRMaterialTrack(material_mesh_name=fields['id'], loop=loop, **keys))
            else:
                mat_tracks[mot_idx].extend(_puff_tracks(puff_ids, lengths[mot_idx], loop))

    bones = [IRBone(**bf) for bf in bone_fields]
    images = {}
    meshes = []
    glows = _glows(gf_mats, tex_dict, smoke_regs or shader_regs or {}, {g[1] for g in geometry + pictured} - set(plan))
    idle_slot = slot_actions[0][1][0] if slot_actions and slot_actions[0][1] else None
    strengths = _added_strengths(gf_mats, tex_dict, smoke_regs or shader_regs or {},
                                 {g[1] for g in geometry + pictured} - set(plan) - set(glows), parsed_motions.get(idle_slot))
    for mn, mat_name, fields in geometry + pictured:
        puff = re.search(r'_puff\d+$', fields['id'])
        kind = None if puff else plan.get(mat_name)
        ir_mat = _material_of(gf_mats.get(mat_name), tex_dict, images, max_texture, mn in hideable,
                              fire=fire_layers.get(fields['id'], True) if fields.get('color_layers') else False,
                              baked=(kind[0], (shader_regs or smoke_regs)[gf_mats[mat_name]['fsh']], kind[1], kind[2])
                              if kind and kind[0] in ('unlit', 'lit') else None, glow=glows.get(mat_name),
                              strength=strengths.get(mat_name))
        if mat_name in curves:
            if 'alpha' in curves[mat_name]:
                ir_mat.is_translucent = True
            if any(k.startswith('diffuse_') for k in curves[mat_name]) and ir_mat.texture_layers:
                ir_mat.texture_layers[0].color_blend = LayerBlendMode.MULTIPLY
        for unit, gain, layer in extra_layers.get(fields['id'], ()):
            ir_mat.texture_layers.append(_mask_layer(unit, gain, layer, tex_dict, images, max_texture))
        if puff and not fields['color_layers']:
            # Additive billboards have RGBA artwork, with no stencil core.
            ir_mat.lighting = LightingModel.UNLIT
            if gf_mats[mat_name].get('constants'):
                ir_mat.alpha = max(_stage_constant(gf_mats[mat_name], 0)[:3])
            _puff_blending(ir_mat, False)
        core = mat_name.startswith('FireCore') and mat_name.replace('Core', 'Geom') in soft_masks
        if (puff or core) and fields.get('color_layers'):
            # The add-on omits a constant vertex colour. Carry it on the material.
            colours = fields['color_layers'][0].colors
            if all(c == colours[0] for c in colours):
                ir_mat.color_source = ColorSource.MATERIAL
                ir_mat.diffuse_color = tuple(colours[0])
            # A stencil does not occlude the adjacent sheet that also writes to it.
            _puff_blending(ir_mat, core or mat_name in soft_masks)
        meshes.append(IRMesh(material=ir_mat, **fields))

    faces, tables = _face_layers(geometry, gf_mats, tex_dict, battle_blobs)
    if portraits is not None:
        def draw(**how):   # (the `pictured` parts too: the usual picture's idle hides them)
            return _portraits(gf, order, meshes, geometry + pictured, bone_fields, parsed_motions, slot_actions, faces=faces, **how)
        portraits.update(_menu_pictures(draw, posed, portrait_cache, log))
    del meshes[len(geometry):]   # the model is without the pictures' own parts: one mesh each, made after the geometry's
    for mi, m in enumerate(meshes):
        bones[m.parent_bone_index].mesh_indices.append(mi)
    refine_bone_flags(bones, meshes, logger=StubLogger())
    _xlu_flags(bones, meshes)
    for bone in bones:   # (the puffs' joints, which the flags above are worked out without)
        if re.search(r'_puff\d+_*$', bone.name):
            bone.flags |= JOBJ_BILLBOARD
    if reuse and reuse.get('undeformed_normals') is not None:
        for m, norms in zip(meshes, reuse['undeformed_normals']):
            m.normals = norms
    else:
        for m in meshes:
            _undeform_normals(m, bones)

    # Faces: the game keeps a texture animation on until another names that texture, so every body animation names the
    # face's layers, holding them where they rest or making its own faces with them (the 3DS battle motions key the eye
    # and mouth sheets: a determined look to attack, eyes squeezed shut and the mouth open when hit, dazed and then shut
    # eyes to faint), and the eye animations (EYE_ACTIONS) blink with the face tables.
    animation_sets = []
    for mot_idx in used_indices:
        tracks = sampled.get(mot_idx, [])
        loop = mot_idx in IDLE_SLOTS
        uv = parsed_motions[mot_idx].get('uv') or {}
        moved = _faces_moved(faces, lambda key, unit: uv.get(key, {}).get(unit), hold=True)
        expressions = _face_tracks(moved, _expression_keys(timelines[mot_idx]), loop)
        animation_sets.append(IRBoneAnimationSet(
            name='%s_m%02d' % (name, mot_idx),
            tracks=tracks,
            loop=loop,
            material_tracks=_merged(mat_tracks.get(mot_idx, []) + expressions),
        ))
        log('  m%02d        %3d frames, %d bones animated, %d keys' % (
            mot_idx, lengths[mot_idx], len(tracks),
            sum(len(k) for tr in tracks for ch in (tr.rotation, tr.location, tr.scale) for k in ch),
        ))
    eyes = _faces_moved(faces, lambda key, unit: next((t[key][unit] for t in tables if unit in t.get(key, {})), None))
    eye_sets = []
    for k, action in enumerate(EYE_ACTIONS if eyes else ()):
        last = action[-1][0]
        # Its joints hold still: the root at its rest, keyed over it, as retail eye animations' joints are (the game plays
        # only its texture animation; the launcher's Pokédex takes an animation's length from its joints). No alpha
        # tracks: a mesh it doesn't name keeps what the body's animation gave it.
        root = bone_fields[0]
        hold = lambda rest: [[IRKeyframe(frame=float(f), value=float(v), interpolation=Interpolation.LINEAR)
                              for f in (0, last)] for v in rest]
        still = IRBoneTrack(bone_name=unique_names[0], bone_index=0, rotation=hold(root['rotation']),
                            location=hold(root['position']), scale=hold(root['scale']),
                            rest_local_matrix=root['local_matrix'], rest_rotation=root['rotation'],
                            rest_position=root['position'], rest_scale=root['scale'], end_frame=float(last))
        eye_sets.append(len(animation_sets))
        animation_sets.append(IRBoneAnimationSet(
            name='%s_%s' % (name, ('sleep', 'wake', 'blink')[k]), tracks=[still], loop=False,
            material_tracks=_face_tracks(eyes, lambda offset: [(f, offset(at)) for f, at in action], False)))
    if faces:
        log('  faces: expressions on %d meshes, blink, sleep and wake on %d' % (len(faces), len(eyes)))

    ir_model = IRModel(name=name, bones=bones, meshes=meshes, bone_animations=animation_sets)
    scene = IRScene(models=[ir_model], lights=[], cameras=[], fogs=[])

    # Colosseum PKX header
    bone_names = [b.name for b in bones]
    body = []
    for key in BODY_MAP_KEYS:
        chosen = pick_bone(bone_names, BODY_MAP_PRIORITY[key]) or bone_names[0]
        body.append(bone_names.index(chosen))
    head = body[BODY_MAP_KEYS.index('mouth')]
    header = PKXHeader(is_xd=False)
    header.anim_section_count = len(slot_actions)
    header.particle_orientation = -1
    header.head_bone_index = head
    header.colo_part_anim_refs = eye_sets or [-1, -1, -1]   # falling asleep, waking, a blink when idle
    header.colo_unknown_10 = 5
    header.colo_unknown_14 = -1
    header.type_id = 12
    entries = []
    for slot, (kind, chosen) in enumerate(slot_actions):
        if chosen:
            subs = [SubAnim(motion_type=0, anim_index=used_indices.index(idx)) for idx in chosen]
            d = [(lengths[idx] - 1) / FPS for idx in chosen]
            hit = [dur * 0.45 for dur in d]
            end = list(d)
            if slot in (FAINT_SLOT, DAMAGE_FAINT_SLOT):   # (its faint, the last motion: its effect after the cut's fade)
                hit[-1], end[-1] = max(hit[-1], FAINT_HIT), max(d[-1], FAINT_END)
            timing = {
                2: (d[0], 0.0, 0.0, 0.0),
                4: (hit[0] * 0.5, hit[0], d[0], 0.0),
                3: (hit[0], end[0], 0.0, 0.0),
                5: (hit[0], end[0], hit[-1], end[-1]),
            }[kind]
        else:
            subs, timing = [SubAnim(motion_type=1, anim_index=0)], (0.0, 0.0, 0.0, 0.0)
        entries.append(AnimMetadataEntry(
            anim_type=kind, sub_anim_count=len(subs), damage_flags=0, timing=timing,
            body_map_bones=list(body), sub_anims=subs, terminator=1,
        ))
    header.anim_entries = entries

    made = None
    if not reuse:
        made = {
            'gf': gf,
            'order': order,
            'orig_to_pos': orig_to_pos,
            'unique_names': unique_names,
            'bone_fields': _clone_bone_fields(bone_fields),
            'parsed_motions': parsed_motions,
            'slot_actions': slot_actions,
            'used_indices': used_indices,
            'hideable': hideable,
            'pictured': pictured,
            'geometry': geometry,
            'sampled': _clone_sampled(sampled),
            'mat_tracks': mat_tracks,
            'plan': plan,
            'fire_layers': fire_layers,
            'soft_masks': soft_masks,
            'extra_layers': extra_layers,
            'curves': curves,
            'lit_effects': lit_effects,
            'lengths': lengths,
            'timelines': timelines,
            'portrait_cache': portrait_cache,
            'undeformed_normals': [m.normals for m in meshes],
        }

    log_ = StubLogger()
    boundbox.given = (ir_model, reuse['box']) if reuse else None
    roots, sections = compose_scene(scene, {}, log_)
    if made is not None:
        made['box'] = boundbox.last[1] if boundbox.last and boundbox.last[0] is ir_model else None
    boundbox.given = boundbox.last = None
    dat = serialize(roots, sections, log_)
    pkx = package_output(dat, name + '.pkx', {}, log_, shiny_params=None, pkx_header=header)
    log('  %d bones, %d meshes (%d triangles), %d animations, %d textures: %d bytes' % (
        len(bones), len(meshes), sum(len(m.faces) for m in meshes), len(animation_sets), len(images), len(pkx)))
    return pkx, made


def convert(slot_data, name, shiny=False, max_texture=256, log=print, bake=False):
    """`bake`: draw the materials _bake_plan picks from their combiner's result (generation 7's Pokémon, so far)"""
    tex_blobs = slot_data['shiny_tex_pc'] if shiny else slot_data['normal_tex_pc']
    regs = tev.shaders(slot_data['model_pc'][1:])
    return build(slot_data['model_pc'][0], tex_blobs, slot_data['battle_motions'], name, max_texture, log,
                 shader_regs=regs if bake else None, smoke_regs=regs, idle_box=idle_box(slot_data),
                 shiny_constants=slot_data.get('shiny_constants') if shiny else None)[0]


def convert_pair(slot_data, name, shiny_name, max_texture=256, log=print, portraits=None, bake=False, mega=False, posed=(None, None)):
    """Convert a Pokémon's normal and shiny 3DS models into two .pkx files, reusing all geometry/anims.
    `portraits`, a dict, gets 'normal' and 'shiny' dicts of their menu pictures (build's);
    `posed`: each one's poses (poses.PICTURES)."""
    model_data = slot_data['model_pc'][0]
    battle = slot_data['battle_motions']
    normal = {} if portraits is not None else None
    shiny = {} if portraits is not None else None
    every = tev.shaders(slot_data['model_pc'][1:])
    regs = every if bake else None
    pose_motions = {pose[0] for p in posed if p for pose in (p['face'], p['body']) if pose}
    first, made = build(model_data, slot_data['normal_tex_pc'], battle, name, max_texture, log, portraits=normal, shader_regs=regs,
                        smoke_regs=every, idle_box=idle_box(slot_data), mega=mega, posed=posed[0],
                        pose_motions=pose_motions)
    # (a shiny with colours of its own besides its textures' is made afresh: they can be on its points, as a flame's are)
    recoloured = slot_data.get('shiny_constants')
    second, _ = build(model_data, slot_data['shiny_tex_pc'], battle, shiny_name, max_texture, log,
                      reuse=None if recoloured else made, portraits=shiny, shader_regs=regs, smoke_regs=every,
                      idle_box=idle_box(slot_data) if recoloured else None, shiny_constants=recoloured, mega=mega,
                      posed=posed[1], pose_motions=pose_motions)
    if portraits is not None:
        portraits['normal'], portraits['shiny'] = normal, shiny
    return first, second
