'use strict';

const { Dex } = require('@pkmn/sim');

// Some forms share their base's moves (Rotom appliances), others have independent
// learnsets (Wormadam cloaks, fused Kyurem). Follow the same chain as move-sources.js.
function inheritsBase(species, generation) {
  const dex = Dex.mod(`gen${generation}`);
  const base = dex.species.get(species.baseSpecies);
  return dex.species.getFullLearnset(species.id).some(entry => entry.species.id === base.id);
}

module.exports = { inheritsBase };
