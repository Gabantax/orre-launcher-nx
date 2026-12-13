'use strict';

// "Only legal Pokémon" refuses moves no one Pokémon could have together, as Pokémon Showdown's team validator does
// (src/formats.js moveSourceProblems, on the learnset files' sources: scripts/generation-data/move-sources.js). Each
// Pokémon here was checked with Showdown's own validator (@pkmn/sim 0.10.15, a level 100 Pokémon in its generation's
// OU): scripts/generation-data/compare-legality.js compares the two on thousands of random Pokémon.

const test = require('node:test');
const assert = require('node:assert/strict');
const formats = require('../src/formats');
const gen7Learnsets = require('../src/gen7-learnsets');

const wire = (species, moves, { hidden = false } = {}) => {
  const m = [0, 0, 0, 0];
  moves.forEach((move, i) => { m[i] = move; });
  return [species, 0, 0, 4, hidden ? 2 : 0, 0, 70, m[0], 0, m[1], 0, m[2], 0, m[3], 0, 31, 31, 31, 31, 31, 31, 0, 0, 0, 0, 0, 0, '-'];
};
const MOVES = { 19: 'Fly', 34: 'Body Slam', 38: 'Double-Edge', 44: 'Bite', 51: 'Acid', 57: 'Surf', 68: 'Counter', 82: 'Dragon Rage', 89: 'Earthquake',
  95: 'Hypnosis', 102: 'Mimic', 111: 'Defense Curl', 120: 'Self-Destruct', 122: 'Lick', 124: 'Sludge', 135: 'Soft-Boiled', 148: 'Flash',
  151: 'Acid Armor', 174: 'Curse', 185: 'Feint Attack', 189: 'Mud-Slap', 204: 'Charm', 223: 'Dynamic Punch', 227: 'Encore', 252: 'Fake Out',
  254: 'Stockpile', 262: 'Memento', 270: 'Helping Hand', 273: 'Wish', 286: 'Imprison', 287: 'Refresh', 290: 'Secret Power', 320: 'Grass Whistle',
  344: 'Volt Tackle', 448: 'Captivate', 534: 'Heart Stamp', 588: 'Moonblast', 602: 'Venom Drench' };
const names = { species: id => `#${id}`, move: id => MOVES[id] || `move #${id}` };
const check = (rules, species, moves, options) => formats.movesTogether(species, wire(species, moves, options), rules, names);
const refused = (rules, species, moves, pattern, options) => {
  const problems = check(rules, species, moves, options);
  assert.equal(problems.length, 1, `#${species} ${moves.map(names.move).join(', ')} should be refused`);
  assert.match(problems[0], pattern);
};
const taken = (rules, species, moves, options) => assert.deepEqual(check(rules, species, moves, options), [], `#${species} ${moves.map(names.move).join(', ')}`);

test('Colosseum\'s rules (the third generation): event and egg moves, two events, and egg moves no father passes on', () => {
  // Salamence's Wish is from an event, its Dragon Rage from an egg
  refused(3, 397, [273, 82], /can't have Wish and Dragon Rage together: Wish comes only from an event; Dragon Rage comes only from an egg\./);
  refused(3, 362, [286, 270], /Imprison and Helping Hand together/);
  // Mew's Hypnosis and Feint Attack come from two different events
  refused(3, 151, [95, 185], /Hypnosis and Feint Attack together: they come only from different events\./);
  // no father can pass Curse, Lick and Charm on to a Munchlax-less Snorlax together
  refused(3, 143, [174, 120, 122, 204], /can't have Curse, Lick and Charm together: no father could pass them all on in a Generation 3 egg\./);
  // and what Showdown takes: Pichu's egg moves Volt Tackle and Encore, from a Field-group father (Smeargle)
  taken(3, 25, [344, 227]);
  taken(3, 397, [349, 56, 37]);   // Dragon Dance, Hydro Pump, Thrash: three egg moves one father passes on
  taken(3, 409, [273, 353]);      // Jirachi's Wish and Doom Desire, one event
  taken(3, 143, [174, 120, 122]); // Curse and Lick together are fine
});

test('Platinum\'s rules: a third-generation move with a fourth-generation egg move, and HM moves from Ruby and Sapphire', () => {
  refused(4, 3, [124, 111], /Sludge and Defense Curl together: Sludge comes only from an egg; Defense Curl comes only from Generation 3\./);
  refused(4, 392, [273, 262], /Wish and Memento together/);
  // Magcargo's Refresh came to Slugma in one generation, Acid Armor to Magcargo in another
  refused(4, 219, [287, 151], /can't have Acid Armor with Refresh: they come from different generations of its line\./);
  refused(4, 219, [151, 287], /Acid Armor and Refresh together: Acid Armor comes only from an egg; Refresh comes only from an event\./);
  // Noctowl learned Flash only by HM in the third generation, and HM moves don't come over by Pal Park
  refused(4, 164, [148], /can't bring Flash over from Generation 3: it's an HM move there\./);
  taken(4, 130, [349, 127]);       // Gyarados: Dragon Dance and Waterfall
  taken(4, 487, [423, 228, 403]);  // Weavile: Ice Shard, Pursuit, Night Slash
  taken(4, 494, [420, 273, 406]);  // Togekiss: Nasty Plot, Wish, Air Slash
});

test('X and Y\'s rules: earlier generations\' moves with egg moves, and what Sylveon brings from Eevee', () => {
  refused(6, 225, [38, 252], /Double-Edge and Fake Out together: Double-Edge comes only from Generation 3; Fake Out comes only from an egg\./);
  refused(6, 25, [534, 102], /Heart Stamp and Mimic together: Heart Stamp comes only from an event; Mimic comes only from Generation 3\./);
  // Sylveon evolves by knowing a Fairy-type move, so it keeps only three moves from Eevee
  refused(6, 726, [189, 448, 102, 44], /needs to know a Fairy-type move to evolve, so it can know only 3 other moves/);
  taken(6, 184, [187, 456, 276, 586]);          // Azumarill: Belly Drum, Aqua Jet, Superpower, Play Rough
  taken(6, 149, [245, 349], { hidden: true });  // Multiscale Dragonite: Extreme Speed and Dragon Dance
  taken(6, 689, [416, 397], { hidden: true });  // Gale Wings Talonflame: Brave Bird and Flare Blitz
});

test('Sun and Moon\'s rules: hidden abilities with older moves, and Virtual Console moves', () => {
  refused(7, 36, [135, 588], /has its hidden ability, and could learn Soft-Boiled only before Pokémon had hidden abilities\./, { hidden: true });
  refused(7, 89, [286, 223], /Imprison and Dynamic Punch together: Imprison comes only from an egg; Dynamic Punch comes only from a Virtual Console transfer\./, { hidden: true });
  refused(7, 186, [287, 68], /Refresh and Counter together/);
  refused(7, 109, [254, 602, 290], /Stockpile, Venom Drench and Secret Power together/);
  // Body Slam came only in the third generation (or by Virtual Console, which Cacnea isn't from), so its egg moves are
  // from a third-generation egg, where no father has both
  refused(7, 344, [51, 320, 34], /Acid and Grass Whistle together: no father could pass them all on in a Generation 3 egg\./);
  taken(7, 344, [51, 320]);
  taken(7, 25, [344, 57]);              // Pikachu: Volt Tackle and Surf
  taken(7, 26, [344, 19]);              // Raichu: Volt Tackle and Fly
  taken(7, 499, [423, 559, 89, 449]);   // Mamoswine: Ice Shard, Icicle Crash, Earthquake, Stealth Rock
  taken(7, 36, [135, 588]);             // Clefable without its hidden ability can have Soft-Boiled
});

test('a room\'s "Only legal Pokémon" refuses the moves together, and a room without it takes them', () => {
  const party = [397, 25, 130, 143];
  const members = [wire(397, [273, 82]), wire(25, [344, 227]), wire(130, [349, 127]), wire(143, [174, 120])];
  const legal = formats.normalize({ format: 'orre', battleRules: 3 });
  assert.equal(legal.legal, true);
  const problems = formats.problems(legal, party, members, names);
  assert.ok(problems.some(text => /^#397 can't have Wish and Dragon Rage together/.test(text)), problems.join('\n'));
  assert.equal(problems.filter(text => /together|father|event/.test(text)).length, 1);
  assert.deepEqual(formats.problems({ ...legal, legal: false }, party, members, names).filter(text => /together/.test(text)), []);
});

test('the learnset files still say which moves each Pokémon can learn, and now how', () => {
  assert.equal(gen7Learnsets.learns(25, 344), true);
  assert.equal(gen7Learnsets.learns(25, 1000), false);
  const pikachu = gen7Learnsets.sources(25);
  assert.deepEqual(pikachu.chain, [25, 172]);   // Pikachu, then Pichu
  const pichu = gen7Learnsets.sources(172);
  assert.ok(pichu.moves.get(344).R > 0, 'Pichu has Volt Tackle one of a kind in generation 7');
  assert.equal(gen7Learnsets.sources(100000), null);
});

test('forms only inherit moves from a base whose learnset they share', () => {
  for (const gen of [6, 7]) {
    const data = require(`../src/gen${gen}-learnsets`);
    for (const cloak of [751, 752]) {
      assert.equal(data.learns(cloak, 450), false); // Grass Knot
      assert.equal(data.learns(cloak, 94), true);   // Psychic
    }
    for (const fusion of [764, 765]) {
      assert.equal(data.learns(fusion, 184), false); // Scary Face
      assert.equal(data.learns(fusion, 552), false); // Glaciate
    }
    assert.equal(data.learns(753, 85), true); // Heat Rotom inherits Thunderbolt
  }
  assert.equal(gen7Learnsets.learns(878, 532), false); // Midnight Lycanroc, Drill Run
});
