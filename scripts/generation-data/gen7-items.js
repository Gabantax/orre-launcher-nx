'use strict';

// Makes src/generations/gen7-items.json from the game port's host/gen7_items.h: generation 7's held items the game has
// rows for under its generation 7 items mechanic (the Terrain Seeds, Terrain Extender, Protective Pads, Adrenaline Orb
// and Silvally's Memories, 0x2F8 on), with Ultra Sun and Ultra Moon's names and descriptions as the game has them. The
// file inherits generation 6's (gen6-items.json: its held items, Mega Stones and Z-Crystals, generation 7's among them).
//   node scripts/generation-data/gen7-items.js GAME_DIR
const fs = require('fs');
const path = require('path');

// "ELECTRIC SEED" as Showdown names it: "Electric Seed"
const title = text => text.toLowerCase().replace(/(^|[\s-])([a-z])/g, (_, a, b) => a + b.toUpperCase());
const TYPES = ['Normal', 'Fighting', 'Flying', 'Poison', 'Ground', 'Rock', 'Bug', 'Ghost', 'Steel', '???', 'Fire', 'Water', 'Grass',
  'Electric', 'Psychic', 'Ice', 'Dragon', 'Dark', 'Fairy'];

function read(game) {
  const header = fs.readFileSync(path.join(game, 'host', 'gen7_items.h'), 'utf8');
  const rows = [...header.matchAll(/\{ 0x([0-9A-F]+), G7_ROW \+ (\d+), (G7_HOLD_[A-Z_]+), (\d+),[^}]*\}/g)]
    .map(([, id, row, hold, param]) => ({ id: parseInt(id, 16), row: Number(row), hold, param: Number(param) }));
  const names = new Map([...header.matchAll(/\{ 0x400 \+ G7_ROW \+ (\d+), "([^"]+)" \}/g)].map(([, row, name]) => [Number(row), name]));
  const docs = new Map([...header.matchAll(/\{ 0x500 \+ G7_ROW \+ (\d+), "([^"]+)" \}/g)].map(([, row, doc]) => [Number(row), doc]));
  if (!rows.length) throw new Error('host/gen7_items.h has no items.');
  return rows.map(({ id, row, hold, param }) => ({ id, name: title(names.get(row)),
    doc: docs.get(row).replace(/\{00\}/g, ' ').replace(/’/g, '\'').replace(/\s+/g, ' ').trim(),
    ...(hold === 'G7_HOLD_MEMORY' ? { memory: TYPES[param] } : {}) }));
}

function main() {
  const game = process.argv[2];
  if (!game) throw new Error('usage: node gen7-items.js GAME_DIR');
  const items = read(game);
  const file = path.join(__dirname, '..', '..', 'src', 'generations', 'gen7-items.json');
  fs.writeFileSync(file, `${JSON.stringify({ generation: 7, inherits: 6,
    source: 'the game port\'s host/gen7_items.h (PokeAPI\'s tables, Ultra Sun and Ultra Moon\'s text)', items }, null, 2)}\n`);
  console.log(`${items.length} items`);
}

if (require.main === module) main();
module.exports = { read, title };
