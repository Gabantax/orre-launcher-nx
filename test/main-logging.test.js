'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const vm = require('node:vm');
const { createRequire } = require('node:module');

function main(t, { platform = process.platform, childProcess, previous } = {}) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-main-log-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const paths = { appData: root, userData: previous ? path.join(root, 'Orre Launcher') : root };
  if (previous) {
    const folder = path.join(root, previous.folder);
    fs.mkdirSync(folder);
    fs.mkdirSync(paths.userData);
    fs.writeFileSync(path.join(folder, 'preferences.json'), JSON.stringify(previous.saved));
  }
  const filename = path.resolve(__dirname, '../src/main.js');
  const localRequire = createRequire(filename);
  const appEvents = {}, processEvents = {}, consoleEvents = {}, handlers = {}, copied = [];
  const electron = { ipcMain: { handle: (name, handler) => { handlers[name] = handler; } },
    clipboard: { writeText: text => copied.push(text) },
    protocol: { registerSchemesAsPrivileged() {}, handle() {} },
    app: { requestSingleInstanceLock: () => true, commandLine: { appendSwitch() {}, hasSwitch: () => false }, on: (name, handler) => { appEvents[name] = handler; },
    whenReady: () => ({ then() {} }), getPath: key => paths[key] || root, setPath: (key, value) => { paths[key] = value; }, getVersion: () => '0.0.0' },
    screen: { getPrimaryDisplay: () => ({ scaleFactor: 1, bounds: { x: 0, y: 0, width: 1920, height: 1080 } }), getDisplayMatching: () => ({ scaleFactor: 1, bounds: { x: 0, y: 0, width: 1920, height: 1080 } }), on() {} } };
  electron.BrowserWindow = class {
    webContents = { send() {}, setWindowOpenHandler() {}, on: (name, handler) => { consoleEvents[name] = handler; } };
    isDestroyed() { return false; }
    getBounds() { return { x: 0, y: 0, width: 1080, height: 760 }; }
    hookWindowMessage() {}
    on() {}
    once() {}
    setMenuBarVisibility() {}
    loadFile() {}
  };
  const context = { require: id => id === 'electron' ? electron
      : id === 'node:child_process' && childProcess ? childProcess : localRequire(id),
    __dirname: path.dirname(filename),
    process: new Proxy(process, { get(target, key) {
      if (key === 'platform') return platform;
      return key === 'on' ? (name, handler) => { processEvents[name] = handler; } : target[key];
    } }),
    setTimeout, setInterval, module: { exports: {} } };
  vm.runInNewContext(fs.readFileSync(filename, 'utf8') +
    '\nmodule.exports = { launch, capture, repairBuildTools, runToolScript, offerOpengl, loadConfig, state, getConfig: () => config, getOffer: () => openglOffer, getReportOffer: () => reportOffer, heldGameForPlay, heldGameError, getCloseGameOffer: () => closeGameOffer, checkDisc, getDiscNotice: () => discNotice, exclusive, createWindow, registerHandlers, log, logOutput, activityLog, makeSaveBackup, preparePlayPacks, teamDiscReady, setConfig: value => { config = value; }, saveLog: file => sessionLog.save(file, [...partialOutput.values()]) };', context, { filename });
  return { ...context.module.exports, root, paths, appEvents, processEvents, consoleEvents, handlers, copied };
}

for (const [folder, channel] of [['colosseum-launcher', 'stable'], ['Colosseum Launcher', 'beta']]) {
  test(`Orre Launcher reopens the existing ${channel} profile before reading preferences`, t => {
    const saved = { game: 'xd', settings: { updateChannel: channel }, rom: 'original.iso',
      games: { xd: { rom: 'xd.iso', completedSetup: true } }, installId: 'f75771b1-5a15-4797-bc42-937eb15bda93' };
    const runtime = main(t, { previous: { folder, saved } });
    const original = path.join(runtime.root, folder);
    assert.equal(runtime.paths.userData, original);
    assert.equal(runtime.paths.sessionData, original);
    runtime.loadConfig();
    const config = runtime.getConfig();
    assert.equal(config.installId, saved.installId);
    assert.equal(config.settings.updateChannel, channel);
    assert.equal(config.game, 'xd');
    assert.equal(config.completedSetup, true);
    assert.equal(config.rom, 'xd.iso');
    assert.equal(config.repo, path.join(original, 'game-xd'));
    assert.equal(config.games.colosseum.rom, 'original.iso');
    assert.equal(config.games.colosseum.repo, path.join(original, 'game'));
    assert.equal(fs.existsSync(path.join(runtime.root, 'Orre Launcher', 'preferences.json')), false);
  });
}

test('Copy log IPC copies the full session with live partial output, beyond the view limit', t => {
  const runtime = main(t);
  runtime.registerHandlers();
  runtime.log('early diagnostic');
  for (let i = 0; i < 1000; ++i) runtime.log(`entry ${i}`);
  runtime.logOutput('live stderr diagnostic', 'stderr');
  runtime.logOutput('live stdout prompt', 'stdout');
  assert.equal(runtime.activityLog.snapshot().length, 700);
  runtime.handlers['copy-activity-log']();
  assert.match(runtime.copied[0], /^\[launcher\] early diagnostic\n/);
  assert.match(runtime.copied[0], /entry 999\n\[stderr\] live stderr diagnostic\n\[stdout\] live stdout prompt\n$/);
  const destination = path.join(runtime.root, 'saved.log');
  runtime.saveLog(destination);
  assert.equal(runtime.copied[0], fs.readFileSync(destination, 'utf8'));
  runtime.handlers['copy-activity-log']();
  assert.equal(runtime.copied[1], runtime.copied[0]);
});

test('all Play actions reset stored history and partial output before reporting setup errors', async t => {
  const runtime = main(t);
  runtime.registerHandlers();
  for (const channel of ['play', 'launch-game', 'play-previous']) {
    runtime.log('previous run');
    runtime.logOutput('previous partial', 'stderr');
    // No installation is configured: even this setup failure starts a fresh log.
    await assert.rejects(runtime.handlers[channel]());
    runtime.handlers['copy-activity-log']();
    const copied = runtime.copied.at(-1);
    assert.doesNotMatch(copied, /previous run|previous partial/);
    assert.match(copied, /\[launcher\] ✕/);
    assert.ok(runtime.activityLog.snapshot().every(entry => !['previous run', 'previous partial'].includes(entry.text)));
  }
});

test('a rejected Play while busy preserves the active session log', async t => {
  const runtime = main(t);
  runtime.registerHandlers();
  let finish;
  const running = runtime.exclusive('Running task', () => new Promise(resolve => { finish = resolve; }));
  runtime.log('active run diagnostic');
  await assert.rejects(runtime.handlers.play(), /Wait for the current task/);
  runtime.handlers['copy-activity-log']();
  assert.match(runtime.copied[0], /active run diagnostic/);
  finish();
  await running;
});

test('real launcher game failures preserve status without quoting warnings and can launch again', async t => {
  const runtime = main(t);
  await assert.rejects(runtime.launch(process.execPath, ['-e',
    "process.stderr.write('Could not find customStages.bin\\nDelay Context: 5');process.exitCode=7"], {}, 'Game', true),
    /^Error: Game exited with code 7\. See the activity log\.$/);
  assert.equal((await runtime.launch(process.execPath, ['-e', "process.stdout.write('ok')"], {}, 'Next')).ok, true);
  const entries = runtime.activityLog.snapshot();
  assert.ok(entries.some(entry => entry.stream === 'stderr' && entry.text === 'Delay Context: 5'));
  assert.ok(entries.some(entry => entry.stream === 'launcher' && entry.text === '✕ Game exited with code 7. See the activity log.'));
  const destination = path.join(runtime.root, 'saved.log');
  runtime.saveLog(destination);
  const saved = fs.readFileSync(destination, 'utf8');
  assert.match(saved, /\[stderr\] Could not find customStages.bin\n\[stderr\] Delay Context: 5\n/);
  assert.match(saved, /\[stdout\] ok\n\[launcher\] ✓ Next finished/);
});

test('a game that closes for a soft reset (B+X+START) is no failure, and play starts it again', async t => {
  const runtime = main(t);
  const reset = await runtime.launch(process.execPath, ['-e', 'process.exitCode=75'], {}, 'Play Pokémon XD', true);
  assert.deepEqual({ ...reset }, { ok: true, softReset: true });
  assert.ok(runtime.activityLog.snapshot().some(entry => entry.stream === 'launcher' && entry.text === 'Soft reset (B+X+START): starting the game again.'));
  // only the game's exit means a reset: a task's 75 is a failure
  await assert.rejects(runtime.launch(process.execPath, ['-e', 'process.exitCode=75'], {}, 'Build game'), /code 75/);
});

test('the launcher logs captured commands and errors while preserving their returned stdout', async t => {
  const runtime = main(t);
  assert.equal(await runtime.capture(process.execPath, ['-e',
    "process.stdout.write('Café 🌞\\n');process.stderr.write('warning\\n')"]), 'Café 🌞');
  await assert.rejects(runtime.capture(process.execPath, ['-e',
    "process.stderr.write('fatal: real failure');process.exitCode=9"]), /code 9: fatal: real failure/);
  await assert.rejects(runtime.launch('/colosseum-launcher-missing-command', [], {}, 'Missing'), /ENOENT/);
  assert.equal((await runtime.launch(process.execPath, ['-e', ''], {}, 'Recovered')).ok, true);
  const entries = runtime.activityLog.snapshot();
  assert.ok(entries.some(entry => entry.stream === 'stdout' && entry.text === 'Café 🌞'));
  assert.ok(entries.some(entry => entry.stream === 'stderr' && entry.text === 'fatal: real failure'));
  assert.ok(entries.some(entry => entry.stream === 'launcher' && entry.text.includes('ENOENT')));
});

test('launcher exceptions, renderer errors and Electron process crashes are kept in the session log', t => {
  const runtime = main(t);
  runtime.createWindow();
  runtime.processEvents.uncaughtExceptionMonitor(new Error('launcher failed'));
  runtime.processEvents.warning(new Error('launcher warning'));
  runtime.consoleEvents['console-message']({ level: 'error', message: 'renderer failed', sourceId: 'renderer.js', lineNumber: 42 });
  runtime.appEvents['render-process-gone']({}, {}, { reason: 'crashed', exitCode: 9 });
  runtime.appEvents['child-process-gone']({}, { type: 'GPU', reason: 'oom', exitCode: 1 });
  const destination = path.join(runtime.root, 'saved.log');
  runtime.saveLog(destination);
  const saved = fs.readFileSync(destination, 'utf8');
  for (const expected of ['launcher failed', 'launcher warning', 'renderer failed (renderer.js:42)',
    'renderer crashed: Renderer exited with code 9', 'GPU process oom: GPU exited with code 1'])
    assert.ok(saved.includes(expected), expected);
});

test('Windows starts the game detached, not hidden, so its window shows', async t => {
  const { EventEmitter } = require('node:events');
  const { PassThrough } = require('node:stream');
  const spawned = [];
  const childProcess = { spawn(command, args, options) {
    spawned.push({ command, options });
    const child = Object.assign(new EventEmitter(), { stdout: new PassThrough(), stderr: new PassThrough(), pid: 1 });
    setImmediate(() => { child.stdout.end(); child.stderr.end(); child.emit('close', 0, null); });
    return child;
  } };
  const runtime = main(t, { platform: 'win32', childProcess });
  await runtime.launch('sms.exe', [], {}, 'Play Super Mario Sunshine', true);
  await runtime.launch('bash.exe', [], {}, 'Build game');
  assert.equal(spawned[0].options.windowsHide, false);
  assert.equal(spawned[0].options.detached, true);
  assert.equal(spawned[1].options.windowsHide, true);
  assert.equal(spawned[1].options.detached, false);
});

test('Steam\'s overlay in LD_PRELOAD reaches the game but not the launcher\'s tasks', async t => {
  const { EventEmitter } = require('node:events');
  const { PassThrough } = require('node:stream');
  const spawned = [];
  const childProcess = { spawn(command, args, options) {
    spawned.push(options.env);
    const child = Object.assign(new EventEmitter(), { stdout: new PassThrough(), stderr: new PassThrough(), pid: 1 });
    setImmediate(() => { child.stdout.end(); child.stderr.end(); child.emit('close', 0, null); });
    return child;
  } };
  const runtime = main(t, { platform: 'linux', childProcess });
  const env = { LD_PRELOAD: 'ubuntu12_32/gameoverlayrenderer.so:ubuntu12_64/gameoverlayrenderer.so', PATH: 'tools' };
  await runtime.launch('colosseum', [], { env }, 'Play Pokémon Colosseum', true);
  await runtime.launch('/bin/sh', [], { env }, 'Build Pokémon Colosseum');
  await runtime.capture('git', ['rev-parse', 'HEAD'], '.', env);
  assert.equal(spawned[0].LD_PRELOAD, env.LD_PRELOAD);
  for (const task of spawned.slice(1)) {
    assert.equal('LD_PRELOAD' in task, false);
    assert.equal(task.PATH, 'tools');
  }
});

test('Back up automatically off skips the launcher\'s own backups, with a log line, but not Back up saves', t => {
  const runtime = main(t);
  // Backups go to ~/Orre Launcher Backups: os.homedir() is HOME, or USERPROFILE on Windows.
  const home = { HOME: process.env.HOME, USERPROFILE: process.env.USERPROFILE };
  for (const key of Object.keys(home)) process.env[key] = runtime.root;
  t.after(() => { for (const [key, value] of Object.entries(home)) if (value === undefined) delete process.env[key]; else process.env[key] = value; });
  assert.equal(os.homedir(), runtime.root);
  const card = path.join(runtime.root, 'card-a');
  const backups = path.join(runtime.root, 'Orre Launcher Backups');
  fs.mkdirSync(card);
  fs.writeFileSync(path.join(card, 'GMSE01.dat'), 'progress');
  const made = () => fs.existsSync(backups) ? fs.readdirSync(backups).length : 0;
  // the game's card folder, as it finds it: <XDG_DATA_HOME>/colo-port/card-a
  fs.mkdirSync(path.join(runtime.root, 'data', 'colo-port'), { recursive: true });
  fs.renameSync(card, path.join(runtime.root, 'data', 'colo-port', 'card-a'));
  const dataHome = process.env.XDG_DATA_HOME, appData = process.env.APPDATA;
  process.env.XDG_DATA_HOME = process.env.APPDATA = path.join(runtime.root, 'data');
  t.after(() => {
    for (const [key, value] of [['XDG_DATA_HOME', dataHome], ['APPDATA', appData]])
      if (value === undefined) delete process.env[key]; else process.env[key] = value;
  });
  runtime.setConfig({ repo: runtime.root, settings: { autoBackups: false } });
  for (const reason of ['before-play', 'after-play', 'before-port-update', 'before-cleanup'])
    assert.deepEqual({ ...runtime.makeSaveBackup(reason) }, { skipped: true });
  assert.equal(made(), 0);
  const lines = runtime.activityLog.snapshot().map(entry => entry.text);
  assert.ok(lines.includes('Saves not backed up before playing: automatic backups are off under Saves.'), lines.join('\n'));
  assert.ok(lines.includes('Saves not backed up before the update: automatic backups are off under Saves.'));
  assert.equal(runtime.makeSaveBackup('manual').count, 1);
  assert.equal(made(), 1);
  runtime.setConfig({ repo: runtime.root, saveDirectory: card, settings: { autoBackups: true } });
  assert.equal(runtime.makeSaveBackup('before-play').count, 1);
  assert.equal(made(), 2);
});

test('a task that runs out of disk space says the drive is full, in the alert and the log', async t => {
  const runtime = main(t);
  runtime.registerHandlers();
  const full = () => { throw Object.assign(new Error('ENOSPC: no space left on device, write'), { code: 'ENOSPC' }); };
  await assert.rejects(runtime.exclusive('Download port source', full),
    // Windows names the drive letter first ("Your C: drive (the launcher's data folder, …)")
    error => error.buildHint === 'disk-full' && error.message.includes(runtime.root) && /launcher's data folder/.test(error.message));
  runtime.handlers['copy-activity-log']();
  assert.match(runtime.copied.at(-1), /\[launcher\] ✕ Download port source: .*launcher's data folder.+ is full \(ENOSPC/);
  // Anything else is shown as it was.
  await assert.rejects(runtime.exclusive('Download port source', () => { throw new Error('fatal: early EOF'); }), /^Error: fatal: early EOF$/);
});

// Report e7296d5b: the build made the disk-full hint itself (its step's catch), so exclusive() didn't, and offered Send logs
test('an error that only needs the player to act offers no Send logs, also when a step made it already', async t => {
  const runtime = main(t, { platform: 'win32' });
  runtime.registerHandlers();
  runtime.loadConfig();
  const tools = require('../src/build-tools');
  const extract = Object.assign(new Error('Build Pokémon Colosseum exited with code 1: file failed to extract. See the activity log.'),
    { output: ['cmake -E tar: error: No space left on device'] });
  const steps = [
    () => { throw tools.hintedError(extract, { dataFolder: 'C:\\Recomp Library\\launcher', platform: 'win32' }); },
    () => { throw extract; },
    () => { throw tools.hintedError({ message: 'x', output: ['bash: fork: Resource temporarily unavailable'] }, { platform: 'win32' }); },
    () => { throw require('../src/port').validateRom(path.join(runtime.root, 'gone.iso'), 'colosseum'); }];
  for (const step of steps) {
    await assert.rejects(runtime.exclusive('Prepare game', step), error => error.noReport === true);
    assert.equal(runtime.getReportOffer(), null);
  }
  await assert.rejects(runtime.exclusive('Prepare game', () => { throw new Error('fatal: early EOF'); }));
  assert.equal(runtime.getReportOffer().message, 'fatal: early EOF');
});

test('the game\'s Discord presence lines stay out of the activity log, and other programs\' lines don\'t', async t => {
  const runtime = main(t);
  const presenceLine = '[presence] {"mode":"field","story":1,"floor":1,"area":1,"place":"OUTSKIRT STAND","opponent":"","lead":"","level":0}';
  const print = text => ['-e', `process.stdout.write(${JSON.stringify(text)})`];
  await runtime.launch(process.execPath, print(`${presenceLine}\nfloor loaded\n${presenceLine}`), {}, 'Play Pokémon Colosseum', true);
  await runtime.launch(process.execPath, print(`${presenceLine}\n`), {}, 'Build game');
  const stdout = runtime.activityLog.snapshot().filter(entry => entry.stream === 'stdout').map(entry => entry.text);
  assert.deepEqual(stdout, ['floor loaded', presenceLine]);
});

// XD reads Colosseum's file of later generations (host/xd/packs.c): made from Colosseum's disc, whichever disc XD's is.
test('XD gets the later generations the settings ask for, and its packs, made from Colosseum\'s disc', t => {
  const runtime = main(t);
  const { gcm } = require('./disc-fixture');
  const pokemonPacks = require('../src/pokemon-packs'), generations = require('../src/generations');
  const colosseum = path.join(runtime.root, 'colosseum.iso'), xd = path.join(runtime.root, 'xd.iso');
  fs.writeFileSync(colosseum, gcm()); fs.writeFileSync(xd, gcm('GXXE01', 0, 'Pokemon XD'));
  const read = [], built = [], originals = { readGameTables: pokemonPacks.readGameTables, generationPokemon: pokemonPacks.generationPokemon, ownRows: pokemonPacks.ownRows, build: generations.build };
  t.after(() => { Object.assign(pokemonPacks, { readGameTables: originals.readGameTables, generationPokemon: originals.generationPokemon, ownRows: originals.ownRows }); generations.build = originals.build; });
  pokemonPacks.readGameTables = rom => { read.push(rom); return { rom }; };
  pokemonPacks.generationPokemon = (_tables, _built, options) => {
    // each generation's models from the source Pokémon models chooses, as Colosseum's: Generation 4 Battle Revolution's
    // (auto, without either file), the later ones the 3DS games'
    assert.equal(JSON.stringify(options?.sources), JSON.stringify({ 4: 'pbr', 5: '3ds', 6: '3ds', 7: '3ds' }));
    assert.ok(options.modelsDirectories[4] && options.modelsDirectories[6]);
    return { pokemon: [], problems: [] };
  };
  // the game's own Pokémon as Platinum has them (Yanma: its evolutions and level-up moves), which XD takes too (host/evolutions.c)
  pokemonPacks.ownRows = (_tables, built) => ({ rows: built.rules ? [{ id: 193, evolutions: Buffer.alloc(30), moves: Buffer.alloc(40) }] : [], problems: [] });
  generations.build = (tables, settings) => {
    built.push(settings);
    return { moves: [], species: [], abilities: [], rules: settings.battleRules > 3 ? { generation: settings.battleRules, features: 3, categories: Buffer.alloc(4), changed: [], species: [] } : null };
  };
  const folder = path.join(runtime.root, 'cache');
  fs.mkdirSync(folder);
  const settings = { battleRules: 4, generationPokemon: [4] };
  runtime.setConfig({ game: 'xd', rom: xd, settings, games: { colosseum: { rom: colosseum } } });
  const played = runtime.preparePlayPacks(xd, folder);
  assert.equal(played.own, 0);
  assert.equal(played.file, path.join(folder, 'pokemon-packs.bin'), 'the same file as Colosseum\'s');
  assert.deepEqual(read, [colosseum], 'Colosseum\'s disc, not XD\'s');
  assert.deepEqual(built, [{ battleRules: 4, generationPokemon: [4] }]);
  const bytes = fs.readFileSync(played.file);
  assert.equal(bytes.subarray(0, 4).toString('latin1'), 'CPKM');
  assert.ok(bytes.includes(Buffer.from('MECH')), 'the rules go in');
  assert.ok(bytes.includes(Buffer.from('ROWS')), 'and the game\'s own Pokémon\'s rows, for their evolutions and moves');
  assert.equal(runtime.teamDiscReady(), true);
  // XD's Move Teacher still gets Egg Moves with no later Pokémon.
  runtime.setConfig({ game: 'xd', rom: xd, settings: { battleRules: 3, generationPokemon: [] }, games: { colosseum: { rom: colosseum } } });
  assert.equal(fs.readFileSync(runtime.preparePlayPacks(xd, folder).file).toString('ascii', 16, 20), 'EGGS');
  assert.equal(read.length, 1);
  // An online battle in XD has no settings' generations: its room's Gen 3 rules make nothing
  runtime.setConfig({ game: 'xd', rom: xd, settings, games: { colosseum: { rom: colosseum } } });
  assert.deepEqual({ ...runtime.preparePlayPacks(xd, folder, { rules: { battleRules: 3 } }) }, { file: null, own: 0 });
  // Without Colosseum's disc XD plays by Gen 3, and the activity log says why
  runtime.setConfig({ game: 'xd', rom: xd, settings, games: {} });
  assert.equal(fs.readFileSync(runtime.preparePlayPacks(xd, folder).file).toString('ascii', 16, 20), 'EGGS');
  assert.match(runtime.activityLog.snapshot().map(entry => entry.text).join('\n'),
    /Pokémon packs weren't loaded: XD's Pokémon packs and later generations are made from Pokémon Colosseum's disc\. Choose Colosseum on the Play page/);
  assert.equal(runtime.teamDiscReady(), false);
});

// A file of Pokémon that can't be written (issue: "no space left on device") stops the game: it had played without the
// file, and the save's later-generation Pokémon left blank places in the party and forgot their later moves.
test('a file of Pokémon the drive has no room for stops the game, and what was written of it goes', t => {
  const runtime = main(t);
  const { gcm } = require('./disc-fixture');
  const pokemonPacks = require('../src/pokemon-packs'), generations = require('../src/generations');
  const colosseum = path.join(runtime.root, 'colosseum.iso'), xd = path.join(runtime.root, 'xd.iso');
  fs.writeFileSync(colosseum, gcm()); fs.writeFileSync(xd, gcm('GXXE01', 0, 'Pokemon XD'));
  const originals = { readGameTables: pokemonPacks.readGameTables, generationPokemon: pokemonPacks.generationPokemon, ownRows: pokemonPacks.ownRows, build: generations.build, writeFileSync: fs.writeFileSync };
  t.after(() => { Object.assign(pokemonPacks, { readGameTables: originals.readGameTables, generationPokemon: originals.generationPokemon, ownRows: originals.ownRows }); generations.build = originals.build; fs.writeFileSync = originals.writeFileSync; });
  pokemonPacks.readGameTables = rom => ({ rom });
  pokemonPacks.generationPokemon = () => ({ pokemon: [], problems: [] });
  pokemonPacks.ownRows = () => ({ rows: [], problems: [] });
  generations.build = (tables, settings) => ({ moves: [], species: [], abilities: [], rules: { generation: settings.battleRules, features: 3, categories: Buffer.alloc(4), changed: [], species: [] } });
  const folder = path.join(runtime.root, 'cache');
  fs.mkdirSync(folder);
  const file = path.join(folder, 'pokemon-packs.bin');
  let full = true;
  fs.writeFileSync = (target, data, ...rest) => {
    if (full && target === file) {
      originals.writeFileSync(target, data.subarray(0, 8));   // cut short, as a full drive leaves it
      throw Object.assign(new Error('ENOSPC: no space left on device, write'), { code: 'ENOSPC' });
    }
    return originals.writeFileSync(target, data, ...rest);
  };
  for (const game of ['xd', 'colosseum']) {
    runtime.setConfig({ game, rom: game === 'xd' ? xd : colosseum, settings: { battleRules: 4, generationPokemon: [4] }, games: { colosseum: { rom: colosseum } } });
    assert.throws(() => runtime.preparePlayPacks(game === 'xd' ? xd : colosseum, folder), error => {
      assert.equal(error.stopsPlay, true, 'the game isn\'t started');
      assert.match(error.message, /couldn't be written to .*the drive is full: it needs 1 MB.*so the game wasn't started.*missing from your party.*Free some space on that drive/);
      return true;
    }, game);
    assert.equal(fs.existsSync(file), false, `${game}: the cut-short file is gone`);
  }
  assert.doesNotMatch(runtime.activityLog.snapshot().map(entry => entry.text).join('\n'), /weren't loaded/);
  // with room again the file is written and played
  full = false;
  assert.equal(runtime.preparePlayPacks(colosseum, folder).file, file);
  assert.equal(fs.readFileSync(file).subarray(0, 4).toString('latin1'), 'CPKM');
});

// crossLater reads the room's rules it is given: called with none (as main's Story party code did after generation 6's
// rules gave it that argument), it threw whenever the Online page's state was made, which the launcher's update check
// reported as its own failure
test('every call of crossLater passes the room\'s rules', () => {
  const source = fs.readFileSync(path.resolve(__dirname, '../src/main.js'), 'utf8');
  const calls = [...source.matchAll(/(?<!function )crossLater\(([^)]*)\)/g)].map(match => match[1].trim());
  assert.ok(calls.length >= 3);
  assert.deepEqual(calls.filter(argument => !argument), []);
});

test('a failed build says every place the compiler crashed, past the lines its error keeps', async t => {
  const runtime = main(t);
  // Let Node drain the stdout pipe before exiting, even when the test runner is busy.
  const script = "for (let i = 0; i < 20; i++) { console.log(`/game/host/file${i}.c:${i}:5: internal compiler error: Segmentation fault`); for (let j = 0; j < 8; j++) console.log('note'); } process.exitCode = 1;";
  await assert.rejects(runtime.launch(process.execPath, ['-e', script], { env: { ...process.env, ELECTRON_RUN_AS_NODE: '1' } }, 'Build Pokémon Colosseum'), error => {
    assert.equal(error.output.length, 80);
    assert.equal(error.exitCode, 1);
    assert.deepEqual(Array.from(error.crashSites), Array.from({ length: 20 }, (_, i) => `/game/host/file${i}.c:${i}:5`));
    return true;
  });
});

test('damaged build tools are set up again once a run, and what could not be done is said', async t => {
  const tools = require('../src/build-tools');
  const prepared = [], { prepare } = tools;
  t.after(() => { tools.prepare = prepare; });
  const crash = Object.assign(new Error('x'), { output: ['C:/game/host/card.c:477:5: internal compiler error: Segmentation fault'] });
  const runtime = main(t, { platform: 'win32' });
  runtime.setConfig({ settings: {} });

  tools.prepare = async () => { throw new Error('build tool download timed out.'); };
  await assert.rejects(runtime.repairBuildTools(crash), error => error.buildHint === 'damaged-compiler' &&
    /\(card\.c:477\).+could not set the build tools up again: build tool download timed out\./.test(error.message));

  const cached = path.join(runtime.root, 'compiler-cache', 'units', 'ab', 'unit.o');
  fs.mkdirSync(path.dirname(cached), { recursive: true });
  fs.writeFileSync(cached, 'made by the damaged compiler');
  tools.prepare = async (userData, options) => { prepared.push(options.forcePrivate); options.compared([path.join('msys64', 'mingw64', 'cc1.exe')]); };
  await runtime.repairBuildTools(crash);
  assert.deepEqual(prepared, [true]);
  assert.equal(runtime.activityLog.snapshot().at(-1).text, 'Damaged build tools replaced: cc1.exe. Building again…');
  assert.equal(fs.existsSync(cached), false);

  // Another build in the same run doesn't download them a second time.
  await assert.rejects(runtime.repairBuildTools(crash), /even after the launcher set it up again/);
  assert.deepEqual(prepared, [true]);
});

test('new settings start read on a fresh installation and stay read on restart', t => {
  const runtime = main(t);
  runtime.loadConfig();
  assert.deepEqual([...runtime.state().newSettings], []);
  runtime.loadConfig();
  assert.deepEqual([...runtime.state().newSettings], []);
  assert.ok(runtime.getConfig().settingsSeen.includes('smartTrainers'));
});

test('an upgraded installation keeps new settings unread until seen, independently of the changelog and game', t => {
  const runtime = main(t);
  runtime.registerHandlers();
  fs.writeFileSync(path.join(runtime.root, 'preferences.json'), JSON.stringify({ settings: { smartTrainers: false } }));
  runtime.loadConfig();
  assert.ok(runtime.state().newSettings.includes('smartTrainers'));
  runtime.handlers['changelog-seen']();
  runtime.loadConfig();
  assert.ok(runtime.state().newSettings.includes('smartTrainers'));
  for (const id of ['unrecognized', 'smartTrainers', 'smartTrainers']) runtime.handlers['setting-seen'](null, id);
  runtime.loadConfig();
  assert.deepEqual([...runtime.getConfig().settingsSeen], ['smartTrainers']);
  runtime.handlers['select-game'](null, 'xd');
  assert.equal(runtime.getConfig().game, 'xd');
  assert.ok(!runtime.state().newSettings.includes('smartTrainers'));
  assert.equal(runtime.getConfig().settings.smartTrainers, false);
});

test('Use OpenGL saves the renderer, for the stop it was offered for only', t => {
  const runtime = main(t);
  runtime.registerHandlers();
  runtime.loadConfig();
  runtime.getConfig().settings.renderer = 'vulkan';
  const use = id => runtime.handlers['use-opengl'](null, id);
  assert.throws(() => use('a1'), /Settings → Graphics → Renderer/);
  runtime.offerOpengl(new Error('Vulkan: the device was lost'), 'play');
  const offer = runtime.getOffer();
  assert.deepEqual({ message: offer.message, again: offer.again }, { message: 'Vulkan: the device was lost', again: 'play' });
  assert.throws(() => use('another'), /Settings → Graphics → Renderer/);
  assert.equal(runtime.getConfig().settings.renderer, 'vulkan');
  const state = use(offer.id);
  assert.equal(state.config.settings.renderer, 'opengl');
  assert.equal(state.openglOffer, null);
  runtime.loadConfig();
  assert.equal(runtime.getConfig().settings.renderer, 'opengl');
  assert.throws(() => use(offer.id), /Settings → Graphics → Renderer/);
});

// Player reports 4ff172cb and a7e50d06 (Dec 13): "LookupError: unknown encoding: idna" from the build tools' Python.
function brokenPythonTools(t, problems) {
  const tools = require('../src/build-tools'), port = require('../src/port');
  const saved = { prepare: tools.prepare, toolPythonProblem: tools.toolPythonProblem, toolPython: port.toolPython };
  t.after(() => { Object.assign(tools, { prepare: saved.prepare, toolPythonProblem: saved.toolPythonProblem }); port.toolPython = saved.toolPython; });
  const prepared = [], checked = [];
  tools.prepare = async (userData, options) => {
    prepared.push(options.forcePrivate);
    options.compared?.([path.join('msys64', 'mingw64', 'lib', 'python3.14', 'lib-dynload', 'unicodedata.cp314-mingw_x86_64_msvcrt_gnu.pyd')]);
  };
  port.toolPython = () => ({ command: 'python.exe', env: {} });
  tools.toolPythonProblem = async command => { checked.push(command); return problems.length ? problems.shift() : ''; };
  return { prepared, checked };
}
// A script that prints the reports' traceback and fails while `marker` is missing, or fails every time
function idnaScript(root, { always = false } = {}) {
  const marker = path.join(root, 'tried');
  const lines = ['Traceback (most recent call last):', '  File "C:/tools/msys64/mingw64/lib/python3.14/socket.py", line 989, in getaddrinfo',
    'LookupError: unknown encoding: idna'];
  const code = `const fs = require('fs'); if (${always} || !fs.existsSync(${JSON.stringify(marker)})) { fs.writeFileSync(${JSON.stringify(marker)}, ''); ` +
    `console.error(${JSON.stringify(lines.join('\n'))}); process.exitCode = 1; }`;
  return () => ({ command: process.execPath, args: ['-e', code], cwd: root, env: { ...process.env, ELECTRON_RUN_AS_NODE: '1' } });
}

test('a Windows Python missing part of its library is found before the script runs, and the build tools set up again', async t => {
  const runtime = main(t, { platform: 'win32' });
  runtime.setConfig({ settings: {} });
  const { prepared, checked } = brokenPythonTools(t, ["ModuleNotFoundError: No module named 'unicodedata'"]);
  const ran = path.join(runtime.root, 'ran');
  const result = await runtime.runToolScript(() => ({ command: process.execPath, args: ['-e', `require('fs').writeFileSync(${JSON.stringify(ran)}, '')`],
    env: { ...process.env, ELECTRON_RUN_AS_NODE: '1' } }), 'Install HD textures');
  assert.equal(result.ok, true);
  assert.equal(fs.existsSync(ran), true);
  assert.deepEqual(prepared, [false, true]);   // set up, as the launcher does first, then again
  assert.equal(checked.length, 2);
  const said = runtime.activityLog.snapshot().map(entry => entry.text);
  assert.ok(said.includes("The build tools' Python can't load part of its own library (ModuleNotFoundError: No module named 'unicodedata'), " +
    'so some of its files are missing or damaged. Setting the build tools up again…'));
  assert.ok(said.includes('Damaged build tools replaced: unicodedata.cp314-mingw_x86_64_msvcrt_gnu.pyd. Checking them again…'));

  // checked once a run
  await runtime.runToolScript(() => ({ command: process.execPath, args: ['-e', '0'], env: { ...process.env, ELECTRON_RUN_AS_NODE: '1' } }), 'Make item pictures');
  assert.equal(checked.length, 2);
});

test('a script stopped by "unknown encoding: idna" sets the build tools up again once and runs again, then says what to do', async t => {
  const runtime = main(t, { platform: 'win32' });
  runtime.setConfig({ settings: {} });
  const { prepared } = brokenPythonTools(t, []);
  const result = await runtime.runToolScript(idnaScript(runtime.root), 'Install HD textures');
  assert.equal(result.ok, true);
  assert.deepEqual(prepared, [false, true]);
  const said = runtime.activityLog.snapshot().map(entry => entry.text);
  assert.ok(said.includes("Install HD textures stopped because the build tools' Python is missing part of its own library " +
    '(LookupError: unknown encoding: idna). Setting the build tools up again…'));
  assert.ok(said.includes('Damaged build tools replaced: unicodedata.cp314-mingw_x86_64_msvcrt_gnu.pyd. Trying again…'));

  // still stopped after that: the launcher doesn't download them again this run, and points to antivirus
  await assert.rejects(runtime.runToolScript(idnaScript(runtime.root, { always: true }), 'Make 3DS Pokémon assets'), error =>
    error.buildHint === 'damaged-python' && /still missing part of its own library \(LookupError: unknown encoding: idna\).+Antivirus/.test(error.message));
  assert.equal(prepared.filter(Boolean).length, 1);   // (the stand-in tools never count as set up, so each run prepares them)
});

test('elsewhere a script stopped by its Python\'s missing library says so, without setting the tools up again', async t => {
  const runtime = main(t, { platform: 'linux' });
  runtime.setConfig({ settings: {} });
  const { prepared, checked } = brokenPythonTools(t, ['never asked']);
  await assert.rejects(runtime.runToolScript(idnaScript(runtime.root), 'Install HD textures'), error =>
    error.buildHint === 'damaged-python' && /^The build tools' Python is missing part of its own library \(LookupError: unknown encoding: idna\)/.test(error.message));
  assert.equal(checked.length, 0);
  assert.equal(prepared.includes(true), false);
});

// Report 34b8be16: Play refused at once for a pid tasklist hadn't named yet, with no way to close a game that was there
test('Play waits to know the old game is still running, says when it started, and Close the old game ends it', async t => {
  const runtime = main(t);
  runtime.registerHandlers();
  runtime.loadConfig();
  const { spawn } = require('node:child_process');
  const child = spawn(process.execPath, ['-e', 'setInterval(() => {}, 1000)'], { env: { ...process.env, ELECTRON_RUN_AS_NODE: '1' }, stdio: 'ignore' });
  t.after(() => { try { child.kill('SIGKILL'); } catch (_) { /* gone */ } });
  await new Promise(resolve => child.once('spawn', resolve));
  const note = path.join(runtime.root, 'game-running.json');
  const write = exe => fs.writeFileSync(note, JSON.stringify({ game: 'xd', pid: child.pid, exe, launcher: 1, at: Date.now() - 2 * 3600e3 - 60e3 }));
  // the pid is another program's now: Play goes ahead, and the note is gone
  write('colosseum.exe');
  assert.equal(await runtime.heldGameForPlay(), null);
  assert.equal(fs.existsSync(note), false);
  // it is the game's
  write(path.basename(process.execPath));
  const before = await runtime.heldGameForPlay();
  assert.deepEqual({ game: before.game, pid: before.pid }, { game: 'xd', pid: child.pid });
  const error = runtime.heldGameError(before, 'play');
  assert.equal(error.message, 'XD is still running from before (it started 2 hours ago, and was open when the launcher closed). Close it first, ' +
    'then play. Close the old game ends it for you, even when you can\'t see its window.');
  assert.equal(error.noReport, true);
  const offer = runtime.getCloseGameOffer();
  assert.deepEqual({ message: offer.message, again: offer.again }, { message: error.message, again: 'play' });
  await assert.rejects(runtime.handlers['close-old-game'](null, 'another'), /Play again to check/);
  const exited = new Promise(resolve => child.once('exit', resolve));
  const state = await runtime.handlers['close-old-game'](null, offer.id);
  await exited;
  assert.equal(state.closeGameOffer, null);
  assert.equal(fs.existsSync(note), false);
  assert.equal(await runtime.heldGameForPlay(), null);
  runtime.handlers['copy-activity-log']();
  assert.match(runtime.copied.at(-1), /Closed XD, which was still running from before\./);
});

// Players' Gateon Port and Quiver Dance crashes came from Pokémon XG, a fan hack with XD's own game ID
test('a disc that isn\'t the original is told once and logged, and still plays', async t => {
  const runtime = main(t);
  runtime.registerHandlers();
  runtime.loadConfig();
  const file = path.join(runtime.root, 'pokrmon xg.iso');
  fs.writeFileSync(file, require('./disc-fixture').gcm());
  Object.assign(runtime.getConfig(), { game: 'colosseum', rom: file });
  const result = await runtime.checkDisc();
  assert.deepEqual(result.changed, ['main.dol', 'common.fsys']);
  const notice = runtime.getDiscNotice();
  assert.match(notice.message, /^This disc isn't the original Pokémon Colosseum \(it looks modified, as a fan hack is\)\./);
  runtime.handlers['copy-activity-log']();
  assert.ok(runtime.copied.at(-1).includes(`Your Pokémon Colosseum disc (${file}) isn't the original: its main.dol and common.fsys aren't the retail disc's.`));
  // read once a run
  assert.equal(await runtime.checkDisc(), null);
  assert.equal(runtime.handlers['disc-notice-seen'](null, notice.key), true);
  assert.equal(runtime.getDiscNotice(), null);
  const cache = JSON.parse(fs.readFileSync(path.join(runtime.root, 'disc-check.json'), 'utf8'));
  assert.deepEqual(cache.discs.map(entry => entry.noticed), [true]);
});
