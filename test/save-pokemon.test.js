'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const gciSave = require('../src/gci-save');
const pcBoxes = require('../src/pc-boxes');
const xdSave = require('../src/xd-save');
const sp = require('../src/save-pokemon');

const utf16 = (bytes, offset, value) => Buffer.from(value, 'utf16le').swap16().copy(bytes, offset);
const OT = 0xae3b618b;

function colosseumPokemon({ species, rnd = 1, trainer = OT, nickname = 'MON', level = 30, hp = 50, egg = false, shadowId = 0, heart = -100, friendship = 70 }) {
  const p = Buffer.alloc(0x138);
  p.writeUInt16BE(species, 0); p.writeUInt32BE(rnd, 4); p.writeUInt32BE(trainer, 0x14); utf16(p, 0x2e, nickname);
  p[0x60] = level; p.writeUInt16BE(hp, 0x8a); p.writeUInt16BE(hp, 0x8c); p.writeUInt16BE(friendship, 0xb0); p[0xcb] = egg ? 1 : 0;
  p.writeUInt16BE(shadowId, 0xd8); p.writeInt32BE(heart, 0xdc);
  return p;
}

// A Colosseum card: copies (newest first) of { party, boxes: { 'box:slot': pokemon }, flags, count }, each a slot.
function colosseumCard(dir, copies, extra = null) {
  const data = Buffer.alloc(gciSave.SIZE);
  for (let index = 0; index < 3; index++) {
    const copy = copies[index];
    const plain = Buffer.alloc(gciSave.SLOT_SIZE);
    plain[0] = 1; plain[1] = 1;
    if (copy) {
      plain.writeInt32BE(copy.count ?? 3 - index, 4);
      utf16(plain, 0x78, 'WES');
      plain.writeUInt32BE(OT, 0xa4);
      (copy.party || []).forEach((p, i) => p.copy(plain, 0xa8 + i * 0x138));
      for (let box = 0; box < 3; box++) utf16(plain, 0xb90 + box * 0x24a4, `BOX${box + 1}`);
      for (const [where, p] of Object.entries(copy.boxes || {})) {
        const [box, slot] = where.split(':').map(Number);
        if (box < 3) p.copy(plain, 0xb90 + box * 0x24a4 + 0x14 + slot * 0x138);
      }
      // as a new game makes the Shadow block: heart max 20 (x100), never met (order 0xFFFF)
      for (let n = 1; n <= 0x60; n++) { plain.writeUInt16BE(20, 0x1b4ac + 0x18 * n + 0x16); plain.writeUInt16BE(0xffff, 0x1b4ac + 0x18 * n + 0x14); }
      for (const [kind, ids] of Object.entries(copy.flags || {})) for (const n of ids) {
        const { at, mask } = sp.colosseumFlag(plain, kind, n);
        plain.writeUInt32BE((plain.readUInt32BE(at) | mask) >>> 0, at);
      }
      if (extra) pcBoxes.writeStamp(plain, pcBoxes.fnv64(extra));
    }
    gciSave.scramble(plain).copy(data, gciSave.SLOT_START + index * gciSave.SLOT_SIZE);
  }
  fs.writeFileSync(path.join(dir, 'pokemon_colosseum.dat'), data);
  if (extra) pcBoxes.writeEntries(dir, [{ hash: pcBoxes.fnv64(extra), data: extra }], []);
}

const folder = t => { const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'colo-savepokemon-')); t.after(() => fs.rmSync(dir, { recursive: true, force: true })); return dir; };

const UMBREON = colosseumPokemon({ species: 197, rnd: 0x372407cb, nickname: 'UMBREON', friendship: 255 });
const ESPEON = colosseumPokemon({ species: 196, rnd: 0x11, nickname: 'ESPEON' });
const MAKUHITA = colosseumPokemon({ species: 296, rnd: 0x1234, nickname: 'MAKUHITA', shadowId: 1, heart: 1500 });
const BAYLEEF = colosseumPokemon({ species: 153, rnd: 0x99, nickname: 'BAYLEEF', shadowId: 2, heart: 2000, trainer: 0x5555 });

test('reads a Colosseum save: party, boxes, Shadow flags and gauges', t => {
  const dir = folder(t);
  colosseumCard(dir, [{ party: [UMBREON, MAKUHITA], boxes: { '1:4': ESPEON }, flags: { met: [1, 5], snagged: [1], purified: [5] } }]);
  const save = sp.readCard(dir, 'colosseum');
  assert.equal(save.trainer, 'WES');
  assert.equal(save.trainerId, OT);
  assert.deepEqual(save.party.filter(Boolean).map(p => p.nickname), ['UMBREON', 'MAKUHITA']);
  assert.equal(save.boxes.length, 3);
  assert.equal(save.boxes[1].name, 'BOX2');
  assert.equal(save.boxes[1].pokemon[4].nickname, 'ESPEON');
  assert.deepEqual([save.party[0].friendship, save.boxes[1].pokemon[4].friendship], [255, 70]);
  const makuhita = save.party[1];
  assert.equal(makuhita.shadow, true);
  assert.equal(makuhita.shadowId, 1);
  assert.equal(makuhita.heartPercent, 75);
  assert.deepEqual(save.shadows[1], { met: true, snagged: true, purified: false, heartMax: 20 });
  assert.equal(save.shadows[5].purified, true);
  assert.equal(save.shadows[2].met, false);
});

test('only a Shadow Pokémon can go, never an egg, and never the last one that can battle', () => {
  const save = { game: 'colosseum', party: [], boxes: [], shadows: {} };
  const p = (over) => ({ key: Math.random(), area: 'party', egg: false, hp: 10, shadow: true, shadowId: 1, species: 296, ...over });
  save.party = [p({ shadow: false, key: 'u' }), p({ key: 's' })];
  assert.equal(sp.offerProblem(save, save.party[0]), 'Only Shadow Pokémon can go to Shadowtrade.');
  assert.equal(sp.offerProblem(save, save.party[1]), null);
  save.party = [p({ key: 'a' })];
  assert.match(sp.offerProblem(save, save.party[0]), /last Pokémon/);
  save.party = [p({ key: 'a' }), p({ key: 'b', hp: 0, shadow: false }), p({ key: 'c', egg: true })];
  assert.match(sp.offerProblem(save, save.party[0]), /last Pokémon/, 'a fainted one or an egg doesn\'t count');
  assert.equal(sp.offerProblem(save, { ...save.party[0], area: 'box' }), null, 'from a box it can go');
  assert.match(sp.offerProblem(save, p({ shadowId: 0x30 })), /story/);
  assert.match(sp.offerProblem(save, p({ egg: true })), /Eggs/);
  assert.equal(sp.offerProblem(save, p({ species: 485 })), null, 'a randomizer\'s Gen 4 Shadow can go');
  assert.equal(sp.offerProblem(save, p({ species: 520 })), null, 'a randomizer\'s Gen 5-6 Shadow can go');
  assert.match(sp.offerProblem(save, p({ species: 260 })), /pack/);
  assert.match(sp.offerProblem(save, p({ species: 1100 })), /pack/);
  assert.deepEqual([sp.shadowtradeKind('colosseum', 485), sp.shadowtradeKind('xd', 487), sp.shadowtradeKind('xd', 413), sp.shadowtradeKind('colosseum', 413),
    sp.shadowtradeKind('colosseum', 520), sp.shadowtradeKind('colosseum', 791), sp.shadowtradeKind('colosseum', 792),
    sp.shadowtradeKind('xd', 522), sp.shadowtradeKind('xd', 793), sp.shadowtradeKind('xd', 794), sp.shadowtradeKind('colosseum', 296),
    sp.shadowtradeKind('colosseum', 887), sp.shadowtradeKind('colosseum', 888), sp.shadowtradeKind('xd', 889)],
    ['later', 'later', 'base', 'later', 'gen6', 'gen6', 'gen7', 'gen6', 'gen6', 'gen7', 'base', 'gen7', null, 'gen7']);
  assert.equal(sp.offerProblem(save, p({ species: 792 })), null, 'a randomizer\'s Gen 7 Shadow can go');
});

test('Colosseum: taking from the party closes the gap in every copy of the save', t => {
  const dir = folder(t);
  colosseumCard(dir, [{ party: [UMBREON, MAKUHITA, ESPEON] }, { party: [UMBREON, MAKUHITA] }]);
  const identity = { species: 296, rnd: 0x1234, trainer: OT };
  const done = sp.editCard(dir, 'colosseum', ctx => sp.takeFrom(ctx, identity, { area: 'party', box: 0, slot: 1 }));
  assert.equal(done.area, 'party');
  assert.equal(done.slot, 1);
  assert.equal(done.bytes.readUInt16BE(0), 296);
  const { copies } = sp.cardCopies(dir, 'colosseum');
  assert.equal(copies.length, 2);
  for (const copy of copies) assert.deepEqual(sp.model(copy.ctx).party.map(p => p?.nickname ?? null).filter(Boolean), copy.count === 3 ? ['UMBREON', 'ESPEON'] : ['UMBREON']);
  // the card still opens as the game opens it
  assert.equal(gciSave.newestPlain(fs.readFileSync(path.join(dir, 'pokemon_colosseum.dat'))).count, 3);
});

test('Colosseum: a received Shadow gets an entry of its own, in the party, then the boxes', t => {
  const dir = folder(t);
  colosseumCard(dir, [{ party: [UMBREON], flags: { met: [2] } }]);
  const big = Buffer.from(BAYLEEF); big.writeInt32BE(9000, 0xdc);
  const done = sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, big));
  assert.deepEqual([done.area, done.slot, done.entry], ['party', 1, 0x2d], 'the first spare id');
  let save = sp.readCard(dir, 'colosseum');
  const bayleef = save.party[1];
  assert.deepEqual([bayleef.nickname, bayleef.shadowId, bayleef.traded, bayleef.storyId], ['BAYLEEF', 0x2d, true, 2]);
  assert.equal(bayleef.trainer, 0x5555, 'the original trainer stays');
  assert.equal(bayleef.heart, 2000, 'within this save\'s gauge size for its story id');
  assert.equal(bayleef.heartPercent, 100);
  const { plain } = sp.cardCopies(dir, 'colosseum').copies[0].ctx;
  const record = 0x1b4ac + 0x18 * 0x2d;
  assert.deepEqual([plain.readUInt16BE(record + 0x10), plain[record + 0x12], plain.readUInt16BE(record + 0x16)], [153, 2, 20]);
  assert.deepEqual(['met', 'snagged', 'purified', 'isNew'].map(kind => sp.colosseumFlag(plain, kind, 0x2d).set), [true, true, false, true]);
  assert.deepEqual([save.shadows[2].met, save.shadows[2].snagged], [true, false], 'the story id\'s own flags untouched');
  assert.equal(sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, big)).already, true, 'a repeat changes nothing');
  const another = Buffer.from(BAYLEEF); another.writeUInt32BE(0x77, 4);
  assert.equal(sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, another)).entry, 0x2e, 'two of one story id: two entries');
  colosseumCard(dir, [{ party: [UMBREON, ESPEON, UMBREON, ESPEON, UMBREON, ESPEON].map((p, i) => { const c = Buffer.from(p); c.writeUInt32BE(i + 100, 4); return c; }) }]);
  assert.deepEqual(['box', 0, 0], Object.values(sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, BAYLEEF))).slice(0, 3));
  save = sp.readCard(dir, 'colosseum');
  assert.equal(save.boxes[0].pokemon[0].nickname, 'BAYLEEF');
});

test('Colosseum: a traded-in Shadow goes out as its story id, and its entry is free again; a purified one gives its entry up', t => {
  const dir = folder(t);
  colosseumCard(dir, [{ party: [UMBREON] }]);
  sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, BAYLEEF));
  const save = sp.readCard(dir, 'colosseum');
  const out = sp.editCard(dir, 'colosseum', ctx => sp.takeFrom(ctx, save.party[1], save.party[1]));
  assert.equal(out.entry, 0x2d);
  assert.equal(out.bytes.readUInt16BE(0xd8), 2, 'sent as story id 2');
  let { plain } = sp.cardCopies(dir, 'colosseum').copies[0].ctx;
  assert.equal(plain[0x1b4ac + 0x18 * 0x2d + 0x12], 0);
  assert.equal(sp.colosseumFlag(plain, 'snagged', 0x2d).set, false);
  // give one, purify it (gauge -100, as the game does), give another: same entry, the purified one is a normal Pokémon
  sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, BAYLEEF));
  sp.editCard(dir, 'colosseum', ctx => { const at = 0xa8 + 0x138; ctx.plain.writeInt32BE(-100, at + 0xdc); return { changed: true }; });
  const second = Buffer.from(MAKUHITA); second.writeUInt32BE(0x5555, 0x14);
  assert.equal(sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, second)).entry, 0x2d);
  const after = sp.readCard(dir, 'colosseum');
  assert.deepEqual(after.party.filter(Boolean).map(p => [p.nickname, p.shadowId, p.shadow]), [['UMBREON', 0, false], ['BAYLEEF', 0, false], ['MAKUHITA', 0x2d, true]]);
});

test('Colosseum: past the save\'s 48 entries they go to the file beside it, which the save names', t => {
  const dir = folder(t);
  colosseumCard(dir, [{ party: [UMBREON] }]);
  // every spare id taken by someone else (an e-Reader card's): not usable
  sp.editCard(dir, 'colosseum', ctx => { for (let id = 1; id <= 0x60; id++) ctx.plain.writeUInt16BE(5, 0x1b4ac + 0x18 * id + 0x10); return { changed: true }; });
  const done = sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, BAYLEEF));
  assert.equal(done.entry, 0x100);
  assert.ok(fs.existsSync(path.join(dir, 'pokemon_colosseum.shadows')));
  const copy = sp.cardCopies(dir, 'colosseum').copies[0].ctx;
  assert.equal(copy.sideMissing, false);
  assert.equal(copy.side.length, 0x10);
  assert.deepEqual([copy.side[0], copy.side[1], copy.side.readUInt16BE(4), copy.side.readUInt16BE(6)], [0x0b, 2, 153, 20]);
  const save = sp.readCard(dir, 'colosseum');
  assert.deepEqual([save.party[1].shadowId, save.party[1].traded, save.party[1].storyId], [0x100, true, 2]);
  const out = sp.editCard(dir, 'colosseum', ctx => sp.takeFrom(ctx, save.party[1], save.party[1]));
  assert.equal(out.bytes.readUInt16BE(0xd8), 2);
  assert.equal(sp.cardCopies(dir, 'colosseum').copies[0].ctx.side.length, 0, 'none in use: the save names none');
});

test('Colosseum: boxes 4 to 10 are edited in the .boxes file, named by a new stamp', t => {
  const dir = folder(t);
  const extra = Buffer.alloc(7 * 0x24a4);
  MAKUHITA.copy(extra, 2 * 0x24a4 + 0x14 + 7 * 0x138);   // box 6, slot 8
  colosseumCard(dir, [{ party: [UMBREON] }], extra);   // as a build with 10 boxes leaves it: no boxes 11 to 32
  let save = sp.readCard(dir, 'colosseum');
  assert.equal(save.boxes.length, 32, 'boxes 11 to 32 are there, empty, as the game shows them');
  assert.equal(save.boxes[5].pokemon[7].nickname, 'MAKUHITA');
  assert.deepEqual([save.boxes[10].name, save.boxes[31].name], ['BOX11', 'BOX32']);
  assert.ok(save.boxes.slice(10).every(box => box.pokemon.length === 30 && box.pokemon.every(p => p === null)));
  const done = sp.editCard(dir, 'colosseum', ctx => sp.takeFrom(ctx, { species: 296, rnd: 0x1234, trainer: OT }, { area: 'box', box: 5, slot: 7 }));
  assert.deepEqual([done.area, done.box, done.slot], ['box', 5, 7]);
  save = sp.readCard(dir, 'colosseum');
  assert.equal(save.boxes.length, 32, 'the new stamp names boxes the file has');
  assert.equal(save.boxes[5].pokemon[7], null);
  const newest = gciSave.newestPlain(fs.readFileSync(path.join(dir, 'pokemon_colosseum.dat'))).plain;
  assert.equal(pcBoxes.extraBoxPokemon(dir, newest), 0);
  assert.equal(pcBoxes.stampedHash(newest, pcBoxes.BANKS.colosseum[1]), null, 'boxes 11 to 32 untouched: no stamp for them');
  assert.ok(!fs.existsSync(path.join(dir, 'pokemon_colosseum.boxes2')));
});

test('Colosseum: a Pokémon given with boxes 1 to 10 full goes to box 11, kept in .boxes2 beside the 10-box file', t => {
  const dir = folder(t);
  const extra = Buffer.alloc(7 * 0x24a4);
  const boxes = {};
  for (let box = 0; box < 3; box++) for (let slot = 0; slot < 30; slot++) boxes[`${box}:${slot}`] = colosseumPokemon({ species: 10, rnd: 0x1000 + box * 30 + slot });
  for (let box = 0; box < 7; box++) for (let slot = 0; slot < 30; slot++)
    colosseumPokemon({ species: 13, rnd: 0x2000 + box * 30 + slot }).copy(extra, box * 0x24a4 + 0x14 + slot * 0x138);
  colosseumCard(dir, [{ party: [UMBREON, ESPEON, ESPEON, ESPEON, ESPEON, ESPEON], boxes }], extra);
  const tenBox = fs.readFileSync(path.join(dir, 'pokemon_colosseum.boxes'));
  const done = sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, colosseumPokemon({ species: 25, rnd: 0x77, nickname: 'PIKACHU' })));
  assert.deepEqual([done.area, done.box, done.slot], ['box', 10, 0]);
  const newest = gciSave.newestPlain(fs.readFileSync(path.join(dir, 'pokemon_colosseum.dat'))).plain;
  const second = pcBoxes.BANKS.colosseum[1];
  const data = pcBoxes.boxesFor(dir, pcBoxes.stampedHash(newest, second), second);
  assert.equal(data.length, 22 * 0x24a4);
  assert.equal(data.readUInt16BE(0x14), 25, 'box 11, slot 1');
  assert.equal(String.fromCharCode(...[0, 2, 4, 6, 8].map(i => data.readUInt16BE(i))), 'BOX11');
  assert.deepEqual(fs.readFileSync(path.join(dir, 'pokemon_colosseum.boxes')), tenBox, 'boxes 4 to 10 unchanged, as builds with 10 boxes read them');
  assert.notEqual(pcBoxes.stampedHash(newest), null, 'their stamp kept');
  assert.equal(pcBoxes.extraBoxPokemon(dir, newest), 7 * 30 + 1);
  const save = sp.readCard(dir, 'colosseum');
  assert.equal(save.boxes[10].pokemon[0].nickname, 'PIKACHU');
  // taking it back out edits only the second bank
  sp.editCard(dir, 'colosseum', ctx => sp.takeFrom(ctx, { species: 25, rnd: 0x77, trainer: OT }, { area: 'box', box: 10, slot: 0 }));
  assert.equal(sp.readCard(dir, 'colosseum').boxes[10].pokemon[0], null);
  assert.deepEqual(fs.readFileSync(path.join(dir, 'pokemon_colosseum.boxes')), tenBox);
});

test('a save takes every story id while it has an entry free', t => {
  const dir = folder(t);
  colosseumCard(dir, [{ party: [UMBREON, MAKUHITA], flags: { purified: [3] } }]);
  const { ctx } = sp.cardCopies(dir, 'colosseum').copies[0];
  const accepts = sp.shadowAccepts(sp.model(ctx), ctx);
  assert.equal(accepts.length, 48);
  assert.ok(accepts.includes(1) && accepts.includes(3), 'held or purified: a received one has its own entry');
  assert.ok(!accepts.includes(0x30), 'only story ids travel');
});

// ---- XD ----

const XD_OT = 0xd183a6d5;
function xdPokemon({ species, rnd = 7, trainer = XD_OT, nickname = 'EEVEE', hp = 30, shadowId = 0, friendship = 70 }) {
  const p = Buffer.alloc(0xc4);
  p.writeUInt16BE(species, 0); p.writeUInt16BE(hp, 4); p.writeUInt16BE(friendship, 6); p[0x11] = 10; p.writeUInt32BE(trainer, 0x24); p.writeUInt32BE(rnd, 0x28);
  utf16(p, 0x4e, nickname); p.writeUInt16BE(hp, 0x90); p.writeUInt16BE(shadowId, 0xba);
  return p;
}
const SECTIONS = { hero: 0x5000, pcBox: 0x6000, darkPokemon: 0x100, dayCare: 0x12000, chamber: 0x13000, reserve1: 0x14000 };
function xdCard(dir, { party = [], boxes = {}, records = {}, extra = null }) {
  const plain = Buffer.alloc(xdSave.PACK_SIZE);
  [0x1234, 0xbeef, 0x42, 0xf00d].forEach((key, i) => plain.writeUInt16BE(key, i * 2));
  const place = (table, at) => { plain.writeUInt16BE(at & 0xffff, table); plain.writeUInt16BE(at >>> 16, table + 2); };
  place(0x3c, SECTIONS.hero); place(0x40, SECTIONS.pcBox); place(0x54, SECTIONS.darkPokemon); place(0x48, SECTIONS.dayCare); place(0x70, SECTIONS.chamber); place(0x60, SECTIONS.reserve1);
  const at = s => xdSave.BODY + SECTIONS[s];
  utf16(plain, at('hero'), 'MICHAEL');
  plain.writeUInt32BE(XD_OT, at('hero') + 0x2c);
  plain.writeUInt32BE(5, at('hero') + 0x938);
  party.forEach((p, i) => p.copy(plain, at('hero') + 0x30 + i * 0xc4));
  for (let box = 0; box < 8; box++) utf16(plain, at('pcBox') + box * 0x170c, `BOX ${box + 1}`);
  for (const [where, p] of Object.entries(boxes)) { const [box, slot] = where.split(':').map(Number); p.copy(plain, at('pcBox') + box * 0x170c + 0x14 + slot * 0xc4); }
  for (const [n, r] of Object.entries(records)) {
    const rec = at('darkPokemon') + Number(n) * 0x48;
    plain.writeUInt32BE(((r.status << 29) | ((r.where || 0) << 15)) >>> 0, rec);
    plain.writeInt32BE(r.heart ?? 0, rec + 0x24);
    plain.writeUInt16BE(r.species ?? 0, rec + 0x1a);
    plain.writeUInt16BE(Number(n), rec + 0x3e);
    plain[rec + 0x13] = r.index ?? 0;
  }
  const bank = pcBoxes.BANKS.xd[0];
  if (extra) pcBoxes.writeStamp(plain, pcBoxes.fnv64(extra), bank);
  const card = Buffer.alloc(43 * 0x2000);
  for (const [i, start] of xdSave.SLOTS.entries()) {
    card[start] = 1; card[start + 1] = 1; card[start + 2] = 1;
    card.writeInt32BE(10 - i, start + 4);
    xdSave.encipher(plain).copy(card, start + xdSave.PACK);
  }
  fs.writeFileSync(path.join(dir, 'PokemonXD.dat'), card);
  if (extra) pcBoxes.writeEntries(dir, [{ hash: pcBoxes.fnv64(extra), data: extra }], [], bank);
}

// XD's boxes 9 to 32 as host/xd/pcboxes.c keeps them, with these Pokémon in them ({ 'box:slot': pokemon }, box from 8)
function xdExtra(pokemon = {}) {
  const extra = pcBoxes.emptyBank(pcBoxes.BANKS.xd[0]);
  for (const [where, p] of Object.entries(pokemon)) { const [box, slot] = where.split(':').map(Number); p.copy(extra, (box - 8) * 0x170c + 0x14 + slot * 0xc4); }
  return extra;
}

const EEVEE = xdPokemon({ species: 133 });
const TEDDIURSA = xdPokemon({ species: 216, rnd: 0x77, nickname: 'TEDDIURSA', shadowId: 1 });

test('the Pokémon page reuses both games independently and refreshes on saves, restores and side file changes', t => {
  const dir = folder(t), xd = folder(t), read = sp.createCardReader();
  assert.equal(read(dir, 'colosseum'), null);
  colosseumCard(dir, [{ party: [UMBREON] }]);
  xdCard(xd, { party: [EEVEE] });
  const first = read(dir, 'colosseum'), other = read(xd, 'xd');
  assert.equal(read(dir, 'colosseum'), first);
  assert.equal(read(xd, 'xd'), other);

  const file = path.join(dir, sp.COLOSSEUM.file);
  colosseumCard(dir, [{ party: [ESPEON] }]);
  fs.utimesSync(file, 200, 200);
  const restored = read(dir, 'colosseum');
  assert.equal(restored.party[0].species, 196, 'older timestamp and same save count');
  colosseumCard(dir, [{ party: [MAKUHITA] }]);
  fs.utimesSync(file, 300, 300);
  const updated = read(dir, 'colosseum');
  assert.equal(updated.party[0].species, 296);
  assert.equal(read(xd, 'xd'), other);
  fs.writeFileSync(path.join(dir, pcBoxes.FILE), '');
  assert.notEqual(read(dir, 'colosseum'), updated);
  fs.writeFileSync(path.join(xd, 'PokemonXD.shadows'), '');
  assert.notEqual(read(xd, 'xd'), other);
  for (const [game, folder] of [['colosseum', dir], ['xd', xd]]) {
    for (const bank of pcBoxes.BANKS[game]) {
      const before = read(folder, game);
      fs.writeFileSync(path.join(folder, bank.file), 'changed');
      assert.notEqual(read(folder, game), before);
    }
  }
  fs.unlinkSync(file);
  assert.equal(read(dir, 'colosseum'), null);
});

test('reads an XD save, its Shadow records and the rule for what it takes', t => {
  const dir = folder(t);
  xdCard(dir, { party: [EEVEE, TEDDIURSA], boxes: { '2:3': xdPokemon({ species: 25, rnd: 3, nickname: 'PIKACHU', friendship: 230 }) },
    records: { 1: { status: 3, where: 1, heart: 1200, species: 216 }, 2: { status: 2, species: 217 }, 3: { status: 3, where: 5 }, 4: { status: 4 }, 5: { status: 1 } } });
  const save = sp.readCard(dir, 'xd');
  assert.equal(save.trainer, 'MICHAEL');
  assert.equal(save.boxes.length, 8);
  assert.equal(save.boxes[2].pokemon[3].nickname, 'PIKACHU');
  assert.deepEqual([save.party[0].friendship, save.boxes[2].pokemon[3].friendship], [70, 230]);
  assert.equal(save.party[1].shadow, true);
  assert.equal(save.party[1].heart, 1200);
  assert.equal(sp.offerProblem(save, save.party[1]), null);
  assert.equal(sp.shadowAccepts(save).length, 82, 'every story id but XD-001');
  assert.ok(!sp.shadowAccepts(save).includes(73));
});

test('XD: a trade out marks the record traded away; one in gets an entry with a merged record', t => {
  const dir = folder(t);
  xdCard(dir, { party: [EEVEE, TEDDIURSA], records: { 1: { status: 3, where: 1, heart: 1200, species: 216 }, 2: { status: 2, species: 217, index: 9 } } });
  const out = sp.editCard(dir, 'xd', ctx => sp.takeFrom(ctx, { species: 216, rnd: 0x77, trainer: XD_OT }, { area: 'party', box: 0, slot: 1 }));
  assert.equal(out.record.readInt32BE(0x24), 1200);
  assert.equal(out.entry, null, 'a story Shadow: sent as it is');
  let save = sp.readCard(dir, 'xd');
  assert.deepEqual(save.party.filter(Boolean).map(p => p.nickname), ['EEVEE']);
  assert.deepEqual(save.shadows[1], { status: 3, where: 5, species: 216 });
  // another player's Ursaring (story id 2) arrives, with their record
  const theirs = xdPokemon({ species: 217, rnd: 0x88, trainer: 0x4444, nickname: 'URSARING', shadowId: 2 });
  const record = Buffer.alloc(0x48); record.writeUInt32BE((3 << 29 | 1 << 22 | 4 << 15) >>> 0, 0); record.writeInt32BE(777, 0x24); record[0x40] = 3; record.writeUInt16BE(2, 0x3e);
  const into = sp.editCard(dir, 'xd', ctx => sp.giveTo(ctx, theirs, record));
  assert.deepEqual([into.area, into.slot, into.entry], ['party', 1, 0x54]);
  save = sp.readCard(dir, 'xd');
  assert.deepEqual([save.party[1].nickname, save.party[1].shadowId, save.party[1].shadow, save.party[1].storyId], ['URSARING', 0x54, true, 2]);
  assert.equal(save.party[1].heart, 777, 'their heart gauge');
  assert.deepEqual(save.shadows[2], { status: 2, where: 0, species: 217 }, 'the story id\'s own record untouched');
  const { copies } = sp.cardCopies(dir, 'xd');
  const rec = copies[0].ctx.plain.subarray(xdSave.BODY + SECTIONS.darkPokemon + 0x54 * 0x48);
  assert.equal(rec[0] >> 5, 3, 'snagged');
  assert.equal((rec.readUInt32BE(0) >>> 15) & 7, 1, 'in the party');
  assert.deepEqual([rec.readUInt16BE(0x3e), rec.readUInt16BE(0x1a), rec[0x43]], [0x54, 217, 2]);
  assert.equal(rec[0x40], 3, 'Hyper chance pattern');
  assert.ok(rec.readUInt32BE(0) & (1 << 22), 'Hyper Mode kept');
  assert.equal(copies.length, 2, 'both copies changed and valid');
  // and out again: as story id 2, its record traded away; the entry is clear
  const back = sp.editCard(dir, 'xd', ctx => sp.takeFrom(ctx, save.party[1], save.party[1]));
  assert.deepEqual([back.entry, back.bytes.readUInt16BE(0xba), back.record.readUInt16BE(0x3e), back.record[0x43], (back.record.readUInt32BE(0) >>> 15) & 7], [0x54, 2, 2, 0, 5]);
  const cleared = sp.cardCopies(dir, 'xd').copies[0].ctx.plain.subarray(xdSave.BODY + SECTIONS.darkPokemon + 0x54 * 0x48);
  assert.deepEqual([cleared[0], cleared.readUInt16BE(0x1a), cleared.readUInt16BE(0x3e)], [0, 0x118, 0x54]);
});

test('a cancelled trade\'s own story Shadow goes back as it was, never onto an entry', t => {
  const dir = folder(t);
  xdCard(dir, { party: [EEVEE, TEDDIURSA], records: { 1: { status: 3, where: 1, heart: 1200, species: 216 } } });
  const out = sp.editCard(dir, 'xd', ctx => sp.takeFrom(ctx, { species: 216, rnd: 0x77, trainer: XD_OT }, { area: 'party', box: 0, slot: 1 }));
  sp.editCard(dir, 'xd', ctx => sp.restoreTo(ctx, out.bytes));
  const save = sp.readCard(dir, 'xd');
  assert.deepEqual([save.party[1].shadowId, save.party[1].traded || false, save.party[1].heart], [1, false, 1200]);
  assert.deepEqual(save.shadows[1], { status: 3, where: 1, species: 216 });
});

test('the real saves, when they are here, read and edit back cleanly', t => {
  const fixture = '/mnt/10tbhdd/colosseum-port/xd-port-work/fixtures/story-7';
  if (!fs.existsSync(path.join(fixture, 'PokemonXD.dat'))) return t.skip('no fixture');
  const dir = folder(t);
  fs.copyFileSync(path.join(fixture, 'PokemonXD.dat'), path.join(dir, 'PokemonXD.dat'));
  const before = sp.readCard(dir, 'xd');
  const teddiursa = before.party.find(p => p?.shadow);
  assert.ok(teddiursa);
  const out = sp.editCard(dir, 'xd', ctx => sp.takeFrom(ctx, teddiursa, teddiursa));
  sp.editCard(dir, 'xd', ctx => sp.giveTo(ctx, out.bytes, out.record));
  const after = sp.readCard(dir, 'xd');
  assert.deepEqual(after.party.map(p => p?.key ?? null), before.party.map(p => p?.key ?? null));
  assert.equal(after.party.find(p => p?.shadow).heart, teddiursa.heart);
});

test('the game\'s own saves with 100 traded-in Shadows, when they are here: one more goes to the next free entry', t => {
  const root = '/mnt/10tbhdd/colosseum-port/shadowtrade-work/fixtures';
  for (const [name, game, file] of [['colosseum-100', 'colosseum', 'pokemon_colosseum'], ['xd-100', 'xd', 'PokemonXD']]) {
    if (!fs.existsSync(path.join(root, name, `${file}.dat`))) { t.diagnostic(`no ${name}`); continue; }
    const dir = folder(t);
    for (const each of fs.readdirSync(path.join(root, name))) fs.copyFileSync(path.join(root, name, each), path.join(dir, each));
    const before = sp.cardCopies(dir, game).copies[0].ctx;
    assert.equal(before.sideMissing, false, `${name}: the file beside the save is the save's`);
    const traded = sp.allPokemon(sp.model(before)).filter(p => p.traded);
    assert.ok(traded.length >= 100);
    const last = Math.max(...traded.map(p => p.shadowId));
    // a copy of one of them, as another player would send it: its story id, another personality
    const sample = traded[0], found = sp.findPokemon(before, sample);
    const record = game === 'xd' ? before.plain.subarray(before.sections.darkPokemon + sample.shadowId * 0x48, before.sections.darkPokemon + sample.shadowId * 0x48 + 0x48) : null;
    const out = sp.outgoing(before, found.bytes, record);
    out.bytes.writeUInt32BE(0x0badf00d, game === 'xd' ? 0x28 : 0x04);
    // the one on the highest entry leaves (and frees its entry, and a slot)
    sp.editCard(dir, game, ctx => { const victim = sp.allPokemon(sp.model(ctx)).find(p => p.traded && p.shadowId === last); return victim ? sp.takeFrom(ctx, victim, victim) : null; });
    const done = sp.editCard(dir, game, ctx => sp.giveTo(ctx, out.bytes, out.record));
    assert.equal(done.entry, last, `${name}: the entry just freed is the lowest free one`);
    const after = sp.cardCopies(dir, game).copies[0].ctx;
    assert.equal(after.sideMissing, false);
    assert.equal(sp.allPokemon(sp.model(after)).filter(p => p.traded).length, traded.length, 'one out, one in');
  }
});

// A form with stats of its own (src/form-rows.js): read as its row from either way a card keeps it, written as its base
// species and form
const withForm = (bytes, game, form) => { const at = game === 'xd' ? 0xc1 : 0x135; const out = Buffer.from(bytes); out[at] = 0x46; out[at + 1] = 0x56; out[at + 2] = form; return out; };
const colosseumBytes = (dir, copy = 0) => {
  const data = fs.readFileSync(path.join(dir, 'pokemon_colosseum.dat'));
  return gciSave.unscramble(data.subarray(gciSave.SLOT_START + copy * gciSave.SLOT_SIZE, gciSave.SLOT_START + (copy + 1) * gciSave.SLOT_SIZE));
};

test('Colosseum: a form reads as its row however the card keeps it, and is written as its base and form', t => {
  const dir = folder(t);
  const extra = Buffer.alloc(7 * 0x24a4);
  colosseumPokemon({ species: 748, rnd: 0x51, nickname: 'DEOXYS' }).copy(extra, 0x14);   // box 4: Deoxys-Attack as an old save keeps it
  const rotomHeat = withForm(colosseumPokemon({ species: 505, rnd: 0x52, nickname: 'ROTOM' }), 'colosseum', 1);   // kept as Rotom, form 1
  const oldKyurem = colosseumPokemon({ species: 764, rnd: 0x53, nickname: 'KYUREM' });   // Kyurem-Black as its row
  colosseumCard(dir, [{ party: [UMBREON, rotomHeat, oldKyurem] }], extra);
  let save = sp.readCard(dir, 'colosseum');
  assert.deepEqual(save.party.slice(0, 3).map(p => p.species), [197, 753, 764]);
  assert.equal(save.boxes[3].pokemon[0].species, 748);
  // any edit writes the copy back with every form kept as its base and form
  sp.editCard(dir, 'colosseum', ctx => sp.giveTo(ctx, colosseumPokemon({ species: 25, rnd: 0x54, nickname: 'PIKACHU' })));
  const plain = colosseumBytes(dir);
  const at = slot => 0xa8 + slot * 0x138;
  assert.deepEqual([plain.readUInt16BE(at(1)), ...plain.subarray(at(1) + 0x135, at(1) + 0x138)], [505, 0x46, 0x56, 1]);
  assert.deepEqual([plain.readUInt16BE(at(2)), ...plain.subarray(at(2) + 0x135, at(2) + 0x138)], [672, 0x46, 0x56, 2]);
  save = sp.readCard(dir, 'colosseum');
  assert.deepEqual(save.party.slice(0, 4).map(p => p.species), [197, 753, 764, 25]);
  assert.equal(save.boxes[3].pokemon[0].species, 748, 'boxes 4 to 32 as they were (no change there)');
  // boxes changed: written the new way too
  sp.editCard(dir, 'colosseum', ctx => sp.takeFrom(ctx, { species: 25, rnd: 0x54, trainer: OT }, { area: 'party', box: 0, slot: 3 }) && sp.giveTo(ctx, colosseumPokemon({ species: 25, rnd: 0x55, nickname: 'PIKA' })));
  const newest = gciSave.newestPlain(fs.readFileSync(path.join(dir, 'pokemon_colosseum.dat'))).plain;
  const boxes = pcBoxes.boxesFor(dir, pcBoxes.stampedHash(newest));
  assert.equal(boxes.readUInt16BE(0x14), 748, 'unchanged boxes keep their entry');
});

test('XD: a form reads as its row however the card keeps it, and is written as its base and form', t => {
  const dir = folder(t);
  const rotomHeat = withForm(xdPokemon({ species: 507, rnd: 0x61, nickname: 'ROTOM' }), 'xd', 1);   // XD's Rotom (2 past Colosseum's), form 1
  const oldShaymin = xdPokemon({ species: 761, rnd: 0x62, nickname: 'SHAYMIN' });   // Shaymin-Sky as its row (759 + 2)
  xdCard(dir, { party: [EEVEE, rotomHeat], boxes: { '0:0': oldShaymin } });
  let save = sp.readCard(dir, 'xd');
  assert.deepEqual(save.party.map(p => p?.species).slice(0, 2), [133, 755]);
  assert.equal(save.boxes[0].pokemon[0].species, 761);
  sp.editCard(dir, 'xd', ctx => { xdPokemon({ species: 25, rnd: 0x63, nickname: 'PIKACHU' }).copy(ctx.plain, ctx.sections.hero + 0x30 + 2 * 0xc4); return { changed: true }; });
  const { copies } = sp.cardCopies(dir, 'xd');
  assert.deepEqual(copies[0].ctx.plain.readUInt16BE(xdSave.BODY + SECTIONS.pcBox + 0x14), 761, 'the launcher reads its row');
  const data = fs.readFileSync(path.join(dir, 'PokemonXD.dat'));
  const best = xdSave.SLOTS.reduce((a, b) => (data.readInt32BE(b + 4) > data.readInt32BE(a + 4) ? b : a));
  const { plain } = xdSave.decipher(data.subarray(best + xdSave.PACK, best + xdSave.SLOT_SIZE));
  const box = xdSave.BODY + SECTIONS.pcBox + 0x14, party1 = xdSave.BODY + SECTIONS.hero + 0x30 + 0xc4;
  assert.deepEqual([plain.readUInt16BE(box), ...plain.subarray(box + 0xc1, box + 0xc4)], [520, 0x46, 0x56, 1], 'Shaymin (492 + 26 + 2), Sky Forme');
  assert.deepEqual([plain.readUInt16BE(party1), ...plain.subarray(party1 + 0xc1, party1 + 0xc4)], [507, 0x46, 0x56, 1]);
  save = sp.readCard(dir, 'xd');
  assert.deepEqual(save.party.map(p => p?.species).slice(0, 3), [133, 755, 25]);
});

test('XD: boxes 9 to 32 are read from PokemonXD.boxes, and a Pokémon given with boxes 1 to 8 full goes to box 9', t => {
  const dir = folder(t);
  const boxes = {};
  for (let box = 0; box < 8; box++) for (let slot = 0; slot < 30; slot++) boxes[`${box}:${slot}`] = xdPokemon({ species: 10, rnd: 0x1000 + box * 30 + slot });
  xdCard(dir, { party: [EEVEE, EEVEE, EEVEE, EEVEE, EEVEE, EEVEE], boxes, extra: xdExtra({ '31:29': xdPokemon({ species: 25, rnd: 0x31, nickname: 'PIKACHU' }) }) });
  let save = sp.readCard(dir, 'xd');
  assert.equal(save.boxes.length, 32);
  assert.deepEqual([save.boxes[8].name, save.boxes[31].name], ['BOX 9', 'BOX 32']);
  assert.equal(save.boxes[31].pokemon[29].nickname, 'PIKACHU');
  const plain = xdSave.newestPack(fs.readFileSync(path.join(dir, 'PokemonXD.dat'))).plain;
  const stamp = xdSave.stampAt(plain) + 0x60;
  plain[stamp + 20] = 31;   // the box last looked at, which the game keeps in its stamp (its check covers it)
  plain.writeUInt32BE(pcBoxes.fnv32(plain.subarray(stamp, stamp + 28)), stamp + 28);
  fs.writeFileSync(path.join(dir, 'PokemonXD.dat'), (() => {   // (that byte, in the card)
    const card = fs.readFileSync(path.join(dir, 'PokemonXD.dat'));
    for (const start of xdSave.SLOTS) xdSave.encipher(plain).copy(card, start + xdSave.PACK);
    return card;
  })());
  // a Shadowtrade arrival (another player's Ursaring, story id 2) goes to the first box with room: box 9
  const theirs = xdPokemon({ species: 217, rnd: 0x88, trainer: 0x4444, nickname: 'URSARING', shadowId: 2 });
  const record = Buffer.alloc(0x48); record.writeUInt32BE((3 << 29 | 1 << 22 | 4 << 15) >>> 0, 0); record.writeInt32BE(777, 0x24); record[0x40] = 3; record.writeUInt16BE(2, 0x3e);
  const done = sp.editCard(dir, 'xd', ctx => sp.giveTo(ctx, theirs, record));
  assert.ok(!done.refused, JSON.stringify(done));
  assert.deepEqual([done.area, done.box, done.slot], ['box', 8, 0]);
  save = sp.readCard(dir, 'xd');
  assert.equal(save.boxes[8].pokemon[0].nickname, 'URSARING');
  const rec = sp.cardCopies(dir, 'xd').copies[0].ctx.plain.subarray(xdSave.BODY + SECTIONS.darkPokemon + done.entry * 0x48);
  assert.deepEqual([(rec.readUInt32BE(0) >>> 15) & 7, rec[0x11]], [2, 8], 'its record: in box 9');
  assert.equal(save.boxes[31].pokemon[29].nickname, 'PIKACHU');
  const after = xdSave.newestPack(fs.readFileSync(path.join(dir, 'PokemonXD.dat'))).plain;
  assert.equal(pcBoxes.extraBoxPokemon(dir, after, 'xd'), 2);
  assert.equal(after.readUInt32BE(xdSave.stampAt(after) + 0x60 + 4), 2 << 16 | 24);
  assert.equal(after[xdSave.stampAt(after) + 0x60 + 20], 31, 'the box last looked at is kept');
  // a save from before (no stamp) has only the original game's 8
  const plainDir = folder(t);
  xdCard(plainDir, { party: [EEVEE] });
  assert.equal(sp.readCard(plainDir, 'xd').boxes.length, 8);
});
