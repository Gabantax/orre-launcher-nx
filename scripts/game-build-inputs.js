'use strict';

// Plans which (OS, game) builds game-build.yml actually needs to run.
// Uses an explicit allowlist of the files smoke-build-tools.js and the game build read,
// with LF-normalized hashing so Linux, macOS and Windows produce identical cache keys.
// Supports reusing passed builds from:
//   1. main's Actions cache (game-build-passed-v2-<game>-<os|all>-<hash>), and
//   2. same-repo pull request Game build runs whose "Verified <key>" steps already passed
//      for the exact same hash (promoted into main's cache on merge so Refresh Beta never
//      compiles the same commit twice).
const crypto = require('node:crypto');
const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');

const SYSTEMS = ['ubuntu-24.04', 'windows-2025', 'macos-15-intel', 'macos-15'];
const GAMES = ['colosseum', 'xd'];
const CACHE_KEY_PREFIX = 'game-build-passed-v2-';
const VERIFIED_STEP_PREFIX = 'Verified ';

const SHARED_FILES = [
  '.github/workflows/game-build.yml',
  'scripts/build-colosseum.sh',
  'scripts/game-build-inputs.js',
  'scripts/game-pins.js',
  'scripts/pin-game.js',
  'scripts/port-launcher-libc.patch',
  'scripts/port-launcher.patch',
  'scripts/smoke-build-tools.js',
  'scripts/tool-run.js',
  'src/build-tools.js',
  'src/compiler-cache.js',
  'src/game-version.js',
  'src/games.js',
  'src/linux-tool-paths.js',
  'src/mac-tool-assets.json',
  'src/mac-tools.js',
  'src/port.js',
  'src/retry.js',
  'src/tool-assets.json',
  'src/windows-dlls.js',
  'src/windows-path.js'
];

const GAME_FILES = {
  colosseum: ['src/game-release.json'],
  xd: ['src/xd-release.json']
};

function tarPackageSpec(lockJsonText) {
  try {
    const lock = JSON.parse(lockJsonText);
    const entry = lock?.packages?.['node_modules/tar'];
    return entry ? `${entry.version || ''}:${entry.integrity || ''}` : '';
  } catch {
    return '';
  }
}

function readNormalized(file) {
  return fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');
}

function hashInputs(root, game) {
  if (!GAME_FILES[game]) throw new Error(`Unknown game: ${game}`);
  const hash = crypto.createHash('sha256');
  const files = [...SHARED_FILES, ...GAME_FILES[game]].sort();
  for (const rel of files) {
    const full = path.join(root, rel);
    hash.update(`file:${rel}\n`);
    if (fs.existsSync(full)) hash.update(readNormalized(full));
    else hash.update('<missing>');
    hash.update('\0');
  }
  const lockFile = path.join(root, 'package-lock.json');
  const tarSpec = fs.existsSync(lockFile) ? tarPackageSpec(fs.readFileSync(lockFile, 'utf8')) : '';
  hash.update(`tar:${tarSpec}\0`);
  return hash.digest('hex');
}

function passedKey(game, system, hash) {
  return `${CACHE_KEY_PREFIX}${game}-${system}-${hash}`;
}

function allPassedKey(game, hash) {
  return `${CACHE_KEY_PREFIX}${game}-all-${hash}`;
}

function verifiedStepName(key) {
  return `${VERIFIED_STEP_PREFIX}${key}`;
}

// Extracts verified game-build-passed-v2 keys from compile-port job steps.
function extractVerifiedKeys(jobs) {
  const keys = new Set();
  for (const job of jobs || []) {
    if (!/^compile-port \(/.test(job.name || '')) continue;
    for (const step of job.steps || []) {
      if (step.conclusion !== 'success' || typeof step.name !== 'string') continue;
      if (step.name.startsWith(VERIFIED_STEP_PREFIX + CACHE_KEY_PREFIX)) {
        keys.add(step.name.slice(VERIFIED_STEP_PREFIX.length));
      }
    }
  }
  return keys;
}

// Whether a PR should verify its own committed Stable pins (src/*-release.json) instead of
// Beta's latest GitLab commit: true when the PR modifies either release pin or bumps package.json's version.
function isStablePinPr(changedFiles, { versionChanged = false } = {}) {
  if (!Array.isArray(changedFiles)) return false;
  if (versionChanged) return true;
  return changedFiles.includes('src/game-release.json') || changedFiles.includes('src/xd-release.json');
}

function planMatrix({
  root = process.cwd(),
  systems = SYSTEMS,
  games = GAMES,
  reuse = false,
  cachedKeys = new Set(),
  prVerifiedKeys = new Set(),
  log = () => {}
} = {}) {
  const hashes = {};
  for (const game of games) hashes[game] = hashInputs(root, game);
  const include = [];

  const isCached = (game, os) =>
    cachedKeys.has(passedKey(game, os, hashes[game])) ||
    cachedKeys.has(allPassedKey(game, hashes[game]));

  for (const os of systems) {
    const toBuild = [];
    const keys = {};
    for (const game of games) {
      const key = passedKey(game, os, hashes[game]);
      keys[`${game}_key`] = key;
      if (reuse && isCached(game, os)) {
        log(`Skip ${game} on ${os}: exact inputs already passed in cache (${hashes[game].slice(0, 12)}).`);
        continue;
      }
      if (reuse && prVerifiedKeys.has(key)) {
        log(`Skip ${game} on ${os}: exact inputs already verified on the merged pull request (${hashes[game].slice(0, 12)}).`);
        continue;
      }
      toBuild.push(game);
    }
    if (toBuild.length) {
      include.push({ os, games: toBuild.join(','), ...keys });
    }
  }

  // If every OS for a game passed via cache + merged PR verification, and the game isn't already
  // recorded under its combined -all- key in main's cache, plan can promote a single marker to main's cache.
  const promote = {};
  for (const game of games) {
    const allKey = allPassedKey(game, hashes[game]);
    const allVerified = systems.every(os => isCached(game, os) || prVerifiedKeys.has(passedKey(game, os, hashes[game])));
    const anyFromPr = systems.some(os => !isCached(game, os) && prVerifiedKeys.has(passedKey(game, os, hashes[game])));
    promote[game] = reuse && allVerified && anyFromPr && !cachedKeys.has(allKey) ? allKey : '';
  }

  return { include, hasWork: include.length > 0, hashes, promote };
}

function ghJson(endpoint) {
  const raw = execFileSync('gh', ['api', endpoint], { encoding: 'utf8', maxBuffer: 1 << 26 });
  return JSON.parse(raw);
}

function ghRaw(endpoint) {
  return execFileSync('gh', ['api', endpoint, '-H', 'Accept: application/vnd.github.raw'], { encoding: 'utf8', maxBuffer: 1 << 26 });
}

function fetchPrMode(repo, prNumber, baseSha, root) {
  try {
    const files = [];
    for (let page = 1; page <= 4; page++) {
      const batch = ghJson(`repos/${repo}/pulls/${prNumber}/files?per_page=100&page=${page}`);
      for (const item of batch) files.push(item.filename);
      if (batch.length < 100) break;
    }
    let versionChanged = false;
    if (files.includes('package.json') && baseSha) {
      try {
        const headVer = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8')).version;
        const baseVer = JSON.parse(ghRaw(`repos/${repo}/contents/package.json?ref=${baseSha}`)).version;
        versionChanged = Boolean(headVer && baseVer && headVer !== baseVer);
      } catch {
        versionChanged = false;
      }
    }
    return isStablePinPr(files, { versionChanged }) ? 'stable' : 'beta';
  } catch (error) {
    console.log(`Could not inspect pull request #${prNumber} files (${error.message}); using Beta pins.`);
    return 'beta';
  }
}

function fetchCachedKeys(repo) {
  const keys = new Set();
  try {
    for (let page = 1; page <= 5; page++) {
      const data = ghJson(`repos/${repo}/actions/caches?key=${CACHE_KEY_PREFIX}&per_page=100&page=${page}`);
      const list = data.actions_caches || [];
      for (const entry of list) {
        if (entry.key) keys.add(entry.key);
      }
      if (list.length < 100) break;
    }
  } catch (error) {
    console.log(`Could not list passed build caches (${error.message}); building as needed.`);
  }
  return keys;
}

// Reads Verified <key> steps from the same-repo PR that merged `sha` into main.
// Never trusts fork PRs (head.repo.full_name must equal repo).
function fetchMergedPrVerifiedKeys(repo, sha) {
  const keys = new Set();
  if (!repo || !sha) return keys;
  try {
    const pulls = ghJson(`repos/${repo}/commits/${sha}/pulls`);
    const pull = pulls.find(item =>
      item.merged_at &&
      item.merge_commit_sha === sha &&
      item.head?.repo?.full_name === repo
    );
    if (!pull) return keys;
    const { workflow_runs: runs } = ghJson(
      `repos/${repo}/actions/workflows/game-build.yml/runs?head_sha=${pull.head.sha}&event=pull_request&per_page=10`
    );
    for (const run of runs || []) {
      const { jobs } = ghJson(`repos/${repo}/actions/runs/${run.id}/jobs?per_page=100`);
      for (const key of extractVerifiedKeys(jobs)) keys.add(key);
    }
    if (keys.size) {
      console.log(`Found ${keys.size} verified build key(s) from merged pull request #${pull.number}.`);
    }
  } catch (error) {
    console.log(`Could not inspect merged pull request game builds (${error.message}); building as needed.`);
  }
  return keys;
}

function main() {
  const root = process.cwd();
  const repo = process.env.GITHUB_REPOSITORY || '';
  const event = process.env.GITHUB_EVENT_NAME || '';
  const mode = process.argv[2] || 'plan';

  if (mode === 'pr-mode') {
    const prNumber = process.env.PR_NUMBER || '';
    const baseSha = process.env.PR_BASE_SHA || '';
    const target = prNumber && repo ? fetchPrMode(repo, prNumber, baseSha, root) : 'stable';
    console.log(`Pull request game-build target: ${target}`);
    if (process.env.GITHUB_OUTPUT) fs.appendFileSync(process.env.GITHUB_OUTPUT, `target=${target}\n`);
    return;
  }

  const reuse = process.env.REUSE_PASSED === 'true' || event === 'pull_request';
  const sha = process.env.TARGET_SHA || process.env.GITHUB_SHA || '';
  const cachedKeys = reuse && repo ? fetchCachedKeys(repo) : new Set();
  const prVerifiedKeys = reuse && event !== 'pull_request' && repo && sha
    ? fetchMergedPrVerifiedKeys(repo, sha)
    : new Set();

  const plan = planMatrix({
    root,
    reuse,
    cachedKeys,
    prVerifiedKeys,
    log: line => console.log(line)
  });

  console.log(`Planned ${plan.include.length} runner(s): ${plan.include.map(item => `${item.os}[${item.games}]`).join(', ') || 'none'}`);
  if (process.env.GITHUB_OUTPUT) {
    const out = [
      `has-work=${plan.hasWork}`,
      `matrix=${JSON.stringify(plan.include)}`,
      `colosseum-hash=${plan.hashes.colosseum}`,
      `xd-hash=${plan.hashes.xd}`,
      `promote-colosseum-key=${plan.promote.colosseum}`,
      `promote-xd-key=${plan.promote.xd}`
    ].join('\n') + '\n';
    fs.appendFileSync(process.env.GITHUB_OUTPUT, out);
  }
}

if (require.main === module) main();

module.exports = {
  SYSTEMS,
  GAMES,
  SHARED_FILES,
  GAME_FILES,
  CACHE_KEY_PREFIX,
  VERIFIED_STEP_PREFIX,
  tarPackageSpec,
  hashInputs,
  passedKey,
  allPassedKey,
  verifiedStepName,
  extractVerifiedKeys,
  isStablePinPr,
  planMatrix
};
