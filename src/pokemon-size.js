'use strict';

// A Pokémon's size (the game's host/pokemonsize.c, with Pokémon sizes on): it is drawn in battle at a scale of its own,
// in hundredths from 0.30x to 2.00x. The Pokémon editor can set one, kept with the Pokémon in three bytes the games
// never use, just before the forced variant's (src/save-pokemon-edit.js): Colosseum's 0x132-0x134 of its 0x138, XD's
// 0xBE-0xC0 of its 0xC4, 'S' 'Z' then the scale. A Pokémon without them has the size its personality gives it, worked
// out here exactly as the game does: murmur3's finaliser mixes the personality, which picks a size at ODDS and a place
// among that size's ODDS[size] * 1000 places, and START says where each hundredth's places begin (the game's table,
// from its tools/pokemon_size_table.c: keep the two the same). Loaded by the main process and, as
// window.coloPokemonSize, by the Pokémon editor (src/pokemon-editor.js).
(function (root) {
  const LOWEST = 30, HIGHEST = 200;
  const SIZE_AT = { colosseum: 0x132, xd: 0xbe }, MARK = [0x53, 0x5a];
  // each size's first scale, and one past the last; its odds out of 1000; its name
  const FIRST = [LOWEST, 49, 67, 85, 116, 144, 172, HIGHEST + 1];
  const ODDS = [10, 30, 110, 700, 110, 30, 10];
  const NAMES = ['Minuscule', 'Tiny', 'Small', 'Normal', 'Big', 'Humongous', 'Gigantic'];
  // the very ends' own names, each 1 in 1000
  const END_NAMES = { [LOWEST]: 'Microscopic', [HIGHEST]: 'Gargantuan' };
  const START = [
    0, 1000, 1220, 1460, 1723, 2010, 2325, 2668, 3042, 3450, 3893, 4376,
    4899, 5468, 6084, 6751, 7472, 8252, 9093, 0, 879, 1814, 2808, 3866,
    4992, 6194, 7478, 8850, 10321, 11898, 13594, 15420, 17390, 19518, 21824, 24324,
    27042, 0, 3176, 6539, 10107, 13898, 17936, 22247, 26860, 31806, 37124, 42852,
    49037, 55729, 62982, 70857, 79422, 88747, 98912, 0, 12314, 26139, 41542, 58572,
    77262, 97621, 119629, 143236, 168357, 194870, 222619, 251411, 281026, 311217, 341721, 372263,
    402570, 432372, 461421, 489485, 516367, 541899, 565950, 588424, 609260, 628429, 645931, 661789,
    676047, 688762, 0, 9991, 18990, 27100, 34418, 41028, 47009, 52431, 57358, 61847,
    65948, 69709, 73170, 76371, 79344, 82120, 84728, 87192, 89536, 91780, 93943, 96042,
    98092, 100107, 102098, 104075, 106047, 108020, 0, 1931, 3759, 5490, 7131, 8687,
    10164, 11568, 12902, 14172, 15380, 16532, 17631, 18679, 19680, 20637, 21552, 22428,
    23267, 24071, 24842, 25581, 26291, 26972, 27627, 28256, 28860, 29442, 0, 592,
    1155, 1691, 2202, 2688, 3151, 3590, 4008, 4405, 4783, 5141, 5480, 5802,
    6108, 6397, 6671, 6931, 7177, 7409, 7629, 7837, 8033, 8219, 8394, 8559,
    8715, 8862, 9000
  ];

  const valid = hundredths => Number.isInteger(hundredths) && hundredths >= LOWEST && hundredths <= HIGHEST;

  // the scale a personality gives, in hundredths
  function fromPersonality(rnd) {
    let h = rnd >>> 0;
    h = (h ^ (h >>> 16)) >>> 0; h = Math.imul(h, 0x85ebca6b) >>> 0;
    h = (h ^ (h >>> 13)) >>> 0; h = Math.imul(h, 0xc2b2ae35) >>> 0;
    h = (h ^ (h >>> 16)) >>> 0;
    let roll = h % 1000, size = 0;
    while (roll >= ODDS[size]) roll -= ODDS[size++];
    const k = roll * 1000 + Math.floor(h / 1000) % 1000;
    let v = FIRST[size];
    while (v + 1 < FIRST[size + 1] && k >= START[v + 1 - LOWEST]) v++;
    return v;
  }

  // the name of a scale's size ('Big'), or the very ends' own
  function nameOf(hundredths) {
    if (END_NAMES[hundredths]) return END_NAMES[hundredths];
    let size = 0;
    while (hundredths >= FIRST[size + 1]) size++;
    return NAMES[size];
  }

  // the scale kept in a Pokémon's bytes (the game's roll or the editor's), or null
  function storedOf(bytes, game) {
    const at = SIZE_AT[game];
    return bytes[at] === MARK[0] && bytes[at + 1] === MARK[1] && valid(bytes[at + 2]) ? bytes[at + 2] : null;
  }

  // give a Pokémon's bytes a scale (null: its personality's again)
  function writeStored(bytes, game, hundredths) {
    const at = SIZE_AT[game];
    if (!valid(hundredths)) bytes.fill(0, at, at + 3);
    else { bytes[at] = MARK[0]; bytes[at + 1] = MARK[1]; bytes[at + 2] = hundredths; }
  }

  const api = { LOWEST, HIGHEST, valid, fromPersonality, nameOf, storedOf, writeStored };
  if (typeof module === 'object' && module.exports) module.exports = api;
  else root.coloPokemonSize = api;
})(typeof globalThis === 'object' ? globalThis : this);
