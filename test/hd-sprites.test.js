'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const gx = require('../src/gx-texture');
const packs = require('../src/pokemon-packs');
const hdSprites = require('../src/hd-sprites');
const lookup = require('../src/texture-pack-lookup');
const { png } = require('../src/pokedex');

const header = (width, height) => { const out = Buffer.alloc(0x80); out.writeUInt16BE(width, 0); out.writeUInt16BE(height, 2); out[0x0b] = 0x45; out.writeUInt32BE(0x80, 0x28); return out; };
const HEADERS = { face: header(42, 84), body: header(64, 64) };
// a picture whose left half is red and right half blue, so a mirror shows
function picture(size, alpha = 255) {
  const rgba = Buffer.alloc(size * size * 4);
  for (let i = 0; i < size * size; i++) rgba.set(i % size < size / 2 ? [255, 0, 0, alpha] : [0, 0, 255, alpha], i * 4);
  return png(size, size, rgba);
}
const temp = () => fs.mkdtempSync(path.join(os.tmpdir(), 'hd-sprites-'));

test('a sprite from a picture at least twice its size is HD in the file compile makes, at a whole multiple of its size', () => {
  const face = packs.spriteFile('face', HEADERS.face, picture(128), null, packs.threeDsFace);
  const body = packs.spriteFile('body', HEADERS.body, picture(128));
  const small = packs.spriteFile('face', HEADERS.face, picture(48));
  const bytes = packs.compile({ pokemon: [
    { id: 474, base: { id: 25 }, name: 'TEST', row: Buffer.alloc(0x11c), assets: { face } },
    { id: 475, base: { id: 25 }, name: 'SMALL', row: Buffer.alloc(0x11c), assets: { body, face: small } }
  ] });
  const sprites = packs.hdSprites(bytes);
  assert.deepEqual(sprites.map(each => [each.kind, each.width, each.height, each.scale]), [['face', 42, 84, 3], ['body', 64, 64, 2]]);
  assert.deepEqual(sprites[0].data, face.subarray(0x80));
  const image = sprites[0].image();
  assert.deepEqual([image.width, image.height], [126, 252]);
  // the face's reader (mirrored) is the HD image's too: blue on the left now, in the normal face and the shiny one below
  assert.deepEqual([...image.rgba.subarray(0, 4)], [0, 0, 255, 255]);
  assert.deepEqual([...image.rgba.subarray((126 * 251 + 125) * 4, (126 * 251 + 125) * 4 + 4)], [255, 0, 0, 255]);
  assert.deepEqual([sprites[1].image().width, sprites[1].image().height], [128, 128]);
  // a file made without them has none
  assert.deepEqual(packs.hdSprites(packs.compile({ forms: [] })), []);
});

test('XD\'s face texels are the game\'s: RGB5A3, clear outside each square\'s circle', () => {
  const face = packs.spriteFile('face', HEADERS.face, picture(42));
  const data = face.subarray(0x80), texels = hdSprites.xdTexels(data, 42, 84);
  assert.equal(texels.length, gx.textureSize(5, 42, 84));
  const rgba = gx.decode(5, 42, 84, texels), at = (x, y) => [...rgba.subarray((y * 42 + x) * 4, (y * 42 + x) * 4 + 4)];
  assert.deepEqual(at(0, 0), [0, 0, 0, 0]);            // a corner of the normal face
  assert.deepEqual(at(41, 42), [0, 0, 0, 0]);          // and of the shiny one
  assert.deepEqual(at(5, 21), [255, 0, 0, 255]);       // inside: opaque, as it was
  assert.deepEqual(at(36, 63), [0, 0, 255, 255]);
  // half see-through: 3 bits of alpha and 4 of each colour
  const soft = hdSprites.xdTexels(packs.spriteFile('face', HEADERS.face, picture(42, 0x80)).subarray(0x80), 42, 84, false);
  assert.equal(soft.readUInt16BE(0), (0x80 >> 5) << 12 | 0xf << 8);
});

test('the names are the game\'s for each game, and XD has no body sprites', () => {
  const face = { kind: 'face', width: 42, height: 84, data: packs.spriteFile('face', HEADERS.face, picture(84)).subarray(0x80) };
  assert.equal(hdSprites.textureName(face, 'colosseum'), lookup.textureNames({ data: face.data, format: 6, width: 42, height: 84 })[0]);
  assert.match(hdSprites.textureName(face, 'xd'), /^tex1_42x84_[0-9a-f]{16}_5$/);
  assert.equal(hdSprites.textureName({ ...face, kind: 'body', width: 64, height: 64 }, 'xd'), null);
});

test('the folder keeps the file\'s images: made once, and an image of a sprite gone is removed', () => {
  const folder = temp();
  try {
    const one = packs.spriteFile('face', HEADERS.face, picture(128)), two = packs.spriteFile('body', HEADERS.body, picture(128));
    const sprites = packs.hdSprites(packs.compile({ forms: [{ id: 37, form: 1, model: Buffer.alloc(0x100), face: one, body: two }] }));
    assert.deepEqual(hdSprites.writeFolder(folder, sprites, 'colosseum'), { folder, written: 2, kept: 0, removed: 0 });
    const faceFile = `${hdSprites.textureName(sprites[0], 'colosseum')}.png`;
    const image = packs.decodePng(fs.readFileSync(path.join(folder, faceFile)));
    assert.deepEqual([image.width, image.height], [126, 252]);
    assert.deepEqual(hdSprites.writeFolder(folder, sprites, 'colosseum'), { folder, written: 0, kept: 2, removed: 0 });
    assert.deepEqual(hdSprites.writeFolder(folder, sprites.slice(0, 1), 'colosseum'), { folder, written: 0, kept: 1, removed: 1 });
    assert.deepEqual(fs.readdirSync(folder).filter(file => file.endsWith('.png')), [faceFile]);
    assert.deepEqual(hdSprites.writeFolder(folder, [], 'colosseum'), { folder: null, written: 0, kept: 0, removed: 1 });
    // XD's: the face only, round
    const xd = hdSprites.writeFolder(folder, sprites, 'xd');
    assert.deepEqual(xd, { folder, written: 1, kept: 0, removed: 0 });
    const round = packs.decodePng(fs.readFileSync(path.join(folder, `${hdSprites.textureName(sprites[0], 'xd')}.png`)));
    assert.equal(round.rgba[3], 0);
    assert.equal(round.rgba[(63 * 126 + 63) * 4 + 3], 255);
  } finally { fs.rmSync(folder, { recursive: true, force: true }); }
});

test('the HD textures switch is the only box icon setting', () => {
  const port = require('../src/port');
  const html = fs.readFileSync(require.resolve('../src/index.html'), 'utf8');
  assert.match(html, /id="textures" type="checkbox"/);
  for (const key of ['romSprites', 'outlineBoxIcons', 'boxIconStyle', 'upscaleSprites', 'gen7BoxSprites']) {
    assert.ok(!html.includes('id="' + key + '"'));
    const settings = port.normalizeSettings({ textures: false, [key]: true });
    assert.equal(settings.textures, false);
    assert.ok(!(key in settings));
  }
});

test('XD box sheets match the tiled animation and bob one native pixel per frame', () => {
  const rgba = Buffer.alloc(64 * 64 * 4);
  rgba.set([255, 0, 0, 255], (32 * 64 + 32) * 4);
  const normal = png(64, 64, rgba);
  rgba.set([0, 255, 0, 255], (32 * 64 + 32) * 4);
  const icon = packs.boxIcon(normal, png(64, 64, rgba));
  const bytes = packs.compile({ pokemon: [{ id: 474, generation: 5, base: { id: 25 }, name: 'TEST',
    row: Buffer.alloc(0x11c), assets: {}, icon }] });
  const sprites = packs.hdSprites(bytes, { game: 'xd' });
  assert.equal(sprites.length, 2);
  assert.notEqual(hdSprites.textureName(sprites[0], 'xd'), hdSprites.textureName(sprites[1], 'xd'));
  const tiles = Buffer.alloc(64 * 192);
  for (const y of [63, 126, 189]) tiles[((y >> 2) * 8 + 3) * 32 + (y & 3) * 8 + 7] = 1;
  assert.deepEqual(sprites[0].data, tiles);
  for (const [i, sprite] of sprites.entries()) {
    const { width, height, rgba } = sprite.image();
    assert.deepEqual([width, height], [256, 768]);
    for (const y of [63, 126, 189]) {
      const pos = ((y * 4 + 1) * width + 31 * 4 + 1) * 4;
      assert.equal(rgba[pos + i], 255);
      assert.ok(rgba[pos + 3] > 0);
      assert.equal(rgba[pos - 4 * width * 4 + 3], 0);
    }
  }
});

test('female Butterfree gets normal and shiny HD box pictures even without a later-generation species row', () => {
  const normal = picture(128), shiny = picture(128, 120);
  const forms = [{ id: 12, national: 12, form: packs.FORM_FEMALE, kind: 'female', model: Buffer.alloc(0x100),
    body: packs.spriteFile('body', HEADERS.body, normal), bodyShiny: packs.spriteFile('body', HEADERS.body, shiny),
    icon: packs.boxIcon(normal, shiny) }];
  const bytes = packs.compile({ forms });
  for (const [game, kind, height] of [['xd', 'dance', 768], ['colosseum', 'body', 256]]) {
    const sprites = packs.hdSprites(bytes, { game });
    assert.deepEqual(sprites.map(s => [s.kind, s.scale, s.outline]), [[kind, 4, true], [kind, 4, true]]);
    assert.notEqual(hdSprites.textureName(sprites[0], game), hdSprites.textureName(sprites[1], game));
    for (const sprite of sprites) {
      const image = sprite.image();
      assert.deepEqual([image.width, image.height], [256, height]);
    }
  }
});

test('outlined later-generation icons leave custom pack icons alone and keep XD frames separate', t => {
  const folder = temp();
  t.after(() => fs.rmSync(folder, { recursive: true, force: true }));
  const body = picture(128);
  const custom = picture(128, 120);
  const pokemon = [
    { id: 474, generation: 4, base: { id: 25 }, name: 'TEST', row: Buffer.alloc(0x11c),
      assets: { body: packs.spriteFile('body', HEADERS.body, body), face: packs.spriteFile('face', HEADERS.face, body) },
      icon: packs.boxIcon(body, body) },
    { id: 475, base: { id: 25 }, name: 'CUSTOM', row: Buffer.alloc(0x11c),
      assets: { body: packs.spriteFile('body', HEADERS.body, custom) }, icon: packs.boxIcon(custom) }
  ];
  const bytes = packs.compile({ pokemon });
  const read = options => packs.hdSprites(bytes, options);
  const xd = read({ game: 'xd' }).filter(s => s.kind === 'dance');
  assert.deepEqual(xd.map(s => [s.scale, s.outline]), [[4, true], [4, true]]);
  assert.deepEqual(read({ game: 'colosseum' }).filter(s => s.outline).map(s => [s.kind, s.scale]), [['body', 4]]);
  const plain = xd.map(s => ({ ...s, outline: false }));
  hdSprites.writeFolder(folder, plain, 'xd');
  assert.equal(hdSprites.writeFolder(folder, xd, 'xd').written, 1);
  const image = packs.decodePng(fs.readFileSync(path.join(folder, hdSprites.textureName(xd[0], 'xd') + '.png')));
  const pixel = (x, y) => [...image.rgba.subarray((y * 256 + x) * 4, (y * 256 + x + 1) * 4)];
  for (const y of [0, 256, 512]) {
    assert.equal(pixel(64, y)[3], 0);
    assert.deepEqual(pixel(64, y + 3), [0, 0, 0, 255]);
    assert.deepEqual(pixel(64, y + 20), [255, 0, 0, 255]);
    assert.equal(pixel(64, y + 255)[3], 0);
  }
});

test('only the source actually written owns a shared texture name', t => {
  const folder = temp();
  t.after(() => fs.rmSync(folder, { recursive: true, force: true }));
  const data = Buffer.alloc(64 * 64 * 4);
  const source = alpha => ({
    kind: 'body', width: 64, height: 64, data, scale: 2, png: picture(128, alpha),
    image: () => packs.decodePng(picture(128, alpha))
  });
  const a = source(120), b = source(240);
  const write = sprites => hdSprites.writeFolder(folder, sprites, 'colosseum');
  assert.equal(write([a, b]).written, 1);
  assert.equal(write([a, b]).kept, 1);
  assert.equal(write([b]).written, 1);
  const file = path.join(folder, hdSprites.textureName(b, 'colosseum') + '.png');
  assert.equal(packs.decodePng(fs.readFileSync(file)).rgba[3], 240);
  assert.equal(write([b]).kept, 1);
});

test('an interrupted replacement invalidates only affected icons before a retry', t => {
  const folder = temp();
  t.after(() => fs.rmSync(folder, { recursive: true, force: true }));
  const source = (id, alpha) => ({
    kind: 'body', width: 64, height: 64, data: Buffer.alloc(64 * 64 * 4, id),
    scale: 2, png: picture(128, alpha), image: () => packs.decodePng(picture(128, alpha))
  });
  const original = source(1, 120), replacement = source(1, 240), unchanged = source(2, 255);
  const write = (sprites, progress) => hdSprites.writeFolder(folder, sprites, 'colosseum', progress);
  const file = path.join(folder, hdSprites.textureName(original, 'colosseum') + '.png');
  write([original, unchanged]);
  assert.throws(() => write([replacement, unchanged, source(3, 180)], done => {
    if (done === 1) throw new Error('interrupted');
  }), /interrupted/);
  assert.equal(packs.decodePng(fs.readFileSync(file)).rgba[3], 240);
  assert.deepEqual(write([original, unchanged]), { folder, written: 1, kept: 1, removed: 0 });
  assert.equal(packs.decodePng(fs.readFileSync(file)).rgba[3], 120);
  assert.equal(write([original, unchanged]).kept, 2);
});

test('worker preserves XD sheets, mirrored faces and Colosseum icons and reports cache misses', async t => {
  const folder = temp();
  t.after(() => fs.rmSync(folder, { recursive: true, force: true }));
  const body = picture(128), shiny = picture(128, 120);
  const bytes = packs.compile({ pokemon: [{ id: 474, generation: 4, base: { id: 25 }, name: 'TEST', row: Buffer.alloc(0x11c),
    assets: { body: packs.spriteFile('body', HEADERS.body, body), face: packs.spriteFile('face', HEADERS.face, body, shiny, packs.threeDsFace) },
    icon: packs.boxIcon(body, shiny) }] });
  const inputs = packs.hdSpriteInputs(bytes);
  for (const game of ['xd', 'colosseum']) {
    const expected = path.join(folder, game + '-expected'), actual = path.join(folder, game);
    const { written } = hdSprites.writeFolder(expected, packs.hdSprites(bytes, { game }), game);
    const progress = [];
    const run = () => hdSprites.writeInWorker(actual, inputs, game, (done, total) => progress.push([done, total]));
    assert.equal((await run()).written, written);
    assert.deepEqual(progress[0], [0, written]);
    assert.deepEqual(progress.at(-1), [written, written]);
    for (const file of fs.readdirSync(expected))
      assert.deepEqual(fs.readFileSync(path.join(actual, file)), fs.readFileSync(path.join(expected, file)));
    progress.length = 0;
    assert.equal((await run()).kept, written);
    assert.deepEqual(progress, []);
  }
});
