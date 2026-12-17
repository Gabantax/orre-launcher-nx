// The PC launcher's team sets and room rules, for teambuild-test.sh: random parties and rooms, and what the launcher's own
// code makes of them (src/team-sets.js toWire, formatShowdown, parseShowdown; src/formats.js rulesLine, problems).
'use strict';
// (no arguments: a plain `node --test`, which picks this file up, skips it)
if (process.argv.length < 4) { console.log('skipped: needs <out dir> <Colosseum .iso> (teambuild-test.sh)'); process.exit(0); }
const fs = require('node:fs');
const path = require('node:path');
const [out, iso] = process.argv.slice(2);
// the lists teambuild.c takes from formats.js and crossplay.js (gen.js writes them at a build)
fs.mkdirSync(out, { recursive: true });
fs.writeFileSync(path.join(out, 'launcher_tables.h'), require('../tables.js')(fs.existsSync(path.join(__dirname, '..', '..', 'work', 'launcher-src', 'src')) ? path.join(__dirname, '..', '..', 'work', 'launcher-src', 'src') : path.join(__dirname, '..', '..', '..', 'src')));
const SP = path.join(__dirname, '..', '..');
const PINNED = path.join(SP, 'work', 'launcher-src', 'src');
const SRC = fs.existsSync(PINNED) ? PINNED : path.join(SP, '..', 'src');
const T = require(path.join(SRC, 'team-sets.js'));
const formats = require(path.join(SRC, 'formats.js'));
const { teamDataText } = require(path.join(SP, 'team-data.js'));
const battleData = require(path.join(SRC, 'battle-data.js')).readBattleData(iso);
const pokedex = require(path.join(SRC, 'pokedex.js')).readPokedex(iso);
fs.writeFileSync(path.join(out, 'data.txt'), teamDataText(iso));
const text = fs.readFileSync(path.join(out, 'data.txt'), 'utf8').split('\n');
// the data as the C reads it, by generation: species (name, gender, abilities), moves, items
const gens = {};
let g = null;
for (const line of text) {
  const w = line.split('\t');
  if (w[0] === 'G') { g = gens[w[1]] = { species: [], moves: [], items: [] }; continue; }
  if (!g) continue;
  if (w[0] === 'S') g.species.push({ id: +w[1], name: w[4], gender: +w[3], abilities: w[7] === '-' ? [] : w[7].split('|').map(a => { const [slot, id, name] = a.split(':'); return { slot: +slot, id: +id, name }; }),
    learnset: w[8] === '-' ? [] : w[8].split('|').map(e => +e.split(':')[0]) });
  if (w[0] === 'M') g.moves.push({ id: +w[1], name: w[7] });
  if (w[0] === 'I') g.items.push({ id: +w[1], name: w[4], generation: +w[3] });
}
let seed = 12345;
const rnd = n => { seed = (seed * 1103515245 + 12345) >>> 0; return (seed >>> 8) % n; };
const pick = list => list[rnd(list.length)];
const GENS = Object.keys(gens).filter(k => k !== 'fairy').map(Number);
const dexFor = gen => ({ species: gens[gen].species.filter(s => T.validSpecies(s.id, gen)), moves: [...gens[gen].moves, ...gens.fairy.moves],
  items: gens[gen].items, balls: battleData.balls, abilities: id => gens[gen].species.find(s => s.id === id)?.abilities || [],
  gender: id => gens[gen].species.find(s => s.id === id)?.gender ?? T.GENDER.none });
const names = gen => ({ species: id => (gens[gen].species.find(s => s.id === id) || Object.values(gens).flatMap(x => x.species).find(s => s.id === id && s.name))?.name,
  move: id => (gens[gen].moves.find(m => m.id === id) || gens.fairy.moves.find(m => m.id === id) || Object.values(gens).flatMap(x => x.moves).find(m => m.id === id))?.name,
  item: id => (gens[gen].items.find(i => i.id === id) || Object.values(gens).flatMap(x => x.items).find(i => i.id === id))?.name });
const NICKS = ['', '', 'Sparky', 'Ö Ä', 'Bob  Jr', 'x♂'];
const parties = [], lines = [];
for (let p = 0; p < 32; p++) {   // teambuild.h TB_MAX_PARTIES: the store keeps that many
  const gen = pick(GENS), dex = dexFor(gen), sets = [];
  for (let i = 0; i < 6; i++) {
    const sp = pick(dex.species);
    const learn = sp.learnset.length ? sp.learnset : [1];
    const moves = Array.from({ length: rnd(5) }, () => rnd(4) ? pick(learn) : pick(dex.moves).id);
    sets.push(T.normalizeSet({ species: sp.id, nickname: pick(NICKS), item: rnd(3) ? pick(dex.items).id : 0, ability: rnd(3), nature: rnd(25),
      gender: pick(['', 'M', 'F']), shiny: rnd(4) === 0, moves, evs: Array.from({ length: 6 }, () => rnd(4) ? 0 : rnd(260)),
      ivs: Array.from({ length: 6 }, () => rnd(3) ? 31 : rnd(32)), friendship: rnd(4) ? 255 : rnd(256), ball: 1 + rnd(12) }, sp.id, gen));
  }
  parties.push({ gen, sets, name: `Party ${p}` });
}
// the parties as teambuild.c's store reads them
const store = ['TO\t1'];
for (const [i, party] of parties.entries()) {
  store.push(['P', `p${i}`, party.gen, party.name].join('\t'));
  for (const s of party.sets) store.push(['T', s.species, s.item, s.ability, s.nature, s.gender || '-', s.shiny ? 1 : 0, s.friendship, s.ball,
    [0, 1, 2, 3].map(k => s.moves[k] || 0).join(','), s.evs.join(','), s.ivs.join(','),
    [...s.nickname].map(c => c.charCodeAt(0).toString(16).padStart(4, '0')).join('') || '-'].join('\t'));
}
fs.writeFileSync(path.join(out, 'parties.txt'), store.join('\n') + '\n');
const FORMATS = ['casual', 'orre', 'hoenn', 'gen3ou'];
const rooms = [];
for (const [i, party] of parties.entries()) {
  const dex = dexFor(party.gen);
  party.sets.forEach((s, slot) => lines.push(`W ${i} ${slot} ${JSON.stringify(T.toWire(s, dex.gender(s.species), slot))}`));
  const rules = formats.normalize({ format: pick(FORMATS), level: pick([50, 100]), size: pick([3, 4, 6]), battle: pick(['single', 'double']),
    preview: rnd(2) === 0, pool: pick(['any', 'restricted', 'legends', 'ou']), sleep: pick(['off', 'stadium', 'smogon']),
    speciesClause: rnd(2) === 0, itemClause: rnd(2) === 0, ohko: rnd(2) === 0, evasion: rnd(2) === 0, smogonBans: rnd(2) === 0, legal: rnd(2) === 0,
    soulDew: rnd(2) === 0, freeze: rnd(2) === 0, selfKO: rnd(2) === 0, lastMon: rnd(2) === 0, hideHp: rnd(2) === 0,
    turnTime: pick([0, 15, 60, 5]), battleTime: pick([0, 10, 30]), battleRules: pick([3, 4, 6, 7].filter(r => r === 3 || gens[r])), fairy: pick([true, false, undefined]) });
  lines.push(`L ${i} ${formats.rulesLine(rules) || '-'}`);
  lines.push(`D ${i} ${formats.describe(rules).summary}`);
  const wires = party.sets.map((s, slot) => T.toWire(s, dex.gender(s.species), slot));
  // parties.js rulesProblem first, as main.js partyFor
  const mismatch = (party.gen >= 6 && rules.battleRules < 6) ? `${party.name} is a Generation 6 party, which battles only under X and Y battle rules.`
    : (party.gen >= 4 && rules.battleRules < 4) ? `${party.name} is a Generation 4 party, which battles only under Diamond and Pearl or X and Y battle rules.` : null;
  const problems = [...(mismatch ? [mismatch] : []), ...formats.problems(rules, party.sets.map(s => s.species), wires, names(party.gen))];
  for (const p of problems) lines.push(`P ${i} ${p}`);
  const level = pick([0, 50, 100]);
  rooms.push(`${JSON.stringify(rules)}\t${level}`);
  const sd = T.formatShowdown(party.sets, dex, level);
  lines.push(`S ${i} ${JSON.stringify(sd)}`);
  const parsed = T.parseShowdown(sd, dex, party.gen);
  for (const s of parsed.sets) lines.push(`R ${i} ${JSON.stringify(T.toWire(s, dex.gender(s.species), 0))}`);
  for (const p of parsed.problems) lines.push(`Q ${i} ${p}`);
}
fs.writeFileSync(path.join(out, 'rooms.txt'), rooms.join('\n') + '\n');
fs.writeFileSync(path.join(out, 'js.txt'), lines.join('\n') + '\n');
