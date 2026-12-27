#!/usr/bin/env node
// What the launcher on a PC makes for the game from your own disc, made here for the Switch's SD card: the files the
// Switch can't make itself. It runs the launcher's own code (../src), as the launcher does before a play.
//
//   node switch-port/sd-extras.js --colosseum "Pokemon Colosseum (USA).iso" [--xd "Pokemon XD (USA).iso"] [--sd <folder>] [--languages all|none|fr,de,...]
//                                 [--story <the launcher's story-edits.json>]
//                                 [--models [<the launcher's usum-models/models>] [--only <generations file>] [--no-strips]] [--walks <the launcher's usum-models/walks.bin>]
//                                 [--names <your Pokémon Ultra Sun / Ultra Moon / Sun / Moon ROM .3ds>]
// (the launcher's files are found in its data folder on Linux, macOS and Windows when not given: launcherData below)
//
// Writes into <folder> (default switch-sd/switch in the current folder; its switch/ goes onto the SD card's root):
//   orre-launcher/generations/*.bin   later generations (src/generations.js, src/pokemon-packs.js), once for both games (XD
//                                 reads Colosseum's: its host/xd/packs.c): every choice of battle rules (generation 4, 6 or 7),
//                                 the later generations' Pokémon (4, 6, 7) and the Gen 6 types (Fairy), made from Colosseum's
//                                 disc, each also with the Move Relearner (*-relearner.bin, Colosseum's only: XD has none).
//                                 With --models (the 3DS models the launcher made from your ROM: Settings → Later generations,
//                                 scripts/3ds2pkx/make_models.py) the file carries the later generations' models and the
//                                 Mega Evolutions' and other forms' (main.js modelLooks, formModelsFor), and mega-evolution.bin
//                                 goes beside it (COLO_MEGA_EFFECT). Such a file is ~800 MB and all of them some 40 GB, so
//                                 only one gets them, --only's (default rules7-pokemon4-pokemon6-pokemon7.bin); the others are
//                                 made without, as always. Its -relearner copy is left out (the Switch plays the file without it).
//                                 The models go in redrawn as longer triangle strips (tools/pkxstrip: same triangles, ~28 %
//                                 fewer vertices for the Switch's GPU), from a copy in switch-port/work/pkxstrip-models;
//                                 the launcher's models folder is only read. --no-strips: the models as the launcher made them.
//                                 --only without --models makes that one file alone.
//                                 --generations-only: these files and nothing below; --strips <folder>: where the redrawn
//                                 models go (both for tools/sdmaker, the program players use instead of this one).
//   orre-launcher/<game>/story/data.txt  what the Switch's Story editor (launcher.c) reads: the disc's trainers, Shadow Pokémon,
//                                 shops and names, and the later generations' (story-edits.js readStoryData, main.js storyLater).
//                                 story/import.txt: the PC launcher's own versions (its story-edits.json, --story), added on the
//                                 Switch at its next start.
//   orre-launcher/battle/data.txt   what the Switch's Pokémon editor (the Pokémon page, teambuild.c) knows a Pokémon can be:
//                                 each generation's Pokémon, moves, items and learnsets, read from Colosseum's disc
//                                 (team-data.js, the launcher's battle-data.js).
//   orre-launcher/pronouns/<colosseum|xd>/<she|they>/text.txt   the English dialogue for the Pronouns row (src/hero-pronouns.js).
//   orre-launcher/colosseum/languages/<code>/   the launcher's language packs (src/language-packs.js), downloaded and checked.
//   orre-launcher/generations/names/<fr|it|de|es>.txt   with --names: the later generations' Pokémon, moves, abilities, items
//                                 and form names in the launcher's menu languages, read from your own 3DS ROM (rom-names.py,
//                                 with the PC launcher's ROM readers; python3): the Switch launcher shows them (ui/dexlang.h).
//   orre-launcher/pokemon-xd/hero-field/        with --xd: the heroes' field models for XD (src/hero-field-worker.js), so a New
//                                 Game asks who to play as and Play the story as can be Wes, Brendan, May, Red or Leaf.
//   orre-launcher/<game>/hero-vehicles/   the world map's ride (Colosseum's motorcycle, XD's scooter) with each hero on it
//                                 (src/hero-vehicle-worker.js): without them the hero played rides as Wes or Michael.
//   orre-launcher/<game>/walks.bin  the Pokédex's Walking and Running for every Pokémon on the disc (walks-data.js, src/walks.js,
//                                 the PC launcher's own): from the 3DS games' motions when the launcher has read them from your
//                                 3DS ROM (its usum-models/walks.bin, or --walks <that file>), else made up as the launcher does.
// The Switch launcher (Settings → Later generations, Language, Play the story as) offers what it finds there.
// (The Pokédex, its sprites and 3D models, it reads from the disc itself: launcher.c, dexdisc.c, dexhsd.c; only its Walking and Running
// come from here: walks.bin.)
// Nothing here goes into the repository: the files are made from your disc.
'use strict';
const fs = require('node:fs');
const path = require('node:path');

// the launcher at the game's pin (setup.sh's work/launcher-src) when it's there: the files as the pinned game reads them
const SRC = require('./lib/data-common.js').launcherSrc();
const generations = require(path.join(SRC, 'generations.js'));
const pokemonPacks = require(path.join(SRC, 'pokemon-packs.js'));
const languagePacks = require(path.join(SRC, 'language-packs.js'));
const games = require(path.join(SRC, 'games.js'));
const mechanics = require(path.join(SRC, 'mechanics.js'));
const storyEdits = require(path.join(SRC, 'story-edits.js'));

function usage(msg) {
  if (msg) console.error(`sd-extras.js: ${msg}`);
  console.error('usage: node switch-port/sd-extras.js --colosseum <GC6E01 .iso> [--xd <GXXE01 .iso>] [--sd <folder>] [--languages all|none|fr,de,...]');
  process.exit(msg ? 1 : 0);
}

// The PC launcher's data folder (Electron's userData: the app's name in the system's own place), the first that's there
function launcherData() {
  const os = require('node:os'), home = os.homedir();
  const base = process.platform === 'win32' ? process.env.APPDATA || path.join(home, 'AppData', 'Roaming')
    : process.platform === 'darwin' ? path.join(home, 'Library', 'Application Support')
    : process.env.XDG_CONFIG_HOME || path.join(home, '.config');
  const each = ['colosseum-launcher', 'Colosseum Launcher'].map(name => path.join(base, name));
  return each.find(dir => fs.existsSync(dir)) || each[0];
}
const DATA = launcherData();
const args = { sd: path.join(process.cwd(), 'switch-sd', 'switch'), languages: 'all',
  story: path.join(DATA, 'story-edits.json') };
for (let i = 2; i < process.argv.length; i++) {
  const k = process.argv[i];
  if (k === '-h' || k === '--help') usage();
  if (k === '--no-strips') { args.noStrips = true; continue; }
  if (k === '--generations-only') { args.generationsOnly = true; continue; }
  if (k === '--models' && (i + 1 >= process.argv.length || process.argv[i + 1].startsWith('--'))) { args.models = path.join(DATA, 'usum-models', 'models'); continue; }
  if (!['--colosseum', '--xd', '--sd', '--languages', '--story', '--models', '--only', '--walks', '--names', '--strips'].includes(k) || i + 1 >= process.argv.length) usage(`unknown or incomplete option ${k}`);
  args[k.slice(2)] = process.argv[++i];
}
if (!args.colosseum) usage('give your own Pokémon Colosseum disc with --colosseum');
if (args.models && !fs.existsSync(path.join(args.models, 'mega-evolution.bin'))) usage(`no 3DS models in ${args.models} (no mega-evolution.bin): make them in the PC launcher first (Settings → Later generations → Pokémon models → 3DS Pokémon ROM), or give their folder after --models`);
if (args.models && !args.only) args.only = 'rules7-pokemon4-pokemon6-pokemon7.bin';

// the disc: the North American one (GC6E01, revision 0), as the game needs
const head = Buffer.alloc(8);
function checkDisc(file, want) {
  const fd = fs.openSync(file, 'r'); fs.readSync(fd, head, 0, 8, 0); fs.closeSync(fd);
  if (head.toString('latin1', 0, 6) !== want.discId) usage(`${file} is ${head.toString('latin1', 0, 6)}, not ${want.name} (${want.discId})`);
  if (head[7] !== want.revision) usage(`${file} is revision ${head[7]}; the game needs revision ${want.revision}`);
}
checkDisc(args.colosseum, games.GAMES.colosseum);
if (args.xd) checkDisc(args.xd, games.GAMES.xd);

const dirs = { colosseum: path.join(args.sd, 'orre-launcher', 'colosseum'), xd: path.join(args.sd, 'orre-launcher', 'pokemon-xd') };   // (the games' folders, in the Orre Launcher's)
const GENERATIONS = path.join(args.sd, 'orre-launcher', 'generations');   // (both games', launcher.c generations_file)

// ---- later generations: each choice the Switch launcher offers is a file, named by it (launcher.c generations_file):
// rules6-pokemon4-pokemon7-fairy-relearner.bin. -fairy only where the rules haven't the Gen 6 types already.
function fileName(chosen) {
  const fairy = chosen.fairyType && !mechanics.preset(chosen.battleRules).includes('gen6Types');
  return [chosen.battleRules > generations.COLOSSEUM_RULES ? `rules${chosen.battleRules}` : '', ...chosen.generationPokemon.map(g => `pokemon${g}`),
    fairy ? 'fairy' : ''].filter(Boolean).join('-') + '.bin';
}
// The 3DS models redrawn as longer triangle strips (tools/pkxstrip/pkxstrip.py --tree: a mirror of the folder with each
// .pkx's display lists rewritten, same triangles, checked as it writes them), unless --no-strips
function stripped(models) {
  if (args.noStrips) return models;
  const to = args.strips || path.join(__dirname, 'work', 'pkxstrip-models');
  console.log(`== the 3DS models as longer triangle strips into ${to}`);
  const run = require('node:child_process').spawnSync(process.env.PYTHON || 'python3', [path.join(__dirname, 'tools', 'pkxstrip', 'pkxstrip.py'), '--tree', models, to], { stdio: 'inherit', windowsHide: true });
  if (run.status !== 0) throw new Error(`pkxstrip.py failed (${run.error ? run.error.message : `exit ${run.status}`}): --no-strips makes the file without`);
  return to;
}
// What the pinned game reads: the most of a file, in bytes (as the launcher checks it: port.js packsFileLimit, from its
// host/colo.h), and whether it takes a form's own cry. lib/port-facts.json has them where there is no checkout (sdmaker/build.py).
function portFacts() {
  const facts = path.join(__dirname, 'lib', 'port-facts.json');
  if (fs.existsSync(facts)) return JSON.parse(fs.readFileSync(facts, 'utf8'));
  const colo = path.join(__dirname, 'work', 'pokemon-colosseum', 'host', 'colo.h');
  const m = fs.existsSync(colo) && /^#define COLO_PACKS_FILE_MIB (\d+)\b/m.exec(fs.readFileSync(colo, 'utf8'));
  const cries = path.join(__dirname, 'work', 'pokemon-colosseum', 'host', 'packcries.c');
  return { limit: m ? Number(m[1]) * 1048576 : Infinity, formCries: fs.existsSync(cries) && fs.readFileSync(cries, 'utf8').includes('u16 species, u16 form') };
}
function makeGenerations() {
  const later = generations.available().filter(each => each.generation > generations.COLOSSEUM_RULES);
  const rulesOf = later.map(each => each.generation), species = later.filter(each => each.hasSpecies).map(each => each.generation);
  console.log(`== later generations from ${path.basename(args.colosseum)}: rules of ${rulesOf.join(', ')}, Pokémon of ${species.join(', ')}`);
  const tables = pokemonPacks.readGameTables(args.colosseum);
  // Mega Evolutions' own cries go into CRYS with their form number; a game whose host/packcries.c doesn't read it (the
  // stable one) would take such an entry for the species' cry, so those files are made without them
  const { limit, formCries } = portFacts();
  const choices = new Map();   // (file name -> its choice)
  const drawn = args.models && stripped(args.models);   // (the models folder the file's models are read from)
  for (const dir of Object.values(dirs)) fs.rmSync(path.join(dir, 'generations'), { recursive: true, force: true });   // (each game's own before 2026-12-13)
  if ((!args.only || args.models) && fs.existsSync(GENERATIONS))   // (none left from an earlier run's choices)
    for (const f of fs.readdirSync(GENERATIONS)) if (/^(rules|pokemon)\d.*\.bin$|^room-.*\.bin$/.test(f)) fs.rmSync(path.join(GENERATIONS, f));
  for (const battleRules of [generations.COLOSSEUM_RULES, ...rulesOf])
    for (let mask = 0; mask < 1 << species.length; mask++)
      for (const fairyType of [false, true]) {
        const chosen = generations.normalize({ battleRules, generationPokemon: species.filter((_, i) => mask & (1 << i)), fairyType });
        const name = fileName(chosen);
        if (name === '.bin' || choices.has(name) || (args.only && !args.models && name !== args.only)) continue;   // the game as it is, or a choice there already (the rules' own types)
        choices.set(name, chosen);
      }
  let at = 0;
  for (const [name, chosen] of choices) {
    console.log(`  making ${name} (${++at} of ${choices.size})`);
    const models = args.models && name === args.only ? drawn : null;   // (the one file with the 3DS models)
    // as the launcher makes it before a play (main.js readPokemonPacks, preparePokemonPacks), with no packs; the 3DS
    // models for every later generation with --models (main.js modelLooks with each source '3ds'), else none
    const built = generations.build(tables, chosen);
    const looks = models ? { sources: { 4: '3ds', 5: '3ds', 6: '3ds', 7: '3ds' }, modelsDirectories: { 4: models, 5: models, 6: models, 7: models },
      formsDirectory: models, ownSource: 'original' } : {};
    const { pokemon, problems } = pokemonPacks.generationPokemon(tables, built, looks);
    // (female models: the later generations' only, the game's own Pokémon keep the disc's as ownSource original does)
    const forms = models ? pokemonPacks.formModels(tables, models, pokemon, { female3ds: national => national > 386 }) : [];
    if (!formCries) for (const form of forms) form.cry = null;
    for (const p of problems) console.log(`  ${name}: ${p.name || p.id || 'a Pokémon'}: ${p.message}`);
    const own = pokemonPacks.ownRows(tables, built, pokemon, []);
    // each with Colosseum's Move Relearner too (-relearner: the launcher has it on unless turned off); its file alone
    // the Switch launcher writes itself
    for (const relearner of models ? [false] : [false, true]) {
      const { bytes } = pokemonPacks.compileWithin({ pokemon, moves: built.moves, rules: built.rules, ownRows: own.rows, relearner,
        looks: [], types: built.types, speciesChanges: built.speciesChanges, forms }, limit);
      if (bytes.length > limit) { console.log(`  ${name}: ${bytes.length} bytes, more than the game reads (${limit}): left out`); break; }
      const file = relearner ? name.replace(/\.bin$/, '-relearner.bin') : name;
      // (a relearner copy without the models would be played in place of this one)
      if (models) fs.rmSync(path.join(GENERATIONS, name.replace(/\.bin$/, '-relearner.bin')), { force: true });
      fs.mkdirSync(GENERATIONS, { recursive: true });
      fs.writeFileSync(path.join(GENERATIONS, file), bytes);
    }
    console.log(`  ${name} (${pokemon.length} Pokémon, ${forms.length} forms, ${built.moves.length} moves${built.rules ? `, rules of generation ${built.rules.generation}` : ''}${built.types ? ', Fairy' : ''})`);
  }
  // A room whose mechanics are changed from its rules' (the room's `mechanics`, formats.js) plays by what main.js prepareBattleRules makes
  // for it on a PC. Of the mechanics only these change what is in the file: the Gen 6 and Gen 7 base stats, hidden abilities and Gen 6
  // types (the rest are bits of the game's features, which the Switch gives the game as COLO_MECHANICS_FEATURES: host/mechanics.c, patch
  // patch 108), so a file for each of their choices is enough: room-r<rules>-s<stats 0|6|7>-h<hidden>-f<Gen 6 types>.bin
  // (teampage.h tp_packs_file). Colosseum's own rules (3) have the rules chunk with the moves' categories, as a room that turns on the split has it.
  if (!args.only || args.models) {
    const statsOf = [0, ...[6, 7].filter(g => generations.available().some(each => each.generation === g))];
    let rooms = 0;
    for (const battleRules of [generations.COLOSSEUM_RULES, ...rulesOf])
      for (const stats of statsOf) for (const hidden of battleRules >= 4 ? [0, 1] : [0]) for (const fairy of [0, 1]) {
        const mechanicChanges = { gen6Stats: stats >= 6, gen7Stats: stats === 7, hiddenAbilities: Boolean(hidden), gen6Types: Boolean(fairy),
          ...(battleRules === generations.COLOSSEUM_RULES ? { physicalSpecialSplit: true } : {}) };
        const chosen = generations.normalize({ battleRules, generationPokemon: battleRules > generations.COLOSSEUM_RULES ? generations.pokemonGenerations(battleRules).filter(g => species.includes(g)) : [], mechanicChanges });
        const built = generations.build(tables, chosen);
        const { pokemon } = pokemonPacks.generationPokemon(tables, built, {});
        const own = pokemonPacks.ownRows(tables, built, pokemon, []);
        const { bytes } = pokemonPacks.compileWithin({ pokemon, moves: built.moves, rules: built.rules, ownRows: own.rows, relearner: false,
          looks: [], types: built.types, speciesChanges: built.speciesChanges, forms: [] }, limit);
        const file = `room-r${battleRules}-s${stats}-h${hidden}-f${fairy}.bin`;
        if (bytes.length > limit) { console.log(`  ${file}: ${bytes.length} bytes, more than the game reads (${limit}): left out`); continue; }
        fs.mkdirSync(GENERATIONS, { recursive: true });
        fs.writeFileSync(path.join(GENERATIONS, file), bytes);
        rooms++;
      }
    console.log(`  ${rooms} files for rooms that change their rules' mechanics (room-r*.bin)`);
  }
  // (the effect the game plays as a Pokémon Mega Evolves: launcher.c COLO_MEGA_EFFECT)
  const to = path.join(GENERATIONS, 'mega-evolution.bin');
  if (args.models) fs.copyFileSync(path.join(args.models, 'mega-evolution.bin'), to); else if (!args.only) fs.rmSync(to, { force: true });
}

// ---- the Story editor on the Switch (launcher.c's Story editor page, host/storyedit.c): everything the PC's editor reads
// from the disc (story-edits.js readStoryData) and the later generations' Pokémon, moves and items it offers (main.js
// storyLaterLists, without packs), with which of them each choice of Settings → Later generations gives the game (the
// lines V: the Switch compiles a version at each Play as main.js prepareStoryEdits does, compileEdits's `available`).
// Into orre-launcher/<game>/story/data.txt, tab-separated lines (storyedit.c story_load reads them). The PC launcher's
// own versions (--story, its story-edits.json) go to story/import.txt: the Switch adds the new ones and takes the changed ones
// at its next start (storyedit.c merge_place: one changed on both sides goes in beside as "<name> (PC)"); a member the
// Switch data can't have plays as the disc's, as on the PC (story-data.js importVersion).
function makeStory() {
  const { storyEdits, storyDataText, importText, storyLaterLists } = require('./story-data.js');   // (the newest launcher source with quotes, shiny, chests, TMs and Poké Spots)
  const tables = pokemonPacks.readGameTables(args.colosseum);
  const store = fs.existsSync(args.story) ? storyEdits.normalizeStore(JSON.parse(fs.readFileSync(args.story, 'utf8'))) : null;
  for (const [game, iso] of [['colosseum', args.colosseum], ['xd', args.xd]]) {
    if (!iso) continue;
    const disc = storyEdits.readStoryData(iso), later = storyLaterLists(disc, tables);
    const dir = path.join(dirs[game], 'story');
    fs.mkdirSync(dir, { recursive: true });
    fs.rmSync(path.join(dirs[game], 'story-edits.txt'), { force: true });   // (made by the Switch at each Play now)
    fs.writeFileSync(path.join(dir, 'data.txt'), storyDataText(disc, later));
    console.log(`== ${game}: the Story editor's data (${disc.trainers.length} trainers, ${Object.keys(disc.shadows).length} Shadow Pokémon, ${disc.shops.length} shops; later ${later.species.length} Pokémon, ${later.moves.length} moves, ${later.items.length} items) into ${dir}`);
    const entry = store?.[game];
    if (!entry?.versions.length) { fs.rmSync(path.join(dir, 'import.txt'), { force: true }); continue; }
    fs.writeFileSync(path.join(dir, 'import.txt'), importText(entry, disc, later));
    console.log(`  the PC launcher's ${entry.versions.length} version(s) into ${path.join(dir, 'import.txt')}: the Switch takes them at its next start`);
  }
}
// ---- the Pokémon editor's data (team-data.js), once for both games: orre-launcher/battle/
function makeTeams() {
  const { teamDataText } = require('./team-data.js');
  const dir = path.join(args.sd, 'orre-launcher', 'battle');
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(path.join(dir, 'data.txt'), teamDataText(args.colosseum));
  fs.writeFileSync(path.join(dir, 'later-import.txt'), require('./import-data.js').importDataText());   // (the DS and 3DS saves' import: the PC launcher's tables, no disc)
  console.log(`== the Pokémon editor's data from ${path.basename(args.colosseum)} into ${dir}`);
}
// ---- the heroes' models made from a disc by the launcher's own workers, as main.js runs them before a play, each into a
// folder of its own, then copied whole into the game's folder: XD's field models (src/hero-field-worker.js, hero-field/,
// the game's COLO_HERO_FIELD) and both games' rides between places with each hero on them (src/hero-vehicle-worker.js,
// hero-vehicles/, COLO_HERO_VEHICLES)
function makeHeroModels(workerFile, game, rom, into, what) {
  if (!rom) return Promise.resolve();
  const { Worker } = require('node:worker_threads');
  const os = require('node:os');
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'hero-models-'));
  console.log(`== ${what} from ${path.basename(rom)} (a minute or two)`);
  return new Promise((resolve, reject) => {
    const worker = new Worker(path.join(SRC, workerFile), { workerData: { rom, game, root } });
    worker.once('error', reject);
    worker.once('message', ({ folder, error }) => {
      worker.terminate();
      if (error || !folder) return reject(new Error(`${what} couldn't be made: ${error || 'no folder'}`));
      fs.rmSync(into, { recursive: true, force: true });
      fs.cpSync(folder, into, { recursive: true });
      fs.rmSync(root, { recursive: true, force: true });
      const made = JSON.parse(fs.readFileSync(path.join(into, 'made.json'), 'utf8'));
      console.log(`  ${made.heroes.join(', ')} into ${into}${Object.keys(made.failed || {}).length ? `; not all made: ${Object.keys(made.failed).join(', ')}` : ''}`);
      resolve();
    });
  });
}

// ---- the Pokédex's walks and runs, one file for each game (walks-data.js; launcher/src/host/dexwalk.c reads it)
function makeWalks(game, rom) {
  if (!rom) return;
  const file = path.join(dirs[game], 'walks.bin');
  console.log(`== the Pokédex's walks and runs from ${path.basename(rom)} into ${file} (a minute)`);
  const { walksFile } = require('./walks-data.js');
  const motions = args.walks || path.join(DATA, 'usum-models', 'walks.bin');
  const made = walksFile(rom, fs.existsSync(motions) ? motions : null, line => console.log(line));
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, made.bytes);
  console.log(`  ${made.count} Pokémon (${made.shared} share a walk), ${(made.bytes.length / 1048576).toFixed(1)} MiB, ${fs.existsSync(motions) ? "from the 3DS games' motions" : 'made up (no 3DS walks read by the PC launcher yet)'}${made.failed.length ? `; none for ${made.failed.join(', ')}` : ''}`);
}

// ---- pronouns (launcher.c pronouns_folder): the launcher's own English text pack for She and They
// (the repository's src: newer than the pinned launcher, which may have no hero-pronouns.js; the game reads it as a language pack)
function makePronouns() {
  const { makePack } = require(path.join(__dirname, '..', 'src', 'hero-pronouns.js'));
  for (const [game, iso] of [['colosseum', args.colosseum], ['xd', args.xd]]) {
    if (!iso) continue;
    console.log(`== ${game}: the dialogue for She and They`);
    for (const pronouns of ['she', 'they']) makePack(iso, game, pronouns, path.join(args.sd, 'orre-launcher'));
  }
}

// ---- language packs: the launcher's catalog, downloaded and checked as the launcher installs them
async function makeLanguages() {
  if (args.languages === 'none') return;
  const codes = args.languages === 'all' ? languagePacks.CATALOG.packs.map(p => p.code) : args.languages.split(',').map(s => s.trim()).filter(Boolean);
  const dir = path.join(dirs.colosseum, 'languages');
  console.log(`== language packs into ${dir}`);
  for (const code of codes) {
    const pack = languagePacks.catalogPack(code);
    if (!pack) { console.log(`  ${code}: not one of the launcher's packs (${languagePacks.CATALOG.packs.map(p => p.code).join(', ')})`); continue; }
    if (languagePacks.installed(dir, pack)) { console.log(`  ${pack.name}: there already`); continue; }
    process.stdout.write(`  ${pack.name}: downloading ${(pack.size / 1048576).toFixed(1)} MiB... `);
    await languagePacks.install(dir, pack);
    console.log('done');
  }
}

// ---- the later generations' names in the menu languages, from the player's 3DS ROM (rom-names.py)
function makeNames() {
  if (!args.names) return;
  console.log(`== names in the menu languages from ${path.basename(args.names)}`);
  const run = require('node:child_process').spawnSync(process.env.PYTHON || 'python3', [path.join(__dirname, 'rom-names.py'), args.names, '--sd', args.sd], { stdio: 'inherit' });
  if (run.status !== 0) throw new Error(`rom-names.py failed (${run.error ? run.error.message : `exit ${run.status}`})`);
}

(async () => {
  makeGenerations();
  if (args.generationsOnly) return console.log('Done.');
  makeStory();
  makeTeams();
  await makeHeroModels('hero-field-worker.js', 'xd', args.xd, path.join(dirs.xd, 'hero-field'), "the heroes' field models for XD");
  await makeHeroModels('hero-vehicle-worker.js', 'colosseum', args.colosseum, path.join(dirs.colosseum, 'hero-vehicles'), "the heroes' rides between places for Colosseum");
  await makeHeroModels('hero-vehicle-worker.js', 'xd', args.xd, path.join(dirs.xd, 'hero-vehicles'), "the heroes' rides between places for XD");
  makeWalks('colosseum', args.colosseum);
  makeWalks('xd', args.xd);
  makePronouns();
  await makeLanguages();
  makeNames();
  console.log(`Done. Copy the folder ${args.sd} onto your SD card's root (it merges with the switch folder there).`);
})().catch(error => { console.error(`sd-extras.js: ${error.message}`); process.exit(1); });
