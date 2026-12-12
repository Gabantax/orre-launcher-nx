'use strict';

// An imported character (model-import.js) as the game plays it: Colosseum's story played as the character, in Wes's
// place. The game reads two files of the character's in place of Wes's (host/player.c, COLO_HERO_MODEL):
//   - field.dat, his field model (ken_b1, field_common.fsys 0xF70400): the character's model with each of Wes's field
//     clips at its clip index (1 standing, 2 walking, 3 running, and the rest the story plays on him);
//   - battle.pkx, his battle model (pkx_ken_a1.fsys): the character's model with each of Wes's battle clips at its
//     index, then Wes's battle motion slots, each joint they name (where a thrown ball is held, where effects play)
//     made the character's joint nearest it.
// Each clip is moved onto the character's skeleton as the Customize page shows it (hero-look.js fromWes): Wes's model
// and the character's at rest as the game draws them, Wes's bent limbs set where the game puts them, the joints matched
// limb by limb (hero-retarget.js). The joints that move in any clip are keyed in every clip, as the game blends clips.
// The player can pick the character's own animations to stand, walk and run with instead (imported-moves.js): those
// take the clip numbers the game plays the motions at, their travel taken out and walking and running timed as the game's
// own (which sets how fast the character moves). XD's files are at the end (buildXdModels).
//
// The game holds every mesh and envelope of its models as objects in a small heap, and an imported model has many more
// than the game's own (a Mixamo rig's fingers and extra bones make envelopes of their own): a character's full model ran
// it out on the way into the field. So each file's model is made again from the .glb (`remake`, model-import.js convert)
// with the joints Wes's moves don't turn (those on no limb they're matched by: fingers, coat tails) weighted to the joint
// above them, which moves them just as they'd move anyway.
// Its weights are fifths of at most two joints a vertex (Customize shows tenths of three), which brings a 10,000-triangle
// Mixamo model from 468 meshes to 66 (Wes's battle model has 16).
const GAME_WEIGHTS = { steps: 5, joints: 2 };

const hsd = require('./hsd-model');
const retarget = require('./hero-retarget');
const field = require('./hero-field');
const snag = require('./hero-snag');
const moves = require('./imported-moves');

// The files' version: made again when it changes (raise it whenever what these make changes)
const VERSION = 8;
const PKX_HEADER = 0x40;
const WES_FIELD = { file: 'field_common.fsys', entry: 0x00f70400 };
const WES_BATTLE = { file: 'pkx_ken_a1.fsys' };
// Colosseum's pkx: a 0x40-byte header (the model's size at 0, its particles' at 4, the slots' count at 8, load mode 5 at
// 0x10, the eyes' sleep, wake and blink clips at 0x18, 0x1C and 0x20), the model, the particles, the slots (0xD0 each:
// the joints the battle's effects attach to at 0x4C, 16 of them, -1 for none), then the shiny filter.
const SLOT = 0xd0, SLOT_JOINTS = 0x4c, JOINTS = 16, EYE_CLIPS = [0x18, 0x1c, 0x20];
const align32 = n => (n + 31) & ~31;

const datOfPkx = pkx => pkx.subarray(PKX_HEADER, PKX_HEADER + pkx.readUInt32BE(0));

// A model at rest as the game draws it: its bent limbs (and Wes's pinned pelvis) where the game puts them
function asDrawn(model) {
  const rest = Float32Array.from(model.joints.flatMap(joint => [...joint.scale, ...joint.rotation, ...joint.translation]));
  const { values } = snag.withLimbsSet(model, snag.rigOfModel(model), { frames: 1, values: rest }, { pins: true });
  return { ...model, joints: model.joints.map((joint, j) => ({ ...joint, scale: Array.from(values.subarray(j * 9, j * 9 + 3)),
    rotation: Array.from(values.subarray(j * 9 + 3, j * 9 + 6)), translation: Array.from(values.subarray(j * 9 + 6, j * 9 + 9)) })) };
}

// The character's own animation at a slot of the game's hero's: its values with the joints the model has folded held at
// rest (`folded`, by joint), turned as little as can be from frame to frame
function ownSlot(prepared, slot, rest, folded) {
  if (!slot) return null;
  const values = moves.heldAtRest(Float32Array.from(prepared.values), prepared.frames, rest, folded);
  field.steadyTurns(values, prepared.frames, rest);
  // (timed as the slot's clip, walking and running end where it does: the game paces them by it)
  return { samples: prepared.frames, values, end: prepared.frames === Math.ceil(slot.end) + 1 ? slot.end : prepared.frames - 1, flags: slot.flags };
}

// Every clip of Wes's model (`wesDat`, a bare .dat) moved onto the character's, at its own index: { clips (each
// { samples, values, end, flags } or null for an empty slot), keyed, tolerances, match, hero, wes }. `own`: the
// character's own animations to play instead at some (imported-moves.js fieldClips), and the joints the model has folded.
function movedClips(wesDat, heroPkx, { own = new Map(), folded = [] } = {}) {
  const slots = field.clipSlots(wesDat), wesPkx = field.asPkx(wesDat), longer = field.longerClips(wesDat, slots);
  const wes = hsd.parseModel(wesPkx), hero = hsd.parseModel(heroPkx), rig = snag.rigOfModel(wes);
  const source = asDrawn(wes), target = asDrawn(hero), match = retarget.matchJoints(source, target);
  const rest = Float32Array.from(field.restValues(hero));
  const clips = slots.map((slot, index) => {
    if (own.has(index)) return ownSlot(own.get(index), slot, rest, folded);
    if (!slot) return null;
    // frames 0 to the clip's end, the frame a looping clip comes back to included (hero-field.js longerClips)
    const his = hsd.parseClip(longer, index), clip = snag.withLimbsSet(wes, rig, { ...his, frames: his.frames }, { pins: true });
    const moved = retarget.retarget(source, clip, target, match);
    field.steadyTurns(moved.values, moved.frames, rest);
    return { samples: moved.frames, values: moved.values, end: slot.end, flags: slot.flags };
  });
  const keyed = field.movedChannels(clips.filter(Boolean), rest);
  // never the root joint or the mesh owner (the game places the model by them)
  keyed[0].clear();
  if (keyed[1]) keyed[1].clear();
  let lo = Infinity, hi = -Infinity;
  for (const m of retarget.skeletonOf(target).world) { lo = Math.min(lo, m[13]); hi = Math.max(hi, m[13]); }
  const tolerances = [1e-4, Math.PI / 3600, Math.max(hi - lo, 1) * 1e-4];
  return { clips, keyed, tolerances, match, hero, wes };
}

// The joints of the character's skeleton (model-import.js's numbering: the model's joints after its root and mesh owner)
// that the game's hero's model (`sourcePkx`) moves none of: their indices, for convert's `still`. `own`: the character's
// own animations the file plays too (imported-moves.js fieldClips), whose joints between turned ones stay turning.
function stillAgainst(sourcePkx, heroPkx, own = new Map()) {
  const source = hsd.parseModel(sourcePkx), hero = hsd.parseModel(heroPkx);
  const { map } = retarget.matchJoints(asDrawn(source), asDrawn(hero)), still = new Set();
  const turning = own.size ? moves.unfolded(hero, map, moves.movedJoints(hero, [...own.values()])) : new Set();
  for (let j = 2; j < hero.joints.length; j++) if (map[j] < 0 && !turning.has(j)) still.add(j - 2);
  return still;
}
const stillJoints = (wesDat, heroPkx, own) => stillAgainst(field.asPkx(wesDat), heroPkx, own);

// The character's model for a file of the game's hero's: made again by `remake(still)` with the joints that hero's
// model moves none of weighted to the ones above them, when it can be. { model, folded (by joint) }
function modelFor(sourcePkx, heroPkx, remake, own = new Map()) {
  if (!remake) return { model: heroPkx, folded: [] };
  const still = stillAgainst(sourcePkx, heroPkx, own), model = remake(still);
  if (own.size && hsd.parseModel(model).joints.length !== hsd.parseModel(heroPkx).joints.length) throw new Error('The character\'s model changed as it was made again.');
  return { model, folded: [...still].map(j => j + 2) };
}

// The character's own animations picked for `game`'s field (`roles`, imported-moves.js rolesOf), walking and running
// timed as the game's hero's clips at those numbers (`peopleDat`, their field model): the game moves the character by
// their lengths, so it walks and runs as fast as the hero
function ownFor(heroPkx, roles, game, peopleDat) {
  return moves.fieldClips(heroPkx, roles, game, role => moves.clipFrames(peopleDat, role.slot[game]));
}

// The field model: the character's .dat with Wes's field clips, and its own animations in place of those `roles` picks
function buildFieldModel(heroPkx, wesFieldDat, { remake = null, roles = null } = {}) {
  const wesPkx = field.asPkx(wesFieldDat), own = ownFor(heroPkx, roles, 'colosseum', wesFieldDat);
  const { model, folded } = modelFor(wesPkx, heroPkx, remake, own), { clips, keyed, tolerances } = movedClips(wesFieldDat, model, { own, folded });
  return field.fieldDat(Buffer.from(datOfPkx(model)), clips, keyed, tolerances, { plain: [], unpinned: [] }, { compact: true });
}

// Each of Wes's joints, the character's joint nearest it at rest (both made the same height): what a slot names
function jointMap(match, sourceCount, targetCount) {
  return Array.from({ length: sourceCount }, (_, s) => {
    let best = -1, bestD = Infinity;
    for (let t = 2; t < targetCount; t++) {
      const d = Math.hypot(match.sourceAt[s][0] - match.targetAt[t][0], match.sourceAt[s][1] - match.targetAt[t][1], match.sourceAt[s][2] - match.targetAt[t][2]);
      if (d < bestD) { bestD = d; best = t; }
    }
    return best;
  });
}

// The battle model: the character's .dat with Wes's battle clips, in Wes's battle file in place of his
function buildBattleModel(heroPkx, wesBattlePkx, { remake = null } = {}) {
  if (wesBattlePkx.readUInt32BE(0x10) !== 5) throw new Error('Wes\'s battle model isn\'t as expected.');
  const wesDat = Buffer.from(datOfPkx(wesBattlePkx)), { model } = modelFor(field.asPkx(wesDat), heroPkx, remake);
  const { clips, keyed, tolerances, match, hero, wes } = movedClips(wesDat, model);
  const dat = field.fieldDat(Buffer.from(datOfPkx(model)), clips, keyed, tolerances, { plain: [], unpinned: [] }, { compact: true });
  const gpt = wesBattlePkx.readUInt32BE(4), count = wesBattlePkx.readUInt32BE(8);
  const tail = wesBattlePkx.subarray(PKX_HEADER + align32(wesBattlePkx.readUInt32BE(0)) + align32(gpt));
  const head = Buffer.from(wesBattlePkx.subarray(0, PKX_HEADER));
  head.writeUInt32BE(dat.length, 0);
  head.writeUInt32BE(0, 4);   // (Wes's model has no particles of its own)
  // no eye clips: they swap Wes's face images, and the character's model has none (the game plays none then)
  for (const at of EYE_CLIPS) head.writeInt32BE(-1, at);
  const slots = Buffer.from(tail);
  const map = jointMap(match, wes.joints.length, hero.joints.length);
  for (let i = 0; i < count; i++) for (let k = 0; k < JOINTS; k++) {
    const at = i * SLOT + SLOT_JOINTS + k * 4, joint = slots.readInt32BE(at);
    if (joint >= 0) slots.writeInt32BE(joint < map.length && map[joint] >= 0 ? map[joint] : 2, at);
  }
  return Buffer.concat([head, dat, Buffer.alloc(align32(dat.length) - dat.length), slots]);
}

// --- XD -------------------------------------------------------------------------------------------------------------
// XD's story played as the character, in Michael's place, as XD plays it as Wes, Brendan, May, Red or Leaf
// (host/xd/player.c): the launcher makes the five a field model with Michael's field clips (hero-field.js) and a battle
// model with Michael's Snag Machine clips (hero-snag.js), and XD's game reads the character's in Wes's place when
// COLO_HERO_MODEL names its folder, with the numbers its people code and cameras need of its skeleton (fit.txt).
const XD_MICHAEL_FIELD = 0x16c90400;   // rinto_0000, and his other field models' clips (hero-field-worker.js MICHAEL_MORE)
const XD_MICHAEL_MORE = [0x169f0400, 0x20250400, 0x169e0400, 0x16a00400, 0x1edf0400, 0x1ee20400];
const MICHAEL_NECK_Y = 10.27;   // rinto_0000's neck joint at rest (host/xd/player.c MICHAEL_NECK_Y)
// XD's pkx header (xd-disc.js colosseumPkx, host/xd/packs.c xd_pkx): 0x84 bytes, the species from 0x18 (xdOf carries the
// sizes and counts before it), four 19-byte eye and mouth animations from 0x1C (a flag, 16 bytes of 0xFF, the clip), the
// head joint at 0x6E
const XD_HEAD = 0x84, XD_HEADER_KEPT = 0x18, XD_PARTS = 0x1c, XD_PART = 19, XD_PARTS_N = 4, XD_HEAD_JOINT = 0x6e;

// XD's files of the character: { field, battle, fit }. `discFile(name)` / `peopleEntry(id)` read XD's disc.
// `roles`: the character's own animations to stand, walk and run with (imported-moves.js rolesOf), walking and running
// timed as Michael's clips (the game's people code walks the character by their lengths, his PeopleInfo lengths scaled by
// how much longer its legs are than his: fit.txt).
function buildXdModels(heroPkx, { michaelPeople, more, wesBattleXd, snagXd, throwXd }, { remake = null, roles = null } = {}) {
  const { colosseumPkx } = require('./xd-disc');
  const michaelPkx = field.asPkx(michaelPeople);
  const own = ownFor(heroPkx, roles, 'xd', michaelPeople);
  const { model: fieldModel, folded } = modelFor(michaelPkx, heroPkx, remake, own);
  const replace = new Map([...own].map(([slot, prepared]) => [slot, { ...prepared, values: moves.heldAtRest(Float32Array.from(prepared.values), prepared.frames, field.restValues(hsd.parseModel(fieldModel)), folded) }]));
  const fieldDat = field.buildFieldModel(null, michaelPeople, { more, heroPkx: fieldModel, replace });
  const info = field.fieldInfo(null, michaelPeople, { heroPkx: fieldModel });
  const model = hsd.parseModel(fieldModel), world = field.worlds(model, field.restValues(model), 0);
  const neckY = world[info.neck][13], cameraScale = Math.min(2.4, Math.max(0.6, neckY / MICHAEL_NECK_Y));
  // the battle model: Colosseum's, with Wes's battle clips and slots (as Colosseum plays it), in XD's layout, with
  // Michael's snag clips and Poké Ball throw added as the five heroes have them
  const colosseum = buildBattleModel(heroPkx, colosseumPkx(wesBattleXd), { remake });
  // XD's header past what xdOf carries over (it carries the sizes and slots): Wes's, whose model this stands in for (the
  // kind of model, 0xC at 0x1A, which XD checks before it serves the file; the shiny filter), with no eye or mouth
  // animations (the character's model has none) and its head joint (0x6E, Wes's 33) the character's joint nearest his
  const heroXd = snag.xdOf(colosseum);
  wesBattleXd.copy(heroXd, XD_HEADER_KEPT, XD_HEADER_KEPT, XD_HEAD);
  for (let k = 0; k < XD_PARTS_N; k++) { heroXd[XD_PARTS + k * XD_PART] = 0; heroXd.fill(0xff, XD_PARTS + k * XD_PART + 2, XD_PARTS + k * XD_PART + 18); heroXd[XD_PARTS + k * XD_PART + 18] = 0; }
  const wes = hsd.parseModel(colosseumPkx(wesBattleXd)), mine = hsd.parseModel(colosseum);
  const map = jointMap(retarget.matchJoints(asDrawn(wes), asDrawn(mine)), wes.joints.length, mine.joints.length);
  const head = heroXd.readUInt16BE(XD_HEAD_JOINT);
  if (head < map.length && map[head] >= 0) heroXd.writeUInt16BE(map[head], XD_HEAD_JOINT);
  const battle = snag.buildSnagModel(heroXd, snagXd, { throwXd, cameraScale });
  const fit = `${info.neck} ${info.chest} ${info.legScale.toFixed(4)} ${neckY.toFixed(3)}\n`;
  return { field: fieldDat, battle, fit, info: { ...info, neckY, cameraScale } };
}

module.exports = { VERSION, XD_MICHAEL_FIELD, XD_MICHAEL_MORE, buildXdModels, GAME_WEIGHTS, WES_FIELD, WES_BATTLE, buildFieldModel, buildBattleModel, movedClips, jointMap, asDrawn, stillJoints };
