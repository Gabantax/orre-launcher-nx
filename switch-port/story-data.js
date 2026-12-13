'use strict';
// The Story editor's files for the Switch (sd-extras.js makeStory; launcher/src/host/storyedit.c reads them), from the
// launcher's own code at the game's pin: story/data.txt (storyDataText) and versions (versionsText).
const fs = require('node:fs');
const path = require('node:path');
const PINNED = path.join(__dirname, 'work', 'launcher-src', 'src');
const SRC = fs.existsSync(PINNED) ? PINNED : path.join(__dirname, '..', 'src');
const generations = require(path.join(SRC, 'generations.js'));
const pokemonPacks = require(path.join(SRC, 'pokemon-packs.js'));
const storyEdits = require(path.join(SRC, 'story-edits.js'));
const tradeConvert = require(path.join(SRC, 'trade-convert.js'));
const pokedex = require(path.join(SRC, 'pokedex.js'));
const MEMBER_NONE = '-';
// a member as storyedit.c reads it: species level item 4 moves ability nature gender, 6 IVs or -, 6 EVs, shadow row shared,
// 4 Shadow moves or -, addShadow (null ability/nature/gender: -1)
function memberText(m) {
  if (!m || !m.species) return MEMBER_NONE;
  const n = v => v === null || v === undefined ? -1 : v;
  return [m.species, m.level, m.item || 0, ...m.moves, n(m.ability), n(m.nature), n(m.gender), ...(m.ivs ? m.ivs : ['-']), ...m.evs,
    m.shadow || 0, m.row || 0, m.shared ? 1 : 0, ...(m.shadowMoves ? m.shadowMoves : ['-']), m.addShadow ? 1 : 0].join(' ');
}
const tabless = text => String(text ?? '').replace(/[\t\r\n]/g, ' ');
function storyLaterLists(discData, tables) {
  const game = discData.game, own = new Set(discData.species.map(each => each.id));
  const speciesId = id => game !== 'xd' ? id : id === 464 ? 413 : id === 472 ? 414 : id >= 413 ? id + 2 : id;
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
        moves: moves.filter(each => nowMoves.has(each.colosseumId)).map(each => each.id), items: items.filter(each => holds(each.colosseumId)).map(each => each.id),
        hidden: mech.includes('hiddenAbilities') });
    }
  return { species, moves, items, choices };
}
function storyDataText(data, later) {
  const L = [`storydata\t1\t${data.game}`, `F\t${data.ivRandom ? 1 : 0}\t${data.abilityRandom ? 1 : 0}\t${data.evMax}`];
  const learn = list => list.map(([level, move]) => `${level}:${move}`).join(',');
  for (const s of data.species) L.push(['S', s.id, s.national || 0, 0, s.nameId || 0, s.name, s.abilities[0] || '', s.abilities[1] || '', learn(s.learnset)].map(tabless).join('\t'));
  for (const s of later.species) L.push(['S', s.id, s.national, s.generation, 0, s.name, s.abilities[0] || '', s.abilities[1] || '', learn(s.learnset)].map(tabless).join('\t'));
  for (const m of data.moves) L.push(['M', m.id, m.shadow ? 1 : 0, 0, m.name].map(tabless).join('\t'));
  for (const m of later.moves) L.push(['M', m.id, 0, 1, m.name].map(tabless).join('\t'));
  for (const i of data.items) L.push(['I', i.id, i.price || 0, i.coupons || 0, '', i.name].map(tabless).join('\t'));
  for (const i of later.items) L.push(['I', i.id, i.price, i.coupons, i.group, i.name].map(tabless).join('\t'));
  const sharedText = names => { const u = [...new Set(names || [])]; return !u.length ? '' : u.length <= 3 ? u.join(', ').replace(/, ([^,]*)$/, ' and $1') : `${u.slice(0, 3).join(', ')} and ${u.length - 3} more trainers`; };
  for (const t of data.trainers) {
    if (t.group === 'Unused') continue;   // (the editor never shows them: placeTrainers leaves them out)
    L.push(['T', t.key, t.deck, t.index, t.first || 0, storyEdits.takesAddedShadow(t, data) ? 1 : 0, t.className, t.name, sharedText(t.sharedWith)].map(tabless).join('\t'));
    t.team.forEach((m, k) => L.push(`P\t${k}\t${memberText(m)}`));
  }
  for (const [id, s] of Object.entries(data.shadows)) L.push(['H', id, s.fixed ? 1 : 0, s.rows.join(','), memberText(s.member), s.fixed || ''].map(tabless).join('\t'));
  for (const s of data.shops) L.push(['SHOP', s.id, s.kind, s.locked ? 1 : 0, s.name, s.items.join(',')].map(tabless).join('\t'));
  for (const [kind, deck] of Object.entries(data.decks || {})) L.push(`D\t${kind}\t${deck.count}`);
  for (const [key, bytes] of data.raw) L.push(`W\t${key}\t${Buffer.from(bytes).toString('hex')}`);
  for (const area of data.places || []) {
    L.push(['A', area.name, area.other ? 1 : 0].map(tabless).join('\t'));
    for (const room of area.rooms) {
      L.push(['R', room.name].map(tabless).join('\t'));
      for (const card of room.cards) {
        L.push(['C', card.name, card.className].map(tabless).join('\t'));
        for (const stage of card.stages) L.push(['G', stage.keys[0], stage.keys[1] || '-', (stage.with || []).join(' and ')].map(tabless).join('\t'));
      }
    }
  }
  for (const c of later.choices)
    L.push(['V', c.battleRules, ...[4, 6, 7].map(g => c.gens.includes(g) ? 1 : 0), c.species.join(','), c.moves.join(','), c.items.join(','), c.hidden ? 1 : 0].join('\t'));
  return L.join('\n') + '\n';
}
// versions as storyedit.c keeps them (story/versions.txt; the PC's go to import.txt in the same form)
function versionsText(entry) {
  const L = ['storyversions\t1', `active\t${entry.active || '-'}`];
  for (const v of entry.versions) {
    L.push(['V', v.id, v.created, v.updated, v.name].map(tabless).join('\t'));
    for (const [key, team] of Object.entries(v.trainers)) team.forEach((m, k) => L.push(`t\t${key}\t${k}\t${m?.shadow && !m.species ? `shadow ${m.shadow}` : memberText(m)}`));
    for (const [id, m] of Object.entries(v.shadows)) L.push(`s\t${id}\t${memberText(m)}`);
    for (const [id, list] of Object.entries(v.shops)) L.push(`p\t${id}\t${list.join(',')}`);
    for (const [id, p] of Object.entries(v.prices || {})) L.push(`c\t${id}\t${p.price}\t${p.coupons}`);
  }
  return L.join('\n') + '\n';
}
module.exports = { storyDataText, versionsText, storyLaterLists, memberText };
