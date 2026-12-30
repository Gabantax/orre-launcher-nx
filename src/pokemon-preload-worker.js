'use strict';

// Decode disc sprites and build learnsets away from Electron's UI thread. Each disc is optional
// and can still be read on demand if it was unavailable at startup.
const { parentPort, workerData } = require('node:worker_threads');
const { readPokedex } = require('./pokedex');
const { discs, settings, looks } = workerData;
for (const rom of Object.values(discs)) {
  try {
    const sprites = new Map(), shinySprites = new Map();
    const species = readPokedex(rom, sprites, shinySprites);
    parentPort.postMessage({ rom, species, sprites, shinySprites });
  } catch (_) { /* retry on demand */ }
}
if (discs.colosseum) {
  const rom = discs.colosseum;
  try { parentPort.postMessage({ rom, battle: require('./battle-data').readBattleData(rom) }); }
  catch (_) { /* the editor also supports an XD-only setup */ }
  try {
    const packs = require('./pokemon-packs');
    const tables = packs.readGameTables(rom), built = require('./generations').build(tables, settings);
    const fromGenerations = packs.generationPokemon(tables, built, looks);
    // Structured cloning alone would turn the binary rows into Uint8Arrays without Buffer read methods.
    const preview = require('node:v8').serialize({ built, fromGenerations });
    parentPort.postMessage({ rom, preview }, [preview.buffer]);
  } catch (_) { /* retry on demand */ }
}
