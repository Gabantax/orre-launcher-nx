'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const zlib = require('node:zlib');
const fsys = require('../src/fsys');
const gx = require('../src/gx-texture');
const hsd = require('../src/hsd-model');
const pokedex = require('../src/pokedex');

// --- FSYS ----------------------------------------------------------------------------

function lzssFile(body, size) {
  const header = Buffer.alloc(16);
  header.write('LZSS', 0, 'latin1');
  header.writeUInt32BE(size, 4);
  return Buffer.concat([header, Buffer.from(body)]);
}

// An archive of one entry, laid out as the disc's are: header, list, record, name, data.
function archive(data, { id = 0x12340000, name = 'thing', compressed = false, size = data.length } = {}) {
  const out = Buffer.alloc(0x100 + data.length);
  out.write('FSYS', 0, 'latin1');
  out.writeUInt32BE(1, 0x0c);
  out.writeUInt32BE(0x40, 0x18);
  out.writeUInt32BE(0x50, 0x40);
  out.writeUInt32BE(0x60, 0x50);
  out.writeUInt32BE(id, 0x60);
  out.writeUInt32BE(0x100, 0x64);
  out.writeUInt32BE(size, 0x68);
  out.writeUInt32BE(compressed ? 0x80000000 : 0, 0x6c);
  out.writeUInt32BE(data.length, 0x74);
  out.writeUInt32BE(15, 0x80);
  out.writeUInt32BE(0xa0, 0x84);
  out.write(name, 0xa0, 'latin1');
  data.copy(out, 0x100);
  return out;
}

test('lzss unpacks literals and copies from its window', () => {
  // Flags 0b0111: three literals, then a copy of those three from the window's start.
  const packed = lzssFile([0b0111, 0x41, 0x42, 0x43, 0xee, 0xf0], 6);
  assert.equal(fsys.lzss(packed).toString('latin1'), 'ABCABC');
});

test('lzss leaves anything else as it is', () => {
  const plain = Buffer.from('plain');
  assert.equal(fsys.lzss(plain), plain);
});

test('entries reads an archive and unpacks what is compressed', () => {
  const [entry] = fsys.entries(archive(lzssFile([0b0111, 0x41, 0x42, 0x43, 0xee, 0xf0], 6), { compressed: true, size: 6 }));
  assert.equal(entry.name, 'thing');
  assert.equal(entry.type, 15);
  assert.equal(entry.data().toString('latin1'), 'ABCABC');
});

test('firstEntryId needs only the start of an archive', () => {
  assert.equal(fsys.firstEntryId(archive(Buffer.alloc(0x1000), { id: 0x033f1e00 }).subarray(0, 0x80)), 0x033f1e00);
  assert.equal(fsys.firstEntryId(Buffer.alloc(0x80)), null);
});

test('entries refuses a file that is not an archive', () => {
  assert.throws(() => fsys.entries(Buffer.alloc(0x100)), /isn't an archive/);
});

// --- Textures ------------------------------------------------------------------------

test('RGB5A3 decodes both of its pixel forms, tile by tile', () => {
  const source = Buffer.alloc(32);
  source.writeUInt16BE(0xfc00, 0);  // opaque red
  source.writeUInt16BE(0x7f00, 2);  // alpha 7, red 15
  assert.deepEqual([...gx.decode(5, 4, 4, source).subarray(0, 8)], [255, 0, 0, 255, 255, 0, 0, 255]);
});

test('a CMPR block picks its two colours', () => {
  const source = Buffer.alloc(32);
  source.writeUInt16BE(0xf800, 0);  // red
  source.writeUInt16BE(0x001f, 2);  // blue
  source[4] = 0b00010000;  // red, blue, red, red
  const rgba = gx.decode(14, 8, 8, source);
  assert.deepEqual([...rgba.subarray(0, 4)], [255, 0, 0, 255]);
  assert.deepEqual([...rgba.subarray(4, 8)], [0, 0, 255, 255]);
});

test('a colour-index texture looks up its palette', () => {
  const source = Buffer.alloc(32), palette = Buffer.alloc(4);
  source[0] = 1;
  palette.writeUInt16BE(0xf800, 2);
  assert.deepEqual([...gx.decode(9, 8, 4, source, palette, 1).subarray(0, 4)], [255, 0, 0, 255]);
});

test('decode turns down what it cannot read', () => {
  assert.equal(gx.decode(7, 8, 8, Buffer.alloc(64)), null);
  assert.equal(gx.decode(5, 8, 8, Buffer.alloc(8)), null);
});

test('a standalone texture is read from its header', () => {
  const file = Buffer.alloc(0x80 + 32);
  file.writeUInt16BE(4, 0);
  file.writeUInt16BE(4, 2);
  file[0x0b] = 0x90;
  file.writeUInt16BE(0xfc00, 0x80);
  const image = gx.decodeStandalone(file);
  assert.deepEqual([image.width, image.height, ...image.rgba.subarray(0, 4)], [4, 4, 255, 0, 0, 255]);
});

// --- Models --------------------------------------------------------------------------

// A pkx by hand: `layout` writes its data with pointer(), which records relocations.
function pkx(layout) {
  const data = Buffer.alloc(0x400), relocations = [];
  const pointer = (at, target) => { data.writeUInt32BE(target, at); relocations.push(at); };
  const root = layout(data, pointer);
  const table = Buffer.alloc(8), name = Buffer.from('scene_data\0', 'latin1');
  table.writeUInt32BE(root, 0);
  const list = Buffer.alloc(relocations.length * 4);
  relocations.forEach((at, i) => list.writeUInt32BE(at, i * 4));
  const header = Buffer.alloc(0x20);
  header.writeUInt32BE(data.length, 4);
  header.writeUInt32BE(relocations.length, 8);
  header.writeUInt32BE(1, 12);
  const file = Buffer.concat([header, data, list, table, name]);
  file.writeUInt32BE(file.length, 0);
  const head = Buffer.alloc(0x40);
  head.writeUInt32BE(file.length, 0);
  return Buffer.concat([head, file]);
}

// One joint holding one rigid triangle, and one animation that moves it along X.
function triangleModel(data, pointer) {
  const JOINT = 0x10, DOBJ = 0x60, POBJ = 0x80, ATTRS = 0xa0, LIST = 0x100, POSITIONS = 0x120, SET = 0x1a0, MODELS = 0x1b0, ROOT = 0x1b8;
  const ANIMS = 0x1c8, ANIM = 0x1d0, AOBJ = 0x1e8, FOBJ = 0x1f8, KEYS = 0x210;
  data.writeUInt32BE(1 << 1, JOINT + 4);  // the skeleton's root
  pointer(JOINT + 0x10, DOBJ);
  for (const at of [0x20, 0x24, 0x28]) data.writeFloatBE(1, JOINT + at);
  data.writeFloatBE(2, JOINT + 0x30);  // up by 2
  pointer(DOBJ + 0x0c, POBJ);
  pointer(POBJ + 8, ATTRS);
  data.writeUInt16BE(0x8000, POBJ + 0x0c);  // culls its back
  data.writeUInt16BE(1, POBJ + 0x0e);
  pointer(POBJ + 0x10, LIST);
  data.writeUInt32BE(9, ATTRS);  // position: 16-bit indices of three floats
  data.writeUInt32BE(3, ATTRS + 4);
  data.writeUInt32BE(1, ATTRS + 8);
  data.writeUInt32BE(4, ATTRS + 12);
  data.writeUInt16BE(12, ATTRS + 0x12);
  pointer(ATTRS + 0x14, POSITIONS);
  data.writeUInt32BE(0xff, ATTRS + 0x18);
  data.set([0x90, 0, 3, 0, 0, 0, 1, 0, 2], LIST);  // a triangle of vertices 0, 1, 2
  [[0, 0, 0], [1, 0, 0], [0, 1, 0]].flat().forEach((value, i) => data.writeFloatBE(value, POSITIONS + i * 4));
  pointer(SET, JOINT);
  pointer(SET + 4, ANIMS);
  pointer(MODELS, SET);
  pointer(ROOT, MODELS);
  pointer(ANIMS, ANIM);
  pointer(ANIM + 8, AOBJ);
  data.writeFloatBE(3, AOBJ + 4);
  pointer(AOBJ + 8, FOBJ);
  data.writeUInt32BE(11, FOBJ + 4);  // its keys' length
  data[FOBJ + 0x0c] = 5;  // the X translation
  pointer(FOBJ + 0x10, KEYS);
  // A pack of two linear keys, floats low byte first: 0, then 6 two frames on. As on the
  // disc, the last key's wait is 0: that's what lands a track on its last value.
  data[KEYS] = 0x12;
  data.writeFloatLE(0, KEYS + 1);
  data[KEYS + 5] = 2;
  data.writeFloatLE(6, KEYS + 6);
  data[KEYS + 10] = 0;
  return ROOT;
}

test('a model reads its joints and draws a rigid mesh on its joint', () => {
  const model = hsd.parseModel(pkx(triangleModel));
  assert.equal(model.joints.length, 1);
  assert.deepEqual(model.joints[0].translation, [0, 2, 0]);
  assert.deepEqual(model.draw, [{ parts: [{ joint: 0, weight: 1, inverse: false }], node: null }]);
  assert.deepEqual(model.animations, [3]);
});

test('triangles wind the other way round for WebGL', () => {
  const [shape] = hsd.parseModel(pkx(triangleModel)).shapes;
  assert.deepEqual([...shape.index], [0, 1, 2]);
  assert.deepEqual([...shape.position.subarray(3, 9)], [0, 1, 0, 1, 0, 0]);
  assert.equal(shape.doubleSided, false);
  assert.equal(shape.farSide, false);
});

test('a mesh that culls its front draws only its far side (3DS Gastly\'s gas around its ball)', () => {
  const frontCulled = (data, pointer) => {
    const root = triangleModel(data, pointer);
    data.writeUInt16BE(0x4000, 0x80 + 0x0c);  // the POBJ culls its front, not its back
    return root;
  };
  const [shape] = hsd.parseModel(pkx(frontCulled)).shapes;
  assert.equal(shape.doubleSided, false);
  assert.equal(shape.farSide, true);
});

test('display list vertices read attributes in GX hardware order even when the descriptor table lists TEX0 before CLR0', () => {
  // Reproduces Braixen/Delphox FireCoreA meshes where the exporter places TEX0 (13) before CLR0 (11) in the
  // attribute table while writing display list vertex indices in GX attribute-number order (POS=9, CLR0=11, TEX0=13).
  function unsortedColorTexModel(data, pointer) {
    const JOINT = 0x10, DOBJ = 0x60, POBJ = 0x80, ATTRS = 0xa0, LIST = 0x120, POSITIONS = 0x150, UVS = 0x180, COLORS = 0x1a0;
    const SET = 0x1c0, MODELS = 0x1d0, ROOT = 0x1d8;
    data.writeUInt32BE(1 << 1, JOINT + 4);
    pointer(JOINT + 0x10, DOBJ);
    for (const at of [0x20, 0x24, 0x28]) data.writeFloatBE(1, JOINT + at);
    pointer(DOBJ + 0x0c, POBJ);
    pointer(POBJ + 8, ATTRS);
    data.writeUInt16BE(0x8000, POBJ + 0x0c);
    data.writeUInt16BE(1, POBJ + 0x0e);
    pointer(POBJ + 0x10, LIST);
    // Attr 0: POS (9), u16 index (3), 3 floats (type=4, cnt=1), stride 12
    data.writeUInt32BE(9, ATTRS); data.writeUInt32BE(3, ATTRS + 4); data.writeUInt32BE(1, ATTRS + 8);
    data.writeUInt32BE(4, ATTRS + 12); data.writeUInt16BE(12, ATTRS + 0x12); pointer(ATTRS + 0x14, POSITIONS);
    // Attr 1: TEX0 (13) listed BEFORE CLR0 (11), u16 index (3), 2 floats (type=4, cnt=1), stride 8
    const A1 = ATTRS + 0x18;
    data.writeUInt32BE(13, A1); data.writeUInt32BE(3, A1 + 4); data.writeUInt32BE(1, A1 + 8);
    data.writeUInt32BE(4, A1 + 12); data.writeUInt16BE(8, A1 + 0x12); pointer(A1 + 0x14, UVS);
    // Attr 2: CLR0 (11) listed AFTER TEX0 (13), u8 index (2), RGBA8 (type=5, cnt=1), stride 4
    const A2 = ATTRS + 0x30;
    data.writeUInt32BE(11, A2); data.writeUInt32BE(2, A2 + 4); data.writeUInt32BE(1, A2 + 8);
    data.writeUInt32BE(5, A2 + 12); data.writeUInt16BE(4, A2 + 0x12); pointer(A2 + 0x14, COLORS);
    data.writeUInt32BE(0xff, ATTRS + 0x48);
    // Display list writes vertex fields in GX order: POS (2B), CLR0 (1B), TEX0 (2B) -> 5 bytes per vertex
    data.set([0x90, 0, 3,
      0, 0, 0, 0, 0,
      0, 1, 0, 0, 1,
      0, 2, 0, 0, 2], LIST);
    [[0, 0, 0], [1, 0, 0], [0, 1, 0]].flat().forEach((v, i) => data.writeFloatBE(v, POSITIONS + i * 4));
    [[0, 0], [1, 0], [0, 1]].flat().forEach((v, i) => data.writeFloatBE(v, UVS + i * 4));
    data.writeUInt32BE(0xff8000ff, COLORS);
    pointer(SET, JOINT); pointer(MODELS, SET); pointer(ROOT, MODELS);
    return ROOT;
  }
  const model = hsd.parseModel(pkx(unsortedColorTexModel));
  assert.equal(model.shapes.length, 1);
  assert.deepEqual([...model.shapes[0].index], [0, 1, 2]);
});

test('normals with binormals and tangents (NBT) are read in the normals\' place in a display list vertex', () => {
  // The disc's bump-mapped models (Onix, Seedot, Shedinja, Camerupt, Metagross, Deoxys) list NBT (25) after POS, and
  // their display lists hold it before TEX0 (13), as GX does: read after TEX0, its index ran past the file's end.
  function bumpedModel(data, pointer) {
    const JOINT = 0x10, DOBJ = 0x60, POBJ = 0x80, ATTRS = 0xa0, LIST = 0x100, POSITIONS = 0x120, NBTS = 0x150, UVS = 0x1c0;
    const SET = 0x1e0, MODELS = 0x1f0, ROOT = 0x1f8;
    data.writeUInt32BE(1 << 1, JOINT + 4);
    pointer(JOINT + 0x10, DOBJ);
    for (const at of [0x20, 0x24, 0x28]) data.writeFloatBE(1, JOINT + at);
    pointer(DOBJ + 0x0c, POBJ);
    pointer(POBJ + 8, ATTRS);
    data.writeUInt16BE(0x8000, POBJ + 0x0c);
    data.writeUInt16BE(1, POBJ + 0x0e);
    pointer(POBJ + 0x10, LIST);
    // name, u16 index (3), components, float (4), stride, array
    [[9, 1, 12, POSITIONS], [25, 1, 36, NBTS], [13, 1, 8, UVS]].forEach(([name, components, stride, base], i) => {
      const at = ATTRS + i * 0x18;
      data.writeUInt32BE(name, at); data.writeUInt32BE(3, at + 4); data.writeUInt32BE(components, at + 8);
      data.writeUInt32BE(4, at + 12); data.writeUInt16BE(stride, at + 0x12); pointer(at + 0x14, base);
    });
    data.writeUInt32BE(0xff, ATTRS + 0x48);
    // POS, NBT, TEX0 for each vertex: the normals of the triangle's vertices go 2, 1, 0, and TEX0's index is far out
    data.set([0x90, 0, 3,
      0, 0, 0, 2, 0, 0x40,
      0, 1, 0, 1, 0, 0x40,
      0, 2, 0, 0, 0, 0x40], LIST);
    [[0, 0, 0], [1, 0, 0], [0, 1, 0]].flat().forEach((v, i) => data.writeFloatBE(v, POSITIONS + i * 4));
    // each vertex's normal, binormal and tangent
    [[1, 0, 0], [0, 1, 0], [0, 0, 1]].forEach((normal, i) => normal.forEach((v, k) => data.writeFloatBE(v, NBTS + i * 36 + k * 4)));
    pointer(SET, JOINT); pointer(MODELS, SET); pointer(ROOT, MODELS);
    return ROOT;
  }
  const [shape] = hsd.parseModel(pkx(bumpedModel)).shapes;
  // wound the other way round, the shape's vertices are the list's first, third and second, with normals 2, 0 and 1
  assert.deepEqual([...shape.index], [0, 1, 2]);
  assert.deepEqual([...shape.position], [0, 0, 0, 0, 1, 0, 1, 0, 0]);
  assert.deepEqual([...shape.normal], [0, 0, 1, 1, 0, 0, 0, 1, 0]);
});

test('an animation holds the rest pose where it has no track, and moves where it has', () => {
  const clip = hsd.parseClip(pkx(triangleModel), 0);
  assert.equal(clip.frames, 3);
  assert.equal(clip.fps, 30);
  const x = frame => clip.values[frame * 9 + 6], y = frame => clip.values[frame * 9 + 7];
  assert.deepEqual([x(0), x(1), x(2)], [0, 3, 6]);
  assert.deepEqual([y(0), y(1), y(2)], [2, 2, 2]);
});

// The same, with its material's alpha going from 1 to 0 over the animation (a material track, HSD_A_M_ALPHA):
// how a Battle Revolution model shows one mesh and hides another.
function fadingModel(data, pointer) {
  const root = triangleModel(data, pointer);
  const SET = 0x1a0, MATANIMS = 0x240, MATJOINT = 0x248, MATANIM = 0x258, AOBJ = 0x268, FOBJ = 0x278, KEYS = 0x290;
  pointer(SET + 8, MATANIMS);
  pointer(MATANIMS, MATJOINT);
  pointer(MATJOINT + 8, MATANIM);   // the joint's first display object's material animation
  pointer(MATANIM + 4, AOBJ);   // its own tracks
  data.writeFloatBE(3, AOBJ + 4);
  pointer(AOBJ + 8, FOBJ);
  data.writeUInt32BE(11, FOBJ + 4);
  data[FOBJ + 0x0c] = 10;   // alpha
  pointer(FOBJ + 0x10, KEYS);
  data[KEYS] = 0x12;
  data.writeFloatLE(1, KEYS + 1);
  data[KEYS + 5] = 2;
  data.writeFloatLE(0, KEYS + 6);
  data[KEYS + 10] = 0;
  return root;
}

test('an animation bakes its materials\' alpha, frame by frame, as the game takes it from 1', () => {
  const clip = hsd.parseClip(pkx(fadingModel), 0);
  assert.equal(clip.alphas.length, 1);
  assert.equal(clip.alphas[0].material, 0);
  // The track runs 1 to 0; MObjUpdateFunc sets alpha to 1 - value
  assert.deepEqual([...clip.alphas[0].values], [0, 0.5, 1]);
  assert.deepEqual(hsd.parseClip(pkx(triangleModel), 0).alphas, []);
});

// The triangle with a material: white diffuse, lit, one 8x4 I8 texture laid over it by reflection after lighting
// (EXT), blended half way, and drawn added on top (a PE desc).
function texturedModel(data, pointer) {
  const root = triangleModel(data, pointer);
  const DOBJ = 0x60, MOBJ = 0x2a0, COLORS = 0x2c0, TOBJ = 0x2e0, IMAGE = 0x350, PIXELS = 0x360, PE = 0x380;
  pointer(DOBJ + 8, MOBJ);
  data.writeUInt32BE((1 << 2) | 1 | (1 << 30), MOBJ + 4);  // lit, the material's colour, see-through
  pointer(MOBJ + 8, TOBJ);
  pointer(MOBJ + 0x0c, COLORS);
  pointer(MOBJ + 0x14, PE);
  data.writeUInt32BE(0x808080ff, COLORS);
  data.writeUInt32BE(0xff8000ff, COLORS + 4);
  data.writeFloatBE(0.75, COLORS + 0x0c);
  data.writeFloatBE(1, TOBJ + 0x1c);
  data.writeFloatBE(1, TOBJ + 0x20);
  data.writeUInt32BE(4, TOBJ + 0x0c);  // GX_TG_TEX0
  data[TOBJ + 0x3c] = 2;
  data[TOBJ + 0x3d] = 1;
  data.writeUInt32BE(1 | (1 << 7) | (3 << 16) | (2 << 20), TOBJ + 0x40);  // reflection, after lighting, blend colour and alpha
  data.writeFloatBE(0.5, TOBJ + 0x44);
  pointer(TOBJ + 0x4c, IMAGE);
  pointer(IMAGE, PIXELS);
  data.writeUInt16BE(8, IMAGE + 4);
  data.writeUInt16BE(4, IMAGE + 6);
  data.writeUInt32BE(1, IMAGE + 8);  // I8
  data.fill(0x80, PIXELS, PIXELS + 32);
  data.set([0x31, 0, 0, 0, 1, 4, 1, 5, 3, 7, 0, 7], PE);  // blended, source alpha onto one: added
  return root;
}

test('a material reads its colours, its texture layers and how they mix, and how it lands on the screen', () => {
  const { materials: [material], textures } = hsd.parseModel(pkx(texturedModel));
  assert.equal(material.lit, true);
  assert.equal(material.xlu, true);
  assert.deepEqual(material.diffuse, [1, 128 / 255, 0]);
  assert.equal(material.alpha, 0.75);
  assert.equal(material.layers.length, 1);
  const [layer] = material.layers;
  assert.deepEqual([layer.coord, layer.lightmap, layer.colorOp, layer.alphaOp, layer.blending, layer.repeat], [1, 1 << 7, 3, 2, 0.5, [2, 1]]);
  assert.equal(layer.texture, 0);
  assert.deepEqual([...textures[0].rgba.subarray(0, 4)], [128, 128, 128, 128]);
  assert.deepEqual([material.pe.blendType, material.pe.srcFactor, material.pe.dstFactor, material.pe.alphaCompare0], [1, 4, 1, 7]);
});

test('a layer\'s blend factor is cut to 0-1, as the game\'s constant colour is (Mankey\'s eyes say 5)', () => {
  const factor = value => hsd.parseModel(pkx((data, pointer) => { const root = texturedModel(data, pointer); data.writeFloatBE(value, 0x2e0 + 0x44); return root; }))
    .materials[0].layers[0].blending;
  assert.deepEqual([factor(5), factor(2), factor(0.25), factor(-1)], [1, 1, 0.25, 0]);
});

// A pkx's own header around a model: the game's load mode, its sleep, wake and blink animations, a motion slot for
// each `slots` entry ([motion type, animation] pairs), and its shiny filter.
function withHeader(file, { refs = [-1, -1, -1], slots = [], shiny = null }) {
  const align = n => (n + 31) & ~31, dat = file.readUInt32BE(0), body = file.subarray(0, 0x40 + align(dat));
  const head = Buffer.concat([body, Buffer.alloc(0x40 + align(dat) - body.length)]), table = Buffer.alloc(align(slots.length * 0xd0)), tail = Buffer.alloc(shiny ? 20 : 0);
  head.writeUInt32BE(slots.length, 8);
  head.writeUInt32BE(5, 0x10);
  head.writeUInt32BE(shiny ? 0x80000000 : 0, 0x14);
  refs.forEach((ref, i) => head.writeInt32BE(ref, 0x18 + i * 4));
  slots.forEach((pairs, slot) => {
    table.writeUInt32BE(pairs.length, slot * 0xd0 + 4);
    pairs.forEach(([type, index], i) => { table.writeUInt32BE(type, slot * 0xd0 + 0x8c + i * 8); table.writeUInt32BE(index, slot * 0xd0 + 0x90 + i * 8); });
  });
  if (shiny) { shiny.route.forEach((channel, i) => tail.writeUInt32BE(channel, i * 4)); tail.writeUInt32BE(shiny.word, 16); }
  return Buffer.concat([head, table, tail]);
}

test('a model\'s header names its battle motions, its blink and its shiny filter', () => {
  const base = pkx(triangleModel);
  // One animation: the idle; the blink names a missing animation and is left out
  const model = hsd.parseModel(withHeader(base, { refs: [-1, -1, 4], slots: [[[0, 0]], [[1, 0]]], shiny: { route: [2, 1, 0, 3], word: 0x7ff27931 } }));
  assert.deepEqual(model.motions, [{ index: 0, kind: 'idle' }]);
  assert.equal(model.blink, -1);
  assert.deepEqual(model.shiny.route, [2, 1, 0, 3]);
  // Its low byte is red's brightness, 0x7F leaving a channel as it is
  assert.deepEqual(model.shiny.scale.map(v => Math.round(v * 255 / 2)), [0x31, 0x79, 0xf2]);
  // A filter that changes nothing is none
  assert.equal(hsd.parseModel(withHeader(base, { shiny: { route: [0, 1, 2, 3], word: 0x7f7f7f7f } })).shiny, null);
  // The eye animations aren't motions, and a slot already named isn't again
  const eyes = hsd.parseModel(withHeader(base, { refs: [0, -1, -1], slots: [[[0, 0]]] }));
  assert.deepEqual([eyes.motions, eyes.sleep], [[], 0]);
  // A file without the game's header has none of these
  assert.deepEqual(hsd.parseModel(base).motions, []);
});

test('a billboard keeps its place and scale and faces the camera', async () => {
  const THREE = await import('../node_modules/three/build/three.module.js');
  const { billboardMatrix } = await import('../src/model-rig.js');
  const view = new THREE.Matrix4().makeRotationY(0.7).scale(new THREE.Vector3(2, 2, 2)).setPosition(1, 2, 3), out = new THREE.Matrix4();
  billboardMatrix(1, false, 0, view, out);
  const e = out.elements, near = (actual, expected) => assert.ok(Math.abs(actual - expected) < 1e-5, `${actual} is not ${expected}`);
  [2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 1, 2, 3, 1].forEach((expected, i) => near(e[i], expected));
  // Turning only about Z (RBillboard)
  billboardMatrix(4, false, Math.PI / 2, view, out);
  near(out.elements[1], 2);
  near(out.elements[10], 2);
});

// A Battle Revolution particle file (0x01F056DA v0x30009): one I8 texture, and a looping root emitter at the joint
// that makes 60 quads a second, each 1 wide and 1 high, living a second, where it is
function particleFile() {
  const file = Buffer.alloc(0x400), TEXTURE = 0x40, IMAGE = 0x80, ROOT = 0x100, RECORD = 0x260, QUAD = 0x280;
  file.writeUInt32BE(0x01f056da, 0);
  file.writeUInt32BE(0x00030009, 4);
  file.writeUInt16BE(1, 0x0a);                       // one resource: the texture (kind 0, id 0)
  file.writeUInt32BE(TEXTURE, 0x18);
  file.writeUInt32BE(ROOT, 0x1c + 8);                 // then the root emitter's definition
  file.writeUInt16BE(4, TEXTURE); file.writeUInt16BE(4, TEXTURE + 2); file.writeUInt32BE(0x42, TEXTURE + 8);
  file.writeUInt32BE(IMAGE - TEXTURE, TEXTURE + 0x28);
  file.fill(0x80, IMAGE, IMAGE + 32);                 // 4x4 I8 (a 8x4 tile): grey, half see-through
  file.writeUInt32BE(1, ROOT);                        // it loops
  file.writeUInt32BE(64, ROOT + 4);                   // room for 64 children
  file.writeFloatBE(60, ROOT + 0x0c);                 // a second
  file.writeFloatBE(1, ROOT + 0x1c);                  // its window
  file.writeFloatBE(1, ROOT + 0x24);                  // its children's life
  file.writeFloatBE(1, ROOT + 0x2c);                  // its own
  file.writeUInt16BE(2, ROOT + 0x38);                 // from a point
  for (const at of [0x11c, 0x120, 0x124]) file.writeFloatBE(1, ROOT + at);   // its scale
  file.writeUInt32BE(RECORD, ROOT + 0x13c);
  file.writeInt32BE(1, RECORD + 4);                   // its child: a quad
  file.writeUInt32BE(QUAD, RECORD + 8);
  file.writeFloatBE(0.5, QUAD + 4); file.writeFloatBE(0.5, QUAD + 8);   // half its size each way
  file.writeUInt32BE(0, QUAD + 0x54);                 // the texture
  return file;
}

// The model with a 'PBRX' section after it (header +4 its size): one particle file on joint 0
function withParticles(model) {
  const file = particleFile(), section = Buffer.alloc(0x20 + file.length);
  section.writeUInt32BE(0x50425258, 0); section.writeUInt32BE(1, 4); section.writeUInt32BE(1, 8);
  section.writeUInt32BE(0, 12); section.writeUInt32BE(0x20, 16); section.writeUInt32BE(file.length, 20);
  file.copy(section, 0x20);
  const dat = model.readUInt32BE(0), padded = Buffer.alloc(0x40 + ((dat + 31) & ~31));
  model.copy(padded, 0, 0, 0x40 + dat);
  padded.writeUInt32BE(section.length, 4);
  return Buffer.concat([padded, section]);
}

test('a Battle Revolution model\'s particles are read, with their textures, and none for a model without', () => {
  const { particles } = hsd.parseModel(withParticles(pkx(triangleModel)));
  assert.deepEqual(particles.nodes, [{ joint: 0, file: 0x20 }]);
  assert.equal(particles.textures.length, 1);
  assert.deepEqual([particles.textures[0].at, particles.textures[0].width, particles.textures[0].height], [0x60, 4, 4]);
  assert.deepEqual([...particles.textures[0].rgba.subarray(0, 4)], [0x80, 0x80, 0x80, 0x80]);
  assert.equal(hsd.parseModel(pkx(triangleModel)).particles, null);
});

test('the turntable plays a Battle Revolution effect at its joint, facing the camera, and a key hides it', async () => {
  const THREE = await import('../node_modules/three/build/three.module.js');
  const { createParticles } = await import('../src/pbr-particles.js');
  const particles = createParticles(hsd.parseModel(withParticles(pkx(triangleModel))).particles);
  particles.place([new THREE.Matrix4().makeTranslation(1, 2, 3)]);
  particles.step(30);
  particles.draw([1, 0, 0], [0, 1, 0]);
  const [mesh] = particles.group.children, { position } = mesh.geometry.attributes, quads = mesh.geometry.drawRange.count / 6;
  assert.ok(quads >= 29 && quads <= 31, `${quads} quads after half a second`);
  // each a 1x1 square about the joint, across the camera's right and up
  const corners = [0, 1, 2, 3].map(k => [0, 1, 2].map(c => position.array[k * 3 + c]));
  assert.deepEqual(corners, [[0.5, 2.5, 3], [1.5, 2.5, 3], [1.5, 1.5, 3], [0.5, 1.5, 3]]);
  assert.equal(mesh.material.blending, THREE.CustomBlending);
  assert.equal(mesh.material.depthWrite, false);
  // hidden, it draws nothing; shown again, it is still going
  particles.key(0, 4);
  particles.draw([1, 0, 0], [0, 1, 0]);
  assert.equal(mesh.geometry.drawRange.count, 0);
  particles.key(0, 8);
  particles.step(1);
  particles.draw([1, 0, 0], [0, 1, 0]);
  assert.ok(mesh.geometry.drawRange.count > 0);
  particles.dispose();
});

test('parseClip turns down an animation the model lacks', () => {
  assert.throws(() => hsd.parseClip(pkx(triangleModel), 5), /isn't in this Pokémon's model/);
});

test('a damaged model says so', () => {
  assert.throws(() => hsd.parseModel(Buffer.alloc(0x100, 0xff)), /damaged/);
});

test('hermite meets its ends', () => {
  assert.equal(hsd.hermite(1 / 4, 0, 2, 8, 0, 0), 2);
  assert.equal(hsd.hermite(1 / 4, 4, 2, 8, 0, 0), 8);
  assert.equal(hsd.hermite(1 / 4, 2, 2, 8, 0, 0), 5);
});

test('a joint matrix is the game\'s: Z, then Y, then X, with scale on its columns', async () => {
  const { jointMatrix } = await import('../src/model-rig.js');
  const out = { elements: new Array(16).fill(0) };
  jointMatrix([2, 3, 4], [0, 0, Math.PI / 2], [5, 6, 7], null, out);
  const near = (actual, expected) => assert.ok(Math.abs(actual - expected) < 1e-6, `${actual} is not ${expected}`);
  near(out.elements[1], 2);  // X turns to Y
  near(out.elements[4], -3);  // Y turns to -X
  near(out.elements[10], 4);
  assert.deepEqual(out.elements.slice(12, 15), [5, 6, 7]);
});

test('a parent\'s uneven scale is undone as the game does', async () => {
  const { jointMatrix } = await import('../src/model-rig.js');
  const out = { elements: new Array(16).fill(0) };
  jointMatrix([1, 1, 1], [0, 0, 0], [0, 0, 0], [2, 1, 1], out);
  assert.equal(out.elements[5], 1);
  assert.equal(out.elements[0], 1);
});

// --- The Pokédex ---------------------------------------------------------------------

test('names read as players know them', () => {
  assert.equal(pokedex.displayName('BULBASAUR'), 'Bulbasaur');
  assert.equal(pokedex.displayName('MR. MIME'), 'Mr. Mime');
  assert.equal(pokedex.displayName('HO-OH'), 'Ho-Oh');
  assert.equal(pokedex.displayName("FARFETCH'D"), "Farfetch'd");
  assert.equal(pokedex.displayName('NIDORAN♀'), 'Nidoran♀');
  assert.equal(pokedex.displayName('PORYGON2'), 'Porygon2');
});

test('message text skips the game\'s control codes', () => {
  const data = Buffer.alloc(12);
  data.writeUInt16BE(0x41, 0);
  data.writeUInt16BE(0xffff, 2);
  data[4] = 0x07;
  data.writeUInt16BE(0x42, 5);
  assert.equal(pokedex.messageText(data, 0), 'AB');
});

function species(id, name, evolutions = []) { return { id, name, evolutions }; }

test('how a Pokémon can be had follows the teams and its evolutions', () => {
  const list = [species(10, 'Shadow one', [11]), species(11, 'Its evolution', [12]), species(12, 'Evolved again'), species(13, 'On a team', [14]), species(14, 'Nowhere'), species(196, 'Espeon')];
  pokedex.classify(list, { seen: new Set([10, 13]), shadow: new Set([10]) });
  assert.deepEqual(list.map(entry => entry.status.kind), ['shadow', 'evolve', 'evolve', 'battle', 'hidden', 'gift']);
  assert.deepEqual(list.map(entry => entry.status.locked), [false, false, false, true, true, false]);
  assert.equal(list[2].status.note, 'Evolve Its evolution to get it.');
  assert.equal(list[5].status.note, pokedex.GIFTS[196]);
});

test('a Pokémon on a team stays locked when only its evolution can be had', () => {
  const list = [species(20, 'Baby', [21]), species(21, 'Grown')];
  pokedex.classify(list, { seen: new Set([20]), shadow: new Set([21]) });
  assert.deepEqual(list.map(entry => entry.status.kind), ['battle', 'shadow']);
});

test('the bonus disc\'s gifts stay locked, and say why', () => {
  const list = [species(25, 'Pikachu'), species(251, 'Celebi')];
  pokedex.classify(list, { seen: new Set([25]), shadow: new Set() });
  assert.deepEqual(list.map(entry => entry.status.kind), ['battle', 'hidden']);
  assert.match(list[0].status.note, /Japanese bonus disc/);
  assert.match(list[1].status.note, /Japanese bonus disc/);
});

test('a body sprite\'s shiny one is the one named after it with _c, Unown\'s letter too', () => {
  const asked = [], sprite = (id, name) => (asked.push(name), name.endsWith('_c') ? { url: `data:${name}`, disc: { name } } : null);
  const entry = { national: 201 }, shinies = new Map();
  pokedex.withShinySprite(entry, { url: 'data:body201a', disc: {}, name: 'body201a' }, sprite, shinies);
  assert.deepEqual(asked, ['body201a_c']);
  assert.equal(entry.spriteShiny, 'data:body201a_c');
  assert.deepEqual(shinies.get(201), { name: 'body201a_c' });
  const none = { national: 1 };
  pokedex.withShinySprite(none, null, sprite, shinies);
  assert.equal(none.spriteShiny, null);
  pokedex.withShinySprite(none, { url: 'data:x', name: 'body999' }, () => null, null);
  assert.equal(none.spriteShiny, null);
});

test('a sprite is a real PNG', () => {
  const file = pokedex.png(2, 1, Uint8Array.of(1, 2, 3, 4, 5, 6, 7, 8));
  assert.equal(file.toString('latin1', 1, 4), 'PNG');
  assert.equal(file.readUInt32BE(16), 2);
  assert.equal(file.readUInt32BE(20), 1);
  const at = file.indexOf('IDAT'), length = file.readUInt32BE(at - 4);
  assert.deepEqual([...zlib.inflateSync(file.subarray(at + 4, at + 4 + length))], [0, 1, 2, 3, 4, 5, 6, 7, 8]);
});

// --- The real disc: COLO_TEST_DISC=/path/to/GC6E01.iso npm test --------------------------

const disc = process.env.COLO_TEST_DISC;
const withDisc = { skip: disc && fs.existsSync(disc) ? false : 'set COLO_TEST_DISC to your disc to run this' };

test('the disc holds every Pokémon, each with a model', withDisc, () => {
  const sprites = new Map(), shinies = new Map();
  const list = pokedex.readPokedex(disc, sprites, shinies), count = kind => list.filter(entry => entry.status.kind === kind).length;
  assert.equal(list.length, 386);
  assert.deepEqual(list.map(entry => entry.national), Array.from({ length: 386 }, (_, i) => i + 1));
  assert.deepEqual(list.filter(entry => !entry.forms.length), []);
  assert.deepEqual(list.filter(entry => !entry.sprite), []);
  // and its shiny sprite (body001_c), its disc texture kept for an HD pack's
  assert.deepEqual(list.filter(entry => !entry.spriteShiny?.startsWith('data:image/png;base64,') || entry.spriteShiny === entry.sprite).map(entry => entry.national), []);
  assert.equal(shinies.size, 386);
  assert.notDeepEqual(shinies.get(1), sprites.get(1));
  assert.equal(count('shadow'), 48);
  assert.equal(count('gift'), 4);
  const find = name => list.find(entry => entry.name === name);
  assert.equal(find('Haunter').forms[0].id, 'ghost');  // its row's name key is wrong in the game
  // Unown's letters, then each letter's shiny look (its colour filter)
  assert.equal(find('Unown').forms.length, 56);
  assert.deepEqual(find('Unown').forms[28], { id: 'shiny:unknown_a', label: 'Shiny A' });
  assert.deepEqual(find('Castform').forms.map(form => form.label), ['Normal', 'Shiny', 'Sunny', 'Rainy', 'Snowy']);
  // A shiny look: Charizard's own model, Bulbasaur's colour filter
  assert.equal(find('Charizard').forms[1].id, 'rare_lizardon');
  assert.equal(find('Bulbasaur').forms[1].id, 'shiny:fushigidane');
  assert.deepEqual(find('Bulbasaur').stats, [45, 49, 49, 65, 65, 45]);
  assert.deepEqual(find('Bulbasaur').abilities, ['Overgrow']);
  assert.equal(find('Bulbasaur').status.kind, 'hidden');
  assert.equal(find('Espeon').status.kind, 'gift');
  assert.equal(find('Meganium').status.kind, 'evolve');
  // each evolution says how: Gen 3's own ways, and those the game can't make
  assert.deepEqual(find('Onix').evolutionWays.map(way => way.text), ['Trade holding Metal Coat']);
  assert.deepEqual(find('Eevee').evolutionWays.map(way => way.text), ['Thunder Stone', 'Water Stone', 'Fire Stone', 'High friendship in the day', 'High friendship at night']);
  // Feebas's Beauty can't be raised, so the port has it evolve from level 20 (the game's host/evolutions.c)
  assert.deepEqual(find('Feebas').evolutionWays.map(way => way.text), ['Level 20']);
  assert.deepEqual(list.filter(entry => entry.evolutions.length !== entry.evolutionWays.length), []);
});

test('every look of every Pokémon parses, with all its motions', withDisc, () => {
  const dex = pokedex.create();
  for (const entry of dex.list(disc)) {
    for (const form of entry.forms) {
      const model = dex.model(disc, entry.national, form.id);
      assert.ok(model.shapes.length, form.id);
      for (const shape of model.shapes) assert.ok(shape.position.every(Number.isFinite), form.id);
      model.animations.forEach((_, index) => assert.ok(dex.clip(disc, entry.national, form.id, index).values.every(Number.isFinite), `${form.id} ${index}`));
    }
  }
});

test('the disc\'s models read as the game draws them', withDisc, () => {
  const dex = pokedex.create(), model = (national, form) => dex.model(disc, national, form);
  // Gastly's gas faces the camera; Onix's rock holds normals with binormals and tangents
  assert.equal(model(92, 'ghos').joints.filter(joint => joint.billboard).length, 2);
  assert.ok(model(95, 'iwark').shapes.some(shape => shape.binormal));
  // Exeggutor idles in its fourth animation; the first three are its eyes and a held pose
  assert.deepEqual(model(103, 'nassy').motions[0], { index: 3, kind: 'idle' });
  assert.equal(model(124, 'rougela').blink, 8);
  // Ditto's colour is a reflection laid over it after lighting
  assert.equal(model(132, 'metamon').materials.at(-1).layers[0].coord, 1);
  const shiny = model(1, 'shiny:fushigidane');
  assert.equal(shiny.shinyFilter, true);
  assert.ok(shiny.shiny);
});

test('a form the Pokémon does not have is turned down', withDisc, () => {
  assert.throws(() => pokedex.create().model(disc, 1, '../common'), /no such model/);
});

test('applyBuiltToPokedex updates Fairy types, Gen 4/6 regular abilities, Gen 6 base stats and hidden abilities', () => {
  const pokemonPacks = require('../src/pokemon-packs');
  const generations = require('../src/generations');
  // Use XD-shifted IDs on species entries to confirm matching works via National Pokédex number for both games.
  const speciesList = [
    { id: 1025, national: 25, name: 'Pikachu', types: ['Electric'], abilities: ['Static'], stats: [35, 55, 30, 50, 40, 90] },
    { id: 1036, national: 36, name: 'Clefable', types: ['Normal'], abilities: ['Cute Charm'], stats: [95, 70, 73, 85, 90, 60] },
    { id: 1212, national: 212, name: 'Scizor', types: ['Bug', 'Steel'], abilities: ['Swarm'], stats: [70, 130, 100, 55, 80, 65] },
    { id: 1282, national: 282, name: 'Gardevoir', types: ['Psychic'], abilities: ['Synchronize', 'Trace'], stats: [68, 65, 65, 125, 115, 80] },
  ];
  const packsList = [
    { packId: generations.speciesId(658), national: 658, name: 'Greninja', types: ['Water', 'Dark'], abilities: ['Torrent'], stats: [72, 95, 67, 103, 71, 122] },
    { packId: generations.speciesId(700), national: 700, name: 'Sylveon', types: ['Fairy'], abilities: ['Cute Charm'], stats: [95, 65, 65, 110, 130, 60] },
  ];
  const tables = {
    species: [
      { id: 25, national: 25 },
      { id: 36, national: 36 },
      { id: 212, national: 212 },
      { id: 282, national: 282 },
    ],
    abilityNames: new Map([[31, 'Lightningrod'], [56, 'Cute Charm'], [68, 'Swarm']]),
  };
  const built = {
    types: { enabled: true },
    rules: {
      species: [
        { id: 36, abilities: [56, generations.colosseumAbility(98)] },   // Cute Charm, Magic Guard
        { id: 212, abilities: [68, generations.colosseumAbility(101)] }, // Swarm, Technician
      ],
    },
    speciesChanges: [
      { id: 25, stats: [35, 55, 40, 50, 50, 90], hidden: 31 },
      { id: 36, stats: [95, 70, 73, 95, 90, 60], hidden: generations.colosseumAbility(109) }, // Unaware
      { id: 212, stats: null, hidden: generations.colosseumAbility(135) }, // Light Metal
      { id: 282, stats: null, hidden: generations.colosseumAbility(140) }, // Telepathy
      { id: generations.speciesId(658), stats: null, hidden: generations.colosseumAbility(168) }, // Protean
      { id: generations.speciesId(700), stats: null, hidden: generations.colosseumAbility(182) }, // Pixilate
    ],
  };
  pokemonPacks.applyBuiltToPokedex(speciesList, packsList, { tables, built });
  assert.deepEqual(speciesList[0].stats, [35, 55, 40, 50, 50, 90]);
  assert.equal(speciesList[0].hiddenAbility, 'Lightningrod');
  assert.deepEqual(speciesList[1].types, ['Fairy']);
  assert.deepEqual(speciesList[1].abilities, ['Cute Charm', 'Magic Guard']);
  assert.equal(speciesList[1].hiddenAbility, 'Unaware');
  assert.deepEqual(speciesList[1].stats, [95, 70, 73, 95, 90, 60]);
  assert.deepEqual(speciesList[2].abilities, ['Swarm', 'Technician']);
  assert.equal(speciesList[2].hiddenAbility, 'Light Metal');
  assert.deepEqual(speciesList[3].types, ['Psychic', 'Fairy']);
  assert.equal(speciesList[3].hiddenAbility, 'Telepathy');
  assert.deepEqual(packsList[0].abilities, ['Torrent']);
  assert.equal(packsList[0].hiddenAbility, 'Protean');
  assert.equal(packsList[1].hiddenAbility, 'Pixilate');
});

test('the Pokédex overlays Gen 5/6 Fairy types, updated abilities, hidden abilities and Gen 6 base stats on the disc', withDisc, () => {
  const pokemonPacks = require('../src/pokemon-packs');
  const generations = require('../src/generations');
  const tables = pokemonPacks.readGameTables(disc);
  const built = generations.build(tables, { battleRules: 6, generationPokemon: [4, 6], fairyType: true });
  const fromGenerations = pokemonPacks.generationPokemon(tables, built);
  const discSpecies = pokedex.readPokedex(disc).map(entry => ({ ...entry }));
  const packs = pokemonPacks.pokedexEntries(fromGenerations.pokemon, tables);
  pokemonPacks.applyBuiltToPokedex(discSpecies, packs, { tables, built });

  const findDisc = name => discSpecies.find(entry => entry.name === name);
  const findPack = national => packs.find(entry => entry.national === national);

  assert.deepEqual(findDisc('Clefable').types, ['Fairy']);
  assert.deepEqual(findDisc('Clefable').abilities, ['Cute Charm', 'Magic Guard']);
  assert.equal(findDisc('Clefable').hiddenAbility, 'Unaware');
  assert.deepEqual(findDisc('Clefable').stats, [95, 70, 73, 95, 90, 60]);

  assert.deepEqual(findDisc('Gardevoir').types, ['Psychic', 'Fairy']);
  assert.equal(findDisc('Gardevoir').hiddenAbility, 'Telepathy');

  assert.deepEqual(findDisc('Scizor').abilities, ['Swarm', 'Technician']);
  assert.equal(findDisc('Scizor').hiddenAbility, 'Light Metal');

  assert.deepEqual(findDisc('Pikachu').stats, [35, 55, 40, 50, 50, 90]);
  assert.equal(findDisc('Pikachu').hiddenAbility, 'Lightningrod');
  assert.equal(findDisc('Ninetales').hiddenAbility, 'Drought');

  assert.equal(findPack(494).status.label, 'Generation 5');
  assert.deepEqual(findPack(494).abilities, ['Victory Star']);
  assert.equal(findPack(658).status.label, 'Generation 6');
  assert.deepEqual(findPack(658).abilities, ['Torrent']);
  assert.equal(findPack(658).hiddenAbility, 'Protean');
  assert.deepEqual(findPack(700).types, ['Fairy']);
  assert.deepEqual(findPack(700).abilities, ['Cute Charm']);
  assert.equal(findPack(700).hiddenAbility, 'Pixilate');
});

test('on the disc, each Alola form\'s row evolves into the next Alola form, as the Pokédex shows under its base\'s look', withDisc, () => {
  const pokemonPacks = require('../src/pokemon-packs');
  const generations = require('../src/generations');
  const tables = pokemonPacks.readGameTables(disc);
  const built = generations.build(tables, { battleRules: 6, generationPokemon: [4, 6] });
  const { pokemon } = pokemonPacks.generationPokemon(tables, built);
  const entries = pokemonPacks.pokedexEntries(pokemon, tables);
  const shown = {};
  for (const entry of entries) if (entry.formLook === 'form:alola-form')
    shown[entry.formName] = entry.evolutions.map((into, i) => `${entry.evolutionWays[i].text} -> ${entries.find(other => `generation:${other.national}` === into)?.formName}`);
  assert.deepEqual(shown, {
    'Rattata (Alola)': ['Level 20 -> Raticate (Alola)'], 'Raticate (Alola)': [], 'Raichu (Alola)': [],
    'Sandshrew (Alola)': ['Level 35 -> Sandslash (Alola)'], 'Sandslash (Alola)': [],
    'Vulpix (Alola)': ['Level 35 -> Ninetales (Alola)'], 'Ninetales (Alola)': [],
    'Diglett (Alola)': ['Level 26 -> Dugtrio (Alola)'], 'Dugtrio (Alola)': [],
    'Meowth (Alola)': ['High friendship -> Persian (Alola)'], 'Persian (Alola)': [],
    'Geodude (Alola)': ['Level 25 -> Graveler (Alola)'], 'Graveler (Alola)': ['Trade -> Golem (Alola)'], 'Golem (Alola)': [],
    'Grimer (Alola)': ['Level 38 -> Muk (Alola)'], 'Muk (Alola)': [], 'Exeggutor (Alola)': [], 'Marowak (Alola)': []
  });
  // each the look of its base's 3DS forms, and the usual Vulpix still evolves with a Fire Stone into Ninetales
  assert.equal(entries.find(entry => entry.formName === 'Ninetales (Alola)').formOf, 38);
  const vulpix = pokedex.readPokedex(disc).find(entry => entry.name === 'Vulpix');
  assert.deepEqual([vulpix.evolutions, vulpix.evolutionWays.map(way => way.text)], [[38], ['Fire Stone']]);
});

// --- What the settings give -------------------------------------------------------------

// Yanma (snagged), Ledyba (trainers only) and Mew (hidden) on the disc; Yanmega (Yanma's evolution), Turtwig and Grotle
// (Generation 4, which nothing in the story gives) and a pack's Pokémon, as main.js's pokedexList has them
function availabilityLists() {
  const disc = (national, name, kind, locked, evolutions = []) => ({ national, name, evolutions, status: { kind, label: kind, locked, note: `${kind} note.` } });
  const later = (national, name, evolutions = []) => ({ national, name, evolutions, pack: { key: `generation:${national}` }, status: { kind: 'generation', label: 'Generation 4', locked: false, note: 'Added.' } });
  return {
    species: [disc(193, 'Yanma', 'shadow', false, ['pack:generation:469']), disc(165, 'Ledyba', 'battle', true), disc(151, 'Mew', 'hidden', true)],
    packs: [later(469, 'Yanmega'), later(387, 'Turtwig', ['generation:388']), later(388, 'Grotle'),
      { national: 197, name: 'Eclipse', evolutions: [], pack: { key: 'eclipse/eclipse' }, status: { kind: 'pack', label: 'From a pack', locked: false, note: 'A pack.' } }]
  };
}
const statusOf = ({ species, packs }) => Object.fromEntries([...species, ...packs].map(entry => [entry.name, [Boolean(entry.status.story), entry.status.locked]]));

test('the Pokédex counts only what the story gives as had, a later generation\'s Pokémon only by evolution (Yanmega)', () => {
  const lists = availabilityLists(), out = pokedex.availability(lists.species, lists.packs);
  assert.deepEqual(statusOf(out), { Yanma: [true, false], Ledyba: [false, true], Mew: [false, true], Yanmega: [true, false], Turtwig: [false, true],
    Grotle: [false, true], Eclipse: [false, true] });
  assert.equal(out.packs[0].status.note, 'Added. Evolve Yanma to get it.');
  assert.equal(out.packs[1].status.note, 'Added. Nothing in the story gives it with your settings.');
  assert.equal(out.species[1].status.note, 'battle note.', 'a disc Pokémon\'s own note stays');
  assert.equal(lists.packs[1].status.locked, false, 'the lists given are left as they were');
});

test('the Pokédex: Choose starters gives every Pokémon, and a randomized run those of its generations', () => {
  const lists = availabilityLists();
  const starters = pokedex.availability(lists.species, lists.packs, { starters: true });
  assert.ok([...starters.species, ...starters.packs].every(entry => !entry.status.locked));
  assert.equal(starters.species[1].status.note, 'battle note. With Choose starters on, it can be one of your starters when you begin a new game.');
  assert.equal(starters.species[0].status.note, 'shadow note.', 'what the story gives says nothing more');
  // a run of the first three generations, without the packs' Pokémon: Ledyba and Mew, not Turtwig, Grotle or the pack's
  const firstThree = pokedex.availability(lists.species, lists.packs, { randomizer: { generations: 7, packs: false } });
  assert.deepEqual(statusOf(firstThree), { Yanma: [true, false], Ledyba: [false, false], Mew: [false, false], Yanmega: [true, false], Turtwig: [false, true],
    Grotle: [false, true], Eclipse: [false, true] });
  assert.equal(firstThree.species[2].status.note, 'hidden note. Your randomizer can give it as a starter, a Shadow Pokémon or a gift.');
  // with Generation 4 and the packs' Pokémon, and No legendaries on
  const all = pokedex.availability(lists.species, lists.packs, { randomizer: { generations: 15, packs: true, noLegendaries: true } });
  assert.ok([...all.species, ...all.packs].every(entry => !entry.status.locked));
  assert.match(all.packs[1].status.note, /unless it's a legendary one \(No legendaries is on\)\.$/);
});
