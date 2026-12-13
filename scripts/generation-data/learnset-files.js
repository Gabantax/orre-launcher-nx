'use strict';

// Makes src/gen3-learnsets.js, src/gen4-learnsets.js, src/gen6-learnsets.js and src/gen7-learnsets.js: the moves each Pokémon
// could know in the third generation, in the fourth, in the sixth (X and Y's rules: its own, and the fourth's brought over),
// and in the seventh (Sun and Moon's: its own, and the sixth's brought over), which the competitive online formats check a party against (src/formats.js, "Only legal Pokémon"). It
// is what the team builder offers (src/battle-data.js):
//   - the third: the disc's own moves, then generations/gen3-learnsets.json (Pokémon Showdown's, made by learnsets.js
//     here: level-up, TM and HM, move tutor, egg and event moves of Ruby, Sapphire, Emerald, FireRed, LeafGreen,
//     Colosseum and XD, and what Smeargle can Sketch), with what each earlier form learned;
//   - the fourth (a party of that generation, which plays under Pokémon Platinum's rules): generations/gen4-learnsets.json
//     (Diamond, Pearl, Platinum, HeartGold and SoulSilver), the third's for a Pokémon brought over from those games, and
//     what each earlier form learned in either.
// So a move the builder marks as learnable is one a room takes, and the other way round. Make learnsets.js's first.
//
// Each file also has how each Pokémon could have come by its moves under its rules (move-sources.json, made by
// move-sources.js from Pokémon Showdown's data and team validator), which formats.js checks a party's moves together
// against, as Showdown's validator does: `sources(species)`. Make move-sources.js's first.
//
// Levels aren't kept: a room sets every Pokémon to its level, as Showdown's level 50 formats do, so a move learned at
// a higher level is still the Pokémon's own. Species and moves are the game's numbers (the Hoenn Pokémon at 277 to 411,
// the fourth generation's 26 past their National Pokédex numbers and its moves 3 past theirs: src/generations.js),
// which the disc gives; the battle code, the main process, the Online page and the room server all read these files,
// so each needs nothing but itself.
//
// usage: node learnset-files.js PATH-TO-DISC.iso
const fs = require('node:fs');
const path = require('node:path');
const { readBattleData } = require('../../src/battle-data');
// How each Pokémon could have come by its moves, each generation's (move-sources.js's)
const MOVE_SOURCES = require('./move-sources.json');

// Each generation's last move by the game's number: Psycho Boost (the game's Shadow moves come after), and Shadow Force.
const FILES = {
  3: { lastMove: 354, least: 386, global: 'coloGen3Learnsets', words: 'third' },
  4: { lastMove: 470, least: 493, global: 'coloGen4Learnsets', words: 'fourth' },
  // generation 6's (X and Y's rules): every move to Hyperspace Fury (624), and the fourth, fifth and sixth's Pokémon
  6: { lastMove: 624, least: 721, global: 'coloGen6Learnsets', words: 'sixth' },
  // generation 7's (Sun and Moon's rules): every move to Light That Burns the Sky (745), and the Pokémon to Zeraora
  7: { lastMove: 745, least: 807, global: 'coloGen7Learnsets', words: 'seventh' }
};

function file(generation, species) {
  const { lastMove, least, global, words } = FILES[generation];
  const lines = [];
  for (const [id, entry] of Object.entries(species).map(([id, entry]) => [Number(id), entry]).sort((a, b) => a[0] - b[0])) {
    if (!entry.learnset.length) continue;
    const learned = [...new Set(entry.learnset.map(([move]) => move).filter(move => move >= 1 && move <= lastMove))].sort((a, b) => a - b);
    lines.push(`    ${id}: '${learned.map(move => move.toString(36).padStart(2, '0')).join('')}',`);
  }
  // the Pokémon with a hidden ability the game plays (generation 6's; an online member's ability 2)
  const hidden = Object.entries(species).filter(([, entry]) => entry.hidden).map(([id]) => Number(id)).sort((a, b) => a - b);
  if (lines.length < least) throw new Error(`The disc gave ${lines.length} Pokémon with moves in generation ${generation}: it should be at least ${least}.`);
  const sources = Object.entries(MOVE_SOURCES[generation]).map(([id, line]) => `    ${id}: '${line}',`);
  const from = generation === 3 ? 'the disc\'s\n// moves and generations/gen3-learnsets.json' : generation === 7 ? 'generations/gen7.json,\n// gen7-learnsets.json, gen6-learnsets.json, gen4-learnsets.json and gen3-learnsets.json' : generation === 6 ? 'generations/gen6.json,\n// gen6-learnsets.json, gen4-learnsets.json and gen3-learnsets.json'
    : 'generations/gen4.json,\n// gen4-learnsets.json and gen3-learnsets.json';
  return `'use strict';

// Made by scripts/generation-data/learnset-files.js from what the team builder offers (src/battle-data.js: ${from}, Pokémon Showdown's data, @pkmn/dex, MIT): change those, and make this
// again. The moves each Pokémon could know in the ${words} generation, by the game's species numbers: each move two
// base-36 digits. Then how each could have come by them, from scripts/generation-data/move-sources.json (${MOVE_SOURCES.source}),
// whose header says how it's written: what src/formats.js checks a party's moves together against.
(function (root) {
  const LEARNSETS = {
${lines.join('\n')}
  };
  const LAST_MOVE = ${lastMove};${hidden.length ? `
  // The Pokémon with a hidden ability the game has, which a member's ability 2 is
  const HIDDEN = new Set([${hidden.join(', ')}]);` : ''}
  const sets = new Map();
  function movesOf(species) {
    if (!sets.has(species)) {
      const packed = LEARNSETS[species] || '', moves = new Set();
      for (let i = 0; i < packed.length; i += 2) moves.add(parseInt(packed.slice(i, i + 2), 36));
      sets.set(species, moves);
    }
    return sets.get(species);
  }
  // Whether the species could know the move in the ${words} generation.
  function learns(species, move) {
    return Number.isInteger(move) && move >= 1 && move <= LAST_MOVE && movesOf(species).has(move);
  }
  // How each could have come by its moves under these rules: what it evolved from, facts about it, its events, how it
  // could learn each move that doesn't go with anything, and the egg moves no father could pass on together
  const SOURCES = {
${sources.join('\n')}
  };
  const EVENT_PLACE = '0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ';
  const parsed = new Map();
  // { id, chain: [species whose learnsets the check walks], gen, prevo, evo, evoMoves, hidden, vc, eventOnly, mother,
  //   base, domain, events: [{ gen, hidden }], moves: Map(move -> { L, E, F, R, D, V, S: [[generation, place]] }),
  //   eggs: Map(generation -> { fail: [[move...]], pass: Set('move.move...') } or a generation whose file has them),
  //   sameEggs } or null for a species with none
  function sources(species) {
    if (!parsed.has(species)) parsed.set(species, Object.prototype.hasOwnProperty.call(SOURCES, species) ? parse(species, SOURCES[species]) : null);
    return parsed.get(species);
  }
  const number = text => parseInt(text, 36);
  function parse(id, line) {
    const [chain = '', facts = '', events = '', moves = '', eggs = ''] = line.split(';');
    const members = chain.replace(/^-/, '').split('.').filter(Boolean).map(number);
    const out = { id, chain: chain.startsWith('-') ? members : [id, ...members], gen: 0, prevo: false, evo: 0, evoMoves: null, hidden: 0,
      vc: false, eventOnly: 0, mother: false, base: id, domain: null, events: [], moves: new Map(), eggs: new Map(), sameEggs: eggs === '^' };
    for (const fact of facts.split(',').filter(Boolean)) {
      const value = fact.slice(1);
      if (fact[0] === 'g') out.gen = Number(value);
      else if (fact[0] === 'p') out.prevo = true;
      else if (fact[0] === 'b') out.evo = number(value);
      else if (fact[0] === 'x') out.evoMoves = new Set(value.match(/../g).map(number));
      else if (fact[0] === 'h') out.hidden = Number(value);
      else if (fact[0] === 'v') out.vc = true;
      else if (fact[0] === 'e') out.eventOnly = number(value);
      else if (fact[0] === 'm') out.mother = true;
      else if (fact[0] === 'c') out.base = number(value);
      else if (fact[0] === 'd') out.domain = value.split('.').map(number);
    }
    for (const [, gen, hidden] of events.matchAll(/(\\d)(h?)/g)) out.events.push({ gen: Number(gen), hidden: hidden === 'h' });
    for (const entry of moves.split(' ').filter(Boolean)) {
      const ways = { L: 0, E: 0, F: 0, R: 0, D: false, V: false, S: [] };
      for (let i = 2; i < entry.length;) {
        const kind = entry[i];
        if (kind === 'D' || kind === 'V') { ways[kind] = true; i++; }
        else if (kind === 'S') { const place = EVENT_PLACE.indexOf(entry[i + 1]); ways.S.push([out.events[place].gen, place]); i += 2; }
        else if (kind === 'U') { ways.S.push([Number(entry[i + 1]), EVENT_PLACE.indexOf(entry[i + 2])]); i += 3; }
        else { ways[kind] = number(entry[i + 1]); i += 2; }
      }
      out.moves.set(number(entry.slice(0, 2)), ways);
    }
    if (!out.sameEggs) for (const part of eggs.split('/').filter(Boolean)) {
      const generation = Number(part[0]);
      if (part[1] === '<') { out.eggs.set(generation, Number(part.slice(2))); continue; }
      const fail = [], pass = new Set();
      for (const group of part.slice(2).split(' ')) {
        const [first, rests] = group.split(':');
        for (const rest of rests.split(',')) {
          const set = [first, ...rest.replace('!', '').match(/../g)].map(number);
          if (rest.endsWith('!')) pass.add(set.sort((a, b) => a - b).join('.'));
          else fail.push(set);
        }
      }
      out.eggs.set(generation, { fail, pass });
    }
    return out;
  }
  const api = { learns, sources, has: species => Object.prototype.hasOwnProperty.call(LEARNSETS, species)${hidden.length ? ', hasHidden: species => HIDDEN.has(species)' : ''} };
  if (typeof module === 'object' && module.exports) module.exports = api;
  else root.${global} = api;
})(typeof self !== 'undefined' ? self : this);
`;
}

function main() {
  const [rom] = process.argv.slice(2);
  if (!rom) throw new Error('usage: node learnset-files.js PATH-TO-DISC.iso');
  const data = readBattleData(rom);
  for (const [generation, species] of [[3, data.species], [4, data.generations[4].species], [6, data.generations[6].species], [7, data.generations[7].species]]) {
    const out = path.join(__dirname, '..', '..', 'src', `gen${generation}-learnsets.js`);
    fs.writeFileSync(out, file(generation, species));
    console.log(`${out}: ${(fs.statSync(out).size / 1024).toFixed(0)} KB`);
  }
}

main();
