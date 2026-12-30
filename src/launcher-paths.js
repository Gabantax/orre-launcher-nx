'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { productName } = require('../package.json');

// An installed game and its tools can contain absolute paths. Open the original
// folder in place, so either channel can update without copying or moving it.
function profile(parent, name, ...previous) {
  const folders = [name, ...previous].map(folder => path.join(parent, folder));
  // Electron may have created an empty profile before the first window opens.
  return folders.find(folder => fs.existsSync(path.join(folder, 'preferences.json'))) ||
    folders.slice(1).find(folder => fs.existsSync(folder)) || folders[0];
}

function configureApp(app, portableRoot) {
  const current = app.getPath('userData');
  const parent = app.getPath('appData');
  // Keep explicit --user-data-dir overrides separate from installed profiles.
  if (!portableRoot && (current !== path.join(parent, productName) || app.commandLine.hasSwitch('user-data-dir'))) return;
  const root = portableRoot || profile(parent, productName, 'colosseum-launcher', 'Colosseum Launcher');
  if (root !== current || portableRoot) {
    const session = portableRoot ? path.join(root, 'Electron') : root;
    fs.mkdirSync(session, { recursive: true });
    app.setPath('userData', root);
    app.setPath('sessionData', session);
  }
}

module.exports = { profile, configureApp };
