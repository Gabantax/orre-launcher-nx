'use strict';

// Keep the notes players saw in Beta. Commit subjects are drafts for a missing section only.
function draftRelease(changelog, version, game, fallback) {
  const { beta, releases } = changelog;
  const launcher = beta?.launcher?.length ? beta.launcher : fallback.launcher();
  const changes = beta?.game?.length ? beta.game : fallback.game();
  const entry = { version, date: new Date().toISOString().slice(0, 10), launcher,
    game: { version: game.version, commit: game.commit, changes } };
  return { ...changelog, beta: { launcher: [], game: [] },
    releases: [entry, ...releases.filter(release => release.version !== version)] };
}

module.exports = { draftRelease };
