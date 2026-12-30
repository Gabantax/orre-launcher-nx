'use strict';

// HD images of the sprites the launcher gives the game (pokemon-packs.js hdSprites): the battle faces and body sprites
// of later generations' and packs' Pokémon and of their forms, made from the pictures they came from at a whole multiple
// of the game's size. The game draws a 42x42 face stretched to the screen's size, so without one a 3DS model's face
// (from a 128x128 picture) looked soft beside the disc's own, which the HD pack has upscaled.
//
// They are HD textures as a pack's are (texture-pack-lookup.js), named after the textures the game makes of the
// sprites, written to a folder of the launcher's own that the game reads after the HD packs (main.js). Colosseum draws
// the sprites as they are (RGBA8); XD makes its faces RGB5A3 and round (the game's host/xd/packs.c xd_sprite), so its
// names are of those, and its HD faces are round too. XD uses indexed animation sheets for box icons. The folder keeps only the current
// pack's images, reusing files when the source, texture and scale still match.

const crypto = require('node:crypto');
const fs = require('node:fs');
const path = require('node:path');
const texturePackLookup = require('./texture-pack-lookup');
const { png } = require('./pokedex');
const { outlineBox } = require('./sprite-scale');

const RGBA8 = 6, RGB5A3 = 5;
const NAMES_FILE = 'names.json';     // texels' SHA-1 -> texture name: XXH64 in BigInts takes about 1 ms a sprite
const FACE_SIDE = 42, FACE_ROUND = 45;   // XD's faces: 42x42 squares, see-through outside a circle of radius 22.5

// A face's texels (RGBA8, as the launcher writes them) as XD's game makes them (xd_sprite): RGB5A3 in 4x4 tiles, and
// for a face (42 wide, a whole number of squares high) clear outside each square's circle.
function xdTexels(data, width, height, round = true) {
  const across = Math.ceil(width / 4), down = Math.ceil(height / 4), out = Buffer.alloc(across * down * 32);
  round = round && width === FACE_SIDE && height % FACE_SIDE === 0;
  for (let t = 0; t < across * down; t++) for (let i = 0; i < 16; i++) {
    const at = t * 64, a = data[at + i * 2], r = data[at + i * 2 + 1], g = data[at + 32 + i * 2], b = data[at + 32 + i * 2 + 1];
    let v = a >= 0xe0 ? 0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3) : (a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | (b >> 4);
    if (round) {
      const dx = ((t % across) * 8 + (i & 3) * 2) - (FACE_SIDE - 1), dy = (Math.floor(t / across) * 4 + (i >> 2)) % FACE_SIDE * 2 - (FACE_SIDE - 1);
      if (dx * dx + dy * dy > FACE_ROUND * FACE_ROUND) v = 0;
    }
    out.writeUInt16BE(v, t * 32 + i * 2);
  }
  return out;
}

// An HD face clear outside each square's circle, as XD's are, at `scale` times the size.
function roundFace(image, scale) {
  const side = FACE_SIDE * scale, radius = FACE_ROUND / 2 * scale, rgba = Buffer.from(image.rgba);
  for (let y = 0; y < image.height; y++) for (let x = 0; x < image.width; x++) {
    const dx = x + 0.5 - side / 2, dy = y % side + 0.5 - side / 2;
    if (dx * dx + dy * dy > radius * radius) rgba.fill(0, (y * image.width + x) * 4, (y * image.width + x) * 4 + 4);
  }
  return { ...image, rgba };
}

// The texture name the game looks up for a sprite, for `game` ('colosseum' or 'xd'), or null when that game doesn't
// show it (XD's body sprites).
function textureName(sprite, game) {
  if (sprite.kind === 'dance') return game === 'xd'
    ? texturePackLookup.textureNames({ ...sprite, format: 9 })[0] : null;
  if (game === 'xd') {
    if (sprite.kind !== 'face') return null;
    return texturePackLookup.textureNames({ data: xdTexels(sprite.data, sprite.width, sprite.height), format: RGB5A3, width: sprite.width, height: sprite.height })[0];
  }
  return texturePackLookup.textureNames({ data: sprite.data, format: RGBA8, width: sprite.width, height: sprite.height })[0];
}

const readJson = file => { try { return JSON.parse(fs.readFileSync(file, 'utf8')); } catch (_) { return {}; } };

function writeIndex(folder, names) {
  const target = path.join(folder, NAMES_FILE);
  fs.writeFileSync(target + '.part', JSON.stringify(names));
  fs.renameSync(target + '.part', target);
}

// Writes `sprites` (pokemon-packs.js hdSprites) to `folder` for `game`, and removes the images there of sprites that
// aren't. Returns { folder, written, kept, removed }, or { folder: null } when there are none.
function writeFolder(folder, sprites, game, progress = () => {}) {
  const known = readJson(path.join(folder, NAMES_FILE)), names = {}, wanted = new Map();
  for (const sprite of sprites) {
    // The low-resolution name can stay the same across a scale or source change.
    const hash = crypto.createHash('sha1').update(sprite.data);
    for (const bytes of [sprite.palette, sprite.png, sprite.shinyPng]) if (bytes) hash.update(bytes);
    const key = ['v2', game, sprite.kind, sprite.scale, sprite.outline ? 'outline' : 'plain', hash.digest('hex')].join(':');
    const name = Object.hasOwn(known, key) ? known[key] : textureName(sprite, game);
    // A single low-res texture can have several HD sources. Only the first
    // source owns the output file, so never mark the others as cached.
    if (!name || wanted.has(name + '.png')) continue;
    names[key] = name;
    wanted.set(name + '.png', { sprite, cached: known[key] === name });
  }
  let written = 0, kept = 0, removed = 0;
  if (wanted.size) fs.mkdirSync(folder, { recursive: true });
  let present = [];
  try { present = fs.readdirSync(folder); } catch (_) { /* none yet */ }
  for (const file of present) {
    if (!/^tex1_.*\.png$/i.test(file) || wanted.has(file)) continue;
    try { fs.rmSync(path.join(folder, file), { force: true }); removed++; } catch (_) { /* in use: it stays, unread */ }
  }
  const have = new Set(present);
  const total = [...wanted].filter(([file, entry]) => !entry.cached || !have.has(file)).length;
  if (total) {
    // Invalidate old owners before replacing any PNG. If interrupted, a retry
    // can trust only files that were already current before this batch.
    const retained = Object.entries(known).filter(([key, name]) =>
      names[key] === name && have.has(name + '.png'));
    if (retained.length !== Object.keys(known).length) writeIndex(folder, Object.fromEntries(retained));
    progress(0, total);
  }
  for (const [file, { sprite, cached }] of wanted) {
    if (cached && have.has(file)) { kept++; continue; }
    let image = sprite.image();
    if (sprite.outline) image = outlineBox(image);
    if (game === 'xd' && sprite.kind === 'face') image = roundFace(image, sprite.scale);
    // written whole under another name first, so a file cut short (a full drive) is never read
    const target = path.join(folder, file), part = `${target}.part`;
    fs.writeFileSync(part, png(image.width, image.height, image.rgba));
    fs.renameSync(part, target);
    written++;
    progress(written, total);
  }
  if (!wanted.size && !present.some(file => /^tex1_/i.test(file))) return { folder: null, written, kept, removed };
  writeIndex(folder, names);
  return { folder: wanted.size ? folder : null, written, kept, removed };
}

function writeInWorker(folder, inputs, game, progress = () => {}) {
  const { Worker } = require('node:worker_threads');
  return new Promise((resolve, reject) => {
    const worker = new Worker(path.join(__dirname, 'hd-sprites-worker.js'), { workerData: { folder, inputs, game } });
    let result;
    worker.on('message', message => {
      if (message.result) result = message.result;
      else progress(message.done, message.total);
    });
    worker.once('error', reject);
    worker.once('exit', code => {
      if (code === 0 && result) resolve(result);
      else reject(new Error('HD sprite worker exited without completing (code ' + code + ')'));
    });
  });
}

module.exports = { writeInWorker, xdTexels, roundFace, textureName, writeFolder, NAMES_FILE };
