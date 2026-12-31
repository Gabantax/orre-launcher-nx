'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const se = require('../src/story-edits');

// A small stand-in for a disc's data: what normalizeVersion, compileEdits and the sharing functions need
function member(extra = {}) {
  return { species: 1, level: 10, item: 0, moves: [33, 0, 0, 0], ability: 0, nature: null, gender: null, ivs: null, evs: [0, 0, 0, 0, 0, 0], ...extra };
}
function coloData() {
  const rows = new Map();
  const base = () => Buffer.alloc(0x50);
  for (const row of [100, 101, 102, 103, 104, 105, 300]) rows.set(row, base());
  const shadowRow = rows.get(300);
  shadowRow[3] = 5;
  shadowRow.writeUInt16BE(153, 0x0a);
  const team = [{ row: 100, shadow: 0, ...member() }, { row: 101, shadow: 0, ...member({ species: 4 }) }, { row: 300, shadow: 5, ...member({ species: 153, level: 30 }) }, null, null, null];
  for (const [k, m] of team.entries()) if (m && !m.shadow) rows.get(100 + k).writeUInt16BE(m.species, 0x0a);
  return {
    game: 'colosseum', abilityRandom: true, ivRandom: true, evMax: 255,
    species: [{ id: 1, name: 'Bulbasaur', nameId: 0x400 }, { id: 4, name: 'Charmander', nameId: 0x403 }, { id: 25, name: 'Pikachu', nameId: 0x418 }, { id: 153, name: 'Bayleef', nameId: 0x498 }],
    moves: [{ id: 33, name: 'Tackle' }, { id: 85, name: 'Thunderbolt' }],
    items: [{ id: 1, name: 'Master Ball', price: 0 }, { id: 13, name: 'Potion', price: 300 }, { id: 200, name: 'Leftovers', price: 200 }],
    trainers: [{ key: 't20', index: 20, first: 100, className: 'Rider', name: 'Willie', team }],
    shadows: { 5: { id: 5, rows: [300], member: team[2] } },
    shops: [{ id: 0, kind: 0, items: [13], locked: false }, { id: 1, kind: 0, items: [13], locked: true }],
    raw: rows
  };
}

test('a version keeps only what the disc has: unknown species, moves, items and trainers are dropped', () => {
  const data = coloData();
  const version = se.normalizeVersion({ name: '  Hard mode  ', trainers: {
    t20: [member({ species: 25, level: 250, moves: [85, 999, 0, 0], item: 77 }), null, { shadow: 5 }, member({ species: 9999 }), null, null],
    t99: [member(), null, null, null, null, null]
  }, shops: { 0: [1, 13, 13, 4242], 1: [1] } }, data);
  assert.equal(version.name, 'Hard mode');
  assert.deepEqual(Object.keys(version.trainers), ['t20']);
  const [first, second, shadow, fourth] = version.trainers.t20;
  assert.equal(first.species, 25);
  assert.equal(first.level, 5, 'a level past 100 falls back');
  assert.deepEqual(first.moves, [85, 0, 0, 0]);
  assert.equal(first.item, 0);
  assert.equal(second, null);
  assert.deepEqual(shadow, { shadow: 5 }, 'a Shadow Pokémon\'s place stays its own');
  assert.equal(fourth, null);
  assert.deepEqual(version.shops, { 0: [1, 13] }, 'no repeats or unknown items, and a locked shop is left out');
});

test('Colosseum: changed, added and removed Pokémon become whole rows, and a Shadow Pokémon every row it has', () => {
  const data = coloData();
  const team = data.trainers[0].team;
  const version = se.normalizeVersion({ name: 'Test', trainers: { t20: [
    { ...team[0], species: 25, level: 22, moves: [85, 0, 0, 0], item: 200, nature: 3, ivs: [31, 31, 31, 31, 31, 31] },
    null, { shadow: 5 }, member({ species: 4, level: 15 }), null, null] },
  shadows: { 5: { ...team[2], species: 25, level: 35 } }, shops: { 0: [1, 200] } }, data);
  const { text } = se.compileEdits(data, version);
  const lines = text.trim().split('\n');
  assert.equal(lines[0], 'storyedits 1');
  assert.ok(lines.includes('shadow 5 153 25'));
  assert.ok(lines.includes('shop 0 1 200'));
  const rows = Object.fromEntries(lines.filter(line => line.startsWith('row 0 ')).map(line => line.split(' ')).map(([, , row, bytes]) => [row, Buffer.from(bytes, 'hex')]));
  assert.deepEqual(Object.keys(rows).sort(), ['100', '101', '103', '300']);
  assert.equal(rows[100].readUInt16BE(0x0a), 25);
  assert.equal(rows[100][4], 22);
  assert.equal(rows[100][2], 3, 'nature');
  assert.equal(rows[100][0x1c], 31, 'IVs');
  assert.equal(rows[100].readUInt16BE(0x12), 200);
  assert.equal(rows[100].readUInt16BE(0x36), 85);
  assert.equal(rows[100].readUInt32BE(0x14), 0x418, 'the species\' name');
  assert.equal(rows[101].readUInt16BE(0x0a), 0, 'removed: no species');
  assert.equal(rows[103].readUInt16BE(0x0a), 4, 'added in the empty place');
  assert.equal(rows[103][0x0d], 4, 'in a Poké Ball');
  assert.equal(rows[103][0x1c], 0xff, 'random IVs');
  assert.equal(rows[300][3], 5, 'still Shadow Pokémon 5');
  assert.equal(rows[300][4], 35);
});

test('nothing changed, nothing for the game but its header', () => {
  const data = coloData();
  const version = se.normalizeVersion({ name: 'Same', trainers: { t20: data.trainers[0].team.map(m => m?.shadow ? { shadow: m.shadow } : m) }, shops: { 0: [13] } }, data);
  assert.equal(se.compileEdits(data, version).changes, 0);
  assert.deepEqual(se.summarize(data, version), { trainers: 0, shadows: 0, shops: 0, prices: 0 });
});

test('XD: an added Pokémon goes in a row past the deck\'s, and a Shadow Pokémon\'s level and Shadow moves in its DDPK row', () => {
  const raw = new Map([['1:7', Buffer.alloc(0x20)], ['1:9', Buffer.alloc(0x20)]]);
  const team = [{ row: 7, ...member({ nature: 0, gender: 0, ivs: [0, 0, 0, 0, 0, 0] }) }, { row: 9, shadow: 3, ...member({ species: 4, level: 20, shadowMoves: [356, 0, 0, 0], nature: 0, gender: 0, ivs: [0, 0, 0, 0, 0, 0] }) }, null, null, null, null];
  const data = { ...coloData(), game: 'xd', abilityRandom: false, ivRandom: false, raw,
    moves: [{ id: 33, name: 'Tackle' }, { id: 85, name: 'Thunderbolt' }, { id: 356, name: 'Shadow Blitz', shadow: true }, { id: 364, name: 'Shadow Bolt', shadow: true }],
    trainers: [{ key: '1:12', deck: 1, index: 12, className: 'Hunter', name: 'Cyle', team }],
    shadows: { 3: { id: 3, rows: [9], member: team[1] } }, decks: { 1: { kind: 1, count: 823, used: [0, 7, 9] } } };
  const version = se.normalizeVersion({ name: 'XD', trainers: { '1:12': [{ ...team[0], species: 25 }, { shadow: 3 }, member({ species: 1, nature: 5, gender: 1, ivs: [31, 0, 0, 0, 0, 31] }), null, null, null] },
    shadows: { 3: { ...team[1], level: 25, shadowMoves: [356, 364, 0, 0] } } }, data);
  const lines = se.compileEdits(data, version).text.trim().split('\n');
  assert.ok(lines.includes('team 1 12 2 823'), lines.join('\n'));
  assert.ok(lines.includes('dark 3 25 356 364 0 0'));
  const added = Buffer.from(lines.find(line => line.startsWith('row 1 823 ')).split(' ')[3], 'hex');
  assert.equal(added.readUInt16BE(0), 1);
  assert.equal(added[0x1e], 5 << 3 | 1 << 1, 'nature, gender and ability bits');
  assert.equal(added[0x08], 31);
  const random = se.xdRow(null, { ...member({ species: 1 }), nature: null });
  assert.equal(random[0x1f] & 0x80, 0x80, 'a random nature rolls the rest');
});

test('XD: older saved and shared teams use the playable Generation 4 rows for Bonsly and Munchlax', () => {
  const team = [{ row: 205, ...member() }, { row: 9, shadow: 3, ...member({ species: 4 }) }, null, null, null, null];
  const data = { ...coloData(), game: 'xd', raw: new Map([['1:205', Buffer.alloc(0x20)], ['1:9', Buffer.alloc(0x20)]]),
    trainers: [{ key: '1:12', deck: 1, index: 12, team }], shadows: { 3: { id: 3, rows: [9], member: team[1] } },
    decks: { 1: { count: 823 } }, later: { species: [466, 474].map(id => ({ id, generation: 4, available: true })), moves: [], items: [] } };
  const old = { trainers: { '1:12': [member({ species: 413 }), { shadow: 3 }, null, null, null, null] },
    shadows: { 3: member({ species: 414 }) } };
  const saved = se.normalizeVersion(old, data);
  const imported = se.importVersion(se.exportVersion(old, 'xd'), data);
  for (const version of [saved, imported]) {
    assert.equal(version.trainers['1:12'][0]?.species, 466);
    assert.equal(version.shadows[3]?.species, 474);
    const { text } = se.compileEdits(data, version);
    assert.match(text, /^row 1 205 01d2/im);
    assert.match(text, /^row 1 9 01da/im);
  }
  const off = { ...data, later: { ...data.later, species: [{ id: 466 }, { id: 474 }] } };
  const skipped = se.compileEdits(off, se.normalizeVersion(old, off));
  assert.equal(skipped.skipped.pokemon, 2);
  assert.doesNotMatch(skipped.text, /^(team|row|shadow|dark) /m);
});

// Your run: the game's files of the trainers' Pokémon as it battles them (host/randomizer.c write_story_teams)
const hexRow = (size, fill) => { const row = Buffer.alloc(size); fill(row); return row.toString('hex'); };
test('Your run, Colosseum: the game\'s rows over the disc\'s, Pokémon Difficulty adds and extra Shadow Pokémon included', () => {
  const data = coloData();
  data.raw.get(100)[4] = 10;   // (the stand-in's row has its level)
  const text = ['storyteams 1 colosseum', 'run A41D5768 734 127', 'key abc', 'species 413',
    `row 101 ${hexRow(0x50, row => { row.writeUInt16BE(25, 0x0a); row[4] = 12; })}`,
    `row 102 ${hexRow(0x50, row => { row.writeUInt16BE(1, 0x0a); row[4] = 11; row[3] = 60; })}`,
    `row 300 ${hexRow(0x50, row => { row.writeUInt16BE(200, 0x0a); row[4] = 33; row[3] = 5; })}`, ''].join('\n');
  const parsed = se.parseRunTeams(text);
  assert.deepEqual(parsed.run, { seed: 'A41D5768', options: 734, generations: 127 });
  assert.equal(parsed.key, 'abc');
  const run = se.runTeams(data, [parsed]);
  assert.deepEqual(run.decks, [0]);
  const team = run.trainers.t20.map(member => member && [member.species, member.level, member.shadow]);
  assert.deepEqual(team.slice(0, 3), [[1, 10, 0], [25, 12, 0], [1, 11, 60]], 'unchanged, the run\'s, and one Difficulty added as an extra Shadow Pokémon');
  assert.equal(run.shadows[5].species, 200, 'the story\'s Shadow Pokémon as the run made it');
  assert.equal(run.shadows[60].species, 1, 'an extra Shadow Pokémon the disc hasn\'t');
});

test('Your run: a file that isn\'t the game\'s, or has no run line, is none', () => {
  assert.equal(se.parseRunTeams(''), null);
  assert.equal(se.parseRunTeams('storyteams 2 colosseum\nrun 0 0 0\n'), null);
  assert.equal(se.parseRunTeams('storyteams 1 colosseum\nkey x\n'), null);
  assert.equal(se.parseRunTeams('storyteams 1 xd deck 2\nrun 00000000 0 0\nkey -\n').deck, 2);
});

test('Your run, XD: each deck\'s trainers\' slots, the run\'s rows and rows past the deck\'s, and the Shadow Pokémon\'s DDPK rows', () => {
  const raw = new Map([['1:7', Buffer.alloc(0x20)], ['1:9', Buffer.alloc(0x20)]]);
  raw.get('1:7').writeUInt16BE(1, 0); raw.get('1:7')[2] = 10;
  raw.get('1:9').writeUInt16BE(4, 0); raw.get('1:9')[2] = 20;
  const data = { ...coloData(), game: 'xd', raw, shadows: { 3: { id: 3, rows: [9], member: {} } },
    trainers: [{ key: '1:12', deck: 1, index: 12, team: [] }, { key: '2:4', deck: 2, index: 4, team: [] }] };
  const text = ['storyteams 1 xd deck 1', 'run A41D5768 734 127', 'key abc', 'species 415', 'count 823',
    'dtnr 12 2 7 3 900 0 0 0',
    `row 9 ${hexRow(0x20, row => { row.writeUInt16BE(150, 0); row[2] = 40; })}`,
    `row 900 ${hexRow(0x20, row => { row.writeUInt16BE(25, 0); row[2] = 15; })}`,
    `ddpk 3 ${hexRow(0x18, row => { row[2] = 45; row.writeUInt16BE(9, 6); row.writeUInt16BE(356, 0x0c); })}`, ''].join('\n');
  const run = se.runTeams(data, [se.parseRunTeams(text)]);
  assert.deepEqual(run.decks, [1], 'Mt. Battle\'s deck has no file: its trainers keep the disc\'s');
  assert.equal(run.trainers['2:4'], undefined);
  const team = run.trainers['1:12'].map(member => member && [member.species, member.level, member.shadow || 0]);
  assert.deepEqual(team.slice(0, 4), [[1, 10, 0], [150, 45, 3], [25, 15, 0], null]);
  assert.deepEqual(run.shadows[3].shadowMoves, [356, 0, 0, 0]);
});

// The later generations' and packs' Pokémon and moves an edit can have (main.js storyLater), on and off
function withLater(data, { available = true, shadows = { ok: true, pool: 48 } } = {}) {
  return { ...data, later: { species: [{ id: 413, name: 'Turtwig', generation: 4, available }, { id: 1000, name: 'Frostfang', pack: 'frostfang', available }],
    moves: [{ id: 358, name: 'Roost', available }], items: [{ id: 0x224, name: 'Life Orb', available }], shadows } };
}

test('a later generation\'s or a pack\'s Pokémon: kept by an edit, played when it\'s on, left out (the disc\'s stays) when it\'s off', () => {
  const on = withLater(coloData());
  const version = se.normalizeVersion({ name: 'Later', trainers: { t20: [member({ species: 413, moves: [358, 33, 0, 0], item: 0x224 }), member({ species: 1, pack: 'frostfang' }), { shadow: 5 }, null, null, null] } }, on);
  const [turtwig, pack] = version.trainers.t20;
  assert.deepEqual([turtwig.species, turtwig.moves[0], turtwig.item], [413, 358, 0x224]);
  assert.deepEqual([pack.species, pack.pack], [1000, 'frostfang'], 'a pack\'s Pokémon is found by its pack, whatever its number');
  const played = se.compileEdits(on, version);
  assert.deepEqual(played.skipped, { pokemon: 0, moves: 0, items: 0, shadows: 0, hidden: 0, goods: 0, prices: 0 });
  assert.equal(Buffer.from(played.text.split('\n').find(line => line.startsWith('row 0 100 ')).split(' ')[3], 'hex').readUInt16BE(0x0a), 413);
  const off = withLater(coloData(), { available: false });
  const kept = se.normalizeVersion(version, off);
  assert.equal(kept.trainers.t20[0].species, 413, 'turned off, the edit still has it');
  const left = se.compileEdits(off, kept);
  assert.equal(left.skipped.pokemon, 2);
  assert.ok(!left.text.includes('row 0 100 ') && !left.text.includes('row 0 101 '), 'their places keep the disc\'s');
  assert.equal(se.normalizeVersion(version, coloData()).trainers.t20[0], null, 'unknown to the launcher altogether: dropped');
});

test('shops: a later item is sold when it\'s on, at the price the editor shows, and a version prices any item in every shop', () => {
  const on = withLater(coloData());
  on.later.items[0].price = 200;
  on.later.prices = { ok: true };
  const version = se.normalizeVersion({ name: 'Prices', shops: { 0: [13, 1, 0x224, 4242] },
    prices: { 1: { price: 50000, coupons: 0 }, 13: { price: 300, coupons: 0 }, 200: { price: 9, coupons: 3 }, 0x224: { price: 8000 }, 4242: { price: 1 }, 5: 'no' } }, on);
  assert.deepEqual(version.shops, { 0: [13, 1, 0x224] }, 'a later item is sold, an unknown one isn\'t');
  assert.deepEqual(version.prices, { 1: { price: 50000, coupons: 0 }, 200: { price: 9, coupons: 3 }, [0x224]: { price: 8000, coupons: 0 } },
    'only prices other than the item\'s own, of items there are');
  assert.deepEqual(se.itemPrice(on, version, 1), { price: 50000, coupons: 0 });
  assert.deepEqual(se.itemPrice(on, version, 13), { price: 300, coupons: 0 });
  const lines = se.compileEdits(on, version).text.trim().split('\n');
  assert.ok(lines.includes(`shop 0 13 1 ${0x224}`), lines.join('\n'));
  assert.ok(lines.includes('price 1 50000 0') && lines.includes('price 200 9 3') && lines.includes(`price ${0x224} 8000 0`), lines.join('\n'));
  assert.ok(!lines.some(line => line.startsWith('price 13 ')), 'an item at its own price has no line');
  assert.equal(se.summarize(on, version).prices, 3);
  // a later item a shop sells always has its price written, so the game charges what the editor shows
  const plain = se.normalizeVersion({ name: 'Plain', shops: { 0: [0x224] } }, on);
  assert.ok(se.compileEdits(on, plain).text.includes(`price ${0x224} 200 0`));
  // turned off, the shop and the version keep it, and the game neither sells nor prices it
  const off = withLater(coloData(), { available: false });
  const kept = se.normalizeVersion(version, off);
  assert.deepEqual(kept.shops[0], [13, 1, 0x224]);
  const left = se.compileEdits(off, kept);
  assert.ok(left.text.includes('shop 0 13 1\n') && !left.text.includes(`price ${0x224} `), left.text);
  assert.equal(left.skipped.goods, 1);
  // a game from before prices: no price lines
  const old = withLater(coloData());
  old.later.prices = { ok: false };
  const older = se.compileEdits(old, se.normalizeVersion(version, old));
  assert.ok(!older.text.includes('price '), older.text);
  assert.equal(older.skipped.prices, 3);
});

test('a Pokémon made a Shadow Pokémon: a story trainer\'s only, as many as the game has extra ids for, each an addshadow line', () => {
  const data = withLater(coloData(), { shadows: { ok: true, pool: 1 } });
  data.trainers = [{ ...data.trainers[0], group: 'Story' }, { ...data.trainers[0], key: 't600', index: 600, group: 'Colosseum battles (Level 100)' }];
  const version = se.normalizeVersion({ name: 'Shadows', trainers: {
    t20: [member({ addShadow: true }), member({ species: 4, addShadow: true }), { shadow: 5 }, null, null, null],
    t600: [member({ addShadow: true }), null, null, null, null, null] } }, data);
  assert.equal(version.trainers.t20[0].addShadow, true);
  assert.equal(version.trainers.t20[1].addShadow, undefined, 'past the game\'s extra Shadow ids');
  assert.equal(version.trainers.t600[0].addShadow, undefined, 'not a story trainer');
  const lines = se.compileEdits(data, version).text.trim().split('\n');
  assert.ok(lines.includes('addshadow 0 20 0 10 0 0 0 0'), lines.join('\n'));
  assert.ok(lines.some(line => line.startsWith('row 0 100 ')), 'its row goes too, unchanged as it is');
  const old = se.compileEdits(withLater(data, { shadows: { ok: false } }), version);
  assert.equal(old.skipped.shadows, 1, 'a game from before them plays it as an ordinary Pokémon');
  assert.ok(!old.text.includes('addshadow'));
});

test('XD: a Pokémon made a Shadow Pokémon battles with its Shadow moves, on the story deck only', () => {
  const raw = new Map([['1:7', Buffer.alloc(0x20)], ['2:7', Buffer.alloc(0x20)]]);
  const team = [{ row: 7, ...member({ nature: 0, gender: 0, ivs: [0, 0, 0, 0, 0, 0] }) }, null, null, null, null, null];
  const data = withLater({ ...coloData(), game: 'xd', abilityRandom: false, ivRandom: false, raw,
    moves: [{ id: 33, name: 'Tackle' }, { id: 356, name: 'Shadow Blitz', shadow: true }, { id: 364, name: 'Shadow Bolt', shadow: true }],
    trainers: [{ key: '1:12', deck: 1, index: 12, group: 'Story', name: 'Cyle', team }, { key: '2:5', deck: 2, index: 5, group: 'Mt. Battle', name: 'Hiker', team }],
    shadows: {}, decks: { 1: { kind: 1, count: 823 }, 2: { kind: 2, count: 400 } } }, { shadows: { ok: true, pool: 44 } });
  const version = se.normalizeVersion({ name: 'XD', trainers: { '1:12': [{ ...team[0], addShadow: true, shadowMoves: [364, 33, 0, 0] }, null, null, null, null, null],
    '2:5': [{ ...team[0], addShadow: true }, null, null, null, null, null] } }, data);
  assert.deepEqual(version.trainers['1:12'][0].shadowMoves, [364, 0, 0, 0], 'Shadow moves only');
  assert.equal(version.trainers['2:5'][0].addShadow, undefined, 'Mt. Battle\'s deck has no Shadow Pokémon');
  const lines = se.compileEdits(data, version).text.trim().split('\n');
  assert.ok(lines.includes('addshadow 1 12 0 10 364 0 0 0'), lines.join('\n'));
});

test('sharing: an exported version imports as a new one, renamed when the name is taken, and only into its own game', () => {
  const data = coloData();
  const version = se.normalizeVersion({ name: 'Hard mode', trainers: { t20: [member({ species: 25 }), null, { shadow: 5 }, null, null, null] }, shops: { 0: [1] } }, data);
  const file = JSON.stringify(se.exportVersion(version, 'colosseum'));
  const imported = se.importVersion(file, data, ['Hard mode']);
  assert.equal(imported.name, 'Hard mode (2)');
  assert.notEqual(imported.id, version.id);
  assert.deepEqual(imported.trainers, version.trainers);
  assert.deepEqual(imported.shops, version.shops);
  assert.deepEqual(imported.prices, version.prices);
  assert.throws(() => se.importVersion(file, { ...data, game: 'xd' }), /for Pokémon Colosseum/);
  assert.throws(() => se.importVersion('{"format":"other"}', data), /isn't a set of story edits/);
  assert.throws(() => se.importVersion('not json', data), /isn't a set of story edits/);
  assert.throws(() => se.importVersion(JSON.stringify({ ...JSON.parse(file), formatVersion: 99 }), data), /newer launcher/);
});

test('the store keeps each game\'s versions apart, with a chosen one that exists', () => {
  const store = se.normalizeStore({ colosseum: { active: 'gone', versions: [{ id: 'a', name: 'A' }, { id: 'a', name: 'B' }] }, xd: null });
  assert.equal(store.colosseum.active, null);
  assert.equal(store.colosseum.versions.length, 2);
  assert.notEqual(store.colosseum.versions[0].id, store.colosseum.versions[1].id);
  assert.deepEqual(store.xd, { active: null, versions: [] });
});

test('place names: the game\'s capitals as names', () => {
  assert.equal(se.placeName('MAYOR\'S HOUSE'), 'Mayor\'s House');
  assert.equal(se.placeName('REALGAMTWR DOME'), 'Realgam Tower Dome');
  assert.equal(se.placeName('REALGAM TOWER 2F'), 'Realgam Tower 2F');
  assert.equal(se.placeName('FRONT OF LAB'), 'Front of Lab');
  assert.equal(se.placeName('POKéMON HQ LAB'), 'Pokémon HQ Lab');
  assert.equal(se.placeName('MT.BTL COLOSSEUM'), 'Mt. Battle Colosseum');
});

test('a battle the game plays once its Shadow Pokémon is snagged pairs with the one before it', () => {
  const team = (...list) => ({ team: [...list, ...Array(6 - list.length).fill(null)] });
  const noctowl = { species: 164, shadow: 5 }, ledyba = { species: 165 }, wingull = { species: 278 }, doduo = { species: 84 };
  assert.ok(se.snagPair(team(noctowl, ledyba, wingull), team(doduo, ledyba, wingull)));
  assert.ok(!se.snagPair(team(noctowl, ledyba, wingull), team(noctowl, ledyba, wingull)), 'the Shadow Pokémon is still there');
  assert.ok(!se.snagPair(team(ledyba, wingull), team(doduo, wingull)), 'no Shadow Pokémon to snag');
  assert.ok(!se.snagPair(team(noctowl, ledyba, wingull), team(doduo, ledyba, doduo)), 'another team');
  assert.ok(se.snagPair(team(noctowl, ledyba, wingull), team(ledyba, wingull)), 'the others moved up in its place');
});

// --- The real discs: COLO_TEST_DISC=/path/to/GC6E01.iso COLO_TEST_XD_DISC=/path/to/GXXE01.iso npm test --------------
const colosseumDisc = process.env.COLO_TEST_DISC, xdDisc = process.env.COLO_TEST_XD_DISC;
const withDisc = file => ({ skip: file && fs.existsSync(file) ? false : 'set COLO_TEST_DISC / COLO_TEST_XD_DISC to your discs to run this' });

test('Colosseum\'s disc: its trainers, Shadow Pokémon and shops', withDisc(colosseumDisc), () => {
  const data = se.readStoryData(colosseumDisc);
  assert.equal(data.game, 'colosseum');
  assert.equal(Object.keys(data.shadows).length, 48);
  assert.equal(data.shops.length, 14);
  assert.equal(data.chests.length, 44);
  assert.deepEqual(data.spots, []);
  assert.equal(data.tms[0].move, 264);
  assert.equal(data.chests.some(box => box.item === 507), false, 'leave the U-Disk in place');
  const willie = data.trainers.find(trainer => trainer.key === 't10');
  assert.equal(`${willie.className} ${willie.name}`, 'Rider Willie');
  assert.deepEqual(willie.team.filter(Boolean).map(m => [m.species, m.level]), [[288, 24], [288, 24]]);
  assert.equal(data.shadows[1].member.level, 30, 'Makuhita as the story has it');
  assert.equal(data.shops[3].name, 'Phenac City Poké Mart');
});

test('Colosseum\'s disc: Fein, who battles under the player\'s name at Outskirt Stand, is in the editor', withDisc(colosseumDisc), () => {
  const data = se.readStoryData(colosseumDisc);
  const fein = data.trainers.find(trainer => trainer.key === 't472');
  assert.equal(`${fein.className} ${fein.name}`, 'Shady Guy Fein');
  assert.deepEqual(fein.team.filter(Boolean).map(m => [m.species, m.level]).slice(0, 2), [[176, 20], [391, 68]]);
  const place = data.places.find(area => area.rooms.some(room => room.cards.some(card => card.stages.some(stage => stage.keys.includes('t472')))));
  assert.equal(place?.name, 'Outskirt Stand');
});

test('XD\'s disc: its decks\' trainers, Shadow Pokémon and shops', withDisc(xdDisc), () => {
  const data = se.readStoryData(xdDisc);
  assert.equal(data.game, 'xd');
  assert.equal(Object.keys(data.shadows).length, 83);
  assert.equal(data.shops.length, 21);
  assert.equal(data.chests.length, 89);
  assert.equal(data.chests.some(box => box.item === 508), false, 'leave the System Lever in place');
  assert.equal(data.tms[49].move, 315);
  assert.deepEqual(data.spots.map(spot => spot.species), [[27, 207, 332], [187, 231, 311], [41, 382, 194]]);
  const resix = data.trainers.find(trainer => trainer.key === '1:33');
  assert.equal(`${resix.className} ${resix.name}`, 'Cipher Peon Resix');
  assert.ok(data.shadows[73].fixed, 'XD-001 keeps its species');
});

// "Use competitive moves" against the game's Competitive movesets: rows of its COLO_RANDOMIZER_TRACE log
function competitive(data, sets, id, level, careful = false) {
  const { pick } = require('../src/competitive-moves');
  const learned = data.species.find(each => each.id === id).learnset.filter(([at]) => at <= level).map(([, move]) => move);
  const own = [...new Set(learned.reverse())].slice(0, 4).reverse();
  while (own.length < 4) own.push(0);
  const moves = new Set(data.moves.map(move => move.id));
  return pick({ list: sets.species[id], level, own, known: move => moves.has(move), attack: new Set(sets.attack), partner: new Set(sets.partner), careful });
}

test('Colosseum\'s disc: competitive moves as the game picks them', withDisc(colosseumDisc), () => {
  const data = se.readStoryData(colosseumDisc), sets = se.competitiveSets(data, {}, { battleRules: 3, mechanics: [] });
  assert.equal(sets.era, 3);
  assert.deepEqual(competitive(data, sets, 335, 100, true), [238, 282, 157, 252], 'row 9, on a team with a Shadow Pokémon');
  assert.deepEqual(competitive(data, sets, 279, 100, true), [348, 242, 164, 73], 'row 10');
  assert.ok(sets.attack.includes(49) && !sets.attack.includes(68), 'Sonic Boom does damage, Counter doesn\'t count');
  assert.ok(sets.partner.includes(89) && sets.partner.includes(153) && !sets.partner.includes(57), 'Earthquake and Explosion hit a partner; Surf doesn\'t under Colosseum\'s rules');
  const later = se.competitiveSets(data, { moves: [{ id: 355 + 3 }] }, { battleRules: 7, mechanics: ['physicalSpecialSplit'] });
  assert.equal(later.era, 7);
  assert.ok(later.partner.includes(57), 'Surf hits everyone around under later rules');
  assert.ok(Object.values(later.species).some(list => list.some((move, i) => i % 2 === 0 && move >= 358)), 'later moves by the game\'s numbers');
});

test('XD\'s disc: competitive moves as the game picks them', withDisc(xdDisc), () => {
  const data = se.readStoryData(xdDisc), sets = se.competitiveSets(data, {}, { battleRules: 3, mechanics: [] });
  assert.deepEqual(competitive(data, sets, 187, 20), [227, 73, 76, 14], 'deck 1 row 2');
  assert.deepEqual(competitive(data, sets, 297, 20), [240, 58, 57, 73], 'deck 1 row 3');
  assert.deepEqual(sets.partner, [], 'XD keeps every move');
  const later = se.competitiveSets(data, {}, { battleRules: 6, mechanics: ['physicalSpecialSplit'] });
  assert.equal(later.era, 6);
  assert.ok(Object.values(later.species).every(list => list.every((move, i) => i % 2 || move < 355 || move >= 375)), 'XD\'s later moves come past its Shadow moves');
});

// The places a room's cards are in: { area, room, card } for a trainer's key
function whereIs(data, key) {
  for (const area of data.places) for (const room of area.rooms) for (const card of room.cards)
    if (card.stages.some(stage => stage.keys.includes(key))) return { area: area.name, room: room.name, card };
  return null;
}

test('Colosseum\'s disc: every story trainer has a place, in story order, with each battle and its snagged side', withDisc(colosseumDisc), () => {
  const data = se.readStoryData(colosseumDisc);
  assert.deepEqual(data.places.map(area => area.name), ['Outskirt Stand', 'Phenac City', 'Pyrite Town', 'Agate Village', 'Mt. Battle', 'The Under',
    'Cipher Lab', 'Realgam Tower', 'Snagem Hideout', 'Battle Mode and the rest']);
  const story = data.trainers.filter(trainer => trainer.group === 'Story');
  assert.deepEqual(story.filter(trainer => !whereIs(data, trainer.key) || whereIs(data, trainer.key).area === 'Battle Mode and the rest').map(t => t.key), []);
  const willie = whereIs(data, 't10');
  assert.equal(`${willie.area} › ${willie.room}`, 'Outskirt Stand › Outskirt Stand');
  assert.deepEqual(willie.card.stages.map(stage => stage.keys), [['t10'], ['t11'], ['t781']]);
  const trudly = whereIs(data, 't15');
  assert.equal(trudly.room, 'Mayor\'s House');
  assert.deepEqual(trudly.card.stages.map(stage => stage.keys), [['t15', 't782'], ['t16', 't17']], 'each battle with its side once Makuhita is snagged');
  assert.deepEqual(whereIs(data, 't57').card.stages.map(stage => stage.keys), [['t57', 't58'], ['t59', 't60'], ['t61', 't62']]);
  assert.equal(whereIs(data, 't428').area, 'Realgam Tower', 'Realgam Tower 2F is in the tower');
  assert.deepEqual(whereIs(data, 't162').card.stages.map(stage => stage.keys), [['t162', 't793']], 'Miror B. without Sudowoodo, his Ludicolo moved up');
  assert.equal(whereIs(data, 't218').room, 'Mt. Battle\'s 100 trainers');
});

test('XD\'s disc: its story trainers by place, Mt. Battle\'s and the Orre Colosseum\'s in rooms of their own', withDisc(xdDisc), () => {
  const data = se.readStoryData(xdDisc);
  assert.deepEqual(data.places.slice(0, 6).map(area => area.name), ['Pokémon HQ Lab', 'Gateon Port', 'Kaminko\'s House', 'Agate Village', 'Mt. Battle', 'Cipher Lab']);
  assert.equal(whereIs(data, '1:12').area, 'Gateon Port', 'Cyle');
  assert.deepEqual(whereIs(data, '1:34').card.stages[0].keys, ['1:34', '1:40'], 'Blusix, before and after Spheal is snagged');
  assert.equal(whereIs(data, '2:1').room, 'Mt. Battle\'s 100 trainers');
  const placed = data.trainers.filter(trainer => whereIs(data, trainer.key) && !data.places.find(area => area.other)?.rooms.some(room => room.cards.some(card => card.stages[0].keys.includes(trainer.key))));
  assert.ok(placed.length >= 380, `${placed.length} of XD's trainers are in a place`);
});

// Each trainer's battle model, for the portrait on its card: its archive, and the model held at its idle's first frame
test('both discs: every trainer\'s battle model, read as its portrait draws it', { skip: withDisc(colosseumDisc).skip || withDisc(xdDisc).skip }, () => {
  const heroLook = require('../src/hero-look');
  for (const [rom, checks] of [[colosseumDisc, { t15: 'pkx_hunter_m_a2.fsys', t162: 'pkx_boss555_a1.fsys', t425: 'pkx_boss_s_a1.fsys' }],
    [xdDisc, { '1:12': 'pkx_ojisan1_0101.fsys', '1:2': 'pkx_mirrabo_0101.fsys', '1:199': 'pkx_bigboss_1101.fsys', '1:200': 'pkx_bigboss_0101.fsys' }]]) {
    const data = se.readStoryData(rom), byKey = new Map(data.trainers.map(trainer => [trainer.key, trainer]));
    assert.deepEqual(data.trainers.filter(trainer => !data.trainerModels[trainer.model]).map(trainer => trainer.key), [], `${data.game}: a model for every trainer`);
    for (const [key, file] of Object.entries(checks)) assert.equal(data.trainerModels[byKey.get(key).model].file, file, `${data.game} ${key}`);
    assert.equal(se.view(data).trainerModels, undefined, 'the archives stay in the main process');
    const { model, clip } = heroLook.readTrainer(rom, data.game, data.trainerModels[byKey.get(Object.keys(checks)[0]).model]);
    assert.ok(model.joints.length && model.textures.length, `${data.game}: the model`);
    assert.equal(clip.frames, 1);
    assert.equal(clip.values.length, model.joints.length * 9, `${data.game}: its idle's first frame`);
  }
});

test('the disc names only its own 77 abilities, not the text after them', () => {
  // past Cacophony the messages are other text: 3204 is Adamant, where Mold Breaker (104) would be
  const messages = new Map([[3101, 'Stench'], [3176, 'Cacophony'], [3177, 'Air Lock'], [3201, 'Hardy'], [3204, 'Adamant'], [3207, 'Docile']]);
  const names = se.abilityNames(messages);
  assert.equal(names[1], 'Stench');
  assert.equal(names[77], 'Air Lock');
  assert.equal(names[104], undefined);
  assert.equal(names[107], undefined);
  assert.deepEqual(Object.keys(names).map(Number), [1, 76, 77]);
});

test('a hidden ability: Colosseum\'s ability byte 2, XD\'s 0x40 of the last byte, played where the game takes it and the mechanic is on', () => {
  const hidden = (ok, on) => ({ ...withLater(coloData()), later: { ...withLater(coloData()).later, hidden: { ok, on } } });
  const data = hidden(true, true), team = data.trainers[0].team;
  const version = se.normalizeVersion({ name: 'Hidden', trainers: { t20: [{ ...team[0], ability: 2 }, { ...team[1], ability: 1 }, { shadow: 5 }, null, null, null] } }, data);
  assert.equal(version.trainers.t20[0].ability, 2, 'an edit keeps it');
  const row = (compiled, n) => Buffer.from(compiled.text.split('\n').find(line => line.startsWith(`row 0 ${n} `)).split(' ')[3], 'hex');
  const played = se.compileEdits(data, version);
  assert.equal(row(played, 100)[0], 2);
  assert.equal(row(played, 101)[0], 1, 'the second ability as before');
  assert.equal(played.skipped.hidden, 0);
  for (const [ok, on] of [[false, true], [true, false]]) {
    const first = se.compileEdits(hidden(ok, on), version);
    assert.equal(row(first, 100)[0], 0, `the first ability (game takes it: ${ok}, mechanic on: ${on})`);
    assert.equal(first.skipped.hidden, 1);
  }
  // XD: the ability bit stays clear, and the row says so in its last byte, kept as it reads back
  const xd = se.xdRow(null, { ...member({ species: 25, nature: 3, gender: 1, ivs: [0, 0, 0, 0, 0, 0] }), ability: 2 });
  assert.equal(xd[0x1e], 3 << 3 | 1 << 1);
  assert.equal(xd[0x1f], 0x40);
  assert.equal(se.xdRow(xd, { ...member({ species: 25 }), nature: null, ability: 1 })[0x1f], 0x80, 'random, its second ability: no hidden mark');
});

test('a mint is a bag item: sold in a shop, its price written, but never held', () => {
  const on = withLater(coloData());
  on.later.items.push({ id: 0x312, name: 'Lonely Mint', price: 9800, coupons: 0, group: 'mints', bagOnly: true, available: true });
  on.later.prices = { ok: true };
  const version = se.normalizeVersion({ name: 'Mints', shops: { 0: [13, 0x312] },
    trainers: { t20: [member({ species: 1, item: 0x312 }), null, null, null, null, null] } }, on);
  assert.equal(version.trainers.t20[0].item, 0, 'a Pokémon given one holds nothing');
  const played = se.compileEdits(on, version);
  assert.ok(played.text.includes(`shop 0 13 ${0x312}`) && played.text.includes(`price ${0x312} 9800 0`), played.text);
});

test('battle quotes and shiny opponents survive sharing without changing Shadow Pokémon', () => {
  const data = coloData(), team = data.trainers[0].team;
  const edit = se.normalizeVersion({ quotes: { t20: ['Go!\n', '', 'Well played!'], t999: ['Wrong trainer'] },
    trainers: { t20: [{ ...team[0], shiny: true }, team[1], { shadow: 5 }, null, null, null] },
    shadows: { 5: { ...team[2], shiny: true } } }, data);
  const store = se.normalizeStore({ colosseum: { versions: [edit] } });
  const copy = se.importVersion(se.exportVersion(store.colosseum.versions[0], data.game), data);
  assert.deepEqual(copy.quotes, { t20: ['Go!', '', 'Well played!'] });
  assert.equal(copy.shadows[5].shiny, undefined);
  assert.equal(se.normalizeMember(member({ addShadow: true, shiny: true }), data).shiny, undefined);
  const { text } = se.compileEdits(data, copy);
  assert.match(text, /^quote 0 20 0 0047006f0021$/m);
  assert.match(text, /^row 0 100 [0-9a-f]{160} shiny$/m);
  assert.equal(se.summarize(data, copy).trainers, 1);
  assert.equal(se.compileEdits({ ...data, later: { species: [], moves: [], items: [], extras: false } }, copy).changes, 0, 'older games leave the team untouched');
  assert.doesNotMatch(text, /^quote 0 20 1 |^row 0 300 /m);
});

test('chests and TMs require valid slots, normal items, safe quantities and non-Shadow moves', () => {
  const data = withLater(coloData());
  data.chests = [1, 2, 3, 4].map(id => ({ id, item: 13, count: 2 }));
  data.tms = [1, 2, 3].map(id => ({ id, move: 33 }));
  data.moves.push({ id: 356, shadow: true });
  data.items.push({ id: 500, kind: 5 });
  data.items[1].kind = 2;
  data.later.items[0].group = 'gen4';
  const version = se.normalizeVersion({ chests: { 1: { item: 0x224, count: 5 }, 2: { item: 500, count: 1 },
    3: { item: 13, count: 100 }, 4: { item: 13, count: 2 }, 5: { item: 13, count: 1 } },
    tms: { 1: 358, 2: 356, 3: 33, 51: 85 }, spots: { 0: [{ species: 1 }] } }, data);
  assert.deepEqual(version.chests, { 1: { item: 0x224, count: 5 } });
  assert.deepEqual(version.tms, { 1: 358 });
  assert.deepEqual(version.spots, {});
  assert.match(se.compileEdits(data, version).text, /chest 1 548 5\ntm 1 358\n/);
  assert.equal(se.compileEdits(withLater(data, { available: false }), version).changes, 0);
  assert.equal(se.compileEdits({ ...data, later: { ...data.later, extras: false } }, version).changes, 0);
});

test('XD Poké Spots keep pack identities, reserve special visitors and fall back to the usual pool', () => {
  const data = withLater({ ...coloData(), game: 'xd', decks: {}, spots: [{ id: 0 }, { id: 1 }] });
  const v = se.normalizeVersion({ spots: { 0: [25, 1, 25, 413, 414, 999].map(species => ({ species })),
    1: [{ species: 99, pack: 'frostfang' }], 2: [{ species: 4 }] } }, data);
  assert.deepEqual(v.spots, { 0: [{ species: 25 }, { species: 1 }], 1: [{ species: 1000, pack: 'frostfang' }] });
  assert.match(se.compileEdits(data, v).text, /spot 0 25 1\nspot 1 1000\n/);
  const other = withLater(data);
  other.later.species[1].pack = 'different';
  const copy = se.importVersion(se.exportVersion(v, 'xd'), other);
  assert.doesNotMatch(se.compileEdits(other, copy).text, /spot 1 /);
  assert.equal(copy.spots[1][0].pack, 'frostfang');
});

test('Game Corner TMs and balls keep their Bag numbers in either game, independent of held items and TM01–50', () => {
  for (const game of ['colosseum', 'xd']) {
    const data = withLater({ ...coloData(), game, decks: {}, chests: [{ id: 1, item: 13, count: 1 }] });
    const laterMoves = [{ id: game === 'xd' ? 375 : 358, name: 'Roost', available: true }];
    const items = se.cornerItems(data, laterMoves, true);
    data.later.items.push(...items);
    assert.equal(items.filter(item => item.group === 'machines').length, 134);
    assert.equal(items.find(item => item.id === 1200).name, 'TM51 · Roost');
    assert.equal(items.find(item => item.id === 1333).name, 'TM184');
    assert.equal(items.find(item => item.id === 903).name, 'Cherish Ball');
    assert.equal(se.normalizeMember(member({ item: 1200 }), data).item, 0);
    assert.equal(se.normalizeMember(member({ item: 900 }), data).item, 0);
    const version = se.normalizeVersion({ shops: { 0: [1200, 903, 1333] }, chests: { 1: { item: 1200, count: 2 } }, tms: { 51: 85 } }, data);
    const { text } = se.compileEdits(data, version);
    assert.match(text, /^shop 0 1200 903$/m);
    assert.match(text, /^chest 1 1200 2$/m);
    assert.doesNotMatch(text, /^tm 51 /m);
    assert.ok(se.cornerItems(data, laterMoves, false).every(item => !item.available));
    assert.equal(se.cornerItems(data, [{ ...laterMoves[0], available: false }], true)[0].available, false);
  }
});
