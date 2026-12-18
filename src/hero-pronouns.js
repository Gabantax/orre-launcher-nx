'use strict';

// A text-only English pack, made locally from the player's disc. The port looks up each
// message by key and falls back to the disc for everything else (host/language.c).
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const { Disc } = require('./disc');
const fsys = require('./fsys');
const dialogue = require('./hero-dialogue');

// Keep line breaks as newlines until after the edits so a word at the start of a line
// still has a word boundary. Other controls (names, colours, pages, etc.) stay opaque.
const ARGUMENT = new Set([0x07, 0x09, 0x38, 0x53, 0x5b, 0x5c]);
function readText(data, at) {
  let text = '';
  while (at + 2 <= data.length) {
    const unit = data.readUInt16BE(at);
    at += 2;
    if (!unit) return text;
    if (unit === 0xffff) {
      const code = data.readUInt8(at++);
      const arg = ARGUMENT.has(code) ? ':' + data.readUInt8(at++).toString(16).padStart(2, '0') : '';
      text += code === 0 ? '\n' : '{' + code.toString(16).padStart(2, '0') + arg + '}';
    } else {
      const ch = String.fromCharCode(unit);
      if ('\\{}'.includes(ch)) text += '\\';
      text += unit < 32 ? '\\u' + unit.toString(16).padStart(4, '0') : ch;
    }
  }
  throw new Error('Incomplete dialogue on the game disc.');
}

function rewrite(text, edits, pronouns) {
  if (!edits || !['she', 'they'].includes(pronouns)) return text;
  const original = text;
  for (const [word, she, they] of edits) {
    const next = pronouns === 'she' ? she : they;
    // The phrases in hero-dialogue are whole words, with spaces, apostrophes and hyphens.
    const changed = text.replace(new RegExp('\\b' + word + '\\b', 'gi'), match =>
      match[0] === match[0].toUpperCase() ? next[0].toUpperCase() + next.slice(1) : next);
    if (changed === text) return original; // never apply only part of a line's edits
    text = changed;
  }
  return text;
}

function* groups(disc, archive) {
  if (archive === 'main.dol') {
    // XD's news reports are in the executable's US message group.
    yield disc.dol().subarray(0x374fc0);
  } else if (disc.files.has(archive + '.fsys')) {
    for (const entry of fsys.entries(disc.file(archive + '.fsys')))
      if (entry.type === 5) yield entry.data();
  }
}

function packText(disc, game, pronouns) {
  const fonts = [[], []];
  for (const [archive, lines] of Object.entries(dialogue[game])) {
    for (const data of groups(disc, archive)) {
      if (data.length < 0x10 || data.readUInt16BE(0) !== 0 || data.toString('ascii', 6, 8) !== 'US') continue;
      const count = data.readUInt16BE(4);
      for (let i = 0; i < count; i++) {
        const at = 0x10 + i * 8, key = data.readUInt32BE(at);
        if (!lines[key]) continue;
        const text = readText(data, data.readUInt32BE(at + 4));
        const changed = rewrite(text, lines[key], pronouns);
        if (changed !== text) fonts[data[3]].push(key.toString(16) + '\t' + changed.replaceAll('\n', '\\n'));
      }
    }
  }
  return fonts.flatMap((lines, i) => lines.length ? ['[font ' + i + ']', ...lines] : []).join('\n');
}

function makePack(rom, game, pronouns, root) {
  // Reading every area can take a while on a hard drive. Keep one file per choice
  // and rebuild it when the disc or the edits change.
  const folder = path.join(root, 'pronouns', game, pronouns);
  const file = path.join(folder, 'text.txt');
  const { size, mtimeMs } = fs.statSync(rom);
  const hash = crypto.createHash('sha256').update(JSON.stringify([1, rom, size, mtimeMs, dialogue[game], pronouns])).digest('hex');
  const header = '# ' + hash + '\n';
  if (fs.existsSync(file) && fs.readFileSync(file, 'utf8').startsWith(header)) return folder;
  const disc = new Disc(rom);
  try {
    const text = packText(disc, game, pronouns);
    if (!text) throw new Error('No matching English dialogue on the game disc.');
    fs.mkdirSync(folder, { recursive: true });
    fs.writeFileSync(file + '.tmp', header + text + '\n');
    fs.renameSync(file + '.tmp', file);
    return folder;
  } finally { disc.close(); }
}

module.exports = { rewrite, makePack };
