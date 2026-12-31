'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const packs = require('../src/pokemon-packs');
const pokedex = require('../src/pokedex');

// What readGameTables reads from a disc, made up: two species, a few moves and abilities.
function tables() {
  const row = (national, cry) => {
    const data = Buffer.alloc(0x11c);
    data.writeUInt16BE(national, 0x12);
    data.writeUInt16BE(cry, 0x0e);
    data[0x30] = 17; data[0x31] = 17;   // Dark
    data.writeUInt16BE(95, 0x84);
    data[0xba] = 1; data.writeUInt16BE(33, 0xbc);   // Tackle at 1
    return data;
  };
  return {
    species: [{ id: 25, national: 25, name: 'Pikachu', row: row(25, 0x100) }, { id: 26, national: 26, name: 'Raichu', row: row(26, 0x101) },
      { id: 197, national: 197, name: 'Umbreon', row: row(197, 0x200) }],
    moves: new Map([['tackle', 33], ['bite', 44], ['shadow ball', 247], ['thunderbolt', 85]]),
    abilities: new Map([['levitate', 26], ['static', 9], ['synchronize', 28]]),
    tmMoves: new Map([[92, 5], [85, 23], [57, 50 + 2]]),   // Toxic is TM06, Thunderbolt TM24, Surf HM03
    types: pokedex.TYPES.map(type => type.toLowerCase()),
    headers: { body: Buffer.alloc(0x80, 1), face: Buffer.alloc(0x80, 2) }
  };
}

const noTarget = () => { throw new Error('no evolutions here'); };

test('party previews notice edits inside an existing pack without reading the model', t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'pack-stamp-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const entry = path.join(root, 'moon', 'moonfang');
  fs.mkdirSync(entry, { recursive: true });
  const write = (name, bytes) => fs.writeFileSync(path.join(entry, name), bytes);
  write('pokemon.json', '{"base":"Umbreon","name":"Moonfang"}');
  write('body.png', 'first');
  write('model.pkx', Buffer.alloc(0x140));
  const stamp = () => packs.previewStamp(root);
  const before = stamp();
  assert.equal(stamp(), before);
  write('pokemon.json', '{"base":"Umbreon","name":"Nova"}');
  const renamed = stamp();
  assert.notEqual(renamed, before);
  write('body.png', 'updated');
  const repainted = stamp();
  assert.notEqual(repainted, renamed);
  fs.mkdirSync(path.join(root, 'moon', 'another'));
  fs.writeFileSync(path.join(root, 'moon', 'another', 'pokemon.json'), '{}');
  assert.notEqual(stamp(), repainted);
});

test('a Pokémon starts as its base and changes what its pokemon.json says', () => {
  const game = tables();
  const built = packs.buildRow({ base: 'umbreon', name: 'Moonfang', types: ['Dark', 'Ghost'], abilities: ['Levitate'],
    stats: { hp: 99, speed: 144 }, moves: [[5, 'Bite'], [1, 'Shadow Ball']], tms: ['TM06', 'HM05'], gender: 12.5,
    height: 1, weight: 27, catchRate: 30, growthRate: 'slow', cry: 'Pikachu' }, game, noTarget);
  const row = built.row;
  assert.equal(built.name, 'MOONFANG');
  assert.equal(built.base.id, 197);
  assert.deepEqual([row[0x30], row[0x31], row[0x32], row[0x33]], [17, 7, 26, 0]);
  assert.equal(row.readUInt16BE(0x84), 99, 'HP');
  assert.equal(row.readUInt16BE(0x86), 0, 'attack stays the base\'s');
  assert.equal(row.readUInt16BE(0x8e), 144, 'speed');
  assert.deepEqual([row[0xba], row.readUInt16BE(0xbc), row[0xbe], row.readUInt16BE(0xc0), row[0xc2]], [1, 247, 5, 44, 0], 'moves, by level');
  assert.equal(row[0x34 + 5], 1, 'TM06');
  assert.equal(row[0x34 + 50 + 4], 1, 'HM05');
  assert.equal(row[0x02], 31, '12.5 in 100 female is the game\'s 31');
  assert.equal(row.readUInt16BE(0x0a), 303, '1 m is 3\'03"');
  assert.equal(row.readUInt16BE(0x0c), 595, '27 kg is 59.5 lbs');
  assert.deepEqual([row[0x01], row[0x00]], [30, 5]);
  assert.equal(row.readUInt16BE(0x0e), 0x100, 'Pikachu\'s cry');
  assert.equal(game.species[2].row.readUInt16BE(0x84), 95, 'the base\'s own row is left as it was');
});

test('a Fairy type is the game\'s 18 with Gen 6 types on, and its other type or Normal without', () => {
  const game = tables(), withFairy = { ...game, types: [...game.types, 'fairy'] };
  const types = (spec, from) => { const { row } = packs.buildRow({ base: 'Umbreon', name: 'X', ...spec }, from, noTarget); return [row[0x30], row[0x31]]; };
  assert.deepEqual(types({ types: ['Fairy', 'Dark'] }, withFairy), [18, 17]);
  assert.deepEqual(types({ types: ['fairy'] }, withFairy), [18, 18]);
  assert.deepEqual(types({ types: ['Fairy', 'Dark'] }, game), [17, 17], 'its other type');
  assert.deepEqual(types({ types: ['Fairy'] }, game), [0, 0], 'Normal');
  assert.throws(() => types({ types: ['Fairy', 'Sound'] }, game), /type "Sound"/);
});

test('a later generation\'s moves and abilities are the game\'s where the settings give it them, and left out where not', () => {
  const generations = require('../src/generations');
  // Play Rough (583, the game's 586) and Pixilate loaded; Moonblast and Tangled Feet not (Tangled Feet's stand-in is Keen Eye)
  const game = { ...tables(), later: generations.laterNames({ moves: [{ id: 586 }], abilities: [['Pixilate', 183]] }) };
  game.abilities.set('keen eye', 51);
  const make = spec => packs.buildRow({ base: 'Umbreon', name: 'X', ...spec }, game, () => 26);
  const { row } = make({ moves: [[1, 'Tackle'], [9, 'Play Rough'], [12, 'Moonblast'], [20, 583]], abilities: ['Pixilate', 'Tangled Feet'],
    evolutions: [{ into: 'Raichu', knowsMove: 'Play Rough' }, { into: 'Raichu', knowsMove: 583 }] });
  assert.deepEqual([0, 1, 2, 3].map(i => [row[0xba + i * 4], row.readUInt16BE(0xbc + i * 4)]), [[1, 33], [9, 586], [20, 586], [0, 0]], 'Moonblast left out');
  assert.deepEqual([row[0x32], row[0x33]], [183, 51], 'Tangled Feet as Keen Eye');
  assert.equal(row.readUInt16BE(0x9c + 2), 586, 'knows Play Rough, by name');
  assert.equal(row.readUInt16BE(0x9c + 6 + 2), 586, 'and by number');
  // nothing the game has: its base's
  const base = make({ moves: [[1, 'Moonblast']], abilities: ['Bulletproof'] }).row;
  assert.deepEqual([base[0xba], base.readUInt16BE(0xbc), base[0x32]], [1, 33, 0]);
  assert.throws(() => make({ moves: [[1, 'Hyper Moonbeam']] }), /move "Hyper Moonbeam" isn't one the game has/);
  // without the later names (the later generations' own Pokémon, by the game's numbers), only the disc's
  assert.throws(() => packs.buildRow({ base: 'Umbreon', name: 'X', moves: [[1, 'Play Rough']] }, tables(), noTarget), /move "Play Rough"/);
});

test('moves and abilities can be given by number, and TM moves by the moves they teach', () => {
  const game = tables();
  const { row } = packs.buildRow({ base: 'Umbreon', name: 'X', abilities: [26], moves: [[1, 33], [7, 'Bite']],
    tmMoves: [92, 'Thunderbolt', 57, 437, 'Hyper Beam'] }, game, noTarget);
  assert.equal(row[0x32], 26);
  assert.deepEqual([row.readUInt16BE(0xbc), row.readUInt16BE(0xc0)], [33, 44]);
  assert.deepEqual([...row.subarray(0x34, 0x34 + 58)].flatMap((on, i) => on ? [i] : []), [5, 23, 52],
    'Toxic, Thunderbolt and Surf: the moves no TM of this game teaches are let go');
  assert.throws(() => packs.buildRow({ base: 'Umbreon', name: 'X', moves: [[1, 437]] }, game, noTarget), /move 437 isn't one the game has/);
  assert.throws(() => packs.buildRow({ base: 'Umbreon', name: 'X', abilities: [123] }, game, noTarget), /ability 123 isn't one/);
});

test('a form keeps its base\'s name and can be named by its form', () => {
  const built = packs.buildRow({ base: 25, form: 'Storm' }, tables(), noTarget);
  assert.equal(built.name, 'PIKACHU');
  assert.equal(built.form, 'Storm');
});

test('what a pokemon.json gets wrong is said plainly', () => {
  const game = tables();
  const wrong = (spec, pattern) => assert.throws(() => packs.buildRow(spec, game, noTarget), pattern);
  wrong({ name: 'X' }, /"base" is missing/);
  wrong({ base: 'Mewthree', name: 'X' }, /base "Mewthree" isn't a Pokémon/);
  wrong({ base: 'Umbreon' }, /"name" is missing/);
  wrong({ base: 'Umbreon', name: 'Elevenletter' }, /^Error: "name" is 12 letters, and the game has room for 10: a Pokémon's name is kept as its nickname, which holds 10 letters in the game and its saves\. Shorten it to 10 or fewer/);
  assert.equal(packs.buildRow({ base: 'Umbreon', name: 'Tenletters' }, game, noTarget).name, 'TENLETTERS');
  wrong({ base: 'Umbreon', name: 'Moon<b>' }, /letters, numbers/);
  wrong({ base: 'Umbreon', name: 'X', types: ['Sound'] }, /type "Sound"/);
  wrong({ base: 'Umbreon', name: 'X', types: ['???'] }, /type "\?\?\?"/);
  wrong({ base: 'Umbreon', name: 'X', stats: { hp: 0 } }, /stats.hp must be a whole number from 1 to 255/);
  wrong({ base: 'Umbreon', name: 'X', stats: { power: 9 } }, /"stats" has "power"/);
  wrong({ base: 'Umbreon', name: 'X', moves: [[1, 'Hyper Beam']] }, /move "Hyper Beam" isn't one the game has/);
  wrong({ base: 'Umbreon', name: 'X', moves: Array(61).fill([1, 'Bite']) }, /1 to 60/);
  wrong({ base: 'Umbreon', name: 'X', tms: ['TM51'] }, /"TM51" isn't a TM/);
  wrong({ base: 'Umbreon', name: 'X', evolutions: [{ into: 'Raichu' }] }, /one of "level", "item", "friendship", "trade", "knowsMove", "withPokemon", "beauty" or "heldItem"/);
  wrong({ base: 'Umbreon', name: 'X', evolutions: [{ into: 'Raichu', item: 'Thunder Stone', gender: 'male' }] }, /"gender" goes with "level"/);
  wrong({ base: 'Umbreon', name: 'X', evolutions: [{ into: 'Raichu', knowsMove: 'Splash' }] }, /"knowsMove": "Splash" isn't a move/);
  wrong({ base: 'Umbreon', name: 'X', evolutions: [{ into: 'Raichu', item: 'Rare Candy' }] }, /isn't an evolution item/);
  wrong({ base: 'Umbreon', name: 'X', gender: 'sometimes' }, /"gender"/);
});

test('evolutions name the game\'s Pokémon or a pack\'s, by what the method needs', () => {
  const game = tables();
  const target = value => value === 'sparkmouse' ? 253 : game.species.find(each => each.name === value).id;
  const { row } = packs.buildRow({ base: 'Umbreon', name: 'X', evolutions: [{ into: 'sparkmouse', level: 30 }, { into: 'Raichu', item: 'Thunder Stone' },
    { into: 'Raichu', friendship: 'night' }, { into: 'Raichu', trade: 'Metal Coat' }] }, game, target);
  const evolution = i => [row[0x9c + i * 6], row.readUInt16BE(0x9e + i * 6), row.readUInt16BE(0xa0 + i * 6)];
  assert.deepEqual(evolution(0), [4, 30, 253]);
  assert.deepEqual(evolution(1), [7, 96, 26]);
  assert.deepEqual(evolution(2), [3, 0, 26]);
  assert.deepEqual(evolution(3), [6, 199, 26]);
  assert.deepEqual(evolution(4), [0, 0, 0]);
});

test('the port\'s evolutions: knowing a move, a Pokémon in the party, a level for one gender', () => {
  const game = tables();
  const target = value => game.species.find(each => each.name === value || each.national === value).id;
  const bytes = evolution => { const b = packs.evolutionBytes(evolution, game, target); return [b[0], b.readUInt16BE(2), b.readUInt16BE(4)]; };
  assert.deepEqual(bytes({ into: 'Raichu', knowsMove: 'Thunderbolt' }), [16, 85, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', knowsMove: 246 }), [16, 246, 26], 'by number too');
  assert.deepEqual(bytes({ into: 'Raichu', withPokemon: 'Umbreon' }), [17, 197, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', level: 20, gender: 'male' }), [18, 20, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', level: 21, gender: 'female' }), [19, 21, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', level: 30 }), [4, 30, 26], 'the game\'s own level for both');
});

test('a trade for one species (Karrablast for a Shelmet), and a fourth generation\'s held item where the game has it', () => {
  const game = tables();
  const target = value => game.species.find(each => each.name === value || each.national === value).id;
  const bytes = (evolution, on = game) => { const b = packs.evolutionBytes(evolution, on, target); return [b[0], b.readUInt16BE(2), b.readUInt16BE(4)]; };
  assert.deepEqual(bytes({ into: 'Raichu', trade: true, tradeFor: 'Umbreon' }), [23, 197, 26], 'the port\'s kind 23: the species it\'s traded for');
  assert.deepEqual(bytes({ into: 'Raichu', trade: true }), [5, 0, 26]);
  assert.throws(() => bytes({ into: 'Raichu', level: 20, tradeFor: 'Umbreon' }), /"tradeFor" goes with "trade": true/);
  // a Protector: held in a trade where the game has the fourth generation's items, else the level that stands in for it
  const later = items => ({ ...game, later: { itemLevel: name => (name === 'Protector' ? 45 : null), laterItems: items, move: () => null } });
  assert.deepEqual(bytes({ into: 'Raichu', trade: 'Protector' }, later(true)), [6, 617, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', trade: 'Protector' }, later(false)), [4, 45, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', trade: 'Protector' }), [6, 617, 26], 'the game\'s own Pokémon\'s rows (ownSpecies asks for it only with the items)');
  // and back, for Make a pack
  const row = Buffer.alloc(0x11c);
  row[0x9c] = 23; row.writeUInt16BE(197, 0x9e); row.writeUInt16BE(26, 0xa0);
  row[0xa2] = 6; row.writeUInt16BE(617, 0xa4); row.writeUInt16BE(26, 0xa6);
  const ways = require('../src/evolution-ways');
  assert.equal(ways.describeBytes(row, 0x9c, { speciesName: id => (id === 197 ? 'Umbreon' : null) }).text, 'Trade for an Umbreon');
  assert.equal(ways.describeBytes(row, 0xa2).text, 'Trade holding Protector');
  assert.equal(ways.describe(24, 197, { game: 'xd', speciesName: () => 'Shelmet' }).text, 'Trade for a Shelmet', 'XD\'s kinds come one later');
});

test('the game\'s own Pokémon get a generation\'s level-up moves, and its evolutions after their own', () => {
  const game = tables();
  // Pikachu evolves into Raichu by Thunder Stone on the disc (the game's 7, 96)
  const pikachu = game.species[0].row;
  pikachu[0x9c] = 7; pikachu.writeUInt16BE(96, 0x9e); pikachu.writeUInt16BE(26, 0xa0);
  const built = { ownSpecies: [
    { id: 25, national: 25, levelUp: [[1, 33], [5, 85]], evolutions: [{ into: 'generation:500', level: 30 }, { into: 'generation:469', knowsMove: 85 }] },
    { id: 26, national: 26, levelUp: [[1, 33]], evolutions: [] },   // as the disc has it: left out
    { id: 197, national: 197, levelUp: [[1, 44]], evolutions: [] }] };
  const { rows, problems } = packs.ownRows(game, built, [{ id: 469 + 26 }]);
  assert.deepEqual(problems, []);
  assert.deepEqual(rows.map(row => row.id), [25, 197]);
  const evolution = (row, i) => [row.evolutions[i * 6], row.evolutions.readUInt16BE(i * 6 + 2), row.evolutions.readUInt16BE(i * 6 + 4)];
  assert.deepEqual(evolution(rows[0], 0), [7, 96, 26], 'its own first');
  assert.deepEqual(evolution(rows[0], 1), [16, 85, 495], 'then the generation\'s, into a Pokémon that was loaded (500 wasn\'t)');
  assert.deepEqual(evolution(rows[0], 2), [0, 0, 0]);
  assert.deepEqual([rows[0].moves[4], rows[0].moves.readUInt16BE(6), rows[0].moves.readUInt16BE(10)], [5, 85, 0]);
  // A row with all five places taken keeps its own, and the new one goes past them (the MORE chunk: Eevee's Sylveon)
  const full = { ownSpecies: [{ id: 197, national: 197, levelUp: [[1, 33]], evolutions: [{ into: 'Raichu', level: 30 }] }] };
  for (let i = 0; i < 5; i++) { game.species[2].row[0x9c + i * 6] = 4; game.species[2].row.writeUInt16BE(25, 0xa0 + i * 6); }
  const again = packs.ownRows(game, full, []);
  assert.deepEqual(again.problems, []);
  assert.equal(again.rows.length, 1);
  assert.deepEqual([...again.rows[0].more.evolutions[0]], [4, 0, 0, 30, 0, 26]);
  // and level-up moves past twenty too
  const many = { ownSpecies: [{ id: 197, national: 197, levelUp: Array.from({ length: 23 }, (_, i) => [i + 1, 10 + i]), evolutions: [] }] };
  const long = packs.ownRows(game, many, []).rows[0];
  assert.deepEqual(long.more.moves, [[21, 30], [22, 31], [23, 32]]);
  const file = packs.compile({ pokemon: [], ownRows: [long] });
  const at = file.indexOf('MORE');
  assert.ok(at > 0, 'a MORE chunk');
  assert.equal(file.readUInt32BE(at + 8), 1);
  assert.deepEqual([file.readUInt16BE(at + 12), file[at + 14], file[at + 15]], [197, 0, 3]);
  assert.deepEqual([file[at + 16], file.readUInt16BE(at + 18)], [21, 30]);
});

test('the game\'s own Pokémon\'s rows and the relearner go in a chunk of their own', () => {
  const evolutions = Buffer.alloc(30, 1), moves = Buffer.alloc(80, 2);
  const file = packs.compile({ pokemon: [], ownRows: [{ id: 193, evolutions, moves }], relearner: true });
  assert.equal(file.readUInt32BE(8), 1, 'one chunk');
  assert.equal(file.toString('latin1', 16, 20), 'ROWS');
  assert.equal(file.readUInt32BE(20), 8 + 116);
  assert.deepEqual([file.readUInt32BE(24), file.readUInt32BE(28), file.readUInt16BE(32)], [1, 1, 193]);
  assert.ok(file.subarray(36, 66).equals(evolutions));
  assert.ok(file.subarray(68, 148).equals(moves));
  assert.equal(packs.compile({ pokemon: [] }).readUInt32BE(8), 0, 'nothing without them');
  // the relearner alone, with no later generation's rows: an empty ROWS chunk with its flag
  const alone = packs.compile({ pokemon: [], relearner: true });
  assert.equal(alone.readUInt32BE(8), 1);
  assert.equal(alone.toString('latin1', 16, 20), 'ROWS');
  assert.deepEqual([alone.readUInt32BE(20), alone.readUInt32BE(24), alone.readUInt32BE(28)], [8, 0, 1]);
});

test('a Pokémon keeps its row, and new ones take the first that none has had', () => {
  const first = packs.assignIds(['a/one', 'a/two'], { ids: {} });
  assert.deepEqual([...first.ids], [['a/one', 252], ['a/two', 253]]);
  assert.equal(first.changed, true);
  // a/one's pack is gone: its row stays its own, for the saves that hold it
  const second = packs.assignIds(['a/two', 'b/three'], first.registry);
  assert.deepEqual([...second.ids], [['a/two', 253], ['b/three', 254]]);
  assert.equal(second.registry.ids['a/one'], 252);
  const again = packs.assignIds(['a/two', 'b/three'], second.registry);
  assert.equal(again.changed, false);
  // Past the 25 rows the game leaves empty, rows past what later generations' Pokémon use
  const many = packs.assignIds(Array.from({ length: 27 }, (_, i) => `p/${i}`), { ids: {} });
  assert.deepEqual([many.ids.get('p/24'), many.ids.get('p/25'), many.ids.get('p/26')], [276, 1100, 1101]);
  assert.deepEqual(many.full, []);
});

test('the rows are kept beside the saves, and a damaged file is reported', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-registry-'));
  try {
    assert.deepEqual(packs.readRegistry(dir), { ids: {} });
    packs.writeRegistry(dir, { ids: { 'a/one': 252, 'a/bad': 999 } });
    assert.deepEqual(packs.readRegistry(dir), { ids: { 'a/one': 252 } }, 'a row the game hasn\'t room for is dropped');
    fs.writeFileSync(path.join(dir, packs.REGISTRY_FILE), '{');
    assert.throws(() => packs.readRegistry(dir), /can't be read/);
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});

test('PNGs of every common kind are read, and resized to the game\'s size', () => {
  const rgba = Buffer.from([255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 0, 255, 255, 255, 255]);
  const image = packs.decodePng(pokedex.png(2, 2, rgba));
  assert.deepEqual([image.width, image.height], [2, 2]);
  assert.deepEqual(image.rgba, rgba);
  const small = packs.resize(image, 1, 1);
  assert.equal(small.rgba[3], Math.round((255 + 128 + 0 + 255) / 4));
  assert.throws(() => packs.decodePng(Buffer.from('not a png')), /isn't a PNG/);
});

test('a sprite is the disc\'s header and an RGBA8 image; a face holds the shiny one below', () => {
  const game = tables();
  const png = pokedex.png(4, 4, Buffer.alloc(64, 200));
  const body = packs.spriteFile('body', game.headers.body, png);
  assert.equal(body.length, 0x80 + 64 * 64 * 4);
  assert.deepEqual(body.subarray(0, 0x80), game.headers.body);
  const face = packs.spriteFile('face', game.headers.face, png, pokedex.png(1, 1, Buffer.from([1, 2, 3, 4])));
  assert.equal(face.length, 0x80 + 44 * 84 * 4, '42x84, in 4x4 tiles');
  // The first tile is the normal face's top left: alpha, red; then green, blue
  assert.deepEqual([...face.subarray(0x80, 0x82)], [200, 200]);
  const encoded = packs.encodeRgba8({ width: 4, height: 4, rgba: Buffer.from(Array.from({ length: 64 }, (_, i) => i)) });
  assert.deepEqual([...encoded.subarray(0, 4)], [3, 0, 7, 4]);
  assert.deepEqual([...encoded.subarray(32, 36)], [1, 2, 5, 6]);
});

test('a Battle Revolution face fills its square: no ring, no see-through corners, the first frame of two', () => {
  // Its icon: a red picture inside a grey ring, see-through outside; a second frame, blue, beside it.
  const rgba = Buffer.alloc(96 * 48 * 4);
  for (let y = 0; y < 48; y++) for (let x = 0; x < 96; x++) {
    const distance = Math.hypot((x % 48) - 23.5, y - 23.5), o = (y * 96 + x) * 4;
    const color = distance > 24.5 ? [0, 0, 0, 0] : distance > 22.5 ? [168, 168, 168, 255] : x < 48 ? [200, 0, 0, 255] : [0, 0, 200, 255];
    rgba.set(color, o);
  }
  const face = packs.battleRevolutionFace(pokedex.png(96, 48, rgba));
  assert.equal(face.width, 42);
  assert.equal(face.height, 42);
  for (let i = 0; i < 42 * 42; i++) assert.deepEqual([...face.rgba.subarray(i * 4, i * 4 + 4)], [200, 0, 0, 255], `pixel ${i}`);
  // Anything else stays as it is
  const plain = pokedex.png(4, 8, Buffer.alloc(128, 9));
  assert.deepEqual(packs.battleRevolutionFace(plain), packs.decodePng(plain));
});

function writePack(root, pack, entries, about) {
  fs.mkdirSync(path.join(root, pack), { recursive: true });
  if (about) fs.writeFileSync(path.join(root, pack, 'pack.json'), about);
  for (const [folder, spec, files = {}] of entries) {
    fs.mkdirSync(path.join(root, pack, folder), { recursive: true });
    fs.writeFileSync(path.join(root, pack, folder, 'pokemon.json'), typeof spec === 'string' ? spec : JSON.stringify(spec));
    for (const [name, data] of Object.entries(files)) fs.writeFileSync(path.join(root, pack, folder, name), data);
  }
}

test('the game\'s other ways: Tyrogue\'s stats, Wurmple\'s personality, Shedinja alongside, Feebas\'s beauty', () => {
  const game = tables();
  const target = value => game.species.find(each => each.name === value).id;
  const bytes = evolution => { const b = packs.evolutionBytes(evolution, game, target); return [b[0], b.readUInt16BE(2), b.readUInt16BE(4)]; };
  assert.deepEqual(bytes({ into: 'Raichu', level: 20, stats: 'attack' }), [8, 20, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', level: 20, stats: 'equal' }), [9, 20, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', level: 20, stats: 'defense' }), [10, 20, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', level: 7, personality: 1 }), [11, 7, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', level: 7, personality: 2 }), [12, 7, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', level: 20, alongside: true }), [14, 20, 26]);
  assert.deepEqual(bytes({ into: 'Raichu', beauty: 170 }), [15, 170, 26]);
  assert.throws(() => bytes({ into: 'Raichu', level: 20, stats: 'speed' }), /"stats" is "attack" or "equal" or "defense"/);
  assert.throws(() => bytes({ into: 'Raichu', level: 20, personality: 'constructor' }), /"personality" is 1 or 2/);
  assert.throws(() => bytes({ into: 'Raichu', level: 20, gender: 'male', stats: 'attack' }), /only one of/);
  assert.throws(() => bytes({ into: 'Raichu', item: 'Moon Stone', alongside: true }), /"alongside" goes with "level"/);
  assert.throws(() => bytes({ into: 'Raichu', beauty: 300 }), /"beauty" must be a whole number from 0 to 255/);
  // levelling up holding an item, from a level in the second byte (Cosmoem's Sun Stone from 53), and any level without
  const held = packs.evolutionBytes({ into: 'Raichu', heldItem: 'Sun Stone', level: 53 }, game, target);
  assert.deepEqual([...held], [20, 53, 0, 93, 0, 26]);
  assert.deepEqual([...packs.evolutionBytes({ into: 'Raichu', heldItem: 'Moon Stone' }, game, target)], [20, 0, 0, 94, 0, 26]);
  assert.throws(() => bytes({ into: 'Raichu', heldItem: 'Sun Stone', level: 101 }), /level/);
});

test('"evolvesFrom" adds an evolution into a pack Pokémon to the game\'s own Pokémon', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-'));
  try {
    const game = tables();
    // Pikachu evolves into Raichu by Thunder Stone on the disc (the game's 7, 96)
    const pikachu = game.species[0].row;
    pikachu[0x9c] = 7; pikachu.writeUInt16BE(96, 0x9e); pikachu.writeUInt16BE(26, 0xa0);
    writePack(root, 'moon', [
      ['moonfang', { base: 'Umbreon', name: 'Moonfang', evolvesFrom: [{ from: 'Pikachu', item: 'Moon Stone' }, { from: 26, level: 40, gender: 'female' }] }],
      ['twice', { base: 'Umbreon', name: 'Twice', evolvesFrom: [{ from: 'Pikachu', level: 50 }, { from: 'Pikachu', level: 50 }] }]
    ]);
    const loaded = packs.loadPacks(root, game, { ids: {} });
    assert.deepEqual(loaded.problems, []);
    const moonfang = loaded.pokemon.find(each => each.folder === 'moonfang'), twice = loaded.pokemon.find(each => each.folder === 'twice');
    const { rows, problems } = packs.ownRows(game, { ownSpecies: [] }, [], loaded.pokemon);
    assert.deepEqual(problems, []);
    assert.deepEqual(rows.map(row => row.id), [25, 26]);
    const evolution = (row, i) => [row.evolutions[i * 6], row.evolutions.readUInt16BE(i * 6 + 2), row.evolutions.readUInt16BE(i * 6 + 4)];
    assert.deepEqual(evolution(rows[0], 0), [7, 96, 26], 'its own first');
    assert.deepEqual(evolution(rows[0], 1), [7, 94, moonfang.id], 'then the pack\'s, into the row the pack Pokémon has');
    assert.deepEqual(evolution(rows[0], 2), [4, 50, twice.id], 'the same evolution twice goes in once');
    assert.deepEqual(evolution(rows[0], 3), [0, 0, 0]);
    assert.deepEqual(evolution(rows[1], 0), [19, 40, moonfang.id]);
    assert.ok(rows[0].moves.equals(pikachu.subarray(0xba, 0xba + 80)), 'its level-up moves stay the disc\'s');
    // After a generation's, and not where all five places are taken
    const generation = { ownSpecies: [{ id: 25, national: 25, levelUp: [[1, 33]], evolutions: [{ into: 'Raichu', level: 30 }] }] };
    assert.deepEqual(evolution(packs.ownRows(game, generation, [], loaded.pokemon).rows[0], 1), [4, 30, 26]);
    for (let i = 0; i < 5; i++) { game.species[1].row[0x9c + i * 6] = 4; game.species[1].row.writeUInt16BE(25, 0xa0 + i * 6); }
    const full = packs.ownRows(game, { ownSpecies: [] }, [], loaded.pokemon);
    assert.deepEqual(full.rows.map(row => row.id), [25, 26], 'past the five places (the MORE chunk)');
    assert.deepEqual(full.problems, []);
    assert.equal(full.rows[1].more.evolutions.length, 1);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('an evolution into a pack Pokémon names it by its folder or its name, from its own pack or another', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-'));
  try {
    // The player's report: Fanglite in its own pack evolves into Frostfang, in another
    writePack(root, 'fanglite', [['Fanglite', { base: 'Umbreon', name: 'Fanglite', evolutions: [{ into: 'Frostfang', level: 30 }] }]]);
    writePack(root, 'frostfang', [['ice-wolf', { base: 'Umbreon', name: 'Frostfang' }]]);
    writePack(root, 'mixed', [
      ['pup', { base: 'Umbreon', name: 'Pup', evolutions: [{ into: 'WOLF', level: 20 }, { into: 'ice-wolf', level: 40 }, { into: 'frostfang/Ice-Wolf', level: 50 }, { into: 'Raichu', level: 60 }] }],
      ['wolf', { base: 'Umbreon', name: 'Wolf' }],
      ['raichu', { base: 'Umbreon', name: 'Raichu' }],
      ['lost', { base: 'Umbreon', name: 'Lost', evolutions: [{ into: 'Nothing', level: 30 }] }]
    ]);
    writePack(root, 'twins', [['a', { base: 'Umbreon', name: 'Twin' }]]);
    writePack(root, 'twins2', [['b', { base: 'Umbreon', name: 'Twin' }], ['c', { base: 'Umbreon', name: 'C', evolutions: [{ into: 'Twin', level: 30 }] }]]);
    writePack(root, 'zz', [['d', { base: 'Umbreon', name: 'D', evolutions: [{ into: 'Twin', level: 30 }] }]]);
    const loaded = packs.loadPacks(root, tables(), { ids: {} });
    const id = name => loaded.pokemon.find(each => each.key === name).id;
    const into = (name, i) => loaded.pokemon.find(each => each.key === name).row.readUInt16BE(0x9c + i * 6 + 4);
    assert.equal(into('fanglite/Fanglite', 0), id('frostfang/ice-wolf'), 'by name, in another pack');
    assert.equal(into('mixed/pup', 0), id('mixed/wolf'), 'by name in its own pack, whatever the case');
    assert.equal(into('mixed/pup', 1), id('frostfang/ice-wolf'), 'by folder in another pack');
    assert.equal(into('mixed/pup', 2), id('frostfang/ice-wolf'), 'as pack/folder');
    assert.equal(into('mixed/pup', 3), id('mixed/raichu'), 'its own pack before the game');
    assert.equal(into('twins2/c', 0), id('twins2/b'), 'its own pack before another');
    const said = loaded.problems.map(problem => `${problem.entry}: ${problem.message}`);
    assert.ok(said.includes('lost: evolution "into" "Nothing" isn\'t a Pokémon in the game or in your packs'), said.join('\n'));
    assert.ok(said.includes('d: evolution "into" "Twin" is in more than one pack: name it as "twins/a" or "twins2/b"'), said.join('\n'));
    assert.equal(said.length, 2);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('what "evolvesFrom" gets wrong is said plainly', () => {
  const game = tables();
  const wrong = (evolvesFrom, pattern) => assert.throws(() => packs.buildRow({ base: 'Umbreon', name: 'X', evolvesFrom }, game, noTarget), pattern);
  wrong({ from: 'Pikachu', level: 30 }, /"evolvesFrom" must list up to 5/);
  wrong([{ level: 30 }], /needs "from"/);
  wrong([{ from: 'Pikachu', into: 'Raichu', level: 30 }], /has no "into"/);
  wrong([{ from: 'moonfang', level: 30 }], /"evolvesFrom" "moonfang" isn't a Pokémon in the game: it takes the game's own Pokémon/);
  wrong([{ from: 'Pikachu' }], /needs one of "level"/);
});

test('one of the game\'s Pokémon as a pokemon.json makes its very row again', () => {
  const game = tables();
  game.moveNames = new Map([[33, 'Tackle'], [44, 'Bite'], [247, 'Shadow Ball'], [85, 'Thunderbolt']]);
  game.abilityNames = new Map([[26, 'Levitate'], [9, 'Static'], [28, 'Synchronize']]);
  const row = game.species[2].row;
  row[0x00] = 3; row[0x01] = 45; row[0x02] = 31; row.writeUInt16BE(184, 0x06); row.writeUInt16BE(35, 0x08);
  row.writeUInt16BE(303, 0x0a); row.writeUInt16BE(595, 0x0c); row[0x30] = 17; row[0x31] = 7; row[0x32] = 28; row[0x33] = 0;
  STAT_VALUES.forEach((value, i) => row.writeUInt16BE(value, 0x84 + i * 2));
  row.writeUInt16BE(2, 0x90 + 4 * 2);
  row[0x34 + 5] = 1; row[0x34 + 50 + 2] = 1;
  [[1, 33], [1, 44], [9, 247], [20, 999]].forEach(([level, move], i) => { row[0xba + i * 4] = level; row.writeUInt16BE(move, 0xbc + i * 4); });
  [[8, 20, 26], [11, 7, 25], [14, 20, 26], [15, 170, 25], [6, 199, 26]].forEach(([kind, condition, into], i) => {
    row[0x9c + i * 6] = kind; row.writeUInt16BE(condition, 0x9e + i * 6); row.writeUInt16BE(into, 0xa0 + i * 6);
  });
  const spec = packs.exportSpec(game, 197);
  assert.deepEqual(spec.moves, [[1, 'Tackle'], [1, 'Bite'], [9, 'Shadow Ball'], [20, 999]], 'a move without a name the game finds again is by number');
  assert.deepEqual(spec.abilities, ['Synchronize']);
  assert.deepEqual(spec.tms, ['TM06', 'HM03']);
  assert.equal(spec.height, 1);
  assert.equal(spec.weight, 27);
  assert.equal(spec.gender, 12.5);
  assert.deepEqual(spec.evolutions, [{ into: 'Raichu', level: 20, stats: 'attack' }, { into: 'Pikachu', level: 7, personality: 1 },
    { into: 'Raichu', level: 20, alongside: true }, { into: 'Pikachu', beauty: 170 }, { into: 'Raichu', trade: 'Metal Coat' }]);
  game.moves.set('x', 999);   // the game has the move, by number only
  const target = value => game.species.find(each => each.name === value || each.national === value).id;
  const again = packs.buildRow(JSON.parse(packs.formatJson(spec)), game, target);
  assert.ok(again.row.equals(row), 'the same bytes');
  // An evolution a pokemon.json can't say leaves them out, so the base's (this Pokémon's) stay
  row[0x9c] = 99;
  assert.equal(packs.exportSpec(game, 197).evolutions, undefined);
});

test('a pokemon.json is written as a person would: short lists on one line, long ones wrapped', () => {
  const text = packs.formatJson({ base: 'Kirlia', stats: { hp: 38, speed: 50 }, moves: [[1, 'Growl'], [6, 'Confusion']], tms: Array.from({ length: 20 }, (_, i) => `TM${10 + i}`), evolutions: [] });
  assert.equal(text, [
    '{',
    '  "base": "Kirlia",',
    '  "stats": { "hp": 38, "speed": 50 },',
    '  "moves": [[1, "Growl"], [6, "Confusion"]],',
    '  "tms": [',
    '    "TM10", "TM11", "TM12", "TM13", "TM14", "TM15", "TM16", "TM17", "TM18", "TM19", "TM20", "TM21",',
    '    "TM22", "TM23", "TM24", "TM25", "TM26", "TM27", "TM28", "TM29"',
    '  ],',
    '  "evolutions": []',
    '}'].join('\n'));
});

const STAT_VALUES = [95, 65, 110, 60, 130, 65];

// A later generation's Pokémon as generationPokemon gives it: Lucario (448, the game's 474) with a model and cry of its own
function lucario(game) {
  const row = Buffer.from(game.species[2].row);
  row.writeUInt16BE(448, 0x12); row[0x30] = 1; row[0x31] = 8;
  return { id: 474, national: 448, name: 'LUCARIO', row, more: { evolutions: [], moves: [] }, assets: { model: Buffer.alloc(0x400, 4) },
    images: { body: null, face: null }, icon: null, cry: { rate: 32000, samples: new Int16Array(4), wav: Buffer.from('cry') } };
}

test('reloading custom evolutions keeps cached generation rows and overflow evolutions intact', () => {
  const game = tables(), cached = lucario(game), untouched = { id: 475 };
  const preview = level => {
    const bytes = Buffer.from([4, 0, 0, level, 4, 76]);
    const custom = level ? [{ evolvesFrom: [{ from: cached.id, bytes }] }] : [];
    const pokemon = packs.previewEvolutionRows([cached, untouched], custom);
    packs.ownRows(game, { ownSpecies: [] }, pokemon, custom);
    assert.equal(pokemon[1], untouched);
    assert.equal(pokemon[0].images, cached.images);
    return pokemon[0];
  };
  const first = preview(35), changed = preview(60);
  assert.equal(first.row.readUInt16BE(0x9e), 35);
  assert.equal(changed.row.readUInt16BE(0x9e), 60);
  assert.equal(changed.row[0xa2], 0);
  assert.equal(preview(null).row[0x9c], 0);

  // With all five slots taken, a pack adds its evolution to the overflow list instead.
  for (let i = 0; i < 5; i++) cached.row[0x9c + 6 * i] = 1;
  cached.more.evolutions.push(Buffer.from([4, 0, 0, 20, 4, 75]));
  const levels = level => preview(level).more.evolutions.map(bytes => bytes.readUInt16BE(2));
  assert.deepEqual(levels(35), [20, 35]);
  assert.deepEqual(levels(60), [20, 60]);
  assert.deepEqual(levels(null), [20]);
});

test('a pack takes all seven generations\' Pokémon: the ones the settings bring, as the game\'s own are', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-'));
  try {
    const game = tables(), generation = lucario(game);
    const forPacks = packs.packTables(game, { moves: [], abilities: [] }, [generation]);
    // (a later Pokémon the settings don't bring, made as its generation would: Riolu, here with nothing of its own)
    forPacks.later.makeSpecies = value => (forPacks.later.species(value)?.number === 447
      ? { id: null, national: 447, name: 'RIOLU', row: (() => { const row = Buffer.from(game.species[2].row); row.writeUInt32BE(packs.DOLL_MODEL, 0x2c); row[0x9c] = 1; row.writeUInt16BE(474, 0xa0); row[0xa2] = 1; row.writeUInt16BE(1100 - 1, 0xa6); return row; })(),
        looks: { assets: {}, images: {}, doll: true, cry: null } } : null);
    forPacks.later.standInModel = value => (forPacks.later.species(value)?.number === 447 ? 77 : null);
    writePack(root, 'later', [
      ['aura', { base: 'Lucario', name: 'Aura', evolutions: [{ into: 'Lucario', item: 'Dusk Stone' }, { into: 'Garchomp', level: 48 }, { into: 'Raichu', level: 30, gender: 'male' }],
        evolvesFrom: [{ from: 'Lucario', heldItem: 'Razor Claw' }, { from: 'Garchomp', level: 60 }] }],
      ['owncry', { base: 'Umbreon', name: 'Owncry', cry: 'lucario' }],
      ['riolu', { base: 'Riolu', name: 'Riolux' }],
      ['riolumodel', { base: 'Riolu', name: 'Riolumodel' }, { 'model.pkx': Buffer.alloc(0x400, 5) }],
      ['wrong', { base: 'Lucariooo', name: 'Wrong' }]
    ]);
    const loaded = packs.loadPacks(root, forPacks, { ids: {} });
    const by = folder => loaded.pokemon.find(each => each.folder === folder);
    const aura = by('aura');
    assert.equal(aura.base.looks, generation, 'based on Lucario as the settings bring it');
    assert.deepEqual([aura.row.readUInt16BE(0x12), aura.row[0x30], aura.row[0x31]], [448, 1, 8]);
    assert.equal(aura.assets.model, generation.assets.model, 'with no model of its own, Lucario\'s');
    assert.equal(aura.cry, generation.cry, 'and its cry');
    // into Lucario by a Dusk Stone: by level 35, as the later generations' own; Garchomp isn't in the game: left out
    const evolutions = [0, 1, 2].map(i => [aura.row[0x9c + i * 6], aura.row.readUInt16BE(0x9e + i * 6), aura.row.readUInt16BE(0xa0 + i * 6)]);
    assert.deepEqual(evolutions, [[4, 35, 474], [18, 30, 26], [0, 0, 0]]);
    assert.equal(by('owncry').cry, generation.cry, '"cry" naming a later Pokémon: its cry');
    // Riolu's generation isn't on: made as it would be, its doll; its evolution into Lucario stays, its other is left out
    const riolu = by('riolu');
    assert.equal(riolu.doll, true);
    assert.equal(riolu.row.readUInt32BE(0x2c), packs.DOLL_MODEL);
    // with a model of its own, no doll: its stand-in's model id, so the game shows its model
    assert.equal(by('riolumodel').doll, undefined);
    assert.equal(by('riolumodel').row.readUInt32BE(0x2c), 77);
    assert.deepEqual([riolu.row[0x9c], riolu.row.readUInt16BE(0xa0), riolu.row[0xa2]], [1, 474, 0]);
    assert.match(loaded.problems.map(problem => `${problem.entry}: ${problem.message}`).join('\n'), /^wrong: base "Lucariooo" isn't a Pokémon in the game$/);
    // "evolvesFrom" Lucario: into Lucario's own row (by level 35 for its Razor Claw); Garchomp's is left out
    packs.ownRows(game, { ownSpecies: [] }, [generation], loaded.pokemon);
    assert.deepEqual([generation.row[0x9c], generation.row.readUInt16BE(0x9e), generation.row.readUInt16BE(0xa0)], [4, 35, aura.id]);
    assert.equal(aura.evolvesFrom.length, 1);
    // Make a pack of Lucario: the pack it makes is Lucario again
    const spec = packs.exportSpec(forPacks, 448);
    assert.equal(spec.base, 'Lucario');
    assert.equal(spec.name, 'LUCARIO');
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('packs are read from their folders; what is wrong is left out and said', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-'));
  try {
    const png = pokedex.png(2, 2, Buffer.alloc(16, 90)), model = Buffer.alloc(0x400, 7);
    writePack(root, 'moon', [
      ['moonfang', { base: 'Umbreon', name: 'Moonfang', evolutions: [{ into: 'eclipse', level: 40 }, { into: 'broken', level: 50 }] }, { 'model.pkx': model, 'body.png': png, 'face.png': png }],
      ['eclipse', { base: 'Umbreon', name: 'Eclipse' }],
      ['broken', '{ not json'],
      ['shinyonly', { base: 'Umbreon', name: 'Shiny' }, { 'model-shiny.pkx': model }]
    ], JSON.stringify({ name: 'Moon Pack', author: 'Someone' }));
    writePack(root, 'empty', []);
    fs.mkdirSync(path.join(root, '..bad'), { recursive: true });
    const loaded = packs.loadPacks(root, tables(), { ids: { 'gone/old': 252 } });
    const preview = packs.loadPacks(root, tables(), { ids: { 'gone/old': 252 } }, { preview: true });
    assert.deepEqual(preview.problems, loaded.problems);
    assert.deepEqual(preview.pokemon.map(each => each.id), loaded.pokemon.map(each => each.id));
    assert.equal(preview.pokemon[1].assets.model, path.join(root, 'moon', 'moonfang', 'model.pkx'));
    assert.deepEqual(preview.pokemon[1].images.body, png);
    assert.equal(preview.pokemon[1].assets.body, undefined);
    assert.deepEqual(loaded.pokemon.map(each => [each.key, each.id, each.name]), [['moon/eclipse', 254, 'ECLIPSE'], ['moon/moonfang', 255, 'MOONFANG']]);
    const moonfang = loaded.pokemon[1];
    assert.equal(moonfang.packName, 'Moon Pack');
    assert.deepEqual(moonfang.assets.model, model);
    assert.ok(moonfang.assets.body && moonfang.assets.face && !moonfang.assets.modelShiny);
    assert.deepEqual([moonfang.row[0x9c], moonfang.row.readUInt16BE(0xa0)], [4, 254], 'evolves into Eclipse');
    assert.equal(moonfang.row[0x9c + 6], 0, 'the evolution into a Pokémon that was left out is gone');
    const problems = loaded.problems.map(problem => `${problem.pack}/${problem.entry || ''}: ${problem.message}`);
    assert.ok(problems.some(text => text.startsWith('moon/broken: pokemon.json isn\'t valid JSON')), problems.join('\n'));
    assert.ok(problems.some(text => text.startsWith('moon/shinyonly: model-shiny.pkx needs a model.pkx')), problems.join('\n'));
    assert.ok(problems.some(text => text.startsWith('moon/moonfang: evolves into a Pokémon that couldn\'t be loaded')), problems.join('\n'));
    assert.ok(problems.some(text => text.startsWith('empty/: has no Pokémon')), problems.join('\n'));
    assert.deepEqual(loaded.missing, ['gone/old']);
    assert.equal(loaded.registry.ids['moon/broken'], 253, 'a Pokémon with a problem keeps its row for when it\'s fixed');
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('the game\'s file holds chunks of Pokémon, new moves and rules', () => {
  const game = tables();
  const built = packs.buildRow({ base: 'Umbreon', name: 'Moonfang' }, game, noTarget);
  const move = { id: 358, name: 'ROOST', description: 'Heals.', row: Buffer.alloc(0x38, 7) };
  const rules = { generation: 4, features: 3, categories: Buffer.from([0, 1, 2]), changed: [{ id: 57, row: Buffer.alloc(0x38, 9) }] };
  const file = packs.compile({ pokemon: [{ id: 253, ...built, assets: { model: Buffer.from([1, 2, 3]), face: Buffer.from([9, 9, 9, 9]) } }], moves: [move], rules });
  assert.equal(file.toString('latin1', 0, 4), 'CPKM');
  assert.deepEqual([file.readUInt32BE(4), file.readUInt32BE(8)], [2, 3]);
  const chunks = {};
  for (let at = 16; at < file.length;) {
    const tag = file.toString('latin1', at, at + 4), size = file.readUInt32BE(at + 4);
    chunks[tag] = file.subarray(at + 8, at + 8 + size);
    at += 8 + Math.ceil(size / 4) * 4;
  }
  assert.deepEqual(Object.keys(chunks), ['SPEC', 'MOVE', 'MECH']);
  const spec = chunks.SPEC;
  assert.deepEqual([spec.readUInt32BE(0), spec.readUInt16BE(4), spec.readUInt16BE(6), spec.readUInt16BE(8)], [1, 253, 197, 8]);
  assert.deepEqual(spec.subarray(12, 12 + 0x11c), built.row);
  let at = 12 + 0x11c + 16;
  const sizes = [];
  for (let i = 0; i < 6; i++) { const size = spec.readUInt32BE(at); sizes.push(size); at += 4 + Math.ceil(size / 4) * 4; }
  assert.deepEqual(sizes, [3, 0, 0, 0, 4, 0]);
  assert.equal(at, spec.length);
  const moves = chunks.MOVE;
  assert.deepEqual([moves.readUInt32BE(0), moves.readUInt16BE(4), moves.readUInt16BE(6), moves.readUInt16BE(8)], [1, 358, 5, 6]);
  assert.equal(moves[12], 7, 'its row');
  assert.equal(moves.readUInt16BE(12 + 0x38), 'R'.charCodeAt(0), 'then its name');
  const mech = chunks.MECH;
  assert.deepEqual([mech[0], mech.readUInt32BE(4), mech.readUInt16BE(8), mech.readUInt16BE(10)], [4, 3, 3, 1]);
  assert.deepEqual([...mech.subarray(12, 15)], [0, 1, 2]);
  assert.equal(mech.readUInt16BE(16), 57, 'a changed move, after the categories padded to 4');
});

test('the Pokédex shows a pack Pokémon as it shows the game\'s, with where it is from', () => {
  const game = tables();
  const built = packs.buildRow({ base: 'Pikachu', form: 'Storm', abilities: ['Static'], evolutions: [{ into: 'Raichu', level: 30 }], description: 'Crackles.' }, game,
    value => game.species.find(each => each.name === value).id);
  const [entry] = packs.pokedexEntries([{ id: 252, key: 'p/storm', pack: 'p', folder: 'storm', packName: 'Weather', author: 'Me', credits: 'Them, for the model.', ...built, assets: {} }], game);
  assert.equal(entry.name, 'Pikachu (Storm)');
  assert.equal(entry.national, 25);
  assert.deepEqual(entry.abilities, ['Static']);
  assert.deepEqual(entry.evolutions, [26]);
  assert.deepEqual(entry.evolutionWays, [{ text: 'Level 30', level: 30 }]);
  assert.equal(entry.status.kind, 'pack');
  assert.match(entry.status.note, /^Weather, by Me\. Based on Pikachu\. Crackles\. Credits: Them, for the model\.$/);
});

// A WAV file of PCM: channels of samples, frame by frame
function wavFile(rate, channels, bits, frames, { extensible = false } = {}) {
  const width = bits / 8, data = Buffer.alloc(frames.length * channels * width);
  frames.forEach((frame, i) => frame.forEach((value, c) => {
    const at = (i * channels + c) * width;
    if (bits === 16) data.writeInt16LE(value, at); else data[at] = value;
  }));
  const fmt = Buffer.alloc(extensible ? 40 : 16);
  fmt.writeUInt16LE(extensible ? 0xfffe : 1, 0); fmt.writeUInt16LE(channels, 2); fmt.writeUInt32LE(rate, 4);
  fmt.writeUInt32LE(rate * channels * width, 8); fmt.writeUInt16LE(channels * width, 12); fmt.writeUInt16LE(bits, 14);
  if (extensible) fmt.writeUInt16LE(1, 24);   // its sub-format's first two bytes: PCM
  const chunk = (id, body) => { const head = Buffer.alloc(8); head.write(id, 0, 'latin1'); head.writeUInt32LE(body.length, 4); return Buffer.concat([head, body, Buffer.alloc(body.length & 1)]); };
  const list = chunk('LIST', Buffer.from('INFOx'));   // a chunk of another kind, of odd size, is passed over
  const body = Buffer.concat([Buffer.from('WAVE'), chunk('fmt ', fmt), list, chunk('data', data)]);
  return Buffer.concat([Buffer.from('RIFF'), Buffer.from(Uint32Array.of(body.length).buffer), body]);
}

test('a cry.wav is read as the game plays it: mono, 16-bit, at its own rate', () => {
  const mono = packs.readCry(wavFile(32000, 1, 16, [[100], [-200], [32767]]));
  assert.equal(mono.rate, 32000);
  assert.deepEqual([...mono.samples], [100, -200, 32767]);
  const stereo = packs.readCry(wavFile(22050, 2, 16, [[100, 300], [-1, -2]], { extensible: true }));
  assert.deepEqual([stereo.rate, ...stereo.samples], [22050, 200, -2], 'the channels\' mean');
  assert.deepEqual([...packs.readCry(wavFile(11025, 1, 8, [[128], [255], [0]])).samples], [0, 127 << 8, -32768], '8-bit is unsigned');
  assert.throws(() => packs.readCry(Buffer.from('not a wav file at all')), /isn't a WAV file/);
  const float = wavFile(32000, 1, 16, [[1]]); float.writeUInt16LE(3, 20);
  assert.throws(() => packs.readCry(float), /8- or 16-bit PCM/);
  assert.throws(() => packs.readCry(wavFile(96000, 1, 16, [[1]])), /8000 to 48000 Hz/);
  assert.throws(() => packs.readCry(wavFile(8000, 1, 8, Array.from({ length: 32000 * 4 + 1 }, () => [128]))), /longer than 4 seconds/);
});

test('a Pokémon\'s own cry goes to the game in a chunk of its own, after its row', () => {
  const game = tables();
  const built = packs.buildRow({ base: 'Umbreon', name: 'Moonfang' }, game, noTarget);
  const cry = { rate: 32000, samples: Int16Array.of(1, -2, 300) };
  const file = packs.compile({ pokemon: [{ id: 253, ...built, assets: {}, cry }, { id: 254, ...built, assets: {} }] });
  const chunks = {};
  for (let at = 16; at < file.length;) {
    const tag = file.toString('latin1', at, at + 4), size = file.readUInt32BE(at + 4);
    chunks[tag] = file.subarray(at + 8, at + 8 + size);
    at += 8 + Math.ceil(size / 4) * 4;
  }
  assert.deepEqual(Object.keys(chunks), ['SPEC', 'CRYS']);
  const crys = chunks.CRYS;
  assert.deepEqual([crys.readUInt32BE(0), crys.readUInt16BE(4), crys.readUInt16BE(6), crys.readUInt32BE(8), crys.readUInt32BE(12)], [1, 253, 0, 32000, 3]);
  assert.deepEqual([crys.readInt16BE(16), crys.readInt16BE(18), crys.readInt16BE(20)], [1, -2, 300], 'big-endian, as ARAM has it');
  assert.equal(crys.length, 24, 'padded to 4');
  assert.equal(packs.compile({ pokemon: [{ id: 254, ...built, assets: {} }] }).includes('CRYS'), false, 'no chunk without a cry');
});

test('Mega cries keep the species voice and both form numbers separate, even with older models', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'mega-cries-'));
  try {
    const folder = path.join(root, '6', 'forms');
    const entries = [1, 2].map(form => ({ folder: 'mega-' + form, name: 'Mega Charizard ' + (form === 1 ? 'X' : 'Y'), kind: 'mega', form }));
    for (const entry of entries) {
      const dir = path.join(folder, entry.folder);
      fs.mkdirSync(dir, { recursive: true });
      fs.writeFileSync(path.join(dir, 'model.pkx'), Buffer.alloc(0x140));
      fs.writeFileSync(path.join(dir, 'cry.wav'), wavFile(32000, 1, 16, [[entry.form * 100]]));
    }
    fs.writeFileSync(path.join(folder, 'forms.json'), JSON.stringify(entries));
    const read = () => packs.formModels({ species: [{ national: 6, id: 6 }] }, root);
    const forms = read();
    const base = { id: 6, name: 'Charizard', row: Buffer.alloc(0x11c), assets: {}, base: {}, cry: { rate: 32000, samples: [50] } };
    const file = packs.compile({ pokemon: [base], forms: [...forms, ...forms] });
    const chunk = file.subarray(file.indexOf('CRYS') + 8);
    assert.equal(chunk.readUInt32BE(0), 3);
    assert.deepEqual([4, 20, 36].map(at => [chunk.readUInt16BE(at), chunk.readUInt16BE(at + 2), chunk.readInt16BE(at + 12)]),
      [[6, 0, 50], [6, 1, 100], [6, 2, 200]]);
    fs.unlinkSync(path.join(folder, 'mega-1', 'cry.wav'));
    fs.writeFileSync(path.join(folder, 'mega-2', 'cry.wav'), 'broken');
    const older = read();
    assert.equal(older.length, 2);
    assert.equal(packs.compile({ forms: older }).includes('CRYS'), false);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('Primal Reversion cries belong to the right game species even though both forms share a name', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'primal-cries-'));
  try {
    const species = [{ national: 382, id: 404 }, { national: 383, id: 405 }];
    for (const { national } of species) {
      const folder = path.join(root, String(national), 'forms');
      const entry = { folder: 'primal-reversion', name: 'Primal Reversion', kind: 'mega', form: 1 };
      const dir = path.join(folder, entry.folder);
      fs.mkdirSync(dir, { recursive: true });
      fs.writeFileSync(path.join(folder, 'forms.json'), JSON.stringify([entry]));
      fs.writeFileSync(path.join(dir, 'model.pkx'), Buffer.alloc(0x140));
      fs.writeFileSync(path.join(dir, 'cry.wav'), wavFile(24000, 1, 16, [[national]]));
    }
    const file = packs.compile({ forms: packs.formModels({ species }, root) });
    const chunk = file.subarray(file.indexOf('CRYS') + 8);
    assert.equal(chunk.readUInt32BE(0), 2);
    assert.deepEqual([4, 20].map(at => [chunk.readUInt16BE(at), chunk.readUInt16BE(at + 2), chunk.readInt16BE(at + 12)]),
      [[404, 1, 382], [405, 1, 383]]);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('a box icon for XD is the body sprite cut to what shows, in RGB5A3 colours with 0 see-through', () => {
  // 64x64: see-through but for a 2x2 square at (1,2) of red, white, and two half see-through greens; its shiny one blue
  const picture = colour => {
    const rgba = Buffer.alloc(64 * 64 * 4);
    rgba.set([255, 0, 0, 255], (2 * 64 + 1) * 4); rgba.set(colour, (2 * 64 + 2) * 4);
    rgba.set([0, 255, 0, 128], (3 * 64 + 1) * 4); rgba.set([0, 255, 0, 128], (3 * 64 + 2) * 4);
    return pokedex.png(64, 64, rgba);
  };
  const icon = packs.boxIcon(picture([255, 255, 255, 255]), picture([0, 0, 255, 255]));
  assert.equal(icon.width, 2);
  assert.equal(icon.height, 2);
  const [normal, shiny] = icon.images;
  assert.equal(normal.palette[0], 0, 'colour 0 is see-through');
  assert.deepEqual([...normal.indexes].map(i => normal.palette[i]), [0xFC00, 0xFFFF, 0x40F0, 0x40F0], 'red, white, then green at 4 of 7');
  assert.deepEqual([...shiny.indexes].map(i => shiny.palette[i]), [0xFC00, 0x801F, 0x40F0, 0x40F0]);
  assert.equal(packs.boxIcon(pokedex.png(2, 2, Buffer.alloc(16))), null, 'nothing to show');
  // Smaller than 64 (Battle Revolution's icons are 54x54): made as big as Colosseum shows it, its body sprite 64x64,
  // so it is as big as XD's own icons beside it.
  const small = Buffer.alloc(54 * 54 * 4);
  for (let y = 0; y < 54; y++) for (let x = 8; x < 46; x++) small.set([0, 0, 255, 255], (y * 54 + x) * 4);
  const grown = packs.boxIcon(pokedex.png(54, 54, small));
  assert.deepEqual([grown.width, grown.height], [45, 64], 'a 38x54 picture in its 54x54 square: 45x64');
  // Bigger than 64: fitted inside it. More than 256 colours: the most used 255, the rest the nearest of them.
  const big = Buffer.alloc(128 * 32 * 4);
  for (let i = 0; i < 128 * 32; i++) big.set([i & 255, (i >> 8) * 16, 0, 255], i * 4);
  const fitted = packs.boxIcon(pokedex.png(128, 32, big));
  assert.deepEqual([fitted.width, fitted.height], [64, 16]);
  assert.ok(fitted.images[0].palette.length <= 256);
  assert.equal(fitted.images[1], null, 'no shiny one of its own');
});

test('box icons go to the game in a chunk of their own', () => {
  const game = tables();
  const built = packs.buildRow({ base: 'Umbreon', name: 'Moonfang' }, game, noTarget);
  const icon = { width: 3, height: 1, images: [{ palette: [0, 0x8000], indexes: Buffer.from([1, 0, 1]) }, null] };
  const file = packs.compile({ pokemon: [{ id: 253, ...built, assets: {}, icon }, { id: 254, ...built, assets: {} }] });
  const chunks = {};
  for (let at = 16; at < file.length;) {
    const tag = file.toString('latin1', at, at + 4), size = file.readUInt32BE(at + 4);
    chunks[tag] = file.subarray(at + 8, at + 8 + size);
    at += 8 + Math.ceil(size / 4) * 4;
  }
  assert.deepEqual(Object.keys(chunks), ['SPEC', 'ICON']);
  assert.deepEqual([...chunks.ICON], [0, 0, 0, 1, 0, 253, 3, 1, 0, 2, 0, 0, 0, 0, 0x80, 0, 1, 0, 1, 0, 0, 0, 0, 0]);
  assert.equal(packs.compile({ pokemon: [{ id: 254, ...built, assets: {} }] }).includes('ICON'), false, 'no chunk without an icon');
});

test('save and Pokédex previews skip reading converted models, game icons and cries', t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-preview-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const folder = path.join(root, '387');
  fs.mkdirSync(folder);
  const built = { species: [{ id: 413, number: 387, generation: 4, spec: { base: 'Umbreon', name: 'Turtwig' } }], moves: [] };
  const body = pokedex.png(2, 2, Buffer.alloc(16, 80));
  for (const file of ['body.png', 'body-shiny.png', 'model.pkx', 'model-shiny.pkx', 'cry.wav', 'face.png'])
    fs.writeFileSync(path.join(folder, file), body);
  const read = fs.readFileSync, reads = [];
  t.mock.method(fs, 'readFileSync', (file, ...rest) => {
    if (String(file).startsWith(folder)) reads.push(path.basename(file));
    return read(file, ...rest);
  });
  const preview = mode => packs.generationPokemon(tables(), built, { modelsDirectory: root, listing: true, bodyOnly: mode === 'save' }).pokemon[0];
  const save = preview('save');
  assert.deepEqual(reads, ['body.png', 'body-shiny.png']);
  const dex = preview('pokedex');
  assert.ok(reads.every(name => name.endsWith('.png')));
  assert.deepEqual(save.images.bodyShiny, body);
  assert.equal(save.icon, null);
  assert.deepEqual(dex.images.body, body);
  assert.equal(dex.assets.modelShiny, path.join(folder, 'model-shiny.pkx'));
  assert.equal(dex.cry.file, path.join(folder, 'cry.wav'));
});

test('the models of the form a Battle Revolution Pokémon changes into go to the game in a chunk of their own', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-form-'));
  try {
    // Cherrim's folder: its models, and its Sunshine Form's (pbr2pkx's model-form1.pkx); Turtwig's has none of a form
    const model = byte => Buffer.alloc(0x100, byte);
    const folders = { 421: { 'model.pkx': model(1), 'model-shiny.pkx': model(2), 'model-form1.pkx': model(3), 'model-form1-shiny.pkx': model(4) },
      387: { 'model.pkx': model(5) } };
    for (const [number, files] of Object.entries(folders)) {
      fs.mkdirSync(path.join(root, number), { recursive: true });
      for (const [name, data] of Object.entries(files)) fs.writeFileSync(path.join(root, number, name), data);
    }
    const spec = name => ({ base: 'Umbreon', name });
    const built = { species: [{ id: 447, number: 421, generation: 4, spec: spec('Cherrim') }, { id: 413, number: 387, generation: 4, spec: spec('Turtwig') }], moves: [] };
    const { pokemon } = packs.generationPokemon(tables(), built, { modelsDirectory: root });
    assert.deepEqual(pokemon.map(each => [each.national, each.forms.length]), [[421, 1], [387, 0]]);
    const file = packs.compile({ pokemon });
    const chunks = {};
    for (let at = 16; at < file.length;) {
      const tag = file.toString('latin1', at, at + 4), size = file.readUInt32BE(at + 4);
      chunks[tag] = file.subarray(at + 8, at + 8 + size);
      at += 8 + Math.ceil(size / 4) * 4;
    }
    assert.deepEqual(Object.keys(chunks), ['SPEC', 'FORM']);
    const form = chunks.FORM;
    assert.deepEqual([form.readUInt32BE(0), form.readUInt16BE(4), form.readUInt16BE(6)], [1, 447, 1], 'one form: Cherrim\'s first after its own');
    assert.deepEqual([form.readUInt32BE(8), form[12], form.readUInt32BE(12 + 0x100), form[16 + 0x100]], [0x100, 3, 0x100, 4], 'its model, then its shiny one');
    assert.equal(form.length, 16 + 0x200);
    assert.equal(packs.compile({ pokemon: [pokemon[1]] }).includes('FORM'), false, 'no chunk without a form');
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

// The Pokédex and the team builder list hundreds of these: listing leaves out the game's sprite files and box icons, and
// names the models' and cry's files rather than reading them, so a list doesn't read every model (well over 100 MB).
test('listing a later generation\'s Pokémon reads only what a list shows: models and cry by their paths, no game sprites', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-listing-'));
  try {
    const model = byte => Buffer.alloc(0x100, byte), body = pokedex.png(2, 2, Buffer.alloc(16, 0xff));
    const folder = path.join(root, '421');
    fs.mkdirSync(folder, { recursive: true });
    const files = { 'model.pkx': model(1), 'model-shiny.pkx': model(2), 'model-form1.pkx': model(3), 'model-female.pkx': model(7), 'body.png': body, 'cry.wav': Buffer.from('not a cry') };
    for (const [name, data] of Object.entries(files)) fs.writeFileSync(path.join(folder, name), data);
    const built = { species: [{ id: 447, number: 421, generation: 4, spec: { base: 'Umbreon', name: 'Cherrim' } }], moves: [] };
    const [full] = packs.generationPokemon(tables(), built, { modelsDirectory: root }).pokemon;
    const [listed] = packs.generationPokemon(tables(), built, { modelsDirectory: root, listing: true }).pokemon;
    assert.ok(Buffer.isBuffer(full.assets.model) && full.assets.body && full.icon, 'as the game\'s file has it');
    assert.equal(listed.listing, true);
    assert.equal(listed.assets.model, path.join(folder, 'model.pkx'));
    assert.equal(listed.assets.modelShiny, path.join(folder, 'model-shiny.pkx'));
    assert.equal(listed.assets.body, undefined, 'no game sprite');
    assert.equal(listed.icon, null, 'no box icon');
    assert.deepEqual(listed.images.body, body, 'its picture, for the list to show');
    assert.deepEqual(listed.forms.map(each => [each.form, each.model]),
      [[1, path.join(folder, 'model-form1.pkx')], [packs.FORM_FEMALE, path.join(folder, 'model-female.pkx')]]);
    assert.equal(full.cry, null, 'a cry that can\'t be read is left out of the game\'s file');
    assert.deepEqual(listed.cry, { file: path.join(folder, 'cry.wav') }, 'read when it\'s played');
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

// Issue #296: Shellos and Gastrodon. pbr2pkx (version 28) makes model.pkx and face.png the West Sea's and model-form1 the
// East Sea's with face-form1.png its face; the game gives a Pokémon its sea by its personality (host/pokemonlook.c), and
// a form's face comes from FFAC, so the East Sea's model is shown with the East Sea's face, not the West Sea's.
test('a Battle Revolution form 1 with a face of its own (the East Sea\'s Shellos) takes that face into FFAC', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-sea-'));
  try {
    const model = byte => Buffer.alloc(0x100, byte);
    const face = (r, g, b) => pokedex.png(2, 2, Buffer.from(Array(4).fill([r, g, b, 0xff]).flat()));
    const folders = { 422: { 'model.pkx': model(1), 'model-shiny.pkx': model(2), 'model-form1.pkx': model(3), 'model-form1-shiny.pkx': model(4),
      'face.png': face(0xf0, 0x90, 0xc0), 'face-form1.png': face(0x20, 0x80, 0xf0), 'face-form1-shiny.png': face(0x60, 0x40, 0xa0) },
      421: { 'model.pkx': model(5), 'model-form1.pkx': model(6) } };
    for (const [number, files] of Object.entries(folders)) {
      fs.mkdirSync(path.join(root, number), { recursive: true });
      for (const [name, data] of Object.entries(files)) fs.writeFileSync(path.join(root, number, name), data);
    }
    const t = tables();
    const spec = name => ({ base: 'Umbreon', name });
    const built = { species: [{ id: 448, number: 422, generation: 4, spec: spec('Shellos') }, { id: 447, number: 421, generation: 4, spec: spec('Cherrim') }], moves: [] };
    const { pokemon } = packs.generationPokemon(t, built, { modelsDirectory: root });
    const [shellos, cherrim] = pokemon;
    assert.equal(shellos.forms.length, 1);
    assert.ok(Buffer.isBuffer(shellos.forms[0].face), 'the East Sea\'s face');
    assert.notDeepEqual(shellos.forms[0].face, shellos.assets.face, 'not the West Sea\'s');
    // the East Sea's face (blue) above its shiny one (purple), as spriteFile lays them out
    assert.deepEqual(shellos.forms[0].face, packs.spriteFile('face', t.headers.face, folders[422]['face-form1.png'], folders[422]['face-form1-shiny.png']));
    assert.equal(cherrim.forms.length, 1);
    assert.equal(cherrim.forms[0].face, undefined, 'Cherrim\'s Sunshine Form has no face of its own: as before');
    const file = packs.compile({ pokemon });
    const chunks = new Map();
    for (let at = 16; at < file.length;) {
      const tag = file.toString('latin1', at, at + 4), size = file.readUInt32BE(at + 4);
      chunks.set(tag, file.subarray(at + 8, at + 8 + size));
      at += 8 + Math.ceil(size / 4) * 4;
    }
    const form = chunks.get('FORM');
    assert.equal(form.readUInt32BE(0), 2, 'both form 1 models');
    const ffac = chunks.get('FFAC');
    assert.ok(ffac, 'FFAC chunk emitted');
    assert.equal(ffac.readUInt32BE(0), 1, 'one face: Shellos\'s East Sea, not Cherrim\'s');
    assert.deepEqual([ffac.readUInt16BE(4), ffac.readUInt16BE(6), ffac.readUInt16BE(8)], [448, 1, 0], 'species, form 1, no name');
    const faceLen = ffac.readUInt32BE(12);
    assert.deepEqual(ffac.subarray(16, 16 + faceLen), shellos.forms[0].face);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('Replace all models: the game\'s own Pokémon\'s Battle Revolution models go to the game in a chunk of their own', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-look-'));
  try {
    // Pikachu with both models, Umbreon with no shiny one, Raichu with one too small to be a model; Turtwig's folder
    // (a later generation's) isn't the game's own
    const model = byte => Buffer.alloc(0x100, byte);
    const folders = { 25: { 'model.pkx': model(1), 'model-shiny.pkx': model(2) }, 197: { 'model.pkx': model(3) },
      26: { 'model.pkx': Buffer.alloc(0x10) }, 387: { 'model.pkx': model(5) } };
    for (const [number, files] of Object.entries(folders)) {
      fs.mkdirSync(path.join(root, number), { recursive: true });
      for (const [name, data] of Object.entries(files)) fs.writeFileSync(path.join(root, number, name), data);
    }
    const looks = packs.ownModels(tables(), root);
    assert.deepEqual(looks.map(each => [each.id, each.national, each.model[0], each.modelShiny?.[0] ?? null]), [[25, 25, 1, 2], [197, 197, 3, null]]);
    assert.equal(packs.OWN_NATIONALS.length, 386);
    assert.deepEqual([packs.OWN_NATIONALS[0], packs.OWN_NATIONALS.at(-1)], [1, 386]);
    const file = packs.compile({ looks });
    const chunks = {};
    for (let at = 16; at < file.length;) {
      const tag = file.toString('latin1', at, at + 4), size = file.readUInt32BE(at + 4);
      chunks[tag] = file.subarray(at + 8, at + 8 + size);
      at += 8 + Math.ceil(size / 4) * 4;
    }
    assert.deepEqual(Object.keys(chunks), ['LOOK'], 'only the looks: a file the game reads for them alone');
    const look = chunks.LOOK;
    assert.deepEqual([look.readUInt32BE(0), look.readUInt16BE(4), look.readUInt16BE(6)], [2, 25, 0], 'two Pokémon: Pikachu first');
    assert.deepEqual([look.readUInt32BE(8), look[12], look.readUInt32BE(12 + 0x100), look[16 + 0x100]], [0x100, 1, 0x100, 2], 'its model, then its shiny one');
    const umbreon = 16 + 0x200;
    assert.deepEqual([look.readUInt16BE(umbreon), look.readUInt32BE(umbreon + 4), look[umbreon + 8], look.readUInt32BE(umbreon + 8 + 0x100)], [197, 0x100, 3, 0], 'no shiny model: an empty one');
    assert.equal(look.length, umbreon + 12 + 0x100);
    assert.equal(packs.compile({ looks: [] }).includes('LOOK'), false, 'no chunk without a look');
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('a file over the game\'s limit leaves out Replace all models\' models first, and says when the rest is still too big', () => {
  const looks = [{ id: 25, national: 25, model: Buffer.alloc(0x400, 1), modelShiny: Buffer.alloc(0x400, 2) }];
  const relearner = true, full = packs.compile({ relearner, looks }), alone = packs.compile({ relearner });
  const fits = packs.compileWithin({ relearner, looks }, full.length);
  assert.ok(fits.bytes.equals(full), 'under the limit, all of it');
  assert.deepEqual([fits.looks, fits.withLooks], [looks, 0]);
  const cut = packs.compileWithin({ relearner, looks }, full.length - 1);
  assert.ok(cut.bytes.equals(alone), 'over it, without the looks');
  assert.deepEqual([cut.looks, cut.withLooks], [[], full.length], 'and how big it would have been with them');
  const still = packs.compileWithin({ relearner }, alone.length - 1);
  assert.ok(still.bytes.length > alone.length - 1 && still.withLooks === 0, 'nothing to leave out: still too big, for the caller to stop');
});

test('a pack\'s cry.wav and a Battle Revolution one are read beside their Pokémon; a bad one is said, or left out', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'packs-cry-'));
  try {
    const good = wavFile(32000, 1, 16, [[5], [6]]);
    writePack(root, 'moon', [
      ['moonfang', { base: 'Umbreon', name: 'Moonfang' }, { 'cry.wav': good }],
      ['eclipse', { base: 'Umbreon', name: 'Eclipse' }, { 'cry.wav': Buffer.from('RIFF....WAVEjunk') }]
    ]);
    const loaded = packs.loadPacks(root, tables(), { ids: {} });
    assert.deepEqual(loaded.pokemon.map(each => [each.name, each.cry && [...each.cry.samples]]), [['MOONFANG', [5, 6]]]);
    assert.deepEqual(loaded.pokemon[0].cry.wav, good, 'the file as it is, for the Pokédex');
    const preview = packs.loadPacks(root, tables(), { ids: {} }, { preview: true });
    assert.deepEqual(preview.problems, loaded.problems);
    assert.deepEqual(fs.readFileSync(preview.pokemon[0].cry.file), good);
    assert.deepEqual(loaded.problems.map(problem => `${problem.entry}: ${problem.message}`), ['eclipse: cry.wav isn\'t a WAV file']);

    // Battle Revolution's folders, by National Pokédex number: a cry without a model is still its own
    const models = path.join(root, 'models');
    for (const [number, files] of [[387, { 'cry.wav': good }], [388, { 'cry.wav': Buffer.from('broken') }]]) {
      fs.mkdirSync(path.join(models, String(number)), { recursive: true });
      for (const [name, data] of Object.entries(files)) fs.writeFileSync(path.join(models, String(number), name), data);
    }
    const spec = name => ({ base: 'Umbreon', name });
    const built = { species: [{ id: 413, number: 387, generation: 4, spec: spec('Turtwig') }, { id: 414, number: 388, generation: 4, spec: spec('Grotle') }], moves: [] };
    const { pokemon } = packs.generationPokemon(tables(), built, { modelsDirectory: models });
    // without a model each is Substitute's doll: its own cry where it has one, else silence
    assert.deepEqual(pokemon.map(each => [each.national, each.cry?.samples.length, Boolean(each.assets.model), Boolean(each.doll)]), [[387, 2, false, true], [388, 400, false, true]]);
    assert.ok(pokemon[1].cry.samples.every(sample => sample === 0));
    assert.equal(pokemon[0].row.readUInt32BE(0x2c), packs.DOLL_MODEL);
    // A worker's preview keeps the distinction between an absent model and an absent cry.
    const v8 = require('node:v8');
    fs.unlinkSync(path.join(models, '388', 'cry.wav'));
    const listed = packs.generationPokemon(tables(), built, { modelsDirectory: models, listing: true, bodyOnly: true });
    const roundTrip = v8.deserialize(v8.serialize(listed)).pokemon;
    assert.deepEqual(fs.readFileSync(roundTrip[0].cry.file), good);
    assert.deepEqual(packs.pokedexEntries(roundTrip, tables()), packs.pokedexEntries(pokemon, tables()));
    const [own, silent] = packs.pokedexEntries(pokemon, tables());
    assert.match(own.status.note, /it's a Substitute doll: choose where its models come from under Settings → Later generations → Pokémon models\./);
    assert.match(silent.status.note, /it's a Substitute doll, with no cry: choose/);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('a 3DS Pokémon\'s forms are Pokédex looks, each then its shiny one, and only folders it has', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'forms-'));
  try {
    const put = (name, files) => {
      fs.mkdirSync(path.join(root, 'forms', name), { recursive: true });
      for (const file of files) fs.writeFileSync(path.join(root, 'forms', name, file), 'x');
    };
    put('mega-charizard-x', ['model.pkx', 'model-shiny.pkx']);
    put('female', ['model.pkx']);
    put('not-made', []);
    fs.writeFileSync(path.join(root, 'forms', 'forms.json'), JSON.stringify([
      { folder: 'mega-charizard-x', name: 'Mega Charizard X', form: 1, female: false, kind: 'mega', types: ['Fire', 'Dragon'],
        stats: [78, 130, 111, 130, 85, 100], abilities: ['Tough Claws'], height: 1.7, weight: 110.5 },
      { folder: 'female', name: 'Female', form: 0, female: true, kind: 'female' },
      { folder: 'not-made', name: 'Not made', form: 2, female: false },
      { folder: '../escape', name: 'Escape', form: 3, female: false }]));
    const mega = { title: 'Mega Evolution', note: 'Mega Evolution isn\'t in the game, so no Pokémon becomes this: its model from your 3DS ROM, to look at.',
      info: { types: ['Fire', 'Dragon'], stats: [78, 130, 111, 130, 85, 100], abilities: ['Tough Claws'], height: '5\'07"', weight: '243.6 lbs' } };
    const female = { title: 'Female look', note: 'How a female one looks. The game shows a female one with this model.', info: {} };
    assert.deepEqual(packs.formLooks(root), [
      { id: 'form:mega-charizard-x', label: 'Mega Charizard X', ...mega }, { id: 'form:mega-charizard-x:shiny', label: 'Shiny Mega Charizard X', ...mega },
      { id: 'form:female', label: 'Female', ...female }]);
    assert.equal(packs.formModelFile(root, 'form:mega-charizard-x:shiny'), path.join(root, 'forms', 'mega-charizard-x', 'model-shiny.pkx'));
    assert.equal(packs.formModelFile(root, 'form:female'), path.join(root, 'forms', 'female', 'model.pkx'));
    for (const bad of ['form:../escape', 'form:female:other', 'model', 'form:a:shiny:more', 'form:'])
      assert.throws(() => packs.formModelFile(root, bad), /no such form/);
    assert.deepEqual(packs.formLooks(path.join(root, 'nowhere')), [], 'none before they are made');
    assert.deepEqual(packs.formLooks(root, { female: false }).map(look => look.id), ['form:mega-charizard-x', 'form:mega-charizard-x:shiny'],
      'a Pokémon to Arceus: not its 3DS female model');
  } finally {
    fs.rmSync(root, { recursive: true, force: true });
  }
});

// The FORM chunk's entries: [species, form, model's first byte, shiny model's size]
function formEntries(bin) {
  for (let at = 16; at < bin.length;) {
    const tag = bin.toString('ascii', at, at + 4), len = bin.readUInt32BE(at + 4), body = bin.subarray(at + 8, at + 8 + len);
    at += 8 + ((len + 3) & ~3);
    if (tag !== 'FORM') continue;
    const out = [];
    for (let i = 0, p = 4; i < body.readUInt32BE(0); i++) {
      const entry = [body.readUInt16BE(p), body.readUInt16BE(p + 2)];
      p += 4;
      const size = body.readUInt32BE(p);
      entry.push(body[p + 4]);
      p += 4 + ((size + 3) & ~3);
      const shiny = body.readUInt32BE(p);
      entry.push(shiny);
      p += 4 + ((shiny + 3) & ~3);
      out.push(entry);
    }
    return out;
  }
  return [];
}

test('a female Pokémon to Arceus has Battle Revolution\'s female model, never a 3DS one beside her species\' others', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'female-'));
  try {
    const put = (dir, files) => {
      fs.mkdirSync(dir, { recursive: true });
      for (const [name, byte] of Object.entries(files)) fs.writeFileSync(path.join(dir, name), Buffer.alloc(0x140, byte));
    };
    // the 3DS conversion: female models of Pikachu (the game's own), Shinx (Battle Revolution's) and Unfezant (its own)
    const usum = path.join(root, 'usum');
    for (const national of [25, 403, 521]) {
      put(path.join(usum, String(national), 'forms', 'female'), { 'model.pkx': 0x3d, 'model-shiny.pkx': 0x3e });
      fs.writeFileSync(path.join(usum, String(national), 'forms', 'forms.json'), JSON.stringify([{ folder: 'female', name: 'Female', form: 0, female: true, kind: 'female' }]));
    }
    put(path.join(usum, '25', 'forms', 'cap'), { 'model.pkx': 0x3c });
    const listed = JSON.parse(fs.readFileSync(path.join(usum, '25', 'forms', 'forms.json'), 'utf8'));
    fs.writeFileSync(path.join(usum, '25', 'forms', 'forms.json'), JSON.stringify([...listed, { folder: 'cap', name: 'Original Cap', form: 1, female: false, kind: 'form' }]));
    const forms = packs.formModels(tables(), usum, [{ id: 429, national: 403, name: 'Shinx' }, { id: 547, national: 521, name: 'Unfezant' }]);
    assert.deepEqual(forms.map(form => [form.national, form.form, form.kind]), [[25, 1, 'form'], [521, packs.FORM_FEMALE, 'female']],
      'Pikachu keeps its other forms, Unfezant (a 3DS Pokémon) its female model; Pikachu and Shinx have no 3DS female model');

    // Battle Revolution's: Shinx with a female model, Luxio without (made by an older converter)
    const pbr = path.join(root, 'pbr');
    put(path.join(pbr, '403'), { 'model.pkx': 0xb0, 'model-shiny.pkx': 0xb1, 'model-female.pkx': 0xf0, 'model-female-shiny.pkx': 0xf1 });
    put(path.join(pbr, '404'), { 'model.pkx': 0xb0, 'model-shiny.pkx': 0xb1 });
    const spec = name => ({ base: 'Umbreon', name });
    const built = { species: [{ id: 429, number: 403, generation: 4, spec: spec('Shinx') }, { id: 430, number: 404, generation: 4, spec: spec('Luxio') }], moves: [] };
    const { pokemon } = packs.generationPokemon(tables(), built, { modelsDirectory: pbr });
    assert.deepEqual(pokemon.map(each => (each.forms || []).map(form => [form.form, form.model[0], form.modelShiny[0]])), [[[packs.FORM_FEMALE, 0xf0, 0xf1]], []]);

    // Replace all models: Pikachu's Battle Revolution female model, with its models
    put(path.join(pbr, '25'), { 'model.pkx': 0xa0, 'model-female.pkx': 0xa2 });
    put(path.join(pbr, '26'), { 'model.pkx': 0xa0 });
    const looks = packs.ownModels(tables(), pbr, [25, 26]);
    assert.deepEqual(looks.map(each => [each.national, each.female && each.female.model[0], each.female && each.female.modelShiny]), [[25, 0xa2, null], [26, null, null]]);

    const contents = { pokemon, looks, forms };
    assert.deepEqual(formEntries(packs.compile(contents)), [[429, packs.FORM_FEMALE, 0xf0, 0x140], [25, packs.FORM_FEMALE, 0xa2, 0], [25, 1, 0x3c, 0], [547, packs.FORM_FEMALE, 0x3d, 0x140]],
      'the game gets Shinx\'s and Pikachu\'s from Battle Revolution, Unfezant\'s from the 3DS');
    // over the game's limit: Pikachu's goes with Replace all models, then the female models and cosmetic forms
    const full = packs.compile(contents).length, withoutLooks = packs.compile({ ...contents, looks: [] });
    assert.deepEqual(formEntries(packs.compileWithin(contents, full - 1).bytes), [[429, packs.FORM_FEMALE, 0xf0, 0x140], [25, 1, 0x3c, 0], [547, packs.FORM_FEMALE, 0x3d, 0x140]]);
    assert.deepEqual(formEntries(packs.compileWithin(contents, withoutLooks.length - 1).bytes), []);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('forms\' PC box pictures go into FBOX: Colosseum\'s body sprites and XD\'s icon, for the forms that have a body.png', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'fbox-'));
  try {
    const t = tables();
    const pixels = (rgba, n = 4) => Buffer.concat(Array.from({ length: n }, () => Buffer.from(rgba)));
    const put = (national, folder, entry, files) => {
      const dir = path.join(root, String(national), 'forms', folder);
      fs.mkdirSync(dir, { recursive: true });
      fs.writeFileSync(path.join(dir, 'model.pkx'), Buffer.alloc(0x140, 0xaa));
      for (const [name, data] of Object.entries(files)) fs.writeFileSync(path.join(dir, name), data);
      const list = path.join(root, String(national), 'forms', 'forms.json');
      const listed = fs.existsSync(list) ? JSON.parse(fs.readFileSync(list, 'utf8')) : [];
      fs.writeFileSync(list, JSON.stringify([...listed, { folder, ...entry }]));
    };
    // Umbreon: a Mega look with a normal and shiny body sprite, and a form without one (an older conversion's)
    put(197, 'mega', { name: 'Mega Umbreon', form: 1, female: false, kind: 'mega' },
      { 'body.png': pokedex.png(2, 2, pixels([0x20, 0x80, 0xf0, 0xff])), 'body-shiny.png': pokedex.png(2, 2, pixels([0xf0, 0x40, 0x20, 0xff])) });
    put(197, 'other', { name: 'Other', form: 2, female: false, kind: 'form' }, {});
    const forms = packs.formModels(t, root, []);
    assert.deepEqual(forms.map(form => [form.form, !!form.body, !!form.bodyShiny, form.icon && [form.icon.width, form.icon.height]]),
      [[1, true, true, [64, 64]], [2, false, false, null]]);
    assert.equal(forms[0].body.length, 0x80 + 64 * 64 * 4, 'a body sprite as a pack Pokémon\'s: the disc\'s header, 64x64 RGBA8');

    const bin = packs.compile({ forms });
    const chunks = new Map();
    for (let at = 16; at < bin.length;) {
      const tag = bin.toString('ascii', at, at + 4), len = bin.readUInt32BE(at + 4);
      chunks.set(tag, bin.subarray(at + 8, at + 8 + len));
      at += 8 + ((len + 3) & ~3);
    }
    const fbox = chunks.get('FBOX');
    assert.ok(fbox, 'FBOX chunk emitted');
    assert.equal(fbox.readUInt32BE(0), 1, 'only the form with box pictures');
    let at = 4;
    assert.deepEqual([fbox.readUInt16BE(at), fbox.readUInt16BE(at + 2)], [197, 1]);
    at += 4;
    const blobs = [];
    for (let s = 0; s < 2; s++) { const n = fbox.readUInt32BE(at); blobs.push(fbox.subarray(at + 4, at + 4 + n)); at += 4 + ((n + 3) & ~3); }
    assert.ok(blobs[0].equals(forms[0].body) && blobs[1].equals(forms[0].bodyShiny), 'the body sprites');
    assert.deepEqual([fbox[at], fbox[at + 1]], [64, 64], 'the icon\'s size');
    at += 4;
    for (let s = 0; s < 2; s++) {
      const colours = fbox.readUInt16BE(at);
      assert.deepEqual([...forms[0].icon.images[s].palette], Array.from({ length: colours }, (_, i) => fbox.readUInt16BE(at + 4 + i * 2)), 'its palette, as ICON\'s');
      at += (4 + colours * 2 + 3) & ~3;
      at += (64 * 64 + 3) & ~3;
    }
    assert.equal(at, fbox.length, 'nothing after it');
    // with no form's body.png, no chunk
    assert.ok(!packs.compile({ forms: forms.slice(1) }).includes(Buffer.from('FBOX')));
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('form display names and faces go into FFAC alongside FORM, keeping FORM unchanged', () => {
  assert.equal(packs.formDisplayName('CHARIZARD', { kind: 'mega', name: 'Mega Charizard X' }), 'MEGA CHARIZARD X');
  assert.equal(packs.formDisplayName('GROUDON', { kind: 'mega', name: 'Primal Reversion' }), 'PRIMAL GROUDON');
  assert.equal(packs.formDisplayName('VULPIX', { kind: 'other', name: 'Alola Form' }), 'ALOLA VULPIX');
  assert.equal(packs.formDisplayName('CHERRIM', { kind: 'battle', name: 'Sunshine Form' }), 'SUNSHINE CHERRIM');
  assert.equal(packs.formDisplayName('AEGISLASH', { kind: 'battle', name: 'Blade Forme' }), 'BLADE AEGISLASH');
  assert.equal(packs.formDisplayName('GIRATINA', { kind: 'held', name: 'Origin Forme' }), 'GIRATINA-ORIGIN');
  assert.equal(packs.formDisplayName('ARCEUS', { kind: 'held', name: 'Fire' }), 'ARCEUS-FIRE');
  assert.equal(packs.formDisplayName('PIKACHU', { kind: 'female', female: true, name: 'Female' }), '');
  assert.equal(packs.formDisplayName('VIVILLON', { kind: 'other', name: 'Polar Pattern' }), '');

  assert.equal(packs.formRowDisplayName('Rotom-Heat'), 'HEAT ROTOM');
  assert.equal(packs.formRowDisplayName('Kyurem-Black'), 'BLACK KYUREM');
  assert.equal(packs.formRowDisplayName('Hoopa-Unbound'), 'HOOPA UNBOUND');
  assert.equal(packs.formRowDisplayName('Giratina-Origin'), 'GIRATINA-ORIGIN');
  assert.equal(packs.formRowDisplayName('Meowstic-F'), '');
  assert.equal(packs.formRowDisplayName('Pumpkaboo-Large'), '');

  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'ffac-'));
  try {
    const t = tables();
    const charizard = t.species.find(each => each.national === 197) || t.species[0];
    const dir = path.join(root, String(charizard.national), 'forms', 'mega-x');
    fs.mkdirSync(dir, { recursive: true });
    fs.writeFileSync(path.join(dir, 'model.pkx'), Buffer.alloc(0x140, 0xaa));
    fs.writeFileSync(path.join(dir, 'face.png'), pokedex.png(2, 2, Buffer.from([0x20, 0x80, 0xf0, 0xff, 0x20, 0x80, 0xf0, 0xff, 0x20, 0x80, 0xf0, 0xff, 0x20, 0x80, 0xf0, 0xff])));
    fs.writeFileSync(path.join(dir, 'face-shiny.png'), pokedex.png(2, 2, Buffer.from([0xf0, 0x40, 0x20, 0xff, 0xf0, 0x40, 0x20, 0xff, 0xf0, 0x40, 0x20, 0xff, 0xf0, 0x40, 0x20, 0xff])));
    fs.writeFileSync(path.join(root, String(charizard.national), 'forms', 'forms.json'), JSON.stringify([
      { folder: 'mega-x', name: `Mega ${charizard.name} X`, form: 1, female: false, kind: 'mega' },
    ]));
    const forms = packs.formModels(t, root, []);
    assert.equal(forms.length, 1);
    assert.equal(forms[0].displayName, `MEGA ${charizard.name.toUpperCase()} X`);
    assert.ok(Buffer.isBuffer(forms[0].face) && forms[0].face.length > 0x40, 'form face encoded as GX RGBA8 sprite');

    const bin = packs.compile({
      forms,
      pokemon: [{ id: 800, displayName: 'HEAT ROTOM', name: 'ROTOM', row: Buffer.alloc(0x11c), assets: {}, base: {} }],
    });
    const chunks = new Map();
    for (let at = 16; at < bin.length;) {
      const tag = bin.toString('ascii', at, at + 4), len = bin.readUInt32BE(at + 4);
      chunks.set(tag, bin.subarray(at + 8, at + 8 + len));
      at += 8 + ((len + 3) & ~3);
    }
    assert.ok(chunks.has('FORM'), 'FORM chunk emitted');
    assert.ok(chunks.has('FFAC'), 'FFAC chunk emitted');
    const ffac = chunks.get('FFAC');
    assert.equal(ffac.readUInt32BE(0), 2, 'one form face+name entry plus one separate-species form row name');
    let at = 4;
    const entries = [];
    for (let i = 0; i < 2; i++) {
      const species = ffac.readUInt16BE(at), form = ffac.readUInt16BE(at + 2), nameLen = ffac.readUInt16BE(at + 4);
      at += 8;
      let name = '';
      for (let j = 0; j < nameLen; j++) name += String.fromCharCode(ffac.readUInt16BE(at + j * 2));
      at += ((nameLen * 2) + 3) & ~3;
      const faceLen = ffac.readUInt32BE(at);
      at += 4;
      const face = ffac.subarray(at, at + faceLen);
      at += (faceLen + 3) & ~3;
      entries.push({ species, form, name, faceLen: face.length });
    }
    assert.deepEqual(entries, [
      { species: charizard.id, form: 1, name: `MEGA ${charizard.name.toUpperCase()} X`, faceLen: forms[0].face.length },
      { species: 800, form: 0, name: 'HEAT ROTOM', faceLen: 0 },
    ]);
  } finally {
    fs.rmSync(root, { recursive: true, force: true });
  }
});

// The game's faces look to the picture's right (it mirrors them in the box on the left of the screen); the 3DS
// converter draws its faces turned to the left, so they're mirrored on the way into the game.
test('a 3DS conversion\'s face is mirrored to look right, as the game\'s own faces do', () => {
  const image = { width: 2, height: 1, rgba: Buffer.from([1, 2, 3, 4, 5, 6, 7, 8]) };
  assert.deepEqual([...packs.mirrored(image).rgba], [5, 6, 7, 8, 1, 2, 3, 4]);
  assert.deepEqual([...image.rgba], [1, 2, 3, 4, 5, 6, 7, 8], 'the image read stays as it was');
});

test('EGGS carries National numbers and full move IDs in both games', () => {
  const file = packs.compile({ eggMoves: new Map([[133, [174, 503]], [470, [174]]]) });
  assert.equal(file.toString('ascii', 16, 20), 'EGGS');
  assert.equal(file.readUInt32BE(20), 14);
  assert.deepEqual(Array.from({ length: 7 }, (_, i) => file.readUInt16BE(24 + i * 2)), [133, 2, 174, 503, 470, 1, 174]);
});
