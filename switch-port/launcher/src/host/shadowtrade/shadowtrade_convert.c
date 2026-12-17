/* Shadowtrade, part 2a (shadowtrade_convert.h): trade-convert.js and shadow-convert.js in C. */
#include "shadowtrade_convert.h"
#include "bytes.h"
#include "gamenums.h"
#include "shadowtrade_pool.h"
#include "shadowtrade_story.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define EGG 412

int sh_species_to_colosseum(int xd, int id) { return species_to_colosseum(xd, id); }
int sh_species_from_colosseum(int xd, int id) { return species_from_colosseum(xd, id); }
static const int HOLDABLE[][2] = { { 1, 51 }, { 63, 71 }, { 73, 81 }, { 83, 86 }, { 93, 98 }, { 103, 104 }, { 106, 111 }, { 133, 174 }, { 179, 225 }, { 254, 258 } };
static int holdable(int item) { for (size_t i = 0; i < sizeof HOLDABLE / sizeof *HOLDABLE; i++) if (in_range(item, HOLDABLE[i][0], HOLDABLE[i][1])) return 1; return 0; }

int sh_read(int xd, const uint8_t* b, size_t n, ShMon* p)
{
    if (n != (xd ? SH_XD_SIZE : SH_COLO_SIZE)) return 0;
    memset(p, 0, sizeof *p);
    const int x = xd, move_at = x ? 0x80 : 0x78;
    p->xd = xd;
    for (int i = 0; i < 4; i++) {
        const int id = be16(b + move_at + 4 * i);
        if (!id) continue;
        ShMove* m = &p->moves[p->nmoves++];
        m->shadow = shadow_move(xd, id);
        m->id = m->shadow ? 0 : move_to_colosseum(xd, id);
        m->pp = b[move_at + 4 * i + 2]; m->pp_ups = b[move_at + 4 * i + 3];
    }
    const uint32_t ribbons_word = x ? be32(b + 0x7c) : 0;
    p->species = sh_species_to_colosseum(xd, be16(b));
    p->rnd = be32(b + (x ? 0x28 : 0x04));
    memcpy(p->attest, b + (x ? 0x34 : 0x08), 4);
    p->met_location = be16(b + (x ? 0x08 : 0x0c));
    p->met_level = b[0x0e]; p->ball = b[0x0f]; p->ot_gender = b[0x10];
    p->ot_id = be32(b + (x ? 0x24 : 0x14));
    for (int i = 0; i < 11; i++) {
        p->ot_name[i] = be16(b + (x ? 0x38 : 0x18) + 2 * i);
        p->nickname[i] = be16(b + (x ? 0x4e : 0x2e) + 2 * i);
        p->nickname_org[i] = be16(b + (x ? 0x64 : 0x44) + 2 * i);
    }
    p->exp = be32(b + (x ? 0x20 : 0x5c));
    p->level = b[x ? 0x11 : 0x60];
    p->condition_amari = be32(b + (x ? 0x2c : 0x74));
    p->item = item_to_colosseum(xd, be16(b + (x ? 0x02 : 0x88)));
    p->hp = be16(b + (x ? 0x04 : 0x8a));
    for (int i = 0; i < 6; i++) {
        p->stats[i] = be16(b + (x ? 0x90 : 0x8c) + 2 * i);
        p->evs[i] = be16(b + (x ? 0x9c : 0x98) + 2 * i);
        p->ivs[i] = x ? b[0xa8 + i] : be16(b + 0xa4 + 2 * i);
    }
    p->friendship = be16(b + (x ? 0x06 : 0xb0));
    memcpy(p->contest, b + (x ? 0xae : 0xb2), 5);
    memcpy(p->ranks, b + (x ? 0xb3 : 0xb7), 5);
    p->sheen = b[x ? 0x12 : 0xbc];
    for (int i = 0; i < 12; i++) p->ribbons[i] = x ? (ribbons_word & (1u << (31 - i))) != 0 : b[0xbd + i] != 0;
    p->ribbon_spare = x ? (int)((ribbons_word >> 12) & 0xff) : b[0xc9];
    p->pokerus = b[x ? 0x13 : 0xca];
    p->egg = x ? (b[0x1d] & 0x80) != 0 : b[0xcb] != 0;
    p->ability_slot = x ? (b[0x1d] >> 6) & 1 : b[0xcc] & 1;
    p->invalid = x ? (b[0x1d] & 0x20) != 0 : b[0xcd] == 1;
    p->flag_amari = b[x ? 0x1a : 0xce]; p->markings = b[x ? 0x14 : 0xcf];
    p->para1_amari = be16(b + (x ? 0x0c : 0xd2)); p->amari = be16(b + (x ? 0x0a : 0xd4));
    p->event = x ? be32(b + 0x30) != 0 : b[0xfb] != 0;
    p->shadow_id = be16(b + (x ? 0xba : 0xd8));
    p->shadow_now = !x && be16(b + 0xd8) != 0 && (int32_t)be32(b + 0xdc) >= 0;
    return 1;
}

int sh_problems(const ShMon* p, const ShReceiver* r, ShProblem* out, int max)
{
    int n = 0;
#define SAY(c, t) do { int dup_ = 0; for (int k_ = 0; k_ < n; k_++) if (!strcmp(out[k_].code, c)) dup_ = 1; if (!dup_ && n < max) out[n++] = (ShProblem){ c, t }; } while (0)
    if (p->egg) SAY("egg", "An egg can't be traded.");
    int zero = 0;
    for (int i = 0; i < 4; i++) if (!p->attest[i]) zero = 1;
    if (p->invalid || zero) SAY("invalid", "This Pokémon's data is damaged.");
    if (p->shadow_now) SAY("shadow", "A Shadow Pokémon can't be traded until it's purified.");
    const int s = p->species;
    if (!s || s == EGG) SAY("invalid", "This Pokémon's data is damaged.");
    else if ((s >= 252 && s <= 276) || s > 887) SAY("pack", "Pokémon from a Pokémon pack can't be traded: each launcher numbers them its own way.");
    else if (in_range(s, 792, 887) && !r->gen7_pokemon) SAY("later-species", "The other player's game doesn't have Generation 7 Pokémon turned on.");
    else if (in_range(s, 520, 791) && !r->gen6_pokemon) SAY("later-species", "The other player's game doesn't have Generation 5 and 6 Pokémon turned on.");
    else if (in_range(s, 413, 519) && !(r->xd && (s == COLO_BONSLY || s == COLO_MUNCHLAX)) && !r->later_pokemon)
        SAY("later-species", "The other player's game doesn't have Generation 4 Pokémon turned on.");
    int kept = 0, later = 0, fairy = 0, gen6 = 0, gen7 = 0, bad = 0;
    for (int i = 0; i < p->nmoves; i++) {
        const int id = p->moves[i].id;
        if (p->moves[i].shadow) continue;
        kept++;
        later |= in_range(id, 358, 470);
        fairy |= id == 577 || id == 580 || id == 586 || id == 587 || id == 588 || id == 608 || id == 611;
        gen6 |= in_range(id, 471, 624);
        gen7 |= in_range(id, 625, 745);
        bad |= id > 745 || id < 1;
    }
    if (later && !r->later_moves) SAY("later-move", "It knows a Generation 4 move the other player's game doesn't have turned on.");
    if (fairy && !r->gen6_moves) SAY("move", "It knows a Fairy-type move, which trades don't carry: make it forget the move first.");
    else if (gen6 && !r->gen6_moves) SAY("later-move", "It knows a Generation 5 or 6 move the other player's game doesn't have turned on.");
    else if (gen7 && !r->gen7_moves) SAY("later-move", "It knows a Generation 7 move the other player's game doesn't have turned on.");
    else if (bad) SAY("move", "It knows a move the other game doesn't have.");
    if (!kept) SAY("no-moves", "It knows only Shadow moves: teach it another move first.");
    if (p->item < 0) SAY("key-item", "It holds an item that can't be traded: take it off first.");
    else if (p->item && in_range(p->item, 0x224, 0x289)) { if (!r->later_items) SAY("later-item", "It holds a Generation 4 item the other player's game can't have: take it off first."); }
    else if (p->item && in_range(p->item, 0x2ec, 0x30f)) { if (!r->gen7_items) SAY("later-item", "It holds a Generation 7 item the other player's game can't have: take it off first."); }
    else if (p->item && in_range(p->item, 0x28a, 0x2eb)) { if (!r->gen6_items) SAY("later-item", "It holds a Generation 5 or 6 item the other player's game can't have: take it off first."); }
    else if (p->item && !holdable(p->item)) SAY("item", "It holds an item the other game doesn't have: take it off first.");
    int ev_sum = 0, damaged = 0;
    for (int i = 0; i < 6; i++) { if (p->ivs[i] > 31 || p->evs[i] > 255) damaged = 1; ev_sum += p->evs[i]; }
    if (damaged || ev_sum > 510) SAY("invalid", "This Pokémon's data is damaged.");
#undef SAY
    return n;
}

static void put_units(uint8_t* b, size_t at, const uint16_t* codes, int count)
{
    int end = 0;
    while (end < 11 && codes[end]) end++;
    if (end > count - 1) end = count - 1;
    for (int i = 0; i < end; i++) put16(b + at + 2 * i, codes[i]);
}

void sh_write(int xd, const ShMon* p, uint8_t* b)
{
    const int x = xd;
    memset(b, 0, x ? SH_XD_SIZE : SH_COLO_SIZE);
    ShMove moves[4];
    int nm = 0;
    for (int i = 0; i < p->nmoves && nm < 4; i++) if (!p->moves[i].shadow) moves[nm++] = p->moves[i];
    put16(b, (uint32_t)sh_species_from_colosseum(xd, p->species));
    put32(b + (x ? 0x28 : 0x04), p->rnd);
    memcpy(b + (x ? 0x34 : 0x08), p->attest, 4);
    put16(b + (x ? 0x08 : 0x0c), (uint32_t)p->met_location);
    b[0x0e] = (uint8_t)p->met_level; b[0x0f] = (uint8_t)(p->ball >= 1 && p->ball <= 16 ? p->ball : 4);
    b[0x10] = (uint8_t)p->ot_gender;
    put32(b + (x ? 0x24 : 0x14), p->ot_id);
    put_units(b, x ? 0x38 : 0x18, p->ot_name, 11);
    put_units(b, x ? 0x4e : 0x2e, p->nickname, 11);
    put_units(b, x ? 0x64 : 0x44, p->nickname_org, 11);
    put32(b + (x ? 0x20 : 0x5c), p->exp);
    b[x ? 0x11 : 0x60] = (uint8_t)(p->level < 100 ? p->level : 100);
    put32(b + (x ? 0x2c : 0x74), p->condition_amari);
    for (int i = 0; i < nm; i++) {
        const size_t at = (x ? 0x80 : 0x78) + 4 * (size_t)i;
        put16(b + at, (uint32_t)move_from_colosseum(xd, moves[i].id)); b[at + 2] = (uint8_t)moves[i].pp; b[at + 3] = (uint8_t)(moves[i].pp_ups < 3 ? moves[i].pp_ups : 3);
    }
    put16(b + (x ? 0x02 : 0x88), (uint32_t)item_from_colosseum(xd, p->item > 0 ? p->item : 0));
    put16(b + (x ? 0x04 : 0x8a), (uint32_t)(p->hp < p->stats[0] ? p->hp : p->stats[0]));
    for (int i = 0; i < 6; i++) {
        put16(b + (x ? 0x90 : 0x8c) + 2 * i, (uint32_t)p->stats[i]);
        put16(b + (x ? 0x9c : 0x98) + 2 * i, (uint32_t)p->evs[i]);
        if (x) b[0xa8 + i] = (uint8_t)(p->ivs[i] & 0x1f); else put16(b + 0xa4 + 2 * i, (uint32_t)(p->ivs[i] & 0x1f));
    }
    put16(b + (x ? 0x06 : 0xb0), (uint32_t)(p->friendship < 255 ? p->friendship : 255));
    memcpy(b + (x ? 0xae : 0xb2), p->contest, 5);
    memcpy(b + (x ? 0xb3 : 0xb7), p->ranks, 5);
    b[x ? 0x12 : 0xbc] = (uint8_t)p->sheen;
    if (x) {
        uint32_t word = (uint32_t)(p->ribbon_spare & 0xff) << 12;
        for (int i = 0; i < 12; i++) if (p->ribbons[i]) word |= 1u << (31 - i);
        put32(b + 0x7c, word);
    } else {
        for (int i = 0; i < 12; i++) b[0xbd + i] = p->ribbons[i] ? 1 : 0;
        b[0xc9] = (uint8_t)p->ribbon_spare;
    }
    b[x ? 0x13 : 0xca] = (uint8_t)p->pokerus;
    if (x) b[0x1d] = p->ability_slot ? 0x40 : 0; else b[0xcc] = p->ability_slot ? 1 : 0;
    b[x ? 0x1a : 0xce] = (uint8_t)p->flag_amari;
    b[x ? 0x14 : 0xcf] = (uint8_t)p->markings;
    b[x ? 0x15 : 0xd0] = 0xff;
    put16(b + (x ? 0x0c : 0xd2), (uint32_t)p->para1_amari);
    put16(b + (x ? 0x0a : 0xd4), (uint32_t)p->amari);
    if (!x) put32(b + 0xdc, (uint32_t)-100);
    put32(b + (x ? 0x30 : 0xf8), p->event ? 1 : 0);
}

/* ---- shadow-convert.js */
static const ShStory* story_of(int xd, int id)
{
    const ShStory* t = xd ? SH_STORY_XD : SH_STORY_COLOSSEUM;
    const size_t n = xd ? sizeof SH_STORY_XD / sizeof *SH_STORY_XD : sizeof SH_STORY_COLOSSEUM / sizeof *SH_STORY_COLOSSEUM;
    for (size_t i = 0; i < n; i++) if (t[i].id == id) return &t[i];
    return NULL;
}

int sh_story_id_for(int to_xd, int species, int level)
{
    const ShStory* t = to_xd ? SH_STORY_XD : SH_STORY_COLOSSEUM;
    const size_t n = to_xd ? sizeof SH_STORY_XD / sizeof *SH_STORY_XD : sizeof SH_STORY_COLOSSEUM / sizeof *SH_STORY_COLOSSEUM;
    int best = -1, br[3] = { 0, 0, 0 };
    for (size_t i = 0; i < n; i++) {
        const int d = t[i].level > level ? t[i].level - level : level - t[i].level;
        const int rank[3] = { sh_species_to_colosseum(to_xd, t[i].species) == species ? 0 : 1, d, t[i].id };
        int less = 0;
        for (int k = 0; k < 3; k++) if (rank[k] != br[k]) { less = rank[k] < br[k]; break; }
        if (best < 0 || less) { best = (int)i; memcpy(br, rank, sizeof br); }
    }
    return br[2];
}

typedef struct { double full; uint32_t pool_exp; int pool_friend; } State;

static int shadow_state(int xd, const uint8_t* data, const uint8_t* record, size_t record_n, State* s, char* err, size_t en)
{
    const int id = be16(data + (xd ? 0xba : 0xd8));
    const ShStory* st = story_of(xd, id);
    if (!st || !st->gauge) { snprintf(err, en, "The Pokémon received isn't a Shadow Pokémon of the other game's story."); return 0; }
    double v;
    if (!xd) {
        v = (int32_t)be32(data + 0xdc) / (double)st->gauge;
        s->pool_exp = be32(data + 0xe0); s->pool_friend = be16(data + 0xe4);
    } else {
        if (!record || record_n != SH_XD_RECORD || (record[0] >> 5) != 3) { snprintf(err, en, "The Pokémon received is damaged."); return 0; }
        v = (int32_t)be32(record + 0x24) / (double)st->gauge;
        s->pool_exp = be32(record + 0x04) >> 12; s->pool_friend = be16(record + 0x18);
    }
    s->full = v < 0 ? 0 : v > 1 ? 1 : v;
    return 1;
}

static int shadow_ball(int id) { return id == 16 ? 4 : id & 15; }
static int round_js(double v) { return (int)floor(v + 0.5); }   /* Math.round: halves go up */

static void xd_record(const ShMon* p, int id, const State* st, uint8_t* r)
{
    const ShStory* entry = story_of(1, id);
    memset(r, 0, SH_XD_RECORD);
    put32(r, 3u << 29);
    put32(r + 0x04, ((st->pool_exp < 0xfffff ? st->pool_exp : 0xfffff) << 12) | (uint32_t)(shadow_ball(p->ball) << 8));
    for (int i = 0; i < 6; i++) r[0x0b + i] = (uint8_t)(p->ivs[i] & 0x1f);
    put16(r + 0x18, (uint32_t)(st->pool_friend < 0xff ? st->pool_friend : 0xff));
    put16(r + 0x1a, (uint32_t)sh_species_from_colosseum(1, p->species));
    put32(r + 0x1c, p->rnd);
    put32(r + 0x24, (uint32_t)round_js(st->full * entry->gauge));
    int end = 0;
    while (end < 11 && p->ot_name[end]) end++;
    if (end > 10) end = 10;
    for (int i = 0; i < end; i++) put16(r + 0x28 + 2 * i, p->ot_name[i]);
    put16(r + 0x3e, (uint32_t)id);
    r[0x40] = (uint8_t)entry->revers;
}

int sh_shadow_for(int from_xd, const uint8_t* data, size_t n, const uint8_t* record, size_t record_n, int to_xd, const ShReceiver* rc,
    ShMade* out, char* err, size_t en)
{
    if (n != (from_xd ? SH_XD_SIZE : SH_COLO_SIZE)) { snprintf(err, en, "The Pokémon received is damaged."); return 0; }
    State st;
    if (!shadow_state(from_xd, data, record, record_n, &st, err, en)) return 0;
    ShMon p;
    sh_read(from_xd, data, n, &p);
    ShReceiver r = *rc;
    r.xd = to_xd;
    r.later_moves = rc->later_moves || rc->later_pokemon;
    r.gen6_moves = rc->gen6_moves || rc->gen6_pokemon;
    r.gen7_moves = rc->gen7_moves || rc->gen7_pokemon;
    r.later_items = 0;   /* (the PC doesn't pass it on: a Generation 4 item is left behind) */
    ShProblem found[16];
    const int nf = sh_problems(&p, &r, found, 16);
    static const char* const stop[] = { "egg", "invalid", "pack", "later-species", "gen6-species" };
    for (size_t k = 0; k < sizeof stop / sizeof *stop; k++)
        for (int i = 0; i < nf; i++)
            if (!strcmp(found[i].code, stop[k])) {
                const char* t = found[i].text;
                const char* hit = strstr(t, "This Pokémon");
                if (hit) snprintf(err, en, "%.*sThe Pokémon received%s", (int)(hit - t), t, hit + strlen("This Pokémon"));
                else snprintf(err, en, "%s", t);
                return 0;
            }
    int has_move = 0, has_item = 0;
    for (int i = 0; i < nf; i++) {
        const char* c = found[i].code;
        if (!strcmp(c, "later-move") || !strcmp(c, "gen6-move") || !strcmp(c, "move")) has_move = 1;
        if (!strcmp(c, "key-item") || !strcmp(c, "item") || !strcmp(c, "later-item") || !strcmp(c, "gen6-item")) has_item = 1;
    }
    if (has_move) {
        const int max = r.gen7_moves ? 745 : r.gen6_moves ? 624 : r.later_moves ? 470 : 354;
        ShMove kept[4];
        int nk = 0;
        for (int i = 0; i < p.nmoves; i++) {
            const ShMove* m = &p.moves[i];
            const int takes = m->id < 358 || (m->id <= 470 ? r.later_moves : m->id <= 624 ? r.gen6_moves : r.gen7_moves);
            if (!m->shadow && m->id >= 1 && m->id <= max && takes) kept[nk++] = *m;
        }
        if (nk) { memcpy(p.moves, kept, sizeof kept[0] * (size_t)nk); p.nmoves = nk; }
        else if (p.nmoves > 1) p.nmoves = 1;
    }
    if (has_item) p.item = 0;
    const int id = sh_story_id_for(to_xd, p.species, p.level);
    memset(out, 0, sizeof *out);
    sh_write(to_xd, &p, out->data);
    put16(out->data + (to_xd ? 0xba : 0xd8), (uint32_t)id);
    out->story_id = id;
    if (!to_xd) {
        put32(out->data + 0xdc, (uint32_t)round_js(st.full * story_of(0, id)->gauge));
        put32(out->data + 0xe0, st.pool_exp);
        put16(out->data + 0xe4, (uint32_t)(st.pool_friend < 0xff ? st.pool_friend : 0xff));
        return 1;
    }
    xd_record(&p, id, &st, out->record);
    out->has_record = 1;
    return 1;
}
