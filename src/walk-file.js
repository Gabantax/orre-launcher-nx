'use strict';

// The file of the Pokémon's walks for the game (COLO_POKEMON_WALKS; host/followers.c in the port), which the Pokémon
// following the player plays: for each model the game may show, its walk, run and way of standing (pokemon-walk.js) as
// animations the game's engine reads. A model is known by its skeleton (hashOf), whichever of its looks it is.
//
// Big-endian: 'CWLK', u32 version, u32 how many, u32 0; then for each, by its hash: u64 hash, u32 its place in the
// file, u32 its size. Each, at a multiple of 32 bytes: u32 flags (1: nothing of it walks on the ground), f32 the walk's
// frames and how far forward it goes in each, f32 the run's, u32 how many joints, u32 the walk's and the run's AnimJoint
// trees (0: none), f32 how tall it stands, how far it reaches forward and back and to a side, u32 the standing clip's
// tree, f32 its frames, u32 the data's size, u32 how many pointers; the data (offsets in it for pointers), and the places
// of those.
const field = require('./hero-field');

const FILE_VERSION = 1, HEADER = 0x40, NO_FEET = 1;
const JOBJ_INSTANCE = 0x1000;
// An animation's track types for a joint's nine values (scale, rotation, translation), keys of 16 bits in fixed point
const CHANNEL_TYPE = [8, 9, 10, 1, 2, 3, 5, 6, 7], OP_LINEAR = 2, S16 = 0x20, AOBJ_LOOP = 1 << 29;
const TOLERANCE = [0.004, 0.004, 0.01];   // of a scale, a turn (radians) and a place

// The skeleton's hash, as the game works it out: FNV-1a over each joint's turn, scale and place, as they are in the file
const PRIME = 0x100000001b3n, MASK = (1n << 64n) - 1n;
function hashOf(datBytes) {
  if (datBytes.length < 0x20) throw new Error('A model file ended early.');
  const size = datBytes.readUInt32BE(0), dataSize = datBytes.readUInt32BE(4), relocations = datBytes.readUInt32BE(8);
  const table = 0x20 + dataSize + relocations * 4;
  if (size > datBytes.length || table > size) throw new Error('A model file is damaged.');
  const data = datBytes.subarray(0x20, 0x20 + dataSize);
  const pointers = new Set();
  for (let i = 0; i < relocations; i++) pointers.add(datBytes.readUInt32BE(0x20 + dataSize + i * 4));
  const pointer = at => (pointers.has(at) ? data.readUInt32BE(at) : 0);
  const roots = datBytes.readUInt32BE(12), tables = datBytes.subarray(table, size);
  const strings = tables.subarray((roots + datBytes.readUInt32BE(16)) * 8);
  let set = 0;
  for (let i = 0; i < roots; i++) {
    const name = tables.readUInt32BE(i * 8 + 4);
    if (strings.toString('latin1', name, strings.indexOf(0, name)) !== 'scene_data') continue;
    set = pointer(pointer(tables.readUInt32BE(i * 8)));
    if (set) break;
  }
  if (!set) throw new Error('A model file has no scene.');
  let hash = 0xcbf29ce484222325n;
  const walk = first => {
    for (let at = first; at; at = pointer(at + 0x0c)) {
      if (data.readUInt32BE(at + 4) & JOBJ_INSTANCE) throw new Error('This model draws a joint twice.');
      for (let k = 0x14; k < 0x38; k++) hash = ((hash ^ BigInt(data[at + k])) * PRIME) & MASK;
      walk(pointer(at + 0x08));
    }
  };
  walk(pointer(set));
  return hash.toString(16).padStart(16, '0');
}

// The .dat in a .pkx laid out as Colosseum's
const datOf = pkx => pkx.subarray(0x40, 0x40 + pkx.readUInt32BE(0));

const varint = value => { const out = []; do { let byte = value & 0x7f; value = Math.floor(value / 128); if (value) byte |= 0x80; out.push(byte); } while (value); return out; };
function encodeTrack(values, tolerance) {
  const most = values.reduce((top, v) => Math.max(top, Math.abs(v)), 0);
  let places = 14;
  while (places > 0 && most * 2 ** places > 32767) places--;
  const scale = 2 ** places, keys = field.keyFrames(values, tolerance), count = keys.length - 1;
  const bytes = [OP_LINEAR | (count & 7) << 4 | (count > 7 ? 0x80 : 0)];
  if (count > 7) bytes.push(...varint(count >> 3));
  keys.forEach((frame, i) => {
    const v = Math.max(-32768, Math.min(32767, Math.round(values[Math.min(frame, values.length - 1)] * scale))) & 0xffff;
    bytes.push(v & 0xff, v >> 8, ...varint(i + 1 < keys.length ? keys[i + 1] - frame : 0));
  });
  return { bytes: Buffer.from(bytes), format: S16 | places };
}

class Data {
  constructor() { this.chunks = []; this.size = 0; this.pointers = []; this.alloc(32); }   // (nothing is at 0, which is no pointer)
  alloc(bytes, align = 4) {
    const pad = (align - (this.size % align)) % align, buffer = Buffer.alloc(pad + bytes);
    this.chunks.push(buffer);
    const at = this.size + pad;
    this.size = at + bytes;
    return { at, buffer: buffer.subarray(pad) };
  }
  point(block, offset, target) { block.buffer.writeUInt32BE(target, offset); this.pointers.push(block.at + offset); }
}

// A clip as an AnimJoint tree with the model's joints' shape, keying `keyed[j]`'s channels of joint j
function writeClip(data, parents, clip, keyed) {
  const count = parents.length, nodes = parents.map(() => data.alloc(0x14)), last = new Map();
  parents.forEach((parent, j) => {
    if (j) {
      if (last.has(parent)) data.point(nodes[last.get(parent)], 4, nodes[j].at);
      else data.point(nodes[parent], 0, nodes[j].at);
      last.set(parent, j);
    }
    if (!keyed[j].length) return;
    const aobj = data.alloc(0x10);
    aobj.buffer.writeUInt32BE(AOBJ_LOOP, 0);
    aobj.buffer.writeFloatBE(clip.frames, 4);
    data.point(nodes[j], 8, aobj.at);
    let previous = aobj, offset = 8;
    for (const channel of keyed[j]) {
      const values = new Array(clip.frames + 1);
      for (let f = 0; f < clip.frames; f++) values[f] = clip.values[(f * count + j) * 9 + channel];
      // round to where it began
      values[clip.frames] = channel >= 3 && channel < 6 ? values[0] + 2 * Math.PI * Math.round((values[clip.frames - 1] - values[0]) / (2 * Math.PI)) : values[0];
      const { bytes, format } = encodeTrack(values, TOLERANCE[Math.floor(channel / 3)]), keys = data.alloc(bytes.length, 1), fobj = data.alloc(0x14);
      bytes.copy(keys.buffer);
      fobj.buffer.writeUInt32BE(bytes.length, 4);
      fobj.buffer.writeUInt8(CHANNEL_TYPE[channel], 0x0c);
      fobj.buffer.writeUInt8(format, 0x0d);
      data.point(fobj, 0x10, keys.at);
      data.point(previous, offset, fobj.at);
      previous = fobj;
      offset = 0;
    }
  });
  return nodes[0].at;
}

// One model's part of the file. `made`: its walk, run and stand (each {frames, values, speed, floats} or null), `idle`
// its battle idle, `bounds` ({low, high}) how it stands.
function blobOf(model, made, idle, bounds) {
  const parents = model.joints.map(joint => joint.parent), count = parents.length, clips = [made.walk, made.run, made.stand].filter(Boolean);
  if (parents.some((parent, j) => (j ? parent < 0 : parent >= 0))) throw new Error('This model has more than one root.');
  // every clip keys the same values: those any of them, or the battle idle, has away from the joint's own
  const keyed = model.joints.map((joint, j) => {
    if (!j) return [];
    const rest = [...joint.scale, ...joint.rotation, ...joint.translation];
    return [0, 1, 2, 3, 4, 5, 6, 7, 8].filter(c => [...clips, idle].some(clip => {
      for (let f = 0; f < clip.frames; f++) if (Math.abs(clip.values[(f * count + j) * 9 + c] - rest[c]) > TOLERANCE[Math.floor(c / 3)] / 4) return true;
      return false;
    }));
  });
  const data = new Data(), roots = [made.walk, made.run, made.stand].map(clip => (clip ? writeClip(data, parents, clip, keyed) : 0));
  const head = Buffer.alloc(HEADER);
  const feet = made.walk.speed > 0 && !made.walk.floats;
  head.writeUInt32BE(feet ? 0 : NO_FEET, 0);
  head.writeFloatBE(made.walk.frames, 4);
  head.writeFloatBE(made.walk.speed, 8);
  head.writeFloatBE(made.run ? made.run.frames : 0, 0x0c);
  head.writeFloatBE(made.run ? made.run.speed : 0, 0x10);
  head.writeUInt32BE(count, 0x14);
  head.writeUInt32BE(roots[0], 0x18);
  head.writeUInt32BE(roots[1], 0x1c);
  head.writeFloatBE(Math.max(0.1, bounds.high[1]), 0x20);
  head.writeFloatBE(Math.max(0, bounds.high[2]), 0x24);
  head.writeFloatBE(Math.max(0, -bounds.low[2]), 0x28);
  head.writeFloatBE(Math.max(bounds.high[0], -bounds.low[0]), 0x2c);
  head.writeUInt32BE(roots[2], 0x30);
  head.writeFloatBE(made.stand ? made.stand.frames : 0, 0x34);
  data.alloc(0, 4);
  head.writeUInt32BE(data.size, 0x38);
  head.writeUInt32BE(data.pointers.length, 0x3c);
  const pointers = Buffer.alloc(data.pointers.length * 4);
  data.pointers.forEach((at, i) => pointers.writeUInt32BE(at, i * 4));
  return Buffer.concat([head, ...data.chunks, pointers]);
}

// The whole file: `walks` is a map of hashes (hashOf) to blobs (blobOf)
function fileOf(walks) {
  const rows = [...walks].sort(([a], [b]) => (a < b ? -1 : 1)), head = Buffer.alloc(0x10 + rows.length * 0x10), chunks = [head];
  head.write('CWLK', 0, 'latin1');
  head.writeUInt32BE(FILE_VERSION, 4);
  head.writeUInt32BE(rows.length, 8);
  let at = head.length;
  rows.forEach(([hash, blob], i) => {
    const pad = (32 - (at % 32)) % 32, row = 0x10 + i * 0x10;
    if (pad) chunks.push(Buffer.alloc(pad));
    at += pad;
    head.writeBigUInt64BE(BigInt(`0x${hash}`), row);
    head.writeUInt32BE(at, row + 8);
    head.writeUInt32BE(blob.length, row + 0x0c);
    chunks.push(blob);
    at += blob.length;
  });
  return Buffer.concat(chunks);
}

module.exports = { FILE_VERSION, hashOf, datOf, blobOf, fileOf, NO_FEET };
