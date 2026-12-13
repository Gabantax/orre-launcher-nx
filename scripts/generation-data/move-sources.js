'use strict';

// Makes move-sources.json here: how each Pokémon could have come by its moves under each of the online rooms' battle
// rules (Colosseum's: the third generation; Platinum's: the fourth; X and Y's: the sixth; Sun and Moon's: the seventh),
// from Pokémon Showdown's data and team validator (@pkmn/sim, MIT), so that "Only legal Pokémon" (src/formats.js) can
// refuse the moves no one Pokémon could have together, as Showdown's validator does: moves from two different events,
// an event move with an egg move, egg moves no father could pass on together, a move only an earlier generation
// taught with an egg move only a later one has, and so on. learnset-files.js puts each generation's part in its
// src/genN-learnsets.js, whose check (formats.js moveSourceProblems) follows Showdown's validator step by step.
//
// Only what the check needs is kept. A move a Pokémon learns by level, TM or tutor in the rules' own generation goes
// with anything (Showdown's validator stops there), so it isn't listed for that Pokémon unless one it evolves into needs
// to know it can. Levels aren't kept: a room plays at level 50 or 100 as Showdown's level 50 formats do (VGC, Battle
// Stadium), which check a Pokémon as at level 100, so every level-up move and every event's level is within reach.
// Of an event, the generation and whether its Pokémon has its hidden ability are kept (its shininess, nature, IVs,
// ability and gender aren't: the rooms don't check those).
//
// Which fathers could pass on a set of egg moves together (Showdown's findEggMoveFathers, with its chain breeding) is
// worked out here, by Showdown's own code, for every two, three and four of a species' egg moves from each generation
// where breeding limits them (the third to the fifth, and the later ones for a species whose mother is another:
// Volbeat's, Nidoran♂'s), and the sets no father could pass on are kept.
//
// Species and moves are the game's numbers (src/generations.js): the Hoenn Pokémon at 277 to 411 (gen4-transfer.json),
// the fourth to sixth generations' Pokémon 26 past their National Pokédex numbers, the seventh's 70 past, the forms
// with rows of their own (748-791, 878-887) by gen7.json's names, and moves past Psycho Boost 3 past theirs.
//
// Each species' line (src/genN-learnsets.js reads it), ';'-separated:
//   0. the Pokémon whose learnsets Showdown's validator walks for it, after itself, each one it evolved from (or its
//      base form's) ('.'-separated base-36 numbers); '-' first where its own isn't one of them (a form without a
//      learnset of its own);
//   1. facts, ','-separated: gN its generation; p it has a pre-evolution in Showdown's data; bN what it evolves into
//      first; xMM.. the moves it needs to know to evolve (Mamoswine's AncientPower, Sylveon's Fairy-type moves); hN the
//      generation its hidden ability came in; v it has its hidden ability from a Virtual Console transfer; eN the
//      Pokémon whose events it can only come from (an event-only Pokémon); m its mother is of another species (Volbeat,
//      Nidoran♂), so later generations limit its egg moves too; cN its base form; dN.N the line Showdown follows to
//      match its moves' generations (its pre-evolutions), where that isn't the learnsets' line;
//   2. its own events, one each: the generation, and h where its Pokémon has its hidden ability;
//   3. its moves, ' '-separated: the move (two base-36 digits) and how it could learn it: L (level, TM or tutor), E (an
//      egg), F (an egg, from a father only: its mother's species can't pass it on) or R (one of a kind: Shedinja's,
//      Rotom's forms', Volt Tackle's), each with the generations as a base-36 digit (1 the third, 2 the fourth, 4 the
//      fifth, 8 the sixth, g the seventh, added up); D (the Dream World); V (a Virtual Console transfer); and S with the
//      event's place in its events (0-9, a-z, A-Z), once for each event (U, the generation and its place, where Showdown
//      has the move from it in another generation than the event's own);
//   4. the egg moves no father could pass on together, '/'-separated by generation: the generation, '=', then the sets
//      ' '-separated by their first move: that move, ':', and the rest of each set ','-separated; a set ending '!' is
//      one a father can pass on although part of it can't be; or the generation, '<' and the rules whose file has the
//      same for that generation's eggs (the fourth's or the sixth's); or '^' where they're all those of the Pokémon it
//      evolved from (the second in 0).
//
// usage: node move-sources.js [CACHE.json]   (CACHE: where to keep the father searches between runs)
const fs = require('node:fs');
const path = require('node:path');
const { Dex, TeamValidator } = require('@pkmn/sim');
const transfer = require('../../src/generations/gen4-transfer.json');
const gen7 = require('../../src/generations/gen7.json');

// Each battle rules' Showdown format, last move by Showdown's number, and the game's species (the forms past 747)
const RULES = {
  3: { format: 'gen3ou', lastMove: 354, species: [[1, 251], [277, 411]] },
  4: { format: 'gen4ou', lastMove: 467, species: [[1, 251], [277, 411], [413, 519]] },
  6: { format: 'gen6ou', lastMove: 621, species: [[1, 251], [277, 411], [413, 791]] },
  7: { format: 'gen7ou', lastMove: 742, species: [[1, 251], [277, 411], [413, 887]] }
};
const EVENT_INDEX = '0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ';
const LAST_EGG_LIMIT = 5;   // the last generation whose eggs get their egg moves from the father alone
const NATIONAL_OF_HOENN = new Map(Object.entries(transfer.species).map(([national, game]) => [game, Number(national)]));
const b36 = n => n.toString(36);
const moveCode = n => n.toString(36).padStart(2, '0');
const gameMove = num => (num >= 355 ? num + 3 : num);
const genBit = gen => 1 << (gen - 3);

// The game's species number as Showdown names it: a National Pokédex number, or a form's name
function showdownOf(id) {
  if (id <= 251) return id;
  if (id >= 277 && id <= 411) return NATIONAL_OF_HOENN.get(id);
  if ((id >= 748 && id <= 791) || id >= 878) return gen7.species[10000 + id].name;
  if (id >= 792) return id - 70;
  return id - 26;
}

function make(generation, cache) {
  const { format, lastMove, species: ranges } = RULES[generation];
  const validator = new TeamValidator(format), dex = validator.dex;
  const byNumber = new Map();
  for (const each of dex.species.all()) if (!each.forme && each.num >= 1 && !byNumber.has(each.num)) byNumber.set(each.num, each);
  const ids = ranges.flatMap(([first, last]) => Array.from({ length: last - first + 1 }, (_, i) => first + i));
  const speciesOf = new Map(), gameOf = new Map();
  for (const id of ids) {
    const name = showdownOf(id);
    const each = typeof name === 'number' ? byNumber.get(name) : dex.species.get(name);
    if (!each?.exists) throw new Error(`Showdown has no species for the game's #${id} (${name})`);
    speciesOf.set(id, each);
    gameOf.set(each.id, id);
  }
  const plays = each => each.exists && !each.isNonstandard && each.gen <= generation;
  const gameId = each => {
    if (!gameOf.has(each.id)) throw new Error(`${each.name} (in a learnset chain) isn't one of the game's species`);
    return gameOf.get(each.id);
  };
  const moveId = name => {
    const move = dex.moves.get(name);
    return move.exists && move.num >= 1 && move.num <= lastMove ? gameMove(move.num) : 0;
  };
  const fairyMoves = dex.moves.all().filter(move => move.type === 'Fairy' && move.num >= 1 && move.num <= lastMove && !move.isZ && !move.isMax)
    .map(move => gameMove(move.num)).sort((a, b) => a - b);

  // each species' own ways to learn each move: game move -> { L, E, F, R: generation masks, D, V, S: [event places] }
  const own = new Map(), chains = new Map(), domains = new Map(), eventsOf = new Set(), showdownMove = new Map();
  const ownOf = (id, learnset, member) => {
    if (own.has(id)) return own.get(id);
    const moves = new Map();
    const sketch = Boolean(learnset.sketch);
    for (const [name, sources] of Object.entries(learnset)) {
      const move = dex.moves.get(name), game = moveId(name);
      if (!game) continue;
      showdownMove.set(game, move.id);
      const ways = { L: 0, E: 0, F: 0, R: 0, D: false, V: false, S: [] };
      for (const source of sources) {
        const sourceGen = Number(source[0]), kind = source[1];
        if (sourceGen > generation || sourceGen < 3) continue;
        if ('LMT'.includes(kind)) ways.L |= genBit(sourceGen);
        else if (kind === 'E') {
          const fatherOnly = sourceGen >= 6 && member.mother && !validator.motherCanLearn(dex.toID(member.mother), move.id);
          ways[fatherOnly ? 'F' : 'E'] |= genBit(sourceGen);
        } else if (kind === 'S') {
          const place = Number(source.slice(2)), event = dex.species.getLearnsetData(member.id).eventData[place];
          ways.S.push(event.generation === sourceGen ? place : [sourceGen, place]);
          eventsOf.add(id);
        } else if (kind === 'D') ways.D = true;
        else if (kind === 'V') ways.V = true;
        else if (kind === 'R') ways.R |= genBit(sourceGen);
      }
      // Smeargle Sketches any move but those Sketch can't copy: those go with anything
      if (sketch && !move.flags.nosketch && !move.isZ && !move.isMax) ways.L |= genBit(generation);
      if (ways.L || ways.E || ways.F || ways.R || ways.D || ways.V || ways.S.length) moves.set(game, ways);
    }
    own.set(id, moves);
    return moves;
  };

  const playing = ids.filter(id => plays(speciesOf.get(id)));
  for (const id of playing) {
    const species = speciesOf.get(id);
    // the learnset chain as Showdown's checkCanLearn walks it (a form that can't inherit its line's moves stops it)
    const chain = [];
    for (const entry of dex.species.getFullLearnset(species.id)) {
      if (dex.species.eggMovesOnly(entry.species, species)) break;
      const member = gameId(entry.species);
      ownOf(member, entry.learnset, entry.species);
      chain.push(member);
    }
    chains.set(id, chain);
    // the line checkCanLearn matches generations along (learnsetDomain): the species (or its base form, without a
    // learnset of its own) and each pre-evolution
    const domain = [];
    let next = species;
    if (!dex.species.getLearnsetData(next.id).learnset) next = dex.species.get(next.changesFrom || next.baseSpecies);
    // (a pre-evolution from a later generation adds nothing: its generations are past the rules')
    while (next?.name && next.gen <= generation) {
      domain.push(gameId(next));
      next = dex.species.get(next.prevo);
    }
    domains.set(id, domain);
  }
  // which moves to list: each Pokémon's limited ones (any but its own level-up, TM and tutor moves of the generation),
  // for it and each one in its chain that has a way to them; and, for the first in a chain, any move a later one in
  // it lists, so the check can tell it's one of its own
  const listed = new Map(playing.map(id => [id, new Set()]));
  for (const id of chains.keys()) for (const member of [...chains.get(id), ...domains.get(id)]) if (!listed.has(member)) listed.set(member, new Set());
  const free = (member, move) => (own.get(member).get(move)?.L & genBit(generation)) > 0;
  for (const [id, chain] of chains) {
    const limited = new Set();
    for (const member of chain) for (const move of own.get(member).keys()) if (!free(chain[0], move)) limited.add(move);
    for (const member of chain) for (const move of limited) if (own.get(member).has(move)) listed.get(member).add(move);
  }
  for (let changed = true; changed;) {
    changed = false;
    for (const chain of chains.values()) {
      for (const member of chain.slice(1)) for (const move of listed.get(member)) {
        if (own.get(chain[0]).has(move) && !listed.get(chain[0]).has(move)) { listed.get(chain[0]).add(move); changed = true; }
      }
    }
  }

  const facts = new Map(), eggs = new Map();
  let limitedMoves = 0, eggSets = 0, checks = 0;
  const factsOf = id => {
    if (facts.has(id)) return facts.get(id);
    const species = speciesOf.get(id), out = [`g${species.gen}`];
    if (species.prevo) out.push('p');
    if (species.evos.length && gameOf.has(dex.toID(species.evos[0]))) out.push(`b${b36(gameOf.get(dex.toID(species.evos[0])))}`);
    if (species.evoType === 'levelMove') out.push(`x${moveCode(moveId(species.evoMove))}`);
    if (species.id === 'sylveon') out.push(`x${fairyMoves.map(moveCode).join('')}`);
    if (generation >= 6) {
      for (let g = 5; g <= generation; g++) {
        if (Dex.forGen(g).species.get(species.name).abilities.H) { out.push(`h${g}`); break; }
      }
      const g7 = species.gen > 2 && species.prevo ? species.prevo : species.id;
      if (generation === 7 && Dex.forGen(7).species.get(g7).abilities.H) out.push('v');
    }
    const eventOnly = plays(species) && validator.getEventOnlyData(species);
    if (eventOnly) { out.push(`e${b36(gameId(eventOnly.species))}`); eventsOf.add(gameId(eventOnly.species)); }
    if (species.mother) out.push('m');
    if (species.baseSpecies !== species.name) out.push(`c${b36(gameId(dex.species.get(species.baseSpecies)))}`);
    const chain = chains.get(id), domain = domains.get(id);
    if (chain && domain && domain.join('.') !== (chain[0] === id ? chain : [id, ...chain]).join('.')) out.push(`d${domain.map(b36).join('.')}`);
    facts.set(id, out.join(','));
    return facts.get(id);
  };

  // egg moves no father could pass on together, for each species that plays
  for (const id of playing) {
    const species = speciesOf.get(id), chain = chains.get(id), parts = new Map();
    for (let eggGen = 3; eggGen <= generation; eggGen++) {
      if (eggGen > LAST_EGG_LIMIT && !species.mother) break;
      const candidates = new Map();
      for (const member of chain) {
        for (const [move, ways] of own.get(member)) if ((ways.E | ways.F) & genBit(eggGen)) candidates.set(move, showdownMove.get(move));
      }
      if (candidates.size < 2) continue;
      const list = [...candidates].sort((a, b) => a[0] - b[0]);
      const key = `${generation}/${species.id}/${eggGen}/${list.map(([move]) => move).join('.')}`;
      if (!cache.has(key)) cache.set(key, eggFailures(validator, species, eggGen, list, () => checks++));
      const failing = cache.get(key);
      eggSets += failing.length;
      if (failing.length) parts.set(eggGen, grouped(failing));
    }
    eggs.set(id, parts);
  }

  const lines = {};
  const all = [...new Set([...listed.keys(), ...eventsOf, ...playing])].sort((a, b) => a - b);
  for (const id of all) {
    const chain = chains.get(id) || [];
    const chainText = chain[0] === id ? chain.slice(1).map(b36).join('.') : chain.length ? `-${chain.map(b36).join('.')}` : '';
    const moves = [...(listed.get(id) || [])].sort((a, b) => a - b).map(move => {
      const ways = own.get(id).get(move);
      limitedMoves++;
      let text = moveCode(move);
      for (const kind of ['L', 'E', 'F', 'R']) if (ways[kind]) text += kind + b36(ways[kind]);
      if (ways.D) text += 'D';
      if (ways.V) text += 'V';
      for (const place of ways.S) text += Array.isArray(place) ? `U${place[0]}${EVENT_INDEX[place[1]]}` : `S${EVENT_INDEX[place]}`;
      return text;
    }).join(' ');
    const events = eventsOf.has(id) ? (dex.species.getLearnsetData(speciesOf.get(id).id).eventData || [])
      .map(event => `${event.generation}${event.isHidden ? 'h' : ''}`).join('') : '';
    const factText = factsOf(id);
    // a species no chain, event or move of these rules needs isn't listed
    if (!chainText && !moves && !events && !eggs.get(id)?.size && !/(^|,)[ehxd]/.test(factText) && !listed.has(id)) continue;
    lines[id] = [chainText, factText, events, moves];
  }
  console.log(`generation ${generation}: ${Object.keys(lines).length} species, ${limitedMoves} moves listed, ${eggSets} egg move sets no father passes on (${checks} father searches run)`);
  return { lines, eggs, chains };
}

// Each species' egg move sets as its line's last part: those of a generation of eggs the same under earlier rules'
// file (the fourth's for the third and fourth generations' eggs, the sixth's under the seventh's rules) as '3<4', and
// '^' where they're all those of the Pokémon it evolved from.
function eggText(made, generation, id) {
  const parts = made[generation].eggs.get(id) || new Map();
  const texts = [...parts].map(([eggGen, text]) => {
    const earlier = generation === 7 ? 6 : generation === 6 && eggGen <= 4 ? 4 : 0;
    return earlier && made[earlier].eggs.get(id)?.get(eggGen) === text ? `${eggGen}<${earlier}` : `${eggGen}=${text}`;
  });
  return texts.join('/');
}

// The sets of two to four of `candidates` ([game move, Showdown id]) no father could pass on together to `species` in a
// generation `eggGen` egg, as Showdown's validator finds fathers (findEggMoveFathers: it takes the moves in the order
// the Pokémon knows them; these are in the game's order). Its search isn't monotone (a third move can let a father
// chain-breed two it couldn't), so a set a father can pass on although part of it can't be is kept, marked '!'.
function eggFailures(validator, species, eggGen, candidates, count) {
  const failing = [];
  const subsets = (from, size, start = 0, chosen = [], all = []) => {
    if (chosen.length === size) { all.push(chosen); return all; }
    for (let i = start; i < from.length; i++) subsets(from, size, i + 1, [...chosen, from[i]], all);
    return all;
  };
  for (let size = 2; size <= 4; size++) {
    for (const set of subsets(candidates, size)) {
      count();
      const key = set.map(([game]) => moveCode(game)).join('');
      const ok = validator.findEggMoveFathers(`${eggGen}E`, species, { limitedEggMoves: set.map(([, id]) => id) });
      const partFails = size > 2 && failing.some(text => !text.endsWith('!') && containsAll(key, text));
      if (!ok && !partFails) failing.push(key);
      else if (ok && partFails) failing.push(`${key}!`);
    }
  }
  return failing;
}
// Whether the moves `set` (concatenated codes) has every one of `part`'s
function containsAll(set, part) {
  const codes = new Set(set.match(/../g));
  return part.match(/../g).every(code => codes.has(code));
}
// Sets as 'first:rest,rest first:rest'
function grouped(sets) {
  const groups = new Map();
  for (const set of sets) {
    const first = set.slice(0, 2);
    if (!groups.has(first)) groups.set(first, []);
    groups.get(first).push(set.slice(2));
  }
  return [...groups].map(([first, rests]) => `${first}:${rests.join(',')}`).join(' ');
}

function main() {
  const cacheFile = process.argv[2];
  const cache = new Map(cacheFile && fs.existsSync(cacheFile) ? Object.entries(JSON.parse(fs.readFileSync(cacheFile, 'utf8'))) : []);
  const version = JSON.parse(fs.readFileSync(path.join(__dirname, 'node_modules', '@pkmn', 'sim', 'package.json'), 'utf8')).version;
  const out = { source: `Pokémon Showdown's data and team validator (@pkmn/sim ${version}, MIT)` };
  const made = {};
  for (const generation of Object.keys(RULES).map(Number)) made[generation] = make(generation, cache);
  for (const generation of Object.keys(RULES).map(Number)) {
    const { lines, chains } = made[generation];
    out[generation] = {};
    for (const [id, parts] of Object.entries(lines)) {
      const chain = chains.get(Number(id)) || [];
      let egg = eggText(made, generation, Number(id));
      if (egg && chain.length > 1 && chain[0] === Number(id) && eggText(made, generation, chain[1]) === egg) egg = '^';
      out[generation][id] = [...parts, egg].join(';').replace(/;+$/, '');
    }
  }
  if (cacheFile) fs.writeFileSync(cacheFile, JSON.stringify(Object.fromEntries(cache)));
  const file = path.join(__dirname, 'move-sources.json');
  fs.writeFileSync(file, `${JSON.stringify(out, null, 1)}\n`);
  console.log(`${file}: ${(fs.statSync(file).size / 1024).toFixed(0)} KB`);
}

main();
