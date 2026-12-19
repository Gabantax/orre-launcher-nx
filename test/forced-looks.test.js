'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const storyParty = require('../src/story-party');
const online = require('../src/online');
const pokemonSize = require('../src/pokemon-size');

// A Pokémon of Colosseum's save (0x138 bytes) at `at` of a buffer: species, and the editor's forced look or none.
function pokemon(species, variant = null) {
  const b = Buffer.alloc(0x138);
  b.writeUInt16BE(species, 0);
  if (variant !== null) { b[0x135] = 0x46; b[0x136] = 0x56; b[0x137] = variant; }
  return b;
}

test('a Story party member carries the look its save forces, and the room line names it', () => {
  assert.equal(storyParty.readMember(pokemon(692, 1), 0).variant, 1);
  assert.equal(storyParty.readMember(pokemon(692, 0x80), 0).variant, 0x80);
  assert.equal(storyParty.readMember(pokemon(692), 0).variant, null);
  assert.deepEqual(storyParty.wireVariants([{ variant: 1 }, { variant: null }, { variant: 0 }]), [1, -1, 0]);
  assert.equal(storyParty.wireVariants([{ variant: null }, {}]), undefined);
  const member = [692, 1, 2, 4, 0, 0, 70, 1, 0, 0, 0, 0, 0, 0, 0, 31, 31, 31, 31, 31, 31, 0, 0, 0, 0, 0, 0, '-'];
  assert.equal(storyParty.memberLine(0, 2, member, 1), `member 0 2 ${member.join(' ')} look=1`);
  assert.equal(storyParty.memberLine(0, 2, member, -1), `member 0 2 ${member.join(' ')}`);
  assert.equal(storyParty.memberLine(0, 2, member), `member 0 2 ${member.join(' ')}`);
});

test('the battle\'s lines give each member its forced look, where the room passed them on', () => {
  const member = species => [species, 1, 2, 4, 0, 0, 70, 1, 0, 0, 0, 0, 0, 0, 0, 31, 31, 31, 31, 31, 31, 0, 0, 0, 0, 0, 0, '-'];
  const lines = online.startLines({ seed: 7, players: [
    { name: 'A', party: [692, 25], members: [member(692), member(25)], variants: [1, -1] },
    { name: 'B', party: [692], members: [member(692)] }] });
  assert.match(lines[0], /^member 0 0 692 .* - look=1$/);
  assert.match(lines[1], /^member 0 1 25 .* -$/);
  assert.match(lines[2], /^member 1 0 692 .* -$/);
});

test('a Story party member carries the size kept with it, and the room line names it after the look', () => {
  const sized = pokemon(692, 1);
  pokemonSize.writeStored(sized, 'colosseum', 164);
  assert.equal(storyParty.readMember(sized, 0).size, 164);
  assert.equal(storyParty.readMember(pokemon(692), 0).size, null);
  assert.deepEqual(storyParty.wireSizes([{ size: 164 }, { size: null }, {}]), [164, -1, -1]);
  assert.equal(storyParty.wireSizes([{ size: null }, {}]), undefined);
  const member = species => [species, 1, 2, 4, 0, 0, 70, 1, 0, 0, 0, 0, 0, 0, 0, 31, 31, 31, 31, 31, 31, 0, 0, 0, 0, 0, 0, '-'];
  const start = { seed: 7, players: [
    { name: 'A', party: [692, 25, 26], members: [member(692), member(25), member(26)], variants: [1, -1, -1], sizes: [164, 30, -1] },
    { name: 'B', party: [692, 25], members: [member(692), member(25)], sizes: [201, '99 start'] }] };
  const ends = lines => lines.slice(0, 5).map(line => line.split(' - ')[1] ?? '');
  assert.deepEqual(ends(online.startLines(start)), ['look=1 size=164', 'size=30', '', '', '']);
});
