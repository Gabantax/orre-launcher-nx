'use strict';

// Some forms share their base's moves (Rotom appliances), others have independent
// learnsets (Wormadam cloaks, fused Kyurem). Follow the same chain as move-sources.js.
function inheritsBase(species, generation) {
  const { Dex } = require('@pkmn/sim');
  const dex = Dex.mod(`gen${generation}`);
  const base = dex.species.get(species.baseSpecies);
  return dex.species.getFullLearnset(species.id).some(entry => entry.species.id === base.id);
}

// Showdown merges every form's level-up moves onto the base species for form-changeable
// Pokémon (Deoxys, Shaymin, Hoopa) so competitive legality checks allow moves learned in
// another form. Keep those merged pools in *-learnsets.json, but give each form its own
// in-game level-up table in gen6.json and gen7.json so leveling up only offers that form's
// moves (PokeAPI / ORAS & USUM tables).
const FORM_LEVEL_UP_COMMON = {
  Deoxys: [[1, 35], [1, 43], [7, 101], [13, 100], [19, 282], [25, 228], [31, 94], [37, 289], [43, 375], [49, 428], [55, 322], [61, 105], [67, 354], [73, 63]],
  'Deoxys-Attack': [[1, 35], [1, 43], [7, 101], [13, 100], [19, 269], [25, 228], [31, 94], [37, 276], [43, 375], [49, 428], [55, 322], [61, 192], [67, 354], [73, 63]],
  'Deoxys-Defense': [[1, 35], [1, 43], [7, 101], [13, 100], [19, 282], [25, 191], [31, 94], [37, 289], [43, 375], [49, 428], [55, 133], [55, 334], [61, 105], [67, 354], [73, 68], [73, 243]],
  'Deoxys-Speed': [[1, 35], [1, 43], [7, 101], [13, 104], [19, 282], [25, 228], [31, 94], [37, 129], [43, 375], [49, 428], [55, 97], [61, 105], [67, 354], [73, 245]],
  Shaymin: [[1, 74], [10, 345], [19, 73], [28, 235], [37, 230], [46, 363], [55, 388], [64, 312], [73, 412], [82, 186], [91, 361], [100, 465]],
  'Shaymin-Sky': [[1, 74], [10, 345], [19, 73], [28, 98], [37, 230], [46, 363], [55, 388], [64, 403], [73, 412], [82, 186], [91, 437], [100, 465]],
  'Hoopa-Unbound': [[1, 93], [1, 194], [1, 271], [1, 502], [1, 621], [6, 310], [10, 277], [15, 113], [19, 60], [25, 285], [29, 470], [29, 471], [46, 282], [50, 433], [50, 472], [55, 399], [75, 94]]
};

const FORM_LEVEL_UP_BY_GEN = {
  6: {
    ...FORM_LEVEL_UP_COMMON,
    Hoopa: [[1, 93], [1, 194], [1, 271], [1, 502], [1, 593], [6, 310], [10, 277], [15, 60], [15, 113], [25, 285], [29, 470], [29, 471], [35, 566], [46, 428], [50, 433], [50, 472], [55, 247], [68, 417], [75, 94]]
  },
  7: {
    ...FORM_LEVEL_UP_COMMON,
    Hoopa: [[1, 93], [1, 194], [1, 271], [1, 502], [1, 593], [6, 310], [10, 277], [15, 113], [19, 60], [25, 285], [29, 470], [29, 471], [35, 566], [46, 428], [50, 433], [50, 472], [55, 247], [68, 417], [75, 94]]
  }
};

function formLevelUp(name, generation) {
  const list = FORM_LEVEL_UP_BY_GEN[generation]?.[name];
  return list ? list.map(([level, move]) => [level, move]) : null;
}

module.exports = { inheritsBase, formLevelUp };
