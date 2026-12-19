'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const size = require('../src/pokemon-size');
const tradeConvert = require('../src/trade-convert');

test('a personality gives the size the game draws (host/pokemonsize.c)', () => {
  // each worked out by the game's own code
  assert.equal(size.fromPersonality(0), 30);
  assert.equal(size.fromPersonality(1), 108);
  assert.equal(size.fromPersonality(0xffffffff), 100);
  assert.equal(size.fromPersonality(0x12345678), 87);
  assert.equal(size.fromPersonality(2384325493), 30);
  assert.equal(size.fromPersonality(1788804238), 200);
  // and a million more, by the game's checksum of them (the same generator in C)
  let x = 7, sum = 0n;
  for (let i = 0; i < 1000000; i++) {
    x = (Math.imul(x, 1664525) + 1013904223) >>> 0;
    sum = (sum * 31n + BigInt(size.fromPersonality(x))) & 0xffffffffffffn;
  }
  assert.equal(sum, 46773655309783n);
});

test('sizes are named as the game names them, the very ends their own', () => {
  assert.equal(size.nameOf(30), 'Microscopic');
  assert.equal(size.nameOf(31), 'Minuscule');
  assert.equal(size.nameOf(66), 'Tiny');
  assert.equal(size.nameOf(85), 'Normal');
  assert.equal(size.nameOf(115), 'Normal');
  assert.equal(size.nameOf(116), 'Big');
  assert.equal(size.nameOf(199), 'Gigantic');
  assert.equal(size.nameOf(200), 'Gargantuan');
});

test('a size of its own goes in the bytes before the variant, and only a whole one is read back', () => {
  const colo = Buffer.alloc(0x138), xd = Buffer.alloc(0xc4);
  size.writeStored(colo, 'colosseum', 150);
  size.writeStored(xd, 'xd', 45);
  assert.deepEqual([...colo.subarray(0x132, 0x135)], [0x53, 0x5a, 150]);   // 'S' 'Z'
  assert.deepEqual([...xd.subarray(0xbe, 0xc1)], [0x53, 0x5a, 45]);
  assert.equal(size.storedOf(colo, 'colosseum'), 150);
  assert.equal(size.storedOf(xd, 'xd'), 45);
  size.writeStored(colo, 'colosseum', null);
  assert.equal(size.storedOf(colo, 'colosseum'), null);
  assert.deepEqual([...colo.subarray(0x132, 0x135)], [0, 0, 0]);
  // leftover memory that isn't 'S' 'Z' and a scale is no size
  colo.set([0x53, 0x5a, 250], 0x132);
  assert.equal(size.storedOf(colo, 'colosseum'), null);
});

test('Online Trades carry a size of its own to the other game', () => {
  const colo = Buffer.alloc(0x138);
  colo.writeUInt16BE(25, 0);
  colo.writeUInt32BE(0x12345678, 0x04);
  size.writeStored(colo, 'colosseum', 180);
  const traded = tradeConvert.read('colosseum', colo);
  assert.equal(traded.size, 180);
  assert.equal(size.storedOf(tradeConvert.write('xd', traded), 'xd'), 180);
  size.writeStored(colo, 'colosseum', null);
  assert.equal(size.storedOf(tradeConvert.write('xd', tradeConvert.read('colosseum', colo)), 'xd'), null);
});
