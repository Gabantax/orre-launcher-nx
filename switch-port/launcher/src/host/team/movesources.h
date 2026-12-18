/* "Only legal Pokémon", the moves together: src/formats.js moveSourceProblems and what it calls (checkMoveSource,
 * intersectSources, eggFather, sourceProblem, ...), which follow Pokémon Showdown's team validator. Included once, by teambuild.c.
 *
 * The data is the learnset files' SOURCES (src/gen{3,4,6,7}-learnsets.js, scripts/generation-data/move-sources.js), written by
 * tables.js into launcher_tables.h as MS_LINES_<rules' generation>: one compact line per species, read here as those files'
 * own parse() reads it. Nothing is copied by hand, so a new PC pin brings its data with the next build.
 *
 * Kept as the JS has it, so the same Pokémon give the same sentence (launcher/test/teambuild-test.sh checks that on every Pokémon
 * of every rules, test/move-sources.test.js's cases and random sets):
 *   - a source is "<gen>E[prevo id]", "<gen>S<place> <species>", "5D<species>" or "7V" (MsSrc compares every field);
 *   - `limited` is undefined, null or a list (MS_LIM_*); addSource REPLACES it with [move], addGen sets null;
 *   - intersectSources may push into the set's own list, which the clash restore of checkMoveSource keeps (JS aliasing). */
#ifndef MOVESOURCES_H
#define MOVESOURCES_H

#define MS_GENS 4
static const int MS_RULES[MS_GENS] = {3, 4, 6, 7};
static const int MS_HM_GEN3[] = {15, 19, 57, 70, 148, 249, 127, 291};   /* Cut, Fly, Surf, Strength, Flash, Rock Smash, Waterfall, Dive */
static const int MS_HM_GEN4[] = {15, 19, 57, 70, 249, 127, 434};        /* ... and Rock Climb (not Flash or Dive) */
#define MS_DEFOG 435
#define MS_WHIRLPOOL 250
#define MS_MAXMOVES 4
#define MS_CAP 1024      /* a list of sources (the most any Pokémon has is far below) */
#define MS_LIMCAP 32
#define MS_BEFORE_HIDDEN "%s has its hidden ability, so it can't have moves only learned before Generation 5."

typedef struct { int8_t gen; char kind; int16_t place; int member; } MsSrc;   /* kind: E, S, D, V; member: E's prevo (0 none), S's and D's species */
typedef struct { MsSrc a[MS_CAP]; int n; } MsList;
typedef struct { int gen, hidden, dream; } MsEvent;
typedef struct { int n; int16_t m[4]; } MsMoveSet;
typedef struct { MsMoveSet* fail; int nfail; MsMoveSet* pass; int npass; } MsEggTable;   /* pass: each set's moves ascending */
typedef struct { int16_t move; uint8_t L, E, F, R, D, V; int ns; struct { int8_t gen; int16_t place; } s[16]; } MsWays;
typedef struct MsRec {
    int id, chain[8], nchain, gen, prevo, evo, hidden, vc, eventOnly, mother, base, same_eggs;
    int evo_moves[32], nevo;               /* moves it needs to know to evolve; nevo 0: none */
    int domain[8], ndomain;                /* ndomain 0: none */
    MsEvent* events; int nevents;
    MsWays* moves; int nmoves;
    int egg_kind[8];                       /* by generation: 0 none, 1 the rules' file it shares (egg_num), 2 a table */
    int egg_num[8];
    MsEggTable egg[8];
} MsRec;

static int ms_b36(const char* p, int n)
{
    int v = 0;
    for (int i = 0; i < n && p[i]; i++) { const char c = p[i]; v = v * 36 + (c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : c - 'A' + 10); }
    return v;
}
static int ms_gen_index(int rules) { for (int i = 0; i < MS_GENS; i++) if (MS_RULES[i] == rules) return i; return -1; }

#define MS_EVENT_PLACE "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"

static int ms_cmp_i16(const void* a, const void* b) { return *(const int16_t*)a - *(const int16_t*)b; }

/* the line of one species: scripts' parse() */
static MsRec* ms_parse(int id, const char* line)
{
    MsRec* r = calloc(1, sizeof *r);
    if (!r) return NULL;
    r->id = id; r->base = id;
    const char* part[5] = {"", "", "", "", ""};
    int plen[5] = {0, 0, 0, 0, 0}, np = 0;
    for (const char* p = line; np < 5;) {
        const char* e = strchr(p, ';');
        part[np] = p; plen[np++] = (int)(e ? (size_t)(e - p) : strlen(p));
        if (!e) break;
        p = e + 1;
    }
    /* chain */
    { const char* c = part[0]; int len = plen[0]; const int own = !(len && c[0] == '-');
      if (!own) { c++; len--; }
      int k = 0;
      if (own) r->chain[k++] = id;
      for (int i = 0; i < len && k < 8;) { int j = i; while (j < len && c[j] != '.') j++; if (j > i) r->chain[k++] = ms_b36(c + i, j - i); i = j + 1; }
      r->nchain = k; }
    r->same_eggs = plen[4] == 1 && part[4][0] == '^';
    /* facts */
    for (int i = 0; i < plen[1];) {
        int j = i; while (j < plen[1] && part[1][j] != ',') j++;
        if (j > i) {
            const char f = part[1][i]; const char* v = part[1] + i + 1; const int vn = j - i - 1;
            if (f == 'g') r->gen = atoi(v);
            else if (f == 'p') r->prevo = 1;
            else if (f == 'b') r->evo = ms_b36(v, vn);
            else if (f == 'x') for (int q = 0; q + 1 < vn && r->nevo < 32; q += 2) r->evo_moves[r->nevo++] = ms_b36(v + q, 2);
            else if (f == 'h') r->hidden = atoi(v);
            else if (f == 'v') r->vc = 1;
            else if (f == 'e') r->eventOnly = ms_b36(v, vn);
            else if (f == 'm') r->mother = 1;
            else if (f == 'c') r->base = ms_b36(v, vn);
            else if (f == 'd') for (int q = 0; q < vn && r->ndomain < 8;) { int w = q; while (w < vn && v[w] != '.') w++; if (w > q) r->domain[r->ndomain++] = ms_b36(v + q, w - q); q = w + 1; }
        }
        i = j + 1;
    }
    /* events: a digit, then h when its Pokémon has its hidden ability */
    { int n = 0; for (int i = 0; i < plen[2]; i++) n += part[2][i] >= '0' && part[2][i] <= '9';
      r->events = calloc((size_t)n + 1, sizeof *r->events);
      for (int i = 0; r->events && i < plen[2]; i++) if (part[2][i] >= '0' && part[2][i] <= '9') {
          r->events[r->nevents].gen = part[2][i] - '0';
          r->events[r->nevents].hidden = i + 1 < plen[2] && part[2][i + 1] == 'h';
          r->nevents++;
      } }
    /* moves */
    { int n = 0; for (int i = 0; i < plen[3]; i++) n += part[3][i] == ' ';
      r->moves = calloc((size_t)n + 2, sizeof *r->moves);
      for (int i = 0; r->moves && i < plen[3];) {
          int j = i; while (j < plen[3] && part[3][j] != ' ') j++;
          if (j - i >= 2) {
              MsWays* w = &r->moves[r->nmoves++];
              w->move = (int16_t)ms_b36(part[3] + i, 2);
              for (int k = i + 2; k < j;) {
                  const char kind = part[3][k];
                  if (kind == 'D') { w->D = 1; k++; }
                  else if (kind == 'V') { w->V = 1; k++; }
                  else if (kind == 'S') {
                      const char* at = strchr(MS_EVENT_PLACE, part[3][k + 1]);
                      const int place = at ? (int)(at - MS_EVENT_PLACE) : 0;
                      if (w->ns < 16) { w->s[w->ns].gen = (int8_t)(place < r->nevents ? r->events[place].gen : 0); w->s[w->ns].place = (int16_t)place; w->ns++; }
                      k += 2;
                  } else if (kind == 'U') {
                      const char* at = strchr(MS_EVENT_PLACE, part[3][k + 2]);
                      if (w->ns < 16) { w->s[w->ns].gen = (int8_t)(part[3][k + 1] - '0'); w->s[w->ns].place = (int16_t)(at ? at - MS_EVENT_PLACE : 0); w->ns++; }
                      k += 3;
                  } else {
                      const uint8_t v = (uint8_t)ms_b36(part[3] + k + 1, 1);
                      if (kind == 'L') w->L = v; else if (kind == 'E') w->E = v; else if (kind == 'F') w->F = v; else if (kind == 'R') w->R = v;
                      k += 2;
                  }
              }
          }
          i = j + 1;
      } }
    /* the egg moves no father could pass on together, by generation */
    if (!r->same_eggs) for (int i = 0; i < plen[4];) {
        int j = i; while (j < plen[4] && part[4][j] != '/') j++;
        if (j - i >= 2) {
            const int gen = part[4][i] - '0';
            if (gen >= 0 && gen < 8) {
                if (part[4][i + 1] == '<') { r->egg_kind[gen] = 1; r->egg_num[gen] = atoi(part[4] + i + 2); }
                else {
                    r->egg_kind[gen] = 2;
                    MsEggTable* t = &r->egg[gen];
                    for (int k = i + 2; k < j;) {   /* groups ' '-separated: first ':' rests ','-separated */
                        int g = k; while (g < j && part[4][g] != ' ') g++;
                        const int first = ms_b36(part[4] + k, 2);
                        int rs = k + 3;   /* after "xx:" */
                        while (rs < g) {
                            int re = rs; while (re < g && part[4][re] != ',') re++;
                            int len = re - rs; const int pass = len > 0 && part[4][re - 1] == '!'; if (pass) len--;
                            MsMoveSet set; set.n = 1; set.m[0] = (int16_t)first;
                            for (int q = 0; q + 1 < len + 1 && q + 2 <= len && set.n < 4; q += 2) set.m[set.n++] = (int16_t)ms_b36(part[4] + rs + q, 2);
                            if (pass) qsort(set.m, (size_t)set.n, sizeof set.m[0], ms_cmp_i16);
                            MsMoveSet** list = pass ? &t->pass : &t->fail; int* cnt = pass ? &t->npass : &t->nfail;
                            MsMoveSet* grown = realloc(*list, sizeof **list * (size_t)(*cnt + 1));
                            if (grown) { *list = grown; (*list)[(*cnt)++] = set; }
                            rs = re + 1;
                        }
                        k = g + 1;
                    }
                }
            }
        }
        i = j + 1;
    }
    return r;
}

/* the species' record under these rules (3, 4, 6, 7), or NULL (JS sources()) */
static MsRec* ms_rec(int rules, int id)
{
    static MsRec* cache[MS_GENS][TB_IDS];
    static unsigned char tried[MS_GENS][TB_IDS];
    static const MsLine* const LINES[MS_GENS] = {MS_LINES_3, MS_LINES_4, MS_LINES_6, MS_LINES_7};
    static const int COUNT[MS_GENS] = {(int)(sizeof MS_LINES_3 / sizeof MS_LINES_3[0]), (int)(sizeof MS_LINES_4 / sizeof MS_LINES_4[0]),
                                       (int)(sizeof MS_LINES_6 / sizeof MS_LINES_6[0]), (int)(sizeof MS_LINES_7 / sizeof MS_LINES_7[0])};
    const int g = ms_gen_index(rules);
    if (g < 0 || id <= 0 || id >= TB_IDS) return NULL;
    if (!tried[g][id]) {
        tried[g][id] = 1;
        int lo = 0, hi = COUNT[g] - 1;
        while (lo <= hi) {
            const int mid = (lo + hi) / 2;
            if (LINES[g][mid].id == id) { cache[g][id] = ms_parse(id, LINES[g][mid].line); break; }
            if (LINES[g][mid].id < id) lo = mid + 1; else hi = mid - 1;
        }
    }
    return cache[g][id];
}
static const MsWays* ms_ways(const MsRec* r, int move)
{
    for (int i = 0; i < r->nmoves; i++) if (r->moves[i].move == move) return &r->moves[i];
    return NULL;
}

/* ---- PokemonSources (the validator's, as formats.js has it) */
enum { MS_LIM_UNDEF, MS_LIM_NULL, MS_LIM_LIST };
typedef struct { int8_t gen; int base; } MsDomain;
typedef struct {
    MsList sources;
    int before;
    int lim_state, nlim; int16_t lim[MS_LIMCAP];
    int nplim; struct { int gen, move; } plim[MS_LIMCAP];       /* possiblyLimited: nplim 0 is null */
    int has_domain, ndom; MsDomain dom[64];
    int restricted, carry, dream, is_hidden, baby_only, hm;
    int nrestrictive; int restrictive[16];
    int nhow; struct { int move; MsList sources; int before; } how[MS_MAXMOVES + 1];
} MsSet;

static int ms_src_eq(const MsSrc* a, const MsSrc* b) { return a->gen == b->gen && a->kind == b->kind && a->place == b->place && a->member == b->member; }
static int ms_has(const MsList* l, const MsSrc* s) { for (int i = 0; i < l->n; i++) if (ms_src_eq(&l->a[i], s)) return 1; return 0; }
static void ms_push(MsList* l, MsSrc s) { if (l->n < MS_CAP) l->a[l->n++] = s; }
/* infinity when it has a generation "or before" */
static int ms_size_zero(const MsSet* s) { return !s->before && s->sources.n == 0; }

static void ms_add_source(MsSet* s, MsSrc src, int limited_move)
{
    if (!(s->sources.n && ms_src_eq(&s->sources.a[s->sources.n - 1], &src))) ms_push(&s->sources, src);
    if (limited_move && s->lim_state != MS_LIM_NULL) { s->lim_state = MS_LIM_LIST; s->lim[0] = (int16_t)limited_move; s->nlim = 1; }
}
static void ms_add_gen(MsSet* s, int gen) { if (gen > s->before) s->before = gen; s->lim_state = MS_LIM_NULL; s->nlim = 0; }
static int ms_max_gen(const MsSet* s) { int m = s->before; for (int i = 0; i < s->sources.n; i++) if (s->sources.a[i].gen > m) m = s->sources.a[i].gen; return m; }
static int ms_lim_has(const MsSet* s, int move) { for (int i = 0; i < s->nlim; i++) if (s->lim[i] == move) return 1; return 0; }
static int ms_dom_has(const MsSet* s, int gen, int base) { for (int i = 0; i < s->ndom; i++) if (s->dom[i].gen == gen && s->dom[i].base == base) return 1; return 0; }

/* PokemonSources.intersectWith(b) on a. `backup` takes a's sources as the JS's backup array has them afterwards (its own list, which the
 * first step can push into) */
static void ms_intersect(MsSet* a, MsSet* b, MsList* backup)
{
    if (b->before || a->before) {
        if (b->before > a->before) { for (int i = 0; i < a->sources.n; i++) if (a->sources.a[i].gen <= b->before) ms_push(&b->sources, a->sources.a[i]); }
        else if (a->before > b->before) { for (int i = 0; i < b->sources.n; i++) if (b->sources.a[i].gen <= a->before) ms_push(&a->sources, b->sources.a[i]); }
        a->before = b->before < a->before ? b->before : a->before;
    }
    *backup = a->sources;
    if (a->sources.n) {
        if (b->sources.n) {
            int k = 0;
            for (int i = 0; i < a->sources.n; i++) if (ms_has(&b->sources, &a->sources.a[i])) a->sources.a[k++] = a->sources.a[i];
            a->sources.n = k;
        } else a->sources.n = 0;
    }
    if (b->restricted && b->restricted != a->restricted) {
        if (a->restricted) { a->sources.n = 0; a->before = 0; } else a->restricted = b->restricted;
    }
    if (b->lim_state == MS_LIM_LIST && b->nlim) {
        if (a->lim_state == MS_LIM_LIST && a->nlim) { for (int i = 0; i < b->nlim && a->nlim < MS_LIMCAP; i++) a->lim[a->nlim++] = b->lim[i]; }
        else { a->lim_state = MS_LIM_LIST; a->nlim = 0; for (int i = 0; i < b->nlim && a->nlim < MS_LIMCAP; i++) a->lim[a->nlim++] = b->lim[i]; }
    }
    if (b->nplim) { for (int i = 0; i < b->nplim && a->nplim < MS_LIMCAP; i++) a->plim[a->nplim++] = b->plim[i]; }
    if (b->has_domain && !a->has_domain) { a->has_domain = 1; a->ndom = b->ndom; memcpy(a->dom, b->dom, sizeof a->dom); }
    if (a->nplim && !a->before) {
        int min_egg = 0;
        for (int i = 0; i < a->sources.n; i++) if (a->sources.a[i].kind == 'E' && (!min_egg || a->sources.a[i].gen < min_egg)) min_egg = a->sources.a[i].gen;
        if (min_egg) for (int i = 0; i < a->nplim; i++) {
            if (a->lim_state != MS_LIM_LIST) { a->lim_state = MS_LIM_LIST; a->nlim = 0; }
            if (a->plim[i].gen < min_egg && !ms_lim_has(a, a->plim[i].move) && a->nlim < MS_LIMCAP) a->lim[a->nlim++] = (int16_t)a->plim[i].move;
        }
    }
    a->carry += b->carry;
    a->dream += b->dream;
}

typedef enum { MSP_NONE, MSP_CANT, MSP_CLASH, MSP_HM, MSP_HIDDEN, MSP_DEFOG, MSP_DOMAIN,
               MSP_EVENT_LATER, MSP_EVENT_HIDDEN, MSP_EVENT_NOT_HIDDEN, MSP_EVENT_GEN, MSP_DREAM, MSP_EGG } MsKind;
typedef struct { MsKind kind; int gen, most, restricted; } MsProblem;
static MsProblem msp(MsKind kind, int gen, int most) { MsProblem p = {kind, gen, most, 0}; return p; }

static int ms_in(const int* list, int n, int v) { for (int i = 0; i < n; i++) if (list[i] == v) return 1; return 0; }
static int ms_how_index(const MsSet* s, int move) { for (int i = 0; i < s->nhow; i++) if (s->how[i].move == move) return i; return -1; }

/* waysOf(ways): [generation, kind, place], the seventh's first */
typedef struct { int gen; char kind; int place; } MsWay;
static int ms_ways_of(const MsWays* w, MsWay out[128])
{
    int n = 0;
    for (int gen = 7; gen >= 3; gen--) {
        const int bit = 1 << (gen - 3);
        if (w->L & bit) out[n++] = (MsWay){gen, 'L', 0};
        if (w->R & bit) out[n++] = (MsWay){gen, 'R', 0};
        if (w->E & bit) out[n++] = (MsWay){gen, 'E', 0};
        if (w->F & bit) out[n++] = (MsWay){gen, 'F', 0};
        for (int i = 0; i < w->ns && n < 120; i++) if (w->s[i].gen == gen) out[n++] = (MsWay){gen, 'S', w->s[i].place};
        if (gen == 5 && w->D) out[n++] = (MsWay){5, 'D', 0};
        if (gen == 7 && w->V) out[n++] = (MsWay){7, 'V', 0};
    }
    return n;
}

/* Showdown's checkCanLearn for one move: no problem when the Pokémon can have it with the moves before it (narrowing `set` down) */
static MsProblem ms_check_move(int move, int rules, const MsRec* record, MsSet* set)
{
    const MsRec* chain[8];
    for (int i = 0; i < record->nchain; i++) { chain[i] = ms_rec(rules, record->chain[i]); if (!chain[i]) return msp(MSP_NONE, 0, 0); }
    if (!record->nchain) return msp(MSP_NONE, 0, 0);
    { const MsWays* w = ms_ways(chain[0], move); if (((w ? w->L : 0) & (1 << (rules - 3)))) return msp(MSP_NONE, 0, 0); }
    int any = 0;
    for (int i = 0; i < record->nchain; i++) any |= ms_ways(chain[i], move) != NULL;
    if (!any) return msp(MSP_NONE, 0, 0);
    MsSet* ms = calloc(1, sizeof *ms);
    if (!ms) return msp(MSP_NONE, 0, 0);
    MsProblem result = {MSP_NONE};
    MsKind reason = MSP_NONE; int reason_gen = 0;
    int can_learn[8], ncan = 0, baby_only = 0, min_learn = rules, blocked_hm = 0;
    for (int ci = 0; ci < record->nchain; ci++) {
        const MsRec* member = chain[ci];
        const int prevo = member->base != record->base;
        if (prevo && ms_size_zero(ms) && (!set->baby_only || !member->prevo)) baby_only = member->id;
        const MsWays* ways = ms_ways(member, move);
        MsWay list[128];
        const int nw = ways ? ms_ways_of(ways, list) : 0;
        for (int wi = 0; wi < nw; wi++) {
            const int gen = list[wi].gen; const char kind = list[wi].kind;
            if (set->has_domain && !ms_dom_has(set, gen, member->base)) { if (reason == MSP_NONE) reason = MSP_DOMAIN; continue; }
            if (gen < 7 && set->is_hidden && !(record->hidden && gen >= record->hidden)) { reason = MSP_HIDDEN; continue; }
            if (rules >= 4 && gen <= 3 && ms_in(MS_HM_GEN3, (int)(sizeof MS_HM_GEN3 / sizeof MS_HM_GEN3[0]), move)) { reason = MSP_HM; reason_gen = 3; continue; }
            if (rules >= 5 && gen <= 4 && ms_in(MS_HM_GEN4, (int)(sizeof MS_HM_GEN4 / sizeof MS_HM_GEN4[0]), move)) { reason = MSP_HM; reason_gen = 4; continue; }
            if (rules >= 5 && (move == MS_DEFOG || move == MS_WHIRLPOOL) && gen <= 4) blocked_hm = 1;
            if (kind == 'L' || kind == 'R') {
                if (gen == rules && kind == 'L' && !ms->carry && !baby_only) goto none;
                if (kind == 'R') ms->restricted = move;
                ms_add_gen(ms, gen);
            } else if (kind == 'E' || kind == 'F') {
                ms_add_source(ms, (MsSrc){(int8_t)gen, 'E', 0, member->prevo ? member->id : 0}, gen < 6 || kind == 'F' ? move : 0);
            } else if (kind == 'S') {
                ms_add_source(ms, (MsSrc){(int8_t)gen, 'S', (int16_t)list[wi].place, member->id}, 0);
            } else if (kind == 'D') {
                ms_add_source(ms, (MsSrc){5, 'D', 0, member->id}, 0);
                if (!ms->before) ms->dream++;
            } else if (kind == 'V') ms_add_source(ms, (MsSrc){7, 'V', 0, 0}, 0);
            int have = 0; for (int q = 0; q < ncan; q++) have |= can_learn[q] == member->base;
            if (!have && ncan < 8) can_learn[ncan++] = member->base;
            if (gen < min_learn) min_learn = gen;
        }
        if (ms_size_zero(ms) && member->nevo && !ms_in(member->evo_moves, member->nevo, move)) ms->carry = 1;
    }
    if (blocked_hm) {
        if (set->hm) { result.kind = MSP_DEFOG; goto done; }
        set->hm = move;
    }
    if (!ms_in(set->restrictive, set->nrestrictive, move) && set->nrestrictive < 16) set->restrictive[set->nrestrictive++] = move;
    { /* the generations of its line the move allows its other moves from (Showdown's learnsetDomain) */
        const MsRec* domain[10]; int nd = 0;
        if (record->ndomain) { for (int i = 0; i < record->ndomain; i++) { const MsRec* m = ms_rec(rules, record->domain[i]); if (m) domain[nd++] = m; } }
        else {
            if (chain[0]->id != record->id) domain[nd++] = record;
            for (int i = 0; i < record->nchain; i++) domain[nd++] = chain[i];
        }
        int count = 0;
        for (int di = 0; di < nd; di++) {
            const MsRec* each = domain[di];
            int learnable = 0; for (int q = 0; q < ncan; q++) learnable |= can_learn[q] == each->base;
            for (int gen = each->gen; gen <= rules; gen++) {
                if (learnable || (count > 0 && count < ncan) || (count == 0 && gen >= min_learn) || (count == ncan && gen <= ms->before)) {
                    ms->has_domain = 1;
                    if (ms->ndom < 64) ms->dom[ms->ndom++] = (MsDomain){(int8_t)gen, each->base};
                }
            }
            int has_id = 0; for (int q = 0; q < ncan; q++) has_id |= can_learn[q] == each->id;
            if (has_id) count++;
        }
    }
    if (ms_size_zero(ms)) { result.kind = reason != MSP_NONE ? reason : MSP_CANT; result.gen = reason_gen; goto done; }
    if (ms->before && ms->lim_state == MS_LIM_NULL) {
        int egg = 0; for (int i = 0; i < ms->sources.n; i++) egg |= ms->sources.a[i].kind == 'E';
        if (egg) { ms->nplim = 1; ms->plim[0].gen = ms->before; ms->plim[0].move = move; }
    }
    if (set->nhow < MS_MAXMOVES + 1) { set->how[set->nhow].move = move; set->how[set->nhow].sources = ms->sources; set->how[set->nhow].before = ms->before; set->nhow++; }
    {
        const int backup_before_gen = set->before;
        MsList backup;
        ms_intersect(set, ms, &backup);
        if (ms_size_zero(set)) {
            set->sources = backup; set->before = backup_before_gen;
            result.kind = MSP_CLASH; result.restricted = ms->restricted && set->restricted != ms->restricted;
            goto done;
        }
    }
    if (baby_only) set->baby_only = baby_only;
none:
done:
    free(ms);
    return result;
}

/* ---- events and fathers */
typedef struct { int gen, hidden, dream; } MsEv;
static MsProblem ms_event_problem(const MsEv* event, const MsRec* record, const MsSet* set, int rules)
{
    if (event->gen > rules) return msp(MSP_EVENT_LATER, event->gen, 0);
    if (record->hidden && rules >= 6) {
        if (!set->is_hidden && event->hidden) return msp(MSP_EVENT_HIDDEN, 0, 0);
        if (set->is_hidden && !event->hidden) return msp(MSP_EVENT_NOT_HIDDEN, 0, 0);
    }
    const int most = ms_max_gen(set);
    if (most && event->gen > most) return msp(MSP_EVENT_GEN, event->gen, most);
    if (event->dream && set->dream > 1) return msp(MSP_DREAM, 0, 0);
    return msp(MSP_NONE, 0, 0);
}

/* Showdown's findEggMoveFathers, worked out ahead (the learnset files' egg sets): whether a father could pass the egg moves on together */
static int ms_egg_father(int egg_gen, const MsRec* record, const MsSet* set, int rules)
{
    if (egg_gen >= 6 && !record->mother) return 1;
    if (set->lim_state != MS_LIM_LIST || set->nlim <= 1) return 1;
    const MsRec* owner = record;
    while (owner && owner->same_eggs) owner = owner->nchain > 1 ? ms_rec(rules, owner->chain[1]) : NULL;
    int kind = owner ? owner->egg_kind[egg_gen] : 0, num = owner ? owner->egg_num[egg_gen] : 0;
    const MsEggTable* table = kind == 2 ? &owner->egg[egg_gen] : NULL;
    for (int hops = 0; kind == 1 && hops < 3; hops++) {
        const MsRec* earlier = ms_rec(num, record->id);
        while (earlier && earlier->same_eggs) earlier = earlier->nchain > 1 ? ms_rec(num, earlier->chain[1]) : NULL;
        kind = earlier ? earlier->egg_kind[egg_gen] : 0; num = earlier ? earlier->egg_num[egg_gen] : 0;
        table = kind == 2 ? &earlier->egg[egg_gen] : NULL;
    }
    if (!table) return 1;
    int has[MS_LIMCAP], nh = 0;   /* the distinct moves, ascending */
    for (int i = 0; i < set->nlim; i++) { int dup = 0; for (int q = 0; q < nh; q++) dup |= has[q] == set->lim[i]; if (!dup) has[nh++] = set->lim[i]; }
    for (int i = 1; i < nh; i++) for (int q = i; q > 0 && has[q - 1] > has[q]; q--) { const int t = has[q]; has[q] = has[q - 1]; has[q - 1] = t; }
    int fails = 0;
    for (int i = 0; i < table->nfail && !fails; i++) {
        int all = 1;
        for (int q = 0; q < table->fail[i].n; q++) all &= ms_in(has, nh, table->fail[i].m[q]);
        fails = all;
    }
    if (!fails) return 1;
    for (int i = 0; i < table->npass; i++) {
        if (table->pass[i].n != nh) continue;
        int same = 1; for (int q = 0; q < nh; q++) same &= table->pass[i].m[q] == has[q];
        if (same) return 1;
    }
    return 0;
}

/* Showdown's validateSource */
static MsProblem ms_source_problem(const MsSrc* src, const MsRec* record, const MsSet* set, int rules)
{
    if (src->kind == 'E') return ms_egg_father(src->gen, record, set, rules) ? msp(MSP_NONE, 0, 0) : msp(MSP_EGG, 0, 0);
    if (src->kind == 'S') {
        const MsRec* m = ms_rec(rules, src->member);
        if (!m || src->place < 0 || src->place >= m->nevents) return msp(MSP_NONE, 0, 0);
        const MsEv ev = {m->events[src->place].gen, m->events[src->place].hidden, 0};
        return ms_event_problem(&ev, record, set, rules);
    }
    if (src->kind == 'D') { const MsEv ev = {5, record->hidden > 0 && record->hidden <= 5, 1}; return ms_event_problem(&ev, record, set, rules); }
    if (src->kind == 'V') { const MsEv ev = {2, record->vc, 0}; return ms_event_problem(&ev, record, set, rules); }
    return msp(MSP_NONE, 0, 0);
}

/* ---- the sentences */
typedef struct { const TbData* d; int gen; } MsNames;   /* gen 0: the newest list that has the id */
static const char* ms_species(const MsNames* nm, int id, char* buf, size_t n)
{
    const TbSpecies* s = nm->gen ? tb_species(nm->d, nm->gen, id) : tb_species_any(nm->d, id);
    if (s && s->name[0]) return s->name;
    snprintf(buf, n, "Pokémon #%d", id); return buf;
}
static const char* ms_move(const MsNames* nm, int id, char* buf, size_t n)
{
    const TbMove* m = nm->gen ? tb_move(nm->d, nm->gen, id) : tb_move_any(nm->d, id);
    if (m && m->name[0]) return m->name;
    snprintf(buf, n, "move #%d", id); return buf;
}
/* "a, b and c" */
static void ms_list(const MsNames* nm, const int* moves, int n, char* out, size_t cap)
{
    size_t o = 0; char buf[24];
    out[0] = 0;
    for (int i = 0; i < n && o < cap; i++) {
        const char* sep = i == 0 ? "" : i == n - 1 ? " and " : ", ";
        o += (size_t)snprintf(out + o, cap - o, "%s%s", sep, ms_move(nm, moves[i], buf, sizeof buf));
    }
}
static void ms_event_why(const MsProblem* p, char* out, size_t n)
{
    switch (p->kind) {
    case MSP_EVENT_LATER: snprintf(out, n, "its events are from Generation %d and later", p->gen); break;
    case MSP_EVENT_HIDDEN: snprintf(out, n, "its Pokémon there has its hidden ability"); break;
    case MSP_EVENT_NOT_HIDDEN: snprintf(out, n, "its Pokémon there doesn't have its hidden ability"); break;
    case MSP_EVENT_GEN: snprintf(out, n, "a Generation %d event's Pokémon can't have moves only learned in Generation %d or before", p->gen, p->most); break;
    case MSP_DREAM: snprintf(out, n, "it can have only one move from the Dream World"); break;
    default: snprintf(out, n, "it doesn't fit"); break;
    }
}
/* how a move's sources read: "an egg or an event", "Generation 3 or before" */
static void ms_describe(const MsList* sources, int before, int rules, char* out, size_t n)
{
    int e = 0, s = 0, d = 0, v = 0;
    for (int i = 0; i < sources->n; i++) { const char k = sources->a[i].kind; e |= k == 'E'; s |= k == 'S'; d |= k == 'D'; v |= k == 'V'; }
    size_t o = 0; out[0] = 0;
#define PIECE(...) do { if (o < n) o += (size_t)snprintf(out + o, n - o, "%s", o ? " or " : ""); if (o < n) o += (size_t)snprintf(out + o, n - o, __VA_ARGS__); } while (0)
    if (e) PIECE("an egg");
    if (s) PIECE("an event");
    if (d) PIECE("the Dream World");
    if (v) PIECE("a Virtual Console transfer");
    if (before && before < rules) PIECE("Generation %d%s", before, before > 3 ? " or before" : "");
#undef PIECE
}

/* Why `species` can't have `moves` together under these rules' generation (formats.js moveSourceProblems): 1 with the sentence in out,
 * 0 when it can. hidden: it has its hidden ability (ability slot 2). Only for a Pokémon each of whose moves it can learn. */
static int ms_problem(const MsNames* nm, int rules, int species, int hidden, const int* moves, int nmoves, char* out, size_t cap)
{
    if (!LNC_GAME_MOVECOMBOS) return 0;   /* (the stable PC doesn't check moves together: refuse no team it takes) */
    const MsRec* record = ms_rec(rules, species);
    if (!record || nmoves > MS_MAXMOVES) return 0;
    MsSet* set = calloc(1, sizeof *set);
    if (!set) return 0;
    char nb[48], mb[48], t1[400], t2[400], t3[400];
    const char* name = ms_species(nm, species, nb, sizeof nb);
    int found = 0;
    set->before = rules;
    set->is_hidden = rules >= 6 && hidden && record->hidden > 0;
    for (int mi = 0; mi < nmoves && !found; mi++) {
        const int move = moves[mi];
        const MsProblem p = ms_check_move(move, rules, record, set);
        if (p.kind == MSP_NONE) continue;
        found = 1;
        if (p.kind == MSP_CLASH) {
            int others[8], no = 0;
            for (int i = 0; i < set->nrestrictive; i++) if (set->restrictive[i] != move) others[no++] = set->restrictive[i];
            int all[9], na = 0;
            for (int i = 0; i < no; i++) all[na++] = others[i];
            all[na++] = move;
            if (p.restricted) { ms_list(nm, all, na, t1, sizeof t1); snprintf(out, cap, "%s can have only one of %s: each is one of a kind.", name, t1); break; }
            int described[9], nd = 0;
            for (int i = 0; i < na; i++) { const int h = ms_how_index(set, all[i]); if (h >= 0) { ms_describe(&set->how[h].sources, set->how[h].before, rules, t2, sizeof t2); if (t2[0]) described[nd++] = all[i]; } }
            int events_only = nd > 1;
            for (int i = 0; i < nd && events_only; i++) {
                const int h = ms_how_index(set, described[i]);
                for (int q = 0; q < set->how[h].sources.n; q++) if (set->how[h].sources.a[q].kind != 'S') events_only = 0;
                if (set->how[h].before) events_only = 0;
            }
            ms_list(nm, all, na, t1, sizeof t1);
            if (events_only) snprintf(out, cap, "%s can't have %s together: they come only from different events.", name, t1);
            else {
                size_t o = (size_t)snprintf(out, cap, "%s can't have %s together: ", name, t1);
                for (int i = 0; i < nd && o < cap; i++) {
                    const int h = ms_how_index(set, described[i]);
                    ms_describe(&set->how[h].sources, set->how[h].before, rules, t2, sizeof t2);
                    o += (size_t)snprintf(out + o, cap - o, "%s%s comes only from %s", i ? "; " : "", ms_move(nm, described[i], mb, sizeof mb), t2);
                }
                if (o < cap) snprintf(out + o, cap - o, ".");
            }
        } else if (p.kind == MSP_HM) snprintf(out, cap, "%s can't bring %s over from Generation %d: it's an HM move there.", name, ms_move(nm, move, mb, sizeof mb), p.gen);
        else if (p.kind == MSP_HIDDEN) snprintf(out, cap, "%s has its hidden ability, and could learn %s only before Pokémon had hidden abilities.", name, ms_move(nm, move, mb, sizeof mb));
        else if (p.kind == MSP_DEFOG) snprintf(out, cap, "%s can't bring both Defog and Whirlpool over from Generation 4.", name);
        else if (p.kind == MSP_DOMAIN) {
            int others[8], no = 0;
            for (int i = 0; i < set->nrestrictive; i++) if (set->restrictive[i] != move) others[no++] = set->restrictive[i];
            ms_list(nm, others, no, t1, sizeof t1);
            snprintf(out, cap, "%s can't have %s with %s: they come from different generations of its line.", name, ms_move(nm, move, mb, sizeof mb), t1);
        } else snprintf(out, cap, "%s can't learn %s under these rules.", name, ms_move(nm, move, mb, sizeof mb));
    }
    if (found) goto yes;
    if (!ms_size_zero(set) && set->carry > 3) {
        if (set->before < 6) set->before = 0;
        { int k = 0; for (int i = 0; i < set->sources.n; i++) if (set->sources.a[i].kind == 'E' && set->sources.a[i].gen >= 6) set->sources.a[k++] = set->sources.a[i]; set->sources.n = k; }
        if (ms_size_zero(set)) {
            const MsRec* evolver = NULL;
            for (int i = 0; i < record->nchain && !evolver; i++) { const MsRec* m = ms_rec(rules, record->chain[i]); if (m && m->nevo) evolver = m; }
            if (evolver && evolver->nevo == 1) snprintf(t1, sizeof t1, "%s", ms_move(nm, evolver->evo_moves[0], mb, sizeof mb)); else snprintf(t1, sizeof t1, "a Fairy-type move");
            snprintf(out, cap, "%s needs to know %s to evolve, so it can know only 3 other moves from what it evolved from.", name, t1);
            goto yes;
        }
    }
    if (set->is_hidden) {
        { int k = 0; for (int i = 0; i < set->sources.n; i++) if (set->sources.a[i].gen >= 5) set->sources.a[k++] = set->sources.a[i]; set->sources.n = k; }
        if (set->before < 5) set->before = 0;
        if (ms_size_zero(set)) { snprintf(out, cap, MS_BEFORE_HIDDEN, name); goto yes; }
    }
    if (set->baby_only && set->sources.n) {
        const MsRec* baby = ms_rec(rules, set->baby_only);
        if (baby) {
            int k = 0;
            for (int i = 0; i < set->sources.n; i++) {
                const MsSrc* s = &set->sources.a[i]; int keep = 1;
                if (s->kind == 'S') keep = s->member == baby->id;
                else if (s->kind == 'E' || s->kind == 'D') keep = !(baby->evo && s->member == baby->evo);
                if (keep) set->sources.a[k++] = set->sources.a[i];
            }
            set->sources.n = k;
            if (ms_size_zero(set)) {
                snprintf(out, cap, "%s's event or egg moves come from what it evolved into, which can't have its moves from %s.", name, ms_species(nm, baby->id, mb, sizeof mb));
                goto yes;
            }
        }
    }
    if (set->baby_only && !ms_size_zero(set)) {
        const MsRec* baby = ms_rec(rules, set->baby_only);
        if (baby) {
            int k = 0;
            for (int i = 0; i < set->sources.n; i++) {
                const MsSrc* s = &set->sources.a[i];
                if (!(baby->gen > s->gen) && !(baby->gen > 2 && s->kind == 'V')) set->sources.a[k++] = set->sources.a[i];
            }
            set->sources.n = k;
            if (set->before < baby->gen) set->before = 0;
            if (ms_size_zero(set)) {
                snprintf(out, cap, "%s has moves from before Generation %d, which %s can't have.", name, baby->gen, ms_species(nm, baby->id, mb, sizeof mb));
                goto yes;
            }
        }
    }
    /* where it could have come from: some way must fit (a father for its egg moves, an event that fits) */
    if (!set->before && set->sources.n) {
        MsList* legal = calloc(1, sizeof *legal);
        if (!legal) goto no;
        for (int i = 0; i < set->sources.n; i++) if (ms_source_problem(&set->sources.a[i], record, set, rules).kind == MSP_NONE) ms_push(legal, set->sources.a[i]);
        if (!legal->n) {
            free(legal);
            const MsSrc* non_egg = NULL;
            for (int i = 0; i < set->sources.n && !non_egg; i++) if (set->sources.a[i].kind != 'E') non_egg = &set->sources.a[i];
            if (!non_egg) {
                int gens[8], ng = 0;
                for (int i = 0; i < set->sources.n; i++) { int dup = 0; for (int q = 0; q < ng; q++) dup |= gens[q] == set->sources.a[i].gen; if (!dup && ng < 8) gens[ng++] = set->sources.a[i].gen; }
                int lim[MS_LIMCAP]; for (int i = 0; i < set->nlim; i++) lim[i] = set->lim[i];
                ms_list(nm, lim, set->lim_state == MS_LIM_LIST ? set->nlim : 0, t1, sizeof t1);
                if (ng == 1) snprintf(t2, sizeof t2, "a Generation %d", gens[0]); else snprintf(t2, sizeof t2, "one");
                snprintf(out, cap, "%s can't have %s together: no father could pass them all on in %s egg.", name, t1, t2);
            } else {
                int ev_moves[16], nem = 0;
                for (int i = 0; i < set->nrestrictive; i++) {
                    const int h = ms_how_index(set, set->restrictive[i]);
                    if (h >= 0 && ms_has(&set->how[h].sources, non_egg) && nem < 16) ev_moves[nem++] = set->restrictive[i];
                }
                if (nem) ms_list(nm, ev_moves, nem, t1, sizeof t1); else snprintf(t1, sizeof t1, "one of its moves");
                const MsProblem sp = ms_source_problem(non_egg, record, set, rules);
                if (sp.kind == MSP_DREAM) snprintf(out, cap, "%s can have only one move from the Dream World.", name);
                else {
                    const char* where = non_egg->kind == 'D' ? "the Dream World" : non_egg->kind == 'V' ? "a Virtual Console transfer" : "an event";
                    ms_event_why(&sp, t3, sizeof t3);
                    snprintf(out, cap, "%s can have %s only from %s, which doesn't fit: %s.", name, t1, where, t3);
                }
            }
            goto yes;
        }
        set->sources = *legal;
        free(legal);
    } else if (record->eventOnly) {
        const MsRec* ev = ms_rec(rules, record->eventOnly);
        MsProblem probs[64]; int np = 0, fits = 0;
        for (int i = 0; ev && i < ev->nevents && np < 64; i++) {
            const MsEv e = {ev->events[i].gen, ev->events[i].hidden, 0};
            probs[np] = ms_event_problem(&e, record, set, rules);
            fits |= probs[np].kind == MSP_NONE; np++;
        }
        if (!fits && record->gen <= 2 && rules >= 7) { const MsSrc vc = {7, 'V', 0, 0}; if (ms_source_problem(&vc, record, set, rules).kind == MSP_NONE) fits = 1; }
        if (!fits && np) {
            const MsProblem* why = &probs[0];
            for (int i = 0; i < np; i++) if (probs[i].kind != MSP_EVENT_LATER) { why = &probs[i]; break; }
            ms_event_why(why, t1, sizeof t1);
            snprintf(out, cap, "%s comes only from events, and none fits: %s.", name, t1);
            goto yes;
        }
    }
    if (set->is_hidden && ms_max_gen(set) < 5) { snprintf(out, cap, MS_BEFORE_HIDDEN, name); goto yes; }
no:
    free(set);
    return 0;
yes:
    free(set);
    return 1;
}

#endif
