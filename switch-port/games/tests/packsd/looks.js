// looks.sh: the files as the PC launcher would make them whole for a choice (main.js preparePokemonPacks: modelLooks,
// formModelsFor, ownModelLooks, readPokemonPacks), against what host/packsd.c puts together on the Switch from
// sd-extras.js's files. Entry by entry: the order of what the looks files add is no one's concern.
//   node looks.js <looks (built)> <disc> <generations folder> <3DS models> <Battle Revolution models> <packs> <folder for files>
'use strict';
const fs = require('node:fs'), path = require('node:path'), { spawnSync } = require('node:child_process');
const SRC = require('../../../lib/data-common.js').launcherSrc();
const generations = require(path.join(SRC, 'generations.js')), packs = require(path.join(SRC, 'pokemon-packs.js'));
const sourcesLib = require(path.join(SRC, 'model-sources.js'));
const [exe, disc, folder, usum, pbr, packsDir, tmp] = process.argv.slice(2);
const tables = packs.readGameTables(disc), BIG = 'rules7-pokemon4-pokemon6-pokemon7';

function pc({ battleRules, generationPokemon, own, gen4, withPacks, relearner, forms = true }) {
  const sources = sourcesLib.resolve({ ownModels: own, gen4Models: gen4 }, { pbr: true, usum: true }), dirOf = s => ({ pbr, '3ds': usum })[s] || null;
  const built = generations.build(tables, generations.normalize({ battleRules, generationPokemon }));
  // (ownSource: sd-extras.js's files are made before the row is chosen; it only counts for an Alola form without a model)
  const looks = { sources, modelsDirectories: { 4: dirOf(sources[4]), 5: usum, 6: usum, 7: usum }, formsDirectory: usum, ownSource: 'original' };
  const { pokemon } = packs.generationPokemon(tables, built, looks);
  const loaded = withPacks ? packs.loadPacks(packsDir, packs.packTables(tables, built, pokemon, looks), packs.readRegistry(folder)).pokemon : [];
  const ownRows = packs.ownRows(tables, built, pokemon, loaded).rows, all = [...loaded, ...pokemon];
  return packs.compile({ pokemon: all, moves: built.moves, rules: built.rules, ownRows, relearner, types: built.types, speciesChanges: built.speciesChanges,
    looks: dirOf(own) ? packs.ownModels(tables, dirOf(own)) : [], forms: !forms ? [] : packs.formModels(tables, usum, all, { female3ds: n => sourcesLib.sourceOf(sources, n) === '3ds' }) });
}
const al = v => (v + 3) & ~3;
function parse(d) {
  const out = new Map();
  let at = 16;
  for (let c = d.readUInt32BE(8); c > 0; c--) {
    const tag = d.toString('latin1', at, at + 4), size = d.readUInt32BE(at + 4), b = d.subarray(at + 8, at + 8 + size);
    at = al(at + 8 + size);
    if (out.has(tag)) throw new Error(`${tag} twice`);
    if (!['SPEC', 'LOOK', 'FORM', 'FFAC', 'FBOX', 'CRYS', 'ICON'].includes(tag)) { out.set(tag, b); continue; }
    const map = new Map();
    let p = 4;
    const blob = () => { p += 4 + al(b.readUInt32BE(p)); };
    const images = n => { for (let i = 0; i < 2; i++) { const k = b.readUInt16BE(p); p += al(4 + k * 2); if (k) p += al(n); } };
    for (let i = b.readUInt32BE(0); i > 0; i--) {
      const from = p, species = b.readUInt16BE(p), form = ['FORM', 'FFAC', 'FBOX', 'CRYS'].includes(tag) ? b.readUInt16BE(p + 2) : 0;
      if (tag === 'SPEC') { p = al(p + 8 + 0x11c + b.readUInt16BE(p + 4) * 2); for (let k = 0; k < 6; k++) blob(); }
      else if (tag === 'CRYS') p += 12 + al(b.readUInt32BE(p + 8) * 2);
      else if (tag === 'FFAC') { p += 8 + al(b.readUInt16BE(p + 4) * 2); blob(); }
      else if (tag === 'ICON') { const n = b[p + 2] * b[p + 3]; p += 4; images(n); }
      else { p += 4; blob(); blob(); if (tag === 'FBOX') { const n = b[p] * b[p + 1]; p += 4; if (n) images(n); } }
      const key = `${species}:${form.toString(16)}`;
      if (map.has(key)) throw new Error(`${tag} ${key} twice`);
      map.set(key, b.subarray(from, p));
    }
    if (p !== size) throw new Error(`${tag}: ${size - p} bytes over`);
    out.set(tag, map);
  }
  if (at !== d.length) throw new Error('bytes after the last chunk');
  return out;
}
function differences(want, got) {
  const list = [];
  for (const tag of new Set([...want.keys(), ...got.keys()])) {
    const a = want.get(tag), b = got.get(tag);
    if (!a || !b) { list.push(`${tag} only ${a ? 'on the PC' : 'on the Switch'}`); continue; }
    if (Buffer.isBuffer(a)) { if (!a.equals(b)) list.push(`${tag} differs`); continue; }
    for (const key of new Set([...a.keys(), ...b.keys()]))
      if (!a.has(key) || !b.has(key)) list.push(`${tag} ${key} only ${a.has(key) ? 'on the PC' : 'on the Switch'}`);
      else if (!a.get(key).equals(b.get(key))) list.push(`${tag} ${key} differs`);
  }
  return list;
}
// launcher.c looks_files' choices: the packs file and the looks files over it
const CASES = [
  { name: 'every generation, own 3DS, Gen 4 Battle Revolution, packs', battleRules: 7, generationPokemon: [4, 5, 6, 7], own: '3ds', gen4: 'pbr', withPacks: true, base: `${BIG}-packs`, over: ['own-3ds', 'gen4-pbr', 'packs-looks-pbr', BIG] },
  { name: 'the file with the 3DS models, Gen 4 Battle Revolution', battleRules: 7, generationPokemon: [4, 5, 6, 7], own: 'original', gen4: 'pbr', base: BIG, over: ['gen4-pbr'] },
  { name: 'the file with the 3DS models, own Battle Revolution, Gen 4 3DS', battleRules: 7, generationPokemon: [4, 5, 6, 7], own: 'pbr', gen4: '3ds', base: BIG, over: ['own-pbr'] },
  { name: 'Gen 4 alone, all 3DS, Move Relearner', battleRules: 4, generationPokemon: [4], own: '3ds', gen4: '3ds', relearner: true, base: 'rules4-pokemon4-relearner', over: ['own-3ds', BIG] },
  { name: 'Gen 4 alone, all Battle Revolution, packs', battleRules: 4, generationPokemon: [4], own: 'pbr', gen4: 'pbr', withPacks: true, base: 'rules4-pokemon4-packs', over: ['own-pbr', 'gen4-pbr', 'packs-looks-pbr', BIG] },
  { name: 'Gen 6 and 7, own 3DS, packs', battleRules: 7, generationPokemon: [6, 7], own: '3ds', gen4: '3ds', withPacks: true, relearner: true, base: 'rules7-pokemon6-pokemon7-packs-relearner', over: ['own-3ds', 'packs-looks', BIG] },
  { name: 'the game\'s own Pokémon, packs', battleRules: 3, generationPokemon: [], own: 'original', gen4: '3ds', withPacks: true, base: 'packs', over: ['packs-looks'], forms: false }
];
let failed = 0;
const run = (name, base, over, reference) => {
  const out = path.join(tmp, 'merged.bin'), at = n => path.join(folder, `${n}.bin`);
  const r = spawnSync(exe, [at(base), out], { env: { ...process.env, COLO_POKEMON_LOOKS: over.map(at).join(';') }, encoding: 'utf8' });
  if (r.status !== 0) { failed++; return console.log(`looks: FAIL (${name}): ${r.stderr}`); }
  const list = differences(parse(reference), parse(fs.readFileSync(out)));
  if (list.length) failed++;
  console.log(`looks: ${list.length ? 'FAIL' : 'same as the PC\'s'} (${name})${list.length ? `: ${list.length}: ${list.slice(0, 12).join('; ')}` : ''}; ${r.stderr.trim().split('\n').pop().replace('looks: ', '')}`);
};
for (const c of CASES) run(c.name, c.base, c.over, pc(c));
// no generation chosen: the own Pokemon's file is the packs file itself; a file that isn't there, or is broken, is left out
const plain = n => fs.readFileSync(path.join(folder, `${n}.bin`));
run('own Pokémon alone', 'own-3ds', [], plain('own-3ds'));
run('a looks file not there', BIG, ['not-there'], plain(BIG));
fs.writeFileSync(path.join(folder, 'cut-short.bin'), plain('own-3ds').subarray(0, 100000));
run('a looks file cut short', BIG, ['cut-short'], plain(BIG));
fs.rmSync(path.join(folder, 'cut-short.bin'));
if (failed) { console.log(`looks: ${failed} FAILED`); process.exit(1); }
console.log('looks: PASS');
