'use strict';
// The team builder's files for the Switch (sd-extras.js makeTeams; launcher/src/host/teambuild.c reads them), from the
// launcher's own code at the game's pin, as the PC's team builder gets them (main.js 'battle-data', src/battle-data.js):
//   battle/data.txt    what a party is built from, read from Colosseum's disc: each generation's Pokémon (names, types,
//                      base stats, gender ratio, abilities, what each can learn), moves and held items, the balls, and
//                      the Fairy type's moves (a room with Gen 6 types)
//   battle/import.txt  the PC launcher's own parties and room options (its preferences.json `online`), added on the
//                      Switch at its next start
// Tab-separated lines. Nothing here goes into the repository: the data is made from the player's disc.
const fs = require('node:fs');
const path = require('node:path');
const { launcherSrc, clean: tabless } = require('./lib/data-common.js');
const SRC = launcherSrc({ repo: process.env.LAUNCHER_REPO });   // (LAUNCHER_REPO: teambuild-test.js)
const battleDataLib = require(path.join(SRC, 'battle-data.js'));
const generations = require(path.join(SRC, 'generations.js'));
const pokemonPacks = require(path.join(SRC, 'pokemon-packs.js'));
const pokedex = require(path.join(SRC, 'pokedex.js'));
const parties = require(path.join(SRC, 'parties.js'));
const savePokemonEdit = require(path.join(SRC, 'save-pokemon-edit.js'));   // (its growth rates: what a level needs, when a Pokémon in a save is edited)

const clean = text => tabless(text, '|').trim();   // ('|' separates a cell's own list)
const word = text => clean(text).replace(/ /g, '_') || '-';

function speciesLine(id, entry, dex) {
  const abilities = (entry.abilities || []).map(a => `${a.slot}:${a.id}:${clean(a.name)}`).join('|') || '-';
  const learnset = (entry.learnset || []).map(([move, how]) => `${move}:${clean(how)}`).join('|') || '-';
  const types = (dex?.types || []).map(word).join(',') || '-';
  const stats = (dex?.stats || [0, 0, 0, 0, 0, 0]).join(',');
  const growth = savePokemonEdit.defaultSpeciesInfo(id)?.growthRate || '-';
  return ['S', id, entry.national || dex?.national || 0, entry.gender ?? 255, clean(entry.name || dex?.name || `#${id}`), types, stats, abilities, learnset, growth].join('\t');
}
const moveLine = m => ['M', m.id, word(m.type), m.power || 0, m.accuracy || 0, m.pp || 0, word(m.category), clean(m.name)].join('\t');
const itemLine = i => ['I', i.id, i.berry ? 1 : 0, i.generation || 3, clean(i.name)].join('\t');

// What the team builder offers with the Fairy type (main.js fairyBattleData, without its setting: a room may have it)
function fairyLines(tables) {
  const fairy = generations.loadFairy(), gen6 = generations.load(6);
  const out = [];
  for (const move of generations.fairyMoves({ ...tables, types: [...tables.types, 'fairy'] })) {
    const data = fairy.newMoves[move.number];
    out.push(moveLine({ id: move.id, name: data.name, type: 'Fairy', power: data.power, accuracy: data.accuracy, pp: data.pp, category: data.category }));
  }
  out.push(['R', ...Object.keys(fairy.moves).map(Number)].join('\t'));
  const idOf = new Map();
  for (const each of tables.species) if (each.national >= 1 && each.national <= 386 && !idOf.has(each.national)) idOf.set(each.national, each.id);
  for (let n = 387; n <= 721; n++) idOf.set(n, generations.speciesId(n));
  const parent = new Map();
  for (const [national, entry] of Object.entries(gen6.species))
    for (const evolution of entry.evolutions || []) if (!parent.has(evolution.into)) parent.set(evolution.into, Number(national));
  const HOW = { tm: 'TM', tutor: 'Tutor', egg: 'Egg', event: 'Event' };
  const own = national => [...(fairy.levelUp[national] || []).map(([level, move]) => [move, `Lv ${level} (Gen 6)`]),
    ...Object.entries(fairy.learnsets[national] || {}).flatMap(([kind, list]) => list.map(move => [move, `${HOW[kind]} (Gen 6)`]))];
  for (let national = 1; national <= 721; national++) {
    const learned = new Map();
    for (let form = national, depth = 0; form && depth < 3; form = parent.get(form), depth++)
      for (const [move, how] of own(form)) if (!learned.has(generations.colosseumMove(move))) learned.set(generations.colosseumMove(move), depth ? 'Earlier form' : how);
    if (learned.size && idOf.has(national)) out.push(['L', idOf.get(national), [...learned].map(([m, h]) => `${m}:${clean(h)}`).join('|')].join('\t'));
  }
  return out;
}

// battle/data.txt from Colosseum's disc
function teamDataText(rom) {
  const data = battleDataLib.readBattleData(rom);
  const disc = pokedex.readPokedex(rom), discById = new Map(disc.map(e => [e.id, e]));
  const out = ['TB\t1'];
  out.push('G\t3');
  for (const [id, entry] of Object.entries(data.species)) {
    const dex = discById.get(Number(id));
    if (!dex) continue;   // (the disc's rows without a Pokémon of its own)
    out.push(speciesLine(Number(id), { ...entry, name: dex.name, national: dex.national }, dex));
  }
  for (const m of data.moves) out.push(moveLine(m));
  for (const i of data.items) out.push(itemLine(i));
  for (const b of data.balls) out.push(['B', b.id, clean(b.name)].join('\t'));
  const tables = pokemonPacks.readGameTables(rom);
  for (const [generation, later] of Object.entries(data.generations || {})) {
    // the generation's own Pokémon as its Pokédex lists them (main.js generationDex, without pictures): types and stats
    const built = generations.build(tables, { battleRules: Number(generation), generationPokemon: generations.pokemonGenerations(Number(generation)) });
    const { pokemon } = pokemonPacks.generationPokemon(tables, built, { listing: true });
    const dexOf = new Map(pokemonPacks.pokedexEntries(pokemon, tables).map((entry, i) => [pokemon[i].id, entry]));
    out.push(`G\t${generation}`);
    for (const [id, entry] of Object.entries(later.species)) out.push(speciesLine(Number(id), entry, dexOf.get(Number(id)) || discById.get(Number(id))));
    for (const m of later.moves) out.push(moveLine(m));
    for (const i of later.items) out.push(itemLine(i));
  }
  try { out.push('G\tfairy', ...fairyLines(tables)); } catch (error) { out.push(`# no Fairy type data: ${clean(error.message)}`); }
  return out.join('\n') + '\n';
}

// battle/import.txt: the PC's online setup (parties.normalize), as teambuild.c's store reads it
function onlineText(online) {
  const o = parties.normalize(online);
  const out = ['TO\t1', `trainer\t${clean(o.trainer)}`, `selected\t${o.selected || ''}`];
  for (const key of ['level', 'size', 'turnTime', 'battleTime', 'battleRules', 'bestOf']) out.push(`${key}\t${o[key]}`);
  for (const key of ['listed', 'crossplay', 'fairy']) out.push(`${key}\t${o[key] ? 1 : 0}`);
  out.push(`format\t${o.format}`);
  for (const [format, changes] of Object.entries(o.custom || {}))
    out.push(['custom', format, ...Object.entries(changes).map(([k, v]) => `${k}=${typeof v === 'boolean' ? (v ? 1 : 0) : v}`)].join('\t'));
  for (const party of o.parties) {
    out.push(['P', party.id, party.generation, clean(party.name)].join('\t'));
    for (const set of party.sets) {
      const hex = [...set.nickname].map(c => c.charCodeAt(0).toString(16).padStart(4, '0')).join('') || '-';
      out.push(['T', set.species, set.item, set.ability, set.nature, set.gender || '-', set.shiny ? 1 : 0, set.friendship, set.ball,
        [0, 1, 2, 3].map(i => set.moves[i] || 0).join(','), set.evs.join(','), set.ivs.join(','), hex].join('\t'));
    }
  }
  return out.join('\n') + '\n';
}

module.exports = { teamDataText, onlineText };
