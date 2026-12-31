'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const html = fs.readFileSync(path.join(__dirname, '..', 'src', 'index.html'), 'utf8');
const source = fs.readFileSync(path.join(__dirname, '..', 'src', 'pokedex-page.js'), 'utf8');

// Just enough of a page for pokedex-page.js: elements that keep what's set on them and run their listeners.
function fakeDocument() {
  const byId = new Map();
  function element(id = null) {
    const listeners = new Map(), names = new Set();
    const node = {
      id, hidden: false, disabled: false, textContent: '', value: '', max: '', title: '', children: [], dataset: {}, attributes: {},
      style: { setProperty() {} },
      classList: { add: name => names.add(name), remove: name => names.delete(name), contains: name => names.has(name),
        toggle(name, on = !names.has(name)) { if (on) names.add(name); else names.delete(name); } },
      addEventListener(type, callback) { if (!listeners.has(type)) listeners.set(type, []); listeners.get(type).push(callback); },
      dispatch(type, event = {}) { for (const callback of listeners.get(type) || []) callback({ target: node, preventDefault() {}, ...event }); },
      click() { if (!node.disabled) node.dispatch('click'); },
      setAttribute(name, value) { node.attributes[name] = String(value); },
      getAttribute: name => node.attributes[name] ?? null,
      append(...items) { node.children.push(...items); },
      replaceChildren(...items) { node.children = items; },
      querySelector: () => element(), cloneNode: () => element(id), scrollIntoView() {},
      replaceWith(other) { byId.set(id, other); },
    };
    return node;
  }
  const document = { getElementById(id) { if (!byId.has(id)) byId.set(id, element(id)); return byId.get(id); }, createElement: () => element() };
  return document;
}

// The page with a stand-in 3D view that records what it's told, and a disc with one Pokémon whose idle has 40 frames.
async function page({ frames = 40, list = null, details = async (_key, forms) => ({ forms, hasCry: true }) } = {}) {
  const document = fakeDocument(), viewers = [];
  const createViewer = (canvas, options = {}) => {
    const viewer = { options, calls: [], setModel() {}, setClip(clip) { viewer.calls.push(['clip', clip?.frames]); },
      setPaused(on) { viewer.calls.push(['paused', on]); }, setFrame(index) { viewer.calls.push(['frame', index]); }, dispose() {} };
    viewers.push(viewer);
    return viewer;
  };
  const entry = { national: 1, id: 1, name: 'Bulbasaur', types: ['Grass'], stats: [45, 49, 49, 65, 65, 45], height: '0.7 m', weight: '6.9 kg',
    abilities: ['Overgrow'], evolutions: [], status: { kind: 'available', label: 'Obtainable', note: '', locked: false }, forms: [{ id: 'normal', label: 'Normal' }] };
  const model = { textures: [], animations: [frames, frames], motions: [{ index: 0, kind: 'idle' }, { index: 1, kind: 'physical' }], blink: -1 };
  const window = {
    colo: {
      pokedex: async () => list || ({ species: [entry], packs: [], problems: [], canMakePacks: false }),
      pokedexDetails: details,
      pokedexModel: async () => model,
      pokedexClip: async (_key, _form, index) => ({ frames: index ? frames + 10 : frames, fps: 30, values: new Float32Array(0), materials: [] }),
    },
  };
  const context = vm.createContext({ document, window, console, requestAnimationFrame: callback => callback(0), createImageBitmap: async () => ({}), Blob,
    Option: function Option(text, value) { return { textContent: text, value: String(value) }; }, Promise, setTimeout });
  const script = source.replace(/^import \{ createViewer \} from .*$/m, '').replace(/^import \{ createCry \} from .*$/m, '');
  context.createViewer = createViewer;
  context.createCry = () => ({ show() {}, stop() {} });
  vm.runInContext(script, context);
  window.coloPokedex.show();
  for (let i = 0; i < 20; i++) await new Promise(resolve => setImmediate(resolve));
  return { $: id => document.getElementById(id), viewers, window };
}

test('every element the Pokédex page script looks up is in the page', () => {
  const ids = [...new Set([...source.matchAll(/\$\('([a-z-]+)'\)/g)].map(match => match[1]))];
  assert.ok(ids.includes('pokedex-play') && ids.includes('pokedex-frame') && ids.includes('pokedex-frame-text'));
  for (const id of ids) assert.ok(html.includes(`id="${id}"`), `index.html has no #${id}`);
});

test('the Pokédex has Pause and a frame slider under its model, hidden until a motion is shown', () => {
  const stage = html.slice(html.indexOf('<div class="pokedex-stage-wrap">'), html.indexOf('id="pokedex-info"'));
  assert.match(stage, /<div id="pokedex-playback" class="customize-playback pokedex-playback" hidden><button id="pokedex-play"[^>]*>Pause<\/button><input id="pokedex-frame" type="range"/);
});

test('Reload asks the launcher to refresh converted models', async () => {
  const { $, window } = await page();
  const load = window.colo.pokedex;
  let requested;
  window.colo.pokedex = refresh => { requested = refresh; return load(); };
  $('pokedex-reload').click();
  assert.equal(requested, true);
});

test('Pause holds the motion and Play plays it on', async () => {
  const { $, viewers } = await page();
  const viewer = viewers.at(-1);
  assert.equal($('pokedex-playback').hidden, false);
  assert.equal($('pokedex-frame').max, '39');
  assert.equal($('pokedex-frame-text').textContent, '1 / 40');
  assert.deepEqual(viewer.calls[0], ['paused', false]);   // a new view starts playing

  $('pokedex-play').click();
  assert.deepEqual(viewer.calls.at(-1), ['paused', true]);
  assert.equal($('pokedex-play').textContent, 'Play');
  assert.equal($('pokedex-play').getAttribute('aria-pressed'), 'true');

  $('pokedex-play').click();
  assert.deepEqual(viewer.calls.at(-1), ['paused', false]);
  assert.equal($('pokedex-play').textContent, 'Pause');
});

test('dragging the slider pauses the motion and shows that frame; the playing motion moves the slider otherwise', async () => {
  const { $, viewers } = await page();
  const viewer = viewers.at(-1);
  viewer.options.onFrame(12, 40);
  assert.equal($('pokedex-frame').value, '12');
  assert.equal($('pokedex-frame-text').textContent, '13 / 40');

  $('pokedex-frame').value = '25';
  $('pokedex-frame').dispatch('input');
  assert.deepEqual(viewer.calls.slice(-2), [['paused', true], ['frame', 25]]);
  viewer.options.onFrame(30, 40);   // while it's held under the pointer, the slider stays where it's dragged
  assert.equal($('pokedex-frame').value, '25');
  $('pokedex-frame').dispatch('change');
  viewer.options.onFrame(25, 40);
  assert.equal($('pokedex-frame').value, '25');
  assert.equal($('pokedex-play').textContent, 'Play');
});

test('another motion keeps the pause and sets the slider to its own length', async () => {
  const { $, viewers } = await page();
  const viewer = viewers.at(-1);
  $('pokedex-play').click();
  $('pokedex-motion').value = '1';
  $('pokedex-motion').dispatch('change');
  for (let i = 0; i < 10; i++) await new Promise(resolve => setImmediate(resolve));
  assert.deepEqual(viewer.calls.at(-1), ['clip', 50]);
  assert.equal($('pokedex-frame').max, '49');
  assert.equal($('pokedex-play').textContent, 'Play');
  assert.ok(!viewer.calls.slice(viewer.calls.findIndex(call => call[0] === 'paused' && call[1] === true) + 1).some(call => call[0] === 'paused'));
});

test('a model with a one-frame pose has no slider', async () => {
  const { $ } = await page({ frames: 1 });
  assert.equal($('pokedex-playback').hidden, true);
});

// --- Evolutions -----------------------------------------------------------------------

// Vulpix and Ninetales on the disc, each with its Alola form's look (a 3DS form), and those forms' rows (pokemon-packs.js
// pokedexEntries: not listed, each its base's look), as main.js's pokedexList gives them
function alolaList() {
  const status = { kind: 'available', label: 'Obtainable', note: '', locked: false };
  const alola = { id: 'form:alola-form', label: 'Alola Form', title: 'Alola form', note: 'A Pokémon of its own in the game.', info: { types: ['Ice'] } };
  const disc = (national, name, evolutions, evolutionWays) => ({ national, id: national, name, sprite: `${national}.png`, types: ['Fire'], stats: [38, 41, 40, 50, 65, 65], height: '', weight: '',
    abilities: ['Flash Fire'], evolutions, evolutionWays, status, forms: [{ id: 'normal', label: 'Normal' }, alola, { ...alola, id: 'form:alola-form:shiny', label: 'Shiny Alola Form' }] });
  const row = (national, name, formOf, formName, evolutions, evolutionWays) => ({ national, name, sprite: `${national}.png`, formOf, formName, formLook: 'form:alola-form',
    key: `pack:generation:${national}`, pack: { key: `generation:${national}` }, types: ['Ice'], stats: [38, 41, 40, 50, 65, 65], height: '', weight: '', abilities: ['Snow Cloak'],
    evolutions, evolutionWays, status: { kind: 'generation', label: 'Generation 6', note: '', locked: false }, forms: [{ id: 'model', label: 'Normal' }] });
  return { species: [disc(37, 'Vulpix', [38], [{ text: 'Fire Stone' }]), disc(38, 'Ninetales', [], [])],
    packs: [row(10779, 'Vulpix', 37, 'Vulpix (Alola)', ['generation:10780'], [{ text: 'Level 35', note: 'In Sun and Moon, it evolves with an Ice Stone.' }]),
      row(10780, 'Ninetales', 38, 'Ninetales (Alola)', [], [])],
    problems: [], canMakePacks: false };
}
// The family shown: each stage's number and name, and each arrow's text, in order; and the stage marked as the one shown
const texts = node => [...(node.textContent ? [node.textContent] : []), ...(node.children || []).flatMap(texts)];
const stages = node => [...(String(node.className || '').includes('pokedex-chain-stage') ? [node] : []), ...(node.children || []).flatMap(stages)];
const chainOf = $ => ({ texts: texts($('pokedex-chain')), current: texts(stages($('pokedex-chain')).find(node => node.className.includes('current'))).join(' ') });
const settle = async () => { for (let i = 0; i < 10; i++) await new Promise(resolve => setImmediate(resolve)); };

test('an Alola form chosen under Look shows its own family: Alolan Vulpix evolves into Alolan Ninetales, not Ninetales', async () => {
  const { $ } = await page({ list: alolaList() });
  // the usual Vulpix: Fire Stone to Ninetales
  assert.deepEqual(chainOf($), { texts: ['#037', 'Vulpix', 'Fire Stone', '#038', 'Ninetales'], current: '#037 Vulpix' });

  $('pokedex-form').value = 'form:alola-form';
  $('pokedex-form').dispatch('change');
  await settle();
  assert.equal($('pokedex-types').children[0].textContent, 'Ice');
  assert.deepEqual(chainOf($), { texts: ['#037', 'Vulpix (Alola)', 'Level 35', '#038', 'Ninetales (Alola)'], current: '#037 Vulpix (Alola)' });
  assert.deepEqual(texts($('pokedex-evolution-notes')), ['Vulpix (Alola) to Ninetales (Alola): In Sun and Moon, it evolves with an Ice Stone.']);

  // its shiny look too
  $('pokedex-shiny').click();
  await settle();
  assert.deepEqual(chainOf($).current, '#037 Vulpix (Alola)');
  $('pokedex-shiny').click();
  await settle();

  // Alolan Ninetales' stage opens Ninetales in its Alola form's look
  stages($('pokedex-chain')).find(node => texts(node).includes('Ninetales (Alola)')).click();
  await settle();
  assert.equal($('pokedex-name').textContent, 'Ninetales');
  assert.equal($('pokedex-form').value, 'form:alola-form');
  assert.deepEqual(chainOf($), { texts: ['#037', 'Vulpix (Alola)', 'Level 35', '#038', 'Ninetales (Alola)'], current: '#038 Ninetales (Alola)' });

  // and back to its usual look: the usual family
  $('pokedex-form').value = 'normal';
  $('pokedex-form').dispatch('change');
  await settle();
  assert.deepEqual(chainOf($), { texts: ['#037', 'Vulpix', 'Fire Stone', '#038', 'Ninetales'], current: '#038 Ninetales' });
});

test('the list loads before details, and an old response cannot replace a newer selection', async () => {
  const pending = Promise.withResolvers(), requests = [];
  const { $ } = await page({ list: alolaList(), details: async (key, forms) => {
    requests.push(key);
    if (key === '37') await pending.promise;
    return { forms, hasCry: true };
  } });
  const rows = $('pokedex-list').children;
  assert.equal(rows.length, 2);
  assert.deepEqual(requests, ['37']);
  rows[1].click();
  await settle();
  assert.equal($('pokedex-name').textContent, 'Ninetales');
  pending.resolve();
  await settle();
  assert.equal($('pokedex-name').textContent, 'Ninetales');
  rows[0].click();
  await settle();
  assert.equal($('pokedex-name').textContent, 'Vulpix');
  assert.deepEqual(requests, ['37', '38']);
});

test('motion and export controls cannot act on a pending Pokédex selection', async () => {
  const pending = Promise.withResolvers(), exports = [], clips = [], packs = [];
  const { $, window } = await page({ list: { ...alolaList(), canMakePacks: true }, details: async (key, forms) => {
    if (key === '38') await pending.promise;
    return { forms, hasCry: true };
  } });
  window.colo.pokedexSaveModel = async (...args) => { exports.push(args); };
  window.colo.pokedexMakePack = async number => { packs.push(number); throw new Error('unexpected pack'); };
  const clip = window.colo.pokedexClip;
  window.colo.pokedexClip = async (...args) => { clips.push(args); return clip(...args); };
  const rows = $('pokedex-list').children;
  rows[1].click();
  assert.equal($('pokedex-controls').inert, true);
  // Events already queued on Vulpix's controls must not use Ninetales' key.
  $('pokedex-motion').value = '1';
  $('pokedex-motion').dispatch('change');
  $('pokedex-form').dispatch('change');
  $('pokedex-save-model').click();
  $('pokedex-make-pack').click();
  await settle();
  assert.deepEqual(clips, []);
  assert.deepEqual(exports, []);
  assert.deepEqual(packs, []);
  pending.resolve();
  await settle();
  assert.equal($('pokedex-name').textContent, 'Ninetales');
  assert.equal(rows[1].classList.contains('selected'), true);
  assert.equal($('pokedex-controls').inert, false);
  $('pokedex-motion').dispatch('change', { target: { value: '1' } });
  $('pokedex-save-model').click();
  await settle();
  assert.deepEqual(clips.at(-1), ['38', 'normal', 1]);
  assert.deepEqual(exports, [['38', 'normal', 'Ninetales']]);
});

test('leaving while details load preserves the requested Pokémon and its look on return', async () => {
  const pending = Promise.withResolvers();
  const { $, window } = await page({ list: alolaList(), details: async (key, forms) => {
    if (key === '38') await pending.promise;
    return { forms, hasCry: true };
  } });
  $('pokedex-form').value = 'form:alola-form';
  $('pokedex-form').dispatch('change');
  await settle();
  stages($('pokedex-chain')).find(node => texts(node).includes('Ninetales (Alola)')).click();
  window.coloPokedex.hide();
  pending.resolve();
  await settle();
  assert.equal($('pokedex-name').textContent, 'Vulpix');
  window.coloPokedex.show();
  await settle();
  assert.equal($('pokedex-name').textContent, 'Ninetales');
  assert.equal($('pokedex-form').value, 'form:alola-form');
  assert.equal($('pokedex-controls').inert, false);
});

test('a form with a row of its own and no family says so under its own name', async () => {
  const list = alolaList();
  list.packs = list.packs.map(entry => ({ ...entry, evolutions: [], evolutionWays: [] }));
  const { $ } = await page({ list });
  $('pokedex-form').value = 'form:alola-form';
  $('pokedex-form').dispatch('change');
  await settle();
  assert.deepEqual(texts($('pokedex-chain')), ['Vulpix (Alola) doesn\'t evolve.']);
});

test('the Pokédex\'s counts and summary leave out the forms listed under their base, and say what the story and settings give', async () => {
  const list = alolaList();
  list.species = list.species.map((entry, i) => ({ ...entry, status: i ? { kind: 'battle', label: 'Battle only', note: '', locked: false }
    : { kind: 'shadow', label: 'Shadow', note: '', locked: false, story: true } }));
  list.packs = list.packs.map(entry => ({ ...entry, status: { ...entry.status, locked: true } }));
  list.packs.push({ ...list.packs[0], national: 387, name: 'Turtwig', key: 'pack:generation:387', pack: { key: 'generation:387' }, formOf: undefined, formLook: undefined,
    evolutions: [], status: { kind: 'generation', label: 'Generation 4', note: '', locked: true } });
  const { $ } = await page({ list });
  const counts = Object.fromEntries($('pokedex-filters').children.map(button => [button.dataset.filter, Number(button.children[1].textContent)]));
  assert.deepEqual(counts, { all: 3, available: 2, battle: 1, hidden: 0, generations: 1 });
  assert.equal($('pokedex-summary').textContent,
    '3 Pokémon: 2 on your disc and 1 from later generations. 1 can be had in the story. Your settings give you 1 more; the rest are locked away.');
});
