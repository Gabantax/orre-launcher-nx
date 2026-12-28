'use strict';
// The Story editor's files for the Switch (sd-extras.js makeStory; launcher/src/host/storyedit.c reads them), from the
// launcher's own code at the game's pin: story/data.txt (storyDataText) and versions (versionsText).
const fs = require('node:fs');
const path = require('node:path');
const { launcherSrc, clean, row } = require('./lib/data-common.js');
const SRC = launcherSrc();
const generations = require(path.join(SRC, 'generations.js'));
const pokemonPacks = require(path.join(SRC, 'pokemon-packs.js'));
// The Story editor's own file comes from the newest launcher source that has the quotes, shiny, chests, TMs and Poké Spots
// (the fork's src/: past LAUNCHER_COMMIT's pin, which the game's pin doesn't take yet: SE_GAME_EXTRAS in storyedit.h); the
// rest stays at the pin.
const EXTRAS_SRC = path.join(__dirname, '..', 'src');
const storyEdits = (() => {
  const own = path.join(EXTRAS_SRC, 'story-edits.js');
  try { const newer = require(own); if (typeof newer.cornerItems === 'function') return newer; } catch (_) { /* the pin's */ }
  return require(path.join(SRC, 'story-edits.js'));
})();
const tradeConvert = require(path.join(SRC, 'trade-convert.js'));
const pokedex = require(path.join(SRC, 'pokedex.js'));
const MEMBER_NONE = '-';
// a member as storyedit.c reads it: species level item 4 moves ability nature gender, 6 IVs or -, 6 EVs, shadow row shared,
// 4 Shadow moves or -, addShadow, shiny when it is (null ability/nature/gender: -1)
function memberText(m) {
  if (!m || !m.species) return MEMBER_NONE;
  const n = v => v === null || v === undefined ? -1 : v;
  return [m.species, m.level, m.item || 0, ...m.moves, n(m.ability), n(m.nature), n(m.gender), ...(m.ivs ? m.ivs : ['-']), ...m.evs,
    m.shadow || 0, m.row || 0, m.shared ? 1 : 0, ...(m.shadowMoves ? m.shadowMoves : ['-']), m.addShadow ? 1 : 0, ...(m.shiny ? [1] : [])].join(' ');
}
function storyLaterLists(discData, tables) {
  const game = discData.game, own = new Set(discData.species.map(each => each.id));
  // (not XD's own Bonsly and Munchlax rows, 413 and 414: the game won't put them in a team, main.js storyLaterLists)
  const speciesId = id => game !== 'xd' ? id : id >= 413 ? id + 2 : id;
  const moveId = id => tradeConvert.moveFromColosseum(game, id);
  const name = text => pokedex.displayName(String(text || '').trim());
  const all = generations.build(tables, { battleRules: 7, generationPokemon: [4, 6, 7] });
  const allPokemon = pokemonPacks.generationPokemon(tables, all).pokemon;
  const abilityNames = new Map((all.abilities || []).map(([abilityName, id]) => [id, abilityName]));
  const species = [];
  for (const each of allPokemon) {
    const id = speciesId(each.id);
    if (own.has(id) || species.some(entry => entry.id === id)) continue;
    const abilities = [each.row[0x32], each.row[0x33]].map(ability => ability ? discData.abilityNames?.[ability] || abilityNames.get(ability) || `Ability #${ability}` : '');
    species.push({ id, colosseumId: each.id, name: `${name(each.name)}${each.form ? ` (${each.form})` : ''}`, national: each.national || each.base?.national || 0,
      setKey: (each.generation && storyEdits.setKey?.(each.id, each.national || each.base?.national)) || 0,
      generation: each.generation || 0, abilities, learnset: storyEdits.learnset(each.row, 0xba).map(([level, move]) => [level, moveId(move)]) });
  }
  const ownMoves = new Set(discData.moves.map(move => move.id));
  const moves = (all.moves || []).filter(move => !ownMoves.has(moveId(move.id))).map(move => ({ id: moveId(move.id), colosseumId: move.id, name: name(move.name) }));
  const ownItems = new Set(discData.items.map(item => item.id)), items = [], prices = require(path.join(SRC, 'generations', 'item-prices.json')).prices;
  for (const generation of [4, 6, 7]) {
    for (const item of require(path.join(SRC, 'generations', `gen${generation}-items.json`)).items) {
      const id = tradeConvert.itemFromColosseum(game, item.id);
      if (ownItems.has(id) || items.some(each => each.id === id) || item.id < 0x224) continue;
      const group = item.id >= 0x2a5 && item.id <= 0x2d5 ? 'mega' : item.id >= 0x2d6 && item.id <= 0x2f7 ? 'z'
        : item.id >= 0x2ec ? 'gen7' : item.id >= 0x28a ? 'gen6' : 'gen4';
      items.push({ id, colosseumId: item.id, name: item.name, price: prices[item.id] ?? 0, coupons: 0, group });
    }
  }
  // the nature mints: bag items, of use with the Mints switch under any battle rules (storyedit.c se_avail)
  for (const { id, name: mint, price } of require(path.join(SRC, 'generations', 'mints.json')).items)
    items.push({ id: tradeConvert.itemFromColosseum(game, id), colosseumId: 0, name: mint, price, coupons: 0, group: 'mints' });
  // which of them each choice gives the game (main.js storyLaterLists's `available`, its tradeReceiver and readPokemonPacks)
  const choices = [];
  for (const battleRules of [generations.COLOSSEUM_RULES, ...generations.available().filter(each => each.generation > generations.COLOSSEUM_RULES).map(each => each.generation)])
    for (let mask = 0; mask < 8; mask++) {
      const gens = [4, 6, 7].filter((_, i) => mask & (1 << i));
      const chosen = generations.normalize({ battleRules, generationPokemon: gens });
      if (chosen.battleRules !== battleRules) continue;
      const built = generations.build(tables, chosen), now = new Set(pokemonPacks.generationPokemon(tables, built).pokemon.map(each => each.id));
      const nowMoves = new Set((built.moves || []).map(move => move.id)), mech = chosen.mechanics || [];
      const r = { laterItems: battleRules >= 4, gen6Items: battleRules >= 6, gen7Items: battleRules >= 7 };
      const holds = id => id >= 0x2a5 && id <= 0x2d5 ? r.gen6Items || mech.includes('megaEvolution')
        : id >= 0x2d6 && id <= 0x2f7 ? r.gen6Items || mech.includes('zMoves')
          : id >= 0x2ec ? r.gen7Items || mech.includes('gen7Items')
            : id >= 0x28a ? r.gen6Items || mech.includes('items') : r.laterItems;
      choices.push({ battleRules, gens, species: species.filter(each => now.has(each.colosseumId)).map(each => each.id),
        moves: moves.filter(each => nowMoves.has(each.colosseumId)).map(each => each.id), items: items.filter(each => each.group !== 'mints' && holds(each.colosseumId)).map(each => each.id),
        hidden: mech.includes('hiddenAbilities') });
    }
  return { species, moves, items, choices };
}
// The Game Corner's TMs and Poké Balls (story-edits.js cornerItems) as I lines. cornerItems finds a TM's move by id: asked
// once with every move named by its own number, the number is each TM's move (the C editor then needs no table of them).
function cornerLines(data, later) {
  if (typeof storyEdits.cornerItems !== 'function') return [];
  const named = storyEdits.cornerItems(data, later.moves, true);
  const ids = storyEdits.cornerItems({ game: data.game, items: data.items, moves: Array.from({ length: 2000 }, (_, id) => ({ id, name: String(id) })) }, [], true);
  return named.map((item, k) => ['I', item.id, item.price, item.coupons, item.group, item.name, item.group === 'machines' ? Number(ids[k].name.split(' · ')[1]) || 0 : 0, 0]);
}
// Competitive movesets (story-edits.js competitiveSets) for the C editor's "Use competitive moves": J rules era attack,...
// partner,... for each battle rules, K era species move:level,... for each era those rules use. Every later move is in
// J (the editor leaves out what a play's settings don't have); none from a launcher source without them.
function setLines(data, later) {
  if (typeof storyEdits.competitiveSets !== 'function' || !storyEdits.setKey) return [];
  const L = [], eras = new Set();
  for (const battleRules of new Set(later.choices.map(each => each.battleRules))) {
    const sets = storyEdits.competitiveSets(data, later, generations.normalize({ battleRules, generationPokemon: [4, 6, 7] }));
    L.push(row('J', battleRules, sets.era, sets.attack.join(','), sets.partner.join(',')));
    if (eras.has(sets.era)) continue;
    eras.add(sets.era);
    for (const [id, list] of Object.entries(sets.species))
      L.push(row('K', sets.era, id, Array.from({ length: list.length / 2 }, (_, i) => `${list[2 * i]}:${list[2 * i + 1]}`).join(',')));
  }
  return L;
}
function storyDataText(data, later) {
  const L = [`storydata\t1\t${data.game}`, `F\t${data.ivRandom ? 1 : 0}\t${data.abilityRandom ? 1 : 0}\t${data.evMax}`];
  const learn = list => list.map(([level, move]) => `${level}:${move}`).join(',');
  for (const s of data.species) L.push(row('S', s.id, s.national || 0, 0, s.nameId || 0, s.name, s.abilities[0] || '', s.abilities[1] || '', learn(s.learnset)));
  for (const s of later.species) L.push(row('S', s.id, s.national, s.generation, 0, s.name, s.abilities[0] || '', s.abilities[1] || '', learn(s.learnset)));
  for (const m of data.moves) L.push(row('M', m.id, m.shadow ? 1 : 0, 0, m.name));
  for (const m of later.moves) L.push(row('M', m.id, 0, 1, m.name));
  // I: id price coupons group name move kind (move: the Game Corner TM's; kind: the disc's item type, which says what a chest may hold)
  for (const i of data.items) L.push(row('I', i.id, i.price || 0, i.coupons || 0, '', i.name, 0, i.kind || 0));
  for (const i of later.items) L.push(row('I', i.id, i.price, i.coupons, i.group, i.name, 0, 0));
  for (const i of cornerLines(data, later)) L.push(row(...i));
  const sharedText = names => { const u = [...new Set(names || [])]; return !u.length ? '' : u.length <= 3 ? u.join(', ').replace(/, ([^,]*)$/, ' and $1') : `${u.slice(0, 3).join(', ')} and ${u.length - 3} more trainers`; };
  for (const t of data.trainers) {
    if (t.group === 'Unused') continue;   // (the editor never shows them: placeTrainers leaves them out)
    L.push(row('T', t.key, t.deck, t.index, t.first || 0, storyEdits.takesAddedShadow(t, data) ? 1 : 0, t.className, t.name, sharedText(t.sharedWith), t.model || 0));
    t.team.forEach((m, k) => L.push(`P\t${k}\t${memberText(m)}`));
  }
  for (const [id, s] of Object.entries(data.shadows)) L.push(row('H', id, s.fixed ? 1 : 0, s.rows.join(','), memberText(s.member), s.fixed || ''));
  for (const s of data.shops) L.push(row('SHOP', s.id, s.kind, s.locked ? 1 : 0, s.name, s.items.join(',')));
  for (const [kind, deck] of Object.entries(data.decks || {})) L.push(`D\t${kind}\t${deck.count}`);
  for (const [key, bytes] of data.raw) L.push(`W\t${key}\t${Buffer.from(bytes).toString('hex')}`);
  // the field: unopened item chests (id room item count), TM01-50 (id name move), XD's Poké Spots (id name species,...)
  for (const c of data.chests || []) L.push(row('CHEST', c.id, c.name, c.item, c.count));
  for (const m of data.tms || []) L.push(row('TMS', m.id, m.name, m.move));
  for (const s of data.spots || []) L.push(row('SPOT', s.id, s.name, s.species.join(',')));
  for (const area of data.places || []) {
    L.push(row('A', area.name, area.other ? 1 : 0));
    for (const room of area.rooms) {
      L.push(row('R', room.name));
      for (const card of room.cards) {
        L.push(row('C', card.name, card.className));
        for (const stage of card.stages) L.push(row('G', stage.keys[0], stage.keys[1] || '-', (stage.with || []).join(' and ')));
      }
    }
  }
  for (const c of later.choices)
    L.push(['V', c.battleRules, ...[4, 6, 7].map(g => c.gens.includes(g) ? 1 : 0), c.species.join(','), c.moves.join(','), c.items.join(','), c.hidden ? 1 : 0].join('\t'));
  L.push(...setLines(data, later));
  return L.join('\n') + '\n';
}
// A PC version for the Switch (sd-extras.js --story, into story/import.txt): normalizeVersion against the Switch's data,
// whose later lists have no packs. A member the PC keeps but this data can't (a pack's Pokémon, or one it doesn't know)
// battles on the PC as the disc's when its pack isn't there (compileEdits: playable gives null, "the disc's stays").
// normalizeVersion leaves that place empty instead, which the Switch's se_compile plays as a Pokémon taken out, so the
// trainer's own member goes there, as the disc has it (data.txt's P line: equal, so no row is written). A pack's member
// whose old number is a known Pokémon's is put back the same way (it would be that other Pokémon). A pack's Shadow
// Pokémon edit is left out (the disc's plays), and so are a Poké Spot's pack picks, as compileEdits leaves them out (no
// pick left: the spot keeps its usual visitors). A place the PC emptied (null) stays empty.
function importVersion(input, data) {
  const version = storyEdits.normalizeVersion(input, data);
  const packs = new Map((data.later?.species || []).filter(each => each.pack).map(each => [each.pack, each.id]));
  const isMember = m => Boolean(m) && typeof m === 'object';
  const foreign = m => isMember(m) && typeof m.pack === 'string' && !packs.has(m.pack);
  const refused = m => isMember(m) && (foreign(m) || !storyEdits.normalizeMember(m, data));
  const disc = m => m ? JSON.parse(JSON.stringify(m)) : null;
  const byKey = new Map(data.trainers.map(trainer => [trainer.key, trainer]));
  for (const [key, slots] of Object.entries(input?.trainers || {})) {
    const trainer = byKey.get(key);
    if (!trainer || !Array.isArray(slots) || slots.length !== storyEdits.TEAM) continue;
    const lost = trainer.team.map((original, k) => !original?.shadow && refused(slots[k]));
    if (!lost.some(Boolean)) continue;
    // (no team: every place it kept was refused or emptied; the emptied ones stay empty)
    const team = version.trainers[key] || trainer.team.map(original => original?.shadow ? { shadow: original.shadow } : null);
    lost.forEach((was, k) => { if (was) team[k] = disc(trainer.team[k]); });
    version.trainers[key] = team;
  }
  for (const [id, m] of Object.entries(input?.shadows || {})) if (foreign(m)) delete version.shadows[id];
  for (const [id, picks] of Object.entries(version.spots || {})) {
    const kept = picks.filter(pick => !pick.pack || packs.get(pick.pack) === pick.species);
    if (kept.length) version.spots[id] = kept; else delete version.spots[id];
  }
  return version;
}
// story/import.txt for the PC launcher's versions of a game (`entry`: normalizeStore's { active, versions }), checked
// against the disc and every later Pokémon, move and item, as all of them may be chosen on the Switch (sd-extras.js --story)
function importText(entry, disc, later) {
  const all = list => list.map(each => ({ ...each, available: true }));
  const data = { ...disc, later: { species: all(later.species), moves: all(later.moves), items: [...all(later.items), ...(storyEdits.cornerItems?.(disc, all(later.moves), true) || [])],
    extras: true, shadows: { ok: true, pool: storyEdits.ADDED_SHADOWS[disc.game] }, prices: { ok: true }, hidden: { ok: true, on: true }, partial: false } };
  return versionsText({ active: entry.active, versions: entry.versions.map(v => importVersion(v, data)) });
}
// versions as storyedit.c keeps them (story/versions.txt; the PC's go to import.txt in the same form)
function versionsText(entry) {
  const L = ['storyversions\t1', `active\t${entry.active || '-'}`];
  for (const v of entry.versions) {
    L.push(row('V', v.id, v.created, v.updated, v.name));
    for (const [key, team] of Object.entries(v.trainers)) team.forEach((m, k) => L.push(`t\t${key}\t${k}\t${m?.shadow && !m.species ? `shadow ${m.shadow}` : memberText(m)}`));
    for (const [id, m] of Object.entries(v.shadows)) L.push(`s\t${id}\t${memberText(m)}`);
    for (const [id, list] of Object.entries(v.shops)) L.push(`p\t${id}\t${list.join(',')}`);
    for (const [id, p] of Object.entries(v.prices || {})) L.push(`c\t${id}\t${p.price}\t${p.coupons}`);
    // the field edits: battle quotes (q key slot text), Poké Spot visitors (o id species,...), chests (h id item count), TMs (m id move)
    for (const [key, lines] of Object.entries(v.quotes || {})) lines.forEach((line, slot) => { if (line) L.push(`q\t${key}\t${slot}\t${clean(line)}`); });
    for (const [id, picks] of Object.entries(v.spots || {})) L.push(`o\t${id}\t${picks.map(pick => pick.species).join(',')}`);
    for (const [id, c] of Object.entries(v.chests || {})) L.push(`h\t${id}\t${c.item}\t${c.count}`);
    for (const [id, move] of Object.entries(v.tms || {})) L.push(`m\t${id}\t${move}`);
  }
  return L.join('\n') + '\n';
}
module.exports = { storyDataText, versionsText, importVersion, importText, storyLaterLists, memberText, storyEdits, cornerLines };
