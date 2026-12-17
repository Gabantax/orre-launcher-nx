/* Shadowtrade, part 1 (shadowtrade_pool.h): the PC launcher's shadow-entries.js and save-pokemon.js Shadowtrade rules in C. */
#include "shadowtrade_pool.h"
#include "bytes.h"
#include "fsutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void sh_ctx_free(ShCtx* c) { free(c->side); c->side = NULL; c->side_n = 0; }

/* ---- the layout of both games' Pokémon (save-pokemon.js COLOSSEUM, XD) */
#define C_AT_SPECIES 0x00
#define C_AT_RND 0x04
#define C_AT_TRAINER 0x14
#define C_AT_HP 0x8a
#define C_AT_EGG 0xcb
#define C_AT_EDITED 0xce
#define C_AT_SHADOW 0xd8
#define C_AT_HEART 0xdc
#define X_AT_HP 0x04
#define X_AT_EDITED 0x1a
#define X_AT_FLAGS 0x1d
#define X_AT_TRAINER 0x24
#define X_AT_RND 0x28
#define X_AT_SHADOW 0xba
#define C_PARTY 0xa8
#define C_BOXES 0xb90
#define C_BOX_SIZE 0x24a4
#define C_RETAIL_BOXES 3
#define C_DAYCARE 0x8178
#define X_PARTY_AT 0x30
#define X_BOX_SIZE 0x170c
#define X_BOXES 8
#define BOX_NAME 0x14
#define PER_BOX 30
#define X_DAYCARE_POKEMON 0x08
#define X_CHAMBER_COUNT 9
#define X_CHAMBER_SIZE 0x3d8
#define X_CHAMBER_POKEMON 5
#define X_MEET_COUNT 0x938
#define X_LAST_ID 0x53
#define X_LUGIA 73

static size_t psize(const ShCtx* c) { return c->xd ? SH_XD_SIZE : SH_COLO_SIZE; }
static size_t f_shadow(const ShCtx* c) { return c->xd ? X_AT_SHADOW : C_AT_SHADOW; }
static size_t f_rnd(const ShCtx* c) { return c->xd ? X_AT_RND : C_AT_RND; }
static size_t f_trainer(const ShCtx* c) { return c->xd ? X_AT_TRAINER : C_AT_TRAINER; }

/* ---- places (save-pokemon.js colosseumSlots/xdSlots/colosseumAll/xdAll) */
typedef struct { int area, box, slot; uint8_t* buf; size_t buf_n, at; } Pl;
typedef struct { Pl* v; int n; } Pls;
enum { AREA_ELSE = 2 };   /* the day care, the Purify Chamber: where a Shadow id can be held, never a slot to pick */

static void pls_add(Pls* p, int area, int box, int slot, uint8_t* buf, size_t buf_n, size_t at, size_t size)
{
    if (!buf || at + size > buf_n) return;   /* the PC would throw on it: not a place */
    p->v[p->n++] = (Pl){ area, box, slot, buf, buf_n, at };
}

static int nboxes(const ShCtx* c)
{
    return c->xd ? X_BOXES + (int)(c->extra ? c->extra_n / X_BOX_SIZE : 0) : C_RETAIL_BOXES + (int)(c->extra ? c->extra_n / C_BOX_SIZE : 0);
}

/* the slots (party, then boxes), and with all the places a Shadow id can be held; free .v */
static Pls places(const ShCtx* c, int all)
{
    Pls p = { malloc(sizeof(Pl) * (SH_PARTY + (size_t)nboxes(c) * PER_BOX + 1 + 64)), 0 };
    const size_t size = psize(c);
    if (!p.v) return p;
    for (int slot = 0; slot < SH_PARTY; slot++)
        pls_add(&p, SH_AREA_PARTY, 0, slot, c->plain, c->plain_n, (c->xd ? c->hero + X_PARTY_AT : C_PARTY) + slot * size, size);
    for (int box = 0; box < nboxes(c); box++) {
        uint8_t* buf; size_t n, start;
        if (c->xd) { if (box < X_BOXES) { buf = c->plain; n = c->plain_n; start = c->pc_box + (size_t)box * X_BOX_SIZE; } else { buf = c->extra; n = c->extra_n; start = (size_t)(box - X_BOXES) * X_BOX_SIZE; } }
        else { if (box < C_RETAIL_BOXES) { buf = c->plain; n = c->plain_n; start = C_BOXES + (size_t)box * C_BOX_SIZE; } else { buf = c->extra; n = c->extra_n; start = (size_t)(box - C_RETAIL_BOXES) * C_BOX_SIZE; } }
        for (int slot = 0; slot < PER_BOX; slot++) pls_add(&p, SH_AREA_BOX, box, slot, buf, n, start + BOX_NAME + slot * size, size);
    }
    if (!all) return p;
    if (!c->xd) pls_add(&p, AREA_ELSE, 0, 0, c->plain, c->plain_n, C_DAYCARE, size);
    else {
        if (c->day_care != SH_NONE) pls_add(&p, AREA_ELSE, 0, 0, c->plain, c->plain_n, c->day_care + X_DAYCARE_POKEMON, size);
        if (c->chamber != SH_NONE)
            for (int ch = 0; ch < X_CHAMBER_COUNT; ch++)
                for (int i = 0; i < X_CHAMBER_POKEMON; i++) pls_add(&p, AREA_ELSE, 0, 0, c->plain, c->plain_n, c->chamber + (size_t)ch * X_CHAMBER_SIZE + i * size, size);
    }
    return p;
}

/* ---- the file beside the save (shadow-entries.js) */
#define SIDE_MAGIC 0x43535345u   /* CSSE */
#define SIDE_HEAD 0x20
#define SIDE_SLOTS 6
#define C_SIDE_ENTRY 0x10
#define X_SIDE_ENTRY SH_XD_RECORD
static size_t entry_size(int xd) { return xd ? X_SIDE_ENTRY : C_SIDE_ENTRY; }

uint64_t sh_side_hash(const uint8_t* b, size_t n)
{
    const uint64_t P = 0x100000001b3ull;
    uint64_t h = 0x9e3779b97f4a7c15ull;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t w = 0;
        for (int k = 7; k >= 0; k--) w = w << 8 | b[i + k];   /* little endian */
        h = (h ^ w) * P;
        h ^= h >> 29;
    }
    for (; i < n; i++) h = (h ^ b[i]) * P;
    return h | 1;
}

static uint32_t check32(const uint8_t* head)
{
    uint32_t c = 0x811c9dc5u;
    for (int i = 0; i < 28; i++) c = (c ^ head[i]) * 0x01000193u;
    return c;
}

static void side_file(char* out, size_t n, const char* dir, int xd) { snprintf(out, n, "%s/%s", dir, xd ? "PokemonXD.shadows" : "pokemon_colosseum.shadows"); }

typedef struct { uint32_t generation, size, count; uint64_t hash; const uint8_t* data; size_t data_n; } Slot;

/* slots(): the entries the file holds (up to 6, in order), pointing into `bytes` */
static int slots(const uint8_t* bytes, size_t n, Slot out[SIDE_SLOTS])
{
    int k = 0;
    size_t at = 0;
    for (int i = 0; i < SIDE_SLOTS && at + SIDE_HEAD <= n; i++) {
        const uint8_t* head = bytes + at;
        if (be32(head) != SIDE_MAGIC || be32(head + 28) != check32(head)) break;
        Slot s = { be32(head + 8), be32(head + 12), be32(head + 16), be64(head + 20), head + SIDE_HEAD, 0 };
        const size_t want = (size_t)s.size * s.count, have = n - (at + SIDE_HEAD);
        s.data_n = want < have ? want : have;   /* a cut file: what is there (its hash then fails) */
        out[k++] = s;
        at += SIDE_HEAD + want;
    }
    return k;
}

int sh_side_load(ShCtx* c, const char* dir)
{
    free(c->side); c->side = NULL; c->side_n = 0;
    const uint64_t hash = sh_stamp_read(c);
    if (!hash) return 1;
    char file[1100];
    side_file(file, sizeof file, dir, c->xd);
    fs_recover(file);
    size_t n = 0;
    uint8_t* bytes = (uint8_t*)fs_read_all(file, &n);
    if (!bytes) return 0;
    Slot s[SIDE_SLOTS];
    const int k = slots(bytes, n, s);
    int ok = 0, i = 0;
    while (i < k && (s[i].hash != hash || s[i].size != entry_size(c->xd))) i++;   /* the first that names it, as the PC's find() */
    if (i < k && sh_side_hash(s[i].data, s[i].data_n) == hash && (c->side = malloc(s[i].data_n + 1)) != NULL) {
        memcpy(c->side, s[i].data, s[i].data_n);
        c->side_n = s[i].data_n;
        ok = 1;
    }
    free(bytes);
    return ok;
}

int sh_side_write(const char* dir, int xd, const ShSideAdd* added, int nadded, const uint64_t* keep, int nkeep)
{
    char file[1100], tmp[1200];
    side_file(file, sizeof file, dir, xd);
    fs_recover(file);
    size_t old_n = 0;
    uint8_t* old_bytes = (uint8_t*)fs_read_all(file, &old_n);
    Slot old[SIDE_SLOTS];
    const int nold = old_bytes ? slots(old_bytes, old_n, old) : 0;
    uint32_t generation = 0;
    for (int i = 0; i < nold; i++) if (old[i].generation > generation) generation = old[i].generation;
    typedef struct { uint64_t hash; const uint8_t* data; size_t n; uint32_t generation; } One;
    One all[SIDE_SLOTS * 2 + 64];
    int na = 0;
    for (int i = 0; i < nold; i++) {
        int kept = 0, replaced = 0;
        for (int k = 0; k < nkeep; k++) if (keep[k] == old[i].hash) kept = 1;
        for (int k = 0; k < nadded; k++) if (added[k].hash == old[i].hash) replaced = 1;
        if (kept && !replaced && na < (int)(sizeof all / sizeof *all)) all[na++] = (One){ old[i].hash, old[i].data, old[i].data_n, old[i].generation };
    }
    One fresh[64];
    int nf = 0;
    for (int i = 0; i < nadded && nf < 64; i++) {
        int dup = 0;
        for (int k = 0; k < nf; k++) if (fresh[k].hash == added[i].hash) dup = 1;
        if (added[i].n && !dup) fresh[nf++] = (One){ added[i].hash, added[i].data, added[i].n, 0 };
    }
    for (int i = 0; i < nf && na < (int)(sizeof all / sizeof *all); i++) { fresh[i].generation = ++generation; all[na++] = fresh[i]; }
    const int first = na > SIDE_SLOTS ? na - SIDE_SLOTS : 0;
    size_t total = 0;
    for (int i = first; i < na; i++) total += SIDE_HEAD + all[i].n;
    uint8_t* out = malloc(total + 1);
    int ok = 0;
    if (out) {
        size_t at = 0;
        for (int i = first; i < na; i++) {
            uint8_t* head = out + at;
            memset(head, 0, SIDE_HEAD);
            put32(head, SIDE_MAGIC); put32(head + 4, 1); put32(head + 8, all[i].generation);
            put32(head + 12, (uint32_t)entry_size(xd)); put32(head + 16, (uint32_t)(all[i].n / entry_size(xd)));
            put64(head + 20, all[i].hash);
            put32(head + 28, check32(head));
            memcpy(head + SIDE_HEAD, all[i].data, all[i].n);
            at += SIDE_HEAD + all[i].n;
        }
        snprintf(tmp, sizeof tmp, "%s/.%s.shadowtrade-%d", dir, xd ? "PokemonXD.shadows" : "pokemon_colosseum.shadows", (int)getpid());
        FILE* f = fopen(tmp, "wb");
        if (f) {
            ok = fwrite(out, 1, total, f) == total;
            ok = fclose(f) == 0 && ok;
        }
        ok = ok && fs_replace(tmp, file);
        if (!ok) remove(tmp);
    }
    free(out); free(old_bytes);
    return ok;
}

/* ---- the stamp: where it is in a context */
static uint32_t xd_stamp_at(const ShCtx* c)
{
    if (c->plain_n < 0x64) return SH_NONE;
    return (uint32_t)(0xa0 + ((be16(c->plain + 0x62) << 16) | be16(c->plain + 0x60)) + 0x40);   /* xdSave.stampAt + 0x40 */
}
#define C_STAMP 0x1b4ae

uint64_t sh_stamp_read(const ShCtx* c)
{
    const size_t at = c->xd ? xd_stamp_at(c) : C_STAMP;
    if (at == SH_NONE || at + 0x10 > c->plain_n) return 0;
    const uint8_t* p = c->plain + at;
    if (!c->xd) return be16(p) == 0x4353 ? be64(p + 2) : 0;
    if (be32(p) != SIDE_MAGIC || be32(p + 12) != (SIDE_MAGIC ^ be32(p + 4) ^ be32(p + 8))) return 0;
    return be64(p + 4);
}

int sh_stamp_write(ShCtx* c, uint64_t hash)
{
    const size_t at = c->xd ? xd_stamp_at(c) : C_STAMP;
    if (at == SH_NONE || at + 0x10 > c->plain_n) return 0;
    uint8_t* p = c->plain + at;
    memset(p, 0, c->xd ? 0x10 : 10);
    if (!hash) return 1;
    if (!c->xd) { put16(p, 0x4353); put64(p + 2, hash); return 1; }
    put32(p, SIDE_MAGIC); put64(p + 4, hash);
    put32(p + 12, SIDE_MAGIC ^ be32(p + 4) ^ be32(p + 8));
    return 1;
}

size_t sh_side_used(const ShCtx* c)
{
    const size_t size = entry_size(c->xd);
    size_t n = c->side_n / size;
    while (n) {
        const uint8_t* e = c->side + (n - 1) * size;
        size_t k = 0;
        while (k < size && !e[k]) k++;
        if (k < size) break;
        n--;
    }
    return n * size;
}

/* ---- entries in a context */
/* The side entry for id, grown when asked; past the end without grow it is all zero (the PC hands out a detached zero
 * buffer there: writes to it are lost, so this one is cleared at each call). NULL when id is out of the file's range. */
static uint8_t zero_scratch[SH_XD_RECORD];
static uint8_t* side_slice(ShCtx* c, int id, int grow)
{
    const size_t size = entry_size(c->xd);
    const int n = id - SH_SIDE_FIRST;
    if (n < 0 || n >= SH_SIDE_MAX) return NULL;
    if ((size_t)(n + 1) * size > c->side_n) {
        if (!grow) { memset(zero_scratch, 0, sizeof zero_scratch); return zero_scratch; }
        uint8_t* grown = realloc(c->side, (size_t)(n + 1) * size);
        if (!grown) return NULL;
        memset(grown + c->side_n, 0, (size_t)(n + 1) * size - c->side_n);
        c->side = grown; c->side_n = (size_t)(n + 1) * size;
    }
    return c->side + (size_t)n * size;
}

static uint8_t* xd_record_at(ShCtx* c, int id, int grow)
{
    if (id >= SH_SIDE_FIRST) return side_slice(c, id, grow);
    const size_t at = (size_t)c->dark + (size_t)id * SH_XD_RECORD;
    return c->dark != SH_NONE && at + SH_XD_RECORD <= c->plain_n ? c->plain + at : NULL;
}

static int colo_entry_id(int id) { return (id >= 0x2d && id <= 0x36) || (id >= 0x3a && id <= 0x42) || (id >= 0x44 && id <= 0x60); }
static int is_entry_id(int xd, int id) { return id >= SH_SIDE_FIRST || (xd ? id >= 0x54 && id <= 0x7f : colo_entry_id(id)); }

#define C_RECORD(id) (0x1b4ac + 0x18 * (size_t)(id))
#define C_RUNTIME(id) (0x1b020 + 0xc * (size_t)(id))
#define C_COUNTER 0x1b01c
#define C_STATIC_MAX 50
#define X_STORY 0x43
#define X_FILLER_SPECIES 0x118

/* Colosseum's flags for each Shadow id: bit = first + id in the game's flag level 3 */
#define C_FLAG_LEVEL 0x1be64
enum { F_MET, F_SNAGGED, F_PURIFIED, F_NEW };
static const int C_FLAGS[4] = { 1235, 4307, 1139, 1043 };
static int c_flag(const ShCtx* c, int kind, int id)
{
    const int bit = C_FLAGS[kind] + id;
    const size_t at = C_FLAG_LEVEL + 4 * (size_t)(bit >> 5);
    return at + 4 <= c->plain_n && (be32(c->plain + at) & (1u << (bit & 31))) != 0;
}
static void c_set_flag(ShCtx* c, int kind, int id, int on)
{
    const int bit = C_FLAGS[kind] + id;
    const size_t at = C_FLAG_LEVEL + 4 * (size_t)(bit >> 5);
    if (at + 4 > c->plain_n) return;
    const uint32_t mask = 1u << (bit & 31), v = be32(c->plain + at);
    put32(c->plain + at, on ? v | mask : v & ~mask);
}

typedef struct { int story_id, heart_max, status; } Info;
/* entryInfo: what an entry says, 1, or 0 when id isn't a traded-in entry */
static int entry_info(ShCtx* c, int id, Info* out)
{
    if (!is_entry_id(c->xd, id)) return 0;
    memset(out, 0, sizeof *out);
    if (c->xd) {
        const uint8_t* r = xd_record_at(c, id, 0);
        if (!r) return 0;
        out->story_id = r[X_STORY]; out->status = r[0] >> 5;
        return 1;
    }
    if (id >= SH_SIDE_FIRST) {
        const uint8_t* e = side_slice(c, id, 0);
        if (!e) return 0;
        out->story_id = e[1]; out->heart_max = be16(e + 6);
        return 1;
    }
    const size_t rec = C_RECORD(id);
    if (rec + 0x18 > c->plain_n) return 0;
    out->story_id = c->plain[rec + 0x12]; out->heart_max = be16(c->plain + rec + 0x16);
    return 1;
}

/* the bytes of each Pokémon a Shadow id can be on (holderSlots), those with a species */
static uint8_t** holders(const ShCtx* c, int* n)
{
    Pls p = places(c, 1);
    uint8_t** out = malloc(sizeof *out * ((size_t)p.n + 1));
    *n = 0;
    for (int i = 0; out && i < p.n; i++) if (be16(p.v[i].buf + p.v[i].at)) out[(*n)++] = p.v[i].buf + p.v[i].at;
    free(p.v);
    return out;
}

static int still_shadow(ShCtx* c, const uint8_t* bytes, int id)
{
    if (c->xd) { const uint8_t* r = xd_record_at(c, id, 0); return be16(bytes + X_AT_SHADOW) == id && r && (r[0] >> 5) != 4; }
    return be16(bytes + C_AT_SHADOW) == id && (int32_t)be32(bytes + C_AT_HEART) >= 0;
}

static int usable(ShCtx* c, int id)
{
    if (id >= SH_SIDE_FIRST) return 1;
    if (c->xd) { const uint8_t* r = xd_record_at(c, id, 0); return r && (r[X_STORY] != 0 || (r[0] >> 5) == 0); }
    const size_t rec = C_RECORD(id);
    if (rec + 0x18 > c->plain_n) return 0;
    if (c->plain[rec + 0x12]) return 1;
    return !be16(c->plain + rec + 0x10) && be16(c->plain + rec + 0x14) == 0xffff && !c_flag(c, F_MET, id) && !c_flag(c, F_SNAGGED, id) && !c_flag(c, F_PURIFIED, id);
}

/* the lowest usable, free entry, or -1 */
static int choose_entry(ShCtx* c)
{
    int nh;
    uint8_t** h = holders(c, &nh);
    if (!h) return -1;
    int found = -1;
    const int total = (c->xd ? 0x7f - 0x54 + 1 : 48) + SH_SIDE_MAX;
    for (int k = 0; k < total && found < 0; k++) {
        int id;
        if (c->xd) id = k < 0x7f - 0x54 + 1 ? 0x54 + k : SH_SIDE_FIRST + (k - (0x7f - 0x54 + 1));
        else if (k < 10) id = 0x2d + k;
        else if (k < 19) id = 0x3a + (k - 10);
        else if (k < 48) id = 0x44 + (k - 19);
        else id = SH_SIDE_FIRST + (k - 48);
        if (!usable(c, id)) continue;
        int taken = 0;
        for (int i = 0; i < nh && !taken; i++) taken = still_shadow(c, h[i], id);
        if (!taken) found = id;
    }
    free(h);
    return found;
}

static void clear_entry(ShCtx* c, int id)
{
    if (id >= SH_SIDE_FIRST) { uint8_t* e = side_slice(c, id, 1); if (e) memset(e, 0, entry_size(c->xd)); return; }
    if (c->xd) {
        uint8_t* r = xd_record_at(c, id, 0);
        if (!r) return;
        memset(r, 0, SH_XD_RECORD);
        put16(r + 0x1a, X_FILLER_SPECIES); put16(r + 0x3e, (uint32_t)id);
        return;
    }
    const size_t rec = C_RECORD(id);
    if (rec + 0x18 > c->plain_n || C_RUNTIME(id) + 0xc > c->plain_n) return;
    uint8_t* p = c->plain;
    memset(p + rec, 0, 0x18);
    p[rec + 0x0e] = (uint8_t)id;
    put16(p + rec + 0x14, 0xffff); put16(p + rec + 0x16, C_STATIC_MAX);
    memset(p + C_RUNTIME(id), 0, 0xc);
    for (int k = 0; k < 4; k++) c_set_flag(c, k, id, 0);
}

/* before an entry is used again: the purified Pokémon still holding it become normal Pokémon (id 0) */
static void release_holders(ShCtx* c, int id)
{
    int nh;
    uint8_t** h = holders(c, &nh);
    const size_t field = f_shadow(c);
    for (int i = 0; h && i < nh; i++) if (be16(h[i] + field) == id) put16(h[i] + field, 0);
    free(h);
}

void sh_merge_xd_record(const uint8_t* b, const uint8_t* a, int n, int party, int box, int next_index, uint8_t* out)
{
    memcpy(out, a, SH_XD_RECORD);
    memcpy(out + 0x1a, b + 0x1a, 2);                         /* species row: B's */
    put16(out + 0x3e, (uint32_t)n);
    uint32_t word = 3u << 29;                                /* snagged */
    word |= be32(a) & ((7u << 25) | (1u << 22) | (7u << 18)); /* snatchInfoLevel, Hyper Mode, newly revealed moves */
    word |= 1u << 21;                                        /* new on the Shadow Monitor */
    word |= 2u << 23;                                        /* traded in */
    word |= (party ? 1u : 2u) << 15;
    put32(out, word);
    out[0x11] = party ? 0 : (uint8_t)box;
    out[0x13] = (b[0] >> 5) >= 1 ? b[0x13] : (uint8_t)next_index;
}

/* giveEntry: gives `bytes` (its copy, story id N) an entry; the entry id, or -1 */
static int give_entry(ShCtx* c, uint8_t* bytes, const uint8_t* arecord, const Pl* free_slot)
{
    const int id = choose_entry(c);
    if (id < 0) return -1;
    release_holders(c, id);
    clear_entry(c, id);
    if (c->xd) {
        const int n = be16(bytes + X_AT_SHADOW);
        uint8_t* record = xd_record_at(c, id, 1);
        if (!record) return -1;
        uint8_t merged[SH_XD_RECORD];
        sh_merge_xd_record(record, arecord, n, free_slot->area == SH_AREA_PARTY, free_slot->box,
            c->hero != SH_NONE && c->hero + X_MEET_COUNT < c->plain_n ? c->plain[c->hero + X_MEET_COUNT] : 0, merged);
        put16(merged + 0x3e, (uint32_t)id);
        memcpy(merged + 0x1a, bytes, 2);
        merged[X_STORY] = (uint8_t)n;
        memcpy(record, merged, SH_XD_RECORD);
        put16(bytes + X_AT_SHADOW, (uint32_t)id);
        return id;
    }
    const int n = be16(bytes + C_AT_SHADOW);
    const size_t max_at = C_RECORD(n) + 0x16;
    const int max = max_at + 2 <= c->plain_n ? be16(c->plain + max_at) : 0;
    if (max && (int32_t)be32(bytes + C_AT_HEART) > max * 100) put32(bytes + C_AT_HEART, (uint32_t)(max * 100));
    if (id >= SH_SIDE_FIRST) {
        uint8_t* e = side_slice(c, id, 1);
        if (!e) return -1;
        e[0] = 0x0b; e[1] = (uint8_t)n;
        memcpy(e + 4, bytes, 2);
        put16(e + 6, (uint32_t)max);
        memcpy(e + 8, bytes + 4, 4);
    } else {
        const size_t rec = C_RECORD(id);
        if (rec + 0x18 > c->plain_n || C_RUNTIME(id) + 0xc > c->plain_n) return -1;
        uint8_t* p = c->plain;
        memcpy(p + rec + 0x10, bytes, 2);
        put16(p + rec + 0x16, (uint32_t)max);
        p[rec + 0x12] = (uint8_t)n;
        c_set_flag(c, F_MET, id, 1); c_set_flag(c, F_NEW, id, 1); c_set_flag(c, F_SNAGGED, id, 1);
        const uint32_t counter = be32(p + C_COUNTER);
        put16(p + rec + 0x14, counter & 0xffff);
        put32(p + C_COUNTER, counter + 1);
        memcpy(p + C_RUNTIME(id) + 4, bytes + 4, 4);
        put32(p + C_RUNTIME(id) + 8, 0);
    }
    put16(bytes + C_AT_SHADOW, (uint32_t)id);
    return id;
}

/* sendEntry: the copy of a traded-in Pokémon to send: its story id N again (XD: its record too); the entry is then free */
static int send_entry(ShCtx* c, uint8_t* bytes, uint8_t* record)
{
    const size_t field = f_shadow(c);
    const int id = be16(bytes + field);
    Info info;
    if (!entry_info(c, id, &info) || !info.story_id) return 0;
    put16(bytes + field, (uint32_t)info.story_id);
    if (c->xd && record) {
        put16(record + 0x3e, (uint32_t)info.story_id);
        record[X_STORY] = 0;
        put32(record, (be32(record) & ~(7u << 15)) | (5u << 15));
        record[0x11] = 0;
    }
    clear_entry(c, id);
    return 1;
}

/* ---- save-pokemon.js's rules */
int sh_kind(int xd, int s)
{
    if ((s >= 1 && s <= 251) || (s >= 277 && s <= 411) || (xd && (s == 413 || s == 414))) return SH_KIND_BASE;
    if (s >= (xd ? 415 : 413) && s <= (xd ? 521 : 519)) return SH_KIND_LATER;
    if (s >= (xd ? 522 : 520) && s <= (xd ? 793 : 791)) return SH_KIND_GEN6;
    if (s >= (xd ? 794 : 792) && s <= (xd ? 889 : 887)) return SH_KIND_GEN7;
    return SH_KIND_NONE;
}

static int colo_story_id(int id) { return (id >= 1 && id <= 44) || id == 0x37 || id == 0x38 || id == 0x39 || id == 0x43; }

int sh_accepts(ShCtx* c, int* out, int max)
{
    if (choose_entry(c) < 0) return 0;
    int n = 0;
    for (int id = 1; id <= (c->xd ? X_LAST_ID : 0x43) && n < max; id++) {
        if (c->xd ? id == X_LUGIA : !colo_story_id(id)) continue;
        out[n++] = id;
    }
    return n;
}

static int pl_at(const ShCtx* c, int area, int box, int slot, Pl* out);

static int matches(const ShCtx* c, const Pl* p, const ShIdentity* id)
{
    return be16(p->buf + p->at) == id->species && be32(p->buf + p->at + f_rnd(c)) == id->rnd && be32(p->buf + p->at + f_trainer(c)) == id->trainer;
}

/* the slot holding an identity: by place, else anywhere; into *out (the caller frees nothing) */
static int find_slot(const ShCtx* c, const ShIdentity* id, const ShPlace* hint, Pl* out)
{
    Pls p = places(c, 0);
    int found = -1;
    if (hint)
        for (int i = 0; i < p.n && found < 0; i++)
            if (p.v[i].area == hint->area && p.v[i].box == hint->box && p.v[i].slot == hint->slot && matches(c, &p.v[i], id)) found = i;
    for (int i = 0; i < p.n && found < 0; i++) if (matches(c, &p.v[i], id)) found = i;
    if (found >= 0) *out = p.v[found];
    free(p.v);
    return found >= 0;
}

void sh_each(ShCtx* c, void (*fn)(uint8_t* bytes, void* arg), void* arg)
{
    Pls p = places(c, 1);
    for (int i = 0; i < p.n; i++) fn(p.v[i].buf + p.v[i].at, arg);
    free(p.v);
}

int sh_story_id(ShCtx* c, int shadow_id)
{
    Info info;
    return shadow_id && is_entry_id(c->xd, shadow_id) && entry_info(c, shadow_id, &info) ? info.story_id : 0;
}

int sh_nboxes(const ShCtx* c) { return nboxes(c); }
uint8_t* sh_record(ShCtx* c, int id) { return c->xd ? xd_record_at(c, id, 0) : NULL; }
uint8_t* sh_slot(const ShCtx* c, int area, int box, int slot)
{
    Pl p;
    return pl_at(c, area, box, slot, &p) ? p.buf + p.at : NULL;
}

int sh_find(ShCtx* c, const ShIdentity* id, const ShPlace* hint, ShPlace* out)
{
    Pl f;
    if (!find_slot(c, id, hint, &f)) return 0;
    *out = (ShPlace){ f.area, f.box, f.slot };
    return 1;
}

static int pl_at(const ShCtx* c, int area, int box, int slot, Pl* out)
{
    Pls p = places(c, 0);
    int ok = 0;
    for (int i = 0; i < p.n && !ok; i++) if (p.v[i].area == area && p.v[i].box == box && p.v[i].slot == slot) { *out = p.v[i]; ok = 1; }
    free(p.v);
    return ok;
}

int sh_take(ShCtx* c, const ShIdentity* id, const ShPlace* hint, ShTaken* out)
{
    Pl f;
    if (!find_slot(c, id, hint, &f)) return 0;
    const size_t size = psize(c);
    const int shadow_id = be16(f.buf + f.at + f_shadow(c));
    memset(out, 0, sizeof *out);
    memcpy(out->bytes, f.buf + f.at, size);
    out->at = (ShPlace){ f.area, f.box, f.slot };
    out->entry = -1;
    if (f.area == SH_AREA_PARTY) {
        const size_t first = f.at - (size_t)f.slot * size;
        memmove(f.buf + f.at, f.buf + f.at + size, first + SH_PARTY * size - (f.at + size));
        memset(f.buf + first + (SH_PARTY - 1) * size, 0, size);
    } else memset(f.buf + f.at, 0, size);
    if (c->xd && shadow_id) {
        uint8_t* live = xd_record_at(c, shadow_id, 0);
        if (live) {
            memcpy(out->record, live, SH_XD_RECORD);
            out->has_record = 1;
            put32(live, (be32(live) & ~(7u << 15)) | (5u << 15));   /* traded away */
            live[0x11] = 0;
        }
    }
    Info info;
    if (is_entry_id(c->xd, shadow_id) && entry_info(c, shadow_id, &info) && info.story_id) {
        out->entry = shadow_id;
        send_entry(c, out->bytes, out->has_record ? out->record : NULL);
    }
    return 1;
}

void sh_outgoing(ShCtx* c, const uint8_t* bytes, const uint8_t* record, uint8_t* out_bytes, uint8_t* out_record)
{
    memcpy(out_bytes, bytes, psize(c));
    if (out_record && record) memcpy(out_record, record, SH_XD_RECORD);
    const size_t field = f_shadow(c);
    const int id = be16(out_bytes + field);
    Info info;
    if (!is_entry_id(c->xd, id) || !entry_info(c, id, &info) || !info.story_id) return;
    put16(out_bytes + field, (uint32_t)info.story_id);
    if (out_record && record) {
        put16(out_record + 0x3e, (uint32_t)info.story_id);
        out_record[0x43] = 0;
        put32(out_record, (be32(out_record) & ~(7u << 15)) | (5u << 15));
        out_record[0x11] = 0;
    }
}

/* the first empty slot (firstFree) */
static int first_free(const ShCtx* c, Pl* out)
{
    Pls p = places(c, 0);
    int ok = 0;
    for (int i = 0; i < p.n && !ok; i++) if (!be16(p.v[i].buf + p.v[i].at)) { *out = p.v[i]; ok = 1; }
    free(p.v);
    return ok;
}

static ShIdentity ident_of(const ShCtx* c, const uint8_t* bytes) { return (ShIdentity){ be16(bytes), be32(bytes + f_rnd(c)), be32(bytes + f_trainer(c)) }; }

int sh_give(ShCtx* c, const uint8_t* bytes_in, const uint8_t* record, ShGiven* out)
{
    const ShIdentity id = ident_of(c, bytes_in);
    ShPlace there;
    if (sh_find(c, &id, NULL, &there)) { *out = (ShGiven){ there, -1 }; return SH_ALREADY; }
    Pl free_slot;
    if (!first_free(c, &free_slot)) return SH_FULL;
    if (c->xd && !record) return SH_ENTRIES;
    uint8_t bytes[SH_COLO_SIZE];
    memcpy(bytes, bytes_in, psize(c));
    const int entry = give_entry(c, bytes, record, &free_slot);
    if (entry < 0) return SH_ENTRIES;
    memcpy(free_slot.buf + free_slot.at, bytes, psize(c));
    *out = (ShGiven){ { free_slot.area, free_slot.box, free_slot.slot }, entry };
    return SH_OK;
}

int sh_restore(ShCtx* c, const uint8_t* bytes, ShGiven* out)
{
    const ShIdentity id = ident_of(c, bytes);
    ShPlace there;
    if (sh_find(c, &id, NULL, &there)) { *out = (ShGiven){ there, -1 }; return SH_ALREADY; }
    Pl free_slot;
    if (!first_free(c, &free_slot)) return SH_FULL;
    if (c->xd) {
        uint8_t* r = xd_record_at(c, be16(bytes + X_AT_SHADOW), 0);
        if (r) {
            put32(r, (be32(r) & ~(7u << 15)) | ((free_slot.area == SH_AREA_PARTY ? 1u : 2u) << 15));
            r[0x11] = free_slot.area == SH_AREA_PARTY ? 0 : (uint8_t)free_slot.box;
        }
    }
    memcpy(free_slot.buf + free_slot.at, bytes, psize(c));
    *out = (ShGiven){ { free_slot.area, free_slot.box, free_slot.slot }, -1 };
    return SH_OK;
}

/* offerProblem, worked out from the bytes where the PC works from its model */
static int is_shadow(ShCtx* c, const uint8_t* b, int sid)
{
    if (c->xd) { if (!sid) return 0; const uint8_t* r = xd_record_at(c, sid, 0); return r && (r[0] >> 5) != 4; }
    return sid != 0 && (int32_t)be32(b + C_AT_HEART) >= 0;
}

const char* sh_offer_problem(ShCtx* c, int area, int box, int slot)
{
    Pl p;
    if (!pl_at(c, area, box, slot, &p) || !be16(p.buf + p.at)) return "There is no Pokémon there.";
    const uint8_t* b = p.buf + p.at;
    const int sid = be16(b + f_shadow(c)), species = be16(b);
    const int egg = c->xd ? (b[X_AT_FLAGS] & 0x80) != 0 : b[C_AT_EGG] != 0;
    const int edited = (b[c->xd ? X_AT_EDITED : C_AT_EDITED] & 0x80) != 0;
    if (egg) return "Eggs can't be traded.";
    if (!is_shadow(c, b, sid)) return "Only Shadow Pokémon can go to Shadowtrade.";
    if (edited) return "Edited Pokémon can't go to Shadowtrade.";
    if (!sh_kind(c->xd, species)) return "Pokémon pack Shadow Pokémon can't go to Shadowtrade: each launcher numbers them its own way.";
    Info info;
    const int traded = sid && is_entry_id(c->xd, sid) && entry_info(c, sid, &info) && info.story_id;
    if (c->xd) {
        if (sid == X_LUGIA) return "XD-001 can't be traded: the Purify Chamber needs it.";
        if (!traded) {
            if (sid > X_LAST_ID) return "This Shadow Pokémon isn't one of the story's.";
            const uint8_t* r = xd_record_at(c, sid, 0);
            if (!r || (r[0] >> 5) != 3) return "Only a snagged Shadow Pokémon can be traded.";
            Pls all = places(c, 0);
            int copies = 0;
            for (int i = 0; i < all.n; i++) if (be16(all.v[i].buf + all.v[i].at) && be16(all.v[i].buf + all.v[i].at + X_AT_SHADOW) == sid) copies++;
            free(all.v);
            if (copies > 1) return "Another Pokémon in this save shares this one's Shadow, so neither can be traded.";
        }
    } else if (!traded && !colo_story_id(sid)) return "This Shadow Pokémon isn't one of the story's.";
    if (area == SH_AREA_PARTY) {
        const ShIdentity me = ident_of(c, b);
        int others = 0;
        for (int i = 0; i < SH_PARTY; i++) {
            Pl q;
            if (!pl_at(c, SH_AREA_PARTY, 0, i, &q) || !be16(q.buf + q.at)) continue;
            const uint8_t* o = q.buf + q.at;
            const ShIdentity oi = ident_of(c, o);
            if (oi.species == me.species && oi.rnd == me.rnd && oi.trainer == me.trainer) continue;
            const int oegg = c->xd ? (o[X_AT_FLAGS] & 0x80) != 0 : o[C_AT_EGG] != 0;
            if (!oegg && be16(o + (c->xd ? X_AT_HP : C_AT_HP)) > 0) others++;
        }
        if (!others) return "You can't trade your last Pokémon that can battle: keep one in your party.";
    }
    return NULL;
}
