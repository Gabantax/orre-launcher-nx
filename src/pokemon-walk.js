'use strict';

// A walk and a run for a Pokémon's model, which the games' battle models have none of. With the player's 3DS ROM they
// are the 3DS games' own for that Pokémon (walk-motions.js), moved onto whichever model the game shows for it: the
// GameCube's, Battle Revolution's, or the 3DS games' themselves (whose joints are the motions' own, so it's exact).
//
// How a motion is moved onto another skeleton. Each joint is matched with the bone that moves the same part of the
// Pokémon (the vertices it moves are near the vertices that bone moves, with both posed as alike as they can be, made
// the same size and laid over one another). Then, the model keeping how its own game has it stand (stanceClip):
//   - each joint turns as its bone does about the middle of its step, and the body goes up and down as theirs does;
//   - each foot goes round as theirs does about where the model's own stands, and is on the ground when that is.
// One that only hovers goes on hovering as it does in battle (own-walk.js). One that can't keep how it stands (it has no
// feet, or lies down in battle, and its Pokémon gets up to walk) takes the 3DS games' poses (movedClip): each joint turns
// to point as its bone does, and its legs are bent to put its feet where theirs are, scaled.
// Bones keep the model's own lengths.
const pose = require('./walk-pose');
const { study, legsOf: standsOn, ownWalk } = require('./own-walk');
const { sub, add, times, length, place, apply, invert, mul3, transpose3, turnOf, turnBetween, eulerOf, worlds, vertices, boundsOf, boundValues } = pose;

const VERSION = 1;
const FRAME_RATE = 30;

// --- matching a model's joints with a motion's bones -----------------------------------------------------------------

const middle = list => { const sorted = [...list].sort((a, b) => a - b); return sorted[sorted.length >> 1]; };
const sizeOf = ({ low, high }) => high.map((v, k) => Math.max(v - low[k], 1e-4));
// the motion's bones as they are matched: as the Pokémon stands, or as its model is made
const standOf = motion => motion.pose || (motion.pose = Float32Array.from(motion.joints.flatMap(bone => bone.stand)));
// a bone the 3DS games' models have for other reasons: the model's own root, its meshes', its effects'
const spare = name => /^pm\d|^Origin$|Skin$|^Vri|^Eff|^Loc|Fire(Core|AS)/.test(name);

// What takes the motion's space to the model's: the model as it stands (`cloud`) over the Pokémon as the motion has it
function overlay(motionCloud, cloud) {
  const a = boundsOf(motionCloud), b = boundsOf(cloud), sa = sizeOf(a), sb = sizeOf(b);
  const scale = Math.cbrt(sb[0] / sa[0] * (sb[1] / sa[1]) * (sb[2] / sa[2]));
  const from = [0, a.low[1], (a.low[2] + a.high[2]) / 2], to = [0, b.low[1], (b.low[2] + b.high[2]) / 2];
  return { scale, from, to, size: Math.cbrt(sb[0] * sb[1] * sb[2]), tall: sa[1], place: at => add(times(sub(at, from), scale), to), back: at => add(times(sub(at, to), 1 / scale), from) };
}

// Pack points [{ joint, at }] sorted by Y for fast exact nearest-neighbor queries
function packCloud(points) {
  const n = points.length;
  const order = Array.from({ length: n }, (_, i) => i).sort((a, b) => points[a].at[1] - points[b].at[1]);
  const coords = new Float64Array(n * 3), joints = new Int32Array(n);
  for (let i = 0; i < n; i++) {
    const p = points[order[i]];
    coords[i * 3] = p.at[0]; coords[i * 3 + 1] = p.at[1]; coords[i * 3 + 2] = p.at[2];
    joints[i] = p.joint;
  }
  return { coords, joints, n };
}

// Pack plain [x, y, z] points sorted by Y into a flat Float64Array
function packSorted(points) {
  const n = points.length;
  const order = Array.from({ length: n }, (_, i) => i).sort((a, b) => points[a][1] - points[b][1]);
  const arr = new Float64Array(n * 3);
  for (let i = 0; i < n; i++) {
    const p = points[order[i]];
    arr[i * 3] = p[0]; arr[i * 3 + 1] = p[1]; arr[i * 3 + 2] = p[2];
  }
  return arr;
}

// Which side each joint is of: 1 the left, -1 the right, 0 neither. Limbs come in pairs, two much the same on one joint;
// the one further left is the left one, however the Pokémon is twisted.
function sidesOf(joints, at, counts, reach, size) {
  const sides = new Array(joints.length).fill(0), many = joints.map((_, j) => (counts[j] > 0 ? 1 : 0)), own = [...many];
  for (let j = joints.length - 1; j > 0; j--) if (joints[j].parent >= 0) many[joints[j].parent] += many[j];
  joints.forEach(({ parent }, j) => {
    if (!own[j] || parent < 0) return;
    if (sides[parent]) { sides[j] = sides[parent]; return; }
    let best = null;
    joints.forEach((other, k) => {
      if (k === j || other.parent !== parent || !own[k]) return;
      const unlike = Math.abs(many[j] - many[k]) / Math.max(many[j], many[k]) + Math.abs(reach[j] - reach[k]) * 4 + Math.abs(counts[j] - counts[k]) / Math.max(counts[j], counts[k]) * 0.5 +
        Math.abs(length(sub(at[j], at[parent])) - length(sub(at[k], at[parent]))) / size * 4;
      if (unlike < 0.5 && (!best || unlike < best.unlike)) best = { k, unlike };
    });
    const across = best ? at[j][0] - at[best.k][0] : 0;
    if (Math.abs(across) > 0.03 * size) sides[j] = Math.sign(across);
    else if (!best && Math.abs(at[j][0]) > 0.12 * size) sides[j] = Math.sign(at[j][0]);
  });
  return sides;
}

// The bone each of the model's joints goes with (-1 none): the whole tree's matched at once, for the least of
//   - how far each joint is from its bone, both standing;
//   - how few of the vertices it moves (or that are on it) are by vertices that bone moves (or that are on it);
//   - how far a joint's bone is from being on its parent's bone, as the joint is on its parent.
function matchJoints(model, world, cloud, motion, over, parts, near) {
  const { joints } = model, bones = motion.joints, count = joints.length, total = bones.length;
  const there = motion.cloud.map(({ joint, at }) => ({ joint, at: over.place(at) })), soft = (0.04 * over.size) ** 2;
  const own = joints.map(() => new Float64Array(total)), sums = new Float64Array(count);
  const packedThere = packCloud(there), packedCloud = packCloud(cloud);
  const tCoords = packedThere.coords, tJoints = packedThere.joints, tn = packedThere.n;
  const cCoords = packedCloud.coords, cJoints = packedCloud.joints, cn = packedCloud.n;
  if (tn > 0) {
    let j0 = 0;
    for (let i = 0; i < cn; i++) {
      const i3 = i * 3, px = cCoords[i3], py = cCoords[i3 + 1], pz = cCoords[i3 + 2], cj = cJoints[i];
      while (j0 < tn - 1 && tCoords[j0 * 3 + 1] < py) j0++;
      let d0 = Infinity, d1 = Infinity, d2 = Infinity, d3 = Infinity;
      let b0 = -1, b1 = -1, b2 = -1, b3 = -1;
      for (let j = j0; j < tn; j++) {
        const j3 = j * 3, dy = tCoords[j3 + 1] - py, dy2 = dy * dy;
        if (dy2 >= d3) break;
        const dx = tCoords[j3] - px, dz = tCoords[j3 + 2] - pz, d = dx * dx + dy2 + dz * dz;
        if (d < d3) {
          const bj = tJoints[j];
          if (d < d0) { d3 = d2; b3 = b2; d2 = d1; b2 = b1; d1 = d0; b1 = b0; d0 = d; b0 = bj; }
          else if (d < d1) { d3 = d2; b3 = b2; d2 = d1; b2 = b1; d1 = d; b1 = bj; }
          else if (d < d2) { d3 = d2; b3 = b2; d2 = d; b2 = bj; }
          else { d3 = d; b3 = bj; }
        }
      }
      for (let j = j0 - 1; j >= 0; j--) {
        const j3 = j * 3, dy = py - tCoords[j3 + 1], dy2 = dy * dy;
        if (dy2 >= d3) break;
        const dx = tCoords[j3] - px, dz = tCoords[j3 + 2] - pz, d = dx * dx + dy2 + dz * dz;
        if (d < d3) {
          const bj = tJoints[j];
          if (d < d0) { d3 = d2; b3 = b2; d2 = d1; b2 = b1; d1 = d0; b1 = b0; d0 = d; b0 = bj; }
          else if (d < d1) { d3 = d2; b3 = b2; d2 = d1; b2 = b1; d1 = d; b1 = bj; }
          else if (d < d2) { d3 = d2; b3 = b2; d2 = d; b2 = bj; }
          else { d3 = d; b3 = bj; }
        }
      }
      const row = own[cj];
      let wsum = 0;
      if (b0 >= 0) { const w = soft / (soft + d0); row[b0] += w; wsum += w; }
      if (b1 >= 0) { const w = soft / (soft + d1); row[b1] += w; wsum += w; }
      if (b2 >= 0) { const w = soft / (soft + d2); row[b2] += w; wsum += w; }
      if (b3 >= 0) { const w = soft / (soft + d3); row[b3] += w; wsum += w; }
      sums[cj] += wsum;
    }
  }
  // with what is on each joint, and each bone
  const all = own.map(row => Float64Array.from(row)), counts = Float64Array.from(sums);
  for (let j = count - 1; j > 0; j--) if (joints[j].parent >= 0) { const p = joints[j].parent, src = all[j], dst = all[p]; for (let b = 0; b < total; b++) dst[b] += src[b]; counts[p] += counts[j]; }
  const boneAt = worlds(bones, standOf(motion)).map(m => over.place(place(m)));
  const isOn = bones.map((_, b) => { const set = new Set(); for (let k = b; k >= 0; k = bones[k].parent) set.add(k); return set; });
  const parentsFirst = bones.every((bone, b) => bone.parent < b);
  // how far down each goes: to the end of what's on it, along the joints
  const down = (list, at, uses, points) => {
    const far = new Float64Array(list.length);
    for (const point of points) far[point.joint] = Math.max(far[point.joint], 0.7 * length(sub(point.at, at[point.joint])) / over.size);
    for (let j = list.length - 1; j > 0; j--) { const { parent } = list[j]; if (parent >= 0 && uses(j)) far[parent] = Math.max(far[parent], far[j] + length(sub(at[j], at[parent])) / over.size); }
    return far;
  };
  const jointAt = world.map(place), reach = down(joints, jointAt, j => counts[j] > 0, cloud), reaches = down(bones, boneAt, b => !spare(bones[b].name), there);
  const sides = sidesOf(joints, jointAt, counts, reach, over.size), itsSides = bones.map(({ name }) => (/^L[A-Z]/.test(name) ? 1 : /^R[A-Z](?!oot)/.test(name) ? -1 : 0));
  const real = bones.map(({ name }) => !spare(name));
  const underBuf = new Float64Array(total);
  const costs = joints.map((_, j) => {
    const row = new Float64Array(total), at = jointAt[j];
    if (!counts[j]) return row;   // (it moves nothing, and nor does what's on it: it goes with its parent)
    if (parentsFirst) {
      underBuf.set(all[j]);
      for (let b = total - 1; b > 0; b--) { const p = bones[b].parent; if (p >= 0) underBuf[p] += underBuf[b]; }
    } else {
      underBuf.fill(0);
      for (let b = 0; b < total; b++) for (let q = 0; q < total; q++) if (isOn[q].has(b)) underBuf[b] += all[j][q];
    }
    const sj = sums[j], cj = counts[j], rj = reach[j], sideJ = sides[j], ax = at[0], ay = at[1], az = at[2], invSize = 1 / over.size;
    for (let b = 0; b < total; b++) {
      if (!real[b]) { row[b] = joints[j].parent < 0 ? 0 : 5; continue; }
      const ba = boneAt[b], dx = ba[0] - ax, dy = ba[1] - ay, dz = ba[2] - az;
      const far = Math.sqrt(dx * dx + dy * dy + dz * dz) * invSize;
      // the other side's, or none
      const across = sideJ * itsSides[b] < 0 ? 0.4 : sideJ && !itsSides[b] ? 0.06 : 0;
      const share = sj > 0 ? own[j][b] / sj : 0;
      row[b] = across + near * Math.min(far, 1) + 0.5 * Math.min(0.3, Math.abs(rj - reaches[b])) + (sj > 0 ? 0.10 * (1 - share) : 0) + 0.12 * (1 - underBuf[b] / cj);
    }
    return row;
  });
  // the joints the model's own file says its head, hands, feet and tail are (its battle effects': parts) go with those
  const has = new Map(parts.map(({ joint, part }) => {
    while (joint > 0 && !sums[joint]) joint = joints[joint].parent;   // (the nearest that moves something)
    return [part, joint];
  }));
  for (const [part, j] of has) {
    if (!(j > 0)) continue;
    const side = jointAt[j][0] > 0 ? 'L' : 'R', sided = Math.abs(jointAt[j][0]) > 0.03 * over.size;
    const fits = { head: /^(Head|Jaw|UpperJaw|LowerJaw|UpperBeak|LowerBeak|RootJaw|Nose)$/, tail: /Tail/,
      hand: sided ? new RegExp(`^${side}.*(Hand|Finger|ForeArm)`) : null, foot: sided ? new RegExp(`^${side}.*(Foot|Toe)`) : null }[part.replace(/[12]$/, '')];
    const some = fits && bones.map(({ name }, b) => (fits.test(name) && !spare(name) ? b : -1)).filter(b => b >= 0);
    if (!some || !some.length) continue;
    for (let b = 0; b < total; b++) if (!some.includes(b)) costs[j][b] += part === 'head' ? 0.35 : part === 'tail' ? 0.25 : 0.12;
  }
  // precompute each bone's edge length to its parent once
  const edgeLen = new Float64Array(total), edgeUp = new Float64Array(total);
  for (let b = 0; b < total; b++) {
    const p = bones[b].parent;
    if (p >= 0) {
      const len = length(sub(boneAt[b], boneAt[p]));
      edgeLen[b] = len;
      edgeUp[b] = 0.01 + Math.min(0.2, 1.5 * len / over.size);
    }
  }
  // how far bone `b` is from being the next after bone `a`, and distance along bones between them
  const step = new Array(total), along = new Array(total), invSize = 1 / over.size;
  for (let a = 0; a < total; a++) {
    const sRow = step[a] = new Float64Array(total), aRow = along[a] = new Float64Array(total);
    for (let b = 0; b < total; b++) {
      let ups = 0, far = 0, top = a;
      const onB = isOn[b];
      for (; top >= 0 && !onB.has(top); top = bones[top].parent) { ups += edgeUp[top]; far += edgeLen[top]; }
      let passed = 0;
      for (let k = b; k >= 0 && k !== top; k = bones[k].parent) {
        far += edgeLen[k];
        if (k !== b && real[k]) passed++;
      }
      sRow[b] = ups + 0.008 * (b === top ? 0 : passed);
      aRow[b] = far * invSize;
    }
  }
  const best = joints.map(() => new Float64Array(total)), pick = joints.map(() => new Int16Array(total)), kids = joints.map(() => []);
  joints.forEach(({ parent }, j) => { if (parent >= 0) kids[parent].push(j); });
  for (let j = count - 1; j >= 0; j--) {
    const ownJ = own[j], costJ = costs[j], kidsJ = kids[j];
    for (let b = 0; b < total; b++) {
      let sum = costJ[b];
      for (let i = 0; i < kidsJ.length; i++) sum += best[kidsJ[i]][b];
      ownJ[b] = sum;   // (used again: the cost of this joint with bone b, and all on it)
    }
    const bestJ = best[j], pickJ = pick[j];
    if (!counts[j] && !kidsJ.length) {
      for (let a = 0; a < total; a++) { bestJ[a] = 0; pickJ[a] = a; }
      continue;
    }
    // two joints apart are likely on two bones
    const off = joints[j].parent >= 0 ? length(sub(jointAt[j], jointAt[joints[j].parent])) / over.size : 0, same = counts[j] ? 0.5 * Math.min(0.08, off) : 0;
    if (counts[j]) {
      for (let a = 0; a < total; a++) {
        const sRow = step[a], aRow = along[a];
        let low = Infinity, chosen = 0;
        for (let b = 0; b < total; b++) {
          let diff = aRow[b] - off; if (diff < 0) diff = -diff;
          const cost = ownJ[b] + sRow[b] + 0.6 * (diff < 0.4 ? diff : 0.4) + (b === a ? same : 0);
          if (cost < low) { low = cost; chosen = b; }
        }
        bestJ[a] = low; pickJ[a] = chosen;
      }
    } else {
      // when !counts[j] (with kids): cost is ownJ[b] + (b === a ? 0 : 1), so best is either a itself or global min + 1
      let minVal = Infinity, minIdx = 0;
      for (let b = 0; b < total; b++) if (ownJ[b] < minVal) { minVal = ownJ[b]; minIdx = b; }
      const alt = minVal + 1;
      for (let a = 0; a < total; a++) {
        if (ownJ[a] < alt || (ownJ[a] === alt && a <= minIdx)) { bestJ[a] = ownJ[a]; pickJ[a] = a; }
        else { bestJ[a] = alt; pickJ[a] = minIdx; }
      }
    }
  }
  const map = new Array(count).fill(-1);
  for (let j = 0; j < count; j++) {
    const { parent } = joints[j];
    if (parent >= 0) map[j] = pick[j][map[parent]];
    else { let low = Infinity; for (let b = 0; b < total; b++) if (own[j][b] < low) { low = own[j][b]; map[j] = b; } }
  }
  return { map, moves: counts };
}

// Whether the model's joints are the motion's own bones (a model made from the 3DS games')
function sameSkeleton(model, motion) {
  const { joints } = model;
  // (the model has the bones in order, perhaps under a root of its own, and perhaps some of its own after)
  for (const lead of [0, 1]) {
    if (joints.length < motion.joints.length + lead) continue;
    const ok = motion.joints.every((bone, b) => {
      const joint = joints[b + lead], mine = [...joint.scale, ...joint.rotation, ...joint.translation];
      return (joint.parent === bone.parent + lead || (bone.parent < 0 && joint.parent === lead - 1)) && [6, 7, 8].every(c => b === 0 || Math.abs(mine[c] - bone.rest[c]) < 0.02);
    });
    if (ok) return lead;
  }
  return -1;
}

// --- the 3DS games' motion on the model ------------------------------------------------------------------------------

// `base`: the model's nine values a joint as it stands; `clip` one of the motion's
function exactClip(model, base, motion, clip, lead) {
  const count = model.joints.length, bones = motion.joints.length, values = new Float32Array(clip.frames * count * 9);
  for (let f = 0; f < clip.frames; f++) {
    values.set(base, f * count * 9);
    // (not the first bone, which the game places the model by)
    for (let b = 1; b < bones; b++) for (let c = 0; c < 9; c++) values[(f * count + b + lead) * 9 + c] = clip.values[(f * bones + b) * 9 + c];
  }
  return { frames: clip.frames, values };
}

// What a motion's bones do through a clip, against how they stand: turns, and squashes (cached by clip + stand pose)
const boneMovesCache = new WeakMap();
function boneMoves(motion, clip) {
  const stood = standOf(motion);
  let byPose = boneMovesCache.get(clip);
  if (byPose && byPose.has(stood)) return byPose.get(stood);
  const bones = motion.joints, count = bones.length, stand = worlds(bones, stood);
  const standBack = stand.map(m => transpose3(turnOf(m)));
  const frames = [];
  for (let f = 0; f < clip.frames; f++) {
    const world = worlds(bones, clip.values, f * count * 9);
    frames.push({ world, turn: world.map((m, b) => mul3(turnOf(m), standBack[b])) });
  }
  const squash = (f, b) => [0, 1, 2].map(c => { const s = stood[b * 9 + c]; return Math.abs(s) > 0.05 ? Math.max(0.6, Math.min(1.6, clip.values[(f * count + b) * 9 + c] / s)) : 1; });
  const result = { stand, frames, squash };
  if (!byPose) { byPose = new WeakMap(); boneMovesCache.set(clip, byPose); }
  byPose.set(stood, result);
  return result;
}

// The feet: bones that come down to the ground in the clip and slide back along it
function feetOf(motion, moves, tall) {
  // a run's are the walk's, where those still come down and go back: one that flies has none
  const walks = motion.feet;
  if (walks) {
    const still = walks.map(({ bone, name }) => {
      const at = moves.frames.map(({ world }) => place(world[bone])), low = Math.min(...at.map(p => p[1])), slide = Math.max(...at.map(p => p[2])) - Math.min(...at.map(p => p[2]));
      // (at its lowest it goes back, faster than it does on the whole)
      const f = at.findIndex(p => p[1] === low), n = at.length, back = (at[(f + n - 1) % n][2] - at[(f + 1) % n][2]) / 2;
      return slide > 0.06 * tall && low > -0.05 * tall && low < 0.25 * tall && back > 0.5 * slide / n ? { bone, name, at, low } : null;
    }).filter(Boolean);
    return still.length > walks.length / 2 ? still : [];
  }
  const names = motion.joints.map(joint => joint.name), out = [];
  names.forEach((name, b) => {
    if (!/^[LR]/.test(name) || !/(Foot|Hand|Toe|Leg|ForeArm)/.test(name) || spare(name)) return;
    const at = moves.frames.map(({ world }) => place(world[b])), low = Math.min(...at.map(p => p[1])), slide = Math.max(...at.map(p => p[2])) - Math.min(...at.map(p => p[2]));
    if (!(slide > 0.06 * tall && low < 0.2 * tall)) return;
    // on the ground, it goes back with it: at much the same speed all along
    const span = Math.max(...at.map(p => p[1])) - low, speeds = at.map((p, f) => { const q = at[(f + 1) % at.length]; return Math.max(p[1], q[1]) - low < 0.2 * span + 0.004 * tall ? p[2] - q[2] : null; }).filter(v => v !== null);
    const back = speeds.filter(v => v > 0);
    if (speeds.length < 2 || back.length < 0.7 * speeds.length) return;
    out.push({ bone: b, name, at, low });
  });
  // an ankle over its toes, unless the toes are all there is
  const under = (a, b) => { for (let k = motion.joints[b].parent; k >= 0; k = motion.joints[k].parent) if (k === a) return true; return false; };
  // (wings that come low: feet only where its feet are)
  if (names.some(name => /Foot/.test(name)) && !out.some(foot => /Foot|Toe|Leg/.test(foot.name))) return [];
  const ends = out.filter(foot => /Foot|Hand/.test(foot.name) && !out.some(other => other !== foot && /Foot|Hand/.test(other.name) && under(foot.bone, other.bone)));
  for (const foot of out) if (!ends.some(end => end === foot || under(end.bone, foot.bone) || under(foot.bone, end.bone))) ends.push(foot);
  // (and the other side's: one that limps has both)
  for (const { name } of [...ends]) {
    const b = names.indexOf((name[0] === 'L' ? 'R' : 'L') + name.slice(1));
    if (b < 0 || ends.some(end => end.bone === b || under(end.bone, b) || under(b, end.bone))) continue;
    const at = moves.frames.map(({ world }) => place(world[b]));
    ends.push({ bone: b, name: names[b], at, low: Math.min(...at.map(p => p[1])) });
  }
  return ends;
}

const ancestors = (joints, j) => { const out = []; for (let k = joints[j].parent; k >= 0; k = joints[k].parent) out.push(k); return out; };
// Where a limb leaves the body: the joints from `end` up to the first that others of `ends` are on too, the top one first
function limbOf(joints, end, ends, trunk) {
  const body = new Set(trunk);
  for (const other of ends) if (other !== end) for (const k of ancestors(joints, other)) body.add(k);
  return [end, ...ancestors(joints, end)].reverse().filter(k => !body.has(k));
}

// The model's legs: for each foot of the motion's, the model's joint that is it, and the hip and knee over that
function legsOf(model, baseWorld, weights, motion, moves, over, standAt, feetAt, stands) {
  const { joints } = model, bones = motion.joints, feet = motion.given || feetOf(motion, moves, over.tall), at = baseWorld.map(place), low = over.to[1], tall = over.tall * over.scale;
  if (!feet.length) return [];
  const heads = bones.map(({ name }, b) => (/^(Head|Jaw)$/.test(name) ? b : -1)).filter(b => b >= 0);
  const itsTrunk = new Set(heads.flatMap(b => [b, ...ancestors(bones, b)]));
  // each foot with each joint that might be it: one that moves something, low down, on that side
  const pairs = [];
  feet.forEach((foot, f) => joints.forEach((_, j) => {
    if (j === 0 || !weights[j] || at[j][1] - low > 0.45 * tall) return;
    const want = standAt[foot.bone], d = sub(at[j], want);
    if (Math.abs(want[0]) > 0.03 * over.size && at[j][0] * want[0] < 0) return;
    pairs.push({ f, j, cost: Math.hypot(d[0], d[1] * 1.3, d[2]) / over.size });
  }));
  // the pairs that cost least all together: the nearest taken first, then swapped while that helps
  pairs.sort((a, b) => a.cost - b.cost);
  const taken = new Map(), related = (a, b) => a === b || ancestors(joints, a).includes(b) || ancestors(joints, b).includes(a);
  const costOf = (f, j) => pairs.find(pair => pair.f === f && pair.j === j)?.cost ?? 9;
  for (const { f, j } of pairs) if (!taken.has(f) && ![...taken.values()].some(k => related(k, j))) taken.set(f, j);
  for (let again = true, n = 0; again && n < 8; n++) {
    again = false;
    for (const [f, j] of taken) for (const [g, k] of taken) if (f < g && costOf(f, k) + costOf(g, j) < costOf(f, j) + costOf(g, k) - 1e-6) { taken.set(f, k); taken.set(g, j); again = true; break; }
  }
  // what the model stands on, where that's as many legs as the motion's: each side's from the front back
  if (stands.length === feet.length && feet.length) {
    const side = list => list.sort((a, b) => b.z - a.z);
    for (const way of [1, -1]) {
      const its = side(feet.map((foot, f) => ({ f, z: standAt[foot.bone][2], x: standAt[foot.bone][0] })).filter(({ x }) => Math.sign(x) === way));
      const mine = side(stands.filter(leg => leg.side === way && leg.foot !== leg.hip).map(leg => ({ leg, z: leg.place[2] })));
      if (its.length === mine.length) its.forEach(({ f }, i) => taken.set(f, mine[i].leg.foot));
    }
  }
  const ends = [...taken.values()], legs = [];
  // the joint most of the model hangs from that isn't on a leg
  let head = -1;
  joints.forEach((_, j) => { if (weights[j] && !ends.some(end => end === j || ancestors(joints, end).includes(j) || ancestors(joints, j).includes(end)) && (head < 0 || weights[j] > weights[head])) head = j; });
  const trunk = head >= 0 ? [head, ...ancestors(joints, head)] : [0];
  for (const [f, end] of taken) {
    const foot = feet[f], chain = limbOf(joints, end, ends, trunk), its = limbOf(bones, foot.bone, feet.map(each => each.bone), itsTrunk);
    const sure = stands.length === feet.length && stands.some(leg => leg.foot === end);
    if ((costOf(f, end) > 0.45 && !sure) || chain.length < 2 || its.length < 2) continue;
    // joints in the same place are one
    const line = chain.filter((k, i) => i === chain.length - 1 || length(sub(at[chain[i + 1]], at[k])) > 0.012 * over.size);
    // (from its highest on: some models' hips are lower than the thigh is)
    while (line.length > 3 && at[line[1]][1] > at[line[0]][1] + 0.01 * over.size) line.shift();
    if (line.length < 2) continue;
    const hip = line[0], between = line.slice(1, -1), across = sub(at[end], at[hip]);
    const off = k => length(pose.cross(sub(at[k], at[hip]), pose.unit(across)));
    const knee = between.length ? between.reduce((best, k) => (off(k) > off(best) ? k : best), between[0]) : -1;
    const run = (list, where) => list.slice(1).reduce((sum, k, i) => sum + length(sub(where[k], where[list[i]])), 0);
    const mine = run(line, at), theirs = run(its, standAt);
    if (mine < 0.03 * over.size || theirs < 1e-4) continue;
    legs.push({ ...foot, end, knee, hip, reach: mine, thigh: its[0], size: Math.max(0.75, Math.min(1.25, mine / theirs)), floor: Math.max(0, feetAt[end][1]) });
  }
  // a foot's joint is as high over the ground as it stands, unless it stands with that foot up
  for (const leg of legs) leg.floor = Math.min(leg.floor, middle(legs.map(each => each.floor)) + 0.05 * over.size);
  return legs;
}

// Where each of the model's joints is on the motion's skeleton: on the bone it goes with, or, along a tail or a neck or
// a snake's body, as far along it as the joint is along its own
function anchorsOf(joints, map, weights, at, bones, boneAt, legs) {
  const anchors = map.map(b => ({ b, c: -1, t: 0 })), kids = joints.map(() => []), leg = new Set(legs.flatMap(({ hip, knee, end }) => [hip, knee, end]));
  joints.forEach(({ parent }, j) => { if (parent >= 0 && weights[j]) kids[parent].push(j); });
  const seen = new Set();
  joints.forEach((_, start) => {
    if (start === 0 || !weights[start] || seen.has(start) || map[start] < 0) return;
    const chain = [start];
    while (kids[chain[chain.length - 1]].length === 1) chain.push(kids[chain[chain.length - 1]][0]);
    for (const j of chain) seen.add(j);
    if (chain.length < 3 || chain.some(j => leg.has(j))) return;
    const end = map[chain[chain.length - 1]], path = [end];
    while (path[0] !== map[start] && bones[path[0]].parent >= 0) path.unshift(bones[path[0]].parent);
    if (path[0] !== map[start] || path.length < 2) return;
    const along = (list, where) => list.reduce((sums, k, i) => [...sums, i ? sums[i - 1] + length(sub(where[k], where[list[i - 1]])) : 0], []);
    const mine = along(chain, at), its = along(path, boneAt), whole = mine[mine.length - 1], total = its[its.length - 1];
    if (!(whole > 1e-4) || !(total > 1e-4)) return;
    chain.forEach((j, i) => {
      const to = mine[i] / whole * total;
      let k = 0;
      while (k < path.length - 2 && its[k + 1] < to) k++;
      const t = Math.max(0, Math.min(1, (to - its[k]) / Math.max(its[k + 1] - its[k], 1e-6)));
      anchors[j] = t > 0.98 ? { b: path[k + 1], c: -1, t: 0 } : { b: path[k], c: path[k + 1], t };
    });
  });
  return anchors;
}

// How far apart two turns are, in radians
const turnApart = (a, b) => Math.acos(Math.max(-1, Math.min(1, (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] + a[4] * b[4] + a[5] * b[5] + a[6] * b[6] + a[7] * b[7] + a[8] * b[8] - 1) / 2)));
// The most each of the joints turns, in the model's space, from one frame of a clip to the next
function sharpest(joints, clip) {
  const most = new Float64Array(joints.length);
  let last = null;
  for (let f = 0; f <= clip.frames; f++) {
    const turns = worlds(joints, clip.values, (f % clip.frames) * joints.length * 9).map(m => turnOf(m));
    if (last) for (let j = 0; j < joints.length; j++) most[j] = Math.max(most[j], turnApart(last[j], turns[j]));
    last = turns;
  }
  return most;
}
// A joint's own turns through a clip, evened out with those before and after
function soften(joints, clip, j) {
  const count = joints.length * 9, at = f => ((f + clip.frames) % clip.frames) * count + j * 9 + 3;
  const turns = Array.from({ length: clip.frames }, (_, f) => pose.rotation(clip.values[at(f)], clip.values[at(f) + 1], clip.values[at(f) + 2]));
  turns.forEach((turn, f) => {
    const before = turns[(f + clip.frames - 1) % clip.frames], after = turns[(f + 1) % clip.frames], o = at(f), p = at(f - 1);
    eulerOf(turnOf(turn.map((v, k) => 2 * v + before[k] + after[k])), f ? [clip.values[p], clip.values[p + 1], clip.values[p + 2]] : [clip.values[o], clip.values[o + 1], clip.values[o + 2]]).forEach((v, k) => { clip.values[o + k] = v; });
  });
}

// A motion's clip on the model, with nothing snapping from one frame to the next that doesn't in the motion's: a leg
// that can't be bent to where its foot goes turns as its bones do, and what still snaps is evened out
function movedClip(...given) {
  const [model, , motion, clip, match] = given, { joints } = model, seen = j => match.moves[j] > 0;
  const limit = Math.max(1, 1.5 * Math.max(...sharpest(motion.joints, clip)));
  let out = moveClip(...given), most = sharpest(joints, out);
  const loose = new Set(out.legs.filter(leg => [...leg.line, leg.end].some(j => seen(j) && most[j] > limit)).map(leg => leg.end));
  if (loose.size) {
    const again = moveClip(...given, loose), then = sharpest(joints, again);
    if (Math.max(...then.map((v, j) => (seen(j) ? v : 0))) < Math.max(...most.map((v, j) => (seen(j) ? v : 0)))) { out = again; most = then; }
  }
  for (let pass = 0; pass < 8; pass++) {
    // (from the top: a joint's turn carries what's on it)
    const sharp = joints.map((_, j) => j).filter(j => j && seen(j) && most[j] > limit);
    if (!sharp.length) break;
    const first = sharp.filter(j => !sharp.includes(joints[j].parent));
    for (const j of first) { soften(joints, out, j); soften(joints, out, j); }
    most = sharpest(joints, out);
  }
  return out;
}

function moveClip(model, base, motion, clip, match, over, baseWorld, feetAt, stands, hipsAt, turned = true, loose = new Set()) {
  const { joints } = model, count = joints.length, moves = boneMoves(motion, clip), { map, moves: weights } = match;
  const values = new Float32Array(clip.frames * count * 9), still = b => spare(motion.joints[b].name);
  const baseTurn = baseWorld.map(m => turnOf(m)), baseAt = baseWorld.map(place), asIs = moves.stand.map(place), standAt = asIs.map(over.place);
  const goes = j => j > 0 && map[j] >= 0 && !still(map[j]);
  const carries = joints.map(({ parent }, j) => goes(j) && !goes(parent));
  const legs = legsOf(model, baseWorld, weights, motion, moves, over, standAt, feetAt, stands), anchors = anchorsOf(joints, map, weights, baseAt, motion.joints, standAt, legs);
  const pointOf = (j, boneAt) => { const { b, c, t } = anchors[j], p = boneAt[b]; return c < 0 ? p : add(p, times(sub(boneAt[c], p), t)); };
  const apartFrom = (a, b) => anchors[a].b !== anchors[b].b || Math.abs(anchors[a].t - anchors[b].t) > 0.05;
  // the joint most of it is on: the others that carry some of it keep their place on it
  const body = carries.reduce((most, yes, j) => (yes && (most < 0 || weights[j] > weights[most]) ? j : most), -1);
  const squashes = joints.map(({ parent }, j) => goes(j) && (parent < 0 || map[parent] !== map[j])), nexts = joints.map(() => -1);
  // how each joint is turned first, to point as its bone does: along the limb, at the next joint with another bone
  // (`turned`: all of them, else only a tail or a neck, which are long)
  const align = joints.map(() => null), limb = j => /Tail|Neck/.test(motion.joints[map[j]].name);
  for (let j = 1; j < count; j++) {
    if (!goes(j) || (!turned && !limb(j))) continue;
    if (joints[j].parent > 0 && !apartFrom(joints[j].parent, j) && align[joints[j].parent]) { align[j] = align[joints[j].parent]; continue; }
    // (of several, the one the body goes on along; a limb on the body doesn't say how it is turned)
    const others = [];
    const look = k => joints.forEach(({ parent }, c) => { if (parent !== k) return; if (!apartFrom(c, j)) look(c); else if (goes(c) && weights[c]) others.push(c); });
    look(j);
    others.sort((a, b) => weights[b] - weights[a]);
    const next = others.length === 1 || (others.length && weights[others[0]] > 4 * weights[others[1]]) ? others[0] : others.find(c => /^(Spine|Neck|Chest|Head|Tail)/.test(motion.joints[map[c]].name)) ?? -1;
    const up = joints[j].parent > 0 ? align[joints[j].parent] : null;
    if (next >= 0) {
      const mine = sub(baseAt[next], baseAt[j]), its = sub(pointOf(next, standAt), pointOf(j, standAt));
      if (length(mine) > 0.06 * over.size && length(its) > 0.06 * over.size) {
        const turn = turnBetween(mine, its), angle = Math.acos(Math.max(-1, Math.min(1, (turn[0] + turn[4] + turn[8] - 1) / 2)));
        // (not for a little thing on a big one, nor far for what carries the body)
        if (angle < (carries[j] ? 0.5 : 2.4) && weights[next] > 0.2 * weights[j]) { align[j] = turn; nexts[j] = next; continue; }
      }
    }
    align[j] = up;
  }
  // a leg is bent from how it stands on the body, its knee the way it bends there; a foot turns as its bone does
  for (const leg of legs) {
    const on = k => k === leg.end || ancestors(joints, k).includes(leg.end);
    joints.forEach((_, j) => { if (on(j)) { align[j] = null; nexts[j] = -1; } });
    leg.line = [];
    for (let k = joints[leg.end].parent; k >= 0; k = joints[k].parent) { leg.line.push(k); if (k === leg.hip) break; }
    const parent = joints[leg.hip].parent, frame = parent >= 0 ? transpose3(baseTurn[parent]) : pose.IDENTITY3;
    if (leg.knee < 0) continue;
    const bends = (hip, knee, foot) => { const line = pose.unit(sub(foot, hip)), out = sub(knee, hip); return sub(out, times(line, pose.dot(out, line))); };
    let knee = bends(baseAt[leg.hip], baseAt[leg.knee], baseAt[leg.end]);
    if (length(knee) < 0.04 * over.size) {
      // (straight: as the motion's leg bends)
      const its = bends(standAt[leg.thigh], standAt[motion.joints[leg.bone].parent] || standAt[leg.thigh], standAt[leg.bone]);
      knee = length(its) > 0.02 * over.size ? its : [0, 0, /Hand|Arm|Finger/.test(leg.name) ? -1 : 1];
    }
    leg.pole = pose.apply3(frame, pose.unit(knee));
  }
  // its hips are as high over its feet as it stands, and go up and down from there as the motion's do
  const stood = legs.length ? worlds(motion.joints, Float32Array.from(motion.joints.flatMap(bone => bone.stand))).map(place) : null, hipOf = list => list.reduce((sum, v) => sum + v, 0) / list.length;
  const standing = legs.length ? hipOf(legs.map(leg => (hipsAt ? Math.max(0.5 * leg.reach, Math.min(0.97 * leg.reach, hipsAt[leg.hip][1] - hipsAt[leg.end][1])) : 0.86 * leg.reach))) : 0;
  const raised = legs.length ? hipOf(legs.map(leg => stood[leg.thigh][1])) : 0, floor = legs.length ? hipOf(legs.map(leg => leg.floor)) : 0;
  for (let f = 0; f < clip.frames; f++) {
    const at = f * count * 9, { turn, world: boneWorld } = moves.frames[f], world = new Array(count), scales = new Array(count), boneAt = boneWorld.map(place);
    values.set(base, at);
    for (let j = 0; j < count; j++) {
      const o = at + j * 9, { parent } = joints[j], b = map[j];
      if (goes(j)) {
        const up = parent >= 0 ? turnOf(world[parent]) : pose.IDENTITY3, along = anchors[j].b;
        let first = align[j] ? mul3(turn[along], align[j]) : turn[along];
        // (and on, to point where the bones between it and the next joint's go)
        if (nexts[j] >= 0) first = mul3(turnBetween(pose.apply3(first, sub(baseAt[nexts[j]], baseAt[j])), sub(pointOf(nexts[j], boneAt), pointOf(j, boneAt))), first);
        const want = mul3(first, baseTurn[j]);
        const near = f ? [0, 1, 2].map(k => values[o - count * 9 + 3 + k]) : [base[j * 9 + 3], base[j * 9 + 4], base[j * 9 + 5]];
        eulerOf(mul3(transpose3(up), want), near).forEach((v, k) => { values[o + 3 + k] = v; });
        if (squashes[j]) moves.squash(f, b).forEach((s, k) => { values[o + k] = base[j * 9 + k] * s; });
        if (carries[j]) {
          // where its bone is now, and from there as far as it stands from where its bone does
          const now = over.put(boneAt[map[body]]);
          const whole = add(now, pose.apply3(turn[map[body]], sub(baseAt[body], standAt[map[body]])));
          // (the others' places on it: as it's turned, when it comes before them)
          const to = j === body ? whole : add(whole, pose.apply3(world[body] ? mul3(turnOf(world[body]), transpose3(baseTurn[body])) : align[body] ? mul3(turn[map[body]], align[body]) : turn[map[body]], sub(baseAt[j], baseAt[body])));
          // (and as far from it as its own bone goes from the body's: feet that are on the model's root, and not its legs)
          if (j !== body) {
            const still = add(boneAt[map[body]], pose.apply3(turn[map[body]], sub(asIs[b], asIs[map[body]])));
            sub(boneAt[b], still).forEach((v, k) => { to[k] += v * over.scale; });
          }
          const back = parent >= 0 ? invert(world[parent]) : null, mine = parent >= 0 ? back && apply(back, to) : to;
          if (mine) mine.forEach((v, k) => { values[o + 6 + k] = v; });
        }
      }
      pose.step(joints, values, at, world, scales, j);
    }
    if (legs.length) {
      const posed = new pose.Pose(joints, values, at), mean = middle(legs.map(leg => leg.size));
      const want = floor + standing + (hipOf(legs.map(leg => boneAt[leg.thigh][1])) - raised) * over.scale * mean, by = want - hipOf(legs.map(leg => posed.place(leg.hip)[1]));
      joints.forEach((_, j) => { if (carries[j]) posed.put(j, add(posed.place(j), [0, by, 0])); });
      for (const leg of legs) {
        if (loose.has(leg.end)) continue;
        const hipAt = posed.place(leg.hip), its = over.put(boneAt[leg.bone]), from = over.put(boneAt[leg.thigh]);
        const to = add(hipAt, times(sub(its, from), leg.size));
        to[1] = leg.floor + (boneAt[leg.bone][1] - leg.low) * over.scale * leg.size;
        const turned = turnOf(posed.world[leg.end]);
        to[1] = Math.min(to[1], hipAt[1] - 0.35 * leg.reach);   // (never up past the hip)
        for (const k of leg.line) for (let c = 3; c < 6; c++) values[at + k * 9 + c] = base[k * 9 + c];
        posed.refresh();
        const parent = joints[leg.hip].parent;
        if (leg.knee >= 0) posed.bend(leg.hip, leg.knee, leg.end, to, pose.apply3(parent >= 0 ? turnOf(posed.world[parent]) : pose.IDENTITY3, leg.pole));
        else posed.turn(leg.hip, turnBetween(sub(posed.place(leg.end), hipAt), sub(to, hipAt)));
        posed.setTurn(leg.end, turned);
      }
    }
  }
  settle(model, values, clip, motion, moves, over, carries);
  return { frames: clip.frames, values, legs };
}

// A clip's lowest point put as far off the ground as the motion's is, made the model's size
function settle(model, values, clip, motion, moves, over, carries) {
  const { joints } = model, count = joints.length, bones = motion.joints.length;
  const low = world => boundsOf(vertices(model, world, 700)).low[1];
  const bound = new Map(), inStand = moves.stand.map(m => invert(m));
  motion.cloud.forEach(({ joint, at }) => { if (inStand[joint]) bound.set(bound.size, { joint, at: apply(inStand[joint], at) }); });
  let mine = Infinity, its = Infinity, top = -Infinity;
  const every = Math.max(1, Math.floor(clip.frames / 12));
  for (let f = 0; f < clip.frames; f += every) {
    const here = low(worlds(joints, values, f * count * 9));
    mine = Math.min(mine, here);
    top = Math.max(top, here);
    for (const { joint, at } of bound.values()) its = Math.min(its, apply(moves.frames[f].world[joint], at)[1]);
  }
  // (no further off the ground than it's some of its own size; nor does it hop higher)
  const shift = Math.min(0.16 * over.size, its * over.scale + liftOf(motion, clip, over.scale)) - mine, hops = top - mine, most = 0.4 * over.size, less = hops > most ? most / hops : 1;
  if (Math.abs(shift) < 1e-3 && less === 1) return;
  for (let f = 0; f < clip.frames; f++) {
    const at = f * count * 9, world = worlds(joints, values, at), by = shift - (less < 1 ? Math.max(0, low(world) - mine) * (1 - less) : 0);
    for (let j = 1; j < count; j++) {
      if (!carries[j]) continue;
      const { parent } = joints[j], back = parent >= 0 ? invert(world[parent]) : null, to = add(place(world[j]), [0, by, 0]), moved = parent >= 0 ? back && apply(back, to) : to;
      if (moved) moved.forEach((v, k) => { values[at + j * 9 + 6 + k] = v; });
    }
  }
}

// --- the 3DS games' motion on the model as it stands ---------------------------------------------------------------------

const meanTurn = turns => turnOf(turns[0].map((_, k) => turns.reduce((sum, turn) => sum + turn[k], 0)));
const angleOf = turn => Math.acos(Math.max(-1, Math.min(1, (turn[0] + turn[4] + turn[8] - 1) / 2)));
const atMost = (turn, limit) => { const angle = angleOf(turn); return angle > limit ? pose.partTurn(turn, limit / angle) : turn; };

// The legs a model stands on (own-walk.js legsOf, in pairs), each with the foot of the motion's whose way it goes: the
// same side's of the same pair, from the hindmost forward, or the nearest pair's when the motion's has fewer
function stanceLegs(joints, stands, feet, baseAt, standAt, over) {
  const pairs = [], legs = [], its = { L: [], R: [] };
  for (let i = 0; i + 1 < stands.length; i += 2) pairs.push([stands[i], stands[i + 1]]);
  for (const foot of feet) its[foot.name[0]]?.push(foot);
  const z = leg => leg.place[2];
  pairs.sort((a, b) => z(a[0]) + z(a[1]) - z(b[0]) - z(b[1]));
  // (by where each stands: the hind ones first)
  for (const side of ['L', 'R']) its[side].sort((a, b) => standAt[a.bone][2] - standAt[b.bone][2]);
  const many = Math.min(its.L.length, its.R.length);
  if (!many || !pairs.length) return [];
  // what's more of the model's stays as it is (arms it leans on)
  const first = pairs.length > many && many === 1 ? pairs.slice(0, 1) : pairs;
  first.forEach((pair, i) => pair.forEach(leg => {
    const foot = its[leg.side > 0 ? 'L' : 'R'][Math.min(i, many - 1)];
    // (the foot, where it's the toes that were found)
    for (let up = joints[leg.foot].parent; leg.hip !== leg.foot && up !== leg.hip && up >= 0 && baseAt[up][1] < baseAt[leg.foot][1] + 0.1 * over.size && baseAt[up][1] < 0.16 * over.size; up = joints[up].parent) {
      const between = ancestors(joints, up).slice(0, ancestors(joints, up).indexOf(leg.hip));
      if (!between.length) break;
      const across = pose.unit(sub(baseAt[up], baseAt[leg.hip])), off = k => length(pose.cross(sub(baseAt[k], baseAt[leg.hip]), across));
      leg = { ...leg, foot: up, knee: between.reduce((best, k) => (off(k) > off(best) ? k : best), between[0]) };
    }
    const chain = [leg.hip, leg.knee, leg.foot].filter(k => k >= 0);
    const long = chain.slice(1).reduce((sum, k, n) => sum + length(sub(baseAt[k], baseAt[chain[n]])), 0);
    // (feet that are both right on the body: each moves by itself)
    const alone = pair[0].hip === pair[1].hip;
    legs.push({ ...foot, hip: alone ? leg.foot : leg.hip, knee: alone ? -1 : leg.knee, end: leg.foot, side: leg.side, size: 1, long: alone ? 0 : long });
  }));
  return legs;
}

// The limbs of a model by the bones its joints go with (matchJoints): for each of the motion's feet, in pairs as
// own-walk.js legsOf has them, those that come down to the ground as it stands
function limbsByBone(model, at, weights, map, feet, bones, over, cloud) {
  const { joints } = model, kin = (a, b) => ancestors(bones, a).includes(b) || ancestors(bones, b).includes(a) || a === b, found = { L: [], R: [] };
  const low = boundsOf(cloud).low[1], below = end => cloud.reduce((least, p) => { for (let k = p.joint; k >= 0; k = joints[k].parent) if (k === end) return Math.min(least, p.at[1]); return least; }, Infinity);
  for (const foot of feet) {
    const side = foot.name[0], its = name => name[0] === side && /^[LR][A-Z]/.test(name), hand = /Hand|Arm|Finger/.test(foot.name);
    const onIt = j => map[j] >= 0 && its(bones[map[j]].name) && kin(map[j], foot.bone), ends = joints.map((_, j) => j).filter(j => j > 0 && weights[j] && onIt(j) && /Foot|Toe|Hand|Finger/.test(bones[map[j]].name));
    const end = ends.find(j => !ancestors(joints, j).some(k => ends.includes(k)));
    if (end === undefined) continue;
    const chain = [end];
    while (joints[chain[0]].parent > 0 && onIt(joints[chain[0]].parent) && (hand ? !/Shoulder/.test(bones[map[joints[chain[0]].parent]].name) || chain.length < 3 : true)) chain.unshift(joints[chain[0]].parent);
    const line = chain.filter((k, i) => i === chain.length - 1 || length(sub(at[chain[i + 1]], at[k])) > 0.012 * over.size), hip = line[0], between = line.slice(1, -1);
    const across = sub(at[end], at[hip]), off = k => length(pose.cross(sub(at[k], at[hip]), pose.unit(across)));
    if (below(end) > low + 0.2 * over.size) continue;
    found[side].push({ hip, knee: between.length ? between.reduce((best, k) => (off(k) > off(best) ? k : best), between[0]) : -1, foot: end, side: side === 'L' ? 1 : -1, place: at[end], name: foot.name.slice(1) });
  }
  const legs = [];
  for (const left of found.L) {
    const right = found.R.find(({ name }) => name === left.name) || found.R.find(({ name }) => /Hand|Arm|Finger/.test(name) === /Hand|Arm|Finger/.test(left.name));
    if (right && left.foot !== right.foot && !legs.some(leg => leg === right || leg.foot === left.foot || leg.foot === right.foot)) legs.push(left, right);
  }
  return legs;
}

// How fast the feet of a clip go back along the ground: how far forward it goes each frame
function roundSpeed(legs) {
  const speeds = legs.flatMap(({ round, lift }) => round.map((p, f) => { const q = round[(f + 1) % round.length]; return Math.max(p[1], q[1]) < 0.3 * lift ? p[2] - q[2] : 0; })).filter(v => v > 0);
  return speeds.length >= 2 ? middle(speeds) : 0;
}

// A motion's clip on a model that stands in its idle as it would to walk: it keeps how it stands, and does only what
// the motion's Pokémon does about the middle of its step. Each joint turns as its bone does from there, the body goes up
// and down and from side to side as its does, and each foot goes round as its does about where the model's own is, on
// the ground when that is. `about`: the moves whose middle that is (the walk's, for the run too, which leans into it).
function stanceClip(model, base, motion, clip, match, over, stands, feet, about, calm = null, pre = null) {
  const { joints } = model, count = joints.length, { map, moves: weights } = match;
  let moves, world, baseTurn, baseAt, standAt, goes, carries, body, legs, onLeg, turns, bodyBone, from, scale, cloud, ground, back;
  if (pre) {
    ({ moves, world, baseTurn, baseAt, standAt, goes, carries, body, legs, onLeg, turns, bodyBone, from, scale, cloud, ground, back } = pre);
  } else {
    moves = boneMoves(motion, clip);
    world = worlds(joints, base); baseTurn = world.map(m => turnOf(m)); baseAt = world.map(place); standAt = moves.stand.map(m => over.place(place(m)));
    goes = j => j > 0 && map[j] >= 0 && !spare(motion.joints[map[j]].name);
    carries = joints.map(({ parent }, j) => goes(j) && !goes(parent));
    body = carries.reduce((most, yes, j) => (yes && (most < 0 || weights[j] > weights[most]) ? j : most), -1);
    if (body < 0) return null;
    // (a run's feet are the walk's)
    const round = feet.map(({ bone, name }) => { const at = moves.frames.map(({ world: w }) => place(w[bone])); return { bone, name, at, low: Math.min(...at.map(p => p[1])) }; });
    legs = stanceLegs(joints, stands, round, baseAt, standAt, over);
    onLeg = new Set(legs.flatMap(({ end, hip }) => { const out = [end]; for (let k = end; k !== hip && joints[k].parent >= 0;) out.push(k = joints[k].parent); return out; }));
    const meanT = motion.joints.map((_, b) => transpose3(meanTurn(about.frames.map(({ turn }) => turn[b]))));
    turns = moves.frames.map(({ turn }) => turn.map((t, b) => mul3(t, meanT[b])));
    const meanAt = b => [0, 1, 2].map(k => about.frames.reduce((sum, { world: w }) => sum + w[b][12 + k], 0) / about.frames.length);
    bodyBone = map[body]; from = meanAt(bodyBone);
    const goesOn = (j, k) => j === k || ancestors(joints, j).includes(k);
    // how big its steps are to the motion's: by how long its legs are to them
    for (const leg of legs) {
      let top = leg.bone;
      while (motion.joints[top].parent >= 0 && motion.joints[motion.joints[top].parent].name[0] === leg.name[0] && /^[LR][A-Z]/.test(motion.joints[motion.joints[top].parent].name)) top = motion.joints[top].parent;
      const its = length(sub(standAt[top], standAt[leg.bone]));
      leg.size = leg.long > 0.05 * over.size && its > 0.02 * over.size ? Math.max(0.35, Math.min(1.2, leg.long / its)) : 0.6;
      // what's between its foot and the body, where that isn't what its foot is on, points at it
      leg.thighs = leg.long ? [] : joints.map((_, j) => j).filter(j => goes(j) && new RegExp(`^${leg.name[0]}(Thigh|Leg)`).test(motion.joints[map[j]].name) && weights[j] && !goesOn(j, leg.end) && !goesOn(leg.end, j) && !new RegExp(`^${leg.name[0]}(Thigh|Leg)`).test(motion.joints[map[joints[j].parent]]?.name || ''));
    }
    const size = legs.length ? middle(legs.map(leg => leg.size)) : 1;
    scale = over.scale * size;

    // where each foot stands: a pair's even, under it; the lower of two a battle stance has apart
    for (const leg of legs) {
      const at = baseAt[leg.end], pair = legs.filter(other => other.side !== leg.side).sort((a, b) => Math.abs(baseAt[a.end][2] - at[2]) - Math.abs(baseAt[b.end][2] - at[2]))[0];
      const other = pair ? baseAt[pair.end] : at;
      leg.stands = [leg.side * (Math.abs(at[0]) + Math.abs(other[0])) / 2, Math.min(at[1], other[1] + 0.02 * over.size), (at[2] + other[2]) / 2];
      // its way round, about the middle of where it's down
      const maxY = Math.max(...leg.at.map(q => q[1])), thresh = leg.low + 0.25 * (maxY - leg.low) + 1e-4;
      const down = leg.at.filter(p => p[1] < thresh), zs = down.map(p => p[2]), xs = leg.at.map(p => p[0]);
      const z = (Math.max(...zs) + Math.min(...zs)) / 2, x = xs.reduce((sum, v) => sum + v, 0) / xs.length;
      leg.round = leg.at.map(p => [(p[0] - x) * 0.6 * scale, (p[1] - leg.low) * scale, (p[2] - z) * scale]);
      leg.lift = Math.max(1e-3, ...leg.round.map(p => p[1]));
      const low = moves.frames.filter((_, f) => leg.at[f][1] < thresh).map(({ turn }) => turn[leg.bone]);
      leg.flat = transpose3(meanTurn(low));
    }
    // what's of each foot, and the ground: its lowest is on that when it's down
    cloud = vertices(model, world, 4000);
    const cloudLow = boundsOf(cloud).low[1];
    ground = Math.max(-0.02 * over.size, Math.min(0.03 * over.size, cloudLow));
    back = world.map(m => invert(m));
    const soleLow = cloudLow + 0.1 * over.size;
    for (const leg of legs) {
      const on = (j, top) => j === top || ancestors(joints, j).includes(top);
      leg.sole = cloud.filter(({ joint, at }) => back[joint] && (on(joint, leg.end) || (at[1] < soleLow && leg.hip !== leg.end && on(joint, leg.hip) && joint !== leg.hip))).map(({ joint, at }) => ({ joint, at: apply(back[joint], at) }));
    }
  }
  const values = new Float32Array(clip.frames * count * 9), wide = legs.length >= 2;
  const at01 = f => moves.frames[f].world[bodyBone];
  // `drop`, how far the body's let down, and `stride`, how much of its steps it takes, so that its legs reach
  let drop = 0, stride = 1;
  const place1 = f => {
    const at = f * count * 9;
    values.set(base, at);
    const w = new Array(count), scales = new Array(count), now = place(at01(f)), by = times(sub(now, from), scale);
    by[2] *= 0.5;
    if (wide) by[1] = Math.max(-0.04 * over.size, Math.min(0.3 * over.size, by[1]));
    const lead = atMost(turns[f][bodyBone], 0.6), whole = add(baseAt[body], [by[0], by[1] - drop, by[2]]);
    for (let j = 0; j < count; j++) {
      const o = at + j * 9, { parent } = joints[j];
      if (goes(j)) {
        // (an arm or an ear as far as it goes; what the body's made of a little)
        const limit = onLeg.has(j) ? 0 : calm?.has(j) ? 0.1 : j === body ? 0.6 : 1.1, turn = map[j] === bodyBone ? lead : atMost(turns[f][map[j]], limit);
        if (!onLeg.has(j)) {
          const up = parent >= 0 ? turnOf(w[parent]) : pose.IDENTITY3;
          const near = f ? [values[o - count * 9 + 3], values[o - count * 9 + 4], values[o - count * 9 + 5]] : [base[j * 9 + 3], base[j * 9 + 4], base[j * 9 + 5]];
          const eu = eulerOf(mul3(transpose3(up), mul3(turn, baseTurn[j])), near);
          values[o + 3] = eu[0]; values[o + 4] = eu[1]; values[o + 5] = eu[2];
        }
        if (carries[j]) {
          const to = add(whole, pose.apply3(lead, sub(baseAt[j], baseAt[body]))), inv = parent >= 0 ? invert(w[parent]) : null, mine = parent >= 0 ? inv && apply(inv, to) : to;
          if (mine) { values[o + 6] = mine[0]; values[o + 7] = mine[1]; values[o + 8] = mine[2]; }
        }
      }
      pose.step(joints, values, at, w, scales, j);
    }
    return w;
  };
  let placedZero = false;
  if (legs.length) {
    // (nor longer steps than its legs are)
    const long = Math.max(...legs.map(leg => leg.long)), far = Math.max(...legs.map(leg => Math.max(...leg.round.map(p => p[2])) - Math.min(...leg.round.map(p => p[2]))));
    if (long > 0.05 * over.size) stride = Math.min(1, 1.15 * long / far);
    const reach = Math.max(...legs.map(leg => leg.long));
    // (legs as straight as it stands, or near)
    const straight = Math.max(0.99, ...legs.map(leg => Math.min(0.998, length(sub(baseAt[leg.end], baseAt[leg.hip])) / (leg.long || 1)))), whole = stride;
    // Compute place1(f) ONCE with drop=0: drop only translates carriers (and their descendants) along model Y without changing rotations.
    const activeLegs = legs.filter(leg => leg.long > 0.05 * over.size);
    const hipDrops = activeLegs.map(leg => {
      for (let k = leg.hip; k >= 0; k = joints[k].parent) if (carries[k]) return true;
      return false;
    });
    const hip0 = new Float64Array(clip.frames * activeLegs.length * 3);
    for (let f = 0; f < clip.frames; f++) {
      const w = place1(f);
      for (let li = 0; li < activeLegs.length; li++) {
        const m = w[activeLegs[li].hip], idx = (f * activeLegs.length + li) * 3;
        hip0[idx] = m[12]; hip0[idx + 1] = m[13]; hip0[idx + 2] = m[14];
      }
    }
    placedZero = true;
    const spare1 = () => {
      let most = -Infinity;
      for (let f = 0; f < clip.frames; f++) {
        for (let li = 0; li < activeLegs.length; li++) {
          const leg = activeLegs[li], [rx, ry, rz] = leg.round[f], st = leg.stands, idx = (f * activeLegs.length + li) * 3;
          const dx = st[0] + rx - hip0[idx];
          const dy = st[1] + ry - (hip0[idx + 1] - (hipDrops[li] ? drop : 0));
          const dz = st[2] + rz * stride - hip0[idx + 2];
          const ratio = Math.sqrt(dx * dx + dy * dy + dz * dz) / leg.long;
          if (ratio > most) most = ratio;
        }
      }
      return most;
    };
    // (a foot comes up a little at the end of a step that's still too long)
    for (let n = 0; n < 16 && spare1() > straight && (stride > 0.75 * whole || drop < 0.11 * reach); n++) { if (drop < 0.11 * reach && (n % 2 || stride <= 0.75 * whole)) drop += 0.022 * reach; else stride *= 0.94; }
  }
  for (let f = 0; f < clip.frames; f++) {
    if (!placedZero || drop !== 0) place1(f);
    if (!legs.length) continue;
    const at = f * count * 9, posed = new pose.Pose(joints, values, at);
    for (const leg of legs) {
      const [x, y, z] = leg.round[f], to = add(leg.stands, [x, y, z * stride]), hipAt = posed.place(leg.hip);
      // (flat on the ground, near enough, while it's there)
      const up = Math.min(1, y / (0.5 * leg.lift)), foot = mul3(pose.partTurn(atMost(mul3(moves.frames[f].turn[leg.bone], leg.flat), 0.9), 0.3 + 0.7 * up), baseTurn[leg.end]);
      for (let n = 0; n < 3; n++) {
        if (leg.knee >= 0) posed.bend(leg.hip, leg.knee, leg.end, to);
        else {
          // (one with no knee, or a foot right on the body)
          if (leg.end !== leg.hip && leg.long > 0.05 * over.size) posed.turn(leg.hip, turnBetween(sub(posed.place(leg.end), hipAt), sub(to, hipAt)));
          posed.put(leg.end, to);
        }
        posed.setTurn(leg.end, foot);
        if (n === 0) for (const j of leg.thighs) posed.setTurn(j, mul3(atMost(turnBetween(sub(baseAt[leg.end], baseAt[j]), sub(to, posed.place(j))), 0.9), baseTurn[j]));
        if (!leg.sole.length) break;
        const low = leg.sole.reduce((least, { joint, at: p }) => Math.min(least, apply(posed.world[joint], p)[1]), Infinity), off = ground + y - low;
        if (Math.abs(off) < 0.004 * over.size || Math.abs(off) > 0.3 * over.size) break;
        to[1] += off;
      }
    }
  }
  // what would go into the ground that doesn't as it stands (a tail, a long arm) keeps how it's held
  if (!calm) {
    const still = new Set(), was = new Map();
    for (const { joint, at } of cloud) was.set(joint, Math.min(was.get(joint) ?? Infinity, at[1]));
    const bodyAnc = new Set(ancestors(joints, body));
    const points = cloud.filter((_, i) => i % 3 === 0 && back[cloud[i].joint]).map(({ joint, at }) => ({ joint, at: apply(back[joint], at) }));
    for (let f = 0; f < clip.frames; f += 2) {
      const w = worlds(joints, values, f * count * 9);
      for (const { joint, at } of points) {
        if (still.has(joint) || onLeg.has(joint)) continue;
        const y = apply(w[joint], at)[1];
        if (y < Math.min(ground, was.get(joint)) - 0.035 * over.size) for (let k = joint; k > 0 && k !== body && !onLeg.has(k) && !bodyAnc.has(k); k = joints[k].parent) still.add(k);
      }
    }
    if (still.size) return stanceClip(model, base, motion, clip, match, over, stands, feet, about, still,
      { moves, world, baseTurn, baseAt, standAt, goes, carries, body, legs, onLeg, turns, bodyBone, from, scale, cloud, ground, back });
  }
  return { frames: clip.frames, values, legs, stride };
}

// How far the model goes forward each frame of a clip of the motion's: how fast its feet slide back along the ground.
// 0 for one whose feet never touch it.
function speedOf(motion, clip, over, stature = 1) {
  const moves = boneMoves(motion, clip), feet = feetOf(motion, moves, over.tall), speeds = [];
  for (const foot of feet) {
    const n = foot.at.length, span = Math.max(...foot.at.map(p => p[1])) - foot.low;
    for (let f = 0; f < n; f++) {
      const here = foot.at[f], next = foot.at[(f + 1) % n];
      if (here[1] - foot.low < 0.15 * span + 1e-3 && next[1] - foot.low < 0.15 * span + 1e-3) speeds.push(here[2] - next[2]);
    }
  }
  const back = speeds.filter(v => v > 0);
  return back.length >= 2 ? middle(back) * over.scale * stature : 0;
}

// --- the poses to match them in ----------------------------------------------------------------------------------------

// Points made one size and laid over one another: their middle at 0, their lowest on the floor
function evened(cloud) {
  const { low, high } = boundsOf(cloud), size = sizeOf({ low, high }), k = 1 / Math.cbrt(size[0] * size[1] * size[2]);
  return cloud.map(({ at }) => [at[0] * k, (at[1] - low[1]) * k, (at[2] - (low[2] + high[2]) / 2) * k]);
}
// Exact mean nearest-neighbor distance between two Y-sorted flat Float64Array point clouds, with optional early exit
function fastFarFrom(a, b, limit = Infinity) {
  const na = a.length / 3, nb = b.length / 3, cap = limit * na;
  let sum = 0, j0 = 0;
  for (let i = 0; i < na; i++) {
    const i3 = i * 3, px = a[i3], py = a[i3 + 1], pz = a[i3 + 2];
    while (j0 < nb - 1 && b[j0 * 3 + 1] < py) j0++;
    let least = Infinity;
    for (let j = j0; j < nb; j++) {
      const j3 = j * 3, dy = b[j3 + 1] - py, dy2 = dy * dy;
      if (dy2 >= least) break;
      const dx = b[j3] - px, dz = b[j3 + 2] - pz, d = dx * dx + dy2 + dz * dz;
      if (d < least) least = d;
    }
    for (let j = j0 - 1; j >= 0; j--) {
      const j3 = j * 3, dy = py - b[j3 + 1], dy2 = dy * dy;
      if (dy2 >= least) break;
      const dx = b[j3] - px, dz = b[j3 + 2] - pz, d = dx * dx + dy2 + dz * dz;
      if (d < least) least = d;
    }
    sum += Math.sqrt(least);
    if (sum >= cap) return Infinity;
  }
  return sum / na;
}
function farFrom(a, b) {
  return fastFarFrom(packSorted(a), packSorted(b));
}

// The poses that look the most alike, the two most first: of the model's (its battle clips' frames, and as it was made) and the
// motion's (as it stands, as its model was made, and as it walks and runs): a Pokémon lying or sitting down in its
// battle idle is matched as it is in another. Its idle wins when it is nearly as like. `clips`: the model's, as
// {values, frames}, its idle first.
function likestPoses(model, motion, clips, bound = boundValues(model)) {
  const size = model.joints.length * 9, bones = motion.joints, width = bones.length * 9, few = motion.cloud.filter((_, i) => i % 3 === 0);
  const stand = Float32Array.from(bones.flatMap(bone => bone.stand)), standBack = worlds(bones, stand).map(m => invert(m));
  const its = [], add = (values, worse) => {
    const world = worlds(bones, values), at = list => list.map(({ joint, at: p }) => ({ joint, at: standBack[joint] ? apply(world[joint], apply(standBack[joint], p)) : p }));
    its.push({ pose: values, cloud: () => at(motion.cloud), even: packSorted(evened(at(few))), worse });
  };
  add(stand, 1);
  add(Float32Array.from(bones.flatMap(bone => bone.rest)), 1.03);
  for (const clip of [motion.walk, motion.run]) if (clip) for (const part of [0, 0.25, 0.5, 0.75]) { const f = Math.floor(part * clip.frames); add(clip.values.slice(f * width, (f + 1) * width), 1.06); }
  const found = [];
  const consider = (values, worse, from) => {
    const at = found.findIndex(other => other.from === from);
    let best = at >= 0 ? found[at] : null;
    const cloud = vertices(model, worlds(model.joints, values), 200);
    if (!cloud.length) return;
    // (one twisted to a side tells left from right worse)
    const even = packSorted(evened(cloud));
    const mirrored = new Float64Array(even.length);
    for (let i = 0; i < even.length; i += 3) { mirrored[i] = -even[i]; mirrored[i + 1] = even[i + 1]; mirrored[i + 2] = even[i + 2]; }
    const twist = fastFarFrom(even, mirrored);
    if (best && 0.2 * twist >= best.far) return;
    for (const each of its) {
      const mult = worse * each.worse;
      const maxSum = best ? 2 * (best.far - 0.2 * twist) / mult : Infinity;
      if (maxSum <= 0) continue;
      const d1 = fastFarFrom(even, each.even, maxSum);
      if (d1 >= maxSum) continue;
      const d2 = fastFarFrom(each.even, even, maxSum - d1);
      const far = (d1 + d2) / 2 * mult + 0.2 * twist;
      if (!best || far < best.far) best = { far, values, its: each, from };
    }
    // (the best of each clip's frames)
    if (best && at < 0) found.push(best);
    else if (best && best !== found[at]) found[at] = best;
  };
  clips.forEach((clip, i) => {
    for (const part of i ? [0, 0.2, 0.4, 0.6, 0.8] : [0, 0.5]) { const f = Math.floor(part * clip.frames); consider(clip.values.slice(f * size, (f + 1) * size), i ? 1.08 : 1, i); }
  });
  consider(bound, 1.03, -1);
  return found.sort((a, b) => a.far - b.far).map(({ far, values, its: each }) => ({ far, values, pose: each.pose, cloud: each.cloud() }));
}

// --- a Pokémon's walk and run --------------------------------------------------------------------------------------------

// How far up to put a clip that goes under the ground: the 3DS games lift what flies or floats themselves
const CLEAR = 1.5;
function liftOf(motion, clip, scale) {
  const bones = motion.joints, back = worlds(bones, Float32Array.from(bones.flatMap(bone => bone.stand))).map(m => invert(m)), tall = sizeOf(boundsOf(motion.stood || motion.cloud))[1];
  const points = (motion.stood || motion.cloud).map(({ joint, at }) => back[joint] && { joint, at: apply(back[joint], at) }).filter(Boolean), lows = [];
  for (let k = 0; k < 10; k++) {
    const world = worlds(bones, clip.values, Math.floor(k * clip.frames / 10) * bones.length * 9);
    lows.push(points.reduce((low, { joint, at }) => Math.min(low, apply(world[joint], at)[1]), Infinity));
  }
  // (one whose feet come down to the ground is where it should be)
  const least = Math.min(...lows), feet = feetOf(motion, boneMoves(motion, clip), tall).length;
  if (feet >= 2 && least > -0.2 * tall) return 0;
  const mean = lows.reduce((sum, v) => sum + v, 0) / lows.length;
  return least < -0.07 * tall ? CLEAR + Math.min(3, 0.1 * tall * scale) - (least + mean) / 2 * scale : 0;
}

// How much a clip pulls the model's faces out of shape: how many of their edges are far longer than as it stands
function torn(model, base, made) {
  const size = model.joints.length * 9, where = values => vertices(model, worlds(model.joints, values), Infinity, true), still = where(base), all = sizeOf(boundsOf(still));
  const whole = Math.cbrt(all[0] * all[1] * all[2]), edges = [];
  let start = 0;
  for (const shape of model.shapes) {
    for (let k = 0; k + 2 < shape.index.length; k += 3 * Math.max(1, Math.floor(shape.index.length / 600))) edges.push([start + shape.index[k], start + shape.index[k + 1]], [start + shape.index[k + 1], start + shape.index[k + 2]]);
    start += shape.drawIndex.length;
  }
  let sum = 0;
  for (const part of [0.2, 0.7]) {
    const moved = where(made.values.slice(Math.floor(part * made.frames) * size, (Math.floor(part * made.frames) + 1) * size));
    for (const [a, b] of edges) sum += Math.min(1, Math.max(0, length(sub(moved[a].at, moved[b].at)) / whole - 1.6 * length(sub(still[a].at, still[b].at)) / whole - 0.03) * 4);
  }
  return edges.length ? sum / edges.length / 2 : 0;
}

// How far a clip has parts of the model come away from the rest of it that don't as it stands: the mean over its joints
// of how much further each one's vertices are from any other's, of the model's size
function adrift(model, base, made) {
  const size = model.joints.length * 9;
  const gaps = cloud => {
    const by = new Map();
    for (let i = 0; i < cloud.length; i++) {
      const { joint, at } = cloud[i];
      let list = by.get(joint);
      if (!list) { list = []; by.set(joint, list); }
      list.push(at);
    }
    const groups = [];
    for (const [joint, pts] of by) {
      const n = pts.length, coords = new Float64Array(n * 3);
      let x0 = Infinity, y0 = Infinity, z0 = Infinity, x1 = -Infinity, y1 = -Infinity, z1 = -Infinity;
      for (let i = 0; i < n; i++) {
        const p = pts[i], x = p[0], y = p[1], z = p[2];
        coords[i * 3] = x; coords[i * 3 + 1] = y; coords[i * 3 + 2] = z;
        if (x < x0) x0 = x; if (x > x1) x1 = x;
        if (y < y0) y0 = y; if (y > y1) y1 = y;
        if (z < z0) z0 = z; if (z > z1) z1 = z;
      }
      groups.push({ joint, coords, n, x0, y0, z0, x1, y1, z1 });
    }
    const m = groups.length, least = new Float64Array(m).fill(Infinity);
    for (let i = 0; i < m; i++) {
      const gi = groups[i], ci = gi.coords, ni = gi.n;
      for (let j = i + 1; j < m; j++) {
        const gj = groups[j];
        const dxB = gi.x1 < gj.x0 ? gj.x0 - gi.x1 : gj.x1 < gi.x0 ? gi.x0 - gj.x1 : 0;
        const dyB = gi.y1 < gj.y0 ? gj.y0 - gi.y1 : gj.y1 < gi.y0 ? gi.y0 - gj.y1 : 0;
        const dzB = gi.z1 < gj.z0 ? gj.z0 - gi.z1 : gj.z1 < gi.z0 ? gi.z0 - gj.z1 : 0;
        const boxD = dxB * dxB + dyB * dyB + dzB * dzB;
        if (boxD >= least[i] && boxD >= least[j]) continue;
        const cj = gj.coords, nj = gj.n;
        let pairMin = Infinity;
        for (let a = 0; a < ni; a++) {
          const a3 = a * 3, ax = ci[a3], ay = ci[a3 + 1], az = ci[a3 + 2];
          for (let b = 0; b < nj; b++) {
            const b3 = b * 3, dx = ax - cj[b3], dy = ay - cj[b3 + 1], dz = az - cj[b3 + 2];
            const d = dx * dx + dy * dy + dz * dz;
            if (d < pairMin) pairMin = d;
          }
        }
        if (pairMin < least[i]) least[i] = pairMin;
        if (pairMin < least[j]) least[j] = pairMin;
      }
    }
    const out = new Map();
    for (let i = 0; i < m; i++) out.set(groups[i].joint, least[i] === Infinity ? 0 : Math.sqrt(least[i]));
    return out;
  };
  const baseCloud = vertices(model, worlds(model.joints, base), 900);
  const all = sizeOf(boundsOf(baseCloud)), whole = Math.cbrt(all[0] * all[1] * all[2]), still = gaps(baseCloud);
  let sum = 0;
  for (const part of [0.15, 0.6]) {
    const f = Math.floor(part * made.frames);
    for (const [joint, gap] of gaps(vertices(model, worlds(model.joints, made.values, f * size), 900))) sum += Math.min(1, Math.max(0, gap - (still.get(joint) ?? gap) - 0.04 * whole) / whole * 3);
  }
  return still.size ? sum / still.size / 2 : 0;
}

// How far the model's head is turned from where the motion's Pokémon's is, in radians: each from how it holds it as it
// stands, the model in its idle
function askew(model, motion, clip, made, base, match) {
  const head = model.joints.reduce((best, _, j) => (/^Head$/.test(motion.joints[match.map[j]]?.name || '') && (best < 0 || match.moves[j] > match.moves[best]) ? j : best), -1);
  if (head < 0) return 0;
  const bones = motion.joints, b = match.map[head], mine = transpose3(turnOf(worlds(model.joints, base)[head])), its = transpose3(turnOf(worlds(bones, Float32Array.from(bones.flatMap(bone => bone.stand)))[b]));
  let sum = 0;
  for (const part of [0.1, 0.35, 0.6, 0.85]) {
    const f = Math.floor(part * clip.frames);
    sum += turnApart(mul3(turnOf(worlds(model.joints, made.values, f * model.joints.length * 9)[head]), mine), mul3(turnOf(worlds(bones, clip.values, f * bones.length * 9)[b]), its));
  }
  return sum / 4;
}

// How unlike the model in a clip made for it is to the motion's own Pokémon in it (a few frames of it, laid over one
// another): about 0.03 of their size for one that follows it closely
function unlike(model, motion, clip, made, over) {
  const bones = motion.joints, standBack = worlds(bones, Float32Array.from(bones.flatMap(bone => bone.stand))).map(m => invert(m)), few = motion.stood.filter((_, i) => i % 2 === 0);
  const centred = list => { const mid = [0, 1, 2].map(k => list.reduce((sum, p) => sum + p[k], 0) / list.length); return list.map(p => sub(p, mid)); };
  let sum = 0;
  for (const part of [0.1, 0.35, 0.6, 0.85]) {
    const f = Math.floor(part * clip.frames), world = worlds(bones, clip.values, f * bones.length * 9);
    const its = packSorted(centred(few.map(({ joint, at }) => times(standBack[joint] ? apply(world[joint], apply(standBack[joint], at)) : at, over.scale))));
    const mine = packSorted(centred(vertices(model, worlds(model.joints, made.values, f * model.joints.length * 9), 300).map(({ at }) => at)));
    sum += (fastFarFrom(mine, its) + fastFarFrom(its, mine)) / 2;
  }
  return sum / 4 / over.size;
}

// Where a model's file (a .pkx, as Colosseum lays it out) says its head, hands, feet and tail are
function partsOf(pkx, joints) {
  const round = n => (n + 31) & ~31, at = 0x40 + round(pkx.readUInt32BE(0)) + round(pkx.readUInt32BE(4)) + 0x4c, out = [];
  for (const [k, part] of [[1, 'head'], [3, 'tail'], [6, 'hand1'], [7, 'hand2'], [12, 'foot1'], [13, 'foot2']]) {
    const joint = at + k * 4 + 4 <= pkx.length ? pkx.readInt32BE(at + k * 4) : -1;
    if (joint > 0 && joint < joints) out.push({ joint, part });
  }
  return out;
}

// A motion but for what its Pokémon has that isn't there to see as it stands, scaled away to nothing
function seen(motion) {
  if (!motion?.joints) return motion;
  const there = worlds(motion.joints, Float32Array.from(motion.joints.flatMap(bone => bone.stand))).map(m => Math.abs(m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5])) > 1e-3);
  return { ...motion, cloud: motion.cloud.filter(({ joint }) => there[joint]) };
}

// Those of `model` (hsd-model.js parseModel) from `motion` (walk-motions.js find), or null without one. `clips` are the
// model's battle clips ({values, frames}), its idle first.
function fromMotion(model, motion, clips, parts = [], { pose: which = 0, near = 0.35, turned = true, likes = null, style = 'stance', bound = null } = {}) {
  if (!motion || !motion.walk) return null;
  motion = seen(motion);
  const base = clips[0].values.slice(0, model.joints.length * 9), lead = sameSkeleton(model, motion);
  if (lead >= 0) {
    const over = { scale: 1, tall: sizeOf(boundsOf(motion.cloud))[1] };
    const made = clip => {
      if (!clip) return null;
      const out = exactClip(model, base, motion, clip, lead), count = model.joints.length, lift = liftOf(motion, clip, 1);
      // (its bones on the first one, or on the one on that: the model's own root stays)
      const tops = motion.joints.map(({ parent }, b) => (b > 0 && parent <= 0 ? b + lead : -1)).filter(j => j > 0);
      if (lift) for (let f = 0; f < out.frames; f++) for (const j of tops) out.values[(f * count + j) * 9 + 7] += lift;
      return { ...out, floats: lift > 0, speed: speedOf(motion, clip, over) };
    };
    return { exact: true, walk: made(motion.walk), run: made(motion.run), stand: made(motion.stand) };
  }
  if (/own|slither/.test(style)) return { ...ownWalk(model, clips, parts, style), hover: true };
  const baseStudy = study(model, base, parts);
  if (style === 'stance' && baseStudy.floats) {
    const wanted0 = feetOf(motion, boneMoves(motion, motion.walk), sizeOf(boundsOf(motion.cloud))[1]);
    if (!wanted0.length) return { ...ownWalk(model, clips, parts), hover: true };
  }
  bound ||= boundValues(model);
  likes ||= likestPoses(model, motion, clips, bound);
  const like = likes[Math.min(which, likes.length - 1)], posed = { ...motion, pose: like.pose, cloud: like.cloud, stood: motion.cloud };
  const world = worlds(model.joints, like.values), cloud = vertices(model, world, 1500), over = overlay(posed.cloud, cloud), match = matchJoints(model, world, cloud, posed, over, parts, near);
  // how big the model is to the motion's, by its bones: the poses may be unlike enough to make their boxes so
  const boneWorld = worlds(posed.joints, like.pose).map(place), ratios = [];
  model.joints.forEach(({ parent }, j) => {
    const a = match.map[parent], b = match.map[j];
    if (parent > 0 && match.moves[j] && a !== b && a >= 0) { const its = length(sub(boneWorld[a], boneWorld[b])), mine = length(sub(place(world[j]), place(world[parent]))); if (its > 0.04 * over.tall && mine > 0.02 * over.size) ratios.push(mine / its); }
  });
    if (ratios.length >= 3) over.scale = Math.max(over.scale * 0.75, Math.min(over.scale * 1.33, middle(ratios)));
  // (both stand over the same spot of the same ground)
  over.put = at => times(at, over.scale);
    // what goes with what it's on stays as it is in the idle: fingers, a jaw, horns
  // (and nothing squashed or stretched as it is in a move)
  const own = Float32Array.from(like.values);
  for (let j = 0; j < model.joints.length; j++) own.set(base.subarray(j * 9, j * 9 + 3), j * 9);
  const { map } = match, alone = model.joints.map(() => true);
  for (let j = model.joints.length - 1; j > 0; j--) { const p = model.joints[j].parent; if (map[j] !== map[p] && !face(posed, map[j])) alone[p] = false; if (!alone[j] && p >= 0) alone[p] = false; }
  model.joints.forEach(({ parent }, j) => { if (parent > 0 && alone[j] && (map[j] === map[parent] || face(posed, map[j]))) { own.set(base.slice(j * 9, j * 9 + 9), j * 9); match.map[j] = map[parent]; } });
  const walkMoves = boneMoves(posed, motion.walk);
  const wanted = feetOf(posed, walkMoves, over.tall);
  const walkFeet = wanted.map(({ bone, name }) => ({ bone, name }));
  const walkLift = liftOf(posed, motion.walk, over.scale);
  if (style === 'stance' && (!wanted.length || walkLift > 0) && baseStudy.floats) return { ...ownWalk(model, clips, parts), hover: true };

  // Lazy movedClip setup: only evaluated if stance/bound doesn't return or if a run clip needs movedClip fallback
  let movedSetup = null;
  const made = (clip, useWalkFeet = false) => {
    if (!clip) return null;
    if (!movedSetup) {
      const ownWorld = worlds(model.joints, own), idleAt = baseStudy.at;
      let legsFound = [], hipsAt = idleAt;
      for (const values of [base, like.values, bound]) {
        const s = values === base ? baseStudy : study(model, values, parts), found = s.floats && values !== base ? [] : standsOn(s);
        if (found.length === wanted.length) { legsFound = found; hipsAt = s.at; break; }
      }
      if (style === 'moved') hipsAt = null;
      movedSetup = { ownWorld, idleAt, stands: legsFound, hipsAt };
    }
    const src = useWalkFeet ? { ...posed, feet: walkFeet } : posed;
    const out = movedClip(model, own, src, clip, match, over, movedSetup.ownWorld, movedSetup.idleAt, movedSetup.stands, movedSetup.hipsAt, turned);
    const stature = out.legs.length ? middle(out.legs.map(leg => leg.size)) : 1;
    const lift = clip === motion.walk && !useWalkFeet ? walkLift : liftOf(src, clip, over.scale);
    return { ...out, floats: lift > 0, speed: speedOf(src, clip, over, stature) };
  };

  if (/stance|bound/.test(style) && wanted.length && !(walkLift > 0)) {
    const posedRun = { ...posed, feet: walkFeet };
    for (const values of style === 'bound' ? [bound] : [base, own, bound]) {
      const s = values === base ? baseStudy : study(model, values, parts), mine = s.floats && values === own ? [] : standsOn(s), byBone = limbsByBone(model, s.at, match.moves, match.map, walkFeet, posed.joints, over, s.cloud);
      const many = walkFeet.length, legs = mine.length === many ? mine : byBone.length === many ? byBone : mine.length < many && mine.length > byBone.length ? mine : byBone.length ? byBone : mine.length <= 8 ? mine : [];
      if (legs.length < 2) continue;
      const still = clip => { const m = stanceClip(model, values, posedRun, clip, match, over, legs, walkFeet, walkMoves); return m && { ...m, floats: false, speed: roundSpeed(m.legs) * m.stride }; };
      const stood = still(motion.walk);
      if (!stood?.legs.length || stood.speed < 0.004 * over.size / motion.walk.frames) continue;
      const runs = motion.run && feetOf(posedRun, boneMoves(posedRun, motion.run), over.tall).length ? still(motion.run) : made(motion.run, true);
      return { exact: false, stance: values === base ? 'idle' : values === own ? 'other' : 'bound', unlike: 0, torn: torn(model, values, stood), adrift: adrift(model, values, stood), map: match.map, over, walk: stood, run: runs, stand: values === base || !motion.stand ? null : stanceClip(model, values, posedRun, motion.stand, match, over, legs, walkFeet, boneMoves(posedRun, motion.stand)) };
    }
  }
  const walk = made(motion.walk, false);
  return { exact: false, far: like.far, unlike: unlike(model, posed, motion.walk, walk, over), torn: torn(model, base, walk), adrift: adrift(model, base, walk), askew: askew(model, posed, motion.walk, walk, base, match), map: match.map, over, walk, run: made(motion.run, true), stand: made(motion.stand, true) };
}
const face = (motion, b) => b >= 0 && /Jaw|Tongue|Beak|Mouth|Eye|Lip/.test(motion.joints[b].name);

const tallOf = motion => sizeOf(boundsOf(motion.cloud))[1];

module.exports = { VERSION, FRAME_RATE, fromMotion, likestPoses, seen, feetOf, tallOf, partsOf, boneMoves, sameSkeleton };
