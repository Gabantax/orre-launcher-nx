#!/usr/bin/env node
// The game pins of pins.env come from the PC launcher's release, never typed by hand: PORT_CHANNEL=stable is the newest
// v*.*.* tag of the upstream launcher, whose src/game-release.json and src/xd-release.json name the games it builds, so the
// Switch has that release's battle version and can play online with it.
//   node pins.js          (setup.sh fetch) fetches the tags (offline: what is here) and writes the pins
//   node pins.js --check  (setup.sh build) no network: warns when the pins aren't the newest stable release's
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');

const FILE = path.join(__dirname, 'pins.env');
const UPSTREAM = 'https://github.com/chasem-dev/orre-launcher.git';
const git = (...args) => execFileSync('git', ['-C', path.dirname(__dirname), ...args],
  { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'], timeout: 60000, env: { ...process.env, GIT_TERMINAL_PROMPT: '0' } });
const warn = m => console.error(`pins.js: WARNING: ${m}`);

const check = process.argv.includes('--check');
let text = fs.readFileSync(FILE, 'utf8');
const get = key => (text.match(new RegExp(`^${key}=(.*)$`, 'm')) || [])[1];
if (get('PORT_CHANNEL') !== 'stable') { console.error('pins.js: pins.env PORT_CHANNEL has to be stable'); process.exit(1); }

try {
  if (!check) {
    try { git('fetch', '-q', '--no-tags', UPSTREAM, 'refs/tags/v*:refs/tags/v*'); }   // (release tags only: upstream's beta tag moves)
    catch { warn(`no connection to ${UPSTREAM}: taking the newest release tag already here`); }
  }
  const tag = git('tag', '-l', 'v*', '--sort=-v:refname').split('\n').find(t => /^v\d+\.\d+\.\d+$/.test(t));
  if (!tag) throw new Error('no release tag (v*.*.*) here');
  const release = name => JSON.parse(git('show', `${tag}:src/${name}.json`));
  const colo = release('game-release'), xd = release('xd-release');
  const pins = { PORT_COMMIT: colo.commit, DECOMP_COMMIT: colo.decomp, XD_PORT_COMMIT: xd.commit, XD_DECOMP_COMMIT: xd.decomp,
    STABLE_TAG: tag, STABLE_COMMIT: git('rev-parse', `${tag}^{commit}`).trim() };
  const changed = Object.entries(pins).filter(([k, v]) => get(k) !== v);
  if (colo.commit !== xd.commit) warn(`${tag} builds the two games from different commits: the Orre Launcher takes Colosseum's feature gates for both`);
  if (check) {
    if (changed.length) warn(`pins.env is not the newest stable release ${tag} (${changed.map(([k]) => k).join(', ')}): online play with it fails. Run ./setup.sh fetch`);
  } else {
    for (const [k, v] of changed) {
      if (!/^[\w.]+$/.test(v) || get(k) === undefined) throw new Error(`${k}: bad value or no such line in pins.env`);
      text = text.replace(new RegExp(`^${k}=.*$`, 'm'), `${k}=${v}`);
    }
    if (changed.length) fs.writeFileSync(FILE, text);
    console.log(`pins.js: ${tag}: ${changed.length ? `pins moved (${changed.map(([k]) => k).join(', ')})` : 'pins up to date'}`);
  }
} catch (e) {
  warn(`${e.message.split('\n')[0]}: pins.env left as it is`);
}
