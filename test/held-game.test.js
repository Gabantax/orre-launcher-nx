'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const { spawn } = require('node:child_process');
const held = require('../src/held-game');

test('tasklist\'s answer names the program, or nothing when no task has that pid, in any language', () => {
  assert.equal(held.tasklistName('"colosseum.exe","4512","Console","1","812,404 K"\r\n'), 'colosseum.exe');
  assert.equal(held.tasklistName('\r\n"Discord.exe","4512","Console","1","90,112 K"\r\n'), 'Discord.exe');
  assert.equal(held.tasklistName('INFO: No tasks are running which match the specified criteria.\r\n'), '');
  assert.equal(held.tasklistName('INFORMATION: Aucune tâche en service ne correspond aux critères spécifiés.\r\n'), '');
});

test('the program is the game\'s by its name: Windows and macOS ignore case, Linux keeps a game updated while it ran', () => {
  assert.equal(held.sameProgram('Colosseum.EXE', 'colosseum.exe', 'win32'), true);
  assert.equal(held.sameProgram('Discord.exe', 'colosseum.exe', 'win32'), false);
  assert.equal(held.sameProgram('', 'colosseum.exe', 'win32'), false);
  assert.equal(held.sameProgram('xd (deleted)', 'xd', 'linux'), true);
  assert.equal(held.sameProgram('XD', 'xd', 'linux'), false);
  assert.equal(held.sameProgram('Colosseum', 'colosseum', 'darwin'), true);
});

test('Play waits for the program\'s name: tasklist, ps or /proc, and null when it can\'t be read', async () => {
  const execFile = answers => (command, args, options, callback) => {
    const [error, stdout] = answers[command];
    assert.equal(options.windowsHide, true);
    setImmediate(() => callback(error, stdout, ''));
  };
  const windows = stdout => held.programName(4512, { platform: 'win32', execFile: execFile({ tasklist: [null, stdout] }) });
  assert.equal(await windows('"colosseum.exe","4512","Console","1","812,404 K"\r\n'), 'colosseum.exe');
  assert.equal(await windows('INFO: No tasks are running which match the specified criteria.\r\n'), '');
  assert.equal(await held.programName(4512, { platform: 'win32', execFile: execFile({ tasklist: [Object.assign(new Error('timed out'), { killed: true }), ''] }) }), null);
  const mac = (error, stdout) => held.programName(77, { platform: 'darwin', execFile: execFile({ ps: [error, stdout] }) });
  assert.equal(await mac(null, '/Users/me/Library/Application Support/Orre Launcher/game/build/colosseum\n'), 'colosseum');
  assert.equal(await mac(Object.assign(new Error('exit 1'), { code: 1 }), ''), '');
  assert.equal(await mac(Object.assign(new Error('spawn ps ENOENT'), { code: 'ENOENT' }), ''), null);
  const linux = readlink => held.programName(77, { platform: 'linux', readlink });
  assert.equal(await linux(() => '/home/me/.config/orre/game/build/colosseum'), 'colosseum');
  assert.equal(await linux(() => { throw Object.assign(new Error('gone'), { code: 'ENOENT' }); }), '');
  assert.equal(await linux(() => { throw Object.assign(new Error('denied'), { code: 'EACCES' }); }), null);
  assert.equal(await held.programName(0, { platform: 'win32' }), '');
});

test('how long ago the old game started', () => {
  const now = Date.UTC(2026, 11, 12, 12);
  assert.equal(held.startedAgo(now - 20e3, now), 'less than a minute ago');
  assert.equal(held.startedAgo(now - 60e3, now), '1 minute ago');
  assert.equal(held.startedAgo(now - 42 * 60e3, now), '42 minutes ago');
  assert.equal(held.startedAgo(now - 5 * 3600e3, now), '5 hours ago');
  assert.equal(held.startedAgo(now - 3 * 864e5, now), '3 days ago');
  assert.equal(held.startedAgo(undefined, now), null);
});

test('Close the old game ends it: taskkill on Windows, a signal elsewhere', async t => {
  const calls = [];
  let running = true;
  const kill = (pid, signal) => {
    if (signal) calls.push(['kill', pid, signal]);
    if (signal === 'SIGKILL') running = false;
    if (!running) throw Object.assign(new Error('ESRCH'), { code: 'ESRCH' });
  };
  const sleep = async () => {};
  await held.endProgram(4512, { platform: 'win32', kill, sleep, wait: 50,
    execFile: (command, args, options, callback) => { calls.push([command, ...args]); running = false; callback(null, 'SUCCESS', ''); } });
  assert.deepEqual(calls, [['taskkill', '/PID', '4512', '/T', '/F']]);
  running = true;
  await assert.rejects(held.endProgram(4512, { platform: 'win32', kill, sleep, wait: 20,
    execFile: (command, args, options, callback) => callback(new Error('exit 128'), '', 'ERROR: Access is denied.') }), /Windows wouldn't end it \(ERROR: Access is denied\.\)/);
  // a program that ignores SIGTERM gets SIGKILL
  calls.length = 0;
  await held.endProgram(77, { platform: 'linux', kill, sleep, wait: 20 });
  assert.deepEqual(calls, [['kill', 77, 'SIGTERM'], ['kill', 77, 'SIGKILL']]);
  // and a real one on this computer
  const child = spawn(process.execPath, ['-e', 'setInterval(() => {}, 1000)'], { env: { ...process.env, ELECTRON_RUN_AS_NODE: '1' }, stdio: 'ignore' });
  t.after(() => { try { child.kill('SIGKILL'); } catch (_) { /* gone */ } });
  await new Promise(resolve => child.once('spawn', resolve));
  const exited = new Promise(resolve => child.once('exit', resolve));
  await held.endProgram(child.pid);
  await exited;
});
