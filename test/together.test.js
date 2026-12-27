'use strict';
const test = require('node:test');
const assert = require('node:assert');
const { EventEmitter } = require('node:events');
const together = require('../src/together');

test('hosting needs only a name; joining needs the host\'s co-op code', () => {
  assert.deepStrictEqual(together.request({ mode: 'host', name: 'Wes' }), { mode: 'host', name: 'Wes', listed: false });
  assert.deepStrictEqual(together.request({ mode: 'host', name: 'Wes', listed: true }), { mode: 'host', name: 'Wes', listed: true });
  assert.deepStrictEqual(together.request({ mode: 'host', name: '' }), { mode: 'host', name: 'Player', listed: false });
  assert.deepStrictEqual(together.request({ mode: 'join', code: 'kq7-m2d', name: 'Rui' }), { mode: 'join', code: 'KQ7M2D', name: 'Rui' });
  assert.strictEqual(together.request({ mode: 'join', code: 'OIL 23Z' }).code, '01123Z');
  assert.throws(() => together.request({ mode: 'join', code: '' }), /co-op code/);
  assert.throws(() => together.request({ mode: 'join', code: '192.168.1.20' }), /co-op code/);
  assert.throws(() => together.request({ mode: 'watch' }), /host or to join/);
});

test('names are cut to what the game shows and lose control characters', () => {
  assert.strictEqual(together.request({ mode: 'host', name: 'A\u0007very long trainer name indeed' }).name, 'Avery long trainer name');
});

test('games play together at the very same commit', () => {
  assert.strictEqual(together.coopBuild('colosseum', { commit: '0123456789abcdef0123456789abcdef01234567' }), 'colosseum-0123456789abcdef');
  assert.strictEqual(together.coopBuild('xd', { gameVersion: '2026.11.19.1' }), 'xd-2026.11.19.1');
  assert.strictEqual(together.coopBuild('xd', null), 'xd-unknown');
});

test('a joining game has the host\'s Pokémon: its generations, battle rules, mechanics and Fairy type', () => {
  const host = together.pokemonRules({ battleRules: 7, generationPokemon: [7, 4, 6, 99], mechanicChanges: { gen7Items: false }, fairyType: true, textures: true });
  assert.deepStrictEqual(Object.keys(host).sort(), ['battleRules', 'fairyType', 'generationPokemon', 'learnsets', 'mechanicChanges', 'xdShadowDamage', 'xdShadowMoves']);
  assert.deepStrictEqual(host.generationPokemon, [4, 6, 7]);
  assert.strictEqual(host.battleRules, 7);
  assert.strictEqual(host.fairyType, true);
  assert.deepStrictEqual(host.mechanicChanges, { gen7Items: false });
  // the joiner had Generation 7 off (a launcher from before it keeps the switch off) and its own other settings
  const mine = { battleRules: 4, generationPokemon: [4, 6], generation4Pokemon: true, generation6Pokemon: true, generation7Pokemon: false, fairyType: false, mechanicChanges: {}, textures: false, moveRelearner: false };
  const joined = together.withHostPokemon(mine, JSON.parse(JSON.stringify(host)));
  assert.deepStrictEqual(joined.generationPokemon, [4, 6, 7]);
  assert.strictEqual(joined.generation7Pokemon, true);
  assert.strictEqual(joined.battleRules, 7);
  assert.strictEqual(joined.fairyType, true);
  assert.deepStrictEqual(together.pokemonRules(joined), host);
  assert.strictEqual(joined.textures, false);
  assert.strictEqual(joined.moveRelearner, false);
  // a host whose launcher sent none: the player's own, as they are
  assert.strictEqual(together.withHostPokemon(mine, null), mine);
  assert.strictEqual(together.withHostPokemon(mine, { battleRules: 7 }), mine);
  // a host without later generations takes them away from the joiner's game too
  assert.deepStrictEqual(together.withHostPokemon(mine, { battleRules: 3, generationPokemon: [] }).generationPokemon, []);
  assert.strictEqual(together.pokemonText(joined), 'Generations 4, 6 and 7 Pokémon, generation 7 battle rules and the Fairy type');
  assert.strictEqual(together.pokemonText({ generationPokemon: [] }), 'no later generations\' Pokémon, the game\'s own battle rules');
});

test('the game\'s settings: the host on this computer only with its code, the joiner at the relay', () => {
  assert.deepStrictEqual(together.environment({ mode: 'host', port: 51000, code: 'KQ7-M2D', name: 'Wes', build: 'colosseum-abc' }),
    { COLO_MULTIPLAYER: 'host', COLO_MULTIPLAYER_NAME: 'Wes', COLO_MULTIPLAYER_PORT: '51000', COLO_MULTIPLAYER_LOCAL: '1',
      COLO_MULTIPLAYER_CODE: 'KQ7-M2D', COLO_GAME_VERSION: 'colosseum-abc' });
  assert.deepStrictEqual(together.environment({ mode: 'host', port: 51000, code: 'KQ7-M2D', name: 'Wes', build: 'colosseum-abc', listed: true }),
    { COLO_MULTIPLAYER: 'host', COLO_MULTIPLAYER_NAME: 'Wes', COLO_MULTIPLAYER_PORT: '51000', COLO_MULTIPLAYER_LOCAL: '1',
      COLO_MULTIPLAYER_CODE: 'KQ7-M2D', COLO_MULTIPLAYER_LISTED: '1', COLO_GAME_VERSION: 'colosseum-abc' });
  assert.deepStrictEqual(together.environment({ mode: 'join', port: 52000, name: 'Rui' }),
    { COLO_MULTIPLAYER: 'join', COLO_MULTIPLAYER_NAME: 'Rui', COLO_MULTIPLAYER_ADDRESS: '127.0.0.1:52000' });
  assert.deepStrictEqual(together.environment(null), {});
});

test('the page remembers the last code joined and public lobby choice', () => {
  assert.deepStrictEqual(together.remembered({ code: 'KQ7M2D', listed: true }), { code: 'KQ7M2D', listed: true });
  assert.deepStrictEqual(together.remembered({ code: 'nope' }), { code: '', listed: false });
  assert.deepStrictEqual(together.remembered(undefined), { code: '', listed: false });
});

test('wireLiveHost opens, toggles public lobby, copies, updates and closes a co-op room for a running singleplayer game', async () => {
  const link = new EventEmitter();
  const sent = [];
  link.send = (verb, fields, data) => sent.push({ verb, fields, data: data ? data.toString('utf8') : '' });
  const copied = [];
  const states = [];
  const listedCalls = [];
  let relay;
  const ctrl = together.wireLiveHost(link, {
    game: 'xd',
    getHello: (override, options) => ({ name: together.name(override || 'Michael'), game: 'xd', build: 'xd-1234567890abcdef', listed: Boolean(options?.listed) }),
    createRelay: () => {
      relay = new EventEmitter();
      relay.closed = false;
      relay.listedHistory = [];
      relay.host = async hello => ({ code: 'KQ7M2D', gamePort: 54321, listed: hello.listed });
      relay.setListed = on => { relay.listedHistory.push(on); };
      relay.close = () => { relay.closed = true; };
      return relay;
    },
    copy: code => copied.push(code),
    onState: state => states.push(state),
    onListed: on => listedCalls.push(on)
  });

  // Game asks to host from START -> Settings -> Co-op with public lobby on
  link.emit('message:coop-host', { verb: 'coop-host', fields: { listed: '1' }, data: Buffer.alloc(0) });
  await new Promise(r => setImmediate(r));
  assert.deepStrictEqual(sent[0], {
    verb: 'coop-hosted',
    fields: { code: 'KQ7-M2D', port: '54321', build: 'xd-1234567890abcdef', listed: '1' },
    data: 'Michael'
  });
  assert.deepStrictEqual(ctrl.state(), { code: 'KQ7-M2D', hosting: true, live: true, listed: true, playing: false, peer: undefined });

  // Toggle public lobby off from launcher -> notifies game
  ctrl.setListed(false);
  assert.deepStrictEqual(relay.listedHistory, [false]);
  assert.deepStrictEqual(sent[1], { verb: 'coop-listed', fields: { listed: '0' }, data: '' });
  assert.strictEqual(ctrl.state().listed, false);

  // Toggle public lobby back on from in-game -> updates relay without echoing back to game
  link.emit('message:coop-listed', { verb: 'coop-listed', fields: { listed: '1' } });
  assert.deepStrictEqual(relay.listedHistory, [false, true]);
  assert.strictEqual(sent.length, 2);
  assert.strictEqual(ctrl.state().listed, true);
  assert.deepStrictEqual(listedCalls, [true, false, true]);

  // Peer joins and leaves
  relay.emit('peer', { name: 'Wes' });
  assert.deepStrictEqual(ctrl.state(), { code: 'KQ7-M2D', hosting: true, live: true, listed: true, playing: true, peer: 'Wes' });
  relay.emit('left');
  assert.deepStrictEqual(ctrl.state(), { code: 'KQ7-M2D', hosting: true, live: true, listed: true, playing: false, peer: undefined });

  // Copy code and stop from in-game
  link.emit('message:coop-copy', { verb: 'coop-copy', fields: { code: 'KQ7-M2D' } });
  assert.deepStrictEqual(copied, ['KQ7-M2D']);
  link.emit('message:coop-stop', { verb: 'coop-stop', fields: {} });
  assert.strictEqual(relay.closed, true);
  assert.strictEqual(ctrl.state(), null);
  assert.strictEqual(states.at(-1), null);
});

test('wireLiveHost reports errors back to the game over coop-error', async () => {
  const link = new EventEmitter();
  const sent = [];
  link.send = (verb, fields, data) => sent.push({ verb, fields, data: data ? data.toString('utf8') : '' });
  together.wireLiveHost(link, {
    game: 'colosseum',
    getHello: () => ({ name: 'Wes', game: 'colosseum', build: 'colosseum-abc' }),
    createRelay: () => ({ host: async () => { throw new Error('Couldn\'t reach the room server.'); }, close: () => {} })
  });
  link.emit('message:coop-host', { verb: 'coop-host', fields: {} });
  await new Promise(r => setImmediate(r));
  assert.deepStrictEqual(sent[0], { verb: 'coop-error', fields: {}, data: 'Couldn\'t reach the room server.' });
});

test('wireLiveHost: a room the story can\'t host (Story editor edits on) says why in the game, and can be asked for again', async () => {
  const link = new EventEmitter();
  const sent = [];
  link.send = (verb, fields, data) => sent.push({ verb, fields, data: data ? data.toString('utf8') : '' });
  let edits = true, hosted = 0;
  const ctrl = together.wireLiveHost(link, {
    game: 'xd',
    getHello: () => {
      if (edits) throw new Error('This story plays with your Story editor edits, which co-op can\'t share.');
      return { name: 'Michael', game: 'xd', build: 'xd-abc' };
    },
    createRelay: () => Object.assign(new EventEmitter(), { host: async () => { hosted++; return { code: 'KQ7M2D', gamePort: 52000 }; }, close: () => {} }),
    onState: () => {}, onListed: () => {}, log: () => {}
  });
  link.emit('message:coop-host', { verb: 'coop-host', fields: {} });
  await new Promise(r => setImmediate(r));
  assert.deepStrictEqual(sent[0], { verb: 'coop-error', fields: {}, data: 'This story plays with your Story editor edits, which co-op can\'t share.' });
  assert.equal(hosted, 0);
  edits = false;
  assert.deepStrictEqual(await ctrl.host(), { code: 'KQ7-M2D', gamePort: 52000 });
  assert.equal(hosted, 1);
});

test('co-op uses the host’s Shadow moves and effectiveness for that game only', () => {
  const mine = { xdShadowMoves: true, xdShadowDamage: true };
  const neutral = together.withHostPokemon(mine, together.pokemonRules({ xdShadowMoves: true }));
  assert.equal(neutral.xdShadowMoves, true);
  assert.equal(neutral.xdShadowDamage, false);
  assert.equal(together.withHostPokemon(mine, { generationPokemon: [] }).xdShadowMoves, false);
  assert.equal(together.withHostPokemon({}, together.pokemonRules(mine)).xdShadowDamage, true);
  assert.equal(mine.xdShadowDamage, true);
});
