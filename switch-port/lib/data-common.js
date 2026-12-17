'use strict';
// What the *-data.js files (import, story, team, walks) share: where the launcher's source is, and how a tab-separated line is made.
const fs = require('node:fs');
const path = require('node:path');

// The launcher at the game's pin (work/launcher-src), else this checkout's src/. `need` is a file the pin must have to be used
// (walks-data.js: the pin may be older than the Pokédex's walks); `repo` a launcher checkout that overrides both (teambuild-test.js).
function launcherSrc({ need, repo } = {}) {
  if (repo) return path.join(repo, 'src');
  const pinned = path.join(__dirname, '..', 'work', 'launcher-src', 'src');
  return fs.existsSync(need ? path.join(pinned, need) : pinned) ? pinned : path.join(__dirname, '..', '..', 'src');
}

// A cell must not hold a tab or line break: the C side splits on them. `drop` also takes out characters a sub-list uses.
const clean = (text, drop = '') => String(text ?? '').replace(new RegExp(`[\\t\\r\\n${drop}]`, 'g'), ' ');

// One data line from its cells
const row = (...cells) => cells.map(c => clean(c)).join('\t');

module.exports = { launcherSrc, clean, row };
