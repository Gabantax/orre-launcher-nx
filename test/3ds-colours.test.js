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

test('3DS colours: greys, white and black stay as they are, and alpha is kept', { skip: !python }, () => {
  assert.equal(run(`
import colour
px = bytes([239, 239, 239, 255, 0, 0, 0, 128, 255, 255, 255, 0, 116, 116, 116, 7])
print(colour.vivid(px) == px)
`), 'True');
});

test('3DS colours: a pale texture comes out more colourful, its hue and lightness about the same', { skip: !python }, () => {
  const [skin, yellow, blue, alpha] = JSON.parse(run(`
import colour, json
out = colour.vivid(bytes([238, 138, 119, 255, 240, 225, 120, 255, 123, 174, 214, 255, 238, 138, 119, 9]))
print(json.dumps([list(out[i:i + 4]) for i in range(0, 16, 4)]))
`));
  // Charmeleon's salmon skin: redder (the gap between red and the others grows), not darker than it was by much
  assert.ok(skin[0] >= 238 && skin[1] < 125 && skin[2] < 105, String(skin));
  // Pikachu's yellow and Mudkip's blue keep their hue: yellow is still mostly red and green, blue mostly blue
  assert.ok(yellow[0] > 230 && yellow[1] > 200 && yellow[2] < 80, String(yellow));
  assert.ok(blue[2] > 214 && blue[0] < 123 && Math.abs(blue[1] - 174) < 10, String(blue));
  // the same colour gives the same result, whatever its alpha
  assert.deepEqual(alpha, [...skin.slice(0, 3), 9]);
});

test('3DS colours: every colour stays inside 0..255 and the converter uses it', { skip: !python }, () => {
  assert.equal(run(`
import colour
px = bytes(c for r in range(0, 256, 17) for g in range(0, 256, 17) for b in range(0, 256, 17) for c in (r, g, b, 255))
out = colour.vivid(px)
assert len(out) == len(px) and all(0 <= c <= 255 for c in out)
assert all(out[i + 3] == 255 for i in range(0, len(out), 4))
src = open(sys.argv[1] + '/convert.py', encoding='utf-8').read()
assert 'colour.vivid(px)' in src
print('ok')
`), 'ok');
});

test('3DS colours: painted shading stays a shade, not an orange patch, and a hair darker gets the full change', { skip: !python }, () => {
  const [fur, shade, hair, plainShade] = JSON.parse(run(`
import colour, json
# Fennekin's fur (most of the texture), its painted tan shading and a yellow a hair darker than the fur
px = bytes([240, 215, 115, 255] * 200 + [191, 147, 75, 255] * 60 + [232, 208, 112, 255] * 20)
out = colour.vivid(px)
alone = colour.vivid(bytes([191, 147, 75, 255]))
print(json.dumps([list(out[0:3]), list(out[800:803]), list(out[1040:1043]), list(alone[0:3])]))
`));
  // the fur gets the full change whatever else the texture has
  assert.deepEqual(fur, JSON.parse(run(`
import colour, json
print(json.dumps(list(colour.vivid(bytes([240, 215, 115, 255]))[0:3])))
`)));
  // the shade keeps most of its blue (tan), where on its own it would turn orange-gold
  assert.ok(plainShade[2] < 20, String(plainShade));
  assert.ok(shade[2] > 50 && Math.abs(shade[0] - 191) < 12 && Math.abs(shade[1] - 147) < 8, String(shade));
  // a yellow a hair darker than the fur is no shade of it: the full change, so no ring where two textures meet
  assert.ok(hair[2] < 20, String(hair));
});

test('3DS colours: bases() can be passed in, as the HD pack regrade does, with the same result', { skip: !python }, () => {
  assert.equal(run(`
import colour
px = bytes([240, 215, 115, 255] * 200 + [191, 147, 75, 255] * 60 + [181, 83, 57, 255] * 40)
print(colour.vivid(px) == colour.vivid(px, of=colour.bases(px)) and colour.vivid(px, of=[]) != colour.vivid(px))
`), 'True');
});

test('3DS colours: a darker tone of the same colour gets the full change, not a greyer patch', { skip: !python }, () => {
  const [fur, throat, alone] = JSON.parse(run(`
import colour, json
# Furret's cream fur (most of the texture) and the darker cream painted on its throat, the same hue
px = bytes([239, 218, 185, 255] * 200 + [202, 180, 151, 255] * 30)
out = colour.vivid(px)
alone = colour.vivid(bytes([202, 180, 151, 255]))
print(json.dumps([list(out[0:3]), list(out[800:803]), list(alone[0:3])]))
`));
  // the throat changes as it would on its own: as much richer as the fur round it, not held back as a warm shade
  assert.deepEqual(throat, alone);
  assert.ok(throat[2] < 140 && fur[2] < 170, String([fur, throat]));
});
