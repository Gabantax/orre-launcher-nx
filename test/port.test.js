'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const port = require('../src/port');
const games = require('../src/games');
const { gcm, ciso } = require('./disc-fixture');

function temporary(t) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'colosseum-launcher-test-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  return root;
}
const disc = (root, bytes, name = 'game.iso') => { const file = path.join(root, name); fs.writeFileSync(file, bytes); return file; };
const colosseum = (id = 'GC6E01', revision = 0, title = 'Pokemon Colosseum') => gcm(id, revision, title);

test('the North American disc is accepted, and it is named by its contents, not its file name', t => {
  const root = temporary(t);
  const file = disc(root, colosseum(), 'whatever.bin');
  assert.equal(port.validateRom(file), file);
});

test("main.dol is copied from the disc to where the decomp keeps the disc's files, for the Windows icon", t => {
  const root = temporary(t);
  const bytes = colosseum();
  bytes.fill(7, 0x2900, 0x2b00);   // the fixture DOL's one section
  const target = port.placeMainDol(path.join(root, 'Colosseum Game'), disc(root, bytes));
  assert.equal(target, path.join(root, 'Colosseum Game', 'deps', 'pkmn-colosseum', 'orig', 'GC6E01', 'sys', 'main.dol'));
  assert.deepEqual(fs.readFileSync(target), bytes.subarray(0x2800, 0x2b00));
  fs.writeFileSync(target, 'stale');
  port.placeMainDol(path.join(root, 'Colosseum Game'), disc(root, bytes));
  assert.deepEqual(fs.readFileSync(target), bytes.subarray(0x2800, 0x2b00));
  assert.ok(!fs.existsSync(`${target}.part`));
});

test('other discs say what they are and what to do', t => {
  const root = temporary(t);
  assert.throws(() => port.validateRom(disc(root, colosseum('GC6P01'))), /European release of Pokémon Colosseum \(GC6P01\)/);
  assert.throws(() => port.validateRom(disc(root, colosseum('GC6J01'))), /Japanese release/);
  assert.throws(() => port.validateRom(disc(root, gcm('GMSE01', 0, 'Super Mario Sunshine'))), /"Super Mario Sunshine" \(GMSE01\), not Pokémon Colosseum/);
  assert.throws(() => port.validateRom(disc(root, colosseum('GC6E01', 1))), /revision 1 of Pokémon Colosseum/);
  assert.throws(() => port.validateRom(disc(root, colosseum().subarray(0, 0x3900))), /incomplete/);
});

test('a CISO is refused, as the port reads raw disc images only, and other formats get their reason', t => {
  const root = temporary(t);
  assert.throws(() => port.validateRom(disc(root, ciso(colosseum()), 'game.ciso')), /CISO file.*Convert File/);
  assert.throws(() => port.validateRom(disc(root, Buffer.from('RVZ\x01padding', 'latin1'))), /RVZ file/);
  assert.throws(() => port.validateRom(disc(root, Buffer.from('PK\x03\x04padding', 'latin1'))), /ZIP archive/);
  assert.throws(() => port.validateRom(disc(root, Buffer.alloc(64))), /isn't a GameCube disc file/);
  assert.throws(() => port.validateRom(root), /not a folder/);
});

test('a disc never chosen, or no longer where it was, names the game, the file looked for, and where to choose it', t => {
  const root = temporary(t), missing = path.join(root, 'Pokemon XD.iso');
  assert.throws(() => port.validateRom('', 'colosseum'),
    { message: 'Choose your Pokémon Colosseum disc file first, under Settings → Manage game → Your disc file.', noReport: true });
  assert.throws(() => port.validateRom(missing, 'xd'), error => error.noReport === true &&
    error.message === `Your Pokémon XD: Gale of Darkness disc file isn't at ${missing} any more. If you moved or renamed it, choose it again under Settings → Manage game → Your disc file.`);
  // a folder where the disc's folder was is the same: the file isn't there
  fs.writeFileSync(path.join(root, 'file'), '');
  assert.throws(() => port.validateRom(path.join(root, 'file', 'game.iso')), /isn't at .* any more/);
});

test('a file the player only has to swap for their own disc offers no Send logs; an incomplete one still does', t => {
  const root = temporary(t);
  const refused = file => { try { port.validateRom(file); } catch (error) { return error; } assert.fail('accepted'); };
  assert.equal(refused(disc(root, colosseum('GC6P01'))).noReport, true);
  assert.equal(refused(disc(root, Buffer.from('PK\x03\x04padding', 'latin1'))).noReport, true);
  assert.equal(refused(root).noReport, true);
  assert.equal(refused(disc(root, colosseum().subarray(0, 0x3900))).noReport, undefined);
});

test('defaults are the port\'s HD settings on every system', () => {
  for (const [platform, arch, renderer] of [['linux', 'x64', 'vulkan'], ['darwin', 'arm64', 'metal'], ['darwin', 'x64', 'vulkan'], ['win32', 'x64', 'vulkan']]) {
    const settings = port.normalizeSettings({}, platform, arch);
    assert.deepEqual([settings.renderer, settings.resolution, settings.frameRate, settings.widescreen, settings.anisotropic, settings.textures],
      [renderer, 4, 60, 'auto', 16, true]);
  }
});

test('a game marked for Rosetta is x86-64 on every Mac, so Apple Silicon has no Metal until the mark goes', () => {
  assert.equal(port.gameArch('arm64', { rosetta: true }), 'x64');
  assert.equal(port.gameArch('arm64', {}), 'arm64');
  assert.equal(port.gameArch('x64', {}), 'x64');
  const arch = port.gameArch('arm64', { rosetta: true });
  assert.deepEqual(port.platformInfo('darwin', arch).renderers, ['vulkan', 'opengl']);
  assert.equal(port.normalizeSettings({ renderer: 'metal' }, 'darwin', arch).renderer, 'vulkan');
  assert.equal(port.moveToMetal(port.normalizeSettings({ renderer: 'vulkan' }, 'darwin', arch), undefined, 'darwin', arch).renderer, 'vulkan');
});

test('only Apple Silicon has Metal, and the game is told the renderer chosen', () => {
  assert.deepEqual(port.platformInfo('darwin', 'arm64').renderers, ['metal', 'vulkan', 'opengl']);
  assert.deepEqual(port.platformInfo('darwin', 'x64').renderers, ['vulkan', 'opengl']);
  assert.equal(port.normalizeSettings({ renderer: 'metal' }, 'darwin', 'x64').renderer, 'vulkan');
  for (const platform of ['linux', 'win32']) assert.equal(port.normalizeSettings({ renderer: 'metal' }, platform).renderer, 'vulkan');
  for (const renderer of ['metal', 'vulkan', 'opengl']) {
    const settings = port.normalizeSettings({ renderer }, 'darwin', 'arm64');
    assert.equal(settings.renderer, renderer);
    assert.equal(port.buildEnvironment(settings, '/disc.iso', '/game').SMS_GX_BACKEND, renderer);
  }
});

test('Apple Silicon moves off the old default Vulkan once, a later choice stays, and an Intel Mac stays on Vulkan', () => {
  const vulkan = port.normalizeSettings({ renderer: 'vulkan' }, 'darwin', 'arm64');
  assert.equal(port.moveToMetal(vulkan, undefined, 'darwin', 'arm64').renderer, 'metal');
  assert.equal(port.moveToMetal(vulkan, true, 'darwin', 'arm64').renderer, 'vulkan');
  assert.equal(port.moveToMetal(vulkan, undefined, 'darwin', 'x64').renderer, 'vulkan');
  const opengl = port.normalizeSettings({ renderer: 'opengl' }, 'darwin', 'arm64');
  assert.equal(port.moveToMetal(opengl, undefined, 'darwin', 'arm64').renderer, 'opengl');
  const linux = port.normalizeSettings({ renderer: 'vulkan' }, 'linux');
  assert.equal(port.moveToMetal(linux, undefined, 'linux').renderer, 'vulkan');
});

test('settings outside what the game takes fall back', () => {
  const settings = port.normalizeSettings({ frameRate: 90, resolution: 9, widescreen: '5:4', renderer: 'direct3d', stickDeadzone: 99, display: 'monitor99',
    exclusiveResolution: 'big', hdText: 'maybe', padMode: 'all' });
  assert.equal(settings.frameRate, 60);
  assert.equal(settings.resolution, 4);
  assert.equal(settings.widescreen, 'auto');
  assert.equal(settings.renderer, port.platformInfo().renderers[0]);
  assert.equal(settings.stickDeadzone, 50);
  assert.equal(settings.display, 'launcher');
  assert.equal(settings.exclusiveResolution, 'desktop');
  assert.equal(settings.hdText, 'on');
  assert.equal(settings.padMode, 'players');
});

test('the game gets run.sh\'s settings by default', () => {
  const env = port.buildEnvironment(port.normalizeSettings({}), '/my/disc.iso', '/port');
  assert.equal(env.COLO_DISC, '/my/disc.iso');
  assert.equal(env.SMS_GX_BACKEND, port.platformInfo().renderers[0]);
  assert.equal(env.SMS_GX_SCALE, '4');
  assert.equal(env.COLO_FPS, '60');
  assert.equal(env.COLO_WIDESCREEN, 'auto');
  assert.equal(env.SMS_ANISO, '16');
  assert.equal(env.SMS_TEXTURE_PACK_MB, '3000');
  assert.equal(env.SMS_TEXTURE_PACKS, path.join('/port', 'mods', 'textures'));
  assert.equal(env.COLO_WIDESCREEN_HUD, 'edges');
});

test('settings reach the variables the game reads', () => {
  const env = port.buildEnvironment(port.normalizeSettings({ renderer: 'opengl', resolution: 2, frameRate: 30, widescreen: '4:3', hudEdges: false,
    textures: false, fullscreen: true, fullscreenMode: 'exclusive', exclusiveResolution: '1920x1080', display: 'monitor2', skipMovies: true, padMode: 'single',
    rumbleStrength: 0, stickDeadzone: 20, triggerClick: 70, backgroundInput: true, brightness: 150 }), 'disc', '/port');
  assert.deepEqual([env.SMS_GX_BACKEND, env.SMS_GX_SCALE, env.COLO_FPS, env.COLO_WIDESCREEN, env.COLO_WIDESCREEN_HUD], ['opengl', '2', '30', '4:3', 'center']);
  assert.equal(port.buildEnvironment(port.normalizeSettings({ frameRate: 120 }), '/disc.iso', '/port').COLO_FPS, '120');
  assert.equal(env.SMS_TEXTURE_PACKS, '0');
  assert.deepEqual([env.SMS_FULLSCREEN, env.SMS_FULLSCREEN_TYPE, env.SMS_FULLSCREEN_MODE, env.SMS_DISPLAY], ['exclusive', 'exclusive', '1920x1080', '1']);
  assert.equal(env.COLO_SKIP_MOVIES, '1');
  assert.deepEqual([env.COLO_PADS, env.COLO_RUMBLE, env.COLO_STICK_DEADZONE, env.COLO_TRIGGER_CLICK, env.COLO_BACKGROUND_INPUT], ['single', '0', '20', '70', '1']);
  assert.equal(env.SMS_GAMMA, '1.50');
});

test('resolution goes up to 6x for 4K and larger screens, and past that falls back to 4x', () => {
  for (const scale of [1, 2, 3, 4, 5, 6]) {
    const settings = port.normalizeSettings({ resolution: scale });
    assert.equal(settings.resolution, scale);
    assert.equal(port.buildEnvironment(settings, '/disc.iso', '/port').SMS_GX_SCALE, String(scale));
  }
  for (const scale of [0, 7, 8, 2.5, '6x']) assert.equal(port.normalizeSettings({ resolution: scale }).resolution, 4, String(scale));
});

test('battle speed is 1.5x unless changed, in tenths from 1x to 5x, and 1x leaves it to the game', () => {
  const env = (battleSpeed, skipBattleAnimations) =>
    port.buildEnvironment(port.normalizeSettings({ battleSpeed, skipBattleAnimations }), 'disc', '/port').COLO_BATTLE_SPEED;
  const saved = process.env.COLO_BATTLE_SPEED;
  delete process.env.COLO_BATTLE_SPEED;
  try {
    assert.equal(env(undefined), '1.5');
    assert.equal(env('fast'), '1.5');
    assert.equal(env(''), '1.5');
    assert.equal(env('1'), undefined);
    assert.equal(env('1.1'), '1.1');
    assert.equal(env('2.7'), '2.7');
    assert.equal(env(3.3000000000000003), '3.3');
    assert.equal(env('5'), '5');
    assert.equal(env('0.2'), undefined);
    assert.equal(env('9'), '5');
    assert.equal(env('2.7', true), 'skip');
    assert.equal(env('1', true), 'skip');
  } finally { if (saved !== undefined) process.env.COLO_BATTLE_SPEED = saved; }
});

test('the shiny settings are on unless turned off, and on leaves them to the game', () => {
  const env = settings => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port');
  const saved = [process.env.COLO_SHINY_SHADOW, process.env.COLO_SHINY_STARTERS];
  delete process.env.COLO_SHINY_SHADOW;
  delete process.env.COLO_SHINY_STARTERS;
  try {
    assert.equal(port.normalizeSettings({}).shinyShadow, true);
    assert.equal(port.normalizeSettings({}).shinyStarters, true);
    assert.equal(env({}).COLO_SHINY_SHADOW, undefined);
    assert.equal(env({}).COLO_SHINY_STARTERS, undefined);
    assert.equal(env({ shinyShadow: false }).COLO_SHINY_SHADOW, '0');
    assert.equal(env({ shinyShadow: false }).COLO_SHINY_STARTERS, undefined);
    assert.equal(env({ shinyStarters: false }).COLO_SHINY_STARTERS, '0');
  } finally {
    if (saved[0] !== undefined) process.env.COLO_SHINY_SHADOW = saved[0];
    if (saved[1] !== undefined) process.env.COLO_SHINY_STARTERS = saved[1];
  }
});

test('Smarter trainers changes decisions independently of team generation in both games', () => {
  for (const game of ['colosseum', 'xd']) {
    const env = settings => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', { game });
    assert.equal(env({}).COLO_SMART_TRAINERS, undefined);
    assert.equal(env({ smartTrainers: true }).COLO_SMART_TRAINERS, '1');
    assert.equal(env({ smartTrainers: true }).COLO_DIFFICULTY, undefined);
    const both = env({ smartTrainers: true, difficultySets: true });
    assert.equal(both.COLO_SMART_TRAINERS, '1');
    assert.equal(both.COLO_DIFFICULTY, '0:0:0:0:0:1');
  }
});

test('shiny odds are the games\' own 1 in 8192 unless chosen, in both games', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_SHINY_ODDS;
  delete process.env.COLO_SHINY_ODDS;
  try {
    assert.equal(env({}).COLO_DIFFICULTY, undefined, 'Difficulty is off unless chosen');
    const off = port.normalizeSettings({});
    assert.deepEqual([off.difficultyLevels, off.difficultyEvolve, off.difficultyTeam, off.difficultyShadows], [0, false, 0, 0]);
    assert.equal(env({ difficultyLevels: '20' }).COLO_DIFFICULTY, '20:0:0:0:0:0', 'the list saves a string');
    assert.equal(env({ difficultyEvolve: true, difficultyTeam: 4 }).COLO_DIFFICULTY, '0:35:4:0:0:0');
    assert.equal(env({ difficultyShadows: '24' }).COLO_DIFFICULTY, '0:0:0:24:0:0');
    assert.equal(env({ difficultyLevels: 30, difficultyEvolve: true, difficultyTeam: 6, difficultyShadows: 48 }, { game: 'xd' }).COLO_DIFFICULTY, '30:35:6:48:0:0');
    assert.equal(port.normalizeSettings({ difficultyShadows: 30 }).difficultyShadows, 0);
    assert.equal(off.difficultyLevelsFrom, 'game');
    assert.equal(env({ difficultyLevels: 20, difficultyLevelsFrom: 'party' }).COLO_DIFFICULTY, '20:0:0:0:1:0', 'levels over your strongest Pokémon');
    assert.equal(port.normalizeSettings({ difficultyLevelsFrom: 'average' }).difficultyLevelsFrom, 'game');
    assert.equal(off.difficultySets, false, 'Competitive movesets are off unless chosen');
    assert.equal(env({ difficultySets: true }).COLO_DIFFICULTY, '0:0:0:0:0:1', 'Competitive movesets alone');
    assert.equal(env({ difficultyLevels: 10, difficultySets: true }, { game: 'xd' }).COLO_DIFFICULTY, '10:0:0:0:0:1');
    assert.equal(port.normalizeSettings({ difficultyLevels: 25, difficultyTeam: 7 }).difficultyLevels, 0, 'only the listed choices');
    assert.equal(port.normalizeSettings({ difficultyTeam: 7 }).difficultyTeam, 0);
    assert.equal(port.normalizeSettings({}).gbaTradeAnytime, true, 'GBA trades from the start unless turned off');
    assert.equal(env({}).COLO_GBA_TRADE_ANYTIME, undefined);
    assert.equal(env({ gbaTradeAnytime: false }).COLO_GBA_TRADE_ANYTIME, '0');
    assert.equal(env({ gbaTradeAnytime: false }, { game: 'xd' }).COLO_GBA_TRADE_ANYTIME, '0');
    assert.equal(port.normalizeSettings({}).shinyOdds, 8192);
    assert.equal(env({}).COLO_SHINY_ODDS, undefined, '1 in 8192 leaves it to the game');
    assert.equal(env({ shinyOdds: 8192 }).COLO_SHINY_ODDS, undefined);
    assert.equal(env({ shinyOdds: '4096' }).COLO_SHINY_ODDS, '4096', 'the list saves a string');
    assert.equal(env({ shinyOdds: 512 }, { game: 'xd' }).COLO_SHINY_ODDS, '512');
    assert.equal(port.normalizeSettings({ shinyOdds: '1365' }).shinyOdds, 1365);
    for (const odd of [1000, 0, -1, 'often', null]) assert.equal(port.normalizeSettings({ shinyOdds: odd }).shinyOdds, 8192, String(odd));
  } finally {
    if (saved !== undefined) process.env.COLO_SHINY_ODDS = saved;
  }
});

test('target types keep old switch choices and support icons, names and off in both games', () => {
  for (const [input, saved, mode] of [
    [undefined, 'labels', '1'], ['invalid', 'labels', '1'], [true, 'labels', '1'], [false, 'off', '0'],
    ['icons', 'icons', 'icons'], ['labels', 'labels', '1'], ['off', 'off', '0']
  ]) {
    const settings = port.normalizeSettings({ targetTypes: input, quickMoves: false });
    assert.equal(settings.targetTypes, saved);
    assert.equal(port.normalizeSettings(settings).targetTypes, saved);
    for (const game of ['colosseum', 'xd']) {
      for (const [hdText, font] of [['on', undefined], ['off', '0'], ['upscaled', 'upscaled']]) {
        const env = port.buildEnvironment({ ...settings, hdText }, 'disc', '/port', { game });
        assert.equal(env.COLO_TARGET_TYPES, mode);
        assert.equal(env.COLO_HD_TEXT, font);
      }
    }
  }
});

test('quick moves and quick status effects are on unless turned off, and off leaves them to the game', () => {
  const env = settings => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port');
  const saved = [process.env.COLO_QUICK_MOVES, process.env.COLO_FAST_STATUS];
  delete process.env.COLO_QUICK_MOVES;
  delete process.env.COLO_FAST_STATUS;
  try {
    assert.equal(port.normalizeSettings({}).quickMoves, true);
    assert.equal(port.normalizeSettings({}).quickStatus, true);
    assert.equal(env({}).COLO_QUICK_MOVES, '1');
    assert.equal(env({}).COLO_FAST_STATUS, '1');
    assert.equal(env({ quickMoves: false }).COLO_QUICK_MOVES, undefined);
    assert.equal(env({ quickMoves: false }).COLO_FAST_STATUS, '1');
    assert.equal(env({ quickStatus: false }).COLO_FAST_STATUS, undefined);
    assert.equal(env({ quickMoves: false, quickStatus: false }).COLO_QUICK_MOVES, undefined);
  } finally {
    if (saved[0] !== undefined) process.env.COLO_QUICK_MOVES = saved[0];
    if (saved[1] !== undefined) process.env.COLO_FAST_STATUS = saved[1];
  }
});

test('a config saved while quick moves were off by default turns them on once, then keeps the choice', () => {
  const off = port.normalizeSettings({ quickMoves: false, quickStatus: false });
  const on = port.turnOnQuickBattles(off, undefined);
  assert.equal(on.quickMoves, true);
  assert.equal(on.quickStatus, true);
  assert.equal(port.turnOnQuickBattles(off, true).quickMoves, false);
  assert.equal(port.turnOnQuickBattles(off, true).quickStatus, false);
});

test('a config saved while Shadow aura was on by default turns it off once, then keeps the choice', () => {
  const on = port.normalizeSettings({ shadowAura: true });
  assert.equal(port.turnOffShadowAura(on, undefined).shadowAura, false);
  assert.equal(port.turnOffShadowAura(on, true).shadowAura, true);
});

test('fast-forward is held at 4x unless chosen, and the default leaves it to the game', () => {
  const env = settings => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port');
  const saved = [process.env.COLO_FAST_FORWARD, process.env.COLO_FAST_FORWARD_SPEED];
  delete process.env.COLO_FAST_FORWARD;
  delete process.env.COLO_FAST_FORWARD_SPEED;
  try {
    assert.equal(port.normalizeSettings({}).fastForward, 'hold');
    assert.equal(port.normalizeSettings({}).fastForwardSpeed, 4);
    assert.equal(env({}).COLO_FAST_FORWARD, undefined);
    assert.equal(env({}).COLO_FAST_FORWARD_SPEED, undefined);
    assert.equal(env({ fastForward: 'toggle' }).COLO_FAST_FORWARD, 'toggle');
    assert.equal(env({ fastForward: 'sideways' }).COLO_FAST_FORWARD, undefined);
    // the Settings list saves its value as text
    assert.equal(env({ fastForwardSpeed: '3' }).COLO_FAST_FORWARD_SPEED, '3');
    assert.equal(env({ fastForwardSpeed: '8' }).COLO_FAST_FORWARD_SPEED, '8');
    assert.equal(env({ fastForwardSpeed: '4' }).COLO_FAST_FORWARD_SPEED, undefined);
    assert.equal(port.normalizeSettings({ fastForwardSpeed: '5' }).fastForwardSpeed, 4);
  } finally {
    if (saved[0] !== undefined) process.env.COLO_FAST_FORWARD = saved[0];
    if (saved[1] !== undefined) process.env.COLO_FAST_FORWARD_SPEED = saved[1];
  }
});

test('text speed is the game\'s own unless Fast or Instant is chosen, in both games', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_TEXT_SPEED;
  delete process.env.COLO_TEXT_SPEED;
  try {
    assert.equal(port.normalizeSettings({}).textSpeed, 'normal');
    assert.equal(env({}).COLO_TEXT_SPEED, undefined, 'normal leaves it to the game');
    assert.equal(env({ textSpeed: 'normal' }).COLO_TEXT_SPEED, undefined);
    assert.equal(env({ textSpeed: 'fast' }).COLO_TEXT_SPEED, 'fast');
    assert.equal(env({ textSpeed: 'instant' }, { game: 'xd' }).COLO_TEXT_SPEED, 'instant');
    for (const speed of ['slow', 2, null, true]) assert.equal(port.normalizeSettings({ textSpeed: speed }).textSpeed, 'normal', String(speed));
  } finally {
    if (saved !== undefined) process.env.COLO_TEXT_SPEED = saved;
  }
});

test('sound effects speed up with fast-forward only when turned on', () => {
  const env = settings => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port');
  const saved = process.env.COLO_FAST_FORWARD_SOUND;
  delete process.env.COLO_FAST_FORWARD_SOUND;
  try {
    assert.equal(port.normalizeSettings({}).fastForwardSounds, false);
    assert.equal(env({}).COLO_FAST_FORWARD_SOUND, undefined);
    assert.equal(port.normalizeSettings({ fastForwardSounds: true }).fastForwardSounds, true);
    assert.equal(env({ fastForwardSounds: true }).COLO_FAST_FORWARD_SOUND, '1');
  } finally {
    if (saved !== undefined) process.env.COLO_FAST_FORWARD_SOUND = saved;
  }
});

test('the Shadow Pokémon Lab alarm is muted only when turned on, and only in Colosseum', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_MUTE_ALARM;
  delete process.env.COLO_MUTE_ALARM;
  try {
    assert.equal(port.normalizeSettings({}).muteAlarm, false);
    assert.equal(env({}).COLO_MUTE_ALARM, undefined, 'off leaves the game as it is');
    assert.equal(port.normalizeSettings({ muteAlarm: true }).muteAlarm, true);
    assert.equal(port.normalizeSettings({ muteAlarm: 'yes' }).muteAlarm, false);
    assert.equal(env({ muteAlarm: true }).COLO_MUTE_ALARM, '1');
    assert.equal(env({ muteAlarm: true }, { game: 'xd' }).COLO_MUTE_ALARM, undefined, 'XD has no such alarm');
    assert.equal(games.supports('colosseum', 'muteAlarm'), true);
    assert.equal(games.supports('xd', 'muteAlarm'), false);
  } finally {
    if (saved !== undefined) process.env.COLO_MUTE_ALARM = saved;
  }
});

test('choosing starters is on unless turned off, and on leaves it to the game', () => {
  const env = settings => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port');
  const saved = process.env.COLO_CHOOSE_STARTERS;
  delete process.env.COLO_CHOOSE_STARTERS;
  try {
    assert.equal(port.normalizeSettings({}).chooseStarters, true);
    assert.equal(env({}).COLO_CHOOSE_STARTERS, undefined);
    assert.equal(env({ chooseStarters: true }).COLO_CHOOSE_STARTERS, undefined);
    assert.equal(env({ chooseStarters: false }).COLO_CHOOSE_STARTERS, '0');
  } finally {
    if (saved !== undefined) process.env.COLO_CHOOSE_STARTERS = saved;
  }
});

test('the Move Relearner is on unless turned off', () => {
  assert.equal(port.normalizeSettings({}).moveRelearner, true);
  assert.equal(port.normalizeSettings({ moveRelearner: true }).moveRelearner, true);
  assert.equal(port.normalizeSettings({ moveRelearner: false }).moveRelearner, false);
});

test('Walk through Rui (Jovi in XD) is on unless turned off, in both games', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_PARTNER_PASS;
  delete process.env.COLO_PARTNER_PASS;
  try {
    assert.equal(port.normalizeSettings({}).partnerPass, true);
    assert.equal(env({}).COLO_PARTNER_PASS, undefined);
    assert.equal(env({ partnerPass: true }).COLO_PARTNER_PASS, undefined);
    assert.equal(env({ partnerPass: false }).COLO_PARTNER_PASS, '0');
    assert.equal(env({ partnerPass: false }, { game: 'xd' }).COLO_PARTNER_PASS, '0', 'XD walks through Jovi');
    assert.equal(env({}, { game: 'xd' }).COLO_PARTNER_PASS, undefined);
  } finally {
    if (saved !== undefined) process.env.COLO_PARTNER_PASS = saved;
  }
});

test('Mt. Battle\'s advance question is skipped only when turned on, and only in Colosseum', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_SKIP_MT_BATTLE_QUESTION;
  delete process.env.COLO_SKIP_MT_BATTLE_QUESTION;
  try {
    assert.equal(port.normalizeSettings({}).skipMtBattleQuestion, false);
    assert.equal(env({}).COLO_SKIP_MT_BATTLE_QUESTION, undefined, 'off leaves the question as it is');
    assert.equal(port.normalizeSettings({ skipMtBattleQuestion: 'yes' }).skipMtBattleQuestion, false);
    assert.equal(env({ skipMtBattleQuestion: true }).COLO_SKIP_MT_BATTLE_QUESTION, '1');
    assert.equal(env({ skipMtBattleQuestion: true }, { game: 'xd' }).COLO_SKIP_MT_BATTLE_QUESTION, undefined, 'XD\'s Mt. Battle asks nothing');
    assert.equal(require('../src/games').supports('xd', 'mtBattleQuestion'), false);
  } finally {
    if (saved !== undefined) process.env.COLO_SKIP_MT_BATTLE_QUESTION = saved;
  }
});

test('Split-screen co-op is on unless turned off, with player 2\'s hero, layout and controls, in both games', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const keys = ['COLO_COOP', 'COLO_COOP_HERO', 'COLO_COOP_SPLIT', 'COLO_COOP_PADS'];
  const saved = keys.map(key => process.env[key]);
  for (const key of keys) delete process.env[key];
  try {
    const normal = port.normalizeSettings({});
    assert.equal(normal.coop, true);
    assert.equal(normal.coopHero, 'auto');
    assert.equal(normal.coopSplit, 'side');
    assert.equal(normal.coopPads, 'controllers');
    assert.equal(port.normalizeSettings({ coopHero: 'mewtwo', coopSplit: 'diagonal', coopPads: 'mouse' }).coopHero, 'auto');
    assert.equal(env({}).COLO_COOP, '1');
    assert.equal(env({}).COLO_COOP_HERO, undefined);
    assert.equal(env({ coop: false }).COLO_COOP, '0');
    const chosen = env({ coopHero: 'leaf', coopSplit: 'stacked', coopPads: 'keyboard' });
    assert.equal(chosen.COLO_COOP_HERO, 'leaf');
    assert.equal(chosen.COLO_COOP_SPLIT, 'stacked');
    assert.equal(chosen.COLO_COOP_PADS, 'keyboard');
    const xd = env({ coopHero: 'michael', coopSplit: 'stacked', coopPads: 'keyboard' }, { game: 'xd' });
    assert.equal(xd.COLO_COOP, '1');
    assert.equal(xd.COLO_COOP_HERO, 'michael');
    assert.equal(xd.COLO_COOP_SPLIT, 'stacked');
    assert.equal(xd.COLO_COOP_PADS, 'keyboard');
  } finally {
    keys.forEach((key, i) => { if (saved[i] !== undefined) process.env[key] = saved[i]; });
  }
});

test('Pokemon sizes are off unless turned on, in Colosseum and XD', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_POKEMON_SIZES;
  delete process.env.COLO_POKEMON_SIZES;
  try {
    assert.equal(port.normalizeSettings({}).pokemonSizes, false);
    assert.equal(env({}, { game: 'xd' }).COLO_POKEMON_SIZES, undefined, 'unset is off in the game');
    assert.equal(env({ pokemonSizes: true }, { game: 'xd' }).COLO_POKEMON_SIZES, '1');
    assert.equal(env({ pokemonSizes: true }).COLO_POKEMON_SIZES, '1', 'Colosseum too');
  } finally {
    if (saved !== undefined) process.env.COLO_POKEMON_SIZES = saved;
  }
});

test('Shadow aura is off unless turned on, in Colosseum and XD, and the game is told either way', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_SHADOW_AURA;
  delete process.env.COLO_SHADOW_AURA;
  try {
    assert.equal(port.normalizeSettings({}).shadowAura, false);
    assert.equal(env({}).COLO_SHADOW_AURA, '0', 'older Beta games were on when unset');
    assert.equal(env({ shadowAura: true }).COLO_SHADOW_AURA, '1');
    assert.equal(env({ shadowAura: true }, { game: 'xd' }).COLO_SHADOW_AURA, '1');
    assert.equal(env({ shadowAura: false }, { game: 'xd' }).COLO_SHADOW_AURA, '0');
  } finally {
    if (saved !== undefined) process.env.COLO_SHADOW_AURA = saved;
  }
});

test('Santa hats use the game calendar unless switched off in the launcher', () => {
  const saved = process.env.COLO_SANTA_HATS;
  process.env.COLO_SANTA_HATS = '1';
  try {
    assert.equal(port.normalizeSettings({}).santaHats, true);
    for (const game of ['colosseum', 'xd']) {
      const env = settings => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', { game });
      assert.equal(env({}).COLO_SANTA_HATS, undefined);
      assert.equal(env({ santaHats: false }).COLO_SANTA_HATS, '0');
      assert.equal(env({ santaHats: true }).COLO_SANTA_HATS, undefined);
    }
  } finally {
    if (saved === undefined) delete process.env.COLO_SANTA_HATS;
    else process.env.COLO_SANTA_HATS = saved;
  }
});

test('Battle lighting is on unless turned off, in Colosseum and XD', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_BATTLE_LIGHT;
  delete process.env.COLO_BATTLE_LIGHT;
  try {
    assert.equal(port.normalizeSettings({}).battleLighting, true);
    // the Pokémon that follows the player: off unless turned on, in both games
    assert.equal(port.normalizeSettings({}).pokemonFollow, false);
    assert.equal(env({}).COLO_FOLLOWER, undefined);
    assert.equal(env({}, { game: 'xd' }).COLO_FOLLOWER, undefined);
    assert.equal(env({ pokemonFollow: true }).COLO_FOLLOWER, '1');
    assert.equal(env({ pokemonFollow: true }, { game: 'xd' }).COLO_FOLLOWER, '1');
    assert.equal(env({}).COLO_BATTLE_LIGHT, undefined, 'unset is on in the game');
    assert.equal(env({ battleLighting: false }).COLO_BATTLE_LIGHT, '0');
    assert.equal(env({ battleLighting: false }, { game: 'xd' }).COLO_BATTLE_LIGHT, '0');
  } finally {
    if (saved !== undefined) process.env.COLO_BATTLE_LIGHT = saved;
  }
});

test('More Poké Spot Pokémon is on unless turned off, and is XD only', () => {
  const env = (settings, options) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', options);
  const saved = process.env.COLO_POKESPOT_POOL;
  delete process.env.COLO_POKESPOT_POOL;
  try {
    assert.equal(port.normalizeSettings({}).pokeSpotPool, true);
    assert.equal(env({}, { game: 'xd' }).COLO_POKESPOT_POOL, undefined, 'on leaves it to the game');
    assert.equal(env({ pokeSpotPool: false }, { game: 'xd' }).COLO_POKESPOT_POOL, '0');
    assert.equal(env({ pokeSpotPool: false }).COLO_POKESPOT_POOL, undefined, 'Colosseum has no Poké Spots');
  } finally {
    if (saved !== undefined) process.env.COLO_POKESPOT_POOL = saved;
  }
});

test('TMs by move name are on unless turned off, and on leaves it to the game', () => {
  const env = settings => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port');
  const saved = process.env.COLO_TM_NAMES;
  delete process.env.COLO_TM_NAMES;
  try {
    assert.equal(port.normalizeSettings({}).tmNames, true);
    assert.equal(env({}).COLO_TM_NAMES, undefined);
    assert.equal(env({ tmNames: true }).COLO_TM_NAMES, undefined);
    assert.equal(env({ tmNames: false }).COLO_TM_NAMES, '0');
    assert.equal(port.buildEnvironment(port.normalizeSettings({ tmNames: false }), 'disc', '/port', { game: 'xd' }).COLO_TM_NAMES, '0', 'XD has them too');
  } finally {
    if (saved !== undefined) process.env.COLO_TM_NAMES = saved;
  }
});

test('Choose your hero is on unless turned off, in both games', () => {
  const env = (settings, game) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', { game });
  const saved = { COLO_CHOOSE_HERO: process.env.COLO_CHOOSE_HERO, COLO_PLAYER: process.env.COLO_PLAYER };
  delete process.env.COLO_CHOOSE_HERO;
  delete process.env.COLO_PLAYER;
  try {
    assert.equal(port.normalizeSettings({}).chooseHero, true);
    assert.equal(env({}).COLO_CHOOSE_HERO, undefined, 'on leaves it to the game, which asks');
    assert.equal(env({ chooseHero: false }).COLO_CHOOSE_HERO, '0');
    assert.equal(env({ chooseHero: false }).COLO_PLAYER, undefined, 'the hero is the save\'s, never the launcher\'s');
    assert.equal(env({ chooseHero: false }, 'xd').COLO_CHOOSE_HERO, '0', 'XD asks too');
  } finally {
    for (const [key, value] of Object.entries(saved)) if (value !== undefined) process.env[key] = value;
  }
});

test('prize money and Poké Coupons are the original game\'s unless a multiplier is chosen, in both games', () => {
  const keys = { prizeMoney: 'COLO_PRIZE_MONEY', pokeCoupons: 'COLO_POKE_COUPONS' };
  const saved = Object.fromEntries(Object.values(keys).map(key => [key, process.env[key]]));
  for (const key of Object.values(keys)) delete process.env[key];
  const env = (settings, game) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', game ? { game } : undefined);
  try {
    for (const [setting, key] of Object.entries(keys)) {
      assert.equal(port.normalizeSettings({})[setting], 1, setting);
      assert.equal(env({})[key], undefined, `${setting}: x1 leaves it to the game`);
      assert.equal(env({ [setting]: 1 })[key], undefined, setting);
      assert.equal(env({ [setting]: '2' })[key], '2', `${setting}: the list saves a string`);
      assert.equal(env({ [setting]: '1.5' })[key], '1.5', setting);
      assert.equal(env({ [setting]: 5 }, 'xd')[key], '5', `${setting} in XD`);
      for (const odd of [4, 0, -2, 10, 'lots', null]) assert.equal(port.normalizeSettings({ [setting]: odd })[setting], 1, `${setting} ${odd}`);
    }
    assert.deepEqual([env({ prizeMoney: 3 }).COLO_POKE_COUPONS, env({ pokeCoupons: 3 }).COLO_PRIZE_MONEY], [undefined, undefined], 'each on its own');
  } finally {
    for (const [key, value] of Object.entries(saved)) if (value !== undefined) process.env[key] = value;
  }
});

test('Premier Balls for any ten balls are on unless turned off, in both games; off is the original rule', () => {
  const saved = process.env.COLO_PREMIER_BALLS;
  delete process.env.COLO_PREMIER_BALLS;
  const env = (settings, game) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', game ? { game } : undefined);
  try {
    assert.equal(port.normalizeSettings({}).premierBalls, true);
    assert.equal(env({}).COLO_PREMIER_BALLS, '1');
    assert.equal(env({}, 'xd').COLO_PREMIER_BALLS, '1', 'XD too');
    assert.equal(env({ premierBalls: false }).COLO_PREMIER_BALLS, undefined, 'off leaves the game as on the disc');
    assert.equal(env({ premierBalls: false }, 'xd').COLO_PREMIER_BALLS, undefined);
  } finally {
    if (saved !== undefined) process.env.COLO_PREMIER_BALLS = saved;
  }
});

test('nature mints are on unless turned off, in both games, whatever the battle rules', () => {
  const saved = process.env.COLO_MINTS;
  delete process.env.COLO_MINTS;
  const env = (settings, game) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', game ? { game } : undefined);
  try {
    assert.equal(port.normalizeSettings({}).mints, true);
    assert.equal(env({}).COLO_MINTS, '1');
    assert.equal(env({}, 'xd').COLO_MINTS, '1', 'XD too');
    assert.equal(env({ mints: false }).COLO_MINTS, undefined, 'off: no mints sold, and using one does nothing');
    assert.equal(env({ mints: false }, 'xd').COLO_MINTS, undefined);
  } finally {
    if (saved !== undefined) process.env.COLO_MINTS = saved;
  }
});

test('Infinite TMs, historical TMs, Exp All and C-Stick movement default off in supported games', () => {
  const keys = { infiniteTms: 'COLO_INFINITE_TMS', historicalTms: 'COLO_HISTORICAL_TMS', cstickMove: 'COLO_CSTICK_MOVE' };
  const saved = Object.fromEntries([...Object.values(keys), 'COLO_EXP_ALL'].map(key => [key, process.env[key]]));
  for (const key of [...Object.values(keys), 'COLO_EXP_ALL']) delete process.env[key];
  const env = (settings, game) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', game ? { game } : undefined);
  try {
    for (const [setting, key] of Object.entries(keys)) {
      assert.equal(port.normalizeSettings({})[setting], false, setting);
      assert.equal(env({})[key], undefined, setting);
      assert.equal(env({ [setting]: false })[key], undefined, setting);
      assert.equal(env({ [setting]: true })[key], '1', setting);
      assert.equal(env({ [setting]: true }, 'xd')[key], setting === 'cstickMove' ? undefined : '1', `XD and ${setting}`);
    }
    // Exp All: off unless turned on, and then the rest of the party's share, half unless set
    assert.equal(port.normalizeSettings({}).expAll, false);
    assert.equal(port.normalizeSettings({}).expAllShare, 0.5);
    assert.equal(env({}).COLO_EXP_ALL, undefined);
    assert.equal(env({ expAll: false, expAllShare: 1 }).COLO_EXP_ALL, undefined);
    assert.equal(env({ expAll: true }).COLO_EXP_ALL, '0.50');
    assert.equal(env({ expAll: true }, 'xd').COLO_EXP_ALL, '0.50', 'XD too');
    assert.equal(env({ expAll: true, expAllShare: '0.25' }).COLO_EXP_ALL, '0.25');
    assert.equal(env({ expAll: true, expAllShare: 1 }).COLO_EXP_ALL, '1.00');
    assert.equal(port.normalizeSettings({ expAllShare: 0.33 }).expAllShare, 0.35, 'to a twentieth');
    assert.equal(port.normalizeSettings({ expAllShare: 3 }).expAllShare, 1);
    assert.equal(port.normalizeSettings({ expAllShare: 0 }).expAllShare, 0.05);
    assert.equal(port.normalizeSettings({ expAllShare: 'most' }).expAllShare, 0.5);
    // a player who turned Exp All on before the slider has only expAll: true saved: it stays on, at 0.5
    const before = port.normalizeSettings(JSON.parse(JSON.stringify({ expAll: true, infiniteTms: true })));
    assert.equal(before.expAll, true, 'stays on');
    assert.equal(before.expAllShare, 0.5, 'at the default share');
    assert.equal(env({ expAll: true, infiniteTms: true }).COLO_EXP_ALL, '0.50');
    assert.deepEqual(port.normalizeSettings(before), before, 'and saving it again keeps both');
    assert.equal(port.normalizeSettings({ ...before, expAllShare: '0.5' }).expAllShare, 0.5, 'the slider saves a string');
    // one who had it off keeps it off, the slider at 0.5 for when they turn it on
    assert.equal(port.normalizeSettings({ expAll: false }).expAll, false);
    assert.equal(port.normalizeSettings({ expAll: false }).expAllShare, 0.5);
  } finally {
    for (const [key, value] of Object.entries(saved)) if (value !== undefined) process.env[key] = value;
  }
});

test('Skipping the level-up move prompt is off unless turned on, in both games', () => {
  const saved = process.env.COLO_SKIP_MOVE_PROMPT;
  delete process.env.COLO_SKIP_MOVE_PROMPT;
  const env = (settings, game) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', game ? { game } : undefined);
  try {
    assert.equal(port.normalizeSettings({}).skipMovePrompt, false);
    assert.equal(env({}).COLO_SKIP_MOVE_PROMPT, undefined, 'off: the game asks, as on the disc');
    assert.equal(env({ skipMovePrompt: false }).COLO_SKIP_MOVE_PROMPT, undefined);
    assert.equal(env({ skipMovePrompt: true }).COLO_SKIP_MOVE_PROMPT, '1');
    assert.equal(env({ skipMovePrompt: true }, 'xd').COLO_SKIP_MOVE_PROMPT, '1', 'XD too');
    assert.equal(port.normalizeSettings({ skipMovePrompt: 'yes' }).skipMovePrompt, true);
  } finally {
    if (saved !== undefined) process.env.COLO_SKIP_MOVE_PROMPT = saved;
  }
});

test('Healing after each battle is off unless turned on, in both games', () => {
  const saved = process.env.COLO_HEAL_AFTER_BATTLE;
  delete process.env.COLO_HEAL_AFTER_BATTLE;
  const env = (settings, game) => port.buildEnvironment(port.normalizeSettings(settings), 'disc', '/port', game ? { game } : undefined);
  try {
    assert.equal(port.normalizeSettings({}).healAfterBattle, false);
    assert.equal(env({}).COLO_HEAL_AFTER_BATTLE, undefined, 'off: the party stays as the battle left it, as on the disc');
    assert.equal(env({ healAfterBattle: false }).COLO_HEAL_AFTER_BATTLE, undefined);
    assert.equal(env({ healAfterBattle: true }).COLO_HEAL_AFTER_BATTLE, '1');
    assert.equal(env({ healAfterBattle: true }, 'xd').COLO_HEAL_AFTER_BATTLE, '1', 'XD too');
  } finally {
    if (saved !== undefined) process.env.COLO_HEAL_AFTER_BATTLE = saved;
  }
});

test('HD models are on unless turned off, and on leaves it to the game', () => {
  const env = hdModels => port.buildEnvironment(port.normalizeSettings({ hdModels }), 'disc', '/port').COLO_HD_MODELS;
  const saved = process.env.COLO_HD_MODELS;
  delete process.env.COLO_HD_MODELS;
  try {
    assert.equal(port.normalizeSettings({}).hdModels, true);
    assert.equal(env(undefined), undefined);
    assert.equal(env(true), undefined);
    assert.equal(env(false), '0');
  } finally { if (saved !== undefined) process.env.COLO_HD_MODELS = saved; }
});

test('battle speeds saved before the slider keep their speed, and Skip becomes the switch', () => {
  const saved = battleSpeed => {
    const { battleSpeed: speed, skipBattleAnimations: skip } = port.normalizeSettings({ battleSpeed });
    return [speed, skip];
  };
  assert.deepEqual(saved('normal'), [1, false]);
  assert.deepEqual(saved('2'), [2, false]);
  assert.deepEqual(saved('4'), [4, false]);
  assert.deepEqual(saved('8'), [5, false]);
  assert.deepEqual(saved('skip'), [1.5, true]);
  // Read again after saving, so Skip does not undo itself.
  const once = port.normalizeSettings({ battleSpeed: 'skip' });
  assert.deepEqual(port.normalizeSettings(once).skipBattleAnimations, true);
  assert.equal(port.normalizeSettings({ ...once, skipBattleAnimations: false }).skipBattleAnimations, false);
});

test('HD text stays unset by default: any other value names a glyph file', () => {
  const env = hdText => port.buildEnvironment(port.normalizeSettings({ hdText }), 'disc', '/port').COLO_HD_TEXT;
  const saved = process.env.COLO_HD_TEXT;
  delete process.env.COLO_HD_TEXT;
  try {
    assert.equal(env('on'), undefined);
    assert.equal(env('upscaled'), 'upscaled');
    assert.equal(env('off'), '0');
  } finally { if (saved !== undefined) process.env.COLO_HD_TEXT = saved; }
});

test('custom textures win over the HD textures, and work without them', t => {
  const root = temporary(t);
  const custom = path.join(root, 'custom');
  const settings = port.normalizeSettings({});
  assert.deepEqual(port.texturePackFolders(settings, '/port', custom), [path.join('/port', 'mods', 'textures')]);
  fs.mkdirSync(path.join(custom, 'pack'), { recursive: true });
  fs.writeFileSync(path.join(custom, 'pack', 'tex1_64x64_abc_6.png'), 'png');
  assert.deepEqual(port.texturePackFolders(settings, '/port', custom), [custom, path.join('/port', 'mods', 'textures')]);
  assert.deepEqual(port.texturePackFolders({ ...settings, textures: false }, '/port', custom), [custom]);
});

test('the HD pack counts once its marker names the pinned pack', t => {
  const root = temporary(t);
  const folder = path.join(port.texturePackDirectory(root), port.TEXTURE_PACK.folder);
  fs.mkdirSync(folder, { recursive: true });
  assert.equal(port.texturePackInstalled(root), false);
  fs.writeFileSync(path.join(folder, '.release'), JSON.stringify({ sha256: 'another pack' }));
  assert.equal(port.texturePackInstalled(root), false);
  assert.equal(port.hdVisualsInstalled(root, { textures: true }), false);
  assert.equal(port.hdVisualsInstalled(root, { textures: false }), true);
  fs.writeFileSync(path.join(folder, '.release'), JSON.stringify({ sha256: port.TEXTURE_PACK.sha256 }));
  assert.equal(port.texturePackInstalled(root), false, 'the pack, but not yet the patch of images fixed since');
  fs.writeFileSync(path.join(folder, '.release'), JSON.stringify({ sha256: port.TEXTURE_PACK.sha256, patch: 'an older patch' }));
  assert.equal(port.texturePackInstalled(root), false);
  fs.writeFileSync(path.join(folder, '.release'), JSON.stringify({ sha256: port.TEXTURE_PACK.sha256, patch: port.TEXTURE_PACK.patch.sha256 }));
  assert.equal(port.texturePackInstalled(root), true);
});

test('a game folder holds the port and the decomp it builds from', t => {
  const root = temporary(t);
  assert.equal(port.isPort(root), false);
  for (const file of ['build.sh', 'run.sh', path.join('tools', 'befix.py')]) {
    fs.mkdirSync(path.dirname(path.join(root, file)), { recursive: true });
    fs.writeFileSync(path.join(root, file), '');
  }
  assert.equal(port.isPort(root), false);
  fs.mkdirSync(path.join(root, 'deps', 'pkmn-colosseum'), { recursive: true });
  fs.writeFileSync(path.join(root, 'deps', 'pkmn-colosseum', 'configure.py'), '');
  assert.equal(port.isPort(root), true);
});

test('the game is one build, and starts in its folder with the disc named', () => {
  assert.equal(port.binaryPath('/game', 'linux'), path.join('/game', 'build', 'colosseum'));
  assert.equal(port.binaryPath('/game', 'win32'), path.join('/game', 'build', 'colosseum.exe'));
  const start = port.gameRunCommand('/game', '/my/disc.iso', 'linux', { HOME: '/home/player' });
  assert.deepEqual([start.command, start.args, start.cwd], [port.binaryPath('/game', 'linux'), ['/my/disc.iso'], '/game']);
});

test('on Linux the game starts with the system\'s libdrm_amdgpu preloaded, after what LD_PRELOAD holds', () => {
  const lib = '/usr/lib/libdrm_amdgpu.so.1';
  assert.equal(port.gameRunCommand('/game', 'd.iso', 'linux', { HOME: '/h' }, lib).env.LD_PRELOAD, lib);
  const steam = 'ubuntu12_32/gameoverlayrenderer.so:ubuntu12_64/gameoverlayrenderer.so';
  assert.equal(port.gameRunCommand('/game', 'd.iso', 'linux', { LD_PRELOAD: steam }, lib).env.LD_PRELOAD, `${steam}:${lib}`);
  // A player's own preload of it stands, and no system copy leaves the environment as it is.
  const own = { LD_PRELOAD: '/usr/lib64/libdrm_amdgpu.so.1' };
  assert.equal(port.gameRunCommand('/game', 'd.iso', 'linux', own, lib).env, own);
  const none = { HOME: '/h' };
  assert.equal(port.gameRunCommand('/game', 'd.iso', 'linux', none, null).env, none);
  assert.equal('LD_PRELOAD' in port.gameRunCommand('/game', 'd.iso', 'darwin', { HOME: '/h' }, lib).env, false);
});

test('the system\'s libdrm_amdgpu is one for this processor, or none', () => {
  const found = port.systemLibdrmAmdgpu('x64');
  if (found) {
    const header = fs.readFileSync(found).subarray(0, 20);
    assert.equal(header[4], 2);
    assert.equal(header.readUInt16LE(18), 0x3e);
  }
  assert.equal(port.systemLibdrmAmdgpu('ia32'), null);
});

test('builds run the launcher\'s script, through MSYS2\'s shell on Windows', t => {
  const unix = port.buildCommand('/game', 'linux', {});
  assert.equal(unix.command, '/bin/sh');
  assert.equal(path.basename(unix.args[0]), 'build-colosseum.sh');
  assert.equal(unix.args[1], '/game');
  const root = temporary(t);
  const msys = path.join(root, 'msys64');
  fs.mkdirSync(path.join(msys, 'usr', 'bin'), { recursive: true });
  fs.writeFileSync(path.join(msys, 'usr', 'bin', 'bash.exe'), '');
  const windows = port.buildCommand('C:\\game', 'win32', { MSYS2_ROOT: msys, Path: 'C:\\WINDOWS' });
  assert.equal(windows.command, path.join(msys, 'usr', 'bin', 'bash.exe'));
  assert.equal(windows.argv0, 'bash');
  assert.equal(windows.env.MSYSTEM, 'MINGW64');
  assert.equal(windows.env.COLO_BUILD_ROOT, 'C:\\game');
  assert.equal(path.basename(windows.env.COLO_BUILD_SCRIPT), 'build-colosseum.sh');
  assert.throws(() => port.buildCommand('C:\\game', 'win32', { MSYS2_ROOT: path.join(root, 'none') }), /build tools are missing/);
});

test('Windows builds keep paths with apostrophes off MSYS2 bash\'s command line', t => {
  const { spawnSync } = require('node:child_process');
  const root = temporary(t);
  const msys = path.join(root, "Alex'", 'msys64');
  const scripts = path.join(root, "Alex'", 'Colosseum Launcher', 'scripts');
  const gameRoot = path.join(root, "Alex'", 'Colosseum Game');
  fs.mkdirSync(path.join(msys, 'usr', 'bin'), { recursive: true });
  fs.mkdirSync(scripts, { recursive: true });
  fs.mkdirSync(gameRoot, { recursive: true });
  fs.writeFileSync(path.join(msys, 'usr', 'bin', 'bash.exe'), '');
  const scriptFile = path.join(scripts, 'build-colosseum.sh');
  fs.writeFileSync(scriptFile, 'printf "script=%s\\nroot=%s\\n" "$0" "$1"\n');
  port.useLauncherScripts(scripts);
  t.after(() => port.useLauncherScripts(null));
  const cmd = port.buildCommand(gameRoot, 'win32', { MSYS2_ROOT: msys, Path: 'C:\\WINDOWS' });
  assert.equal(cmd.command, path.join(msys, 'usr', 'bin', 'bash.exe'));
  assert.equal(cmd.argv0, 'bash');
  assert.ok(!cmd.args.some(arg => arg.includes("Alex'") || arg.includes(msys) || arg.includes(gameRoot) || arg.includes(scriptFile)));
  assert.equal(cmd.env.COLO_BUILD_SCRIPT, scriptFile);
  assert.equal(cmd.env.COLO_BUILD_ROOT, gameRoot);
  if (process.platform !== 'win32') {
    const bin = path.join(root, 'bin');
    fs.mkdirSync(bin);
    fs.writeFileSync(path.join(bin, 'cygpath'), '#!/bin/sh\nprintf "%s\\n" "$2"\n', { mode: 0o755 });
    const run = spawnSync('/bin/sh', cmd.args, {
      argv0: cmd.argv0,
      env: { PATH: `${bin}:${process.env.PATH}`, COLO_BUILD_SCRIPT: cmd.env.COLO_BUILD_SCRIPT, COLO_BUILD_ROOT: cmd.env.COLO_BUILD_ROOT },
      encoding: 'utf8',
    });
    assert.equal(run.status, 0, run.stderr);
    assert.equal(run.stdout, `script=${scriptFile}\nroot=${gameRoot}\n`);
  }
});

test('Windows build retries reach the single-job settings that worked on the portable launcher for both games', async t => {
  const { buildSteadily } = require('../src/build-tools');
  const msys = path.join(temporary(t), 'msys64');
  fs.mkdirSync(path.join(msys, 'usr', 'bin'), { recursive: true });
  fs.writeFileSync(path.join(msys, 'usr', 'bin', 'bash.exe'), '');
  const base = { MSYS2_ROOT: msys, Path: 'C:\\WINDOWS' };
  for (const game of ['colosseum', 'xd']) {
    const attempts = [];
    await buildSteadily(async jobs => {
      const env = port.buildCommand('C:\\game', 'win32', { ...base, JOBS: String(jobs) }, game).env;
      attempts.push([env.JOBS, env.PYTHON]);
      assert.equal(env.COLO_GAME, game === 'xd' ? 'xd' : undefined);
      if (jobs > 1) throw Object.assign(new Error('GCC crashed'), {
        output: [`C:/tools/include/avxintrin.h:${1151 + jobs}:1: internal compiler error: Segmentation fault`]
      });
    }, { jobs: 21 });
    assert.deepEqual(attempts, [
      ['21', 'python3 -X utf8 -X cpu_count=21'],
      ['6', 'python3 -X utf8 -X cpu_count=6'],
      ['2', 'python3 -X utf8 -X cpu_count=2'],
      ['1', 'python3 -X utf8 -X cpu_count=1']
    ]);
  }
  const custom = { ...base, PYTHON: 'python -B', JOBS: '2' };
  assert.equal(port.buildCommand('C:\\game', 'win32', custom).env.PYTHON, 'python -B -X cpu_count=2');
  assert.equal(custom.PYTHON, 'python -B');
  assert.equal(port.buildCommand('/game', 'linux', custom).env.PYTHON, 'python -B');
  for (const JOBS of [undefined, '0', '2 -c unexpected'])
    assert.equal(port.buildCommand('C:\\game', 'win32', { ...base, JOBS }).env.PYTHON, undefined);
});

test('the texture installer gets the pinned pack', () => {
  const { args } = port.textureCommand('/game', 'linux', {});
  assert.equal(path.basename(args[0]), 'install-textures.py');
  assert.deepEqual(args.slice(1), [path.join('/game', 'mods', 'textures'), port.TEXTURE_PACK.url, port.TEXTURE_PACK.sha256,
    String(port.TEXTURE_PACK.size), port.TEXTURE_PACK.folder,
    '--patch', port.TEXTURE_PACK.patch.url, port.TEXTURE_PACK.patch.sha256, String(port.TEXTURE_PACK.patch.size)]);
  assert.match(port.TEXTURE_PACK.sha256, /^[a-f0-9]{64}$/);
  assert.match(port.TEXTURE_PACK.url, /^https:\/\//);
});

test('Battle Revolution HD textures: no switch of their own (HD textures covers them), their own installer and folder, read after the HD pack', t => {
  assert.equal('pbrTextures' in port.normalizeSettings({ pbrTextures: true }), false);
  const work = path.join(temporary(t), 'battle-revolution');
  const pack = port.PBR_TEXTURE_PACK;
  const { args, cwd } = port.pbrTextureCommand(work, 'linux', {});
  assert.equal(path.basename(args[0]), 'install-textures.py');
  assert.deepEqual(args.slice(1), [path.join(work, 'textures'), pack.url, pack.sha256, String(pack.size), pack.folder]);
  assert.equal(cwd, work);
  assert.match(pack.sha256, /^[a-f0-9]{64}$/);
  assert.match(pack.url, /^https:\/\//);
  // installed once its marker names the pinned pack
  assert.equal(port.pbrTexturesInstalled(work), false);
  const folder = port.pbrTextureFolder(work);
  fs.mkdirSync(folder, { recursive: true });
  fs.writeFileSync(path.join(folder, '.release'), JSON.stringify({ sha256: 'an older pack' }));
  assert.equal(port.pbrTexturesInstalled(work), false);
  fs.writeFileSync(path.join(folder, '.release'), JSON.stringify({ sha256: pack.sha256 }));
  assert.equal(port.pbrTexturesInstalled(work), true);
  const settings = port.normalizeSettings({});
  assert.deepEqual(port.texturePackFolders(settings, '/port', null, folder), [path.join('/port', 'mods', 'textures'), folder]);
  assert.deepEqual(port.texturePackFolders({ ...settings, textures: false }, '/port', null, folder), [folder]);
  const env = port.buildEnvironment({ ...settings, textures: false }, '/disc.iso', '/port', { pbrTextures: folder });
  assert.equal(env.SMS_TEXTURE_PACKS, folder);
});

test('3DS HD textures: no switch of their own, their own pack and folder, read after Battle Revolution\'s', t => {
  assert.equal('usumTextures' in port.normalizeSettings({ usumTextures: true }), false);
  const work = path.join(temporary(t), 'usum-models');
  const pack = port.USUM_TEXTURE_PACK;
  assert.notEqual(pack.folder, port.PBR_TEXTURE_PACK.folder);
  assert.match(pack.sha256, /^[a-f0-9]{64}$/);
  assert.match(pack.url, /^https:\/\//);
  const { args, cwd } = port.pbrTextureCommand(work, 'linux', {}, pack);
  assert.deepEqual(args.slice(1), [path.join(work, 'textures'), pack.url, pack.sha256, String(pack.size), pack.folder]);
  assert.equal(cwd, work);
  assert.equal(port.pbrTexturesInstalled(work, pack), false);
  const folder = port.pbrTextureFolder(work, pack);
  fs.mkdirSync(folder, { recursive: true });
  fs.writeFileSync(path.join(folder, '.release'), JSON.stringify({ sha256: pack.sha256 }));
  assert.equal(port.pbrTexturesInstalled(work, pack), true);
  assert.equal(port.pbrTexturesInstalled(work), false);
  const settings = { ...port.normalizeSettings({}), textures: false };
  assert.deepEqual(port.texturePackFolders(settings, '/port', null, '/pbr', folder), ['/pbr', folder]);
  assert.deepEqual(port.texturePackFolders(settings, '/port', null, null, folder), [folder]);
  const env = port.buildEnvironment(settings, '/disc.iso', '/port', { pbrTextures: '/pbr', usumTextures: folder });
  assert.equal(env.SMS_TEXTURE_PACKS, ['/pbr', folder].join(';'));
});

test('a Windows folder too deep to build in is found before the build, with what to do', () => {
  assert.equal(port.longPathProblem('/game', { platform: 'linux' }), null);
  assert.equal(port.longPathProblem('C:\\Games\\game', { platform: 'win32' }), null);
  const folder = `C:\\${'long\\'.repeat(40)}x`;
  const problem = port.longPathProblem(`${folder}\\game`, { platform: 'win32', folder, msys: `${folder}\\msys64` });
  assert.equal(problem.folder, folder);
  assert.ok(problem.length > problem.limit);
  assert.match(problem.message, /C:\\Games/);
  const usb = path.win32.join(folder, 'Colosseum-Launcher-Portable');
  const portable = port.longPathProblem(usb + '\\game', { platform: 'win32', folder: usb, portable: true });
  assert.match(portable.message, /Colosseum-Launcher-Portable/);
});

test('a Windows folder with an & in its path is found before the build, with what to do', () => {
  assert.equal(port.pathCharacterProblem('/Games & Stuff/game', { platform: 'linux' }), null);
  assert.equal(port.pathCharacterProblem('C:\\Games\\Colosseum Game', { platform: 'win32' }), null);
  const folder = 'E:\\Recomp & Decomp Games\\Colosseum Launcher\\Game';
  const problem = port.pathCharacterProblem(`${folder}\\Colosseum Game.releases\\1988204-abcd`, { platform: 'win32', folder });
  assert.equal(problem.kind, 'characters');
  assert.equal(problem.folder, folder);
  assert.deepEqual(problem.characters, ['&']);
  assert.match(problem.message, /folder holding the setup files's path has & in it/);
  assert.match(problem.message, /C:\\Games/);
  const caret = port.pathCharacterProblem('C:\\a^b\\x & y\\game', { platform: 'win32', folder: 'C:\\a^b\\x & y' });
  assert.deepEqual(caret.characters, ['^', '&']);
  // Only the game folder below the chosen one has it: that folder is the one shown.
  const below = port.pathCharacterProblem('C:\\Games\\Me & You\\game', { platform: 'win32', folder: 'C:\\Games' });
  assert.equal(below.folder, 'C:\\Games\\Me & You\\game');
  assert.match(below.message, /^The game folder's path/);
  const portable = port.pathCharacterProblem('D:\\A&B\\Colosseum-Launcher-Portable\\game',
    { platform: 'win32', folder: 'D:\\A&B\\Colosseum-Launcher-Portable', portable: true });
  assert.match(portable.message, /^The Colosseum-Launcher-Portable folder's path/);
});

test('a Windows game folder with letters outside ASCII stops a game that cannot link there, before the build', t => {
  // gamerkyle123's (issue 215): the portable launcher in E:\Recomps\Gamecube\Pokémon Colosseum.
  const base = fs.mkdtempSync(path.join(os.tmpdir(), 'colo-non-ascii-'));
  t.after(() => fs.rmSync(base, { recursive: true, force: true }));
  const folder = path.join(base, 'Pokémon Colosseum', 'Colosseum-Launcher-Portable');
  const root = path.join(folder, 'game');
  fs.mkdirSync(path.join(root, 'tools'), { recursive: true });
  const linkPy = path.join(root, 'tools', 'link.py');
  // Not checked out yet, or not Windows: nothing to say.
  assert.equal(port.nonAsciiPathProblem(root, { platform: 'win32', folder, portable: true }), null);
  fs.writeFileSync(linkPy, "r = subprocess.run(['g++', '@' + L + '/cmd.rsp'], capture_output=True)\n");
  assert.equal(port.nonAsciiPathProblem(root, { platform: 'linux', folder, portable: true }), null);
  const problem = port.nonAsciiPathProblem(root, { platform: 'win32', folder, portable: true });
  assert.equal(problem.kind, 'non-ascii');
  assert.deepEqual(problem.characters, ['é']);
  assert.match(problem.message, /^The Colosseum-Launcher-Portable folder's path has é in it, and this version of the game can't be built there on Windows/);
  assert.match(problem.message, /Move the launcher and its Colosseum-Launcher-Portable folder together to .+ C:\\Games/);
  assert.match(port.nonAsciiPathProblem(root, { platform: 'win32', folder: root }).message, /^The game folder's path has é/);
  assert.match(port.nonAsciiPathProblem(root, { platform: 'win32', folder: path.join(base, 'Pokémon Colosseum') }).message,
    /^The folder holding the setup files's path has é in it.+Setup files in Settings/);
  // A game that links from its own folder builds there; so does any game in a plain folder.
  fs.writeFileSync(linkPy, "link_cwd = P\nr = subprocess.run(['g++', '@' + L + '/cmd.rsp'], cwd=link_cwd)\n");
  assert.equal(port.nonAsciiPathProblem(root, { platform: 'win32', folder, portable: true }), null);
  assert.equal(port.nonAsciiPathProblem('C:\\Games\\Colosseum Game', { platform: 'win32' }), null);
});

test('launcher updates stay on Stable unless a known channel is chosen', () => {
  assert.equal(port.normalizeSettings({}).updateChannel, 'stable');
  assert.equal(port.normalizeSettings({ updateChannel: 'beta' }).updateChannel, 'beta');
  assert.equal(port.normalizeSettings({ updateChannel: 'pr-12' }).updateChannel, 'pr-12');
  assert.equal(port.normalizeSettings({ updateChannel: 'nightly' }).updateChannel, 'stable');
});

test('a playable install is the one with a game built', t => {
  const root = temporary(t);
  assert.equal(port.playableInstall({ repo: root, settings: {} }), null);
  fs.mkdirSync(path.dirname(port.binaryPath(root)), { recursive: true });
  fs.writeFileSync(port.binaryPath(root), 'game');
  assert.equal(port.playableInstall({ repo: root, settings: {} }).repo, root);
  assert.equal(port.playableInstall({}), null);
});

test('the game starts without Steam\'s on-screen keyboard, unless the player asks for it', () => {
  const settings = port.normalizeSettings({});
  assert.equal(port.buildEnvironment(settings, '/disc.iso', '/game').SDL_ENABLE_SCREEN_KEYBOARD, '0');
  const saved = process.env.SDL_ENABLE_SCREEN_KEYBOARD;
  process.env.SDL_ENABLE_SCREEN_KEYBOARD = '1';
  try {
    assert.equal(port.buildEnvironment(settings, '/disc.iso', '/game').SDL_ENABLE_SCREEN_KEYBOARD, '1');
  } finally {
    if (saved === undefined) delete process.env.SDL_ENABLE_SCREEN_KEYBOARD; else process.env.SDL_ENABLE_SCREEN_KEYBOARD = saved;
  }
});

test('the build runs a job a core, but no more than about 1.5 GB of memory each, and never fewer than two', () => {
  const GB = 1024 ** 3;
  assert.equal(port.buildJobs(8, 32 * GB), 8);
  assert.equal(port.buildJobs(16, 8 * GB), 5);
  assert.equal(port.buildJobs(4, 2 * GB), 2);
  // the model converters: one a core to 16, as the free memory holds at 600 MB each, never none
  assert.equal(port.converterJobs(8, 32 * GB), 8);
  assert.equal(port.converterJobs(32, 64 * GB), 16);
  assert.equal(port.converterJobs(16, 3 * GB), 4);
  assert.equal(port.converterJobs(16, 0.2 * GB), 1);
  assert.equal(port.usumModelsCommand('/r.3ds', '/w', [494], 'linux', { USUM2PKX_JOBS: '2' }).env.USUM2PKX_JOBS, '2');
  assert.match(port.usumModelsCommand('/r.3ds', '/w', [494], 'linux', {}).env.USUM2PKX_JOBS, /^\d+$/);
  assert.equal(port.buildJobs(1, 16 * GB), 2);
  assert.equal(port.buildJobs(0, 0), 2);
});

test("on macOS the converters count the memory Activity Monitor calls free, not only untouched pages", () => {
  // a 24 GB M4's vm_stat (player report, Dec 7): os.freemem() said 78 MB, which held the converters to one worker
  const vmStat = [
    'Mach Virtual Memory Statistics: (page size of 16384 bytes)',
    'Pages free:                               41002.',
    'Pages active:                            570718.',
    'Pages inactive:                          565322.',
    'Pages speculative:                         8714.',
    'Pages throttled:                              0.',
    'Pages wired down:                        204359.',
    'Pages purgeable:                          14161.',
    '"Translation faults":               12926560552.',
    'File-backed pages:                       492425.',
    'Anonymous pages:                         652329.',
    'Pages stored in compressor:              479325.',
  ].join('\n');
  // free + file-backed + purgeable pages: (41002 + 492425 + 14161) × 16 KB, about 8.4 GB
  assert.equal(port.macAvailableMemory(vmStat), 547588 * 16384);
  assert.equal(port.availableMemory('darwin', () => vmStat), 547588 * 16384);
  assert.equal(port.converterJobs(10, port.availableMemory('darwin', () => vmStat)), 10);
  // a report it can't read falls back to Node's figure, as on other systems
  assert.equal(port.macAvailableMemory(''), 0);
  assert.equal(port.macAvailableMemory('Pages free: 12.'), 0);
  // (Node's figure given as a fixed number: two readings of the real one differ on a busy machine, as on CI's Macs)
  const freemem = () => 3 * 1024 ** 3;
  assert.equal(port.availableMemory('darwin', () => '', freemem), 3 * 1024 ** 3);
  assert.equal(port.availableMemory('linux', () => { throw new Error('not read on Linux'); }, freemem), 3 * 1024 ** 3);
});

test("the setup guide's settings take only its own keys, and new battle rules start from their preset", () => {
  const settings = port.normalizeSettings({ battleRules: 4, mechanicChanges: { zMoves: true }, textures: true, expAll: false });
  assert.deepEqual(settings.mechanicChanges, { zMoves: true });
  const next = port.withGuideSettings(settings, { expAll: true, generation4Pokemon: true, battleRules: 6, textures: false, autoUpdate: false });
  assert.equal(next.expAll, true);
  assert.equal(next.generation4Pokemon, true);
  assert.equal(next.battleRules, 6);
  assert.deepEqual(next.mechanicChanges, {});
  assert.equal(next.fairyType, true);
  // not the guide's: left as they were
  assert.equal(next.textures, true);
  assert.equal(next.autoUpdate, settings.autoUpdate);
  // the same rules keep their changes
  const kept = port.normalizeSettings({ battleRules: 4, mechanicChanges: settings.mechanicChanges });
  assert.deepEqual(port.withGuideSettings(kept, { battleRules: 4, coop: false }).mechanicChanges, kept.mechanicChanges);
  // Generation 7 and Sun and Moon's rules, and its place in the randomizer's mix
  const seventh = port.withGuideSettings(settings, { generation7Pokemon: true, randomizerGen7: true, battleRules: 7 });
  assert.equal(seventh.generation7Pokemon, true);
  assert.ok(seventh.generationPokemon.includes(7));
  assert.equal(seventh.randomizerGen7, true);
  assert.equal(seventh.battleRules, 7);
});

test('uiScale, muteUnfocused, abilityFree and noTradeEvolutions normalize and pass env vars when enabled', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'colo-quick-wins-'));
  try {
    const def = port.normalizeSettings({}, 'linux');
    assert.equal(def.uiScale, 100);
    assert.equal(def.muteUnfocused, false);
    assert.equal(def.abilityFree, false);
    assert.equal(def.noTradeEvolutions, false);
    const plain = port.buildEnvironment(def, '/disc.iso', root);
    assert.equal(plain.COLO_MUTE_UNFOCUSED, undefined);
    assert.equal(plain.COLO_NO_ABILITIES, undefined);
    assert.equal(plain.COLO_NO_TRADE_EVOLUTIONS, undefined);

    assert.equal(port.normalizeSettings({ uiScale: 50 }, 'linux').uiScale, 80);
    assert.equal(port.normalizeSettings({ uiScale: 200 }, 'linux').uiScale, 150);
    assert.equal(port.normalizeSettings({ uiScale: 125 }, 'linux').uiScale, 125);

    for (const game of ['colosseum', 'xd']) {
      const env = port.buildEnvironment(port.normalizeSettings({ muteUnfocused: true, abilityFree: true, noTradeEvolutions: true }, 'linux'), '/disc.iso', root, { game });
      assert.equal(env.COLO_MUTE_UNFOCUSED, '1', game);
      assert.equal(env.COLO_NO_ABILITIES, '1', game);
      assert.equal(env.COLO_NO_TRADE_EVOLUTIONS, '1', game);
    }
  } finally {
    fs.rmSync(root, { recursive: true, force: true });
  }
});

test('XD Shadow moves are opt-in for Colosseum only', () => {
  const env = (value, game = 'colosseum') => port.buildEnvironment(
    port.normalizeSettings({ xdShadowMoves: value }), 'disc', '/port', { game });
  assert.equal(env(undefined).COLO_XD_SHADOW_MOVES, '0');
  assert.equal(env(false).COLO_XD_SHADOW_MOVES, '0');
  assert.equal(env(true).COLO_XD_SHADOW_MOVES, '1');
  assert.equal(env(true, 'xd').COLO_XD_SHADOW_MOVES, undefined);
});

test('XD Shadow damage follows the parent switch without losing the preference', () => {
  for (const xdShadowMoves of [true, false]) for (const xdShadowDamage of [true, false, undefined]) {
    const settings = port.normalizeSettings({ xdShadowMoves, xdShadowDamage });
    assert.equal(settings.xdShadowDamage, Boolean(xdShadowDamage));
    assert.equal(port.buildEnvironment(settings, 'disc', '/port').COLO_XD_SHADOW_DAMAGE, xdShadowMoves && xdShadowDamage ? '1' : '0');
    assert.equal(port.buildEnvironment(settings, 'disc', '/port', { game: 'xd' }).COLO_XD_SHADOW_DAMAGE, undefined);
  }
});

test('XD Shadow animations need a converted pack, the parent switch and Colosseum, independently of damage', () => {
  const key = 'COLO_XD_SHADOW_ANIMATIONS';
  for (const xdShadowMoves of [true, false]) for (const xdShadowAnimations of [true, false, undefined]) {
    for (const xdShadowDamage of [true, false]) {
      const settings = port.normalizeSettings({ xdShadowMoves, xdShadowAnimations, xdShadowDamage });
      assert.equal(settings.xdShadowAnimations, Boolean(xdShadowAnimations));
      const env = (game, shadowAnimations) => port.buildEnvironment(settings, 'disc', '/port', { game, shadowAnimations });
      assert.equal(env('colosseum', 'effects.bin')[key], xdShadowMoves && xdShadowAnimations ? 'effects.bin' : undefined);
      assert.equal(env('colosseum', null)[key], undefined);
      assert.equal(env('xd', 'effects.bin')[key], undefined);
    }
  }
});

test('XD Shadow animations fall back when the disc is missing, wrong or incomplete', t => {
  const animations = require('../src/xd-shadow-animations');
  const folder = temporary(t), logs = [];
  assert.equal(animations.prepare('', folder, note => logs.push(note)), null);
  assert.equal(animations.prepare(path.join(folder, 'missing.iso'), folder, note => logs.push(note)), null);
  assert.equal(logs.length, 2);
  assert.throws(() => animations.pack({ gameId: 'GC6E01' }), /North American/);
  assert.throws(() => animations.pack({ gameId: 'GXXE01', file: () => Buffer.alloc(0) }), /original disc/);
  assert.deepEqual(fs.readdirSync(folder), []);
});

test('the XD disc converts to the 36 aligned WZX entries expected by Colosseum', { skip: !process.env.TEST_XD_DISC }, t => {
  const animations = require('../src/xd-shadow-animations');
  const file = animations.prepare(process.env.TEST_XD_DISC, temporary(t), message => assert.fail(message));
  const data = fs.readFileSync(file);
  assert.equal(data.toString('ascii', 0, 4), 'XWZ1');
  assert.equal(data.length, 7422240);
  let previous = 0;
  for (let i = 0; i < 36; i++) {
    const offset = data.readUInt32BE(4 + 4 * i);
    assert.ok(offset > previous && offset % 32 === 0 && offset + 160 <= data.length);
    assert.equal(data.readUInt32BE(offset + 104), 2);
    assert.ok(data.readUInt32BE(offset + 116) > 1);
    previous = offset;
  }
  let hash = 2166136261;
  for (const byte of data) hash = Math.imul(hash ^ byte, 16777619);
  assert.equal(hash >>> 0, 0x7e41d5a7);
});

test('Switch HIDAPI is opt-in on macOS and respects an explicit SDL override', t => {
  const key = 'SDL_JOYSTICK_HIDAPI_SWITCH';
  const original = process.env[key];
  t.after(() => {
    if (original === undefined) delete process.env[key];
    else process.env[key] = original;
  });
  delete process.env[key];
  const driver = (platform, switchHidapi) => port.buildEnvironment(
    port.normalizeSettings({ switchHidapi }, platform), 'disc', '/port')[key];
  assert.equal(driver('darwin'), undefined);
  assert.equal(driver('darwin', true), '1');
  assert.equal(driver('linux', true), undefined);
  assert.equal(driver('win32', true), undefined);
  process.env[key] = '0';
  assert.equal(driver('darwin', true), '0');
});
