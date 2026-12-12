'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const inputs = require('../scripts/game-build-inputs');

const repoRoot = path.resolve(__dirname, '..');

test('every allowlisted game-build input file exists in the repository', () => {
  for (const rel of [...inputs.SHARED_FILES, ...inputs.GAME_FILES.colosseum, ...inputs.GAME_FILES.xd]) {
    assert.ok(fs.existsSync(path.join(repoRoot, rel)), `missing allowlisted file: ${rel}`);
  }
});

test('hashInputs normalizes CRLF, isolates per-game pins, and ignores launcher version bumps', t => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'game-build-inputs-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const write = (rel, content) => {
    const file = path.join(dir, rel);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, content);
  };
  for (const rel of inputs.SHARED_FILES) write(rel, `content of ${rel}\nline 2\n`);
  write('src/game-release.json', '{"commit":"aaa"}\n');
  write('src/xd-release.json', '{"commit":"bbb"}\n');
  write('package-lock.json', JSON.stringify({
    version: '0.7.1',
    packages: { 'node_modules/tar': { version: '7.5.22', integrity: 'sha512-abc' } }
  }));

  const coloA = inputs.hashInputs(dir, 'colosseum');
  const xdA = inputs.hashInputs(dir, 'xd');
  assert.notEqual(coloA, xdA);

  // CRLF on Windows must produce the identical hash as LF on Unix.
  write('src/build-tools.js', 'content of src/build-tools.js\r\nline 2\r\n');
  assert.equal(inputs.hashInputs(dir, 'colosseum'), coloA);
  assert.equal(inputs.hashInputs(dir, 'xd'), xdA);

  // Unrelated files and launcher version bumps in package-lock.json do not change hashes.
  write('src/pokemon-page.js', 'ui change\n');
  write('changelog.json', '{}\n');
  write('package-lock.json', JSON.stringify({
    version: '0.7.2',
    packages: {
      'node_modules/tar': { version: '7.5.22', integrity: 'sha512-abc' },
      'node_modules/three': { version: '0.187.0', integrity: 'sha512-xyz' }
    }
  }));
  assert.equal(inputs.hashInputs(dir, 'colosseum'), coloA);
  assert.equal(inputs.hashInputs(dir, 'xd'), xdA);

  // Changing XD's pin only changes XD's hash, not Colosseum's.
  write('src/xd-release.json', '{"commit":"ccc"}\n');
  assert.equal(inputs.hashInputs(dir, 'colosseum'), coloA);
  assert.notEqual(inputs.hashInputs(dir, 'xd'), xdA);

  // Upgrading tar changes both hashes.
  const xdB = inputs.hashInputs(dir, 'xd');
  write('package-lock.json', JSON.stringify({
    version: '0.7.2',
    packages: { 'node_modules/tar': { version: '7.5.23', integrity: 'sha512-new' } }
  }));
  assert.notEqual(inputs.hashInputs(dir, 'colosseum'), coloA);
  assert.notEqual(inputs.hashInputs(dir, 'xd'), xdB);
});

test('isStablePinPr picks Stable for release/pin PRs and Beta for normal PRs', () => {
  assert.equal(inputs.isStablePinPr(['changelog.json', 'src/index.html']), false);
  assert.equal(inputs.isStablePinPr(['src/build-tools.js', 'package.json'], { versionChanged: false }), false);
  assert.equal(inputs.isStablePinPr(['src/game-release.json']), true);
  assert.equal(inputs.isStablePinPr(['src/xd-release.json']), true);
  assert.equal(inputs.isStablePinPr(['package.json', 'changelog.json'], { versionChanged: true }), true);
});

test('planMatrix skips cached (os, game) pairs and honors -all- promoted cache keys', () => {
  const coloHash = inputs.hashInputs(repoRoot, 'colosseum');
  const xdHash = inputs.hashInputs(repoRoot, 'xd');
  const cachedKeys = new Set([
    inputs.allPassedKey('colosseum', coloHash),
    inputs.passedKey('xd', 'ubuntu-24.04', xdHash)
  ]);

  const reused = inputs.planMatrix({ root: repoRoot, reuse: true, cachedKeys });
  assert.equal(reused.hasWork, true);
  assert.deepEqual(reused.include.map(item => [item.os, item.games]), [
    ['windows-2025', 'xd'],
    ['macos-15-intel', 'xd'],
    ['macos-15', 'xd']
  ]);

  // Weekly / release runs with reuse: false build every game on every system regardless of cache.
  const full = inputs.planMatrix({ root: repoRoot, reuse: false, cachedKeys });
  assert.equal(full.include.length, inputs.SYSTEMS.length);
  assert.ok(full.include.every(item => item.games === 'colosseum,xd'));
});

test('planMatrix reuses merged PR Verified steps and emits -all- cache promotion keys', () => {
  const coloHash = inputs.hashInputs(repoRoot, 'colosseum');
  const xdHash = inputs.hashInputs(repoRoot, 'xd');
  const prJobs = inputs.SYSTEMS.map(os => ({
    name: `compile-port (${os})`,
    steps: [
      { name: inputs.verifiedStepName(inputs.passedKey('colosseum', os, coloHash)), conclusion: 'success' },
      { name: inputs.verifiedStepName(inputs.passedKey('xd', os, xdHash)), conclusion: os === 'macos-15' ? 'failure' : 'success' }
    ]
  }));

  const prVerifiedKeys = inputs.extractVerifiedKeys(prJobs);
  const plan = inputs.planMatrix({ root: repoRoot, reuse: true, prVerifiedKeys });

  // Colosseum passed on all 4 OSes on the PR -> skipped everywhere and promoted to main cache.
  // XD passed on 3 OSes -> only macos-15 needs to build, and XD is not promoted yet.
  assert.equal(plan.hasWork, true);
  assert.deepEqual(plan.include.map(item => [item.os, item.games]), [['macos-15', 'xd']]);
  assert.equal(plan.promote.colosseum, inputs.allPassedKey('colosseum', coloHash));
  assert.equal(plan.promote.xd, '');
});
