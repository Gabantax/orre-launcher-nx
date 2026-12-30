// The Pokédex: every Pokémon on the player's disc, to browse and turn around in 3D. Nothing
// of it stays on the GPU while the page is hidden, and it holds still when left alone.
import { createViewer } from './model-viewer.js';
import { createCry } from './pokedex-cry.js';

const $ = id => document.getElementById(id);
const STATS = ['HP', 'Attack', 'Defense', 'Sp. Atk', 'Sp. Def', 'Speed'];
const MAX_STAT = 255;
// What the filters offer. Each Pokémon's status (pokedex.js) says where it belongs.
const FILTERS = [
  { id: 'all', label: 'All', matches: () => true },
  { id: 'available', label: 'Obtainable', matches: entry => !entry.status.locked },
  { id: 'battle', label: 'Battle only', matches: entry => entry.status.kind === 'battle' },
  { id: 'hidden', label: 'Hidden on disc', matches: entry => entry.status.kind === 'hidden' },
  { id: 'packs', label: 'Packs', matches: entry => entry.status.kind === 'pack', onlyWhenAny: true },
  { id: 'generations', label: 'Later generations', matches: entry => entry.status.kind === 'generation', onlyWhenAny: true },
];
// Clips this short are held poses the game blends into, not motions to watch (for a model whose header lists none).
const SHORTEST_MOTION = 20;
// What each kind of battle motion (hsd-model.js readHeader) is called here.
// The Pokémon's walk and run (src/walks.js), which its model has no motions for: chosen as its battle motions are, after
// its idle, and stays chosen from one Pokémon to the next
const WALKS = { walk: 'Walking', run: 'Running' };
let going = null;
const MOTION_LABEL = { idle: 'Idle', physical: 'Physical move', special: 'Special move', hit: 'Hit', faint: 'Faint', extra: 'Extra' };

let species = null, packProblems = [], discNote = '', canMakePacks = false, loading = null, visible = false, filter = 'all', selected = null, form = null, viewer = null;
// The Look menu's choice (a look that isn't a shiny one) and the Shiny switch, which stays on from one Pokémon to the next
let look = null, shiny = false;
// A pending entry is independent of model and motion requests for the previous entry.
let pendingSelection = null, request = 0;
// The motion held at a frame (kept from one Pokémon to the next), and the slider being dragged (which the playing
// motion doesn't move then)
let paused = false, scrubbing = false;
// Each entry's button, by its key: a disc Pokémon's National Pokédex number, or a pack Pokémon's "pack:<pack>/<folder>".
const entries = new Map();

const message = error => String(error?.message || error).replace(/^Error invoking remote method '[^']+': (Error: )?/, '');
const number = national => `#${String(national).padStart(3, '0')}`;

function setStatus(text, { busy = false, retry = false } = {}) {
  $('pokedex-status-text').textContent = text;
  $('pokedex-status').classList.toggle('loading', busy);
  $('pokedex-retry').hidden = !retry;
  $('pokedex-status').hidden = !text;
}

// A fresh canvas for each view: one whose context was let go can't make another.
function startViewer() {
  if (viewer) return true;
  const canvas = $('pokedex-stage').cloneNode(false);
  canvas.classList.remove('ready');
  $('pokedex-stage').replaceWith(canvas);
  try { viewer = createViewer(canvas, { onFrame: showFrameNumber }); viewer.setPaused(paused); }
  catch (_) {
    setStatus('The 3D view couldn\'t start. Try again, or restart the launcher to reset its graphics.', { retry: true });
    return false;
  }
  return true;
}

function stopViewer() {
  request++;
  viewer?.dispose();
  viewer = null;
}

// --- The list ------------------------------------------------------------------------

function matches(entry, search) {
  if (!FILTERS.find(item => item.id === filter).matches(entry)) return false;
  if (!search) return true;
  return entry.name.toLowerCase().includes(search) || String(entry.national).padStart(3, '0').includes(search.replace(/^#/, ''));
}

function applyFilter() {
  const search = $('pokedex-search').value.trim().toLowerCase();
  let shown = 0;
  for (const entry of species) {
    if (!entries.has(entry.key)) continue;   /* (a form row: not listed) */
    const show = matches(entry, search);
    entries.get(entry.key).hidden = !show;
    if (show) shown++;
  }
  $('pokedex-empty').hidden = shown > 0;
}

function renderFilters() {
  const shown = FILTERS.filter(item => !item.onlyWhenAny || species.some(item.matches));
  if (!shown.some(item => item.id === filter)) filter = 'all';
  $('pokedex-filters').replaceChildren(...shown.map(item => {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'pokedex-filter';
    button.dataset.filter = item.id;
    button.setAttribute('aria-pressed', String(item.id === filter));
    const count = document.createElement('span');
    // (a form with a row of its own is counted under its base, as it's listed)
    count.textContent = species.filter(entry => !isFormRow(entry) && item.matches(entry)).length;
    button.append(`${item.label} `, count);
    button.addEventListener('click', () => {
      filter = item.id;
      for (const other of $('pokedex-filters').children) other.setAttribute('aria-pressed', String(other === button));
      applyFilter();
    });
    return button;
  }));
}

function renderEntry(entry) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'pokedex-entry';
  button.dataset.kind = entry.status.kind;
  button.title = `${entry.name}: ${entry.status.label}`;
  if (entry.sprite) {
    const image = document.createElement('img');
    image.src = entry.sprite;
    image.alt = '';
    image.loading = 'lazy';
    image.width = image.height = 48;
    button.append(image);
  } else button.append(Object.assign(document.createElement('span'), { className: 'pokedex-no-sprite', textContent: '?' }));
  const label = document.createElement('span');
  label.className = 'pokedex-entry-label';
  const small = document.createElement('small');
  small.textContent = entry.pack && entry.status.kind === 'pack' ? `${number(entry.national)} · ${entry.pack.name}` : number(entry.national);
  const name = document.createElement('span');
  name.textContent = entry.name;
  label.append(small, name);
  button.append(label);
  if (entry.status.locked) {
    const lock = $('pokedex-availability').querySelector('.pokedex-lock').cloneNode(true);
    lock.classList.add('pokedex-entry-lock');
    button.append(lock);
  }
  button.addEventListener('click', () => select(entry));
  entries.set(entry.key, button);
  return button;
}

const isFormRow = entry => entry.status?.kind === 'generation' && entry.national >= 10000;
function renderList() {
  entries.clear();
  // (a form with stats of its own, 10000 on, is its base's: shown under its base's Look, not as an entry of its own)
  const listed = species.filter(entry => !isFormRow(entry)), disc = listed.filter(entry => !entry.pack);
  const packs = listed.filter(entry => entry.status.kind === 'pack').length, later = listed.filter(entry => entry.status.kind === 'generation').length;
  $('pokedex-summary').textContent = summary(listed, disc.length, later, packs);
  $('pokedex-pack-problems').hidden = !packProblems.length;
  $('pokedex-disc-note').textContent = discNote;
  $('pokedex-disc-note').hidden = !discNote;
  $('pokedex-pack-problem-list').replaceChildren(...packProblems.map(text => Object.assign(document.createElement('li'), { textContent: text })));
  renderFilters();
  $('pokedex-list').replaceChildren(...listed.map(renderEntry));
  applyFilter();
}

// What the list holds, and how many of them the player can have: in the story (status.story: snagged, given, caught or
// evolved), and with the settings' ways (pokedex.js availability: Choose starters, the randomizer).
function summary(listed, disc, later, packs) {
  const story = listed.filter(entry => entry.status.story).length, had = listed.filter(entry => !entry.status.locked).length;
  const from = [`${disc} on your disc`, later && `${later} from later generations`, packs && `${packs} from your Pokémon packs`].filter(Boolean);
  const head = `${listed.length} Pokémon: ${from.length > 1 ? `${from.slice(0, -1).join(', ')} and ${from.at(-1)}` : from[0]}.`;
  const rest = had === listed.length ? (had > story ? ' Your settings give you every other one.' : '')
    : had > story ? ` Your settings give you ${had - story} more; the rest are locked away.` : ' The rest are locked away.';
  return `${head} ${story} can be had in the story.${rest}`;
}

// --- The chosen Pokémon --------------------------------------------------------------

// An entry as a look of its shows it: a 3DS form's own types, stats, abilities, height and weight, and what the form
// is in the game in place of how the Pokémon can be had (pokemon-packs.js formLooks)
function asLook(entry, id) {
  const look = entry.forms.find(item => item.id === id);
  if (!look?.note) return entry;
  const hiddenAbility = look.info?.abilities ? null : entry.hiddenAbility;
  // (a form that is a Pokémon of its own in the game, Alolan Vulpix: its own evolutions, from its row)
  const row = formRowOf(entry, id);
  return { ...entry, ...look.info, hiddenAbility, status: { ...entry.status, label: look.title, note: look.note, locked: false, kind: 'form' },
    ...(row ? { chain: row } : {}) };
}
// The form row (an entry not listed, pokemon-packs.js formRowOf) that a look of `entry`'s is, or null
function formRowOf(entry, id) {
  if (!id || entry.status?.kind === 'pack' || isFormRow(entry)) return null;
  return species.find(item => isFormRow(item) && item.formOf === entry.national && item.formLook
    && (id === item.formLook || id === `${item.formLook}:shiny`)) || null;
}
// The entry listed for a form row, its base's, with that form's look to choose (null: none listed)
function baseOf(row) {
  const base = species.find(item => !isFormRow(item) && item.national === row.formOf && item.status?.kind !== 'pack');
  return base ? { base, look: row.formLook } : null;
}

function renderInfo(entry) {
  $('pokedex-info').hidden = false;
  $('pokedex-number').textContent = number(entry.national);
  $('pokedex-name').textContent = entry.name;
  $('pokedex-types').replaceChildren(...entry.types.map(type => {
    const pill = document.createElement('span');
    pill.className = 'pokedex-type';
    pill.dataset.type = type.toLowerCase();
    pill.textContent = type;
    return pill;
  }));
  $('pokedex-availability').dataset.kind = entry.status.kind;
  $('pokedex-availability').classList.toggle('locked', entry.status.locked);
  $('pokedex-availability-label').textContent = entry.status.label;
  $('pokedex-availability-note').textContent = entry.status.note;
  $('pokedex-stats').replaceChildren(...entry.stats.flatMap((value, index) => {
    const label = document.createElement('dt'), row = document.createElement('dd'), bar = document.createElement('i'), text = document.createElement('span');
    label.textContent = STATS[index];
    text.textContent = value;
    bar.style.setProperty('--stat', `${Math.round(value / MAX_STAT * 100)}%`);
    row.append(text, bar);
    return [label, row];
  }));
  $('pokedex-height').textContent = entry.height;
  $('pokedex-weight').textContent = entry.weight;
  const abilities = [...(entry.abilities || []), ...(entry.hiddenAbility ? [`${entry.hiddenAbility} (Hidden)`] : [])];
  $('pokedex-abilities').textContent = abilities.join(', ') || '—';
  renderEvolutions(entry);
}

// The Pokémon's whole family, from its first stage: every evolution, with what it needs on the arrow before it, and the
// notes on those that need one (that it can't happen in this game, or how Platinum had it) below. Each stage opens
// its own entry (a form's: its base's, in that form's look). A form with a row of its own (asLook's `chain`) has its
// own family: Alolan Vulpix evolves into Alolan Ninetales.
function renderEvolutions(shown) {
  const entry = shown.chain || shown, nameOf = item => item.formName || item.name;
  const byKey = new Map(species.map(item => [item.key, item]));
  const parentOf = key => species.find(item => item.key !== key && item.evolutions.includes(key));
  let first = entry;
  for (const seen = new Set([entry.key]); ;) {
    const parent = parentOf(first.key);
    if (!parent || seen.has(parent.key)) break;
    seen.add(parent.key);
    first = parent;
  }
  const notes = [], placed = new Set();
  const stage = item => {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = `pokedex-chain-stage${item.key === entry.key ? ' current' : ''}`;
    button.title = item.key === entry.key ? nameOf(item) : `Show ${nameOf(item)}`;
    if (item.sprite) button.append(Object.assign(document.createElement('img'), { src: item.sprite, alt: '', width: 40, height: 40, loading: 'lazy' }));
    else button.append(Object.assign(document.createElement('span'), { className: 'pokedex-no-sprite', textContent: '?' }));
    button.append(Object.assign(document.createElement('small'), { textContent: number(isFormRow(item) && item.formOf ? item.formOf : item.national) }),
      Object.assign(document.createElement('span'), { textContent: nameOf(item) }));
    if (item.key !== entry.key) button.addEventListener('click', () => {
      const form = isFormRow(item) ? baseOf(item) : null, target = form ? form.base : item;
      select(target, form?.look);
      entries.get(target.key)?.scrollIntoView({ block: 'nearest' });
    });
    return button;
  };
  const branch = item => {
    placed.add(item.key);
    const out = document.createElement('div');
    out.className = 'pokedex-chain-branch';
    out.append(stage(item));
    const next = item.evolutions.map((key, i) => [byKey.get(key), item.evolutionWays?.[i]]).filter(([target]) => target && !placed.has(target.key));
    if (!next.length) return out;
    const column = document.createElement('div');
    column.className = 'pokedex-chain-next';
    for (const [target, way = { text: '' }] of next) {
      const link = document.createElement('div'), arrow = document.createElement('div');
      link.className = 'pokedex-chain-link';
      arrow.className = `pokedex-chain-way${way.note ? ' noted' : ''}${way.blocked ? ' blocked' : ''}`;
      arrow.append(Object.assign(document.createElement('span'), { textContent: way.text }));
      if (way.note) {
        arrow.title = way.note;
        // one note for each evolution of the chosen Pokémon and into it; the same note for two (Wurmple's) is said once
        const same = notes.find(note => note.from === item && note.text === way.note);
        if (same) same.into.push(nameOf(target));
        else if (item.key === entry.key || target.key === entry.key) notes.push({ from: item, into: [nameOf(target)], text: way.note });
      }
      link.append(arrow, branch(target));
      column.append(link);
    }
    out.append(column);
    return out;
  };
  const tree = branch(first);
  $('pokedex-chain').replaceChildren(placed.size > 1 ? tree : Object.assign(document.createElement('p'), { className: 'pokedex-chain-empty', textContent: `${nameOf(entry)} doesn't evolve.` }));
  $('pokedex-evolution-notes').replaceChildren(...notes.map(note =>
    Object.assign(document.createElement('li'), { textContent: `${nameOf(note.from)} to ${note.into.join(' or ')}: ${note.text}` })));
}

// An entry's looks for the Look menu: each one but the shiny ones, with its shiny one beside it (labelled "Shiny" for
// "Normal", else "Shiny <its name>") for the Shiny switch. A look with none (Castform's weather) shows the same shiny.
function lookChoices(entry) {
  const byLabel = new Map(entry.forms.map(item => [item.label, item]));
  const shinyOf = label => byLabel.get(label === 'Normal' ? 'Shiny' : `Shiny ${label}`) || null;
  const isShiny = item => item.label === 'Shiny' ? byLabel.has('Normal') : item.label.startsWith('Shiny ') && byLabel.has(item.label.slice('Shiny '.length));
  return entry.forms.filter(item => !isShiny(item)).map(item => ({ ...item, shiny: shinyOf(item.label) }));
}
// The look shown: the chosen one, or its shiny one with the switch on
function chosenLook(entry) {
  const choices = lookChoices(entry), chosen = choices.find(item => item.id === look) || choices[0];
  return chosen && shiny && chosen.shiny ? chosen.shiny.id : chosen?.id;
}

function renderForms(entry) {
  const choices = lookChoices(entry), chosen = choices.find(item => item.id === look) || choices[0];
  $('pokedex-form-field').hidden = choices.length < 2;
  $('pokedex-form').replaceChildren(...choices.map(item => new Option(item.label, item.id)));
  $('pokedex-form').value = chosen?.id ?? '';
  const button = $('pokedex-shiny');
  button.hidden = !choices.some(item => item.shiny);
  button.disabled = !chosen?.shiny;
  button.setAttribute('aria-pressed', String(shiny));
  button.title = chosen?.shiny ? (shiny ? 'Show it as it usually looks' : 'Show its shiny look') : 'This look has no shiny one of its own';
}

// A model's motions to choose from: its battle motions, named by what the game plays them for, from its header; or, for
// a model whose header lists none, each animation long enough to be one.
function motionsOf(model) {
  if (model.motions?.length) {
    const counts = {}, totals = {};
    for (const { kind } of model.motions) totals[kind] = (totals[kind] || 0) + 1;
    return model.motions.map(({ index, kind }) => {
      counts[kind] = (counts[kind] || 0) + 1;
      return { index, kind, label: totals[kind] > 1 ? `${MOTION_LABEL[kind]} ${counts[kind]}` : MOTION_LABEL[kind] };
    });
  }
  return model.animations.map((frames, index) => ({ frames, index })).filter(({ frames }) => frames >= SHORTEST_MOTION)
    .map(({ index }, position) => ({ index, kind: position ? 'extra' : 'idle', label: `Motion ${position + 1}` }));
}

let motions = [];
function renderMotions(model, chosen) {
  motions = motionsOf(model);
  if (motions.length && form !== 'doll') motions.splice(1, 0, ...Object.entries(WALKS).map(([index, label]) => ({ index, kind: index, label })));
  $('pokedex-motion-field').hidden = motions.length < 2;
  $('pokedex-motion').replaceChildren(...motions.map(motion => new Option(motion.label, motion.index)));
  $('pokedex-motion').value = chosen;
}

// The motion a model opens on: its idle. Its first pose is also how it stands, since some models' joints only make
// sense animated.
const openingMotion = model => motionsOf(model)[0]?.index ?? (model.animations.length ? 0 : -1);
const blinksIn = index => motions.find(motion => motion.index === index)?.kind === 'idle';

// The HD pack's images a model's textures come with, decoded. One that can't be read leaves the disc's.
async function decodeHdTextures(model) {
  await Promise.all(model.textures.map(async source => {
    if (!source.image) return;
    try {
      source.bitmap = await createImageBitmap(new Blob([source.image], { type: 'image/png' }), { premultiplyAlpha: 'none', colorSpaceConversion: 'none' });
    } catch (_) {}
    delete source.image;
  }));
}

const closeBitmaps = model => { for (const source of model.textures) source.bitmap?.close(); };

async function showModel(entry) {
  const mine = ++request, chosen = form;
  $('pokedex-motion-field').hidden = true;
  $('pokedex-playback').hidden = true;
  setStatus(`Reading ${entry.name} from your disc…`, { busy: true });
  $('pokedex-stage').classList.remove('ready');
  try {
    const model = await window.colo.pokedexModel(entry.key, chosen), motion = openingMotion(model);
    if (mine !== request || !visible) return;
    const clip = motion >= 0 ? await window.colo.pokedexClip(entry.key, chosen, motion) : null;
    // The game's blink, played over the idle now and then
    const blink = model.blink >= 0 ? await window.colo.pokedexClip(entry.key, chosen, model.blink) : null;
    await decodeHdTextures(model);
    if (mine !== request || !visible || !startViewer()) return closeBitmaps(model);
    renderMotions(model, motion);
    viewer.setModel(model, clip, { blink, shiny: model.shinyFilter ? model.shiny : null });
    viewer.setClip(clip, { blinks: blinksIn(motion) });
    showPlayback(clip);
    if (going && motions.some(each => each.index === going)) playMotion(going).catch(() => { /* it stands */ });
    setStatus(model.shinyFilter && !model.shiny ? `${entry.name} looks the same when shiny.` : '');
    requestAnimationFrame(() => requestAnimationFrame(() => $('pokedex-stage').classList.add('ready')));
  } catch (error) {
    if (mine === request) setStatus(message(error), { retry: true });
  }
}

// `wanted`: the look to show first (a form's, from an evolution chain), else its first
async function select(entry, wanted = null) {
  request++;
  const mine = { entry, wanted };
  pendingSelection = mine;
  // Commit the entry and its form together. Ignore events already queued on the old controls.
  selected = null;
  $('pokedex-controls').inert = true;
  $('pokedex-motion-field').hidden = true;
  $('pokedex-playback').hidden = true;
  cry.show(entry);
  if (entry.hasCry === undefined) {
    entry.details ||= window.colo.pokedexDetails(entry.key, entry.forms).then(details => {
      entry.hasCry = details.hasCry;
      entry.forms = details.forms;
    }).catch(() => {}).finally(() => { entry.details = null; });
    await entry.details;
    if (mine !== pendingSelection || !visible) return;
    cry.show(entry);
  }
  pendingSelection = null;
  selected = entry;
  $('pokedex-controls').inert = false;
  const choices = lookChoices(entry);
  look = (choices.find(item => item.id === wanted) || choices[0])?.id ?? null;
  form = chosenLook(entry);
  for (const [key, button] of entries) button.classList.toggle('selected', key === entry.key);
  renderInfo(asLook(entry, form));
  renderForms(entry);
  // Make a pack: for the game's own Pokémon and the later generations' (a pack's is one already)
  $('pokedex-make-pack').hidden = !canMakePacks || !(/^\d+$/.test(entry.key) || /^pack:generation:\d+$/.test(entry.key));
  $('pokedex-save-model').hidden = !form;
  if (form) showModel(entry);
  else setStatus(`${entry.name} has no model on this disc.`);
}

// One list: the disc's Pokémon by number, each pack Pokémon after the one it's based on, and those numbered past the
// disc's (a later generation's) after them in their order. Evolutions name entries by key.
function combine(disc, packs) {
  const list = [], numbers = new Set(disc.map(entry => entry.national));
  const pack = entry => ({ ...entry, evolutions: entry.evolutions.map(into => typeof into === 'number' ? String(into) : `pack:${into}`) });
  for (const entry of disc) {
    list.push({ ...entry, key: String(entry.national), evolutions: entry.evolutions.map(String) });
    for (const each of packs) if (each.national === entry.national) list.push(pack(each));
  }
  // (a later generation's Pokémon before the packs based on it)
  const later = entry => /^pack:generation:/.test(entry.key) ? 0 : 1;
  for (const each of packs.filter(entry => !numbers.has(entry.national)).sort((a, b) => a.national - b.national || later(a) - later(b))) list.push(pack(each));
  return list;
}

// Which game's list is wanted: one read for a game since left is dropped.
let listFor = 0;
// `choose`: the key of the entry to show once read (a pack just made), else the first.
async function load(choose = null, reload = false) {
  const mine = listFor;
  pendingSelection = null;
  setStatus('Reading your disc…', { busy: true });
  try {
    const list = await window.colo.pokedex(reload);
    if (mine !== listFor) return;
    species = combine(list.species, list.packs);
    packProblems = list.problems;
    discNote = list.discNote || '';
    canMakePacks = Boolean(list.canMakePacks);
    renderList();
    const chosen = choose && species.find(entry => entry.key === choose);
    if (chosen) entries.get(chosen.key)?.scrollIntoView({ block: 'nearest' });
    if (visible) select(chosen || species[0]);
  } catch (error) {
    if (mine === listFor) setStatus(message(error), { retry: true });
  } finally { if (mine === listFor) loading = null; }
}

const cry = createCry($('pokedex-cry'), { onError: setStatus });

// Pause and the frame slider under the model, for a motion of more than one frame: pausing holds the motion (and its
// fire and sparkles) at the frame shown, and dragging the slider shows any frame of it.
function showPlayback(clip) {
  const frames = clip?.frames || 0;
  $('pokedex-playback').hidden = frames < 2;
  $('pokedex-frame').max = String(Math.max(0, frames - 1));
  showFrameNumber(0, frames);
}
// Where the motion is: the slider follows it, unless it's being dragged.
function showFrameNumber(frame, frames) {
  if (!scrubbing) $('pokedex-frame').value = String(frame);
  $('pokedex-frame-text').textContent = frames ? `${frame + 1} / ${frames}` : '';
}
function setPaused(on) {
  paused = on;
  $('pokedex-play').textContent = paused ? 'Play' : 'Pause';
  $('pokedex-play').setAttribute('aria-pressed', String(paused));
  $('pokedex-play').title = paused ? 'Play the motion on from here' : 'Hold the motion at this frame';
  viewer?.setPaused(paused);
}
$('pokedex-play').addEventListener('click', () => setPaused(!paused));
$('pokedex-frame').addEventListener('input', event => {
  scrubbing = true;
  if (!paused) setPaused(true);
  viewer?.setFrame(Number(event.target.value));
});
$('pokedex-frame').addEventListener('change', () => { scrubbing = false; });

$('pokedex-search').addEventListener('input', () => { if (species) applyFilter(); });
// A look chosen, or the Shiny switch turned: the look's model and what it has of its own
function showLook() {
  form = chosenLook(selected);
  renderInfo(asLook(selected, form));
  renderForms(selected);
  showModel(selected);
}
$('pokedex-shiny').addEventListener('click', () => {
  if (!selected) return;
  shiny = !shiny;
  showLook();
});
$('pokedex-form').addEventListener('change', event => {
  if (!selected) return;
  look = event.target.value;
  showLook();
});
$('pokedex-motion').addEventListener('change', async event => {
  if (!selected) return;
  const index = WALKS[event.target.value] ? event.target.value : Number(event.target.value);
  going = WALKS[index] ? index : null;
  try { await playMotion(index); }
  catch (error) { setStatus(message(error), { retry: true }); }
});
async function playMotion(index) {
  const mine = ++request, walks = Boolean(WALKS[index]);
  try {
    const clip = walks ? await window.colo.pokedexWalk(selected.key, form, index) : await window.colo.pokedexClip(selected.key, form, index);
    if (mine !== request || !viewer) return;
    $('pokedex-motion').value = String(index);
    viewer.setClip(clip, { blinks: blinksIn(index), walks });
    showPlayback(clip);
  } catch (error) {
    if (mine === request) throw error;
  }
}
$('pokedex-open-packs').addEventListener('click', () => window.colo.openPokemonPacks().catch(error => setStatus(message(error))));
// The chosen Pokémon as a pack of the player's own: made in the packs folder (which opens), then shown in the list.
$('pokedex-make-pack').addEventListener('click', async () => {
  if (loading || !selected) return;
  const button = $('pokedex-make-pack');
  button.disabled = true;
  try {
    const made = await window.colo.pokedexMakePack(selected.national);
    stopViewer();
    species = null;
    selected = null;
    loading = load(made.key);
    await loading;
    $('pokedex-pack-made').textContent = `${made.name} is now a pack of your own, in ${made.folder} in your packs folder. Change its pokemon.json there, then press Reload.`;
    $('pokedex-pack-made').hidden = false;
  } catch (error) {
    $('pokedex-pack-made').textContent = message(error);
    $('pokedex-pack-made').hidden = false;
  } finally { button.disabled = false; }
});
// Save model…: the look shown, as its file (the disc's archive, or the model the launcher made), where the player chooses.
$('pokedex-save-model').addEventListener('click', async () => {
  if (loading || !selected || !form) return;
  const button = $('pokedex-save-model'), lookLabel = selected.forms.find(item => item.id === form)?.label;
  const label = lookLabel && lookLabel !== 'Normal' ? `${selected.name} (${lookLabel})` : selected.name;
  button.disabled = true;
  try {
    const file = await window.colo.pokedexSaveModel(selected.key, form, label);
    if (file) {
      $('pokedex-pack-made').textContent = `Saved ${label}'s model as ${file}, with all its motions.`;
      $('pokedex-pack-made').hidden = false;
    }
  } catch (error) {
    $('pokedex-pack-made').textContent = message(error);
    $('pokedex-pack-made').hidden = false;
  } finally { button.disabled = false; }
});
$('pokedex-reload').addEventListener('click', () => {
  if (loading) return;
  const keep = pendingSelection?.entry.key || selected?.key || null;
  $('pokedex-pack-made').hidden = true;
  stopViewer();
  species = null;
  selected = null;
  loading = load(keep, true);
});
$('pokedex-retry').addEventListener('click', () => {
  stopViewer();
  setStatus('');
  if (!species) loading ||= load();
  else if (selected) showModel(selected);
});

window.coloPokedex = {
  show() {
    visible = true;
    if (!species) loading ||= load();
    else if (pendingSelection) select(pendingSelection.entry, pendingSelection.wanted);
    else select(selected || species[0], look);
  },
  hide() {
    visible = false;
    cry.stop();
    stopViewer();
  },
  // Another game, battle rule, generation setting or asset set changed: read the Pokédex again when the page shows.
  reset() {
    const keep = pendingSelection?.entry.key || selected?.key || null;
    pendingSelection = null;
    $('pokedex-pack-made').hidden = true;
    cry.stop();
    stopViewer();
    species = null;
    selected = null;
    listFor++;
    loading = visible ? load(keep) : null;
  },
};
