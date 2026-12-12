'use strict';

// Posing a model's skeleton without drawing it (model-rig.js draws), for the Pokémon's walks (pokemon-walk.js): each
// joint's place from nine values a joint (scale, rotation, translation), where its vertices are, and turning and moving
// its joints in the model's space. Matrices are 4x4, column-major; turns are 3x3, column-major.

const IDENTITY3 = [1, 0, 0, 0, 1, 0, 0, 0, 1];
const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const add = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const times = (a, k) => [a[0] * k, a[1] * k, a[2] * k];
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const length = a => Math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
const unit = a => times(a, 1 / (length(a) || 1));
const place = m => [m[12], m[13], m[14]];

function multiply(a, b) {
  const out = new Array(16);
  for (let c = 0; c < 4; c++) {
    const x = b[c * 4], y = b[c * 4 + 1], z = b[c * 4 + 2], w = c === 3 ? 1 : 0;
    out[c * 4] = a[0] * x + a[4] * y + a[8] * z + a[12] * w;
    out[c * 4 + 1] = a[1] * x + a[5] * y + a[9] * z + a[13] * w;
    out[c * 4 + 2] = a[2] * x + a[6] * y + a[10] * z + a[14] * w;
    out[c * 4 + 3] = w;
  }
  return out;
}
const apply = (m, [x, y, z]) => [m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14]];
// null for a matrix flattened to nothing (a joint scaled to 0)
function invert(m) {
  const [a, b, c, , d, e, f, , g, h, i] = m, det = a * (e * i - f * h) - d * (b * i - c * h) + g * (b * f - c * e);
  if (!(Math.abs(det) > 1e-12)) return null;
  const r = [(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det, 0, (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det, 0,
    (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det, 0, 0, 0, 0, 1];
  for (let k = 0; k < 3; k++) r[12 + k] = -(r[k] * m[12] + r[4 + k] * m[13] + r[8 + k] * m[14]);
  return r;
}
function mul3(a, b) {
  const out = new Array(9);
  for (let c = 0; c < 3; c++) for (let r = 0; r < 3; r++) out[c * 3 + r] = a[r] * b[c * 3] + a[3 + r] * b[c * 3 + 1] + a[6 + r] * b[c * 3 + 2];
  return out;
}
const apply3 = (m, [x, y, z]) => [m[0] * x + m[3] * y + m[6] * z, m[1] * x + m[4] * y + m[7] * z, m[2] * x + m[5] * y + m[8] * z];
const transpose3 = m => [m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8]];
// The turn in a matrix's (or turn's) columns, squared up: each of length 1, at right angles
function turnOf(m, stride = m.length === 9 ? 3 : 4) {
  let x = [m[0], m[1], m[2]], y = [m[stride], m[stride + 1], m[stride + 2]];
  const z = [m[stride * 2], m[stride * 2 + 1], m[stride * 2 + 2]];
  if (length(x) < 1e-9) x = cross(y, z);
  x = unit(x);
  y = sub(y, times(x, dot(x, y)));
  if (length(y) < 1e-9) y = cross(z, x);
  y = unit(y);
  let w = cross(x, y);
  if (dot(w, z) < 0) w = times(w, -1);   // (a mirrored joint stays mirrored)
  return [...x, ...y, ...w];
}
function turnAbout(axis, angle) {
  const [x, y, z] = unit(axis), c = Math.cos(angle), s = Math.sin(angle), t = 1 - c;
  return [t * x * x + c, t * x * y + s * z, t * x * z - s * y, t * x * y - s * z, t * y * y + c, t * y * z + s * x, t * x * z + s * y, t * y * z - s * x, t * z * z + c];
}
// The shortest turn from one direction to another
function turnBetween(from, to) {
  const a = unit(from), b = unit(to), axis = cross(a, b), s = length(axis), c = dot(a, b);
  if (s < 1e-7) return c > 0 ? IDENTITY3 : turnAbout(Math.abs(a[0]) < 0.9 ? cross(a, [1, 0, 0]) : cross(a, [0, 1, 0]), Math.PI);
  return turnAbout(axis, Math.atan2(s, c));
}
// A turn part of the way (1 the whole of it)
function partTurn(turn, part) {
  const c = Math.max(-1, Math.min(1, (turn[0] + turn[4] + turn[8] - 1) / 2)), angle = Math.acos(c);
  if (angle < 1e-5) return IDENTITY3;
  let axis = [turn[5] - turn[7], turn[6] - turn[2], turn[1] - turn[3]];
  if (length(axis) < 1e-5) axis = [Math.sqrt(Math.max(0, (turn[0] + 1) / 2)), Math.sqrt(Math.max(0, (turn[4] + 1) / 2)), Math.sqrt(Math.max(0, (turn[8] + 1) / 2))];
  return turnAbout(axis, angle * part);
}
const TAU = 2 * Math.PI;
// The rotation as a joint's values have it: about X, then Y, then Z; the one nearest `near`, of those that are the same
function eulerOf(r, near = null) {
  const sy = Math.max(-1, Math.min(1, -r[2]));
  const e0 = Math.abs(sy) < 0.99999 ? Math.atan2(r[5], r[8]) : Math.atan2(-r[7], r[4]);
  const e1 = Math.asin(sy);
  const e2 = Math.abs(sy) < 0.99999 ? Math.atan2(r[1], r[0]) : 0;
  if (!near) return [e0, e1, e2];
  const n0 = near[0], n1 = near[1], n2 = near[2];
  const a0 = e0 + TAU * Math.round((n0 - e0) / TAU), a1 = e1 + TAU * Math.round((n1 - e1) / TAU), a2 = e2 + TAU * Math.round((n2 - e2) / TAU);
  const fa = (a0 - n0) * (a0 - n0) + (a1 - n1) * (a1 - n1) + (a2 - n2) * (a2 - n2);
  const f0 = e0 + Math.PI, f1 = Math.PI - e1, f2 = e2 + Math.PI;
  const b0 = f0 + TAU * Math.round((n0 - f0) / TAU), b1 = f1 + TAU * Math.round((n1 - f1) / TAU), b2 = f2 + TAU * Math.round((n2 - f2) / TAU);
  const fb = (b0 - n0) * (b0 - n0) + (b1 - n1) * (b1 - n1) + (b2 - n2) * (b2 - n2);
  return fb < fa ? [b0, b1, b2] : [a0, a1, a2];
}
function rotation(x, y, z) {
  const sx = Math.sin(x), cx = Math.cos(x), sy = Math.sin(y), cy = Math.cos(y), sz = Math.sin(z), cz = Math.cos(z);
  return [cz * cy, sz * cy, -sy, cz * sx * sy - cx * sz, sz * sx * sy + cx * cz, cy * sx, cz * cx * sy + sx * sz, sz * cx * sy - sx * cz, cy * cx];
}

// Joint j's matrix in the model's space, made from its values (nine a joint from `at`) and its parent's, into `world`,
// and the scale it passes on into `scales`, as the game makes them (model-rig.js posePlain)
function step(joints, values, at, world, scales, j) {
  const { parent, classicalScale } = joints[j], o = at + j * 9, up = parent >= 0 ? scales[parent] : null;
  const s0 = values[o], s1 = values[o + 1], s2 = values[o + 2];
  const rx = values[o + 3], ry = values[o + 4], rz = values[o + 5];
  const sx = Math.sin(rx), cx = Math.cos(rx), sy = Math.sin(ry), cy = Math.cos(ry), sz = Math.sin(rz), cz = Math.cos(rz);
  let q0 = cz * cy, q1 = sz * cy, q2 = -sy;
  let q3 = cz * sx * sy - cx * sz, q4 = sz * sx * sy + cx * cz, q5 = cy * sx;
  let q6 = cz * cx * sy + sx * sz, q7 = sz * cx * sy - sx * cz, q8 = cy * cx;
  let m0, m1, m2, m4, m5, m6, m8, m9, m10;
  if (up) {
    const u0 = up[0], u1 = up[1], u2 = up[2];
    const r0 = Math.abs(u0) > 1e-3 ? 1 / u0 : 0, r1 = Math.abs(u1) > 1e-3 ? 1 / u1 : 0, r2 = Math.abs(u2) > 1e-3 ? 1 / u2 : 0;
    m0 = q0 * s0 * (r0 ? u0 * r0 : 1); m1 = q1 * s0 * (r1 ? u0 * r1 : 1); m2 = q2 * s0 * (r2 ? u0 * r2 : 1);
    m4 = q3 * s1 * (r0 ? u1 * r0 : 1); m5 = q4 * s1 * (r1 ? u1 * r1 : 1); m6 = q5 * s1 * (r2 ? u1 * r2 : 1);
    m8 = q6 * s2 * (r0 ? u2 * r0 : 1); m9 = q7 * s2 * (r1 ? u2 * r1 : 1); m10 = q8 * s2 * (r2 ? u2 * r2 : 1);
    scales[j] = classicalScale ? up : [s0 * u0, s1 * u1, s2 * u2];
  } else {
    m0 = q0 * s0; m1 = q1 * s0; m2 = q2 * s0;
    m4 = q3 * s1; m5 = q4 * s1; m6 = q5 * s1;
    m8 = q6 * s2; m9 = q7 * s2; m10 = q8 * s2;
    scales[j] = classicalScale ? null : [s0, s1, s2];
  }
  const tx = values[o + 6], ty = values[o + 7], tz = values[o + 8];
  if (parent >= 0) {
    const a = world[parent];
    const a0 = a[0], a1 = a[1], a2 = a[2], a4 = a[4], a5 = a[5], a6 = a[6], a8 = a[8], a9 = a[9], a10 = a[10];
    world[j] = [
      a0 * m0 + a4 * m1 + a8 * m2, a1 * m0 + a5 * m1 + a9 * m2, a2 * m0 + a6 * m1 + a10 * m2, 0,
      a0 * m4 + a4 * m5 + a8 * m6, a1 * m4 + a5 * m5 + a9 * m6, a2 * m4 + a6 * m5 + a10 * m6, 0,
      a0 * m8 + a4 * m9 + a8 * m10, a1 * m8 + a5 * m9 + a9 * m10, a2 * m8 + a6 * m9 + a10 * m10, 0,
      a0 * tx + a4 * ty + a8 * tz + a[12], a1 * tx + a5 * ty + a9 * tz + a[13], a2 * tx + a6 * ty + a10 * tz + a[14], 1
    ];
  } else {
    world[j] = [m0, m1, m2, 0, m4, m5, m6, 0, m8, m9, m10, 0, tx, ty, tz, 1];
  }
}
// Every joint's
function worlds(joints, values, at = 0) {
  const world = new Array(joints.length), scales = new Array(joints.length);
  for (let j = 0; j < joints.length; j++) step(joints, values, at, world, scales, j);
  return world;
}

// Per-model cache for vertices(): inverse-bind arrays, pre-inverted bind frames, and strided sample tables
const vertexCache = new WeakMap();
function cachedModel(model) {
  let entry = vertexCache.get(model);
  if (!entry || entry.shapeCount !== model.shapes.length) {
    const inverse = model.inverseBind.map(m => m && Array.from(m));
    const bindInv = inverse.map(m => (m ? invert(m) : null));
    const total = model.shapes.reduce((sum, shape) => sum + shape.drawIndex.length, 0);
    entry = { shapeCount: model.shapes.length, inverse, bindInv, total, samples: new Map() };
    vertexCache.set(model, entry);
  }
  return entry;
}
function sampleTable(model, entry, most) {
  let table = entry.samples.get(most);
  if (table) return table;
  const stepSize = Math.max(1, entry.total / most), list = [], usedSet = new Set();
  let seen = 0, next = 0;
  for (const shape of model.shapes) {
    const di = shape.drawIndex, pos = shape.position;
    for (let i = 0; i < di.length; i++) {
      if (seen++ < next) continue;
      next += stepSize;
      const d = di[i];
      usedSet.add(d);
      list.push(d, pos[i * 3], pos[i * 3 + 1], pos[i * 3 + 2]);
    }
  }
  table = { list, usedDraws: [...usedSet] };
  entry.samples.set(most, table);
  return table;
}

// Where the model's vertices are with its joints at `world`, each with the joint that moves it most: at most `most` of
// them, taken evenly, and (but with `every`) only those there to see (model-rig.js's draw matrices)
function vertices(model, world, most = Infinity, every = false) {
  const entry = cachedModel(model), { inverse, bindInv } = entry;
  const { list, usedDraws } = sampleTable(model, entry, most);
  const draw = new Array(model.draw.length);
  for (let u = 0; u < usedDraws.length; u++) {
    const d = usedDraws[u], { parts, node: own } = model.draw[d];
    let m, main = parts[0];
    if (parts.length === 1) {
      const part = parts[0];
      const base = part.inverse && inverse[part.joint] ? multiply(world[part.joint], inverse[part.joint]) : world[part.joint];
      if (part.weight === 1) m = base;
      else { m = new Array(16); for (let e = 0; e < 16; e++) m[e] = base[e] * part.weight; }
    } else {
      m = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
      for (let p = 0; p < parts.length; p++) {
        const part = parts[p];
        const matrix = part.inverse && inverse[part.joint] ? multiply(world[part.joint], inverse[part.joint]) : world[part.joint];
        const w = part.weight;
        for (let e = 0; e < 16; e++) m[e] += matrix[e] * w;
        if (w > main.weight) main = part;
      }
    }
    let turned = null;
    if (own) {
      if (own.kind === 'bind') turned = bindInv[own.skeleton];
      else {
        const frame = own.kind === 'root' || !inverse[own.skeleton] ? world[own.skeleton] : multiply(world[own.skeleton], inverse[own.skeleton]);
        const back = invert(frame);
        turned = back && multiply(back, world[own.owner]);
      }
    }
    // a part scaled away to nothing isn't there to see
    const hidden = Math.abs(m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5])) < 1e-4;
    draw[d] = { m: turned ? multiply(m, turned) : m, joint: hidden ? -1 : main.joint };
  }
  const out = [];
  for (let k = 0; k < list.length; k += 4) {
    const { m, joint } = draw[list[k]];
    if (joint < 0 && !every) continue;
    const x = list[k + 1], y = list[k + 2], z = list[k + 3];
    const ax = m[0] * x + m[4] * y + m[8] * z + m[12];
    const ay = m[1] * x + m[5] * y + m[9] * z + m[13];
    const az = m[2] * x + m[6] * y + m[10] * z + m[14];
    if (!every && !(Number.isFinite(ax) && Number.isFinite(ay) && Number.isFinite(az))) continue;
    out.push({ at: [ax, ay, az], joint });
  }
  return out;
}

// A model's values as its meshes are bound to its joints, which is how it was made: standing, or stretched out
function boundValues(model) {
  const { joints } = model, values = new Float32Array(joints.length * 9), world = [], scales = [];
  const { bindInv } = cachedModel(model);
  joints.forEach((joint, j) => {
    const o = j * 9, bound = bindInv[j], back = joint.parent >= 0 ? invert(world[joint.parent]) : null;
    values.set([...joint.scale, ...joint.rotation, ...joint.translation], o);
    if (bound && (back || joint.parent < 0)) {
      const local = back ? multiply(back, bound) : bound;
      values.set([...eulerOf(turnOf(local)), local[12], local[13], local[14]], o + 3);
    }
    step(joints, values, 0, world, scales, j);
  });
  return values;
}

function boundsOf(points) {
  const low = [Infinity, Infinity, Infinity], high = [-Infinity, -Infinity, -Infinity];
  for (let i = 0; i < points.length; i++) {
    const at = points[i].at;
    if (at[0] < low[0]) low[0] = at[0]; if (at[0] > high[0]) high[0] = at[0];
    if (at[1] < low[1]) low[1] = at[1]; if (at[1] > high[1]) high[1] = at[1];
    if (at[2] < low[2]) low[2] = at[2]; if (at[2] > high[2]) high[2] = at[2];
  }
  return { low, high };
}

// Per-skeleton subtree topology for partial Pose refreshes (HSD joints are depth-first pre-order, so a joint's
// descendants are a contiguous range [j, end[j]]; non-preorder skeletons fall back to child traversal).
const treeCache = new WeakMap();
function treeOf(joints) {
  let info = treeCache.get(joints);
  if (info) return info;
  const n = joints.length, children = Array.from({ length: n }, () => []);
  let preorder = true;
  for (let j = 0; j < n; j++) {
    const p = joints[j].parent;
    if (p >= 0) {
      if (p >= j) preorder = false;
      children[p].push(j);
    }
  }
  let end = null;
  if (preorder) {
    end = new Int32Array(n);
    for (let j = n - 1; j >= 0; j--) {
      let last = j;
      for (const c of children[j]) if (end[c] > last) last = end[c];
      end[j] = last;
    }
    // verify every node in [j+1..end[j]] actually descends from j
    for (let j = 0; j < n && preorder; j++) {
      for (let k = j + 1; k <= end[j]; k++) {
        const p = joints[k].parent;
        if (p < j || p > end[j]) { preorder = false; break; }
      }
    }
  }
  info = { preorder, end, children };
  treeCache.set(joints, info);
  return info;
}

// A model's joints being posed: `values` (nine a joint, changed in place from `at` on) and `world`, kept in step
class Pose {
  constructor(joints, values, at = 0) {
    this.joints = joints;
    this.values = values;
    this.at = at;
    this.tree = treeOf(joints);
    this.world = new Array(joints.length);
    this.scales = new Array(joints.length);
    this.refresh();
  }
  refresh() {
    for (let j = 0; j < this.joints.length; j++) step(this.joints, this.values, this.at, this.world, this.scales, j);
  }
  refreshFrom(j) {
    const { preorder, end, children } = this.tree;
    if (preorder) {
      const last = end[j];
      for (let k = j; k <= last; k++) step(this.joints, this.values, this.at, this.world, this.scales, k);
    } else {
      const stack = [j];
      while (stack.length) {
        const k = stack.pop();
        step(this.joints, this.values, this.at, this.world, this.scales, k);
        const kids = children[k];
        for (let i = kids.length - 1; i >= 0; i--) stack.push(kids[i]);
      }
    }
  }
  place(j) { return place(this.world[j]); }
  // the joint's turn in the model's space made `turn`, about where it is
  setTurn(j, turn) {
    const o = this.at + j * 9, parent = this.joints[j].parent;
    const up = parent >= 0 ? turnOf(this.world[parent]) : IDENTITY3;
    const mine = eulerOf(mul3(transpose3(up), turn), [this.values[o + 3], this.values[o + 4], this.values[o + 5]]);
    for (let k = 0; k < 3; k++) this.values[o + 3 + k] = mine[k];
    this.refreshFrom(j);
  }
  turn(j, by) { this.setTurn(j, mul3(by, turnOf(this.world[j]))); }
  // the joint (and all on it) put at `to` in the model's space
  put(j, to) {
    const o = this.at + j * 9, parent = this.joints[j].parent, back = parent >= 0 ? invert(this.world[parent]) : null;
    if (parent >= 0 && !back) return;
    const mine = back ? apply(back, to) : to;
    for (let k = 0; k < 3; k++) this.values[o + 6 + k] = mine[k];
    this.refreshFrom(j);
  }
  // a limb bent so that its end (a joint on `end`, `reach` on from it) is at `to`: the thigh and the shin turned, the
  // knee kept the way it bends now, or bent toward `pole`
  bend(hip, knee, end, to, pole = null) {
    const h = this.place(hip), k = this.place(knee), e = this.place(end), thigh = length(sub(k, h)), shin = length(sub(e, k));
    const toward = sub(to, h), far = length(toward);
    if (thigh < 1e-5 || shin < 1e-5 || far < 1e-5) return;
    const u = times(toward, 1 / far), d = Math.min(Math.max(far, Math.abs(thigh - shin) * 1.001 + 1e-5), (thigh + shin) * 0.9995);
    const along = (thigh * thigh - shin * shin + d * d) / (2 * d), out = Math.sqrt(Math.max(0, thigh * thigh - along * along));
    if (!pole) {
      const line = unit(sub(e, h));
      pole = sub(k, h);
      pole = sub(pole, times(line, dot(pole, line)));
      if (length(pole) < 1e-3 * thigh) pole = [0, 0, 1];
      pole = apply3(turnBetween(line, u), pole);
    }
    pole = sub(pole, times(u, dot(pole, u)));
    if (length(pole) < 1e-6) return;
    const bent = add(h, add(times(u, along), times(unit(pole), out)));
    this.turn(hip, turnBetween(sub(k, h), sub(bent, h)));
    this.turn(knee, turnBetween(sub(this.place(end), this.place(knee)), sub(add(h, times(u, d)), this.place(knee))));
  }
}

module.exports = { IDENTITY3, sub, add, times, dot, cross, length, unit, place, multiply, apply, invert, mul3, apply3, transpose3, turnOf, turnAbout, turnBetween, partTurn,
  eulerOf, rotation, step, worlds, vertices, boundValues, boundsOf, Pose };
