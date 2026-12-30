'use strict';

const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const games = require('./games');

// The AppImage survives updates. Its mount, the cached Electron executable and
// the game's build folder can all disappear, so keep the icon outside them too.
function shortcut(id, appImage, { XDG_DATA_HOME, HOME } = process.env) {
  if (!games.ids().includes(id) || !appImage || !path.isAbsolute(appImage)) return null;
  const data = XDG_DATA_HOME && path.isAbsolute(XDG_DATA_HOME) ? XDG_DATA_HOME : path.join(HOME || os.homedir(), '.local', 'share');
  const key = `dev.chasem.OrreLauncher.${id}`;
  const file = path.join(data, 'applications', `${key}.desktop`);
  const icon = path.join(data, 'icons', 'hicolor', '256x256', 'apps', `${key}.png`);
  // Exec has two escaping passes: the desktop file's string syntax, then
  // double-quoted arguments. A literal percent must also survive field expansion.
  const exe = appImage.replace(/["$\x60\\]/g, '\\$&').replaceAll('\\', '\\\\').replaceAll('%', '%%');
  // Some menu readers try the first executable before expanding %% to %.
  // env passes the expanded path through without using a shell.
  const entry = [
    '[Desktop Entry]', 'Type=Application', `Name=${games.get(id).name}`,
    'Comment=Play with Orre Launcher', `Exec=/usr/bin/env -- "${exe}" --play=${id}`,
    `Icon=${key}`, 'Terminal=false', 'Categories=Game;', `X-Orre-Launcher-Game=${id}`, ''
  ].join('\n');
  return { id, appImage, file, icon, entry };
}

function status(item) {
  if (!item) return null;
  try {
    const text = fs.readFileSync(item.file, 'utf8');
    if (text === item.entry && fs.existsSync(item.icon)) return 'remove';
    return 'update';
  } catch (error) {
    if (error.code === 'ENOENT') return 'add';
    return 'update'; // report a filesystem error on click, never block startup
  }
}

function write(file, contents) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const temporary = `${file}.${process.pid}.tmp`;
  const fd = fs.openSync(temporary, 'wx', 0o644);
  try {
    fs.writeFileSync(fd, contents);
    fs.renameSync(temporary, file);
  } finally {
    fs.closeSync(fd);
    fs.rmSync(temporary, { force: true });
  }
}

function change(item, action) {
  if (!item || action !== status(item)) throw new Error('The app menu shortcut changed. Open the Play menu and try again.');
  const { id, file, icon, appImage, entry } = item;
  if (action === 'remove') {
    fs.unlinkSync(file);
    fs.rmSync(icon, { force: true });
    return;
  }
  if (/[=\x00-\x1f]/.test(appImage))
    throw new Error('Move the AppImage to a path without equals signs or control characters, then try again.');
  if (action === 'update' && !fs.readFileSync(file, 'utf8').split('\n').includes(`X-Orre-Launcher-Game=${id}`))
    throw new Error(`Another shortcut already uses ${file}. Rename it before adding this game.`);
  write(icon, fs.readFileSync(path.join(__dirname, 'assets', 'brand-mark.png')));
  write(file, entry);
}

module.exports = { shortcut, status, change };
