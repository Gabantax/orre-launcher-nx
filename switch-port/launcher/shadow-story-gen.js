// Makes src/host/shadowtrade_story.h from the launcher's src/generations/shadow-story.json (each game's story Shadow
// Pokémon: species, level, full heart gauge, XD's Hyper Mode column). gen.js runs it at each build; alone: node shadow-story-gen.js
// shadowtrade-convert-test.sh fails when the header is out of date.
'use strict';
const fs = require('node:fs');
const path = require('node:path');

function makeShadowStory() {
  const story = require('../../src/generations/shadow-story.json');
  const rows = game => Object.entries(story[game]).sort((a, b) => Number(a[0]) - Number(b[0]))
    .map(([id, e]) => `    { ${id}, ${e.species}, ${e.level}, ${e.gauge}, ${e.revers === undefined ? 0 : e.revers} },`).join('\n');
  const text = `/* Made by switch-port/launcher/shadow-story-gen.js from src/generations/shadow-story.json: do not edit. */
typedef struct { int id, species, level, gauge, revers; } ShStory;
static const ShStory SH_STORY_COLOSSEUM[] = {
${rows('colosseum')}
};
static const ShStory SH_STORY_XD[] = {
${rows('xd')}
};
`;
  // (written where the header sits now, in src/host or one of its folders; a new one goes to src/host/shadowtrade)
  const find = dir => fs.readdirSync(dir, { withFileTypes: true }).flatMap(e => e.isDirectory() ? find(path.join(dir, e.name)) : e.name === 'shadowtrade_story.h' ? [path.join(dir, e.name)] : []);
  const host = path.join(__dirname, 'src/host');
  const out = find(host)[0] || path.join(host, 'shadowtrade', 'shadowtrade_story.h');
  fs.mkdirSync(path.dirname(out), { recursive: true });
  fs.writeFileSync(out, text);
}
if (require.main === module) makeShadowStory();
module.exports = makeShadowStory;
