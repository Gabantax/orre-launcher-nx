'use strict';
// node --test tools/sdmaker/test.js   (after build.py linux: it runs the packaged tools, against a server of its own)
// The Windows package's: SDMAKER_APP=<its resources/app> ELECTRON_RUN_AS_NODE=1 "Orre SD Maker.exe" test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const http = require('node:http');
const os = require('node:os');
const path = require('node:path');
const zlib = require('node:zlib');
const { execFileSync } = require('node:child_process');

const APP = path.join(__dirname, 'app');
const windows = process.platform === 'win32';
const BUILT = process.env.SDMAKER_APP || path.join(__dirname, '..', '..', 'work', 'sdmaker', 'stage', 'linux', 'Orre-SD-Maker', 'program', 'resources', 'app');
const { read, Pace } = require(path.join(APP, 'progress.js'));
const checks = require(path.join(APP, 'checks.js'));
const texts = require(path.join(APP, 'texts.js'));
const folder = t => { const at = fs.mkdtempSync(path.join(os.tmpdir(), 'sd maker ü-')); t.after(() => fs.rmSync(at, { recursive: true, force: true })); return at; };

test('the lines the tools print', () => {
  assert.deepEqual(read('Texture download: 5/10 bytes'), { step: 'download', key: 'downloading', done: 5, total: 10, bytes: true });
  assert.deepEqual(read('texpak: 25 done, 3 MB, tex1_a_b.png'), { step: 'pak', key: 'converting', done: 25, item: 'tex1_a_b.png', vars: { mb: 3 } });
  assert.deepEqual(read('#722 Rowlet: base Treecko'), { step: 'make', item: '#722 Rowlet' });
  assert.deepEqual(read('#772 Type: Null: base Zigzagoon'), { step: 'make', item: '#772 Type: Null' });
  assert.deepEqual(read('Made 3 of 533 Pokémon'), { step: 'make', key: 'making', done: 3, total: 533 });
  assert.deepEqual(read('pkxstrip: 40/1550'), { step: 'strip', key: 'stripping', done: 40, total: 1550 });
  assert.equal(read('  making rules7-pokemon4.bin (3 of 47)').done, 2);
  assert.deepEqual(read('Read 8 of 807 walks'), { step: 'file', key: 'readingWalks', done: 8, total: 807 });
  assert.deepEqual(read('  made 12 of 1167 walks'), { step: 'file', key: 'makingWalks', done: 12, total: 1167 });
  assert.equal(read("== the 3DS games' walks from my game.3ds").key, 'readingWalks');
  assert.equal(read('== the item pictures from my game.3ds').key, 'itemPictures');
  assert.equal(read('== names in the menu languages from my game.3ds').key, 'makingNames');
  assert.deepEqual(read("Extra 3 of 9: the heroes' field models for XD"), { step: 'discs', key: 'makingExtras', item: "the heroes' field models for XD", done: 2, total: 9 });
  assert.equal(read('  model.pkx: 1234 bytes'), null);
});

// a tool that words its lines otherwise would leave the window without a bar
test('the tools still print them', () => {
  const source = file => fs.readFileSync(path.join(__dirname, '..', '..', file), 'utf8');
  for (const [file, ...parts] of [
    ['../scripts/install-textures.py', "'Texture download: %d/%d bytes'", "'Checking the HD textures'", "'Installing HD textures: %d/%d'", "'Checking HD texture download'"],
    ['../scripts/3ds2pkx/make_models.py', "'Making models for %d Pokémon'", "'Reading your 3DS Pokémon ROM'", "'Downloading the model tools"],
    ['../scripts/3ds2pkx/make_pack.py', "'Made %d of %d Pokémon'", "'#%d %s: base %s'", "'#%d %s: its forms'", "Pokémon couldn\\'t be made (%s)"],
    ['tools/texpak/texpak.cpp', '"texpak: %zu images, ', '"texpak: %zu done, %.0f MB, %s\\n"', '"texpak: cannot read %s\\n"'],
    ['tools/pkxstrip/pkxstrip.py', "'pkxstrip: %d/%d'"],
    ['sd-extras.js', '`  making ${name} (${++at} of ${choices.size})`', '== the 3DS models as longer triangle strips', "`== ${what} from ${", "\"the 3DS games' walks\"", "'the item pictures'", '`== names in the menu languages from ${', "'== the indexes of the files with models'", '`Extra ${at + 1} of ${discExtras.length}: ${what}`', '`  made ${done} of ${total} walks`'],
    ['../scripts/3ds2pkx/walks.py', "'Read %d of %d walks'"]
  ]) for (const part of parts) assert.ok(source(file).includes(part), `${file}: ${part}`);
});

// a file a tool needs only late in a run would stop a player after minutes of work
test('every file the packaged scripts ask for is in the package', () => {
  const engine = path.join(BUILT, 'engine'), missing = [];
  for (const dir of ['src', 'switch-port', 'switch-port/lib']) for (const name of fs.readdirSync(path.join(engine, dir))) {
    if (!name.endsWith('.js')) continue;
    const text = fs.readFileSync(path.join(engine, dir, name), 'utf8');
    const wants = [...text.matchAll(/require\('(\.\.?\/[^']+)'\)/g)].map(m => path.join(engine, dir, m[1]));
    wants.push(...[...text.matchAll(/require\(path\.join\(SRC, '([^']+)'\)\)/g)].map(m => path.join(engine, 'src', m[1])));
    for (const want of wants) if (!['', '.js', '.json'].some(end => fs.existsSync(want + end))) missing.push(`${dir}/${name}: ${path.relative(engine, want)}`);
  }
  assert.deepEqual(missing, []);
});

test('the memory free on a Mac', () => {
  const { freeMemory } = require(path.join(APP, 'jobs.js'));
  const report = 'Mach Virtual Memory Statistics: (page size of 16384 bytes)\nPages free:                               1000.\nPages active:                           500000.\nPages purgeable:                            20.\nFile-backed pages:                      300000.\n';
  assert.equal(freeMemory('darwin', () => report), 16384 * 301020);
  assert.ok(freeMemory('darwin', () => { throw new Error('none'); }) > 0);
});

test('speed and time left', () => {
  const pace = new Pace();
  pace.add(0, 0, true); assert.equal(pace.left(100), null);
  pace.add(50, 5000, true); assert.equal(pace.rate(), 10); assert.equal(pace.left(100), 5);
  for (let s = 6; s <= 60; s++) pace.add(50 + (s - 5) * 100, s * 1000, true);
  assert.equal(Math.round(pace.rate()), 100);   // (the slow start is forgotten)
});

test('every text the window asks for is there', () => {
  const used = ['ui.js', 'main.js', 'progress.js', 'checks.js', 'jobs.js', 'index.html'].map(f => fs.readFileSync(path.join(APP, f), 'utf8')).join('\n');
  for (const [, key] of used.matchAll(/(?:\bt\(|key: |problem: |warning: |data-t=)['"](\w+)['"]/g)) assert.ok(texts.all[key], key);
});

test('the disc', t => {
  const at = folder(t);
  const disc = (id, { revision = 0, magic = true, size = 1459978240, game = checks.colosseumDisc } = {}) => {
    const head = Buffer.alloc(0x20); head.write(id, 'latin1'); head[7] = revision; if (magic) head.writeUInt32BE(0xc2339f3d, 0x1c);
    const file = path.join(at, 'disc.iso'); fs.writeFileSync(file, head); fs.truncateSync(file, size); return game(file);
  };
  assert.equal(disc('GC6E01').problem, undefined);
  const xd = { game: checks.xdDisc };
  assert.equal(disc('GXXE01', xd).problem, undefined);
  for (const [id, problem] of [['GXXP01', 'isoRegionXd'], ['GC6E01', 'isoColosseum'], ['GC6P01', 'isoColosseum'], ['GALE01', 'isoOther']]) assert.equal(disc(id, xd).problem, problem);
  for (const [made, problem] of [[disc('GC6E01', { size: 1e6 }), 'isoShort'], [disc('GC6E01', { revision: 1 }), 'isoRevision'], [disc('GC6P01'), 'isoRegion'], [disc('GXXE01'), 'isoXd'],
    [disc('GALE01'), 'isoOther'], [disc('RVZ\x01', { magic: false }), 'isoPacked'], [disc('PK\x03\x04', { magic: false }), 'archive'], [disc('hello!', { magic: false }), 'isoNot'],
    [checks.colosseumDisc(path.join(at, 'none')), 'cantOpen'], [checks.colosseumDisc(at), 'cantOpen']]) assert.equal(made.problem, problem);
});

// ---- whole runs of the textures, with small packs from a server here
function png(w, h, alpha) {
  const crc = b => { const out = Buffer.alloc(4); out.writeUInt32BE(zlib.crc32(b)); return out; };
  const chunk = (name, data) => { const body = Buffer.concat([Buffer.from(name, 'latin1'), data]), size = Buffer.alloc(4); size.writeUInt32BE(data.length); return Buffer.concat([size, body, crc(body)]); };
  const head = Buffer.alloc(13); head.writeUInt32BE(w, 0); head.writeUInt32BE(h, 4); head[8] = 8; head[9] = 6;
  const rows = Buffer.concat(Array.from({ length: h }, () => { const row = crypto.randomBytes(1 + w * 4); row[0] = 0; for (let x = 0; x < w; x++) row[4 + x * 4] = alpha; return row; }));
  return Buffer.concat([Buffer.from('\x89PNG\r\n\x1a\n', 'latin1'), chunk('IHDR', head), chunk('IDAT', zlib.deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]);
}
function zip(files) {
  const parts = [], index = []; let at = 0;
  for (const [name, data] of files) {
    const n = Buffer.from(name), local = Buffer.alloc(30), central = Buffer.alloc(46);
    local.writeUInt32LE(0x04034b50, 0); local.writeUInt32LE(zlib.crc32(data), 14); local.writeUInt32LE(data.length, 18); local.writeUInt32LE(data.length, 22); local.writeUInt16LE(n.length, 26);
    central.writeUInt32LE(0x02014b50, 0); local.copy(central, 16, 14, 28); central.writeUInt32LE(at, 42);
    parts.push(local, n, data); index.push(central, n); at += 30 + n.length + data.length;
  }
  const size = index.reduce((sum, b) => sum + b.length, 0), end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(files.length, 8); end.writeUInt16LE(files.length, 10); end.writeUInt32LE(size, 12); end.writeUInt32LE(at, 16);
  return Buffer.concat([...parts, ...index, end]);
}
const sha = data => crypto.createHash('sha256').update(data).digest('hex');
function pakNames(file) {
  const data = fs.readFileSync(file), end = data.length - 32, names = {};
  assert.equal(data.toString('latin1', end, end + 8), 'COLOPAK1');
  let at = Number(data.readBigUInt64LE(end + 8));
  for (let i = Number(data.readBigUInt64LE(end + 24)); i > 0; i--) {
    const n = data.readUInt32LE(at + 16), offset = Number(data.readBigUInt64LE(at));
    names[path.basename(data.toString('utf8', at + 20, at + 20 + n))] = data.subarray(offset, offset + Number(data.readBigUInt64LE(at + 8)));
    at += 20 + n;
  }
  return names;
}
async function setup(t, { broken } = {}) {
  const at = folder(t), app = path.join(at, 'app');
  fs.cpSync(APP, app, { recursive: true });
  fs.cpSync(path.join(BUILT, 'engine'), path.join(app, 'engine'), { recursive: true });
  const files = {}, state = { cut: 0, hang: false, asked: [] };
  const image = (name, w, alpha = 255) => [`mods/textures/xd-upscale-4x/${name}.png`, png(w, w, alpha)];
  files['/1.zip'] = zip([image('tex1_1', 256), image('tex1_2', 64, 128)]);
  files['/2.zip'] = zip([image('tex1_3', 64), image('tex1_out', 16)]);
  files['/fix.zip'] = zip([image('tex1_3', 32)]);
  const server = http.createServer((request, response) => {
    const data = files[request.url], from = Number(/bytes=(\d+)-/.exec(request.headers.range || '')?.[1] || 0);
    state.asked.push([request.url, from]);
    response.writeHead(from ? 206 : 200, { 'content-length': data.length - from });
    if (state.hang) return response.write(data.subarray(from, from + 1000));
    if (state.cut-- > 0) return response.write(data.subarray(from, from + 5000), () => response.destroy());
    response.end(data.subarray(from));
  });
  await new Promise(done => server.listen(0, '127.0.0.1', done));
  t.after(() => { server.closeAllConnections(); server.close(); });
  const pin = name => ({ url: `http://127.0.0.1:${server.address().port}/${name}`, sha256: broken === name ? 'f'.repeat(64) : sha(files['/' + name]), size: files['/' + name].length });
  fs.writeFileSync(path.join(app, 'engine', 'src', 'xd-texture-pack.json'), JSON.stringify({ version: '1', folder: 'xd-upscale-4x', sha256: pin('1.zip').sha256, parts: [pin('1.zip'), pin('2.zip')],
    size: files['/1.zip'].length + files['/2.zip'].length, unpacked: 1e6, leaveOut: ['tex1_out.png'], patch: { version: '1', ...pin('fix.zip') } }));
  const jobs = require(path.join(app, 'jobs.js')), bin = path.join(BUILT, 'bin');
  const events = [], out = path.join(at, 'Ausgabe für SD');
  const go = signal => jobs.run({ xd: true, out }, event => events.push(event), signal, { python: windows ? path.join(bin, 'python', 'python.exe') : path.join(bin, 'python', 'bin', 'python3'),
    texpak: path.join(bin, windows ? 'texpak.exe' : 'texpak'), node: process.execPath });
  return { go, events, out, state, jobs, app, pak: path.join(out, 'switch', 'orre-launcher', 'pokemon-xd', 'textures.pak') };
}

test('a pack in parts with fixes, over a connection that breaks', async t => {
  const { go, events, out, state, jobs, pak } = await setup(t);
  state.cut = 1;
  assert.deepEqual(await go(), { warnings: [] });
  assert.ok(state.asked.some(([url, from]) => url === '/1.zip' && from > 0), 'it went on where it broke off');
  const made = pakNames(pak);
  assert.deepEqual(Object.keys(made).sort(), ['tex1_1.dds', 'tex1_2.dds', 'tex1_3.dds']);
  assert.equal(made['tex1_3.dds'].readUInt32LE(16), 16);   // (the fixed 32-pixel image at half its size)
  assert.equal(made['tex1_1.dds'].toString('latin1', 84, 88), 'DXT1');
  assert.equal(made['tex1_2.dds'].toString('latin1', 84, 88), 'DX10');
  assert.deepEqual(events.filter(e => e.state === 'done').map(e => e.id), ['xd-download', 'xd-unpack', 'xd-pak']);
  assert.deepEqual(fs.readdirSync(out).sort(), ['sd-maker.json', 'switch'], 'no work files are left');
  // the second run has nothing to do; without its file it does it again
  events.length = 0; state.asked.length = 0;
  await go();
  assert.deepEqual([events.map(e => e.state), state.asked.length], [['there', 'there', 'there'], 0]);
  assert.equal(jobs.plan({ xd: true, out }).need, 0);
  fs.rmSync(pak);
  assert.equal(jobs.plan({ xd: true, out }).parts[0].made, false);
});

test('stopped, then gone on with', async t => {
  const { go, events, out, state, pak } = await setup(t);
  state.hang = true;
  const stop = new AbortController(), run = go(stop.signal);
  while (!state.asked.length) await new Promise(done => setTimeout(done, 20));
  setTimeout(() => stop.abort(), 300);
  await assert.rejects(run, error => error.stopped === true);
  if (!windows) assert.equal(execFileSync('ps', ['-eo', 'args'], { encoding: 'utf8' }).includes(path.join(out, 'work-files')), false, 'its tools are gone');
  assert.ok(!events.some(e => e.state === 'failed'));
  state.hang = false;
  await go();
  assert.equal(Object.keys(pakNames(pak)).length, 3);
});

test('a download that is not the right file', async t => {
  const { go, events, pak } = await setup(t, { broken: '2.zip' });
  await assert.rejects(go(), error => /SHA-256/.test(error.message) && error.step === 'xd-unpack');
  assert.equal(events.at(-1).state, 'failed');
  assert.ok(!fs.existsSync(pak));
});

// a sd-extras.js that only writes the files: what the step passes on, when it is made again
test('the extras, with and without XD and the 3DS game', async t => {
  const { events, out, jobs, app } = await setup(t);
  fs.writeFileSync(path.join(app, 'engine', 'switch-port', 'sd-extras.js'), `
    const fs = require('node:fs'), path = require('node:path'), a = process.argv, on = k => a.includes(k), to = path.join(a[a.indexOf('--sd') + 1], 'orre-launcher');
    fs.writeFileSync(path.join(process.cwd(), '..', 'args.json'), JSON.stringify(a.slice(2)));
    console.log('Extra 1 of 2: the first'); console.log('  made 1 of 5 walks'); console.log('Extra 2 of 2: the second');
    const { EXTRAS } = require(${JSON.stringify(path.join(app, 'jobs.js'))});
    for (const f of [...EXTRAS.files, ...(on('--xd') ? EXTRAS.xd : []), ...(on('--rom') ? EXTRAS.rom : [])]) { fs.mkdirSync(path.dirname(path.join(to, f)), { recursive: true }); fs.writeFileSync(path.join(to, f), ''); }`);
  const options = { extras: true, iso: 'c.iso', xdiso: '', rom: '', out }, use = { python: 'python3', texpak: 'texpak', node: process.execPath };
  const made = more => jobs.plan({ ...options, ...more }).parts[0].made;
  const args = () => JSON.parse(fs.readFileSync(path.join(out, 'args.json'), 'utf8'));
  await jobs.run(options, event => events.push(event), undefined, use);
  assert.deepEqual(args(), ['--colosseum', 'c.iso', '--sd', path.join(out, 'switch'), '--discs-only']);
  assert.deepEqual(events.filter(e => e.state === 'done').map(e => [e.id, e.done, e.total]), [['extras-discs', 2, 2]]);
  assert.deepEqual([made(), made({ xdiso: 'x.iso' })], [true, false], 'XD given later makes them again');
  await jobs.run({ ...options, xdiso: 'x.iso' }, () => {}, undefined, use);
  assert.ok(args().includes('--xd'));
  assert.deepEqual([made(), made({ xdiso: 'x.iso' })], [true, true]);
  fs.rmSync(path.join(out, 'switch', 'orre-launcher', 'colosseum', 'walks.bin'));
  assert.equal(made(), false);
  await jobs.run(options, () => {}, undefined, { ...use, bake: 'orre-bake' });
  assert.deepEqual(args().slice(4, 6), ['--bake', 'orre-bake'], 'the program for the first start\'s files goes along');
});

test('the walks of two kinds of models in one file', () => {
  const { joined } = require('../../walks-data.js'), { fileOf } = require('../../../src/walk-file.js');
  const a = fileOf(new Map([['00000000000000aa', Buffer.from('new')], ['f0000000000000bb', Buffer.from('mine')]])), b = fileOf(new Map([['00000000000000aa', Buffer.from('old')], ['00000000000000cc', Buffer.from('other')]]));
  assert.ok(joined(a, b).equals(fileOf(new Map([['00000000000000aa', Buffer.from('new')], ['00000000000000cc', Buffer.from('other')], ['f0000000000000bb', Buffer.from('mine')]]))));
});

// converters and a sd-extras.js that only write the files: which games and Pokémon each gets, and what is left behind
test('the models of a 3DS game and of Battle Revolution', async t => {
  const { events, out, jobs, app } = await setup(t), engine = path.join(app, 'engine');
  const calls = () => fs.readFileSync(path.join(out, 'calls.txt'), 'utf8').trim().split('\n').map(line => JSON.parse(line));
  for (const script of ['3ds2pkx', 'pbr2pkx']) {
    fs.mkdirSync(path.join(engine, 'scripts', script), { recursive: true });
    fs.writeFileSync(path.join(engine, 'scripts', script, 'remade.json'), '{"version":7}');
    fs.writeFileSync(path.join(engine, 'scripts', script, 'make_models.py'), `const fs = require('node:fs'), path = require('node:path'), a = process.argv.slice(2);
      fs.appendFileSync(path.join(process.cwd(), '..', 'calls.txt'), JSON.stringify(['${script}', a[0], a[2], a.at(-1)]) + '\\n');
      fs.mkdirSync(path.join(a[1], 'models'), { recursive: true }); fs.writeFileSync(path.join(a[1], 'models', 'mega-evolution.bin'), ''); console.log('Made 2 of 2 Pokémon');`);
  }
  fs.writeFileSync(path.join(engine, 'switch-port', 'sd-extras.js'), `const fs = require('node:fs'), path = require('node:path'), a = process.argv.slice(2), on = k => a.includes(k);
    fs.appendFileSync(path.join(process.cwd(), '..', 'calls.txt'), JSON.stringify(['sd-extras', ...a.filter(k => /^--(models|pbr|only|rom|looks|gen)/.test(k))]) + '\\n');
    const { MODELS, LOOKS } = require(${JSON.stringify(path.join(app, 'jobs.js'))}), to = path.join(a[a.indexOf('--sd') + 1], 'orre-launcher', 'generations');
    if (on('--models')) console.log('pkxstrip: 1/1'); if (on('--models') && !fs.existsSync(path.join(a[a.indexOf('--models') + 1], 'mega-evolution.bin'))) process.exit(1);
    for (const f of on('--pbr') ? LOOKS.pbr.files : on('--looks-only') ? LOOKS.own3ds.files : [MODELS.file, ...MODELS.more]) { fs.mkdirSync(path.dirname(path.join(to, f)), { recursive: true }); fs.writeFileSync(path.join(to, f), ''); console.log('  making ' + f + ' (1 of 1)'); }`);
  const own = require(path.join(app, 'checks.js'));
  own.pokemonRom = file => ({ productCode: 'CTR-P-A2BA', last: 807, name: file });
  own.wiiDisc = file => file === 'bad.iso' ? { problem: 'no' } : { gameId: 'RPBE01', name: file };
  const options = { models: true, own3ds: true, pbr: true, iso: 'c.iso', xdiso: '', rom: 'u.3ds', wii: 'w.iso', out };
  await jobs.run(options, event => events.push(event), undefined, { python: process.execPath, texpak: 'texpak', node: process.execPath });
  assert.deepEqual(calls(), [['3ds2pkx', 'u.3ds', '387', '807'], ['sd-extras', '--models', '--rom', '--only', '--generations-only'], ['3ds2pkx', 'u.3ds', '1', '386'],
    ['sd-extras', '--models', '--rom', '--looks-only'], ['pbr2pkx', 'w.iso', '1', '493'], ['sd-extras', '--pbr', '--rom', '--looks-only']]);
  assert.deepEqual(events.filter(e => e.state === 'done').map(e => e.id), ['models-make', 'models-strip', 'models-file', 'own3ds-make', 'own3ds-strip', 'own3ds-file', 'pbr-make', 'pbr-file']);
  assert.deepEqual(jobs.plan(options).parts.map(part => part.made), [true, true, true]);
  assert.deepEqual(jobs.plan({ ...options, wii: 'bad.iso' }).parts.map(part => part.made), [true, true, false]);
  assert.ok(!fs.existsSync(path.join(out, 'work-files')), 'no work files are left');
});
