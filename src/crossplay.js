'use strict';

// Rooms for both games (src/online.js crossBuildId): the Pokémon a Colosseum game and an XD game make alike.
//
// Both games make both teams from the same `member` lines and play the battle in lockstep, so each value has to mean
// the same to both. The game's host/crossplay.c holds one set of what both games' tables have the same (compared
// from both discs), and both games make every Pokémon by it: a value outside it is put in its place the same way in
// both, and a species outside it is left out of the party. This is the launcher's copy of that set, so that a player
// hears beforehand what their party would lose, rather than battling with something other than what they chose:
// - species 1 to 251 and 277 to 411 (not the empty rows between, the egg's, XD's Poké Spot rows, or a later
//   generation's);
// - moves 1 to 354 (not Colosseum's Shadow moves 355 to 357, XD's 355 to 374, or a later generation's);
// - the third generation's held items a Pokémon can hold (src/formats.js HOLDABLE), the same in both games;
// - the second ability only for a species that has one; balls 1 to 16; IVs up to 31; EVs up to 255 each and 510 in
//   all; friendship up to 255; PP Ups up to 3; nickname letters both games take (src/team-sets.js nicknameLetter).
// A member's numbers are src/story-party.js wireMember's.
//
// Under Pokémon Platinum's battle rules both games take the fourth generation's from the room's rules file and play
// it by the same code (host/crossplay.c), so the set has its Pokémon (413 to 519), moves (358 to 470) and held items
// (src/formats.js laterItem) too, and a second ability wherever the fourth generation gives the species one (options
// `later` and `secondAbility`).

const SPECIES = [[1, 251], [277, 411]];
const LAST_MOVE = 354;
// The Shadow moves of either game: Colosseum's 355 to 357 (Shadow Rush and two without names), XD's 355 to 374.
const SHADOW_MOVES = [355, 374];
// host/crossplay.c ITEMS: src/formats.js HOLDABLE, which both games' item tables have alike.
const ITEMS = [[1, 51], [63, 71], [73, 81], [83, 86], [93, 98], [103, 104], [106, 111], [133, 174], [179, 225], [254, 258]];
// host/crossplay.c SECOND_ABILITY: the species with a second ability, in both games' tables alike.
const SECOND_ABILITY = new Set([
  19, 20, 23, 24, 50, 51, 54, 55, 58, 59, 60, 61, 62, 63, 64, 65, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84,
  85, 88, 89, 95, 98, 99, 100, 101, 104, 105, 108, 111, 112, 113, 118, 119, 120, 121, 131, 138, 139, 140, 141, 142,
  143, 161, 162, 163, 164, 165, 166, 167, 168, 170, 171, 175, 176, 177, 178, 183, 184, 185, 186, 190, 193, 194, 195,
  199, 203, 206, 207, 208, 209, 210, 211, 214, 215, 218, 219, 222, 225, 226, 227, 228, 229, 242, 295, 296, 297, 298,
  299, 300, 313, 314, 320, 326, 327, 332, 333, 334, 335, 336, 337, 338, 350, 351, 352, 355, 363, 367, 368, 381, 382,
  383, 384, 386, 392, 393, 394]);
const BALLS = 16, IV_MOST = 31, EV_MOST = 255, EV_TOTAL = 510, PP_UPS = 3;

const within = (ranges, id) => Number.isInteger(id) && ranges.some(([first, last]) => id >= first && id <= last);
const isSpecies = id => within(SPECIES, id);
const isMove = id => Number.isInteger(id) && id >= 1 && id <= LAST_MOVE;
const isShadowMove = id => Number.isInteger(id) && id >= SHADOW_MOVES[0] && id <= SHADOW_MOVES[1];
const isItem = id => within(ITEMS, id);
const LATER_SPECIES = [413, 519], LATER_MOVES = [358, 470], LATER_ITEMS = [0x224, 0x289], ENIGMA_BERRY = 175;
const GEN6_SPECIES = [520, 791], GEN6_MOVES = [471, 624], GEN6_ITEMS = [0x28a, 0x2eb];
// generation 7's Pokémon and forms, moves, and items (its Pokémon's Z-Crystals, then its held items: src/formats.js)
const GEN7_SPECIES = [792, 887], GEN7_MOVES = [625, 745], GEN7_Z_ITEMS = [0x2ec, 0x2f7], GEN7_ITEMS = [0x2f8, 0x30f];
const FAIRY_MOVES = [577, 580, 586, 587, 588, 608, 611];
const isLaterSpecies = id => within([LATER_SPECIES], id);
const isLaterMove = id => within([LATER_MOVES], id);
const isLaterItem = id => id === ENIGMA_BERRY || within([LATER_ITEMS], id);
const isGen6Species = id => within([GEN6_SPECIES], id);
const isGen6Move = id => within([GEN6_MOVES], id);
const isGen6Item = id => within([GEN6_ITEMS], id);
const isGen7Species = id => within([GEN7_SPECIES], id);
const isGen7Move = id => within([GEN7_MOVES], id);
const isFairyMove = id => FAIRY_MOVES.includes(id);
const hasSecondAbility = species => SECOND_ABILITY.has(species);
// host/online.c nickname_letter, which both games share
const isLetter = code => (code >= 0x20 && code <= 0x7e) || (code >= 0xa0 && code <= 0x17f) || code === 0x2640 || code === 0x2642 || (code >= 0x3041 && code <= 0x30fe);

// Why one Pokémon can't battle as it is in a room for both games: [] when it can. `species` is its species, `wire` its
// member numbers (or null for a species alone), `shadow` whether it's a Shadow Pokémon. `names` as formats.problems's.
// options: `later` (Gen 4 rules), `gen6` (Gen 6 rules: Gen 5-6 species/moves/items), `fairy` (Fairy moves),
// `gen6Items` (Gen 6 held items mechanic), `megaItems` and `zItems` (the Mega Stones and orbs, the Z-Crystals: with Mega Evolution or Z-Moves on), `hiddenAbilities` (ability slot 2), `secondAbility`, `hiddenAbility`,
// `gen7` (Sun and Moon's rules: Gen 7 species and moves), `gen7Items` (Gen 7 held items mechanic).
function memberProblems(species, wire, names = {}, shadow = false, { later = false, gen6 = false, fairy = false, gen6Items = false, megaItems = false, zItems = false, hiddenAbilities = false, secondAbility = null, hiddenAbility = null, gen7 = false, gen7Items = false } = {}) {
  const name = names.species?.(species) || `Pokémon #${species}`;
  const itemName = id => names.item?.(id) || `item #${id}`, moveName = id => names.move?.(id) || `move #${id}`;
  if (shadow) return [`${name} is a Shadow Pokémon: it stays home until it's purified.`];
  if (!isSpecies(species) && !(later && isLaterSpecies(species)) && !(gen6 && isGen6Species(species)) && !(gen7 && isGen7Species(species)))
    return [`${name} isn't a Pokémon both games have.`];
  if (!wire) return [];
  const out = [];
  const [, , , ball, ability, item, friendship] = wire;
  const moves = [wire[7], wire[9], wire[11], wire[13]].filter(move => move);
  const seen = new Set();
  for (const move of moves) {
    // (under Platinum's rules Colosseum's numbers go on past its Shadow moves: 358 on are the fourth generation's)
    const okLater = (later && isLaterMove(move)) || (gen6 && isGen6Move(move)) || (gen7 && isGen7Move(move)) || (fairy && isFairyMove(move));
    if (isShadowMove(move) && !okLater) out.push(`${name} knows a Shadow move (${moveName(move)}): rooms for both games have none.`);
    else if (!isMove(move) && !okLater) out.push(`${name} knows ${moveName(move)}, which the other game doesn't have.`);
    else if (seen.has(move)) out.push(`${name} knows ${moveName(move)} twice.`);
    seen.add(move);
  }
  if (item && !isItem(item) && !(later && isLaterItem(item)) && !((gen6 || gen6Items) && isGen6Item(item))
    && !(megaItems && item >= 0x2a5 && item <= 0x2d5) && !(zItems && item >= 0x2d6 && item <= 0x2eb)
    && !(zItems && within([GEN7_Z_ITEMS], item)) && !(gen7Items && within([GEN7_ITEMS], item)))
    out.push(`${name} holds ${itemName(item)}, which the other game doesn't have as a held item.`);
  const second = (later || gen6 || gen7) && secondAbility ? secondAbility(species) : hasSecondAbility(species);
  const hidden = hiddenAbilities && hiddenAbility ? hiddenAbility(species) : false;
  if (ability && !(ability === 1 && second) && !(ability === 2 && hidden))
    out.push(ability === 2 ? `${name} doesn't have that hidden ability in this room.` : `${name} has a second ability its species doesn't have.`);
  if (!(ball >= 1 && ball <= BALLS)) out.push(`${name} is in a ball the other game doesn't have.`);
  const evs = wire.slice(21, 27), ivs = wire.slice(15, 21);
  if (evs.some(ev => !(ev >= 0 && ev <= EV_MOST)) || evs.reduce((sum, ev) => sum + ev, 0) > EV_TOTAL)
    out.push(`${name} has more EVs than a Pokémon can have (${EV_MOST} in a stat, ${EV_TOTAL} in all).`);
  if (ivs.some(iv => !(iv >= 0 && iv <= IV_MOST))) out.push(`${name} has an IV above ${IV_MOST}.`);
  if ([wire[8], wire[10], wire[12], wire[14]].some(ups => !(ups >= 0 && ups <= PP_UPS))) out.push(`${name} has more than ${PP_UPS} PP Ups on a move.`);
  if (!(friendship >= 0 && friendship <= 255)) out.push(`${name}'s friendship is more than 255.`);
  const hex = typeof wire[27] === 'string' && wire[27] !== '-' ? wire[27] : '';
  const units = (hex.match(/.{4}/g) || []).map(unit => parseInt(unit, 16));
  if (units.some(unit => !isLetter(unit))) out.push(`${name}'s nickname has a letter the games can't show.`);
  return out;
}

// Why a party (species, and members as wireMember's, or null) can't battle in a room for both games.
function problems(party, members = null, names = {}, options = {}) {
  const out = [];
  (Array.isArray(party) ? party : []).forEach((species, slot) => {
    if (!species) return;
    out.push(...memberProblems(species, Array.isArray(members) ? members[slot] || null : null, names, false, options));
  });
  return [...new Set(out)];
}

// A Story party in a room for both games (src/story-party.js readStoryParty's members): those that can go as they
// are, and why each of the others stays home, as Shadow Pokémon do. options as memberProblems's.
function storyMembers(members, wireMember, names = {}, options = {}) {
  const kept = [], leftOut = [];
  for (const member of members) {
    const why = memberProblems(member.species, wireMember(member), names, Boolean(member.shadow), options);
    if (why.length) leftOut.push({ member, why });
    else kept.push(member);
  }
  return { kept, leftOut };
}

module.exports = { SPECIES, LAST_MOVE, SHADOW_MOVES, ITEMS, SECOND_ABILITY, LATER_SPECIES, LATER_MOVES, LATER_ITEMS, GEN6_SPECIES, GEN6_MOVES, GEN6_ITEMS, GEN7_SPECIES, GEN7_MOVES, GEN7_Z_ITEMS, GEN7_ITEMS, FAIRY_MOVES,
  isSpecies, isMove, isShadowMove, isItem, isLaterSpecies, isLaterMove, isLaterItem, isGen6Species, isGen6Move, isGen6Item, isGen7Species, isGen7Move, isFairyMove, hasSecondAbility,
  isLetter, memberProblems, problems, storyMembers };
