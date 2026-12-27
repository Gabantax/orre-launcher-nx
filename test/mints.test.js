'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const mints = require('../src/generations/mints.json').items;
const held = ['gen4', 'gen6', 'gen7'].flatMap(generation => require(`../src/generations/${generation}-items.json`).items);

// The game's numbers (host/gen6_items.h): after generation 7's held items, the Ability Capsule and the Ability Patch
test('the 21 mints have the game\'s numbers, and none is a held item\'s', () => {
  assert.deepEqual(mints.map(mint => mint.id), Array.from({ length: 21 }, (_, i) => 0x312 + i));
  const heldIds = new Set(held.map(item => item.id));
  assert.ok(mints.every(mint => !heldIds.has(mint.id)));
});

test('each mint has its own name, and a vitamin\'s price', () => {
  assert.equal(new Set(mints.map(mint => mint.name)).size, 21);
  for (const mint of mints) {
    assert.match(mint.name, /^[A-Z][a-z]+ Mint$/);
    assert.equal(mint.price, 9800);
  }
});
