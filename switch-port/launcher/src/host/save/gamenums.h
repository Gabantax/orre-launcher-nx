/* The Colosseum <-> XD number mapping shared by the team builder (teambuild.c: Story party, trades, editing a Pokémon in a
 * save) and Shadowtrade (shadowtrade_convert.c): species, moves and items are numbered one way in Colosseum and another in
 * XD, and the later generations' packs sit after both. Everything here is the PC launcher's trade-convert.js / story-party.js
 * logic; both users are checked against it by launcher/test, so a change here must keep those tests alike. Header-only. */
#pragma once

#define COLO_BONSLY 464
#define COLO_MUNCHLAX 472
#define XD_BONSLY 413
#define XD_MUNCHLAX 414

static inline int in_range(int v, int lo, int hi) { return v >= lo && v <= hi; }

/* species: XD puts Bonsly and Munchlax early and shifts everything after them by 2 */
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
    if (id == COLO_MUNCHLAX) return XD_MUNCHLAX;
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
