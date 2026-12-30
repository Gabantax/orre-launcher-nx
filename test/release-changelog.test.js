'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const { draftRelease } = require('../scripts/release-changelog');

const game = { version: '2026.12.29.1', commit: 'a'.repeat(40) };

test('a new pin moves both Beta lists into the release and keeps earlier releases intact', () => {
  const beta = { launcher: ['First.', 'Second.'], game: ['Game fix.'] };
  const previous = { version: '0.7.1', title: 'Previous release' };
  const draft = draftRelease({ beta, releases: [previous] }, '0.8.0', game, { launcher: assert.fail, game: assert.fail });
  assert.deepEqual(draft.beta, { launcher: [], game: [] });
  assert.deepEqual(draft.releases.map(r => r.version), ['0.8.0', '0.7.1']);
  assert.deepEqual(draft.releases[0].launcher, ['First.', 'Second.']);
  assert.deepEqual(draft.releases[0].game, { ...game, changes: ['Game fix.'] });
  assert.deepEqual(draft.releases[1], previous);
});

test('only empty Beta sections use commit subjects, including when Beta is absent', () => {
  for (const beta of [{ launcher: [], game: ['Game.'] }, { launcher: ['Launcher.'], game: [] }, undefined]) {
    const draft = draftRelease({ beta, releases: [{ version: '0.8.0' }] }, '0.8.0', game, {
      launcher: () => ['Launcher subject'], game: () => ['Game subject']
    });
    assert.equal(draft.releases.length, 1);
    assert.deepEqual(draft.releases[0].launcher, beta?.launcher?.length ? ['Launcher.'] : ['Launcher subject']);
    assert.deepEqual(draft.releases[0].game.changes, beta?.game?.length ? ['Game.'] : ['Game subject']);
  }
});
