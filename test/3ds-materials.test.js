'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const DIR = path.join(__dirname, '..', 'scripts', '3ds2pkx');
const python = ['python3', 'python'].find(name => spawnSync(name, ['--version']).status === 0);

function run(code) {
  const result = spawnSync(python, ['-I', '-c', `import sys; sys.path.insert(0, sys.argv[1])\n${code}`, DIR], { encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr);
  return result.stdout.trim();
}

// convert.py's material rules on their own (the whole module needs the add-on), with tev.py's combiner: a program
// whose first stage takes the material's constant, its colour and its alpha, and whose others pass it on.
const SETUP = `
import ast, json, tev
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
want = {'_flat_plan', '_glows', '_pick_diffuse_texcoord'}
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name in want]
scope = {'tev': tev, 'SKIP_TEX_SUFFIXES': ('nor.tga', 'mask.tga')}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
REGS = {'S': {0xC0: 0x000E000E, **{base: 0x000F000F for base in tev.STAGES[1:]}}}
def material(**fields):
    return dict({'fsh': 'S', 'constants': [(0.92, 0.80, 0.48, 1.0)], 'constant_of': [0]}, **fields)
def model(*names):
    return {'meshes': [{'submeshes': [{'name': n, 'positions': [(0, 0, 0)], 'triangles': [(0, 0, 0)]} for n in names]}]}
`;

test('3DS models: a material with no texture of its own is drawn in its constant colour (Golett\'s eyes)', { skip: !python }, () => {
  const plan = JSON.parse(run(`${SETUP}
dummy = [{'name': 'DummyTex.tga', 'mapping': 0}]
mats = {'EyeInc': material(tex_coords=dummy, alpha_test=True),           # Golett's and Golurk's glows: yellow
        'Body': material(tex_coords=[{'name': 'Body1.tga', 'mapping': 0}]),  # has its own texture: as it was
        'Haze': material(tex_coords=dummy, blend_enabled=True),          # blended: as it was
        'Unused': material(tex_coords=dummy)}                             # on no mesh
tex = {'dummytex.tga': {'width': 32}, 'body1.tga': {'width': 256}}
plan = scope['_flat_plan'](model('EyeInc', 'Body', 'Haze'), mats, tex, REGS)
print(json.dumps({k: [v[0], v[1]] for k, v in plan.items()}))
`));
  // its colour reads no light (the constant alone): drawn unlit, baked over its first coordinates
  assert.deepEqual(plan, { EyeInc: ['unlit', 0] });
});

test('3DS models: an added glow read through a sphere map is added at the strength its combiner gives it', { skip: !python }, () => {
  const glows = JSON.parse(run(`${SETUP}
sphere = [{'name': 'GlowEnv.tga', 'mapping': 2}]
added = dict(blend_enabled=True, blend_dst=1)
mats = {'Glow': material(tex_coords=sphere, constants=[(0.56, 0.56, 0.56, 0.5)], **added),  # Xurkitree's field
        'Picture': material(tex_coords=[{'name': 'GlowEnv.tga', 'mapping': 0}], **added),  # on its coordinates
        'Mixed': material(tex_coords=sphere, blend_enabled=True, blend_dst=7)}             # blended, not added
tex = {'glowenv.tga': {'width': 64}}
print(json.dumps(scope['_glows'](mats, tex, REGS, set(mats))))
`));
  assert.deepEqual(Object.keys(glows), ['Glow']);
  assert.ok(Math.abs(glows.Glow - 0.28) < 0.01, String(glows.Glow));
});

test('3DS models: a part shown only in some motions is drawn translucent, so its alpha hides it (Marshadow\'s flames)', { skip: !python }, () => {
  const made = JSON.parse(run(`
import ast, json
from types import SimpleNamespace
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name == '_material_of']
# every kind of material, as _drawn_material makes it: solid (line art times colours), cut out, or already translucent
kinds = {'solid': (False, None), 'cut': (False, 'cut'), 'blended': (True, None)}
scope = {'_drawn_material': lambda gf_mat, *rest: SimpleNamespace(is_translucent=kinds[gf_mat][0], fragment_blending=kinds[gf_mat][1])}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
print(json.dumps({k: [scope['_material_of'](k, {}, {}, 256, hideable).is_translucent for hideable in (False, True)] for k in kinds}))
`));
  // a solid one ignored the alpha that hides it, and stood round Marshadow at rest; a cut-out one's alpha test hides it
  assert.deepEqual(made, { solid: [false, true], cut: [false, false], blended: [true, true] });
});

test('3DS models: a part whose alpha test turns away all it draws is left out, unless a motion lets it show (Haunter\'s mouth)', { skip: !python }, () => {
  const away = JSON.parse(run(`${SETUP}
import gfmotion
body = [n for n in ast.parse(src).body if (isinstance(n, ast.FunctionDef) and n.name == '_tested_away')
        or (isinstance(n, ast.Assign) and any(getattr(t, 'id', '') == 'ALPHA_PASSES' for t in n.targets))]
scope.update(gfmotion=gfmotion)
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
greater = dict(alpha_test=True, alpha_func=6, alpha_ref=0)   # drawn where its alpha is over 0
lid = material(name='Body_Mask', constants=[(0.4, 0.4, 0.6, 0.0)], **greater)    # Haunter's lid: alpha 0
glow = material(name='LIris', constants=[(1.0, 0.5, 0.2, 0.0)], **greater)       # Bronzor's eyes, lit in its attacks
lights_up = {'frames': 30, 'constants': {'LIris': {0: [[], [], [], [(0, 0.0, 0.0), (20, 1.0, 0.0)]]}}}
print(json.dumps({
    'lid': scope['_tested_away'](lid, REGS, [lights_up]),
    'eyes': scope['_tested_away'](glow, REGS, [lights_up]),
    'eyes, never lit': scope['_tested_away'](glow, REGS, []),
    'seen': scope['_tested_away'](material(name='Body', **greater), REGS),
    'untested': scope['_tested_away'](material(name='Gone', constants=[(1.0, 1.0, 1.0, 0.0)]), REGS)}))
`));
  assert.deepEqual(away, { lid: true, eyes: false, 'eyes, never lit': true, seen: false, untested: false });
});

test('3DS models: a flame core\'s edge on a texture seam moves half a texel inside, so the seam\'s far side isn\'t mixed in (Moltres)', { skip: !python }, () => {
  const out = JSON.parse(run(`
import ast, json, math, collections
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name == '_off_seams']
scope = {'math': math, 'collections': collections}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
# two squares stacked: v from 0 (bottom edge) through 1 (a seam inside) to 2 (top edge), u from 0.25 to 0.75
uvs = [(0.25, 0.0), (0.75, 0.0), (0.25, 1.0), (0.75, 1.0), (0.25, 2.0), (0.75, 2.0)]
tris = [(0, 1, 3), (0, 3, 2), (2, 3, 5), (2, 5, 4)]
print(json.dumps([[round(x, 4) for x in uv] for uv in scope['_off_seams'](tris, uvs, (1 / 64, 1 / 32))]))
`));
  // the bottom edge moves up and the top edge down by half a texel (1/64); the seam inside (v 1) stays
  assert.deepEqual(out, [[0.25, 0.0156], [0.75, 0.0156], [0.25, 1], [0.75, 1], [0.25, 1.9844], [0.75, 1.9844]]);
});

test('3DS models: an added part is as bright as its combiner adds it, averaged over the idle (Duskull\'s eye glow)', { skip: !python }, () => {
  const out = JSON.parse(run(`${SETUP}
import gfmotion
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name == '_added_strengths']
scope.update(gfmotion=gfmotion, _special_material=lambda m: None)
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
added = dict(blend_enabled=True, blend_dst=1, tex_coords=[{'name': 'Glow.tga', 'mapping': 0}])
mats = {'Faint': material(constants=[(0.05, 0.05, 0.05, 1.0)], **added),     # Duskull's: 0.05
        'Flicker': material(constants=[(0.0, 0.0, 0.0, 1.0)], **added),      # 0 to 1 over the idle
        'Mixed': material(blend_enabled=True, blend_dst=7, tex_coords=added['tex_coords'])}   # not added
idle = {'frames': 10, 'constants': {'Flicker': {0: [[(0, 0.0, 0.0), (10, 1.0, 0.0)], [(0, 0.0, 0.0), (10, 1.0, 0.0)], [(0, 0.0, 0.0), (10, 1.0, 0.0)], []]}}}
print(json.dumps({k: round(v, 3) for k, v in scope['_added_strengths'](mats, {'glow.tga': {'width': 64}}, REGS, set(mats), idle).items()}))
`));
  assert.deepEqual(out, { Faint: 0.05, Flicker: 0.5 });
});

test('3DS models: Spinda\'s spots are its spot materials\' colour and shape, and a flame core keeps its third texture', { skip: !python }, () => {
  const out = JSON.parse(run(`
import ast, json
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name in ('_spots', '_core_mask')]
scope = {}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
tex = {n: {'name': n} for n in ('patch.tga', 'pachiaa.tga', 'body1.tga', 'firecorea3.tga', 'dummytex.tga')}
units = lambda *names: [{'name': n} for n in names]
spot = {'name': 'APatch', 'shader': 'PDC_pm_patcheel_ABCDPatchGRE', 'tex_coords': units('Patch.tga', 'PachiAA.tga')}
body = {'name': 'Body00', 'shader': 'PDC_Body_ShadowALW', 'tex_coords': units('Body1.tga', 'DummyTex.tga')}
wing = {'tex_coords': units('FireCoreA1.tga', 'DummyTex_Black.tga', 'FireCoreA3.tga')}
head = {'tex_coords': units('FireCoreA1.tga', 'FireCoreA2.tga', 'DummyTex.tga')}
s = scope['_spots'](spot, tex)
print(json.dumps({'spot': [s[0][1]['name'], s[1][1]['name']], 'body': scope['_spots'](body, tex),
                  'wing': scope['_core_mask'](wing, tex)[1]['name'], 'head': scope['_core_mask'](head, tex)}))
`));
  assert.deepEqual(out, { spot: ['patch.tga', 'pachiaa.tga'], body: null, wing: 'firecorea3.tga', head: null });
});

test('3DS models: an iris is also cut by its second texture\'s alpha, the pupil\'s hole (Pancham)', { skip: !python }, () => {
  const out = JSON.parse(run(`
import ast, json
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name == '_iris_hole']
scope = {}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
xf = dict(mapping=0, scale=(4.0, 4.0), rotation=0.0, translation=(1.0, 0.0), wrap_u=2, wrap_v=2)
def iris(second, **unit2):
    return {'shader': 'PDC_Def_Iris_TraGRE', 'blend_enabled': True,
            'tex_coords': [dict(xf, name='Iris1.tga'), dict(xf, name=second, **unit2), dict(xf, name='EyeNor.tga')]}
holed = {'name': 'iris2.tga', 'rgba_flipped': bytes([240, 240, 240, 255] * 3 + [240, 240, 240, 0])}
solid = {'name': 'iris3.tga', 'rgba_flipped': bytes([240, 240, 240, 255] * 4)}
tex = {'iris2.tga': holed, 'iris3.tga': solid}
hole = lambda m: (scope['_iris_hole'](m, tex) or (None, {'name': None}))[1]['name']
print(json.dumps({'pancham': hole(iris('Iris2.tga')), 'no hole': hole(iris('Iris3.tga')),
                  'dummy': hole(iris('DummyTex.tga')), 'own place': hole(iris('Iris2.tga', **{'translation': (0.5, 0.0)}))}))
`));
  // the hole only where the second texture has one and reads the iris's own coordinates
  assert.deepEqual(out, { pancham: 'iris2.tga', 'no hole': null, dummy: null, 'own place': null });
});

test('3DS smoke keeps trailing points and uses fallback timing for models without an effects clip', { skip: !python }, () => {
  const out = JSON.parse(run(`
import ast, json
from types import SimpleNamespace as NS
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
want = {'_puffs', '_puff_tracks'}
body = [n for n in ast.parse(src).body if (isinstance(n, ast.FunctionDef) and n.name in want)
        or (isinstance(n, ast.Assign) and any(getattr(t, 'id', '') in ('PUFF_SIZE', 'PUFF_STEP') for t in n.targets))]
class K(NS): pass
scope = {'IRKeyframe': lambda **k: K(**k), 'IRMaterialTrack': lambda **k: K(**k), 'IRTextureUVTrack': lambda **k: K(**k),
         'Interpolation': NS(CONSTANT='C')}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
smoke = {'fsh': 'FireGeom_lizardonGRE', 'stencil': (1, 120, 2), 'tex_coords': [{'name': 'FireGeomA.tga'}]}
sparkle = {'fsh': 'FireGeom_pm0872mayu_BillbordGRE', 'stencil': None, 'tex_coords': [{'name': 'FireGeomA.tga'}]}
sm = lambda name: {'name': name, 'has_color': True, 'triangles': [(0, 1, 2)], 'point_indices': [0, 1, 2, 3],
                   'positions': [(1, 2, 3), (4, 5, 6), (7, 8, 9), (0, 0, 0)],
                   'colors': [(0.4, 0.4, 0.4, 0.25), (0.3, 0.3, 0.3, 0.0), (0.3, 0.3, 0.3, 1.0), (1, 1, 1, 1)],
                   'uv0': [(0, 0), (0, 0), (0.75, 0), (0, 0)], 'weights': [[(12, 255.0)]] * 4}
gf = {'meshes': [{'name': 'Smoke', 'submeshes': [sm('A')]}, {'name': 'Sparkle', 'submeshes': [sm('S')]}]}
puffs = scope['_puffs'](gf, {'A': smoke, 'S': sparkle}, {'firegeoma.tga': {}}, set())
added = dict(sparkle, blend_src=6, blend_dst=1, blend_enabled=True)
assert len(scope['_puffs'](gf, {'S': added}, {'firegeoma.tga': {}}, set())) == 4
tracks = scope['_puff_tracks']([('Smoke_0_puff0', 'FireGeomA')], 40, True)
keys = tracks[0].texture_uv_tracks[0].translation_u
print(json.dumps({'puffs': [[p[1], p[3], p[4], round(p[5], 1), p[6]] for p in puffs],
                  'keys': [[k.frame, round(k.value, 3)] for k in keys][:10], 'hidden': len(scope['_puffs'](gf, {'A': smoke}, {'firegeoma.tga': {}}, {'Smoke'}))}))
`));
  // one puff per index, including the fourth point outside the triangle, sized by its grey, first picture by its alpha in
  // eighths (or its U where its alpha is whole); Cosmog's sparkles (no stencil) make none; a hidden mesh's none
  assert.deepEqual(out.puffs, [['Smoke', [1, 2, 3], 12, 20, 2], ['Smoke', [4, 5, 6], 12, 15, 0], ['Smoke', [7, 8, 9], 12, 15, 6], ['Smoke', [0, 0, 0], 12, 50, 0]]);
  assert.deepEqual(out.keys, [[0, -0], [4, -0.125], [8, -0.25], [12, -0.375], [16, -0.5], [20, -0.625], [24, -0.75], [28, -0.875], [32, -0], [36, -0.125]]);
  assert.equal(out.hidden, 0);
});

test('3DS models: Primal Kyogre\'s cores are laid on its glass, only where the 3DS shows them', { skip: !python }, () => {
  const out = JSON.parse(run(`
import ast, json, math, collections
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
want = {'_window_cores', '_nearest_on_triangle', '_bake_light'}
body = [n for n in ast.parse(src).body if (isinstance(n, ast.FunctionDef) and n.name in want)
        or (isinstance(n, ast.Assign) and any(getattr(t, 'id', '') == 'BAKED_LIGHT' for t in n.targets))]
scope = {'math': math, 'collections': collections}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
glass = {'shader': 'PDC_pm_kyogresp_Lay0_ShellALW', 'stencil': (1, 251, 2)}
yellow = {'shader': 'PDC_pm_kyogresp_Lay1_Core_YellowGRE', 'stencil': (2, 251, 7)}
red = {'shader': 'PDC_pm_kyogresp_Lay1_Core_RedGRE', 'stencil': (2, 250, 6)}
def sm(name, positions, triangles):
    return {'name': name, 'positions': positions, 'triangles': triangles}
gf = {'meshes': [{'submeshes': [
    sm('Glass', [(-10, -10, 10), (10, -10, 10), (10, 10, 10), (-10, 10, 10)], [(0, 1, 2), (0, 2, 3)]),   # faces +z
    # under the glass: a triangle facing it, and one facing away (its back, which the 3DS culls)
    sm('Yellow', [(0, 0, 0), (4, 0, 0), (0, 4, 0)], [(0, 1, 2), (0, 2, 1)]),
    # red goes through yellow: a triangle over it, and one beside it (no yellow there)
    sm('Red', [(1, 1, -2), (2, 1, -2), (1, 2, -2), (-9, -9, -2), (-8, -9, -2), (-9, -8, -2)], [(0, 1, 2), (3, 4, 5)])]}]}
scope['_window_cores'](gf, {'Glass': glass, 'Yellow': yellow, 'Red': red})
subs = {s['name']: s for s in gf['meshes'][0]['submeshes']}
print(json.dumps({n: [[[round(c, 3) for c in subs[n]['positions'][i]] for i in t] for t in subs[n]['triangles']]
                  for n in ('Yellow', 'Red')} | {'light': scope['_bake_light']({'shader': 'PDC_pm_kyogresp_Lay2_BodyEnvGRE'}),
                                                 'other': scope['_bake_light']({'shader': 'PDC_pm0792_Body'})}))
`));
  // lift = 0.2% of the model's size (sqrt(20^2 + 20^2 + 12^2) = 30.7): yellow just in front of the glass, red in front of it
  assert.deepEqual(out.Yellow, [[[0, 0, 10.061], [4, 0, 10.061], [0, 4, 10.061]]]);
  assert.deepEqual(out.Red, [[[1, 1, 10.123], [2, 1, 10.123], [1, 2, 10.123]]]);
  // the body baked face-on and lit (its texture by the secondary colour's red); the others as tev.py takes them
  assert.deepEqual(out.light, [[1, 1, 1, 0], [1, 0, 0, 0]]);
  assert.deepEqual(out.other, [[1, 1, 1, 0.5], [0, 0, 0, 0]]);
});

test('3DS models: an eye that draws its iris itself becomes its lid sheet with the iris over it (Watchog\'s blink)', { skip: !python }, () => {
  const out = JSON.parse(run(`
import ast, json, tev
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if (isinstance(n, ast.FunctionDef) and n.name == '_iris_eyes')
        or (isinstance(n, ast.Assign) and any(getattr(t, 'id', '') == 'IRIS_OVER' for t in n.targets))]
scope = {'tev': tev}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
# stage 0: lerp(t0, t1, t2's alpha) (sources 3, 4, 5; the third operand its alpha), the others pass it on
LERP = {0xC0: 0x00000543, 0xC1: 0x00000200, 0xC2: 0x00000004, **{b: 0x000F000F for b in tev.STAGES[1:]}}
PLAIN = {0xC0: 0x000E0003, **{b: 0x000F000F for b in tev.STAGES[1:]}}
unit = lambda name, k, scale=(1.0, 1.0): {'name': name, 'unit': k, 'mapping': 0, 'scale': scale, 'rotation': 0.0, 'translation': (1.0, 0.0), 'wrap_u': 2, 'wrap_v': 2}
units = [unit('Iris1.tga', 0, (-4.0, 4.0)), unit('Eye1.tga', 1), unit('EyeNor.tga', 2)]
mats = {'LEye': {'name': 'LEye', 'shader': 'PDC_Iris_OpaALW', 'fsh': 'L', 'tex_coords': units, 'constants': [], 'constant_of': []},
        'Body': {'name': 'Body', 'shader': 'PTS_Def_BodyALW', 'fsh': 'P', 'tex_coords': units, 'constants': [], 'constant_of': []},
        'Plain': {'name': 'Plain', 'shader': 'PDC_Iris_OpaALW', 'fsh': 'P', 'tex_coords': units, 'constants': [], 'constant_of': []}}
tex = {'iris1.tga': {}, 'eye1.tga': {}, 'eyenor.tga': {}}
got = scope['_iris_eyes'](mats, tex, {'L': LERP, 'P': PLAIN})
over = got.get('LEye#iris')
print(json.dumps({'names': sorted(got), 'eye': [u['name'] for u in got['LEye']['tex_coords']],
                  'iris': [u['name'] for u in over['tex_coords']], 'faces_of': over['faces_of'],
                  'drawn': [over['blend_enabled'], over['depth_write']], 'plain': [u['name'] for u in got['Plain']['tex_coords']]}))
`));
  // the eye is its sheet alone (the face tables move it); its iris another part, an iris seen through the eye's mask
  // that moves by the eye's tracks; a body, or an iris shader whose first stage isn't that blend, stays as it was
  assert.deepEqual(out, { names: ['Body', 'LEye', 'LEye#iris', 'Plain'], eye: ['Eye1.tga'], iris: ['Iris1.tga', 'DummyTex.tga', 'EyeNor.tga'],
    faces_of: 'LEye', drawn: [true, false], plain: ['Iris1.tga', 'Eye1.tga', 'EyeNor.tga'] });
});

test('3DS models: see-through parts are drawn in the 3DS\'s order, on one joint where needed (Venomoth\'s pupils)', { skip: !python }, () => {
  const out = JSON.parse(run(`
import ast, json
from types import SimpleNamespace as NS
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name == '_draw_order']
scope = {'SkinType': NS(RIGID='rigid', WEIGHTED='weighted'), 'IRBoneWeights': lambda **k: NS(**k)}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
see = lambda p: {'blend_enabled': True, 'depth_write': False, 'render_layer': 1, 'render_priority': p}
mats = {'Body': {'depth_write': True}, 'Pupil': see(2), 'Shell': see(1), 'Glint': see(3)}
part = lambda bone, rigid: {'parent_bone_index': bone, 'vertices': [(0, 0, 0)] * 2,
                            'bone_weights': NS(type='rigid' if rigid else 'weighted', bone_name='Head' if rigid else None)}
def order(geometry):
    out = scope['_draw_order'](geometry, mats)
    return [[g[1], g[2]['parent_bone_index'], g[2]['bone_weights'].type] for g in out]
venomoth = [('A', 'Body', part(0, False)), ('B', 'Pupil', part(0, False)), ('C', 'Shell', part(4, True)), ('D', 'Glint', part(4, True))]
same_joint = [('A', 'Body', part(0, False)), ('B', 'Pupil', part(4, True)), ('C', 'Shell', part(4, True))]
in_order = [('C', 'Shell', part(0, False)), ('B', 'Pupil', part(4, True))]
shell = scope['_draw_order'](venomoth, mats)[1][2]['bone_weights']
print(json.dumps({'venomoth': order(venomoth), 'same joint': order(same_joint), 'in order': order(in_order),
                  'weights': shell.assignments}))
`));
  // the shell (priority 1) before the pupils (2) and the glints (3), all on the root so the game draws them in that order
  assert.deepEqual(out.venomoth, [['Body', 0, 'weighted'], ['Shell', 0, 'weighted'], ['Pupil', 0, 'weighted'], ['Glint', 0, 'weighted']]);
  assert.deepEqual(out.weights, [[0, [['Head', 1.0]]], [1, [['Head', 1.0]]]]);
  // on one joint already: only the order changes; already drawn in order: nothing does
  assert.deepEqual(out['same joint'], [['Body', 0, 'weighted'], ['Shell', 4, 'rigid'], ['Pupil', 4, 'rigid']]);
  assert.deepEqual(out['in order'], [['Shell', 0, 'weighted'], ['Pupil', 4, 'rigid']]);
});

test('3DS models: a battle motion\'s faces play from its eye and mouth tracks, a cell held to the next key (Tepig\'s attack)', { skip: !python }, () => {
  const out = JSON.parse(run(`
import ast, json
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
want = {'_cell_value', '_face_offset', '_faces_moved', '_expression_keys'}
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name in want]
scope = {}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
# an eye sheet two cells wide (scale 2), resting at translation (1, 0); a mouth at (1, 0.75), scale 1
eye = {'unit': 0, 'scale': (2.0, 1.0), 'translation': (1.0, 0.0)}
mouth = {'unit': 0, 'scale': (1.0, 1.0), 'translation': (1.0, 0.75)}
faces = [('eye', [(0, eye, 'Eye', 0.0)]), ('mouth', [(0, mouth, 'Mouth', 0.0)])]
# the attack: the eye's translation U keyed 1 -> 0.5 (the determined column) at frame 3 and back at 6, with a slope
# that drifts the curve between keys off the cells; no mouth track
step = lambda keys: [(f, v, 0.3) for f, v in keys]
uv = {'Eye': {0: [[], [], [], step([(0, 1.0), (2, 1.0), (3, 0.5), (5, 0.5), (6, 1.0)]), []]}}
moved = scope['_faces_moved'](faces, lambda key, unit: uv.get(key, {}).get(unit), hold=True)
keys = scope['_expression_keys']([0, 1, 2, 3, 4, 5, 6, 7])
# a hit drawn out (_hit_timeline): fractional frames, a cell until the next key
slow = scope['_expression_keys']([0, 1.5, 2.5, 2.9, 3.0, 6.0])
blink = scope['_faces_moved'](faces, lambda key, unit: uv.get(key, {}).get(unit))
print(json.dumps({'attack': {m: [[f, list(o)] for f, o in keys(off)] for m, ((_, off),) in moved},
                  'hit': [[f, list(o)] for f, o in slow(moved[0][1][0][1])],
                  'blink': [m for m, _ in blink]}))
`));
  // the eye reads the next column (-1 = 2 x (0.5 - 1)) from frame 3 to 5, exactly, and its keys are only where it changes
  assert.deepEqual(out.attack.eye, [[0, [0, 0]], [3, [-1, 0]], [6, [0, 0]], [7, [0, 0]]]);
  // a layer the motion doesn't move is still named, where it rests (the game keeps the last animation's place)
  assert.deepEqual(out.attack.mouth, [[0, [0, 0]], [7, [0, 0]]]);
  assert.deepEqual(out.hit, [[0, [0, 0]], [4, [-1, 0]], [5, [0, 0]]]);
  // the blinks move only the layers a face table names
  assert.deepEqual(out.blink, ['eye']);
});

test('3DS smoke puffs stay round when Torkoal stretches its smoke joints', { skip: !python }, () => {
  run(`
import ast, math, mat4
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name == '_puff_scale']
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'))
for x, y in [(2, 0.5), (0.4, 1.5), (0.06, 0.06)]:
    skin = mat4.mul(mat4.euler((0.4, 1, 2)), mat4.scaling((x, y, 1)))
    a, b = _puff_scale(skin)
    assert math.isclose(x*a, y*b) and math.isclose(a*b, 1)
assert _puff_scale(mat4.scaling((0, 0, 1))) == (1, 1)
`);
});

test('Torkoal and Weezing blend the puff sheet alpha without changing Gastly’s cutout', { skip: !python }, () => {
  const result = JSON.parse(run(`
import ast, json
from types import SimpleNamespace as NS
tree = ast.parse(open(sys.argv[1] + '/convert.py', encoding='utf-8').read())
scope = dict(FragmentBlending=NS, OutputBlendEffect=NS(ALPHA_BLEND='blend'),
             BlendFactor=NS(SRC_ALPHA='alpha', INV_SRC_ALPHA='inverse'))
body = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in ('_drawn_as', '_puff_blending')]
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
out = []
for soft in (True, True, False):
    mat = NS(fragment_blending=NS(effect='cut'))
    scope['_puff_blending'](mat, soft)
    assert mat.is_translucent and mat.no_depth_update and mat.fragment_blending.no_depth_update
    out.append(vars(mat.fragment_blending))
print(json.dumps(out))
`));
  assert.deepEqual(result[0], { effect: 'blend', source_factor: 'alpha', dest_factor: 'inverse',
    alpha_test_threshold_0: 7, alpha_test_threshold_1: 7, alpha_test_op: 0, depth_compare: 3, no_depth_update: true });
  assert.deepEqual(result[1], result[0]);
  assert.equal(result[2].effect, 'cut');
});

test('Weezing’s vent masks draw only at the gas points, with no solid connectors', { skip: !python }, () => {
  run(`
import ast
tree = ast.parse(open(sys.argv[1] + '/convert.py', encoding='utf-8').read())
body = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in ('_gas_billboards', '_vent_materials')]
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'))
point = lambda mat: (0, 'mesh', mat, (1,2,3), 5, 12, 2, ((5,1.0),))
attack = point('FireGeomA')
vents = [point('FireGeomB1'), point('FireGeomB2')]
effect = dict(visibility={'mesh': [True,False]}, uv={'FireGeomB1': {}, 'FireGeomB2': {}})
gated = _vent_materials(vents + [attack], effect)
assert gated == {'FireGeomB1', 'FireGeomB2'}
assert not _vent_materials(vents, dict(effect, visibility={}))
out, omit = _gas_billboards(vents + [attack], gated)
assert omit == {'FireCoreB1', 'FireCoreB2'}
assert out[-1] == attack and len(out) == 17
for vent in vents:
    masks = [p for p in out if p[2] == vent[2]]
    assert [p[6] for p in masks] == list(range(8))
    assert all(p[:6] == vent[:6] and p[7] == vent[7] for p in masks)
assert _gas_billboards([attack], gated) == ([attack], set())
`);
});

test('3DS smoke combines independent idle cycles and hides Weezing’s vents on the original frames', { skip: !python }, () => {
  run(`
import ast, math, gfmotion
tree = ast.parse(open(sys.argv[1] + '/convert.py', encoding='utf-8').read())
body = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in ('_effect_idle', '_gas_cells', '_cell_value')]
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'))
bone = lambda n: dict(tracks=[[(0, 1, 0), (n//2, 2, 0), (n, 1, 0)]] * 3 + [[]] * 6)
idle = dict(frames=80, bones={'Body': bone(80)}, visibility={'attack': [False]*81})
mask = [1 <= f % 25 <= 15 for f in range(101)]
vents = {k: mask for k in ('FireGeomB1', 'FireGeomB2', 'FireCoreB1', 'FireCoreB2')}
effect = dict(frames=100, bones={k: bone(100) for k in ('FeelerX', 'FeelerY')}, visibility=vents)
combined = _effect_idle(idle, effect)
assert combined['frames'] == 400 and combined['visibility']['attack'] == [False]*401
# Keep the particle's trajectory, including its outward motion on the frame
# when it disappears. Hiding it by folding the parent back produces a streak.
for name in ('FeelerX', 'FeelerY'):
    for track in combined['bones'][name]['tracks'][:3]:
        assert gfmotion.evaluate_track(track, 16, 1) > gfmotion.evaluate_track(track, 15, 1)
effect['uv'] = {mesh: {0: [[], [], [], [(0,0,0),(3,-0.125,0),(5,-0.25,0)], []]}
                for mesh in ('FireGeomB1', 'FireGeomB2')}
for mesh in ('FireGeomB1', 'FireGeomB2'):
    cells = _gas_cells(combined, effect, mesh, mesh, range(401))
    assert [cell is not None for cell in cells] == mask[:-1]*4 + [False]
    assert cells[:6] == cells[100:106] == [None, 0, 0, 1, 1, 2]
    assert cells[15:17] == [2,None]
    # Non-looping moves read their own keys at the retimed frame.
    assert _gas_cells(effect, None, mesh, mesh, [16,15.5,4,1]) == [None, 2, 1, 0]
assert [f for f,v,_ in combined['bones']['Body']['tracks'][0] if v == 2] == [40,120,200,280,360]
assert len(effect['bones']['FeelerX']['tracks'][0]) == 3
assert _effect_idle(idle, dict(frames=300, bones={}, visibility={})) is idle
`);
});

test('3DS smoke reads the original puff cells and mask offsets at the sampled frame', { skip: !python }, () => {
  run(`
import ast, gfmotion
from types import SimpleNamespace as NS
tree = ast.parse(open(sys.argv[1] + '/convert.py', encoding='utf-8').read())
want = {'_effect_tracks', '_cell_value', '_expression_keys', '_uv_keys', 'channel_keys', 'thin'}
body = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in want]
IRTextureUVTrack = IRKeyframe = IRMaterialTrack = NS
Interpolation = NS(CONSTANT='C', LINEAR='L')
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'))
tc = dict(unit=0, scale=(1,1), translation=(0,0))
geo = [('puff','FireGeomA',0,tc,True), ('core','FireCoreA',0,tc,False)]
clip = dict(uv={'FireGeomA': {0: [[], [], [], [(0,0,0),(3,-0.125,0),(5,-0.25,0)], []]},
                'FireCoreA': {0: [[], [], [], [], [(0,0,0),(10,1,0)]]}})
puff, core = _effect_tracks(geo, clip, clip, [0, 2, 3, 5, 10], False)
assert not puff.loop and not core.loop
assert [(k.frame, k.value) for k in puff.texture_uv_tracks[0].translation_u] == [(0,0),(2,-0.125),(3,-0.25),(4,-0.25)]
assert core.texture_uv_tracks[0].translation_v[-1].value == 1
assert not _effect_tracks(geo, dict(uv={}), dict(uv={}), range(4), True)
# Secondary units can become the first exported layer, as on Grimer.
tc = dict(unit=1, scale=(2,3), translation=(0.25,0.5))
layers = [('part','Glow',0,tc,False)]
fx = dict(uv={'Glow': {1: [[],[],[],[(0,0.25,0),(10,0.75,0)],[(0,0.5,0),(10,1.5,0)]]}})
track, = _effect_tracks(layers, fx, fx, range(11), True)
u, = track.texture_uv_tracks
assert track.loop and u.texture_index == 0 and u.translation_u[-1].value == 1
assert u.translation_v[-1].value == 3 and u.translation_v[-1].frame == 10
reset, = _effect_tracks(layers, fx, dict(uv={}), range(4), False)
assert all(k.value == 0 for k in reset.texture_uv_tracks[0].translation_v)
`);
});

test('3DS smoke follows all weighted joints in the animated billboard parent’s space', { skip: !python }, () => {
  run(`
import ast, mat4
tree = ast.parse(open(sys.argv[1] + '/convert.py', encoding='utf-8').read())
body = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == '_puff_position']
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'))
fields = [dict(world_matrix=mat4.translation((1,0,0)))]
skin = [mat4.translation((4,0,0)), mat4.translation((0,8,0))]
assert _puff_position(skin, fields, 0, (2,3,0), [(0,3),(1,1)]) == [0,5,0]
`);
});

test('both smoke fixes rebuild on Ultra Sun and Ultra Moon as well as Sun and Moon', () => {
  const { version, remade } = require('../scripts/3ds2pkx/remade.json');
  assert.ok(version >= 48);
  assert.deepEqual(remade[48], [110]);
  for (const number of [110, 324]) assert.ok(remade[47].includes(number));
});

test('parallel idle effects include material-only loops without a species allowlist', { skip: !python }, () => {
  run(`
import ast
from types import SimpleNamespace as NS
tree = ast.parse(open(sys.argv[1] + '/convert.py', encoding='utf-8').read())
body = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == '_idle_effect']
gfmotion = NS(read_gfmotion=lambda clip: clip)
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'))
clip = dict(loop=True, frames=200, bones={}, visibility={}, uv={'Glow': {}})
assert _idle_effect([None]*25 + [clip]) is clip
assert _idle_effect([None]*25 + [dict(clip, loop=False)]) is None
assert _idle_effect([None]*25) is None
`);
  const {version, remade} = require('../scripts/3ds2pkx/remade.json');
  assert.ok(version >= 49);
  assert.equal(new Set(remade[49]).size, 69);
  for (const n of [4, 15, 92, 109, 110, 324, 599, 789, 790, 806]) assert.ok(remade[49].includes(n));
});

test('effect constants drive tint and transparency independently of the texture offsets', { skip: !python }, () => {
  run(SETUP + `
import copy, gfmotion
from types import SimpleNamespace as NS
want = {'_effect_colours', '_merged', 'channel_keys', 'thin'}
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name in want]
scope.update(copy=copy, gfmotion=gfmotion, Interpolation=NS(LINEAR=1), IRKeyframe=NS)
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
glow = material(tex_coords=[], blend_enabled=True)
fx = dict(frames=8, constants={'Light': {0: [[(0,0.5,0),(8,1,0)],[],[],[(0,0,0),(8,1,0)]]}})
keys = scope['_effect_colours']({'Light':glow}, fx, {}, REGS)['Light']
assert set(keys) == {'diffuse_r','alpha'}
assert keys['diffuse_r'][0].value == 0.5 and keys['diffuse_r'][-1].value == 1
assert keys['alpha'][0].value == 1/255 and keys['alpha'][-1].value == 0
base = NS(material_mesh_name='mesh', diffuse_r=None, diffuse_g=None, diffuse_b=None, alpha=None, texture_uv_tracks=[1])
other = copy.copy(base)
other.alpha, other.diffuse_r, other.texture_uv_tracks = keys['alpha'], keys['diffuse_r'], [2]
combined, = scope['_merged']([base, other])
assert combined.texture_uv_tracks == [1,2] and combined.diffuse_r and combined.alpha
assert not base.diffuse_r and base.texture_uv_tracks == [1]
`);
});
