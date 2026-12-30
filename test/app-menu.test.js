'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const menu = require('../src/app-menu');
const games = require('../src/games');

function home(t) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'orre app menu-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  return dir;
}

test('the app menu needs a known game and a persistent AppImage path', () => {
  assert.equal(menu.shortcut('xd', undefined), null);
  assert.equal(menu.shortcut('xd', 'relative.AppImage'), null);
  assert.equal(menu.shortcut('../unexpected', path.resolve('Orre.AppImage')), null);
  assert.equal(menu.status(null), null);
  assert.throws(() => menu.change(null, 'add'));
});

test('KDE gets separate per-user Games entries with the launcher icon and explicit play options', t => {
  const root = home(t), data = path.join(root, 'My Data');
  const exe = path.join(root, 'Colosseum-Launcher.AppImage');
  for (const id of games.ids()) {
    const item = menu.shortcut(id, exe, { XDG_DATA_HOME: data, HOME: root });
    assert.equal(menu.status(item), 'add');
    menu.change(item, 'add');
    assert.equal(path.dirname(item.file), path.join(data, 'applications'));
    const lines = fs.readFileSync(item.file, 'utf8').split('\n');
    assert.equal(lines[0], '[Desktop Entry]');
    assert.ok(lines.includes('Type=Application'));
    assert.ok(lines.includes('Categories=Game;'));
    assert.ok(lines.includes(`Name=${games.get(id).name}`));
    assert.ok(lines.includes(`Icon=${path.basename(item.icon, '.png')}`));
    assert.ok(lines.some(line => line.startsWith('Exec=') && line.endsWith(` --play=${id}`)));
    assert.deepEqual(fs.readFileSync(item.icon), fs.readFileSync(path.join(__dirname, '../src/assets/brand-mark.png')));
    assert.equal(menu.status(item), 'remove');
    assert.throws(() => menu.change(item, 'add'), /changed/);
  }
  const xd = menu.shortcut('xd', exe, { XDG_DATA_HOME: data });
  menu.change(xd, 'remove');
  assert.equal(fs.existsSync(xd.file), false);
  assert.equal(fs.existsSync(xd.icon), false);
  assert.equal(menu.status(menu.shortcut('colosseum', exe, { XDG_DATA_HOME: data })), 'remove');
});

test('moving the AppImage updates one entry, and a missing icon can be repaired', t => {
  const root = home(t);
  const make = name => menu.shortcut('xd', path.join(root, name), { HOME: root, XDG_DATA_HOME: 'relative' });
  const old = make('old.AppImage'), moved = make('Orre Launcher.AppImage');
  menu.change(old, 'add');
  assert.equal(path.dirname(old.file), path.join(root, '.local', 'share', 'applications'));
  assert.equal(old.file, moved.file);
  assert.equal(menu.status(moved), 'update');
  menu.change(moved, 'update');
  assert.match(fs.readFileSync(moved.file, 'utf8'), /Orre Launcher\.AppImage" --play=xd/);
  fs.unlinkSync(moved.icon);
  assert.equal(menu.status(moved), 'update');
  menu.change(moved, 'update');
  assert.equal(menu.status(moved), 'remove');
});

test('a different desktop entry at the same path is left alone', t => {
  const root = home(t);
  const item = menu.shortcut('xd', path.join(root, 'Orre.AppImage'), { HOME: root });
  fs.mkdirSync(path.dirname(item.file), { recursive: true });
  fs.writeFileSync(item.file, 'custom entry');
  assert.throws(() => menu.change(item, 'update'), /Another shortcut/);
  assert.throws(() => menu.change(item, 'remove'));
  assert.equal(fs.readFileSync(item.file, 'utf8'), 'custom entry');
});

test('desktop Exec quotes special characters and refuses extra lines', { skip: process.platform !== 'linux' }, t => {
  const root = home(t);
  const item = menu.shortcut('xd', '/Games/Orre 100% "$ ` \\.AppImage', { HOME: root });
  assert.equal(item.entry.split('\n').find(line => line.startsWith('Exec=')),
    'Exec=/usr/bin/env -- "/Games/Orre 100%% \\\\"\\\\$ \\\\` \\\\\\\\.AppImage" --play=xd');
  for (const file of ['/Games/foo\nName=other', '/Games/a=b']) {
    const invalid = menu.shortcut('xd', file, { HOME: root });
    assert.throws(() => menu.change(invalid, 'add'), /Move the AppImage/);
    assert.equal(fs.existsSync(invalid.file), false);
  }
});
