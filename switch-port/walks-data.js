'use strict';
// The Pokédex's Walking and Running for the Switch (sd-extras.js makeWalks; launcher/src/host/dexwalk.c reads it). The PC
// launcher makes them with src/walks.js clip (the 3DS games' motions moved onto each model, src/pokemon-walk.js, else
// src/own-walk.js); that is far too much to port, so they are made here from the launcher's own code, once for each
// Pokémon on a disc, and the Switch only plays them.
//
// orre-launcher/<game>/walks.bin, little-endian: 'OWLK', u32 version, u32 how many Pokémon, u32 how many walks; then
// per Pokémon (by National Pokédex number) u16 number, u16 its walk's number; then per walk u32 where, u32 its size; each walk:
// u16 joints, u16 the walk's frames, u16 the run's frames (0: it runs as it walks), u16 0; then the walk's clip, then the
// run's. A clip is, for each joint's nine values (scale, turn, place) in order, f32 the lowest, f32 the step (0: the value
// never moves), and with a step one u16 a frame (the value is the lowest plus that times the step).
// Pokémon whose models are the same skeleton and walk share one walk. Nothing made here goes into the repository.
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
// (the launcher at the game's pin when it has the walks, else this checkout's src: the pin may be older than the Pokédex's walks)
const SRC = require('./lib/data-common.js').launcherSrc({ need: 'walks.js' });

const VERSION = 1;

// One clip (frames x joints x 9 floats) as the file keeps it
function clipBytes(values, frames, joints) {
  const parts = [];
  for (let k = 0; k < joints * 9; k++) {
    let low = Infinity, high = -Infinity;
    for (let f = 0; f < frames; f++) { const v = values[f * joints * 9 + k]; if (v < low) low = v; if (v > high) high = v; }
    const step = (high - low) / 65535;
    const head = Buffer.alloc(8);
    head.writeFloatLE(low, 0);
    // (a step that rounds to nothing in 32 bits is a value that doesn't move)
    head.writeFloatLE(step > 0 && Math.fround(step) > 0 ? Math.fround(step) : 0, 4);
    parts.push(head);
    if (head.readFloatLE(4) === 0) continue;
    const stepNow = head.readFloatLE(4), lowNow = head.readFloatLE(0), body = Buffer.alloc(frames * 2);
    for (let f = 0; f < frames; f++) body.writeUInt16LE(Math.max(0, Math.min(65535, Math.round((values[f * joints * 9 + k] - lowNow) / stepNow))), f * 2);
    parts.push(body);
  }
  return Buffer.concat(parts);
}

// What one walk is as the file keeps it: { walk, run } from walks.js clip, each { frames, values }, run perhaps null
function walkBytes(joints, walk, run) {
  const head = Buffer.alloc(8);
  head.writeUInt16LE(joints, 0);
  head.writeUInt16LE(walk.frames, 2);
  head.writeUInt16LE(run ? run.frames : 0, 4);
  return Buffer.concat([head, clipBytes(walk.values, walk.frames, joints), run ? clipBytes(run.values, run.frames, joints) : Buffer.alloc(0)]);
}

// The file of every Pokémon on `rom`'s disc: its Buffer, and how many Pokémon it has and had no walk made (`failed`).
// `motionsFile`: the 3DS games' motions (the launcher's usum-models/walks.bin), or null: the walks are made up then, as the PC launcher does.
function walksFile(rom, motionsFile = null, log = () => {}) {
  const pokedex = require(path.join(SRC, 'pokedex.js')).create();
  const walks = require(path.join(SRC, 'walks.js'));
  const { openMotions } = require(path.join(SRC, 'walk-motions.js'));
  const motions = motionsFile && fs.existsSync(motionsFile) ? openMotions(motionsFile) : null;
  const species = pokedex.list(rom), made = new Map(), blobs = [], rows = [], failed = [];
  try {
    for (const entry of species) {
      const form = entry.forms?.[0]?.id;
      if (!form) continue;
      try {
        const pkx = pokedex.pkx(rom, entry.national, form), found = motions ? motions.find(entry.national, 0, false) : null;
        const walk = walks.clip(pkx, found, 'walk'), run = walks.clip(pkx, found, 'run');
        const joints = walk.values.length / (walk.frames * 9);
        if (!Number.isInteger(joints) || joints < 1 || joints > 0xffff || walk.frames > 0xffff || run.frames > 0xffff) throw new Error('its walk has an odd shape');
        // (a pokémon that runs as it walks: the run is left out, and the Switch plays the walk)
        const bytesOf = a => Buffer.from(a.values.buffer, a.values.byteOffset, a.values.byteLength);
        const same = run.frames === walk.frames && bytesOf(run).equals(bytesOf(walk));
        const bytes = walkBytes(joints, walk, same ? null : run);
        const key = crypto.createHash('sha1').update(bytes).digest('hex');
        if (!made.has(key)) { made.set(key, blobs.length); blobs.push(bytes); }
        rows.push([entry.national, made.get(key)]);
      } catch (error) {
        failed.push(entry.national);
        log(`  #${entry.national}: no walk (${error.message})`);
      }
    }
  } finally { motions?.close(); }
  const head = Buffer.alloc(16 + rows.length * 4 + blobs.length * 8);
  head.write('OWLK', 0, 'latin1');
  head.writeUInt32LE(VERSION, 4);
  head.writeUInt32LE(rows.length, 8);
  head.writeUInt32LE(blobs.length, 12);
  rows.forEach(([national, blob], i) => { head.writeUInt16LE(national, 16 + i * 4); head.writeUInt16LE(blob, 18 + i * 4); });
  let at = head.length;
  const table = 16 + rows.length * 4;
  blobs.forEach((bytes, i) => { head.writeUInt32LE(at, table + i * 8); head.writeUInt32LE(bytes.length, table + i * 8 + 4); at += bytes.length; });
  return { bytes: Buffer.concat([head, ...blobs]), count: rows.length, shared: rows.length - blobs.length, failed };
}

// ---- The Pokémon that follows the player in the game: its walk and run, orre-launcher/generations/pokemon-walks.bin (the game's
// COLO_POKEMON_WALKS, host/follower.c), once for both games: a model is found by its skeleton, whichever game or generations
// file it is in. As the PC launcher makes it (main.js walkModels, src/walk-pool.js) from every model the discs have and, with
// the 3DS models, every later Pokémon's and form's. The game finds the redrawn models (tools/pkxstrip) too: their joints stay.
// The newest launcher's (this checkout's src, as makePronouns): the file's format is the game's, the walks get better with it.
const FOLLOW_SRC = path.join(__dirname, '..', 'src');

// Every model the game may show, as main.js walkModels lists them. `models`: the models' folders (3DS, Battle Revolution)
function followJobs(discs, models) {
  const pokedex = require(path.join(FOLLOW_SRC, 'pokedex.js')).create(), packs = require(path.join(FOLLOW_SRC, 'pokemon-packs.js'));
  const jobs = [];
  const add = job => { if (fs.existsSync(job.file)) jobs.push(job); };
  for (const rom of discs) {
    const archives = new Set();   // (each disc's own: XD has models of its own under Colosseum's file names)
    for (const { national, forms } of pokedex.list(rom)) for (const { id } of forms || []) {
      const archive = pokedex.archive(rom, national, id);
      if (!archives.has(archive)) { archives.add(archive); jobs.push({ rom, archive, national }); }
    }
  }
  for (const [from, name] of models.flatMap(from => fs.readdirSync(from).filter(each => /^\d+$/.test(each)).map(name => [from, name]))) {
    const folder = path.join(from, name), national = Number(name);
    add({ file: path.join(folder, packs.FILES.model), national });
    add({ file: path.join(folder, packs.FILES.femaleModel), national, female: true });
    add({ file: path.join(folder, packs.FILES.formModel), national, form: 1 });
    for (const { id } of packs.formLooks(folder))
      if (!id.endsWith(':shiny')) add({ file: packs.formModelFile(folder, id), national, ...packs.formNumber(folder, id) });
  }
  return jobs;
}

// The walks two files have, by their skeletons (src/walk-file.js fileOf); the first's where both have one
function joined(first, second) {
  const { fileOf } = require(path.join(FOLLOW_SRC, 'walk-file.js')), walks = new Map();
  for (const bytes of [second, first]) {
    for (let i = 0, row = 16; i < bytes.readUInt32BE(8); i++, row += 16) {
      const at = bytes.readUInt32BE(row + 8);
      walks.set(bytes.toString('hex', row, row + 8), bytes.subarray(at, at + bytes.readUInt32BE(row + 12)));
    }
  }
  return fileOf(walks);
}

// Writes `out`, with `keep` beside the walks it has already; { made, problems, kept }: made and not made, and how many skeletons the file has. `motions` as walksFile's motionsFile
async function followWalks({ discs, models = [], motions = null, out, keep = false, onProgress = null }) {
  const { keepParallel } = require(path.join(FOLLOW_SRC, 'walk-pool.js'));
  const folder = fs.mkdtempSync(path.join(require('node:os').tmpdir(), 'pokemon-walks-'));
  try {
    const made = path.join(folder, 'pokemon-walks.bin');
    const result = await keepParallel({ jobs: followJobs(discs, models), folder, motions, out: made, onProgress });
    if (!result.kept) throw new Error('no Pokémon had a walk made');
    fs.mkdirSync(path.dirname(out), { recursive: true });
    const now = fs.readFileSync(made), before = keep && fs.existsSync(out) ? fs.readFileSync(out) : null;
    const same = before && before.length >= 16 && before.subarray(0, 8).equals(now.subarray(0, 8));   // (the file's name and version)
    // (made up, without the 3DS games' motions, they replace none that is there)
    fs.writeFileSync(`${out}.part`, !same ? now : motions ? joined(now, before) : joined(before, now));
    fs.renameSync(`${out}.part`, out);
    return result;
  } finally { fs.rmSync(folder, { recursive: true, force: true, maxRetries: 5 }); }
}

module.exports = { VERSION, walksFile, clipBytes, walkBytes, followJobs, followWalks, joined };
