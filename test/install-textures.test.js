'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const http = require('node:http');
const os = require('node:os');
const path = require('node:path');
const { spawn, spawnSync } = require('node:child_process');

const python = ['python3', 'python'].find(name => spawnSync(name, ['--version']).status === 0);
const SCRIPT = path.resolve(__dirname, '..', 'scripts', 'install-textures.py');

// A pack laid out as the release is: mods/textures/<folder>/tex1_*.png and a read-me beside them.
function pack(directory) {
  const file = path.join(directory, 'pack.zip');
  const code = `import zipfile, sys
with zipfile.ZipFile(sys.argv[1], 'w') as z:
    z.writestr('README-texture-pack.txt', 'read me')
    z.writestr('mods/', '')
    z.writestr('mods/textures/colo-upscale-4x/tex1_8x8_a_1.png', 'first' * 4000)
    z.writestr('mods/textures/colo-upscale-4x/tex1_8x8_b_1.png', 'second' * 4000)
`;
  assert.equal(spawnSync(python, ['-c', code, file]).status, 0);
  return fs.readFileSync(file);
}

function serve(t, handler) {
  const server = http.createServer(handler);
  t.after(() => server.close());
  return new Promise(resolve => server.listen(0, '127.0.0.1', () => resolve(`http://127.0.0.1:${server.address().port}/pack.zip`)));
}

function install(textures, url, bytes, sha256 = crypto.createHash('sha256').update(bytes).digest('hex')) {
  return new Promise(resolve => {
    const child = spawn(python, ['-I', SCRIPT, textures, url, sha256, String(bytes.length), 'colo-upscale-4x']);
    let output = '';
    child.stdout.on('data', chunk => { output += chunk; });
    child.stderr.on('data', chunk => { output += chunk; });
    child.on('close', code => resolve({ code, output }));
  });
}

const options = { skip: !python && 'Python is not installed.' };

test('the pack is downloaded, checked and unpacked, with its marker written last', options, async t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'colo textures-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const bytes = pack(directory);
  const url = await serve(t, (_request, response) => { response.setHeader('Content-Length', bytes.length); response.end(bytes); });
  const textures = path.join(directory, 'mods', 'textures');
  const { code, output } = await install(textures, url, bytes);
  assert.equal(code, 0, output);
  assert.match(output, /Installed 2 textures/);
  const folder = path.join(textures, 'colo-upscale-4x');
  assert.deepEqual(fs.readdirSync(folder).sort(), ['.release', 'tex1_8x8_a_1.png', 'tex1_8x8_b_1.png']);
  assert.equal(JSON.parse(fs.readFileSync(path.join(folder, '.release'), 'utf8')).sha256, crypto.createHash('sha256').update(bytes).digest('hex'));
  assert.deepEqual(fs.readdirSync(textures), ['colo-upscale-4x'], 'the download is gone');
});

test('a dropped download continues from where it stopped', options, async t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'colo textures-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const bytes = pack(directory);
  const ranges = [];
  const url = await serve(t, (request, response) => {
    const start = Number(request.headers.range?.match(/bytes=(\d+)-/)?.[1] || 0);
    ranges.push(start);
    response.writeHead(start ? 206 : 200, { 'Content-Length': bytes.length - start });
    if (ranges.length === 1) { response.write(bytes.subarray(0, 1000)); setTimeout(() => response.destroy(), 50); }
    else response.end(bytes.subarray(start));
  });
  const { code, output } = await install(path.join(directory, 'textures'), url, bytes);
  assert.equal(code, 0, output);
  assert.equal(ranges[1], 1000);
  assert.match(output, /Installed 2 textures/);
});

test('a pack that fails its checksum installs nothing', options, async t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'colo textures-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const bytes = pack(directory);
  const url = await serve(t, (_request, response) => { response.setHeader('Content-Length', bytes.length); response.end(bytes); });
  const textures = path.join(directory, 'textures');
  const { code, output } = await install(textures, url, bytes, 'a'.repeat(64));
  assert.notEqual(code, 0);
  assert.match(output, /SHA-256/);
  assert.deepEqual(fs.readdirSync(textures), []);
});

test("a stopped download of an earlier pack is deleted, and this pack's own is kept", options, async t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'colo textures-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const bytes = pack(directory);
  const sha256 = crypto.createHash('sha256').update(bytes).digest('hex');
  const ranges = [];
  const url = await serve(t, (request, response) => {
    const start = Number(request.headers.range?.match(/bytes=(\d+)-/)?.[1] || 0);
    ranges.push(start);
    response.writeHead(start ? 206 : 200, { 'Content-Length': bytes.length - start });
    response.end(bytes.subarray(start));
  });
  const textures = path.join(directory, 'textures');
  fs.mkdirSync(textures);
  fs.writeFileSync(path.join(textures, 'pack-0ed26c9bd525.zip.part'), 'an earlier pack, stopped');
  fs.writeFileSync(path.join(textures, `pack-${sha256.slice(0, 12)}.zip.part`), bytes.subarray(0, 1000));
  fs.writeFileSync(path.join(textures, 'notes.txt'), 'the player\'s');
  const { code, output } = await install(textures, url, bytes, sha256);
  assert.equal(code, 0, output);
  assert.deepEqual(ranges, [1000], 'this pack continued from its own part');
  assert.deepEqual(fs.readdirSync(textures).sort(), ['colo-upscale-4x', 'notes.txt']);
});

// A pack in two zips (XD's): each part is one zip of the same layout, holding some of the textures.
function packParts(directory, folder) {
  const code = `import zipfile, sys
for n, (path, names) in enumerate(((sys.argv[1], 'ab'), (sys.argv[2], 'cde'))):
    with zipfile.ZipFile(path, 'w') as z:
        if n == 0: z.writestr('README-texture-pack.txt', 'read me')
        z.writestr('mods/textures/${folder}/', '')
        for name in names: z.writestr('mods/textures/${folder}/tex1_8x8_%s_1.png' % name, name * 5000)
`;
  const files = [path.join(directory, 'part1.zip'), path.join(directory, 'part2.zip')];
  assert.equal(spawnSync(python, ['-c', code, ...files]).status, 0);
  return files.map(file => fs.readFileSync(file));
}

test('a pack in two parts downloads both, checks each and unpacks them into one folder', options, async t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'colo textures-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const parts = packParts(directory, 'xd-upscale-4x');
  const hash = bytes => crypto.createHash('sha256').update(bytes).digest('hex');
  const base = await serve(t, (request, response) => {
    const bytes = parts[request.url.includes('part2') ? 1 : 0];
    response.setHeader('Content-Length', bytes.length); response.end(bytes);
  });
  const urls = [base.replace('pack.zip', 'part1.zip'), base.replace('pack.zip', 'part2.zip')];
  const textures = path.join(directory, 'mods', 'textures');
  const run = shaSecond => new Promise(resolve => {
    const child = spawn(python, ['-I', SCRIPT, textures, urls[0], hash(parts[0]), String(parts[0].length), 'xd-upscale-4x',
      urls[1], shaSecond, String(parts[1].length)]);
    let output = '';
    child.stdout.on('data', chunk => { output += chunk; });
    child.stderr.on('data', chunk => { output += chunk; });
    child.on('close', code => resolve({ code, output }));
  });
  const bad = await run('b'.repeat(64));
  assert.notEqual(bad.code, 0, 'a part that fails its check installs nothing');
  assert.match(bad.output, /SHA-256/);
  assert.equal(fs.existsSync(path.join(textures, 'xd-upscale-4x')), false);
  const { code, output } = await run(hash(parts[1]));
  assert.equal(code, 0, output);
  assert.match(output, /Installed 5 textures/);
  const total = parts[0].length + parts[1].length;
  assert.match(output, new RegExp(`Texture download: ${total}/${total} bytes`), 'progress counts both parts');
  const folder = path.join(textures, 'xd-upscale-4x');
  assert.deepEqual(fs.readdirSync(folder).sort(), ['.release', ...'abcde'.split('').map(n => `tex1_8x8_${n}_1.png`)]);
  assert.equal(JSON.parse(fs.readFileSync(path.join(folder, '.release'), 'utf8')).sha256, hash(parts[0]), 'the first part names the pack');
  assert.deepEqual(fs.readdirSync(textures), ['xd-upscale-4x'], 'both downloads are gone');
});

// A patch: fixed images published after the pack, one zip of the same layout.
function patchZip(directory) {
  const file = path.join(directory, 'patch.zip');
  const code = `import zipfile, sys
with zipfile.ZipFile(sys.argv[1], 'w') as z:
    z.writestr('README-texture-patch.txt', 'read me')
    z.writestr('mods/textures/colo-upscale-4x/tex1_8x8_b_1.png', 'fixed' * 4000)
`;
  assert.equal(spawnSync(python, ['-c', code, file]).status, 0);
  return fs.readFileSync(file);
}

function installWithPatch(textures, urls, bytes, patchBytes) {
  const hash = b => crypto.createHash('sha256').update(b).digest('hex');
  return new Promise(resolve => {
    const child = spawn(python, ['-I', SCRIPT, textures, urls.pack, hash(bytes), String(bytes.length), 'colo-upscale-4x',
      '--patch', urls.patch, hash(patchBytes), String(patchBytes.length)]);
    let output = '';
    child.stdout.on('data', chunk => { output += chunk; });
    child.stderr.on('data', chunk => { output += chunk; });
    child.on('close', code => resolve({ code, output }));
  });
}

test('a patch of fixed images: only it downloads over an installed pack, and a new setup gets the pack and it', options, async t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'colo textures-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const bytes = pack(directory), patchBytes = patchZip(directory);
  const hash = b => crypto.createHash('sha256').update(b).digest('hex');
  const asked = [];
  const base = await serve(t, (request, response) => {
    asked.push(request.url);
    const body = request.url.includes('patch') ? patchBytes : bytes;
    response.setHeader('Content-Length', body.length); response.end(body);
  });
  const urls = { pack: base, patch: base.replace('pack.zip', 'patch.zip') };
  const textures = path.join(directory, 'mods', 'textures'), folder = path.join(textures, 'colo-upscale-4x');
  // the pack as an earlier launcher installed it, with a file of the player's own beside it
  assert.equal((await install(textures, urls.pack, bytes)).code, 0);
  fs.writeFileSync(path.join(folder, 'tex1_8x8_c_1.png'), 'kept');
  const elsewhere = path.join(directory, 'linked.png');   // a pack image hard-linked elsewhere is replaced, not written through
  fs.linkSync(path.join(folder, 'tex1_8x8_b_1.png'), elsewhere);
  asked.length = 0;
  let { code, output } = await installWithPatch(textures, urls, bytes, patchBytes);
  assert.equal(code, 0, output);
  assert.deepEqual(asked, ['/patch.zip'], 'only the patch downloads');
  assert.match(output, new RegExp(`Texture download: ${patchBytes.length}/${patchBytes.length} bytes`));
  assert.equal(fs.readFileSync(path.join(folder, 'tex1_8x8_b_1.png'), 'utf8'), 'fixed'.repeat(4000));
  assert.equal(fs.readFileSync(path.join(folder, 'tex1_8x8_a_1.png'), 'utf8'), 'first'.repeat(4000), 'the rest of the pack stays');
  assert.equal(fs.existsSync(path.join(folder, 'tex1_8x8_c_1.png')), true);
  assert.equal(fs.readFileSync(elsewhere, 'utf8'), 'second'.repeat(4000));
  assert.match(output, /Installed 1 fixed textures/);
  assert.deepEqual(JSON.parse(fs.readFileSync(path.join(folder, '.release'), 'utf8')), { sha256: hash(bytes), patch: hash(patchBytes) });
  assert.deepEqual(fs.readdirSync(textures), ['colo-upscale-4x'], 'the download is gone');
  // a new setup: the pack, then the patch over it
  fs.rmSync(textures, { recursive: true, force: true });
  asked.length = 0;
  ({ code, output } = await installWithPatch(textures, urls, bytes, patchBytes));
  assert.equal(code, 0, output);
  assert.deepEqual(asked.sort(), ['/pack.zip', '/patch.zip']);
  assert.deepEqual(fs.readdirSync(folder).sort(), ['.release', 'tex1_8x8_a_1.png', 'tex1_8x8_b_1.png']);
  assert.equal(fs.readFileSync(path.join(folder, 'tex1_8x8_b_1.png'), 'utf8'), 'fixed'.repeat(4000), 'the patch\'s image wins');
  assert.deepEqual(JSON.parse(fs.readFileSync(path.join(folder, '.release'), 'utf8')), { sha256: hash(bytes), patch: hash(patchBytes) });
});

test('a patch that fails its checksum leaves the installed pack as it was', options, async t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'colo textures-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  const bytes = pack(directory), patchBytes = patchZip(directory);
  const base = await serve(t, (request, response) => {
    const body = request.url.includes('patch') ? Buffer.from('not the patch') : bytes;
    response.setHeader('Content-Length', body.length); response.end(body);
  });
  const urls = { pack: base, patch: base.replace('pack.zip', 'patch.zip') };
  const textures = path.join(directory, 'mods', 'textures'), folder = path.join(textures, 'colo-upscale-4x');
  assert.equal((await install(textures, urls.pack, bytes)).code, 0);
  const marker = fs.readFileSync(path.join(folder, '.release'), 'utf8');
  const { code, output } = await new Promise(resolve => {
    const child = spawn(python, ['-I', SCRIPT, textures, urls.pack, crypto.createHash('sha256').update(bytes).digest('hex'), String(bytes.length),
      'colo-upscale-4x', '--patch', urls.patch, crypto.createHash('sha256').update(patchBytes).digest('hex'), '13']);
    let text = '';
    child.stdout.on('data', chunk => { text += chunk; });
    child.stderr.on('data', chunk => { text += chunk; });
    child.on('close', status => resolve({ code: status, output: text }));
  });
  assert.notEqual(code, 0);
  assert.match(output, /SHA-256/);
  assert.equal(fs.readFileSync(path.join(folder, '.release'), 'utf8'), marker, 'still the pack, without the patch');
  assert.equal(fs.readFileSync(path.join(folder, 'tex1_8x8_b_1.png'), 'utf8'), 'second'.repeat(4000));
});

// Smart App Control refused Python's unicodedata module (player report, Windows 11 in Spanish): urllib still imported,
// and the download failed only once connecting, with "LookupError: unknown encoding: idna". The script now loads what
// downloading needs first and says what blocked it.
test('a module Windows refuses to load is told before downloading, not as an unknown encoding', options, () => {
  const refuse = `import sys, runpy
class Refuse:
    def find_spec(self, name, path=None, target=None):
        if name == 'unicodedata':
            raise ImportError('DLL load failed while importing unicodedata: An Application Control policy has blocked this file.', name=name)
sys.modules.pop('unicodedata', None)
sys.meta_path.insert(0, Refuse())
sys.argv = sys.argv[1:]
runpy.run_path(sys.argv[0], run_name='__main__')
`;
  const result = spawnSync(python, ['-I', '-c', refuse, SCRIPT, os.tmpdir(), 'http://127.0.0.1:9/pack.zip', '0'.repeat(64), '1', 'colo-upscale-4x'],
    { encoding: 'utf8' });
  assert.equal(result.status, 1, result.stderr);
  assert.match(result.stderr, /Python failed to load its unicodedata module, which the HD texture download needs \(DLL load failed while importing unicodedata: An Application Control policy has blocked this file\.\)/);
  assert.match(result.stderr, /Smart App Control/);
  assert.doesNotMatch(result.stderr + result.stdout, /Checking HD texture download|unknown encoding/);
  const { failureReason } = require('../src/progress');
  assert.match(failureReason(result.stderr.split('\n')), /^Python failed to load its unicodedata module/);
});
