'use strict';
// The PC launcher's lists that teambuild.c and importds.c need (formats.js's pools, crossplay.js's items and second abilities,
// the mechanics, the form rows, the growth rates, the save's block orders, the GBA characters), as C arrays: launcher_tables.h,
// made by gen.js at each build (and by the tests), so the Switch's copy can't drift from the PC's.
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

// How each Pokémon could have come by its moves, per battle rules' generation: the learnset files' SOURCES (scripts/generation-data/
// move-sources.js, from Pokémon Showdown's data), one compact line per species, which movesources.h reads as the files' own parse() does.
function moveSourceLines(SRC, gen) {
  const text = fs.readFileSync(path.join(SRC, `gen${gen}-learnsets.js`), 'utf8');
  const start = text.indexOf('const SOURCES = {');
  const end = text.indexOf('\n  };', start);
  if (start < 0 || end < 0) return [];   // (a launcher from before "the moves together": the check finds no data and takes every set)
  const table = vm.runInNewContext(`(${text.slice(start + 'const SOURCES = '.length, end + 4)})`);
  return Object.entries(table).map(([id, line]) => {
    if (!/^[0-9a-zA-Z;,.^<=/:! -]*$/.test(line)) throw new Error(`gen${gen}-learnsets.js: a source line with a character a C string would need to escape (${id})`);
    return [Number(id), line];
  }).sort((a, b) => a[0] - b[0]);
}
const GENERATIONS = [3, 4, 6, 7];

// A table of u16 numbers as C rows of 16, in the hex the games' own code uses
const hexRows = values => values.map((v, i) => `${i % 16 ? ' ' : '\n    '}0x${v.toString(16)},`).join('');

// The lists that have a C struct or a use of their own: each one's source file is the only place its values are written
function saveTables(SRC) {
  const { MECHANICS } = require(path.join(SRC, 'mechanics.js')), { FORMS } = require(path.join(SRC, 'form-rows.js'));
  const { GROWTH } = require(path.join(SRC, 'save-pokemon-edit.js')), gen3 = require(path.join(SRC, 'gen3-save.js'));
  const { ORDERS } = require(path.join(SRC, 'ds-save.js')), gbaText = require(path.join(SRC, 'gba-text.js'));
  // (the GBA's orders say which block lies at each place, the DS's where each block G A E M = 0 1 2 3 lies: the same orders inverted)
  gen3.ORDERS.forEach((order, i) => { if ([...'GAEM'].map(c => order.indexOf(c)).join() !== ORDERS[i].join()) throw new Error(`gen3-save.js and ds-save.js disagree on block order ${i}`); });
  return [
    '/* growth rates: the index save-pokemon-edit.js GROWTH gives, which the team data keeps (importds.c has the same) */',
    `static const char* const GROWTH_NAMES[${GROWTH.length}] = {${GROWTH.map(g => JSON.stringify(g)).join(', ')}};`,
    "/* mechanics.js MECHANICS in its order: a bit of the game's features (-1: none, the launcher's own), the generation whose rules have it, whether the game's engine plays it */",
    'static const struct { const char* id; const char* name; int bit, gen, engine; } MECH[] = {',
    ...MECHANICS.map(m => `    {${JSON.stringify(m.id)}, ${JSON.stringify(m.name)}, ${m.bit ?? -1}, ${m.generation}, ${m.engine ? 1 : 0}},`), '};',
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
  const formats = require(path.join(SRC, 'formats.js')), crossplay = require(path.join(SRC, 'crossplay.js'));
  const list = (type, name, values) => `static const ${type} ${name}[] = {${values.join(', ')}};`;
  return ["/* made by switch-port/launcher/tables.js from the launcher's src/ (formats, crossplay, mechanics, form-rows, gen3-save, ds-save, gba-text, ...): do not edit */",
    '#pragma once', '#include <stdint.h>',
    list('int', 'RESTRICTED', formats.RESTRICTED), list('int', 'MYTHICAL', formats.MYTHICAL),
    list('int', 'LEGENDARY', formats.LEGENDARY), list('int', 'UBERS', formats.UBERS),
    `static const int16_t CROSS_ITEMS[][2] = {${crossplay.ITEMS.map(([a, b]) => `{${a}, ${b}}`).join(', ')}};`,
    list('int16_t', 'SECOND_ABILITY', [...crossplay.SECOND_ABILITY].sort((a, b) => a - b)),
    ...saveTables(SRC),
    `#define CROSS_BALLS ${/const BALLS = (\d+)/.exec(fs.readFileSync(path.join(SRC, 'crossplay.js'), 'utf8'))[1]}   /* crossplay.js's (it doesn't export it) */`,
    '/* movesources.h: the learnset files\' sources, per battle rules (3, 4, 6, 7) */',
    'typedef struct { int id; const char* line; } MsLine;',
    ...GENERATIONS.flatMap(gen => { const lines = moveSourceLines(SRC, gen);
      return [`static const MsLine MS_LINES_${gen}[] = {`, '  {0, ""},', ...lines.map(([id, line]) => `  {${id}, "${line}"},`), '};'];
    }), ''].join('\n');
};
