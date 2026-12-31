'use strict';

const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const crypto = require('node:crypto');
const portable = require('./portable');

// Where the games keep their memory cards (host/card.c): $XDG_DATA_HOME/colo-port, by default ~/.local/share/colo-port,
// or on Windows %APPDATA%\\colo-port. The portable launcher points APPDATA at its own folder (gameDataEnvironment).
function portDataDirectory(env = process.env, platform = process.platform) {
  const portableRoot = portable.root(env, platform);
  if (portableRoot) return path.join(portableRoot, 'saves', 'colo-port');
  if (platform === 'win32') return path.resolve(env.APPDATA || path.join(env.USERPROFILE || os.homedir(), 'AppData', 'Roaming'), 'colo-port');
  if (env.XDG_DATA_HOME) return path.resolve(env.XDG_DATA_HOME, 'colo-port');
  return path.resolve(env.HOME || os.homedir(), '.local', 'share', 'colo-port');
}

// Each game has a card of its own: Colosseum's colo-port/card-a, as always, and XD's colo-port/xd/card-a. Their saves
// (48 and 43 blocks) don't fit on one 59-block card.
//
// Save slots: a game can keep more than one save, each on a card of its own (host/card.c and host/saveslots.c in the
// game). Slot 1 is card-a, slot N card-a-N beside it, and card-slot beside them names the one in use (a number; none:
// slot 1). The game's New Game and Continue choose one too, and write card-slot, so it is read afresh each time.
const CARD_FOLDERS = { colosseum: [], xd: ['xd'] };
const MAX_SLOT = 99;
const SAVE_NAMES = { colosseum: 'pokemon_colosseum', xd: 'PokemonXD' };
function gameCardsDirectory(env = process.env, platform = process.platform, gameId = 'colosseum') {
  return path.join(portDataDirectory(env, platform), ...(CARD_FOLDERS[gameId] || CARD_FOLDERS.colosseum));
}
function validSlot(n) { return Number.isInteger(n) && n >= 1 && n <= MAX_SLOT; }
function slotDirectory(env = process.env, platform = process.platform, gameId = 'colosseum', slot = 1) {
  if (!validSlot(slot)) throw new Error(`There is no save slot ${slot}.`);
  return path.join(gameCardsDirectory(env, platform, gameId), slot > 1 ? `card-a-${slot}` : 'card-a');
}
function slotFile(env, platform, gameId) { return path.join(gameCardsDirectory(env, platform, gameId), 'card-slot'); }
function activeSlot(env = process.env, platform = process.platform, gameId = 'colosseum') {
  try {
    const n = Number.parseInt(fs.readFileSync(slotFile(env, platform, gameId), 'utf8').trim(), 10);
    return validSlot(n) ? n : 1;
  } catch (_) { return 1; }
}
function saveDirectory(env = process.env, platform = process.platform, gameId = 'colosseum') {
  return slotDirectory(env, platform, gameId, activeSlot(env, platform, gameId));
}
function slotOfName(name) {
  if (name === 'card-a') return 1;
  const match = /^card-a-([1-9][0-9]?)$/.exec(name);
  return match && Number(match[1]) >= 2 ? Number(match[1]) : 0;
}
// The game's save on a slot's card: { size, savedAt } of its .dat, or null (a card file is whole 8 KiB blocks).
function slotSave(directory, gameId) {
  try {
    const stat = fs.statSync(path.join(directory, `${SAVE_NAMES[gameId] || SAVE_NAMES.colosseum}.dat`));
    return stat.isFile() && stat.size > 0 && stat.size % 8192 === 0 ? { size: stat.size, savedAt: stat.mtimeMs } : null;
  } catch (_) { return null; }
}
// Every slot with a save, and the one in use whether it has one or not, by number: { slot, directory, active, save }.
function listSlots(env = process.env, platform = process.platform, gameId = 'colosseum') {
  const active = activeSlot(env, platform, gameId), numbers = new Set([active]);
  try {
    for (const entry of fs.readdirSync(gameCardsDirectory(env, platform, gameId), { withFileTypes: true }))
      if (entry.isDirectory() && slotOfName(entry.name)) numbers.add(slotOfName(entry.name));
  } catch (_) { /* no cards yet */ }
  return [...numbers].sort((a, b) => a - b).map(slot => {
    const directory = slotDirectory(env, platform, gameId, slot);
    return { slot, directory, active: slot === active, save: slotSave(directory, gameId) };
  }).filter(item => item.active || item.save);
}
// Plays on slot n from the next start: card-slot names it (written beside it and renamed, so it is never half written).
function useSlot(slot, env = process.env, platform = process.platform, gameId = 'colosseum') {
  const directory = slotDirectory(env, platform, gameId, slot);
  fs.mkdirSync(gameCardsDirectory(env, platform, gameId), { recursive: true });
  const file = slotFile(env, platform, gameId), temporary = `${file}.${process.pid}.new`;
  fs.writeFileSync(temporary, `${slot}\n`);
  fs.renameSync(temporary, file);
  return directory;
}
// A slot number no folder has yet: a new save starts on a card of its own, never one with leftovers on it.
function freeSlot(env = process.env, platform = process.platform, gameId = 'colosseum') {
  for (let slot = 2; slot <= MAX_SLOT; slot++) if (!fs.existsSync(slotDirectory(env, platform, gameId, slot))) return slot;
  throw new Error(`There are already ${MAX_SLOT} saves.`);
}
// A new save from the next New Game: the slot in use if it has no save yet, otherwise a new one.
function newSlot(env = process.env, platform = process.platform, gameId = 'colosseum') {
  const active = activeSlot(env, platform, gameId);
  const slot = slotSave(slotDirectory(env, platform, gameId, active), gameId) ? freeSlot(env, platform, gameId) : active;
  useSlot(slot, env, platform, gameId);
  return slot;
}
// Deletes slot n's save, backed up first: its card files go, and its folder if nothing else is left in it. The slot in
// use then moves to the newest save left (or slot 1).
function deleteSlot(slot, env = process.env, platform = process.platform, gameId = 'colosseum', backups = backupRoot(env, platform)) {
  const directory = slotDirectory(env, platform, gameId, slot);
  const backup = backupSaves(directory, backups, 'before-delete');
  for (const name of saveFiles(directory)) fs.rmSync(path.join(directory, name), { force: true });
  fs.rmSync(path.join(directory, SLOT_INFO), { force: true });
  if (slot > 1) { try { fs.rmdirSync(directory); } catch (_) { /* something else is in it: it stays */ } }
  if (activeSlot(env, platform, gameId) === slot) {
    const left = listSlots(env, platform, gameId).filter(item => item.save && item.slot !== slot).sort((a, b) => b.save.savedAt - a.save.savedAt);
    useSlot(left[0]?.slot || 1, env, platform, gameId);
  }
  return { backup: backup.directory || null };
}
// What the game's list of saves shows of each (host/card.c reads it): save-info.txt, the trainer and a line about it.
const SLOT_INFO = 'save-info.txt';
function writeSlotInfo(directory, { trainer = '', detail = '' } = {}) {
  const clean = value => String(value || '').replace(/[\r\n]+/g, ' ').trim().slice(0, 150);
  if (!fs.existsSync(directory)) return;
  const file = path.join(directory, SLOT_INFO), text = `trainer=${clean(trainer)}\ndetail=${clean(detail)}\n`;
  try { if (fs.readFileSync(file, 'utf8') === text) return; } catch (_) { /* written below */ }
  const temporary = `${file}.${process.pid}.new`;
  fs.writeFileSync(temporary, text);
  fs.renameSync(temporary, file);
}

// XD's save on the shared card, where builds before XD had a card of its own kept it, moves to XD's card, unless that
// already has one (host/card.c does the same when XD starts). The shared card is backed up first. The .stat goes
// first and the .dat last, as the game finds a save by its .dat. The Pokémon packs' rows (pokemon-packs.json) are
// copied: Colosseum's save may rely on them too.
const XD_SAVE = ['PokemonXD.stat', 'PokemonXD.dat'];
function moveSharedXdSave(env = process.env, platform = process.platform, backups = backupRoot(env, platform)) {
  const shared = slotDirectory(env, platform, 'colosseum', 1), own = slotDirectory(env, platform, 'xd', 1);
  if (!fs.existsSync(path.join(shared, 'PokemonXD.dat')) || fs.existsSync(path.join(own, 'PokemonXD.dat'))) return null;
  const backup = backupSaves(shared, backups, 'before-moving-xd-save');
  fs.mkdirSync(own, { recursive: true });
  const registry = path.join(shared, 'pokemon-packs.json');
  if (fs.existsSync(registry)) fs.copyFileSync(registry, path.join(own, 'pokemon-packs.json'));
  for (const name of XD_SAVE) {
    const from = path.join(shared, name);
    if (!fs.existsSync(from)) continue;
    fs.rmSync(path.join(own, name), { force: true });
    fs.renameSync(from, path.join(own, name));
  }
  return { from: shared, to: own, backup: backup.directory || null };
}

// What the portable launcher's game needs to keep its memory card and caches in the portable folder.
function gameDataEnvironment(env = process.env, platform = process.platform) {
  const portableRoot = portable.root(env, platform);
  return portableRoot ? { APPDATA: path.join(portableRoot, 'saves'), LOCALAPPDATA: path.join(portableRoot, 'cache') } : {};
}

function backupRoot(env = process.env, platform = process.platform) {
  const portableRoot = portable.root(env, platform);
  if (portableRoot) return path.join(portableRoot, 'Save Backups');
  const home = os.homedir(), previous = path.join(home, 'Colosseum Launcher Backups');
  return fs.existsSync(previous) ? previous : path.join(home, 'Orre Launcher Backups');
}

// What sync tools and file browsers leave in a folder they look after (Syncthing's marker, ignore list, old versions
// and partial downloads; Resilio Sync; macOS and Windows Explorer metadata): kept where it is, never a save.
function isSyncMetadata(name) {
  return ['.stfolder', '.stignore', '.stversions', '.sync', '.DS_Store', 'desktop.ini', 'Thumbs.db'].includes(name) ||
    /^\.syncthing\..*\.tmp$/.test(name) || /^~syncthing~.*\.tmp$/.test(name) || name.startsWith('._');
}

// The memory card's files, the rows the Pokémon of Pokémon packs have (src/pokemon-packs.js), which its saves rely on,
// and .boxes and .boxes2: boxes 4 to 32 of the PC, beside the save (host/pcboxes.c).
function isCardFile(name) { return name === 'index.txt' || name === 'pokemon-packs.json' || /\.(dat|stat|boxes2?)$/.test(name); }

function cleanupWouldRemoveSaves(root, saveDir) {
  return ['build', 'build-64', 'build-mac', 'build32'].some(name => {
    const relative = path.relative(path.join(root, name), saveDir);
    return relative === '' || (relative !== '..' && !relative.startsWith(`..${path.sep}`) && !path.isAbsolute(relative));
  });
}

function saveFiles(dir) {
  if (!fs.existsSync(dir)) return [];
  if (!fs.statSync(dir).isDirectory()) throw new Error(`Memory card path is not a folder: ${dir}`);
  return fs.readdirSync(dir, { withFileTypes: true }).filter(entry => {
    if (isSyncMetadata(entry.name)) return false;
    if (entry.isSymbolicLink()) throw new Error(`Memory card contains a symbolic link: ${entry.name}`);
    if (!entry.isFile()) throw new Error(`Memory card contains an unexpected folder: ${entry.name}`);
    return isCardFile(entry.name);
  }).map(entry => entry.name);
}

function digest(file) {
  return crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
}

function backupSaves(saveDir, destination = backupRoot(), reason = 'manual') {
  const files = saveFiles(saveDir);
  if (!files.length) return { empty: true, message: 'Nothing to back up yet: the game makes its memory card the first time it saves.' };
  fs.mkdirSync(destination, { recursive: true, mode: 0o700 });
  const id = `${new Date().toISOString().replace(/[:.]/g, '-')}-${crypto.randomBytes(3).toString('hex')}`;
  // Written in place, manifest last: a folder without a manifest isn't a backup (listBackups skips it).
  // Renaming a finished folder into place failed on Windows (EPERM) while something still had a new file open.
  const complete = path.join(destination, id);
  fs.mkdirSync(path.join(complete, 'files'), { recursive: true, mode: 0o700 });
  try {
    const records = files.map(name => {
      const source = path.join(saveDir, name);
      const target = path.join(complete, 'files', name);
      fs.copyFileSync(source, target, fs.constants.COPYFILE_EXCL);
      const hash = digest(source);
      if (digest(target) !== hash) throw new Error(`Backup verification failed for ${name}`);
      return { name, hash };
    });
    fs.writeFileSync(path.join(complete, 'manifest.json'), JSON.stringify({ version: 1, reason,
      createdAt: new Date().toISOString(), source: saveDir, files: records }, null, 2), { flag: 'wx' });
    return { id, directory: complete, count: files.length };
  } catch (error) {
    try { fs.rmSync(complete, { recursive: true, force: true, maxRetries: 5 }); } catch (_) { /* the backup error matters more */ }
    throw error;
  }
}

function listBackups(destination = backupRoot()) {
  if (!fs.existsSync(destination)) return [];
  return fs.readdirSync(destination, { withFileTypes: true })
    .filter(entry => entry.isDirectory() && !entry.name.startsWith('.'))
    .map(entry => {
      try {
        const manifest = JSON.parse(fs.readFileSync(path.join(destination, entry.name, 'manifest.json'), 'utf8'));
        return manifest.version === 1 ? { id: entry.name, reason: manifest.reason,
          createdAt: manifest.createdAt, count: manifest.files.length, source: manifest.source } : null;
      } catch (_) { return null; }
    }).filter(Boolean).sort((a, b) => b.id.localeCompare(a.id));
}

// A backup's folder, from its id as listBackups gives it.
function backupFolder(id, destination = backupRoot()) {
  if (typeof id !== 'string' || !/^[0-9TZ-]+-[a-f0-9]{6}$/.test(id)) throw new Error('Invalid backup selection.');
  return path.join(destination, id);
}

function restoreBackup(id, saveDir, destination = backupRoot()) {
  const folder = backupFolder(id, destination);
  const manifest = JSON.parse(fs.readFileSync(path.join(folder, 'manifest.json'), 'utf8'));
  if (manifest.version !== 1 || !Array.isArray(manifest.files) || !manifest.files.length)
    throw new Error('Backup manifest is invalid.');
  for (const file of manifest.files) {
    if (typeof file.name !== 'string' || file.name !== path.basename(file.name) || !isCardFile(file.name) ||
      !/^[a-f0-9]{64}$/.test(file.hash) || digest(path.join(folder, 'files', file.name)) !== file.hash)
      throw new Error(`Backup verification failed for ${file.name}.`);
  }
  const current = backupSaves(saveDir, destination, 'before-restore');
  fs.mkdirSync(saveDir, { recursive: true });
  for (const file of manifest.files) {
    const temporary = path.join(saveDir, `.${file.name}.restore-${process.pid}`);
    try {
      fs.copyFileSync(path.join(folder, 'files', file.name), temporary);
      fs.renameSync(temporary, path.join(saveDir, file.name));
    } finally { fs.rmSync(temporary, { force: true }); }
  }
  return { restored: manifest.files.length, previous: current.directory || null };
}

async function moveBuildKeepingSaves(buildDirectory, destination, saveDir, backups = backupRoot(), { rename = fs.renameSync } = {}) {
  const relative = path.relative(path.resolve(buildDirectory), path.resolve(saveDir));
  const inside = relative === '' || (!path.isAbsolute(relative) && relative !== '..' && !relative.startsWith(`..${path.sep}`));
  const backup = inside ? backupSaves(saveDir, backups, 'before-tools-change') : null;
  await rename(buildDirectory, destination);
  try {
    if (backup && !backup.empty) restoreBackup(backup.id, saveDir, backups);
  } catch (error) {
    // Preserve any partly restored files as well as the untouched previous build.
    if (fs.existsSync(buildDirectory)) await rename(buildDirectory, `${buildDirectory}.restore-failed-${crypto.randomUUID()}`);
    await rename(destination, buildDirectory);
    throw error;
  }
  return backup;
}

module.exports = { saveDirectory, slotDirectory, activeSlot, listSlots, useSlot, newSlot, freeSlot, deleteSlot, writeSlotInfo,
  gameCardsDirectory, moveSharedXdSave, gameDataEnvironment, backupRoot, cleanupWouldRemoveSaves, cardFiles: saveFiles, backupSaves, listBackups, backupFolder,
  restoreBackup, moveBuildKeepingSaves };
