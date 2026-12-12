'use strict';

// A character model of the player's own (a .glb: glTF 2.0, binary) made into the game's format: a HAL sysdolphin (HSD)
// .dat in a pkx archive, as hsd-model.js reads it and the game loads a model. The model keeps its own skeleton, skin
// weights, materials and animations:
//   - joints: the .glb's skin joints, each under the nearest joint above it, under a root joint and a joint that owns
//     the meshes (as the game's own trainer models have them). Each joint's place at rest is the .glb's, with its scale
//     taken out and the whole model made game-sized (`scale`: the game's units are a tenth of a metre). A joint's
//     inverse bind is the inverse of its place at rest, and every vertex is stored where it is at rest: one moved by a
//     single joint in that joint's own frame, one blended between joints in the model's (SetupEnvelopeModelMtx).
//   - skin weights: up to three joints a vertex, in tenths, so a mesh needs few envelopes. The game loads ten
//     envelopes at a time, so each material's triangles are cut into meshes of at most ten.
//   - materials: one texture each (the base colour, times its colour factor), at most 1024 texels a side and a power
//     of two, CMPR (the GameCube's compressed format) when opaque, RGB5A3 when it has alpha. A cut-out (MASK) material
//     is drawn translucent with depth, as the game draws a translucent texture's clear parts away; a BLEND one without.
//   - animations: each sampled at 30 frames a second, as the game plays its clips, then keyed as linear keys
//     (hero-field.js encodeTrack) wherever a joint's turn or place moves from its rest.
// A mesh with no skin moves with the nearest joint above its node, or with the model as a whole.
//
// convert(glb, { decodeImage }) returns { pkx, info }; decodeImage(bytes, mimeType, index) gives { width, height, rgba } for
// the base colour images (the caller decodes: PNG in plain JavaScript, JPEG through Electron).

const { eulerOf, limbs, skeletonOf } = require('./hero-retarget');
const { encodeTrack } = require('./hero-field');

const VERSION = 1;
const PKX_HEADER = 0x40;
const UNITS_PER_METRE = 10;          // Wes is about 16 units tall
const FALLBACK_HEIGHT = 16;          // a model whose units can't be metres is made Wes's height
const MAX_TRIANGLES = 150000;
const MAX_TEXTURE = 1024, MAX_ALPHA_TEXTURE = 512;
const FRAME_RATE = 30, MAX_FRAMES = 3600;
const ENVELOPES_PER_MESH = 10;
const TRIANGLES_PER_MESH = 20000;    // a display list counts its vertices in 16 bits
// JObj flags: a skeleton joint, the mesh owner (skeleton root, envelope model, lit, texture coordinates, opaque; with the
// translucent pass when a material is), the root (opaque, translucent)
const JOBJ_SKELETON = 0x1, JOBJ_OWNER = 0x40186, JOBJ_OWNER_XLU = 0x80000, JOBJ_ROOT = 0x10000000, JOBJ_ROOT_XLU = 0x20000000;
// MObj render modes: diffuse and alpha from the material, lit, texture 0; translucent; translucent without depth writes
const RENDER_OPAQUE = 0x2015, RENDER_XLU = 0x40000000, RENDER_NO_ZUPDATE = 0x20000000;
// TObj flags: UV coordinates on the diffuse light map, the colour modulated; and the alpha too
const TOBJ_OPAQUE = 0x00040010, TOBJ_ALPHA = 0x00340010;
const GX_CLAMP = 0, GX_REPEAT = 1, GX_MIRROR = 2, GX_RGB5A3 = 5, GX_CMPR = 14;
const POBJ_ENVELOPE = 0x2000, POBJ_CULL_BACK = 0x8000, POBJ_FLAGS = 0x0002;
// Animation track types: rotation x y z, translation x y z
const TRACK_ROTATION = [1, 2, 3], TRACK_TRANSLATION = [5, 6, 7];
const ROTATION_TOLERANCE = 0.002, PLACE_TOLERANCE = 0.002;

class ImportError extends Error {}
const fail = text => { throw new ImportError(text); };

// --- the .glb ---------------------------------------------------------------------------------------------------------

function readGlb(file) {
  if (file.length < 20 || file.readUInt32LE(0) !== 0x46546c67) fail('That isn\'t a .glb file (a binary glTF model).');
  if (file.readUInt32LE(4) !== 2) fail('That .glb isn\'t glTF 2.0.');
  let at = 12, json = null, bin = null;
  while (at + 8 <= file.length) {
    const length = file.readUInt32LE(at), type = file.readUInt32LE(at + 4), body = file.subarray(at + 8, at + 8 + length);
    if (type === 0x4e4f534a) json = JSON.parse(body.toString('utf8'));
    else if (type === 0x004e4942) bin = body;
    at += 8 + length;
  }
  if (!json) fail('That .glb has no model in it.');
  const required = (json.extensionsRequired || []).filter(name => name !== 'KHR_materials_unlit' && name !== 'KHR_texture_transform');
  if (required.length) fail(`That model needs ${required.join(', ')}, which this can't read. Export it again without compression.`);
  if ((json.buffers || []).some((buffer, i) => i > 0 || buffer.uri)) fail('That model keeps its data in other files. Export it as a single .glb.');
  return { json, bin: bin || Buffer.alloc(0) };
}

const COMPONENT = { 5120: [1, 'readInt8', 127], 5121: [1, 'readUInt8', 255], 5122: [2, 'readInt16LE', 32767], 5123: [2, 'readUInt16LE', 65535],
  5125: [4, 'readUInt32LE', 0], 5126: [4, 'readFloatLE', 0] };
const COUNT = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4, MAT4: 16 };

// An accessor's values as one flat array (`size` per element), normalized integers made 0-1.
function accessor(gltf, index) {
  const { json, bin } = gltf, a = json.accessors?.[index];
  if (!a) fail('That model is damaged (an accessor is missing).');
  if (a.sparse) fail('That model uses sparse accessors, which this can\'t read.');
  const [bytes, read, max] = COMPONENT[a.componentType] || fail('That model is damaged (an accessor\'s type).');
  const size = COUNT[a.type], out = new Float64Array(a.count * size);
  if (a.bufferView === undefined) return { values: out, size };
  const view = json.bufferViews[a.bufferView], stride = view.byteStride || bytes * size, base = (view.byteOffset || 0) + (a.byteOffset || 0);
  if (base + stride * (a.count - 1) + bytes * size > bin.length) fail('That model is damaged (its data ends early).');
  for (let i = 0; i < a.count; i++) for (let k = 0; k < size; k++) {
    const v = bin[read](base + i * stride + k * bytes);
    out[i * size + k] = a.normalized && max ? Math.max(v / max, -1) : v;
  }
  return { values: out, size };
}

function imageBytes(gltf, image) {
  const { json, bin } = gltf, view = json.bufferViews?.[image.bufferView];
  if (!view) fail('That model\'s textures aren\'t inside the .glb. Export it with its textures embedded.');
  return bin.subarray(view.byteOffset || 0, (view.byteOffset || 0) + view.byteLength);
}

// --- 4x4 matrices, column-major (as three.js and hero-retarget.js keep them) -----------------------------------------

function multiply(a, b) {
  const out = new Array(16);
  for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++)
    out[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
  return out;
}
function invert(m) {
  const [a, b, c, , d, e, f, , g, h, i] = m;
  const A = e * i - f * h, B = f * g - d * i, C = d * h - e * g, det = a * A + b * B + c * C;
  if (!det) return identity();
  const s = 1 / det;
  const r = [A * s, (c * h - b * i) * s, (b * f - c * e) * s, 0, B * s, (a * i - c * g) * s, (c * d - a * f) * s, 0,
    C * s, (b * g - a * h) * s, (a * e - b * d) * s, 0, 0, 0, 0, 1];
  const t = [m[12], m[13], m[14]];
  for (let k = 0; k < 3; k++) r[12 + k] = -(r[k] * t[0] + r[4 + k] * t[1] + r[8 + k] * t[2]);
  return r;
}
const identity = () => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
const point = (m, x, y, z) => [m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14]];
const vector = (m, x, y, z) => [m[0] * x + m[4] * y + m[8] * z, m[1] * x + m[5] * y + m[9] * z, m[2] * x + m[6] * y + m[10] * z];
// The inverse transpose's 3x3, for normals
function normalMatrix(m) {
  const inv = invert(m);
  return [inv[0], inv[4], inv[8], 0, inv[1], inv[5], inv[9], 0, inv[2], inv[6], inv[10], 0, 0, 0, 0, 1];
}
function unit(v) { const l = Math.hypot(v[0], v[1], v[2]) || 1; return [v[0] / l, v[1] / l, v[2] / l]; }

function fromTrs(t = [0, 0, 0], q = [0, 0, 0, 1], s = [1, 1, 1]) {
  const [x, y, z, w] = q;
  return [(1 - 2 * (y * y + z * z)) * s[0], (2 * (x * y + z * w)) * s[0], (2 * (x * z - y * w)) * s[0], 0,
    (2 * (x * y - z * w)) * s[1], (1 - 2 * (x * x + z * z)) * s[1], (2 * (y * z + x * w)) * s[1], 0,
    (2 * (x * z + y * w)) * s[2], (2 * (y * z - x * w)) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0, t[0], t[1], t[2], 1];
}

// A joint's place without its scale (or a mirror), its translation made game-sized: what the game's joint holds
function rigid(m, scale) {
  let x = unit([m[0], m[1], m[2]]), y = [m[4], m[5], m[6]];
  const d = x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
  y = unit([y[0] - d * x[0], y[1] - d * x[1], y[2] - d * x[2]]);
  const z = [x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]];
  return [...x, 0, ...y, 0, ...z, 0, m[12] * scale, m[13] * scale, m[14] * scale, 1];
}

// --- the scene --------------------------------------------------------------------------------------------------------

function sceneNodes(json) {
  const parent = new Map(), order = [];
  const roots = json.scenes?.[json.scene ?? 0]?.nodes ?? (json.nodes || []).map((_, i) => i).filter(i => !(json.nodes || []).some(n => (n.children || []).includes(i)));
  const walk = (node, from) => {
    if (parent.has(node)) return;
    parent.set(node, from);
    order.push(node);
    for (const child of json.nodes[node].children || []) walk(child, node);
  };
  for (const root of roots) walk(root, -1);
  return { parent, order };
}

function nodeLocal(node, pose) {
  if (node.matrix && !pose) return node.matrix.slice();
  return fromTrs(pose?.t || node.translation, pose?.r || node.rotation, pose?.s || node.scale);
}

function worldsOf(json, scene, poses = null) {
  const world = new Map();
  for (const n of scene.order) {
    const local = nodeLocal(json.nodes[n], poses?.get(n)), p = scene.parent.get(n);
    world.set(n, p >= 0 ? multiply(world.get(p), local) : local);
  }
  return world;
}

// --- textures ---------------------------------------------------------------------------------------------------------

const floorPow2 = n => 2 ** Math.floor(Math.log2(Math.max(1, n)));

// An image made `width` x `height` by averaging the texels each one covers
function resize(image, width, height) {
  if (image.width === width && image.height === height) return image.rgba;
  const out = new Uint8Array(width * height * 4), sx = image.width / width, sy = image.height / height;
  for (let y = 0; y < height; y++) {
    const y0 = Math.floor(y * sy), y1 = Math.max(y0 + 1, Math.floor((y + 1) * sy));
    for (let x = 0; x < width; x++) {
      const x0 = Math.floor(x * sx), x1 = Math.max(x0 + 1, Math.floor((x + 1) * sx));
      const sum = [0, 0, 0, 0];
      for (let v = y0; v < y1; v++) for (let u = x0; u < x1; u++) {
        const o = (Math.min(v, image.height - 1) * image.width + Math.min(u, image.width - 1)) * 4;
        for (let k = 0; k < 4; k++) sum[k] += image.rgba[o + k];
      }
      const n = (y1 - y0) * (x1 - x0), o = (y * width + x) * 4;
      for (let k = 0; k < 4; k++) out[o + k] = Math.round(sum[k] / n);
    }
  }
  return out;
}

const to565 = (r, g, b) => (Math.round(Math.min(255, Math.max(0, r)) * 31 / 255) << 11) | (Math.round(Math.min(255, Math.max(0, g)) * 63 / 255) << 5) | Math.round(Math.min(255, Math.max(0, b)) * 31 / 255);
const from565 = v => [((v >> 11) & 31) * 255 / 31, ((v >> 5) & 63) * 255 / 63, (v & 31) * 255 / 31];

// One 4x4 block as DXT1: two colours on the block's main axis of colour, and the nearest of four shades for each texel
function cmprBlock(rgba, width, left, top, out, at) {
  const px = [];
  for (let y = 0; y < 4; y++) for (let x = 0; x < 4; x++) { const o = ((top + y) * width + left + x) * 4; px.push([rgba[o], rgba[o + 1], rgba[o + 2]]); }
  const mean = [0, 1, 2].map(k => px.reduce((s, p) => s + p[k], 0) / 16);
  const cov = [0, 0, 0, 0, 0, 0];   // xx xy xz yy yz zz
  for (const p of px) {
    const d = [p[0] - mean[0], p[1] - mean[1], p[2] - mean[2]];
    cov[0] += d[0] * d[0]; cov[1] += d[0] * d[1]; cov[2] += d[0] * d[2]; cov[3] += d[1] * d[1]; cov[4] += d[1] * d[2]; cov[5] += d[2] * d[2];
  }
  // power iteration from the covariance's longest column: the axis the colours spread along most
  const columns = [[cov[0], cov[1], cov[2]], [cov[1], cov[3], cov[4]], [cov[2], cov[4], cov[5]]];
  let axis = columns.reduce((a, b) => (Math.hypot(...b) > Math.hypot(...a) ? b : a));
  if (Math.hypot(...axis) < 1e-9) axis = [1, 1, 1];
  for (let k = 0; k < 8; k++) {
    const v = [cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2], cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2], cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2]];
    const l = Math.hypot(...v);
    if (l < 1e-9) break;
    axis = v.map(x => x / l);
  }
  let lo = Infinity, hi = -Infinity;
  for (const p of px) { const t = (p[0] - mean[0]) * axis[0] + (p[1] - mean[1]) * axis[1] + (p[2] - mean[2]) * axis[2]; lo = Math.min(lo, t); hi = Math.max(hi, t); }
  const inset = (hi - lo) / 32;
  let c0 = to565(...mean.map((m, k) => m + axis[k] * (hi - inset))), c1 = to565(...mean.map((m, k) => m + axis[k] * (lo + inset)));
  if (c0 < c1) [c0, c1] = [c1, c0];
  if (c0 === c1) { if (c0 > 0) c1 = c0 - 1; else c0 = 1; }   // c0 > c1 picks the four-shade mode
  const p0 = from565(c0), p1 = from565(c1);
  const shades = [p0, p1, p0.map((v, k) => (2 * v + p1[k]) / 3), p0.map((v, k) => (v + 2 * p1[k]) / 3)];
  let bits = 0;
  px.forEach((p, i) => {
    let best = 0, bestD = Infinity;
    shades.forEach((s, k) => { const d = (p[0] - s[0]) ** 2 + (p[1] - s[1]) ** 2 + (p[2] - s[2]) ** 2; if (d < bestD) { bestD = d; best = k; } });
    bits = (bits | (best << (30 - 2 * i))) >>> 0;
  });
  out.writeUInt16BE(c0, at); out.writeUInt16BE(c1, at + 2); out.writeUInt32BE(bits, at + 4);
}

function encodeCmpr(rgba, width, height) {
  const out = Buffer.alloc(width * height / 2);
  let at = 0;
  for (let ty = 0; ty < height; ty += 8) for (let tx = 0; tx < width; tx += 8)
    for (const [dx, dy] of [[0, 0], [4, 0], [0, 4], [4, 4]]) { cmprBlock(rgba, width, tx + dx, ty + dy, out, at); at += 8; }
  return out;
}

function encodeRgb5a3(rgba, width, height) {
  const out = Buffer.alloc(width * height * 2);
  let at = 0;
  for (let ty = 0; ty < height; ty += 4) for (let tx = 0; tx < width; tx += 4) for (let y = 0; y < 4; y++) for (let x = 0; x < 4; x++) {
    const o = ((ty + y) * width + tx + x) * 4, [r, g, b, a] = [rgba[o], rgba[o + 1], rgba[o + 2], rgba[o + 3]];
    out.writeUInt16BE(a >= 0xe0 ? 0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3) : (a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | (b >> 4), at);
    at += 2;
  }
  return out;
}

const WRAP = { 33071: GX_CLAMP, 33648: GX_MIRROR, 10497: GX_REPEAT };

// Each material's texture: { data, width, height, format, wrapS, wrapT, alpha, doubleSided }
function readMaterials(gltf, used, decodeImage, warnings) {
  const { json } = gltf, images = new Map(), out = new Map();
  const decoded = index => {
    if (!images.has(index)) {
      const image = json.images[index];
      let result = null;
      try { result = decodeImage(imageBytes(gltf, image), image.mimeType || '', index); }
      catch (error) { warnings.push(`A texture couldn't be read (${error.message}), so its material is drawn in its plain colour.`); }
      images.set(index, result);
    }
    return images.get(index);
  };
  for (const m of used) {
    const material = m >= 0 ? json.materials?.[m] || {} : {}, pbr = material.pbrMetallicRoughness || {};
    const factor = (pbr.baseColorFactor || [1, 1, 1, 1]).map(v => Math.min(1, Math.max(0, v)));
    const texture = pbr.baseColorTexture ? json.textures?.[pbr.baseColorTexture.index] : null;
    if (pbr.baseColorTexture?.texCoord) warnings.push('A material uses a second set of texture coordinates; the first is used.');
    const sampler = texture?.sampler !== undefined ? json.samplers?.[texture.sampler] || {} : {};
    let image = texture?.source !== undefined ? decoded(texture.source) : null;
    if (!image) image = { width: 8, height: 8, rgba: new Uint8Array(8 * 8 * 4).fill(255) };
    const alphaMode = material.alphaMode || 'OPAQUE', alpha = alphaMode !== 'OPAQUE';
    const limit = alpha ? MAX_ALPHA_TEXTURE : MAX_TEXTURE;
    const width = Math.max(8, Math.min(limit, floorPow2(image.width))), height = Math.max(8, Math.min(limit, floorPow2(image.height)));
    const rgba = Uint8Array.from(resize(image, width, height));
    for (let i = 0; i < rgba.length; i += 4) for (let k = 0; k < 4; k++) rgba[i + k] = Math.round(rgba[i + k] * factor[k]);
    if (alphaMode === 'MASK') {
      const cut = (material.alphaCutoff ?? 0.5) * 255;
      for (let i = 3; i < rgba.length; i += 4) rgba[i] = rgba[i] >= cut ? 255 : 0;
    }
    out.set(m, { data: alpha ? encodeRgb5a3(rgba, width, height) : encodeCmpr(rgba, width, height), width, height,
      format: alpha ? GX_RGB5A3 : GX_CMPR, wrapS: WRAP[sampler.wrapS] ?? GX_REPEAT, wrapT: WRAP[sampler.wrapT] ?? GX_REPEAT,
      alphaMode, doubleSided: Boolean(material.doubleSided), name: material.name || `material ${m}` });
  }
  return out;
}

// --- the skeleton -----------------------------------------------------------------------------------------------------

// The model's joints in the game's order (a joint, its children, then its next): { node, parent (index, -1 under the
// mesh owner) }. Joints are the skins' joints; each hangs under the nearest joint above its node.
function readJoints(json, scene) {
  const isJoint = new Set((json.skins || []).flatMap(skin => skin.joints));
  const above = node => { for (let p = scene.parent.get(node); p >= 0; p = scene.parent.get(p)) if (isJoint.has(p)) return p; return -1; };
  const kids = new Map([[-1, []]]);
  for (const n of scene.order) if (isJoint.has(n)) { const p = above(n); if (!kids.has(p)) kids.set(p, []); kids.get(p).push(n); }
  const joints = [], index = new Map();
  const walk = (node, parent) => {
    index.set(node, joints.length);
    joints.push({ node, parent, name: json.nodes[node].name || `joint ${joints.length}` });
    for (const child of kids.get(node) || []) walk(child, index.get(node));
  };
  for (const top of kids.get(-1)) walk(top, -1);
  return { joints, index, above };
}

// --- the meshes -------------------------------------------------------------------------------------------------------

// Every triangle of every mesh at rest, in the model's game-sized space: { positions, normals, uvs, envelopes (each a
// list of [joint, weight]), triangles: [a, b, c, material] }
// `fold(j)`: the joint a vertex weighted to joint j is weighted to instead (itself, unless it's folded into one above)
function readMeshes(gltf, scene, skeleton, restWorld, scale, warnings, fold = j => j, weightCut = undefined) {   // (scale: 1, and the caller scales once it knows the height)
  const { json } = gltf;
  const positions = [], normals = [], uvs = [], envelopes = [], triangles = [];
  for (const n of scene.order) {
    const node = json.nodes[n];
    if (node.mesh === undefined) continue;
    const mesh = json.meshes[node.mesh], skin = node.skin !== undefined ? json.skins[node.skin] : null;
    let inverseBinds = null;
    if (skin) {
      inverseBinds = skin.inverseBindMatrices !== undefined ? accessor(gltf, skin.inverseBindMatrices).values : null;
    }
    // A mesh with no skin rides the joint above it, else the model
    const rider = skin ? -1 : skeleton.above(n), riderJoint = rider >= 0 ? skeleton.index.get(rider) : -1;
    const skinMatrices = skin ? skin.joints.map((j, k) => multiply(restWorld.get(j), inverseBinds ? Array.from(inverseBinds.subarray(k * 16, k * 16 + 16)) : identity())) : null;
    const meshWorld = restWorld.get(n);
    for (const primitive of mesh.primitives) {
      const mode = primitive.mode ?? 4;
      if (mode < 4) { warnings.push('A mesh drawn as points or lines was left out.'); continue; }
      if (primitive.extensions?.KHR_draco_mesh_compression) fail('That model\'s meshes are compressed (Draco). Export it again without compression.');
      const attr = primitive.attributes, pos = accessor(gltf, attr.POSITION).values, count = pos.length / 3;
      const nrm = attr.NORMAL !== undefined ? accessor(gltf, attr.NORMAL).values : null;
      const uv = attr.TEXCOORD_0 !== undefined ? accessor(gltf, attr.TEXCOORD_0).values : null;
      const sets = [];
      for (let k = 0; attr[`JOINTS_${k}`] !== undefined && attr[`WEIGHTS_${k}`] !== undefined; k++)
        sets.push([accessor(gltf, attr[`JOINTS_${k}`]).values, accessor(gltf, attr[`WEIGHTS_${k}`]).values]);
      let index = primitive.indices !== undefined ? Array.from(accessor(gltf, primitive.indices).values) : Array.from({ length: count }, (_, i) => i);
      if (mode === 5) index = index.slice(2).flatMap((_, i) => (i & 1 ? [index[i + 1], index[i], index[i + 2]] : [index[i], index[i + 1], index[i + 2]]));
      else if (mode === 6) index = index.slice(2).flatMap((_, i) => [index[0], index[i + 1], index[i + 2]]);
      const base = positions.length / 3;
      // Normals the model hasn't got: each vertex's faces, added up
      const own = nrm || (() => {
        const sum = new Float64Array(count * 3);
        for (let t = 0; t + 2 < index.length; t += 3) {
          const [a, b, c] = [index[t], index[t + 1], index[t + 2]];
          const e1 = [0, 1, 2].map(k => pos[b * 3 + k] - pos[a * 3 + k]), e2 = [0, 1, 2].map(k => pos[c * 3 + k] - pos[a * 3 + k]);
          const f = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]];
          for (const v of [a, b, c]) for (let k = 0; k < 3; k++) sum[v * 3 + k] += f[k];
        }
        return sum;
      })();
      for (let v = 0; v < count; v++) {
        const p = [pos[v * 3], pos[v * 3 + 1], pos[v * 3 + 2]], q = [own[v * 3], own[v * 3 + 1], own[v * 3 + 2]];
        let at, normal, envelope;
        if (skin) {
          const weights = new Map();
          for (const [js, ws] of sets) for (let k = 0; k < 4; k++) {
            const w = ws[v * 4 + k];
            if (w > 0) weights.set(js[v * 4 + k], (weights.get(js[v * 4 + k]) || 0) + w);
          }
          if (!weights.size) weights.set(0, 1);
          const total = [...weights.values()].reduce((s, w) => s + w, 0);
          const m = new Array(16).fill(0);
          for (const [k, w] of weights) for (let e = 0; e < 16; e++) m[e] += skinMatrices[k][e] * w / total;
          at = point(m, ...p); normal = vector(normalMatrix(m), ...q);
          const folded = new Map();
          for (const [k, w] of weights) { const j = fold(skeleton.index.get(skin.joints[k])); folded.set(j, (folded.get(j) || 0) + w / total); }
          envelope = quantize([...folded], weightCut);
        } else {
          at = point(meshWorld, ...p); normal = vector(normalMatrix(meshWorld), ...q);
          envelope = [[riderJoint >= 0 ? fold(riderJoint) : -1, 1]];
        }
        positions.push(at[0] * scale, at[1] * scale, at[2] * scale);
        normals.push(...unit(normal));
        uvs.push(uv ? uv[v * 2] : 0, uv ? uv[v * 2 + 1] : 0);
        envelopes.push(envelope);
      }
      const material = primitive.material ?? -1;
      for (let t = 0; t + 2 < index.length; t += 3) triangles.push([base + index[t], base + index[t + 1], base + index[t + 2], material]);
    }
  }
  return { positions, normals, uvs, envelopes, triangles };
}

// A vertex's weights: its `joints` heaviest joints, in shares of `steps` that add up to one
function quantize(parts, { steps: WEIGHT_STEPS = 10, joints: WEIGHT_JOINTS = 3 } = {}) {
  const top = parts.filter(([j]) => j !== undefined).sort((a, b) => b[1] - a[1]).slice(0, WEIGHT_JOINTS);
  const total = top.reduce((s, [, w]) => s + w, 0) || 1;
  const shares = top.map(([j, w]) => [j, w / total * WEIGHT_STEPS]), whole = shares.map(([, x]) => Math.floor(x));
  let left = WEIGHT_STEPS - whole.reduce((s, x) => s + x, 0);
  for (const i of shares.map((_, i) => i).sort((a, b) => (shares[b][1] - whole[b]) - (shares[a][1] - whole[a]))) { if (left-- <= 0) break; whole[i]++; }
  const out = shares.map(([j], i) => [j, whole[i] / WEIGHT_STEPS]).filter(([, w]) => w > 0).sort((a, b) => a[0] - b[0]);
  return out.length ? out : [[top[0]?.[0] ?? -1, 1]];
}

// --- animations -------------------------------------------------------------------------------------------------------

function sampler(gltf, s) {
  return { input: accessor(gltf, s.input).values, output: accessor(gltf, s.output), interpolation: s.interpolation || 'LINEAR' };
}

// A sampler's value at time `t` (size 3 or 4; rotations come out normalized)
function sample({ input, output, interpolation }, t, rotation) {
  const size = output.size, values = output.values, n = input.length, cubic = interpolation === 'CUBICSPLINE';
  const at = k => { const o = (cubic ? k * 3 + 1 : k) * size; return Array.from(values.subarray(o, o + size)); };
  if (t <= input[0] || n === 1) return at(0);
  if (t >= input[n - 1]) return at(n - 1);
  let k = 0;
  while (k + 1 < n && input[k + 1] <= t) k++;
  const t0 = input[k], t1 = input[k + 1], d = t1 - t0, u = d > 0 ? (t - t0) / d : 0;
  let out;
  if (interpolation === 'STEP') out = at(k);
  else if (cubic) {
    const p0 = at(k), p1 = at(k + 1), m0 = Array.from(values.subarray((k * 3 + 2) * size, (k * 3 + 3) * size)), m1 = Array.from(values.subarray((k + 1) * 3 * size, ((k + 1) * 3 + 1) * size));
    const u2 = u * u, u3 = u2 * u;
    out = p0.map((_, i) => (2 * u3 - 3 * u2 + 1) * p0[i] + (u3 - 2 * u2 + u) * d * m0[i] + (-2 * u3 + 3 * u2) * p1[i] + (u3 - u2) * d * m1[i]);
  } else {
    const a = at(k), b = at(k + 1);
    if (rotation && a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0) for (let i = 0; i < 4; i++) b[i] = -b[i];
    out = a.map((v, i) => v + (b[i] - v) * u);
  }
  if (rotation) { const l = Math.hypot(...out) || 1; out = out.map(v => v / l); }
  return out;
}

// The turn as XYZ angles nearest `previous` (the same turn has two sets of angles, each any number of turns round)
function nearestEuler(e, previous) {
  if (!previous) return e;
  const wrap = (v, p) => v + 2 * Math.PI * Math.round((p - v) / (2 * Math.PI));
  const options = [e, [e[0] + Math.PI, Math.PI - e[1], e[2] + Math.PI]].map(o => o.map((v, k) => wrap(v, previous[k])));
  const far = o => o.reduce((s, v, k) => s + Math.abs(v - previous[k]), 0);
  return far(options[0]) <= far(options[1]) ? options[0] : options[1];
}

const rotation3 = m => [m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]];

// Each joint's local turn (XYZ angles) and place in the game's terms, from the scene's worlds
function jointLocals(skeleton, world, scale) {
  const W = skeleton.joints.map(joint => rigid(world.get(joint.node), scale));
  return skeleton.joints.map((joint, j) => {
    const local = joint.parent >= 0 ? multiply(invert(W[joint.parent]), W[j]) : W[j];
    return { world: W[j], rotation: eulerOf(rotation3(local)), translation: [local[12], local[13], local[14]] };
  });
}

// Every animation's frames: { name, frames, values (per frame, per joint: rx ry rz tx ty tz) }
function readAnimations(gltf, scene, skeleton, rest, scale, warnings) {
  const { json } = gltf, clips = [];
  for (const [i, animation] of (json.animations || []).entries()) {
    const channels = animation.channels.filter(c => c.target?.node !== undefined && ['translation', 'rotation', 'scale'].includes(c.target.path))
      .map(c => ({ node: c.target.node, path: c.target.path, sampler: sampler(gltf, animation.samplers[c.sampler]) }));
    if (!channels.length) continue;
    const end = Math.max(...channels.map(c => c.sampler.input[c.sampler.input.length - 1]));
    let frames = Math.round(end * FRAME_RATE) + 1;
    if (frames > MAX_FRAMES) { warnings.push(`The animation "${animation.name || i}" is cut to ${MAX_FRAMES / FRAME_RATE} seconds.`); frames = MAX_FRAMES; }
    const values = new Float32Array(frames * skeleton.joints.length * 6), previous = [];
    for (let f = 0; f < frames; f++) {
      const t = f / FRAME_RATE, poses = new Map();
      for (const c of channels) {
        const node = json.nodes[c.node];
        if (!poses.has(c.node)) {
          if (node.matrix) {   // a joint given as a matrix: its parts, for the animation to replace
            const m = node.matrix, s = [Math.hypot(m[0], m[1], m[2]), Math.hypot(m[4], m[5], m[6]), Math.hypot(m[8], m[9], m[10])];
            poses.set(c.node, { t: [m[12], m[13], m[14]], r: quatOf(m, s), s });
          } else poses.set(c.node, { t: node.translation, r: node.rotation, s: node.scale });
        }
        const pose = poses.get(c.node), value = sample(c.sampler, t, c.path === 'rotation');
        if (c.path === 'translation') pose.t = value; else if (c.path === 'rotation') pose.r = value; else pose.s = value;
      }
      const world = worldsOf(json, scene, poses), locals = jointLocals(skeleton, world, scale);
      locals.forEach((local, j) => {
        const e = nearestEuler(local.rotation, previous[j]);
        previous[j] = e;
        values.set([...e, ...local.translation], (f * skeleton.joints.length + j) * 6);
      });
    }
    // The rest pose's angles as near the first frame's, so a track that doesn't move needs no keys
    clips.push({ name: animation.name || `Animation ${i + 1}`, frames, values });
  }
  return clips;
}

function quatOf(m, s) {
  const r = [m[0] / s[0], m[1] / s[0], m[2] / s[0], m[4] / s[1], m[5] / s[1], m[6] / s[1], m[8] / s[2], m[9] / s[2], m[10] / s[2]];
  const trace = r[0] + r[4] + r[8];
  if (trace > 0) { const k = 0.5 / Math.sqrt(trace + 1); return [(r[5] - r[7]) * k, (r[6] - r[2]) * k, (r[1] - r[3]) * k, 0.25 / k]; }
  if (r[0] > r[4] && r[0] > r[8]) { const k = 2 * Math.sqrt(1 + r[0] - r[4] - r[8]); return [0.25 * k, (r[3] + r[1]) / k, (r[6] + r[2]) / k, (r[5] - r[7]) / k]; }
  if (r[4] > r[8]) { const k = 2 * Math.sqrt(1 + r[4] - r[0] - r[8]); return [(r[3] + r[1]) / k, 0.25 * k, (r[7] + r[5]) / k, (r[6] - r[2]) / k]; }
  const k = 2 * Math.sqrt(1 + r[8] - r[0] - r[4]);
  return [(r[6] + r[2]) / k, (r[7] + r[5]) / k, 0.25 * k, (r[1] - r[3]) / k];
}

// --- the .dat ---------------------------------------------------------------------------------------------------------

class Writer {
  // (nothing a pointer points at is at offset 0, which reads as no pointer at all)
  constructor() { this.data = Buffer.alloc(1 << 20); this.size = 0x20; this.relocations = []; }
  alloc(bytes, align = 4) {
    const at = Math.ceil(this.size / align) * align;
    while (at + bytes > this.data.length) { const grown = Buffer.alloc(this.data.length * 2); this.data.copy(grown); this.data = grown; }
    this.data.fill(0, this.size, at + bytes);
    this.size = at + bytes;
    return at;
  }
  put(buffer, align = 32) { const at = this.alloc(buffer.length, align); buffer.copy(this.data, at); return at; }
  u32(at, v) { this.data.writeUInt32BE(v >>> 0, at); }
  f32(at, v) { this.data.writeFloatBE(v, at); }
  pointer(at, target) { if (!target && target !== 0) return; this.data.writeUInt32BE(target, at); this.relocations.push(at); }
  file(rootName, root) {
    const data = this.data.subarray(0, Math.ceil(this.size / 4) * 4), relocs = [...new Set(this.relocations)].sort((a, b) => a - b);
    const table = Buffer.alloc(relocs.length * 4);
    relocs.forEach((at, i) => table.writeUInt32BE(at, i * 4));
    const roots = Buffer.alloc(8);
    roots.writeUInt32BE(root, 0);
    const strings = Buffer.from(`${rootName}\0`, 'latin1'), header = Buffer.alloc(0x20);
    header.writeUInt32BE(0x20 + data.length + table.length + roots.length + strings.length, 0);
    header.writeUInt32BE(data.length, 4); header.writeUInt32BE(relocs.length, 8); header.writeUInt32BE(1, 12);
    return Buffer.concat([header, data, table, roots, strings]);
  }
}

function writeMatrix(w, m) {   // row-major 3x4, as the game's inverse binds are
  const at = w.alloc(0x30);
  for (let row = 0; row < 3; row++) for (let col = 0; col < 4; col++) w.f32(at + (row * 4 + col) * 4, m[col * 4 + row]);
  return at;
}

// The display meshes of one material: its triangles, cut so each has at most ENVELOPES_PER_MESH envelopes
function cutMeshes(triangles, keyOf) {
  const out = [];
  let current = [], keys = new Map();
  for (const t of triangles) {
    const need = [t[0], t[1], t[2]].map(keyOf).filter(k => !keys.has(k));
    if (current.length && (keys.size + new Set(need).size > ENVELOPES_PER_MESH || current.length >= TRIANGLES_PER_MESH)) { out.push({ triangles: current, keys }); current = []; keys = new Map(); }
    for (const v of [t[0], t[1], t[2]]) { const k = keyOf(v); if (!keys.has(k)) keys.set(k, keys.size); }
    current.push(t);
  }
  if (current.length) out.push({ triangles: current, keys });
  return out;
}

function writeAttributes(w, positions, normals, uvs) {
  const at = w.alloc(0x18 * 5);
  const attr = (i, name, kind, components, type, stride, base) => {
    const o = at + i * 0x18;
    w.u32(o, name); w.u32(o + 4, kind); w.u32(o + 8, components); w.u32(o + 12, type); w.data.writeUInt16BE(stride, o + 0x12);
    if (base !== undefined) w.pointer(o + 0x14, base);
  };
  attr(0, 0, 1, 0, 4, 0);                 // matrix index, direct
  attr(1, 9, 3, 1, 4, 12, positions);     // positions xyz, float, 16-bit index
  attr(2, 10, 3, 0, 4, 12, normals);      // normals
  attr(3, 13, 3, 1, 4, 8, uvs);           // texture coordinates st
  w.u32(at + 4 * 0x18, 0xff);
  return at;
}

function floats(list) { const b = Buffer.alloc(list.length * 4); list.forEach((v, i) => b.writeFloatBE(v, i * 4)); return b; }

function writeDat({ skeleton, rest, mesh, materials, clips }) {
  const w = new Writer();
  const jointCount = skeleton.joints.length;
  // joints first, so meshes and envelopes can point at them: root, mesh owner, then the skeleton
  const root = w.alloc(0x40), owner = w.alloc(0x40), offsets = skeleton.joints.map(() => w.alloc(0x40));
  const anyXlu = [...materials.values()].some(m => m.alphaMode !== 'OPAQUE');
  const setJoint = (at, flags, rotation, translation) => {
    w.u32(at + 4, flags);
    [0, 1, 2].forEach(k => { w.f32(at + 0x14 + k * 4, rotation[k]); w.f32(at + 0x20 + k * 4, 1); w.f32(at + 0x2c + k * 4, translation[k]); });
  };
  setJoint(root, JOBJ_ROOT | (anyXlu ? JOBJ_ROOT_XLU : 0), [0, 0, 0], [0, 0, 0]);
  setJoint(owner, JOBJ_OWNER | (anyXlu ? JOBJ_OWNER_XLU : 0), [0, 0, 0], [0, 0, 0]);
  w.pointer(root + 8, owner);
  // A top-level joint folded into the mesh owner can share a vertex with another joint.
  // The game needs both inverse binds for a blend. The owner is at the origin with no rotation.
  w.pointer(owner + 0x38, writeMatrix(w, identity()));
  const firstChild = new Map(), lastChild = new Map();
  skeleton.joints.forEach((joint, j) => {
    setJoint(offsets[j], JOBJ_SKELETON, rest[j].rotation, rest[j].translation);
    w.pointer(offsets[j] + 0x38, writeMatrix(w, invert(rest[j].world)));
    const parentAt = joint.parent >= 0 ? offsets[joint.parent] : owner;
    if (!firstChild.has(parentAt)) { firstChild.set(parentAt, offsets[j]); w.pointer(parentAt + 8, offsets[j]); }
    else w.pointer(lastChild.get(parentAt) + 0x0c, offsets[j]);
    lastChild.set(parentAt, offsets[j]);
  });
  const jointAt = j => (j >= 0 ? offsets[j] : owner);

  // materials
  const mobjs = new Map(), images = new Map();
  for (const [m, texture] of materials) {
    const key = `${texture.format}:${texture.width}:${texture.height}:${texture.data.length}:${texture.data.subarray(0, 64).toString('hex')}`;
    if (!images.has(key)) {
      const pixels = w.put(texture.data, 32), desc = w.alloc(0x18);
      w.pointer(desc, pixels); w.data.writeUInt16BE(texture.width, desc + 4); w.data.writeUInt16BE(texture.height, desc + 6); w.u32(desc + 8, texture.format);
      images.set(key, desc);
    }
    const tobj = w.alloc(0x5c);
    w.u32(tobj + 0x0c, 4);   // GX_TG_TEX0
    [0, 1, 2].forEach(k => w.f32(tobj + 0x1c + k * 4, 1));
    w.u32(tobj + 0x34, texture.wrapS); w.u32(tobj + 0x38, texture.wrapT);
    w.data[tobj + 0x3c] = 1; w.data[tobj + 0x3d] = 1;
    w.u32(tobj + 0x40, texture.alphaMode === 'OPAQUE' ? TOBJ_OPAQUE : TOBJ_ALPHA);
    w.f32(tobj + 0x44, 1); w.u32(tobj + 0x48, 1);
    w.pointer(tobj + 0x4c, images.get(key));
    const colors = w.alloc(0x14);
    w.u32(colors, 0x808080ff); w.u32(colors + 4, 0xffffffff); w.u32(colors + 8, 0x000000ff); w.f32(colors + 0x0c, 1); w.f32(colors + 0x10, 50);
    const mobj = w.alloc(0x18);
    w.u32(mobj + 4, texture.alphaMode === 'OPAQUE' ? RENDER_OPAQUE : RENDER_OPAQUE | RENDER_XLU | (texture.alphaMode === 'BLEND' ? RENDER_NO_ZUPDATE : 0));
    w.pointer(mobj + 8, tobj); w.pointer(mobj + 0x0c, colors);
    mobjs.set(m, mobj);
  }

  // meshes: a display object a material, its meshes cut by envelopes
  const keyOf = v => mesh.envelopes[v].map(([j, wt]) => `${j}:${wt}`).join(',');
  const dominant = v => mesh.envelopes[v].reduce((a, b) => (b[1] > a[1] ? b : a))[0];
  let previousDobj = 0, triangleCount = 0, meshCount = 0;
  const byMaterial = new Map();
  for (const t of mesh.triangles) { if (!byMaterial.has(t[3])) byMaterial.set(t[3], []); byMaterial.get(t[3]).push(t); }
  for (const [m, list] of byMaterial) {
    list.sort((a, b) => dominant(a[0]) - dominant(b[0]) || keyOf(a[0]).localeCompare(keyOf(b[0])));
    let previousPobj = 0, firstPobj = 0;
    for (const part of cutMeshes(list, keyOf)) {
      const vertexIndex = new Map(), pos = [], nrm = [], tex = [];
      const dl = [];
      for (const t of part.triangles) for (const v of [t[0], t[2], t[1]]) {   // the GameCube's winding is the other way round
        if (!vertexIndex.has(v)) {
          vertexIndex.set(v, vertexIndex.size);
          const env = mesh.envelopes[v], p = mesh.positions.slice(v * 3, v * 3 + 3), n = mesh.normals.slice(v * 3, v * 3 + 3);
          if (env.length === 1 && env[0][0] >= 0) {   // one joint: in its own frame
            const inv = invert(rest[env[0][0]].world);
            pos.push(...point(inv, ...p)); nrm.push(...unit(vector(inv, ...n)));
          } else { pos.push(...p); nrm.push(...n); }
          tex.push(mesh.uvs[v * 2], mesh.uvs[v * 2 + 1]);
        }
        dl.push(part.keys.get(keyOf(v)) * 3, vertexIndex.get(v));
      }
      const list32 = Buffer.alloc(Math.ceil((3 + dl.length / 2 * 7) / 32) * 32);
      list32[0] = 0x90; list32.writeUInt16BE(part.triangles.length * 3, 1);
      for (let i = 0, o = 3; i < dl.length; i += 2, o += 7) { list32[o] = dl[i]; list32.writeUInt16BE(dl[i + 1], o + 1); list32.writeUInt16BE(dl[i + 1], o + 3); list32.writeUInt16BE(dl[i + 1], o + 5); }
      const posAt = w.put(floats(pos)), nrmAt = w.put(floats(nrm)), texAt = w.put(floats(tex)), dlAt = w.put(list32);
      const attrs = writeAttributes(w, posAt, nrmAt, texAt);
      const envelopes = [...part.keys.keys()].map(k => {
        const parts = k.split(',').map(s => s.split(':').map(Number)), at = w.alloc(parts.length * 8 + 8);
        parts.forEach(([j, wt], i) => { w.pointer(at + i * 8, jointAt(j)); w.f32(at + i * 8 + 4, wt); });
        return at;
      });
      const envList = w.alloc(envelopes.length * 4 + 4);
      envelopes.forEach((at, i) => w.pointer(envList + i * 4, at));
      const pobj = w.alloc(0x18);
      w.pointer(pobj + 8, attrs);
      w.data.writeUInt16BE(POBJ_ENVELOPE | POBJ_FLAGS | (materials.get(m).doubleSided ? 0 : POBJ_CULL_BACK), pobj + 0x0c);
      w.data.writeUInt16BE(list32.length / 32, pobj + 0x0e);
      w.pointer(pobj + 0x10, dlAt); w.pointer(pobj + 0x14, envList);
      if (previousPobj) w.pointer(previousPobj + 4, pobj); else firstPobj = pobj;
      previousPobj = pobj;
      triangleCount += part.triangles.length; meshCount++;
    }
    const dobj = w.alloc(0x10);
    w.pointer(dobj + 8, mobjs.get(m)); w.pointer(dobj + 0x0c, firstPobj);
    if (previousDobj) w.pointer(previousDobj + 4, dobj); else w.pointer(owner + 0x10, dobj);
    previousDobj = dobj;
  }

  // animations: an animation joint tree of the joint tree's shape (root, owner, then the skeleton), keys where joints move
  const clipRoots = clips.map(clip => {
    const node = j => {
      const anim = w.alloc(0x14);
      if (j < 0) return anim;
      const tracks = [];
      for (let k = 0; k < 6; k++) {
        const values = new Float32Array(clip.frames);
        for (let f = 0; f < clip.frames; f++) values[f] = clip.values[(f * jointCount + j) * 6 + k];
        const restValue = k < 3 ? rest[j].rotation[k] : rest[j].translation[k - 3], tolerance = k < 3 ? ROTATION_TOLERANCE : PLACE_TOLERANCE;
        if (values.every(v => Math.abs(v - restValue) <= tolerance)) continue;
        tracks.push({ type: k < 3 ? TRACK_ROTATION[k] : TRACK_TRANSLATION[k - 3], keys: encodeTrack(values, tolerance) });
      }
      if (!tracks.length) return anim;
      const aobj = w.alloc(0x10);
      w.f32(aobj + 4, Math.max(1, clip.frames - 1));
      let previous = 0;
      for (const { type, keys } of tracks) {
        const fobj = w.alloc(0x14), data = w.put(keys, 4);
        w.u32(fobj + 4, keys.length); w.data[fobj + 0x0c] = type; w.pointer(fobj + 0x10, data);
        if (previous) w.pointer(previous, fobj); else w.pointer(aobj + 8, fobj);
        previous = fobj;
      }
      w.pointer(anim + 8, aobj);
      return anim;
    };
    const tree = (j, children) => {   // a joint's animation node, its children's as its child list
      const anim = node(j);
      let previous = 0;
      for (const child of children) {
        const at = tree(child, skeleton.joints.map((joint, k) => k).filter(k => skeleton.joints[k].parent === child));
        if (previous) w.pointer(previous + 4, at); else w.pointer(anim, at);
        previous = at;
      }
      return anim;
    };
    const top = skeleton.joints.map((_, k) => k).filter(k => skeleton.joints[k].parent < 0);
    const rootAnim = node(-1), ownerAnim = tree(-1, top);
    w.pointer(rootAnim, ownerAnim);
    return rootAnim;
  });

  // the scene: one model set (joints, animations)
  const set = w.alloc(0x10);
  w.pointer(set, root);
  if (clipRoots.length) {
    const list = w.alloc(clipRoots.length * 4 + 4);
    clipRoots.forEach((at, i) => w.pointer(list + i * 4, at));
    w.pointer(set + 4, list);
  }
  const sets = w.alloc(8);
  w.pointer(sets, set);
  const scene = w.alloc(0x10);
  w.pointer(scene, sets);
  return { dat: w.file('scene_data', scene), triangles: triangleCount, meshes: meshCount };
}

// --- all of it --------------------------------------------------------------------------------------------------------

// `still`: joints (their indices in the skeleton) that no animation the model will play turns from their rest under
// their parent, as Wes's moves leave a hand's fingers and a coat's tails. A joint like that moves as its parent does,
// so its vertices are weighted to the nearest joint above it that does move instead: the model looks the same, with
// fewer envelopes and so fewer meshes (the game's object heap holds every mesh and envelope; host/player.c).
// `weights`: { steps, joints } a vertex's weights are cut to (tenths of three joints, unless it says)
function convert(file, { decodeImage, still = null, weights = undefined }) {
  const gltf = readGlb(Buffer.from(file)), { json } = gltf, warnings = [];
  if (!(json.meshes || []).length) fail('That model has no meshes.');
  if ((json.skins || []).length > 1) warnings.push('That model has more than one skin; each joint keeps the first one\'s rest pose.');
  const scene = sceneNodes(json), restWorld = worldsOf(json, scene), skeleton = readJoints(json, scene);
  // the size it's drawn at: metres made the game's units, unless the model is no person's height in metres
  const fold = j => { let k = j; while (k >= 0 && still?.has(k) && skeleton.joints[k].parent >= 0) k = skeleton.joints[k].parent; return still?.has(k) ? -1 : k; };
  const mesh = readMeshes(gltf, scene, skeleton, restWorld, 1, warnings, still ? fold : undefined, weights);
  if (!mesh.triangles.length) fail('That model has no triangles to draw.');
  if (mesh.triangles.length > MAX_TRIANGLES) fail(`That model has ${mesh.triangles.length.toLocaleString('en')} triangles, more than the ${MAX_TRIANGLES.toLocaleString('en')} this can take. Reduce it first (Blender's Decimate modifier does), then import it again.`);
  let lo = Infinity, hi = -Infinity;
  for (let i = 1; i < mesh.positions.length; i += 3) { lo = Math.min(lo, mesh.positions[i]); hi = Math.max(hi, mesh.positions[i]); }
  const height = hi - lo || 1, metres = height >= 0.3 && height <= 3.5, scale = metres ? UNITS_PER_METRE : FALLBACK_HEIGHT / height;
  if (!metres) warnings.push(`The model is ${height.toPrecision(3)} units tall, too tall or short to be in metres, so it's made Wes's height.`);
  for (let i = 0; i < mesh.positions.length; i++) mesh.positions[i] *= scale;
  const rest = jointLocals(skeleton, restWorld, scale);
  const used = [...new Set(mesh.triangles.map(t => t[3]))];
  const materials = readMaterials(gltf, used, decodeImage, warnings);
  const clips = skeleton.joints.length ? readAnimations(gltf, scene, skeleton, rest, scale, warnings) : [];
  if (!skeleton.joints.length) warnings.push('The model has no skeleton, so it can\'t move. Rig it (Mixamo does this for free), then import it again.');
  const { dat, triangles, meshes } = writeDat({ skeleton, rest, mesh, materials, clips });
  const pkx = Buffer.concat([Buffer.alloc(PKX_HEADER), dat]);
  pkx.writeUInt32BE(dat.length, 0);
  return { pkx, info: { version: VERSION, triangles, meshes, vertices: mesh.positions.length / 3, joints: skeleton.joints.length, height: height * scale,
    materials: [...materials.values()].map(({ name, width, height: h, format, alphaMode }) => ({ name, width, height: h, format: format === GX_CMPR ? 'CMPR' : 'RGB5A3', alphaMode })),
    clips: clips.map(({ name, frames }) => ({ name, frames })), jointNames: skeleton.joints.map(joint => joint.name), warnings: [...new Set(warnings)], bytes: pkx.length } };
}

// Throws, saying why, when the game's moves can't be put on a converted model (`pkx`, `info` as convert gives them): they're
// moved onto it by its legs, arms and spine (hero-retarget.js limbs), which the Customize page's motions and the story
// both need, so a model they can't find legs on is refused before it's kept. (One with no skeleton only stands still.)
function checkStands(pkx, info) {
  if (info.joints) limbs(skeletonOf(require('./hsd-model').parseModel(pkx)));
}

// The .glb's base colour images that need decoding, by index: { index: mimeType }
function baseColorImages(file) {
  const { json } = readGlb(Buffer.from(file)), out = {};
  for (const material of json.materials || []) {
    const texture = material.pbrMetallicRoughness?.baseColorTexture ? json.textures?.[material.pbrMetallicRoughness.baseColorTexture.index] : null;
    if (texture?.source !== undefined) out[texture.source] = json.images?.[texture.source]?.mimeType || '';
  }
  return out;
}

module.exports = { VERSION, convert, checkStands, baseColorImages, readGlb, ImportError, encodeCmpr, encodeRgb5a3, nearestEuler, quantize };
