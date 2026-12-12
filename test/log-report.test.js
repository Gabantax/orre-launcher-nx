'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const zlib = require('node:zlib');
const logReport = require('../src/log-report');

const MiB = 1024 * 1024;
// Text that compresses about as badly as a real log does: random words, one line each.
function noisyLog(bytes) {
  const lines = [];
  let length = 0;
  for (let i = 0; length < bytes; i++) {
    const line = `[stdout] ${i} ${crypto.randomBytes(24).toString('base64')}`;
    lines.push(line);
    length += line.length + 1;
  }
  return lines.join('\n');
}

// The parts of a multipart/form-data body, by name.
function parts(body, contentType) {
  const boundary = contentType.match(/boundary=(.+)$/)[1];
  const result = {};
  const text = body.toString('latin1');
  for (const chunk of text.split(`--${boundary}`).slice(1, -1)) {
    const [head, ...rest] = chunk.slice(2).split('\r\n\r\n');
    const name = head.match(/name="([^"]+)"/)[1];
    const filename = head.match(/filename="([^"]+)"/)?.[1];
    result[name] = { filename, data: Buffer.from(rest.join('\r\n\r\n').slice(0, -2), 'latin1') };
  }
  return result;
}

const report = { id: 'abcd1234', kind: 'crash', label: 'Play Pokémon Colosseum', error: 'The game closed (exit code 139).',
  note: 'Opened the PC @everyone', contact: 'ash', game: 'Pokémon Colosseum 2026.12.01.1', launcher: '0.6.1 · beta', system: 'linux · x64' };

test('the home folder is taken out of logs, in either slash direction', () => {
  assert.equal(logReport.redact('/home/ash/Games/x and /home/ash', { home: '/home/ash', platform: 'linux' }), '~/Games/x and ~');
  assert.equal(logReport.redact('C:\\Users\\Ash\\a, c:/users/ash/b', { home: 'C:\\Users\\Ash', platform: 'win32' }), '~\\a, ~/b');
  // Linux paths are case-sensitive: another user's folder stays
  assert.equal(logReport.redact('/home/ASH/x', { home: '/home/ash', platform: 'linux' }), '/home/ASH/x');
  assert.equal(logReport.redact('/x', { home: '' }), '/x');
});

test('a log that fits is sent as it is', async () => {
  const file = await logReport.fitText('launcher.log', 'short log\n', MiB);
  assert.equal(file.name, 'launcher.log');
  assert.equal(file.data.toString(), 'short log\n');
  assert.equal(file.cut, 0);
});

test('a big log is gzipped, and one too big for that keeps its start and end', async () => {
  const repetitive = 'make: compiling src/file.c\n'.repeat(200000); // ~5.4 MB, compresses well
  const packed = await logReport.fitText('launcher.log', repetitive, MiB);
  assert.equal(packed.name, 'launcher.log.gz');
  assert.equal(packed.cut, 0);
  assert.equal(zlib.gunzipSync(packed.data).toString(), repetitive);

  const noisy = `FIRST LINE\n${noisyLog(6 * MiB)}\nTHE ERROR AT THE END\n`;
  const cut = await logReport.fitText('launcher.log', noisy, MiB);
  assert.equal(cut.name, 'launcher.log.gz');
  assert.ok(cut.data.length <= MiB, `${cut.data.length} bytes`);
  assert.ok(cut.cut > 0);
  const text = zlib.gunzipSync(cut.data).toString();
  assert.ok(text.startsWith('FIRST LINE\n'));
  assert.ok(text.endsWith('THE ERROR AT THE END\n'));
  assert.match(text, /bytes of the log left out to fit the upload/);
});

test('all of a report\'s files fit the budget together', async () => {
  const files = await logReport.prepareFiles({ log: noisyLog(4 * MiB), crashReport: 'FATAL: bad access\n', settings: { renderer: 'vulkan' } }, 2 * MiB);
  assert.deepEqual(files.map(file => file.name), ['launcher.log.gz', 'crash-report.log', 'settings.json']);
  assert.ok(files.reduce((total, file) => total + file.data.length, 0) <= 2 * MiB);
});

test('the message never pings anyone and stays within Discord\'s limits', () => {
  const files = [{ name: 'launcher.log.gz', data: Buffer.alloc(1), size: 100, cut: 40 }, { name: 'settings.json', data: Buffer.alloc(1) }];
  const payload = logReport.message({ ...report, error: 'x'.repeat(10000), note: 'y'.repeat(10000) }, files);
  assert.deepEqual(payload.allowed_mentions, { parse: [] });
  const [embed] = payload.embeds;
  assert.equal(embed.title, 'Game crash');
  assert.ok(embed.description.length <= 4096);
  assert.match(embed.description, /40 bytes from the middle/);
  assert.deepEqual(payload.attachments, [{ id: 0, filename: 'launcher.log.gz' }, { id: 1, filename: 'settings.json' }]);
  assert.equal(embed.footer.text, 'Report abcd1234');
  assert.ok(embed.fields.every(field => field.value.length <= 1024));
  assert.equal(logReport.message({ ...report, kind: 'step', label: 'Build game' }, []).embeds[0].title, 'Failed: Build game');
  // the player's words come before the error, and a report without them says so
  assert.match(payload.embeds[0].description, /^\*\*What they were doing\*\*\ny/);
  assert.match(logReport.message({ ...report, note: '' }, []).embeds[0].description, /^\*No description given\.\*/);
  assert.match(logReport.message({ ...report, kind: 'manual', note: 'Music stops' }, []).embeds[0].description, /^\*\*What's wrong\*\*/);
  // a note can't close the error's code block early
  assert.doesNotMatch(logReport.message({ ...report, error: 'a```b' }, []).embeds[0].description, /a```b/);
});

test('a report is posted as multipart with its files, and waits for Discord to keep it', async () => {
  const calls = [];
  const fetch = async (url, options) => { calls.push({ url, options }); return { ok: true, status: 200 }; };
  const sent = await logReport.send({ fetch, url: 'https://discord.test/hook', report, log: 'the log\n', crashReport: 'FATAL\n', settings: { a: 1 } });
  assert.equal(sent.id, 'abcd1234');
  assert.equal(calls.length, 1);
  assert.equal(calls[0].url, 'https://discord.test/hook');
  const form = parts(calls[0].options.body, calls[0].options.headers['Content-Type']);
  assert.equal(JSON.parse(form.payload_json.data.toString()).embeds[0].fields.find(field => field.name === 'Contact').value, 'ash');
  assert.equal(form['files[0]'].filename, 'launcher.log');
  assert.equal(form['files[0]'].data.toString(), 'the log\n');
  assert.equal(form['files[1]'].data.toString(), 'FATAL\n');
  assert.deepEqual(JSON.parse(form['files[2]'].data.toString()), { a: 1 });
});

test('too large tries a smaller upload, and rate limits wait and try again', async () => {
  const sizes = [];
  let answer = [413, 429, 200];
  const fetch = async (_url, options) => {
    sizes.push(options.body.length);
    const status = answer.shift();
    return { ok: status === 200, status, json: async () => ({ retry_after: 0.01 }) };
  };
  const waits = [];
  const budgets = [256 * 1024, 64 * 1024, 16 * 1024];
  const log = noisyLog(512 * 1024); // over the first budget once gzipped
  await logReport.send({ fetch, url: 'https://discord.test/hook', report, log, budgets, wait: async ms => waits.push(ms) });
  assert.equal(sizes.length, 3);
  assert.ok(sizes[0] <= budgets[0] + 64 * 1024 && sizes[1] <= budgets[1] + 64 * 1024);
  assert.ok(sizes[1] < sizes[0]);
  assert.deepEqual(waits, [10]);

  answer = [413, 413, 413];
  await assert.rejects(logReport.send({ fetch, url: 'https://discord.test/hook', report, log: 'x', budgets }), /too large/);
  answer = [502];
  await assert.rejects(logReport.send({ fetch, url: 'https://discord.test/hook', report, log: 'x' }), /isn't working right now \(the server answered 502\)/);
  // the server's own limit asks for a minute: no waiting, the player is told
  const limited = async () => ({ ok: false, status: 429, json: async () => ({ retry_after: 60 }) });
  const before = waits.length;
  await assert.rejects(logReport.send({ fetch: limited, url: 'https://discord.test/hook', report, log: 'x', wait: async ms => waits.push(ms) }), /Too many reports/);
  assert.equal(waits.length, before);
  await assert.rejects(logReport.send({ fetch: async () => { throw new Error('getaddrinfo ENOTFOUND'); }, url: 'https://discord.test/hook', report, log: 'x' }),
    /Check your connection/);
});

test('a huge log file is read as its start and end only', t => {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'log-report-'));
  t.after(() => fs.rmSync(folder, { recursive: true, force: true }));
  const file = path.join(folder, 'activity.log');
  fs.writeFileSync(file, `START\n${'m'.repeat(300 * 1024)}\nEND\n`);
  assert.equal(logReport.readBounded(file).length, fs.statSync(file).size);
  const text = logReport.readBounded(file, 128 * 1024);
  assert.ok(text.startsWith('START\n') && text.endsWith('\nEND\n'));
  assert.match(text, /bytes of the log left out/);
});

test('reports go to the server, never straight to a webhook', () => {
  assert.equal(logReport.endpoint({}), 'https://colosseum-launcher-telemetry.chasemdev.workers.dev/v1/report');
  assert.equal(logReport.endpoint({ COLO_TELEMETRY_URL: 'http://localhost:8787/' }), 'http://localhost:8787/v1/report');
  assert.equal(logReport.endpoint({ COLO_REPORT_URL: 'https://example.test/report' }), 'https://example.test/report');
  assert.doesNotMatch(require('node:fs').readFileSync(require.resolve('../src/log-report'), 'utf8'), /discord\.com\/api\/webhooks/);
});
