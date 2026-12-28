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

// generations.js speciesChanges' base stats (the battle rules' gen6Stats): those generation 6 raised, as save-pokemon-edit.js
// defaultSpeciesInfo takes them, in the game's numbers and order
function statTables(SRC) {
  const { load } = require(path.join(SRC, 'generations.js')), { gameSpecies } = require(path.join(SRC, 'forms.js'));
  const of = s => [s.hp, s.attack, s.defense, s.spAttack, s.spDefense, s.speed];
  const before = load(4).species, after = load(6).species;
  const raised = Object.keys(before).filter(n => after[n] && String(of(after[n].stats)) !== String(of(before[n].stats)));
  return ['/* {species, its base stats with generation 6\'s} (generations.js), for those that changed */',
    'static const int16_t GEN6_STATS[][7] = {', ...raised.map(n => `    {${[gameSpecies(Number(n)), ...of(after[n].stats)].join(', ')}},`), '};'];
}

// forms.js: what each changing item makes of a Pokémon, and a form's own moves, in the game's (Colosseum's) numbers. The moves
// are asked of its newMoves: a form given nothing to know learns its own (Rotom's), any other swaps the base's for its own
function formTables(SRC) {
  const { CHANGERS, newMoves, gameSpecies } = require(path.join(SRC, 'forms.js'));
  const changers = Object.values(CHANGERS), own = [];
  for (const { forms: [base, ...forms] } of changers) for (const form of forms) {
    const [learnt] = newMoves(base, form, [0, 0, 0, 0]);
    if (learnt) { own.push([form, learnt, 0]); continue; }
    for (let move = 1; move < 1024; move++) { const [now] = newMoves(base, form, [move, 0, 0, 0]); if (now !== move) own.push([form, now, move]); }
  }
  const [appliance, its] = own.find(([, , base]) => !base);
  const plain = changers.find(({ forms }) => forms.includes(appliance)).forms[0];
  return [
    "/* forms.js CHANGERS: the item, and the forms it changes a Pokémon into, its base first */",
    'static const struct { const char* by; int n; int16_t forms[8]; } FORM_CHANGERS[] = {',
    ...changers.map(({ by, forms }) => `    {${JSON.stringify(by)}, ${forms.length}, {${forms.map(gameSpecies).join(', ')}}},`), '};',
    "/* forms.js OWN_MOVES: {form, its own move, the base's in its place (0: a move the form adds)} */",
    'static const int16_t FORM_MOVES[][3] = {', ...own.map(([form, move, base]) => `    {${gameSpecies(form)}, ${move}, ${base}},`), '};',
    `#define FORM_LEFT_WITH ${newMoves(appliance, plain, [its, 0, 0, 0])[0]}   /* what one that forgets its only move knows (Thunder Shock) */`,
  ];
}

module.exports = function tablesHeader(SRC) {
  return ["/* made by switch-port/launcher/tables.js from the launcher's src/ (form-rows, forms, generations, save-pokemon-edit, gen3-save, ds-save, gba-text): do not edit */",
    '#pragma once', '#include <stdint.h>',
    ...saveTables(SRC), ...statTables(SRC), ...formTables(SRC), ''].join('\n');
};
