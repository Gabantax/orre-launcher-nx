#!/usr/bin/env node
// Builds the launcher (../../src) for the Switch: its pages, settings, labels, help texts and options (src/index.html),
// what each choice sets for the game (src/port.js buildEnvironment, run here as the launcher runs it), its
// versions and pictures, written as C data (launcher_data.c) for the Switch's screen (launcher/src/host/launcher.c).
// switch.json says what differs on the console. A setting whose variables the pinned game does not read is left out.
//   node launcher/gen.js [out-dir [game checkout]]   (setup.sh runs it before each build; default out: games/work/colosseum/launcher,
//   checkout work/pokemon-colosseum; XD's: games/work/xd/launcher and work/pokemon-colosseum-xd)
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const zlib = require('node:zlib');
const os = require('node:os');

const HERE = __dirname;
const SP = path.dirname(HERE);                 // switch-port
const REPO = process.env.LAUNCHER_REPO || path.dirname(SP);   // the launcher (setup.sh: its sources at pins.env LAUNCHER_COMMIT)
const SRC = path.join(REPO, 'src');
const OUT = path.resolve(process.argv[2] || path.join(SP, 'games', 'work', 'colosseum', 'launcher'));
const PORTDIR = path.join(SP, 'games');   // both games' patches and src (OUT is its work/<game>/launcher)
const GAMES = require(path.join(SRC, 'games.js'));
const GAME_ID = path.basename(path.dirname(OUT)) === 'xd' ? 'xd' : 'colosseum';   // the game this launcher is built for
const GAME = path.resolve(process.argv[3] || path.join(SP, 'work', 'pokemon-colosseum'));   // the port at its pin (setup.sh fetch): Colosseum's, or XD's checkout
const cfg = JSON.parse(fs.readFileSync(path.join(HERE, 'switch.json'), 'utf8'));
const heroColors = require(path.join(SRC, 'hero-colors.js'));
const { STORY_MODELS } = require(path.join(SRC, 'hero-story.js'));

const port = require(path.join(SRC, 'port.js'));
const html = fs.readFileSync(path.join(SRC, 'index.html'), 'utf8');
const PINNED_HTML = html;
// The settings' tabs, groups and order as the PC launcher has them now (the repo's own src/index.html, newer than the
// pinned release: Gameplay, Battles, Randomizer, Generations, Co-op ...), so the Switch's look as the user's PC does
// (the user, 2026-12-09). The rows themselves (labels, help, choices, what they set) stay the pinned release's: the
// pinned game reads those. A pinned row the newer layout doesn't place stays on its pinned tab, at its end.
const LAYOUT_FILE = path.join(path.dirname(SP), 'src', 'index.html');
function layoutPanes() {
  const pinned = settingsPanes(PINNED_HTML);
  if (!fs.existsSync(LAYOUT_FILE)) return pinned;
  const layout = settingsPanes(fs.readFileSync(LAYOUT_FILE, 'utf8'));
  const byId = new Map(pinned.flatMap(p => p.rows.map(r => [r.id, { row: r, pane: p.id }])));
  const placed = new Set();
  const panes = layout.map(p => ({ id: p.id, name: p.name, rows: p.rows.filter(r => byId.has(r.id)).map(r => {
    placed.add(r.id);
    return { ...byId.get(r.id).row, group: r.group || byId.get(r.id).row.group };
  }) }));
  for (const p of pinned) for (const r of p.rows) {
    if (placed.has(r.id)) continue;
    const home = panes.find(x => x.id === p.id) || panes[0];
    home.rows.push(r);
  }
  return panes;
}
const rendererJs = fs.readFileSync(path.join(SRC, 'renderer.js'), 'utf8');
const pkg = JSON.parse(fs.readFileSync(path.join(REPO, 'package.json'), 'utf8'));
const pins = Object.fromEntries(fs.readFileSync(path.join(SP, 'pins.env'), 'utf8').split('\n')
  .filter(l => /^[A-Z_]+=/.test(l)).map(l => l.split('=')));

const die = msg => { console.error('gen.js: ' + msg); process.exit(1); };

// ---------------------------------------------------------------- HTML text
const ENT = { amp: '&', lt: '<', gt: '>', quot: '"', apos: "'", nbsp: ' ', rarr: '→', larr: '←', hellip: '…', times: '×' };
function clean(s) {
  return (s || '').replace(/<span[^>]*class="badge"[^>]*>[\s\S]*?<\/span>/g, '').replace(/<[^>]+>/g, '')
    .replace(/&(#x?[0-9a-f]+|\w+);/gi, (m, e) => e[0] === '#' ? String.fromCodePoint(e[1] === 'x' ? parseInt(e.slice(2), 16) : +e.slice(1)) : ENT[e] ?? m)
    .replace(/\s+/g, ' ').trim();
}
const byId = (id, tag = '[a-z0-9]+') => {
  const m = html.match(new RegExp(`<(${tag})[^>]*\\bid="${id}"[^>]*>([\\s\\S]*?)</\\1>`));
  return m ? clean(m[2]) : null;
};

// A switch row that is one of the PC's selects outside its settings panes (switch.json "pc": its id, e.g. pronouns):
// label and options from index.html, help from the note renderer.js writes under <id>-note, then the row's helpAfter.
function pcSelect(id, helpAfter) {
  const gone = () => die(`switch.json: index.html or renderer.js has no select, label or note for ${id} any more`);
  const label = (html.match(new RegExp(`<label[^>]*\\bfor="${id}"[^>]*>([\\s\\S]*?)</label>`)) || gone())[1];
  const select = (html.match(new RegExp(`<select[^>]*\\bid="${id}"[^>]*>([\\s\\S]*?)</select>`)) || gone())[1];
  const note = (rendererJs.match(new RegExp(`\\$\\('${id}-note'\\)\\.textContent = \\w+\\s*\\? '([^']*)'`)) || gone())[1];
  const options = [...select.matchAll(/<option value="([^"]*)"[^>]*>([\s\S]*?)<\/option>/g)].map(m => ({ value: m[1], label: clean(m[2]), env: '' }));
  return { label: clean(label), options, help: `${note} ${helpAfter}` };
}

// ---------------------------------------------------------------- texts by id
// launcher.c writes T_<id> (its dashes as _) for a text index.html has under that id: launcher_text.h defines them, so
// a text changed on the PC comes over with the next build, and one gone from index.html stops the build here.
function indexTexts() {
  const texts = new Map();
  const re = /<([a-z0-9]+)\b[^>]*\bid="([^"]+)"[^>]*>([\s\S]*?)<\/\1>/g;
  for (let m; (m = re.exec(html)); re.lastIndex = m.index + 1)   // (from each id on: ids sit inside other ids)
    if (!texts.has(m[2].replace(/-/g, '_'))) texts.set(m[2].replace(/-/g, '_'), clean(m[3]));
  return texts;
}
function textHeader() {
  const texts = indexTexts();
  const hostDir = path.join(HERE, 'src', 'host');   // every file the launcher is made of: pages sit in headers
  const sources = dir => fs.readdirSync(dir, { withFileTypes: true }).flatMap(e => e.isDirectory() ? sources(path.join(dir, e.name)) : /\.(c|h|cpp)$/.test(e.name) ? [path.join(dir, e.name)] : []);   // (the folders under it too)
  const src = sources(hostDir).map(f => fs.readFileSync(f, 'utf8')).join('\n');
  const used = [...new Set([...src.matchAll(/\bT_(\w+)/g)].map(m => m[1]))].sort();
  const out = ["/* made by switch-port/launcher/gen.js: the launcher's index.html texts launcher.c uses, by id (T_<id>) */", '#pragma once'];
  for (const u of used) {
    if (!texts.get(u)) die(`the launcher uses T_${u}, but index.html has no text under the id ${u.replace(/_/g, '-')}`);
    out.push(`#define T_${u} ${JSON.stringify(texts.get(u))}`);
  }
  const defines = gameDefines();
  for (const [name] of src.matchAll(/\bLNC_GAME_[A-Z0-9_]+/g))
    if (!defines.some(d => d.startsWith(`#define ${name} `))) die(`the launcher uses ${name}, but gen.js makes no such define (gameDefines)`);
  out.push(...defines);
  return out.join('\n') + '\n';
}

// ---------------------------------------------------------------- what the pinned game can do
// The launcher's sources are newer than the pinned stable game. As the PC launcher does (src/main.js onlineFeatures), a
// feature is there when the game has its marker string; the PC reads the built binary, here the game's sources are read.
// LNC_GAME_<KEY> 0/1 for each of main.js's one-marker features, and what the game's own code limits (balls, battle version).
function gameSource(dirs) {
  const walk = d => fs.existsSync(d) ? fs.readdirSync(d, { withFileTypes: true }).flatMap(e => e.isDirectory() ? walk(path.join(d, e.name))
    : /\.(c|cc|cpp|h|hpp|inc)$/.test(e.name) ? [fs.readFileSync(path.join(d, e.name), 'latin1')] : []) : [];
  return dirs.flatMap(d => walk(path.join(GAME, d))).join('\n');
}
let battleVersion = 0, gameText = null;
const gameTexts = () => gameText ??= gameSource(['host', 'port_src', 'ext']);
function gameFlags() {
  const src = gameTexts();
  const main = fs.readFileSync(path.join(SRC, 'main.js'), 'utf8');
  const body = (main.match(/function onlineFeatures\([\s\S]*?\n\}\n/) || die('no onlineFeatures in src/main.js'))[0];
  const flags = {};
  for (const m of body.matchAll(/^\s*(\w+): bytes\.includes\('((?:\\.|[^'\\])*)'\)/gm))
    flags[m[1]] = src.includes(m[2].replace(/\\(.)/g, '$1')) ? 1 : 0;
  for (const k of ['storyExtras']) if (!(k in flags)) die(`src/main.js onlineFeatures has no ${k} marker any more`);
  return flags;
}
function gameDefines() {
  const src = gameTexts(), flags = gameFlags();
  const num = (re, what) => Number((src.match(re) || die(`the game has no ${what}`))[1]);
  battleVersion = num(/#define COLO_BATTLE_VERSION (\d+)/, 'COLO_BATTLE_VERSION (host/battleversion.h)');
  return [...Object.entries(flags).map(([k, v]) => `#define LNC_GAME_${k.toUpperCase()} ${v}`),
    `#define LNC_GAME_BALLS ${num(/\bBALLS = (\d+),/, 'BALLS (host/crossplay.c)')}`];
}

// Ids index.html has that launcher/pc-ids.txt doesn't: new on the PC since the Switch was last brought up to it, to
// port or leave out. The list as it is now goes to OUT/pc-ids.txt: copied over launcher/pc-ids.txt, it's taken as seen.
function reportIds() {
  const ids = [...new Set([...html.matchAll(/\bid="([^"]+)"/g)].map(m => m[1]))].sort();
  const list = ids.join('\n') + '\n', known = path.join(HERE, 'pc-ids.txt');
  fs.writeFileSync(path.join(OUT, 'pc-ids.txt'), list);
  if (!fs.existsSync(known)) { fs.writeFileSync(known, list); return; }
  const seen = new Set(fs.readFileSync(known, 'utf8').split('\n').filter(Boolean));
  const added = ids.filter(i => !seen.has(i)), gone = [...seen].filter(i => !ids.includes(i));
  if (added.length || gone.length)
    console.log(`gen.js: index.html changed since launcher/pc-ids.txt: new ${added.join(', ') || '-'}; gone ${gone.join(', ') || '-'}` +
                ` (port or leave out, then: cp ${path.join(OUT, 'pc-ids.txt')} ${known})`);
}

// the settings sheet: its tabs, in order, and each pane's groups and rows
function settingsPanes(html = PINNED_HTML) {
  const panes = [];
  for (const m of html.matchAll(/<button id="tab-([\w-]+)" class="settings-tab"[^>]*>([\s\S]*?)<\/button>/g))
    panes.push({ id: m[1], name: clean(m[2]) });
  for (const pane of panes) {
    const start = html.indexOf(`<section id="pane-${pane.id}"`);
    if (start < 0) die(`no pane-${pane.id} in index.html`);
    const next = html.indexOf('<section id="pane-', start + 10);
    const body = html.slice(start, next < 0 ? html.indexOf('</main>', start) : next);
    pane.rows = [];
    let group = '';
    // (a label's class may come after other attributes: <label data-feature="hdModels" class="switch">)
    // (and a bare label round a checkbox and its text: the randomizer's generations, under the field before them)
    // (the feature a row needs, as the launcher marks it: data-feature on its label, its group's heading or its
    // settings-group; launcher.js shows it only for a game that has the feature, games.js)
    const re = /<h2 class="group-title"([^>]*)>([\s\S]*?)<\/h2>|<label\b([^>]*)>([\s\S]*?)<\/label>|<div class="field[^"]*"><span>([^<]*)<small>([^<]*)<\/small>|<div class="settings-group" data-feature="([^"]*)"|<input id="([\w-]+)" type="text"[^>]*>(?:<button id="([\w-]+)"[^>]*>([\s\S]*?)<\/button>)?/g;
    let field = null, groupFeature = '';
    const featureOf = a => ((a || '').match(/\bdata-feature="([^"]*)"/) || [])[1] || '';
    for (const mm of body.matchAll(re)) {
      const m = [mm[0], mm[2], ((mm[3] || '').match(/\bclass="([^"]*)"/) || [])[1], mm[4], mm[5], mm[6]];
      if (mm[7] !== undefined) { groupFeature = mm[7]; continue; }
      // (a text box in a field, and the button beside it: the randomizer's Seed and New seed, randomizerRow)
      if (mm[8] !== undefined) {
        if (!field) die(`${mm[8]}: a text box outside a field`);
        pane.rows.push({ id: mm[8], label: field.name, help: field.help, group, kind: 'text', feature: groupFeature,
                         button: mm[9] ? { id: mm[9], label: clean(mm[10]) } : null });
        continue;
      }
      if (mm[2] !== undefined) { group = clean(mm[2]); groupFeature = featureOf(mm[1]); continue; }
      if (m[4] !== undefined) { field = { name: clean(m[4]), help: clean(m[5]) }; continue; }
      const cls = m[2] || '', inner = m[3];
      const input = inner.match(/<(input|select)\s+id="([\w-]+)"([^>]*)>/);
      if (!input) continue;
      const id = input[2], attrs = input[3];
      const help = clean((inner.match(/<small[^>]*>([\s\S]*?)<\/small>/) || [])[1]);
      const strong = inner.match(/<strong>([\s\S]*?)<\/strong>/);
      let label = strong ? clean(strong[1]) : clean((inner.match(/<span>([\s\S]*?)(<small|<\/span>)/) || [])[1]);
      let rowHelp = help;
      if (!label && field) { label = `${field.name}: ${clean(inner)}`; rowHelp = field.help; }   // a bare label: the field's
      const row = { id, label, help: rowHelp, group, sub: /\bsub\b/.test(cls), feature: featureOf(mm[3]) || groupFeature };
      if (input[1] === 'select') {
        row.kind = 'select';
        // (an option may have other attributes before its value: <option id="battle-rules-gen3" value="3">, which
        // was missed, so the Switch had Gen 4 battle rules only, the user, 2026-12-09)
        row.options = [...inner.matchAll(/<option\b[^>]*?\bvalue="([^"]*)"[^>]*>([\s\S]*?)<\/option>/g)]
          .filter(o => !/\bhidden\b/.test(o[0].slice(0, o[0].indexOf('>')))).map(o => ({ value: o[1], label: clean(o[2]) }));
      } else if (/type="checkbox"/.test(attrs)) {
        row.kind = 'switch';
        row.options = [{ value: false, label: 'Off' }, { value: true, label: 'On' }];
      } else if (/type="range"/.test(attrs)) {
        row.kind = 'range';
        const num = k => Number((attrs.match(new RegExp(`${k}="([\\d.]+)"`)) || [])[1]);
        row.range = { min: num('min'), max: num('max'), step: num('step') || 1 };
      } else continue;
      pane.rows.push(row);
    }
  }
  return panes;
}

function heroColorHeader() {
  // (Rui and the motorcycle too: recoloured like the heroes, but never played as; herocolor.c sorts them as the PC does)
  const heroes = heroColors.HEROES.filter(hero => !hero.imported && hero.regions?.length);
  for (const hero of heroes) if (hero.playable === false && hero.regions.some(region => region.follows || region.strays || region.part))
    die(`${hero.id} has a region that follows, strays or is a part: herocolor.c doesn't do that yet`);
  // (switch.json heroColorLabels: a part named by what it repaints, where the PC's name says less; checked against the PC's parts)
  const labels = cfg.heroColorLabels || {};
  for (const [heroId, regions] of Object.entries(labels)) {
    const hero = heroes.find(each => each.id === heroId) || die(`switch.json heroColorLabels: no hero ${heroId} in hero-colors.js`);
    for (const id of Object.keys(regions)) if (!hero.regions.some(region => region.id === id)) die(`switch.json heroColorLabels: ${heroId} has no part ${id}`);
  }
  const labelOf = (hero, region) => (labels[hero.id] || {})[region.id] || region.label;
  const previewModel = (hero, game) => {
    const found = { ...hero, ...(hero[game] || {}) };
    const kind = found.stand ? 'stand' : 'battle';
    return found.drawn?.[kind] || (kind !== 'battle' && found[kind]) || found.battle || null;
  };
  // the hero's own standing model in each game (Wes's field model, Michael's), where walking and running are its clips (hero-colors.js modelFor, MOTIONS' field)
  const standModel = (hero, game) => {
    const found = { ...hero, ...(hero[game] || {}) };
    return found.drawn?.stand || found.stand || found.field || null;   // (a hero with no standing model walks and runs on its field model, at the same clips: hero-colors.js modelFor)
  };
  const modelText = model => model ? `{"${model.file}",${model.entry === undefined ? 0 : `0x${model.entry.toString(16)}`},${model.entry === undefined ? 0 : 1}}` : '{"",0,0}';
  const lines = [
    '#ifndef COLO_HERO_COLORS_DATA_H',
    '#define COLO_HERO_COLORS_DATA_H',
    '#include <stddef.h>',
    '#include <stdint.h>',
    'typedef struct { const char* file; uint32_t entry; int has_entry; } ColoHeroColorModel;',
    'typedef struct { const char* id; const char* label; const char* part; const uint8_t (*seeds)[3]; size_t nseeds; const uint8_t (*keep)[3]; size_t nkeep; int face, body, one_patch; const double (*at)[4]; size_t nat; } ColoHeroColorRegion;',
    // (story[0] Colosseum's, story[1] XD's: hero-story.js STORY_MODELS, the models whose textures the game repaints)
    'typedef struct { const char* file; uint32_t entry; int has_entry; const uint8_t* indices; size_t nindices; } ColoHeroStoryModel;',
    'typedef struct { const char* id; const char* label; unsigned games; const ColoHeroColorRegion* regions; size_t nregions; const uint8_t (*keep)[3]; size_t nkeep; ColoHeroColorModel preview_colosseum, preview_xd, stand_colosseum, stand_xd; const ColoHeroStoryModel* story[2]; size_t nstory[2]; int companion, vehicle; const uint8_t (*keep_body)[3]; size_t nkeep_body; uint64_t preview_textures; } ColoHeroColorHero;',
  ];
  const storyText = (h, game) => {
    const list = STORY_MODELS[game]?.[h.id] || [];
    if (!list.length) return { name: 'NULL', n: 0 };
    const name = `colo_hero_${ident(h.id)}_story_${game}`;
    list.forEach((m, i) => { if (m.textureIndices) lines.push(`static const uint8_t ${name}_${i}[] = {${m.textureIndices.join(',')}};`); });
    lines.push(`static const ColoHeroStoryModel ${name}[] = {${list.map((m, i) => `{"${m.file}",${m.entry === undefined ? 0 : `0x${m.entry.toString(16)}`},${m.entry === undefined ? 0 : 1},${m.textureIndices ? `${name}_${i},${m.textureIndices.length}` : 'NULL,0'}}`).join(',')}};`);
    return { name, n: list.length };
  };
  const ident = value => value.replace(/[^a-z0-9_]/gi, '_');
  const seedArray = (name, seeds) => {
    lines.push(`static const uint8_t ${name}[][3] = {${seeds.length ? seeds.map(rgb => `{${rgb.join(',')}}`).join(',') : '{0,0,0}'}};`);
    return seeds.length;
  };
  for (const hero of heroes) {
    const h = ident(hero.id);
    for (const region of hero.regions) {
      seedArray(`colo_hero_${h}_${ident(region.id)}_seeds`, region.seeds || []);
      seedArray(`colo_hero_${h}_${ident(region.id)}_keep`, region.keep || []);
    }
    seedArray(`colo_hero_${h}_keep`, hero.keep || []);
    seedArray(`colo_hero_${h}_keep_body`, hero.keepBody || hero.keep || []);
    for (const region of hero.regions) if (region.at)
      lines.push(`static const double colo_hero_${h}_${ident(region.id)}_at[][4] = {${region.at.map(e => `{${e.join(',')}}`).join(',')}};`);
    // (Colosseum's preview is XD's model too: Wes's battle .pkx, which moves and reads quickly, where Colosseum's own
    // choice was his field model in field_common.fsys, with no motions; every model XD's preview picks is on both discs)
    lines.push(`static const ColoHeroColorModel colo_hero_${h}_preview_colosseum = ${modelText(previewModel(hero, 'xd'))};`);
    lines.push(`static const ColoHeroColorModel colo_hero_${h}_preview_xd = ${modelText(previewModel(hero, 'xd'))};`);
    lines.push(`static const ColoHeroColorModel colo_hero_${h}_stand_colosseum = ${modelText(standModel(hero, 'colosseum'))};`);
    lines.push(`static const ColoHeroColorModel colo_hero_${h}_stand_xd = ${modelText(standModel(hero, 'xd'))};`);
    lines.push(`static const ColoHeroColorRegion colo_hero_${h}_regions[] = {`);
    for (const region of hero.regions) {
      const seeds = region.seeds || [];
      const keep = region.keep || [];
      lines.push(`  {"${region.id}","${labelOf(hero, region)}","${region.part || ''}",colo_hero_${h}_${ident(region.id)}_seeds,${seeds.length},colo_hero_${h}_${ident(region.id)}_keep,${keep.length},${region.face ? 1 : 0},${region.body === false ? 0 : 1},${region.onePatch ? 1 : 0},${region.at ? `colo_hero_${h}_${ident(region.id)}_at,${region.at.length}` : 'NULL,0'}},`);
    }
    lines.push('};');
  }
  const story = new Map(heroes.map(hero => [hero.id, [storyText(hero, 'colosseum'), storyText(hero, 'xd')]]));
  lines.push('static const ColoHeroColorHero colo_hero_colors[] = {');
  for (const hero of heroes) {
    const [sc, sx] = story.get(hero.id);
    const games = !hero.games ? 3 : hero.games.reduce((mask, game) => mask | (game === 'xd' ? 2 : 1), 0);
    lines.push(`  {"${hero.id}","${hero.label}",${games},colo_hero_${ident(hero.id)}_regions,${hero.regions.length},colo_hero_${ident(hero.id)}_keep,${(hero.keep || []).length},colo_hero_${ident(hero.id)}_preview_colosseum,colo_hero_${ident(hero.id)}_preview_xd,colo_hero_${ident(hero.id)}_stand_colosseum,colo_hero_${ident(hero.id)}_stand_xd,{${sc.name},${sx.name}},{${sc.n},${sx.n}},${hero.companion ? 1 : 0},${hero.vehicle ? 1 : 0},colo_hero_${ident(hero.id)}_keep_body,${(hero.keepBody || hero.keep || []).length},0x${(hero.previewTextures || []).reduce((mask, i) => mask | 1n << BigInt(i), 0n).toString(16)}ull},`);
  }
  const walk = heroColors.MOTIONS.find(motion => motion.id === 'walk').field, run = heroColors.MOTIONS.find(motion => motion.id === 'run').field;
  // (heroretarget.c: the models Wes's motions are moved from, raw as hero-look.js fromWes reads them (not the drawn ones), and each hero's battle model as drawn)
  const rawModel = (id, game, kind) => { const found = heroColors.heroIn(id, game); return found ? found[kind] || null : null; };
  const drawnBattle = (hero, game) => { const found = heroColors.heroIn(hero.id, game); return found ? found.drawn?.battle || found.battle || null : null; };
  const sources = ['colosseum', 'xd'].map(game => modelText(rawModel(heroColors.fieldHero(game), game, 'stand')));
  lines.push('};', `static const ColoHeroColorModel colo_hero_source_stand[2] = {${sources.join(',')}};   /* [game]: the field hero's standing model (Wes's, Michael's) walking and running are moved from */`,
    `static const ColoHeroColorModel colo_hero_battle[][2] = {${heroes.map(hero => `{${['colosseum', 'xd'].map(game => modelText(drawnBattle(hero, game))).join(',')}}`).join(',')}};   /* [hero][game]: the battle model, as drawn */`,
    `static const int colo_hero_field_clip[2][2] = {{${walk.colosseum},${run.colosseum}},{${walk.xd},${run.xd}}};   /* [game][walk, run]: the clips of a standing model (hero-colors.js MOTIONS) */`,
    `#define COLO_HERO_COLOR_HERO_COUNT ${heroes.length}`,
    `#define COLO_HERO_COLOR_MAX_REGIONS ${Math.max(...heroes.map(hero => hero.regions.length))}`, '#endif', '');
  return lines.join('\n');
}

// ---------------------------------------------------------------- what the pinned game reads
function gameVariables() {
  const vars = new Set();
  if (!fs.existsSync(GAME)) die(`no game checkout at ${GAME}: run ./setup.sh fetch first`);
  const walk = dir => {
    for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
      if (e.name === '.git' || e.name === 'build' || e.name === 'node_modules' || e.name === 'switch') continue;
      const p = path.join(dir, e.name);
      if (e.isDirectory()) walk(p);
      else if (/\.(c|cc|cpp|h|hpp|inc|py|patch)$/.test(e.name))
        for (const m of fs.readFileSync(p, 'latin1').matchAll(/"((?:COLO|SMS)_[A-Z0-9_]+)/g)) vars.add(m[1]);
    }
  };
  walk(GAME);
  walk(path.join(PORTDIR, 'src'));
  walk(path.join(PORTDIR, 'port-patches'));
  walk(path.join(PORTDIR, 'decomp-patches'));
  return vars;
}

// ---------------------------------------------------------------- choices and what they set
const DISC = '/disc.iso', ROOT = '/game';
function envOf(settings) {
  const env = port.buildEnvironment(settings, DISC, ROOT, { game: GAME_ID });
  return Object.fromEntries(Object.entries(env).filter(([k]) => /^(COLO|SMS)_/.test(k) && k !== 'COLO_DISC'));
}
const normalize = s => port.normalizeSettings(s, 'linux', 'x64');

function rangeLabel(id, v) {
  const f = cfg.rangeFormat[id] || '{v}';
  const [fmt, ...special] = f.split('|');
  for (const s of special) { const [k, l] = s.split('='); if (Number(k) === v) return l; }
  return fmt.replace('{v1}', v.toFixed(1)).replace('{v}', String(v));
}

// The randomizer: one variable, COLO_RANDOMIZER=SEED:OPTIONS:GENERATIONS (src/randomizer.js environmentValue), from the
// randomizer row, a seed and its option rows together, which launcher.c puts together at Play (lnc_rand). An option row
// is there when the pinned game knows its bit (host/randomizer.c's OPT_*) and the Switch can give it what it needs:
// Pokémon packs' own Pokémon and the later generations are made on a PC from the disc (sd-extras.js).
const RZ = require(path.join(SRC, 'randomizer.js'));
const randBits = [];
function randomizerRow(r, base, read) {
  if (r.id === 'randomizer') {
    if (!read.has('COLO_RANDOMIZER')) return 'the pinned game does not read COLO_RANDOMIZER';
    return { kind: 'switch', launcherOnly: false, keys: ['COLO_RANDOMIZER'], opts: [
      { value: 'false', raw: false, label: 'Off', env: '' }, { value: 'true', raw: true, label: 'On', env: 'COLO_RANDOMIZER=@RANDOMIZER@' }] };
  }
  // the seed (launcher.txt randomizerSeed, launcher.c rand_seed): shown, typed with the keyboard (LK_TEXT), and the
  // button beside it (New seed, LK_BUTTON) makes a new one; switch.json textRows adds what the Switch says to them
  if (r.id === 'randomizerSeed') {
    if (!read.has('COLO_RANDOMIZER')) return 'the pinned game does not read COLO_RANDOMIZER';
    return { kind: 'text', launcherOnly: true, keys: [], opts: [{ value: '', raw: '', label: '', env: '' }] };
  }
  // the item boxes: a choice, each value of it a bit of its own (randomizer.js ITEM_TIERS; main.js randomizerItems says the game has them)
  if (r.id === 'randomizerItemGeneration') {
    if (!gameFlags().randomizerItems) return 'the pinned game does not know it';
    const run = value => RZ.plannedRun({ randomizer: true, randomizerSeed: '1', randomizerItemGeneration: value }, { itemBoxes: true });
    for (const o of r.options) if (Number(o.value)) randBits.push({ id: r.id, bit: run(o.value).options, gen: 0, value: String(o.value) });
    return { kind: 'select', launcherOnly: true, keys: [], opts: r.options.map(o => ({ value: String(o.value), label: o.label, env: '' })) };
  }
  const opt = RZ.OPTIONS[r.id], gen = RZ.GENERATIONS[r.id];
  if (opt === undefined && gen === undefined) return undefined;   // not one of the randomizer's
  const src = fs.existsSync(path.join(GAME, 'host', 'randomizer.c')) ? fs.readFileSync(path.join(GAME, 'host', 'randomizer.c'), 'utf8') : '';
  const known = new Set([...src.matchAll(/\bOPT_\w+ = (\d+)/g)].map(m => Number(m[1])));
  if (opt !== undefined && !known.has(opt)) return 'the pinned game does not know it';
  // the later ones: with their generation's Pokémon (sd-extras.js makes them on a PC), when the game takes later
  // generations; gen: the generation whose Pokémon row it needs (the fifth's are the sixth's row's: randomizer.js GEN56)
  if (gen !== undefined && gen > 4 && !src.includes('randomizer: later generations')) return 'the pinned game takes no later generations';
  // (similar strength brings its choice's spread with it where the game knows it: randomizer.js plannedRun, main.js randomizerCapabilities)
  const flags = gameFlags(), similar = r.id === 'randomizerSimilar' && RZ.plannedRun({ randomizer: true, randomizerSeed: '1', ...Object.fromEntries(Object.keys(RZ.OPTIONS).map(k => [k, true])) },
    { spread: Boolean(flags.randomizerSpread), fullBand: Boolean(flags.randomizerFullBand) }).options & (RZ.SPREAD | RZ.FULL_BAND);
  randBits.push({ id: r.id, bit: (opt ?? gen) | similar, gen: gen === undefined ? 0 : gen === RZ.GENERATIONS.randomizerGen4 ? 4 : gen === RZ.GENERATIONS.randomizerGen7 ? 7 : gen > 4 ? 6 : 1 });
  return { kind: 'switch', launcherOnly: true, keys: [], opts: [
    { value: 'false', raw: false, label: 'Off', env: '' }, { value: 'true', raw: true, label: 'On', env: '' }] };
}

// What the launcher makes on a PC from the disc and the Switch reads from the SD card (sd-extras.js puts it there):
// a language pack (COLO_LANGUAGE: the pack's folder) and the later generations' file for the battle rules, the later
// generations' Pokémon and the Gen 6 types chosen (COLO_POKEMON_PACKS). launcher.c finds them at Play (@LANGUAGE@,
// generations_file).
const LP = require(path.join(SRC, 'language-packs.js'));
// Button prompts: the launcher draws one strip of icons per style (src/prompts.js drawStrip) for the game
// (SMS_BUTTON_PROMPT_DIR). On the Switch launcher.c draws them, from what prompts.js would draw (promptIcons, with the
// Switch's own button layout: games/bindings.txt); the keyboard's needs a keyboard.
const PR = require(path.join(SRC, 'prompts.js'));
const PROMPT_STYLES = PR.DRAWN.filter(s => s !== 'keyboard');
function switchPadBindings() {
  const out = {};
  const file = path.join(PORTDIR, 'bindings.txt');
  for (const line of fs.readFileSync(file, 'utf8').split('\n')) {   // (its # lines are the defaults; a line without one wins)
    const m = line.match(/^(#?)\s*([A-Z_]+)\s*=\s*((?:PAD_[A-Z_]+(?:\+PAD_[A-Z_]+)*\s*)+)$/);
    if (!m) continue;
    if (m[1] && out[m[2]]) continue;   // (the first # line is the default; later ones are examples)
    out[m[2]] = Object.assign(m[3].trim().split(/\s+/), { own: !m[1] });
  }
  return out;
}
function promptIcons() {
  const pads = switchPadBindings();
  // the Switch's SDL names buttons by their place (an Xbox pad's: PAD_A is the bottom one), and prompts.js names a
  // Nintendo controller's by their letters: the bottom one is B
  const LETTER = { A: 'B', B: 'A', X: 'Y', Y: 'X' };
  return PROMPT_STYLES.map(style => ({ style, cells: PR.icons(style, null, pads, {}).map(it =>
    style === 'nintendo' && it.kind === 'face' && LETTER[it.text] ? { ...it, text: LETTER[it.text] } : it) }));
}

function sdRow(r, read) {
  if (r.id === 'buttonPrompts' || r.id === 'promptPad') {
    if (!read.has('SMS_BUTTON_PROMPTS')) return 'the pinned game does not read SMS_BUTTON_PROMPTS';
    const list = r.id === 'buttonPrompts' ? PR.STYLES.filter(s => s.id !== 'keyboard') : PR.PAD_STYLES;
    const key = r.id === 'buttonPrompts' ? 'SMS_BUTTON_PROMPTS' : 'SMS_BUTTON_PROMPT_PAD';
    return { kind: 'select', launcherOnly: false, keys: [key], opts: list.map(o => ({ value: o.id, label: o.label, env: `${key}=${o.id}` })) };
  }
  if (r.id === 'language') {
    if (!read.has('COLO_LANGUAGE')) return 'the pinned game does not read COLO_LANGUAGE';
    return { kind: 'select', launcherOnly: false, keys: ['COLO_LANGUAGE'], opts: [{ value: 'en', label: 'English', env: '' },
      ...LP.CATALOG.packs.map(p => ({ value: p.code, label: p.name, env: 'COLO_LANGUAGE=@LANGUAGE@' }))] };
  }
  // (the Move Relearner, Colosseum's: the launcher puts it in the game's file of Pokémon, as later generations, main.js
  // preparePokemonPacks; launcher.c picks the file with it, generations_file)
  if (r.id === 'battleRules' || /^generation\dPokemon$/.test(r.id) || r.id === 'fairyType' || r.id === 'moveRelearner') {
    if (!read.has('COLO_POKEMON_PACKS')) return 'the pinned game does not read COLO_POKEMON_PACKS';
    const opts = r.kind === 'select' ? r.options.map(o => ({ value: String(o.value), label: o.label, env: '' }))
      : [{ value: 'false', label: 'Off', env: '' }, { value: 'true', label: 'On', env: '' }];
    return { kind: r.kind === 'select' ? 'select' : 'switch', launcherOnly: true, keys: [], opts };
  }
  // (whose models the Pokémon have: launcher.c looks_files gives the game their files. A doll in place of models that are
  // there is no choice here: the file with the 3DS models has them in it)
  if (r.id === 'ownModels' || r.id === 'gen4Models') {
    if (!read.has('COLO_POKEMON_LOOKS')) return 'the pinned game does not read COLO_POKEMON_LOOKS';
    return { kind: 'select', launcherOnly: true, keys: [], opts: r.options.filter(o => o.value !== 'substitute').map(o => ({ value: o.value, label: o.label, env: '' })) };
  }
  return undefined;
}

// Rows that only matter with another one on (renderer.js renderDependents, where the launcher dims them): row id ->
// { parent, on(value) }, on(value) true for the parent's values (as strings) that enable the row. Such a row is judged
// with its parent on, and launcher.c writes it only then (and greys it out otherwise), as the launcher dims it.
function dependents() {
  const body = (rendererJs.match(/function renderDependents\([^)]*\) \{[\s\S]*?\n\}\n/) || die('no renderDependents in renderer.js'))[0];
  const deps = {};
  const re = /(?:\$\('(\w+)'\)|for \(const id of \[([^\]]*)\]\) \$\(id\))\.disabled = busy \|\| (!?)\$\('(\w+)'\)\.(?:(checked)|value (===|!==) '([^']*)');/g;
  for (const m of body.matchAll(re)) {
    const ids = m[1] ? [m[1]] : [...m[2].matchAll(/'(\w+)'/g)].map(x => x[1]);
    const neg = m[3] === '!', parent = m[4], v = m[7];
    // (disabled when the condition holds: enabled for the parent's other values)
    const on = m[5] ? (x => x === (neg ? 'true' : 'false')) : m[6] === '===' ? (x => x !== v) : (x => x === v);
    for (const id of ids) deps[id] = { parent, on };
  }
  if (!deps.expAllShare) die('renderDependents: expAllShare\'s dependency not found (its form changed?)');
  return deps;
}

function build() {
  const read = gameVariables();
  const deps = dependents();
  const htmlRows = Object.fromEntries(settingsPanes().flatMap(p => p.rows).map(r => [r.id, r]));
  const allPanes = layoutPanes();
  const base = normalize({ ...cfg.defaults, resolution: undefined });
  const panes = cfg.panes.map(id => allPanes.find(p => p.id === id)).filter(Boolean);
  const tabs = [], rows = [], left = [];
  for (const pane of panes) {
    const tab = { name: pane.name, rows: [] };
    for (const r of pane.rows) {
      if (!(r.id in base)) continue;                                   // not a saved setting (pickers, folders)
      if (cfg.hidden[r.id]) { left.push(`${r.id} (${cfg.hidden[r.id]})`); continue; }
      if (r.feature && !GAMES.supports(GAME_ID, r.feature)) { left.push(`${r.id} (${GAME_ID} has no ${r.feature})`); continue; }
      const rz = sdRow(r, read) ?? randomizerRow(r, base, read);
      if (typeof rz === 'string') { left.push(`${r.id} (${rz})`); continue; }
      if (!rz && r.kind === 'text') { left.push(`${r.id} (a text box the Switch has no use for yet)`); continue; }
      if (rz) {
        const later = /^generation(\d)Pokemon$/.exec(r.id);
        const dv = later ? String((base.generationPokemon || []).includes(Number(later[1]))) : String(cfg.defaults[r.id] ?? base[r.id]);
        const d = rz.opts.findIndex(o => o.value === dv);
        if (rz.kind === 'text') {
          const more = (cfg.textRows || {})[r.id] || die(`${r.id}: a text box with no switch.json textRows entry`);
          const plus = (h, after) => after ? (h ? `${h} ${after}` : after) : h;
          tab.rows.push({ id: r.id, label: r.label, help: plus(r.help, more.helpAfter), group: r.group, kind: 'text', opts: rz.opts, def: 0, launcherOnly: true, keys: [] });
          if (r.button) tab.rows.push({ id: r.button.id, label: r.button.label, help: plus('', more.buttonHelp), group: r.group, kind: 'button', opts: rz.opts, def: 0, launcherOnly: true, keys: [] });
          continue;
        }
        tab.rows.push({ id: r.id, label: r.label, help: cfg.sdHelp[r.id] || r.help, group: r.group, kind: rz.kind, opts: rz.opts, def: d < 0 ? 0 : d, launcherOnly: rz.launcherOnly, keys: rz.keys });
        continue;
      }
      let options = r.kind === 'range' ? [] : r.options.slice();
      if (r.kind === 'range')
        for (let v = r.range.min; v <= r.range.max + 1e-9; v = Math.round((v + r.range.step) * 1000) / 1000)
          options.push({ value: v, label: rangeLabel(r.id, v) });
      if (r.kind === 'select') options = options.map(o => ({ ...o, value: /^\d+$/.test(o.value) && typeof base[r.id] === 'number' ? Number(o.value) : o.value }));
      // choices the Switch can't offer (switch.json dropOptions: 120 fps, past the screen's 60)
      if (cfg.dropOptions?.[r.id]) options = options.filter(o => !cfg.dropOptions[r.id].includes(String(o.value)));
      // what each choice sets: the variables that differ between them, from the launcher's own buildEnvironment
      // (a row that only matters with another on: judged with that one on, at its first value that enables it)
      const dep = deps[r.id];
      let rbase = base;
      if (dep) {
        const p = htmlRows[dep.parent];
        const pv = p && (p.options || []).find(o => dep.on(String(o.value)));
        if (pv) rbase = normalize({ ...base, [dep.parent]: /^\d+$/.test(pv.value) && typeof base[dep.parent] === 'number' ? Number(pv.value) : pv.value });
      }
      let envs = options.map(o => envOf(normalize({ ...rbase, [r.id]: o.value })));
      // (a variable the launcher sets elsewhere than in port.js buildEnvironment, switch.json rowEnv: the GBA's sound and
      // power, which main.js takes from gba.js environment)
      const rowEnv = (cfg.rowEnv || {})[r.id];
      if (rowEnv) envs = options.map(o => ({ [rowEnv.key]: rowEnv.values ? rowEnv.values[String(o.value)] : String(o.value) }));
      const keys = [...new Set(envs.flatMap(e => Object.keys(e)))].filter(k => envs.some(e => e[k] !== envs[0][k]));
      const launcherOnly = cfg.launcherOnly.includes(r.id);
      if (!launcherOnly && !keys.length) { left.push(`${r.id} (sets nothing for the game)`); continue; }
      if (!launcherOnly && !keys.some(k => read.has(k))) { left.push(`${r.id} (the pinned game does not read ${keys.join(', ')})`); continue; }
      // (a variable the launcher leaves unset is left to the game's default; the launcher's folders are the SD card's)
      const onSwitch = v => { const t = String(v).split(ROOT + '/mods/').join(cfg.roots[GAME_ID] + '/'); if (t.includes(ROOT)) die(`${r.id}: a path ${t}`); return t; };
      const opts = options.map((o, i) => ({ value: String(o.value), raw: o.value, label: o.label,
        env: keys.filter(k => envs[i][k] !== undefined).map(k => `${k}=${onSwitch(envs[i][k])}`).join('\n') }));
      for (const extra of (cfg.extraOptions[r.id] || []))
        opts[extra.first ? 'unshift' : 'push']({ value: String(extra.value), label: extra.label, env: extra.env || '' });
      const def = String(cfg.defaults[r.id] ?? base[r.id]);
      let d = opts.findIndex(o => o.value === def);
      if (d < 0) die(`${r.id}: the default ${def} is not one of its options`);
      tab.rows.push({ id: r.id, label: r.label, help: r.help, group: r.group, kind: r.kind, opts, def: d, launcherOnly, keys, depOn: dep });
    }
    for (const s of (cfg.switchRows[pane.id] || [])) {
      // (a row that picks a file from a folder on the SD card, as the PC launcher's Choose file: launcher.c lists the folder
      // at start and when the tab opens, and sets the variable to the chosen file's path)
      if (s.files) {
        if (!read.has(s.files.need)) { left.push(`${s.id} (the pinned game does not read ${s.files.need})`); continue; }
        s.options = [{ value: '', label: s.files.none, env: `@FILES:${s.files.dir}:${s.files.exts.join(',')}:${s.files.key}:${s.files.check}@` }];
        s.default = '';
      }
      if (s.pc) Object.assign(s, pcSelect(s.pc, s.helpAfter));
      // (an option only one game has: games; a row under the launcher's own heading, after or before one of its rows: group, after, before)
      const opts = s.options.filter(o => !o.games || o.games.includes(GAME_ID)).map(o => ({ value: o.value, label: o.label, env: o.env }));
      const row = { id: s.id, label: s.label, help: s.help, group: s.group || 'Nintendo Switch', kind: 'select', opts, def: opts.findIndex(o => o.value === (s.defaults && s.defaults[GAME_ID] != null ? s.defaults[GAME_ID] : s.default)), launcherOnly: false };   // (a game's own default: defaults.<game>)
      if (row.def < 0) die(`${s.id}: its default is not one of its options`);
      const at = s.after ? tab.rows.findIndex(r => r.id === s.after) : -1;
      if (s.after && at < 0) die(`${s.id}: no row ${s.after} on ${pane.id} to go after`);
      const bt = s.before ? tab.rows.findIndex(r => r.id === s.before) : -1;
      if (s.before && bt < 0) die(`${s.id}: no row ${s.before} on ${pane.id} to go before`);
      if (s.files) row.keys = [s.files.key];
      // (greyed out unless another row has this value: enabledWhen { row: value }, as renderDependents does for the PC's)
      for (const [parent, value] of Object.entries(s.enabledWhen || {})) Object.assign(row, { keys: [], depOn: { parent, on: v => v === value } });
      if (at >= 0) tab.rows.splice(at + 1, 0, row); else if (bt >= 0) tab.rows.splice(bt, 0, row); else tab.rows.push(row);
    }
    // The randomizer's Your save (index.html's randomizer-save: its two buttons), after its rows: applying the settings to the
    // save as a text row, whose value launcher.c says (Apply, Update or Remove, as renderer.js), and the spoilers' button.
    const seedRow = tab.rows.find(r => r.id === 'randomizerSeed');
    if (seedRow) {
      const label = (html.match(/class="field randomizer-save"><span>([^<]*)</) || [])[1], spoilers = byId('randomizer-spoilers', 'button');
      if (!label || !byId('randomizer-apply', 'button') || !spoilers) die('index.html has no randomizer-save field with its buttons any more');
      let at = 0;
      for (const [k, r] of tab.rows.entries()) if (r.group === seedRow.group) at = k + 1;
      const row = (id, text, kind) => ({ id, label: text, help: (cfg.textRows[id] || {}).help || '', group: seedRow.group, kind, opts: seedRow.opts, def: 0, launcherOnly: true, keys: [] });
      tab.rows.splice(at, 0, row('randomizer-apply', clean(label), 'text'), row('randomizer-spoilers', spoilers, 'button'));
    }
    // the tab tuned for the Switch: each setting held at its Switch value, until the override row (first) is on
    const L = cfg.locked;
    if (L && L.pane === pane.id && tab.rows.length) {
      for (const r of tab.rows) {
        if (r.launcherOnly || (L.free || []).includes(r.id)) continue;   // (a row of the tab the player sets freely)
        const want = String(L.values[r.id] ?? r.opts[r.def].value);
        r.lock = r.opts.findIndex(o => o.value === want);
        if (r.lock < 0) die(`${r.id}: its Switch value ${want} is not one of its options`);
      }
      const o = L.override;
      tab.rows.unshift({ id: o.id, label: o.label, help: o.help, group: o.group, kind: 'switch', launcherOnly: true, keys: [], def: 0,
        opts: [{ value: 'false', raw: false, label: 'Off', env: '' }, { value: 'true', raw: true, label: 'On', env: '' }] });
    }
    if (tab.rows.length) tabs.push(tab);
  }
  // A variable two settings set (Skip battle animations and the battle speed both set COLO_BATTLE_SPEED): the setting
  // that wins in buildEnvironment (skip, over any speed) is written last, and only where it is not at its default.
  // A dependency on a row the Switch leaves out: the row is free if the launcher's default enables it, else left out too.
  for (const t of tabs) t.rows = t.rows.filter(r => {
    if (!r.depOn || tabs.some(u => u.rows.some(x => x.id === r.depOn.parent))) return true;
    if (r.depOn.on(String(base[r.depOn.parent]))) { delete r.depOn; return true; }
    left.push(`${r.id} (it needs ${r.depOn.parent}, which the Switch leaves out)`);
    return false;
  });
  const all = tabs.flatMap(t => t.rows);
  for (const r of all) if (r.depOn) {
    r.dep = all.findIndex(x => x.id === r.depOn.parent);
    const p = all[r.dep];
    if (p.opts.length > 31) die(`${p.id}: too many options for a dependency mask`);
    r.depMask = p.opts.reduce((m, o, k) => r.depOn.on(String(o.value)) ? m | (1 << k) : m, 0);
    if (!r.depMask) die(`${r.id}: none of ${p.id}'s options enables it`);
  }
  const baseEnv = envOf(base), count = {};
  for (const r of all) for (const k of r.keys || []) count[k] = (count[k] || 0) + 1;
  const valueIn = (env, k) => { const l = env.split('\n').find(x => x.startsWith(k + '=')); return l === undefined ? undefined : l.slice(k.length + 1); };
  // A variable of fields several rows set, each its own (COLO_DIFFICULTY: LEVELS:EVOLVE:TEAM:SHADOWS:PARTY:SETS): each
  // option writes only the fields it changes from its row's default ('*' for the others), and launcher.c puts the
  // rows' fields together into one line (0 where none says).
  const fieldsOf = v => v === undefined ? null : v.split(':');
  const merged = Object.keys(count).filter(k => count[k] > 1).filter(k => {
    const vals = all.flatMap(r => (r.keys || []).includes(k) ? r.opts.map(o => valueIn(o.env, k)).filter(v => v !== undefined) : []);
    return vals.length && vals.every(v => v.split(':').length > 1 && v.split(':').length === vals[0].split(':').length && !v.includes('*'));
  });
  for (const k of merged) for (const r of all) if ((r.keys || []).includes(k)) {
    const width = r.opts.map(o => fieldsOf(valueIn(o.env, k))).find(Boolean).length;
    const ref = fieldsOf(valueIn(r.opts[r.def].env, k)) || Array(width).fill('0');
    for (const o of r.opts) {
      const f = fieldsOf(valueIn(o.env, k));
      const mine = f && f.map((x, i) => x === ref[i] ? '*' : x);
      o.env = o.env.split('\n').filter(l => !l.startsWith(k + '='))
        .concat(mine && mine.some(x => x !== '*') ? [`${k}=${mine.join(':')}`] : []).filter(Boolean).join('\n');
    }
  }
  const shared = Object.keys(count).filter(k => count[k] > 1 && !merged.includes(k));
  const beats = (a, b) => shared.filter(k => a.keys.includes(k) && b.keys.includes(k)).every(k =>
    a.opts.every(oa => valueIn(oa.env, k) === String(baseEnv[k]) ||
      b.opts.every(ob => String(envOf(normalize({ ...base, [b.id]: ob.raw, [a.id]: oa.raw }))[k]) === valueIn(oa.env, k))));
  const order = all.map((_, i) => i), winner = new Set();
  for (let n = 0; n < order.length; n++) for (let i = 0; i + 1 < order.length; i++) {
    const a = all[order[i]], b = all[order[i + 1]];
    if (!(a.keys && b.keys && a.keys.some(k => shared.includes(k) && b.keys.includes(k)))) continue;
    if (beats(a, b) && !beats(b, a)) { [order[i], order[i + 1]] = [order[i + 1], order[i]]; winner.add(a); }
    else if (beats(b, a) && !beats(a, b)) winner.add(b);
  }
  for (const r of winner) for (const o of r.opts)
    o.env = o.env.split('\n').filter(l => { const k = l.split('=')[0]; return !(shared.includes(k) && valueIn(o.env, k) === String(baseEnv[k])); }).join('\n');
  // a row that sets what its parent sets (Exp All's share, Exp All's COLO_EXP_ALL) is written after it, so it wins
  for (const [i, r] of all.entries()) if (r.depOn && r.keys.some(k => shared.includes(k) && all[r.dep].keys.includes(k))) {
    const at = order.indexOf(i), pat = order.indexOf(r.dep);
    if (at < pat) { order.splice(at, 1); order.splice(order.indexOf(r.dep) + 1, 0, i); }
  }
  return { tabs, left, read, order };
}

// ---------------------------------------------------------------- pictures (PNG, decoded here: no image library on the console)
function readPng(file) {
  const b = fs.readFileSync(file);
  let w = 0, h = 0, type = 0, depth = 0, idat = [];
  for (let o = 8; o < b.length;) {
    const len = b.readUInt32BE(o), t = b.toString('latin1', o + 4, o + 8), d = b.subarray(o + 8, o + 8 + len);
    if (t === 'IHDR') { w = d.readUInt32BE(0); h = d.readUInt32BE(4); depth = d[8]; type = d[9]; if (d[12]) die(`${file}: interlaced`); }
    else if (t === 'IDAT') idat.push(d);
    o += 12 + len;
  }
  if (depth !== 8 || (type !== 2 && type !== 6)) die(`${file}: only 8-bit RGB or RGBA`);
  const bpp = type === 6 ? 4 : 3, raw = zlib.inflateSync(Buffer.concat(idat)), stride = w * bpp;
  const px = Buffer.alloc(w * h * 4);
  const prev = Buffer.alloc(stride), cur = Buffer.alloc(stride);
  for (let y = 0; y < h; y++) {
    const f = raw[y * (stride + 1)], line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));
    for (let x = 0; x < stride; x++) {
      const a = x >= bpp ? cur[x - bpp] : 0, up = prev[x], c = x >= bpp ? prev[x - bpp] : 0;
      let v = line[x];
      if (f === 1) v += a; else if (f === 2) v += up; else if (f === 3) v += (a + up) >> 1;
      else if (f === 4) { const p = a + up - c, pa = Math.abs(p - a), pb = Math.abs(p - up), pc = Math.abs(p - c); v += pa <= pb && pa <= pc ? a : pb <= pc ? up : c; }
      cur[x] = v & 255;
    }
    for (let x = 0; x < w; x++) {
      px[(y * w + x) * 4] = cur[x * bpp]; px[(y * w + x) * 4 + 1] = cur[x * bpp + 1]; px[(y * w + x) * 4 + 2] = cur[x * bpp + 2];
      px[(y * w + x) * 4 + 3] = bpp === 4 ? cur[x * bpp + 3] : 255;
    }
    cur.copy(prev);
  }
  return { w, h, px };
}

// box-filtered down to w x h (the picture is only ever shown smaller than it is)
function scaled(img, w, h) {
  const out = Buffer.alloc(w * h * 4);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const x0 = Math.floor(x * img.w / w), x1 = Math.max(x0 + 1, Math.floor((x + 1) * img.w / w));
    const y0 = Math.floor(y * img.h / h), y1 = Math.max(y0 + 1, Math.floor((y + 1) * img.h / h));
    const s = [0, 0, 0, 0]; let n = 0;
    for (let yy = y0; yy < y1; yy++) for (let xx = x0; xx < x1; xx++) { const i = (yy * img.w + xx) * 4; for (let c = 0; c < 4; c++) s[c] += img.px[i + c]; n++; }
    for (let c = 0; c < 4; c++) out[(y * w + x) * 4 + c] = Math.round(s[c] / n);
  }
  return { w, h, px: out };
}

// A PNG of 8-bit RGB, every line filter 0 (none): what the Jukebox's reader takes (jukeboxpage.h jb_png)
function writePng(img) {
  const raw = Buffer.alloc((img.w * 3 + 1) * img.h);
  for (let y = 0; y < img.h; y++) for (let x = 0; x < img.w; x++)
    for (let c = 0; c < 3; c++) raw[y * (img.w * 3 + 1) + 1 + x * 3 + c] = img.px[(y * img.w + x) * 4 + c];
  const chunk = (type, data) => {
    const head = Buffer.alloc(8); head.writeUInt32BE(data.length, 0); head.write(type, 4, 'latin1');
    const crc = Buffer.alloc(4); crc.writeUInt32BE(zlib.crc32(Buffer.concat([head.subarray(4), data])) >>> 0, 0);
    return Buffer.concat([head, data, crc]);
  };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(img.w, 0); ihdr.writeUInt32BE(img.h, 4); ihdr[8] = 8; ihdr[9] = 2;
  return Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}

// The Jukebox's two game tiles (352x96 on the 1280x720 screen, kept at 2x for docked): bands of the launcher's own
// backdrops, written to the SD folder (orre-launcher/art/), not into the NRO. y: the band's top in the 1672x941 painting
// (Colosseum: the locomotive's body and stacks; XD: the Libra's name, its funnels and the moon).
function tileArt() {
  const W = 704, H = 192;
  const files = [['colosseum', 'launcher-bg.png', 210], ['xd', 'xd-launcher-bg.png', 64]].map(([id, name, top]) => {
    const img = readPng(path.join(SRC, 'assets', name));
    const bh = Math.round(img.w * H / W), y0 = Math.min(Math.max(0, top), img.h - bh);
    const band = { w: img.w, h: bh, px: img.px.subarray(y0 * img.w * 4, (y0 + bh) * img.w * 4) };
    return [`${id}-tile.png`, writePng(scaled(band, W, H))];
  });
  const po = path.dirname(path.dirname(SP));
  const dirs = [path.join(SP, 'sd-card', 'switch', 'orre-launcher', 'art')];
  for (const root of [path.join(po, 'switch-sd', 'switch', 'orre-launcher'), path.join(os.homedir(), '.local', 'share', 'citron', 'sdmc', 'switch', 'orre-launcher')])
    if (fs.existsSync(root)) dirs.push(path.join(root, 'art'));
  for (const dir of dirs) {
    fs.mkdirSync(dir, { recursive: true });
    for (const [name, data] of files) {
      const file = path.join(dir, name);
      if (!fs.existsSync(file) || !fs.readFileSync(file).equals(data)) fs.writeFileSync(file, data);
    }
  }
  console.log(`gen.js: Jukebox tiles (${W}x${H}) in ${dirs.join(', ')}`);
}

// ---------------------------------------------------------------- C
const used = new Set([0x2605, 0x2606, 0x2640, 0x2642, 0x25B6, 0x2190, 0x2192, 0x2191, 0x2193, 0x2713, 0x00B7,
  0x25B8, 0x25BE, 0x203A, 0x20BD, 0x2014, 0x2026]);   /* (the screen's own signs; ▸ ▾ › ₽ — …: the Story editor's, storypage.h) */
const q = s => { for (const ch of String(s)) if (ch.codePointAt(0) > 255) used.add(ch.codePointAt(0)); return qq(s); };
const qq = s => '"' + String(s).replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, '\\n')
  .replace(/[^\x20-\x7e]/g, ch => [...Buffer.from(ch, 'utf8')].map(b => '\\' + b.toString(8).padStart(3, '0')).join('')) + '"';
const rgb = h => '0x' + h.replace('#', '').toLowerCase();

function main() {
  const { tabs, left, order } = build();
  fs.mkdirSync(OUT, { recursive: true });

  // (the launcher mark and Play backgrounds are its own assets; only the games' logos are read from the player's disc)
  const mark = scaled(readPng(path.join(SRC, 'assets', 'brand-mark.png')), 96, 96);
  const backdrops = [
    ['colosseum', 'launcher-bg.png'],
    ['xd', 'xd-launcher-bg.png'],
  ].map(([id, name]) => {
    const image = readPng(path.join(SRC, 'assets', name));
    const compressed = zlib.deflateSync(image.px, { level: 9 });
    const file = path.join(OUT, `launcher-bg-${id}.z`);
    fs.writeFileSync(file, compressed);
    return { id, image, compressed, file };
  });
  fs.rmSync(path.join(OUT, 'launcher-bg.rgba'), { force: true });
  fs.writeFileSync(path.join(OUT, 'brand-mark.rgba'), mark.px);
  tileArt();
  fs.writeFileSync(path.join(OUT, 'launcher_tables.h'), require('./tables.js')(SRC));   // (teambuild.c's lists from formats.js and crossplay.js)
  const hash = require('node:crypto').createHash('sha1').update(mark.px).digest('hex').slice(0, 12);

  const c = [];
  c.push('/* generated by switch-port/launcher/gen.js from the launcher (src/index.html, src/port.js, package.json,');
  c.push(' * src/assets) and switch-port/launcher/switch.json: do not edit, change those instead */');
  c.push('#ifdef __SWITCH__', '#include "launcher.h"', '');
  for (const t of tabs) t.rows.forEach(r => { r.sym = 'o_' + r.id.replace(/\W/g, '_'); });
  for (const t of tabs) for (const r of t.rows)
    c.push(`static const LOpt ${r.sym}[] = {\n` + r.opts.map(o => `    {${q(o.value)}, ${q(o.label)}, ${q(o.env)}},`).join('\n') + '\n};');
  c.push('const LRow lnc_rows[] = {');
  for (const t of tabs) for (const r of t.rows)
    c.push(`    {${q(r.id)}, ${q(r.label)}, ${q(r.help)}, ${q(r.group)}, ${{ switch: 'LK_SWITCH', select: 'LK_SELECT', range: 'LK_RANGE', text: 'LK_TEXT', button: 'LK_BUTTON' }[r.kind]}, ${r.launcherOnly ? 1 : 0}, ${r.opts.length}, ${r.def}, ${r.lock ?? -1}, ${r.sym}, ${r.dep ?? -1}, ${r.depMask ?? 0}u},`);
  c.push('};');
  let first = 0;
  c.push('const LTab lnc_tabs[] = {');
  for (const t of tabs) { c.push(`    {${q(t.name)}, ${first}, ${t.rows.length}},`); first += t.rows.length; }
  c.push('};', `const int lnc_ntabs = ${tabs.length}, lnc_nrows = ${first};`);
  c.push(`const char* const lnc_override_id = ${q(cfg.locked ? cfg.locked.override.id : '')};`);
  c.push(`const char* const lnc_locked_note = ${q(cfg.locked ? cfg.locked.override.lockedNote : '')};`);
  c.push(`const short lnc_env_order[] = {${order.join(', ')}};`, '');

  // the games (src/games.js), as the Play page's picker shows them (src/index.html's game tabs, style.css's "Switch" pill)
  const games = require(path.join(SRC, 'games.js'));
  const css = fs.readFileSync(path.join(SRC, 'style.css'), 'utf8');
  const pill = (css.match(/\.game-tab-state::after \{ content: '([^']*)'/) || [])[1] || 'Switch';
  const switchLabel = pill.replace(/\\([0-9a-fA-F]{1,6}) ?/g, (m, h) => String.fromCodePoint(parseInt(h, 16)));
  // the randomizer's parts (randomizerRow): options and generations, and which options make a run
  const parts = Object.values(RZ.OPTIONS).filter(b => RZ.environmentValue({ randomizer: true, randomizerSeed: '1', ...Object.fromEntries(Object.entries(RZ.OPTIONS).map(([k, v]) => [k, v === b])) }) !== null).reduce((a, b) => a | b, 0)
    | randBits.filter(b => b.value).reduce((a, b) => a | b.bit, 0);
  c.push('const LRandBit lnc_rand[] = {' + randBits.map(b => `{${q(b.id)}, ${b.bit}, ${b.gen}, ${b.value ? q(b.value) : 0}}`).join(', ') + (randBits.length ? '' : '{"", 0, 0, 0}') + '};');
  c.push(`const int lnc_generations = ${gameVariables().has('COLO_POKEMON_PACKS') ? 1 : 0};`);
  // the Move Relearner's file alone (no later generations): the launcher's own (pokemon-packs.js compile), the same from
  // any disc, so launcher.c writes it to generations/relearner.bin itself
  const relBin = require(path.join(SRC, 'pokemon-packs.js')).compile({ relearner: true });
  c.push(`const unsigned char lnc_relearner_bin[] = {${[...relBin].join(', ')}};`, `const int lnc_relearner_len = ${relBin.length};`);
  c.push(`const int lnc_nrand = ${randBits.length}, lnc_rand_parts = ${parts}, lnc_rand_game_gens = ${Object.values(RZ.GENERATIONS).filter(g => g <= 4).reduce((a, b) => a | b, 0)};`, '');
  // the button prompts' icons (promptIcons), for launcher.c to draw as prompts.js does
  const kinds = ['empty', 'face', 'shoulder', 'trigger', 'pill', 'stick', 'dpad', 'none'];
  const col = v => v ? '0x' + v.replace('#', '').toLowerCase() : '-1';
  const icons = promptIcons();
  c.push('const LPromptStrip lnc_prompts[] = {');
  for (const { style, cells } of icons) {
    c.push(`    {${q(style)}, {` + cells.map(it => {
      const k = kinds.includes(it.kind) ? kinds.indexOf(it.kind) : kinds.indexOf('none');
      return `{${k}, ${q(it.text || '')}, ${col(it.fill)}, ${col(it.ink)}, ${['', 'cross', 'circle', 'square', 'triangle'].indexOf(it.symbol || '')}, ${['up', 'down', 'left', 'right'].indexOf(it.direction || 'up')}}`;
    }).join(', ') + '}},');
  }
  c.push('};', `const int lnc_nprompts = ${icons.length};`);
  c.push(`const char* const lnc_prompts_stamp = ${q(require('node:crypto').createHash('sha1').update(JSON.stringify(icons) + fs.readFileSync(path.join(SRC, 'prompts.js'))).digest('hex').slice(0, 12))};`, '');
  c.push('const LGame lnc_games[] = {');
  const gameIds = Object.keys(games.GAMES);
  for (const id of gameIds) {
    const g = games.GAMES[id];
    const tab = (html.match(new RegExp(`<button id="game-${id}"[\\s\\S]*?</button>`)) || [''])[0];
    const part = re => clean((tab.match(re) || [])[1] || '');
    const nro = (cfg.games || {})[id] || die(`switch.json has no NRO for ${id}`);
    c.push(`    {${q(id)}, ${q(g.name)}, ${q(g.shortName)}, ${q(g.title)}, ${q(g.discId)}, ${q(part(/<small>([^<]*)<\/small>/))}, ${q(part(/<strong>([^<]*)<\/strong>/))}, ${q(part(/class="game-tab-subtitle">([^<]*)</))}, ${q(nro)}},`);
  }
  c.push('};', `const int lnc_ngames = ${gameIds.length};`, `const char* const lnc_switch_label = ${q(switchLabel)};`, '');

  // the Play page's stage: src/play-stage.js run for the Switch's 1280x720 screen (switch.json stage: its top bar and
  // Play panel), for each chosen game and each logo shape. The logos come from the player's disc on the console, so
  // their shape is known only there: here each width / height from STAGE_A0 in steps of 1/STAGE_STEPS, launcher.c
  // takes the nearest. Per chosen game (lnc_games order) and shape: each game's logo {cx, cy, w, h} and the headline
  // {cx, top, max width}, in screen pixels.
  const PS = require(path.join(SRC, 'play-stage.js')), st = cfg.stage;
  const A0 = 1, STEPS = 100, NA = 301;
  const logos = [], heads = [];
  for (const active of gameIds) for (let k = 0; k < NA; k++) {
    const a = A0 + k / STEPS, aspect = Object.fromEntries(gameIds.map(id => [id, a]));
    const out = PS.layout({ W: 1280, H: 720, pageTop: st.pageTop, active, panel: false, aspect, banner: null,
      play: { left: st.play.left, right: st.play.right, top: st.play.top - st.pageTop }, headlineHeight: st.headlineHeight });
    for (const id of gameIds) { const b = out[id]; logos.push(b.cx, b.cy + st.pageTop, b.w, b.h); }
    heads.push(out.headline.cx, out.headline.top + st.pageTop, out.headline.maxWidth);
  }
  // (a layout play-stage.js can't make for this screen, e.g. after a change to it, stops the build instead of drawing nowhere)
  if (![...logos, ...heads].every(Number.isFinite) || logos.some((v, i) => i % 4 >= 2 && v <= 0))
    die('play-stage.js gave no usable layout for the Switch screen (switch.json stage)');
  const fl = v => (Math.round(v * 10) / 10).toString();
  c.push(`const float lnc_stage[] = {${logos.map(fl).join(',')}};`, `const float lnc_stage_headline[] = {${heads.map(fl).join(',')}};`);
  c.push(`const LStage lnc_stage_info = {${A0}, ${STEPS}, ${NA}, ${st.play.left}, ${st.play.right}, ${st.play.top}, ${st.play.height}};`, '');

  const homeTitle = (rendererJs.match(/\$\('home-title'\)\.textContent = ready \? '([^']+)'/) || [])[1] || 'Pokémon Colosseum';
  const ready = (rendererJs.match(/needsUpdate \? `[^`]*` : '([^']+)'/) || [])[1] || 'Ready when you are.';
  const play = (rendererJs.match(/: '▶ +(Play)'/) || [])[1] || 'Play';
  const eyebrow = require(path.join(SRC, 'games.js')).GAMES.colosseum.title;   /* (launcher.c shows the game's own) */
  const header = textHeader();   // (first: it reads the game's battle version)
  const s = {
    eyebrow: clean(eyebrow), home_title: homeTitle, ready, play,
    settings: 'Settings', saves_title: byId('saves-title') || 'Saves', saves_intro: clean((html.match(/<h1 id="saves-title">[^<]*<\/h1><p>([^<]*)<\/p>/) || [])[1]),
    saved_games: 'Saved games', backup_saves: byId('backup-saves', 'button') || 'Back up saves', restore_saves: byId('restore-saves', 'button') || 'Restore backup',
    restore_pick: clean((html.match(/<label class="backup-picker"><span>([^<]*)<\/span>/) || [])[1]) || 'Restore a backup',
    // the top bar's name (Orre Launcher) and its tag (Colosseum + XD) apart, as the launcher shows them
    brand: [clean(((html.match(/<span class="brand-name">([\s\S]*?)<\/span>/) || [])[1] || '').replace(/<small[\s\S]*?<\/small>/, '')),
            clean((html.match(/<small class="brand-games">([\s\S]*?)<\/small>/) || [])[1])].filter(Boolean).join(' · ')
           || clean((html.match(/<div class="brand-copy"><span>([\s\S]*?)<\/span>/) || [])[1]) || 'Orre Launcher',
    about: clean((html.match(/<h2 class="group-title">About<\/h2>[\s\S]*?<p class="row-note">([\s\S]*?)<\/p>/) || [])[1]),
  };
  c.push('const LStrings lnc_str = {');
  for (const [k, v] of Object.entries(s)) c.push(`    .${k} = ${q(v)},`);
  c.push('};', '');
  const P = cfg.palette;
  c.push(`const LPalette lnc_pal = {${['backdrop', 'topbar', 'launchFrom', 'launchTo', 'play', 'playText', 'playShadow'].map(k => rgb(P[k])).join(', ')},`);
  for (const m of ['light', 'dark'])
    c.push(`    {${['sheet', 'group', 'groupLine', 'rowLine', 'text', 'label', 'muted', 'title', 'tab', 'tabActive', 'tabActiveBg', 'nav', 'toggleOn', 'toggleOff', 'focus'].map(k => rgb(P[m][k])).join(', ')}},`);
  c.push('};', '');
  // the Saves page's own setting: Back up automatically (autoBackups), with the launcher's label and help
  const ab = html.match(/<strong>([^<]*)<\/strong><small>([^<]*)<\/small><\/span><input id="autoBackups"/) || [];
  c.push(`const char* const lnc_autobackup_label = ${q(clean(ab[1]) || 'Back up automatically')};`);
  c.push(`const char* const lnc_autobackup_help = ${q(clean(ab[2]))};`);
  // the save backups' reasons, as the launcher names them (renderer.js backupReason)
  const reasons = Function('return ' + (rendererJs.match(/return \((\{[^}]*'before-play'[^}]*\})\)/) || die('no backup reasons in renderer.js'))[1])();
  c.push('const LReason lnc_reasons[] = {' + Object.entries(reasons).map(([k, v]) => `{${q(k)}, ${q(v)}}`).join(', ') + '};');
  c.push(`const int lnc_nreasons = ${Object.keys(reasons).length};`);
  c.push(`const int lnc_extra_cp[] = {${[...used].sort((a, b) => a - b).join(', ')}};`, `const int lnc_nextra = ${used.size};`);
  c.push('', `/* the launcher's mark (${hash}): RGBA */`);
  c.push(`__asm__(".section .rodata\\n.balign 16\\n.globl lnc_mark_rgba\\nlnc_mark_rgba:\\n.incbin \\"${path.join(OUT, 'brand-mark.rgba')}\\"\\n.text\\n");`);
  c.push(`const int lnc_mark_w = ${mark.w}, lnc_mark_h = ${mark.h};`);
  for (const { id, image, compressed, file } of backdrops) {
    c.push('', `/* the launcher's ${id} Play background: zlib-compressed RGBA */`);
    c.push(`__asm__(".section .rodata\\n.balign 16\\n.globl lnc_bg_${id}_z\\nlnc_bg_${id}_z:\\n.incbin \\"${file}\\"\\n.text\\n");`);
    c.push(`const unsigned int lnc_bg_${id}_z_size = ${compressed.length};`);
    c.push(`const unsigned int lnc_bg_${id}_rgba_size = ${image.px.length};`);
    c.push(`const int lnc_bg_${id}_w = ${image.w}, lnc_bg_${id}_h = ${image.h};`);
  }
  c.push('#endif', '');
  // the NROs show no version (link_switch.py reads it)
  fs.writeFileSync(path.join(OUT, 'version.txt'), '\n');
  const text = c.join('\n');
  const file = path.join(OUT, 'launcher_data.c');
  if (!fs.existsSync(file) || fs.readFileSync(file, 'utf8') !== text) fs.writeFileSync(file, text);
  for (const [name, body] of [['launcher_text.h', header]]) {
    const f = path.join(OUT, name);
    if (!fs.existsSync(f) || fs.readFileSync(f, 'utf8') !== body) fs.writeFileSync(f, body);
  }
  reportIds();
  const colorsFile = path.join(OUT, 'hero-colors-data.h');
  const colorsText = heroColorHeader();
  if (!fs.existsSync(colorsFile) || fs.readFileSync(colorsFile, 'utf8') !== colorsText) fs.writeFileSync(colorsFile, colorsText);
  console.log(`gen.js: ${tabs.map(t => `${t.name} ${t.rows.length}`).join(', ')}`);
  console.log('gen.js: left out on the Switch: ' + left.join('; '));
}
main();
