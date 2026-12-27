'use strict';
// The PC launcher's lists that teambuild.c and importds.c need (the form rows, the growth rates, the save's block orders,
// the GBA characters), as C arrays: launcher_tables.h, made by gen.js at each build (and by the tests), so the Switch's copy
// can't drift from the PC's.
const fs = require('node:fs');
const path = require('node:path');

// A table of u16 numbers as C rows of 16, in the hex the games' own code uses
const hexRows = values => values.map((v, i) => `${i % 16 ? ' ' : '\n    '}0x${v.toString(16)},`).join('');

// The lists that have a C struct or a use of their own: each one's source file is the only place its values are written
function saveTables(SRC) {
  const { FORMS } = require(path.join(SRC, 'form-rows.js'));
  const { GROWTH } = require(path.join(SRC, 'save-pokemon-edit.js')), gen3 = require(path.join(SRC, 'gen3-save.js'));
  const { ORDERS } = require(path.join(SRC, 'ds-save.js')), gbaText = require(path.join(SRC, 'gba-text.js'));
  // (the GBA's orders say which block lies at each place, the DS's where each block G A E M = 0 1 2 3 lies: the same orders inverted)
  gen3.ORDERS.forEach((order, i) => { if ([...'GAEM'].map(c => order.indexOf(c)).join() !== ORDERS[i].join()) throw new Error(`gen3-save.js and ds-save.js disagree on block order ${i}`); });
  return [
    '/* growth rates: the index save-pokemon-edit.js GROWTH gives, which the team data keeps (importds.c has the same) */',
    `static const char* const GROWTH_NAMES[${GROWTH.length}] = {${GROWTH.map(g => JSON.stringify(g)).join(', ')}};`,
    '/* form-rows.js FORMS: {row (Colosseum\'s numbers), national, form} */',
    'static const int16_t FORMS[][3] = {', ...FORMS.map(([row, national, form]) => `    {${row}, ${national}, ${form}},`), '};',
    "/* gen3-save.js ORDERS (the block at each place, by letter) and ds-save.js ORDERS (the place of each block) */",
    `static const char* const G3_ORDERS[24] = {${gen3.ORDERS.map(o => JSON.stringify(o)).join(', ')}};`,
    `static const uint8_t DS_ORDERS[24][4] = {${ORDERS.map(o => `{${o.join(', ')}}`).join(', ')}};`,
    "/* gba-text.js: a GBA code to the game's character, 0 none, 0xFEFE a mark the game keeps apart */",
    `static const uint16_t GBA_WESTERN[256] = {${hexRows(gbaText.WESTERN)}\n};`,
    `static const uint16_t GBA_JAPANESE[256] = {${hexRows(gbaText.JAPANESE)}\n};`,
  ];
}

module.exports = function tablesHeader(SRC) {
  return ["/* made by switch-port/launcher/tables.js from the launcher's src/ (form-rows, save-pokemon-edit, gen3-save, ds-save, gba-text): do not edit */",
    '#pragma once', '#include <stdint.h>',
    ...saveTables(SRC), ''].join('\n');
};
