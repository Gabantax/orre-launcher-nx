'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const dir = path.join(__dirname, '..', 'scripts', '3ds2pkx');
const python = ['python3', 'python'].find(name => spawnSync(name, ['--version']).status === 0);

test('3DS Mega forms use their own voice and an extra one-shot section only when motion 7 exists', { skip: !python }, () => {
  const result = spawnSync(python, ['-I', '-c', `
import ast, sys, types
sys.path.insert(0, sys.argv[1])
import cries
voices = {'PV006_M01': 1, 'PV006_M02': 2, 'PV006_F01': 3, 'PV384_F01': 4}
assert cries.form_cry_entry(voices, 'PV006', 1, True) == 1
assert cries.form_cry_entry(voices, 'PV006', 2, True) == 2
assert cries.form_cry_entry(voices, 'PV006', 1, False) == 3
assert cries.form_cry_entry(voices, 'PV384', 1, True) == 4
assert cries.form_cry_entry(voices, 'PV384', 2, True) is None

# Load just the selector and the slot mappings. The rest of convert.py needs the GameCube add-on.
tree = ast.parse(open(sys.argv[1] + '/convert.py', encoding='utf-8').read())
tree.body = [n for n in tree.body if (isinstance(n, ast.FunctionDef) and n.name == '_select_battle_motions')
             or (isinstance(n, ast.Assign) and getattr(n.targets[0], 'id', '').endswith('SLOTS'))]
gfmotion = types.SimpleNamespace(read_gfmotion=lambda blob: blob)
exec(compile(tree, 'convert.py', 'exec'))
motion = {'frames': 90, 'bones': {'root': {}}}
bank = [motion] + [None] * 6 + [motion]
_, base, normal = _select_battle_motions(bank)
_, mega, clips = _select_battle_motions(bank, mega=True)
assert len(base) == 17 and 7 not in normal
assert mega == base + [(4, [7])] and clips == normal + [7]
assert _select_battle_motions(bank[:7], mega=True)[1] == base
`, dir], { encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr);
});

test('both Primal forms request the reveal and keep their F01 cry when upgrading a Mega-only pack', { skip: !python }, () => {
  const result = spawnSync(python, ['-I', '-c', `
import pathlib, sys, tempfile, types
sys.path.insert(0, sys.argv[1])
sys.modules['convert'] = types.SimpleNamespace()
import make_pack as pack
rom = types.SimpleNamespace(variations=lambda n: [(1, False, None)], read_pokemon_slot=lambda *args: {},
                            garc=lambda path: types.SimpleNamespace(get_entry=lambda entry, decomp: entry))
game = types.SimpleNamespace(species=lambda n: {'name': 'Base'}, form_name=lambda n, f: 'Primal Reversion',
                             form_info=lambda n, f: {})
pack.cries.cry_label = lambda rom, voices, n: 'PV%d' % n
pack.cries.cry_wav = lambda entry: (entry, 2.5)
def pair(*args, **kwargs):
    assert kwargs['mega']
    return b'normal', b'shiny'
pack.convert.convert_pair = pair
for n in [382, 383]:
    pack.here.update(rom=rom, game=game, folders={n: 'base'}, keep=True, cry_map={'PV%d_F01' % n: b'voice'})
    with tempfile.TemporaryDirectory() as folder:
        root = pathlib.Path(folder)
        (root / pack.STAMP).write_text('33')
        form = root / 'forms' / 'primal-reversion'
        form.mkdir(parents=True)
        for file in (*pack.FORM_FILES, 'cry.wav'):
            (form / file).write_bytes(b'old')
        pack.make_forms(n, folder, [])
        assert (form / 'model.pkx').read_bytes() == b'normal'
        assert (form / 'model-shiny.pkx').read_bytes() == b'shiny'
        assert (form / 'cry.wav').read_bytes() == b'voice'
`, dir], { encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr);
});
