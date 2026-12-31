'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

function partyPage() {
  const nodes = new Map();
  const element = () => ({
    children: [], classList: { toggle() {}, add() {} }, setAttribute() {},
    addEventListener(type, handler) { this[type] = handler; },
    append(...children) { this.children.push(...children); },
    replaceChildren(...children) { this.children = children; }
  });
  const getElementById = id => {
    if (!nodes.has(id)) nodes.set(id, element());
    return nodes.get(id);
  };
  let changed, extraRequests = 0;
  const first = Promise.withResolvers(), sprites = [];
  const window = { colo: {
    pokemonPage: async () => first.promise,
    pokemonSpecies: () => { const request = Promise.withResolvers(); sprites.push(request); return request.promise; },
    battleData: async () => { extraRequests++; }, pokedex: async () => { extraRequests++; },
    ecardState: async () => ({ cards: [] }), shadowtradeSync: async () => {},
    onlineTrade: async () => null, localTrade: async () => null,
    onPokemonChanged: callback => { changed = callback; }, onLocalTrades() {}, onOnlineTrades() {},
    onShadowtrade() {}, onShadowtradeWaiting() {}
  } };
  const filename = path.resolve(__dirname, '../src/pokemon-page.js');
  vm.runInNewContext(fs.readFileSync(filename, 'utf8'), { document: { getElementById, createElement: element }, window }, { filename });
  const tick = () => new Promise(resolve => setImmediate(resolve));
  const title = () => getElementById('pokemon-grid').children[0].title;
  return { window, first, sprites, tick, title, getElementById, changed, extraRequests: () => extraRequests };
}

test('the party renders before sprites, follows a save during loading, and ignores old game sprites', async () => {
  const { window, first, sprites, tick, title, changed, extraRequests } = partyPage();
  let game = 'colosseum', slot = 1, level = 20;
  const page = () => ({ game, slot, model: { party: [{ species: 197, area: 'party', slot: 0, level }], boxes: [] } });
  window.coloPokemon.show();
  await tick();
  const old = page();
  window.colo.pokemonPage = async () => page();
  level = 21;
  changed();
  first.resolve(old);
  await tick();
  assert.match(title(), /level 21/);
  assert.equal(sprites.length, 1);
  game = 'xd';
  window.coloPokemon.resetDex();
  await tick();
  sprites[1].resolve([{ id: 197, name: 'Umbreon' }]);
  await tick();
  sprites[0].resolve([{ id: 197, name: 'Outdated' }]);
  await tick();
  level = 22;
  changed();
  await tick();
  assert.match(title(), /^Umbreon, level 22/);
  assert.equal(sprites.length, 2);

  // An external save while the tab is hidden doesn't send a launcher event.
  window.coloPokemon.hide();
  level = 23;
  const sync = Promise.withResolvers();
  window.colo.shadowtradeSync = () => sync.promise;
  window.coloPokemon.show();
  await tick();
  assert.match(title(), /^Umbreon, level 23/, 'check the save on entry before trade sync finishes');
  assert.equal(sprites.length, 2, 'reuse the sprites when only the save changed');
  sync.resolve();
  await tick();

  slot = 2;
  changed();
  await tick();
  assert.equal(sprites.length, 3, 'another save slot has its own pack registry');
  sprites[2].resolve([{ id: 197, name: 'Umbreon' }]);
  await tick();
  assert.equal(extraRequests(), 0);
});

test('opening and refreshing the tab checks nested pack files even during a live update', async () => {
  const { window, tick, sprites, title, changed, getElementById: $ } = partyPage();
  const checks = [], live = Promise.withResolvers();
  let packStamp = 'first', changedFile = false;
  window.colo.pokemonPage = async scan => {
    checks.push(scan);
    if (scan && changedFile) packStamp = 'renamed';
    if (!scan && changedFile) await live.promise;
    return { game: 'xd', slot: 1, packStamp, model: { party: [{ species: 252, level: 20 }], boxes: [] } };
  };
  window.coloPokemon.show();
  await tick();
  sprites[0].resolve([{ id: 252, name: 'Moonfang' }]);
  await tick();
  assert.match(title(), /^Moonfang/);
  assert.equal(checks.filter(Boolean).length, 1);
  changedFile = true;
  changed();
  assert.equal(checks.at(-1), false);
  $('pokemon-refresh').click();
  live.resolve();
  await tick();
  assert.equal(checks.filter(Boolean).length, 2);
  assert.equal(sprites.length, 2);
  sprites[1].resolve([{ id: 252, name: 'Nova' }]);
  await tick();
  assert.match(title(), /^Nova/);
});

test('editing into a new pack species refreshes its name and sprite, even in the same slot', async () => {
  const { window, sprites, tick, title, getElementById: $, extraRequests } = partyPage();
  let species = 197, packStamp = 'original';
  window.colo.pokemonPage = async () => ({ game: 'colosseum', slot: 1, packStamp, canEdit: true,
    model: { party: [{ species, area: 'party', slot: 0, level: 20 }], boxes: [] } });
  window.coloPokemonEditor = { setGameRunning() {}, async open(place, { onSaved }) {
    species = 252;
    await onSaved({ result: { ...place, species, nickname: 'Aura' } });
  } };
  window.coloPokemon.show();
  await tick();
  sprites[0].resolve([{ id: 197, name: 'Umbreon' }]);
  await tick();
  $('pokemon-grid').children[0].click();
  await $('pokemon-edit').click();
  assert.equal(sprites.length, 2);
  sprites[1].resolve([{ id: 252, name: 'Aura', sprite: 'aura.png' }]);
  await tick();
  assert.match(title(), /^Aura, level 20/);
  assert.equal($('pokemon-detail-sprite').children[0].src, 'aura.png');
  await $('pokemon-edit').click();
  assert.equal(sprites.length, 2, 'a known species can reuse the catalog');

  packStamp = 'restored';
  await window.coloPokemon.refresh();
  assert.equal(sprites.length, 3, 'a restored registry can reuse the same ID for another species');
  sprites[2].resolve([{ id: 252, name: 'Nova', sprite: 'nova.png' }]);
  await tick();
  assert.match(title(), /^Nova, level 20/);
  assert.equal($('pokemon-detail-sprite').children[0].src, 'nova.png');
  assert.equal(extraRequests(), 0);
});
