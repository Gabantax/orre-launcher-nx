'use strict';
// The work itself, without a window (main.js shows it, test/ runs it): each step runs one of the port's own tools and
// says what it is doing. Nothing is made by code of its own here:
//   HD textures   scripts/install-textures.py downloads, checks and unpacks the pack, tools/texpak makes textures.pak
//   3DS models    scripts/3ds2pkx/make_models.py makes them from the player's ROM, sd-extras.js has tools/pkxstrip redraw
//                 them as longer strips and puts them into the generations files; with the ROM it also makes the walks of the
//                 Pokémon that follows the player, the items' pictures and the names in the other languages
//   Own models    for the games' own Pokémon, from the same 3DS game, or with generation 4's from Battle Revolution (pbr2pkx/make_models.py)
//   Extras        sd-extras.js --discs-only makes what the discs alone give: the Story editor's and the Pokémon editor's
//                 data, the heroes' models, the Pokédex's walks, the pronouns' dialogue; with the ROM the names too.
//                 bin/orre-bake (launcher/export) makes what the console otherwise does at its first start
//
// <folder>/switch/orre-launcher/...   what goes onto the SD card, laid out as it is there
// <folder>/work-files/                downloads and half-made files. A stopped run goes on from them; each is deleted
//                                     once its result is there.
// <folder>/sd-maker.json              which pack and which ROM the results were made from: made ones aren't made again
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const tls = require('node:tls');
const crypto = require('node:crypto');
const { execFileSync, spawn, spawnSync } = require('node:child_process');
const { StringDecoder } = require('node:string_decoder');
const { read, Pace } = require('./progress');
const checks = require('./checks');

const ENGINE = path.join(__dirname, 'engine');
const SRC = path.join(ENGINE, 'src');
const GB = 1e9;
const PACKS = {
  colosseum: { json: 'texture-pack.json', to: 'colosseum', result: 0.44 * GB },
  xd: { json: 'xd-texture-pack.json', to: 'pokemon-xd', result: 0.83 * GB }
};
// Room for the models: the converter's, the redrawn ones and the generations files
const MODELS = { peak: 2.8 * GB, result: 1 * GB, file: 'rules7-pokemon4-pokemon6-pokemon7.bin', more: ['pokemon-walks.bin', 'item-pictures.bin', 'names/de.txt'] };
// The models to choose for the games' own Pokémon: the 3DS ones, and Battle Revolution's (with generation 4's), each a file
const OWN = 386;   // (generation 3's last)
const LOOKS = {
  own3ds: { peak: 2.5 * GB, result: 0.45 * GB, files: ['own-3ds.bin'] },
  pbr: { peak: 9 * GB, result: 0.6 * GB, files: ['own-pbr.bin', 'gen4-pbr.bin'] }   // (the whole disc is unpacked for a while)
};
const EXTRAS = { peak: 0.25 * GB, result: 0.1 * GB,
  files: ['colosseum/story/data.txt', 'battle/data.txt', 'colosseum/hero-snag/made.json', 'colosseum/hero-vehicles/made.json', 'colosseum/walks.bin', 'pronouns/colosseum/she/text.txt',
    'colosseum/cache/title-models.bin', 'colosseum/cache/title-music-30.bin', 'colosseum/cache/launcher-art.bin'],
  xd: ['pokemon-xd/story/data.txt', 'pokemon-xd/hero-field/made.json', 'pokemon-xd/hero-vehicles/made.json', 'pokemon-xd/walks.bin', 'pronouns/xd/she/text.txt', 'pokemon-xd/cache/title-models.bin', 'pokemon-xd/cache/launcher-art.bin'],
  rom: ['generations/names/de.txt'] };
const FIRST_LATER = 387;   // (generation 4's first; the earlier ones' other forms come by themselves: make_models.py)

const windows = process.platform === 'win32';
const download = game => { const p = pack(game); return p.size + (p.patch?.size || 0); };   // bytes
const usumRom = () => require(path.join(SRC, 'usum-rom.js'));
const pbrDisc = () => require(path.join(SRC, 'pbr-disc.js'));
const pack = game => JSON.parse(fs.readFileSync(path.join(SRC, PACKS[game].json), 'utf8'));
const cardFolder = out => path.join(out, 'switch', 'orre-launcher');
const workFolder = out => path.join(out, 'work-files');
const stateFile = out => path.join(out, 'sd-maker.json');
const pakFile = (out, game) => path.join(cardFolder(out), PACKS[game].to, 'textures.pak');

function readState(out) { try { return JSON.parse(fs.readFileSync(stateFile(out), 'utf8')) || {}; } catch { return {}; } }
function writeState(out, change) {
  fs.writeFileSync(stateFile(out), JSON.stringify({ ...readState(out), ...change }, null, 2) + '\n');
}

const packTag = game => { const p = pack(game); return `${p.version} ${p.sha256.slice(0, 12)} ${p.patch ? p.patch.sha256.slice(0, 12) : ''}`.trim(); };
const modelsTag = rom => `${rom.productCode} ${JSON.parse(fs.readFileSync(path.join(ENGINE, 'scripts', '3ds2pkx', 'remade.json'), 'utf8')).version}`;

const pbrTag = disc => `${disc.gameId} ${JSON.parse(fs.readFileSync(path.join(ENGINE, 'scripts', 'pbr2pkx', 'remade.json'), 'utf8')).version ?? ''}`.trim();

// The extras take minutes, so another version of what makes them makes them again
let extrasVersion = null;
function extrasTag() {
  if (extrasVersion) return extrasVersion;
  const hash = crypto.createHash('sha256');
  for (const dir of [path.join(ENGINE, 'switch-port'), SRC, path.join(SRC, 'generations')])
    for (const name of fs.readdirSync(dir).sort()) if (/\.(js|json|py)$/.test(name)) hash.update(name).update(fs.readFileSync(path.join(dir, name)));
  const { bake } = programs();
  if (fs.existsSync(bake)) hash.update(fs.readFileSync(bake));
  return (extrasVersion = hash.digest('hex').slice(0, 16));
}
const extrasFiles = options => [...EXTRAS.files, ...(options.xdiso ? EXTRAS.xd : []), ...(options.rom ? EXTRAS.rom : [])];

// Whether a result is there already, made from the same pack or ROM
function made(out, what, rom, options = {}) {
  const state = readState(out);
  if (what === 'extras') {   // (made with a file that isn't given now: they stay)
    const e = state.extras;
    return Boolean(e && e.version === extrasTag() && (!options.xdiso || e.xd) && (!options.rom || (rom && !rom.problem && e.rom === rom.productCode)) && extrasFiles(options).every(file => fs.existsSync(path.join(cardFolder(out), file))));
  }
  if (LOOKS[what]) {
    if (!LOOKS[what].files.every(file => fs.existsSync(path.join(cardFolder(out), 'generations', file)))) return false;
    if (what === 'own3ds') return Boolean(rom && !rom.problem && state.own3ds === modelsTag(rom));
    const disc = options.wii ? checks.wiiDisc(options.wii, pbrDisc()) : { problem: true };
    return !disc.problem && state.pbr === pbrTag(disc);
  }
  if (what === 'models') return Boolean(rom && !rom.problem && state.models === modelsTag(rom) && [MODELS.file, ...MODELS.more].every(file => fs.existsSync(path.join(cardFolder(out), 'generations', file))));
  return state[what] === packTag(what) && fs.existsSync(pakFile(out, what));
}

// What a run is: { parts: [{ what, made }], steps: [{ id, what, step }], need: bytes that must be free }
function plan(options) {
  const rom = (options.models || options.own3ds || options.extras) && options.rom ? checks.pokemonRom(options.rom, usumRom()) : null;
  const parts = ['colosseum', 'xd', 'models', 'own3ds', 'pbr', 'extras'].filter(what => options[what]).map(what => ({ what, made: made(options.out, what, rom, options) }));
  const steps = parts.flatMap(({ what }) => ({ models: ['make', 'strip', 'file'], own3ds: ['make', 'strip', 'file'], pbr: ['make', 'file'], extras: ['discs'] }[what] || ['download', 'unpack', 'pak']).map(step => ({ id: `${what}-${step}`, what, step })));
  let need = 0, results = 0;
  for (const { what, made: there } of parts) {
    if (there) continue;
    const p = PACKS[what] ? pack(what) : null, own = LOOKS[what] || (what === 'extras' ? EXTRAS : MODELS), fixes = p?.patch?.size || 0;
    need = Math.max(need, results + (p ? p.size + fixes + p.unpacked : own.peak));
    results += p ? PACKS[what].result : own.result;
  }
  need = Math.max(need, results);
  if (need) need = Math.max(0, need - checks.folderSize(workFolder(options.out))) + 0.3 * GB;   // (what a stopped run left is there already)
  return { parts, steps, need };
}

// The programs that come with the app (build.py puts them there); the tests may give their own
function programs() {
  const at = path.join(__dirname, 'bin'), exe = windows ? '.exe' : '';
  return { python: windows ? path.join(at, 'python', 'python.exe') : path.join(at, 'python', 'bin', 'python3'), texpak: path.join(at, 'texpak' + exe), bake: path.join(at, 'orre-bake' + exe), node: process.execPath };
}

class Stopped extends Error { constructor() { super('stopped'); this.stopped = true; } }
class ToolFailed extends Error { constructor(tool, code, last) { super(last || `${tool} ended with ${code}`); this.tool = tool; this.code = code; } }

// The memory free now. A Mac's os.freemem() leaves out the files it only keeps until something wants the room, often nearly
// all of it: there it's vm_stat's free, file-backed and purgeable pages (the launcher's port.js availableMemory)
function freeMemory(platform = process.platform, report = () => execFileSync('/usr/bin/vm_stat', { encoding: 'utf8', timeout: 5000 })) {
  if (platform !== 'darwin') return os.freemem();
  try {
    const text = report(), pages = name => Number(new RegExp(`^${name}: +(\\d+)\\.`, 'm').exec(text)?.[1] || 0);
    return Number(/page size of (\d+) bytes/.exec(text)[1]) * (pages('Pages free') + pages('File-backed pages') + pages('Pages purgeable')) || os.freemem();
  } catch { return os.freemem(); }
}

// A tool and everything it started
function killTree(child) {
  if (child.exitCode !== null || child.signalCode !== null) return;
  if (windows) spawnSync('taskkill', ['/pid', String(child.pid), '/T', '/F'], { windowsHide: true });
  else try { process.kill(-child.pid, 'SIGKILL'); } catch { child.kill('SIGKILL'); }
}

// Runs one tool; onLine gets each line it prints. Resolves with its last lines.
function tool(file, args, { cwd, env, signal, onLine }) {
  return new Promise((resolve, reject) => {
    if (signal?.aborted) return reject(new Stopped());
    const child = spawn(file, args, { cwd, env, windowsHide: true, detached: !windows, stdio: ['ignore', 'pipe', 'pipe'] });
    try { os.setPriority(child.pid, os.constants.priority.PRIORITY_BELOW_NORMAL); } catch { /* it runs at the usual one */ }
    const last = [];
    const stop = () => killTree(child);
    signal?.addEventListener('abort', stop, { once: true });
    for (const stream of [child.stdout, child.stderr]) {
      const decoder = new StringDecoder('utf8');
      let rest = '';
      const take = (text, end) => {
        const lines = (rest + text).split(/\r\n|\n|\r/);
        rest = end ? '' : lines.pop();
        for (const line of lines) if (line.trim()) { last.push(line); if (last.length > 40) last.shift(); onLine(line); }
      };
      stream.on('data', data => take(decoder.write(data)));
      stream.on('end', () => take(decoder.end() + '\n', true));
    }
    child.once('error', error => { signal?.removeEventListener('abort', stop); reject(new ToolFailed(path.basename(file), error.code, error.message)); });
    child.once('close', (code, by) => {
      signal?.removeEventListener('abort', stop);
      if (signal?.aborted) reject(new Stopped());
      else if (code === 0) resolve(last);
      else reject(new ToolFailed(path.basename(file), code ?? by, last[last.length - 1]));
    });
  });
}

// options: { colosseum, xd, models, own3ds, pbr, extras: what to make; iso, xdiso (may be ''), rom, wii (Battle Revolution), out; numbers: the Pokémon (all later ones when not given) }
// report(event): { type: 'step', id, state: 'run'|'done'|'there'|'warn'|'failed', key, vars, item, done, total, bytes, rate, left }
//                { type: 'log', text }
// Resolves with { warnings }, rejects with Stopped or the failure ({ step: its id }).
async function run(options, report, signal, use = programs()) {
  const { out } = options;
  const work = workFolder(out);
  const { parts } = plan(options);
  fs.mkdirSync(work, { recursive: true });
  // the certificates Python checks HTTPS by: a Linux it doesn't know keeps them elsewhere, so Node's own go along
  const certificates = path.join(work, 'certificates.pem');
  fs.writeFileSync(certificates, tls.rootCertificates.join('\n') + '\n');
  const env = { ...process.env, PYTHON: use.python, PYTHONUTF8: '1', PYTHONUNBUFFERED: '1', PYTHONDONTWRITEBYTECODE: '1', SSL_CERT_FILE: certificates, ELECTRON_RUN_AS_NODE: '1' };
  for (const name of ['PYTHONHOME', 'PYTHONPATH', 'NODE_OPTIONS', 'GAMECUBE_ADDON', 'KEEP_MODELS']) delete env[name];
  // as many Pokémon at once as the launcher makes (port.js converterJobs): by cores and by the memory free now
  env.USUM2PKX_JOBS = String(Math.max(1, Math.min(os.cpus().length || 1, 16, Math.floor(freeMemory() * 0.8 / (600 * 1024 ** 2)))));
  env.PBR2PKX_JOBS = env.USUM2PKX_JOBS;
  env.WALKS_JOBS = env.USUM2PKX_JOBS;   // (walks.py, walk-pool.js)

  const warnings = [];
  let now = null, pace = null;   // the step running, as last reported
  const log = text => report({ type: 'log', text });
  const say = change => { Object.assign(now, change); report({ type: 'step', state: 'run', ...now }); };
  const begin = id => { now = { id, vars: {} }; pace = new Pace(); say({}); };
  const end = (state = 'done') => { if (now) report({ type: 'step', ...now, state, ...(state === 'done' && now.total ? { done: now.total } : {}) }); now = null; };
  // the steps of `what`, in order, as its tools' lines name them; a line of an earlier step changes nothing
  const follow = (what, order) => line => {
    log(line);
    const seen = read(line);
    if (!seen) return;
    const at = order.indexOf(seen.step), current = now ? order.indexOf(now.id.slice(what.length + 1)) : -1;
    if (at < 0 || at < current) return;
    if (at > current) { end(); begin(`${what}-${seen.step}`); }
    if (seen.problem) return warnings.push({ key: 'imageUnreadable', vars: { file: seen.problem } });
    const change = {};
    for (const key of ['key', 'item', 'total', 'done', 'bytes']) if (seen[key] !== undefined) change[key] = seen[key];
    if (seen.vars) change.vars = { ...now.vars, ...seen.vars };
    if (seen.key && seen.done === undefined) Object.assign(change, { done: undefined, total: undefined, rate: 0, left: null });   // (how far isn't known now)
    if (seen.done !== undefined) {
      pace.add(seen.done, Date.now(), seen.bytes);
      // (the time left of things made only from a tenth on: the Pokémon with most forms come first, and it would say far too long)
      const total = change.total ?? now.total;
      Object.assign(change, { rate: pace.rate(), left: seen.bytes || seen.done >= total / 10 ? pace.left(total) : null });
    }
    say(change);
  };

  async function textures(game) {
    const p = pack(game), root = path.join(work, `textures-${game}`);
    const files = p.parts || [p];
    begin(`${game}-download`);
    say({ key: 'connecting' });
    await tool(use.python, [path.join(ENGINE, 'scripts', 'install-textures.py'), root, files[0].url, files[0].sha256, String(files[0].size), p.folder,
      ...files.slice(1).flatMap(each => [each.url, each.sha256, String(each.size)]),
      ...(p.patch ? ['--patch', p.patch.url, p.patch.sha256, String(p.patch.size)] : [])], { cwd: work, env, signal, onLine: follow(game, ['download', 'unpack']) });
    end();
    // from the work folder with relative names: texpak on Windows takes its arguments in the old code page
    begin(`${game}-pak`);
    say({ key: 'converting' });
    const half = `${game}.pak.part`, names = `${game}-leave-out.txt`;
    fs.writeFileSync(path.join(work, names), (p.leaveOut || []).join('\n') + '\n');
    await tool(use.texpak, [`textures-${game}/${p.folder}`, half, '--leave-out', names], { cwd: work, env, signal, onLine: follow(game, ['pak']) });
    if (!now.total) throw new ToolFailed('texpak', 0, 'no images in the texture pack');
    const to = pakFile(out, game);
    fs.mkdirSync(path.dirname(to), { recursive: true });
    fs.renameSync(path.join(work, half), to);
    writeState(out, { [game]: packTag(game) });
    end();
    fs.rmSync(root, { recursive: true, force: true, maxRetries: 5 });
    fs.rmSync(path.join(work, names), { force: true });
  }

  // The launcher's converter: `script` makes `numbers`' models from the player's game into `making`
  async function convert(what, script, game, making, numbers, whole) {
    begin(`${what}-make`);
    say({ key: 'toolsPrepare' });
    try {
      await tool(use.python, [path.join(ENGINE, 'scripts', script, 'make_models.py'), game, making, ...numbers.map(String)], { cwd: work, env, signal, onLine: follow(what, ['make']) });
      if (!whole()) throw new ToolFailed('make_models.py', 0, 'models are missing');
      end();
    } catch (error) {
      // a few Pokémon it couldn't make (a damaged place in the ROM) play as their stand-ins; anything else ends the run
      const few = /^(\d+) Pokémon couldn't be made \((.*?)\)/.exec(error.message || '');
      if (error.stopped || !few || Number(few[1]) >= numbers.length / 2 || !whole()) throw error;
      warnings.push({ key: 'pokemonMissing', vars: { count: Number(few[1]), list: few[2] } });
      end('warn');
    }
  }
  const sdExtras = (what, order, ...args) => tool(use.node, [path.join(ENGINE, 'switch-port', 'sd-extras.js'), '--colosseum', options.iso, ...(options.xdiso ? ['--xd', options.xdiso] : []), '--sd', path.join(out, 'switch'),
    ...(use.bake ? ['--bake', use.bake] : []), ...args], { cwd: work, env, signal, onLine: follow(what, order) });
  const written = files => { for (const file of files) if (!fs.existsSync(path.join(cardFolder(out), 'generations', file))) throw new ToolFailed('sd-extras.js', 0, `${file} is missing`); };
  const range = (from, to) => Array.from({ length: to - from + 1 }, (_, i) => from + i);
  const gone = dir => fs.rmSync(dir, { recursive: true, force: true, maxRetries: 5 });

  // The later Pokémon's (`models`) or the games' own ones' (`own3ds`). Both have the forms: the folder stays for the second.
  async function models3ds(what) {
    const rom = checks.pokemonRom(options.rom, usumRom()), later = what === 'models';
    // a folder of its own for each ROM: Sun and Moon have fewer
    const making = path.join(work, 'models', rom.productCode), strips = path.join(work, 'strips'), folder = path.join(making, 'models');
    await convert(what, '3ds2pkx', options.rom, making, options.numbers || (later ? range(FIRST_LATER, rom.last) : range(1, OWN)), () => fs.existsSync(path.join(folder, 'mega-evolution.bin')));
    begin(`${what}-strip`);
    say({ key: 'readingDisc' });
    await sdExtras(what, ['strip', 'file'], '--models', folder, '--strips', strips, '--rom', options.rom, ...(later ? ['--only', MODELS.file, '--generations-only'] : ['--looks-only']));
    written(later ? [MODELS.file, ...MODELS.more] : LOOKS.own3ds.files);
    writeState(out, { [what]: modelsTag(rom) });
    end();
    if (later && parts.some(one => one.what === 'own3ds' && !one.made)) return;
    gone(path.join(work, 'models'));
    gone(strips);
  }

  async function pbr() {
    const disc = checks.wiiDisc(options.wii, pbrDisc()), making = path.join(work, 'battle-revolution'), folder = path.join(making, 'models');
    await convert('pbr', 'pbr2pkx', options.wii, making, options.numbers || range(1, 493), () => fs.existsSync(folder));
    begin('pbr-file');
    say({ key: 'readingDisc' });
    await sdExtras('pbr', ['file'], '--pbr', folder, ...(options.rom ? ['--rom', options.rom] : []), '--looks-only');
    written(LOOKS.pbr.files);
    writeState(out, { pbr: pbrTag(disc) });
    end();
    gone(making);
  }

  async function extras() {
    begin('extras-discs');
    say({ key: 'readingDisc' });
    const rom = options.rom ? checks.pokemonRom(options.rom, usumRom()) : null;
    await sdExtras('extras', ['discs'], ...(rom ? ['--rom', options.rom] : []), '--discs-only');
    for (const file of extrasFiles(options)) if (!fs.existsSync(path.join(cardFolder(out), file))) throw new ToolFailed('sd-extras.js', 0, `${file} is missing`);
    writeState(out, { extras: { version: extrasTag(), xd: Boolean(options.xdiso), rom: rom?.productCode || '' } });
    end();
  }

  try {
    for (const { what, made: there } of parts) {
      if (there) { for (const step of plan({ ...options, colosseum: false, xd: false, models: false, own3ds: false, pbr: false, extras: false, [what]: true }).steps) report({ type: 'step', id: step.id, state: 'there' }); continue; }
      await (PACKS[what] ? textures(what) : { models: models3ds, own3ds: models3ds, pbr, extras }[what](what));
    }
  } catch (error) {
    if (now) error.step = now.id;
    if (!error.stopped) end('failed');
    throw error;
  }
  fs.rmSync(certificates, { force: true });
  try { fs.rmdirSync(work); } catch { /* a stopped download of something not chosen this time stays */ }
  return { warnings };
}

module.exports = { run, plan, made, download, programs, cardFolder, workFolder, freeMemory, PACKS, MODELS, LOOKS, EXTRAS, ENGINE, usumRom, pbrDisc, Stopped };
