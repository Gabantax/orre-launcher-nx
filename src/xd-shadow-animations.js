'use strict';

// Convert the player's North American XD disc at launch. The sequence numbers
// are in the same order as shadow_specs. Rush uses XD's second version.
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const { Disc } = require('./disc');
const { entries } = require('./fsys');

const moves = 'attack rush2 break end wave rave storm fire thunder freeze brast weather hold mist panic down remove half'.split(' ');
const archives = moves.flatMap(move => ['attack', 'damage'].map(kind => `wzx_dark${move}_${kind}.fsys`));
// Validate all the original archives before following any embedded offsets.
const sourceHash = '70c1f3eb9186427d4b4fef5fc94955305c2ac8cdb0d571bb72c80a86cabcaf8d';
const round32 = n => (n + 31) & ~31;
const frames = (buf, off) => buf.writeInt32BE(Math.round(buf.readFloatBE(off) * 60), off);

// Keep the original textures, splines, hierarchy and relative file offsets.
// Append definitions in the layout the port's existing PE player understands.
function particles(bank) {
  if (bank.readUInt32BE(0) !== 0x01f056da || bank.readUInt32BE(4) !== 0x30002) throw Error('Unknown XD particle format.');
  const count = bank.readUInt16BE(8), table = 16 + 12 * bank.readUInt16BE(10);
  const out = Buffer.alloc(bank.length + count * 0x158);
  bank.copy(out);
  let next = bank.length;
  for (let i = 0; i < count; i++) {
    const row = table + i * 16, type = bank.readUInt32BE(row + 4), def = bank.readUInt32BE(row + 8);
    if (type === 0) {
      // XD has a single emission duration. The later format adds a random range.
      bank.copy(out, next, def, def + 0x20);
      bank.copy(out, next + 0x24, def + 0x20, def + 0x13c);
      out.writeUInt32BE(next, row + 8);
      next += 0x158;
    } else if (type === 1) {
      const flags = bank.readUInt32BE(def);
      bank.copy(out, next, def, def + 0x24);
      bank.copy(out, next + 0x2c, def + 0x24, def + 0x44);
      if (flags & 8) bank.copy(out, next + 0x4c, def + 0x44, def + 0x4c);
      else for (let k = 0; k < 4; k++) out.writeInt16BE(Math.trunc(1024 * bank.readFloatBE(def + 0x44 + k * 4)), next + 0x4c + k * 2);
      out.writeUInt32BE(bank.readUInt32BE(def + 0x54), next + 0x54);
      out.writeUInt32BE(next, row + 8);
      next += 0x5c;
    }
  }
  return out.subarray(0, round32(next));
}

// XD WZX stores times in seconds and uses a newer version of the camera,
// sound and filter records. The port's node kind 7 holds a PE particle bank.
// A bank shared by several joints appears once and is referenced by node id.
function convert(buf, damage) {
  const head = Buffer.from(buf.subarray(0, 160)), parts = [head];
  const count = head.readUInt32BE(116);
  head.writeUInt32BE(2, 104);
  head.writeUInt16BE(0, 112);
  head.writeUInt32BE(5, 128);
  let at = 160;
  for (let i = 1; i < count; i++) {
    const node = Buffer.from(buf.subarray(at, at + 112));
    if (node.readUInt32BE(0) !== i || node.readUInt32BE(104) !== 3) throw Error('Unknown XD sequence format.');
    const kind = node.readUInt32BE(4);
    node.writeUInt32BE(2, 104);
    for (let t = 32; t < 96; t += 4) frames(node, t);
    at += 112;
    parts.push(node);
    if (kind === 3) {
      const size = buf.readUInt32BE(at + 8);
      at = round32(at + 20);
      const bank = size ? particles(buf.subarray(at, at + size)) : Buffer.alloc(0);
      const end = parts.reduce((sum, part) => sum + part.length, 0);
      const desc = Buffer.alloc(round32(end + 4) - end);
      node.writeUInt32BE(7, 4);
      desc.writeUInt32BE(bank.length);
      parts.push(desc, bank);
      at += round32(size);
    } else if (kind === 1) {
      const camera = Buffer.from(buf.subarray(at, at + 12));
      frames(camera, 4);
      parts.push(camera);
      at += 12;
    } else if (kind === 4) {
      const filter = Buffer.from(buf.subarray(at, at + 60));
      frames(filter, 4);
      for (const key of [28, 44]) {
        frames(filter, key + 8);
        filter.writeUInt32BE(1, key + 12);
      }
      parts.push(filter);
      at += 60;
    } else if (kind === 5) {
      // Sound ids are game-specific. Use Colosseum's Shadow Rush cues.
      const sound = Buffer.alloc(12);
      sound.writeUInt32BE(damage ? 1187 : 1208);
      sound.writeUInt32BE(3, 4);
      parts.push(sound);
      at += 20;
    } else throw Error('Unexpected XD sequence entry.');
  }
  if (at !== buf.length) throw Error('Incomplete XD animation.');
  return Buffer.concat(parts);
}

function pack(disc) {
  if (disc.gameId !== 'GXXE01') throw Error('Choose a North American Pokémon XD disc in the XD launcher.');
  const files = archives.map(name => disc.file(name));
  const hash = crypto.createHash('sha256');
  for (const file of files) hash.update(file);
  if (hash.digest('hex') !== sourceHash) throw Error('XD Shadow animations do not match the original disc.');
  const header = Buffer.alloc(160), parts = [header];
  header.write('XWZ1');
  let offset = header.length;
  files.forEach((file, i) => {
    const data = convert(entries(file)[0].data(), i % 2);
    header.writeUInt32BE(offset, 4 + i * 4);
    parts.push(data, Buffer.alloc(round32(data.length) - data.length));
    offset += round32(data.length);
  });
  return Buffer.concat(parts);
}

function prepare(rom, folder, log) {
  let disc, temp;
  try {
    if (!rom) throw Error('Choose your disc in the XD launcher first.');
    disc = new Disc(rom);
    const data = pack(disc);
    fs.mkdirSync(folder, { recursive: true });
    const file = path.join(folder, 'xd-shadow-animations.bin');
    temp = file + '.' + process.pid + '.tmp';
    fs.writeFileSync(temp, data);
    fs.renameSync(temp, file);
    temp = null;
    return file;
  } catch (error) {
    log(`Using Colosseum Shadow animations. ${error.message}`);
    return null;
  } finally {
    disc?.close();
    if (temp) try { fs.unlinkSync(temp); } catch { /* missing or unwritable cache */ }
  }
}

module.exports = { prepare, pack };
