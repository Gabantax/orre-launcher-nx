'use strict';

// Checks "Only legal Pokémon"'s moves-together check (src/formats.js movesTogether, on move-sources.json) against Pokémon
// Showdown's own team validator (@pkmn/sim, MIT) on random Pokémon: for each battle rules, COUNT Pokémon of the game's
// species with four moves each could learn (src/genN-learnsets.js), about half of them drawn from the moves with limits
// (egg, event and earlier generations' moves), some with their hidden ability. Showdown checks each as a level 100
// Pokémon of its generation's OU (the rooms' level is checked as Showdown's level 50 formats do: at 100), with the event
// conditions the rooms don't check (shininess, nature, IVs, ability, gender, ball) left out, and only its problems about
// moves count. Prints how often the two agree, the Pokémon they don't, and apart from those the Pokémon with a move
// Showdown refuses even on its own that the learnsets take (a form's own learnset, the disc's moves), which are the
// learnsets' to settle rather than the moves together. SHOW_REFUSED=N prints N Pokémon both refuse.
//
// usage: node compare-legality.js [COUNT] [SEED]
const { Dex, TeamValidator } = require('@pkmn/sim');
const formats = require('../../src/formats');
const transfer = require('../../src/generations/gen4-transfer.json');
const gen7 = require('../../src/generations/gen7.json');

const COUNT = Number(process.argv[2]) || 2000;
let seed = Number(process.argv[3]) || 1;
const random = () => { seed = (Math.imul(seed, 1103515245) + 12345) & 0x7fffffff; return seed / 2147483648; };
const pick = list => list[Math.floor(random() * list.length)];
const RULES = { 3: { format: 'gen3ou', lastMove: 354 }, 4: { format: 'gen4ou', lastMove: 470 }, 6: { format: 'gen6ou', lastMove: 624 }, 7: { format: 'gen7ou', lastMove: 745 } };
const NATIONAL_OF_HOENN = new Map(Object.entries(transfer.species).map(([national, game]) => [game, Number(national)]));
function showdownOf(id) {
  if (id <= 251) return id;
  if (id >= 277 && id <= 411) return NATIONAL_OF_HOENN.get(id);
  if ((id >= 748 && id <= 791) || id >= 878) return gen7.species[10000 + id].name;
  if (id >= 792) return id - 70;
  return id - 26;
}
// What the rooms don't check of an event (src/formats.js eventProblem)
const original = TeamValidator.prototype.validateEvent;
TeamValidator.prototype.validateEvent = function (set, setSources, eventData, ...rest) {
  const { shiny, gender, nature, ivs, perfectIVs, abilities, pokeball, level, japan, ...kept } = eventData;
  return original.call(this, set, setSources, kept, ...rest);
};
const MOVE_PROBLEM = /move|egg|event|hidden ability|incompatible|learn|sketch|defog|evolve|dream world|virtual console|transferred|must (not )?have|from gen|only obtainable/i;
const NOT_MOVES = /banned|tagged|uber|EVs|unreleased|Hidden Power|nickname|is not obtainable at levels|to be evolved|revert to its/i;

function run(generation) {
  const { format, lastMove } = RULES[generation];
  const validator = new TeamValidator(format), dex = validator.dex;
  const learnsets = require(`../../src/gen${generation}-learnsets`);
  const byNumber = new Map();
  for (const each of dex.species.all()) if (!each.forme && each.num >= 1 && !byNumber.has(each.num)) byNumber.set(each.num, each);
  const moveOf = new Map();
  for (const move of dex.moves.all()) if (move.num >= 1 && !move.isZ && !move.isMax && move.exists && !move.isNonstandard) moveOf.set(move.num >= 355 ? move.num + 3 : move.num, move);
  const pool = [];
  for (let id = 1; id <= 887; id++) {
    if (!learnsets.has(id)) continue;
    const name = showdownOf(id), species = typeof name === 'number' ? byNumber.get(name) : dex.species.get(name);
    if (!species?.exists || species.isNonstandard || species.gen > generation) continue;
    const moves = [];
    for (let move = 1; move <= lastMove; move++) if (learnsets.learns(id, move) && moveOf.has(move)) moves.push(move);
    const unique = moves;
    if (unique.length < 4) continue;
    const record = learnsets.sources(id);
    const limited = record ? [...new Set(record.chain.flatMap(member => [...(learnsets.sources(member)?.moves.keys() || [])]))].filter(move => unique.includes(move)) : [];
    pool.push({ id, species, moves: unique, limited, hidden: generation >= 6 && learnsets.hasHidden?.(id) && species.abilities.H });
  }
  const tally = { both: 0, neither: 0, oursOnly: 0, showdownOnly: 0, single: 0 };
  const examples = [], singles = [], refused = [];
  const names = { species: id => pool.find(each => each.id === id)?.species.name || `#${id}`, move: id => moveOf.get(id)?.name || `#${id}` };
  for (let n = 0; n < COUNT; n++) {
    const entry = pick(pool), moves = new Set();
    while (moves.size < 4) moves.add(entry.limited.length && random() < 0.5 ? pick(entry.limited) : pick(entry.moves));
    const list = [...moves], hidden = Boolean(entry.hidden) && random() < 0.3;
    let ability = hidden ? entry.species.abilities.H : entry.species.abilities[0];
    if (generation === 4) ability = Object.values(entry.species.abilities).find(name => dex.abilities.get(name).gen <= 3 && name !== entry.species.abilities.H) || ability;
    const set = { species: entry.species.name, name: entry.species.name, moves: list.map(move => moveOf.get(move).id), ability, level: 100, item: '',
      nature: 'Hardy', evs: { hp: 4, atk: 0, def: 0, spa: 0, spd: 0, spe: 0 }, ivs: { hp: 31, atk: 31, def: 31, spa: 31, spd: 31, spe: 31 } };
    const showdown = (validator.validateSet(set, {}) || []).filter(text => MOVE_PROBLEM.test(text) && !NOT_MOVES.test(text));
    // a single move Showdown refuses alone, which the learnsets take (the disc's or a form's own): not the combinations'
    const alone = list.filter(move => {
      const single = (validator.validateSet({ ...set, moves: [moveOf.get(move).id] }, {}) || []).filter(text => MOVE_PROBLEM.test(text) && !NOT_MOVES.test(text));
      return single.length > 0;
    });
    const wire = [entry.id, 0, 0, 4, hidden ? 2 : 0, 0, 70, list[0], 0, list[1], 0, list[2], 0, list[3], 0, 31, 31, 31, 31, 31, 31, 0, 0, 0, 0, 0, 0, '-'];
    const ours = formats.movesTogether(entry.id, wire, generation, names);
    // a move Showdown refuses even alone, which the learnsets take (a form's own learnset, the disc's moves): the
    // learnsets' to settle, not the moves together, so counted apart when ours takes it
    if (alone.length && !ours.length) {
      tally.single++;
      if (singles.length < 8) singles.push(`${entry.species.name}${hidden ? ' (hidden ability)' : ''}: ${alone.map(names.move).join(', ')}: ${showdown.join(' ')}`);
      continue;
    }
    const key = ours.length && showdown.length ? 'both' : ours.length ? 'oursOnly' : showdown.length ? 'showdownOnly' : 'neither';
    tally[key]++;
    if (key === 'both' && process.env.SHOW_REFUSED && refused.length < Number(process.env.SHOW_REFUSED)) refused.push(`${entry.species.name}${hidden ? ' (hidden ability)' : ''} [${entry.id}: ${list.join(', ')}]: ${list.map(names.move).join(', ')}\n    ours: ${ours.join(' ')}\n    Showdown: ${showdown.join(' ')}`);
    if ((key === 'oursOnly' || key === 'showdownOnly') && examples.length < 15) examples.push(`${entry.species.name}${hidden ? ' (hidden ability)' : ''}: ${list.map(names.move).join(', ')}\n    ours: ${ours.join(' ') || '-'}\n    Showdown: ${showdown.join(' ') || '-'}`);
  }
  const compared = tally.both + tally.neither + tally.oursOnly + tally.showdownOnly;
  console.log(`generation ${generation}: ${compared} compared, agree ${tally.both + tally.neither} (${tally.both} refused by both, ${tally.neither} taken by both), refused only by ours ${tally.oursOnly}, only by Showdown ${tally.showdownOnly}; ${tally.single} more with a move Showdown refuses even alone, which the learnsets take`);
  for (const text of singles) console.log(`  alone: ${text}`);
  for (const text of examples) console.log(`  ${text}`);
  for (const text of refused) console.log(`  refused: ${text}`);
  return tally;
}

for (const generation of (process.env.RULES || '3,4,6,7').split(',').map(Number)) run(generation);
