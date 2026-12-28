/* The Colosseum <-> XD number mapping of teambuild.c (trades, editing a Pokémon in a save): species, moves and items are numbered one way in Colosseum and another in
 * XD, and the later generations' packs sit after both. Everything here is the PC launcher's trade-convert.js / story-party.js
 * logic, checked against it by launcher/test. Header-only. */
#pragma once

#define COLO_BONSLY 464
#define COLO_MUNCHLAX 472
#define XD_BONSLY 413
#define XD_MUNCHLAX 414

static inline int in_range(int v, int lo, int hi) { return v >= lo && v <= hi; }

/* species: XD puts Bonsly and Munchlax early and shifts everything after them by 2. Its own row for Munchlax is empty: it is read
 * from there, and written to the fourth generation's (trade-convert.js) */
static inline int species_to_colosseum(int xd, int id)
{
    if (!xd) return id;
    if (id == XD_BONSLY) return COLO_BONSLY;
    if (id == XD_MUNCHLAX) return COLO_MUNCHLAX;
    return id >= 415 && id <= 887 + 2 ? id - 2 : id;
}
static inline int species_from_colosseum(int xd, int id)
{
    if (!xd) return id;
    if (id == COLO_BONSLY) return XD_BONSLY;
    return in_range(id, 413, 887) ? id + 2 : id;   /* (the three later-generation ranges 413-519, 520-791, 792-887, back to back) */
}

/* moves: a Shadow move has its own ids in each game and no Colosseum number; XD's later moves sit 17 higher */
static inline int shadow_move(int xd, int id) { return xd ? in_range(id, 355, 374) : in_range(id, 355, 357); }
static inline int move_to_colosseum(int xd, int id) { return xd && id >= 375 ? id - 17 : id; }
static inline int move_from_colosseum(int xd, int id) { return xd && id >= 358 ? id + 17 : id; }

/* items: key items (500 up) are kept as a negative number, which a Pokémon can't hold; XD's later items sit 0x2e higher */
static inline int is_key_item(int xd, int id) { return in_range(id, 0x1f4, xd ? 0x251 : 0x223); }
static inline int item_to_colosseum(int xd, int id)
{
    if (!id) return 0;
    if (is_key_item(xd, id)) return -id;
    return xd && id >= 0x252 ? id - 0x2e : id;
}
static inline int item_from_colosseum(int xd, int id) { return xd && id >= 0x224 ? id + 0x2e : id; }

/* A mint's nature (mint-nature.js; the game's host/mints.c): 'M' then the nature in the Pokémon's spare word ("amari"), which both
 * games read in place of its personality's. The personality stays, so its size, gender and shininess do too. */
static inline int mint_at(int xd) { return xd ? 0x0a : 0xd4; }
static inline int minted_nature(unsigned amari) { return (amari >> 8 & 0xff) == 'M' && (amari & 0xff) < 25 ? (int)(amari & 0xff) : -1; }
static inline int nature_of(unsigned rnd, unsigned amari) { const int m = minted_nature(amari); return m >= 0 ? m : (int)(rnd % 25); }
static inline unsigned mint_word(int nature) { return (unsigned)'M' << 8 | (unsigned)nature; }
