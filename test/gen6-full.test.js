'use strict';

// Generations 5 and 6 under X and Y's rules: their Pokémon, moves, abilities and held items, as the launcher offers and
// checks them (src/generations.js, src/formats.js, src/team-sets.js).
const test = require('node:test');
const assert = require('node:assert/strict');
const generations = require('../src/generations');
const formats = require('../src/formats');
const teamSets = require('../src/team-sets');
const gen6Learnsets = require('../src/gen6-learnsets');

const FIELDS = ['name', 'types', 'stats', 'abilities', 'gender', 'catchRate', 'baseExp', 'evYield', 'growthRate', 'baseFriendship',
  'height', 'weight', 'levelUp', 'tm', 'evolutions'];
// a wire member (src/story-party.js wireMember) with an item, an ability slot and moves
const wire = (species, { item = 0, ability = 0, moves = [] } = {}) => {
  const m = [0, 0, 0, 0];
  moves.forEach((move, i) => { m[i] = move; });
  return [species, 0, 0, 4, ability, item, 255, m[0], 3, m[1], 3, m[2], 3, m[3], 3, 31, 31, 31, 31, 31, 31, 0, 0, 0, 0, 0, 0, '-'];
};

test('generation 6\'s file has all 721 Pokémon, each with everything a species row needs', () => {
  const data = generations.load(6);
  assert.deepEqual([data.newSpecies, data.newMoves, data.newAbilities], [[494, 721], [355, 621], [77, 223]]);
  assert.equal(Object.keys(data.species).length, 765, 'and the 44 forms with stats of their own, 10748 on (their rows plus 10000)');
  assert.deepEqual(data.forms, [10748, 10791]);
  assert.equal(data.species[10763].name, 'Landorus-Therian');
  assert.equal(data.species[10763].formOf, 645);
  for (let n = 1; n <= 721; n++) {
    const entry = data.species[n];
    for (const field of FIELDS) assert.ok(entry?.[field] !== undefined, `#${n} has ${field}`);
    assert.equal(entry.name, entry.name.normalize('NFC'), `#${n}'s name is the game's letters`);
    assert.ok(entry.abilities.length >= 1 && entry.levelUp.length >= 1, `#${n}`);
  }
  assert.equal(data.species[494].name, 'Victini');
  assert.equal(data.species[721].name, 'Volcanion');
  assert.equal(data.species[669].name, 'Flabébé');
  assert.equal(data.species[530].hidden, 'Mold Breaker');
  assert.ok(generations.available().find(each => each.generation === 6).hasSpecies);
  assert.deepEqual(generations.pokemonGenerations(6), [4, 6]);
  assert.deepEqual(generations.pokemonGenerations(4), [4]);
});

test('every generation 5 and 6 move plays an old move\'s animation and the port\'s own effect', () => {
  const data = generations.load(6), gen4 = generations.load(4), fairy = generations.loadFairy();
  const key = text => String(text).toLowerCase().replace(/[^a-z]/g, '');
  // Colosseum's own moves, as generation 4's names have them (and Colosseum's own spellings)
  const own = new Set([...Array.from({ length: 354 }, (_, i) => key(gen4.moves[i + 1].name)), 'smellingsalt', 'faintattack']);
  const fairyNames = new Set(Object.values(fairy.newMoves).map(move => move.name));
  for (let n = 468; n <= 621; n++) {
    const move = data.moves[n], how = data.colosseum.moves[move.name];
    assert.ok(how, `${move.name} is in gen6-colosseum.json`);
    assert.ok(own.has(key(how.as)), `${move.name} plays as ${how.as}, one of Colosseum's moves`);
    // the Fairy type's moves play as fairy-colosseum.json has them
    if (fairyNames.has(move.name)) continue;
    assert.equal(move.effect, 'SHOWDOWN', move.name);
    assert.equal(how.effect, 300 + (n - 468), `${move.name}'s effect`);
  }
});

test('abilities of generations 5 and 6 are one past their own in the game, and back', () => {
  for (let n = 1; n <= 191; n++) assert.equal(generations.abilityNumber(generations.colosseumAbility(n)), n, `ability ${n}`);
  assert.equal(generations.colosseumAbility(77), 124, 'Tangled Feet');
  assert.equal(generations.colosseumAbility(124), 125, 'Pickpocket');
  assert.equal(generations.colosseumAbility(191), 192, 'Delta Stream');
  assert.equal(generations.abilityNumber(124), 77);
});

test('generations 5 and 6\'s held items are there, by the engine\'s numbers', () => {
  const { items } = require('../src/generations/gen6-items.json');
  const byId = new Map(items.map(item => [item.id, item]));
  const names = ['Assault Vest', 'Eviolite', 'Rocky Helmet', 'Weakness Policy', 'Air Balloon', 'Red Card', 'Ring Target', 'Binding Band',
    'Absorb Bulb', 'Cell Battery', 'Eject Button', 'Float Stone', 'Luminous Moss', 'Snowball', 'Safety Goggles', 'Normal Gem',
    'Pixie Plate', 'Roseli Berry', 'Kee Berry', 'Maranga Berry', 'Douse Drive', 'Shock Drive', 'Burn Drive', 'Chill Drive',
    'Prism Scale', 'Whipped Dream', 'Sachet'];
  names.forEach((name, i) => {
    const item = byId.get(650 + i);
    assert.equal(item?.name, name, `item ${650 + i}`);
    assert.ok(item.doc.length > 10, name);
    assert.equal(Boolean(item.berry), name.endsWith('Berry'), name);
  });
  assert.equal(formats.gen6Item(676), true);
  // then the Mega Stones and the Red and Blue Orbs (the game's host/gen6_megas.h: Venusaurite to Diancite)
  assert.equal(byId.get(677)?.name, 'Venusaurite');
  assert.equal(byId.get(725)?.name, 'Diancite');
  assert.equal(items.filter(item => item.megaStone).length, 49);
  assert.equal(formats.gen6Item(725), true);
  // then the Z-Crystals (host/gen6_zmoves.h: Normalium Z to Mewnium Z)
  assert.equal(byId.get(726)?.name, 'Normalium Z');
  assert.equal(byId.get(747)?.name, 'Mewnium Z');
  // (and generation 7's Pokémon's, Aloraichium Z to Ultranecrozium Z, 748 to 759)
  assert.equal(items.filter(item => item.zCrystal).length, 34);
  assert.equal(byId.get(759)?.name, 'Ultranecrozium Z');
  assert.equal(formats.gen6Item(747), true);
  assert.equal(formats.gen6Item(748), false);
  assert.equal(teamSets.itemGeneration(676), 6);
  assert.equal(teamSets.itemGeneration(725), 6);
  // Prism Scale, Whipped Dream and Sachet are real trade-holding-item evolutions (kind 6)
  const data = generations.load(6);
  assert.deepEqual(generations.evolutionOf(data, { into: 685, trade: 'Whipped Dream' }, n => n), { into: 'generation:685', trade: 'Whipped Dream' });
  assert.deepEqual(generations.evolutionOf(data, { into: 683, trade: 'Sachet' }, n => n), { into: 'generation:683', trade: 'Sachet' });
  assert.deepEqual(generations.evolutionOf(data, { into: 350, trade: 'Prism Scale' }, n => n), { into: 350, trade: 'Prism Scale' });
  assert.ok(data.species[349].evolutions.some(e => e.into === 350 && e.trade === 'Prism Scale'), 'Feebas evolves holding Prism Scale');
  assert.equal(data.colosseum.evolutionItems['Dusk Stone'], 35, 'generation 4\'s kept');
  const evolutionWays = require('../src/evolution-ways');
  assert.equal(evolutionWays.describe(6, 0x2a2).text, 'Trade holding Prism Scale');
  assert.equal(evolutionWays.describe(6, 0x2a3).text, 'Trade holding Whipped Dream');
  assert.equal(evolutionWays.describe(6, 0x2a4).text, 'Trade holding Sachet');
  const { TRADE_EVOLUTIONS } = require('../src/online-trades');
  assert.deepEqual(TRADE_EVOLUTIONS.get(328), [[0x2a2, 329]]);
  assert.deepEqual(TRADE_EVOLUTIONS.get(708), [[0x2a4, 709]]);
  assert.deepEqual(TRADE_EVOLUTIONS.get(710), [[0x2a3, 711]]);
});

test('a generation 5 Pokémon says so, and a sixth\'s its own', () => {
  const data = generations.load(6), game = { moves: new Map(), abilities: new Map(), types: [], species: [] };
  assert.equal(generations.speciesSpec(game, data, 530, []).description, 'Generation 5, National Pokédex #530.');
  assert.equal(generations.speciesSpec(game, data, 650, []).description, 'Generation 6, National Pokédex #650.');
  assert.equal(generations.speciesSpec(game, data, 669, []).name, 'FLABÉBÉ');
  // without Gen 6 types, a Fairy Pokémon is its other type, or Normal
  assert.deepEqual(generations.withoutFairy(['Grass', 'Fairy']), ['Grass']);
  assert.deepEqual(generations.withoutFairy(['Fairy']), ['Normal']);
  assert.deepEqual(generations.withoutFairy(['Fire', 'Flying']), ['Fire', 'Flying']);
});

test('a Generation 6 party has generations 5 and 6\'s Pokémon and moves; no other does', () => {
  const EXCADRILL = 556, DRILL_RUN = 532, HYPERSPACE_FURY = 624, MOONBLAST = 588;
  assert.equal(teamSets.validSpecies(EXCADRILL, 6), true);
  assert.equal(teamSets.validSpecies(EXCADRILL, 4), false);
  assert.equal(teamSets.validSpecies(791, 6), true, 'Alolan Marowak, the last form with stats of its own');
  assert.equal(teamSets.validSpecies(792, 6), false);
  assert.equal(teamSets.speciesGeneration(EXCADRILL), 6);
  assert.equal(teamSets.moveGeneration(DRILL_RUN), 6);
  assert.equal(teamSets.moveGeneration(MOONBLAST), 3, 'a Fairy move: any party in a room with the type');
  const set = teamSets.normalizeSet({ species: EXCADRILL, moves: [DRILL_RUN, HYPERSPACE_FURY, 625], ability: 2 }, EXCADRILL, 6);
  assert.deepEqual([set.moves, set.ability], [[DRILL_RUN, HYPERSPACE_FURY], 2]);
  assert.deepEqual(teamSets.normalizeSet({ species: EXCADRILL, moves: [DRILL_RUN] }, EXCADRILL, 4).moves, []);
});

test('a Generation 5 Pokémon with its move and hidden ability is legal under X and Y\'s rules, and only there', () => {
  const EXCADRILL = 556, DRILL_RUN = 532, EARTHQUAKE = 89;
  assert.ok(gen6Learnsets.learns(EXCADRILL, DRILL_RUN));
  assert.ok(gen6Learnsets.hasHidden(EXCADRILL), 'Mold Breaker');
  const names = { species: () => 'Excadrill', move: id => ({ [DRILL_RUN]: 'Drill Run', [EARTHQUAKE]: 'Earthquake' })[id] };
  const problems = (rules, member = wire(EXCADRILL, { ability: 2, moves: [DRILL_RUN, EARTHQUAKE] })) =>
    formats.problems({ format: 'hoenn', ...rules }, [EXCADRILL], [member], names).filter(each => !/your party has/.test(each));
  assert.deepEqual(problems({ battleRules: 6 }), []);
  const four = problems({ battleRules: 4 });
  assert.ok(four.includes('Excadrill is a Generation 5 Pokémon, which play only under X and Y battle rules.'), four.join('\n'));
  assert.ok(four.includes('Excadrill knows Drill Run, a Generation 5 or 6 move, which play only under X and Y battle rules.'), four.join('\n'));
  assert.ok(four.some(each => /hidden ability/.test(each)), four.join('\n'));
  // a move it couldn't learn, under X and Y's rules
  assert.deepEqual(problems({ battleRules: 6 }, wire(EXCADRILL, { moves: [57] })), ['Excadrill can\'t learn move #57 in the sixth generation.']);
  // the fifth and sixth's legendaries are restricted or mythical
  assert.ok(formats.RESTRICTED.includes(743), 'Yveltal');
  assert.ok(formats.MYTHICAL.includes(520), 'Victini');
});

test('3DS Pokémon assets command and per-generation model lookup work for Gen 5 and 6', () => {
  const fs = require('node:fs');
  const os = require('node:os');
  const path = require('node:path');
  const port = require('../src/port');
  const pokemonPacks = require('../src/pokemon-packs');
  const pokedex = require('../src/pokedex');

  assert.ok(fs.existsSync(port.usumModelsScript()), 'scripts/3ds2pkx/make_models.py is bundled');
  const cmd = port.usumModelsCommand('/roms/ultrasun.3ds', '/data/usum-models', [494, 658], 'linux', {});
  assert.equal(cmd.command, 'python3');
  assert.equal(path.basename(cmd.args[0]), 'make_models.py');
  assert.equal(path.basename(cmd.cwd), '3ds2pkx');
  assert.deepEqual(cmd.args.slice(1), ['/roms/ultrasun.3ds', '/data/usum-models', '494', '658']);

  // Verify generationPokemon reads Gen 5-6 models/icons from modelsDirectories[6] (3DS) without touching Gen 4's PBR dir
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'usum-gen6-'));
  try {
    const pbrDir = path.join(dir, 'pbr'), usumDir = path.join(dir, 'usum');
    const greninjaDir = path.join(usumDir, '658');
    fs.mkdirSync(pbrDir, { recursive: true });
    fs.mkdirSync(greninjaDir, { recursive: true });
    fs.writeFileSync(path.join(greninjaDir, pokemonPacks.FILES.model), Buffer.alloc(0x200, 0x11));
    fs.writeFileSync(path.join(greninjaDir, pokemonPacks.FILES.modelShiny), Buffer.alloc(0x200, 0x22));
    const png = pokedex.png(8, 8, Buffer.alloc(8 * 8 * 4, 255));
    fs.writeFileSync(path.join(greninjaDir, pokemonPacks.FILES.body), png);
    fs.writeFileSync(path.join(greninjaDir, pokemonPacks.FILES.face), png);

    const key = text => String(text).toLowerCase().replace(/[\s_]+/g, ' ').replace(/é/g, 'e').trim();
    const baseRow = Buffer.alloc(0x11c);
    baseRow.writeUInt16BE(1, 0x12);
    const tables = {
      species: ['Swampert', 'Blaziken', 'Gardevoir', 'Salamence', 'Metagross', 'Absol', 'Gengar', 'Alakazam', 'Ralts', 'Kirlia', 'Mudkip', 'Marshtomp', 'Torchic', 'Combusken', 'Treecko', 'Grovyle', 'Sceptile', 'Pikachu', 'Raichu', 'Taillow', 'Swellow', 'Aron', 'Lairon', 'Aggron', 'Trapinch', 'Vibrava', 'Flygon', 'Shuppet', 'Banette', 'Dusclops', 'Snorunt', 'Glalie', 'Bagon', 'Shelgon', 'Poochyena', 'Mightyena', 'Beldum', 'Metang', 'Gulpin', 'Swalot', 'Makuhita', 'Hariyama', 'Zigzagoon', 'Linoone', 'Wurmple', 'Silcoon', 'Beautifly', 'Lotad', 'Lombre', 'Ludicolo', 'Seedot', 'Nuzleaf', 'Shiftry', 'Wingull', 'Pelipper', 'Electrike', 'Manectric', 'Vulpix', 'Ninetales', 'Ponyta', 'Rapidash', 'Mewtwo', 'Deoxys']
        .map((name, i) => ({ id: i + 1, national: i + 1, name, row: Buffer.from(baseRow) })),
      moves: new Map(Array.from({ length: 354 }, (_, i) => [`move-${i + 1}`, i + 1])),
      tmMoves: new Map(),
      moveRows: Array.from({ length: 358 }, () => Buffer.alloc(0x38)),
      abilities: new Map([['torrent', 67], ['overgrow', 65], ['blaze', 66]]),
      types: [...pokedex.TYPES.map(key), 'fairy'],
      headers: { body: Buffer.alloc(0x80), face: Buffer.alloc(0x80) }
    };
    const data = generations.load(6);
    const spec = generations.speciesSpec(tables, data, 658, [], true);
    const built = { species: [{ id: generations.speciesId(658), number: 658, generation: 6, spec }], moves: [], abilities: [['Protean', 169]], typeNames: tables.types };
    const { pokemon, problems } = pokemonPacks.generationPokemon(tables, built, { modelsDirectory: pbrDir, modelsDirectories: { 4: pbrDir, 5: usumDir, 6: usumDir } });
    assert.deepEqual(problems, []);
    assert.equal(pokemon.length, 1);
    assert.equal(pokemon[0].converted, true);
    assert.equal(pokemon[0].assetSource, '3ds');
    assert.ok(pokemon[0].assets.model && pokemon[0].assets.modelShiny && pokemon[0].assets.body && pokemon[0].assets.face);
    const [dexEntry] = pokemonPacks.pokedexEntries(pokemon, tables);
    assert.match(dexEntry.status.note, /3DS Pokémon ROM/);
    assert.match(dexEntry.pack.credits, /SPICA/);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('the Alola forms are Pokémon of their own, with their own types, stats, abilities and moves', () => {
  const data = generations.load(6), byName = name => Object.entries(data.species).find(([, entry]) => entry.name === name);
  const [number, ninetales] = byName('Ninetales-Alola');
  assert.equal(Number(number), 10780);
  assert.deepEqual([ninetales.types, ninetales.abilities, ninetales.hidden, ninetales.formOf, ninetales.folder],
    [['Ice', 'Fairy'], ['Snow Cloak'], 'Snow Warning', 38, 'alola-form']);
  assert.equal(ninetales.stats.speed, 109);
  assert.ok(!ninetales.levelUp.some(([, move]) => move === 53), 'no Flamethrower');
  // they evolve into each other, the Ice Stone by a level (gen6-colosseum.json)
  const [vulpix, vulpixEntry] = byName('Vulpix-Alola');
  assert.deepEqual(vulpixEntry.evolutions, [{ into: 10780, item: 'Ice Stone' }]);
  assert.equal(data.colosseum.evolutionItems['Ice Stone'], 35);
  assert.deepEqual(byName('Graveler-Alola')[1].evolutions, [{ into: Number(byName('Golem-Alola')[0]), trade: true }]);
  assert.equal(Number(vulpix), 10779);
  // generation 7's abilities they have, by Showdown's numbers (the game's one past)
  assert.equal(data.abilities[207].name, 'Surge Surfer');
  assert.deepEqual(byName('Raichu-Alola')[1].abilities, ['Surge Surfer']);
  assert.equal(generations.colosseumAbility(207), 208);
  assert.equal(Number(byName('Marowak-Alola')[0]), 10791, 'the last');
});

test('an Alola form\'s row evolves into the next Alola form, and the Pokédex shows that family under its base\'s look', () => {
  const pokemonPacks = require('../src/pokemon-packs');
  const pokedex = require('../src/pokedex');
  const evolutionWays = require('../src/evolution-ways');
  const key = text => String(text).toLowerCase().replace(/[\s_]+/g, ' ').replace(/é/g, 'e').trim();
  const baseRow = Buffer.alloc(0x11c);
  const names = ['Rattata', 'Raticate', 'Vulpix', 'Ninetales', 'Pikachu', 'Raichu'], nationals = [19, 20, 37, 38, 25, 26];
  const tables = {
    species: names.map((name, i) => { const row = Buffer.from(baseRow); row.writeUInt16BE(nationals[i], 0x12); return { id: nationals[i], national: nationals[i], name, row }; }),
    moves: new Map(Array.from({ length: 354 }, (_, i) => [`move-${i + 1}`, i + 1])), tmMoves: new Map(),
    moveRows: Array.from({ length: 358 }, () => Buffer.alloc(0x38)),
    abilities: new Map([['run away', 50], ['guts', 62], ['flash fire', 18], ['static', 9], ['gluttony', 83], ['surge surfer', 84], ['snow cloak', 85], ['hustle', 55]]),
    types: [...pokedex.TYPES.map(key), 'fairy'], headers: { body: Buffer.alloc(0x80), face: Buffer.alloc(0x80) }
  };
  const data = generations.load(6);
  const numbers = [10774, 10775, 10776, 10779, 10780];
  const built = { species: numbers.map(number => ({ id: generations.speciesId(number), number, generation: 6, spec: generations.speciesSpec(tables, data, number, [], true) })),
    moves: [], abilities: [], typeNames: tables.types };
  const { pokemon, problems } = pokemonPacks.generationPokemon(tables, built);
  assert.deepEqual(problems, []);

  // the game's own data: Alolan Vulpix's row (the game's 779) evolves at level 35 (the Ice Stone, which the game hasn't)
  // into Alolan Ninetales' (780), not into Ninetales
  const vulpixRow = pokemon.find(each => each.national === 10779).row;
  assert.equal(generations.speciesId(10779), 779);
  assert.deepEqual([vulpixRow[0x9c], vulpixRow.readUInt16BE(0x9e), vulpixRow.readUInt16BE(0xa0)], [4, 35, generations.speciesId(10780)]);
  assert.equal(vulpixRow[0x9c + 6], 0, 'and nothing else');
  const rattataRow = pokemon.find(each => each.national === 10774).row;
  assert.deepEqual([rattataRow[0x9c], rattataRow.readUInt16BE(0x9e), rattataRow.readUInt16BE(0xa0)], [4, 20, generations.speciesId(10775)]);

  // and the Pokédex's entries for those rows: their family, how, and which look of their base they are
  const entries = pokemonPacks.pokedexEntries(pokemon, tables), byNational = n => entries.find(entry => entry.national === n);
  const vulpix = byNational(10779);
  assert.deepEqual(vulpix.evolutions, ['generation:10780']);
  assert.equal(vulpix.evolutionWays[0].text, 'Level 35');
  assert.match(vulpix.evolutionWays[0].note, /Ice Stone\. This game has none, so it evolves at level 35/);
  assert.deepEqual([vulpix.formOf, vulpix.formName, vulpix.formLook], [37, 'Vulpix (Alola)', 'form:alola-form']);
  assert.deepEqual([byNational(10780).formOf, byNational(10780).formName, byNational(10780).evolutions], [38, 'Ninetales (Alola)', []]);
  assert.deepEqual(byNational(10774).evolutions, ['generation:10775']);
  assert.match(byNational(10774).evolutionWays[0].note, /at night\. This game keeps no time of day, so level 20 alone does/);
  assert.equal(byNational(10776).evolutions.length, 0, 'Alolan Raichu evolves into nothing');
  // a Pokémon that isn't a form has none of it
  assert.equal(pokemonPacks.pokedexEntries([pokemon[0]].map(each => ({ ...each, national: 25 })), tables)[0].formOf, undefined);

  // the 3DS games' evolutions into an Alola form that this game makes into the usual form: shown as not here
  assert.deepEqual(evolutionWays.regionalOnly(10776).map(each => [each.from, each.text, each.blocked]), [[25, 'Can\'t evolve here', true]]);
  assert.deepEqual([10790, 10791].map(n => evolutionWays.regionalOnly(n)[0]?.from), [102, 104]);
  assert.deepEqual(evolutionWays.regionalOnly(10878), [], 'Midnight Lycanroc: Rockruff evolves into it here, holding a Moon Stone');
  assert.deepEqual(evolutionWays.regionalOnly(10780), [], 'Alolan Ninetales: Alolan Vulpix evolves into it here');
});

test('a form\'s row has its form\'s own box icon (XD\'s PC box), not its base\'s: Alolan Vulpix isn\'t orange', () => {
  const fs = require('node:fs');
  const os = require('node:os');
  const path = require('node:path');
  const pokemonPacks = require('../src/pokemon-packs');
  const pokedex = require('../src/pokedex');
  const key = text => String(text).toLowerCase().replace(/[\s_]+/g, ' ').replace(/é/g, 'e').trim();
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'form-icons-'));
  try {
    const colour = rgba => pokedex.png(4, 4, Buffer.concat(Array.from({ length: 16 }, () => Buffer.from(rgba))));
    const orange = colour([0xf0, 0x80, 0x20, 0xff]), white = colour([0xf0, 0xf8, 0xff, 0xff]), red = colour([0xf0, 0x20, 0x20, 0xff]);
    const put = (folder, body) => {
      fs.mkdirSync(folder, { recursive: true });
      fs.writeFileSync(path.join(folder, pokemonPacks.FILES.model), Buffer.alloc(0x200, 0x11));
      fs.writeFileSync(path.join(folder, pokemonPacks.FILES.body), body);
      fs.writeFileSync(path.join(folder, pokemonPacks.FILES.face), body);
    };
    const usum = path.join(dir, 'usum'), pbr = path.join(dir, 'pbr');
    put(path.join(usum, '37'), orange);                              // Vulpix's own 3DS model (Replace all models)
    put(path.join(usum, '37', 'forms', 'alola-form'), white);        // its Alola form's
    put(path.join(pbr, '479'), orange);                              // Rotom's (Battle Revolution's)
    put(path.join(usum, '479', 'forms', 'heat-rotom'), red);         // Heat Rotom's (the 3DS converter's forms)
    const baseRow = Buffer.alloc(0x11c);
    const tables = {
      species: [['Vulpix', 37], ['Ninetales', 38], ['Electrike', 309]].map(([name, national]) => { const row = Buffer.from(baseRow); row.writeUInt16BE(national, 0x12); return { id: national, national, name, row }; }),
      moves: new Map(Array.from({ length: 354 }, (_, i) => [`move-${i + 1}`, i + 1])), tmMoves: new Map(),
      moveRows: Array.from({ length: 358 }, () => Buffer.alloc(0x38)),
      abilities: new Map([['flash fire', 18], ['snow cloak', 85], ['levitate', 26]]),
      types: [...pokedex.TYPES.map(key), 'fairy'], headers: { body: Buffer.alloc(0x80), face: Buffer.alloc(0x80) }
    };
    const data = generations.load(6);
    const built = { species: [10779, 10753].map(number => ({ id: generations.speciesId(number), number, generation: 6, spec: generations.speciesSpec(tables, data, number, [], true) })),
      moves: [], abilities: [], typeNames: tables.types };
    const palette = icon => icon && [...icon.images[0].palette];
    for (const ownSource of ['original', '3ds']) {
      const { pokemon, problems } = pokemonPacks.generationPokemon(tables, built, { modelsDirectories: { 4: pbr, 5: usum, 6: usum }, sources: { 4: 'pbr' },
        formsDirectory: usum, ownDirectory: usum, ownSource });
      assert.deepEqual(problems, []);
      const vulpix = pokemon.find(each => each.national === 10779), rotom = pokemon.find(each => each.national === 10753);
      assert.deepEqual(palette(vulpix.icon), palette(pokemonPacks.boxIcon(white)), `Alolan Vulpix's icon is white (its base's looks: ${ownSource})`);
      assert.deepEqual(palette(rotom.icon), palette(pokemonPacks.boxIcon(red)), 'Heat Rotom\'s is red, not Rotom\'s');
      // and it goes to the game in ICON, under the form's row
      const bin = pokemonPacks.compile({ pokemon });
      const at = bin.indexOf('ICON');
      assert.ok(at > 0, 'an ICON chunk');
      assert.deepEqual([bin.readUInt32BE(at + 8), bin.readUInt16BE(at + 12)], [2, 779]);
    }
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('a form\'s row cries with its form\'s own cry where the 3DS games have one (Sky Forme Shaymin), else its base\'s', () => {
  const fs = require('node:fs');
  const os = require('node:os');
  const path = require('node:path');
  const pokemonPacks = require('../src/pokemon-packs');
  const pokedex = require('../src/pokedex');
  const key = text => String(text).toLowerCase().replace(/[\s_]+/g, ' ').replace(/é/g, 'e').trim();
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'form-cries-'));
  try {
    // a mono 16-bit cry of `frames` samples of `value`
    const wav = (frames, value) => {
      const data = Buffer.alloc(frames * 2);
      for (let i = 0; i < frames; i++) data.writeInt16LE(value, i * 2);
      const fmt = Buffer.alloc(16);
      fmt.writeUInt16LE(1, 0); fmt.writeUInt16LE(1, 2); fmt.writeUInt32LE(22050, 4); fmt.writeUInt32LE(44100, 8); fmt.writeUInt16LE(2, 12); fmt.writeUInt16LE(16, 14);
      const body = Buffer.concat([Buffer.from('WAVEfmt '), Buffer.from(Uint32Array.of(16).buffer), fmt, Buffer.from('data'), Buffer.from(Uint32Array.of(data.length).buffer), data]);
      return Buffer.concat([Buffer.from('RIFF'), Buffer.from(Uint32Array.of(body.length).buffer), body]);
    };
    const put = (folder, cry) => {
      fs.mkdirSync(folder, { recursive: true });
      fs.writeFileSync(path.join(folder, pokemonPacks.FILES.model), Buffer.alloc(0x200, 0x11));
      if (cry) fs.writeFileSync(path.join(folder, pokemonPacks.FILES.cry), cry);
    };
    const usum = path.join(dir, 'usum'), pbr = path.join(dir, 'pbr');
    put(path.join(pbr, '492'), wav(300, 1000));                       // Shaymin's (Battle Revolution's): Land Forme's cry
    put(path.join(usum, '492', 'forms', 'sky-forme'), wav(200, -2000)); // Sky Forme's, with its own cry (the 3DS converter's)
    put(path.join(pbr, '479'), wav(100, 500));                        // Rotom's
    put(path.join(usum, '479', 'forms', 'heat-rotom'));               // Heat Rotom's, which has no cry of its own
    const tables = {
      species: [['Treecko', 252], ['Electrike', 309]].map(([name, national]) => { const row = Buffer.alloc(0x11c); row.writeUInt16BE(national, 0x12); return { id: national, national, name, row }; }),
      moves: new Map(Array.from({ length: 354 }, (_, i) => [`move-${i + 1}`, i + 1])), tmMoves: new Map(),
      moveRows: Array.from({ length: 358 }, () => Buffer.alloc(0x38)),
      abilities: new Map([['natural cure', 30], ['serene grace', 32], ['levitate', 26]]),
      types: [...pokedex.TYPES.map(key), 'fairy'], headers: { body: Buffer.alloc(0x80), face: Buffer.alloc(0x80) }
    };
    const data = generations.load(6);
    const built = { species: [10759, 10753].map(number => ({ id: generations.speciesId(number), number, generation: 6, spec: generations.speciesSpec(tables, data, number, [], true) })),
      moves: [], abilities: [], typeNames: tables.types };
    const { pokemon, problems } = pokemonPacks.generationPokemon(tables, built, { modelsDirectories: { 4: pbr, 5: usum, 6: usum }, sources: { 4: 'pbr' },
      formsDirectory: usum, ownSource: 'original' });
    assert.deepEqual(problems, []);
    const sky = pokemon.find(each => each.national === 10759), heat = pokemon.find(each => each.national === 10753);
    assert.deepEqual([sky.cry.samples.length, sky.cry.samples[0]], [200, -2000], 'Sky Forme cries with its own cry, not Land Forme\'s');
    assert.deepEqual([heat.cry.samples.length, heat.cry.samples[0]], [100, 500], 'Heat Rotom keeps Rotom\'s');
    // and it goes to the game in CRYS, under the form's row
    const bin = pokemonPacks.compile({ pokemon }), at = bin.indexOf('CRYS');
    assert.ok(at > 0, 'a CRYS chunk');
    assert.equal(bin.readUInt32BE(at + 8), 2);
    assert.deepEqual([bin.readUInt16BE(at + 12), bin.readUInt32BE(at + 20)], [sky.id, 200]);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('form-changeable Pokémon (Deoxys, Shaymin, Hoopa) keep each form\'s own level-up moves in gen6 and gen7', () => {
  for (const gen of [6, 7]) {
    const data = generations.load(gen);
    const hasMove = (id, level, move) => data.species[id].levelUp.some(([lv, mv]) => lv === level && mv === move);
    const movesOf = id => new Set(data.species[id].levelUp.map(([, mv]) => mv));

    // Deoxys: Normal (386), Attack (10748), Defense (10749), Speed (10750)
    assert.equal(data.species[386].levelUp.length, 14, `gen${gen} Deoxys Normal`);
    assert.equal(data.species[10748].levelUp.length, 14, `gen${gen} Deoxys-Attack`);
    assert.equal(data.species[10749].levelUp.length, 16, `gen${gen} Deoxys-Defense`);
    assert.equal(data.species[10750].levelUp.length, 14, `gen${gen} Deoxys-Speed`);
    assert.ok(hasMove(386, 55, 322) && !movesOf(386).has(276) && !movesOf(386).has(334) && !movesOf(386).has(245), `gen${gen} Deoxys Normal only learns its own moves`);
    assert.ok(hasMove(10748, 37, 276) && hasMove(10748, 61, 192) && !movesOf(10748).has(105), `gen${gen} Deoxys-Attack learns Superpower & Zap Cannon, not Recover`);
    assert.ok(hasMove(10749, 25, 191) && hasMove(10749, 55, 334) && hasMove(10749, 73, 68) && hasMove(10749, 73, 243) && !movesOf(10749).has(63), `gen${gen} Deoxys-Defense learns Spikes/Iron Defense/Counter/Mirror Coat`);
    assert.ok(hasMove(10750, 13, 104) && hasMove(10750, 37, 129) && hasMove(10750, 55, 97) && hasMove(10750, 73, 245) && !movesOf(10750).has(100), `gen${gen} Deoxys-Speed learns Double Team/Swift/Agility/Extreme Speed`);

    // Shaymin: Land (492) vs Sky (10759)
    assert.equal(data.species[492].levelUp.length, 12, `gen${gen} Shaymin Land`);
    assert.equal(data.species[10759].levelUp.length, 12, `gen${gen} Shaymin-Sky`);
    assert.ok(hasMove(492, 28, 235) && hasMove(492, 64, 312) && hasMove(492, 91, 361) && !movesOf(492).has(403), `gen${gen} Shaymin Land`);
    assert.ok(hasMove(10759, 28, 98) && hasMove(10759, 64, 403) && hasMove(10759, 91, 437) && !movesOf(10759).has(235), `gen${gen} Shaymin-Sky`);

    // Hoopa: Confined (720) vs Unbound (10773)
    assert.equal(data.species[720].levelUp.length, 19, `gen${gen} Hoopa Confined`);
    assert.equal(data.species[10773].levelUp.length, 17, `gen${gen} Hoopa-Unbound`);
    assert.ok(hasMove(720, 1, 593) && hasMove(720, 55, 247) && !movesOf(720).has(621) && !movesOf(720).has(282), `gen${gen} Hoopa Confined`);
    assert.ok(hasMove(10773, 1, 621) && hasMove(10773, 46, 282) && hasMove(10773, 55, 399) && !movesOf(10773).has(593) && !movesOf(10773).has(247), `gen${gen} Hoopa-Unbound`);
  }
});
