'use strict';

const { app, BrowserWindow, ipcMain, dialog, shell, clipboard, net, screen, protocol, nativeImage } = require('electron');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawn, execFile } = require('node:child_process');
const { Worker } = require('node:worker_threads');
const port = require('./port');
const gameSettings = require('./game-settings');
const games = require('./games');
const pbrDisc = require('./pbr-disc');
const usumRom = require('./usum-rom');
const { VERSION: WALK_MOTIONS_VERSION } = require('./walk-motions');
const { keepParallel: keepWalksParallel } = require('./walk-pool');
const saves = require('./saves');
const gciSave = require('./gci-save');
const buildTools = require('./build-tools');
const compilerCache = require('./compiler-cache');
const windowsDlls = require('./windows-dlls');
const game = require('./game-version');
const keepRoms = require('./keep-roms');
const updateChannel = require('./update-channel');
const gameSource = require('./game-source');
const gcAdapter = require('./gc-adapter');
const gbaLink = require('./gba');
const bonusDisc = require('./bonus-disc');
const wishmaker = require('./wishmaker');
const gen3Save = require('./gen3-save');
const appImageUpdate = require('./appimage-update');
const bindings = require('./bindings');
const prompts = require('./prompts');
const portable = require('./portable');
const changelog = require('./changelog');
const onlineVersions = require('./online-versions');
const { cleanOutputLine, createActivityReader } = require('./progress');
const { createActivityLog, formatEntry } = require('./activity-log');
const { observeProcess, exitDescription, failureMessage, gameStopReason, vulkanDeviceLost, taskEnvironment, spawnFailed, inspectProgram, spawnDetails,
  spawnFailureMessage } = require('./process-output');
const { createSessionLog } = require('./session-log');
const displayScale = require('./display-scale');
const windowMode = require('./window-mode');
const steam = require('./steam');
const appMenu = require('./app-menu');
const crashReports = require('./crash-reports');
const heldGameCheck = require('./held-game');
const discCheck = require('./disc-check');
const logReport = require('./log-report');
const telemetry = require('./telemetry');
const online = require('./online');
const together = require('./together');
const { CoopRelay, listCoopRooms, formatCode } = require('./coop-relay');
const replays = require('./replays');
const discord = require('./discord');
const presence = require('./presence');
const parties = require('./parties');
const formats = require('./formats');
const storyParty = require('./story-party');
const { battleMember } = require('./battle-personality');
const crossplay = require('./crossplay');
const pokedexNames = require('./pokedex');
const heroLook = require('./hero-look');
const { prepareMirorIcon } = require('./miror-icon');
const importStore = require('./model-import-store');
const modelImport = require('./model-import');
const heroBake = require('./hero-bake');
const xdSave = require('./xd-save');
const heroColors = require('./hero-colors');
const heroStory = require('./hero-story');
const pokedexData = pokedexNames.create();
const pokemonCries = require('./pokemon-cries');
const pokedexCries = pokemonCries.create();
const jukeboxSongs = require('./jukebox-songs');
const jukeboxPlaylists = require('./jukebox-playlists');
const soundtrack = require('./soundtrack');
const { Disc } = require('./disc');
const fsysFile = require('./fsys');
const xdDiscModule = require('./xd-disc');
const xdPkx = xdDiscModule.colosseumPkx;
const texturePackLookup = require('./texture-pack-lookup');
const { pathToFileURL } = require('node:url');
const battleDataModule = require('./battle-data');
const battleData = battleDataModule.create();
const teamSets = require('./team-sets');
const pokemonPacks = require('./pokemon-packs');
const hdSprites = require('./hd-sprites');
const generations = require('./generations');
const modelSourcesLib = require('./model-sources');
const mechanics = require('./mechanics');
const evolutionWays = require('./evolution-ways');
const forms = require('./forms');
const hsdModel = require('./hsd-model');
const modelFile = require('./model-file');
const randomizer = require('./randomizer');
const storyEdits = require('./story-edits');
const languagePacks = require('./language-packs');
const titleLogo = require('./title-logo');
const { retrying, httpError } = require('./retry');
const savePokemon = require('./save-pokemon');
const ecards = require('./ecards');
const savePokemonEdit = require('./save-pokemon-edit');
const saveItems = require('./save-items');
const shadowtrade = require('./shadowtrade');
const { GameLink } = require('./game-link');
const { OnlineTrades, summary: tradeSummary } = require('./online-trades');
const { LocalTrades } = require('./local-trades');
const saveImport = require('./save-import');
const { Arrivals } = require('./arrivals');
const tradeConvert = require('./trade-convert');
const { arrivalLines } = require('./arrival-show');

const LAUNCHER_ICON = path.join(__dirname, 'assets', 'brand-mark.png');
const DISCORD_INVITE = 'https://discord.gg/pkVwBrSwsZ';
// The game chosen on the Play page (games.js): its checkout, disc and game source are config's own fields.
const activeGame = () => games.get(config?.game);
const gameName = () => activeGame().name;
const supports = feature => games.supports(config?.game, feature);
// What the activity shows while a game runs: "Play Pokémon Colosseum", or the game chosen.
const playLabel = () => `Play ${gameName()}`;
const isPlayLabel = label => games.ids().some(id => label === `Play ${games.get(id).name}`);
// A feature of Colosseum's asked for while another game is chosen.
function requireFeature(feature, what) {
  if (!supports(feature)) throw new Error(`${what} ${what.endsWith('s') ? 'are' : 'is'} for Pokémon Colosseum for now. Choose Colosseum on the Play page.`);
}

let window;
let applyWindowZoom = null;
let previewUiScale = null;
let config;
const saveRun = randomizer.createSaveReader();
// Each game's spoiler log is its own: a run of one game opened doesn't overwrite the other's.
const spoilerFile = () => path.join(app.getPath('userData'), config.game === games.DEFAULT ? randomizer.SPOILER_FILE : `randomizer-spoiler-${config.game}.txt`);
let active = null;
let preparingTools = false;
let operation = null;
// When the player last stopped a task (Stop), so a stopped build isn't tried again.
let stoppedAt = 0;
const wasStopped = since => stoppedAt >= since;
// The launcher's own update (setupAppUpdater): where it is, the version found and its download. `kind`: 'auto' when
// the launcher updates itself, 'portable' when it is downloaded by hand, 'none' when this install has no updates.
let appUpdate = { state: 'idle', message: '', kind: 'auto' };
let updater = null;
// Before anything reads userData: the single-instance lock is keyed on it too,
// so each portable folder runs independently of an installed launcher.
const portableRoot = portable.root();
require('./launcher-paths').configureApp(app, portableRoot);
// The Pokédex's HD sprites (pokedexList): registered before the app is ready, as Electron requires.
protocol.registerSchemesAsPrivileged([{ scheme: 'colo-texture', privileges: { standard: true, secure: true } }]);
const activityLog = createActivityLog();
const partialOutput = new Map();
const sessionLog = createSessionLog(() => app.getPath('userData'), error =>
  logOutput(`Could not save the session log: ${error.message}`, 'launcher'));
// `--play` (for a Steam shortcut's launch options) starts the game without the
// launcher's window and quits when the game closes. `--game=xd` (or `--play=xd`)
// is the game it opens on and plays; a bare `--play` plays Colosseum, as Steam
// shortcuts from before XD expect (steam.startOptions).
const startOptions = steam.startOptions(process.argv.slice(1));
const playOnStart = startOptions.play;
const ownsInstance = app.requestSingleInstanceLock();
if (!ownsInstance) app.quit();
else if (portableRoot && app.isPackaged)
  port.useLauncherScripts(portable.copyScripts(path.join(process.resourcesPath, 'scripts'), portableRoot));
app.on('second-instance', (_event, argv) => {
  showWindow();
  // A menu entry can be opened while the launcher is still on another game.
  if (process.platform !== 'linux' || !process.env.APPIMAGE) return;
  const game = games.ids().find(id => argv.includes(`--play=${id}`));
  if (game) broadcast('app-menu-play', game);
});

function showWindow() {
  if (!window || window.isDestroyed()) return;
  if (window.isMinimized()) window.restore();
  window.show();
  window.focus();
}

function broadcast(channel, data) {
  if (window && !window.isDestroyed()) window.webContents.send(channel, data);
}

// The Jukebox can be taken out of the launcher into a window of its own (the music, the song list and the Purification Chamber, to leave on another
// screen). The music plays from that window while it is open; the launcher's window says so, and closing the window ends the music.
// What was playing is handed over when the window opens (from the launcher's page) and when it closes (back to it): the window reports its song and place
// twice a second, and the place is taken on by the time that has passed since.
let jukeboxWindow = null, jukeboxReport = null, jukeboxHandoff = null;
const jukeboxWindowOpen = () => Boolean(jukeboxWindow && !jukeboxWindow.isDestroyed());
const aged = report => (report?.snapshot?.id ? { ...report.snapshot, position: report.snapshot.position + (report.snapshot.paused ? 0 : (Date.now() - report.at) / 1000) } : null);
function openJukeboxWindow(snapshot = null) {
  if (jukeboxWindowOpen()) {
    if (jukeboxWindow.isMinimized()) jukeboxWindow.restore();
    jukeboxWindow.show();
    jukeboxWindow.focus();
    return true;
  }
  jukeboxHandoff = snapshot?.id ? { snapshot, at: Date.now() } : null;
  jukeboxReport = null;
  const opened = new BrowserWindow({
    width: 1100, height: 760, minWidth: 640, minHeight: 480, backgroundColor: '#1a1420', title: 'Orre Launcher: Jukebox',
    icon: LAUNCHER_ICON,
    webPreferences: { preload: path.join(__dirname, 'preload.js'), contextIsolation: true, nodeIntegration: false, sandbox: true },
  });
  jukeboxWindow = opened;
  opened.setMenuBarVisibility(false);
  opened.loadFile(path.join(__dirname, 'index.html'), { query: { window: 'jukebox' } });
  opened.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  opened.on('closed', () => {
    if (jukeboxWindow === opened) jukeboxWindow = null;
    broadcast('jukebox-window', { open: false, handoff: aged(jukeboxReport) });
    jukeboxReport = null;
  });
  broadcast('jukebox-window', { open: true });
  return true;
}
function closeJukeboxWindow() {
  if (jukeboxWindowOpen()) jukeboxWindow.close();
  return true;
}

function activityState() {
  const task = active || operation;
  return task ? { label: task.label, detail: task.detail, percent: task.percent,
    startedAt: task.startedAt, canStop: Boolean(active?.child) } : null;
}

function log(message) {
  const lines = String(message).replace(/\r/g, '').split('\n');
  for (const line of lines) {
    if (!line) continue;
    logOutput(cleanOutputLine(line), 'launcher');
    sessionLog.write(cleanOutputLine(line), 'launcher');
  }
}

function logOutput(text, stream, previous) {
  const entry = activityLog.write(text, stream, previous);
  if (stream !== 'launcher') partialOutput.set(entry.id, entry);
  broadcast('log', entry);
  return entry;
}

function completeOutput(text, stream, entry) {
  sessionLog.write(text, stream);
  if (entry) partialOutput.delete(entry.id);
}

function flushPartialOutput() {
  for (const entry of partialOutput.values()) sessionLog.write(entry.text, entry.stream);
  partialOutput.clear();
}

// Monitoring preserves Node's normal fatal-error behavior while retaining the
// diagnostic on disk, even when the launcher cannot keep its window alive.
process.on('uncaughtExceptionMonitor', error => {
  log(`Uncaught launcher error: ${error.stack || error.message}`);
  flushPartialOutput();
});
process.on('warning', warning => log(`Launcher warning: ${warning.stack || warning.message}`));
app.on('render-process-gone', (_event, _contents, details) => {
  log(`Launcher renderer ${details.reason}: ${exitDescription('Renderer', details.exitCode, null)}`);
});
app.on('child-process-gone', (_event, details) => {
  log(`Launcher ${details.type} process ${details.reason}: ${exitDescription(details.name || details.type, details.exitCode, null)}`);
});

// A game source chosen under Settings, with the commits it resolved to.
function savedGameSource(saved, id = games.DEFAULT) {
  try {
    const override = gameSource.normalizeOverride(saved?.override, games.get(id).release);
    const resolved = saved?.resolved;
    if (!override || !/^[a-f0-9]{40}$/.test(resolved?.commit) || !/^[a-f0-9]{40}$/.test(resolved?.decomp) ||
      (resolved?.renderer && !/^[a-f0-9]{40}$/.test(resolved.renderer.commit))) return null;
    const { game: _game, ...rest } = resolved;
    return { override, resolved: { ...rest, ...(id !== games.DEFAULT && { game: id }), custom: true, override } };
  } catch (_) { return null; }
}

function currentSource() { return config.gameSource?.resolved || activeGame().release; }

async function chooseGameSource(input) {
  await ensureBuildTools();
  const override = gameSource.normalizeOverride(input, activeGame().release);
  if (!override) {
    config.gameSource = null;
    saveConfig();
    log(`Game source: this launcher release (${activeGame().release.version}). Update game to switch back.`);
    return state();
  }
  const resolved = await gameSource.resolve(override, { capture, env: toolEnv(), release: activeGame().release });
  config.gameSource = { override, resolved };
  saveConfig();
  log(`Game source: ${resolved.repository} at ${resolved.commit.slice(0, 12)}, decomp ${resolved.decompRepository || 'pinned by it'} at ${resolved.decomp.slice(0, 12)}. Update game to build it.`);
  return state();
}

// Update game follows a chosen branch to its newest commit.
async function refreshGameSource() {
  if (!config.gameSource) return;
  try {
    const resolved = await gameSource.resolve(config.gameSource.override, { capture, env: toolEnv(), release: activeGame().release });
    if (resolved.commit !== config.gameSource.resolved.commit || resolved.decomp !== config.gameSource.resolved.decomp) {
      config.gameSource = { ...config.gameSource, resolved };
      saveConfig();
      log(`Game source moved to ${resolved.version}.`);
    }
  } catch (error) { log(`Could not check the chosen game source for changes: ${error.message}`); }
}

function configFile() { return path.join(app.getPath('userData'), 'preferences.json'); }

// Each game's own checkout folder: <userData>/game for Colosseum, as before XD, and <userData>/game-xd.
function defaultRepo(id = games.DEFAULT) { return games.checkoutPath(app.getPath('userData'), id); }
const gameFieldOptions = { defaultRepo, readSource: savedGameSource };

function saveConfig() {
  const file = configFile();
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const temporary = `${file}.tmp`;
  // Colosseum's fields stay at the top level, where launchers before XD read them (games.storedGames).
  fs.writeFileSync(temporary, JSON.stringify(portable.storedPaths(games.storedGames(config), portableRoot), null, 2), { mode: 0o600 });
  fs.renameSync(temporary, file);
}

// Add a setting's control ID here when it ships. Existing installations discover it once,
// even across skipped versions or Beta builds with the same version number.
const SETTING_NOTICES = ['smartTrainers'];

function loadConfig() {
  let saved = {};
  try { saved = portable.resolvedPaths(JSON.parse(fs.readFileSync(configFile(), 'utf8')), portableRoot); } catch (_) { /* first run */ }
  config = {
    // The chosen game, its checkout, disc and game source here; every game's under `games` (games.loadGames)
    ...games.loadGames(saved, gameFieldOptions),
    // The player's Pokémon Battle Revolution disc file, for its models (makePbrModels)
    pbrDisc: typeof saved.pbrDisc === 'string' ? saved.pbrDisc : '',
    // The player's decrypted 3DS Pokémon ROM (Ultra Sun/Ultra Moon/Sun/Moon), for Gen 5-6 models (makeUsumModels)
    usumRom: typeof saved.usumRom === 'string' ? saved.usumRom : '',
    // The folder of the player's e-Reader card dumps (.raw), for Colosseum-e card battles (src/ecards.js)
    ecardFolder: typeof saved.ecardFolder === 'string' ? saved.ecardFolder : '',
    settings: port.turnOffShadowAura(port.turnOnQuickBattles(port.moveToMetal(port.normalizeSettings(saved.settings || {}), saved.movedToMetal), saved.quickBattlesOn), saved.shadowAuraOff),
    // Quick moves and Quick status effects have turned on once for a config saved while they were off by default.
    quickBattlesOn: true,
    // Shadow aura has turned off once for a config saved while it was on by default.
    shadowAuraOff: true,
    // Only once Metal is on offer: a Mac still on a Rosetta game moves when its game turns native.
    movedToMetal: Boolean(saved.movedToMetal) || port.platformInfo().renderers[0] === 'metal',
    // The newest setup guide (Choose how you play) the player has been through: SETUP_GUIDE_VERSION's is shown once to
    // everyone, new and existing players alike, so each reviews the choices it explains (and settings moved to new ones).
    setupGuideVersion: Number.isInteger(saved.setupGuideVersion) ? saved.setupGuideVersion : 0,
    // A fresh install starts caught up. Older launchers already saved preferences but no notice history.
    settingsSeen: Array.isArray(saved.settingsSeen) ? saved.settingsSeen.filter(id => typeof id === 'string')
      : saved.installId || saved.settings ? [] : [...SETTING_NOTICES],
    // The newest launcher version whose changelog the player has been shown.
    changelogSeen: changelog.baseVersion(saved.changelogSeen),
    // Which wording of Beta's notes a Beta build last showed.
    changelogBetaSeen: /^[a-f0-9]{16}$/.test(saved.changelogBetaSeen) ? saved.changelogBetaSeen : null,
    // Random, made on first run, and only ever sent with usage heartbeats.
    installId: telemetry.validInstallId(saved.installId) ? saved.installId : crypto.randomUUID(),
    // The trainer name, parties and room options of the Online page.
    online: parties.normalize(saved.online),
    // The Game Boy Advance's BIOS, and each socket's Game Pak and save (Settings → Game Boy Advance).
    gba: gbaLink.normalize(saved.gba),
    // The player's Pokémon Colosseum Bonus Disc, chosen when they first receive WISHMAKER Jirachi.
    bonusDisc: typeof saved.bonusDisc === 'string' ? saved.bonusDisc : '',
    // The Colosseum trainer IDs given WISHMAKER Jirachi from the Pokémon page: one each.
    jirachiTrainers: Array.isArray(saved.jirachiTrainers) ? saved.jirachiTrainers.filter(Number.isInteger).map(id => id >>> 0) : [],
    // Full screen, maximized or normal: the launcher's window opens the way it was left.
    launcherWindow: windowMode.normalize(saved.launcherWindow)
  };
  if (config.installId !== saved.installId) {
    try { saveConfig(); } catch (error) { log(`Could not save preferences: ${error.message}`); }
  }
  for (const [id, fields] of Object.entries(games.allFields(config)))
    for (const root of [fields.repo, fields.previousInstall?.repo].filter(Boolean)) {
      try { if (game.recoverBuild(root, id)) log('Recovered your previous game after interrupted setup.'); }
      catch (error) { log(`Game recovery: ${error.message}`); }
    }
  config.completedSetup ||= fs.existsSync(binaryOf(config.repo));
  if (portableRoot) settleMovedPortableFolder();
}

// The chosen game's executable in a checkout.
function binaryOf(root, id = config.game) { return port.binaryPath(root, process.platform, id); }

// The Play page's game picker: the chosen game's checkout, disc and source come up, the other's are kept.
function selectGame(id) {
  if (operation || active) throw new Error('Finish the current task before choosing another game.');
  if (!games.GAMES[id]) throw new Error('No such game.');
  if (id === config.game) return state();
  config = games.switchGame(config, id, gameFieldOptions);
  try { if (game.recoverBuild(config.repo, id)) log('Recovered your previous game after interrupted setup.'); }
  catch (error) { log(`Game recovery: ${error.message}`); }
  config.completedSetup ||= fs.existsSync(binaryOf(config.repo));
  blockedPath = null;
  saveConfig();
  log(`Chose ${gameName()}.`);
  broadcastOnline();
  checkDisc();
  return state();
}

// Whether a folder is another game's checkout (or holds its versions), which one game's builds would move aside.
function otherGameFolder(folder) {
  const resolved = path.resolve(folder);
  return Object.entries(games.allFields(config)).some(([id, fields]) => id !== config.game &&
    [fields.repo, fields.installRoot].filter(Boolean).some(root => path.resolve(root) === resolved));
}

// A portable folder copied to another drive or computer plays from where it is
// now: its updates' links follow it, and when the chosen disc stayed behind, a
// disc kept in the folder or beside the .exe is used.
function settleMovedPortableFolder() {
  for (const fields of Object.values(games.allFields(config)))
    for (const root of [fields.repo, fields.previousInstall?.repo].filter(Boolean)) {
      try {
        const relinked = game.relinkUserFolders(root, file => portable.relocated(file, portableRoot));
        if (relinked.length) log(`Reconnected ${relinked.join(', ')} after the portable folder moved.`);
      } catch (error) { log(`Could not reconnect the game's files after the portable folder moved: ${error.message}`); }
    }
  try { port.validateRom(config.rom, config.game); return; } catch (_) { /* missing or never chosen */ }
  const disc = portable.findDisc(portableRoot, file => port.validateRom(file, config.game));
  if (!disc) return;
  config.rom = disc;
  log(`Using the game disc at ${disc}.`);
  try { saveConfig(); } catch (error) { log(`Could not save preferences: ${error.message}`); }
}

async function exclusive(label, callback, newLog = false) {
  if (operation || active || preparingTools) throw new Error('Wait for the current task to finish, or stop it first.');
  if (newLog) {
    activityLog.reset();
    partialOutput.clear();
    broadcast('log-reset', activityLog.resetSequence());
    sessionLog.reset();
    clearReportOffer(); // the log it would send is gone
    offerOpengl(null);
    offerCloseGame(null);
  }
  operation = { label, detail: 'Starting…', percent: null, startedAt: Date.now() };
  const startedAt = operation.startedAt;
  broadcast('activity', operation);
  try {
    if (removingOldVersions) {
      removingOldVersions.stop = true;
      await removingOldVersions.done;
    }
    return await callback();
  }
  catch (caught) {
    // A full drive, or Windows' Mandatory ASLR breaking MSYS2's fork(), says
    // what to do about it instead of the raw ENOSPC or Git's fork error.
    const error = hintedError(caught) || caught;
    if (!error.activityLogged) {
      log(`✕ ${label}: ${error.message}`);
      error.activityLogged = true;
    }
    // A full drive or Windows' ASLR setting already says what to do (noReport, also when a step made the hint before
    // it reached here); Stop isn't a failure.
    if (!wasStopped(startedAt)) offerReport(label, error);
    throw error;
  }
  finally {
    operation = null;
    broadcast('activity', null);
    if (config) broadcastOnline(); // a task can install or update the game, which rooms depend on
  }
}

// Whether a command said so, for the GameCube adapter's checks: its output, or '' when it could not run.
function commandOutput(command, args) {
  return new Promise(resolve => execFile(command, args, { timeout: 8000, windowsHide: true }, (error, stdout) => resolve(error ? '' : String(stdout))));
}

let gcAdapterLogged = '';
async function gcAdapterStatus() {
  let status = { present: false };
  if (process.platform === 'linux') status = gcAdapter.linuxStatus();
  else if (process.platform === 'win32') {
    status = gcAdapter.windowsStatus(await commandOutput('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', gcAdapter.WINDOWS_QUERY]));
  } else if (process.platform === 'darwin') status = gcAdapter.macStatus(await commandOutput('ioreg', ['-p', 'IOUSB', '-l', '-w0']));
  const line = !status.present ? 'GameCube adapter: none plugged in (Wii U mode).'
    : status.readable ? `GameCube adapter: plugged in, the game can read it${status.via ? ` (${status.via})` : status.driver ? ` (${status.driver} driver)` : ''}.`
    : status.fix === 'udev' ? `GameCube adapter: plugged in, but this user can't open it (${[status.hidraw?.file, status.usb?.file].filter(Boolean).join(', ')}); it needs a udev rule.`
    : status.fix === 'driver' && status.driver ? `GameCube adapter: plugged in, but Windows hasn't started it (${status.status || 'no status'}, ${status.driver} driver); WinUSB from Zadig fixes it.`
    : status.fix === 'driver' ? `GameCube adapter: plugged in, but Windows has no working driver for it (${status.status || 'no status'}); WinUSB from Zadig fixes it.`
    : 'GameCube adapter: plugged in, but libusb is not installed (brew install libusb).';
  if (line !== gcAdapterLogged && (status.present || gcAdapterLogged)) log(line);
  gcAdapterLogged = line;
  return status;
}

// pkexec asks for the password, then installs the rule and applies it to the
// adapter already plugged in. Without pkexec, or with no password to give (a
// Steam Deck's user has none until one is set with passwd), the player copies
// the terminal command instead.
async function allowGcAdapter() {
  if (process.platform !== 'linux') return { ok: false, status: await gcAdapterStatus() };
  const { command, args } = gcAdapter.allowCommand();
  const error = await new Promise(resolve => execFile(command, args, { timeout: 120000 }, resolve));
  if (error) {
    const reason = error.code === 'ENOENT' ? 'pkexec is not installed'
      : error.code === 126 ? 'the password prompt was closed' : error.code === 127 ? 'the password was not accepted' : error.message.split('\n')[0];
    log(`GameCube adapter: the udev rule was not installed (${reason}).`);
    return { ok: false, reason, status: await gcAdapterStatus() };
  }
  log(`GameCube adapter: installed ${gcAdapter.RULES_FILE}.`);
  await new Promise(resolve => setTimeout(resolve, 1500)); // for udev to apply it
  return { ok: true, status: await gcAdapterStatus() };
}

// Add to Steam (steam.js). Steam reads non-Steam games only when it starts and
// writes them back when it closes, so an open Steam closes first (steam://exit).
// On Windows it opens again afterwards; on Linux the player opens it, since a
// Steam started from the AppImage runs in its environment (a Steam Deck player
// saw it open as Game Mode inside Desktop Mode).
function steamRunning() {
  const [command, args] = process.platform === 'win32' ? ['tasklist', ['/FI', 'IMAGENAME eq steam.exe', '/NH']] : ['pgrep', ['-x', 'steam']];
  return new Promise(resolve => execFile(command, args, { windowsHide: true },
    (error, stdout) => resolve(process.platform === 'win32' ? /steam\.exe/i.test(stdout || '') : !error)));
}

// Closed once it has stayed closed for several checks in a row: a Steam that
// starts again straight after exiting (as SteamOS can) would write its own copy
// of the list over the launcher's when it next closes.
async function waitForSteamToClose() {
  const deadline = Date.now() + 60000;
  for (let closed = 0; closed < 5;) {
    if (Date.now() > deadline) throw new Error("Steam didn't close. Close Steam yourself, then choose Add to Steam again.");
    closed = (await steamRunning()) ? 0 : closed + 1;
    await new Promise(resolve => setTimeout(resolve, 1000));
  }
}

function windowsSteamPath() {
  return new Promise(resolve => execFile('reg', ['query', 'HKCU\\Software\\Valve\\Steam', '/v', 'SteamPath'], { windowsHide: true },
    (error, stdout) => resolve(error ? null : steam.registrySteamPath(stdout))));
}

// Steam artwork comes straight from SteamGridDB into memory: no-store keeps it
// out of the launcher's web cache, so the only copy is the one in Steam's folder.
async function downloadImage(url) {
  return retrying(async () => {
    const response = await net.fetch(url, { cache: 'no-store' });
    if (!response.ok) throw httpError(`${url}: HTTP ${response.status}`, response.status);
    return Buffer.from(await response.arrayBuffer());
  });
}

function appMenuShortcut() {
  return process.platform === 'linux' ? appMenu.shortcut(config.game, launcherExe()) : null;
}

// The file Steam starts: the installed launcher, or the AppImage on Linux.
// Not in development, and not on macOS.
function launcherExe() {
  if (!app.isPackaged || !['win32', 'linux'].includes(process.platform)) return null;
  // The portable launcher runs from a temporary copy: Steam starts the .exe the player has.
  return (process.platform === 'linux' ? process.env.APPIMAGE : process.env.PORTABLE_EXECUTABLE_FILE || process.execPath) || null;
}

const startedFromSteam = () => Boolean(process.env.SteamGameId || process.env.SteamAppId);
// The game whose Steam shortcut started this launcher: one without a game is Colosseum's.
const steamStartedGame = () => startOptions.game || games.DEFAULT;

async function locateSteam() {
  const registryPath = process.platform === 'win32' ? await windowsSteamPath() : null;
  const root = steam.findSteam(steam.steamRoots({ registryPath }));
  return root ? { root, accounts: steam.steamAccounts(root) } : null;
}

// SteamOS, as on a Steam Deck (LCD or OLED alike): Play offers Add to Steam there once.
function onSteamOS() {
  if (process.platform !== 'linux') return false;
  const read = file => { try { return fs.readFileSync(file, 'utf8'); } catch { return ''; } };
  return steam.isSteamOS({ osRelease: read('/etc/os-release'), vendor: read('/sys/devices/virtual/dmi/id/sys_vendor') });
}

// The home screen's Steam banner: Add to Steam while Steam is installed and the
// launcher is not in its library yet, and a tick once it is. `reason` says why,
// and goes in the log whenever it changes, so a player's saved log shows it.
// The AppImage needs `--no-sandbox` from Steam: without it, a shortcut opens
// the launcher in Desktop Mode but not in Game Mode. AppImages built with
// scripts/after-pack.js always pass it themselves (COLO_LAUNCHER_NO_SANDBOX), so
// for them a shortcut without it needs no fix; new shortcuts still get it.
const STEAM_LAUNCH_OPTIONS = process.platform === 'linux' ? '--no-sandbox' : '';
const sandboxAlwaysOff = process.env.COLO_LAUNCHER_NO_SANDBOX === '1';
delete process.env.COLO_LAUNCHER_NO_SANDBOX; // not passed on to the game or Steam

// Each game has its own shortcut (steam.js), so the banner is the chosen game's.
async function readSteamStatus() {
  const exe = launcherExe();
  const id = config.game, name = steam.appNameFor(id);
  if (!exe) return { available: false, name, reason: process.platform === 'linux' && app.isPackaged
    ? "Add to Steam isn't offered: the launcher isn't running from its AppImage." : null };
  if (startedFromSteam() && steamStartedGame() === id) {
    // Steam's shortcut started this launcher, so its options are ours.
    const needsFix = !sandboxAlwaysOff && steam.missingOptions(process.argv.slice(1).join(' '), STEAM_LAUNCH_OPTIONS);
    return { available: false, inSteam: true, needsFix, name, reason: needsFix
      ? `Steam: the launcher was started from a Steam shortcut without ${STEAM_LAUNCH_OPTIONS}, so it won't open in Game Mode.`
      : `Steam: the launcher was started from ${name}'s shortcut in Steam, so it is in your Steam library.` };
  }
  const located = await locateSteam();
  if (!located) return { available: false, name, reason: "Add to Steam isn't offered: no signed-in Steam was found on this computer." };
  if (!located.accounts.length)
    return { available: false, name, reason: `Add to Steam isn't offered: nobody has signed in to Steam at ${located.root} yet.` };
  const options = steam.shortcutLaunchOptions({ ...located, exe, game: id });
  const inSteam = steam.hasShortcut({ ...located, exe, game: id });
  if (startedFromSteam()) {
    // Another game's shortcut started this launcher, and Steam can't close under it to add this one.
    return { available: false, inSteam, name, reason: inSteam ? `Steam: ${name} is in your Steam library (${located.root}).`
      : `Add to Steam isn't offered for ${name}: the launcher was started from ${steam.appNameFor(steamStartedGame())}'s shortcut in Steam. Open the launcher outside Steam to add it.` };
  }
  const steamOS = onSteamOS();
  const needsFix = inSteam && !sandboxAlwaysOff && steam.missingOptions(options, STEAM_LAUNCH_OPTIONS);
  return { available: true, inSteam, needsFix, skipLauncher: steam.skipsLauncher(options), steamOS, name,
    offer: steamOS && !inSteam && !config.steamOffered,
    offerFix: needsFix && !config.steamFixOffered,
    reason: needsFix ? `Steam: ${name}'s shortcut in Steam is missing ${STEAM_LAUNCH_OPTIONS}, so it won't open in Game Mode (${located.root}).`
      : inSteam ? `Steam: ${name} is in your Steam library (${located.root}).`
      : `Steam: ${name} isn't in your Steam library yet (${located.root}${steamOS ? ', SteamOS' : ''}), so Add to Steam is offered.` };
}

let steamReasonLogged = null;
async function steamStatus() {
  let status;
  try { status = await readSteamStatus(); }
  catch (error) { status = { available: false, reason: `Add to Steam isn't offered: Steam could not be checked (${error.message}).` }; }
  if (status.reason && status.reason !== steamReasonLogged) log(status.reason);
  steamReasonLogged = status.reason;
  return status;
}
// Play offers Add to Steam on SteamOS only once, and opening the launcher
// offers to fix a shortcut without --no-sandbox only once, whatever the player
// chooses: once for each game, as each has its own shortcut (games.FIELDS).
// The setup guide: raise SETUP_GUIDE_VERSION to show it to everyone once more (a new choice it should explain).
const SETUP_GUIDE_VERSION = 1;
const setupGuideDue = () => config.setupGuideVersion < SETUP_GUIDE_VERSION;
function markSetupGuideSeen() {
  if (!setupGuideDue()) return;
  config.setupGuideVersion = SETUP_GUIDE_VERSION;
  saveConfig();
}
function markSteamOffered(prompt) {
  config[prompt === 'fix' ? 'steamFixOffered' : 'steamOffered'] = true;
  saveConfig();
}

// Adds (or updates) the chosen game's shortcut. `play` (Skip Launcher) adds
// `--play`, so Steam starts the game without the launcher's window.
async function addToSteam({ play = false } = {}) {
  const id = config.game, name = steam.appNameFor(id), pieces = steam.artworkFor(id);
  const exe = launcherExe();
  if (!exe) throw new Error(process.platform === 'linux' ? 'Add to Steam works from the launcher AppImage.' : 'Add to Steam works from the installed launcher on Windows and Linux.');
  if (startedFromSteam()) throw new Error('The launcher was started from Steam, so it is already in your Steam library.');
  const located = await locateSteam();
  if (!located) throw new Error("Steam isn't installed on this computer, or nobody has signed in to it yet.");
  const { root, accounts } = located;
  if (!accounts.length) throw new Error('Sign in to Steam once, then try again.');
  log('Downloading Steam artwork from SteamGridDB…');
  const artwork = await steam.downloadArtwork(downloadImage, pieces);
  const wasRunning = await steamRunning();
  const reopen = wasRunning && process.platform === 'win32';
  if (wasRunning) {
    const answer = await dialog.showMessageBox(window, {
      type: 'question', buttons: ['Cancel', 'Close Steam and add'], defaultId: 1, cancelId: 0,
      message: `Close Steam to add ${name}?`,
      detail: `Steam picks up new non-Steam games only when it starts, so it closes for a moment${reopen ? ' and opens again afterwards' : '. Open it again once the launcher says it was added'}.`
    });
    if (answer.response !== 1) return { cancelled: true };
  }
  // Each folder's list is backed up before Steam closes, since Steam writes its
  // own over it as it exits (see steam.snapshotShortcuts).
  const snapshot = steam.snapshotShortcuts({ root });
  log(`Steam's non-Steam games before ${wasRunning ? 'closing Steam' : 'adding'} (${root}): ${steam.describeShortcuts(snapshot)}. Adding to account ${accounts.join(', ')}.`);
  if (wasRunning) {
    log('Closing Steam…');
    await shell.openExternal('steam://exit');
    await waitForSteamToClose();
    log(`Steam's non-Steam games after Steam closed: ${steam.describeShortcuts(steam.snapshotShortcuts({ root, backUp: false }))}.`);
  }
  const results = steam.addShortcut({ root, accounts, exe, startDir: path.dirname(exe), game: id, artwork, snapshot,
    launchOptions: STEAM_LAUNCH_OPTIONS, play: Boolean(play) });
  const added = results.some(result => result.added);
  const images = Math.min(...results.map(result => result.artwork));
  log(`${added ? 'Added' : 'Updated'} ${name} in Steam${play ? ' with Skip Launcher' : ''} (${images} of ${pieces.length} artwork images, ${root}).`);
  for (const result of results)
    log(`Steam account ${result.account}: kept its ${result.kept} other non-Steam games${result.backup ? `; the list from before is saved as ${result.backup}` : ''}.`);
  if (reopen) shell.openExternal('steam://open/games').catch(() => {});
  return { added, play: Boolean(play), name, artwork: images, total: pieces.length, reopened: reopen };
}


function requireRepo() {
  if (!port.isPort(config.repo, config.game)) throw new Error('Download the setup files or choose a folder that already has them.');
  return config.repo;
}

// The chosen game's memory card (saves.js: each game has its own). XD's save left on the shared card by an earlier
// build moves to XD's card the first time it is needed, with a backup of the shared card first.
function currentSaveDirectory() {
  if (config.game === 'xd' && !active) {
    try {
      const moved = saves.moveSharedXdSave();
      if (moved) log(`Moved the XD save to XD's own memory card, ${moved.to}. The shared card was backed up first${moved.backup ? ` to ${moved.backup}` : ''}.`);
    } catch (error) { log(`Could not move the XD save to XD's own memory card: ${error.message}`); }
  }
  return cardDirectory(config.game);
}

// Save slots (saves.js) are the game's own: an older game, without host/saveslots.c, always plays card-a (slot 1).
function playsSaveSlots(game = config.game) {
  const repo = game === config.game ? config.repo : games.allFields(config)[game]?.repo;
  return Boolean(repo) && fs.existsSync(path.join(repo, 'host', 'saveslots.c'));
}
function cardDirectory(game) {
  return playsSaveSlots(game) ? saves.saveDirectory(process.env, process.platform, game) : saves.slotDirectory(process.env, process.platform, game, 1);
}

// The backups the launcher makes by itself, which Back up automatically (Saves) turns off. Back up saves, and the backups
// before a restore or before moving a build the card is in, still happen.
const AUTOMATIC_BACKUPS = { 'before-play': 'before playing', 'after-play': 'after playing',
  'before-port-update': 'before the update', 'before-cleanup': 'before cleanup' };

function makeSaveBackup(reason) {
  if (active) throw new Error('Stop the running game or task before backing up saves.');
  if (AUTOMATIC_BACKUPS[reason] && config.settings.autoBackups === false) {
    log(`Saves not backed up ${AUTOMATIC_BACKUPS[reason]}: automatic backups are off under Saves.`);
    return { skipped: true };
  }
  // Every save of the game (save slots, saves.js), as the game's New Game can start over on any of them.
  const current = currentSaveDirectory();
  let result = null;
  for (const item of saves.listSlots(process.env, process.platform, config.game)) {
    if (!item.save && item.directory !== current) continue;
    const made = saves.backupSaves(item.directory, saves.backupRoot(), reason);
    if (item.directory === current) result = made;
    log(made.empty ? made.message : `Saved ${made.count} memory card file(s) to ${made.directory}`);
  }
  return result || { empty: true, message: 'No memory card files to back up yet.' };
}

// The game's saves (save slots: saves.js), each with its trainer and party, for the Saves tab and the game's own list
// of saves (save-info.txt, which the game reads). Read once per save as it is on the card.
const slotSummaries = new Map();
function slotSummary(item, game) {
  if (!item.save) return null;
  const key = `${game}|${item.directory}|${item.save.size}|${item.save.savedAt}`;
  if (!slotSummaries.has(key)) {
    let summary = null;
    try {
      const model = savePokemon.readCard(item.directory, game);
      let randomized = false;
      try { randomized = Boolean(saveRun(item.directory, game).run); } catch (_) { /* not a run */ }
      if (model) summary = { trainer: model.trainer || '', randomized,
        party: (model.party || []).filter(Boolean).map(pokemon => ({ name: pokemon.nickname, level: pokemon.level })) };
    } catch (_) { /* a save the launcher can't read: the game still can */ }
    if (slotSummaries.size > 200) slotSummaries.clear();
    slotSummaries.set(key, summary);
  }
  return slotSummaries.get(key);
}
function saveSlots(game = config.game) {
  if (!playsSaveSlots(game)) return [];
  return saves.listSlots(process.env, process.platform, game).map(item => ({ slot: item.slot, active: item.active,
    hasSave: Boolean(item.save), savedAt: item.save?.savedAt || null, ...(slotSummary(item, game) || {}) }));
}
function writeSlotInfos(game) {
  if (!playsSaveSlots(game)) return;
  for (const item of saves.listSlots(process.env, process.platform, game)) {
    const summary = slotSummary(item, game);
    if (!summary) continue;
    const party = summary.party.map(pokemon => `${pokemon.name} Lv. ${pokemon.level}`).join(' · ');
    try { saves.writeSlotInfo(item.directory, { trainer: summary.trainer, detail: `${summary.randomized ? 'Randomizer · ' : ''}${party}` }); }
    catch (error) { log(`Could not write the list of saves: ${error.message}`); }
  }
}



// The game's exit code for the console's reset (B+X+START), when COLO_SOFT_RESET=restart asks for it: a console starts the
// game again, and so does play
const SOFT_RESET_EXIT = 75;
async function launch(command, args, options = {}, label = 'Task', isGame = false) {
  if (active) throw new Error(`Wait for ${active.label} to finish, or stop it first.`);
  try {
    log(`▶ ${label}`);
    // Windows applies windowsHide's "start hidden" to a program's first window,
    // so the game would run with an invisible window. Detached instead, the game
    // (a console program) gets no console window and shows its own normally.
    const windowsGame = isGame && process.platform === 'win32';
    // Python writes UTF-8, as this log reads it: on Windows it otherwise uses
    // the system code page, and cp1251 can't print the "ñ" in "Español".
    const child = spawn(command, args, { ...options, detached: process.platform !== 'win32' || windowsGame,
      env: { ...(isGame ? options.env || process.env : taskEnvironment(options.env || process.env)),
        PYTHONUNBUFFERED: '1', PYTHONUTF8: '1', PYTHONIOENCODING: 'utf-8' },
      windowsHide: !windowsGame, stdio: ['ignore', 'pipe', 'pipe'] });
    active = { label, child, detail: label.includes('build tools') ? 'Downloading and preparing tools…' : 'Starting…',
      percent: null, startedAt: Date.now(), game: isGame };
    broadcast('activity', activityState());
    const recent = [], readActivity = createActivityReader();
    // Where the compiler crashed (build-tools.js compilerCrashSite): a build can crash at more places than `recent` holds
    const crashSites = new Set();
    // The crash report's FATAL line can be more than 80 lines back by the time the game has closed
    let stopReason = '';
    // The game's [presence] lines go to Discord, not the activity log; a
    // partial line that could become one waits for the rest.
    function output(text, stream, entry) {
      if (isGame && stream === 'stdout' && !entry && text
        && (presence.isPresenceLine(text) || presence.PREFIX.startsWith(text))) return entry;
      return logOutput(text, stream, entry);
    }
    function line(value, stream, entry) {
      if (isGame && stream === 'stdout' && presence.isPresenceLine(value)) return onPresence?.(value);
      completeOutput(value, stream, entry);
      if (!value) return;
      if (isGame && !stopReason) stopReason = gameStopReason(value);
      if (recent.push(value) > 80) recent.shift();
      const crashSite = isGame ? null : buildTools.compilerCrashSite(value);
      if (crashSite && crashSites.size < 500) crashSites.add(crashSite);
      const progress = isGame ? null : readActivity(value);
      if (progress && active && active.child === child) {
        Object.assign(active, progress);
        broadcast('activity', activityState());
      }
    }
    const { error, code, signal } = await observeProcess(child, { output, line });
    active = null;
    broadcast('activity', activityState());
    if (error) throw error;
    // B+X+START: the game closed for a reset (host/sdk.c OSResetSystem), and play starts it again
    if (isGame && code === SOFT_RESET_EXIT && !signal) {
      log('Soft reset (B+X+START): starting the game again.');
      return { ok: true, softReset: true };
    }
    if (code !== 0 || signal) {
      throw Object.assign(new Error(failureMessage(label, { code, signal }, recent, { game: isGame, stopReason })), { exitCode: code, output: recent.slice(),
        ...(crashSites.size ? { crashSites: [...crashSites] } : {}) });
    }
    log(`✓ ${label} finished`);
    return { ok: true };
  } catch (caught) {
    const error = isGame && spawnFailed(caught) ? explainSpawnFailure(caught, command, options.cwd) : caught;
    log(`✕ ${error.message}`);
    error.activityLogged = true;
    throw error;
  }
}

// The game didn't start at all: Node says only "spawn UNKNOWN" (or EACCES, EPERM, ENOENT...). The log gets everything the
// error and the file say; the player gets which file, that it couldn't start, and what to do (process-output.js).
function explainSpawnFailure(error, command, cwd) {
  const found = inspectProgram(command);
  const folderFound = !cwd || fs.existsSync(cwd);
  log(spawnDetails(error, { command, cwd, found, folderFound }));
  return Object.assign(new Error(spawnFailureMessage(error, { command, cwd, found, folderFound })),
    { code: error.code, errno: error.errno, syscall: error.syscall, path: error.path || command, spawnFailed: true });
}

async function capture(command, args, cwd, env = process.env) {
  try {
    log(`▶ ${command} ${args.join(' ')}`);
    const child = spawn(command, args, { cwd, env: taskEnvironment(env), windowsHide: true, stdio: ['ignore', 'pipe', 'pipe'] });
    const { error, code, signal, stdout, stderr } = await observeProcess(child, { output: logOutput, line: completeOutput, capture: true });
    if (error) throw error;
    if (code !== 0 || signal) throw new Error(`${exitDescription(command, code, signal)}${stderr.trim() ? `: ${stderr.trim()}` : ''}`);
    return stdout.trim();
  } catch (error) {
    log(`✕ ${error.message}`);
    error.activityLogged = true;
    throw error;
  }
}

// The clearer error for a failed step that ran out of disk space or couldn't
// fork() on Windows, or null (build-tools.js hintedError). exclusive() logs it.
function hintedError(error) {
  try { return buildTools.hintedError(error, { dataFolder: app.getPath('userData'), gameFolder: config?.repo }); }
  catch (_) { return null; }
}

function toolEnv(base = process.env) {
  return buildTools.environment(app.getPath('userData'), base);
}

function toolsStatus() {
  return buildTools.status(app.getPath('userData'), process.platform, process.env);
}

async function checkTools(refresh = false) {
  return buildTools.check(app.getPath('userData'), { refresh });
}

// A Windows game folder or build tools too deep for the compiler, or a game
// folder with an & in its path, fail deep into the build with "No such file
// or directory". The launcher shows this when it opens, and stops before
// downloading the tools or building. root defaults to where the next game
// update builds.
function pathProblem(root = config.repo && game.snapshotPath(config.installRoot || config.repo, currentSource())) {
  if (process.platform !== 'win32' || !root) return null;
  const folder = portableRoot || path.dirname(config.installRoot || config.repo);
  return port.longPathProblem(root, { portable: Boolean(portableRoot), folder,
    msys: process.env.COLO_MSYS2_ROOT || path.join(buildTools.rootFor(app.getPath('userData')), 'msys64') }) ||
    port.pathCharacterProblem(root, { portable: Boolean(portableRoot), folder });
}

// The last one that stopped a build, which the launcher shows in place of the
// next update's: a fresh build's folder is longer.
let blockedPath = null;
function requireBuildablePath(root) {
  const problem = blockedPath = pathProblem(root);
  if (!problem) return;
  log(problem.message);
  throw new Error(problem.message);
}

// `repair` sets the prepared tools up again even when they are there (`compared`: build-tools.js prepare).
async function ensureBuildTools({ repair = false, compared = null } = {}) {
  await prepareBuildTools({ repair, compared });
  shieldBuildTools();
}

// The build tools, set up again once a run of the launcher when they are damaged: their compiler crashed at the same
// places in two builds (build-tools.js buildSteadily), or their Python is missing part of its own library
// (ensureToolPython). `problem(details)` is the error to throw when it can't be done, or was before
// (compilerCrashError, damagedPythonError); `again` says what runs next. Returns the files that had changed on the
// disk (build-tools.js changedPrograms), or null where they can't be compared.
let toolsRepaired = false;
async function setUpToolsAgain(problem, again) {
  if (toolsStatus().mode === 'own') throw problem({ own: true });
  if (toolsRepaired) throw problem({ repaired: true });
  let changed = null;
  try { await ensureBuildTools({ repair: true, compared: files => { changed = files; } }); }
  catch (caught) { throw hintedError(caught) || problem({ failed: caught.message }); }
  toolsRepaired = true;
  toolPythonChecked = '';
  if (changed?.length) log(`Damaged build tools replaced: ${changed.slice(0, 8).map(file => path.basename(file)).join(', ')}` +
    `${changed.length > 8 ? ` and ${changed.length - 8} more` : ''}. ${again}…`);
  else log(changed ? `None of the build tools' files had changed on the disk. ${again} with the fresh ones…`
    : `The build tools are set up again. ${again}…`);
  return changed;
}

async function repairBuildTools(error) {
  const changed = await setUpToolsAgain(details => buildTools.compilerCrashError(error, { ...details, folder: buildToolsFolder() }),
    'Building again');
  if (changed && !changed.length) return;
  // what the damaged compiler did finish may be wrong too
  await compilerCache.clear(app.getPath('userData')).catch(caught => log(`Could not empty the compiler cache: ${caught.message}`));
}

// The Windows build tools' Python, before the launcher's Python scripts run with it: one that can't load the parts of its
// own library they download and unpack with (build-tools.js toolPythonProblem), as when antivirus took a file out of it,
// sets the build tools up again (setUpToolsAgain). Checked once a run for each toolset. (Player reports 4ff172cb and
// a7e50d06, Dec 13: "LookupError: unknown encoding: idna" stopped Install HD textures and Make 3DS Pokémon assets.)
let toolPythonChecked = '';
async function ensureToolPython() {
  if (process.platform !== 'win32') return;
  const own = toolsStatus().mode === 'own';
  const root = own ? process.env.COLO_MSYS2_ROOT : buildTools.rootFor(app.getPath('userData'));
  if (toolPythonChecked === root) return;
  const check = () => { const python = port.toolPython(process.platform, toolEnv()); return buildTools.toolPythonProblem(python.command, python.env); };
  let said = await check();
  if (said) {
    log(`The build tools' Python can't load part of its own library (${said}), so some of its files are missing or damaged.` +
      `${own ? '' : ' Setting the build tools up again…'}`);
    await setUpToolsAgain(details => buildTools.damagedPythonError(said, { ...details, folder: buildToolsFolder() }), 'Checking them again');
    said = await check();
    if (said) throw buildTools.damagedPythonError(said, { repaired: true, folder: buildToolsFolder() });
  }
  toolPythonChecked = root;
}

// Runs one of the launcher's Python scripts: `command()` is its port.js command (cmd.command, args, cwd, env), made again
// for each try. The build tools are set up first, their Python checked (ensureToolPython), and set up again once if the
// script still stops because that Python's own library is missing a part (build-tools.js brokenPython).
async function runToolScript(command, label) {
  await ensureBuildTools();
  await ensureToolPython();
  for (let again = false; ; again = true) {
    const cmd = command();
    try { return await launch(cmd.command, cmd.args, { cwd: cmd.cwd, env: cmd.env }, label); }
    catch (error) {
      const said = buildTools.brokenPython(error);
      if (!said) throw error;
      const damaged = details => buildTools.damagedPythonError(said, { ...details, folder: buildToolsFolder() });
      if (again || process.platform !== 'win32' || toolsStatus().mode === 'own') throw damaged({ repaired: again, own: toolsStatus().mode === 'own' });
      log(`${label} stopped because the build tools' Python is missing part of its own library (${said}). Setting the build tools up again…`);
      await setUpToolsAgain(damaged, 'Trying again');
    }
  }
}

// Another program's same-named DLLs in System32 stand in for the build tools'
// own (windows-dlls.js): the compiler then fails without a message, which
// CMake reports as "not able to compile a simple test program". The prepared
// tools get their DLLs beside each program that needs them; a player's own
// MSYS2 is left as it is, with the cause in the activity log.
let ownToolsWarned = false;
function shieldBuildTools() {
  if (process.platform !== 'win32') return;
  const own = toolsStatus().mode === 'own';
  if (own && ownToolsWarned) return;
  const msys = own ? process.env.COLO_MSYS2_ROOT : path.join(buildTools.rootFor(app.getPath('userData')), 'msys64');
  const result = windowsDlls.shieldToolchain(msys, { place: !own });
  for (const error of result.errors) log(`Could not give the build tools their own DLL: ${error}`);
  if (!result.conflicts.length) return;
  if (own) {
    ownToolsWarned = true;
    log(`Windows has its own copies of ${systemDllList(result.conflicts)}, which your MSYS2's compiler loads instead of MSYS2's. ` +
      'If the build says the compiler is not able to compile a simple test program, remove COLO_MSYS2_ROOT to use the prepared build tools.');
  } else if (result.placed.length) {
    log(`Windows has its own copies of ${systemDllList(result.conflicts)}. The build tools now use theirs instead.`);
  }
}

function systemDllList(files) {
  const names = [...new Set(files.map(file => path.basename(file)))];
  const folders = [...new Set(files.map(file => path.dirname(file)))];
  return `${names.join(', ')} in ${folders.join(' and ')}`;
}

async function prepareBuildTools({ repair = false, compared = null } = {}) {
  requireBuildablePath();
  if (preparingTools) throw new Error('Wait for build tools to finish preparing.');
  if (active) throw new Error(`Wait for ${active.label} to finish, or stop it first.`);
  const userData = app.getPath('userData');
  const forcePrivate = repair || process.env.COLO_FORCE_PRIVATE_TOOLS === '1';
  if (process.platform === 'darwin') {
    preparingTools = true;
    try {
      const found = await checkTools(true);
      if (!found.appleReady) throw new Error(found.message);
      if (found.ready && !forcePrivate) return;
    } finally { preparingTools = false; }
  }
  const found = toolsStatus();
  if (!repair && (found.mode === 'private' || (!forcePrivate && found.ready))) return;
  preparingTools = true;
  const startedAt = Date.now();
  log(`Downloading build tools to ${path.dirname(buildTools.rootFor(userData))}.`);
  active = { label: 'Download build tools', child: null, detail: 'Checking download…', percent: null, startedAt };
  broadcast('activity', { label: active.label, detail: active.detail, percent: null, startedAt });
  try {
    await buildTools.prepare(userData, {
      forcePrivate, compared,
      progress(percent, detail) {
        if (!active || active.child) return;
        if (detail && detail !== active.detail) log(detail);
        active.detail = detail || (percent === null ? 'Downloading tools…' : `Downloading tools: ${percent}%`);
        active.percent = percent;
        broadcast('activity', { label: active.label, detail: active.detail, percent, startedAt });
      },
      async run(command, args, options, label) {
        active = null;
        broadcast('activity', null);
        try { return await launch(command, args, options, label); }
        finally {
          if (preparingTools && !active) {
            active = { label: 'Download build tools', child: null, detail: 'Preparing build tools…', percent: null, startedAt };
            broadcast('activity', { label: active.label, detail: active.detail, percent: null, startedAt, canStop: false });
          }
        }
      }
    });
    log('Build tools are ready.');
  } catch (error) {
    // Rare, and the files go again on the next try unless the player acts, so
    // an alert rather than only a log line.
    if (error.missingTools && process.platform === 'win32' && window)
      void dialog.showMessageBox(window, { type: 'warning', buttons: ['OK'],
        message: 'Build tools are missing files after downloading', detail: error.message }).catch(() => {});
    throw error;
  } finally {
    preparingTools = false;
    if (active && !active.child && active.startedAt === startedAt) {
      active = null;
      broadcast('activity', null);
    }
  }
}

async function updatePort() {
  requireRepo();
  port.validateRom(config.rom, config.game);
  // Removed build tools download again only for a game that needs building.
  if (config.gameSource || !game.isCurrent(config.repo, currentSource())) {
    await ensureBuildTools();
    await refreshGameSource();
  }
  if (game.isCurrent(config.repo, currentSource())) {
    log(config.gameSource ? 'Your game is up to date with the chosen game source.' : 'Your game is up to date for this launcher release.');
    return state();
  }
  await build();
  return state();
}

async function installPort() {
  await ensureBuildTools();
  const destination = config.repo;
  if (port.isPort(destination, config.game)) return { ok: true };
  if (fs.existsSync(destination)) {
    if (!fs.statSync(destination).isDirectory() || fs.readdirSync(destination).length)
      throw new Error('That folder is not empty. Choose another download location.');
    fs.rmdirSync(destination);
  }
  await game.checkout(destination, { run: launch, capture, env: toolEnv(), source: currentSource(), stopped: wasStopped });
  return { ok: true };
}

// Manage game → Remove build tools. Only Windows: its game links its libraries in and plays without them
// (game.playsWithoutTools); on Linux and macOS the game loads libraries from the tools. The tools
// download again the next time the launcher builds or sets up the game (ensureBuildTools).
function buildToolsFolder() { return path.dirname(buildTools.rootFor(app.getPath('userData'))); }

async function removeBuildTools() {
  if (process.platform !== 'win32') throw new Error('On this computer the game runs with libraries from the build tools, so they stay.');
  if (toolsStatus().mode === 'own') throw new Error('The launcher builds with your own MSYS2 (COLO_MSYS2_ROOT) and never removes it.');
  requireRepo();
  // Every game that's set up has to play without them, not only the chosen one.
  const installs = Object.entries(games.allFields(config)).filter(([id, fields]) => binaryReady(fields.repo, id));
  if (!binaryReady() || installs.some(([id, fields]) => !game.playsWithoutTools(fields.repo, undefined, undefined, id)))
    throw new Error('The game still needs DLLs from the build tools. Update or rebuild the game, then try again.');
  const folder = buildToolsFolder();
  if (operation) {
    Object.assign(operation, { detail: 'Removing build tools…', percent: null });
    broadcast('activity', activityState());
  }
  try { await fs.promises.rm(folder, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 }); }
  catch (error) {
    throw new Error(`Some build tools could not be removed (${error.message}). Close programs using files in ${folder}, then try again.`);
  }
  log(`Removed the build tools from ${folder}. The game plays without them; the launcher downloads them again the next time it builds or sets up the game.`);
  return state();
}

// The HD texture pack: a release of the port's own, downloaded and unpacked by the launcher's script with the
// build tools' Python, and shared by every game version (game.carryUserFiles).
async function installTextures(root = requireRepo()) {
  if (!supports('hdTextures')) return { installed: true };
  await ensureBuildTools();
  if (config.settings.textures && !port.texturePackInstalled(root, config.game)) {
    await runToolScript(() => port.textureCommand(root, process.platform, toolEnv(), config.game), 'Install HD textures');
    if (!port.texturePackInstalled(root, config.game)) throw new Error('Texture installer finished without a usable texture pack.');
  } else if (config.settings.textures) log('HD textures are already installed.');
  log('HD visuals are ready for the next game launch.');
  return { installed: true };
}

function binaryReady(root = config.repo, id = config.game) {
  return port.isPort(root, id) && fs.existsSync(binaryOf(root, id));
}

// Whether the HD visuals the settings ask for are there: a game without the HD pack needs none.
function hdVisualsReady(root, settings = config.settings) {
  return !supports('hdTextures') || port.hdVisualsInstalled(root, settings, config.game);
}

const DLL_INIT_RETRIES = 2;

async function build(forceFresh = false) {
  const original = requireRepo();
  const settings = { ...config.settings };
  const chosen = activeGame();
  const rom = port.validateRom(config.rom, chosen.id);
  const saveDirectory = currentSaveDirectory();
  makeSaveBackup('before-port-update');
  await ensureBuildTools();
  const source = currentSource();
  let root = original;
  let moved = [], result;
  const sourceMarker = path.join(root, 'launcher-source.json');
  const freshPinnedSource = fs.existsSync(sourceMarker) && !binaryReady(root) && game.matchesSource(root, source);
  if (forceFresh || (!game.isCurrent(root, source) && !freshPinnedSource)) {
    root = game.snapshotPath(config.installRoot || original, source);
    if (forceFresh || (fs.existsSync(root) && !game.matchesSource(root, source))) root += `.fresh-${Date.now()}`;
    if (!fs.existsSync(root)) await game.checkout(root, { run: launch, capture, env: toolEnv(), source, stopped: wasStopped });
    if (!game.matchesSource(root, source))
      throw new Error('The update folder has changed. Choose another setup location in Settings and try again.');
    moved = game.carryUserFiles(original, root);
    if (moved.length) log('This drive cannot link folders (it is likely exFAT or FAT32, as SD cards and USB drives often are), ' +
      'so the HD textures moved into the new game version instead of being shared with the one before.');
  }
  // Until the new version is saved as the one to play, the one before still is: a
  // failed update gives back the HD textures it moved (carryUserFiles).
  try {
    // A fresh build's folder is longer than the one ensureBuildTools checked.
    requireBuildablePath(root);
    // A game that can't link in a folder with letters outside ASCII says so now, not at the end of the build.
    const nonAscii = port.nonAsciiPathProblem(root, { portable: Boolean(portableRoot),
      folder: portableRoot || path.dirname(config.installRoot || original) });
    if (nonAscii) {
      log(nonAscii.message);
      throw new Error(nonAscii.message);
    }
    if (!hdVisualsReady(root, settings)) await installTextures(root);
    // A game whose build reads main.dol needs it on every system (games.js needsMainDol; neither does now).
    if (chosen.needsMainDol) {
      try { port.placeMainDol(root, rom, chosen.id); }
      catch (error) { throw new Error(`Could not copy main.dol from your ${chosen.name} disc, which the build needs: ${error.message}`); }
    } else if (process.platform === 'win32') {
      // Only the icon needs it, so a build without it goes on without one.
      try { port.placeMainDol(root, rom, chosen.id); }
      catch (error) { log(`Could not copy main.dol from your disc for the game's icon: ${error.message}`); }
    }
    const env = await withBuildCaches(toolEnv({ ...process.env, NINJA_STATUS: '[%f/%t] ' }), root);
    // Fewer jobs than cores when memory is short (port.buildJobs); JOBS set by the player is kept.
    if (!env.JOBS) {
      const cores = os.cpus().length, jobs = port.buildJobs(cores, os.totalmem());
      env.JOBS = String(jobs);
      if (jobs < cores) log(`Building with ${jobs} jobs at once instead of ${cores}, as this computer has ${(os.totalmem() / 1024 ** 3).toFixed(1)} GB of memory.`);
    }
    const compile = buildEnv => {
      const cmd = port.buildCommand(root, process.platform, buildEnv, chosen.id);
      return game.buildSafely(root, saveDirectory,
        // A build that fails because antivirus deleted or blocked a tool says so instead of the compiler's error.
        () => launch(cmd.command, cmd.args, { cwd: cmd.cwd, env: cmd.env, ...(cmd.argv0 ? { argv0: cmd.argv0 } : {}) }, `Build ${chosen.name}`)
          .catch(error => {
            const userData = app.getPath('userData');
            throw hintedError(error) || buildTools.deletedToolsError(userData) || buildTools.blockedToolError(userData, error.output) || error;
          }),
        { source, toolFolder: toolsStatus().mode === 'own' ? null : buildTools.rootFor(app.getPath('userData')) });
    };
    // Build again with fewer jobs after crashes. Recreate the command each time so the Windows host compiler
    // pool gets the new job count too. The compiler cache can reuse work across attempts.
    const steady = { jobs: Number(env.JOBS) || 2, failures: [] };
    const compileSteadily = buildEnv => buildTools.buildSteadily(jobs => compile({ ...buildEnv, JOBS: String(jobs) }), steady,
      { stopped: wasStopped, toolsMissing: () => Boolean(buildTools.missingTools(app.getPath('userData'))?.length), log, dllRetries: DLL_INIT_RETRIES,
        repairTools: repairBuildTools, folder: buildToolsFolder() });
    const startedAt = Date.now();
    try { result = await compileSteadily(env); }
    catch (error) {
      // A failed build through the caches is tried once more without them, unless the player stopped it, the build
      // tools lost files, or the drive is full or Windows won't let them fork (which fail the same way again).
      if (!env.COLO_UNIT_CACHE || wasStopped(startedAt) || error.blockedTool || error.buildHint || buildTools.missingTools(app.getPath('userData'))?.length) throw error;
      log('The build failed with the compiler cache. Building again without it…');
      result = await compileSteadily(compilerCache.withoutCaches(env));
      // Through without the caches: something the units' cache gave the build was damaged, and would break the next
      // build the same way, so it starts again empty (ccache checks its own files).
      if (!('COLO_UNIT_CACHE' in process.env)) {
        await compilerCache.clearUnits(app.getPath('userData')).catch(error => log(`Could not empty the compiler cache: ${error.message}`));
        log('The build got through without the compiler cache, so the cache of compiled game code starts again empty: something in it was damaged.');
      }
    }
    if (buildTools.builtUnsteadily(steady)) log(`The build finished with ${steady.jobs === 1 ? 'one job at a time' : `${steady.jobs} jobs at once`} ` +
      `after stopping partway ${steady.failures.length === 1 ? 'once' : `${steady.failures.length} times`}.`);
    // Preferences switch only after a successful build. Closing the app or a
    // failed download/build leaves the last installation selected and playable.
    const earlier = { ...config };
    config = { ...config, repo: root, installRoot: config.installRoot || original, completedSetup: true,
      previousInstall: root !== original && binaryReady(original)
        ? { repo: original, settings, rom } : config.previousInstall };
    try { saveConfig(); }
    catch (error) { config = earlier; throw error; }
  } catch (error) {
    try { game.restoreUserFiles(moved); }
    catch (restoreError) { log(`Could not move the HD textures back: ${restoreError.message}`); }
    throw error;
  }
  log(`Game ${source.version} is ready. Your saved games stay in the same folder.`);
  await removeOldVersions();
  await removeOldBuildTools();
  await compilerCache.trim(app.getPath('userData')).catch(error => log(`Could not trim the compiler cache: ${error.message}`));
  return result;
}

// What every game version's build shares (compiler-cache.js). A player's own COLO_UNIT_CACHE (empty for none) is used
// instead. Without ccache the renderer compiles as before; the game's own units need nothing downloaded.
async function withBuildCaches(env, root) {
  if ('COLO_UNIT_CACHE' in process.env) return env;
  const userData = app.getPath('userData');
  // An entry no build could have written would be put in this build as it is (compiler-cache.js removeDamagedUnits).
  try {
    const removed = await compilerCache.removeDamagedUnits(userData);
    if (removed) log(`Removed ${removed === 1 ? 'a damaged file' : `${removed} damaged files`} from the compiler cache.`);
  } catch (error) { log(`Could not check the compiler cache: ${error.message}`); }
  try { return compilerCache.environment(env, await compilerCache.prepare(userData, { log }), { userData, root }); }
  catch (error) {
    log(`Building the renderer without the compiler cache: ${error.message}.`);
    return compilerCache.environment(env, null, { userData, root });
  }
}

async function removeOldBuildTools() {
  const keep = [];
  let unknown = false;
  // Every game's builds keep the tools they were made with.
  for (const [id, fields] of Object.entries(games.allFields(config))) for (const root of [fields.repo, fields.previousInstall?.repo].filter(Boolean)) {
    if (!fs.existsSync(binaryOf(root, id))) continue;
    const tools = game.toolRoot(root, undefined, id);
    if (tools) keep.push(tools);
    else unknown = true;
  }
  const removed = await buildTools.pruneToolsets(app.getPath('userData'), keep, { leftoversOnly: unknown,
    onError: (error, item) => log(`Could not remove old build tools ${item}: ${error.message}`) });
  if (removed.length) log(`Removed ${removed.length === 1 ? 'old build tools' : `${removed.length} old build tool folders`} ` +
    'that no game version uses any more, to free up disk space.');
}

// Every disc, ROM and other file of their own the player chose (the Battle Revolution disc, the 3DS ROM, the Bonus
// Disc, the GBA BIOS, Game Paks and saves, the e-Reader cards' folder): a game version holding one isn't removed, and
// Free up space leaves them. A disc or ROM in an old version is kept even when it isn't one of these (keep-roms.js).
function playerFiles(every = games.allFields(config)) {
  const gba = gbaLink.normalize(config.gba);
  return [...Object.values(every).flatMap(fields => [fields.rom, fields.previousInstall?.rom]), config.pbrDisc, config.usumRom,
    config.bonusDisc, config.ecardFolder, gba.bios, ...Object.values(gba.sockets).flatMap(entry => [entry.rom, entry.save])].filter(Boolean);
}

// The discs, ROMs and other files of the player's that cleanup left where they were, said once a run.
const keptRomsLogged = new Set();
function logKeptRom(file) {
  if (keptRomsLogged.has(file)) return;
  keptRomsLogged.add(file);
  log(`Left ${file} where it is: the launcher never deletes your game discs, ROMs or the files you chose.`);
}

// Keep the current and previous game versions; older ones, the first install
// once two updates replaced it, and the builds a rebuild replaced or left
// unfinished only take up space.
async function removeOldVersions(shouldStop) {
  const every = games.allFields(config);
  // Each game's discs and folders are safe from the other's cleanup.
  const protect = [...games.ids().flatMap(id => saves.listSlots(process.env, process.platform, id).map(item => item.directory)), ...playerFiles(every), ...Object.values(every).map(fields => fields.repo)];
  for (const [id, fields] of Object.entries(every)) {
    if (shouldStop?.()) break;
    await removeOldGameVersions(id, fields, protect, shouldStop);
  }
}

async function removeOldGameVersions(id, fields, protect, shouldStop) {
  if (!fields.installRoot || !binaryReady(fields.repo, id)) return;
  const kept = [fields.repo, fields.previousInstall?.repo];
  const guarded = protect.filter(item => item && !kept.includes(item));
  const failed = what => (error, folder) => log(['EBUSY', 'EPERM', 'EACCES'].includes(error.code) && error.path
    ? `Could not remove all of ${what} ${folder}: another program has ` +
      `${path.basename(error.path)} open. The launcher tries again the next time it starts.`
    : `Could not remove ${what} ${folder}: ${error.message}`);
  const removed = await game.pruneSnapshots(fields.installRoot, kept,
    guarded, failed('old game version'), shouldStop, logKeptRom);
  if (removed.length) log(`Removed ${removed.length} old game version${removed.length === 1 ? '' : 's'} to free up disk space.`);
  let builds = 0;
  for (const root of kept.filter(Boolean)) {
    if (shouldStop?.()) break;
    builds += (await game.pruneBuildLeftovers(root, guarded, failed('old game build'), shouldStop, logKeptRom)).length;
  }
  if (builds) log(`Removed ${builds} replaced or unfinished game build${builds === 1 ? '' : 's'} to free up disk space.`);
}

// At startup old game versions are removed beside the window rather than as a
// task: on Windows that can take minutes, and Play or Update & play would have
// to wait for it. A task stops it after the file it is on (exclusive); the rest
// goes after the next update or start.
let removingOldVersions = null;
function removeOldVersionsInBackground() {
  const job = { stop: false };
  job.done = removeOldVersions(() => job.stop)
    .catch(error => log(`Could not remove old game versions: ${error.message}`))
    .finally(() => { if (removingOldVersions === job) removingOldVersions = null; });
  removingOldVersions = job;
}

async function setupGame() {
  requireRepo();
  port.validateRom(config.rom, config.game);
  if (!game.isCurrent(config.repo, currentSource())) await build();
  else if (!hdVisualsReady(config.repo, config.settings)) await installTextures();
  await ensureModelAssets();
  await ensureModelTextures();
  return state();
}

// The Play menu's Update only / Prepare only: everything Play would do first, then stay in the launcher.
// A chosen game source moves to its newest commit first, as Update game does.
async function prepareGame() {
  requireRepo();
  port.validateRom(config.rom, config.game);
  if (config.gameSource) {
    await ensureBuildTools();
    await refreshGameSource();
  }
  return setupGame();
}

// Changed keys go to a file of the launcher's own, so a bindings.txt kept by hand in the game folder is left alone.
function bindingsEnvironment(settings) {
  if (!Object.keys(settings.keyBindings || {}).length && !Object.keys(settings.padBindings || {}).length) return {};
  const file = path.join(app.getPath('userData'), 'bindings.txt');
  fs.writeFileSync(file, bindings.fileText(settings.keyBindings, settings.padBindings));
  return { COLO_BINDINGS: file };
}

// The button prompt pictures the renderer drew (src/prompts.js), one PNG per style.
function promptDirectory() { return path.join(app.getPath('userData'), 'prompts'); }

function customTextureDirectory() { return port.customTextureDirectory(app.getPath('userData')); }

// --- Pokémon packs (src/pokemon-packs.js): read from their folder for each play and for the Pokédex.
function pokemonPacksDirectory() { return pokemonPacks.packsDirectory(app.getPath('userData')); }
// The chosen game's custom soundtrack (soundtrack.js): <userData>/mods/music/<game>.
function soundtrackDirectory(game = config.game) { return soundtrack.directory(app.getPath('userData'), games.normalizeId(game)); }

let packTables = null;   // { rom, tables }: what the disc has, read once for each disc

// The Fairy type, where the setting asks for it and the game has it (onlineFeatures: a game from before it would be given
// moves of a type it hasn't). An online room's rules are its own.
function fairyTypeReady() {
  try { return Boolean(config.repo && onlineFeatures(config.repo).fairy); } catch { return false; }
}
function mechanicsReady() {
  try { return Boolean(config.repo && onlineFeatures(config.repo).mechanics); } catch { return false; }
}
// ...and generation 6's mechanics, where the game has them (a game from before them plays Platinum's rules for X and
// Y's, with none of the mechanics turned on or off)
function withFairyType(settings) {
  if (!settings) return settings;
  let out = settings;
  if (out.fairyType && !fairyTypeReady()) out = { ...out, fairyType: false };
  const changed = out.mechanicChanges && Object.keys(out.mechanicChanges).length;
  if ((Number(out.battleRules) >= 6 || changed) && !mechanicsReady()) {
    const sixth = Number(out.battleRules) >= 6;
    out = { ...out, battleRules: sixth ? 4 : out.battleRules, mechanicChanges: {}, fairyType: Boolean(out.fairyType || (sixth && fairyTypeReady())) };
  }
  return out;
}
// Share the generated rows and body sprites between the Pokédex, party and editor.
// Never cache custom packs or a save slot's registry. Asset conversion invalidates the preview.
let previewCache = null, modelRevision = 0;
function clearModelPreviews() {
  previewCache = null;
  generationDexCache.clear();
}

// Both converters finish one Pokémon at a time. Even a failed or stopped run can replace a
// model without changing the number made. Discard older worker results and refresh open pages too.
async function runModelConverter(command, label) {
  try { await runToolScript(command, label); }
  finally {
    clearModelPreviews();
    modelRevision++;
  }
}

function previewKey(rom, settings, looks) {
  return JSON.stringify([rom, generations.normalize(settings), looks.sources, looks.ownSource,
    looks.modelsDirectories, looks.ownDirectory, looks.formsDirectory, looks.dollImages?.body?.toString('base64')]);
}

// The packs in their folder, and the later generations' Pokémon, moves and rules the settings ask for.
// respectBinary: when writing for a launch, clamp to what the installed game binary supports; the Pokédex passes false
// so it always reflects the player's current settings even before the next build/update.
// listing: for a list of them (the Pokédex's), which leaves out the later generations' game sprites and box icons
// (pokemonPacks.ownLooks): what's read this way can't be written into the game's files.
function readPokemonPacks(rom, settings = config.settings, { respectBinary = true, listing = false, preview = null } = {}) {
  if (packTables?.rom !== rom) packTables = { rom, tables: pokemonPacks.readGameTables(rom) };
  if (respectBinary) settings = withFairyType(settings);
  const { tables } = packTables;
  const looks = { ...modelLooks(settings), listing: listing || Boolean(preview), bodyOnly: Boolean(preview) };
  const key = preview && previewKey(rom, settings, looks);
  let generated = key && previewCache?.key === key ? previewCache : null;
  if (!generated) {
    const built = generations.build(tables, settings);
    generated = { key, built, fromGenerations: pokemonPacks.generationPokemon(tables, built, looks) };
    if (preview) previewCache = generated;
  }
  const { built, fromGenerations } = generated;
  // packs' Pokémon are read against all seven generations': the Fairy type, and the later generations' Pokémon, moves
  // and abilities, where the settings give the game them (pokemonPacks.packTables)
  const forPacks = pokemonPacks.packTables(tables, built, fromGenerations.pokemon, looks);
  const packs = fs.existsSync(pokemonPacksDirectory())
    ? pokemonPacks.loadPacks(pokemonPacksDirectory(), forPacks, pokemonPacks.readRegistry(currentSaveDirectory()), { preview: Boolean(preview) })
    : { pokemon: [], problems: [], registry: { ids: {} }, registryChanged: false, missing: [] };
  // the game's own Pokémon as the generation has them (its level-up moves, and evolutions into its Pokémon), and with the
  // packs' evolutions into theirs ("evolvesFrom")
  const generationPokemon = preview === 'pokedex' ? pokemonPacks.previewEvolutionRows(fromGenerations.pokemon, packs.pokemon) : fromGenerations.pokemon;
  const own = preview === 'save' ? { rows: [], problems: [] } : pokemonPacks.ownRows(tables, built, generationPokemon, packs.pokemon);
  return { tables, packTables: forPacks, ...packs, built, generationPokemon, ownRows: own.rows,
    problems: [...packs.problems, ...fromGenerations.problems, ...own.problems] };
}

const packLabel = problem => `${problem.pack}${problem.entry ? `/${problem.entry}` : ''}`;

// The Pokédex's Make a pack: one of the game's Pokémon as a pack of its own in the packs folder, to change from there.
// Its pokemon.json gives every field the game has for it (pokemonPacks.exportSpec), so as it is it plays just as its
// base does; its model and sprites from the disc wait in originals/, which the game doesn't read, until moved up beside
// it. Each goes in a new folder, <name>-copy, -copy-2 and on. Gives { key, name, folder }.
const ORIGINALS = 'originals', OWN_LAST_NATIONAL = 386;
function makePokemonPack(national) {
  requireFeature('pokemonPacks', 'Pokémon packs');
  if (!Number.isInteger(national)) throw new Error('Choose one of the game\'s Pokémon to make a pack of.');
  const rom = packsDisc(port.validateRom(config.rom, config.game), 'A pack is made');
  if (packTables?.rom !== rom) packTables = { rom, tables: pokemonPacks.readGameTables(rom) };
  // a later generation's Pokémon (past the disc's 386): as the Pokédex lists it, with the model, sprites and cry made for it
  const later = national > OWN_LAST_NATIONAL;
  let spec, looks = {};
  if (later) {
    const read = readPokemonPacks(rom, config.settings, { respectBinary: false, listing: true });
    spec = pokemonPacks.exportSpec(read.packTables, national);
    const species = read.packTables.species.find(each => each.looks && each.national === national) || read.packTables.later.makeSpecies(national);
    const own = species?.looks?.doll ? null : species?.looks;
    const file = value => { try { return typeof value === 'string' ? fs.readFileSync(value) : value || null; } catch { return null; } };
    if (own) looks = { model: file(own.assets?.model), modelShiny: file(own.assets?.modelShiny), body: own.images?.body, bodyShiny: own.images?.bodyShiny,
      face: own.images?.face, faceShiny: own.images?.faceShiny, cry: file(own.cry?.wav || own.cry?.file) };
  } else spec = pokemonPacks.exportSpec(packTables.tables, national);
  const stem = spec.name.toLowerCase().replace(/♀/g, '-f').replace(/♂/g, '-m').replace(/é/g, 'e').replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '') || `pokemon-${national}`;
  const root = pokemonPacksDirectory();
  let pack = `${stem}-copy`;
  for (let n = 2; fs.existsSync(path.join(root, pack)); n++) pack = `${stem}-copy-${n}`;
  if (!pokemonPacks.FOLDER.test(pack)) throw new Error(`${spec.name} can't be made into a pack folder.`);
  if (!later) try { looks = pokedexNames.discLooks(rom, national); } catch (error) { log(`Make a pack: ${spec.name}'s model and sprites couldn't be read from the disc (${error.message}).`); }
  const folder = path.join(root, pack, stem), originals = path.join(folder, ORIGINALS);
  fs.mkdirSync(folder, { recursive: true });
  fs.writeFileSync(path.join(root, pack, pokemonPacks.PACK_FILE), `${pokemonPacks.formatJson({ name: `${spec.name} (copy)`, author: '', credits: '' })}\n`);
  fs.writeFileSync(path.join(folder, pokemonPacks.ENTRY_FILE), `${pokemonPacks.formatJson(spec)}\n`);
  const files = Object.entries(looks).filter(([asset, data]) => pokemonPacks.FILES[asset] && data);
  if (files.length) {
    fs.mkdirSync(originals, { recursive: true });
    for (const [asset, data] of files) fs.writeFileSync(path.join(originals, pokemonPacks.FILES[asset]), data);
    fs.writeFileSync(path.join(originals, 'README.txt'), [
      later ? `${spec.name}'s own model, sprites and cry, as the launcher made them for it.` : `${spec.name}'s own model and sprites, from your Pokémon Colosseum disc.`,
      '',
      'The game doesn\'t read this folder. To start your own from one of these files, change it and move it up a folder,',
      'beside pokemon.json. Without its own model, sprites or cry, the Pokémon looks and sounds as its base does.',
      '',
      'docs/pokemon-packs.md in the launcher\'s source has the whole guide.', ''].join('\n'));
  }
  log(`Made a pack of ${spec.name} in the packs folder: ${pack}/${stem}. Change its pokemon.json, then press Reload in the Pokédex.`);
  shell.openPath(folder);
  return { key: `pack:${pack}/${stem}`, name: spec.name, folder: `${pack}/${stem}` };
}

// --- Battle Revolution assets (the game's tools/pbr2pkx): the player's own Battle Revolution disc, made into models,
// icons and cries for the later generations' Pokémon, which then look and sound as they do there instead of as a
// stand-in.
function pbrWork() { return path.join(app.getPath('userData'), 'battle-revolution'); }
// The last disc file chosen, and what the check found ({ ok, warning, file, message, at }): the renderer shows it in a banner
let pbrDiscChoice = null;
// What is wrong with the disc kept in the settings (one chosen before the launcher checked them), or '' when nothing
// is; read again only when the file changes
let pbrDiscProblemCache = null;
function pbrDiscProblem() {
  const file = config.pbrDisc;
  if (!file) return '';
  let stat;
  try { stat = fs.statSync(file); } catch { return ''; }   // not there: discFound says so
  const key = `${file}\0${stat.size}\0${stat.mtimeMs}`;
  if (pbrDiscProblemCache?.key !== key) {
    let problem = '';
    try { pbrDisc.validate(file); } catch (error) { problem = error.message; }
    pbrDiscProblemCache = { key, problem };
  }
  return pbrDiscProblemCache.problem;
}
function pbrModels() { return path.join(pbrWork(), 'models'); }

// --- Where each range of Pokémon's models comes from (Settings → Later generations → Pokémon models: src/model-sources.js), as it
// plays now: the game's own Pokémon (as on the disc, or the player's Battle Revolution or 3DS models of them, where the
// game can show them), Generation 4's and Generations 5 to 7's. A Pokémon whose source's model isn't made is Substitute's
// doll (pokemonPacks.dollLooks).
function pbrDiscReady() { return Boolean(config.pbrDisc && fs.existsSync(config.pbrDisc) && !pbrDiscProblem()); }
function usumRomReady() { return Boolean(config.usumRom && fs.existsSync(config.usumRom) && !usumRomProblem()); }
function modelSources(settings = config.settings) {
  return modelSourcesLib.resolve(settings, { pbr: pbrDiscReady(), usum: usumRomReady(), ownLooks: Boolean(config.repo && port.playsOwnModels(config.repo)) });
}
// a source's models folder (none for the doll, or the game's own)
function sourceModels(source) { return source === 'pbr' ? pbrModels() : source === '3ds' ? usumModels() : null; }
// The Substitute doll's pictures, rendered from its model on the player's disc by the launcher's page (doll-icons.js)
// and kept for each game: { face, body } PNGs, each null until rendered
function dollIconsFolder() { return path.join(app.getPath('userData'), 'substitute-doll', config.game); }
function dollImages() {
  const read = name => { try { return fs.readFileSync(path.join(dollIconsFolder(), name)); } catch { return null; } };
  return { face: read('face.png'), body: read('body.png') };
}
const dollIconsReady = () => ['face.png', 'body.png'].every(name => fs.existsSync(path.join(dollIconsFolder(), name)));
// The looks pokemonPacks.generationPokemon gives the later generations' Pokémon: each generation's source and folder, the
// 3DS forms, the game's own Pokémon's (for a form of one of them), and the doll's pictures
function modelLooks(settings = config.settings) {
  const sources = modelSources(settings), each = [4, 5, 6, 7], dolls = dollImages();
  if (!supports('pbrAssets')) return { sources: Object.fromEntries(each.map(n => [n, 'substitute'])), modelsDirectories: {}, dollImages: dolls };
  return { sources: Object.fromEntries(each.map(n => [n, sources[n]])), modelsDirectories: Object.fromEntries(each.map(n => [n, sourceModels(sources[n])])),
    formsDirectory: usumModels(), ownDirectory: sourceModels(sources.own), ownSource: sources.own, dollImages: dolls };
}
// The National Pokédex numbers a source's models are wanted for: the generations turned on whose source it is, and the
// game's own where it's theirs
function sourceWanted(source, settings = config.settings) {
  const ranges = Object.fromEntries((settings.generationPokemon || []).map(generation => [generation, generations.load(generation).newSpecies]));
  return modelSourcesLib.wanted(modelSources(settings), source, settings.generationPokemon || [], ranges);
}
// Whether the game's own Pokémon get Battle Revolution models: the Pokémon models choice is theirs, and the game shows
// them (an older game skips them, so they aren't made for it)
function pbrReplacing(settings = config.settings) { return modelSources(settings).own === 'pbr'; }
// the game's own Pokémon with models of the player's (Battle Revolution's or the 3DS games')
function ownModelsOn(settings = config.settings) { return ['pbr', '3ds'].includes(modelSources(settings).own); }
// The National Pokédex numbers a Battle Revolution model is wanted for (it has the Pokémon to Arceus)
const PBR_LAST_NATIONAL = 493;
function pbrWanted(settings = config.settings) { return sourceWanted('pbr', settings).filter(n => n <= PBR_LAST_NATIONAL); }
// The game's own Pokémon's models made so far from the source chosen for them, for the game's file (its LOOK chunk); []
// with them as on the disc
function ownModelLooks(tables) {
  const folder = ownModelsOn() ? sourceModels(modelSources().own) : null;
  return folder ? pokemonPacks.ownModels(tables, folder) : [];
}
// Made: a model of it is there, no fix to the converter since has changed it (those count once they're made
// again), and its cry is there, where the game makes cries (noCry: those with a model and no cry yet)
function pbrState() {
  const wanted = pbrWanted(), present = wanted.filter(n => fs.existsSync(path.join(pbrModels(), String(n), pokemonPacks.FILES.model)));
  const outdated = config.repo ? port.pbrOutdated(config.repo, pbrModels(), present) : new Set();
  const cries = Boolean(config.repo && port.pbrMakesCries(config.repo));
  const noCry = cries ? present.filter(n => !outdated.has(n) && !fs.existsSync(path.join(pbrModels(), String(n), pokemonPacks.FILES.cry))).length : 0;
  return { disc: config.pbrDisc || null, discFound: Boolean(config.pbrDisc && fs.existsSync(config.pbrDisc)),
    discProblem: pbrDiscProblem(), choice: pbrDiscChoice,
    wanted: wanted.length, made: present.length - outdated.size - noCry, outdated: outdated.size, noCry, cries,
    textures: { installed: port.pbrTexturesInstalled(pbrWork()), size: port.PBR_TEXTURE_PACK.size, wanted: pbrTexturesWanted() },
    supported: Boolean(config.repo && fs.existsSync(port.pbrModelsScript(config.repo))),
    // Replace all models: chosen, and whether the game can show them (else the switch asks for an update)
    replaceAll: pbrReplacing(), ownModels: Boolean(config.repo && port.playsOwnModels(config.repo)),
    // what the switch adds, and what's made without it, for its warning of how much longer making them takes
    ownCount: pokemonPacks.OWN_NATIONALS.length, generationCount: pbrWanted({ ...config.settings, ownModels: 'original' }).length,
    generation4Count: generations.load(4).newSpecies[1] - generations.load(4).newSpecies[0] + 1 };
}
async function makePbrModels() {
  requireFeature('pbrAssets', 'Battle Revolution assets');
  const root = requireRepo(), wanted = pbrWanted();
  if (!config.pbrDisc || !fs.existsSync(config.pbrDisc)) throw new Error('Choose your Pokémon Battle Revolution disc file first.');
  const problem = pbrDiscProblem();
  if (problem) throw new Error(`Your Battle Revolution disc can't be used: ${problem}`);
  if (!wanted.length) throw new Error('Turn on Generation 4 Pokémon or Replace all models first: their models and cries are what this makes.');
  if (!fs.existsSync(port.pbrModelsScript(root))) throw new Error('This version of the game can\'t make Battle Revolution assets yet. Update it from the Play page.');
  await ensureBuildTools();
  let gamecube = null;   // the game's own disc, for the Pokémon's particles: without it they're made with none
  try { gamecube = port.validateRom(config.rom, config.game); } catch (_) { /* not chosen yet */ }
  await runModelConverter(() => port.pbrModelsCommand(root, config.pbrDisc, pbrWork(), wanted, process.platform, toolEnv(), gamecube), 'Make Battle Revolution assets');
  const { made } = pbrState();
  log(`Battle Revolution assets: ${made} of ${wanted.length} Pokémon made. They show in the Pokédex, and in your next game.`);
  ensureWalks();
  await ensureModelTextures();
  return state();
}

// --- Nintendo 3DS assets (scripts/3ds2pkx): the player's own decrypted Ultra Sun / Ultra Moon / Sun / Moon .3ds ROM,
// made into GameCube models, icons and cries for Generation 5 and Generation 6 Pokémon.
function usumWork() { return path.join(app.getPath('userData'), 'usum-models'); }
let usumRomChoice = null;
let usumRomProblemCache = null;
function usumRomProblem() {
  const file = config.usumRom;
  if (!file) return '';
  let stat;
  try { stat = fs.statSync(file); } catch { return ''; }
  const key = `${file}\0${stat.size}\0${stat.mtimeMs}`;
  if (usumRomProblemCache?.key !== key) {
    let problem = '', rom = null;
    try { rom = usumRom.validate(file); } catch (error) { problem = error.message; }
    usumRomProblemCache = { key, problem, last: usumRom.lastSpecies(rom) };
  }
  return usumRomProblemCache.problem;
}
function usumModels() { return path.join(usumWork(), 'models'); }
// The National Pokédex numbers a 3DS model is wanted for: the generations whose source it is (Generations 5 to 7, and
// Generation 4 where chosen), and the game's own where 3DS is theirs
// (only those the chosen ROM has: Sun and Moon stop at #802, usumRomLast)
function usumWanted(settings = config.settings) { const last = usumRomLast(); return sourceWanted('3ds', settings).filter(n => n <= last); }
function usumRomLast() {
  if (!config.usumRom || !fs.existsSync(config.usumRom) || usumRomProblem()) return usumRom.LAST_SPECIES.ultra;
  return usumRomProblemCache.last;
}
function usumState() {
  const wanted = usumWanted(), present = wanted.filter(n => fs.existsSync(path.join(usumModels(), String(n), pokemonPacks.FILES.model)));
  // (a Sun or Moon ROM's: also what only that ROM's text made wrong, remade.json's sunMoon)
  const sunMoon = { sunMoon: usumRomLast() === usumRom.LAST_SPECIES.sunMoon };
  const outdated = port.usumOutdated(usumModels(), present, sunMoon);
  const noCry = present.filter(n => !outdated.has(n) && !fs.existsSync(path.join(usumModels(), String(n), pokemonPacks.FILES.cry))).length;
  // the game's own Pokémon's forms (their folders hold only forms/: Alolan Exeggutor's, Primal Kyogre's) that a newer
  // converter changed: made again with the rest (make_models.py makes every form below 494), which a change to only
  // those never started before
  const formsOnly = Array.from({ length: modelSourcesLib.GEN4_LAST }, (_, i) => i + 1).filter(n => !present.includes(n)
    && fs.existsSync(path.join(usumModels(), String(n), 'forms', 'forms.json')));
  const outdatedForms = port.usumOutdated(usumModels(), formsOnly, sunMoon).size;
  return { rom: config.usumRom || null, romFound: Boolean(config.usumRom && fs.existsSync(config.usumRom)),
    romProblem: usumRomProblem(), choice: usumRomChoice,
    wanted: wanted.length, made: present.length - outdated.size - noCry, outdated: outdated.size, noCry, outdatedForms, cries: true,
    megaEffect: Boolean(port.megaEffectFile(usumModels())),
    textures: { installed: usumTexturesInstalled(), size: port.USUM_TEXTURE_PACK.size, wanted: usumTexturesWanted() },
    supported: fs.existsSync(port.usumModelsScript()) };
}
async function makeUsumModels() {
  requireFeature('pbrAssets', '3DS Pokémon assets');
  const wanted = usumWanted();
  if (!config.usumRom || !fs.existsSync(config.usumRom)) throw new Error('Choose your decrypted 3DS Pokémon ROM file first.');
  const problem = usumRomProblem();
  if (problem) throw new Error(`Your 3DS Pokémon ROM can't be used: ${problem}`);
  if (!wanted.length) throw new Error('Turn on Generation 5 and 6 Pokémon first: their models, icons and cries are what this makes.');
  if (!fs.existsSync(port.usumModelsScript())) throw new Error('The 3DS model converter scripts are missing from this launcher build.');
  await ensureBuildTools();
  await runModelConverter(() => port.usumModelsCommand(config.usumRom, usumWork(), wanted, process.platform, toolEnv()), 'Make 3DS Pokémon assets');
  const { made } = usumState();
  log(`3DS Pokémon assets: ${made} of ${wanted.length} Pokémon made. They show in the Pokédex, and in your next game.`);
  ensureWalks();
  await ensureModelTextures();
  return state();
}

// 3DS HD textures (usum-texture-pack.json), as the Battle Revolution ones below: wanted when HD textures are on and a
// Generation 5 or 6 Pokémon has its 3DS model, read once they're downloaded (usumTextureFolder: the folder, or null).
function usumTexturesWanted(settings = config.settings) { return supports('pbrAssets') && Boolean(settings.textures) && anyModelMade(usumModels(), usumWanted(settings)); }
function usumTexturesInstalled() { return port.pbrTexturesInstalled(usumWork(), port.USUM_TEXTURE_PACK); }
function usumTextureFolder(settings = config.settings) {
  return usumTexturesWanted(settings) && usumTexturesInstalled() ? port.pbrTextureFolder(usumWork(), port.USUM_TEXTURE_PACK) : null;
}
async function installUsumTextures() {
  requireFeature('pbrAssets', '3DS Pokémon assets');
  if (!usumTexturesWanted()) return state();
  if (usumTexturesInstalled()) { log('3DS HD textures are already installed.'); return state(); }
  await ensureBuildTools();
  await runToolScript(() => port.pbrTextureCommand(usumWork(), process.platform, toolEnv(), port.USUM_TEXTURE_PACK), 'Install 3DS HD textures');
  if (!usumTexturesInstalled()) throw new Error('The texture installer finished without the 3DS HD textures.');
  log('3DS HD textures are ready: your Generation 5 and 6 Pokémon show them in the Pokédex and your next game.');
  return state();
}

// The Pokémon models' HD textures follow the one HD textures switch (Settings → Graphics): a pack is wanted when that's
// on and at least one of its models is made, since it changes nothing on a stand-in.
function anyModelMade(models, wanted) { return wanted.some(n => fs.existsSync(path.join(models, String(n), pokemonPacks.FILES.model))); }
// Battle Revolution HD textures (port.js pbrTexturesInstalled): wanted when HD textures are on and a Pokémon has its
// Battle Revolution model; the game and the Pokédex read them once they're downloaded (pbrTextureFolder: the folder, or null).
function pbrTexturesWanted(settings = config.settings) { return supports('pbrAssets') && Boolean(settings.textures) && anyModelMade(pbrModels(), pbrWanted(settings)); }
function pbrTextureFolder(settings = config.settings) {
  return pbrTexturesWanted(settings) && port.pbrTexturesInstalled(pbrWork()) ? port.pbrTextureFolder(pbrWork()) : null;
}
function pbrTexturesMissing() { return pbrTexturesWanted() && !port.pbrTexturesInstalled(pbrWork()); }
async function installPbrTextures() {
  requireFeature('pbrAssets', 'Battle Revolution assets');
  if (!pbrTexturesWanted()) return state();
  if (port.pbrTexturesInstalled(pbrWork())) { log('Battle Revolution HD textures are already installed.'); return state(); }
  await ensureBuildTools();
  await runToolScript(() => port.pbrTextureCommand(pbrWork(), process.platform, toolEnv()), 'Install Battle Revolution HD textures');
  if (!port.pbrTexturesInstalled(pbrWork())) throw new Error('The texture installer finished without the Battle Revolution HD textures.');
  log('Battle Revolution HD textures are ready: your Generation 4 Pokémon show them in the Pokédex and your next game.');
  return state();
}
// Before playing, and once models are made, the Battle Revolution and 3DS HD textures: a download that fails doesn't
// stop the game, which shows the models' own textures until it's done.
async function ensureModelTextures() {
  if (!supports('pbrAssets')) return;
  if (pbrTexturesMissing()) {
    try { await installPbrTextures(); }
    catch (error) { log(`Battle Revolution HD textures couldn't be installed (${error.message}); the game shows the models' own textures. The launcher tries again the next time you play.`); }
  }
  if (usumTexturesWanted() && !usumTexturesInstalled()) {
    try { await installUsumTextures(); }
    catch (error) { log(`3DS HD textures couldn't be installed (${error.message}); the game shows the models' own textures. The launcher tries again the next time you play.`); }
  }
}
// Settings: HD textures turned on with the game's own pack already there, so the models' packs download now
async function installModelTextures() { await ensureModelTextures(); return state(); }

// With an update, the models a fix to the converter changed, the cries still missing and the Pokémon not made yet are
// made from the disc and ROM already chosen, as the game itself is built again: nobody has to press anything. Each
// state is tried once (a Pokémon that can't be made isn't tried again every time the game starts), and a failure
// doesn't stop the game: those Pokémon keep what they had.
const modelAssetsTried = { pbr: '', usum: '' };
async function ensureModelAssets() {
  if (!supports('pbrAssets')) return;
  const pbr = pbrState(), pbrKey = `${pbr.disc}\0${pbr.wanted}\0${pbr.made}\0${pbr.outdated}\0${pbr.noCry}`;
  if (pbr.supported && pbr.wanted > pbr.made && pbr.discFound && !pbr.discProblem && modelAssetsTried.pbr !== pbrKey) {
    modelAssetsTried.pbr = pbrKey;
    try { await makePbrModels(); }
    catch (error) { log(`Battle Revolution assets couldn't be made (${error.message}); those Pokémon stay as they were. Try again under Settings → Later generations.`); }
  }
  const usum = usumState(), usumKey = `${usum.rom}\0${usum.wanted}\0${usum.made}\0${usum.outdated}\0${usum.noCry}\0${usum.megaEffect}\0${usum.outdatedForms}`;
  // (and once for the Mega Evolution effect, which models made before it came don't have yet, and for forms a newer
  // converter changed)
  if (usum.supported && (usum.wanted > usum.made || (usum.wanted && (!usum.megaEffect || usum.outdatedForms))) && usum.romFound && !usum.romProblem && modelAssetsTried.usum !== usumKey) {
    modelAssetsTried.usum = usumKey;
    try { await makeUsumModels(); }
    catch (error) { log(`3DS Pokémon assets couldn't be made (${error.message}); those Pokémon stay as they were. Try again under Settings → Later generations.`); }
  }
}

// The bag's and shops' item pictures (the port's host/itemsprites.c): the 3DS ROM's item icons, made once before a
// story starts (play) when the ROM is chosen, whatever generations are on. Tried once a ROM; a failure doesn't stop the game,
// which then shows no pictures.
function itemIconsFolder() { return path.join(usumWork(), 'item-icons'); }
let itemIconsTried = '';
async function ensureItemIcons() {
  if (!supports('pbrAssets') || port.itemIconsReady(itemIconsFolder())) return;
  const rom = config.usumRom;
  if (!rom || !fs.existsSync(rom) || usumRomProblem() || itemIconsTried === rom || !fs.existsSync(port.itemIconsScript())) return;
  itemIconsTried = rom;
  try {
    await ensureBuildTools();
    await runToolScript(() => port.itemIconsCommand(rom, itemIconsFolder(), process.platform, toolEnv()), 'Make item pictures');
    if (!port.itemIconsReady(itemIconsFolder())) throw new Error('the converter finished without them');
    log('Item pictures are ready from your 3DS Pokémon ROM: the bag and shops show them in your next game.');
  } catch (error) { log(`Item pictures couldn't be made from your 3DS Pokémon ROM (${error.message}); the bag shows none.`); }
}

// --- The Pokémon's walks (src/walks.js): for the Pokémon that follows the player (COLO_POKEMON_WALKS), and the Pokédex's
// Walking and Running. The 3DS games' own come from the player's 3DS ROM, read with the build tools' Python in the
// background (walks.py, a minute or so, once); without one each Pokémon's is made up from its model. Every model the
// game may show has its walk made once, in the background too, and kept.
const walksFolder = () => path.join(app.getPath('userData'), 'pokemon-walks');
const walksFile = () => path.join(walksFolder(), 'pokemon-walks.bin');
const walkMotionsFile = () => path.join(usumWork(), 'walks.bin');
// what the ROM's walks were read from, to read them again from another
function usumRomStamp() {
  try { const { size, mtimeMs } = fs.statSync(config.usumRom); return `${WALK_MOTIONS_VERSION}\n${config.usumRom}\n${size}\n${mtimeMs}`; } catch { return null; }
}
function walkMotionsReady() {
  try { return usumRomReady() && fs.existsSync(walkMotionsFile()) && fs.readFileSync(`${walkMotionsFile()}.from`, 'utf8') === usumRomStamp(); } catch { return false; }
}
const canReadWalkMotions = () => usumRomReady() && fs.existsSync(port.walksScript()) && (process.platform !== 'win32' || toolsStatus().ready);
// `numbers`: only those Pokémon's
const walkReaders = new Set();
function readWalks(out, numbers = []) {
  const cmd = port.walksCommand(config.usumRom, out, process.platform, toolEnv());
  return new Promise((resolve, reject) => {
    const child = spawn(cmd.command, [...cmd.args, ...numbers.map(String)], { cwd: cmd.cwd, env: cmd.env, windowsHide: true, stdio: ['ignore', 'pipe', 'pipe'] });
    walkReaders.add(child);
    try { if (child.pid) os.setPriority(child.pid, 10); } catch { /* it reads them all the same */ }
    let said = '';
    child.stdout.on('data', data => {
      const at = /Read (\d+) of (\d+)/.exec(String(data));
      if (at && !numbers.length) tellWalks({ reading: true, done: Number(at[1]), total: Number(at[2]) });
    });
    child.stderr.on('data', data => { said = (said + data).slice(-600); });
    child.on('error', reject);
    child.on('close', code => {
      walkReaders.delete(child);
      if (code === 0 && fs.existsSync(out)) resolve(); else reject(new Error(said.trim().split('\n').pop() || `it stopped with code ${code}`));
    });
  });
}
let walkMotionsFailed = '';
async function ensureWalkMotions() {
  const from = usumRomStamp();
  if (walkMotionsReady() || !from || walkMotionsFailed === from || !canReadWalkMotions()) return;
  try {
    fs.mkdirSync(usumWork(), { recursive: true });
    await readWalks(walkMotionsFile());
    fs.writeFileSync(`${walkMotionsFile()}.from`, from);
    log('Pokémon walks: read every Pokémon\'s from your 3DS ROM.');
  } catch (error) {
    if (quitting) return;
    walkMotionsFailed = from;
    log(`Pokémon walks: your 3DS ROM's couldn't be read (${error.message}), so the launcher makes them up.`);
  }
}
// The file one Pokémon's 3DS walk is in, for the Pokédex: everyone's, or its own, read now; null with none
async function walkMotionsOf(national) {
  if (walkMotionsReady()) return walkMotionsFile();
  if (!national || !canReadWalkMotions()) return null;
  const folder = path.join(usumWork(), 'walks'), file = path.join(folder, `${national}-${WALK_MOTIONS_VERSION}.bin`);
  if (!fs.existsSync(file)) {
    fs.mkdirSync(folder, { recursive: true });
    try { await readWalks(file, [national]); } catch (error) { log(`Pokémon walks: #${national}'s couldn't be read from your 3DS ROM (${error.message}).`); return null; }
  }
  return file;
}

let walkWorker = null, walkRequest = 0, walkIdle = null;
const walkPending = new Map();
function askWalks(message, told = null) {
  if (!walkWorker) {
    const worker = walkWorker = new Worker(path.join(__dirname, 'walk-worker.js'));
    const fail = error => {
      if (walkWorker === worker) walkWorker = null;
      for (const { reject } of walkPending.values()) reject(error);
      walkPending.clear();
    };
    worker.on('message', ({ id, error, result, done, total }) => {
      const pending = walkPending.get(id);
      if (!pending) return;
      if (done !== undefined) { pending.told?.({ done, total }); return; }
      walkPending.delete(id);
      if (error) pending.reject(new Error(error)); else pending.resolve(result);
      // (let go of once nothing has wanted one for a minute)
      clearTimeout(walkIdle);
      walkIdle = setTimeout(() => { if (!walkPending.size) { walkWorker?.terminate(); walkWorker = null; } }, 60000);
      walkIdle.unref?.();
    });
    worker.on('error', fail);
    worker.on('exit', () => { if (walkPending.size && walkWorker === worker) fail(new Error('it stopped')); });
  }
  const id = ++walkRequest;
  return new Promise((resolve, reject) => {
    walkPending.set(id, { resolve, reject, told });
    walkWorker.postMessage({ id, ...message });
  });
}

// How far the walks are, for the switch's line: { reading, done, total }, or null when there is nothing left to make
let walksTold = null;
function tellWalks(status) {
  walksTold = status;
  broadcast('walks', status);
}

// Every model the game may show: the disc's, and those made from Battle Revolution's disc, the 3DS ROM and packs
function walkModels() {
  const rom = port.validateRom(config.rom, config.game), jobs = [], archives = new Set();
  const add = job => { if (fs.existsSync(job.file)) jobs.push(job); };
  for (const { national, forms } of pokedexData.list(rom)) for (const { id } of forms || []) {
    const archive = pokedexData.archive(rom, national, id);
    if (!archives.has(archive)) { archives.add(archive); jobs.push({ rom, archive, national }); }
  }
  for (const models of [pbrModels(), usumModels()]) {
    let names = [];
    try { names = fs.readdirSync(models).filter(name => /^\d+$/.test(name)); } catch { continue; }
    for (const name of names) {
      const folder = path.join(models, name), national = Number(name);
      add({ file: path.join(folder, pokemonPacks.FILES.model), national });
      add({ file: path.join(folder, pokemonPacks.FILES.femaleModel), national, female: true });
      add({ file: path.join(folder, pokemonPacks.FILES.formModel), national, form: 1 });
      for (const { id } of pokemonPacks.formLooks(folder)) {
        if (id.endsWith(':shiny')) continue;
        add({ file: pokemonPacks.formModelFile(folder, id), national, ...pokemonPacks.formNumber(folder, id) });
      }
    }
  }
  if (supports('pokemonPacks')) {
    try {
      const loaded = readPokemonPacks(packsDisc(rom, 'Pokémon packs are read'), config.settings, { respectBinary: false, listing: true });
      for (const each of loaded.pokemon) if (each.assets?.model) {
        const file = path.join(pokemonPacksDirectory(), each.pack, each.folder, pokemonPacks.FILES.model);
        add({ file, national: each.base?.national || 0 });
      }
    } catch { /* no packs to read */ }
  }
  return jobs;
}

let walksRun = null, walksAgain = false;
const activeWalkWorkers = new Set();
function ensureWalks() {
  if (!supports('follower') || !config.settings.pokemonFollow || !config.rom || !fs.existsSync(config.rom)) return Promise.resolve();
  if (walksRun) { walksAgain = true; return walksRun; }
  walksRun = (async () => {
    try {
      await ensureWalkMotions();
      const { made, problems, kept } = await keepWalksParallel({
        jobs: walkModels(), folder: walksFolder(), motions: walkMotionsReady() ? walkMotionsFile() : null,
        out: walksFile(), onProgress: tellWalks, activeWorkers: activeWalkWorkers
      });
      if (made) log(`Pokémon walks: ${made} made${problems ? ` (${problems} couldn't be)` : ''}; the Pokémon that follows you has ${kept} to walk by.`);
    } catch (error) { if (!quitting) log(`Pokémon walks couldn't be made (${error.message}): the Pokémon that follows you plays its idle.`); }
    finally {
      walksRun = null;
      tellWalks(null);
      if (walksAgain) { walksAgain = false; ensureWalks(); }
    }
  })();
  return walksRun;
}

// The sprites of each file written that can be HD (pokemonPacks.hdSprites), by the file's path, for makeHdSprites.
const packsSprites = new Map();

// Writes the game's file of Pokémon (pokemonPacks.compile's contents) no bigger than the game reads
// (port.packsFileLimit): a game handed a bigger one stops rather than play without it, which would have every saved
// Pokémon that knows a later generation's move forget it. Replace all models' models go first, as they change only how
// the game's own Pokémon look; when the rest is still too big, the game isn't started. A file that can't be written
// (a full drive) stops the game too, for the same reason. Returns the looks written.
function writePacksFile(file, contents) {
  const limit = port.packsFileLimit(config.repo), mb = bytes => `${Math.ceil(bytes / 1e6)} MB`;
  const { bytes, looks, withLooks } = pokemonPacks.compileWithin(contents, limit);
  packsSprites.set(file, pokemonPacks.hdSpriteInputs(bytes));
  if (withLooks) log(`Replace all models is left out of this game: with it, the game's Pokémon would come to ${mb(withLooks)}, more than the ${mb(limit)} the game can read. The game's own Pokémon look as on the disc.`);
  if (bytes.length > limit) {
    const error = new Error(`The Pokémon for this game come to ${mb(bytes.length)}, more than the ${mb(limit)} the game can read, so it wasn't started: without them, your saved Pokémon would forget their later generations' moves. Turn off a generation's Pokémon or some Pokémon packs, then play again.`);
    error.stopsPlay = true;
    throw error;
  }
  try { fs.writeFileSync(file, bytes); }
  catch (cause) {
    // what was written of it goes, so it neither takes the drive's space nor is ever read cut short
    try { fs.rmSync(file, { force: true }); } catch {}
    const full = cause.code === 'ENOSPC';
    const error = new Error(`The game's file of Pokémon couldn't be written to ${path.dirname(file)} (${full ? `the drive is full: it needs ${mb(bytes.length)}` : cause.message}), so the game wasn't started: without it, your saved Pokémon of later generations and packs would be missing from your party and forget their later generations' moves. ${full ? 'Free some space on that drive' : 'Check that the folder can be written to'}, then play again.`);
    error.stopsPlay = true;
    error.cause = cause;
    throw error;
  }
  return looks;
}

// The HD images of the sprites in the game's file of Pokémon (`packsFile`, as writePacksFile wrote it) for `game`, in
// `folder` (hd-sprites.js): the folder, or null when there are none or they couldn't be made, which only leaves them
// as sharp as the game's own size.
async function makeHdSprites(packsFile, folder, game) {
  try {
    const made = await hdSprites.writeInWorker(folder, packsSprites.get(packsFile) || [], game, (done, total) => {
      broadcast('activity', { label: 'Preparing HD Pokémon icons', startedAt: operation?.startedAt ?? Date.now(),
        detail: done + ' of ' + total + ' textures',
        percent: Math.floor(done * 100 / total) });
    });
    if (made.written) log(`HD textures: prepared ${made.written} Pokémon portraits and icons for the game.`);
    return made.folder;
  } catch (error) {
    log(`Couldn't prepare HD Pokémon portraits and icons (${error.message}). The game will show them at their original size.`);
    return null;
  } finally {
    if (operation) broadcast('activity', activityState());
  }
}

// The file of packs for the game to load, or null when there are none, and how many of its Pokémon are packs' own
// (not a later generation's). Each Pokémon keeps its row of the species table from then on (pokemon-packs.json, beside
// the saves).
function preparePokemonPacks(rom, folder, settings = config.settings) {
  const loaded = readPokemonPacks(rom, settings);
  for (const problem of loaded.problems) log(`Pokémon pack ${packLabel(problem)}: ${problem.message}`);
  for (const name of loaded.missing) log(`Pokémon pack ${name} isn't in the packs folder: Pokémon of it in your saves stay hidden until it's back.`);
  const pokemon = [...loaded.pokemon, ...loaded.generationPokemon], { moves, rules, types, speciesChanges } = loaded.built, { ownRows } = loaded;
  // Colosseum's Move Deleter at Mt. Battle also makes a Pokémon remember a move, as later games' Move Relearner does (on
  // unless turned off; XD's Move Teacher there is one of its own). It reminds a Pokémon of its own level-up moves, or a
  // later generation's when that's on, and the Fairy moves it's past the level for
  // with the Fairy type (Gardevoir's Moonblast).
  const relearner = supports('moveRelearner') && settings.moveRelearner !== false;
  const chosen = generations.normalize(withFairyType(settings));
  const eggMoves = relearner || config.game === 'xd'
    ? generations.eggMoves(generations.learnsetGeneration(chosen), moves, loaded.built.species) : new Map();
  const ownLooks = ownModelLooks(loaded.tables);
  if (!eggMoves.size && !pokemon.length && !moves.length && !rules && !ownRows.length && !ownLooks.length && !relearner && !types && !speciesChanges.length && !formModelsFor(loaded.tables, pokemon).length) return { file: null, own: 0 };
  if (loaded.registryChanged) pokemonPacks.writeRegistry(currentSaveDirectory(), loaded.registry);
  const file = path.join(folder, 'pokemon-packs.bin');
  const forms = formModelsFor(loaded.tables, pokemon);
  logOwnModels(writePacksFile(file, { pokemon, moves, rules, ownRows, relearner, eggMoves, looks: ownLooks, types, speciesChanges, forms }));
  logFormModels(forms);
  if (loaded.pokemon.length) log(`Pokémon packs: ${loaded.pokemon.map(each => `${pokedexNames.displayName(each.name)}${each.form ? ` (${each.form})` : ''} from ${each.key}`).join(', ')}.`);
  if (chosen.generationPokemon.length) log(`Later generations: ${generationCounts(chosen.generationPokemon, loaded.generationPokemon)}, and ${moves.length} new moves.`);
  if (rules) log(`Battle rules: generation ${rules.generation}${mechanicsLogText(chosen.battleRules, loaded.built.mechanics)}.`);
  if (types) log(`Gen 6 types: ${types.species.length} of the game's Pokémon and ${types.moves.length} of its moves are Fairy types, with ${moves.filter(move => move.row[generations.MV.type] === generations.FAIRY_TYPE).length} Fairy-type moves.`);
  else if (settings.fairyType) log('Gen 6 types: this version of the game doesn\'t have them yet. Update the game to play with them.');
  return { file, own: loaded.pokemon.length };
}

// An online room's battle rules for its game: the generation's rules, moves and Pokémon (which a party of that generation
// can have: src/team-sets.js), and no packs' Pokémon. Both games have the same rows; each looks as the player's own
// Battle Revolution models make it, or as its stand-in does, which changes nothing in the battle.
function prepareBattleRules(rom, folder, battleRules, fairyType = false, mechanicChanges = {}) {
  if (packTables?.rom !== rom) packTables = { rom, tables: pokemonPacks.readGameTables(rom) };
  // the generation's Pokémon and each earlier one's: generation 6's rules play the fourth's, fifth's and sixth's
  const generationPokemon = battleRules > generations.COLOSSEUM_RULES ? generations.pokemonGenerations(battleRules) : [];
  const built = generations.build(packTables.tables, { battleRules, generationPokemon, fairyType, mechanicChanges });
  const { pokemon, problems } = pokemonPacks.generationPokemon(packTables.tables, built, modelLooks());
  for (const problem of problems) log(`Generation ${battleRules} Pokémon ${packLabel(problem)}: ${problem.message}`);
  const file = path.join(folder, 'online-rules.bin');
  const forms = formModelsFor(packTables.tables, pokemon);
  const looks = writePacksFile(file, { pokemon, moves: built.moves, rules: built.rules, looks: ownModelLooks(packTables.tables), types: built.types, speciesChanges: built.speciesChanges, forms });
  logFormModels(forms);
  log(`Battle rules: generation ${battleRules}, the room's, with its ${pokemon.length} Pokémon${built.types ? ', with Gen 6 types' : ''}${mechanicsLogText(battleRules, built.mechanics)}.`);
  logOwnModels(looks);
  return file;
}

// The mechanics a choice changes from its rules' preset, for the log: ", with Gen 6 critical hits, without Shorter sleep"
function mechanicsLogText(battleRules, chosen) {
  const changes = mechanics.changesFrom(battleRules, chosen || []);
  return Object.entries(changes).map(([id, on]) => `, ${on ? 'with' : 'without'} ${mechanics.get(id)?.name || id}`).join('');
}

// An online battle by Colosseum's own rules: no packs and no later generation, only the player's Battle Revolution or 3DS
// models of the game's own Pokémon where Pokémon models chooses them (how a Pokémon looks is each player's own: it changes nothing
// in the battle). null when there are none.
function prepareOwnModels(rom, folder) {
  if (!ownModelsOn() || !supports('pbrAssets')) return null;
  if (packTables?.rom !== rom) packTables = { rom, tables: pokemonPacks.readGameTables(rom) };
  const looks = ownModelLooks(packTables.tables);
  if (!looks.length) return null;
  const file = path.join(folder, 'online-rules.bin');
  const written = writePacksFile(file, { looks });
  logOwnModels(written);
  return written.length ? file : null;
}

// "107 Generation 4 Pokémon and 254 Generation 6 Pokémon", for the log: each generation chosen, with its Pokémon
function generationCounts(chosen, pokemon) {
  return chosen.map(generation => `${pokemon.filter(each => each.generation === generation).length} Generation ${generation} Pokémon`).join(' and ');
}

// Every form's model the 3DS conversion made (pokemonPacks.formModels): Mega Evolutions, Primal Reversion, battle and
// cosmetic forms and female models, of the game's own Pokémon and the later generations' loaded. Read once a game: the
// same tables and Pokémon give the same models.
let formModelsCache = null;
function formModelsFor(tables, pokemon) {
  if (!supports('pbrAssets')) return [];
  const sources = modelSources();
  const key = `${usumModels()}\0${JSON.stringify(sources)}\0${pokemon.map(each => `${each.id}:${each.national}`).join(',')}`;
  if (formModelsCache?.key === key && formModelsCache.tables === tables) return formModelsCache.forms;
  // (female models to Arceus are the 3DS games' where 3DS is those Pokémon's source)
  const forms = pokemonPacks.formModels(tables, usumModels(), pokemon, { female3ds: national => modelSourcesLib.sourceOf(sources, national) === '3ds' });
  formModelsCache = { key, tables, forms };
  return forms;
}
function logFormModels(forms) {
  if (!forms.length) return;
  const count = kind => forms.filter(each => each.kind === kind).length;
  log(`3DS forms: ${count('mega')} Mega Evolution and Primal Reversion models, ${count('battle')} battle forms, ${count('form')} other forms and ${count('female')} female models.`);
}

function logOwnModels(looks) {
  if (looks.length) log(`${modelSources().own === '3ds' ? '3DS' : 'Battle Revolution'} models: ${looks.length} of the game's own Pokémon look as they do there.`);
}

// A game without packs of its own but with later generations (XD, games.js): the player's battle rules, and the later
// generations' Pokémon and moves, as Colosseum's file has them, made from Colosseum's disc (teamDisc), or null when the
// settings ask for none. The game turns its rows into its own (host/xd/packs.c), its Pokémon looking and sounding as
// the ones standing in for them, so no models or cries go in.
function prepareGenerations(rom, folder, settings = config.settings) {
  const chosen = generations.normalize(withFairyType(settings));
  if (chosen.battleRules <= generations.COLOSSEUM_RULES && !chosen.generationPokemon.length && !chosen.fairyType && !chosen.mechanics.length) return null;
  if (packTables?.rom !== rom) packTables = { rom, tables: pokemonPacks.readGameTables(rom) };
  const built = generations.build(packTables.tables, chosen);
  const { pokemon, problems } = pokemonPacks.generationPokemon(packTables.tables, built, modelLooks(settings));
  for (const problem of problems) log(`Later generation's Pokémon ${packLabel(problem)}: ${problem.message}`);
  const file = path.join(folder, 'generations.bin');
  writePacksFile(file, { pokemon, moves: built.moves, rules: built.rules, types: built.types, speciesChanges: built.speciesChanges });
  if (chosen.generationPokemon.length) log(`Later generations, from Pokémon Colosseum's disc: ${generationCounts(chosen.generationPokemon, pokemon)}, and ${built.moves.length} new moves.`);
  if (built.rules) log(`Battle rules: generation ${built.rules.generation}${mechanicsLogText(chosen.battleRules, built.mechanics)}.`);
  return file;
}

// What a play gives the game of Pokémon packs and later generations: { file, own } (own: how many of its Pokémon are
// packs' own). An online battle has no packs: both players' games must have the same Pokémon. Its room's battle rules
// are both games' (the room's own, not either player's settings). A game without packs of its own reads its later
// generations from Colosseum's disc.
// The disc a game's packs and later generations are made from: Colosseum's own, or for another game Colosseum's disc,
// whose rows its game turns into its own (XD: host/xd/packs.c).
function packsDisc(rom, what) { return config.game === games.DEFAULT ? rom : teamDisc(what); }
function preparePlayPacks(rom, folder, battle = null, settings = config.settings) {
  if (battle) {
    if ((battle.rules?.battleRules > generations.COLOSSEUM_RULES || battle.rules?.fairy || battle.rules?.mechanics) && supports('generations'))
      return { file: prepareBattleRules(packsDisc(rom, 'The room\'s battle rules are made'), folder, battle.rules.battleRules, Boolean(battle.rules.fairy),
        { ...(battle.rules.mechanics || {}), gen6Types: Boolean(battle.rules.fairy) }), own: 0 };
    if (!ownModelsOn() || !supports('pbrAssets')) return { file: null, own: 0 };
    try { return { file: prepareOwnModels(packsDisc(rom, 'Your models of the game\'s own Pokémon are given to the game'), folder), own: 0 }; }
    catch (error) { if (error.stopsPlay) throw error; log(`Your models of the game's own Pokémon weren't loaded: ${error.message}`); return { file: null, own: 0 }; }
  }
  if (supports('pokemonPacks')) {
    try { return preparePokemonPacks(packsDisc(rom, `${activeGame().shortName}'s Pokémon packs and later generations are made`), folder, settings); }
    catch (error) {
      if (error.stopsPlay) throw error;
      log(`Pokémon packs weren't loaded: ${error.message}`);
      // XD can teach Gen 3 Egg Moves even without a Colosseum disc.
      if (config.game === 'xd') {
        const file = path.join(folder, 'pokemon-packs.bin');
        writePacksFile(file, { eggMoves: generations.eggMoves(3, []) });
        return { file, own: 0 };
      }
      return { file: null, own: 0 };
    }
  }
  if (!supports('generations')) return { file: null, own: 0 };
  try { return { file: prepareGenerations(teamDisc(`${activeGame().shortName}'s later generations are made`), folder, settings), own: 0 }; }
  catch (error) { if (error.stopsPlay) throw error; log(`Later generations weren't loaded: ${error.message}`); return { file: null, own: 0 }; }
}

// The player can add or remove sprites inside an existing folder while the launcher is running.
// Check those on list reads, keeping the large downloaded packs indexed between editor opens.
let pokedexTextures = { key: null }, customSprites = null, customSpriteRevision = 0;
function refreshCustomSprites() {
  const next = texturePackLookup.indexFolders([customTextureDirectory()]);
  if (next.size === customSprites?.size && [...next].every(([name, file]) => customSprites.get(name) === file)) return;
  customSprites = next;
  customSpriteRevision++;
}

function pokedexTextureIndex(fresh = false) {
  if (!customSprites) refreshCustomSprites();
  const settings = { ...config.settings, textures: Boolean(config.repo && config.settings.textures && port.texturePackInstalled(config.repo, config.game)) };
  if (settings.textures) port.dropLeftOutTextures(config.repo, config.game);
  if (pbrTexturesWanted(settings)) port.dropLeftOutPbrTextures(pbrWork());
  const folders = port.texturePackFolders(settings, config.repo, null, pbrTextureFolder(), usumTextureFolder()), key = folders.join('\n');
  if (fresh || key !== pokedexTextures.key) pokedexTextures = { key, packs: texturePackLookup.indexFolders(folders) };
  if (pokedexTextures.customRevision !== customSpriteRevision) {
    const index = customSprites.size ? new Map(pokedexTextures.packs) : pokedexTextures.packs;
    for (const [name, file] of customSprites) index.set(name, file);
    pokedexTextures.index = index;
    pokedexTextures.customRevision = customSpriteRevision;
  }
  return pokedexTextures.index;
}

// A model with its textures' HD images (PNG bytes, as `image`) where the folders have them. The disc's stay too,
// for an image the renderer can't read.
function withHdTextures(model) {
  const index = pokedexTextureIndex();
  for (const texture of model.textures) {
    const found = texturePackLookup.findReplacement(index, texture.disc);
    delete texture.disc;
    if (found) try { texture.image = fs.readFileSync(found.file); } catch (_) {}
  }
  return model;
}

// The Play page's logos: each game's title logo, read from its own disc once and kept in userData (title-logo.js), as
// data URLs; null for a game without a disc or whose logo couldn't be read, which keeps its name. Colosseum's is in the
// language chosen when its pack has a logo of its own, and the HD pack's when the HD textures are on and have it.
let logoTextures = { key: null, index: new Map() };
function logoTextureIndex(fields, id) {
  const settings = { ...config.settings, textures: Boolean(fields.repo && config.settings.textures && games.supports(id, 'hdTextures')
    && port.texturePackInstalled(fields.repo, id)) };
  const folders = port.texturePackFolders(settings, fields.repo, customTextureDirectory()), key = folders.join('\n');
  if (key !== logoTextures.key) logoTextures = { key, index: texturePackLookup.indexFolders(folders) };
  return logoTextures.index;
}
const logoFailures = new Set();
function gameLogos() {
  const all = games.allFields(config), logos = {};
  for (const id of games.ids()) {
    logos[id] = null;
    const fields = all[id], rom = fields?.rom;
    if (!rom || !fs.existsSync(rom)) continue;
    const language = games.supports(id, 'languagePacks') ? languagePacks.normalizeLanguage(config.settings.language) : 'en';
    try {
      const packFolder = language === 'en' ? null : languagePacks.chosenFolder(config.settings, languageFolder(id));
      const { file, hdNames } = titleLogo.cachedLogo(path.join(app.getPath('userData'), 'title-logos'), id, rom, { language, packFolder });
      const hd = hdNames.length ? titleLogo.hdLogoFile(logoTextureIndex(fields, id), hdNames) : null;
      logos[id] = `data:image/png;base64,${fs.readFileSync(hd || file).toString('base64')}`;
    } catch (error) {
      // once for each disc and reason, not each time the Play page asks
      const failure = `${id}\n${rom}\n${error.message}`;
      if (!logoFailures.has(failure)) {
        logoFailures.add(failure);
        log(`The ${games.get(id).name} logo couldn't be read from its disc, so the Play page shows its name: ${error.message}`);
      }
    }
  }
  return logos;
}

// A disc Pokémon's sprite with an HD image: the page loads it from colo-texture://sprite/<National Pokédex number>, so
// only the sprites on screen are read, and the browser decodes them. Each load looks the image up again, and gets the
// disc's sprite once the HD textures are off.
const TEXTURE_SCHEME = 'colo-texture';
// (its shiny sprite likewise, from colo-texture://sprite/<number>/shiny)
function withHdSprites(rom, species, fresh = true) {
  refreshCustomSprites();
  const index = pokedexTextureIndex(fresh);
  if (!index.size) return species;
  const hd = (national, shiny) => texturePackLookup.findReplacement(index, pokedexData.spriteTexture(rom, national, shiny));
  return species.map(entry => {
    const sprite = hd(entry.national, false), shiny = entry.spriteShiny && hd(entry.national, true);
    return sprite || shiny ? { ...entry, ...(sprite ? { sprite: `${TEXTURE_SCHEME}://sprite/${entry.national}` } : {}),
      ...(shiny ? { spriteShiny: `${TEXTURE_SCHEME}://sprite/${entry.national}/shiny` } : {}) } : entry;
  });
}

// A picture a list shows (a pack's or a later generation's Pokémon's sprite) as a link the page loads it from,
// colo-texture://image/<its SHA-1>, rather than in the list itself: a list of a thousand Pokémon then carries only
// links, and the page reads the pictures it shows as they come on screen. Kept for the session, by their bytes, so a
// changed picture gets a link of its own.
const listImages = new Map();
function listImageUrl(png) {
  if (!png?.length) return null;
  const id = crypto.createHash('sha1').update(png).digest('hex');
  if (!listImages.has(id)) listImages.set(id, png);
  return `${TEXTURE_SCHEME}://image/${id}`;
}
// A disc sprite's data URL (pokedex.js) as a list's link, the same link each time
const listLinks = new Map();
function asListImage(url) {
  if (typeof url !== 'string' || !url.startsWith('data:image/png;base64,')) return url;
  let link = listLinks.get(url);
  if (!link) listLinks.set(url, link = listImageUrl(Buffer.from(url.slice(url.indexOf(',') + 1), 'base64')));
  return link;
}
// The picture behind a list's link (listImageUrl) or a data URL, for the main process to read it
function listImageBytes(url) {
  const id = String(url || '').startsWith(`${TEXTURE_SCHEME}://image/`) ? url.slice(`${TEXTURE_SCHEME}://image/`.length) : null;
  if (id) return listImages.get(id) || null;
  return /^data:image\/png;base64,/.test(url || '') ? Buffer.from(url.slice(url.indexOf(',') + 1), 'base64') : null;
}

function hdSpriteResponse(request) {
  const missing = () => new Response(null, { status: 404 });
  try {
    const url = new URL(request.url);
    if (url.hostname === 'image') {
      const png = listImages.get(url.pathname.slice(1));
      return png ? new Response(png, { headers: { 'Content-Type': 'image/png' } }) : missing();
    }
    if (url.hostname === 'form') {
      const [, natText, folder, kind] = url.pathname.split('/');
      const national = Number(natText);
      if (!Number.isInteger(national) || national < 1 || !/^[a-z0-9][a-z0-9-]{0,47}$/.test(folder || '')) return missing();
      const dir = path.join(usumModels(), String(national), 'forms', folder);
      const wantShiny = kind === 'shiny';
      const files = wantShiny
        ? [pokemonPacks.FILES.bodyShiny, pokemonPacks.FILES.body, pokemonPacks.FILES.faceShiny, pokemonPacks.FILES.face]
        : [pokemonPacks.FILES.body, pokemonPacks.FILES.face];
      const found = files.map(name => path.join(dir, name)).find(file => fs.existsSync(file));
      return found ? net.fetch(pathToFileURL(found).toString()) : missing();
    }
    const [, number, kind = ''] = url.pathname.split('/'), national = Number(number), shiny = kind === 'shiny';
    if (url.hostname !== 'sprite' || !Number.isInteger(national) || (kind && !shiny)) return missing();
    const rom = port.validateRom(config.rom, config.game), entry = pokedexData.list(rom).find(item => item.national === national);
    const found = entry && texturePackLookup.findReplacement(pokedexTextureIndex(), pokedexData.spriteTexture(rom, national, shiny));
    if (found) return net.fetch(pathToFileURL(found.file).toString());
    const own = shiny ? entry?.spriteShiny : entry?.sprite;
    if (!own) return missing();
    return new Response(Buffer.from(own.slice(own.indexOf(',') + 1), 'base64'), { headers: { 'Content-Type': 'image/png' } });
  } catch (_) { return missing(); }
}

// The Pokédex's list: the disc's Pokémon, and the packs' after the ones they're based on.
let pokedexPacks = new Map();   // key -> the pack Pokémon, for its model
// A later generation's Pokémon as the team builder lists them for a party of that generation (the Pokédex's shape:
// id, name, national, types, abilities, stats, sprite), whether or not its Pokémon are turned on for the story: the
// icon made from the player's Battle Revolution disc, else its stand-in's.
const generationDexCache = new Map();
let generationBuilt = { tables: null, built: new Map() };
function generationDex(rom, generation = 4) {
  if (packTables?.rom !== rom) packTables = { rom, tables: pokemonPacks.readGameTables(rom) };
  const sources = modelSources();
  const dirOf = n => sourceModels(modelSourcesLib.sourceOf(sources, n)) || (n >= 494 ? usumModels() : pbrModels());
  const folderOf = n => {
    // (a form's from the generation file it's in: generation 6's to the Alola forms', generation 7's after)
    const form = n >= generations.FIRST_FORM ? generations.formFile(n)?.species[n] : null;
    if (form?.formOf) {
      for (const base of [usumModels(), dirOf(form.formOf)]) {
        const sub = form.folder && path.join(base, String(form.formOf), 'forms', form.folder);
        if (sub && fs.existsSync(path.join(sub, pokemonPacks.FILES.body))) return sub;
      }
      return path.join(dirOf(form.formOf), String(form.formOf));
    }
    return path.join(dirOf(n), String(n));
  };
  const made = n => { const f = folderOf(n); return fs.existsSync(path.join(f, pokemonPacks.FILES.model)) && fs.existsSync(path.join(f, pokemonPacks.FILES.body)); };
  const fairyType = Boolean(generations.normalize(withFairyType(config.settings || {})).fairyType);
  // the generation's Pokémon and each earlier one's: a Generation 6 party picks the fourth's, fifth's and sixth's (a Generation 7
  // party the seventh's too)
  // (the generation's rows, built once for the disc's tables and the Fairy type setting: the same each time)
  const buildKey = `${generation}:${fairyType}`;
  if (generationBuilt.tables !== packTables.tables) generationBuilt = { tables: packTables.tables, built: new Map() };
  if (!generationBuilt.built.has(buildKey))
    generationBuilt.built.set(buildKey, generations.build(packTables.tables, { battleRules: generation, generationPokemon: generations.pokemonGenerations(generation), fairyType }));
  const built = generationBuilt.built.get(buildKey);
  // (what's made of the generation's Pokémon, checked before their looks are read: the list is kept until it changes)
  const stamp = `${rom}:${generation}:${fairyType}:${JSON.stringify(sources)}:${built.species.filter(each => made(each.number)).map(each => each.number).join(',')}`;
  if (generationDexCache.get(generation)?.stamp === stamp) return generationDexCache.get(generation).list;
  const { pokemon } = pokemonPacks.generationPokemon(packTables.tables, built, { ...modelLooks(), listing: true });
  const disc = withHdSprites(rom, pokedexData.list(rom)), discByNational = new Map(disc.map(item => [item.national, item]));
  const list = pokemonPacks.pokedexEntries(pokemon, packTables.tables).map((entry, i) => {
    const each = pokemon[i], folder = folderOf(each.national), ok = made(each.national);
    const picture = name => { try { return listImageUrl(fs.readFileSync(path.join(folder, name))); } catch (_) { return null; } };
    // (the doll's icon, without a model of its own)
    const sprite = ok ? picture(pokemonPacks.FILES.body)
      : each.doll && each.images.body ? listImageUrl(each.images.body)
        : asListImage(discByNational.get(each.base.national)?.sprite) || null;
    const spriteShiny = ok ? picture(pokemonPacks.FILES.bodyShiny)
      : each.doll ? null : asListImage(discByNational.get(each.base.national)?.spriteShiny) || null;
    return { id: each.id, name: entry.name, national: each.national, types: entry.types, abilities: entry.abilities, stats: entry.stats, sprite, spriteShiny, generation };
  });
  generationDexCache.set(generation, { stamp, list });
  return list;
}

// What the team builder offers with the Fairy type setting on: its moves (the team builder's shape), the moves it
// made Fairy types, and what each Pokémon can learn of its moves in generation 6 by the game's numbers, with each
// earlier form's ([move, how]). null with the setting off.
function fairyBattleData(rom) {
  if (!generations.normalize(withFairyType(config.settings || {})).fairyType) return null;
  if (packTables?.rom !== rom) packTables = { rom, tables: pokemonPacks.readGameTables(rom) };
  const tables = packTables.tables, fairy = generations.loadFairy(), gen6 = generations.load(6);
  const moves = generations.fairyMoves({ ...tables, types: [...tables.types, 'fairy'] }).map(move => {
    const data = fairy.newMoves[move.number];
    return { id: move.id, name: data.name, type: 'Fairy', power: data.power, accuracy: data.accuracy, pp: data.pp, priority: data.priority,
      category: data.category, contact: Boolean(data.contact), doc: data.description };
  });
  const idOf = new Map();
  for (const each of tables.species) if (each.national >= 1 && each.national <= 386 && !idOf.has(each.national)) idOf.set(each.national, each.id);
  for (let n = 387; n <= 721; n++) idOf.set(n, generations.speciesId(n));
  const parent = new Map();
  for (const [national, entry] of Object.entries(gen6.species))
    for (const evolution of entry.evolutions || []) if (!parent.has(evolution.into)) parent.set(evolution.into, Number(national));
  const HOW = { tm: 'TM', tutor: 'Tutor', egg: 'Egg', event: 'Event' };
  const own = national => [...(fairy.levelUp[national] || []).map(([level, move]) => [move, `Lv ${level} (Gen 6)`]),
    ...Object.entries(fairy.learnsets[national] || {}).flatMap(([kind, list]) => list.map(move => [move, `${HOW[kind]} (Gen 6)`]))];
  const learnsets = {};
  for (let national = 1; national <= 721; national++) {
    const learned = new Map();
    for (let form = national, depth = 0; form && depth < 3; form = parent.get(form), depth++)
      for (const [move, how] of own(form)) if (!learned.has(generations.colosseumMove(move))) learned.set(generations.colosseumMove(move), depth ? 'Earlier form' : how);
    if (learned.size && idOf.has(national)) learnsets[idOf.get(national)] = [...learned];
  }
  return { moves, retyped: Object.keys(fairy.moves).map(Number), learnsets };
}

// A Pokémon's 3DS forms (pokemonPacks.formLooks): its female model, Megas, Primal Reversion, regional, battle and other
// forms, each then its shiny one. None without Generation 5 and 6 Pokémon turned on, or before their models are made.
function usumForms(national) {
  if (!Number.isInteger(national) || national < 1 || !usumWanted().length) return [];
  // (a female one to Arceus has Battle Revolution's female model in the game, or looks like a male one: femaleForms)
  return pokemonPacks.formLooks(path.join(usumModels(), String(national)),
    { female: national >= pokemonPacks.FIRST_3DS || modelSourcesLib.sourceOf(modelSources(), national) === '3ds' });
}
// A Pokémon's Battle Revolution female looks, as the game shows a female one (pokemonPacks.femaleLooks): ids `id` and
// `shinyId`, where `files` has them
function femaleForms(files, id, shinyId) {
  if (!files?.model) return [];
  const { title, note } = pokemonPacks.FEMALE_LOOK;
  return [{ id, label: 'Female', title, note, info: {} }, ...(files.modelShiny ? [{ id: shinyId, label: 'Shiny Female', title, note, info: {} }] : [])];
}
// Disc-specific looks (Unown's letters, Castform's weather, XD's Deoxys) take priority.
function withUsumForms(entry, national = entry.national) {
  if ((entry.forms || []).filter(form => form.title !== pokemonPacks.FEMALE_LOOK.title).length > 2) return entry;
  const more = usumForms(national);
  return more.length ? { ...entry, forms: [...(entry.forms || []), ...more] } : entry;
}
function usumFormLook(national, form) {
  const file = pokemonPacks.formModelFile(path.join(usumModels(), String(national)), form);
  if (!fs.existsSync(file)) throw new Error('That form\'s model isn\'t made yet: choose your 3DS ROM under Settings → Later generations, below Generation 5 and 6 Pokémon.');
  return { pkx: fs.readFileSync(file) };
}

function pokedexList(rom) {
  let species = withPbrForms(withHdSprites(rom, pokedexData.list(rom)));
  let packs = [], problems = [];
  // Another game's packs and later generations are made from Colosseum's disc (packsDisc), so they're listed once it's
  // set up; the Pokémon stand in for theirs are the chosen game's own, and so are their cries.
  const own = config.game === games.DEFAULT;
  try {
    if (own || teamDiscReady()) {
      const loaded = readPokemonPacks(packsDisc(rom, 'The Pokédex\'s packs and later generations are read'), config.settings, { respectBinary: false, preview: 'pokedex' });
      problems = loaded.problems.map(problem => `${packLabel(problem)}: ${problem.message}`);
      const all = [...loaded.pokemon, ...loaded.generationPokemon];
      const entries = pokemonPacks.pokedexEntries(all, loaded.tables);
      pokedexPacks = new Map();
      packs = entries.map((entry, i) => {
        const each = all[i], base = species.find(item => item.national === each.base.national);
        const female = (each.forms || []).find(form => form.form === pokemonPacks.FORM_FEMALE) || null;
        pokedexPacks.set(entry.pack.key, { base: each.base.national, national: each.generation ? each.national : null,
          files: { model: each.assets.model, modelShiny: each.assets.modelShiny, modelFemale: female?.model, modelFemaleShiny: female?.modelShiny },
          cry: own ? each.row.readUInt16BE(pokemonCries.VOICE) : null, ownCry: ownCry(each) });
        return { ...entry, key: `pack:${entry.pack.key}`,
          sprite: each.images.body ? listImageUrl(each.images.body) : base?.sprite || null,
          spriteShiny: each.images.bodyShiny ? listImageUrl(each.images.bodyShiny) : each.images.body ? null : base?.spriteShiny || null,
          forms: each.assets.model ? [{ id: 'model', label: 'Normal' }, ...(each.assets.modelShiny ? [{ id: 'modelShiny', label: 'Shiny' }] : []),
            ...femaleForms(female, 'modelFemale', 'modelFemaleShiny')] : each.doll ? [{ id: 'doll', label: 'Substitute doll' }] : base?.forms || [] };
      });
      // The game's own Pokémon's evolutions into a later generation's (Yanma into Yanmega) or a pack's ("evolvesFrom"), and
      // how those can be had
      species = species.map(entry => ({ ...entry }));
      // Overlay the active generation settings (Fairy types, updated Gen 4/6 regular abilities, Gen 6 base stats and
      // hidden abilities) so the Pokédex matches the player's current battle rules and Customize rules choices.
      pokemonPacks.applyBuiltToPokedex(species, packs, loaded);
      for (const row of loaded.ownRows) {
        const from = species.find(entry => entry.national === loaded.tables.species.find(each => each.id === row.id)?.national);
        if (!from) continue;
        // (the row's five, then those past them: the MORE chunk's, Eevee's Leafeon, Glaceon and Sylveon)
        const evolutionBytes = Buffer.concat([row.evolutions, ...(row.more?.evolutions || [])]);
        for (let i = 0; i < evolutionBytes.length / 6; i++) {
          const into = all.find(each => each.id === evolutionBytes.readUInt16BE(i * 6 + 4));
          const target = into && packs.find(entry => entry.key === `pack:${into.key}`);
          if (!evolutionBytes[i * 6] || !target) continue;
          const way = evolutionWays.describeBytes(evolutionBytes, i * 6), platinum = into.generation ? evolutionWays.platinumWay(from.national, into.national) : null;
          // a second way into the same Pokémon, in the first's note (Rhydon at level 45, and with Gen 4 battle rules traded
          // holding a Protector too; Feebas by Beauty, and traded holding a Prism Scale)
          const had = from.evolutions.indexOf(target.key);
          if (had >= 0) {
            const first = from.evolutionWays[had];
            if (first && first.text !== way.text) from.evolutionWays[had] = { ...first, note: [first.note, `Also: ${way.text}.`].filter(Boolean).join(' ') };
            continue;
          }
          from.evolutions = [...from.evolutions, target.key];
          from.evolutionWays = [...from.evolutionWays, platinum ? { ...way, note: [way.note, platinum].filter(Boolean).join(' ') } : way];
          if (['shadow', 'gift', 'evolve'].includes(from.status?.kind)) target.status = { ...target.status, note: `${target.status.note} Evolve ${from.name} to get it.` };
        }
      }
      // Evolutions by level that overlap (Kirlia's into Gardevoir at 30, and Gallade at 35 for a male one)
      const nameOf = key => (typeof key === 'number' ? species.find(entry => entry.national === key) : packs.find(entry => entry.key === key))?.name;
      for (const entry of species)
        if (entry.evolutionWays?.some(way => way.gender)) entry.evolutionWays = evolutionWays.overlappingLevels(entry.evolutionWays, entry.evolutions.map(nameOf));
      // Platinum's evolutions into a later generation's Pokémon that the game can't make (Eevee's into Leafeon and
      // Glaceon), and the 3DS games' into a form (Pikachu's into Alolan Raichu), shown as such
      for (const [i, target] of packs.entries()) {
        if (!all[i].generation) continue;
        for (const only of [...evolutionWays.platinumOnly(all[i].national), ...evolutionWays.regionalOnly(all[i].national)]) {
          const from = species.find(entry => entry.national === only.from) || packs.find((entry, j) => all[j].generation && all[j].national === only.from);
          if (!from || from.evolutions.includes(target.key)) continue;
          from.evolutions = [...from.evolutions, typeof from.key === 'string' ? target.pack.key : target.key];
          from.evolutionWays = [...from.evolutionWays, only];
        }
      }
    }
  } catch (error) { problems = [error.message]; }
  // what the player's settings give past the story's ways: Choose starters, a randomized run (pokedex.js availability)
  ({ species, packs } = pokedexNames.availability(species, packs, pokedexWays()));
  // canMakePacks: Make a pack is offered for the game's own Pokémon. A pack's speciesId is its number in the chosen game's
  // saves (XD's Generation 4 Pokémon are numbered 2 past Colosseum's), for the Pokémon tab to find it by.
  return { species: species.map(entry => ({ ...entry, sprite: asListImage(entry.sprite), spriteShiny: asListImage(entry.spriteShiny) })),
    packs: packs.map(entry => ({ ...entry, sprite: asListImage(entry.sprite), spriteShiny: asListImage(entry.spriteShiny),
      speciesId: tradeConvert.speciesFromColosseum(config.game, entry.packId) })), problems,
    canMakePacks: supports('pokemonPacks') && (own || teamDiscReady()), discNote: laterGenerationsDiscNote() };
}
// Why another game's Pokédex has no later generations yet: they're made from Colosseum's disc, which isn't set up
function laterGenerationsDiscNote() {
  if (config.game === games.DEFAULT || teamDiscReady() || !(config.settings?.generationPokemon || []).length) return '';
  const name = activeGame().shortName;
  return `Your Generation 4 to 7 Pokémon aren't listed yet: later generations in ${name} are made from your Pokémon Colosseum disc. Choose Colosseum on the Play page and set up its disc, then come back to ${name}.`;
}

// The Pokédex's ways to have a Pokémon that the settings give (pokedex.js availability): Choose starters, unless the
// randomizer chooses the starters (host/starters.c then asks nothing), and a randomized run that chooses the starters,
// Shadow Pokémon or gifts, from its generations.
function pokedexWays() {
  const settings = config.settings || {}, { OPTIONS } = randomizer;
  let run = null;
  try { if (supports('randomizer')) run = randomizer.plannedRun(settings, randomizerCapabilities(config.repo, port.isPort(config.repo, config.game))); } catch (_) { run = null; }
  const gives = run && (run.options & (OPTIONS.randomizerStarters | OPTIONS.randomizerShadow | OPTIONS.randomizerGifts));
  return { starters: supports('starters') && settings.chooseStarters !== false && !(run && (run.options & OPTIONS.randomizerStarters)),
    randomizer: gives ? { generations: run.generations, packs: Boolean(run.options & randomizer.PACKS), noLegendaries: Boolean(run.options & OPTIONS.randomizerNoLegendaries) } : null };
}

// A pack Pokémon's own cry.wav (or its Battle Revolution one), where the game plays it (host/packcries.c), else null: an
// older game plays its row's, so the Pokédex does too.
// XD's game plays them from host/xd/cries.c.
// (a later generation's Pokémon's is its file's path, read when it's played: pokemonPacks.ownLooks's listing)
function ownCry(each) {
  const plays = root => (config.game === games.DEFAULT ? port.playsPackCries(root) : fs.existsSync(path.join(root, 'host', 'xd', 'cries.c')));
  return each.cry && config.repo && plays(config.repo) ? each.cry.wav || each.cry.file || null : null;
}

// The sound id of a Pokédex entry's cry: a disc Pokémon's own, or what its pack's row has (its base's, unless the pack
// names another's). The game plays a pack Pokémon's from its row too, so this is the cry it has in the game, unless
// it has its own (ownCry).
function pokedexCry(rom, key) {
  const name = String(key);
  if (!name.startsWith('pack:')) return pokedexCries.soundOf(rom, Number(name));
  const pack = pokedexPacks.get(name.slice('pack:'.length));
  return pack ? pack.cry ?? pokedexCries.soundOf(rom, pack.base) : null;
}

// The list doesn't need to scan every 3DS forms folder or read the disc's sound tables.
function pokedexDetails(key, forms = []) {
  const rom = port.validateRom(config.rom, config.game);
  const pack = String(key).startsWith('pack:') ? pokedexPacks.get(String(key).slice('pack:'.length)) : null;
  let hasCry = Boolean(pack?.ownCry);
  try { hasCry ||= pokedexCries.has(rom, pokedexCry(rom, key)); } catch (_) { /* no disc cry */ }
  return { hasCry, forms: withUsumForms({ forms }, pack ? pack.national : Number(key)).forms };
}

// A disc Pokémon's looks with Replace all models: its Battle Revolution models, as the game shows it (pokedexLook)
// The game's own Pokémon's looks of the player's models (Pokémon models: Battle Revolution's or the 3DS games'): each id's
// source and file in that source's folder for the Pokémon
const OWN_FORMS = { 'battle-revolution': ['pbr', pokemonPacks.FILES.model], 'battle-revolution-shiny': ['pbr', pokemonPacks.FILES.modelShiny],
  'battle-revolution-female': ['pbr', pokemonPacks.FILES.femaleModel], 'battle-revolution-female-shiny': ['pbr', pokemonPacks.FILES.femaleModelShiny],
  '3ds-model': ['3ds', pokemonPacks.FILES.model], '3ds-model-shiny': ['3ds', pokemonPacks.FILES.modelShiny] };
// The disc's Pokémon with the player's models of them first, where Pokémon models chooses them and they're made: those
// take the place of its own normal and shiny ones, and any other looks it has (Unown's letters, Castform's weather) stay.
// (A 3DS one's female model is among its 3DS forms: pokedexDetails.)
function withPbrForms(species) {
  const source = ownModelsOn() ? modelSources().own : null;
  if (!source) return species;
  const prefix = source === 'pbr' ? 'battle-revolution' : '3ds-model';
  return species.map(entry => {
    const folder = path.join(sourceModels(source), String(entry.national));
    if (!entry.national || entry.national > modelSourcesLib.OWN_LAST || !fs.existsSync(path.join(folder, pokemonPacks.FILES.model))) return entry;
    const own = [{ id: prefix, label: 'Normal' },
      ...(fs.existsSync(path.join(folder, pokemonPacks.FILES.modelShiny)) ? [{ id: `${prefix}-shiny`, label: 'Shiny' }] : []),
      ...(source === 'pbr' ? femaleForms({ model: fs.existsSync(path.join(folder, pokemonPacks.FILES.femaleModel)), modelShiny: fs.existsSync(path.join(folder, pokemonPacks.FILES.femaleModelShiny)) },
        'battle-revolution-female', 'battle-revolution-female-shiny') : [])];
    const forms = entry.forms || [], rest = forms[0]?.label === 'Normal' && forms[1]?.label === 'Shiny' ? forms.slice(2) : forms;
    return { ...entry, forms: [...own, ...rest] };
  });
}

// Where a Pokédex entry's look is: a model file of its pack's, or a model on the disc (its base's, for a pack Pokémon
// without one). key is a pack Pokémon's "pack:<pack>/<folder>", or a disc Pokémon's National Pokédex number.
function pokedexLook(key, form) {
  const name = String(key);
  if (!name.startsWith('pack:')) {
    if (form.startsWith(pokemonPacks.FORM_LOOK)) return usumFormLook(Number(name), form);
    const [source, own] = OWN_FORMS[form] || [];
    if (!own) return { national: Number(name) };
    const file = path.join(sourceModels(source), String(Number(name)), own);
    if (!fs.existsSync(file)) throw new Error(`That Pokémon's ${source === 'pbr' ? 'Battle Revolution' : '3DS'} model isn't made yet.`);
    return { pkx: fs.readFileSync(file) };
  }
  const entry = pokedexPacks.get(name.slice('pack:'.length));
  if (!entry) throw new Error('That Pokémon isn\'t in your packs any more.');
  if (form.startsWith(pokemonPacks.FORM_LOOK) && entry.national) return usumFormLook(entry.national, form);
  // Substitute's doll, the game's own model (for a later generation's Pokémon without a model of its own)
  if (form === 'doll') return { doll: true };
  if (!['model', 'modelShiny', 'modelFemale', 'modelFemaleShiny'].includes(form)) return { national: entry.base };
  if (!entry.files[form]) throw new Error('That Pokémon has no such model.');
  // (a later generation's Pokémon's is its file, read now: pokemonPacks.ownLooks's listing)
  return { pkx: typeof entry.files[form] === 'string' ? fs.readFileSync(entry.files[form]) : entry.files[form] };
}

// Language packs, in the launcher's own folder: every game version uses them; each game has its own (language-packs.js).
function languageFolder(id = config.game) { return languagePacks.folder(app.getPath('userData'), id); }

// Whether the game in a checkout reads language packs: host/language.c, which XD builds since it serves XD's archive
// members (colo_language_open); before that the file was Colosseum's alone.
function gameReadsLanguages(repo, id) {
  try {
    const source = fs.readFileSync(path.join(repo, 'host', 'language.c'), 'utf8');
    return id !== 'xd' || source.includes('colo_language_open');
  } catch (_) { return false; }
}

// The chosen language's pack, downloaded first when this launcher's catalog for the game has it and it isn't there yet.
async function ensureLanguage(settings) {
  const catalog = languagePacks.catalogFor(config.game);
  if (!languagePacks.needsInstall(settings, languageFolder(), catalog)) return;
  const pack = languagePacks.catalogPack(settings.language, catalog);
  log(`Downloading the ${pack.name} language pack (${(pack.size / 1048576).toFixed(1)} MB).`);
  try {
    await languagePacks.install(languageFolder(), pack, {
      onProgress: (have, size) => {
        if (!operation) return;
        Object.assign(operation, { detail: `Downloading ${pack.name}…`, percent: size ? Math.min(100, Math.round(have / size * 100)) : null });
        broadcast('activity', activityState());
      }
    });
  } catch (error) {
    if (error.writeBlocked) throw new Error(`Couldn't install the ${pack.name} language pack. ${error.message}. Or choose English under Settings → Gameplay.`);
    throw new Error(`Couldn't download the ${pack.name} language pack (${error.message}). Check your connection, or choose English under Settings → Gameplay.`);
  }
  log(`The ${pack.name} language pack is ready.`);
}

// A game that closed with an error says where its crash report is, when it left one.
function noteCrashReport(error, since) {
  error.gameCrash = true; // Send logs calls it a crash, not a failed step
  const report = crashReports.newestSince(crashReports.directory(), since);
  if (!report) return;
  error.crashReport = report.file;
  log(`Crash report: ${report.file}`);
  error.message += ' Settings → Launcher can copy its crash report for a bug report.';
}

// --- OpenGL, offered where the game's error shows after Vulkan lost the graphics device: the message and Send logs each
// get a button for it. `again` is what the button then plays with: the launcher's own 'play' or 'playPrevious', or null
// for a game with another player, whose room is gone. Offered for the last stop only, until something else plays.
let openglOffer = null;
function offerOpengl(error, again = null) {
  if (!error && !openglOffer) return;
  openglOffer = error && { id: logReport.newId(), message: String(error.message || error), again };
  broadcast('opengl-offer', openglOffer);
}
function useOpengl(id) {
  if (operation || active) throw new Error('Finish the current task before changing settings.');
  if (!openglOffer || openglOffer.id !== id) throw new Error('Choose OpenGL under Settings → Graphics → Renderer.');
  config.settings = port.normalizeSettings({ ...config.settings, renderer: 'opengl' });
  saveConfig();
  log('The game now draws with OpenGL. Vulkan is under Settings → Graphics → Renderer.');
  offerOpengl(null);
  return state();
}

// --- Close the old game, offered where Play's error shows for a game still running from before (heldGameError): it ends
// that program, once it is still the game's, and plays. For the last such error only, until something else plays.
let closeGameOffer = null;
function offerCloseGame(error, held = null, again = null) {
  if (!error && !closeGameOffer) return;
  closeGameOffer = error && { id: logReport.newId(), message: String(error.message || error), game: held.game, pid: held.pid, again };
  broadcast('close-game-offer', publicCloseGameOffer());
}
const publicCloseGameOffer = () => closeGameOffer && { id: closeGameOffer.id, message: closeGameOffer.message, again: closeGameOffer.again };
const systemMonitor = () => ({ win32: 'Task Manager', darwin: 'Activity Monitor' })[process.platform] || 'your system monitor';
async function closeOldGame(id) {
  if (operation || active) throw new Error('Wait for the current task to finish, or stop it first.');
  const offer = closeGameOffer;
  if (!offer || offer.id !== id) throw new Error('Play again to check whether the game from before is still running.');
  offerCloseGame(null);
  const name = shortGameName(offer.game), running = runningNote();
  // ended only while it is still the game's program: its pid may be another program's by now
  if (running?.pid === offer.pid) {
    const program = await heldGameCheck.programName(offer.pid);
    if (program === null) throw new Error(`Couldn't tell whether ${name} from before is still running, so it was left as it is. ` +
      `Close it in ${systemMonitor()}, then play.`);
    if (program && heldGameCheck.sameProgram(program, running.exe || program)) {
      log(`Closing ${name} (process ${offer.pid}), which was still running from before…`);
      try { await heldGameCheck.endProgram(offer.pid); }
      catch (error) { throw new Error(`Couldn't close ${name} from before: ${error.message} Close it in ${systemMonitor()}, then play.`); }
      log(`Closed ${name}, which was still running from before.`);
    }
  }
  // a game linked again (adopted) lets its link go as it closes
  for (let waited = 0; adopted && waited < 2000; waited += 100) await new Promise(resolve => setTimeout(resolve, 100));
  if (adopted) { closeAdoptLink(); openAdoptLink(); }
  forgetGameRunning();
  broadcast('pokemon-changed', offer.game);
  return state();
}

// --- A modified disc (disc-check.js): the chosen disc's program and tables are compared with the retail disc's, in the
// background, once for each disc file (path, size and time it changed), and a changed one, such as a fan hack with the
// game's own ID, is told once in the message box and logged each run. Playing it isn't refused.
const discCheckFile = () => path.join(app.getPath('userData'), 'disc-check.json');
let discNotice = null, discChecked = '';
function checkDisc() {
  if (!config?.rom) return Promise.resolve(null);
  const id = config.game, name = games.get(id).name;
  let file;
  try { file = port.validateRom(config.rom, id); } catch (_) { return Promise.resolve(null); }   // its own error says why
  if (discChecked === `${id}|${file}`) return Promise.resolve(null);
  discChecked = `${id}|${file}`;
  return discCheck.check(file, id, discCheckFile()).then(result => {
    if (!result.changed.length) return result;
    log(`Your ${name} disc (${file}) isn't the original: its ${result.changed.join(', ').replace(/, ([^,]+)$/, ' and $1')} ${result.changed.length === 1 ? 'isn\'t' : 'aren\'t'} ` +
      'the retail disc\'s. It looks modified, as a fan hack is.');
    if (!result.noticed && config.rom === file && config.game === id) {
      discNotice = { key: result.key, message: discCheck.notice(name) };
      broadcast('disc-notice', discNotice);
    }
    return result;
  }).catch(error => { log(`Couldn't check whether your ${name} disc is the original: ${error.message}`); return null; });
}
function discNoticeSeen(key) {
  if (discNotice?.key === key) discNotice = null;
  try { discCheck.markNoticed(discCheckFile(), String(key)); } catch (error) { log(`Couldn't note the disc notice as seen: ${error.message}`); }
  return true;
}

// --- Send logs (log-report.js): a crashed game or a failed step offers to send the session's log, and the game's crash
// report, to the developers. One offer at a time, the newest; the player can turn the offers off (offerLogReports).
let reportOffer = null;
// What the player said Not now to this run of the launcher, so the same failure isn't offered again and again.
const declinedReports = new Set();
const reportKey = offer => `${offer.label}\n${offer.message}`;
function publicOffer(offer = reportOffer) {
  if (!offer) return null;
  let logSize = 0;
  try { logSize = fs.statSync(sessionLog.file()).size; } catch (_) { /* no log yet */ }
  return { id: offer.id, kind: offer.kind, label: offer.label, message: offer.message, game: offer.gameName,
    crashReport: Boolean(offer.crashReport), logSize };
}
function offerReport(label, error) {
  if (!config?.settings?.offerLogReports || error.noReport) return;
  const offer = { id: logReport.newId(), kind: error.gameCrash ? 'crash' : 'step', label, message: String(error.message || error),
    crashReport: error.crashReport || null, game: config.game, gameName: gameName(), at: Date.now() };
  if (declinedReports.has(reportKey(offer))) return;
  reportOffer = offer;
  broadcast('report-offer', publicOffer());
}
function clearReportOffer() {
  if (!reportOffer) return;
  reportOffer = null;
  broadcast('report-offer', null);
}
// Settings → Launcher's Send logs: the session so far, with nothing failed.
function manualReportOffer() {
  reportOffer = { id: logReport.newId(), kind: 'manual', label: activityState()?.label || '', message: '', crashReport: null,
    game: config.game, gameName: gameName(), at: Date.now() };
  return publicOffer();
}
function reportVersions(id) {
  const chosen = games.GAMES[id] || activeGame();
  const fields = games.allFields(config)[id] || {};
  const installed = fields.repo ? game.installed(fields.repo, id) : null;
  return {
    game: [chosen.name, installed?.gameVersion, installed?.commit && `(${installed.commit.slice(0, 10)})`].filter(Boolean).join(' '),
    launcher: `${app.getVersion()} · ${config.settings.updateChannel}${portableRoot ? ' · portable' : ''}${app.isPackaged ? '' : ' · from source'}`,
    system: `${process.platform} ${os.release()} · ${process.arch}${port.gameArch() !== process.arch ? ` (game ${port.gameArch()})` : ''} · ${config.settings.renderer}`
  };
}
async function sendReport({ id, note, contact } = {}) {
  const offer = reportOffer;
  if (!offer || offer.id !== id) throw new Error('Those logs are no longer there to send: a new log started since.');
  const home = os.homedir(), clean = text => logReport.redact(text, { home });
  const partial = [...partialOutput.values()].sort((a, b) => a.id - b.id);
  let logText;
  try { logText = logReport.readBounded(sessionLog.file()) + (partial.length ? `${partial.map(formatEntry).join('\n')}\n` : ''); }
  catch (error) { logText = `(The session log could not be read: ${error.message})\n${activityLog.snapshot().map(formatEntry).join('\n')}\n`; }
  let crashReport = null;
  if (offer.crashReport) { try { crashReport = crashReports.read(offer.crashReport); } catch (_) { /* gone since */ } }
  const report = { id: offer.id, kind: offer.kind, label: offer.label, error: clean(offer.message), at: offer.at,
    note: clean(String(note || '').trim()), contact: String(contact || '').trim(), ...reportVersions(offer.game) };
  const settings = JSON.parse(clean(JSON.stringify(config.settings)));
  const sent = await logReport.send({ fetch: (...args) => net.fetch(...args), url: logReport.endpoint(), report,
    log: clean(logText), crashReport: crashReport && clean(crashReport), settings });
  log(`Sent the logs to the developers (report ${sent.id}).`);
  if (reportOffer === offer) reportOffer = null;
  return { id: sent.id };
}
function dismissReport({ id, never } = {}) {
  if (reportOffer && reportOffer.id === id) {
    if (reportOffer.kind !== 'manual') declinedReports.add(reportKey(reportOffer));
    reportOffer = null;
  }
  if (never && config.settings.offerLogReports) {
    config.settings = port.normalizeSettings({ ...config.settings, offerLogReports: false });
    saveConfig();
    broadcast('settings-changed', null);
  }
  return true;
}

// --- The Jukebox (jukebox-page.js): the game's songs, rendered from the player's disc without the game. A worker thread mixes a
// song (jukebox-render.js, about a second or two); the page plays what it is sent.
let jukeboxSongList = { rom: null, tracks: [] };
function jukeboxRom() { requireFeature('jukebox', 'The Jukebox'); return port.validateRom(config.rom, config.game); }
// The songs on the player's disc, read once for each disc.
function jukeboxTracks() {
  const rom = jukeboxRom();
  if (jukeboxSongList.rom !== rom) {
    const disc = new Disc(rom);
    try { jukeboxSongList = { rom, tracks: jukeboxSongs.read(disc) }; } finally { disc.close(); }
  }
  return jukeboxSongList.tracks;
}

// The songs the Online page offers for the player's online battles: the Jukebox's tunes of this game's disc, without its
// jingles and sound effects. [{ sound, name }]
function onlineMusicSongs() {
  return jukeboxTracks().filter(track => track.kind !== 'sfx' && !track.short).map(({ sound, name }) => ({ sound, name }));
}

// The sound id a game's online battles play (the Online page's Battle music), or 0 for the game's own.
function onlineMusic(id) { return Number(config.online?.music?.[id]) || 0; }

// The player's playlists (jukebox-playlists.js), each game's own, in the data folder. A file that can't be read is a fresh start.
function jukeboxPlaylistFile() { return path.join(app.getPath('userData'), 'jukebox-playlists.json'); }
function readJukeboxPlaylists() {
  let saved = {};
  try { saved = JSON.parse(fs.readFileSync(jukeboxPlaylistFile(), 'utf8')); } catch (_) { /* none yet */ }
  return jukeboxPlaylists.normalizeAll(saved, games.ids());
}
// The chosen game's playlists, as the page has changed them; saved, and returned as kept.
// The custom soundtrack, from the Jukebox: which of the chosen game's songs play a file of the player's ({ file: song's file name -> the
// file's name }), and a song's file chosen, or taken away (to the trash) so that the game's own plays again. A song is named by its track's
// id; its file name is the track's own, as the disc names the song.
function soundtrackState() {
  requireFeature('soundtrack', 'The custom soundtrack');
  // playing: the game is running, and reads the folder only as it starts (the port's host/music.c)
  return { folder: soundtrackDirectory(), files: Object.fromEntries(soundtrack.list(soundtrackDirectory())), playing: Boolean(active?.child && active.game) };
}
function soundtrackSong(id) {
  const track = jukeboxTracks().find(each => each.id === String(id));
  if (!track?.file || track.kind === 'sfx') throw new Error('That song cannot be replaced.');
  return track;
}
const toTrash = file => shell.trashItem(file).catch(() => fs.promises.rm(file, { force: true }));
async function replaceSong(id, owner) {
  const track = soundtrackSong(id);
  const chosen = await dialog.showOpenDialog(owner || window, { title: `Your music for ${track.name}`, properties: ['openFile'],
    filters: [{ name: 'Music (Ogg Vorbis, MP3, FLAC, WAV)', extensions: soundtrack.EXTENSIONS.map(each => each.slice(1)) }] });
  if (chosen.canceled || !chosen.filePaths[0]) return soundtrackState();
  const name = await soundtrack.install(soundtrackDirectory(), track.file, chosen.filePaths[0], toTrash);
  log(`Custom soundtrack: ${name} plays for ${track.name}.`);
  return soundtrackState();
}
async function restoreSong(id) {
  const track = soundtrackSong(id);
  if (await soundtrack.remove(soundtrackDirectory(), track.file, toTrash)) log(`Custom soundtrack: the game's own ${track.name} plays again.`);
  return soundtrackState();
}

function saveJukeboxPlaylists(list) {
  requireFeature('jukebox', 'The Jukebox');
  const all = { ...readJukeboxPlaylists(), [config.game]: jukeboxPlaylists.normalize(list) };
  const file = jukeboxPlaylistFile(), temporary = `${file}.tmp`;
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(temporary, JSON.stringify(all, null, 2), { mode: 0o600 });
  fs.renameSync(temporary, file);
  return all[config.game];
}

// The Customize page's heroes, read in a worker (hero-look-worker.js), with the HD images the Pokédex would use.
let heroWorker = null, heroRequest = 0;
const heroPending = new Map();
function heroStopWorker() {
  heroWorker?.terminate();
  heroWorker = null;
  for (const { reject } of heroPending.values()) reject(new Error('Customize was closed.'));
  heroPending.clear();
}
// The texture folders a hero's HD images come from: the Pokédex's.
function heroFolders() {
  const settings = { ...config.settings, textures: Boolean(config.repo && config.settings.textures && port.texturePackInstalled(config.repo, config.game)) };
  const folders = port.texturePackFolders(settings, config.repo, customTextureDirectory());
  return { folders, key: folders.join('\n') };
}
function heroAsk(message) {
  if (!heroWorker) {
    heroWorker = new Worker(path.join(__dirname, 'hero-look-worker.js'));
    heroWorker.on('message', ({ id: request, error, result }) => {
      const pending = heroPending.get(request);
      if (!pending) return;
      heroPending.delete(request);
      if (error) pending.reject(new Error(error)); else pending.resolve(result);
    });
    heroWorker.on('error', error => { log(`Customize: ${error.message}`); heroStopWorker(); });
    heroWorker.on('exit', () => { heroWorker = null; });
  }
  const request = ++heroRequest;
  return new Promise((resolve, reject) => {
    heroPending.set(request, { resolve, reject });
    heroWorker.postMessage({ id: request, ...message });
  });
}

// The imported characters, for the Customize worker: their list and where they're kept
function importedForWorker() {
  const userData = app.getPath('userData'), imported = importStore.list(userData);
  heroColors.setImported(imported);
  return { userData, imported };
}

// A .glb's JPEG textures, by image index, decoded here as only Electron can (the workers decode PNGs themselves)
function decodeJpegs(glb) {
  const images = {}, wanted = modelImport.baseColorImages(glb), { json, bin } = modelImport.readGlb(glb);
  for (const [index, mimeType] of Object.entries(wanted)) {
    if (!/jpe?g/i.test(mimeType)) continue;
    const view = json.bufferViews?.[json.images[index].bufferView];
    if (!view) continue;
    const image = nativeImage.createFromBuffer(Buffer.from(bin.subarray(view.byteOffset || 0, (view.byteOffset || 0) + view.byteLength)));
    if (image.isEmpty()) continue;
    const { width, height } = image.getSize(), bgra = image.toBitmap(), rgba = new Uint8Array(width * height * 4);
    for (let i = 0; i < rgba.length; i += 4) { rgba[i] = bgra[i + 2]; rgba[i + 1] = bgra[i + 1]; rgba[i + 2] = bgra[i]; rgba[i + 3] = bgra[i + 3]; }
    images[index] = { width, height, rgba };
  }
  return images;
}

// A .glb made into the game's format in a worker of its own (model-import-worker.js)
function convertModel(glb) {
  let images;
  try { images = decodeJpegs(glb); } catch (error) { return Promise.reject(error); }
  return new Promise((resolve, reject) => {
    const worker = new Worker(path.join(__dirname, 'model-import-worker.js'));
    worker.once('message', message => { worker.terminate(); if (message.error) reject(new Error(message.error)); else resolve({ pkx: Buffer.from(message.pkx), info: message.info }); });
    worker.once('error', error => { worker.terminate(); reject(error); });
    worker.postMessage({ glb, images });
  });
}

// A song picked is rendered by one worker, the song to come, made ahead of time, by another, and the first seconds of a picked song, which it
// starts playing from while the rest is made, by a third, so that none of them waits behind another (a Colosseum song takes up to several
// seconds). Each opens the disc and its instruments itself.
const jukeboxWorkers = { now: null, ahead: null, head: null };
let jukeboxRequest = 0;
const jukeboxPending = new Map();
function jukeboxStopWorker() {
  for (const lane of Object.keys(jukeboxWorkers)) { jukeboxWorkers[lane]?.terminate(); jukeboxWorkers[lane] = null; }
  for (const { reject } of jukeboxPending.values()) reject(new Error('The Jukebox was closed.'));
  jukeboxPending.clear();
}
function jukeboxWorkerFor(lane) {
  if (jukeboxWorkers[lane]) return jukeboxWorkers[lane];
  const worker = new Worker(path.join(__dirname, 'jukebox-worker.js'));
  worker.on('message', ({ id: request, error, ...song }) => {
    const pending = jukeboxPending.get(request);
    if (!pending) return;
    jukeboxPending.delete(request);
    if (error) pending.reject(new Error(error)); else pending.resolve(song);
  });
  worker.on('error', error => {
    log(`Jukebox: ${error.message}`);
    // (only this lane's renders fail; the other lane's carry on)
    for (const [request, pending] of jukeboxPending) if (pending.lane === lane) { jukeboxPending.delete(request); pending.reject(new Error('The Jukebox was closed.')); }
    worker.terminate();
    if (jukeboxWorkers[lane] === worker) jukeboxWorkers[lane] = null;
  });
  worker.on('exit', () => { if (jukeboxWorkers[lane] === worker) jukeboxWorkers[lane] = null; });
  return jukeboxWorkers[lane] = worker;
}
function jukeboxRender(id, lane = 'now', most = 0) {
  const track = jukeboxTracks().find(each => each.id === id);
  if (!track) return Promise.reject(new Error('That song is not on the list.'));
  if (!(lane in jukeboxWorkers)) lane = 'now';
  const worker = jukeboxWorkerFor(lane), rom = jukeboxRom();
  const request = ++jukeboxRequest;
  return new Promise((resolve, reject) => {
    jukeboxPending.set(request, { resolve, reject, lane });
    worker.postMessage({ id: request, rom, sound: track.sound, most });
  });
}

// --- The Story editor (story-edits.js): the trainers' Pokémon and the shops of the player's disc, the player's versions
// of them (story-edits.json in the launcher's folder, each game's own), and the one they play with.
let storyDisc = null;   // { rom, size, mtimeMs, data }: the disc read once
function storyEditsPath() { return path.join(app.getPath('userData'), 'story-edits.json'); }
function readStoryStore() {
  try { return storyEdits.normalizeStore(JSON.parse(fs.readFileSync(storyEditsPath(), 'utf8'))); }
  catch (error) {
    if (error.code !== 'ENOENT') log(`Story editor: couldn't read your edits (${error.message}).`);
    return storyEdits.normalizeStore({});
  }
}
function writeStoryStore(store) {
  const file = storyEditsPath(), temporary = `${file}.tmp`;
  fs.writeFileSync(temporary, JSON.stringify(store));
  fs.renameSync(temporary, file);
}
// The disc's story data, with the later Pokémon, moves and items the editor has (storyLater)
function storyDiscData(rom = port.validateRom(config.rom, config.game)) {
  const { size, mtimeMs } = fs.statSync(rom);
  if (!storyDisc || storyDisc.rom !== rom || storyDisc.size !== size || storyDisc.mtimeMs !== mtimeMs)
    storyDisc = { rom, size, mtimeMs, data: storyEdits.readStoryData(rom) };
  return storyLater(storyDisc.data, rom);
}

// The Story editor's later generations' and packs' Pokémon, their moves and the later held items (story-edits.js
// laterOf), by the game's own numbers: every one an edit may keep (all seven generations', the packs' there now), each
// `available` as the player's settings give the game it now (as preparePlayPacks makes them, and the held items as Edit
// Pokémon allows them, or a shop sells them); Shadow Pokémon an edit adds; and whether the game takes the prices the editor
// gives items (`prices`). A game that doesn't take them (from before them) has none available. Without Colosseum's disc to read them from (XD's later Pokémon are made from it), `partial`: an edit keeps
// what it has, unnamed. Kept while nothing it's made from changes.
let storyLaterMade = null;
const STORY_ALL_GENERATIONS = { battleRules: 7, generationPokemon: [4, 6, 7] };
function storyLater(discData, rom, root = config.repo) {
  const game = discData.game;
  let takes = true, priced = true, hiddenTaken = true, extras = true, mints = true;
  try {
    const features = binaryReady(root) ? onlineFeatures(root, game) : null;
    if (features) { takes = features.storyLater; priced = features.storyPrices; hiddenTaken = features.storyHidden; extras = features.storyExtras; mints = features.mints; }
  } catch (_) { /* not set up yet: as the next game will */ }
  const shadows = { ok: takes, pool: storyEdits.ADDED_SHADOWS[game] }, prices = { ok: priced };
  const chosen = generations.normalize(withFairyType(config.settings || {}));
  // a trainer's Pokémon with its hidden ability: the game takes it (`ok`) and the Hidden abilities mechanic is on (`on`)
  const hidden = { ok: hiddenTaken, on: chosen.mechanics.includes('hiddenAbilities') };
  let disc = null, packsStamp = 0;
  try { if (supports('pokemonPacks') || supports('generations')) disc = packsDisc(rom, 'The Story editor\'s later Pokémon are read'); } catch (_) { /* no Colosseum disc for XD's */ }
  try { packsStamp = fs.statSync(pokemonPacksDirectory()).mtimeMs; } catch (_) { /* no packs folder */ }
  const mintsOn = config.settings?.mints !== false;
  const key = JSON.stringify([game, rom, disc, takes, priced, hiddenTaken, extras, mints, chosen, mintsOn, packsStamp, tradeReceiver(game)]);
  if (storyLaterMade?.key === key && storyLaterMade.disc === discData) return storyLaterMade.data;
  let later = { species: [], moves: [], items: [], shadows, prices, hidden, abilities: {}, partial: !disc };
  if (disc) {
    try { later = { ...storyLaterLists(discData, disc, chosen, takes), shadows, prices, hidden, abilities: {} }; }
    catch (error) { log(`Story editor: the later generations' Pokémon couldn't be read (${error.message}).`); later.partial = true; }
    try { later.abilities = storyAbilities(discData, disc, later.species, chosen); }
    catch (error) { log(`Story editor: the Pokémon's abilities under your battle rules couldn't be read (${error.message}).`); }
  }
  later.items.push(...storyEdits.cornerItems(discData, later.moves, extras));
  // the nature mints, which a game with them (`mints`) has under any battle rules (host/mints.c), as it has the Game
  // Corner's TMs and balls: bag items too, and of use with the Mints switch
  for (const { id, name, price } of require('./generations/mints.json').items)
    later.items.push({ id: tradeConvert.itemFromColosseum(game, id), name, price, coupons: 0, group: 'mints', bagOnly: true,
      available: mints && mintsOn, needsUpdate: !mints });
  try { later.sets = storyEdits.competitiveSets(discData, later, chosen); }
  catch (error) { log(`Story editor: the competitive movesets couldn't be read (${error.message}).`); }
  const data = { ...discData, later: { ...later, extras } };
  storyLaterMade = { key, disc: discData, data };
  return data;
}
function storyLaterLists(discData, disc, chosen, takes) {
  const game = discData.game, own = new Set(discData.species.map(each => each.id));
  // (XD's numbers: Colosseum's from 413 on, two more, the packs' too: host/mechanics.c colo_xd_species. Not XD's own
  // Bonsly and Munchlax rows, 413 and 414: they have no National Dex number on the disc, so the game won't put them in a
  // team, and Munchlax's has no stats, types or model)
  const speciesId = id => game !== 'xd' ? id : id >= 413 ? id + 2 : id;
  const moveId = id => tradeConvert.moveFromColosseum(game, id);
  const name = text => pokedexNames.displayName(String(text || '').trim());
  const all = readPokemonPacks(disc, { ...(config.settings || {}), ...STORY_ALL_GENERATIONS }, { respectBinary: false, listing: true });
  const now = readPokemonPacks(disc, config.settings || {}, { listing: true });
  const abilityNames = new Map((all.built.abilities || []).map(([abilityName, id]) => [id, abilityName]));
  const nowIds = new Set([...now.pokemon, ...now.generationPokemon].map(each => each.id));
  const species = [];
  for (const each of [...all.generationPokemon, ...now.pokemon]) {
    const id = speciesId(each.id);
    if (own.has(id) || species.some(entry => entry.id === id)) continue;
    const abilities = [each.row[0x32], each.row[0x33]].map(ability => ability ? discData.abilityNames?.[ability] || abilityNames.get(ability) || `Ability #${ability}` : '');
    species.push({ id, name: `${name(each.name)}${each.form ? ` (${each.form})` : ''}`, national: each.national || each.base?.national || null,
      generation: each.generation || null, pack: each.generation ? null : each.key, abilities: abilities[1] ? abilities : [abilities[0]],
      setKey: each.generation ? storyEdits.setKey(each.id, each.national || each.base?.national) : 0,
      learnset: storyEdits.learnset(each.row, 0xba).map(([level, move]) => [level, moveId(move)]),
      sprite: each.images?.body ? listImageUrl(each.images.body) : null, available: takes && nowIds.has(each.id) });
  }
  const ownMoves = new Set(discData.moves.map(move => move.id)), nowMoves = new Set((now.built.moves || []).map(move => move.id));
  const moves = (all.built.moves || []).filter(move => !ownMoves.has(moveId(move.id)))
    .map(move => ({ id: moveId(move.id), name: name(move.name), available: takes && nowMoves.has(move.id) }));
  // the held items Edit Pokémon lets a Pokémon hold with these settings (save-pokemon-edit.js's ranges)
  const receiver = tradeReceiver(game), mechanics = chosen.mechanics || [];
  const holds = id => id >= 0x2a5 && id <= 0x2d5 ? receiver.gen6Items || mechanics.includes('megaEvolution')
    : id >= 0x2d6 && id <= 0x2f7 ? receiver.gen6Items || mechanics.includes('zMoves')
      : id >= 0x2ec ? receiver.gen7Items || mechanics.includes('gen7Items')
        : id >= 0x28a ? receiver.gen6Items || mechanics.includes('items') : receiver.laterItems;
  // (each priced as the game's own row has it: generations/item-prices.json)
  const ownItems = new Set(discData.items.map(item => item.id)), items = [], prices = require('./generations/item-prices.json').prices;
  for (const generation of [4, 6, 7]) {
    for (const item of require(`./generations/gen${generation}-items.json`).items) {
      const id = tradeConvert.itemFromColosseum(game, item.id);
      if (ownItems.has(id) || items.some(each => each.id === id) || item.id < 0x224) continue;
      // (`group`: the list's heading and the setting that turns it on, story-editor-page.js ITEM_GROUPS)
      const group = item.id >= 0x2a5 && item.id <= 0x2d5 ? 'mega' : item.id >= 0x2d6 && item.id <= 0x2f7 ? 'z'
        : item.id >= 0x2ec ? 'gen7' : item.id >= 0x28a ? 'gen6' : 'gen4';
      items.push({ id, name: item.name, price: prices[item.id] ?? 0, coupons: 0, group, available: takes && holds(item.id) });
    }
  }
  return { species, moves, items, partial: false };
}
// Each Pokémon's abilities as the player's battle rules play them, by the game's numbers: { id: [{ slot, name, doc,
// hidden, off }] }, slot 2 its hidden ability, the lists Edit Pokémon and the team builder offer (battle-data.js
// rulesSpecies). The disc's own text names only Ruby's abilities, so Breloom would have only Effect Spore: under
// generation 4's rules it has Poison Heal too, and Technician as its hidden ability. With the Hidden abilities
// mechanic off, the hidden one is the latest generation's, `off` (an edit may keep it for when it's on). A pack's
// Pokémon isn't here (the editor lists its pack's own).
function storyAbilities(discData, disc, laterSpecies, chosen) {
  const battle = battleData(disc), on = chosen.mechanics.includes('hiddenAbilities');
  const receiver = { ...tradeReceiver(discData.game), hiddenAbilities: on };
  const out = {};
  for (const each of [...discData.species, ...laterSpecies]) {
    if (each.pack) continue;
    const id = tradeConvert.speciesToColosseum(discData.game, each.id);
    const entry = battleDataModule.rulesSpecies(battle, chosen.battleRules, receiver, id);
    const named = list => (list || []).filter(ability => ability?.name);
    const list = named(entry?.abilities).filter(ability => on || ability.slot !== 2)
      .map(ability => ({ slot: ability.slot, name: ability.name, doc: ability.doc || '', ...(ability.slot === 2 ? { hidden: true } : {}) }));
    if (!list.some(ability => ability.slot === 2)) {
      const latest = named((battle.generations?.[7]?.species?.[id] || battle.generations?.[6]?.species?.[id])?.abilities).find(ability => ability.slot === 2);
      if (latest) list.push({ slot: 2, name: latest.name, doc: latest.doc || '', hidden: true, off: true });
    }
    if (list.length) out[each.id] = list;
  }
  return out;
}
// The game's entry of the store, with each version checked against the disc and summed up
function storyEditorState() {
  requireFeature('storyEditor', 'The Story editor');
  const data = storyDiscData(), game = data.game, entry = readStoryStore()[game];
  const versions = entry.versions.map(version => storyEdits.normalizeVersion(version, data));
  let takesEdits = true;
  try { takesEdits = !binaryReady() || onlineFeatures(config.repo).storyEdits; } catch (_) { /* not set up yet */ }
  return { game, active: entry.active, takesEdits, teams: storyTeamsDiffer(),
    versions: versions.map(version => ({ ...version, summary: storyEdits.summarize(data, version) })) };
}
// What makes the trainers' teams in the player's game other than the disc's, which the Story editor shows: a save whose
// randomized run changes Shadow Pokémon or trainers' Pokémon, and Difficulty's settings (the editor's page says so)
function storyTeamsDiffer() {
  let run = null;
  try { if (supports('randomizer')) run = saveRun(currentSaveDirectory(), config.game).run; } catch (_) { /* no save yet */ }
  const randomized = Boolean(run && (run.options & (randomizer.OPTIONS.randomizerShadow | randomizer.OPTIONS.randomizerTrainers)));
  const difficulty = supports('difficulty') && Boolean(port.difficultyValue(config.settings));
  return { randomized, difficulty, run, ...storyRunView(randomized || difficulty ? run : null, randomized || difficulty) };
}

// The Story editor's "Your run": the game's files of the trainers' Pokémon as it battles them (story-edits.js
// parseRunTeams), written the last time it applied the save's run or Difficulty (COLO_STORY_TEAMS, playGame). A file
// counts only while it is of the save's run and these settings (storyTeamsKey); `state` says why there's none:
// 'disc' the game plays the disc's teams, 'update' the game doesn't write the files, 'open' none is of the save's run
// and settings yet (open the save in the game once).
function storyTeamsFile(game) { return path.join(app.getPath('userData'), 'game-cache', `story-teams-${game}.txt`); }
function storyTeamsKey(settings = config.settings) {
  let packsStamp = 0;
  try { packsStamp = fs.statSync(pokemonPacksDirectory()).mtimeMs; } catch (_) { /* no packs folder */ }
  const value = JSON.stringify([port.difficultyValue(settings), generations.normalize(withFairyType(settings || {})), packsStamp]);
  return crypto.createHash('sha256').update(value).digest('hex').slice(0, 16);
}
function storyRunView(run, differs) {
  if (!differs) return { state: 'disc' };
  let writes = true;
  try { writes = !binaryReady() || onlineFeatures(config.repo).storyTeams; } catch (_) { /* not set up yet */ }
  if (!writes) return { state: 'update' };
  const game = config.game, data = storyDiscData(), key = storyTeamsKey();
  const want = run ? { seed: run.seed, options: run.options, generations: run.generations } : { seed: '00000000', options: 0, generations: 0 };
  const files = [], when = [];
  for (const suffix of game === 'xd' ? storyEdits.RUN_DECKS.map(kind => `-deck${kind}`) : ['']) {
    const file = `${storyTeamsFile(game)}${suffix}`;
    let text = null, stat = null;
    try { text = fs.readFileSync(file, 'utf8'); stat = fs.statSync(file); } catch (_) { continue; }
    const parsed = storyEdits.parseRunTeams(text);
    if (!parsed || parsed.game !== game || parsed.key !== key || parsed.run.seed !== want.seed || parsed.run.options !== want.options
      || parsed.run.generations !== want.generations) continue;
    files.push(parsed);
    when.push(stat.mtimeMs);
  }
  if (!files.length) return { state: 'open' };
  const { trainers, shadows, decks } = storyEdits.runTeams(data, files);
  return { state: 'ok', trainers, shadows, decks, when: Math.max(...when) };
}
// The version chosen for `game` as the game's file, or null with none chosen (or a game from before the editor). Online
// co-op (`coop`) plays the disc as it is: the other player's game can't be given the same version (the room carries only
// the host's Pokémon settings), and two games with other trainers part their battles (the game's host/netcoop.c).
function prepareStoryEdits(rom, root, game, folder, coop = false) {
  const file = path.join(folder, `story-edits-${game}.txt`);
  try {
    const entry = readStoryStore()[game], chosen = entry?.versions.find(version => version.id === entry.active);
    if (!chosen) { fs.rmSync(file, { force: true }); return null; }
    if (coop) {
      log(`Story editor: online co-op plays the disc's trainers and shops, without your edits ("${chosen.name}"), so both games have the same ones.`);
      return null;
    }
    if (!onlineFeatures(root, game).storyEdits) {
      log(`Story editor: this version of the game can't play your edits ("${chosen.name}"). Update the game to play with them.`);
      return null;
    }
    const data = storyDiscData(rom), version = storyEdits.normalizeVersion(chosen, data), { text, changes, skipped } = storyEdits.compileEdits(data, version);
    fs.writeFileSync(file, text);
    const { trainers, shadows, shops, quotes = 0, spots = 0, tms = 0, chests = 0 } = storyEdits.summarize(data, version);
    log(`Story editor: playing with "${version.name}" (${trainers} trainers, ${shadows} Shadow Pokémon, ${shops} shops, ${quotes} trainers with quotes, ${spots} Poké Spots, ${chests} chests and ${tms} TMs changed; ${changes} lines for the game).`);
    // what the edits have that this play doesn't: a generation's or a pack's Pokémon the settings leave out now
    const left = [[skipped.pokemon, 'Pokémon', 'their places keep the disc\'s'], [skipped.moves, 'moves'], [skipped.items, 'held items'], [skipped.goods, 'shop or chest items'], [skipped.shadows, 'added Shadow Pokémon']]
      .filter(([count]) => count).map(([count, what, how]) => `${count} ${what}${how ? ` (${how})` : ''}`);
    if (skipped.hidden) log(`Story editor: ${skipped.hidden} trainers' Pokémon have their first ability, not their hidden one: ${data.later.hidden?.ok ? 'turn on Hidden abilities under Settings → Later generations → Customize rules' : 'update the game'} to play with it.`);
    if (left.length) log(`Story editor: left out ${left.join(', ')}: ${skipped.shadows && !data.later.shadows?.ok ? 'update the game to play with them' : 'turn their generations or packs on under Settings → Later generations to play with them'}.`);
    return file;
  } catch (error) {
    log(`Story editor: couldn't use your edits (${error.message}). The game plays as the disc has it.`);
    return null;
  }
}

// A story's Play: no game left running is adopted while it starts and runs (the link file names this run's link), and
// the launcher listens for one again once it ends, however it ends
let storyStarting = 0;
async function play(installation = null, battle = null) {
  broadcast('jukebox-stop');  // the Jukebox's music and the game would share the sound device
  if (jukeboxWindowOpen()) jukeboxWindow.webContents.send('jukebox-stop');
  if (battle) return playGame(installation, battle);
  // the bag's item pictures, for every story start (Play, co-op, an earlier install); an online battle has no bag
  await ensureItemIcons();
  storyStarting++;
  try {
    // a soft reset starts the game again, as a console does, with no save backups between (the first run's and the last's)
    let result = await playGame(installation, battle);
    while (result?.softReset) result = await playGame(installation, battle, { restarted: true });
    return result;
  } finally { if (!--storyStarting) openAdoptLink(); }
}

async function playGame(installation = null, battle = null, { restarted = false } = {}) {
  const root = installation?.repo || requireRepo();
  const chosen = activeGame();
  if (battle && !supports('online')) throw new Error('Online battles are for Pokémon Colosseum for now.');
  // The player's choices, not the build's: an earlier install plays with them too.
  const own = installation ? { ...config.settings, textures: installation.settings?.textures ?? config.settings.textures } : config.settings;
  // Joining a co-op game: its Pokémon are the host's (together.withHostPokemon), so both games have the same ones
  const hostPokemon = !battle && playingTogether?.mode === 'join' ? playingTogether.pokemon : null;
  const settings = together.withHostPokemon(own, hostPokemon);
  if (hostPokemon) log(`Co-op: this game has the host's Pokémon (${together.pokemonText(withFairyType(settings))}); your own settings stay as they are for your own games.`);
  const rom = port.validateRom(installation?.rom || config.rom, chosen.id);
  if (!binaryReady(root)) throw new Error('Set up this version of the game before playing.');
  if (!hdVisualsReady(root, settings))
    throw new Error('HD visuals need to be set up. Return to the main screen to finish setup, or turn them off in Settings.');
  if (settings.textures) for (const name of port.dropLeftOutTextures(root, chosen.id)) log(`Removed ${name} from the HD texture pack: the game draws its own.`);
  if (pbrTexturesWanted(settings)) for (const name of port.dropLeftOutPbrTextures(pbrWork())) log(`Removed ${name} from the Battle Revolution HD textures: the model draws its own.`);
  if (supports('languagePacks')) await ensureLanguage(settings);
  // An online battle plays on no save: the memory card stays as it was.
  if (!battle && !restarted) makeSaveBackup('before-play');
  if (!battle) writeSlotInfos(chosen.id);   // what the game's list of saves shows (New Game, Continue)
  const cacheFolder = path.join(app.getPath('userData'), 'game-cache');
  fs.mkdirSync(cacheFolder, { recursive: true });
  const languageEnv = supports('languagePacks')
    ? await languagePacks.playEnvironment(settings, languageFolder(), { rom, game: chosen.id, cacheFolder, battle: Boolean(battle) }) : {};
  const shadowAnimations = !battle && chosen.id === 'colosseum' && settings.xdShadowMoves && settings.xdShadowAnimations
    ? require('./xd-shadow-animations').prepare(games.allFields(config).xd?.rom, cacheFolder, log) : null;
  const { file: packsFile, own: packPokemon } = preparePlayPacks(rom, cacheFolder, battle, settings);
  // its Pokémon's faces and sprites in HD, with the HD textures on
  const spriteFolder = packsFile && settings.textures && supports('hdTextures') ? await makeHdSprites(packsFile, path.join(cacheFolder, `hd-sprites-${chosen.id}`), chosen.id) : null;
  // what a co-op room hosted from this story tells the other player's launcher (hostPokemon)
  if (!battle) storyPokemon = together.pokemonRules(withFairyType(settings));
  // XD's story played as another hero: their field models, made once for the disc (hero-field.js); Colosseum's: the
  // Game Boy Advance heroes' battle models with Wes's Snag Machine motions (hero-snag.js)
  // the rides between places (Colosseum's motorcycle, XD's scooter) with each hero on them (hero-vehicle.js), made once
  // for the disc alongside them
  const heroVehiclesMade = supports('playAs') && !battle ? makeVehicles(rom, chosen.id) : null;
  const heroFields = supports('playAs') && !battle ? await makeFieldModels(rom, chosen.id) : null;
  const heroVehicles = heroVehiclesMade ? await heroVehiclesMade : null;
  // the Customize page's hero for the story, played whatever hero the save was made with
  let storyHero = !battle && supports('playAs') ? chosenStoryHero(chosen.id) : null;
  // an imported character takes Wes's place: the story plays as Wes, with the character's models in place of his
  const importedHero = storyHero && heroColors.hero(storyHero)?.imported ? await makeImportedHero(rom, storyHero, chosen.id) : null;
  if (storyHero && heroColors.hero(storyHero)?.imported && !importedHero) storyHero = null;
  if (storyHero) log(`The story plays as ${heroColors.hero(storyHero).label} (Customize).`);
  // the heroes in their Customize colours in the story (an online battle has each player's own: hero-bake.js)
  const storyColors = !battle && supports('customize') ? await makeStoryColors(rom, chosen.id, settings, root) : null;
  const mirorIcon = !battle && process.env.COLO_GAME_CORNER !== '0' ? await prepareMirorIcon(rom, chosen.id, cacheFolder, log) : null;
  // The game's own Settings screen writes its changes here (src/game-settings.js), each as it is made: they are kept as
  // they come, while the game runs, and one left by a game that crashed is kept now
  const gameSettingsFile = path.join(cacheFolder, 'game-settings.json');
  keepGameSettings(gameSettingsFile);
  // the Story editor's chosen version: its trainers' Pokémon and shops, written for the game (story-edits.js)
  const storyEditsFile = !battle && supports('storyEditor') ? prepareStoryEdits(rom, root, chosen.id, cacheFolder, Boolean(playingTogether)) : null;
  // (a co-op room hosted from this story isn't opened while it plays with edits: getHello below)
  if (!battle) storyEditsOn = Boolean(storyEditsFile);
  // The launcher link (src/game-link.js): the game shows its save to the Pokémon page over it and takes Shadowtrade's
  // commands (host/launcherlink.c, host/shadowtrade.c)
  if (!battle && trades().busy) throw new Error('Shadowtrade is changing your save. Play again in a moment.');
  // (waits for a definite answer: Windows soon gives the old game's pid to another program)
  const before = adopted ? { ...runningNote(), game: storyGame } : await heldGameForPlay();
  if (before) throw heldGameError(before, battle || playingTogether ? null : installation && installation === config.previousInstall ? 'playPrevious' : 'play');
  if (!battle) closeAdoptLink();
  const storyLink = !battle ? await openStoryLink(chosen.id) : null;
  const playEnv = { ...port.buildEnvironment(settings, rom, root, { shadowAnimations, customTextures: customTextureDirectory(), pbrTextures: pbrTextureFolder(settings), usumTextures: usumTextureFolder(settings),
    ...randomizerCapabilities(root, true, packPokemon > 0), game: chosen.id }),
    ...saves.gameDataEnvironment(), ...bindingsEnvironment(settings),
    ...languageEnv,
    ...(supports('gbaLink') ? gbaLink.environment(config.gba, settings, gbaBackupFolder()) : {}),
    ...(supports('quickMoves') ? { SMS_BUTTON_PROMPT_DIR: promptDirectory() } : {}),
    // e-Reader cards (host/ecard.c): the player's folder, and the card the Pokémon page chose for the next scan
    ...(!battle && supports('ecard') && config.ecardFolder ? { COLO_ECARD: config.ecardFolder, COLO_ECARD_NEXT: ecardNextFile() } : {}),
    ...(supports('randomizer') ? { COLO_RANDOMIZER_LOG: spoilerFile() } : {}),
    ...(heroFields ? { [chosen.id === 'xd' ? 'COLO_HERO_FIELD' : 'COLO_HERO_SNAG']: heroFields } : {}),
    ...(mirorIcon ? { COLO_MIROR_ICON: mirorIcon } : {}),
    ...(heroVehicles ? { COLO_HERO_VEHICLES: heroVehicles } : {}),
    ...(importedHero ? { COLO_PLAYER: 'wes', COLO_HERO_MODEL: importedHero } : storyHero ? { COLO_PLAYER: storyHero } : {}),
    ...(storyEditsFile ? { COLO_STORY_EDITS: storyEditsFile } : {}),
    // the trainers' Pokémon as the run battles them, for the Story editor's Your run (storyRunView); not a co-op story's,
    // which plays with the host's settings
    ...(!battle && !playingTogether && supports('storyEditor') ? { COLO_STORY_TEAMS: storyTeamsFile(chosen.id), COLO_STORY_TEAMS_KEY: storyTeamsKey(settings) } : {}),
    // The renderer's caches, in the launcher's own folder: its default place is shared with the Sunshine port's.
    // Another game's shaders are its own file.
    SMS_GX_SHADER_CACHE: path.join(cacheFolder, chosen.id === games.DEFAULT ? 'gx-programs.bin' : `gx-programs-${chosen.id}.bin`),
    SMS_TEXTURE_PACK_CACHE: path.join(cacheFolder, 'texture-mips'),
    COLO_SETTINGS_SAVE: gameSettingsFile,
    ...(!battle ? { COLO_CHEATS_SAVE: path.join(app.getPath('userData'), chosen.id === games.DEFAULT ? 'cheats.txt' : `cheats-${chosen.id}.txt`) } : {}),
    ...(storyLink ? { ...storyLink.environment(), COLO_LINK_FILE: gameLinkFile() } : {}),
    ...(battle ? { COLO_ONLINE: String(battle.port), COLO_SKIP_MOVIES: '1', COLO_NOCARD: '1' } : {}),
    // the song the player chose for this game's online battles (Online page), in the ones they play, watch and replay
    ...(battle && onlineMusic(chosen.id) ? { COLO_ONLINE_MUSIC: String(onlineMusic(chosen.id)) } : {}),
    // online co-op (src/together.js): hosting or joining the story, for this play only
    ...(!battle && playingTogether ? together.environment(playingTogether) : {}),
    ...(config.settings.discordPresence && supports('discordPresence') ? { COLO_PRESENCE: '1' } : {}),
    // B+X+START: the game closes with SOFT_RESET_EXIT and play starts it again (an online battle's game just closes)
    ...(!battle ? { COLO_SOFT_RESET: 'restart' } : {}),
    ...(packsFile ? { COLO_POKEMON_PACKS: packsFile } : {}),
    // the walks of the Pokémon that follows the player (said with it off too: the game's own Settings turn it on)
    ...(supports('follower') ? { COLO_POKEMON_WALKS: walksFile() } : {}),
    // the 3DS games' Mega Evolution effect, made with the 3DS models (without it a Pokémon Mega Evolves as Castform changes)
    ...(supports('pbrAssets') && port.megaEffectFile(usumModels()) ? { COLO_MEGA_EFFECT: port.megaEffectFile(usumModels()) } : {}),
    // the bag's item pictures (ensureItemIcons); none made: none looked for
    COLO_ITEM_SPRITES: supports('pbrAssets') && port.itemIconsReady(itemIconsFolder()) ? itemIconsFolder() : '0',
    // the player's own music in place of the game's songs (soundtrack.js), online battles too: each game plays it only on its own
    // speakers, and the battle's sync (its random draws and its state's digest, the port's host/onlinedigest.c) has no sound in it
    ...(games.supports(chosen.id, 'soundtrack') ? soundtrack.environment(soundtrackDirectory(chosen.id)) : {}) };
  // the HD sprites, read after every HD pack, so a pack's own image of one (the Battle Revolution pack's faces) wins
  if (spriteFolder && playEnv.SMS_TEXTURE_PACKS !== undefined)
    playEnv.SMS_TEXTURE_PACKS = [...(playEnv.SMS_TEXTURE_PACKS && playEnv.SMS_TEXTURE_PACKS !== '0' ? [playEnv.SMS_TEXTURE_PACKS] : []), spriteFolder].join(';');
  // an online battle's players in their colours: the HD images made for them, read before the HD pack's
  if (battle?.looks?.length && playEnv.SMS_TEXTURE_PACKS && playEnv.SMS_TEXTURE_PACKS !== '0') playEnv.SMS_TEXTURE_PACKS = [...battle.looks, playEnv.SMS_TEXTURE_PACKS].join(';');
  // the story's heroes in their colours: their repainted textures, read before any other pack's (with no HD pack too)
  if (storyColors && playEnv.SMS_TEXTURE_PACKS !== undefined)
    playEnv.SMS_TEXTURE_PACKS = [storyColors, ...(playEnv.SMS_TEXTURE_PACKS && playEnv.SMS_TEXTURE_PACKS !== '0' ? [playEnv.SMS_TEXTURE_PACKS] : [])].join(';');
  const recordedTools = game.toolRoot(root, undefined, chosen.id);
  const env = recordedTools ? buildTools.environmentAtRoot(recordedTools, playEnv) : toolEnv(playEnv);
  const cmd = port.gameRunCommand(root, rom, process.platform, env, undefined, chosen.id);
  const startedAt = Date.now();
  startPresence(startedAt, Boolean(battle));
  const settingsWatch = setInterval(() => keepGameSettings(gameSettingsFile), GAME_SETTINGS_POLL_MS);
  if (!battle) storyGame = chosen.id;
  let softReset = false;
  try {
    const running = launch(cmd.command, cmd.args, { cwd: cmd.cwd, env: cmd.env }, playLabel(), true);
    // (launch has started it by now: its pid, kept while it runs, for a launcher opened after this one closes)
    if (!battle && active?.label === playLabel() && active.child?.pid) noteGameRunning(chosen.id, active.child.pid, cmd.command);
    const result = await running;
    softReset = Boolean(result?.softReset);
    return result;
  } catch (error) {
    // Stop game ends it on purpose: that is no failure to report.
    if (!wasStopped(startedAt)) {
      noteCrashReport(error, startedAt);
      if (own.renderer === 'vulkan' && vulkanDeviceLost(error)) offerOpengl(error,
        battle || playingTogether ? null : installation && installation === config.previousInstall ? 'playPrevious' : 'play');
      throw error;
    }
    log('Stopped the game.');
    return { ok: true };
  } finally {
    stopPresence();
    clearInterval(settingsWatch);
    keepGameSettings(gameSettingsFile);
    if (!battle) {
      storyGame = null;
      closeStoryLink(storyLink);
      forgetGameRunning(process.pid);
      broadcast('pokemon-changed', chosen.id);
      // trades waiting for the save can go to the card now
      setTimeout(() => { syncTrades(); if (onlineTradesInstance?.state.journal.length) syncOnlineTrades(); if (localTradesInstance?.state.journal.length) syncLocalTrades(); }, 0);
    }
    if (!battle && !softReset) {
      try { makeSaveBackup('after-play'); }
      catch (error) { log(`Save backup failed: ${error.message}`); }
    }
  }
}

// The changes made on the game's own Settings screen, kept as the player's settings (src/game-settings.js): looked for
// this often while the game runs, so each is saved, and shows in Settings, moments after it is made.
const GAME_SETTINGS_POLL_MS = 500;
function keepGameSettings(file) {
  if (!fs.existsSync(file)) return;
  const changes = gameSettings.take(file);
  const said = gameSettings.describe(config.settings, changes);
  if (!said) return;
  config.settings = port.normalizeSettings({ ...config.settings, ...changes });
  try {
    saveConfig();
    log(`Kept the settings changed in the game: ${said}.`);
    if (changes.pokemonFollow) ensureWalks();
  } catch (error) { log(`Could not keep the settings changed in the game: ${error.message}`); }
  broadcast('settings-changed', null);   // the renderer reads the state again
}

// --- The Pokémon page and Shadowtrade (src/save-pokemon.js, src/shadowtrade.js). The page shows the chosen game's save:
// while that game's story runs, the game's own live picture (sent over the launcher link, src/game-link.js), else the
// card. Shadowtrade changes a save the same two ways: the card only while its game is closed, the running game by a
// command it carries out and saves itself.
let storyGame = null;            // the game whose story is running ('colosseum' or 'xd'), or null
let storyLive = null;            // its live picture and commands (shadowtrade.LiveGame), while it runs
let storyCoop = null;            // live co-op room controller (together.wireLiveHost) for the running story
let storyPokemon = null;         // the running story's Pokémon (together.pokemonRules), for a co-op room hosted from it
let storyEditsOn = false;        // the running story plays with the Story editor's edits, which online co-op can't share
let playingTogetherRelay = null; // relay for a game launched via playTogether()
let playingTogetherState = null; // active room snapshot while playTogether() is running
let shadowtradeTrades = null;
let shadowtradeTimer = null;
const SHADOWTRADE_SYNC_MS = 2 * 60 * 1000;
const LIVE_REFRESH_MS = 250;     // the Pokémon page is told of a change at most this often

// The link to the story's game, for this run: open before the game starts (it connects as it starts)
async function openStoryLink(game) {
  closeStoryLink(storyLive?.link);
  const link = new GameLink({ log });
  await link.listen();
  writeGameLink(link);
  wireStoryLive(link, game);
  link.on('hello', hello => log(`The game is linked to the launcher (${[...hello.caps].join(', ') || 'no features'}).`));
  return link;
}

// The running story's live picture over `link`: the Pokémon page follows it, and trades and arrivals waiting for the save
// go to the game once its save is in
function liveHostGame() {
  return storyGame && storyLive?.link?.hello?.caps?.has('coop-host.1') ? storyGame : null;
}
function togetherSnapshot(active = storyCoop?.state() || playingTogetherState || null) {
  const chosen = activeGame();
  const build = together.coopBuild(chosen.id, game.installed(config.repo, config.game));
  return { ...together.remembered(config.together), active, liveGame: liveHostGame(), game: chosen.id, build };
}
function broadcastTogether(active = storyCoop?.state() || playingTogetherState || null) {
  broadcast('together-state', togetherSnapshot(active));
}
function wireStoryLive(link, gameId) {
  let refresh = null, synced = false, onlineSynced = false, localSynced = false;
  storyLive = new shadowtrade.LiveGame(link, { onChange: ({ whole, closed }) => {
    if (!refresh) refresh = setTimeout(() => { refresh = null; broadcast('pokemon-changed', gameId); }, LIVE_REFRESH_MS);
    if (closed) return;
    // a live game can take trades that were waiting for it: once its save is in, and when it changes
    const pending = trades().state.journal.some(entry => entry.game === gameId && ['received', 'giving', 'taking'].includes(entry.stage));
    if (pending && storyLive?.current()?.head.loaded && (whole || !synced)) { synced = true; syncTrades(); }
    const tradesWaiting = onlineTradesInstance?.state.journal.some(entry => entry.game === gameId);
    if (tradesWaiting && storyLive?.current()?.head.loaded && storyLive.current().head.safe && !onlineSynced) { onlineSynced = true; syncOnlineTrades(); }
    const localWaiting = localTradesInstance?.state.journal.some(entry => entry.sides.some(side => side.game === gameId));
    if (localWaiting && storyLive?.current()?.head.loaded && storyLive.current().head.safe && !localSynced) { localSynced = true; syncLocalTrades(); }
    if (storyLive?.current()?.head.loaded && storyLive.current().head.safe) deliverArrivals();
  } });
  link.on('hello', () => broadcastTogether());
  link.on('close', () => broadcastTogether(playingTogetherState || null));
  storyCoop = together.wireLiveHost(link, {
    game: gameId,
    getHello: (overrideName, options = {}) => {
      // (shown in the game's Co-op tab: 127 characters at most, plain letters)
      if (storyEditsOn) throw new Error('This story plays with your Story editor edits, which co-op can\'t share. Turn off Play with this version, then play again.');
      const installed = game.installed(config.repo, gameId);
      const build = together.coopBuild(gameId, installed);
      return {
        name: together.name(overrideName || config.online?.trainer),
        game: gameId,
        build,
        version: installed?.gameVersion || '',
        launcher: app.getVersion(),
        listed: options.listed !== undefined ? Boolean(options.listed) : Boolean(config.together?.listed),
        // the Pokémon the running game was started with, which the joining game then has too
        pokemon: storyPokemon || together.pokemonRules(withFairyType(config.settings))
      };
    },
    createRelay: () => new CoopRelay({ fetch: (...args) => net.fetch(...args) }),
    copy: code => clipboard.writeText(code),
    onState: state => broadcastTogether(state || playingTogetherState || null),
    onListed: listed => {
      config.together = together.remembered({ ...config.together, listed });
      saveConfig();
      if (playingTogetherRelay) {
        playingTogetherRelay.setListed(listed);
        if (playingTogetherState) {
          playingTogetherState = { ...playingTogetherState, listed: Boolean(listed) };
          broadcastTogether(playingTogetherState);
        }
      } else if (!storyCoop?.state()) {
        broadcastTogether();
      }
    },
    onExternalStop: () => {
      if (playingTogetherRelay) {
        try { playingTogetherRelay.close(); } catch (_) {}
        playingTogetherRelay = null;
        playingTogetherState = null;
        broadcastTogether(null);
      }
    },
    log
  });
}

// --- A game left running. The launcher closing while its game plays leaves the game running (before-quit), and its link
// goes with the launcher. The game links again to the launcher opened next (host/launcherlink.c, COLO_LINK_FILE): the
// launcher keeps the port:token it listens on in the game-link file, and a game that links to it while nothing plays is
// taken as the running story (adopted), so trades go through the game, which saves them itself, and not round it into
// the card (which the game would save over). The game's pid is kept in game-running.json while it plays, so a game that
// can't link again (a build from before) still keeps the card from being changed under it until it closes.
const gameLinkFile = () => path.join(app.getPath('userData'), 'game-link');
const gameRunningFile = () => path.join(app.getPath('userData'), 'game-running.json');
const RUNNING_KEPT_MS = 3 * 864e5;   // a pid noted longer ago than this is taken as another program's by now
let adoptLink = null, adopted = false, heldCache = null, adoptEpoch = 0;

function writeAtomicText(file, text) {
  const temporary = `${file}.${process.pid}.tmp`;
  fs.writeFileSync(temporary, text, { mode: 0o600 });
  try { fs.renameSync(temporary, file); } catch (error) {
    if (process.platform !== 'win32') throw error;
    fs.rmSync(file, { force: true });
    fs.renameSync(temporary, file);
  }
}
function writeGameLink(link) {
  try { writeAtomicText(gameLinkFile(), `${link.port}:${link.token}\n`); } catch (error) { log(`Launcher link: couldn't write the link file (${error.message}).`); }
}
function noteGameRunning(game, pid, command) {
  heldCache = null;
  try { writeAtomicText(gameRunningFile(), JSON.stringify({ game, pid, exe: path.basename(command), launcher: process.pid, at: Date.now() })); }
  catch (error) { log(`Couldn't note the running game (${error.message}).`); }
}
// the note gone: the game closed (launcher: only the note this launcher wrote)
function forgetGameRunning(launcher = null) {
  heldCache = null;
  try {
    if (launcher !== null && JSON.parse(fs.readFileSync(gameRunningFile(), 'utf8')).launcher !== launcher) return;
  } catch (_) { /* none, or unreadable: gone either way */ }
  fs.rmSync(gameRunningFile(), { force: true });
}
// Whether pid is the game: it is running, and (where that can be read) it is the game's program, not another that has
// its pid since
const gameProcessNames = new Map();   // pid -> whether it is the game's program (Windows: tasklist's answer)
function gameProcessAlive(running) {
  try { process.kill(running.pid, 0); } catch (error) { if (error.code !== 'EPERM') return false; }
  if (process.platform === 'linux') {
    try { return heldGameCheck.sameProgram(path.basename(fs.readlinkSync(`/proc/${running.pid}/exe`)), running.exe, 'linux'); } catch (_) { return true; }
  }
  if (process.platform === 'win32' && running.exe) {
    // Windows soon gives a pid to another program: its image name says (until it answers, taken as the game)
    const key = `${running.pid}:${running.exe}`;
    if (!gameProcessNames.has(key)) {
      gameProcessNames.set(key, true);
      execFile('tasklist', ['/FI', `PID eq ${running.pid}`, '/FO', 'CSV', '/NH'], { windowsHide: true, timeout: 8000 }, (error, stdout) => {
        if (error) return;
        const name = String(stdout).split(/\r?\n/).map(line => line.split('","')[0].replace(/^"/, '')).find(Boolean) || '';
        const same = name.toLowerCase() === running.exe.toLowerCase();
        gameProcessNames.set(key, same);
        if (!same) { heldCache = null; broadcast('pokemon-changed', running.game); }
      });
    }
    return gameProcessNames.get(key);
  }
  return true;
}
// A game this launcher didn't start that is still running and isn't linked to it: { game, pid } or null. Its save is
// left alone while it runs (Online Trades, Shadowtrade, trades between your games and Import wait), since the game
// would save over a change made to the card.
function heldGame() {
  if (adopted || (active?.child && isPlayLabel(active.label))) return null;
  if (heldCache && Date.now() - heldCache.at < 2000) return heldCache.value;
  let value = null;
  try {
    const running = JSON.parse(fs.readFileSync(gameRunningFile(), 'utf8'));
    const stale = !Number.isInteger(running?.pid) || running.launcher === process.pid || Date.now() - running.at > RUNNING_KEPT_MS || !gameProcessAlive(running);
    if (stale) forgetGameRunning();
    else value = { game: running.game, pid: running.pid };
  } catch (_) { /* no game noted */ }
  heldCache = { at: Date.now(), value };
  return value;
}
function runningNote() {
  try { return JSON.parse(fs.readFileSync(gameRunningFile(), 'utf8')) || null; } catch (_) { return null; }
}
// Play's heldGame: it waits for the program's name, where heldGame takes the pid as the game's until Windows answers, so
// Play isn't refused for a pid another program has since. A name that can't be read is taken as not the game's (and
// logged), so Play isn't refused for it either. { game, pid, exe, at } or null.
async function heldGameForPlay() {
  if (adopted || (active?.child && isPlayLabel(active.label))) return null;
  const running = runningNote();
  if (!running) return null;
  const gone = () => { forgetGameRunning(); broadcast('pokemon-changed', running.game); return null; };
  if (!Number.isInteger(running.pid) || running.launcher === process.pid || !(Date.now() - running.at <= RUNNING_KEPT_MS)) return gone();
  try { process.kill(running.pid, 0); } catch (error) { if (error.code !== 'EPERM') return gone(); }
  const name = await heldGameCheck.programName(running.pid);
  if (name === null) {
    log(`Couldn't tell whether ${shortGameName(running.game)} from before is still running (process ${running.pid}): playing anyway.`);
    return null;
  }
  const same = heldGameCheck.sameProgram(name, running.exe || name);
  if (running.exe) gameProcessNames.set(`${running.pid}:${running.exe}`, same);
  heldCache = null;
  if (!same) return gone();
  return { game: running.game, pid: running.pid, exe: running.exe, at: running.at };
}
// Play refused for a game still running from before: how long ago it started, and a button that ends it and plays
// (offerCloseGame), as a game that hangs with no window can't be closed otherwise. `again` is what the button then plays,
// as for Use OpenGL.
function heldGameError(held, again) {
  const ago = Number.isFinite(held.at) ? heldGameCheck.startedAgo(held.at) : null;
  const closable = Number.isInteger(held.pid);
  const error = Object.assign(new Error(`${shortGameName(held.game)} is still running from before (${ago ? `it started ${ago}, and ` : 'it '}` +
    `was open when the launcher closed). Close it first, then play.${closable ? ' Close the old game ends it for you, even when you can\'t see its window.' : ''}`),
  { noReport: true });
  offerCloseGame(closable ? error : null, held, again);
  return error;
}
const heldMessage = game => `${shortGameName(game)} is still running from before (it was open when the launcher closed). Your Pokémon wait until it links to the launcher or closes.`;

// Listening for a game left running, while nothing plays: the link file names this link
const adoptable = () => !adoptLink && !storyGame && !storyLive && !storyStarting && app.isReady();
async function openAdoptLink() {
  if (!adoptable()) return;
  const epoch = adoptEpoch;
  const link = new GameLink({ log });
  try { await link.listen(); } catch (error) { log(`Launcher link: ${error.message}`); return; }
  if (!adoptable() || epoch !== adoptEpoch) { link.close(); return; }
  adoptLink = link;
  writeGameLink(link);
  link.on('hello', hello => {
    const game = games.ids().includes(hello.game) ? hello.game : null;
    if (!game || storyGame || adoptLink !== link) { log('Launcher link: a game linked while another plays: let go.'); closeAdoptLink(); openAdoptLink(); return; }
    adopted = true;
    storyGame = game;
    heldCache = null;
    wireStoryLive(link, game);
    log(`${shortGameName(game)} was already running (it was open when the launcher closed): it's linked to the launcher again, and trades go through the game (${[...hello.caps].join(', ') || 'no features'}).`);
    broadcast('pokemon-changed', game);
  });
  link.on('close', () => {
    if (adoptLink !== link || !adopted) return;
    // the game closed, or let the link go
    const game = storyGame;
    adopted = false;
    storyGame = null;
    adoptLink = null;
    closeStoryLink(link);
    forgetGameRunning();
    log(`${shortGameName(game)} closed (the game that was running from before).`);
    broadcast('pokemon-changed', game);
    setTimeout(() => { syncTrades(); if (onlineTradesInstance?.state.journal.length) syncOnlineTrades(); if (localTradesInstance?.state.journal.length) syncLocalTrades(); }, 0);
    try { makeSaveBackup('after-play'); } catch (error) { log(`Save backup failed: ${error.message}`); }
    openAdoptLink();
  });
}
function closeAdoptLink() {
  adoptEpoch++;
  const link = adoptLink;
  if (!link) return;
  adoptLink = null;
  if (adopted) { adopted = false; storyGame = null; }
  closeStoryLink(link);
}

function closeStoryLink(link) {
  if (!link) return;
  link.close();
  if (storyLive?.link === link) {
    storyLive = null;
    storyCoop?.stop(false);
    storyCoop = null;
  }
}
function trades() {
  if (!shadowtradeTrades) shadowtradeTrades = new shadowtrade.Shadowtrade({ folder: path.join(app.getPath('userData'), 'shadowtrade'),
    fetch: (...args) => net.fetch(...args), log, onChange: view => broadcast('shadowtrade', view), arrivals: arrivals(),
    takesLater: game => tradeReceiver(game).laterPokemon, takesGen6: game => tradeReceiver(game).gen6Pokemon,
    takesGen7: game => tradeReceiver(game).gen7Pokemon });
  return shadowtradeTrades;
}

// --- Arrivals (src/arrivals.js): each Pokémon a trade brought, shown by the running game (its P★DA-style notice, a trade
// evolution, then a card with "Open PC" or "Close"); a trade made with the game closed is shown the next time it runs.
let arrivalsInstance = null, arrivalNames = null, arrivalRetryAt = 0;
const ARRIVAL_RETRY_MS = 60 * 1000;
function arrivals() {
  if (!arrivalsInstance) arrivalsInstance = new Arrivals({ folder: path.join(app.getPath('userData'), 'arrivals'), log,
    onChange: () => { arrivalRetryAt = 0; setTimeout(deliverArrivals, 0); },
    describe: describeArrival,
    trainerOf: game => (storyGame === game ? storyLive?.current()?.model?.trainerId : null) ?? savePokemon.readCard(saveDirectoryOf(game), game)?.trainerId ?? null,
    onRestored: entry => broadcast('pokemon-changed', entry.game),
    onDone: (entry, result) => {
      log(`Trades: the game showed ${entry.kind === 'shadowtrade' ? 'the Shadow Pokémon' : 'the Pokémon'} from ${entry.from || 'the trade'}${result.evolved ? `, which evolved` : ''}.`);
      if (entry.kind === 'trade' && entry.tradeId) onlineTrades().arrived(entry.tradeId, result);
      if (entry.kind === 'local' && entry.tradeId) localTrades().arrived(entry.tradeId, result);
      broadcast('pokemon-changed', entry.game);
    } });
  return arrivalsInstance;
}

function deliverArrivals() {
  const game = storyGame;
  if (!game || !arrivalsInstance?.pending(game).length || arrivalsInstance.busy || Date.now() < arrivalRetryAt) return;
  const access = onlineTradeAccess(game);
  if (access?.mode !== 'live' || !storyLive.current()?.head.safe) return;
  arrivalsInstance.deliver(game, access).then(() => { if (arrivalsInstance.pending(game).length) arrivalRetryAt = Date.now() + ARRIVAL_RETRY_MS; })
    .catch(error => { arrivalRetryAt = Date.now() + ARRIVAL_RETRY_MS; log(`Trades: ${error.message}`); });
}

// The names, base stats and sprites the game's card shows, read once (the Pokédex for the game's species, the team builder's
// battle data, by Colosseum's numbers, for moves, items and abilities); null pieces when a disc isn't there.
function arrivalData(game) {
  if (arrivalNames?.game === game) return arrivalNames;
  arrivalNames = { game, dex: new Map(), battle: null };
  try { if (game === config.game) for (const entry of pokedexList(port.validateRom(config.rom, game)).species) arrivalNames.dex.set(entry.id, entry); }
  catch (error) { log(`Trades: no Pokédex for the game's card (${error.message}).`); }
  try { arrivalNames.battle = battleData(teamDisc()); } catch (_) { /* moves by number */ }
  return arrivalNames;
}

// A Pokédex sprite as the game takes it: RGBA, no larger than 192 pixels across
function arrivalArt(url) {
  if (!url) return null;
  const listed = listImageBytes(url);
  let image = listed ? nativeImage.createFromBuffer(listed) : /^data:/.test(url) ? nativeImage.createFromDataURL(url) : nativeImage.createFromPath(url.replace(/^file:\/\//, ''));
  if (image.isEmpty()) return null;
  const { width, height } = image.getSize(), scale = Math.min(1, 192 / Math.max(width, height));
  if (scale < 1) image = image.resize({ width: Math.round(width * scale), height: Math.round(height * scale), quality: 'best' });
  const size = image.getSize(), bgra = image.toBitmap(), rgba = Buffer.alloc(bgra.length);
  for (let i = 0; i < bgra.length; i += 4) {
    const a = bgra[i + 3], un = v => (a ? Math.min(255, Math.round(v * 255 / a)) : 0);   // (straight alpha, as the game blends it)
    rgba[i] = un(bgra[i + 2]); rgba[i + 1] = un(bgra[i + 1]); rgba[i + 2] = un(bgra[i]); rgba[i + 3] = a;
  }
  return { width: size.width, height: size.height, rgba };
}

function describeArrival(entry) {
  const bytes = Buffer.from(entry.data || '', 'base64');
  if (!bytes.length) return { lines: [], art: [] };
  const data = arrivalData(entry.game), own = tradeSummary(entry.game, bytes), colosseum = tradeSummary(entry.game, bytes, 'colosseum');
  const moves = new Map((data.battle?.moves || []).map(move => [move.id, move])), items = new Map((data.battle?.items || []).map(item => [item.id, item.name]));
  // the battle data's species are by Colosseum's numbers
  const names = {
    species: id => {
      const shown = data.dex.get(id);
      if (!shown) return null;
      const row = data.battle?.species?.[tradeConvert.speciesToColosseum(entry.game, id)] || {};
      return { name: shown.name, types: shown.types, stats: shown.stats, gender: row.gender, abilities: row.abilities };
    },
    move: id => moves.get(id) || null,
    item: id => items.get(id) || null
  };
  // moves and items by Colosseum's numbers (the battle data's), the rest by the game's own
  const shown = { ...own, moves: colosseum.moves, item: colosseum.item };
  const shadow = Boolean(tradeConvert.read(entry.game, bytes).shadowNow);
  const lines = arrivalLines({ summary: shown, names, kind: entry.kind, from: entry.from, evolvesInto: entry.evolvesInto, shadow });
  const art = [arrivalArt(data.dex.get(own.species)?.sprite)];
  if (entry.evolvesInto) art.push(arrivalArt(data.dex.get(entry.evolvesInto)?.sprite));
  return { lines, art };
}
// Whether a game's installed build takes Shadowtrade: each received Shadow Pokémon on an entry of its own, past the
// save's own tables too (host/shadowtrade.c). Earlier builds would read a received XD Shadow's entry as empty, so the
// launcher trades only for a build that has it, by its log line in the game file.
const shadowtradeBinaries = new Map();
function shadowtradeReady(game) {
  try {
    const root = games.allFields(config)[game]?.repo;
    if (!root || !binaryReady(root, game)) return false;
    const file = binaryOf(root, game), { mtimeMs } = fs.statSync(file);
    const known = shadowtradeBinaries.get(file);
    if (known?.mtimeMs === mtimeMs) return known.ready;
    const ready = fs.readFileSync(file).includes('shadowtrade: entries past the save');
    shadowtradeBinaries.set(file, { mtimeMs, ready });
    return ready;
  } catch (_) { return false; }
}

function saveDirectoryOf(game) { return game === config.game ? currentSaveDirectory() : cardDirectory(game); }
function saveRandomized(game) { try { return Boolean(saveRun(saveDirectoryOf(game), game).run); } catch (_) { return false; } }

// How a game's save can be reached now: the running game's (once it has a save loaded and sends its live picture), the card
// while that game isn't running, or null.
function tradeAccess(game) {
  if (storyGame !== game && heldGame()?.game === game) return null;
  const randomized = saveRandomized(game);
  if (!shadowtradeReady(game) && storyGame !== game) return null;
  if (storyGame === game) {
    const live = storyLive?.current();
    if (!live?.head.loaded || !(live.head.entries >= 2) || !storyLive.link.has('shadowtrade.2')) return null;
    let cardTrainerId = null;
    try { cardTrainerId = savePokemon.readCard(saveDirectoryOf(game), game)?.trainerId ?? null; } catch (_) { /* no card save: the game's is new */ }
    return shadowtrade.liveAccess({ game, live: storyLive, cardTrainerId, randomized, onWaiting: () => broadcast('shadowtrade-waiting', game) });
  }
  return shadowtrade.cardAccess({ game, saveDir: saveDirectoryOf(game), randomized,
    backup: reason => {
      const result = saves.backupSaves(saveDirectoryOf(game), saves.backupRoot(), reason);
      if (!result.empty) log(`Saved ${result.count} memory card file(s) to ${result.directory}`);
    } });
}

// What the Pokémon page shows: the chosen game's save, where it came from, each Pokémon with why it can't go to
// Shadowtrade (null when it can), and the trades.
// --- e-Reader cards (src/ecards.js): the folder's cards with what the save has won of each, and the card the next scan
// gives, chosen on the Pokémon page. The game reads the choice from COLO_ECARD_NEXT at its next scan and empties it.
function ecardNextFile() { return path.join(app.getPath('userData'), 'ecard-next.txt'); }
// The launcher's own e-Reader folder, for cards imported into it
function ecardImportFolder() { return path.join(app.getPath('userData'), 'ecards'); }
function ecardState() {
  const folder = config.ecardFolder;
  let plain = null;
  if (folder) try { plain = savePokemon.cardCopies(saveDirectoryOf('colosseum'), 'colosseum').copies[0]?.ctx.plain || null; } catch (_) { /* no save yet */ }
  let next = '';
  try { next = path.basename(fs.readFileSync(ecardNextFile(), 'utf8').trim()); } catch (_) { /* none chosen */ }
  return { folder, cards: folder ? ecards.list(folder, plain) : [], next, running: storyGame === 'colosseum' };
}
function ecardChooseNext(file) {
  const folder = config.ecardFolder;
  if (!folder) throw new Error('Choose your e-Reader card folder first.');
  if (file === null) { fs.rmSync(ecardNextFile(), { force: true }); return ecardState(); }
  if (typeof file !== 'string' || path.basename(file) !== file || !/\.raw$/i.test(file) || !fs.existsSync(path.join(folder, file)))
    throw new Error('That card isn\'t in your e-Reader card folder.');
  fs.mkdirSync(path.dirname(ecardNextFile()), { recursive: true });
  fs.writeFileSync(ecardNextFile(), path.join(folder, file));
  return ecardState();
}

const pageCard = savePokemon.createCardReader();

function preloadPokemon() {
  const fields = games.allFields(config), discs = {};
  for (const game of [config.game, ...games.ids().filter(id => id !== config.game)]) {
    // Warm each card once. Opening the Pokémon tab checks the active slot and file stamps again.
    setImmediate(() => {
      try { pageCard(cardDirectory(game), game); } catch (_) { /* retry and report errors on the page */ }
    });
    try { discs[game] = port.validateRom(fields[game]?.rom, game); } catch (_) { /* not set up */ }
  }
  if (!Object.keys(discs).length) return;
  const settings = generations.normalize(config.settings);
  const looks = { ...modelLooks(), listing: true, bodyOnly: true };
  const key = previewKey(discs.colosseum, settings, looks), revision = modelRevision;
  let worker;
  try {
    worker = new Worker(path.join(__dirname, 'pokemon-preload-worker.js'), { workerData: { discs, settings, looks } });
  } catch (error) {
    log(`Could not preload Pokémon data: ${error.message}`);
    return;
  }
  worker.on('message', ({ rom, species, sprites, shinySprites, battle, preview }) => {
    if (battle) battleData.remember(rom, battle);
    else if (preview) {
      if (revision === modelRevision) previewCache ||= { key, ...require('node:v8').deserialize(preview) };
    } else pokedexData.remember(rom, species, sprites, shinySprites);
  });
  worker.on('error', error => log(`Could not preload Pokémon data: ${error.message}`));
}

// Both games share the later generations, but have their own disc sprites, IDs and pack registry.
function saveSpecies(game, { editorSettings, includeDex = true } = {}) {
  const rom = port.validateRom(config.rom, game);
  const species = includeDex ? withHdSprites(rom, pokedexData.list(rom), false)
    .map(({ id, national, name, types, abilities, stats, sprite, spriteShiny }) =>
      ({ id, national, name, types, abilities, stats, sprite: asListImage(sprite), spriteShiny: asListImage(spriteShiny) })) : [];
  const result = { species, packs: [], custom: [] };
  if (game !== games.DEFAULT && !teamDiscReady()) return result;
  try {
    const disc = packsDisc(rom, 'Pokémon packs are read');
    // The party previews requested settings. The editor supplies the rules the installed game can play.
    const loaded = readPokemonPacks(disc, editorSettings ?? config.settings, { respectBinary: false, preview: 'save' });
    result.custom = loaded.pokemon;
    if (!includeDex) return result;
    const all = [...loaded.pokemon, ...loaded.generationPokemon];
    // XD's native Bonsly has no National number on disc. Build just its missing picker row.
    if (editorSettings && game === 'xd' && !all.some(each => each.id === savePokemonEdit.XD_BONSLY_COLO)) {
      const bonsly = loaded.packTables.later.makeSpecies(generations.numberOfSpecies(savePokemonEdit.XD_BONSLY_COLO));
      if (bonsly) all.push(bonsly.looks);
    }
    const byNational = new Map(species.map(entry => [entry.national, entry]));
    result.packs = pokemonPacks.pokedexEntries(all, loaded.tables).map((entry, i) => {
      const { base, images } = all[i], fallback = byNational.get(base.national);
      return { ...entry, speciesId: tradeConvert.speciesFromColosseum(game, entry.packId),
        sprite: images.body ? listImageUrl(images.body) : fallback?.sprite || null,
        spriteShiny: images.bodyShiny ? listImageUrl(images.bodyShiny) : images.body ? null : fallback?.spriteShiny || null };
    });
    pokemonPacks.applyBuiltToPokedex(species, result.packs, loaded);
  } catch (_) { /* the disc species are still usable without packs */ }
  return result;
}

// A new pack or a restored registry can change what a species ID means without changing slots.
// Only inspect files inside packs on explicit refreshes, never on every live game update.
let packFilesStamp = '';
function pokemonPackStamp(game, checkPacks) {
  if (checkPacks) {
    packFilesStamp = pokemonPacks.previewStamp(pokemonPacksDirectory());
    refreshCustomSprites();
  }
  const registry = path.join(cardDirectory(game), pokemonPacks.REGISTRY_FILE);
  return [pokemonPacksDirectory(), registry].map(file => {
    try {
      const stat = fs.statSync(file, { throwIfNoEntry: false });
      return stat ? [stat.ino, stat.size, stat.mtimeMs, stat.ctimeMs].join(':') : '-';
    } catch (_) { return '-'; }
  }).concat(packFilesStamp, customSpriteRevision).join('/');
}

function pokemonPage(checkPacks = false) {
  const game = config.game;
  let model = null, source = null, notice = null, canTrade = true;
  const live = storyGame === game ? storyLive?.current() : null;
  if (live?.model) {
    model = live.model; source = 'live';
    if (!(live.head.safe && live.head.canSave)) notice = 'A trade happens once you are walking around in the field, outside menus, battles and scenes.';
  } else {
    try { model = pageCard(saveDirectoryOf(game), game); source = model ? 'card' : null; } catch (error) { notice = error.message; }
    if (storyGame === game) {
      canTrade = false;
      notice = live ? 'Continue your save in the game to see its Pokémon as they are now and trade.'
        : 'This is your last save. This version of the game can\'t trade while it runs: update the game, or trade once it closes.';
    } else if (heldGame()?.game === game) {
      canTrade = false;
      notice = `This is your last save. ${heldMessage(game)}`;
    }
  }
  if (canTrade && model && !(source === 'live' ? live.head.entries >= 2 : shadowtradeReady(game))) {
    canTrade = false;
    notice = notice || (binaryReady(games.allFields(config)[game]?.repo, game) ? 'Update the game to use Shadowtrade: this version of it can\'t take a traded Shadow Pokémon.' : 'Set up the game to use Shadowtrade.');
  }
  if (model) {
    const each = pokemon => pokemon && { ...pokemon, forms: formChoices(game, pokemon), tradeProblem: savePokemon.offerProblem(model, pokemon),
      tradeLater: pokemon.shadow && savePokemon.shadowtradeKind(game, pokemon.species) === 'later',
      tradeGen6: pokemon.shadow && savePokemon.shadowtradeKind(game, pokemon.species) === 'gen6',
      tradeGen7: pokemon.shadow && savePokemon.shadowtradeKind(game, pokemon.species) === 'gen7' };
    model = { ...model, party: model.party.map(each), boxes: model.boxes.map(box => ({ ...box, pokemon: box.pokemon.map(each) })) };
  }
  const gameRunning = storyGame === game || heldGame()?.game === game;
  const slot = playsSaveSlots(game) ? saves.activeSlot(process.env, process.platform, game) : 1;
  return { game, slot, packStamp: pokemonPackStamp(game, checkPacks), source, model, notice, canTrade: canTrade && Boolean(model), canEdit: Boolean(model) && !gameRunning, gameRunning,
    pool: shadowtrade.poolFor(game, saveRandomized(game)), trades: trades().view(), live: live?.head || null };
}

// --- Change form (src/forms.js): the forms a save's Pokémon can change into, with the Generation 5 and 6 Pokémon
// setting (a form with stats of its own is a Pokémon of its own then), and the change, made in the save with the game
// closed. For now in place of the Reveal Glass, DNA Splicers and the rest, which the story has no way to get.
function formChoices(game, pokemon) {
  try {
    if (pokemon.egg || !(config.settings?.generationPokemon || []).map(Number).includes(6)) return null;
    const data = generations.load(6), species = tradeConvert.speciesToColosseum(game, pokemon.species);
    const changer = forms.changerOf(forms.numberOf(species), data);
    if (!changer) return null;
    return { by: changer.by, current: forms.numberOf(species),
      choices: changer.forms.map(number => ({ number, name: data.species[number]?.name || `#${number}` })) };
  } catch (_) { return null; }
}
function changeForm(place, identity, to) {
  const game = config.game;
  if (storyGame === game) throw new Error(`Close ${shortGameName(game)} first: its form changes in your save while the game is closed.`);
  const data = generations.load(6);
  const done = savePokemon.editCard(saveDirectoryOf(game), game, ctx => {
    const found = savePokemon.findPokemon(ctx, identity, place);
    return found ? forms.changeForm(found.bytes, game, Number(to), data, tradeConvert) : null;
  });
  if (!done) throw new Error('That Pokémon isn\'t in your save any more: refresh the page.');
  log(`Change form: ${done.name} (${done.by}), in ${shortGameName(game)}'s save`);
  return done;
}

function syncTrades() {
  if (trades().busy) return trades().busy.catch(() => {});
  return trades().sync(tradeAccess).catch(error => log(`Shadowtrade: ${error.message}`));
}

// While the game runs with a Shadowtrade waiting for its save, the server is asked more often, so a Pokémon matched to it
// shows in the game soon after (arrivals); otherwise every SHADOWTRADE_SYNC_MS.
const SHADOWTRADE_LIVE_SYNC_MS = 30 * 1000;
let shadowtradeSlowAt = 0;
function startShadowtrade() {
  clearInterval(shadowtradeTimer);
  shadowtradeSlowAt = Date.now();
  shadowtradeTimer = setInterval(() => {
    const now = Date.now(), slow = now - shadowtradeSlowAt >= SHADOWTRADE_SYNC_MS;
    const waitingLive = Boolean(storyGame && storyLive) && trades().state.journal.some(entry => entry.game === storyGame);
    if (trades().state.journal.length && (slow || waitingLive)) syncTrades();
    if (slow) { shadowtradeSlowAt = now; if (onlineTrades().state.journal.length) syncOnlineTrades(); }
    if (localTrades().state.journal.length) syncLocalTrades();
    deliverArrivals();
  }, SHADOWTRADE_LIVE_SYNC_MS);
  if (trades().state.journal.length) syncTrades();
  if (onlineTrades().state.journal.length) syncOnlineTrades();
  if (localTrades().state.journal.length) syncLocalTrades();
}

// --- Online Trades (src/online-trades.js): a trade code, a trade window on the Pokémon page, and the swap. The save is
// reached as Shadowtrade reaches it: the running game's (a build whose hello says trade.1) or the card.
let onlineTradesInstance = null;
function onlineTrades() {
  if (!onlineTradesInstance) onlineTradesInstance = new OnlineTrades({ folder: path.join(app.getPath('userData'), 'online-trades'),
    url: shadowtrade.serverUrl(), fetch: (...args) => net.fetch(...args), log, onChange: view => broadcast('online-trades', view),
    accessFor: onlineTradeAccess, receiverFor: tradeReceiver, launcher: app.getVersion(), arrivals: arrivals(),
    unavailable: game => (storyGame !== game && heldGame()?.game === game ? heldMessage(game) : null),
    name: game => { try { return (storyGame === game ? storyLive?.current()?.model?.trainer : null) || savePokemon.readCard(saveDirectoryOf(game), game)?.trainer || 'Trainer'; } catch (_) { return 'Trainer'; } } });
  return onlineTradesInstance;
}

// The WISHMAKER Jirachi gift (src/bonus-disc.js): from the player's Bonus Disc, the one chosen before or one they choose
// now (kept for next time); or, for a player without the disc, the same gift written out in the launcher
// (bonusDisc.builtIn), which makes the same Jirachi. null when they cancel.
async function bonusGift() {
  if (config.bonusDisc && fs.existsSync(config.bonusDisc)) {
    try { return bonusDisc.read(config.bonusDisc); } catch (error) { log(`The Bonus Disc couldn't be read: ${error.message}`); }
  }
  const { response } = await dialog.showMessageBox(window, { type: 'question', buttons: ['Choose Bonus Disc…', 'Continue without it', 'Cancel'],
    defaultId: 0, cancelId: 2, message: 'Use your Pokémon Colosseum Bonus Disc?',
    detail: "Jirachi is made from your own copy of the Bonus Disc (an .iso, .gcm or .ciso of PC6E01). Without one, the launcher makes the same Jirachi from what it knows of the disc's gift." });
  if (response === 2) return null;
  if (response === 1) {
    log('WISHMAKER Jirachi: made without the Bonus Disc.');
    return bonusDisc.builtIn();
  }
  const chosen = await dialog.showOpenDialog(window, { title: 'Choose a copy of your Pokémon Colosseum Bonus Disc',
    filters: [{ name: 'GameCube discs', extensions: ['iso', 'gcm', 'ciso'] }, { name: 'All files', extensions: ['*'] }], properties: ['openFile'] });
  if (chosen.canceled || !chosen.filePaths[0]) return null;
  const gift = bonusDisc.read(chosen.filePaths[0]);
  config.bonusDisc = chosen.filePaths[0];
  saveConfig();
  return gift;
}

function onlineTradeAccess(game) {
  if (storyGame !== game && heldGame()?.game === game) return null;
  if (storyGame === game) {
    const live = storyLive?.current();
    if (!live?.head.loaded || !storyLive.link.has('trade.1')) return null;
    let cardTrainerId = null;
    try { cardTrainerId = savePokemon.readCard(saveDirectoryOf(game), game)?.trainerId ?? null; } catch (_) { /* no card save: the game's is new */ }
    return shadowtrade.liveAccess({ game, live: storyLive, cardTrainerId, onWaiting: () => broadcast('shadowtrade-waiting', game) });
  }
  return shadowtrade.cardAccess({ game, saveDir: saveDirectoryOf(game),
    backup: reason => {
      const result = saves.backupSaves(saveDirectoryOf(game), saves.backupRoot(), reason);
      if (!result.empty) log(`Saved ${result.count} memory card file(s) to ${result.directory}`);
    } });
}

// What a game's save can take (src/trade-convert.js problems): the fourth generation's Pokémon, moves and held items only
// with the settings that put them in the game
function tradeReceiver(game) {
  const settings = config.settings || {}, gens = (settings.generationPokemon || []).map(Number);
  const later = gens.includes(4), gen6 = gens.includes(6), gen7 = gens.includes(7);
  const rules = Number(settings.battleRules) || 0;
  return { game, laterPokemon: later, laterMoves: later || rules >= 4, laterItems: rules >= 4,
    gen6Pokemon: gen6, gen6Moves: gen6 || rules >= 6, gen6Items: rules >= 6,
    gen7Pokemon: gen7, gen7Moves: gen7 || rules >= 7, gen7Items: rules >= 7 };
}

function syncOnlineTrades() {
  return onlineTrades().sync().catch(error => log(`Online Trades: ${error.message}`));
}

// --- Trades between your games (src/local-trades.js): a Pokémon of your Colosseum save for one of your XD save, in the
// trade window on the Pokémon page. Each save is reached as Online Trades reach it: the running game's (one at a time)
// or its card; a game with no save yet can't trade.
let localTradesInstance = null, localSyncing = null;
function localTrades() {
  if (!localTradesInstance) localTradesInstance = new LocalTrades({ folder: path.join(app.getPath('userData'), 'local-trades'), log,
    onChange: () => broadcast('local-trades', localTradesInstance.view(config.game)),
    accessFor: localTradeAccess, viewAccessFor: localTradeViewAccess, unavailable: localTradeUnavailable, receiverFor: tradeReceiver, arrivals: arrivals() });
  return localTradesInstance;
}

const shortGameName = game => (game === 'xd' ? 'XD' : 'Colosseum');
function localTradeViewAccess(game) {
  const access = onlineTradeAccess(game);
  if (access?.mode !== 'card') return access;
  return { mode: 'card', read: () => {
    const model = pageCard(saveDirectoryOf(game), game);
    return model && { model };
  } };
}

function localTradeAccess(game) {
  const access = onlineTradeAccess(game);
  if (access?.mode === 'card') { try { if (!access.read()) return null; } catch (_) { return null; } }
  return access;
}
function localTradeUnavailable(game) {
  const name = shortGameName(game);
  if (storyGame !== game && heldGame()?.game === game) return heldMessage(game);
  if (storyGame === game) {
    if (!storyLive?.current()?.head.loaded) return `${name} is running: continue your save in it, and its Pokémon show here.`;
    if (!storyLive.link.has('trade.1')) return `This version of ${name} can't trade while it runs: update it, or close it and trade.`;
  }
  return `There's no ${name} save yet: play ${name} and save once, and you can trade between your games.`;
}

function syncLocalTrades() {
  if (localSyncing) return localSyncing;
  localSyncing = localTrades().sync().catch(error => log(`Trades between your games: ${error.message}`)).finally(() => { localSyncing = null; });
  return localSyncing;
}

// --- Import from a GBA, DS or 3DS save (src/save-import.js): the Pokémon page's Import button opens one, shows its party
// and boxes, and copies the Pokémon picked into the chosen game's save, reached as Online Trades reach it (the card, or
// the running game). The file is only read. A Diamond, Pearl or Platinum save needs the Generation 4 Pokémon setting
// (tradeReceiver); a Black or White save's and a 3DS save's Pokémon each say what they need.
let importing = null;   // { file, read: save-import's reading of it, game: the game it was opened for }
const IMPORT_KINDS = {
  gba: { name: 'GBA save', games: 'Ruby, Sapphire, Emerald, FireRed or LeafGreen', extensions: ['sav', 'srm'] },
  ds: { name: 'DS save', games: 'Diamond, Pearl or Platinum', extensions: ['sav', 'srm', 'dsv'] },
  bw: { name: 'DS save', games: 'Black, White, Black 2 or White 2', extensions: ['sav', 'srm', 'dsv'] },
  // (the decrypted "main" file JKSM and Checkpoint copy has no extension)
  '3ds': { name: '3DS save', games: 'X, Y, Omega Ruby, Alpha Sapphire, Sun, Moon, Ultra Sun or Ultra Moon: the decrypted "main" file', extensions: ['*'] }
};
// What the game takes (tradeReceiver), and whether its Hidden abilities mechanic is on (a hidden ability's mark)
function importReceiver(game) {
  let hiddenAbilities = false;
  try { hiddenAbilities = generations.normalize(withFairyType(config.settings || {})).mechanics.includes('hiddenAbilities'); } catch (_) { /* as off */ }
  return { ...tradeReceiver(game), hiddenAbilities };
}
// Why the chosen game can't import from that kind of save now, or null
function importProblem(kind) {
  if (kind === 'ds' && !tradeReceiver(config.game).laterPokemon)
    return 'Turn on Generation 4 Pokémon first, under Settings → Later generations: Pokémon from a DS save need it.';
  return null;
}
// The Pokémon already in the chosen game's save, by species:personality:trainer (the page's model)
function importKeys() {
  const model = pokemonPage().model;
  return new Set(model ? [...model.party, ...model.boxes.flatMap(box => box.pokemon)].filter(Boolean).map(each => each.key) : []);
}
function importView() {
  const game = config.game, problems = Object.fromEntries(Object.keys(IMPORT_KINDS).map(kind => [kind, importProblem(kind)]));
  if (!importing || importing.game !== game) return { game, problems, file: null };
  const receiver = importReceiver(game), keys = importKeys(), read = importing.read;
  const each = (entry, place) => {
    if (!entry) return null;
    const judged = saveImport.judge(entry, receiver);
    let bytes = judged.bytes, shown = null;
    try { bytes ||= tradeConvert.write(game, judged.pokemon); shown = tradeSummary(game, bytes, game); } catch (_) { /* damaged: no picture of it */ }
    const at = game === 'xd' ? savePokemon.XD.at : savePokemon.COLOSSEUM.at;
    const already = Boolean(judged.bytes) && keys.has(`${bytes.readUInt16BE(at.species)}:${bytes.readUInt32BE(at.rnd) >>> 0}:${bytes.readUInt32BE(at.trainer) >>> 0}`);
    return { ...place, summary: shown ? { ...shown, evolvesInto: 0 } : null, problems: judged.problems, notes: judged.notes, already,
      canImport: Boolean(judged.bytes) && !already };
  };
  return { game, problems, file: { name: path.basename(importing.file), kind: read.kind, gameName: read.gameName, trainer: read.trainer, trainerId: read.trainerId,
    party: read.party.map((entry, slot) => each(entry, { area: 'party', box: 0, slot })),
    boxes: read.boxes.map((box, b) => ({ name: box.name, pokemon: box.pokemon.map((entry, slot) => each(entry, { area: 'box', box: b, slot })) })) } };
}
async function importOpen(kind) {
  const about = IMPORT_KINDS[kind];
  if (!about) throw new Error('No such kind of save.');
  const problem = importProblem(kind);
  if (problem) throw new Error(problem);
  const chosen = await dialog.showOpenDialog(window, { title: `Import from a ${about.name} (${about.games})`, properties: ['openFile'],
    filters: [{ name: `${about.name}s`, extensions: about.extensions }, { name: 'All files', extensions: ['*'] }] });
  if (chosen.canceled || !chosen.filePaths.length) return importView();
  const read = saveImport.readFile(chosen.filePaths[0]);
  if (read.kind !== kind) {
    const other = importProblem(read.kind);
    if (other) throw new Error(`That's a ${IMPORT_KINDS[read.kind].name}. ${other}`);
  }
  importing = { file: chosen.filePaths[0], read, game: config.game };
  log(`Import: opened ${path.basename(chosen.filePaths[0])} (${read.gameName}, ${read.trainer}).`);
  return importView();
}
// The Pokémon at each place of the open file, copied into the chosen game's save one at a time; stops at the first the
// save can't take. Returns { view, results: [{ place, ok, nickname, area, box, slot, code, message }] }.
async function importPokemon(places) {
  if (!importing || importing.game !== config.game) throw new Error('Open a GBA, DS or 3DS save first.');
  const game = config.game, problem = importProblem(importing.read.kind);
  if (problem) throw new Error(problem);
  if (storyGame === game && !storyLive?.current()?.head.loaded) throw new Error(`${shortGameName(game)} is running: continue your save in it first, or close it.`);
  if (storyGame !== game && heldGame()?.game === game) throw new Error(heldMessage(game));
  // the card is backed up once, before the first Pokémon goes in
  let backedUp = false;
  const access = storyGame === game ? onlineTradeAccess(game) : shadowtrade.cardAccess({ game, saveDir: saveDirectoryOf(game), backup: () => {
    if (backedUp) return;
    backedUp = true;
    const result = saves.backupSaves(saveDirectoryOf(game), saves.backupRoot(), 'before-import');
    if (!result.empty) log(`Saved ${result.count} memory card file(s) to ${result.directory}`);
  } });
  if (!access) throw new Error(`This version of ${shortGameName(game)} can't take a Pokémon while it runs: update it, or close it and import.`);
  if (access.mode === 'card' && !access.read()) throw new Error(`There's no ${shortGameName(game)} save yet: play and save once, then import.`);
  const receiver = importReceiver(game), results = [];
  for (const place of places) {
    const list = place.area === 'party' ? importing.read.party : importing.read.boxes[place.box]?.pokemon;
    const entry = list?.[place.slot];
    if (!entry) continue;
    const judged = saveImport.judge(entry, receiver), nickname = entry.pokemon.nicknameText || 'It';
    if (!judged.bytes) { results.push({ place, ok: false, nickname, message: judged.problems[0] }); continue; }
    const at = game === 'xd' ? savePokemon.XD.at : savePokemon.COLOSSEUM.at, bytes = judged.bytes;
    const identity = { species: bytes.readUInt16BE(at.species), rnd: bytes.readUInt32BE(at.rnd), trainer: bytes.readUInt32BE(at.trainer) };
    if (access.has(identity)) { results.push({ place, ok: false, nickname, code: 'already', message: 'It\'s in your save already.' }); continue; }
    const given = await access.tradeGive(bytes);
    if (!given.ok) {
      results.push({ place, ok: false, nickname, code: given.code, message: given.code === 'full' ? 'Your party and PC boxes are full.' : `The game couldn't take it (${given.code}).` });
      if (['full', 'timeout', 'save', 'unknown'].includes(given.code)) break;
      continue;
    }
    results.push({ place, ok: true, nickname, area: given.area, box: given.box, slot: given.slot });
    log(`Import: ${nickname} from ${importing.read.gameName} is in your ${shortGameName(game)} save (${given.area === 'party' ? 'party' : `box ${given.box + 1}`}).`);
  }
  broadcast('pokemon-changed');
  return { view: importView(), results };
}

// --- Edit a Pokémon in the save (src/save-pokemon-edit.js): only while that game is closed. Reads the Pokémon and the
// disc's moves/items/species/pack data for the editor, validates and backs up the save before writing changes back.
function saveEditCatalog(game, editing = true) {
  const editorSettings = withFairyType(config.settings || {});
  const chosen = generations.normalize(editorSettings);
  const receiver = {
    ...tradeReceiver(game),
    // The game's item rows follow the individual switches, including overrides of the rules preset.
    gen6Items: chosen.mechanics.includes('items'),
    gen7Items: chosen.mechanics.includes('gen7Items'),
    megaItems: chosen.mechanics.includes('megaEvolution'), zItems: chosen.mechanics.includes('zMoves'),
    fairyType: Boolean(chosen.fairyType),
    hiddenAbilities: chosen.mechanics.includes('hiddenAbilities'),
    gen6Stats: chosen.mechanics.includes('gen6Stats'),
    physicalSpecialSplit: chosen.mechanics.includes('physicalSpecialSplit')
  };
  const battleRules = chosen.battleRules;
  let battle = null;
  if (teamDiscReady()) {
    try {
      const rom = teamDisc(), raw = battleData(rom);
      battle = { ...raw, fairy: fairyBattleData(rom),
        categories: Object.fromEntries(generations.available().filter(each => each.generation > generations.COLOSSEUM_RULES)
          .map(each => [each.generation, generations.moveCategories(each.generation)])) };
    } catch (_) { /* fallback below */ }
  }
  battle ||= savePokemonEdit.fallbackBattleData();

  // Sprites, stats and pack species (all keyed by Colosseum species ID so the editor handles Colosseum and XD alike).
  const dexByColosseum = new Map();
  let packSpecies = [];
  try {
    const list = saveSpecies(game, { editorSettings, includeDex: editing });
    for (const entry of [...list.packs, ...list.species]) {
      const id = tradeConvert.speciesToColosseum(game, entry.speciesId ?? entry.id);
      // Under older rules, a generated row can carry its stand-in's abilities. List the editor's regular abilities.
      const row = entry.status?.kind === 'generation' && battleDataModule.rulesSpecies(battle, battleRules, receiver, id);
      const abilities = row?.abilities?.filter(a => a.slot < 2).map(a => a.name) || entry.abilities;
      dexByColosseum.set(id, { id, national: entry.national, name: entry.name, types: entry.types, abilities, stats: entry.stats, sprite: entry.sprite, spriteShiny: entry.spriteShiny || null });
    }
    const packSprite = new Map((list.packs || []).map(entry => [entry.pack?.key, entry]));
    if (list.custom.length) {
      const ownAbilities = new Map();
      for (const entry of Object.values(battle.species || {})) for (const a of entry.abilities || []) ownAbilities.set(a.id, a);
      for (const each of list.custom) {
        const listed = packSprite.get(each.key);
        const rawAbs = [each.row[0x32], each.row[0x33]].map((aid, slot) => aid && {
          slot, id: aid, name: ownAbilities.get(aid)?.name || listed?.abilities?.[slot] || `Ability #${aid}`, doc: ownAbilities.get(aid)?.doc || ''
        }).filter(Boolean).filter((a, i, arr) => !i || a.id !== arr[0].id);
        const packEntry = {
          id: each.id,
          national: each.base.national,
          name: listed?.name || pokedexNames.displayName(each.name),
          types: listed?.types || [],
          stats: Array.from({ length: 6 }, (_, i) => each.row.readUInt16BE(0x84 + i * 2)),
          gender: each.row[0x02],
          growthRate: savePokemonEdit.GROWTH[each.row[0x00]] || 'mediumFast',
          abilities: rawAbs.length ? rawAbs : [{ slot: 0, id: 0, name: listed?.abilities?.[0] || '—', doc: '' }],
          sprite: listed?.sprite || null,
          spriteShiny: listed?.spriteShiny || null,
          pack: true
        };
        packSpecies.push(packEntry);
        dexByColosseum.set(each.id, { id: each.id, national: packEntry.national, name: packEntry.name, types: packEntry.types,
          abilities: packEntry.abilities.map(a => a.name), stats: packEntry.stats, sprite: packEntry.sprite, spriteShiny: packEntry.spriteShiny, pack: true });
      }
    }
  } catch (_) { /* without disc sprites/packs */ }

  // Merge sprites into fallback dex entries if needed.
  if (editing && battle.fallback) {
    for (const entry of battle.dex) {
      const found = dexByColosseum.get(entry.id);
      if (found) Object.assign(entry, { sprite: found.sprite, spriteShiny: found.spriteShiny || null });
      else dexByColosseum.set(entry.id, entry);
    }
    // Without Colosseum's disc the bundled lists are the only source of later Pokémon.
    // Each includes earlier generations, so prefer the active rules and filter by the Pokémon's own generation.
    const order = battleRules >= 7 ? [7, 6, 4] : (battleRules >= 6 || receiver.gen6Stats) ? [6, 4, 7] : [4, 6, 7];
    for (const gen of order) for (const entry of battle.generations[gen].dex) {
      const native = game === 'xd' && entry.id === savePokemonEdit.XD_BONSLY_COLO;
      if ((native || chosen.generationPokemon.includes(entry.generation)) && !dexByColosseum.has(entry.id)) dexByColosseum.set(entry.id, entry);
    }
  }
  const items = battle.saveItems.filter(item => !saveItems.problem(item.id, receiver));
  return { game, receiver, battleRules, battle, items, dex: [...dexByColosseum.values()], packSpecies, ...(editing ? editFormsCatalog([...dexByColosseum.values()]) : {}) };
}

// The editor's Form and Variant: families of a Pokémon and its forms that are Pokémon of their own (generation 6's
// numbers 10000 on: Deoxys' Formes, Rotom's appliances, Therian Formes...), as lists of species ids the save can have, and
// each Pokémon's looks the 3DS conversion made (src/pokemon-packs.js formModels' kinds: its other forms, its female
// model), by National number: [{ value, label }], value as the game's forced variant (save-pokemon-edit.js).
function editFormsCatalog(dex) {
  const byNational = new Map(), ids = new Set(dex.map(entry => entry.id));
  for (const entry of dex) if (entry.national && entry.national < generations.FIRST_FORM && !entry.pack && !byNational.has(entry.national)) byNational.set(entry.national, entry.id);
  const families = [];
  // (generation 6's file's forms, and generation 7's own after them, 10878 on)
  const g6 = generations.load(6), g7 = generations.load(7);
  const formSpecies = [...Object.entries(g6.species), ...Object.entries(g7.species).filter(([number]) => !g6.species[number])];
  const grouped = new Map(), formNames = {};
  for (const [number, spec] of formSpecies) {
    if (Number(number) < generations.FIRST_FORM || !spec.formOf) continue;
    const id = generations.speciesId(Number(number));
    if (!ids.has(id)) continue;
    /* its name in the Form list: Showdown's "Rotom-Heat" as "Rotom (Heat)", as each form's row is named the Pokémon's */
    const [base, ...forme] = String(spec.name || '').split('-');
    if (forme.length) formNames[id] = `${base} (${forme.join(' ')})`;
    if (!grouped.has(spec.formOf)) grouped.set(spec.formOf, []);
    grouped.get(spec.formOf).push(id);
  }
  for (const [base, forms] of grouped) if (byNational.has(base)) families.push([byNational.get(base), ...forms]);
  const variants = {}, withRows = new Set(grouped.keys());   /* (a Pokémon whose forms are rows: its Form, not a look) */
  // the forms that are rows, by their base and folder: without generation 6's Pokémon on (no rows in the game), such a
  // form is a look only, its base's types, stats and abilities kept (an Alola form's Ice type needs its row)
  const rowFolders = new Map();
  for (const [number, spec] of formSpecies) {
    if (Number(number) < generations.FIRST_FORM || !spec.formOf || !spec.folder) continue;
    if (!rowFolders.has(spec.formOf)) rowFolders.set(spec.formOf, new Set());
    rowFolders.get(spec.formOf).add(spec.folder);
  }
  const sources = modelSources();
  for (const national of byNational.keys()) {
    if ([201, 351, 386].includes(national)) continue;   /* (the disc's own forms are those Pokémon's) */
    let listed = [];
    try { listed = JSON.parse(fs.readFileSync(path.join(usumModels(), String(national), 'forms', 'forms.json'), 'utf8')); } catch { /* none made */ }
    const looks = [];
    // a female one's model to Arceus: Battle Revolution's, where the game shows it (a Generation 4 Pokémon's, or with
    // Replace all models the game's own Pokémon's), as pokemonPacks.formModels leaves the 3DS games' out
    const sourceOf = modelSourcesLib.sourceOf(sources, national);
    const pbrFemale = national < pokemonPacks.FIRST_3DS && sourceOf === 'pbr'
      && fs.existsSync(path.join(pbrModels(), String(national), pokemonPacks.FILES.femaleModel));
    if (pbrFemale) looks.push({ value: 0x80, label: 'Female model' });
    for (const each of Array.isArray(listed) ? listed : []) {
      if (!Number.isInteger(each.form) || each.form < 0 || each.form > 0x7f) continue;
      if (each.female && national < pokemonPacks.FIRST_3DS && sourceOf !== '3ds') continue;
      const folder = String(each.folder || ''), dir = path.join(usumModels(), String(national), 'forms', folder);
      if (!fs.existsSync(path.join(dir, pokemonPacks.FILES.model))) continue;
      const hasBody = fs.existsSync(path.join(dir, pokemonPacks.FILES.body)) || fs.existsSync(path.join(dir, pokemonPacks.FILES.face));
      const hasShiny = fs.existsSync(path.join(dir, pokemonPacks.FILES.bodyShiny)) || fs.existsSync(path.join(dir, pokemonPacks.FILES.faceShiny));
      const art = hasBody ? { sprite: `${TEXTURE_SCHEME}://form/${national}/${folder}/normal`, ...(hasShiny ? { spriteShiny: `${TEXTURE_SCHEME}://form/${national}/${folder}/shiny` } : {}) } : {};
      if (each.female && !each.form) looks.push({ value: 0x80, label: 'Female model', ...art });
      else if (!each.female && each.kind === 'form' && !withRows.has(national)) {
        looks.push({ value: each.form, label: `${each.name || folder}${rowFolders.get(national)?.has(folder) ? ' (look only)' : ''}`, ...art });
      }
      // a Mega Evolution's, a Primal Reversion's or a battle form's (Zen Mode, Blade Forme) as a look only: its model,
      // with the Pokémon's own stats, types and ability, as a Pokémon really in that form shows it in battle anyway
      else if (!each.female && (each.kind === 'mega' || each.kind === 'battle')) looks.push({ value: each.form, label: `${each.name || folder} (look only)`, ...art });
    }
    if (looks.length) variants[national] = [{ value: 0, label: 'Standard look' }, ...looks];
  }
  return { formFamilies: families, formNames, variants };
}

function editOptionsFor(catalog) {
  const packMap = new Map(catalog.packSpecies.map(p => [p.id, p]));
  const battle = catalog.battle, rules = catalog.battleRules;
  const moveList = rules >= 6 ? (battle.generations?.[6]?.moves || battle.generations?.[4]?.moves || battle.moves || [])
    : rules >= 4 ? (battle.generations?.[4]?.moves || battle.moves || []) : (battle.moves || []);
  const ppByMove = new Map(moveList.map(m => [m.id, m.pp]));
  // Include Gen 4, Gen 5-6 and Fairy move PPs even when battleRules is lower.
  for (const list of [battle.generations?.[4]?.moves, battle.generations?.[6]?.moves, battle.fairy?.moves]) {
    for (const m of list || []) if (!ppByMove.has(m.id)) ppByMove.set(m.id, m.pp);
  }
  const speciesInfo = id => {
    const pack = packMap.get(id);
    if (pack) return { id: pack.id, name: pack.name, stats: pack.stats, growthRate: pack.growthRate, gender: pack.gender, abilityCount: Math.max(1, pack.abilities.length), hasHidden: false };
    const base = savePokemonEdit.defaultSpeciesInfo(id, { gen6Stats: Boolean(catalog.receiver?.gen6Stats) });
    if (!base) return null;
    // (the entry the editor shows, as the rules play it: Gen 7 rules give Pelipper Drizzle as its second ability)
    const discRow = battleDataModule.rulesSpecies(battle, rules, catalog.receiver, id)
      || battle.species?.[id]
      || battle.generations?.[6]?.species?.[id]
      || battle.generations?.[4]?.species?.[id];
    if (!discRow) return base;
    const regularCount = (discRow.abilities || []).filter(a => a.slot < 2).length;
    const hasHidden = Boolean(discRow.hidden || (discRow.abilities || []).some(a => a.slot === 2) || base.hasHidden);
    return { ...base, gender: discRow.gender ?? base.gender, abilityCount: Math.max(1, regularCount || base.abilityCount), hasHidden };
  };
  return { receiver: catalog.receiver, speciesInfo, movePp: id => ppByMove.get(id) || savePokemonEdit.defaultMovePp(id), allowedPackSpecies: new Set(packMap.keys()) };
}

function assertCanEditSave(game) {
  if (storyGame === game || heldGame()?.game === game) throw new Error(`Close ${shortGameName(game)} before editing a Pokémon in your save.`);
  if (shadowtradeTrades?.busy || onlineTradesInstance?.server?.trade || localTradesInstance?.state?.journal?.length)
    throw new Error('Wait for the trade in progress to finish before editing a Pokémon.');
}

function pokemonEditOpen(place) {
  const game = config.game;
  assertCanEditSave(game);
  const where = { area: place?.area === 'box' ? 'box' : 'party', box: Number(place?.box) || 0, slot: Number(place?.slot) || 0 };
  const { copies } = savePokemon.cardCopies(saveDirectoryOf(game), game);
  if (!copies.length) throw new Error(`There is no ${shortGameName(game)} save yet: play and save once first.`);
  const catalog = saveEditCatalog(game);
  const options = editOptionsFor(catalog);
  const read = savePokemonEdit.readSlot(copies[0].ctx, where, options);
  if (read.pokemon.egg) throw new Error('Eggs can\'t be edited.');
  // A Pokémon from a disabled generation still needs its name, sprite and forms.
  if (!catalog.dex.some(entry => entry.id === read.pokemon.species)) {
    try {
      const all = catalog.battle.fallback ? catalog.battle.generations[7].dex : generationDex(teamDisc(), 7);
      const entry = all.find(each => each.id === read.pokemon.species);
      if (entry) {
        // Gen 7 supplies the artwork, but the stats must match what saving this Pokémon will write.
        catalog.dex.push({ ...entry, stats: options.speciesInfo(entry.id)?.stats ?? entry.stats });
        Object.assign(catalog, editFormsCatalog(catalog.dex));
      }
    } catch (_) { /* no sprite available */ }
  }
  const model = savePokemon.model(copies[0].ctx);
  const boxName = where.area === 'box' ? (model.boxes[where.box]?.name || `BOX ${where.box + 1}`) : null;
  // (the editor's Size slider: only where the game draws sizes and Pokémon sizes is on)
  const sizes = games.supports(game, 'pokemonSizes') && Boolean(config.settings.pokemonSizes);
  return { game, boxName, ...read, catalog, sizes };
}

function pokemonEditSave(payload) {
  const game = config.game;
  assertCanEditSave(game);
  const saveDir = saveDirectoryOf(game);
  const where = { area: payload?.place?.area === 'box' ? 'box' : 'party', box: Number(payload?.place?.box) || 0, slot: Number(payload?.place?.slot) || 0 };
  const identity = { species: Number(payload?.identity?.species) || 0, rnd: Number(payload?.identity?.rnd) >>> 0, trainer: Number(payload?.identity?.trainer) >>> 0 };
  const changes = payload?.changes && typeof payload.changes === 'object' ? payload.changes : {};
  const { copies } = savePokemon.cardCopies(saveDir, game);
  if (!copies.length) throw new Error(`There is no ${shortGameName(game)} save yet: play and save once first.`);
  const catalog = saveEditCatalog(game, false), opts = editOptionsFor(catalog);
  // Dry-run validation on the read copy before creating a backup or touching disk.
  savePokemonEdit.applyEdit(copies[0].ctx, where, identity, changes, opts);
  assertCanEditSave(game);
  const backup = saves.backupSaves(saveDir, saves.backupRoot(), 'before-edit');
  if (!backup.empty) log(`Saved ${backup.count} memory card file(s) to ${backup.directory}`);
  let applied = false;
  const result = savePokemon.editCard(saveDir, game, ctx => {
    if (applied) return null;
    applied = true;
    return savePokemonEdit.applyEdit(ctx, where, identity, changes, opts);
  });
  storyCache = null;
  broadcast('pokemon-changed', game);
  const location = where.area === 'party' ? `party slot ${where.slot + 1}` : `box ${where.box + 1}, slot ${where.slot + 1}`;
  log(`Pokémon editor: saved changes to ${result.nickname} (${location}) in your ${shortGameName(game)} save.`);
  return { ok: true, result, backup: backup.directory || null };
}

// --- Discord activity (src/discord.js, src/presence.js): only while the game runs, and only with the setting on.
let discordPresence = null;
let presenceSession = null;   // { startedAt, game: the game's latest [presence], online }
let onPresence = null;        // the running game's handler for its [presence] lines

function showPresence() {
  if (!presenceSession || !discordPresence) return;
  const { startedAt, game: latest, online: isOnline } = presenceSession;
  const game = activeGame();
  // a replay is watched as a battle is (src/replays.js)
  const online = !isOnline ? null : battle?.role === 'watcher' || battle?.role === 'replay' ? { watching: battle.players?.filter(Boolean) || [] } : { opponent: battle?.opponent || null };
  discordPresence.set(presence.activity(latest, { startedAt, online,
    gameName: game.name, areaImages: game.id === 'colosseum', xdArt: game.id === 'xd' && Boolean(game.discordAppId) }));
}

function startPresence(startedAt, isOnline) {
  if (!config.settings.discordPresence || !supports('discordPresence')) return;
  // each game's own Discord application (games.discordAppId), so another game's connection is closed for it
  const clientId = games.discordAppId(config.game);
  if (discordPresence?.clientId !== clientId) {
    discordPresence?.stop();
    discordPresence = discord.createPresence({ clientId, log });
  }
  presenceSession = { startedAt, game: null, online: isOnline };
  onPresence = line => {
    const latest = presence.parseLine(line);
    if (latest && presenceSession) { presenceSession.game = latest; showPresence(); }
  };
  showPresence();
}

function stopPresence() {
  onPresence = null;
  presenceSession = null;
  discordPresence?.stop();
}

async function launchGame(update = config.settings.autoUpdate) {
  requireRepo();
  port.validateRom(config.rom, config.game);
  if (!binaryReady() || (update && !game.isCurrent(config.repo, currentSource()))) await build();
  if (!hdVisualsReady(config.repo, config.settings)) await installTextures();
  if (update) await ensureModelAssets();
  await ensureModelTextures();
  return play();
}

// Online co-op (src/together.js, src/coop-relay.js): the Online page's Host and Join play the installed game hosting
// or joining, its packets through a co-op room on the room server. The room's code shows on the page while it plays.
let playingTogether = null;
async function playTogether(value) {
  const request = together.request(value);
  const chosen = activeGame();
  const build = together.coopBuild(chosen.id, game.installed(config.repo, config.game));
  const listed = request.mode === 'host' ? Boolean(request.listed) : false;
  // a host's Pokémon go with its hello: the joining launcher gives its game the same (playGame's hostPokemon)
  const hello = { name: request.name, game: chosen.id, build, version: game.installed(config.repo, config.game)?.gameVersion || '', launcher: app.getVersion(),
    ...(request.mode === 'host' ? { listed, pokemon: together.pokemonRules(withFairyType(config.settings)) } : {}) };
  const relay = new CoopRelay({ fetch: (...args) => net.fetch(...args) });
  playingTogetherRelay = relay;
  const tell = state => { playingTogetherState = state; broadcastTogether(state); };
  relay.on('peer', peer => {
    tell({ code: formatCode(relay.code), hosting: request.mode === 'host', listed: relay.listed, playing: true, peer: peer.name });
    log(`${peer.name} is playing with you.`);
  });
  relay.on('peer-lost', () => log('The other player\'s connection dropped: they have a minute to come back.'));
  relay.on('left', () => {
    tell({ code: formatCode(relay.code), hosting: request.mode === 'host', listed: relay.listed, playing: false });
    log('The other player has left.');
  });
  try {
    if (request.mode === 'host') {
      config.together = together.remembered({ ...config.together, listed });
      saveConfig();
      const { code, gamePort } = await relay.host(hello);
      playingTogether = { mode: 'host', port: gamePort, code: formatCode(code), name: request.name, build, listed };
      tell({ code: formatCode(code), hosting: true, listed, playing: false });
      log(`Hosting co-op: the other player joins with the code ${formatCode(code)}${listed ? ' (public lobby)' : ''}.`);
    } else {
      const { relayPort, host, pokemon } = await relay.join(request.code, hello);
      config.together = together.remembered({ ...config.together, code: request.code });
      saveConfig();
      playingTogether = { mode: 'join', port: relayPort, name: request.name, build, pokemon };
      tell({ code: formatCode(request.code), hosting: false, playing: true, peer: host });
      log(`Joining ${host}'s co-op game.`);
    }
    return await playInstalled();
  } finally {
    playingTogether = null;
    if (playingTogetherRelay === relay) playingTogetherRelay = null;
    relay.close();
    tell(null);
  }
}

async function playInstalled() {
  const root = requireRepo();
  // Playing without setup uses only packs already on disk. Keep the player's
  // preferences so choosing setup later still installs the requested visuals.
  const settings = { ...config.settings, textures: config.settings.textures && (!supports('hdTextures') || port.texturePackInstalled(root, config.game)) };
  if (settings.textures !== config.settings.textures)
    log('Playing the installed game without missing HD downloads. Your visual settings are saved for later setup.');
  return play({ repo: root, settings });
}

// Why `--play` opens the launcher instead of the game, or null if the game can start as it is.
function directPlayBlocker() {
  if (!port.isPort(config.repo, config.game) || !binaryReady()) return 'the game is not set up yet.';
  try { port.validateRom(config.rom, config.game); } catch (error) { return error.message; }
  if (config.settings.autoUpdate && !game.isCurrent(config.repo, currentSource())) return 'a game update is ready.';
  if (!hdVisualsReady(config.repo, config.settings)) return 'HD visuals need to be set up.';
  return null;
}

// The game a Steam shortcut named (`--game=`, `--play=`, or Colosseum for a bare `--play`) is chosen before the
// launcher opens or plays, as if the player had picked it on the Play page.
function chooseStartGame(start = startOptions) {
  if (!start.game || start.game === config.game) return;
  if (!games.GAMES[start.game]) return log(`Opened on ${gameName()}: the launcher has no game "${start.game}".`);
  selectGame(start.game);
}

// Plays with the launcher's settings, without downloading or building anything.
// False when the launcher should open: the game needs setup or an update, or it
// failed (the activity log shows why).
let directPlayFailure = null;
async function playDirectly() {
  const blocker = directPlayBlocker();
  if (blocker) {
    log(`Opened the launcher instead of the game: ${blocker}`);
    return false;
  }
  try { await exclusive(playLabel(), () => play(), true); }
  catch (error) {
    directPlayFailure = error.message;
    return false;
  }
  return true;
}

// What the launcher can make again: the game's build output, downloaded archives and old versions.
async function clean(dryRun) {
  const root = requireRepo();
  const build = path.join(root, 'build');
  const keep = playerFiles(), kept = new Set(keep.map(item => path.resolve(item)));
  const size = folder => {
    let total = 0;
    const walk = item => {
      for (const entry of fs.readdirSync(item, { withFileTypes: true })) {
        const file = path.join(item, entry.name);
        if (entry.isDirectory()) walk(file);
        else if (entry.isFile() && !keepRoms.isRom(file) && !kept.has(file)) total += fs.statSync(file).size;   // they stay
      }
    };
    try { walk(folder); } catch (_) { /* gone */ }
    return total;
  };
  const gb = bytes => (bytes / 1e9).toFixed(1);
  if (dryRun) {
    log(`Free up space would remove the game's build (${gb(size(build))} GB). The next Play builds it again.`);
    return { ok: true };
  }
  if (saves.listSlots(process.env, process.platform, config.game).some(item => saves.cleanupWouldRemoveSaves(root, item.directory)))
    throw new Error('Your memory card is inside a build folder. Move it outside the build folders before cleanup.');
  makeSaveBackup('before-cleanup');
  // A disc, ROM or other file of the player's in it stays where it is.
  const { kept: left } = await keepRoms.removeKeepingRoms(build, { keep });
  for (const file of left) logKeptRom(file);
  log('Removed the game\'s build. It builds again the next time you play.');
  try {
    await compilerCache.clear(app.getPath('userData'));
    log('Removed the compiler cache.');
  } catch (error) { log(`Could not remove the compiler cache: ${error.message}`); }
  await removeOldVersions();
  await removeOldBuildTools();
  return { ok: true };
}

// --- Usage heartbeats and the online count in the top bar (src/telemetry.js).
let reporter = null;
let usageCount = null;

function heartbeatPayload() {
  const installedBuild = binaryReady() ? game.installed(config.repo, config.game) : null;
  return telemetry.payload({ installId: config.installId, launcherVersion: app.getVersion(),
    gameVersion: installedBuild?.gameVersion, availableVersion: currentSource().version,
    channel: config.settings.updateChannel, playing: isPlayLabel(active?.label) });
}

// Packaged builds report; a development launcher only with COLO_TELEMETRY_URL.
function setupTelemetry() {
  if (!app.isPackaged && !process.env.COLO_TELEMETRY_URL) return;
  reporter = telemetry.createReporter({ url: telemetry.endpoint(), fetch: (...args) => net.fetch(...args),
    sharing: () => config.settings.shareUsage, getPayload: heartbeatPayload,
    onCount: count => { usageCount = count; broadcast('usage', count); } });
  reporter.start();
}

// --- Online battles (src/online.js): the room, the game between it and the player.
let battle = null;     // { session, status, code, role, opponent, rules, bestOf, game, wins, preview, players, watchers }
let battleResult = null;

// What a room is compared with (src/online-versions.js): this game's builds and version, this launcher's version and
// protocol, and whether Updates has an update waiting that would close the gap.
function myOnlineVersions() {
  if (!binaryReady()) return { build: null, launcher: app.getVersion(), protocol: online.PROTOCOL };
  const own = gameBuild();
  let gameWaiting = false;
  try { gameWaiting = !game.isCurrent(config.repo, currentSource()); } catch (_) { /* unreadable: nothing waiting */ }
  return { build: own.build, crossBuild: onlineFeatures(config.repo).crossplay ? gameBuild(true).build : null,
    version: own.version, launcher: own.launcher, protocol: online.PROTOCOL, battle: own.battle,
    waiting: { launcher: ['available', 'downloading', 'ready'].includes(appUpdate.state), game: gameWaiting } };
}

// A room this player can't battle in: why, and who has to update (the room's own versions, src/online-versions.js).
function requireSameVersions(info) {
  const fit = onlineVersions.compare(info, myOnlineVersions());
  if (!fit.ok) throw new Error(fit.detail);
}

function onlineState() {
  return { setup: config.online, mine: myOnlineVersions(), ready: onlineReadiness(), build: binaryReady() ? gameBuild().build : null, result: battleResult,
    story: storyState(), rulesSupported: binaryReady() && onlineFeatures(config.repo).rules,
    timersSupported: binaryReady() && onlineFeatures(config.repo).timers,
    pickTimeSupported: binaryReady() && Boolean(onlineFeatures(config.repo).pickTime),
    // rooms for both games, with this game's build for them; Platinum's rules; the game's short name
    crossBuild: binaryReady() && onlineFeatures(config.repo).crossplay ? gameBuild(true).build : null,
    platinumSupported: !binaryReady() || onlineFeatures(config.repo).platinum, game: games.get(config.game).shortName,
    // the Fairy type (host/types.c): in a room for both games too, as both games of one battle version have it
    fairySupported: binaryReady() && onlineFeatures(config.repo).fairy,
    mechanicsSupported: binaryReady() && onlineFeatures(config.repo).mechanics,
    // and in a room for both games, where both games' Pokémon sets take the fourth generation's under them
    crossPlatinumSupported: binaryReady() && onlineFeatures(config.repo).crossPlatinum,
    // watching others' battles: this game plays a battle as a spectator's
    spectateSupported: binaryReady() && onlineFeatures(config.repo).spectate,
    // replays of online battles (src/replays.js): the game plays a saved battle
    replaysSupported: binaryReady() && onlineFeatures(config.repo).replays,
    // the song this game plays in the player's online battles (setup.music, by game: gameId)
    musicSupported: binaryReady() && onlineFeatures(config.repo).music, gameId: games.normalizeId(config.game),
    battle: battle && { status: battle.status, code: online.formatRoomCode(battle.code), role: battle.role, rules: battle.rules,
      opponent: battle.opponent, peerLost: Boolean(battle.peerLost), bestOf: battle.bestOf || 1, game: battle.game || 0,
      wins: battle.wins || [0, 0], side: battle.side ?? null, preview: battle.preview || null,
      players: battle.players || null, watchers: battle.watchers || 0,
      replay: battle.role === 'replay' ? { ...battle.replay, ...battle.session.progress() } : null } };
}

function broadcastOnline() { broadcast('online', onlineState()); }

// The game's executable has to know about online battles, and about Story parties: builds from before them don't.
let onlineBinary = null;
function onlineFeatures(root, id = config.game) {
  try {
    if (!games.supports(id, 'online')) throw new Error('no online battles');
    const file = binaryOf(root, id);
    const { mtimeMs } = fs.statSync(file);
    if (onlineBinary?.file !== file || onlineBinary.mtimeMs !== mtimeMs) {
      const bytes = fs.readFileSync(file);
      // XD's online battles (host/xd/online.c) speak Colosseum's lines, with less around them so far
      const xd = bytes.includes('online: Pokemon XD');
      // a Story party's Pokémon, whole (member lines): XD's game has taken them from the start (host/xd/online.c)
      const story = xd || bytes.includes('online: story member');
      // rooms' rules and formats: the game takes a rules line, and closes a waiting game to start again
      const rules = xd ? bytes.includes('online: crossplay ') : bytes.includes('battle, rules: ');
      onlineBinary = { file, mtimeMs, online: bytes.includes('COLO_ONLINE'), story,
        // a party's Pokémon go to the game whole (member lines): a Story party's, and the team builder's sets
        members: story || xd,
        rules,
        // turn and battle timers, with the battle's clock shared between the games
        // (XD's own strings: an XD from before them logged Colosseum's without having either)
        timers: xd ? bytes.includes('online: XD turn timer') : bytes.includes('online: turn timer'),
        // the room's time to choose with team preview (rules picktime=, both games), where it was always 90 seconds
        pickTime: bytes.includes('online: time to choose'),
        // the screens around a battle, where the players pick their Pokémon with team preview
        picks: xd ? bytes.includes('online: XD picks, ') : bytes.includes('online: picks, '),
        // Pokémon Platinum's battle rules (src/generations.js), from the room's rules file: Colosseum's game has always
        // played them, and XD's once it turns their later generation's numbers into its own (host/xd/online.c)
        platinum: !xd || bytes.includes('online: XD Platinum rules '),
        // and in a room for both games: the shared set of Pokémon (host/crossplay.c) has the fourth generation's under
        // them, in both games' builds of one commit, and generations 5 and 6's under X and Y's rules
        crossPlatinum: bytes.includes('online: crossplay set: the fourth generation\'s under Platinum\'s rules'),
        crossGen6: bytes.includes('online: crossplay set: generations 5 and 6 under X and Y\'s rules'),
        // rooms for either game's players (online.crossBuildId): XD's knows crossplay=1, and Colosseum's needs nothing
        // more than its rules line and whole Pokémon
        crossplay: rules && (story || xd),
        // spectators' games, which play a room's battle from both players' lines (config side 2)
        spectate: bytes.includes(xd ? 'online: XD spectating' : 'online: spectating'),
        // replays (host/replay.c, both games): a spectator's game plays a saved battle, and goes to a turn
        replays: bytes.includes('replay: a saved battle of'),
        // and plays one a turn at a time (`step`, `next`), its bar without the turn count (`spoilers 0`)
        replaySteps: bytes.includes('replay: a turn at a time'),
        replayPrivacy: bytes.includes('replay: hidden turn numbers'),
        // each player's hero in their colours (look lines)
        looks: bytes.includes(xd ? 'online: XD side %d battles as hero' : 'battles as hero'),
        // the randomizer (host/randomizer.c), which XD's game has once it prints its run
        randomizer: bytes.includes('randomizer: seed '),
        // the randomizer's fourth generation, and generations 5 and 6
        randomizerGenerations: bytes.includes('randomizer: later generations'),
        randomizerGen6: bytes.includes('randomizer: gen 5 and 6'),
        randomizerGen7: bytes.includes('randomizer: gen 7'),
        // and Pokémon packs' own Pokémon
        randomizerPacks: bytes.includes('randomizer: packs\' Pokemon'),
        // no evolution family twice, and starters and Shadow Pokémon of first forms only
        randomizerNoRepeats: bytes.includes('randomizer: no repeated families'),
        randomizerBaseForms: bytes.includes('randomizer: base forms only'),
        randomizerItems: bytes.includes('randomizer: item boxes'),
        // similar strength's choices spread evenly over the Pokémon close in strength
        randomizerSpread: bytes.includes('randomizer: similar strength spread evenly'),
        randomizerFullBand: bytes.includes('randomizer: similar strength full band'),
        // the Fairy type (host/types.c, both games): the game reads the expansion file's TYPE chunk
        fairy: bytes.includes('online: Fairy type'),
        // generation 6's mechanics, each its own choice (host/mechanics.h, host/species.c, both games): X and Y's rules,
        // and the mechanics a player or a room turns on or off
        mechanics: bytes.includes('Pokemon have later base stats, %u a hidden ability'),
        // the player's own song in their online battles (host/onlinemusic.c, both games: COLO_ONLINE_MUSIC)
        music: bytes.includes('online: battle music '),
        // which games this one battles alike (host/battleversion.h, both games): rooms pair games by it (online.buildId)
        battle: battleVersion(bytes),
        // the Story editor's trainers and shops (host/storyedits.c)
        storyEdits: bytes.includes('story edits: '), storyLater: bytes.includes('story edits: shadows and later species'),
        // The extra battle and field edits and the prices the editor gives items.
        storyExtras: bytes.includes('story edits: encounters:'),
        storyPrices: bytes.includes('story edits: prices'), storyHidden: bytes.includes('story edits: hidden abilities'),
        // the trainers' Pokémon as a run battles them, for the Story editor's Your run (host/randomizer.c write_story_teams)
        storyTeams: bytes.includes('story teams: '),
        // the nature mints (host/mints.c, both games)
        mints: bytes.includes('COLO_MINTS') };
    }
    return onlineBinary;
  } catch (_) {
    return { online: false, story: false, members: false, rules: false, timers: false, picks: false, platinum: false, crossPlatinum: false, crossGen6: false, crossplay: false, spectate: false, replays: false,
      looks: false, storyEdits: false, storyLater: false, storyExtras: false, storyPrices: false, storyHidden: false, storyTeams: false, randomizer: false, randomizerGenerations: false, randomizerGen6: false, randomizerGen7: false, randomizerPacks: false, randomizerNoRepeats: false, randomizerBaseForms: false,
      randomizerItems: false, randomizerSpread: false, randomizerFullBand: false, mints: false, fairy: false, mechanics: false, music: false, battle: null };
  }
}

// The game's battle version, from its "online: battle version N;" (host/battleversion.h), or null for a game from before.
function battleVersion(bytes) {
  const marker = 'online: battle version ';
  const at = bytes.indexOf(marker);
  if (at < 0) return null;
  const match = /^(\d{1,6});/.exec(bytes.toString('latin1', at + marker.length, at + marker.length + 8));
  return match ? Number(match[1]) : null;
}

function hasOwnPackPokemon() {
  if (config.game !== games.DEFAULT) return false;
  const dir = pokemonPacksDirectory();
  if (!fs.existsSync(dir)) return false;
  try {
    return fs.readdirSync(dir, { withFileTypes: true }).some(pack => pack.isDirectory() && !pack.name.startsWith('.')
      && fs.readdirSync(path.join(dir, pack.name), { withFileTypes: true }).some(entry => entry.isDirectory()
        && fs.existsSync(path.join(dir, pack.name, entry.name, pokemonPacks.ENTRY_FILE))));
  } catch (_) { return false; }
}

function randomizerCapabilities(root, repoReady, packPokemon = hasOwnPackPokemon()) {
  if (!repoReady) return {};
  const features = onlineFeatures(root);
  return {
    laterGenerations: features.randomizerGenerations,
    gen6Randomizer: features.randomizerGen6,
    gen7Randomizer: features.randomizerGen7,
    packPokemon: Boolean(packPokemon && features.randomizerPacks),
    noRepeats: features.randomizerNoRepeats,
    baseForms: features.randomizerBaseForms,
    itemBoxes: features.randomizerItems,
    spread: features.randomizerSpread,
    fullBand: features.randomizerFullBand
  };
}

function speciesByNationalMap() {
  const map = new Map();
  try {
    const list = pokedexList(port.validateRom(config.rom, config.game));
    for (const entry of list.species) if (entry.national && entry.id) map.set(entry.national, entry.id);
    const xd = config.game === 'xd';
    for (const entry of list.packs) {
      if (!entry.pack?.id?.startsWith('generation-') || !entry.national || !entry.packId || map.has(entry.national)) continue;
      map.set(entry.national, xd ? tradeConvert.speciesFromColosseum('xd', entry.packId) : entry.packId);
    }
  } catch (_) { /* disc not set up yet: owned Pokémon in the save still supply internal species IDs */ }
  return map;
}

// Whether the game at root plays randomized runs: Colosseum's has since its randomizer.c; XD's shares that file with
// Colosseum's, so its game says so itself (onlineFeatures).
function randomizerReady(root) {
  if (!supports('randomizer')) return false;
  return config.game === games.DEFAULT ? fs.existsSync(path.join(root, 'host', 'randomizer.c')) : onlineFeatures(root).randomizer;
}

// The disc the team builder and online parties read their Pokémon from: Colosseum's, whichever game is chosen. XD's
// Pokémon, moves and items have Colosseum's numbers, so a party built from it battles in either game.
function teamDisc(reader = 'The team builder reads its Pokémon') {
  const rom = games.allFields(config).colosseum?.rom;
  if (!rom) throw new Error(`${reader} from Pokémon Colosseum's disc. Choose Colosseum on the Play page and set up its disc first.`);
  return port.validateRom(rom, 'colosseum');
}
// Whether Colosseum's disc is set up: what another game's team builder and later generations read.
function teamDiscReady() { try { teamDisc(); return true; } catch (_) { return false; } }
const gameHasOnline = root => onlineFeatures(root).online;

// The Story party, read again whenever the save changes: the chosen game's. null without a save; error when it can't
// be read.
let storyCache = null;
function readStory() {
  const file = path.join(currentSaveDirectory(), config.game === 'xd' ? storyParty.XD_SAVE : storyParty.SAVE);
  const mtimeMs = fs.statSync(file, { throwIfNoEntry: false })?.mtimeMs ?? null;
  if (storyCache?.file !== file || storyCache.mtimeMs !== mtimeMs) {
    let party = null, error = null;
    try { party = storyParty.readStoryParty(currentSaveDirectory(), config.game); }
    catch (failure) { error = failure.message; }
    storyCache = { file, mtimeMs, party, error };
  }
  return storyCache;
}

// The battle rules of a room this player would host, from the Online page's choices: what crossLater reads
function ownRoomRules() {
  const setup = config.online || {};
  return { battleRules: Number(setup.battleRules) || generations.COLOSSEUM_RULES, fairy: setup.fairy === true, mechanics: setup.mechanics || undefined };
}

// What the Online page shows of it.
function storyState() {
  const { party, error } = readStory();
  return { error, supported: binaryReady() && onlineFeatures(config.repo).story,
    trainer: party?.trainer || null, leftOut: party?.leftOut || 0, packsLeftOut: party?.packsLeftOut || 0,
    // why each of its Pokémon that a room for both games can't take stays home from one (src/crossplay.js)
    crossLeftOut: party ? crossplay.storyMembers(party.members, storyParty.wireMember, partyNames(), config.online.battleRules >= 4 ? crossLater(ownRoomRules()) : {}).leftOut.map(each => each.why[0]) : [],
    members: (party?.members || []).map(member => ({ species: member.species, nickname: member.nickname, level: member.level, shiny: member.shiny,
      // all the team builder needs to copy it into a party of the player's own
      set: { species: member.species, nickname: member.nickname, item: member.item, ability: member.ability, nature: member.nature,
        genderByte: member.rnd & 0xff, shiny: member.shiny, moves: member.moves.map(([move]) => move).filter(Boolean), evs: member.evs,
        ivs: member.ivs, friendship: member.friendship, ball: member.ball } })) };
}

// Why the Story party can't battle in a room of `size` each, or null.
function storyBlocked(size) {
  const { party, error } = readStory();
  if (!binaryReady() || !onlineFeatures(config.repo).story) return 'This version of the game can\'t battle with your Story party yet. Update it from the Play page.';
  if (error) return `Your save can't be read: ${error}`;
  if (!party) return 'Your Story party is the one in your save. Play and save the game first.';
  const count = party.members.length;
  const shadow = (party.leftOut ? ` Shadow Pokémon stay home until they're purified.` : '') +
    (party.packsLeftOut ? ' Pokémon from Pokémon packs stay home: the other player\'s game doesn\'t have them.' : '');
  if (count < size) return count < Math.min(...parties.SIZES)
    ? `Your Story party needs at least ${Math.min(...parties.SIZES)} Pokémon that can battle.${shadow}`
    : `Your Story party has ${count} Pokémon that can battle, so it can only take ${parties.SIZES.filter(each => each <= count).join(' or ')} each.${shadow}`;
  return null;
}

// The party to battle with in a room of `size` each: species, and for the Story party its Pokémon whole. In a room for
// both games (cross), a Story party's Pokémon that the other game wouldn't make the same stay home (src/crossplay.js).
function battleParty(size, { cross = false, platinum = false, rules = ownRoomRules() } = {}) {
  if (config.online.selected === parties.STORY) {
    const blocked = storyBlocked(size);
    if (blocked) throw new Error(blocked);
    let members = readStory().party.members;
    if (cross) {
      const { kept, leftOut } = crossplay.storyMembers(members, storyParty.wireMember, partyNames(), platinum ? crossLater(rules) : {});
      if (leftOut.length && kept.length < size) {
        const why = leftOut.map(each => each.why[0]).join(' ');
        throw Object.assign(new Error(`Your Story party has ${kept.length} Pokémon a room for both games can take, and this room plays ${size} each. ${why}`),
          { problems: leftOut.map(each => each.why[0]) });
      }
      for (const { why } of leftOut) log(`Online: left out of the Story party for a room for both games: ${why.join(' ')}`);
      members = kept;
    }
    members = members.slice(0, parties.PARTY_SIZE).map(battleMember);
    // (and the looks its save forces, which a room passes on to the other player's game: src/story-party.js wireVariants; their sizes too)
    const variants = storyParty.wireVariants(members), sizes = storyParty.wireSizes(members);
    return { party: members.map(member => member.species), members: members.map(storyParty.wireMember),
      ...(variants ? { variants } : {}), ...(sizes ? { sizes } : {}) };
  }
  // A built party's sets go to the game as a Story party's Pokémon do. A game from before those takes the species only.
  const party = parties.selectedParty(config.online);
  if (!onlineFeatures(config.repo).members) return { party: party.members };
  let species = {};
  try {
    const data = battleData(teamDisc());
    species = party.generation >= 4 ? data.generations[party.generation].species : data.species;
  } catch (error) { log(`Team builder: couldn't read genders from the disc (${error.message}).`); }
  return { party: party.members, members: party.sets.map((set, slot) => teamSets.toWire(set, species[set.species]?.gender ?? teamSets.GENDER.none, slot)) };
}

// Names for what a party's problems mention, from the disc.
function partyNames() {
  try {
    const rom = teamDisc(), data = battleData(rom);
    // the later generations' (generation 6's has the fifth's and sixth's Pokémon, moves and items too)
    const later = Object.values(data.generations || {});
    const species = new Map([...later.flatMap(each => Object.entries(each.species || {})).map(([id, entry]) => [Number(id), entry.name]),
      ...pokedexData.list(rom).map(entry => [entry.id, entry.name])]);
    const moves = new Map([...later.flatMap(each => each.moves || []), ...data.moves].map(move => [move.id, move.name]));
    const items = new Map([...later.flatMap(each => each.items || []), ...data.items].map(item => [item.id, item.name]));
    return { species: id => species.get(id), move: id => moves.get(id), item: id => items.get(id) };
  } catch (_) { return {}; }
}

// What a room for both games takes under later battle rules (src/crossplay.js options): Gen 4's, Gen 5-6's and Gen 7's
// Pokémon, moves, items, second abilities, hidden abilities, and Fairy moves.
function crossLater(rules) {
  const gen = rules.battleRules >= 7 ? 7 : rules.battleRules >= 6 ? 6 : 4;
  let species = {};
  try { species = battleData(teamDisc()).generations[gen]?.species || {}; } catch (error) { log(`Team builder: couldn't read abilities from the disc (${error.message}).`); }
  const chosen = formats.chosenMechanics(rules);
  return { later: rules.battleRules >= 4, gen6: rules.battleRules >= 6, gen7: rules.battleRules >= 7, fairy: Boolean(rules.fairy),
    gen6Items: mechanics.has(chosen, 'items'), megaItems: mechanics.has(chosen, 'megaEvolution'), zItems: mechanics.has(chosen, 'zMoves'),
    gen7Items: mechanics.has(chosen, 'gen7Items'),
    hiddenAbilities: mechanics.has(chosen, 'hiddenAbilities'),
    secondAbility: id => Boolean(species[id]?.abilities?.some(ability => ability.slot === 1)),
    hiddenAbility: id => Boolean(species[id]?.abilities?.some(ability => ability.slot === 2)) };
}

// The party to battle with by a room's rules: what battleParty gives, once it can play by them.
function partyFor(rules, { cross = false } = {}) {
  const features = onlineFeatures(config.repo);
  if (rules.format !== 'casual' && !features.rules)
    throw new Error(`This room plays ${formats.describe(rules).name.replace(/\*$/, '')}, which needs the newest game. Update it from the Play page.`);
  // X and Y's rules, or any mechanic turned on or off, need a game with generation 6's mechanics (host/mechanics.h)
  if ((rules.battleRules >= 6 || rules.mechanics) && !features.mechanics)
    throw Object.assign(new Error(`${rules.battleRules >= 6 ? 'X and Y battle rules' : 'A room\'s own mechanics'} need a newer game. Update it from the Play page.`),
      { problems: ['Generation 6 mechanics'] });
  const platinum = rules.battleRules >= 4;
  if (platinum && (!features.platinum || (cross && !features.crossPlatinum))) {
    const what = cross ? 'A room for both games with Diamond and Pearl battle rules' : `Diamond and Pearl battle rules in ${games.get(config.game).shortName}`;
    throw Object.assign(new Error(`${what} need a newer game. Update it from the Play page.`), { problems: ['Diamond and Pearl battle rules'] });
  }
  if (cross && rules.battleRules >= 6 && !features.crossGen6)
    throw Object.assign(new Error('A room for both games with X and Y battle rules needs a newer game. Update it from the Play page.'), { problems: ['X and Y battle rules'] });
  // the other game makes a Pokémon from its species differently: each goes whole
  if (cross && config.online.selected !== parties.STORY && !features.members)
    throw new Error('A room for both games needs a newer game. Update it from the Play page.');
  const own = config.online.selected === parties.STORY ? null : parties.selectedParty(config.online);
  const mismatch = parties.rulesProblem(own, rules.battleRules);
  if (mismatch) throw Object.assign(new Error(mismatch), { problems: [mismatch] });
  const chosen = battleParty(rules.size, { cross, platinum, rules });
  const problems = formats.problems(rules, chosen.party, chosen.members || null, partyNames());
  // a room for both games: only what both games make alike (src/crossplay.js), or the battle would go otherwise
  if (cross) problems.push(...crossplay.problems(chosen.party, chosen.members || null, partyNames(), (platinum || rules.fairy) ? crossLater(rules) : {}).filter(each => !problems.includes(each)));
  if (problems.length) throw Object.assign(new Error(`Your party can't play ${formats.describe(rules).name}: ${problems.join(' ')}`), { problems });
  return chosen;
}

// Why a room can't be made or joined now, or null.
function onlineReadiness() {
  if (!supports('online')) return `Online battles aren't in ${games.get(config.game).shortName} yet. Choose Colosseum on the Play page.`;
  if (!port.isPort(config.repo, config.game) || !binaryReady()) return 'Set up the game on the Play page first.';
  if (!gameHasOnline(config.repo)) return 'This version of the game has no online battles yet. Update it from the Play page.';
  if (config.online.selected === parties.STORY) return storyBlocked(Math.min(...parties.SIZES));
  if (!parties.selectedParty(config.online)) return 'Build a party of six to battle with.';
  return null;
}

// What identifies this game to another player's: both must play the very same build, or for a room for both games
// (cross), a build of either game from the same commit of the port. The version says which game, for XD.
function gameBuild(cross = false) {
  const installedBuild = game.installed(config.repo, config.game);
  const version = `${config.game === games.DEFAULT ? '' : `${games.get(config.game).shortName} `}${installedBuild?.gameVersion || ''}`.trim();
  // the game's battle version, when it declares one (host/battleversion.h): rooms pair games by it, not by their commits
  const battle = onlineFeatures(config.repo).battle;
  const id = cross ? online.crossBuildId(installedBuild, { battle }) : online.buildId(installedBuild, { battle, game: config.game });
  return { build: id, version, launcher: app.getVersion(), battle };
}

// Who the player battles online as (src/hero-bake.js): the Customize page's hero for online battles, else their save's,
// in that hero's colours. Made ahead, so that their own look is ready when a battle starts. Null where there are no
// heroes to customize (XD's disc has none of Colosseum's).
function playerLook() {
  if (!supports('customize')) return null;
  let looks;
  try { looks = heroLook.readLooks(app.getPath('userData')); } catch (_) { return null; }
  const look = heroBake.onlineLook(looks, saveHero(), heroColors.heroesFor(config.game).map(hero => hero.id));
  if (look && heroBake.painted(look) && onlineFeatures(config.repo).looks) makeLooks([look]).catch(() => {});
  return look;
}

// The story's heroes in their Customize colours (hero-story.js, in a worker): the folder of their repainted textures, or
// null (none has colours, or they couldn't be made: the story then shows the heroes' own). `settings` and `root` are
// the launch's, whose texture packs (the HD pack's images) are repainted too.
function makeStoryColors(rom, game, settings, root) {
  let looks;
  try { looks = heroLook.readLooks(app.getPath('userData')); } catch (_) { return Promise.resolve(null); }
  if (!heroStory.paintedHeroes(looks, game).length) return Promise.resolve(null);
  const folders = port.texturePackFolders({ ...settings, textures: Boolean(settings.textures && port.texturePackInstalled(root, game)) }, root, customTextureDirectory());
  const worker = new Worker(path.join(__dirname, 'hero-story-worker.js'), { workerData: { rom, game, looks, folders, root: path.join(app.getPath('userData'), 'story-heroes') } });
  return new Promise(resolve => {
    const done = folder => { resolve(folder); worker.terminate(); };
    worker.once('message', ({ folder, error }) => {
      if (error) log(`The heroes' colours couldn't be made for the story (${error}); it shows their own.`);
      else if (folder) log('The story shows the heroes in their Customize colours.');
      done(error ? null : folder);
    });
    worker.once('error', error => { log(`The heroes' colours couldn't be made for the story (${error.message}).`); done(null); });
  });
}

// An imported character's files for the story (imported-hero-worker.js), made once for the character and disc: the
// folder the game reads them from (COLO_HERO_MODEL, host/player.c), or null when they can't be made (the story then
// plays as the save's own hero).
function makeImportedHero(rom, id, game = 'colosseum') {
  const userData = app.getPath('userData');
  let paths, images, roles = null;
  try {
    paths = importStore.paths(userData, id); images = decodeJpegs(fs.readFileSync(paths.glb));
    // its own animations picked to stand, walk and run with (imported-moves.js), else Wes's or Michael's moves
    roles = require('./imported-moves').rolesOf(importStore.list(userData).find(each => each.id === id));
  }
  catch (error) { log(`The imported character couldn't be read for the story (${error.message}).`); return Promise.resolve(null); }
  return new Promise(done => {
    // (each game's files in a folder of their own: the worker keeps one set a folder)
    const worker = new Worker(path.join(__dirname, 'imported-hero-worker.js'), { workerData: { rom, model: paths.model, glb: paths.glb, root: path.join(paths.game, game), images, game, roles } });
    worker.once('message', ({ folder, error }) => {
      worker.terminate();
      if (error) log(`The imported character couldn't be made for the story (${error}); it plays as the save's own hero.`);
      done(error ? null : folder);
    });
    worker.once('error', error => { log(`The imported character couldn't be made for the story (${error.message}).`); done(null); });
  });
}

// The hero the Customize page says every story save plays as in `game`, or null (each save's own)
function chosenStoryHero(game) {
  try {
    heroColors.setImported(importStore.list(app.getPath('userData')));   // (an imported character may be the one)
    return heroColors.storyHero(heroLook.readLooks(app.getPath('userData')), game);
  } catch (_) { return null; }
}

// The hero the player's save plays as (the game's own stamp in it): Colosseum's Wes, or XD's Michael, for a save without
// one or no save.
function saveHero() {
  if (config.game === 'xd') {
    try {
      const pack = xdSave.newestPack(fs.readFileSync(path.join(currentSaveDirectory(), storyParty.XD_SAVE)));
      return pack ? heroBake.stampedHero(pack.plain, { at: xdSave.stampAt(pack.plain) + heroBake.XD_HERO_STAMP, none: 'michael' }) : 'michael';
    } catch (_) { return 'michael'; }
  }
  if (!supports('customize')) return 'wes';
  try { return heroBake.stampedHero(gciSave.newestPlain(fs.readFileSync(path.join(currentSaveDirectory(), storyParty.SAVE))).plain); }
  catch (_) { return 'wes'; }
}

// XD's heroes' field models, or Colosseum's heroes' snag models, made in a worker (hero-field-worker.js): their folder,
// or null (XD's story is then Michael's; Colosseum's heroes snag with their Poké Ball throw).
function makeFieldModels(rom, game = 'xd') {
  const worker = new Worker(path.join(__dirname, 'hero-field-worker.js'), { workerData: { rom, game, root: path.join(app.getPath('userData'), game === 'xd' ? 'hero-field' : 'hero-snag') } });
  const what = game === 'xd' ? 'field models for XD' : 'Snag Machine motions';
  return new Promise(resolve => {
    const done = value => { resolve(value); worker.terminate(); };
    worker.once('message', ({ folder, error }) => {
      if (error) log(`The heroes' ${what} couldn't be made: ${error}`);
      done(folder || null);
    });
    worker.once('error', error => { log(`The heroes' ${what} couldn't be made: ${error.message}`); done(null); });
  });
}

// The rides between places with each hero on them, made in a worker (hero-vehicle-worker.js): their folder, or null
// (the rides then show Wes, or Michael, whoever the story plays as).
function makeVehicles(rom, game = 'colosseum') {
  const worker = new Worker(path.join(__dirname, 'hero-vehicle-worker.js'), { workerData: { rom, game, root: path.join(app.getPath('userData'), `hero-vehicles-${game}`) } });
  return new Promise(resolve => {
    const done = value => { resolve(value); worker.terminate(); };
    worker.once('message', ({ folder, failed, error }) => {
      if (error) log(`The heroes' rides between places couldn't be made: ${error}`);
      for (const [hero, why] of Object.entries(failed || {})) log(`${hero}'s rides between places couldn't all be made: ${Object.entries(why).map(([what, reason]) => `${what}: ${reason}`).join('; ')}`);
      done(folder || null);
    });
    worker.once('error', error => { log(`The heroes' rides between places couldn't be made: ${error.message}`); done(null); });
  });
}

// The players' looks made in a worker (hero-bake-worker.js): [{ file, hd } or null] in the order of `looks`.
function makeLooks(looks) {
  const { folders } = heroFolders();
  const worker = new Worker(path.join(__dirname, 'hero-bake-worker.js'), { workerData: {
    rom: port.validateRom(config.rom, config.game), game: config.game, folder: path.join(app.getPath('userData'), 'online-heroes'), folders, looks } });
  return new Promise((resolve, reject) => {
    worker.once('message', ({ made, error }) => { if (error) reject(new Error(error)); else resolve(made); worker.terminate(); });
    worker.once('error', reject);
    worker.once('exit', code => reject(new Error(`The heroes weren't made (${code}).`)));
  });
}

// A battle's start, made ready for this game (the Session's dress): each player's hero from their look, those in their
// own colours made from this disc. A game from before looks gets none.
async function dressPlayers(start) {
  if (!supports('customize') || !onlineFeatures(config.repo).looks) return { lines: [], folders: [] };
  // a hero this game's disc hasn't (XD's Michael, in Colosseum) leaves that player as the game's own trainer
  const looks = (start.players || []).slice(0, 2).map(player => heroBake.normalizeLook(player?.look))
    .map(look => look && heroColors.heroIn(look.hero, config.game) ? look : null);
  const painted = looks.map(look => look && heroBake.painted(look) ? look : null);
  let made = [null, null];
  if (painted.some(Boolean)) {
    try { made = await makeLooks(painted); }
    catch (error) { log(`Online: the players' colours couldn't be made (${error.message}); they battle in their heroes' own.`); }
  }
  return { lines: heroBake.lookLines(looks, made), folders: [...new Set(made.flatMap(each => each?.hd ? [each.hd] : []))] };
}

// The session's view of what the game can do in a room (src/online.js Session features).
function sessionFeatures(cross) {
  const features = onlineFeatures(config.repo);
  // a room for both games is two games of one port commit, which have the same screens (host/xd/online.c and online.c)
  return { rules: features.rules, picks: features.picks, pickTime: features.pickTime, crossplay: cross };
}

function requireOnlineReady() {
  const blocked = onlineReadiness();
  if (blocked) throw new Error(blocked);
  if (active || battle) throw new Error('Finish what the launcher is doing first.');
}

const BATTLE_OVER = {
  left: 'The other player left the battle.', dropped: 'The connection to the room was lost.',
  desync: 'The battle stopped: the two games no longer agreed. This is a bug, please report it.'
};

// The versions a report of a battle out of sync needs: which games disagreed. Both games declared one battle version
// (host/battleversion.h), so a change between their versions should have bumped it. The host hears nothing of the
// joiner's version, so it names its own alone.
function desyncVersions(theirs) {
  const own = gameBuild();
  const mine = `game ${own.version || 'unknown'}${own.battle ? `, battle version ${own.battle}` : ''}`;
  return theirs && theirs !== own.version ? `Include the versions: you have ${mine}, and they have game ${theirs}.` : `Include your version: ${mine}.`;
}

// How a watched battle ended, as the page says it: by the players' names.
function watchedOutcome(result, players, set = null) {
  const name = side => players?.[side] || (side ? 'The challenger' : 'The host');
  if (result.reason === 'over') {
    const what = set ? `game ${set.game}` : 'the battle';
    return { message: result.winner === null ? `${set ? `Game ${set.game}` : 'The battle'} ended in a draw.` : `${name(result.winner)} won ${what}.` };
  }
  if (result.reason === 'left') return { message: `${result.side === 0 || result.side === 1 ? name(result.side) : 'A player'} left the battle.` };
  if (result.reason === 'room-closed') return { message: 'That room closed before its battle began.' };
  if (result.reason === 'desync') return { message: 'Watching stopped: this game no longer agreed with the players\' games. This is a bug, please report it.' };
  if (result.reason === 'dropped') return { message: BATTLE_OVER.dropped };
  return null;
}

// And how a watched set ended.
function watchedSetOutcome(set, players) {
  const [a, b] = set.wins.map(wins => wins || 0);
  const name = side => players?.[side] || (side ? 'The challenger' : 'The host');
  if (set.reason === 'disagree') return { message: 'The set stopped: the two players\' games saw different results.' };
  return { message: a === b ? `The set ended ${a}–${b}.` : `${name(a > b ? 0 : 1)} won the set ${Math.max(a, b)}–${Math.min(a, b)}.` };
}

function battleOutcome(result, side, set = null) {
  if (result.reason === 'over') {
    const what = set ? `game ${set.game}` : 'the battle';
    let message = result.winner === null ? `${set ? `Game ${set.game}` : 'The battle'} ended in a draw.` : result.winner === side ? `You won ${what}!` : `You lost ${what}.`;
    // the battle timer: the side with more Pokémon left won, then the one with more HP left
    if (result.timeUp) message = `Time ran out. ${message}`;
    if (result.stalled && result.winner === side) message = `You won ${what}: the other player's game stopped choosing.`;
    return { won: result.winner === side, draw: result.winner === null, message: set ? `${message} The next game starts once both games have seen the end.` : message };
  }
  return BATTLE_OVER[result.reason] ? { message: BATTLE_OVER[result.reason] } : null;
}

// A set's end, as the page says it: the score from this player's side.
function setOutcome(set, side) {
  const mine = set.wins[side] || 0, theirs = set.wins[1 - side] || 0;
  if (set.reason === 'disagree') return { message: 'The set stopped: the two games saw different results. This is a bug, please report it.' };
  return { won: mine > theirs, draw: mine === theirs, message: mine > theirs ? `You won the set ${mine}–${theirs}!` : mine < theirs ? `You lost the set ${mine}–${theirs}.` : `The set ended ${mine}–${theirs}.` };
}

// The game starts and plays with a port for its turns, once for each battle: again for a host's game that waited in
// the stadium, and for each game of a set. It ends the session once no game comes after.
async function playBattle(session) {
  const gamePort = await session.attachGame();
  try {
    // a joiner's game starts once there's a battle: with team preview, after both have picked
    if (session.role === 'host') session.prepareGame();
    else if (!await session.again()) return;
    // the room's battle rules: Platinum's need their file made for the game (preparePlayPacks)
    const rules = () => session.start?.rules || (battle?.session === session ? battle.rules : null);
    do await exclusive(playLabel(), () => play(null, { port: gamePort, looks: session.looks, rules: rules() }), true);
    while (await session.again());
  } finally {
    session.close();
    if (battle?.session === session) battle = null;
    broadcastOnline();
    broadcast('activity', activityState());
  }
}

// Where a set is: which game, and the score so far.
function noteSet(message) {
  Object.assign(battle, { bestOf: message.bestOf || 1, game: message.game || 1, wins: Array.isArray(message.wins) ? message.wins : [0, 0],
    side: message.side ?? null, rules: message.rules || battle.rules, players: message.players.map(player => player.name),
    opponent: battle.role === 'watcher' ? null : message.players[1 - message.side].name });
}

function watchSession(session) {
  session.on('preview', message => {
    if (!battle) return;
    noteSet(message);
    battle.status = 'picking';
    const seconds = formats.normalize(message.rules).pickTime;
    battle.preview = { players: message.players, size: message.rules.size, picked: null, deadline: seconds ? Date.now() + seconds * 1000 : null };
    battleResult = null;
    broadcastOnline();
    // the game that waited closes: the picks are here
    if (window && !window.isDestroyed()) { if (window.isMinimized()) window.restore(); window.show(); window.focus(); }
  });
  session.on('start', message => {
    if (!battle) return;
    noteSet(message);
    battle.status = battle.role === 'watcher' ? 'watching' : 'battling';
    battle.preview = null;
    if (battle.bestOf > 1) battleResult = null;
    broadcastOnline();
    showPresence();
  });
  session.on('peer', (peer, side) => { if (battle) { battle.peerLost = peer === 'lost' ? (side ?? true) : false; broadcastOnline(); } });
  session.on('watchers', count => { if (battle) { battle.watchers = count; broadcastOnline(); } });
  session.on('end', result => {
    const set = battle && battle.bestOf > 1 && result.reason === 'over' && !session.over ? { game: battle.game } : null;
    // a spectator's game may be a game or more behind the set: each game it plays is named
    const outcome = session.watcher ? watchedOutcome(result, battle?.players, battle?.bestOf > 1 && result.reason === 'over' ? { game: battle.game } : null)
      : battleOutcome(result, session.side, set);
    if (outcome && result.reason === 'desync' && !session.watcher) outcome.message = `${outcome.message} ${desyncVersions(battle?.opponentVersion)}`;
    if (outcome) battleResult = { ...outcome, opponent: battle?.opponent || null };
    if (battle) battle.status = set ? 'between' : 'ended';
    broadcastOnline();
  });
  session.on('set', set => {
    battleResult = { ...(session.watcher ? watchedSetOutcome(set, battle?.players) : setOutcome(set, session.side)), opponent: battle?.opponent || null };
    if (battle) { battle.wins = set.wins; battle.status = 'ended'; }
    broadcastOnline();
  });
}

// A room's refusal, with what the room server found wrong with the party.
function withProblems(error) {
  if (Array.isArray(error.problems) && error.problems.length) error.message = `${error.message} ${error.problems.join(' ')}`;
  return error;
}

function pickPokemon(order) {
  if (!battle?.preview || battle.preview.picked) return onlineState();
  const party = battle.preview.players[battle.side].party;
  const valid = formats.validPick(order, party, battle.preview.size);
  if (!valid) throw new Error(`Choose ${battle.preview.size} Pokémon.`);
  battle.session.pick(valid);
  battle.preview.picked = valid;
  broadcastOnline();
  return onlineState();
}

async function createRoom() {
  requireOnlineReady();
  const setup = config.online;
  const cross = Boolean(setup.crossplay) && onlineFeatures(config.repo).crossplay;
  // a game from before timers would play without them: the room says so
  // (and without the Fairy type, unless the game has it)
  const asked = onlineFeatures(config.repo).fairy ? setup : { ...setup, fairy: false };
  const timed = onlineFeatures(config.repo).timers ? parties.roomRules(asked) : formats.withoutTimers(parties.roomRules(asked));
  const rules = onlineFeatures(config.repo).pickTime ? timed : formats.usualPickTime(timed);
  const chosen = partyFor(rules, { cross });
  const session = new online.Session({ features: sessionFeatures(cross), dress: dressPlayers });
  battleResult = null;
  battle = { session, status: 'connecting', role: 'host', rules, bestOf: setup.bestOf, code: null, opponent: null };
  broadcastOnline();
  watchSession(session);
  recordReplay(session, 'host', cross);
  try {
    battle.code = await session.host({ name: setup.trainer, ...gameBuild(cross), ...chosen, look: playerLook(), rules, bestOf: setup.bestOf, listed: setup.listed });
  } catch (error) {
    session.close();
    battle = null;
    broadcastOnline();
    throw withProblems(error);
  }
  battle.status = 'waiting';
  broadcastOnline();
  log(`Room ${online.formatRoomCode(battle.code)} is open. Waiting for a challenger.`);
  playBattle(session).catch(error => log(`✕ ${error.message}`));
  return { code: online.formatRoomCode(battle.code) };
}

async function joinRoom(input) {
  requireOnlineReady();
  const code = online.parseRoomCode(input);
  if (!code) throw new Error('A room code looks like KQ7-M2D.');
  const setup = config.online;
  battleResult = null;
  const info = await online.lookup(code);
  if (info.status !== 'waiting') throw new Error('That battle has already started.');
  const cross = online.isCrossBuild(info.build);
  requireSameVersions(info);
  const session = new online.Session({ features: sessionFeatures(cross), dress: dressPlayers });
  const rules = formats.normalize(info.rules || {});
  const chosen = partyFor(rules, { cross });
  battle = { session, status: 'connecting', role: 'joiner', rules, bestOf: info.bestOf || 1, code, opponent: info.name, opponentVersion: info.version || null };
  broadcastOnline();
  watchSession(session);
  recordReplay(session, 'joiner', cross);
  try { await session.join({ code, name: setup.trainer, ...gameBuild(cross), ...chosen, look: playerLook() }); }
  catch (error) {
    session.close();
    battle = null;
    broadcastOnline();
    throw withProblems(error);
  }
  playBattle(session).catch(error => log(`✕ ${error.message}`));
  return { code: online.formatRoomCode(code) };
}

// Watching a room's battle: this game plays it as a spectator's, from the battle's start, with nobody at its controls.
// The room can be in battle, or waiting for one (its game starts with the battle).
async function watchRoom(input) {
  if (!supports('online')) throw new Error(`Online battles aren't in ${games.get(config.game).shortName} yet. Choose Colosseum on the Play page.`);
  if (!port.isPort(config.repo, config.game) || !binaryReady()) throw new Error('Set up the game on the Play page first.');
  if (!onlineFeatures(config.repo).spectate) throw new Error('This version of the game can\'t watch battles yet. Update it from the Play page.');
  if (active || battle) throw new Error('Finish what the launcher is doing first.');
  const code = online.parseRoomCode(input);
  if (!code) throw new Error('A room code looks like KQ7-M2D.');
  battleResult = null;
  const info = await online.lookup(code);
  const cross = online.isCrossBuild(info.build);
  // the spectator's game plays the players' battle, so it has to be the very same build
  requireSameVersions(info);
  const session = new online.Session({ features: sessionFeatures(cross), dress: dressPlayers });
  const players = Array.isArray(info.players) ? info.players : [info.name, null];
  battle = { session, status: 'connecting', role: 'watcher', rules: formats.normalize(info.rules || {}), bestOf: info.bestOf || 1, code, opponent: null, players };
  broadcastOnline();
  watchSession(session);
  recordReplay(session, 'watcher', cross);
  try {
    const answer = await session.watch({ code, ...gameBuild(cross) });
    // the battle's start may have come with the answer
    if (battle?.session === session && battle.status === 'connecting') {
      battle.status = answer.status === 'battling' ? 'watching' : 'watch-waiting';
      if (Array.isArray(answer.players)) battle.players = answer.players;
    }
  } catch (error) {
    session.close();
    battle = null;
    broadcastOnline();
    throw error;
  }
  broadcastOnline();
  log(`Watching room ${online.formatRoomCode(code)}.`);
  playBattle(session).catch(error => log(`✕ ${error.message}`));
  return { code: online.formatRoomCode(code) };
}

// --- Replays of online battles (src/replays.js): each battle played or watched is saved in the replays folder, the
// last replays.KEEP of them unless the player keeps one, and a replay plays as a watched battle does.
const replaysFolder = () => path.join(app.getPath('userData'), 'replays');

function broadcastReplays() { broadcast('replays', null); }

function recordReplay(session, role, cross) {
  const build = gameBuild(cross);
  const recorder = new replays.Recorder({ game: config.game, cross, build: build.build, version: build.version, launcher: build.launcher, role });
  session.on('record', (kind, ...args) => { if (kind === 'start') recorder.start(args[0]); else recorder.line(...args); });
  // saved at each game's end, and once more as the session ends (a battle left partway is kept as far as it went)
  const keep = () => {
    try { if (replays.save(replaysFolder(), recorder)) broadcastReplays(); }
    catch (error) { log(`The battle's replay wasn't saved: ${error.message}`); }
  };
  session.on('end', result => { recorder.end(session.game, result); keep(); });
  session.on('end-session', keep);
}

function replaysState() {
  const options = replayOptions();
  const entries = replays.list(replaysFolder());
  // Legacy files may still contain results. Keep them out of the page until requested.
  if (!options.spoilers) for (const entry of entries) {
    delete entry.set;
    delete entry.result;
    delete entry.games;
    delete entry.turns;
  }
  return { folder: replaysFolder(), keep: replays.KEEP, replays: entries,
    build: binaryReady() ? gameBuild().build : null, crossBuild: binaryReady() && onlineFeatures(config.repo).crossplay ? gameBuild(true).build : null,
    game: config.game, options, privacy: binaryReady() && Boolean(onlineFeatures(config.repo).replayPrivacy),
    steps: binaryReady() && Boolean(onlineFeatures(config.repo).replaySteps) };
}

// How replays play, the Replays tab's two switches: a turn at a time (for someone talking over a battle), and whether
// the launcher and the game show how a battle ends (its result, how many turns and games it has). Off and off.
function replayOptions() {
  const saved = config.replays || {};
  return { step: saved.step === true, spoilers: saved.spoilers === true };
}

function setReplayOptions(value) {
  const options = { ...replayOptions() };
  if (typeof value?.step === 'boolean') options.step = value.step;
  if (typeof value?.spoilers === 'boolean') options.spoilers = value.spoilers;
  if (battle?.role === 'replay' && !options.spoilers && !onlineFeatures(config.repo).replayPrivacy)
    throw new Error('Update the game to hide turn numbers.');
  config.replays = options;
  saveConfig();
  const session = battle?.role === 'replay' ? battle.session : null;
  if (session && session.step !== options.step) session.setStep(options.step);
  if (session && session.spoilers !== options.spoilers) {
    if (!options.spoilers) battleResult = null;
    session.setSpoilers(options.spoilers);
  }
  return replaysState();
}

// How a replay's game ended, as the page says it
function replayOutcome(result, replay, sameBuild) {
  const name = side => replay.players[side] || (side ? 'The challenger' : 'The host');
  const set = replay.games.length > 1 ? `game ${result.game}` : null;
  if (result.reason === 'over') return { message: result.winner === null ? `${set ? `Game ${result.game}` : 'The battle'} ended in a draw.` : `${name(result.winner)} won ${set || 'the battle'}.` };
  if (result.reason === 'desync') return { message: sameBuild
    ? `The replay stopped at turn ${result.turn}: the game no longer agreed with it. This is a bug, please report it.`
    : `The replay stopped at turn ${result.turn}: it was saved with another version of the game (${replay.version || 'unknown'}), which plays this battle differently.` };
  return null;
}

async function watchReplay(file) {
  if (!supports('online')) throw new Error(`Online battles aren't in ${games.get(config.game).shortName} yet. Choose Colosseum on the Play page.`);
  if (!port.isPort(config.repo, config.game) || !binaryReady()) throw new Error('Set up the game on the Play page first.');
  if (!onlineFeatures(config.repo).replays) throw new Error('This version of the game can\'t play replays yet. Update it from the Play page.');
  if (active || battle) throw new Error('Finish what the launcher is doing first.');
  const replay = replays.read(file);
  if (!replay.cross && replay.game !== config.game)
    throw new Error(`That replay is of a battle in ${games.get(replay.game)?.shortName || 'another game'}. Choose that game on the Play page to watch it.`);
  if (replay.cross && !onlineFeatures(config.repo).crossplay) throw new Error('That replay is of a room for both games, which this version of the game can\'t play. Update it from the Play page.');
  const sameBuild = gameBuild(replay.cross).build === replay.build;
  const options = replayOptions();
  const features = onlineFeatures(config.repo);
  if (!features.replayPrivacy && !options.spoilers) throw new Error('Update the game to hide turn numbers or turn on Show results and turn counts.');
  const session = new replays.ReplaySession(replay, { features: sessionFeatures(replay.cross), dress: dressPlayers,
    ...options, step: options.step && features.replaySteps });
  battleResult = null;
  battle = { session, status: 'replay', role: 'replay', rules: replay.rules, bestOf: replay.games.length > 1 ? replay.bestOf : 1, code: null, opponent: null,
    players: replay.players, game: replay.games[0].game, wins: [0, 0],
    replay: { file, name: path.basename(file), version: replay.version, sameBuild } };
  session.on('progress', () => broadcastOnline());
  session.on('start', message => { if (battle?.session === session) { battle.game = message.game; battleResult = null; broadcastOnline(); showPresence(); } });
  session.on('end', result => {
    const outcome = session.spoilers ? replayOutcome(result, replay, sameBuild)
      : result.reason === 'desync' ? { message: 'The replay stopped because the game fell out of sync.' } : null;
    if (outcome) battleResult = { ...outcome, opponent: null };
    broadcastOnline();
  });
  broadcastOnline();
  log(`Watching the replay ${path.basename(file)}${sameBuild ? '' : `, saved with another version of the game (${replay.version || 'unknown'})`}.`);
  playBattle(session).catch(error => log(`✕ ${error.message}`));
  return onlineState();
}

// The page's controls for the replay that plays: seek (a turn, and the game of a set), speed (tenths), pause, next (a turn at a time)
function replayControl(control) {
  const session = battle?.role === 'replay' ? battle.session : null;
  if (!session) return onlineState();
  if (control?.action === 'seek') session.seek(Number(control.turn) || 0, Number.isInteger(control.index) ? control.index : session.index);
  else if (control?.action === 'speed') session.setSpeed(Number(control.value));
  else if (control?.action === 'pause') session.setPaused(Boolean(control.value));
  else if (control?.action === 'next') session.next();
  return onlineState();
}

// Replays from elsewhere: chosen in a dialog (paths null) or dropped on the page
async function importReplays(paths) {
  let chosen = paths;
  if (!chosen) {
    const answer = await dialog.showOpenDialog(window, { title: 'Open a replay', properties: ['openFile', 'multiSelections'],
      filters: [{ name: 'Replays', extensions: [replays.EXTENSION.slice(1)] }] });
    if (answer.canceled) return { files: [], ...replaysState() };
    chosen = answer.filePaths;
  }
  const files = [], problems = [];
  let added = 0;
  for (const source of [].concat(chosen).filter(each => typeof each === 'string').slice(0, 50)) {
    try { const done = replays.importFile(replaysFolder(), source); files.push(done.file); added += done.added; }
    catch (error) { problems.push(`${path.basename(source)}: ${error.message}`); }
  }
  if (added) log(`Added ${added === 1 ? 'a replay' : `${added} replays`} to the replays folder.`);
  if (problems.length && !files.length) throw new Error(problems.join(' '));
  return { files, problems, ...replaysState() };
}

// Stops what the launcher is running, as Stop does.
function stopActive() {
  if (!active?.child) return false;
  stoppedAt = Date.now();
  if (process.platform === 'win32') spawn('taskkill', ['/PID', String(active.child.pid), '/T', '/F'], { windowsHide: true });
  else { try { process.kill(-active.child.pid, 'SIGTERM'); } catch (error) { if (error.code !== 'ESRCH') throw error; } }
  return true;
}

// Leaving a room closes its game, and the room with it.
function leaveRoom() {
  if (!battle) return;
  // a replay starting its game again for a seek doesn't, once it's stopped
  if (battle.role === 'replay') battle.session.closing = true;
  if (isPlayLabel(active?.label)) stopActive();
  else {
    battle.session.close();
    battle = null;
    broadcastOnline();
  }
}

// The game not chosen on the Play page, when it's installed: its name and whether an update waits for it, so the
// update window can update it too (renderer.js updateOtherGame).
function otherGameState() {
  const id = games.ids().find(each => each !== config.game), fields = id && games.allFields(config)[id];
  if (!fields?.repo) return null;
  try {
    if (!binaryReady(fields.repo, id)) return null;
    return { id, name: `Pokémon ${games.get(id).shortName}`, needsUpdate: !game.isCurrent(fields.repo, fields.gameSource?.resolved || games.get(id).release) };
  } catch (_) { return null; }
}

function state() {
  const info = port.platformInfo();
  let romError = '';
  if (config.rom) { try { port.validateRom(config.rom, config.game); } catch (error) { romError = error.message; } }
  const repoReady = port.isPort(config.repo, config.game);
  const ready = repoReady && binaryReady();
  const installedBuild = ready ? game.installed(config.repo, config.game) : null;
  const release = activeGame().release;
  const rSave = saveRun(currentSaveDirectory(), config.game);
  const rReady = repoReady && randomizerReady(config.repo);
  const rPlanned = randomizer.plannedRun(config.settings, randomizerCapabilities(config.repo, repoReady));
  const rCanApply = Boolean(rSave.exists && (rPlanned ? rReady : true) && !randomizer.runsEqual(rSave.run, rPlanned));
  return {
    config, platform: info, appMenuAction: appMenu.status(appMenuShortcut()),
    newSettings: SETTING_NOTICES.filter(id => !config.settingsSeen.includes(id)),
    // the setup guide is still to be shown (a new player's Begin setup, or anyone's next Play)
    setupGuideDue: setupGuideDue(),
    // the Substitute doll's pictures are still to be rendered, from the chosen game's disc (doll-icons.js)
    dollIconsDue: Boolean(supports('generations') && romError === '' && config.rom && !dollIconsReady()),
    // The game chosen on the Play page, the others to choose from, and what the chosen one has of the launcher's
    // features; and its release's repositories, for Game source's placeholders.
    currentGame: { ...games.summary(config.game), release: { repository: release.repository, branch: release.branch,
      decompRepository: release.decompRepository } }, repoReady, portable: Boolean(portableRoot),
    portableFolder: portableRoot && path.basename(portableRoot), pathProblem: blockedPath || pathProblem(),
    // Where the build tools download: the launcher's data folder, wherever the game is installed.
    toolsFolder: path.dirname(buildTools.rootFor(app.getPath('userData'))),
    romReady: Boolean(config.rom) && !romError, romError,
    // Colosseum's disc, which XD's later generations are made from (prepareGenerations)
    teamDiscReady: config.game === games.DEFAULT ? Boolean(config.rom) && !romError : teamDiscReady(),
    hdVisualsReady: repoReady && hdVisualsReady(config.repo, config.settings),
    texturesInstalled: repoReady && supports('hdTextures') && port.texturePackInstalled(config.repo, config.game),
    pbr: pbrState(),
    usum: usumState(),
    modelRevision,
    // (a fresh setup downloads the pack and its patch of fixed images)
    texturePack: (pack => pack && { size: pack.size + (pack.patch?.size || 0), unpacked: pack.unpacked })(port.texturePack(config.game)) || { size: 0, unpacked: 0 },
    languages: languagePacks.choices(languageFolder(), languagePacks.catalogFor(config.game), config.settings.language),
    // Whether this game has packs the launcher downloads, or only ones put in its folder (fan translations)
    languageCatalog: languagePacks.catalogFor(config.game).packs.length > 0,
    // Whether the game on disk reads language packs.
    languagesReady: repoReady && supports('languagePacks') && gameReadsLanguages(config.repo, config.game),
    binaryReady: ready,
    tools: toolsStatus(),
    gameSource: config.gameSource ? { override: config.gameSource.override, version: config.gameSource.resolved.version } : null,
    game: { launcherVersion: app.getVersion(), availableVersion: currentSource().version,
      installedVersion: installedBuild?.gameVersion || null,
      installedToolVersion: installedBuild?.toolVersion || null,
      toolVersion: buildTools.toolsetFor(), needsUpdate: repoReady && !game.isCurrent(config.repo, currentSource()),
      previousReady: Boolean(config.previousInstall && binaryReady(config.previousInstall.repo)) },
    otherGame: otherGameState(),
    active: activityState(), appUpdate, logs: activityLog.snapshot(), logResetSequence: activityLog.resetSequence(),
    saveDirectory: currentSaveDirectory(), backupDirectory: saves.backupRoot(), saveSlots: saveSlots(), saveSlotsSupported: playsSaveSlots(),
    // the Nature mints switch: not for a game on disk from before them (one not built yet will have them)
    mintsSupported: !binaryReady() || onlineFeatures(config.repo).mints,
    backups: saves.listBackups().filter(item => item.source === currentSaveDirectory()),
    crashReports: crashReports.summary(crashReports.directory()), directPlayFailure, reportOffer: publicOffer(), openglOffer, closeGameOffer: publicCloseGameOffer(), discNotice,
    // The run on the memory card, and whether the game on disk can play one.
    randomizerSave: rSave, randomizerReady: rReady,
    randomizerApply: rCanApply ? {
      revert: !rPlanned,
      from: randomizer.runSummary(rSave.run, config.game),
      to: randomizer.runSummary(rPlanned, config.game)
    } : null,
    randomizerGenerations: repoReady && onlineFeatures(config.repo).randomizerGenerations,
    randomizerGen6: repoReady && onlineFeatures(config.repo).randomizerGen6,
    randomizerGen7: repoReady && onlineFeatures(config.repo).randomizerGen7,
    randomizerPacks: repoReady && onlineFeatures(config.repo).randomizerPacks,
    randomizerNoRepeats: repoReady && onlineFeatures(config.repo).randomizerNoRepeats,
    randomizerItems: repoReady && onlineFeatures(config.repo).randomizerItems,
    randomizerBaseForms: repoReady && onlineFeatures(config.repo).randomizerBaseForms,
    usage: usageCount, online: onlineState(),
    gba: { ...gbaLink.status(config.gba), backupFolder: gbaBackupFolder() }
  };
}

// Copies of GBA saves the game keeps before a GBA first starts in a session, beside the launcher's own backups.
function gbaBackupFolder() { return path.join(saves.backupRoot(), 'GBA saves'); }

// Stable never sees a pre-release. Beta and pull request previews are opt-in,
// and may be older than what is installed, so leaving one can go back down.
function applyUpdateChannel() {
  if (!updater) return;
  const channel = config.settings.updateChannel;
  const url = process.env.COLO_LAUNCHER_UPDATE_URL;
  updater.setFeedURL(url ? { provider: 'generic', url } : updateChannel.feedFor(channel));
  updater.channel = 'latest';
  updater.allowPrerelease = channel !== 'stable';
  updater.allowDowngrade = channel !== 'stable' || app.getVersion().includes('-');
}

async function checkAppUpdate() {
  if (!updater) return appUpdate;
  try { await updater.checkForUpdates(); }
  catch (error) {
    const missing = config.settings.updateChannel !== 'stable' && /\b404\b/.test(error.message);
    appUpdate = { state: 'error', kind: 'auto', message: missing
      ? `${updateChannel.channelLabel(config.settings.updateChannel)} is no longer available. Choose another update channel in Settings.`
      : `Launcher update check failed: ${error.message}` };
    broadcast('app-update', appUpdate);
    log(appUpdate.message);
  }
  return appUpdate;
}

async function updateChannels() {
  let releases = null;
  try {
    const response = await net.fetch(`https://api.github.com/repos/${updateChannel.REPOSITORY}/releases?per_page=100`,
      { headers: { Accept: 'application/vnd.github+json' } });
    if (response.ok) releases = await response.json();
  } catch (_) { /* offline: Stable, Beta and the current choice are still offered */ }
  const channels = updateChannel.channelsFromReleases(releases);
  const chosen = config.settings.updateChannel;
  if (!channels.some(item => item.id === chosen))
    channels.push({ id: chosen, label: updateChannel.channelLabel(chosen), detail: 'No longer available', missing: true });
  return channels;
}

let releaseNotes = null;
// The published changelog, or the copy bundled with this launcher when GitHub
// cannot be reached. Development runs read the local file so edits show.
async function loadChangelog() {
  if (releaseNotes) return releaseNotes;
  let bundled = changelog.normalize(null);
  try { bundled = changelog.normalize(JSON.parse(fs.readFileSync(path.join(__dirname, '..', changelog.FILE), 'utf8'))); }
  catch (error) { log(`Could not read the bundled changelog: ${error.message}`); }
  if (!app.isPackaged && !process.env.COLO_CHANGELOG_URL) return (releaseNotes = bundled);
  try {
    const response = await net.fetch(changelog.url(), { cache: 'no-cache', signal: AbortSignal.timeout(8000) });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    releaseNotes = changelog.merge(changelog.normalize(await response.json()), bundled);
    return releaseNotes;
  } catch (error) {
    log(`Showing the changelog bundled with this launcher: ${error.message}`);
    return bundled;
  }
}

let betaShown = null;
async function changelogState() {
  const { releases, beta } = await loadChangelog();
  const options = { current: app.getVersion(), returning: config.completedSetup };
  betaShown = changelog.isBeta(app.getVersion()) ? beta : null;
  return { releases, current: changelog.baseVersion(app.getVersion()),
    unseen: changelog.unseen(releases, { ...options, seen: config.changelogSeen }).map(release => release.version),
    beta: betaShown && { ...betaShown, unseen: changelog.unseenBeta(betaShown, { ...options, seen: config.changelogBetaSeen }) } };
}

// The release only moves forward, so leaving a preview for an older release
// and coming back does not repeat notes already shown.
function markChangelogSeen() {
  const version = changelog.baseVersion(app.getVersion());
  const betaKey = changelog.betaKey(betaShown);
  const newer = version && (!config.changelogSeen || changelog.compareVersions(version, config.changelogSeen) > 0);
  if (!newer && (!betaKey || betaKey === config.changelogBetaSeen)) return;
  if (newer) config.changelogSeen = version;
  if (betaKey) config.changelogBetaSeen = betaKey;
  saveConfig();
}

// Development runs stay out of the numbers unless pointed at a test API.
// Launcher updates. Update automatically on: found updates download by themselves and install when the launcher
// quits. Off: the launcher still checks, as it opens and every half hour, so the top bar can show Update ready. Its
// update (renderer.js startUpdate) downloads it (download-app-update), then restarts into it (install-app-update).
function setupAppUpdater() {
  const url = process.env.COLO_LAUNCHER_UPDATE_URL;
  const bundledFeed = fs.existsSync(path.join(process.resourcesPath, 'app-update.yml'));
  const releasesPage = `https://github.com/${updateChannel.REPOSITORY}/releases/latest`;
  ipcMain.handle('open-releases-page', () => shell.openExternal(releasesPage));
  // The updater would replace a portable launcher with the installer build.
  if (portableRoot) {
    appUpdate = { ...portable.updateNotice(app.getVersion(), null), kind: 'portable' };
    const check = async () => {
      try {
        const response = await net.fetch(`https://api.github.com/repos/${updateChannel.REPOSITORY}/releases/latest`,
          { headers: { Accept: 'application/vnd.github+json' }, signal: AbortSignal.timeout(8000) });
        if (response.ok) {
          const before = appUpdate.state;
          const notice = portable.updateNotice(app.getVersion(), (await response.json())?.tag_name);
          appUpdate = { ...notice, kind: 'portable', version: notice.latest || null };
          broadcast('app-update', appUpdate);
          if (appUpdate.state === 'available' && before !== 'available') log(appUpdate.message);
        }
      } catch (_) { /* offline, or GitHub's hourly limit: keep the last notice */ }
      return appUpdate;
    };
    if (app.isPackaged) check();
    ipcMain.handle('check-app-update', check);
    ipcMain.handle('download-app-update', () => shell.openExternal(releasesPage));
    return;
  }
  if (!app.isPackaged || (!url && !bundledFeed) || (process.platform === 'linux' && !process.env.APPIMAGE)) {
    appUpdate = { state: 'unconfigured', kind: 'none', message: app.isPackaged ? 'Launcher updates are unavailable for this install.' : 'Launcher updates come with new releases.' };
    ipcMain.handle('check-app-update', () => appUpdate);
    ipcMain.handle('download-app-update', () => { throw new Error('This launcher doesn\'t update itself. Download a new one from the releases page.'); });
    return;
  }
  ({ autoUpdater: updater } = require('electron-updater'));
  // Updates keep the AppImage's name and folder, so shortcuts to it keep working
  if (process.platform === 'linux') appImageUpdate.keepAppImagePath(updater);
  updater.autoDownload = config.settings.autoUpdate;
  updater.autoInstallOnAppQuit = true;
  applyUpdateChannel();
  const set = (state, message, extra = {}) => {
    const changed = state !== appUpdate.state;
    appUpdate = { ...appUpdate, percent: null, ...extra, state, message, kind: 'auto' }; broadcast('app-update', appUpdate);
    // the Online page says whether an update would let this player into a room (myOnlineVersions)
    if (changed && window) broadcastOnline();
    if (state !== 'downloading' || !message.startsWith('Downloading launcher update:')) log(message);
  };
  updater.on('checking-for-update', () => set('checking', 'Checking launcher updates…'));
  updater.on('update-available', info => {
    if (updater.autoDownload) set('downloading', `Downloading launcher ${info.version}…`, { version: info.version });
    else set('available', `Launcher ${info.version} is out. Press Update ready in the top bar to get it.`, { version: info.version });
  });
  updater.on('update-not-available', () => set('current', 'Launcher is up to date.', { version: null }));
  updater.on('download-progress', progress => set('downloading', `Downloading launcher update: ${Math.round(progress.percent)}%`, { percent: Math.round(progress.percent) }));
  updater.on('update-downloaded', info => set('ready', `Launcher ${info.version} downloaded; it will install when you quit.`, { version: info.version }));
  updater.on('error', error => {
    // A download asked for with Update now that failed: the update is still out, ready to try again.
    if (appUpdate.state === 'downloading' && !updater.autoDownload) set('available', `Launcher update download failed: ${error.message}`);
    else set('error', `Launcher update check failed: ${error.message}`);
  });
  // Checks run whether or not updates are automatic; with them off, nothing downloads by itself.
  const check = () => { if (!['downloading', 'ready'].includes(appUpdate.state)) checkAppUpdate(); };
  // At once: the window reads appUpdate as it loads, and is sent each change after.
  check();
  setInterval(check, 30 * 60 * 1000);
  ipcMain.handle('check-app-update', () => checkAppUpdate());
  ipcMain.handle('download-app-update', async () => {
    if (appUpdate.state === 'ready' || appUpdate.state === 'downloading') return appUpdate;
    if (appUpdate.state !== 'available') throw new Error('No launcher update is waiting to download. Check for updates first.');
    set('downloading', `Downloading launcher ${appUpdate.version}…`);
    updater.downloadUpdate().catch(() => { /* the 'error' event says why */ });
    return appUpdate;
  });
  ipcMain.handle('install-app-update', () => {
    if (appUpdate.state !== 'ready') throw new Error('No launcher update is ready to install.');
    if (operation || active) throw new Error('Finish the current task or close the game before installing the update.');
    // Install silently, then relaunch from the installer itself. Opening the
    // launcher by hand while the installer still runs gets that copy closed.
    updater.quitAndInstall(true, true);
  });
}

function registerHandlers() {
  ipcMain.handle('copy-activity-log', () => {
    clipboard.writeText(sessionLog.read([...partialOutput.values()].sort((a, b) => a.id - b.id)));
    return { copied: true };
  });
  ipcMain.handle('save-activity-log', async () => {
    const chosen = await dialog.showSaveDialog(window, { title: 'Save activity log',
      defaultPath: path.join(app.getPath('downloads'), 'Colosseum-activity.log'),
      filters: [{ name: 'Activity log', extensions: ['log'] }] });
    if (chosen.canceled || !chosen.filePath) return { cancelled: true };
    sessionLog.save(chosen.filePath, [...partialOutput.values()].sort((a, b) => a.id - b.id));
    return { saved: true };
  });
  const senderWindow = event => BrowserWindow.fromWebContents(event.sender);
  ipcMain.handle('set-ui-scale', (_event, value) => {
    const n = Number(value);
    previewUiScale = Number.isFinite(n) ? Math.min(150, Math.max(80, Math.round(n))) : null;
    applyWindowZoom?.();
  });
  ipcMain.handle('window-state', event => windowState(senderWindow(event)));
  ipcMain.handle('window-minimize', event => {
    const target = senderWindow(event);
    target?.minimize();
    return { minimized: target?.isMinimized() || false };
  });
  // The middle window button maximizes, which leaves the taskbar or Dock showing. Full screen is F11
  // (window-toggle-full-screen), and the same button leaves it.
  ipcMain.handle('window-toggle-maximize', event => {
    const target = senderWindow(event);
    if (!target) return windowState(null);
    if (target.isFullScreen()) target.setFullScreen(false);
    else if (target.isMaximized()) target.unmaximize();
    else target.maximize();
    return windowState(target);
  });
  ipcMain.handle('window-toggle-full-screen', event => {
    const target = senderWindow(event);
    if (!target) return windowState(null);
    target.setFullScreen(!target.isFullScreen());
    return windowState(target);
  });
  ipcMain.handle('window-close', event => senderWindow(event)?.close());
  ipcMain.handle('state', async () => { await checkTools(); return state(); });
  ipcMain.handle('randomizer-new-seed', () => randomizer.newSeed());
  ipcMain.handle('select-game', (_event, id) => selectGame(String(id)));
  const readSpoilerInputs = () => {
    requireFeature('randomizer', 'The randomizer');
    const { run } = saveRun(currentSaveDirectory(), config.game);
    if (!run) throw new Error('Your save isn\'t a randomized run, so there are no spoilers to show.');
    let raw = null;
    try { raw = fs.readFileSync(spoilerFile(), 'utf8'); } catch (_) { /* written when the game opens the run */ }
    if (!randomizer.spoilerMatches(raw, run)) throw new Error('Open your save in the game once first: the spoiler log is written when it loads.');
    // the disc's Pokémon and a later generation's, which the log has by number, then packs' own, which it has by their places
    const list = pokedexList(port.validateRom(config.rom, config.game)), later = entry => entry.pack.id.startsWith('generation-');
    return { raw, species: [...list.species, ...list.packs.filter(later)], packs: list.packs.filter(entry => !later(entry)) };
  };
  ipcMain.handle('randomizer-spoilers-data', () => {
    const { raw, species, packs } = readSpoilerInputs();
    return randomizer.spoilerData(raw, species, packs, config.game);
  });
  ipcMain.handle('randomizer-spoilers', async () => {
    const { raw, species, packs } = readSpoilerInputs();
    const readable = path.join(app.getPath('userData'), 'Randomizer spoilers.txt');
    fs.writeFileSync(readable, randomizer.spoilerText(raw, species, packs, config.game));
    await shell.openPath(readable);
  });
  ipcMain.handle('randomizer-apply-to-save', () => {
    requireFeature('randomizer', 'The randomizer');
    if (active || operation || storyGame === config.game)
      throw new Error(`Close ${shortGameName(config.game)} before changing your save's randomizer settings.`);
    const repoReady = port.isPort(config.repo, config.game);
    const planned = randomizer.plannedRun(config.settings, randomizerCapabilities(config.repo, repoReady));
    if (planned && !(repoReady && randomizerReady(config.repo)))
      throw new Error('Update your game before applying randomizer settings to your save.');
    let spoilerRaw = null;
    try { spoilerRaw = fs.readFileSync(spoilerFile(), 'utf8'); } catch (_) { /* optional */ }
    const result = randomizer.applyRunToSave(currentSaveDirectory(), planned, {
      gameId: config.game, backups: saves.backupRoot(), spoilerRaw, speciesByNational: speciesByNationalMap()
    });
    saveRun.invalidate();
    try { fs.rmSync(spoilerFile(), { force: true }); } catch (_) { /* next load writes a fresh spoiler log */ }
    log(planned
      ? `Applied randomizer settings to ${shortGameName(config.game)}'s save (${randomizer.runSummary(planned, config.game)}).`
      : `Removed randomizer settings from ${shortGameName(config.game)}'s save (reverted to normal game).`);
    return { ...state(), randomizerApplied: { revert: !planned, frozenCount: result.frozenCount, backup: Boolean(result.backup) } };
  });
  ipcMain.handle('pokemon-page', (_event, checkPacks) => pokemonPage(checkPacks));
  ipcMain.handle('pokemon-species', () => {
    const { species, packs } = saveSpecies(config.game);
    return [...packs.map(entry => ({ ...entry, id: entry.speciesId })), ...species]
      .map(({ id, name, types, stats, sprite, spriteShiny }) => ({ id, name, types, stats, sprite, spriteShiny }));
  });
  ipcMain.handle('ecard-state', () => ecardState());
  ipcMain.handle('ecard-next', (_event, file) => ecardChooseNext(file));
  ipcMain.handle('ecard-import', async () => {
    const chosen = await dialog.showOpenDialog(window, { title: 'Import e-Reader card dumps (.raw)', properties: ['openFile', 'multiSelections'],
      filters: [{ name: 'e-Reader card dumps', extensions: ['raw'] }, { name: 'All files', extensions: ['*'] }] });
    if (chosen.canceled) return { ...ecardState(), imported: null };
    const { imported, skipped } = ecards.importCards(chosen.filePaths, ecardImportFolder());
    if (imported.length && config.ecardFolder !== ecardImportFolder()) {
      fs.rmSync(ecardNextFile(), { force: true });
      config.ecardFolder = ecardImportFolder();
      saveConfig();
    }
    log(`e-Reader cards: imported ${imported.length}${skipped.length ? `, skipped ${skipped.length} that aren't Pokémon Colosseum-e card dumps` : ''}`);
    return { ...ecardState(), imported: imported.length, skipped };
  });
  ipcMain.handle('ecard-choose-folder', async () => {
    const chosen = await dialog.showOpenDialog(window, { title: 'Choose the folder of your e-Reader card dumps (.raw)', properties: ['openDirectory'] });
    if (chosen.canceled) return ecardState();
    if (config.ecardFolder !== chosen.filePaths[0]) fs.rmSync(ecardNextFile(), { force: true });
    config.ecardFolder = chosen.filePaths[0];
    saveConfig();
    log(`e-Reader cards: ${config.ecardFolder} (${ecardState().cards.length} cards)`);
    return ecardState();
  });
  ipcMain.handle('pokemon-change-form', (_event, place, identity, to) => {
    const where = { area: place?.area === 'box' ? 'box' : 'party', box: Number(place?.box) || 0, slot: Number(place?.slot) || 0 };
    const who = { species: Number(identity?.species) || 0, rnd: Number(identity?.rnd) >>> 0, trainer: Number(identity?.trainer) >>> 0 };
    return changeForm(where, who, Number(to));
  });
  ipcMain.handle('shadowtrade-offer', async (_event, place) => {
    const where = { area: place?.area === 'box' ? 'box' : 'party', box: Number(place?.box) || 0, slot: Number(place?.slot) || 0 };
    const access = tradeAccess(config.game);
    if (!access) throw new Error('Continue your save in the game first.');
    return trades().offer(access, where);
  });
  ipcMain.handle('shadowtrade-sync', () => syncTrades().then(() => trades().view()));
  ipcMain.handle('shadowtrade-cancel', (_event, id) => trades().cancel(String(id), tradeAccess));
  ipcMain.handle('online-trade', async (_event, action, value) => {
    const manager = onlineTrades();
    if (action === 'view') return manager.view();
    if (action === 'open') { if (localTradesInstance?.isOpen && !localTradesInstance.state.journal.length) localTradesInstance.close(); return manager.open(config.game, value ? String(value) : null); }
    if (action === 'offer') return manager.offer(value ? { area: value.area === 'box' ? 'box' : 'party', box: Number(value.box) || 0, slot: Number(value.slot) || 0 } : null);
    if (action === 'ready') { manager.ready(); return manager.view(); }
    if (action === 'unready') { manager.unready(); return manager.view(); }
    if (action === 'leave') { manager.leave(); return manager.view(); }
    if (action === 'sync') return manager.sync();
    throw new Error('No such trade action.');
  });
  ipcMain.handle('local-trade', async (_event, action, value) => {
    const manager = localTrades(), view = () => manager.view(config.game);
    if (action === 'view') return view();
    if (action === 'open') { if (onlineTrades().room) throw new Error('Leave the trade room first.'); manager.open(); return view(); }
    if (action === 'close') { manager.close(); return view(); }
    if (action === 'pick') {
      const place = value?.place ? { area: value.place.area === 'box' ? 'box' : 'party', box: Number(value.place.box) || 0, slot: Number(value.place.slot) || 0 } : null;
      manager.pick(String(value?.game), place);
      return view();
    }
    if (action === 'trade') { await manager.trade(); return view(); }
    if (action === 'sync') { await syncLocalTrades(); return view(); }
    throw new Error('No such trade action.');
  });
  ipcMain.handle('play-together', (_event, value) => {
    if (value?.mode === 'host' && storyCoop && storyGame === activeGame().id && storyLive?.link?.hello?.caps?.has('coop-host.1'))
      return storyCoop.host(value?.name, { listed: value?.listed });
    return exclusive(playLabel(), () => playTogether(value), true);
  });
  ipcMain.handle('together-state', () => togetherSnapshot());
  ipcMain.handle('together-rooms', () => listCoopRooms({ fetch: (...args) => net.fetch(...args) }));
  ipcMain.handle('together-listed', (_event, listed) => {
    const on = Boolean(listed);
    config.together = together.remembered({ ...config.together, listed: on });
    saveConfig();
    if (storyCoop?.state()) {
      storyCoop.setListed(on, { notifyGame: true });
    } else if (playingTogetherRelay && playingTogetherRelay.role === 'host') {
      playingTogetherRelay.setListed(on);
      if (playingTogetherState) playingTogetherState = { ...playingTogetherState, listed: on };
      try { storyLive?.link?.send('coop-listed', { listed: on ? '1' : '0' }); } catch (_) {}
      broadcastTogether(playingTogetherState);
    } else {
      try { storyLive?.link?.send('coop-listed', { listed: on ? '1' : '0' }); } catch (_) {}
      broadcastTogether();
    }
    return togetherSnapshot();
  });
  ipcMain.handle('together-copy', (_event, code) => { clipboard.writeText(String(code || '').slice(0, 7)); return true; });
  ipcMain.handle('together-stop', () => {
    if (storyCoop?.state()) storyCoop.stop(true);
    else if (playingTogetherRelay) {
      try { playingTogetherRelay.close(); } catch (_) {}
      playingTogetherRelay = null;
      playingTogetherState = null;
      broadcastTogether(null);
    }
    return true;
  });
  ipcMain.handle('save-import', async (_event, action, value) => {
    if (action === 'view') return importView();
    if (action === 'open') return importOpen(String(value));
    if (action === 'close') { importing = null; return importView(); }
    if (action === 'import') {
      const places = (Array.isArray(value) ? value : []).slice(0, 6 + 18 * 30).map(place => ({ area: place?.area === 'box' ? 'box' : 'party', box: Number(place?.box) || 0, slot: Number(place?.slot) || 0 }));
      return importPokemon(places);
    }
    throw new Error('No such import action.');
  });
  ipcMain.handle('pokemon-edit-open', (_event, place) => pokemonEditOpen(place));
  ipcMain.handle('pokemon-edit-save', (_event, payload) => pokemonEditSave(payload));
  ipcMain.handle('online-save', (_event, value) => {
    config.online = parties.normalize(value);
    saveConfig();
    return onlineState();
  });
  ipcMain.handle('online-music-songs', () => onlineMusicSongs());
  ipcMain.handle('online-rooms', () => online.listRooms({ fetch: (...args) => net.fetch(...args) }));
  ipcMain.handle('usage-refresh', () => reporter?.refresh());
  ipcMain.handle('online-create', () => createRoom());
  ipcMain.handle('online-join', (_event, code) => joinRoom(code));
  ipcMain.handle('online-watch', (_event, code) => watchRoom(code));
  ipcMain.handle('online-leave', () => leaveRoom());
  ipcMain.handle('online-pick', (_event, order) => pickPokemon(Array.isArray(order) ? order.map(Number) : []));
  ipcMain.handle('replays-list', () => replaysState());
  ipcMain.handle('replays-watch', (_event, file) => watchReplay(String(file)));
  ipcMain.handle('replays-control', (_event, control) => replayControl(control));
  ipcMain.handle('replays-options', (_event, value) => setReplayOptions(value));
  ipcMain.handle('replays-keep', (_event, file, kept) => { replays.setKept(replaysFolder(), String(file), kept); return replaysState(); });
  ipcMain.handle('replays-delete', (_event, file) => { replays.remove(replaysFolder(), String(file)); return replaysState(); });
  ipcMain.handle('replays-import', (_event, paths) => importReplays(Array.isArray(paths) ? paths.map(String) : null));
  ipcMain.handle('replays-show', (_event, file) => {
    const at = file ? replays.inFolder(replaysFolder(), String(file)) : null;
    if (at) shell.showItemInFolder(at);
    else { fs.mkdirSync(replaysFolder(), { recursive: true }); shell.openPath(replaysFolder()); }
  });
  ipcMain.handle('pokedex-details', (_event, key, forms) => pokedexDetails(key, forms));
  // (the team builder's Pokémon too: Colosseum's disc's, in XD as well)
  ipcMain.handle('pokedex', (_event, reload) => {
    if (!supports('teamBuilder')) requireFeature('pokedex', 'The Pokédex');
    if (reload === true) clearModelPreviews();
    return pokedexList(supports('pokedex') ? port.validateRom(config.rom, config.game) : teamDisc());
  });
  // gameTakesSets: false when the installed game is from before sets, and battles with its species only
  // categories: each later generation's own physical or special for a move, as its battle rules make it
  // generations: what a party of a later generation is offered (src/battle-data.js), with its Pokémon to pick from (dex)
  ipcMain.handle('battle-data', () => {
    requireFeature('teamBuilder', 'The team builder');
    const rom = teamDisc(), data = battleData(rom);
    const later = Object.fromEntries(Object.entries(data.generations || {}).map(([generation, each]) => {
      let dex = [];
      try { dex = generationDex(rom, Number(generation)); } catch (error) { log(`Team builder: couldn't list the Generation ${generation} Pokémon (${error.message}).`); }
      return [generation, { ...each, dex }];
    }));
    return { ...data, generations: later, fairy: fairyBattleData(rom), gameTakesSets: !binaryReady() || onlineFeatures(config.repo).members,
      categories: Object.fromEntries(generations.available().filter(each => each.generation > generations.COLOSSEUM_RULES)
        .map(each => [each.generation, generations.moveCategories(each.generation)])) };
  });
  ipcMain.handle('pokedex-model', (_event, key, form) => {
    const look = pokedexLook(key, String(form)), rom = port.validateRom(config.rom, config.game);
    if (look.doll) return withHdTextures(pokedexData.dollModel(rom));
    return withHdTextures(look.pkx ? hsdModel.parseModel(look.pkx) : pokedexData.model(rom, look.national, String(form)));
  });
  // Save model…: the model on screen saved where the player chooses (model-file.js), answered with the file's name, or
  // null when they cancel. `files` are the ways it can be saved, the first offered first; the type chosen picks one.
  const saveModel = async files => {
    const chosen = await dialog.showSaveDialog(window, { title: 'Save model', defaultPath: path.join(app.getPath('downloads'), files[0].name),
      filters: [...files.map(each => modelFile.kindOf(each.name)), { name: 'All files', extensions: ['*'] }] });
    if (chosen.canceled || !chosen.filePath) return null;
    fs.writeFileSync(chosen.filePath, modelFile.chosenFile(files, chosen.filePath).data);
    return path.basename(chosen.filePath);
  };
  ipcMain.handle('pokedex-save-model', (_event, key, form, label) => {
    const look = pokedexLook(key, String(form));
    if (look.pkx) return saveModel([{ name: modelFile.madeModelName(label), data: look.pkx }]);
    const rom = port.validateRom(config.rom, config.game), disc = new Disc(rom);
    let files;
    try { files = modelFile.discModelFiles(disc, String(label || 'That Pokémon'), { file: look.doll ? pokedexNames.DOLL_ARCHIVE : pokedexData.archive(rom, look.national, String(form)) }); }
    finally { disc.close(); }
    return saveModel(files);
  });
  // The Customize page: a hero's model with its textures sorted into colour regions, and the colours chosen.
  ipcMain.handle('hero-model', (_event, id, kind) => {
    requireFeature('customize', 'Customize');
    return heroAsk({ rom: port.validateRom(config.rom, config.game), game: config.game, hero: String(id), kind: ['stand', 'field'].includes(kind) ? kind : 'battle', ...heroFolders(), ...importedForWorker() });
  });
  ipcMain.handle('hero-clip', (_event, id, motion, wesMoves) => {
    requireFeature('customize', 'Customize');
    return heroAsk({ rom: port.validateRom(config.rom, config.game), game: config.game, hero: String(id), motion: String(motion), wesMoves: Boolean(wesMoves), ...importedForWorker() });
  });
  // Import model…: a .glb of the player's made into the game's format (model-import.js, in its own worker), kept as a
  // character of the Customize page's (model-import-store.js). Returns its entry, or null when no file was chosen.
  ipcMain.handle('hero-import-model', async () => {
    requireFeature('customize', 'Customize');
    const chosen = await dialog.showOpenDialog(window, { title: 'Import a character model', properties: ['openFile'],
      filters: [{ name: 'glTF binary model', extensions: ['glb'] }, { name: 'All files', extensions: ['*'] }] });
    if (chosen.canceled || !chosen.filePaths[0]) return null;
    const file = chosen.filePaths[0], glb = fs.readFileSync(file);
    const { pkx, info } = await convertModel(glb);
    const entry = importStore.save(app.getPath('userData'), { label: path.basename(file).replace(/\.glb$/i, ''), glb, pkx, info });
    log(`Customize: imported ${path.basename(file)} as ${entry.id} (${info.triangles} triangles, ${info.joints} joints, ${info.clips.length} animations)`);
    return entry;
  });
  ipcMain.handle('hero-remove-model', (_event, id) => {
    requireFeature('customize', 'Customize');
    heroStopWorker();   // (it may hold the model read)
    return importStore.remove(app.getPath('userData'), String(id));
  });
  // Which of an imported character's own animations it stands, walks and runs with in the story; returns its entry
  ipcMain.handle('hero-import-roles', (_event, id, roles) => {
    requireFeature('customize', 'Customize');
    const entry = importStore.setRoles(app.getPath('userData'), String(id), roles);
    log(`Customize: ${entry.label} stands, walks and runs with ${JSON.stringify(entry.roles)}`);
    return entry;
  });
  ipcMain.handle('hero-close', () => heroStopWorker());
  // A hero's model as the page shows it (`kind` 'stand' or 'battle', as hero-look.js reads it): the battle model's own
  // archive (or the .pkx in it), or the field model's entry of the shared one it's in.
  ipcMain.handle('hero-save-model', async (_event, id, kind) => {
    requireFeature('customize', 'Customize');
    const imported = importStore.list(app.getPath('userData')).find(each => each.id === String(id));
    if (imported) return saveModel([{ name: modelFile.madeModelName(imported.label), data: importStore.readModel(app.getPath('userData'), imported.id) }]);
    const hero = heroColors.heroIn(String(id), config.game);
    if (!hero) throw new Error('There\'s no such hero.');
    const disc = new Disc(port.validateRom(config.rom, config.game));
    let files;
    try { files = modelFile.discModelFiles(disc, hero.label, heroColors.drawnModel(hero, kind === 'stand' || kind === 'field' ? kind : 'battle')); }
    finally { disc.close(); }
    return saveModel(files);
  });
  // with the hero the save plays as, whom the player battles online as until they choose one
  // and the game whose heroes the page shows (its disc's)
  ipcMain.handle('hero-looks', () => {
    const imported = importStore.list(app.getPath('userData'));
    heroColors.setImported(imported);
    return { ...heroLook.readLooks(app.getPath('userData')), saveHero: saveHero(), game: config.game, imported,
      heroes: heroColors.heroesFor(config.game).map(hero => hero.id) };
  });
  ipcMain.handle('save-hero-looks', (_event, looks) => {
    heroColors.setImported(importStore.list(app.getPath('userData')));   // (the story may be an imported character's)
    return heroLook.saveLooks(app.getPath('userData'), looks);
  });
  // Hero colour presets to share (hero-colors.js presetText): on the clipboard, or in a file of the player's choosing.
  const sharedText = text => String(text ?? '').slice(0, heroColors.PRESET_LIMIT);
  ipcMain.handle('hero-preset-copy', async (_event, text) => { await clipboard.writeText(sharedText(text)); return true; });
  ipcMain.handle('hero-preset-paste', async () => sharedText(await clipboard.readText()));
  ipcMain.handle('hero-preset-save', async (_event, text, name) => {
    const file = `${String(name || 'hero').replace(/[^\w -]+/g, '').trim() || 'hero'} colours.json`;
    const chosen = await dialog.showSaveDialog(window, { title: 'Save hero colours', defaultPath: path.join(app.getPath('downloads'), file),
      filters: [{ name: 'Hero colours', extensions: ['json'] }] });
    if (chosen.canceled || !chosen.filePath) return null;
    fs.writeFileSync(chosen.filePath, `${sharedText(text)}\n`);
    return path.basename(chosen.filePath);
  });
  ipcMain.handle('hero-preset-open', async () => {
    const chosen = await dialog.showOpenDialog(window, { title: 'Open hero colours', properties: ['openFile'],
      filters: [{ name: 'Hero colours', extensions: ['json', 'txt'] }, { name: 'All files', extensions: ['*'] }] });
    const file = chosen.canceled ? null : chosen.filePaths?.[0];
    if (!file) return null;
    if (fs.statSync(file).size > heroColors.PRESET_LIMIT) throw new Error('That file is too big to be a hero colour preset.');
    return fs.readFileSync(file, 'utf8');
  });
  // The Story editor: the disc's trainers and shops, and the player's versions of them for the chosen game
  ipcMain.handle('story-editor', () => {
    requireFeature('storyEditor', 'The Story editor');
    return { ...storyEditorState(), data: storyEdits.view(storyDiscData()) };
  });
  // A trainer's battle model by its number (story-edits.js trainerModels), for the portrait on its card; null for none
  ipcMain.handle('story-trainer-model', (_event, model) => {
    requireFeature('storyEditor', 'The Story editor');
    const rom = port.validateRom(config.rom, config.game), data = storyDiscData(rom), file = data.trainerModels?.[Number(model)];
    return file ? heroAsk({ rom, game: data.game, trainer: file }) : null;
  });
  // { active, versions }: the game's whole entry, as the page has it now
  ipcMain.handle('story-editor-save', (_event, entry) => {
    requireFeature('storyEditor', 'The Story editor');
    const data = storyDiscData(), store = readStoryStore();
    const versions = (Array.isArray(entry?.versions) ? entry.versions : []).slice(0, storyEdits.MAX_VERSIONS)
      .map(version => storyEdits.normalizeVersion(version, data));
    store[data.game] = storyEdits.normalizeStore({ [data.game]: { active: entry?.active ?? null, versions } })[data.game];
    writeStoryStore(store);
    return storyEditorState();
  });
  ipcMain.handle('story-editor-export', async (_event, id) => {
    const data = storyDiscData(), entry = readStoryStore()[data.game], version = entry.versions.find(each => each.id === id);
    if (!version) throw new Error('Choose a version to export.');
    const safe = version.name.replace(/[^\w\- ]+/g, '').trim().replace(/\s+/g, '-') || 'story-edits';
    const chosen = await dialog.showSaveDialog(window, { title: 'Export story edits',
      defaultPath: path.join(app.getPath('downloads'), `${safe}.${data.game}-edits.json`),
      filters: [{ name: 'Story edits', extensions: ['json'] }] });
    if (chosen.canceled || !chosen.filePath) return { cancelled: true };
    fs.writeFileSync(chosen.filePath, JSON.stringify(storyEdits.exportVersion(storyEdits.normalizeVersion(version, data), data.game), null, 1));
    log(`Story editor: exported "${version.name}" to ${chosen.filePath}.`);
    return { file: path.basename(chosen.filePath) };
  });
  // a shared file (chosen, or dropped on the page: `paths`), as a new version
  ipcMain.handle('story-editor-import', async (_event, paths) => {
    const data = storyDiscData();
    let files = Array.isArray(paths) ? paths.map(String) : null;
    if (!files) {
      const chosen = await dialog.showOpenDialog(window, { title: 'Import story edits', properties: ['openFile', 'multiSelections'],
        filters: [{ name: 'Story edits', extensions: ['json'] }] });
      if (chosen.canceled || !chosen.filePaths.length) return { cancelled: true };
      files = chosen.filePaths;
    }
    const store = readStoryStore(), entry = store[data.game], imported = [];
    for (const file of files) {
      if (entry.versions.length >= storyEdits.MAX_VERSIONS) throw new Error(`You can keep up to ${storyEdits.MAX_VERSIONS} versions. Delete one to import another.`);
      if (fs.statSync(file).size > 8 << 20) throw new Error(`${path.basename(file)} is too big to be a set of story edits.`);
      const version = storyEdits.importVersion(fs.readFileSync(file, 'utf8'), data, entry.versions.map(each => each.name));
      entry.versions.push(version);
      imported.push(version);
      log(`Story editor: imported "${version.name}" from ${file}.`);
    }
    writeStoryStore(store);
    return { ...storyEditorState(), imported: imported.map(version => version.id) };
  });
  ipcMain.handle('pokedex-cry', (_event, key) => {
    const own = String(key).startsWith('pack:') ? pokedexPacks.get(String(key).slice('pack:'.length))?.ownCry : null;
    if (Buffer.isBuffer(own)) return own;
    // (a later generation's Pokémon's file, played as the game would: its disc cry when the file isn't a cry it can read)
    if (own) try { const wav = fs.readFileSync(own); pokemonPacks.readCry(wav); return wav; } catch (_) { /* its row's */ }
    const rom = port.validateRom(config.rom, config.game), wav = pokedexCries.wav(rom, pokedexCry(rom, key));
    if (!wav) throw new Error('That Pokémon has no cry on this disc.');
    return wav;
  });
  ipcMain.handle('jukebox-tracks', () => jukeboxTracks());
  ipcMain.handle('game-logos', () => gameLogos());
  ipcMain.handle('jukebox-render', (_event, id, lane, most) => jukeboxRender(String(id), String(lane), jukeboxSongs.asked(most)));
  ipcMain.handle('jukebox-close', () => jukeboxStopWorker());
  ipcMain.handle('jukebox-window-open', (_event, snapshot) => openJukeboxWindow(snapshot));
  ipcMain.handle('jukebox-window-take', () => { const taken = aged(jukeboxHandoff); jukeboxHandoff = null; return taken; });
  ipcMain.handle('jukebox-window-report', (event, snapshot) => { if (jukeboxWindowOpen() && event.sender === jukeboxWindow.webContents) jukeboxReport = { snapshot, at: Date.now() }; });
  ipcMain.handle('jukebox-window-close', () => closeJukeboxWindow());
  ipcMain.handle('jukebox-window-state', () => jukeboxWindowOpen());
  ipcMain.handle('jukebox-playlists', () => { requireFeature('jukebox', 'The Jukebox'); return readJukeboxPlaylists()[config.game] ?? []; });
  ipcMain.handle('jukebox-playlists-save', (_event, list) => saveJukeboxPlaylists(list));
  ipcMain.handle('soundtrack-state', () => soundtrackState());
  ipcMain.handle('soundtrack-replace', (event, id) => replaceSong(id, BrowserWindow.fromWebContents(event.sender)));
  ipcMain.handle('soundtrack-restore', (_event, id) => restoreSong(id));
  ipcMain.handle('soundtrack-open', () => {
    requireFeature('soundtrack', 'The custom soundtrack');
    fs.mkdirSync(soundtrackDirectory(), { recursive: true });
    return shell.openPath(soundtrackDirectory());
  });
  ipcMain.handle('pokedex-clip', (_event, key, form, index) => {
    const look = pokedexLook(key, String(form)), rom = port.validateRom(config.rom, config.game);
    if (look.doll) return pokedexData.dollClip(rom, Number(index));
    return look.pkx ? hsdModel.parseClip(look.pkx, Number(index)) : pokedexData.clip(rom, look.national, String(form), Number(index));
  });
  // Its walk or run (src/walks.js), as pokedex-clip gives its battle motions
  ipcMain.handle('pokedex-walk', async (_event, key, form, which) => {
    const look = pokedexLook(key, String(form)), rom = port.validateRom(config.rom, config.game), name = String(key);
    if (look.doll) throw new Error('The Substitute doll doesn\'t walk.');
    const entry = name.startsWith('pack:') ? pokedexPacks.get(name.slice('pack:'.length)) : null, national = entry ? entry.national || entry.base : Number(name);
    const which3ds = String(form).startsWith(pokemonPacks.FORM_LOOK) ? pokemonPacks.formNumber(path.join(usumModels(), String(national)), form) : { form: 0, female: /female/i.test(String(form)) };
    return askWalks({ clip: { pkx: look.pkx || pokedexData.pkx(rom, look.national, String(form)), which: which === 'run' ? 'run' : 'walk', national, ...which3ds }, motions: await walkMotionsOf(national) });
  });
  // The Jukebox's Purification Chamber dances Ludicolo round the edge and Miror B. in the middle, read straight from the disc's own files (the Pokédex's
  // way would read the whole species list first, which takes a fifth of a second, to find the one file). Miror B. is in XD's disc only (null in Colosseum's).
  const dancerPkxs = new Map();
  const dancerPkx = file => {
    const rom = port.validateRom(config.rom, config.game), key = `${rom}|${file}`;
    if (dancerPkxs.has(key)) return dancerPkxs.get(key);
    const disc = new Disc(rom);
    try {
      if (!disc.files.has(file)) return null;
      const raw = Buffer.from(fsysFile.entries(disc.file(file))[0].data()), pkx = xdDiscModule.isXd(disc) ? xdPkx(raw) : raw;
      dancerPkxs.set(key, pkx);
      if (dancerPkxs.size > 4) dancerPkxs.delete(dancerPkxs.keys().next().value);
      return pkx;
    } finally { disc.close(); }
  };
  // Ludicolo is in both games under one name; Miror B. is a trainer model in each, under another (XD's mirrabo, and Colosseum's boss555, the first of its Cipher bosses)
  ipcMain.handle('jukebox-game', () => config.game);
  const dancerFiles = { ludicolo: () => 'pkx_runpappa.fsys', miror: () => (config.game === 'xd' ? 'pkx_mirrabo_0101.fsys' : 'pkx_boss555_a1.fsys') };
  for (const [name, what] of [['ludicolo', 'Ludicolo'], ['miror', 'Miror B.']]) {
    ipcMain.handle(`jukebox-${name}-model`, () => {
      requireFeature('jukebox', 'The Jukebox');
      const pkx = dancerPkx(dancerFiles[name]());
      return pkx ? withHdTextures(hsdModel.parseModel(pkx)) : null;
    });
    ipcMain.handle(`jukebox-${name}-clip`, (_event, index) => {
      requireFeature('jukebox', 'The Jukebox');
      const pkx = dancerPkx(dancerFiles[name]());
      if (!pkx) throw new Error(`${what} isn't on this disc.`);
      return hsdModel.parseClip(pkx, Number(index));
    });
  }
  ipcMain.handle('pokedex-make-pack', (_event, national) => makePokemonPack(Number(national)));
  ipcMain.handle('open-pokemon-packs', () => {
    fs.mkdirSync(pokemonPacksDirectory(), { recursive: true });
    return shell.openPath(pokemonPacksDirectory());
  });
  ipcMain.handle('check-tools', async () => { await checkTools(true); return state(); });
  ipcMain.handle('copy-mac-command', (_event, index) => {
    if (process.platform !== 'darwin') throw new Error('This help is for macOS.');
    const commands = toolsStatus().commands.split('\n').filter(Boolean);
    if (!Number.isInteger(index) || !commands[index]) throw new Error('Check your Mac tools again.');
    clipboard.writeText(commands[index]);
  });
  // The button prompt strips the renderer drew (src/prompts.js), one PNG per style.
  ipcMain.handle('save-prompts', (_event, images) => {
    const dir = promptDirectory();
    fs.mkdirSync(dir, { recursive: true });
    for (const style of prompts.DRAWN) {
      const match = /^data:image\/png;base64,([A-Za-z0-9+/=]+)$/.exec(images?.[style] || '');
      if (match) fs.writeFileSync(path.join(dir, `${style}.png`), Buffer.from(match[1], 'base64'));
    }
  });
  ipcMain.handle('save-settings', async (_event, input) => {
    if (operation || active) throw new Error('Finish the current task before changing settings.');
    const settings = port.normalizeSettings(input);
    const channelChanged = settings.updateChannel !== config.settings.updateChannel;
    const autoOn = settings.autoUpdate && !config.settings.autoUpdate;
    const followOn = settings.pokemonFollow && !config.settings.pokemonFollow;
    config.settings = settings;
    previewUiScale = null;
    saveConfig();
    applyWindowZoom?.();
    if (followOn) ensureWalks();
    if (updater) updater.autoDownload = settings.autoUpdate;
    // Turned on with an update waiting: it downloads now, as it would have.
    if (autoOn && updater && appUpdate.state === 'available' && !channelChanged) {
      appUpdate = { ...appUpdate, state: 'downloading', message: `Downloading launcher ${appUpdate.version}…` };
      broadcast('app-update', appUpdate);
      updater.downloadUpdate().catch(() => { /* the 'error' event says why */ });
    }
    if (channelChanged) {
      applyUpdateChannel();
      log(`Launcher updates now follow ${updateChannel.channelLabel(settings.updateChannel)}.`);
      checkAppUpdate();
    }
    return state();
  });
  // The setup guide's settings, which no task depends on (port.withGuideSettings): saved even while the game is being
  // set up, so a new player chooses how to play while it builds.
  // The Substitute doll's model on the game's disc and its idle's first frame, for the page to render its pictures
  // (doll-icons.js), and the pictures it renders, kept for this game.
  ipcMain.handle('doll-model', () => {
    const rom = port.validateRom(config.rom, config.game), model = pokedexData.dollModel(rom);
    const idle = model.motions?.find(motion => motion.kind === 'idle') || model.motions?.[0];
    return { model, clip: idle ? pokedexData.dollClip(rom, idle.index) : null };
  });
  ipcMain.handle('save-doll-icons', (_event, icons) => {
    const png = value => {
      const match = /^data:image\/png;base64,([A-Za-z0-9+/=]+)$/.exec(String(value || ''));
      const data = match && Buffer.from(match[1], 'base64');
      if (!data || data.length > 1 << 20 || !data.subarray(0, 8).equals(Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]))) throw new Error('The Substitute doll\'s pictures couldn\'t be made.');
      return data;
    };
    const face = png(icons?.face), body = png(icons?.body);
    fs.mkdirSync(dollIconsFolder(), { recursive: true });
    fs.writeFileSync(path.join(dollIconsFolder(), 'face.png'), face);
    fs.writeFileSync(path.join(dollIconsFolder(), 'body.png'), body);
    return state();
  });
  ipcMain.handle('save-guide-settings', (_event, input) => {
    config.settings = port.withGuideSettings(config.settings, input);
    saveConfig();
    ensureWalks();
    return state();
  });
  ipcMain.handle('update-channels', () => updateChannels());
  ipcMain.handle('choose-rom', async () => {
    if (operation || active) throw new Error('Finish the current task before changing game files.');
    const chosen = await dialog.showOpenDialog(window, {
      title: `Choose a file from your own ${gameName()} disc`,
      properties: ['openFile'],
      filters: [{ name: 'Game disc files', extensions: ['iso', 'gcm'] }, { name: 'All files', extensions: ['*'] }]
    });
    if (chosen.canceled) return state();
    let file;
    try { file = port.validateRom(chosen.filePaths[0], config.game); }
    catch (error) {
      // The other game's disc: that game is chosen, with this disc.
      if (!error.otherGame) throw error;
      const disc = port.validateRom(chosen.filePaths[0], error.otherGame);
      config = games.switchGame(config, error.otherGame, gameFieldOptions);
      config.completedSetup ||= fs.existsSync(binaryOf(config.repo));
      log(`That's your ${gameName()} disc, so the launcher switched to ${gameName()}.`);
      file = disc;
    }
    config.rom = file;
    saveConfig();
    broadcastOnline();
    checkDisc();
    return state();
  });
  // The Battle Revolution disc and the 3DS ROM are read only when their assets are made (setupGame makes them after the
  // build, ensureModelAssets), so the setup guide can have them chosen while the game builds; not while they're made.
  const refuseWhileMaking = (label, what) => {
    if (active?.label === label) throw new Error(`Wait for the ${what} to be made, or stop it first.`);
  };
  ipcMain.handle('choose-pbr-disc', async () => {
    refuseWhileMaking('Make Battle Revolution assets', 'Battle Revolution assets');
    const chosen = await dialog.showOpenDialog(window, {
      title: 'Choose a file from your own Pokémon Battle Revolution disc',
      properties: ['openFile'],
      filters: [{ name: 'Wii disc files', extensions: ['rvz', 'iso', 'wbfs', 'ciso', 'gcz', 'wia'] }, { name: 'All files', extensions: ['*'] }]
    });
    if (chosen.canceled) return state();
    // Checked first: a wrong file is turned away with the reason, and the disc chosen before stays
    const file = chosen.filePaths[0];
    let disc;
    try { disc = pbrDisc.validate(file); }
    catch (error) {
      pbrDiscChoice = { ok: false, file, message: error.message, at: Date.now() };
      log(`Battle Revolution disc not used: ${file}: ${error.message}`);
      return state();
    }
    config.pbrDisc = disc.file;
    pbrDiscChoice = { ok: true, warning: Boolean(disc.warning), file: disc.file, message: pbrDisc.describe(disc), at: Date.now() };
    log(`Battle Revolution disc chosen: ${disc.file}: ${pbrDisc.describe(disc)}`);
    saveConfig();
    return state();
  });
  ipcMain.handle('choose-usum-rom', async () => {
    refuseWhileMaking('Make 3DS Pokémon assets', '3DS Pokémon assets');
    const chosen = await dialog.showOpenDialog(window, {
      title: 'Choose your decrypted Pokémon Ultra Sun, Ultra Moon, Sun or Moon (.3ds) ROM',
      properties: ['openFile'],
      filters: [{ name: 'Nintendo 3DS ROMs', extensions: ['3ds', 'cci'] }, { name: 'All files', extensions: ['*'] }]
    });
    if (chosen.canceled) return state();
    const file = chosen.filePaths[0];
    let rom;
    try { rom = usumRom.validate(file); }
    catch (error) {
      usumRomChoice = { ok: false, file, message: error.message, at: Date.now() };
      log(`3DS Pokémon ROM not used: ${file}: ${error.message}`);
      return state();
    }
    config.usumRom = rom.file;
    setTimeout(ensureWalks, 0);
    usumRomChoice = { ok: true, warning: Boolean(rom.warning), file: rom.file, message: usumRom.describe(rom), at: Date.now() };
    log(`3DS Pokémon ROM chosen: ${rom.file}: ${usumRom.describe(rom)}`);
    saveConfig();
    return state();
  });
  // The Game Boy Advance's files: what is chosen is checked, and kept only if the game can use it. A socket's
  // save comes first (a virtual GBA answers from it); its Game Pak and the BIOS are optional.
  const setGbaSocket = (socket, change) => {
    const sockets = { ...config.gba.sockets };
    const next = { save: '', rom: '', ...(sockets[socket] || {}), ...change };
    if (next.save) sockets[socket] = next; else delete sockets[socket];
    config.gba = gbaLink.normalize({ ...config.gba, sockets });
    saveConfig();
  };
  const useGbaSave = (socket, file) => {
    gen3Save.read(file);   // throws with the reason when it isn't a Gen 3 save
    setGbaSocket(socket, { save: file });
  };
  ipcMain.handle('choose-gba-file', async (_event, kind, socket) => {
    if (operation || active) throw new Error('Finish the current task before changing game files.');
    if (kind !== 'bios' && !gbaLink.SOCKETS.includes(String(socket))) throw new Error('No such controller socket.');
    const entry = kind === 'bios' ? null : config.gba.sockets[String(socket)];
    if (kind === 'rom' && !entry) throw new Error('Choose the save first.');
    const options = {
      bios: { title: 'Choose a dump of your Game Boy Advance\'s BIOS', filters: [{ name: 'GBA BIOS', extensions: ['bin', 'rom', 'gba'] }, { name: 'All files', extensions: ['*'] }] },
      save: { title: 'Choose your Pokémon Ruby, Sapphire, Emerald, FireRed or LeafGreen save', filters: [{ name: 'GBA saves', extensions: ['sav', 'srm'] }, { name: 'All files', extensions: ['*'] }] },
      rom: { title: 'Choose a dump of the Game Pak this save belongs to', filters: [{ name: 'GBA games', extensions: ['gba', 'agb', 'bin'] }, { name: 'All files', extensions: ['*'] }] }
    }[kind];
    if (!options) throw new Error('Unknown file.');
    const chosen = await dialog.showOpenDialog(window, { ...options, properties: ['openFile'] });
    if (chosen.canceled || !chosen.filePaths[0]) return state();
    const file = chosen.filePaths[0];
    if (kind === 'bios') {
      const check = gbaLink.checkBios(file);
      if (check.error) throw new Error(check.error);
      config.gba = gbaLink.normalize({ ...config.gba, bios: file });
      saveConfig();
    } else if (kind === 'save') {
      useGbaSave(String(socket), file);
    } else {
      const check = gbaLink.checkGamePak(file);
      if (check.error) throw new Error(check.error);
      setGbaSocket(String(socket), { rom: file });
    }
    return state();
  });
  ipcMain.handle('use-gba-save', (_event, socket, file) => {
    if (operation || active) throw new Error('Finish the current task before changing game files.');
    if (!gbaLink.SOCKETS.includes(String(socket))) throw new Error('No such controller socket.');
    useGbaSave(String(socket), String(file));
    return state();
  });
  ipcMain.handle('clear-gba-file', (_event, kind, socket) => {
    if (operation || active) throw new Error('Finish the current task before changing game files.');
    if (kind === 'bios') { config.gba = gbaLink.normalize({ ...config.gba, bios: '' }); saveConfig(); }
    else if (kind === 'rom') setGbaSocket(String(socket), { rom: '' });
    else setGbaSocket(String(socket), { save: '', rom: '' });
    return state();
  });
  // Gen 3 saves where emulators keep them (a few folders a few levels down), for Settings to offer.
  ipcMain.handle('gba-suggestions', () => gbaLink.suggestions(config.rom ? [path.dirname(config.rom)] : []));
  // WISHMAKER Jirachi into the Colosseum save itself, for players without a GBA game: made as on the disc, seeded by
  // the save's trainer ID instead of a GBA save's checksum (the same Jirachi for a save every time), and brought in as
  // the Pokémon page's Import brings a GBA Pokémon (save-import.js, then the card or the running game). One for each
  // trainer ID: the IDs given one are kept with the launcher's settings, so trading it away doesn't make another.
  ipcMain.handle('receive-jirachi-colosseum', async () => {
    const game = 'colosseum';
    if (config.game !== game) throw new Error('Choose Pokémon Colosseum first: WISHMAKER Jirachi goes into its save.');
    if (storyGame === game && !storyLive?.current()?.head.loaded) throw new Error('Colosseum is running: continue your save in it first, or close it.');
    if (storyGame !== game && heldGame()?.game === game) throw new Error(heldMessage(game));
    let card = null;
    try { card = savePokemon.readCard(saveDirectoryOf(game), game); } catch (_) { /* no save yet */ }
    if (!card) throw new Error("There's no Colosseum save yet: play and save once, then receive Jirachi.");
    const trainerId = card.trainerId >>> 0;
    if (config.jirachiTrainers.includes(trainerId)) throw new Error('This save has already been given WISHMAKER Jirachi. You can only receive one per save.');
    const gift = await bonusGift();
    if (!gift) return { message: '' };
    const jirachi = wishmaker.make(gift, wishmaker.colosseumSeed(trainerId));
    const judged = saveImport.judge(saveImport.fromGba(jirachi.data), importReceiver(game));
    if (!judged.bytes) throw new Error(judged.problems[0] || "Colosseum couldn't take Jirachi.");
    const access = onlineTradeAccess(game);
    if (!access) throw new Error("This version of Colosseum can't take a Pokémon while it runs: update it, or close it and try again.");
    const at = savePokemon.COLOSSEUM.at, bytes = judged.bytes;
    const identity = { species: bytes.readUInt16BE(at.species), rnd: bytes.readUInt32BE(at.rnd), trainer: bytes.readUInt32BE(at.trainer) };
    if (access.has(identity)) throw new Error('This save has already been given WISHMAKER Jirachi. You can only receive one per save.');
    const given = await access.tradeGive(bytes);
    if (!given.ok) throw new Error(given.code === 'full' ? 'Your party and PC boxes are full: make room for Jirachi, then try again.' : `Colosseum couldn't take Jirachi (${given.code}).`);
    config.jirachiTrainers = [...config.jirachiTrainers, trainerId];
    saveConfig();
    log(`WISHMAKER Jirachi is in the Colosseum save (trainer ${trainerId}, ${given.area === 'party' ? 'party' : `box ${given.box + 1}`}).`);
    broadcast('pokemon-changed');
    const item = jirachi.item === gift.items[0] ? 'a Ganlon Berry' : 'a Salac Berry';
    return { message: `JIRACHI is in your ${given.area === 'party' ? 'party' : `PC, box ${given.box + 1}`}, holding ${item}.` };
  });
  // WISHMAKER Jirachi from the Bonus Disc into a socket's save (src/wishmaker.js), as the disc's GBA program gives it.
  // The Bonus Disc is the player's own, chosen once; the save is backed up to the GBA backups folder first.
  ipcMain.handle('receive-jirachi', async (_event, socket) => {
    if (operation || active) throw new Error('Finish the current task before changing game files.');
    // A game left running from before the launcher closed may have this save open (its GBA link), and would write over Jirachi.
    const held = heldGame();
    if (held) throw new Error(`${shortGameName(held.game)} is still running from before (it was open when the launcher closed). Close it, then receive Jirachi.`);
    const entry = config.gba.sockets[String(socket)];
    if (!entry) throw new Error('Choose your save first.');
    const pakCode = entry.rom ? gbaLink.checkGamePak(entry.rom).code || '' : '';
    const why = wishmaker.problem(fs.readFileSync(entry.save), { pakCode });
    if (why) throw new Error(why);
    const gift = await bonusGift();
    if (!gift) return state();
    const before = fs.readFileSync(entry.save);
    const result = wishmaker.give(before, gift, { pakCode });
    const folder = gbaBackupFolder();
    fs.mkdirSync(folder, { recursive: true });
    const stamp = new Date().toISOString().replace(/[:.]/g, '-');
    const backup = path.join(folder, `${path.parse(entry.save).name} before WISHMAKER Jirachi ${stamp}${path.extname(entry.save)}`);
    fs.writeFileSync(backup, before, { flag: 'wx' });
    const temporary = `${entry.save}.jirachi`;
    try {
      fs.writeFileSync(temporary, result.buffer);
      fs.renameSync(temporary, entry.save);
    } catch (error) {
      try { fs.rmSync(temporary, { force: true }); } catch (_) { /* nothing left to tidy */ }
      throw error;
    }
    log(`WISHMAKER Jirachi given to ${entry.save} (${result.game}), backed up to ${backup}.`);
    const item = result.item === gift.items[0] ? 'a Ganlon Berry' : 'a Salac Berry';
    return { ...state(), message: `JIRACHI joined your party, holding ${item}. Your save was backed up first.` };
  });
  ipcMain.handle('open-gba-backups', () => {
    fs.mkdirSync(gbaBackupFolder(), { recursive: true });
    return shell.openPath(gbaBackupFolder());
  });
  ipcMain.handle('choose-repo', async () => {
    if (portableRoot) throw new Error('The portable launcher keeps its setup files in its own folder.');
    if (operation || active) throw new Error('Finish the current task before changing game files.');
    const chosen = await dialog.showOpenDialog(window, { title: 'Choose a folder with setup files', properties: ['openDirectory'] });
    if (chosen.canceled) return state();
    if (!port.isPort(chosen.filePaths[0], config.game)) throw new Error(`That folder does not have the setup files this launcher needs for ${gameName()}.`);
    if (otherGameFolder(chosen.filePaths[0])) throw new Error('That folder is the other game\'s. Each game needs its own setup folder.');
    config.repo = chosen.filePaths[0];
    config.installRoot = null;
    config.previousInstall = null;
    config.completedSetup = fs.existsSync(binaryOf(config.repo));
    saveConfig();
    broadcastOnline();
    return state();
  });
  ipcMain.handle('choose-location', async () => {
    if (portableRoot) throw new Error('The portable launcher keeps its setup files in its own folder.');
    if (operation || active) throw new Error('Finish the current task before changing game files.');
    const chosen = await dialog.showOpenDialog(window, { title: 'Choose where to download setup files', properties: ['openDirectory'] });
    if (chosen.canceled) return state();
    const destination = path.join(chosen.filePaths[0], activeGame().locationFolder);
    if (fs.existsSync(destination) && (!fs.statSync(destination).isDirectory() || fs.readdirSync(destination).length))
      throw new Error('That location already has a game setup folder. Choose another location.');
    if (otherGameFolder(destination)) throw new Error('That folder is the other game\'s. Each game needs its own setup folder.');
    config.repo = destination;
    config.installRoot = null;
    config.previousInstall = null;
    config.completedSetup = fs.existsSync(binaryOf(config.repo));
    saveConfig();
    broadcastOnline();
    return state();
  });
  const actions = { 'install-port': ['Download port source', installPort],
    'update-port': ['Update game', updatePort], 'install-textures': ['Install HD textures', () => installTextures()],
    'install-model-textures': ['Install HD textures', installModelTextures], 'build': ['Build game', () => build(true)],
    'make-pbr-models': ['Make Battle Revolution assets', makePbrModels],
    'make-usum-models': ['Make 3DS Pokémon assets', makeUsumModels],
    'setup-game': ['Build game', setupGame], 'prepare-game': ['Prepare game', prepareGame], 'play': [playLabel, playInstalled],
    'launch-game': ['Prepare game', () => launchGame()], 'update-and-play': ['Prepare game', () => launchGame(true)],
    'play-previous': [playLabel, () => {
      if (!config.previousInstall) throw new Error('There is no previous version available.');
      return play(config.previousInstall);
    }] };
  for (const [channel, [label, callback]] of Object.entries(actions))
    ipcMain.handle(channel, () => exclusive(typeof label === 'function' ? label() : label, callback, ['play', 'launch-game', 'update-and-play', 'play-previous'].includes(channel)));
  ipcMain.handle('set-game-source', (_event, input) => exclusive('Choose game source', () => chooseGameSource(input)));
  ipcMain.handle('clean-preview', () => exclusive('Preview cleanup', () => clean(true)));
  ipcMain.handle('backup-saves', () => exclusive('Back up saves', () => makeSaveBackup('manual')));
  ipcMain.handle('gc-adapter-status', () => gcAdapterStatus());
  ipcMain.handle('gc-adapter-allow', () => allowGcAdapter());
  ipcMain.handle('gc-adapter-copy-command', () => clipboard.writeText(gcAdapter.terminalCommand()));
  ipcMain.handle('gc-adapter-open-zadig', () => shell.openExternal(gcAdapter.ZADIG_URL));
  ipcMain.handle('import-dolphin-save', (_event, files) => exclusive('Import Dolphin save', async () => {
    requireFeature('gciSaves', 'Dolphin saves');
    if (files == null) {
      const chosen = await dialog.showOpenDialog(window, { title: 'Import Dolphin save',
        properties: ['openFile', 'multiSelections'], filters: [{ name: 'Dolphin save', extensions: ['gci'] }] });
      if (chosen.canceled || !chosen.filePaths.length) return { cancelled: true };
      files = chosen.filePaths;
    }
    if (!Array.isArray(files) || !files.length) throw new Error('Choose a Dolphin .gci save file.');
    const { file, converted, skipped } = gciSave.readGciFilesFor(files, config.game);
    const directory = currentSaveDirectory();
    const existing = fs.existsSync(path.join(directory, `${converted.name}.dat`));
    const party = converted.party.length ? `\nParty: ${converted.party.join(', ')}` : '';
    const skippedNote = skipped.length ? `\n\nSkipping ${skipped.map(save => `${save.file} (${save.reason})`).join(', ')}.` : '';
    const warning = converted.damaged ? `\n\nThe newest ${converted.damaged === 1 ? 'copy' : `${converted.damaged} copies`} of this save could not be read, so the game will load the one before. Your most recent progress may be missing.` : '';
    const answer = await dialog.showMessageBox(window, {
      type: existing || warning ? 'warning' : 'question',
      buttons: ['Cancel', 'Import save'], defaultId: 0, cancelId: 0,
      message: existing ? `Replace your ${converted.title} save with this Dolphin save?` : `Import this ${converted.title} save from Dolphin?`,
      detail: `${path.basename(file)}${converted.trainer ? `\nTrainer: ${converted.trainer}` : ''}${party}${skippedNote}\n\nDestination: ${directory}\n\nYour current memory card will be backed up first. The original .gci file is kept.${warning}`
    });
    if (answer.response !== 1) return { cancelled: true };
    const result = gciSave.importGci(converted, directory);
    log(`Imported Dolphin ${converted.title} save into ${directory}.${result.previous ? ` Previous saves: ${result.previous}` : ''}`);
    return { ...result, trainer: converted.trainer, party: converted.party, file: path.basename(file), skipped };
  }));
  ipcMain.handle('export-gci-save', () => exclusive('Export save', async () => {
    requireFeature('gciSaves', 'Dolphin saves');
    const save = gciSave.readCardSaveFor(currentSaveDirectory(), config.game);
    const chosen = await dialog.showSaveDialog(window, { title: 'Export save',
      defaultPath: path.join(app.getPath('downloads'), gciSave.exportName(config.game)),
      filters: [{ name: 'Dolphin save', extensions: ['gci'] }] });
    if (chosen.canceled || !chosen.filePath) return { cancelled: true };
    const file = gciSave.writeGci(save.gci, chosen.filePath);
    log(`Exported ${save.title} save to ${file}.`);
    return { file: path.basename(file), trainer: save.trainer, damaged: save.damaged, extraBoxPokemon: save.extraBoxPokemon, retailBoxes: save.retailBoxes, randomized: Boolean(saveRun(currentSaveDirectory(), config.game).run) };
  }));
  // The Saves tab's list of saves: play on one from the next start, start a new one with the next New Game, or delete one
  // (backed up first). The game's own title chooses too, while it runs: so none of this then.
  ipcMain.handle('save-slot', async (_event, action, slot) => {
    if (operation || active) throw new Error('Close the game first: it chooses its saves itself while it runs.');
    if (!playsSaveSlots()) throw new Error('Update the game from the Play page to keep more than one save.');
    const game = config.game, title = activeGame().name;
    if (action === 'new') {
      const made = saves.newSlot(process.env, process.platform, game);
      log(`The next New Game in ${title} starts a new save (save ${made}). Your other saves stay as they are.`);
      return { slot: made };
    }
    const item = saves.listSlots(process.env, process.platform, game).find(each => each.slot === slot);
    if (!item) throw new Error('That save is no longer there.');
    if (action === 'use') {
      saves.useSlot(slot, process.env, process.platform, game);
      log(`${title} plays save ${slot} from now on.`);
      return { slot };
    }
    if (action === 'delete') {
      const summary = slotSummary(item, game);
      const answer = await dialog.showMessageBox(window, {
        type: 'warning', buttons: ['Cancel', 'Delete save'], defaultId: 0, cancelId: 0,
        message: `Delete save ${slot}${summary?.trainer ? ` (${summary.trainer})` : ''}?`,
        detail: 'It is backed up first: Restore a backup brings it back, after choosing this save again.' });
      if (answer.response !== 1) return { cancelled: true };
      const result = saves.deleteSlot(slot, process.env, process.platform, game);
      log(`Deleted ${title} save ${slot}.${result.backup ? ` Backed up to ${result.backup}.` : ''}`);
      return result;
    }
    throw new Error('Unknown save action.');
  });
  ipcMain.handle('restore-saves', async (_event, id) => {
    if (operation || active) throw new Error('Stop the running game or task before restoring saves.');
    if (!saves.listBackups().some(item => item.id === id && item.source === currentSaveDirectory()))
      throw new Error('Choose a backup for this memory card.');
    const answer = await dialog.showMessageBox(window, {
      type: 'warning', buttons: ['Cancel', 'Restore memory card'], defaultId: 0, cancelId: 0,
      message: 'Restore this backup?',
      detail: "We'll back up your current saves first, then replace matching files."
    });
    if (answer.response !== 1) return { cancelled: true };
    const result = saves.restoreBackup(id, currentSaveDirectory());
    log(`Restored ${result.restored} memory card file(s) from ${id}.`);
    return result;
  });
  ipcMain.handle('show-path-folder', () => { const problem = blockedPath || pathProblem(); if (problem) shell.showItemInFolder(problem.folder); });
  ipcMain.handle('open-backups', () => {
    fs.mkdirSync(saves.backupRoot(), { recursive: true, mode: 0o700 });
    return shell.openPath(saves.backupRoot());
  });
  ipcMain.handle('open-languages', () => {
    // (the chosen game's own folder)
    fs.mkdirSync(languageFolder(), { recursive: true });
    return shell.openPath(languageFolder());
  });
  ipcMain.handle('open-custom-textures', () => {
    fs.mkdirSync(customTextureDirectory(), { recursive: true });
    return shell.openPath(customTextureDirectory());
  });
  ipcMain.handle('clean', () => exclusive('Clean build output', async () => {
    const answer = await dialog.showMessageBox(window, {
      type: 'warning', buttons: ['Cancel', 'Free up space'], defaultId: 0, cancelId: 0,
      message: 'Remove files the launcher can make again?', detail: 'The next play may take longer. Your disc file and saved games will be kept.'
    });
    return answer.response === 1 ? clean(false) : { cancelled: true };
  }));
  ipcMain.handle('remove-build-tools', () => exclusive('Remove build tools', async () => {
    const answer = await dialog.showMessageBox(window, {
      type: 'warning', buttons: ['Cancel', 'Remove build tools'], defaultId: 0, cancelId: 0,
      message: 'Remove the build tools?',
      detail: `They take a few GB in ${buildToolsFolder()} and are only needed to build the game, which plays without them. ` +
        'The launcher downloads them again when it next needs them: to update or rebuild the game, or to set up HD visuals. ' +
        'Your game, disc file and saved games are kept.'
    });
    return answer.response === 1 ? removeBuildTools() : { cancelled: true };
  }));
  ipcMain.handle('stop', () => stopActive());
  ipcMain.handle('changelog', () => changelogState());
  ipcMain.handle('changelog-seen', () => markChangelogSeen());
  ipcMain.handle('setting-seen', (_event, id) => {
    if (!SETTING_NOTICES.includes(id) || config.settingsSeen.includes(id)) return;
    config.settingsSeen.push(id);
    saveConfig();
  });
  ipcMain.handle('open-changelog-page', () => shell.openExternal(changelog.PAGE_URL));
  // Only this fixed invite opens: the page never chooses a URL.
  ipcMain.handle('open-discord', () => shell.openExternal(DISCORD_INVITE));
  ipcMain.handle('change-app-menu', (_event, game, action) => {
    if (game !== config.game) throw new Error('Choose the game again before changing its shortcut.');
    appMenu.change(appMenuShortcut(), action);
  });
  ipcMain.handle('steam-status', () => steamStatus());
  ipcMain.handle('steam-offered', (_event, prompt) => markSteamOffered(prompt));
  ipcMain.handle('setup-guide-seen', () => markSetupGuideSeen());
  ipcMain.handle('add-to-steam', (_event, options) => exclusive('Add to Steam', () => addToSteam(options)));
  ipcMain.handle('copy-crash-report', () => {
    const report = crashReports.list(crashReports.directory())[0];
    if (!report) throw new Error('There are no crash reports.');
    clipboard.writeText(crashReports.read(report.file));
  });
  ipcMain.handle('report-offer-manual', () => manualReportOffer());
  ipcMain.handle('send-report', (_event, input) => sendReport(input));
  ipcMain.handle('use-opengl', (_event, id) => useOpengl(id));
  ipcMain.handle('close-old-game', (_event, id) => closeOldGame(id));
  ipcMain.handle('disc-notice-seen', (_event, key) => discNoticeSeen(key));
  ipcMain.handle('dismiss-report', (_event, input) => dismissReport(input));
  ipcMain.handle('open-crash-reports', () => {
    fs.mkdirSync(crashReports.directory(), { recursive: true });
    return shell.openPath(crashReports.directory());
  });
}

function windowState(target) {
  return { fullscreen: target?.isFullScreen() || false, maximized: target?.isMaximized() || false,
    minimized: target?.isMinimized() || false };
}

const WINDOW_SIZE = { width: 1080, height: 760, minWidth: 900, minHeight: 600 };

function createWindow() {
  // Only Windows display scaling is capped: a Mac's Retina 2x is its normal size.
  const windowsScaling = process.platform === 'win32';
  const zoom = windowsScaling ? displayScale.displayZoom(screen.getPrimaryDisplay()) : 1;
  window = new BrowserWindow({
    ...displayScale.scaledSize(WINDOW_SIZE, zoom),
    frame: false, backgroundColor: '#1a1420', title: 'Orre Launcher',
    icon: LAUNCHER_ICON,
    webPreferences: { preload: path.join(__dirname, 'preload.js'), contextIsolation: true, nodeIntegration: false, sandbox: true }
  });
  const userZoom = () => ((previewUiScale ?? config?.settings?.uiScale ?? 100) / 100);
  if (windowsScaling) applyWindowZoom = displayScale.followDisplayScale(window, screen, WINDOW_SIZE, zoom, userZoom);
  else {
    applyWindowZoom = () => { if (window && !window.isDestroyed()) window.webContents.setZoomFactor(userZoom()); };
    window.webContents.on('did-navigate', applyWindowZoom);
    window.webContents.on('did-finish-load', applyWindowZoom);
  }
  window.setMenuBarVisibility(false);
  window.on('closed', closeJukeboxWindow);
  if (config?.launcherWindow === 'fullscreen') window.setFullScreen(true);
  else if (config?.launcherWindow === 'maximized') window.maximize();
  // The event says which way full screen went: on Linux, isFullScreen() can lag the window manager.
  const sendWindowState = event => {
    broadcast('window-state', windowState(window));
    // A minimized window keeps the mode it had, so it doesn't open minimized next time.
    if (window.isDestroyed() || window.isMinimized()) return;
    const mode = event === 'enter-full-screen' ? 'fullscreen'
      : event === 'leave-full-screen' ? (window.isMaximized() ? 'maximized' : 'normal') : windowMode.modeOf(window);
    if (!config || mode === config.launcherWindow) return;
    config.launcherWindow = mode;
    try { saveConfig(); } catch (error) { log(`Could not save preferences: ${error.message}`); }
  };
  for (const event of ['enter-full-screen', 'leave-full-screen', 'maximize', 'unmaximize', 'restore']) window.on(event, () => sendWindowState(event));
  window.loadFile(path.join(__dirname, 'index.html'));
  window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  window.webContents.on('console-message', details => {
    if (details.level === 'error' || details.level === 'warning')
      log(`Renderer ${details.level}: ${details.message} (${details.sourceId}:${details.lineNumber})`);
  });
}

if (ownsInstance) app.whenReady().then(async () => {
  if (process.env.APPIMAGE && startedFromSteam()) steam.endOnSigterm();
  loadConfig();
  registerHandlers();
  protocol.handle(TEXTURE_SCHEME, hdSpriteResponse);
  chooseStartGame();
  if (playOnStart && await playDirectly()) return app.quit();
  createWindow();
  preloadPokemon();
  // Only with the window: a launcher update installs on quit, which `--play` does as the game closes.
  setupAppUpdater();
  setupTelemetry();
  startShadowtrade();
  openAdoptLink();
  removeOldVersionsInBackground();
  checkDisc();
  // (after the window has come up)
  setTimeout(ensureWalks, 8000);
  // The bundled manifest is the update check. Source downloads and builds
  // start with Update & play, so opening the launcher never changes a game.
});

app.on('window-all-closed', () => { if (process.platform !== 'darwin') app.quit(); });
app.on('activate', () => { if (BrowserWindow.getAllWindows().length === 0) createWindow(); });

let quitting = false;
app.on('before-quit', () => {
  quitting = true;
  for (const child of walkReaders) { try { child.kill(); } catch (_) { /* done already */ } }
  for (const worker of activeWalkWorkers) { try { worker.terminate(); } catch (_) { /* done already */ } }
  activeWalkWorkers.clear();
  if (walkWorker) { try { walkWorker.terminate(); } catch (_) { /* done already */ } walkWorker = null; }
  flushPartialOutput();
  jukeboxStopWorker();
  // Stop an in-flight compiler before another launcher process can recover it.
  if (!active?.child || isPlayLabel(active.label)) return;
  if (process.platform === 'win32') spawn('taskkill', ['/PID', String(active.child.pid), '/T', '/F'], { windowsHide: true });
  else { try { process.kill(-active.child.pid, 'SIGTERM'); } catch (_) { /* already exited */ } }
});
