'use strict';
// The PC launcher's lists that teambuild.c needs (formats.js's pools, crossplay.js's items and second abilities), as C arrays:
// launcher_tables.h, made by gen.js at each build (and by test/teambuild-test.js), so the Switch's copy can't drift from the PC's.
const path = require('node:path');
module.exports = function tablesHeader(SRC) {
  const formats = require(path.join(SRC, 'formats.js')), crossplay = require(path.join(SRC, 'crossplay.js'));
  const list = (type, name, values) => `static const ${type} ${name}[] = {${values.join(', ')}};`;
  return ["/* made by switch-port/launcher/tables.js from src/formats.js and src/crossplay.js: do not edit */",
    '#pragma once', '#include <stdint.h>',
    list('int', 'RESTRICTED', formats.RESTRICTED), list('int', 'MYTHICAL', formats.MYTHICAL),
    list('int', 'LEGENDARY', formats.LEGENDARY), list('int', 'UBERS', formats.UBERS),
    `static const int16_t CROSS_ITEMS[][2] = {${crossplay.ITEMS.map(([a, b]) => `{${a}, ${b}}`).join(', ')}};`,
    list('int16_t', 'SECOND_ABILITY', [...crossplay.SECOND_ABILITY].sort((a, b) => a - b)), ''].join('\n');
};
