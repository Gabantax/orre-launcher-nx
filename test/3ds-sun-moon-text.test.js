'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const port = require('../src/port');

const DIR = path.join(__dirname, '..', 'scripts', '3ds2pkx');
const python = ['python3', 'python'].find(name => spawnSync(name, ['--version']).status === 0);

function run(code) {
  const result = spawnSync(python, ['-I', '-c', `import sys; sys.path.insert(0, sys.argv[1])\n${code}`, DIR], { encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr);
  return result.stdout.trim();
}

// Dec 15 report: with a Sun or Moon ROM the Pokédex's Look menu named Alolan Meowth's look with Alolan Golem's Pokédex
// entry. Sun and Moon's text files are numbered five lower than Ultra Sun's (pk3DS TextReference), so file 119, Ultra
// Sun's form names, is Sun's Pokédex entries.
test('3DS text: Sun and Moon read their own text files, Ultra Sun and Ultra Moon theirs', { skip: !python }, () => {
  assert.equal(run(`
import usumdata
class Rom: pass
def files(code):
    rom = Rom(); rom.product_code = code
    return usumdata.TEXT_FILES[usumdata.is_ultra(rom)]
assert files('CTR-P-A2AA')['forms'] == 119 and files('CTR-P-A2BA')['species'] == 60
sun, moon = files('CTR-P-BNDA'), files('CTR-P-BNEA')
assert sun == moon == {'species': 55, 'abilities': 96, 'move_descs': 112, 'moves': 113, 'forms': 114}, sun
assert files('unknown')['forms'] == 119
print('ok')
`), 'ok');
});

test('3DS text: form names are the file\'s last lines, however many Pokémon the game has', { skip: !python }, () => {
  assert.equal(run(`
import usumdata
# four Pokémon (lines 0-4 the National Dex's, then a blank), #1 with two other forms, #3 with one
names = ['', '', '', '', '', '', 'Mega A', 'Mega B', 'Alola Form']
t = usumdata.form_name_table(names, [3, 1, 2, 1])
assert t == {(1, 1): 'Mega A', (1, 2): 'Mega B', (3, 1): 'Alola Form'}, t
# a file too short to hold the forms after the Pokédex's names isn't a form names file: no names, not other text
assert usumdata.form_name_table(['x'] * 4, [3, 1, 2, 1]) == {}
print('ok')
`), 'ok');
});

test('3DS models: a Sun or Moon ROM\'s Pokémon made before the text fix are made again, Ultra Sun\'s are not', () => {
  const models = fs.mkdtempSync(path.join(os.tmpdir(), 'usum-sunmoon-'));
  try {
    for (const n of [52, 53]) {
      fs.mkdirSync(path.join(models, String(n)));
      fs.writeFileSync(path.join(models, String(n), 'models-version.txt'), '34\n');
    }
    assert.deepEqual([...port.usumOutdated(models, [52, 53])], []);
    assert.deepEqual([...port.usumOutdated(models, [52, 53], { sunMoon: true })].sort(), [52, 53]);
    fs.writeFileSync(path.join(models, '52', 'models-version.txt'), '35\n');
    assert.deepEqual([...port.usumOutdated(models, [52, 53], { sunMoon: true })], [53]);
  } finally {
    fs.rmSync(models, { recursive: true, force: true });
  }
});

test('3DS models: form folders an older converter named otherwise are removed, others kept', { skip: !python }, () => {
  const forms = fs.mkdtempSync(path.join(os.tmpdir(), 'usum-forms-'));
  try {
    for (const [dir, files] of [['alola-form', ['model.pkx']], ['it-fires-rocks', ['model.pkx', 'face.png', 'cry.wav']], ['mine', ['notes.txt']]]) {
      fs.mkdirSync(path.join(forms, dir));
      for (const file of files) fs.writeFileSync(path.join(forms, dir, file), 'x');
    }
    fs.writeFileSync(path.join(forms, 'forms.json'), '[]');
    const result = spawnSync(python, ['-I', '-c', `import sys; sys.path.insert(0, sys.argv[1])
sys.modules['convert'] = type(sys)('convert'); sys.modules['cries'] = type(sys)('cries')
import make_pack
make_pack.drop_unlisted(sys.argv[2], {'alola-form'})`, DIR, forms], { encoding: 'utf8' });
    assert.equal(result.status, 0, result.stderr);
    assert.deepEqual(fs.readdirSync(forms).sort(), ['alola-form', 'forms.json', 'mine']);
  } finally {
    fs.rmSync(forms, { recursive: true, force: true });
  }
});
