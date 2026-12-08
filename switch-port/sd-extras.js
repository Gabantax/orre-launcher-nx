#!/usr/bin/env node
// What the launcher on a PC makes for the game from your own disc, made here for the Switch's SD card: the files the
// Switch can't make itself. It runs the launcher's own code (../src), as the launcher does before a play.
//
//   node switch-port/sd-extras.js --colosseum "Pokemon Colosseum (USA).iso" [--sd <folder>] [--languages all|none|fr,de,...]
//
// Writes into <folder> (default switch-port/../../switch-sd/switch, the SD card's switch/ folder):
//   orre-launcher/colosseum/generations/*.bin   later generations (src/generations.js, src/pokemon-packs.js): Generation 4 battle
//                                 rules, Generation 4 Pokémon, and both, made from Colosseum's disc, each also with the Move
//                                 Relearner (*-relearner.bin). XD reads Colosseum's
//                                 too (its host/xd/packs.c), so they go to orre-launcher/pokemon-xd/generations/ as well.
//   orre-launcher/colosseum/languages/<code>/   the launcher's language packs (src/language-packs.js), downloaded and checked.
// The Switch launcher (Settings → Gameplay: Battle rules, Generation 4 Pokémon, Language) offers what it finds there.
// Nothing here goes into the repository: the files are made from your disc.
'use strict';
const fs = require('node:fs');
const path = require('node:path');

const SRC = path.join(__dirname, '..', 'src');
const generations = require(path.join(SRC, 'generations.js'));
const pokemonPacks = require(path.join(SRC, 'pokemon-packs.js'));
const languagePacks = require(path.join(SRC, 'language-packs.js'));
const games = require(path.join(SRC, 'games.js'));

function usage(msg) {
  if (msg) console.error(`sd-extras.js: ${msg}`);
  console.error('usage: node switch-port/sd-extras.js --colosseum <GC6E01 .iso> [--sd <folder>] [--languages all|none|fr,de,...]');
  process.exit(msg ? 1 : 0);
}

const args = { sd: path.join(__dirname, '..', '..', 'switch-sd', 'switch'), languages: 'all' };
for (let i = 2; i < process.argv.length; i++) {
  const k = process.argv[i];
  if (k === '-h' || k === '--help') usage();
  if (!['--colosseum', '--sd', '--languages'].includes(k) || i + 1 >= process.argv.length) usage(`unknown or incomplete option ${k}`);
  args[k.slice(2)] = process.argv[++i];
}
if (!args.colosseum) usage('give your own Pokémon Colosseum disc with --colosseum');

// the disc: the North American one (GC6E01, revision 0), as the game needs
const head = Buffer.alloc(8);
const fd = fs.openSync(args.colosseum, 'r'); fs.readSync(fd, head, 0, 8, 0); fs.closeSync(fd);
const want = games.GAMES.colosseum;
if (head.toString('latin1', 0, 6) !== want.discId) usage(`${args.colosseum} is ${head.toString('latin1', 0, 6)}, not ${want.name} (${want.discId})`);
if (head[7] !== want.revision) usage(`${args.colosseum} is revision ${head[7]}; the game needs revision ${want.revision}`);

const dirs = { colosseum: path.join(args.sd, 'orre-launcher', 'colosseum'), xd: path.join(args.sd, 'orre-launcher', 'pokemon-xd') };   // (the games' folders, in the Orre Launcher's)

// ---- later generations: each choice the Switch launcher offers is a file, named by it (launcher.c generations_env)
function fileName(rules, pokemon) {
  return [rules > generations.COLOSSEUM_RULES ? `rules${rules}` : '', ...pokemon.map(g => `pokemon${g}`)].filter(Boolean).join('-') + '.bin';
}
function makeGenerations() {
  const later = generations.available().map(each => each.generation).filter(g => g > generations.COLOSSEUM_RULES);
  console.log(`== later generations from ${path.basename(args.colosseum)}: ${later.map(g => `Generation ${g}`).join(', ')}`);
  const tables = pokemonPacks.readGameTables(args.colosseum);
  const made = [];
  for (const rules of [generations.COLOSSEUM_RULES, ...later])
    for (let mask = 0; mask < 1 << later.length; mask++) {
      const pokemon = later.filter((_, i) => mask & (1 << i));
      const chosen = generations.normalize({ battleRules: rules, generationPokemon: pokemon });
      if (chosen.battleRules <= generations.COLOSSEUM_RULES && !chosen.generationPokemon.length) continue;   // the game as it is
      const built = generations.build(tables, chosen);
      const { pokemon: rows, problems } = pokemonPacks.generationPokemon(tables, built);
      for (const p of problems) console.log(`  ${p.name || p.id || 'a Pokémon'}: ${p.message}`);
      const name = fileName(chosen.battleRules, chosen.generationPokemon);
      // each with Colosseum's Move Relearner too (-relearner: the launcher has it on unless turned off, main.js
      // preparePokemonPacks); its file alone the Switch launcher writes itself
      for (const relearner of [false, true]) {
        const data = pokemonPacks.compile({ pokemon: rows, moves: built.moves, rules: built.rules, relearner });
        const file = relearner ? name.replace(/\.bin$/, '-relearner.bin') : name;
        for (const dir of Object.values(dirs)) {
          fs.mkdirSync(path.join(dir, 'generations'), { recursive: true });
          fs.writeFileSync(path.join(dir, 'generations', file), data);
        }
      }
      made.push(`${name} (${rows.length} Pokémon, ${built.moves.length} moves${built.rules ? `, rules of generation ${built.rules.generation}` : ''})`);
    }
  for (const m of made) console.log(`  ${m}`);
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

(async () => {
  makeGenerations();
  await makeLanguages();
  console.log(`Copy ${args.sd} to the SD card's switch/ folder as usual.`);
})().catch(error => { console.error(`sd-extras.js: ${error.message}`); process.exit(1); });
