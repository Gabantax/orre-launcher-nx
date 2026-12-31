'use strict';

const $ = id => document.getElementById(id);
let current;
let changing = false;
let wizardStep = null;
// The failure of a game `--play` started, shown once when the launcher opens instead.
let directPlayShown = null;
let openglOffer = null; // main.js offerOpengl
let closeGameOffer = null; // main.js offerCloseGame
let setupPending = false;
// The setup guide's page, and what finishing it does next (openSetupGuide)
let guidePage = 0, guideThen = null;
// Gen 4 or Gen 5-6 turned on in the setup guide: their models' disc or ROM is asked for once the game is set up
const pendingModelOffers = { pbr: false, usum: false };
// The activity while a game runs: "Play Pokémon Colosseum", or "Play" and the other game's name (main.js playLabel).
const isGameLabel = label => typeof label === 'string' && label.startsWith('Play Pokémon ');
// The game chosen on the Play page (games.js summary), and whether it has one of the launcher's features. A state
// without one is Colosseum's, with everything.
const COLOSSEUM = { id: 'colosseum', name: 'Pokémon Colosseum', shortName: 'Colosseum', discId: 'GC6E01', features: null };
const chosenGame = data => data?.currentGame || COLOSSEUM;
const gameHas = (data, feature) => !chosenGame(data).features || chosenGame(data).features[feature] !== false;
const activityLog = window.coloActivityLog.createActivityLog();
let logRenderPending = false;
let consoleOpen = false, consoleExpanded = false, consoleFollowing = true;
let consoleWasActive = false, consoleFailed = false;

function closeModal() {
  for (const dialog of document.querySelectorAll('.launcher-modal'))
    if (dialog.open) dialog.close();
}

// --- Pages: the tabs along the top pick one; Play is the home page. Each page can run code as it shows and hides.
const pages = {
  play: { section: 'page-home', nav: 'nav-play' }, saves: { section: 'page-saves', nav: 'nav-saves' }, online: { section: 'page-online', nav: 'nav-online' }, pokedex: { section: 'page-pokedex', nav: 'nav-pokedex' }, pokemon: { section: 'page-pokemon', nav: 'nav-pokemon' }, jukebox: { section: 'page-jukebox', nav: 'nav-jukebox' },
  customize: { section: 'page-customize', nav: 'nav-customize' }, story: { section: 'page-story', nav: 'nav-story' },
  changelog: { section: 'changelog', nav: 'open-changelog' }, settings: { section: 'page-settings', nav: 'settings-cog' }
};
const pageOrder = Object.keys(pages);
let page = 'play';
const pageHooks = {};
function onPage(name, hooks) { pageHooks[name] = { ...pageHooks[name], ...hooks }; }
function showPage(name) {
  if (!pages[name]) return;
  if (name !== page && pageHooks[name]?.open?.() === false) return;
  const previous = page;
  if (name !== previous) {
    page = name;
    pageHooks[previous]?.hide?.();
  }
  for (const [key, item] of Object.entries(pages)) {
    $(item.section).hidden = key !== name;
    if (item.sub) continue;  // its tab is its parent page's
    const current = item.nav === pages[name].nav;
    $(item.nav).classList.toggle('active', current);
    if (current) $(item.nav).setAttribute('aria-current', 'page');
    else $(item.nav).removeAttribute('aria-current');
  }
  if (name !== previous) pageHooks[name]?.show?.();
  // An expanded log covers the page: picking one shrinks it back to the drawer.
  if (consoleExpanded) { consoleExpanded = false; setConsoleOpen(true); }
}
for (const [name, item] of Object.entries(pages)) if (!item.sub) $(item.nav).addEventListener('click', () => showPage(name));
// The Pokédex (pokedex-page.js) keeps nothing on the GPU while it isn't showing.
onPage('pokedex', { show: () => window.coloPokedex?.show(), hide: () => window.coloPokedex?.hide() });
// The Pokémon page (pokemon-page.js) reads the save each time it shows.
onPage('pokemon', { show: () => window.coloPokemon?.show(), hide: () => window.coloPokemon?.hide() });
// Customize (customize-page.js), the same: its 3D view is let go while it's hidden.
onPage('customize', { show: () => window.coloCustomize?.show(), hide: () => window.coloCustomize?.hide() });
// The Story editor (story-editor-page.js) reads the disc's trainers and shops as it first shows, and again for another game.
onPage('story', { show: () => window.coloStoryEditor?.show(), hide: () => window.coloStoryEditor?.hide() });
// The Jukebox (jukebox-page.js) renders a song from the disc when it is played; its player stays under every page after that.
onPage('jukebox', { show: () => window.coloJukebox?.show(), hide: () => window.coloJukebox?.hide() });
// Online (online-page.js) asks for the room list only while it's showing.
onPage('online', { show: () => window.coloOnline?.show(), hide: () => window.coloOnline?.hide() });

// Settings is one page with a tab per section; it reopens on the last one shown. The big choices (Battles and
// Difficulty, the Randomizer, later generations, co-op) have tabs of their own, so Gameplay keeps only the everyday ones.
const settingsTabs = ['gameplay', 'battles', 'randomizer', 'generations', 'coop', 'display', 'graphics', 'sound', 'controls', 'gba', 'manage', 'launcher'];
let settingsTab = 'gameplay';
// a tab this game has (a game without GBA link, say, has no Game Boy Advance tab)
const settingsTabShown = tab => !$(`tab-${tab}`).classList.contains('feature-off') && !$(`tab-${tab}`).hidden;
function showSettingsTab(name, row) {
  clearSettingsSearch();
  if (!settingsTabShown(name)) name = 'gameplay';
  if (settingsTab === 'controls' && name !== 'controls') stopCapture();
  settingsTab = name;
  for (const tab of settingsTabs) {
    $(`pane-${tab}`).hidden = tab !== name;
    $(`tab-${tab}`).setAttribute('aria-selected', String(tab === name));
    $(`tab-${tab}`).classList.toggle('active', tab === name);
  }
  $('settings-panes').scrollTop = 0;
  if (name === 'controls') { renderBindings(); loadGcAdapter(); }
  if (name === 'launcher') loadUpdateChannels();
  clampDescriptions($(`pane-${name}`));
  // row: an element to bring into view, for a button elsewhere that sends the player to one setting
  if (row) $(row)?.closest?.('.field, .switch, .settings-group')?.scrollIntoView?.({ block: 'center' });
}
for (const tab of settingsTabs) $(`tab-${tab}`).addEventListener('click', () => showSettingsTab(tab));
window.coloOpenSplitSettings = () => {
  showPage('settings');
  showSettingsTab('coop');
};

// Search: every tab at once, keeping the rows whose text has all the words typed. A group's title (or a tab's name)
// matching keeps all of it, and a game's hidden features stay hidden. Clearing it, Escape, or a tab brings the tabs back.
// (a box of rows, like the Randomizer's choices or Customize rules, shows when a row in it does, or all of it when its
// summary matches)
const SETTINGS_ROWS = '.settings-group > .field, .settings-group > .switch, .settings-group > .path-row, .settings-group > .actions, .settings-group > details, .randomizer-options, .randomizer-options > *, .mechanics-panel > .switch, .mechanics-list > *';
function clearSettingsSearch() {
  const box = $('settings-search');
  if (!box.value && !$('settings-panes').classList.contains('searching')) return;
  box.value = '';
  $('settings-panes').classList.remove('searching');
  for (const el of $('settings-panes').querySelectorAll('.search-miss')) el.classList.remove('search-miss');
  $('settings-search-empty').hidden = true;
}
// a hidden element or a feature this game hasn't got, between el and its pane
function settingsHidden(el, pane) {
  for (let node = el; node && node !== pane; node = node.parentElement) if (node.hidden || node.classList.contains('feature-off')) return true;
  return false;
}

// One notice per control, shared by both games. Ignore search filters when pointing
// to a tab, but don't advertise options the selected game doesn't have.
const settingNotices = new Map();
function renderSettingDots() {
  const tabs = new Set();
  for (const [row, { pane, tab, seen }] of settingNotices) {
    if (!seen && settingsTabShown(tab) && !settingsHidden(row, pane)) tabs.add(tab);
  }
  function dot(button, show) {
    button.classList.toggle('has-new-settings', show);
    if (show) button.setAttribute('aria-description', 'New settings available');
    else button.removeAttribute('aria-description');
  }
  dot($('settings-cog'), tabs.size > 0);
  for (const tab of settingsTabs) dot($(`tab-${tab}`), tabs.has(tab));
}

function watchNewSettings(ids) {
  if (!ids?.length) return;
  // The viewport also clips to the scrolling pane. A search result counts just like
  // a row on its tab. Keep the highlight for this first look, until the row leaves.
  const observer = new window.IntersectionObserver(entries => {
    for (const { target: row, isIntersecting, intersectionRatio } of entries) {
      const notice = settingNotices.get(row);
      if (!notice) continue;
      if (notice.seen && !isIntersecting) {
        row.classList.remove('new-setting');
        observer.unobserve(row);
        settingNotices.delete(row);
      } else if (!notice.seen && isIntersecting && intersectionRatio >= 0.5 && !document.hidden && !openDialog()) {
        notice.seen = true;
        renderSettingDots();
        window.colo.markSettingSeen(notice.id).catch(error => setMessage(errorText(error), true));
      }
    }
    if (!settingNotices.size) {
      window.removeEventListener('visibilitychange', recheck);
      window.removeEventListener('close', recheck, true);
    }
  }, { threshold: [0, 0.5] });
  for (const id of ids) {
    const row = $(id)?.closest('.switch, .field');
    const pane = row?.closest('.settings-pane');
    if (!pane) continue;
    settingNotices.set(row, { id, pane, tab: pane.id.slice('pane-'.length), seen: false });
    row.classList.add('new-setting');
    observer.observe(row);
  }
  if (!settingNotices.size) return;
  renderSettingDots();
  // Uncovering a row needn't change its intersection with the pane.
  function recheck() {
    if (document.hidden || openDialog()) return;
    for (const row of settingNotices.keys()) {
      observer.unobserve(row);
      observer.observe(row);
    }
  }
  window.addEventListener('visibilitychange', recheck);
  window.addEventListener('close', recheck, true);
}

function searchSettings() {
  const query = $('settings-search').value.trim().toLowerCase(), panes = $('settings-panes');
  if (!query) { showSettingsTab(settingsTab); return; }
  panes.classList.add('searching');
  const words = query.split(/\s+/), matches = text => words.every(word => text.toLowerCase().includes(word));
  let any = false;
  for (const tab of settingsTabs) {
    const pane = $(`pane-${tab}`), tabName = $(`tab-${tab}`).textContent;
    pane.dataset.title = tabName;
    pane.hidden = false;
    let shown = 0, title = null, wholeTitle = false;
    // a pane is headings, notes and groups in order; a heading's matching keeps its group whole
    for (const el of pane.children) {
      if (el.classList.contains('group-title')) { title = el; wholeTitle = matches(el.textContent); el.classList.add('search-miss'); continue; }
      if (!el.classList.contains('settings-group')) { el.classList.add('search-miss'); continue; }
      const whole = matches(tabName) || wholeTitle;
      const all = [...el.querySelectorAll(SETTINGS_ROWS)];
      const boxes = all.filter(row => all.some(other => other !== row && row.contains(other)));
      const rows = all.filter(row => !boxes.includes(row));
      const wholeBox = row => boxes.some(box => box.contains(row) && matches(box.querySelector('summary')?.textContent || ''));
      let hits = 0;
      for (const row of rows) {
        const hit = whole || wholeBox(row) || matches(row.textContent);
        row.classList.toggle('search-miss', !hit);
        if (hit && !settingsHidden(row, pane)) hits++;
      }
      for (const box of boxes) box.classList.toggle('search-miss', !rows.some(row => box.contains(row) && !row.classList.contains('search-miss')));
      // a hit that's hidden for now (the Randomizer's seed while it's off, say) shows the group's first row instead
      if (!hits && rows.some(row => !row.classList.contains('search-miss')) && rows[0] && !settingsHidden(rows[0], pane)) { rows[0].classList.remove('search-miss'); hits = 1; }
      // a group with no rows of its own (the Game Boy Advance's saves, say) goes by its text
      if (!rows.length && (whole || matches(el.textContent)) && !settingsHidden(el, pane)) hits = 1;
      el.classList.toggle('search-miss', !hits);
      if (hits && title) title.classList.remove('search-miss');
      shown += hits;
    }
    pane.hidden = !settingsTabShown(tab) || !shown;
    any ||= !pane.hidden;
    if (!pane.hidden) clampDescriptions(pane);
  }
  for (const tab of settingsTabs) { $(`tab-${tab}`).classList.remove('active'); $(`tab-${tab}`).setAttribute('aria-selected', 'false'); }
  $('settings-search-empty').hidden = any;
  panes.scrollTop = 0;
}
$('settings-search').addEventListener('input', searchSettings);
$('settings-search').addEventListener('keydown', event => {
  if (event.key !== 'Escape' || !$('settings-search').value) return;
  event.preventDefault();
  event.stopPropagation();
  showSettingsTab(settingsTab);
});
// Ctrl+F (Cmd+F on a Mac) on Settings goes to the search box.
window.addEventListener('keydown', event => {
  if (page !== 'settings' || !(event.ctrlKey || event.metaKey) || event.key?.toLowerCase() !== 'f') return;
  event.preventDefault();
  $('settings-search').focus();
  $('settings-search').select?.();
});

// A setting's description shows two lines, with More for the rest, so a tab reads as a list of settings rather than a
// wall of text. The More button goes when the text fits (a note that changes is measured again when its size does).
const clampWatch = typeof ResizeObserver === 'function' ? new ResizeObserver(entries => { for (const entry of entries) clampMore(entry.target); }) : null;
function clampMore(small) {
  const more = small.nextElementSibling?.classList.contains('more-toggle') ? small.nextElementSibling : null;
  if (!more || small.classList.contains('open')) return;
  more.hidden = small.scrollHeight <= small.clientHeight + 1;
}
function clampDescriptions(pane) {
  for (const row of pane?.querySelectorAll?.('.settings-group > .switch, .settings-group > .field, .randomizer-options > .switch, .randomizer-options > .field, .mechanics-panel > .switch') || []) {
    const small = [...row.querySelectorAll(':scope > span > small')].find(each => !each.classList.contains('locked-note'));
    if (!small || small.classList.contains('clamp')) { if (small) clampMore(small); continue; }
    small.classList.add('clamp');
    // A span, not a <button>: a button is labelable, and as the first one in the row's <label> it would become the
    // label's control, so a click anywhere on the row pressed More instead of toggling the switch.
    const more = document.createElement('span');
    more.setAttribute('role', 'button');
    more.tabIndex = 0;
    more.className = 'more-toggle';
    more.textContent = 'More';
    more.hidden = true;
    const toggle = event => {
      event.preventDefault();
      event.stopPropagation();
      const open = small.classList.toggle('open');
      more.textContent = open ? 'Less' : 'More';
    };
    more.addEventListener('click', toggle);
    more.addEventListener('keydown', event => { if (event.key === 'Enter' || event.key === ' ') toggle(event); });
    small.after(more);
    clampWatch?.observe(small);
    clampMore(small);
  }
}
onPage('settings', {
  show() {
    showSettingsTab(settingsTab);
    $(`tab-${settingsTab}`).focus();
  },
  hide: () => stopCapture()
});

// --- Controls: key and controller bindings (src/bindings.js). keyBindings and padBindings hold only the
// controls the player changed.
let keyBindings = {};
let padBindings = {};
let bindingMode = 'keyboard';  // which kind the Controls page shows: 'keyboard' or 'controller'
let capture = null;  // { id, add } while waiting for a key or a controller button
let padPoll = 0;

function renderRange(key, off) {
  const value = Number($(key).value);
  $(`${key}-value`).textContent = off && !value ? off : `${value}%`;
}
for (const key of ['stickDeadzone', 'triggerClick']) {
  $(key).addEventListener('input', () => renderRange(key));
  $(key).addEventListener('change', () => saveSettings());
}
$('rumbleStrength').addEventListener('input', () => renderRange('rumbleStrength', 'Off'));
$('rumbleStrength').addEventListener('change', () => saveSettings());
$('gbaVolume').addEventListener('input', () => renderRange('gbaVolume', 'Off'));
$('gbaVolume').addEventListener('change', () => saveSettings());
// Settings → Sound: the game's volumes (also on the game's own Settings screen, whose changes come back here)
const VOLUMES = ['volumeMaster', 'volumeMusic', 'volumeEffects', 'volumeCries'];
for (const key of VOLUMES) {
  $(key).addEventListener('input', () => renderRange(key, 'Off'));
  $(key).addEventListener('change', () => saveSettings());
}

// Settings → Game Boy Advance: each socket's Gen 3 save (src/gen3-save.js reads it), and, under Advanced,
// the Game Pak it belongs to and a BIOS, for running the GBA itself (src/gba.js checks them).
const GBA_SOCKETS = ['2', '3', '4'];
let gbaFound = null, gbaLooking = false, gbaBusy = false;
async function gbaAction(call) {
  setMessage('');
  try {
    const result = await call();
    if (result && result.config) refresh(result);
    if (result && result.message) setMessage(result.message);
  } catch (error) { showError(error); }
}
function gbaNote(id, item) {
  const text = item?.error || item?.warning || '';
  $(id).textContent = text;
  $(id).hidden = !text;
  $(id).classList.toggle('rom-error', Boolean(item?.error));
}
function gbaElement(tag, className, text) {
  const item = document.createElement(tag);
  if (className) item.className = className;
  if (text !== undefined) item.textContent = text;
  return item;
}
function gbaButton(actions, label, call) {
  const item = gbaElement('button', 'subtle', label);
  item.disabled = gbaBusy;
  item.addEventListener('click', () => gbaAction(call));
  actions.append(item);
}
// "ASH's Emerald: 6 Pokémon, 12:34 played"
function gbaSaveName(save) {
  const party = save.party.length === 1 ? '1 Pokémon' : `${save.party.length} Pokémon`;
  return `${save.trainer || 'Trainer'}'s ${save.gameName}: ${party}, ${save.playTime} played`;
}
function gbaSaveRow(socket, entry) {
  const row = gbaElement('div', 'path-row gba-socket');
  const text = gbaElement('div');
  const save = entry?.save;
  const label = socket === '2' ? 'Your save' : `Save on socket ${socket}`;
  text.append(gbaElement('strong', '', save && !save.error ? `${label}: ${gbaSaveName(save)}` : label));
  const file = gbaElement('span', 'small-path', save ? save.path : 'None chosen');
  file.title = save?.path || '';
  text.append(file);
  const problem = save?.error || save?.problem || '';
  if (problem) text.append(gbaElement('span', `small-path gba-note${save.error ? ' rom-error' : ''}`, problem));
  const actions = gbaElement('div', 'actions');
  // the Bonus Disc's gift, into a save the launcher can read (WISHMAKER Jirachi: src/wishmaker.js)
  if (save && !save.error) gbaButton(actions, 'Receive Jirachi', () => window.colo.receiveJirachi(socket));
  if (save) gbaButton(actions, 'Remove', () => window.colo.clearGbaFile('save', socket));
  gbaButton(actions, save ? 'Change save' : 'Choose save', () => window.colo.chooseGbaFile('save', socket));
  row.append(text, actions);
  return row;
}
function gbaPakRow(socket, entry) {
  const row = gbaElement('div', 'path-row gba-socket');
  const text = gbaElement('div');
  const rom = entry?.rom;
  text.append(gbaElement('strong', '', `Socket ${socket} Game Pak${rom ? `: ${rom.name || 'Not usable'}` : ''}`));
  text.append(gbaElement('span', 'small-path', rom ? rom.path : entry ? 'None: the game answers from the save' : socket === '2' ? 'Choose your save above first' : 'Choose a save for this socket first'));
  if (rom && (rom.error || rom.warning)) text.append(gbaElement('span', `small-path gba-note${rom.error ? ' rom-error' : ''}`, rom.error || rom.warning));
  const actions = gbaElement('div', 'actions');
  if (rom) gbaButton(actions, 'Remove', () => window.colo.clearGbaFile('rom', socket));
  if (entry) gbaButton(actions, rom ? 'Change Game Pak' : 'Choose Game Pak', () => window.colo.chooseGbaFile('rom', socket));
  else if (socket !== '2') gbaButton(actions, 'Choose save', () => window.colo.chooseGbaFile('save', socket));
  row.append(text, actions);
  return row;
}
// Saves found where emulators keep them, offered while socket 2 has none.
function renderGbaFound(gba) {
  const box = $('gba-found');
  const chosen = new Set(Object.values(gba.sockets).map(entry => entry.save?.path));
  const found = (gbaFound || []).filter(item => !chosen.has(item.path)).slice(0, 5);
  box.hidden = Boolean(gba.sockets['2']) || (!gbaLooking && !found.length);
  if (box.hidden) return;
  const rows = [gbaElement('p', 'helper', gbaLooking ? 'Looking for saves on this computer…' : 'Found on this computer:')];
  for (const item of found) {
    const row = gbaElement('div', 'path-row');
    const text = gbaElement('div');
    text.append(gbaElement('strong', '', `${item.trainer || 'Trainer'}'s ${item.gameName}: ${item.party === 1 ? '1 Pokémon' : `${item.party} Pokémon`}, ${item.playTime} played`));
    const file = gbaElement('span', 'small-path', item.path);
    file.title = item.path;
    text.append(file);
    if (item.problem) text.append(gbaElement('span', 'small-path gba-note', item.problem));
    const actions = gbaElement('div', 'actions');
    gbaButton(actions, 'Use this save', () => window.colo.useGbaSave('2', item.path));
    row.append(text, actions);
    rows.push(row);
  }
  box.replaceChildren(...rows);
}
async function lookForGbaSaves(gba) {
  if (gbaFound || gbaLooking || !window.colo.gbaSuggestions) return;
  gbaLooking = true;
  renderGbaFound(gba);
  try { gbaFound = await window.colo.gbaSuggestions(); } catch (_) { gbaFound = []; }
  gbaLooking = false;
  renderGbaFound(lastGba);
}
let lastGba = { bios: null, sockets: {}, ready: false };
function renderGba(data) {
  const gba = data.gba || { bios: null, sockets: {}, ready: false };
  lastGba = gba;
  gbaBusy = Boolean(data.active);
  $('gba-bios-path').textContent = gba.bios ? `${gba.bios.name || 'Not usable'}: ${gba.bios.path}` : "None: mGBA's own BIOS starts the GBA.";
  $('gba-bios-path').title = gba.bios?.path || '';
  gbaNote('gba-bios-note', gba.bios);
  $('gba-bios-choose').textContent = gba.bios ? 'Change file' : 'Choose file';
  $('gba-bios-clear').hidden = !gba.bios;
  for (const id of ['gba-bios-choose', 'gba-bios-clear']) $(id).disabled = gbaBusy;
  $('gba-backups-path').textContent = gba.backupFolder || '';
  $('gba-backups-path').title = gba.backupFolder || '';
  // socket 2 always; 3 and 4 once they have a save, or under Advanced to add one
  const extra = GBA_SOCKETS.slice(1).filter(socket => gba.sockets[socket]);
  $('gba-save').replaceChildren(gbaSaveRow('2', gba.sockets['2']), ...extra.map(socket => gbaSaveRow(socket, gba.sockets[socket])));
  $('gba-paks').replaceChildren(...GBA_SOCKETS.map(socket => gbaPakRow(socket, gba.sockets[socket])));
  renderGbaFound(gba);
  if (!gba.sockets['2']) lookForGbaSaves(gba);
  const usable = Object.entries(gba.sockets).filter(([, entry]) => !entry.save.error && !entry.rom?.error);
  const problem = usable.map(([, entry]) => entry.save.problem).find(Boolean);
  $('gba-status').textContent = !gba.ready
    ? (Object.keys(gba.sockets).length ? 'This save can\'t be used: choose another.' : 'Choose your save to link a GBA. Until then the game sees no GBA, as with no cable.')
    : problem ? `The game will see your GBA, but won't link yet. ${problem}`
      : usable.some(([, entry]) => entry.rom) ? 'Ready: when the game asks for a Game Boy Advance, it starts with your Game Pak and save.'
        : 'Ready: when the game asks for a Game Boy Advance, it links with your save.';
}
$('gba-bios-choose').addEventListener('click', () => gbaAction(() => window.colo.chooseGbaFile('bios')));
$('gba-bios-clear').addEventListener('click', () => gbaAction(() => window.colo.clearGbaFile('bios')));
$('gba-backups-open').addEventListener('click', () => gbaAction(() => window.colo.openGbaBackups()));

function bindingNote() {
  return bindingMode === 'controller'
    ? 'Choose Change, then press a button on your controller, or hold two together, or pick the button from the list. Esc cancels. '
      + 'In the game the left stick always moves and the right stick is the C-Stick: they light up below as you move them (press a button first if they don\'t, so the launcher sees the controller), and buttons can be added to them too.'
    : 'Choose Change, then press a key. Esc cancels.';
}

// Whether the launcher sees a controller. Chromium shows one only after a button is pressed on it, and some
// it never shows (a Switch Pro Controller can be one), though the game reads them.
function padsSeen() { return [...(navigator.getGamepads ? navigator.getGamepads() : [])].some(Boolean); }

function stopCapture() {
  if (!capture) return;
  capture = null;
  window.removeEventListener('keydown', captureKey, true);
  cancelAnimationFrame(padPoll);
  $('binding-note').textContent = bindingNote();
  renderBindings();
}

// The buttons held right now on every connected controller (standard mapping), as "pad:index".
function heldPadButtons() {
  const held = new Set();
  for (const pad of (navigator.getGamepads ? navigator.getGamepads() : []))
    if (pad) pad.buttons.forEach((button, index) => {
      if (button.pressed || button.value > 0.6) held.add(`${pad.index}:${index}`);
    });
  return held;
}

// The sticks' positions (standard mapping: axes 0-3) on every connected controller, as "pad:axis" -> value.
function stickAxes() {
  const axes = new Map();
  for (const pad of (navigator.getGamepads ? navigator.getGamepads() : []))
    if (pad?.mapping === 'standard') pad.axes.slice(0, 4).forEach((value, index) => axes.set(`${pad.index}:${index}`, value));
  return axes;
}

// Waits for newly pressed controller buttons (ones already held when capture began do not count): two held
// together make a two-button binding (LB + LT), and one let go on its own is a binding by itself. The game can't
// bind a stick (they always move the sticks), so a stick pushed from where it rested says that instead of nothing.
function watchPad(baseline, chord = [], rest = stickAxes()) {
  if (!capture) return;
  const held = heldPadButtons();
  if (!chord.length && [...stickAxes()].some(([axis, value]) => Math.abs(value) > 0.7 && Math.abs(value - (rest.get(axis) ?? 0)) > 0.5))
    $('binding-note').textContent = 'The sticks can\'t be changed: in the game the left stick always moves and the right stick is the C-Stick. Press a button, or Esc to cancel.';
  for (const entry of held) {
    if (baseline.has(entry) || chord.some(item => item.entry === entry)) continue;
    const pad = ColoBindings.padFromIndex(Number(entry.split(':')[1]));
    if (pad) chord.push({ entry, pad });
  }
  const done = chord.length >= 2 || (chord.length === 1 && !held.has(chord[0].entry));
  if (done) {
    bindPad(chord.length >= 2 ? ColoBindings.padCombo(chord[0].pad, chord[1].pad) : chord[0].pad);
    return;
  }
  if (chord.length && capture) $('binding-note').textContent = `${ColoBindings.padLabel(chord[0].pad)}: let go, or press another button with it.`;
  for (const entry of [...baseline]) if (!held.has(entry)) baseline.delete(entry);  // released: may count when pressed again
  padPoll = requestAnimationFrame(() => watchPad(baseline, chord, rest));
}

function captureKey(event) {
  // The controller button list takes its own keys (arrows, Enter); Esc still cancels.
  if (event.target?.classList?.contains('pad-choice') && event.code !== 'Escape') return;
  event.preventDefault();
  event.stopPropagation();
  if (event.repeat) return;
  if (event.code === 'Escape' && !event.shiftKey) { stopCapture(); return; }
  if (bindingMode === 'controller') return;  // waiting for a controller button
  const key = ColoBindings.keyFromCode(event.code);
  if (!key) { $('binding-note').textContent = 'The game cannot read that key. Try another, or Esc to cancel.'; return; }
  bindKey(key);
}

function bindKey(key) {
  const { id, add } = capture;
  const keys = add ? [...ColoBindings.keysFor(keyBindings, id).filter(item => item !== key), key] : [key];
  keyBindings = ColoBindings.normalize({ ...keyBindings, [id]: keys });
  stopCapture();
  saveSettings();
}

function bindPad(pad) {
  const { id, add } = capture;
  const pads = add ? [...ColoBindings.padsFor(padBindings, id).filter(item => item !== pad), pad] : [pad];
  padBindings = ColoBindings.normalizePads({ ...padBindings, [id]: pads });
  stopCapture();
  saveSettings();
}

// The controller's buttons to pick from while waiting for one, for a controller the launcher can't see.
function padChoice() {
  const list = document.createElement('select');
  list.className = 'pad-choice';
  list.setAttribute('aria-label', 'Controller button');
  const option = (value, text) => {
    const item = document.createElement('option'); item.value = value; item.textContent = text; return item;
  };
  list.append(option('', 'or choose…'), ...ColoBindings.PAD_BUTTONS.map(button => option(button.id, button.label)));
  list.addEventListener('change', () => { if (list.value) bindPad(list.value); });
  return list;
}

function startCapture(id, add) {
  stopCapture();
  capture = { id, add };
  window.addEventListener('keydown', captureKey, true);
  if (bindingMode === 'controller') {
    if (!padsSeen())
      $('binding-note').textContent = 'No controller found yet. Press any button on it, or pick the button from the list. Esc cancels.';
    watchPad(heldPadButtons());
  }
  renderBindings();
}

// --- Button prompts (src/prompts.js): the buttons Quick moves shows beside each move, drawn from the bindings
// above. The strips go to the launcher's prompts folder whenever what they show changes.
function promptOptions(styles) {
  return styles.map(({ id, label }) => {
    const option = document.createElement('option'); option.value = id; option.textContent = label; return option;
  });
}
if (globalThis.ColoPrompts) {
  $('buttonPrompts').replaceChildren(...promptOptions(ColoPrompts.STYLES));
  $('promptPad').replaceChildren(...promptOptions(ColoPrompts.PAD_STYLES));
}
let sentPrompts = '';
function renderPrompts() {
  if (!globalThis.ColoPrompts) return;
  const style = $('buttonPrompts').value;
  const strips = Object.fromEntries(ColoPrompts.DRAWN.map(id => [id, ColoPrompts.drawStrip(document, id, keyBindings, padBindings, {}, 4)]));
  const pad = $('promptPad').value;
  // Automatic shows the keyboard and every controller style it can switch to.
  const label = id => ColoPrompts.STYLES.find(item => item.id === id).label;
  const padRows = pad === 'match' ? ['xbox', 'playstation', 'steamdeck', 'nintendo'] : [pad];
  const shown = style === 'auto'
    ? [['keyboard', 'Keyboard'], ...padRows.map(id => [id, pad === 'match' ? `${label(id)} controller` : 'Any controller'])]
    : [[style, label(style)]];
  $('prompt-preview').replaceChildren(...shown.map(([id, text]) => {
    const row = document.createElement('div'); row.className = 'prompt-row';
    const name = document.createElement('span'); name.textContent = text;
    const image = document.createElement('img'); image.src = strips[id].toDataURL('image/png'); image.alt = '';
    row.append(name, image);
    return row;
  }));
  const images = Object.fromEntries(ColoPrompts.DRAWN.map(id => [id, ColoPrompts.drawStrip(document, id, keyBindings, padBindings).toDataURL('image/png')]));
  const signature = JSON.stringify(images);
  if (signature === sentPrompts) return;
  sentPrompts = signature;
  window.colo.savePrompts(images).catch(error => { sentPrompts = ''; showError(error); });
}

// The stick rows' "Left stick" and "Right stick" in controller mode, lit while that stick is pushed their way on a
// controller the launcher sees, so moving a stick shows it's read (the game reads it, whatever is bound). Polled only
// while one is seen: Chromium shows a controller once a button is pressed on it, which starts it again.
let stickLabels = [], stickPoll = 0;
function watchSticks() {
  cancelAnimationFrame(stickPoll);
  if ($('pane-controls').hidden || bindingMode !== 'controller' || !stickLabels.length || !padsSeen()) {
    for (const label of stickLabels) label.classList.toggle('pushed', false);
    return;
  }
  const pushed = ColoBindings.sticksPushed(navigator.getGamepads ? navigator.getGamepads() : []);
  for (const label of stickLabels) label.classList.toggle('pushed', pushed.has(label.dataset.stick));
  stickPoll = requestAnimationFrame(watchSticks);
}

function renderBindings() {
  renderPrompts();
  if (!globalThis.ColoBindings || $('pane-controls').hidden) return;
  const controller = bindingMode === 'controller';
  for (const button of document.querySelectorAll('[data-binding-mode]'))
    button.setAttribute('aria-pressed', String(button.dataset.bindingMode === bindingMode));
  const changed = controller ? padBindings : keyBindings;
  stickLabels = [];
  $('binding-list').replaceChildren(...ColoBindings.CONTROLS.map(({ id, label }) => {
    const row = document.createElement('div');
    row.className = `binding-row${changed[id] ? ' changed' : ''}${capture?.id === id ? ' capturing' : ''}`;
    const name = document.createElement('span'); name.textContent = label;
    const keys = document.createElement('span'); keys.className = 'binding-keys';
    const what = controller ? 'button' : 'key';
    const items = controller ? ColoBindings.padsFor(padBindings, id).map(ColoBindings.padLabel)
      : ColoBindings.keysFor(keyBindings, id).map(ColoBindings.keyLabel);
    const press = controller ? 'a button' : 'a key';
    if (capture?.id === id) {
      keys.textContent = controller && !padsSeen() ? 'No controller seen yet: press a button on it…'
        : capture.add ? `Press ${press} to add…` : controller ? 'Press a button, or two together…' : `Press ${press}…`;
      if (controller) keys.append(padChoice());
    } else {
      // (a stick's direction: the stick, which can't be changed, then any buttons added)
      const stick = controller && ColoBindings.stickFor(id);
      const fixed = stick ? [Object.assign(document.createElement('kbd'), { className: 'binding-fixed', textContent: stick.stick,
        title: `The ${stick.stick.toLowerCase()} always does this in the game, and can't be changed. Buttons added here do it too.` })] : [];
      for (const item of fixed) { item.dataset.stick = id; stickLabels.push(item); }
      if (!items.length && !fixed.length) { keys.textContent = 'None'; keys.classList.add('binding-none'); }
      else keys.replaceChildren(...fixed, ...items.map(text => {
        const item = document.createElement('kbd'); item.textContent = text; return item;
      }));
    }
    const actions = document.createElement('span'); actions.className = 'binding-actions';
    const button = (text, onClick, title) => {
      const item = document.createElement('button'); item.className = 'subtle'; item.textContent = text; item.title = title;
      item.disabled = Boolean(current?.active); item.addEventListener('click', onClick); return item;
    };
    actions.append(button('Change', () => startCapture(id, false), `Use one ${what} instead`),
      button('Add', () => startCapture(id, true), `Add another ${what}`));
    if (changed[id]) actions.append(button('Reset', () => {
      if (controller) { const { [id]: _removed, ...rest } = padBindings; padBindings = rest; }
      else { const { [id]: _removed, ...rest } = keyBindings; keyBindings = rest; }
      renderBindings(); saveSettings();
    }, `Back to the default ${what}s`));
    row.append(name, keys, actions);
    return row;
  }));
  // The button list takes focus, so the keyboard can pick from it too.
  if (capture && controller) $('binding-list').querySelector('.pad-choice')?.focus();
  watchSticks();
}
window.addEventListener('gamepadconnected', () => watchSticks());

// GameCube adapter in Wii U mode (src/gc-adapter.js): shown while one is
// plugged in. The game reads it directly, so the controller bindings above and
// the launcher's own menus don't see it. On Linux the game needs a udev rule to
// open it; Allow access installs one. On Windows, WinUSB from Zadig is the
// driver seen to work, so Get Zadig shows with any other.
function renderGcAdapter(status, message = '') {
  $('gc-adapter-note').hidden = !status?.present;
  if (!status?.present) return;
  const ready = 'The game reads it directly: plug the controller into any port (the first plugged port is player 1). It plays as on a GameCube, so the controller buttons set here and the launcher\'s menus don\'t apply to it.';
  const zadig = 'Install WinUSB for it with Zadig, as Dolphin needs: in Zadig choose WUP-028 (tick Options → List All Devices if it isn\'t there), pick WinUSB and press Replace Driver, then unplug the adapter and plug it in again.';
  const hid = status.readable && status.driver === 'HID';
  $('gc-adapter-text').textContent = hid ? `Plugged in, with Windows' own driver. ${ready} If the controller does nothing in the game: ${zadig}`
    : status.readable ? `Plugged in and ready. ${ready}`
    : status.fix === 'udev' ? 'Plugged in, but Linux doesn\'t let the game open it yet. Allow access adds a udev rule for it (as Dolphin needs), which asks for your password.'
    : status.fix === 'driver' && status.driver ? `Plugged in, but Windows hasn't started it (its status is ${status.status || 'unknown'}), so the game can't read it. ${zadig}`
    : status.fix === 'driver' ? `Plugged in, but Windows has no working driver for it. ${zadig}`
    : 'Plugged in, but the game needs libusb to read it on a Mac. Install it with Homebrew: brew install libusb.';
  $('gc-adapter-actions').hidden = status.readable && !hid;
  $('gc-adapter-allow').hidden = status.fix !== 'udev';
  $('gc-adapter-copy').hidden = status.fix !== 'udev';
  $('gc-adapter-zadig').hidden = !(hid || status.fix === 'driver');
  $('gc-adapter-helper').textContent = message;
}
async function loadGcAdapter(message) {
  try { renderGcAdapter(await window.colo.gcAdapterStatus(), message); }
  catch (error) { renderGcAdapter({ present: true, readable: false }, error.message || String(error)); }
}
$('gc-adapter-check').addEventListener('click', () => loadGcAdapter());
$('gc-adapter-zadig').addEventListener('click', () => window.colo.openZadig().catch(error => loadGcAdapter(errorText(error))));
$('gc-adapter-allow').addEventListener('click', async () => {
  $('gc-adapter-allow').disabled = true;
  try {
    const result = await window.colo.allowGcAdapter();
    renderGcAdapter(result.status, result.ok
      ? (result.status.readable ? 'Access allowed.' : 'The rule is installed. Unplug the adapter and plug it in again, then choose Check again.')
      : `Not changed: ${result.reason}. Copy the terminal command and run it in a terminal instead.`);
  } catch (error) { $('gc-adapter-helper').textContent = error.message || String(error); }
  finally { $('gc-adapter-allow').disabled = false; }
});
$('gc-adapter-copy').addEventListener('click', async () => {
  await window.colo.copyGcAdapterCommand();
  $('gc-adapter-helper').textContent = 'Copied. Paste it into a terminal, then unplug the adapter, plug it in again and choose Check again.';
});

$('reset-bindings').addEventListener('click', () => {
  stopCapture();
  if (bindingMode === 'controller') padBindings = {}; else keyBindings = {};
  renderBindings(); saveSettings();
});
for (const button of document.querySelectorAll('[data-binding-mode]'))
  button.addEventListener('click', () => {
    stopCapture();
    bindingMode = button.dataset.bindingMode;
    $('binding-note').textContent = bindingNote();
    renderBindings();
  });
for (const button of document.querySelectorAll('[data-close-modal]'))
  button.addEventListener('click', () => button.closest('dialog').close());

function showActivityLog() {
  closeModal();
  setConsoleOpen(true);
  const log = $('log');
  log.scrollTop = log.scrollHeight;
  log.focus();
}
// The activity log is a drawer under the page, opened from the status bar on any page. It pushes the
// page up rather than covering it; expanded, it takes the page's whole height.
function setConsoleOpen(open) {
  consoleOpen = open;
  if (!open) consoleExpanded = false;
  $('activity-log').hidden = !open;
  $('activity-log').classList.toggle('is-expanded', consoleExpanded);
  $('shell').classList.toggle('log-expanded', open && consoleExpanded);
  $('toggle-activity-log').classList.toggle('is-open', open);
  $('toggle-activity-log').setAttribute('aria-expanded', String(open));
  $('toggle-activity-log').title = open ? 'Hide activity log' : 'Show activity log';
  $('expand-activity-log').setAttribute('aria-pressed', String(consoleExpanded));
  $('expand-activity-log').setAttribute('aria-label', consoleExpanded ? 'Restore activity log' : 'Expand activity log');
  $('expand-activity-log').title = consoleExpanded ? 'Restore activity log' : 'Expand activity log';
  if (open && consoleFollowing) $('log').scrollTop = $('log').scrollHeight;
}
function setConsoleFollowing(follow) {
  consoleFollowing = follow;
  $('follow-activity-log').setAttribute('aria-pressed', String(follow));
  $('follow-activity-log').textContent = follow ? 'Following output' : 'Follow output';
  if (follow) $('log').scrollTop = $('log').scrollHeight;
}
$('toggle-activity-log').addEventListener('click', () => setConsoleOpen(!consoleOpen));
$('close-activity-log').addEventListener('click', () => setConsoleOpen(false));
$('expand-activity-log').addEventListener('click', () => {
  consoleExpanded = !consoleExpanded;
  setConsoleOpen(true);
});
$('follow-activity-log').addEventListener('click', () => setConsoleFollowing(!consoleFollowing));
$('log').addEventListener('scroll', () => {
  if (consoleOpen && consoleFollowing && $('log').scrollHeight - $('log').scrollTop - $('log').clientHeight > 24)
    setConsoleFollowing(false);
});
for (const id of ['view-build-log', 'view-activity-log', 'message-view-log'])
  $(id).addEventListener('click', showActivityLog);
$('message-close').addEventListener('click', () => setMessage(''));
$('save-activity-log').addEventListener('click', () => window.colo.saveActivityLog().catch(showError));
$('copy-activity-log').addEventListener('click', async () => {
  const button = $('copy-activity-log'), result = $('copy-log-result');
  button.disabled = true;
  button.textContent = 'Copy log';
  result.textContent = '';
  try {
    await window.colo.copyActivityLog();
    result.textContent = 'Full session copied.';
    button.textContent = 'Copied';
  } catch (error) {
    setConsoleOpen(true);
    result.textContent = `Could not copy log: ${errorText(error)}`;
  } finally {
    button.disabled = false;
  }
});

function setMessage(text, error = false) {
  const box = $('message');
  $('message-text').textContent = text || '';
  $('message-view-log').hidden = !error || !text;
  renderOpenglOffer();
  renderCloseGameOffer();
  box.hidden = !text;
  box.classList.toggle('error', error);
  if (text && error) {
    consoleFailed = true;
    renderConsoleState(current?.active);
    setConsoleOpen(true);
  }
}

function badge(id, label, good = false, warn = false) {
  const element = $(id);
  element.textContent = label;
  element.className = `badge${good ? ' good' : warn ? ' warn' : ''}`;
}

function taskName(label) {
  if (!label) return 'Nothing running';
  if (isGameLabel(label)) return 'Game running';
  if (label.startsWith('Build ')) return 'Setting up your game';
  if (label.startsWith('Download port') || label.startsWith('Download decomp') || label.startsWith('Download renderer')) return 'Downloading setup files';
  if (label.startsWith('Download build') || label.startsWith('Prepare build') ||
      label.startsWith('Unpack build') || label.startsWith('Update private')) return 'Preparing build tools';
  if (label === 'Install HD textures') return 'Downloading HD textures';
  if (label === 'Install Battle Revolution HD textures') return 'Downloading Battle Revolution HD textures';
  if (label === 'Preview cleanup') return 'Checking removable files';
  if (label === 'Clean build output') return 'Freeing up space';
  return label;
}

function backupReason(reason) {
  return ({ manual: 'Manual backup', 'before-play': 'Before playing', 'after-play': 'After playing',
    'before-restore': 'Before restoring', 'before-dolphin-import': 'Before importing', 'before-cleanup': 'Before cleanup',
    'before-port-update': 'Before update', 'before-tools-change': 'Before changing build tools',
    'before-moving-xd-save': 'Before moving the XD save', 'before-edit': 'Before editing a Pokémon' })[reason] || 'Backup';
}

function needsTextureDownload(data) {
  return data.repoReady && !data.hdVisualsReady;
}

function requiredStep(data) {
  if (data.repoReady && data.romReady && (data.config.completedSetup || data.binaryReady)) return 0;
  if (!data.repoReady || !data.tools.ready) return 1;
  if (!data.romReady) return 2;
  if (!data.binaryReady || needsTextureDownload(data)) return 3;
  return 0;
}

function showWizardStep(data) {
  const required = requiredStep(data);
  if (required === 0) wizardStep = 0;
  else if (wizardStep === null || wizardStep === 0 || wizardStep > required) wizardStep = required;
  const ready = wizardStep === 0;
  const downloadTextures = ready && data.binaryReady && needsTextureDownload(data);
  const home = $('page-home');
  const show = () => {
    home.classList.toggle('ready-mode', ready);
    // a panel over the art (the setup steps): the chosen game's logo goes small to the top for it (layoutPlayStage)
    home.classList.toggle('has-panel', !ready);
    $('setup-flow').hidden = ready;
    $('home-title').textContent = ready ? chosenGame(data).name : 'Set up your game';
    // ready, the game's logo or name above says which game it is; the heading stays for screen readers
    $('home-title').classList.toggle('visually-hidden', ready);
    $('home-description').textContent = ready
      ? downloadTextures ? 'Set up HD visuals to finish setup.'
        : !data.binaryReady ? `This version of the game is not set up yet. Prepare & play gets it ready and starts it, or ▾ Prepare only gets it ready for later.`
        : data.game.needsUpdate ? `Game update${data.game.availableVersion ? ` ${data.game.availableVersion}` : ''} is ready. Your saves carry over.` : 'Ready when you are.'
      : "Three steps, then you're ready to play.";
  };
  if (home.classList.contains('has-panel') === ready) tweenPlayStage(show, { carry: true }); else show();
  $('setup-install-description').textContent = data.config.settings.textures && !data.texturesInstalled
    ? "We'll download HD textures, then build a playable copy of the game on your computer. This can take a while."
    : "We'll build a playable copy of the game on your computer. This can take a while.";
  $('setup-download-title').textContent = data.repoReady ? 'Download build tools' : 'Download setup files';
  $('setup-download-description').textContent = data.repoReady
    ? 'The setup files are ready. Download the tools needed to prepare your game.'
    : "We'll get the files and tools needed to prepare your own disc. The game is not included.";
  const needsMacTools = data.platform.id === 'macos' && !data.tools.appleReady;
  $('mac-setup-help').hidden = !needsMacTools;
  $('switchHidapi-row').hidden = data.platform.id !== 'macos';
  $('mac-tools-settings').hidden = data.platform.id !== 'macos';
  // The build tools go to the launcher's data folder, not the install location: say where.
  $('tool-location-note').textContent = data.portable
    ? `Setup files and tools download to the ${data.portableFolder} folder beside the launcher.`
    : needsMacTools ? 'This Mac needs Apple’s tools first. Open Mac setup help to get started.'
      : `Build tools (a few GB) download to ${data.toolsFolder || "the launcher's own folder"}${data.repoReady ? '' : ', not to the install location'}.`;
  if (needsMacTools) {
    $('setup-download-title').textContent = 'Prepare this Mac';
    $('setup-download-description').textContent = 'Check the tools needed before downloading and preparing your game.';
  }
  $('repo-location').hidden = data.repoReady;
  // The portable launcher keeps everything in its own folder, so there is no location to choose.
  $('choose-location').hidden = data.repoReady || data.portable;
  $('choose-repo-settings').hidden = data.portable;
  for (let step = 1; step <= 3; step++)
    $(`setup-step-${step}`).hidden = ready || step !== wizardStep;
  if (ready) $('play').textContent = downloadTextures
    ? setupPending || data.active?.label === 'Install HD textures' ? 'Setting up…' : 'Finish HD setup'
    : !data.binaryReady ? '▶  Prepare & play'
      : data.game.needsUpdate && data.config.settings.autoUpdate ? '↻  Update & play' : '▶  Play';
  else {
    $('step-count').textContent = `Step ${wizardStep} of 3`;
    document.querySelectorAll('.setup-progress-track i').forEach((segment, index) => {
      segment.classList.toggle('complete', index + 1 < wizardStep);
      segment.classList.toggle('current', index + 1 === wizardStep);
    });
    $('play').textContent = setupPending
      ? wizardStep === 1 ? 'Downloading…' : wizardStep === 2 ? 'Choosing…' : 'Setting up…'
      : wizardStep === 1 ? needsMacTools ? 'Set up Mac tools' : data.repoReady && data.tools.ready ? 'Continue'
        : data.repoReady ? 'Download build tools' : 'Download setup files'
        : wizardStep === 2 ? data.romReady ? 'Continue' : 'Choose disc image' : 'Begin setup';
  }
}

let playMenuOpen = false;
function renderPlayMenu(data) {
  const prepare = !data.binaryReady, update = data.game.needsUpdate && !prepare, hd = needsTextureDownload(data) && !prepare;
  const auto = data.config.settings.autoUpdate, next = data.game.availableVersion ? ` ${data.game.availableVersion}` : '';
  const name = 'the game';
  const [kind, label, detail] = prepare ? ['update', 'Prepare & play', `Set up ${name}, then start`]
    : hd ? ['hd', 'Finish HD setup', update && auto ? `Update to${next} and set up HD, then start` : 'Set up HD visuals, then start']
    : update && auto ? ['update', 'Update & play', `Install${next}, then start`]
      : ['play', 'Play', update ? 'Start without updating' : 'Start the game'];
  $('menu-default').dataset.kind = kind;
  $('menu-default-label').textContent = label;
  $('menu-default-detail').textContent = detail;
  $('menu-update-play').hidden = !update || auto;
  $('menu-update-play-detail').textContent = `Install${next}, then start`;
  $('menu-update-only').hidden = !update && !prepare;
  $('menu-update-only-label').textContent = prepare ? 'Prepare only' : 'Update only';
  $('menu-update-only-detail').textContent = prepare ? `Set up ${name}, play later` : `Install${next}, play later`;
  $('menu-play-now').hidden = !(update && auto) && !hd;
  const later = [update ? 'update' : '', hd ? 'HD visuals' : ''].filter(Boolean).join(' and ');
  $('menu-play-now-detail').textContent = `${later.charAt(0).toUpperCase()}${later.slice(1)} later`;
  $('play-menu-note').hidden = !update;
  const shortcut = data.appMenuAction;
  $('menu-app').hidden = !shortcut;
  $('menu-app-label').textContent = shortcut === 'remove' ? 'Remove from app menu'
    : shortcut === 'update' ? 'Update app menu shortcut' : 'Add to app menu';
  $('menu-app-detail').textContent = shortcut === 'remove' ? 'Remove only the shortcut under Games'
    : shortcut === 'update' ? 'Use this AppImage for the shortcut under Games' : `Start ${chosenGame(data).name} from Games`;
  const others = Object.entries({ 'menu-update-play': 'Update & play', 'menu-update-only': $('menu-update-only-label').textContent, 'menu-play-now': 'Play now' })
    .filter(([id]) => !$(id).hidden).map(([, item]) => item);
  if (shortcut && shortcut !== 'remove') others.push($('menu-app-label').textContent);
  // ▾ only when the menu has more than Play itself
  const offered = data.romReady && wizardStep === 0 && (others.length > 0 || shortcut === 'remove');
  $('play-more').hidden = !offered;
  $('play').classList.toggle('has-more', offered);
  $('play-more').disabled = Boolean(data.active) || setupPending;
  if (playMenuOpen && (!offered || $('play-more').disabled)) $('play-menu').hidePopover();
  $('play-more-hint').hidden = !offered || !others.length || Boolean(data.active);
  $('play-more-hint').textContent = `▾ for ${new Intl.ListFormat('en', { type: 'disjunction' }).format(others)}`;
}

// A task shows its progress under Play and in the status bar; the activity log opens by itself only
// when something fails (setMessage, appendLog).
function renderActivity(active) {
  renderGuideBuild(active);
  if (active && !consoleWasActive) consoleFailed = false;
  consoleWasActive = Boolean(active);
  renderConsoleState(active);
  const working = Boolean(active) && !isGameLabel(active.label);
  $('task-progress').hidden = !working;
  $('status-progress').hidden = !working || !Number.isFinite(active.percent);
  if (!$('status-progress').hidden) $('status-progress-fill').style.width = `${active.percent}%`;
  $('activity-label').textContent = taskName(active?.label);
  $('stop').hidden = !active?.canStop;
  $('stop').textContent = isGameLabel(active?.label) ? 'Stop game'
    : active?.label.startsWith('Build ') ? 'Stop build' : 'Stop task';
  $('view-build-log').textContent = active?.label.startsWith('Build ') ? 'View build log' : 'View activity';
  const pbrNote = pbrProgress(active);
  if (pbrNote) $('pbr-note').textContent = pbrNote;
  const usumNote = usumProgress(active);
  if (usumNote) $('usum-note').textContent = usumNote;
  if (current) { renderPbrBanner({ ...current, active }); renderUsumBanner({ ...current, active }); }
  $('task-status').textContent = active ? taskName(active.label)
    : current?.binaryReady && needsTextureDownload(current) ? 'HD setup needed'
    : current?.game.needsUpdate && current.config.completedSetup ? 'Update ready'
    : $('page-home').classList.contains('ready-mode') ? 'Ready to play' : 'Finish setup to play';
  if (!working) return;
  $('progress-title').textContent = taskName(active.label);
  $('progress-detail').textContent = active.detail || 'Working…';
  const seconds = Math.max(0, Math.floor((Date.now() - active.startedAt) / 1000));
  $('progress-time').textContent = `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, '0')}`;
  const known = Number.isFinite(active.percent);
  $('progress-percent').textContent = known ? `${active.percent}%` : '';
  $('progress-track').classList.toggle('indeterminate', !known);
  $('progress-fill').style.width = known ? `${active.percent}%` : '';
  if (known) $('progress-track').setAttribute('aria-valuenow', String(active.percent));
  else $('progress-track').removeAttribute('aria-valuenow');
}

function renderConsoleState(active) {
  const badge = $('console-state');
  badge.textContent = consoleFailed ? 'Error' : active ? 'Live' : 'Idle';
  for (const element of [badge, $('toggle-activity-log')]) {
    element.classList.toggle('is-live', Boolean(active) && !consoleFailed);
    element.classList.toggle('is-error', consoleFailed);
  }
}

// The two games of the Play page: a side of the art each, split by a diagonal that gives the chosen one most of the
// window (style.css #game-art), and a button each over its side: its logo from the disc, or its name (layoutPlayStage).
const GAME_IDS = ['colosseum', 'xd'];
function showChosenGame(id) {
  const show = () => {
    $('game-art').dataset.active = id;
    for (const each of GAME_IDS) $(`game-${each}`).setAttribute('aria-pressed', String(each === id));
  };
  // the logos move with the line (tweenPlayStage)
  if ($('game-art').dataset.active !== id) tweenPlayStage(show); else show();
}

// The game picker, and what the chosen game has: its disc, and the tabs and settings of features it doesn't have hidden.
// The Pokédex and the Jukebox read the chosen game's disc, so they start again when another game is chosen; the Pokédex
// also refreshes whenever battle rules, generation Pokémon, Fairy type, Customize rules or asset settings change.
let renderedGame = null, renderedPokedexKey = null;
function pokedexKey(data) {
  const chosen = chosenGame(data), settings = data.config?.settings || {};
  const changes = settings.mechanicChanges && typeof settings.mechanicChanges === 'object'
    ? Object.keys(settings.mechanicChanges).sort().map(key => [key, settings.mechanicChanges[key]])
    : [];
  const gens = Array.isArray(settings.generationPokemon) ? [...settings.generationPokemon].sort() : [];
  return JSON.stringify([
    chosen.id,
    data.config?.rom || '',
    data.config?.games?.colosseum?.rom || '',
    Number(settings.battleRules) || 3,
    gens,
    Boolean(settings.fairyType),
    changes,
    `${settings.ownModels}/${settings.gen4Models}/${settings.laterModels}`,
    Boolean(settings.textures),
    data.pbr?.made || 0,
    data.usum?.made || 0,
    data.modelRevision || 0
  ]);
}
function renderGame(data) {
  const chosen = chosenGame(data), locked = Boolean(data.active) || setupPending, dexKey = pokedexKey(data);
  if (renderedGame && renderedGame !== chosen.id) window.coloJukebox?.reset?.();
  if (renderedPokedexKey && renderedPokedexKey !== dexKey) {
    window.coloPokedex?.reset?.();
    window.coloPokemon?.resetDex?.();
  }
  renderedGame = chosen.id;
  renderedPokedexKey = dexKey;
  showChosenGame(choosingGame || chosen.id);
  for (const id of GAME_IDS) $(`game-${id}`).disabled = locked;
  // the art can't be clicked to choose either while a task runs
  $('game-art').classList.toggle('locked', locked);
  $('setup-disc-description').textContent = `Select a file from your own North American ${chosen.name} disc (${chosen.discId}). Use an .iso or .gcm file.`;
  // Dolphin's name for the game's save (gci-save.js exportName)
  const gciName = chosen.id === 'xd' ? '01-GXXE-PokemonXD.gci' : '01-GC6E-pokemon_colosseum.gci';
  $('dolphin-import-help').textContent = `Drop your North American ${chosen.name} .gci save here, or the folder it is in, or choose it. Dolphin names it ${gciName}. Your current saves are backed up before importing.`;
  renderGenerationsText(data, chosen);
  renderPokemonText(chosen);
  renderGbaText(chosen);
  for (const node of document.querySelectorAll('[data-feature]')) node.classList.toggle('feature-off', !gameHas(data, node.dataset.feature));
  $('mints-setting').hidden = data.mintsSupported === false;
  // split-screen co-op's player 2: Michael is XD's own hero; Colosseum's game picks another for a save made in XD
  $('coop-michael').hidden = chosen.id !== 'xd';
  if (chosen.id !== 'xd' && $('coopHero').value === 'michael') $('coopHero').value = 'auto';
  if (!settingsTabShown(settingsTab)) settingsTab = 'gameplay';
  if (pages[page] && !gameHas(data, { pokedex: 'pokedex', jukebox: 'jukebox', online: 'online', customize: 'customize', story: 'storyEditor' }[page] || '')) showPage('play');
}

// Later generations, as each game has them: Colosseum's own, with packs and Battle Revolution assets; another game's are
// made from Colosseum's disc (main.js prepareGenerations), and its Pokémon look as the ones standing in for them.
// The battle rules' note, in a sentence for the rules chosen (renderMechanics), and whose online battles play by them
const RULES_NOTES = {
  3: game => `${game}'s own battle rules.`,
  4: () => 'Moves are physical or special by themselves, as in Diamond and Pearl.',
  6: () => 'X and Y\'s damage, critical hits and status, hidden abilities and the Fairy type.',
  7: () => 'Sun and Moon\'s moves, abilities, items and Z-Moves, with X and Y\'s on top of them.',
};
let rulesGame = { own: true, name: 'Colosseum' };
function renderRulesNote(rules) {
  $('battle-rules-note').textContent = `${(RULES_NOTES[rules] || RULES_NOTES[3])(rulesGame.name)} ${rulesGame.own
    ? 'Online battles use the room\'s rules.' : `${rulesGame.name}'s online battles use Gen 3 rules for now.`}`;
}
function renderGenerationsText(data, chosen) {
  // Colosseum's own (with the Pokédex and the randomizer), or another game's, made from Colosseum's disc
  const own = chosen.id === 'colosseum';
  rulesGame = { own, name: chosen.shortName };
  renderRulesNote(Number(data.config?.settings?.battleRules) || 3);
  $('battle-rules-gen3').textContent = `${chosen.shortName} (Gen 3)`;
  // another game's story gives none yet, but its randomizer can choose them
  const story = gameHas(data, 'randomizer') ? 'The randomizer can choose them.' : `Nothing in ${chosen.shortName}'s story gives you one yet.`;
  // where their models come from is Pokémon models' choice, below: without one each is Substitute's doll
  const looks = gameHas(data, 'pbrAssets') ? 'Their models come from your choice under Pokémon models; until one is made, each is a Substitute doll.'
    : `Each one looks and sounds like a Pokémon of ${chosen.shortName} standing in for it.`;
  $('generation4-note').textContent = own
    ? `Adds the 107 Pokémon from Turtwig to Arceus and their moves, for the randomizer and the Pokédex. ${looks}`
    : `Adds the 107 Pokémon from Turtwig to Arceus and their moves. ${story} ${looks}`;
  // generations 5 and 6's play their own moves and abilities only under X and Y battle rules
  const xy = 'Their own moves and abilities play only under X and Y battle rules.';
  const usumLooks = looks;
  $('generation6-note').textContent = own
    ? `Adds the 228 Pokémon from Victini to Volcanion and their moves, for the Pokédex. ${xy} ${usumLooks}`
    : `Adds the 228 Pokémon from Victini to Volcanion and their moves. ${story} ${xy} ${usumLooks}`;
  // generation 7's play their own moves and abilities only under Sun and Moon battle rules
  const sm = 'Their own moves and abilities play only under Sun and Moon battle rules.';
  $('generation7-note').textContent = own
    ? `Adds the 86 Pokémon from Rowlet to Zeraora and their moves, for the Pokédex. ${sm} ${usumLooks}`
    : `Adds the 86 Pokémon from Rowlet to Zeraora and their moves. ${story} ${sm} ${usumLooks}`;
  // made from Colosseum's disc, which has to be set up first
  $('generations-disc-note').hidden = own || data.teamDiscReady !== false;
  $('generations-disc-note').textContent = `Later generations in ${chosen.shortName} are made from your Pokémon Colosseum disc. Choose Colosseum on the Play page and set up its disc first; until then ${chosen.shortName} plays by Gen 3 rules.`;
}

// The GBA link, as each game has it: Colosseum registers a team and gives Poké Coupons; XD only trades, at the Trade
// Center (host/xd/gbalink.c)
let gbaIntro = null;
function renderGbaText(chosen) {
  gbaIntro ??= $('gba-intro').textContent;
  $('gba-intro').textContent = chosen.id === 'xd'
    ? 'Link your Pokémon Ruby, Sapphire, Emerald, FireRed or LeafGreen save to XD, as the GCN-GBA cable did, and trade at the Trade Center in a Pokémon Center\'s basement. Use socket 2. Choose the save your emulator keeps: the game reads it, and writes trades back into it, with a backup first. Save in a Pokémon Center on the GBA first.'
    : gbaIntro;
}

// Shiny Shadow Pokémon, choosing starters and the randomizer, as each game has them: XD's Shadow Pokémon could never be
// shiny, its starter is one Eevee, and its gifts are trades and Mt. Battle's Johto starters (host/shiny.c,
// host/starters.c, host/randomizer.c).
const POKEMON_TEXT = {};
const XD_RANDOMIZER_TEXT = {
  'randomizer-starters-title': 'Starter',
  'randomizer-starters-note': 'Your first Pokémon, instead of Eevee.',
  'randomizer-shadow-note': 'Every Shadow Pokémon you can snag. Each is a different species, and keeps its trainer and its level. Lugia and the Shadow Togepi you\'re given stay as they are.',
  'randomizer-trainers-note': 'Everything else trainers send out, in the story, on Mt. Battle and in the Orre Colosseum. Quick Battle and the battle CDs stay as they are.',
  'randomizer-gifts-note': 'The Pokémon traded to you in the story, and Mt. Battle\'s Chikorita, Cyndaquil and Totodile. Poké Spot Pokémon stay as they are.'
};
function renderPokemonText(chosen) {
  for (const id of ['shiny-shadow-note', 'shiny-odds-note', 'choose-starters-title', 'choose-starters-note', 'partner-pass-title', 'partner-pass-note', ...Object.keys(XD_RANDOMIZER_TEXT)]) POKEMON_TEXT[id] ??= $(id).textContent;
  const xd = chosen.id === 'xd';
  for (const [id, text] of Object.entries(XD_RANDOMIZER_TEXT)) $(id).textContent = xd ? text : POKEMON_TEXT[id];
  // XD's game has no Pokémon packs' own Pokémon to choose (host/randomizer.c ignores the option there)
  $('randomizer-packs-row').hidden = xd;
  $('shiny-shadow-note').textContent = xd
    ? 'A Shadow Pokémon can be shiny, at the Shiny odds below, and looks it in battle before you snag it. The original XD never makes them shiny. Each one\'s chance is decided when you first meet it in battle.'
    : POKEMON_TEXT['shiny-shadow-note'];
  $('shiny-odds-note').textContent = xd
    ? 'How likely a Pokémon you can get is to be shiny; 1 in 8192 is the original game\'s odds. It counts for your starter, Poké Spot Pokémon (decided as one arrives at the spot) and, with Show shiny Shadow Pokémon on, Shadow Pokémon (decided when you first meet one in battle). Munchlax, Bonsly and the Pokémon you\'re given that are never shiny stay that way.'
    : POKEMON_TEXT['shiny-odds-note'];
  $('choose-starters-title').textContent = xd ? 'Choose starter' : POKEMON_TEXT['choose-starters-title'];
  $('choose-starters-note').textContent = xd
    ? 'After you enter your name for a New Game, the game asks whether to begin with Eevee. Say No to pick any Pokémon instead, at level 10. A randomized game that randomizes the starter doesn\'t ask.'
    : POKEMON_TEXT['choose-starters-note'];
  $('partner-pass-title').textContent = xd ? 'Walk through Jovi' : POKEMON_TEXT['partner-pass-title'];
  $('partner-pass-note').textContent = xd
    ? 'Michael walks straight through Jovi, or whoever is following him, instead of getting stuck behind her, as on narrow stairs. She still follows him as before.'
    : POKEMON_TEXT['partner-pass-note'];
}

// The line moves across as the game is chosen, before the launcher has switched to it; a failure puts it back.
let choosingGame = null;
async function chooseGame(id) {
  if (chosenGame(current).id === id || choosingGame || $(`game-${id}`).disabled) return;
  setMessage('');
  choosingGame = id;
  showChosenGame(id);
  try {
    const result = await window.colo.selectGame(id);
    wizardStep = null;
    if (result?.config) refresh(result);
    await sync();
    // each game has its own Steam shortcut, so the banner follows the game
    await refreshSteamBanner();
  } catch (error) { showError(error); }
  finally {
    choosingGame = null;
    if (current) renderGame(current);
  }
}
// The other game: what a controller's X (or Square) does on the Play page.
function switchGame() { chooseGame(GAME_IDS.find(id => id !== chosenGame(current).id)); }
for (const id of GAME_IDS) {
  $(`game-${id}`).addEventListener('click', () => chooseGame(id));
  // the side of the art not chosen is the other game's, to click (the chosen side's clicks do nothing)
  $(`game-art-${id}`).addEventListener('click', () => { if (page === 'play' && !consoleExpanded) chooseGame(id); });
}

// Each game's logo, read from its own disc by the launcher (main.js gameLogos), in place of its name:
// asked for again when a disc, the language or the HD textures change. A game without a disc, or whose logo couldn't
// be read, keeps its name.
let logoKey = null;
function logoState(config = {}) {
  const chosen = config.game || GAME_IDS[0];
  return JSON.stringify([GAME_IDS.map(id => (id === chosen ? config.rom : config.games?.[id]?.rom) || ''),
    config.settings?.language || 'en', Boolean(config.settings?.textures)]);
}
function showLogos(logos) {
  for (const id of GAME_IDS) {
    const url = typeof logos?.[id] === 'string' && logos[id].startsWith('data:image/') ? logos[id] : null, logo = $(`game-logo-${id}`);
    if (url) logo.src = url; else logo.removeAttribute('src');
    logo.hidden = !url;
    $(`game-${id}`).classList.toggle('has-logo', Boolean(url));
  }
}
async function syncLogos(config) {
  const key = logoState(config);
  if (key === logoKey || !window.colo.gameLogos) return;
  logoKey = key;
  let logos = null;
  try { logos = await window.colo.gameLogos(); } catch (_) { /* the names stay */ }
  if (key === logoKey) showLogos(logos);
}

// Where the logos and the headline go on the Play page (play-stage.js has the rules): measured from the window, the
// page, Play and any banner, and set as --x, --y and --w on each game's button, and --x, --top and --max on the
// headline. Asked again when the window or Play changes size, a logo loads, or the page is refreshed.
function stageGeometry() {
  const home = $('page-home'), viewport = home.parentElement;
  if (home.hidden || !viewport || typeof window.getComputedStyle !== 'function') return null;
  const shell = $('shell').getBoundingClientRect(), page = home.getBoundingClientRect();
  if (!shell.width || !shell.height || !page.width) return null;
  // the page's own heights are from its top, and the window's across from its left; the page as it is when it isn't
  // scrolled (setting up, it can be)
  const scroll = viewport.scrollTop || 0, pageTop = page.top + scroll - shell.top;
  const across = box => ({ left: box.left - shell.left, right: box.right - shell.left });
  const play = $('launch-panel').getBoundingClientRect(), banner = $('add-to-steam'), bannerBox = banner.getBoundingClientRect();
  const aspect = {};
  for (const id of GAME_IDS) {
    const logo = $(`game-logo-${id}`);
    aspect[id] = !logo.hidden && logo.naturalWidth > 0 && logo.naturalHeight > 0 ? logo.naturalWidth / logo.naturalHeight : 0;
  }
  return {
    W: shell.width, H: shell.height, pageTop, active: $('game-art').dataset.active, panel: home.classList.contains('has-panel'), aspect,
    play: { ...across(play), top: play.top - page.top },
    // the window's foot
    visibleBottom: viewport.getBoundingClientRect().bottom - page.top - scroll - 8,
    banner: !banner.hidden && bannerBox.height ? { ...across(bannerBox), top: bannerBox.top - page.top, bottom: bannerBox.bottom - page.top } : null,
    band: parseFloat(window.getComputedStyle(home).paddingTop) || 0,
    headlineHeight: $('home-headline').offsetHeight || 0,
    origin: { x: $('game-picker').getBoundingClientRect().left - shell.left, page: page.left - shell.left }
  };
}
// full: measured with the banner whole (its second line), then shortened if the headline needs the room
function layoutPlayStage(full = true) {
  if (full) $('add-to-steam').classList.remove('compact');
  const geometry = stageGeometry();
  if (!geometry || !window.ColoPlayStage) return false;
  let places = window.ColoPlayStage.layout(geometry);
  const headline = $('home-headline'), px = value => `${Math.round(value * 10) / 10}px`;
  const placeHeadline = () => {
    const at = places.headline || { cx: places[geometry.active].cx };
    headline.style.setProperty('--x', px(at.cx - geometry.origin.page));
    if (places.headline) { headline.style.setProperty('--top', px(at.top)); headline.style.setProperty('--max', px(at.maxWidth)); }
    else headline.style.setProperty('--max', '');
  };
  placeHeadline();
  // setting up beside the chosen game's banner: the banner keeps only its title when the headline wouldn't fit in one line
  const banner = $('add-to-steam');
  if (geometry.panel && !banner.hidden) {
    headline.style.maxWidth = 'none';
    const wide = headline.offsetWidth;
    headline.style.maxWidth = '';
    if (full && places.headline && wide > places.headline.maxWidth) { banner.classList.add('compact'); return layoutPlayStage(false); }
  }
  // the headline wraps to the width it is given, which moves the logo above it: once more with its new height
  if (places.headline && Math.abs((headline.offsetHeight || 0) - geometry.headlineHeight) > 1) {
    places = window.ColoPlayStage.layout({ ...geometry, headlineHeight: headline.offsetHeight || 0 });
    placeHeadline();
  }
  for (const id of GAME_IDS) {
    const place = places[id], tab = $(`game-${id}`);
    tab.style.setProperty('--x', px(place.cx - geometry.origin.x));
    tab.style.setProperty('--y', px(place.cy - place.h / 2));
    tab.style.setProperty('--w', px(place.w));
  }
  $('page-home').classList.add('stage-placed');
  return true;
}

// Moving between places (another game chosen, or a panel coming or going) is a tween of the same .75 s and easing as the
// line (style.css --tween): each part is put in its new place at once, then drawn from where it was by a transform that
// eases away. Logos grow or shrink as they go; the rest slides. Reduced motion: no tween.
const STAGE_TWEEN = { duration: 750, easing: 'cubic-bezier(.7, 0, .25, 1)' };
let stageAnimations = [];
const stageParts = () => [...GAME_IDS.flatMap(id => [$(`game-mark-${id}`), $(`game-state-${id}`)]), $('home-headline'), $('setup-flow'), $('launch-panel')];
function reducedMotion() { return Boolean(window.matchMedia?.('(prefers-reduced-motion: reduce)').matches); }
// carry: a change during a tween (a panel coming as the other game is chosen) keeps to that tween's time, as the line does
function tweenPlayStage(change, { carry = false } = {}) {
  const parts = stageParts();
  const tween = page === 'play' && $('page-home').classList.contains('stage-placed') && !reducedMotion() && typeof parts[0].animate === 'function';
  const from = tween ? parts.map(part => part.getBoundingClientRect()) : [];
  const running = carry ? stageAnimations.find(animation => animation.playState === 'running') : null;
  const elapsed = running ? Number(running.currentTime) || 0 : 0, done = running ? running.effect.getComputedTiming().progress || 0 : 0;
  for (const animation of stageAnimations) animation.cancel();
  stageAnimations = [];
  change();
  if (!layoutPlayStage() || !tween) return;
  // keeping to a running tween, each part starts far enough back that it is where it was at the time already gone
  const keep = elapsed > 0 && done < 0.9 ? 1 / (1 - done) : 0;
  parts.forEach((part, index) => {
    const was = from[index], now = part.getBoundingClientRect();
    if (!was.width || !now.width) return;
    let dx = was.left + was.width / 2 - now.left - now.width / 2, dy = was.top + was.height / 2 - now.top - now.height / 2;
    let scale = part.classList.contains('game-tab-art') ? was.width / now.width : 1;
    if (Math.abs(dx) < 0.5 && Math.abs(dy) < 0.5 && Math.abs(scale - 1) < 0.002) return;
    if (keep) { dx *= keep; dy *= keep; scale = 1 + (scale - 1) * keep; }
    const round = (value, places = 100) => Math.round(value * places) / places;
    const animation = part.animate([{ transform: `translate(${round(dx)}px, ${round(dy)}px) scale(${round(scale, 1e4)})` }, { transform: 'none' }], STAGE_TWEEN);
    if (keep) animation.currentTime = elapsed;
    stageAnimations.push(animation);
  });
}
if (typeof ResizeObserver === 'function') {
  const observer = new ResizeObserver(() => layoutPlayStage());
  for (const id of ['page-home', 'launch-panel']) observer.observe($(id));
}
for (const id of GAME_IDS) $(`game-logo-${id}`).addEventListener('load', () => layoutPlayStage());

function refresh(data) {
  if (Number.isFinite(data.logResetSequence)) resetLog(data.logResetSequence);
  current = data;
  const { config, platform } = data;
  renderGame(data);
  syncLogos(config);
  $('platform').textContent = platform.name;
  $('repo-path').textContent = config.repo;
  $('repo-path').title = config.repo;
  $('settings-repo-path').textContent = config.repo;
  $('settings-repo-path').title = config.repo;
  $('choose-location').disabled = Boolean(data.active);
  $('update-port').disabled = !data.repoReady || Boolean(data.active);
  $('rom-path').textContent = data.romError || config.rom || 'No file selected';
  $('rom-path').title = data.romError || config.rom;
  $('rom-path').classList.toggle('rom-error', Boolean(data.romError));
  $('settings-rom-path').textContent = data.romError || config.rom || 'No disc file selected';
  $('settings-rom-path').title = data.romError || config.rom;
  $('choose-rom').hidden = !data.romReady;
  showWizardStep(data);
  renderMacTools(data.tools);
  $('play').disabled = Boolean(data.active) || setupPending;
  renderPlayMenu(data);
  // the headline's words may have changed, and with them its height under the logo
  layoutPlayStage();
  for (const button of document.querySelectorAll('[data-setup-back]')) button.disabled = Boolean(data.active) || setupPending;
  $('build').hidden = !data.binaryReady || !data.romReady;
  $('rebuild-note').hidden = $('build').hidden;
  $('build').disabled = Boolean(data.active);
  const gb = bytes => (Math.ceil(bytes / 1e8) / 10).toFixed(1);
  const finish = data.binaryReady ? 'Close Settings and choose Finish HD setup.' : '';
  badge('textures-badge', data.texturesInstalled ? 'Installed' : 'Not installed', data.texturesInstalled,
    config.settings.textures && !data.texturesInstalled);
  $('texture-info').textContent = (data.texturesInstalled
    ? config.settings.textures ? 'HD textures are ready.' : 'Already downloaded. Turn on to use them.'
    : `${config.settings.textures ? `${finish || 'HD textures will download during setup.'} ` : ''}About ${gb(data.texturePack.size)} GB to download; allow ${gb(data.texturePack.size + data.texturePack.unpacked)} GB of free space for setup.`)
    + modelTexturesNote(data);
  $('clean').disabled = !data.repoReady || Boolean(data.active);
  $('clean-preview').disabled = !data.repoReady || Boolean(data.active);
  // Windows only: elsewhere the game runs with libraries from the build tools. Your own MSYS2 is never removed.
  $('build-tools-row').hidden = platform.id !== 'windows' || data.tools.mode === 'own';
  $('build-tools-note').textContent = data.tools.ready
    ? 'Only needed to build the game, which plays without them. Removing them frees a few GB; the launcher downloads them again the next time it builds or sets up the game.'
    : 'Not downloaded. The launcher downloads them the next time it builds or sets up the game.';
  $('remove-build-tools').disabled = !data.tools.ready || !data.binaryReady || Boolean(data.active);
  $('choose-rom').disabled = Boolean(data.active);
  $('choose-rom-settings').disabled = Boolean(data.active);
  $('choose-repo-settings').disabled = Boolean(data.active);
  renderActivity(data.active);
  renderAppUpdate(data.appUpdate);
  renderUpdateUi();
  const installedVersion = data.binaryReady ? data.game.installedVersion : null;
  const gameVersion = installedVersion || (data.binaryReady ? 'Version unavailable' : 'Not installed');
  $('version-summary').textContent = `Launcher v${data.game.launcherVersion} · Game ${installedVersion || (data.binaryReady ? 'version unavailable' : 'not installed')}`;
  $('copy-versions').disabled = false;
  $('launcher-version').textContent = `v${data.game.launcherVersion}`;
  $('installed-game-version').textContent = gameVersion;
  $('available-game-version-row').hidden = installedVersion === data.game.availableVersion;
  $('available-game-version').textContent = data.game.availableVersion;
  $('tool-version').textContent = data.game.toolVersion;
  $('tool-version-note').textContent = [data.tools.mode === 'own' ? 'Your MSYS2' : data.tools.ready || data.tools.privateInstalled ? 'Downloaded' : 'Not downloaded',
    data.game.installedToolVersion && data.game.installedToolVersion !== data.game.toolVersion
      ? `Game built with ${data.game.installedToolVersion}` : ''].filter(Boolean).join(' · ');
  $('game-update-note').textContent = !data.binaryReady
    ? `Game ${data.game.availableVersion} will be installed during setup.` : data.game.needsUpdate
    ? `Game ${data.game.availableVersion} is ready to set up. Your current version stays available until setup succeeds.`
    : 'Your game is up to date.';
  $('play-installed').hidden = !data.binaryReady || (!data.game.needsUpdate && !needsTextureDownload(data));
  $('play-installed').disabled = Boolean(data.active) || !data.romReady || setupPending;
  $('play-previous').hidden = !data.game.previousReady;
  $('play-previous').disabled = Boolean(data.active);
  for (const part of document.querySelectorAll('.save-slots-part')) part.hidden = !data.saveSlotsSupported;
  renderSaveSlots(data.saveSlots || [], Boolean(data.active));
  $('save-path').textContent = `Saved games: ${data.saveDirectory}\nBackups: ${data.backupDirectory}`;
  $('backup-saves').disabled = Boolean(data.active);
  $('restore-saves').disabled = Boolean(data.active) || !data.backups.length;
  $('import-dolphin-save').disabled = Boolean(data.active);
  $('export-gci-save').disabled = Boolean(data.active);
  $('dolphin-save-drop').setAttribute('aria-disabled', String(Boolean(data.active)));
  const selectedBackup = $('backup-list').value;
  $('backup-list').replaceChildren(...data.backups.map(backup => {
    const option = document.createElement('option');
    option.value = backup.id;
    option.textContent = `${new Date(backup.createdAt).toLocaleString()} · ${backupReason(backup.reason)} · ${backup.count} files`;
    return option;
  }));
  if (data.backups.some(backup => backup.id === selectedBackup)) $('backup-list').value = selectedBackup;
  $('backup-list').disabled = Boolean(data.active) || !data.backups.length;

  changing = true;
  const renderers = platform.renderers || [];
  $('renderer-field').hidden = !renderers.includes('vulkan');
  $('metal-renderer').hidden = !renderers.includes('metal');
  $('renderer-note').textContent = renderers.includes('metal')
    ? "Metal is this Mac's own graphics, and the fastest here. Choose Vulkan or OpenGL if the game has trouble drawing."
    : "Vulkan is the port's main renderer. Choose OpenGL if the game has trouble drawing on this computer.";
  renderExclusiveResolutions(config.settings.exclusiveResolution);
  renderDisplays(config.settings.display);
  renderUpdateChannels(config.settings.updateChannel);
  // Portable launchers update by downloading a new .exe, so channels do not apply.
  $('update-channel-field').hidden = data.portable;
  $('update-channel-note').hidden = data.portable;
  // ...and say so, pointing to the installer, which has Beta and installs its own updates.
  $('portable-update-field').hidden = !data.portable;
  $('portable-update-actions').hidden = !data.portable;
  renderGameSource(data);
  renderLanguages(data.languages, config.settings.language, data.currentGame?.shortName);
  renderLanguageHelp(data.languageCatalog !== false, data.currentGame?.shortName || 'this game');
  $('language-note').hidden = data.languagesReady !== false || config.settings.language === 'en';
  $('language-note').textContent = 'Update your game to play in this language. This version of the game plays in English.';
  for (const key of SELECTS) $(key).value = String(config.settings[key]);
  renderRanges();
  for (const key of SWITCHES) $(key).checked = config.settings[key];
  renderSantaHats();
  renderMechanics(config.settings);
  $('graphicsPreset').value = config.settings.graphicsPreset || 'custom';
  renderPreset();
  renderCrashReports(data.crashReports);
  if (data.openglOffer) { openglOffer = data.openglOffer; renderOpenglOffer(); }
  if (data.closeGameOffer) { closeGameOffer = data.closeGameOffer; renderCloseGameOffer(); }
  if (data.discNotice) showDiscNotice(data.discNotice);
  if (data.reportOffer) showReportOffer(data.reportOffer);
  if (data.directPlayFailure && data.directPlayFailure !== directPlayShown) setMessage(directPlayShown = data.directPlayFailure, true);
  renderTheme();
  keyBindings = config.settings.keyBindings || {};
  padBindings = config.settings.padBindings || {};
  $('stickDeadzone').value = String(config.settings.stickDeadzone ?? 10);
  $('triggerClick').value = String(config.settings.triggerClick ?? 85);
  $('rumbleStrength').value = String(config.settings.rumbleStrength ?? 100);
  renderRange('stickDeadzone');
  renderRange('triggerClick');
  renderRange('rumbleStrength', 'Off');
  for (const key of ['stickDeadzone', 'triggerClick', 'rumbleStrength']) $(key).disabled = Boolean(data.active);
  $('gbaVolume').value = String(config.settings.gbaVolume ?? 100);
  renderRange('gbaVolume', 'Off');
  $('gbaVolume').disabled = Boolean(data.active);
  for (const key of VOLUMES) {
    $(key).value = String(config.settings[key] ?? 100);
    renderRange(key, 'Off');
    $(key).disabled = Boolean(data.active);
  }
  renderGba(data);
  if (!capture) renderBindings();
  $('reset-bindings').disabled = Boolean(data.active);
  for (const key of [...SELECTS, ...SWITCHES, 'graphicsPreset']) $(key).disabled = Boolean(data.active);
  renderRandomizer(data);
  renderPbr(data);
  renderUsum(data);
  renderModelSources(data);
  renderDependents(Boolean(data.active));
  if (settingNotices.size) renderSettingDots();
  $('open-setup-guide').disabled = Boolean(data.active);
  // the disc and ROM's checks, and the game set up, as the open guide says them
  if ($('setup-guide').open) renderGuide();
  renderDollIcons(data);
  changing = false;
  offerPendingModels();
}

// Keep the saved switch independent of the dates it is offered, including across midnight.
function renderSantaHats(now = new Date()) {
  const show = now.getMonth() === 11 && (now.getDate() === 24 || now.getDate() === 25);
  const row = $('santaHats-field');
  if (row.hidden === show) row.hidden = !show;
}

// The settings that are a list or a range, and the ones that are a switch: each saves under its element's id.
const SELECTS = ['randomizerItemGeneration', 'ownModels', 'gen4Models', 'laterModels', 'difficultyLevels', 'difficultyLevelsFrom', 'difficultyTeam', 'difficultyShadows', 'buttonPrompts', 'promptPad', 'battleRules', 'widescreen', 'resolution', 'frameRate', 'vsync', 'fullscreenMode', 'exclusiveResolution', 'display', 'msaa', 'anisotropic', 'sharpen', 'brightness', 'aspect', 'presentFilter', 'fsrMode', 'textureLoading', 'renderer', 'hdText', 'expAllShare', 'shinyOdds', 'prizeMoney', 'pokeCoupons', 'language', 'pronouns', 'textSpeed', 'battleSpeed', 'targetTypes', 'fastForward', 'fastForwardSpeed', 'coopHero', 'coopSplit', 'coopPads', 'padMode', 'updateChannel', 'randomizerSeed', 'uiScale'];
const SWITCHES = ['difficultyEvolve', 'smartTrainers', 'difficultySets', 'randomizer', 'randomizerStarters', 'randomizerShadow', 'randomizerTrainers', 'randomizerGifts', 'randomizerGen1', 'randomizerGen2', 'randomizerGen3', 'randomizerGen4', 'randomizerGen5', 'randomizerGen6', 'randomizerGen7', 'randomizerPacks', 'randomizerSimilar', 'randomizerNoLegendaries', 'randomizerNoRepeats', 'randomizerBaseForms', 'generation4Pokemon', 'generation6Pokemon', 'generation7Pokemon', 'fairyType', 'fullscreen', 'hudEdges', 'skipMovies', 'fastForwardSounds', 'muteAlarm', 'muteUnfocused', 'skipBattleAnimations', 'quickMoves', 'quickStatus', 'shinyShadow', 'shinyStarters', 'chooseHero', 'chooseStarters', 'tmNames', 'infiniteTms', 'historicalTms', 'premierBalls', 'mints', 'expAll', 'healAfterBattle', 'skipMovePrompt', 'noTradeEvolutions', 'abilityFree', 'cstickMove', 'partnerPass', 'battleLighting', 'santaHats', 'cryVolumeOwn', 'shadowAura', 'xdShadowMoves', 'xdShadowAnimations', 'xdShadowDamage', 'pokemonSizes', 'pokemonFollow', 'moveRelearner', 'skipMtBattleQuestion', 'coop', 'pokeSpotPool', 'overlay', 'switchHidapi', 'backgroundInput', 'gbaAutoPower', 'gbaTradeAnytime', 'fxaa', 'textures', 'hdModels', 'shaderWarmup', 'autoUpdate', 'autoBackups', 'shareUsage', 'discordPresence', 'offerLogReports', 'darkMode'];

// The languages: English, the launcher's packs and any found in the languages folder. One chosen and then
// removed from the folder stays listed, as the game plays in English without it; so does one this game has no pack
// for (the language is one setting for both games, each with its own packs).
function renderLanguages(list = [{ code: 'en', name: 'English' }], chosen = 'en', game = 'the game') {
  const items = list.some(item => item.code === chosen) ? list : list.concat({ code: chosen, name: chosen, missing: true });
  $('language').replaceChildren(...items.map(item => {
    const option = document.createElement('option');
    option.value = item.code;
    option.textContent = item.missing ? `${item.name} (English in ${game})` : item.local ? `${item.name} (your folder)` : item.name;
    return option;
  }));
}

// What the Language setting says: a game with packs to download, or one with only fan translations so far (XD).
function renderLanguageHelp(catalog, game) {
  $('language-help').textContent = catalog
    ? "The game's text, menus and title cards in French, German, Spanish, Italian or Japanese, from its European and Japanese releases. A language downloads the first time you play with it."
    : `There are no official translations of ${game} yet. A fan translation for ${game} in its languages folder shows in this list.`;
  $('language-folder-help').textContent = catalog
    ? 'A fan translation is a folder with a pack.json and a text.txt: put it in the languages folder and it shows in the list above.'
    : `A fan translation is a folder with a pack.json and a text.txt, made for ${game}: each game has its own languages folder, and a pack for one doesn't fit the other.`;
}

let updateChannels = [{ id: 'stable', label: 'Stable' }];
function renderUpdateChannels(chosen) {
  const list = updateChannels.some(item => item.id === chosen) ? updateChannels
    : updateChannels.concat({ id: chosen, label: chosen, missing: true });
  $('updateChannel').replaceChildren(...list.map(item => {
    const option = document.createElement('option');
    option.value = item.id;
    option.textContent = item.missing ? `${item.label} (no longer available)` : item.label;
    if (item.detail) option.title = item.detail;
    return option;
  }));
  $('updateChannel').value = chosen;
}
async function loadUpdateChannels() {
  try { updateChannels = await window.colo.updateChannels(); }
  catch (_) { return; }
  if (current) { changing = true; renderUpdateChannels(current.config.settings.updateChannel); changing = false; }
}

const sourceFields = { port: ['source-port-repository', 'source-port-ref'], decomp: ['source-decomp-repository', 'source-decomp-ref'] };
let sourceShown = null;
function renderGameSource(data) {
  const chosen = data.gameSource;
  // The chosen game's release repositories, for the rows left empty.
  const release = data.currentGame?.release;
  if (release) {
    $('source-port-repository').placeholder = release.repository;
    $('source-port-ref').placeholder = release.branch || 'master';
    $('source-decomp-repository').placeholder = release.decompRepository;
  }
  // Fill the fields from the saved choice once for each game, so typing is never overwritten.
  if (sourceShown !== chosenGame(data).id) {
    sourceShown = chosenGame(data).id;
    for (const [part, [repository, ref]] of Object.entries(sourceFields)) {
      $(repository).value = chosen?.override[part]?.repository || '';
      $(ref).value = chosen?.override[part]?.ref || '';
    }
    $('game-source').open = Boolean(chosen);
  }
  $('game-source-note').textContent = chosen
    ? `Building from ${chosen.version}. Update game to build it, or to follow a branch's newest commit.`
    : `Using this launcher's release (game ${data.game.availableVersion}).`;
  for (const id of ['apply-game-source', 'reset-game-source', ...Object.values(sourceFields).flat()])
    $(id).disabled = Boolean(data.active);
  $('reset-game-source').hidden = !chosen;
  // Under Play, so nobody plays a chosen source thinking it is this launcher's release.
  const ref = chosen?.override?.port?.ref || chosen?.override?.decomp?.ref || '';
  const commit = String(chosen?.version || '').replace(/^custom /, '');
  $('play-source').hidden = !chosen;
  $('play-source-detail').textContent = [ref, commit !== ref && commit].filter(Boolean).join(' · ');
}

function gameSourceValue() {
  const value = {};
  for (const [part, [repository, ref]] of Object.entries(sourceFields))
    value[part] = { repository: $(repository).value, ref: $(ref).value };
  return value;
}
async function setGameSource(value) {
  setMessage('');
  try { refresh(await window.colo.setGameSource(value)); }
  catch (error) { showError(error); }
}
$('apply-game-source').addEventListener('click', () => setGameSource(gameSourceValue()));
$('play-source').addEventListener('click', () => {
  showPage('settings');
  showSettingsTab('manage');
  $('game-source').open = true;
  $('game-source').scrollIntoView({ block: 'center' });
});
$('reset-game-source').addEventListener('click', () => {
  for (const id of Object.values(sourceFields).flat()) $(id).value = '';
  setGameSource(null);
});

async function sync() { refresh(await window.colo.state()); }
// The game's own Settings screen changed some while it runs (main.js keepGameSettings): show them
window.colo.onSettingsChanged(() => sync().catch(showError));
// How far the Pokémon's walks are, below their switch (main.js ensureWalks)
window.colo.onWalks?.(status => {
  const line = $('follower-progress');
  line.hidden = !status;
  if (status) line.textContent = status.reading ? `Reading the walks from your 3DS ROM: ${status.done} of ${status.total} Pokémon.` : `Making your Pokémon's walks: ${status.done} of ${status.total}.`;
});

function renderMacTools(tools) {
  const requirements = (tools.requirements || []).filter(item => !tools.managed || !item.package);
  if (tools.managed) requirements.push({ label: 'Launcher build tools', ready: tools.privateInstalled, automatic: true });
  $('mac-requirements').replaceChildren(...requirements.map(item => {
    const row = document.createElement('li');
    const name = document.createElement('span');
    name.textContent = item.label;
    const status = document.createElement('span');
    status.className = `badge${item.ready ? ' good' : item.optional ? '' : ' warn'}`;
    status.textContent = item.ready ? 'Ready' : item.automatic ? 'Download in Step 1' : item.optional ? 'Optional' : 'Needed';
    row.append(name, status);
    return row;
  }));
  const commands = (tools.commands || '').split('\n').filter(Boolean);
  $('mac-apple-command').replaceChildren();
  $('mac-extra-commands').replaceChildren();
  commands.forEach((command, index) => {
    const row = document.createElement('div');
    row.className = 'mac-command';
    const code = document.createElement('code');
    code.textContent = command;
    const copy = document.createElement('button');
    copy.className = 'subtle'; copy.textContent = 'Copy';
    copy.addEventListener('click', async () => {
      try { await window.colo.copyMacCommand(index); copy.textContent = 'Copied'; }
      catch (error) { showError(error); }
    });
    row.append(code, copy);
    (command.startsWith('xcode-select') ? $('mac-apple-command') : $('mac-extra-commands')).append(row);
  });
  $('mac-apple-note').hidden = !commands.some(command => command.startsWith('xcode-select'));
  $('mac-extra-note').hidden = !commands.some(command => !command.startsWith('xcode-select'));
  $('mac-check-result').textContent = tools.appleReady || tools.ready ? 'Ready. Close this help and continue setup.'
    : tools.checked ? 'Some tools still need to be installed.' : 'Checking tools…';
}

// A Windows folder the game can't be built in: too deep, with the part of its
// path over the limit marked so players see how much shorter it must be, or
// with an & in its path, marked where it is.
function showPathProblem() {
  const problem = current?.pathProblem;
  if (!problem) return false;
  const folderName = problem.portable ? `The ${current.portableFolder} folder` : 'The folder holding the setup files';
  const characters = problem.kind === 'characters';
  const listed = characters ? problem.characters.join(' or ') : '';
  $('path-too-long-title').textContent = characters ? `Move the launcher to a folder without ${listed}` : 'Move the launcher to a shorter folder';
  $('path-too-long-lead').textContent = characters ? `Windows can't build the game in a folder with ${listed} in its path.`
    : "Windows can't build the game this deep in your folders.";
  if (characters) {
    const strong = document.createElement('strong');
    strong.textContent = listed;
    $('path-summary').replaceChildren(`${problem.name}'s path has `, strong, ' in it.');
    $('path-folder').replaceChildren(...problem.folder.split(/([&^])/).filter(Boolean).map(part => {
      if (!problem.characters.includes(part)) return part;
      const mark = document.createElement('mark');
      mark.textContent = part;
      return mark;
    }));
    $('path-over').textContent = `Can't be in the path`;
  } else {
    const over = problem.length - problem.limit;
    const length = document.createElement('strong'), limit = document.createElement('strong');
    length.textContent = problem.length;
    limit.textContent = problem.limit;
    $('path-summary').replaceChildren(`${folderName}'s path is `, length,
      ' characters long, but the game can only be built in a folder of up to ', limit, '.');
    const mark = document.createElement('mark');
    mark.textContent = problem.folder.slice(problem.limit);
    $('path-folder').replaceChildren(problem.folder.slice(0, problem.limit), mark);
    $('path-over').textContent = `${over} character${over === 1 ? '' : 's'} too long`;
  }
  const place = characters ? `a folder without ${listed} in its path` : 'a shorter folder';
  $('path-steps').replaceChildren(...(problem.portable ? [
    'Close the launcher.',
    `Move the launcher and its ${current.portableFolder} folder together to ${characters ? place : 'a short folder'}, such as C:\\Games.`,
    'Open the launcher from there. Your saves, settings and downloads come with it.'
  ] : [`Open Settings and choose ${place} for Setup files, such as C:\\Games.`]).map(text => {
    const item = document.createElement('li');
    item.textContent = text;
    return item;
  }));
  $('path-why').textContent = characters
    ? `Windows' command prompt runs some of the build's steps and reads ${listed} as part of a command, so the build would stop partway.`
    : `Windows' compiler can't open files whose paths are 260 characters or more, and the build ` +
      `reaches ${problem.deepest} characters deeper than this folder.`;
  closeModal();
  $('path-too-long').showModal();
  return true;
}
$('path-show-folder').addEventListener('click', () => window.colo.showPathFolder().catch(showError));

function showMacHelp() {
  closeModal();
  $('mac-tools-help').showModal();
}

for (const id of ['mac-setup-help', 'mac-tools-settings']) $(id).addEventListener('click', showMacHelp);
$('check-mac-tools').addEventListener('click', async () => {
  $('check-mac-tools').disabled = true;
  $('mac-check-result').textContent = 'Checking tools…';
  try { refresh(await window.colo.checkTools()); }
  catch (error) { showError(error); }
  finally { $('check-mac-tools').disabled = false; }
});

// Electron prefixes errors thrown in the main process with the IPC channel:
// "Error invoking remote method 'import-dolphin-save': Error: <message>".
function errorText(error) {
  return String(error?.message || error).replace(/^Error invoking remote method '[^']*': (?:\w*Error: )?/, '');
}
// (Send logs stays open: its offer arrives just before the failed step's error does.)
function showError(error) {
  for (const dialog of document.querySelectorAll('.launcher-modal'))
    if (dialog.open && dialog.id !== 'report-logs') dialog.close();
  setMessage(errorText(error), true);
}

// Actions that build the game or need its build tools. Play only builds when
// the game isn't set up, needs HD visuals, or updates automatically.
function needsBuild(method) {
  if (method === 'launchGame') return !current.binaryReady || !current.hdVisualsReady ||
    Boolean(current.config.settings.autoUpdate && current.game.needsUpdate);
  return ['installPort', 'installTextures', 'installModelTextures', 'makePbrModels', 'makeUsumModels', 'build', 'setupGame', 'prepareGame', 'updateAndPlay', 'updatePort'].includes(method);
}

async function action(method) {
  setMessage('');
  // In a folder too deep for Windows, explain instead of starting a build that would fail.
  if (current?.pathProblem && needsBuild(method)) { showPathProblem(); return; }
  try {
    if (['installPort', 'installTextures', 'installModelTextures', 'makePbrModels', 'makeUsumModels', 'build', 'setupGame', 'prepareGame', 'launchGame', 'updateAndPlay', 'updatePort', 'play', 'playPrevious'].includes(method))
      setConsoleFollowing(true);
    const result = await window.colo[method]();
    if (result && result.config) refresh(result);
    await sync();
    if (['installPort', 'chooseRepo'].includes(method) && current.repoReady && current.tools.ready && wizardStep === 1) wizardStep = 2;
    if (method === 'chooseRom' && current.romReady && wizardStep === 2) wizardStep = 3;
    refresh(current);
  } catch (error) {
    showError(error);
    await sync();
    if (errorText(error) === current.pathProblem?.message) showPathProblem();
  }
}

function runWizardAction(method) {
  setupPending = true;
  refresh(current);
  action(method).finally(() => { setupPending = false; if (current) refresh(current); });
}

function renderTheme() { $('shell').classList.toggle('dark', $('darkMode').checked); }
$('darkMode').addEventListener('input', renderTheme);
$('uiScale').addEventListener('input', () => {
  renderRanges();
  window.colo.setUiScale?.(Number($('uiScale').value));
});

function renderRanges() {
  $('brightness-value').textContent = `${$('brightness').value}%`;
  $('sharpen-value').textContent = Number($('sharpen').value) ? `${$('sharpen').value}%` : 'Off';
  $('battleSpeed-value').textContent = `${Number($('battleSpeed').value).toFixed(1)}×`;
  $('expAllShare-value').textContent = `${Number($('expAllShare').value)}×`;
  $('uiScale-value').textContent = `${$('uiScale').value}%`;
}

// Same as the launcher and Primary, and a monitor chosen in the game's own settings menu (monitor2, ...).
function renderDisplays(chosen) {
  const option = (value, label) => { const item = document.createElement('option'); item.value = value; item.textContent = label; return item; };
  const match = /^monitor(\d+)$/.exec(chosen || '');
  $('display').replaceChildren(option('launcher', 'Same as the launcher'), option('primary', 'Primary monitor'),
    ...match ? [option(chosen, `Monitor ${match[1]} (chosen in the game)`)] : []);
}

// Exclusive fullscreen sizes up to this screen's own (the game picks the closest mode the display has).
function renderExclusiveResolutions(chosen) {
  // screen sizes ignore page zoom, but devicePixelRatio includes it.
  const display = globalThis.screen || { width: 1920, height: 1080 }, scale = (globalThis.devicePixelRatio || 1) / window.colo.zoomFactor();
  const nativeWidth = Math.round(display.width * scale), nativeHeight = Math.round(display.height * scale);
  const sizes = ['1280x720', '1600x900', '1920x1080', '2560x1080', '2560x1440', '3440x1440', '3840x2160']
    .filter(size => { const [w, h] = size.split('x').map(Number); return w <= nativeWidth && h <= nativeHeight; });
  if (chosen && chosen !== 'desktop' && !sizes.includes(chosen)) sizes.push(chosen);
  const option = (value, label) => { const item = document.createElement('option'); item.value = value; item.textContent = label; return item; };
  $('exclusiveResolution').replaceChildren(option('desktop', `Desktop (${nativeWidth}×${nativeHeight})`),
    ...sizes.map(size => option(size, size.replace('x', '×'))));
}

// Choices that only matter with another one on are dimmed until then.
function renderDependents(busy = false) {
  const english = $('language').value === 'en';
  $('pronouns').disabled = busy || !english;
  $('pronouns-note').textContent = english
    ? 'Changes how people refer to your hero in both stories, including family terms like “brother”.'
    : 'Disabled. Pronouns are available only when the game language is English.';
  // which controller's prompts Automatic switches to
  $('promptPad').disabled = busy || $('buttonPrompts').value !== 'auto';
  $('battleSpeed').disabled = busy || $('skipBattleAnimations').checked;
  $('expAllShare').disabled = busy || !$('expAll').checked;
  $('volumeCries').disabled = busy || !$('cryVolumeOwn').checked;
  $('difficultyLevelsFrom').disabled = busy || $('difficultyLevels').value === '0';
  $('fullscreenMode').disabled = busy || !$('fullscreen').checked;
  // split-screen co-op's choices
  for (const id of ['coopHero', 'coopSplit', 'coopPads']) $(id).disabled = busy || !$('coop').checked;
  $('exclusiveResolution').disabled = busy || !$('fullscreen').checked || $('fullscreenMode').value !== 'exclusive';
  $('xdShadowAnimations').disabled = busy || !$('xdShadowMoves').checked;
  $('xdShadowDamage').disabled = busy || !$('xdShadowMoves').checked;
  // the game keeps its battle panels in the middle in 4:3
  $('hudEdges').disabled = busy || $('widescreen').value === '4:3';
  // FSR 1's quality sets the internal resolution, in place of Resolution
  const fsr = ['fsr', 'nis'].includes($('presentFilter').value);
  $('fsrMode').disabled = busy || !fsr;
  $('fsr-hint').hidden = !fsr;
  $('resolution').disabled = busy || fsr;
  $('textureLoading').disabled = busy || !$('textures').checked;
  $('texture-loading-hint').textContent = {
    stage: 'Before each area: an area\'s HD textures load with it, so they don\'t pop in while you play.',
    all: 'Whole pack: every HD texture loads during the first few loading screens and stays, so after that none load at all. Needs a graphics card with 6 GB of memory or more.',
    play: 'While playing: each HD texture loads when it first appears, using the least memory. The original shows until it is ready.'
  }[$('textureLoading').value];
}

// Settings → Later generations → Customize rules (src/mechanics.js): Gen 6 types (their own switch, first), then a
// switch for each other mechanic, on as the chosen battle rules' preset has it with the player's changes on top. A
// mechanic the generation 4 engine plays isn't listed under Colosseum's rules. Changing the rules starts again from
// their preset.
const MECHANICS = window.coloMechanics;
const GENERATION_NAMES = { 4: 'Gen 4', 5: 'Gen 5', 6: 'Gen 6' };
function renderMechanics(settings) {
  const rules = Number(settings.battleRules) || 3, chosen = new Set(settings.mechanics || []);
  renderRulesNote(rules);
  const rows = MECHANICS.MECHANICS.filter(each => each.id !== 'gen6Types' && !(each.engine && rules < 4)).map(each => {
    const label = document.createElement('label'), span = document.createElement('span'), strong = document.createElement('strong');
    const small = document.createElement('small'), input = document.createElement('input'), mark = document.createElement('i');
    label.className = 'switch';
    strong.textContent = each.name;
    small.textContent = `${GENERATION_NAMES[each.generation] || `Gen ${each.generation}`}. ${each.note}`;
    input.type = 'checkbox';
    input.dataset.mechanic = each.id;
    input.checked = chosen.has(each.id);
    input.disabled = Boolean(current?.active);
    input.addEventListener('change', saveSettings);
    span.append(strong, small);
    label.append(span, input, mark);
    return label;
  });
  $('mechanics-list').replaceChildren(...rows);
  const changed = Object.keys(settings.mechanicChanges || {}).length;
  $('mechanics-changed').textContent = changed ? `· ${changed} changed` : '';
}
// The mechanics as the page has them, for the settings: { mechanicChanges, fairyType }
function mechanicsValue(rules) {
  const before = Number(current?.config?.settings?.battleRules) || 3;
  // new rules: their preset, with Gen 6 types as they come with them (or as they were, leaving rules of neither)
  if (rules !== before) return { mechanicChanges: {}, fairyType: rules >= 6 || (before < 6 && $('fairyType').checked) };
  const chosen = [...document.querySelectorAll('#mechanics-list input[data-mechanic]')].filter(input => input.checked).map(input => input.dataset.mechanic);
  if ($('fairyType').checked) chosen.push('gen6Types');
  return { mechanicChanges: MECHANICS.changesFrom(rules, chosen), fairyType: $('fairyType').checked };
}

function settingsValue() {
  const value = { keyBindings, padBindings, stickDeadzone: Number($('stickDeadzone').value),
    triggerClick: Number($('triggerClick').value), rumbleStrength: Number($('rumbleStrength').value), gbaVolume: Number($('gbaVolume').value),
    ...Object.fromEntries(VOLUMES.map((key) => [key, Number($(key).value)])),
    graphicsPreset: $('graphicsPreset').value };
  for (const key of SELECTS) value[key] = $(key).value;
  for (const key of SWITCHES) value[key] = $(key).checked;
  Object.assign(value, mechanicsValue(Number(value.battleRules) || 3));
  return value;
}

// Battle Revolution assets (each Pokémon's models, icons and cry): the disc chosen, and how many of the wanted Pokémon
// have theirs; while they're being made, how far that has got (the progress bar's detail, as the Home page shows it).
const PBR_LABEL = 'Make Battle Revolution assets';
function pbrProgress(active) {
  if (active?.label !== PBR_LABEL) return null;
  const detail = active.detail && active.detail !== 'Starting…' ? active.detail : 'Starting';
  return `${detail}${Number.isFinite(active.percent) ? ` (${active.percent}%)` : '…'}`;
}

// What the game makes from the disc: models and icons, and cries where it has them (pbr.cries)
function pbrAssets(pbr, icons = false) { return pbr.cries ? (icons ? 'models, icons and cries' : 'models and cries') : (icons ? 'models and icons' : 'models'); }

// One line under its generation's switch: the disc, and how many of the Pokémon have theirs. They're made when the disc
// is chosen, when the switch is turned on and with each update, so Make now only shows when some are left to make.
function renderPbr(data) {
  const pbr = data.pbr || {}, usable = pbrDiscUsable(pbr), left = (pbr.wanted || 0) - (pbr.made || 0);
  // (one of Pokémon models' two sources: there whether or not a range is theirs now)
  $('pbr-row').hidden = !pbr.supported && !pbr.wanted;
  $('pbr-note').textContent = pbrProgress(data.active)
    || (!pbr.supported ? 'Update your game to make models from your own Pokémon Battle Revolution disc.'
      : !pbr.disc && !pbr.wanted ? 'Your own Pokémon Battle Revolution disc (RVZ, ISO or WBFS): models, icons and cries for Generation 4 Pokémon, and the game\'s own if you choose.'
      : !pbr.disc ? `Choose your own Pokémon Battle Revolution disc (RVZ, ISO or WBFS) for their ${pbrAssets(pbr, true)}. Until then, each is a Substitute doll.`
        : !usable ? `${fileName(pbr.disc)} can't be used. Choose your disc again.`
          : !pbr.wanted ? `${fileName(pbr.disc)}: no Pokémon are Battle Revolution's under Pokémon models now.`
          : !left ? `${fileName(pbr.disc)}: all ${pbr.wanted} Pokémon have their ${pbrAssets(pbr, true)}.`
            : !pbr.outdated && pbr.noCry === left ? `${fileName(pbr.disc)}: ${pbr.noCry === 1 ? '1 Pokémon has' : `${pbr.noCry} Pokémon have`} a model but no cry of ${pbr.noCry === 1 ? 'its' : 'their'} own yet, added with your next update.`
            : pbr.outdated ? `${fileName(pbr.disc)}: ${pbr.made} of ${pbr.wanted} made. A fix changed ${pbr.outdated === 1 ? '1 Pokémon\'s model' : `${pbr.outdated} Pokémon's models`}, made again with your next update.`
              : `${fileName(pbr.disc)}: ${pbr.made} of ${pbr.wanted} made. The rest are made with your next update.`);
  $('pbr-note').title = pbr.disc || '';
  $('make-pbr-models').hidden = !pbr.supported || !usable || left <= 0 || Boolean(pbrProgress(data.active));
  $('make-pbr-models').disabled = Boolean(data.active);
  $('choose-pbr-disc').textContent = pbr.disc ? 'Change' : 'Choose disc';
  $('choose-pbr-disc').disabled = Boolean(data.active);
  renderPbrCheck('pbr-check', pbr);
  renderPbrBanner(data);
}

// Pokémon models (src/model-sources.js): a choice for each range, what each means, and the game's own Pokémon's other
// models only once the game can show them.
function renderModelSources(data) {
  const pbr = data.pbr || {}, busy = Boolean(data.active);
  for (const key of MODEL_SELECTS) $(key).disabled = busy;
  if (!pbr.ownModels) $('ownModels').disabled = true;
  $('own-models-note').textContent = !pbr.ownModels ? 'Update your game to give its own Pokémon other models.'
    : 'Bulbasaur to Deoxys as on your disc, or each with its Battle Revolution or 3DS model, in the game and the Pokédex. That\'s 386 more Pokémon to make, a one-time wait.';
  $('gen4-models-note').textContent = 'Turtwig to Arceus. Battle Revolution\'s look closest to the game\'s own; the 3DS games\' match Generations 5 to 7.';
  $('later-models-note').textContent = 'Victini to Zeraora. Battle Revolution has none of them, so they\'re the 3DS games\' or the doll.';
}
// How much longer making a source's models takes with the game's own Pokémon too, as a multiple of making what it makes
// without them: each Pokémon takes about as long. `without`: how many it makes now.
function ownModelsTimes(without, own = 386) {
  if (!without) return null;
  const times = Math.max(1.5, Math.round((without + own) / without * 2) / 2);
  return `${Math.floor(times)}${times % 1 ? '½' : ''}`;
}

// What HD textures (Settings → Graphics) says of the Pokémon models' own packs: each downloads once, when its models are
// made and HD textures are on.
function modelTexturesNote(data) {
  const notes = [];
  for (const [name, source] of [['Battle Revolution', data.pbr], ['3DS', data.usum]]) {
    const textures = source?.textures || {};
    if (!textures.wanted) continue;
    notes.push(textures.installed ? `Your ${name} models have theirs.`
      : `Your ${name} models' are a download of about ${Math.max(1, Math.round((textures.size || 0) / 1e6))} MB, which starts when you play.`);
  }
  return notes.length ? ` ${notes.join(' ')}` : '';
}


// The disc chosen is there and is Battle Revolution
function pbrDiscUsable(pbr) { return Boolean(pbr?.discFound && !pbr.discProblem); }
function fileName(file) { return String(file || '').split(/[\\/]/).pop(); }

// What the last disc chosen was, or what is wrong with the one kept, in a banner under the Battle Revolution row (and
// in the disc offer): a wrong file was otherwise turned away, or failed minutes into making the assets, with the reason
// only in the activity log. Each can be dismissed; a new choice shows again.
let pbrCheckDismissed = null;
function pbrCheck(pbr) {
  const choice = pbr.choice;
  if (choice && !choice.ok) return { kind: 'error', key: `choice:${choice.at}`, title: `${fileName(choice.file)} can't be used`,
    detail: `${choice.message}${pbr.disc && pbrDiscUsable(pbr) ? ` Your disc stays ${fileName(pbr.disc)}.` : ''}` };
  if (pbr.disc && pbr.discProblem) return { kind: 'error', key: `problem:${pbr.disc}:${pbr.discProblem}`, title: 'Your Battle Revolution disc can\'t be used',
    detail: `${fileName(pbr.disc)}: ${pbr.discProblem}` };
  if (pbr.disc && !pbr.discFound) return { kind: 'warn', key: `missing:${pbr.disc}`, title: 'Your Battle Revolution disc isn\'t where it was',
    detail: `${pbr.disc} can't be found. Choose it again.` };
  if (choice?.ok && choice.file === pbr.disc) return { kind: choice.warning ? 'warn' : 'ok', key: `choice:${choice.at}`,
    title: choice.warning ? 'Battle Revolution disc found, but check it' : 'Battle Revolution disc found', detail: choice.message };
  return null;
}
function renderPbrCheck(id, pbr, { dismissible = true } = {}) {
  const check = pbrCheck(pbr || {});
  const show = Boolean(check && !(dismissible && pbrCheckDismissed === check.key));
  $(id).hidden = !show;
  if (!show) return;
  $(id).classList.toggle('ok', check.kind === 'ok');
  $(id).classList.toggle('warn', check.kind === 'warn');
  $(id).dataset.key = check.key;
  $(`${id}-title`).textContent = check.title;
  $(`${id}-detail`).textContent = check.detail;
}

// Above Play: models made before a converter fix that changed them, Pokémon whose models were made before the game made
// cries (or some not made yet, as when making them stopped), with a button that makes them, so a player doesn't keep the
// broken ones, or a stand-in's cry, without knowing.
function renderPbrBanner(data) {
  const pbr = data.pbr || {}, making = Boolean(pbrProgress(data.active));
  const missing = (pbr.wanted || 0) - (pbr.made || 0) - (pbr.outdated || 0) - (pbr.noCry || 0);
  // hidden while they're being made: the progress bar below shows that
  const show = Boolean(pbr.supported && pbr.wanted && pbr.disc && !making && (pbr.discProblem || pbr.outdated || pbr.noCry || (missing > 0 && pbr.made > 0)));
  $('pbr-banner').hidden = !show;
  if (!show) return;
  const count = (n, one, many) => `${n} ${n === 1 ? one : many}`;
  // with Replace all models, the game's own Pokémon are among them
  const who = pbr.replaceAll && pbr.ownModels ? 'Pokémon' : 'Generation 4 Pokémon';
  $('pbr-banner-title').textContent = pbr.discProblem ? 'Your Battle Revolution disc can\'t be used'
    : pbr.outdated ? 'Your Battle Revolution assets need making again'
    : !missing && pbr.noCry ? 'Your Generation 4 Pokémon can have their own cries' : 'Some Battle Revolution assets aren\'t made yet';
  $('pbr-banner-detail').textContent = (pbr.discProblem && pbr.discFound
    ? `${pbr.discProblem} Choose it under Settings → Later generations.`
    : !pbr.discFound ? `Your Battle Revolution disc isn't where it was. Choose it again under Settings → Later generations, then make them.`
    : pbr.outdated ? `A fix changed ${count(pbr.outdated, `${who}'s model`, `${who}'s models`)}. Until they're made again, they look as they did before the fix.`
      : !missing && pbr.noCry ? `${count(pbr.noCry, 'Generation 4 Pokémon cries', 'Generation 4 Pokémon cry')} with a Colosseum Pokémon's voice. Battle Revolution's own is on your disc.`
        : `${count(missing, `${who} has`, `${who} have`)} no ${who === 'Pokémon' ? 'Battle Revolution model' : 'model of its own'} yet.`);
  $('pbr-banner-make').textContent = pbrDiscUsable(pbr) ? 'Make now' : 'Open Settings';
  $('pbr-banner-make').disabled = Boolean(data.active);
}

// Choosing the disc starts making the assets it has for the Pokémon still without theirs, so it's one step. The
// launcher checks the file first: one that isn't Battle Revolution is turned away, and the banner says why. Returns
// the check ({ ok, file, message }), or null when the player closed the file picker.
async function choosePbrDisc() {
  const before = current?.pbr?.disc, last = current?.pbr?.choice?.at;
  pbrCheckDismissed = null;
  await action('choosePbrDisc');
  const pbr = current?.pbr || {};
  const choice = pbr.choice && pbr.choice.at !== last ? pbr.choice : null;
  if (choice?.ok && !current?.active && pbrDiscUsable(pbr) && pbr.disc !== before && pbr.supported && pbr.made < pbr.wanted) action('makePbrModels');
  return choice;
}

// Turning on Generation 4 Pokémon asks for the Battle Revolution disc their models and cries come from, and says what
// they look like without it. Not asked when they all have them already, or when this game can't make them.
function offerPbrModels() {
  const pbr = current?.pbr || {};
  if (!gameHas(current, 'pbrAssets') || current?.active || !pbr.supported || !pbr.wanted || pbr.made >= pbr.wanted) return;
  // the disc is chosen already: they're made from it at once, with nothing to ask
  if (pbrDiscUsable(pbr)) { action('makePbrModels'); return; }
  $('pbr-offer-check').hidden = true;
  if (pbr.disc) renderPbrCheck('pbr-offer-check', pbr, { dismissible: false });
  $('pbr-offer-lead').textContent = `Each one can have its own ${pbr.cries ? 'model, icons and cry' : 'model and icons'}, as in Pokémon Battle Revolution, made from a file of your own Wii disc (RVZ, ISO or WBFS). Choose it and they're made in a few minutes. No Blender needed.`;
  $('pbr-offer-confirm').textContent = pbr.disc ? 'Choose another file' : 'Choose disc';
  closeModal();
  $('pbr-offer').showModal();
}

// Nintendo 3DS assets (Gen 5–6, scripts/3ds2pkx): decrypted Ultra Sun / Ultra Moon / Sun / Moon .3ds ROM -> PKX models,
// icons and cries, mirroring the Battle Revolution flow above.
const USUM_LABEL = 'Make 3DS Pokémon assets';
function usumProgress(active) {
  if (active?.label !== USUM_LABEL) return null;
  const detail = active.detail && active.detail !== 'Starting…' ? active.detail : 'Starting';
  return `${detail}${Number.isFinite(active.percent) ? ` (${active.percent}%)` : '…'}`;
}
function usumRomUsable(usum) { return Boolean(usum?.romFound && !usum.romProblem); }

let usumCheckDismissed = null;
function usumCheck(usum) {
  const choice = usum.choice;
  if (choice && !choice.ok) return { kind: 'error', key: `choice:${choice.at}`, title: `${fileName(choice.file)} can't be used`,
    detail: `${choice.message}${usum.rom && usumRomUsable(usum) ? ` Your ROM stays ${fileName(usum.rom)}.` : ''}` };
  if (usum.rom && usum.romProblem) return { kind: 'error', key: `problem:${usum.rom}:${usum.romProblem}`, title: 'Your 3DS Pokémon ROM can\'t be used',
    detail: `${fileName(usum.rom)}: ${usum.romProblem}` };
  if (usum.rom && !usum.romFound) return { kind: 'warn', key: `missing:${usum.rom}`, title: 'Your 3DS Pokémon ROM isn\'t where it was',
    detail: `${usum.rom} can't be found. Choose it again.` };
  if (choice?.ok && choice.file === usum.rom) return { kind: choice.warning ? 'warn' : 'ok', key: `choice:${choice.at}`,
    title: choice.warning ? '3DS Pokémon ROM found, but check it' : '3DS Pokémon ROM found', detail: choice.message };
  return null;
}
function renderUsumCheck(id, usum, { dismissible = true } = {}) {
  const check = usumCheck(usum || {});
  const show = Boolean(check && !(dismissible && usumCheckDismissed === check.key));
  $(id).hidden = !show;
  if (!show) return;
  $(id).classList.toggle('ok', check.kind === 'ok');
  $(id).classList.toggle('warn', check.kind === 'warn');
  $(id).dataset.key = check.key;
  $(`${id}-title`).textContent = check.title;
  $(`${id}-detail`).textContent = check.detail;
}
function renderUsumBanner(data) {
  const usum = data.usum || {}, making = Boolean(usumProgress(data.active));
  const missing = (usum.wanted || 0) - (usum.made || 0) - (usum.outdated || 0) - (usum.noCry || 0);
  const show = Boolean(usum.supported && usum.wanted && usum.rom && !making && (usum.romProblem || usum.outdated || usum.noCry || (missing > 0 && usum.made > 0)));
  $('usum-banner').hidden = !show;
  if (!show) return;
  const count = (n, one, many) => `${n} ${n === 1 ? one : many}`;
  $('usum-banner-title').textContent = usum.romProblem ? 'Your 3DS Pokémon ROM can\'t be used'
    : usum.outdated ? 'Your 3DS Pokémon assets need making again'
    : !missing && usum.noCry ? 'Your 3DS Pokémon can have their own cries' : 'Some 3DS Pokémon assets aren\'t made yet';
  $('usum-banner-detail').textContent = usum.romProblem && usum.romFound
    ? `${usum.romProblem} Choose it under Settings → Later generations.`
    : !usum.romFound ? 'Your 3DS Pokémon ROM isn\'t where it was. Choose it again under Settings → Later generations, then make them.'
    : usum.outdated ? `A fix changed ${count(usum.outdated, 'Pokémon\'s model', 'Pokémon\'s models')}. Until they're made again, they look as they did before the fix.`
    : !missing && usum.noCry ? `${count(usum.noCry, 'Pokémon cries', 'Pokémon cry')} with a stand-in voice.`
    : `${count(missing, 'Pokémon has', 'Pokémon have')} no 3DS model made yet.`;
  $('usum-banner-make').textContent = usumRomUsable(usum) ? 'Make now' : 'Open Settings';
  $('usum-banner-make').disabled = Boolean(data.active);
}
function renderUsum(data) {
  const usum = data.usum || {}, usable = usumRomUsable(usum), left = (usum.wanted || 0) - (usum.made || 0);
  // the ROM gives the bag and shops their item pictures too, so its row shows with no Gen 5–6 Pokémon on as well
  $('usum-row').hidden = !usum.wanted && !usum.supported;
  $('usum-note').textContent = usumProgress(data.active)
    || (!usum.supported ? '3DS model converter scripts are missing from this launcher build.'
      : !usum.rom && !usum.wanted ? 'Choose your own decrypted Pokémon Ultra Sun, Ultra Moon, Sun or Moon (.3ds) ROM for item pictures in the bag and shops. It gives models, icons and cries to the Pokémon whose models are 3DS above, too.'
      : !usum.rom ? 'Choose your own decrypted Pokémon Ultra Sun, Ultra Moon, Sun or Moon (.3ds) ROM for their models, icons and cries, and item pictures in the bag and shops. Until then, each is a Substitute doll.'
        : !usable ? `${fileName(usum.rom)} can't be used. Choose your ROM again.`
          : !usum.wanted ? `${fileName(usum.rom)}: the bag and shops show its item pictures.`
          : !left ? `${fileName(usum.rom)}: all ${usum.wanted} Pokémon have their models, icons and cries, and the bag its item pictures.`
            : usum.outdated ? `${fileName(usum.rom)}: ${usum.made} of ${usum.wanted} made. A fix changed ${usum.outdated === 1 ? '1 Pokémon\'s model' : `${usum.outdated} Pokémon's models`}, made again with your next update.`
              : `${fileName(usum.rom)}: ${usum.made} of ${usum.wanted} made. The rest are made with your next update.`);
  $('usum-note').title = usum.rom || '';
  $('make-usum-models').hidden = !usum.supported || !usable || left <= 0 || Boolean(usumProgress(data.active));
  $('make-usum-models').disabled = Boolean(data.active);
  $('choose-usum-rom').textContent = usum.rom ? 'Change' : 'Choose ROM';
  $('choose-usum-rom').disabled = Boolean(data.active);
  renderUsumCheck('usum-check', usum);
  renderUsumBanner(data);
}
async function chooseUsumRom() {
  const before = current?.usum?.rom, last = current?.usum?.choice?.at;
  usumCheckDismissed = null;
  await action('chooseUsumRom');
  const usum = current?.usum || {};
  const choice = usum.choice && usum.choice.at !== last ? usum.choice : null;
  if (choice?.ok && !current?.active && usumRomUsable(usum) && usum.rom !== before && usum.supported && usum.made < usum.wanted) action('makeUsumModels');
  return choice;
}
function offerUsumModels() {
  const usum = current?.usum || {};
  if (!gameHas(current, 'pbrAssets') || current?.active || !usum.supported || !usum.wanted || usum.made >= usum.wanted) return;
  if (usumRomUsable(usum)) { action('makeUsumModels'); return; }
  $('usum-offer-check').hidden = true;
  if (usum.rom) renderUsumCheck('usum-offer-check', usum, { dismissible: false });
  $('usum-offer-lead').textContent = 'Each one can have its own 3D model, icons and cry, converted directly from your own decrypted Pokémon Ultra Sun, Ultra Moon, Sun or Moon (.3ds) ROM. Choose it and they\'re made in a few minutes. No Blender needed.';
  $('usum-offer-confirm').textContent = usum.rom ? 'Choose another file' : 'Choose ROM';
  closeModal();
  $('usum-offer').showModal();
}

// What the randomizer will do, and what the save on the card already is: the save wins until updated.
// Choose starters asks nothing in a randomized run that chooses the starters itself (host/starters.c), so while the
// randomizer's Starters is on it's greyed out, saying why and how to have it back (Settings and the setup guide)
function startersLockedText() {
  return `Your randomizer chooses your ${$('randomizer-starters-title').textContent.toLowerCase()}. Turn off its ${$('randomizer-starters-title').textContent} to pick ${$('randomizer-starters-title').textContent === 'Starter' ? 'yours' : 'them'} yourself.`;
}
function renderStartersLock(settings, data) {
  const locked = gameHas(data, 'randomizer') && Boolean(settings.randomizer && settings.randomizerStarters);
  $('chooseStarters').disabled = locked;
  $('choose-starters-locked').hidden = !locked;
  if (locked) $('choose-starters-locked').textContent = startersLockedText();
}

function renderRandomizer(data) {
  const { run, exists } = data.randomizerSave || {}, ready = data.randomizerReady !== false, apply = data.randomizerApply || null;
  $('randomizer-options').hidden = !data.config.settings.randomizer;
  renderStartersLock(data.config.settings, data);
  $('randomizer-spoilers').hidden = !run;
  $('randomizer-spoilers').disabled = Boolean(data.active);
  $('randomizer-apply').hidden = !apply;
  $('randomizer-apply').disabled = Boolean(data.active);
  if (apply) $('randomizer-apply').textContent = apply.revert ? 'Remove from save' : run ? 'Update current save' : 'Apply to current save';
  $('randomizer-reroll').disabled = Boolean(data.active);
  // The fourth, fifth and sixth generations' Pokémon are the randomizer's to choose only once they're added, by a game that knows them
  const settings = data.config.settings, gen4Pokemon = Boolean(settings.generation4Pokemon), gen4Game = data.randomizerGenerations !== false;
  const gen6Pokemon = Boolean(settings.generation6Pokemon), gen6Game = data.randomizerGen6 !== false;
  $('randomizerGen4').disabled = !gen4Pokemon || !gen4Game;
  $('randomizer-gen4').classList.toggle('disabled', !gen4Pokemon || !gen4Game);
  $('randomizer-gen4-note').hidden = !settings.randomizerGen4 || (gen4Pokemon && gen4Game);
  $('randomizer-gen4-note').textContent = !gen4Pokemon ? 'Gen 4 counts once you turn on Generation 4 Pokémon, under Later generations.'
    : 'Update your game to have Gen 4 Pokémon in a randomized run.';
  $('randomizerGen5').disabled = !gen6Pokemon || !gen6Game;
  $('randomizerGen6').disabled = !gen6Pokemon || !gen6Game;
  $('randomizer-gen5').classList.toggle('disabled', !gen6Pokemon || !gen6Game);
  $('randomizer-gen6').classList.toggle('disabled', !gen6Pokemon || !gen6Game);
  $('randomizer-gen56-note').hidden = !(settings.randomizerGen5 || settings.randomizerGen6) || (gen6Pokemon && gen6Game);
  $('randomizer-gen56-note').textContent = !gen6Pokemon ? 'Gen 5 and 6 count once you turn on Generation 5 and 6 Pokémon, under Later generations.'
    : 'Update your game to have Gen 5 and 6 Pokémon in a randomized run.';
  const gen7Pokemon = Boolean(settings.generation7Pokemon), gen7Game = data.randomizerGen7 !== false;
  $('randomizerGen7').disabled = !gen7Pokemon || !gen7Game;
  $('randomizer-gen7').classList.toggle('disabled', !gen7Pokemon || !gen7Game);
  $('randomizer-gen7-note').hidden = !settings.randomizerGen7 || (gen7Pokemon && gen7Game);
  $('randomizer-gen7-note').textContent = !gen7Pokemon ? 'Gen 7 counts once you turn on Generation 7 Pokémon, under Later generations.'
    : 'Update your game to have Gen 7 Pokémon in a randomized run.';
  // Pokémon packs' own Pokémon, which a run can have once the game can choose them
  const packsGame = data.randomizerPacks !== false;
  $('randomizerPacks').disabled = !packsGame;
  $('randomizer-packs-note').textContent = !packsGame ? 'Update your game to have your Pokémon packs\' Pokémon in a randomized run.'
    : 'Your Pokémon packs\' Pokémon can be chosen too, whichever generations are ticked. Keep the same packs for the whole run: adding or removing one changes what it chooses. Anyone you share the seed with needs them too.';
  // No repeats and first forms only, which a run can have once the game knows them
  $('randomizerItemGeneration').disabled = !data.randomizerItems || Boolean(data.active);
  $('randomizer-items-update').hidden = Boolean(data.randomizerItems);
  const noRepeatsGame = data.randomizerNoRepeats !== false, baseFormsGame = data.randomizerBaseForms !== false;
  $('randomizerNoRepeats').disabled = !noRepeatsGame;
  $('randomizer-no-repeats-note').textContent = !noRepeatsGame ? 'Update your game to keep evolution families from repeating in a randomized run.'
    : 'No evolution family comes up twice among the Pokémon you start with and the Shadow Pokémon: start with Raichu, whether the run picks it or you do, and no Pichu or Pikachu is a Shadow Pokémon. With Trainers\' Pokémon on, no trainer\'s team has two of one family either.';
  $('randomizerBaseForms').disabled = !baseFormsGame;
  $('randomizer-base-forms-note').textContent = !baseFormsGame ? 'Update your game to start from first forms in a randomized run.'
    : 'The Pokémon you start with and the Shadow Pokémon are only ones that don\'t evolve from another, such as Charmander or Tauros, so you can raise and evolve them. Trainers\' Pokémon and gifts are chosen as usual.';
  $('randomizer-save-note').textContent = !ready ? 'Update your game to use the randomizer. This version of the game plays every save as normal.'
    : run && (run.options & 64) ? `A randomized run with your Pokémon packs' Pokémon, seed ${run.seed}. Keep the packs it started with to play it as it was made; a New Game uses the settings above.`
    : run && (run.generations & 64) && !gen7Pokemon ? `A randomized run with Gen 7 Pokémon, seed ${run.seed}. Turn on Generation 7 Pokémon, under Later generations, to play it as it was made.`
    : run && (run.generations & 48) && !gen6Pokemon ? `A randomized run with Gen 5 or 6 Pokémon, seed ${run.seed}. Turn on Generation 5 and 6 Pokémon, under Later generations, to play it as it was made.`
    : run && (run.generations & 8) && !gen4Pokemon ? `A randomized run with Gen 4 Pokémon, seed ${run.seed}. Turn on Generation 4 Pokémon, under Later generations, to play it as it was made.`
    : run ? `A randomized run, seed ${run.seed}. It keeps this seed whatever is set here; a New Game uses the settings above.`
      : exists ? 'The normal game. It stays that way: settings here start with your next New Game.'
        : 'No save yet. A New Game uses the settings above.';
}

async function saveSettings() {
  if (changing) return;
  try { refresh(await window.colo.saveSettings(settingsValue())); }
  // A refused change (a task started) must not stay shown as if it were saved.
  catch (error) { if (current) refresh(current); showError(error); }
}

function appendLog(entry) {
  if (entry.sequence <= activityLog.resetSequence()) return;
  activityLog.merge(entry);
  if (entry.stream === 'launcher' && /^(✕|Uncaught launcher error:)/.test(entry.text)) {
    consoleFailed = true;
    renderConsoleState(current?.active);
    setConsoleOpen(true);
  }
  scheduleLogRender();
}

function scheduleLogRender() {
  if (logRenderPending) return;
  logRenderPending = true;
  requestAnimationFrame(() => {
    logRenderPending = false;
    const log = $('log');
    const entries = activityLog.snapshot();
    log.replaceChildren(...entries.map(entry => {
      const line = document.createElement('span');
      line.className = `log-line log-${entry.stream}${entry.stream === 'launcher' && entry.text.startsWith('✕') ? ' log-error' : ''}`;
      line.textContent = window.coloActivityLog.formatEntry(entry) + '\n';
      return line;
    }));
    $('console-empty').hidden = Boolean(entries.length);
    $('console-entry-count').textContent = `${entries.length} ${entries.length === 1 ? 'entry' : 'entries'}`;
    if (consoleFollowing) log.scrollTop = log.scrollHeight;
  });
}

function resetLog(sequence) {
  if (sequence <= activityLog.resetSequence()) return;
  activityLog.reset(sequence);
  $('log').textContent = '';
  $('copy-log-result').textContent = '';
  $('copy-activity-log').textContent = 'Copy log';
  consoleFailed = false;
  setConsoleFollowing(true);
  renderConsoleState(current?.active);
  scheduleLogRender();
}

for (const [id, method] of Object.entries({
  'choose-rom': 'chooseRom', 'choose-rom-settings': 'chooseRom',
  'choose-repo-settings': 'chooseRepo', 'choose-location': 'chooseLocation',
  'play-installed': 'play', 'play-previous': 'playPrevious', 'build': 'build',
  'clean-preview': 'cleanPreview', clean: 'clean', 'remove-build-tools': 'removeBuildTools', 'backup-saves': 'backupSaves',
  'open-backups': 'openBackups', stop: 'stop'
})) $(id).addEventListener('click', () => action(method));
// Update game (Settings) builds the new game and stays in the launcher.
async function updateOnly() {
  await action('updatePort');
  if (current.binaryReady && !current.game.needsUpdate && !current.active)
    setMessage(`Updated to game ${current.game.installedVersion || current.game.availableVersion}. Play whenever you're ready.`);
}
$('update-port').addEventListener('click', updateOnly);
// The Play menu's Update only / Prepare only gets everything Play would first, so Play later starts straight away.
async function prepareOnly() {
  const update = current.binaryReady;
  setupPending = true;
  refresh(current);
  try { await action('prepareGame'); } finally { setupPending = false; if (current) refresh(current); }
  if (current.binaryReady && !current.game.needsUpdate && !current.active)
    setMessage(update ? `Updated to game ${current.game.installedVersion || current.game.availableVersion}. Play whenever you're ready.`
      : 'The game is ready. Play whenever you\'re ready.');
}
// The menu sits in the top layer, above the panel that would clip it, and closes on a click outside or Escape.
$('play-menu').addEventListener('beforetoggle', event => {
  if (event.newState !== 'open') return;
  const anchor = $('play').getBoundingClientRect();
  $('play-menu').style.maxHeight = `${anchor.top - 20}px`;
  $('play-menu').style.left = `${anchor.left}px`;
  $('play-menu').style.bottom = `${window.innerHeight - anchor.top + 10}px`;
});
$('play-menu').addEventListener('toggle', event => {
  playMenuOpen = event.newState === 'open';
  $('play-more').setAttribute('aria-expanded', String(playMenuOpen));
  if (playMenuOpen) playMenuItems()[0]?.focus();
});
const playMenuItems = () => [...$('play-menu').querySelectorAll('.play-menu-item')].filter(item => !item.hidden);
$('play-menu').addEventListener('keydown', event => {
  const items = playMenuItems(), step = { ArrowDown: 1, ArrowUp: -1 }[event.key];
  if (!step) return;
  event.preventDefault();
  items[(items.indexOf(document.activeElement) + step + items.length) % items.length]?.focus();
});
function closePlayMenu() {
  if (!playMenuOpen) return false;
  $('play-menu').hidePopover();
  $('play-more').focus();
  return true;
}
for (const [id, run] of Object.entries({
  'menu-default': () => $('play').click(),
  'menu-update-play': () => runWizardAction('updateAndPlay'),
  'menu-update-only': prepareOnly,
  'menu-play-now': () => action('play'),
  'menu-app': changeAppMenu
})) $(id).addEventListener('click', () => { $('play-menu').hidePopover(); run(); });

async function changeAppMenu() {
  const { id, name } = chosenGame(current), change = current.appMenuAction;
  try {
    await window.colo.changeAppMenu(id, change);
    setMessage(change === 'remove' ? `Removed ${name} from your app menu.`
      : `Find ${name} under Games in your app menu.`);
  } catch (error) { showError(error); }
  await sync().catch(showError);
}

// Already running: use the same game picker and installed game as Play now.
// Leave setup and downloads to the player, just like a cold --play start.
window.colo.onAppMenuPlay?.(async id => {
  if (!current || current.active || setupPending || choosingGame || document.querySelectorAll('.launcher-modal[open]').length) return;
  showPage('play');
  await chooseGame(id);
  if (chosenGame(current).id === id && current.romReady && !current.active && !needsBuild('launchGame'))
    await action('play');
});

// --- Changelog: changelog.json in the launcher repository (src/changelog.js). Each release lists its
// launcher changes and the game it pins. After an update it opens once on the newest release since the last.
// Beta builds also get Beta's hand-written notes, shown again whenever they change.
// Beta and the releases are listed down the left; the chosen one shows its launcher and game changes side
// by side, each as a bold headline over its details (src/changelog-text.js), with its fixes as a checklist.
function changelogDate(date) {
  return date ? new Date(`${date}T12:00:00`).toLocaleDateString(undefined, { year: 'numeric', month: 'short', day: 'numeric' }) : '';
}
function changelogNode(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text != null) node.textContent = text;
  return node;
}
// Long details are cut to a few lines; those changes open in full on a click, or A on a controller.
function changelogToggle(change) {
  if (!change.classList.contains('can-open')) return;
  const open = !change.classList.contains('open');
  change.classList.toggle('open', open);
  change.setAttribute('aria-expanded', String(open));
}
function changelogClamps() {
  for (const change of $('changelog-columns').querySelectorAll('.changelog-change')) {
    const open = change.classList.contains('open');
    const more = open || [...change.querySelectorAll('.changelog-clamp')].some(node => node.scrollHeight > node.clientHeight + 1);
    change.classList.toggle('can-open', more);
    if (more) { change.tabIndex = 0; change.setAttribute('role', 'button'); change.setAttribute('aria-expanded', String(open)); }
    else for (const name of ['tabindex', 'role', 'aria-expanded']) change.removeAttribute(name);
  }
}
window.addEventListener('resize', () => { if (page === 'changelog') changelogClamps(); });
function changelogChange(text, withTag) {
  const { tag, headline, runOn, body } = window.coloChangelogText.splitChange(text);
  const change = changelogNode('div', 'changelog-change');
  const head = changelogNode('p', 'changelog-headline');
  if (withTag && tag) head.append(changelogNode('span', `changelog-tag${tag === 'Multiplayer' ? ' multiplayer' : ''}`, tag));
  head.append(changelogNode('strong', null, headline));
  if (runOn) { head.append(runOn); head.classList.add('changelog-clamp'); }
  change.append(head);
  if (body) change.append(changelogNode('p', 'changelog-details changelog-clamp', body));
  change.addEventListener('click', () => changelogToggle(change));
  change.addEventListener('keydown', event => {
    if (event.key === 'Enter' || event.key === ' ') { event.preventDefault(); changelogToggle(change); }
  });
  return change;
}
function changelogColumn(heading, lines) {
  const column = changelogNode('section', 'changelog-column');
  const title = changelogNode('h3', null, heading);
  title.append(changelogNode('span', 'changelog-count', String(lines.length)));
  const fixed = line => window.coloChangelogText.splitChange(line).fix;
  column.append(title, ...lines.filter(line => !fixed(line)).map(line => changelogChange(line, true)));
  const fixes = lines.filter(fixed);
  if (fixes.length) {
    const list = changelogNode('ul', 'changelog-fixes');
    list.append(...fixes.map(line => { const item = changelogNode('li'); item.append(changelogChange(line, false)); return item; }));
    column.append(changelogNode('h4', null, `Fixes · ${fixes.length}`), list);
  }
  return column;
}
// Beta first when this build has its notes, then every release, newest first.
function changelogEntries(data) {
  const entries = data.releases.map(release => ({ key: release.version, release,
    hotfixOf: data.releases.find(other => other.version === release.hotfixFor) || null,
    badge: data.unseen.includes(release.version) ? ['New', 'badge good'] : release.version === data.current ? ['Installed', 'badge'] : null }));
  if (data.beta) entries.unshift({ key: 'beta', beta: data.beta, badge: data.beta.unseen ? ['New', 'badge good'] : ['Not released yet', 'badge warn'] });
  return entries;
}
let changelogButtons = [];
function changelogStatus(text) {
  $('changelog-status').textContent = text;
  $('changelog-status').hidden = false;
  $('changelog-head').hidden = true;
  $('changelog-columns').replaceChildren();
}
function changelogShow(entry) {
  for (const button of changelogButtons) {
    const active = button.dataset.key === entry.key;
    button.classList.toggle('active', active);
    if (active) button.setAttribute('aria-current', 'true'); else button.removeAttribute('aria-current');
  }
  const release = entry.release;
  $('changelog-status').hidden = true;
  $('changelog-head').hidden = false;
  $('changelog-version').textContent = entry.beta ? 'Beta' : `v${release.version}`;
  $('changelog-badge').hidden = !entry.badge;
  if (entry.badge) [$('changelog-badge').textContent, $('changelog-badge').className] = entry.badge;
  $('changelog-meta').textContent = entry.beta ? 'In this Beta build, not in a release yet. Beta uses the newest game from its main branch.'
    : [changelogDate(release.date), release.game?.version && `Game ${release.game.version}`, release.title].filter(Boolean).join(' · ');
  const launcher = entry.beta ? entry.beta.launcher : release.launcher, game = entry.beta ? entry.beta.game : release.game?.changes || [];
  const columns = (launcherLines, gameLines) => [['Launcher', launcherLines], ['Game', gameLines]]
    .filter(([, lines]) => lines.length).map(([heading, lines]) => changelogColumn(heading, lines));
  // A hotfix: the fix in its own box, then the release it fixes in full, so its notes stay in view.
  const base = entry.hotfixOf;
  $('changelog-columns').classList.toggle('changelog-full', Boolean(base));
  if (base) {
    const fix = changelogNode('div', 'changelog-hotfix');
    fix.append(changelogNode('p', 'changelog-hotfix-label', release.title || 'Hotfix'),
      ...[...game, ...launcher].map(line => changelogChange(line, false)));
    const heading = changelogNode('div', 'changelog-base-head');
    heading.append(changelogNode('h3', null, `Everything new in v${base.version}`),
      changelogNode('p', null, [changelogDate(base.date), base.game?.version && `Game ${base.game.version}`].filter(Boolean).join(' · ')));
    $('changelog-columns').replaceChildren(fix, heading, ...columns(base.launcher, base.game?.changes || []));
  } else {
    $('changelog-columns').replaceChildren(...columns(launcher, game));
  }
  $('changelog-detail').scrollTop = 0;
  requestAnimationFrame(changelogClamps);
}
function renderChangelog(data, onlyUnseen) {
  const entries = changelogEntries(data);
  const unseen = entries.filter(entry => entry.badge?.[0] === 'New'), releases = unseen.filter(entry => entry.release);
  $('changelog-title').textContent = !onlyUnseen ? "What's new" : releases.length ? `Updated to v${data.current}` : "What's new in Beta";
  $('changelog-subtitle').textContent = !onlyUnseen ? 'Launcher and game updates'
    : releases.length ? `What's new in the launcher and game since you last opened it.` : "Changes in this Beta that aren't in a release yet.";
  changelogButtons = entries.map(entry => {
    const button = changelogNode('button', `changelog-version${entry.beta ? ' beta' : ''}`);
    button.dataset.key = entry.key;
    const name = changelogNode('span', 'changelog-version-name');
    name.append(changelogNode('strong', null, entry.beta ? 'Beta' : `v${entry.release.version}`));
    if (entry.release && entry.badge) {
      const dot = changelogNode('i', `changelog-dot${entry.badge[0] === 'New' ? ' new' : ''}`);
      dot.title = entry.badge[0];
      name.append(dot);
    }
    button.append(name, changelogNode('small', null, entry.beta ? (entry.beta.unseen ? 'New notes' : 'Not released yet') : changelogDate(entry.release.date)));
    button.addEventListener('click', () => changelogShow(entry));
    return button;
  });
  $('changelog-nav').replaceChildren(...changelogButtons);
  if (!entries.length) return changelogStatus('No changes are listed yet.');
  // After an update, the newest release since the last (or Beta's new notes); otherwise the top of the list.
  changelogShow(onlyUnseen ? releases[0] || unseen[0] || entries[0] : entries[0]);
}
// The What's new tab shows every release; after an update it opens on the newest one.
let changelogUnseen = false;
async function showChangelog() {
  if (changelogUnseen) { changelogUnseen = false; return; }
  $('changelog-title').textContent = "What's new";
  $('changelog-subtitle').textContent = 'Launcher and game updates';
  $('changelog-nav').replaceChildren();
  changelogStatus('Loading…');
  try { renderChangelog(await window.colo.changelog(), false); }
  catch (_) { changelogStatus("The changelog couldn't be loaded. Try again later."); }
}
onPage('changelog', { show() { $('changelog-new').hidden = true; showChangelog(); } });
// Opens once per update. Away from Play, over another window or during a running task it waits for the next start.
async function showWhatsNew() {
  try {
    const data = await window.colo.changelog();
    if (data.unseen.length || data.beta?.unseen) {
      // Not opened now: the What's new button keeps a dot until it is.
      $('changelog-new').hidden = page === 'changelog';
      if (current?.active || page !== 'play' || [...document.querySelectorAll('.launcher-modal')].some(dialog => dialog.open)) return;
      renderChangelog(data, true);
      changelogUnseen = true;
      showPage('changelog');
    }
    await window.colo.markChangelogSeen();
  } catch (_) { /* the changelog button still works */ }
}
$('changelog-page').addEventListener('click', () => window.colo.openChangelogPage().catch(error => setMessage(errorText(error))));
// The invite opens in the browser, even while the game builds or runs.
$('discord').addEventListener('click', () => window.colo.openDiscord().catch(error => setMessage(errorText(error))));
// Copies the header's version line, for pasting into a support ticket.
const copyVersions = $('copy-versions');
let copiedTimer = null;
copyVersions.addEventListener('click', async () => {
  try {
    await navigator.clipboard.writeText($('version-summary').textContent);
  } catch (error) { setMessage(`Couldn't copy the versions: ${errorText(error)}`); return; }
  copyVersions.classList.add('copied');
  $('copy-versions-result').textContent = 'Copied.';
  clearTimeout(copiedTimer);
  copiedTimer = setTimeout(() => { copyVersions.classList.remove('copied'); $('copy-versions-result').textContent = ''; }, 1500);
});
// --- Graphics presets (src/presets.js). Choosing one sets its picture settings; the settings
// file keeps the choice only while they still match it (port.js), so a change by hand shows Custom.
if (globalThis.ColoPresets) $('graphicsPreset').replaceChildren(...ColoPresets.CHOICES.map(({ id, label }) => {
  const option = document.createElement('option'); option.value = id; option.textContent = label; return option;
}));
function renderPreset() {
  if (!globalThis.ColoPresets) return;
  $('graphicsPreset-detail').textContent = ColoPresets.CHOICES.find(choice => choice.id === $('graphicsPreset').value)?.detail || '';
}
$('graphicsPreset').addEventListener('change', () => {
  const preset = globalThis.ColoPresets && ColoPresets.find($('graphicsPreset').value);
  if (preset) for (const [key, value] of Object.entries(preset.values)) {
    if (typeof value === 'boolean') $(key).checked = value;
    else $(key).value = String(value);
  }
  renderRanges();
  renderDependents();
  renderPreset();
  saveSettings();
});

function renderCrashReports({ count, newest, folder }) {
  $('crash-reports-note').textContent = count
    ? `${count === 1 ? 'One report' : `${count} reports`} from the game, the newest from ${new Date(newest).toLocaleString()}. They stay on this computer until you share one.`
    : `None so far. If the game crashes, its report is saved in ${folder}.`;
  $('copy-crash-report').disabled = !count;
}
$('copy-crash-report').addEventListener('click', async () => {
  try { await window.colo.copyCrashReport(); $('crash-report-result').textContent = 'Copied.'; }
  catch (error) { showError(error); }
});
$('open-crash-reports').addEventListener('click', () => window.colo.openCrashReports().catch(showError));

// Send logs (log-report.js): the main process offers them when the game crashes or a step fails, and Settings → Launcher
// can send them any time. Each offer is shown once; Not now and the close button let it go.
let reportOffer = null, reportSent = false, reportAsked = false;
// What the note's box suggests, for what went wrong.
const REPORT_NOTE = {
  crash: ['What were you doing when it happened?', "For example: I'd just beaten Miror B. and opened the PC, and the game closed."],
  step: ['What were you doing when it happened?', 'For example: I turned on HD textures and clicked Update & play.'],
  manual: ["What's wrong?", 'For example: the music stops after I leave the Pokémon Center in Phenac.']
};
const reportOffersShown = new Set();
const megabytes = bytes => bytes >= 1048576 ? `${(bytes / 1048576).toFixed(1)} MB` : `${Math.max(1, Math.round(bytes / 1024))} KB`;
function showReportOffer(offer) {
  if (!offer) {
    // a new log started: the one offered is gone
    if (reportOffer && !reportSent && $('report-logs').open) $('report-logs').close();
    return;
  }
  if (reportOffersShown.has(offer.id)) return;
  reportOffersShown.add(offer.id);
  reportOffer = offer;
  reportSent = false;
  $('report-logs-title').textContent = offer.kind === 'crash' ? `${offer.game || 'The game'} crashed`
    : offer.kind === 'step' ? `${offer.label || 'A step'} didn't finish` : 'Send logs to the developers';
  $('report-logs-lead').textContent = offer.kind === 'manual'
    ? 'Something not right? The log of this session shows the developers what the launcher and game did.'
    : 'Sending the logs to the developers helps them find and fix it. Nothing is sent unless you choose Send logs.';
  $('report-logs-error').hidden = !offer.message;
  $('report-logs-error').textContent = offer.message || '';
  renderOpenglOffer();
  $('report-logs-note').value = '';
  const [noteLabel, notePlaceholder] = REPORT_NOTE[offer.kind] || REPORT_NOTE.step;
  $('report-logs-note-label').textContent = noteLabel;
  $('report-logs-note').placeholder = notePlaceholder;
  $('report-logs-note-box').classList.remove('wanted');
  reportAsked = false;
  $('report-logs-includes').textContent = `Sends the activity log of this session${offer.logSize ? ` (${megabytes(offer.logSize)}${offer.logSize > 9 * 1048576 ? ', compressed and cut down to fit' : ''})` : ''}`
    + `${offer.crashReport ? ', the game\'s crash report' : ''}, your launcher settings, and your launcher, game and system versions`
    + ' to the developers on Discord. Your user folder is taken out of file paths.';
  $('report-logs-never-row').hidden = offer.kind === 'manual';
  $('report-logs-never').checked = false;
  $('report-logs-status').textContent = '';
  $('report-logs-send').disabled = false;
  $('report-logs-send').hidden = false;
  $('report-logs-skip').textContent = 'Not now';
  if (!$('report-logs').open) $('report-logs').showModal();
  $('report-logs-note').focus();
}
// Closed without sending (Not now, ×, Escape): this offer isn't made again.
$('report-logs').addEventListener('close', () => {
  const offer = reportOffer;
  reportOffer = null;
  if (!offer || reportSent) return;
  const never = $('report-logs-never').checked && offer.kind !== 'manual';
  window.colo.dismissReport({ id: offer.id, never }).then(() => { if (never) return sync(); }).catch(showError);
});
$('report-logs-skip').addEventListener('click', () => $('report-logs').close());
$('report-logs-send').addEventListener('click', async () => {
  const offer = reportOffer;
  if (!offer) return;
  // An empty note is asked for once (Send logs again sends without it); logs sent from Settings need one, with no error to go by.
  const noteBox = $('report-logs-note-box');
  if (!$('report-logs-note').value.trim() && (offer.kind === 'manual' || !reportAsked)) {
    reportAsked = true;
    noteBox.classList.add('wanted');
    $('report-logs-status').textContent = offer.kind === 'manual'
      ? 'Say what\'s wrong first, so the developers know what to look for in the log.'
      : 'A quick sentence about what you were doing helps a lot. Click Send logs again to send without one.';
    $('report-logs-note').focus();
    return;
  }
  noteBox.classList.remove('wanted');
  $('report-logs-send').disabled = true;
  $('report-logs-status').textContent = 'Sending…';
  try {
    const sent = await window.colo.sendReport({ id: offer.id, note: $('report-logs-note').value, contact: $('report-logs-contact').value });
    reportSent = true;
    $('report-logs-status').textContent = `Sent. Thank you! If you ask about it on Discord, mention report ${sent.id}.`;
    $('report-logs-send').hidden = true;
    $('report-logs-skip').textContent = 'Close';
  } catch (error) {
    $('report-logs-status').textContent = errorText(error);
    $('report-logs-send').disabled = false;
  }
});

// Use OpenGL, after Vulkan lost the graphics device (main.js offerOpengl): a button beside the error it was offered for,
// in the message and in Send logs.
function renderOpenglOffer() {
  const offeredFor = text => Boolean(openglOffer && text === openglOffer.message);
  for (const id of ['message-opengl', 'report-logs-use-opengl']) $(id).textContent = openglOffer?.again ? 'Use OpenGL and play again' : 'Use OpenGL';
  $('message-opengl').hidden = !offeredFor($('message-text').textContent);
  $('report-logs-opengl').hidden = !offeredFor(reportOffer?.message);
}
async function useOpengl() {
  const offer = openglOffer;
  if (!offer) return;
  openglOffer = current.openglOffer = null;
  if ($('report-logs').open) $('report-logs').close();
  setMessage('');
  try { refresh(await window.colo.useOpengl(offer.id)); }
  catch (error) { showError(error); return; }
  if (offer.again) await action(offer.again);
  else setMessage('The game now draws with OpenGL.');
}
$('message-opengl').addEventListener('click', useOpengl);
$('report-logs-use-opengl').addEventListener('click', useOpengl);
window.colo.onOpenglOffer(offer => {
  openglOffer = offer;
  if (current) current.openglOffer = offer;
  renderOpenglOffer();
});

// Close the old game, after Play found the game still running from before (main.js offerCloseGame): a button beside
// that error, which ends the old game and plays.
function renderCloseGameOffer() {
  $('message-close-game').hidden = !(closeGameOffer && $('message-text').textContent === closeGameOffer.message);
}
$('message-close-game').addEventListener('click', async () => {
  const offer = closeGameOffer;
  if (!offer) return;
  closeGameOffer = current.closeGameOffer = null;
  setMessage('');
  try { refresh(await window.colo.closeOldGame(offer.id)); }
  catch (error) { showError(error); return; }
  if (offer.again) await action(offer.again);
  else setMessage('The game from before is closed.');
});
window.colo.onCloseGameOffer(offer => {
  closeGameOffer = offer;
  if (current) current.closeGameOffer = offer;
  renderCloseGameOffer();
});

// A modified disc (main.js checkDisc): said once, in the message box when nothing else is in it (else at the next
// refresh), and not again for that disc.
function showDiscNotice(notice) {
  if (!notice || !$('message').hidden) return;
  setMessage(notice.message);
  if (current?.discNotice?.key === notice.key) current.discNotice = null;
  window.colo.discNoticeSeen(notice.key).catch(() => {});
}
window.colo.onDiscNotice(notice => {
  if (current) current.discNotice = notice;
  showDiscNotice(notice);
});

$('send-logs').addEventListener('click', () => window.colo.manualReportOffer().then(showReportOffer).catch(showError));
window.colo.onReportOffer(offer => showReportOffer(offer));
$('get-installer').addEventListener('click', () => window.colo.openReleasesPage().catch(showError));

// Steam, the banner on Play: Add to Steam while the launcher can add
// itself and is not in the library yet, then a tick once it is there. Selecting
// the tick updates the shortcut's artwork and Skip Launcher. A shortcut made by
// hand without --no-sandbox, which won't open in Game Mode, shows a fix instead.
const STEAM_DETAIL = $('steam-banner-detail').textContent;
let steam = {};
function steamBannerText() {
  if (steam.needsFix) return { title: 'Fix for Game Mode', mark: '!', detail: steam.available
    ? "Steam's shortcut is missing --no-sandbox. Select to fix it" : 'In Steam, add --no-sandbox to its launch options' };
  if (steam.inSteam) return { title: 'In your Steam library', mark: '✓', detail: steam.available
    ? 'Select to update its artwork or Skip Launcher' : 'Play from Steam, Big Picture or Game Mode' };
  return { title: 'Add to Steam', mark: '+', detail: STEAM_DETAIL };
}
function renderSteamBanner() {
  const banner = $('add-to-steam'), text = steamBannerText();
  banner.hidden = !steam.available && !steam.inSteam;
  banner.classList.toggle('in-steam', Boolean(steam.inSteam) && !steam.needsFix);
  banner.classList.toggle('needs-fix', Boolean(steam.needsFix));
  banner.disabled = !steam.available;
  $('steam-banner-title').textContent = text.title;
  $('steam-banner-detail').textContent = text.detail;
  $('steam-banner-mark').textContent = text.mark;
  banner.setAttribute('aria-label', `${text.title}. ${text.detail}`);
}
async function refreshSteamBanner() {
  try { steam = await window.colo.steamStatus() || {}; } catch { steam = {}; }
  renderSteamBanner();
}
// One Steam dialog: from the banner (add, or update once in Steam), or offered
// once by Play on SteamOS, which then plays whatever the player chooses. Each
// game has its own shortcut: the dialog is the chosen game's (steam.name).
const STEAM_MODES = {
  add: name => ({ kicker: 'Add to Steam', intro: `Adds ${name} to your Steam library, with artwork.`, cancel: 'Cancel', confirm: 'Add to Steam' }),
  update: () => ({ kicker: 'In your Steam library', intro: "It's already in Steam. Update it to refresh its artwork, or to turn Skip Launcher on or off.",
    cancel: 'Cancel', confirm: 'Update in Steam' }),
  offer: name => ({ kicker: 'Play from Steam?', intro: `Add ${name} to your Steam library and start it from Game Mode like your other games. We'll only ask once: the Add to Steam banner on the home screen does it any time.`,
    cancel: 'Not now', confirm: 'Add to Steam & play' }),
  fix: name => ({ kicker: 'Fix for Game Mode', intro: `${name} is in your Steam library, but its shortcut is missing the --no-sandbox launch option, so it won't open in Game Mode. Let the launcher fix it: it keeps the shortcut's play time, collections and controller layout, and adds the artwork.`,
    cancel: 'Not now', confirm: 'Fix shortcut' })
};
let playAfterSteam = false;
function openSteamDialog(mode) {
  const name = steam.name || chosenGame(current).name;
  const text = STEAM_MODES[mode](name);
  $('steam-add-title').textContent = name;
  $('steam-add-kicker').textContent = text.kicker;
  $('steam-add-intro').textContent = text.intro;
  $('steam-add-cancel').textContent = text.cancel;
  $('steam-add-confirm').textContent = text.confirm;
  $('steam-skip-launcher').checked = ['update', 'fix'].includes(mode) && Boolean(steam.skipLauncher);
  playAfterSteam = mode === 'offer';
  $('steam-add').showModal();
}
// Not now, Esc or × after Play's offer: play as the player asked.
$('steam-add').addEventListener('close', () => {
  if (!playAfterSteam) return;
  playAfterSteam = false;
  runWizardAction('launchGame');
});
// Play's offer, on SteamOS while the launcher isn't in Steam yet. True when shown.
function offerSteam() {
  if (!steam.offer || current?.active) return false;
  steam.offer = false;
  window.colo.steamOffered('play').catch(() => {});
  openSteamDialog('offer');
  return true;
}
// Opening the launcher offers once to fix a shortcut without --no-sandbox.
function offerSteamFix() {
  if (!steam.offerFix || current?.active || page !== 'play' || [...document.querySelectorAll('.launcher-modal')].some(dialog => dialog.open)) return;
  steam.offerFix = false;
  window.colo.steamOffered('fix').catch(() => {});
  openSteamDialog('fix');
}
$('add-to-steam').addEventListener('click', () => openSteamDialog(steam.needsFix ? 'fix' : steam.inSteam ? 'update' : 'add'));
$('steam-add-confirm').addEventListener('click', async () => {
  const play = playAfterSteam, fixing = Boolean(steam.needsFix);
  playAfterSteam = false;
  $('steam-add').close();
  $('add-to-steam').disabled = true;
  $('steam-banner-detail').textContent = steam.needsFix ? 'Fixing in Steam…' : steam.inSteam ? 'Updating in Steam…' : 'Adding to Steam…';
  let failed = false;
  try {
    const done = await window.colo.addToSteam({ play: $('steam-skip-launcher').checked });
    if (done.cancelled) setMessage('Not added. Steam needs to close for a moment to add the launcher.');
    else {
      const art = done.artwork === done.total ? ' with its artwork'
        : done.artwork ? ` with ${done.artwork} of ${done.total} artwork images (SteamGridDB didn't send the rest)` : " without artwork (SteamGridDB couldn't be reached)";
      const skip = done.play ? ' It starts the game straight away; open the launcher itself now and then for launcher updates.' : '';
      setMessage(fixing ? `Fixed "${done.name}" in Steam${art}: it opens in Game Mode now. ${done.reopened ? 'Steam is opening again.' : 'Open Steam to find it.'}${skip}`
        : `${done.added ? 'Added' : 'Updated'} "${done.name}" in your Steam library${art}. ${done.reopened ? 'Steam is opening again.' : 'Open Steam to find it.'}${skip}`);
    }
  } catch (error) { failed = true; showError(error); }
  finally {
    await refreshSteamBanner();
    await sync();
  }
  // Play's offer plays afterwards, keeping the Steam message in view; an error stays to be read.
  if (play && !failed) {
    const shown = $('message-text').textContent;
    runWizardAction('launchGame');
    if (shown) setMessage(shown);
  }
});
refreshSteamBanner().then(offerSteamFix);

// The Substitute doll's pictures (a later generation's Pokémon without a model is the doll), rendered once for each
// game's disc from its own model there (doll-icons.js), quietly: without them a doll shows its base's pictures.
let dollIconsTried = null;
function renderDollIcons(data) {
  const key = `${data.config?.game}\0${data.config?.rom}`;
  if (!data.dollIconsDue || dollIconsTried === key || !window.colo.dollModel) return;
  dollIconsTried = key;
  Promise.all([import('./doll-icons.js'), window.colo.dollModel()])
    .then(async ([icons, doll]) => refresh(await window.colo.saveDollIcons(await icons.renderDollIcons(doll))))
    .catch(error => console.warn(`Substitute doll pictures: ${errorText(error)}`));
}

// --- The setup guide (Choose how you play): a new player's Begin setup starts the game's build and shows the guide over
// it, so the features they would otherwise only find in Settings are offered while they wait, before they ever press
// Play. Each switch on it stands for the Settings switch of the same name (guide-<setting>); they save together when the
// guide finishes, which they can while the game builds, as none of them is a build's (port.withGuideSettings). The pages
// and cards a game hasn't got are left out. Settings → Gameplay opens it again. guideThen: what finishing it does next:
// 'build' (the game is setting up behind it), 'play' (a first Play), or nothing (opened from Settings).
const GUIDE_PAGES = [
  { id: 'generations', feature: 'generations', title: 'Pokémon from later generations', lead: 'Bring Pokémon from newer games to Orre, for the randomizer, the Pokédex and online battles.' },
  // each range of Pokémon's models (Pokémon models: src/model-sources.js), and the disc or ROM the ones chosen need
  { id: 'models', feature: 'pbrAssets', title: 'Choose your Pokémon models',
    lead: 'Each range can have models, icons and cries made from your own copy of Pokémon Battle Revolution or a 3DS Pokémon game. A Pokémon without one is a Substitute doll, with no cry.' },
  { id: 'randomizer', feature: 'randomizer', title: 'Randomize your adventure', lead: 'Meet different Pokémon every playthrough. A seed picks them when you start a New Game.' },
  { id: 'extras', title: 'Handy extras', lead: 'Conveniences from later Pokémon games. Turn on the ones you like.' },
  { id: 'ready', title: "You're all set", lead: "Here's how your game will play. Everything can be changed later in Settings." }
];
// each switch, with the game feature it needs
const GUIDE_GENERATIONS = { generation4Pokemon: 'generations', generation6Pokemon: 'generations', generation7Pokemon: 'generations' };
const GUIDE_RANDOMIZER = { randomizer: 'randomizer', randomizerShadow: 'randomizer', randomizerStarters: 'randomizer', randomizerTrainers: 'randomizer', randomizerGifts: 'randomizer' };
const GUIDE_EXTRAS = { pokemonFollow: 'follower', expAll: 'expAll', healAfterBattle: 'healAfterBattle', infiniteTms: 'infiniteTms', skipMovies: 'skipMovies', chooseHero: 'playAs', chooseStarters: 'starters', moveRelearner: 'moveRelearner', coop: 'coop' };
const GUIDE_SWITCHES = { ...GUIDE_GENERATIONS, ...GUIDE_RANDOMIZER, ...GUIDE_EXTRAS };
const GUIDE_RULES = ['3', '4', '6', '7'];
const guideRules = () => GUIDE_RULES.find(rules => $(`guide-rules-${rules}`).checked) || '3';
const guideOn = key => $(`guide-${key}`).checked && gameHas(current, GUIDE_SWITCHES[key]);
// The story gives no Pokémon of a later generation: the randomizer is how they turn up in it. Adding one in the guide
// turns the randomizer on with it (the player can still turn it off), and its generation goes into the mix.
const GUIDE_RANDOMIZER_GENS = { generation4Pokemon: ['randomizerGen4'], generation6Pokemon: ['randomizerGen5', 'randomizerGen6'], generation7Pokemon: ['randomizerGen7'] };
for (const key of Object.keys(GUIDE_RANDOMIZER_GENS)) $(`guide-${key}`).addEventListener('change', () => {
  if ($(`guide-${key}`).checked && gameHas(current, 'randomizer')) $('guide-randomizer').checked = true;
});
const shownGuidePages = () => GUIDE_PAGES.filter(each => (!each.feature || gameHas(current, each.feature)) && (!each.when || each.when()));
// The later generations on, by number: 'Generation 4, 5, 6 and 7' (or '' for none)
const GUIDE_GENERATION_NUMBERS = { generation4Pokemon: [4], generation6Pokemon: [5, 6], generation7Pokemon: [7] };
function guideGenerations(keys = Object.keys(GUIDE_GENERATION_NUMBERS)) {
  const numbers = keys.filter(guideOn).flatMap(key => GUIDE_GENERATION_NUMBERS[key]);
  return !numbers.length ? '' : `Generation ${numbers.length > 1 ? `${numbers.slice(0, -1).join(', ')} and ${numbers.at(-1)}` : numbers[0]}`;
}
// Pokémon models (src/model-sources.js): a choice for each range shown (the game's own always, Generation 4 and 5 to 7
// with them on), then the disc and ROM those choices need, which can be chosen here even while the game builds. The
// guide shows Generation 4's 'auto' as what it is now (Battle Revolution's with the disc, else the 3DS ROM's), and keeps
// it 'auto' unless the player picks another (guideGen4Auto).
const GUIDE_RANGES = { own: ['original', 'pbr', '3ds'], gen4: ['pbr', '3ds', 'substitute'], later: ['3ds', 'substitute'] };
const guideRange = name => GUIDE_RANGES[name].find(value => $(`guide-${name}-${value}`).checked) || GUIDE_RANGES[name][0];
let guideGen4Auto = null;
// the generations on in the guide each range covers
const guideLaterOn = () => guideOn('generation6Pokemon') || guideOn('generation7Pokemon');
// Each source: which ranges use it, their counts, and its file
const GUIDE_SOURCES = {
  pbr: { value: 'pbr', state: () => current?.pbr, usable: pbr => pbrDiscUsable(pbr), check: pbr => pbrCheck(pbr),
    file: pbr => pbr.disc, method: 'choosePbrDisc', name: 'your Battle Revolution disc', choose: 'Choose disc', what: 'A file of your own Wii disc: .rvz, .iso or .wbfs.' },
  usum: { value: '3ds', state: () => current?.usum, usable: usum => usumRomUsable(usum), check: usum => usumCheck(usum),
    file: usum => usum.rom, method: 'chooseUsumRom', name: 'your 3DS ROM', choose: 'Choose ROM',
    what: 'Your own game as a decrypted .3ds file. It gives the bag and shops their item pictures too.' }
};
// the ranges a source's models are for, as the guide has them: [{ who, count }]
function guideRangesOf(kind) {
  const value = GUIDE_SOURCES[kind].value, out = [];
  if (guideRange('own') === value) out.push({ who: 'the game\'s own', count: 386 });
  if (guideOn('generation4Pokemon') && guideRange('gen4') === value) out.push({ who: 'Generation 4', count: 107 });
  if (guideRange('later') === value) {
    if (guideOn('generation6Pokemon')) out.push({ who: 'Generation 5 and 6', count: 228 });
    if (guideOn('generation7Pokemon')) out.push({ who: 'Generation 7', count: 86 });
  }
  return out;
}
// the sources the guide's choices use, where this game makes models from them
const guideSources = () => !gameHas(current, 'pbrAssets') ? []
  : Object.keys(GUIDE_SOURCES).filter(kind => guideRangesOf(kind).length && GUIDE_SOURCES[kind].state()?.supported);
// whether the guide's generations and model choices are the ones saved (then what's made is all a source makes)
function guideMatchesSaved() {
  const settings = current?.config.settings || {};
  return Object.keys(GUIDE_GENERATIONS).every(key => Boolean(settings[key]) === guideOn(key)) && guideModelValues().ownModels === settings.ownModels
    && guideModelValues().gen4Models === settings.gen4Models && guideModelValues().laterModels === settings.laterModels;
}
function guideModelValues() {
  const gen4 = guideRange('gen4');
  return { ownModels: guideRange('own'), gen4Models: guideGen4Auto && gen4 === guideGen4Auto ? 'auto' : gen4, laterModels: guideRange('later') };
}
// what each source has: { kind: 'ok' | 'warn' | 'error', text }
function guideSourceStatus(kind) {
  const source = GUIDE_SOURCES[kind], state = source.state() || {};
  const check = source.check(state);
  if (check?.kind === 'error' || (check?.kind === 'warn' && !source.usable(state))) return { kind: 'error', text: `${check.title}. ${check.detail}` };
  if (guideMatchesSaved() && state.wanted && state.made >= state.wanted) return { kind: 'ok', text: '✓ Already made' };
  if (source.usable(state)) {
    const when = guideThen === 'build' && !current?.binaryReady ? 'once your game is set up' : 'when you finish';
    return { kind: 'ok', text: `✓ ${fileName(source.file(state))}: their models are made from it ${when}.` };
  }
  return { kind: 'warn', text: 'Not chosen: they\'re Substitute dolls until you choose it.' };
}
function renderGuideSources() {
  const wanted = guideSources();
  // the ranges shown: Generation 4's and 5 to 7's with them on
  $('guide-range-gen4').hidden = !guideOn('generation4Pokemon');
  $('guide-range-later').hidden = !guideLaterOn();
  const later = [guideOn('generation6Pokemon') && [5, 6], guideOn('generation7Pokemon') && [7]].filter(Boolean).flat();
  if (later.length) {
    $('guide-later-title').textContent = `Generation ${later.length > 1 ? `${later.slice(0, -1).join(', ')} and ${later.at(-1)}` : later[0]} Pokémon`;
    $('guide-later-range').textContent = `${later[0] === 5 ? 'Victini' : 'Rowlet'} to ${later.at(-1) === 7 ? 'Zeraora' : 'Volcanion'}`;
  }
  for (const [kind, source] of Object.entries(GUIDE_SOURCES)) {
    $(`guide-source-${kind}`).hidden = !wanted.includes(kind);
    if (!wanted.includes(kind)) continue;
    const list = items => items.length > 1 ? `${items.slice(0, -1).join(', ')} and ${items.at(-1)}` : items[0];
    const ranges = guideRangesOf(kind), own = ranges.some(range => range.count === 386);
    const added = ranges.filter(range => range.count !== 386).map(range => `${range.count} ${range.who}`);
    const who = [own && 'the game\'s own 386 Pokémon', added.length && `your ${list(added)} Pokémon`].filter(Boolean);
    $(`guide-source-${kind}-for`).textContent = `For ${who.join(', and ')}. ${source.what}`;
    const status = guideSourceStatus(kind);
    $(`guide-source-${kind}-status`).textContent = status.text;
    for (const each of ['ok', 'warn', 'error']) $(`guide-source-${kind}-status`).classList.toggle(each, status.kind === each);
    $(`guide-source-${kind}`).classList.toggle('chosen', status.kind === 'ok');
    $(`guide-choose-${kind}`).textContent = source.file(source.state() || {}) ? 'Choose another' : source.choose;
  }
}

function openSetupGuide(then = null) {
  // already open: a second Begin setup or Open guide (a controller, a key) mustn't start it again over itself
  if (!current || $('setup-guide').open) return;
  guideThen = then;
  guidePage = 0;
  for (const key of Object.keys(GUIDE_SWITCHES)) $(`guide-${key}`).checked = $(key).checked;
  const rules = String(Number($('battleRules').value) || 3);
  for (const each of GUIDE_RULES) $(`guide-rules-${each}`).checked = each === rules;
  // as the chosen game words them (renderPokemonText, renderGenerationsText)
  $('guide-rules-gen3').textContent = chosenGame(current).shortName;
  $('guide-randomizerStarters-name').textContent = $('randomizer-starters-title').textContent;
  $('guide-starters-note').textContent = $('randomizer-starters-note').textContent;
  $('guide-chooseStarters-name').textContent = $('choose-starters-title').textContent;
  $('guide-generations-note').hidden = $('generations-disc-note').hidden;
  $('guide-generations-note').textContent = $('generations-disc-note').textContent;
  // Pokémon models as Settings has them, Generation 4's auto as what it is now
  const settings = current.config.settings || {};
  const gen4 = settings.gen4Models === 'auto' ? (current.pbr?.disc ? 'pbr' : current.usum?.rom ? '3ds' : 'pbr') : settings.gen4Models || 'pbr';
  guideGen4Auto = settings.gen4Models === 'auto' ? gen4 : null;
  const chosen = { own: settings.ownModels || 'original', gen4, later: settings.laterModels || '3ds' };
  for (const [name, values] of Object.entries(GUIDE_RANGES)) for (const value of values) $(`guide-${name}-${value}`).checked = value === chosen[name];
  $('guide-own-game').textContent = chosenGame(current).shortName;
  // (the game's own Pokémon keep their own models in a game that can't show others)
  for (const value of ['pbr', '3ds']) $(`guide-own-${value}`).disabled = !current.pbr?.ownModels;
  renderGuide();
  renderGuideBuild(current.active);
  closeModal();
  $('setup-guide').showModal();
}

function renderGuide() {
  const pages = shownGuidePages();
  guidePage = Math.max(0, Math.min(guidePage, pages.length - 1));
  const shown = pages[guidePage];
  for (const each of GUIDE_PAGES) $(`guide-page-${each.id}`).hidden = each !== shown;
  $('guide-title').textContent = shown.title;
  $('guide-lead').textContent = typeof shown.lead === 'function' ? shown.lead() : shown.lead;
  $('guide-eyebrow').textContent = `CHOOSE HOW YOU PLAY · ${guidePage + 1} OF ${pages.length}`;
  $('guide-dots').replaceChildren(...pages.map((_, index) => {
    const dot = document.createElement('i');
    dot.classList.toggle('current', index === guidePage);
    dot.classList.toggle('complete', index < guidePage);
    return dot;
  }));
  const last = guidePage === pages.length - 1;
  $('guide-back').hidden = guidePage === 0;
  $('guide-skip').hidden = last;
  $('guide-next').textContent = !last ? 'Next' : guideThen === 'play' ? '▶  Play' : 'Done';
  // the randomizer's parts only count with it on
  const randomize = $('guide-randomizer').checked;
  $('guide-randomizer-options').classList.toggle('off', !randomize);
  for (const key of Object.keys(GUIDE_RANDOMIZER)) if (key !== 'randomizer') $(`guide-${key}`).disabled = !randomize;
  // a generation's own moves and abilities play only under rules as new as it
  const rules = Number(guideRules());
  const unplayed = [guideOn('generation7Pokemon') && rules < 7 && 'Generation 7 Pokémon use their own moves and abilities only under Sun and Moon rules',
    guideOn('generation6Pokemon') && rules < 6 && 'Generation 5 and 6 Pokémon use theirs only under X and Y or Sun and Moon rules'].filter(Boolean);
  $('guide-rules-note').hidden = !unplayed.length;
  $('guide-rules-note').textContent = `${unplayed.join('; ')}.`;
  renderGuideStory(guideGenerations(), randomize);
  $('guide-doll-note').hidden = !guideGenerations() || !gameHas(current, 'pbrAssets');
  // (Choose starters waits while the randomizer chooses them: renderStartersLock)
  const startersLocked = guideOn('randomizer') && guideOn('randomizerStarters');
  $('guide-chooseStarters').disabled = startersLocked;
  $('guide-chooseStarters-card').classList.toggle('locked', startersLocked);
  $('guide-chooseStarters-locked').hidden = !startersLocked;
  if (startersLocked) $('guide-chooseStarters-locked').textContent = startersLockedText();
  renderGuideSources();
  if (last) renderGuideSummary();
}

// What the randomizer means for the later generations chosen: without it the story keeps its own Pokémon, so they're
// mostly in the Pokédex and online.
function renderGuideStory(added, randomize) {
  const shown = Boolean(added) && gameHas(current, 'randomizer');
  for (const id of ['guide-story-note', 'guide-randomizer-gens']) {
    $(id).hidden = !shown;
    $(id).classList.toggle('warn', !randomize);
  }
  if (!shown) return;
  const missing = `Without the randomizer, the story's Pokémon stay the original game's, so you'll mostly see your ${added} Pokémon in the Pokédex and online battles.`;
  $('guide-story-note').textContent = randomize
    ? `The story's own Pokémon are all from the original game, so the randomizer is what puts ${added} Pokémon in it. It's turned on for you.`
    : missing;
  $('guide-randomizer-gens').textContent = randomize
    ? `On for your ${added} Pokémon: the randomizer is how you'll meet and catch them in the story.`
    : missing;
}

// The last page: what's on, by the cards' own names, and the battle rules when they aren't the game's own.
function renderGuideSummary() {
  const name = key => $(`guide-${key}-name`).textContent;
  const items = [];
  const generations = guideGenerations();
  if (generations) items.push(`${generations} Pokémon`);
  const rules = guideRules();
  if (rules !== '3' && gameHas(current, 'generations')) items.push(`${{ 4: 'Diamond and Pearl', 6: 'X and Y', 7: 'Sun and Moon' }[rules]} battle rules`);
  if (guideOn('randomizer')) {
    const parts = Object.keys(GUIDE_RANDOMIZER).filter(key => key !== 'randomizer' && guideOn(key)).map(name);
    items.push(parts.length ? `Randomizer: ${parts.join(', ')}` : 'Randomizer');
  }
  items.push(...Object.keys(GUIDE_EXTRAS).filter(key => guideOn(key) && !(key === 'chooseStarters' && $('guide-chooseStarters').disabled)).map(name));
  $('guide-summary').replaceChildren(...(items.length ? items : ['Nothing extra: the game plays as the original did']).map(text => {
    const item = document.createElement('li');
    item.textContent = text;
    return item;
  }));
  // the models: each source's ranges, made from the disc or ROM chosen, or Substitute dolls until it is; and the ranges
  // chosen to be dolls
  const sources = guideSources(), whoOf = kind => {
    const names = guideRangesOf(kind).map(range => range.who);
    const text = names.length > 1 ? `${names.slice(0, -1).join(', ')} and ${names.at(-1)}` : names[0];
    return `${text[0].toUpperCase()}${text.slice(1)} Pokémon`;
  };
  const lines = sources.map(kind => guideSourceStatus(kind).kind === 'ok' ? `${whoOf(kind)} get their models from ${GUIDE_SOURCES[kind].name}.`
    : `${whoOf(kind)} are Substitute dolls until you choose ${GUIDE_SOURCES[kind].name}, under Settings → Later generations → Pokémon models.`);
  const dolls = [guideOn('generation4Pokemon') && guideRange('gen4') === 'substitute' && 'Generation 4', guideLaterOn() && guideRange('later') === 'substitute' && guideGenerations(['generation6Pokemon', 'generation7Pokemon'])].filter(Boolean);
  if (dolls.length) lines.push(`${dolls.join(' and ')} Pokémon are Substitute dolls.`);
  $('guide-summary-models').hidden = !lines.length || !gameHas(current, 'pbrAssets');
  $('guide-summary-models').textContent = lines.join(' ');
  $('guide-summary-models').classList.toggle('warn', sources.some(kind => guideSourceStatus(kind).kind !== 'ok'));
}

// The guide's choices save as one change, even with the game building (save-guide-settings).
async function applyGuide() {
  const before = current?.config.settings || {};
  const value = Object.fromEntries(Object.keys(GUIDE_SWITCHES).map(key => [key, $(`guide-${key}`).checked]));
  value.battleRules = Number(guideRules());
  if (gameHas(current, 'pbrAssets')) Object.assign(value, guideModelValues());
  // a generation added here is one the randomizer chooses from
  if (value.randomizer) for (const [key, gens] of Object.entries(GUIDE_RANDOMIZER_GENS))
    if (value[key] && !before[key]) for (const gen of gens) value[gen] = true;
  try { refresh(await window.colo.saveGuideSettings(value)); }
  catch (error) { showError(error); return; }
  // the disc or ROM chosen on the models page makes its models after the game is set up (setupGame makes them itself
  // when the guide is done first)
  for (const kind of guideSources()) pendingModelOffers[kind] = true;
}

async function finishGuide({ apply, then }) {
  $('setup-guide').close();
  if (apply) await applyGuide();
  window.colo.setupGuideSeen().catch(() => {});
  if (current) current.setupGuideDue = false;
  // (Play makes the models first itself, as it updates; without updates they're made now, and Play waits)
  if (then === 'play' && !(current?.config.settings.autoUpdate === false && pendingModels().length)) {
    pendingModelOffers.pbr = pendingModelOffers.usum = false;
    if (!askBeforePlay() && !offerSteam()) runWizardAction('launchGame');
  } else offerPendingModels();
}

// Asked when nothing else is: not during setup or a game, and not over another dialog.
// Only those with their disc or ROM chosen: the guide's models page was the offer, so a source left unchosen isn't
// asked for again (its Settings row and the stand-ins' banner still are).
const pendingModels = () => Object.keys(pendingModelOffers).filter(kind => pendingModelOffers[kind] && GUIDE_SOURCES[kind].usable(GUIDE_SOURCES[kind].state()));
function offerPendingModels() {
  if (!current?.binaryReady || current.active || setupPending || wizardStep !== 0) return;
  if ([...document.querySelectorAll('.launcher-modal')].some(dialog => dialog.open)) return;
  // one at a time: the next once this one's made (refresh asks again when the task ends)
  const pending = pendingModels();
  for (const kind of Object.keys(pendingModelOffers)) pendingModelOffers[kind] = pending.slice(1).includes(kind);
  // (made at once, as the disc or ROM is chosen)
  if (pending[0] === 'pbr') offerPbrModels();
  else if (pending[0] === 'usum') offerUsumModels();
}
// The game setting up behind the guide: how far it has got, in the guide's footer (renderActivity), and that it's done.
function renderGuideBuild(active) {
  const building = guideThen === 'build' && Boolean(active) && !isGameLabel(active.label);
  const done = guideThen === 'build' && !active && Boolean(current?.binaryReady);
  $('guide-build').hidden = !building && !done;
  $('guide-build').classList.toggle('done', done);
  if (done) { $('guide-build-text').textContent = 'Your game is ready'; $('guide-build-fill').style.width = '100%'; return; }
  if (!building) return;
  const known = Number.isFinite(active.percent);
  $('guide-build-text').textContent = `${taskName(active.label)} in the background${known ? ` · ${active.percent}%` : '…'}`;
  $('guide-build-fill').style.width = known ? `${active.percent}%` : '';
  $('guide-build').classList.toggle('indeterminate', !known);
}

// the guide's disc and ROM, chosen even while the game builds (they're only read when their models are made)
for (const [kind, source] of Object.entries(GUIDE_SOURCES)) $(`guide-choose-${kind}`).addEventListener('click', async () => {
  $(`guide-choose-${kind}`).disabled = true;
  try { await action(source.method); }
  finally { $(`guide-choose-${kind}`).disabled = false; renderGuide(); }
});

$('setup-guide').addEventListener('change', renderGuide);
$('guide-next').addEventListener('click', () => {
  if (guidePage < shownGuidePages().length - 1) { guidePage += 1; renderGuide(); $('guide-next').focus(); }
  else finishGuide({ apply: true, then: guideThen });
});
$('guide-back').addEventListener('click', () => { guidePage -= 1; renderGuide(); });
// Skip keeps the settings as they are and carries on with setup or Play; it isn't offered again.
$('guide-skip').addEventListener('click', () => finishGuide({ apply: false, then: guideThen }));
$('guide-all-settings').addEventListener('click', async () => {
  await finishGuide({ apply: true, then: null });
  showPage('settings');
  showSettingsTab('gameplay');
});
// Closed with × or Esc: nothing changes and nothing starts (only Next, Skip and View more features carry on), and
// Begin setup shows the guide again.
$('open-setup-guide').addEventListener('click', () => openSetupGuide());

$('play').addEventListener('click', () => {
  if (wizardStep === 0) {
    if (current.setupGuideDue) openSetupGuide('play');
    else if (!askBeforePlay() && !offerSteam()) runWizardAction('launchGame');
  }
  else if (wizardStep === 1) {
    if (current.platform.id === 'macos' && !current.tools.appleReady) { showMacHelp(); return; }
    if (current.repoReady && current.tools.ready) { wizardStep = 2; refresh(current); }
    else runWizardAction('installPort');
  } else if (wizardStep === 2) {
    if (current.romReady) { wizardStep = 3; refresh(current); }
    else runWizardAction('chooseRom');
  } else {
    runWizardAction('setupGame');
    // the game builds behind the guide (not when the build is refused at once, as in a folder it can't build in)
    if (current.setupGuideDue && !current.pathProblem) openSetupGuide('build');
  }
});
for (const button of document.querySelectorAll('[data-setup-back]')) button.addEventListener('click', () => {
  if (wizardStep > 1) { wizardStep -= 1; refresh(current); }
});
// The Saves tab's list of saves (save slots): who and what each is, which one the game plays next, and a new one.
let saveSlotsKey = '';
function renderSaveSlots(slots, busy) {
  const key = JSON.stringify([slots, busy]);
  if (key === saveSlotsKey) return;
  saveSlotsKey = key;
  const rows = slots.map(slot => {
    const row = document.createElement('div');
    row.className = `save-slot${slot.active ? ' active' : ''}`;
    row.setAttribute('role', 'listitem');
    const number = document.createElement('span');
    number.className = 'save-slot-number';
    number.textContent = String(slot.slot);
    const text = document.createElement('div');
    text.className = 'save-slot-text';
    const name = document.createElement('strong');
    name.textContent = slot.hasSave ? slot.trainer || `Save ${slot.slot}` : 'New save';
    if (slot.active) {
      const badge = document.createElement('span');
      badge.className = 'badge';
      badge.textContent = slot.hasSave ? 'Plays next' : 'Next New Game';
      name.append(badge);
    }
    const detail = document.createElement('small');
    const party = (slot.party || []).map(pokemon => `${pokemon.name} Lv. ${pokemon.level}`).join(' · ');
    detail.textContent = slot.hasSave
      ? [`Save ${slot.slot}`, slot.savedAt ? `saved ${new Date(slot.savedAt).toLocaleString()}` : '', slot.randomized ? 'Randomizer' : '', party].filter(Boolean).join(' · ')
      : `Save ${slot.slot} · empty: the next New Game saves here`;
    detail.title = detail.textContent;
    text.append(name, detail);
    const actions = document.createElement('div');
    actions.className = 'save-slot-actions';
    if (!slot.active && slot.hasSave) {
      const use = document.createElement('button');
      use.className = 'subtle';
      use.textContent = 'Play this save';
      use.disabled = busy;
      use.addEventListener('click', () => saveSlotAction('use', slot.slot));
      actions.append(use);
    }
    if (slot.hasSave) {
      const remove = document.createElement('button');
      remove.className = 'subtle danger';
      remove.textContent = 'Delete';
      remove.disabled = busy;
      remove.addEventListener('click', () => saveSlotAction('delete', slot.slot));
      actions.append(remove);
    }
    row.append(number, text, actions);
    return row;
  });
  $('save-slot-list').replaceChildren(...rows);
  $('new-save-slot').disabled = busy || slots.some(slot => slot.active && !slot.hasSave);
}
async function saveSlotAction(action, slot) {
  setMessage('');
  $('save-slot-note').textContent = '';
  try {
    const result = await window.colo.saveSlot(action, slot);
    if (action === 'new' && result?.slot) $('save-slot-note').textContent = `The next New Game starts save ${result.slot}.`;
    await sync();
  } catch (error) { showError(error); await sync(); }
}
$('new-save-slot').addEventListener('click', () => saveSlotAction('new'));
$('restore-saves').addEventListener('click', async () => {
  setMessage('');
  try { await window.colo.restoreSaves($('backup-list').value); await sync(); }
  catch (error) { showError(error); await sync(); }
});
async function importDolphinSave(files) {
  if (current?.active) return;
  const resultText = $('dolphin-import-result');
  resultText.textContent = '';
  try {
    const result = await window.colo.importDolphinSave(files);
    if (result.cancelled) resultText.textContent = 'Import cancelled.';
    else {
      const skipped = result.skipped.length ? ` Skipped ${result.skipped.map(save => `${save.file} (${save.reason})`).join(', ')}.` : '';
      resultText.textContent = `Imported ${result.trainer ? `${result.trainer}'s save` : 'the save'} from ${result.file}. Start the game to play it.${skipped}`;
    }
  } catch (error) { resultText.textContent = errorText(error); }
  await sync();
}
$('import-dolphin-save').addEventListener('click', () => importDolphinSave());
$('export-gci-save').addEventListener('click', async () => {
  const resultText = $('gci-export-result');
  resultText.textContent = '';
  try {
    const result = await window.colo.exportGciSave();
    if (result.cancelled) resultText.textContent = 'Export cancelled.';
    else {
      const warning = result.damaged ? ' Its newest progress could not be read, so the game will load the copy before it.' : '';
      const randomized = result.randomized ? ' This is a randomizer run: your team comes with it, but Dolphin plays the rest as the normal game.' : '';
      const n = result.extraBoxPokemon;
      const retail = result.retailBoxes || 3;
      const boxes = n ? ` Dolphin's game has ${retail} PC boxes, so ${n === 1 ? 'the Pokémon' : `the ${n} Pokémon`} in boxes ${retail + 1} to 32 ${n === 1 ? 'is' : 'are'} not in this file.` : '';
      resultText.textContent = `Exported ${result.trainer ? `${result.trainer}'s save` : 'the save'} to ${result.file}.${warning}${randomized}${boxes}`;
    }
  } catch (error) { resultText.textContent = errorText(error); }
  await sync();
});
const dolphinDrop = $('dolphin-save-drop');
for (const type of ['dragenter', 'dragover']) dolphinDrop.addEventListener(type, event => {
  event.preventDefault();
  if (!current?.active) dolphinDrop.classList.add('drag-over');
});
for (const type of ['dragleave', 'drop']) dolphinDrop.addEventListener(type, event => {
  event.preventDefault();
  dolphinDrop.classList.remove('drag-over');
});
dolphinDrop.addEventListener('drop', event => {
  if (current?.active || !event.dataTransfer.files.length) return;
  importDolphinSave([...event.dataTransfer.files]);
});
// Prevent dropped files from navigating away from the launcher.
for (const type of ['dragover', 'drop']) window.addEventListener(type, event => event.preventDefault());
$('open-custom-textures').addEventListener('click', () => window.colo.openCustomTextures().catch(showError));
$('choose-pbr-disc').addEventListener('click', choosePbrDisc);
$('make-pbr-models').addEventListener('click', () => action('makePbrModels'));
$('pbr-check-close').addEventListener('click', () => { pbrCheckDismissed = $('pbr-check').dataset.key; $('pbr-check').hidden = true; });
$('pbr-banner-make').addEventListener('click', () => {
  if (pbrDiscUsable(current?.pbr)) action('makePbrModels');
  else { showPage('settings'); showSettingsTab('generations', 'pbr-row'); }
});
$('choose-usum-rom').addEventListener('click', chooseUsumRom);
$('make-usum-models').addEventListener('click', () => action('makeUsumModels'));
$('usum-check-close').addEventListener('click', () => { usumCheckDismissed = $('usum-check').dataset.key; $('usum-check').hidden = true; });
$('usum-banner-make').addEventListener('click', () => {
  if (usumRomUsable(current?.usum)) action('makeUsumModels');
  else { showPage('settings'); showSettingsTab('generations', 'usum-row'); }
});
$('open-languages').addEventListener('click', () => window.colo.openLanguages().catch(showError));
const MODEL_SELECTS = ['ownModels', 'gen4Models', 'laterModels'];
for (const key of [...SELECTS, ...SWITCHES]) if (key !== 'generation4Pokemon' && key !== 'generation6Pokemon' && key !== 'generation7Pokemon' && key !== 'textures' && !MODEL_SELECTS.includes(key)) $(key).addEventListener('change', saveSettings);
// HD textures turned on with the game's pack already there: the Pokémon models' packs download now, unless something
// else is running (then they download when you play)
$('textures').addEventListener('change', async () => {
  await saveSettings();
  const missing = [current?.pbr, current?.usum].some(source => source?.textures?.wanted && !source.textures.installed);
  if (current?.config.settings.textures && current.texturesInstalled && missing && !current.active) action('installModelTextures');
});
$('generation4Pokemon').addEventListener('change', async () => {
  await saveSettings();
  if (current?.config.settings.generation4Pokemon) offerPbrModels();
});
$('generation6Pokemon').addEventListener('change', async () => {
  await saveSettings();
  if (current?.config.settings.generation6Pokemon) offerUsumModels();
});
$('generation7Pokemon').addEventListener('change', async () => {
  await saveSettings();
  if (current?.config.settings.generation7Pokemon) offerUsumModels();
});
// Pokémon models: a range's source chosen asks for its file when it isn't chosen yet, or makes what's missing from it.
// Giving the game's own Pokémon other models asks first, saying how many more that is to make; going back doesn't.
const offerSource = source => source === 'pbr' ? offerPbrModels() : source === '3ds' ? offerUsumModels() : null;
$('ownModels').addEventListener('change', async () => {
  const chosen = $('ownModels').value, before = current?.config.settings.ownModels || 'original';
  if (chosen === 'original') { await saveSettings(); return; }
  $('ownModels').value = before;
  const pbr = chosen === 'pbr', state = (pbr ? current?.pbr : current?.usum) || {};
  const without = before === chosen ? 0 : pbr ? (state.generationCount ?? state.wanted ?? 0) : (state.wanted || 0);
  const times = ownModelsTimes(without);
  $('pbr-replace-all-from').textContent = pbr ? 'From your own copy of Pokémon Battle Revolution.' : 'From your own decrypted Pokémon Ultra Sun, Ultra Moon, Sun or Moon ROM.';
  $('pbr-replace-all-title').textContent = `Make models for ${without + 386} Pokémon?`;
  $('pbr-replace-all-times').textContent = times ? `About ${times} times as long` : 'A longer wait, once';
  $('pbr-replace-all-lead').textContent = `The game's own Pokémon, Bulbasaur to Deoxys, get their ${pbr ? 'Battle Revolution' : '3DS'} models, in the game and the Pokédex. That's 386 Pokémon to make from your ${pbr ? 'disc' : 'ROM'}${without ? `, on top of the ${without} it makes now` : ''}, and about ${pbr ? '500' : '700'} MB more space.`;
  $('pbr-replace-all-confirm').textContent = (pbr ? pbrDiscUsable(state) : usumRomUsable(state)) ? 'Choose and make them' : 'Choose';
  $('pbr-replace-all-confirm').dataset.source = chosen;
  closeModal();
  $('pbr-replace-all-warn').showModal();
});
$('pbr-replace-all-confirm').addEventListener('click', async () => {
  $('pbr-replace-all-warn').close();
  $('ownModels').value = $('pbr-replace-all-confirm').dataset.source;
  await saveSettings();
  offerSource(current?.config.settings.ownModels);
});
for (const [key, source] of [['gen4Models', () => ({ auto: current?.pbr?.disc ? 'pbr' : current?.usum?.rom ? '3ds' : 'pbr' })[$('gen4Models').value] || $('gen4Models').value], ['laterModels', () => $('laterModels').value]])
  $(key).addEventListener('change', async () => {
    await saveSettings();
    offerSource(source());
  });
// The offer stays open until a disc passes the check, showing why a file was turned away, so the player can choose
// another without finding the setting
$('pbr-offer-confirm').addEventListener('click', async () => {
  if (pbrDiscUsable(current?.pbr)) { $('pbr-offer').close(); action('makePbrModels'); return; }
  $('pbr-offer-confirm').disabled = true;
  try {
    const choice = await choosePbrDisc();
    if (choice?.ok) { $('pbr-offer').close(); return; }
    if (!choice) return;
    renderPbrCheck('pbr-offer-check', current?.pbr, { dismissible: false });
    $('pbr-offer-confirm').textContent = 'Choose another file';
    if (!$('pbr-offer').open) $('pbr-offer').showModal();
  } finally { $('pbr-offer-confirm').disabled = false; }
});
$('usum-offer-confirm').addEventListener('click', async () => {
  if (usumRomUsable(current?.usum)) { $('usum-offer').close(); action('makeUsumModels'); return; }
  $('usum-offer-confirm').disabled = true;
  try {
    const choice = await chooseUsumRom();
    if (choice?.ok) { $('usum-offer').close(); return; }
    if (!choice) return;
    renderUsumCheck('usum-offer-check', current?.usum, { dismissible: false });
    $('usum-offer-confirm').textContent = 'Choose another file';
    if (!$('usum-offer').open) $('usum-offer').showModal();
  } finally { $('usum-offer-confirm').disabled = false; }
});
$('randomizer-reroll').addEventListener('click', async () => {
  try {
    $('randomizerSeed').value = await window.colo.randomizerNewSeed();
    await saveSettings();
  } catch (error) { showError(error); }
});
let spoilerCache = null;
function renderSpoilerModal() {
  if (!spoilerCache) return;
  const q = $('spoiler-search').value.trim().toLowerCase(), hideSnagged = $('spoiler-hide-snagged').checked;
  const sections = [];
  for (const sec of spoilerCache.sections || []) {
    const total = sec.items.length, snaggedCount = sec.items.filter(item => item.snagged).length;
    const shown = sec.items.filter(item => {
      if (hideSnagged && item.snagged) return false;
      if (!q) return true;
      return `${item.wasName} ${item.nowName}`.toLowerCase().includes(q);
    });
    if (!shown.length) continue;
    const wrap = document.createElement('section');
    wrap.className = 'spoiler-section';
    const head = document.createElement('h2');
    head.textContent = sec.title;
    if (sec.id === 'shadows' || sec.id === 'extra') {
      const meta = document.createElement('small');
      meta.textContent = `${snaggedCount} / ${total} snagged`;
      head.append(' ', meta);
    }
    const list = document.createElement('ul');
    list.className = 'spoiler-list';
    for (const item of shown) {
      const li = document.createElement('li');
      li.className = `spoiler-row${item.snagged ? ' snagged' : ''}`;
      const text = document.createElement('span');
      text.className = 'spoiler-row-text';
      if (item.same) {
        const now = document.createElement('strong');
        now.textContent = item.nowName;
        text.append(now);
      } else {
        const was = document.createElement('span');
        was.className = 'spoiler-was';
        was.textContent = item.wasName;
        const arrow = document.createElement('span');
        arrow.className = 'spoiler-arrow';
        arrow.textContent = '→';
        const now = document.createElement('strong');
        now.textContent = item.nowName;
        text.append(was, arrow, now);
      }
      li.append(text);
      if (item.snagged) {
        const badge = document.createElement('span');
        badge.className = 'badge spoiler-snagged';
        badge.textContent = 'Snagged';
        li.append(badge);
      }
      list.append(li);
    }
    wrap.append(head, list);
    sections.push(wrap);
  }
  if (!sections.length) {
    const empty = document.createElement('p');
    empty.className = 'helper';
    empty.textContent = 'No Pokémon match.';
    sections.push(empty);
  }
  $('spoiler-sections').replaceChildren(...sections);
}
$('spoiler-search').addEventListener('input', renderSpoilerModal);
$('spoiler-hide-snagged').addEventListener('change', renderSpoilerModal);
$('spoiler-open-txt').addEventListener('click', () => window.colo.randomizerSpoilers().catch(showError));
$('randomizer-spoilers').addEventListener('click', async () => {
  try {
    spoilerCache = await window.colo.randomizerSpoilersData();
    $('spoiler-dialog-title').textContent = spoilerCache.title || 'Spoiler list';
    $('spoiler-dialog-seed').textContent = spoilerCache.seed ? `SEED ${spoilerCache.seed}` : 'RANDOMIZER SPOILERS';
    $('spoiler-search').value = '';
    $('spoiler-hide-snagged').checked = false;
    renderSpoilerModal();
    $('spoiler-dialog').showModal();
  } catch (error) { showError(error); }
});
$('randomizer-apply').addEventListener('click', () => {
  const apply = current?.randomizerApply;
  if (!apply || current?.active) return;
  const xd = chosenGame(current).id === 'xd', listName = xd ? 'Shadow Monitor' : 'Snag List';
  $('randomizer-apply-title').textContent = apply.revert ? 'Remove randomizer from your save?' : 'Apply randomizer settings to your save?';
  $('randomizer-apply-before').textContent = apply.from;
  $('randomizer-apply-after').textContent = apply.to;
  $('randomizer-apply-lead').textContent = apply.revert
    ? `Pokémon you already have stay as they are, and Shadow Pokémon you already snagged keep their names in the ${listName}. Future battles, unmet Shadow Pokémon and unclaimed gifts will play as the normal game.`
    : `Pokémon you already have stay as they are, and Shadow Pokémon you already snagged keep their names in the ${listName}. Future battles, unmet Shadow Pokémon and unclaimed gifts will use these settings.`;
  $('randomizer-apply-go').textContent = apply.revert ? 'Remove from save' : 'Apply to save';
  closeModal();
  $('randomizer-apply-confirm').showModal();
});
$('randomizer-apply-go').addEventListener('click', async () => {
  const button = $('randomizer-apply-go');
  button.disabled = true;
  try {
    const updated = await window.colo.randomizerApplyToSave();
    $('randomizer-apply-confirm').close();
    refresh(updated);
    setMessage(updated.randomizerApplied?.revert
      ? 'Removed randomizer settings from your save. A backup was saved first.'
      : 'Applied randomizer settings to your save. A backup was saved first.');
  } catch (error) { showError(error); }
  finally { button.disabled = false; }
});
for (const key of ['sharpen', 'brightness', 'battleSpeed', 'expAllShare']) $(key).addEventListener('input', renderRanges);
for (const key of ['buttonPrompts', 'promptPad']) $(key).addEventListener('input', () => { renderPrompts(); renderDependents(); });
for (const key of ['skipBattleAnimations', 'expAll', 'fullscreen', 'fullscreenMode', 'widescreen', 'presentFilter', 'textures', 'textureLoading', 'coop', 'difficultyLevels'])
  $(key).addEventListener('input', () => renderDependents());
window.colo.onLog(appendLog);
window.colo.onLogReset(resetLog);
window.colo.onActivity(value => {
  const changed = Boolean(value) !== Boolean(current?.active);
  // Update & play builds and then starts the game in one task: reread the versions once the new game boots.
  const gameStarted = isGameLabel(value?.label) && current?.active?.label !== value.label;
  if (current) current.active = value;
  renderActivity(value);
  // an update waiting for a task to end, or showing a build's progress
  if (current && updateFlow) { advanceUpdate(); renderUpdateUi(); }
  // Lock the settings now: the next state (sync) can take a while to arrive.
  if (changed && current) refresh(current);
  if (changed || gameStarted) sync().catch(showError);
});
let checkingUpdates = false;
// Check the launcher's update channel now, then reread the game's versions and the channel list.
async function checkForUpdates() {
  if (checkingUpdates) return;
  checkingUpdates = true;
  $('check-updates').disabled = true;
  $('check-updates').classList.add('checking');
  try {
    await window.colo.checkAppUpdate();
    await Promise.all([sync(), loadUpdateChannels()]);
  } catch (error) { showError(error); }
  finally {
    checkingUpdates = false;
    $('check-updates').classList.remove('checking');
    $('check-updates').disabled = false;
  }
}

// --- Updates (src/update-status.js says what each part shows): Update ready in the top bar, a card under it when an
// update arrives, and one window that offers the update and shows it going. The launcher picks the order: a new
// launcher first (download, restart), then the game. The restart can't keep this page, so the update to finish is
// kept in localStorage and carried on when the new launcher opens. Later, the card's ×, or playing without updating
// leaves the card and the question before Play alone until the launcher opens again.
const UPDATE_CONTINUE = 'colo.updateContinue';
const updateStore = {
  get() { try { return JSON.parse(window.localStorage?.getItem(UPDATE_CONTINUE) || 'null'); } catch (_) { return null; } },
  set(value) { try { window.localStorage?.setItem(UPDATE_CONTINUE, JSON.stringify(value)); } catch (_) { /* no carrying on */ } },
  clear() { try { window.localStorage?.removeItem(UPDATE_CONTINUE); } catch (_) { /* nothing kept */ } }
};
// The window's "Also update" box: the other game updated after this one. Remembered for the next update.
const UPDATE_BOTH = 'colo.updateBoth';
const updateBoth = {
  get() { try { return window.localStorage?.getItem(UPDATE_BOTH) === '1'; } catch (_) { return false; } },
  set(on) { try { if (on) window.localStorage?.setItem(UPDATE_BOTH, '1'); else window.localStorage?.removeItem(UPDATE_BOTH); } catch (_) { /* asked again */ } }
};
let updateNotes = null, updateFlow = null, updateSnoozed = false, updateCardShown = false, updateResumeChecked = false;
let updateModal = { mode: null, context: null };
const U = () => window.coloUpdateStatus;
const updatePlan = () => current ? U().plan(current, updateNotes) : { launcher: null, game: null, laterGame: false };
function loadUpdateNotes() {
  window.colo.changelog?.().then(notes => { updateNotes = notes; renderUpdateUi(); }).catch(() => { /* the versions alone */ });
}

function renderAppUpdate(value) {
  $('app-update').textContent = value.message;
  $('install-app-update').hidden = value.state !== 'ready';
  $('check-updates').disabled = checkingUpdates || value.state === 'checking' || value.state === 'downloading';
  if (!current) return;
  const before = current.appUpdate?.version;
  current.appUpdate = value;
  // a launcher version the changelog didn't have yet: its notes say which game it brings
  if (value.version && value.version !== before && !U().releaseOf(updateNotes, value.version)) loadUpdateNotes();
  advanceUpdate();
  renderUpdateUi();
}

function renderUpdateUi() {
  if (!current || !U()) return;
  resumeUpdate();
  const plan = updatePlan();
  const item = U().chip(current, plan, updateFlow);
  $('update-chip').hidden = !item;
  if (item) {
    $('update-chip-label').textContent = item.label;
    $('update-chip').title = item.title;
    $('update-chip').classList.toggle('busy', item.busy);
  }
  if ($('update-modal').open) drawUpdateModal();
  // the card: once a launch, when an update is there, updates aren't automatic and nothing else is showing
  const quiet = !document.querySelectorAll('.launcher-modal[open]').length && !current.active && !setupPending && wizardStep === 0;
  if (!updateCardShown && !updateSnoozed && !updateFlow && U().hasUpdate(plan) && !current.config.settings.autoUpdate && current.config.completedSetup && quiet)
    showUpdateCard(plan);
  else if (updateCardOpen() && (updateFlow || !U().hasUpdate(plan))) $('update-card').hidePopover();
}

// A popover has no open property: it matches :popover-open.
function updateCardOpen() {
  const card = $('update-card');
  return typeof card.matches === 'function' ? card.matches(':popover-open') : Boolean(card.open);
}
// Under Update ready, its arrow at the button's middle, kept inside the window.
function placeUpdateCard() {
  const chip = $('update-chip').getBoundingClientRect(), width = 380;
  const middle = ((chip.left || 0) + (chip.right || 0)) / 2;
  const left = Math.max(12, Math.min(middle - width / 2, (window.innerWidth || 1280) - width - 12));
  $('update-card').style.left = `${left}px`;
  $('update-card').style.top = `${(chip.bottom || 0) + 10}px`;
  $('update-card').style.setProperty('--arrow', `${middle - left}px`);
}
window.addEventListener('resize', () => { if (updateCardOpen()) placeUpdateCard(); });
function showUpdateCard(plan) {
  updateCardShown = true;
  const card = U().card(plan, U().news(updateNotes, plan));
  $('update-card-title').textContent = card.title;
  $('update-card-detail').textContent = card.detail;
  $('update-card').showPopover();
  // the button has only just shown: placed again once the top bar has laid it out
  placeUpdateCard();
  requestAnimationFrame(placeUpdateCard);
}
const snoozeUpdates = () => { updateSnoozed = true; if (updateCardOpen()) $('update-card').hidePopover(); };
$('update-card-close').addEventListener('click', snoozeUpdates);
$('update-card-later').addEventListener('click', snoozeUpdates);
$('update-card-details').addEventListener('click', () => { $('update-card').hidePopover(); openUpdateModal(); });
$('update-card-now').addEventListener('click', () => { $('update-card').hidePopover(); startUpdate().catch(showError); });

// The window: an offer when nothing is under way (context: null, 'play', or the Online page's words), else the steps.
function openUpdateModal(context = null) {
  updateModal = { mode: null, context };
  if (updateCardOpen()) $('update-card').hidePopover();
  drawUpdateModal();
  if (!$('update-modal').open) $('update-modal').showModal();
}
function updateMode() {
  if (updateFlow?.phase === 'done' || updateFlow?.phase === 'error') return updateFlow.phase;
  return updateFlow ? 'progress' : 'offer';
}
function drawUpdateModal() {
  const mode = updateMode();
  const view = U().modal(mode, { data: current, notes: updateNotes, value: updatePlan(), flow: updateFlow, context: updateModal.context });
  updateModal.mode = mode;
  updateModal.view = view;
  $('update-modal-eyebrow').textContent = view.eyebrow;
  $('update-modal-title').textContent = view.title;
  $('update-modal-lead').textContent = view.lead;
  $('update-rows').replaceChildren(...view.rows.map(row => {
    const line = document.createElement('div');
    line.className = 'update-row';
    const icon = Object.assign(document.createElement('span'), { className: 'update-icon', textContent: row.kind === 'launcher' ? '⇩' : '◉' });
    const text = document.createElement('span');
    text.append(Object.assign(document.createElement('strong'), { textContent: row.title }), Object.assign(document.createElement('small'), { textContent: row.detail }));
    const version = Object.assign(document.createElement('span'), { className: 'update-version', textContent: `${row.from} → ` });
    version.append(Object.assign(document.createElement('b'), { textContent: row.to }));
    line.append(icon, text, version);
    return line;
  }));
  $('update-steps').hidden = !view.steps;
  $('update-steps').replaceChildren(...(view.steps || []).map((step, index) => {
    const item = document.createElement('li');
    item.className = `update-step ${step.state}`.trim();
    item.append(Object.assign(document.createElement('span'), { className: 'update-dot', textContent: step.state === 'done' ? '✓' : String(index + 1) }));
    const text = document.createElement('span');
    text.append(Object.assign(document.createElement('strong'), { textContent: step.title }), Object.assign(document.createElement('small'), { textContent: step.detail }));
    if (step.state === 'active') {
      const bar = Object.assign(document.createElement('div'), { className: `update-bar${step.percent === null ? ' indeterminate' : ''}` });
      const fill = document.createElement('span');
      if (step.percent !== null) fill.style.width = `${step.percent}%`;
      bar.append(fill);
      text.append(bar);
    }
    item.append(text);
    return item;
  }));
  $('update-news').hidden = !view.news.length;
  $('update-news-list').replaceChildren(...view.news.map(line => Object.assign(document.createElement('li'), { textContent: line })));
  $('update-note').hidden = !view.note;
  $('update-note').textContent = view.note || '';
  $('update-warn').hidden = !view.warn;
  $('update-warn').textContent = view.warn || '';
  $('update-auto-row').hidden = !view.auto;
  if (view.auto) {
    $('update-auto-label').textContent = view.auto.label;
    $('update-auto').checked = Boolean(current.config.settings.autoUpdate);
  }
  $('update-both-row').hidden = !view.both;
  if (view.both) {
    $('update-both-label').textContent = view.both.label;
    $('update-both').checked = updateBoth.get();
  }
  $('update-secondary').hidden = !view.secondary;
  $('update-secondary').textContent = view.secondary?.label || '';
  $('update-primary').textContent = view.primary.label;
  $('update-primary').className = view.primary.action === 'hide' ? 'solid' : 'update-primary';
}
// Closing an offer is Later; closing the steps only hides them, and the button in the top bar brings them back.
function closeUpdateModal(snooze) {
  if (snooze && updateModal.mode === 'offer') snoozeUpdates();
  if (updateFlow?.phase === 'done' || updateFlow?.phase === 'error') updateFlow = null;
  if ($('update-modal').open) $('update-modal').close();
  renderUpdateUi();
}
$('update-modal-close').addEventListener('click', () => closeUpdateModal(true));
$('update-modal').addEventListener('cancel', event => { event?.preventDefault?.(); closeUpdateModal(true); });
$('update-news-more').addEventListener('click', () => { closeUpdateModal(false); showPage('changelog'); });
// The window's checkbox is Settings' Update automatically.
async function keepUpdatingAutomatically() {
  if (!$('update-auto-row').hidden && $('update-auto').checked && !current.config.settings.autoUpdate) {
    $('autoUpdate').checked = true;
    await saveSettings();
  }
}
const UPDATE_BUTTONS = {
  later: () => closeUpdateModal(true),
  close: () => closeUpdateModal(false),
  hide: () => closeUpdateModal(false),
  log: () => { closeUpdateModal(false); showActivityLog(); },
  changelog: () => { closeUpdateModal(false); showPage('changelog'); },
  releases: async () => { await keepUpdatingAutomatically(); closeUpdateModal(false); await window.colo.openReleasesPage(); },
  update: async () => { await keepUpdatingAutomatically(); updateFlow = null; await startUpdate(); },
  'update-play': async () => { await keepUpdatingAutomatically(); closeUpdateModal(false); runWizardAction('updateAndPlay'); },
  play: async () => { await keepUpdatingAutomatically(); updateSnoozed = true; closeUpdateModal(false); runWizardAction('launchGame'); },
  'play-now': () => { closeUpdateModal(false); showPage('play'); if (!current.active) runWizardAction('launchGame'); }
};
for (const id of ['update-primary', 'update-secondary']) $(id).addEventListener('click', async () => {
  const view = updateModal.view, button = id === 'update-primary' ? view?.primary : view?.secondary;
  try { await UPDATE_BUTTONS[button?.action]?.(); } catch (error) { failUpdate(errorText(error)); }
});
$('update-chip').addEventListener('click', () => openUpdateModal());
$('update-both').addEventListener('change', () => updateBoth.set($('update-both').checked));

// The update itself. A portable launcher's new version comes from the releases page; any other downloads, restarts
// into the new launcher (which carries on, resumeUpdate), and the game is updated last.
async function startUpdate() {
  const plan = updatePlan();
  if (!U().hasUpdate(plan)) { closeUpdateModal(false); return; }
  if (plan.launcher?.kind === 'portable') { closeUpdateModal(false); await window.colo.openReleasesPage(); return; }
  const other = updateBoth.get() && current.otherGame ? { id: current.otherGame.id, name: current.otherGame.name } : null;
  updateFlow = { phase: plan.launcher ? 'launcher' : 'game', launcher: plan.launcher && { from: plan.launcher.from, to: plan.launcher.to },
    game: plan.game && { to: plan.game.to }, laterGame: plan.laterGame, resumed: false, waiting: false, started: false, other };
  updateModal.context = null;
  if (!$('update-modal').open) openUpdateModal();
  renderUpdateUi();
  if (!plan.launcher) { await updateGameNow(); return; }
  updateStore.set({ from: plan.launcher.from, to: plan.launcher.to, game: plan.game?.to || null, laterGame: plan.laterGame, ...(other ? { other } : {}) });
  if (current.appUpdate?.state === 'available') {
    const value = await window.colo.downloadAppUpdate();
    if (value?.state) { current.appUpdate = value; renderAppUpdate(value); }
  }
  updateFlow.started = true;
  advanceUpdate();
  renderUpdateUi();
}
function failUpdate(message) {
  updateStore.clear();
  updateFlow = { ...(updateFlow || {}), phase: 'error', error: message };
  if (!$('update-modal').open) openUpdateModal();
  renderUpdateUi();
}
// What the launcher's download and the tasks say moves the update on.
function advanceUpdate() {
  if (!updateFlow || !current) return;
  const state = current.appUpdate?.state;
  if (updateFlow.phase === 'launcher' && updateFlow.started) {
    if (state === 'ready') { updateFlow.phase = 'restart'; restartForUpdate(); }
    else if (state === 'available' || state === 'error') failUpdate(current.appUpdate.message || 'The launcher download stopped.');
  } else if (updateFlow.phase === 'restart' && updateFlow.waiting && !current.active && !setupPending) restartForUpdate();
  else if (updateFlow.phase === 'game' && updateFlow.waiting && !current.active && !setupPending) updateGameNow();
}
async function restartForUpdate() {
  if (current.active || setupPending) { updateFlow.waiting = true; renderUpdateUi(); return; }
  updateFlow.waiting = false;
  renderUpdateUi();
  try { await window.colo.installAppUpdate(); }
  catch (error) {
    // the game or a task started in the meantime: once it's done
    if (current.active) { updateFlow.waiting = true; renderUpdateUi(); }
    else failUpdate(errorText(error));
  }
}
async function updateGameNow() {
  if (current.active || setupPending) { updateFlow.waiting = true; renderUpdateUi(); return; }
  updateFlow.waiting = false;
  if (!current.game.needsUpdate) {
    updateFlow.gameSkipped = true;
    if (updateFlow.other && !await updateOtherGame()) return;
    updateFlow.phase = 'done';
    renderUpdateUi();
    return;
  }
  updateFlow.phase = 'game';
  renderUpdateUi();
  await updateOnly();
  if (!updateFlow) return;
  if (current.game.needsUpdate) { failUpdate($('message-text').textContent || 'The game update stopped. The activity log says why.'); return; }
  if (updateFlow.other && !await updateOtherGame()) return;
  // done: the window says so if it's open; hidden, the message under Play does
  if ($('update-modal').open) { updateFlow.phase = 'done'; setMessage(''); renderUpdateUi(); }
  else { updateFlow = null; renderUpdateUi(); }
}
// The other game, when the window's box asked for it: chosen on the Play page, updated if it needs it, and the game
// the player had chosen chosen again. False when it stopped (the window says why).
async function updateOtherGame() {
  const home = chosenGame(current).id, other = current.otherGame;
  if (!other || other.id !== updateFlow.other.id || !other.needsUpdate) { updateFlow.other.state = 'skipped'; return true; }
  updateFlow.phase = 'other';
  renderUpdateUi();
  let problem = null;
  try {
    await chooseGame(other.id);
    if (chosenGame(current).id !== other.id) problem = $('message-text').textContent || `Couldn't switch to ${other.name} to update it.`;
    else {
      await updateOnly();
      if (current.game.needsUpdate) problem = $('message-text').textContent || `The ${other.name} update stopped. The activity log says why.`;
    }
  } catch (error) { problem = errorText(error); }
  finally { if (chosenGame(current).id !== home) await chooseGame(home); }
  if (!updateFlow) return false;
  if (problem) { failUpdate(problem); return false; }
  updateFlow.other.state = 'done';
  setMessage(`Updated ${other.name} too. Play whenever you're ready.`);
  return true;
}
// The new launcher, opened by the restart: the update it was part of carries on with the game.
function resumeUpdate() {
  if (updateResumeChecked) return;
  updateResumeChecked = true;
  const saved = updateStore.get();
  if (!saved) return;
  updateStore.clear();
  const flow = { phase: 'game', launcher: { from: saved.from, to: saved.to }, game: saved.game ? { to: saved.game } : null,
    laterGame: Boolean(saved.laterGame), resumed: true, waiting: false,
    other: saved.other?.id && saved.other?.name ? { id: String(saved.other.id), name: String(saved.other.name) } : null };
  if (current.game.launcherVersion === saved.from) {
    updateFlow = { ...flow, phase: 'error', resumed: false, error: `Launcher ${saved.to || 'update'} didn't install, so this is still v${saved.from}. Try again, or download it from the releases page.` };
    Promise.resolve().then(() => openUpdateModal());
    return;
  }
  updateFlow = flow;
  Promise.resolve().then(() => { openUpdateModal(); return updateGameNow(); }).catch(error => failUpdate(errorText(error)));
}
// Play with a game update waiting, when updates aren't automatic: update first, or play what's there.
function askBeforePlay() {
  if (updateSnoozed || updateFlow || !current || current.config.settings.autoUpdate || !current.binaryReady || !current.game.needsUpdate) return false;
  openUpdateModal('play');
  return true;
}
// The Online page: a room this player could join once updated.
window.coloUpdateFlow = { offer: context => { if (updateFlow) openUpdateModal(); else openUpdateModal(context); } };
loadUpdateNotes();
window.colo.onAppUpdate(renderAppUpdate);
$('install-app-update').addEventListener('click', () => window.colo.installAppUpdate().catch(showError));
$('check-updates').addEventListener('click', checkForUpdates);
// The middle window button maximizes (the taskbar stays in view) or restores the window, and leaves full screen,
// which F11 switches.
const WINDOW_BUTTON = { normal: 'Maximize', maximized: 'Restore down', fullscreen: 'Exit full screen' };
function renderWindowState(value) {
  const state = value?.fullscreen ? 'fullscreen' : value?.maximized ? 'maximized' : 'normal';
  $('window-maximize').setAttribute('data-state', state);
  $('window-maximize').setAttribute('aria-label', state === 'normal' ? 'Maximize window' : WINDOW_BUTTON[state]);
  $('window-maximize').title = state === 'fullscreen' ? WINDOW_BUTTON[state] : `${WINDOW_BUTTON[state]} (F11: full screen)`;
}
$('window-minimize').addEventListener('click', () => window.colo.minimizeWindow());
$('window-maximize').addEventListener('click', () => window.colo.toggleMaximize().then(renderWindowState).catch(showError));
$('window-close').addEventListener('click', () => window.colo.closeWindow());
window.colo.onWindowState(renderWindowState);

// --- Controller navigation (src/gamepad-nav.js).
const openDialog = () => [...document.querySelectorAll('.launcher-modal[open]')].pop();
// LB / RB step through the Settings tabs on Settings, and through the launcher's tabs elsewhere.
function stepPage(step) {
  if (openDialog()) return;
  if (page === 'settings') {
    const shown = settingsTabs.filter(settingsTabShown);
    const target = shown[shown.indexOf(settingsTab) + step];
    if (!target) return;
    showSettingsTab(target);
    $(`tab-${target}`).focus();
    return;
  }
  const shown = pageOrder.filter(name => !$(pages[name].nav).hidden);
  const target = shown[shown.indexOf(page) + step];
  if (!target) return;
  showPage(target);
  $(pages[target].nav).focus();
}
function gamepadBack() {
  const dialog = openDialog();
  if (closePlayMenu()) return;
  if (dialog) dialog.close();
  else if (consoleOpen) setConsoleOpen(false);
  else if (page !== 'play') { showPage('play'); $('nav-play').focus(); }
  else [...document.querySelectorAll('[data-setup-back]')].find(button => !button.disabled && button.offsetParent)?.click();
}
// Escape goes back to Play, as it closed these pages when they were dialogs. Controls' key capture
// takes Escape first, and an open dialog closes itself.
window.addEventListener('keydown', event => {
  if (event.key !== 'Escape' || event.defaultPrevented || capture || openDialog() || page === 'play') return;
  showPage('play');
});
// F11 (and Ctrl+Cmd+F on a Mac) switches the launcher's full screen, unless Controls is waiting for a key.
window.addEventListener('keydown', event => {
  const macFullScreen = event.metaKey && event.ctrlKey && event.key?.toLowerCase() === 'f';
  if ((event.key !== 'F11' && !macFullScreen) || event.defaultPrevented || capture || event.repeat) return;
  event.preventDefault();
  window.colo.toggleFullScreen().then(renderWindowState).catch(showError);
});
window.coloGamepadNav.start({
  document, window,
  regions: '.switch, .field',
  defaultFocus: () => [page === 'settings' ? $(`tab-${settingsTab}`) : page === 'play' ? $('play') : $(pages[page].nav), $('play'), $('settings-cog')],
  // The game reads the same controller, and Controls waits for a button to bind.
  paused: () => isGameLabel(current?.active?.label) || Boolean(capture),
  actions: {
    back: gamepadBack,
    menu: () => openDialog() ? closeModal() : showPage(page === 'settings' ? 'play' : 'settings'),
    view: () => consoleOpen ? setConsoleOpen(false) : showActivityLog(),
    previous: () => stepPage(-1),
    next: () => stepPage(1),
    alternate: () => { if (page === 'play' && !openDialog()) switchGame(); }
  }
});
window.colo.windowState().then(renderWindowState).catch(showError);
setInterval(() => {
  renderSantaHats();
  if (current?.active) renderActivity(current.active);
}, 1000);
sync().then(() => {
  watchNewSettings(current.newSettings);
  for (const line of current.logs) appendLog(line);
  if (!showPathProblem()) return showWhatsNew();
}).catch(showError);
