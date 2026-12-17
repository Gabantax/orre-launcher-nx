'use strict';
// The tables the DS and 3DS import needs on the Switch (launcher/src/host/importds.c reads them), made from the PC launcher's
// own files at the game's pin: the generation tables (src/generations/gen4.json, gen6.json, gen7.json, gen4-transfer.json), the
// hidden abilities' list (src/gen6-learnsets.js) and the item mapping of src/save-import.js. Nothing here comes from the player's
// disc, so it needs no ISO. sd-extras.js writes it as <orre-launcher>/battle/later-import.txt next to data.txt.
//
// Every table is keyed as save-import.js keys it (a National Pokédex number, a form's row + 10000, the games' own move numbers),
// so the C side asks the same questions the JS asks and the two cannot drift apart on a lookup; import-test.sh compares them.
//   S nat name growth stats(6, comma) gender abilities(|)   speciesData(): gen4.json first, then gen6.json, then gen7.json
//   Y nat abilities(|)                                      gen4.json's own abilities (a DS Pokémon's ability slot)
//   H nat name                                              the hidden ability (gen6.json's species, else gen7.json's)
//   P nat gba                                               a Hoenn Pokémon's number in the GBA games (gen4-transfer.json)
//   V move pp                                               moveData(): the PP of a move by its National move number
//   A4 id name / A6 id name                                 ability names (gen4.json / gen6.json then gen7.json)
//   T code char                                             the DS's character codes (gen4-transfer.json text), as code points in hex
//   D id game / L id game                                   held items: a DS save's (gen4-transfer.json), a later generation's (laterItem)
//   W species                                               a species the game gives a hidden ability (gen6-learnsets.js hasHidden)
//   K char                                                  every character the games' fonts have (gba-text.js KNOWN)
const fs = require('node:fs');
const path = require('node:path');
const { launcherSrc, row } = require('./lib/data-common.js');
const SRC = launcherSrc();
const gen4 = require(path.join(SRC, 'generations', 'gen4.json'));
const gen6 = require(path.join(SRC, 'generations', 'gen6.json'));
const gen7 = require(path.join(SRC, 'generations', 'gen7.json'));
const transfer = require(path.join(SRC, 'generations', 'gen4-transfer.json'));
const gen6Learnsets = require(path.join(SRC, 'gen6-learnsets.js'));
const gbaText = require(path.join(SRC, 'gba-text.js'));
const saveImport = require(path.join(SRC, 'save-import.js'));

const LAST_ITEM = 1023;   // (teambuild.h TB_IDS: every item id is below it)

function importDataText() {
  const out = ['LI\t1'];
  const nationals = [...new Set([...Object.keys(gen4.species), ...Object.keys(gen6.species), ...Object.keys(gen7.species)])].map(Number).sort((a, b) => a - b);
  for (const nat of nationals) {
    const s = gen4.species[nat] || gen6.species[nat] || gen7.species[nat];
    const st = s.stats || {};
    const stats = [st.hp, st.attack, st.defense, st.spAttack, st.spDefense, st.speed].map(n => n || 0).join(',');
    out.push(row('S', nat, s.name, s.growthRate || '-', stats, s.gender === undefined ? '-' : s.gender, (s.abilities || []).join('|') || '-'));
    if (gen4.species[nat]) out.push(row('Y', nat, (gen4.species[nat].abilities || []).join('|') || '-'));
    const h = gen6.species[nat] || gen7.species[nat];
    if (h?.hidden) out.push(row('H', nat, h.hidden));
  }
  for (const [nat, gba] of Object.entries(transfer.species)) out.push(row('P', nat, gba));
  const moves = new Set([...Object.keys(gen4.moves), ...Object.keys(gen6.moves), ...Object.keys(gen7.moves)].map(Number));
  for (const id of [...moves].sort((a, b) => a - b)) out.push(row('V', id, (gen4.moves[id] || gen6.moves[id] || gen7.moves[id]).pp || 0));
  for (const id of Object.keys(gen4.abilities).map(Number).sort((a, b) => a - b)) out.push(row('A4', id, gen4.abilities[id].name));
  const ids6 = new Set([...Object.keys(gen6.abilities), ...Object.keys(gen7.abilities)].map(Number));
  for (const id of [...ids6].sort((a, b) => a - b)) out.push(row('A6', id, gen6.abilities[id]?.name || gen7.abilities[id]?.name || ''));
  for (const [code, char] of Object.entries(transfer.text)) out.push(row('T', code, [...char].map(c => c.codePointAt(0).toString(16)).join(',')));
  for (const [id, game] of Object.entries(transfer.items)) out.push(row('D', id, game));
  for (let id = 1; id <= LAST_ITEM; id++) { const game = saveImport.laterItem(id); if (game) out.push(row('L', id, game)); }
  for (let species = 1; species <= 1100; species++) if (gen6Learnsets.hasHidden(species)) out.push(row('W', species));
  for (const unit of [...gbaText.KNOWN].sort((a, b) => a - b)) out.push(row('K', unit.toString(16)));
  return out.join('\n') + '\n';
}

module.exports = { importDataText };
if (require.main === module) {
  if (process.argv.length < 3) { console.error('usage: node import-data.js <later-import.txt>'); process.exit(2); }
  fs.writeFileSync(process.argv[2], importDataText());
}
