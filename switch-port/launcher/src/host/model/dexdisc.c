/* The Pokédex, read on the Switch from the player's own disc image: nothing is made on a PC first.
 *
 * This is the PC launcher's Pokédex reading (src/pokedex.js readPokedex and create, src/xd-disc.js readPokedex and
 * colosseumPkx, src/evolution-ways.js describe, src/fsys.js and src/disc.js, at the launcher's pinned release) in C:
 * every Pokémon's name, types, stats, traits, how the player can come by it and its evolutions, from common_rel's tables
 * (and XD's decks); its sprite from poke_body.fsys; and its model from the pkx_*.fsys main.dol's table names, made into
 * what dexmodel.c draws by dexhsd.c. the PC launcher's own readers were used to check all of it (launcher/test).
 * The disc, FSYS and LZSS readers are disc.c (shared with jukebox.c and title_logo.cpp).
 *
 * Everything is read from common.fsys' "common_rel" (a relocatable module: the tables below are fixed offsets into its data
 * section, valid for the retail North American discs only: GC6E01 and GXXE01. A fan hack or another region fails the sanity
 * check in dexdisc_open and the page says the data isn't where it should be). XD's trainer decks (sections of the files in
 * deck_archive.fsys, see deck_section) tell which Pokémon trainers use and which are Shadow Pokémon.
 *
 * Ownership: a DexDisc owns its Disc, the species table and the lazily read main.dol / model indexes. Every call may read the
 * ISO, so the caller (the launcher's UI thread) must not use one DexDisc from two threads at once. */
#include "dexdisc.h"
#include "disc.h"
#include "dexhsd.h"
#include "dexwalk.h"
#include "hero-colors-data.h"

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include "bytes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "words.h"
#include <sys/types.h>

typedef unsigned char u8;
typedef uint16_t u16;
typedef uint32_t u32;

typedef struct { const u8* p; size_t n; } Buf;
static u32 be32b(Buf b, size_t o) { return be32_at(b.p, b.n, o); }   /* (bytes.h, on a Buf) */
static u32 be16b(Buf b, size_t o) { return be16_at(b.p, b.n, o); }
static u32 u8at(Buf b, size_t o) { return o < b.n ? b.p[o] : 0; }

/* ------------------------------------------------------------------ text */

/* UTF-16 text, growing (the disc's messages are UTF-16BE; names are turned to UTF-8 by w_utf8 at the end) */
typedef struct { u16* p; int n, cap; } W;
static void w_add(W* w, u16 c)
{
    if (w->n + 1 >= w->cap) { w->cap = w->cap ? w->cap * 2 : 64; u16* np = realloc(w->p, sizeof *np * (size_t)w->cap); if (!np) return; w->p = np; }
    w->p[w->n++] = c;
}
static int is_space16(u16 c)
{
    return c == ' ' || (c >= 9 && c <= 13) || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029
        || c == 0x202f || c == 0x205f || c == 0x3000 || c == 0xfeff;
}
static void w_trim(W* w)
{
    int a = 0, b = w->n;
    while (a < b && is_space16(w->p[a])) a++;
    while (b > a && is_space16(w->p[b - 1])) b--;
    if (a) memmove(w->p, w->p + a, sizeof *w->p * (size_t)(b - a));
    w->n = b - a;
}
/* UTF-16 to UTF-8, malloc'd */
static char* w_utf8(const u16* p, int n)
{
    char* out = malloc((size_t)n * 3 + 1);
    if (!out) return NULL;
    size_t o = 0;
    for (int i = 0; i < n; i++) {
        u32 c = p[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < n && p[i + 1] >= 0xdc00 && p[i + 1] < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + (p[i + 1] - 0xdc00); i++; }
        else if (c >= 0xd800 && c < 0xe000) c = 0xfffd;
        if (c < 0x80) out[o++] = (char)c;
        else if (c < 0x800) { out[o++] = (char)(0xc0 | c >> 6); out[o++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { out[o++] = (char)(0xe0 | c >> 12); out[o++] = (char)(0x80 | ((c >> 6) & 63)); out[o++] = (char)(0x80 | (c & 63)); }
        else { out[o++] = (char)(0xf0 | c >> 18); out[o++] = (char)(0x80 | ((c >> 12) & 63)); out[o++] = (char)(0x80 | ((c >> 6) & 63)); out[o++] = (char)(0x80 | (c & 63)); }
    }
    out[o] = 0;
    return out;
}

/* A message's text (pokedex.js messageText): UTF-16, 0xFFFF and a byte for each control code; code 0 a space */
static void message_text(Buf data, size_t at, W* w)
{
    w->n = 0;
    for (size_t from = at; from + 2 <= data.n && w->n < 200;) {
        const u32 unit = be16b(data, from);
        from += 2;
        if (!unit) break;
        if (unit == 0xffff) {
            if (u8at(data, from) == 0 && w->n && w->p[w->n - 1] != ' ' && w->p[w->n - 1] != '-') w_add(w, ' ');
            from += 1;
        } else w_add(w, (u16)unit);
    }
    w_trim(w);
}

/* the messages' keys, first of each kept (readMessages): sorted for finding */
typedef struct { u32 key, order, at; } MsgKey;
typedef struct { MsgKey* k; int n; } Messages;
static int msg_cmp(const void* a, const void* b)
{
    const MsgKey *x = a, *y = b;
    return x->key != y->key ? (x->key < y->key ? -1 : 1) : (x->order < y->order ? -1 : x->order > y->order);
}
/* Each message table: a header with the count at +4 and (key, offset) pairs from +0x10. All keys of all tables go into one list, sorted
 * by key then order, so message_get can binary-search and a duplicate key keeps its first table's text. */
static void messages_read(Buf data, const u32* tables, int ntables, Messages* m)
{
    memset(m, 0, sizeof *m);
    int total = 0;
    for (int t = 0; t < ntables; t++) total += (int)be16b(data, tables[t] + 4);
    m->k = malloc(sizeof *m->k * (size_t)(total ? total : 1));
    if (!m->k) return;
    for (int t = 0; t < ntables; t++) {
        const u32 count = be16b(data, tables[t] + 4);
        for (u32 i = 0; i < count; i++)
            m->k[m->n] = (MsgKey){ be32b(data, tables[t] + 0x10 + i * 8), (u32)m->n, tables[t] + be32b(data, tables[t] + 0x14 + i * 8) }, m->n++;
    }
    qsort(m->k, (size_t)m->n, sizeof *m->k, msg_cmp);
}
/* a message (UTF-16, in w); 0 when there's none */
static int message_get(const Messages* m, Buf data, u32 key, W* w)
{
    int lo = 0, hi = m->n;
    while (lo < hi) { const int mid = (lo + hi) / 2; if (m->k[mid].key < key) lo = mid + 1; else hi = mid; }
    if (lo >= m->n || m->k[lo].key != key) { w->n = 0; return 0; }
    message_text(data, m->k[lo].at, w);
    return 1;
}

/* BULBASAUR to Bulbasaur, MR. MIME to Mr. Mime (displayName) */
static int is_letter16(u16 c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0x24f && c != 0xd7 && c != 0xf7) || (c >= 0x370 && c <= 0x52f) || (c >= 0x3040 && c <= 0x9fff) || c == 0xaa || c == 0xb5 || c == 0xba; }
static u16 lower16(u16 c) { if ((c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7)) return (u16)(c + 32); return c; }
static u16 upper16(u16 c) { if ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7)) return (u16)(c - 32); if (c == 0xff) return 0x178; return c; }
static void display_name(W* w)
{
    for (int i = 0; i < w->n; i++) w->p[i] = lower16(w->p[i]);
    for (int i = 0; i < w->n; i++) {
        const u16 before = i ? w->p[i - 1] : 0;
        if (is_letter16(w->p[i]) && (!i || is_space16(before) || before == '.' || before == '-')) w->p[i] = upper16(w->p[i]);
    }
}

/* text, growing */
typedef struct { char* p; size_t n, cap; } Str;
static void s_add(Str* s, const char* t, size_t n)
{
    if (s->n + n + 1 > s->cap) {
        size_t cap = s->cap ? s->cap : 4096;
        while (cap < s->n + n + 1) cap *= 2;
        char* p = realloc(s->p, cap);
        if (!p) return;
        s->p = p; s->cap = cap;
    }
    memcpy(s->p + s->n, t, n); s->n += n; s->p[s->n] = 0;
}
static void s_fmt(Str* s, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
static void s_fmt(Str* s, const char* fmt, ...)
{
    char buf[1024];
    va_list ap; va_start(ap, fmt); const int n = vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (n > 0) s_add(s, buf, (size_t)n < sizeof buf ? (size_t)n : sizeof buf - 1);
}
/* a field as sd-extras.js wrote it: tabs and line breaks made a space, trimmed */
static void s_field(Str* s, const char* t)
{
    const char* a = t ? t : "";
    while (*a == ' ' || *a == '\t' || *a == '\r' || *a == '\n') a++;
    const char* b = a + strlen(a);
    while (b > a && (b[-1] == ' ' || b[-1] == '\t' || b[-1] == '\r' || b[-1] == '\n')) b--;
    for (const char* c = a; c < b;) {
        if (*c == '\t' || *c == '\r' || *c == '\n') { s_add(s, " ", 1); while (c < b && (*c == '\t' || *c == '\r' || *c == '\n')) c++; }
        else { s_add(s, c, 1); c++; }
    }
}

/* ------------------------------------------------------------------ how a Pokémon evolves (evolution-ways.js describe) */

static const char* item_name(u32 id)
{
    switch (id) {
    case 93: return PKNAME("Sun Stone"); case 94: return PKNAME("Moon Stone"); case 95: return PKNAME("Fire Stone"); case 96: return PKNAME("Thunder Stone");
    case 97: return PKNAME("Water Stone"); case 98: return PKNAME("Leaf Stone"); case 187: return PKNAME("King's Rock"); case 192: return PKNAME("Deep Sea Tooth");
    case 193: return PKNAME("Deep Sea Scale"); case 199: return PKNAME("Metal Coat"); case 201: return PKNAME("Dragon Scale"); case 218: return PKNAME("Up-Grade");
    case 516: return PKNAME("Sun Shard"); case 517: return PKNAME("Moon Shard");
    default: return "an item";
    }
}
/* an evolution's item in the menu language: its name the pack's (words.h game_name), "an item" the menu file's */
static const char* item_shown(u32 id) { const char* n = item_name(id); return strcmp(n, "an item") ? game_name(n) : words(n); }
#define NO_CLOCK "The game keeps no time of day, so it can't evolve this way here."
/* national: the Pokémon that evolves (0: a pack's) */
static void describe(u32 kind, u32 c, int xd, int national, char* text, size_t tn, const char** note)
{
    *note = NULL;
    switch (kind) {
    case 1: snprintf(text, tn, "High friendship"); return;
    case 2: snprintf(text, tn, "High friendship in the day"); *note = NO_CLOCK; return;
    case 3: snprintf(text, tn, "High friendship at night"); *note = NO_CLOCK; return;
    case 4: snprintf(text, tn, words("Level %u"), c); return;
    case 5: snprintf(text, tn, "Trade"); return;
    case 6: snprintf(text, tn, words("Trade holding %s"), item_shown(c)); return;
    case 7: snprintf(text, tn, "%s", item_shown(c)); return;
    case 8: snprintf(text, tn, words("Level %u, Attack above Defense"), c); return;
    case 9: snprintf(text, tn, words("Level %u, Attack equal to Defense"), c); return;
    case 10: snprintf(text, tn, words("Level %u, Defense above Attack"), c); return;
    case 11: case 12: snprintf(text, tn, words("Level %u, by personality"), c); *note = "Which of the two it becomes is set by its personality, half and half."; return;
    case 13: snprintf(text, tn, words("Level %u"), c); return;
    case 14: {
        static char beside[200];   /* (the caller copies it at once) */
        snprintf(beside, sizeof beside, words("It appears beside %s when %s evolves, if there is a free place in the party."), game_name(PKNAME("Ninjask")), game_name(PKNAME("Nincada")));
        snprintf(text, tn, words("Level %u, with room in the party"), c); *note = beside; return;
    }
    case 15:
        /* Feebas's own, which the game also has evolve from level 20 (host/evolutions.c) */
        if (national == 349) { snprintf(text, tn, words("Level %u"), 20u); *note = "This game can't raise Beauty, so it evolves by level instead."; return; }
        snprintf(text, tn, "High Beauty"); *note = "Beauty can't be raised in this game, so only one traded in with high Beauty evolves."; return;
    }
    if (xd) {
        if (kind == 16) { snprintf(text, tn, words("High friendship, %s in the bag"), item_shown(c)); return; }
        kind--;
    }
    switch (kind) {
    case 16: snprintf(text, tn, "Level up knowing a move"); return;   /* (the PC names it from its own move list; no disc has these) */
    case 17: snprintf(text, tn, "Level up with another Pokémon in the party"); return;
    case 18: snprintf(text, tn, words("Level %u, male"), c); return;
    case 19: snprintf(text, tn, words("Level %u, female"), c); return;
    }
    snprintf(text, tn, "A way of its own");
}

/* ------------------------------------------------------------------ the Pokédex */

/* type ids as the games store them (index 9 is the unused "???" type) */

static const char* const TYPES[18] = {"Normal", "Fighting", "Flying", "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel", "???", "Fire",
    "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark"};

typedef struct {
    int id, national;
    char *name, *note;
    char types[32], height[24], weight[32], abilities[64];
    int stats[6];
    int evo_into[5], evo_kind[5], evo_cond[5], nevo;
    u32 model, sprite_id;
    const char *kind, *label; int locked;
} Species;

/* an ordered set of small numbers (the JS's Sets keep their order) */
typedef struct { int* v; int n, cap; u8* has; int size; } OSet;
static void os_init(OSet* s, int size) { memset(s, 0, sizeof *s); s->size = size; s->has = calloc((size_t)size, 1); }
static int os_has(const OSet* s, int x) { return x >= 0 && x < s->size && s->has && s->has[x]; }
static void os_add(OSet* s, int x)
{
    if (x < 0 || x >= s->size || !s->has || s->has[x]) return;
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 64; int* nv = realloc(s->v, sizeof *nv * (size_t)s->cap); if (!nv) return; s->v = nv; }
    s->has[x] = 1; s->v[s->n++] = x;
}
static void os_free(OSet* s) { free(s->v); free(s->has); memset(s, 0, sizeof *s); }

struct DexDisc {
    Disc disc; int xd;
    Species* sp; int n;            /* by National Pokédex number */
    char ability[78][24];          /* the game's 77 abilities by number, for the later generations' rows */
    Fsys body;                     /* poke_body.fsys: the sprites */
    u8* sprite_bad;                /* per sp[] index: 1 when its sprite failed once (the page asks every frame; don't read the disc again) */
    u8* dol; u32 ndol;             /* main.dol, read when a model is first wanted */
    struct { u32 id; int file; } *pkx; int npkx;   /* modelFiles: each pkx_ file's first entry's id */
    int pkx_read;
    struct { u32 id; int file; } *grp; int ngrp, grp_read;   /* trainerfaces.h: each pkx_ file by its header's group (story-edits.js trainerModels) */
};

/* upper bound of an internal species id (XD and Colosseum use fewer than 500); sizes the id tables */
#define SPECIES_IDS 1024
/* story gifts: id and the text the Pokédex shows. Fixed by the games' scripts, not stored in a table on the disc. */
static const char* const COLO_GIFTS[4][2] = {
    {"196", "Your partner from the very start of the game."}, {"197", "Your partner from the very start of the game."},
    {"250", "(gift_note)"}, {"353", "(gift_note)"}};   /* ((gift_note): its text is made there, with the names in it) */
static const int XD_GIFT_IDS[8] = {133, 152, 155, 158, 213, 239, 246, 356};
static const char* xd_gift(int id)
{
    switch (id) {
    case 133: return "Your partner from the very start of the game.";
    case 239: return "(gift_note)";
    case 356: case 213: case 246: return "Traded to you in the story.";
    case 152: case 155: case 158: return "(gift_note)";
    default: return NULL;
    }
}
static const char* colo_gift(int id) { for (int i = 0; i < 4; i++) if (atoi(COLO_GIFTS[i][0]) == id) return COLO_GIFTS[i][1]; return NULL; }
/* a gift's text in the menu language, the names in it put in by words() (so the menu language file holds no Pokémon's or
 * place's name: launcher.c's words() takes them from the player's language pack). XD's places stay English: the pack is
 * Colosseum's, whose German Mt. Battle isn't XD's. */
static void gift_note(int xd, int id, char* out, size_t n)
{
    const char* gift = xd ? xd_gift(id) : colo_gift(id);
    if (!xd && id == 250) snprintf(out, n, words("A reward from %s."), game_name(PKNAME("Mt. Battle")));
    else if (!xd && id == 353) snprintf(out, n, words("A gift from %s in the story."), game_name(PKNAME("Duking")));
    else if (xd && id == 239) snprintf(out, n, words("Traded to you in the story, for a %s or %s."), game_name(PKNAME("Togepi")), game_name(PKNAME("Togetic")));
    else if (xd && (id == 152 || id == 155 || id == 158))
        snprintf(out, n, words("A reward from %s: one of %s, %s and %s."), PKNAME("Mt. Battle"), game_name(PKNAME("Chikorita")), game_name(PKNAME("Cyndaquil")), game_name(PKNAME("Totodile")));
    else snprintf(out, n, "%s", gift ? gift : "");
}

/* common_rel's data section (pokedex.js relData, xd-disc.js relOf), malloc'd */
static u8* rel_data(Disc* d, Buf* out)
{
    Fsys a;
    if (!fsys_open(d, &a, "common.fsys")) return NULL;
    const FEntry* e = fsys_named(&a, "common_rel");
    u32 n = 0;
    u8* rel = e ? fsys_data(d, &a, e, &n) : NULL;
    fsys_close(&a);
    if (!rel) return NULL;
    Buf r = { rel, n };
    const u32 at = be32b(r, be32b(r, 0x10) + 4 * 8) & ~1u;
    if (at >= n) { free(rel); return NULL; }
    out->p = rel + at; out->n = n - at;
    return rel;
}

static char* w_take(W* w) { return w_utf8(w->p, w->n); }

/* One species row (readSpecies): where its fields lie. `offset`/`size`/`count` give the table, the rest are byte offsets inside a
 * row. The two games differ (XD's rows are 0x124 bytes, Colosseum's 0x11c), see the two Layout literals in dexdisc_open. */
typedef struct { u32 offset, size, count, height, weight, national, name, model, types, abilities, stats, evolutions; } Layout;

/* The two games store height/weight in different units: Colosseum as feet*100 + inches and pounds*10, XD as metric numbers (decimetres,
 * hectograms) that are converted to feet/inches and pounds below. */
static int read_species(DexDisc* dx, Buf data, const Messages* msg, const Layout* L)
{
    W w = {0};
    dx->sp = calloc(L->count ? L->count : 1, sizeof *dx->sp);
    if (!dx->sp) return 0;
    for (u32 id = 0; id < L->count; id++) {
        const size_t at = L->offset + (size_t)id * L->size;
        const int national = (int)be16b(data, at + L->national);
        if (!national) continue;
        if (!message_get(msg, data, be32b(data, at + L->name), &w) || !w.n) continue;
        Species* s = &dx->sp[dx->n++];
        s->id = (int)id; s->national = national;
        display_name(&w); s->name = w_take(&w);
        const u32 t0 = u8at(data, at + L->types), t1 = u8at(data, at + L->types + 1);
        const char* a = t0 < 18 ? TYPES[t0] : "", *b = t1 < 18 ? TYPES[t1] : "";
        if (t0 == t1 || (t0 >= 18 && t1 >= 18)) snprintf(s->types, sizeof s->types, "%s", a);
        else snprintf(s->types, sizeof s->types, "%s,%s", a, b);
        for (int i = 0; i < 5; i++) {
            const size_t e = at + L->evolutions + (size_t)i * 6;
            const u32 target = be16b(data, e + 4);
            if (u8at(data, e) && target) { s->evo_into[s->nevo] = (int)target; s->evo_kind[s->nevo] = (int)u8at(data, e); s->evo_cond[s->nevo] = (int)be16b(data, e + 2); s->nevo++; }
        }
        char names[2][32] = {"", ""}; int na = 0;
        for (int k = 0; k < 2; k++) {
            const u32 ab = u8at(data, at + L->abilities + k);
            if (!ab) continue;
            message_get(msg, data, 3100 + ab, &w);
            display_name(&w);
            char* u = w_take(&w);
            if (u && u[0] && !(na && !strcmp(names[0], u))) snprintf(names[na++], sizeof names[0], "%s", u);
            free(u);
        }
        snprintf(s->abilities, sizeof s->abilities, "%s%s%s", names[0], na > 1 ? "," : "", na > 1 ? names[1] : "");
        const u32 h = be16b(data, at + L->height), wt = be16b(data, at + L->weight);
        if (dx->xd) {
            const unsigned inches = (unsigned)floor(h * 3.937 + 0.5) % 1000000;   /* (h is 16 bits: at most 258,000) */
            snprintf(s->height, sizeof s->height, "%u'%02u\"", inches / 12, inches % 12);
            snprintf(s->weight, sizeof s->weight, "%.1f lbs", wt * 0.220462);
        } else {
            snprintf(s->height, sizeof s->height, "%u'%02u\"", h / 100, h % 100);
            snprintf(s->weight, sizeof s->weight, "%u.%u lbs", wt / 10, wt % 10);
        }
        for (int k = 0; k < 6; k++) s->stats[k] = (int)be16b(data, at + L->stats + (size_t)k * 2);
        s->model = be32b(data, at + L->model);
        if (!dx->xd) s->sprite_id = be32b(data, at + 0x10c + 4);
    }
    free(w.p);
    return 1;
}

static Species* by_id(DexDisc* dx, int id) { for (int i = 0; i < dx->n; i++) if (dx->sp[i].id == id) return &dx->sp[i]; return NULL; }

/* how the player can come by each species (classify): shadow, gift, Poké Spot, evolution, battle only or hidden */
static void classify(DexDisc* dx, OSet* seen, OSet* shadow, const int* spot_ids, const char* const* spot_places, int nspots)
{
    int* list = NULL; int nl = 0, cap = 0;
    #define PUSH(x) do { if (nl == cap) { cap = cap ? cap * 2 : 256; int* nv = realloc(list, sizeof *nv * (size_t)cap); if (!nv) goto out; list = nv; } list[nl++] = (x); } while (0)
    int* from = malloc(sizeof(int) * SPECIES_IDS);
    if (!from) return;
    for (int i = 0; i < SPECIES_IDS; i++) from[i] = -1;
    for (int i = 0; i < shadow->n; i++) PUSH(shadow->v[i]);
    if (dx->xd) for (int i = 0; i < 8; i++) PUSH(XD_GIFT_IDS[i]);
    else for (int i = 0; i < 4; i++) PUSH(atoi(COLO_GIFTS[i][0]));
    for (int i = 0; i < nspots; i++) PUSH(spot_ids[i]);
    for (int i = 0; i < nl; i++) {
        Species* s = by_id(dx, list[i]);
        if (!s) continue;
        for (int k = 0; k < s->nevo; k++) {
            const int t = s->evo_into[k];
            int is_spot = 0;
            for (int q = 0; q < nspots; q++) is_spot |= spot_ids[q] == t;
            if ((t < SPECIES_IDS && from[t] >= 0) || os_has(shadow, t) || (dx->xd ? xd_gift(t) != NULL : colo_gift(t) != NULL) || is_spot) continue;
            if (t < SPECIES_IDS) from[t] = list[i];
            PUSH(t);
        }
    }
    for (int i = 0; i < dx->n; i++) {
        Species* s = &dx->sp[i];
        const char* gift = dx->xd ? xd_gift(s->id) : colo_gift(s->id);
        const char* place = NULL;
        for (int q = 0; q < nspots; q++) if (spot_ids[q] == s->id) { place = spot_places[q]; break; }
        char note[256] = "";
        if (os_has(shadow, s->id)) { s->kind = "shadow"; s->label = "Shadow"; snprintf(note, sizeof note, "A Shadow Pokémon: snag it from a trainer in the story."); }
        else if (gift) { s->kind = "gift"; s->label = "Gift"; gift_note(dx->xd, s->id, note, sizeof note); }
        else if (place) { s->kind = "wild"; s->label = "Poké Spot"; snprintf(note, sizeof note, words("Found at the %s, with Poké Snack laid out."), place); }
        else if (s->id < SPECIES_IDS && from[s->id] >= 0) {
            const Species* f = by_id(dx, from[s->id]);
            s->kind = "evolve"; s->label = "Evolution"; snprintf(note, sizeof note, words("Evolve %s to get it."), f && f->name ? game_name(f->name) : "");
        } else if (os_has(seen, s->id)) {
            s->kind = "battle"; s->label = "Battle only"; s->locked = 1;
            snprintf(note, sizeof note, "%s", dx->xd ? "Trainers use it, but XD has no way to catch one." : "Trainers use it, but this game has no way to catch one.");
        } else {
            s->kind = "hidden"; s->label = "Hidden on disc"; s->locked = 1;
            snprintf(note, sizeof note, "Its model and data are on the disc, but nothing in the game uses it. It could only arrive by trade from a Game Boy Advance game.");
        }
        if (!dx->xd && s->id == 25) snprintf(note, sizeof note, "Trainers use it. The only way to get one here is a gift held for the Japanese bonus disc.");
        if (!dx->xd && s->id == 251) snprintf(note, sizeof note, "Its model and data are on the disc. The only way to get one here is a gift held for the Japanese bonus disc, or a trade from a Game Boy Advance game.");
        s->note = strdup(note);
    }
out:
    #undef PUSH
    free(list); free(from);
}

/* Colosseum's trainers' teams (readTeams) */
/* Colosseum: every Pokémon in a trainer's party (820 teams x 6 slots at 0x91684, 0x34 bytes each) is "seen"; shadow ones go in `shadow`. */
static void colo_teams(Buf data, OSet* seen, OSet* shadow)
{
    OSet rows; os_init(&rows, 65536 + 8);
    for (u32 i = 0; i < 820; i++) {
        const u32 first = be16b(data, 0x91684 + i * 0x34 + 4);
        for (u32 slot = 0; slot < 6; slot++) os_add(&rows, (int)(first + slot));
    }
    for (int r = 0; r < rows.n; r++) {
        const int row = rows.v[r];
        if (row >= 5510) continue;
        const size_t at = 0x9e5dc + (size_t)row * 0x50;
        const int species = (int)be16b(data, at + 0x0a);
        if (!species) continue;
        os_add(seen, species);
        if (u8at(data, at + 3)) os_add(shadow, species);
    }
    os_free(&rows);
}

/* XD's decks (readDecks): which species trainers use, and the Shadow Pokémon */
typedef struct { const u8* rows; size_t n; u32 count; } Section;
static int deck_section(Disc* d, Fsys* a, const char* name, const char* tag, u8** keep, Section* out)
{
    memset(out, 0, sizeof *out);
    const FEntry* e = fsys_named(a, name);
    if (!e) return 0;
    u32 n = 0;
    u8* deck = fsys_data(d, a, e, &n);
    if (!deck) return 0;
    Buf b = { deck, n };
    int found = 0;
    for (size_t at = 0x10; at + 0x10 <= n;) {
        const u8* t = deck + at;
        const u32 size = be32b(b, at + 4), count = be32b(b, at + 8);
        if (!(t[0] == 'D' && t[1] >= 'A' && t[1] <= 'Z' && t[2] >= 'A' && t[2] <= 'Z' && t[3] >= 'A' && t[3] <= 'Z') || size < 0x10) break;
        if (!memcmp(t, tag, 4)) {
            const size_t end = at + size < n ? at + size : n;
            out->rows = deck + at + 0x10; out->n = end - (at + 0x10); out->count = count; found = 1;
        }
        at += size;
    }
    if (found) *keep = deck; else free(deck);
    return found;
}
static void xd_decks(Disc* d, OSet* seen, OSet* shadow)
{
    Fsys a;
    if (!fsys_open(d, &a, "deck_archive.fsys")) return;
    static const char* const PLAYED[5] = {"DeckData_Story.bin", "DeckData_Hundred.bin", "DeckData_Colosseum.bin", "DeckData_Virtual.bin", "DeckData_Imasugu.bin"};
    for (int i = 0; i < 5; i++) {
        u8* keep = NULL; Section s;
        if (!deck_section(d, &a, PLAYED[i], "DPKM", &keep, &s)) continue;
        Buf r = { s.rows, s.n };
        for (u32 k = 0; k < s.count; k++) { const int sp = (int)be16b(r, (size_t)k * 0x20); if (sp) os_add(seen, sp); }
        free(keep);
    }
    u8 *k1 = NULL, *k2 = NULL; Section story, dark;
    if (deck_section(d, &a, "DeckData_Story.bin", "DPKM", &k1, &story) && deck_section(d, &a, "DeckData_DarkPokemon.bin", "DDPK", &k2, &dark)) {
        Buf sr = { story.rows, story.n }, dr = { dark.rows, dark.n };
        for (u32 id = 1; id < dark.count; id++) {
            const u32 row = be16b(dr, (size_t)id * 0x18 + 6);
            const int sp = row && row < story.count ? (int)be16b(sr, (size_t)row * 0x20) : 0;
            if (sp) os_add(shadow, sp);
        }
    }
    free(k1); free(k2);
    fsys_close(&a);
}

/* by National number, ties (alternate forms) by internal id */
static int cmp_national(const void* a, const void* b)
{
    const Species *x = a, *y = b;
    return x->national != y->national ? (x->national < y->national ? -1 : 1) : (x->id < y->id ? -1 : x->id > y->id);
}

/* Reads the tables from common_rel. The Layout rows are fixed offsets of the retail discs; the final check (Bulbasaur first, base HP
 * 45) is the guard that the offsets really hit the species table. */
DexDisc* dexdisc_open(const char* iso, char* why, size_t ws)
{
    DexDisc* dx = calloc(1, sizeof *dx);
    if (!dx) { snprintf(why, ws, "out of memory"); return NULL; }
    if (!disc_open(&dx->disc, iso, why, ws)) { dexdisc_close(dx); return NULL; }
    dx->xd = !memcmp(dx->disc.id, "GXX", 3);
    Buf data;
    u8* rel = rel_data(&dx->disc, &data);
    if (!rel) { snprintf(why, ws, "the game disc has no Pokémon data"); dexdisc_close(dx); return NULL; }
    Messages msg;
    Layout L;
    OSet seen, shadow;
    os_init(&seen, 65536); os_init(&shadow, 65536);
    int spot_ids[48]; const char* spot_places[48]; int nspots = 0;
    if (dx->xd) {
        const u32 tables[1] = {0x4c5c4};
        messages_read(data, tables, 1, &msg);
        L = (Layout){ 0x280f8, 0x124, be32b(data, 0xa63ac), 0x08, 0x0a, 0x12, 0x18, 0x2c, 0x30, 0x32, 0x8e, 0xa6 };
        if (!L.count || L.count > 1024 || L.offset + (size_t)L.count * L.size > data.n) L.count = 0;
        xd_decks(&dx->disc, &seen, &shadow);
        static const u32 SPOTS[3][2] = {{0x12fc, 0xa62f8}, {0x1320, 0xa6304}, {0x1344, 0xa6310}};
        static const char* const PLACES[3] = {"Rock Poké Spot", "Oasis Poké Spot", "Cave Poké Spot"};
        for (int t = 0; t < 3; t++) {
            const u32 count = be32b(data, SPOTS[t][1]);
            for (u32 i = 0; i < count && i < 16; i++) {
                const int sp = (int)be16b(data, SPOTS[t][0] + i * 12 + 2);
                int known = 0;
                for (int q = 0; q < nspots; q++) known |= spot_ids[q] == sp;
                if (sp && !known && nspots < 48) { spot_ids[nspots] = sp; spot_places[nspots++] = PLACES[t]; }
            }
        }
    } else {
        const u32 tables[3] = {0x58044, 0x647b4, 0x76c94};
        messages_read(data, tables, 3, &msg);
        L = (Layout){ 0x121a04, 0x11c, 413, 0x0a, 0x0c, 0x12, 0x18, 0x2c, 0x30, 0x32, 0x84, 0x9c };
        colo_teams(data, &seen, &shadow);
    }
    const int ok = L.count && read_species(dx, data, &msg, &L) && dx->n && dx->sp[0].national == 1 && dx->sp[0].stats[0] == 45;
    if (ok) classify(dx, &seen, &shadow, spot_ids, spot_places, nspots);
    for (u32 a = 1; ok && a < 78; a++) {
        W w = {0};
        if (message_get(&msg, data, 3100 + a, &w)) {
            display_name(&w);
            char* u = w_take(&w);
            if (u) snprintf(dx->ability[a], sizeof dx->ability[a], "%s", u);
            free(u);
        }
        free(w.p);
    }
    free(msg.k); os_free(&seen); os_free(&shadow); free(rel);
    if (!ok) { snprintf(why, ws, "the Pokémon data on this disc isn't where it should be"); dexdisc_close(dx); return NULL; }

    /* each evolution by what it evolves into's National Pokédex number (nationalEvolutions) */
    int national[SPECIES_IDS] = {0};
    for (int i = 0; i < dx->n; i++) if (dx->sp[i].id < SPECIES_IDS) national[dx->sp[i].id] = dx->sp[i].national;
    for (int i = 0; i < dx->n; i++) {
        Species* s = &dx->sp[i];
        int k = 0;
        for (int e = 0; e < s->nevo; e++) {
            const int into = s->evo_into[e] < SPECIES_IDS ? national[s->evo_into[e]] : 0;
            if (!into) continue;
            s->evo_into[k] = into; s->evo_kind[k] = s->evo_kind[e]; s->evo_cond[k] = s->evo_cond[e]; k++;
        }
        s->nevo = k;
    }
    qsort(dx->sp, (size_t)dx->n, sizeof *dx->sp, cmp_national);
    fsys_open(&dx->disc, &dx->body, "poke_body.fsys");
    dx->sprite_bad = calloc((size_t)dx->n + 1, 1);   /* (NULL when out of memory: sprites just aren't remembered as missing) */
    return dx;
}

void dexdisc_close(DexDisc* dx)
{
    if (!dx) return;
    for (int i = 0; i < dx->n; i++) { free(dx->sp[i].name); free(dx->sp[i].note); }
    free(dx->sp); free(dx->sprite_bad); fsys_close(&dx->body); free(dx->dol); free(dx->pkx); free(dx->grp);
    disc_close(&dx->disc);
    free(dx);
}

/* Format: see dexdisc.h. Tabs and newlines inside a field are replaced by s_field so a line always has the same columns. */
char* dexdisc_text(DexDisc* dx)
{
    Str s = {0};
    for (int i = 0; i < dx->n; i++) {
        const Species* p = &dx->sp[i];
        s_fmt(&s, "P\t%d\t", p->national); s_field(&s, p->name); s_add(&s, "\t", 1);
        s_field(&s, p->types);
        s_fmt(&s, "\t%d,%d,%d,%d,%d,%d\t", p->stats[0], p->stats[1], p->stats[2], p->stats[3], p->stats[4], p->stats[5]);
        s_field(&s, p->height); s_add(&s, "\t", 1); s_field(&s, p->weight); s_add(&s, "\t", 1); s_field(&s, p->abilities);
        s_fmt(&s, "\t%s\t%s\t%d\t", p->kind, p->label, p->locked); s_field(&s, p->note); s_add(&s, "\n", 1);
        for (int e = 0; e < p->nevo; e++) {
            char text[96]; const char* note;
            describe((u32)p->evo_kind[e], (u32)p->evo_cond[e], dx->xd, p->national, text, sizeof text, &note);
            s_fmt(&s, "E\t%d\t", p->evo_into[e]); s_field(&s, text); s_add(&s, "\t", 1); s_field(&s, note); s_add(&s, "\n", 1);
        }
    }
    return s.p ? s.p : strdup("");
}

/* sp[] is sorted by national number (dexdisc_open), so the first Pokémon with one is a binary search away */
static const Species* species_of(const DexDisc* dx, int national)
{
    int lo = 0, hi = dx->n;
    while (lo < hi) { const int mid = (lo + hi) / 2; if (dx->sp[mid].national < national) lo = mid + 1; else hi = mid; }
    return lo < dx->n && dx->sp[lo].national == national ? &dx->sp[lo] : NULL;
}

int dexdisc_national(DexDisc* dx, int id)
{
    const Species* s = dx ? by_id(dx, id) : NULL;
    return s ? s->national : 0;
}
void dexdisc_evolution(int kind, int cond, char* text, size_t n, const char** note)
{
    static const char* const PORT[4] = {"Level up holding an item", "High friendship, knowing a move",
        "Level up with a certain type in the party", "Trade for a certain Pokémon"};   /* 20 to 23: the port's (host/evolutions.c) */
    if (kind >= 20 && kind < 24) { *note = NULL; snprintf(text, n, "%s", PORT[kind - 20]); return; }
    describe((u32)kind, (u32)cond, 0, 0, text, n, note);
}
const char* dexdisc_ability(const DexDisc* dx, int ability) { return dx && ability > 0 && ability < 78 ? dx->ability[ability] : ""; }

/* Colosseum: poke_body.fsys entry by the sprite id in the species row. XD: entries named body<id> (body<id>a is a second look tried when
 * the first doesn't decode). The result is an RGBA image from dexgx_standalone (dexhsd.c). Failures are remembered in sprite_bad. */
__thread int dexdisc_shiny;
int dexdisc_sprite(DexDisc* dx, int national, int* w, int* h, unsigned char** rgba)
{
    const Species* s = species_of(dx, national);
    *rgba = NULL;
    if (!s || !dx->body.file) return 0;
    u8* bad = dx->sprite_bad && !dexdisc_shiny ? &dx->sprite_bad[s - dx->sp] : NULL;
    if (bad && *bad) return 0;
    for (int attempt = 0; attempt < 2; attempt++) {
        const FEntry* e;
        if (!dx->xd) {
            if (attempt) break;
            e = fsys_id(&dx->body, s->sprite_id);
            if (!e && national == 201) e = fsys_named(&dx->body, "body201a");
        } else {
            char name[16];
            snprintf(name, sizeof name, attempt ? "body%03da" : "body%03d", s->id);
            e = fsys_named(&dx->body, name);
        }
        if (e && dexdisc_shiny) {   /* (named after it: body001_c, Unown's body201a_c) */
            char name[72];
            snprintf(name, sizeof name, "%s_c", e->name);
            e = fsys_named(&dx->body, name);
        }
        if (!e) continue;
        u32 n = 0;
        u8* file = fsys_data(&dx->disc, &dx->body, e, &n);
        if (file) *rgba = dexgx_standalone(file, n, w, h);
        free(file);
        if (*rgba || !dx->xd) break;
    }
    if (!*rgba && bad) *bad = 1;
    return *rgba != NULL;
}

/* ---- models */

/* main.dol whole (readDol), and where an address of the running game is in it (dolOffset); 0 when nowhere */
static int read_dol(DexDisc* dx)
{
    if (dx->dol) return 1;
    u8 h[0x440];
    if (!disc_read(&dx->disc, h, 0, sizeof h)) return 0;
    const u32 offset = be32b((Buf){ h, sizeof h }, 0x420);
    u8 head[0x100];
    if (!disc_read(&dx->disc, head, offset, sizeof head)) return 0;
    Buf hb = { head, sizeof head };
    u32 end = 0;
    for (int i = 0; i < 18; i++) { const u32 e = be32b(hb, (size_t)i * 4) + be32b(hb, 0x90 + (size_t)i * 4); if (e > end) end = e; }
    if (!end || end > 0x2000000) return 0;
    dx->dol = malloc(end);
    if (!dx->dol || !disc_read(&dx->disc, dx->dol, offset, end)) { free(dx->dol); dx->dol = NULL; return 0; }
    dx->ndol = end;
    return 1;
}
static u32 dol_offset(const DexDisc* dx, u32 address)
{
    Buf b = { dx->dol, dx->ndol };
    for (int i = 0; i < 18; i++) {
        const u32 start = be32b(b, 0x48 + (size_t)i * 4), size = be32b(b, 0x90 + (size_t)i * 4);
        if (size && address >= start && address < start + size) return be32b(b, (size_t)i * 4) + address - start;
    }
    return 0;
}
/* every pkx_ file by the id of its first entry (modelFiles) */
static void model_files(DexDisc* dx)
{
    if (dx->pkx_read) return;
    dx->pkx_read = 1;
    dx->pkx = calloc((size_t)(dx->disc.n ? dx->disc.n : 1), sizeof *dx->pkx);
    if (!dx->pkx) return;
    u8 head[0x200];
    for (int i = 0; i < dx->disc.n; i++) {
        const DFile* f = &dx->disc.files[i];
        if (strncmp(f->name, "pkx_", 4)) continue;
        const u32 n = f->size < sizeof head ? f->size : (u32)sizeof head;
        if (!disc_read(&dx->disc, head, f->offset, n)) continue;
        Buf h = { head, n };
        if (n < 0x40 || memcmp(head, "FSYS", 4)) continue;
        const u32 table = be32b(h, 0x18);
        if ((size_t)table + 4 > n) continue;
        const u32 list = be32b(h, table);
        if ((size_t)list + 4 > n) continue;
        const u32 record = be32b(h, list);
        if ((size_t)record + 4 > n) continue;
        dx->pkx[dx->npkx].id = be32b(h, record); dx->pkx[dx->npkx].file = i; dx->npkx++;
    }
}
static const char* model_file(const DexDisc* dx, u32 id)
{
    const char* found = NULL;
    for (int i = 0; i < dx->npkx; i++) if (dx->pkx[i].id == id) found = dx->disc.files[dx->pkx[i].file].name;
    return found;
}

/* XD's .pkx as Colosseum's (xd-disc.js colosseumPkx), malloc'd */
static u8* colosseum_pkx(const u8* x, size_t n, size_t* out_n)
{
    enum { X_HEAD = 0x84, C_HEAD = 0x40, SLOT = 0xd0, SHINY = 0x14, PARTS = 0x1c, PART = 19 };
    Buf b = { x, n };
    if (n < X_HEAD) return NULL;
    #define A32(v) (((v) + 31) & ~(size_t)31)
    const u32 dat = be32b(b, 0), gpt = be32b(b, 8), count = be32b(b, 0x10);
    const size_t head = A32(X_HEAD + (size_t)count * SLOT), dat_at = head + A32(gpt);
    if (count > 32 || dat_at + dat > n) return NULL;
    const size_t slots = C_HEAD + A32(dat) + A32(gpt), shiny = slots + A32((size_t)count * SLOT);
    u8* out = calloc(shiny + SHINY, 1);
    if (!out) return NULL;
    #define PUT32(at, v) do { const u32 v_ = (u32)(v); out[at] = (u8)(v_ >> 24); out[(at) + 1] = (u8)(v_ >> 16); out[(at) + 2] = (u8)(v_ >> 8); out[(at) + 3] = (u8)v_; } while (0)
    PUT32(0, dat); PUT32(4, gpt); PUT32(8, count);
    memcpy(out + 0x0c, x + 0x14, 4);
    PUT32(0x10, 5); PUT32(0x14, 0x80000000u);
    for (int k = 0; k < 3; k++) PUT32(0x18 + k * 4, x[PARTS + k * PART] ? (u32)x[PARTS + k * PART + 18] : 0xffffffffu);
    memcpy(out + C_HEAD, x + dat_at, dat);
    if (head + gpt <= n) memcpy(out + C_HEAD + A32(dat), x + head, gpt);
    for (u32 i = 0; i < count; i++) {
        const size_t from = X_HEAD + (size_t)i * SLOT, to = slots + (size_t)i * SLOT;
        memcpy(out + to, x + from, SLOT);
        for (int t = 0; t < 4; t++) {
            const u32 v = be32b(b, from + 0x10 + t * 4); float f; memcpy(&f, &v, 4);
            const double r = floor((double)f * 60 + 0.5);   /* Math.round(), then >>> 0 */
            PUT32(to + 0x10 + t * 4, isfinite(r) ? (u32)(int64_t)fmod(r, 4294967296.0) : 0);
        }
        const u32 motions = be32b(b, from + 4) < 8 ? be32b(b, from + 4) : 8;
        for (u32 k = 0; k < motions; k++) PUT32(to + 0x8c + k * 8, be32b(b, from + 0x8c + k * 8) ? 0 : 1);
    }
    memcpy(out + shiny, x + 0x70, 0x10);
    out[shiny + 0x10] = x[0x83]; out[shiny + 0x11] = x[0x80]; out[shiny + 0x12] = x[0x81]; out[shiny + 0x13] = x[0x82];
    #undef PUT32
    #undef A32
    *out_n = shiny + SHINY;
    return out;
}

/* the stem of a species' own model (formsOf: its first look), into stem; 0 when it has none */
static int model_stem(DexDisc* dx, const Species* s, char* stem, size_t n)
{
    char name[64];
    if (s->national == 201) {   /* Unown: its letters, each a file of its own */
        static const char* const L[28] = {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t",
            "u", "v", "w", "x", "y", "z", "ex", "qu"};
        for (int i = 0; i < 28; i++) {
            snprintf(name, sizeof name, "pkx_unknown_%s.fsys", L[i]);
            if (disc_file(&dx->disc, name)) { snprintf(stem, n, "unknown_%s", L[i]); return 1; }
        }
        return 0;
    }
    if (!read_dol(dx)) return 0;
    model_files(dx);
    Buf dol = { dx->dol, dx->ndol };
    const char* file = NULL;
    if (dx->xd) {
        const u32 table = dol_offset(dx, 0x8040d0a8), at_count = dol_offset(dx, 0x804e84f8);
        if (!table || !at_count) return 0;
        if (s->model < be32b(dol, at_count)) file = model_file(dx, be32b(dol, table + (size_t)s->model * 8 + 4));
    } else {
        const u32 table = dol_offset(dx, 0x80370bd0);
        if (!table) return 0;
        file = model_file(dx, be32b(dol, table + (size_t)s->model * 12 + 4));
    }
    if (!file) return 0;
    const size_t len = strlen(file);
    if (len < 9 || strcmp(file + len - 5, ".fsys")) return 0;
    snprintf(stem, n, "%.*s", (int)(len - 9), file + 4);
    return 1;
}

/* The archive of the look asked for (dexdisc_shiny): pkx_<stem>.fsys, or its shiny one's; filter: 1 when the shiny look is
 * the usual model drawn with its filter. 0 with why. */
static int model_archive(DexDisc* dx, int national, char* name, size_t nn, int* filter, char* why, size_t ws)
{
    const Species* s = species_of(dx, national);
    char stem[64];
    *filter = 0;
    if (!s || !model_stem(dx, s, stem, sizeof stem)) { snprintf(why, ws, "it has no model on this disc"); return 0; }
    if (dexdisc_shiny) {
        snprintf(name, nn, "pkx_rare_%s.fsys", stem);
        if (disc_file(&dx->disc, name)) return 1;
        snprintf(name, nn, "pkx_%s_c.fsys", stem);
        if (disc_file(&dx->disc, name)) return 1;
        *filter = 1;
    }
    snprintf(name, nn, "pkx_%s.fsys", stem);
    return 1;
}
unsigned char* dexdisc_model_archive(DexDisc* dx, int national, char* name, size_t nn, size_t* size, char* why, size_t ws)
{
    int filter;
    if (!model_archive(dx, national, name, nn, &filter, why, ws)) return NULL;
    const DFile* f = disc_file(&dx->disc, name);
    u8* data = f && f->size ? malloc(f->size) : NULL;
    if (!data || !disc_read(&dx->disc, data, f->offset, f->size)) { free(data); snprintf(why, ws, "its model file can't be read"); return NULL; }
    *size = f->size;
    return data;
}

/* A Pokémon's model file as a Colosseum-layout pkx (XD's made Colosseum's), malloc'd; NULL with why. filter: as model_archive's. */
static u8* species_pkx(DexDisc* dx, int national, size_t* pn_out, int* filter, char* why, size_t ws)
{
    char name[80];
    if (!model_archive(dx, national, name, sizeof name, filter, why, ws)) return NULL;
    Fsys a;
    if (!fsys_open(&dx->disc, &a, name) || !a.n) { fsys_close(&a); snprintf(why, ws, "its model file can't be read"); return NULL; }
    u32 n = 0;
    u8* pkx = fsys_data(&dx->disc, &a, &a.e[0], &n);
    fsys_close(&a);
    if (!pkx) { snprintf(why, ws, "its model file can't be read"); return NULL; }
    size_t pn = n;
    if (dx->xd) {
        u8* c = colosseum_pkx(pkx, n, &pn);
        free(pkx);
        if (!c) { snprintf(why, ws, "its model file is damaged"); return NULL; }
        pkx = c;
    }
    *pn_out = pn;
    return pkx;
}

unsigned char* dexdisc_model(DexDisc* dx, int national, size_t* size, char* why, size_t ws)
{
    size_t pn = 0;
    int filter;
    u8* pkx = species_pkx(dx, national, &pn, &filter, why, ws);
    if (!pkx) return NULL;
    dexhsd_shiny = filter;
    u8* out = dexhsd_payload(pkx, pn, size, why, ws);
    dexhsd_shiny = 0;
    free(pkx);
    return out;
}

unsigned char* dexdisc_model_walk(DexDisc* dx, int national, const DexWalk* walks, int run, size_t* size, char* why, size_t ws)
{
    size_t pn = 0;
    int filter;
    u8* pkx = species_pkx(dx, national, &pn, &filter, why, ws);
    if (!pkx) return NULL;
    int joints = 0, frames = 0;
    u8* out = NULL;
    if (!dexhsd_joint_count(pkx, pn, &joints)) snprintf(why, ws, "its model's joints can't be read");
    else {
        float* values = dexwalk_values(walks, national, run, joints, &frames, why, ws);
        dexhsd_shiny = filter;
        if (values) out = dexhsd_payload_with_values_nj(pkx, pn, values, frames, joints, size, why, ws);
        dexhsd_shiny = 0;
        free(values);
    }
    free(pkx);
    return out;
}

static void put_be32(u8* p, u32 value)
{
    p[0] = (u8)(value >> 24); p[1] = (u8)(value >> 16); p[2] = (u8)(value >> 8); p[3] = (u8)value;
}

unsigned char* dexdisc_model_pkx(DexDisc* dx, const char* file, uint32_t id, int has_entry, size_t* size, char* why, size_t ws)
{
    Fsys archive;
    if (!fsys_open(&dx->disc, &archive, file) || !archive.n) {
        fsys_close(&archive);
        snprintf(why, ws, words("the model archive %s can't be read"), file);
        return NULL;
    }
    const FEntry* entry = &archive.e[0];
    if (has_entry) {
        entry = NULL;
        for (int i = 0; i < archive.n; i++) if (archive.e[i].id == id) { entry = &archive.e[i]; break; }
    }
    u32 n = 0;
    u8* data = entry ? fsys_data(&dx->disc, &archive, entry, &n) : NULL;
    fsys_close(&archive);
    if (!data) {
        snprintf(why, ws, "the model entry can't be read");
        return NULL;
    }

    u8* pkx = data;
    size_t pkx_size = n;
    if (has_entry) {
        if ((size_t)n > SIZE_MAX - 0x40) { free(data); snprintf(why, ws, "the model is too large"); return NULL; }
        pkx = calloc(1, 0x40 + (size_t)n);
        if (!pkx) { free(data); snprintf(why, ws, "out of memory"); return NULL; }
        put_be32(pkx, n);
        memcpy(pkx + 0x40, data, n);
        free(data);
        pkx_size = 0x40 + (size_t)n;
    } else if (dx->xd) {
        pkx = colosseum_pkx(data, n, &pkx_size);
        free(data);
        if (!pkx) { snprintf(why, ws, "the model is damaged"); return NULL; }
    }
    *size = pkx_size;
    return pkx;
}

unsigned char* dexdisc_hero_model(DexDisc* dx, int hero, int stand, size_t* size, char* why, size_t ws)
{
    if (!dx || hero < 0 || hero >= COLO_HERO_COLOR_HERO_COUNT || !size) {
        snprintf(why, ws, "the hero model can't be selected");
        return NULL;
    }
    const ColoHeroColorModel* model = stand ? (dx->xd ? &colo_hero_colors[hero].stand_xd : &colo_hero_colors[hero].stand_colosseum)
        : dx->xd ? &colo_hero_colors[hero].preview_xd : &colo_hero_colors[hero].preview_colosseum;
    if (!model->file[0]) {
        snprintf(why, ws, "this hero has no model on this disc");
        return NULL;
    }
    size_t pkx_size = 0;
    u8* pkx = dexdisc_model_pkx(dx, model->file, model->entry, model->has_entry, &pkx_size, why, ws);
    if (!pkx) return NULL;

    u8* payload = dexhsd_payload(pkx, pkx_size, size, why, ws);
    free(pkx);
    return payload;
}

/* ---- Story editor portraits (trainerfaces.h): a trainer's battle model, as story-edits.js trainerModels + readTrainer */

/* The model number's archive: main.dol's table (Colosseum 76 rows of 12 bytes at 0x80370840, XD 68 of 8 at 0x8040ce88) names
 * a group, the pkx_ file whose header (+8) holds it is the model. The clip baked is the first battle slot's (the idle, what
 * readTrainer holds at its first frame), else the model's opening one. Malloc'd dexhsd payload; NULL with why. */
static const char* trainer_file(DexDisc* dx, int model, char* why, size_t ws)
{
    if (!dx || model <= 0) { snprintf(why, ws, "this trainer has no model"); return NULL; }
    const int count = dx->xd ? 68 : 76, row = dx->xd ? 8 : 12;
    if (!read_dol(dx)) { snprintf(why, ws, "main.dol can't be read"); return NULL; }
    const u32 table = dol_offset(dx, dx->xd ? 0x8040ce88u : 0x80370840u);
    if (!table || model >= count || (size_t)table + (size_t)count * row > dx->ndol) { snprintf(why, ws, "this trainer's model isn't on this disc"); return NULL; }
    const u32 group = be32b((Buf){ dx->dol, dx->ndol }, table + (size_t)model * row);
    if (!dx->grp_read) {
        dx->grp_read = 1;
        dx->grp = calloc((size_t)(dx->disc.n ? dx->disc.n : 1), sizeof *dx->grp);
        u8 head[0x10];
        for (int i = 0; dx->grp && i < dx->disc.n; i++) {
            const DFile* f = &dx->disc.files[i];
            const size_t len = strlen(f->name);
            if (strncmp(f->name, "pkx_", 4) || len < 5 || strcmp(f->name + len - 5, ".fsys") || f->size < 0x60) continue;
            if (!disc_read(&dx->disc, head, f->offset, sizeof head) || memcmp(head, "FSYS", 4)) continue;
            dx->grp[dx->ngrp].id = be32b((Buf){ head, sizeof head }, 8); dx->grp[dx->ngrp].file = i; dx->ngrp++;
        }
    }
    const char* file = NULL;
    for (int i = 0; i < dx->ngrp; i++) if (dx->grp[i].id == group) file = dx->disc.files[dx->grp[i].file].name;   /* (the last, as the Map's set) */
    if (!file) snprintf(why, ws, "this trainer's model isn't on this disc");
    return file;
}

unsigned char* dexdisc_trainer_model(DexDisc* dx, int model, size_t* size, char* why, size_t ws)
{
    const char* file = trainer_file(dx, model, why, ws);
    return file ? dexdisc_idle_model(dx, file, size, why, ws) : NULL;
}

unsigned char* dexdisc_idle_model(DexDisc* dx, const char* file, size_t* size, char* why, size_t ws)
{
    size_t pkx_n = 0;
    u8* pkx = dexdisc_model_pkx(dx, file, 0, 0, &pkx_n, why, ws);
    if (!pkx) return NULL;
    const int before = dexhsd_force_clip;
    dexhsd_force_clip = -1;
    u8* payload = dexhsd_payload(pkx, pkx_n, size, why, ws);   /* (this notes the model's motion slots) */
    if (payload && dexhsd_slot_count > 0 && dexhsd_slot_clip[0] >= 0) {
        free(payload);
        dexhsd_force_clip = dexhsd_slot_clip[0];
        payload = dexhsd_payload(pkx, pkx_n, size, why, ws);
    }
    dexhsd_force_clip = before;
    free(pkx);
    return payload;
}

/* (herofiles.c: the XD heroes' battle models) */
unsigned char* dexdisc_colosseum_pkx(const unsigned char* x, size_t n, size_t* out_n) { return colosseum_pkx(x, n, out_n); }
