'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const parties = require('../src/parties');

test('a first run has no parties and the default rules', () => {
  assert.deepEqual(parties.normalize(undefined),
    { trainer: 'Trainer', parties: [], selected: null, level: 50, size: 6, turnTime: 0, battleTime: 0, listed: true, crossplay: true, crossplayChosen: false, battleRules: 3, fairy: false, mechanics: {}, format: 'casual',
      custom: {}, bestOf: 1, music: {} });
});

test('each game keeps the song its online battles play, a sound id, or none for the game\'s own', () => {
  assert.deepEqual(parties.normalize({ music: { colosseum: 23, xd: 1125 } }).music, { colosseum: 23, xd: 1125 });
  assert.deepEqual(parties.normalize({ music: { colosseum: 0, xd: '7', other: 5 } }).music, {});
  assert.deepEqual(parties.normalize({ music: { colosseum: 70000, xd: 2.5 } }).music, {});
  assert.deepEqual(parties.normalize({ music: 'loud' }).music, {});
});

test('Casual keeps timers of its own, and each format its changes to its timers', () => {
  const online = parties.normalize({ turnTime: 45, battleTime: 15, custom: { orre: { turnTime: 90 }, hoenn: { battleTime: 20 } } });
  assert.deepEqual([online.turnTime, online.battleTime], [45, 15]);
  assert.deepEqual(online.custom, { orre: { turnTime: 90 } });
  const casual = parties.roomRules(online);
  assert.deepEqual([casual.turnTime, casual.battleTime], [45, 15]);
  const orre = parties.roomRules({ ...online, format: 'orre' });
  assert.deepEqual([orre.turnTime, orre.battleTime], [90, 20]);
  assert.deepEqual([parties.normalize({ turnTime: 500, battleTime: 'x' }).turnTime, parties.normalize({ battleTime: 'x' }).battleTime], [0, 0]);
});

test('a room\'s format keeps only real changes to each format, and Casual its level and size', () => {
  const online = parties.normalize({ format: 'orre', bestOf: 3, custom: { orre: { level: 50, battle: 'double', pool: 'nope' }, hoenn: { level: 100 }, casual: { level: 100 } } });
  assert.equal(online.format, 'orre');
  assert.equal(online.bestOf, 3);
  assert.deepEqual(online.custom, { orre: { level: 50 } });
  assert.equal(parties.roomRules(online).level, 50);
  assert.equal(parties.roomRules(online).battle, 'double');
  assert.equal(parties.roomRules({ ...online, format: 'casual', level: 100, size: 3 }).size, 3);
  assert.equal(parties.normalize({ format: 'vgc', bestOf: 4 }).format, 'casual');
  assert.equal(parties.normalize({ format: 'vgc', bestOf: 4 }).bestOf, 1);
});

test('trainer names are what the game can show', () => {
  assert.equal(parties.trainerName('  Red  '), 'Red');
  assert.equal(parties.trainerName('Pokémon Master Supreme'), 'Pokemon Ma');
  assert.equal(parties.trainerName('!!!'), 'Trainer');
});

test('a party keeps species the game has, up to six', () => {
  const [party] = parties.normalize({ parties: [{ id: 'one', name: '  Mine ', members: [1, 252, 277, 412, 'x', 6, 9, 25, 150, 151] }] }).parties;
  assert.equal(party.name, 'Mine');
  assert.deepEqual(party.members, [1, 277, 6, 9, 25, 150]);
});

test('party ids stay apart and names are never empty', () => {
  const { parties: list } = parties.normalize({ parties: [{ id: 'same', name: '', members: [] }, { id: 'same', name: 'B', members: [] }] });
  assert.notEqual(list[0].id, list[1].id);
  assert.equal(list[0].name, 'Party 1');
});

test('only a full party can be battled with, and a full party is always chosen', () => {
  const full = { id: 'full', name: 'A', members: [1, 2, 3, 4, 5, 6] }, other = { ...full, id: 'other' }, short = { id: 'short', name: 'B', members: [1] };
  assert.equal(parties.selectedParty(parties.normalize({ parties: [full, other], selected: 'other' })).id, 'other');
  assert.equal(parties.normalize({ parties: [short, full], selected: 'short' }).selected, 'full');
  assert.equal(parties.normalize({ parties: [short, full] }).selected, 'full');
  assert.equal(parties.normalize({ parties: [full], selected: 'gone' }).selected, 'full');
  const none = parties.normalize({ parties: [short], selected: 'short' });
  assert.equal(none.selected, null);
  assert.equal(parties.selectedParty(none), null);
});

test('the Story party stays chosen, whatever the save holds, and isn\'t one of the built parties', () => {
  const full = { id: 'full', name: 'A', members: [1, 2, 3, 4, 5, 6] };
  const story = parties.normalize({ parties: [full], selected: parties.STORY });
  assert.equal(story.selected, parties.STORY);
  assert.equal(parties.selectedParty(story), null);
  assert.equal(parties.normalize({ parties: [], selected: parties.STORY }).selected, parties.STORY);
});

test('rules come from what rooms offer', () => {
  assert.equal(parties.normalize({ level: 100, size: 3 }).level, 100);
  assert.equal(parties.normalize({ level: 100, size: 3 }).size, 3);
  assert.equal(parties.normalize({ level: 75, size: 4 }).level, 50);
  assert.equal(parties.normalize({ level: 75, size: 4 }).size, 6);
  assert.equal(parties.normalize({ listed: false }).listed, false);
});

test('rooms for both games are on unless the player turned them off on the Online page', () => {
  assert.equal(parties.normalize({}).crossplay, true);
  // settings saved while it was off by default kept crossplay: false without the player choosing it
  assert.equal(parties.normalize({ crossplay: false }).crossplay, true);
  assert.deepEqual([parties.normalize({ crossplay: false, crossplayChosen: true }).crossplay, parties.normalize({ crossplay: false, crossplayChosen: true }).crossplayChosen], [false, true]);
  assert.equal(parties.normalize({ crossplay: true, crossplayChosen: true }).crossplay, true);
});

test('each member has a set, kept with it when others are dropped', () => {
  const set = { species: 6, nature: 3, moves: [53], evs: [0, 252, 0, 0, 0, 252] };
  const [party] = parties.normalize({ parties: [{ id: 'sets', name: 'S', members: [1, 999, 6, 9], sets: [{ species: 1, shiny: true }, { species: 999 }, set, { species: 25 }] }] }).parties;
  assert.deepEqual(party.members, [1, 6, 9]);
  assert.equal(party.sets.length, 3);
  assert.equal(party.sets[0].shiny, true);
  assert.deepEqual(party.sets[1].moves, [53]);
  assert.equal(party.sets[1].nature, 3);
  // a set that was another species' starts again from this one
  assert.deepEqual(party.sets[2].moves, []);
  assert.equal(party.sets[2].species, 9);
});

test('a party saved before sets gets one for each member', () => {
  const [party] = parties.normalize({ parties: [{ id: 'old', name: 'Old', members: [1, 2, 3, 4, 5, 6] }] }).parties;
  assert.deepEqual(party.sets.map(set => set.species), [1, 2, 3, 4, 5, 6]);
  assert.deepEqual(party.sets[0].ivs, [31, 31, 31, 31, 31, 31]);
});

test('a room the player makes plays by the battle rules they chose, in any format', () => {
  assert.equal(parties.roomRules(parties.normalize({ battleRules: 4 })).battleRules, 4);
  assert.equal(parties.roomRules(parties.normalize({ format: 'gen3ou', battleRules: 4 })).battleRules, 4);
  assert.equal(parties.roomRules(parties.normalize({ format: 'orre' })).battleRules, 3);
});

test('a party is of the third generation or the fourth, whose Pokémon only it can have', () => {
  const GARCHOMP = 471, STONE_EDGE = 447;
  const sets = [{ species: GARCHOMP, moves: [STONE_EDGE, 89] }, { species: 143, moves: [STONE_EDGE, 34] }];
  const fourth = parties.normalizeParty({ name: 'Sinnoh', generation: 4, members: [GARCHOMP, 143], sets });
  assert.equal(fourth.generation, 4);
  assert.deepEqual(fourth.members, [GARCHOMP, 143]);
  assert.deepEqual(fourth.sets.map(set => set.moves), [[STONE_EDGE, 89], [STONE_EDGE, 34]]);
  // a party from before generations is the third's, which keeps neither
  const third = parties.normalizeParty({ name: 'Hoenn', members: [GARCHOMP, 143], sets });
  assert.equal(third.generation, 3);
  assert.deepEqual(third.members, [143]);
  assert.deepEqual(third.sets[0].moves, [34]);
  assert.equal(parties.normalizeParty({ generation: 5 }).generation, 3);
  assert.equal(parties.rulesProblem(fourth, 4), null);
  assert.match(parties.rulesProblem(fourth, 3), /Sinnoh is a Generation 4 party, which battles only under Diamond and Pearl or X and Y battle rules/);
  assert.equal(parties.rulesProblem(fourth, 6), null);
  // a Generation 6 party: X and Y's rules only, with its hidden abilities
  const sixth = parties.normalizeParty({ name: 'Kalos', generation: 6, members: [38], sets: [{ species: 38, ability: 2, moves: [53] }] });
  assert.deepEqual([sixth.generation, sixth.sets[0].ability], [6, 2]);
  assert.equal(parties.normalizeParty({ generation: 4, members: [38], sets: [{ species: 38, ability: 2 }] }).sets[0].ability, 0);
  assert.equal(parties.rulesProblem(sixth, 6), null);
  assert.match(parties.rulesProblem(sixth, 4), /Kalos is a Generation 6 party, which battles only under X and Y battle rules/);
  assert.equal(parties.rulesProblem(third, 3), null);
  assert.equal(parties.rulesProblem(third, 4), null);
  assert.equal(parties.normalize({ parties: [{ ...fourth, id: 'p' }] }).parties[0].generation, 4);
});
