'use strict';

const { parentPort, workerData } = require('node:worker_threads');
const { makePack } = require('./hero-pronouns');

const { rom, game, pronouns, cacheFolder } = workerData;
parentPort.postMessage(makePack(rom, game, pronouns, cacheFolder));
