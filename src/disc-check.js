'use strict';

// Whether the player's disc is the original release, or one changed since (a fan hack, such as Pokémon XG, keeps the
// retail game ID). The port is made for the original disc's code and data, so a changed one can crash where it isn't
// (later generations' Pokémon and moves, the Story editor). Told once for each disc file (main.js checkDisc); playing
// isn't refused.
//
// Each file's SHA-256 on the retail North American discs: main.dol (the game's program), common.fsys (its Pokémon, moves
// and other tables) and XD's deck_archive.fsys (its trainers). An NKit or trimmed image moves files but keeps them
// whole, so these are the same on any clean copy of the disc.

const crypto = require('node:crypto');
const fs = require('node:fs');
const path = require('node:path');
const { Disc } = require('./disc');

const RETAIL = {
  colosseum: {
    'main.dol': '7e6c00a3bd632126d5466cbab856c63ac3c52a5da20b60dba7e756538152c9f4',
    'common.fsys': 'f83b73c524498c1ec3ea1c04d06d391bcd6ca7e1ddd318fa33bcca0d6cf5b19a'
  },
  xd: {
    'main.dol': 'c8659341c252d1b088753d508769344eb6f092b5da5cc7cc0ce1560b32478c15',
    'common.fsys': 'f791b64124db08ba97ce498be862160f264bcd8555114141a146ca698f08fc21',
    'deck_archive.fsys': '8b94a8850f74462e636d5b8fb1c56bd026007b62c7195512dd6b60c93ecc687e'
  }
};
const CHUNK = 1 << 20;
const KEPT = 8;   // discs remembered in the cache file

// Each checked file's SHA-256 on the disc image `file`: { name: hash, or null when the disc has no such file }. Read
// in chunks off the main thread's way (only these files, a few MB).
async function fileHashes(file, names) {
  const disc = new Disc(file);
  let extents;
  try {
    extents = names.map(name => [name, name === 'main.dol' ? disc.dolExtent() : disc.files.get(name) || null]);
  } catch (error) { disc.close(); throw error; }
  const handle = disc.blocks ? null : await fs.promises.open(file, 'r');
  try {
    const hashes = {};
    for (const [name, extent] of extents) {
      if (!extent) { hashes[name] = null; continue; }
      const hash = crypto.createHash('sha256');
      for (let done = 0; done < extent.size;) {
        const length = Math.min(CHUNK, extent.size - done);
        let bytes;
        if (handle) {
          bytes = Buffer.alloc(length);
          const { bytesRead } = await handle.read(bytes, 0, length, extent.offset + done);
          if (bytesRead !== length) throw new Error('The game disc file ended early.');
        } else bytes = disc.read(extent.offset + done, length);   // a CISO's blocks
        hash.update(bytes);
        done += length;
      }
      hashes[name] = hash.digest('hex');
    }
    return hashes;
  } finally {
    await handle?.close();
    disc.close();
  }
}

// The checked files of `file` that aren't the retail disc's, for game `gameId` ([] for the original disc).
async function changedFiles(file, gameId, retail = RETAIL[gameId]) {
  if (!retail) return [];
  const hashes = await fileHashes(file, Object.keys(retail));
  return Object.keys(retail).filter(name => hashes[name] !== retail[name]);
}

// What identifies a disc file for the cache: its path, size and when it last changed.
function discKey(file, gameId) {
  const stat = fs.statSync(file);
  return `${gameId}|${path.resolve(file)}|${stat.size}|${Math.round(stat.mtimeMs)}`;
}

function readCache(cacheFile) {
  try { const cache = JSON.parse(fs.readFileSync(cacheFile, 'utf8')); return Array.isArray(cache?.discs) ? cache : { discs: [] }; }
  catch (_) { return { discs: [] }; }
}
function writeCache(cacheFile, cache) {
  fs.mkdirSync(path.dirname(cacheFile), { recursive: true });
  const temporary = `${cacheFile}.${process.pid}.tmp`;
  fs.writeFileSync(temporary, JSON.stringify({ discs: cache.discs.slice(-KEPT) }));
  fs.renameSync(temporary, cacheFile);
}

// The disc's check: { key, changed: [file names], noticed, checked } where checked says it was read now (not cached).
// A disc is read once for each path, size and time it changed.
async function check(file, gameId, cacheFile, { changed = changedFiles } = {}) {
  const key = discKey(file, gameId);
  const known = readCache(cacheFile).discs.find(entry => entry.key === key);
  if (known) return { key, changed: known.changed, noticed: Boolean(known.noticed), checked: false };
  const found = await changed(file, gameId);
  const cache = readCache(cacheFile);
  cache.discs = [...cache.discs.filter(entry => entry.key !== key), { key, changed: found, noticed: false }];
  writeCache(cacheFile, cache);
  return { key, changed: found, noticed: false, checked: true };
}

// The player has seen the notice for this disc.
function markNoticed(cacheFile, key) {
  const cache = readCache(cacheFile), entry = cache.discs.find(each => each.key === key);
  if (!entry || entry.noticed) return false;
  entry.noticed = true;
  writeCache(cacheFile, cache);
  return true;
}

const notice = gameName => `This disc isn't the original ${gameName} (it looks modified, as a fan hack is). The port is made for ` +
  'the original disc: later generations\' Pokémon, moves and other features may crash with it.';

module.exports = { RETAIL, fileHashes, changedFiles, discKey, check, markNoticed, notice };
