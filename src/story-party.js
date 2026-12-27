'use strict';

// The Story party: the Pokémon in the player's own save, to battle online with. Each comes along as it is, with its
// moves, nature, IVs and EVs, ability, held item, nickname and Poké Ball, and the game makes it at the room's level
// (host/online.c, its `member` lines). Shadow Pokémon stay home until they're purified: their Shadow moves and heart
// gauge belong to the save they came from.

const fs = require('node:fs');
const path = require('node:path');
const { newestPlain } = require('./gci-save');
const { FIRST_ID, LAST_ID, FIRST_PAST_GAP } = require('./pokemon-packs');
const { speciesToColosseum } = require('./trade-convert');
const xdSave = require('./xd-save');
const formRows = require('./form-rows');
const { MINT_AT, natureOf } = require('./mint-nature');
const pokemonSize = require('./pokemon-size');

const SAVE = 'pokemon_colosseum.dat';
const XD_SAVE = 'PokemonXD.dat';
// A Pokémon of a Pokémon pack's own (src/pokemon-packs.js: the game's empty rows 252 to 276, then 1100 on, past the rows
// kept for later generations): the other player's game wouldn't have it. The later generations' (Colosseum's 413 to
// 519 for the fourth, 520 on for the fifth and sixth and their forms with rows of their own) come along: every game has
// them under their generation's battle rules, and the room's rules say whether they can battle (src/formats.js problems).
const packSpecies = species => (species >= FIRST_ID && species <= LAST_ID) || species >= FIRST_PAST_GAP;
// XD numbers the moves after Gen 3's 354 differently: its own Shadow moves first (355 to 374), then later generations'
// 17 past Colosseum's (host/mechanics.c colo_xd_move). A member goes in Colosseum's numbers, which both games read.
const XD_SHADOW_MOVES = [355, 374], XD_MOVE_SHIFT = 17;
// and its items past Colosseum's from 0x224 on: its own key items, then Diamond and Pearl's 0x2e past Colosseum's
// (host/mechanics.c colo_xd_item)
const XD_NEW_ITEM = 0x252, COLOSSEUM_NEW_ITEM = 0x224;
const PARTY = 0xa8;          // where an unscrambled slot keeps the party (src/gci-save.js)
const PARTY_SIZE = 6;
const POKEMON = 0x138;
const NICKNAME_LENGTH = 10;

// Where a Pokémon keeps each of these (the decomp's PokemonBios, include/game/pokemon_data.h).
const AT = { species: 0x00, rnd: 0x04, ball: 0x0f, trainer: 0x14, nickname: 0x2e, level: 0x60, moves: 0x78, item: 0x88,
  evs: 0x98, ivs: 0xa4, friendship: 0xb0, egg: 0xcb, ability: 0xcc, shadow: 0xd8, heart: 0xdc };

// Its nickname as UTF-16 code units, which go to the game unchanged.
function nicknameUnits(plain, at) {
  const units = [];
  for (let i = 0; i < NICKNAME_LENGTH; i++) {
    const unit = plain.readUInt16BE(at + AT.nickname + i * 2);
    if (!unit) break;
    units.push(unit);
  }
  return units;
}

function readMember(plain, at) {
  const stats = start => Array.from({ length: 6 }, (_, i) => plain.readUInt16BE(at + start + i * 2));
  const units = nicknameUnits(plain, at);
  return {
    species: plain.readUInt16BE(at + AT.species),
    rnd: plain.readUInt32BE(at + AT.rnd),
    trainer: plain.readUInt32BE(at + AT.trainer),
    ball: plain[at + AT.ball],
    ability: plain[at + AT.ability],
    item: plain.readUInt16BE(at + AT.item),
    friendship: plain.readUInt16BE(at + AT.friendship),
    moves: Array.from({ length: 4 }, (_, i) => [plain.readUInt16BE(at + AT.moves + i * 4), plain[at + AT.moves + i * 4 + 3]]),
    ivs: stats(AT.ivs),
    evs: stats(AT.evs),
    nickname: String.fromCharCode(...units),
    nicknameUnits: units,
    level: plain[at + AT.level],
    // A Shadow Pokémon has its Shadow data's number, and a heart gauge that isn't spent (pokemonBiosGetDarkFlag).
    shadow: plain.readUInt16BE(at + AT.shadow) !== 0 && plain.readInt32BE(at + AT.heart) >= 0,
    egg: plain[at + AT.egg] !== 0,
    // the look the Pokémon editor forced on it (src/save-pokemon-edit.js: 'F' 'V' and the form in its last bytes), or null
    variant: forcedVariant(plain, at + 0x135),
    // its spare word, where a mint's nature is kept (src/mint-nature.js)
    amari: plain.readUInt16BE(at + MINT_AT.colosseum),
    // the size kept with it, in hundredths, or null: its personality's
    size: pokemonSize.storedOf(plain.subarray(at, at + POKEMON), 'colosseum')
  };
}
function forcedVariant(bytes, at) { return bytes[at] === 0x46 && bytes[at + 1] === 0x56 ? bytes[at + 2] : null; }

// Personality and trainer ID together: the game's own test for a shiny (pokemonCheckRare).
const isShiny = member => ((member.trainer >>> 16) ^ (member.trainer & 0xffff) ^ (member.rnd >>> 16) ^ (member.rnd & 0xffff)) < 8;
// What a member's game reads of it beyond its numbers: shininess, and its nature (a mint's, else its personality's)
const derived = member => ({ shiny: isShiny(member), nature: natureOf(member.rnd, member.amari) });

// A move of XD's save in Colosseum's numbers; a Shadow move (which a purified Pokémon never has) is none.
function xdMove(move) {
  if (move >= XD_SHADOW_MOVES[0] && move <= XD_SHADOW_MOVES[1]) return 0;
  return move > XD_SHADOW_MOVES[1] ? move - XD_MOVE_SHIFT : move;
}

// An item of XD's save in Colosseum's numbers; one of XD's key items (which nothing holds) is none.
function xdItem(item) {
  if (item < COLOSSEUM_NEW_ITEM) return item;
  return item >= XD_NEW_ITEM ? item - (XD_NEW_ITEM - COLOSSEUM_NEW_ITEM) : 0;
}

// The party in the save of Pokémon XD the game would load (xd-save.js), as readStoryParty gives Colosseum's.
function readXdParty(saveDir) {
  const file = path.join(saveDir, XD_SAVE);
  let data;
  try { data = fs.readFileSync(file); } catch (error) {
    if (error.code === 'ENOENT') return null;
    throw error;
  }
  const pack = xdSave.newestPack(data);
  if (!pack) {
    if (data.subarray(0x6000).some(Boolean)) throw new Error('This save is damaged: neither of its two copies can be read. Restore a backup from the Saves tab.');
    return null;
  }
  const { trainer, party } = xdSave.party(pack.plain);
  const members = [];
  let leftOut = 0, packsLeftOut = 0;
  for (const member of party) {
    if (member.egg) continue;
    if (member.shadow) { leftOut++; continue; }
    // in Colosseum's numbers, as the game's member lines carry them (host/mechanics.c colo_xd_species): the fourth
    // generation's 2 later in XD, past its own Bonsly and Munchlax
    const species = speciesToColosseum('xd', member.species);
    if (packSpecies(species)) { packsLeftOut++; continue; }
    const moves = member.moves.map(([move, ups]) => [xdMove(move), ups]).map(([move, ups]) => (move ? [move, ups] : [0, 0]));
    members.push({ ...member, species, moves, item: xdItem(member.item), ...derived(member) });
  }
  return { trainer, members, leftOut, packsLeftOut, modified: fs.statSync(file).mtimeMs };
}

// The party in the save the game would load, or null when there's no save yet. members are those that can battle;
// leftOut counts the Shadow Pokémon that stay behind, packsLeftOut the Pokémon of Pokémon packs. gameId: whose save
// (games.js), Colosseum's or XD's.
function readStoryParty(saveDir, gameId = 'colosseum') {
  if (gameId === 'xd') return readXdParty(saveDir);
  const file = path.join(saveDir, SAVE);
  let data;
  try { data = fs.readFileSync(file); } catch (error) {
    if (error.code === 'ENOENT') return null;
    throw error;
  }
  let plain;
  try { ({ plain } = newestPlain(data, 'Restore a backup from the Saves tab.')); }
  catch (error) {
    if (error.code === 'NO_PROGRESS') return null;
    throw error;
  }
  const trainer = [];
  for (let i = 0; i < NICKNAME_LENGTH; i++) {
    const unit = plain.readUInt16BE(0x78 + i * 2);
    if (!unit) break;
    trainer.push(unit);
  }
  const members = [];
  let leftOut = 0, packsLeftOut = 0;
  for (let i = 0; i < PARTY_SIZE; i++) {
    const at = PARTY + i * POKEMON;
    if (!plain.readUInt16BE(at)) continue;
    const own = formRows.asRow(plain.subarray(at, at + POKEMON), 'colosseum');   // (a form kept as its base and form: its row, src/form-rows.js)
    const member = { ...readMember(plain, at), species: own.readUInt16BE(0), variant: forcedVariant(own, 0x135) };
    if (member.egg) continue;
    if (member.shadow) { leftOut++; continue; }
    if (packSpecies(member.species)) { packsLeftOut++; continue; }
    members.push({ ...member, ...derived(member) });
  }
  return { trainer: String.fromCharCode(...trainer), members, leftOut, packsLeftOut, modified: fs.statSync(file).mtimeMs };
}

// What goes to the room and on to the other player's game, as numbers in the game's order, and the nickname in hex.
// Each EV at most 252, generation 6's most (the game lets one reach 255, which makes the same stat: a stat counts a
// quarter of its EVs, rounded down), so a story Pokémon is legal under X and Y's rules too.
const EV_MOST = 252;
function wireMember(member) {
  const hex = member.nicknameUnits.map(unit => unit.toString(16).padStart(4, '0')).join('') || '-';
  return [member.species, member.rnd, member.trainer, member.ball, member.ability, member.item, member.friendship,
    ...member.moves.flat(), ...member.ivs, ...member.evs.map(ev => Math.min(ev, EV_MOST)), hex];
}

const WIRE_NUMBERS = 27;
const u32 = value => Number.isInteger(value) && value >= 0 && value <= 0xffffffff;

// A member as it came from the room: the shape only. The game checks every value again when it makes the Pokémon.
function validWireMember(member, species) {
  return Array.isArray(member) && member.length === WIRE_NUMBERS + 1 && member[0] === species
    && member.slice(0, WIRE_NUMBERS).every(u32) && typeof member[WIRE_NUMBERS] === 'string'
    && /^(-|([0-9a-f]{4}){1,10})$/.test(member[WIRE_NUMBERS]);
}

// The game's line for one member of side's party, the look its save forces on it (variant 0-255, or none) and the size
// kept with it (in hundredths, or none): a game from before them reads the line up to the nickname.
function memberLine(side, slot, member, variant = null, size = null) {
  return `member ${side} ${slot} ${member.join(' ')}${Number.isInteger(variant) && variant >= 0 && variant <= 0xff ? ` look=${variant}` : ''}${pokemonSize.valid(size) ? ` size=${size}` : ''}`;
}

// The party's forced looks for the room (src/save-pokemon-edit.js's variants), one for each member, -1 for none; or
// undefined when none is forced, so that a party without any says nothing new.
function wireVariants(members) {
  const looks = members.map(member => (Number.isInteger(member.variant) ? member.variant : -1));
  return looks.some(look => look >= 0) ? looks : undefined;
}

// The party's sizes for the room, as wireVariants: -1 for a member with its personality's.
function wireSizes(members) {
  const sizes = members.map(member => member.size ?? -1);
  return sizes.some(pokemonSize.valid) ? sizes : undefined;
}

module.exports = { PARTY_SIZE, SAVE, XD_SAVE, readStoryParty, readMember, xdMove, xdItem, isShiny, wireMember, wireVariants, wireSizes, validWireMember, memberLine, WIRE_NUMBERS };
