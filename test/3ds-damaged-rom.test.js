'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const DIR = path.join(__dirname, '..', 'scripts', '3ds2pkx');
const python = ['python3', 'python'].find(name => spawnSync(name, ['--version']).status === 0);

function run(code) {
  // UTF-8 output, as the launcher runs its converters (main.js launch sets PYTHONUTF8): a Windows console's code page
  // can't print "→". -X utf8, as -I leaves out the PYTHON* environment variables.
  const result = spawnSync(python, ['-I', '-X', 'utf8', '-c', `import sys; sys.path.insert(0, sys.argv[1])\n${code}`, DIR],
    { encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr);
  return result.stdout.replace(/\r\n/g, '\n').trim();   // (Windows prints \r\n)
}

// A RomFS's level 3 (its files) in 4 KiB blocks, with level 2 holding each block's SHA-256, as a decrypted ROM has them.
const ROMFS = `
import hashlib, io, rom3ds
B = 0x1000
blocks = [bytes([i]) * B for i in range(8)]
l3_base, l2_base = 0x2000, 0x2000 + 8 * B
image = bytearray(l2_base + 8 * 32)
for i, block in enumerate(blocks):
    image[l3_base + i * B:l3_base + (i + 1) * B] = block
    image[l2_base + i * 32:l2_base + (i + 1) * 32] = hashlib.sha256(block).digest()
def rom(data):
    r = object.__new__(rom3ds.Rom3DS)
    r.f, r.l3_base, r.l3_size, r.hash_block, r.l2_base = io.BytesIO(bytes(data)), l3_base, 8 * B, B, l2_base
    return r
`;

test('3DS reader: blocks whose data isn\'t what the ROM\'s own hash tree says are found, as byte ranges of the file', { skip: !python }, () => {
  // Player report 9328a928 (Dec 10): a 128 MiB block of an Ultra Sun ROM read as garbage, and #558 to #655 failed.
  assert.equal(run(`${ROMFS}
assert rom(image).damaged(l3_base, 8 * B) == []
bad = bytearray(image)
for at in (l3_base + 2 * B + 5, l3_base + 3 * B, l3_base + 6 * B + B - 1):
    bad[at] ^= 0xFF
r = rom(bad)
print(r.damaged(l3_base, 8 * B) == [(l3_base + 2 * B, l3_base + 4 * B), (l3_base + 6 * B, l3_base + 7 * B)])
print(r.damaged(l3_base + 4 * B, 10) == [] and r.damaged(l3_base + 3 * B + 100, 1) == [(l3_base + 3 * B, l3_base + 4 * B)])
print(rom3ds.merge_ranges([(5, 9), (0, 2), (2, 3), (8, 12)]) == [(0, 3), (5, 12)])
`), 'True\nTrue\nTrue');
});

// make_pack.py without the converter (it needs the Blender add-on): what a run says when Pokémon couldn't be made.
const PACK = `
import types
for name in ('convert', 'cries', 'usumdata'):
    sys.modules.setdefault(name, types.ModuleType(name))
import make_pack
class Rom:
    def __init__(self, damaged): self.damaged_by = damaged
    def variations(self, n): return [(1, False, 9)]
    def pokemon_damaged(self, n, form=0, female=False): return self.damaged_by.get((n, form), [])
`;

test('3DS models: a Pokémon whose ROM data is damaged says so, and the run tells the player to decrypt the ROM again', { skip: !python }, () => {
  const out = run(`${PACK}
make_pack.make_one = lambda n: rom3ds.merge_ranges([(1,)]) if n == 600 else [][0]
import rom3ds
make_pack.here['rom'] = Rom({(558, 0): [(0x68069000, 0x68093000)], (558, 1): [(0x68092000, 0x680ef000)]})
n, made, lines, damaged = make_pack.make_or_say(558)
print(made, lines[0])
n, made, lines, damaged = make_pack.make_or_say(600)
print(made, lines[0], damaged)
print(make_pack.failure_summary([558], {558: [(0x68069000, 0x680ef000)]}))
print(make_pack.failure_summary([558, 600], {558: [(0x68069000, 0x680ef000)], 600: []}))
print(make_pack.failure_summary([600], {}))
make_pack.make_one = lambda n: ['#557 Dwebble: base Wurmple']
make_pack.here['rom'] = Rom({(557, 0): [(0x68000000, 0x6806a000)]})
print(make_pack.make_or_say(557)[2][-1])
`).split('\n');
  assert.equal(out[0], "False #558: couldn't be made: your 3DS ROM file is damaged where it's kept (bytes 0x68069000 to 0x680ef000)");
  // a converter error that isn't the ROM's names where in these scripts it came from
  assert.match(out[1], /^False #600: couldn't be made: ValueError: not enough values to unpack \(expected 2, got 1\) \(rom3ds\.py line \d+\) \[\]$/);
  assert.equal(out[2], "1 Pokémon couldn't be made (#558): your 3DS ROM file is damaged where their models are, from 1.75 GB to 1.75 GB into " +
    "the file. Decrypt your cartridge's ROM again, choose the new file under Settings → Later generations, and make them again. " +
    "Its data there doesn't match the checksums the ROM itself holds, as when a ROM wasn't decrypted or copied completely.");
  assert.equal(out[3], "2 Pokémon couldn't be made (#558, #600): your 3DS ROM file is damaged where 1 of their models are, from 1.75 GB to " +
    "1.75 GB into the file. Decrypt your cartridge's ROM again, choose the new file under Settings → Later generations, and make them " +
    "again. The rest failed for another reason: please report it. Its data there doesn't match the checksums the ROM itself holds, as " +
    'when a ROM wasn\'t decrypted or copied completely.');
  assert.equal(out[4], "1 Pokémon couldn't be made (#600); the others were. Please report it.");
  assert.match(out[5], /^ {2}but your 3DS ROM file is damaged where some of it is kept \(bytes 0x68000000 to 0x6806a000\), so it may look wrong/);
});

// Player report a7ca1a3c: 98 Pokémon from a damaged part of the file. Their numbers listed one by one filled the
// launcher's message, so the player never read "decrypt your ROM again".
test('3DS models: a run of many damaged Pokémon lists them as runs, and the launcher shows why and what to do', { skip: !python }, () => {
  const { failureReason } = require('../src/progress');
  const out = run(`${PACK}
numbers = list(range(558, 656))
print(make_pack.failure_summary(numbers, {n: [(0x68069000 + (n - 558) * 0x100000, 0x68169000 + (n - 558) * 0x100000)] for n in numbers}))
print(make_pack.numbers_listed([600, 558, 559, 560, 602, 610, 611]))
print(make_pack.numbers_listed([1, 3, 5, 7, 8, 9, 20]))
print(make_pack.numbers_listed([700]))
`).split('\n');
  assert.equal(out[0], "98 Pokémon couldn't be made (#558 to #655): your 3DS ROM file is damaged where their models are, from 1.75 GB to " +
    "1.85 GB into the file. Decrypt your cartridge's ROM again, choose the new file under Settings → Later generations, and make them " +
    "again. Its data there doesn't match the checksums the ROM itself holds, as when a ROM wasn't decrypted or copied completely.");
  assert.deepEqual(out.slice(1), ['#558 to #560, #600, #602, #610 to #611', '#1, #3, #5, and 4 more', '#700']);
  // what the launcher says, from the run's last line: the whole of it, as it's short enough
  assert.equal(failureReason([out[0]]), out[0].replace(/\.$/, ''));
});

// A real spawned child exits without returning a Python exception, as on Windows
// at 467/468. Use a script so the worker can import the same stub modules.
test('3DS models: a worker crash retries separately and a second crash still names the Pokémon', { skip: !python }, () => {
  const out = run(`
import subprocess, tempfile
from pathlib import Path
with tempfile.TemporaryDirectory() as temp:
    script = Path(temp, 'worker.py')
    script.write_text("""
import multiprocessing, os, sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
${PACK}
class Source:
    def __init__(self, path): pass
    def __enter__(self): return self
    def __exit__(self, *args): pass
    def model_index(self): return [range(807)]
    def variations(self, n): return []
    def read_pokemon_slot(self, n, form): return n
    def pokemon_damaged(self, *args): return []
class Game:
    def __init__(self, rom): pass
    def species(self, n): return {'name': str(n)}
    def icon_pngs(self, n): return [b'body', b'rare', b'face', b'other']
def pair(n, *args, **kwargs):
    if n in (708, 709): os._exit(17)
    return b'pair', b'pair'
def single(n, name, shiny, **kwargs):
    if n == 709: os._exit(18)
    return b'shiny' if shiny else b'normal'
make_pack.rom3ds.Rom3DS = Source
make_pack.usumdata.USUMData = Game
make_pack.pokemon_json = lambda game, n, folders: {'name': str(n), 'base': 'Test'}
make_pack.cries.build_cry_map = lambda rom: {}
make_pack.cries.cry_entry_for_species = lambda *args: None
make_pack.convert.convert_pair = pair
make_pack.convert.convert = single
if __name__ == '__main__':
    multiprocessing.set_start_method('spawn')
    root = Path(sys.argv[2])
    os.environ['USUM2PKX_JOBS'] = '2'
    sys.argv[1:] = ['--by-number', 'rom', str(root), 'test', '708', '709', '710']
    try:
        make_pack.main()
    except SystemExit as error:
        print(error)
    assert (root/'708/model.pkx').read_bytes() == b'normal'
    assert (root/'708/model-shiny.pkx').read_bytes() == b'shiny'
    assert (root/'708/face-shiny.png').read_bytes() == b'other'
    assert (root/'708'/make_pack.STAMP).exists()
    assert not (root/'709'/make_pack.STAMP).exists()
    assert (root/'710/model.pkx').read_bytes() == b'pair'
""", encoding='utf8')
    subprocess.run([sys.executable, '-I', '-X', 'utf8', str(script), sys.argv[1], temp], check=True, timeout=40)
`);
  assert.match(out, /#708: the model worker stopped/);
  assert.match(out, /#709: the model worker stopped again/);
  assert.match(out, /Made 2 of 3 Pokémon/);
  assert.match(out, /1 Pokémon couldn't be made \(#709\)/);
});
