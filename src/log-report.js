'use strict';

// Send logs: when the game crashes or a launcher step fails, the launcher offers to send that session's log (and the
// game's crash report) to the developers' Discord channel. Nothing is sent unless the player says so. Reports go to
// colosseum-server-api's /v1/report, which holds the channel's webhook as a secret: a webhook written here, in a public
// repository, was found and deleted by a scanner within hours.
//
// Discord takes at most 10 MB of files in a message on a server without boosts, and a log from a build or a long play can
// be far bigger. A log that doesn't fit is gzipped, and one that still doesn't fit keeps its start (what was run, on what)
// and as much of its end (where it failed) as fits, with a line saying how much was left out.
// COLO_REPORT_URL overrides where reports go, for testing (COLO_TELEMETRY_URL moves them with the rest of the server).
const crypto = require('node:crypto');
const fs = require('node:fs');
const zlib = require('node:zlib');
const { promisify } = require('node:util');
const telemetry = require('./telemetry');

const gzip = promisify(zlib.gzip);
const MiB = 1024 * 1024;
// All the files of one message. A 413 (too large) tries the next, for a server whose limit is lower.
const BUDGETS = [9 * MiB, 7 * MiB, 3.5 * MiB];
// What is kept of a log's start when it has to be cut.
const HEAD = 64 * 1024;
// More than this is never read from disk: it would only be cut again.
const READ_LIMIT = 256 * MiB;
// Discord's own limits on an embed's text.
const DESCRIPTION = 4096, FIELD = 1024, TITLE = 256;
// What a player types: a note and how to reach them.
const NOTE = 1500, CONTACT = 100;

function endpoint(env = process.env) { return env.COLO_REPORT_URL || `${telemetry.endpoint(env)}/v1/report`; }

function newId() { return crypto.randomBytes(4).toString('hex'); }

function clip(text, limit) {
  const value = String(text ?? '');
  return value.length > limit ? `${value.slice(0, limit - 1)}…` : value;
}

const escapeRegExp = text => text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

// The player's home folder taken out of a log, as ~: it's often their name. Both slash directions, and in any case on
// Windows and macOS, where the file system ignores case.
function redact(text, { home, platform = process.platform } = {}) {
  if (!home || home.length < 3) return text;
  const forms = new Set([home, home.replace(/\\/g, '/'), home.replace(/\//g, '\\')]);
  const flags = platform === 'linux' ? 'g' : 'gi';
  let result = String(text);
  for (const form of [...forms].sort((a, b) => b.length - a.length))
    result = result.replace(new RegExp(escapeRegExp(form), flags), '~');
  return result;
}

// A file's start and end, without reading more than limit bytes of a huge one.
function readBounded(file, limit = READ_LIMIT, files = fs) {
  const size = files.statSync(file).size;
  if (size <= limit) return files.readFileSync(file, 'utf8');
  const fd = files.openSync(file, 'r');
  try {
    const head = Buffer.alloc(HEAD), tail = Buffer.alloc(limit - HEAD);
    files.readSync(fd, head, 0, HEAD, 0);
    files.readSync(fd, tail, 0, tail.length, size - tail.length);
    return `${head.toString('utf8')}\n[… ${size - limit} bytes of the log left out …]\n${tail.toString('utf8')}`;
  } finally { files.closeSync(fd); }
}

// A text file fitted to budget bytes: as it is, gzipped, or gzipped with its middle left out.
async function fitText(name, text, budget) {
  const raw = Buffer.from(String(text), 'utf8');
  if (raw.length <= budget) return { name, data: raw, size: raw.length, cut: 0 };
  let packed = await gzip(raw, { level: 9 });
  if (packed.length <= budget) return { name: `${name}.gz`, data: packed, size: raw.length, cut: 0 };
  let keep = Math.floor(raw.length * (budget / packed.length) * 0.9);
  for (let tries = 0; tries < 8 && keep > 0; tries++) {
    const headLength = Math.min(HEAD, Math.floor(keep / 2));
    let tailStart = raw.length - (keep - headLength);
    // the end starts on a line of its own
    const newline = raw.indexOf(10, tailStart);
    if (newline !== -1 && newline - tailStart < 4096) tailStart = newline + 1;
    const cut = tailStart - headLength;
    const joined = Buffer.concat([raw.subarray(0, headLength),
      Buffer.from(`\n[… ${cut} bytes of the log left out to fit the upload …]\n`), raw.subarray(tailStart)]);
    packed = await gzip(joined, { level: 9 });
    if (packed.length <= budget) return { name: `${name}.gz`, data: packed, size: raw.length, cut };
    keep = Math.floor(keep * (budget / packed.length) * 0.9);
  }
  const note = Buffer.from(`The log (${raw.length} bytes) could not be made small enough to send.\n`);
  return { name, data: note, size: raw.length, cut: raw.length };
}

// The report's files, all together within budget: the small ones as they are, then the log in what is left.
async function prepareFiles({ log, crashReport, settings }, budget) {
  const files = [];
  if (crashReport) files.push({ name: 'crash-report.log', data: Buffer.from(crashReport, 'utf8') });
  if (settings) files.push({ name: 'settings.json', data: Buffer.from(JSON.stringify(settings, null, 2), 'utf8') });
  const used = files.reduce((total, file) => total + file.data.length, 0);
  if (log != null) {
    const fitted = await fitText('launcher.log', log, Math.max(64 * 1024, budget - used - 16 * 1024));
    files.unshift(fitted);
  }
  return files;
}

const KIND_TITLE = { crash: 'Game crash', step: 'Launcher step failed', manual: 'Logs sent from Settings' };

// The Discord message: an embed saying what failed and on what, with the player's note. Mentions in it never ping.
function message(report, files) {
  const code = text => `\`\`\`\n${clip(String(text).replace(/```/g, 'ˋˋˋ'), 1400)}\n\`\`\``;
  const parts = [];
  // the player's own words first: they say where to look in the log
  parts.push(report.note ? `**${report.kind === 'manual' ? 'What\'s wrong' : 'What they were doing'}**\n${clip(report.note, NOTE)}` : '*No description given.*');
  if (report.error) parts.push(`**Error**\n${code(report.error)}`);
  const log = files.find(file => file.name.startsWith('launcher.log'));
  if (log?.cut) parts.push(`*${log.cut} bytes from the middle of the ${log.size}-byte log were left out to fit.*`);
  const field = (name, value, inline = true) => value ? [{ name, value: clip(value, FIELD), inline }] : [];
  const title = report.kind === 'step' && report.label ? `Failed: ${report.label}` : KIND_TITLE[report.kind] || 'Report';
  return {
    username: 'Orre Launcher reports',
    allowed_mentions: { parse: [] },
    embeds: [{
      title: clip(title, TITLE),
      description: clip(parts.join('\n\n'), DESCRIPTION),
      color: report.kind === 'crash' ? 0xd94848 : report.kind === 'step' ? 0xe0902a : 0x5865f2,
      fields: [
        ...field('Game', report.game),
        ...field('Launcher', report.launcher),
        ...field('System', report.system),
        ...field('Task', report.kind !== 'step' ? report.label : ''),
        ...field('Contact', report.contact ? clip(report.contact, CONTACT) : '')
      ],
      footer: { text: `Report ${report.id}` },
      timestamp: new Date(report.at || Date.now()).toISOString()
    }],
    attachments: files.map((file, index) => ({ id: index, filename: file.name }))
  };
}

// multipart/form-data by hand, so it goes through Electron's net.fetch (and the system's proxy) as one buffer.
function multipart(payload, files, boundary = `----orre${crypto.randomBytes(12).toString('hex')}`) {
  const chunks = [];
  const part = (headers, body) => chunks.push(Buffer.from(`--${boundary}\r\n${headers}\r\n\r\n`), body, Buffer.from('\r\n'));
  part('Content-Disposition: form-data; name="payload_json"\r\nContent-Type: application/json', Buffer.from(JSON.stringify(payload)));
  files.forEach((file, index) => part(
    `Content-Disposition: form-data; name="files[${index}]"; filename="${file.name}"\r\nContent-Type: ${file.name.endsWith('.gz') ? 'application/gzip' : 'text/plain; charset=utf-8'}`,
    file.data));
  chunks.push(Buffer.from(`--${boundary}--\r\n`));
  return { body: Buffer.concat(chunks), contentType: `multipart/form-data; boundary=${boundary}` };
}

// Sends a report: { report, log, crashReport, settings }. Resolves to { id, bytes } once Discord has the message.
// The server answers 413 and 429 as Discord does (src/reports.js there), and 429 with a minute to wait for its own limit.
async function send({ fetch, url = endpoint(), report, log, crashReport, settings,
  budgets = BUDGETS,
  wait = ms => new Promise(resolve => setTimeout(resolve, ms)) }) {
  let lastStatus = 0;
  for (const budget of budgets) {
    const files = await prepareFiles({ log, crashReport, settings }, budget);
    const { body, contentType } = multipart(message(report, files), files);
    for (let attempt = 0; attempt < 2; attempt++) {
      let response;
      try {
        response = await fetch(url, { method: 'POST', headers: { 'Content-Type': contentType }, body });
      } catch (error) {
        throw new Error(`Couldn't send the logs: ${error.message}. Check your connection and try again.`);
      }
      lastStatus = response.status;
      if (response.ok) return { id: report.id, bytes: body.length };
      if (response.status === 429 && attempt === 0) {
        let after = 2;
        try { after = Number((await response.json()).retry_after) || after; } catch (_) { /* not JSON */ }
        if (after > 10) break; // the server's own limit: not worth the wait
        await wait(after * 1000);
        continue;
      }
      break;
    }
    if (lastStatus !== 413) break;
  }
  if (lastStatus === 413) throw new Error('The logs were too large to send, even cut down.');
  if (lastStatus === 429) throw new Error('Too many reports were sent from here just now. Try again in a minute.');
  throw new Error(`Sending logs isn't working right now (the server answered ${lastStatus}). Try again later, or save the log from the activity log.`);
}

module.exports = { endpoint, newId, redact, readBounded, fitText, prepareFiles, message, multipart, send, BUDGETS };
