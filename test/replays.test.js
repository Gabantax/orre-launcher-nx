'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const replays = require('../src/replays');
const online = require('../src/online');

const START = { type: 'start', key: 'k'.repeat(32), side: 1, game: 1, seed: 42, bestOf: 1, rules: { level: 50, size: 6, stage: 2 },
  players: [{ name: 'Ash', party: [1, 2, 3, 4, 5, 6] }, { name: 'Misty', party: [7, 8, 9, 10, 11, 12] }] };
const act = (seq, rng = 100) => `act ${seq} ${rng} ${seq + 5} 1 1 0 0 19 0 2151111848 53 15 1 0 0 d=0000abcd`;

function recorded({ turns = 3, result = { reason: 'over', winner: 0 }, game = 1, recorder = null } = {}) {
  const r = recorder || new replays.Recorder({ game: 'colosseum', cross: false, build: 'abc-def', version: '2026.11.15', launcher: '0.4.0', role: 'joiner' });
  r.start({ ...START, game });
  for (let t = 0; t < turns; t++) { r.line(game, 0, act(t)); r.line(game, 1, act(t)); }
  r.line(game, 1, 'irekae 3 77 99 2 d=00000001');
  if (result) r.end(game, result);
  return r;
}

const temp = () => fs.mkdtempSync(path.join(os.tmpdir(), 'replays-'));

test('a recorded battle is its start without the player\'s key or side, and both players\' lines', () => {
  const replay = recorded().replay();
  assert.equal(replay.kind, replays.KIND);
  assert.equal(replay.games.length, 1);
  assert.equal(replay.games[0].start.key, undefined);
  assert.equal(replay.games[0].start.side, undefined);
  assert.deepEqual(replay.players, ['Ash', 'Misty']);
  assert.equal(replay.games[0].lines.length, 7);
  assert.deepEqual(replay.games[0].result, { reason: 'over' });
});

test('lines that aren\'t a game\'s choices are left out, and a battle without a turn is no replay', () => {
  const r = new replays.Recorder({ game: 'colosseum', role: 'host' });
  r.start(START);
  r.line(1, 0, 'act 0 1 2\nstart 1');
  r.line(1, 2, act(0));
  r.line(1, 0, 'restart');
  assert.equal(r.replay(), null);
});

test('turns are the host\'s choices, and a faint shows after the turn of the replacement\'s side', () => {
  const lines = [[0, act(0)], [1, act(0)], [1, act(1)], [0, act(1)], [1, 'irekae 2 1 1 3 d=00000000'], [0, act(2)]];
  assert.equal(replays.turnsOf(lines), 3);
  assert.deepEqual(replays.faintsOf(lines), [{ turn: 2, side: 1 }]);
});

test('a replay keeps the sizes of the Pokémon that came whole', () => {
  const sized = recorded().replay(), [player] = sized.games[0].start.players;
  player.members = player.party.map(() => null);
  player.sizes = [164, -1];
  assert.deepEqual(replays.parse(JSON.stringify(sized)).games[0].start.players[0].sizes, [164, -1]);
});

test('a replay file is checked before anything of it goes to the game', () => {
  const good = recorded().replay();
  const parsed = replays.parse(JSON.stringify(good));
  assert.ok(!(parsed instanceof Error));
  assert.equal(parsed.games[0].turns, 3);
  assert.equal(parsed.games[0].start.rules.stage, 2);
  const bad = structuredClone(good);
  bad.games[0].lines.push([0, 'act 1 2 3\nconfig 0 50 6 0']);
  assert.match(replays.parse(JSON.stringify(bad)).message, /damaged/);
  const named = structuredClone(good);
  named.games[0].start.players[0].name = 'x'.repeat(40);
  assert.match(replays.parse(JSON.stringify(named)).message, /damaged/);
  assert.match(replays.parse('{"kind":"something"}').message, /isn't a replay/);
  assert.match(replays.parse(JSON.stringify({ ...good, format: 99 })).message, /newer launcher/);
  assert.match(replays.parse('not json').message, /isn't a replay/);
});

test('saving keeps the newest replays and every kept one, and a session saves to one file', () => {
  const folder = temp();
  try {
    const kept = recorded();
    kept.savedAt = '2026-01-01T00:00:00.000Z';
    const keptFile = replays.save(folder, kept, 2);
    replays.setKept(folder, keptFile, true);
    for (let n = 0; n < 4; n++) {
      const r = recorded();
      r.savedAt = `2026-02-0${n + 1}T00:00:00.000Z`;
      replays.save(folder, r, 2);
    }
    const list = replays.list(folder);
    assert.equal(list.length, 3);
    assert.ok(list.some(each => each.file === keptFile && each.kept));
    assert.deepEqual(list.filter(each => !each.kept).map(each => each.savedAt), ['2026-02-04T00:00:00.000Z', '2026-02-03T00:00:00.000Z']);
    // saved again (the next game's end): the same file, still kept
    replays.save(folder, kept, 2);
    assert.equal(replays.list(folder).length, 3);
    assert.equal(JSON.parse(fs.readFileSync(keptFile, 'utf8')).kept, true);
  } finally { fs.rmSync(folder, { recursive: true, force: true }); }
});

test('a replay from elsewhere is copied in and kept, once', () => {
  const folder = temp(), other = temp();
  try {
    const source = replays.save(other, recorded(), 50);
    const { file, added } = replays.importFile(folder, source);
    assert.equal(added, true);
    assert.equal(path.dirname(file), folder);
    assert.deepEqual(replays.importFile(folder, source), { file, added: false });
    const list = replays.list(folder);
    assert.equal(list.length, 1);
    assert.equal(list[0].kept, true);
    assert.throws(() => replays.remove(folder, source), /isn't in the replays folder/);
    replays.remove(folder, file);
    assert.equal(replays.list(folder).length, 0);
  } finally { fs.rmSync(folder, { recursive: true, force: true }); fs.rmSync(other, { recursive: true, force: true }); }
});

function bridge() {
  const b = { lines: [], send: line => b.lines.push(line), listen: async () => 5555, close: () => { b.closed = true; }, reset: () => { b.lines = []; } };
  return options => Object.assign(b, options);
}

async function playing(replay, features = { rules: true, picks: true }, options = {}) {
  const session = new replays.ReplaySession(replays.parse(JSON.stringify(replay)), { features, ...options });
  const make = bridge();
  await session.attachGame(make);
  return { session, game: make({}) };
}

test('a replay\'s game is sent the replay, a spectator\'s config and every line at once', async () => {
  const { session, game } = await playing(recorded().replay());
  assert.equal(await session.again(), true);
  assert.equal(game.lines[0], 'replay 3');
  assert.equal(game.lines[1], `config ${online.WATCHING} 50 6 2`);
  assert.equal(game.lines[2], 'start 42 Ash Misty 1 2 3 4 5 6 7 8 9 10 11 12');
  assert.equal(game.lines.filter(line => line.startsWith('from ')).length, 7);
  assert.equal(session.start.seed, 42);
  session.close();
});

test('each player\'s hero is kept, and the replay\'s game is dressed in them once, for seeks back too', async () => {
  const r = new replays.Recorder({ game: 'colosseum', cross: false, build: 'abc-def', version: '2026.11.15', launcher: '0.4.0', role: 'host' });
  r.start({ ...START, players: [{ ...START.players[0], look: { hero: 'may', colors: { bag: '#5a5a66', nose: '#ffffff' } } },
    { ...START.players[1], look: { hero: 'nobody' } }] });
  for (let t = 0; t < 4; t++) { r.line(1, 0, act(t)); r.line(1, 1, act(t)); }
  const replay = replays.parse(JSON.stringify(r.replay()));
  assert.deepEqual(replay.games[0].start.players[0].look, { hero: 'may', colors: { bag: '#5a5a66' } });
  assert.equal(replay.games[0].start.players[1].look, undefined);
  const dressed = [];
  const dress = start => { dressed.push(start.players.map(player => player.look?.hero || null)); return { lines: ['look 0 2 /made/may.pkx'], folders: ['/made/may-hd'] }; };
  const session = new replays.ReplaySession(replay, { features: { rules: true }, dress });
  const make = bridge();
  await session.attachGame(make);
  const game = make({});
  assert.equal(await session.again(), true);
  assert.deepEqual(dressed, [['may', null]]);
  assert.ok(game.lines.indexOf('look 0 2 /made/may.pkx') < game.lines.findIndex(line => line.startsWith('start ')));
  assert.deepEqual(session.looks, ['/made/may-hd']);
  game.onLine('turn 3');
  session.seek(1);
  game.onClose();
  assert.equal(await session.again(), true);
  assert.equal(dressed.length, 1);
  assert.ok(game.lines.includes('look 0 2 /made/may.pkx'));
  session.close();
});

test('a later turn is played to fast; an earlier one starts the game again and plays to it', async () => {
  const { session, game } = await playing(recorded({ turns: 6 }).replay());
  await session.again();
  game.onLine('turn 2');
  session.seek(5);
  assert.equal(game.lines.at(-1), 'seek 5');
  game.onLine('turn 5');
  assert.equal(session.seekTo, 0);
  session.seek(3);
  assert.equal(game.lines.at(-1), 'quit');
  game.onClose();
  assert.equal(await session.again(), true);
  assert.equal(game.lines[0], 'replay 6');
  assert.ok(game.lines.includes('seek 3'));
  session.close();
});

test('the game\'s own buttons ask for a turn, a speed and a pause, which the page shows', async () => {
  const { session, game } = await playing(recorded({ turns: 6 }).replay());
  await session.again();
  game.onLine('turn 4');
  game.onLine('goto 3');
  assert.equal(game.lines.at(-1), 'quit');
  const { session: other, game: second } = await playing(recorded({ turns: 6 }).replay());
  await other.again();
  second.onLine('speed 40');
  second.onLine('paused 1');
  assert.equal(other.progress().speed, 40);
  assert.equal(other.progress().paused, true);
  other.setSpeed(20);
  assert.equal(second.lines.at(-1), 'speed 20');
  other.setSpeed(33);
  assert.equal(second.lines.at(-1), 'speed 20');
  session.close();
  other.close();
});

test('turn by turn, the game waits where it says and goes on at next; without spoilers it hides the turn count', async () => {
  const { session, game } = await playing(recorded({ turns: 6 }).replay(), undefined, { step: true, spoilers: false });
  await session.again();
  assert.deepEqual(game.lines.slice(0, 2), ['replay 6 spoilers=0', 'step 1']);
  game.onLine('waiting teams');
  assert.equal(session.progress().waiting, 'teams');
  assert.equal(session.progress().step, true);
  assert.equal(session.progress().spoilers, false);
  session.next();
  assert.equal(game.lines.at(-1), 'next');
  assert.equal(session.progress().waiting, null);
  game.onLine('waiting 1');
  assert.equal(session.progress().waiting, 1);
  game.onLine('turn 1');
  assert.equal(session.progress().waiting, null);
  // turned off while it waits, the game goes on (host/replay.c); the switches reach a game that plays
  game.onLine('waiting 2');
  session.setStep(false);
  assert.equal(game.lines.at(-1), 'step 0');
  assert.equal(session.progress().waiting, null);
  session.next();
  assert.equal(game.lines.at(-1), 'step 0');
  session.setSpoilers(true);
  assert.equal(game.lines.at(-1), 'spoilers 1');
  session.close();
  // as before by default: no step or spoilers lines
  const { session: plain, game: plainGame } = await playing(recorded({ turns: 6 }).replay());
  await plain.again();
  assert.ok(!plainGame.lines.some(line => line.startsWith('step') || line.startsWith('spoilers')));
  plain.close();
});

test('a battle saved partway ends where its lines do, once its last turn plays', async () => {
  const { session, game } = await playing(recorded({ turns: 3, result: { reason: 'left', winner: null } }).replay());
  await session.again();
  game.onLine('turn 2');
  assert.ok(!game.lines.includes('left'));
  game.onLine('turn 3');
  assert.equal(game.lines.at(-1), 'left');
  session.close();
});

test('a set plays its games in turn, and a desync ends the replay saying where', async () => {
  const r = recorded({ game: 1 });
  recorded({ game: 2, turns: 2, result: { reason: 'over', winner: 1 }, recorder: r });
  const { session, game } = await playing(r.replay());
  await session.again();
  const ends = [];
  session.on('end', result => ends.push(result));
  game.onLine('end 0');
  game.onClose();
  assert.equal(await session.again(), true);
  assert.equal(session.index, 1);
  assert.equal(game.lines[0], 'replay 2');
  game.onLine('turn 1');
  game.onLine('desync');
  game.onClose();
  assert.equal(await session.again(), false);
  assert.deepEqual(ends.map(end => end.reason), ['over', 'desync']);
  assert.equal(ends[1].turn, 1);
  session.close();
});

test('a room\'s session says what it hears, for its replay', async () => {
  class FakeSocket extends EventTarget {
    constructor(url) { super(); this.url = url; this.readyState = 1; this.sent = []; FakeSocket.last = this; queueMicrotask(() => this.dispatchEvent(new Event('open'))); }
    send(text) { this.sent.push(text); }
    close() { this.readyState = 3; }
    receive(value) { this.dispatchEvent(Object.assign(new Event('message'), { data: JSON.stringify(value) })); }
  }
  const session = new online.Session({ url: 'http://rooms.test', WebSocket: FakeSocket });
  const heard = [];
  session.on('record', (...args) => heard.push(args));
  const joined = session.join({ code: 'KQ7M2D', name: 'Misty', build: 'b', version: 'v', launcher: 'l', party: [7, 8, 9, 10, 11, 12] });
  await new Promise(resolve => setImmediate(resolve));
  FakeSocket.last.receive(START);
  await joined;
  await session.attachGame(bridge());
  session.prepareGame();
  session.bridge.onLine(act(0));
  FakeSocket.last.receive({ type: 'game', game: 1, seq: 1, line: act(0, 7) });
  FakeSocket.last.receive({ type: 'game', game: 1, seq: 1, line: act(0, 7) });   // again, after a reconnection
  assert.deepEqual(heard.map(([kind, ...rest]) => kind === 'start' ? ['start', rest[0].seed] : [kind, ...rest]),
    [['start', 42], ['line', 1, 1, act(0)], ['line', 1, 0, act(0, 7)]]);
  session.close();
});

test('saved and imported sets omit scores and winners while legacy originals remain intact', () => {
  const folder = temp(), other = temp();
  try {
    const r = recorded();
    r.start({ ...START, game: 2, wins: [1, 0], bestOf: 3 });
    recorded({ game: 2, recorder: r });
    const saved = replays.save(folder, r);
    const raw = fs.readFileSync(saved, 'utf8');
    assert.doesNotMatch(raw, /"(wins|winner|set)":/);
    const legacy = JSON.parse(raw);
    legacy.set = { wins: [2, 0] };
    legacy.games[1].start.wins = [1, 0];
    for (const game of legacy.games) game.result.winner = 0;
    const original = path.join(folder, 'legacy.replay');
    fs.writeFileSync(original, JSON.stringify(legacy));
    const { file } = replays.importFile(other, original);
    assert.doesNotMatch(fs.readFileSync(file, 'utf8'), /"(wins|winner|set)":/);
    assert.equal(replays.read(file).games[1].result.reason, 'over');
    assert.equal(replays.read(file).games[1].result.winner, undefined);
    assert.equal(replays.importFile(other, original).added, false);
    assert.deepEqual(replays.read(original).set.wins, [2, 0]);
    assert.equal(replays.read(original).games[1].result.winner, 0);
  } finally {
    fs.rmSync(folder, { recursive: true, force: true });
    fs.rmSync(other, { recursive: true, force: true });
  }
});

test('a hidden timeline never announces the final turn or the length of a set', async () => {
  const r = recorded();
  recorded({ game: 2, recorder: r });
  const { session, game } = await playing(r.replay(), undefined, { spoilers: false });
  await session.again();
  assert.equal(game.lines[0], 'replay 3 spoilers=0');
  assert.deepEqual(session.progress().games, [{ game: 1 }]);
  game.onLine('turn 3');
  const before = game.lines.length;
  session.seek(4);
  session.seek(0, 1);
  assert.equal(game.lines.length, before);
  session.setSpoilers(true);
  assert.equal(session.progress().games.length, 2);
  assert.equal(session.progress().games[0].turns, 3);
  session.setSpoilers(false);
  game.onLine('end 0');
  assert.equal(session.progress().next, null);
  game.onClose();
  assert.equal(await session.again(), true);
  assert.equal(session.index, 1);
  assert.equal(game.lines[0], 'replay 3 spoilers=0');
  session.close();
});

test('commentary hides the set length, current turn and seek target even after switching mid-replay', () => {
  const vm = require('node:vm');
  const source = fs.readFileSync(require.resolve('../src/online-page'), 'utf8');
  const elements = {};
  const element = () => ({ dataset: {}, style: {}, setAttribute(k, v) { this[k] = v; },
    removeAttribute(k) { delete this[k]; }, replaceChildren(...items) { this.items = items; }, addEventListener() {} });
  const $ = id => elements[id] ||= element();
  const replay = { games: [{ turns: 4, faints: [] }, { turns: 6, faints: [] }], index: 0, turn: 2, seekTo: 0, spoilers: true, step: true, running: true };
  const battle = { role: 'replay', players: ['Ash', 'Misty'], replay };
  const ui = { $, document: { createElement: element }, state: { battle }, rulesText: () => '', vsText: names => names.join(' vs '),
    PLAY_ICON: '', PAUSE_ICON: '' };
  vm.runInNewContext(source.slice(source.indexOf('  function renderReplayBanner('), source.indexOf('  function replayControl(')), ui);
  const render = () => { ui.renderReplayBanner(battle); ui.renderPlayer(); };
  render();
  assert.match($('online-banner-title').textContent, /game 1 of 2/);
  assert.match($('replay-turn').textContent, /Turn 2 of 4/);
  replay.spoilers = false;
  replay.games = [{ game: 1 }];
  for (const phase of [{}, { waiting: 3 }, { seekTo: 4 }, { restarting: true }]) {
    Object.assign(replay, phase);
    render();
    assert.equal($('online-banner-title').textContent, 'Replay: Ash vs Misty');
    assert.doesNotMatch($('replay-turn').textContent, /[0-9]/);
    assert.equal($('replay-timeline').hidden, true);
    assert.equal($('replay-timeline')['aria-valuetext'], undefined);
    assert.equal($('replay-marks').items.length, 0);
    assert.equal($('replay-games').hidden, true);
  }
});
