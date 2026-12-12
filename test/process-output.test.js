'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const { spawn } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { createActivityLog } = require('../src/activity-log');
const { observeProcess, exitDescription, failureMessage, gameStopReason, vulkanDeviceLost, codePageDecoder, spawnFailed, inspectProgram, spawnDetails,
  spawnFailureMessage } = require('../src/process-output');

function start(script, output, options = {}, stdio = ['ignore', 'pipe', 'pipe']) {
  const child = spawn(process.execPath, ['-e', script], { stdio });
  const result = observeProcess(child, { output, ...options });
  return { child, result };
}

test('captures both pipes, blank lines, CRLF, carriage-return progress and final unterminated diagnostics', async () => {
  const log = createActivityLog(), lines = [];
  const { result } = start(`
    process.stdin.on('end', () => {
      process.stdout.write('stdin closed\\n\\n[1/2] Building\\r\\n[2/2] Linking\\rstdout tail');
      process.stderr.write('\\x1b[31m[OSPanic] Café failed\\x1b[0m');
      process.exitCode = 7;
    });
    process.stdin.resume();
  `, log.write, { capture: true, line: (text, stream) => lines.push({ text, stream }) });
  const status = await result;
  assert.equal(status.code, 7);
  assert.equal(status.signal, null);
  assert.equal(status.error, null);
  assert.equal(status.stdout, 'stdin closed\n\n[1/2] Building\r\n[2/2] Linking\rstdout tail');
  assert.equal(status.stderr, '\x1b[31m[OSPanic] Café failed\x1b[0m');
  assert.deepEqual(log.snapshot().filter(entry => entry.stream === 'stdout').map(entry => entry.text),
    ['stdin closed', '', '[1/2] Building', '[2/2] Linking', 'stdout tail']);
  assert.deepEqual(log.snapshot().filter(entry => entry.stream === 'stderr').map(entry => entry.text), ['[OSPanic] Café failed']);
  assert.ok(lines.some(entry => entry.text === 'stdout tail'));
  assert.ok(lines.some(entry => entry.text === '[OSPanic] Café failed'));
});

test('partial output appears before process exit and split UTF-8 remains intact in log and capture', { timeout: 5000 }, async t => {
  const log = createActivityLog();
  let signalPartial;
  const partialReady = new Promise(resolve => { signalPartial = resolve; });
  const { child, result } = start(`
    const bytes = Buffer.from('Café 🌞');
    process.on('message', () => {
      process.stdout.write(bytes.subarray(4));
      process.stderr.write('last error');
      process.disconnect();
    });
    process.stdout.write(bytes.subarray(0, 4));
  `, (text, stream, previous) => {
    const entry = log.write(text, stream, previous);
    if (text === 'Caf') signalPartial();
    return entry;
  }, { capture: true }, ['ignore', 'pipe', 'pipe', 'ipc']);
  t.after(() => { if (child.exitCode === null) child.kill('SIGKILL'); });
  await partialReady;
  assert.equal(child.exitCode, null);
  assert.deepEqual(log.snapshot().map(entry => entry.text), ['Caf']);
  child.send('finish');
  const status = await result;
  assert.equal(status.stdout, 'Café 🌞');
  assert.equal(status.stderr, 'last error');
  assert.deepEqual(log.snapshot().filter(entry => entry.stream === 'stdout').map(entry => entry.text), ['Café 🌞']);
});

test('lines in the Windows code page read as such beside UTF-8 lines', async () => {
  const log = createActivityLog(), lines = [];
  // The game's paths from getenv in CP1251, addr2line's in UTF-8, as in a Windows crash report.
  const { result } = start(`
    const cp1251 = Buffer.from([0xC8, 0xE2, 0xE0, 0xED]);  // Иван
    process.stderr.write(Buffer.concat([Buffer.from('[card] slot A: C:/Users/'), cp1251, Buffer.from(' 1488/card-a\\r\\n')]));
    process.stderr.write('at C:/Users/Иван 1488/msys64/fs_path.h:785\\n');
    process.stderr.write(Buffer.concat([Buffer.from('[sms_gx] shader cache: C:\\\\Users\\\\'), cp1251.subarray(0, 2)]));
    setTimeout(() => process.stderr.write(Buffer.concat([cp1251.subarray(2), Buffer.from(' 1488')])), 50);
  `, log.write, { capture: true, codePage: codePageDecoder(1251), line: text => lines.push(text) });
  const status = await result;
  assert.equal(status.stderr, '[card] slot A: C:/Users/Иван 1488/card-a\r\nat C:/Users/Иван 1488/msys64/fs_path.h:785\n' +
    '[sms_gx] shader cache: C:\\Users\\Иван 1488');
  assert.deepEqual(log.snapshot().map(entry => entry.text), ['[card] slot A: C:/Users/Иван 1488/card-a',
    'at C:/Users/Иван 1488/msys64/fs_path.h:785', '[sms_gx] shader cache: C:\\Users\\Иван 1488']);
  assert.deepEqual(lines, log.snapshot().map(entry => entry.text));
});

test('without a code page, a line that is not UTF-8 still shows', async () => {
  const log = createActivityLog();
  const { result } = start(`process.stdout.write(Buffer.from([0x41, 0xC8, 0xE2, 0x0A]))`, log.write, { codePage: null });
  await result;
  assert.deepEqual(log.snapshot().map(entry => entry.text), ['A\uFFFD\uFFFD']);
});

test('Windows code pages map to their decoders', () => {
  assert.equal(codePageDecoder(1251).decode(Buffer.from([0xC8, 0xE2, 0xE0, 0xED])), 'Иван');
  assert.equal(codePageDecoder(1252).decode(Buffer.from([0x43, 0x61, 0x66, 0xE9])), 'Café');
  assert.equal(codePageDecoder(932).decode(Buffer.from([0x83, 0x7D, 0x83, 0x8A, 0x83, 0x49])), 'マリオ');
  assert.equal(codePageDecoder(936).decode(Buffer.from([0xC2, 0xED, 0xC0, 0xEF, 0xB0, 0xC2])), '马里奥');
  assert.equal(codePageDecoder(65001), null);
  assert.equal(codePageDecoder(NaN), null);
  assert.equal(codePageDecoder(12345), null);
});

test('signal termination and spawn failure retain their actual cause', { timeout: 5000 }, async () => {
  const log = createActivityLog();
  const { child, result } = start('setInterval(() => {}, 1000)', log.write);
  child.kill('SIGTERM');
  const status = await result;
  assert.equal(status.code, null);
  assert.equal(status.signal, 'SIGTERM');
  assert.equal(exitDescription('Game', status.code, status.signal), 'Game terminated by SIGTERM');
  assert.equal(exitDescription('Build', 7, null), 'Build exited with code 7');

  const missing = spawn('/colosseum-launcher-nonexistent-command', [], { stdio: ['ignore', 'pipe', 'pipe'] });
  const failed = await observeProcess(missing, { output: log.write });
  assert.equal(failed.error.code, 'ENOENT');
});

test('Windows native statuses use hexadecimal and signed or unsigned codes mean the same exception', () => {
  for (const [code, name] of [[0xC0000374, 'heap corruption'], [0xC0000409, 'fast-fail'],
    [0xC00000FD, 'stack overflow'], [0xC0000005, 'access violation'], [0xCFFFFFFF, 'stopped responding and was closed']]) {
    const hex = code.toString(16).toUpperCase();
    for (const value of [code, code | 0])
      assert.ok(exitDescription('Game', value, null, 'win32').includes(`(0x${hex}: ${name})`));
  }
});

test('game failure messages never blame normal resource warnings or stage context', () => {
  for (const lines of [['Could not find customStages.bin', 'Delay Context: 5'], ['Delay Context: 10']]) {
    assert.equal(failureMessage('Game', { code: 127, signal: null }, lines, { game: true, platform: 'win32' }),
      'Game exited with code 127. See the activity log.');
    assert.equal(failureMessage('Game', { code: 0xC0000374, signal: null }, lines, { game: true, platform: 'win32' }),
      'Game exited with code 3221226356 (0xC0000374: heap corruption). See the activity log.');
  }
  assert.match(failureMessage('Build', { code: 1, signal: null }, ['fatal error: missing header']), /missing header/);
});

test('game exit codes that stand for an abort or a signal say so', () => {
  const report = 'The activity log has its crash report: Copy log there to add it to a bug report.';
  assert.equal(failureMessage('Game', { code: 3, signal: null }, [], { game: true, platform: 'win32' }),
    `Game exited with code 3 (abort: the game stopped itself after an error). ${report}`);
  assert.equal(failureMessage('Game', { code: 139, signal: null }, [], { game: true, platform: 'darwin' }),
    `Game exited with code 139 (SIGSEGV: the game crashed). ${report}`);
  assert.equal(failureMessage('Game', { code: 134, signal: null }, [], { game: true, platform: 'linux' }),
    `Game exited with code 134 (SIGABRT: the game crashed). ${report}`);
  // only the game's: a build tool's 3 or 139 is its own exit code
  assert.equal(failureMessage('Build', { code: 3, signal: null }, [], { platform: 'win32' }),
    'Build exited with code 3. See the activity log.');
  assert.equal(failureMessage('Build', { code: 139, signal: null }, [], { platform: 'linux' }),
    'Build exited with code 139. See the activity log.');
  // and the game's own codes, and 3 outside Windows, are left as they are
  assert.equal(failureMessage('Game', { code: 1, signal: null }, [], { game: true, platform: 'win32' }),
    'Game exited with code 1. See the activity log.');
  assert.equal(failureMessage('Game', { code: 3, signal: null }, [], { game: true, platform: 'linux' }),
    'Game exited with code 3. See the activity log.');
});

test('a game that stopped itself gives its reason, from the FATAL line of its crash report', () => {
  const reason = 'The game couldn\'t read its disc file (32 bytes at 0: Input/output error). Move it to a folder on this computer.';
  assert.equal(gameStopReason(`FATAL: ${reason}`), reason);
  assert.equal(gameStopReason('FATAL: module homes exhausted\r'), 'module homes exhausted');
  for (const other of ['The game crashed.', 'fatal: no such file', 'warning: FATAL: x', 'FATAL: ', '']) assert.equal(gameStopReason(other), '');
  assert.equal(failureMessage('Game', { code: 134, signal: null }, [], { game: true, platform: 'win32', stopReason: reason }), reason);
  assert.equal(failureMessage('Game', { code: 134, signal: null }, [], { game: true, platform: 'linux', stopReason: 'module homes exhausted' }),
    'module homes exhausted.');
  // only the game's: a build's FATAL line is its own output
  assert.equal(failureMessage('Build', { code: 1, signal: null }, [], { platform: 'linux', stopReason: reason }), 'Build exited with code 1. See the activity log.');
});

// The Nov 30 report: the activity log said only "✕ spawn UNKNOWN" when Windows wouldn't start pokemon-xd.exe. Node throws that
// from spawn() itself, with no file named (code UNKNOWN, errno -4094, syscall 'spawn').
function windowsUnknown() {
  return Object.assign(new Error('spawn UNKNOWN'), { code: 'UNKNOWN', errno: -4094, syscall: 'spawn' });
}

test('a game Windows will not start says which file, that it did not start, and what to do', () => {
  const error = windowsUnknown();
  const command = 'C:\\Users\\Ash\\Orre\\pokemon-xd\\build\\pokemon-xd.exe';
  assert.equal(spawnFailed(error), true);
  const found = { exists: true, isFile: true, size: 31457280, readable: true, header: 'MZ' };
  const message = spawnFailureMessage(error, { command, cwd: 'C:\\Users\\Ash\\Orre\\pokemon-xd', platform: 'win32', found });
  assert.match(message, /^Windows wouldn't start C:\\Users\\Ash\\Orre\\pokemon-xd\\build\\pokemon-xd\.exe \(spawn UNKNOWN\)\./);
  assert.match(message, /Antivirus or Windows Security/);
  assert.match(message, /Protection history/);
  assert.match(message, /add C:\\Users\\Ash\\Orre\\pokemon-xd\\build under Manage settings, Exclusions/);
  assert.match(message, /Smart App Control/);
  assert.match(message, /Rebuild game under Settings, Manage game/);
  assert.doesNotMatch(message, /memory card/i);
  // EPERM (access denied) and EACCES read the same
  for (const code of ['EPERM', 'EACCES'])
    assert.match(spawnFailureMessage({ code, syscall: 'spawn' }, { command, platform: 'win32', found }), new RegExp(`^Windows wouldn't start .+ \\(spawn ${code}\\)`));

  const details = spawnDetails(error, { command, cwd: 'C:\\Users\\Ash\\Orre\\pokemon-xd', found });
  assert.equal(details, "Couldn't start the program: code UNKNOWN, errno -4094, syscall spawn, file " +
    'C:\\Users\\Ash\\Orre\\pokemon-xd\\build\\pokemon-xd.exe (31457280 bytes, starts as a Windows program), folder C:\\Users\\Ash\\Orre\\pokemon-xd.');
});

test('a quarantined, emptied or damaged game file says so', () => {
  const command = 'C:\\Orre\\build\\pokemon-colosseum.exe';
  const gone = spawnFailureMessage(windowsUnknown(), { command, platform: 'win32', found: { exists: false, error: 'ENOENT' } });
  assert.match(gone, /^The game couldn't start: C:\\Orre\\build\\pokemon-colosseum\.exe isn't there \(spawn UNKNOWN\)\. Antivirus may have removed it/);
  assert.match(gone, /Protection history/);
  assert.match(gone, /Rebuild game/);
  const empty = spawnFailureMessage(windowsUnknown(), { command, platform: 'win32', found: { exists: true, isFile: true, size: 0, readable: true, header: '' } });
  assert.match(empty, /is damaged, so it isn't a program this computer can run \(spawn UNKNOWN\)/);
  const notProgram = spawnFailureMessage({ code: 'EFTYPE', syscall: 'spawn' }, { command, platform: 'win32',
    found: { exists: true, isFile: true, size: 4096, readable: true, header: '\0\0' } });
  assert.match(notProgram, /is damaged/);
  const folder = spawnFailureMessage({ code: 'ENOENT', syscall: 'spawn C:\\Orre\\build\\pokemon-colosseum.exe' },
    { command, cwd: 'C:\\Orre', platform: 'win32', folderFound: false, found: { exists: false, error: 'ENOENT' } });
  assert.match(folder, /its folder C:\\Orre isn't there/);
});

test('real spawn failures are recognised and explained; other errors are not', { timeout: 5000 }, async () => {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'colo-spawn-'));
  try {
    // Missing: Node reports ENOENT as an 'error' event, syscall "spawn <file>"
    const missingFile = path.join(folder, 'pokemon-xd');
    const missing = await observeProcess(spawn(missingFile, [], { stdio: ['ignore', 'pipe', 'pipe'] }), { output: () => null });
    assert.equal(spawnFailed(missing.error), true);
    assert.match(spawnFailureMessage(missing.error, { command: missingFile, found: inspectProgram(missingFile) }), /pokemon-xd isn't there \(spawn ENOENT\)/);

    if (process.platform !== 'win32') {
      // Not allowed to run: EACCES
      const damagedFile = path.join(folder, 'pokemon-colosseum');
      fs.writeFileSync(damagedFile, Buffer.from([0, 1, 2, 3]), { mode: 0o644 });
      let thrown = null;
      try { thrown = (await observeProcess(spawn(damagedFile, [], { stdio: ['ignore', 'pipe', 'pipe'] }), { output: () => null })).error; }
      catch (error) { thrown = error; }
      assert.equal(spawnFailed(thrown), true, `got ${thrown?.code} ${thrown?.syscall}`);
      assert.equal(thrown.code, 'EACCES');
      const found = inspectProgram(damagedFile);
      assert.deepEqual({ ...found }, { exists: true, isFile: true, size: 4, readable: true, header: '\0\x01' });
      assert.match(spawnFailureMessage(thrown, { command: damagedFile, found, platform: 'linux' }), /couldn't start: the system wouldn't run .+pokemon-colosseum \(spawn EACCES\)/);
    }
    assert.equal(spawnFailed(Object.assign(new Error('open'), { code: 'ENOENT', syscall: 'open' })), false);
    assert.equal(spawnFailed(Object.assign(new Error('x'), { code: 'EPIPE', syscall: 'spawn' })), false);
    assert.equal(spawnFailed(null), false);
    assert.deepEqual(inspectProgram(folder), { exists: true, isFile: false });
  } finally {
    fs.rmSync(folder, { recursive: true, force: true });
  }
});

test('a game that lost its graphics device under Vulkan is told from other stops', () => {
  // player reports 758a055d and c3bbc48b, and 8019c568's game, from before it said so in a FATAL line
  assert.equal(vulkanDeviceLost(new Error('the graphics driver stopped and reset (Vulkan: the device was lost), often from a heavy load on the graphics card.')), true);
  assert.equal(vulkanDeviceLost(Object.assign(new Error('Play Pokémon Colosseum exited with code 3.'),
    { output: ['[sms_gx] Vulkan: vkQueueSubmit failed (-4): the device was lost', '[sms_gx] GL thread: the game has waited 5 s for it'] })), true);
  assert.equal(vulkanDeviceLost(Object.assign(new Error('Play Pokémon Colosseum exited with code 3.'), { output: ['[sms_gx] Vulkan swapchain 1920x1080'] })), false);
  assert.equal(vulkanDeviceLost(new Error('Vulkan: out of memory for a 16384 KiB ring block')), false);
  assert.equal(vulkanDeviceLost(null), false);
});
