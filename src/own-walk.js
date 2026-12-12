'use strict';

// A walk and a run made up for a Pokémon's model, for a player without a 3DS ROM and for the Pokémon of packs, which the
// 3DS games have none for (pokemon-walk.js moves theirs where they do). It goes by the model alone: where it touches
// the ground as it stands, and the limbs it stands on.
//   - on legs: two, four or more, each foot going back along the ground at one speed and swinging forward in turn (a
//     four-legged one's as cats' and horses' do: hind left, front left, hind right, front right; a run brings the corners
//     down together), the body rising over each, the arms swinging against the legs, the head kept level;
//   - off the ground: its idle, leaning into it;
//   - on its belly: a wave down its body, for a long one; hops, for one that isn't.
// What none of that moves (ears, wings, flames) goes on as in its idle, a whole number of steps going by in it.
const pose = require('./walk-pose');
const { sub, add, length, unit, place, turnAbout, worlds, vertices, boundsOf, Pose, mul3, turnOf } = pose;

const X = [1, 0, 0], Y = [0, 1, 0], Z = [0, 0, 1], TURN = 2 * Math.PI;
const clamp = (v, low, high) => Math.max(low, Math.min(high, v));
const middle = list => [...list].sort((a, b) => a - b)[list.length >> 1];
const smooth = t => t * t * (3 - 2 * t);

// The model as it stands: its joints' places, what each moves, and what it stands on
function study(model, base, parts) {
  const { joints } = model, world = worlds(joints, base), at = world.map(place), cloud = vertices(model, world, 4000), { low, high } = boundsOf(cloud);
  const size = Math.max(...high.map((v, k) => v - low[k])), tall = high[1] - Math.max(0, low[1]), moves = joints.map(() => 0), all = joints.map(() => 0);
  for (const { joint } of cloud) { moves[joint]++; all[joint]++; }
  for (let j = joints.length - 1; j > 0; j--) if (joints[j].parent >= 0) all[joints[j].parent] += all[j];
  const up = j => { const out = []; for (let k = joints[j].parent; k >= 0; k = joints[k].parent) out.push(k); return out; };
  const find = part => { let j = parts.find(each => each.part === part)?.joint ?? -1; while (j > 0 && !all[j]) j = joints[j].parent; return j > 0 ? j : -1; };
  const most = moves.reduce((best, v, j) => (v > moves[best] ? j : best), 0), head = find('head');
  const trunk = new Set([most, ...up(most), ...(head > 0 ? up(head) : [])]);
  // the joint the whole of it is on (never the first, which the game places it by)
  let whole = -1;
  joints.forEach((_, j) => { if (j && all[j] >= 0.97 * cloud.length && (whole < 0 || up(j).length > up(whole).length)) whole = j; });
  const carriers = whole > 0 ? [whole] : joints.map(({ parent }, j) => (j && parent === 0 && all[j] ? j : -1)).filter(j => j > 0);
  return { model, joints, base, world, at, cloud, low, high, size, tall, moves, all, up, head, trunk, carriers, floats: low[1] > 0.05 * size, find };
}

// The limbs it stands on: { hip, knee (-1 none), foot, side, z }, in left and right pairs
function legsOf(s) {
  const { joints, cloud, at, trunk, up, all, size, low } = s, band = low[1] + 0.05 * size, touching = new Map();
  for (const { joint, at: p } of cloud) if (p[1] < band) touching.set(joint, [...(touching.get(joint) || []), p]);
  // each joint that touches the ground is on a limb: the joints from it up to the body. The body goes on down while
  // what's on a joint touches on both sides (the hips, off the spine).
  const body = new Set(trunk);
  for (let again = true; again;) {
    again = false;
    const tops = new Map();
    for (const [j, points] of touching) {
      const top = [j, ...up(j)].reverse().find(k => !body.has(k));
      if (top !== undefined) tops.set(top, [...(tops.get(top) || []), ...points.map(p => ({ j, p }))]);
    }
    for (const [top, points] of tops) {
      const left = points.filter(({ p }) => p[0] > 0.03 * size).length, right = points.filter(({ p }) => p[0] < -0.03 * size).length;
      if (left > 0.15 * points.length && right > 0.15 * points.length && points.some(({ j }) => j !== top)) { body.add(top); again = true; }
    }
  }
  const limbs = new Map();
  for (const [j, points] of touching) {
    const top = [j, ...up(j)].reverse().find(k => !body.has(k));
    if (top === undefined) continue;
    const limb = limbs.get(top) || { top, points: [], joints: new Set() };
    limb.points.push(...points);
    limb.joints.add(j);
    limbs.set(top, limb);
  }
  const found = [];
  for (const { top, points, joints: on } of limbs.values()) {
    const middleOf = [0, 1, 2].map(k => points.reduce((sum, p) => sum + p[k], 0) / points.length);
    // the foot: the furthest down the limb of the joints that touch, or the ankle its toes are on
    const touches = j => touching.get(j)?.length || 0, deepest = [...on].filter(j => touches(j) >= 0.12 * points.length).sort((a, b) => up(b).length - up(a).length || touches(b) - touches(a))[0] ?? [...on][0];
    let foot = deepest;
    while (joints[foot].parent > 0 && on.has(joints[foot].parent) && length(sub(at[foot], at[joints[foot].parent])) < 0.07 * size && !body.has(joints[foot].parent)) foot = joints[foot].parent;
    const chain = [foot, ...up(foot)].reverse().filter(k => !body.has(k));
    const line = chain.filter((k, i) => i === chain.length - 1 || length(sub(at[chain[i + 1]], at[k])) > 0.012 * size);
    while (line.length > 3 && at[line[1]][1] > at[line[0]][1] + 0.01 * size) line.shift();   // (from its highest on)
    const hip = line.length > 1 ? line[0] : joints[top].parent > 0 && !trunk.has(joints[top].parent) ? joints[top].parent : line[0];
    const between = line.slice(1, -1), across = sub(at[foot], at[hip]), off = k => length(pose.cross(sub(at[k], at[hip]), unit(across)));
    found.push({ hip, knee: between.length ? between.reduce((best, k) => (off(k) > off(best) ? k : best), between[0]) : -1, foot, place: middleOf, weight: all[top] });
  }
  // in pairs, one each side
  const legs = [], used = new Set(), pairs = [], links = leg => [leg.foot, ...up(leg.foot)].indexOf(leg.hip);
  for (const a of found) for (const b of found) {
    if (a.place[0] < 0.015 * size || b.place[0] > -0.015 * size) continue;
    const far = Math.abs(a.place[0] + b.place[0]) + Math.abs(a.place[2] - b.place[2]), unlike = Math.abs(a.weight - b.weight) / Math.max(a.weight, b.weight);
    if (far < 0.45 * size && unlike < 0.6) pairs.push({ a, b, cost: far / size + unlike + 0.15 * Math.abs(links(a) - links(b)) });
  }
  for (const { a, b } of pairs.sort((x, y) => x.cost - y.cost)) {
    if (used.has(a) || used.has(b)) continue;
    used.add(a).add(b);
    legs.push({ ...a, side: 1 }, { ...b, side: -1 });
  }
  // and one whose other is off the ground (a paw up, in a battle stance): the limb made just as it is
  const kids = joints.map(() => []);
  joints.forEach(({ parent }, j) => { if (parent >= 0) kids[parent].push(j); });
  const shape = j => `(${kids[j].map(shape).join('')})`, onLeg = new Set(legs.flatMap(leg => [leg.hip, leg.foot]));
  const mirrored = (from, j) => {
    const path = [j, ...up(j)], top = path.indexOf(from);
    if (top < 0) return () => -1;
    const ways = path.slice(0, top).reverse().map((k, i) => kids[i ? path[top - i] : from].indexOf(k));
    return other => ways.reduce((k, way) => (k >= 0 ? kids[k][way] ?? -1 : -1), other);
  };
  for (const a of found) {
    if (used.has(a) || Math.abs(a.place[0]) < 0.015 * size || onLeg.has(a.hip)) continue;
    const side = Math.sign(a.place[0]);
    for (const from of [a.hip, ...up(a.hip)]) {
      const { parent } = joints[from];
      if (parent < 0) break;
      const other = kids[parent].find(k => k !== from && shape(k) === shape(from) && all[k] > 0.5 * all[from] && all[k] < 2 * all[from] && at[k][0] * side < 0.02 * size);
      if (other === undefined) { if (trunk.has(parent)) break; continue; }
      const to = j => (j < 0 ? -1 : mirrored(from, j)(other)), b = { ...a, hip: to(a.hip), knee: to(a.knee), foot: to(a.foot), place: [-a.place[0], a.place[1], a.place[2]] };
      if (b.hip >= 0 && b.foot >= 0 && !onLeg.has(b.hip) && !onLeg.has(b.foot)) {
        used.add(a);
        onLeg.add(a.hip).add(a.foot).add(b.hip).add(b.foot);
        legs.push(...(side > 0 ? [{ ...a, side: 1 }, { ...b, side: -1, up: true }] : [{ ...b, side: 1, up: true }, { ...a, side: -1 }]));
      }
      break;
    }
  }
  return legs;
}

// When in a step each foot comes down, and how much of it it is down for
function footfalls(legs, run) {
  const rows = [...new Set(legs.map((_, i) => i >> 1))].sort((a, b) => legs[b * 2].place[2] - legs[a * 2].place[2]);   // pairs, the front one first
  const out = new Array(legs.length);
  rows.forEach((pair, row) => {
    const hind = rows.length === 2 && row === 1;
    const left = rows.length === 1 ? 0 : rows.length === 2 ? (run ? (hind ? 0.5 : 0) : hind ? 0 : 0.25) : (row % 2) * 0.5;
    out[pair * 2] = left;
    out[pair * 2 + 1] = (left + 0.5) % 1;
  });
  return { at: out, down: run ? 0.42 : rows.length === 1 ? 0.6 : 0.66 };
}


// A clip: `each(pose, part, f)` moves a frame's pose on from how it stands
function clipOf(s, frames, idle, still, each) {
  const size = s.joints.length * 9, values = new Float32Array(frames * size);
  for (let f = 0; f < frames; f++) {
    values.set(s.base, f * size);
    const from = Math.floor(f * idle.frames / frames) % idle.frames;
    s.joints.forEach((_, j) => { if (j && !still.has(j)) values.set(idle.values.subarray((from * s.joints.length + j) * 9, (from * s.joints.length + j) * 9 + 9), (f * s.joints.length + j) * 9); });
    each(new Pose(s.joints, values, f * size), f / frames, f);
  }
  return { frames, values };
}
function moveBody(s, p, by, turn = null) {
  const at = s.carriers.map(j => p.place(j)), middleOf = s.carriers.length ? at[0] : [0, 0, 0];
  s.carriers.forEach((j, i) => {
    if (turn) {
      p.turn(j, turn);
      p.put(j, add(add(middleOf, pose.apply3(turn, sub(at[i], middleOf))), by));
    } else p.put(j, add(at[i], by));
  });
}

function onLegs(s, idle, legs, run) {
  const { at, size, low } = s, ground = Math.max(0, low[1]);
  const high = middle(legs.map(leg => Math.max(at[leg.hip][1] - ground, 0.04 * size)));
  const reach = middle(legs.map(leg => (leg.knee >= 0 ? length(sub(at[leg.knee], at[leg.hip])) + length(sub(at[leg.foot], at[leg.knee])) : length(sub(at[leg.foot], at[leg.hip])))));
  const four = legs.length >= 4, falls = footfalls(legs, run);
  const span = clamp((run ? 1.15 : 0.75) * high, 0, 1.5 * Math.max(reach, 0.5 * high)), lift = (run ? 0.32 : 0.2) * high;
  const cycle = Math.round(clamp((run ? 13 : 21) * Math.sqrt(high / 4.6), run ? 8 : 14, run ? 24 : 40));
  const steps = Math.max(1, Math.round(clamp(idle.frames, cycle, 120) / cycle)), frames = cycle * steps;
  // arms swing, unless they're legs too
  const onLeg = new Set(legs.flatMap(leg => [leg.foot, ...s.up(leg.foot)]));
  const arms = four ? [] : ['hand1', 'hand2'].map(part => {
    const hand = s.find(part), chain = hand > 0 ? [hand, ...s.up(hand)].filter(j => !onLeg.has(j) && !s.trunk.has(j)) : [];
    return chain.length >= 2 ? { top: chain[chain.length - 1], side: Math.sign(at[hand][0]) || 1 } : null;
  }).filter(Boolean);
  const tailEnd = s.find('tail'), tail = tailEnd > 0 ? [tailEnd, ...s.up(tailEnd)].filter(j => !s.trunk.has(j) && !onLeg.has(j)).reverse() : [];
  const still = new Set([0, ...s.trunk, ...s.carriers, ...legs.flatMap(leg => [leg.hip, leg.knee, leg.foot]), ...arms.map(arm => arm.top), ...tail]);
  const neck = s.head > 0 && !s.carriers.includes(s.head) ? s.head : -1;
  const ankles = legs.map(leg => at[leg.foot]);
  const clip = clipOf(s, frames, idle, still, (p, part) => {
    const t = (part * steps) % 1, two = Math.sin(TURN * (2 * t + (run ? 0.35 : 0.2)));
    const sway = four ? 0 : Math.sin(TURN * (t + 0.2)), lean = run ? (four ? 0.03 : 0.16) : four ? 0 : 0.03;
    const dip = -0.035 * high + (run ? 0.09 : 0.03) * high * two;
    let turn = turnAbout(X, lean + (four ? 0.02 : 0.015) * two);
    turn = mul3(turnAbout(Z, -0.035 * sway), mul3(turnAbout(Y, (four ? 0.02 : 0.07) * Math.sin(TURN * t)), turn));
    const feet = legs.map(leg => p.world[leg.foot] && turnOf(p.world[leg.foot]));
    moveBody(s, p, [0.035 * high * sway, dip, 0], turn);
    if (neck > 0) p.turn(neck, mul3(turnAbout(X, -lean * 0.8 - 0.02 * two), turnAbout(Y, (four ? -0.02 : -0.07) * Math.sin(TURN * t))));
    for (const arm of arms) p.turn(arm.top, turnAbout(X, (run ? 0.6 : 0.32) * Math.sin(TURN * t) * arm.side));
    tail.forEach((j, i) => p.turn(j, turnAbout(Y, (run ? 0.16 : 0.11) / Math.sqrt(tail.length) * Math.sin(TURN * (t - 0.12 * i)))));
    legs.forEach((leg, i) => {
      const at01 = ((t - falls.at[i]) % 1 + 1) % 1;
      let z, y = 0, tip = 0;
      if (at01 < falls.down) z = span * (0.5 - at01 / falls.down);
      else {
        const q = (at01 - falls.down) / (1 - falls.down);
        z = span * (smooth(q) - 0.5);
        y = lift * Math.sin(Math.PI * Math.min(1, q * 1.05));
        tip = 0.5 * Math.sin(TURN * q) * (1 - 0.4 * q);
      }
      const to = [ankles[i][0], ankles[i][1] + y, ankles[i][2] + z];
      if (leg.knee >= 0) p.bend(leg.hip, leg.knee, leg.foot, to);
      else if (leg.hip !== leg.foot) p.turn(leg.hip, pose.turnBetween(sub(p.place(leg.foot), p.place(leg.hip)), sub(to, p.place(leg.hip))));
      else p.turn(leg.hip, turnAbout(X, -clamp(z / Math.max(high, 1e-3), -0.5, 0.5)));
      if (feet[i] && leg.foot !== leg.hip) p.setTurn(leg.foot, mul3(turnAbout(X, tip), feet[i]));
    });
  });
  return { ...clip, speed: span / (falls.down * cycle), floats: false };
}

function offGround(s, idle, run, lean = run ? 0.3 : 0.12) {
  const { joints } = s, frames = Math.max(16, Math.min(120, run ? Math.round(idle.frames * 0.7) : idle.frames));
  // where its idle has the body, about its middle: it goes round less than in a battle, and no higher
  const mean = s.carriers.map(j => [6, 7, 8].map(c => { let sum = 0; for (let f = 0; f < idle.frames; f++) sum += idle.values[(f * joints.length + j) * 9 + c]; return sum / idle.frames; }));
  const steady = { frames: idle.frames, values: Float32Array.from(idle.values) };
  s.carriers.forEach((j, i) => {
    for (let f = 0; f < idle.frames; f++) for (let k = 0; k < 3; k++) { const o = (f * joints.length + j) * 9 + 6 + k; steady.values[o] = mean[i][k] + (steady.values[o] - mean[i][k]) * (k === 1 ? 0.4 : 0.15); }
  });
  // (nor far off the ground)
  const over = s.carriers.length ? Math.max(0, s.low[1] + mean[0][1] - s.base[s.carriers[0] * 9 + 7] - 0.35 * s.size) : 0;
  const clip = clipOf(s, frames, steady, new Set([0]), (p, part) => {
    const bob = Math.sin(TURN * part * Math.max(1, Math.round(frames / 40)));
    moveBody(s, p, [0, 0.015 * s.size * bob - over, 0], turnAbout(X, lean + 0.03 * bob));
  });
  return { ...clip, speed: 0, floats: true };
}

// Along the ground on its belly: a wave from its head down to the end of it
function slither(s, idle, run) {
  const { joints, at, all } = s, frames = run ? 24 : 40;
  let end = -1;
  joints.forEach((_, j) => { if (all[j] && (end < 0 || at[j][2] < at[end][2])) end = j; });
  const down = [end, ...s.up(end)].reverse().filter(j => j > 0 && all[j]), reach = s.head > 0 ? [s.head, ...s.up(s.head)].reverse().filter(j => j > 0 && !down.includes(j)) : [];
  const still = new Set([0, ...down, ...reach]);
  const wave = (p, chain, t, way) => chain.forEach((j, i) => p.turn(j, turnAbout(Y, way * (run ? 1 : 0.7) * 0.55 / Math.sqrt(chain.length) * Math.sin(TURN * (t - i / Math.max(chain.length, 4))))));
  const clip = clipOf(s, frames, idle, still, (p, t) => {
    wave(p, down, t, 1);
    wave(p, reach, t + 0.5, 0.6);
    moveBody(s, p, [0, 0.008 * s.size * (1 + Math.sin(2 * TURN * t)), 0]);
  });
  return { ...clip, speed: 0, floats: false };
}

function hop(s, idle, run) {
  const cycle = Math.round(clamp((run ? 11 : 16) * Math.sqrt(s.tall / 5), 10, 30)), steps = Math.max(1, Math.round(clamp(idle.frames, cycle, 90) / cycle)), frames = cycle * steps;
  const clip = clipOf(s, frames, idle, new Set([0, ...s.carriers]), (p, part) => {
    const t = (part * steps) % 1, air = Math.max(0, Math.sin(Math.PI * clamp((t - 0.22) / 0.66, 0, 1))), squash = t < 0.22 ? Math.sin(Math.PI * t / 0.22) : 0;
    for (const j of s.carriers) {
      const o = p.at + j * 9, flat = 1 - 0.1 * squash + 0.05 * air, wide = 1 + 0.06 * squash - 0.025 * air;
      p.values[o] *= wide; p.values[o + 1] *= flat; p.values[o + 2] *= wide;
    }
    p.refresh();
    moveBody(s, p, [0, (run ? 0.26 : 0.18) * s.tall * air - 0.05 * s.tall * squash * 0.4, 0], turnAbout(X, 0.16 * Math.sin(TURN * clamp((t - 0.22) / 0.66, 0, 1)) * -1 + 0.06));
  });
  return { ...clip, speed: 0, floats: false };
}

// The walk and run of `model` (hsd-model.js parseModel) by itself: `clips` its battle clips, its idle first, and `parts`
// where its file says its head, hands, feet and tail are (pokemon-walk.js partsOf)
function ownWalk(model, clips, parts = [], how = null) {
  const idle = clips[0];
  let s = study(model, idle.values.slice(0, model.joints.length * 9), parts), legs = s.floats ? [] : legsOf(s);
  // (one that sits or lies down in its idle may stand on legs as it was made)
  if (!s.floats && legs.length < 2) {
    let made = study(model, pose.boundValues(model), parts);
    // (on the ground)
    const on = new Pose(model.joints, made.base);
    for (const j of made.carriers) on.put(j, sub(made.at[j], [0, made.low[1], 0]));
    made = study(model, made.base, parts);
    const stands = legsOf(made);
    if (stands.length >= 2 && stands.every(leg => leg.foot !== leg.hip)) { s = made; legs = stands; }
  }
  const long = (s.high[2] - s.low[2]) > 1.5 * s.tall;
  const way = how === 'slither' ? slither : s.floats ? offGround : legs.length >= 2 ? (a, b, run) => onLegs(a, b, legs, run) : long ? slither : hop;
  return { exact: false, own: true, legs, walk: way(s, idle, false), run: way(s, idle, true), stand: s.floats ? offGround(s, idle, false, 0) : null };
}

module.exports = { ownWalk, study, legsOf };
