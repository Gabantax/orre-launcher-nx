'use strict';

// The Pokémon's walks, made and kept: for the Pokémon that follows the player in the game (COLO_POKEMON_WALKS) and for
// the Pokédex's Walking and Running. Each model's is made once (pokemon-walk.js from the 3DS games' motions where the
// player's ROM gave them, else own-walk.js) and kept in a folder of the launcher's by the model's skeleton, so both
// games, a Pokémon's shiny look and every version of the game share it. walk-worker.js does the work off the main thread.
const fs = require('node:fs');
const path = require('node:path');
const { threadId } = require('node:worker_threads');
const hsd = require('./hsd-model');
const walk = require('./pokemon-walk');
const { ownWalk, study } = require('./own-walk');
const walkFile = require('./walk-file');
const snag = require('./hero-snag');
const pose = require('./walk-pose');
const { VERSION: MOTIONS_VERSION } = require('./walk-motions');
// By a model's skeleton, what makes its walk better than fromMotion's own choices (pokemon-walk.js): the pose its joints
// match the 3DS games' in, found by trying them all and seeing which follows the 3DS games' Pokémon most closely, and
// the style, picked by looking at every Pokémon: `moved` or `bound` for one that sits or lies down in its battle idle,
// `own` or `slither` for one the 3DS games fly or stretch out in a way its model can't, `-back` for one that shows its
// back in battle (Mawile), and `-walks` for one whose run doesn't suit it
const HINTS = require('./walk-hints.json');

// Raise it whenever what's made changes (pokemon-walk.js, own-walk.js or walk-file.js): made again
const VERSION = 4;
// A walk that doesn't follow the 3DS games' Pokémon, or pulls the model out of shape, isn't that Pokémon's: a pack's
// Pokémon based on another
const UNLIKE = 0.26, TORN = 0.08, ADRIFT = 0.07, EITHER = 0.28;

// A .pkx's model and its battle clips, its idle first. With `materials`, the idle includes its material/alpha tracks
// (for the Pokédex viewer); game walk files only need joint geometry and joint tracks.
function read(pkx, { materials = false } = {}) {
  const { model, clip: readClip } = hsd.openModel(pkx, { geometryOnly: true });
  const idleDesc = model.motions.find(motion => motion.kind === 'idle') || { index: 0 };
  const others = model.motions.filter(motion => motion !== idleDesc && motion.kind !== 'faint');
  let idleClip = null, clips = null;
  const getIdle = () => (idleClip ||= readClip(idleDesc.index, { materials }));
  return { pkx, model, get idle() { return getIdle(); }, get clips() {
    return clips ||= [getIdle(), ...others.map(({ index }) => readClip(index, { materials: false }))];
  } };
}

// A clip with its model turned half round
function turnedRound(model, clip) {
  const size = model.joints.length * 9, values = Float32Array.from(clip.values);
  model.joints.forEach(({ parent }, j) => {
    if (parent !== 0) return;
    for (let f = 0; f < clip.frames; f++) {
      const o = f * size + j * 9, turn = pose.eulerOf(pose.mul3(pose.turnAbout([0, 1, 0], Math.PI), pose.rotation(values[o + 3], values[o + 4], values[o + 5])), f ? [0, 1, 2].map(k => values[o - size + 3 + k]) : null);
      turn.forEach((v, k) => { values[o + 3 + k] = v; });
      values[o + 6] = -values[o + 6];
      values[o + 8] = -values[o + 8];
    }
  });
  return { ...clip, values };
}

// A model's walk, run and way of standing ({ walk, run, stand }: { frames, values, speed, floats }, the last two perhaps
// null). `motion`: its Pokémon's (walk-motions.js find), or null.
function make(source, motion, hash) {
  const { model, pkx } = source, rig = model.joints.some(joint => joint.constraint?.limb) ? snag.rigOf(pkx) : null;
  // (a model whose limbs the game bends itself: as it bends them)
  const bent = clip => (rig ? { ...clip, ...snag.withLimbsSet(model, rig, clip, { pins: true }) } : clip);
  let bentIdle = null, bentClips = null;
  const getIdle = () => (bentIdle ||= bent(source.idle));
  const getClips = () => (bentClips ||= [getIdle(), ...source.clips.slice(1).map(bent)]);
  let made = null;
  if (motion && walk.sameSkeleton(model, motion) >= 0) made = walk.fromMotion(model, motion, [getIdle()]);
  const parts = walk.partsOf(pkx, model.joints.length);
  if (!made && motion) {
    const [which = 0, near = 0.35, turned = 1, hint = 'stance'] = HINTS[hash] || [], style = hint.replace(/-.*/, ''), back = /-back/.test(hint);
    // Skip parsing extra battle clips when ownWalk will be used directly (own/slither, or a floating model whose 3DS walk has no feet)
    const idleOnly = /own|slither/.test(style) || (style === 'stance' && !back && (() => {
      const idle0 = getIdle();
      if (!study(model, idle0.values.subarray(0, model.joints.length * 9), parts).floats) return false;
      const seenM = walk.seen(motion);
      return !walk.feetOf(seenM, walk.boneMoves(seenM, seenM.walk), walk.tallOf(seenM)).length;
    })());
    const clips = idleOnly ? [getIdle()] : getClips();
    // (one that shows its back in battle turns round)
    const faced = back ? clips.map(each => turnedRound(model, each)) : clips;
    made = walk.fromMotion(model, motion, faced, parts, { pose: which, near, turned: Boolean(turned), ...(faced !== clips && { bound: turnedRound(model, { frames: 1, values: pose.boundValues(model) }).values }), style });
    if (made && (made.unlike > UNLIKE || made.torn > TORN || made.adrift > ADRIFT || made.unlike + made.adrift > EITHER)) made = null;
    if (made && faced !== clips) made.stand ||= faced[0];
    // (one that doesn't run as the 3DS games' does walks faster)
    if (made && /-walks/.test(hint)) made.run = null;
  }
  made ||= ownWalk(model, [getIdle()], parts);
  if (made && /-walks/.test(HINTS[hash]?.[3] || '')) made.run = null;
  if (rig) {
    const all = () => true;
    for (const each of ['walk', 'run', 'stand']) if (made[each]) made[each] = { ...made[each], values: snag.withTargets(model, rig, { ...made[each], samples: made[each].frames }, all).values };
  }
  return made;
}

// --- the Pokédex's -------------------------------------------------------------------------------------------------------

// A clip of a model's walk or run as hsd-model.js parseClip gives the others, its face and flames as in its idle
function clip(pkx, motion, which) {
  const source = read(pkx, { materials: true }), made = make(source, motion, hashOf(pkx)), { idle } = source;
  const chosen = made[which] || made.walk, { frames, values } = chosen;
  const looped = (from, each) => {
    const out = new Float32Array(frames * each);
    for (let f = 0; f < frames; f++) out.set(from.subarray((f % idle.frames) * each, (f % idle.frames + 1) * each), f * each);
    return out;
  };
  return { frames, fps: walk.FRAME_RATE, values, speed: chosen.speed || 0, particleKeys: [], materials: idle.materials.map(each => ({ ...each, values: looped(each.values, 4) })),
    alphas: idle.alphas.map(each => ({ ...each, values: looped(each.values, 1) })) };
}

// --- the game's ----------------------------------------------------------------------------------------------------------

const hashOf = pkx => walkFile.hashOf(walkFile.datOf(pkx));
// Where a model's is kept: its skeleton, and what made it
const keptName = (hash, fromMotions) => `${hash}-${VERSION}${fromMotions ? `m${MOTIONS_VERSION}` : 'o'}.walk`;
const KEPT = /^([0-9a-f]{16})-(\d+)(?:m(\d+)|o)\.walk$/;

// A model's part of the game's file, made and kept in `folder` unless it's there: true when it was made.
// `find(national, form, female)`: the 3DS games' motions, or null with none.
function keep(folder, pkx, { national = 0, form = 0, female = false } = {}, find = null) {
  const hash = hashOf(pkx), file = path.join(folder, keptName(hash, Boolean(find)));
  if (fs.existsSync(file)) return false;
  const source = read(pkx), made = make(source, (find && national && find(national, form, female)) || null, hash);
  const stands = (made.stand || source.idle).values.subarray(0, source.model.joints.length * 9);
  const bounds = pose.boundsOf(pose.vertices(source.model, pose.worlds(source.model.joints, stands), 600));
  const blob = walkFile.blobOf(source.model, made, source.idle, bounds);
  // Unique temp file per worker thread so two workers hitting the same skeleton hash never collide on rename
  const part = `${file}.${process.pid}.${threadId}.part`;
  fs.writeFileSync(part, blob);
  try { fs.renameSync(part, file); }
  catch (error) {
    try { fs.rmSync(part, { force: true }); } catch { /* already gone */ }
    if (!fs.existsSync(file)) throw error;
    return false;
  }
  return true;
}

// The game's file of every walk kept in `folder`, written to `out`: those from the 3DS games' motions before the others.
// How many it has. One that's as it would be written already isn't written again.
function compile(folder, out) {
  let names = [];
  try { names = fs.readdirSync(folder); } catch { /* none made yet */ }
  const chosen = new Map();
  for (const name of names.sort()) {
    const found = KEPT.exec(name);
    if (!found || Number(found[2]) !== VERSION || (found[3] && Number(found[3]) !== MOTIONS_VERSION)) continue;
    if (found[3] || !chosen.has(found[1])) chosen.set(found[1], name);
  }
  if (!chosen.size) return 0;
  const list = [...chosen.values()].join('\n'), listed = `${out}.list`;
  try { if (fs.existsSync(out) && fs.readFileSync(listed, 'utf8') === list) return chosen.size; } catch { /* written now */ }
  const bytes = walkFile.fileOf(new Map([...chosen].map(([hash, name]) => [hash, fs.readFileSync(path.join(folder, name))])));
  fs.writeFileSync(`${out}.part`, bytes);
  // (Windows won't have it replaced while the game is reading it: it's as it was until the next time)
  try { fs.renameSync(`${out}.part`, out); } catch { return chosen.size; }
  fs.writeFileSync(listed, list);
  return chosen.size;
}

// Those an older version made, gone from the folder
function tidy(folder) {
  let names = [];
  try { names = fs.readdirSync(folder); } catch { return; }
  for (const name of names) {
    const found = KEPT.exec(name);
    if (found && Number(found[2]) === VERSION && (!found[3] || Number(found[3]) === MOTIONS_VERSION)) continue;
    if (found || /\.walk(?:\.\d+\.\d+)?\.part$/.test(name)) { try { fs.rmSync(path.join(folder, name), { force: true }); } catch { /* in use */ } }
  }
}

module.exports = { VERSION, read, make, clip, hashOf, keep, compile, tidy, keptName };
