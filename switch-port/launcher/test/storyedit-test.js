// The Switch's Story editor (launcher/src/host/storyedit.c) against the launcher's own (src/story-edits.js): random
// versions of each game's edits, compiled by both for every choice of later generations, must give the same file.
//   node storyedit-test.js <out dir> <Colosseum .iso> <XD .iso>   (storyedit-test.sh runs it, then the C side, then diff)
'use strict';
// (no arguments: a plain `node --test`, which picks this file up, skips it)
if (process.argv.length < 5) { console.log('skipped: needs <out dir> <Colosseum .iso> <XD .iso> (storyedit-test.sh)'); process.exit(0); }
const fs = require('node:fs');
const path = require('node:path');
const SP = path.join(__dirname, '..', '..');
const sd = require(path.join(SP, 'story-data.js'));
const SRC = fs.existsSync(path.join(SP, 'work', 'launcher-src', 'src')) ? path.join(SP, 'work', 'launcher-src', 'src') : path.join(SP, '..', 'src');
const storyEdits = require(path.join(SRC, 'story-edits.js'));
const pokemonPacks = require(path.join(SRC, 'pokemon-packs.js'));
const [out, coloIso, xdIso] = process.argv.slice(2);
let seed = 12345;
const rnd = n => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed % n; };
const pick = list => list[rnd(list.length)];
const tables = pokemonPacks.readGameTables(coloIso);
let problems = 0;
for (const [game, iso] of [['colosseum', coloIso], ['xd', xdIso]]) {
  const dir = path.join(out, game);
  fs.mkdirSync(path.join(dir, 'js'), { recursive: true });
  const disc = storyEdits.readStoryData(iso), later = sd.storyLaterLists(disc, tables);
  fs.writeFileSync(path.join(dir, 'data.txt'), sd.storyDataText(disc, later));
  const all = list => list.map(each => ({ ...each, available: true }));
  const base = { shadows: { ok: true, pool: storyEdits.ADDED_SHADOWS[game] }, prices: { ok: true }, partial: false };
  const known = { ...disc, later: { species: all(later.species), moves: all(later.moves), items: all(later.items), ...base, hidden: { ok: true, on: true } } };
  // the disc's members as an edit keeps them: a difference would make an edited team write its untouched members
  for (const t of disc.trainers) for (const m of t.team) {
    if (!m || m.shadow) continue;
    const n = storyEdits.normalizeMember(m, known), f = x => JSON.stringify([x.species, x.level, x.item, x.moves, x.ability, x.nature, x.gender, x.ivs, x.evs]);
    if (f(n) !== f(m)) { problems++; if (problems < 5 || t.group !== "Unused") console.log(`  ${game} ${t.key} ${t.group}: the disc's ${f(m)} is kept as ${f(n)}`); }
  }
  const speciesIds = [...disc.species, ...later.species].map(s => s.id), moveIds = [...disc.moves.filter(m => !m.shadow), ...later.moves].map(m => m.id);
  const shadowMoves = disc.moves.filter(m => m.shadow).map(m => m.id), itemIds = [...disc.items, ...later.items].map(i => i.id);
  const member = old => ({ species: pick(speciesIds), level: 1 + rnd(100), item: rnd(3) ? 0 : pick(itemIds), moves: [0, 1, 2, 3].map(() => rnd(5) ? pick(moveIds) : 0),
    ability: rnd(4) === 0 && disc.abilityRandom ? null : rnd(3), nature: rnd(3) === 0 ? null : rnd(25), gender: rnd(3) === 0 ? null : rnd(3),
    ivs: rnd(3) === 0 ? null : [0, 1, 2, 3, 4, 5].map(() => rnd(32)), evs: [0, 1, 2, 3, 4, 5].map(() => rnd(256)), shadowMoves: [pick(shadowMoves), 0, rnd(2) ? pick(shadowMoves) : 0, 0],
    ...(old || {}) });
  const versions = [];
  for (let v = 0; v < 12; v++) {
    const version = { id: `v${game}${v}`, name: `Test ${v}`, created: 1000 + v, updated: 2000 + v, trainers: {}, shadows: {}, shops: {}, prices: {} };
    const placed = disc.trainers.filter(t => t.group !== 'Unused');
    for (let n = 0; n < 5 + rnd(60); n++) {
      const t = pick(placed);
      const team = version.trainers[t.key] || t.team.map(m => m?.shadow ? { shadow: m.shadow } : m && JSON.parse(JSON.stringify(m)));
      const k = rnd(6);
      if (team[k]?.shadow && !team[k].species) continue;
      const kind = rnd(6);
      if (kind === 0) team[k] = null;
      else if (kind === 1 && team[k]) team[k] = { ...team[k], level: 1 + rnd(100) };
      else if (kind === 2 && team[k]) team[k] = { ...team[k], moves: [pick(moveIds), 0, 0, rnd(2) ? pick(moveIds) : 0] };
      else team[k] = member();
      if (team[k] && rnd(6) === 0) team[k].addShadow = true;
      if (!team.some(m => m && !m.shadow) && !t.team.some(m => m?.shadow)) continue;
      version.trainers[t.key] = team;
    }
    for (const id of Object.keys(disc.shadows)) if (rnd(4) === 0) {
      const s = disc.shadows[id].member;
      version.shadows[id] = rnd(2) ? { ...JSON.parse(JSON.stringify(s)), level: 1 + rnd(100) } : member({ shadowMoves: s.shadowMoves || [pick(shadowMoves), 0, 0, 0] });
    }
    for (const shop of disc.shops) if (!shop.locked && rnd(3) === 0) {
      const items = [...shop.items];
      if (rnd(2)) items.push(pick(itemIds));
      if (rnd(2) && items.length > 1) items.splice(rnd(items.length), 1);
      if (rnd(2)) items.reverse();
      version.shops[shop.id] = items;
    }
    for (let n = 0; n < rnd(8); n++) version.prices[pick(itemIds)] = { price: rnd(5000), coupons: rnd(3) ? 0 : rnd(900) };
    versions.push(storyEdits.normalizeVersion(version, known));
  }
  fs.writeFileSync(path.join(dir, 'versions.txt'), sd.versionsText({ active: versions[0].id, versions }));
  // "odd": made by the editor on each side (storyedit_test.c does the same): in every placed team with a value the game's
  // lists haven't, its first other Pokémon one level up (the version keeps the odd one put right, as the PC does)
  const odd = { id: 'odd', name: 'Odd', created: 1, updated: 1, trainers: {}, shadows: {}, shops: {}, prices: {} };
  for (const t of disc.trainers.filter(t => t.group !== 'Unused')) {
    const isOdd = m => m && !m.shadow && JSON.stringify(storyEdits.normalizeMember(m, known)) !== JSON.stringify(storyEdits.normalizeMember(storyEdits.normalizeMember(m, known), known)) || (m && !m.shadow && (m.item === 65535 || m.moves.includes(65535)));
    if (!t.team.some(isOdd)) continue;
    const k = t.team.findIndex(m => m && !m.shadow && !isOdd(m));
    if (k < 0) continue;
    const team = t.team.map(m => m?.shadow ? { shadow: m.shadow } : m && JSON.parse(JSON.stringify(m)));
    team[k].level = team[k].level % 100 + 1;
    odd.trainers[t.key] = team;
  }
  const oddVersion = storyEdits.normalizeVersion(odd, known);
  console.log(`  ${game}: ${Object.keys(oddVersion.trainers).length} odd teams`);
  // the JS compile for every choice of later generations
  let files = 0;
  for (const c of later.choices) {
    const avail = (list, ids) => list.map(each => ({ ...each, available: ids.includes(each.id) }));
    const data = { ...disc, later: { species: avail(later.species, c.species), moves: avail(later.moves, c.moves), items: avail(later.items, c.items), ...base, hidden: { ok: true, on: c.hidden } } };
    fs.writeFileSync(path.join(dir, 'js', `odd-${c.battleRules}${[4, 6, 7].map(g => c.gens.includes(g) ? 1 : 0).join('')}.txt`), storyEdits.compileEdits(data, oddVersion).text);
    versions.forEach((version, i) => {
      const { text } = storyEdits.compileEdits(data, version);
      fs.writeFileSync(path.join(dir, 'js', `${i}-${c.battleRules}${[4, 6, 7].map(g => c.gens.includes(g) ? 1 : 0).join('')}.txt`), text);
      files++;
    });
  }
  const sum = versions.map(v => storyEdits.summarize(known, v)).map(s => `${s.trainers} ${s.shadows} ${s.shops} ${s.prices}`).join('\n') + '\n';
  fs.writeFileSync(path.join(dir, 'js', 'summary.txt'), sum);
  console.log(`${game}: ${versions.length} versions, ${files} files`);
}
if (problems) console.log(`${problems} disc members an edit would keep otherwise`);
