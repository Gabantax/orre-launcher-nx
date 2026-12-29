'use strict';
// The window: what to make, the player's files, and what is happening while jobs.js makes it.
const { app, BrowserWindow, Menu, dialog, ipcMain, powerSaveBlocker, shell } = require('electron');
const fs = require('node:fs');
const path = require('node:path');
const jobs = require('./jobs');
const checks = require('./checks');
const texts = require('./texts');

let win = null, running = null;
const t = (key, vars) => texts.text(key, vars);
const settingsFile = () => path.join(app.getPath('userData'), 'settings.json');
function settings() {
  let saved = {};
  try { saved = JSON.parse(fs.readFileSync(settingsFile(), 'utf8')) || {}; } catch { /* the first start */ }
  return { colosseum: true, xd: true, models: true, own3ds: false, pbr: false, extras: true, iso: '', xdiso: '', rom: '', wii: '', out: path.join(app.getPath('home'), 'Orre-SD'), ...saved };
}

// The choices as the window sends them, nothing else
const clean = o => ({ colosseum: Boolean(o?.colosseum), xd: Boolean(o?.xd), models: Boolean(o?.models), own3ds: Boolean(o?.own3ds), pbr: Boolean(o?.pbr), extras: Boolean(o?.extras),
  iso: String(o?.iso || '').trim(), xdiso: String(o?.xdiso || '').trim(), rom: String(o?.rom || '').trim(), wii: String(o?.wii || '').trim(), out: String(o?.out || '').trim() });

// What the window shows beside each choice, and whether the run can start
function look(options) {
  const seen = { iso: null, xdiso: null, rom: null, wii: null, out: null, parts: {}, need: 0, free: null, ready: false };
  if (options.iso) seen.iso = checks.colosseumDisc(options.iso);
  if (options.xdiso) seen.xdiso = checks.xdDisc(options.xdiso);
  if (options.rom) seen.rom = checks.pokemonRom(options.rom, jobs.usumRom());
  if (options.wii) seen.wii = checks.wiiDisc(options.wii, jobs.pbrDisc());
  if (!options.out) seen.out = { problem: 'outMissing' };
  else if (!path.isAbsolute(options.out)) seen.out = { problem: 'outWrong' };
  else {
    const { parts, need } = jobs.plan(options);
    for (const { what, made } of parts) seen.parts[what] = made;
    seen.need = need;
    seen.free = checks.freeSpace(options.out);
    if (seen.free !== null && seen.free < need) seen.out = { problem: 'outFull' };
  }
  seen.chosen = options.colosseum || options.xd || options.models || options.own3ds || options.pbr || options.extras;
  // (a file that is given must be right; the 3DS game may be missing for the extras, XD always)
  const right = (one, needed) => one ? !one.problem : !needed;
  const files = !(options.models || options.own3ds || options.pbr || options.extras)
    || (right(seen.iso, true) && right(seen.xdiso, false) && right(seen.rom, options.models || options.own3ds) && right(seen.wii, options.pbr));
  seen.ready = Boolean(seen.chosen && files && !seen.out?.problem);
  return seen;
}

const send = event => { if (win && !win.isDestroyed()) win.webContents.send('event', event); };

async function start(options) {
  if (running) return;
  running = new AbortController();
  const awake = powerSaveBlocker.start('prevent-app-suspension');   // (an hour's work isn't cut by the PC going to sleep)
  // The log file: what a report needs. Beside the results, begun anew each run.
  let file = null;
  try {
    fs.mkdirSync(options.out, { recursive: true });
    fs.accessSync(options.out, fs.constants.W_OK);
    file = fs.createWriteStream(path.join(options.out, 'sd-maker.log'));
    file.on('error', () => { file = null; });
    file.write(`${app.getName()} ${app.getVersion()}, ${process.platform} ${process.arch}, ${new Date().toISOString()}\n`);
    send({ type: 'begin', steps: jobs.plan(options).steps });
    const { warnings } = await jobs.run(options, event => { if (event.type === 'log') file?.write(event.text + '\n'); send(event); }, running.signal);
    send({ type: 'end', state: 'done', warnings, folder: path.join(options.out, 'switch') });
  } catch (error) {
    file?.write(`${error.stopped ? 'stopped' : error.stack || error.message}\n`);
    const full = error.code === 'ENOSPC' || /No space left|disk full|not enough space|Errno 28/i.test(error.message);
    send({ type: 'end', state: error.stopped ? 'stopped' : 'failed', step: error.step, full, message: error.message });
  } finally {
    file?.end();
    powerSaveBlocker.stop(awake);
    running = null;
    win?.setProgressBar(-1);
  }
}

function open() {
  win = new BrowserWindow({ width: 980, height: 900, minWidth: 720, minHeight: 560, backgroundColor: '#12151c', title: app.getName(),
    webPreferences: { preload: path.join(__dirname, 'preload.js'), contextIsolation: true, sandbox: true, nodeIntegration: false } });
  win.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  win.webContents.on('will-navigate', event => event.preventDefault());
  win.on('close', event => {
    if (!running) return;
    const answer = dialog.showMessageBoxSync(win, { type: 'question', buttons: [t('keepGoing'), t('stopAndQuit')], defaultId: 0, cancelId: 0, message: t('quitWhile'), detail: t('goesOnLater') });
    if (answer === 0) return event.preventDefault();
    running?.abort();
  });
  win.on('closed', () => { win = null; });
  win.loadFile('index.html');
}

ipcMain.handle('first', () => ({ settings: settings(), version: app.getVersion(), downloads: { colosseum: jobs.download('colosseum'), xd: jobs.download('xd') } }));
ipcMain.handle('look', (_event, options) => look(clean(options)));
ipcMain.handle('pick', async (_event, kind, now) => {
  const disc = [{ name: 'GameCube', extensions: ['iso', 'gcm'] }];
  const filters = { iso: disc, xdiso: disc, rom: [{ name: 'Nintendo 3DS', extensions: ['3ds', 'cci'] }], wii: [{ name: 'Wii', extensions: ['iso', 'rvz', 'wbfs', 'wia', 'ciso', 'gcz'] }] }[kind];
  const at = typeof now === 'string' && path.isAbsolute(now) ? now : undefined;
  const { canceled, filePaths } = await dialog.showOpenDialog(win, kind === 'out' ? { title: t('outTitle'), defaultPath: at, properties: ['openDirectory', 'createDirectory'] }
    : { title: t(`${kind}Title`), defaultPath: at, properties: ['openFile'], filters: [...filters, { name: t('allFiles'), extensions: ['*'] }] });
  return canceled ? null : filePaths[0];
});
ipcMain.handle('start', (_event, options) => {
  options = clean(options);
  try { fs.mkdirSync(app.getPath('userData'), { recursive: true }); fs.writeFileSync(settingsFile(), JSON.stringify(options, null, 2)); } catch { /* asked again next time */ }
  if (running || !look(options).ready) return false;
  start(options);
  return true;
});
ipcMain.handle('stop', () => running?.abort());
ipcMain.handle('progress', (_event, share) => win?.setProgressBar(typeof share === 'number' ? share : 2));   // (over 1: busy, no end known)
ipcMain.handle('open', (_event, out) => { const at = path.join(clean({ out }).out, 'switch'); if (path.isAbsolute(at) && fs.existsSync(at)) return shell.openPath(at); });

if (!app.requestSingleInstanceLock()) app.quit();
else {
  app.on('second-instance', () => { if (win) { if (win.isMinimized()) win.restore(); win.focus(); } });
  app.whenReady().then(() => {
    // (a Mac's copy, paste and quit keys come from its menu)
    Menu.setApplicationMenu(process.platform === 'darwin' ? Menu.buildFromTemplate([{ role: 'appMenu' }, { role: 'editMenu' }, { role: 'windowMenu' }]) : null);
    open();
  });
  app.on('window-all-closed', () => app.quit());
}
