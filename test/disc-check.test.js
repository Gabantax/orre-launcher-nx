'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const discCheck = require('../src/disc-check');
const { Disc } = require('../src/disc');
const { gcm, ciso } = require('./disc-fixture');

function temporary(t) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'colosseum-launcher-test-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  return root;
}
const sha = bytes => crypto.createHash('sha256').update(bytes).digest('hex');

// The fixture disc with common.fsys and deck_archive.fsys in its file table, at `at` (as an NKit image moves them)
function xd({ common = Buffer.alloc(0x300, 3), deck = Buffer.alloc(0x200, 4), at = 0x3800 } = {}) {
  const bytes = Buffer.concat([gcm('GXXE01', 0, 'Pokemon XD'), Buffer.alloc(0x2000)]);
  bytes.fill(7, 0x2900, 0x2b00);   // main.dol's one section
  bytes.fill(0, 0x3000);
  bytes.writeUInt32BE(0x60, 0x428);
  bytes.writeUInt32BE(0x01000000, 0x3000); bytes.writeUInt32BE(3, 0x3008);
  bytes.writeUInt32BE(0, 0x300c); bytes.writeUInt32BE(at, 0x3010); bytes.writeUInt32BE(common.length, 0x3014);
  bytes.writeUInt32BE(12, 0x3018); bytes.writeUInt32BE(at + 0x800, 0x301c); bytes.writeUInt32BE(deck.length, 0x3020);
  bytes.write('common.fsys\0deck_archive.fsys\0', 0x3024, 'latin1');
  common.copy(bytes, at);
  deck.copy(bytes, at + 0x800);
  return bytes;
}
const disc = (root, bytes, name = 'game.iso') => { const file = path.join(root, name); fs.writeFileSync(file, bytes); return file; };

test('a disc timeout retries the archive once in smaller reads at the correct offsets', t => {
  const chunk = 1024 * 1024, bytes = crypto.randomBytes(chunk + 53), root = temporary(t);
  const image = new Disc(disc(root, Buffer.concat([xd(), bytes])));
  t.after(() => image.close());
  const offset = xd().length, calls = [], original = fs.readSync;
  t.mock.method(fs, 'readSync', (fd, out, at, size, pos) => {
    if (fd === image.fd) {
      calls.push([at, size, pos]);
      if (calls.length === 1) throw Object.assign(new Error('timed out'), { code: 'ETIMEDOUT' });
    }
    return original(fd, out, at, size, pos);
  });
  assert.deepEqual(image.read(offset, bytes.length), bytes);
  assert.deepEqual(calls, [[0, bytes.length, offset], [0, chunk, offset], [chunk, 53, offset + chunk]]);
});

test('a second timeout, other errors and a truncated disc still stop the read', t => {
  const image = new Disc(disc(temporary(t), xd()));
  t.after(() => image.close());
  let failure = 'ETIMEDOUT', calls = 0;
  const original = fs.readSync;
  t.mock.method(fs, 'readSync', (fd, ...args) => {
    if (fd !== image.fd) return original(fd, ...args);
    calls++;
    if (failure) throw Object.assign(new Error(failure), { code: failure });
    return 0;
  });
  assert.throws(() => image.file('common.fsys'), { code: 'ETIMEDOUT' });
  assert.equal(calls, 2);
  failure = 'EIO';
  assert.throws(() => image.file('common.fsys'), { code: 'EIO' });
  assert.equal(calls, 3);
  failure = null;
  assert.throws(() => image.file('common.fsys'), /ended early/);
  assert.equal(calls, 4);
});

test('the checked files are hashed straight off the disc: main.dol, and files by their name in its file table', async t => {
  const root = temporary(t), bytes = xd();
  const hashes = await discCheck.fileHashes(disc(root, bytes), ['main.dol', 'common.fsys', 'deck_archive.fsys', 'missing.fsys']);
  assert.deepEqual(hashes, { 'main.dol': sha(bytes.subarray(0x2800, 0x2b00)), 'common.fsys': sha(Buffer.alloc(0x300, 3)),
    'deck_archive.fsys': sha(Buffer.alloc(0x200, 4)), 'missing.fsys': null });
  // a CISO's blocks are read through its map
  assert.deepEqual(await discCheck.fileHashes(disc(root, ciso(bytes), 'game.ciso'), ['main.dol', 'common.fsys']),
    { 'main.dol': hashes['main.dol'], 'common.fsys': hashes['common.fsys'] });
});

test('a disc is the original when its files are the retail ones, wherever they are; a changed or missing one is named', async t => {
  const root = temporary(t), original = xd();
  const retail = { 'main.dol': sha(original.subarray(0x2800, 0x2b00)), 'common.fsys': sha(Buffer.alloc(0x300, 3)), 'deck_archive.fsys': sha(Buffer.alloc(0x200, 4)) };
  assert.deepEqual(await discCheck.changedFiles(disc(root, original), 'xd', retail), []);
  // an NKit image: the same files at other places
  assert.deepEqual(await discCheck.changedFiles(disc(root, xd({ at: 0x4000 })), 'xd', retail), []);
  // a fan hack: the game's tables and its program changed, with the retail game ID
  const hack = xd({ common: Buffer.alloc(0x300, 9) });
  hack[0x2a00] = 1;
  assert.deepEqual(await discCheck.changedFiles(disc(root, hack), 'xd', retail), ['main.dol', 'common.fsys']);
  assert.deepEqual(await discCheck.changedFiles(disc(root, original), 'xd', { ...retail, 'other.fsys': '00' }), ['other.fsys']);
  // the retail discs' own files are what's compared by default
  assert.deepEqual(Object.keys(discCheck.RETAIL.colosseum), ['main.dol', 'common.fsys']);
  assert.deepEqual(await discCheck.changedFiles(disc(root, original), 'xd'), ['main.dol', 'common.fsys', 'deck_archive.fsys']);
});

test('a disc is checked once for each path, size and change time, and told once', async t => {
  const root = temporary(t), file = disc(root, xd()), cacheFile = path.join(root, 'data', 'disc-check.json');
  const reads = [];
  const changed = async (each, game) => { reads.push([each, game]); return ['common.fsys']; };
  const first = await discCheck.check(file, 'xd', cacheFile, { changed });
  assert.deepEqual({ changed: first.changed, noticed: first.noticed, checked: first.checked }, { changed: ['common.fsys'], noticed: false, checked: true });
  const again = await discCheck.check(file, 'xd', cacheFile, { changed });
  assert.deepEqual({ key: again.key, changed: again.changed, checked: again.checked }, { key: first.key, changed: ['common.fsys'], checked: false });
  assert.equal(reads.length, 1);
  assert.equal(discCheck.markNoticed(cacheFile, first.key), true);
  assert.equal(discCheck.markNoticed(cacheFile, first.key), false);
  assert.equal((await discCheck.check(file, 'xd', cacheFile, { changed })).noticed, true);
  // the file changed since: read again, and told again
  fs.utimesSync(file, new Date(), new Date(Date.now() + 60e3));
  const changedSince = await discCheck.check(file, 'xd', cacheFile, { changed });
  assert.deepEqual({ checked: changedSince.checked, noticed: changedSince.noticed }, { checked: true, noticed: false });
  assert.equal(reads.length, 2);
  // an unreadable cache is read as empty
  fs.writeFileSync(cacheFile, '{');
  assert.equal((await discCheck.check(file, 'xd', cacheFile, { changed })).checked, true);
});

test('the notice names the game and says it may crash, not that it can\'t be played', () => {
  assert.equal(discCheck.notice('Pokémon XD: Gale of Darkness'), 'This disc isn\'t the original Pokémon XD: Gale of Darkness (it looks ' +
    'modified, as a fan hack is). The port is made for the original disc: later generations\' Pokémon, moves and other features may crash with it.');
});
