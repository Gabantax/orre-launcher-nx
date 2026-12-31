'use strict';

// Pokémon packs: Pokémon of the player's own making, each in a folder of a pack's,
// mods/pokemon/<pack>/<pokemon>/, with a pokemon.json and, if it has its own looks, a model
// and sprites. docs/pokemon-packs.md is the guide for making one.
//
// The launcher reads them, checks them against the game on the player's disc, and writes
// them to one file for the game (COLO_POKEMON_PACKS; host/pokemonpacks.c in the port).
// Every Pokémon starts as a copy of the one it's based on and changes what its pokemon.json
// says. Each takes one of the 25 rows of the game's species table that the game leaves
// empty, and keeps it: which row is whose is kept beside the saves (pokemon-packs.json), so
// a Pokémon in a save stays itself when packs come and go.
const fs = require('node:fs');
const path = require('node:path');
const zlib = require('node:zlib');
const { enlarge, danceSprites } = require('./sprite-scale');
const { Disc } = require('./disc');
const fsys = require('./fsys');
const pokedex = require('./pokedex');
const formRows = require('./form-rows');

const FIRST_ID = 252, LAST_ID = 276;
// Past the gap, pack Pokémon go after the rows kept for later generations' Pokémon (src/generations.js: 413 up).
const FIRST_PAST_GAP = 1100, LAST_ID_PAST_GAP = 4000;
const REGISTRY_FILE = 'pokemon-packs.json';
const ENTRY_FILE = 'pokemon.json', PACK_FILE = 'pack.json';
const FILES = { model: 'model.pkx', modelShiny: 'model-shiny.pkx', body: 'body.png', bodyShiny: 'body-shiny.png', face: 'face.png', faceShiny: 'face-shiny.png',
  cry: 'cry.wav', formModel: 'model-form1.pkx', formModelShiny: 'model-form1-shiny.pkx', formFace: 'face-form1.png', formFaceShiny: 'face-form1-shiny.png',
  femaleModel: 'model-female.pkx', femaleModelShiny: 'model-female-shiny.pkx' };
const ASSETS = ['model', 'modelShiny', 'body', 'bodyShiny', 'face', 'faceShiny'];
const SPRITE_SIZE = { body: [64, 64], face: [42, 42] };
const MAX_MODEL = 8 << 20, MAX_PNG = 4 << 20, MAX_JSON = 256 << 10, MAX_WAV = 2 << 20;
// A cry the game plays (host/packcries.c): its rates, and at most 4 seconds at 32000 Hz, what each of its places holds
const CRY = { lowestRate: 8000, highestRate: 48000, longest: 32000 * 4 };
const NAME_LENGTH = 10;
const MAGIC = 0x43504b4d, VERSION = 2;
// The game's own Pokémon by National Pokédex number, Bulbasaur to Deoxys: what Replace all models gives Battle
// Revolution models (ownModels)
const OWN_NATIONALS = Array.from({ length: 386 }, (_, i) => i + 1);

// The species row (PokemonData in the decompilation).
const ROW = {
  growth: 0x00, catchRate: 0x01, gender: 0x02, exp: 0x06, friendship: 0x08, height: 0x0a, weight: 0x0c, cry: 0x0e,
  national: 0x12, model: 0x2c, types: 0x30, abilities: 0x32, tms: 0x34, stats: 0x84, evYield: 0x90, evolutions: 0x9c, moves: 0xba
};
const ABILITY_COUNT = 77;   // Stench to Cacophony; the messages after them are other text
const TM_TABLE = 0x80368018;
const TM_COUNT = 50, HM_COUNT = 8, EVOLUTIONS = 5, LEVEL_MOVES = 20;
// The first move a later generation brings, by its own number (Roost; the game numbers it 3 more: generations.colosseumMove)
const FIRST_LATER_MOVE = 355;
// What a row has no room for goes in the MORE chunk (host/evolutions.c): up to these many more of each
const MORE_EVOLUTIONS = 20, MORE_MOVES = 40;
const MOVES = { offset: 0x11c7c4, count: 358, size: 0x38, name: 0x20 };
const STATS = ['hp', 'attack', 'defense', 'spAttack', 'spDefense', 'speed'];
const GROWTH = ['mediumFast', 'erratic', 'fluctuating', 'mediumSlow', 'fast', 'slow'];
// How a Pokémon evolves: the game's own ways (2 and 3 are by friendship in the day or at night, which the game never
// makes, as it keeps no time of day; 8 to 15 Tyrogue's, Wurmple's, Nincada's and Feebas's), then the port's (host/evolutions.c): knowing a move (its number), another Pokémon
// in the party (its species), a level for one gender, and a trade for one species (Karrablast for a Shelmet).
const EVOLVE = { friendship: 1, friendshipDay: 2, friendshipNight: 3, level: 4, trade: 5, tradeItem: 6, item: 7,
  attackAbove: 8, attackEqual: 9, defenseAbove: 10, personalityFirst: 11, personalitySecond: 12, alongside: 14, beauty: 15,
  knowsMove: 16, withPokemon: 17, levelMale: 18, levelFemale: 19, heldItem: 20, friendshipTypeMove: 21, levelPartyType: 22, tradeFor: 23 };
// Items that make a Pokémon evolve, by the game's numbers for them.
const EVOLUTION_ITEMS = { 'sun stone': 93, 'moon stone': 94, 'fire stone': 95, 'thunder stone': 96, 'thunderstone': 96, 'water stone': 97,
  'leaf stone': 98, "king's rock": 187, 'deep sea tooth': 192, 'deepseatooth': 192, 'deep sea scale': 193, 'deepseascale': 193,
  'metal coat': 199, 'dragon scale': 201, 'up-grade': 218,
  'prism scale': 0x2a2, 'whipped dream': 0x2a3, 'sachet': 0x2a4, 'nevermeltice': 212, 'never-melt ice': 212 };
// The fourth generation's items a Pokémon evolves traded holding, by the game's numbers: it has them with Gen 4 battle
// rules (generations/gen4-items.json), and a Pokémon evolves at a level for them otherwise (laterItemLevel)
const GEN4_TRADE_ITEMS = { protector: 617, electirizer: 570, magmarizer: 597, 'dubious disc': 567, 'reaper cloth': 623 };
// The letters the game's font has for a name.
const NAME_CHARACTERS = /^[A-Za-z0-9 .:'\-♂♀éÉ]+$/u;   // (: for Type: Null)

const key = text => String(text).toLowerCase().replace(/[\s_]+/g, ' ').replace(/é/g, 'e').trim();

const isPackRow = id => Number.isInteger(id) && ((id >= FIRST_ID && id <= LAST_ID) || (id >= FIRST_PAST_GAP && id <= LAST_ID_PAST_GAP));

function packsDirectory(userData) { return path.join(userData, 'mods', 'pokemon'); }

// A cry.wav as the game takes it: { rate, samples (mono Int16Array) }. A WAV of 8- or 16-bit PCM, mono or stereo (the
// channels' mean), at 8000 to 48000 Hz and no longer than 4 seconds at 32000 Hz (or as many samples at its rate).
function readCry(file, { validateOnly = false } = {}) {
  if (file.length < 12 || file.toString('latin1', 0, 4) !== 'RIFF' || file.toString('latin1', 8, 12) !== 'WAVE') throw new Error('isn\'t a WAV file');
  let format = null, data = null;
  for (let at = 12; at + 8 <= file.length;) {
    const id = file.toString('latin1', at, at + 4), size = file.readUInt32LE(at + 4), body = at + 8;
    if (id === 'fmt ' && size >= 16 && body + 16 <= file.length) {
      let kind = file.readUInt16LE(body);
      if (kind === 0xfffe && size >= 40 && body + 26 <= file.length) kind = file.readUInt16LE(body + 24);   // WAVE_FORMAT_EXTENSIBLE: its sub-format
      format = { kind, channels: file.readUInt16LE(body + 2), rate: file.readUInt32LE(body + 4), bits: file.readUInt16LE(body + 14) };
    } else if (id === 'data') data = file.subarray(body, Math.min(file.length, body + size));
    at = body + size + (size & 1);
  }
  if (!format || !data) throw new Error('isn\'t a WAV file');
  if (format.kind !== 1 || ![8, 16].includes(format.bits)) throw new Error('needs to be 8- or 16-bit PCM');
  if (![1, 2].includes(format.channels)) throw new Error('needs to be mono or stereo');
  if (format.rate < CRY.lowestRate || format.rate > CRY.highestRate) throw new Error(`needs a rate of ${CRY.lowestRate} to ${CRY.highestRate} Hz`);
  const width = format.bits / 8, frame = width * format.channels, count = Math.floor(data.length / frame);
  if (!count) throw new Error('has no sound');
  if (count > CRY.longest) throw new Error('is longer than 4 seconds');
  if (validateOnly) return;
  const sample = at => (width === 2 ? data.readInt16LE(at) : (data[at] - 128) << 8);
  const samples = new Int16Array(count);
  for (let i = 0; i < count; i++) {
    let sum = 0;
    for (let c = 0; c < format.channels; c++) sum += sample(i * frame + c * width);
    samples[i] = Math.floor(sum / format.channels);
  }
  return { rate: format.rate, samples };
}

// --- What the disc has: species, moves and abilities by name, and the sprites' headers ----

function readGameTables(rom) {
  const disc = new Disc(rom);
  try {
    const rel = fsys.entries(disc.file('common.fsys')).find(entry => entry.name === 'common_rel');
    if (!rel) throw new Error('The game disc has no Pokémon data.');
    const data = pokedex.relData(rel.data()), messages = pokedex.readMessages(data);
    const species = [];
    for (let id = 0; id < pokedex.SPECIES.count; id++) {
      const at = pokedex.SPECIES.offset + id * pokedex.SPECIES.size, national = data.readUInt16BE(at + ROW.national);
      const name = national && messages.get(data.readUInt32BE(at + 0x18));
      if (name) species.push({ id, national, name: pokedex.displayName(name), row: Buffer.from(data.subarray(at, at + pokedex.SPECIES.size)) });
    }
    // and each move's and ability's name by its number, as a pack names them (exportSpec)
    const moves = new Map(), moveRows = [], moveNames = new Map();
    for (let id = 0; id < MOVES.count; id++) moveRows.push(Buffer.from(data.subarray(MOVES.offset + id * MOVES.size, MOVES.offset + (id + 1) * MOVES.size)));
    for (let id = 1; id < MOVES.count; id++) {
      const name = messages.get(data.readUInt32BE(MOVES.offset + id * MOVES.size + MOVES.name));
      if (name) moveNames.set(id, pokedex.displayName(name));
      if (name && !moves.has(key(name))) moves.set(key(name), id);
    }
    const abilities = new Map(), abilityNames = new Map();
    for (let id = 1; id <= ABILITY_COUNT; id++) {
      const name = messages.get(pokedex.ABILITY_MESSAGES + id);
      if (name) abilityNames.set(id, pokedex.displayName(name));
      if (name && !abilities.has(key(name))) abilities.set(key(name), id);
    }
    // the same abilities by their later names, where Ruby's run words together (Lightning Rod, Compound Eyes)
    try {
      const later = require('./generations').load(4).abilities;
      for (let id = 1; id <= require('./generations').SAME_ABILITIES; id++) {
        const name = later[id]?.name;
        if (name && !abilities.has(key(name))) abilities.set(key(name), id);
      }
    } catch { /* no later generation's data */ }
    // The move each TM and HM teaches (main.dol's table: 8 bytes a row, the move at +4).
    const dol = pokedex.readDol(disc), tmTable = pokedex.dolOffset(dol, TM_TABLE);
    const tmMoves = new Map();
    for (let i = TM_COUNT + HM_COUNT - 1; i >= 0; i--) tmMoves.set(dol.readUInt32BE(tmTable + i * 8 + 4), i);
    // A sprite's 0x80-byte header, from one of the disc's own in the format a pack's is made in (RGBA8).
    const header = (file, width, height) => {
      const entry = fsys.entries(disc.file(file)).find(each => {
        const head = each.data();
        return head.readUInt16BE(0) === width && head.readUInt16BE(2) === height && head[0x0b] === 0x45;
      });
      if (!entry) throw new Error(`The game disc has no sprite to copy in ${file}.`);
      return Buffer.from(entry.data().subarray(0, 0x80));
    };
    return { species, moves, moveRows, moveNames, abilities, abilityNames, tmMoves, types: pokedex.TYPES.map(key),
      headers: { body: header('poke_body.fsys', 64, 64), face: header('poke_face.fsys', 42, 84) } };
  } finally { disc.close(); }
}

// --- The rows kept beside the saves --------------------------------------------------------

function readRegistry(saveDir) {
  try {
    const parsed = JSON.parse(fs.readFileSync(path.join(saveDir, REGISTRY_FILE), 'utf8'));
    const ids = {};
    for (const [name, id] of Object.entries(parsed?.ids || {}))
      if (isPackRow(id) && !Object.values(ids).includes(id)) ids[name] = id;
    return { ids };
  } catch (error) {
    if (error.code === 'ENOENT') return { ids: {} };
    throw new Error(`${REGISTRY_FILE} beside your saves can't be read: ${error.message}`);
  }
}

function writeRegistry(saveDir, registry) {
  fs.mkdirSync(saveDir, { recursive: true });
  const file = path.join(saveDir, REGISTRY_FILE), temporary = `${file}.tmp`;
  fs.writeFileSync(temporary, `${JSON.stringify({ about: 'Which species row each Pokémon pack\'s Pokémon has. Your saves hold these numbers: keep this file with them.', ids: registry.ids }, null, 2)}\n`);
  fs.renameSync(temporary, file);
}

// The row each Pokémon has, or gets: the one it had before, else the first that no Pokémon,
// here now or before, has had: the 25 the game leaves empty, then rows past its own.
function assignIds(names, registry) {
  const ids = { ...registry.ids }, taken = new Set(Object.values(ids)), out = new Map(), full = [];
  const next = id => id === LAST_ID ? FIRST_PAST_GAP : id + 1;
  for (const name of names) {
    if (ids[name]) { out.set(name, ids[name]); continue; }
    let id = FIRST_ID;
    while (taken.has(id) && id <= LAST_ID_PAST_GAP) id = next(id);
    if (id > LAST_ID_PAST_GAP) { full.push(name); continue; }
    ids[name] = id;
    taken.add(id);
    out.set(name, id);
  }
  return { ids: out, registry: { ids }, full, changed: Object.keys(ids).length !== Object.keys(registry.ids).length };
}

// --- PNG -----------------------------------------------------------------------------------

// RGBA from a PNG of 8 bits a channel (or a palette of up to 8 bits), not interlaced, at most `maxSide` pixels a side
// (an imported model's textures are bigger than any the game has: model-import.js makes them smaller).
function decodePng(file, { maxSide = 1024 } = {}) {
  if (file.length < 8 || file.readUInt32BE(0) !== 0x89504e47) throw new Error('isn\'t a PNG image');
  let at = 8, width = 0, height = 0, depth = 0, color = 0, interlace = 0, palette = null, alpha = null;
  const data = [];
  while (at + 12 <= file.length) {
    const length = file.readUInt32BE(at), type = file.toString('latin1', at + 4, at + 8), body = file.subarray(at + 8, at + 8 + length);
    at += 12 + length;
    if (type === 'IHDR') {
      width = body.readUInt32BE(0); height = body.readUInt32BE(4);
      depth = body[8]; color = body[9]; interlace = body[12];
    }
    else if (type === 'PLTE') palette = body;
    else if (type === 'tRNS') alpha = body;
    else if (type === 'IDAT') data.push(body);
    else if (type === 'IEND') break;
  }
  const channels = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 }[color];
  if (!width || !height || width > maxSide || height > maxSide) throw new Error(`has no size, or is over ${maxSide} pixels on a side`);
  if (!channels || interlace || (color === 3 ? ![1, 2, 4, 8].includes(depth) : depth !== 8) || (color === 3 && !palette))
    throw new Error('is a kind of PNG this can\'t read: save it as 8-bit RGBA, not interlaced');
  const raw = zlib.inflateSync(Buffer.concat(data)), bits = depth * channels, stride = Math.ceil(width * bits / 8), step = Math.max(1, bits >> 3);
  if (raw.length < (stride + 1) * height) throw new Error('is cut short');
  const rows = Buffer.alloc(stride * height);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (stride + 1)], line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1)), out = rows.subarray(y * stride, (y + 1) * stride);
    const up = y ? rows.subarray((y - 1) * stride, y * stride) : Buffer.alloc(stride);
    for (let x = 0; x < stride; x++) {
      const left = x >= step ? out[x - step] : 0, above = up[x], corner = x >= step ? up[x - step] : 0;
      let predict = 0;
      if (filter === 1) predict = left;
      else if (filter === 2) predict = above;
      else if (filter === 3) predict = (left + above) >> 1;
      else if (filter === 4) {
        const p = left + above - corner, pa = Math.abs(p - left), pb = Math.abs(p - above), pc = Math.abs(p - corner);
        predict = pa <= pb && pa <= pc ? left : pb <= pc ? above : corner;
      }
      out[x] = (line[x] + predict) & 0xff;
    }
  }
  const rgba = Buffer.alloc(width * height * 4);
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
    const o = (y * width + x) * 4, row = rows.subarray(y * stride);
    if (color === 3) {
      const index = (row[(x * depth) >> 3] >> (8 - depth - ((x * depth) & 7))) & ((1 << depth) - 1);
      rgba[o] = palette[index * 3]; rgba[o + 1] = palette[index * 3 + 1]; rgba[o + 2] = palette[index * 3 + 2];
      rgba[o + 3] = alpha && index < alpha.length ? alpha[index] : 255;
    } else {
      const p = row.subarray(x * channels);
      const gray = color === 0 || color === 4;
      rgba[o] = p[0]; rgba[o + 1] = gray ? p[0] : p[1]; rgba[o + 2] = gray ? p[0] : p[2];
      rgba[o + 3] = color === 4 ? p[1] : color === 6 ? p[3] : 255;
    }
  }
  return { width, height, rgba };
}

// The image at another size, each pixel the average of what it covers (or the nearest, when larger).
function resize(image, width, height) {
  if (image.width === width && image.height === height) return image;
  const out = Buffer.alloc(width * height * 4);
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
    const x0 = Math.floor(x * image.width / width), x1 = Math.max(x0 + 1, Math.floor((x + 1) * image.width / width));
    const y0 = Math.floor(y * image.height / height), y1 = Math.max(y0 + 1, Math.floor((y + 1) * image.height / height));
    const sum = [0, 0, 0, 0];
    let weight = 0;
    for (let sy = y0; sy < y1; sy++) for (let sx = x0; sx < x1; sx++) {
      const o = (sy * image.width + sx) * 4, a = image.rgba[o + 3];
      sum[0] += image.rgba[o] * a; sum[1] += image.rgba[o + 1] * a; sum[2] += image.rgba[o + 2] * a; sum[3] += a;
      weight++;
    }
    const o = (y * width + x) * 4;
    for (let c = 0; c < 3; c++) out[o + c] = sum[3] ? Math.round(sum[c] / sum[3]) : 0;
    out[o + 3] = Math.round(sum[3] / weight);
  }
  return { width, height, rgba: out };
}

// A GameCube RGBA8 texture: 4x4 tiles, each the alpha-red pairs then the green-blue ones.
function encodeRgba8(image) {
  const { width, height, rgba } = image, out = Buffer.alloc(Math.ceil(width / 4) * Math.ceil(height / 4) * 64);
  let at = 0;
  for (let ty = 0; ty < height; ty += 4) for (let tx = 0; tx < width; tx += 4) {
    for (let i = 0; i < 16; i++) {
      const x = tx + (i & 3), y = ty + (i >> 2), o = (y * width + x) * 4, inside = x < width && y < height;
      out[at + i * 2] = inside ? rgba[o + 3] : 0; out[at + i * 2 + 1] = inside ? rgba[o] : 0;
      out[at + 32 + i * 2] = inside ? rgba[o + 1] : 0; out[at + 32 + i * 2 + 1] = inside ? rgba[o + 2] : 0;
    }
    at += 64;
  }
  return out;
}

// A sprite as the game's archives hold one: the disc's header for its size, then the image.
// A body sprite is one 64x64 image. A face is 42x42, and its texture holds two, the normal
// face above the shiny one (the game crops the one it shows): a face without a shiny one of
// its own has the normal face in both.
// A face as the game's look: to the picture's right. The game draws a face as it is in the box on the right of the
// screen and mirrored in the one on the left, so each looks towards its name. Battle Revolution's icons look right
// already; the 3DS converter's faces are drawn turned to the left (scripts/3ds2pkx/portrait.py, as Colosseum's body
// sprites are), so each is mirrored as it goes into the game (threeDsFace), and so is its shiny one.
function mirrored(image) {
  const out = Buffer.alloc(image.rgba.length), row = image.width * 4;
  for (let y = 0; y < image.height; y++) for (let x = 0; x < image.width; x++)
    image.rgba.copy(out, y * row + (image.width - 1 - x) * 4, y * row + x * 4, y * row + x * 4 + 4);
  return { ...image, rgba: out };
}
const threeDsFace = png => mirrored(decodePng(png));

// `read`: the PNG to an image (decodePng, threeDsFace for a 3DS conversion's face, or battleRevolutionFace for a
// Battle Revolution one's).
function spriteFile(kind, header, png, shinyPng = null, read = decodePng) {
  const [width, height] = SPRITE_SIZE[kind];
  const source = read(png), image = resize(source, width, height);
  const shiny = kind === 'face' && shinyPng ? resize(read(shinyPng), width, height) : image;
  const file = Buffer.concat([header, encodeRgba8(kind === 'body' ? image : { width, height: height * 2, rgba: Buffer.concat([image.rgba, shiny.rgba]) })]);
  const scale = Math.min(HD_MOST, Math.floor(Math.min(source.width / width, source.height / height)));
  HD_SPRITES.set(file, { kind, png, shinyPng: kind === 'face' ? shinyPng : null, read, scale });
  return file;
}

// Keep the original PNGs until launch. Regular HD uses whole multiples that fit the
// source. Gen 4–7 and imported form box icons use 4×, including animated XD sheets.
const HD_MOST = 4, SPRITE_HEAD = 0x80;   // (the disc's sprite headers are 0x80 bytes, readGameTables)
const HD_SPRITES = new WeakMap();   // sprite file -> { kind, png, shinyPng, read, scale }
const HD_ICONS = new WeakMap();
const SPRITES_IN = new WeakMap();   // compile's file -> the sprite files in it that HD_SPRITES has

// Keep only the inputs needed to render the sprites, never the model pack. Worker
// messages can carry the source bytes but cannot carry functions or WeakMaps.
function hdSpriteInputs(bytes) {
  const { files = [], outlinedBoxes = new Set() } = SPRITES_IN.get(bytes) || {};
  return files.flatMap(file => {
    const outline = outlinedBoxes.has(file);
    if (HD_ICONS.has(file)) return outline ? [{ icon: file, source: HD_ICONS.get(file) }] : [];
    const { read, ...source } = HD_SPRITES.get(file);
    if (!outline && source.scale < 2) return [];
    const reader = read === threeDsFace ? '3ds' : read === battleRevolutionFace ? 'pbr' : 'png';
    return [{ file, outline, reader, ...source }];
  });
}

function hdSprites(bytes, options) { return renderSprites(hdSpriteInputs(bytes), options); }

// Worker threads receive Uint8Arrays for Buffers. Use views to avoid copying.
function asBuffer(data) {
  return data && Buffer.from(data.buffer, data.byteOffset, data.byteLength);
}

function renderSprites(inputs, { game } = {}) {
  const fit = (source, w, h) => source.width < w || source.height < h ? enlarge(source, w, h) : resize(source, w, h);
  return inputs.flatMap(input => {
    if (input.icon) {
      if (game !== 'xd') return [];
      const source = { ...input.source, files: input.source.files.map(asBuffer) };
      return danceSprites(input.icon, source, HD_MOST, (png, w, h) => fit(decodePng(png), w, h))
        .map(sheet => ({ ...sheet, outline: true }));
    }
    const { kind, outline, reader, scale: nativeScale } = input, [w, h] = SPRITE_SIZE[kind];
    const file = asBuffer(input.file), png = asBuffer(input.png), shinyPng = asBuffer(input.shinyPng);
    const read = reader === '3ds' ? threeDsFace : reader === 'pbr' ? battleRevolutionFace : decodePng;
    if (game === 'xd' && kind === 'body') return [];
    const scale = outline ? HD_MOST : nativeScale;
    const width = file.readUInt16BE(0), height = file.readUInt16BE(2), data = file.subarray(SPRITE_HEAD);
    const image = () => {
      const normal = fit(read(png), w * scale, h * scale);
      if (kind === 'body') return normal;
      const shiny = shinyPng ? fit(read(shinyPng), w * scale, h * scale) : normal;
      return { width: w * scale, height: h * scale * 2, rgba: Buffer.concat([normal.rgba, shiny.rgba]) };
    };
    return [{ kind, width, height, data, scale, image, png, shinyPng, outline }];
  });
}

// A face from Battle Revolution's menu icons as Colosseum's are. Its icon is a round picture inside a grey ring, with
// see-through corners: 48x48, or two frames side by side for a few Pokémon (the first is used). Colosseum's faces
// fill their whole square and the game draws its frame over them, so the ring would show inside that frame, and the
// scene behind through the corners. This takes the middle 40 pixels of the icon (FACE_CROP), inside the ring, at the
// face's own 42, and fills the corners outside the circle from the circle's edge.
const FACE_CROP = 40 / 48, FACE_RADIUS = 21 / 48;   // of the icon's size; the picture ends at 22, the ring is 23 to 24
function battleRevolutionFace(png) {
  const icon = decodePng(png), size = icon.height;
  if (icon.width < size) return icon;   // not one of its icons: as it is
  const [width, height] = SPRITE_SIZE.face, out = Buffer.alloc(width * height * 4);
  const middle = size / 2 - 0.5, radius = FACE_RADIUS * size, scale = FACE_CROP * size / width;
  const at = (x, y, c) => icon.rgba[(Math.min(size - 1, Math.max(0, y)) * icon.width + Math.min(size - 1, Math.max(0, x))) * 4 + c];
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
    let sx = middle + (x + 0.5 - width / 2) * scale, sy = middle + (y + 0.5 - height / 2) * scale;
    const distance = Math.hypot(sx - middle, sy - middle);
    if (distance > radius) { sx = middle + (sx - middle) * radius / distance; sy = middle + (sy - middle) * radius / distance; }
    const x0 = Math.floor(sx), y0 = Math.floor(sy), fx = sx - x0, fy = sy - y0, o = (y * width + x) * 4;
    for (let c = 0; c < 3; c++) {
      out[o + c] = Math.round(at(x0, y0, c) * (1 - fx) * (1 - fy) + at(x0 + 1, y0, c) * fx * (1 - fy)
        + at(x0, y0 + 1, c) * (1 - fx) * fy + at(x0 + 1, y0 + 1, c) * fx * fy);
    }
    out[o + 3] = 255;
  }
  return { width, height, rgba: out };
}

// A Pokémon's PC box icon for XD, whose box shows small animated icons of its own (host/xd/packs.c makes them from
// these): the body sprite at the size Colosseum shows it, fitted to 64x64 as spriteFile does (XD's icons are 64x64
// frames, and show the Pokémon as big as Colosseum's 64x64 body sprites do; Battle Revolution's are 54x54, so at
// their own size they came out smaller than XD's own beside them), cut to what isn't see-through (the shiny
// one to the same square), in at most 256 colours as XD's are: RGB5A3, colour 0 see-through. A colour is the 16 bits
// the game would make of it anyway, so Battle Revolution's icons (fewer than 256 colours each) lose nothing; past 256,
// the 255 most used stay and the rest take the nearest of those. { width, height, images: [normal, shiny or null] },
// each image { palette (RGB5A3 numbers), indexes (a byte a pixel) }, or null for a picture with nothing to show.
const ICON_MAX = 64;
function rgb5a3(r, g, b, a) {
  if (a >= 0xE0) return 0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3);
  return (a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | (b >> 4);
}
function fromRgb5a3(v) {
  if (v & 0x8000) return [(v >> 10 & 31) * 255 / 31, (v >> 5 & 31) * 255 / 31, (v & 31) * 255 / 31, 255];
  return [(v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12 & 7) * 255 / 7];
}
function boxIcon(png, shinyPng = null) {
  let normal = decodePng(png);
  const scale = ICON_MAX / Math.max(normal.width, normal.height);
  normal = resize(normal, Math.max(1, Math.round(normal.width * scale)), Math.max(1, Math.round(normal.height * scale)));
  const shiny = shinyPng ? resize(decodePng(shinyPng), normal.width, normal.height) : null;
  const colours = image => {
    const out = new Uint16Array(image.width * image.height);
    for (let i = 0; i < out.length; i++) {
      const o = i * 4, a = image.rgba[o + 3];
      out[i] = a >> 5 ? rgb5a3(image.rgba[o], image.rgba[o + 1], image.rgba[o + 2], a) : 0;
    }
    return out;
  };
  const pictures = [normal, shiny].filter(Boolean).map(colours);
  let left = normal.width, top = normal.height, right = -1, bottom = -1;
  for (const picture of pictures) for (let y = 0; y < normal.height; y++) for (let x = 0; x < normal.width; x++) {
    if (!picture[y * normal.width + x]) continue;
    left = Math.min(left, x); right = Math.max(right, x); top = Math.min(top, y); bottom = Math.max(bottom, y);
  }
  if (right < 0) return null;
  const width = right - left + 1, height = bottom - top + 1;
  const paletted = picture => {
    const counts = new Map();
    for (let y = top; y <= bottom; y++) for (let x = left; x <= right; x++) {
      const v = picture[y * normal.width + x];
      if (v) counts.set(v, (counts.get(v) || 0) + 1);
    }
    const palette = [0, ...[...counts.keys()].sort((a, b) => counts.get(b) - counts.get(a) || a - b).slice(0, 255)];
    const index = new Map(palette.map((v, i) => [v, i])), kept = palette.slice(1).map(fromRgb5a3);
    const nearest = v => {
      const c = fromRgb5a3(v);
      let best = 1, distance = Infinity;
      kept.forEach((k, i) => {
        const d = (k[0] - c[0]) ** 2 + (k[1] - c[1]) ** 2 + (k[2] - c[2]) ** 2 + (k[3] - c[3]) ** 2;
        if (d < distance) { distance = d; best = i + 1; }
      });
      index.set(v, best);
      return best;
    };
    const indexes = Buffer.alloc(width * height);
    for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
      const v = picture[(top + y) * normal.width + left + x];
      indexes[y * width + x] = !v ? 0 : index.has(v) ? index.get(v) : nearest(v);
    }
    return { palette, indexes };
  };
  const icon = { width, height, images: [paletted(pictures[0]), pictures[1] ? paletted(pictures[1]) : null] };
  HD_ICONS.set(icon, { files: [png, shinyPng], width: normal.width, height: normal.height, left, top });
  return icon;
}
// boxIcon, or none if the picture can't be read: the box then shows the Pokémon its looks stand in for
function boxIconOrNone(png, shinyPng) {
  if (!png) return null;
  try { return boxIcon(png, shinyPng); } catch { return null; }
}

// --- Reading a pack -------------------------------------------------------------------------

function readJson(file) {
  const size = fs.statSync(file).size;
  if (size > MAX_JSON) throw new Error(`${path.basename(file)} is too big`);
  try { return JSON.parse(fs.readFileSync(file, 'utf8')); }
  catch (error) { throw new Error(`${path.basename(file)} isn't valid JSON: ${error.message}`); }
}

const isObject = value => value && typeof value === 'object' && !Array.isArray(value);
const integer = (value, min, max, what) => {
  if (!Number.isInteger(value) || value < min || value > max) throw new Error(`${what} must be a whole number from ${min} to ${max}`);
  return value;
};

// A species by its name or National Pokédex number. In a pack's tables (packTables) that's a later generation's
// Pokémon too, by its full name as well (Crabominable, CRABOMINAB in the game), where the settings bring it into the
// game; one they don't is NotInGame.
class NotInGame extends Error {}
function findSpecies(tables, value, what) {
  const found = typeof value === 'number' ? tables.species.find(each => each.national === value)
    : typeof value === 'string' ? tables.species.find(each => key(each.name) === key(value)) : null;
  if (found) return found;
  const later = tables.later?.species(value);
  if (later) {
    const loaded = tables.species.find(each => each.looks && each.national === later.number);
    if (loaded) return loaded;
    throw new NotInGame(`${what} "${value}" is a Pokémon your settings don't bring into the game`);
  }
  throw new Error(`${what} "${value}" isn't a Pokémon in the game`);
}

// A pack's base or cry: as findSpecies finds it, or a later generation's Pokémon the settings don't bring, made as
// it would be with its generation on (packTables' makeSpecies)
function packSpecies(tables, value, what) {
  try { return findSpecies(tables, value, what); } catch (error) {
    const made = error instanceof NotInGame && tables.later?.makeSpecies?.(value);
    if (made) return made;
    throw error;
  }
}

// A later generation's evolution item the game hasn't (Dusk Stone), as the level the game evolves by instead, as the
// later generations' own Pokémon do (generations.laterNames); null for none
const laterItemLevel = (tables, item) => tables.later?.itemLevel(String(item)) ?? null;

// A move or ability by its name, or by its number (the same in every game from Ruby and Sapphire on).
function named(map, value, what) {
  const id = typeof value === 'string' ? map.get(key(value)) : Number.isInteger(value) && [...map.values()].includes(value) ? value : undefined;
  if (!id) throw new Error(`${what} ${JSON.stringify(value)} isn't one the game has`);
  return id;
}

// A pack's move or ability: the disc's, else a later generation's (tables.later: generations.laterNames, which loadPacks's
// tables have) where the settings give the game it. One they don't is left out (null), as the later generations' own
// Pokémon leave it out; an ability then is its stand-in among the disc's, where it has one.
function packMove(tables, value) {
  try { return named(tables.moves, value, 'move'); } catch (error) {
    const later = tables.later?.move(value);
    if (!later) throw error;
    return later.loaded ? later.id : null;
  }
}
function packAbility(tables, value) {
  try { return named(tables.abilities, value, 'ability'); } catch (error) {
    const later = tables.later?.ability(value);
    if (!later) throw error;
    return later.loaded ? later.id : (later.standIn && tables.abilities.get(key(later.standIn))) || null;
  }
}

// One evolution of a pokemon.json, as the 6 bytes of a row's: its way, what that needs, and what it evolves into
// (`target` finds it). "level" (with one of "gender": "male" or "female" for one gender, "stats": "attack", "equal" or
// "defense" for Attack above, equal to or below Defense as Tyrogue's, "personality": 1 or 2 for one half of
// personalities as Wurmple's, or "alongside": true for one that appears beside its other evolution, as Shedinja does
// beside Ninjask), "item", "friendship" (true, "day" or "night"), "trade" (true, or the item it holds; true with
// "tradeFor", the Pokémon it must be traded for, as Karrablast for a Shelmet), "knowsMove" (a
// move it knows as it levels up, by name or number), "withPokemon" (one in the party as it levels up), "beauty"
// (Feebas's) or "heldItem" (an item it holds as it levels up, with a "level" to do it from where there is one: Cosmoem's
// Sun Stone from 53).
const LEVEL_WITH = {
  gender: [['male', EVOLVE.levelMale], ['female', EVOLVE.levelFemale]],
  stats: [['attack', EVOLVE.attackAbove], ['equal', EVOLVE.attackEqual], ['defense', EVOLVE.defenseAbove]],
  personality: [[1, EVOLVE.personalityFirst], [2, EVOLVE.personalitySecond]],
  alongside: [[true, EVOLVE.alongside]],
  // (host/evolutions.c's kind 22: a Dark type in the party, Pancham)
  partyType: [['Dark', EVOLVE.levelPartyType]]
};
function evolutionBytes(evolution, tables, target) {
  if (!isObject(evolution) || evolution.into === undefined) throw new Error('each evolution needs "into": what it evolves into');
  // (a held item's level, which goes with it: the row's second byte, host/evolutions.c)
  const heldLevel = evolution.heldItem !== undefined && evolution.level !== undefined;
  const methods = ['level', 'item', 'friendship', 'trade', 'knowsMove', 'withPokemon', 'beauty', 'heldItem']
    .filter(method => evolution[method] !== undefined && !(heldLevel && method === 'level'));
  if (methods.length !== 1) throw new Error('each evolution needs one of "level", "item", "friendship", "trade", "knowsMove", "withPokemon", "beauty" or "heldItem"');
  const withLevel = Object.keys(LEVEL_WITH).filter(field => evolution[field] !== undefined);
  if (withLevel.length > 1) throw new Error(`an evolution can have only one of ${Object.keys(LEVEL_WITH).map(field => `"${field}"`).join(', ')}`);
  if (withLevel.length && methods[0] !== 'level') throw new Error(`"${withLevel[0]}" goes with "level"`);
  let method, condition = 0, from = 0;
  if (methods[0] === 'level') {
    const field = withLevel[0], ways = LEVEL_WITH[field];
    method = field ? ways.find(([value]) => value === evolution[field])?.[1] : EVOLVE.level;
    if (!method) throw new Error(`"${field}" is ${ways.map(([value]) => JSON.stringify(value)).join(' or ')}`);
    condition = integer(evolution.level, 1, 100, 'an evolution\'s level');
  } else if (methods[0] === 'beauty') {
    method = EVOLVE.beauty;
    condition = integer(evolution.beauty, 0, 255, '"beauty"');
  } else if (methods[0] === 'item' && !EVOLUTION_ITEMS[key(evolution.item)] && laterItemLevel(tables, evolution.item)) {
    method = EVOLVE.level;
    condition = laterItemLevel(tables, evolution.item);
  } else if (methods[0] === 'heldItem' && !EVOLUTION_ITEMS[key(evolution.heldItem)] && laterItemLevel(tables, evolution.heldItem)) {
    method = EVOLVE.level;
    condition = Math.max(laterItemLevel(tables, evolution.heldItem), heldLevel ? integer(evolution.level, 1, 100, 'an evolution\'s level') : 0);
  } else if (methods[0] === 'trade' && evolution.trade !== true && !EVOLUTION_ITEMS[key(evolution.trade)] && laterItemLevel(tables, evolution.trade) &&
    !(GEN4_TRADE_ITEMS[key(evolution.trade)] && tables.later?.laterItems)) {
    method = EVOLVE.level;
    condition = laterItemLevel(tables, evolution.trade);
  } else if (methods[0] === 'item') {
    method = EVOLVE.item;
    condition = EVOLUTION_ITEMS[key(evolution.item)];
    if (!condition) throw new Error(`"${evolution.item}" isn't an evolution item: use ${Object.keys(EVOLUTION_ITEMS).filter((k, at, all) => all.findIndex(o => EVOLUTION_ITEMS[o] === EVOLUTION_ITEMS[k]) === at).join(', ')}`);
  } else if (methods[0] === 'heldItem') {
    // levelling up holding the item (host/evolutions.c's kind 20: Glaceon, NeverMeltIce)
    method = EVOLVE.heldItem;
    condition = EVOLUTION_ITEMS[key(evolution.heldItem)];
    if (!condition) throw new Error(`"heldItem": "${evolution.heldItem}" isn't an item the game has for it`);
    if (heldLevel) from = integer(evolution.level, 1, 100, 'an evolution\'s level');
  } else if (methods[0] === 'friendship') {
    if (![true, 'day', 'night'].includes(evolution.friendship)) throw new Error('"friendship" must be true, "day" or "night"');
    method = { true: EVOLVE.friendship, day: EVOLVE.friendshipDay, night: EVOLVE.friendshipNight }[evolution.friendship];
    if (evolution.knowsType !== undefined) {
      // high friendship knowing a move of the type (kind 21: Sylveon, a Fairy move); the type by the game's number
      if (evolution.friendship !== true) throw new Error('"knowsType" goes with "friendship": true');
      // (the Fairy type is the game's 19th, 18, whenever it has one: host/types.c)
      const type = key(evolution.knowsType) === 'fairy' ? 18 : (tables.types || []).indexOf(key(evolution.knowsType));
      if (type < 0) throw new Error(`"knowsType": the game has no ${evolution.knowsType} type`);
      method = EVOLVE.friendshipTypeMove;
      condition = type;
    }
  } else if (methods[0] === 'knowsMove') {
    method = EVOLVE.knowsMove;
    condition = typeof evolution.knowsMove === 'string' ? tables.moves.get(key(evolution.knowsMove)) ?? tables.later?.move(evolution.knowsMove)?.id
      // (a pack's later move by its own number)
      : evolution.knowsMove >= FIRST_LATER_MOVE && tables.later?.move(evolution.knowsMove) ? tables.later.move(evolution.knowsMove).id : evolution.knowsMove;
    if (!Number.isInteger(condition) || condition < 1 || condition > 0xffff) throw new Error(`"knowsMove": "${evolution.knowsMove}" isn't a move`);
  } else if (methods[0] === 'withPokemon') {
    method = EVOLVE.withPokemon;
    condition = target(evolution.withPokemon);
  } else {
    if (evolution.trade === true && evolution.tradeFor !== undefined) {
      // (host/evolutions.c's kind 23: the game checks the Pokémon it was traded for)
      method = EVOLVE.tradeFor;
      condition = target(evolution.tradeFor);
    } else if (evolution.trade === true) method = EVOLVE.trade;
    else {
      method = EVOLVE.tradeItem;
      condition = EVOLUTION_ITEMS[key(evolution.trade)] || GEN4_TRADE_ITEMS[key(evolution.trade)];
      if (!condition) throw new Error('"trade" must be true, or the item it holds while traded');
    }
  }
  if (evolution.tradeFor !== undefined && method !== EVOLVE.tradeFor) throw new Error('"tradeFor" goes with "trade": true');
  const out = Buffer.alloc(6);
  out[0] = method;
  out[1] = from;
  out.writeUInt16BE(condition, 2);
  out.writeUInt16BE(target(evolution.into), 4);
  return out;
}

// One pokemon.json, applied to a copy of its base's row. `target` finds an evolution's
// species: a Pokémon of a pack (by its folder, or pack/folder) or of the game.
function buildRow(spec, tables, target) {
  if (!isObject(spec)) throw new Error(`${ENTRY_FILE} must hold an object`);
  if (spec.base === undefined) throw new Error('"base" is missing: the Pokémon this one starts from');
  const base = packSpecies(tables, spec.base, 'base');
  const row = Buffer.from(base.row);
  const form = spec.form === undefined ? null : String(spec.form).trim();
  if (form === '') throw new Error('"form" can\'t be empty');
  // In capitals, as the game's own names are.
  const name = spec.name === undefined ? (form ? base.name.toUpperCase() : null) : String(spec.name).trim().toUpperCase();
  if (!name) throw new Error('"name" is missing (only a form can go without, and keep its base\'s)');
  // (A Pokémon not given a nickname keeps its species' name as its nickname, in the save too, which holds 10 letters:
  // the decomp's PokemonBios nickname, 0x16 bytes. The game's own longer later names are cut to fit, Fletchinder FLETCHINDR.)
  if (name.length > NAME_LENGTH) {
    throw new Error(`"name" is ${name.length} letters, and the game has room for ${NAME_LENGTH}: a Pokémon's name is kept as its nickname, `
      + `which holds ${NAME_LENGTH} letters in the game and its saves. Shorten it to ${NAME_LENGTH} or fewer (the game's own longer names are cut to fit, such as FLETCHINDR).`);
  }
  if (!NAME_CHARACTERS.test(name)) throw new Error(`"name" must be 1 to ${NAME_LENGTH} letters, numbers, spaces or . : ' - ♂ ♀ é`);

  if (spec.types !== undefined) {
    if (!Array.isArray(spec.types) || !spec.types.length || spec.types.length > 2) throw new Error('"types" must list one or two types');
    for (const type of spec.types)
      if (key(type) !== 'fairy' && (!tables.types.includes(key(type)) || key(type) === '???')) throw new Error(`type "${type}" isn't one the game has`);
    // Fairy is the game's only with Gen 6 types on (the tables then have it: src/generations.js build). Without, a Fairy
    // Pokémon is its other type, or Normal, as the later generations' own are then.
    let names = spec.types;
    if (!tables.types.includes('fairy') && names.some(type => key(type) === 'fairy')) {
      names = names.filter(type => key(type) !== 'fairy');
      if (!names.length) names = ['Normal'];
    }
    const ids = names.map(type => tables.types.indexOf(key(type)));
    row[ROW.types] = ids[0]; row[ROW.types + 1] = ids[1] ?? ids[0];
  }
  if (spec.abilities !== undefined) {
    if (!Array.isArray(spec.abilities) || !spec.abilities.length || spec.abilities.length > 2) throw new Error('"abilities" must list one or two abilities');
    // (none the game has: its base's)
    const ids = [...new Set(spec.abilities.map(ability => packAbility(tables, ability)).filter(Boolean))];
    if (ids.length) { row[ROW.abilities] = ids[0]; row[ROW.abilities + 1] = ids[1] ?? 0; }
  }
  for (const [field, at] of [['stats', ROW.stats], ['evYield', ROW.evYield]]) {
    if (spec[field] === undefined) continue;
    if (!isObject(spec[field])) throw new Error(`"${field}" must be an object of ${STATS.join(', ')}`);
    for (const stat of Object.keys(spec[field])) if (!STATS.includes(stat)) throw new Error(`"${field}" has "${stat}": use ${STATS.join(', ')}`);
    STATS.forEach((stat, i) => {
      if (spec[field][stat] !== undefined) row.writeUInt16BE(integer(spec[field][stat], field === 'stats' ? 1 : 0, field === 'stats' ? 255 : 3, `${field}.${stat}`), at + i * 2);
    });
  }
  if (spec.catchRate !== undefined) row[ROW.catchRate] = integer(spec.catchRate, 1, 255, '"catchRate"');
  if (spec.baseExp !== undefined) row.writeUInt16BE(integer(spec.baseExp, 1, 0xffff, '"baseExp"'), ROW.exp);
  if (spec.baseFriendship !== undefined) row.writeUInt16BE(integer(spec.baseFriendship, 0, 255, '"baseFriendship"'), ROW.friendship);
  if (spec.growthRate !== undefined) {
    const id = GROWTH.indexOf(spec.growthRate);
    if (id < 0) throw new Error(`"growthRate" must be one of ${GROWTH.join(', ')}`);
    row[ROW.growth] = id;
  }
  if (spec.gender !== undefined) {
    if (spec.gender === 'genderless') row[ROW.gender] = 255;
    // The game's number is out of 256, one under: 12.5 in 100 is 31, half is 127.
    else if (typeof spec.gender === 'number' && spec.gender >= 0 && spec.gender <= 100) row[ROW.gender] = Math.max(0, Math.min(254, Math.round(spec.gender * 2.56) - 1));
    else throw new Error('"gender" must be "genderless", or how many in 100 are female (0 to 100)');
  }
  if (spec.height !== undefined) {
    if (typeof spec.height !== 'number' || spec.height <= 0 || spec.height > 100) throw new Error('"height" must be in metres, more than 0 and up to 100');
    const inches = Math.max(1, Math.round(spec.height / 0.0254));
    row.writeUInt16BE(Math.floor(inches / 12) * 100 + inches % 12, ROW.height);
  }
  if (spec.weight !== undefined) {
    if (typeof spec.weight !== 'number' || spec.weight <= 0 || spec.weight > 2000) throw new Error('"weight" must be in kilograms, more than 0 and up to 2000');
    row.writeUInt16BE(Math.max(1, Math.round(spec.weight * 22.0462)), ROW.weight);
  }
  // Its own National Pokédex number (a later generation's Pokémon have theirs), else its base's
  // (a form with stats of its own has its base's National number in the game's row, as Showdown's baseSpecies: rowNational)
  if (spec.national !== undefined) row.writeUInt16BE(integer(spec.rowNational ?? spec.national, 1, 2000, '"national"'), ROW.national);
  // (a later generation's Pokémon's cry is its own file's: loadPacks)
  let cryOf = null;
  if (spec.cry !== undefined) {
    cryOf = packSpecies(tables, spec.cry, 'cry');
    if (!cryOf.looks) row.writeUInt16BE(cryOf.row.readUInt16BE(ROW.cry), ROW.cry);
  }
  // (past a row's twenty level-up moves and five evolutions, the rest go to the MORE chunk)
  const more = { evolutions: [], moves: [] };
  if (spec.moves !== undefined) {
    const most = LEVEL_MOVES + MORE_MOVES;
    if (!Array.isArray(spec.moves) || !spec.moves.length || spec.moves.length > most) throw new Error(`"moves" must list 1 to ${most} [level, "Move"] pairs`);
    const pairs = spec.moves.map(pair => {
      if (!Array.isArray(pair) || pair.length !== 2) throw new Error('each of "moves" must be [level, "Move"]');
      return [integer(pair[0], 1, 100, 'a move\'s level'), packMove(tables, pair[1])];
    }).filter(([, move]) => move);
    // (none the game has: its base's)
    if (pairs.length) row.fill(0, ROW.moves, ROW.moves + LEVEL_MOVES * 4);
    pairs.sort((a, b) => a[0] - b[0]).forEach(([level, move], i) => {
      if (i >= LEVEL_MOVES) { more.moves.push([level, move]); return; }
      row[ROW.moves + i * 4] = level;
      row.writeUInt16BE(move, ROW.moves + i * 4 + 2);
    });
  }
  if (spec.tms !== undefined) {
    if (!Array.isArray(spec.tms)) throw new Error('"tms" must list TMs and HMs, such as "TM06" or "HM01"');
    row.fill(0, ROW.tms, ROW.tms + TM_COUNT + HM_COUNT);
    for (const tm of spec.tms) {
      const match = /^(TM|HM)(\d{1,2})$/i.exec(String(tm).trim());
      const number = match && Number(match[2]), hm = match && match[1].toUpperCase() === 'HM';
      if (!match || number < 1 || number > (hm ? HM_COUNT : TM_COUNT)) throw new Error(`"${tm}" isn't a TM (TM01 to TM50) or HM (HM01 to HM08)`);
      row[ROW.tms + (hm ? TM_COUNT : 0) + number - 1] = 1;
    }
  }
  // Moves it can learn from a TM or HM in any game: those this game's TMs and HMs teach.
  if (spec.tmMoves !== undefined) {
    if (!Array.isArray(spec.tmMoves)) throw new Error('"tmMoves" must list moves, by name or number');
    if (spec.tms === undefined) row.fill(0, ROW.tms, ROW.tms + TM_COUNT + HM_COUNT);
    for (const move of spec.tmMoves) {
      const id = typeof move === 'string' ? tables.moves.get(key(move)) : move;
      if (Number.isInteger(id) && tables.tmMoves.has(id)) row[ROW.tms + tables.tmMoves.get(id)] = 1;
    }
  }
  if (spec.evolutions !== undefined) {
    const most = EVOLUTIONS + MORE_EVOLUTIONS;
    if (!Array.isArray(spec.evolutions) || spec.evolutions.length > most) throw new Error(`"evolutions" must list up to ${most} evolutions`);
    row.fill(0, ROW.evolutions, ROW.evolutions + EVOLUTIONS * 6);
    // (an evolution into, or with, a Pokémon the settings don't bring is left out)
    spec.evolutions.map(evolution => skipNotInGame(() => evolutionBytes(evolution, tables, target))).filter(Boolean).forEach((bytes, i) => {
      if (i < EVOLUTIONS) bytes.copy(row, ROW.evolutions + i * 6); else more.evolutions.push(bytes);
    });
  }
  // The game's own Pokémon that evolve into this one: each an evolution ownRows adds to that Pokémon's, whose "into"
  // loadPacks fills in once this one has its row.
  const evolvesFrom = [];
  if (spec.evolvesFrom !== undefined) {
    if (!Array.isArray(spec.evolvesFrom) || spec.evolvesFrom.length > EVOLUTIONS) throw new Error(`"evolvesFrom" must list up to ${EVOLUTIONS} evolutions`);
    for (const way of spec.evolvesFrom) {
      if (!isObject(way) || way.from === undefined) throw new Error('each of "evolvesFrom" needs "from": the game\'s Pokémon that evolves into this one');
      if (way.into !== undefined) throw new Error('"evolvesFrom" evolves into this Pokémon, so it has no "into"');
      let from;
      try { from = findSpecies(tables, way.from, '"evolvesFrom"'); } catch (error) {
        if (error instanceof NotInGame) continue;
        throw new Error(`${error.message}: it takes the game's own Pokémon (one of a pack's evolves by its own "evolutions")`);
      }
      const { from: _, ...how } = way;
      const bytes = skipNotInGame(() => evolutionBytes({ ...how, into: THIS_ONE }, tables, value => (value === THIS_ONE ? 0 : target(value))));
      if (bytes) evolvesFrom.push({ from: from.id, bytes });
    }
  }
  return { row, base, name, form, evolvesFrom, more, cryOf, description: typeof spec.description === 'string' ? spec.description.slice(0, 500) : '' };
}
const THIS_ONE = Symbol('this Pokémon');
const skipNotInGame = make => { try { return make(); } catch (error) { if (error instanceof NotInGame) return null; throw error; } };

// A pack folder's own name: letters, numbers, - and _, so it can't reach outside mods/pokemon.
const FOLDER = /^[A-Za-z0-9][A-Za-z0-9_-]{0,47}$/;

function listFolders(dir) {
  try { return fs.readdirSync(dir, { withFileTypes: true }).filter(entry => entry.isDirectory() && FOLDER.test(entry.name)).map(entry => entry.name).sort(); }
  catch (error) { if (error.code === 'ENOENT') return []; throw error; }
}

// Editing a file in place doesn't change the packs folder's timestamp. Check just the inputs
// loadPacks uses, including assets whose validation can remove an entry from the list.
function previewStamp(dir) {
  const hash = require('node:crypto').createHash('sha256');
  const add = file => {
    const stat = fs.statSync(file, { throwIfNoEntry: false });
    if (stat) hash.update(JSON.stringify([file, stat.ino, stat.size, stat.mtimeMs, stat.ctimeMs]));
  };
  try {
    for (const pack of listFolders(dir)) {
      const root = path.join(dir, pack);
      add(path.join(root, PACK_FILE));
      for (const folder of listFolders(root)) {
        const entry = path.join(root, folder);
        add(path.join(entry, ENTRY_FILE));
        for (const asset of [...ASSETS, 'cry']) add(path.join(entry, FILES[asset]));
      }
    }
  } catch (_) { return 'unreadable'; }
  return hash.digest('hex');
}

// Every pack in `dir`, checked against `tables` (readGameTables). Pokémon with something
// wrong are left out, each with a problem saying what. ids gives each its row. Previews keep
// model paths for the Pokédex instead of reading the bytes needed to launch the game.
function loadPacks(dir, tables, registry, { preview = false } = {}) {
  const problems = [], found = [];
  for (const pack of listFolders(dir)) {
    let about = {};
    const packFile = path.join(dir, pack, PACK_FILE);
    if (fs.existsSync(packFile)) {
      try { about = readJson(packFile); if (!isObject(about)) throw new Error(`${PACK_FILE} must hold an object`); }
      catch (error) { problems.push({ pack, message: error.message }); continue; }
    }
    const folders = listFolders(path.join(dir, pack)).filter(folder => fs.existsSync(path.join(dir, pack, folder, ENTRY_FILE)));
    if (!folders.length) problems.push({ pack, message: `has no Pokémon: each goes in a folder of its own with a ${ENTRY_FILE}` });
    for (const folder of folders) found.push({ pack, folder, key: `${pack}/${folder}`, about, dir: path.join(dir, pack, folder) });
  }
  const assigned = assignIds(found.map(each => each.key), registry);
  for (const name of assigned.full) {
    const each = found.find(item => item.key === name);
    problems.push({ pack: each.pack, entry: each.folder, message: `doesn't fit: the game has room for ${LAST_ID - FIRST_ID + 1} Pokémon from packs` });
  }
  const placed = found.filter(each => assigned.ids.has(each.key));
  // An evolution's Pokémon as a player names it: a pack's by "pack/folder", or by its folder or its "name" (Frostfang)
  // from any pack, the same pack's first, then the game's own, then another pack's (with two of those, "pack/folder")
  const names = new Map(placed.map(each => {
    try {
      const spec = readJson(path.join(each.dir, ENTRY_FILE));
      return [each.key, isObject(spec) && typeof spec.name === 'string' && spec.name.trim() ? key(spec.name) : null];
    } catch { return [each.key, null]; }
  }));
  const named = (list, value) => [...list.filter(each => key(each.folder) === key(value)),
    ...list.filter(each => key(each.folder) !== key(value) && names.get(each.key) === key(value))];
  const target = pack => value => {
    if (typeof value !== 'string') return findSpecies(tables, value, 'evolution "into"').id;
    if (value.includes('/')) {
      const exact = placed.find(each => each.key === value) || placed.find(each => key(each.key) === key(value));
      if (exact) return assigned.ids.get(exact.key);
    } else {
      const own = named(placed.filter(each => each.pack === pack), value);
      if (own.length) return assigned.ids.get(own[0].key);
    }
    try { return findSpecies(tables, value, 'evolution "into"').id; } catch (error) {
      const others = value.includes('/') ? [] : named(placed.filter(each => each.pack !== pack), value);
      if (others.length === 1) return assigned.ids.get(others[0].key);
      if (others.length > 1) throw new Error(`evolution "into" "${value}" is in more than one pack: name it as ${others.map(each => `"${each.key}"`).join(' or ')}`);
      if (error instanceof NotInGame) throw error;
      throw new Error(`evolution "into" "${value}" isn't a Pokémon in the game or in your packs`);
    }
  };
  const pokemon = [];
  for (const each of placed) {
    try {
      const spec = readJson(path.join(each.dir, ENTRY_FILE));
      const built = buildRow(spec, tables, target(each.pack));
      const files = {}, sizes = {};
      for (const asset of ASSETS) {
        const file = path.join(each.dir, FILES[asset]);
        if (!fs.existsSync(file)) continue;
        const size = fs.statSync(file).size, model = asset.startsWith('model');
        if (size > (model ? MAX_MODEL : MAX_PNG)) throw new Error(`${FILES[asset]} is too big`);
        // Model validation only needs the size. Keep validating pack contents so an invalid pack
        // can't be selected in the save editor when the game would leave it out.
        sizes[asset] = size;
        files[asset] = preview && model ? file : fs.readFileSync(file);
      }
      if ('modelShiny' in sizes && !('model' in sizes)) throw new Error(`${FILES.modelShiny} needs a ${FILES.model} beside it`);
      if (files.faceShiny && !files.face) throw new Error(`${FILES.faceShiny} needs a ${FILES.face} beside it`);
      if (files.bodyShiny && !files.body) throw new Error(`${FILES.bodyShiny} needs a ${FILES.body} beside it`);
      const cryFile = path.join(each.dir, FILES.cry);
      let cry = null;
      if (fs.existsSync(cryFile)) {
        if (fs.statSync(cryFile).size > MAX_WAV) throw new Error(`${FILES.cry} is too big`);
        const wav = fs.readFileSync(cryFile);
        try {
          if (preview) {
            readCry(wav, { validateOnly: true });
            cry = { file: cryFile };
          } else cry = { ...readCry(wav), wav };
        } catch (error) { throw new Error(`${FILES.cry} ${error.message}`); }
      }
      for (const asset of ['model', 'modelShiny']) if (sizes[asset] < 0x100) throw new Error(`${FILES[asset]} is too small to be a model`);
      const sprite = (asset, make) => {
        try {
          if (!preview) return make();
          if (asset === 'faceShiny') decodePng(files.face);
          decodePng(files[asset]);
        } catch (error) { throw new Error(`${FILES[asset]} ${error.message}`); }
      };
      const assets = { model: files.model, modelShiny: files.modelShiny,
        body: files.body && sprite('body', () => spriteFile('body', tables.headers.body, files.body)),
        bodyShiny: files.bodyShiny && sprite('bodyShiny', () => spriteFile('body', tables.headers.body, files.bodyShiny)),
        face: files.face && sprite(files.faceShiny ? 'faceShiny' : 'face', () => spriteFile('face', tables.headers.face, files.face, files.faceShiny)) };
      // Images the Pokédex shows, as they are
      const images = { body: files.body || null, bodyShiny: files.bodyShiny || null, face: files.face || null };
      let icon = preview ? null : boxIconOrNone(files.body, files.bodyShiny), doll = false;
      // Based on a later generation's Pokémon (packSpecies), it looks and sounds as that one does where it has nothing
      // of its own: the model, sprites and cry made for it, or Substitute's doll, as the row it starts from has
      const from = built.base.looks;
      if (from) {
        if (!assets.model) { assets.model = from.assets?.model; assets.modelShiny = from.assets?.modelShiny; doll = Boolean(from.doll); }
        // (a doll's row with a model of the pack's own: its stand-in's model id, as the game leaves the doll's to its own table)
        else if (built.row.readUInt32BE(ROW.model) === DOLL_MODEL) {
          const standIn = tables.later?.standInModel?.(built.base.national);
          if (standIn !== null && standIn !== undefined) built.row.writeUInt32BE(standIn, ROW.model);
        }
        if (!files.body) {
          Object.assign(assets, { body: from.assets?.body, bodyShiny: from.assets?.bodyShiny });
          Object.assign(images, { body: from.images?.body || null, bodyShiny: from.images?.bodyShiny || null });
        }
        if (!files.face) { assets.face = from.assets?.face; images.face = from.images?.face || null; }
        if (!icon) icon = from.icon || null;
      }
      // (and with "cry" naming one of a later generation's, its cry)
      if (!cry) cry = (spec.cry !== undefined ? built.cryOf?.looks?.cry : from?.cry) || null;
      for (const evolution of built.evolvesFrom) evolution.bytes.writeUInt16BE(assigned.ids.get(each.key), 4);
      pokemon.push({ ...each, id: assigned.ids.get(each.key), ...built, assets, images, icon, cry, ...(doll ? { doll } : {}),
        packName: typeof each.about.name === 'string' ? each.about.name.slice(0, 80) : each.pack,
        author: typeof each.about.author === 'string' ? each.about.author.slice(0, 80) : '',
        credits: typeof each.about.credits === 'string' ? each.about.credits.slice(0, 300) : '' });
    } catch (error) {
      problems.push({ pack: each.pack, entry: each.folder, message: error.message });
    }
  }
  // An evolution into a Pokémon that was left out is no evolution; nor is one into a later generation's the settings
  // don't bring (a base's whose generation is off: Riolu's into Lucario), which says nothing.
  const inGame = new Set(tables.species.map(species => species.id));
  const isGenerationSpecies = require('./generations').isGenerationSpecies;
  for (const each of pokemon) for (let i = 0; i < EVOLUTIONS; i++) {
    const into = each.row.readUInt16BE(ROW.evolutions + i * 6 + 4);
    if (isGenerationSpecies(into) && !inGame.has(into) && each.row[ROW.evolutions + i * 6]) { each.row.fill(0, ROW.evolutions + i * 6, ROW.evolutions + i * 6 + 6); continue; }
    if (isPackRow(into) && !pokemon.some(other => other.id === into)) {
      each.row.fill(0, ROW.evolutions + i * 6, ROW.evolutions + i * 6 + 6);
      problems.push({ pack: each.pack, entry: each.folder, message: 'evolves into a Pokémon that couldn\'t be loaded, so that evolution is left out' });
    }
  }
  const missing = Object.keys(assigned.registry.ids).filter(name => !found.some(each => each.key === name));
  return { pokemon, problems, registry: assigned.registry, registryChanged: assigned.changed, missing };
}

// --- The game's file ------------------------------------------------------------------------

// The game's file (host/pokemonpacks.c): chunks of Pokémon (SPEC), new moves (MOVE), battle rules (MECH, host/
// mechanics.c), the game's own Pokémon as a later generation has them (ROWS, host/evolutions.c) and the game's own
// Pokémon with models of their own (LOOK, host/packlooks.c), the Fairy type (TYPE, host/types.c) and the forms a save keeps
// as their base species and form (FROW, host/formids.c). `contents` is
// { pokemon, moves, rules, ownRows, relearner, looks, types } (src/generations.js build makes moves, rules and types,
// ownRows its ownSpecies, ownModels the looks), or just the Pokémon. `relearner` has the Move Deleter offer to make a
// Pokémon remember a move too.
function compile(contents) {
  const { pokemon = [], moves = [], rules = null, ownRows: own = [], eggMoves = new Map(), relearner = false, looks = [], types = null, speciesChanges = [], forms: formLooks = [] } = Array.isArray(contents) ? { pokemon: contents } : contents;
  const padded = buffer => Buffer.concat([buffer, Buffer.alloc((4 - buffer.length % 4) % 4)]);
  const utf16 = text => { const out = Buffer.alloc(text.length * 2); [...text].forEach((c, i) => out.writeUInt16BE(c.charCodeAt(0), i * 2)); return out; };
  const u32 = value => { const out = Buffer.alloc(4); out.writeUInt32BE(value >>> 0, 0); return out; };
  const chunks = [], hd = new Set();
  const chunk = (tag, parts) => { const body = Buffer.concat(parts); chunks.push(Buffer.from(tag, 'latin1'), u32(body.length), padded(body)); };
  // a sprite going into the file, noted when it can be HD (hdSprites)
  const sprite = data => { if (data && HD_SPRITES.has(data)) hd.add(data); return data; };
  // a box icon's two images as ICON has them (normal, then shiny): u16 colours (0: none), u16 0, the colours (RGB5A3)
  // padded to 4, then the pixels' colours (a byte each) padded to 4
  const iconImages = icon => {
    if (HD_ICONS.has(icon)) hd.add(icon);
    return icon.images.map(iconImage);
  };
  function iconImage(image) {
    if (!image) return Buffer.alloc(4);
    const palette = Buffer.alloc(4 + image.palette.length * 2);
    palette.writeUInt16BE(image.palette.length, 0);
    image.palette.forEach((v, i) => palette.writeUInt16BE(v, 4 + i * 2));
    return Buffer.concat([padded(palette), padded(image.indexes)]);
  }
  if (pokemon.length) {
    const parts = [u32(pokemon.length)];
    for (const each of pokemon) {
      const head = Buffer.alloc(8);
      head.writeUInt16BE(each.id, 0); head.writeUInt16BE(each.base.id, 2); head.writeUInt16BE(each.name.length, 4);
      // flags: DOLL_FLAG, its looks are Substitute's doll (dollLooks)
      head.writeUInt16BE(each.doll && !each.assets?.model ? DOLL_FLAG : 0, 6);
      parts.push(head, each.row, padded(utf16(each.name)));
      for (const asset of ASSETS) {
        const data = (asset === 'model' || asset === 'modelShiny' ? each.assets[asset] : sprite(each.assets[asset])) || Buffer.alloc(0);
        parts.push(u32(data.length), padded(data));
      }
    }
    chunk('SPEC', parts);
  }
  if (moves.length) {
    const parts = [u32(moves.length)];
    for (const move of moves) {
      const head = Buffer.alloc(8), description = move.description.slice(0, 120);
      head.writeUInt16BE(move.id, 0); head.writeUInt16BE(move.name.length, 2); head.writeUInt16BE(description.length, 4);
      // (the game's own move whose trainer AI it has: host/pokemonpacks.c, 0 for its row's own)
      head.writeUInt16BE(move.ai || 0, 6);
      parts.push(head, move.row, padded(Buffer.concat([utf16(move.name), utf16(description)])));
    }
    chunk('MOVE', parts);
  }
  if (rules) {
    const head = Buffer.alloc(12);
    head[0] = rules.generation; head.writeUInt32BE(rules.features, 4);
    head.writeUInt16BE(rules.categories.length, 8); head.writeUInt16BE(rules.changed.length, 10);
    const parts = [head, padded(rules.categories)];
    for (const change of rules.changed) { const id = Buffer.alloc(4); id.writeUInt16BE(change.id, 0); parts.push(id, change.row); }
    // then the game's Pokémon whose abilities the generation changed: u16 count, u16 0, then u16 species, u8 u8 abilities
    const species = rules.species || [], list = Buffer.alloc(4 + species.length * 4);
    list.writeUInt16BE(species.length, 0);
    species.forEach((each, i) => { list.writeUInt16BE(each.id, 4 + i * 4); list[6 + i * 4] = each.abilities[0]; list[7 + i * 4] = each.abilities[1]; });
    parts.push(list);
    chunk('MECH', parts);
  }
  if (eggMoves.size) {
    // EGGS entries until the end of the chunk, all u16: National number, count, move IDs.
    const entries = [];
    for (const [national, list] of eggMoves) {
      if (list.length > 32) throw new Error(`Too many Egg Moves for Pokémon #${national}.`);
      const entry = Buffer.alloc(4 + list.length * 2);
      [national, list.length, ...list].forEach((value, i) => entry.writeUInt16BE(value, i * 2));
      entries.push(entry);
    }
    chunk('EGGS', entries);
  }
  if (own.length || relearner) {
    // u32 count, u32 flags (1: the relearner), then each: u16 species, u16 0, its 5 evolutions, u16 0, its 20 level-up moves
    const head = Buffer.alloc(8);
    head.writeUInt32BE(own.length, 0); head.writeUInt32BE(relearner ? 1 : 0, 4);
    const parts = [head];
    for (const each of own) {
      const id = Buffer.alloc(4), gap = Buffer.alloc(2);
      id.writeUInt16BE(each.id, 0);
      parts.push(id, each.evolutions, gap, each.moves);
    }
    chunk('ROWS', parts);
  }
  const more = [...pokemon, ...own].filter(each => each.more && (each.more.evolutions.length || each.more.moves.length));
  if (more.length) {
    // what a row has no room for (host/evolutions.c): u32 count, then each: u16 species, u8 evolutions, u8 moves, the
    // evolutions (6 bytes each, as a row's), the level-up moves (u8 level, u8 0, u16 move). A game from before skips it.
    const parts = [u32(more.length)];
    for (const each of more) {
      const head = Buffer.alloc(4), moves = Buffer.alloc(each.more.moves.length * 4);
      head.writeUInt16BE(each.id, 0); head[2] = each.more.evolutions.length; head[3] = each.more.moves.length;
      each.more.moves.forEach(([level, move], i) => { moves[i * 4] = level; moves.writeUInt16BE(move, i * 4 + 2); });
      parts.push(head, ...each.more.evolutions, moves);
    }
    chunk('MORE', parts);
  }
  if (types) {
    // the Fairy type (host/types.c): u8 version 1, u8 the types the game has (19), u16 0, u16 species count, u16 move
    // count, then each species: u16 species, u8 u8 its two types; then each move: u16 move, u8 its type, u8 0. The game
    // writes them into its tables as it does the rules' (MECH). A game from before skips the chunk, and has no Fairy type.
    const head = Buffer.alloc(8), list = Buffer.alloc(types.species.length * 4 + types.moves.length * 4);
    head[0] = 1; head[1] = types.count; head.writeUInt16BE(types.species.length, 4); head.writeUInt16BE(types.moves.length, 6);
    types.species.forEach((each, i) => { list.writeUInt16BE(each.id, i * 4); list[i * 4 + 2] = each.types[0]; list[i * 4 + 3] = each.types[1]; });
    const at = types.species.length * 4;
    types.moves.forEach((each, i) => { list.writeUInt16BE(each.id, at + i * 4); list[at + i * 4 + 2] = each.type; });
    chunk('TYPE', [head, list]);
  }
  const statChanges = speciesChanges.filter(each => each.stats || each.hidden), expChanges = speciesChanges.filter(each => each.exp);
  if (statChanges.length) {
    // the game's own Pokémon's base stats and hidden abilities as the mechanics have them (host/species.c): u32 count,
    // then each: u16 species, u8 flags (1: its stats), u8 its hidden ability (0: none), u16 x 6 its base stats (a row's
    // order). A game from before skips the chunk.
    const parts = [u32(statChanges.length)];
    for (const each of statChanges) {
      const entry = Buffer.alloc(16);
      entry.writeUInt16BE(each.id, 0); entry[2] = each.stats ? 1 : 0; entry[3] = each.hidden || 0;
      (each.stats || []).forEach((value, i) => entry.writeUInt16BE(value, 4 + i * 2));
      parts.push(entry);
    }
    chunk('SPCH', parts);
  }
  if (expChanges.length) {
    // their base experience (host/species.c): u32 count, then each: u16 species, u16 its base experience
    const list = Buffer.alloc(expChanges.length * 4);
    expChanges.forEach((each, i) => { list.writeUInt16BE(each.id, i * 4); list.writeUInt16BE(each.exp, i * 4 + 2); });
    chunk('SPEX', [u32(expChanges.length), list]);
  }
  const kept = formRows.chunkEntries(new Set(pokemon.map(each => each.id)));
  if (kept.length) {
    // the forms with rows of their own that a save keeps as their base species and form (host/formids.c, src/form-rows.js):
    // u32 count, then each: u16 its row, u16 its base, u8 its form, three 0
    const list = Buffer.alloc(kept.length * 8);
    kept.forEach((each, i) => { list.writeUInt16BE(each.row, i * 8); list.writeUInt16BE(each.base, i * 8 + 2); list[i * 8 + 4] = each.form; });
    chunk('FROW', [u32(kept.length), list]);
  }
  // the forms' models: a pack Pokémon's battle form (Cherrim's Sunshine Form) and female model, the game's own
  // Pokémon's female models with their models (Replace all models: left out with them), and every form formModels found
  // (Mega Evolutions, Primal Reversion, battle and cosmetic forms, female models), each once
  const allForms = [], seen = new Set();
  for (const each of pokemon) for (const form of each.forms || []) allForms.push({ id: each.id, form: form.form, model: form.model, modelShiny: form.modelShiny, face: form.face, displayName: form.displayName });
  for (const each of looks) if (each.female) allForms.push({ id: each.id, form: FORM_FEMALE, model: each.female.model, modelShiny: each.female.modelShiny });
  for (const form of formLooks) allForms.push(form);
  const forms = allForms.filter(form => { const k = `${form.id}:${form.form}`; if (seen.has(k) || !form.model) return false; seen.add(k); return true; });
  const crying = pokemon.filter(each => each.cry).map(({ id, cry }) => ({ id, form: 0, cry }));
  for (const form of forms) if (form.cry) crying.push(form);
  if (crying.length) {
    // u32 count, then each: u16 species, u16 form (0 for the base cry), u32 rate, u32 sample count, its samples (16-bit, big-endian), padded to 4
    const parts = [u32(crying.length)];
    for (const each of crying) {
      const head = Buffer.alloc(12), samples = Buffer.alloc(each.cry.samples.length * 2);
      head.writeUInt16BE(each.id, 0); head.writeUInt16BE(each.form, 2);
      head.writeUInt32BE(each.cry.rate, 4); head.writeUInt32BE(each.cry.samples.length, 8);
      each.cry.samples.forEach((value, i) => samples.writeInt16BE(value, i * 2));
      parts.push(head, padded(samples));
    }
    chunk('CRYS', parts);
  }
  if (forms.length) {
    // (host/packlooks.c colo_pack_forms_read): u32 count, then each: u16 species, u16 form (the 3DS games' form number,
    // 0x8000 for a female model), then its model and its shiny model as SPEC's blobs
    const parts = [u32(forms.length)];
    for (const form of forms) {
      const head = Buffer.alloc(4);
      head.writeUInt16BE(form.id, 0); head.writeUInt16BE(form.form, 2);
      parts.push(head);
      for (const data of [form.model, form.modelShiny || Buffer.alloc(0)]) parts.push(u32(data.length), padded(data));
    }
    chunk('FORM', parts);
  }
  // the forms' battle faces and display names (host/packlooks.c colo_pack_form_faces_read): each form in FORM that has
  // a face sprite or a display name of its own, plus separate-species form rows (722 on, form 0) that have a form name.
  // A game from before skips the chunk.
  const formFaces = [], seenFace = new Set();
  const addFormFace = entry => {
    const k = `${entry.id}:${entry.form}`;
    if (seenFace.has(k)) return;
    const name = String(entry.displayName || '').slice(0, 32);
    const face = entry.face || null;
    if (!face && !name) return;
    seenFace.add(k);
    formFaces.push({ id: entry.id, form: entry.form, name, face });
  };
  for (const form of forms) addFormFace(form);
  for (const each of pokemon) if (each.displayName) addFormFace({ id: each.id, form: 0, displayName: each.displayName, face: null });
  if (formFaces.length) {
    // u32 count, then each: u16 species, u16 form (0 for a separate-species form row's display name), u16 name_n, u16 0,
    // name (UTF-16BE, padded to 4), u32 face_size, face (42x84 GX RGBA8 sprite as SPEC's, padded to 4)
    const parts = [u32(formFaces.length)];
    for (const entry of formFaces) {
      const head = Buffer.alloc(8);
      head.writeUInt16BE(entry.id, 0); head.writeUInt16BE(entry.form, 2); head.writeUInt16BE(entry.name.length, 4);
      const face = sprite(entry.face) || Buffer.alloc(0);
      parts.push(head, padded(utf16(entry.name)), u32(face.length), padded(face));
    }
    chunk('FFAC', parts);
  }
  const formBoxes = forms.filter(form => form.body || form.icon);
  if (formBoxes.length) {
    // the forms' PC box pictures (host/packlooks.c colo_pack_form_boxes_read): u32 count, then each: u16 species, u16 form
    // (as FORM's), its body sprite and its shiny body sprite as SPEC's blobs (Colosseum's box), then u8 width, u8 height
    // (0: none), u16 0 and its icon's two images as ICON's (XD's box). A game from before skips the chunk.
    const parts = [u32(formBoxes.length)];
    for (const form of formBoxes) {
      const head = Buffer.alloc(4), size = Buffer.alloc(4);
      head.writeUInt16BE(form.id, 0); head.writeUInt16BE(form.form, 2);
      parts.push(head);
      for (const data of [sprite(form.body) || Buffer.alloc(0), sprite(form.bodyShiny) || Buffer.alloc(0)]) parts.push(u32(data.length), padded(data));
      if (form.icon) { size[0] = form.icon.width; size[1] = form.icon.height; }
      parts.push(size, ...(form.icon ? iconImages(form.icon) : []));
    }
    chunk('FBOX', parts);
  }
  const icons = pokemon.filter(each => each.icon);
  if (icons.length) {
    // PC box icons, for XD's (host/xd/packs.c read_icons): u32 count, then each: u16 species, u8 width, u8 height, then
    // two images, normal and shiny: u16 colours (0: none), u16 0, the colours (RGB5A3) padded to 4, then the pixels'
    // colours (a byte each) padded to 4
    const parts = [u32(icons.length)];
    for (const each of icons) {
      const head = Buffer.alloc(4);
      head.writeUInt16BE(each.id, 0); head[2] = each.icon.width; head[3] = each.icon.height;
      parts.push(head, ...iconImages(each.icon));
    }
    chunk('ICON', parts);
  }
  if (looks.length) {
    // the game's own Pokémon's models (host/packlooks.c): u32 count, then each: u16 species, u16 0, then its model and
    // its shiny model as SPEC's blobs. A game from before skips the chunk, and they look as on the disc.
    const parts = [u32(looks.length)];
    for (const each of looks) {
      const head = Buffer.alloc(4);
      head.writeUInt16BE(each.id, 0);
      parts.push(head);
      for (const data of [each.model, each.modelShiny || Buffer.alloc(0)]) parts.push(u32(data.length), padded(data));
    }
    chunk('LOOK', parts);
  }
  const header = Buffer.alloc(16);
  header.writeUInt32BE(MAGIC, 0); header.writeUInt32BE(VERSION, 4); header.writeUInt32BE(chunks.length / 3, 8);
  const file = Buffer.concat([header, ...chunks]);
  const outlinedBoxes = new Set();
  function rememberBox({ body, bodyShiny }, icon) {
    for (const picture of [body, bodyShiny, icon]) if (picture) outlinedBoxes.add(picture);
  }
  for (const entry of pokemon) if (entry.generation >= 4 && !entry.doll) rememberBox(entry.assets, entry.icon);
  // FBOX pictures are imported even when the species is on the disc (e.g. female
  // Butterfree). The disc's HD pack only covers its original pictures.
  for (const form of formBoxes) rememberBox(form, form.icon);
  SPRITES_IN.set(file, { files: [...hd], outlinedBoxes });
  return file;
}

// compile's file for a game that reads at most `limit` bytes of it: { bytes, looks, withLooks }. Over the limit, the
// game's own Pokémon's models (Replace all models: contents.looks) are left out, and withLooks is the size it would have
// been with them (0 when they're in, or there are none). bytes can still be over the limit: the caller doesn't start the game.
function compileWithin(contents, limit) {
  const bytes = compile(contents), looks = contents.looks || [], forms = contents.forms || [];
  // (a later generation's Pokémon's female models: Battle Revolution's, ownLooks')
  const pokemon = contents.pokemon || [], female = pokemon.some(each => (each.forms || []).some(form => form.form & FORM_FEMALE));
  if (bytes.length <= limit || (!looks.length && !forms.length && !female)) return { bytes, looks, withLooks: 0, withForms: 0 };
  const withoutLooks = looks.length ? compile({ ...contents, looks: [] }) : bytes;
  if (withoutLooks.length <= limit || (!forms.length && !female)) return { bytes: withoutLooks, looks: [], withLooks: looks.length ? bytes.length : 0, withForms: 0 };
  // still too big: the cosmetic forms and female models go next, then every form (a Mega Evolution keeps its base's model)
  const needed = forms.filter(form => form.kind === 'mega' || form.kind === 'battle');
  const male = pokemon.map(each => (each.forms || []).some(form => form.form & FORM_FEMALE) ? { ...each, forms: each.forms.filter(form => !(form.form & FORM_FEMALE)) } : each);
  const fewer = compile({ ...contents, pokemon: male, looks: [], forms: needed });
  if (fewer.length <= limit) return { bytes: fewer, looks: [], withLooks: looks.length ? bytes.length : 0, withForms: withoutLooks.length };
  return { bytes: compile({ ...contents, pokemon: male, looks: [], forms: [] }), looks: [], withLooks: looks.length ? bytes.length : 0, withForms: withoutLooks.length };
}

// The ALL-CAPS display name a form shows in battle and preview (when the Pokémon has no custom nickname), or '' when
// the form keeps its species' own name (female looks and cosmetic variants like Vivillon patterns or Florges flowers).
const ARCEUS_TYPES = new Set(['Fighting', 'Flying', 'Poison', 'Ground', 'Rock', 'Bug', 'Ghost', 'Steel', 'Fire', 'Water', 'Grass', 'Electric', 'Psychic', 'Ice', 'Dragon', 'Dark', 'Fairy']);
function formDisplayName(speciesName, entry) {
  if (!entry || entry.female) return '';
  const base = String(speciesName || '').trim().toUpperCase();
  const raw = String(entry.name || '').trim();
  if (!raw) return '';
  const upper = raw.toUpperCase();
  if (entry.kind === 'mega') {
    if (upper === 'PRIMAL REVERSION') return base ? `PRIMAL ${base}` : '';
    return upper;
  }
  if (upper === 'ALOLA FORM') return base ? `ALOLA ${base}` : '';
  if (base && upper.includes(base)) return upper;   // Heat Rotom, Black/White Kyurem, Ash-Greninja, Hoopa Unbound...
  if (entry.kind === 'battle') {
    if (upper === 'SUNSHINE FORM') return base ? `SUNSHINE ${base}` : '';
    if (upper === 'ZEN MODE') return base ? `ZEN ${base}` : '';
    if (upper === 'PIROUETTE FORME') return base ? `PIROUETTE ${base}` : '';
    if (upper === 'BLADE FORME') return base ? `BLADE ${base}` : '';
  }
  if (upper === 'ORIGIN FORME') return base ? `${base}-ORIGIN` : '';
  if (upper === 'SKY FORME') return base ? `${base}-SKY` : '';
  if (upper === 'THERIAN FORME') return base ? `${base}-THERIAN` : '';
  if (upper === 'RESOLUTE FORM') return base ? `${base}-RESOLUTE` : '';
  if (upper === '10% FORME') return base ? `${base} 10%` : '';
  if (upper === 'COMPLETE FORME') return base ? `${base} COMPLETE` : '';
  if (/^(ATTACK|DEFENSE|SPEED) FORME$/.test(upper)) return base ? `${base}-${upper.split(' ')[0]}` : '';
  if (/^(SANDY|TRASH) CLOAK$/.test(upper)) return base ? `${base}-${upper.split(' ')[0]}` : '';
  if (base === 'ARCEUS' && ARCEUS_TYPES.has(raw)) return `ARCEUS-${upper}`;
  return '';
}

// Separate-species form rows (generation 6's 722 on, e.g. "Rotom-Heat", "Giratina-Origin", "Kyurem-Black"): their
// battle/preview display name, or '' for size/gender/cosmetic rows that keep their species' own name.
function formRowDisplayName(showdownName) {
  const raw = String(showdownName || '').trim();
  const dash = raw.indexOf('-');
  if (dash < 1) return '';
  const base = raw.slice(0, dash).toUpperCase(), rest = raw.slice(dash + 1).toUpperCase();
  if (rest === 'F' || rest === 'BLUE-STRIPED' || /^(SMALL|LARGE|SUPER)$/.test(rest)) return '';
  // (generation 7's forms are their base's name in the 3DS games: Lycanroc, Oricorio, Necrozma, Zygarde, Greninja, Rockruff)
  if (/^(LYCANROC|ORICORIO|NECROZMA|ZYGARDE|GRENINJA|ROCKRUFF)$/.test(base)) return '';
  if (rest === 'ALOLA') return `ALOLA ${base}`;   /* (as its look is named: formDisplayName) */
  if (base === 'ROTOM') return `${rest} ROTOM`;
  if (base === 'KYUREM') return `${rest} KYUREM`;
  if (base === 'HOOPA') return `HOOPA ${rest}`;
  return `${base}-${rest}`;
}

// Every form's model the 3DS conversion made (scripts/3ds2pkx make_pack.py's forms/NAME, listed in forms/forms.json),
// for the species the game has: its own (Bulbasaur to Deoxys, by tables) and the later generations' rows loaded
// (`pokemon`, generationPokemon's, with their national numbers): Mega Evolutions, Primal Reversion, battle forms, the
// forms the game gives a Pokémon by what it holds or knows (Arceus' types, Genesect's Drives, Giratina's Origin Forme,
// Keldeo's Resolute Form) or once (Vivillon's patterns...), the rest a player can choose as a Pokémon's look (an Alola
// form's), and female models (not a form's own female model) of the Pokémon whose own models are the 3DS games' (Victini
// on): a female Pokémon to Arceus has Battle Revolution's female model (ownLooks, ownModels), or looks like a male one,
// never a 3DS model beside her species' others. Each: { id, national, form (the 3DS games' number, FORM_FEMALE for a
// female model), kind, name, displayName, model, modelShiny, face, body, bodyShiny, icon, cry } (body and bodyShiny its PC box
// sprites for Colosseum, icon its box icon for XD, as boxIcon makes it; null without the conversion's body.png).
const FORM_FEMALE = 0x8000, OWN_LOOKS = new Set([201, 351, 386]), FIRST_3DS = 494;
// female3ds: the Pokémon to Arceus whose models are the 3DS games' too (the player chose 3DS for them: model-sources.js),
// whose female models are theirs.
function formModels(tables, modelsDirectory, pokemon = [], { female3ds = () => false } = {}) {
  if (!modelsDirectory) return [];
  const ids = new Map(), names = new Map();
  for (const each of tables.species || []) if (each.national >= 1 && each.national <= 386) { ids.set(each.national, each.id); if (each.name) names.set(each.national, each.name); }
  for (const each of pokemon) if (each.national && each.national < require('./generations').FIRST_FORM && !ids.has(each.national)) { ids.set(each.national, each.id); if (each.name) names.set(each.national, each.name); }
  const read = file => { try { const size = fs.statSync(file).size; return size >= 0x100 && size <= MAX_MODEL ? fs.readFileSync(file) : null; } catch { return null; } };
  const readPng = file => { try { return fs.existsSync(file) ? fs.readFileSync(file) : null; } catch { return null; } };
  const faceHeader = tables?.headers?.face || null, bodyHeader = tables?.headers?.body || null;
  const out = [];
  for (const [national, id] of ids) {
    if (OWN_LOOKS.has(national)) continue;   /* (the disc's own forms are those Pokémon's: Unown's letters, Castform's weather, Deoxys) */
    const folder = path.join(modelsDirectory, String(national));
    let listed;
    try { listed = JSON.parse(fs.readFileSync(path.join(folder, 'forms', 'forms.json'), 'utf8')); } catch { continue; }
    if (!Array.isArray(listed)) continue;
    const base = listed.find(each => each.kind === 'base') || null;
    for (const each of listed) {
      if (!FORM_FOLDER.test(String(each?.folder)) || !Number.isInteger(each.form) || each.form < 0 || each.form > 0x7F) continue;
      const kind = each.female ? 'female' : each.kind;
      if (kind === 'female' && each.form) continue;   /* (a form's female model: the form's own is enough) */
      if (kind === 'female' && national < FIRST_3DS && !female3ds(national)) continue;   /* (Battle Revolution's, or none: see above) */
      const dir = path.join(folder, 'forms', each.folder), model = read(path.join(dir, FILES.model));
      if (!model) continue;
      let face = null;
      if (faceHeader) {
        const facePng = readPng(path.join(dir, FILES.face));
        if (facePng) {
          try { face = spriteFile('face', faceHeader, facePng, readPng(path.join(dir, FILES.faceShiny)), threeDsFace); } catch (_) { face = null; }
        }
      }
      // its PC box pictures: Colosseum's body sprites, XD's icon (the game shows them for a Pokémon in this form)
      let body = null, bodyShiny = null, icon = null;
      const bodyPng = readPng(path.join(dir, FILES.body)), bodyShinyPng = bodyPng && readPng(path.join(dir, FILES.bodyShiny));
      if (bodyPng) {
        if (bodyHeader) {
          try { body = spriteFile('body', bodyHeader, bodyPng); } catch (_) { body = null; }
          try { bodyShiny = body && bodyShinyPng ? spriteFile('body', bodyHeader, bodyShinyPng) : null; } catch (_) { bodyShiny = null; }
        }
        icon = boxIconOrNone(bodyPng, bodyShinyPng);
      }
      out.push({ id, national, form: (each.female ? FORM_FEMALE : 0) | each.form, kind, name: String(each.name || each.folder),
        displayName: formDisplayName(names.get(national) || '', { ...each, kind }), model, modelShiny: read(path.join(dir, FILES.modelShiny)), face,
        body, bodyShiny, icon, cry: kind === 'mega' ? convertedCry(dir) : null });
    }
    void base;
  }
  // a form's row that Ultra Bursts as its base would (Necrozma's Dusk Mane and Dawn Wings): its base's Ultra Necrozma
  // under its own number too, as the game asks the row for it (host/gen6_mega.inc g6m_model)
  const generations = require('./generations');
  for (const each of pokemon) {
    const form = each.national >= generations.FIRST_FORM ? generations.formFile(each.national)?.species[each.national] : null;
    if (!form?.formOf || !ULTRA_BURST.has(form.formOf)) continue;
    for (const entry of out.filter(other => other.national === form.formOf && ULTRA_BURST.get(form.formOf) === other.form))
      out.push({ ...entry, id: each.id });
  }
  return out;
}
// The Pokémon whose forms' rows Ultra Burst, and the 3DS games' number of the form they become: Necrozma, Ultra Necrozma
const ULTRA_BURST = new Map([[800, 3]]);

// A later generation's Pokémon without a model of its own (its source not chosen, or not made yet) is Substitute's doll:
// the game's own doll model (its model table's row 413 in both games, which fightOutPokemonCreateSequence asks for by
// number, so colo_pack_model leaves it to the game's own table), its face and body pictures rendered from that model on
// the player's disc (doll-icons.js; none until they are, when the base's show) and no cry. The row's model id says so to Colosseum, which keeps a row's id when the Pokémon
// has no model; XD makes its rows from the base's, so SPEC's flag says so to it (DOLL_FLAG: host/xd/packs.c). A game
// from before the flag shows the base standing in, with the doll's icons.
const DOLL_MODEL = 413, DOLL_FLAG = 1;
// a short silence: what the doll "cries" (host/packcries.c plays a Pokémon's own cry in place of its base's)
const SILENT_CRY = (() => {
  const samples = new Int16Array(400), wav = Buffer.alloc(44 + samples.length * 2);
  wav.write('RIFF', 0, 'latin1'); wav.writeUInt32LE(36 + samples.length * 2, 4); wav.write('WAVEfmt ', 8, 'latin1');
  wav.writeUInt32LE(16, 16); wav.writeUInt16LE(1, 20); wav.writeUInt16LE(1, 22); wav.writeUInt32LE(8000, 24); wav.writeUInt32LE(16000, 28);
  wav.writeUInt16LE(2, 32); wav.writeUInt16LE(16, 34); wav.write('data', 36, 'latin1'); wav.writeUInt32LE(samples.length * 2, 40);
  return { rate: 8000, samples, wav, silent: true };
})();
// `images`: the doll's rendered pictures ({ face, body }, PNGs), or none yet
let dollCache = null;
function dollLooks(tables, images = {}) {
  const { face = null, body = null } = images || {};
  if (dollCache?.tables === tables && dollCache.face === face && dollCache.body === body) return dollCache.looks;
  const sprite = make => { try { return make(); } catch (_) { return undefined; } };
  const looks = {
    assets: { face: face && tables?.headers?.face ? sprite(() => spriteFile('face', tables.headers.face, face, null, decodePng)) : undefined,
      body: body && tables?.headers?.body ? sprite(() => spriteFile('body', tables.headers.body, body)) : undefined },
    images: { body, face }, icon: body ? boxIconOrNone(body, null) : null, cry: SILENT_CRY, doll: true
  };
  dollCache = { tables, face, body, looks };
  return looks;
}
// A row with the doll's model id (see dollLooks)
function withDollModel(row) { const out = Buffer.from(row); out.writeUInt32BE(DOLL_MODEL, ROW.model); return out; }

function convertedCry(folder, listing = false) {
  const file = path.join(folder, FILES.cry);
  try {
    if (fs.statSync(file).size > MAX_WAV) return null;
    if (listing) return { file };
    const wav = fs.readFileSync(file);
    return { ...readCry(wav), wav };
  } catch (_) { return null; }
}

// A converted Pokémon's own model, icons and cry, as a pack's are, or none. A cry that can't be read is left out.
// listing: only what a list of Pokémon shows (the Pokédex's, the team builder's), so it can't be written into the game's
// files: the game's sprite files and box icon, which take most of the time, are left out, and its models and cry are
// their files' paths, to be read when one is shown or played (a few hundred models are well over a hundred megabytes).
function ownLooks(folder, tables, { faceReader = battleRevolutionFace, listing = false, bodyOnly = false } = {}) {
  const file = name => { const at = path.join(folder, name); return fs.existsSync(at) ? fs.readFileSync(at) : null; };
  const modelFile = listing ? name => { const at = path.join(folder, name); return fs.existsSync(at) ? at : null; } : file;
  const cry = convertedCry(folder, listing);
  const model = modelFile(FILES.model);
  if (!model) return { assets: {}, images: {}, cry };
  const body = file(FILES.body), bodyShiny = file(FILES.bodyShiny);
  const face = bodyOnly ? null : file(FILES.face), faceShiny = bodyOnly ? null : file(FILES.faceShiny);
  const sprite = make => { if (listing) return undefined; try { return make(); } catch (_) { return undefined; } };
  // its form 1, where the conversion made it: the form it changes into in battle (Cherrim's Sunshine Form: the game's
  // host/gen4.c), or the East Sea's Shellos and Gastrodon (host/pokemonlook.c gives a Pokémon its sea), with that sea's
  // face (Battle Revolution's)
  const formModel = modelFile(FILES.formModel), formModelShiny = modelFile(FILES.formModelShiny), formFace = bodyOnly ? null : file(FILES.formFace);
  const formSize = formModel ? (listing ? fs.statSync(formModel).size : formModel.length) : 0;
  const forms = formSize >= 0x100 ? [{ form: 1, model: formModel, modelShiny: formModelShiny || null,
    ...(formFace ? { face: sprite(() => spriteFile('face', tables.headers.face, formFace, file(FILES.formFaceShiny), faceReader)) } : {}) }] : [];
  // a female one's model, where the conversion made one (Battle Revolution's: Shinx's mane, Pikachu's tail)
  const female = femaleLooks(folder, { listing });
  if (female) forms.push({ form: FORM_FEMALE, ...female });
  return {
    forms,
    assets: { model, modelShiny: modelFile(FILES.modelShiny) || undefined,
      body: body ? sprite(() => spriteFile('body', tables.headers.body, body)) : undefined,
      bodyShiny: bodyShiny ? sprite(() => spriteFile('body', tables.headers.body, bodyShiny)) : undefined,
      face: face ? sprite(() => spriteFile('face', tables.headers.face, face, faceShiny, faceReader)) : undefined },
    images: { body, bodyShiny, face, faceShiny }, icon: listing ? null : boxIconOrNone(body, bodyShiny), cry, converted: true, ...(listing ? { listing: true } : {})
  };
}

// The game's own Pokémon (Bulbasaur to Deoxys) whose Battle Revolution models are made, for the player who has them
// replace every model: [{ id, national, model, modelShiny, female }] (modelShiny null without one; female its female
// models, femaleLooks'), for compile's LOOK chunk (and FORM's, for the female ones).
// modelsDirectory has a folder for each National Pokédex number, as generationPokemon's; a model that isn't there, or
// can't be one, leaves that Pokémon looking as on the disc.
function ownModels(tables, modelsDirectory, numbers = OWN_NATIONALS) {
  const read = (folder, name) => {
    const at = path.join(folder, name);
    try {
      const size = fs.statSync(at).size;
      return size >= 0x100 && size <= MAX_MODEL ? fs.readFileSync(at) : null;
    } catch { return null; }
  };
  const looks = [];
  for (const national of numbers) {
    const species = tables.species.find(each => each.national === national);
    if (!species) continue;
    const folder = path.join(modelsDirectory, String(national)), model = read(folder, FILES.model);
    if (model) looks.push({ id: species.id, national, model, modelShiny: read(folder, FILES.modelShiny), female: femaleLooks(folder) });
  }
  return looks;
}

// A Battle Revolution Pokémon's female models in its folder (make_pack.py's model-female.pkx and its shiny one), as
// { model, modelShiny }, or null where the conversion made none (a Pokémon whose female one looks like a male one, or
// models made before the converter made them). listing: their files' paths (ownLooks).
function femaleLooks(folder, { listing = false } = {}) {
  const read = name => {
    const at = path.join(folder, name);
    try {
      const size = fs.statSync(at).size;
      return size >= 0x100 && size <= MAX_MODEL ? (listing ? at : fs.readFileSync(at)) : null;
    } catch { return null; }
  };
  const model = read(FILES.femaleModel);
  return model ? { model, modelShiny: read(FILES.femaleModelShiny) } : null;
}

// A later generation's Pokémon (src/generations.js build), as packs' Pokémon are: rows of their own, with that
// generation's new moves among the moves they can learn, and their looks from the source the player chose for them
// (src/model-sources.js): a folder for each National Pokédex number with model.pkx, model-shiny.pkx and its icons.
//   - modelsDirectories: each generation's folder ({ 4: ..., 5: ..., 6: ..., 7: ... }), none for a generation whose source
//     is the doll; sources: each generation's source ('pbr', '3ds' or 'substitute'), whose faces are read as that source
//     makes them (by default Generation 4's are Battle Revolution's and the rest the 3DS games');
//   - formsDirectory: where the 3DS converter's forms are (forms/NAME folders), whatever the generations' sources;
//   - ownDirectory and ownSource: the game's own Pokémon's other models, for a form of one of them (an Alola form) without
//     a model of its own, which looks as its base does.
// A Pokémon with no model there is Substitute's doll (dollLooks), but a form of one of the game's own Pokémon, which is
// that Pokémon until its own model is made; dollImages: the doll's pictures (dollLooks). modelsDirectory: the older
// option, Generation 4's folder.
// listing: each Pokémon's looks as a list shows them (ownLooks), not to be written into the game's files.
function generationPokemon(tables, built, { modelsDirectory = null, modelsDirectories = null, sources = null, formsDirectory = null, ownDirectory = null, ownSource = null, dollImages = null, listing = false, bodyOnly = false } = {}) {
  const generationsLib = require('./generations');
  // the generation's moves, and its abilities where its rules are on (the game has them then: host/gen4.c)
  const withMoves = { ...tables, ...(built.typeNames ? { types: built.typeNames } : {}),
    moves: new Map([...tables.moves, ...built.moves.map(move => [key(move.name), move.id])]),
    abilities: new Map([...tables.abilities, ...(built.abilities || []).map(([name, id]) => [key(name), id])]) };
  const target = value => {
    const match = /^generation:(\d+)$/.exec(String(value));
    if (match) return generationsLib.speciesId(Number(match[1]));
    return findSpecies(tables, value, 'evolution "into"').id;
  };
  const generationOf = national => national <= 493 ? 4 : national <= 649 ? 5 : national <= 721 ? 6 : 7;
  const sourceFor = generation => sources?.[generation] ?? (generation >= 5 ? '3ds' : 'pbr');
  const dirFor = generation => modelsDirectories ? modelsDirectories[generation] ?? null : generation === 4 ? modelsDirectory : null;
  const readerFor = source => source === '3ds' ? threeDsFace : battleRevolutionFace;
  const forms3ds = formsDirectory ?? modelsDirectories?.[6] ?? modelsDirectories?.[7] ?? null;
  const none = () => ({ assets: {}, images: {}, cry: null });
  const pokemon = [], problems = [];
  for (const { id, number, generation, spec } of built.species) {
    try {
      const made = buildRow(spec, withMoves, target);
      const source = sourceFor(generation), dir = dirFor(generation);
      let own = dir ? ownLooks(path.join(dir, String(number)), tables, { faceReader: readerFor(source), listing, bodyOnly }) : none();
      // a form (FIRST_FORM on): its base's looks and cry, with its form's own model where it has one (the 3DS converter's
      // forms/NAME folder, or Battle Revolution's for a fourth-generation Pokémon's)
      const form = number >= generationsLib.FIRST_FORM ? generationsLib.formFile(number)?.species[number] : null;
      let assetSource = source;
      if (form?.formOf) {
        const ownBase = form.formOf <= 386;
        const baseSource = ownBase ? ownSource : sourceFor(generationOf(form.formOf));
        const baseDir = ownBase ? (ownSource && ownSource !== 'original' ? ownDirectory : null) : dirFor(generationOf(form.formOf));
        assetSource = baseSource;
        own = baseDir ? ownLooks(path.join(baseDir, String(form.formOf)), tables, { faceReader: readerFor(baseSource), listing, bodyOnly }) : none();
        own = { ...own, forms: (own.forms || []).filter(each => !(each.form & FORM_FEMALE)) };   /* (its base's female model isn't the form's) */
        for (const formDir of [forms3ds, baseDir].filter(Boolean)) {
          const folder = form.folder && path.join(formDir, String(form.formOf), 'forms', form.folder);
          if (!folder || !fs.existsSync(path.join(folder, FILES.model))) continue;
          const looks = ownLooks(folder, tables, { faceReader: formDir === forms3ds ? threeDsFace : readerFor(baseSource), listing, bodyOnly });
          // (and its form's box icon, made from the form's body.png as its body sprites are: XD's PC box and party list
          // show it, where without it they show its base's, an orange Vulpix for an Alolan one; and its form's own cry,
          // where the 3DS games have one: Shaymin's Sky Forme, the Therian Formes, Kyurem's, Lycanroc's)
          own = { ...own, assets: { ...own.assets, ...looks.assets }, images: { ...own.images, ...looks.images }, icon: looks.icon || own.icon || null,
            cry: looks.cry || own.cry };
          if (formDir === forms3ds) assetSource = '3ds';
          break;
        }
        // one of the game's own Pokémon's forms without a model: that Pokémon, as its row's base is
        if (ownBase && !own.assets.model) own = { ...own, ownBase: true };
      }
      const doll = !own.assets.model && !own.ownBase;
      // (with its own cry, where one was made without the model)
      if (doll) {
        const looks = bodyOnly ? { assets: {}, images: { body: dollImages?.body }, doll: true } : dollLooks(tables, dollImages);
        own = { ...looks, cry: own.cry || SILENT_CRY };
      }
      pokemon.push({ pack: `generation-${generation}`, folder: String(number), key: `generation:${number}`, id, ...made,
        ...(doll ? { row: withDollModel(made.row) } : {}), national: number,
        ...(form ? { displayName: formRowDisplayName(form.name) } : {}),
        ...own, packName: `Generation ${generation}`, author: '',
        credits: assetSource === '3ds' && !doll ? 'Pokémon Showdown\'s data (MIT); StarsMmd\'s Blender-Addon-Gamecube-Models (GPL-3.0) & SPICA' : 'Pokémon Showdown\'s data (MIT)',
        generation, assetSource: doll ? 'substitute' : assetSource });
    } catch (error) {
      problems.push({ pack: `generation-${generation}`, entry: `#${number} ${spec.name}`, message: error.message });
    }
  }
  return { pokemon, problems };
}

// The tables a pack's pokemon.json is read against (loadPacks): the game's (readGameTables), and all seven generations'
// for `built` (generations.build's, for the settings):
//   - the Fairy type, with Gen 6 types on;
//   - the later generations' moves and abilities (generations.laterNames), the game's where the settings give it them;
//   - their Pokémon: those the settings bring (`pokemon`, generationPokemon's) as the game's own are, and any other of
//     theirs as a base or a cry, made as it would be with its generation on (`looks`: generationPokemon's options, for
//     its model, sprites and cry).
function packTables(tables, built, pokemon = [], looks = {}) {
  const generationsLib = require('./generations');
  const later = generationsLib.laterNames(built), made = new Map();
  const fullName = number => later.species(number)?.name || null;
  const out = { ...tables, ...(built?.typeNames ? { types: built.typeNames } : {}), later,
    species: [...(tables.species || []), ...pokemon.map(each => ({ id: each.id, national: each.national, name: each.name, fullName: fullName(each.national), row: each.row, looks: each }))] };
  later.makeSpecies = value => {
    const number = later.species(value)?.number;
    if (!number) return null;
    if (!made.has(number)) {
      const one = generationsLib.oneSpecies(tables, built, number, later);
      const entry = one && generationPokemon(tables, { ...built, species: [one] }, looks).pokemon[0];
      made.set(number, entry ? { id: null, national: number, name: entry.name, fullName: fullName(number), row: entry.row, looks: entry } : null);
    }
    return made.get(number);
  };
  // the model id of the game's own Pokémon a later one's row starts from (generations.speciesSpec's stand-in), or null
  later.standInModel = value => {
    const number = later.species(value)?.number, one = number && generationsLib.oneSpecies(tables, built, number, later);
    const standIn = one && (tables.species || []).find(each => key(each.name) === key(one.spec.base));
    return standIn ? standIn.row.readUInt32BE(ROW.model) : null;
  };
  return out;
}

// ownRows writes pack evolutions into their source Pokémon. Keep cached previews pristine across Reload,
// copying only the rows and overflow lists that may change. Sprites and other assets stay shared.
function previewEvolutionRows(pokemon, packs) {
  const sources = new Set(packs.flatMap(pack => (pack.evolvesFrom || []).map(each => each.from)));
  if (!sources.size) return pokemon;
  return pokemon.map(each => sources.has(each.id) ? {
    ...each, row: Buffer.from(each.row),
    more: each.more && { ...each.more, evolutions: [...each.more.evolutions] }
  } : each);
}

// The game's own Pokémon as a later generation has them (src/generations.js ownSpecies), and with the evolutions into
// pack Pokémon their "evolvesFrom" gives (`packs`, loadPacks'), as the parts of their rows the game's file changes:
// [{ id, evolutions (5 of 6 bytes), moves (20 of 4) }], only those that differ from the disc. The evolutions go in the
// row's free places after the game's own, the generation's first, and only into Pokémon that were loaded (`pokemon`,
// generationPokemon's).
function ownRows(tables, built, pokemon, packs = []) {
  const generationsLib = require('./generations');
  const loaded = new Set(pokemon.map(each => each.id));
  const target = value => {
    const match = /^generation:(\d+)$/.exec(String(value));
    if (!match) return findSpecies(tables, value, 'evolution "into"').id;
    const id = generationsLib.speciesId(Number(match[1]));
    if (!loaded.has(id)) throw new Error('not loaded');
    return id;
  };
  const changed = new Map(), problems = [];
  const rowOf = species => {
    if (!changed.has(species.id)) changed.set(species.id, { species,
      evolutions: Buffer.from(species.row.subarray(ROW.evolutions, ROW.evolutions + EVOLUTIONS * 6)),
      moves: Buffer.from(species.row.subarray(ROW.moves, ROW.moves + LEVEL_MOVES * 4)), more: { evolutions: [], moves: [] } });
    return changed.get(species.id);
  };
  // An evolution in the row's first free place; false when all five are taken
  const add = (evolutions, bytes) => {
    let free = 0;
    while (free < EVOLUTIONS && evolutions[free * 6]) free++;
    if (free === EVOLUTIONS) return false;
    bytes.copy(evolutions, free * 6);
    return true;
  };
  for (const own of built.ownSpecies || []) {
    const species = tables.species.find(each => each.id === own.id);
    if (!species?.row) continue;
    const row = rowOf(species);
    for (const evolution of own.evolutions) {
      let bytes;
      try { bytes = evolutionBytes(evolution, tables, target); } catch { continue; }
      // (past the row's five, in the MORE chunk: Eevee's Leafeon, Glaceon and Sylveon)
      if (!add(row.evolutions, bytes)) {
        if (row.more.evolutions.length < MORE_EVOLUTIONS) row.more.evolutions.push(bytes);
        else problems.push({ pack: 'generation', entry: species.name, message: 'has no room for another evolution, so one is left out' });
      }
    }
    row.moves.fill(0);
    own.levelUp.slice(0, LEVEL_MOVES).forEach(([level, move], i) => { row.moves[i * 4] = level; row.moves.writeUInt16BE(move, i * 4 + 2); });
    row.more.moves = own.levelUp.slice(LEVEL_MOVES, LEVEL_MOVES + MORE_MOVES);
  }
  for (const each of packs) for (const { from, bytes } of each.evolvesFrom || []) {
    const species = tables.species.find(item => item.id === from);
    // from a later generation's Pokémon: into its own row, which the game's file has whole
    const later = !species && pokemon.find(item => item.id === from);
    if (later) {
      const evolutions = later.row.subarray(ROW.evolutions, ROW.evolutions + EVOLUTIONS * 6);
      later.more = later.more || { evolutions: [], moves: [] };
      const already = Array.from({ length: EVOLUTIONS }, (_, i) => evolutions.subarray(i * 6, i * 6 + 6)).some(have => have.equals(bytes)) ||
        later.more.evolutions.some(have => have.equals(bytes));
      if (!already && !add(evolutions, bytes)) {
        if (later.more.evolutions.length < MORE_EVOLUTIONS) later.more.evolutions.push(bytes);
        else problems.push({ pack: each.pack, entry: each.folder, message: `${later.name} has no room for another evolution, so its evolution into this one is left out` });
      }
      continue;
    }
    if (!species?.row) continue;
    const row = rowOf(species);
    const already = Array.from({ length: EVOLUTIONS }, (_, i) => row.evolutions.subarray(i * 6, i * 6 + 6)).some(have => have.equals(bytes)) ||
      row.more.evolutions.some(have => have.equals(bytes));
    if (!already && !add(row.evolutions, bytes)) {
      if (row.more.evolutions.length < MORE_EVOLUTIONS) row.more.evolutions.push(bytes);
      else problems.push({ pack: each.pack, entry: each.folder, message: `${species.name} has no room for another evolution, so its evolution into this one is left out` });
    }
  }
  const rows = [...changed.values()]
    .filter(({ species, evolutions, moves, more }) => !evolutions.equals(species.row.subarray(ROW.evolutions, ROW.evolutions + EVOLUTIONS * 6))
      || !moves.equals(species.row.subarray(ROW.moves, ROW.moves + LEVEL_MOVES * 4)) || more.evolutions.length || more.moves.length)
    .map(({ species, evolutions, moves, more }) => ({ id: species.id, evolutions, moves, more }));
  return { rows, problems };
}

// --- A game's Pokémon as a pack (the Pokédex's Make a pack) ----------------------------------

// A species row as a pokemon.json that makes the same row again: buildRow from it gives the very bytes the game has.
// Moves, abilities and Pokémon are named where the name finds the same one again, else numbered; anything a
// pokemon.json can't say is left out, and so stays the base's, which is this Pokémon.
// A later generation's Pokémon (in a pack's tables: packTables) is its base by its full name, with its later moves and
// abilities by their names, and Fairy where it is.
function exportSpec(tables, value) {
  const species = packSpecies(tables, value, 'Pokémon'), row = species.row, spec = { base: species.fullName || species.name, name: species.name };
  const later = tables.later;
  const byName = (names, map, id) => (names?.get(id) && map.get(key(names.get(id))) === id ? names.get(id) : id);
  const discMoves = new Set(tables.moves.values());
  const typeNames = tables.types.includes('fairy') ? pokedex.TYPE_NAMES : pokedex.TYPES;
  const types = [row[ROW.types], row[ROW.types + 1]];
  if (types.every(id => typeNames[id] && typeNames[id] !== '???'))
    spec.types = (types[0] === types[1] ? types.slice(0, 1) : types).map(id => typeNames[id]);
  const abilityName = id => ([...tables.abilities.values()].includes(id) ? byName(tables.abilityNames, tables.abilities, id) : null) ?? later?.abilityName(id) ?? null;
  const abilities = [row[ROW.abilities], row[ROW.abilities + 1]];
  if (abilities[0] && abilities.every(id => !id || abilityName(id) !== null))
    spec.abilities = abilities.filter(Boolean).map(abilityName);
  for (const [field, at, lowest, highest] of [['stats', ROW.stats, 1, 255], ['evYield', ROW.evYield, 0, 3]]) {
    const values = {};
    STATS.forEach((stat, i) => { const v = row.readUInt16BE(at + i * 2); if (v >= lowest && v <= highest) values[stat] = v; });
    if (Object.keys(values).length) spec[field] = values;
  }
  if (row[ROW.catchRate]) spec.catchRate = row[ROW.catchRate];
  if (row.readUInt16BE(ROW.exp)) spec.baseExp = row.readUInt16BE(ROW.exp);
  if (row.readUInt16BE(ROW.friendship) <= 255) spec.baseFriendship = row.readUInt16BE(ROW.friendship);
  if (GROWTH[row[ROW.growth]]) spec.growthRate = GROWTH[row[ROW.growth]];
  const gender = genderOf(row[ROW.gender]);
  if (gender !== undefined) spec.gender = gender;
  const height = row.readUInt16BE(ROW.height), inches = Math.floor(height / 100) * 12 + height % 100;
  if (height % 100 < 12 && inches) spec.height = shortest(inches * 0.0254, m => Math.max(1, Math.round(m / 0.0254)) === inches);
  const weight = row.readUInt16BE(ROW.weight);
  if (weight) spec.weight = shortest(weight / 22.0462, kg => kg <= 2000 && Math.max(1, Math.round(kg * 22.0462)) === weight);
  const moves = [];
  for (let i = 0; i < LEVEL_MOVES; i++) {
    const level = row[ROW.moves + i * 4], move = row.readUInt16BE(ROW.moves + i * 4 + 2);
    if (!level || !move) break;
    // (a later generation's by its name: its number is the game's, not its own)
    moves.push([level, discMoves.has(move) || !later ? byName(tables.moveNames, tables.moves, move) : later.moveName(move)]);
  }
  if (moves.length && moves.every(([level, move], i) => move !== null && (!i || moves[i - 1][0] <= level))) spec.moves = moves;
  spec.tms = [];
  for (let i = 0; i < TM_COUNT + HM_COUNT; i++)
    if (row[ROW.tms + i]) spec.tms.push(i < TM_COUNT ? `TM${String(i + 1).padStart(2, '0')}` : `HM${String(i - TM_COUNT + 1).padStart(2, '0')}`);
  const evolutions = [];
  for (let i = 0; i < EVOLUTIONS; i++) if (row[ROW.evolutions + i * 6]) evolutions.push(evolutionSpec(row, ROW.evolutions + i * 6, tables));
  if (evolutions.every(Boolean)) spec.evolutions = evolutions;
  return spec;
}

// A gender ratio as a pokemon.json gives it (buildRow's out of 256, one under), or undefined where none gives it again
function genderOf(value) {
  if (value === 255) return 'genderless';
  const percent = value === 0 ? 0 : value === 254 ? 100 : shortest((value + 1) / 2.56, p => p >= 0 && p <= 100 && Math.max(0, Math.min(254, Math.round(p * 2.56) - 1)) === value);
  return percent;
}

// `value` with as few decimals as `again` still takes as the same
function shortest(value, again) {
  for (let places = 0; places <= 6; places++) {
    const rounded = Number(value.toFixed(places));
    if (again(rounded)) return rounded;
  }
  return undefined;
}

// A row's evolution (6 bytes at `at`) as a pokemon.json's, or null for one a pokemon.json can't say
function evolutionSpec(row, at, tables) {
  const kind = row[at], condition = row.readUInt16BE(at + 2), into = speciesRef(tables, row.readUInt16BE(at + 4));
  // (the second byte is only kind 20's level, Cosmoem's 53)
  if (into === null || (row[at + 1] && (kind !== EVOLVE.heldItem || row[at + 1] > 100))) return null;
  const itemName = id => {
    const name = require('./evolution-ways').ITEMS[id];
    return name && EVOLUTION_ITEMS[key(name)] === id ? name : null;
  };
  const level = (extra = {}) => (condition >= 1 && condition <= 100 ? { into, level: condition, ...extra } : null);
  const none = way => (condition ? null : { into, ...way });
  switch (kind) {
    case EVOLVE.friendship: return none({ friendship: true });
    case EVOLVE.friendshipDay: return none({ friendship: 'day' });
    case EVOLVE.friendshipNight: return none({ friendship: 'night' });
    case EVOLVE.level: return level();
    case EVOLVE.trade: return none({ trade: true });
    case EVOLVE.tradeItem: {
      // (or one of the fourth generation's, Rhydon's Protector)
      const later = require('./evolution-ways').LATER_ITEMS[condition];
      const name = itemName(condition) || (later && GEN4_TRADE_ITEMS[key(later)] === condition ? later : null);
      return name ? { into, trade: name } : null;
    }
    case EVOLVE.tradeFor: { const other = speciesRef(tables, condition); return other === null ? null : { into, trade: true, tradeFor: other }; }
    case EVOLVE.item: return itemName(condition) ? { into, item: itemName(condition) } : null;
    case EVOLVE.beauty: return condition <= 255 ? { into, beauty: condition } : null;
    case EVOLVE.knowsMove: { const move = condition && byMoveName(tables, condition); return move ? { into, knowsMove: move } : null; }
    case EVOLVE.withPokemon: { const other = speciesRef(tables, condition); return other === null ? null : { into, withPokemon: other }; }
    case EVOLVE.heldItem: return itemName(condition) ? { into, heldItem: itemName(condition), ...(row[at + 1] ? { level: row[at + 1] } : {}) } : null;
  }
  for (const [field, ways] of Object.entries(LEVEL_WITH)) {
    const found = ways.find(([, value]) => value === kind);
    if (found) return level({ [field]: found[0] });
  }
  return null;
}

// A move by its name where the name finds it again, else its number (which "knowsMove" takes as well)
const byMoveName = (tables, id) => (tables.moveNames?.get(id) && tables.moves.get(key(tables.moveNames.get(id))) === id ? tables.moveNames.get(id)
  : tables.later?.moveName(id) ?? id);

// JSON as a person would write it: two spaces in, a list or object on one line where it fits in 100 characters, and a
// long list of numbers or names (TMs) wrapped to that width
function formatJson(value, indent = '') {
  const inline = item => (item === null || typeof item !== 'object' ? JSON.stringify(item)
    : Array.isArray(item) ? `[${item.map(inline).join(', ')}]`
      : Object.keys(item).length ? `{ ${Object.entries(item).map(([name, each]) => `${JSON.stringify(name)}: ${inline(each)}`).join(', ')} }` : '{}');
  const flat = inline(value), inner = `${indent}  `;
  if (value === null || typeof value !== 'object' || (indent && flat.length + indent.length <= 100)) return flat;
  if (Array.isArray(value) && value.length && value.every(item => item === null || typeof item !== 'object')) {
    const lines = [''];
    for (const item of value.map(inline)) {
      const line = lines[lines.length - 1];
      if (line && inner.length + line.length + item.length + 2 > 100) lines.push(item);
      else lines[lines.length - 1] = line ? `${line}, ${item}` : item;
    }
    return `[\n${lines.map(line => inner + line).join(',\n')}\n${indent}]`;
  }
  const items = Array.isArray(value) ? value.map(item => inner + formatJson(item, inner))
    : Object.entries(value).map(([name, item]) => `${inner}${JSON.stringify(name)}: ${formatJson(item, inner)}`);
  if (!items.length) return flat;
  return Array.isArray(value) ? `[\n${items.join(',\n')}\n${indent}]` : `{\n${items.join(',\n')}\n${indent}}`;
}

// One of the game's Pokémon (a row's number) as a pokemon.json names it: by name, or its National Pokédex number
// where another has the name first, or null where neither finds it again
function speciesRef(tables, id) {
  const species = tables.species.find(each => each.id === id);
  if (!species) return null;
  const finds = value => { try { return findSpecies(tables, value, '').id === id; } catch { return false; } };
  return finds(species.name) ? species.name : finds(species.national) ? species.national : null;
}

// A later generation's ability (77 on, which the game has under that generation's rules) by its name there
function laterAbility(id) {
  if (id <= ABILITY_COUNT) return undefined;
  try {
    const generations = require('./generations'), number = generations.abilityNumber(id);   // 124: Tangled Feet; 125 on: generations 5 and 6's
    return (generations.load(4).abilities[number] || generations.load(6).abilities[number] || generations.load(7).abilities[number])?.name;
  } catch { return undefined; }
}

// An ability's display name from the game's table (1..77) or a later generation's (78+).
function abilityDisplayName(tables, id) {
  if (!id) return null;
  const own = tables?.abilityNames?.get(id)
    ?? (tables?.abilities ? [...tables.abilities].find(([, value]) => value === id)?.[0] : null);
  const name = own ?? laterAbility(id);
  return name ? pokedex.displayName(name) : null;
}

// Where a later generation's Pokémon's looks and cry are from, for the Pokédex.
function generationNote(each) {
  const is3ds = each.assetSource === '3ds';
  const source = is3ds ? '3DS Pokémon ROM' : 'Battle Revolution disc';
  const genLabel = each.generation === 6 ? '5 and 6' : each.generation;
  const start = `Added by the Generation ${genLabel} Pokémon setting`, end = 'From Pokémon Showdown\'s data.';
  if (each.doll) return `${start}. Until it has a model of its own, it's a Substitute doll${each.cry?.silent ? ', with no cry' : ''}: choose where its models come from under Settings → Later generations → Pokémon models. ${end}`;
  if (each.ownBase) return `${start}. It looks like ${each.base.name} until its own model is made. ${end}`;
  const made = `with its ${each.cry ? 'model, icons and cry' : 'model and icons'} from your ${source} (StarsMmd's Blender-Addon-Gamecube-Models writes the models)`;
  return `${start}, ${made}.${each.cry ? '' : ` ${each.base.name}'s cry stands in for its own.`} ${end}`;
}

// A row's evolutions as the Pokédex names them: what each evolves into (a loaded Pokémon's key, else the game's
// Pokémon's National Pokédex number), and how (evolution-ways.js, with how Platinum differs for a later generation's).
// `from`: the National Pokédex number of the Pokémon the row is, for Platinum's way: given for a later generation's
// Pokémon, and for the game's own Pokémon's evolutions into one.
function rowEvolutions(row, start, pokemon, tables, from) {
  const evolutionWays = require('./evolution-ways');
  const speciesName = id => pokemon.find(each => each.id === id)?.name || tables.species.find(each => each.id === id)?.name;
  const out = { evolutions: [], evolutionWays: [] }, names = [];
  for (let i = 0; i < EVOLUTIONS; i++) {
    const at = start + i * 6, id = row.readUInt16BE(at + 4);
    if (!row[at] || !id) continue;
    const loaded = pokemon.find(each => each.id === id), national = loaded ? loaded.national : tables.species.find(each => each.id === id)?.national;
    const into = loaded?.key || national;
    if (!into) continue;
    const way = evolutionWays.describeBytes(row, at, { speciesName: name => speciesName(name) && pokedex.displayName(speciesName(name)) });
    const platinum = from && national ? evolutionWays.platinumWay(from, national) : null;
    out.evolutions.push(into);
    out.evolutionWays.push(platinum ? { ...way, note: [way.note, platinum].filter(Boolean).join(' ') } : way);
    names.push(pokedex.displayName(speciesName(id) || ''));
  }
  out.evolutionWays = evolutionWays.overlappingLevels(out.evolutionWays, names);
  return out;
}

// What the Pokédex shows of each: as its own entries do (pokedex.js), and where it's from.
// A form with a row of its own (generations.js FIRST_FORM on: Alolan Vulpix, Rotom's appliances), for the Pokédex to show
// under its base's Look menu: its base's National Pokédex number (formOf), its name in an evolution chain as the editor's
// Form list has it ("Vulpix (Alola)"), and the look (formLooks' id, its folder) that is this form.
function formRowOf(each) {
  const generations = require('./generations');
  if (!each.generation || !(each.national >= generations.FIRST_FORM)) return {};
  const form = generations.formFile(each.national)?.species[each.national];
  if (!form?.formOf) return {};
  const [base, ...forme] = String(form.name || '').split('-');
  return { formOf: form.formOf, ...(forme.length ? { formName: `${base} (${forme.join(' ')})` } : {}),
    ...(form.folder && FORM_FOLDER.test(form.folder) ? { formLook: `${FORM_LOOK}${form.folder}` } : {}) };
}

function pokedexEntries(pokemon, tables) {
  const TYPES = pokedex.TYPE_NAMES;
  return pokemon.map(each => {
    const row = each.row, types = [TYPES[row[ROW.types]], TYPES[row[ROW.types + 1]]];
    const height = row.readUInt16BE(ROW.height);
    const abilities = [row[ROW.abilities], row[ROW.abilities + 1]].filter(Boolean)
      .map(id => abilityDisplayName(tables, id)).filter(Boolean);
    const { evolutions, evolutionWays } = rowEvolutions(row, ROW.evolutions, pokemon, tables, each.generation ? each.national : null);
    const shownGeneration = each.generation && each.national >= 494 && each.national <= 649 ? 5 : each.generation;
    return { pack: { id: each.pack, name: each.packName, author: each.author, credits: each.credits, folder: each.folder, key: each.key },
      packId: each.id, national: each.national || each.base.national, base: each.base.name, form: each.form,
      name: each.form ? `${pokedex.displayName(each.name)} (${each.form})` : pokedex.displayName(each.name), description: each.description,
      types: types[0] === types[1] ? types.slice(0, 1) : types, abilities: [...new Set(abilities)],
      height: `${Math.floor(height / 100)}'${String(height % 100).padStart(2, '0')}"`, weight: `${(row.readUInt16BE(ROW.weight) / 10).toFixed(1)} lbs`,
      catchRate: row[ROW.catchRate], stats: STATS.map((_, i) => row.readUInt16BE(ROW.stats + i * 2)),
      evolutions, evolutionWays, ...formRowOf(each),
      hasModel: Boolean(each.assets.model), hasShinyModel: Boolean(each.assets.modelShiny), doll: Boolean(each.doll),
      status: each.generation
        ? { kind: 'generation', label: `Generation ${shownGeneration}`, locked: false,
          note: generationNote(each) }
        : { kind: 'pack', label: each.form ? `${each.form} form, from a pack` : 'From a pack', locked: false,
          note: `${each.packName}${each.author ? `, by ${each.author}` : ''}. Based on ${each.base.name}.${each.description ? ` ${each.description}` : ''}` +
            `${each.credits ? ` Credits: ${each.credits}` : ''}` } };
  });
}

// Overlay the active generation settings (Fairy type, Gen 4/6 regular abilities, Gen 6 base stats and hidden abilities)
// onto the Pokédex's disc species and pack/generation entries. Works for both Colosseum and XD (disc species match by
// National Pokédex number; pack/generation entries match by Colosseum packId).
function applyBuiltToPokedex(species, packs, { tables, built } = {}) {
  if (!built) return;
  const speciesByNational = new Map(species.map(entry => [entry.national, entry]));
  const idToNational = new Map((tables?.species || []).map(each => [each.id, each.national]));
  const packById = new Map(packs.map(entry => [entry.packId, entry]));
  if (built.types) {
    const fairy = require('./generations').loadFairy();
    for (const entry of species) if (fairy.species[entry.national]) entry.types = [...new Set(fairy.species[entry.national])];
  }
  for (const change of built.rules?.species || []) {
    const entry = speciesByNational.get(idToNational.get(change.id));
    if (!entry) continue;
    const abilities = [...new Set((change.abilities || []).map(id => abilityDisplayName(tables, id)).filter(Boolean))];
    if (abilities.length) entry.abilities = abilities;
  }
  for (const change of built.speciesChanges || []) {
    const entry = idToNational.has(change.id) ? speciesByNational.get(idToNational.get(change.id)) : packById.get(change.id);
    if (!entry) continue;
    if (Array.isArray(change.stats) && change.stats.length === 6) entry.stats = [...change.stats];
    if (change.hidden) {
      const hidden = abilityDisplayName(tables, change.hidden);
      if (hidden) entry.hiddenAbility = hidden;
    }
  }
}

// A Pokémon's other models made from a 3DS ROM (scripts/3ds2pkx make_pack.py), in `folder`/forms/<name>/ and listed in
// forms/forms.json ([{ folder, name, form, female, kind, types, stats, abilities, height (m), weight (kg) }]): its female
// model, Megas, Primal Reversion, regional, battle and other forms. As Pokédex looks, each then its shiny one:
// [{ id: 'form:<name>' or 'form:<name>:shiny', label, title, note, info }], `title` and `note` saying what the form is in the game and
// `info` what it has of its own in the Pokédex's shape (types, stats, abilities, height and weight as the entries
// show them). One whose model isn't there is left out, and with `female` false its female model (a Pokémon to Arceus:
// its female one has Battle Revolution's, or looks like a male one).
// (a female one's look: the 3DS games' for a Pokémon of theirs, Battle Revolution's to Arceus: main.js's Pokédex)
const FEMALE_LOOK = { title: 'Female look', note: 'How a female one looks. The game shows a female one with this model.' };
const FORM_NOTES = {
  female: [FEMALE_LOOK.title, FEMALE_LOOK.note],
  battle: ['Battle form', 'It changes into this form in battle, with these types and stats. The game shows its usual model while it\'s in this form.'],
  mega: [null, null],
  form: ['Other form', 'The game has no way to have this form: its model from your 3DS ROM, to look at.']
};
function formNote(each) {
  // (an Alola form is a Pokémon of its own in the game: generation 6's file, src/generations.js)
  if (each.folder === 'alola-form') return ['Alola form', 'A Pokémon of its own in the game, with these types, stats and abilities, when Generation 5 and 6 Pokémon are on (Settings → Later generations). Change a saved Pokémon into it under Form when you edit it.'];
  if (each.kind === 'mega') {
    const what = String(each.name).startsWith('Primal') ? 'Primal Reversion' : 'Mega Evolution';
    return [what, `${what} isn't in the game, so no Pokémon becomes this: its model from your 3DS ROM, to look at.`];
  }
  return FORM_NOTES[each.kind] || FORM_NOTES.form;
}
function formInfo(each) {
  const info = {};
  if (Array.isArray(each.types) && each.types.length) info.types = each.types.map(String);
  if (Array.isArray(each.stats) && each.stats.length === 6) info.stats = each.stats.map(Number);
  if (Array.isArray(each.abilities) && each.abilities.length) info.abilities = each.abilities.map(String);
  if (Number(each.height) > 0) {
    const inches = Math.round(Number(each.height) * 39.3701);
    info.height = `${Math.floor(inches / 12)}'${String(inches % 12).padStart(2, '0')}"`;
  }
  if (Number(each.weight) > 0) info.weight = `${(Number(each.weight) * 2.20462).toFixed(1)} lbs`;
  return info;
}
const FORM_LOOK = 'form:';
const FORM_FOLDER = /^[a-z0-9][a-z0-9-]{0,47}$/;
function formLooks(folder, { female = true } = {}) {
  let listed;
  try { listed = JSON.parse(fs.readFileSync(path.join(folder, 'forms', 'forms.json'), 'utf8')); } catch (_) { return []; }
  if (!Array.isArray(listed)) return [];
  const looks = [];
  for (const each of listed) {
    if (!FORM_FOLDER.test(String(each?.folder)) || (each.female && !female)) continue;
    const dir = path.join(folder, 'forms', each.folder), label = String(each.name || each.folder);
    if (!fs.existsSync(path.join(dir, FILES.model))) continue;
    const [title, note] = formNote(each), info = formInfo(each);
    looks.push({ id: `${FORM_LOOK}${each.folder}`, label, title, note, info });
    if (fs.existsSync(path.join(dir, FILES.modelShiny))) looks.push({ id: `${FORM_LOOK}${each.folder}:shiny`, label: `Shiny ${label}`, title, note, info });
  }
  return looks;
}
// The model file of a look formLooks gave, under `folder`; an error for any other
function formModelFile(folder, look) {
  const [name, shiny, ...rest] = String(look).slice(FORM_LOOK.length).split(':');
  if (!String(look).startsWith(FORM_LOOK) || !FORM_FOLDER.test(name) || rest.length || (shiny !== undefined && shiny !== 'shiny'))
    throw new Error('That Pokémon has no such form.');
  return path.join(folder, 'forms', name, shiny ? FILES.modelShiny : FILES.model);
}

// Which of the 3DS games' forms a look formLooks gave is: { form, female }
function formNumber(folder, look) {
  const name = String(look).slice(FORM_LOOK.length).split(':')[0];
  let listed = [];
  try { listed = JSON.parse(fs.readFileSync(path.join(folder, 'forms', 'forms.json'), 'utf8')); } catch (_) { /* none made */ }
  const each = Array.isArray(listed) ? listed.find(item => item?.folder === name) : null;
  return { form: Number(each?.form) || 0, female: Boolean(each?.female) };
}

module.exports = { formNumber, DOLL_MODEL, DOLL_FLAG, dollLooks, FIRST_ID, LAST_ID, FIRST_PAST_GAP, REGISTRY_FILE, FILES, packsDirectory, readGameTables, readRegistry, writeRegistry, assignIds,
  decodePng, mirrored, threeDsFace, resize, encodeRgba8, spriteFile, hdSprites, hdSpriteInputs, renderSprites, battleRevolutionFace, boxIcon, buildRow, evolutionBytes, loadPacks, compile, compileWithin, generationPokemon, ownRows, ownModels, OWN_NATIONALS, pokedexEntries, applyBuiltToPokedex, laterAbility, abilityDisplayName, readCry,
  exportSpec, packTables, previewStamp, previewEvolutionRows, NotInGame, formatJson, ENTRY_FILE, PACK_FILE, FOLDER, FORM_LOOK, formLooks, formModelFile, formModels, formDisplayName, formRowDisplayName, FORM_FEMALE, FIRST_3DS, FEMALE_LOOK, femaleLooks,
  // A species the original game hasn't: a pack's, or a later generation's
  isPackSpecies: id => (id >= FIRST_ID && id <= LAST_ID) || id >= 413 };
