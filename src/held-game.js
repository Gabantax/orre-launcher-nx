'use strict';

// A game left running from before (main.js heldGame): whether the pid its note names is still the game's program, for
// Play to wait for before it refuses, and ending it when the player chooses Close the old game.

const fs = require('node:fs');
const path = require('node:path');
const childProcess = require('node:child_process');

// The program's name in tasklist's CSV (/FO CSV /NH): its first field, '' when no line is a task (the "INFO: No tasks
// are running" line, in the system's own language).
function tasklistName(stdout) {
  const line = String(stdout).split(/\r?\n/).find(each => each.startsWith('"'));
  return line ? line.slice(1).split('"')[0] : '';
}

// Whether `name`, the program a pid runs, is the game's `exe`. Linux names a program replaced on disk since it started
// "colosseum (deleted)", as when the game was updated while the old one kept running.
function sameProgram(name, exe, platform = process.platform) {
  if (!name || !exe) return false;
  const own = String(name).replace(/ \(deleted\)$/, '');
  return platform === 'linux' ? own === exe : own.toLowerCase() === String(exe).toLowerCase();
}

// The name of the program pid runs: '' when nothing runs as pid, null when that can't be read (tasklist or ps failed
// or took too long).
async function programName(pid, { platform = process.platform, execFile = childProcess.execFile, readlink = fs.readlinkSync,
  timeout = 5000 } = {}) {
  if (!Number.isInteger(pid) || pid <= 0) return '';
  const run = (command, args) => new Promise(resolve =>
    execFile(command, args, { windowsHide: true, timeout }, (error, stdout) => resolve({ error, stdout: String(stdout ?? '') })));
  if (platform === 'linux') {
    try { return path.basename(readlink(`/proc/${pid}/exe`)); }
    catch (error) { return error.code === 'ENOENT' ? '' : null; }
  }
  if (platform === 'win32') {
    const { error, stdout } = await run('tasklist', ['/FI', `PID eq ${pid}`, '/FO', 'CSV', '/NH']);
    return error ? null : tasklistName(stdout);
  }
  // macOS: ps prints the program's path, and nothing (exit 1) for a pid that isn't running
  const { error, stdout } = await run('ps', ['-p', String(pid), '-o', 'comm=']);
  if (error) return error.code === 1 && !stdout.trim() ? '' : null;
  return path.basename(stdout.trim());
}

// How long ago a game noted at `at` started: "5 minutes ago", "2 hours ago", "3 days ago".
function startedAgo(at, now = Date.now()) {
  const minutes = Math.floor(Math.max(0, now - at) / 60000);
  const unit = (count, word) => `${count} ${word}${count === 1 ? '' : 's'} ago`;
  if (!Number.isFinite(minutes)) return null;
  if (minutes < 1) return 'less than a minute ago';
  if (minutes < 60) return unit(minutes, 'minute');
  if (minutes < 48 * 60) return unit(Math.floor(minutes / 60), 'hour');
  return unit(Math.floor(minutes / 1440), 'day');
}

const alive = (pid, kill) => { try { kill(pid, 0); return true; } catch (error) { return error.code === 'EPERM'; } };

// Ends pid and what it started (Windows' taskkill /T /F; elsewhere SIGTERM, then SIGKILL), and waits up to `wait` ms for
// it to go. Throws when it is still running then.
async function endProgram(pid, { platform = process.platform, execFile = childProcess.execFile, kill = process.kill.bind(process),
  wait = 5000, sleep = ms => new Promise(resolve => setTimeout(resolve, ms)) } = {}) {
  const gone = async until => {
    for (const end = Date.now() + until; Date.now() < end;) { if (!alive(pid, kill)) return true; await sleep(100); }
    return !alive(pid, kill);
  };
  if (platform === 'win32') {
    const said = await new Promise(resolve => execFile('taskkill', ['/PID', String(pid), '/T', '/F'], { windowsHide: true, timeout: wait },
      (error, stdout, stderr) => resolve(error ? String(stderr || stdout || error.message).trim() : '')));
    if (await gone(wait)) return;
    throw new Error(`Windows wouldn't end it${said ? ` (${said})` : ''}.`);
  }
  try { kill(pid, 'SIGTERM'); } catch (error) { if (error.code === 'ESRCH') return; throw error; }
  if (await gone(wait / 2)) return;
  try { kill(pid, 'SIGKILL'); } catch (error) { if (error.code === 'ESRCH') return; throw error; }
  if (!(await gone(wait / 2))) throw new Error('it is still running.');
}

module.exports = { tasklistName, sameProgram, programName, startedAgo, endProgram };
