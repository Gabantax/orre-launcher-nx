'use strict';

// Online battles. The room server is colosseum-server-api (its src/rooms.js
// describes the messages): it finds a host by room code or on the public list,
// and passes turns between two players' launchers over WebSockets.
//
// Both games play the same battle from one seed, so a turn is only what each
// player chose, a few dozen bytes. The launcher stands between its game and the
// room: it starts the game with COLO_ONLINE=<port>, the game connects to that
// local port, and the two exchange lines of text (the game's host/online.c
// lists them).
//
// A battle's start and every player line, as this launcher hears them, go out as 'record' events too, for its
// replay (src/replays.js): ('start', message) and ('line', game, side, line).
//
// A room's WebSocket can drop in the middle of a battle. Messages between the
// games are numbered, each launcher keeps what it sent, and when a connection
// comes back each side says what it last received.
//
// Spectators: a third launcher can watch a room's battle. Its game plays the
// same battle as a spectator's (config side 2), from the room's start and both
// players' messages, which the room keeps from the battle's start and passes it
// as they come (`from SIDE LINE` to the game). It says nothing to the room.
//
// Each player's hero: a hello can say who the player battles as (look: their hero and colours, from the Customize
// page), and the start passes both on. Before its game starts for the battle, the launcher makes both players' looks
// from its own disc (src/hero-bake.js, the Session's `dress`) and tells the game (look lines); a launcher before
// looks passes over the other's, and its game shows its usual trainers.

const net = require('node:net');
const { EventEmitter } = require('node:events');
const telemetry = require('./telemetry');
const storyParty = require('./story-party');
const formats = require('./formats');

// 2: a party can be a Story party, its Pokémon sent whole as `members`, and shorter than six.
// 3: rooms have formats (src/formats.js), team preview with picks, and best-of sets.
// 4: a room's rules may be Pokémon Platinum's battle rules (battleRules), which a launcher before 4 can't play.
// 5: rooms have timers (turnTime, battleTime), whose battle clock both games share: a launcher before 5 would leave
// its game without them, and the two games would end the battle at different turns.
// 6: under Platinum's rules four moves' rows changed (Astonish, Extrasensory and Needle Arm only flinch; Acupressure is
//    aimed), and both games must be given the same rows.
// 7: with team preview the players pick on the game's own screen when the game has it (gamePicks): the room sends no
//    preview, each start carries both parties whole, and the games pass each other's picks. A launcher before 7 would
//    start its game with six where the other's has the picked few.
// 8: a party can have the fourth generation's Pokémon (src/team-sets.js), in a room on Platinum's rules, whose games then
//    have them: a launcher before 8 would start its game without them.
// 9: a game that declares its battle version (host/battleversion.h in the game) goes in rooms by it (buildId), so a
//    launcher before 9 names the very same game by its commits, and the two wouldn't find each other's rooms.
// 10: a room may have the Fairy type (fairy, src/formats.js), whose games then have it: a launcher before 10 would
//    start its game without it.
// 11: a room may play by X and Y's battle rules (battleRules 6) and turn mechanics on or off (mechanics, src/formats.js
//    and src/mechanics.js), a party may be of generation 6 (hidden abilities, its held items): a launcher before 11
//    would start its game by other rules.
// 12: under X and Y's rules a room's games have generations 5 and 6's Pokémon, moves, abilities and held items, which
//    a Generation 6 party may have: a launcher before 12 would start its game without them.
// 13: under X and Y's rules a room may have Mega Evolution (megaEvolution, src/mechanics.js), and a party may hold the
//    Mega Stones and the Red and Blue Orbs: a launcher before 13 would start its game without them.
// 14: under Platinum's and X and Y's rules Acupressure's row is aimed at the user (the game's target menu offers the user
//    and its partner), where 13's was aimed at a chosen foe or partner, and both games must be given the same rows.
// 15: under Sun and Moon's rules a room's games have generation 7's Pokémon, moves, abilities, held items and its
//    Pokémon's Z-Crystals, which a Generation 7 party may have: a launcher before 15 would start its game without them.
const PROTOCOL = 15;
const STAGES = 6;              // the game's stadiums a room can use
const PING_EVERY = 30000;      // ms between WebSocket keepalives
const STATUS_EVERY = 30000;    // ms between a host's refreshes of its row on the room list
const REPLY_WAIT = 8000;       // ms to wait for the room server
const RECONNECT_FOR = 40000;   // ms a dropped connection keeps trying (the room waits 45 seconds)
const RECONNECT_EVERY = 2000;
const CODE_ALPHABET = '0123456789ABCDEFGHJKMNPQRSTVWXYZ';
const WATCHING = 2;            // a spectator's game's side in its config line

// The code in `text` ("kq7-m2d", "KQ7 M2D", O typed for 0), or null.
function parseRoomCode(text) {
  const raw = String(text || '').trim();
  if (!/^[0-9a-z]{3}[-\s]?[0-9a-z]{3}$/i.test(raw)) return null;
  const code = raw.toUpperCase().replace(/[-\s]/g, '').replace(/[IL]/g, '1').replace(/O/g, '0');
  return [...code].every(char => CODE_ALPHABET.includes(char)) ? code : null;
}

function formatRoomCode(code) {
  return code ? `${code.slice(0, 3)}-${code.slice(3)}` : '';
}

function serverUrl(env = process.env) { return telemetry.endpoint(env); }
const socketUrl = url => url.replace(/^http/, 'ws');

async function reply(response) {
  const body = await response.json().catch(() => null);
  if (!response.ok) throw Object.assign(new Error(body?.error || 'The room server didn\'t answer.'), { status: response.status });
  return body;
}

async function listRooms({ url = serverUrl(), fetch = globalThis.fetch } = {}) {
  return (await reply(await fetch(`${url}/v1/rooms`))).rooms;
}

async function lookup(code, { url = serverUrl(), fetch = globalThis.fetch } = {}) {
  try { return await reply(await fetch(`${url}/v1/rooms/${code}`)); }
  catch (error) {
    if (error.status === 404) throw new Error(`There's no room ${formatRoomCode(code)}.`);
    throw error;
  }
}

// What tells apart games that battle differently: the room server lets a player in only with the room's very build.
// A game that declares its battle version (host/battleversion.h, read by main.js onlineFeatures) is named by it and
// its game, "colosseum-battle-3" or "xd-battle-3", so games of different versions battle until a battle changes. An
// older game is named by its commits, as a build of the game was before: the room keeps 64 characters, so two whole
// commit hashes wouldn't do.
const BATTLE = /-battle-(\d+)$/;
const battleOf = id => { const match = BATTLE.exec(String(id || '')); return match ? Number(match[1]) : null; };
const declared = battle => Number.isInteger(battle) && battle > 0;
function buildId(build, { battle = null, game = 'colosseum' } = {}) {
  if (declared(battle)) return `${game === 'xd' ? 'xd' : 'colosseum'}-battle-${battle}`;
  return `${String(build?.commit || '').slice(0, 16)}-${String(build?.decomp || '').slice(0, 16)}`;
}

// A room for either game's players, Colosseum's and XD's: both games built from the same commit of the port, whose
// battle code (and each game's decomp, which that commit pins) they share. The room server takes it as any build, so
// a room of either game is joined only by a game of that same commit; XD then plays by Colosseum's rules where the
// two battles differ (crossplay=1 in the rules line), and each player's Pokémon go whole, as a Story party's do.
// With a battle version, "cross-battle-3": both games have one number, so any Colosseum and XD games of it pair.
const CROSS = 'cross-';
const crossBuildId = (build, { battle = null } = {}) => declared(battle) ? `${CROSS}battle-${battle}` : `${CROSS}${String(build?.commit || '').slice(0, 16)}`;
const isCrossBuild = id => String(id || '').startsWith(CROSS);

// A name on one line of the game's protocol: no spaces in it.
const lineName = name => String(name).replace(/ /g, '_') || 'Trainer';

function configLine({ side, rules, code }) {
  return `config ${side} ${rules.level} ${rules.size} ${rules.stage || 0}${code ? ` ${formatRoomCode(code)}` : ''}`;
}

// The battle's lines for the game: each Story party member, each player's look (`looks`, the lines), then the start,
// with a short party filled with 0.
function startLines({ seed, players }, looks = []) {
  const party = player => Array.from({ length: storyParty.PARTY_SIZE }, (_, i) => player.party[i] || 0);
  // a member that isn't a party member's shape stays out, and the game makes that Pokemon from its species, as the other game does
  // (with the look its save forces on it and the size kept with it, where the room passed the players' variants and sizes on)
  const members = players.flatMap((player, side) => (Array.isArray(player.members) ? player.members : []).slice(0, storyParty.PARTY_SIZE)
    .flatMap((member, slot) => storyParty.validWireMember(member, player.party[slot])
      ? [storyParty.memberLine(side, slot, member, player.variants?.[slot], player.sizes?.[slot])] : []));
  return [...members, ...looks, `start ${seed} ${lineName(players[0].name)} ${lineName(players[1].name)} ${[...party(players[0]), ...party(players[1])].join(' ')}`];
}

// The local port the game connects to. Lines sent before it does wait for it.
function createBridge({ onLine, onClose = () => {}, createServer = net.createServer } = {}) {
  let socket = null, waiting = [], rest = '';
  const server = createServer(connection => {
    if (socket) return connection.destroy();
    socket = connection;
    connection.setNoDelay?.(true);
    connection.setEncoding('utf8');
    for (const line of waiting) connection.write(`${line}\n`);
    waiting = [];
    connection.on('data', data => {
      rest += data;
      const lines = rest.split('\n');
      rest = lines.pop();
      for (const line of lines) if (line) onLine(line.trim());
    });
    connection.on('error', () => {});
    // only the game connected now: one let go by reset has already been forgotten
    connection.on('close', () => { if (socket === connection) { socket = null; onClose(); } });
  });
  return {
    listen: () => new Promise((resolve, reject) => {
      server.once('error', reject);
      server.listen(0, '127.0.0.1', () => resolve(server.address().port));
    }),
    send(line) {
      if (socket) socket.write(`${line}\n`);
      else waiting.push(line);
    },
    // the game that was connected is done with: lines from now wait for the next one
    reset() {
      const old = socket;
      socket = null;
      waiting = [];
      old?.destroy();
    },
    close() {
      socket?.destroy();
      server.close();
    }
  };
}

function openSocket(url, WebSocketImpl = globalThis.WebSocket) {
  return new Promise((resolve, reject) => {
    if (!WebSocketImpl) return reject(new Error('This launcher can\'t reach the room server.'));
    let ws;
    try { ws = new WebSocketImpl(url); } catch (error) { return reject(error); }
    const timer = setTimeout(() => { try { ws.close(); } catch (_) {} reject(new Error('The room server didn\'t answer.')); }, REPLY_WAIT);
    ws.addEventListener('open', () => { clearTimeout(timer); resolve(ws); }, { once: true });
    ws.addEventListener('error', () => { clearTimeout(timer); reject(new Error('Couldn\'t reach the room server.')); }, { once: true });
  });
}

const REFUSED = {
  version: 'That room is on another build of the game. Both players need the very same one: the room list on the Online page says who needs to update.',
  launcher: 'That room\'s player has a launcher that battles another way. Both players need the same launcher version: the room list on the Online page says who needs to update.',
  full: 'That battle has already started.',
  crowded: 'That battle has as many watching as it can take.',
  party: 'The room server didn\'t accept your party.',
  rules: 'Your party can\'t play by that room\'s rules.'
};

// One player's connection to one room: a battle, or a best-of set of them. Events: 'room' (code), 'preview' (the
// room's team preview: pick with pick()), 'start' (a game's start message), 'peer' (lost or back), 'end' (a game's
// or the room's end: { reason, winner }), 'set' (a set's end: { wins, reason }), 'watchers' (how many watch).
// A spectator's (watch()) has 'watching' (the room's answer), 'start', 'peer' (lost or back, and which side), 'end'
// ({ reason, winner, side } with side for 'left') and 'set'.
//
// The game runs once for each battle: playBattle in the main process starts it, and asks again() whether to start it
// once more, which it does for a host's game that waited in the stadium, and for each game of a set.
//
// `dress(start)`, when given, makes the players' looks for a game's start: it resolves with { lines, folders }, the
// game's look lines and the folders of their HD images (`looks`, for the game's texture folders). The game waits for it,
// up to DRESS_WAIT; without it the game shows its usual trainers.
const DRESS_WAIT = 20000;
class Session extends EventEmitter {
  constructor({ url = serverUrl(), WebSocket = globalThis.WebSocket, setTimeout: later = global.setTimeout, features = {}, dress = null } = {}) {
    super();
    this.url = url;
    this.WebSocket = WebSocket;
    this.later = later;
    this.dress = dress;
    this.dressing = null;   // { game, ready (a promise), lines, folders }: the looks for a game's start
    this.features = features;  // rules: the game takes a rules line, and `close` for a game waiting in the stadium;
                               // picks: its own screen has the players pick, with team preview;
                               // crossplay: the room is for either game (crossBuildId), and the game is told so
    this.ws = null;
    this.bridge = null;
    this.code = null;
    this.key = null;
    this.start = null;      // this game's start message
    this.preview = null;    // this game's team preview, until it starts
    this.side = null;
    this.game = 0;          // which game of the set the start is for
    this.running = null;    // the game the running process plays: 0 for a host's waiting in the stadium
    this.outbox = [];       // what this game sent, in order: seq is its index + 1
    this.received = 0;      // the last seq delivered to this game
    this.pending = [];      // and those that came before its process started
    this.ended = false;     // this game has ended
    this.over = false;      // and so has the room: no game comes after it
    this.restart = false;
    this.peerFinished = false;
    this.stalled = false;     // this game's battle ended as the other's stopped choosing
    this.timeUp = false;      // or as its time ran out
    this.timers = [];
    this.heard = [0, 0];      // a spectator's: the last seq of each player's delivered to its game
    this.ahead = [];          // and the set's next games, { start, lines, heard }, while its game plays an earlier one
    this.setEnd = null;       // and the set's end, said once its game has played the last
  }

  get watcher() { return this.role === 'watcher'; }

  // A host's room: resolves with the code once the server has made it.
  async host({ name, build, version, launcher, party, members, variants, sizes, look, rules, bestOf, listed }) {
    this.role = 'host';
    this.rules = { ...rules, stage: Number.isInteger(rules.stage) ? rules.stage : Math.floor(Math.random() * STAGES) };
    await this.connect(`${socketUrl(this.url)}/v1/rooms/new`);
    this.ws.send(JSON.stringify({ type: 'hello', name, build, version, launcher, protocol: PROTOCOL,
      ...(this.features.pickTime ? { pickTimer: true } : {}),
      rules: this.rules, bestOf: bestOf || 1, party, ...(members ? { members } : {}), ...(members && variants ? { variants } : {}), ...(members && sizes ? { sizes } : {}), ...(look ? { look } : {}), public: listed !== false,
      ...(this.features.picks ? { gamePicks: true } : {}) }));
    return this.answer('room', () => this.code);
  }

  // Into a host's room: resolves with the room's first message (its team preview, or the start), or rejects when refused.
  async join({ code, name, build, version, launcher, party, members, variants, sizes, look }) {
    this.role = 'joiner';
    this.code = code;
    await this.connect(`${socketUrl(this.url)}/v1/rooms/${code}/join`);
    this.ws.send(JSON.stringify({ type: 'hello', name, build, version, launcher, protocol: PROTOCOL,
      ...(this.features.pickTime ? { pickTimer: true } : {}), party, ...(members ? { members } : {}), ...(members && variants ? { variants } : {}), ...(members && sizes ? { sizes } : {}), ...(look ? { look } : {}) }));
    return this.answer(['start', 'preview'], message => message);
  }

  // A room's battle, to watch: resolves with the room's answer ({ name, rules, bestOf, status, players }), or rejects
  // when refused. Its game starts with the battle's start ('start'), which may come at once.
  async watch({ code, build, version, launcher }) {
    this.role = 'watcher';
    this.code = code;
    this.hello = { type: 'hello', build, version, launcher, protocol: PROTOCOL };
    await this.connect(`${socketUrl(this.url)}/v1/rooms/${code}/watch`);
    this.ws.send(JSON.stringify(this.hello));
    return this.answer('watching', message => message);
  }

  answer(events, value) {
    const names = [].concat(events);
    return new Promise((resolve, reject) => {
      const timer = this.later(() => reject(new Error('The room server didn\'t answer.')), REPLY_WAIT);
      const finish = (callback, argument) => {
        clearTimeout(timer);
        for (const name of names) this.off(name, done);
        this.off('refused', refused);
        this.off('dropped', dropped);
        callback(argument);
      };
      const done = message => finish(resolve, value(message));
      const refused = (reason, problems) => finish(reject, Object.assign(new Error(REFUSED[reason] || 'The room turned you away.'), { problems }));
      const dropped = () => finish(reject, new Error('That room is no longer open.'));
      for (const name of names) this.on(name, done);
      this.on('refused', refused);
      this.on('dropped', dropped);
    });
  }

  async connect(url) {
    const ws = await openSocket(url, this.WebSocket);
    this.ws = ws;
    ws.addEventListener('message', event => this.onMessage(ws, event.data));
    ws.addEventListener('close', event => this.onClose(ws, event));
    this.keepAlive();
  }

  keepAlive() {
    for (const timer of this.timers) clearInterval(timer);
    if (this.watcher) { this.timers = [setInterval(() => this.send('ping'), PING_EVERY)]; this.timers[0].unref?.(); return; }
    this.timers = [setInterval(() => this.send('ping'), PING_EVERY)];
    if (this.role === 'host') this.timers.push(setInterval(() => this.sendJson({ type: 'status' }), STATUS_EVERY));
    for (const timer of this.timers) timer.unref?.();
  }

  send(text) {
    if (this.ws?.readyState === 1) this.ws.send(text);
  }

  sendJson(value) { this.send(JSON.stringify(value)); }

  // The local port the game connects to. Lines go to it with prepareGame, before each time it starts.
  async attachGame(createBridgeImpl = createBridge) {
    this.bridge = createBridgeImpl({ onLine: line => this.onGameLine(line), onClose: () => this.onGameClosed() });
    return this.bridge.listen();
  }

  // What the game needs as it starts: the rules, its config, and the battle if there is one yet.
  prepareGame() {
    this.bridge.reset?.();
    const rules = this.start ? this.start.rules : this.rules;
    let line = this.features.rules ? formats.rulesLine(rules) : null;
    // the players pick on the game's screen: it gets both parties whole, and is told to ask
    if (this.start?.gamePicks && this.features.picks && rules.preview) line = `${line || 'rules'} pick=1`;
    // the other player may be playing the other game: XD plays by Colosseum's rules where they differ (Colosseum passes over it)
    if (this.features.crossplay) line = `${line || 'rules'} crossplay=1`;
    if (line) this.bridge.send(line);
    // a spectator's game is neither side
    if (this.watcher) this.bridge.send(configLine({ ...this.start, side: WATCHING }));
    else this.bridge.send(this.start ? configLine(this.start) : configLine({ side: 0, rules: this.rules, code: this.code }));
    if (this.start) for (const each of startLines(this.start, this.dressing?.game === this.game ? this.dressing.lines : [])) this.bridge.send(each);
    this.running = this.start ? this.game : 0;
    // the other game's turns that came before this one started
    for (const line of this.pending) this.bridge.send(line);
    this.pending = [];
  }

  // Whether to start the game again, once it has closed: for a host whose game waited in the stadium, once the
  // battle starts; for a set, once its next game starts (after both players pick, with team preview). Prepares it.
  again() {
    const next = () => {
      if (this.start && this.game !== this.running && !this.ended) { this.restart = false; return true; }
      return null;
    };
    // with the players' looks made (or given up on)
    const go = ready => ready ? this.dressed().then(() => { this.prepareGame(); return true; }) : false;
    const ready = next();
    // nothing to wait for: the room is over, or the game that ran wasn't one to start again
    if (ready || this.over || this.closing || (this.running !== null && !this.restart && !this.ended)) return Promise.resolve(go(ready));
    return new Promise(resolve => {
      const check = () => {
        const ready = next();
        if (ready === null && !this.over && !this.closing) return;
        for (const name of ['start', 'end', 'set', 'end-session']) this.off(name, check);
        resolve(go(ready));
      };
      for (const name of ['start', 'end', 'set', 'end-session']) this.on(name, check);
    });
  }

  // The players' looks for this game's start, being made as soon as it comes.
  startDressing(msg) {
    if (!this.dress) return;
    const dressing = { game: msg.game || 1, lines: [], folders: [] };
    let making;
    try { making = Promise.resolve(this.dress(msg)); } catch (error) { making = Promise.reject(error); }
    dressing.ready = making.then(made => {
      dressing.lines = Array.isArray(made?.lines) ? made.lines : [];
      dressing.folders = Array.isArray(made?.folders) ? made.folders : [];
    }, () => {});
    this.dressing = dressing;
  }

  dressed() {
    const dressing = this.dressing;
    if (!dressing || dressing.game !== this.game) return Promise.resolve();
    return new Promise(resolve => {
      const timer = this.later(resolve, DRESS_WAIT);
      dressing.ready.then(() => { clearTimeout(timer); resolve(); });
    });
  }

  // The folders of the players' looks' HD images, for the game about to start.
  get looks() { return this.dressing?.game === this.game ? this.dressing.folders : []; }

  // This player's picks for the game: slots of their party, in order.
  pick(order) {
    if (!this.preview) return;
    this.sendJson({ type: 'pick', order });
    this.preview = { ...this.preview, picked: order };
  }

  onGameLine(line) {
    const [word, value] = line.split(' ');
    // a spectator's game only says how the battle ended, and to nobody but this launcher
    if (this.watcher) {
      if (word === 'desync') this.finish({ reason: 'desync' }, true);
      else if (word === 'end') {
        const winner = Number(value);
        this.finish({ reason: 'over', winner: Number.isInteger(winner) && winner >= 0 ? winner : null }, (this.bestOf() === 1 || this.over) && !this.ahead.length);
        this.nextWatched();
      }
      return;
    }
    if (word === 'restart') this.restart = true;
    // how the battle is ending: the other player's game stopped choosing, or the battle's time ran out
    else if (word === 'stalled') this.stalled = true;
    else if (word === 'timeup') this.timeUp = true;
    else if (word === 'act' || word === 'irekae' || word === 'pick') {
      this.outbox.push(line);
      this.emit('record', 'line', this.game, this.side, line);
      this.sendJson({ type: 'game', game: this.game, seq: this.outbox.length, line });
    } else if (word === 'desync') this.finish({ reason: 'desync' }, true);
    else if (word === 'end') {
      const winner = Number(value);
      this.sendJson({ type: 'result', winner });
      this.finish({ reason: 'over', winner: Number.isInteger(winner) && winner >= 0 ? winner : null,
        ...(this.stalled ? { stalled: true } : {}), ...(this.timeUp ? { timeUp: true } : {}) }, this.bestOf() === 1 || Boolean(this.peerGone));
    }
  }

  bestOf() { return (this.start || this.preview)?.bestOf || 1; }

  onGameClosed() {
    // to start again for the battle, or for a set's next game (or a game from before it, still showing its end): playBattle
    // asks again()
    if (this.restart || this.running !== (this.start ? this.game : 0) || (this.ended && !this.over)) return;
    if (!this.ended) this.finish({ reason: 'closed' }, true);
  }

  // A game of the set begins: its messages are numbered afresh.
  newGame(msg) {
    this.game = msg.game || 1;
    this.outbox = [];
    this.received = 0;
    this.pending = [];
    this.ended = false;
    this.peerFinished = false;
    this.peerGone = false;
    this.stalled = false;
    this.timeUp = false;
    this.heard = [0, 0];
  }

  onMessage(ws, data) {
    if (ws !== this.ws || typeof data !== 'string' || data === 'pong') return;
    let msg;
    try { msg = JSON.parse(data); } catch (_) { return; }
    if (this.watcher) return this.onWatched(msg);
    if (msg.type === 'room') { this.code = msg.code; this.key = msg.key; this.emit('room', msg.code); }
    else if (msg.type === 'preview') this.onPreview(msg);
    else if (msg.type === 'start') this.onStart(msg);
    else if (msg.type === 'refused') this.emit('refused', msg.reason, Array.isArray(msg.problems) ? msg.problems.map(String) : null);
    else if (msg.type === 'game') this.onGame(msg);
    else if (msg.type === 'peer-lost') { this.bridge?.send('lost'); this.emit('peer', 'lost'); }
    else if (msg.type === 'peer-back') this.onPeerBack();
    else if (msg.type === 'resumed') this.onResumed();
    else if (msg.type === 'finished') this.peerFinished = true;
    else if (msg.type === 'left') this.onLeft();
    else if (msg.type === 'set') this.onSet(msg);
    else if (msg.type === 'watchers' && Number.isInteger(msg.count)) this.emit('watchers', msg.count);
  }

  // What a spectator's room sends.
  onWatched(msg) {
    const side = msg.side === 0 || msg.side === 1 ? msg.side : null;
    if (msg.type === 'watching') this.emit('watching', msg);
    else if (msg.type === 'start') this.onStart(msg);
    else if (msg.type === 'refused') this.emit('refused', msg.reason, null);
    else if (msg.type === 'game') this.onWatchedGame(msg, side);
    else if (msg.type === 'peer-lost' || msg.type === 'peer-back') this.emit('peer', msg.type === 'peer-lost' ? 'lost' : 'back', side);
    else if (msg.type === 'left') {
      // the game plays what it has of the battle first, and ends it where that ends (games of the set after the one it
      // plays go unseen)
      this.ahead = [];
      this.setEnd = null;
      this.bridge?.send('left');
      this.finish({ reason: 'left', side }, true);
    } else if (msg.type === 'set') {
      // said once the game has played the set's last game, which it may be well behind
      if (this.ended && !this.ahead.length) this.onSet(msg);
      else { this.over = true; this.setEnd = msg; }
    } else if (msg.type === 'over') this.roomOver = true;
  }

  // A player's game message, each once and in order: the room sends them all again after a reconnection. One for a game
  // of the set after the one the game plays waits with that game's start.
  onWatchedGame(msg, side) {
    if (side === null || !Number.isInteger(msg.seq) || typeof msg.line !== 'string') return;
    const entry = msg.game === this.game ? this : this.ahead.find(each => each.start.game === msg.game);
    if (!entry || msg.seq !== entry.heard[side] + 1) return;
    entry.heard[side] = msg.seq;
    this.emit('record', 'line', entry === this ? this.game : entry.start.game || 1, side, msg.line);
    const line = `from ${side} ${msg.line}`;
    if (entry !== this) entry.lines.push(line);
    else if (this.running !== this.game) this.pending.push(line);
    else this.bridge?.send(line);
  }

  // A spectator's game has seen its game's end: the set's next game is the one to play, with the lines it has so far
  // (playBattle starts it once this one closes), or the set's end is said.
  nextWatched() {
    const next = this.ahead.shift();
    if (!next) {
      if (this.setEnd) { const set = this.setEnd; this.setEnd = null; this.onSet(set); }
      return;
    }
    this.onStart(next.start);
    this.pending.push(...next.lines);
    this.heard = next.heard;
  }

  // A host's game waiting in the stadium closes when the challenger comes: it starts again for the battle.
  closeWaiting() {
    if (this.role !== 'host' || this.running !== 0 || this.restart) return false;
    this.restart = true;
    this.bridge?.send('close');
    return true;
  }

  onPreview(msg) {
    if (this.watcher) return;
    // sent again after a reconnection: this game's picks are made already
    if (this.preview && this.preview.game === msg.game) return;
    if ((msg.game || 1) <= this.game && this.start) return;
    this.side = msg.side;
    this.key = msg.key;
    this.preview = { ...msg, picked: null };
    if (this.features.rules) this.closeWaiting();
    this.emit('preview', msg);
  }

  onStart(msg) {
    if (this.start && (msg.game || 1) === this.game) return;   // sent again after a reconnection
    if (this.watcher && this.start) {
      if ((msg.game || 1) < this.game || this.ahead.some(each => each.start.game === msg.game)) return;
      // a spectator's game still playing an earlier game of the set: this one waits for it
      if (!this.ended) { this.emit('record', 'start', msg); this.ahead.push({ start: msg, lines: [], heard: [0, 0] }); return; }
    }
    this.emit('record', 'start', msg);
    this.newGame(msg);
    this.start = msg;
    this.startDressing(msg);
    this.preview = null;
    this.side = this.watcher ? null : msg.side;
    this.key = msg.key;
    this.emit('start', msg);
    // the game waiting in the stadium goes, to start again for the battle (one from before rules hears of the
    // battle, and says restart)
    if (this.role === 'host' && this.running === 0 && this.bridge && !this.restart) {
      if (this.features.rules) this.closeWaiting();
      else for (const line of startLines(msg)) this.bridge.send(line);
    }
  }

  onSet(msg) {
    this.over = true;
    this.emit('set', { wins: Array.isArray(msg.wins) ? msg.wins : [0, 0], reason: msg.reason || null });
  }

  onGame(msg) {
    if (Number.isInteger(msg.game) && msg.game !== this.game) return;
    // the other side is back and says what it last had: send it the rest
    if (Number.isInteger(msg.resume)) {
      for (let seq = msg.resume + 1; seq <= this.outbox.length; seq++) this.sendJson({ type: 'game', game: this.game, seq, line: this.outbox[seq - 1] });
      return;
    }
    if (!Number.isInteger(msg.seq) || msg.seq !== this.received + 1 || typeof msg.line !== 'string') return;
    this.received = msg.seq;
    this.emit('record', 'line', this.game, 1 - this.side, msg.line);
    // this game's process hasn't started yet: its turns wait for it
    if (this.running !== this.game) this.pending.push(msg.line);
    else this.bridge?.send(msg.line);
  }

  onPeerBack() {
    this.bridge?.send('back');
    this.emit('peer', 'back');
    this.sendJson({ type: 'game', game: this.game, resume: this.received });
  }

  onResumed() {
    this.sendJson({ type: 'game', game: this.game, resume: this.received });
    // picks made while away
    if (this.preview?.picked) this.sendJson({ type: 'pick', order: this.preview.picked });
  }

  onLeft() {
    if (this.over) return;
    // its game saw the end first and closed: this one gets there by itself, and says how it ended
    if (this.peerFinished && !this.ended) { this.peerGone = true; return; }
    this.bridge?.send('left');
    this.finish({ reason: 'left' }, true);
  }

  // Inside a battle or a set, a dropped connection comes back in.
  inRoom() { return Boolean(this.start || this.preview) && !this.over; }

  async onClose(ws, event) {
    if (ws !== this.ws || this.closing) return;
    this.ws = null;
    if (this.watcher) return this.onWatchClosed(event);
    if (!this.inRoom()) {
      if (event?.code === 4409 || this.over) return;
      this.emit('dropped');
      if (this.start === null && this.preview === null && this.role === 'host') this.finish({ reason: 'dropped' }, true);
      return;
    }
    // the battle goes on: back in with this player's key
    const url = this.role === 'host'
      ? `${socketUrl(this.url)}/v1/rooms/new?code=${this.code}&key=${this.key}`
      : `${socketUrl(this.url)}/v1/rooms/${this.code}/join?key=${this.key}`;
    const until = Date.now() + RECONNECT_FOR;
    while (!this.over && !this.closing && Date.now() < until) {
      try { await this.connect(url); return; }
      catch (_) { await new Promise(resolve => this.later(resolve, RECONNECT_EVERY)); }
    }
    if (!this.over) { this.bridge?.send('left'); this.finish({ reason: 'dropped' }, true); }
  }

  // A spectator's connection closed. Refused, or the room closed (its game has every line there is, and plays on to
  // the battle's end); else it drops, and comes back in, where the room sends the battle again from its start.
  async onWatchClosed(event) {
    if (event?.code === 4409) return;
    if (event?.code === 4404 || this.roomOver || this.over) {
      // nothing to watch: the room closed before its battle began
      if (!this.start) return this.finish({ reason: 'room-closed' }, true);
      // no game comes after the one there is, which plays on (playBattle asks again() once it closes)
      this.over = true;
      this.emit('end-session');
      return;
    }
    const until = Date.now() + RECONNECT_FOR;
    while (!this.over && !this.closing && Date.now() < until) {
      try {
        await this.connect(`${socketUrl(this.url)}/v1/rooms/${this.code}/watch`);
        this.ws.send(JSON.stringify(this.hello));
        return;
      } catch (_) { await new Promise(resolve => this.later(resolve, RECONNECT_EVERY)); }
    }
    if (!this.over) { this.bridge?.send('left'); this.finish({ reason: 'dropped' }, true); }
  }

  // A game's end; `last` when no game comes after it.
  finish(result, last = false) {
    if (last) this.over = true;
    if (this.ended && !last) return;
    if (this.ended && last && result.reason === 'over') return;
    const first = !this.ended;
    this.ended = true;
    if (first || last) this.emit('end', result);
  }

  // Everything goes: the room, and the port the game was using.
  close() {
    this.closing = true;
    for (const timer of this.timers) clearInterval(timer);
    this.timers = [];
    try { this.ws?.close(1000, 'Done'); } catch (_) {}
    this.ws = null;
    this.bridge?.close();
    this.bridge = null;
    this.emit('end-session');
  }
}

module.exports = { PROTOCOL, STAGES, WATCHING, openSocket, socketUrl, parseRoomCode, formatRoomCode, buildId, crossBuildId, isCrossBuild, battleOf, serverUrl, listRooms, lookup, configLine, startLines, createBridge, Session };
