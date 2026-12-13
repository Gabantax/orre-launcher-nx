'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const heroLook = require('../src/hero-look');
const hsd = require('../src/hsd-model');
const { prepareMirorIcon } = require('../src/miror-icon');

function setup(t) {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'miror-icon-'));
  t.after(() => fs.rmSync(folder, { recursive: true, force: true }));
  const reads = [], errors = [];
  t.mock.method(heroLook, 'readFile', (rom, _name, { file }, { game }) => {
    reads.push([game, file]);
    return Buffer.from(rom);
  });
  t.mock.method(hsd, 'parseModel', () => ({ joints: [{}], motions: [], animations: [{}], textures: [] }));
  t.mock.method(hsd, 'parseClip', () => ({ values: new Float32Array(18) }));
  const prepare = (rom, game, draw) => prepareMirorIcon(rom, game, folder, error => errors.push(error), draw);
  return { folder, reads, errors, prepare };
}

const size = 4 * (128 * 128 + 32 * 32);

test('the slot symbol comes from the selected game and only renders again for a different model or invalid cache', async t => {
  const { reads, errors, prepare } = setup(t);
  let renders = 0;
  const draw = (game, _model, pose) => {
    assert.equal(pose.length, 9);
    renders++;
    return new Uint8Array(size).fill(game === 'xd' ? 2 : 1);
  };
  const file = await prepare('model', 'colosseum', draw);
  assert.equal(await prepare('model', 'colosseum', draw), file);
  assert.equal(renders, 1);
  const xd = await prepare('model', 'xd', draw);
  assert.deepEqual(reads[0], ['colosseum', 'pkx_boss555_a1.fsys']);
  assert.deepEqual(reads[2], ['xd', 'pkx_mirrabo_0101.fsys']);
  assert.notEqual(xd, file);
  assert.deepEqual(fs.readFileSync(file), Buffer.concat([Buffer.from('MB1C'), Buffer.alloc(size, 1)]));
  assert.deepEqual(fs.readFileSync(xd), Buffer.concat([Buffer.from('MB1X'), Buffer.alloc(size, 2)]));
  assert.notEqual(await prepare('replacement', 'xd', draw), xd);
  for (const bad of [Buffer.from('MB1C'), fs.readFileSync(xd), Buffer.concat([Buffer.from('MB1C'), Buffer.alloc(size)])]) {
    fs.writeFileSync(file, bad);
    assert.equal(await prepare('model', 'colosseum', draw), file);
  }
  assert.equal(renders, 6);
  assert.deepEqual(errors, []);
});

test('failed or empty slot renders allow play without publishing an unusable image', async t => {
  const { folder, errors, prepare } = setup(t);
  assert.equal(await prepare('disc', 'xd', () => { throw new Error('No WebGL'); }), null);
  assert.equal(await prepare('disc', 'xd', () => new Uint8Array(size)), null);
  assert.equal(await prepare('disc', 'xd', () => new Uint8Array(20)), null);
  assert.equal(errors.length, 3);
  assert.deepEqual(fs.readdirSync(folder), []);
});
