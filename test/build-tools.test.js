'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const crypto = require('node:crypto');
const { spawnSync } = require('node:child_process');
const tar = require('tar');
const tools = require('../src/build-tools');
const x64Tools = { skip: process.arch !== 'x64' && 'Linux/Windows tool archives require an x64 host.' };

test('Linux private Make builds a nested CMake project when the tools path contains spaces', {
  skip: process.platform !== 'linux'
}, t => {
  const cmake = spawnSync('sh', ['-c', 'command -v cmake'], { encoding: 'utf8' }).stdout.trim();
  const make = spawnSync('sh', ['-c', 'command -v make'], { encoding: 'utf8' }).stdout.trim();
  if (!cmake || !make) return t.skip('This integration check requires CMake and GNU Make.');
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'sms private tools with spaces-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const bin = path.join(root, 'env', 'bin');
  const source = path.join(root, 'project');
  const child = path.join(source, 'child');
  fs.mkdirSync(bin, { recursive: true });
  fs.mkdirSync(child, { recursive: true });
  fs.symlinkSync(make, path.join(bin, 'make'));
  fs.writeFileSync(path.join(source, 'CMakeLists.txt'), `
    cmake_minimum_required(VERSION 3.20)
    project(path_probe NONE)
    include(ExternalProject)
    ExternalProject_Add(child SOURCE_DIR "\${CMAKE_CURRENT_SOURCE_DIR}/child"
      BINARY_DIR "\${CMAKE_CURRENT_BINARY_DIR}/child" INSTALL_COMMAND "")
  `);
  fs.writeFileSync(path.join(child, 'CMakeLists.txt'), `
    cmake_minimum_required(VERSION 3.20)
    project(child NONE)
    add_custom_target(path_probe ALL COMMAND "\${CMAKE_COMMAND}" -E touch "\${CMAKE_BINARY_DIR}/passed")
  `);
  const build = path.join(root, 'build');
  const env = tools.environmentAtRoot(root, { ...process.env, PATH: `${bin}:${process.env.PATH}` }, 'linux');
  for (const args of [
    ['-S', source, '-B', build, '-G', 'Unix Makefiles', `-DCMAKE_MAKE_PROGRAM:FILEPATH=${path.join(bin, 'make')}`],
    ['--build', build]
  ]) {
    const result = spawnSync(cmake, args, { env, encoding: 'utf8', timeout: 30000 });
    assert.equal(result.status, 0, `${result.stdout}\n${result.stderr}`);
  }
  assert.ok(fs.existsSync(path.join(build, 'child', 'passed')));
});

test('the tools name the game\'s clang, quoted for a path with spaces, on every system', t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'colo tools zig-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  fs.mkdirSync(path.join(root, 'env', 'bin'), { recursive: true });
  fs.mkdirSync(path.join(root, 'msys64'));
  const linux = tools.environmentAtRoot(root, { PATH: '/usr/bin' }, 'linux');
  const forward = file => file.replaceAll('\\', '/');   // what the launcher hands the port, on every system
  assert.equal(linux.COLO_CLANG, `"${forward(path.join(root, 'env', 'zig', 'zig'))}" clang`);
  assert.equal(linux.COLO_CLANG_INC, `${forward(path.join(root, 'env', 'zig'))}/lib/include`);
  assert.equal(linux.COLO_SDL_INC, path.join(root, 'env', 'include', 'SDL2'));
  assert.equal(linux.CPATH, path.join(root, 'env', 'include'));
  assert.equal(linux.LIBRARY_PATH, path.join(root, 'env', 'lib'));
  const windows = tools.environmentAtRoot(root, { Path: 'C:\\WINDOWS' }, 'win32');
  assert.match(windows.COLO_CLANG, /^".*llvm-mingw\/bin\/clang-19\.exe"$/);
  assert.match(windows.COLO_CLANG_INC, /llvm-mingw\/lib\/clang\/19\/include$/);
  assert.equal(windows.COLO_CLANG.includes('\\'), false);
  const mac = tools.environmentAtRoot(root, { PATH: '/usr/bin' }, 'darwin');
  assert.equal(mac.COLO_LLD, path.join(root, 'env', 'bin', 'ld.lld'));
  assert.equal(mac.COLO_OBJCOPY, path.join(root, 'env', 'bin', 'llvm-objcopy'));
  assert.equal(mac.COLO_NM, path.join(root, 'env', 'bin', 'llvm-nm'));
});

test('a corrupt tool archive preserves the existing tools', x64Tools, async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-tools-test-'));
  try {
    const root = tools.rootFor(dir, 'linux');
    fs.mkdirSync(root, { recursive: true });
    fs.writeFileSync(path.join(root, 'keep.txt'), 'existing tools');
    const archive = path.join(dir, 'tools.tar.gz');
    fs.writeFileSync(archive, 'corrupt archive');
    await assert.rejects(tools.prepare(dir, { platform: 'linux', forcePrivate: true,
      archiveFile: archive, source: { name: 'tools.tar.gz', sha256: '0'.repeat(64) } }), /SHA-256/);
    assert.equal(fs.readFileSync(path.join(root, 'keep.txt'), 'utf8'), 'existing tools');
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});

test('failed archive relocation restores the previous tools', x64Tools, async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-tools-test-'));
  try {
    const root = tools.rootFor(dir, 'linux');
    fs.mkdirSync(root, { recursive: true });
    fs.writeFileSync(path.join(root, 'keep.txt'), 'existing tools');
    const staging = path.join(dir, 'fixture');
    fs.mkdirSync(path.join(staging, 'env'), { recursive: true });
    fs.writeFileSync(path.join(staging, 'env', 'payload'), 'new tools');
    const archive = path.join(dir, 'tools.tar.gz');
    await tar.c({ gzip: true, file: archive, cwd: staging }, ['env']);
    await assert.rejects(tools.prepare(dir, { platform: 'linux', forcePrivate: true,
      archiveFile: archive, source: { name: 'tools.tar.gz', sha256: await tools.hashFile(archive) },
      run: async () => { throw new Error('relocation failed'); } }), /relocation failed/);
    assert.equal(fs.readFileSync(path.join(root, 'keep.txt'), 'utf8'), 'existing tools');
    assert.equal(fs.existsSync(path.join(root, 'env')), false);
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});

// A matching tools installation with every required file, at rootFor's location.
function installedTools(dir, platform) {
  const root = tools.rootFor(dir, platform);
  fs.mkdirSync(root, { recursive: true });
  fs.writeFileSync(path.join(root, 'ready.json'), JSON.stringify({ toolset: tools.toolsetFor(platform), archiveSha256: tools.assetFor(platform).sha256 }));
  for (const file of tools.missingTools(dir, platform)) {
    fs.mkdirSync(path.dirname(path.join(root, file)), { recursive: true });
    fs.writeFileSync(path.join(root, file), 'fixture');
  }
  return root;
}

test('Windows tools that lose an executable after setup are no longer ready, and a failed build names it', t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-deleted-tools-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  assert.equal(tools.missingTools(dir, 'win32'), null);
  assert.equal(tools.deletedToolsError(dir, 'win32'), null);
  const root = installedTools(dir, 'win32');
  assert.ok(['ninja.exe', 'cmake.exe', 'python.exe', 'g++.exe']
    .every(name => fs.existsSync(path.join(root, 'msys64', 'mingw64', 'bin', name))));
  assert.equal(tools.privateReady(dir, 'win32'), true);
  assert.equal(tools.deletedToolsError(dir, 'win32'), null);
  fs.rmSync(path.join(root, 'msys64', 'mingw64', 'bin', 'ninja.exe'));
  assert.equal(tools.privateReady(dir, 'win32'), false);
  assert.deepEqual(tools.missingTools(dir, 'win32'), [path.join('msys64', 'mingw64', 'bin', 'ninja.exe')]);
  assert.deepEqual(tools.status(dir, 'win32', {}), { ready: false, mode: 'missing' });
  const message = tools.deletedToolsError(dir, 'win32').message;
  assert.match(message, /missing ninja\.exe\. Antivirus/);
  assert.ok(message.includes(path.dirname(root)));
  for (const name of ['cmake.exe', 'g++.exe', 'objcopy.exe', 'python.exe', 'gcc.exe'])
    fs.rmSync(path.join(root, 'msys64', 'mingw64', 'bin', name));
  assert.match(tools.deletedToolsError(dir, 'win32').message, /missing gcc\.exe, g\+\+\.exe, objcopy\.exe, cmake\.exe and 2 more\./);
  // Another toolset's files say nothing about this release's.
  fs.writeFileSync(path.join(root, 'ready.json'), JSON.stringify({ toolset: 'older', archiveSha256: tools.assetFor('win32').sha256 }));
  assert.equal(tools.missingTools(dir, 'win32'), null);
});

test('a Windows build that antivirus breaks names the tool, and a compiler it deleted counts as missing', t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-blocked-tools-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const root = installedTools(dir, 'win32');
  const cc1plus = path.join(root, 'msys64', 'mingw64', 'lib', 'gcc', 'x86_64-w64-mingw32', '16.2.0', 'cc1plus.exe');
  assert.ok(fs.existsSync(cc1plus));
  assert.equal(tools.privateReady(dir, 'win32'), true);
  // Quarantined while the game built: the failed build says so, and setup puts it back.
  fs.rmSync(cc1plus);
  assert.equal(tools.privateReady(dir, 'win32'), false);
  assert.match(tools.deletedToolsError(dir, 'win32').message, /missing cc1plus\.exe\. Antivirus/);

  const build = [
    '[608/665] Building CXX object platform/gx/CMakeFiles/sms_gx.dir/src/gx_fifo.cpp.obj',
    'FAILED: platform/gx/CMakeFiles/sms_gx.dir/src/gx_fifo.cpp.obj',
    "g++.exe: fatal error: cannot execute 'cc1plus': CreateProcess: No such file or directory",
    'compilation terminated.',
    'ninja: build stopped: subcommand failed.'
  ];
  const blocked = tools.blockedToolError(dir, build, 'win32');
  assert.match(blocked.message, /^Windows wouldn't run cc1plus\.exe while building the game \(No such file or directory\)\. Antivirus usually causes this: restore it from your antivirus's quarantine/);
  assert.ok(blocked.message.includes(path.dirname(tools.rootFor(dir, 'win32'))));
  assert.match(blocked.message, /Exclusions\), then try again: the launcher sets up any build tools that are missing again\.$/);
  assert.equal(blocked.blockedTool, 'cc1plus.exe');
  const tool = lines => tools.blockedToolError(dir, lines, 'win32')?.blockedTool;
  assert.equal(tool(['ninja: fatal: CreateProcess: Access is denied.']), 'one of the build tools');
  assert.equal(tool(['/usr/bin/bash: line 1: /c/Users/me/msys64/mingw64/bin/ninja.exe: Permission denied']), 'ninja.exe');
  assert.equal(tool(["clang++: error: unable to execute command: Couldn't execute program 'C:\\\\T\\\\msys64\\\\mingw64\\\\bin\\\\ld.lld.exe': Access is denied."]), 'ld.lld.exe');
  assert.match(tools.blockedToolError(dir, ['ninja: fatal: CreateProcess: Operation did not complete successfully because the file contains a virus or potentially unwanted software.'], 'win32').message,
    /contains a virus or potentially unwanted software\)\. Antivirus/);
  // An ordinary compile error, and other systems, are left as they are.
  assert.equal(tools.blockedToolError(dir, ["gx_fifo.cpp:12:3: error: expected ';' before '}' token", 'ninja: build stopped: subcommand failed.'], 'win32'), null);
  assert.equal(tools.blockedToolError(dir, build, 'linux'), null);
  assert.equal(tools.blockedToolError(dir, undefined, 'win32'), null);
});

test('setup unpacks tools that lost files again, and names files still missing after unpacking', x64Tools, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-deleted-tools-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const root = installedTools(dir, 'linux');
  fs.rmSync(path.join(root, 'env', 'bin', 'cmake'));
  const staging = path.join(dir, 'fixture');
  fs.mkdirSync(path.join(staging, 'env', 'bin'), { recursive: true });
  fs.writeFileSync(path.join(staging, 'env', 'bin', 'g++'), 'fixture');
  const archive = path.join(dir, 'tools.tar.gz');
  await tar.c({ gzip: true, file: archive, cwd: staging }, ['env']);
  const details = [];
  await assert.rejects(tools.prepare(dir, { platform: 'linux', archiveFile: archive,
    source: { name: 'tools.tar.gz', sha256: await tools.hashFile(archive) }, run: async () => {},
    progress: (_percent, detail) => details.push(detail) }), error => {
    // Only g++ was in the archive: what's still missing after unpacking is named, for the alert.
    assert.match(error.message, /^The build tools are missing git, cmake, ninja, python3 and \d+ more\. Then try again\.$/);
    assert.ok(error.missingTools.includes(path.join('env', 'bin', 'cmake')));
    return true;
  });
  assert.equal(details[0], 'The build tools are missing cmake. Setting them up again.');
  // The installation it replaced comes back.
  assert.equal(fs.existsSync(path.join(root, 'env', 'bin', 'git')), true);
});

test('matching legacy tools are reused, while changed archives get a separate root and leave old tools intact', t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-tool-versions-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const legacy = tools.legacyRootFor(dir, 'linux');
  fs.mkdirSync(legacy, { recursive: true });
  fs.writeFileSync(path.join(legacy, 'ready.json'), JSON.stringify({ toolset: tools.toolsetFor('linux'), archiveSha256: tools.assetFor('linux').sha256 }));
  fs.writeFileSync(path.join(legacy, 'keep.txt'), 'libraries for my older game');
  assert.equal(tools.rootFor(dir, 'linux'), legacy);
  fs.writeFileSync(path.join(legacy, 'ready.json'), JSON.stringify({ toolset: 'older', archiveSha256: '0'.repeat(64) }));
  assert.notEqual(tools.rootFor(dir, 'linux'), legacy);
  assert.equal(fs.readFileSync(path.join(legacy, 'keep.txt'), 'utf8'), 'libraries for my older game');
});

test('fallback play can use a recorded older Windows toolset without downloading the current tools', t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-old-tools-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  fs.mkdirSync(path.join(dir, 'msys64'));
  const current = tools.environmentAtRoot(dir, { PATH: 'existing path' }, 'win32');
  assert.equal(current.MSYS2_ROOT, path.join(dir, 'msys64'));
  assert.equal(current.MSYSTEM, 'MINGW64');
  assert.ok(current.PATH.startsWith(path.join(dir, 'msys64', 'mingw64', 'bin')));
  assert.ok(current.PATH.includes(path.join(dir, 'msys64', 'usr', 'bin')));
});

test('an explicit COLO_MSYS2_ROOT replaces the bundled Windows tools without downloading them', t => {
  const userData = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-own-msys2-'));
  t.after(() => fs.rmSync(userData, { recursive: true, force: true }));
  const own = path.join(userData, 'Win7 MSYS2');
  assert.deepEqual(tools.status(userData, 'win32', {}), { ready: false, mode: 'missing' });
  assert.deepEqual(tools.status(userData, 'win32', { COLO_MSYS2_ROOT: own }), { ready: true, mode: 'own' });
  assert.equal(tools.status(userData, 'linux', { COLO_MSYS2_ROOT: own }).mode, 'missing');
  const env = tools.environment(userData, { PATH: 'system', COLO_MSYS2_ROOT: own }, 'win32');
  assert.equal(env.MSYS2_ROOT, own);
  assert.equal(env.MSYSTEM, 'MINGW64');
  assert.ok(env.PATH.startsWith(`${path.join(own, 'mingw64', 'bin')};${path.join(own, 'usr', 'bin')};`));
  // Their MSYS2 has no compiler for the game: the port downloads its own, or uses the clang they name.
  assert.equal('COLO_CLANG' in env, false);
  assert.equal('COLO_CLANG_INC' in env, false);
  const clang = { COLO_CLANG: '"C:/llvm/bin/clang-19.exe"', COLO_CLANG_INC: 'C:/llvm/lib/clang/19/include' };
  assert.deepEqual((({ COLO_CLANG, COLO_CLANG_INC }) => ({ COLO_CLANG, COLO_CLANG_INC }))(
    tools.environment(userData, { PATH: 'system', COLO_MSYS2_ROOT: own, ...clang }, 'win32')), clang);
  // Play's recorded toolset still yields to the player's choice.
  fs.mkdirSync(path.join(userData, 'recorded', 'msys64'), { recursive: true });
  assert.equal(tools.environmentAtRoot(path.join(userData, 'recorded'), { COLO_MSYS2_ROOT: own }, 'win32').MSYS2_ROOT, own);
});

test('Windows build keeps the system Path that a copied environment spells Path', t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-path-tools-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  fs.mkdirSync(path.join(root, 'msys64', 'usr', 'bin'), { recursive: true });
  fs.writeFileSync(path.join(root, 'msys64', 'usr', 'bin', 'bash.exe'), '');
  // A copy of process.env on Windows, as port.buildEnvironment makes it.
  const env = tools.environmentAtRoot(root, { Path: 'C:\\WINDOWS\\system32', }, 'win32');
  assert.deepEqual(Object.keys(env).filter(key => key.toUpperCase() === 'PATH'), ['PATH']);
  assert.ok(env.PATH.startsWith(path.join(root, 'msys64', 'mingw64', 'bin')));
  assert.ok(env.PATH.endsWith(';C:\\WINDOWS\\system32'));
  const port = require('../src/port');
  for (const command of [port.buildCommand(root, 'win32', { ...env, Path: 'stale' }),
    port.buildCommand(root, 'win32', { Path: 'C:\\WINDOWS\\system32', MSYS2_ROOT: path.join(root, 'msys64') }),
    port.gameRunCommand(root, 'disc.iso', 'win32', { Path: 'C:\\WINDOWS\\system32', MSYS2_ROOT: path.join(root, 'msys64') })]) {
    assert.deepEqual(Object.keys(command.env).filter(key => key.toUpperCase() === 'PATH'), ['PATH']);
    assert.ok(command.env.PATH.endsWith(';C:\\WINDOWS\\system32'));
  }
});

test('Windows build tools ignore another Python install\'s environment', t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-python-env-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  fs.mkdirSync(path.join(root, 'msys64', 'usr', 'bin'), { recursive: true });
  fs.writeFileSync(path.join(root, 'msys64', 'usr', 'bin', 'bash.exe'), '');
  const host = { Path: 'C:\\WINDOWS\\system32', PYTHONPATH: 'C:\\Python312\\DLLs', PythonHome: 'C:\\Python312',
    PYTHONSTARTUP: 'startup.py', PYTHONUSERBASE: 'C:\\Users\\me\\py', PythonNoUserSite: '', PYTHONUTF8: '1' };
  const python = env => Object.keys(env).filter(key => key.toUpperCase().startsWith('PYTHON')).sort();
  const env = tools.environmentAtRoot(root, host, 'win32');
  assert.deepEqual(python(env), ['PYTHONNOUSERSITE', 'PYTHONUTF8']);
  assert.equal(env.PYTHONNOUSERSITE, '1');
  const command = require('../src/port').textureCommand(root, 'win32', env);
  assert.deepEqual(python(command.env), ['PYTHONNOUSERSITE', 'PYTHONUTF8']);
  fs.mkdirSync(path.join(root, 'env'));
  assert.equal(tools.environmentAtRoot(root, { PYTHONPATH: 'kept' }, 'linux').PYTHONPATH, 'kept');
});

test('Windows tools give Python a non-empty CA bundle when MinGW\'s shipped empty', t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-ca-bundle-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const msys = path.join(root, 'msys64');
  const mingw = path.join(msys, 'mingw64', 'etc', 'ssl', 'cert.pem');
  const usr = path.join(msys, 'usr', 'ssl', 'certs', 'ca-bundle.crt');
  for (const file of [mingw, usr]) fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.mkdirSync(path.join(msys, 'usr', 'bin'));
  fs.writeFileSync(path.join(msys, 'usr', 'bin', 'bash.exe'), '');
  // The 2026-10-05.1 archive: MinGW's bundle is 0 bytes, MSYS2's is complete.
  fs.writeFileSync(mingw, '');
  fs.writeFileSync(usr, '-----BEGIN CERTIFICATE-----\n');
  const env = tools.environmentAtRoot(root, { Path: 'C:\\WINDOWS\\system32', }, 'win32');
  assert.equal(env.SSL_CERT_FILE, usr);
  assert.equal(require('../src/port').textureCommand(root, 'win32', env).env.SSL_CERT_FILE, usr);
  // A repaired MinGW bundle is preferred.
  fs.writeFileSync(mingw, '-----BEGIN CERTIFICATE-----\n');
  assert.equal(tools.environmentAtRoot(root, { }, 'win32').SSL_CERT_FILE, mingw);
  // The player's own bundle wins, but not a stale setting naming nothing.
  const own = path.join(root, 'company.pem');
  fs.writeFileSync(own, '-----BEGIN CERTIFICATE-----\n');
  assert.equal(tools.environmentAtRoot(root, { ssl_cert_file: own, }, 'win32').ssl_cert_file, own);
  const stale = tools.environmentAtRoot(root, { ssl_cert_file: path.join(root, 'gone.pem'), }, 'win32');
  assert.deepEqual(Object.keys(stale).filter(key => key.toUpperCase() === 'SSL_CERT_FILE'), ['SSL_CERT_FILE']);
  assert.equal(stale.SSL_CERT_FILE, mingw);
  // Linux and Mac keep their own OpenSSL configuration.
  fs.mkdirSync(path.join(root, 'env'));
  assert.equal(tools.environmentAtRoot(root, {}, 'linux').SSL_CERT_FILE, undefined);
});

const posixOnly = { skip: process.platform === 'win32' && 'Uses POSIX shell scripts and the system tar.' };

test('native unpacking counts the files tar names and reports progress', posixOnly, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-native-unpack-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const source = path.join(dir, 'source', 'msys64');
  fs.mkdirSync(source, { recursive: true });
  for (let i = 0; i < 2500; i++) fs.writeFileSync(path.join(source, `f${i}`), '');
  const archive = path.join(dir, 'tools.tar.gz');
  await tar.c({ gzip: true, file: archive, cwd: path.join(dir, 'source') }, ['msys64']);
  const staging = path.join(dir, 'staging');
  fs.mkdirSync(staging);
  const reports = [];
  const files = await tools.unpackNative('tar', ['-xvzf', archive, '-C', staging, 'msys64'],
    (percent, detail) => reports.push(detail));
  assert.ok(files >= 2500, `${files} files named`);
  assert.ok(reports.includes(`Unpacking build tools… ${(2000).toLocaleString()} files`), reports.join('\n'));
  assert.ok(fs.existsSync(path.join(staging, 'msys64', 'f2499')));
});

test('Windows tar is given the archive and staging folder by names without the folder above them', () => {
  // Windows' tar.exe gets "?" for an emoji in its arguments, and can't open the archive.
  const folder = 'C:\\Onedrive\\OD Games\\\u{1F3AE} PC Recomps\\Colosseum-Launcher-Portable\\build-tools';
  const { args, cwd } = tools.nativeUnpackArgs(`${folder}\\colo-build-tools-windows-x64.tar.gz`,
    `${folder}\\.unpack-a1B2c3`, 'msys64', folder, path.win32);
  assert.deepEqual(args, ['-xvzf', 'colo-build-tools-windows-x64.tar.gz', '-C', '.unpack-a1B2c3', 'msys64']);
  assert.equal(cwd, folder);
  assert.ok(args.every(arg => /^[\x20-\x7e]+$/.test(arg)), args.join(' '));
  // An archive chosen from elsewhere keeps its full path.
  assert.equal(tools.nativeUnpackArgs('D:\\tools.tar.gz', `${folder}\\.unpack-x`, 'msys64', folder, path.win32).args[1],
    'D:\\tools.tar.gz');
});

test('native unpacking runs tar in the given folder, with names relative to it', posixOnly, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-native-cwd-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const folder = path.join(dir, '\u{1F3AE} Games', 'build-tools');
  fs.mkdirSync(path.join(folder, 'source', 'msys64'), { recursive: true });
  fs.writeFileSync(path.join(folder, 'source', 'msys64', 'ok'), '');
  const archive = path.join(folder, 'tools.tar.gz');
  await tar.c({ gzip: true, file: archive, cwd: path.join(folder, 'source') }, ['msys64']);
  const staging = fs.mkdtempSync(path.join(folder, '.unpack-'));
  const { args, cwd } = tools.nativeUnpackArgs(archive, staging, 'msys64', folder);
  assert.ok(args.every(arg => !arg.includes(dir)), args.join(' '));
  await tools.unpackNative('tar', args, () => {}, { folder, cwd });
  assert.ok(fs.existsSync(path.join(staging, 'msys64', 'ok')));
});

test('native unpacking stops a tar that names no file for the stall time', posixOnly, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-native-stall-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const fake = path.join(dir, 'tar');
  fs.writeFileSync(fake, '#!/bin/sh\necho msys64/first\nexec sleep 30\n', { mode: 0o755 });
  const started = Date.now();
  await assert.rejects(tools.unpackNative(fake, [], () => {}, { stallMs: 1000 }),
    /stopped: tar named no new file for 1 s \(after 1 files\).*Last file: msys64\/first/);
  assert.ok(Date.now() - started < 10000, 'the stalled tar was stopped');
});

test('native unpacking reports what a failing tar said', posixOnly, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-native-fail-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const fake = path.join(dir, 'tar');
  fs.writeFileSync(fake, '#!/bin/sh\necho "tar: msys64/x: Path too long" >&2\nexit 2\n', { mode: 0o755 });
  await assert.rejects(tools.unpackNative(fake, [], () => {}), /failed \(tar exit code 2\)\. tar: msys64\/x: Path too long/);
});

test('native unpacking reports the files bsdtar could not write, not the last names it listed, and what to do', posixOnly, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-native-errors-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  // As Windows' tar.exe does: errors follow their file's name, long before it exits.
  const bsdtar = (name, reason) => {
    const fake = path.join(dir, name);
    fs.writeFileSync(fake, `#!/bin/sh
echo "x msys64/usr/bin/ok.exe" >&2
for n in 1 2 3 4 5; do echo "x msys64/opt/deep/file$n.hpp: Can't create '\\\\?\\C:\\Users\\me\\Downloads\\Colosseum-Launcher-Portable\\build-tools\\file$n.hpp': ${reason}" >&2; done
for n in 1 2 3 4 5 6; do echo "x msys64/opt/last$n.hpp" >&2; done
echo "tar.exe: Error exit delayed from previous errors." >&2
exit 1
`, { mode: 0o755 });
    return fake;
  };
  const folder = 'C:\\Users\\me\\Downloads\\Colosseum-Launcher-Portable\\build-tools';
  const failure = async reason => {
    try { await tools.unpackNative(bsdtar(`tar-${reason.length}`, reason), [], () => {}, { folder }); }
    catch (error) { return error.message; }
    assert.fail('tar failed');
  };
  const denied = await failure('Permission denied');
  assert.match(denied, /^Unpacking the build tools failed \(tar exit code 1\)\. 5 files failed, the first: x msys64\/opt\/deep\/file1\.hpp: Can't create .*Permission denied \| x msys64\/opt\/deep\/file2\.hpp/);
  assert.doesNotMatch(denied, /file4\.hpp|last\d|Error exit delayed/);
  assert.match(denied, /Antivirus, or Windows Security's Controlled folder access, blocked writing them: allow C:\\Users\\me\\Downloads\\Colosseum-Launcher-Portable\\build-tools there/);
  assert.match(await failure('Filename too long'), /Windows can't create a path of 260 characters or more, and C:\\Users\\me\\Downloads\\Colosseum-Launcher-Portable\\build-tools is too deep for the build tools: move the launcher to a short folder such as C:\\Games/);
  assert.match(await failure('No space left on device'), /The drive holding C:\\Users\\me\\Downloads\\Colosseum-Launcher-Portable\\build-tools is full/);
  assert.match(await failure('There is not enough space on the disk.'), /The drive holding C:\\Users\\me\\Downloads\\Colosseum-Launcher-Portable\\build-tools is full/);
  // bsdtar's "Write failed" may be a full drive (hintedError checks) or antivirus.
  assert.match(await failure('Write failed'), /The drive holding C:\\Users\\me\\Downloads\\Colosseum-Launcher-Portable\\build-tools may be full, or antivirus blocked writing them/);
});

test('Windows retries a rename that antivirus blocks for a moment', async () => {
  let calls = 0;
  const waits = [];
  const busy = code => Object.assign(new Error(`${code}: operation not permitted, rename`), { code });
  const rename = () => { if (++calls < 4) throw busy(calls === 2 ? 'EBUSY' : 'EPERM'); };
  await tools.renameRetrying('a', 'b', { platform: 'win32', rename, sleep: async ms => { waits.push(ms); } });
  assert.equal(calls, 4);
  assert.deepEqual(waits, [250, 500, 750]);
});

test('a rename that stays blocked says why; other errors and systems fail at once', async () => {
  const sleep = async () => {};
  const blocked = () => { throw Object.assign(new Error('EPERM: operation not permitted'), { code: 'EPERM' }); };
  await assert.rejects(tools.renameRetrying('C:\\tools\\.unpack-x', 'C:\\tools\\windows-x64', { platform: 'win32', attempts: 3, rename: blocked, sleep }),
    error => error.code === 'EPERM' && error.buildHint === 'folder-locked' && /couldn't be moved into place \(EPERM\)\. Antivirus/.test(error.message));
  // a game folder on a Desktop OneDrive backs up (player report b9aca551)
  const onedrive = 'C:\\Users\\x\\OneDrive\\Desktop\\Games\\Colosseum Game.releases\\d371d95-594f';
  await assert.rejects(tools.renameRetrying(`${onedrive}.download-1`, onedrive, { platform: 'win32', attempts: 3, rename: blocked, sleep }),
    error => error.buildHint === 'folder-locked' && /\(EPERM\)\. OneDrive syncing .*pause OneDrive.*Change folder under Settings, Manage game\./.test(error.message));
  let calls = 0;
  const missing = () => { calls++; throw Object.assign(new Error('ENOENT'), { code: 'ENOENT' }); };
  await assert.rejects(tools.renameRetrying('a', 'b', { platform: 'win32', rename: missing, sleep }), { code: 'ENOENT' });
  await assert.rejects(tools.renameRetrying('a', 'b', { platform: 'linux', rename: blocked, sleep }), { code: 'EPERM' });
  assert.equal(calls, 1);
});

test('a real rename goes through on the first try', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'rename-'));
  try {
    fs.mkdirSync(path.join(dir, 'from'));
    await tools.renameRetrying(path.join(dir, 'from'), path.join(dir, 'to'));
    assert.ok(fs.existsSync(path.join(dir, 'to')) && !fs.existsSync(path.join(dir, 'from')));
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});

test('pruning removes toolsets no kept game uses and interrupted downloads, and keeps the rest', async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-tool-prune-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const parent = path.join(dir, 'build-tools');
  const id = tools.platformId('linux');
  const current = tools.rootFor(dir, 'linux');
  const make = (name, file = 'ready.json') => {
    fs.mkdirSync(path.join(parent, name), { recursive: true });
    fs.writeFileSync(path.join(parent, name, file), '{}');
  };
  make(path.basename(current));
  make(`${id}-aaaaaaaaaaaa`);
  make(`${id}-bbbbbbbbbbbb`);
  make(id);
  make(`${id}-aaaaaaaaaaaa.previous-0f8fad5b-d9cb-469f-a165-70867728950e`);
  make('.unpack-x1y2z3');
  make('notes', 'mine.txt');
  make('windows-x64');
  fs.writeFileSync(path.join(parent, 'colo-build-tools-linux-x64-2026-10-05.1.tar.gz.part'), 'half a download');
  fs.writeFileSync(path.join(parent, 'readme.txt'), 'mine');
  const errors = [];
  const removed = await tools.pruneToolsets(dir, [path.join(parent, `${id}-bbbbbbbbbbbb`)],
    { platform: 'linux', onError: error => errors.push(error) });
  assert.deepEqual(errors, []);
  assert.deepEqual(removed.map(item => path.basename(item)).sort(), [`.unpack-x1y2z3`, id, `${id}-aaaaaaaaaaaa`,
    `${id}-aaaaaaaaaaaa.previous-0f8fad5b-d9cb-469f-a165-70867728950e`, 'colo-build-tools-linux-x64-2026-10-05.1.tar.gz.part'].sort());
  assert.deepEqual(fs.readdirSync(parent).sort(), [path.basename(current), `${id}-bbbbbbbbbbbb`, 'notes', 'readme.txt', 'windows-x64'].sort());
  assert.deepEqual(await tools.pruneToolsets(path.join(dir, 'none'), [], { platform: 'linux' }), []);
});

test('pruning keeps every toolset when a kept game\'s tools are not known', async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-tool-prune-unknown-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const id = tools.platformId('linux');
  fs.mkdirSync(path.join(dir, 'build-tools', `${id}-aaaaaaaaaaaa`), { recursive: true });
  fs.mkdirSync(path.join(dir, 'build-tools', '.unpack-abc'));
  const removed = await tools.pruneToolsets(dir, [], { platform: 'linux', leftoversOnly: true });
  assert.deepEqual(removed.map(item => path.basename(item)), ['.unpack-abc']);
  assert.ok(fs.existsSync(path.join(dir, 'build-tools', `${id}-aaaaaaaaaaaa`)));
});

test('a Windows step whose MSYS2 programs cannot fork() points to Mandatory ASLR', () => {
  // wariie's clone, which failed the same way on every try.
  const clone = [
    "Cloning into 'C:/Users/me/AppData/Roaming/colosseum-launcher/sms-pc-port.download-1'...",
    '      0 [main] git-remote-https 1234 child_copy: dll data read copy failed, 0x7FFE0000..0x7FFE1000, done 0, windows pid 5678, Win32 error 299',
    'error: cannot fork() for remote-https: Resource temporarily unavailable'
  ];
  const failed = Object.assign(new Error('Download port source exited with code 128: error: cannot fork() for remote-https: Resource temporarily unavailable. See the activity log.'), { output: clone });
  const hint = tools.forkFailedError(failed, 'win32');
  assert.match(hint.message, /^Windows stopped the build tools from starting their own programs \(error: cannot fork\(\) for remote-https: Resource temporarily unavailable\)\. /);
  assert.match(hint.message, /Exploit protection settings, and set "Force randomization for images \(Mandatory ASLR\)" back to "Use default \(Off\)"\. Then restart the computer and try again\.$/);
  assert.equal(hint.buildHint, 'mandatory-aslr');
  assert.equal(tools.hintedError(failed, { dataFolder: 'C:\\Users\\me\\AppData\\Roaming\\colosseum-launcher', platform: 'win32' }).buildHint, 'mandatory-aslr');
  for (const line of [clone[1], 'bash: fork: retry: Resource temporarily unavailable', 'make: fork: Resource temporarily unavailable',
    '      1 [main] bash 99 child_copy: cygheap read copy failed, 0x0..0x0, done 0, windows pid 1, Win32 error 299',
    '      0 [main] sh 3 dofork: child -1 - died waiting for dll loading, errno 11'])
    assert.ok(tools.forkFailed([line], 'win32'), line);
  // Other errors, other systems, and an error that already says this, are left as they are.
  assert.equal(tools.forkFailedError(new Error('fatal: early EOF'), 'win32'), null);
  assert.equal(tools.forkFailedError({ message: 'x', output: ["gx_fifo.cpp:12:3: error: expected ';' before '}' token"] }, 'win32'), null);
  assert.equal(tools.forkFailedError(failed, 'linux'), null);
  assert.equal(tools.forkFailedError(hint, 'win32'), null);
  assert.equal(tools.forkFailedError(undefined, 'win32'), null);
});

test('a build that stops at random steps runs again with fewer jobs, and a real error stops it at once', () => {
  // A Dec 7 2026 player build (31.7 GB, 28 threads): every try stopped at another step, with errors from inside
  // Python's own code or an access violation, and once Ninja itself crashed.
  const G = 'E:/EMULATION/Colosseum Launcher/Colosseum Game/build/obj/game';
  const failure = (code, step, ...lines) => Object.assign(new Error(`Build Pokémon Colosseum exited with code ${code}: ninja: build stopped: subcommand failed. See the activity log.`),
    { output: [`[1225/3266] IR "${G}/../../mirror/src/game/x.c"`, `FAILED: [code=${code}] ${step} `, ...lines, 'ninja: build stopped: subcommand failed.'] });
  const python = failure(1, `${G}/wazaViewer_candidate_801D5A94.be.ll`,
    '  File "C:/Users/squir/AppData/Roaming/colosseum-launcher/build-tools/windows-x64-a3a916d192b1/msys64/mingw64/lib/python3.14/re/_parser.py", line 190, in getwidth',
    "TypeError: '>' not supported between instances of 'NoneType' and 'int'");
  const ownTool = failure(1, `${G}/memo_candidate_8025FF18.be.ll`,
    '  File "E:/EMULATION/Colosseum Launcher/Colosseum Game/tools/befix.py", line 51, in split_top', "TypeError: 'bool' object is not iterable");
  const crashed = failure(3221225477, `${G}/menuPokemonOpen_exact.be.ll`);
  const ninja = Object.assign(new Error('Build Pokémon Colosseum exited with code 139'), { output: [`FAILED: [code=3221225477] ${G}/../hsd/displayfunc.be.ll`,
    'ninja: build stopped: subcommand failed.', "/e/EMULATION/Colosseum Launcher/Colosseum Game/build.sh: line 29:   431 Segmentation fault         ninja -C \"$GB\" -f build.ninja -j\"$JOBS\" game"] });

  assert.equal(tools.failedStep(python), `${G}/wazaViewer_candidate_801D5A94.be.ll`);
  assert.equal(tools.failedStep(crashed), `${G}/menuPokemonOpen_exact.be.ll`);
  assert.equal(tools.failedStep({ message: 'x', output: ['clang: error: no such file'] }), null);
  assert.equal(tools.buildCrashed(crashed), true);
  assert.equal(tools.buildCrashed(ninja), true);
  assert.equal(tools.buildCrashed(['clang-19: error: clang frontend command failed due to signal (use -v to see invocation)']), true);
  assert.equal(tools.buildCrashed(python), false);
  // Dec 8 2026, the same PC's XD build: GCC stopped inside one of its own headers, which it compiles every other time.
  assert.equal(tools.buildCrashed(['[stderr] C:/x/msys64/mingw64/lib/gcc/x86_64-w64-mingw32/16.2.0/include/avx512vlbwintrin.h:2575:1: ' +
    'internal compiler error: in c_addr_space_name, at c-family/c-common.cc:657']), true);

  // 21 jobs, then 6, then 2, then none; a small PC's build has no fewer to try.
  assert.deepEqual([21, 6, 2].map(tools.fewerJobs), [6, 2, null]);
  assert.deepEqual([28, 8, 5, 3, 1, 0, 'x'].map(tools.fewerJobs), [7, 2, 2, 2, null, null, null]);

  // Another step, or a crash at the same step, is random; the same step with the same kind of error is a real error.
  assert.equal(tools.failedTheSameWay(python, ownTool), false);
  assert.equal(tools.failedTheSameWay(crashed, crashed), false);
  assert.equal(tools.failedTheSameWay(python, failure(1, `${G}/wazaViewer_candidate_801D5A94.be.ll`, 'TypeError: something else')), true);
  const real = { message: 'x', output: ["host/gx_fifo.cpp:12:3: error: expected ';' before '}' token"] };
  // No step: the same error twice is a real one (the first still runs again with fewer jobs); another error is random.
  assert.equal(tools.failedTheSameWay(real, real), true);
  assert.equal(tools.failedTheSameWay(real, { message: 'y', output: [] }), false);
  assert.equal(tools.failedTheSameWay(real, crashed), false);

  const hint = tools.repeatedBuildError([python, ownTool, crashed], 2);
  assert.equal(hint.buildHint, 'repeated-build-failure');
  assert.match(hint.message, /^The build failed after 3 tries at 3 different steps, even with 2 jobs at once\. Last error: FAILED: \[code=3221225477\] .+menuPokemonOpen_exact\.be\.ll\. /);
  assert.match(hint.message, /press Install again.+Send logs/);
  assert.deepEqual(hint.output, crashed.output);
  // Errors that already say what's wrong are left as they are.
  assert.equal(tools.hintedError(hint, { dataFolder: 'C:\\x', platform: 'win32' }), null);
});

test('buildSteadily: fewer jobs after random failures, the real error after the same failure twice', async () => {
  const fail = (step, why = "TypeError: 'bool' object is not iterable") => Object.assign(new Error('Build exited with code 1'),
    { output: [`FAILED: [code=1] build/obj/game/${step}.be.ll`, why, 'ninja: build stopped: subcommand failed.'] });
  const run = async (outcomes, jobs = 21) => {
    const tried = [], said = [], state = { jobs };
    const compile = async j => { tried.push(j); const next = outcomes.shift(); if (next instanceof Error) throw next; return next; };
    try { return { result: await tools.buildSteadily(compile, state, { log: line => said.push(line) }), tried, said, state }; }
    catch (error) { return { error, tried, said, state }; }
  };

  // The player's PC: random steps at 21 and 6 jobs, through at 2.
  let r = await run([fail('wazaViewer_candidate_801D5A94'), fail('memo_candidate_8025FF18'), 'built']);
  assert.equal(r.result, 'built');
  assert.deepEqual(r.tried, [21, 6, 2]);
  assert.match(r.said[0], /^The build stopped at wazaViewer_candidate_801D5A94\.be\.ll with 21 jobs at once\. Building again with 6…$/);
  assert.equal(tools.builtUnsteadily(r.state), true);

  // A crash with two jobs gets a single-job retry. Regular errors still stop at two.
  const crash = Object.assign(fail('c'), { output: ['FAILED: [code=3221225477] build/obj/game/c.be.ll'] });
  r = await run([fail('a'), fail('b'), crash, 'built']);
  assert.deepEqual(r.tried, [21, 6, 2, 1]);
  assert.equal(r.result, 'built');
  assert.match(r.said.at(-1), /Building again with one job at a time/);
  r = await run([fail('a'), fail('b'), fail('c')]);
  assert.deepEqual(r.tried, [21, 6, 2]);
  assert.equal(r.error.buildHint, 'repeated-build-failure');
  assert.match(r.error.message, /^The build failed after 3 tries at 3 different steps, even with 2 jobs at once/);

  // A real error: the same step twice. One try with fewer jobs, then that error as it is.
  const real = fail('menuShop_exact_80029AC8', "menuShop.c:12:3: error: expected ';'");
  r = await run([real, fail('menuShop_exact_80029AC8', "menuShop.c:12:3: error: expected ';'")]);
  assert.deepEqual(r.tried, [21, 6]);
  assert.match(r.error.output[1], /expected ';'/);
  assert.equal(r.error.buildHint, undefined);

  // Player report 7a003e33 (Dec 9): no step ever failed (the build stopped before it ran), the same error each try. It is
  // logged, tried once with fewer jobs, and then shown as it is, not as an unstable PC.
  const early = () => new Error("EEXIST: file already exists, open 'C:\\Games\\Colosseum Game\\build.launcher-transaction.json'");
  r = await run([early(), early(), early()], 12);
  assert.deepEqual(r.tried, [12, 3]);
  assert.match(r.said[0], /^The build stopped \(EEXIST: file already exists, open .+\.launcher-transaction\.json'\) with 12 jobs at once\. Building again with 3/);
  assert.match(r.error.message, /^EEXIST/);
  assert.equal(r.error.buildHint, undefined);
  // Two rename errors that differ only by a random UUID in `.previous-<uuid>` are still the same error,
  // and a locked-folder hint stops at once without retrying with fewer jobs.
  const renameErr = id => new Error(`EPERM: operation not permitted, rename 'C:\\game\\build' -> 'C:\\game\\build.previous-${id}'`);
  assert.equal(tools.failedTheSameWay(renameErr('5d6d7d15-25d5-4b8f-ab9b-a5a6ec7bb06c'), renameErr('11111111-2222-3333-4444-555555555555')), true);
  r = await run([Object.assign(new Error('Windows kept build in use'), { buildHint: 'folder-locked' })]);
  assert.deepEqual(r.tried, [21]);
  assert.equal(r.error.buildHint, 'folder-locked');

  // Different early errors are still random.
  r = await run([new Error('one'), new Error('two'), new Error('three')], 12);
  assert.deepEqual(r.tried, [12, 3, 2]);
  assert.equal(r.error.buildHint, 'repeated-build-failure');

  // One random failure, then through: no word about the PC; a 2-job build has no fewer jobs and shows its error.
  r = await run([fail('a'), 'built']);
  assert.deepEqual(r.tried, [21, 6]);
  assert.equal(tools.builtUnsteadily(r.state), false);
  r = await run([fail('a')], 2);
  assert.deepEqual(r.tried, [2]);
  assert.equal(r.error.buildHint, undefined);

  // 0xC0000142 still runs again with 2 jobs, up to twice; errors that say what's wrong, and a stopped build, stop at once.
  const dll = () => Object.assign(new Error('x'), { buildHint: 'dll-init-failed' });
  r = await run([dll(), dll(), dll()]);
  assert.deepEqual(r.tried, [21, 2, 2]);
  assert.equal(r.error.buildHint, 'dll-init-failed');
  r = await run([crash, dll(), 'built'], 2);
  assert.deepEqual(r.tried, [2, 1, 1]);
  r = await run([Object.assign(new Error('full'), { buildHint: 'disk-full' })]);
  assert.deepEqual(r.tried, [21]);
  const state = { jobs: 21 };
  await assert.rejects(tools.buildSteadily(async () => { throw fail('a'); }, state, { stopped: () => true }));
  assert.equal(state.jobs, 21);

  // A second call (without the compiler cache) carries on with the fewer jobs and the failures so far.
  const carried = { jobs: 21 };
  await assert.rejects(tools.buildSteadily(async () => { throw fail('same'); }, carried));
  assert.equal(carried.jobs, 6);
  const again = [];
  await assert.rejects(tools.buildSteadily(async j => { again.push(j); throw fail('same'); }, carried), /code 1/);
  assert.deepEqual(again, [6]);
});

test('a Windows build whose programs fail to start with 0xC0000142 says what usually causes it', () => {
  // jo41297's build (issue 189): Ninja's failed step, and XD's c++filt check.
  const output = ['[483/3264] IR C:/Users/olive/AppData/Roaming/colosseum-launcher/game.releases/3932e64-594f/build/mirror/src/game/gba/gba_misc_r51_800896E8_o2.c',
    'FAILED: [code=3221225794] C:/Users/olive/AppData/Roaming/colosseum-launcher/game.releases/3932e64-594f/build/ir/gba_misc.ll',
    'ninja: build stopped: subcommand failed.'];
  const failed = Object.assign(new Error('Build Pokémon Colosseum exited with code 127: ninja: build stopped: subcommand failed. See the activity log.'), { output });
  const hint = tools.dllInitFailedError(failed, 'win32');
  assert.match(hint.message, /^Windows could not start some of the build's programs \(FAILED: \[code=3221225794\] .+; 0xC0000142 means a DLL failed to start inside them\)\. /);
  assert.match(hint.message, /antivirus, overlays and screen recorders/);
  assert.equal(hint.buildHint, 'dll-init-failed');
  assert.equal(tools.hintedError(failed, { dataFolder: 'C:\\Users\\olive\\AppData\\Roaming\\colosseum-launcher', platform: 'win32' }).buildHint, 'dll-init-failed');
  for (const line of ["cxxnames: c++filt -n exited with code 3221225794 (0xC0000142: Windows could not start it) and printed ''",
    'clang exited -1073741502', "cxxnames: c++filt -n did not demangle _ZN4colo5probeEPKcl (it printed '')", 'The application was unable to start correctly (0xc0000142). Click OK to close the application.'])
    assert.ok(tools.dllInitFailed([line], 'win32'), line);
  // Numbers that only contain it, other errors, other systems, and an error that already says this, are left as they are.
  assert.equal(tools.dllInitFailed(['[13221225794/9] IR x', 'offset 0x0C00001420',
    "cxxnames: c++filt -n did not demangle _ZN4colo5probeEPKcl (it printed 'ZN4colo5probeEPKcl')"], 'win32'), false);
  assert.equal(tools.dllInitFailedError({ message: 'x', output: ["gx_fifo.cpp:12:3: error: expected ';' before '}' token"] }, 'win32'), null);
  assert.equal(tools.dllInitFailedError(failed, 'linux'), null);
  assert.equal(tools.dllInitFailedError(hint, 'win32'), null);
  assert.equal(tools.dllInitFailedError(undefined, 'win32'), null);
});

test('a step that runs out of disk space says which drive is full instead of blaming antivirus', () => {
  const dataFolder = 'C:\\Users\\me\\AppData\\Roaming\\colosseum-launcher';
  // dewarq's and gustavo_07288's: the port source download, as Node reports it.
  const node = Object.assign(new Error('ENOSPC: no space left on device, write'), { code: 'ENOSPC' });
  const hint = tools.outOfSpaceError(node, { dataFolder, gameFolder: `${dataFolder}\\sms-pc-port`, platform: 'win32' });
  assert.equal(hint.message, `Your C: drive (the launcher's data folder, ${dataFolder}) is full (ENOSPC: no space left on device, write). ` +
    'Free up space on it, then try again: the build tools take a few GB, and HD textures need about 4 GB more. ' +
    'Settings, Manage game, Free up space removes old game versions the launcher no longer uses.');
  assert.doesNotMatch(hint.message, /antivirus/i);
  assert.equal(hint.buildHint, 'disk-full');
  assert.equal(hint.noReport, true);   // the player frees up space: no Send logs
  assert.match(tools.outOfSpaceError(Object.assign(new Error('ENOSPC'), { code: 'ENOSPC' }), { dataFolder, platform: 'win32' }).message, /\(ENOSPC\)\./);
  // A game folder on another drive is named too.
  assert.match(tools.outOfSpaceError(node, { dataFolder, gameFolder: 'D:\\Games\\sms-pc-port', platform: 'win32' }).message,
    /^Your C: drive \(the launcher's data folder, .+\) or your D: drive \(the game folder, D:\\Games\\sms-pc-port\) is full/);
  // Elsewhere, the folder alone.
  assert.match(tools.outOfSpaceError(node, { dataFolder: '/home/me/.config/colosseum-launcher', platform: 'linux' }).message,
    /^The drive holding the launcher's data folder \(\/home\/me\/\.config\/colosseum-launcher\) is full/);
  // Git, Windows, MSYS2's pacman and the compilers, in a failed step's output.
  for (const line of ['fatal: write error: No space left on device', 'There is not enough space on the disk.',
    'error: Partition C:/Users/me/msys64 too full: 63379 blocks needed, 1024 blocks free', 'error: not enough free disk space',
    'cc1plus.exe: fatal error: error writing to C:\\Users\\me\\AppData\\Local\\Temp\\ccA1.s: No space left on device']) {
    const failed = Object.assign(new Error('Build Sunshine port exited with code 1. See the activity log.'), { output: ['[1/9] Building', line] });
    assert.ok(tools.outOfSpace(failed), line);
    assert.equal(tools.hintedError(failed, { dataFolder, platform: 'win32' }).buildHint, 'disk-full', line);
  }
  // A full drive wins over a fork failure, which it can cause.
  assert.equal(tools.hintedError({ message: 'x', output: ['bash: fork: Resource temporarily unavailable', 'No space left on device'] },
    { dataFolder, platform: 'win32' }).buildHint, 'disk-full');
  // Other errors, and one that already says this, are left as they are.
  assert.equal(tools.outOfSpaceError(new Error('fatal: early EOF'), { dataFolder, platform: 'win32' }), null);
  assert.equal(tools.outOfSpaceError(hint, { dataFolder, platform: 'win32' }), null);
  assert.equal(tools.hintedError(new Error('Access is denied.'), { dataFolder, platform: 'win32' }), null);
});

test('tar writes that failed on a drive short of space say the drive is full, not antivirus', () => {
  const dataFolder = 'C:\\Users\\me\\AppData\\Roaming\\colosseum-launcher';
  // Report a620df08: Windows' tar on a full C: drive says only "Write failed", 55,620 times.
  const unpack = new Error('Unpacking the build tools failed (tar exit code 1). 55,620 files failed, the first: ' +
    'x msys64/usr/bin/testpkg.exe: Write failed | x msys64/usr/bin/tic.exe: Write failed | x msys64/usr/bin/time.exe: ' +
    'Write failed. Antivirus scanning or a long folder path can cause this: try again, or allow ' +
    `${dataFolder}\\build-tools in your antivirus, or move the launcher to a short folder such as C:\\Games.`);
  const asked = [];
  const nearlyFull = folder => { asked.push(folder); return 120 * 1024 ** 2; };
  const hint = tools.hintedError(unpack, { dataFolder, platform: 'win32', free: nearlyFull });
  assert.equal(hint.buildHint, 'disk-full');
  assert.equal(hint.message, `Your C: drive (the launcher's data folder, ${dataFolder}) is full (only 120 MB free). ` +
    'Free up space on it, then try again: the build tools take a few GB, and HD textures need about 4 GB more. ' +
    'Settings, Manage game, Free up space removes old game versions the launcher no longer uses.');
  assert.deepEqual(asked, [dataFolder]);
  assert.equal(tools.outOfSpace(unpack, { folders: [dataFolder], free: nearlyFull }), true);
  // With room on the drive, or when its free space can't be read, the error is left as it is.
  const roomy = () => 50 * 1024 ** 3;
  assert.equal(tools.hintedError(unpack, { dataFolder, platform: 'win32', free: roomy }), null);
  assert.equal(tools.hintedError(unpack, { dataFolder, platform: 'win32', free: () => null }), null);
  assert.equal(tools.outOfSpace(unpack, { folders: [dataFolder], free: roomy }), false);
  assert.equal(tools.outOfSpace(unpack), false);
  // The game folder's drive counts too, and the shortfall is measured against what the build tools need.
  const game = 'D:\\Games\\sms-pc-port';
  const onD = folder => folder === game ? 3 * 1024 ** 3 : 80 * 1024 ** 3;
  assert.match(tools.hintedError(unpack, { dataFolder, gameFolder: game, platform: 'win32', free: onD, needed: 4 * 1024 ** 3 }).message,
    /or your D: drive \(the game folder, D:\\Games\\sms-pc-port\) is full \(only 3\.0 GB free\)/);
  assert.equal(tools.hintedError(unpack, { dataFolder, gameFolder: game, platform: 'win32', free: onD, needed: 2 * 1024 ** 3 }), null);
  // Another step's write error, as Git says it, on a drive short of space.
  const git = Object.assign(new Error('Download port source exited with code 128.'), { output: ['fatal: write error: Invalid argument'] });
  assert.equal(tools.hintedError(git, { dataFolder, platform: 'win32', free: nearlyFull }).buildHint, 'disk-full');
  // A failed unpack counts whatever tar said; other failures need a failed write.
  const invalid = Object.assign(new Error("x msys64/a.exe: Can't create 'a.exe': Invalid argument"), { unpackFailed: true });
  assert.equal(tools.hintedError(invalid, { dataFolder, platform: 'win32', free: nearlyFull }).buildHint, 'disk-full');
  assert.equal(tools.hintedError(new Error("x msys64/a.exe: Can't create 'a.exe': Invalid argument"),
    { dataFolder, platform: 'win32', free: nearlyFull }), null);
  assert.equal(tools.hintedError(new Error('Access is denied.'), { dataFolder, platform: 'win32', free: nearlyFull }), null);
});

test('free space is read from the nearest folder that exists, and is unknown when it cannot be read', t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-free-space-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const read = [];
  const statfs = folder => { read.push(folder); return { bavail: 3, bsize: 4096 }; };
  assert.equal(tools.freeSpace(path.join(dir, 'not', 'made', 'yet'), { statfs }), 3 * 4096);
  assert.deepEqual(read, [path.resolve(dir)]);
  assert.equal(tools.freeSpace(dir, { statfs: () => { throw new Error('ENOSYS'); } }), null);
  assert.equal(tools.freeSpace(dir, { statfs: null }), null);
  assert.equal(tools.freeSpace('', { statfs }), null);
  if (typeof fs.statfsSync === 'function') assert.ok(tools.freeSpace(dir) > 0);
  // What the build tools take: about eight times the archive, or 4 GiB when its size isn't known.
  assert.ok(tools.toolsSpaceNeeded('win32') > 3 * 1024 ** 3);
  assert.equal(tools.toolsSpaceNeeded('freebsd'), 4 * 1024 ** 3);
});

test('a build tool archive that fails to unpack is marked for the full-drive check', x64Tools, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-unpack-failed-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const source = path.join(dir, 'source');
  fs.mkdirSync(path.join(source, 'env'), { recursive: true });
  fs.writeFileSync(path.join(source, 'env', 'payload'), crypto.randomBytes(256 * 1024));
  const whole = path.join(dir, 'whole.tar.gz'), archive = path.join(dir, 'tools.tar.gz');
  await tar.c({ gzip: true, file: whole, cwd: source }, ['env']);
  fs.writeFileSync(archive, fs.readFileSync(whole).subarray(0, 64 * 1024));
  let failure;
  await assert.rejects(tools.prepare(dir, { platform: 'linux', forcePrivate: true, archiveFile: archive,
    source: { name: 'tools.tar.gz', sha256: await tools.hashFile(archive) }, run: async () => {} }), error => (failure = error, true));
  assert.equal(failure.unpackFailed, true);
  assert.equal(tools.hintedError(failure, { dataFolder: dir, platform: 'linux', free: () => 0 }).buildHint, 'disk-full');
  assert.notEqual(tools.hintedError(failure, { dataFolder: dir, platform: 'linux', free: () => 1024 ** 4 })?.buildHint, 'disk-full');
});

test('a drive without hard links is found by trying one in the staging folder, which is left empty', t => {
  const staging = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-link-probe-'));
  t.after(() => fs.rmSync(staging, { recursive: true, force: true }));
  assert.equal(tools.hardLinksWork(staging), true);
  // Windows on exFAT or FAT32: CreateHardLink fails with ERROR_INVALID_FUNCTION, which Node reports as EISDIR.
  t.mock.method(fs, 'linkSync', () => { throw Object.assign(new Error('EISDIR: illegal operation on a directory, link'), { code: 'EISDIR' }); });
  assert.equal(tools.hardLinksWork(staging), false);
  assert.deepEqual(fs.readdirSync(staging), []);
});

test('unpacking without hard links writes each one as a copy of its file', async t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-unpack-links-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  // node-tar packs hard links as files, so the archive is written a block at a time, as the tools' packer's is.
  const block = (header, body = '') => {
    const head = new tar.Header({ mode: 0o755, mtime: new Date(0), size: Buffer.byteLength(body), ...header });
    head.encode();
    const data = Buffer.alloc(Math.ceil(Buffer.byteLength(body) / 512) * 512);
    data.write(body);
    return Buffer.concat([head.block, data]);
  };
  const archive = path.join(root, 'tools.tar.gz');
  fs.writeFileSync(archive, require('node:zlib').gzipSync(Buffer.concat([
    block({ path: 'msys64/', type: 'Directory' }),
    block({ path: 'msys64/mingw64/bin/g++.exe', type: 'File' }, 'compiler'),
    block({ path: 'msys64/mingw64/bin/c++.exe', type: 'Link', linkpath: 'msys64/mingw64/bin/g++.exe' }),
    block({ path: 'other/skipped.txt', type: 'File' }, 'not kept'),
    Buffer.alloc(1024)])));
  const entries = [];
  await tar.t({ file: archive, onReadEntry: entry => entries.push([entry.path, entry.type]) });
  assert.ok(entries.some(([name, type]) => name === 'msys64/mingw64/bin/c++.exe' && type === 'Link'), 'the archive holds a hard link');
  const keep = name => name === 'msys64' || name.startsWith('msys64/');
  for (const copyLinks of [true, false]) {
    const staging = path.join(root, `staging-${copyLinks}`);
    fs.mkdirSync(staging);
    await tools.unpackScript(archive, staging, keep, () => {}, { copyLinks });
    const bin = path.join(staging, 'msys64', 'mingw64', 'bin');
    assert.equal(fs.readFileSync(path.join(bin, 'c++.exe'), 'utf8'), 'compiler');
    assert.equal(fs.statSync(path.join(bin, 'c++.exe')).nlink, copyLinks ? 1 : 2);
    assert.equal(fs.existsSync(path.join(staging, 'other')), false);
  }
});

test('the same exception from the same line of one of the build\'s scripts is a real error, at any step or none', async () => {
  // Player report c2529cb3 (Dec 10, Stable 0.7.0 portable): tools/link.py, run after Ninja (no step), read an empty unit
  // report three times, down to 2 jobs, and the launcher blamed the PC.
  const R = 'D:/Games/Computer/Orre Launcher/Colosseum-Launcher-Portable';
  const LIB = `${R}/build-tools/windows-x64-a3a916d192b1/msys64/mingw64/lib/python3.14/json`;
  const link = () => Object.assign(new Error('Build Pokémon Colosseum exited with code 1: json.decoder.JSONDecodeError: Expecting value: line 1 column 1 (char 0). See the activity log.'), {
    output: ['link: reading symbols 3.3 s', 'Traceback (most recent call last):',
      `  File "${R}/game.releases/d15748a-594f/tools/link.py", line 260, in <module>`, '    r = json.load(open(j))',
      `  File "${LIB}/__init__.py", line 298, in load`, '    return loads(fp.read(),',
      `  File "${LIB}/decoder.py", line 363, in raw_decode`, '    raise JSONDecodeError("Expecting value", s, err.value) from None',
      'json.decoder.JSONDecodeError: Expecting value: line 1 column 1 (char 0)'] });
  assert.equal(tools.toolException(link()),
    `${R}/game.releases/d15748a-594f/tools/link.py:260: json.decoder.JSONDecodeError: Expecting value: line 1 column 1 (char 0)`);
  assert.equal(tools.sameToolException(link(), link()), true);

  // Several broken units: with fewer jobs Ninja reaches another first, but the script fails at the same line the same way.
  const befix = (step, why = "KeyError: 'funcaddr'") => Object.assign(new Error('Build exited with code 1'), {
    output: [`FAILED: [code=1] build/obj/game/${step}.be.ll`, 'Traceback (most recent call last):',
      '  File "E:/Colosseum Game/tools/befix.py", line 640, in <module>', why, 'ninja: build stopped: subcommand failed.'] });
  assert.equal(tools.sameToolException(befix('a'), befix('b')), true);
  assert.equal(tools.sameToolException(befix('a'), befix('b', "KeyError: 'extern'")), false);
  // Errors inside Python's own library only, or a crash, or no traceback, say nothing about the build's scripts.
  const stdlibOnly = Object.assign(new Error('x'), { output: ['Traceback (most recent call last):',
    `  File "${LIB}/re/_parser.py", line 190, in getwidth`, "TypeError: '>' not supported between instances of 'NoneType' and 'int'"] });
  assert.equal(tools.toolException(stdlibOnly), null);
  assert.equal(tools.toolException({ message: 'x', output: ["host/gx_fifo.cpp:12:3: error: expected ';' before '}' token"] }), null);
  const crashed = Object.assign(befix('a'), { output: [...befix('a').output, 'FAILED: [code=3221225477] build/obj/game/c.be.ll'] });
  assert.equal(tools.sameToolException(befix('a'), crashed), false);

  // buildSteadily: one try with fewer jobs, then the error as it is (so the build runs again without the compiler cache).
  const tried = [], state = { jobs: 10 };
  const error = await tools.buildSteadily(async jobs => { tried.push(jobs); throw link(); }, state).catch(caught => caught);
  assert.deepEqual(tried, [10, 3]);
  assert.equal(error.buildHint, undefined);
  assert.match(error.message, /JSONDecodeError/);
  tried.length = 0;
  const steps = await tools.buildSteadily(async jobs => { tried.push(jobs); throw befix(`unit${jobs}`); }, { jobs: 21 }).catch(caught => caught);
  assert.deepEqual(tried, [21, 6]);
  assert.equal(steps.buildHint, undefined);
});

// Player report 8241827d (Dec 11): GCC crashed at the same places in each of three tries. `sites` are "<file>:<line>:<col>".
const gccCrash = (sites, folder = '~/AppData/Roaming/colosseum-launcher/game.releases/64845ae-594f') => {
  const output = sites.flatMap(site => [`${folder}/${site.split(':')[0]}: In function 'x':`,
    `${folder}/${site}: internal compiler error: Segmentation fault`, '   10 |     int effect = 0;', '      |     ^~~',
    'Please submit a full bug report, with preprocessed source (by using -freport-bug).']);
  return Object.assign(new Error(`Build Pokémon Colosseum exited with code 1: ${folder}/${sites.at(-1)}: internal compiler error: Segmentation fault. See the activity log.`), { output });
};
const DAMAGED = [
  ['ext/stb/stb_truetype.h:1162:4', 'host/battlespeed.c:152:5', 'host/card.c:477:5', 'host/formids.c:66:9', 'host/gameplay.c:76:17', 'host/coop.c:137:13',
    'host/cheathooks.c:177:5', 'host/gen4.c:534:1', 'host/gba_virtual.c:106:12', 'host/hdmodels.c:270:9', 'host/audio.c:69:5', 'host/crash.c:253:13'],
  ['ext/stb/stb_truetype.h:1162:4', 'host/battlespeed.c:152:5', 'host/formids.c:66:9', 'host/gameplay.c:76:17', 'host/coop.c:137:13', 'host/cheathooks.c:177:5',
    'host/card.c:477:5', 'host/gen4.c:534:1', 'host/gba_virtual.c:106:12', 'host/audio.c:69:5', 'host/crash.c:253:13']];
// Player report a2e47f62: other places in GCC's own headers each time, as on a PC that isn't stable.
const UNSTABLE = [['avx10_2minmaxintrin.h:35:58', 'avx512fintrin.h:15180:29'],
  ['avx512fp16vlintrin.h:129:1', 'avx512fp16intrin.h:5524:1', 'avx512dqintrin.h:1167:1'], ['avx512fp16vlintrin.h:2345:1']];

test('compiler crash sites distinguish repeat failures from crashes at different locations', () => {
  assert.equal(tools.compilerCrashSite('C:/x/host/card.c:477:5: internal compiler error: Segmentation fault'), 'C:/x/host/card.c:477:5');
  assert.equal(tools.compilerCrashSite("host/gx_fifo.cpp:12:3: error: expected ';' before '}' token"), null);
  const [first, second] = DAMAGED.map(sites => gccCrash(sites));
  assert.equal(tools.compilerCrashSites(first).size, 12);
  assert.equal(tools.sameCompilerCrash(first, second), true);
  // A try with fewer jobs that stopped at the first of them.
  assert.equal(tools.sameCompilerCrash(first, gccCrash(['host/card.c:477:5'])), true);
  // The places the launcher kept as the build ran, when its last lines don't have them.
  assert.equal(tools.sameCompilerCrash(Object.assign(new Error('x'), { crashSites: ['a/card.c:477:5'], output: [] }), Object.assign(new Error('x'), { crashSites: ['a/card.c:477:5'] })), true);

  const [a, b, c] = UNSTABLE.map(sites => gccCrash(sites, 'C:/x/msys64/mingw64/lib/gcc/x86_64-w64-mingw32/16.2.0/include'));
  assert.equal(tools.sameCompilerCrash(a, b), false);
  assert.equal(tools.sameCompilerCrash(b, c), false);
  // One place in common of many is chance.
  assert.equal(tools.sameCompilerCrash(gccCrash(['a.h:1:1', 'b.h:2:2', 'c.h:3:3']), gccCrash(['a.h:1:1', 'd.h:2:2', 'e.h:3:3'])), false);
  assert.equal(tools.sameCompilerCrash(undefined, first), false);
  const plain = Object.assign(new Error('x'), { output: ['FAILED: [code=1] a.o'] });
  assert.equal(tools.sameCompilerCrash(plain, plain), false);

  const again = tools.compilerCrashError(first, { repaired: true, folder: 'C:\\x\\build-tools' });
  assert.equal(again.buildHint, 'damaged-compiler');
  assert.match(again.message, /^The compiler crashes at the same places \(stb_truetype\.h:1162, battlespeed\.c:152 and 10 more\) even after the launcher set it up again/);
  assert.match(again.message, /Antivirus .+ allow C:\\x\\build-tools in your antivirus.+MemTest86.+BIOS\.$/);
  assert.match(tools.compilerCrashError(first, { failed: 'Download timed out.' }).message, /most likely damaged, and the launcher could not set the build tools up again: Download timed out\.$/);
  assert.match(tools.compilerCrashError(first, { own: true }).message, /COLO_MSYS2_ROOT/);
  assert.equal(tools.hintedError(again, { dataFolder: 'C:\\x', platform: 'win32' }), null);
});

test('buildSteadily repairs repeat compiler crashes once and retries other crashes with a single job', async () => {
  const run = async (outcomes, options = {}, state = { jobs: 21 }) => {
    const tried = [], said = [], repairs = [];
    const compile = async jobs => { tried.push(jobs); const next = outcomes.shift(); if (next instanceof Error) throw next; return next; };
    const result = await tools.buildSteadily(compile, state, { log: line => said.push(line),
      repairTools: async error => { repairs.push(error); }, ...options }).catch(error => ({ error }));
    return { result, error: result.error, tried, said, repairs, state };
  };
  const damaged = index => gccCrash(DAMAGED[index]);

  // Twice at the same places: repaired, then built again with all its jobs.
  let r = await run([damaged(0), damaged(1), 'built']);
  assert.equal(r.result, 'built');
  assert.deepEqual(r.tried, [21, 6, 21]);
  assert.equal(r.repairs.length, 1);
  assert.match(r.said[1], /^The compiler crashed at the same places again \(stb_truetype\.h:1162, battlespeed\.c:152 and 9 more\)\..+Setting the build tools up again…$/);
  assert.equal(tools.builtUnsteadily(r.state), false);

  // Still the same after that: no more tries, and no second download, as in the try without the compiler cache.
  r = await run([damaged(0), damaged(1), damaged(0)], { folder: '/tools' });
  assert.deepEqual(r.tried, [21, 6, 21]);
  assert.equal(r.repairs.length, 1);
  assert.equal(r.error.buildHint, 'damaged-compiler');
  assert.match(r.error.message, /even after the launcher set it up again.+allow \/tools in your antivirus/);

  // The repair couldn't be done: what it says is the error.
  r = await run([damaged(0), damaged(1)], { repairTools: async () => { throw Object.assign(new Error('no connection'), { buildHint: 'damaged-compiler' }); } });
  assert.equal(r.error.message, 'no connection');

  // The player's long path used to cut the message short at "Segmenta". No Ninja steps were reported.
  const folder = 'C:/Users/Player with a long name/AppData/Roaming/colosseum-launcher/build-tools/windows-x64-a3a916d192b1/msys64/mingw64/lib/gcc/x86_64-w64-mingw32/16.2.0/include';
  const crashes = [...UNSTABLE, ['avxintrin.h:1153:1']].map(sites => gccCrash(sites, folder));
  r = await run(crashes.slice());
  assert.deepEqual(r.tried, [21, 6, 2, 1]);
  assert.equal(r.repairs.length, 0);
  assert.equal(r.error.buildHint, 'repeated-build-failure');
  assert.match(r.error.message, /4 tries, even with one job at a time\. Last error: avxintrin.h:1153:1: internal compiler error: Segmentation fault\./);
  assert.doesNotMatch(r.error.message, /different step|BIOS|unstable|AppData/);
  assert.deepEqual(r.error.output, crashes.at(-1).output);

  const gcc = { output: ['C:\\build tools\\gcc\\avx.h:5:1: internal compiler error: in c_addr_space_name, at c-family/c-common.cc:657'] };
  assert.match(tools.repeatedBuildError([crashes[0], gcc], 1).message, /avx.h:5:1: internal compiler error: in c_addr_space_name, at c-family\/c-common.cc:657/);

  // Repaired, then different crashes.
  r = await run([damaged(0), damaged(1), ...crashes]);
  assert.deepEqual(r.tried, [21, 6, 21, 6, 2, 1]);
  assert.equal(r.error.buildHint, 'repeated-build-failure');

  // Even a two-job build can detect a repeated compiler crash without needing a cache fallback.
  r = await run([damaged(0), damaged(0), 'built'], {}, { jobs: 2 });
  assert.deepEqual(r.tried, [2, 1, 2]);
  assert.equal(r.result, 'built');
  assert.equal(r.repairs.length, 1);
  // With an explicit one-job limit, the cache fallback still recognizes the first crash.
  const state = { jobs: 1 };
  r = await run([damaged(0)], {}, state);
  assert.equal(r.error.buildHint, undefined);
  r = await run([damaged(0), 'built'], {}, state);
  assert.equal(r.repairs.length, 1);
  assert.deepEqual(r.tried, [1, 1]);

  const early = Object.assign(new Error('exit 1'), { crashSites: ['a.h:1:1'], output: ['later output'] });
  r = await run([early, 'built'], {}, { jobs: 2 });
  assert.deepEqual(r.tried, [2, 1]);
  assert.equal(r.result, 'built');
});

test('setting Windows tools up again names the programs that had changed on the disk', x64Tools, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-damaged-tools-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const installed = path.join(dir, 'installed'), fresh = path.join(dir, 'fresh');
  const gcc = path.join('msys64', 'mingw64', 'lib', 'gcc', 'x86_64-w64-mingw32', '16.2.0'), bin = path.join('msys64', 'mingw64', 'bin');
  for (const root of [installed, fresh]) for (const [folder, name] of [[gcc, 'cc1.exe'], [gcc, 'cc1plus.exe'], [bin, 'libgmp-10.dll'], [bin, 'ld.exe'], [bin, 'activate']]) {
    fs.mkdirSync(path.join(root, folder), { recursive: true });
    fs.writeFileSync(path.join(root, folder, name), `good ${name}`);
  }
  // a DLL the launcher placed beside the compiler (windows-dlls.js) isn't damage
  fs.writeFileSync(path.join(installed, gcc, 'libgmp-10.dll'), 'good libgmp-10.dll');
  assert.deepEqual(await tools.changedPrograms(installed, fresh, 'win32'), []);
  fs.writeFileSync(path.join(installed, gcc, 'cc1.exe'), 'bad! cc1.exe');       // the same size
  fs.writeFileSync(path.join(installed, bin, 'activate'), 'changed, but no program');
  fs.rmSync(path.join(installed, bin, 'ld.exe'));
  assert.deepEqual(await tools.changedPrograms(installed, fresh, 'win32'), [path.join(bin, 'ld.exe'), path.join(gcc, 'cc1.exe')]);
  assert.equal(await tools.changedPrograms(installed, fresh, 'linux'), null);

  // prepare: compared before the fresh tools take the installed ones' place.
  const root = installedTools(dir, 'linux'), source = path.join(dir, 'source'), archive = path.join(dir, 'tools.tar.gz');
  fs.mkdirSync(path.join(source, 'env'), { recursive: true });
  await tar.c({ gzip: true, file: archive, cwd: source }, ['env']);
  const compared = [];
  await assert.rejects(tools.prepare(dir, { platform: 'linux', forcePrivate: true, archiveFile: archive,
    source: { name: 'tools.tar.gz', sha256: await tools.hashFile(archive) }, compared: files => compared.push(files), run: async () => { throw new Error('stop here'); } }), /stop here/);
  assert.deepEqual(compared, [null]);
  assert.equal(fs.existsSync(path.join(root, 'env', 'bin', 'git')), true);
});

test('system tar is chosen on Windows, macOS, and Linux, with system-appropriate error advice', posixOnly, async t => {
  assert.equal(tools.nativeTarPath('darwin'), '/usr/bin/tar');
  assert.equal(tools.nativeTarPath('win32', { SystemRoot: 'C:\\Windows' }), path.join('C:\\Windows', 'System32', 'tar.exe'));
  if (process.platform === 'linux') assert.ok(['/usr/bin/tar', '/bin/tar'].includes(tools.nativeTarPath('linux')));

  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-posix-tar-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const fake = path.join(dir, 'tar');
  fs.writeFileSync(fake, '#!/bin/sh\necho "tar: env/bin/git: Permission denied" >&2\nexit 2\n', { mode: 0o755 });
  await assert.rejects(tools.unpackNative(fake, [], () => {}, { folder: '/opt/orre/build-tools', platform: 'darwin' }),
    error => /The system blocked writing to \/opt\/orre\/build-tools: check that it is writable/.test(error.message) &&
      !/Windows|Antivirus|C:\\Games/.test(error.message));
});

// Player reports 4ff172cb and a7e50d06 (Dec 13): the end of what Install HD textures printed.
const IDNA_TRACEBACK = [
  'Traceback (most recent call last):',
  '  File "C:\\Users\\x\\AppData\\Local\\Programs\\Colosseum Launcher\\resources\\scripts\\install-textures.py", line 37, in download',
  '    with urllib.request.urlopen(request, timeout=60) as response:',
  '  File "C:/Users/x/AppData/Roaming/colosseum-launcher/build-tools/windows-x64-a3a916d192b1/msys64/mingw64/lib/python3.14/socket.py", line 989, in getaddrinfo',
  '    for res in _socket.getaddrinfo(host, port, family, type, proto, flags):',
  '               ~~~~~~~~~~~~~~~~~~~^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^',
  'LookupError: unknown encoding: idna'];

test('a Python script stopped by its own library missing a part is told from the script\'s own errors', () => {
  assert.equal(tools.brokenPython({ output: IDNA_TRACEBACK }), 'LookupError: unknown encoding: idna');
  const fromLibrary = ['Traceback (most recent call last):',
    '  File "C:/tools/msys64/mingw64/lib/python3.14/encodings/idna.py", line 3, in <module>',
    "ModuleNotFoundError: No module named 'unicodedata'"];
  assert.equal(tools.brokenPython({ output: fromLibrary }), "ModuleNotFoundError: No module named 'unicodedata'");
  assert.equal(tools.brokenPython({ output: ['Traceback (most recent call last):',
    '  File "C:/launcher/resources/scripts/3ds2pkx/make_models.py", line 9, in <module>',
    "ModuleNotFoundError: No module named 'gfmodel'"] }), '');
  assert.equal(tools.brokenPython({ output: ['Traceback (most recent call last):',
    '  File "C:/launcher/resources/scripts/install-textures.py", line 50, in download',
    'ConnectionResetError: [WinError 10054] An existing connection was forcibly closed by the remote host'] }), '');
  assert.equal(tools.brokenPython({ message: 'x' }), '');

  const hinted = tools.hintedError({ message: 'Install HD textures exited with code 1: LookupError: unknown encoding: idna.', output: IDNA_TRACEBACK },
    { dataFolder: 'C:\\Users\\x\\AppData\\Roaming\\colosseum-launcher', platform: 'win32' });
  assert.equal(hinted.buildHint, 'damaged-python');
  assert.match(hinted.message, /^The build tools' Python is missing part of its own library \(LookupError: unknown encoding: idna\)\. Antivirus/);
  assert.match(hinted.message, /Protection history/);
  assert.match(hinted.message, /colosseum-launcher.build-tools/);
  assert.equal(tools.hintedError({ message: 'x', output: ['ValueError: bad'] }, { dataFolder: '/data', platform: 'win32' }), null);
});

test('the damaged-Python error says what to do after a repair, a failed one, and in a player\'s own MSYS2', () => {
  const said = "ModuleNotFoundError: No module named 'unicodedata'";
  const folder = 'C:\\data\\build-tools';
  assert.match(tools.damagedPythonError(said, { repaired: true, folder, platform: 'win32' }).message,
    /still missing part of its own library \(ModuleNotFoundError: No module named 'unicodedata'\) after the launcher set the build tools up again.+allow C:\\data\\build-tools in it/);
  assert.match(tools.damagedPythonError(said, { failed: 'build tool download timed out.', folder, platform: 'win32' }).message,
    /could not set the build tools up again: build tool download timed out\.$/);
  assert.match(tools.damagedPythonError(said, { own: true }).message, /COLO_MSYS2_ROOT.+pacman -S mingw-w64-x86_64-python/);
  assert.equal(tools.damagedPythonError(said).buildHint, 'damaged-python');
});

const python = ['python3', 'python'].find(name => spawnSync(name, ['--version']).status === 0);
const noPython = { skip: !python && 'needs Python' };

test('a Python without unicodedata fails every download with "unknown encoding: idna", and the check names the module', noPython, async () => {
  // as the reports' Python did: no network is reached, the host name's encoding fails first
  const blocked = "import sys\nsys.modules['unicodedata'] = None\n";
  const run = spawnSync(python, ['-I', '-X', 'utf8', '-c', `${blocked}import urllib.request\nurllib.request.urlopen('http://orre.invalid:9/', timeout=5)\n`],
    { encoding: 'utf8' });
  assert.notEqual(run.status, 0);
  assert.equal(tools.brokenPython({ output: run.stderr.split(/\r?\n/) }), 'LookupError: unknown encoding: idna');

  assert.equal(await tools.toolPythonProblem(python), '');
  assert.match(await tools.toolPythonProblem(python, process.env, { code: blocked + tools.PYTHON_CHECK }), /^ModuleNotFoundError: .*\bunicodedata\b/);
  assert.match(await tools.toolPythonProblem(python, process.env, { code: "import sys\nsys.modules['stringprep'] = None\n" + tools.PYTHON_CHECK }),
    /^ModuleNotFoundError: .*\bstringprep\b/);
  // one that doesn't start, or fails without a traceback, isn't called damaged: running the script says why
  assert.equal(await tools.toolPythonProblem(path.join(os.tmpdir(), 'no-such-python-here')), '');
  assert.equal(await tools.toolPythonProblem(python, process.env, { code: 'raise SystemExit(3)' }), '');
});

test('setting Windows tools up again names the Python modules that had gone from the disk', x64Tools, async t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-damaged-python-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const installed = path.join(dir, 'installed'), fresh = path.join(dir, 'fresh');
  const lib = path.join('msys64', 'mingw64', 'lib', 'python3.14');
  const files = [[lib, 'stringprep.py'], [path.join(lib, 'encodings'), 'idna.py'], [path.join(lib, 'lib-dynload'), 'unicodedata.cp314-mingw_x86_64_msvcrt_gnu.pyd'],
    [path.join(lib, 'lib-dynload'), '_ssl.cp314-mingw_x86_64_msvcrt_gnu.pyd'], [path.join(lib, '__pycache__'), 'socket.cpython-314.pyc']];
  for (const root of [installed, fresh]) for (const [folder, name] of files) {
    fs.mkdirSync(path.join(root, folder), { recursive: true });
    fs.writeFileSync(path.join(root, folder, name), `good ${name}`);
  }
  assert.deepEqual(await tools.changedPrograms(installed, fresh, 'win32'), []);
  fs.rmSync(path.join(installed, lib, 'lib-dynload', 'unicodedata.cp314-mingw_x86_64_msvcrt_gnu.pyd'));
  fs.writeFileSync(path.join(installed, lib, 'encodings', 'idna.py'), '');
  fs.writeFileSync(path.join(installed, lib, '__pycache__', 'socket.cpython-314.pyc'), 'remade by Python');
  assert.deepEqual(await tools.changedPrograms(installed, fresh, 'win32'),
    [path.join(lib, 'encodings', 'idna.py'), path.join(lib, 'lib-dynload', 'unicodedata.cp314-mingw_x86_64_msvcrt_gnu.pyd')]);
});
