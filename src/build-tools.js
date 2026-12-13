'use strict';

const fs = require('node:fs');
const path = require('node:path');
const https = require('node:https');
const crypto = require('node:crypto');
const { spawn, spawnSync } = require('node:child_process');

const assets = require('./tool-assets.json');
const TOOLSET = assets.toolset;
const macAssets = require('./mac-tool-assets.json');
const macTools = require('./mac-tools');
const { prependWindowsPath } = require('./windows-path');
const { retrying, httpError } = require('./retry');
let macInspection;
let macCheck;
let macCheckedAt = 0;

async function check(userData, { platform = process.platform, env = process.env, refresh = false, timeout } = {}) {
  if (platform !== 'darwin') return status(userData, platform, env);
  if (refresh || !macInspection || Date.now() - macCheckedAt > 15000) {
    if (!macCheck) macCheck = macTools.inspect(environment(userData, env, platform), { timeout }).then(result => {
      macInspection = result;
      macCheckedAt = Date.now();
    }).finally(() => { macCheck = null; });
    await macCheck;
  }
  return status(userData, platform, env);
}

function toolsetFor(platform = process.platform, arch = process.arch) {
  const manifest = platform === 'darwin' ? macAssets : assets;
  return manifest.platforms[platform === 'darwin' ? arch : platform]?.toolset || manifest.toolset;
}

function platformId(platform = process.platform, arch = process.arch) {
  return platform === 'darwin' ? `macos-${arch}` : platform === 'win32' ? 'windows-x64' : 'linux-x64';
}

function rootFor(userData, platform = process.platform) {
  const legacy = legacyRootFor(userData, platform);
  const expected = platform === 'darwin' ? macAssets.platforms[process.arch] : assets.platforms[platform];
  // Nothing published yet: the first toolset is being prepared here.
  if (!expected) return legacy;
  // Reuse an existing matching installation in place. Its compiled games may
  // embed this path. New archives get their own immutable location.
  try {
    const marker = JSON.parse(fs.readFileSync(path.join(legacy, 'ready.json'), 'utf8'));
    if (marker.toolset === toolsetFor(platform) && marker.archiveSha256 === expected.sha256) return legacy;
  } catch (_) { /* new tool installation */ }
  return `${legacy}-${expected.sha256.slice(0, 12)}`;
}

function legacyRootFor(userData, platform = process.platform) {
  return path.join(userData, 'build-tools', platformId(platform));
}

// The Windows toolset's GCC version: GCC runs its compilers (cc1plus.exe) and
// linker driver from lib/gcc/<target>/<version>. A new toolset with another
// GCC fails scripts/smoke-build-tools.js until this changes with it.
const WINDOWS_GCC = '16.2.0';

// Files each private toolset must keep. Antivirus can delete an executable
// after unpacking (ninja.exe on Windows), or while the game builds (cc1plus.exe),
// which leaves the build unable to run; a tool missing any of them is set up again.
const TOOL_FILES = {
  darwin: [...['clang', 'clang++', 'git', 'cmake', 'ninja', 'python3', 'make', 'patch', 'rsync', 'llvm-objcopy', 'llvm-nm', 'ld.lld']
    .map(name => path.join('env', 'bin', name)), path.join('env', 'zig', 'zig')],
  win32: ['usr/bin/bash.exe', 'usr/bin/git.exe', 'usr/bin/patch.exe', 'usr/bin/rsync.exe',
    'mingw64/bin/gcc.exe', 'mingw64/bin/g++.exe', 'mingw64/bin/as.exe', 'mingw64/bin/ld.exe', 'mingw64/bin/objcopy.exe',
    'mingw64/bin/nm.exe', 'mingw64/bin/windres.exe', 'mingw64/bin/cmake.exe', 'mingw64/bin/ninja.exe', 'mingw64/bin/python.exe',
    'mingw64/lib/libSDL2.a', 'mingw64/include/SDL2/SDL.h', 'llvm-mingw/bin/clang-19.exe',
    ...['cc1.exe', 'cc1plus.exe', 'collect2.exe'].map(name => `mingw64/lib/gcc/x86_64-w64-mingw32/${WINDOWS_GCC}/${name}`),
    'mingw64/x86_64-w64-mingw32/bin/as.exe', 'mingw64/x86_64-w64-mingw32/bin/ld.exe'].map(file => path.join('msys64', ...file.split('/'))),
  linux: [...['g++', 'git', 'cmake', 'ninja', 'python3', 'make', 'patch', 'rsync', 'objcopy', 'nm'].map(name => path.join('env', 'bin', name)),
    path.join('env', 'lib', 'libSDL2-2.0.so.0'), path.join('env', 'zig', 'zig')]
};

// Where the Windows toolset's programs and their DLLs are, to find damaged ones (changedPrograms).
const WINDOWS_PROGRAM_FOLDERS = ['usr/bin', 'mingw64/bin', 'mingw64/x86_64-w64-mingw32/bin',
  `mingw64/lib/gcc/x86_64-w64-mingw32/${WINDOWS_GCC}`, 'llvm-mingw/bin'].map(folder => path.join('msys64', ...folder.split('/')));

// With them, Python's own library: its extension modules (lib-dynload) and the modules beside them and in encodings,
// which antivirus can take out of it (toolPythonProblem).
function windowsCheckedFolders(fresh) {
  const lib = path.join('msys64', 'mingw64', 'lib');
  let pythons = [];
  try { pythons = fs.readdirSync(path.join(fresh, lib)).filter(name => /^python3\.\d+$/.test(name)); } catch (_) { /* none */ }
  return [...WINDOWS_PROGRAM_FOLDERS.map(folder => [folder, /\.(?:exe|dll)$/i]),
    ...pythons.flatMap(name => [[path.join(lib, name), /\.py$/i], [path.join(lib, name, 'encodings'), /\.py$/i],
      [path.join(lib, name, 'lib-dynload'), /\.(?:pyd|dll)$/i]])];
}

// The programs, DLLs and Python modules in an installed Windows toolset that aren't what its archive, just unpacked to
// `fresh`, has: changed on the disk since, missing, or unreadable. Null on other systems, where setup rewrites paths
// inside them.
async function changedPrograms(installed, fresh, platform = process.platform) {
  if (platform !== 'win32') return null;
  const changed = [];
  for (const [folder, kind] of windowsCheckedFolders(fresh)) {
    let names;
    try { names = fs.readdirSync(path.join(fresh, folder)); } catch (_) { continue; }
    for (const name of names) {
      if (!kind.test(name)) continue;
      const now = path.join(installed, folder, name), original = path.join(fresh, folder, name);
      let same = false;
      try {
        same = fs.statSync(now).size === fs.statSync(original).size && await hashFile(now) === await hashFile(original);
      } catch (_) { /* missing, or the disk can't read it */ }
      if (!same) changed.push(path.join(folder, name));
    }
  }
  return changed;
}

// The files an installation of this release's tools lacks, or null when
// there is none (not set up yet, or an older toolset).
function missingTools(userData, platform = process.platform) {
  const root = rootFor(userData, platform);
  try {
    const installed = JSON.parse(fs.readFileSync(path.join(root, 'ready.json'), 'utf8'));
    if (installed.toolset !== toolsetFor(platform)) return null;
    const expected = platform === 'darwin' ? macAssets.platforms[process.arch] : assets.platforms[platform];
    if (expected && installed.archiveSha256 !== expected.sha256) return null;
  } catch (_) { return null; }
  return missingFiles(root, platform);
}

function missingFiles(root, platform) {
  return (TOOL_FILES[platform] || TOOL_FILES.linux).filter(file => !fs.existsSync(path.join(root, file)));
}

function privateReady(userData, platform = process.platform) {
  return missingTools(userData, platform)?.length === 0;
}

// Names the deleted files, and on Windows the likely cause and the folder to exclude.
function missingToolsMessage(userData, missing, platform = process.platform) {
  const names = missing.slice(0, 4).map(file => path.basename(file)).join(', ') +
    (missing.length > 4 ? ` and ${missing.length - 4} more` : '');
  return `The build tools are missing ${names}.` + (platform === 'win32'
    ? ` Antivirus usually deletes them: restore them from its quarantine, or exclude ${path.dirname(rootFor(userData, platform))} from scanning.`
    : '');
}

// The error to show for a failed build when the tools lost files since setup.
function deletedToolsError(userData, platform = process.platform) {
  const missing = missingTools(userData, platform);
  return missing?.length ? new Error(`${missingToolsMessage(userData, missing, platform)} Then try again: ` +
    'the launcher sets the build tools up again.') : null;
}

// What a Windows build prints when Windows won't run one of its tools, as when
// antivirus quarantines or blocks ninja.exe or cc1plus.exe while the game
// builds: [pattern, the tool's group or null, the reason's group or null].
const BLOCKED_TOOL = [
  // g++.exe: fatal error: cannot execute 'cc1plus': CreateProcess: No such file or directory
  [/cannot execute '([^']+)': CreateProcess: (.+)/i, 1, 2],
  // clang++: error: unable to execute command: Couldn't execute program 'C:\...\ld.exe': Access is denied.
  [/unable to execute command: .*?'([^']+\.exe)'(?::\s*(.+))?/i, 1, 2],
  // ninja: fatal: CreateProcess: Access is denied
  [/CreateProcess(?: failed)?: (Access is denied|The system cannot find the file specified)/i, null, 1],
  // bash: /mingw64/bin/ninja.exe: Permission denied
  [/([^\s:'"]+\.exe): (Permission denied|Access is denied|cannot execute binary file)/i, 1, 2],
  // Windows' own refusal (ERROR_VIRUS_INFECTED)
  [/(Operation did not complete successfully because the file contains a virus or potentially unwanted software)/i, null, 1]
];

// The error to show for a failed Windows build whose output says Windows
// wouldn't run one of the build tools, or null.
function blockedToolError(userData, lines = [], platform = process.platform) {
  if (platform !== 'win32') return null;
  for (const line of [...lines].reverse()) {
    for (const [pattern, toolGroup, reasonGroup] of BLOCKED_TOOL) {
      const match = String(line).match(pattern);
      if (!match) continue;
      const named = toolGroup ? match[toolGroup] : String(line).match(/([^\s\\/:'"]+\.exe)\b/i)?.[1];
      const tool = named ? path.win32.basename(named.replace(/\//g, '\\')).replace(/^(?!.*\.\w+$)(.+)$/, '$1.exe') : 'one of the build tools';
      const reason = reasonGroup && match[reasonGroup] ? ` (${match[reasonGroup].trim().replace(/\.$/, '')})` : '';
      return Object.assign(new Error(`Windows wouldn't run ${tool} while building the game${reason}. Antivirus usually ` +
        `causes this: restore ${named ? 'it' : 'the build tools'} from your antivirus's quarantine if it took ${named ? 'it' : 'any'}, and allow ` +
        `${path.dirname(rootFor(userData, platform))} in your antivirus (in Windows Security: Virus & threat protection, ` +
        'Manage settings, Exclusions), then try again: the launcher sets up any build tools that are missing again.'),
      { blockedTool: tool });
    }
  }
  return null;
}

// Out of disk space, as Node (ENOSPC), Windows, MSYS2's pacman, Git, tar and
// the compilers say it.
const DISK_FULL = /\bENOSPC\b|No space left on device|There is not enough space on the disk|not enough free disk space|too full: \d+ blocks needed|\bdisk (?:is )?full\b|ERROR_DISK_FULL/i;

// MSYS2 starts programs with its own fork(), which copies the parent's DLL data
// into the child at the same addresses. Windows Security's "Force randomization
// for images (Mandatory ASLR)" loads the DLLs elsewhere, so every fork fails
// (git clone, bash, make), and trying again fails the same way:
//   0 [main] git-remote-https 1234 child_copy: dll data read copy failed, 0x…..0x…, done 0, windows pid 5678, Win32 error 299
//   error: cannot fork() for remote-https: Resource temporarily unavailable
const FORK_FAILED = /child_copy: .*copy failed|\bWin32 error 299\b|cannot fork\(\)|\bfork: (?:retry: )?Resource temporarily unavailable|died waiting for dll loading|address space needed by .+ is already occupied/i;

// The error's message and the output of the step that failed (launch()'s
// error.output), or the output lines themselves.
function errorLines(error) {
  if (!error) return [];
  if (Array.isArray(error)) return error.map(String);
  return [error.message, ...(Array.isArray(error.output) ? error.output : [])].filter(Boolean).map(String);
}

// The last line that matches, trimmed for the message.
function saidLine(pattern, error) {
  const line = errorLines(error).reverse().find(text => pattern.test(text));
  return line && line.trim().replace(/\s+/g, ' ').slice(0, 200).replace(/[.\s]+$/, '');
}

// Windows' tar (bsdtar) says only "Write failed" for each file it can't write on a full drive, which antivirus
// can cause too, so those lines count as a full drive only when the drive is short of space:
//   x msys64/usr/bin/testpkg.exe: Write failed
const WRITE_FAILED = /\bWrite failed\b|\bwrite error\b|\bshort write\b/i;

// Free bytes on the drive holding `folder` (or the nearest folder above it that exists), or null when that
// can't be read.
function freeSpace(folder, { statfs = fs.statfsSync } = {}) {
  if (!folder || typeof statfs !== 'function') return null;
  try {
    let at = path.resolve(folder);
    while (!fs.existsSync(at) && path.dirname(at) !== at) at = path.dirname(at);
    const found = statfs(at);
    const free = Number(found.bavail) * Number(found.bsize);
    return Number.isFinite(free) && free >= 0 ? free : null;
  } catch (_) { return null; }
}

// The space setting up the build tools takes: the archive, about six and a half times its size once unpacked
// (the Linux tools: 551 MB, 3.4 GB unpacked), and room to spare; 4 GiB when the archive's size isn't known.
function toolsSpaceNeeded(platform = process.platform, arch = process.arch) {
  const size = Number((platform === 'darwin' ? macAssets.platforms[arch] : assets.platforms[platform])?.size);
  return size > 0 ? size * 8 : 4 * 1024 ** 3;
}

function sizeText(bytes) {
  return bytes >= 1024 ** 3 ? `${(bytes / 1024 ** 3).toFixed(1)} GB` : `${Math.round(bytes / 1024 ** 2)} MB`;
}

// The first of `folders` whose drive has less free space than the build tools need, as { folder, free }, for
// a failed step that only says a write failed (or failed unpacking the build tools, error.unpackFailed),
// or null. A drive whose free space can't be read is not counted.
function spaceShortage(error, { folders = [], free = freeSpace, needed = toolsSpaceNeeded() } = {}) {
  if (!error || !(error.unpackFailed || saidLine(WRITE_FAILED, error))) return null;
  for (const folder of folders.filter(Boolean)) {
    const bytes = free(folder);
    if (bytes !== null && bytes !== undefined && bytes < needed) return { folder, free: bytes };
  }
  return null;
}

// `options` (folders, free, needed: spaceShortage) also counts writes that failed on a drive short of space.
function outOfSpace(error, options) {
  return Boolean(error?.code === 'ENOSPC' || saidLine(DISK_FULL, error) || (options && spaceShortage(error, options)));
}

function forkFailed(error, platform = process.platform) {
  return platform === 'win32' && Boolean(saidLine(FORK_FAILED, error));
}

// The error to show for a Windows step whose MSYS2 programs couldn't fork(), or null.
function forkFailedError(error, platform = process.platform) {
  if (error?.buildHint || !forkFailed(error, platform)) return null;
  return Object.assign(new Error('Windows stopped the build tools from starting their own programs ' +
    `(${saidLine(FORK_FAILED, error)}). Windows Security's Mandatory ASLR setting usually causes this: open Windows Security, ` +
    'App & browser control, Exploit protection settings, and set "Force randomization for images (Mandatory ASLR)" ' +
    'back to "Use default (Off)". Then restart the computer and try again.'), { buildHint: 'mandatory-aslr', noReport: true });
}

// A program the build started that Windows couldn't start: STATUS_DLL_INIT_FAILED, which Ninja, Python and the
// game's tools print as 3221225794 (or -1073741502, or 0xC0000142). One of its DLLs refused to start in that
// process, which comes and goes: other programs, often security software, overlays or screen recorders, that load
// their own DLLs into every program, or too many programs starting at once.
//   FAILED: [code=3221225794] build/obj/game/gba/gba_misc.o
//   cxxnames: c++filt -n exited with code 3221225794 (0xC0000142: Windows could not start it) on 3 tries ...
// Game versions before that said only that c++filt printed nothing, which on Windows is the same failure:
//   cxxnames: c++filt -n did not demangle _ZN4colo5probeEPKcl (it printed '')
const DLL_INIT_FAILED = /\b(?:3221225794|0xC0000142)\b|-1073741502\b|STATUS_DLL_INIT_FAILED|application was unable to start correctly|did not demangle \S+ \(it printed ''\)/i;

function dllInitFailed(error, platform = process.platform) {
  return platform === 'win32' && Boolean(saidLine(DLL_INIT_FAILED, error));
}

// The error to show for a Windows step whose programs Windows couldn't start (0xC0000142), or null.
function dllInitFailedError(error, platform = process.platform) {
  if (error?.buildHint || !dllInitFailed(error, platform)) return null;
  return Object.assign(new Error('Windows could not start some of the build\'s programs ' +
    `(${saidLine(DLL_INIT_FAILED, error)}; 0xC0000142 means a DLL failed to start inside them). Programs that put ` +
    'their own DLLs into every other program usually cause this: antivirus, overlays and screen recorders (such as ' +
    'MSI Afterburner or RivaTuner, Razer Synapse or Cortex, Nahimic, OBS) or custom Exploit protection settings. ' +
    'Close those programs, or add the launcher\'s folder to your antivirus\'s exclusions, restart the computer, and ' +
    'try again.'), { buildHint: 'dll-init-failed', noReport: true });
}

// The step a failed build stopped at: Ninja's "FAILED: [code=N] <output>" line (the last one), or null.
//   FAILED: [code=1] E:/Games/Colosseum Game/build/obj/game/memo_candidate_8025FF18.be.ll
function failedStep(error) {
  const line = errorLines(error).reverse().find(text => /\bFAILED: /.test(text));
  const match = line && /\bFAILED: (?:\[code=-?\w+\] )?(.+?)\s*$/.exec(line);
  return match ? match[1] : null;
}

// Programs that crashed rather than reported an error: an access violation on Windows (0xC0000005, which Ninja
// prints as 3221225477), a segmentation fault, a compiler that "failed due to signal", or GCC stopping at an
// "internal compiler error" in a header it compiles fine every other time.
const CRASHED = /\[code=(?:3221225477|-1073741819|139)\]|\b0xC0000005\b|STATUS_ACCESS_VIOLATION|Segmentation fault|failed due to signal|Illegal instruction|internal compiler error/i;

function buildCrashed(error) {
  return Boolean(saidLine(CRASHED, error));
}

// How many jobs to build with after a build that crashed partway with `jobs`: a quarter (at least 2), then 2, then
// none (null). A PC that becomes unstable under full load often gets through with fewer jobs, and Ninja carries on
// from where the build stopped.
function fewerJobs(jobs) {
  const now = Math.max(1, Math.floor(Number(jobs)) || 1);
  if (now <= 2) return null;
  return now > 8 ? Math.max(2, Math.ceil(now / 4)) : 2;
}

// The first line of what an error says, to compare and to log.
function errorSummary(error) {
  return String(error?.message ?? error ?? '').split('\n')[0].trim().slice(0, 300);
}

// Whether a build that failed again failed the way a real error does: at the same step, with no crash; or, where no step
// failed (the build stopped before Ninja got to one, or never started, as when moving the old build aside fails), with
// the same error both times. A build that stopped at another step each time, or crashed, failed at random, as on a PC
// whose processor or memory isn't stable. (Player report 7a003e33, Dec 9: three tries that never logged a step were
// called an unstable PC, and what they said never reached the log.)
function failedTheSameWay(previous, error) {
  if (buildCrashed(error)) return false;
  const step = failedStep(error);
  if (step) return step === failedStep(previous);
  return !failedStep(previous) && !buildCrashed(previous) && errorSummary(error) === errorSummary(previous);
}

// A Python tool's exception in a failed build's output, as "<file>:<line>: <exception>": the innermost frame outside
// Python's own library (the build's script that raised it, or called the library code that did) and the exception's
// last line. Null without one.
//   File "D:/Games/Orre Launcher/Colosseum-Launcher-Portable/game.releases/d15748a-594f/tools/link.py", line 260, in <module>
//   ...
// json.decoder.JSONDecodeError: Expecting value: line 1 column 1 (char 0)
const PYTHON_FRAME = /^\s*File "(.+)", line (\d+)/;
const PYTHON_LIBRARY = /[\\/]lib[\\/]python\d[\d.]*[\\/]/i;
const PYTHON_EXCEPTION = /^\s*((?:[A-Za-z_]\w*\.)*[A-Za-z_]\w*(?:Error|Exception))(?::\s.*)?\s*$/;
function toolException(error) {
  const lines = Array.isArray(error?.output) ? error.output.map(String) : [];
  const at = lines.findLastIndex(line => PYTHON_EXCEPTION.test(line));
  if (at < 0) return null;
  for (let index = at - 1; index >= 0 && !/^\s*Traceback \(most recent call last\)/.test(lines[index]); index--) {
    const frame = PYTHON_FRAME.exec(lines[index]);
    if (frame && !PYTHON_LIBRARY.test(frame[1])) return `${frame[1]}:${frame[2]}: ${lines[at].trim()}`;
  }
  return null;
}

// Whether two failures are one of the build's own scripts raising the same exception at the same line: a real error
// even at different steps (with fewer jobs, Ninja reaches a different one of several broken units first) or at none
// (a script run after Ninja, such as the link). A PC that isn't stable fails at random lines with random errors.
// (Player report c2529cb3, Dec 10: tools/link.py read an empty unit report three times, and was called an unstable PC.)
function sameToolException(previous, error) {
  if (buildCrashed(error) || buildCrashed(previous)) return false;
  const said = toolException(error);
  return Boolean(said) && said === toolException(previous);
}

// Where GCC crashed, from a line it printed ("<file>:<line>:<col>"), or null.
//   C:/Users/x/AppData/Roaming/colosseum-launcher/game.releases/64845ae-594f/host/card.c:477:5: internal compiler error: Segmentation fault
function compilerCrashSite(line) {
  return /^\s*(\S.*:\d+:\d+): internal compiler error\b/.exec(String(line))?.[1] || null;
}

// Every place the compiler crashed in a failed build: launch()'s crashSites, which has those of the whole build, and
// the ones in its last lines.
function compilerCrashSites(error) {
  const lines = Array.isArray(error?.output) ? error.output : [];
  return new Set([...(error?.crashSites || []), ...lines.map(compilerCrashSite).filter(Boolean)]);
}

// Whether the compiler crashed in both failed builds, at mostly the same places (with fewer jobs, a build can stop
// before reaching all of them). A PC that isn't stable crashes it at other places each time; the same ones mean the
// compiler itself is broken: a damaged file of its own, or a program that breaks it from the inside. (Player report
// 8241827d, Dec 11: GCC crashed at the same 11 places in three tries, and was called an unstable PC.)
function sameCompilerCrash(previous, error) {
  const before = compilerCrashSites(previous), now = compilerCrashSites(error);
  const shared = [...now].filter(site => before.has(site)).length;
  return shared > 0 && shared * 2 >= Math.min(before.size, now.size);
}

// "card.c:477, gen4.c:534 and 9 more"
function crashSiteNames(error) {
  const names = [...new Set([...compilerCrashSites(error)].map(site => site.split(/[\\/]/).pop().replace(/:\d+$/, '')))];
  return names.slice(0, 2).join(names.length > 2 ? ', ' : ' and ') + (names.length > 2 ? ` and ${names.length - 2} more` : '');
}

// The error to show for a compiler that crashes at the same places each time (sameCompilerCrash): `repaired` when it
// still does after the launcher set the build tools up again, `failed` why that couldn't be done, `own` for a player's
// own MSYS2 (COLO_MSYS2_ROOT), which the launcher leaves alone. `folder` holds the build tools.
function compilerCrashError(error, { repaired = false, failed = '', own = false, folder = '' } = {}) {
  const where = crashSiteNames(error);
  const message = own
    ? `The compiler crashed at the same places each time (${where}), so it is most likely damaged. It is in your own MSYS2 ` +
      '(COLO_MSYS2_ROOT): install its GCC again, or remove COLO_MSYS2_ROOT to use the launcher\'s build tools, then try again.'
    : repaired
      ? `The compiler crashes at the same places (${where}) even after the launcher set it up again, so something on this ` +
        'computer is breaking it. Antivirus or other security software usually causes this, or another program that loads ' +
        `its own DLLs into every other one (overlays and screen recorders): allow ${folder || 'the build tools folder'} in your ` +
        'antivirus, close such programs, restart the computer, and try again. If it still crashes, test the memory (such as ' +
        'with MemTest86), turn off any overclock or XMP/EXPO memory profile, and update your motherboard\'s BIOS.'
      : `The compiler crashed at the same places each time (${where}), so it is most likely damaged` +
        (failed ? `, and the launcher could not set the build tools up again: ${failed}` : '. Set up the build tools again, then try again.');
  return Object.assign(new Error(message), { buildHint: 'damaged-compiler', output: error?.output });
}

// What the launcher's Python scripts (install-textures.py, scripts/3ds2pkx, the game's tools/pbr2pkx) need of the build
// tools' Python's own library to download and unpack. Every download's host name goes through the idna codec,
// encodings.idna, which imports stringprep and the unicodedata extension: with either gone, as antivirus can leave it,
// Python says only "LookupError: unknown encoding: idna" (player reports 4ff172cb and a7e50d06, Dec 13), so they're
// imported by name first, to say which.
const PYTHON_CHECK = 'import unicodedata, stringprep, encodings.idna, socket, ssl, hashlib, zlib, zipfile, json, urllib.request\n' +
  "'orre.invalid'.encode('idna')\n";

// Why `python` can't load those parts of its library: the exception it stopped with, as
// "ModuleNotFoundError: No module named 'unicodedata'", or '' when it can (or didn't start, or took too long, which
// running the script itself then says). -I keeps the folder it runs in off the module path, and -X utf8 stands for the
// PYTHONUTF8 that -I ignores. `code` is what it runs (PYTHON_CHECK).
function toolPythonProblem(python, env = process.env, { timeout = 60000, code = PYTHON_CHECK } = {}) {
  return new Promise(resolve => {
    let child, said = '';
    try {
      child = spawn(python, ['-I', '-X', 'utf8', '-c', code], { env, windowsHide: true, stdio: ['ignore', 'ignore', 'pipe'] });
    } catch (_) { return resolve(''); }
    const timer = setTimeout(() => child.kill(), timeout);
    child.stderr.on('data', data => { said = (said + data).slice(-4000); });
    child.on('error', () => { clearTimeout(timer); resolve(''); });
    child.on('close', exitCode => {
      clearTimeout(timer);
      if (exitCode === 0) return resolve('');
      resolve(said.split(/\r?\n/).map(line => line.trim()).findLast(line => PYTHON_EXCEPTION.test(line)) || '');
    });
  });
}

// The line a Python script stopped with because Python's own library is missing a part, or ''. A codec Python ships
// that it can't find ("LookupError: unknown encoding: idna"), or a module it can't import from inside its own library:
//   File "C:/…/build-tools/windows-x64-a3a916d192b1/msys64/mingw64/lib/python3.14/socket.py", line 989, in getaddrinfo
// LookupError: unknown encoding: idna
// A module missing from a script's own folder isn't the library's, so that stays the script's own error.
function brokenPython(error) {
  const lines = Array.isArray(error?.output) ? error.output.map(line => String(line).trim()) : [];
  const at = lines.findLastIndex(line => PYTHON_EXCEPTION.test(line));
  if (at < 0) return '';
  const said = lines[at];
  if (/^LookupError: unknown encoding: /.test(said)) return said;
  if (!/^(?:ModuleNotFoundError|ImportError): /.test(said)) return '';
  const frame = lines.slice(0, at).findLast(line => PYTHON_FRAME.test(line));
  return frame && PYTHON_LIBRARY.test(PYTHON_FRAME.exec(frame)[1]) ? said : '';
}

// The error to show for the build tools' Python missing part of its own library (toolPythonProblem, brokenPython):
// `repaired` when it still is after the launcher set the build tools up again, `failed` why that couldn't be done,
// `own` for a player's own MSYS2 (COLO_MSYS2_ROOT), which the launcher leaves alone. `folder` holds the build tools.
function damagedPythonError(said, { repaired = false, failed = '', own = false, folder = '', platform = process.platform } = {}) {
  const where = folder || 'the build tools folder';
  const quarantine = platform === 'win32' ? ' (Windows Security, Virus & threat protection, Protection history)' : '';
  const message = own
    ? `Your own MSYS2's Python (COLO_MSYS2_ROOT) is missing part of its own library (${said}). Install its Python again ` +
      '(pacman -S mingw-w64-x86_64-python), or remove COLO_MSYS2_ROOT to use the launcher\'s build tools, then try again.'
    : repaired
      ? `The build tools' Python is still missing part of its own library (${said}) after the launcher set the build ` +
        'tools up again, so something on this computer removes or blocks its files. Antivirus or other security software ' +
        `usually does this: restore what it took from its quarantine${quarantine}, allow ${where} in it, and try again.`
      : `The build tools' Python is missing part of its own library (${said}). Antivirus usually causes this, by taking ` +
        `files out of ${where}` + (failed ? `, and the launcher could not set the build tools up again: ${failed}`
          : `: restore them from its quarantine${quarantine} and allow that folder, or remove that folder for the launcher to ` +
            'download the build tools again, then try again.');
  return Object.assign(new Error(message), { buildHint: 'damaged-python' });
}

// The error to show for a build that kept failing at random steps, even with fewer jobs at once (fewerJobs).
function unstableBuildError(errors, jobs) {
  const last = errors[errors.length - 1];
  const steps = [...new Set(errors.map(failedStep).filter(Boolean))].length;
  const said = saidLine(/\bFAILED: |\w+Error: |Segmentation fault|failed due to signal|exited with code/, last);
  return Object.assign(new Error(`The build kept stopping at a different step each time (${errors.length} tries` +
    (steps > 1 ? `, ${steps} different steps` : '') + `, down to ${jobs} jobs at once${said ? `; last: ${said}` : ''}). ` +
    'A build stops at random like this when the computer itself isn\'t stable under full load, not because of the game: ' +
    'its programs crash or report errors that can\'t happen. Update your motherboard\'s BIOS (Intel 13th and 14th ' +
    'generation Core processors need Intel\'s 2024 fix), turn off any overclock or XMP/EXPO memory profile, and test ' +
    'the memory (such as with MemTest86). Then press Install again: the build carries on from where it stopped.'),
  { buildHint: 'unstable-pc', output: last?.output });
}

// Runs compile(jobs) until it builds. Windows failing to start one of the build's programs (dllInitFailedError) runs
// it again with two jobs, up to `dllRetries` times. A build that fails at random (another step each time, or a crash)
// runs again with fewer jobs (fewerJobs), carrying on where it stopped, until it fails the same way twice (a real
// error, thrown as it is) or there are no fewer jobs to try (unstableBuildError). A compiler that crashes at the same
// places twice is damaged: repairTools(error) sets the build tools up again, once, and the build starts over with them
// (compilerCrashError when it crashes there again). `state` ({ jobs, failures }) carries over to a second call, as when
// the build runs again without the compiler cache.
async function buildSteadily(compile, state, { stopped = () => false, toolsMissing = () => false, log = () => {}, dllRetries = 2,
  repairTools = null, folder = '' } = {}) {
  state.failures = state.failures || [];
  state.fullJobs = state.fullJobs || state.jobs;
  for (let attempt = 1; ; attempt++) {
    const triedAt = Date.now();
    try { return await compile(state.jobs); }
    catch (error) {
      if (stopped(triedAt) || error?.blockedTool || toolsMissing()) throw error;
      if (error?.buildHint === 'dll-init-failed') {
        if (attempt > dllRetries) throw error;
        log('Windows could not start one of the build\'s programs (0xC0000142). Building again with fewer programs at once…');
        state.jobs = 2;
        continue;
      }
      if (error?.buildHint) throw error;
      if ([state.repairedAfter, ...state.failures].some(earlier => sameCompilerCrash(earlier, error))) {
        if (!repairTools || state.repairedAfter) throw compilerCrashError(error, { repaired: Boolean(state.repairedAfter), folder });
        log(`The compiler crashed at the same places again (${crashSiteNames(error)}). A computer that isn't stable crashes ` +
          'at other places each time, so the compiler itself is most likely damaged. Setting the build tools up again…');
        await repairTools(error);
        Object.assign(state, { repairedAfter: error, failures: [], jobs: state.fullJobs });
        attempt = 0;
        continue;
      }
      const previous = state.failures[state.failures.length - 1];
      if (previous && (failedTheSameWay(previous, error) || sameToolException(previous, error))) throw error;
      state.failures.push(error);
      const fewer = fewerJobs(state.jobs);
      if (!fewer) throw state.failures.length > 1 ? unstableBuildError(state.failures, state.jobs) : error;
      const step = failedStep(error);
      // without a step, what it said: the log has nothing else to tell a real error from a random one
      log(`The build ${buildCrashed(error) ? 'crashed' : 'stopped'}${step ? ` at ${step.split(/[\\/]/).pop()}` : ` (${errorSummary(error)})`} with ` +
        `${state.jobs} jobs at once. Building again with ${fewer}, carrying on from where it stopped…`);
      state.jobs = fewer;
      attempt = 0;
    }
  }
}

// Whether a build that got through had stopped at random first (buildSteadily), so the player hears why it was slow.
function builtUnsteadily(state) {
  const failures = state?.failures || [];
  return failures.length > 1 || failures.some(buildCrashed);
}

// Whether two folders are on one drive: by device when both exist, otherwise
// by drive letter (Windows) or root.
function sameDrive(a, b, platform) {
  try { return fs.statSync(a).dev === fs.statSync(b).dev; } catch (_) { /* not there yet */ }
  const paths = platform === 'win32' ? path.win32 : path.posix;
  return paths.parse(paths.resolve(a)).root.toLowerCase() === paths.parse(paths.resolve(b)).root.toLowerCase();
}

function driveName(folder, platform) {
  return platform === 'win32' ? path.win32.parse(path.win32.resolve(folder)).root.replace(/[\\/]+$/, '') : '';
}

// The error to show for a step that ran out of disk space, or null. It names the
// launcher's data folder (where the build tools, and, by default,
// the game go) and the game folder when that is on another drive.
// A step whose writes failed (or that failed unpacking the build tools) counts when either drive has less free
// space than the build tools need (spaceShortage; `free` and `needed` are for tests).
function outOfSpaceError(error, { dataFolder, gameFolder, platform = process.platform, free = freeSpace,
  needed = toolsSpaceNeeded(platform) } = {}) {
  if (error?.buildHint) return null;
  const said = error?.code === 'ENOSPC' || saidLine(DISK_FULL, error);
  const short = !said && spaceShortage(error, { folders: [dataFolder, gameFolder], free, needed });
  if (!said && !short) return null;
  const why = saidLine(DISK_FULL, error) || (short ? `only ${sizeText(short.free)} free` : 'ENOSPC');
  const where = (folder, what) => {
    const drive = driveName(folder, platform);
    return drive ? `your ${drive} drive (${what}, ${folder})` : `the drive holding ${what} (${folder})`;
  };
  const folders = [where(dataFolder, "the launcher's data folder")];
  if (gameFolder && !sameDrive(dataFolder, gameFolder, platform)) folders.push(where(gameFolder, 'the game folder'));
  const full = folders.join(' or ');
  return Object.assign(new Error(`${full[0].toUpperCase()}${full.slice(1)} is full (${why}). Free up space on it, ` +
    'then try again: the build tools take a few GB, and HD textures need about 4 GB more. Settings, Manage game, ' +
    'Free up space removes old game versions the launcher no longer uses.'), { buildHint: 'disk-full', noReport: true });
}

// A clearer error for a failed step whose cause the player can fix, or null.
// The full-drive, fork and DLL errors need only the player to act, so no Send logs offer comes with them (noReport),
// wherever they reach main.js's exclusive(): a build step rethrows one it already made, so exclusive() doesn't make it again.
function hintedError(error, { dataFolder, gameFolder, platform = process.platform, free, needed } = {}) {
  return outOfSpaceError(error, { dataFolder, gameFolder, platform, free, needed }) || forkFailedError(error, platform) ||
    dllInitFailedError(error, platform) || brokenPythonError(error, { dataFolder, platform });
}

// The error to show for a step whose Python script stopped because Python's own library is missing a part
// (brokenPython), or null. `dataFolder` holds the build tools.
function brokenPythonError(error, { dataFolder, platform = process.platform } = {}) {
  const said = !error?.buildHint && brokenPython(error);
  return said ? damagedPythonError(said, { folder: dataFolder ? path.join(dataFolder, 'build-tools') : '', platform }) : null;
}

function commandWorks(command, args = [], env = process.env) {
  const result = spawnSync(command, args, { env, windowsHide: true, timeout: 15000, stdio: 'ignore' });
  return result.status === 0;
}

function status(userData, platform = process.platform, env = process.env, options = {}) {
  if (platform === 'darwin') {
    const found = macTools.report(macInspection, { ...options, managed: true });
    const installed = privateReady(userData, platform);
    const appleReady = found.checked && found.requirements.filter(item => ['apple', 'rosetta'].includes(item.id) && !item.optional)
      .every(item => item.ready);
    return { ...found, ready: appleReady && installed && found.ready,
      mode: appleReady && installed && found.ready ? 'private' : 'missing',
      privateInstalled: installed, appleReady };
  }
  // Explicit opt-in for a player's own MSYS2 (e.g. the last Windows 7 one):
  // never download the bundled tools, and let the build report what's missing.
  if (platform === 'win32' && env.COLO_MSYS2_ROOT) return { ready: true, mode: 'own' };
  if (privateReady(userData, platform)) return { ready: true, mode: 'private' };
  return { ready: false, mode: 'missing' };
}

function environment(userData, base = process.env, platform = process.platform) {
  return environmentAtRoot(privateReady(userData, platform) ? rootFor(userData, platform) : null, base, platform);
}

// zig's clang compiles the game code on Linux and macOS, as the port's own builds have it; its path can hold a space, and the
// port reads the command as shell words.
function zigCompiler(zig) {
  const folder = path.dirname(zig).replaceAll('\\', '/');
  return { COLO_CLANG: `"${zig.replaceAll('\\', '/')}" clang`, COLO_CLANG_INC: `${folder}/lib/include` };
}

// On Windows it is llvm-mingw's clang, which runs where zig.exe does not (Windows 7).
function llvmMingwCompiler(folder) {
  const forward = folder.replaceAll('\\', '/');
  return { COLO_CLANG: `"${forward}/bin/clang-19.exe"`, COLO_CLANG_INC: `${forward}/lib/clang/19/include` };
}

function environmentAtRoot(root, base = process.env, platform = process.platform) {
  if (platform === 'darwin') {
    const bin = root && path.join(root, 'env', 'bin');
    const available = Boolean(bin && fs.existsSync(bin));
    const result = macTools.environment(available ? { ...base, COLO_BUILD_TOOLS_BIN: bin } : base);
    if (available) Object.assign(result, zigCompiler(path.join(root, 'env', 'zig', 'zig')), { COLO_OBJCOPY: path.join(bin, 'llvm-objcopy'),
      COLO_NM: path.join(bin, 'llvm-nm'), COLO_LLD: path.join(bin, 'ld.lld') });
    if (macInspection?.sdkPath) result.SDKROOT = macInspection.sdkPath;
    return result;
  }
  const own = platform === 'win32' ? base.COLO_MSYS2_ROOT : null;
  if (!own && (!root || !fs.existsSync(path.join(root, platform === 'win32' ? 'msys64' : 'env')))) return { ...base };
  if (platform === 'linux') {
    const prefix = path.join(root, 'env');
    const bin = path.join(prefix, 'bin');
    const joined = (name, value) => [value, base[name] || ''].filter(Boolean).join(path.delimiter);
    return {
      ...base, PATH: [bin, base.PATH || ''].join(path.delimiter),
      CC: path.join(bin, 'gcc'), CXX: path.join(bin, 'g++'),
      // GNU Make cannot quote its absolute path in recursive commands.
      // Resolve recursive invocations through the private PATH, including spaces.
      MAKE: 'make',
      CMAKE_PREFIX_PATH: joined('CMAKE_PREFIX_PATH', prefix),
      PKG_CONFIG_PATH: joined('PKG_CONFIG_PATH', path.join(prefix, 'lib', 'pkgconfig')),
      // The port's host code and link: SDL2 and EGL from the tools, not the system's development packages.
      COLO_SDL_INC: path.join(prefix, 'include', 'SDL2'),
      CPATH: joined('CPATH', path.join(prefix, 'include')),
      LIBRARY_PATH: joined('LIBRARY_PATH', path.join(prefix, 'lib')),
      ...zigCompiler(path.join(prefix, 'zig', 'zig'))
    };
  }
  const msys = own || path.join(root, 'msys64');
  base = withCertificates(withoutHostPython(base), msys, 'mingw64');
  // A player's own MSYS2 has no compiler for the game: their COLO_CLANG stands, and without one the port downloads its own.
  return { ...prependWindowsPath(base, [path.join(msys, 'mingw64', 'bin'), path.join(msys, 'usr', 'bin')]),
    MSYS2_ROOT: msys, MSYSTEM: 'MINGW64', CHERE_INVOKING: '1', ...(own ? {} : llvmMingwCompiler(path.join(msys, 'llvm-mingw'))) };
}

// Another Python's PYTHONPATH or PYTHONHOME makes the bundled Python load that
// install's extension modules, which crashes it with an access violation.
// Windows variable names ignore case, so match them that way.
const HOST_PYTHON = new Set(['PYTHONHOME', 'PYTHONPATH', 'PYTHONSTARTUP', 'PYTHONUSERBASE', 'PYTHONNOUSERSITE']);

function withoutHostPython(base) {
  const result = Object.fromEntries(Object.entries(base).filter(([key]) => !HOST_PYTHON.has(key.toUpperCase())));
  return { ...result, PYTHONNOUSERSITE: '1' };
}

// The 2026-10-05 Windows tools shipped MinGW's CA bundle empty (pacman's
// p11-kit extraction wrote nothing), so the bundled Python trusted only the
// roots Windows had already cached and failed texture downloads with
// CERTIFICATE_VERIFY_FAILED. Point OpenSSL at a bundle with certificates in it;
// Python still adds the Windows store, so antivirus and company roots work too.
// A player's own SSL_CERT_FILE wins while it names a real bundle.
function withCertificates(base, msys, target) {
  const nonEmpty = file => { try { return fs.statSync(file).size > 0; } catch { return false; } };
  const key = Object.keys(base).find(name => name.toUpperCase() === 'SSL_CERT_FILE');
  if (key && nonEmpty(base[key])) return base;
  const bundle = [path.join(msys, target, 'etc', 'ssl', 'cert.pem'), path.join(msys, 'mingw64', 'etc', 'ssl', 'cert.pem'),
    path.join(msys, 'usr', 'ssl', 'certs', 'ca-bundle.crt')].find(nonEmpty);
  if (!bundle) return base;
  const result = Object.fromEntries(Object.entries(base).filter(([name]) => name !== key));
  return { ...result, SSL_CERT_FILE: bundle };
}

// A download that drops, stalls or arrives cut short is tried again from the
// start (twice more); one the server refuses (a 404) is not. `algorithm` is
// the hash `expected` is (other downloads pin an MD5), `name` what it is.
const HASH_NAMES = { sha256: 'SHA-256', md5: 'MD5' };
function fetchVerified(url, destination, expected, onProgress = () => {}, { wait, onRetry, algorithm = 'sha256', name = 'build tool' } = {}) {
  return retrying(() => fetchOnce(url, destination, expected, onProgress, { algorithm, name }), { wait, onRetry });
}

function fetchOnce(url, destination, expected, onProgress, options, redirects = 0) {
  const { algorithm, name } = options;
  if (redirects > 8) return Promise.reject(Object.assign(new Error('Too many download redirects.'), { permanent: true }));
  return new Promise((resolve, reject) => {
    const req = https.get(url, { headers: { 'User-Agent': 'colosseum-launcher-build-tools' } }, response => {
      if ([301, 302, 303, 307, 308].includes(response.statusCode)) {
        response.resume();
        return resolve(fetchOnce(new URL(response.headers.location, url).href, destination, expected, onProgress, options, redirects + 1));
      }
      if (response.statusCode !== 200) {
        response.resume();
        return reject(httpError(`${name[0].toUpperCase()}${name.slice(1)} download returned HTTP ${response.statusCode}.`, response.statusCode));
      }
      const part = `${destination}.part`;
      const output = fs.createWriteStream(part, { mode: 0o600 });
      const hash = crypto.createHash(algorithm);
      const total = Number(response.headers['content-length']) || 0;
      let received = 0;
      let reported;
      response.on('data', chunk => {
        hash.update(chunk);
        received += chunk.length;
        const percent = total ? Math.min(99, Math.floor(100 * received / total)) : null;
        if (percent !== reported) { reported = percent; onProgress(percent); }
      });
      // Close the part file on a dropped connection, so the next try can replace it.
      response.on('error', error => { output.destroy(); reject(error); });
      output.on('error', reject);
      output.on('finish', () => {
        if (total && received !== total) {
          fs.rmSync(part, { force: true });
          return reject(new Error(`The ${name} download stopped at ${received} of ${total} bytes.`));
        }
        const actual = hash.digest('hex');
        if (actual !== expected) {
          fs.rmSync(part, { force: true });
          return reject(new Error(name === 'build tool' ? 'Downloaded build tools failed their SHA-256 check.'
            : `The ${name} download failed its ${HASH_NAMES[algorithm]} check.`));
        }
        renameRetrying(part, destination).then(() => resolve(destination), reject);
      });
      response.pipe(output);
    });
    req.setTimeout(30000, () => req.destroy(new Error(`${name[0].toUpperCase()}${name.slice(1)} download timed out.`)));
    req.on('error', reject);
  });
}

function hashFile(file) {
  return new Promise((resolve, reject) => {
    const hash = crypto.createHash('sha256');
    const input = fs.createReadStream(file);
    input.on('data', chunk => hash.update(chunk));
    input.on('error', reject);
    input.on('end', () => resolve(hash.digest('hex')));
  });
}

function assetFor(platform = process.platform, arch = process.arch) {
  const source = platform === 'darwin' ? macAssets.platforms[arch] : assets.platforms[platform];
  if (!source || !/^https:\/\//.test(source.url) || !/^[a-f0-9]{64}$/.test(source.sha256) ||
      !/^[a-zA-Z0-9._-]+\.tar\.gz$/.test(source.name))
    throw new Error('The build tools for this release are not available yet.');
  return source;
}

// Runs the system tar (Windows' bsdtar) verbosely: it names each file as it
// goes, which drives the same "N files" progress as the JavaScript path. A tar
// that names no file for stallMs is stopped, so a stuck extraction ends with an
// explanation instead of staying on "Unpacking build tools…" for good.
// Windows: antivirus and the search indexer open newly written files for a
// moment, and a folder holding one can't be renamed then (EPERM, EACCES or
// EBUSY). Fast unpacking with tar.exe renames straight after writing tens of
// thousands of files, so keep trying for about a minute, as npm does.
const RENAME_BUSY = new Set(['EPERM', 'EACCES', 'EBUSY']);
async function renameRetrying(from, to, { platform = process.platform, attempts = 40, delayMs = 250,
  rename = fs.renameSync, sleep = ms => new Promise(resolve => setTimeout(resolve, ms)) } = {}) {
  for (let attempt = 1; ; attempt++) {
    try { return rename(from, to); }
    catch (error) {
      if (platform !== 'win32' || !RENAME_BUSY.has(error.code)) throw error;
      if (attempt >= attempts) {
        // OneDrive syncs every file written to a folder it backs up (Desktop and Documents, often): it holds them too
        const synced = /[\\/]OneDrive( - [^\\/]+)?[\\/]/i.test(to);
        error.message = `Windows kept ${path.basename(from)} in use, so it couldn't be moved into place ` +
          `(${error.code}). ` + (synced
            ? `OneDrive syncing ${path.dirname(to)} usually causes this: pause OneDrive and try again, or put the game ` +
              'in a folder OneDrive doesn\'t back up, such as C:\\Games, with Change folder under Settings, Manage game.'
            : `Antivirus scanning new files usually causes this: try again, or exclude ${path.dirname(to)} from scanning.`) +
          ` (${error.message})`;
        throw error;
      }
      await sleep(Math.min(delayMs * attempt, 2000));
    }
  }
}

// What to do about the files tar couldn't write, from what it said about them
// (bsdtar: "x msys64/<file>: Can't create '…': <reason>"), naming the folder
// the tools go to.
function unpackAdvice(problems, folder, platform = 'win32') {
  const said = problems.join('\n');
  const where = folder || 'the build tools folder';
  if (/no space/i.test(said) || DISK_FULL.test(said)) return `The drive holding ${where} is full: free up space on it, then try again.`;
  if (platform !== 'win32') {
    if (/denied|EPERM|EACCES|read-only/i.test(said))
      return `The system blocked writing to ${where}: check that it is writable, then try again.`;
    return `Try again, or move the launcher's folder to another drive.`;
  }
  // bsdtar's only word for a full drive, which hintedError turns into the full-drive message when it is.
  if (WRITE_FAILED.test(said))
    return `The drive holding ${where} may be full, or antivirus blocked writing them: free up space on it, or allow ` +
      `${where} in your antivirus, then try again.`;
  if (/denied|EPERM|EACCES|virus|unwanted software|used by another process|locked/i.test(said))
    return `Antivirus, or Windows Security's Controlled folder access, blocked writing them: allow ${where} there ` +
      '(or move the launcher to a folder such as C:\\Games), then try again.';
  if (/too long|ENAMETOOLONG|No such file or directory|cannot find the path/i.test(said))
    return `Windows can't create a path of 260 characters or more, and ${where} is too deep for the build tools: ` +
      'move the launcher to a short folder such as C:\\Games, then try again.';
  return `Antivirus scanning or a long folder path can cause this: try again, or allow ${where} in your antivirus, ` +
    'or move the launcher to a short folder such as C:\\Games.';
}

function nativeTarPath(platform = process.platform, env = process.env) {
  if (platform === 'win32') return path.join(env.SystemRoot || 'C:\\Windows', 'System32', 'tar.exe');
  if (platform === 'darwin') return '/usr/bin/tar';
  if (platform === 'linux') return ['/usr/bin/tar', '/bin/tar'].find(file => fs.existsSync(file)) || null;
  return null;
}

// Windows' tar.exe reads its arguments in the system's ANSI code page, so a
// character that code page lacks, like an emoji in a folder name, reaches it
// as "?" and it can't open the archive ("Failed to open 'C:\Onedrive\?? Games\…'").
// tar runs in the folder holding the archive and the staging folder instead
// and is given their names relative to it; the folder itself is set as the
// working directory through Windows' Unicode API, which takes any name.
function nativeUnpackArgs(archive, staging, top, folder, paths = path) {
  const inside = file => {
    const relative = paths.relative(folder, file);
    return relative && !relative.startsWith('..') && !paths.isAbsolute(relative) ? relative : file;
  };
  return { args: ['-xvzf', inside(archive), '-C', inside(staging), top], cwd: folder };
}

function unpackNative(tarPath, args, progress, { stallMs = 5 * 60 * 1000, folder = '', cwd, platform = 'win32' } = {}) {
  return new Promise((resolve, reject) => {
    const child = spawn(tarPath, args, { cwd, windowsHide: true, stdio: ['ignore', 'pipe', 'pipe'] });
    // recent: the last lines; problems: the first that say why a file failed
    // (a file name alone has no ": "), which tar prints long before it exits.
    const recent = [], problems = [];
    let files = 0, failed = 0, pending = '', stalled = false, timer = null;
    const arm = () => {
      clearTimeout(timer);
      timer = setTimeout(() => { stalled = true; child.kill(); }, stallMs);
    };
    const read = chunk => {
      const lines = (pending + chunk.toString()).split(/\r?\n/);
      pending = lines.pop();
      for (const line of lines) {
        if (!line.trim()) continue;
        if (recent.push(line.trim()) > 20) recent.shift();
        if (/:\s/.test(line) && !/Error exit delayed/i.test(line) && ++failed <= 3) problems.push(line.trim());
        if (++files % 1000 === 0) progress(null, `Unpacking build tools… ${files.toLocaleString()} files`);
      }
      arm();
    };
    child.stdout.on('data', read);
    child.stderr.on('data', read);
    arm();
    child.on('error', error => { clearTimeout(timer); reject(error); });
    child.on('close', (code, signal) => {
      clearTimeout(timer);
      const waited = stallMs >= 60000 ? `${Math.round(stallMs / 60000)} min` : `${Math.round(stallMs / 1000)} s`;
      if (stalled) return reject(new Error(`Unpacking the build tools stopped: tar named no new file for ${waited} ` +
        `(after ${files.toLocaleString()} files). ${platform === 'win32'
          ? 'Antivirus scanning or a long folder path can cause this; try again, or move the launcher to a short folder such as C:\\Games.'
          : 'Try again, or move the launcher\'s folder to another drive.'}` +
        (recent.length ? ` Last file: ${recent[recent.length - 1]}` : '')));
      if (code !== 0 || signal) return reject(new Error(`Unpacking the build tools failed (tar ${signal || `exit code ${code}`}).` +
        (problems.length ? ` ${failed > problems.length ? `${failed.toLocaleString()} files failed, the first: ` : ''}` +
          `${problems.join(' | ').replace(/\.$/, '')}. ${unpackAdvice(problems, folder, platform)}`
          : recent.length ? ` ${recent.slice(-5).join(' | ')}. ${unpackAdvice([], folder, platform)}` : ` ${unpackAdvice([], folder, platform)}`)));
      resolve(files);
    });
  });
}

// exFAT and FAT32 drives (a handheld's microSD card or second drive, most USB
// sticks) can't make hard links, and the Windows tools archive holds thousands
// (MSYS2's g++.exe, clang.exe…). Windows' tar fails on each with "Invalid
// argument", so on such a drive the archive unpacks in JavaScript instead,
// with each hard link written as a copy of its file. `folder` is the empty
// staging folder.
function hardLinksWork(folder) {
  const probe = path.join(folder, '.hard-link-probe');
  fs.writeFileSync(probe, '');
  try { fs.linkSync(probe, `${probe}-2`); return true; }
  catch (_) { return false; }
  finally { for (const file of [probe, `${probe}-2`]) fs.rmSync(file, { force: true }); }
}

// Unpacks `archive` into `staging` with node-tar, keeping `keep(entry name)`.
// copyLinks writes each hard link as a copy of the file it links to, which
// the archive always holds earlier.
async function unpackScript(archive, staging, keep, progress, { copyLinks = false, tar = require('tar') } = {}) {
  let entries = 0;
  const links = [];
  const inside = name => {
    const file = path.resolve(staging, name);
    if (path.relative(staging, file).startsWith('..') || path.isAbsolute(path.relative(staging, file)))
      throw new Error(`Build tool archive has a file outside its folder: ${name}`);
    return file;
  };
  await tar.x({ file: archive, cwd: staging, strict: true,
    onReadEntry() {
      if (++entries % 1000 === 0) progress(null, `Unpacking build tools… ${entries.toLocaleString()} files`);
    },
    filter(name, entry) {
      if (!keep(name.replace(/^\.\//, ''))) return false;
      if (!copyLinks || entry?.type !== 'Link') return true;
      links.push([inside(name), inside(String(entry.linkpath))]);
      return false;
    }
  });
  for (const [file, target] of links) {
    if (!fs.existsSync(target)) throw new Error(`Build tool archive is incomplete: ${path.relative(staging, file)} ` +
      `links to ${path.relative(staging, target)}, which it doesn't hold.`);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.copyFileSync(target, file);
  }
  return entries;
}

// `compared`, for a toolset set up again: called with the installed programs that differ from the archive's
// (changedPrograms), before the fresh ones take their place.
async function prepare(userData, { platform = process.platform, run, progress = () => {},
  forcePrivate = false, source = null, archiveFile = null, compared = null } = {}) {
  if (!['linux', 'win32', 'darwin'].includes(platform)) throw new Error('This operating system is not supported.');
  if (platform === 'darwin' ? !['x64', 'arm64'].includes(process.arch) : process.arch !== 'x64')
    throw new Error('Setup tools require a supported 64-bit computer.');
  if (platform === 'darwin') {
    const found = await check(userData, { platform, refresh: true });
    if (!found.appleReady) throw new Error(found.message);
  }
  if (!forcePrivate && privateReady(userData, platform)) return status(userData, platform);
  const deleted = missingTools(userData, platform);
  if (deleted?.length) progress(null, `${missingToolsMessage(userData, deleted, platform)} Setting them up again.`);
  source = source || assetFor(platform);
  if (!/^[a-f0-9]{64}$/.test(source.sha256) || !/^[a-zA-Z0-9._-]+\.tar\.gz$/.test(source.name))
    throw new Error('Invalid build tool archive information.');
  const root = rootFor(userData, platform);
  const parent = path.dirname(root);
  fs.mkdirSync(parent, { recursive: true, mode: 0o700 });
  const archive = archiveFile || path.join(parent, source.name);
  if (!archiveFile) await fetchVerified(source.url, archive, source.sha256, progress);
  if (await hashFile(archive) !== source.sha256) throw new Error('Downloaded build tools failed their SHA-256 check.');
  const staging = fs.mkdtempSync(path.join(parent, '.unpack-'));
  const previous = `${root}.previous-${crypto.randomUUID()}`;
  let replaced = false;
  let keptPrevious = false;
  try {
    progress(null, 'Unpacking build tools…');
    const top = platform === 'win32' ? 'msys64' : 'env';
    const nativeTar = nativeTarPath(platform);
    const links = hardLinksWork(staging);
    if (!links) progress(null, `The drive holding ${parent} can't make hard links (it is likely exFAT or FAT32, ` +
      'as SD cards and USB drives often are), so the build tools unpack more slowly, with copies in place of links…');
    // A failed unpack is marked, so the launcher checks whether the drive is full (outOfSpaceError) once the
    // staging folder is gone: bsdtar says only "Write failed" then.
    try {
      if (links && nativeTar && fs.existsSync(nativeTar) && commandWorks(nativeTar, ['--version'])) {
        // System tar (bsdtar on Windows and macOS, GNU tar on Linux) avoids slow per-file JS filesystem work.
        const { args, cwd } = nativeUnpackArgs(archive, staging, top, parent);
        await unpackNative(nativeTar, args, progress, { folder: parent, cwd, platform });
      } else {
        await unpackScript(archive, staging, entry => entry === top || entry.startsWith(`${top}/`) ||
          entry === 'THIRD-PARTY-NOTICES.md' || entry.startsWith('package-sources/'), progress, { copyLinks: !links });
      }
    } catch (error) {
      if (error && typeof error === 'object') error.unpackFailed = true;
      throw error;
    }
    if (!fs.existsSync(path.join(staging, top))) throw new Error('Build tool archive is incomplete.');
    if (compared && fs.existsSync(root)) {
      progress(null, 'Checking the installed build tools for damage…');
      compared(await changedPrograms(root, staging, platform));
    }
    if (fs.existsSync(root)) { await renameRetrying(root, previous); keptPrevious = true; }
    await renameRetrying(staging, root);
    replaced = true;
    if (platform !== 'win32') {
      const prefix = path.join(root, 'env');
      await run(path.join(prefix, 'bin', 'python3'), [path.join(prefix, 'bin', 'conda-unpack')],
        { env: { ...process.env, PATH: path.join(prefix, 'bin') } }, 'Prepare build tools');
      if (platform === 'linux') require('./linux-tool-paths').repairGccSpecs(prefix);
    } else {
      // Machine-specific contents are excluded from the archive; MSYS2 still needs these folders.
      for (const directory of ['tmp', 'home'])
        fs.mkdirSync(path.join(root, 'msys64', directory), { recursive: true });
    }
    fs.writeFileSync(path.join(root, 'ready.json'), JSON.stringify({ toolset: toolsetFor(platform), platform,
      archiveSha256: source.sha256 }), { mode: 0o600 });
    progress(null, 'Checking build tools…');
    // Files gone straight after unpacking were most likely removed by
    // antivirus; the launcher shows this error as an alert on Windows.
    const missing = missingFiles(root, platform);
    if (missing.length) throw Object.assign(new Error(`${missingToolsMessage(userData, missing, platform)} ` +
      'Then try again.'), { missingTools: missing });
    if (!privateReady(userData, platform)) throw new Error('Downloaded build tools do not match this release.');
    const env = environment(userData, process.env, platform);
    const bin = platform === 'win32' ? path.join(root, 'msys64', 'mingw64', 'bin') : path.join(root, 'env', 'bin');
    if (!commandWorks(path.join(bin, platform === 'win32' ? 'g++.exe' : platform === 'darwin' ? 'clang++' : 'g++'), ['--version'], env))
      throw new Error('The downloaded compiler could not start on this computer.');
    if (platform === 'darwin') {
      // The first start of each tool just unpacked can take a while on a slow
      // Mac, as macOS checks it: give them a minute, and a second try.
      const options = { platform, refresh: true, timeout: 60000 };
      let found = await check(userData, options);
      if (!found.ready) {
        progress(null, `Checking build tools again, as some did not run: ${found.requirements
          .filter(item => !item.ready && !item.optional).map(item => item.problem || item.label).join('; ')}`);
        found = await check(userData, options);
      }
      if (!found.ready) throw new Error(found.message);
    }
    if (keptPrevious) void fs.promises.rm(previous, { recursive: true, force: true,
      maxRetries: 5, retryDelay: 200 }).catch(() => {});
    return status(userData, platform);
  } catch (error) {
    if (replaced) await fs.promises.rm(root, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
    if (keptPrevious) await renameRetrying(previous, root);
    throw error;
  } finally {
    await fs.promises.rm(staging, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
    if (!archiveFile) fs.rmSync(archive, { force: true });
  }
}

// Removes this computer's toolsets other than this release's and those in
// `keep` (the ones the kept game versions were built with: a game loads its
// runtime libraries from them), and what interrupted downloads and unpacking
// left behind. `leftoversOnly` keeps every toolset, for when a kept game's
// tools aren't known. Returns the paths removed.
async function pruneToolsets(userData, keep = [], { platform = process.platform, leftoversOnly = false, onError = () => {} } = {}) {
  const parent = path.join(userData, 'build-tools');
  let names;
  try { names = fs.readdirSync(parent); } catch (_) { return []; }
  const same = item => platform === 'win32' ? path.resolve(item).toLowerCase() : path.resolve(item);
  const kept = new Set([rootFor(userData, platform), ...keep.filter(Boolean)].map(same));
  const id = platformId(platform);
  const toolset = new RegExp(`^${id}(?:-[a-f0-9]{12})?$`);
  const leftover = new RegExp(`^(?:${id}(?:-[a-f0-9]{12})?\\.previous-[0-9a-f-]{36}|\\.unpack-.+|colo-build-tools-[A-Za-z0-9._-]+\\.tar\\.gz(?:\\.part)?)$`);
  const removed = [];
  for (const name of names) {
    const item = path.join(parent, name);
    if (!(leftover.test(name) || (!leftoversOnly && toolset.test(name))) || kept.has(same(item))) continue;
    // Not rmSync, which can't remove read-only files on Windows.
    try { await fs.promises.rm(item, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 }); removed.push(item); }
    catch (error) { onError(error, item); }
  }
  return removed;
}

module.exports = { TOOLSET, toolsetFor, platformId, rootFor, legacyRootFor, privateReady, missingTools, deletedToolsError, blockedToolError,
  outOfSpace, freeSpace, toolsSpaceNeeded, spaceShortage, forkFailed, outOfSpaceError, forkFailedError, dllInitFailed, dllInitFailedError, hintedError,
  failedStep, buildCrashed, fewerJobs, failedTheSameWay, errorSummary, toolException, sameToolException, unstableBuildError,
  compilerCrashSite, compilerCrashSites, sameCompilerCrash, compilerCrashError, changedPrograms, PYTHON_CHECK, toolPythonProblem, brokenPython,
  damagedPythonError, buildSteadily, builtUnsteadily, status, environment, environmentAtRoot, check,
  fetchVerified, hashFile, assetFor, prepare, pruneToolsets, nativeTarPath, unpackNative, nativeUnpackArgs, renameRetrying, hardLinksWork, unpackScript };
