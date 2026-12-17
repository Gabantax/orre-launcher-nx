// storyparty-test.sh's launcher side: node storyparty-test.js <save dir> <colosseum|xd>
'use strict';
// (no arguments: a plain `node --test`, which picks this file up, skips it)
if (process.argv.length < 4) { console.log('skipped: needs <save folder> <colosseum|xd> (storyparty-test.sh)'); process.exit(0); }
const storyParty = require('../../../src/story-party');
const crossplay = require('../../../src/crossplay');
const party = storyParty.readStoryParty(process.argv[2], process.argv[3]);
const members = party ? party.members : [];
console.log(`R ${party ? 1 : 0} ${members.length} ${party ? party.leftOut : 0} ${party ? party.packsLeftOut : 0}`);
members.forEach((m, i) => console.log(`W ${i} ${m.level} ${Number.isInteger(m.variant) ? m.variant : -1} ${JSON.stringify(storyParty.wireMember(m))}`));
// a room for both games under Colosseum's rules (main.js battleParty: no options)
const { kept } = crossplay.storyMembers(members, storyParty.wireMember, {}, {});
members.forEach((m, i) => console.log(`K ${i} ${kept.includes(m) ? 1 : 0}`));
