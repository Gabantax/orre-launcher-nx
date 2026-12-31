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

test('3DS pictures: a cloud drawn by its far side shows around the body inside it, not over it (Gastly)', { skip: !python }, () => {
  const [middle, edge] = JSON.parse(run(`
import json, portrait
def quad(z, half, colour, outward, **extra):
    v = [(-half, -half, z), (half, -half, z), (half, half, z), (-half, half, z)]
    faces = [[0, 1, 2], [0, 2, 3]] if outward > 0 else [[0, 2, 1], [0, 3, 2]]
    return dict(vertices=v, faces=faces, normals=[(0.0, 0.0, outward)] * 6, uvs=[(0.0, 0.0)] * 6, image=None,
                wrap=('REPEAT', 'REPEAT'), kind='opaque', lit=False, head=[0.0] * 4, flat=colour, **{'cull': False, **extra})
ball = quad(0.0, 1.0, (0, 0, 0, 255), 1.0, cull=True)
cloud = [dict(quad(3.0, 3.0, (200, 150, 220, 255), 1.0), cull_front=True),    # its near side, facing the viewer
         dict(quad(-3.0, 3.0, (200, 150, 220, 255), -1.0), cull_front=True)]  # its far side, facing away
size = 64
px = portrait._draw(cloud + [ball], size, (-4.0, -4.0, 8.0))
at = lambda x, y: list(px[(y * size + x) * 4:(y * size + x) * 4 + 4])
print(json.dumps([at(32, 32), at(6, 32)]))
`));
  assert.deepEqual(middle, [0, 0, 0, 255], 'the ball shows through the cloud');
  assert.deepEqual(edge, [200, 150, 220, 255], 'the cloud shows around the ball');
});

test('3DS models: a see-through shell drawn before the solid part inside it shows only its far side (Spiritomb)', { skip: !python }, () => {
  const [spiritomb, after, solid, inside] = JSON.parse(run(`
import ast, json
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
fn = next(n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name == '_enclosing_cores')
scope = {}
exec(compile(ast.Module(body=[fn], type_ignores=[]), 'convert.py', 'exec'), scope)
enclosing = scope['_enclosing_cores']

def cube(half):
    return [(x, y, z) for x in (-half, half) for y in (-half, half) for z in (-half, half)]

def model(shell, face, face_half=1.0):
    gf = {'meshes': [{'submeshes': [{'name': 'Swirl', 'positions': cube(3.0)}]},
                     {'submeshes': [{'name': 'Face', 'positions': cube(face_half)}]}]}
    return enclosing(gf, {'Swirl': shell, 'Face': face}, {})

swirl = dict(shader='PDC_BodyGRE', blend_src=6, blend_dst=7, blend_enabled=True, depth_write=False,
             render_layer=1, render_priority=1)
face = dict(shader='PDC_pm_mikaruge_IncALW', blend_enabled=False, depth_write=True, render_layer=1, render_priority=2)
print(json.dumps([
    sorted(model(swirl, face)),
    sorted(model(swirl, dict(face, render_priority=0))),          # drawn before the shell: the shell covers it
    sorted(model(dict(swirl, depth_write=True), face)),           # a shell that writes depth hides it on the 3DS too
    sorted(model(swirl, face, face_half=4.0)),                    # not inside it
]))
`));
  assert.deepEqual(spiritomb, [[0, 0]], 'the swirl draws only its far side, so the face inside it shows');
  assert.deepEqual(after, []);
  assert.deepEqual(solid, []);
  assert.deepEqual(inside, []);
});

test('3DS pictures: a face is framed on eyes close together, and on the top of a Pokémon whose eyes are all over it (Stakataka)', { skip: !python }, () => {
  const [close, spread] = JSON.parse(run(`
import json, portrait
portrait._draw = lambda parts, size, window: bytearray(size * size * 4)   # only the framing is wanted here
def quad(x, y, half, **extra):
    v = [(x - half, y - half, 0.0), (x + half, y - half, 0.0), (x + half, y + half, 0.0), (x - half, y + half, 0.0)]
    return dict(vertices=v, faces=[[0, 1, 2], [0, 2, 3]], normals=[(0.0, 0.0, 1.0)] * 6, uvs=[(0.0, 0.0)] * 6, image=None,
                wrap=('REPEAT', 'REPEAT'), kind='opaque', lit=False, head=[0.0] * 4, flat=(90, 90, 90, 255), cull=False, **extra)
def window(eyes):
    layout = {}
    portrait.render([quad(0.0, 0.0, 5.0)] + [quad(x, y, 0.2, eye=True) for x, y in eyes], has_head=False, layout_cache=layout)
    view = [portrait._view(p) for e in eyes for p in quad(e[0], e[1], 0.2)['vertices']]
    body = [portrait._view(p) for p in quad(0.0, 0.0, 5.0)['vertices']]
    return [layout['face_window'], layout['body_window'], portrait._box(view), portrait._box(body)]
print(json.dumps([window([(-1.0, 2.0), (1.0, 2.0)]), window([(-4.0, 4.0), (4.0, 4.0), (-4.0, -4.0), (4.0, -4.0)])]))
`));
  const [face, body, eyes] = close;
  const side = Math.max((eyes[2] - eyes[0]) * 2, (eyes[3] - eyes[1]) * 3, body[2] * 0.12);
  assert.ok(Math.abs(face[2] - side) < 1e-9, 'eyes close together: twice as wide as they span, as before');
  assert.ok(Math.abs(face[0] - (eyes[0] + eyes[2] - side) / 2) < 1e-9);
  const [wide, wideBody, , box] = spread;
  assert.ok(Math.abs(wide[2] - wideBody[2] * 0.7) < 1e-9, 'eyes all over it: the face is 0.7 of the body picture');
  assert.ok(Math.abs(wide[0] + wide[2] / 2 - (box[0] + box[2]) / 2) < 1e-9, 'across its middle');
  assert.ok(Math.abs(wide[1] + wide[2] * 0.95 - box[3]) < 1e-9, 'with its top at the top of the picture');
});

test('3DS pictures: a face picture can be cropped closer and drawn the other way round, leaving the body picture alone', { skip: !python }, () => {
  const { windows, plain, mirrored, bodies } = JSON.parse(run(`
import json, portrait
from portrait import gftexture
gftexture.encode_png = lambda width, height, rgba: (width, bytes(rgba))
quad = lambda x, y, half, colour, **extra: dict(
    vertices=[(x - half, y - half, 0.0), (x + half, y - half, 0.0), (x + half, y + half, 0.0), (x - half, y + half, 0.0)],
    faces=[[0, 1, 2], [0, 2, 3]], normals=[(0.0, 0.0, 1.0)] * 6, uvs=[(0.0, 0.0)] * 6, image=None, wrap=('REPEAT', 'REPEAT'),
    kind='opaque', lit=False, head=[0.0] * 4, flat=colour, cull=False, **extra)
parts = [quad(0.0, 0.0, 5.0, (90, 90, 90, 255)), quad(-1.0, 2.0, 0.4, (250, 0, 0, 255), eye=True), quad(1.0, 2.0, 0.4, (0, 0, 250, 255), eye=True)]
def drawn(**how):
    layout = {}
    body, face = portrait.render(parts, has_head=False, layout_cache=layout, **how)
    return layout['face_window'], body[1], face
usual, cropped, turned = drawn(), drawn(crop=(0.5, 0.1, -0.2)), drawn(mirror=True)
rows = lambda face: [[list(face[1][(y * face[0] + x) * 4:(y * face[0] + x) * 4 + 3]) for x in range(face[0])] for y in range(0, face[0], 8)]
print(json.dumps(dict(windows=[usual[0], cropped[0]], plain=rows(usual[2]), mirrored=rows(turned[2]),
                      bodies=usual[1] == cropped[1] == turned[1])))
`));
  const [[x, y, side], [cx, cy, cside]] = windows, near = (a, b) => assert.ok(Math.abs(a - b) < 1e-9, `${a} for ${b}`);
  near(cside, side * 0.5);
  near(cx + cside / 2, x + side / 2 + side * 0.1);
  near(cy + cside / 2, y + side / 2 - side * 0.2);
  assert.deepEqual(mirrored, plain.map(row => [...row].reverse()));
  assert.notDeepEqual(mirrored, plain, 'the two eyes differ, so the picture does');
  assert.ok(bodies);
});

// convert.py's own functions `names`, without the model tools it imports: { scope } to call them in, its enums and
// _posed (here every joint where it rests) stood in for, and what they hand portrait.render in `drawn`
const converter = names => `
import ast, json, math, types
import portrait
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name in ${JSON.stringify(names)}]
class Names:
    def __getattr__(self, name): return name
drawn, posed_at = [], []
def render(parts, **how):
    drawn.append((parts, how))
    return 'body', 'face'
def stand(skeleton, order, bone_fields, motion, frame):
    posed_at.append((motion['name'], frame))
    return [[[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0]] for _ in bone_fields]
scope = dict(math=math, portrait=types.SimpleNamespace(render=render), _posed=stand, SkinType=Names(), OutputBlendEffect=Names(),
             LayerBlendMode=Names(), LightingModel=Names())
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
`;

// A body, an eye whose sheet is two cells side by side and mirrored up and down, and a fang one motion hides.
const creature = `
layer = types.SimpleNamespace(image=None, wrap_s=types.SimpleNamespace(value='REPEAT'), wrap_t=types.SimpleNamespace(value='MIRROR'), alpha_blend='NONE')
material = types.SimpleNamespace(texture_layers=[layer], fragment_blending=None, alpha=1.0, lighting='LIT', diffuse_color=(1.0, 1.0, 1.0))
mesh = lambda: types.SimpleNamespace(material=material, vertices=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)], normals=None, faces=[[0, 1, 2]],
    uv_layers=[types.SimpleNamespace(uvs=[(0.25, 0.25), (0.5, 0.25), (0.25, 0.75)])], color_layers=[], cull_back=False, cull_front=False,
    bone_weights=types.SimpleNamespace(type='RIGID', bone_name='Head'), parent_bone_index=0)
geometry = [(name, name, {'id': name}) for name in ('Body', 'Eye', 'Fang')]
meshes = [mesh() for _ in geometry]
bones = [{'name': 'Head', 'parent_index': None}]
cells = lambda *keys: {'Eye': {0: [[], [], [], [(f, u, 0.0) for f, u in keys], []]}}
motions = {0: dict(name='idle', visibility={}), 8: dict(name='attack', visibility={'Fang': [True, False]}, uv=cells((0, 0.0), (10, -0.5))),
           16: dict(name='hit', visibility={}, uv=cells((0, -0.5)))}
idle = [(None, [0])]
faces = [('Eye', [(0, {'unit': 0, 'scale': (1.0, 1.0), 'translation': (0.0, 0.0)}, 'Eye', 1.0)])]
`;

test('Crabrawler uses the open eye on both sides only for its shiny box icon', { skip: !python }, () => {
  const draws = JSON.parse(run(`${converter(['_menu_pictures', '_portraits', '_faces_moved', '_face_offset', '_cell_value'])}${creature}
import poses
motions[0]['uv'] = cells((0, 0.0))
motions[3] = motions[12] = motions[0]
meshes[1].uv_layers[0].uvs = [(-1, 0), (-0.75, 0), (-0.5, 0)]
def draw(**how):
    return scope['_portraits']({'skeleton': None}, None, meshes, geometry, bones, motions, idle, faces=faces, **how)
for p in poses.PICTURES[739]:
    scope['_menu_pictures'](draw, p, {}, print)
print(json.dumps([[how['only'], parts[1]['uvs'][0][0]] for parts, how in drawn]))
`));
  assert.deepEqual(draws, [['face', -1], ['body', -1], ['face', -1], ['body', -0.5]]);
});

test('3DS pictures: a posed picture is its motion\'s frame, with the eyes it has there and without what it hides, or another\'s', { skip: !python }, () => {
  const { usual, early, late, borrowed, at, how } = JSON.parse(run(`${converter(['_portraits', '_faces_moved', '_face_offset', '_cell_value'])}${creature}
def draw(**how):
    scope['_portraits']({'skeleton': None}, None, meshes, geometry, bones, motions, idle, faces=faces, **how)
    return [p['uvs'] for p in drawn[-1][0]]
print(json.dumps(dict(usual=draw(), early=draw(pose=(8, 0, 0, 0)), late=draw(pose=(8, 12, 30, -5), crop=(0.5, 0, 0), only='face'),
                      how=drawn[-1][1], borrowed=draw(pose=(8, 0, 0, 0), eyes=(16, 4)), at=posed_at)))
`));
  const open = [[0.25, 0.25], [0.5, 0.25], [0.25, 0.75]];
  assert.deepEqual(at, [['idle', 0], ['attack', 0], ['attack', 12], ['attack', 0]]);
  assert.deepEqual(usual, [open, open, open]);
  assert.deepEqual(early, [open, open, open]);
  // frame 12: the eye's other cell, no row of its mirrored sheet away (upside down); no fang
  assert.deepEqual(late, [open, open.map(([u, v]) => [u + 0.5, v])]);
  // the attack's pose and parts, with the hit's eyes
  assert.deepEqual(borrowed, [open, open.map(([u, v]) => [u + 0.5, v]), open]);
  assert.deepEqual([how.turned, how.tilted, how.crop, how.only], [30, -5, [0.5, 0, 0], 'face']);
});

test('3DS pictures: the two pictures can have different poses, and one that can\'t be drawn is the usual one', { skip: !python }, () => {
  const { one, two, missing, none, asked, said } = JSON.parse(run(`${converter(['_menu_pictures'])}
import poses
asked, said, cache = [], [], {}
def draw(motions, **how):
    if 'pose' not in how:
        assert how == {'portrait_cache': cache} and how['portrait_cache'] is cache
        if not motions: raise ValueError('nothing to draw')
        return 'usual body', 'usual face'
    asked.append(how)
    motion, only = motions[how['pose'][0]], how.get('only')
    return (None if only == 'face' else motion + ' body'), (None if only == 'body' else motion + ' face')
pictures = lambda posed, motions={3: 'bite', 6: 'jump'}: scope['_menu_pictures'](lambda **how: draw(motions, **how), posed, cache, said.append)
pose = poses._pose
print(json.dumps(dict(one=pictures(pose((3, 9, 0, 0), crop=(0.5, 0, 0), mirror=True)), two=pictures(pose((3, 9, 0, 0), (6, 2, 0, 0), crop=(0.5, 0, 0), eyes=(8, 25))),
                      missing=pictures(pose((3, 9, 0, 0), (99, 0, 0, 0))), none=pictures(None, {}), asked=asked, said=said)))
`));
  assert.deepEqual(one, { body: 'bite body', face: 'bite face' });
  assert.deepEqual(two, { body: 'jump body', face: 'bite face' });
  assert.deepEqual(missing, { body: 'usual body', face: 'usual face' }, 'both, not the posed face beside the usual body');
  assert.deepEqual(none, {}, 'the 3DS\'s own pictures stay');
  assert.deepEqual(asked.slice(0, 3).map(how => [how.pose[0], how.only ?? null, how.crop ?? null, how.mirror ?? false, how.eyes ?? null]),
    [[3, null, [0.5, 0, 0], true, null], [3, 'face', [0.5, 0, 0], false, [8, 25]], [6, 'body', null, false, [8, 25]]],
    'each is drawn once, the body uncropped, both with the borrowed eyes');
  assert.equal(said.length, 2);
});

test('3DS pictures: a part no motion the game plays shows is the pictures\' own where a pose shows it (Heatmor\'s tongue)', { skip: !python }, () => {
  const { posed, usual } = JSON.parse(run(`${converter(['_pictured_names'])}
motions = {0: dict(visibility={'Tongue': [False], 'Lid': [False]}), 1: dict(visibility={'Tongue': [False, True, False], 'Lid': [False, False]}), 3: dict(visibility={})}
names = lambda poses: sorted(scope['_pictured_names']({'Tongue', 'Lid', 'Spare'}, motions, poses))
print(json.dumps(dict(posed=names({1, 3, 99}), usual=[names(set()), names({0, 3})])))
`));
  assert.deepEqual(posed, ['Tongue']);
  assert.deepEqual(usual, [[], []]);
});

// Each batch of posed pictures and the converter version that made it. A version a player has made already is never made
// again, so a batch that is out stays as it is here, and a new or changed picture goes under a new version.
const POSED = {
  36: [495, 500, 518, 571, 607, 618, 656, 700, 702, 727, 745, 778],
  37: [543, 591, 594, 626, 660, 691, 711, 733, 747, 748, 756, 795],
  38: [533, 544, 566, 602, 604, 631, 637, 646, 712, 713, 715, 797],
  39: [545, 562, 581, 603, 605, 606, 611, 612, 615, 616, 652, 671, 689, 690, 695, 709, 717, 718, 739, 752, 768, 776, 794, 800],
  40: [551, 552, 633, 643, 644, 739],
  41: [510, 557, 579, 625, 645, 784],
  42: [530, 668, 676, 714, 738, 766],
  43: [561, 564, 584, 628, 663, 767],
  44: [635, 641, 642, 693, 716, 798],
};

test('3DS pictures: every Pokémon posed by hand is made again for players who have it already', { skip: !python }, () => {
  const { posed, forms, version, remade } = JSON.parse(run(`
import json, poses
listed = json.load(open(sys.argv[1] + '/remade.json', encoding='utf-8'))
print(json.dumps(dict(listed, posed=sorted(poses.PICTURES), forms=sorted(poses.FORMS))))
`));
  for (const [made, numbers] of Object.entries(POSED)) {
    assert.ok(Number(made) <= version);
    assert.deepEqual(numbers.filter(number => !remade[made].includes(number)), [], `version ${made}`);
  }
  assert.deepEqual(posed, [...new Set(Object.values(POSED).flat())].sort((a, b) => a - b), 'each posed Pokémon is in a batch above');
  assert.deepEqual(forms.filter(([number]) => !posed.includes(number)), [], 'a posed form is made again with its Pokémon');
});
