'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const zlib = require('node:zlib');
const hsd = require('../src/hsd-model');
const retarget = require('../src/hero-retarget');
const gx = require('../src/gx-texture');
const { decodePng } = require('../src/pokemon-packs');
const modelImport = require('../src/model-import');

// --- a .glb made here ---------------------------------------------------------------------------------------------

function png(width, height, rgba) {
  const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
  const crc = bytes => { let c = 0xffffffff; for (const b of bytes) c = crcTable[(c ^ b) & 0xff] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
  const chunk = (type, body) => { const head = Buffer.alloc(8), tail = Buffer.alloc(4); head.writeUInt32BE(body.length, 0); head.write(type, 4, 'latin1'); tail.writeUInt32BE(crc(Buffer.concat([Buffer.from(type, 'latin1'), body])), 0); return Buffer.concat([head, body, tail]); };
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0); ihdr.writeUInt32BE(height, 4); ihdr[8] = 8; ihdr[9] = 6;
  const rows = Buffer.alloc((width * 4 + 1) * height);
  for (let y = 0; y < height; y++) Buffer.from(rgba.subarray(y * width * 4, (y + 1) * width * 4)).copy(rows, y * (width * 4 + 1) + 1);
  return Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]);
}

// A two-bone column 1.8 m tall (a hip joint at the bottom, a chest joint halfway up), its top half on the chest, with
// a red texture and one animation that bends the chest 90 degrees about Z over a second. Options: no skin, alpha mode.
function makeGlb({ skinned = true, alphaMode = 'OPAQUE', triangles = 0 } = {}) {
  const parts = [], views = [], accessors = [];
  let length = 0;
  const add = (array, componentType, type, count, extra = {}) => {
    const bytes = Buffer.from(array.buffer, array.byteOffset, array.byteLength);
    const pad = (4 - (length % 4)) % 4;
    if (pad) { parts.push(Buffer.alloc(pad)); length += pad; }
    views.push({ buffer: 0, byteOffset: length, byteLength: bytes.length });
    parts.push(bytes); length += bytes.length;
    accessors.push({ bufferView: views.length - 1, componentType, type, count, ...extra });
    return accessors.length - 1;
  };
  // rings of four vertices at heights 0, 0.9 and 1.8, width 0.4
  const heights = [0, 0.45, 0.9, 1.35, 1.8], positions = [], normals = [], uvs = [], joints = [], weights = [];
  heights.forEach((y, ring) => [[-0.2, -0.2], [0.2, -0.2], [0.2, 0.2], [-0.2, 0.2]].forEach(([x, z], k) => {
    positions.push(x, y, z); normals.push(x * 5, 0, z * 5); uvs.push(k / 4, y / 1.8);
    joints.push(0, 1, 0, 0);
    const up = y > 0.9 ? 1 : y < 0.9 ? 0 : 0.5;
    weights.push(1 - up, up, 0, 0);
  }));
  const index = [];
  for (let ring = 0; ring + 1 < heights.length; ring++) for (let k = 0; k < 4; k++) {
    const a = ring * 4 + k, b = ring * 4 + (k + 1) % 4, c = a + 4, d = b + 4;
    index.push(a, b, d, a, d, c);
  }
  for (let extra = 0; extra < triangles; extra++) index.push(0, 1, 5);
  const attributes = { POSITION: add(new Float32Array(positions), 5126, 'VEC3', positions.length / 3, { min: [-0.2, 0, -0.2], max: [0.2, 1.8, 0.2] }),
    NORMAL: add(new Float32Array(normals), 5126, 'VEC3', normals.length / 3), TEXCOORD_0: add(new Float32Array(uvs), 5126, 'VEC2', uvs.length / 2) };
  if (skinned) { attributes.JOINTS_0 = add(new Uint8Array(joints), 5121, 'VEC4', joints.length / 4); attributes.WEIGHTS_0 = add(new Float32Array(weights), 5126, 'VEC4', weights.length / 4); }
  const indices = add(new Uint16Array(index), 5123, 'SCALAR', index.length);
  const red = new Uint8Array(16 * 16 * 4);
  for (let i = 0; i < red.length; i += 4) red.set([200, 30, 20, alphaMode === 'OPAQUE' ? 255 : i < red.length / 2 ? 255 : 0], i);
  const image = png(16, 16, red), imageView = (() => { const pad = (4 - (length % 4)) % 4; if (pad) { parts.push(Buffer.alloc(pad)); length += pad; } views.push({ buffer: 0, byteOffset: length, byteLength: image.length }); parts.push(image); length += image.length; return views.length - 1; })();
  const json = { asset: { version: '2.0' }, scene: 0, scenes: [{ nodes: [0] }],
    nodes: [{ name: 'Armature', children: skinned ? [1, 3] : [3] }, { name: 'Hips', translation: [0, 0, 0], children: [2] }, { name: 'Chest', translation: [0, 0.9, 0] },
      { name: 'Body', mesh: 0, ...(skinned ? { skin: 0 } : {}) }],
    meshes: [{ primitives: [{ attributes, indices, material: 0 }] }],
    materials: [{ name: 'Red', alphaMode, pbrMetallicRoughness: { baseColorTexture: { index: 0 } } }],
    textures: [{ source: 0 }], images: [{ bufferView: imageView, mimeType: 'image/png' }],
    accessors, bufferViews: views, buffers: [{ byteLength: 0 }] };
  if (skinned) {
    const inverse = new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -0.9, 0, 1]);
    json.skins = [{ joints: [1, 2], inverseBindMatrices: add(inverse, 5126, 'MAT4', 2) }];
    const half = Math.SQRT1_2;
    const times = add(new Float32Array([0, 1]), 5126, 'SCALAR', 2, { min: [0], max: [1] }), turns = add(new Float32Array([0, 0, 0, 1, 0, 0, half, half]), 5126, 'VEC4', 2);
    json.animations = [{ name: 'Bend', samplers: [{ input: times, output: turns, interpolation: 'LINEAR' }], channels: [{ sampler: 0, target: { node: 2, path: 'rotation' } }] }];
  }
  json.buffers[0].byteLength = length;
  const bin = Buffer.concat(parts), jsonBytes = Buffer.from(JSON.stringify(json));
  const jsonChunk = Buffer.concat([jsonBytes, Buffer.alloc((4 - (jsonBytes.length % 4)) % 4, 0x20)]), binChunk = Buffer.concat([bin, Buffer.alloc((4 - (bin.length % 4)) % 4)]);
  const header = Buffer.alloc(12), jh = Buffer.alloc(8), bh = Buffer.alloc(8);
  header.writeUInt32LE(0x46546c67, 0); header.writeUInt32LE(2, 4); header.writeUInt32LE(12 + 8 + jsonChunk.length + 8 + binChunk.length, 8);
  jh.writeUInt32LE(jsonChunk.length, 0); jh.writeUInt32LE(0x4e4f534a, 4); bh.writeUInt32LE(binChunk.length, 0); bh.writeUInt32LE(0x004e4942, 4);
  return Buffer.concat([header, jh, jsonChunk, bh, binChunk]);
}

const decodeImage = bytes => { const image = decodePng(Buffer.from(bytes), { maxSide: 8192 }); return { width: image.width, height: image.height, rgba: image.rgba }; };

// The model's vertices as drawn, at rest or at one frame of a clip (model-rig.js's sums)
function drawn(model, values = model.joints.flatMap(j => [...j.scale, ...j.rotation, ...j.translation])) {
  const mul = (a, b) => { const o = new Array(16); for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3]; return o; };
  const world = [];
  model.joints.forEach((joint, j) => { const local = retarget.jointLocal(values.slice(j * 9, j * 9 + 3), values.slice(j * 9 + 3, j * 9 + 6), values.slice(j * 9 + 6, j * 9 + 9)); world.push(joint.parent >= 0 ? mul(world[joint.parent], local) : local); });
  const draws = model.draw.map(({ parts }) => { const m = new Array(16).fill(0); for (const { joint, weight, inverse } of parts) { const p = inverse ? mul(world[joint], Array.from(model.inverseBind[joint])) : world[joint]; for (let e = 0; e < 16; e++) m[e] += p[e] * weight; } return m; });
  const out = [];
  for (const shape of model.shapes) for (let i = 0; i < shape.drawIndex.length; i++) {
    const m = draws[shape.drawIndex[i]], [x, y, z] = shape.position.subarray(i * 3, i * 3 + 3);
    out.push([m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14]]);
  }
  return out;
}
const near = (points, target, tolerance = 0.01) => points.some(p => Math.hypot(p[0] - target[0], p[1] - target[1], p[2] - target[2]) < tolerance);

test('a rigged .glb becomes a model the game\'s format reads back: skeleton, mesh at rest, texture', () => {
  const { pkx, info } = modelImport.convert(makeGlb(), { decodeImage });
  const model = hsd.parseModel(pkx);
  assert.equal(model.joints.length, 4);                      // root, mesh owner, hips, chest
  assert.deepEqual(info.jointNames, ['Hips', 'Chest']);
  assert.equal(info.triangles, 32);
  assert.ok(Math.abs(info.height - 18) < 1e-6);              // metres made the game's units
  assert.deepEqual(model.joints[3].translation.map(v => Math.round(v * 1000) / 1000), [0, 9, 0]);
  const rest = drawn(model);
  for (const y of [0, 4.5, 9, 13.5, 18]) for (const [x, z] of [[-2, -2], [2, -2], [2, 2], [-2, 2]]) assert.ok(near(rest, [x, y, z]), `a vertex at ${x} ${y} ${z}`);
  assert.equal(model.textures.length, 1);
  assert.equal(model.textures[0].width, 16);
  const [r, g, b] = model.textures[0].rgba;
  assert.ok(Math.abs(r - 200) < 12 && g < 45 && b < 40, `red, not ${r} ${g} ${b}`);
});

test('its animation plays as the .glb\'s: the chest bent 90 degrees at the end, the hips still', () => {
  const { pkx, info } = modelImport.convert(makeGlb(), { decodeImage });
  assert.deepEqual(info.clips, [{ name: 'Bend', frames: 31 }]);
  const model = hsd.parseModel(pkx), clip = hsd.parseClip(pkx, 0), n = model.joints.length;
  assert.equal(clip.frames, 30);
  const last = drawn(model, Array.from(clip.values.subarray(29 * n * 9, 30 * n * 9)));
  // at frame 29 of 30 the chest has turned 87 degrees: the top ring (9 above the chest) lies out along -X
  const angle = Math.PI / 2 * 29 / 30, top = [-9 * Math.sin(angle), 9 + 9 * Math.cos(angle), 0];
  assert.ok(last.some(p => Math.hypot(p[0] - (top[0] + 2 * Math.cos(angle)), p[1] - (top[1] + 2 * Math.sin(angle)), p[2] - 2) < 0.05), 'the top ring turned');
  assert.ok(near(last, [-2, 0, -2]) && near(last, [2, 4.5, 2]), 'the bottom stays put');
});

test('a mesh with no skin is imported still, and says it can\'t move', () => {
  const { pkx, info } = modelImport.convert(makeGlb({ skinned: false }), { decodeImage });
  const model = hsd.parseModel(pkx);
  assert.equal(info.joints, 0);
  assert.equal(info.clips.length, 0);
  assert.ok(info.warnings.some(text => /no skeleton/.test(text)));
  assert.ok(near(drawn(model), [2, 18, 2]));
});

test('a cut-out material keeps its alpha (RGB5A3) and is drawn translucent', () => {
  const { pkx, info } = modelImport.convert(makeGlb({ alphaMode: 'MASK' }), { decodeImage });
  assert.equal(info.materials[0].format, 'RGB5A3');
  const model = hsd.parseModel(pkx), alphas = model.textures[0].rgba.filter((_, i) => i % 4 === 3);
  assert.ok(alphas.includes(255) && alphas.includes(0));
  assert.equal(model.materials[0].xlu, true);
  assert.equal(model.materials[0].zUpdate, true);
});

test('what it can\'t take, it says so', () => {
  assert.throws(() => modelImport.convert(Buffer.from('not a model at all'), { decodeImage }), /isn't a .glb/);
  assert.throws(() => modelImport.convert(makeGlb({ triangles: 150001 }), { decodeImage }), /Reduce it first/);
});

test('the texture encoders give what gx-texture.js decodes', () => {
  const rgba = new Uint8Array(8 * 8 * 4);
  for (let i = 0; i < 64; i++) rgba.set([i * 4, 255 - i * 4, 128, i < 32 ? 255 : 0], i * 4);
  const cmpr = gx.decode(14, 8, 8, modelImport.encodeCmpr(rgba, 8, 8));
  for (let i = 0; i < 64; i++) assert.ok(Math.abs(cmpr[i * 4] - rgba[i * 4]) < 24 && Math.abs(cmpr[i * 4 + 1] - rgba[i * 4 + 1]) < 24, `CMPR texel ${i}`);
  const rgb5a3 = gx.decode(5, 8, 8, modelImport.encodeRgb5a3(rgba, 8, 8));
  for (let i = 0; i < 64; i++) assert.ok(Math.abs(rgb5a3[i * 4] - rgba[i * 4]) < 18 && Math.abs(rgb5a3[i * 4 + 3] - rgba[i * 4 + 3]) < 40, `RGB5A3 texel ${i}`);
});

test('turns stay continuous, and weights come in tenths', () => {
  assert.deepEqual(modelImport.nearestEuler([-Math.PI + 0.01, 0, 0], [Math.PI - 0.01, 0, 0]).map(v => Math.round(v * 100) / 100), [Math.round((Math.PI + 0.01) * 100) / 100, 0, 0]);
  assert.deepEqual(modelImport.quantize([[4, 0.62], [7, 0.31], [9, 0.05], [2, 0.02]]), [[4, 0.6], [7, 0.3], [9, 0.1]]);
});

test('imported characters are kept in their own folder, listed, read and removed', () => {
  const fs = require('node:fs'), os = require('node:os'), path = require('node:path');
  const store = require('../src/model-import-store');
  const userData = fs.mkdtempSync(path.join(os.tmpdir(), 'model-import-'));
  try {
    const { pkx, info } = modelImport.convert(makeGlb(), { decodeImage });
    const entry = store.save(userData, { label: 'Tall Column', glb: Buffer.from('glb'), pkx, info });
    assert.match(entry.id, /^import:tall-column-[0-9a-f]{6}$/);
    assert.deepEqual(store.list(userData).map(each => [each.id, each.label, each.joints]), [[entry.id, 'Tall Column', 2]]);
    assert.ok(store.readModel(userData, entry.id).equals(pkx));
    assert.equal(store.folderOf(userData, 'import:../../etc'), null);
    assert.equal(store.remove(userData, 'wes'), false);
    assert.equal(store.remove(userData, entry.id), true);
    assert.deepEqual(store.list(userData), []);
  } finally { fs.rmSync(userData, { recursive: true, force: true }); }
});

test('Customize lists an imported character with its own animations then Wes\'s; it plays either game\'s story, not online battles', () => {
  const colors = require('../src/hero-colors');
  colors.setImported([{ id: 'import:tall-column-abc123', label: 'Tall Column', joints: 2, clips: [{ name: 'Bend', frames: 31 }] },
    { id: 'import:statue-def456', label: 'Statue', joints: 0, clips: [] }, { id: 'wes', label: 'not an import' }]);
  try {
    assert.deepEqual(colors.heroesFor('xd').slice(-2).map(hero => hero.id), ['import:tall-column-abc123', 'import:statue-def456']);
    const motions = colors.motionsOf('import:tall-column-abc123');
    assert.deepEqual(motions.slice(0, 2).map(m => [m.id, m.label]), [['own:0', 'Bend'], ['idle', 'Standing']]);
    assert.ok(motions.slice(1).every(m => m.wes));
    assert.deepEqual(colors.motionsOf('import:statue-def456').map(m => m.id), ['still']);
    const looks = colors.normalizeLooks({ shown: 'import:tall-column-abc123', online: 'import:tall-column-abc123', story: 'import:tall-column-abc123' });
    assert.deepEqual([looks.shown, looks.online, looks.story], ['import:tall-column-abc123', null, 'import:tall-column-abc123']);
    assert.equal(colors.storyHero(looks, 'colosseum'), 'import:tall-column-abc123');
    assert.equal(colors.storyHero(looks, 'xd'), 'import:tall-column-abc123');
    assert.equal(colors.hero('wes').imported, undefined);
  } finally { colors.setImported([]); }
});

test('joints the game\'s moves leave still weigh their vertices on the joint above, so the model looks the same with fewer envelopes', () => {
  const full = modelImport.convert(makeGlb(), { decodeImage }), folded = modelImport.convert(makeGlb(), { decodeImage, still: new Set([1]) });
  const a = hsd.parseModel(full.pkx), b = hsd.parseModel(folded.pkx);
  assert.ok(b.draw.length < a.draw.length);
  assert.ok(b.draw.every(({ parts }) => parts.every(({ joint }) => joint !== 3)), 'nothing on the chest joint');
  for (const p of drawn(a)) assert.ok(near(drawn(b), p), `the same at rest: ${p}`);
  // two fifths at most
  const coarse = hsd.parseModel(modelImport.convert(makeGlb(), { decodeImage, weights: { steps: 5, joints: 2 } }).pkx);
  assert.ok(coarse.draw.every(({ parts }) => parts.length <= 2 && parts.every(({ weight }) => Math.abs(weight * 5 - Math.round(weight * 5)) < 1e-6)));
});

test('a folded hip can share a vertex with the moving chest', () => {
  const { pkx } = modelImport.convert(makeGlb(), { decodeImage, still: new Set([0]), weights: { steps: 5, joints: 2 } });
  const model = hsd.parseModel(pkx);
  assert.ok(model.draw.some(({ parts }) => parts.length === 2 && parts.some(p => p.joint === 1)));
  for (const { parts } of model.draw) for (const { joint, inverse } of parts)
    if (inverse) assert.ok(model.inverseBind[joint], 'missing inverse bind for joint ' + joint);
  assert.ok(near(drawn(model), [2, 9, 2]));
});

// A figure 1.8 m tall standing on two legs: hips at 0.9 m with a chest above and a leg each side (0.15 m out), each part a
// box of the mesh weighted to its own joint. No texture, no animation.
function makeLeggedGlb() {
  const parts = [], views = [], accessors = [];
  let length = 0;
  const add = (array, componentType, type, count, extra = {}) => {
    const bytes = Buffer.from(array.buffer, array.byteOffset, array.byteLength), pad = (4 - (length % 4)) % 4;
    if (pad) { parts.push(Buffer.alloc(pad)); length += pad; }
    views.push({ buffer: 0, byteOffset: length, byteLength: bytes.length });
    parts.push(bytes); length += bytes.length;
    accessors.push({ bufferView: views.length - 1, componentType, type, count, ...extra });
    return accessors.length - 1;
  };
  // joints (skin order): hips, chest, left leg, right leg, at these world places
  const places = [[0, 0.9, 0], [0, 1.35, 0], [0.15, 0.9, 0], [-0.15, 0.9, 0]];
  const positions = [], joints = [], weights = [], index = [];
  const box = (x, y0, y1, half, joint) => {
    const first = positions.length / 3;
    for (const y of [y0, y1]) for (const [dx, dz] of [[-1, -1], [1, -1], [1, 1], [-1, 1]]) { positions.push(x + dx * half, y, dz * half); joints.push(joint, 0, 0, 0); weights.push(1, 0, 0, 0); }
    for (let k = 0; k < 4; k++) { const a = first + k, b = first + (k + 1) % 4; index.push(a, b, b + 4, a, b + 4, a + 4); }
  };
  box(0, 0.9, 1.3, 0.2, 0); box(0, 1.3, 1.8, 0.2, 1); box(0.15, 0, 0.9, 0.06, 2); box(-0.15, 0, 0.9, 0.06, 3);
  const attributes = { POSITION: add(new Float32Array(positions), 5126, 'VEC3', positions.length / 3, { min: [-0.21, 0, -0.2], max: [0.21, 1.8, 0.2] }),
    JOINTS_0: add(new Uint8Array(joints), 5121, 'VEC4', joints.length / 4), WEIGHTS_0: add(new Float32Array(weights), 5126, 'VEC4', weights.length / 4) };
  const indices = add(new Uint16Array(index), 5123, 'SCALAR', index.length);
  const inverse = new Float32Array(places.flatMap(([x, y, z]) => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -x, -y, -z, 1]));
  const json = { asset: { version: '2.0' }, scene: 0, scenes: [{ nodes: [0] }],
    nodes: [{ name: 'Armature', children: [1, 5] }, { name: 'Hips', translation: [0, 0.9, 0], children: [2, 3, 4] }, { name: 'Chest', translation: [0, 0.45, 0] },
      { name: 'LeftLeg', translation: [0.15, 0, 0] }, { name: 'RightLeg', translation: [-0.15, 0, 0] }, { name: 'Body', mesh: 0, skin: 0 }],
    meshes: [{ primitives: [{ attributes, indices }] }], skins: [{ joints: [1, 2, 3, 4], inverseBindMatrices: add(inverse, 5126, 'MAT4', 4) }],
    accessors, bufferViews: views, buffers: [{ byteLength: length }] };
  const bin = Buffer.concat(parts), jsonBytes = Buffer.from(JSON.stringify(json));
  const jsonChunk = Buffer.concat([jsonBytes, Buffer.alloc((4 - (jsonBytes.length % 4)) % 4, 0x20)]), binChunk = Buffer.concat([bin, Buffer.alloc((4 - (bin.length % 4)) % 4)]);
  const header = Buffer.alloc(12), jh = Buffer.alloc(8), bh = Buffer.alloc(8);
  header.writeUInt32LE(0x46546c67, 0); header.writeUInt32LE(2, 4); header.writeUInt32LE(12 + 8 + jsonChunk.length + 8 + binChunk.length, 8);
  jh.writeUInt32LE(jsonChunk.length, 0); jh.writeUInt32LE(0x4e4f534a, 4); bh.writeUInt32LE(binChunk.length, 0); bh.writeUInt32LE(0x004e4942, 4);
  return Buffer.concat([header, jh, jsonChunk, bh, binChunk]);
}

test('a rigged model with no legs the game\'s moves can be put on is refused, saying what to fix; one on two legs, or with no skeleton, is kept', () => {
  // the column: rigged, its mesh all down its middle, so no leg either side
  const column = modelImport.convert(makeGlb(), { decodeImage });
  assert.throws(() => modelImport.checkStands(column.pkx, column.info),
    /^Error: This model doesn't stand on two feet: .*each leg is weighted to its own bones .*then import it again\.$/);
  const legged = modelImport.convert(makeLeggedGlb(), { decodeImage });
  assert.deepEqual(legged.info.jointNames, ['Hips', 'Chest', 'LeftLeg', 'RightLeg']);
  assert.doesNotThrow(() => modelImport.checkStands(legged.pkx, legged.info));
  const statue = modelImport.convert(makeGlb({ skinned: false }), { decodeImage });
  assert.doesNotThrow(() => modelImport.checkStands(statue.pkx, statue.info));
});

test('the import worker refuses a model with no legs, and converts one on two', async () => {
  const { Worker } = require('node:worker_threads'), path = require('node:path');
  const ask = glb => new Promise((resolve, reject) => {
    const worker = new Worker(path.join(__dirname, '..', 'src', 'model-import-worker.js'));
    worker.once('message', message => { worker.terminate(); resolve(message); });
    worker.once('error', reject);
    worker.postMessage({ glb, images: {} });
  });
  const refused = await ask(makeGlb());
  assert.match(refused.error, /doesn't stand on two feet/);
  assert.equal(refused.pkx, undefined);
  const kept = await ask(makeLeggedGlb());
  assert.equal(kept.error, undefined);
  assert.equal(kept.info.joints, 4);
});
