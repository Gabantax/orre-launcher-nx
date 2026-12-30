'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { messages, releaseNotes, escape, main, DESCRIPTION, MESSAGE, EMBEDS, MESSAGES } = require('../scripts/discord-beta');

const game = { repository: 'https://git.softwareauralabs.com/chase/pokemon-colosseum.git', version: '2026.10.09-beta.0e104fa', commit: '0e104fa'.padEnd(40, '0') };
const base = { launcherVersion: '0.1.55-beta.27', launcherSha: 'c244bba'.padEnd(40, '0'), game,
  repository: 'chasem-dev/orre-launcher', now: new Date('2026-10-09T12:00:00Z') };

const notes = body => body.embeds.slice(body.embeds[0].fields ? 1 : 0).map(embed => [embed.title, embed.description]);

test('a Beta announcement names the launcher and game versions and links them', () => {
  const [body, ...rest] = messages({ ...base, beta: { launcher: ['Launcher change.'], game: ['Game *fix*.'] } });
  assert.equal(rest.length, 0);
  assert.deepEqual(body.allowed_mentions, { parse: [] }, 'notes can never ping anyone');
  const [embed] = body.embeds;
  assert.equal(embed.title, 'Beta 0.1.55-beta.27 is out');
  assert.equal(embed.url, 'https://github.com/chasem-dev/orre-launcher/releases/tag/beta');
  assert.match(embed.description, /\[its release page\]\(https:\/\/github\.com\/chasem-dev\/orre-launcher\/releases\/tag\/beta\)/);
  assert.deepEqual(embed.fields, [
    { name: 'Launcher', value: `[0.1.55-beta.27](https://github.com/chasem-dev/orre-launcher/commit/${base.launcherSha})`, inline: true },
    { name: 'Game', value: `[2026.10.09-beta.0e104fa](https://git.softwareauralabs.com/chase/pokemon-colosseum/commit/${game.commit})`, inline: true }
  ]);
  assert.deepEqual(notes(body), [['Launcher changes', '• Launcher change.'], ['Game changes', '• Game \\*fix\\*.']]);
  assert.equal(embed.timestamp, '2026-10-09T12:00:00.000Z');
});

test('without Beta notes the announcement still has both versions', () => {
  for (const beta of [undefined, null, { launcher: [], game: 'not a list' }]) {
    const posted = messages({ ...base, beta });
    assert.equal(posted.length, 1);
    assert.deepEqual(posted[0].embeds.map(embed => embed.fields?.map(field => field.name)), [['Launcher', 'Game']]);
  }
});

test('only notes the last Beta did not have are announced', () => {
  const beta = { launcher: ['Old launcher change.', 'New launcher change.'], game: ['Old game fix.', 'New game fix.'] };
  const previous = { launcher: ['Old launcher change.'], game: ['Old game fix.', 'A fix since released.'] };
  assert.deepEqual(notes(messages({ ...base, beta, previous })[0]),
    [['Launcher changes', '• New launcher change.'], ['Game changes', '• New game fix.']]);
});

test('a Beta with no new notes says so instead of repeating them', () => {
  const beta = { launcher: ['Launcher change.'], game: ['Game fix.'] };
  const [body] = messages({ ...base, beta, previous: beta });
  assert.equal(body.embeds.length, 1);
  assert.deepEqual(body.embeds[0].fields[2], { name: 'Changes', value: 'Nothing new in the changelog since the last Beta.' });
});

test('long notes are all posted, split over embeds and messages within Discord limits', () => {
  const lines = count => Array.from({ length: count }, (_, index) => `Change ${index} `.padEnd(450, 'x'));
  const beta = { launcher: lines(20), game: lines(25) };
  const posted = messages({ ...base, beta });
  assert.ok(posted.length > 1 && posted.length <= MESSAGES, `${posted.length} messages`);
  const size = embed => (embed.title || '').length + (embed.description || '').length + (embed.footer?.text || '').length +
    (embed.fields || []).reduce((sum, field) => sum + field.name.length + field.value.length, 0);
  for (const body of posted) {
    assert.ok(body.embeds.length <= EMBEDS);
    assert.ok(body.embeds.reduce((sum, embed) => sum + size(embed), 0) <= MESSAGE);
    for (const embed of body.embeds) assert.ok(embed.description.length <= DESCRIPTION);
    assert.deepEqual(body.allowed_mentions, { parse: [] });
  }
  const shown = posted.flatMap(notes);
  const all = section => shown.filter(([title]) => title.startsWith(section)).flatMap(([, text]) => text.split('\n'));
  assert.deepEqual(all('Launcher changes'), beta.launcher.map(line => `• ${line}`), 'every launcher note, in order, none cut');
  assert.deepEqual(all('Game changes'), beta.game.map(line => `• ${line}`), 'every game note, in order, none cut');
  assert.ok(shown.some(([title]) => title === 'Game changes (continued)'));
  assert.ok(posted.every(body => body.embeds.every(embed => !embed.footer)), 'nothing left over');
});

test('a huge Beta stops at the message cap and says how many notes are on the release page', () => {
  const lines = Array.from({ length: 200 }, (_, index) => `Change ${index} `.padEnd(400, 'x'));
  const posted = messages({ ...base, beta: { game: lines } });
  assert.equal(posted.length, MESSAGES);
  const shown = posted.flatMap(notes).flatMap(([, text]) => text.split('\n')).length;
  const last = posted.at(-1).embeds.at(-1);
  assert.equal(last.footer.text, `…and ${lines.length - shown} more on the release page.`);
});

test('the release page lists this Beta\'s new notes first, then the earlier Betas\' ones', () => {
  const beta = { launcher: ['Old launcher change.', 'New launcher change.'], game: ['Old game fix.', 'New *game* fix.'] };
  const previous = { launcher: ['Old launcher change.'], game: ['Old game fix.'] };
  assert.equal(releaseNotes({ launcherVersion: '0.6.1-beta.450', beta, previous, released: '0.6.1' }), [
    '### New in Beta 0.6.1-beta.450', '', '**Launcher**', '', '- New launcher change.', '', '**Game**', '', '- New \\*game\\* fix.', '',
    '### Already in earlier Betas since 0.6.1', '', '**Launcher**', '', '- Old launcher change.', '', '**Game**', '', '- Old game fix.'
  ].join('\n'));
  assert.equal(releaseNotes({ launcherVersion: '0.6.1-beta.450', beta: previous, previous, released: '0.6.1' }), [
    '### Nothing new since the last Beta', '', '### Already in earlier Betas since 0.6.1', '', '**Launcher**', '', '- Old launcher change.', '', '**Game**', '', '- Old game fix.'
  ].join('\n'));
  assert.match(releaseNotes({ launcherVersion: '0.6.1-beta.450', beta }), /^### In Beta 0\.6\.1-beta\.450\n/, 'without the last Beta, nothing is called new');
});

test('formatting characters in notes show as written', () => {
  assert.equal(escape('a_b *c* ~d~ `e` |f| > [g](h) \\'), 'a\\_b \\*c\\* \\~d\\~ \\`e\\` \\|f\\| \\> \\[g\\](h) \\\\');
});

test('the announcement posts to the webhook, and a missing secret or failed post never fails the build', async t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'discord-beta-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  fs.mkdirSync(path.join(root, 'src'));
  fs.writeFileSync(path.join(root, 'src', 'game-release.json'), JSON.stringify({ ...game, version: '2026.10.09.1', commit: 'a'.repeat(40) }));
  fs.writeFileSync(path.join(root, 'changelog.json'), JSON.stringify({ beta: { launcher: ['Launcher change.'], game: [] } }));
  const posts = [], logs = [];
  t.mock.method(console, 'log', line => logs.push(line));
  t.mock.method(global, 'fetch', async (url, options) => { posts.push([url, JSON.parse(options.body)]); return { ok: posts.length === 1, status: 404, text: async () => 'Unknown Webhook' }; });
  const env = { GITHUB_REPOSITORY: base.repository, LAUNCHER_VERSION: base.launcherVersion, LAUNCHER_SHA: base.launcherSha,
    GAME_VERSION: game.version, GAME_COMMIT: game.commit };

  await main(env, root);
  assert.equal(posts.length, 0);
  assert.match(logs.pop(), /DISCORD_BETA_WEBHOOK is not set/);

  await main({ ...env, DISCORD_BETA_WEBHOOK: 'https://discord.test/api/webhooks/1/token' }, root);
  const [url, body] = posts[0];
  assert.equal(url, 'https://discord.test/api/webhooks/1/token');
  assert.match(body.embeds[0].fields[1].value, /^\[2026\.10\.09-beta\.0e104fa\]\(https:\/\/git\.softwareauralabs\.com\/chase\/pokemon-colosseum\/commit\/0e104fa/,
    'the newest game Beta built, not the pin');
  assert.equal(body.embeds[1].description, '• Launcher change.');
  assert.match(logs.pop(), /Told Discord about Beta 0\.1\.55-beta\.27 with game 2026\.10\.09-beta\.0e104fa/);

  fs.writeFileSync(path.join(root, 'previous.json'), JSON.stringify({ beta: { launcher: ['Launcher change.'], game: [] } }));
  await main({ ...env, DISCORD_BETA_WEBHOOK: 'https://discord.test/api/webhooks/1/token', PREVIOUS_CHANGELOG: path.join(root, 'previous.json') }, root);
  assert.deepEqual(posts[1][1].embeds[0].fields.slice(2).map(field => field.name), ['Changes'], 'notes the last Beta posted are not repeated');
  assert.equal(posts[1][1].embeds.length, 1);
  logs.pop();

  await main({ ...env, DISCORD_BETA_WEBHOOK: 'https://discord.test/api/webhooks/1/token', PREVIOUS_CHANGELOG: path.join(root, 'missing.json') }, root);
  assert.equal(posts[2][1].embeds[1].description, '• Launcher change.', 'an unreadable last changelog announces every note');
  assert.match(logs.pop(), /^::warning::Could not post the Beta to Discord: HTTP 404: Unknown Webhook/);
});
