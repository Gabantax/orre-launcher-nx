'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { configureApp } = require('../src/launcher-paths');
const { feedFor } = require('../src/update-channel');
const portable = require('../src/portable');
const saves = require('../src/saves');
const pkg = require('../package.json');

function home(t) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'orre upgrade-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  return dir;
}

test('Stable and Beta share the new downloads and keep the installed application identity', () => {
  assert.equal(pkg.productName, 'Orre Launcher');
  assert.equal(pkg.name, 'colosseum-launcher');
  assert.equal(pkg.build.appId, 'dev.chasem.colosseumlauncher');
  assert.equal(pkg.desktopName, 'colosseum-launcher.desktop');
  for (const target of ['nsis', 'portable', 'mac', 'linux']) assert.match(pkg.build[target].artifactName, /^Orre-Launcher[.-]/);
  assert.deepEqual(feedFor('stable'), { provider: 'github', owner: 'chasem-dev', repo: 'orre-launcher' });
  assert.deepEqual(feedFor('beta'), { provider: 'generic', url: 'https://github.com/chasem-dev/orre-launcher/releases/download/beta' });
});

test('fresh, established Orre and explicitly selected profiles stay separate', t => {
  const appData = home(t);
  const userData = path.join(appData, pkg.productName);
  const paths = { appData, userData };
  const app = { getPath: key => paths[key], setPath: (key, value) => { paths[key] = value; },
    commandLine: { hasSwitch: () => false } };
  configureApp(app);
  assert.equal(paths.userData, userData);
  for (const name of [pkg.productName, 'colosseum-launcher']) {
    fs.mkdirSync(path.join(appData, name), { recursive: true });
    fs.writeFileSync(path.join(appData, name, 'preferences.json'), '{}');
  }
  configureApp(app);
  assert.equal(paths.userData, userData);
  paths.userData = path.join(appData, 'custom');
  configureApp(app);
  assert.equal(paths.userData, path.join(appData, 'custom'));
});

test('existing backups stay available under the original name', t => {
  const dir = home(t);
  t.mock.method(os, 'homedir', () => dir);
  assert.equal(saves.backupRoot({}, 'linux'), path.join(dir, 'Orre Launcher Backups'));
  const previous = path.join(dir, 'Colosseum Launcher Backups');
  fs.mkdirSync(previous);
  assert.equal(saves.backupRoot({}, 'linux'), previous);
});

test('replacing the portable executable reuses its settings, both cards, tools and backups', t => {
  const dir = home(t), env = { PORTABLE_EXECUTABLE_DIR: dir };
  const old = path.join(dir, 'Colosseum-Launcher-Portable');
  fs.mkdirSync(old);
  fs.writeFileSync(path.join(old, 'preferences.json'), '{}');
  fs.mkdirSync(path.join(dir, 'Orre-Launcher-Portable'));
  const root = portable.root(env, 'win32');
  assert.equal(root, old);
  const paths = { appData: dir, userData: path.join(dir, pkg.productName) };
  configureApp({ getPath: key => paths[key], setPath: (key, value) => { paths[key] = value; } }, root);
  assert.equal(paths.userData, old);
  assert.equal(paths.sessionData, path.join(old, 'Electron'));
  assert.equal(saves.saveDirectory(env, 'win32'), path.join(old, 'saves', 'colo-port', 'card-a'));
  assert.equal(saves.saveDirectory(env, 'win32', 'xd'), path.join(old, 'saves', 'colo-port', 'xd', 'card-a'));
  assert.equal(saves.backupRoot(env, 'win32'), path.join(old, 'Save Backups'));
  const tool = path.join(old, 'tools');
  fs.mkdirSync(tool);
  for (const name of ['Colosseum-Launcher-Portable', 'Orre-Launcher-Portable'])
    assert.equal(portable.relocated(`Z:\\Games\\${name}\\tools`, root), tool);
});
