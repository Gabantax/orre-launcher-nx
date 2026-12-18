'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const { gcm } = require('./disc-fixture');
const { normalizeSettings } = require('../src/port');
const { playEnvironment } = require('../src/language-packs');
const { rewrite } = require('../src/hero-pronouns');
const { colosseum, xd } = require('../src/hero-dialogue');

test('pronouns default to the disc wording and keep only the three supported choices', () => {
  for (const pronouns of [undefined, 'other', '../she', 5]) assert.equal(normalizeSettings({ pronouns }).pronouns, 'he');
  for (const pronouns of ['he', 'she', 'they']) assert.equal(normalizeSettings({ pronouns, language: 'de' }).pronouns, pronouns);
});

test('English dialogue distinguishes contractions, agreement, possessives and family terms', () => {
  const line = "He's here, just like us. But he's late.";
  assert.equal(rewrite(line, colosseum.m1_out[0x4e53], 'he'), line);
  assert.equal(rewrite(line, colosseum.m1_out[0x4e53], 'they'), "They're here, like us. But they're late.");
  assert.equal(rewrite("The visitor here says he's come.", xd.m2_out[0x9107], 'they'), "The visitor says they've come.");
  assert.equal(rewrite('He has won!', colosseum.fight_common[0x547e], 'they'), 'They have won!');
  assert.equal(rewrite('This is his room.', colosseum.d2_cloud_3[0x5343], 'she'), 'This is her room.');
  const jovi = "Big brother says he'd help. JOVI saw him.";
  assert.equal(rewrite(jovi, xd.m5_out[0x9cae], 'she'), "Big sister says she'd help. JOVI saw her.");
  assert.equal(rewrite(jovi, xd.m5_out[0x9cae], 'they'), "Big sibling says they'd help. JOVI saw them.");
  assert.equal(rewrite('My son and daughter!', xd.m5_labo_2f[0x9e16], 'she'), 'My daughters!');
  assert.equal(rewrite('My son and daughter!', xd.m5_labo_2f[0x9e16], 'they'), 'My children!');
});

test('other people and unrelated uses of the same word stay intact', () => {
  assert.equal(rewrite('Big brother, he waved!', xd.m5_apart_1f[0x9c8d], 'they'), 'Big sibling, he waved!');
  assert.equal(rewrite('That man is your boyfriend, not my boyfriend.', colosseum.m3_out[0x51f2], 'she'),
    'That woman is your girlfriend, not my boyfriend.');
  assert.equal(rewrite('My brother is here.', xd.m2_building_1f[0x90db], 'she'), 'My brother is here.');
  assert.equal(rewrite('Big brother!', xd.m5_out[0x9cae], 'they'), 'Big brother!'); // unexpected text, missing the other edits
});

// A small US disc with one archive. Two keys share the same string but only one refers to the hero.
function dialogueDisc() {
  const bytes = gcm();
  bytes.writeUInt32BE(0x30, 0x428);
  bytes.write('M1_out.fsys\0', 0x3018);
  const archive = bytes.subarray(0x3800);
  archive.fill(0);
  archive.write('FSYS');
  archive.writeUInt32BE(1, 0x0c);
  archive.writeUInt32BE(0x40, 0x18);
  archive.writeUInt32BE(0x50, 0x40);
  archive.writeUInt32BE(0x60, 0x50);
  archive.writeUInt32BE(0x100, 0x64);
  archive.writeUInt32BE(0x100, 0x68);
  archive.writeUInt32BE(5, 0x80);
  const group = archive.subarray(0x100);
  group[3] = 1;
  group.writeUInt16BE(2, 4);
  group.write('US', 6);
  group.writeUInt32BE(0x4e53, 0x10);
  group.writeUInt32BE(0x20, 0x14);
  group.writeUInt32BE(0x4e54, 0x18);
  group.writeUInt32BE(0x20, 0x1c);
  const text = Buffer.from("He's here, just like us!", 'utf16le').swap16();
  Buffer.concat([Buffer.from('ffff0700ffff2bffff00', 'hex'), text, Buffer.from('ffff03ffff02', 'hex')]).copy(group, 0x20);
  return bytes;
}

test('story launch generates a private text pack with the original font, names, colours and breaks', async t => {
  const cacheFolder = fs.mkdtempSync(path.join(os.tmpdir(), 'colo-pronouns-'));
  t.after(() => fs.rmSync(cacheFolder, { recursive: true, force: true }));
  const rom = path.join(cacheFolder, 'disc.iso'), dir = path.join(cacheFolder, 'languages');
  const launch = (pronouns, language = 'en', battle = false) =>
    playEnvironment({ pronouns, language }, dir, { rom, game: 'colosseum', cacheFolder, battle });
  assert.deepEqual(await launch('he'), {});
  assert.deepEqual(await launch('they', 'en', true), {});
  assert.deepEqual(await launch('she', 'missing'), {});
  const pack = path.join(dir, 'fr');
  fs.mkdirSync(pack, { recursive: true });
  fs.writeFileSync(path.join(pack, 'text.txt'), 'French');
  assert.deepEqual(await launch('they', 'fr'), { COLO_LANGUAGE: pack });
  const original = dialogueDisc();
  fs.writeFileSync(rom, original);
  for (const [choice, subject] of [['she', "She's"], ['they', "They're"]]) {
    const { COLO_LANGUAGE } = await launch(choice);
    const lines = fs.readFileSync(path.join(COLO_LANGUAGE, 'text.txt'), 'utf8').trim().split('\n').filter(line => !line.startsWith('#'));
    assert.deepEqual(lines, ['[font 1]', `4e53\t{07:00}{2b}\\n${subject} here, like us!{03}{02}`]);
  }
  assert.deepEqual(fs.readFileSync(rom), original);
  assert.deepEqual(await launch('he'), {});
});

for (const [game, variable, archives] of [['colosseum', 'COLO_TEST_DISC', colosseum], ['xd', 'XD_TEST_DISC', xd]]) {
  const rom = process.env[variable];
  test(`${game}: every selected message is present once in both packs`, { skip: !rom && `set ${variable} to the US disc` }, async t => {
    const cacheFolder = fs.mkdtempSync(path.join(os.tmpdir(), 'colo-pronouns-'));
    t.after(() => fs.rmSync(cacheFolder, { recursive: true, force: true }));
    const keys = Object.values(archives).flatMap(lines => Object.keys(lines).map(key => Number(key).toString(16))).sort();
    assert.equal(new Set(keys).size, keys.length);
    for (const pronouns of ['she', 'they']) {
      const env = await playEnvironment({ language: 'en', pronouns }, null, { rom, game, cacheFolder });
      const text = fs.readFileSync(path.join(env.COLO_LANGUAGE, 'text.txt'), 'utf8');
      assert.deepEqual([...text.matchAll(/^([a-f0-9]+)\t/gm)].map(match => match[1]).sort(), keys);
    }
  });
}
