'use strict';

// Makes src/generations/gen7.json and gen7-learnsets.json: generation 7's battle rules (Sun, Moon, Ultra Sun and Ultra
// Moon), its Pokémon, moves and abilities, from Pokémon Showdown's generation 7 data (@pkmn/dex, MIT), on generation 6's
// file (gen6.json, which keeps what Showdown hasn't for the first six generations' Pokémon):
//   - each Pokémon's generation 7 types, base stats, abilities and hidden ability, and its level-up, TM, tutor and egg
//     moves in Ultra Sun and Ultra Moon, Sun and Moon (a level-up move at its earliest level);
//   - the Pokémon generation 7 brought (#722-#807, Rowlet to Zeraora: Meltan and Melmetal came with Let's Go and aren't in
//     the 3DS games), each in its base form, with what Showdown hasn't (catch rate, base experience, EV yield, growth
//     rate, friendship) from PokeAPI's tables (BSD-3-Clause, ref/pokeapi);
//   - the forms with stats, types or abilities of their own, each a Pokémon of its own numbered as gen6.json numbers
//     them, its row in the game plus 10000: generation 6's file's (Deoxys' Formes to the Alola forms, 10748-10791), with
//     generation 7's data, then generation 7's (10878 on: Lycanroc's Midnight and Dusk Forms, Oricorio's styles,
//     Necrozma's Dusk Mane and Dawn Wings, Zygarde's 10% Forme, Rockruff's Own Tempo one, Greninja's Battle Bond one).
//     Battle forms (Wishiwashi's School Form, Minior's Meteor Form, Mimikyu's Busted Form, Ultra Necrozma, Zygarde's
//     Complete Forme, Ash-Greninja) and Silvally's types stay the engine's;
//   - each move's generation 7 power, accuracy, PP, type, priority, category, added-effect chance, flags and range;
//     generation 7's own moves (Shore Up to Photon Geyser) are played by the port from Showdown's data and code
//     (host/gen7_moves.inc), and their effect is `SHOWDOWN`. Z-Moves aren't moves of their own (host/gen6_zmove.inc
//     turns a move into one), and Let's Go's moves aren't in the 3DS games;
//   - the abilities generation 7 brought, numbered as Showdown numbers them (the game's are one past);
//   - the mechanics generation 7's rules have on (src/mechanics.js).
// Make gen6.js's first.
//
// usage: node gen7.js [POKEAPI_CSV_DIR]
const fs = require('node:fs');
const path = require('node:path');
const { Dex } = require('@pkmn/dex');
const { inheritsBase, formLevelUp } = require('./form-learnsets');

const OUT = path.join(__dirname, '..', '..', 'src', 'generations');
const POKEAPI = process.argv[2] || path.join(__dirname, '..', '..', '..', 'ref', 'pokeapi');
const FIRST_NEW_SPECIES = 722, LAST_SPECIES = 807, LAST_MOVE = 742, LAST_ABILITY = 233, FIRST_NEW_MOVE = 622, FIRST_NEW_ABILITY = 192;
// a form's number: its row in the game plus 10000 (src/generations.js FIRST_FORM); generation 7's forms' rows come after
// its own Pokémon's (792-877)
const FIRST_FORM = 10000, FIRST_GEN7_FORM = 10878;
const KINDS = { M: 'tm', T: 'tutor', E: 'egg', S: 'event' };
const FLAG_MAP = { contact: 'contact', protect: 'protect', reflectable: 'reflectable', snatch: 'snatch', mirror: 'mirror', sound: 'sound' };
const RANGES = { normal: 'RANGE_SINGLE_TARGET', any: 'RANGE_SINGLE_TARGET', self: 'RANGE_USER', allAdjacentFoes: 'RANGE_ADJACENT_OPPONENTS',
  allAdjacent: 'RANGE_ALL_ADJACENT', allySide: 'RANGE_USER_SIDE', foeSide: 'RANGE_OPPONENT_SIDE', all: 'RANGE_FIELD',
  adjacentAlly: 'RANGE_ALLY', adjacentAllyOrSelf: 'RANGE_USER_OR_ALLY', randomNormal: 'RANGE_RANDOM_OPPONENT', scripted: 'RANGE_SINGLE_TARGET_SPECIAL',
  allies: 'RANGE_USER_SIDE' };
const GROWTH = { 1: 'slow', 2: 'mediumFast', 3: 'fast', 4: 'mediumSlow', 5: 'erratic', 6: 'fluctuating' };
const EV_KEYS = { 1: 'hp', 2: 'attack', 3: 'defense', 4: 'spAttack', 5: 'spDefense', 6: 'speed' };

// generation 7's forms with stats, types or abilities of their own, in their rows' order (10878 on), and the folder the
// 3DS converter makes each one's model in (scripts/3ds2pkx make_pack.py forms/NAME)
const GEN7_FORMS = [['Lycanroc-Midnight', 'midnight-form'], ['Lycanroc-Dusk', 'dusk-form'], ['Rockruff-Dusk', ''],
  ['Oricorio-Pom-Pom', 'pom-pom-style'], ["Oricorio-Pa'u", 'pa-u-style'], ['Oricorio-Sensu', 'sensu-style'],
  ['Necrozma-Dusk-Mane', 'dusk-mane'], ['Necrozma-Dawn-Wings', 'dawn-wings'], ['Zygarde-10%', '10-forme'], ['Greninja-Bond', '']];

function csv(name) {
  const [head, ...rows] = fs.readFileSync(path.join(POKEAPI, `${name}.csv`), 'utf8').trim().split(/\r?\n/);
  const keys = head.split(',');
  return rows.map(line => Object.fromEntries(line.split(',').map((value, i) => [keys[i], value])));
}

function genderOf(species) {
  if (species.gender === 'N') return 'genderless';
  if (species.gender === 'M') return 0;
  if (species.gender === 'F') return 100;
  return Math.round((species.genderRatio?.F ?? 0.5) * 1000) / 10;
}

// a move the 3DS games have (no Z-Move, no Let's Go move, nothing later)
const usumMove = move => move.exists && move.num >= 1 && move.num <= LAST_MOVE && !move.isZ && !move.isMax && (!move.isNonstandard || move.isNonstandard === 'Past');

function moveFields(move) {
  const damaging = move.category !== 'Status';
  const flinches = (move.secondaries || []).some(s => s.volatileStatus === 'flinch');
  const flags = {};
  for (const [ours, theirs] of Object.entries(FLAG_MAP)) flags[ours] = Boolean(move.flags[theirs]);
  return { type: move.type, category: move.category, accuracy: move.accuracy === true ? 0 : move.accuracy, pp: move.pp,
    priority: move.priority, ...flags, kingsRock: damaging && !flinches, description: move.shortDesc };
}

// A move of generation 7 as gen4.json writes one
function moveEntry(move) {
  if (!RANGES[move.target]) throw new Error(`${move.name}: no range for Showdown's target ${move.target}`);
  const damaging = move.category !== 'Status';
  return {
    name: move.name, ...moveFields(move),
    power: damaging && move.basePower === 0 ? 1 : move.basePower, range: RANGES[move.target],
    effect: 'SHOWDOWN', effectChance: move.secondary?.chance ?? 0,
    metronome: Boolean(move.flags.metronome), mimic: !move.flags.failmimic,
    assist: !move.flags.noassist, sleepTalk: !move.flags.nosleeptalk && !move.flags.charge, hm: false
  };
}

// An evolution of generation 7's as gen4.json writes one (src/generations.js evolutionOf turns it into the game's). The
// GameCube games have no clock and no versions: Lycanroc's Midnight Form (night) and Lunala (Moon) come by levelling up
// holding a Moon Stone, Solgaleo (Sun) holding a Sun Stone, from their own levels (25 and 53); a place is a level or an
// item (gen7-colosseum.json, as gen4's).
function evolutionOf(name, dex, formNumber) {
  const s = dex.species.get(name), out = { into: s.forme ? formNumber(s.name) : s.num };
  if (s.name === 'Lycanroc-Midnight') return { ...out, heldItem: 'Moon Stone', level: s.evoLevel, time: 'any' };
  if (s.name === 'Solgaleo') return { ...out, heldItem: 'Sun Stone', level: s.evoLevel, time: 'any' };
  if (s.name === 'Lunala') return { ...out, heldItem: 'Moon Stone', level: s.evoLevel, time: 'any' };
  // (the disc spells it as one word, as the third generation did)
  const item = name => (name === 'Thunder Stone' ? 'Thunderstone' : name);
  if (s.evoType === 'useItem') return { ...out, item: item(s.evoItem) };
  if (s.evoType === 'levelFriendship') return { ...out, friendship: true };
  if (s.evoType === 'trade') return s.evoItem ? { ...out, trade: s.evoItem } : { ...out, trade: true };
  if (s.evoType === 'levelMove') return { ...out, knowsMove: dex.moves.get(s.evoMove).num };
  if (s.evoType === 'levelHold') return { ...out, heldItem: s.evoItem, time: 'any' };
  // Crabrawler at Mount Lanakila, Charjabug in a magnetic field: generation 8's Ice Stone and Thunder Stone
  if (s.evoType === 'levelExtra' && s.evoItem) return { ...out, item: item(s.evoItem) };
  const level = s.evoLevel || 1;
  if (s.gender === 'M' || s.gender === 'F') return { ...out, level, gender: s.gender === 'M' ? 'male' : 'female' };
  return { ...out, level };
}

async function main() {
  const dex = Dex.forGen(7);
  const gen6 = JSON.parse(fs.readFileSync(path.join(OUT, 'gen6.json'), 'utf8'));
  const playable = num => num >= 1 && num <= LAST_MOVE && usumMove(dex.moves.all().find(m => m.num === num) || {});
  const playableSet = new Set(dex.moves.all().filter(usumMove).map(m => m.num));

  // moves: generation 6's entries with generation 7's numbers and flags, then generation 7's
  const moves = {};
  for (const [n, entry] of Object.entries(gen6.moves)) {
    const move = dex.moves.get(entry.name);
    if (!move.exists) throw new Error(`Showdown has no move ${entry.name}`);
    const gen6Target = Dex.forGen(6).moves.get(entry.name).target;
    const range = move.target !== gen6Target && RANGES[move.target] && entry.range !== 'RANGE_SINGLE_TARGET_SPECIAL' ? RANGES[move.target] : entry.range;
    moves[n] = { ...entry, ...moveFields(move), range,
      power: move.basePower === 0 && move.category !== 'Status' ? (entry.power || 1) : move.basePower,
      effectChance: move.secondary?.chance ?? entry.effectChance,
      metronome: Boolean(move.flags.metronome) };
  }
  const newMoveNumbers = [];
  for (let n = FIRST_NEW_MOVE; n <= LAST_MOVE; n++) {
    const move = dex.moves.all().find(m => m.num === n);
    if (!move || !usumMove(move)) continue;
    moves[n] = moveEntry(move);
    newMoveNumbers.push(n);
  }

  // abilities: generation 6's file's, with generation 7's descriptions, then generation 7's
  const abilities = {};
  for (const [n, entry] of Object.entries(gen6.abilities)) {
    const ability = dex.abilities.get(entry.name);
    abilities[n] = { name: entry.name, description: ability.exists ? ability.shortDesc : entry.description };
  }
  for (const ability of dex.abilities.all().filter(a => a.num >= FIRST_NEW_ABILITY && a.num <= LAST_ABILITY).sort((a, b) => a.num - b.num))
    abilities[ability.num] = { name: ability.name, description: ability.shortDesc };

  const speciesRows = new Map(csv('pokemon_species').map(r => [Number(r.id), r]));
  const pokemonRows = new Map(csv('pokemon').filter(r => r.is_default === '1').map(r => [Number(r.species_id), r]));
  const evYields = new Map();
  for (const r of csv('pokemon_stats')) {
    const id = Number(r.pokemon_id);
    if (!evYields.has(id)) evYields.set(id, { hp: 0, attack: 0, defense: 0, speed: 0, spAttack: 0, spDefense: 0 });
    evYields.get(id)[EV_KEYS[r.stat_id]] = Number(r.effort);
  }

  const formNames = [...Object.entries(gen6.species).filter(([n]) => Number(n) >= FIRST_FORM).map(([n, s]) => [Number(n), s.name]),
    ...GEN7_FORMS.map(([name], i) => [FIRST_GEN7_FORM + i, name])];
  const formNumber = name => {
    const found = formNames.find(([, each]) => each === name);
    if (!found) throw new Error(`no form number for ${name}`);
    return found[0];
  };

  const species = {}, learnsets = {};
  let hidden = 0;
  const learnsetOf = async s => {
    const data = await dex.learnsets.get(s.id), levels = new Map(), other = {};
    // (a form with no list of its own learns its base's: Lycanroc's Dusk Form)
    const all = data?.learnset && Object.keys(data.learnset).length ? data : await dex.learnsets.get(dex.species.get(s.baseSpecies).id);
    for (const [id, sources] of Object.entries(all?.learnset || {})) {
      const move = dex.moves.get(id);
      if (!move.exists || !playableSet.has(move.num)) continue;
      for (const source of sources) {
        if (source[0] !== '7') continue;
        if (source[1] === 'L') levels.set(move.num, Math.min(levels.get(move.num) ?? 100, Number(source.slice(2)) || 1));
        else if (KINDS[source[1]]) (other[KINDS[source[1]]] ||= new Set()).add(move.num);
      }
    }
    const levelUp = [...levels].map(([move, level]) => [level, move]).sort((a, b) => a[0] - b[0] || a[1] - b[1]);
    const sorted = set => [...(set || [])].sort((a, b) => a - b);
    return { levelUp, tm: sorted(other.tm), tutor: sorted(other.tutor), egg: sorted(other.egg),
      kinds: Object.fromEntries(Object.entries(other).map(([kind, set]) => [kind, sorted(set)])) };
  };
  const statsOf = s => ({ hp: s.baseStats.hp, attack: s.baseStats.atk, defense: s.baseStats.def, spAttack: s.baseStats.spa,
    spDefense: s.baseStats.spd, speed: s.baseStats.spe });
  const abilitiesOf = s => [s.abilities[0], s.abilities[1]].filter(Boolean);
  // (a special one, Power Construct, as Showdown's S: the hidden one of a Pokémon without one, as an event gives it)
  const hiddenOf = s => s.abilities.H || s.abilities.S;

  // the first six generations' Pokémon: gen6.json's, with generation 7's types, stats, abilities and moves (a Pokémon
  // with no list for generation 7 keeps generation 6's moves: none in the 3DS games is left without one)
  for (const [n, entry] of Object.entries(gen6.species)) {
    if (Number(n) >= FIRST_FORM) continue;
    const s = dex.species.get(entry.name);
    if (!s.exists) throw new Error(`Showdown has no Pokémon ${entry.name}`);
    const learned = await learnsetOf(s);
    const levelUp = learned.levelUp.length ? learned.levelUp : entry.levelUp;
    if (hiddenOf(s)) hidden++;
    species[n] = { ...entry, types: s.types, stats: statsOf(s), abilities: abilitiesOf(s), ...(hiddenOf(s) ? { hidden: hiddenOf(s) } : {}),
      levelUp: formLevelUp(s.name, 7) || levelUp, tm: learned.tm.length ? learned.tm : entry.tm, tutor: learned.tutor.length ? learned.tutor : entry.tutor,
      egg: learned.egg.length ? learned.egg : entry.egg };
    if (!hiddenOf(s)) delete species[n].hidden;
    learnsets[n] = { levelUp, ...(learned.levelUp.length ? learned.kinds : {}) };
  }
  // generation 7's Pokémon
  const evolvesInto = new Map();
  for (const s of dex.species.all()) {
    if (s.num < FIRST_NEW_SPECIES || s.num > LAST_SPECIES || !s.prevo || s.battleOnly || (s.isNonstandard && s.isNonstandard !== 'Past')) continue;   // (not Hisui's)
    const from = dex.species.get(s.prevo);
    const key = from.forme ? formNumber(from.name) : from.num;
    (evolvesInto.get(key) || evolvesInto.set(key, []).get(key)).push(s.name);
  }
  const newEvolutions = key => (evolvesInto.get(key) || []).map(name => evolutionOf(name, dex, formNumber));
  for (let n = FIRST_NEW_SPECIES; n <= LAST_SPECIES; n++) {
    const s = dex.species.all().find(x => x.num === n && !x.forme);
    const api = speciesRows.get(n), mon = pokemonRows.get(n);
    if (!s || !api || !mon) throw new Error(`no data for Pokémon #${n}`);
    const learned = await learnsetOf(s);
    if (hiddenOf(s)) hidden++;
    species[n] = {
      name: s.name, types: s.types, stats: statsOf(s), abilities: abilitiesOf(s), ...(hiddenOf(s) ? { hidden: hiddenOf(s) } : {}),
      gender: genderOf(s), height: Number(mon.height) / 10, weight: Number(mon.weight) / 10, eggGroups: s.eggGroups,
      evolutions: newEvolutions(n), levelUp: learned.levelUp, tm: learned.tm, tutor: learned.tutor, egg: learned.egg,
      catchRate: Number(api.capture_rate), baseExp: Number(mon.base_experience), evYield: evYields.get(Number(mon.id)),
      baseFriendship: Number(api.base_happiness), growthRate: GROWTH[api.growth_rate_id]
    };
    learnsets[n] = { levelUp: learned.levelUp, ...learned.kinds };
  }

  // the forms: generation 6's file's with generation 7's data, then generation 7's own
  for (const [number, name] of formNames) {
    const s = dex.species.get(name), base = species[s.num], old = gen6.species[number];
    if (!s.exists || !base) throw new Error(`no form ${name}`);
    const own = await learnsetOf(s), baseOwn = learnsets[s.num] || { levelUp: [] };
    const inherit = inheritsBase(s, 7);
    const merged = kind => [...new Set([...(inherit ? baseOwn[kind] || [] : []), ...(own.kinds[kind] || [])])].sort((a, b) => a - b);
    const levelUp = own.levelUp.length ? own.levelUp : old?.levelUp?.length ? old.levelUp : baseOwn.levelUp;
    const speciesLevelUp = formLevelUp(s.name, 7) || levelUp;
    const kinds = Object.fromEntries(['tm', 'tutor', 'egg', 'event'].map(kind => [kind, merged(kind)]).filter(([, list]) => list.length));
    const folder = old ? old.folder : GEN7_FORMS.find(([each]) => each === name)[1];
    // its evolutions: generation 6's file's (Pumpkaboo's sizes, the Alola forms'), or generation 7's (Rockruff's Own
    // Tempo one into Lycanroc's Dusk Form)
    const evolutions = old ? old.evolutions : newEvolutions(number);
    species[number] = { ...base, name: s.name, gameName: base.name, formOf: s.num, forme: s.forme, folder,
      types: s.types, stats: statsOf(s), abilities: abilitiesOf(s), ...(hiddenOf(s) ? { hidden: hiddenOf(s) } : {}),
      gender: genderOf(s), height: s.heightm, weight: s.weightkg, evolutions,
      levelUp: speciesLevelUp, tm: kinds.tm || [], tutor: kinds.tutor || [], egg: kinds.egg || [] };
    if (!hiddenOf(s)) delete species[number].hidden;
    learnsets[number] = { levelUp, ...kinds };
  }
  // a female Espurr evolves into Meowstic-F, as generation 6's file has it
  species[677].evolutions = gen6.species[677].evolutions;

  // Smeargle learns any move by Sketch, but those Sketch can't copy
  learnsets[dex.species.get('Smeargle').num].sketch = dex.moves.all()
    .filter(move => usumMove(move) && !move.flags.nosketch && !/^Hidden Power ./.test(move.name))
    .map(move => move.num).sort((a, b) => a - b);

  const lastAbility = Math.max(...Object.keys(abilities).map(Number));
  const lastForm = Math.max(...formNames.map(([n]) => n));
  const data = {
    generation: 7, name: 'Sun and Moon', newSpecies: [FIRST_NEW_SPECIES, LAST_SPECIES],
    // (generation 6's file's forms too, with generation 7's data, so a Pokémon with generation 7's learnsets has its own)
    forms: [Math.min(...formNames.map(([n]) => n)), lastForm], gen7Forms: [FIRST_GEN7_FORM, FIRST_GEN7_FORM + GEN7_FORMS.length - 1],
    newMoves: [355, LAST_MOVE], gen7Moves: newMoveNumbers,
    newAbilities: [gen6.newAbilities[0], lastAbility],
    mechanics: require('../../src/mechanics').preset(7),
    sources: [`Pokémon Showdown's data, generation 7 (@pkmn/dex ${require('@pkmn/dex/package.json').version}, MIT)`,
      'catch rate, base experience, EV yield, growth rate, friendship, heights and weights of the first six generations\' Pokémon: gen6.json',
      'catch rate, base experience, EV yield, growth rate and friendship of generation 7\'s Pokémon: PokeAPI (BSD-3-Clause)'],
    species, moves, abilities
  };
  fs.writeFileSync(path.join(OUT, 'gen7.json'), `${JSON.stringify(data)}\n`);
  fs.writeFileSync(path.join(OUT, 'gen7-learnsets.json'),
    `${JSON.stringify({ source: `Pokémon Showdown's data, generation 7 (@pkmn/dex ${require('@pkmn/dex/package.json').version}, MIT)`, species: learnsets })}\n`);
  console.log(`gen7.json: ${Object.keys(species).length} Pokémon (${hidden} with a hidden ability), ${Object.keys(moves).length} moves (${newMoveNumbers.length} new), ${Object.keys(abilities).length} abilities`);
}

main().catch(error => { console.error(error); process.exit(1); });
