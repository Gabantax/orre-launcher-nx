/* A Story editor version as the PC launcher's own file (story-edits.js exportVersion and importVersion, main.js's JSON), so
 * that files go both ways. Apart from storyedit.c: the only JSON it needs. (model/glbimport.c's reader belongs to its
 * arena and fails by longjmp with a model's messages.) Test: launcher/test/storyshare-test.sh, against the PC's code. */
#include "storyedit.h"
#include "randseed.h"   /* (the blanks JS's trim() drops) */
#include "words.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------------------------------------------------------------- writing: JSON.stringify(value, null, 1) */
typedef struct { char* s; size_t n, cap; int bad, depth, first; } Out;
static void put(Out* o, const char* s, size_t l)
{
    if (o->bad) return;
    if (o->n + l + 1 > o->cap) {
        size_t cap = o->cap ? o->cap * 2 : 8192;
        while (cap < o->n + l + 1) cap *= 2;
        char* g = realloc(o->s, cap);
        if (!g) { o->bad = 1; return; }
        o->s = g; o->cap = cap;
    }
    memcpy(o->s + o->n, s, l);
    o->s[o->n += l] = 0;
}
static void string(Out* o, const char* s)
{
    put(o, "\"", 1);
    for (; *s; s++) {
        char b[8];
        if (*s == '"' || *s == '\\') { b[0] = '\\'; b[1] = *s; put(o, b, 2); }
        else if ((unsigned char)*s < 32) put(o, b, (size_t)snprintf(b, sizeof b, "\\u%04x", *s));
        else put(o, s, 1);
    }
    put(o, "\"", 1);
}
/* the next value's place: its comma, line and key (NULL in a list) */
static void next(Out* o, const char* key)
{
    put(o, o->first ? "\n" : ",\n", o->first ? 1 : 2);
    o->first = 0;
    for (int i = 0; i < o->depth; i++) put(o, " ", 1);
    if (key) { string(o, key); put(o, ": ", 2); }
}
static void begin(Out* o, char c) { put(o, &c, 1); o->depth++; o->first = 1; }
static void end(Out* o, char c)
{
    o->depth--;
    if (!o->first) { put(o, "\n", 1); for (int i = 0; i < o->depth; i++) put(o, " ", 1); }
    put(o, &c, 1);
    o->first = 0;
}
static void number(Out* o, const char* key, int v) { char b[16]; next(o, key); put(o, b, (size_t)snprintf(b, sizeof b, "%d", v)); }
static void number_or_null(Out* o, const char* key, int v) { if (v < 0) { next(o, key); put(o, "null", 4); } else number(o, key, v); }
static void text(Out* o, const char* key, const char* v) { next(o, key); string(o, v); }
static void numbers(Out* o, const char* key, const int16_t* v, int n) { next(o, key); begin(o, '['); for (int i = 0; i < n; i++) number(o, NULL, v[i]); end(o, ']'); }
static const char* id_key(int id) { static char b[16]; snprintf(b, sizeof b, "%d", id); return b; }

static void member(Out* o, const SeData* d, const SeMember* m)   /* (after next(): normalizeMember's fields in its order) */
{
    begin(o, '{');
    number(o, "species", m->species); number(o, "level", m->level); number(o, "item", m->item);
    numbers(o, "moves", m->moves, 4);
    number_or_null(o, "ability", m->ability); number_or_null(o, "nature", m->nature); number_or_null(o, "gender", m->gender);
    if (m->has_ivs) numbers(o, "ivs", m->ivs, 6); else { next(o, "ivs"); put(o, "null", 4); }
    numbers(o, "evs", m->evs, 6);
    if (m->shiny) { next(o, "shiny"); put(o, "true", 4); }
    if (m->shadow) number(o, "shadow", m->shadow);
    if (m->add_shadow) { next(o, "addShadow"); put(o, "true", 4); }
    if (d->xd && m->has_sm) numbers(o, "shadowMoves", m->sm, 4);
    end(o, '}');
}

static int price_cmp(const void* a, const void* b) { return ((const SePrice*)a)->item - ((const SePrice*)b)->item; }
char* se_export_text(const SeData* d, const SeVersion* from, long long now_ms)
{
    SeVersion* v = se_version_copy(d, from, from->name);   /* (normalizeVersion first, as the PC does) */
    if (!v) return NULL;
    se_normalize_version(d, v);
    Out o = {0};
    begin(&o, '{');
    text(&o, "format", "orre-story-edits");
    number(&o, "formatVersion", 1);
    text(&o, "game", d->game);
    text(&o, "name", v->name);
    char when[40];
    const time_t sec = (time_t)(now_ms / 1000);
    struct tm tm;
    gmtime_r(&sec, &tm);
    const size_t l = strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", &tm);
    snprintf(when + l, sizeof when - l, ".%03dZ", (int)(now_ms % 1000));
    text(&o, "exported", when);
    next(&o, "trainers"); begin(&o, '{');
    for (int t = 0; t < d->ntrainers; t++) {
        if (!v->has_team[t]) continue;
        next(&o, d->trainers[t].key); begin(&o, '[');
        for (int k = 0; k < SE_TEAM; k++) {
            const SeMember* m = &v->teams[t][k];
            next(&o, NULL);
            if (m->species) member(&o, d, m);
            else if (m->shadow) { begin(&o, '{'); number(&o, "shadow", m->shadow); end(&o, '}'); }
            else put(&o, "null", 4);
        }
        end(&o, ']');
    }
    end(&o, '}');
    /* (the rest by number, rising, as JS keeps such keys) */
    next(&o, "shadows"); begin(&o, '{');
    for (int id = 1; id < SE_MAX_SHADOW_ID; id++) if (v->has_shadow[id]) { next(&o, id_key(id)); member(&o, d, &v->shadows[id]); }
    end(&o, '}');
    next(&o, "shops"); begin(&o, '{');
    for (int id = 0; id < SE_MAX_SHOPS; id++) {
        if (!v->has_shop[id]) continue;
        next(&o, id_key(id)); begin(&o, '[');
        for (int k = 0; k < v->shop_n[id]; k++) number(&o, NULL, v->shop_items[id][k]);
        end(&o, ']');
    }
    end(&o, '}');
    next(&o, "prices"); begin(&o, '{');
    if (v->nprices) qsort(v->prices, (size_t)v->nprices, sizeof *v->prices, price_cmp);
    for (int k = 0; k < v->nprices; k++) {
        next(&o, id_key(v->prices[k].item)); begin(&o, '{');
        number(&o, "price", v->prices[k].price); number(&o, "coupons", v->prices[k].coupons);
        end(&o, '}');
    }
    end(&o, '}');
    next(&o, "quotes"); begin(&o, '{');
    for (int t = 0; t < d->ntrainers; t++) {
        if (!se_quoted(v, t)) continue;
        next(&o, d->trainers[t].key); begin(&o, '[');
        for (int slot = 0; slot < 3; slot++) text(&o, NULL, se_quote_of(v, t, slot));
        end(&o, ']');
    }
    end(&o, '}');
    next(&o, "spots"); begin(&o, '{');
    for (int id = 0; id < SE_MAX_SPOT; id++) {
        if (!v->spot_n[id]) continue;
        next(&o, id_key(id)); begin(&o, '[');
        for (int k = 0; k < v->spot_n[id]; k++) { next(&o, NULL); begin(&o, '{'); number(&o, "species", v->spot_species[id][k]); end(&o, '}'); }
        end(&o, ']');
    }
    end(&o, '}');
    next(&o, "chests"); begin(&o, '{');
    for (int id = 0; id < SE_MAX_CHEST; id++) if (v->chest_item[id]) {
        next(&o, id_key(id)); begin(&o, '{'); number(&o, "item", v->chest_item[id]); number(&o, "count", v->chest_count[id]); end(&o, '}');
    }
    end(&o, '}');
    next(&o, "tms"); begin(&o, '{');
    for (int id = 1; id < SE_MAX_TM; id++) if (v->tm_move[id]) number(&o, id_key(id), v->tm_move[id]);
    end(&o, '}');
    end(&o, '}');
    se_version_free(v);
    if (o.bad) { free(o.s); return NULL; }
    return o.s;
}
/* name.replace(/[^\w\- ]+/g, '').trim().replace(/\s+/g, '-') || 'story-edits', and the game's ending */
void se_export_name(const char* name, const char* game, char* out, size_t n)
{
    char safe[SE_NAME];
    size_t l = 0;
    int gap = 0;
    for (; *name; name++) {
        const char c = *name;
        if (c == ' ') { gap = l > 0; continue; }
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '-')) continue;
        if (l + 3 > sizeof safe) break;
        if (gap) safe[l++] = '-';
        gap = 0;
        safe[l++] = c;
    }
    safe[l] = 0;
    snprintf(out, n, "%s.%s-edits.json", l ? safe : "story-edits", game);
}

/* ---------------------------------------------------------------- reading: JSON.parse */
enum { NUL, NO, YES, NUMBER, STRING, ARRAY, OBJECT };
typedef struct Val { int type, n; double num; char* str; char* key; struct Val* first; struct Val* next; } Val;
typedef struct { char* p; char* end; Val* pool; int used, cap; } In;   /* (strings are unescaped in place) */

static void blank(In* in) { while (in->p < in->end && strchr(" \t\n\r", *in->p) && *in->p) in->p++; }
static int hex4(const char* p, unsigned* u)
{
    *u = 0;
    for (int i = 0; i < 4; i++) {
        const char c = p[i];
        const int v = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
        if (v < 0) return 0;
        *u = *u << 4 | (unsigned)v;
    }
    return 1;
}
static char* read_string(In* in)
{
    if (in->p >= in->end || *in->p != '"') return NULL;
    char* s = ++in->p, *w = s;
    while (in->p < in->end && *in->p != '"') {
        if ((unsigned char)*in->p < 32) return NULL;
        if (*in->p != '\\') { *w++ = *in->p++; continue; }
        if (++in->p >= in->end) return NULL;
        const char c = *in->p++;
        const char* at;
        if (c != 'u') {
            for (at = "\"\"\\\\//b\bf\fn\nr\rt\t"; *at && *at != c; at += 2) {}
            if (!*at) return NULL;
            *w++ = at[1];
            continue;
        }
        unsigned u, lo;
        if (in->end - in->p < 4 || !hex4(in->p, &u)) return NULL;
        in->p += 4;
        if (u >= 0xd800 && u < 0xdc00 && in->end - in->p >= 6 && in->p[0] == '\\' && in->p[1] == 'u' && hex4(in->p + 2, &lo) && lo >= 0xdc00 && lo < 0xe000) {
            u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
            in->p += 6;
        }
        if (!u || (u >= 0xd800 && u < 0xe000)) continue;   /* (no letter: a NUL would end the text here, half a pair is none) */
        if (u < 0x80) *w++ = (char)u;
        else if (u < 0x800) { *w++ = (char)(0xc0 | u >> 6); *w++ = (char)(0x80 | (u & 63)); }
        else if (u < 0x10000) { *w++ = (char)(0xe0 | u >> 12); *w++ = (char)(0x80 | (u >> 6 & 63)); *w++ = (char)(0x80 | (u & 63)); }
        else { *w++ = (char)(0xf0 | u >> 18); *w++ = (char)(0x80 | (u >> 12 & 63)); *w++ = (char)(0x80 | (u >> 6 & 63)); *w++ = (char)(0x80 | (u & 63)); }
    }
    if (in->p >= in->end) return NULL;
    in->p++;
    *w = 0;
    return s;
}
static Val* read_value(In* in, int depth)
{
    blank(in);
    if (depth > 32 || in->used >= in->cap || in->p >= in->end) return NULL;
    Val* v = &in->pool[in->used++];
    memset(v, 0, sizeof *v);
    const char c = *in->p;
    static const struct { const char* word; int type; } WORDS[] = {{"null", NUL}, {"false", NO}, {"true", YES}};
    for (int i = 0; i < 3; i++) {
        const size_t l = strlen(WORDS[i].word);
        if ((size_t)(in->end - in->p) >= l && !memcmp(in->p, WORDS[i].word, l)) { v->type = WORDS[i].type; in->p += l; return v; }
    }
    if (c == '"') { v->type = STRING; v->str = read_string(in); return v->str ? v : NULL; }
    if (c == '[' || c == '{') {
        const char close = c == '[' ? ']' : '}';
        v->type = c == '[' ? ARRAY : OBJECT;
        in->p++;
        blank(in);
        if (in->p < in->end && *in->p == close) { in->p++; return v; }
        for (Val** at = &v->first;; at = &(*at)->next) {
            char* key = NULL;
            blank(in);
            if (v->type == OBJECT) {
                if (!(key = read_string(in))) return NULL;
                blank(in);
                if (in->p >= in->end || *in->p++ != ':') return NULL;
            }
            Val* item = read_value(in, depth + 1);
            if (!item) return NULL;
            item->key = key;
            *at = item;
            v->n++;
            blank(in);
            if (in->p >= in->end) return NULL;
            if (*in->p == ',') { in->p++; continue; }
            if (*in->p++ != close) return NULL;
            return v;
        }
    }
    if (c != '-' && (c < '0' || c > '9')) return NULL;
    char* stop;
    v->type = NUMBER;
    v->num = strtod(in->p, &stop);   /* (the text is NUL-terminated) */
    if (stop == in->p || stop > in->end || !isfinite(v->num)) return NULL;
    in->p = stop;
    return v;
}
static const Val* at_key(const Val* o, const char* key)   /* (the last of its name, as JSON.parse keeps it) */
{
    const Val* found = NULL;
    if (o && o->type == OBJECT) for (const Val* v = o->first; v; v = v->next) if (!strcmp(v->key, key)) found = v;
    return found;
}
static const Val* at_index(const Val* a, int i)
{
    const Val* v = a && a->type == ARRAY ? a->first : NULL;
    while (v && i-- > 0) v = v->next;
    return v;
}
static const Val* fields_of(const Val* v) { return v && v->type == OBJECT ? v->first : NULL; }
static int is_true(const Val* v) { return v && v->type == YES; }
static int truthy(const Val* v) { return v && (v->type >= ARRAY || v->type == YES || (v->type == NUMBER && v->num != 0) || (v->type == STRING && v->str[0])); }
/* story-edits.js int(): Number(value) when it is a whole number between the two, else the fallback */
static int whole(const Val* v, int low, int high, int fallback)
{
    double x;
    if (!v || v->type >= ARRAY) return v && v->type == ARRAY && !v->n && low <= 0 ? 0 : fallback;   /* (Number([]) is 0) */
    if (v->type == NUMBER) x = v->num;
    else if (v->type != STRING) x = v->type == YES;
    else {
        char* stop;
        const char* s = v->str + strspn(v->str, " \t\r\n\v\f");
        x = *s ? strtod(s, &stop) : 0;
        if (*s && (stop == s || stop[strspn(stop, " \t\r\n\v\f")])) return fallback;
    }
    return x >= low && x <= high && x == floor(x) ? (int)x : fallback;
}
static int number_key(const char* key, int max)   /* a key as JS writes the number, or -1 */
{
    char b[16];
    const long v = strtol(key, NULL, 10);
    if (v < 0 || v > max) return -1;
    snprintf(b, sizeof b, "%ld", v);
    return strcmp(b, key) ? -1 : (int)v;
}
static int stats(const Val* v, int high, int16_t out[6])   /* 1: a list of six */
{
    memset(out, 0, 6 * sizeof *out);
    if (!v || v->type != ARRAY || v->n != 6) return 0;
    for (int i = 0; i < 6; i++) out[i] = (int16_t)whole(at_index(v, i), 0, high, 0);
    return 1;
}
/* normalizeMember: 0 refused (no Pokémon this data knows) */
static int read_member(const SeData* d, const Val* v, int shadow, SeMember* m)
{
    memset(m, 0, sizeof *m);
    m->ability = m->nature = m->gender = -1;
    if (!v || v->type < ARRAY) return 0;
    const int species = se_member_species(d, whole(at_key(v, "species"), 1, 0xffff, 0)), item = whole(at_key(v, "item"), 0, 0xffff, 0);
    if (!se_species(d, species)) return 0;
    m->species = (int16_t)species;
    m->item = (int16_t)(se_item(d, item) ? item : 0);
    m->level = (int16_t)whole(at_key(v, "level"), 1, 100, 5);
    m->has_sm = 1;
    for (int k = 0; k < 4; k++) {
        const int move = whole(at_index(at_key(v, "moves"), k), 0, 0xffff, 0), sm = whole(at_index(at_key(v, "shadowMoves"), k), 0, 0xffff, 0);
        m->moves[k] = (int16_t)(se_move(d, move) ? move : 0);
        m->sm[k] = (int16_t)(se_move(d, sm) ? sm : 0);
    }
    const Val* a = at_key(v, "ability"), *n = at_key(v, "nature"), *g = at_key(v, "gender"), *ivs = at_key(v, "ivs");
    m->ability = (int16_t)(a && a->type == NUL && d->ability_random ? -1 : whole(a, 0, 2, 0));
    m->nature = (int16_t)(!n || n->type == NUL ? -1 : whole(n, 0, 24, -1));
    m->gender = (int16_t)(!g || g->type == NUL ? -1 : whole(g, 0, 2, -1));
    m->has_ivs = !(ivs && ivs->type == NUL && d->iv_random);
    stats(ivs, 31, m->ivs);
    stats(at_key(v, "evs"), d->ev_max, m->evs);
    m->shiny = !shadow && !truthy(at_key(v, "addShadow")) && is_true(at_key(v, "shiny"));
    m->add_shadow = !shadow && is_true(at_key(v, "addShadow"));
    se_normalize_member(d, m, shadow);
    return 1;
}
static int has_pack(const Val* v) { const Val* p = at_key(v, "pack"); return p && p->type == STRING; }

/* normalizeVersion, and what story-data.js importVersion does with a Pokémon only the PC has: the disc's stays in its place.
 * 0: no memory */
static int read_version(const SeData* d, const Val* in, SeVersion* v)
{
    uint8_t* lost = calloc((size_t)d->ntrainers + 1, 1);   /* by trainer: the places of those */
    if (!lost) return 0;
    for (const Val* e = fields_of(at_key(in, "trainers")); e; e = e->next) {
        const int t = se_trainer(d, e->key);
        if (t < 0 || e->type != ARRAY || e->n != SE_TEAM) continue;
        v->has_team[t] = 1;
        lost[t] = 0;
        for (int k = 0; k < SE_TEAM; k++) {
            const SeMember* disc = &d->trainers[t].team[k];
            const Val* slot = at_index(e, k);
            if (disc->species && disc->shadow) continue;   /* (se_normalize_version puts its place) */
            if ((!read_member(d, slot, 0, &v->teams[t][k]) || has_pack(slot)) && slot->type >= ARRAY) lost[t] |= (uint8_t)(1 << k);
        }
    }
    for (const Val* e = fields_of(at_key(in, "shadows")); e; e = e->next) {
        const int id = number_key(e->key, SE_MAX_SHADOW_ID - 1);
        if (id > 0 && se_shadow(d, id) && !has_pack(e)) v->has_shadow[id] = (uint8_t)read_member(d, e, id, &v->shadows[id]);
    }
    for (const Val* e = fields_of(at_key(in, "shops")); e; e = e->next) {
        const int id = number_key(e->key, SE_MAX_SHOPS - 1);
        if (id < 0 || id >= d->nshops || e->type != ARRAY) continue;
        v->has_shop[id] = 1;
        v->shop_n[id] = 0;
        for (const Val* i = e->first; i && v->shop_n[id] < SE_MAX_SHOP_ITEMS; i = i->next) {
            const int item = whole(i, 1, 0xffff, 0);
            int skip = !se_item(d, item);
            for (int j = 0; j < v->shop_n[id]; j++) skip |= v->shop_items[id][j] == item;
            if (!skip) v->shop_items[id][v->shop_n[id]++] = (uint16_t)item;
        }
    }
    for (const Val* e = fields_of(at_key(in, "prices")); e; e = e->next) {
        const SeItem* it = se_item(d, number_key(e->key, 0xffff));
        if (it && e->type >= ARRAY) se_set_price(d, v, it->id, whole(at_key(e, "price"), 0, 0xffff, it->price), whole(at_key(e, "coupons"), 0, 0xffff, it->coupons));
    }
    for (const Val* e = fields_of(at_key(in, "quotes")); e; e = e->next) {
        const int t = se_trainer(d, e->key);
        for (int slot = 0; t >= 0 && slot < 3; slot++) { const Val* q = at_index(e, slot); se_quote_set(d, v, t, slot, q && q->type == STRING ? q->str : ""); }
    }
    for (int i = 0; i < d->nspots; i++) {
        const Val* e = at_key(at_key(in, "spots"), id_key(d->spots[i].id));
        if (!e || e->type != ARRAY || !d->xd) continue;
        int k = 0;
        for (const Val* p = e->first; p && k < SE_MAX_VISITORS; p = p->next, k++) {
            const int species = whole(at_key(p, "species"), 1, 4095, 0);
            if (!has_pack(p) && se_species(d, species)) se_spot_add(d, v, i, species);
        }
    }
    for (int i = 0; i < d->nchests; i++) {
        const Val* e = at_key(at_key(in, "chests"), id_key(d->chests[i].id));
        const int item = whole(at_key(e, "item"), 1, 0xffff, 0), count = whole(at_key(e, "count"), 1, 99, 0);
        if (item && count && se_chest_chestable(se_item(d, item))) se_chest_set(d, v, i, item, count);
    }
    for (int i = 0; i < d->ntms; i++) {
        const int move = whole(at_key(at_key(in, "tms"), id_key(d->tms[i].id)), 1, 0xffff, 0);
        const SeMove* m = se_move(d, move);
        if (m && !m->shadow) se_tm_set(d, v, i, move);
    }
    se_normalize_version(d, v);
    for (int t = 0; t < d->ntrainers; t++)
        for (int k = 0; k < SE_TEAM; k++) if (lost[t] & (1 << k)) { v->teams[t][k] = d->trainers[t].team[k]; v->has_team[t] = 1; }
    free(lost);
    return 1;
}
/* versionName: no control characters, no blanks around it, 40 letters */
static void version_name(const Val* name, char* out, size_t n)
{
    char b[SE_NAME * 8];
    size_t l = 0, k;
    const char* s = name && name->type == STRING ? name->str : "";
    for (; *s && l + 1 < sizeof b; s++) if ((unsigned char)*s >= 32) b[l++] = *s;
    b[l] = 0;
    char* at = b;
    while ((k = rand_seed_blank((const unsigned char*)at, l))) { at += k; l -= k; }
    for (int moved = 1; moved;) {
        moved = 0;
        for (size_t len = 1; len <= 3 && len <= l; len++) if (rand_seed_blank((const unsigned char*)at + l - len, len) == len) { l -= len; moved = 1; break; }
    }
    at[l] = 0;
    se_name_cut(*at ? at : "Imported edits", SE_NAME_UNITS, out, n);
}
SeVersion* se_import_text(const SeData* d, const SeStore* s, const char* source, size_t len, char* why, size_t why_n)
{
    char* own = malloc(len + 1);
    int cap = 16;   /* (no more values than separators) */
    for (size_t i = 0; i < len; i++) cap += source[i] == ',' || source[i] == ':' || source[i] == '[' || source[i] == '{';
    Val* pool = malloc((size_t)cap * sizeof *pool);
    SeVersion* v = NULL;
    if (!own || !pool) { snprintf(why, why_n, "%s", words("Not enough memory for the Story editor.")); goto done; }
    memcpy(own, source, len);
    own[len] = 0;
    In in = {own, own + len, pool, 0, cap};
    const Val* root = read_value(&in, 0);
    blank(&in);
    const Val* format = at_key(root, "format"), *game = at_key(root, "game"), *made = at_key(root, "formatVersion");
    if (!root || in.p != in.end || !format || format->type != STRING || strcmp(format->str, "orre-story-edits")) {
        snprintf(why, why_n, "%s", words("That file isn't a set of story edits."));
        goto done;
    }
    if (made && made->type == NUMBER && made->num > 1) { snprintf(why, why_n, "%s", words("That file was made by a newer launcher. Update the launcher to open it.")); goto done; }
    if (!game || game->type != STRING || strcmp(game->str, d->game)) {
        snprintf(why, why_n, words("That file's edits are for %s. Switch to that game to import them."), game && game->type == STRING && !strcmp(game->str, "xd") ? words("Pokémon XD") : words("Pokémon Colosseum"));
        goto done;
    }
    char base[SE_NAME], name[SE_NAME];
    version_name(at_key(root, "name"), base, sizeof base);
    se_unique_name(s, base, name, sizeof name);
    if ((v = se_version_new(d, name)) && !read_version(d, root, v)) { se_version_free(v); v = NULL; }
    if (!v) snprintf(why, why_n, "%s", words("Not enough memory for the Story editor."));
done:
    free(own); free(pool);
    return v;
}
