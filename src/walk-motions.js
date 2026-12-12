'use strict';

// Every Pokémon's walk and run as the 3DS games have them, read from the player's own ROM by scripts/3ds2pkx/walks.py
// (which says how its file is laid out) and moved onto their models by pokemon-walk.js.
const fs = require('fs');
const zlib = require('zlib');

const VERSION = 2;

function decode(bytes) {
  let at = 0;
  const u16 = () => { at += 2; return bytes.readUInt16LE(at - 2); }, f32 = () => { at += 4; return bytes.readFloatLE(at - 4); };
  const count = u16(), points = u16(), lengths = [u16(), u16(), u16()], joints = [];
  for (let j = 0; j < count; j++) {
    const parent = bytes.readInt16LE(at), size = bytes[at + 2], name = bytes.toString('latin1', at + 3, at + 3 + size);
    at += 3 + size;
    joints.push({ name, parent, classicalScale: false, rest: Array.from({ length: 9 }, f32), stand: Array.from({ length: 9 }, f32) });
  }
  const cloud = [];
  for (let k = 0; k < points; k++) cloud.push({ joint: u16(), at: [f32(), f32(), f32()] });
  const clips = lengths.map(frames => {
    if (!frames) return null;
    const values = new Float32Array(frames * count * 9);
    for (let j = 0; j < count; j++) {
      const mask = u16();
      for (let c = 0; c < 9; c++) {
        const low = f32(), step = mask & (1 << c) ? f32() : 0;
        let steps = 0;
        for (let f = 0; f < frames; f++) {
          if (step) steps = (steps + u16()) & 0xffff;
          values[(f * count + j) * 9 + c] = low + steps * step;
        }
      }
    }
    return { frames, values };
  });
  return { joints, cloud, walk: clips[0], run: clips[1], stand: clips[2] };
}

// The file, opened: find(national, form, female) is that Pokémon's motions, or its nearest look's, or null
function openMotions(file) {
  const fd = fs.openSync(file, 'r');
  try {
    const start = Buffer.alloc(8);
    fs.readSync(fd, start, 0, 8, 0);
    if (start.toString('latin1', 0, 4) !== 'PKWK') throw new Error('That isn\'t the walks\' file.');
    const header = Buffer.alloc(start.readUInt32LE(4));
    fs.readSync(fd, header, 0, header.length, 8);
    const { version, pokemon } = JSON.parse(header);
    if (version !== VERSION) throw new Error('The walks were read by another version of the launcher.');
    const rows = new Map(pokemon.map(row => [`${row.n}:${row.f}:${row.w}`, row])), base = 8 + header.length;
    return {
      rows: pokemon,
      find(national, form = 0, female = false) {
        const row = rows.get(`${national}:${form}:${female ? 1 : 0}`) || rows.get(`${national}:${form}:0`) || rows.get(`${national}:0:${female ? 1 : 0}`) || rows.get(`${national}:0:0`);
        if (!row) return null;
        const bytes = Buffer.alloc(row.size);
        fs.readSync(fd, bytes, 0, row.size, base + row.at);
        return decode(zlib.inflateSync(bytes));
      },
      close() { fs.closeSync(fd); }
    };
  } catch (error) {
    fs.closeSync(fd);
    throw error;
  }
}

module.exports = { VERSION, openMotions };
