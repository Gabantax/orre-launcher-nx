'use strict';

// The nature a mint gave a Pokémon (the game port's host/mints.c): 'M' then the nature in its spare word ("amari":
// Colosseum's 0xD4, XD's 0x0A), which both games read in place of its personality's. A mint leaves the personality as
// it was, so the Pokémon's size, gender and shininess stay; trade-convert.js copies the word with the rest.
const MINT_AT = { colosseum: 0xd4, xd: 0x0a }, MARK = 0x4d, NATURES = 25;

// the nature a mint gave it, from its spare word, or null
const mintedNature = amari => ((amari >>> 8) & 0xff) === MARK && (amari & 0xff) < NATURES ? amari & 0xff : null;
// its nature as the game reads it: the mint's, else its personality's
const natureOf = (rnd, amari) => mintedNature(amari) ?? (rnd >>> 0) % NATURES;
// the spare word for a mint's nature
const mintWord = nature => (MARK << 8) | nature;

module.exports = { MINT_AT, NATURES, mintedNature, natureOf, mintWord };
