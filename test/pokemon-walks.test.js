'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const zlib = require('node:zlib');
const hsd = require('../src/hsd-model');
const field = require('../src/hero-field');
const pose = require('../src/walk-pose');
const walk = require('../src/pokemon-walk');
const walkFile = require('../src/walk-file');
const walks = require('../src/walks');
const motions = require('../src/walk-motions');
const { walkWorkerCount } = require('../src/walk-pool');
const port = require('../src/port');
const { ownWalk } = require('../src/own-walk');

// A Pokémon on two legs: each joint's name, the one it's on, and its place. Thighs, shins and feet, a body, a head.
const BIPED = [['Root', -1, [0, 0, 0]], ['Waist', 0, [0, 5, 0]], ['Head', 1, [0, 3, 0.5]],
  ['LThigh', 1, [1, -0.4, 0]], ['LLeg', 3, [0, -2.2, 0.4]], ['LFoot', 4, [0, -2, -0.4]],
  ['RThigh', 1, [-1, -0.4, 0]], ['RLeg', 6, [0, -2.2, 0.4]], ['RFoot', 7, [0, -2, -0.4]]];
const joints = (size = 1) => BIPED.map(([name, parent, at]) => ({ name, parent, classicalScale: false, scale: [1, 1, 1], rotation: [0, 0, 0], translation: at.map(v => v * size) }));
const valuesOf = list => Float32Array.from(list.flatMap(joint => [...joint.scale, ...joint.rotation, ...joint.translation]));
// Its model: points round each joint (a foot's down to the ground)
function biped(size = 1) {
  const list = joints(size), position = [], drawIndex = [];
  list.forEach((joint, j) => {
    if (!j) return;
    const low = /Foot/.test(joint.name) ? -0.4 : -0.5;
    for (let k = 0; k < 24; k++) {
      const angle = k / 24 * 2 * Math.PI, wide = joint.name === 'Waist' ? 1 : 0.45;
      position.push(Math.cos(angle) * wide * size, (k % 2 ? 0.5 : low) * size, Math.sin(angle) * wide * size);
      drawIndex.push(j);
    }
  });
  return { joints: list, inverseBind: list.map(() => null), draw: list.map((_, joint) => ({ parts: [{ joint, weight: 1, inverse: false }], node: null })),
    shapes: [{ position: Float32Array.from(position), drawIndex: Uint16Array.from(drawIndex), index: Uint16Array.from({ length: 60 }, (_, k) => k) }] };
}
const idleOf = model => ({ frames: 20, values: Float32Array.from({ length: 20 * model.joints.length * 9 }, (_, i) => valuesOf(model.joints)[i % (model.joints.length * 9)]) });

// Those joints as a motion of the 3DS games': a walk with each foot back along the ground, then up and forward
function bipedMotion() {
  const bones = joints(), model = biped(), world = pose.worlds(bones, valuesOf(bones)), frames = 24, count = bones.length, values = new Float32Array(frames * count * 9);
  for (let f = 0; f < frames; f++) {
    values.set(valuesOf(bones), f * count * 9);
    const posed = new pose.Pose(bones, values, f * count * 9);
    posed.put(1, [0, 4.8, 0]);
    for (const [hip, knee, foot, from] of [[3, 4, 5, 0], [6, 7, 8, 12]]) {
      const t = ((f + from) % frames) / frames, down = t < 0.6;
      const z = down ? 1 - 2 * t / 0.6 : -1 + 2 * (t - 0.6) / 0.4, y = down ? 0 : Math.sin((t - 0.6) / 0.4 * Math.PI) * 0.8;
      posed.bend(hip, knee, foot, pose.add(pose.place(world[foot]), [0, y, z]));
    }
  }
  const names = bones.map(({ name, parent, scale, rotation, translation }) => ({ name, parent, classicalScale: false, rest: [...scale, ...rotation, ...translation], stand: [...scale, ...rotation, ...translation] }));
  names[0].name = 'Origin';
  return { joints: names, cloud: pose.vertices(model, world), walk: { frames, values }, run: null, stand: { frames: 10, values: Float32Array.from({ length: 10 * count * 9 }, (_, i) => valuesOf(bones)[i % (count * 9)]) } };
}

// Where a joint is on each frame of a clip
const path3 = (model, clip, j) => Array.from({ length: clip.frames }, (_, f) => pose.place(pose.worlds(model.joints, clip.values, f * model.joints.length * 9)[j]));

test('a made-up walk: each foot goes back along the ground at the speed it goes forward, and comes up to swing', () => {
  const model = biped(), made = ownWalk(model, [idleOf(model)], [{ part: 'head', joint: 2 }]);
  assert.equal(made.legs.length, 2, 'it stands on two legs');
  for (const clip of [made.walk, made.run]) {
    assert.ok(clip.speed > 0);
    for (const foot of [5, 8]) {
      const at = path3(model, clip, foot), low = Math.min(...at.map(p => p[1])), high = Math.max(...at.map(p => p[1]));
      assert.ok(low > 0.3 && low < 0.55, `on the ground (${low})`);
      assert.ok(high > low + 0.3, 'and up to swing');
      const planted = at.map((p, f) => [p, at[(f + 1) % at.length]]).filter(([a, b]) => a[1] < low + 0.02 && b[1] < low + 0.02 && b[2] < a[2]);
      assert.ok(planted.length >= 3);
      for (const [a, b] of planted) assert.ok(Math.abs(a[2] - b[2] - clip.speed) < 0.06 * Math.max(1, clip.speed), `it doesn't slide (${a[2] - b[2]}, ${clip.speed})`);
    }
  }
  assert.ok(made.run.speed > made.walk.speed);
});

test('one that stands off the ground floats on, leaning into it', () => {
  const model = biped();
  model.joints[1].translation[1] += 6;
  const made = ownWalk(model, [idleOf(model)], []);
  assert.equal(made.walk.floats, true);
  assert.equal(made.walk.speed, 0);
});

test('a model made from the 3DS games\' has their motion as it is', () => {
  const model = biped(), motion = bipedMotion();
  assert.equal(walk.sameSkeleton(model, motion), 0);
  const made = walk.fromMotion(model, motion, [idleOf(model)]);
  assert.equal(made.exact, true);
  const count = model.joints.length * 9;
  for (let j = 1; j < model.joints.length; j++) for (let c = 0; c < 9; c++) assert.ok(Math.abs(made.walk.values[5 * count + j * 9 + c] - motion.walk.values[5 * count + j * 9 + c]) < 1e-6);
  assert.ok(Math.abs(made.walk.speed - 2 / 0.6 / 24) < 0.02, `as fast as its feet go back (${made.walk.speed})`);
});

test('a 3DS motion on another model: scaled to it, its feet on the ground', () => {
  const model = biped(1.6), motion = bipedMotion();
  model.joints[3].translation[1] -= 0.3;   // (not quite those proportions)
  assert.equal(walk.sameSkeleton(model, motion), -1);
  const made = walk.fromMotion(model, motion, [idleOf(model)], [{ part: 'head', joint: 2 }]);
  assert.equal(made.exact, false);
  assert.deepEqual([5, 8].map(j => motion.joints[made.map[j]].name), ['LFoot', 'RFoot']);
  assert.equal(made.walk.legs.length, 2);
  assert.ok(made.unlike < 0.12 && made.torn < 0.05, `like the 3DS games' (${made.unlike}, ${made.torn})`);
  for (const foot of [5, 8]) {
    const at = path3(model, made.walk, foot), slide = Math.max(...at.map(p => p[2])) - Math.min(...at.map(p => p[2]));
    assert.ok(slide > 2 && slide < 4.5, `steps of its size (${slide})`);
    assert.ok(Math.min(...at.map(p => p[1])) > 0.2);
  }
  assert.ok(made.walk.speed > 0.15 && made.walk.speed < 0.35);
});

test('a 3DS motion on a model that stands another way in battle: it keeps its own way of standing', () => {
  // crouched, and looking up
  const model = biped(1.2), values = valuesOf(model.joints), size = model.joints.length * 9, stands = new pose.Pose(model.joints, values), feet = [5, 8].map(j => stands.place(j));
  stands.put(1, pose.sub(stands.place(1), [0, 1.4, 0]));
  for (const [hip, knee, foot, at] of [[3, 4, 5, feet[0]], [6, 7, 8, feet[1]]]) { const turn = pose.turnOf(stands.world[foot]); stands.bend(hip, knee, foot, at, [0, 0, 1]); stands.setTurn(foot, turn); }
  stands.turn(2, pose.turnAbout([1, 0, 0], -0.5));
  const idle = { frames: 20, values: Float32Array.from({ length: 20 * size }, (_, i) => values[i % size]) }, made = walk.fromMotion(model, bipedMotion(), [idle], [{ part: 'head', joint: 2 }]);
  assert.equal(made.stance, 'idle');
  const body = path3(model, made.walk, 1), base = stands.place(1)[1];
  for (const [, y] of body) assert.ok(Math.abs(y - base) < 0.5, `as low as it stands (${y}, ${base})`);
  for (const f of [0, 7, 15]) {
    const turn = pose.mul3(pose.turnOf(pose.worlds(model.joints, made.walk.values, f * size)[2]), pose.transpose3(pose.turnOf(stands.world[2])));
    assert.ok(turn[0] + turn[4] + turn[8] > 2.95, 'and looking where it looks');
  }
  for (const foot of [5, 8]) {
    const at = path3(model, made.walk, foot), low = Math.min(...at.map(p => p[1])), slide = Math.max(...at.map(p => p[2])) - Math.min(...at.map(p => p[2]));
    assert.ok(Math.abs(low - feet[0][1]) < 0.15, `its feet on the ground (${low})`);
    assert.ok(Math.max(...at.map(p => p[1])) > low + 0.4 && slide > 1, 'and up, and forward');
  }
  assert.ok(made.walk.speed > 0.05);
});

// A .dat of blocks (hero-field.test.js's): `build(alloc, point)` lays them out and returns the scene_data root's offset
function datFile(build) {
  const chunks = [], pointers = [];
  let size = 0;
  const alloc = bytes => { const block = { at: size, buffer: Buffer.alloc(bytes) }; chunks.push(block.buffer); size += bytes; return block; };
  const point = (block, offset, target) => { block.buffer.writeUInt32BE(target.at ?? target, offset); pointers.push(block.at + offset); };
  alloc(0x20);
  const root = build(alloc, point), data = Buffer.concat(chunks), relocations = Buffer.alloc(pointers.length * 4), name = Buffer.from('scene_data\0', 'latin1');
  pointers.sort((a, b) => a - b).forEach((at, i) => relocations.writeUInt32BE(at, i * 4));
  const table = Buffer.alloc(8), header = Buffer.alloc(0x20);
  table.writeUInt32BE(root, 0);
  header.writeUInt32BE(0x20 + data.length + relocations.length + table.length + name.length, 0);
  header.writeUInt32BE(data.length, 4);
  header.writeUInt32BE(pointers.length, 8);
  header.writeUInt32BE(1, 12);
  return Buffer.concat([header, data, relocations, table, name]);
}
// The biped's joints as a .dat, its animation list pointing at `trees` (made by `build`)
function skeletonDat(build = null) {
  return datFile((alloc, point) => {
    const list = joints(), blocks = list.map(joint => {
      const block = alloc(0x40);
      joint.scale.forEach((v, k) => block.buffer.writeFloatBE(v, 0x20 + k * 4));
      joint.translation.forEach((v, k) => block.buffer.writeFloatBE(v, 0x2c + k * 4));
      return block;
    });
    const last = new Map();
    list.forEach(({ parent }, j) => {
      if (parent < 0) return;
      if (last.has(parent)) point(blocks[last.get(parent)], 0x0c, blocks[j]); else point(blocks[parent], 0x08, blocks[j]);
      last.set(parent, j);
    });
    const set = alloc(0x10), models = alloc(8), scene = alloc(0x10);
    if (build) point(set, 4, build(alloc, point));
    point(set, 0, blocks[0]); point(models, 0, set); point(scene, 0, models);
    return scene.at;
  });
}

test('a model is known by its joints\' turns, scales and places, and nothing else of it', () => {
  const bytes = skeletonDat(), hash = walkFile.hashOf(bytes);
  assert.match(hash, /^[0-9a-f]{16}$/);
  // FNV-1a over the 36 bytes at 0x14 of each joint, in the tree's order
  let expected = 0xcbf29ce484222325n;
  for (const joint of joints()) {
    const at = Buffer.alloc(36);
    [...joint.rotation, ...joint.scale, ...joint.translation].forEach((v, k) => at.writeFloatBE(v, k * 4));
    for (const byte of at) expected = ((expected ^ BigInt(byte)) * 0x100000001b3n) & ((1n << 64n) - 1n);
  }
  assert.equal(hash, expected.toString(16).padStart(16, '0'));
  const marked = skeletonDat((alloc, point) => { const list = alloc(8); point(list, 0, alloc(0x14)); return list; });
  assert.equal(walkFile.hashOf(marked), hash);
});

test('a walk in the game\'s file is what was made, read back as the game reads animations', () => {
  const model = biped(), motion = bipedMotion(), made = walk.fromMotion(model, motion, [idleOf(model)]);
  const blob = walkFile.blobOf(model, made, idleOf(model), { low: [-1, 0, -1], high: [1.5, 9, 2] });
  assert.equal(blob.readUInt32BE(0), 0, 'it walks on feet');
  assert.equal(blob.readFloatBE(4), 24);
  assert.ok(Math.abs(blob.readFloatBE(8) - made.walk.speed) < 1e-6);
  assert.equal(blob.readFloatBE(0x0c), 0, 'no run');
  assert.deepEqual([0x20, 0x24, 0x28, 0x2c].map(at => blob.readFloatBE(at)), [9, 2, 1, 1.5]);
  const size = blob.readUInt32BE(0x38), data = blob.subarray(0x40, 0x40 + size), pointers = new Set();
  for (let i = 0; i < blob.readUInt32BE(0x3c); i++) pointers.add(blob.readUInt32BE(0x40 + size + i * 4));
  const bytes = skeletonDat((alloc, point) => {
    const block = alloc(size), list = alloc(0x10);
    data.copy(block.buffer);
    for (const at of pointers) point(block, at, block.at + data.readUInt32BE(at));
    point(list, 0, block.at + blob.readUInt32BE(0x18));
    point(list, 4, block.at + blob.readUInt32BE(0x30));
    return list;
  });
  const back = hsd.parseClip(field.asPkx(bytes), 0);
  assert.equal(back.frames, 24);
  let most = 0;
  for (let f = 0; f < 24; f++) for (let j = 1; j < model.joints.length; j++) for (let c = 0; c < 9; c++) {
    const at = (f * model.joints.length + j) * 9 + c;
    most = Math.max(most, Math.abs(back.values[at] - made.walk.values[at]));
  }
  assert.ok(most < 0.012, `within ${most}`);
});

test('the game\'s file lists its walks by hash, each on a 32-byte boundary', () => {
  const file = walkFile.fileOf(new Map([['ff00000000000001', Buffer.alloc(0x50, 1)], ['0a00000000000002', Buffer.alloc(0x44, 2)]]));
  assert.equal(file.toString('latin1', 0, 4), 'CWLK');
  assert.deepEqual([4, 8, 12].map(at => file.readUInt32BE(at)), [1, 2, 0]);
  assert.equal(file.readBigUInt64BE(0x10), 0x0a00000000000002n);
  assert.equal(file.readBigUInt64BE(0x20), 0xff00000000000001n);
  for (const [row, size, byte] of [[0x10, 0x44, 2], [0x20, 0x50, 1]]) {
    const at = file.readUInt32BE(row + 8);
    assert.equal(at % 32, 0);
    assert.equal(file.readUInt32BE(row + 12), size);
    assert.equal(file[at], byte);
  }
});

test('the 3DS games\' motions file', () => {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'walks-')), file = path.join(folder, 'walks.bin');
  try {
    // one bone, one point, a walk of 3 frames that turns about X, no run, a standing frame
    const f32 = (...list) => { const out = Buffer.alloc(list.length * 4); list.forEach((v, i) => out.writeFloatLE(v, i * 4)); return out; };
    const u16 = (...list) => { const out = Buffer.alloc(list.length * 2); list.forEach((v, i) => out.writeUInt16LE(v & 0xffff, i * 2)); return out; };
    const rest = [1, 1, 1, 0, 0, 0, 0, 2, 0], held = skip => rest.map((v, c) => (c === skip ? null : f32(v)));
    const moving = held(3);
    moving[3] = Buffer.concat([f32(-0.5, 0.25), u16(0, 4, -2)]);   // the lowest, the step, then steps: -0.5, 0.5, 0
    const bytes = Buffer.concat([u16(1, 1, 3, 0, 1), Buffer.from([0xff, 0xff, 6]), Buffer.from('Origin'), f32(...rest), f32(...rest), u16(0), f32(1, 2, 3), u16(1 << 3), ...moving, u16(0), ...held(-1)]);
    const packed = zlib.deflateSync(bytes), header = Buffer.from(JSON.stringify({ version: motions.VERSION, pokemon: [{ n: 25, f: 0, w: 0, at: 0, size: packed.length }] }));
    const start = Buffer.alloc(8);
    start.write('PKWK', 'latin1');
    start.writeUInt32LE(header.length, 4);
    fs.writeFileSync(file, Buffer.concat([start, header, packed]));
    const opened = motions.openMotions(file), found = opened.find(25, 3, true);   // (a look it hasn't: its plain one's)
    assert.equal(found.joints[0].name, 'Origin');
    assert.equal(found.joints[0].parent, -1);
    assert.deepEqual(found.cloud, [{ joint: 0, at: [1, 2, 3] }]);
    assert.equal(found.walk.frames, 3);
    assert.deepEqual([0, 1, 2].map(f => found.walk.values[f * 9 + 3]), [-0.5, 0.5, 0]);
    assert.equal(found.walk.values[7], 2);
    assert.equal(found.run, null);
    assert.equal(found.stand.frames, 1);
    assert.equal(opened.find(26), null);
    opened.close();
  } finally { fs.rmSync(folder, { recursive: true, force: true }); }
});

test('the walks kept: the 3DS games\' before a made-up one, and none an older launcher made', () => {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'walks-')), out = path.join(folder, 'pokemon-walks.bin');
  try {
    assert.equal(walks.compile(folder, out), 0);
    const hash = '00000000000000aa';
    fs.writeFileSync(path.join(folder, walks.keptName(hash, false)), Buffer.alloc(0x40, 1));
    fs.writeFileSync(path.join(folder, `${hash}-0o.walk`), Buffer.alloc(0x40, 9));
    assert.equal(walks.compile(folder, out), 1);
    assert.equal(fs.readFileSync(out)[0x20], 1);
    fs.writeFileSync(path.join(folder, walks.keptName(hash, true)), Buffer.alloc(0x40, 2));
    assert.equal(walks.compile(folder, out), 1);
    assert.equal(fs.readFileSync(out)[0x20], 2);
    walks.tidy(folder);
    assert.deepEqual(fs.readdirSync(folder).filter(name => name.endsWith('.walk')).sort(), [walks.keptName(hash, true), walks.keptName(hash, false)].sort());
  } finally { fs.rmSync(folder, { recursive: true, force: true }); }
});

test('parallel walk worker sizing matches model making and honors WALKS_JOBS', () => {
  assert.equal(walkWorkerCount(0, {}), 0);
  assert.equal(walkWorkerCount(1, {}), 1);
  assert.equal(walkWorkerCount(10, { WALKS_JOBS: '3' }), 3);
  assert.equal(walkWorkerCount(2, { WALKS_JOBS: '8' }), 2);
  assert.equal(walkWorkerCount(50, { WALKS_JOBS: '32' }), 16);
  const cmd = port.walksCommand('/tmp/rom.3ds', '/tmp/walks.bin', 'linux', {});
  assert.ok(Number(cmd.env.WALKS_JOBS) >= 1 && Number(cmd.env.WALKS_JOBS) <= 16);
  const explicit = port.walksCommand('/tmp/rom.3ds', '/tmp/walks.bin', 'linux', { WALKS_JOBS: '2' });
  assert.equal(explicit.env.WALKS_JOBS, '2');
});

test('tidy removes stale per-worker partial walk files', () => {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'walks-'));
  try {
    const keep = walks.keptName('00000000000000ab', true);
    fs.writeFileSync(path.join(folder, keep), Buffer.alloc(16));
    fs.writeFileSync(path.join(folder, `${keep}.part`), Buffer.alloc(8));
    fs.writeFileSync(path.join(folder, `${keep}.1234.2.part`), Buffer.alloc(8));
    walks.tidy(folder);
    assert.deepEqual(fs.readdirSync(folder), [keep]);
  } finally { fs.rmSync(folder, { recursive: true, force: true }); }
});

test('a -walks hint drops the run clip even when making an own walk without 3DS motions', () => {
  const model = biped(), idle = idleOf(model), pkx = Buffer.alloc(0x80);
  const made = walks.make({ model, pkx, idle, clips: [idle] }, null, 'db5d9412ba08ffda');
  assert.ok(made.walk);
  assert.equal(made.run, null);
});
