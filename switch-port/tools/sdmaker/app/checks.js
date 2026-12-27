'use strict';
// The player's own files and the free space, looked at before anything runs. A problem is a key of texts.js.
const fs = require('node:fs');
const path = require('node:path');

// The North American Pokémon Colosseum disc as a plain image, the one the game itself needs (games.js: GC6E01, revision 0)
function colosseumDisc(file) {
  const head = Buffer.alloc(0x20);
  let size;
  try {
    const fd = fs.openSync(file, 'r');
    try { size = fs.fstatSync(fd).size; fs.readSync(fd, head, 0, head.length, 0); } finally { fs.closeSync(fd); }
  } catch { return { problem: 'cantOpen' }; }
  const id = head.toString('latin1', 0, 6), magic = head.toString('latin1', 0, 4);
  if (['RVZ\x01', 'WIA\x01', 'CISO', 'WBFS', '\x01\xc0\x0b\xb1'].includes(magic)) return { problem: 'isoPacked' };
  if (magic === 'PK\x03\x04' || magic === 'Rar!' || id === '7z\xbc\xaf\x27\x1c') return { problem: 'archive' };
  if (head.readUInt32BE(0x1c) !== 0xc2339f3d) return { problem: 'isoNot' };
  if (id === 'GC6P01' || id === 'GC6J01') return { problem: 'isoRegion' };
  if (id === 'GXXE01' || id === 'GXXP01' || id === 'GXXJ01') return { problem: 'isoXd' };
  if (id !== 'GC6E01') return { problem: 'isoOther' };
  if (head[7] !== 0) return { problem: 'isoRevision' };
  if (size < 1459978240) return { problem: 'isoShort' };   // (a whole GameCube disc)
  return { name: 'Pokémon Colosseum (GC6E01)' };
}

// usum-rom.js's own check, its English messages as the keys of texts.js
const ROM_PROBLEMS = [
  [/can't be found|can't open|That's a folder|No file was chosen/, 'cantOpen'], [/Extract the \.3ds file/, 'archive'], [/still encrypted|encrypted or damaged/, 'romEncrypted'],
  [/\.cia install file/, 'romCia'], [/another 3DS game/, 'romOther'], [/incomplete|damaged/, 'romDamaged']
];
function pokemonRom(file, usumRom) {
  try {
    const rom = usumRom.validate(file);
    return { name: `${rom.game} (${rom.productCode})`, productCode: rom.productCode, last: usumRom.lastSpecies(rom), ...(rom.warning && { warning: 'romShort' }) };
  } catch (error) {
    return { problem: (ROM_PROBLEMS.find(([pattern]) => pattern.test(error.message)) || [0, 'romNot'])[1] };
  }
}

function folderSize(dir) {
  let sum = 0, entries;
  try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return 0; }
  for (const each of entries) {
    const at = path.join(dir, each.name);
    if (each.isDirectory()) sum += folderSize(at);
    else try { sum += fs.lstatSync(at).size; } catch { /* gone meanwhile */ }
  }
  return sum;
}

// Bytes free where `dir` is or will be made
function freeSpace(dir) {
  for (let at = path.resolve(dir); ; at = path.dirname(at)) {
    try { const s = fs.statfsSync(at); return s.bavail * s.bsize; } catch { if (path.dirname(at) === at) return null; }
  }
}

module.exports = { colosseumDisc, pokemonRom, folderSize, freeSpace };
