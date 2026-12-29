'use strict';
// What a line the tools print means for the player: { step, key, vars, done, total, bytes } or null.
//   step   the step it belongs to (jobs.js plan: without its game), when the line says so
//   key    the text for it (texts.js), vars its values
//   done/total  how far that step is (bytes: they are bytes)
// The lines are scripts/install-textures.py's, tools/texpak's, scripts/3ds2pkx/make_models.py's and walks.py's, tools/pkxstrip's and
// sd-extras.js's own. A line not known here still goes into the log.

const RULES = [
  [/^Checking HD texture download$/, () => ({ step: 'download', key: 'connecting' })],
  [/^Texture download: (\d+)\/(\d+) bytes$/, m => ({ step: 'download', key: 'downloading', done: +m[1], total: +m[2], bytes: true })],
  [/^The HD texture download stopped \((.*)\)\. Trying again\.$/, m => ({ step: 'download', key: 'retrying', vars: { why: m[1] } })],
  [/^Checking the HD textures$/, () => ({ step: 'unpack', key: 'checksum' })],
  [/^Installing HD textures: (\d+)\/(\d+)$/, m => ({ step: 'unpack', key: 'unpacking', done: +m[1], total: +m[2] })],
  [/^Installed (\d+) (?:fixed )?textures$/, m => ({ step: 'unpack', key: 'unpacking', done: +m[1], total: +m[1] })],

  [/^texpak: (\d+) images, /, m => ({ step: 'pak', key: 'converting', done: 0, total: +m[1] })],
  [/^texpak: (\d+) done, (\d+) MB, (.+)$/, m => ({ step: 'pak', key: 'converting', done: +m[1], item: m[3], vars: { mb: +m[2] } })],
  [/^texpak: cannot read (.+)$/, m => ({ step: 'pak', problem: m[1] })],

  [/^Downloading the model tools/, () => ({ step: 'make', key: 'toolsDownload' })],
  [/^Preparing the model tools/, () => ({ step: 'make', key: 'toolsPrepare' })],
  [/^Reading your Battle Revolution disc$/, () => ({ step: 'make', key: 'readingWii' })],
  [/^Reading your 3DS Pokémon ROM$/, () => ({ step: 'make', key: 'readingRom' })],
  [/^Made the Mega Evolution effect$/, () => ({ step: 'make', key: 'readingRom' })],
  [/^Making models for (\d+) Pokémon$/, m => ({ step: 'make', key: 'makingFirst', done: 0, total: +m[1] })],
  [/^Made (\d+) of (\d+) Pokémon$/, m => ({ step: 'make', key: 'making', done: +m[1], total: +m[2] })],
  [/^(\d+) Pokémon weren't made with \d+ at once; making them again with (\d+)$/, m => ({ step: 'make', key: 'makingAgain', vars: { count: +m[1], jobs: +m[2] } })],
  [/^#(\d+) (.+): (?:base \S+|its forms)$/, m => ({ step: 'make', item: `#${m[1]} ${m[2]}` })],

  [/^== the 3DS models as longer triangle strips/, () => ({ step: 'strip', key: 'stripping' })],
  [/^pkxstrip: (\d+)\/(\d+)$/, m => ({ step: 'strip', key: 'stripping', done: +m[1], total: +m[2] })],
  [/^\s*making (\S+) \((\d+) of (\d+)\)$/, m => ({ step: 'file', key: 'filing', item: m[1], done: +m[2] - 1, total: +m[3] })],
  [/^\s*((?:own-3ds|own-pbr|gen4-pbr)\.bin) \(/, m => ({ step: 'file', key: 'filing', item: m[1] })],
  [/^== the item pictures from /, () => ({ step: 'file', key: 'itemPictures', item: '' })],
  [/^== the 3DS games' walks from /, () => ({ step: 'file', key: 'readingWalks', item: '' })],
  [/^Read (\d+) of (\d+) walks$/, m => ({ step: 'file', key: 'readingWalks', done: +m[1], total: +m[2] })],
  [/^\s*made (\d+) of (\d+) walks$/, m => ({ step: 'file', key: 'makingWalks', done: +m[1], total: +m[2] })],
  [/^== the indexes of the files with models$/, () => ({ step: 'file', key: 'makingIndexes', item: '' })],
  [/^== names in the menu languages/, () => ({ step: 'file', key: 'makingNames', item: '' })],

  [/^Extra (\d+) of (\d+): (.+)$/, m => ({ step: 'discs', key: 'makingExtras', item: m[3], done: +m[1] - 1, total: +m[2] })]
];

function read(line) {
  for (const [pattern, make] of RULES) { const m = pattern.exec(line); if (m) return make(m); }
  return null;
}

// How fast and how long yet, from what was done when. Bytes go by the last half minute (a connection's speed changes);
// things made go by the whole step so far. Nothing is said before there is enough to go by.
class Pace {
  constructor() { this.seen = []; }
  add(done, now, bytes) {
    if (this.seen.length && done < this.seen[0].done) this.seen = [];
    this.seen.push({ done, now });
    if (bytes) while (this.seen.length > 2 && now - this.seen[0].now > 30000) this.seen.shift();
    else if (this.seen.length > 2) this.seen.splice(1, this.seen.length - 2);
  }
  rate() {   // a second
    if (this.seen.length < 2) return 0;
    const first = this.seen[0], last = this.seen[this.seen.length - 1], ms = last.now - first.now;
    return ms >= 3000 ? (last.done - first.done) * 1000 / ms : 0;
  }
  left(total) {   // seconds, or null
    const rate = this.rate();
    return rate > 0 ? Math.max(0, total - this.seen[this.seen.length - 1].done) / rate : null;
  }
}

module.exports = { read, Pace };
