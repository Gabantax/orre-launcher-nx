'use strict';

const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { cleanOutputLine, failureReason } = require('./progress');

const WINDOWS_STATUSES = new Map([
  [0xC0000005, 'access violation'],
  [0xC0000017, 'out of memory'],
  [0xC000001D, 'illegal instruction'],
  [0xC0000094, 'integer division by zero'],
  [0xC00000FD, 'stack overflow'],
  [0xC0000135, 'DLL not found'],
  [0xC0000139, 'DLL entry point not found'],
  [0xC0000142, 'DLL initialization failed'],
  [0xC0000374, 'heap corruption'],
  [0xC0000409, 'fast-fail'],
  [0xC0000602, 'fail-fast exception'],
  // the status Windows ends a program with when it stopped responding and the player chose to close it
  [0xCFFFFFFF, 'stopped responding and was closed']
]);

// Windows programs print in UTF-8 (MSYS2's tools, addr2line) or in the
// system's ANSI code page (the game's paths, which come from getenv), and the
// game's crash report has both. A line that isn't UTF-8 is read in the code
// page, so a Windows user name in Cyrillic shows as Иван, not as ����.
const CODE_PAGE_LABELS = new Map([[932, 'shift_jis'], [936, 'gbk'], [949, 'euc-kr'], [950, 'big5']]);

function codePageDecoder(page) {
  if (!Number.isInteger(page) || page <= 0 || page === 65001) return null;
  try { return new TextDecoder(CODE_PAGE_LABELS.get(page) || `windows-${page}`); } catch { return null; }
}

// Looked up the first time a line isn't UTF-8, which is rare.
let windowsDecoder;
function windowsCodePage(platform = process.platform) {
  if (windowsDecoder !== undefined) return windowsDecoder;
  windowsDecoder = null;
  if (platform !== 'win32') return null;
  try {
    const reg = path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'reg.exe');
    const out = execFileSync(reg, ['query', 'HKLM\\SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage', '/v', 'ACP'],
      { encoding: 'utf8', windowsHide: true, timeout: 5000, stdio: ['ignore', 'pipe', 'ignore'] });
    windowsDecoder = codePageDecoder(Number(/\bACP\s+REG_SZ\s+(\d+)/i.exec(out)?.[1]));
  } catch {}
  return windowsDecoder;
}

// A partial line keeps an incomplete UTF-8 character back until the rest of it arrives.
function decodeLine(bytes, fallback, partial = false) {
  try {
    return new TextDecoder('utf-8', { fatal: true }).decode(bytes, { stream: partial });
  } catch {
    const decoder = fallback();
    return decoder ? decoder.decode(bytes) : Buffer.from(bytes).toString('utf8');
  }
}

// Complete lines, each decoded on its own, with their line endings.
function decodeLines(bytes, fallback) {
  let text = '', start = 0;
  for (let i = 0; i < bytes.length; ++i) {
    if (bytes[i] !== 0x0A && bytes[i] !== 0x0D) continue;
    if (i > start) text += decodeLine(bytes.subarray(start, i), fallback);
    text += bytes[i] === 0x0A ? '\n' : '\r';
    start = i + 1;
  }
  return text;
}

// Each pipe keeps its own undecoded bytes and partial line. Show partial output
// as it arrives, then update that entry instead of duplicating it at the next chunk.
// codePage: the decoder for lines that aren't UTF-8 (default: Windows' ANSI code page).
function observeProcess(child, { output, line = () => {}, capture = false, codePage } = {}) {
  const fallback = () => (codePage !== undefined ? codePage : windowsCodePage());
  return new Promise(resolve => {
    const readers = [];
    const captured = { stdout: '', stderr: '' };
    let error = null;
    for (const stream of ['stdout', 'stderr']) {
      let rest = Buffer.alloc(0), pending = '', entry = null, afterCR = false;
      function publish(text = pending) {
        text = cleanOutputLine(text);
        if (!entry || entry.text !== text) entry = output(text, stream, entry);
      }
      function consume(text) {
        if (capture) captured[stream] += text;
        let start = 0;
        for (let i = 0; i < text.length; ++i) {
          const character = text[i];
          if (afterCR && character === '\n') { afterCR = false; start = i + 1; continue; }
          afterCR = false;
          if (character !== '\r' && character !== '\n') continue;
          pending += text.slice(start, i);
          publish();
          line(cleanOutputLine(pending), stream, entry);
          pending = ''; entry = null;
          afterCR = character === '\r';
          start = i + 1;
        }
        pending += text.slice(start);
        if (pending) publish();
      }
      // Line endings are single bytes in UTF-8 and in every ANSI code page.
      function receive(bytes) {
        rest = rest.length ? Buffer.concat([rest, bytes]) : bytes;
        const end = Math.max(rest.lastIndexOf(0x0A), rest.lastIndexOf(0x0D)) + 1;
        if (end) {
          consume(decodeLines(rest.subarray(0, end), fallback));
          rest = rest.subarray(end);
        }
        if (rest.length) {
          const partial = decodeLine(rest, fallback, true);
          if (partial) publish(partial);
        }
      }
      child[stream].on('data', receive);
      readers.push(() => {
        if (rest.length) consume(decodeLine(rest, fallback));
        rest = Buffer.alloc(0);
        if (pending) line(cleanOutputLine(pending), stream, entry);
      });
    }
    child.on('error', value => { error = value; });
    child.on('close', (code, signal) => {
      for (const end of readers) end();
      resolve({ code, signal, error, ...captured });
    });
  });
}

function exitDescription(label, code, signal, platform = process.platform) {
  if (signal) return `${label} terminated by ${signal}`;
  const status = Number.isInteger(code) ? code >>> 0 : 0;
  const native = platform === 'win32' && status >= 0x80000000;
  const detail = native ? ` (0x${status.toString(16).toUpperCase().padStart(8, '0')}${WINDOWS_STATUSES.has(status) ? `: ${WINDOWS_STATUSES.get(status)}` : ''})` : '';
  return `${label} exited with code ${code}${detail}`;
}

// The signals Linux and macOS number alike, for naming another platform's than
// this computer's (whose own table, os.constants.signals, Windows numbers its own way).
const POSIX_SIGNALS = {
  SIGHUP: 1, SIGINT: 2, SIGQUIT: 3, SIGILL: 4, SIGTRAP: 5, SIGABRT: 6, SIGFPE: 8, SIGKILL: 9, SIGSEGV: 11,
  SIGPIPE: 13, SIGALRM: 14, SIGTERM: 15,
};

// What a game exit code means when it isn't the game's own: on Windows, 3 is
// abort() (the C runtime's exit code for it, after the game's crash report);
// elsewhere a shell that ran the game reports a signal as 128 + its number.
function gameExitCause(code, platform = process.platform) {
  if (!Number.isInteger(code)) return '';
  if (platform === 'win32') return code === 3 ? 'abort: the game stopped itself after an error' : '';
  if (code <= 128 || code >= 160) return '';
  const signals = platform === process.platform ? os.constants.signals : POSIX_SIGNALS;
  const name = Object.keys(signals).find(key => signals[key] === code - 128);
  return name ? `${name}: the game crashed` : '';
}

// The reason the game gave when it stopped itself, from the FATAL line at the top of its crash report, or ''.
function gameStopReason(value) {
  const match = /^FATAL: (.+)$/.exec(String(value).trim());
  return match ? match[1].trim() : '';
}

// Whether a game that stopped had lost its graphics device under Vulkan: the driver stopped and reset. Its FATAL line
// says so, or, from a game without one, the last lines it printed.
//   [sms_gx] Vulkan: vkQueueSubmit failed (-4): the device was lost
function vulkanDeviceLost(error) {
  return [error?.message, ...(Array.isArray(error?.output) ? error.output : [])]
    .some(line => /\bVulkan\b.*\bthe device was lost\b/i.test(String(line ?? '')));
}

function failureMessage(label, result, recent, { game = false, platform = process.platform, stopReason = '' } = {}) {
  // The game's own words, when it stopped itself for a reason (play adds where its crash report is)
  if (game && stopReason) return /[.!?]$/.test(stopReason) ? stopReason : `${stopReason}.`;
  const native = platform === 'win32' && Number.isInteger(result.code) && (result.code >>> 0) >= 0x80000000;
  // Game reports contain ordinary warnings and stage state. They do not tell
  // us what caused an abrupt exit, so quote only the actual process status.
  const reason = game || result.signal || native ? '' : failureReason(recent);
  const cause = game && !result.signal && !native ? gameExitCause(result.code, platform) : '';
  if (cause) {
    return `${exitDescription(label, result.code, result.signal, platform)} (${cause}). ` +
      'The activity log has its crash report: Copy log there to add it to a bug report.';
  }
  return `${exitDescription(label, result.code, result.signal, platform)}${reason ? `: ${reason}` : ''}. See the activity log.`;
}

// A program that couldn't be started at all fails in spawn() with one of these libuv codes, and no exit code. On Windows
// UNKNOWN is a refusal libuv has no name for: ERROR_VIRUS_INFECTED (225) when antivirus flags the file, a group policy
// (1260) or Smart App Control (4551). EPERM is ERROR_ACCESS_DENIED, often antivirus holding the file; EFTYPE is
// ERROR_BAD_EXE_FORMAT, a file that isn't a program for this computer, as when it was cut short or emptied.
const SPAWN_CODES = new Set(['UNKNOWN', 'EACCES', 'EPERM', 'ENOENT', 'EFTYPE', 'ENOEXEC', 'EISDIR', 'ENOTDIR']);

function spawnFailed(error) {
  return Boolean(error) && SPAWN_CODES.has(error.code) && /^spawn\b/.test(String(error.syscall || ''));
}

// What is at `file`, for saying why it didn't start: there or not, its size, and whether it opens and starts the way a
// Windows program does ("MZ").
function inspectProgram(file, fileSystem = fs) {
  let stat;
  try { stat = fileSystem.statSync(file); } catch (error) { return { exists: false, error: error.code || error.message }; }
  if (!stat.isFile()) return { exists: true, isFile: false };
  const found = { exists: true, isFile: true, size: stat.size, readable: true, header: '' };
  try {
    const handle = fileSystem.openSync(file, 'r');
    try {
      const bytes = Buffer.alloc(2);
      found.header = bytes.subarray(0, fileSystem.readSync(handle, bytes, 0, 2, 0)).toString('latin1');
    } finally { fileSystem.closeSync(handle); }
  } catch (error) { Object.assign(found, { readable: false, error: error.code || error.message }); }
  return found;
}

function describeProgram(found) {
  if (!found) return '';
  if (!found.exists) return `not there (${found.error})`;
  if (!found.isFile) return 'not a file';
  return `${found.size} bytes${found.readable ? (found.header === 'MZ' ? ', starts as a Windows program' : '') : `, can't be opened (${found.error})`}`;
}

// The activity log's line with everything the error and the file say, for a bug report.
function spawnDetails(error, { command, cwd, found, folderFound = true } = {}) {
  const parts = [`code ${error.code}`];
  if (error.errno !== undefined) parts.push(`errno ${error.errno}`);
  if (error.syscall) parts.push(`syscall ${error.syscall}`);
  if (error.path && error.path !== command) parts.push(`path ${error.path}`);
  if (command) parts.push(`file ${command}${found ? ` (${describeProgram(found)})` : ''}`);
  if (cwd) parts.push(`folder ${cwd}${folderFound ? '' : ' (not there)'}`);
  return `Couldn't start the program: ${parts.join(', ')}.`;
}

// What to tell the player when the game didn't start at all (spawnFailed): which file, that it didn't start, the likely
// cause and what to do. `found` is inspectProgram(command); `folderFound`, whether the folder it starts in is there.
function spawnFailureMessage(error, { command, cwd, label = 'The game', platform = process.platform, found = null, folderFound = true } = {}) {
  const said = `spawn ${error.code}`;
  const rebuild = 'choose Rebuild game under Settings, Manage game to build it again';
  if (!folderFound && cwd) return `${label} couldn't start: its folder ${cwd} isn't there (${said}). Set the game up again from the main screen.`;
  if (found ? !found.exists : error.code === 'ENOENT') {
    return `${label} couldn't start: ${command} isn't there (${said}). Antivirus may have removed it: restore it from ` +
      `your antivirus's quarantine${platform === 'win32' ? ' (Windows Security, Virus & threat protection, Protection history)' : ''} ` +
      `and allow the game's folder there, or ${rebuild}.`;
  }
  const damaged = ['EFTYPE', 'ENOEXEC'].includes(error.code) || found?.isFile && (found.size === 0 || platform === 'win32' && found.readable && found.header !== 'MZ');
  if (damaged) {
    return `${label} couldn't start: ${command} is damaged, so it isn't a program this computer can run (${said}). ` +
      `Antivirus can leave a file like this after taking out what it flagged: allow the game's folder in your antivirus, then ${rebuild}.`;
  }
  if (platform === 'win32') {
    return `Windows wouldn't start ${command} (${said}). Antivirus or Windows Security usually causes this, by blocking ` +
      'the game or putting it in quarantine. Open Windows Security, Virus & threat protection, Protection history: if it ' +
      `blocked or quarantined the game, allow or restore it, and add ${path.win32.dirname(command)} under Manage settings, ` +
      'Exclusions. Smart App Control (App & browser control) can also block a game built on your computer. Then play ' +
      `again; if the file is gone, ${rebuild}.`;
  }
  return `${label} couldn't start: the system wouldn't run ${command} (${said}). Security software may be blocking it, or ` +
    `the file isn't allowed to run, as on a drive mounted without permission to run programs: allow it, or ${rebuild}.`;
}

// What the launcher's tasks run with; the game gets LD_PRELOAD as it is. Started from Steam, it holds Steam's overlay,
// which is for the game: in a build every program would load it, and its 32-bit copy makes each one print an error.
// Those lines would fill the log and read as the reason a build failed.
function taskEnvironment(env) {
  const { LD_PRELOAD, ...rest } = env;
  return rest;
}

module.exports = { observeProcess, exitDescription, failureMessage, gameStopReason, vulkanDeviceLost, codePageDecoder, taskEnvironment,
  spawnFailed, inspectProgram, spawnDetails, spawnFailureMessage };
