'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const port = require('../src/port');
const games = require('../src/games');

function state() {
  return {
    config: { repo: '/installed/port', settings: port.normalizeSettings({ autoUpdate: true }), completedSetup: true },
    setupGuideDue: false,
    platform: port.platformInfo(), tools: { ready: true, appleReady: true },
    repoReady: true, romReady: true, binaryReady: true, hdVisualsReady: true, texturePack: { size: 2e9, unpacked: 2e9 },
    game: { needsUpdate: true, installedVersion: 'older', availableVersion: 'newer', launcherVersion: '0.1.39' },
    appUpdate: { message: '' }, backups: [], logs: [], active: null, crashReports: { folder: '/state/crashes', count: 0, newest: null }
  };
}

// The system a state's platformInfo describes, so saving settings in a test does not depend on the computer.
function host(platform) { return { linux: 'linux', macos: 'darwin', windows: 'win32' }[platform.id]; }

async function renderer(data = state(), copyError = null, notes = { releases: [], unseen: [], current: '0.1.39' }, extra = {}) {
  const changelogSeen = [], calls = [], elements = new Map(), listeners = {}, gamepad = {}, featured = [];
  let logCallback, resetCallback, activityCallback, settingsCallback, appUpdateCallback, reportOfferCallback, openglOfferCallback, closeGameOfferCallback, discNoticeCallback;
  const text = node => typeof node === 'string' ? node : node.textContent + node.children.map(text).join(' ');
  function element(classes = '') {
    const names = new Set(classes.split(' ')), listeners = new Map();
    return { hidden: false, disabled: false, textContent: '', value: '', style: { setProperty() {} }, open: false,
      classList: { contains: name => names.has(name), add: name => names.add(name), remove: name => names.delete(name), toggle(name, enabled) {
        if (enabled) names.add(name); else names.delete(name);
      } },
      addEventListener: (event, callback) => { if (!listeners.has(event)) listeners.set(event, []); listeners.get(event).push(callback); },
      click() { if (!this.disabled) for (const callback of listeners.get('click') || []) callback(); },
      dispatch(event, value) { for (const callback of listeners.get(event) || []) callback(value); },
      setAttribute(name, value) { this[name] = value; }, removeAttribute(name) { delete this[name]; },
      replaceChildren(...children) { this.textContent = children.map(text).join(''); this.replaced = children; },
      append(...children) { this.children.push(...children); }, focus() {}, querySelector: () => null,
      children: [], appendChild(child) { this.children.push(child); return child; },
      close() { this.open = false; }, showModal() { this.open = true; },
      dataset: {}, getBoundingClientRect: () => ({ left: 0, top: 0 }), querySelectorAll: () => [],
      showPopover() { this.dispatch('beforetoggle', { newState: 'open' }); this.open = true; this.dispatch('toggle', { newState: 'open' }); },
      hidePopover() { this.open = false; this.dispatch('toggle', { newState: 'closed' }); } };
  }
  const html = fs.readFileSync(path.resolve(__dirname, '../src/index.html'), 'utf8');
  for (const match of html.matchAll(/<[^>]*\bid="([^"]+)"[^>]*>/g)) {
    const node = element(match[0].match(/class="([^"]+)"/)?.[1]);
    node.hidden = /\bhidden\b/.test(match[0]);
    node.id = match[1];
    // an element holding only text starts with it, as the page does
    const inner = html.slice(match.index + match[0].length).match(/^([^<]*)<\//)?.[1];
    if (inner?.trim()) node.textContent = inner;
    const feature = match[0].match(/data-feature="([^"]+)"/)?.[1];
    if (feature) { node.dataset = { feature }; featured.push(node); }
    elements.set(match[1], node);
  }
  const colo = {
    state: async () => data, windowState: async () => ({}), zoomFactor: () => 1,
    toggleMaximize: async () => { calls.push('toggleMaximize'); return { maximized: calls.filter(call => call === 'toggleMaximize').length % 2 === 1 }; },
    toggleFullScreen: async () => { calls.push('toggleFullScreen'); return { fullscreen: true }; },
    onLog(callback) { logCallback = callback; }, onActivity(callback) { activityCallback = callback; }, onSettingsChanged(callback) { settingsCallback = callback; }, onAppUpdate(callback) { appUpdateCallback = callback; }, onWindowState() {},
    onLogReset(callback) { resetCallback = callback; },
    onReportOffer(callback) { reportOfferCallback = callback; },
    onOpenglOffer(callback) { openglOfferCallback = callback; },
    onCloseGameOffer(callback) { closeGameOfferCallback = callback; },
    onDiscNotice(callback) { discNoticeCallback = callback; },
    discNoticeSeen: async key => { calls.push(['discNoticeSeen', key]); data.discNotice = null; return true; },
    closeOldGame: async id => { calls.push(['closeOldGame', id]); data.closeGameOffer = null; return data; },
    useOpengl: async id => { calls.push(['useOpengl', id]); data.openglOffer = null;
      data.config = { ...data.config, settings: { ...data.config.settings, renderer: 'opengl' } }; return data; },
    sendReport: async input => { calls.push(['sendReport', input]); return { id: input.id }; },
    dismissReport: async input => { calls.push(['dismissReport', input]); return true; },
    manualReportOffer: async () => ({ id: 'manual01', kind: 'manual', label: '', message: '', logSize: 2048 }),
    saveActivityLog: async () => { calls.push('saveActivityLog'); },
    copyActivityLog: async () => { calls.push('copyActivityLog'); if (copyError) throw copyError; },
    saveSettings: async value => { calls.push(['saveSettings', value]); return { ...data, config: { ...data.config, settings: port.normalizeSettings(value, host(data.platform)) } }; },
    markSettingSeen: async id => { calls.push(['markSettingSeen', id]); },
    changelog: async () => notes, markChangelogSeen: async () => { changelogSeen.push(true); },
    openDiscord: async () => { calls.push('openDiscord'); },
    play: async () => { calls.push('play'); }, launchGame: async () => { calls.push('launchGame'); },
    setupGame: async () => { calls.push('setupGame'); }, setupGuideSeen: async () => { calls.push('setupGuideSeen'); },
    saveGuideSettings: async value => { calls.push(['saveGuideSettings', value]); return { ...data, config: { ...data.config, settings: port.withGuideSettings(data.config.settings, value, host(data.platform)) } }; },
    removeBuildTools: async () => { calls.push('removeBuildTools'); },
    updateAndPlay: async () => { calls.push('updateAndPlay'); },
    checkAppUpdate: async () => { calls.push('checkAppUpdate'); return data.appUpdate; },
    downloadAppUpdate: async () => { calls.push('downloadAppUpdate'); return { ...data.appUpdate, state: 'downloading', percent: 0 }; },
    installAppUpdate: async () => { calls.push('installAppUpdate'); },
    openReleasesPage: async () => { calls.push('openReleasesPage'); },
    updateChannels: async () => [{ id: 'stable', label: 'Stable' }, { id: 'beta', label: 'Beta' }],
    setGameSource: async value => { calls.push(['setGameSource', value]); return data; },
    onAppMenuPlay(callback) { listeners.appMenuPlay = callback; },
    changeAppMenu: async (id, action) => {
      calls.push(['changeAppMenu', id, action]);
      data.appMenuAction = action === 'remove' ? 'add' : 'remove';
    },
    selectGame: async id => { calls.push(['selectGame', id]); data.currentGame = games.summary(id); return data; },
    prepareGame: async () => {
      calls.push('prepareGame'); Object.assign(data, { binaryReady: true, hdVisualsReady: true }); data.game = { ...data.game, needsUpdate: false, installedVersion: data.game.availableVersion };
    },
    updatePort: async () => {
      calls.push('updatePort'); data.game = { ...data.game, needsUpdate: false, installedVersion: data.game.availableVersion };
    },
  };
  const context = vm.createContext({ console, setInterval() {}, clearInterval() {}, requestAnimationFrame: callback => setImmediate(callback),
    cancelAnimationFrame() {}, navigator: { getGamepads: () => [] }, ColoBindings: require('../src/bindings'), ColoPresets: require('../src/presets'),
    window: { colo, ColoPlayStage: require('../src/play-stage'), coloActivityLog: require('../src/activity-log'), coloMechanics: require('../src/mechanics'), coloChangelogText: require('../src/changelog-text'), coloUpdateStatus: require('../src/update-status'), coloGamepadNav: { start: options => Object.assign(gamepad, options) },
      addEventListener(event, callback) { (listeners.window ||= {})[event] = [...(listeners.window[event] || []), callback]; }, removeEventListener() {}, ...extra }, document: {
    getElementById(id) { assert.ok(elements.has(id), `Missing HTML element ${id}`); return elements.get(id); },
    querySelectorAll(selector) {
      const modals = ['mac-tools-help', 'path-too-long', 'pbr-offer', 'usum-offer'].map(id => elements.get(id));
      return selector === '.launcher-modal' ? modals : selector === '.launcher-modal[open]' ? modals.filter(modal => modal.open)
        : selector === '[data-feature]' ? featured : [];
    }, createElement: () => element()
  } });
  vm.runInContext(fs.readFileSync(path.resolve(__dirname, '../src/renderer.js'), 'utf8'), context);
  await new Promise(setImmediate);
  return { elements, window: context.window, calls, listeners, changelogSeen, gamepad,
    async emitLog(entry) { logCallback(entry); await new Promise(setImmediate); },
    async resetLog(sequence) { resetCallback(sequence); await new Promise(setImmediate); },
    async emitActivity(active) { activityCallback(active); await new Promise(setImmediate); },
    async emitAppUpdate(value) { appUpdateCallback(value); await new Promise(setImmediate); },
    async emitReportOffer(offer) { reportOfferCallback(offer); await new Promise(setImmediate); },
    async emitOpenglOffer(offer) { openglOfferCallback(offer); await new Promise(setImmediate); },
    async emitCloseGameOffer(offer) { closeGameOfferCallback(offer); await new Promise(setImmediate); },
    async emitDiscNotice(notice) { discNoticeCallback(notice); await new Promise(setImmediate); },
    async emitSettingsChanged() { settingsCallback(); await new Promise(setImmediate); await new Promise(setImmediate); },
    async refresh() { vm.runInContext('refresh(current)', context); },
    run: code => vm.runInContext(code, context),
    async click(id) { elements.get(id).click(); await new Promise(setImmediate); } };
}

test('Santa hats appear only on the two local Christmas dates and retain an opt-out', async () => {
  for (const game of ['colosseum', 'xd']) {
    const ui = await renderer({ ...state(), currentGame: games.summary(game) });
    const row = ui.elements.get('santaHats-field');
    const input = ui.elements.get('santaHats');
    assert.equal(row.classList.contains('feature-off'), false);
    const at = date => ui.run(`renderSantaHats(new Date(${date}))`);
    at('2026, 11, 23, 23, 59, 59');
    assert.equal(row.hidden, true);
    at('2026, 11, 24, 0, 0, 0');
    assert.equal(row.hidden, false);
    assert.equal(input.checked, true);
    input.checked = false;
    input.dispatch('change');
    await new Promise(setImmediate);
    assert.equal(ui.calls.find(call => call[0] === 'saveSettings')[1].santaHats, false);
    at('2026, 11, 25, 23, 59, 59');
    assert.equal(row.hidden, false);
    assert.equal(input.checked, false);
    at('2026, 11, 26, 0, 0, 0');
    assert.equal(row.hidden, true);
    assert.equal(ui.run('settingsValue().santaHats'), false);
    at('2027, 6, 25');
    assert.equal(row.hidden, true);
    at('2027, 11, 24');
    assert.equal(row.hidden, false);
    assert.equal(input.checked, false);
  }
});

const offered = ui => ['menu-update-play', 'menu-update-only', 'menu-play-now'].filter(id => !ui.elements.get(id).hidden);

// A new player at the last setup step: files downloaded, disc chosen, nothing built yet.
function newPlayer() {
  const data = state();
  Object.assign(data, { binaryReady: false, hdVisualsReady: true, game: { ...data.game, needsUpdate: false } });
  data.config = { ...data.config, completedSetup: false };
  data.setupGuideDue = true;
  return data;
}
const saved = ui => ui.calls.filter(call => Array.isArray(call) && call[0] === 'saveGuideSettings').map(call => call[1]);

test("a new player's Begin setup builds the game with the setup guide over it, whose choices save while it builds", async () => {
  const data = newPlayer();
  // later generations left out of the randomizer's mix: adding them in the guide puts them in
  data.config.settings = port.normalizeSettings({ autoUpdate: true, randomizerGen4: false, randomizerGen5: false, randomizerGen6: false });
  const ui = await renderer(data);
  assert.equal(ui.elements.get('play').textContent, 'Begin setup');
  await ui.click('play');
  assert.equal(ui.elements.get('setup-guide').open, true);
  // the game builds behind it
  assert.deepEqual(ui.calls, ['setupGame']);
  assert.equal(ui.elements.get('guide-title').textContent, 'Pokémon from later generations');
  assert.equal(ui.elements.get('guide-eyebrow').textContent, 'CHOOSE HOW YOU PLAY · 1 OF 5');
  assert.equal(ui.elements.get('guide-back').hidden, true);
  // the switches start as Settings has them
  assert.equal(ui.elements.get('guide-expAll').checked, false);
  assert.equal(ui.elements.get('guide-chooseHero').checked, true);
  assert.equal(ui.elements.get('guide-rules-3').checked, true);
  assert.equal(ui.elements.get('guide-randomizer').checked, false);
  ui.elements.get('guide-generation4Pokemon').checked = true;
  ui.elements.get('guide-generation4Pokemon').dispatch('change');
  ui.elements.get('guide-generation6Pokemon').checked = true;
  ui.elements.get('guide-generation6Pokemon').dispatch('change');
  ui.run('renderGuide()');
  // the story gives none of them: the randomizer comes on with them, and says why
  assert.equal(ui.elements.get('guide-randomizer').checked, true);
  assert.equal(ui.elements.get('guide-story-note').hidden, false);
  assert.match(ui.elements.get('guide-story-note').textContent, /the randomizer is what puts Generation 4, 5 and 6 Pokémon in it/);
  // Gen 5-6's own moves need X and Y rules: said until they're chosen
  assert.equal(ui.elements.get('guide-rules-note').hidden, false);
  ui.elements.get('guide-rules-3').checked = false;
  ui.elements.get('guide-rules-6').checked = true;
  ui.run('renderGuide()');
  assert.equal(ui.elements.get('guide-rules-note').hidden, true);
  // they're dolls until they have models: chosen on the next page
  assert.equal(ui.elements.get('guide-doll-note').hidden, false);
  await ui.click('guide-next');
  assert.equal(ui.elements.get('guide-title').textContent, 'Choose your Pokémon models');
  await ui.click('guide-next');
  assert.equal(ui.elements.get('guide-title').textContent, 'Randomize your adventure');
  assert.match(ui.elements.get('guide-randomizer-gens').textContent, /how you'll meet and catch them/);
  // turned off, it warns, and its parts wait for it
  ui.elements.get('guide-randomizer').checked = false;
  ui.run('renderGuide()');
  assert.equal(ui.elements.get('guide-randomizerShadow').disabled, true);
  assert.equal(ui.elements.get('guide-randomizer-gens').classList.contains('warn'), true);
  assert.match(ui.elements.get('guide-randomizer-gens').textContent, /mostly see your Generation 4, 5 and 6 Pokémon in the Pokédex/);
  ui.elements.get('guide-randomizer').checked = true;
  ui.run('renderGuide()');
  assert.equal(ui.elements.get('guide-randomizerShadow').disabled, false);
  assert.equal(ui.elements.get('guide-randomizer-gens').classList.contains('warn'), false);
  await ui.click('guide-next');
  assert.equal(ui.elements.get('guide-title').textContent, 'Handy extras');
  ui.elements.get('guide-expAll').checked = true;
  ui.elements.get('guide-healAfterBattle').checked = true;
  await ui.click('guide-next');
  assert.equal(ui.elements.get('guide-title').textContent, "You're all set");
  assert.equal(ui.elements.get('guide-next').textContent, 'Done');
  assert.equal(ui.elements.get('guide-skip').hidden, true);
  const summary = ui.elements.get('guide-summary').textContent;
  for (const item of ['Generation 4, 5 and 6 Pokémon', 'X and Y battle rules', 'Randomizer: Shadow Pokémon, Starters', 'Exp All', 'Heal after each battle'])
    assert.ok(summary.includes(item), `${item} in ${summary}`);
  assert.equal(saved(ui).length, 0);
  await ui.click('guide-next');
  assert.equal(ui.elements.get('setup-guide').open, false);
  const [settings] = saved(ui);
  assert.equal(settings.generation4Pokemon, true);
  assert.equal(settings.generation6Pokemon, true);
  assert.equal(settings.battleRules, 6);
  assert.equal(settings.randomizer, true);
  // the generations added are in the randomizer's mix
  assert.equal(settings.randomizerGen4, true);
  assert.equal(settings.randomizerGen5, true);
  assert.equal(settings.randomizerGen6, true);
  assert.equal(settings.expAll, true);
  assert.equal(settings.healAfterBattle, true);
  assert.equal(settings.infiniteTms, false);
  assert.deepEqual(ui.calls.filter(call => typeof call === 'string'), ['setupGame', 'setupGuideSeen']);
});

test('the setup guide chooses each range\'s Pokémon models, and the disc or ROM they need, even while the game builds', async () => {
  const data = newPlayer();
  data.config.settings = port.normalizeSettings({ autoUpdate: true, randomizerGen7: false });
  data.pbr = { supported: true, ownModels: true, wanted: 0, made: 0, disc: null, discFound: false };
  data.usum = { supported: true, wanted: 0, made: 0, rom: null, romFound: false };
  const ui = await renderer(data);
  ui.window.colo.chooseUsumRom = async () => {
    ui.calls.push('chooseUsumRom');
    data.usum = { ...data.usum, rom: '/games/UltraMoon.3ds', romFound: true, choice: { ok: true, file: '/games/UltraMoon.3ds', message: 'Pokémon Ultra Moon.', at: 1 } };
    return data;
  };
  ui.window.colo.makeUsumModels = async () => { ui.calls.push('makeUsumModels'); return data; };
  ui.window.colo.makePbrModels = async () => { ui.calls.push('makePbrModels'); return data; };
  await ui.click('play');
  // Generation 7 and Generation 4, under Sun and Moon's rules
  ui.elements.get('guide-generation7Pokemon').checked = true;
  ui.elements.get('guide-generation7Pokemon').dispatch('change');
  ui.elements.get('guide-generation4Pokemon').checked = true;
  ui.run('renderGuide()');
  assert.match(ui.elements.get('guide-story-note').textContent, /puts Generation 4 and 7 Pokémon in it/);
  assert.equal(ui.elements.get('guide-rules-note').textContent, 'Generation 7 Pokémon use their own moves and abilities only under Sun and Moon rules.');
  ui.elements.get('guide-rules-3').checked = false;
  ui.elements.get('guide-rules-7').checked = true;
  await ui.click('guide-next');
  assert.equal(ui.elements.get('guide-title').textContent, 'Choose your Pokémon models');
  // as Settings has them: the game's own as on the disc, Generation 4 on auto (Battle Revolution without either file), 5 to 7 the 3DS games'
  assert.equal(ui.elements.get('guide-own-original').checked, true);
  assert.equal(ui.elements.get('guide-gen4-pbr').checked, true);
  assert.equal(ui.elements.get('guide-later-3ds').checked, true);
  assert.equal(ui.elements.get('guide-range-gen4').hidden, false);
  assert.equal(ui.elements.get('guide-range-later').hidden, false);
  assert.equal(ui.elements.get('guide-later-title').textContent, 'Generation 7 Pokémon');
  assert.equal(ui.elements.get('guide-source-pbr').hidden, false);
  assert.match(ui.elements.get('guide-source-pbr-for').textContent, /^For your 107 Generation 4 Pokémon\./);
  assert.match(ui.elements.get('guide-source-usum-for').textContent, /^For your 86 Generation 7 Pokémon\./);
  assert.equal(ui.elements.get('guide-source-usum-status').textContent, 'Not chosen: they\'re Substitute dolls until you choose it.');
  // everything from the 3DS ROM: the game's own too, and Generation 4; then the disc isn't needed
  ui.elements.get('guide-own-original').checked = false;
  ui.elements.get('guide-own-3ds').checked = true;
  ui.elements.get('guide-gen4-pbr').checked = false;
  ui.elements.get('guide-gen4-3ds').checked = true;
  ui.run('renderGuide()');
  assert.equal(ui.elements.get('guide-source-pbr').hidden, true);
  assert.match(ui.elements.get('guide-source-usum-for').textContent, /^For the game's own 386 Pokémon, and your 107 Generation 4 and 86 Generation 7 Pokémon\./);
  // the ROM chosen while the game builds
  await ui.click('guide-choose-usum');
  for (let i = 0; i < 3; i++) await new Promise(setImmediate);
  assert.equal(ui.elements.get('guide-source-usum-status').textContent, '✓ UltraMoon.3ds: their models are made from it once your game is set up.');
  for (let page = 0; page < 3; page++) await ui.click('guide-next');
  assert.equal(ui.elements.get('guide-title').textContent, "You're all set");
  assert.ok(ui.elements.get('guide-summary').textContent.includes('Sun and Moon battle rules'));
  assert.equal(ui.elements.get('guide-summary-models').textContent, 'The game\'s own, Generation 4 and Generation 7 Pokémon get their models from your 3DS ROM.');
  await ui.click('guide-next');
  const [settings] = saved(ui);
  assert.equal(settings.generation7Pokemon, true);
  assert.equal(settings.battleRules, 7);
  assert.equal(settings.randomizerGen7, true);
  assert.equal(settings.ownModels, '3ds');
  assert.equal(settings.gen4Models, '3ds');
  assert.equal(settings.laterModels, '3ds');
  // once the game is set up: the ROM's models are made
  Object.assign(data, { binaryReady: true, active: null });
  data.usum = { ...data.usum, wanted: 579 };
  data.config = { ...data.config, completedSetup: true, settings: port.withGuideSettings(data.config.settings, settings, host(data.platform)) };
  await ui.run('sync()');
  for (let i = 0; i < 3; i++) await new Promise(setImmediate);
  assert.deepEqual(ui.calls.filter(call => typeof call === 'string'), ['setupGame', 'chooseUsumRom', 'setupGuideSeen', 'makeUsumModels']);
});

test('Generation 4 left on auto in the setup guide stays auto; a range chosen as the doll needs no file', async () => {
  const data = newPlayer();
  data.pbr = { supported: true, ownModels: true, wanted: 0, made: 0, disc: null, discFound: false };
  data.usum = { supported: true, wanted: 0, made: 0, rom: null, romFound: false };
  const ui = await renderer(data);
  await ui.click('play');
  ui.elements.get('guide-generation4Pokemon').checked = true;
  ui.elements.get('guide-generation6Pokemon').checked = true;
  await ui.click('guide-next');
  ui.elements.get('guide-later-3ds').checked = false;
  ui.elements.get('guide-later-substitute').checked = true;
  ui.run('renderGuide()');
  assert.equal(ui.elements.get('guide-source-usum').hidden, true);
  assert.equal(ui.elements.get('guide-source-pbr').hidden, false);
  for (let page = 0; page < 3; page++) await ui.click('guide-next');
  assert.match(ui.elements.get('guide-summary-models').textContent, /^Generation 4 Pokémon are Substitute dolls until you choose your Battle Revolution disc, under Settings → Later generations → Pokémon models\. Generation 5 and 6 Pokémon are Substitute dolls\.$/);
  assert.equal(ui.elements.get('guide-summary-models').classList.contains('warn'), true);
  await ui.click('guide-next');
  const [settings] = saved(ui);
  assert.equal(settings.gen4Models, 'auto');
  assert.equal(settings.laterModels, 'substitute');
  assert.equal(settings.ownModels, 'original');
});

test('the setup guide shows the build behind it; Skip keeps the settings, and closing it shows it again at the first Play', async () => {
  const data = newPlayer();
  const ui = await renderer(data);
  await ui.click('play');
  assert.equal(ui.elements.get('setup-guide').open, true);
  await ui.emitActivity({ label: 'Build Pokémon Colosseum', detail: 'Compiling', percent: 42, startedAt: Date.now() });
  assert.equal(ui.elements.get('guide-build').hidden, false);
  assert.equal(ui.elements.get('guide-build-text').textContent, 'Setting up your game in the background · 42%');
  assert.equal(ui.elements.get('guide-build-fill').style.width, '42%');
  // closed: nothing saved, and not seen
  ui.elements.get('setup-guide').close();
  assert.equal(ui.calls.includes('setupGuideSeen'), false);
  // the game is set up: the first Play shows it, and a second open over it leaves it be
  Object.assign(data, { binaryReady: true, active: null });
  data.config = { ...data.config, completedSetup: true };
  await ui.emitActivity(null);
  await ui.refresh();
  await ui.click('play');
  assert.equal(ui.elements.get('setup-guide').open, true);
  ui.run("openSetupGuide(null)");
  assert.equal(ui.run('guideThen'), 'play');
  ui.elements.get('guide-expAll').checked = true;
  await ui.click('guide-skip');
  assert.equal(ui.elements.get('setup-guide').open, false);
  assert.equal(saved(ui).length, 0);
  assert.deepEqual(ui.calls.filter(call => typeof call === 'string'), ['setupGame', 'setupGuideSeen', 'launchGame']);
});

test("an existing player is shown the setup guide once, at their next Play, with their own settings in it", async () => {
  const data = state();
  Object.assign(data, { setupGuideDue: true, game: { ...data.game, needsUpdate: false } });
  data.config.settings = port.normalizeSettings({ autoUpdate: true, expAll: true, generation4Pokemon: true, battleRules: 4 });
  const ui = await renderer(data);
  await ui.click('play');
  assert.equal(ui.elements.get('setup-guide').open, true);
  assert.equal(ui.run('guideThen'), 'play');
  // what they chose before is what the guide starts from
  assert.equal(ui.elements.get('guide-expAll').checked, true);
  assert.equal(ui.elements.get('guide-generation4Pokemon').checked, true);
  assert.equal(ui.elements.get('guide-rules-4').checked, true);
  assert.deepEqual(ui.calls, []);
  await ui.click('guide-skip');
  assert.deepEqual(ui.calls.filter(call => typeof call === 'string'), ['setupGuideSeen', 'launchGame']);
  // and not again
  await ui.click('play');
  assert.equal(ui.elements.get('setup-guide').open, false);
});

test('Pokémon models in Settings: the game\'s own Pokémon\'s other models ask first, and a range\'s source asks for its file', async () => {
  const data = state();
  data.pbr = { supported: true, ownModels: true, wanted: 0, made: 0, generationCount: 107, disc: null, discFound: false };
  data.usum = { supported: true, wanted: 228, made: 0, rom: null, romFound: false };
  const ui = await renderer(data);
  assert.equal(ui.elements.get('ownModels').value, 'original');
  assert.equal(ui.elements.get('gen4Models').value, 'auto');
  assert.equal(ui.elements.get('laterModels').value, '3ds');
  assert.equal(ui.elements.get('pbr-row').hidden, false, 'the disc row shows though no range is Battle Revolution\'s yet');
  // the game's own from Battle Revolution: asked first, with how many more that is
  ui.elements.get('ownModels').value = 'pbr';
  ui.elements.get('ownModels').dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.elements.get('pbr-replace-all-warn').open, true);
  assert.equal(ui.elements.get('ownModels').value, 'original', 'not chosen until confirmed');
  assert.equal(ui.elements.get('pbr-replace-all-title').textContent, 'Make models for 493 Pokémon?');
  assert.equal(ui.elements.get('pbr-replace-all-times').textContent, 'About 4½ times as long');
  await ui.click('pbr-replace-all-confirm');
  await new Promise(setImmediate);
  const saves = ui.calls.filter(call => Array.isArray(call) && call[0] === 'saveSettings');
  assert.equal(saves.at(-1)[1].ownModels, 'pbr');
  assert.equal(saves.at(-1)[1].pbrReplaceAll, undefined, 'no switch of its own any more');
  // Generations 5 to 7 as dolls: saved, nothing asked
  ui.elements.get('laterModels').value = 'substitute';
  ui.elements.get('laterModels').dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.calls.filter(call => Array.isArray(call) && call[0] === 'saveSettings').at(-1)[1].laterModels, 'substitute');
  assert.equal(ui.elements.get('usum-offer').open, false);
});

test('the Substitute doll\'s pictures are rendered once for a disc that has none yet, and a failure is quiet', async () => {
  const data = { ...state(), dollIconsDue: true };
  const ui = await renderer(data);
  let asked = 0;
  ui.window.colo.dollModel = async () => { asked++; throw new Error('no disc'); };
  ui.window.colo.saveDollIcons = async () => { throw new Error('not reached'); };
  await ui.refresh();
  await ui.refresh();
  for (let i = 0; i < 3; i++) await new Promise(setImmediate);
  assert.equal(asked, 1);
});

test('Choose starters is greyed out, saying why, while the randomizer chooses the starters, in Settings and the setup guide', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: true, randomizer: true, randomizerStarters: true, chooseStarters: true });
  const ui = await renderer(data);
  assert.equal(ui.elements.get('chooseStarters').disabled, true);
  assert.equal(ui.elements.get('chooseStarters').checked, true, 'its own choice is kept for when it counts again');
  assert.equal(ui.elements.get('choose-starters-locked').hidden, false);
  assert.equal(ui.elements.get('choose-starters-locked').textContent, 'Your randomizer chooses your starters. Turn off its Starters to pick them yourself.');
  // the randomizer's Starters off: it counts again
  ui.elements.get('randomizerStarters').checked = false;
  ui.elements.get('randomizerStarters').dispatch('change');
  for (let i = 0; i < 3; i++) await new Promise(setImmediate);
  assert.equal(ui.elements.get('chooseStarters').disabled, false);
  assert.equal(ui.elements.get('choose-starters-locked').hidden, true);
  // the guide: locked while its randomizer and Starters are on, and not in the summary then
  await ui.click('open-setup-guide');
  ui.elements.get('guide-randomizer').checked = true;
  ui.elements.get('guide-randomizerStarters').checked = true;
  ui.elements.get('guide-chooseStarters').checked = true;
  ui.run('renderGuide()');
  assert.equal(ui.elements.get('guide-chooseStarters').disabled, true);
  assert.equal(ui.elements.get('guide-chooseStarters-card').classList.contains('locked'), true);
  assert.equal(ui.elements.get('guide-chooseStarters-locked').hidden, false);
  for (let page = 0; page < 4; page++) await ui.click('guide-next');
  assert.equal(ui.elements.get('guide-summary').textContent.includes('Choose starters'), false);
  // the randomizer off in the guide: Choose starters counts again
  ui.elements.get('guide-randomizer').checked = false;
  ui.run('renderGuide()');
  assert.equal(ui.elements.get('guide-chooseStarters').disabled, false);
  assert.equal(ui.elements.get('guide-summary').textContent.includes('Choose starters'), true);
});

test('a player who has seen the setup guide goes straight to setup, and can open it again from Settings', async () => {
  const data = newPlayer();
  data.setupGuideDue = false;
  const ui = await renderer(data);
  await ui.click('play');
  assert.equal(ui.elements.get('setup-guide').open, false);
  assert.deepEqual(ui.calls, ['setupGame']);
  await ui.click('open-setup-guide');
  assert.equal(ui.elements.get('setup-guide').open, true);
  for (let page = 0; page < 4; page++) await ui.click('guide-next');
  assert.equal(ui.elements.get('guide-next').textContent, 'Done');
  assert.equal(ui.elements.get('guide-summary').textContent.includes('Choose your hero'), true);
});

test('Customize saves pronouns, disables them outside English and restores the choice on return', async () => {
  const ui = await renderer();
  const pronouns = ui.elements.get('pronouns'), language = ui.elements.get('language');
  assert.equal(pronouns.value, 'he');
  assert.equal(pronouns.disabled, false);
  pronouns.value = 'they';
  pronouns.dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.calls.find(call => call[0] === 'saveSettings')[1].pronouns, 'they');
  language.value = 'fr';
  language.dispatch('change');
  await new Promise(setImmediate);
  assert.equal(pronouns.disabled, true);
  assert.match(ui.elements.get('pronouns-note').textContent, /Disabled.*English/);
  language.value = 'en';
  language.dispatch('change');
  await new Promise(setImmediate);
  assert.equal(pronouns.disabled, false);
  assert.equal(pronouns.value, 'they');
  const busy = await renderer({ ...state(), active: { label: 'Playing' } });
  assert.equal(busy.elements.get('pronouns').disabled, true);
});

test('the Play arrow manages the chosen game in the app menu even without updates or Steam', async () => {
  const data = state();
  data.game.needsUpdate = false;
  data.currentGame = games.summary('xd');
  data.appMenuAction = 'add';
  const ui = await renderer(data);
  assert.equal(ui.elements.get('play-more').hidden, false);
  assert.equal(ui.elements.get('menu-app').hidden, false);
  assert.equal(ui.elements.get('menu-app-label').textContent, 'Add to app menu');
  assert.match(ui.elements.get('menu-app-detail').textContent, /Pokémon XD/);
  ui.elements.get('play-menu').showPopover();
  await ui.click('menu-app');
  assert.equal(ui.elements.get('play-menu').open, false);
  assert.deepEqual(ui.calls, [['changeAppMenu', 'xd', 'add']]);
  assert.match(ui.elements.get('message-text').textContent, /Pokémon XD.*Games/);
  assert.equal(ui.elements.get('menu-app-label').textContent, 'Remove from app menu');
  assert.equal(ui.elements.get('play-more').hidden, false);
  await ui.click('menu-app');
  assert.deepEqual(ui.calls[1], ['changeAppMenu', 'xd', 'remove']);
  data.appMenuAction = 'update';
  await ui.refresh();
  assert.equal(ui.elements.get('menu-app-label').textContent, 'Update app menu shortcut');
  data.appMenuAction = null;
  await ui.refresh();
  assert.equal(ui.elements.get('menu-app').hidden, true);
  assert.equal(ui.elements.get('play-more').hidden, true);
});

test('app menu requests in an open launcher respect the chosen game, updates and active tasks', async () => {
  const data = state();
  const ui = await renderer(data);
  await ui.listeners.appMenuPlay('xd');
  assert.deepEqual(ui.calls, [['selectGame', 'xd']]); // automatic update waiting
  data.game.needsUpdate = false;
  await ui.listeners.appMenuPlay('xd');
  assert.deepEqual(ui.calls.at(-1), 'play');
  data.active = { label: 'Playing' };
  await ui.listeners.appMenuPlay('colosseum');
  assert.equal(ui.calls.length, 2);
});

test('a waiting update makes Update & play the default, with Update only and Play now under ▾', async () => {
  const ui = await renderer();
  assert.equal(ui.elements.get('play-more').hidden, false);
  assert.equal(ui.elements.get('play').classList.contains('has-more'), true);
  assert.match(ui.elements.get('play').textContent, /Update & play/);
  assert.match(ui.elements.get('home-description').textContent, /Game update newer is ready/);
  assert.equal(ui.elements.get('menu-default-label').textContent, 'Update & play');
  assert.equal(ui.elements.get('menu-default-detail').textContent, 'Install newer, then start');
  assert.deepEqual(offered(ui), ['menu-update-only', 'menu-play-now']);
  assert.equal(ui.elements.get('menu-play-now-detail').textContent, 'Update later');
  assert.equal(ui.elements.get('play-more-hint').textContent, '▾ for Update only or Play now');
  assert.equal(ui.elements.get('play-menu-note').hidden, false);
  ui.elements.get('play-menu').showPopover();
  assert.equal(ui.elements.get('play-more')['aria-expanded'], 'true');
  await ui.click('menu-play-now');
  assert.equal(ui.elements.get('play-menu').open, false);
  assert.equal(ui.elements.get('play-more')['aria-expanded'], 'false');
  assert.deepEqual(ui.calls, ['play']);
  await ui.click('menu-default');
  assert.deepEqual(ui.calls, ['play', 'launchGame']);
});

test('a Windows folder with an & in its path explains itself instead of building', async () => {
  const data = { ...state(), pathProblem: port.pathCharacterProblem('E:\\A & B\\Game\\x', { platform: 'win32', folder: 'E:\\A & B\\Game' }) };
  const ui = await renderer(data);
  await ui.click('menu-update-only');
  assert.equal(ui.elements.get('path-too-long').open, true);
  assert.equal(ui.elements.get('path-too-long-title').textContent, 'Move the launcher to a folder without &');
  assert.equal(ui.elements.get('path-summary').textContent, "The folder holding the setup files's path has & in it.");
  assert.equal(ui.elements.get('path-folder').textContent, 'E:\\A & B\\Game');
  assert.equal(ui.elements.get('path-folder').replaced.filter(part => typeof part !== 'string').length, 1);
  assert.match(ui.elements.get('path-steps').textContent, /a folder without & in its path for Setup files/);
  assert.equal(ui.calls.includes('updatePort'), false);
});

test('a Windows folder too deep to build in still shows how much too long it is', async () => {
  const folder = `C:\\${'long\\'.repeat(40)}x`;
  const data = { ...state(), pathProblem: port.longPathProblem(`${folder}\\game`, { platform: 'win32', folder }) };
  const ui = await renderer(data);
  await ui.click('menu-update-only');
  assert.equal(ui.elements.get('path-too-long-title').textContent, 'Move the launcher to a shorter folder');
  assert.equal(ui.elements.get('path-summary').textContent,
    `The folder holding the setup files's path is ${folder.length} characters long, but the game can only be built in a folder of up to ${data.pathProblem.limit}.`);
  assert.match(ui.elements.get('path-over').textContent, /characters? too long/);
});

test('Update only installs the update without starting the game', async () => {
  const ui = await renderer();
  await ui.click('menu-update-only');
  assert.deepEqual(ui.calls, ['prepareGame']);
  // nothing else to offer now
  assert.equal(ui.elements.get('play-more').hidden, true);
  assert.match(ui.elements.get('play').textContent, /▶ {2}Play/);
  assert.match(ui.elements.get('message-text').textContent, /Updated to game newer/);
});

test('without automatic updates Play is the default and Update & play still updates', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: false });
  const ui = await renderer(data);
  assert.match(ui.elements.get('play').textContent, /▶ {2}Play/);
  assert.equal(ui.elements.get('menu-default-label').textContent, 'Play');
  assert.equal(ui.elements.get('task-status').textContent, 'Update ready');
  assert.deepEqual(offered(ui), ['menu-update-play', 'menu-update-only']);
  assert.equal(ui.elements.get('play-more-hint').textContent, '▾ for Update & play or Update only');
  await ui.click('menu-update-play');
  assert.deepEqual(ui.calls, ['updateAndPlay']);
});

test('controller Back closes the menu before anything else', async () => {
  const ui = await renderer();
  ui.elements.get('play-menu').showPopover();
  ui.gamepad.actions.back();
  assert.equal(ui.elements.get('play-menu').open, false);
});

test('Update & play shows the newly built game version once the game starts', async () => {
  const data = state(), ui = await renderer(data);
  assert.match(ui.elements.get('version-summary').textContent, /Game older/);
  const startedAt = Date.now();
  await ui.emitActivity({ label: 'Prepare game', startedAt });
  await ui.emitActivity({ label: 'Build Pokémon Colosseum', startedAt, canStop: true });
  data.game = { ...data.game, installedVersion: 'newer', needsUpdate: false };
  await ui.emitActivity({ label: 'Play Pokémon Colosseum', startedAt, canStop: true });
  assert.match(ui.elements.get('version-summary').textContent, /Game newer/);
  assert.equal(ui.elements.get('installed-game-version').textContent, 'newer');
});

test('the header copies its version line and says so', async () => {
  const ui = await renderer();
  assert.equal(ui.elements.get('copy-versions').disabled, false);
  ui.run('setTimeout = () => {}; clearTimeout = () => {}; navigator.clipboard = { writeText: async text => { globalThis.copiedText = text; } };');
  await ui.click('copy-versions');
  assert.equal(ui.run('copiedText'), ui.elements.get('version-summary').textContent);
  assert.equal(ui.elements.get('copy-versions-result').textContent, 'Copied.');
});

test('a failed version copy shows a message without marking the activity log failed', async () => {
  const ui = await renderer();
  ui.run(`navigator.clipboard = { writeText: async () => { throw new Error('clipboard unavailable'); } };`);
  await ui.click('copy-versions');
  assert.match(ui.elements.get('message-text').textContent, /clipboard unavailable/);
  assert.equal(ui.elements.get('message-view-log').hidden, true);
  assert.equal(ui.run('consoleFailed'), false);
});

test('skipping battle animations, or a running task, greys out their speed', async () => {
  const skipping = state();
  skipping.config.settings.skipBattleAnimations = true;
  assert.equal((await renderer(skipping)).elements.get('battleSpeed').disabled, true);
  const ui = await renderer();
  assert.equal(ui.elements.get('battleSpeed').disabled, false);
  assert.equal(ui.elements.get('battleSpeed-value').textContent, '1.5×');
  const busy = state();
  busy.active = { label: 'Building' };
  assert.equal((await renderer(busy)).elements.get('battleSpeed').disabled, true);
});

test('Show Pokémon types saves the selected style in the Battles pane', async () => {
  for (const game of ['colosseum', 'xd']) {
    const ui = await renderer({ ...state(), currentGame: games.summary(game) });
    const select = ui.elements.get('targetTypes');
    assert.equal(select.value, 'labels');
    for (const choice of ['icons', 'off', 'labels']) {
      select.value = choice;
      select.dispatch('change');
      await new Promise(setImmediate);
      assert.equal(ui.calls.at(-1)[0], 'saveSettings');
      assert.equal(ui.calls.at(-1)[1].targetTypes, choice);
      assert.equal(select.value, choice);
    }
  }
});

test('installed play is unavailable before setup, without a disc, or while busy', async () => {
  for (const patch of [{ binaryReady: false, config: { ...state().config, completedSetup: false } }, { romReady: false }]) {
    const ui = await renderer({ ...state(), ...patch });
    assert.equal(ui.elements.get('play-more').hidden, true);
  }
  const data = state(), ui = await renderer(data);
  ui.elements.get('play-menu').showPopover();
  data.active = { label: 'Build Pokémon Colosseum' };
  await ui.refresh();
  assert.equal(ui.elements.get('play-more').disabled, true);
  assert.equal(ui.elements.get('play-menu').open, false);
  assert.equal(ui.elements.get('play-more-hint').hidden, true);
});

test('pending HD setup offers installed play, while a current complete install is just Play', async () => {
  const data = state(); data.game.needsUpdate = false; data.game.installedVersion = null;
  const ui = await renderer(data);
  assert.equal(ui.elements.get('play-more').hidden, true);
  assert.deepEqual(offered(ui), []);
  assert.equal(ui.elements.get('menu-default-label').textContent, 'Play');
  assert.equal(ui.elements.get('menu-default-detail').textContent, 'Start the game');
  data.hdVisualsReady = false;
  await ui.refresh();
  assert.equal(ui.elements.get('play-more').hidden, false);
  assert.equal(ui.elements.get('menu-default-label').textContent, 'Finish HD setup');
  assert.equal(ui.elements.get('menu-default').dataset.kind, 'hd');
  assert.deepEqual(offered(ui), ['menu-play-now']);
  assert.equal(ui.elements.get('menu-play-now-detail').textContent, 'HD visuals later');
  assert.equal(ui.elements.get('play-menu-note').hidden, true);
  await ui.click('menu-play-now');
  assert.deepEqual(ui.calls, ['play']);
});

test('activity log renders stream labels, updates partial lines once and saves the full session', async () => {
  const data = state();
  data.logs = [{ id: 1, sequence: 1, stream: 'launcher', text: 'Started' },
    { id: 2, sequence: 2, stream: 'stderr', text: 'partial' }];
  const ui = await renderer(data);
  await ui.emitLog({ id: 2, sequence: 3, stream: 'stderr', text: 'complete diagnostic' });
  await ui.emitLog(data.logs[1]);
  assert.equal(ui.elements.get('log').textContent, '[launcher] Started\n[stderr] complete diagnostic\n');
  await ui.click('save-activity-log');
  assert.deepEqual(ui.calls, ['saveActivityLog']);
  await ui.click('copy-activity-log');
  assert.deepEqual(ui.calls, ['saveActivityLog', 'copyActivityLog']);
  assert.equal(ui.elements.get('copy-log-result').textContent, 'Full session copied.');
  assert.equal(ui.elements.get('copy-activity-log').disabled, false);
});

test('Copy log reports failures in the activity panel and allows retry', async () => {
  const ui = await renderer(state(), new Error('clipboard unavailable'));
  await ui.click('copy-activity-log');
  assert.equal(ui.elements.get('copy-log-result').textContent, 'Could not copy log: clipboard unavailable');
  assert.equal(ui.elements.get('copy-activity-log').disabled, false);
});

test('the status bar opens the log on any page, and a task shows its progress without opening it', async () => {
  const ui = await renderer();
  const log = ui.elements.get('activity-log');
  assert.equal(log.hidden, true);
  await ui.click('toggle-activity-log');
  assert.equal(log.hidden, false);
  assert.equal(ui.elements.get('toggle-activity-log')['aria-expanded'], 'true');
  await ui.click('settings-cog');
  assert.equal(log.hidden, false);
  await ui.click('close-activity-log');
  assert.equal(log.hidden, true);
  const task = { label: 'Build Pokémon Colosseum', startedAt: Date.now(), canStop: true, percent: 42 };
  await ui.emitActivity(task);
  assert.equal(log.hidden, true);
  assert.equal(ui.elements.get('console-state').textContent, 'Live');
  assert.equal(ui.elements.get('toggle-activity-log').classList.contains('is-live'), true);
  assert.equal(ui.elements.get('status-progress').hidden, false);
  assert.equal(ui.elements.get('status-progress-fill').style.width, '42%');
  assert.equal(ui.elements.get('stop').hidden, false);
  await ui.click('view-build-log');
  assert.equal(log.hidden, false);
  await ui.emitActivity(null);
  assert.equal(ui.elements.get('status-progress').hidden, true);
});

test('the log opens for reported failures and expands without treating stderr as a crash', async () => {
  const ui = await renderer();
  await ui.emitLog({ id: 1, sequence: 1, stream: 'stderr', text: 'Could not find customStages.bin' });
  assert.equal(ui.elements.get('console-state').textContent, 'Idle');
  assert.equal(ui.elements.get('activity-log').hidden, true);
  await ui.emitLog({ id: 2, sequence: 2, stream: 'launcher', text: '✕ Game exited with code 7.' });
  assert.equal(ui.elements.get('console-state').textContent, 'Error');
  assert.equal(ui.elements.get('toggle-activity-log').classList.contains('is-error'), true);
  assert.equal(ui.elements.get('activity-log').hidden, false);
  await ui.click('expand-activity-log');
  assert.equal(ui.elements.get('activity-log').classList.contains('is-expanded'), true);
  assert.equal(ui.elements.get('shell').classList.contains('log-expanded'), true);
  assert.equal(ui.elements.get('expand-activity-log')['aria-label'], 'Restore activity log');
  await ui.click('toggle-activity-log');
  assert.equal(ui.elements.get('activity-log').classList.contains('is-expanded'), false);
  assert.equal(ui.elements.get('shell').classList.contains('log-expanded'), false);
  await ui.resetLog(3);
  assert.equal(ui.elements.get('console-state').textContent, 'Idle');
});

test('a fresh Play clears rendered history and ignores delayed output from the previous run', async () => {
  const data = state();
  const old = { id: 1, sequence: 1, stream: 'stderr', text: 'old error' };
  data.logs = [old];
  const ui = await renderer(data);
  await ui.click('copy-activity-log');
  await ui.resetLog(2);
  assert.equal(ui.elements.get('log').textContent, '');
  assert.equal(ui.elements.get('copy-log-result').textContent, '');
  await ui.emitLog(old);
  await ui.emitLog({ id: 2, sequence: 3, stream: 'stdout', text: 'new run' });
  assert.equal(ui.elements.get('log').textContent, '[stdout] new run\n');
});

// Generation 4 Pokémon on: the launcher asks for the Battle Revolution disc their models come from.
function gen4State(pbr) {
  const data = state();
  data.pbr = { supported: true, wanted: 107, made: 0, outdated: 0, disc: null, discFound: false, ...pbr };
  return data;
}
async function turnOnGen4(ui) {
  ui.elements.get('generation4Pokemon').checked = true;
  ui.elements.get('generation4Pokemon').dispatch('change');
  await new Promise(setImmediate);
}

test('turning on Generation 4 Pokémon asks for the Battle Revolution disc, and choosing it makes the models', async () => {
  const data = gen4State();
  const ui = await renderer(data);
  ui.window.colo.choosePbrDisc = async () => {
    ui.calls.push('choosePbrDisc');
    data.pbr = { ...data.pbr, disc: '/games/pbr.rvz', discFound: true,
      choice: { ok: true, file: '/games/pbr.rvz', message: 'The North American release of Pokémon Battle Revolution (RPBE01, RVZ).', at: 1 } };
    return data;
  };
  ui.window.colo.makePbrModels = async () => { ui.calls.push('makePbrModels'); return data; };
  await turnOnGen4(ui);
  assert.equal(ui.calls.at(-1)[1].generation4Pokemon, true);
  assert.equal(ui.elements.get('pbr-offer').open, true);
  assert.equal(ui.elements.get('pbr-offer-confirm').textContent, 'Choose disc');
  assert.match(ui.elements.get('pbr-offer-lead').textContent, /your own Wii disc/);
  await ui.click('pbr-offer-confirm');
  for (let i = 0; i < 4; i++) await new Promise(setImmediate);
  assert.equal(ui.elements.get('pbr-offer').open, false);
  assert.deepEqual(ui.calls.filter(call => typeof call === 'string'), ['choosePbrDisc', 'makePbrModels']);
  assert.equal(ui.elements.get('pbr-check').hidden, false);
  assert.equal(ui.elements.get('pbr-check-title').textContent, 'Battle Revolution disc found');
});

// A file that isn't Battle Revolution: the offer stays open and says why, nothing is made, and Settings says so too
test('a wrong disc file keeps the offer open with the reason in a banner, and makes nothing', async () => {
  const data = gen4State();
  const ui = await renderer(data);
  const reason = 'That\'s Pokémon Colosseum (GC6E01), a GameCube disc. Pokémon Battle Revolution is a Wii disc.';
  ui.window.colo.choosePbrDisc = async () => {
    ui.calls.push('choosePbrDisc');
    data.pbr = { ...data.pbr, choice: { ok: false, file: '/games/Pokemon Colosseum (USA).iso', message: reason, at: 2 } };
    return data;
  };
  ui.window.colo.makePbrModels = async () => { ui.calls.push('makePbrModels'); return data; };
  await turnOnGen4(ui);
  assert.equal(ui.elements.get('pbr-offer-check').hidden, true);
  await ui.click('pbr-offer-confirm');
  for (let i = 0; i < 4; i++) await new Promise(setImmediate);
  assert.equal(ui.elements.get('pbr-offer').open, true);
  assert.equal(ui.elements.get('pbr-offer-check').hidden, false);
  assert.equal(ui.elements.get('pbr-offer-check-title').textContent, 'Pokemon Colosseum (USA).iso can\'t be used');
  assert.equal(ui.elements.get('pbr-offer-check-detail').textContent, reason);
  assert.equal(ui.elements.get('pbr-offer-confirm').textContent, 'Choose another file');
  assert.equal(ui.elements.get('pbr-check').hidden, false);
  assert.equal(ui.elements.get('pbr-check-detail').textContent, reason);
  assert.deepEqual(ui.calls.filter(call => typeof call === 'string'), ['choosePbrDisc']);
  await ui.click('pbr-check-close');
  assert.equal(ui.elements.get('pbr-check').hidden, true);
});

// One chosen before the launcher checked: the Play page and Settings say it can't be used, and Make now isn't offered
test('a kept disc that is not Battle Revolution is flagged on Play and in Settings', async () => {
  const ui = await renderer(gen4State({ disc: '/games/other.iso', discFound: true, discProblem: 'That\'s "Wii Sports" (RSPE01), not Pokémon Battle Revolution.' }));
  assert.equal(ui.elements.get('pbr-banner').hidden, false);
  assert.equal(ui.elements.get('pbr-banner-title').textContent, 'Your Battle Revolution disc can\'t be used');
  assert.equal(ui.elements.get('pbr-banner-make').textContent, 'Open Settings');
  assert.equal(ui.elements.get('pbr-check').hidden, false);
  assert.match(ui.elements.get('pbr-check-detail').textContent, /^other\.iso: That's "Wii Sports"/);
  assert.equal(ui.elements.get('make-pbr-models').hidden, true);
  assert.match(ui.elements.get('pbr-note').textContent, /^other\.iso can't be used\./);
});

test('with a disc chosen before, the models are made straight away, and nothing happens once every model is made', async () => {
  const ui = await renderer(gen4State({ disc: '/games/pbr.rvz', discFound: true }));
  ui.window.colo.makePbrModels = async () => { ui.calls.push('makePbrModels'); return ui.run('current'); };
  // some left to make: Settings has Make now for them, beside the disc
  assert.equal(ui.elements.get('make-pbr-models').hidden, false);
  assert.equal(ui.elements.get('choose-pbr-disc').textContent, 'Change');
  await turnOnGen4(ui);
  assert.equal(ui.elements.get('pbr-offer').open, false, 'nothing to ask');
  assert.ok(ui.calls.includes('makePbrModels'));

  const done = await renderer(gen4State({ disc: '/games/pbr.rvz', discFound: true, made: 107 }));
  await turnOnGen4(done);
  assert.equal(done.elements.get('pbr-offer').open, false);
  assert.equal(done.calls.includes('makePbrModels'), false);
  assert.equal(done.elements.get('make-pbr-models').hidden, true, 'and nothing to make');
  assert.match(done.elements.get('pbr-note').textContent, /^pbr\.rvz: all 107 Pokémon have their models and icons\.$/);
});

test('models made before the game made cries are offered their cries above Play, and in Settings', async () => {
  const ui = await renderer(gen4State({ disc: '/games/pbr.rvz', discFound: true, cries: true, made: 0, noCry: 107 }));
  assert.equal(ui.elements.get('pbr-banner').hidden, false);
  assert.equal(ui.elements.get('pbr-banner-title').textContent, 'Your Generation 4 Pokémon can have their own cries');
  assert.equal(ui.elements.get('pbr-banner-detail').textContent, '107 Generation 4 Pokémon cry with a Colosseum Pokémon\'s voice. Battle Revolution\'s own is on your disc.');
  assert.equal(ui.elements.get('pbr-banner-make').textContent, 'Make now');
  assert.match(ui.elements.get('pbr-note').textContent, /107 Pokémon have a model but no cry of their own yet, added with your next update\./);
  assert.equal(ui.elements.get('make-pbr-models').hidden, false);

  const done = await renderer(gen4State({ disc: '/games/pbr.rvz', discFound: true, cries: true, made: 107, noCry: 0 }));
  assert.equal(done.elements.get('pbr-banner').hidden, true);
  const older = await renderer(gen4State({ disc: null, cries: false }));
  assert.match(older.elements.get('pbr-note').textContent, /for their models and icons\./, 'a game that makes no cries');
  const newer = await renderer(gen4State({ disc: null, cries: true }));
  assert.match(newer.elements.get('pbr-note').textContent, /for their models, icons and cries\./);
});

test('cancelling the disc picker makes nothing, and the models stay stand-ins', async () => {
  const ui = await renderer(gen4State());
  ui.window.colo.choosePbrDisc = async () => { ui.calls.push('choosePbrDisc'); return ui.run('current'); };
  ui.window.colo.makePbrModels = async () => { ui.calls.push('makePbrModels'); };
  await turnOnGen4(ui);
  await ui.click('pbr-offer-confirm');
  await new Promise(setImmediate);
  assert.deepEqual(ui.calls.filter(call => typeof call === 'string'), ['choosePbrDisc']);
});

function gen6State(usum) {
  const data = state();
  data.usum = { supported: true, wanted: 228, made: 0, outdated: 0, rom: null, romFound: false, ...usum };
  return data;
}

// One HD textures switch (Graphics) covers the Pokémon models' packs: no switch of their own, and no Make assets button
test('HD textures covers the models\' own packs: it says what they are, and turned on it downloads the ones missing', async () => {
  const html = fs.readFileSync(path.resolve(__dirname, '../src/index.html'), 'utf8');
  for (const id of ['pbrTextures', 'usumTextures']) assert.equal(html.includes(`id="${id}"`), false, `${id} has no switch`);
  assert.equal(html.includes('Make assets'), false);
  const data = gen4State({ disc: '/games/pbr.rvz', discFound: true, made: 107, textures: { wanted: true, installed: false, size: 274e6 } });
  data.usum = { supported: true, wanted: 228, made: 228, rom: '/games/UltraMoon.3ds', romFound: true, textures: { wanted: true, installed: true, size: 845e6 } };
  data.texturesInstalled = true;
  const ui = await renderer(data);
  ui.window.colo.installModelTextures = async () => { ui.calls.push('installModelTextures'); return ui.run('current'); };
  assert.match(ui.elements.get('texture-info').textContent, /Your Battle Revolution models' are a download of about 274 MB, which starts when you play\. Your 3DS models have theirs\.$/);
  ui.elements.get('textures').checked = true;
  ui.elements.get('textures').dispatch('change');
  await new Promise(setImmediate);
  await new Promise(setImmediate);
  assert.ok(ui.calls.includes('installModelTextures'));

  // nothing of theirs is said, or downloaded, before a model is made
  const none = await renderer(gen4State({ disc: null, textures: { wanted: false, installed: false, size: 274e6 } }));
  assert.doesNotMatch(none.elements.get('texture-info').textContent, /Battle Revolution/);
});

test('with a 3DS ROM chosen before, turning on Generation 5 and 6 Pokémon makes their models straight away', async () => {
  const ui = await renderer(gen6State({ rom: '/games/UltraMoon.3ds', romFound: true }));
  ui.window.colo.makeUsumModels = async () => { ui.calls.push('makeUsumModels'); return ui.run('current'); };
  ui.elements.get('generation6Pokemon').checked = true;
  ui.elements.get('generation6Pokemon').dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.elements.get('usum-offer').open, false);
  assert.ok(ui.calls.includes('makeUsumModels'));
  assert.equal(ui.elements.get('usum-row').hidden, false);
  // with no Gen 5–6 Pokémon on, the ROM still gives the bag its item pictures, so its row stays
  const off = await renderer(gen6State({ wanted: 0, rom: '/games/UltraMoon.3ds', romFound: true }));
  assert.equal(off.elements.get('usum-row').hidden, false, 'the ROM row shows for item pictures with the generation off');
  assert.equal(off.elements.get('usum-note').textContent, 'UltraMoon.3ds: the bag and shops show its item pictures.');
  const none = await renderer(gen6State({ wanted: 0 }));
  assert.match(none.elements.get('usum-note').textContent, /^Choose your own .* for item pictures in the bag and shops\./);
});

async function turnOnGen6(ui) {
  ui.elements.get('generation6Pokemon').checked = true;
  ui.elements.get('generation6Pokemon').dispatch('change');
  await new Promise(setImmediate);
}

test('turning on Generation 5 and 6 Pokémon asks for a 3DS Pokémon ROM, and choosing it makes the assets', async () => {
  const data = gen6State();
  const ui = await renderer(data);
  ui.window.colo.chooseUsumRom = async () => {
    ui.calls.push('chooseUsumRom');
    data.usum = { ...data.usum, rom: '/games/UltraMoon.3ds', romFound: true,
      choice: { ok: true, file: '/games/UltraMoon.3ds', message: 'Pokémon Ultra Moon (CTR-P-A2BA).', at: 1 } };
    return data;
  };
  ui.window.colo.makeUsumModels = async () => { ui.calls.push('makeUsumModels'); return data; };
  await turnOnGen6(ui);
  assert.equal(ui.calls.at(-1)[1].generation6Pokemon, true);
  assert.equal(ui.elements.get('usum-offer').open, true);
  assert.equal(ui.elements.get('usum-offer-confirm').textContent, 'Choose ROM');
  assert.match(ui.elements.get('usum-offer-lead').textContent, /Ultra Sun, Ultra Moon, Sun or Moon/);
  await ui.click('usum-offer-confirm');
  for (let i = 0; i < 4; i++) await new Promise(setImmediate);
  assert.equal(ui.elements.get('usum-offer').open, false);
  assert.deepEqual(ui.calls.filter(call => typeof call === 'string'), ['chooseUsumRom', 'makeUsumModels']);
  assert.equal(ui.elements.get('usum-check').hidden, false);
  assert.equal(ui.elements.get('usum-check-title').textContent, '3DS Pokémon ROM found');
});

test('a kept 3DS ROM that cannot be used is flagged on Play and in Settings, and Make now isn\'t offered', async () => {
  const ui = await renderer(gen6State({ rom: '/games/encrypted.3ds', romFound: true, romProblem: 'This ROM is still encrypted.' }));
  assert.equal(ui.elements.get('usum-banner').hidden, false);
  assert.equal(ui.elements.get('usum-banner-title').textContent, 'Your 3DS Pokémon ROM can\'t be used');
  assert.equal(ui.elements.get('usum-banner-make').textContent, 'Open Settings');
  assert.equal(ui.elements.get('usum-check').hidden, false);
  assert.match(ui.elements.get('usum-check-detail').textContent, /^encrypted\.3ds: This ROM is still encrypted\./);
  assert.equal(ui.elements.get('make-usum-models').hidden, true);
});

test('Back up automatically shows the setting and is saved with the others', async () => {
  const data = state(); data.config.settings = port.normalizeSettings({});
  const ui = await renderer(data);
  assert.equal(ui.elements.get('autoBackups').checked, true);
  ui.elements.get('autoBackups').checked = false;
  ui.elements.get('autoBackups').dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.calls.at(-1)[1].autoBackups, false);
});

test('the randomizer\'s No repeats and First forms only are off by default, saved with the others, and wait for a game that knows them', async () => {
  const data = { ...state(), randomizerNoRepeats: true, randomizerBaseForms: true };
  data.config.settings = port.normalizeSettings({ randomizer: true });
  const ui = await renderer(data);
  for (const id of ['randomizerNoRepeats', 'randomizerBaseForms']) {
    assert.equal(ui.elements.get(id).checked, false);
    assert.equal(ui.elements.get(id).disabled, false);
  }
  assert.match(ui.elements.get('randomizer-no-repeats-note').textContent, /No evolution family comes up twice/);
  assert.match(ui.elements.get('randomizer-base-forms-note').textContent, /don't evolve from another/);
  ui.elements.get('randomizerBaseForms').checked = true;
  ui.elements.get('randomizerBaseForms').dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.calls.at(-1)[1].randomizerBaseForms, true);
  assert.equal(ui.calls.at(-1)[1].randomizerNoRepeats, false);
  // a game from before them
  const old = await renderer({ ...state(), randomizerNoRepeats: false, randomizerBaseForms: false });
  for (const id of ['randomizerNoRepeats', 'randomizerBaseForms']) assert.equal(old.elements.get(id).disabled, true);
  assert.match(old.elements.get('randomizer-no-repeats-note').textContent, /Update your game/);
  assert.match(old.elements.get('randomizer-base-forms-note').textContent, /Update your game/);
});

test('dark mode is off by default, switches the theme at once and is saved with the others', async () => {
  const ui = await renderer(state());
  const shell = ui.elements.get('shell');
  assert.equal(ui.elements.get('darkMode').checked, false);
  assert.equal(shell.classList.contains('dark'), false);
  ui.elements.get('darkMode').checked = true;
  ui.elements.get('darkMode').dispatch('input');
  assert.equal(shell.classList.contains('dark'), true);
  ui.elements.get('darkMode').dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.calls.at(-1)[1].darkMode, true);
  assert.equal(shell.classList.contains('dark'), true);
  const saved = state(); saved.config.settings = port.normalizeSettings({ darkMode: true });
  assert.equal((await renderer(saved)).elements.get('shell').classList.contains('dark'), true);
});

const notes = {
  current: '0.1.39', unseen: ['0.1.39'],
  releases: [
    { version: '0.1.39', date: '2026-10-09', title: '', launcher: ['Launcher change'],
      game: { version: '2026.10.09.1', commit: null, changes: ['Game change'] } },
    { version: '0.1.38', date: '2026-10-08', title: '', launcher: ['Older change'], game: null }
  ]
};

const version = (ui, key) => ui.elements.get('changelog-nav').replaced.find(button => button.dataset.key === key);

test('a hotfix shows its fix in a box, with the notes of the release it fixes in full below', async () => {
  const hotfix = { current: '1.0.1', unseen: ['1.0.1'], releases: [
    { version: '1.0.1', date: '2026-11-04', title: 'Co-op hotfix', hotfixFor: '1.0.0', launcher: [],
      game: { version: '2026.11.04.2', commit: null, changes: ['The fix'] } },
    { version: '1.0.0', date: '2026-11-04', title: '', hotfixFor: null, launcher: ['Big launcher change'],
      game: { version: '2026.11.04.1', commit: null, changes: ['Big game change'] } }] };
  const ui = await renderer(state(), null, hotfix);
  const columns = ui.elements.get('changelog-columns');
  assert.deepEqual(columns.replaced.map(node => node.className),
    ['changelog-hotfix', 'changelog-base-head', 'changelog-column', 'changelog-column']);
  assert.equal(columns.classList.contains('changelog-full'), true);
  assert.equal(columns.replaced[0].children[0].textContent, 'Co-op hotfix');
  assert.equal(columns.replaced[1].children[0].textContent, 'Everything new in v1.0.0');
  // the release it fixes, on its own, goes back to its usual columns
  version(ui, '1.0.0').click();
  assert.deepEqual(columns.replaced.map(node => node.className), ['changelog-column', 'changelog-column']);
  assert.equal(columns.classList.contains('changelog-full'), false);
});

test('the changelog opens once after an update on the newest release, with the others beside it', async () => {
  const ui = await renderer(state(), null, notes);
  assert.equal(ui.elements.get('changelog').hidden, false);
  assert.equal(ui.elements.get('changelog-title').textContent, 'Updated to v0.1.39');
  assert.equal(ui.elements.get('changelog-version').textContent, 'v0.1.39');
  assert.equal(ui.elements.get('changelog-badge').textContent, 'New');
  assert.equal(ui.elements.get('changelog-meta').textContent, `${new Date('2026-10-09T12:00:00').toLocaleDateString(undefined,
    { year: 'numeric', month: 'short', day: 'numeric' })} · Game 2026.10.09.1`);
  assert.deepEqual(ui.elements.get('changelog-nav').replaced.map(button => button.dataset.key), ['0.1.39', '0.1.38']);
  assert.equal(ui.changelogSeen.length, 1);
  version(ui, '0.1.38').click();
  assert.equal(ui.elements.get('changelog-version').textContent, 'v0.1.38');
  assert.equal(ui.elements.get('changelog-badge').hidden, true);
  assert.ok(version(ui, '0.1.38').classList.contains('active'));
  assert.ok(!version(ui, '0.1.39').classList.contains('active'));
});

test('nothing new means no popup, and a running task postpones it to the next start', async () => {
  const quiet = await renderer(state(), null, { ...notes, unseen: [] });
  assert.equal(quiet.elements.get('changelog').hidden, true);
  assert.equal(quiet.changelogSeen.length, 1);
  const busy = await renderer({ ...state(), active: { label: 'Build Pokémon Colosseum', startedAt: Date.now() } }, null, notes);
  assert.equal(busy.elements.get('changelog').hidden, true);
  assert.equal(busy.changelogSeen.length, 0);
});

test('the Discord button opens the invite', async () => {
  const ui = await renderer();
  await ui.click('discord');
  assert.deepEqual(ui.calls.filter(call => call === 'openDiscord'), ['openDiscord']);
});

test("the What's new tab lists every release and opens on the newest", async () => {
  const ui = await renderer(state(), null, { ...notes, unseen: [] });
  await ui.click('open-changelog');
  assert.equal(ui.elements.get('changelog').hidden, false);
  assert.equal(ui.elements.get('changelog-title').textContent, "What's new");
  assert.equal(ui.elements.get('changelog-version').textContent, 'v0.1.39');
  assert.equal(ui.elements.get('changelog-badge').textContent, 'Installed');
  assert.equal(ui.elements.get('changelog-nav').replaced.length, 2);
  const empty = await renderer(state(), null, { releases: [], unseen: [], current: '0.1.39' });
  await empty.click('open-changelog');
  assert.equal(empty.elements.get('changelog-status').textContent, 'No changes are listed yet.');
  assert.equal(empty.elements.get('changelog-head').hidden, true);
});

test('Settings gives the Randomizer, Battles, later generations and co-op tabs of their own, and Gameplay keeps the everyday settings', async () => {
  const html = fs.readFileSync(path.resolve(__dirname, '../src/index.html'), 'utf8');
  const pane = name => html.slice(html.indexOf(`<section id="pane-${name}"`), html.indexOf('</section>', html.indexOf(`<section id="pane-${name}"`)));
  const where = id => ['gameplay', 'battles', 'randomizer', 'generations', 'coop'].filter(name => pane(name).includes(`id="${id}"`));
  for (const [id, tab] of [['skipMovies', 'gameplay'], ['fastForward', 'gameplay'], ['chooseHero', 'gameplay'], ['shinyOdds', 'gameplay'], ['language', 'gameplay'],
    ['open-setup-guide', 'gameplay'], ['battleSpeed', 'battles'], ['expAll', 'battles'], ['difficultyLevels', 'battles'], ['smartTrainers', 'battles'], ['randomizer', 'randomizer'],
    ['randomizerSeed', 'randomizer'], ['randomizer-apply', 'randomizer'], ['battleRules', 'generations'], ['mechanics-panel', 'generations'], ['pbr-row', 'generations'],
    ['usum-row', 'generations'], ['coop', 'coop'], ['coopPads', 'coop']]) assert.deepEqual(where(id), [tab], id);
  const ui = await renderer(state());
  const { elements } = ui;
  await ui.click('settings-cog');
  await ui.click('tab-randomizer');
  assert.equal(elements.get('pane-randomizer').hidden, false);
  assert.equal(elements.get('pane-gameplay').hidden, true);
  assert.equal(elements.get('tab-randomizer')['aria-selected'], 'true');
  // Online's split-screen button opens the Co-op tab
  ui.window.coloOpenSplitSettings();
  assert.equal(elements.get('pane-coop').hidden, false);
  assert.equal(elements.get('pane-randomizer').hidden, true);
});

test('new settings clear individually on first view and only lose their highlight when scrolled away', async () => {
  let intersect;
  const observed = new Set();
  class IntersectionObserver {
    constructor(callback) { intersect = callback; }
    observe(row) { observed.add(row); }
    unobserve(row) { observed.delete(row); }
  }
  const ui = await renderer(state(), null, undefined, { IntersectionObserver });
  const dot = id => ui.elements.get(id).classList.contains('has-new-settings');
  const rowFor = id => {
    const row = ui.run("document.createElement('label')");
    row.parentElement = ui.elements.get('pane-battles');
    row.closest = () => row.parentElement;
    ui.elements.get(id).closest = () => row;
    return row;
  };
  const smart = rowFor('smartTrainers'), exp = rowFor('expAll');
  const view = (target, ratio) => intersect([{ target, intersectionRatio: ratio, isIntersecting: ratio > 0 }]);
  assert.equal(dot('settings-cog'), false);
  ui.run("watchNewSettings(['smartTrainers', 'expAll'])");
  assert.ok(dot('settings-cog') && dot('tab-battles') && !dot('tab-gameplay'));
  await ui.click('settings-cog');
  await ui.click('tab-battles');
  view(smart, 0.1);
  ui.elements.get('mac-tools-help').showModal();
  view(smart, 1);
  assert.deepEqual(ui.calls, []);
  ui.elements.get('mac-tools-help').close();
  view(smart, 0.5);
  assert.ok(dot('settings-cog') && dot('tab-battles'));
  assert.ok(smart.classList.contains('new-setting'));
  view(smart, 1);
  view(smart, 0);
  assert.ok(!observed.has(smart) && !smart.classList.contains('new-setting'));
  view(exp, 1);
  await ui.refresh();
  assert.ok(!dot('settings-cog') && !dot('tab-battles'));
  assert.deepEqual(ui.calls, [['markSettingSeen', 'smartTrainers'], ['markSettingSeen', 'expAll']]);
});

test('searching Settings leaves the tabs, and Escape brings back the tab it was on', async () => {
  const ui = await renderer(state());
  const { elements } = ui;
  await ui.click('settings-cog');
  await ui.click('tab-battles');
  const search = elements.get('settings-search');
  search.value = 'nothing like this';
  search.dispatch('input');
  assert.equal(elements.get('settings-panes').classList.contains('searching'), true);
  assert.equal(elements.get('settings-search-empty').hidden, false);
  assert.equal(elements.get('tab-battles')['aria-selected'], 'false');
  const keys = { key: 'Escape', preventDefault() { this.prevented = true; }, stopPropagation() {} };
  search.dispatch('keydown', keys);
  assert.equal(keys.prevented, true);
  assert.equal(search.value, '');
  assert.equal(elements.get('settings-panes').classList.contains('searching'), false);
  assert.equal(elements.get('settings-search-empty').hidden, true);
  assert.equal(elements.get('pane-battles').hidden, false);
  assert.equal(elements.get('tab-battles')['aria-selected'], 'true');
  // emptying the box does the same
  search.value = 'speed';
  search.dispatch('input');
  search.value = '';
  search.dispatch('input');
  assert.equal(elements.get('settings-panes').classList.contains('searching'), false);
  assert.equal(elements.get('pane-battles').hidden, false);
});

test('controller buttons open settings, step through its tabs, go back and pause while the game runs', async () => {
  const view = await renderer(state());
  const { elements, gamepad } = view;
  const tabs = ['gameplay', 'battles', 'randomizer', 'generations', 'coop', 'display', 'graphics', 'sound', 'controls', 'gba', 'manage', 'launcher'];
  const shown = () => tabs.filter(name => !elements.get(`pane-${name}`).hidden);
  assert.equal(gamepad.paused(), false);
  gamepad.actions.menu();
  assert.equal(elements.get('page-settings').hidden, false);
  assert.equal(elements.get('page-home').hidden, true);
  assert.deepEqual(shown(), ['gameplay']);
  gamepad.actions.previous();
  assert.deepEqual(shown(), ['gameplay']);
  gamepad.actions.next();
  assert.deepEqual(shown(), ['battles']);
  for (let i = 0; i < 12; i++) gamepad.actions.next();
  assert.deepEqual(shown(), ['launcher']);
  assert.equal(elements.get('tab-launcher')['aria-selected'], 'true');
  assert.equal(elements.get('tab-gameplay')['aria-selected'], 'false');
  gamepad.actions.previous();
  assert.deepEqual(shown(), ['manage']);
  gamepad.actions.back();
  assert.equal(elements.get('page-settings').hidden, true);
  assert.equal(elements.get('page-home').hidden, false);
  // Settings reopens on the tab it closed on.
  gamepad.actions.menu();
  assert.deepEqual(shown(), ['manage']);
  await view.click('tab-controls');
  assert.deepEqual(shown(), ['controls']);
  gamepad.actions.menu();
  assert.equal(elements.get('page-settings').hidden, true);
  // Away from Settings, LB and RB step through the launcher's tabs.
  gamepad.actions.next();
  assert.equal(elements.get('page-saves').hidden, false);
  gamepad.actions.back();
  assert.equal(elements.get('page-home').hidden, false);
  gamepad.actions.view();
  assert.equal(elements.get('activity-log').hidden, false);
  gamepad.actions.back();
  assert.equal(elements.get('activity-log').hidden, true);
  await view.emitActivity({ label: 'Play Pokémon Colosseum', startedAt: Date.now() });
  assert.equal(gamepad.paused(), true);
});

test('a controller the launcher cannot see still gets its buttons changed, from the list in the row', async () => {
  const ui = await renderer();
  await ui.click('settings-cog');
  await ui.click('tab-controls');
  const choose = async (id, add, pad) => {
    ui.run(`bindingMode = 'controller'; startCapture(${JSON.stringify(id)}, ${add})`);
    const row = ui.elements.get('binding-list').replaced[ui.run(`ColoBindings.CONTROLS.findIndex(control => control.id === ${JSON.stringify(id)})`)];
    const keys = row.children[1];
    assert.equal(keys.textContent, 'No controller seen yet: press a button on it…');
    const list = keys.children.find(child => child.className === 'pad-choice');
    assert.deepEqual(list.children.map(option => option.value), ['', ...require('../src/bindings').PAD_BUTTONS.map(button => button.id)]);
    list.value = pad;
    list.dispatch('change');
    await new Promise(setImmediate);
  };
  await choose('A', false, 'PAD_B');
  assert.match(ui.elements.get('binding-note').textContent, /pick the button from the list/);
  await choose('B', false, 'PAD_A');
  assert.equal(ui.run('capture'), null);
  assert.deepEqual({ ...ui.calls.at(-1)[1].padBindings }, { A: ['PAD_B'], B: ['PAD_A'] });
  await choose('A', true, 'PAD_LB');
  assert.deepEqual([...ui.calls.at(-1)[1].padBindings.A], ['PAD_B', 'PAD_LB']);
});

test('the stick rows show the sticks in controller mode, lit while a stick is pushed their way', async () => {
  const ui = await renderer();
  await ui.click('settings-cog');
  await ui.click('tab-controls');
  ui.run(`globalThis.testPad = { index: 0, mapping: 'standard', axes: [0, 0, 0, 0], buttons: [] }; navigator.getGamepads = () => [testPad];`);
  const frames = async () => { for (let i = 0; i < 4; i++) await new Promise(setImmediate); };
  const keysOf = id => ui.elements.get('binding-list').replaced[ui.run(`ColoBindings.CONTROLS.findIndex(control => control.id === ${JSON.stringify(id)})`)].children[1];
  const chip = id => keysOf(id).replaced?.find(item => item.className === 'binding-fixed');
  // the keyboard's rows: keys, no sticks
  ui.run('renderBindings()');
  assert.equal(chip('STICK_UP'), undefined);
  ui.run(`bindingMode = 'controller'; $('binding-note').textContent = bindingNote(); renderBindings()`);
  assert.match(ui.elements.get('binding-note').textContent, /left stick always moves and the right stick is the C-Stick: they light up below as you move them/);
  assert.equal(chip('STICK_UP').textContent, 'Left stick');
  assert.equal(chip('CSTICK_LEFT').textContent, 'Right stick');
  assert.match(chip('STICK_UP').title, /can't be changed/);
  assert.equal(chip('A'), undefined);
  assert.notEqual(keysOf('STICK_UP').textContent, 'None');
  const lit = () => ['STICK_UP', 'STICK_DOWN', 'STICK_LEFT', 'STICK_RIGHT', 'CSTICK_UP', 'CSTICK_DOWN', 'CSTICK_LEFT', 'CSTICK_RIGHT'].filter(id => chip(id).classList.contains('pushed'));
  await frames();
  assert.deepEqual(lit(), []);
  ui.run('testPad.axes = [0, -0.9, 0.8, 0]');
  await frames();
  assert.deepEqual(lit(), ['STICK_UP', 'CSTICK_RIGHT']);
  ui.run('testPad.axes = [0, 0, 0, 0]');
  await frames();
  assert.deepEqual(lit(), []);
  // a button added to a stick's direction shows after the stick
  ui.run(`padBindings = { STICK_UP: ['PAD_DPUP'] }; renderBindings()`);
  assert.deepEqual(keysOf('STICK_UP').replaced.map(item => item.textContent), ['Left stick', 'D-pad up']);
  // no controller seen: nothing polled or lit
  ui.run('navigator.getGamepads = () => []; testPad.axes = [0, -1, 0, 0]');
  await frames();
  assert.deepEqual(lit(), []);
});

test('the tabs show one page at a time and mark it', async () => {
  const ui = await renderer();
  const sections = ['page-home', 'page-saves', 'changelog', 'page-settings'];
  const visible = () => sections.filter(id => !ui.elements.get(id).hidden);
  assert.deepEqual(visible(), ['page-home']);
  for (const [nav, section] of [['nav-saves', 'page-saves'], ['open-changelog', 'changelog'], ['settings-cog', 'page-settings'], ['nav-play', 'page-home']]) {
    await ui.click(nav);
    assert.deepEqual(visible(), [section]);
    assert.equal(ui.elements.get(nav).classList.contains('active'), true);
    assert.equal(ui.elements.get(nav)['aria-current'], 'page');
  }
  assert.equal(ui.elements.get('settings-cog').classList.contains('active'), false);
});

test('the launcher update channel is listed, saved with the others, and hidden for the portable launcher', async () => {
  const data = state(), ui = await renderer(data);
  await ui.click('settings-cog');
  await ui.click('tab-launcher');
  await new Promise(setImmediate);
  assert.equal(Boolean(ui.elements.get('update-channel-field').hidden), false);
  ui.elements.get('updateChannel').value = 'beta';
  ui.elements.get('updateChannel').dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.calls.at(-1)[1].updateChannel, 'beta');
  const portable = state();
  portable.portable = true;
  assert.equal((await renderer(portable)).elements.get('update-channel-field').hidden, true);
});

test('a chosen game source shows under Play and on Manage game, and can be set back', async () => {
  const data = state();
  data.gameSource = { override: { port: { repository: 'https://example.invalid/fork.git', ref: 'fix' }, decomp: null }, version: 'custom abc1234' };
  const ui = await renderer(data);
  assert.equal(ui.elements.get('play-source').hidden, false);
  assert.match(ui.elements.get('play-source-detail').textContent, /fix · abc1234/);
  assert.equal(ui.elements.get('source-port-repository').value, 'https://example.invalid/fork.git');
  assert.match(ui.elements.get('game-source-note').textContent, /Building from custom abc1234/);
  await ui.click('reset-game-source');
  assert.deepEqual(ui.calls.at(-1), ['setGameSource', null]);
  assert.equal((await renderer()).elements.get('play-source').hidden, true);
});

test('the Renderer list is saved with the others, Vulkan by default', async () => {
  const data = state();
  data.platform = port.platformInfo('linux');
  data.config.settings = port.normalizeSettings({}, 'linux');
  const ui = await renderer(data);
  assert.equal(ui.elements.get('renderer-field').hidden, false);
  assert.equal(ui.elements.get('renderer').value, 'vulkan');
  ui.elements.get('renderer').value = 'opengl';
  ui.elements.get('renderer').dispatch('change');
  await new Promise(setImmediate);
  assert.equal(ui.calls.at(-1)[1].renderer, 'opengl');
});

test('Apple Silicon offers Metal, as its default, and says why; other systems do not list it', async () => {
  const mac = state();
  mac.platform = port.platformInfo('darwin', 'arm64');
  mac.config.settings = port.normalizeSettings({}, 'darwin', 'arm64');
  const ui = await renderer(mac);
  assert.equal(ui.elements.get('metal-renderer').hidden, false);
  assert.equal(ui.elements.get('renderer').value, 'metal');
  assert.match(ui.elements.get('renderer-note').textContent, /Metal/);
  const linux = state();
  linux.platform = port.platformInfo('linux');
  linux.config.settings = port.normalizeSettings({}, 'linux');
  const other = await renderer(linux);
  assert.equal(other.elements.get('metal-renderer').hidden, true);
  assert.doesNotMatch(other.elements.get('renderer-note').textContent, /Metal/);
  const intel = state();
  intel.platform = port.platformInfo('darwin', 'x64');
  intel.config.settings = port.normalizeSettings({}, 'darwin', 'x64');
  const intelUi = await renderer(intel);
  assert.equal(intelUi.elements.get('metal-renderer').hidden, true);
  assert.equal(intelUi.elements.get('renderer').value, 'vulkan');
});

test('setup says where the build tools download, which is not the install location', async () => {
  const folder = 'C:\\Users\\Player\\AppData\\Roaming\\colosseum-launcher\\build-tools';
  // Windows, as in the report: the note must not depend on the computer running the test (a Mac without Apple's tools says that instead)
  const fresh = { ...state(), platform: port.platformInfo('win32'), repoReady: false, binaryReady: false, tools: { ready: false }, toolsFolder: folder,
    config: { ...state().config, completedSetup: false } };
  const ui = await renderer(fresh);
  assert.equal(ui.elements.get('tool-location-note').textContent,
    `Build tools (a few GB) download to ${folder}, not to the install location.`);
  for (const portableFolder of ['Orre-Launcher-Portable', 'Colosseum-Launcher-Portable']) {
    const portable = await renderer({ ...fresh, portable: true, portableFolder });
    assert.ok(portable.elements.get('tool-location-note').textContent.includes(`${portableFolder} folder`));
  }
});

test('Manage game offers Remove build tools on Windows once the game is built, and nowhere else', async () => {
  const windows = { ...state(), platform: port.platformInfo('win32') };
  const ui = await renderer(windows);
  assert.equal(ui.elements.get('build-tools-row').hidden, false);
  assert.match(ui.elements.get('build-tools-note').textContent, /plays without them/);
  await ui.click('remove-build-tools');
  assert.ok(ui.calls.includes('removeBuildTools'));
  for (const patch of [{ tools: { ready: false, mode: 'missing' } }, { binaryReady: false }, { active: { label: 'Build Pokémon Colosseum' } }]) {
    const busy = await renderer({ ...windows, ...patch });
    assert.equal(busy.elements.get('remove-build-tools').disabled, true);
  }
  const removed = await renderer({ ...windows, tools: { ready: false, mode: 'missing' } });
  assert.match(removed.elements.get('build-tools-note').textContent, /^Not downloaded/);
  const own = await renderer({ ...windows, tools: { ready: true, mode: 'own' } });
  assert.equal(own.elements.get('build-tools-row').hidden, true);
  for (const id of ['linux', 'darwin']) {
    const other = await renderer({ ...state(), platform: port.platformInfo(id) });
    assert.equal(other.elements.get('build-tools-row').hidden, true);
  }
});

test('the window button maximizes and restores the launcher, and F11 switches full screen', async () => {
  const ui = await renderer();
  const button = ui.elements.get('window-maximize');
  assert.equal(button['data-state'], 'normal');
  await ui.click('window-maximize');
  assert.deepEqual(ui.calls.filter(call => call === 'toggleMaximize'), ['toggleMaximize']);
  assert.equal(button['data-state'], 'maximized');
  assert.equal(button['aria-label'], 'Restore down');
  await ui.click('window-maximize');
  assert.equal(button['data-state'], 'normal');
  assert.equal(button['aria-label'], 'Maximize window');
  assert.ok(!ui.calls.includes('toggleFullScreen'));
  const press = key => {
    const event = { key, defaultPrevented: false, preventDefault() { this.defaultPrevented = true; } };
    for (const callback of ui.listeners.window.keydown) callback(event);
    return event;
  };
  assert.equal(press('a').defaultPrevented, false);
  assert.equal(press('F11').defaultPrevented, true);
  await new Promise(setImmediate);
  assert.ok(ui.calls.includes('toggleFullScreen'));
  assert.equal(button['data-state'], 'fullscreen');
  assert.equal(button['aria-label'], 'Exit full screen');
});

test('choosing XD on the Play page names it, asks for its disc, and hides what only Colosseum has', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(data);
  const off = id => ui.elements.get(id).classList.contains('feature-off');
  assert.equal(ui.elements.get('home-title').textContent, 'Pokémon Colosseum');
  assert.equal(ui.elements.get('game-colosseum')['aria-pressed'], 'true');
  assert.deepEqual(['nav-pokedex', 'nav-jukebox', 'nav-online', 'tab-gba', 'promptPad-field'].filter(off), []);
  await ui.click('game-xd');
  assert.deepEqual(ui.calls.filter(call => call[0] === 'selectGame'), [['selectGame', 'xd']]);
  assert.equal(ui.elements.get('game-xd')['aria-pressed'], 'true');
  assert.equal(ui.elements.get('game-colosseum')['aria-pressed'], 'false');
  assert.equal(ui.elements.get('home-title').textContent, 'Pokémon XD: Gale of Darkness');
  assert.match(ui.elements.get('setup-disc-description').textContent, /North American Pokémon XD: Gale of Darkness disc \(GXXE01\)/);
  assert.equal(off('texture-info'), false, 'XD has its own HD texture pack');
  assert.equal(off('tab-gba'), false, 'XD trades with a GBA too');
  assert.match(ui.elements.get('gba-intro').textContent, /Trade Center/);
  assert.deepEqual(['nav-pokedex', 'nav-jukebox'].filter(off), [], 'XD\'s Pokédex and Jukebox read its own disc');
  assert.equal(off('promptPad-field'), false, 'XD has quick moves');
  assert.equal(ui.elements.get('choose-starters-title').textContent, 'Choose starter', 'XD\'s starter is one Eevee');
  // the randomizer, as XD has it: one Eevee, its trades and Mt. Battle's gifts, and no packs' own Pokémon
  assert.equal(ui.elements.get('randomizer-starters-title').textContent, 'Starter');
  assert.match(ui.elements.get('randomizer-starters-note').textContent, /instead of Eevee/);
  assert.match(ui.elements.get('randomizer-gifts-note').textContent, /Chikorita, Cyndaquil and Totodile/);
  assert.equal(ui.elements.get('randomizer-packs-row').hidden, true);
  assert.equal(off('nav-online'), false, 'XD has online battles');
  assert.equal(off('dolphin-save-drop'), false, 'XD saves go to and from Dolphin too');
  // the renderer's, display and input settings stay
  assert.equal(off('renderer-field'), false);
  await ui.click('game-colosseum');
  assert.equal(off('nav-online'), false);
  assert.equal(ui.elements.get('randomizer-packs-row').hidden, false);
});

// The Play page's two games: the art split by a diagonal (style.css #game-art), the chosen game's side the larger.
test('the split follows the chosen game: the line moves at once, and a failure puts it back', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(data);
  const art = ui.elements.get('game-art'), pressed = id => ui.elements.get(`game-${id}`)['aria-pressed'];
  assert.equal(art.dataset.active, 'colosseum');
  assert.deepEqual([pressed('colosseum'), pressed('xd')], ['true', 'false']);
  // the line moves before the launcher has switched
  let finish;
  ui.window.colo.selectGame = id => new Promise(resolve => { finish = () => { data.currentGame = games.summary(id); resolve(data); }; });
  ui.elements.get('game-xd').click();
  assert.equal(art.dataset.active, 'xd');
  assert.deepEqual([pressed('colosseum'), pressed('xd')], ['false', 'true']);
  // a refresh meanwhile doesn't move it back
  await ui.refresh();
  assert.equal(art.dataset.active, 'xd');
  finish();
  await new Promise(setImmediate); await new Promise(setImmediate);
  assert.equal(art.dataset.active, 'xd');
  assert.equal(ui.elements.get('home-title').textContent, 'Pokémon XD: Gale of Darkness');
  // a game that couldn't be chosen: the line goes back to the one that is
  ui.window.colo.selectGame = async () => { throw new Error('Wait for the current task to finish.'); };
  await ui.click('game-colosseum');
  await new Promise(setImmediate);
  assert.equal(art.dataset.active, 'xd');
  assert.deepEqual([pressed('colosseum'), pressed('xd')], ['false', 'true']);
  assert.match(ui.elements.get('message-text').textContent, /Wait for the current task/);
});

test('clicking the other game\'s side of the art chooses it, on the Play page only, and not while a task runs', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(data);
  const chosen = () => ui.calls.filter(call => call[0] === 'selectGame').map(call => call[1]);
  // the chosen side does nothing
  await ui.click('game-art-colosseum');
  assert.deepEqual(chosen(), []);
  // nor the other while another page shows
  await ui.click('nav-saves');
  await ui.click('game-art-xd');
  assert.deepEqual(chosen(), []);
  await ui.click('nav-play');
  await ui.click('game-art-xd');
  assert.deepEqual(chosen(), ['xd']);
  assert.equal(ui.elements.get('game-art').dataset.active, 'xd');
  // a task running: the buttons and the art are locked
  data.active = { label: 'Update game', startedAt: Date.now() };
  await ui.refresh();
  assert.equal(ui.elements.get('game-colosseum').disabled, true);
  assert.equal(ui.elements.get('game-art').classList.contains('locked'), true);
  await ui.click('game-art-colosseum');
  assert.deepEqual(chosen(), ['xd']);
  data.active = null;
  await ui.refresh();
  assert.equal(ui.elements.get('game-art').classList.contains('locked'), false);
  await ui.click('game-art-colosseum');
  assert.deepEqual(chosen(), ['xd', 'colosseum']);
});

test('a controller\'s X switches between the games on the Play page', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(data);
  const chosen = () => ui.calls.filter(call => call[0] === 'selectGame').map(call => call[1]);
  ui.gamepad.actions.alternate();
  await new Promise(setImmediate); await new Promise(setImmediate);
  assert.deepEqual(chosen(), ['xd']);
  ui.gamepad.actions.alternate();
  await new Promise(setImmediate); await new Promise(setImmediate);
  assert.deepEqual(chosen(), ['xd', 'colosseum']);
  // elsewhere it does nothing
  await ui.click('settings-cog');
  ui.gamepad.actions.alternate();
  await new Promise(setImmediate);
  assert.deepEqual(chosen(), ['xd', 'colosseum']);
});

test('XD\'s later generations explain where they come from, and need Colosseum\'s disc', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), teamDiscReady: true, game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(data);
  const text = id => ui.elements.get(id).textContent, off = id => ui.elements.get(id).classList.contains('feature-off');
  assert.equal(text('battle-rules-gen3'), 'Colosseum (Gen 3)');
  assert.equal(text('battle-rules-note'), 'Colosseum\'s own battle rules. Online battles use the room\'s rules.');
  assert.match(text('generation4-note'), /Their models come from your choice under Pokémon models; until one is made, each is a Substitute doll\./);
  assert.equal(ui.elements.get('generations-disc-note').hidden, true);
  assert.equal(off('pbr-row'), false);
  data.teamDiscReady = false;
  await ui.click('game-xd');
  assert.equal(off('pbr-row'), false, 'Battle Revolution assets for XD\'s Gen 4 Pokémon too');
  assert.equal(text('battle-rules-gen3'), 'XD (Gen 3)');
  assert.equal(text('battle-rules-note'), 'XD\'s own battle rules. XD\'s online battles use Gen 3 rules for now.');
  assert.match(text('generation4-note'), /The randomizer can choose them\. Their models come from your choice under Pokémon models/);
  assert.equal(ui.elements.get('generations-disc-note').hidden, false);
  assert.match(text('generations-disc-note'), /made from your Pokémon Colosseum disc/);
  data.teamDiscReady = true;
  await ui.refresh();
  assert.equal(ui.elements.get('generations-disc-note').hidden, true);
});

// Each game's logo from its disc (main.js gameLogos) at the top of its side, in place of its name.
test('a game\'s logo shows in place of its name once read, and a game without one keeps its name', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  data.config = { ...data.config, game: 'colosseum', rom: '/discs/colosseum.iso', games: { xd: { rom: '' } } };
  const ui = await renderer(data);
  const asked = [];
  ui.window.colo.gameLogos = async () => { asked.push(true); return { colosseum: 'data:image/png;base64,AAAA', xd: null }; };
  const shows = id => ({ logo: ui.elements.get(`game-${id}`).classList.contains('has-logo'), hidden: ui.elements.get(`game-logo-${id}`).hidden,
    src: ui.elements.get(`game-logo-${id}`).src || null });
  // no logo until the launcher has read one
  assert.deepEqual(shows('colosseum'), { logo: false, hidden: true, src: null});
  await ui.refresh();
  await new Promise(setImmediate);
  assert.equal(asked.length, 1);
  assert.deepEqual(shows('colosseum'), { logo: true, hidden: false, src: 'data:image/png;base64,AAAA'});
  assert.deepEqual(shows('xd'), { logo: false, hidden: true, src: null});
  // the same discs: not asked again
  await ui.refresh();
  await new Promise(setImmediate);
  assert.equal(asked.length, 1);
  // XD's disc chosen: asked again, and its logo shows
  ui.window.colo.gameLogos = async () => { asked.push(true); return { colosseum: 'data:image/png;base64,AAAA', xd: 'data:image/png;base64,BBBB' }; };
  data.config = { ...data.config, games: { xd: { rom: '/discs/xd.iso' } } };
  await ui.refresh();
  await new Promise(setImmediate);
  assert.equal(asked.length, 2);
  assert.equal(shows('xd').logo, true);
  assert.equal(shows('xd').src, 'data:image/png;base64,BBBB');
  // a disc gone or unreadable: its name again
  ui.window.colo.gameLogos = async () => ({ colosseum: null, xd: 'javascript:alert(1)' });
  data.config = { ...data.config, rom: '' };
  await ui.refresh();
  await new Promise(setImmediate);
  assert.deepEqual([shows('colosseum').logo, shows('xd').logo], [false, false]);
  assert.equal(shows('xd').src, null);
  // the buttons keep their names for screen readers, and the logos add none of their own
  const html = fs.readFileSync(path.resolve(__dirname, '../src/index.html'), 'utf8');
  assert.match(html, /id="game-colosseum"[^>]*aria-label="Pokémon Colosseum"/);
  assert.match(html, /id="game-xd"[^>]*aria-label="Pokémon XD: Gale of Darkness"/);
  assert.match(html, /<img id="game-logo-xd" class="game-tab-logo" alt="" hidden>/);
});

test('ready to play, the headline\'s game name is left to the logo above, for screen readers only', async () => {
  const ready = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(ready);
  assert.equal(ui.elements.get('home-title').classList.contains('visually-hidden'), true);
  assert.equal(ui.elements.get('home-title').textContent, 'Pokémon Colosseum');
  const setup = await renderer({ ...state(), repoReady: false, binaryReady: false, config: { ...state().config, completedSetup: false } });
  assert.equal(setup.elements.get('home-title').classList.contains('visually-hidden'), false);
  assert.equal(setup.elements.get('home-title').textContent, 'Set up your game');
});

// The Play page's logos (play-stage.js) as laid out in a window of 1080x760: each element's box follows the places the
// renderer gives it, and its tweens are recorded.
function stageWindow(ui) {
  const animations = [], el = id => ui.elements.get(id), vars = new Map();
  const box = (left, top, width, height) => ({ left, top, width, height, right: left + width, bottom: top + height });
  const at = (id, name) => parseFloat(vars.get(id)?.[name]) || 0;
  for (const [id, node] of ui.elements) {
    node.style = { setProperty(name, value) { vars.set(id, { ...vars.get(id), [name]: value }); } };
    node.animate = (frames, timing) => { const animation = { id, frames, timing, playState: 'running', currentTime: 0,
      effect: { getComputedTiming: () => ({ progress: 0 }) }, cancel() { this.playState = 'idle'; } }; animations.push(animation); return animation; };
  }
  const chosen = () => el('game-art').dataset.active, panel = () => el('page-home').classList.contains('has-panel');
  const rects = {
    shell: () => box(0, 0, 1080, 760), 'page-home': () => box(28, 129, 1024, 600), 'game-picker': () => box(0, 129, 1080, 0),
    'launch-panel': () => panel() ? box(chosen() === 'xd' ? 418 : 42, 623, 620, 89) : box(250, 616, 580, 96),
    'setup-flow': () => panel() ? box(chosen() === 'xd' ? 418 : 28, 349, 634, 250) : box(0, 0, 0, 0),
    'home-headline': () => box(28 + at('home-headline', '--x') - 70, 129 + (panel() ? 230 : at('home-headline', '--top')), 140, 24),
    'add-to-steam': () => box(0, 0, 0, 0)
  };
  for (const id of ['colosseum', 'xd']) {
    const w = () => at(`game-${id}`, '--w'), x = () => at(`game-${id}`, '--x'), y = () => 129 + at(`game-${id}`, '--y');
    rects[`game-mark-${id}`] = () => box(x() - w() / 2, y(), w(), w() / 2.4);
    rects[`game-state-${id}`] = () => box(x() - 45, y() + w() / 2.4 + 6, 90, 24);
  }
  for (const [id, rect] of Object.entries(rects)) el(id).getBoundingClientRect = rect;
  el('page-home').parentElement = { getBoundingClientRect: () => box(0, 105, 1080, 619), scrollTop: 0 };
  el('home-headline').offsetHeight = 24;
  ui.window.getComputedStyle = () => ({ paddingTop: panel() ? '108px' : '0px' });
  return { animations, vars: id => vars.get(id) || {}, width: id => at(`game-${id}`, '--w'), top: id => at(`game-${id}`, '--y') };
}

test('the Play page knows when a panel is over the art: setting up has one, ready to play has none', async () => {
  const ready = await renderer({ ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } });
  assert.equal(ready.elements.get('page-home').classList.contains('has-panel'), false);
  assert.equal(ready.elements.get('page-home').classList.contains('ready-mode'), true);
  const setup = await renderer({ ...state(), repoReady: false, binaryReady: false, config: { ...state().config, completedSetup: false } });
  assert.equal(setup.elements.get('page-home').classList.contains('has-panel'), true);
  assert.equal(setup.elements.get('setup-flow').hidden, false);
  // the logos are placed once the page can be measured, and shown only then
  assert.equal(setup.elements.get('page-home').classList.contains('stage-placed'), false);
  stageWindow(setup);
  await setup.refresh();
  assert.equal(setup.elements.get('page-home').classList.contains('stage-placed'), true);
});

test('ready to play, both logos are large and centred; a panel puts the chosen one small at the top', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(data), stage = stageWindow(ui);
  await ui.refresh();
  assert.ok(stage.width('colosseum') > 400 && stage.width('xd') > 240, `${stage.width('colosseum')} and ${stage.width('xd')} wide`);
  assert.ok(stage.top('colosseum') > 100, 'the chosen logo is down in the middle');
  assert.ok(Number.parseFloat(stage.vars('home-headline')['--top']) > stage.top('colosseum'), 'with the headline under it');
  Object.assign(data, { repoReady: false, binaryReady: false, config: { ...data.config, completedSetup: false } });
  await ui.refresh();
  assert.ok(stage.top('colosseum') < 10 && stage.width('colosseum') < 200, 'setting up, it is small at the top');
  assert.ok(stage.width('xd') > 240, 'the other game\'s stays large');
});

test('switching games tweens the logos, their Switch and the headline with the line\'s time and easing', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(data), stage = stageWindow(ui);
  await ui.refresh();
  const before = { colosseum: stage.width('colosseum'), xd: stage.width('xd') };
  await ui.click('game-xd');
  const moved = new Set(stage.animations.map(animation => animation.id));
  for (const id of ['game-mark-colosseum', 'game-mark-xd', 'game-state-colosseum', 'game-state-xd', 'home-headline']) assert.ok(moved.has(id), `${id} tweens`);
  // XD's logo grows into the middle and Colosseum's shrinks into its strip: each starts at its old size
  assert.ok(stage.width('xd') > before.xd && stage.width('colosseum') < before.colosseum);
  const grow = stage.animations.find(animation => animation.id === 'game-mark-xd');
  const scale = Number(/scale\(([\d.]+)\)/.exec(grow.frames[0].transform)[1]);
  assert.ok(Math.abs(scale - before.xd / stage.width('xd')) < 0.01, `XD's logo starts at ${scale} of its new size`);
  assert.equal(grow.frames[1].transform, 'none');
  // the Switch and the headline slide without scaling
  assert.match(stage.animations.find(animation => animation.id === 'game-state-xd').frames[0].transform, /scale\(1\)$/);
  // the same time and easing as the line's transition in style.css
  const css = fs.readFileSync(path.resolve(__dirname, '../src/style.css'), 'utf8');
  const tween = /--tween: (\.\d+)s (cubic-bezier\([^)]+\))/.exec(css);
  for (const animation of stage.animations) assert.deepEqual({ ...animation.timing }, { duration: Number(tween[1]) * 1000, easing: tween[2] });
  assert.match(css, /\.shell \{[^}]*transition: --split var\(--tween\)/);
});

test('setup finishing tweens the chosen logo down to the middle; reduced motion puts everything in place at once', async () => {
  const data = { ...state(), repoReady: false, binaryReady: false, config: { ...state().config, completedSetup: false } };
  const ui = await renderer(data), stage = stageWindow(ui);
  await ui.refresh();
  const top = stage.top('colosseum');
  Object.assign(data, { repoReady: true, binaryReady: true, config: { ...data.config, completedSetup: true }, game: { ...data.game, needsUpdate: false } });
  await ui.refresh();
  assert.equal(ui.elements.get('page-home').classList.contains('has-panel'), false);
  assert.ok(stage.top('colosseum') > top);
  assert.ok(stage.animations.some(animation => animation.id === 'game-mark-colosseum' && /translate\(-?[\d.]+px, -\d/.test(animation.frames[0].transform)),
    'Colosseum\'s logo starts from up at the top');
  // reduced motion: switching moves nothing by tween
  ui.window.matchMedia = query => ({ matches: /prefers-reduced-motion: reduce/.test(query) });
  const count = stage.animations.length;
  await ui.click('game-xd');
  assert.equal(stage.animations.length, count);
  assert.ok(stage.width('xd') > stage.width('colosseum'), 'XD\'s logo is large at once');
});

test('a panel coming in the middle of a switch keeps to the switch\'s time, as the line does', async () => {
  const data = { ...state(), currentGame: games.summary('colosseum'), game: { ...state().game, needsUpdate: false } };
  const ui = await renderer(data), stage = stageWindow(ui);
  await ui.refresh();
  // XD isn't set up: the launcher answers the switch with its setup steps, 300 ms into the tween
  ui.window.colo.selectGame = async id => { data.currentGame = games.summary(id); Object.assign(data, { repoReady: false, binaryReady: false });
    for (const animation of stage.animations) { animation.currentTime = 300; animation.effect.getComputedTiming = () => ({ progress: 0.4 }); } return data; };
  await ui.click('game-xd');
  await new Promise(setImmediate);
  assert.equal(ui.elements.get('page-home').classList.contains('has-panel'), true);
  const carried = stage.animations.filter(animation => animation.playState === 'running');
  assert.ok(carried.some(animation => animation.id === 'game-mark-xd'));
  for (const animation of carried) assert.equal(animation.currentTime, 300, `${animation.id} carries on from 300 ms`);
});

test('a change on the game\'s Settings screen shows in Settings while the game runs', async () => {
  const data = state();
  const ui = await renderer(data);
  assert.equal(ui.elements.get('volumeMusic').value, '100');
  data.config = { ...data.config, settings: { ...data.config.settings, volumeMusic: 60, msaa: 4 } };
  await ui.emitSettingsChanged();
  assert.equal(ui.elements.get('volumeMusic').value, '60');
  assert.equal(ui.elements.get('volumeMusic-value').textContent, '60%');
  assert.equal(ui.elements.get('msaa').value, '4');
});

function memoryStorage(initial = {}) {
  const items = new Map(Object.entries(initial));
  return { items, getItem: key => items.has(key) ? items.get(key) : null, setItem: (key, value) => items.set(key, String(value)), removeItem: key => items.delete(key) };
}
const updateNotes = { releases: [{ version: '0.1.40', launcher: ['A launcher change.'], game: { version: 'newer', changes: ['A game change.'] } }], unseen: [], current: '0.1.39' };
const tick = async () => { for (let i = 0; i < 5; i++) await new Promise(setImmediate); };

test('Update ready offers the launcher and its game as one update, in the right order', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: false });
  data.appUpdate = { state: 'available', kind: 'auto', version: '0.1.40', message: 'Launcher 0.1.40 is out.' };
  const storage = memoryStorage();
  const ui = await renderer(data, null, updateNotes, { localStorage: storage });
  await tick();
  assert.equal(ui.elements.get('update-chip').hidden, false);
  assert.equal(ui.elements.get('update-chip-label').textContent, 'Update ready');
  // the card under it, once, with automatic updates off
  assert.equal(ui.elements.get('update-card').open, true);
  assert.equal(ui.elements.get('update-card-title').textContent, 'Launcher 0.1.40 and game newer');
  await ui.click('update-card-later');
  assert.equal(ui.elements.get('update-card').open, false);
  await ui.refresh();
  assert.equal(ui.elements.get('update-card').open, false, 'Later lasts until the launcher opens again');
  await ui.click('update-chip');
  assert.equal(ui.elements.get('update-modal').open, true);
  assert.equal(ui.elements.get('update-modal-title').textContent, 'Update the launcher and game');
  assert.equal(ui.elements.get('update-primary').textContent, 'Update now');
  await ui.click('update-primary');
  await tick();
  assert.ok(ui.calls.includes('downloadAppUpdate'));
  assert.deepEqual(JSON.parse(storage.getItem('colo.updateContinue')), { from: '0.1.39', to: '0.1.40', game: 'newer', laterGame: false });
  assert.equal(ui.elements.get('update-chip-label').textContent, 'Updating 0%');
  assert.equal(ui.elements.get('update-modal-eyebrow').textContent, 'UPDATING · STEP 1 OF 3');
  // downloaded: the launcher restarts into the new one by itself
  await ui.emitAppUpdate({ state: 'ready', kind: 'auto', version: '0.1.40', message: 'Launcher 0.1.40 downloaded.' });
  await tick();
  assert.ok(ui.calls.includes('installAppUpdate'));
});

test('the new launcher carries on with the game after the restart, then says it is up to date', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: false });
  data.game = { ...data.game, launcherVersion: '0.1.40' };
  data.appUpdate = { state: 'current', kind: 'auto', message: '' };
  const storage = memoryStorage({ 'colo.updateContinue': JSON.stringify({ from: '0.1.39', to: '0.1.40', game: 'newer', laterGame: false }) });
  const ui = await renderer(data, null, updateNotes, { localStorage: storage });
  await tick();
  assert.equal(storage.getItem('colo.updateContinue'), null);
  assert.ok(ui.calls.includes('updatePort'));
  assert.equal(ui.elements.get('update-modal').open, true);
  assert.equal(ui.elements.get('update-modal-title').textContent, 'You\'re up to date');
  assert.equal(ui.elements.get('update-chip').hidden, true);
});

test('a launcher update that didn\'t install says so instead of carrying on', async () => {
  const data = state();
  data.game = { ...data.game, needsUpdate: false };
  const storage = memoryStorage({ 'colo.updateContinue': JSON.stringify({ from: '0.1.39', to: '0.1.40', game: null, laterGame: true }) });
  const ui = await renderer(data, null, updateNotes, { localStorage: storage });
  await tick();
  assert.equal(ui.elements.get('update-modal-title').textContent, 'The update didn\'t finish');
  assert.match(ui.elements.get('update-modal-lead').textContent, /Launcher 0\.1\.40 didn't install/);
  assert.equal(ui.calls.includes('updatePort'), false);
});

test('a game update alone is one step, with no restart', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: false });
  data.appUpdate = { state: 'current', kind: 'auto', message: '' };
  const ui = await renderer(data, null, updateNotes, { localStorage: memoryStorage() });
  await tick();
  await ui.click('update-card-now');
  await tick();
  assert.ok(ui.calls.includes('updatePort'));
  assert.equal(ui.calls.includes('downloadAppUpdate'), false);
  assert.equal(ui.elements.get('update-modal-title').textContent, 'You\'re up to date');
});

test('with automatic updates off, Play asks first; playing the old game asks no more until the next launch', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: false });
  data.appUpdate = { state: 'current', kind: 'auto', message: '' };
  const ui = await renderer(data, null, updateNotes, { localStorage: memoryStorage() });
  await tick();
  ui.calls.length = 0;
  await ui.click('play');
  assert.equal(ui.elements.get('update-modal').open, true);
  assert.equal(ui.elements.get('update-modal-title').textContent, 'A game update is ready');
  assert.equal(ui.elements.get('update-secondary').textContent, 'Play older');
  assert.equal(ui.elements.get('update-primary').textContent, 'Update and play');
  assert.equal(ui.calls.includes('launchGame'), false);
  await ui.click('update-secondary');
  await tick();
  assert.equal(ui.elements.get('update-modal').open, false);
  assert.deepEqual(ui.calls.filter(call => call === 'launchGame'), ['launchGame']);
  await ui.click('play');
  await tick();
  assert.equal(ui.elements.get('update-modal').open, false, 'asked once a launch');
  assert.deepEqual(ui.calls.filter(call => call === 'launchGame'), ['launchGame', 'launchGame']);
});

test('the window\'s Update automatically box turns the setting on', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: false });
  data.appUpdate = { state: 'current', kind: 'auto', message: '' };
  const ui = await renderer(data, null, updateNotes, { localStorage: memoryStorage() });
  await tick();
  await ui.click('play');
  ui.elements.get('update-auto').checked = true;
  await ui.click('update-primary');
  await tick();
  const saved = ui.calls.find(call => Array.isArray(call) && call[0] === 'saveSettings');
  assert.equal(saved?.[1].autoUpdate, true);
  assert.ok(ui.calls.includes('updateAndPlay'));
});

// Both games installed: choosing one on the Play page makes its update state the launcher's (main.js otherGameState).
function twoGames(ui, data, { otherNeedsUpdate = true } = {}) {
  const status = { colosseum: data.game, xd: { ...data.game, needsUpdate: otherNeedsUpdate, availableVersion: 'xd-newer', installedVersion: 'xd-older' } };
  const otherOf = id => (id === 'xd' ? 'colosseum' : 'xd');
  const show = id => {
    data.currentGame = games.summary(id);
    data.game = status[id];
    data.otherGame = { id: otherOf(id), name: `Pokémon ${games.get(otherOf(id)).shortName}`, needsUpdate: status[otherOf(id)].needsUpdate };
  };
  show('colosseum');
  ui.window.colo.selectGame = async id => { ui.calls.push(['selectGame', id]); show(id); return data; };
  ui.window.colo.updatePort = async () => {
    const id = data.currentGame.id;
    ui.calls.push(['updatePort', id]);
    status[id] = data.game = { ...data.game, needsUpdate: false, installedVersion: data.game.availableVersion };
    data.otherGame = { ...data.otherGame };
  };
  return status;
}

test('Also update: the other game is updated after this one, then this game is chosen again', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: false });
  data.appUpdate = { state: 'current', kind: 'auto', message: '' };
  data.otherGame = { id: 'xd', name: 'Pokémon XD', needsUpdate: true };
  const storage = memoryStorage();
  const ui = await renderer(data, null, updateNotes, { localStorage: storage });
  const status = twoGames(ui, data);
  await ui.refresh();
  await ui.click('update-chip');
  assert.equal(ui.elements.get('update-both-row').hidden, false);
  assert.equal(ui.elements.get('update-both-label').textContent, 'Also update Pokémon XD');
  assert.equal(ui.elements.get('update-both').checked, false);
  ui.elements.get('update-both').checked = true;
  ui.elements.get('update-both').dispatch('change');
  assert.equal(storage.getItem('colo.updateBoth'), '1', 'remembered for the next update');
  await ui.click('update-primary');
  await tick();
  assert.deepEqual(ui.calls.filter(Array.isArray).filter(call => ['updatePort', 'selectGame'].includes(call[0])),
    [['updatePort', 'colosseum'], ['selectGame', 'xd'], ['updatePort', 'xd'], ['selectGame', 'colosseum']]);
  assert.equal(status.xd.needsUpdate, false);
  assert.equal(data.currentGame.id, 'colosseum');
  assert.equal(ui.elements.get('update-modal-title').textContent, 'You\'re up to date');
  assert.deepEqual(ui.elements.get('update-steps').replaced.map(item => item.children[1].children[0].textContent), ['Updated the game to newer', 'Updated Pokémon XD']);
});

test('the box carries over the launcher\'s restart; the other game already up to date is left alone; unticked, only this game updates', async () => {
  const data = state();
  data.config.settings = port.normalizeSettings({ autoUpdate: false });
  data.game = { ...data.game, launcherVersion: '0.1.40' };
  data.appUpdate = { state: 'current', kind: 'auto', message: '' };
  const storage = memoryStorage({ 'colo.updateBoth': '1', 'colo.updateContinue': JSON.stringify({ from: '0.1.39', to: '0.1.40', game: 'newer', laterGame: false, other: { id: 'xd', name: 'Pokémon XD' } }) });
  // (the renderer resumes as it starts: the two games are set up before)
  data.otherGame = { id: 'xd', name: 'Pokémon XD', needsUpdate: true };
  const ui = await renderer(data, null, updateNotes, { localStorage: storage });
  await tick();
  assert.ok(ui.calls.includes('updatePort'));
  assert.ok(ui.calls.some(call => Array.isArray(call) && call[0] === 'selectGame' && call[1] === 'xd'), 'the other game, after the restart');
  assert.equal(ui.elements.get('update-modal-title').textContent, 'You\'re up to date');

  const skip = state();
  skip.config.settings = port.normalizeSettings({ autoUpdate: false });
  skip.appUpdate = { state: 'current', kind: 'auto', message: '' };
  const second = await renderer(skip, null, updateNotes, { localStorage: memoryStorage({ 'colo.updateBoth': '1' }) });
  twoGames(second, skip, { otherNeedsUpdate: false });
  await second.refresh();
  await second.click('update-chip');
  assert.equal(second.elements.get('update-both').checked, true);
  await second.click('update-primary');
  await tick();
  assert.deepEqual(second.calls.filter(Array.isArray).filter(call => ['updatePort', 'selectGame'].includes(call[0])), [['updatePort', 'colosseum']]);
  assert.equal(second.elements.get('update-steps').replaced.at(-1).children[1].children[0].textContent, 'Pokémon XD is up to date');

  const off = state();
  off.config.settings = port.normalizeSettings({ autoUpdate: false });
  off.appUpdate = { state: 'current', kind: 'auto', message: '' };
  const third = await renderer(off, null, updateNotes, { localStorage: memoryStorage() });
  twoGames(third, off);
  await third.refresh();
  await third.click('update-chip');
  await third.click('update-primary');
  await tick();
  assert.deepEqual(third.calls.filter(Array.isArray).filter(call => ['updatePort', 'selectGame'].includes(call[0])), [['updatePort', 'colosseum']]);
  assert.equal(third.elements.get('update-steps').replaced.length, 1);
});

test('nothing to get leaves Update ready hidden', async () => {
  const data = state();
  data.game = { ...data.game, needsUpdate: false };
  data.appUpdate = { state: 'current', kind: 'auto', message: 'Launcher is up to date.' };
  const ui = await renderer(data);
  assert.equal(ui.elements.get('update-chip').hidden, true);
  assert.equal(ui.elements.get('update-card').open, false);
});

test('Customize rules lists only the mechanics the battle rules can play, and says how many are changed', async () => {
  const data = state();
  data.config.settings = { ...data.config.settings, battleRules: 3, mechanicChanges: {}, mechanics: [] };
  const ui = await renderer(data);
  const listed = () => ui.elements.get('mechanics-list').replaced.map(row => row.children[1].dataset.mechanic);
  const M = require('../src/mechanics');
  assert.deepEqual(listed(), M.MECHANICS.filter(each => !each.engine && each.id !== 'gen6Types').map(each => each.id));
  assert.equal(ui.elements.get('mechanics-changed').textContent, '');
  assert.equal(ui.elements.get('battle-rules-note').textContent, 'Colosseum\'s own battle rules. Online battles use the room\'s rules.');
  data.config.settings = { ...data.config.settings, battleRules: 6, mechanicChanges: { gen6Types: false, criticalHits: false }, mechanics: M.choose(6, { gen6Types: false, criticalHits: false }) };
  await ui.refresh();
  assert.deepEqual(listed(), M.MECHANICS.filter(each => each.id !== 'gen6Types').map(each => each.id));
  assert.equal(ui.elements.get('mechanics-changed').textContent, '· 2 changed');
  assert.match(ui.elements.get('battle-rules-note').textContent, /^X and Y's damage, critical hits and status, hidden abilities and the Fairy type\./);
  const html = fs.readFileSync(path.resolve(__dirname, '../src/index.html'), 'utf8');
  assert.match(html, /<details\b[^>]*\bid="mechanics-panel"[^>]*\bopen\b/, 'Customize rules in Settings is open by default');
});

test('index.html loads mechanics.js and every helper script renderer.js reads before renderer.js', () => {
  const html = fs.readFileSync(path.resolve(__dirname, '../src/index.html'), 'utf8');
  const scripts = [...html.matchAll(/<script\b[^>]*\bsrc="([^"]+)"/g)].map(match => match[1]);
  const rendererAt = scripts.indexOf('renderer.js');
  assert.ok(rendererAt > 0, 'renderer.js is loaded in index.html');
  for (const dependency of ['bindings.js', 'presets.js', 'activity-log.js', 'changelog-text.js', 'update-status.js', 'gamepad-nav.js', 'play-stage.js', 'mechanics.js']) {
    const at = scripts.indexOf(dependency);
    assert.ok(at >= 0 && at < rendererAt, `${dependency} must load before renderer.js`);
  }
});

test('changing battle rules, generation Pokémon, Fairy type, Customize rules or asset counts resets the Pokédex cache', async () => {
  let pokedexResets = 0, pokemonDexResets = 0;
  const data = state();
  data.config.settings = { ...data.config.settings, battleRules: 3, generationPokemon: [], fairyType: false, mechanicChanges: {} };
  const ui = await renderer(data, null, { releases: [], unseen: [], current: '0.1.39' }, {
    coloPokedex: { reset() { pokedexResets++; } },
    coloPokemon: { resetDex() { pokemonDexResets++; } },
  });
  assert.equal(pokedexResets, 0, 'initial render does not reset');
  await ui.refresh();
  assert.equal(pokedexResets, 0, 'unchanged refresh does not reset');

  data.config.settings = { ...data.config.settings, battleRules: 6, fairyType: true };
  await ui.refresh();
  assert.equal(pokedexResets, 1, 'battleRules / fairyType change resets Pokédex');
  assert.equal(pokemonDexResets, 1, 'battleRules / fairyType change resets Pokémon page dex cache');

  data.config.settings = { ...data.config.settings, generationPokemon: [4, 6] };
  await ui.refresh();
  assert.equal(pokedexResets, 2, 'generationPokemon change resets Pokédex');

  data.config.settings = { ...data.config.settings, mechanicChanges: { hiddenAbilities: false } };
  await ui.refresh();
  assert.equal(pokedexResets, 3, 'Customize rules change resets Pokédex');

  data.usum = { made: 12 };
  await ui.refresh();
  assert.equal(pokedexResets, 4, '3DS asset conversion progress resets Pokédex');

  data.modelRevision = 1;
  await ui.refresh();
  assert.equal(pokedexResets, 5, 'replacing an existing model refreshes the Pokédex even with the same count');
  assert.equal(pokemonDexResets, 5, 'the Pokémon tab also picks up the new sprites');
  await ui.refresh();
  assert.equal(pokedexResets, 5, 'the same conversion only refreshes the lists once');
});

test('applying or reverting randomizer settings on the active save opens the confirmation modal and refreshes on confirm', async () => {
  const data = {
    ...state(),
    randomizerSave: { exists: true, run: null },
    randomizerApply: { revert: false, from: 'Normal game', to: 'Seed C0FFEE11 · Starters, Shadow Pokémon · Gen 1, Gen 2, Gen 3, Gen 4, Gen 5, Gen 6' }
  };
  data.config.settings = port.normalizeSettings({ randomizer: true, randomizerSeed: 'C0FFEE11' });
  const ui = await renderer(data);
  assert.equal(ui.elements.get('randomizer-apply').hidden, false);
  assert.equal(ui.elements.get('randomizer-apply').textContent, 'Apply to current save');

  let applied = 0;
  ui.window.colo.randomizerApplyToSave = async () => {
    applied++;
    return {
      ...data,
      randomizerSave: { exists: true, run: { seed: 'C0FFEE11', options: 531, generations: 63 } },
      randomizerApply: null,
      randomizerApplied: { revert: false, frozenCount: 2, backup: true }
    };
  };

  await ui.click('randomizer-apply');
  assert.equal(ui.elements.get('randomizer-apply-confirm').open, true);
  assert.equal(ui.elements.get('randomizer-apply-before').textContent, 'Normal game');
  assert.match(ui.elements.get('randomizer-apply-after').textContent, /Seed C0FFEE11/);
  assert.match(ui.elements.get('randomizer-apply-lead').textContent, /Snag List/);

  await ui.click('randomizer-apply-go');
  assert.equal(applied, 1);
  assert.equal(ui.elements.get('randomizer-apply-confirm').open, false);
  assert.equal(ui.elements.get('randomizer-apply').hidden, true);
  assert.equal(ui.elements.get('randomizer-spoilers').hidden, false);

  // XD revert shows Shadow Monitor wording and Remove from save label
  const xdData = {
    ...state(),
    currentGame: games.summary('xd'),
    randomizerSave: { exists: true, run: { seed: 'DEADBEEF', options: 19, generations: 15 } },
    randomizerApply: { revert: true, from: 'Seed DEADBEEF · Starter, Shadow Pokémon · Gen 1, Gen 2, Gen 3, Gen 4', to: 'Normal game' }
  };
  const xdUi = await renderer(xdData);
  assert.equal(xdUi.elements.get('randomizer-apply').textContent, 'Remove from save');
  await xdUi.click('randomizer-apply');
  assert.equal(xdUi.elements.get('randomizer-apply-title').textContent, 'Remove randomizer from your save?');
  assert.match(xdUi.elements.get('randomizer-apply-lead').textContent, /Shadow Monitor/);
  assert.equal(xdUi.elements.get('randomizer-apply-go').textContent, 'Remove from save');
});

test('a crash offers to send its logs once; Send sends the note, and Not now lets it go', async () => {
  const ui = await renderer();
  const modal = ui.elements.get('report-logs');
  await ui.emitReportOffer({ id: 'c0ffee01', kind: 'crash', label: 'Play Pokémon Colosseum', message: 'The game closed (exit code 139).',
    game: 'Pokémon Colosseum', crashReport: true, logSize: 12 * 1048576 });
  assert.equal(modal.open, true);
  assert.equal(ui.elements.get('report-logs-title').textContent, 'Pokémon Colosseum crashed');
  assert.equal(ui.elements.get('report-logs-error').textContent, 'The game closed (exit code 139).');
  assert.match(ui.elements.get('report-logs-includes').textContent, /12\.0 MB, compressed and cut down to fit.*crash report/);
  // the failed step's error comes just after: it doesn't close the offer
  ui.run('showError(new Error("The game closed (exit code 139)."))');
  assert.equal(modal.open, true);
  assert.equal(ui.elements.get('report-logs-note-label').textContent, 'What were you doing when it happened?');
  // an empty note is asked for once before anything is sent
  await ui.click('report-logs-send');
  assert.equal(ui.calls.some(call => call[0] === 'sendReport'), false);
  assert.match(ui.elements.get('report-logs-status').textContent, /quick sentence/);
  assert.equal(ui.elements.get('report-logs-note-box').classList.contains('wanted'), true);
  ui.elements.get('report-logs-note').value = 'Opened the PC';
  await ui.click('report-logs-send');
  assert.deepEqual({ ...ui.calls.find(call => call[0] === 'sendReport')[1] }, { id: 'c0ffee01', note: 'Opened the PC', contact: '' });
  assert.match(ui.elements.get('report-logs-status').textContent, /Sent.*c0ffee01/);
  assert.equal(ui.elements.get('report-logs-send').hidden, true);
  modal.close(); modal.dispatch('close');
  await new Promise(setImmediate);
  assert.equal(ui.calls.some(call => call[0] === 'dismissReport'), false);
  // the same offer again (a page refresh) isn't shown twice
  await ui.emitReportOffer({ id: 'c0ffee01', kind: 'crash', message: 'x' });
  assert.equal(modal.open, false);

  await ui.emitReportOffer({ id: 'beef0002', kind: 'step', label: 'Build game', message: 'make failed' });
  assert.equal(ui.elements.get('report-logs-title').textContent, "Build game didn't finish");
  assert.equal(ui.elements.get('report-logs-note-box').classList.contains('wanted'), false);
  // with no note, the second Send logs sends anyway
  await ui.click('report-logs-send');
  await ui.click('report-logs-send');
  assert.deepEqual({ ...ui.calls.filter(call => call[0] === 'sendReport')[1][1] }, { id: 'beef0002', note: '', contact: '' });
  await ui.emitReportOffer({ id: 'beef0003', kind: 'step', label: 'Build game', message: 'make failed again' });
  ui.elements.get('report-logs-never').checked = true;
  await ui.click('report-logs-skip');
  modal.dispatch('close');
  await new Promise(setImmediate);
  assert.deepEqual({ ...ui.calls.find(call => call[0] === 'dismissReport')[1] }, { id: 'beef0003', never: true });
});

test('after Vulkan loses the graphics device, the error and Send logs offer OpenGL and playing again', async () => {
  const message = 'the graphics driver stopped and reset (Vulkan: the device was lost). Choose OpenGL under Settings, Graphics, Renderer, then play again.';
  const ui = await renderer();
  const button = ui.elements.get('message-opengl'), box = ui.elements.get('report-logs-opengl');
  assert.equal(button.hidden, true);
  await ui.emitOpenglOffer({ id: 'a1', message, again: 'play' });
  await ui.emitReportOffer({ id: 'c0ffee01', kind: 'crash', label: 'Play Pokémon Colosseum', message, game: 'Pokémon Colosseum' });
  ui.run(`showError(new Error(${JSON.stringify(`Error invoking remote method 'play': Error: ${message}`)}))`);
  assert.equal(button.hidden, false);
  assert.equal(button.textContent, 'Use OpenGL and play again');
  assert.equal(box.hidden, false);
  await ui.click('report-logs-use-opengl');
  await new Promise(setImmediate);
  assert.deepEqual(ui.calls.find(call => call[0] === 'useOpengl'), ['useOpengl', 'a1']);
  assert.equal(ui.calls.filter(call => call === 'play').length, 1);
  assert.equal(ui.elements.get('report-logs').open, false);
  assert.equal(ui.elements.get('renderer').value, 'opengl');
  assert.equal(button.hidden, true);
  // an error of something else has no such button, nor does a later offer once the message is dismissed
  ui.run('showError(new Error("Something else."))');
  assert.equal(button.hidden, true);
  await ui.emitOpenglOffer({ id: 'a2', message, again: null });
  assert.equal(button.hidden, true);
  // a game with another player isn't started again
  ui.run(`showError(new Error(${JSON.stringify(message)}))`);
  assert.equal(button.textContent, 'Use OpenGL');
  await ui.click('message-opengl');
  assert.equal(ui.calls.filter(call => call === 'play').length, 1);
  assert.match(ui.elements.get('message-text').textContent, /now draws with OpenGL/);
  // the player plays again first: gone
  await ui.emitOpenglOffer({ id: 'a3', message, again: 'play' });
  ui.run(`showError(new Error(${JSON.stringify(message)}))`);
  assert.equal(button.hidden, false);
  await ui.emitOpenglOffer(null);
  assert.equal(button.hidden, true);
});

test('Play refused for a game still running from before offers to close it and play', async () => {
  const message = 'XD is still running from before (it started 2 hours ago, and was open when the launcher closed). Close it first, then play. ' +
    'Close the old game ends it for you, even when you can\'t see its window.';
  const ui = await renderer();
  const button = ui.elements.get('message-close-game');
  assert.equal(button.hidden, true);
  await ui.emitCloseGameOffer({ id: 'b1', message, again: 'play' });
  ui.run(`showError(new Error(${JSON.stringify(`Error invoking remote method 'launch-game': Error: ${message}`)}))`);
  assert.equal(button.hidden, false);
  await ui.click('message-close-game');
  await new Promise(setImmediate);
  assert.deepEqual(ui.calls.find(call => call[0] === 'closeOldGame'), ['closeOldGame', 'b1']);
  assert.equal(ui.calls.filter(call => call === 'play').length, 1);
  assert.equal(button.hidden, true);
  // another error has no such button
  await ui.emitCloseGameOffer({ id: 'b2', message, again: null });
  ui.run('showError(new Error("Something else."))');
  assert.equal(button.hidden, true);
  // an online battle's is only closed
  ui.run(`showError(new Error(${JSON.stringify(message)}))`);
  await ui.click('message-close-game');
  await new Promise(setImmediate);
  assert.equal(ui.calls.filter(call => call === 'play').length, 1);
  assert.match(ui.elements.get('message-text').textContent, /game from before is closed/);
});

test('a modified disc is told once, without covering another message', async () => {
  const message = 'This disc isn\'t the original Pokémon XD: Gale of Darkness (it looks modified, as a fan hack is). The port is made for the original disc.';
  const ui = await renderer();
  ui.run('showError(new Error("Something else."))');
  await ui.emitDiscNotice({ key: 'k1', message });
  assert.equal(ui.elements.get('message-text').textContent, 'Something else.');
  assert.equal(ui.calls.filter(call => call[0] === 'discNoticeSeen').length, 0);
  // shown once the message is gone, at the next refresh
  await ui.click('message-close');
  await ui.refresh();
  assert.equal(ui.elements.get('message-text').textContent, message);
  assert.equal(ui.elements.get('message').classList.contains('error'), false);
  assert.deepEqual(ui.calls.filter(call => call[0] === 'discNoticeSeen'), [['discNoticeSeen', 'k1']]);
  await ui.click('message-close');
  await ui.refresh();
  assert.equal(ui.elements.get('message').hidden, true);
});

test('a game from Steam that lost the graphics device opens the launcher with the OpenGL offer', async () => {
  const data = state();
  data.directPlayFailure = 'Vulkan: the device was lost.';
  data.openglOffer = { id: 'a1', message: 'Vulkan: the device was lost.', again: 'play' };
  const ui = await renderer(data);
  assert.equal(ui.elements.get('message-opengl').hidden, false);
});

test('Settings can send logs any time, and has the switch for the offers', async () => {
  const ui = await renderer();
  assert.equal(ui.elements.get('offerLogReports').checked, true);
  await ui.click('send-logs');
  assert.equal(ui.elements.get('report-logs').open, true);
  assert.equal(ui.elements.get('report-logs-title').textContent, 'Send logs to the developers');
  assert.equal(ui.elements.get('report-logs-never-row').hidden, true);
  assert.equal(ui.elements.get('report-logs-error').hidden, true);
  assert.equal(ui.elements.get('report-logs-note-label').textContent, "What's wrong?");
  // with nothing failed, the note is all there is to go by: Send logs waits for one
  await ui.click('report-logs-send');
  await ui.click('report-logs-send');
  assert.equal(ui.calls.some(call => call[0] === 'sendReport'), false);
  assert.match(ui.elements.get('report-logs-status').textContent, /Say what's wrong first/);
  ui.elements.get('report-logs-note').value = 'The music stops.';
  await ui.click('report-logs-send');
  assert.equal(ui.calls.filter(call => call[0] === 'sendReport').length, 1);
});
