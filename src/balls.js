'use strict';

// A caught Pokémon's ball byte is independent of Bag item numbers.
const BALLS = [
  'Master', 'Ultra', 'Great', 'Poké', 'Safari', 'Net', 'Dive', 'Nest',
  'Repeat', 'Timer', 'Luxury', 'Premier', 'Dusk', 'Heal', 'Quick', 'Cherish'
].map((name, i) => ({ id: i + 1, name: name + ' Ball' }));

// XD also keeps a four-bit copy in the Shadow log. The Pokémon keeps
// its full byte, including Cherish (16), in either game.
function shadowBall(id) { return id === 16 ? 4 : id & 15; }

module.exports = { BALLS, shadowBall };
