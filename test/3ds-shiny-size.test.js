'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const DIR = path.join(__dirname, '..', 'scripts', '3ds2pkx');
const python = ['python3', 'python'].find(name => spawnSync(name, ['--version']).status === 0);

function run(code) {
  const result = spawnSync(python, ['-I', '-X', 'utf8', '-c', `import sys; sys.path.insert(0, sys.argv[1])\n${code}`, DIR],
    { encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr);
  return JSON.parse(result.stdout);
}

// Some of convert.py's functions on their own (the whole module needs the add-on).
const SETUP = `
import ast, json
from types import SimpleNamespace as NS
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
body = [n for n in ast.parse(src).body if isinstance(n, ast.FunctionDef) and n.name in ('_shiny_materials', '_put_away')
        or isinstance(n, ast.Assign) and any(getattr(t, 'id', '') == 'PUT_AWAY' for t in n.targets)]
scope = {'IRKeyframe': lambda frame, value, interpolation: NS(frame=frame, value=value),
         'IRBoneTrack': lambda **k: NS(**k), 'Interpolation': NS(LINEAR='linear')}
exec(compile(ast.Module(body=body, type_ignores=[]), 'convert.py', 'exec'), scope)
`;

test('3DS models: a shiny\'s colours outside its textures are read and added (Ponyta\'s blue flames)', { skip: !python }, () => {
  const out = run(`${SETUP}
import struct, rom3ds
blob = bytes([2])   # as the ROM has Ponyta's: how many, then a name, which colour, and what is added to it
for index, by in ((3, (-0.663, 0.118, 0.729, 0.0)), (4, (-0.553, 0.075, 2.0, 0.0))):
    blob += b'FireStenA\\0' + bytes([index])
    blob += bytes(-len(blob) % 4) + struct.pack('<4f', *by)
found = rom3ds.read_shiny_constants(blob)
orange = {'constants': [(1.0, 1.0, 1.0, 1.0)] * 3 + [(0.922, 0.357, 0.0, 0.498), (0.937, 0.675, 0.0, 0.498)]}
mats = {'FireStenA': orange, 'BodyA': {'constants': [(1.0, 1.0, 1.0, 0.0)]}}
out = scope['_shiny_materials'](mats, found + [('Gone', 0, (1, 1, 1, 1)), ('BodyA', 5, (1, 1, 1, 1))])
print(json.dumps({'names': [(n, i) for n, i, _ in found], 'colours': [[round(c, 2) for c in k] for k in out['FireStenA']['constants'][3:]],
                  'kept': orange['constants'][3][0], 'body': out['BodyA'] == mats['BodyA'],
                  'none': [rom3ds.read_shiny_constants(b) for b in (b'', bytes(8), b'\\x05FireStenA')]}))
`);
  assert.deepEqual(out.names, [['FireStenA', 3], ['FireStenA', 4]]);
  assert.deepEqual(out.colours, [[0.26, 0.48, 0.73, 0.5], [0.38, 0.75, 1, 0.5]]);   // blue, no more than full
  assert.equal(out.kept, 0.922);   // the normal model's own colours stay
  assert.equal(out.body, true);
  assert.deepEqual(out.none, [[], [], []]);   // most Pokémon have none
});

test('3DS models: what a motion hides all through is put away in the body (Snivy\'s vines)', { skip: !python }, () => {
  const out = run(`${SETUP}
names = ['Origin', 'Spine', 'Vine1', 'Vine2']
bones = [{'parent_index': p, 'position': (0.0, y, 0.0), 'scale': (1.0, 1.0, 1.0), 'rotation': (0.0, 0.0, 0.0), 'local_matrix': None}
         for p, y in ((None, 0.0), (0, 1.0), (1, 0.5), (2, 0.5))]
def mesh(name, *on):
    return name, 'Body', {'id': name, 'bone_weights': NS(assignments=[(0, [(n, 1.0) for n in on])], bone_name=None)}
geometry = [mesh('Body', 'Spine'), mesh('VineSkin', 'Vine1', 'Vine2')]
key = lambda v: [NS(frame=0.0, value=v), NS(frame=9.0, value=v)]
far = lambda: NS(bone_index=3, location=[[], key(527.6), []], scale=[[], [], []])
sampled = {0: [far()], 8: [far()]}   # the idle leaves the second vine joint 527 m off; the attack shows the vines
motions = {0: {'visibility': {'VineSkin': [False] * 10}}, 8: {'visibility': {'VineSkin': [False] * 5 + [True] * 5}}}
scope['_put_away'](sampled, [0, 8], motions, {0: 10, 8: 10}, geometry, bones, names)
print(json.dumps({str(m): {str(t.bone_index): {'y': [k.value for k in t.location[1]], 'scale': [[k.value for k in c] for c in t.scale]}
                           for t in sampled[m]} for m in sampled}))
`);
  assert.deepEqual(out['0']['3'].y, [0.5, 0.5]);                       // the idle: at rest...
  assert.deepEqual(out['0']['2'].scale, [[0.01, 0.01], [0.01, 0.01], [0.01, 0.01]]);   // ...and small
  assert.deepEqual(out['8']['3'].y, [527.6, 527.6]);                    // the attack: as the 3DS has it
  assert.deepEqual(out['8']['2'].scale, [[1, 1], [1, 1], [1, 1]]);
  assert.deepEqual(Object.keys(out['0']).sort(), ['2', '3']);           // the body's own joints aren't touched
});
