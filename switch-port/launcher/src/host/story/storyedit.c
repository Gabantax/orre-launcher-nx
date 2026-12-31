/* The Story editor's data, versions and compiling (storyedit.h): src/story-edits.js and the editing of
 * src/story-editor-page.js, line for line where the game sees the result (se_compile is compileEdits). */
#include "storyedit.h"
#include "bytes.h"
#include "words.h"   /* (its messages in the menu language) */
#include "fsutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>

#define COLO_ROW 0x50
#define XD_ROW 0x20
#define RANDOM 0xff

/* ---------------------------------------------------------------- reading */
/* a line's tab-separated fields, in place: up to max, the last takes the rest */
static int fields(char* line, char** f, int max)
{
    int n = 0;
    f[n++] = line;
    for (char* c = line; *c && n < max; c++) if (*c == '\t') { *c = 0; f[n++] = c + 1; }
    return n;
}
static void copy(char* out, size_t n, const char* s) { snprintf(out, n, "%s", s ? s : ""); }

/* a member: species level item 4 moves ability nature gender, 6 IVs or -, 6 EVs, shadow row shared, 4 Shadow moves or -,
 * addShadow (sd-extras' story-data.js memberText); "-" none, "shadow N" a version's place of a Shadow Pokémon */
static int parse_member(const char* s, SeMember* m)
{
    memset(m, 0, sizeof *m);
    m->ability = m->nature = m->gender = -1;
    while (*s == ' ') s++;
    if (!*s || !strcmp(s, "-")) return 1;
    if (!strncmp(s, "shadow ", 7)) { m->shadow = (int16_t)atoi(s + 7); return 1; }
    char tok[48][8];
    int n = 0;
    for (const char* p = s; *p && n < 48;) {
        while (*p == ' ') p++;
        if (!*p) break;
        int len = 0;
        while (p[len] && p[len] != ' ') len++;
        snprintf(tok[n++], sizeof tok[0], "%.*s", len, p);
        p += len;
    }
    int i = 0;
#define NEXT (i < n ? atoi(tok[i++]) : 0)
    m->species = (int16_t)NEXT; m->level = (int16_t)NEXT; m->item = (int16_t)NEXT;
    for (int k = 0; k < 4; k++) m->moves[k] = (int16_t)NEXT;
    m->ability = (int16_t)NEXT; m->nature = (int16_t)NEXT; m->gender = (int16_t)NEXT;
    if (i < n && !strcmp(tok[i], "-")) i++;
    else { m->has_ivs = 1; for (int k = 0; k < 6; k++) m->ivs[k] = (int16_t)NEXT; }
    for (int k = 0; k < 6; k++) m->evs[k] = (int16_t)NEXT;
    m->shadow = (int16_t)NEXT; m->row = (int16_t)NEXT; m->shared = (uint8_t)NEXT;
    if (i < n && !strcmp(tok[i], "-")) i++;
    else { m->has_sm = 1; for (int k = 0; k < 4; k++) m->sm[k] = (int16_t)NEXT; }
    m->add_shadow = (uint8_t)NEXT;
    m->shiny = (uint8_t)NEXT;   /* (older files have none) */
#undef NEXT
    return m->species > 0;
}
static int member_text(const SeMember* m, char* out, size_t n)
{
    if (!m->species) return m->shadow ? snprintf(out, n, "shadow %d", m->shadow) : snprintf(out, n, "-");
    int l = snprintf(out, n, "%d %d %d %d %d %d %d %d %d %d", m->species, m->level, m->item, m->moves[0], m->moves[1], m->moves[2], m->moves[3],
                     m->ability, m->nature, m->gender);
    if (m->has_ivs) for (int k = 0; k < 6; k++) l += snprintf(out + l, n - l, " %d", m->ivs[k]);
    else l += snprintf(out + l, n - l, " -");
    for (int k = 0; k < 6; k++) l += snprintf(out + l, n - l, " %d", m->evs[k]);
    l += snprintf(out + l, n - l, " %d %d %d", m->shadow, m->row, m->shared);
    if (m->has_sm) for (int k = 0; k < 4; k++) l += snprintf(out + l, n - l, " %d", m->sm[k]);
    else l += snprintf(out + l, n - l, " -");
    l += snprintf(out + l, n - l, " %d", m->add_shadow);
    return m->shiny ? l + snprintf(out + l, n - l, " 1") : l;
}

#define GROW(arr, n, cap) do { if ((n) == (cap)) { (cap) = (cap) ? (cap) * 2 : 64; void* g_ = realloc((arr), (size_t)(cap) * sizeof *(arr)); if (!g_) goto nomem; (arr) = g_; } } while (0)

static int raw_cmp(const void* a, const void* b) { return ((const SeRaw*)a)->key - ((const SeRaw*)b)->key; }
static int raw_key(const char* s) { const char* c = strchr(s, ':'); return c ? atoi(s) * 65536 + atoi(c + 1) : atoi(s); }
static int hexval(int c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; }

int se_trainer(const SeData* d, const char* key)
{
    for (int i = 0; i < d->ntrainers; i++) if (!strcmp(d->trainers[i].key, key)) return i;
    return -1;
}
const SeSpecies* se_species(const SeData* d, int id) { return id > 0 && id < 65536 && d->species_index[id] >= 0 ? &d->species[d->species_index[id]] : NULL; }
const SeMove* se_move(const SeData* d, int id) { return id > 0 && id < 65536 && d->move_index[id] >= 0 ? &d->moves[d->move_index[id]] : NULL; }
const SeItem* se_item(const SeData* d, int id) { return id > 0 && id < 65536 && d->item_index[id] >= 0 ? &d->items[d->item_index[id]] : NULL; }
const SeShadow* se_shadow(const SeData* d, int id) { return id > 0 && id < SE_MAX_SHADOW_ID && d->shadow_index[id] >= 0 ? &d->shadows[d->shadow_index[id]] : NULL; }
static const uint8_t* raw_get(const SeData* d, int key)
{
    SeRaw k = {key, NULL};
    const SeRaw* r = bsearch(&k, d->raw, (size_t)d->nraw, sizeof *d->raw, raw_cmp);
    return r ? r->bytes : NULL;
}
static int* int_list(const char* s, int* n)
{
    int cap = 16, *a = malloc(cap * sizeof *a);
    *n = 0;
    for (const char* p = s; a && *p;) {
        if (*n == cap) { int* g = realloc(a, (cap *= 2) * sizeof *a); if (!g) { free(a); return NULL; } a = g; }
        a[(*n)++] = atoi(p);
        p = strchr(p, ',');
        if (!p) break;
        p++;
    }
    return a;
}

int se_load(SeData* d, const char* path, char* why, size_t why_n)
{
    memset(d, 0, sizeof *d);
    d->extras = SE_GAME_EXTRAS;
    size_t len = 0;
    char* all = fs_read_all(path, &len);
    if (!all) { snprintf(why, why_n, words("There's no Story editor data on the SD card (%s): make it with switch-port/sd-extras.js on a PC from your disc."), path); return 0; }
    int cs = 0, cl = 0, cm = 0, ci = 0, ct = 0, ch = 0, cw = 0, ca = 0, cr = 0, cc = 0, cg = 0, cv = 0, cx = 0, ck = 0, cp = 0, cs2 = 0, cs3 = 0, cs4 = 0;
    size_t blob_at = 0;
    d->blob = malloc(len / 2 + 1);
    if (!d->blob) goto nomem;
    int trainer = -1, room = -1, cardi = -1;
    for (int i = 0; i < SE_MAX_SHADOW_ID; i++) d->shadow_index[i] = -1;
    for (char* at = all; *at;) {
        char* line = at;
        size_t l = strcspn(at, "\n");
        at += l + (at[l] == '\n');
        line[l] = 0;
        char* f[12];
        int n = fields(line, f, 12);
        const char* t = f[0];
        if (!strcmp(t, "storydata")) { if (n < 3) break; copy(d->game, sizeof d->game, f[2]); d->xd = !strcmp(f[2], "xd"); d->extras = d->xd ? SE_XD_GAME_EXTRAS : SE_GAME_EXTRAS; }
        else if (!strcmp(t, "F") && n >= 4) { d->iv_random = atoi(f[1]); d->ability_random = atoi(f[2]); d->ev_max = atoi(f[3]); }
        else if (!strcmp(t, "S") && n >= 9) {
            GROW(d->species, d->nspecies, cs);
            SeSpecies* s = &d->species[d->nspecies++];
            memset(s, 0, sizeof *s);
            s->id = atoi(f[1]); s->national = atoi(f[2]); s->gen = atoi(f[3]); s->name_id = atoi(f[4]);
            copy(s->name, sizeof s->name, f[5]); copy(s->abil[0], sizeof s->abil[0], f[6]); copy(s->abil[1], sizeof s->abil[1], f[7]);
            if (!s->gen) d->ndisc_species = d->nspecies;
            s->learn = d->nlearn;
            for (char* p = f[8]; *p;) {
                GROW(d->learn, d->nlearn, cl);
                d->learn[d->nlearn][0] = (int16_t)atoi(p);
                char* c = strchr(p, ':');
                d->learn[d->nlearn][1] = (int16_t)(c ? atoi(c + 1) : 0);
                d->nlearn++; s->nlearn++;
                p = strchr(p, ',');
                if (!p) break;
                p++;
            }
        } else if (!strcmp(t, "M") && n >= 5) {
            GROW(d->moves, d->nmoves, cm);
            SeMove* m = &d->moves[d->nmoves++];
            m->id = atoi(f[1]); m->shadow = atoi(f[2]); copy(m->name, sizeof m->name, f[4]);
            if (!atoi(f[3])) d->ndisc_moves = d->nmoves;
        } else if (!strcmp(t, "I") && n >= 6) {
            GROW(d->items, d->nitems, ci);
            SeItem* it = &d->items[d->nitems++];
            it->id = atoi(f[1]); it->price = atoi(f[2]); it->coupons = atoi(f[3]); copy(it->group, sizeof it->group, f[4]); copy(it->name, sizeof it->name, f[5]);
            it->move = n >= 7 ? atoi(f[6]) : 0; it->kind = n >= 8 ? atoi(f[7]) : 0;   /* (older data.txt has neither) */
            it->bag = !strcmp(it->group, "machines") || !strcmp(it->group, "balls") || !strcmp(it->group, "mints");
            if (!it->group[0]) d->ndisc_items = d->nitems;
        } else if (!strcmp(t, "CHEST") && n >= 5) {
            GROW(d->chests, d->nchests, cx);
            SeChest* c = &d->chests[d->nchests++];
            c->id = atoi(f[1]); copy(c->name, sizeof c->name, f[2]); c->item = atoi(f[3]); c->count = atoi(f[4]);
            if (c->id < 0 || c->id >= SE_MAX_CHEST) d->nchests--;
        } else if (!strcmp(t, "TMS") && n >= 4) {
            GROW(d->tms, d->ntms, ck);
            SeTm* m = &d->tms[d->ntms++];
            m->id = atoi(f[1]); copy(m->name, sizeof m->name, f[2]); m->move = atoi(f[3]);
            if (m->id < 1 || m->id >= SE_MAX_TM) d->ntms--;
        } else if (!strcmp(t, "SPOT") && n >= 4) {
            GROW(d->spots, d->nspots, cp);
            SeSpot* sp = &d->spots[d->nspots++];
            memset(sp, 0, sizeof *sp);
            sp->id = atoi(f[1]); copy(sp->name, sizeof sp->name, f[2]);
            int ns = 0, *list = int_list(f[3], &ns);
            for (int k = 0; list && k < ns && sp->n < SE_MAX_VISITORS; k++) if (list[k] > 0 && list[k] < 65536) sp->species[sp->n++] = (uint16_t)list[k];
            free(list);
            if (sp->id < 0 || sp->id >= SE_MAX_SPOT) d->nspots--;
        } else if (!strcmp(t, "T") && n >= 9) {
            GROW(d->trainers, d->ntrainers, ct);
            trainer = d->ntrainers++;
            SeTrainer* tr = &d->trainers[trainer];
            memset(tr, 0, sizeof *tr);
            copy(tr->key, sizeof tr->key, f[1]); tr->deck = atoi(f[2]); tr->index = atoi(f[3]); tr->first = atoi(f[4]); tr->story = atoi(f[5]);
            copy(tr->cls, sizeof tr->cls, f[6]); copy(tr->name, sizeof tr->name, f[7]); copy(tr->shared, sizeof tr->shared, f[8]);
            tr->model = n >= 10 ? atoi(f[9]) : 0;   /* the battle model's number (portraits); older data.txt has none */
        } else if (!strcmp(t, "P") && n >= 3 && trainer >= 0) {
            int k = atoi(f[1]);
            if (k >= 0 && k < SE_TEAM) parse_member(f[2], &d->trainers[trainer].team[k]);
        } else if (!strcmp(t, "H") && n >= 5) {
            GROW(d->shadows, d->nshadows, ch);
            SeShadow* s = &d->shadows[d->nshadows];
            memset(s, 0, sizeof *s);
            s->id = atoi(f[1]); s->fixed = atoi(f[2]);
            int nr = 0, *rows = int_list(f[3], &nr);
            for (int k = 0; rows && k < nr && k < 16; k++) s->rows[s->nrows++] = rows[k];
            free(rows);
            parse_member(f[4], &s->member);
            if (n > 5) copy(s->note, sizeof s->note, f[5]);
            if (s->id > 0 && s->id < SE_MAX_SHADOW_ID) { d->shadow_index[s->id] = (int16_t)d->nshadows; d->nshadows++; }
        } else if (!strcmp(t, "SHOP") && n >= 6 && d->nshops < SE_MAX_SHOPS) {
            SeShop* s = &d->shops[d->nshops++];
            memset(s, 0, sizeof *s);
            s->id = atoi(f[1]); s->kind = atoi(f[2]); s->locked = atoi(f[3]); copy(s->name, sizeof s->name, f[4]);
            int ni = 0, *list = int_list(f[5], &ni);
            for (int k = 0; list && k < ni && s->n < SE_MAX_SHOP_ITEMS; k++) if (list[k]) s->items[s->n++] = (uint16_t)list[k];
            free(list);
        } else if (!strcmp(t, "D") && n >= 3) { int kind = atoi(f[1]); if (kind >= 0 && kind < 8) d->deck_count[kind] = atoi(f[2]); }
        else if (!strcmp(t, "W") && n >= 3) {
            GROW(d->raw, d->nraw, cw);
            const size_t hl = strlen(f[2]) / 2;
            d->raw[d->nraw].key = raw_key(f[1]);
            d->raw[d->nraw].bytes = d->blob + blob_at;
            for (size_t k = 0; k < hl; k++) d->blob[blob_at + k] = (uint8_t)(hexval(f[2][2 * k]) << 4 | hexval(f[2][2 * k + 1]));
            blob_at += hl;
            d->nraw++;
        } else if (!strcmp(t, "A") && n >= 3) {
            GROW(d->areas, d->nareas, ca);
            SeArea* a = &d->areas[d->nareas++];
            copy(a->name, sizeof a->name, f[1]); a->other = atoi(f[2]); a->room = d->nrooms; a->nroom = 0;
        } else if (!strcmp(t, "R") && n >= 2 && d->nareas) {
            GROW(d->rooms, d->nrooms, cr);
            room = d->nrooms++;
            SeRoom* r = &d->rooms[room];
            copy(r->name, sizeof r->name, f[1]); r->card = d->ncards; r->ncard = 0; r->area = d->nareas - 1;
            d->areas[d->nareas - 1].nroom++;
        } else if (!strcmp(t, "C") && n >= 3 && room >= 0) {
            GROW(d->cards, d->ncards, cc);
            cardi = d->ncards++;
            SeCard* c = &d->cards[cardi];
            copy(c->name, sizeof c->name, f[1]); copy(c->cls, sizeof c->cls, f[2]); c->stage = d->nstages; c->nstage = 0;
            c->room = room; c->area = d->rooms[room].area;
            d->rooms[room].ncard++;
        } else if (!strcmp(t, "G") && n >= 4 && cardi >= 0) {
            GROW(d->stages, d->nstages, cg);
            SeStage* g = &d->stages[d->nstages];
            g->t[0] = se_trainer(d, f[1]); g->t[1] = strcmp(f[2], "-") ? se_trainer(d, f[2]) : -1;
            copy(g->with, sizeof g->with, f[3]);
            if (g->t[0] >= 0) { d->nstages++; d->cards[cardi].nstage++; }
        } else if (!strcmp(t, "V") && n >= 9) {
            GROW(d->choices, d->nchoices, cv);
            SeChoice* c = &d->choices[d->nchoices++];
            memset(c, 0, sizeof *c);
            c->rules = atoi(f[1]); c->gens[0] = atoi(f[2]); c->gens[1] = atoi(f[3]); c->gens[2] = atoi(f[4]);
            c->species = int_list(f[5], &c->nspecies); c->moves = int_list(f[6], &c->nmoves); c->items = int_list(f[7], &c->nitems);
            c->hidden = atoi(f[8]);
        } else if (!strcmp(t, "K") && n >= 4) {   /* K era species move:level,...: a competitive moveset */
            GROW(d->setlists, d->nsetlists, cs2);
            SeSet* set = &d->setlists[d->nsetlists++];
            *set = (SeSet){atoi(f[1]), atoi(f[2]), d->nsets, 0};
            for (char* p = f[3]; *p;) {
                GROW(d->sets, d->nsets, cs3);
                char* c = strchr(p, ':');
                d->sets[d->nsets][0] = (int16_t)atoi(p);
                d->sets[d->nsets][1] = (int16_t)(c ? atoi(c + 1) : 0);
                d->nsets++; set->n++;
                p = strchr(p, ',');
                if (!p) break;
                p++;
            }
        } else if (!strcmp(t, "J") && n >= 5) {   /* J rules era attack,... partner,... */
            GROW(d->setrules, d->nsetrules, cs4);
            SeSetRules* r = &d->setrules[d->nsetrules++];
            memset(r, 0, sizeof *r);
            r->rules = atoi(f[1]); r->era = atoi(f[2]);
            r->attack = int_list(f[3], &r->nattack); r->partner = int_list(f[4], &r->npartner);
            if (!r->attack || !r->partner) goto nomem;
        }
    }
    free(all);
    all = NULL;
    qsort(d->raw, (size_t)d->nraw, sizeof *d->raw, raw_cmp);
    d->species_index = malloc(65536 * sizeof(int16_t)); d->move_index = malloc(65536 * sizeof(int16_t)); d->item_index = malloc(65536 * sizeof(int16_t));
    d->pair = malloc((size_t)(d->ntrainers + 1) * sizeof(int16_t));
    if (!d->species_index || !d->move_index || !d->item_index || !d->pair) goto nomem;
    memset(d->species_index, 0xff, 65536 * sizeof(int16_t)); memset(d->move_index, 0xff, 65536 * sizeof(int16_t)); memset(d->item_index, 0xff, 65536 * sizeof(int16_t));
    for (int i = 0; i < d->nspecies; i++) if (d->species[i].id > 0 && d->species[i].id < 65536) d->species_index[d->species[i].id] = (int16_t)i;
    for (int i = 0; i < d->nmoves; i++) if (d->moves[i].id > 0 && d->moves[i].id < 65536) d->move_index[d->moves[i].id] = (int16_t)i;
    for (int i = 0; i < d->nitems; i++) if (d->items[i].id > 0 && d->items[i].id < 65536 && d->item_index[d->items[i].id] < 0) d->item_index[d->items[i].id] = (int16_t)i;
    for (int i = 0; i < d->ntrainers; i++) d->pair[i] = -1;
    for (int i = 0; i < d->nstages; i++) if (d->stages[i].t[1] >= 0) { d->pair[d->stages[i].t[0]] = (int16_t)d->stages[i].t[1]; d->pair[d->stages[i].t[1]] = (int16_t)d->stages[i].t[0]; }
    if (!d->game[0] || !d->ntrainers || !d->nspecies) { snprintf(why, why_n, words("The Story editor's data on the SD card (%s) is damaged: make it again with switch-port/sd-extras.js."), path); se_free(d); return 0; }
    return 1;
nomem:
    free(all);
    snprintf(why, why_n, "Not enough memory for the Story editor.");
    se_free(d);
    return 0;
}

void se_free(SeData* d)
{
    free(d->species); free(d->learn); free(d->moves); free(d->items); free(d->trainers); free(d->shadows); free(d->raw); free(d->blob);
    free(d->areas); free(d->rooms); free(d->cards); free(d->stages); free(d->chests); free(d->tms); free(d->spots);
    for (int i = 0; i < d->nchoices; i++) { free(d->choices[i].species); free(d->choices[i].moves); free(d->choices[i].items); }
    for (int i = 0; i < d->nsetrules; i++) { free(d->setrules[i].attack); free(d->setrules[i].partner); }
    free(d->setlists); free(d->sets); free(d->setrules);
    free(d->choices); free(d->species_index); free(d->move_index); free(d->item_index); free(d->pair);
    memset(d, 0, sizeof *d);
}

int se_avail(const SeData* d, SeAvail* a, int rules, int g4, int g6, int g7)
{
    memset(a, 0, sizeof *a);
    a->species = calloc(65536, 1); a->moves = calloc(65536, 1); a->items = calloc(65536, 1);
    if (!a->species || !a->moves || !a->items) { se_avail_free(a); return 0; }
    a->rules = rules;
    for (int i = 0; i < d->ndisc_species; i++) a->species[d->species[i].id] = 1;
    for (int i = 0; i < d->ndisc_moves; i++) a->moves[d->moves[i].id] = 1;
    for (int i = 0; i < d->ndisc_items; i++) a->items[d->items[i].id] = 1;
    for (int i = 0; i < d->nchoices; i++) {
        const SeChoice* c = &d->choices[i];
        if (c->rules != rules || c->gens[0] != !!g4 || c->gens[1] != !!g6 || c->gens[2] != !!g7) continue;
        for (int k = 0; k < c->nspecies; k++) if (c->species[k] > 0 && c->species[k] < 65536) a->species[c->species[k]] = 1;
        for (int k = 0; k < c->nmoves; k++) if (c->moves[k] > 0 && c->moves[k] < 65536) a->moves[c->moves[k]] = 1;
        for (int k = 0; k < c->nitems; k++) if (c->items[k] > 0 && c->items[k] < 65536) a->items[c->items[k]] = 1;
        a->hidden = c->hidden;
        a->extras = d->extras;
        /* the Game Corner's: a TM when the game takes them and its move is one this play has, the balls when it takes them
         * (cornerItems's `available`) */
        for (int k = d->ndisc_items; k < d->nitems; k++) {
            const SeItem* it = &d->items[k];
            if (!it->bag || it->id <= 0 || it->id >= 65536) continue;
            if (!strcmp(it->group, "mints")) { a->items[it->id] = (uint8_t)(d->extras && d->mints); continue; }
            a->items[it->id] = (uint8_t)(d->extras && (!strcmp(it->group, "balls") || (it->move > 0 && it->move < 65536 && se_move(d, it->move) && a->moves[it->move])));
        }
        return 1;
    }
    return 0;
}
void se_avail_free(SeAvail* a) { free(a->species); free(a->moves); free(a->items); memset(a, 0, sizeof *a); }

/* ---------------------------------------------------------------- versions */
static int team_count(const SeData* d) { return d->ntrainers ? d->ntrainers : 1; }
static long long now_ms(void) { return (long long)time(NULL) * 1000; }
static void new_id(char* out, size_t n)
{
    static unsigned salt;
    char a[16] = "", b[8] = "";
    const char* digits = "0123456789abcdefghijklmnopqrstuvwxyz";
    unsigned long long t = (unsigned long long)now_ms();
    int l = 0;
    char rev[16];
    do { rev[l++] = digits[t % 36]; t /= 36; } while (t && l < 15);
    for (int i = 0; i < l; i++) a[i] = rev[l - 1 - i];
    unsigned r = (unsigned)rand() ^ (++salt * 2654435761u);
    for (int i = 0; i < 4; i++) { b[i] = digits[r % 36]; r /= 36; }
    snprintf(out, n, "v%s%s", a, b);
}
SeVersion* se_version_new(const SeData* d, const char* name)
{
    SeVersion* v = calloc(1, sizeof *v);
    if (!v) return NULL;
    v->teams = calloc((size_t)team_count(d), sizeof *v->teams);
    v->has_team = calloc((size_t)team_count(d), 1);
    if (!v->teams || !v->has_team) { se_version_free(v); return NULL; }
    new_id(v->id, sizeof v->id);
    copy(v->name, sizeof v->name, name);
    v->created = v->updated = now_ms();
    return v;
}
SeVersion* se_version_copy(const SeData* d, const SeVersion* from, const char* name)
{
    SeVersion* v = se_version_new(d, name);
    if (!v) return NULL;
    memcpy(v->teams, from->teams, (size_t)team_count(d) * sizeof *v->teams);
    memcpy(v->has_team, from->has_team, (size_t)team_count(d));
    memcpy(v->shadows, from->shadows, sizeof v->shadows); memcpy(v->has_shadow, from->has_shadow, sizeof v->has_shadow);
    memcpy(v->shop_items, from->shop_items, sizeof v->shop_items); memcpy(v->shop_n, from->shop_n, sizeof v->shop_n); memcpy(v->has_shop, from->has_shop, sizeof v->has_shop);
    if (from->nprices) {
        v->prices = malloc((size_t)from->nprices * sizeof *v->prices);
        if (v->prices) { memcpy(v->prices, from->prices, (size_t)from->nprices * sizeof *v->prices); v->nprices = from->nprices; }
    }
    if (from->nquotes) {
        v->quotes = malloc((size_t)from->nquotes * sizeof *v->quotes);
        if (v->quotes) { memcpy(v->quotes, from->quotes, (size_t)from->nquotes * sizeof *v->quotes); v->nquotes = from->nquotes; }
    }
    memcpy(v->chest_item, from->chest_item, sizeof v->chest_item); memcpy(v->chest_count, from->chest_count, sizeof v->chest_count);
    memcpy(v->tm_move, from->tm_move, sizeof v->tm_move);
    memcpy(v->spot_n, from->spot_n, sizeof v->spot_n); memcpy(v->spot_species, from->spot_species, sizeof v->spot_species);
    return v;
}
void se_version_free(SeVersion* v)
{
    if (!v) return;
    free(v->teams); free(v->has_team); free(v->prices); free(v->quotes); free(v);
}
void se_store_free(SeStore* s)
{
    for (int i = 0; i < s->n; i++) se_version_free(s->v[i]);
    memset(s, 0, sizeof *s);
}
SeVersion* se_store_active(const SeStore* s)
{
    for (int i = 0; i < s->n; i++) if (!strcmp(s->v[i]->id, s->active)) return s->v[i];
    return NULL;
}
/* the bytes of the UTF-8 letter at s (1 for a stray byte) and its UTF-16 units */
static int letter(const char* s, int* units)
{
    const unsigned char c = (unsigned char)*s;
    int l = c < 0xc0 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    for (int i = 1; i < l; i++) if ((s[i] & 0xc0) != 0x80) { l = 1; break; }
    *units = l == 4 ? 2 : 1;
    return l;
}
void se_name_cut(const char* in, int units, char* out, size_t n)
{
    size_t at = 0;
    for (int u; in[at]; units -= u) {
        const int l = letter(in + at, &u);
        if (u > units || at + (size_t)l >= n) break;
        memcpy(out + at, in + at, (size_t)l);
        at += (size_t)l;
    }
    out[at] = 0;
}
void se_unique_name(const SeStore* s, const char* base, char* out, size_t n)
{
    for (int k = 1;; k++) {
        if (k == 1) copy(out, n, base); else {   /* (the PC's: the first 36 letters and the number) */
            char cut[SE_NAME];
            se_name_cut(base, SE_NAME_UNITS - 4, cut, sizeof cut);
            snprintf(out, n, "%s (%d)", cut, k);
        }
        int taken = 0;
        for (int i = 0; i < s->n; i++) taken |= !strcmp(s->v[i]->name, out);
        if (!taken) return;
    }
}

/* A PC version (import.txt) against what s has: the version its lines go into (new, or put in a place's stead), or NULL
 * when there is nothing to take. Places in turn: its id, then <id>-pc, <id>-pc-pc ... A place that has it already (the
 * PC's `updated` no newer than the one it took, `imported`) ends it. One the PC changed since and the Switch didn't (its
 * `updated` still the one taken) is replaced. One both changed keeps the Switch's edits, notes the PC's as taken, and the
 * PC's go to the next place, a copy named "<name> (PC)". A version taken before `imported` was kept (0) counts as the
 * Switch's changed when it is newer than the PC's, and as taken when the two are equal. */
static SeVersion* merge_place(const SeData* d, SeStore* s, const char* id, long long created, long long updated, const char* name)
{
    char want[44];
    copy(want, sizeof want, id);
    /* the places both changed: marked as having taken the PC's only once it is beside them (a full store, or no room for
     * another -pc, leaves them unmarked, so the next import tries again) */
    SeVersion* kept[16];
    int nkept = 0;
#define TAKEN() do { for (int k = 0; k < nkept; k++) kept[k]->imported = updated; } while (0)
    for (int depth = 0;; depth++) {
        int at = -1;
        for (int i = 0; i < s->n; i++) if (!strcmp(s->v[i]->id, want)) at = i;
        SeVersion* old = at >= 0 ? s->v[at] : NULL;
        if (old) {
            const long long taken = old->imported;
            if (taken ? updated <= taken : updated == old->updated) { if (!taken) old->imported = updated; TAKEN(); return NULL; }
            const int switch_edited = taken ? old->updated != taken : old->updated > updated;
            if (switch_edited) {
                if (strlen(want) + 3 >= sizeof want || nkept >= 16) return NULL;   /* (no room for another -pc: the Switch's stays) */
                kept[nkept++] = old;
                strcat(want, "-pc");
                continue;
            }
        } else if (s->n >= SE_MAX_VERSIONS) return NULL;
        char nm[SE_NAME], base[SE_NAME];
        if (old && depth) copy(nm, sizeof nm, old->name);   /* (a copy keeps its name) */
        else if (depth) { se_name_cut(name, SE_NAME_UNITS - 5, base, sizeof base - 5); strcat(base, " (PC)"); se_unique_name(s, base, nm, sizeof nm); }
        else copy(nm, sizeof nm, name);
        SeVersion* v = se_version_new(d, nm);
        if (!v) return NULL;
        copy(v->id, sizeof v->id, want);
        v->created = created; v->updated = updated; v->imported = updated;
        if (old) { se_version_free(old); s->v[at] = v; }
        else s->v[s->n++] = v;
        TAKEN();
        return v;
    }
#undef TAKEN
}

/* the versions in a file added to s: versions.txt's (load: those whose id s hasn't), import.txt's (merge: merge_place);
 * active: the file's, when s has none */
static int store_read(const SeData* d, SeStore* s, const char* path, int merge)
{
    fs_recover(path);
    char* all = fs_read_all(path, NULL);
    if (!all) return 0;
    int added = 0;
    SeVersion* v = NULL;
    char file_active[44] = "";
    for (char* at = all; *at;) {
        char* line = at;
        size_t l = strcspn(at, "\n");
        at += l + (at[l] == '\n');
        line[l] = 0;
        char* f[6];
        int n = fields(line, f, 6);
        if (!strcmp(f[0], "active") && n >= 2) copy(file_active, sizeof file_active, strcmp(f[1], "-") ? f[1] : "");
        else if (!strcmp(f[0], "V") && n >= 5) {
            v = NULL;
            if (merge) {
                if ((v = merge_place(d, s, f[1], atoll(f[2]), atoll(f[3]), f[4]))) added++;
                continue;
            }
            int have = 0;
            for (int i = 0; i < s->n; i++) have |= !strcmp(s->v[i]->id, f[1]);
            if (have || s->n >= SE_MAX_VERSIONS) continue;
            v = se_version_new(d, f[4]);
            if (!v) break;
            copy(v->id, sizeof v->id, f[1]);
            v->created = atoll(f[2]); v->updated = atoll(f[3]);
            s->v[s->n++] = v;
            added++;
        } else if (!v) continue;
        else if (!strcmp(f[0], "i") && n >= 2) { if (!merge) v->imported = atoll(f[1]); }   /* i stamp: the PC's updated last taken */
        else if (!strcmp(f[0], "t") && n >= 4) {
            int t = se_trainer(d, f[1]), k = atoi(f[2]);
            if (t < 0 || k < 0 || k >= SE_TEAM) continue;
            if (!v->has_team[t]) { v->has_team[t] = 1; memset(v->teams[t], 0, sizeof v->teams[t]); }
            parse_member(f[3], &v->teams[t][k]);
        } else if (!strcmp(f[0], "s") && n >= 3) {
            int id = atoi(f[1]);
            if (id <= 0 || id >= SE_MAX_SHADOW_ID || !se_shadow(d, id)) continue;
            if (parse_member(f[2], &v->shadows[id])) v->has_shadow[id] = 1;
        } else if (!strcmp(f[0], "p") && n >= 3) {
            int id = atoi(f[1]), ni = 0, *list = int_list(f[2], &ni);
            if (id < 0 || id >= SE_MAX_SHOPS) { free(list); continue; }
            v->has_shop[id] = 1; v->shop_n[id] = 0;
            for (int k = 0; list && k < ni && v->shop_n[id] < SE_MAX_SHOP_ITEMS; k++) if (list[k] > 0) v->shop_items[id][v->shop_n[id]++] = (uint16_t)list[k];
            free(list);
        } else if (!strcmp(f[0], "c") && n >= 4) {
            SePrice* g = realloc(v->prices, (size_t)(v->nprices + 1) * sizeof *g);
            if (!g) continue;
            v->prices = g;
            v->prices[v->nprices++] = (SePrice){atoi(f[1]), atoi(f[2]), atoi(f[3])};
        } else if (!strcmp(f[0], "q") && n >= 4) {   /* q key slot text: a battle quote */
            const int t = se_trainer(d, f[1]), slot = atoi(f[2]);
            if (t < 0 || slot < 0 || slot > 2) continue;
            se_quote_set(d, v, t, slot, f[3]);
        } else if (!strcmp(f[0], "o") && n >= 3) {   /* o id species,...: a Poké Spot's visitors */
            const int id = atoi(f[1]);
            int ns = 0, *list = int_list(f[2], &ns);
            if (id >= 0 && id < SE_MAX_SPOT) {
                v->spot_n[id] = 0;
                for (int k = 0; list && k < ns && v->spot_n[id] < SE_MAX_VISITORS; k++) {
                    int dup = 0;
                    for (int j = 0; j < v->spot_n[id]; j++) dup |= v->spot_species[id][j] == list[k];
                    if (list[k] > 0 && list[k] < 65536 && list[k] != 413 && list[k] != 414 && !dup) v->spot_species[id][v->spot_n[id]++] = (uint16_t)list[k];
                }
            }
            free(list);
        } else if (!strcmp(f[0], "h") && n >= 4) {   /* h id item count: a chest's */
            const int id = atoi(f[1]), item = atoi(f[2]), count = atoi(f[3]);
            if (id >= 0 && id < SE_MAX_CHEST && item > 0 && item < 65536 && count >= 1 && count <= 99) { v->chest_item[id] = (uint16_t)item; v->chest_count[id] = (uint8_t)count; }
        } else if (!strcmp(f[0], "m") && n >= 3) {   /* m id move: a TM's */
            const int id = atoi(f[1]), move = atoi(f[2]);
            if (id >= 1 && id < SE_MAX_TM && move > 0 && move < 65536) v->tm_move[id] = (uint16_t)move;
        }
    }
    free(all);
    if (file_active[0] && (!merge || !se_store_active(s))) {
        for (int i = 0; i < s->n; i++) if (!strcmp(s->v[i]->id, file_active)) copy(s->active, sizeof s->active, file_active);
    }
    return merge ? added : 1;
}
int se_store_load(const SeData* d, SeStore* s, const char* path) { memset(s, 0, sizeof *s); return store_read(d, s, path, 0); }
int se_store_merge(const SeData* d, SeStore* s, const char* path) { return store_read(d, s, path, 1); }

int se_store_save(const SeData* d, const SeStore* s, const char* path)
{
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "w");
    if (!f) return 0;
    char m[256];
    fprintf(f, "storyversions\t1\nactive\t%s\n", se_store_active(s) ? s->active : "-");
    for (int i = 0; i < s->n; i++) {
        const SeVersion* v = s->v[i];
        fprintf(f, "V\t%s\t%lld\t%lld\t%s\n", v->id, v->created, v->updated, v->name);
        if (v->imported) fprintf(f, "i\t%lld\n", v->imported);
        for (int t = 0; t < d->ntrainers; t++) if (v->has_team[t])
            for (int k = 0; k < SE_TEAM; k++) { member_text(&v->teams[t][k], m, sizeof m); fprintf(f, "t\t%s\t%d\t%s\n", d->trainers[t].key, k, m); }
        for (int id = 1; id < SE_MAX_SHADOW_ID; id++) if (v->has_shadow[id]) { member_text(&v->shadows[id], m, sizeof m); fprintf(f, "s\t%d\t%s\n", id, m); }
        for (int id = 0; id < SE_MAX_SHOPS; id++) if (v->has_shop[id]) {
            fprintf(f, "p\t%d\t", id);
            for (int k = 0; k < v->shop_n[id]; k++) fprintf(f, "%s%d", k ? "," : "", v->shop_items[id][k]);
            fputc('\n', f);
        }
        for (int k = 0; k < v->nprices; k++) fprintf(f, "c\t%d\t%d\t%d\n", v->prices[k].item, v->prices[k].price, v->prices[k].coupons);
        for (int k = 0; k < v->nquotes; k++) for (int slot = 0; slot < 3; slot++) if (v->quotes[k].line[slot][0])
            fprintf(f, "q\t%s\t%d\t%s\n", d->trainers[v->quotes[k].trainer].key, slot, v->quotes[k].line[slot]);
        for (int id = 0; id < SE_MAX_SPOT; id++) if (v->spot_n[id]) {
            fprintf(f, "o\t%d\t", id);
            for (int k = 0; k < v->spot_n[id]; k++) fprintf(f, "%s%d", k ? "," : "", v->spot_species[id][k]);
            fputc('\n', f);
        }
        for (int id = 0; id < SE_MAX_CHEST; id++) if (v->chest_item[id]) fprintf(f, "h\t%d\t%d\t%d\n", id, v->chest_item[id], v->chest_count[id]);
        for (int id = 1; id < SE_MAX_TM; id++) if (v->tm_move[id]) fprintf(f, "m\t%d\t%d\n", id, v->tm_move[id]);
    }
    const int ok = !ferror(f);
    if (fclose(f) || !ok) { remove(tmp); return 0; }
    return fs_replace(tmp, path);
}

/* ---------------------------------------------------------------- what the game takes (compileEdits) */
/* b_shiny: b's shine counts (fieldsForGame leaves it out for a game that can't show it) */
static int same_fields(const SeMember* a, const SeMember* b, int b_shiny)
{
    if (!a->species || !b->species) return !a->species && !b->species;
    if (a->species != b->species || a->level != b->level || a->item != b->item || a->ability != b->ability || a->nature != b->nature
        || a->gender != b->gender || a->has_ivs != b->has_ivs || a->has_sm != b->has_sm || !!a->add_shadow != !!b->add_shadow
        || !!a->shiny != (b_shiny && !!b->shiny)) return 0;
    for (int k = 0; k < 4; k++) if (a->moves[k] != b->moves[k] || (a->has_sm && a->sm[k] != b->sm[k])) return 0;
    for (int k = 0; k < 6; k++) if (a->evs[k] != b->evs[k] || (a->has_ivs && a->ivs[k] != b->ivs[k])) return 0;
    return 1;
}
int se_same(const SeMember* a, const SeMember* b) { return same_fields(a, b, 1); }
/* two paired teams' members match whether or not one is made a Shadow Pokémon (story-editor-page.js matchFields) */
static int same_match(const SeMember* a, const SeMember* b)
{
    if (!a->species || !b->species) return !a->species && !b->species;
    SeMember x = *a, y = *b;
    if (x.add_shadow) x.has_sm = 0;
    if (y.add_shadow) y.has_sm = 0;
    x.add_shadow = y.add_shadow = 0;
    return se_same(&x, &y);
}
static int is_shadow(const SeMember* m) { return m->species && m->shadow > 0; }

/* playable: the member as this play can have it (0: its Pokémon isn't in it) */
static int playable(const SeMember* m, const SeAvail* a, SeMember* out)
{
    if (!a->species[(uint16_t)m->species]) return 0;
    *out = *m;
    for (int k = 0; k < 4; k++) {
        if (out->moves[k] && !a->moves[(uint16_t)out->moves[k]]) out->moves[k] = 0;
        if (out->has_sm && out->sm[k] && !a->moves[(uint16_t)out->sm[k]]) out->sm[k] = 0;
    }
    if (out->item && !a->items[(uint16_t)out->item]) out->item = 0;
    if (out->ability == 2 && !a->hidden) out->ability = 0;
    return 1;
}

static void colosseum_row(const SeData* d, const uint8_t* base, const SeMember* m, uint8_t* row)
{
    memcpy(row, base, COLO_ROW);
    const int was = row[0x0a] << 8 | row[0x0b];
    const SeSpecies* s = NULL;
    for (int i = 0; i < d->ndisc_species; i++) if (d->species[i].id == m->species) { s = &d->species[i]; break; }
    row[0x00] = m->ability < 0 ? RANDOM : (uint8_t)m->ability;
    row[0x01] = m->gender < 0 ? RANDOM : (uint8_t)m->gender;
    row[0x02] = m->nature < 0 ? RANDOM : (uint8_t)m->nature;
    row[0x04] = (uint8_t)m->level;
    put16(row + 0x0a, m->species);
    if (was != m->species && s && s->name_id) { row[0x14] = (uint8_t)(s->name_id >> 24); row[0x15] = (uint8_t)(s->name_id >> 16); put16(row + 0x16, s->name_id); }
    if (!row[0x0d]) row[0x0d] = 4;
    put16(row + 0x12, m->item);
    for (int i = 0; i < 6; i++) { row[0x1c + i] = m->has_ivs ? (uint8_t)m->ivs[i] : RANDOM; put16(row + 0x22 + i * 2, m->evs[i]); }
    for (int i = 0; i < 4; i++) put16(row + 0x36 + i * 8, m->moves[i]);
}
static void xd_row(const uint8_t* base, const SeMember* m, uint8_t* row)
{
    if (base) memcpy(row, base, XD_ROW); else memset(row, 0, XD_ROW);
    put16(row + 0x00, m->species);
    row[0x02] = (uint8_t)m->level;
    put16(row + 0x04, m->item);
    const int random = m->nature < 0;
    for (int i = 0; i < 6; i++) {
        row[0x08 + i] = random ? 0 : m->has_ivs ? (uint8_t)m->ivs[i] : 0;
        row[0x0e + i] = random ? 0 : (uint8_t)m->evs[i];
    }
    for (int i = 0; i < 4; i++) put16(row + 0x14 + i * 2, m->moves[i]);
    row[0x1e] = (uint8_t)((random ? 0 : m->nature) << 3 | (random ? 0 : m->gender < 0 ? 0 : m->gender) << 1 | (m->ability == 1 ? 1 : 0));
    row[0x1f] = (uint8_t)((row[0x1f] & 0x3f) | (random ? 0x80 : 0) | (m->ability == 2 ? 0x40 : 0));
}

typedef struct { char* s; size_t n, cap; int lines; } Text;
static void add(Text* t, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void add(Text* t, const char* fmt, ...)
{
    if (!t->s && t->cap) return;   /* (out of memory before) */
    for (;;) {
        va_list a;
        va_start(a, fmt);
        const int l = vsnprintf(t->s ? t->s + t->n : NULL, t->s ? t->cap - t->n : 0, fmt, a);
        va_end(a);
        if (l < 0) return;
        if (t->s && t->n + (size_t)l + 2 <= t->cap) { t->n += (size_t)l; t->s[t->n++] = '\n'; t->s[t->n] = 0; t->lines++; return; }
        size_t cap = (t->cap ? t->cap : 4096) * 2;
        while (cap < t->n + (size_t)l + 2) cap *= 2;
        char* g = realloc(t->s, cap);
        if (!g) { free(t->s); t->s = NULL; t->cap = 1; return; }
        t->s = g; t->cap = cap;
    }
}
static void append(Text* to, const Text* from)
{
    if (!from->s) return;
    for (const char* p = from->s; *p;) { size_t l = strcspn(p, "\n"); add(to, "%.*s", (int)l, p); p += l + (p[l] == '\n'); }
}

char* se_compile(const SeData* d, const SeVersion* v, const SeAvail* a, int* changes)
{
    Text out = {0}, rows = {0}, added = {0};
    char name[SE_NAME];
    copy(name, sizeof name, v->name);
    for (char* c = name; *c; c++) if (*c == '\r' || *c == '\n') *c = ' ';
    add(&out, "storyedits 1");
    add(&out, "# %s", name);
    char hx[COLO_ROW * 2 + 1];
    SeMember w;
    if (!d->xd) {
        uint8_t* written = calloc((size_t)d->nraw, COLO_ROW);
        uint8_t* has = calloc((size_t)d->nraw + 1, 1);
        uint8_t* shiny = calloc((size_t)d->nraw + 1, 1);   /* the rows an edit makes shiny */
        if (!written || !has || !shiny) { free(written); free(has); free(shiny); free(out.s); return NULL; }
#define RAW_AT(row) ((int)((const SeRaw*)bsearch(&(SeRaw){(row), NULL}, d->raw, (size_t)d->nraw, sizeof *d->raw, raw_cmp) - d->raw))
        for (int t = 0; t < d->ntrainers; t++) {
            if (!v->has_team[t]) continue;
            const SeTrainer* tr = &d->trainers[t];
            for (int k = 0; k < SE_TEAM; k++) {
                const SeMember* original = &tr->team[k], *edit = &v->teams[t][k];
                if (is_shadow(original)) continue;
                if (same_fields(original, edit, d->extras)) continue;
                const int ok = edit->species ? playable(edit, a, &w) : 0;
                if (edit->species && !ok) continue;
                const int row = tr->first + k;
                const uint8_t* base = raw_get(d, row);
                if (!base) continue;
                const int at = RAW_AT(row);
                if (!ok) { memcpy(written + at * COLO_ROW, base, COLO_ROW); written[at * COLO_ROW + 0x0a] = written[at * COLO_ROW + 0x0b] = 0; has[at] = 1; continue; }
                colosseum_row(d, base, &w, written + at * COLO_ROW); has[at] = 1;
                shiny[at] = w.shiny;
                if (w.add_shadow) add(&added, "addshadow 0 %d %d %d 0 0 0 0", tr->index, k, w.level);
            }
        }
        for (int id = 1; id < SE_MAX_SHADOW_ID; id++) {
            if (!v->has_shadow[id]) continue;
            const SeShadow* s = se_shadow(d, id);
            if (!s || se_same(&s->member, &v->shadows[id])) continue;
            if (!playable(&v->shadows[id], a, &w)) continue;
            for (int r = 0; r < s->nrows; r++) {
                const uint8_t* base = raw_get(d, s->rows[r]);
                if (!base) continue;
                const int at = RAW_AT(s->rows[r]);
                colosseum_row(d, base, &w, written + at * COLO_ROW); has[at] = 1;
            }
            if (w.species != s->member.species) add(&out, "shadow %d %d %d", id, s->member.species, w.species);
        }
#undef RAW_AT
        for (int i = 0; i < d->nraw; i++) if (has[i]) { hex_encode(hx, written + i * COLO_ROW, COLO_ROW); add(&out, "row 0 %d %s%s", d->raw[i].key, hx, shiny[i] && d->extras ? " shiny" : ""); }
        append(&out, &added);
        free(written); free(has); free(shiny);
    } else {
        int next[8];
        for (int k = 0; k < 8; k++) next[k] = d->deck_count[k];
        uint8_t row_bytes[XD_ROW];
        for (int t = 0; t < d->ntrainers; t++) {
            if (!v->has_team[t]) continue;
            const SeTrainer* tr = &d->trainers[t];
            for (int k = 0; k < SE_TEAM; k++) {
                const SeMember* original = &tr->team[k], *edit = &v->teams[t][k];
                if (is_shadow(original)) continue;
                if (same_fields(original, edit, d->extras)) continue;
                const int ok = edit->species ? playable(edit, a, &w) : 0;
                if (edit->species && !ok) continue;
                if (!ok) { add(&out, "team %d %d %d 0", tr->deck, tr->index, k); continue; }
                int row = original->species && !original->shared ? original->row : 0;
                if (!row) { row = tr->deck >= 0 && tr->deck < 8 ? next[tr->deck]++ : 0; add(&out, "team %d %d %d %d", tr->deck, tr->index, k, row); }
                xd_row(original->species ? raw_get(d, tr->deck * 65536 + original->row) : NULL, &w, row_bytes);
                hex_encode(hx, row_bytes, XD_ROW);
                add(&rows, "row %d %d %s%s", tr->deck, row, hx, w.shiny && d->extras ? " shiny" : "");
                if (w.add_shadow) add(&added, "addshadow %d %d %d %d %d %d %d %d", tr->deck, tr->index, k, w.level, w.sm[0], w.sm[1], w.sm[2], w.sm[3]);
            }
        }
        for (int id = 1; id < SE_MAX_SHADOW_ID; id++) {
            if (!v->has_shadow[id]) continue;
            const SeShadow* s = se_shadow(d, id);
            if (!s || se_same(&s->member, &v->shadows[id])) continue;
            if (!playable(&v->shadows[id], a, &w)) continue;
            const int row = s->rows[0];
            xd_row(raw_get(d, 1 * 65536 + row), &w, row_bytes);
            hex_encode(hx, row_bytes, XD_ROW);
            add(&rows, "row 1 %d %s", row, hx);
            add(&out, "dark %d %d %d %d %d %d", id, w.level, w.sm[0], w.sm[1], w.sm[2], w.sm[3]);
            if (w.species != s->member.species) add(&out, "shadow %d %d %d", id, s->member.species, w.species);
        }
        append(&out, &rows);
        append(&out, &added);
    }
    /* the shops: an item this play has no row for isn't sold */
    uint8_t* sold = calloc(65536, 1);
    if (!sold) { free(out.s); free(rows.s); free(added.s); return NULL; }
    for (int id = 0; id < SE_MAX_SHOPS; id++) {
        if (!v->has_shop[id] || id >= d->nshops) continue;
        const SeShop* shop = &d->shops[id];
        if (shop->locked) continue;
        int same = shop->n == v->shop_n[id];
        for (int k = 0; same && k < shop->n; k++) same = shop->items[k] == v->shop_items[id][k];
        if (same) continue;
        char line[1024];
        int l = snprintf(line, sizeof line, "shop %d", id);
        for (int k = 0; k < v->shop_n[id] && l < (int)sizeof line - 8; k++) {
            const int item = v->shop_items[id][k];
            if (!a->items[item]) continue;
            sold[item] = 1;
            l += snprintf(line + l, sizeof line - l, " %d", item);
        }
        add(&out, "%s", line);
    }
    /* the prices: the version's own, and each later item's that a shop sells */
    for (int item = 1; item < 65536; item++) {
        int priced = 0;
        for (int k = 0; k < v->nprices && !priced; k++) priced = v->prices[k].item == item;
        if (!priced && sold[item]) { const SeItem* it = se_item(d, item); priced = it && it->group[0]; }
        if (!priced || !a->items[item]) continue;
        int price, coupons;
        se_item_price(d, v, item, &price, &coupons);
        add(&out, "price %d %d %d", item, price, coupons);
    }
    free(sold); free(rows.s); free(added.s);
    if (d->extras) {
        /* quotes (the trainers in the disc's order), Poké Spots, chests and TMs, each by id */
        for (int t = 0; t < d->ntrainers; t++) {
            for (int q = 0; q < v->nquotes; q++) {
                if (v->quotes[q].trainer != t) continue;
                for (int slot = 0; slot < 3; slot++) {
                    if (!v->quotes[q].line[slot][0]) continue;
                    char u[SE_QUOTE * 4 + 1];
                    size_t l = 0;
                    for (const unsigned char* c = (const unsigned char*)v->quotes[q].line[slot]; *c;) {
                        unsigned cp = *c < 0x80 ? *c++ : *c < 0xe0 ? (unsigned)((c[0] & 0x1f) << 6 | (c[1] & 0x3f)) : (unsigned)((c[0] & 0x0f) << 12 | (c[1] & 0x3f) << 6 | (c[2] & 0x3f));
                        if (cp >= 0x80) c += *c < 0xe0 ? 2 : 3;
                        l += (size_t)snprintf(u + l, sizeof u - l, "%04x", cp);
                    }
                    add(&out, "quote %d %d %d %s", d->trainers[t].deck, d->trainers[t].index, slot, u);
                }
            }
        }
        for (int id = 0; id < SE_MAX_SPOT; id++) {
            if (!v->spot_n[id]) continue;
            char line[SE_MAX_VISITORS * 7 + 16];
            int l = snprintf(line, sizeof line, "spot %d", id), any = 0;
            for (int k = 0; k < v->spot_n[id]; k++) if (a->species[v->spot_species[id][k]]) { l += snprintf(line + l, sizeof line - l, " %d", v->spot_species[id][k]); any = 1; }
            if (any) add(&out, "%s", line);
        }
        for (int id = 0; id < SE_MAX_CHEST; id++) if (v->chest_item[id] && a->items[v->chest_item[id]]) add(&out, "chest %d %d %d", id, v->chest_item[id], v->chest_count[id]);
        for (int id = 1; id < SE_MAX_TM; id++) if (v->tm_move[id] && a->moves[v->tm_move[id]]) add(&out, "tm %d %d", id, v->tm_move[id]);
    }
    if (changes) *changes = out.lines - 2;
    return out.s;
}

/* ---------------------------------------------------------------- the editor */
static SeMember empty_member(void) { SeMember m; memset(&m, 0, sizeof m); m.ability = m.nature = m.gender = -1; return m; }
const SeMember* se_original_of(const SeData* d, int t, int k)
{
    const SeMember* o = &d->trainers[t].team[k];
    if (is_shadow(o)) { const SeShadow* s = se_shadow(d, o->shadow); if (s) return &s->member; }
    return o;
}
const SeMember* se_member_of(const SeData* d, const SeVersion* v, int t, int k)
{
    const SeMember* o = &d->trainers[t].team[k];
    if (is_shadow(o)) {
        if (v && o->shadow < SE_MAX_SHADOW_ID && v->has_shadow[o->shadow]) return &v->shadows[o->shadow];
        const SeShadow* s = se_shadow(d, o->shadow);
        return s ? &s->member : NULL;
    }
    const SeMember* m = v && v->has_team[t] ? &v->teams[t][k] : o;
    return m->species ? m : NULL;
}
/* XD's own rows of Bonsly and Munchlax have no National number: an older team's are the Generation 4 ones (normalizeMember) */
int se_member_species(const SeData* d, int species)
{
    return d->xd && species == 413 ? 466 : d->xd && species == 414 ? 474 : species;
}
/* a member as an edit keeps it (story-edits.js normalizeMember): values the game's lists haven't are put right, as the
 * PC does when a version is saved (one trainer on Colosseum's disc holds item 65535) */
static void normalize(const SeData* d, SeMember* m)
{
    if (!m->species) return;
    m->species = (int16_t)se_member_species(d, m->species);
    if (!se_species(d, m->species)) { const int16_t sh = m->shadow; *m = empty_member(); m->shadow = sh; return; }
    if (m->level < 1 || m->level > 100) m->level = 5;
    if (m->item && (!se_item(d, m->item) || se_item(d, m->item)->bag)) m->item = 0;   /* (a Game Corner item is never held) */
    for (int k = 0; k < 4; k++) {
        if (m->moves[k] && !se_move(d, m->moves[k])) m->moves[k] = 0;
        if (m->has_sm && m->sm[k] && !se_move(d, m->sm[k])) m->sm[k] = 0;
    }
    if (m->ability < 0 ? !d->ability_random : m->ability > 2) m->ability = 0;
    if (m->nature > 24) m->nature = -1;
    if (m->gender > 2) m->gender = -1;
    if (!m->has_ivs && !d->iv_random) { m->has_ivs = 1; memset(m->ivs, 0, sizeof m->ivs); }
    for (int k = 0; k < 6; k++) {
        if (m->has_ivs && (m->ivs[k] < 0 || m->ivs[k] > 31)) m->ivs[k] = 0;
        if (m->evs[k] < 0 || m->evs[k] > d->ev_max) m->evs[k] = 0;
    }
    if (d->xd && m->nature < 0) { m->gender = -1; m->has_ivs = 0; memset(m->ivs, 0, sizeof m->ivs); }
}
SeMember* se_team_for(const SeData* d, SeVersion* v, int t)
{
    if (!v->has_team[t]) {
        for (int k = 0; k < SE_TEAM; k++) {
            const SeMember* o = &d->trainers[t].team[k];
            if (is_shadow(o)) { v->teams[t][k] = empty_member(); v->teams[t][k].shadow = o->shadow; }
            else { v->teams[t][k] = *o; normalize(d, &v->teams[t][k]); }
        }
        v->has_team[t] = 1;
    }
    return v->teams[t];
}
SeMember* se_member_to_change(const SeData* d, SeVersion* v, int t, int k)
{
    const SeMember* o = &d->trainers[t].team[k];
    if (is_shadow(o)) {
        const SeShadow* s = se_shadow(d, o->shadow);
        if (!s) return NULL;
        if (!v->has_shadow[o->shadow]) { v->shadows[o->shadow] = s->member; normalize(d, &v->shadows[o->shadow]); v->has_shadow[o->shadow] = 1; }
        return &v->shadows[o->shadow];
    }
    SeMember* m = &se_team_for(d, v, t)[k];
    return m->species ? m : NULL;
}
int se_teams_match(const SeData* d, const SeVersion* v, int a, int b)
{
    for (int k = 0; k < SE_TEAM; k++) {
        if (is_shadow(&d->trainers[a].team[k]) || is_shadow(&d->trainers[b].team[k])) continue;
        const SeMember* x = se_member_of(d, v, a, k), *y = se_member_of(d, v, b, k);
        SeMember e = empty_member();
        if (!same_match(x ? x : &e, y ? y : &e)) return 0;
    }
    return 1;
}
int se_linked_partner(const SeData* d, const SeVersion* v, int t, int k, const uint8_t* unlinked)
{
    const int p = d->pair[t];
    if (p < 0 || (unlinked && unlinked[t < p ? t : p])) return -1;
    if (is_shadow(&d->trainers[t].team[k]) || is_shadow(&d->trainers[p].team[k]) || !se_teams_match(d, v, t, p)) return -1;
    return p;
}
void se_mirror(const SeData* d, SeVersion* v, int t, int partner, int k)
{
    if (partner < 0) return;
    SeMember copy_ = se_team_for(d, v, t)[k];
    SeMember* was = &se_team_for(d, v, partner)[k];
    if (copy_.species) {
        copy_.add_shadow = 0; copy_.has_sm = 0; memset(copy_.sm, 0, sizeof copy_.sm);
        if (was->species && was->add_shadow) { copy_.shiny = 0; copy_.add_shadow = 1; copy_.has_sm = was->has_sm; memcpy(copy_.sm, was->sm, sizeof copy_.sm); }
    } else copy_ = empty_member();
    *was = copy_;
}
void se_level_up_moves(const SeData* d, int species, int level, int16_t out[4])
{
    const SeSpecies* s = se_species(d, species);
    int n = 0;
    int16_t got[4] = {0};
    for (int i = s ? s->learn + s->nlearn - 1 : -1; s && i >= s->learn && n < 4; i--) {   /* the latest ones, each once */
        if (d->learn[i][0] > level || !d->learn[i][1]) continue;
        int dup = 0;
        for (int k = 0; k < n; k++) dup |= got[k] == d->learn[i][1];
        if (!dup) got[n++] = d->learn[i][1];
    }
    for (int k = 0; k < 4; k++) out[k] = k < n ? got[n - 1 - k] : 0;
}
void se_new_member(const SeData* d, const SeVersion* v, int t, SeMember* m)
{
    int level = 0;
    for (int k = 0; k < SE_TEAM; k++) { const SeMember* x = se_member_of(d, v, t, k); if (x && x->level > level) level = x->level; }
    if (!level) level = 10;
    *m = empty_member();
    m->species = (int16_t)d->species[0].id;
    m->level = (int16_t)level;
    se_level_up_moves(d, m->species, level, m->moves);
    m->ability = 0;
    if (d->xd) { m->nature = 0; m->gender = 0; }
    m->has_ivs = !d->iv_random;
}
int se_trainer_edited(const SeData* d, const SeVersion* v, int t)
{
    if (!v) return 0;
    if (se_quoted(v, t)) return 1;
    SeMember e = empty_member();
    for (int k = 0; k < SE_TEAM; k++) {
        const SeMember* a = se_original_of(d, t, k), *b = se_member_of(d, v, t, k);
        if (!se_same(a && a->species ? a : &e, b ? b : &e)) return 1;
    }
    return 0;
}
int se_shadow_edited(const SeData* d, const SeVersion* v, int id)
{
    const SeShadow* s = se_shadow(d, id);
    return v && s && v->has_shadow[id] && !se_same(&s->member, &v->shadows[id]);
}
int se_added_shadows(const SeData* d, const SeVersion* v)
{
    int n = 0;
    for (int t = 0; v && t < d->ntrainers; t++) if (v->has_team[t]) for (int k = 0; k < SE_TEAM; k++) n += v->teams[t][k].species && v->teams[t][k].add_shadow;
    return n;
}
int se_added_limit(const SeData* d) { return d->xd ? 44 : 48; }
int se_shop_items(const SeData* d, const SeVersion* v, int shop, const uint16_t** items)
{
    if (v && v->has_shop[shop]) { *items = v->shop_items[shop]; return v->shop_n[shop]; }
    *items = d->shops[shop].items;
    return d->shops[shop].n;
}
static int price_at(const SeVersion* v, int item) { for (int k = 0; v && k < v->nprices; k++) if (v->prices[k].item == item) return k; return -1; }
int se_shop_edited(const SeData* d, const SeVersion* v, int shop)
{
    if (!v) return 0;
    const uint16_t* items;
    const int n = se_shop_items(d, v, shop, &items);
    if (v->has_shop[shop]) {
        if (n != d->shops[shop].n) return 1;
        for (int k = 0; k < n; k++) if (items[k] != d->shops[shop].items[k]) return 1;
    }
    for (int k = 0; k < n; k++) if (price_at(v, items[k]) >= 0) return 1;
    return 0;
}
void se_shop_set(SeVersion* v, int shop, const uint16_t* items, int n)
{
    if (n > SE_MAX_SHOP_ITEMS) n = SE_MAX_SHOP_ITEMS;
    memmove(v->shop_items[shop], items, (size_t)n * sizeof *items);
    v->shop_n[shop] = n;
    v->has_shop[shop] = 1;
}
void se_item_price(const SeData* d, const SeVersion* v, int item, int* price, int* coupons)
{
    const SeItem* it = se_item(d, item);
    const int k = price_at(v, item);
    *price = k >= 0 ? v->prices[k].price : it ? it->price : 0;
    *coupons = k >= 0 ? v->prices[k].coupons : it ? it->coupons : 0;
}
void se_set_price(const SeData* d, SeVersion* v, int item, int price, int coupons)
{
    const SeItem* it = se_item(d, item);
    const int k = price_at(v, item);
    if (price == (it ? it->price : 0) && coupons == (it ? it->coupons : 0)) {
        if (k >= 0) v->prices[k] = v->prices[--v->nprices];
        return;
    }
    if (k >= 0) { v->prices[k].price = price; v->prices[k].coupons = coupons; return; }
    SePrice* g = realloc(v->prices, (size_t)(v->nprices + 1) * sizeof *g);
    if (!g) return;
    v->prices = g;
    v->prices[v->nprices++] = (SePrice){item, price, coupons};
}
void se_reset_trainer(const SeData* d, SeVersion* v, int t, int partner)
{
    v->has_team[t] = 0;
    if (partner >= 0) v->has_team[partner] = 0;
    for (int k = 0; k < SE_TEAM; k++) { const SeMember* o = &d->trainers[t].team[k]; if (is_shadow(o) && o->shadow < SE_MAX_SHADOW_ID) v->has_shadow[o->shadow] = 0; }
    se_quote_set(d, v, t, 0, ""); se_quote_set(d, v, t, 1, ""); se_quote_set(d, v, t, 2, "");   /* (not its partner's quotes: the PC resets the one) */
}
SeSummary se_summarize(const SeData* d, const SeVersion* v)
{
    SeSummary s = {0, 0, 0, 0, 0, 0, 0, 0};
    if (!v) return s;
    SeMember e = empty_member();
    for (int t = 0; t < d->ntrainers; t++) {
        if (!v->has_team[t]) continue;
        for (int k = 0; k < SE_TEAM; k++) {
            const SeMember* o = &d->trainers[t].team[k];
            if (is_shadow(o)) continue;
            if (!se_same(o->species ? o : &e, &v->teams[t][k])) { s.trainers++; break; }
        }
    }
    for (int id = 1; id < SE_MAX_SHADOW_ID; id++) s.shadows += se_shadow_edited(d, v, id);
    for (int id = 0; id < d->nshops; id++) {
        if (!v->has_shop[id]) continue;
        int same = d->shops[id].n == v->shop_n[id];
        for (int k = 0; same && k < v->shop_n[id]; k++) same = d->shops[id].items[k] == v->shop_items[id][k];
        s.shops += !same;
    }
    s.prices = v->nprices;
    for (int q = 0; q < v->nquotes; q++) s.quotes++;
    for (int id = 0; id < SE_MAX_SPOT; id++) s.spots += v->spot_n[id] > 0;
    for (int id = 0; id < SE_MAX_CHEST; id++) s.chests += v->chest_item[id] > 0;
    for (int id = 1; id < SE_MAX_TM; id++) s.tms += v->tm_move[id] > 0;
    return s;
}

/* ---------------------------------------------------------------- the field: quotes, chests, TMs, Poké Spots */
/* quoteText (story-edits.js): the letters a battle's dialogue window shows (space to ~, À to ÿ, ’ “ ” …), trimmed, 28 at most */
void se_quote_clean(const char* in, char* out, size_t n)
{
    unsigned cps[SE_QUOTE * 2];
    int nc = 0;
    for (const unsigned char* c = (const unsigned char*)(in ? in : ""); *c && nc < (int)(sizeof cps / sizeof *cps);) {
        unsigned cp;
        int len;
        if (*c < 0x80) { cp = *c; len = 1; }
        else if ((*c & 0xe0) == 0xc0 && (c[1] & 0xc0) == 0x80) { cp = (unsigned)((c[0] & 0x1f) << 6 | (c[1] & 0x3f)); len = 2; }
        else if ((*c & 0xf0) == 0xe0 && (c[1] & 0xc0) == 0x80 && (c[2] & 0xc0) == 0x80) { cp = (unsigned)((c[0] & 0x0f) << 12 | (c[1] & 0x3f) << 6 | (c[2] & 0x3f)); len = 3; }
        else { c++; continue; }   /* (a letter the window has none of, or not UTF-8) */
        c += len;
        if ((cp >= 0x20 && cp <= 0x7e) || (cp >= 0xc0 && cp <= 0xff) || cp == 0x2019 || cp == 0x201c || cp == 0x201d || cp == 0x2026) cps[nc++] = cp;
    }
    int lo = 0, hi = nc;
    while (lo < hi && cps[lo] == ' ') lo++;
    while (hi > lo && cps[hi - 1] == ' ') hi--;
    if (hi - lo > 28) hi = lo + 28;
    size_t l = 0;
    for (int i = lo; i < hi; i++) {
        const unsigned cp = cps[i];
        if (l + 4 >= n) break;
        if (cp < 0x80) out[l++] = (char)cp;
        else if (cp < 0x800) { out[l++] = (char)(0xc0 | cp >> 6); out[l++] = (char)(0x80 | (cp & 0x3f)); }
        else { out[l++] = (char)(0xe0 | cp >> 12); out[l++] = (char)(0x80 | ((cp >> 6) & 0x3f)); out[l++] = (char)(0x80 | (cp & 0x3f)); }
    }
    if (n) out[l < n ? l : n - 1] = 0;
}
static SeQuote* quote_at(const SeVersion* v, int t)
{
    for (int q = 0; q < v->nquotes; q++) if (v->quotes[q].trainer == t) return &v->quotes[q];
    return NULL;
}
const char* se_quote_of(const SeVersion* v, int t, int slot)
{
    const SeQuote* q = v && slot >= 0 && slot < 3 ? quote_at(v, t) : NULL;
    return q ? q->line[slot] : "";
}
int se_quoted(const SeVersion* v, int t) { return v && quote_at(v, t) != NULL; }
int se_quote_set(const SeData* d, SeVersion* v, int t, int slot, const char* text)
{
    if (t < 0 || t >= d->ntrainers || slot < 0 || slot > 2) return 0;
    char clean[SE_QUOTE];
    se_quote_clean(text, clean, sizeof clean);
    SeQuote* q = quote_at(v, t);
    if (!q) {
        if (!clean[0]) return 1;
        SeQuote* g = realloc(v->quotes, (size_t)(v->nquotes + 1) * sizeof *g);
        if (!g) return 0;
        v->quotes = g;
        q = &v->quotes[v->nquotes++];
        memset(q, 0, sizeof *q);
        q->trainer = t;
    }
    memcpy(q->line[slot], clean, sizeof clean);
    if (!q->line[0][0] && !q->line[1][0] && !q->line[2][0]) *q = v->quotes[--v->nquotes];   /* (all three empty: no edit) */
    return 1;
}
/* chestItem: the disc's ordinary item types, and every later or Game Corner item */
int se_chest_chestable(const SeItem* it) { return it && (it->group[0] || it->kind == 1 || it->kind == 2 || it->kind == 3 || it->kind == 4 || it->kind == 6); }
void se_chest_get(const SeData* d, const SeVersion* v, int i, int* item, int* count)
{
    const int id = d->chests[i].id;
    if (v && v->chest_item[id]) { *item = v->chest_item[id]; *count = v->chest_count[id]; }
    else { *item = d->chests[i].item; *count = d->chests[i].count; }
}
void se_chest_set(const SeData* d, SeVersion* v, int i, int item, int count)
{
    const int id = d->chests[i].id;
    if (count < 1) count = 1;
    if (count > 99) count = 99;
    if (item <= 0 || (item == d->chests[i].item && count == d->chests[i].count)) { v->chest_item[id] = 0; v->chest_count[id] = 0; }
    else { v->chest_item[id] = (uint16_t)item; v->chest_count[id] = (uint8_t)count; }
}
int se_chest_edited(const SeVersion* v, int id) { return v && id >= 0 && id < SE_MAX_CHEST && v->chest_item[id] > 0; }
int se_tm_get(const SeData* d, const SeVersion* v, int i) { return v && v->tm_move[d->tms[i].id] ? v->tm_move[d->tms[i].id] : d->tms[i].move; }
void se_tm_set(const SeData* d, SeVersion* v, int i, int move) { v->tm_move[d->tms[i].id] = move == d->tms[i].move ? 0 : (uint16_t)move; }
int se_tm_edited(const SeVersion* v, int id) { return v && id >= 1 && id < SE_MAX_TM && v->tm_move[id] > 0; }
int se_spot_get(const SeData* d, const SeVersion* v, int i, const uint16_t** species)
{
    const int id = d->spots[i].id;
    if (v && v->spot_n[id]) { *species = v->spot_species[id]; return v->spot_n[id]; }
    *species = d->spots[i].species;
    return d->spots[i].n;
}
int se_spot_edited(const SeVersion* v, int id) { return v && id >= 0 && id < SE_MAX_SPOT && v->spot_n[id] > 0; }
int se_spot_add(const SeData* d, SeVersion* v, int i, int species)
{
    const int id = d->spots[i].id;
    if (species <= 0 || species >= 65536 || species == 413 || species == 414 || v->spot_n[id] >= SE_MAX_VISITORS) return 0;
    for (int k = 0; k < v->spot_n[id]; k++) if (v->spot_species[id][k] == species) return 0;
    v->spot_species[id][v->spot_n[id]++] = (uint16_t)species;
    return 1;
}
void se_spot_remove(const SeData* d, SeVersion* v, int i, int k)
{
    const int id = d->spots[i].id;
    if (k < 0 || k >= v->spot_n[id]) return;
    memmove(&v->spot_species[id][k], &v->spot_species[id][k + 1], (size_t)(v->spot_n[id] - k - 1) * sizeof v->spot_species[id][0]);
    v->spot_n[id]--;
}
void se_spot_reset(const SeData* d, SeVersion* v, int i) { v->spot_n[d->spots[i].id] = 0; }

/* ---------------------------------------------------------------- a version as it is shared (normalizeVersion) */
void se_normalize_member(const SeData* d, SeMember* m, int shadow)
{
    normalize(d, m);
    if (!m->species) return;
    if (shadow) { m->shadow = (int16_t)shadow; m->add_shadow = 0; }
    else m->shadow = 0;
    if (shadow || m->add_shadow) m->shiny = 0;
    if (!d->xd || !(shadow || m->add_shadow)) { m->has_sm = 0; memset(m->sm, 0, sizeof m->sm); return; }
    if (!m->has_sm) { m->has_sm = 1; memset(m->sm, 0, sizeof m->sm); }
    if (shadow) return;
    /* (one the edit makes a Shadow Pokémon has Shadow moves only, and at least one) */
    int any = 0, lowest = 0;
    for (int k = 0; k < 4; k++) {
        const SeMove* mv = se_move(d, m->sm[k]);
        if (!mv || !mv->shadow) m->sm[k] = 0;
        any |= m->sm[k];
    }
    for (int i = 0; !any && i < d->nmoves; i++) if (d->moves[i].shadow && (!lowest || d->moves[i].id < lowest)) lowest = d->moves[i].id;
    if (!any) m->sm[0] = (int16_t)lowest;
}
void se_normalize_version(const SeData* d, SeVersion* v)
{
    int added = 0;
    for (int t = 0; t < d->ntrainers; t++) {
        if (!v->has_team[t]) continue;
        int any = 0;
        for (int k = 0; k < SE_TEAM; k++) {
            const SeMember* o = &d->trainers[t].team[k];
            SeMember* m = &v->teams[t][k];
            if (is_shadow(o)) { *m = empty_member(); m->shadow = o->shadow; any = 1; continue; }
            if (!m->species) { *m = empty_member(); continue; }
            se_normalize_member(d, m, 0);
            if (m->species && m->add_shadow && (!d->trainers[t].story || ++added > se_added_limit(d))) { m->add_shadow = 0; m->has_sm = 0; memset(m->sm, 0, sizeof m->sm); }
            any |= m->species != 0;
        }
        if (!any) v->has_team[t] = 0;
    }
    for (int id = 1; id < SE_MAX_SHADOW_ID; id++) {
        if (!v->has_shadow[id]) continue;
        const SeShadow* s = se_shadow(d, id);
        if (s) se_normalize_member(d, &v->shadows[id], id);
        if (!s || !v->shadows[id].species) { v->has_shadow[id] = 0; continue; }
        if (s->fixed) v->shadows[id].species = s->member.species;
    }
    for (int id = 0; id < SE_MAX_SHOPS; id++) {
        if (!v->has_shop[id]) continue;
        if (id >= d->nshops || d->shops[id].locked) { v->has_shop[id] = 0; continue; }
        int n = 0;
        for (int k = 0; k < v->shop_n[id]; k++) {
            const uint16_t item = v->shop_items[id][k];
            int dup = !se_item(d, item);
            for (int j = 0; j < n; j++) dup |= v->shop_items[id][j] == item;
            if (!dup) v->shop_items[id][n++] = item;
        }
        v->shop_n[id] = n;
    }
}

/* ---------------------------------------------------------------- competitive movesets (competitive-moves.js pick) */
static const SeSet* set_of(const SeData* d, const SeAvail* a, int species, const SeSetRules** rules)
{
    *rules = NULL;
    for (int i = 0; i < d->nsetrules; i++) if (d->setrules[i].rules == a->rules) *rules = &d->setrules[i];
    for (int i = 0; *rules && i < d->nsetlists; i++) if (d->setlists[i].era == (*rules)->era && d->setlists[i].species == species) return &d->setlists[i];
    return NULL;
}
static int in_list(const int* list, int n, int id) { for (int i = 0; i < n; i++) if (list[i] == id) return 1; return 0; }
int se_has_set(const SeData* d, const SeAvail* a, int species) { const SeSetRules* r; return set_of(d, a, species, &r) != NULL; }
int se_competitive_moves(const SeData* d, const SeVersion* v, const SeAvail* a, int t, const SeMember* m, int16_t out[4])
{
    const SeSetRules* r;
    const SeSet* set = set_of(d, a, m->species, &r);
    if (!set) return 0;
    int careful = 0;   /* (Colosseum: a team with a Shadow Pokémon goes without moves that hit its own partner) */
    for (int k = 0; !d->xd && k < SE_TEAM; k++) {
        const SeMember* x = se_member_of(d, v, t, k);
        careful |= is_shadow(&d->trainers[t].team[k]) || (x && x->add_shadow);
    }
#define UNSAFE(id) (careful && in_list(r->partner, r->npartner, (id)))
#define ATTACK(id) in_list(r->attack, r->nattack, (id))
#define CHOSEN(id) (got[0] == (id) || got[1] == (id) || got[2] == (id) || got[3] == (id))
    int16_t own[4], got[4] = {0};
    int n = 0, damaging = 0, spare = 0;
    se_level_up_moves(d, m->species, m->level, own);
    for (int i = 0; i < set->n; i++) {
        const int id = d->sets[set->at + i][0];
        if (d->sets[set->at + i][1] > m->level || !se_move(d, id) || !a->moves[id] || UNSAFE(id)) continue;
        if (n < 4) { got[n++] = (int16_t)id; damaging |= ATTACK(id); }
        else if (!spare && ATTACK(id)) spare = id;
    }
    if (!n) return 0;
    for (int j = 3; j >= 0 && !spare; j--) if (own[j] && !CHOSEN(own[j]) && ATTACK(own[j]) && !UNSAFE(own[j])) spare = own[j];
    for (int j = 3; j >= 0 && n < 4; j--) if (own[j] && !CHOSEN(own[j]) && !UNSAFE(own[j])) { got[n++] = own[j]; damaging |= ATTACK(own[j]); }
    if (!damaging && spare) got[n < 3 ? n : 3] = (int16_t)spare;
    memcpy(out, got, sizeof got);
    return 1;
#undef UNSAFE
#undef ATTACK
#undef CHOSEN
}

/* ---------------------------------------------------------------- "Your run" (parseRunTeams, runTeams) */
/* a row of the game's table as a member (colosseumRowMember, xdRowMember); species 0: none */
static SeMember row_member(const SeData* d, const uint8_t* b, int row)
{
    SeMember m = empty_member();
    if (!b) return m;
    m.has_ivs = 1;
    m.row = (int16_t)row;
    if (!d->xd) {
        if (!(m.species = (int16_t)be16(b + 0x0a))) return empty_member();
        m.level = b[0x04]; m.item = (int16_t)be16(b + 0x12); m.shadow = b[0x03];
        m.ability = b[0x00] == RANDOM ? -1 : b[0x00]; m.gender = b[0x01] == RANDOM ? -1 : b[0x01]; m.nature = b[0x02] == RANDOM ? -1 : b[0x02];
        m.has_ivs = 0;
        for (int i = 0; i < 6; i++) m.has_ivs |= b[0x1c + i] != RANDOM;
        for (int i = 0; i < 6; i++) { m.ivs[i] = !m.has_ivs ? 0 : b[0x1c + i] > 31 ? 31 : b[0x1c + i]; m.evs[i] = (int16_t)be16(b + 0x22 + i * 2); }
        for (int i = 0; i < 4; i++) m.moves[i] = (int16_t)be16(b + 0x36 + i * 8);
        return m;
    }
    if (!(m.species = (int16_t)be16(b))) return empty_member();
    const int random = b[0x1f] >> 7;
    m.level = b[0x02]; m.item = (int16_t)be16(b + 0x04);
    m.ability = (b[0x1f] & 0x40) ? 2 : b[0x1e] & 1;
    m.nature = random ? -1 : b[0x1e] >> 3 > 24 ? 24 : b[0x1e] >> 3; m.gender = random ? -1 : (b[0x1e] >> 1) & 3;
    m.has_ivs = !random;
    for (int i = 0; i < 6; i++) { m.ivs[i] = random ? 0 : b[0x08 + i] > 31 ? 31 : b[0x08 + i]; m.evs[i] = b[0x0e + i]; }
    for (int i = 0; i < 4; i++) m.moves[i] = (int16_t)be16(b + 0x14 + i * 2);
    return m;
}
typedef struct { int id; uint8_t b[COLO_ROW]; } RunRow;
static int run_row_cmp(const void* a, const void* b) { return ((const RunRow*)a)->id - ((const RunRow*)b)->id; }
static const uint8_t* run_row(const RunRow* rows, int n, int id)
{
    for (int lo = 0, hi = n - 1; lo <= hi;) { const int mid = (lo + hi) / 2; if (rows[mid].id == id) return rows[mid].b; if (rows[mid].id < id) lo = mid + 1; else hi = mid - 1; }
    return NULL;
}
/* one of the game's files put into r: 1 when it is of this game, run and key */
static int run_file(const SeData* d, SeRun* r, const char* path, int deck, const char* seed, int options, int gens, const char* key)
{
    char* all = fs_read_all(path, NULL);
    if (!all) return 0;
    const int size = d->xd ? XD_ROW : COLO_ROW;
    RunRow* rows = NULL, *dark = NULL;
    int nrows = 0, crows = 0, ndark = 0, cdark = 0, ok = 0, right_key = 0, head = 0, any = 0;
    struct { int flags, slots[SE_TEAM]; }* slots = NULL;
    uint8_t* has_slots = NULL;
    int nslots = 0;
    char game[16];
    if (d->xd) {
        for (int t = 0; t < d->ntrainers; t++) if (d->trainers[t].deck == deck && d->trainers[t].index >= nslots) nslots = d->trainers[t].index + 1;
        slots = calloc((size_t)nslots + 1, sizeof *slots); has_slots = calloc((size_t)nslots + 1, 1);
        if (!slots || !has_slots) goto nomem;
    }
    for (char* at = all; *at;) {
        char* line = at;
        size_t l = strcspn(at, "\n");
        at += l + (at[l] == '\n');
        line[l] = 0;
        if (l && line[l - 1] == '\r') line[--l] = 0;
        if (!head) {
            int kind = 0;
            head = 1;
            const int got = sscanf(line, "storyteams 1 %15s deck %d", game, &kind);
            if (got < 1 || strcmp(game, d->xd ? "xd" : "colosseum") || (d->xd && kind != deck)) break;
            continue;
        }
        char s[16];
        int id, o, g, at_hex = 0;
        if (sscanf(line, "run %15s %d %d", s, &o, &g) == 3) ok = !strcasecmp(s, seed) && o == options && g == gens;
        else if (!strncmp(line, "key ", 4)) right_key = !strcmp(line + 4, key);
        else if (sscanf(line, "row %d %n", &id, &at_hex) == 1 && at_hex && strlen(line + at_hex) == (size_t)size * 2) {
            GROW(rows, nrows, crows);
            rows[nrows].id = id;
            hex_decode(line + at_hex, rows[nrows++].b, size);
        } else if (sscanf(line, "ddpk %d %n", &id, &at_hex) == 1 && at_hex && strlen(line + at_hex) == 0x18 * 2) {
            GROW(dark, ndark, cdark);
            dark[ndark].id = id;
            hex_decode(line + at_hex, dark[ndark++].b, 0x18);
        } else if (d->xd && !strncmp(line, "dtnr ", 5)) {
            int f, q[SE_TEAM];
            if (sscanf(line, "dtnr %d %d %d %d %d %d %d %d", &id, &f, &q[0], &q[1], &q[2], &q[3], &q[4], &q[5]) != 8 || id < 0 || id >= nslots) continue;
            slots[id].flags = f; memcpy(slots[id].slots, q, sizeof q); has_slots[id] = 1;
        }
    }
    if (!ok || !right_key) goto done;
    any = 1;
    qsort(rows, (size_t)nrows, sizeof *rows, run_row_cmp);
#define ROW(kind, row) row_member(d, run_row(rows, nrows, (row)) ? run_row(rows, nrows, (row)) : raw_get(d, d->xd ? (kind) * 65536 + (row) : (row)), (row))
    if (!d->xd) {
        for (int t = 0; t < d->ntrainers; t++) { r->has_team[t] = 1; for (int k = 0; k < SE_TEAM; k++) r->teams[t][k] = ROW(0, d->trainers[t].first + k); }
        for (int i = 0; i < d->nshadows; i++) {
            const SeShadow* s = &d->shadows[i];
            r->shadows[s->id] = ROW(0, s->member.row ? s->member.row : s->nrows ? s->rows[0] : 0);
            r->has_shadow[s->id] = r->shadows[s->id].species != 0;
        }
        /* an extra Shadow Pokémon (More Shadow Pokémon's, the editor's added ones) is a trainer's row the run gave an id */
        for (int t = 0; t < d->ntrainers; t++) for (int k = 0; k < SE_TEAM; k++) {
            const SeMember* m = &r->teams[t][k];
            if (is_shadow(m) && m->shadow < SE_MAX_SHADOW_ID && !r->has_shadow[m->shadow]) { r->shadows[m->shadow] = *m; r->has_shadow[m->shadow] = 1; }
        }
        r->decks[0] = 1;
    } else {
        for (int i = 0; deck == 1 && i < ndark; i++) {
            const uint8_t* b = dark[i].b;
            const int id = dark[i].id;
            if (id <= 0 || id >= SE_MAX_SHADOW_ID) continue;
            SeMember m = ROW(1, be16(b + 0x06));
            if (!m.species) continue;
            m.shadow = (int16_t)id; m.has_sm = 1;
            if (b[0x02]) m.level = b[0x02];
            for (int k = 0; k < 4; k++) m.sm[k] = (int16_t)be16(b + 0x0c + k * 2);
            r->shadows[id] = m; r->has_shadow[id] = 1;
        }
        for (int t = 0; t < d->ntrainers; t++) {
            const SeTrainer* tr = &d->trainers[t];
            if (tr->deck != deck || !has_slots[tr->index]) continue;
            r->has_team[t] = 1;
            for (int k = 0; k < SE_TEAM; k++) {
                const int ref = slots[tr->index].slots[k];
                if (!ref) r->teams[t][k] = empty_member();
                else if (slots[tr->index].flags & (1 << k)) r->teams[t][k] = ref > 0 && ref < SE_MAX_SHADOW_ID && r->has_shadow[ref] ? r->shadows[ref] : empty_member();
                else r->teams[t][k] = ROW(deck, ref);
            }
        }
        r->decks[deck] = 1;
    }
#undef ROW
done:
nomem:
    free(all); free(rows); free(dark); free(slots); free(has_slots);
    return any;
}
SeRun* se_run_read(const SeData* d, const char* file, const char* seed, int options, int gens, const char* key)
{
    static const int DECKS[3] = {1, 2, 6};
    SeRun* r = calloc(1, sizeof *r);
    if (!r) return NULL;
    r->teams = calloc((size_t)team_count(d), sizeof *r->teams);
    r->has_team = calloc((size_t)team_count(d), 1);
    if (!r->teams || !r->has_team) { se_run_free(r); return NULL; }
    for (int i = 0; i < (d->xd ? 3 : 1); i++) {
        char path[400];
        struct stat st;
        if (d->xd) snprintf(path, sizeof path, "%s-deck%d", file, DECKS[i]); else copy(path, sizeof path, file);
        if (stat(path, &st) || !run_file(d, r, path, d->xd ? DECKS[i] : 0, seed, options, gens, key)) continue;
        r->files++;
        if ((long long)st.st_mtime > r->when) r->when = (long long)st.st_mtime;
    }
    return r;
}
void se_run_free(SeRun* r) { if (r) { free(r->teams); free(r->has_team); free(r); } }
const SeMember* se_run_member(const SeRun* r, int t, int k) { return r->has_team[t] && r->teams[t][k].species ? &r->teams[t][k] : NULL; }
