'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const vm = require('node:vm');
const { createRequire } = require('node:module');
const { EventEmitter } = require('node:events');
const v8 = require('node:v8');
const lookup = require('../src/texture-pack-lookup');

// Run the launcher's IPC handlers without Electron, real saves or a game disc.
function launcher(t, overrides = {}) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'pokemon-previews-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const filename = path.resolve(__dirname, '../src/main.js'), local = createRequire(filename);
  const handlers = {}, worker = new EventEmitter();
  const modules = {
    electron: {
      ipcMain: { handle: (name, fn) => { handlers[name] = fn; } },
      protocol: { registerSchemesAsPrivileged() {} },
      app: { commandLine: { appendSwitch() {} }, requestSingleInstanceLock: () => true,
        getPath: () => root, on() {}, whenReady: () => ({ then() {} }) }
    },
    'node:worker_threads': { Worker: class { constructor() { return worker; } } },
    './port': { ...local('./port'), validateRom: rom => rom, pbrModelsScript: () => filename, usumModelsScript: () => filename },
    ...overrides
  };
  const context = vm.createContext({
    require: id => modules[id] || local(id), __dirname: path.dirname(filename), Buffer, setTimeout, setInterval,
    process: new Proxy(process, { get: (target, key) => key === 'on' ? () => {} : target[key] }),
    setImmediate() {}, // skip warming the player's memory cards
    configForTest: { game: 'colosseum', rom: filename, repo: root, pbrDisc: filename, usumRom: filename,
      settings: { generationPokemon: [4, 6], gen4Models: 'pbr', laterModels: '3ds' } }
  });
  vm.runInContext(fs.readFileSync(filename, 'utf8') + '\nconfig = configForTest; registerHandlers();', context, { filename });
  return { root, handlers, worker, context };
}

test('the trade and import species list keeps all six base stats for disc and pack Pokémon', t => {
  const { handlers, context } = launcher(t);
  const umbreon = [95, 65, 110, 60, 130, 65], custom = [55, 40, 34, 32, 30, 34];
  context.saveSpecies = () => ({
    species: [{ id: 197, name: 'Umbreon', stats: umbreon }],
    packs: [{ speciesId: 252, name: 'Moonfang', stats: custom }]
  });
  const list = handlers['pokemon-species']();
  assert.deepEqual(list.find(entry => entry.id === 197).stats, umbreon);
  assert.deepEqual(list.find(entry => entry.id === 252).stats, custom);
});

// Use the real generation and pack builders with just the disc species these examples need.
function editorLauncher(t) {
  const pokedex = require('../src/pokedex');
  const { speciesFromNational } = require('../src/save-import');
  const species = [['Aron', 304], ['Sudowoodo', 185], ['Ralts', 280], ['Glalie', 362]].map(([name, national]) => {
    const row = Buffer.alloc(0x11c);
    if (name === 'Ralts') { row[0x32] = 28; row[0x33] = 36; }
    return { id: speciesFromNational(national), name, national, row };
  });
  const moves = new Map(Array.from({ length: 354 }, (_, i) => [String(i + 1), i + 1]));
  moves.get = () => 33; // every new move can use Tackle's animation
  const tables = { species, moves, moveRows: Array.from({ length: 358 }, () => Buffer.alloc(0x38)), tmMoves: new Map(),
    types: pokedex.TYPES.map(s => s.toLowerCase()),
    abilities: new Map([['sturdy', 5], ['rock head', 69], ['synchronize', 28], ['trace', 36], ['thick fat', 47]]) };
  const victini = { abilities: [{ slot: 0, name: 'Victory Star' }] };
  const { context, root } = launcher(t, {
    './pokedex': { ...pokedex, create: () => ({ list: () => [] }) },
    './pokemon-packs': { ...require('../src/pokemon-packs'), readGameTables: () => tables },
    './battle-data': { ...require('../src/battle-data'), create: () => () => ({
      species: {}, saveItems: [], generations: { 6: { species: { 520: victini } } }
    }) }
  });
  context.currentSaveDirectory = () => root;
  context.fairyBattleData = () => null;
  context.configForTest.settings = { generationPokemon: [6], battleRules: 3 };
  return context;
}

test('the editor and save writer use the same custom Pokémon stats as the installed game', t => {
  const context = editorLauncher(t);
  const dir = path.join(context.pokemonPacksDirectory(), 'ice', 'polar');
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(path.join(dir, 'pokemon.json'), JSON.stringify({ base: 'Beartic', name: 'Polar' }));
  context.configForTest.settings.battleRules = 7;
  // Warm the party preview with the requested rules before editing on an older game.
  assert.equal(context.saveSpecies('colosseum').custom[0].row.readUInt16BE(0x86), 130);
  for (const supported of [false, true]) {
    context.mechanicsReady = context.fairyTypeReady = () => supported;
    const attack = supported ? 130 : 110;
    const catalog = context.saveEditCatalog('colosseum');
    assert.equal(catalog.dex.find(entry => entry.pack).stats[1], attack);
    const write = context.saveEditCatalog('colosseum', false);
    assert.equal(context.editOptionsFor(write).speciesInfo(252).stats[1], attack);
  }
});

test('only XD offers its native Bonsly with Generation 4 off and both discs available', t => {
  const context = editorLauncher(t);
  const config = context.configForTest;
  config.games = { colosseum: { rom: config.rom } };
  assert.ok(!context.saveEditCatalog('colosseum').dex.some(entry => entry.id === 464));
  config.game = 'xd';
  for (const generationPokemon of [[], [6], [4]]) {
    config.settings.generationPokemon = generationPokemon;
    const catalog = context.saveEditCatalog('xd');
    assert.ok(!catalog.battle.fallback);
    assert.deepEqual(Array.from(catalog.dex.filter(entry => entry.id === 464), entry => entry.name), ['Bonsly']);
    if (!generationPokemon.includes(4)) assert.ok(!catalog.dex.some(entry => entry.id === 472));
  }
});

test('editing a disabled Beartic uses the save writer’s stats without changing the cached Gen 7 row', t => {
  const { context, root } = launcher(t, {
    './save-pokemon': { ...require('../src/save-pokemon'), cardCopies: () => ({ copies: [{ ctx: {} }] }), model: () => ({}) },
    './save-pokemon-edit': { ...require('../src/save-pokemon-edit'), readSlot: () => ({ pokemon: { species: 640 } }) }
  });
  context.assertCanEditSave = () => {};
  context.saveDirectoryOf = () => root;
  const row = { id: 640, national: 614, name: 'Beartic', stats: [95, 130, 80, 70, 80, 50], sprite: 'bear' };
  context.generationDex = () => [row];
  for (const fallback of [false, true]) {
    context.saveEditCatalog = () => ({ dex: [], packSpecies: [], battleRules: 3, receiver: {},
      battle: { fallback, generations: { 7: { dex: [row] } } } });
    const { catalog } = context.pokemonEditOpen({ area: 'party', slot: 0 });
    assert.equal(catalog.dex[0].stats[1], 110);
    assert.deepEqual(catalog.dex[0].stats, context.editOptionsFor(catalog).speciesInfo(640).stats);
    assert.equal(catalog.dex[0].sprite, 'bear');
    assert.equal(row.stats[1], 130);
  }
});

test('explicit Pokédex Reload picks up added and removed models while ordinary reads reuse previews', t => {
  const { context, handlers, root } = launcher(t, {
    './generations': { ...require('../src/generations'), build: () => ({}) },
    './pokemon-packs': { ...require('../src/pokemon-packs'), readGameTables: () => ({}), packTables: () => ({}),
      generationPokemon: () => ({ pokemon: [{ doll: !fs.existsSync(model) }], problems: [] }) }
  });
  const model = path.join(root, 'model.pkx');
  context.pokedexList = rom => context.readPokemonPacks(rom, undefined, { preview: 'pokedex', respectBinary: false }).generationPokemon[0];
  assert.equal(handlers.pokedex().doll, true);
  fs.writeFileSync(model, Buffer.alloc(0x140));
  assert.equal(handlers.pokedex().doll, true);
  assert.equal(handlers.pokedex(null, true).doll, false);
  fs.unlinkSync(model);
  assert.equal(handlers.pokedex(null, true).doll, true);
});

test('the editor picker lists Victini’s own ability even under Colosseum rules', t => {
  const context = editorLauncher(t);
  const catalog = context.saveEditCatalog('colosseum');
  assert.ok(!catalog.battle.fallback);
  const victini = catalog.dex.find(entry => entry.id === 520);
  assert.deepEqual(Array.from(victini.abilities), ['Victory Star']);
});

for (const [source, convert] of [['3DS', 'makeUsumModels'], ['Battle Revolution', 'makePbrModels']]) {
  test(`a stopped ${source} conversion keeps completed models, even if the startup preview arrives late`, async t => {
    const preview = () => ({ built: {}, fromGenerations: { pokemon: [{ doll: !fs.existsSync(model) }], problems: [] } });
    const { context, root, worker } = launcher(t, {
      './generations': { ...require('../src/generations'), build: () => ({}) },
      './pokemon-packs': { ...require('../src/pokemon-packs'), readGameTables: () => ({}), packTables: () => ({}),
        generationPokemon: () => preview().fromGenerations }
    });
    const model = path.join(root, 'model.pkx');
    context.pbrDiscProblem = context.usumRomProblem = () => '';
    context.usumWanted = context.pbrWanted = () => [403, 404];
    context.requireRepo = () => root;
    context.ensureBuildTools = async () => {};
    context.runToolScript = async () => {
      fs.writeFileSync(model, Buffer.alloc(0x140));
      throw new Error('Conversion stopped');
    };
    const doll = () => context.readPokemonPacks(context.configForTest.rom, undefined, { preview: 'save', respectBinary: false }).generationPokemon[0].doll;
    context.preloadPokemon();
    const stale = v8.serialize(preview());
    assert.equal(doll(), true);
    await assert.rejects(context[convert](), /Conversion stopped/);
    worker.emit('message', { preview: stale });
    assert.equal(doll(), false);
  });
}

test('reopening Edit Pokémon finds added and removed HD sprites in an existing custom folder', t => {
  const texture = { data: Buffer.alloc(32), width: 8, height: 8, format: 14 };
  const pikachu = { id: 25, national: 25, name: 'Pikachu', sprite: 'disc' };
  const { context, root } = launcher(t, {
    './pokedex': { ...require('../src/pokedex'), create: () => ({ list: () => [pikachu], spriteTexture: () => texture }) }
  });
  context.teamDiscReady = () => false;
  context.configForTest.game = 'xd';
  context.cardDirectory = () => root;
  const folder = path.join(root, 'custom-textures', 'nested');
  fs.mkdirSync(folder, { recursive: true });
  fs.writeFileSync(path.join(folder, 'tex1_other.png'), '');
  const file = path.join(folder, lookup.textureNames(texture)[0] + '.png');
  const sprite = () => context.saveEditCatalog('xd').dex.find(entry => entry.id === 25).sprite;
  assert.equal(sprite(), 'disc');
  const stamp = context.pokemonPackStamp('xd', true);
  fs.writeFileSync(file, '');
  assert.equal(context.pokemonPackStamp('xd', false), stamp, 'live updates do not scan the folder');
  assert.equal(sprite(), 'colo-texture://sprite/25');
  const added = context.pokemonPackStamp('xd', false);
  assert.notEqual(added, stamp, 'the Pokémon page learns about changes found by the editor');
  fs.unlinkSync(file);
  assert.equal(sprite(), 'disc');
  const removed = context.pokemonPackStamp('xd', false);
  fs.writeFileSync(file, '');
  assert.notEqual(context.pokemonPackStamp('xd', true), removed, 'explicit refresh checks for new textures');
});

test('a custom texture takes priority until removed, without reindexing the downloaded pack', t => {
  let scans = 0;
  const { root, context } = launcher(t, {
    './texture-pack-lookup': { ...lookup, indexFolders(folders) {
      if (folders.includes(pack)) scans++;
      return lookup.indexFolders(folders);
    } }
  });
  const pack = path.join(root, 'downloaded'), custom = path.join(root, 'custom-textures');
  context.pbrTextureFolder = () => pack;
  for (const dir of [pack, custom]) fs.mkdirSync(dir);
  const file = dir => path.join(dir, 'tex1_sprite.png');
  const sprite = () => {
    context.withHdSprites('disc', [], false);
    return context.pokedexTextureIndex().get('tex1_sprite');
  };
  fs.writeFileSync(file(pack), '');
  assert.equal(sprite(), file(pack));
  fs.writeFileSync(file(custom), '');
  assert.equal(sprite(), file(custom));
  fs.unlinkSync(file(custom));
  assert.equal(sprite(), file(pack));
  assert.equal(scans, 1);
});
