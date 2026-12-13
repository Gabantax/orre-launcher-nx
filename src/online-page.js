// Online: the player's parties, the room list, and making or joining a room. The rooms and the
// game itself are the main process's (src/online.js); this page shows them and asks.
(() => {
  const $ = id => document.getElementById(id);
  const PARTY_SIZE = 6, MAX_PARTIES = 32, STORY = 'story', NO_ROOMS = 'No rooms are open. Create one and wait for a challenger.';
  const NO_COOP_ROOMS = 'No public co-op rooms are open right now. Host your story with "Show in public lobby" checked to list yours.';
  const REFRESH_REST = 3000; // ms before Refresh works again: the server's list is this old at best
  const message = error => String(error?.message || error).replace(/^Error invoking remote method '[^']+': (Error: )?/, '');

  let state = null, setup = null, rooms = null, coopRooms = null, coopActive = null, coopGame = null, coopBuild = null, loaded = false, customOpen = false, picking = [], pickTimer = null;
  const builder = () => window.coloTeamBuilder;
  const F = window.coloFormats;
  const V = window.coloOnlineVersions;

  // The sprites and names come with the team builder's Pokédex, read from the disc once.
  function loadSpecies() {
    builder().load().then(() => { loaded = Boolean(builder().data()); if (setup) render(); if (rooms) renderRooms(); });
  }

  function sprite(id, size) {
    const image = builder().sprite(id, size);
    image.title = builder().speciesName(id);
    return image;
  }

  function save() {
    window.colo.onlineSave(setup).then(next => { state = next; render(); }).catch(error => showResult(message(error)));
  }

  // --- Battle music: the song this player's game plays in their online battles, each game's own choice from its disc's
  // songs (the Jukebox's). The game's own music unless they choose one; the other player hears their own.
  let songs = { game: null, list: [], loading: false };
  function renderMusic() {
    const select = $('online-music'), game = state.gameId;
    if (songs.game !== game && !songs.loading) {
      songs = { game, list: [], loading: true };
      // no disc to read (yet): only the game's own, until the page shows another game
      const done = list => { songs = { game, list: Array.isArray(list) ? list : [], loading: false }; if (state) renderMusic(); };
      window.colo.onlineMusicSongs().then(done, () => done([]));
    }
    if (select.dataset.game !== game || select.dataset.count !== String(songs.list.length)) fillMusic();
    const chosen = setup.music?.[game] || 0;
    // a song the disc's list doesn't have (another disc's): kept, by its number
    if (chosen && !select.querySelector(`option[value="${chosen}"]`)) select.append(new Option(`Sound ${chosen}`, String(chosen)));
    select.value = String(chosen);
    select.disabled = !state.musicSupported;
    select.title = state.musicSupported ? '' : 'Update the game from the Play page to choose your battle music.';
  }
  function fillMusic() {
    const select = $('online-music');
    select.dataset.game = songs.game || '';
    select.dataset.count = String(songs.list.length);
    select.replaceChildren(new Option("The game's own", '0'), ...songs.list.map(song => new Option(song.name, String(song.sound))));
  }

  // --- Parties
  // How many each the chosen party can take: a Story party can be short of six.
  function partyCount() {
    return setup.selected === STORY ? state.story.members.length : PARTY_SIZE;
  }

  // The save's own party, first and set apart: chosen like the others, never edited here.
  function storyCard() {
    const story = state.story;
    const count = story.members.length;
    const card = Object.assign(document.createElement('div'), { className: 'party-card story-card' });
    card.setAttribute('role', 'radio');
    card.setAttribute('aria-checked', String(setup.selected === STORY));
    const usable = story.supported && !story.error && count >= 3;
    card.setAttribute('aria-disabled', String(!usable));
    card.tabIndex = usable ? 0 : -1;
    const name = Object.assign(document.createElement('strong'), { textContent: 'Story party' });
    const badge = Object.assign(document.createElement('span'), { className: 'story-badge', textContent: 'From your save' });
    const team = Object.assign(document.createElement('div'), { className: 'party-card-team story-team' });
    team.append(...story.members.map(member => {
      const slot = Object.assign(document.createElement('span'), { className: `story-member${member.shiny ? ' shiny' : ''}` });
      const species = builder().speciesName(member.species);
      slot.title = `${member.nickname || species || 'Pokémon'}${species && member.nickname !== species.toUpperCase() ? ` (${species})` : ''}, Lv ${member.level} in your save${member.shiny ? ', shiny' : ''}`;
      slot.append(sprite(member.species, 36), Object.assign(document.createElement('small'), { textContent: `Lv${member.level}` }));
      return slot;
    }));
    for (let i = count; i < PARTY_SIZE; i++) team.append(Object.assign(document.createElement('span'), { textContent: '–' }));
    card.append(name, badge, team);
    const note = !story.supported ? 'Update the game from the Play page to battle with your Story party.'
      : story.error ? `Your save can't be read: ${story.error}`
      : !count && !story.leftOut && !story.packsLeftOut ? 'Play and save the game, and the party you travel with shows here.'
      : count < 3 ? `${count} Pokémon can battle: you need at least 3.`
      : `${story.trainer ? `${story.trainer}'s team, ` : ''}with their moves, natures and held items, at the room's level.`;
    const detail = Object.assign(document.createElement('small'), { className: usable ? 'story-note' : '', textContent: note });
    card.append(detail);
    if (story.leftOut)
      card.append(Object.assign(document.createElement('small'), { className: 'story-note', textContent: `${story.leftOut === 1 ? 'A Shadow Pokémon stays' : `${story.leftOut} Shadow Pokémon stay`} home until purified.` }));
    if (story.packsLeftOut)
      card.append(Object.assign(document.createElement('small'), { className: 'story-note', textContent: `${story.packsLeftOut === 1 ? 'A Pokémon from a Pokémon pack stays' : `${story.packsLeftOut} Pokémon from Pokémon packs stay`} home: the other player's game doesn't have them.` }));
    if (setup.crossplay && story.crossLeftOut?.length)
      card.append(Object.assign(document.createElement('small'), { className: 'story-note', textContent: `In a room for both games, these stay home: ${story.crossLeftOut.join(' ')}` }));
    if (count && setup.parties.length < MAX_PARTIES) {
      const copy = Object.assign(document.createElement('button'), { type: 'button', className: 'text-button story-copy', textContent: 'Copy to a new party' });
      copy.title = 'Start a party of your own from these Pokémon, to change their moves, items and spreads';
      copy.addEventListener('click', event => { event.stopPropagation(); copyStory(); });
      card.append(copy);
    }
    if (!usable) return card;
    // with a Generation 4 Pokémon, it battles under Diamond and Pearl rules at least, as a Generation 4 party does; with a
    // Generation 5 or 6 one, under X and Y's
    const choose = () => {
      const generation = storyGeneration(), rules = generation >= 5 ? 6 : generation >= 4 ? 4 : 0;
      setup.selected = STORY;
      if (setup.battleRules < rules) setup.battleRules = rules;
      save();
    };
    card.addEventListener('click', choose);
    card.addEventListener('keydown', event => { if (event.target === card && (event.key === ' ' || event.key === 'Enter')) { event.preventDefault(); choose(); } });
    return card;
  }

  // A party's line under its Pokémon: what they hold, or how far from ready it is.
  function partySummary(party) {
    const missing = PARTY_SIZE - party.members.length;
    if (missing) return { text: `${missing} more to battle with this party`, warn: true };
    const custom = party.sets.filter(set => set.moves.length || set.item || set.evs.some(Boolean)).length;
    return { text: custom ? `${custom === PARTY_SIZE ? 'All six' : `${custom} of 6`} with sets of their own` : 'Level-up moves, no items', warn: false };
  }

  function setTitle(set) {
    const data = builder().data(), name = set.nickname || builder().speciesName(set.species);
    if (!data) return name;
    const later = Object.values(data.generations || {}), allMoves = [...data.moves, ...later.flatMap(each => each.moves || [])];
    const item = [...data.items, ...later.flatMap(each => each.items || [])].find(each => each.id === set.item)?.name, moves = set.moves.map(id => allMoves.find(move => move.id === id)?.name).filter(Boolean);
    return `${name}${item ? ` @ ${item}` : ''}\n${moves.length ? moves.join(' · ') : 'Level-up moves'}`;
  }

  function renderParties() {
    $('party-empty').hidden = setup.parties.length > 0;
    $('party-new').disabled = setup.parties.length >= MAX_PARTIES;
    $('party-list').replaceChildren(storyCard(), ...setup.parties.map(party => {
      const missing = PARTY_SIZE - party.members.length;
      const card = document.createElement('div');
      card.className = 'party-card';
      card.setAttribute('role', 'radio');
      card.setAttribute('aria-checked', String(party.id === setup.selected));
      card.setAttribute('aria-disabled', String(missing > 0));
      card.tabIndex = missing ? -1 : 0;
      const name = Object.assign(document.createElement('strong'), { textContent: party.name });
      // a Generation 4 party says so: it battles only in rooms on Platinum's rules
      if (party.generation >= 4) name.prepend(Object.assign(document.createElement('span'), { className: 'party-generation', textContent: `Gen ${party.generation}`,
        title: party.generation >= 6 ? 'A Generation 6 party: it battles only under X and Y battle rules' : 'A Generation 4 party: it battles only under Diamond and Pearl or X and Y battle rules' }));
      const edit = Object.assign(document.createElement('button'), { className: 'party-card-edit', type: 'button', textContent: 'Edit' });
      edit.addEventListener('click', event => { event.stopPropagation(); openEditor(party); });
      const team = Object.assign(document.createElement('div'), { className: 'party-card-team' });
      team.append(...party.sets.map(set => {
        const image = sprite(set.species, 36);
        image.title = setTitle(set);
        return image;
      }));
      for (let i = party.members.length; i < PARTY_SIZE; i++) team.append(Object.assign(document.createElement('span'), { textContent: '–' }));
      const summary = partySummary(party);
      card.append(name, edit, team, Object.assign(document.createElement('small'), { className: summary.warn ? '' : 'party-summary', textContent: summary.text }));
      if (missing) return card;
      // a Generation 4 party battles under Platinum's rules or X and Y's, a Generation 6 party X and Y's: choosing one
      // chooses them for the room too
      const choose = () => {
        setup.selected = party.id;
        const rules = party.generation >= 6 ? 6 : party.generation >= 4 && setup.battleRules < 4 ? 4 : setup.battleRules;
        if (rules !== setup.battleRules) changeBattleRules(rules);
        save();
      };
      card.addEventListener('click', choose);
      card.addEventListener('keydown', event => { if (event.target === card && (event.key === ' ' || event.key === 'Enter')) { event.preventDefault(); choose(); } });
      return card;
    }));
  }

  function keepParty(party) {
    const saved = { id: party.id || `party-${Date.now().toString(36)}`, name: party.name, generation: party.generation, members: party.members, sets: party.sets };
    const at = setup.parties.findIndex(item => item.id === saved.id);
    if (at >= 0) setup.parties[at] = saved;
    else setup.parties.push(saved);
    // a first party ready to battle with is the one chosen
    if (!setup.selected && saved.members.length === PARTY_SIZE) setup.selected = saved.id;
    save();
  }

  // A new party is of the generation whose rules the Online page has chosen (the Story party's copy is its own).
  function openEditor(party, from = null, name = null, fromGeneration = 3) {
    const generation = party?.generation || (from ? fromGeneration : setup.battleRules >= 6 ? 6 : setup.battleRules >= 4 ? 4 : 3);
    builder().open(party, { name: name || `Party ${setup.parties.length + 1}`, level: setup.level, battleRules: setup.battleRules, generation, from, done: keepParty,
      gen6Moves: F.chosenMechanics(currentRules()).includes('moves'),
      remove: () => { setup.parties = setup.parties.filter(item => item.id !== party.id); save(); } });
  }

  // The Story party's Pokémon as sets of the player's own, to change as they like.
  // The Story party's generation: the latest of its Pokémon's, their moves' and their held items'.
  const storyGeneration = () => Math.max(3, ...state.story.members.flatMap(({ species, set }) =>
    [window.coloTeamSets.speciesGeneration(species), window.coloTeamSets.itemGeneration(set?.item), ...(set?.moves || []).map(window.coloTeamSets.moveGeneration)]));

  async function copyStory() {
    await builder().load();
    const data = builder().data(), T = window.coloTeamSets;
    const raw = state.story.members.slice(0, PARTY_SIZE);
    const generation = Math.max(3, ...raw.map(({ set }) => Math.max(T.speciesGeneration(set.species), T.itemGeneration(set.item), ...set.moves.map(T.moveGeneration))));
    const table = generation >= 4 ? data?.generations?.[generation]?.species : data?.species;
    const sets = raw.map(({ set }) => {
      const ratio = table?.[set.species]?.gender ?? data?.species?.[set.species]?.gender ?? T.GENDER.none, name = builder().speciesName(set.species);
      const nickname = set.nickname && set.nickname.toLowerCase() !== name.toLowerCase() ? set.nickname : '';
      const gender = T.genders(ratio).length === 2 ? (set.genderByte < ratio ? 'F' : 'M') : '';
      return T.normalizeSet({ ...set, nickname, gender }, set.species, generation);
    });
    openEditor(null, sets, state.story.trainer ? `${state.story.trainer}'s team` : 'Story team', generation);
  }

  // --- Rooms
  function showResult(text) {
    $('online-result').textContent = text || '';
    $('online-result').hidden = !text;
  }

  // A room's rules as one line: Casual's level and size, a format's name, or what a host changed of it.
  const rulesText = rules => F.describe(rules || {}).summary;
  const gamesText = bestOf => bestOf > 1 ? ` · Best of ${bestOf}` : '';

  // --- What the party can play
  // The chosen party as the rules look at it: its species, and each member's item, ability and moves.
  // A set as the room sees it (src/story-party.js wireMember), for the rules to check: what the page doesn't know (the
  // personality, PP Ups) as nothing the rules ask about.
  const wireOf = set => [set.species, 0, 0, set.ball ?? 4, set.ability, set.item, set.friendship ?? 255,
    ...[0, 1, 2, 3].flatMap(i => [set.moves[i] || 0, 0]), ...(set.ivs || Array(6).fill(31)), ...(set.evs || Array(6).fill(0)), '-'];
  function chosenParty() {
    if (setup.selected === STORY) {
      const members = state.story.members.slice(0, PARTY_SIZE);
      return { party: members.map(member => member.species), members: members.map(({ set }) => wireOf(set)) };
    }
    const party = setup.parties.find(item => item.id === setup.selected);
    if (!party) return { party: [], members: [] };
    return { party: party.members, members: party.sets.map(wireOf) };
  }

  function names() {
    const data = builder().data();
    // the later generations' too (generation 6's has the fifth's and sixth's moves and items)
    const later = Object.values(data?.generations || {});
    const moves = [...later.flatMap(each => each.moves || []), ...(data?.moves || [])];
    const items = [...(data?.items || []), ...later.flatMap(each => each.items || [])];
    return { species: id => builder().speciesName(id) || undefined, item: id => items.find(item => item.id === id)?.name,
      move: id => moves.find(move => move.id === id)?.name };
  }

  // Why the chosen party can't play by these rules: [text]. A Generation 4 party battles only under Platinum's.
  function partyProblems(rules) {
    const own = setup.selected === STORY ? null : setup.parties.find(item => item.id === setup.selected);
    if (own?.generation >= 6 && rules.battleRules < 6) return [`${own.name} is a Generation 6 party, which battles only under X and Y battle rules.`];
    if (own?.generation >= 4 && rules.battleRules < 4) return [`${own.name} is a Generation 4 party, which battles only under Diamond and Pearl or X and Y battle rules.`];
    const { party, members } = chosenParty();
    return F.problems(rules, party, members, names());
  }

  // --- Formats: a room's format, and a host's changes to it. A game from before timers plays without them, as the
  // main process makes its room.
  const chosenRules = () => setup.format === 'casual'
    ? F.normalize({ format: 'casual', level: setup.level, size: setup.size, turnTime: setup.turnTime, battleTime: setup.battleTime, battleRules: setup.battleRules, fairy: setup.fairy === true, mechanics: setup.mechanics })
    : F.normalize({ ...(setup.custom[setup.format] || {}), format: setup.format, battleRules: setup.battleRules, fairy: setup.fairy === true, mechanics: setup.mechanics });
  const currentRules = () => {
    const rules = state.timersSupported ? chosenRules() : F.withoutTimers(chosenRules());
    return state.pickTimeSupported ? rules : F.usualPickTime(rules);
  };

  // New battle rules: their own mechanics (none changed), and Gen 6 types as X and Y's have them (on with them, off
  // leaving them)
  function changeBattleRules(rules) {
    const before = setup.battleRules || 3;
    setup.battleRules = rules;
    setup.mechanics = {};
    if (rules >= 6 && before < 6) setup.fairy = Boolean(state.fairySupported);
    else if (rules < 6 && before >= 6) setup.fairy = false;
  }

  // Customize rules: Gen 6 types (their own row, first), then the room's other mechanics (src/mechanics.js), each on
  // as its rules have it with the host's changes on top. A mechanic of the generation 4 engine isn't listed under
  // Colosseum's rules.
  function renderMechanics(rules) {
    const M = window.coloMechanics, chosen = new Set(F.chosenMechanics(rules));
    const panel = $('online-mechanics');
    panel.hidden = !state.mechanicsSupported && !state.fairySupported;
    $('online-mechanics-list').hidden = !state.mechanicsSupported;
    const rows = M.MECHANICS.filter(each => each.id !== 'gen6Types' && !(each.engine && rules.battleRules < 4)).map(each => {
      const label = document.createElement('label'), input = document.createElement('input'), text = document.createElement('span');
      const note = document.createElement('small');
      input.type = 'checkbox';
      input.dataset.mechanic = each.id;
      input.checked = chosen.has(each.id);
      input.disabled = Boolean(state.ready) || Boolean(state.battle);
      input.addEventListener('change', changeMechanics);
      note.textContent = each.note;
      text.append(document.createTextNode(`${each.name} (Gen ${each.generation})`), note);
      label.append(input, text);
      return label;
    });
    $('online-mechanics-list').replaceChildren(...rows);
    const changed = Object.keys(rules.mechanics || {}).length + (Boolean(rules.fairy) !== (rules.battleRules >= 6) ? 1 : 0);
    $('online-mechanics-changed').textContent = changed ? `${changed} changed from the rules` : 'As the rules have them';
  }
  function changeMechanics() {
    const M = window.coloMechanics, rules = setup.battleRules || 3;
    const chosen = [...$('online-mechanics-list').querySelectorAll('input[data-mechanic]')].filter(input => input.checked).map(input => input.dataset.mechanic);
    const changes = M.changesFrom(rules, chosen);
    delete changes.gen6Types;
    setup.mechanics = changes;
    save();
  }

  // A change to the chosen format: what differs from its own settings is kept.
  function changeRule(key, value) {
    const rules = F.normalize({ ...chosenRules(), [key]: value });
    setup.custom[setup.format] = Object.fromEntries(F.changes(rules).map(name => [name, rules[name]]));
    save();
  }

  const CUSTOM_SELECTS = [
    ['level', 'Level', () => [[50, 'Level 50'], [100, 'Level 100']]],
    ['battle', 'Battle', () => [['single', 'Single battles'], ['double', 'Double battles']]],
    ['size', 'Pokémon each', rules => F.SIZES[rules.battle].map(size => [size, rules.preview ? `Bring 6, pick ${size}` : `${size} each`])],
    ['pool', 'Pokémon', () => [['restricted', 'No box legendaries or mythical'], ['legends', 'No legendaries or mythical'], ['ou', 'No Ubers (Smogon)'], ['any', 'All Pokémon']]],
    ['sleep', 'Sleep clause', () => [['stadium', 'On (Rest counts)'], ['smogon', 'Smogon\'s (Rest doesn\'t count)'], ['off', 'Off']]]
  ];
  const CUSTOM_CHECKS = [
    ['preview', 'Team preview', 'See both parties and pick before each game'],
    ['speciesClause', 'Species clause', 'One of each Pokémon'],
    ['itemClause', 'Item clause', 'One of each held item'],
    ['soulDew', 'Soul Dew allowed', ''],
    ['freeze', 'Freeze clause', 'Only one of a side frozen at once'],
    ['selfKO', 'Self-KO clause', 'Selfdestruct or Explosion loses a tie'],
    ['lastMon', 'No Perish Song or Destiny Bond from a last Pokémon', ''],
    ['hideHp', 'Opponent\'s HP as a bar only', 'No exact HP for the other player\'s Pokémon'],
    ['ohko', 'No one-hit KO moves', 'Fissure, Guillotine, Horn Drill, Sheer Cold'],
    ['evasion', 'No evasion moves or items', 'Double Team, Minimize, BrightPowder, Lax Incense'],
    ['smogonBans', 'Smogon\'s other OU bans', 'Sand Veil, Soundproof, Quick Claw, Assist, Swagger, and Baton Pass and trapping rules'],
    ['legal', 'Only legal Pokémon', 'Each move one the Pokémon could learn, and its moves ones it could have together (as Pokémon Showdown checks them), a held item a Pokémon can hold, and EVs and IVs in range']
  ];

  function renderCustom(rules) {
    const box = $('online-custom');
    const rows = CUSTOM_SELECTS.map(([key, label, options]) => {
      const field = Object.assign(document.createElement('label'), { className: 'online-field' });
      const select = document.createElement('select');
      for (const [value, text] of options(rules)) select.append(Object.assign(document.createElement('option'), { value: String(value), textContent: text }));
      select.value = String(rules[key]);
      select.addEventListener('change', () => changeRule(key, typeof rules[key] === 'number' ? Number(select.value) : select.value));
      field.append(Object.assign(document.createElement('span'), { textContent: label }), select);
      return field;
    });
    const checks = CUSTOM_CHECKS.map(([key, label, hint]) => {
      const row = Object.assign(document.createElement('label'), { className: 'online-check', title: hint });
      const input = Object.assign(document.createElement('input'), { type: 'checkbox', checked: Boolean(rules[key]) });
      input.addEventListener('change', () => changeRule(key, input.checked));
      row.append(input, Object.assign(document.createElement('span'), { textContent: label }));
      return row;
    });
    const reset = Object.assign(document.createElement('button'), { type: 'button', className: 'text-button', textContent: `Back to ${F.FORMATS[rules.format].name}` });
    reset.disabled = !F.changes(rules).length;
    reset.addEventListener('click', () => { delete setup.custom[setup.format]; save(); });
    box.replaceChildren(...rows, Object.assign(document.createElement('div'), { className: 'online-custom-checks' }), reset);
    box.querySelector('.online-custom-checks').append(...checks);
  }

  // The timers, for any format: Casual's are its own, as its level and size are; a format's are a change to it.
  const TIMER_FIELDS = [['online-turn-time', 'turnTime', F.TURN_TIMES, value => `${value} seconds`],
    ['online-battle-time', 'battleTime', F.BATTLE_TIMES, value => `${value} minutes`],
    ['online-choose-time', 'pickTime', F.PICK_TIMES, value => `${value} seconds`]];
  function renderTimers(rules) {
    for (const [id, key, values, text] of TIMER_FIELDS) {
      const select = $(id);
      // a value set some other way (a saved one from the room list's choices) shows too
      const choices = [...new Set([...values, rules[key]])].sort((a, b) => a - b);
      select.replaceChildren(...choices.map(value => Object.assign(document.createElement('option'), { value: String(value), textContent: value ? text(value) : 'Off' })));
      select.value = String(rules[key]);
      select.disabled = !state.timersSupported;
      select.closest('.online-field').title = state.timersSupported ? '' : 'Update the game from the Play page for turn and battle timers.';
      // the time to choose: only with team preview (each player then has that long to pick, or the first of their party go)
      if (key === 'pickTime') {
        select.closest('.online-field').hidden = !rules.preview;
        select.closest('.online-field').title = state.pickTimeSupported ? 'How long each player has to choose their Pokémon with team preview. Off: no limit.'
          : 'Update the game from the Play page to change the time to choose (it is 90 seconds).';
        select.disabled = !state.pickTimeSupported;
      }
    }
  }
  function changeTimer(key, value) {
    if (setup.format === 'casual') { setup[key] = value; save(); }
    else changeRule(key, value);
  }

  function renderFormat() {
    const rules = currentRules(), casual = rules.format === 'casual';
    renderTimers(rules);
    $('online-format').value = setup.format;
    $('online-best-of').value = String(setup.bestOf);
    for (const option of $('online-format').options) option.disabled = option.value !== 'casual' && !state.rulesSupported;
    $('online-format').title = state.rulesSupported ? '' : 'Update the game from the Play page for Orre Colosseum, Hoenn Stadium and Gen 3 OU.';
    for (const field of document.querySelectorAll('.online-casual')) field.hidden = !casual;
    $('online-format-summary').hidden = casual;
    $('online-custom').hidden = casual || !customOpen;
    $('online-customise').setAttribute('aria-expanded', String(customOpen));
    $('online-customise').textContent = customOpen ? 'Done' : 'Customise';
    if (casual) return;
    const described = F.describe(rules);
    $('online-format-name').textContent = described.custom ? `${described.name} (custom)` : described.name;
    $('online-format-rules').textContent = described.custom ? `Changed: ${described.changes.join(', ')}.` : `${F.rulesText(rules).join(', ')}.`;
    if (customOpen) renderCustom(rules);
  }

  // A room whose player has another version: which of you is behind, in a word and in full.
  function versionNote(fit) {
    const note = Object.assign(document.createElement('p'), { className: `online-room-version ${fit.direction || 'other'}` });
    note.append(Object.assign(document.createElement('strong'), { textContent: fit.short.charAt(0).toUpperCase() + fit.short.slice(1) }));
    note.append(` · ${fit.detail}`);
    return note;
  }

  // What a challenger's game needs, for the waiting room's banner.
  function challengers() {
    const mine = state.mine;
    if (mine?.battle) return ` Challengers need a game of battle version ${mine.battle}.`;
    return mine?.version ? ` Challengers need game ${mine.version} and launcher v${mine.launcher}.` : '';
  }

  // This player's versions, to compare with a friend's before they share a code.
  function renderVersions() {
    const mine = state.mine;
    $('online-versions').textContent = mine?.build && mine.battle
      ? `You have game ${mine.version || 'unknown'} (battle version ${mine.battle}) and launcher v${mine.launcher}. Friends can battle you on any game of battle version ${mine.battle}.`
      : mine?.build ? `You have game ${mine.version || 'unknown'} and launcher v${mine.launcher}. A friend joins you with the same versions.`
      : `Launcher v${mine?.launcher || '?'}. Set up the game on the Play page to battle online.`;
  }

  function renderRooms() {
    const busy = Boolean(state.battle) || Boolean(state.ready);
    const badge = $('online-mode-battles-badge');
    if (badge) {
      badge.textContent = rooms.length ? `${rooms.length} ${rooms.length === 1 ? 'room' : 'rooms'}` : '';
      badge.hidden = rooms.length === 0;
    }
    $('online-rooms-empty').textContent = NO_ROOMS;
    $('online-rooms-empty').hidden = rooms.length > 0;
    $('online-rooms').replaceChildren(...rooms.map(room => {
      // Both games play the same battle, so a room takes the same build of the game only.
      // A room for both games takes either game of the same battle version (src/online.js crossBuildId).
      const cross = String(room.build || '').startsWith('cross-');
      const rules = F.normalize(room.rules || {}), waiting = room.status === 'waiting';
      // the same build and launcher protocol, or which side is behind (src/online-versions.js)
      const fit = V.compare(room, state.mine || { build: state.build, crossBuild: state.crossBuild });
      const sameGame = fit.ok;
      const needsGame = rules.format !== 'casual' && !state.rulesSupported;
      const problems = waiting && sameGame && !needsGame ? partyProblems(rules) : [];
      const crossText = cross ? ` · ${String(room.version || '').startsWith('XD ') ? 'XD' : 'Colosseum'}, either game can join` : '';
      const detail = !waiting ? ' · in battle' : !sameGame ? '' : needsGame ? ' · update the game to join'
        : problems.length ? ` · ${rules.size > partyCount() ? 'your party is too short' : 'your party can\'t play this'}` : '';
      const row = Object.assign(document.createElement('div'), { className: 'online-room' });
      row.append(Object.assign(document.createElement('span'), { textContent: room.name }));
      row.append(Object.assign(document.createElement('small'), { textContent: `${rulesText(rules)}${gamesText(room.bestOf || 1)}${crossText}${detail}` }));
      row.title = [F.rulesText(rules).join(', '), fit.detail, ...problems].join('\n');
      if (!fit.ok) row.append(versionNote(fit));
      // a battle under way can be watched, by a game of the same build
      if (!waiting) {
        const watch = Object.assign(document.createElement('button'), { className: 'subtle', type: 'button', textContent: 'Watch' });
        watch.disabled = Boolean(state.battle) || !sameGame || !state.spectateSupported;
        watch.title = !sameGame ? fit.detail : !state.spectateSupported ? 'Update the game from the Play page to watch battles.' : `Watch ${room.name}'s battle`;
        watch.addEventListener('click', () => watchRoom(room.code));
        row.append(watch);
        return row;
      }
      // a room this player's waiting update would let them into: Update to join opens the update window
      if (fit.fix === 'updates' && window.coloUpdateFlow) {
        const update = Object.assign(document.createElement('button'), { className: 'solid', type: 'button', textContent: 'Update to join' });
        update.disabled = busy;
        update.title = fit.detail;
        update.addEventListener('click', () => window.coloUpdateFlow.offer({ eyebrow: 'UPDATE TO BATTLE', title: `Update to battle ${room.name}`,
          lead: fit.summary || fit.detail, warn: `${room.name}'s room might fill up while you update. Once it's done, find it on the Rooms tab.` }));
        row.append(update);
        return row;
      }
      const join = Object.assign(document.createElement('button'), { className: 'solid', type: 'button', textContent: 'Join' });
      join.disabled = busy || !waiting || !sameGame || needsGame || problems.length > 0;
      join.addEventListener('click', () => joinRoom(room.code));
      row.append(join);
      return row;
    }));
  }

  // What the poll compares. Not the whole list: a room's minutes change by themselves.
  async function loadRooms() {
    const [battleRes, coopRes] = await Promise.allSettled([
      window.colo.onlineRooms(),
      window.colo.togetherRooms ? window.colo.togetherRooms() : Promise.resolve([])
    ]);
    let parts = [];
    if (battleRes.status === 'fulfilled') {
      rooms = battleRes.value;
      renderRooms();
      parts.push(rooms.map(room => `${room.code} ${room.status}`).join());
    } else {
      $('online-rooms-empty').textContent = 'Couldn\'t reach the room server.';
      $('online-rooms-empty').hidden = false;
    }
    if (coopRes.status === 'fulfilled') {
      coopRooms = coopRes.value;
      renderCoopRooms();
      parts.push(coopRooms.map(room => `${room.code} ${room.status}`).join());
    } else {
      $('together-rooms-empty').textContent = 'Couldn\'t reach the room server.';
      $('together-rooms-empty').hidden = false;
    }
    if (battleRes.status === 'rejected' && coopRes.status === 'rejected') throw battleRes.reason;
    return parts.join('|');
  }

  const poll = window.coloRoomPoll.createRoomPoll({ load: loadRooms,
    paused: () => !state || Boolean(state.battle) || document.hidden });

  async function refreshNow() {
    if (!state) return;
    $('online-refresh').disabled = true;
    $('together-refresh').disabled = true;
    window.colo.usageRefresh();
    await Promise.all([poll.refresh(), new Promise(resolve => setTimeout(resolve, REFRESH_REST))]);
    $('online-refresh').disabled = false;
    $('together-refresh').disabled = false;
  }

  async function createRoom() {
    showResult('');
    $('online-create').disabled = true;
    try { await window.colo.onlineCreate(); }
    catch (error) { showResult(message(error)); render(); }
  }

  async function joinRoom(code) {
    showResult('');
    try { await window.colo.onlineJoin(code); }
    catch (error) { showResult(message(error)); render(); }
  }

  async function watchRoom(code) {
    showResult('');
    try { await window.colo.onlineWatch(code); }
    catch (error) { showResult(message(error)); render(); }
  }

  // Watching others' battle: the two players by name, and the set's score.
  function renderWatching(battle) {
    const [first, second] = battle.players || [];
    const vs = first && second ? `${first} vs ${second}` : `room ${battle.code}`;
    const game = battle.bestOf > 1 && battle.game ? ` · game ${battle.game} of ${battle.bestOf}` : '';
    const title = { connecting: 'Connecting…', 'watch-waiting': `Watching room ${battle.code}`, watching: `Watching ${vs}${game}`,
      between: `Game ${battle.game} over`, ended: battle.bestOf > 1 ? 'Set over' : 'Battle over' };
    $('online-banner-title').textContent = title[battle.status] || 'Watching a battle';
    const score = battle.bestOf > 1 && battle.game && first && second ? ` ${first} ${battle.wins[0]}, ${second} ${battle.wins[1]}.` : '';
    const lost = battle.peerLost === 0 || battle.peerLost === 1 ? battle.players?.[battle.peerLost] : null;
    $('online-banner-detail').textContent = battle.peerLost ? `${lost || 'A player'} lost their connection. Waiting for them to come back.`
      : battle.status === 'watch-waiting' ? `Waiting for the battle to start. ${rulesText(battle.rules)}${gamesText(battle.bestOf)}.`
      : `${rulesText(battle.rules)}.${score}`;
    $('online-leave').textContent = 'Stop watching';
  }

  function renderBanner() {
    const battle = state.battle;
    $('online-banner').hidden = !battle;
    renderPlayer();
    if (!battle) return;
    if (battle.role === 'watcher') { renderWatching(battle); renderPick(); return; }
    if (battle.role === 'replay') { renderReplayBanner(battle); renderPick(); return; }
    $('online-leave').textContent = 'Leave';
    const set = battle.bestOf > 1, game = set && battle.game ? ` · game ${battle.game} of ${battle.bestOf}` : '';
    const title = { connecting: 'Connecting…', waiting: `Room ${battle.code}`, picking: `Choosing for ${battle.opponent || 'a player'}${game}`,
      battling: `Battling ${battle.opponent || 'a player'}${game}`, between: `Game ${battle.game} over`, ended: set ? 'Set over' : 'Battle over' };
    $('online-banner-title').textContent = title[battle.status] || 'Online battle';
    const score = set && battle.side !== null && battle.game ? ` You ${battle.wins[battle.side]}, ${battle.opponent || 'them'} ${battle.wins[1 - battle.side]}.` : '';
    const watchers = battle.watchers ? ` ${battle.watchers} watching.` : '';
    $('online-banner-detail').textContent = battle.peerLost ? `${battle.opponent || 'The other player'} lost their connection. Waiting for them to come back.`
      : battle.status === 'waiting' ? `Waiting for a challenger. ${rulesText(battle.rules)}${gamesText(battle.bestOf)}.${watchers}${challengers()}` : `${rulesText(battle.rules)}.${score}${watchers}`;
    renderPick();
  }

  // --- Team preview: both parties, and this player's picks in order
  function renderPick() {
    const preview = state.battle?.status === 'picking' && state.battle.role !== 'watcher' ? state.battle.preview : null;
    $('online-pick').hidden = !preview;
    clearInterval(pickTimer);
    if (!preview) { picking = []; return; }
    const side = state.battle.side, mine = preview.players[side], theirs = preview.players[1 - side];
    if (preview.picked) picking = preview.picked.slice();
    picking = picking.filter(slot => mine.party[slot]);
    $('online-pick-title').textContent = state.battle.bestOf > 1 ? `Game ${state.battle.game}: choose ${preview.size}` : `Choose ${preview.size} to battle with`;
    $('online-pick-help').textContent = preview.picked ? `Waiting for ${theirs.name} to choose…`
      : `Pick them in order: the first ${state.battle.rules?.battle === 'double' ? 'two lead' : 'leads'}. ${theirs.name} sees your party too, but not your picks.`;
    $('online-pick-mine').replaceChildren(...mine.party.map((species, slot) => {
      const button = Object.assign(document.createElement('button'), { type: 'button', className: 'online-pick-slot' });
      if (!species) { button.disabled = true; return button; }
      const at = picking.indexOf(slot);
      button.setAttribute('aria-pressed', String(at >= 0));
      button.title = builder().speciesName(species);
      button.append(sprite(species, 40));
      if (at >= 0) button.append(Object.assign(document.createElement('b'), { textContent: String(at + 1) }));
      button.disabled = Boolean(preview.picked) || (at < 0 && picking.length >= preview.size);
      button.addEventListener('click', () => {
        picking = at >= 0 ? picking.filter(each => each !== slot) : [...picking, slot];
        renderPick();
      });
      return button;
    }));
    $('online-pick-theirs-label').textContent = `${theirs.name}'s party`;
    $('online-pick-theirs').replaceChildren(...theirs.party.filter(Boolean).map(species => sprite(species, 36)));
    $('online-pick-go').disabled = Boolean(preview.picked) || picking.length !== preview.size;
    $('online-pick-clear').disabled = Boolean(preview.picked) || !picking.length;
    const tick = () => {
      // (a room with no time limit to choose has no deadline)
      if (!preview.deadline) { $('online-pick-time').textContent = ''; return; }
      const left = Math.max(0, Math.ceil((preview.deadline - Date.now()) / 1000));
      $('online-pick-time').textContent = preview.picked ? '' : `${left} s`;
      // out of time: the picks so far, then the party's first
      if (!left && !preview.picked) {
        clearInterval(pickTimer);
        const order = [...picking, ...mine.party.map((species, slot) => slot).filter(slot => mine.party[slot] && !picking.includes(slot))].slice(0, preview.size);
        sendPick(order);
      }
    };
    tick();
    if (!preview.picked) pickTimer = setInterval(tick, 500);
  }

  // --- Replays (src/replays.js): the saved battles, and the player for the one that plays

  const PLAY_ICON = '<svg viewBox="0 0 20 20" aria-hidden="true"><path d="M6 4l10 6-10 6z"/></svg>';
  const PAUSE_ICON = '<svg viewBox="0 0 20 20" aria-hidden="true"><rect x="5" y="4" width="3.5" height="12" rx="1"/><rect x="11.5" y="4" width="3.5" height="12" rx="1"/></svg>';
  const STAR_ICON = '<svg viewBox="0 0 20 20" aria-hidden="true"><path d="M10 2.6l2.3 4.9 5.3.6-3.9 3.6 1.1 5.3L10 14.3 5.2 17l1.1-5.3-3.9-3.6 5.3-.6z"/></svg>';
  const FOLDER_ICON = '<svg viewBox="0 0 20 20" aria-hidden="true"><path d="M2.5 5.5h5l1.5 2h8.5v8h-15z"/></svg>';
  const DELETE_ICON = '<svg viewBox="0 0 20 20" aria-hidden="true"><path d="M4 6h12M8 6V4h4v2M6 6l1 10h6l1-10"/></svg>';
  let replayList = null, tab = 'rooms';

  const vsText = players => `${players?.[0] || 'Trainer'} vs ${players?.[1] || 'Trainer'}`;
  const whenText = iso => {
    const date = new Date(iso);
    return Number.isNaN(date.getTime()) ? '' : date.toLocaleString(undefined, { month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit' });
  };
  function resultText(replay) {
    if (replay.set && replay.games.length > 1) {
      const [a, b] = replay.set.wins;
      return a === b ? `Set ${a}–${b}` : `${replay.players[a > b ? 0 : 1]} won the set ${Math.max(a, b)}–${Math.min(a, b)}`;
    }
    const result = replay.result;
    if (!result) return 'Saved partway';
    if (result.reason === 'over' && result.winner === undefined) return '';
    if (result.reason === 'over') return result.winner === null ? 'A draw' : `${replay.players[result.winner]} won`;
    if (result.reason === 'left') return 'A player left';
    return 'Saved partway';
  }
  // the game this one is: a replay plays in the game that saved it, or in either for a room for both games
  function replayProblem(replay) {
    if (!state.replaysSupported) return 'Update the game from the Play page to watch replays.';
    if (!replayList.privacy && !replayList.options?.spoilers) return 'Update the game to hide turn numbers or turn on Show results and turn counts.';
    if (!replay.cross && replay.game !== replayList.game) return `Saved in ${replay.game === 'xd' ? 'Pokémon XD' : 'Pokémon Colosseum'}: choose it on the Play page to watch.`;
    return null;
  }

  let mode = 'coop';
  const MODE_SUBTITLES = {
    coop: 'Play the story with a friend by code, join an open public co-op room, or play locally in split-screen.',
    battles: 'Build a party, then open a room or join one and battle another player.',
    replays: 'Watch saved online battles or open a replay file someone sent you.'
  };
  function setMode(next) {
    mode = next;
    tab = next === 'replays' ? 'replays' : 'rooms';
    for (const key of ['coop', 'battles', 'replays']) {
      $(`online-mode-${key}`).setAttribute('aria-selected', String(mode === key));
      $(`online-panel-${key}`).hidden = mode !== key;
    }
    $('online-subtitle').textContent = MODE_SUBTITLES[mode] || '';
    if (mode === 'replays') loadReplays();
  }
  function setTab(next) { setMode(next === 'replays' ? 'replays' : 'battles'); }

  async function loadReplays() {
    try { replayList = await window.colo.replaysList(); renderReplays(); }
    catch (error) { showResult(message(error)); }
  }

  function iconButton(icon, label, onClick) {
    const button = Object.assign(document.createElement('button'), { type: 'button', className: 'subtle replay-icon', innerHTML: icon, title: label });
    button.setAttribute('aria-label', label);
    button.addEventListener('click', onClick);
    return button;
  }

  function renderReplays() {
    if (!replayList) return;
    const list = replayList.replays;
    // the whole story while there are none, then a line
    $('replays-empty').textContent = list.length ? `The last ${replayList.keep} are kept. Star one to keep it for good. To share one, send its file.`
      : `Each online battle you play or watch is saved here, the last ${replayList.keep} of them. Star one to keep it for good. To share a replay, send its file: Show folder finds it, and Open replay adds one someone sent you. You can drop a replay file on this page too.`;
    $('replays-empty').hidden = false;
    const options = replayList.options || {};
    if (state.replaysSupported && !replayList.privacy && !options.spoilers)
      $('replays-empty').textContent += ' Update the game to hide turn numbers or turn on Show results and turn counts to watch with them visible.';
    $('replays-step').checked = Boolean(options.step && replayList.steps);
    $('replays-step').disabled = !replayList.steps;
    const stepRow = $('replays-step').closest('label');
    stepRow.dataset.title ??= stepRow.title;
    stepRow.title = replayList.steps ? stepRow.dataset.title : 'Update the game from the Play page to play replays turn by turn.';
    $('replays-spoilers').checked = Boolean(options.spoilers);
    $('replays-spoilers').disabled = !replayList.privacy && state.battle?.role === 'replay';
    $('replays-list').replaceChildren(...list.map(replay => {
      const row = Object.assign(document.createElement('div'), { className: 'online-room replay-row' });
      if (replay.error) {
        row.append(Object.assign(document.createElement('span'), { textContent: replay.name }));
        row.append(Object.assign(document.createElement('small'), { textContent: replay.error }));
        const actions = Object.assign(document.createElement('span'), { className: 'replay-actions' });
        actions.append(iconButton(DELETE_ICON, 'Delete this file', () => deleteReplay(replay)));
        row.append(actions);
        return row;
      }
      const title = Object.assign(document.createElement('span'), { className: 'replay-title', textContent: vsText(replay.players) });
      const sameBuild = replay.build === (replay.cross ? replayList.crossBuild : replayList.build);
      // without spoilers, nothing that tells how it ended: who won, nor how many turns or games it took
      const spoilers = replayList.options?.spoilers;
      const parts = [whenText(replay.savedAt), rulesText(replay.rules), !spoilers ? (replay.bestOf > 1 ? `best of ${replay.bestOf}` : '')
        : replay.games.length > 1 ? `${replay.games.length} games` : `${replay.turns} turn${replay.turns === 1 ? '' : 's'}`,
        spoilers ? resultText(replay) : '', replay.role === 'watcher' ? 'watched' : '', replay.cross ? (replay.game === 'xd' ? 'from XD' : 'from Colosseum') : replay.game === 'xd' ? 'Pokémon XD' : ''].filter(Boolean);
      const detail = Object.assign(document.createElement('small'), { textContent: parts.join(' · ') });
      if (!sameBuild) {
        const warn = Object.assign(document.createElement('em'), { className: 'replay-version', textContent: ` · saved with ${replay.version ? `game ${replay.version}` : 'another version of the game'}` });
        warn.title = 'Saved with another version of the game. It plays as long as this version plays the battle the same way, and stops if it doesn\'t.';
        detail.append(warn);
      }
      const actions = Object.assign(document.createElement('span'), { className: 'replay-actions' });
      const star = iconButton(STAR_ICON, replay.kept ? 'Kept: it stays until you delete it. Press to let it go with the oldest.' : `Keep: it stays when newer battles push out the oldest of the ${replayList.keep}`, () => keepReplay(replay, !replay.kept));
      star.classList.add('replay-star');
      star.setAttribute('aria-pressed', String(Boolean(replay.kept)));
      const problem = replayProblem(replay);
      const watch = Object.assign(document.createElement('button'), { type: 'button', className: 'solid', textContent: 'Watch' });
      watch.disabled = Boolean(state.battle) || Boolean(problem);
      watch.title = problem || (state.battle ? 'Finish the battle first.' : `Watch ${vsText(replay.players)}`);
      watch.addEventListener('click', () => watchReplay(replay));
      actions.append(star, iconButton(FOLDER_ICON, 'Show the file, to send it to someone', () => window.colo.replaysShow(replay.file)),
        iconButton(DELETE_ICON, 'Delete this replay', () => deleteReplay(replay)), watch);
      row.append(title, detail, actions);
      return row;
    }));
  }

  async function watchReplay(replay) {
    showResult('');
    try { state = await window.colo.replaysWatch(replay.file); render(); }
    catch (error) { showResult(message(error)); render(); }
  }

  async function keepReplay(replay, kept) {
    try { replayList = await window.colo.replaysKeep(replay.file, kept); renderReplays(); }
    catch (error) { showResult(message(error)); }
  }

  async function deleteReplay(replay) {
    const what = replay.error ? replay.name : `the replay of ${vsText(replay.players)}`;
    if (!window.confirm(`Delete ${what}?`)) return;
    try { replayList = await window.colo.replaysDelete(replay.file); renderReplays(); }
    catch (error) { showResult(message(error)); }
  }

  async function importReplays(paths) {
    showResult('');
    try {
      const answer = await window.colo.replaysImport(paths);
      replayList = answer;
      if (answer.files.length || paths) setTab('replays');
      renderReplays();
      if (answer.problems?.length) showResult(answer.problems.join(' '));
    } catch (error) { showResult(message(error)); }
  }

  function renderReplayBanner(battle) {
    const replay = battle.replay;
    const game = replay.spoilers && replay.games.length > 1 ? ` · game ${replay.index + 1} of ${replay.games.length}` : '';
    $('online-banner-title').textContent = `Replay: ${vsText(battle.players)}${game}`;
    $('online-banner-detail').textContent = `${rulesText(battle.rules)}.${replay.restarting ? ' Starting the game again…' : ''}`;
    $('online-leave').textContent = 'Stop replay';
  }

  function renderReplayTimeline(replay, game, seeking) {
    const turns = Math.max(1, game.turns);
    const shown = replay.ended ? game.turns : replay.turn;
    $('replay-fill').style.width = `${(Math.min(shown, turns) / turns) * 100}%`;
    $('replay-seeking').style.width = `${(Math.min(seeking ? replay.seekTo : shown, turns) / turns) * 100}%`;
    const timeline = $('replay-timeline');
    timeline.setAttribute('aria-valuemax', String(game.turns));
    timeline.setAttribute('aria-valuenow', String(shown));
    timeline.setAttribute('aria-valuetext', `Turn ${shown} of ${game.turns}`);
    const key = `${replay.index}:${game.turns}:${game.faints.length}`;
    if ($('replay-marks').dataset.key !== key) {
      $('replay-marks').dataset.key = key;
      const marks = [];
      // a line between turns while there's room for them, and a dot after a turn a Pokémon fainted in
      if (game.turns <= 120) for (let k = 1; k < game.turns; k++) marks.push(Object.assign(document.createElement('i'), { className: 'replay-tick', style: `left: ${(k / turns) * 100}%` }));
      for (const faint of game.faints) {
        const dot = Object.assign(document.createElement('b'), { className: `replay-faint side${faint.side}`, style: `left: ${(Math.min(faint.turn, turns) / turns) * 100}%` });
        dot.title = `Turn ${faint.turn}: ${state.battle.players?.[faint.side] || 'a trainer'}'s Pokémon fainted`;
        marks.push(dot);
      }
      $('replay-marks').replaceChildren(...marks);
    }
  }

  // The player: where the replay is, with a mark for each turn and each faint, and its controls
  function renderPlayer() {
    const replay = state.battle?.role === 'replay' ? state.battle.replay : null;
    $('replay-player').hidden = !replay;
    if (!replay) return;
    const game = replay.games[replay.index];
    const seeking = replay.seekTo > replay.turn;
    const spoilers = replay.spoilers;
    const timeline = $('replay-timeline');
    timeline.hidden = !spoilers;
    if (spoilers) renderReplayTimeline(replay, game, seeking);
    else {
      $('replay-hover').hidden = true;
      $('replay-marks').replaceChildren();
      delete $('replay-marks').dataset.key;
      for (const key of ['aria-valuemax', 'aria-valuenow', 'aria-valuetext']) timeline.removeAttribute(key);
    }
    const paused = replay.paused ? ' · paused' : '';
    const waiting = !replay.step || replay.waiting === null || replay.waiting === undefined ? null
      : replay.waiting === 'teams' ? 'The teams' : replay.waiting === 'picks' ? 'Choosing' : spoilers ? `Turn ${replay.waiting} next` : 'Next turn';
    $('replay-turn').textContent = replay.restarting || seeking ? (spoilers ? `Going to turn ${replay.seekTo}…` : 'Seeking…')
      : replay.ended && replay.next !== null ? `Game ${replay.index + 1} over · game ${replay.next + 1} next`
      : replay.ended ? (game.result?.reason === 'over' || !game.result ? 'The end' : 'Saved up to here')
      : waiting ? `${waiting} · press Next${paused}`
      : !spoilers ? paused.slice(3) : replay.turn ? `Turn ${replay.turn} of ${game.turns}${paused}` : `${game.turns} turns${paused}`;
    const toggle = $('replay-toggle'), action = replay.paused ? 'Play' : 'Pause';
    if (toggle.dataset.action !== action) {
      toggle.innerHTML = replay.paused ? PLAY_ICON : PAUSE_ICON;
      toggle.dataset.action = action;
      toggle.setAttribute('aria-label', action);
      toggle.title = action;
    }
    toggle.disabled = !replay.running || replay.ended || seeking || replay.restarting;
    $('replay-previous').disabled = replay.restarting;
    $('replay-restart').disabled = replay.restarting;
    // turn by turn, Next lets the game go on from where it waits (pressed early, past its next wait)
    $('replay-next').disabled = replay.step || !spoilers ? replay.restarting || replay.ended || !replay.running
      : replay.restarting || replay.ended || Math.max(replay.turn, replay.seekTo) >= game.turns;
    $('replay-next').title = replay.step ? 'Next: play on from here' : 'Next turn';
    if (document.activeElement !== $('replay-speed')) $('replay-speed').value = String(replay.speed);
    // (without spoilers, only the games played so far: how many a set took tells who won it)
    const games = replay.games;
    $('replay-games').hidden = games.length < 2;
    if (games.length > 1) $('replay-games').replaceChildren(...games.map((each, index) => {
      const button = Object.assign(document.createElement('button'), { type: 'button', className: 'subtle', textContent: `Game ${index + 1}` });
      button.setAttribute('aria-pressed', String(index === replay.index));
      if (spoilers) button.title = `${each.turns} turns`;
      button.addEventListener('click', () => replayControl({ action: 'seek', turn: 0, index }));
      return button;
    }));
    $('replay-note').textContent = `${replay.sameBuild ? '' : `Saved with another version of the game${replay.version ? ` (${replay.version})` : ''}: if this version plays the battle differently, the replay stops there. `}${replay.step ? 'In the game: right plays on (as Next does), left goes back a turn, Start pauses, and up and down change the speed.' : 'In the game: Start pauses, left and right go back or on a turn, and up and down change the speed.'}`;
  }

  function replayControl(control) {
    window.colo.replaysControl(control).then(next => { state = next; render(); }).catch(error => showResult(message(error)));
  }
  const replayNow = () => state.battle?.replay;
  function stepTurn(step) {
    const replay = replayNow();
    if (!replay) return;
    const at = Math.max(replay.turn, replay.seekTo);
    replayControl({ action: 'seek', turn: step < 0 ? Math.max(0, replay.turn - 1) : at + 1 });
  }
  function timelineTurn(event) {
    const replay = replayNow();
    const box = $('replay-timeline').getBoundingClientRect();
    const turns = replay.games[replay.index].turns;
    return Math.max(1, Math.min(turns, Math.ceil(((event.clientX - box.left) / box.width) * turns)));
  }

  function sendPick(order) {
    window.colo.onlinePick(order).then(next => { state = next; render(); }).catch(error => showResult(message(error)));
  }

  function showSizeNote(size) {
    $('online-blocked').textContent = setup.format === 'casual'
      ? `Your Story party has ${partyCount()} Pokémon that can battle: choose 3 each to create a room.`
      : `This format plays ${size} Pokémon each, and your Story party has ${partyCount()} that can battle.`;
    $('online-blocked').hidden = false;
  }

  function render() {
    if (!state) return;
    setup = state.setup;
    renderVersions();
    if (document.activeElement !== $('online-trainer')) $('online-trainer').value = setup.trainer;
    renderMusic();
    $('online-level').value = String(setup.level);
    $('online-size').value = String(setup.size);
    $('online-rules').value = String(setup.battleRules || 3);
    // the Fairy type, once the game has it (host/types.c)
    $('online-fairy').checked = Boolean(setup.fairy && state.fairySupported);
    $('online-fairy').disabled = !state.fairySupported || Boolean(state.ready) || Boolean(state.battle);
    $('online-fairy-row').title = state.fairySupported ? '' : 'Update the game from the Play page to battle with Gen 6 types.';
    $('online-listed').checked = setup.listed;
    // rooms for both games, when this game can play them, and Platinum's rules there once both games' sets have them
    $('online-crossplay-row').hidden = !state.crossBuild;
    $('online-crossplay').checked = Boolean(setup.crossplay) && Boolean(state.crossBuild);
    // the game's own battle rules: Colosseum's, or XD's (the third generation's in both)
    $('online-rules').querySelector('option[value="3"]').textContent = `${state.game || 'Colosseum'} (Gen 3)`;
    $('online-rules').querySelector('option[value="4"]').disabled = !state.platinumSupported
      || Boolean(setup.crossplay && state.crossBuild && !state.crossPlatinumSupported);
    // X and Y's rules, once the game has generation 6's mechanics (host/mechanics.h), and in a room for both games
    // once both games' sets have the fourth generation's
    $('online-rules').querySelector('option[value="6"]').disabled = !state.mechanicsSupported
      || Boolean(setup.crossplay && state.crossBuild && !state.crossPlatinumSupported);
    renderMechanics(currentRules());
    renderParties();
    renderFormat();
    renderBanner();
    if (state.result) showResult(state.result.message);
    else if (state.battle?.role === 'replay') showResult('');
    $('online-blocked').textContent = state.ready || '';
    $('online-blocked').hidden = !state.ready;
    const busy = Boolean(state.ready) || Boolean(state.battle);
    const rules = currentRules();
    // A Story party short of six takes rooms of fewer each
    const short = rules.size > partyCount();
    $('online-size').querySelector('option[value="6"]').disabled = partyCount() < 6;
    const problems = !busy && !short && loaded ? partyProblems(rules) : [];
    if (short && !busy) showSizeNote(rules.size);
    else if (problems.length) {
      $('online-blocked').textContent = `Your party can't play ${F.describe(rules).name}: ${problems.join(' ')}`;
      $('online-blocked').hidden = false;
    }
    $('online-create').disabled = busy || short || problems.length > 0 || (rules.format !== 'casual' && !state.rulesSupported);
    $('online-code-join').disabled = busy;
    $('online-code-watch').disabled = Boolean(state.battle);
    $('online-code-watch').title = state.spectateSupported ? 'Watch this room\'s battle' : 'Update the game from the Play page to watch battles.';
  }

  $('party-new').addEventListener('click', () => openEditor(null));
  for (const [id, key, value] of [['online-level', 'level', Number], ['online-size', 'size', Number]])
    $(id).addEventListener('change', event => { setup[key] = value(event.target.value); save(); });
  $('online-rules').addEventListener('change', event => { changeBattleRules(Number(event.target.value)); save(); });
  $('online-listed').addEventListener('change', event => { setup.listed = event.target.checked; save(); });
  $('online-fairy').addEventListener('change', event => { setup.fairy = event.target.checked; save(); });
  $('online-crossplay').addEventListener('change', event => { setup.crossplay = event.target.checked; setup.crossplayChosen = true; save(); });
  for (const [id, key] of TIMER_FIELDS) $(id).addEventListener('change', event => changeTimer(key, Number(event.target.value)));
  $('online-format').addEventListener('change', event => { setup.format = event.target.value; customOpen = false; save(); });
  $('online-best-of').addEventListener('change', event => { setup.bestOf = Number(event.target.value); save(); });
  $('online-customise').addEventListener('click', () => { customOpen = !customOpen; renderFormat(); });
  $('online-pick-clear').addEventListener('click', () => { picking = []; renderPick(); });
  $('online-pick-go').addEventListener('click', () => sendPick(picking));
  $('online-trainer').addEventListener('change', event => { setup.trainer = event.target.value; save(); });
  $('online-music').addEventListener('change', event => {
    const music = { ...(setup.music || {}) }, sound = Number(event.target.value);
    if (sound > 0) music[state.gameId] = sound; else delete music[state.gameId];
    setup.music = music;
    save();
  });
  $('online-create').addEventListener('click', createRoom);

  // Play the story together (src/together.js, src/coop-relay.js): hosting this player's save (a co-op code to send) or
  // joining the host's by its code or from the public co-op lobby
  let copyTimer = null;
  const formatCoopCode = code => code && code.length === 6 ? `${code.slice(0, 3)}-${code.slice(3)}` : (code || '');
  async function playTogether(kind, overrideCode) {
    const error = $('together-error');
    error.hidden = true;
    if (overrideCode) $('together-code').value = formatCoopCode(overrideCode);
    try {
      await window.colo.playTogether({
        mode: kind,
        code: overrideCode ?? $('together-code').value,
        name: $('online-trainer').value,
        listed: $('together-listed').checked
      });
    } catch (e) {
      error.textContent = String(e?.message || e).replace(/^Error invoking remote method '[^']+': (Error: )?/, '');
      error.hidden = false;
    }
  }
  function updateCoopBadge() {
    const badge = $('online-mode-coop-badge');
    if (!badge) return;
    if (coopActive?.code) {
      badge.textContent = 'Live';
      badge.classList.add('live');
      badge.hidden = false;
      return;
    }
    const open = (coopRooms || []).filter(room => room.status === 'waiting').length;
    badge.classList.remove('live');
    badge.textContent = open ? `${open} open` : '';
    badge.hidden = open === 0;
  }
  function renderCoopRooms() {
    updateCoopBadge();
    if (!coopRooms) return;
    const busy = Boolean(coopActive?.code) || Boolean(state?.battle);
    $('together-rooms-empty').textContent = NO_COOP_ROOMS;
    $('together-rooms-empty').hidden = coopRooms.length > 0;
    $('together-rooms').replaceChildren(...coopRooms.map(room => {
      const waiting = room.status === 'waiting';
      const sameGame = !coopGame || room.game === coopGame;
      const sameBuild = !coopBuild || room.build === coopBuild;
      const gameLabel = room.game === 'xd' ? 'Pokémon XD' : 'Pokémon Colosseum';
      const age = room.minutes > 0 ? `${room.minutes}m ago` : 'just opened';
      const statusText = waiting ? `Waiting for Player 2 · ${age}` : `In game · ${age}`;
      const row = Object.assign(document.createElement('div'), { className: 'online-room' });
      const title = Object.assign(document.createElement('span'), { textContent: room.host || 'Trainer' });
      title.append(Object.assign(document.createElement('em'), {
        className: `coop-room-game${room.game === 'xd' ? ' xd' : ''}`,
        textContent: room.game === 'xd' ? 'XD' : 'Colosseum'
      }));
      const detail = Object.assign(document.createElement('small'), {
        textContent: `${statusText}${room.version ? ` · game ${room.version}` : ''}`
      });
      row.append(title, detail);
      let problem = '';
      if (!sameGame) problem = `Switch to ${gameLabel} on the Play page to join.`;
      else if (!sameBuild) problem = `Different game build${room.version ? ` (host has ${room.version})` : ''}. Both players need the same build.`;
      if (problem) row.append(Object.assign(document.createElement('p'), { className: 'coop-room-note', textContent: problem }));
      const join = Object.assign(document.createElement('button'), { className: 'solid', type: 'button', textContent: waiting ? 'Join' : 'In game' });
      join.disabled = busy || !waiting || !sameGame || !sameBuild;
      join.title = problem || (!waiting ? `${room.host} is already playing with someone.` : `Join ${room.host}'s ${gameLabel} story`);
      join.addEventListener('click', () => playTogether('join', room.code));
      row.append(join);
      return row;
    }));
  }
  function showLiveGame(liveGame) {
    const running = Boolean(liveGame);
    $('together-running-pill').hidden = !running;
    if (running) $('together-running-text').textContent = `${liveGame === 'xd' ? 'XD' : 'Colosseum'} running`;
    $('together-host').textContent = running ? 'Open current save to co-op' : 'Host game';
    $('together-host-note').textContent = running
      ? 'Opens a co-op room on your running save without restarting.'
      : 'Starts your save hosting and shows a co-op code to share.';
  }
  function showTogether(active) {
    coopActive = active || null;
    const hasRoom = Boolean(active?.code);
    $('together-room').hidden = !hasRoom;
    $('together-host-idle').hidden = hasRoom;
    $('together-listed-row').hidden = hasRoom && !active.hosting;
    if (active && typeof active.listed === 'boolean') $('together-listed').checked = active.listed;
    updateCoopBadge();
    if (coopRooms) renderCoopRooms();
    if (!hasRoom) return;
    $('together-room-code').textContent = active.code;
    $('together-room-detail').textContent = active.playing ? `Playing with ${active.peer || 'the other player'}`
      : active.hosting ? `Room open · ${active.listed ? 'public lobby · ' : ''}waiting for Player 2` : 'Joining…';
    $('together-stop').hidden = !active.hosting;
  }
  function applyTogetherInfo(info) {
    if (!info) { showTogether(null); return; }
    if (info.game) coopGame = info.game;
    if (info.build) coopBuild = info.build;
    if (typeof info.listed === 'boolean' && !info.active?.code) $('together-listed').checked = info.listed;
    if (Object.prototype.hasOwnProperty.call(info, 'liveGame')) showLiveGame(info.liveGame);
    if (Object.prototype.hasOwnProperty.call(info, 'active')) showTogether(info.active);
    else showTogether(info);
  }
  $('together-host').addEventListener('click', () => playTogether('host'));
  $('together-join-form').addEventListener('submit', event => { event.preventDefault(); playTogether('join'); });
  $('together-listed').addEventListener('change', event => {
    window.colo.togetherListed?.(event.target.checked).then(() => poll.refresh()).catch(e => {
      $('together-error').textContent = message(e);
      $('together-error').hidden = false;
    });
  });
  $('together-refresh').addEventListener('click', refreshNow);
  $('together-copy').addEventListener('click', () => {
    window.colo.togetherCopy($('together-room-code').textContent);
    $('together-copy').textContent = 'Copied!';
    clearTimeout(copyTimer);
    copyTimer = setTimeout(() => { $('together-copy').textContent = 'Copy'; }, 1600);
  });
  $('together-stop').addEventListener('click', () => window.colo.togetherStop?.().then(() => poll.refresh()).catch(() => {}));
  $('together-split-settings').addEventListener('click', () => window.coloOpenSplitSettings?.());
  window.colo.onTogether?.(applyTogetherInfo);
  window.colo.togetherState?.().then(info => {
    if (info?.code) $('together-code').value = formatCoopCode(info.code);
    applyTogetherInfo(info);
  }).catch(() => {});
  $('online-leave').addEventListener('click', () => window.colo.onlineLeave());
  $('online-refresh').addEventListener('click', refreshNow);
  document.addEventListener('visibilitychange', () => poll.wake());
  $('online-code-form').addEventListener('submit', event => {
    event.preventDefault();
    if ($('online-code').value.trim()) joinRoom($('online-code').value);
  });
  $('online-code-watch').addEventListener('click', () => {
    if ($('online-code').value.trim()) watchRoom($('online-code').value);
  });

  // Top-level mode switcher & Replays
  $('online-mode-coop').addEventListener('click', () => setMode('coop'));
  $('online-mode-battles').addEventListener('click', () => setMode('battles'));
  $('online-mode-replays').addEventListener('click', () => setMode('replays'));
  $('replays-open').addEventListener('click', () => importReplays(null));
  $('replays-folder').addEventListener('click', () => window.colo.replaysShow(null));
  $('replay-toggle').addEventListener('click', () => replayControl({ action: 'pause', value: !replayNow()?.paused }));
  $('replay-previous').addEventListener('click', () => stepTurn(-1));
  $('replay-next').addEventListener('click', () => { if (replayNow()?.step) replayControl({ action: 'next' }); else stepTurn(1); });
  // the Replays tab's switches: turn by turn, and results shown (for the list, the player and the game's bar)
  const setReplayOptions = value => window.colo.replaysOptions(value).then(next => { replayList = next; renderReplays(); }).catch(error => showResult(message(error)));
  $('replays-step').addEventListener('change', event => setReplayOptions({ step: event.target.checked }));
  $('replays-spoilers').addEventListener('change', event => setReplayOptions({ spoilers: event.target.checked }));
  $('replay-restart').addEventListener('click', () => replayControl({ action: 'seek', turn: 0 }));
  $('replay-speed').addEventListener('change', event => replayControl({ action: 'speed', value: Number(event.target.value) }));
  $('replay-timeline').addEventListener('click', event => { if (replayNow()) replayControl({ action: 'seek', turn: timelineTurn(event) }); });
  $('replay-timeline').addEventListener('mousemove', event => {
    if (!replayNow()) return;
    const turn = timelineTurn(event), box = $('replay-timeline').getBoundingClientRect();
    Object.assign($('replay-hover'), { hidden: false, textContent: `Turn ${turn}` });
    $('replay-hover').style.left = `${Math.max(0, Math.min(box.width, event.clientX - box.left))}px`;
  });
  $('replay-timeline').addEventListener('mouseleave', () => { $('replay-hover').hidden = true; });
  $('replay-timeline').addEventListener('keydown', event => {
    if (event.key === 'ArrowLeft' || event.key === 'ArrowRight') { event.preventDefault(); stepTurn(event.key === 'ArrowLeft' ? -1 : 1); }
    else if (event.key === 'Home') { event.preventDefault(); replayControl({ action: 'seek', turn: 0 }); }
    else if (event.key === ' ') { event.preventDefault(); replayControl({ action: 'pause', value: !replayNow()?.paused }); }
  });
  // a replay file dropped on the page is added to the replays
  const page = $('page-online');
  page.addEventListener('dragover', event => {
    if ([...(event.dataTransfer?.items || [])].some(item => item.kind === 'file')) { event.preventDefault(); event.dataTransfer.dropEffect = 'copy'; }
  });
  page.addEventListener('drop', event => {
    const files = [...(event.dataTransfer?.files || [])].filter(file => file.name.toLowerCase().endsWith('.replay'));
    if (!event.dataTransfer?.files?.length) return;
    event.preventDefault();
    if (!files.length) { showResult('Only replay files (.replay) can be dropped here.'); return; }
    const paths = files.map(file => window.colo.droppedPath(file)).filter(Boolean);
    if (paths.length) importReplays(paths);
  });
  window.colo.onReplays(() => { if (tab === 'replays') loadReplays(); });

  window.colo.onOnline(next => {
    const hadBattle = Boolean(state?.battle);
    state = next;
    render();
    if (state.battle && !hadBattle) setMode(state.battle.replay ? 'replays' : 'battles');
    if (rooms) renderRooms();
    // the Watch buttons follow whether something plays
    if (replayList && hadBattle !== Boolean(state.battle)) renderReplays();
    poll.wake();
  });
  function renderCount(count) {
    if (!count) return;
    $('online-count-text').textContent = `${count.online.toLocaleString()} online`;
    $('online-count').hidden = false;
  }
  window.colo.onUsage(renderCount);
  window.colo.state().then(data => {
    state = data.online;
    renderCount(data.usage);
    render();
    poll.wake();
  });

  window.coloOnline = {
    show() {
      if (!loaded) loadSpecies();
      // the save may have changed since: the Story party is read again
      window.colo.state().then(data => { state = data.online; render(); if (rooms) renderRooms(); }).catch(() => {});
      window.colo.togetherState?.().then(applyTogetherInfo).catch(() => {});
      poll.start();
    },
    hide() { poll.stop(); }
  };
})();
