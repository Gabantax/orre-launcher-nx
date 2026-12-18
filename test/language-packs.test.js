'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const zlib = require('node:zlib');
const languagePacks = require('../src/language-packs');
const port = require('../src/port');

// A zip as make_language_packs.py writes one: deflated entries, a central directory at the end.
function zip(entries) {
  const locals = [], centrals = [];
  let offset = 0;
  for (const [name, text, stored] of entries) {
    const data = Buffer.from(text);
    const body = stored ? data : zlib.deflateRawSync(data);
    const nameBytes = Buffer.from(name);
    const local = Buffer.alloc(30);
    local.writeUInt32LE(0x04034b50, 0); local.writeUInt16LE(20, 4); local.writeUInt16LE(stored ? 0 : 8, 8);
    local.writeUInt32LE(body.length, 18); local.writeUInt32LE(data.length, 22); local.writeUInt16LE(nameBytes.length, 26);
    const central = Buffer.alloc(46);
    central.writeUInt32LE(0x02014b50, 0); central.writeUInt16LE(stored ? 0 : 8, 10);
    central.writeUInt32LE(body.length, 20); central.writeUInt32LE(data.length, 24); central.writeUInt16LE(nameBytes.length, 28);
    central.writeUInt32LE(offset, 42);
    locals.push(local, nameBytes, body);
    centrals.push(central, nameBytes);
    offset += local.length + nameBytes.length + body.length;
  }
  const directory = Buffer.concat(centrals);
  const end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(entries.length, 8); end.writeUInt16LE(entries.length, 10);
  end.writeUInt32LE(directory.length, 12); end.writeUInt32LE(offset, 16);
  return Buffer.concat([...locals, directory, end]);
}

function tempDir() { return fs.mkdtempSync(path.join(os.tmpdir(), 'colo-languages-')); }

function packFor(data, code = 'fr') {
  return { code, name: 'Français', version: '1.0.0', url: 'https://example.invalid/fr.zip', size: data.length,
    sha256: crypto.createHash('sha256').update(data).digest('hex') };
}

function fakeFetch(data, status = 200) {
  return async () => ({ ok: status === 200, status, arrayBuffer: async () => data.buffer.slice(data.byteOffset, data.byteOffset + data.length) });
}

test('the catalog lists the four European languages and Japanese, each a pinned download', () => {
  assert.deepEqual(languagePacks.CATALOG.packs.map(pack => pack.code), ['fr', 'de', 'es', 'it', 'ja']);
  for (const pack of languagePacks.CATALOG.packs) {
    assert.match(pack.url, /^https:\/\/github\.com\/chasem-dev\/pokemon-colosseum-extras\/releases\/download\//);
    assert.match(pack.sha256, /^[0-9a-f]{64}$/);
    assert.ok(pack.size > 0);
  }
});

test('the language setting keeps a pack code and falls back to English', () => {
  assert.equal(port.normalizeSettings({}).language, 'en');
  assert.equal(port.normalizeSettings({ language: 'fr' }).language, 'fr');
  assert.equal(port.normalizeSettings({ language: 'pt-br' }).language, 'pt-br');
  assert.equal(port.normalizeSettings({ language: '../etc' }).language, 'en');
  assert.equal(port.normalizeSettings({ language: 7 }).language, 'en');
});

test('unzip reads stored and deflated entries', () => {
  const files = languagePacks.unzip(zip([['fr/text.txt', '04e25\tBonjour\n'], ['fr/pack.json', '{}', true]]));
  assert.deepEqual(files.map(file => [file.name, file.data.toString()]), [['fr/text.txt', '04e25\tBonjour\n'], ['fr/pack.json', '{}']]);
});

test('a pack may not write outside its folder', () => {
  assert.throws(() => languagePacks.packFiles([{ name: 'fr/../evil.txt', data: Buffer.alloc(0) }, { name: 'fr/text.txt', data: Buffer.alloc(0) }], 'fr'), /outside its folder/);
  assert.throws(() => languagePacks.packFiles([{ name: 'de/text.txt', data: Buffer.alloc(0) }], 'fr'), /outside its folder/);
  assert.throws(() => languagePacks.packFiles([{ name: 'fr/pack.json', data: Buffer.alloc(0) }], 'fr'), /no text/);
});

test('install checks the download, unpacks it and marks it installed', async () => {
  const dir = tempDir();
  try {
    const data = zip([['fr/pack.json', '{"code":"fr","name":"Français"}'], ['fr/text.txt', '04e25\tBonjour\n'], ['fr/files/topmenu.fsys/menu_031.gtx', 'GTX']]);
    const pack = packFor(data);
    const catalog = { packs: [pack] };
    assert.equal(languagePacks.needsInstall({ language: 'fr' }, dir, catalog), true);
    let progress = 0;
    const target = await languagePacks.install(dir, pack, { fetchImpl: fakeFetch(data), onProgress: have => { progress = have; } });
    assert.equal(progress, data.length);
    assert.equal(fs.readFileSync(path.join(target, 'text.txt'), 'utf8'), '04e25\tBonjour\n');
    assert.equal(fs.readFileSync(path.join(target, 'files', 'topmenu.fsys', 'menu_031.gtx'), 'utf8'), 'GTX');
    assert.equal(languagePacks.installed(dir, pack), true);
    assert.equal(languagePacks.needsInstall({ language: 'fr' }, dir, catalog), false);
    assert.deepEqual(languagePacks.environment({ language: 'fr' }, dir), { COLO_LANGUAGE: target });
    assert.deepEqual(languagePacks.environment({ language: 'en' }, dir), {});
    // a newer pack replaces the old copy whole
    const newer = zip([['fr/pack.json', '{}'], ['fr/text.txt', '04e25\tSalut\n']]);
    await languagePacks.install(dir, packFor(newer), { fetchImpl: fakeFetch(newer) });
    assert.equal(fs.readFileSync(path.join(target, 'text.txt'), 'utf8'), '04e25\tSalut\n');
    assert.equal(fs.existsSync(path.join(target, 'files')), false);
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});

test('a download that does not match the catalog is refused and changes nothing', async () => {
  const dir = tempDir();
  try {
    const data = zip([['fr/text.txt', 'x']]);
    const pack = { ...packFor(data), sha256: '0'.repeat(64) };
    await assert.rejects(languagePacks.install(dir, pack, { fetchImpl: fakeFetch(data) }), /incomplete or changed/);
    await assert.rejects(languagePacks.install(dir, packFor(data), { fetchImpl: fakeFetch(data, 404) }), /HTTP 404/);
    assert.equal(fs.existsSync(path.join(dir, 'fr')), false);
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});

test('install tries again while Windows holds the folder, and says what blocks a write that never goes through', async () => {
  const dir = tempDir();
  const mkdir = fs.mkdirSync;
  try {
    const data = zip([['fr/pack.json', '{}'], ['fr/text.txt', '04e25\tBonjour\n']]);
    fs.mkdirSync(path.join(dir, '.fr-new', 'old'), { recursive: true });   // an earlier attempt's staging folder
    let refused = 0;
    fs.mkdirSync = (where, ...rest) => {
      if (path.basename(path.dirname(where)).startsWith('.fr-new-') || path.basename(where).startsWith('.fr-new-'))
        if (refused++ < 2) throw Object.assign(new Error(`EPERM: operation not permitted, mkdir '${where}'`), { code: 'EPERM' });
      return mkdir(where, ...rest);
    };
    const retry = { platform: 'win32', sleep: async () => {} };
    const target = await languagePacks.install(dir, packFor(data), { fetchImpl: fakeFetch(data), retry });
    assert.ok(refused > 2);   // two refused, then written
    assert.equal(fs.readFileSync(path.join(target, 'text.txt'), 'utf8'), '04e25\tBonjour\n');
    assert.deepEqual(fs.readdirSync(dir).filter(name => name.startsWith('.')), []);
    fs.mkdirSync = where => { if (path.basename(where).startsWith('.fr-new-')) throw Object.assign(new Error('EPERM: operation not permitted'), { code: 'EPERM' }); return mkdir(where, { recursive: true }); };
    const error = await languagePacks.install(dir, packFor(data), { fetchImpl: fakeFetch(data), retry }).then(() => null, e => e);
    assert.equal(error.writeBlocked, true);
    assert.match(error.message, /didn't let the launcher write the pack to .*Controlled folder access.*C:\\Games/);
    assert.equal(fs.readFileSync(path.join(target, 'text.txt'), 'utf8'), '04e25\tBonjour\n');   // the copy there stays
  } finally { fs.mkdirSync = mkdir; fs.rmSync(dir, { recursive: true, force: true }); }
});

test('a folder with a pack.json is a language too: a fan translation', () => {
  const dir = tempDir();
  try {
    fs.mkdirSync(path.join(dir, 'pl'));
    fs.writeFileSync(path.join(dir, 'pl', 'pack.json'), JSON.stringify({ code: 'pl', name: 'Polski', version: '0.1' }));
    fs.writeFileSync(path.join(dir, 'pl', 'text.txt'), '');
    fs.mkdirSync(path.join(dir, 'notes'));   // no pack.json: not a language
    const catalog = { packs: [{ code: 'fr', name: 'Français', sha256: 'a'.repeat(64) }] };
    const list = languagePacks.choices(dir, catalog);
    assert.deepEqual(list.map(item => item.code), ['en', 'fr', 'pl']);
    assert.equal(list.find(item => item.code === 'fr').installed, false);
    assert.deepEqual(list.find(item => item.code === 'pl'), { code: 'pl', name: 'Polski', version: '0.1', installed: true, local: true });
    assert.equal(languagePacks.needsInstall({ language: 'pl' }, dir, catalog), false);
    assert.deepEqual(languagePacks.environment({ language: 'pl' }, dir), { COLO_LANGUAGE: path.join(dir, 'pl') });
    // a chosen pack that is gone plays in English
    assert.deepEqual(languagePacks.environment({ language: 'sv' }, dir), {});
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});

test('each game has its own languages folder and catalog', () => {
  const userData = tempDir();
  try {
    assert.equal(languagePacks.folder(userData), path.join(userData, 'languages'));
    assert.equal(languagePacks.folder(userData, 'colosseum'), path.join(userData, 'languages'));
    assert.equal(languagePacks.folder(userData, 'xd'), path.join(userData, 'languages-xd'));
    assert.equal(languagePacks.catalogFor('colosseum'), languagePacks.CATALOG);
    assert.deepEqual(languagePacks.catalogFor('colosseum').packs.map(pack => pack.code), ['fr', 'de', 'es', 'it', 'ja']);
    assert.deepEqual(languagePacks.catalogFor('xd').packs.map(pack => pack.code), ['fr', 'de', 'es', 'it', 'ja']);
    for (const game of ['colosseum', 'xd'])
      for (const pack of languagePacks.catalogFor(game).packs) {
        assert.match(pack.sha256, /^[0-9a-f]{64}$/);
        assert.ok(pack.size > 0 && pack.url.startsWith('https://github.com/chasem-dev/pokemon-colosseum-extras/releases/download/'));
        assert.equal(pack.url.includes(game === 'xd' ? '/xd-language-' : '/colosseum-language-'), true);
      }
    // French chosen for Colosseum is XD's French too: XD downloads its own, into its own folder
    const xd = languagePacks.folder(userData, 'xd');
    assert.equal(languagePacks.needsInstall({ language: 'fr' }, xd, languagePacks.catalogFor('xd')), true);
    assert.deepEqual(languagePacks.choices(xd, languagePacks.catalogFor('xd'), 'fr').map(item => item.code), ['en', 'fr', 'de', 'es', 'it', 'ja']);
    // a language no catalog has and the folder lacks plays in English, listed last as missing
    assert.equal(languagePacks.needsInstall({ language: 'pl' }, xd, languagePacks.catalogFor('xd')), false);
    assert.deepEqual(languagePacks.environment({ language: 'pl' }, xd), {});
    assert.deepEqual(languagePacks.choices(xd, languagePacks.catalogFor('xd'), 'pl').at(-1), { code: 'pl', name: 'pl', missing: true });
  } finally { fs.rmSync(userData, { recursive: true, force: true }); }
});

test("a pack is for the game its pack.json names, Colosseum's when it names none", () => {
  const userData = tempDir();
  const put = (dir, code, info) => {
    fs.mkdirSync(path.join(dir, code), { recursive: true });
    fs.writeFileSync(path.join(dir, code, 'pack.json'), JSON.stringify({ code, name: code.toUpperCase(), version: '1', ...info }));
    fs.writeFileSync(path.join(dir, code, 'text.txt'), '');
  };
  try {
    const colo = languagePacks.folder(userData, 'colosseum'), xd = languagePacks.folder(userData, 'xd');
    put(colo, 'pl', {}); put(colo, 'nl', { game: 'GC6E01' }); put(colo, 'sv', { game: 'GXXE01' });
    put(xd, 'pl', {}); put(xd, 'nl', { game: 'GC6E01' }); put(xd, 'sv', { game: 'GXXE01' });
    assert.deepEqual(languagePacks.localPacks(colo).map(pack => pack.code), ['nl', 'pl']);
    assert.deepEqual(languagePacks.localPacks(xd).map(pack => pack.code), ['sv']);
    assert.deepEqual(languagePacks.environment({ language: 'sv' }, xd), { COLO_LANGUAGE: path.join(xd, 'sv') });
    // a Colosseum pack put in XD's folder (its text is another game's) plays in English, and is offered as missing
    assert.deepEqual(languagePacks.environment({ language: 'pl' }, xd), {});
    assert.equal(languagePacks.choices(xd, languagePacks.catalogFor('xd'), 'pl').at(-1).missing, true);
    assert.deepEqual(languagePacks.environment({ language: 'sv' }, colo), {});
  } finally { fs.rmSync(userData, { recursive: true, force: true }); }
});
