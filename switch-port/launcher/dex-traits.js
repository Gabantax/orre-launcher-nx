#!/usr/bin/env node
// Writes src/host/model/dextraits.h: each Pokémon's Pokédex colour and body shape (National 1-807), for the Pokédex
// page's search. Neither is on the game discs (checked: no byte of the species rows matches the colours) nor in the
// generations files, so they come from PokéAPI's facts table (BSD-3-Clause), never from a game:
//   curl -O https://raw.githubusercontent.com/PokeAPI/pokeapi/master/data/v2/csv/pokemon_species.csv
//   node launcher/dex-traits.js pokemon_species.csv
// Run by hand when the table should change; the header is checked in and the build never fetches anything.
'use strict';
const fs = require('fs'), path = require('path');
const csv = process.argv[2];
if (!csv) { console.error('usage: node dex-traits.js pokemon_species.csv'); process.exit(1); }
const lines = fs.readFileSync(csv, 'utf8').trim().split(/\r?\n/);
const head = lines.shift().split(',');
const col = name => { const i = head.indexOf(name); if (i < 0) throw new Error('no column ' + name); return i; };
const ID = col('id'), COLOUR = col('color_id'), SHAPE = col('shape_id');
const LAST = 807;
const colour = Array(LAST + 1).fill(0), shape = Array(LAST + 1).fill(0);
for (const l of lines) {
  const f = l.split(','), id = +f[ID];
  if (id >= 1 && id <= LAST) { colour[id] = +f[COLOUR] || 0; shape[id] = +f[SHAPE] || 0; }
}
for (let i = 1; i <= LAST; i++)
  if (!(colour[i] >= 1 && colour[i] <= 10 && shape[i] >= 1 && shape[i] <= 14)) throw new Error('no colour or shape for #' + i);
// one letter a Pokémon: 'a' + (id - 1), index 0 unused ('-')
const letters = a => '-' + a.slice(1).map(v => String.fromCharCode(96 + v)).join('');
const wrap = s => s.match(/.{1,100}/g).map(p => '    "' + p + '"').join('\n');
const out = `/* Each Pokémon's Pokédex colour and body shape by National number (1-${LAST}), one letter each: 'a' + the value - 1
 * (DEX_COLOURS / DEX_SHAPES), index 0 unused. Facts from PokéAPI's pokemon_species.csv (color_id, shape_id), not from a
 * game. Written by launcher/dex-traits.js; do not edit.
 *
 * PokéAPI: Copyright (c) 2013-2023 Paul Hallett and PokéAPI contributors, BSD-3-Clause. Redistribution and use in source
 * and binary forms, with or without modification, are permitted provided that the conditions of that licence are met
 * (https://github.com/PokeAPI/pokeapi/blob/master/LICENSE.md). Pokémon and Pokémon character names are trademarks of
 * Nintendo. */
#ifndef DEXTRAITS_H
#define DEXTRAITS_H

enum { DEX_TRAITS_LAST = ${LAST} };
static const char* const DEX_COLOURS[10] = {"Black", "Blue", "Brown", "Gray", "Green", "Pink", "Purple", "Red", "White", "Yellow"};
static const char* const DEX_SHAPES[14] = {"Head", "Serpent", "Fins", "Head and arms", "Head and base", "Bipedal, tailed", "Head and legs",
    "Quadruped", "One pair of wings", "Tentacles", "Multiple bodies", "Bipedal, tailless", "Two pairs of wings", "Insectoid"};
static const char DEX_COLOUR_OF[] =
${wrap(letters(colour))};
static const char DEX_SHAPE_OF[] =
${wrap(letters(shape))};

#endif
`;
const to = path.join(__dirname, 'src', 'host', 'model', 'dextraits.h');
fs.writeFileSync(to, out);
console.log('wrote ' + to);
