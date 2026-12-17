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

module.exports = { VERSION, walksFile, clipBytes, walkBytes };
