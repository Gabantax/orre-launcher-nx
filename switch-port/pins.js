#!/usr/bin/env node
// PORT_CHANNEL=switch (pins.env, 2026-12-20): the pins are pins.env's own, set by hand; see the switch branch below.
// The game pins of pins.env come from the PC launcher's release, never typed by hand: PORT_CHANNEL=stable is the newest
// v*.*.* tag of the upstream launcher, whose src/game-release.json and src/xd-release.json name the games it builds, so the
// Switch has that release's battle version and can play online with it.
//   node pins.js          (setup.sh fetch) fetches the tags (offline: what is here) and writes the pins
//   node pins.js --check  (setup.sh build) no network: STOPS the build (exit 1) when the pins aren't the newest stable release's,
//                         when the game checkout isn't at its pin, or when the game's battle version (host/battleversion.h) isn't the
//                         one the stable release's game has (the room server lets in only the same build: a Beta game mixed into a
//                         stable launcher plays online with nobody). COLO_PINS_FORCE=1 turns the stops into warnings (a Beta test).
//                         COLO_GAME=xd checks XD's checkout, else Colosseum's.
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');

const FILE = path.join(__dirname, 'pins.env');
const UPSTREAM = 'https://github.com/chasem-dev/orre-launcher.git';
const git = (...args) => execFileSync('git', ['-C', path.dirname(__dirname), ...args],
  { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'], timeout: 60000, env: { ...process.env, GIT_TERMINAL_PROMPT: '0' } });
const warn = m => console.error(`pins.js: WARNING: ${m}`);
// in --check a problem stops the build, with its cause and the command that fixes it (COLO_PINS_FORCE=1: a warning)
const stop = (m, fix) => {
  if (process.env.COLO_PINS_FORCE === '1') return warn(`${m} (COLO_PINS_FORCE=1: going on)`);
  console.error(`pins.js: STOP: ${m}\npins.js: fix: ${fix}\npins.js: (a Beta test on purpose: COLO_PINS_FORCE=1 ./setup.sh build)`);
  process.exit(1);
};

const check = process.argv.includes('--check');
let text = fs.readFileSync(FILE, 'utf8');
const get = key => (text.match(new RegExp(`^${key}=(.*)$`, 'm')) || [])[1];
const channel = get('PORT_CHANNEL');
if (channel !== 'stable' && channel !== 'switch') { console.error('pins.js: pins.env PORT_CHANNEL has to be stable or switch'); process.exit(1); }
// PORT_CHANNEL=switch: the Switch port's own release schedule (2026-12-20). The game pins are set by hand in pins.env and are left as
// they are; no comparison with the launcher's stable release or its battle version (online play is only with other Switch builds of
// the same pins). --check stops only when a game checkout is not at its pin.
if (channel === 'switch') {
  if (check) {
    const xdGame = process.env.COLO_GAME === 'xd';
    const dir = path.join(__dirname, 'work', xdGame ? 'pokemon-colosseum-xd' : 'pokemon-colosseum');
    const pin = get(xdGame ? 'XD_PORT_COMMIT' : 'PORT_COMMIT');
    const fix = './setup.sh fetch' + (xdGame ? ' (COLO_GAME=xd)' : '');
    let head = '';
    try { head = execFileSync('git', ['-C', dir, 'rev-parse', 'HEAD'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] }).trim(); }
    catch (e) { stop(`${dir} is no git checkout: ${e.message.split('\n')[0]}`, fix); }
    if (head && head !== pin) stop(`the game checkout is at ${head.slice(0, 8)}, pins.env says ${pin.slice(0, 8)}: the build would mix two games`, fix);
    if (head === pin) console.log(`pins.js: switch channel: game at its pin ${pin.slice(0, 8)}`);
  } else console.log('pins.js: switch channel: pins.env pins kept as they are');
  process.exit(0);
}

// The built game against the stable release's: its checkout is at the pin, and its host/battleversion.h (what the room's build id
// "colosseum-battle-N" is made of) is the one the release's own game commit has, read from the same repository's history.
function gameChecks(tag, colo, xd) {
  const xdGame = process.env.COLO_GAME === 'xd';
  const dir = path.join(__dirname, 'work', xdGame ? 'pokemon-colosseum-xd' : 'pokemon-colosseum');
  const rel = xdGame ? xd : colo, pin = get(xdGame ? 'XD_PORT_COMMIT' : 'PORT_COMMIT');
  const g = (...a) => execFileSync('git', ['-C', dir, ...a], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'], timeout: 60000 });
  const fix = './setup.sh fetch' + (xdGame ? ' (COLO_GAME=xd)' : '');
  if (!fs.existsSync(dir)) return stop(`no game checkout at ${dir}`, fix);
  let head;
  try { head = g('rev-parse', 'HEAD').trim(); } catch (e) { return stop(`${dir} is no git checkout: ${e.message.split('\n')[0]}`, fix); }
  if (head !== pin) stop(`the game checkout is at ${head.slice(0, 8)}, pins.env says ${pin.slice(0, 8)}: the build would mix two games`, fix);
  const version = text => (/^#define COLO_BATTLE_VERSION (\d+)/m.exec(text) || [])[1];
  let built, stable;
  try { built = version(fs.readFileSync(path.join(dir, 'host', 'battleversion.h'), 'utf8')); }
  catch (e) { return stop(`${dir}/host/battleversion.h is not readable: ${e.message}`, fix); }
  try { stable = version(g('show', `${rel.commit}:host/battleversion.h`)); }
  catch (e) { return stop(`${tag}'s game commit ${rel.commit.slice(0, 8)} is not in ${dir} (or has no host/battleversion.h): ${e.message.split('\n')[0]}`, fix); }
  if (!built || !stable) return stop(`no COLO_BATTLE_VERSION in host/battleversion.h (built ${built}, ${tag} ${stable})`, fix);
  if (built !== stable) stop(`the game to build has battle version ${built}, the stable release ${tag} has ${stable}: rooms of the stable launchers (${xdGame ? 'xd' : 'colosseum'}-battle-${stable}) would turn this build away`, `${fix}; a hand-edited ${dir}/host/battleversion.h: git -C ${dir} checkout host/battleversion.h`);
  console.log(`pins.js: ${tag}: game at its pin ${pin.slice(0, 8)}, battle version ${built} = stable's ${stable}`);
}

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
    if (changed.length) stop(`pins.env is not the newest stable release ${tag} (${changed.map(([k]) => `${k}=${get(k)?.slice(0, 8)} vs ${String(pins[k]).slice(0, 8)}`).join(', ')}): online play with it fails`, './setup.sh fetch');
    gameChecks(tag, colo, xd);
  } else {
    for (const [k, v] of changed) {
      if (!/^[\w.]+$/.test(v) || get(k) === undefined) throw new Error(`${k}: bad value or no such line in pins.env`);
      text = text.replace(new RegExp(`^${k}=.*$`, 'm'), `${k}=${v}`);
    }
    if (changed.length) fs.writeFileSync(FILE, text);
    console.log(`pins.js: ${tag}: ${changed.length ? `pins moved (${changed.map(([k]) => k).join(', ')})` : 'pins up to date'}`);
  }
} catch (e) {
  if (check) stop(`cannot compare the pins with the stable release: ${e.message.split('\n')[0]}`, 'git -C .. fetch https://github.com/chasem-dev/orre-launcher.git "refs/tags/v*:refs/tags/v*" (or ./setup.sh fetch)');
  else warn(`${e.message.split('\n')[0]}: pins.env left as it is`);
}
