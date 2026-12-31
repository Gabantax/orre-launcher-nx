'use strict';

// The Story editor: the Pokémon every trainer of the story battles with, and what each shop sells, changed by the
// player and played in either game. Everything is read from the player's own disc: the trainers and their Pokémon,
// the shops' lists, and the names of species, moves and items. The player keeps sets of edits (versions), picks the
// one to play with, and shares them as files. The game takes the chosen set as a file of rows to write (the port's
// host/storyedits.c, COLO_STORY_EDITS): this works out every byte of them from the disc, so the game only puts each
// where it goes.
//
// Colosseum: common_rel's tables. A trainer is a 0x34-byte row (byte 3 its class, +4 its first Pokémon, +8 its name);
// its team is the six rows of the trainers' Pokémon from its first (0x50 bytes each; species 0 is an empty place).
// XD: the decks (deck_archive.fsys). A trainer is a DTNR row (0x38 bytes) whose six Pokémon are DPKM rows of its deck,
// or Shadow ids (a bit each at +4) whose DDPK row (DeckData_DarkPokemon) names the story's DPKM row they battle with.
// A Shadow Pokémon is one Pokémon wherever it is met (each rematch until it's snagged), so it's edited once, by its
// Shadow id. The shops (both games) are the pocket_menu rel's: a 4-byte row each (messages, kind, where its list
// starts) and the lists, item ids each ended by a 0. A shop sells the disc's items and the later generations' (main.js
// storyLaterLists: the game has rows for them under their rules), each at its own price in Poké Dollars and in Poké
// Coupons (its item row's +6 and +8): a version may give an item other prices, which are its prices in every shop.
const { Disc } = require('./disc');
const fsys = require('./fsys');
const pokedex = require('./pokedex');
const xdDisc = require('./xd-disc');

const FORMAT = 'orre-story-edits';
const FORMAT_VERSION = 1;
const TEAM = 6;
const MAX_LEVEL = 100;
const MAX_SHOP_ITEMS = 100;
const MAX_PRICE = 0xffff;   // (an item row's u16)
const MAX_VERSIONS = 50;
const NAME_LENGTH = 40;
const STATS = ['HP', 'Attack', 'Defense', 'Sp. Atk', 'Sp. Def', 'Speed'];
const NATURES = ['Hardy', 'Lonely', 'Brave', 'Adamant', 'Naughty', 'Bold', 'Docile', 'Relaxed', 'Impish', 'Lax', 'Timid', 'Hasty',
  'Serious', 'Jolly', 'Naive', 'Modest', 'Mild', 'Quiet', 'Bashful', 'Rash', 'Calm', 'Gentle', 'Sassy', 'Careful', 'Quirky'];
// The game's permanent TM51–184 assignments (host/tm_items.inc), in National move
// numbers. The Bag IDs start at 1200 in both games, independent of the eight HM slots.
const CORNER_MOVES = [
  355, 411, 412, 206, 362, 374, 451, 203, 406, 409, 261, 318, 373, 153, 421, 371,
  278, 416, 397, 148, 444, 419, 86, 360, 14, 446, 244, 445, 399, 157, 404, 214,
  363, 398, 138, 447, 207, 365, 369, 164, 430, 433, 468, 473, 474, 477, 479, 482,
  488, 490, 496, 497, 502, 503, 507, 510, 511, 512, 514, 521, 522, 523, 524, 525,
  526, 528, 249, 555, 611, 267, 612, 605, 590, 141, 693, 684, 694, 19, 57, 127,
  29, 270, 100, 69, 492, 9, 161, 7, 8, 200, 120, 583, 276, 72, 6, 529,
  224, 5, 13, 18, 25, 32, 34, 36, 38, 61, 55, 66, 68, 99, 82, 90,
  102, 117, 118, 121, 129, 130, 135, 143, 149, 223, 174, 205, 192, 230, 173, 196,
  225, 189, 111, 197, 210, 171
];
function cornerItems(data, laterMoves, supported) {
  const moves = new Map([...data.moves, ...laterMoves].map(move => [move.id, move]));
  const first = data.items.find(item => item.id === 289);
  const machines = CORNER_MOVES.map((national, i) => {
    const id = national < 355 ? national : national + (data.game === 'xd' ? 20 : 3);
    const move = moves.get(id);
    return { id: 1200 + i, name: `TM${51 + i}${move ? ' · ' + move.name : ''}`, group: 'machines', bagOnly: true,
      price: first?.price ?? 3000, coupons: first?.coupons ?? 0, available: supported && Boolean(move) && move.available !== false };
  });
  // Bag item IDs differ from the ball byte stored on a caught Pokémon.
  const balls = require('./balls').BALLS.slice(12, 16).map(({ name }, i) => ({
    id: 900 + i, name, group: 'balls', bagOnly: true, price: i === 1 ? 300 : 1000, coupons: 0, available: supported
  }));
  return [...machines, ...balls];
}
const GENDERS = ['Male', 'Female', 'Genderless'];
const RANDOM = 0xff;

// ---- Colosseum (GC6E01) ----
const COLO = {
  species: { offset: 0x121a04, count: 413, size: 0x11c },
  moves: { offset: 0x11c7c4, size: 0x38, last: 0x164 },
  trainers: { offset: 0x91684, count: 820, size: 0x34 },
  rows: { offset: 0x9e5dc, count: 5510, size: 0x50 },
  classes: { offset: 0x8f724, count: 41, size: 12 },
  // main.dol: the item rows by a slot that a table of item ids gives
  items: { rows: 0x80363ce8, size: 0x28, slots: 0x803681e8, count: 0x224 },
  // the pocket_menu rel (module 2): its .data (section 3), the shops' rows and their lists in it
  shops: { rows: 0x1d8, count: 14, lists: 0xe4 }
};
// A Colosseum Pokémon row
const CR = { ability: 0x00, gender: 0x01, nature: 0x02, shadow: 0x03, level: 0x04, species: 0x0a, ball: 0x0d, item: 0x12, name: 0x14,
  ivs: 0x1c, evs: 0x22, moves: 0x36, moveStep: 8 };
// What each Colosseum shop is (its row's index), and where: the floors whose scripts open it (std 25, menuShopOpen)
// (Outskirt Stand's three are its stock as the story goes on; nothing on the disc opens shop 9, a list of TMs)
const COLO_SHOPS = [
  'Outskirt Stand (start)', 'Outskirt Stand (later)', 'Outskirt Stand (end)', 'Phenac City Poké Mart', 'Phenac City Poké Mart (2F)',
  'Pyrite Town Poké Mart', 'Agate Village Poké Mart', 'The Under Poké Mart', 'The Under herb shop', null,
  'The Under vending machine', 'Poké Coupon exchange', 'Poké Coupon exchange (GBA link)', 'Mt. Battle Poké Coupon exchange'
];
const COLO_LOCKED_SHOPS = new Set([9]);

// ---- XD (GXXE01) ----
const XD = {
  moves: { offset: 0xa0a60, size: 0x38, last: 374 },
  // item_data_index (a u16 slot for each item id) and item_data_prime, its 0x28-byte rows
  items: { index: 0x1dd90, count: 594, rows: 0x1e234, rowCount: 444, size: 0x28 },
  shops: { rows: 0x000, count: 21, lists: 0x138 },
  decks: [
    { kind: 1, file: 'DeckData_Story.bin', label: 'Story' },
    { kind: 2, file: 'DeckData_Hundred.bin', label: 'Mt. Battle' },
    { kind: 6, file: 'DeckData_Colosseum.bin', label: 'Orre Colosseum' }
  ]
};
// An XD DPKM row, a DTNR row and a DDPK row
const XR = { species: 0x00, level: 0x02, item: 0x04, ivs: 0x08, evs: 0x0e, moves: 0x14, bits: 0x1e, random: 0x1f, hidden: 0x40 };
const XT = { size: 0x38, darkFlags: 0x04, kind: 0x05, name: 0x06, pokemon: 0x1c };
const XDD = { size: 0x18, level: 0x02, row: 0x06, moves: 0x0c };
// Shadow ids whose species the game checks, so they keep it (host/randomizer.c): XD-001 Lugia, the Togepi a script gives
const XD_FIXED_SHADOWS = { 73: 'XD-001 must stay a Lugia: the Purification Chamber only purifies it as one.', 81: 'This Togepi must stay a Togepi: a trade later in the story asks for it.' };
// Each trainer's battle model: a number on its row (+0x10, a u32 in Colosseum, a u16 in XD) into main.dol's table of
// {archive group, resource} rows, as the battle loads it (Colosseum sequence.c wazaSequenceTrainerCreate, 12-byte rows;
// XD Sequence_LoadTrainer, trainer_pkx_data's 8-byte rows). A model's archive is the pkx_ one whose header names that group.
const TRAINER_MODELS = { colosseum: { table: 0x80370840, count: 76, size: 12 }, xd: { table: 0x8040ce88, count: 68, size: 8 } };
const TRAINER_MODEL_AT = 0x10;
// What each XD shop is, from the floors whose scripts open it (script class 40, function 0x27)
const XD_SHOPS = [
  'Realgam Tower shop', 'Phenac City Poké Mart', 'Phenac City Poké Mart (2F)', 'Pyrite Town Poké Mart', 'Pyrite Town vending machine',
  'Agate Village Poké Mart', 'Gateon Port Poké Mart', 'Gateon Port herb shop', 'Outskirt Stand', 'Poké Coupon exchange (PC)',
  'Poké Coupon exchange (GBA link)', 'Poké Coupon exchange (Mt. Battle)', 'Agate Village Poké Mart (later)', 'Pyrite Town Poké Mart (later)',
  'Gateon Port Poké Mart (later)', 'Gateon Port Poké Mart (end of the story)', null, null, null, 'Agate Village Poké Mart (end of the story)',
  'Gateon Port herb shop (later)'
];
// XD's Battle CD shops (16 to 18) sell what the tower's flags expect, by place: they aren't offered
const XD_LOCKED_SHOPS = new Set([16, 17, 18]);

const hex = bytes => Buffer.from(bytes).toString('hex');
// The game's capitals as the launcher writes names: TM10, HP Up, PP Max, Poké Ball
const clean = text => pokedex.displayName(String(text || '').replace(/\s+/g, ' ').trim())
  .replace(/\b(Tm|Hm)(\d+)/g, (_, kind, n) => kind.toUpperCase() + n).replace(/\b(Hp|Pp)\b/g, word => word.toUpperCase());
const latin = text => /^[\x20-\x7eÀ-ſ]+$/.test(text || '');

// A trainer whose name is the player's own (a message of only control code 0x2B, which the game fills in): Colosseum's
// Fein, who poses as the player at Outskirt Stand after the story ("My name is FEIN! I am the master of disguise!").
// The editor names him as he names himself; without it he had no name and was left out.
const PLAYER_NAMED = 'Fein';
function playerNamed(data, key) {
  for (const table of pokedex.MESSAGES) {
    const count = data.readUInt16BE(table + 4);
    for (let i = 0; i < count; i++) {
      if (data.readUInt32BE(table + 0x10 + i * 8) !== key) continue;
      const at = table + data.readUInt32BE(table + 0x14 + i * 8);
      return data.readUInt16BE(at) === 0xffff && data[at + 2] === 0x2b && !data.readUInt16BE(at + 3);
    }
  }
  return false;
}

// A species' level-up moves (20 rows of level, 0, move), as [level, move] pairs: what a Pokémon added to a team knows
function learnset(data, at) {
  const moves = [];
  for (let i = 0; i < 20; i++) {
    const level = data[at + i * 4], move = data.readUInt16BE(at + i * 4 + 2);
    if (level && move) moves.push([level, move]);
  }
  return moves;
}

// A species' types (two bytes; the same type twice is one) and its body sprite as a PNG data URL, or null when the
// disc has none (or this process can't make PNGs: the launcher's own can)
const typesAt = (data, at) => [...new Set([pokedex.TYPES[data[at]], pokedex.TYPES[data[at + 1]]].filter(Boolean))];
function spriteReader(disc) {
  let read = null;
  try { read = pokedex.spritesOf(disc); } catch { return () => null; }
  return (id, name) => { try { return read(id, name)?.url || null; } catch { return null; } };
}

// The disc's abilities' names, by id (message 3100 on, as a species' ability is named). Only its own 77 (Stench to
// Cacophony): the messages after them are other text (natures among them), and later abilities are named by the packs.
const DISC_ABILITIES = 77;
function abilityNames(messages) {
  const names = {};
  for (let id = 1; id <= DISC_ABILITIES; id++) { const name = messages.get(pokedex.ABILITY_MESSAGES + id); if (name) names[id] = clean(name); }
  return names;
}

function relSection(rel, index) {
  const sections = rel.readUInt32BE(0x10);
  return rel.subarray(rel.readUInt32BE(sections + index * 8) & ~1);
}

// A shop table: [{ id, kind, items }] from the pocket_menu rel's .data
function readShops(data, { rows, count, lists }, names, locked = new Set()) {
  const shops = [];
  for (let id = 0; id < count; id++) {
    const at = rows + id * 4, start = lists + data.readUInt16BE(at + 2) * 2, items = [];
    for (let p = start; p + 2 <= data.length && data.readUInt16BE(p); p += 2) items.push(data.readUInt16BE(p));
    shops.push({ id, kind: data[at + 1], items, name: names[id] || `Shop ${id}`, locked: locked.has(id) });
  }
  return shops;
}

function pocketRel(disc) {
  const entry = fsys.entries(disc.file('pocket_menu.fsys')).find(each => {
    const bytes = each.data();
    return bytes.length > 0x40 && bytes.length < 0x1000 && bytes.readUInt32BE(0x0c) === 9;
  });
  if (!entry) throw new Error('The shops on this disc aren\'t where they should be.');
  return relSection(entry.data(), 3);
}

function colosseumMember(data, row) {
  const at = COLO.rows.offset + row * COLO.rows.size;
  return colosseumRowMember(data.subarray(at, at + COLO.rows.size), row);
}
// A Colosseum Pokémon row's member (its own 0x50 bytes), or null for an empty row
function colosseumRowMember(data, row) {
  const at = 0, species = data?.length >= COLO.rows.size ? data.readUInt16BE(at + CR.species) : 0;
  if (!species) return null;
  const optional = value => value === RANDOM ? null : value;
  const ivs = Array.from({ length: 6 }, (_, i) => data[at + CR.ivs + i]);
  return {
    row, shadow: data[at + CR.shadow], species, level: data[at + CR.level], item: data.readUInt16BE(at + CR.item),
    moves: Array.from({ length: 4 }, (_, i) => data.readUInt16BE(at + CR.moves + i * CR.moveStep)),
    ability: optional(data[at + CR.ability]), nature: optional(data[at + CR.nature]), gender: optional(data[at + CR.gender]),
    ivs: ivs.every(value => value === RANDOM) ? null : ivs.map(value => Math.min(value, 31)),
    evs: Array.from({ length: 6 }, (_, i) => data.readUInt16BE(at + CR.evs + i * 2))
  };
}

// The common_rel floor_tresure_list tables start with an empty row. Only ordinary item
// boxes (kind 1, type 1) are safe to change. Some of those still hold a key item.
function fieldData(game, data, messages, dol, items) {
  const xd = game === 'xd', layout = BATTLES[game];
  const start = xd ? 0x1d0e0 : 0x11bfac, count = data.readUInt32BE(xd ? 0xa6380 : 0x14a6d0);
  const floors = new Map(), chests = [];
  for (let i = 0, n = Math.min(4096, data.readUInt32BE(layout.floorCountAt)); i < n; i++) {
    const at = layout.floors + i * layout.floorSize;
    const id = xd ? data.readUInt16BE(at + 2) : data.readUInt32BE(at + layout.floorId);
    const place = placeName(messages.get(data.readUInt32BE(at + layout.place)));
    const area = xd ? '' : COLO_AREAS[data[at + layout.area]];
    floors.set(id, [area, place !== area && place].filter(Boolean).join(' · '));
  }
  for (let id = 1; id < count && id < 128; id++) {
    const at = start + id * 28, item = data.readUInt32BE(at + 12);
    if (data[at] !== 0x24 || !data[at + 1] || !items.some(each => each.id === item && chestItem(each))) continue;
    const room = data.readUInt16BE(at + 4);
    chests.push({ id, name: floors.get(room) || `Room ${room}`, item, count: data[at + 1] });
  }
  const table = pokedex.dolOffset(dol, xd ? 0x804053a0 : 0x80368018);
  const tms = Array.from({ length: 50 }, (_, i) => ({ id: i + 1, name: `TM${String(i + 1).padStart(2, '0')}`,
    move: dol.readUInt32BE(table + i * 8 + 4) }));
  const spots = xd ? xdDisc.TABLES.spots.map(([offset, countAt, name], id) => ({ id, name,
    species: Array.from({ length: Math.min(3, data.readUInt32BE(countAt)) }, (_, k) => data.readUInt16BE(offset + k * 12 + 2)) })) : [];
  return { chests, tms, spots };
}
const chestItem = item => item && (Boolean(item.group) || [1, 2, 3, 4, 6].includes(item.kind));

function readColosseum(disc) {
  const rel = fsys.entries(disc.file('common.fsys')).find(entry => entry.name === 'common_rel');
  if (!rel) throw new Error('The game disc has no Pokémon data.');
  const data = pokedex.relData(rel.data()), messages = pokedex.readMessages(data, 200), dol = pokedex.readDol(disc);
  const species = [], sprite = spriteReader(disc);
  for (let id = 1; id < COLO.species.count; id++) {
    const at = COLO.species.offset + id * COLO.species.size, name = messages.get(data.readUInt32BE(at + 0x18));
    if (!data.readUInt16BE(at + 0x12) || !name) continue;
    const abilities = [data[at + 0x32], data[at + 0x33]].map(ability => ability ? clean(messages.get(3100 + ability)) : '');
    species.push({ id, name: clean(name), nameId: data.readUInt32BE(at + 0x18), national: data.readUInt16BE(at + 0x12), abilities, learnset: learnset(data, at + 0xba),
      types: typesAt(data, at + 0x30), sprite: sprite(data.readUInt32BE(at + 0x110)) });
  }
  if (species[0]?.name !== 'Bulbasaur') throw new Error('The Pokémon data on this disc isn\'t where it should be.');
  const moves = [];
  for (let id = 1; id <= COLO.moves.last; id++) {
    const at = COLO.moves.offset + id * COLO.moves.size, name = messages.get(data.readUInt32BE(at + 0x20));
    if (name && !/^\?+$/.test(name)) moves.push({ id, name: clean(name), type: pokedex.TYPES[data[at + 2]] || '', shadow: id > 354,
      power: data.readInt16BE(at + 0x16), target: data[at + 3] });
  }
  const rows = pokedex.dolOffset(dol, COLO.items.rows), slots = pokedex.dolOffset(dol, COLO.items.slots), items = [];
  for (let id = 1; id < COLO.items.count; id++) {
    const slot = dol.readUInt16BE(slots + id * 2);
    if (!slot) continue;
    const at = rows + slot * COLO.items.size, name = messages.get(dol.readUInt32BE(at + 0x10));
    if (name && !/^\?+$/.test(name)) items.push({ id, name: clean(name), kind: dol[at], price: dol.readUInt16BE(at + 6), coupons: dol.readUInt16BE(at + 8) });
  }
  const classes = Array.from({ length: COLO.classes.count }, (_, i) => clean(messages.get(data.readUInt32BE(COLO.classes.offset + i * COLO.classes.size + 4)) || ''));
  const trainers = [], raw = new Map();
  for (let index = 0; index < COLO.trainers.count; index++) {
    const at = COLO.trainers.offset + index * COLO.trainers.size, first = data.readUInt16BE(at + 4);
    const nameId = data.readUInt32BE(at + 8), name = playerNamed(data, nameId) ? PLAYER_NAMED : messages.get(nameId);
    if (!latin(name) || first + TEAM > COLO.rows.count) continue;
    const team = Array.from({ length: TEAM }, (_, k) => colosseumMember(data, first + k));
    if (!team.some(Boolean)) continue;
    for (let k = 0; k < TEAM; k++) raw.set(first + k, data.subarray(COLO.rows.offset + (first + k) * COLO.rows.size, COLO.rows.offset + (first + k + 1) * COLO.rows.size));
    trainers.push({ key: `t${index}`, deck: 0, index, first, className: classes[data[at + 3]] || '', name: clean(name), group: 'Story', team,
      model: data.readUInt32BE(at + TRAINER_MODEL_AT) });
  }
  // the Shadow Pokémon's rows (every row with its Shadow id), for a Shadow Pokémon met more than once
  const shadowRows = {};
  for (let row = 0; row < COLO.rows.count; row++) {
    const at = COLO.rows.offset + row * COLO.rows.size, id = data[at + CR.shadow];
    if (!id || !data.readUInt16BE(at + CR.species)) continue;
    (shadowRows[id] ||= []).push(row);
    raw.set(row, data.subarray(at, at + COLO.rows.size));
  }
  // its Pokémon as the story's trainers have it (the unused trainers at the table's start have it at Level 100)
  const storyRows = new Set(trainers.filter(trainer => trainer.index >= 10).flatMap(trainer => trainer.team.filter(Boolean).map(member => member.row)));
  const shadows = {};
  for (const [id, list] of Object.entries(shadowRows))
    shadows[id] = { id: Number(id), rows: list, member: colosseumMember(data, list.find(row => storyRows.has(row)) ?? list[0]) };
  groupColosseum(trainers);
  // trainers whose teams are the same rows (16 point at Rider Willie's two Zigzagoons): a change to one shows in each
  const byFirst = new Map();
  for (const trainer of trainers) byFirst.set(trainer.first, [...(byFirst.get(trainer.first) || []), trainer]);
  for (const trainer of trainers)
    trainer.sharedWith = byFirst.get(trainer.first).filter(other => other !== trainer).map(other => `${other.className} ${other.name}`);
  const places = placeTrainers(trainers, readBattles(data, messages, BATTLES.colosseum, new Set(trainers.map(trainer => trainer.key))), 'colosseum');
  return { ...fieldData('colosseum', data, messages, dol, items), game: 'colosseum', species, moves, items, trainers, places, shadows, abilityNames: abilityNames(messages), shops: readShops(pocketRel(disc), COLO.shops, COLO_SHOPS, COLO_LOCKED_SHOPS),
    natures: NATURES, stats: STATS, genders: GENDERS, evMax: 255, ivRandom: true, abilityRandom: true, raw };
}

// Colosseum's trainers come in runs: the story's, then Mt. Battle's areas and the Colosseums' rounds, all Level 50 or
// 100 with full teams. A group is only a guide to find a trainer by.
function groupColosseum(trainers) {
  for (const trainer of trainers) {
    const members = trainer.team.filter(Boolean), level = Math.max(...members.map(member => member.level));
    const full = members.length === TEAM && members.every(member => member.level === level);
    if (trainer.index < 10) trainer.group = 'Unused';
    else if (full && level === 100) trainer.group = 'Colosseum battles (Level 100)';
    else if (full && level === 50) trainer.group = 'Mt. Battle and Colosseum battles (Level 50)';
    else trainer.group = 'Story';
  }
}

function xdMember(rows, row, count) {
  if (!row || row >= count) return null;
  return xdRowMember(rows.subarray(row * 0x20, row * 0x20 + 0x20), row);
}
// An XD DPKM row's member (its own 0x20 bytes), or null for an empty row
function xdRowMember(rows, row) {
  const at = 0, species = rows?.length >= 0x20 ? rows.readUInt16BE(at + XR.species) : 0;
  if (!species) return null;
  const bits = rows[at + XR.bits], random = Boolean(rows[at + XR.random] & 0x80);
  return {
    row, species, level: rows[at + XR.level], item: rows.readUInt16BE(at + XR.item),
    moves: Array.from({ length: 4 }, (_, i) => rows.readUInt16BE(at + XR.moves + i * 2)),
    ability: rows[at + XR.random] & XR.hidden ? 2 : bits & 1, nature: random ? null : Math.min(bits >> 3, 24), gender: random ? null : (bits >> 1) & 3,
    ivs: random ? null : Array.from({ length: 6 }, (_, i) => Math.min(rows[at + XR.ivs + i], 31)),
    evs: Array.from({ length: 6 }, (_, i) => rows[at + XR.evs + i])
  };
}

function deckSections(entry) {
  const deck = Buffer.from(entry.data()), found = {};
  for (let at = 0x10; at + 0x10 <= deck.length;) {
    const tag = deck.toString('latin1', at, at + 4), size = deck.readUInt32BE(at + 4), count = deck.readUInt32BE(at + 8);
    if (!/^D[A-Z]{3}$/.test(tag) || size < 0x10) break;
    found[tag] = { rows: deck.subarray(at + 0x10, at + size), count };
    at += size;
  }
  return found;
}

function readXd(disc) {
  const data = xdDisc.relOf(disc), messages = pokedex.readMessages(data, 200, xdDisc.TABLES.messages);
  const { offset, countAt, size } = xdDisc.TABLES.species, speciesCount = data.readUInt32BE(countAt);
  const species = [], sprite = spriteReader(disc);
  for (let id = 1; id < speciesCount; id++) {
    const at = offset + id * size, name = messages.get(data.readUInt32BE(at + 0x18));
    if (!data.readUInt16BE(at + 0x12) || !name) continue;
    const abilities = [data[at + 0x32], data[at + 0x33]].map(ability => ability ? clean(messages.get(3100 + ability) || '') : '');
    const stem = `body${String(id).padStart(3, '0')}`;
    species.push({ id, name: clean(name), national: data.readUInt16BE(at + 0x12), abilities, learnset: learnset(data, at + 0xc4), types: typesAt(data, at + 0x30), sprite: sprite(null, stem) || sprite(null, `${stem}a`) });
  }
  if (species[0]?.name !== 'Bulbasaur') throw new Error('The Pokémon data on this disc isn\'t where it should be.');
  const moves = [];
  for (let id = 1; id <= XD.moves.last; id++) {
    const at = XD.moves.offset + id * XD.moves.size, name = messages.get(data.readUInt32BE(at + 0x20));
    if (name && !/^\?+$/.test(name)) moves.push({ id, name: clean(name), type: pokedex.TYPES[data[at + 2]] || '', shadow: id > 354,
      power: data.readInt16BE(at + 0x18), target: data[at + 3] });
  }
  const items = [];
  for (let id = 1; id < XD.items.count; id++) {
    const slot = data.readUInt16BE(XD.items.index + id * 2);
    if (!slot || slot >= XD.items.rowCount) continue;
    const at = XD.items.rows + slot * XD.items.size, name = messages.get(data.readUInt32BE(at + 0x10));
    if (name && !/^\?+$/.test(name)) items.push({ id, name: clean(name), kind: data[at], price: data.readUInt16BE(at + 6), coupons: data.readUInt16BE(at + 8) });
  }
  const files = new Map(fsys.entries(disc.file('deck_archive.fsys')).map(entry => [entry.name, entry]));
  const darkDeck = files.get('DeckData_DarkPokemon.bin') && deckSections(files.get('DeckData_DarkPokemon.bin')).DDPK;
  if (!darkDeck) throw new Error('The trainers on this disc aren\'t where they should be.');
  const trainers = [], raw = new Map(), decks = {};
  const shadows = {};
  for (const { kind, file, label } of XD.decks) {
    const sections = files.get(file) && deckSections(files.get(file));
    if (!sections?.DTNR || !sections.DPKM) continue;
    const rows = sections.DPKM.rows, count = sections.DPKM.count, users = new Map();
    decks[kind] = { kind, label, count, used: new Set([0]) };
    for (let row = 1; row < count; row++) raw.set(`${kind}:${row}`, rows.subarray(row * 0x20, row * 0x20 + 0x20));
    for (let index = 0; index < sections.DTNR.count; index++) {
      const at = index * XT.size, tr = sections.DTNR.rows, flags = tr[at + XT.darkFlags], name = messages.get(tr.readUInt16BE(at + XT.name));
      const team = [];
      for (let k = 0; k < TEAM; k++) {
        const ref = tr.readUInt16BE(at + XT.pokemon + k * 2);
        if (flags & (1 << k)) {
          const row = ref && ref < darkDeck.count ? darkDeck.rows.readUInt16BE(ref * XDD.size + XDD.row) : 0;
          team.push(row ? { shadow: ref, row } : null);
          continue;
        }
        if (ref) { decks[kind].used.add(ref); users.set(ref, (users.get(ref) || 0) + 1); }
        team.push(xdMember(rows, ref, count));
      }
      if (!team.some(Boolean) || !latin(name)) continue;
      trainers.push({ key: `${kind}:${index}`, deck: kind, index, className: '', name: clean(name), group: label, team, classId: tr[at + XT.kind],
        model: tr.readUInt16BE(at + TRAINER_MODEL_AT) });
    }
    for (const trainer of trainers) if (trainer.deck === kind)
      for (const member of trainer.team) if (member && !member.shadow) member.shared = users.get(member.row) > 1;
    if (kind === 1) {
      // the Shadow Pokémon: their story rows, levels and Shadow moves
      for (let id = 1; id < darkDeck.count; id++) {
        const at = id * XDD.size, row = darkDeck.rows.readUInt16BE(at + XDD.row), member = xdMember(rows, row, count);
        if (!member) continue;
        decks[kind].used.add(row);
        member.level = darkDeck.rows[at + XDD.level] || member.level;
        member.shadowMoves = Array.from({ length: 4 }, (_, i) => darkDeck.rows.readUInt16BE(at + XDD.moves + i * 2));
        shadows[id] = { id, rows: [row], member: { ...member, shadow: id }, fixed: XD_FIXED_SHADOWS[id] || null };
      }
    }
  }
  // a Shadow Pokémon in a team is its own member, read from its story row
  for (const trainer of trainers)
    trainer.team = trainer.team.map(member => member?.shadow ? (shadows[member.shadow] ? { ...shadows[member.shadow].member } : null) : member);
  const classNames = xdClassNames(data);
  for (const trainer of trainers) trainer.className = classNames[trainer.classId] || '';
  const places = placeTrainers(trainers, readBattles(data, messages, BATTLES.xd, new Set(trainers.map(trainer => trainer.key))), 'xd');
  return { ...fieldData('xd', data, messages, pokedex.readDol(disc), items), game: 'xd', species, moves, items, trainers, places, shadows, abilityNames: abilityNames(messages), shops: readShops(pocketRel(disc), XD.shops, XD_SHOPS, XD_LOCKED_SHOPS),
    natures: NATURES, stats: STATS, genders: GENDERS, evMax: 255, ivRandom: false, abilityRandom: false, raw,
    decks: Object.fromEntries(Object.entries(decks).map(([kind, deck]) => [kind, { ...deck, used: [...deck.used] }])) };
}

// XD's trainer classes: fightTrainerKindData, 12-byte rows whose name is a message at +4 (row 0 names none). The rel's
// prolog publishes it, so it's found by its rows: the one naming CIPHER PEON, and the rows around it. A class name starts
// with a colour code (0xFFFF, 7 and its byte), which the launcher's message reader takes for the end of the text.
function xdMessage(data, table, key) {
  const count = data.readUInt16BE(table + 4);
  for (let i = 0; i < count; i++) {
    if (data.readUInt32BE(table + 0x10 + i * 8) !== key) continue;
    let text = '';
    for (let at = table + data.readUInt32BE(table + 0x14 + i * 8); at + 2 <= data.length && text.length < 60;) {
      const unit = data.readUInt16BE(at);
      at += 2;
      if (unit === 0xffff) { const code = data[at]; at += code === 7 ? 2 : 1; continue; }
      if (!unit) break;
      text += String.fromCharCode(unit);
    }
    return text.trim();
  }
  return '';
}

const PEON_CLASS = 17;
function xdClassNames(data) {
  const table = xdDisc.TABLES.messages[0], count = data.readUInt16BE(table + 4);
  let peon = 0;
  for (let i = 0; i < count && !peon; i++) {
    const key = data.readUInt32BE(table + 0x10 + i * 8);
    if (key >= 7000 && key < 7200 && xdMessage(data, table, key) === 'CIPHER PEON') peon = key;
  }
  if (!peon) return [];
  const names = (start) => {
    const list = [];
    for (let row = start; row + 12 <= data.length && list.length < 100; row += 12) {
      const key = data.readUInt32BE(row + 4), name = key ? xdMessage(data, table, key) : '';
      if (key && !name) break;
      list.push(clean(name));
    }
    return list;
  };
  // the class table's rows name consecutive messages, CIPHER PEON being class 17's (the color-named peons': Resix, Blusix, ...)
  for (let at = 4; at + 8 <= data.length; at += 4) {
    if (data.readUInt32BE(at) !== peon || at - 4 - PEON_CLASS * 12 < 0) continue;
    const list = names(at - 4 - PEON_CLASS * 12);
    if (list.length > 20) return list;
  }
  return [];
}

// ---- where each trainer is battled ----
// Both games list every battle (fightEncountData, in common_rel): its kind (byte 0), the floor it's fought on (a
// fightFloorData row, whose +2 is a floor of the floor table) and its trainers. A floor names its place (the save
// screen's name for it) and its area. The battles come in story order, so a town's place in the story is where its
// first new trainer is met. A trainer who comes back (a rematch, or the same battle again until its Shadow Pokémon is
// snagged) is one card in each place, with each battle; a battle the game plays once its Shadow Pokémon is snagged (the
// same team with another Pokémon in the Shadow Pokémon's place) is paired with the one before it.
const BATTLES = {
  colosseum: { encounters: 0x109fbc, countAt: 0x14a6b8, size: 0x38, floor: 4, trainers: 0x18, wide: false,
    fightFloors: 0x8f974, fightFloorCountAt: 0x14a68c, floors: 0x8bcf4, floorCountAt: 0x14a670, floorSize: 0x4c, floorId: 0xc, area: 1, place: 0x24, fieldKind: f => f >> 5 === 1 },
  xd: { encounters: 0x2370, countAt: 0xa632c, size: 0x3c, floor: 6, trainers: 0x1c, wide: true,
    fightFloors: 0x8b08, fightFloorCountAt: 0xa6330, floors: 0x10f1c, floorCountAt: 0xa6370, floorSize: 0x40, floorId: 2, area: 0, place: 0x18, fieldKind: (_, kind) => kind === 1 }
};
// Battle kinds: the story's (a trainer, an admin or a boss), a Colosseum's rounds, Mt. Battle's; the others are tests
// and Battle Mode's
const STORY_KINDS = new Set([1, 2, 16]), CHALLENGE_KINDS = new Set([3, 5, 6, 7]), MOUNTAIN_KINDS = new Set([8, 9]);
// Colosseum's areas (a floor's byte at +1), as the story names them
const COLO_AREAS = { 1: 'Outskirt Stand', 2: 'Phenac City', 3: 'Pyrite Town', 4: 'Agate Village', 5: 'The Under', 6: 'Cipher Lab',
  7: 'Mt. Battle', 8: 'Realgam Tower', 9: 'Orre Colosseum', 10: 'Snagem Hideout' };
const PLACE_WORDS = { REALGAMTWR: 'Realgam Tower', 'MT.BTL': 'Mt. Battle', BLDG: 'Building', HQ: 'HQ', OF: 'of' };
// XD's Poké Spots are named by their ground alone
const XD_SPOTS = { ROCK: 'Rock Poké Spot', OASIS: 'Oasis Poké Spot', CAVE: 'Cave Poké Spot' };

// The game's capitals as a name: MAYOR'S HOUSE is Mayor's House
function placeName(text) {
  return String(text || '').trim().split(/\s+/).filter(Boolean).map((word, i) => PLACE_WORDS[word.toUpperCase()] && (i || word.toUpperCase() !== 'OF')
    ? PLACE_WORDS[word.toUpperCase()] : /^\d+F$/i.test(word) ? word.toUpperCase()
      : word.toLowerCase().replace(/(^|[.-])(\p{L})/gu, (_, before, letter) => before + letter.toUpperCase())).join(' ');
}

// [{ index, kind, place, area, keys }]: the battles whose trainers the editor has, in the table's order
function readBattles(data, messages, layout, known) {
  const count = data.readUInt32BE(layout.countAt), floorCount = data.readUInt32BE(layout.floorCountAt);
  const fightFloorCount = data.readUInt32BE(layout.fightFloorCountAt);
  if (count > 4096 || floorCount > 4096 || fightFloorCount > 4096) return [];
  const floors = new Map(), fieldAreas = new Map();
  for (let i = 0; i < floorCount; i++) {
    const at = layout.floors + i * layout.floorSize, id = layout.floorId === 2 ? data.readUInt16BE(at + 2) : data.readUInt32BE(at + layout.floorId);
    const place = messages.get(data.readUInt32BE(at + layout.place)) || '';
    floors.set(id, { place, area: data[at + layout.area] });
    if (place && layout.fieldKind(data[at], data[at + 1]) && !fieldAreas.has(place)) fieldAreas.set(place, data[at + layout.area]);
  }
  const battles = [];
  for (let index = 0; index < count; index++) {
    const at = layout.encounters + index * layout.size, kind = data[at];
    if (!STORY_KINDS.has(kind) && !CHALLENGE_KINDS.has(kind) && !MOUNTAIN_KINDS.has(kind)) continue;
    const fight = data.readUInt16BE(at + layout.floor);
    const floor = fight < fightFloorCount ? floors.get(data.readUInt16BE(layout.fightFloors + fight * 0x18 + 2)) : null;
    const keys = [];
    for (let slot = 0; slot < 4; slot++) {
      const value = layout.wide ? data.readUInt32BE(at + layout.trainers + slot * 8) : data.readUInt16BE(at + layout.trainers + slot * 8);
      const key = layout.wide ? `${value >>> 16}:${value & 0xffff}` : `t${value}`;
      if (value && known.has(key) && !keys.includes(key)) keys.push(key);
    }
    // a battle floor's place without a field of its own (REALGAM TOWER 2F) is in the area of the place it starts with
    const area = !floor ? null : fieldAreas.get(floor.place) ?? [...fieldAreas].filter(([place]) => floor.place.startsWith(place))
      .sort((a, b) => b[0].length - a[0].length)[0]?.[1] ?? null;
    if (keys.length) battles.push({ index, kind, place: floor?.place || '', area, keys });
  }
  return battles;
}

// The same team but for the Shadow Pokémon's place: the battle the game plays once that Pokémon is snagged
function snagPair(before, after) {
  if (!before || !after || before.team.length !== after.team.length) return false;
  const shadows = before.team.map(member => member?.shadow || 0);
  if (!shadows.some(Boolean)) return false;
  // or the team without it, the others moved up (Miror B.'s first battle)
  const rest = before.team.filter(member => member && !member.shadow).map(member => member.species);
  const left = after.team.filter(Boolean);
  if (left.length === rest.length && left.every((member, i) => !member.shadow && member.species === rest[i])) return true;
  let replaced = 0;
  for (let k = 0; k < before.team.length; k++) {
    const a = before.team[k], b = after.team[k];
    if (shadows[k]) { if (b?.shadow === shadows[k]) return false; replaced++; continue; }
    if ((a?.species || 0) !== (b?.species || 0) || Boolean(a?.shadow) !== Boolean(b?.shadow)) return false;
  }
  return replaced > 0;
}

// The places, in story order: [{ key, name, rooms: [{ key, name, cards: [{ key, name, className, stages: [{ keys, with }] }] }] }]
// (an area of trainers no battle names, for the rest: Battle Mode's, and any the table doesn't reach)
function placeTrainers(trainers, battles, game) {
  const byKey = new Map(trainers.map(trainer => [trainer.key, trainer]));
  const first = new Map(), met = new Map();   // a trainer's name: the first story battle with it, and the first battle of any kind
  for (const battle of battles) for (const key of battle.keys) {
    const name = byKey.get(key).name;
    if (STORY_KINDS.has(battle.kind) && !first.has(name)) first.set(name, battle.index);
    if (!met.has(name)) met.set(name, battle.index);
  }
  const areas = new Map(), placed = new Set();
  const areaOf = battle => {
    // XD's Orre Colosseum floor has no place name
    const name = game === 'colosseum' ? COLO_AREAS[battle.area] || placeName(battle.place)
      : XD_SPOTS[battle.place] || placeName(battle.place) || (CHALLENGE_KINDS.has(battle.kind) ? 'Orre Colosseum' : 'Other battles');
    if (!areas.has(name)) areas.set(name, { key: `area:${name}`, name, rank: Infinity, start: battle.index, rooms: new Map() });
    return areas.get(name);
  };
  const roomName = battle => MOUNTAIN_KINDS.has(battle.kind) ? 'Mt. Battle\'s 100 trainers' : game === 'xd'
    ? CHALLENGE_KINDS.has(battle.kind) ? 'Colosseum battles' : 'Trainers' : placeName(battle.place) || 'Battles';
  for (const battle of battles) {
    const area = areaOf(battle), name = roomName(battle);
    if (STORY_KINDS.has(battle.kind) && battle.keys.some(key => first.get(byKey.get(key).name) === battle.index)) area.rank = Math.min(area.rank, battle.index);
    if (!area.rooms.has(name)) area.rooms.set(name, { key: `${area.key}/${name}`, name, start: battle.index, rank: Infinity, people: new Map() });
    const room = area.rooms.get(name);
    // a room's place: where its first trainer is first met (a Colosseum's or Mt. Battle's after the story's rooms)
    if (battle.keys.some(key => met.get(byKey.get(key).name) === battle.index))
      room.rank = Math.min(room.rank, battle.index + (STORY_KINDS.has(battle.kind) ? 0 : 1e5));
    for (const key of battle.keys) {
      const trainer = byKey.get(key);
      if (!room.people.has(trainer.name)) room.people.set(trainer.name, { name: trainer.name, className: trainer.className, battles: [] });
      const person = room.people.get(trainer.name);
      if (!person.battles.some(each => each.key === key))
        person.battles.push({ key, with: battle.keys.filter(other => other !== key).map(other => byKey.get(other).name) });
      placed.add(key);
    }
  }
  const order = (a, b) => (a.rank === Infinity ? 1e6 + a.start : a.rank) - (b.rank === Infinity ? 1e6 + b.start : b.rank);
  const result = [...areas.values()].sort(order).map(area => ({ key: area.key, name: area.name, rooms: [...area.rooms.values()].sort(order).map(room => ({
    key: room.key, name: room.name, cards: [...room.people.values()].map(person => {
      // a battle and the one after it the game plays once its Shadow Pokémon is snagged (often next in the table, though
      // some come at its end: Trudly's first)
      const stages = [], taken = new Set();
      for (let i = 0; i < person.battles.length; i++) {
        const now = person.battles[i];
        if (taken.has(i)) continue;
        const j = person.battles.findIndex((later, at) => at > i && !taken.has(at) && snagPair(byKey.get(now.key), byKey.get(later.key)));
        if (j > 0) { taken.add(j); stages.push({ keys: [now.key, person.battles[j].key], with: now.with }); }
        else stages.push({ keys: [now.key], with: now.with });
      }
      return { key: `${room.key}/${person.name}`, name: person.name, className: person.className, stages };
    })
  })) }));
  // the rest, by the trainers' own groups
  const rest = new Map();
  for (const trainer of trainers) {
    if (placed.has(trainer.key) || trainer.group === 'Unused') continue;
    const group = game === 'colosseum' ? trainer.group.replace(/^Story$/, 'Other trainers') : `${trainer.group} (not in a battle)`;
    if (!rest.has(group)) rest.set(group, []);
    rest.get(group).push({ key: `other/${group}/${trainer.key}`, name: trainer.name, className: trainer.className, stages: [{ keys: [trainer.key], with: [] }] });
  }
  if (rest.size) result.push({ key: 'area:other', name: game === 'colosseum' ? 'Battle Mode and the rest' : 'Other trainers', other: true,
    rooms: [...rest].map(([name, cards]) => ({ key: `area:other/${name}`, name, cards })) });
  return result;
}

// The game's data on the player's disc, for the editor
function readStoryData(rom) {
  const disc = new Disc(rom);
  try {
    const data = xdDisc.isXd(disc) ? readXd(disc) : readColosseum(disc);
    // each trainer's model, where the disc has its archive (the page draws its portrait from it: storyTrainerModel)
    data.trainerModels = trainerModels(disc, data.game);
    for (const trainer of data.trainers) if (!data.trainerModels[trainer.model]) trainer.model = 0;
    return data;
  } finally { disc.close(); }
}

// The trainer models' archives, by model number: { file } or null (row 0 is no model)
function trainerModels(disc, game) {
  const { table, count, size } = TRAINER_MODELS[game], groups = new Map();
  for (const [name, entry] of disc.files) {
    if (!name.startsWith('pkx_') || !name.endsWith('.fsys') || entry.size < 0x60) continue;
    const head = disc.read(entry.offset, 0x10);
    if (head.toString('latin1', 0, 4) === 'FSYS') groups.set(head.readUInt32BE(8), name);
  }
  let dol, at;
  try { dol = pokedex.readDol(disc); at = pokedex.dolOffset(dol, table); } catch { return []; }
  if (at + count * size > dol.length) return [];
  return Array.from({ length: count }, (_, model) => {
    const file = model && groups.get(dol.readUInt32BE(at + model * size));
    return file ? { file } : null;
  });
}

// What the renderer shows: everything but the raw rows and where the models are
function view(data) {
  const { raw, trainerModels: _models, ...rest } = data;
  return rest;
}

// ---- edits ----
// The later generations' Pokémon, moves and items and the packs' Pokémon (main.js storyLater): every one an edit may keep
// (the generations' all, and the packs' there now), each `available` when the player's settings give the game it now,
// by the game's own numbers; and whether the game takes Shadow Pokémon an edit adds, from how many extra Shadow ids.
// A disc read without them has none.
const ADDED_SHADOWS = { colosseum: 48, xd: 44 };   // the extra Shadow ids: Colosseum's 48 not the story's, XD's DDPK 0x54-0x7F
const laterOf = data => data.later || { species: [], moves: [], items: [], shadows: { ok: false } };
const addedShadowLimit = data => Math.min(ADDED_SHADOWS[data.game] || 0, laterOf(data).shadows?.pool ?? ADDED_SHADOWS[data.game] ?? 0);
const idSets = new WeakMap();
function idsOf(data) {
  if (idSets.has(data)) return idSets.get(data);
  const later = laterOf(data), ids = list => new Set(list.map(each => each.id));
  const availableOf = list => new Set(list.filter(each => each.available).map(each => each.id));
  const sets = {
    known: { species: new Set([...ids(data.species), ...ids(later.species)]), moves: new Set([...ids(data.moves), ...ids(later.moves)]),
      items: new Set([...ids(data.items), ...ids(later.items)]) },
    available: { species: new Set([...ids(data.species), ...availableOf(later.species)]), moves: new Set([...ids(data.moves), ...availableOf(later.moves)]),
      items: new Set([...ids(data.items), ...availableOf(later.items)]) },
    packs: new Map(later.species.filter(each => each.pack).map(each => [each.pack, each.id])),
    packOf: new Map(later.species.filter(each => each.pack).map(each => [each.id, each.pack])),
    shadowMoves: new Set(data.moves.filter(move => move.shadow).map(move => move.id))
  };
  idSets.set(data, sets);
  return sets;
}
// An item of the disc's or the later generations', by the game's number
const itemMaps = new WeakMap();
function itemOf(data, id) {
  if (!itemMaps.has(data)) itemMaps.set(data, new Map([...laterOf(data).items, ...data.items].map(item => [item.id, item])));
  return itemMaps.get(data).get(id) || null;
}
// What an item costs with a version's prices: { price, coupons } (Poké Dollars, Poké Coupons)
function itemPrice(data, version, id) {
  const item = itemOf(data, id), own = version?.prices?.[id];
  return { price: own?.price ?? item?.price ?? 0, coupons: own?.coupons ?? item?.coupons ?? 0 };
}

// A trainer whose Pokémon may be made Shadow Pokémon: the story's (XD: its story deck's)
const takesAddedShadow = (trainer, data) => trainer?.group === 'Story' && (data.game !== 'xd' || trainer.deck === 1);

const int = (value, low, high, fallback) => {
  const number = Number(value);
  return Number.isInteger(number) && number >= low && number <= high ? number : fallback;
};

// One member as an edit keeps it, checked against the disc's data and the later generations' (unknown species, moves,
// items: refused). A pack's Pokémon is kept by its pack too, as a save's packs can number their Pokémon again.
function normalizeMember(input, data, { shadow = 0 } = {}) {
  if (!input || typeof input !== 'object') return null;
  const { known, packs, packOf, shadowMoves } = idsOf(data);
  // (without the later generations' lists, `partial`, an edit keeps the numbers it has: none is refused)
  const lenient = Boolean(laterOf(data).partial), knows = (set, id) => set.has(id) || (lenient && id > 0);
  let species = int(input.species, 1, 0xffff, 0);
  if (typeof input.pack === 'string' && packs.has(input.pack)) species = packs.get(input.pack);
  // Older XD teams used the disc's Bonsly and Munchlax slots, which have no National Dex number.
  // Use the Generation 4 rows for both, just as storyLaterLists does for new edits.
  else if (data.game === 'xd' && species === 413) species = 466;
  else if (data.game === 'xd' && species === 414) species = 474;
  if (!knows(known.species, species)) return null;
  const moveIds = { has: id => knows(known.moves, id) }, itemIds = { has: id => knows(known.items, id) };
  const moves = Array.from({ length: 4 }, (_, i) => {
    const move = int(input.moves?.[i], 0, 0xffff, 0);
    return moveIds.has(move) ? move : 0;
  });
  const item = int(input.item, 0, 0xffff, 0);
  const stats = (list, high, fallback) => Array.isArray(list) && list.length === 6 ? list.map(value => int(value, 0, high, 0)) : fallback;
  const member = {
    species, level: int(input.level, 1, MAX_LEVEL, 5), item: itemIds.has(item) && !itemOf(data, item)?.bagOnly ? item : 0, moves,
    // (0 or 1: the species' first or second ability; 2: its hidden one, which a row asks for as host/storyedits.c says)
    ability: input.ability === null && data.abilityRandom ? null : int(input.ability, 0, 2, 0),
    nature: input.nature === null || input.nature === undefined ? null : int(input.nature, 0, 24, null),
    gender: input.gender === null || input.gender === undefined ? null : int(input.gender, 0, 2, null),
    ivs: input.ivs === null ? (data.ivRandom ? null : Array(6).fill(0)) : stats(input.ivs, 31, Array(6).fill(0)),
    evs: stats(input.evs, data.evMax, Array(6).fill(0))
  };
  if (data.game === 'xd' && member.nature === null) { member.gender = null; member.ivs = null; }
  if (!shadow && !input.addShadow && input.shiny === true) member.shiny = true;
  if (packOf.has(species)) member.pack = packOf.get(species);
  const shadowMovesOf = () => Array.from({ length: 4 }, (_, i) => {
    const move = int(input.shadowMoves?.[i], 0, 0xffff, 0);
    return moveIds.has(move) ? move : 0;
  });
  if (shadow) {
    member.shadow = shadow;
    if (data.game === 'xd') member.shadowMoves = shadowMovesOf();
  } else if (input.addShadow === true) {
    // one the edit makes a Shadow Pokémon (an extra Shadow id, host/storyedits.c): XD's battle with Shadow moves
    member.addShadow = true;
    if (data.game === 'xd') {
      member.shadowMoves = shadowMovesOf().map(move => shadowMoves.has(move) ? move : 0);
      if (!member.shadowMoves.some(Boolean)) member.shadowMoves[0] = [...shadowMoves].sort((a, b) => a - b)[0] || 0;
    }
  }
  return member;
}

function newId() { return `v${Date.now().toString(36)}${Math.random().toString(36).slice(2, 6)}`; }

function versionName(value, fallback = 'My edits') {
  const name = String(value ?? '').replace(/[\u0000-\u001f]/g, '').trim().slice(0, NAME_LENGTH);
  return name || fallback;
}

// A version as it's kept. Without `data` (the disc not read yet) only its shape is checked; with it, every value.
function normalizeVersion(input, data = null) {
  const version = { id: typeof input?.id === 'string' && /^[\w-]{1,40}$/.test(input.id) ? input.id : newId(),
    name: versionName(input?.name), created: int(input?.created, 0, 8.64e15, Date.now()), updated: int(input?.updated, 0, 8.64e15, Date.now()),
    trainers: {}, shadows: {}, shops: {}, prices: {} };
  const trainers = input?.trainers && typeof input.trainers === 'object' ? input.trainers : {};
  const known = data ? new Map(data.trainers.map(trainer => [trainer.key, trainer])) : null;
  for (const [key, slots] of Object.entries(trainers)) {
    if (!/^(t\d+|\d+:\d+)$/.test(key) || !Array.isArray(slots) || slots.length !== TEAM) continue;
    if (!data) { version.trainers[key] = slots; continue; }
    const trainer = known.get(key);
    if (!trainer) continue;
    // a Shadow Pokémon's place stays its own (its edits are the version's shadows)
    const team = trainer.team.map((original, k) => original?.shadow ? { shadow: original.shadow } : normalizeMember(slots[k], data));
    if (!team.some(Boolean)) continue;
    for (const member of team) if (member?.addShadow && !takesAddedShadow(trainer, data)) { delete member.addShadow; delete member.shadowMoves; }
    version.trainers[key] = team;
  }
  // as many added Shadow Pokémon as the game has extra Shadow ids for, in the trainers' order
  if (data) {
    let added = 0;
    const limit = addedShadowLimit(data);
    for (const trainer of data.trainers) for (const member of version.trainers[trainer.key] || [])
      if (member?.addShadow && ++added > limit) { delete member.addShadow; delete member.shadowMoves; }
  }
  const shadows = input?.shadows && typeof input.shadows === 'object' ? input.shadows : {};
  for (const [id, member] of Object.entries(shadows)) {
    if (!/^\d+$/.test(id)) continue;
    if (!data) { version.shadows[id] = member; continue; }
    const shadow = data.shadows[id];
    if (!shadow) continue;
    const edited = normalizeMember(member, data, { shadow: Number(id) });
    if (!edited) continue;
    if (shadow.fixed) edited.species = shadow.member.species;
    version.shadows[id] = edited;
  }
  // (a shop sells the disc's items and the later generations'; without their lists, `partial`, it keeps what it has)
  const lenient = Boolean(data && laterOf(data).partial), itemIds = data ? { has: id => idsOf(data).known.items.has(id) || lenient } : null;
  const shops = input?.shops && typeof input.shops === 'object' ? input.shops : {};
  for (const [id, list] of Object.entries(shops)) {
    if (!/^\d+$/.test(id) || !Array.isArray(list)) continue;
    if (!data) { version.shops[id] = list; continue; }
    const shop = data.shops[Number(id)];
    if (!shop || shop.locked) continue;
    version.shops[id] = [...new Set(list.map(item => int(item, 1, 0xffff, 0)).filter(item => itemIds.has(item)))].slice(0, MAX_SHOP_ITEMS);
  }
  // the prices it gives items, only those other than the item's own
  const prices = input?.prices && typeof input.prices === 'object' ? input.prices : {};
  for (const [id, entry] of Object.entries(prices)) {
    if (!/^\d+$/.test(id) || !entry || typeof entry !== 'object') continue;
    if (!data) { version.prices[id] = entry; continue; }
    const item = itemOf(data, Number(id));
    if (!item && !(lenient && Number(id) > 0 && Number(id) <= 0xffff)) continue;
    const own = { price: item?.price || 0, coupons: item?.coupons || 0 };
    const price = { price: int(entry.price, 0, MAX_PRICE, own.price), coupons: int(entry.coupons, 0, MAX_PRICE, own.coupons) };
    if (!item || price.price !== own.price || price.coupons !== own.coupons) version.prices[id] = price;
  }
  normalizeExtras(input, version, data, known);
  return version;
}

// Never accept message controls or new file records from shared versions. Limit each
// line to fit the battle dialogue window.
function quoteText(value) {
  return typeof value === 'string' ? value.replace(/[^ -~À-ÿ’“”…]/g, '').trim().slice(0, 28) : '';
}

function normalizeExtras(input, version, data, trainers) {
  for (const field of ['quotes', 'spots', 'chests', 'tms']) {
    version[field] = {};
    const entries = input?.[field];
    if (!entries || typeof entries !== 'object') continue;
    for (const [key, value] of Object.entries(entries)) {
      if (field === 'quotes') {
        if (!/^(t\d+|\d+:\d+)$/.test(key) || (data && !trainers.has(key))) continue;
        const lines = [0, 1, 2].map(i => quoteText(value?.[i]));
        if (lines.some(Boolean)) version.quotes[key] = lines;
        continue;
      }
      if (!/^(0|[1-9]\d{0,2})$/.test(key)) continue;
      if (!data) { version[field][key] = value; continue; }
      const original = data[field]?.find(each => each.id === Number(key));
      if (!original) continue;
      const ids = idsOf(data), partial = laterOf(data).partial;
      if (field === 'spots' && data.game === 'xd' && Array.isArray(value)) {
        const picks = new Map();
        for (const pick of value.slice(0, 32)) {
          const pack = typeof pick?.pack === 'string' && pick.pack.length <= 200 ? pick.pack : null;
          // A missing pack's old number may now belong to an unrelated Pokémon.
          const species = pack && ids.packs.has(pack) ? ids.packs.get(pack) : int(pick?.species, 1, 4095, 0);
          if (!species || species === 413 || species === 414 || (!pack && !partial && !ids.known.species.has(species))) continue;
          const identity = pack || ids.packOf.get(species);
          picks.set(identity || species, identity ? { species, pack: identity } : { species });
        }
        if (picks.size) version.spots[key] = [...picks.values()];
      } else if (field === 'chests') {
        const item = int(value?.item, 1, 65535, 0), count = int(value?.count, 1, 99, 0);
        const row = itemOf(data, item);
        if (item && count && (row ? chestItem(row) : partial) && (item !== original.item || count !== original.count))
          version.chests[key] = { item, count };
      } else if (field === 'tms') {
        const move = int(value, 1, 65535, 0);
        if (move && move !== original.move && !ids.shadowMoves.has(move) && (partial || ids.known.moves.has(move))) version.tms[key] = move;
      }
    }
  }
}

// The player's versions for each game: { colosseum: { active, versions }, xd: { active, versions } }
function normalizeStore(input) {
  const store = {};
  for (const game of ['colosseum', 'xd']) {
    const entry = input?.[game] || {};
    const versions = (Array.isArray(entry.versions) ? entry.versions : []).slice(0, MAX_VERSIONS).map(version => normalizeVersion(version));
    const ids = new Set();
    for (const version of versions) { while (ids.has(version.id)) version.id = newId(); ids.add(version.id); }
    store[game] = { active: versions.some(version => version.id === entry.active) ? entry.active : null, versions };
  }
  return store;
}

// ---- sharing ----
function exportVersion(version, game) {
  return { format: FORMAT, formatVersion: FORMAT_VERSION, game, name: version.name, exported: new Date().toISOString(),
    trainers: version.trainers, shadows: version.shadows, shops: version.shops, prices: version.prices || {},
    quotes: version.quotes, spots: version.spots, chests: version.chests, tms: version.tms };
}

// A shared file, as a new version of this game's (its values checked against the disc)
function importVersion(text, data, existingNames = []) {
  let input;
  try { input = typeof text === 'string' ? JSON.parse(text) : text; } catch (_) { throw new Error('That file isn\'t a set of story edits.'); }
  if (!input || input.format !== FORMAT) throw new Error('That file isn\'t a set of story edits.');
  if (Number(input.formatVersion) > FORMAT_VERSION) throw new Error('That file was made by a newer launcher. Update the launcher to open it.');
  if (input.game !== data.game) throw new Error(`That file's edits are for ${input.game === 'xd' ? 'Pokémon XD' : 'Pokémon Colosseum'}. Switch to that game to import them.`);
  let name = versionName(input.name, 'Imported edits'), n = 2;
  const taken = new Set(existingNames);
  while (taken.has(name)) name = `${versionName(input.name, 'Imported edits').slice(0, NAME_LENGTH - 4)} (${n++})`;
  const version = normalizeVersion({ ...input, id: undefined, name, created: Date.now(), updated: Date.now() }, data);
  return version;
}

// ---- what the game takes ----
function colosseumRow(base, member, data) {
  const row = Buffer.from(base);
  const was = row.readUInt16BE(CR.species), species = data.species.find(each => each.id === member.species);
  row[CR.ability] = member.ability === null ? RANDOM : member.ability;
  row[CR.gender] = member.gender === null ? RANDOM : member.gender;
  row[CR.nature] = member.nature === null ? RANDOM : member.nature;
  row[CR.level] = member.level;
  row.writeUInt16BE(member.species, CR.species);
  // the name the game shows for a trainer's Pokémon is its species' (the Snag List names a Shadow Pokémon by it)
  if (was !== member.species && species?.nameId) row.writeUInt32BE(species.nameId, CR.name);
  if (!row[CR.ball]) row[CR.ball] = 4;   // a Poké Ball, for a place that had no Pokémon
  row.writeUInt16BE(member.item, CR.item);
  for (let i = 0; i < 6; i++) {
    row[CR.ivs + i] = member.ivs === null ? RANDOM : member.ivs[i];
    row.writeUInt16BE(member.evs[i], CR.evs + i * 2);
  }
  for (let i = 0; i < 4; i++) row.writeUInt16BE(member.moves[i], CR.moves + i * CR.moveStep);
  return row;
}

function xdRow(base, member) {
  const row = Buffer.from(base || Buffer.alloc(0x20));
  row.writeUInt16BE(member.species, XR.species);
  row[XR.level] = member.level;
  row.writeUInt16BE(member.item, XR.item);
  const random = member.nature === null;
  for (let i = 0; i < 6; i++) {
    row[XR.ivs + i] = random ? 0 : member.ivs?.[i] ?? 0;
    row[XR.evs + i] = random ? 0 : member.evs[i];
  }
  for (let i = 0; i < 4; i++) row.writeUInt16BE(member.moves[i], XR.moves + i * 2);
  row[XR.bits] = (random ? 0 : member.nature) << 3 | (random ? 0 : member.gender ?? 0) << 1 | (member.ability === 1 ? 1 : 0);
  // (and the hidden ability, 0x40 of the last byte: unused on the disc, host/storyedits.c)
  row[XR.random] = (row[XR.random] & 0x3f) | (random ? 0x80 : 0) | (member.ability === 2 ? XR.hidden : 0);
  return row;
}

const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
// The fields an edit changes, compared with the disc's
const memberFields = member => member && { species: member.species, level: member.level, item: member.item, moves: member.moves, ability: member.ability,
  nature: member.nature, gender: member.gender, ivs: member.ivs, evs: member.evs, shiny: member.shiny || undefined, shadowMoves: member.shadowMoves, addShadow: member.addShadow ? true : undefined };

// A member as the game can have it now: null when its Pokémon isn't (a later generation's or a pack's the settings
// leave out), its moves and item without those it hasn't; `skipped` counts what was left out
function playable(member, data, skipped) {
  if (!member) return member;
  const { available } = idsOf(data);
  if (!available.species.has(member.species)) { skipped.pokemon++; return null; }
  const moves = member.moves.map(move => !move || available.moves.has(move) ? move : (skipped.moves++, 0));
  const item = !member.item || available.items.has(member.item) ? member.item : (skipped.items++, 0);
  const shadowMoves = member.shadowMoves?.map(move => !move || available.moves.has(move) ? move : (skipped.moves++, 0));
  const addShadow = member.addShadow && laterOf(data).shadows?.ok ? true : (member.addShadow && skipped.shadows++, undefined);
  // a hidden ability where the game gives it (and the Hidden abilities mechanic is on), else the first
  const hidden = laterOf(data).hidden, ability = member.ability === 2 && !(hidden?.ok && hidden.on) ? (skipped.hidden++, 0) : member.ability;
  return { ...member, moves, item, ability, ...(shadowMoves ? { shadowMoves } : {}), addShadow };
}

// The file host/storyedits.c reads, for `version` (normalized against `data`). Only what differs from the disc goes in.
function compileEdits(data, version) {
  const lines = [`storyedits ${FORMAT_VERSION}`, `# ${version.name.replace(/[\r\n]/g, ' ')}`];
  const skipped = { pokemon: 0, moves: 0, items: 0, shadows: 0, hidden: 0, goods: 0, prices: 0 }, added = [];
  // (the trainers in the disc's order, so each added Shadow Pokémon has the same extra Shadow id each time)
  // Older games cannot apply shininess. A shiny-only edit must not replace a randomized row there.
  const fieldsForGame = member => memberFields(member?.shiny && data.later?.extras === false ? { ...member, shiny: false } : member);
  const edited = data.trainers.filter(trainer => version.trainers[trainer.key]).map(trainer => [trainer, version.trainers[trainer.key]]);
  if (data.game === 'colosseum') {
    const written = new Map(), shiny = new Set();
    for (const [trainer, team] of edited) {
      for (let k = 0; k < TEAM; k++) {
        const original = trainer.team[k], row = trainer.first + k;
        if (original?.shadow) continue;
        if (same(memberFields(original), fieldsForGame(team[k]))) continue;
        const wanted = playable(team[k], data, skipped);
        if (team[k] && !wanted) continue;   // (its Pokémon isn't in this play: the disc's stays)
        const base = data.raw.get(row);
        if (!base) continue;
        if (!wanted) { const emptied = Buffer.from(base); emptied.writeUInt16BE(0, CR.species); written.set(row, emptied); continue; }
        written.set(row, colosseumRow(base, wanted, data));
        if (wanted.shiny) shiny.add(row); else shiny.delete(row);
        if (wanted.addShadow) added.push(`addshadow 0 ${trainer.index} ${k} ${wanted.level} 0 0 0 0`);
      }
    }
    for (const [id, edit] of Object.entries(version.shadows)) {
      const shadow = data.shadows[id];
      if (!shadow || same(memberFields(shadow.member), memberFields(edit))) continue;
      const member = playable(edit, data, skipped);
      if (!member) continue;
      for (const row of shadow.rows) written.set(row, colosseumRow(data.raw.get(row), member, data));
      if (member.species !== shadow.member.species) lines.push(`shadow ${id} ${shadow.member.species} ${member.species}`);
    }
    for (const [row, bytes] of [...written].sort((a, b) => a[0] - b[0])) lines.push(`row 0 ${row} ${hex(bytes)}${shiny.has(row) && data.later?.extras !== false ? ' shiny' : ''}`);
    lines.push(...added);
  } else {
    // a Pokémon added to a team, or one whose row another trainer shares, goes in a row past the deck's own
    // (host/storyedits.c makes them): the decks have no room to spare
    const next = Object.fromEntries(Object.entries(data.decks).map(([kind, deck]) => [kind, deck.count]));
    const rowLines = [];
    for (const [trainer, team] of edited) {
      for (let k = 0; k < TEAM; k++) {
        const original = trainer.team[k];
        if (original?.shadow) continue;
        if (same(memberFields(original), fieldsForGame(team[k]))) continue;
        const wanted = playable(team[k], data, skipped);
        if (team[k] && !wanted) continue;   // (its Pokémon isn't in this play: the disc's stays)
        if (!wanted) { lines.push(`team ${trainer.deck} ${trainer.index} ${k} 0`); continue; }
        let row = original && !original.shared ? original.row : 0;
        if (!row) {
          row = next[trainer.deck]++;
          lines.push(`team ${trainer.deck} ${trainer.index} ${k} ${row}`);
        }
        rowLines.push(`row ${trainer.deck} ${row} ${hex(xdRow(original ? data.raw.get(`${trainer.deck}:${original.row}`) : null, wanted))}${wanted.shiny && data.later?.extras !== false ? ' shiny' : ''}`);
        if (wanted.addShadow) added.push(`addshadow ${trainer.deck} ${trainer.index} ${k} ${wanted.level} ${wanted.shadowMoves.join(' ')}`);
      }
    }
    for (const [id, edit] of Object.entries(version.shadows)) {
      const shadow = data.shadows[id];
      if (!shadow || same(memberFields(shadow.member), memberFields(edit))) continue;
      const member = playable(edit, data, skipped);
      if (!member) continue;
      const row = shadow.rows[0];
      rowLines.push(`row 1 ${row} ${hex(xdRow(data.raw.get(`1:${row}`), member))}`);
      lines.push(`dark ${id} ${member.level} ${member.shadowMoves.join(' ')}`);
      if (member.species !== shadow.member.species) lines.push(`shadow ${id} ${shadow.member.species} ${member.species}`);
    }
    lines.push(...rowLines, ...added);
  }
  // the shops: an item this play has no row for (a later generation's the settings leave out) isn't sold
  const { available } = idsOf(data), sold = new Set();
  for (const [id, list] of Object.entries(version.shops)) {
    const shop = data.shops[Number(id)];
    if (!shop || shop.locked || same(shop.items, list)) continue;
    const goods = list.filter(item => available.items.has(item) || (skipped.goods++, false));
    for (const item of goods) sold.add(item);
    lines.push(`shop ${id} ${goods.join(' ')}`.trim());
  }
  // the prices: the version's own, and each later item's that a shop sells (the price the editor shows is the one the
  // game charges, whatever the game's row had); none for a game that doesn't take them
  const later = new Set(laterOf(data).items.map(item => item.id));
  const priced = new Set([...Object.keys(version.prices || {}).map(Number), ...[...sold].filter(item => later.has(item))]);
  for (const item of [...priced].sort((a, b) => a - b)) {
    if (!available.items.has(item)) continue;
    if (laterOf(data).prices?.ok === false) { skipped.prices++; continue; }
    const { price, coupons } = itemPrice(data, version, item);
    lines.push(`price ${item} ${price} ${coupons}`);
  }
  if (data.later?.extras !== false) {
    for (const trainer of data.trainers) {
      version.quotes?.[trainer.key]?.forEach((line, slot) => {
        if (line) lines.push(`quote ${trainer.deck || 0} ${trainer.index} ${slot} ${hex(Buffer.from(line, 'utf16le').swap16())}`);
      });
    }
    for (const [spot, picks] of Object.entries(version.spots || {})) {
      const species = picks.filter(pick => (available.species.has(pick.species) && (!pick.pack || idsOf(data).packs.get(pick.pack) === pick.species)) || (skipped.pokemon++, false));
      if (species.length) lines.push(`spot ${spot} ${species.map(pick => pick.species).join(' ')}`);
    }
    for (const [id, { item, count }] of Object.entries(version.chests || {})) {
      if (available.items.has(item)) lines.push(`chest ${id} ${item} ${count}`);
      else skipped.goods++;
    }
    for (const [id, move] of Object.entries(version.tms || {})) {
      if (available.moves.has(move)) lines.push(`tm ${id} ${move}`);
      else skipped.moves++;
    }
  }
  return { text: lines.join('\n') + '\n', changes: lines.length - 2, skipped };
}

// How much a version changes, for its summary: trainers, Shadow Pokémon and shops that differ from the disc, and items
// it prices
function summarize(data, version) {
  const byKey = new Map(data.trainers.map(trainer => [trainer.key, trainer]));
  let trainers = 0, shadows = 0, shops = 0;
  for (const [key, team] of Object.entries(version.trainers)) {
    const trainer = byKey.get(key);
    if (trainer && team.some((member, k) => !trainer.team[k]?.shadow && !same(memberFields(trainer.team[k]), memberFields(member)))) trainers++;
  }
  for (const [id, member] of Object.entries(version.shadows)) if (data.shadows[id] && !same(memberFields(data.shadows[id].member), memberFields(member))) shadows++;
  for (const [id, list] of Object.entries(version.shops)) if (data.shops[Number(id)] && !same(data.shops[Number(id)].items, list)) shops++;
  const summary = { trainers, shadows, shops, prices: Object.keys(version.prices || {}).length };
  for (const field of ['quotes', 'spots', 'chests', 'tms']) {
    const count = Object.keys(version[field] || {}).length;
    if (count) summary[field] = count;
  }
  return summary;
}

// The Story editor's "Use competitive moves" (story-editor-page.js, competitive-moves.js): the moves Showdown's players
// give each species most, as Difficulty → Competitive movesets has the game play them (its host/randomizer.c set_moves,
// from its host/trainer_sets.h: src/generations/trainer-sets.json). `species`: each one's moves (the game's numbers) and
// the level each is learned at, most used first, from the table of the battle rules' era (set_table: the games' own
// without the physical/special split, else the rules' generation's); a pack's own Pokémon has none. `attack`: the moves
// that do damage (set_attack: more than 1 power, or a set amount). `partner`: in Colosseum, the moves that can make the
// user's own partner faint (set_hits_partner: Self-Destruct, Explosion, Perish Song, and those that hit everyone around
// under these rules), left out for a team with a Shadow Pokémon. `later`: main.js storyLater's (its species' setKey, its
// moves); `chosen`: the settings, generations.normalize's.
const SET_AMOUNT_MOVES = [49, 69, 82, 101, 149, 162, 283];   // (SonicBoom, Seismic Toss, Dragon Rage, Night Shade, Psywave, Super Fang, Endeavor)
const PARTNER_MOVES = [120, 153, 195];   // (Self-Destruct, Explosion, Perish Song)
// a species' key in trainer-sets.json by Colosseum's number: a form with stats of its own by its row (src/form-rows.js),
// else its National Pokédex number
const setKey = (id, national) => (id >= 748 && id <= 791) || (id >= 878 && id <= 887) ? 1000 + id : national || 0;
function competitiveSets(data, later = {}, chosen = {}) {
  const generations = require('./generations');
  const game = data.game, rules = Number(chosen.battleRules) || 3;
  const era = !(chosen.mechanics || []).includes('physicalSpecialSplit') ? 3 : rules >= 7 ? 7 : rules >= 5 ? 6 : 4;
  const table = require('./generations/trainer-sets.json')[game]?.[era] || {};
  const shift = game === 'xd' ? 20 : 3, gameMove = number => number >= 355 ? number + shift : number;
  const species = {};
  const add = (id, key) => { const list = key && table[key]; if (list && !species[id]) species[id] = list.map((value, i) => i % 2 ? value : gameMove(value)); };
  for (const each of data.species) add(each.id, each.national);
  for (const each of later.species || []) add(each.id, each.setKey);
  // a later move's power and range as the rules have it (the newest generation's under the games' own)
  const newest = generations.load(7).moves, ruled = rules >= 4 ? generations.load(rules >= 7 ? 7 : rules >= 6 ? 6 : 4).moves : null;
  const attack = [], partner = [];
  for (const move of data.moves) {
    if (move.shadow) continue;
    if (move.power > 1 || SET_AMOUNT_MOVES.includes(move.id)) attack.push(move.id);
    const range = ruled?.[move.id]?.range;
    if (PARTNER_MOVES.includes(move.id) || (range ? range === 'RANGE_ALL_ADJACENT' : move.target === 6)) partner.push(move.id);
  }
  for (const move of later.moves || []) {
    const row = ruled?.[move.id - shift] || newest[move.id - shift];
    if (row?.power > 1) attack.push(move.id);
    if (row?.range === 'RANGE_ALL_ADJACENT') partner.push(move.id);
  }
  return { era, species, attack, partner: game === 'xd' ? [] : partner };
}

// ---- "Your run": the trainers' Pokémon as the player's game battles them ----
// The game writes them (host/randomizer.c write_story_teams, COLO_STORY_TEAMS) each time it applies a randomized run or
// Difficulty to the save in use: Colosseum one file of its table's rows that differ from the disc's; XD a file for each
// deck it has read (FILE-deck1, -deck2, -deck6), with every trainer's six slots and the story's Shadow Pokémon's DDPK
// rows. The editor shows them in place of the disc's (story-editor-page.js), and never edits them.
const RUN_DECKS = [1, 2, 6];
function parseRunTeams(text) {
  const lines = String(text || '').split('\n'), head = (lines[0] || '').trim().split(' ');
  if (head[0] !== 'storyteams' || head[1] !== '1' || !['colosseum', 'xd'].includes(head[2])) return null;
  const parsed = { game: head[2], deck: head[3] === 'deck' ? Number(head[4]) : 0, run: null, key: '', species: 0, count: 0,
    rows: new Map(), dtnr: new Map(), ddpk: new Map() };
  const size = parsed.game === 'xd' ? 0x20 : COLO.rows.size;
  for (const line of lines.slice(1)) {
    const parts = line.trim().split(' ');
    if (parts[0] === 'run' && parts.length === 4) parsed.run = { seed: parts[1].toUpperCase(), options: Number(parts[2]), generations: Number(parts[3]) };
    else if (parts[0] === 'key') parsed.key = parts.slice(1).join(' ');
    else if (parts[0] === 'species') parsed.species = Number(parts[1]);
    else if (parts[0] === 'count') parsed.count = Number(parts[1]);
    else if (parts[0] === 'row' && parts.length === 3 && parts[2].length === size * 2) parsed.rows.set(Number(parts[1]), Buffer.from(parts[2], 'hex'));
    else if (parts[0] === 'dtnr' && parts.length === 9) parsed.dtnr.set(Number(parts[1]), { flags: Number(parts[2]), slots: parts.slice(3).map(Number) });
    else if (parts[0] === 'ddpk' && parts.length === 3 && parts[2].length === XDD.size * 2) parsed.ddpk.set(Number(parts[1]), Buffer.from(parts[2], 'hex'));
  }
  return parsed.run ? parsed : null;
}

// The run's teams from the game's files (parseRunTeams, each already checked against the save's run and the settings):
// `trainers` {key: [six members or null]} for each trainer whose deck a file has, `shadows` {id: member} for the Shadow
// Pokémon (with More Shadow Pokémon's and the Story editor's added ones, which the disc hasn't), and `decks` the XD decks
// shown (Colosseum's one table is [0]).
function runTeams(data, files) {
  const trainers = {}, shadows = {}, decks = [];
  if (data.game === 'colosseum') {
    const file = files.find(each => each.game === 'colosseum');
    if (!file) return { trainers, shadows, decks };
    decks.push(0);
    const rowOf = row => colosseumRowMember(file.rows.get(row) || data.raw.get(row), row);
    for (const trainer of data.trainers) trainers[trainer.key] = Array.from({ length: TEAM }, (_, k) => rowOf(trainer.first + k));
    for (const [id, shadow] of Object.entries(data.shadows)) shadows[id] = rowOf(shadow.member?.row ?? shadow.rows[0]);
    // an extra Shadow Pokémon (More Shadow Pokémon's, the editor's added ones) is a trainer's row the run gave an id
    for (const team of Object.values(trainers))
      for (const member of team) if (member?.shadow && !shadows[member.shadow]) shadows[member.shadow] = member;
    return { trainers, shadows, decks };
  }
  for (const kind of RUN_DECKS) {
    const file = files.find(each => each.game === 'xd' && each.deck === kind);
    if (!file) continue;
    decks.push(kind);
    const rowOf = row => xdRowMember(file.rows.get(row) || data.raw.get(`${kind}:${row}`), row);
    const shadowOf = id => {
      const dark = file.ddpk.get(id);
      if (!dark) return null;
      const member = xdRowMember(file.rows.get(dark.readUInt16BE(XDD.row)) || data.raw.get(`1:${dark.readUInt16BE(XDD.row)}`), dark.readUInt16BE(XDD.row));
      if (!member) return null;
      return { ...member, shadow: id, level: dark[XDD.level] || member.level, shadowMoves: Array.from({ length: 4 }, (_, i) => dark.readUInt16BE(XDD.moves + i * 2)) };
    };
    if (kind === 1) for (const id of file.ddpk.keys()) { const member = shadowOf(id); if (member) shadows[id] = member; }
    for (const trainer of data.trainers) {
      if (trainer.deck !== kind) continue;
      const slots = file.dtnr.get(trainer.index);
      if (!slots) continue;
      trainers[trainer.key] = slots.slots.map((ref, k) => !ref ? null : slots.flags & (1 << k) ? shadows[ref] || null : rowOf(ref));
    }
  }
  return { trainers, shadows, decks };
}

module.exports = { cornerItems, abilityNames, placeName, snagPair, FORMAT, FORMAT_VERSION, TEAM, MAX_SHOP_ITEMS, MAX_PRICE, MAX_VERSIONS, itemPrice, NATURES, STATS, ADDED_SHADOWS, readStoryData, view, normalizeMember,
  addedShadowLimit, takesAddedShadow, learnset, competitiveSets, setKey,
  normalizeVersion, normalizeStore, exportVersion, importVersion, compileEdits, summarize, versionName, newId, colosseumRow, xdRow,
  RUN_DECKS, parseRunTeams, runTeams };
