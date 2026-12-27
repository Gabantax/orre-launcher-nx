'use strict';

// Makes src/generations/mints.json from the game port's host/gen6_items.h: Sword and Shield's 21 nature mints, by the numbers the game gives them (Colosseum's, after generation 7's held items and the
// Ability Capsule and Patch: host/gen7_items.h), with their names and prices. The story editor sells them in shops
// and puts them in chests (main.js storyLater); no Pokémon holds one.
//   node scripts/generation-data/mints.js GAME_DIR
const fs = require('fs');
const path = require('path');
const { title } = require('./gen7-items');

const ABILITY_ITEMS = 2;   // the Capsule and Patch, between the held items and the mints

function read(game) {
  const gen7 = fs.readFileSync(path.join(game, 'host', 'gen7_items.h'), 'utf8');
  const header = fs.readFileSync(path.join(game, 'host', 'gen6_items.h'), 'utf8');
  const first = Number(/G7_FIRST_ITEM = (0x[0-9A-F]+)/.exec(gen7)?.[1]), held = Number(/G7_HELD_ITEMS = (\d+)/.exec(gen7)?.[1]);
  if (!first || !held) throw new Error('host/gen7_items.h doesn\'t say where its items end.');
  // G6_MINT_LIST's entries: each one's row (its price) and name
  const row = /#define G6_MINT_ROW_OF\(i, name, nature\) \{ G6_FIRST_MINT \+ i, G6_MINT_ROW \+ i,(?: -?\d+,){7} (\d+), \d+ \}/.exec(header);
  const list = /#define G6_MINT_LIST\(X\)((?:\s*\\\s*X\(\s*\d+, "[A-Z]+",\s*\d+\))+)/.exec(header);
  if (!row || !list) throw new Error('host/gen6_items.h has no mints.');
  return [...list[1].matchAll(/X\(\s*(\d+), "([A-Z]+)"/g)].map(([, at, name]) =>
    ({ id: first + held + ABILITY_ITEMS + Number(at), name: `${title(name)} Mint`, price: Number(row[1]) }));
}

function main() {
  const game = process.argv[2];
  if (!game) throw new Error('usage: node mints.js GAME_DIR');
  const items = read(game);
  const file = path.join(__dirname, '..', '..', 'src', 'generations', 'mints.json');
  fs.writeFileSync(file, `${JSON.stringify({ source: 'the game port\'s host/gen6_items.h (its nature mints)', items }, null, 2)}\n`);
  console.log(`${items.length} items`);
}

if (require.main === module) main();
module.exports = { read };
