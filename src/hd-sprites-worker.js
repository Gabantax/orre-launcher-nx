'use strict';

const { parentPort, workerData } = require('node:worker_threads');
const { renderSprites } = require('./pokemon-packs');
const { writeFolder } = require('./hd-sprites');

const { folder, inputs, game } = workerData;
let last = 0;
const result = writeFolder(folder, renderSprites(inputs, { game }), game, (done, total) => {
  const now = Date.now();
  if (done === total || now - last >= 100) {
    parentPort.postMessage({ done, total });
    last = now;
  }
});
parentPort.postMessage({ result });
