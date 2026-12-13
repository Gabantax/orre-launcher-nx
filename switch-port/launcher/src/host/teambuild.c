/* Online battles' parties and rooms (teambuild.h): src/team-sets.js, src/parties.js and src/formats.js in C. */
#include "teambuild.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* (problem lines and names are cut at their buffers: a long one shows cut short) */
#pragma GCC diagnostic ignored "-Wformat-truncation"

/* ------------------------------------------------------------------ the data (battle/data.txt, team-data.js) */
int tb_gen_index(int g) { return g == 3 ? TB_G3 : g == 4 ? TB_G4 : g == 6 ? TB_G6 : g == 7 ? TB_G7 : -1; }

static char* read_file(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* t = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (t && fread(t, 1, (size_t)n, f) != (size_t)n) { free(t); t = NULL; }
    fclose(f);
    if (t) t[n] = 0;
    return t;
}

/* the line's tab-separated words, in place */
static int split(char* line, char** w, int max, char sep)
{
    int n = 0;
    while (n < max) {
        w[n++] = line;
        char* t = strchr(line, sep);
        if (!t) break;
        *t = 0;
        line = t + 1;
    }
    return n;
}

static void copy(char* out, size_t n, const char* in) { snprintf(out, n, "%s", in ? in : ""); }

/* "move:how|move:how" into a list (the words stay in the file's text) */
static TbLearn* learnset(char* text, int* count)
{
    *count = 0;
    if (!text || !strcmp(text, "-")) return NULL;
    int n = 1;
    for (const char* p = text; *p; p++) n += *p == '|';
    TbLearn* l = malloc(sizeof *l * (size_t)n);
    if (!l) return NULL;
    char* each[1024];
    const int k = split(text, each, n < 1024 ? n : 1024, '|');
    for (int i = 0; i < k; i++) {
        char* colon = strchr(each[i], ':');
        l[*count].move = (int16_t)atoi(each[i]);
        l[*count].how = colon ? colon + 1 : "";
        if (l[*count].move > 0 && l[*count].move < TB_IDS) (*count)++;
    }
    return l;
}

#define GROW(arr, n, cap) do { if ((n) == (cap)) { (cap) = (cap) ? (cap) * 2 : 64; void* m_ = realloc((arr), sizeof *(arr) * (size_t)(cap)); if (!m_) goto nomem; (arr) = m_; } } while (0)

int tb_load(TbData* d, const char* path, char* why, size_t why_n)
{
    memset(d, 0, sizeof *d);
    for (int g = 0; g < TB_NGEN; g++) {
        memset(d->g[g].sp_index, 0xff, sizeof d->g[g].sp_index);
        memset(d->g[g].mv_index, 0xff, sizeof d->g[g].mv_index);
        memset(d->g[g].it_index, 0xff, sizeof d->g[g].it_index);
    }
    d->text = read_file(path);
    if (!d->text) { snprintf(why, why_n, "no team builder data (%s): make it on a PC with switch-port/sd-extras.js", path); return 0; }
    if (strncmp(d->text, "TB\t1", 4)) { snprintf(why, why_n, "%s is from another sd-extras.js: make it again", path); free(d->text); d->text = NULL; return 0; }
    int caps[TB_NGEN][3] = {{0}};
    TbGen* g = NULL;
    int gi = -1;
    char* line = d->text;
    while (line && *line) {
        char* next = strchr(line, '\n');
        if (next) *next++ = 0;
        char* w[12];
        const int n = split(line, w, 12, '\t');
        if (!strcmp(w[0], "G") && n >= 2) {
            gi = !strcmp(w[1], "fairy") ? TB_GFAIRY : tb_gen_index(atoi(w[1]));
            g = gi >= 0 ? &d->g[gi] : NULL;
            if (g) g->present = 1;
        } else if (g && !strcmp(w[0], "S") && n >= 9) {
            GROW(g->sp, g->nsp, caps[gi][0]);
            TbSpecies* s = &g->sp[g->nsp];
            memset(s, 0, sizeof *s);
            s->id = atoi(w[1]); s->national = atoi(w[2]); s->gender = atoi(w[3]);
            copy(s->name, sizeof s->name, w[4]);
            if (strcmp(w[5], "-")) {
                char* t[2]; const int k = split(w[5], t, 2, ',');
                for (int i = 0; i < k; i++) { copy(s->types[i], sizeof s->types[i], t[i]); }
            }
            char* st[6]; const int k = split(w[6], st, 6, ',');
            for (int i = 0; i < k; i++) s->stats[i] = atoi(st[i]);
            if (strcmp(w[7], "-")) {
                char* a[3]; const int na = split(w[7], a, 3, '|');
                for (int i = 0; i < na; i++) {
                    char* f[3]; if (split(a[i], f, 3, ':') < 3) continue;
                    s->ab[s->nab].slot = (int16_t)atoi(f[0]); s->ab[s->nab].id = (int16_t)atoi(f[1]);
                    copy(s->ab[s->nab].name, sizeof s->ab[s->nab].name, f[2]);
                    s->nab++;
                }
            }
            s->learn = learnset(w[8], &s->nlearn);
            if (s->id > 0 && s->id < TB_IDS) { g->sp_index[s->id] = (int16_t)g->nsp; g->nsp++; }
            else free(s->learn);
        } else if (g && !strcmp(w[0], "L") && n >= 3) {   /* the Fairy type's learnsets */
            GROW(g->sp, g->nsp, caps[gi][0]);
            TbSpecies* s = &g->sp[g->nsp];
            memset(s, 0, sizeof *s);
            s->id = atoi(w[1]);
            s->learn = learnset(w[2], &s->nlearn);
            if (s->id > 0 && s->id < TB_IDS) { g->sp_index[s->id] = (int16_t)g->nsp; g->nsp++; }
            else free(s->learn);
        } else if (g && !strcmp(w[0], "M") && n >= 8) {
            GROW(g->mv, g->nmv, caps[gi][1]);
            TbMove* m = &g->mv[g->nmv];
            m->id = atoi(w[1]); copy(m->type, sizeof m->type, w[2]);
            m->power = atoi(w[3]); m->accuracy = atoi(w[4]); m->pp = atoi(w[5]);
            copy(m->cat, sizeof m->cat, w[6]); copy(m->name, sizeof m->name, w[7]);
            if (m->id > 0 && m->id < TB_IDS) { g->mv_index[m->id] = (int16_t)g->nmv; g->nmv++; }
        } else if (g && !strcmp(w[0], "I") && n >= 5) {
            GROW(g->it, g->nit, caps[gi][2]);
            TbItem* it = &g->it[g->nit];
            it->id = atoi(w[1]); it->berry = atoi(w[2]); it->gen = atoi(w[3]); copy(it->name, sizeof it->name, w[4]);
            if (it->id > 0 && it->id < TB_IDS) { g->it_index[it->id] = (int16_t)g->nit; g->nit++; }
        } else if (!strcmp(w[0], "B") && n >= 3 && d->nballs < 16) {
            d->balls[d->nballs].id = atoi(w[1]); copy(d->balls[d->nballs].name, sizeof d->balls[0].name, w[2]); d->nballs++;
        } else if (!strcmp(w[0], "R")) {
            for (int i = 1; i < n && d->nretyped < 32; i++) d->retyped[d->nretyped++] = atoi(w[i]);
        }
        line = next;
    }
    if (!d->g[TB_G3].nsp) { snprintf(why, why_n, "%s has no Pokémon: make it again with switch-port/sd-extras.js", path); tb_free(d); return 0; }
    return 1;
nomem:
    snprintf(why, why_n, "not enough memory for the team builder's data");
    tb_free(d);
    return 0;
}

void tb_free(TbData* d)
{
    for (int g = 0; g < TB_NGEN; g++) {
        for (int i = 0; i < d->g[g].nsp; i++) free(d->g[g].sp[i].learn);
        free(d->g[g].sp); free(d->g[g].mv); free(d->g[g].it);
    }
    free(d->text);
    memset(d, 0, sizeof *d);
}

const TbGen* tb_gen(const TbData* d, int generation)
{
    const int i = tb_gen_index(generation);
    return i >= 0 && d->g[i].present ? &d->g[i] : NULL;
}
const TbSpecies* tb_species(const TbData* d, int generation, int id)
{
    const TbGen* g = tb_gen(d, generation);
    if (id <= 0 || id >= TB_IDS) return NULL;
    if (g && g->sp_index[id] >= 0) return &g->sp[g->sp_index[id]];
    /* (a name for one the generation doesn't have: the latest that does) */
    for (int i = TB_G7; i >= TB_G3; i--) if (d->g[i].sp_index[id] >= 0) return &d->g[i].sp[d->g[i].sp_index[id]];
    return NULL;
}
const TbMove* tb_move(const TbData* d, int generation, int id)
{
    const TbGen* g = tb_gen(d, generation);
    if (id <= 0 || id >= TB_IDS) return NULL;
    if (g && g->mv_index[id] >= 0) return &g->mv[g->mv_index[id]];
    if (d->g[TB_GFAIRY].mv_index[id] >= 0) return &d->g[TB_GFAIRY].mv[d->g[TB_GFAIRY].mv_index[id]];
    for (int i = TB_G7; i >= TB_G3; i--) if (d->g[i].mv_index[id] >= 0) return &d->g[i].mv[d->g[i].mv_index[id]];
    return NULL;
}
const TbItem* tb_item(const TbData* d, int generation, int id)
{
    const TbGen* g = tb_gen(d, generation);
    if (id <= 0 || id >= TB_IDS) return NULL;
    if (g && g->it_index[id] >= 0) return &g->it[g->it_index[id]];
    for (int i = TB_G7; i >= TB_G3; i--) if (d->g[i].it_index[id] >= 0) return &d->g[i].it[d->g[i].it_index[id]];
    return NULL;
}
const char* tb_learns(const TbData* d, int generation, int fairy, int species, int move)
{
    const TbGen* g = tb_gen(d, generation);
    const TbSpecies* s = g && species > 0 && species < TB_IDS && g->sp_index[species] >= 0 ? &g->sp[g->sp_index[species]] : NULL;
    for (int i = 0; s && i < s->nlearn; i++) if (s->learn[i].move == move) return s->learn[i].how;
    const TbGen* f = &d->g[TB_GFAIRY];
    if (fairy && species > 0 && species < TB_IDS && f->sp_index[species] >= 0) {
        const TbSpecies* q = &f->sp[f->sp_index[species]];
        for (int i = 0; i < q->nlearn; i++) if (q->learn[i].move == move) return q->learn[i].how;
    }
    return NULL;
}

/* ------------------------------------------------------------------ sets (team-sets.js) */
const char* const TB_STATS[6] = {"HP", "Atk", "Def", "SpA", "SpD", "Spe"};
const char* const TB_STAT_NAMES[6] = {"HP", "Attack", "Defense", "Sp. Atk", "Sp. Def", "Speed"};
const char* const TB_NATURES[25] = {"Hardy", "Lonely", "Brave", "Adamant", "Naughty", "Bold", "Docile", "Relaxed", "Impish", "Lax",
    "Timid", "Hasty", "Serious", "Jolly", "Naive", "Modest", "Mild", "Quiet", "Bashful", "Rash",
    "Calm", "Gentle", "Sassy", "Careful", "Quirky"};
static const int NATURE_STATS[5] = {1, 2, 5, 3, 4};
#define EV_MAX 252
#define EV_TOTAL 510
#define IV_MAX 31
#define MOVE_LAST 0x162
#define BALLS 12
#define BALL 4
#define TRAINER 0u
#define PP_UPS 3
#define HIDDEN_ABILITY 2
static const int FAIRY_MOVES[7] = {577, 580, 586, 587, 588, 608, 611};
static int fairy_move(int id) { for (int i = 0; i < 7; i++) if (FAIRY_MOVES[i] == id) return 1; return 0; }

int tb_valid_species(int id, int generation)
{
    return (id >= 1 && id <= 251) || (id >= 277 && id <= 411) || (generation >= 4 && id >= 413 && id <= 519)
        || (generation >= 6 && id >= 520 && id <= 791) || (generation >= 7 && id >= 792 && id <= 887);
}
int tb_last_move(int generation) { return generation >= 7 ? 745 : generation >= 6 ? 624 : generation >= 4 ? 470 : MOVE_LAST; }
int tb_species_generation(int id) { return id >= 792 && id <= 887 ? 7 : id >= 520 && id <= 791 ? 6 : id >= 413 && id <= 519 ? 4 : 3; }
int tb_move_generation(int id) { return id > 624 && id <= 745 ? 7 : id > 470 && id <= 624 && !fairy_move(id) ? 6 : id > MOVE_LAST && id <= 470 ? 4 : 3; }
int tb_item_generation(int id) { return id >= 0x2EC && id <= 0x30F ? 7 : id >= 0x28A && id <= 0x2EB ? 6 : id == 175 || (id >= 0x224 && id <= 0x289) ? 4 : 3; }

static int nature_effect(int nature, int* up, int* down)
{
    *up = NATURE_STATS[nature / 5]; *down = NATURE_STATS[nature % 5];
    return *up != *down;
}
const char* tb_nature_label(int nature, char* buf, size_t n)
{
    int up, down;
    if (nature_effect(nature, &up, &down)) snprintf(buf, n, "%s (+%s, -%s)", TB_NATURES[nature], TB_STATS[up], TB_STATS[down]);
    else snprintf(buf, n, "%s", TB_NATURES[nature]);
    return buf;
}

static int nick_letter(unsigned c) { return (c >= 0x20 && c <= 0x7e) || (c >= 0xa0 && c <= 0x17f) || c == 0x2640 || c == 0x2642 || (c >= 0x3041 && c <= 0x30fe); }

void tb_default_set(TbSet* s, int species)
{
    memset(s, 0, sizeof *s);
    s->species = (int16_t)species; s->friendship = 255; s->ball = BALL;
    for (int i = 0; i < 6; i++) s->ivs[i] = IV_MAX;
}

static void clean_evs(int16_t evs[6])
{
    int left = EV_TOTAL;
    for (int i = 0; i < 6; i++) {
        int v = evs[i] >= 0 && evs[i] <= EV_MAX ? evs[i] : 0;
        if (v > left) v = left;
        evs[i] = (int16_t)v; left -= v;
    }
}

void tb_clean_set(TbSet* s, int generation)
{
    if (s->item < 0) s->item = 0;
    s->ability = s->ability == 1 ? 1 : s->ability == HIDDEN_ABILITY && generation >= 6 ? HIDDEN_ABILITY : 0;
    if (s->nature < 0 || s->nature > 24) s->nature = 0;
    if (s->gender != 'M' && s->gender != 'F') s->gender = 0;
    s->shiny = s->shiny ? 1 : 0;
    int16_t kept[4] = {0}; int k = 0;
    for (int i = 0; i < 4; i++) {
        const int m = s->moves[i];
        const int known = (m >= 1 && m <= tb_last_move(generation)) || fairy_move(m);
        int dup = 0;
        for (int j = 0; j < k; j++) dup |= kept[j] == m;
        if (k < 4 && known && (m <= MOVE_LAST || m > 357) && !dup) kept[k++] = (int16_t)m;
    }
    memcpy(s->moves, kept, sizeof kept);
    clean_evs(s->evs);
    for (int i = 0; i < 6; i++) if (s->ivs[i] < 0 || s->ivs[i] > IV_MAX) s->ivs[i] = IV_MAX;
    if (s->friendship < 0 || s->friendship > 255) s->friendship = 255;
    if (s->ball < 1 || s->ball > BALLS) s->ball = BALL;
    /* the nickname: the game's letters, trimmed */
    int n = 0;
    for (int i = 0; i < s->nnick && i < TB_NICK; i++) if (nick_letter(s->nick[i])) s->nick[n++] = s->nick[i];
    while (n && s->nick[n - 1] == ' ') n--;
    int lead = 0;
    while (lead < n && s->nick[lead] == ' ') lead++;
    memmove(s->nick, s->nick + lead, sizeof(uint16_t) * (size_t)(n - lead));
    s->nnick = (uint8_t)(n - lead);
}

int tb_genders(int ratio, char out[2])
{
    if (ratio == 255) return 0;
    if (ratio == 0) { out[0] = 'M'; return 1; }
    if (ratio == 254) { out[0] = 'F'; return 1; }
    out[0] = 'M'; out[1] = 'F';
    return 2;
}

void tb_stats(const int base[6], const TbSet* s, int level, int out[6])
{
    int up, down;
    const int eff = nature_effect(s->nature, &up, &down);
    for (int i = 0; i < 6; i++) {
        const int core = (2 * base[i] + s->ivs[i] + s->evs[i] / 4) * level / 100;
        if (i == 0) { out[i] = s->species == 303 ? 1 : core + level + 10; continue; }
        const int v = core + 5;
        out[i] = eff && up == i ? v * 11 / 10 : eff && down == i ? v * 9 / 10 : v;
    }
}

static const char* const HP_TYPES[16] = {"Fighting", "Flying", "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel",
    "Fire", "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark"};
void tb_hidden_power(const int16_t ivs[6], const char** type, int* power)
{
    static const int ORDER[6] = {0, 1, 2, 5, 3, 4};
    int t = 0, p = 0;
    for (int bit = 0; bit < 6; bit++) { t += (ivs[ORDER[bit]] & 1) << bit; p += ((ivs[ORDER[bit]] >> 1) & 1) << bit; }
    *type = HP_TYPES[t * 15 / 63];
    *power = p * 40 / 63 + 30;
}

/* the set's name text for seedOf: its nickname's UTF-16 units */
static uint32_t seed_of(const TbSet* s, int slot)
{
    char head[80];
    snprintf(head, sizeof head, "%d:%d:%d:%s:%s:", slot, s->species, s->nature, s->gender == 'M' ? "M" : s->gender == 'F' ? "F" : "",
             s->shiny ? "true" : "false");
    uint32_t h = 2166136261u;
    for (const char* p = head; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    for (int i = 0; i < s->nnick; i++) h = (h ^ s->nick[i]) * 16777619u;
    return h;
}

uint32_t tb_personality(const TbSet* s, int ratio, int slot)
{
    uint32_t state = seed_of(s, slot);
    if (!state) state = 0x9e3779b9u;
#define NEXT() (state ^= state << 13, state ^= state >> 17, state ^= state << 5, state)
    char g[2];
    const int ng = tb_genders(ratio, g);
    char wanted = 0;
    for (int i = 0; i < ng; i++) if (g[i] == s->gender) wanted = s->gender;
    for (int tries = 0; tries < 200000; tries++) {
        const uint32_t low = NEXT() & 0xffff;
        const uint32_t high = s->shiny ? (low ^ (TRAINER >> 16) ^ (TRAINER & 0xffff) ^ (NEXT() & 7)) : NEXT() >> 16;
        const uint32_t pid = (high << 16) | low;
        if (pid % 25 != (uint32_t)s->nature) continue;
        if (!s->shiny && (((TRAINER >> 16) ^ (TRAINER & 0xffff) ^ high ^ low) < 8)) continue;
        if (wanted && ng == 2 && (((low & 0xff) < (uint32_t)ratio) ? 'F' : 'M') != wanted) continue;
        return pid;
    }
#undef NEXT
    return (uint32_t)s->nature;
}

void tb_wire(const TbSet* s, int ratio, int slot, char* out, size_t n)
{
    size_t o = (size_t)snprintf(out, n, "[%d,%u,%u,%d,%d,%d,%d", s->species, tb_personality(s, ratio, slot), TRAINER, s->ball, s->ability,
                                s->item, s->friendship);
    for (int i = 0; i < 4 && o < n; i++) o += (size_t)snprintf(out + o, n - o, s->moves[i] ? ",%d,%d" : ",0,0", s->moves[i], PP_UPS);
    for (int i = 0; i < 6 && o < n; i++) o += (size_t)snprintf(out + o, n - o, ",%d", s->ivs[i]);
    for (int i = 0; i < 6 && o < n; i++) o += (size_t)snprintf(out + o, n - o, ",%d", s->evs[i]);
    if (o < n) o += (size_t)snprintf(out + o, n - o, ",\"");
    if (!s->nnick && o < n) o += (size_t)snprintf(out + o, n - o, "-");
    for (int i = 0; i < s->nnick && o < n; i++) o += (size_t)snprintf(out + o, n - o, "%04x", s->nick[i]);
    if (o < n) snprintf(out + o, n - o, "\"]");
}

void tb_nick_utf8(const TbSet* s, char* out, size_t n)
{
    size_t o = 0;
    for (int i = 0; i < s->nnick && o + 4 < n; i++) {
        const unsigned c = s->nick[i];
        if (c < 0x80) out[o++] = (char)c;
        else if (c < 0x800) { out[o++] = (char)(0xc0 | c >> 6); out[o++] = (char)(0x80 | (c & 0x3f)); }
        else { out[o++] = (char)(0xe0 | c >> 12); out[o++] = (char)(0x80 | ((c >> 6) & 0x3f)); out[o++] = (char)(0x80 | (c & 0x3f)); }
    }
    out[o] = 0;
}

void tb_nick_set(TbSet* s, const char* in)
{
    s->nnick = 0;
    const unsigned char* p = (const unsigned char*)in;
    int space = 0;
    while (*p && s->nnick < TB_NICK) {
        unsigned c = *p++;
        if (c >= 0xe0 && p[0] && p[1]) { c = (c & 0x0f) << 12 | (p[0] & 0x3f) << 6 | (p[1] & 0x3f); p += 2; }
        else if (c >= 0xc0 && p[0]) { c = (c & 0x1f) << 6 | (p[0] & 0x3f); p++; }
        else if (c >= 0x80) continue;
        if (c == ' ' || c == '\t' || c == '\n') { space = s->nnick > 0; continue; }
        if (!nick_letter(c)) continue;
        if (space && s->nnick < TB_NICK - 1) s->nick[s->nnick++] = ' ';
        space = 0;
        s->nick[s->nnick++] = (uint16_t)c;
    }
}

/* ------------------------------------------------------------------ room rules (formats.js) */
const char* const TB_FORMAT_IDS[TBF_N] = {"casual", "orre", "hoenn", "gen3ou"};
const char* const TB_FORMAT_NAMES[TBF_N] = {"Casual", "Orre Colosseum", "Hoenn Stadium", "Gen 3 OU"};
const int TB_TURN_TIMES[8] = {0, 15, 30, 45, 60, 75, 90, 99};
const int TB_BATTLE_TIMES[8] = {0, 5, 10, 15, 20, 30, 45, 60};

void tb_format_base(int format, TbRules* r)
{
    memset(r, 0, sizeof *r);
    r->format = format; r->level = 50; r->size = 6; r->pool = TBP_ANY; r->soul_dew = 1; r->rules = 3;
    if (format == TBF_ORRE) { r->level = 100; r->dbl = 1; r->size = 4; r->preview = 1; r->pool = TBP_RESTRICTED; r->soul_dew = 0;
        r->species_clause = r->item_clause = 1; r->sleep = TBS_STADIUM; r->freeze = r->self_ko = r->last_mon = r->legal = 1; r->turn = 60; r->battle = 20; }
    else if (format == TBF_HOENN) { r->level = 100; r->size = 3; r->preview = 1; r->pool = TBP_RESTRICTED; r->soul_dew = 0;
        r->species_clause = r->item_clause = 1; r->sleep = TBS_STADIUM; r->freeze = r->self_ko = r->last_mon = r->legal = 1; r->turn = 60; r->battle = 20; }
    else if (format == TBF_GEN3OU) { r->level = 100; r->pool = TBP_OU; r->species_clause = 1; r->sleep = TBS_SMOGON;
        r->freeze = r->hide_hp = r->ohko = r->evasion = r->smogon_bans = r->legal = 1; r->turn = 60; r->battle = 30; }
}

static int timer_ok(int v, int lo, int hi) { return v == 0 || (v >= lo && v <= hi); }
void tb_rules_normalize(TbRules* r)
{
    TbRules base;
    if (r->format < 0 || r->format >= TBF_N) r->format = TBF_CASUAL;
    tb_format_base(r->format, &base);
    if (r->level != 50 && r->level != 100) r->level = base.level;
    if (r->format == TBF_CASUAL) {
        const int keep_level = r->level, size = r->size == 3 || r->size == 6 ? r->size : base.size;
        const int turn = r->turn, battle = r->battle, rules = r->rules, fairy = r->fairy, stage = r->stage;
        *r = base; r->level = keep_level; r->size = size; r->turn = turn; r->battle = battle; r->rules = rules; r->fairy = fairy; r->stage = stage;
    } else {
        r->dbl = r->dbl ? 1 : 0;
        const int ok = r->dbl ? (r->size == 4 || r->size == 6) : (r->size == 3 || r->size == 6);
        if (!ok) r->size = (r->dbl ? (base.size == 4 || base.size == 6) : (base.size == 3 || base.size == 6)) ? base.size : r->dbl ? 4 : 3;
        if (r->pool < 0 || r->pool > TBP_OU) r->pool = base.pool;
        if (r->sleep < 0 || r->sleep > TBS_SMOGON) r->sleep = base.sleep;
    }
    if (!timer_ok(r->turn, 10, 99)) r->turn = base.turn;
    if (!timer_ok(r->battle, 1, 99)) r->battle = base.battle;
    if (r->rules != 3 && r->rules != 4 && r->rules != 6 && r->rules != 7) r->rules = 3;
    r->fairy = r->fairy < 0 ? r->rules >= 6 : r->fairy != 0;   /* unset (-1): with X and Y's rules */
    if (r->stage < 0) r->stage = 0;
}

int tb_rules_json(const TbRules* r, char* out, size_t n)
{
    static const char* const POOL[4] = {"any", "restricted", "legends", "ou"}, *const SLEEP[3] = {"off", "stadium", "smogon"};
#define B(x) ((x) ? "true" : "false")
    return snprintf(out, n, "{\"format\":\"%s\",\"level\":%d,\"battle\":\"%s\",\"size\":%d,\"preview\":%s,\"pool\":\"%s\",\"soulDew\":%s,"
                    "\"speciesClause\":%s,\"itemClause\":%s,\"sleep\":\"%s\",\"freeze\":%s,\"selfKO\":%s,\"lastMon\":%s,\"hideHp\":%s,"
                    "\"ohko\":%s,\"evasion\":%s,\"smogonBans\":%s,\"legal\":%s,\"turnTime\":%d,\"battleTime\":%d,\"battleRules\":%d,"
                    "\"fairy\":%s,\"stage\":%d}",
                    TB_FORMAT_IDS[r->format], r->level, r->dbl ? "double" : "single", r->size, B(r->preview), POOL[r->pool], B(r->soul_dew),
                    B(r->species_clause), B(r->item_clause), SLEEP[r->sleep], B(r->freeze), B(r->self_ko), B(r->last_mon), B(r->hide_hp),
                    B(r->ohko), B(r->evasion), B(r->smogon_bans), B(r->legal), r->turn, r->battle, r->rules, B(r->fairy), r->stage);
#undef B
}

int tb_rules_line(const TbRules* r, char* out, size_t n)
{
    if (!(r->dbl || r->sleep || r->freeze || r->self_ko || r->last_mon || r->hide_hp || r->turn || r->battle)) { if (n) out[0] = 0; return 0; }
    snprintf(out, n, "rules double=%d sleep=%d freeze=%d selfko=%d lastmon=%d hp=%d turn=%d battle=%d", r->dbl, r->sleep, r->freeze,
             r->self_ko, r->last_mon, r->hide_hp, r->turn, r->battle);
    return 1;
}

int tb_to_win(int best_of) { return (best_of == 3 || best_of == 5 ? best_of : 1) / 2 + 1; }

static const char* const POOL_TEXT[4] = {"all Pokémon allowed", "no box legendaries or mythical Pokémon", "no legendary or mythical Pokémon", "no Ubers"};
static const char* const SLEEP_TEXT[3] = {"no sleep clause", "sleep clause", "sleep clause (Smogon's: Rest doesn't count)"};
static const char* const RULES_NAMES[8] = {0, 0, 0, 0, "Diamond and Pearl battle rules", 0, "X and Y battle rules", "Sun and Moon battle rules"};

/* one setting as the room list says it (DESCRIBE), by its place in SETTINGS */
enum { K_LEVEL, K_BATTLE, K_SIZE, K_PREVIEW, K_POOL, K_SOULDEW, K_SPECIES, K_ITEM, K_SLEEP, K_FREEZE, K_SELFKO, K_LASTMON, K_HIDEHP,
       K_OHKO, K_EVASION, K_SMOGON, K_LEGAL, K_TURN, K_BTIME, K_N };
static int setting(const TbRules* r, int k)
{
    const int v[K_N] = {r->level, r->dbl, r->size, r->preview, r->pool, r->soul_dew, r->species_clause, r->item_clause, r->sleep,
                        r->freeze, r->self_ko, r->last_mon, r->hide_hp, r->ohko, r->evasion, r->smogon_bans, r->legal, r->turn, r->battle};
    return v[k];
}
static void say(const TbRules* r, int k, int v, char* out, size_t n)
{
    switch (k) {
    case K_LEVEL: snprintf(out, n, "Level %d", v); break;
    case K_BATTLE: snprintf(out, n, v ? "double battles" : "single battles"); break;
    case K_SIZE: if (r->preview) snprintf(out, n, "bring 6, pick %d", v); else snprintf(out, n, "%d each", v); break;
    case K_PREVIEW: snprintf(out, n, v ? "team preview" : "no team preview"); break;
    case K_POOL: snprintf(out, n, "%s", POOL_TEXT[v & 3]); break;
    case K_SOULDEW: snprintf(out, n, v ? "Soul Dew allowed" : "no Soul Dew"); break;
    case K_SPECIES: snprintf(out, n, v ? "species clause" : "no species clause"); break;
    case K_ITEM: snprintf(out, n, v ? "item clause" : "no item clause"); break;
    case K_SLEEP: snprintf(out, n, "%s", SLEEP_TEXT[v % 3]); break;
    case K_FREEZE: snprintf(out, n, v ? "freeze clause" : "no freeze clause"); break;
    case K_SELFKO: snprintf(out, n, v ? "self-KO clause" : "no self-KO clause"); break;
    case K_LASTMON: snprintf(out, n, v ? "no Perish Song or Destiny Bond from a last Pokémon" : "Perish Song and Destiny Bond allowed on a last Pokémon"); break;
    case K_HIDEHP: snprintf(out, n, v ? "opponent's HP as a bar" : "opponent's exact HP shown"); break;
    case K_OHKO: snprintf(out, n, v ? "no one-hit KO moves" : "one-hit KO moves allowed"); break;
    case K_EVASION: snprintf(out, n, v ? "no evasion moves or items" : "evasion moves and items allowed"); break;
    case K_SMOGON: snprintf(out, n, v ? "Smogon's OU bans" : "none of Smogon's OU bans"); break;
    case K_LEGAL: snprintf(out, n, v ? "only legal Pokémon" : "moves and items a Pokémon couldn't have allowed"); break;
    case K_TURN: if (v) snprintf(out, n, "%d-second turn timer", v); else snprintf(out, n, "no turn timer"); break;
    default: if (v) snprintf(out, n, "%d-minute battle timer", v); else snprintf(out, n, "no battle timer"); break;
    }
}

void tb_describe(const TbRules* r, char* out, size_t n)
{
    size_t o = 0;
    char t[128];
    if (r->format == TBF_CASUAL) {
        o += (size_t)snprintf(out, n, "Level %d, %d Pokémon each", r->level, r->size);
        if (r->turn) { say(r, K_TURN, r->turn, t, sizeof t); o += (size_t)snprintf(out + o, n - o, ", %s", t); }
        if (r->battle && o < n) { say(r, K_BTIME, r->battle, t, sizeof t); o += (size_t)snprintf(out + o, n - o, ", %s", t); }
    } else {
        TbRules base;
        tb_format_base(r->format, &base);
        int changed[K_N], nc = 0;
        for (int k = 0; k < K_N; k++) if (setting(r, k) != setting(&base, k)) changed[nc++] = k;
        /* the named variants (VARIANTS) */
        const char* variant = NULL;
        if ((r->format == TBF_ORRE || r->format == TBF_HOENN) && nc == 2 && changed[0] == K_POOL && changed[1] == K_SOULDEW && r->pool == TBP_ANY && r->soul_dew)
            variant = r->format == TBF_ORRE ? "Orre Unlimited" : "Hoenn Unlimited";
        if ((r->format == TBF_ORRE || r->format == TBF_HOENN) && nc == 2 && changed[0] == K_LEVEL && changed[1] == K_POOL && r->level == 50 && r->pool == TBP_LEGENDS)
            variant = r->format == TBF_ORRE ? "Orre Limited" : "Hoenn Limited";
        if (!nc || variant) o += (size_t)snprintf(out, n, "%s", variant ? variant : TB_FORMAT_NAMES[r->format]);
        else {
            o += (size_t)snprintf(out, n, "%s* (custom):", TB_FORMAT_NAMES[r->format]);
            for (int i = 0; i < nc && o < n; i++) { say(r, changed[i], setting(r, changed[i]), t, sizeof t); o += (size_t)snprintf(out + o, n - o, "%s %s", i ? "," : "", t); }
        }
    }
    if (o < n && r->rules > 3 && RULES_NAMES[r->rules]) o += (size_t)snprintf(out + o, n - o, " · %s", RULES_NAMES[r->rules]);
    if (o < n && r->fairy != (r->rules >= 6)) snprintf(out + o, n - o, " · %s", r->fairy ? "Gen 6 types" : "no Gen 6 types");
}

int tb_rules_text(const TbRules* r, char lines[][96], int max)
{
    int k = 0;
#define ADD(...) do { if (k < max) snprintf(lines[k++], 96, __VA_ARGS__); } while (0)
    char t[128];
    if (r->format == TBF_CASUAL) { ADD("Level %d", r->level); ADD("%d Pokémon each", r->size); ADD("no clauses"); }
    else for (int key = K_LEVEL; key <= K_SIZE; key++) { say(r, key, setting(r, key), t, sizeof t); ADD("%s", t); }
    if (r->rules > 3 && RULES_NAMES[r->rules]) ADD("%s", RULES_NAMES[r->rules]);
    if (r->fairy) ADD("Gen 6 types");
    if (r->turn) { say(r, K_TURN, r->turn, t, sizeof t); ADD("%s", t); }
    if (r->battle) { say(r, K_BTIME, r->battle, t, sizeof t); ADD("%s", t); }
    if (r->format == TBF_CASUAL) return k;
    if (!r->preview && r->size == 6) ADD("no team preview");
    if (r->pool != TBP_ANY) ADD("%s", POOL_TEXT[r->pool]);
    if (!r->soul_dew) ADD("no Soul Dew");
    if (r->species_clause) ADD("species clause");
    if (r->item_clause) ADD("item clause");
    if (r->sleep) ADD("%s", SLEEP_TEXT[r->sleep]);
    for (int key = K_FREEZE; key <= K_LEGAL; key++) if (setting(r, key)) { say(r, key, 1, t, sizeof t); ADD("%s", t); }
#undef ADD
    return k;
}

/* ------------------------------------------------------------------ the online setup (parties.js) */
void tb_online_default(TbOnline* o)
{
    memset(o, 0, sizeof *o);
    snprintf(o->trainer, sizeof o->trainer, "Trainer");
    o->level = 50; o->size = 6; o->rules = 3; o->best_of = 1; o->listed = 1; o->crossplay = 1; o->format = TBF_CASUAL;
    for (int f = 0; f < TBF_N; f++) tb_format_base(f, &o->custom[f]);
}

char* tb_trainer_name(const char* in, char* out, size_t n)
{
    size_t o = 0;
    int space = 0;
    for (const unsigned char* p = (const unsigned char*)in; *p && o + 1 < n && o < 10; p++) {
        if (*p == ' ') { space = o > 0; continue; }
        if (!isalnum(*p)) continue;   /* (a letter with an accent goes: the game's names are plain) */
        if (space && o + 2 < n && o < 9) out[o++] = ' ';
        space = 0;
        out[o++] = (char)*p;
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
    if (!o) snprintf(out, n, "Trainer");
    return out;
}

static int format_of(const char* id) { for (int f = 0; f < TBF_N; f++) if (!strcmp(id, TB_FORMAT_IDS[f])) return f; return -1; }

/* a format's change, key=value (parties.js cleanCustom's keys) */
static void custom_set(TbRules* r, const char* key, const char* value)
{
    const int v = atoi(value);
    if (!strcmp(key, "level")) r->level = v;
    else if (!strcmp(key, "battle")) r->dbl = !strcmp(value, "double");
    else if (!strcmp(key, "size")) r->size = v;
    else if (!strcmp(key, "preview")) r->preview = v;
    else if (!strcmp(key, "pool")) r->pool = !strcmp(value, "restricted") ? TBP_RESTRICTED : !strcmp(value, "legends") ? TBP_LEGENDS : !strcmp(value, "ou") ? TBP_OU : TBP_ANY;
    else if (!strcmp(key, "soulDew")) r->soul_dew = v;
    else if (!strcmp(key, "speciesClause")) r->species_clause = v;
    else if (!strcmp(key, "itemClause")) r->item_clause = v;
    else if (!strcmp(key, "sleep")) r->sleep = !strcmp(value, "stadium") ? TBS_STADIUM : !strcmp(value, "smogon") ? TBS_SMOGON : TBS_OFF;
    else if (!strcmp(key, "freeze")) r->freeze = v;
    else if (!strcmp(key, "selfKO")) r->self_ko = v;
    else if (!strcmp(key, "lastMon")) r->last_mon = v;
    else if (!strcmp(key, "hideHp")) r->hide_hp = v;
    else if (!strcmp(key, "ohko")) r->ohko = v;
    else if (!strcmp(key, "evasion")) r->evasion = v;
    else if (!strcmp(key, "smogonBans")) r->smogon_bans = v;
    else if (!strcmp(key, "legal")) r->legal = v;
    else if (!strcmp(key, "turnTime")) r->turn = v;
    else if (!strcmp(key, "battleTime")) r->battle = v;
}

/* a value of the rules' JSON object, as custom_set takes it (true 1, false 0, a string without its quotes); 0: not there */
static int json_value(const char* json, const char* key, char* out, size_t n)
{
    char k[40];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char* p = strstr(json, k);
    if (!p) return 0;
    p += strlen(k);
    while (*p == ' ') p++;
    size_t o = 0;
    if (*p == '"') { for (p++; *p && *p != '"' && o + 1 < n; p++) out[o++] = *p; }
    else if (!strncmp(p, "true", 4)) out[o++] = '1';
    else if (!strncmp(p, "false", 5)) out[o++] = '0';
    else for (; (*p == '-' || (*p >= '0' && *p <= '9')) && o + 1 < n; p++) out[o++] = *p;
    out[o] = 0;
    return o > 0;
}

int tb_rules_parse(const char* json, TbRules* r)
{
    static const char* const KEYS[] = {"level", "battle", "size", "preview", "pool", "soulDew", "speciesClause", "itemClause", "sleep",
        "freeze", "selfKO", "lastMon", "hideHp", "ohko", "evasion", "smogonBans", "legal", "turnTime", "battleTime"};
    char v[32];
    int format = TBF_CASUAL;
    if (json_value(json, "format", v, sizeof v) && format_of(v) >= 0) format = format_of(v);
    tb_format_base(format, r);   /* (what the JSON leaves out is the format's: formats.js normalize) */
    for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++) if (json_value(json, KEYS[i], v, sizeof v)) custom_set(r, KEYS[i], v);
    r->rules = json_value(json, "battleRules", v, sizeof v) ? atoi(v) : 3;
    r->fairy = json_value(json, "fairy", v, sizeof v) ? atoi(v) : -1;
    r->stage = json_value(json, "stage", v, sizeof v) ? atoi(v) : 0;
    tb_rules_normalize(r);
    const char* m = strstr(json, "\"mechanics\":");   /* the room's own changes to its rules' mechanics: no file has them */
    if (!m) return 1;
    m += 12;
    while (*m == ' ') m++;
    if (*m == '{') { m++; while (*m == ' ') m++; }
    return *m == '}' ? 1 : 2;
}

static int read_store(TbOnline* o, const char* path, int only_parties)
{
    char* text = read_file(path);
    if (!text) return -1;
    if (strncmp(text, "TO\t1", 4)) { free(text); return -1; }
    int added = 0;
    TbParty* p = NULL;
    char* line = text;
    while (line && *line) {
        char* next = strchr(line, '\n');
        if (next) *next++ = 0;
        char* w[16];
        const int n = split(line, w, 16, '\t');
        if (!strcmp(w[0], "P") && n >= 4) {
            p = NULL;
            int dup = 0;
            for (int i = 0; i < o->n; i++) dup |= !strcmp(o->parties[i].id, w[1]);
            if (!dup && o->n < TB_MAX_PARTIES) {
                p = &o->parties[o->n++];
                memset(p, 0, sizeof *p);
                copy(p->id, sizeof p->id, w[1]);
                const int g = atoi(w[2]);
                p->gen = tb_gen_index(g) >= 0 ? g : 3;
                copy(p->name, sizeof p->name, w[3]);
                added++;
            }
        } else if (!strcmp(w[0], "T") && n >= 13 && p && p->n < TB_PARTY) {
            TbSet* s = &p->sets[p->n];
            tb_default_set(s, atoi(w[1]));
            s->item = (int16_t)atoi(w[2]); s->ability = (int16_t)atoi(w[3]); s->nature = (int16_t)atoi(w[4]);
            s->gender = w[5][0] == 'M' || w[5][0] == 'F' ? w[5][0] : 0;
            s->shiny = (uint8_t)atoi(w[6]); s->friendship = (int16_t)atoi(w[7]); s->ball = (int16_t)atoi(w[8]);
            char* v[6];
            int k = split(w[9], v, 4, ',');
            for (int i = 0; i < k && i < 4; i++) s->moves[i] = (int16_t)atoi(v[i]);
            k = split(w[10], v, 6, ',');
            for (int i = 0; i < k; i++) s->evs[i] = (int16_t)atoi(v[i]);
            k = split(w[11], v, 6, ',');
            for (int i = 0; i < k; i++) s->ivs[i] = (int16_t)atoi(v[i]);
            if (strcmp(w[12], "-")) for (const char* h = w[12]; strlen(h) >= 4 && s->nnick < TB_NICK; h += 4) {
                char u[5] = {h[0], h[1], h[2], h[3], 0};
                s->nick[s->nnick++] = (uint16_t)strtoul(u, NULL, 16);
            }
            if (tb_valid_species(s->species, p->gen)) { tb_clean_set(s, p->gen); p->n++; }
        } else if (!only_parties && n >= 2) {
            if (!strcmp(w[0], "trainer")) tb_trainer_name(w[1], o->trainer, sizeof o->trainer);
            else if (!strcmp(w[0], "selected")) copy(o->selected, sizeof o->selected, w[1]);
            else if (!strcmp(w[0], "level")) o->level = atoi(w[1]) == 100 ? 100 : 50;
            else if (!strcmp(w[0], "size")) o->size = atoi(w[1]) == 3 ? 3 : 6;
            else if (!strcmp(w[0], "turnTime")) o->turn = timer_ok(atoi(w[1]), 10, 99) ? atoi(w[1]) : 0;
            else if (!strcmp(w[0], "battleTime")) o->battle = timer_ok(atoi(w[1]), 1, 99) ? atoi(w[1]) : 0;
            else if (!strcmp(w[0], "battleRules")) { const int r = atoi(w[1]); o->rules = r == 4 || r == 6 || r == 7 ? r : 3; }
            else if (!strcmp(w[0], "bestOf")) { const int b = atoi(w[1]); o->best_of = b == 3 || b == 5 ? b : 1; }
            else if (!strcmp(w[0], "listed")) o->listed = atoi(w[1]) != 0;
            else if (!strcmp(w[0], "crossplay")) o->crossplay = atoi(w[1]) != 0;
            else if (!strcmp(w[0], "fairy")) o->fairy = atoi(w[1]) != 0;
            else if (!strcmp(w[0], "format")) { const int f = format_of(w[1]); o->format = f >= 0 ? f : TBF_CASUAL; }
            else if (!strcmp(w[0], "custom") && n >= 2) {
                const int f = format_of(w[1]);
                if (f > TBF_CASUAL) {
                    tb_format_base(f, &o->custom[f]);
                    for (int i = 2; i < n; i++) { char* eq = strchr(w[i], '='); if (eq) { *eq = 0; custom_set(&o->custom[f], w[i], eq + 1); } }
                    tb_rules_normalize(&o->custom[f]);
                    o->custom[f].format = f;
                }
            }
        }
        line = next;
    }
    free(text);
    return added;
}

int tb_online_load(TbOnline* o, const char* path)
{
    tb_online_default(o);
    return read_store(o, path, 0) >= 0;
}

int tb_online_merge(TbOnline* o, const char* path)
{
    const int had = o->n;
    const int n = read_store(o, path, had > 0);
    return n < 0 ? 0 : n;
}

int tb_online_save(const TbOnline* o, const char* path)
{
    char tmp[400];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "TO\t1\ntrainer\t%s\nselected\t%s\nlevel\t%d\nsize\t%d\nturnTime\t%d\nbattleTime\t%d\nbattleRules\t%d\nbestOf\t%d\n"
               "listed\t%d\ncrossplay\t%d\nfairy\t%d\nformat\t%s\n",
            o->trainer, o->selected, o->level, o->size, o->turn, o->battle, o->rules, o->best_of, o->listed, o->crossplay, o->fairy,
            TB_FORMAT_IDS[o->format]);
    static const char* const KEYS[K_N] = {"level", "battle", "size", "preview", "pool", "soulDew", "speciesClause", "itemClause", "sleep",
        "freeze", "selfKO", "lastMon", "hideHp", "ohko", "evasion", "smogonBans", "legal", "turnTime", "battleTime"};
    static const char* const POOL[4] = {"any", "restricted", "legends", "ou"}, *const SLEEP[3] = {"off", "stadium", "smogon"};
    for (int fm = TBF_ORRE; fm < TBF_N; fm++) {
        TbRules base;
        tb_format_base(fm, &base);
        fprintf(f, "custom\t%s", TB_FORMAT_IDS[fm]);
        for (int k = 0; k < K_N; k++) {
            const int v = setting(&o->custom[fm], k);
            if (v == setting(&base, k)) continue;
            if (k == K_BATTLE) fprintf(f, "\tbattle=%s", v ? "double" : "single");
            else if (k == K_POOL) fprintf(f, "\tpool=%s", POOL[v & 3]);
            else if (k == K_SLEEP) fprintf(f, "\tsleep=%s", SLEEP[v % 3]);
            else fprintf(f, "\t%s=%d", KEYS[k], v);
        }
        fprintf(f, "\n");
    }
    for (int i = 0; i < o->n; i++) {
        const TbParty* p = &o->parties[i];
        fprintf(f, "P\t%s\t%d\t%s\n", p->id, p->gen, p->name);
        for (int j = 0; j < p->n; j++) {
            const TbSet* s = &p->sets[j];
            fprintf(f, "T\t%d\t%d\t%d\t%d\t%s\t%d\t%d\t%d\t%d,%d,%d,%d\t%d,%d,%d,%d,%d,%d\t%d,%d,%d,%d,%d,%d\t", s->species, s->item, s->ability,
                    s->nature, s->gender == 'M' ? "M" : s->gender == 'F' ? "F" : "-", s->shiny, s->friendship, s->ball,
                    s->moves[0], s->moves[1], s->moves[2], s->moves[3], s->evs[0], s->evs[1], s->evs[2], s->evs[3], s->evs[4], s->evs[5],
                    s->ivs[0], s->ivs[1], s->ivs[2], s->ivs[3], s->ivs[4], s->ivs[5]);
            if (!s->nnick) fputc('-', f);
            for (int k = 0; k < s->nnick; k++) fprintf(f, "%04x", s->nick[k]);
            fputc('\n', f);
        }
    }
    const int ok = fclose(f) == 0;
    if (!ok) { remove(tmp); return 0; }
    remove(path);
    return rename(tmp, path) == 0;
}

TbParty* tb_selected(TbOnline* o)
{
    if (!strcmp(o->selected, TB_STORY)) return NULL;   /* (the Story party stays chosen: teampage.h's to read) */
    for (int i = 0; i < o->n; i++) if (!strcmp(o->parties[i].id, o->selected) && o->parties[i].n == TB_PARTY) return &o->parties[i];
    for (int i = 0; i < o->n; i++) if (o->parties[i].n == TB_PARTY) { snprintf(o->selected, sizeof o->selected, "%s", o->parties[i].id); return &o->parties[i]; }
    return NULL;
}

void tb_room_rules(const TbOnline* o, TbRules* r)
{
    if (o->format == TBF_CASUAL) {
        tb_format_base(TBF_CASUAL, r);
        r->level = o->level; r->size = o->size; r->turn = o->turn; r->battle = o->battle;
    } else *r = o->custom[o->format];
    r->format = o->format; r->rules = o->rules; r->fairy = o->fairy;
    tb_rules_normalize(r);
}

void tb_new_party_id(const TbOnline* o, char* out, size_t n)
{
    for (int k = o->n + 1;; k++) {
        snprintf(out, n, "party-sw%d", k);
        int dup = 0;
        for (int i = 0; i < o->n; i++) dup |= !strcmp(o->parties[i].id, out);
        if (!dup) return;
    }
}

/* ------------------------------------------------------------------ a party's problems (formats.js problems) */
static const int RESTRICTED[] = {150, 249, 250, 404, 405, 406, 509, 510, 513, 669, 670, 672, 742, 743, 744, 758, 764, 765, 859, 860, 861, 862, 870, 884, 885, 886};
static const int MYTHICAL[] = {151, 251, 409, 410, 515, 516, 517, 518, 519, 520, 673, 674, 675, 745, 746, 747, 748, 749, 750, 759, 773, 871, 872, 877};
static const int LEGENDARY[] = {144, 145, 146, 243, 244, 245, 401, 402, 403, 407, 408, 506, 507, 508, 511, 512, 514, 664, 665, 666, 667, 668, 671, 761, 762, 763,
    842, 843, 855, 856, 857, 858, 863, 864, 865, 866, 867, 868, 869, 873, 874, 875, 876};
static const int UBERS[] = {150, 151, 249, 250, 404, 405, 406, 407, 408, 410, 202, 360, 748, 749, 750};
#define IN(list, v) in_list(list, (int)(sizeof list / sizeof list[0]), v)
static int in_list(const int* l, int n, int v) { for (int i = 0; i < n; i++) if (l[i] == v) return 1; return 0; }
static int banned(int pool, int id)
{
    if (pool == TBP_RESTRICTED) return IN(RESTRICTED, id) || IN(MYTHICAL, id);
    if (pool == TBP_LEGENDS) return IN(RESTRICTED, id) || IN(MYTHICAL, id) || IN(LEGENDARY, id);
    if (pool == TBP_OU) return IN(UBERS, id);
    return 0;
}
/* formats.js ABILITIES: the species whose abilities those rules ask about */
static const struct { int16_t species, a[2]; } ABILITIES[] = {{27, {8, 0}}, {28, {8, 0}}, {50, {8, 71}}, {51, {8, 71}}, {81, {42, 5}}, {82, {42, 5}},
    {100, {43, 9}}, {101, {43, 9}}, {122, {43, 0}}, {193, {3, 14}}, {202, {23, 0}}, {207, {52, 8}}, {302, {3, 0}}, {320, {5, 42}},
    {332, {52, 71}}, {344, {8, 0}}, {345, {8, 0}}, {360, {23, 0}}, {370, {43, 0}}, {371, {43, 0}}, {372, {43, 0}}};
static int ability_of(const TbSet* s)
{
    for (size_t i = 0; i < sizeof ABILITIES / sizeof ABILITIES[0]; i++)
        if (ABILITIES[i].species == s->species) return ABILITIES[i].a[s->ability == 1 && ABILITIES[i].a[1] ? 1 : 0];
    return 0;
}
static int laterSpecies(int id) { return id >= 413 && id <= 519; }
static int laterMove(int id) { return id >= 358 && id <= 470; }
static int gen6Item(int id) { return id >= 0x28A && id <= 0x2EB; }
static int gen7Item(int id) { return id >= 0x2EC && id <= 0x30F; }
static int laterItem(int id) { return id == 175 || (id >= 0x224 && id <= 0x289) || gen6Item(id) || gen7Item(id); }
static int gen6Species(int id) { return id >= 520 && id <= 791; }
static int gen6Move(int id) { return id >= 471 && id <= 624 && !fairy_move(id); }
static int gen7Species(int id) { return id >= 792 && id <= 887; }
static int gen7Move(int id) { return id >= 625 && id <= 745; }
static int megaItem(int id) { return id >= 0x2A5 && id <= 0x2D5; }
static int zItem(int id) { return id >= 0x2D6 && id <= 0x2F7; }
/* the mechanics' preset by the rules (mechanics.js): Gen 6 items, Mega Evolution and hidden abilities from 6, Z-Moves and
 * Gen 7 items from 7 (a room's own changes to them aren't offered on the Switch) */
static int gen6_items_on(const TbRules* r) { return r->rules >= 6; }
static int mega_on(const TbRules* r) { return r->rules >= 6; }
static int z_on(const TbRules* r) { return r->rules >= 7; }
static int gen7_items_on(const TbRules* r) { return r->rules >= 7; }
static int hidden_on(const TbRules* r) { return r->rules >= 6; }

int tb_problems(const TbData* d, const TbRules* r, const TbParty* p, char out[][160], int max)
{
    int k = 0;
#define ADD(...) do { if (k < max) { snprintf(out[k], 160, __VA_ARGS__); int dup_ = 0; for (int q_ = 0; q_ < k; q_++) dup_ |= !strcmp(out[q_], out[k]); if (!dup_) k++; } } while (0)
    const int g = p->gen;
#define SN(id) (tb_species(d, g, id) ? tb_species(d, g, id)->name : "a Pokémon")
#define MN(id) (tb_move(d, g, id) ? tb_move(d, g, id)->name : "a move")
#define IN_(id) (tb_item(d, g, id) ? tb_item(d, g, id)->name : "an item")
    /* parties.js rulesProblem */
    if (g >= 6 && r->rules < 6) ADD("%s is a Generation 6 party, which battles only under X and Y battle rules.", p->name);
    else if (g >= 4 && r->rules < 4) ADD("%s is a Generation 4 party, which battles only under Diamond and Pearl or X and Y battle rules.", p->name);
    if (p->n < r->size) ADD("This room plays %d Pokémon each: your party has %d.", r->size, p->n);
    /* generationProblems, in its order */
    const int hg = r->rules >= 7 ? 7 : 6;
    for (int i = 0; i < p->n; i++) {
        const TbSet* s = &p->sets[i];
        if (gen6Item(s->item) && !(gen6_items_on(r) || (megaItem(s->item) && mega_on(r)) || (zItem(s->item) && z_on(r))))
            ADD("%s holds %s, a Generation 6 item, which plays only in a room with Gen 6 items.", SN(s->species), IN_(s->item));
        if (gen7Item(s->item) && !(zItem(s->item) ? z_on(r) : gen7_items_on(r)))
            ADD("%s holds %s, a Generation 7 item, which plays only in a room with %s.", SN(s->species), IN_(s->item), zItem(s->item) ? "Z-Moves" : "Gen 7 items");
        if (s->ability == 2) {
            const TbSpecies* hs = tb_gen(d, hg) && tb_gen(d, hg)->sp_index[s->species] >= 0 ? &tb_gen(d, hg)->sp[tb_gen(d, hg)->sp_index[s->species]] : NULL;
            int has_hidden = 0;
            for (int a = 0; hs && a < hs->nab; a++) has_hidden |= hs->ab[a].slot == 2;
            if (!(hidden_on(r) && has_hidden))
                ADD(hidden_on(r) ? "%s has no hidden ability the game has." : "%s has its hidden ability, which plays only in a room with hidden abilities.", SN(s->species));
        }
    }
    if (!r->fairy) for (int i = 0; i < p->n; i++) for (int m = 0; m < 4; m++) if (fairy_move(p->sets[i].moves[m]))
        ADD("%s knows %s, a Fairy-type move, which plays only in a room with Gen 6 types.", SN(p->sets[i].species), MN(p->sets[i].moves[m]));
    const char* sixth = r->rules < 6 ? "which play only under X and Y battle rules" : r->format == TBF_GEN3OU ? "which Gen 3 OU doesn't have" : NULL;
    if (sixth) for (int i = 0; i < p->n; i++) {
        const TbSet* s = &p->sets[i];
        if (gen6Species(s->species)) ADD("%s is a Generation %d Pokémon, %s.", SN(s->species), s->species <= 675 ? 5 : 6, sixth);
        for (int m = 0; m < 4; m++) if (gen6Move(s->moves[m])) ADD("%s knows %s, a Generation 5 or 6 move, %s.", SN(s->species), MN(s->moves[m]), sixth);
    }
    const char* seventh = r->rules < 7 ? "which play only under Sun and Moon battle rules" : r->format == TBF_GEN3OU ? "which Gen 3 OU doesn't have" : NULL;
    if (seventh) for (int i = 0; i < p->n; i++) {
        const TbSet* s = &p->sets[i];
        if (gen7Species(s->species)) ADD("%s is a Generation 7 Pokémon, %s.", SN(s->species), seventh);
        for (int m = 0; m < 4; m++) if (gen7Move(s->moves[m])) ADD("%s knows %s, a Generation 7 move, %s.", SN(s->species), MN(s->moves[m]), seventh);
    }
    const char* why = r->rules < 4 ? "which play only under Diamond and Pearl battle rules" : r->format == TBF_GEN3OU ? "which Gen 3 OU doesn't have" : NULL;
    if (why) for (int i = 0; i < p->n; i++) {
        const TbSet* s = &p->sets[i];
        if (laterSpecies(s->species)) ADD("%s is a Generation 4 Pokémon, %s.", SN(s->species), why);
        for (int m = 0; m < 4; m++) if (laterMove(s->moves[m])) ADD("%s knows %s, a Generation 4 move, %s.", SN(s->species), MN(s->moves[m]), why);
        if (laterItem(s->item) && !gen6Item(s->item) && !gen7Item(s->item)) ADD("%s holds %s, a Generation 4 item, %s.", SN(s->species), IN_(s->item), why);
    }
    if (r->format == TBF_CASUAL) return k;
    for (int i = 0; i < p->n; i++) if (banned(r->pool, p->sets[i].species)) ADD("%s isn't allowed (%s).", SN(p->sets[i].species), POOL_TEXT[r->pool]);
    if (r->species_clause)
        for (int i = 0; i < p->n; i++) for (int j = 0; j < i; j++) if (p->sets[i].species == p->sets[j].species)
            ADD("Two %s: species clause allows one of each.", SN(p->sets[i].species));
    if (r->item_clause)
        for (int i = 0; i < p->n; i++) for (int j = 0; j < i; j++) if (p->sets[i].item && p->sets[i].item == p->sets[j].item)
            ADD("Two Pokémon hold %s: item clause allows one of each.", IN_(p->sets[i].item));
    static const int OHKO[] = {90, 12, 32, 329}, EVASION_MOVES[] = {104, 107}, EVASION_ITEMS[] = {179, 221};
    for (int i = 0; i < p->n; i++) {
        const TbSet* s = &p->sets[i];
        if (!r->soul_dew && s->item == 191) ADD("%s holds Soul Dew, which isn't allowed.", SN(s->species));
        for (int m = 0; m < 4; m++) {
            const int mv = s->moves[m];
            if (!mv) continue;
            if ((r->ohko && IN(OHKO, mv)) || (r->evasion && IN(EVASION_MOVES, mv)) || (r->smogon_bans && (mv == 274 || mv == 207)))
                ADD("%s knows %s, which isn't allowed.", SN(s->species), MN(mv));
        }
        if (r->evasion && IN(EVASION_ITEMS, s->item)) ADD("%s holds %s, which isn't allowed (no evasion items).", SN(s->species), IN_(s->item));
    }
    if (r->smogon_bans) {   /* smogonProblems */
        static const int TRAP_MOVES[] = {335, 212, 169}, TRAP_AB[] = {71, 42, 23}, ACC[] = {28, 108, 134, 148, 189};
        static const int SPD_MOVES[] = {97, 349, 246, 318}, SPD_ITEMS[] = {170, 174};
        static const int BOOST_MOVES[] = {151, 97, 133, 112, 187, 339, 347, 322, 174, 111, 349, 74, 106, 336, 334, 96, 159, 14, 294, 110};
        static const int BOOST_ITEMS[] = {172, 169, 168, 171, 170, 174};
        int passers = 0;
        for (int i = 0; i < p->n; i++) {
            const TbSet* s = &p->sets[i];
            const int ab = ability_of(s);
            const char* name = SN(s->species);
            int has_pass = 0, trap = 0, acc = 0, speed = 0, boosts = 0;
            for (int m = 0; m < 4; m++) {
                const int mv = s->moves[m];
                if (!mv) continue;
                has_pass |= mv == 226;
                if (IN(TRAP_MOVES, mv) && !trap) trap = mv;
                if (IN(ACC, mv) && !acc) acc = mv;
                speed += IN(SPD_MOVES, mv);
                boosts += IN(BOOST_MOVES, mv);
            }
            if (ab == 8) ADD("%s has Sand Veil, which isn't allowed.", name);
            if (ab == 43) ADD("%s has Soundproof, which isn't allowed.", name);
            if (s->item == 183) ADD("%s holds %s, which isn't allowed.", name, IN_(183));
            if (s->species == 235) for (int m = 0; m < 4; m++) if (s->moves[m] == 275) ADD("Smeargle can't have %s.", MN(275));
            if (acc && (trap || IN(TRAP_AB, ab)))
                ADD("%s can trap and has %s: a trapping move or ability with a sure accuracy drop isn't allowed.", name, MN(acc));
            if (!has_pass) continue;
            if (trap) ADD("%s has Baton Pass with %s, which isn't allowed.", name, MN(trap));
            speed += IN(SPD_ITEMS, s->item) + (ab == 3);
            if (speed) ADD("%s has Baton Pass and a way to boost its Speed, which isn't allowed.", name);
            boosts += IN(BOOST_ITEMS, s->item) + (ab == 3);
            if (boosts > 1) ADD("%s has Baton Pass and more than one way to boost its stats, which isn't allowed.", name);
            if (boosts == 1 && ++passers > 1) ADD("More than one Pokémon has Baton Pass and a way to boost its stats, which isn't allowed.");
        }
    }
    if (r->legal) {   /* legalityProblems: the moves it could know, by the rules' generation */
        const int lg = r->rules >= 7 ? 7 : r->rules >= 6 ? 6 : r->rules >= 4 ? 4 : 3;
        for (int i = 0; i < p->n; i++) {
            const TbSet* s = &p->sets[i];
            for (int m = 0; m < 4; m++) {
                const int mv = s->moves[m];
                if (!mv || !tb_gen(d, lg)) continue;
                const int known = mv <= MOVE_LAST || (lg >= 4 && laterMove(mv)) || (lg >= 6 && gen6Move(mv)) || (lg >= 7 && gen7Move(mv)) || (r->fairy && fairy_move(mv));
                int twice = 0;
                for (int j = 0; j < m; j++) twice |= s->moves[j] == mv;
                if (!known) { if (!laterMove(mv) && !fairy_move(mv) && !gen6Move(mv) && !gen7Move(mv)) ADD("%s knows a move this game doesn't have as a Pokémon's own (#%d).", SN(s->species), mv); }
                else if (twice) ADD("%s knows %s twice.", SN(s->species), MN(mv));
                else if (!tb_learns(d, lg, r->fairy && fairy_move(mv) && lg < 6, s->species, mv)) {
                    if (fairy_move(mv)) ADD("%s can't learn %s in generation 6.", SN(s->species), MN(mv));
                    else ADD("%s can't learn %s in the %s generation.", SN(s->species), MN(mv), lg == 3 ? "third" : lg == 4 ? "fourth" : lg == 6 ? "sixth" : "seventh");
                }
            }
        }
    }
#undef ADD
    return k;
}

/* ------------------------------------------------------------------ Showdown's text */
static void key_of(const char* in, char* out, size_t n)
{
    size_t o = 0;
    for (const unsigned char* p = (const unsigned char*)in; *p && o + 1 < n; p++) {
        if (p[0] == 0xe2 && p[1] == 0x99 && (p[2] == 0x80 || p[2] == 0x82)) { out[o++] = p[2] == 0x80 ? 'f' : 'm'; p += 2; continue; }
        if (isalnum(*p)) out[o++] = (char)tolower(*p);
    }
    out[o] = 0;
}
static const char* renamed(const char* k)
{
    return !strcmp(k, "feintattack") ? "faintattack" : !strcmp(k, "highjumpkick") ? "hijumpkick" : !strcmp(k, "visegrip") ? "vicegrip"
         : !strcmp(k, "smellingsalts") ? "smellingsalt" : k;
}
static const char* showdown_name(const char* name)
{
    char k[64]; key_of(name, k, sizeof k);
    return !strcmp(k, "faintattack") ? "Feint Attack" : !strcmp(k, "hijumpkick") ? "High Jump Kick" : !strcmp(k, "vicegrip") ? "Vise Grip"
         : !strcmp(k, "smellingsalt") ? "Smelling Salts" : name;
}

static const TbSpecies* find_species(const TbGen* g, const char* name)
{
    char want[64], k[64];
    key_of(name, want, sizeof want);
    for (int i = 0; g && i < g->nsp; i++) { key_of(g->sp[i].name, k, sizeof k); if (k[0] && !strcmp(k, want)) return &g->sp[i]; }
    return NULL;
}
static const TbMove* find_move(const TbData* d, int gen, int fairy, const char* name)
{
    char want[64], k[64];
    key_of(name, want, sizeof want);
    const char* alt = renamed(want);
    const TbGen* lists[2] = {tb_gen(d, gen), fairy ? &d->g[TB_GFAIRY] : NULL};
    for (int l = 0; l < 2; l++) for (int i = 0; lists[l] && i < lists[l]->nmv; i++) {
        key_of(lists[l]->mv[i].name, k, sizeof k);
        if (!strcmp(k, want) || !strcmp(k, alt)) return &lists[l]->mv[i];
    }
    return NULL;
}
static const TbItem* find_item(const TbGen* g, const char* name)
{
    char want[64], k[64];
    key_of(name, want, sizeof want);
    for (int i = 0; g && i < g->nit; i++) { key_of(g->it[i].name, k, sizeof k); if (!strcmp(k, want)) return &g->it[i]; }
    return NULL;
}

static char* trim(char* s)
{
    while (*s == ' ' || *s == '\t' || *s == '\r') s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) s[--n] = 0;
    return s;
}

int tb_showdown_parse(const TbData* d, const char* text, int gen, TbParty* out, char problems[][160], int max, int* np)
{
    *np = 0;
    out->n = 0;
    const TbGen* g = tb_gen(d, gen);
    if (!g) return 0;
#define PROB(...) do { if (*np < max) snprintf(problems[(*np)++], 160, __VA_ARGS__); } while (0)
    char* all = strdup(text);
    if (!all) return 0;
    /* blocks between empty lines */
    char* lines[512]; int nl = 0;
    for (char* p = all; p && nl < 512;) { lines[nl++] = p; char* e = strchr(p, '\n'); if (!e) break; *e = 0; p = e + 1; }
    int at = 0;
    while (at < nl) {
        while (at < nl && !*trim(lines[at])) at++;
        int end = at;
        while (end < nl && *trim(lines[end])) end++;
        if (at >= nl) break;
        int first = at;
        while (first < end && trim(lines[first])[0] == '=' ) first++;   /* "=== [gen3] Team ===" */
        if (first >= end) { at = end; continue; }
        char head[200]; snprintf(head, sizeof head, "%s", trim(lines[first]));
        char* item_name = strstr(head, " @ ");
        if (item_name) { *item_name = 0; item_name = trim(item_name + 3); }
        char* h = trim(head);
        char gender = 0;
        size_t hl = strlen(h);
        if (hl > 4 && h[hl - 1] == ')' && h[hl - 3] == '(' && (h[hl - 2] == 'M' || h[hl - 2] == 'F')) { gender = h[hl - 2]; h[hl - 3] = 0; h = trim(h); hl = strlen(h); }
        char species_name[64] = "", nickname[64] = "";
        char* open = hl && h[hl - 1] == ')' ? strrchr(h, '(') : NULL;
        if (open) { *open = 0; h[strlen(h)] = 0; snprintf(nickname, sizeof nickname, "%s", trim(h)); open[strlen(open + 1)] = 0; snprintf(species_name, sizeof species_name, "%s", trim(open + 1)); }
        else snprintf(species_name, sizeof species_name, "%s", h);
        const TbSpecies* sp = find_species(g, species_name);
        if (!sp) {   /* a form's name (Unown-B) is its species' here */
            char base[64]; snprintf(base, sizeof base, "%s", species_name);
            char* dash = strrchr(base, '-');
            if (dash) { *dash = 0; sp = find_species(g, base); }
            if (!sp && (dash = strchr(base, '-'))) { *dash = 0; sp = find_species(g, base); }
        }
        if (!sp || !tb_valid_species(sp->id, gen)) {
            const int other = sp ? tb_species_generation(sp->id) : 0;
            if (other >= 4) PROB("%s: a Generation %d Pokémon, which only a Generation %d party can have.", species_name, other == 6 && sp->id <= 675 ? 5 : other, other);
            else PROB("%s: not a Pokémon this game has.", species_name);
            at = end; continue;
        }
        if (out->n >= TB_PARTY) { PROB("%s: a party has six Pokémon at most.", species_name); at = end; continue; }
        TbSet* s = &out->sets[out->n];
        tb_default_set(s, sp->id);
        char a[64], b[64];
        key_of(nickname, a, sizeof a); key_of(sp->name, b, sizeof b);
        if (nickname[0] && strcmp(a, b)) tb_nick_set(s, nickname);
        char gs[2]; const int ng = tb_genders(sp->gender, gs);
        for (int i = 0; i < ng; i++) if (gs[i] == gender) s->gender = gender;
        if (item_name) {
            const TbItem* it = find_item(g, item_name);
            if (it && tb_item_generation(it->id) > gen) PROB("%s: %s is a Generation %d item, which only a Generation %d party can hold.", sp->name, it->name, tb_item_generation(it->id), tb_item_generation(it->id));
            else if (it) s->item = (int16_t)it->id;
            else PROB("%s: no held item called %s.", sp->name, item_name);
        }
        int nm = 0, ivs_given = 0;
        const char* hidden_type = NULL;
        for (int li = first + 1; li < end; li++) {
            char* l = trim(lines[li]);
            if (*l == '-') {
                char* name = trim(l + 1);
                char k[64]; key_of(name, k, sizeof k);
                const TbMove* mv = NULL;
                if (!strncmp(k, "hiddenpower", 11)) {
                    mv = tb_move(d, gen, 237);
                    for (int t = 0; t < 16; t++) { char tk[16]; key_of(HP_TYPES[t], tk, sizeof tk); if (!strcmp(k + 11, tk)) hidden_type = HP_TYPES[t]; }
                } else mv = find_move(d, gen, 1, name);
                if (!mv) PROB("%s: no move called %s.", sp->name, name);
                else if (nm < 4) { int dup = 0; for (int i = 0; i < nm; i++) dup |= s->moves[i] == mv->id; if (!dup) s->moves[nm++] = (int16_t)mv->id; }
                continue;
            }
            size_t ll = strlen(l);
            if (ll > 7 && !strcasecmp(l + ll - 7, " Nature")) {
                l[ll - 7] = 0;
                int found = -1;
                for (int n = 0; n < 25; n++) if (!strcasecmp(trim(l), TB_NATURES[n])) found = n;
                if (found >= 0) s->nature = (int16_t)found; else PROB("%s: no nature called %s.", sp->name, trim(l));
                continue;
            }
            char* colon = strchr(l, ':');
            if (!colon) continue;
            *colon = 0;
            char label[32]; key_of(l, label, sizeof label);
            char* value = trim(colon + 1);
            if (!strcmp(label, "ability")) {
                char vk[64], ak[64]; key_of(value, vk, sizeof vk);
                int found = -1;
                for (int i = 0; i < sp->nab; i++) { key_of(sp->ab[i].name, ak, sizeof ak); if (!strcmp(ak, vk)) found = sp->ab[i].slot; }
                if (found >= 0) s->ability = (int16_t)found; else PROB("%s can't have %s in this game.", sp->name, value);
            } else if (!strcmp(label, "shiny")) s->shiny = value[0] == 'y' || value[0] == 'Y';
            else if (!strcmp(label, "happiness") || !strcmp(label, "friendship")) { const int v = atoi(value); s->friendship = (int16_t)(v >= 0 && v <= 255 ? v : 255); }
            else if (!strcmp(label, "evs") || !strcmp(label, "ivs")) {
                int16_t v[6];
                if (!strcmp(label, "evs")) memset(v, 0, sizeof v); else memcpy(v, s->ivs, sizeof v);
                char* parts[6]; const int np2 = split(value, parts, 6, '/');
                for (int i = 0; i < np2; i++) {
                    char stat[16]; int num;
                    if (sscanf(trim(parts[i]), "%d %15s", &num, stat) != 2) continue;
                    char sk[16]; key_of(stat, sk, sizeof sk);
                    for (int st = 0; st < 6; st++) { char tk[16]; key_of(TB_STATS[st], tk, sizeof tk); if (!strcmp(sk, tk)) v[st] = (int16_t)num; }
                }
                if (!strcmp(label, "evs")) { memcpy(s->evs, v, sizeof v); clean_evs(s->evs); }
                else { for (int i = 0; i < 6; i++) s->ivs[i] = (int16_t)(v[i] >= 0 && v[i] <= IV_MAX ? v[i] : IV_MAX); ivs_given = 1; }
            } else if (!strcmp(label, "ball") || !strcmp(label, "pokeball")) {
                char vk[64], bk[64]; key_of(value, vk, sizeof vk);
                for (int i = 0; i < d->nballs; i++) { key_of(d->balls[i].name, bk, sizeof bk); if (!strcmp(bk, vk) && d->balls[i].id <= BALLS) s->ball = (int16_t)d->balls[i].id; }
            }
        }
        if (hidden_type && !ivs_given) {   /* hiddenPowerIvs */
            int best = -1, best_power = -1, best_lowered = 7;
            for (int mask = 0; mask < 64; mask++) {
                int16_t iv[6]; int lowered = 0;
                for (int i = 0; i < 6; i++) { iv[i] = (int16_t)((mask >> i) & 1 ? 30 : 31); lowered += iv[i] < 31; }
                const char* t; int pw;
                tb_hidden_power(iv, &t, &pw);
                if (strcmp(t, hidden_type)) continue;
                if (best < 0 || pw > best_power || (pw == best_power && lowered < best_lowered)) { best = mask; best_power = pw; best_lowered = lowered; }
            }
            if (best >= 0) for (int i = 0; i < 6; i++) s->ivs[i] = (int16_t)((best >> i) & 1 ? 30 : 31);
        }
        tb_clean_set(s, gen);
        out->n++;
        at = end;
    }
#undef PROB
    free(all);
    return out->n;
}

char* tb_showdown_text(const TbData* d, const TbParty* p, int level)
{
    size_t cap = 4096, o = 0;
    char* t = malloc(cap);
    if (!t) return NULL;
    t[0] = 0;
#define PUT(...) do { int w_ = snprintf(t + o, cap - o, __VA_ARGS__); if (w_ > 0) o += (size_t)w_ < cap - o ? (size_t)w_ : cap - o - 1; } while (0)
    for (int i = 0; i < p->n; i++) {
        const TbSet* s = &p->sets[i];
        const TbSpecies* sp = tb_species(d, p->gen, s->species);
        char nick[64]; tb_nick_utf8(s, nick, sizeof nick);
        const char* name = sp ? sp->name : "?";
        if (i) PUT("\n");
        if (nick[0] && strcmp(nick, name)) PUT("%s (%s)", nick, name); else PUT("%s", name);
        char gs[2];
        if (s->gender && sp && tb_genders(sp->gender, gs) == 2) PUT(" (%c)", s->gender);
        if (s->item) { const TbItem* it = tb_item(d, p->gen, s->item); PUT(" @ %s", it ? it->name : ""); }
        PUT("\n");
        const TbAbility* ab = NULL;
        for (int a = 0; sp && a < sp->nab; a++) if (sp->ab[a].slot == s->ability) ab = &sp->ab[a];
        if (!ab && sp && sp->nab) ab = &sp->ab[0];
        if (ab) PUT("Ability: %s\n", ab->name);
        if (level) PUT("Level: %d\n", level);
        if (s->shiny) PUT("Shiny: Yes\n");
        if (s->friendship != 255) PUT("Happiness: %d\n", s->friendship);
        int any = 0;
        for (int k = 0; k < 6; k++) any |= s->evs[k] != 0;
        if (any) { PUT("EVs: "); int f = 1; for (int k = 0; k < 6; k++) if (s->evs[k]) { PUT("%s%d %s", f ? "" : " / ", s->evs[k], TB_STATS[k]); f = 0; } PUT("\n"); }
        PUT("%s Nature\n", TB_NATURES[s->nature]);
        any = 0;
        for (int k = 0; k < 6; k++) any |= s->ivs[k] != IV_MAX;
        if (any) { PUT("IVs: "); int f = 1; for (int k = 0; k < 6; k++) if (s->ivs[k] != IV_MAX) { PUT("%s%d %s", f ? "" : " / ", s->ivs[k], TB_STATS[k]); f = 0; } PUT("\n"); }
        for (int m = 0; m < 4; m++) {
            const TbMove* mv = s->moves[m] ? tb_move(d, p->gen, s->moves[m]) : NULL;
            if (!mv) continue;
            if (mv->id == 237) { const char* ty; int pw; tb_hidden_power(s->ivs, &ty, &pw); PUT("- Hidden Power [%s]\n", ty); }
            else PUT("- %s\n", showdown_name(mv->name));
        }
        if (o + 600 > cap) { char* m = realloc(t, cap *= 2); if (!m) break; t = m; }
    }
#undef PUT
    /* (no trailing newline after the last, as formatShowdown joins them) */
    while (o && t[o - 1] == '\n') t[--o] = 0;
    return t;
}

/* ---------------------------------------------------------------- the Story party (story-party.js) */
/* SHA-1 (Colosseum's card save is scrambled with it: gci-save.js unscramble) */
static void sha1(const uint8_t* m, size_t len, uint8_t out[20])
{
    uint32_t h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
#define ROL(x, k) (((x) << (k)) | ((x) >> (32 - (k))))
    const size_t total = ((len + 8) / 64 + 1) * 64;
    for (size_t at = 0; at < total; at += 64) {
        uint8_t b[64];
        for (int i = 0; i < 64; i++) {
            const size_t k = at + (size_t)i;
            b[i] = k < len ? m[k] : k == len ? 0x80 : 0;
        }
        if (at + 64 == total) for (int i = 0; i < 8; i++) b[56 + i] = (uint8_t)(((uint64_t)len * 8) >> (56 - 8 * i));
        uint32_t w[80];
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)b[4 * i] << 24 | (uint32_t)b[4 * i + 1] << 16 | (uint32_t)b[4 * i + 2] << 8 | b[4 * i + 3];
        for (int i = 16; i < 80; i++) w[i] = ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            const uint32_t f = i < 20 ? ((bb & c) | (~bb & d)) + 0x5a827999 : i < 40 ? (bb ^ c ^ d) + 0x6ed9eba1
                             : i < 60 ? ((bb & c) | (bb & d) | (c & d)) + 0x8f1bbcdc : (bb ^ c ^ d) + 0xca62c1d6;
            const uint32_t t = ROL(a, 5) + f + e + w[i];
            e = d; d = c; c = ROL(bb, 30); bb = a; a = t;
        }
        h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e;
    }
#undef ROL
    for (int i = 0; i < 20; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static unsigned be16(const uint8_t* p) { return (unsigned)p[0] << 8 | p[1]; }
static void put16(uint8_t* p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

/* form-rows.js: the forms with a row of their own, kept in a save as their base species and form ('F' 'V' form in the
 * Pokémon's variant bytes) and read back as their row. {row (Colosseum's numbers), national, form} */
static const int16_t FORMS[][3] = {
    {748, 386, 1}, {749, 386, 2}, {750, 386, 3}, {751, 413, 1}, {752, 413, 2}, {753, 479, 1}, {754, 479, 2}, {755, 479, 3},
    {756, 479, 4}, {757, 479, 5}, {758, 487, 1}, {759, 492, 1}, {760, 550, 1}, {761, 641, 1}, {762, 642, 1}, {763, 645, 1},
    {764, 646, 2}, {765, 646, 1}, {766, 678, 1}, {767, 710, 1}, {768, 710, 2}, {769, 710, 3}, {770, 711, 1}, {771, 711, 2},
    {772, 711, 3}, {773, 720, 1},
    {774, 19, 1}, {775, 20, 1}, {776, 26, 1}, {777, 27, 1}, {778, 28, 1}, {779, 37, 1}, {780, 38, 1}, {781, 50, 1}, {782, 51, 1},
    {783, 52, 1}, {784, 53, 1}, {785, 74, 1}, {786, 75, 1}, {787, 76, 1}, {788, 88, 1}, {789, 89, 1}, {790, 103, 1}, {791, 105, 1},
    {878, 745, 1}, {879, 745, 2}, {880, 744, 1}, {881, 741, 1}, {882, 741, 2}, {883, 741, 3}, {884, 800, 1}, {885, 800, 2},
    {886, 718, 1}, {887, 658, 1} };
static int game_of_national(int n) { return n <= 251 ? n : n <= 386 ? (n == 386 ? 410 : 0) : n >= 722 ? n + 70 : n + 26; }
/* toRow on a copy of the Pokémon's bytes (game xd: XD's numbers, its species 2 later from 413 on) */
static void to_row(uint8_t* p, int xd)
{
    const int at = xd ? 0xc1 : 0x135;
    if (p[at] != 0x46 || p[at + 1] != 0x56) return;
    const int variant = p[at + 2];
    int species = (int)be16(p);
    if (xd && species >= 415) species -= 2;
    int row = 0;
    for (size_t i = 0; i < sizeof FORMS / sizeof *FORMS && (variant & 0x7f); i++)
        if (game_of_national(FORMS[i][1]) == species && FORMS[i][2] == (variant & 0x7f)) { row = FORMS[i][0]; break; }
    if (!row) return;
    put16(p, (unsigned)(xd && row >= 413 ? row + 2 : row));
    if (variant & 0x80) p[at + 2] = 0x80;
    else memset(p + at, 0, 3);
}

static uint8_t* read_whole(const char* path, size_t* n)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t* d = NULL;
    if (!fseek(f, 0, SEEK_END)) {
        const long len = ftell(f);
        if (len > 0 && len < (16 << 20) && !fseek(f, 0, SEEK_SET) && (d = malloc((size_t)len)) && fread(d, 1, (size_t)len, f) != (size_t)len) { free(d); d = NULL; }
        if (d) *n = (size_t)len;
    }
    fclose(f);
    return d;
}

/* gci-save.js: three copies of Colosseum's save, each scrambled with SHA-1 */
enum { CSLOT_START = 0x6000, CSLOT_SIZE = 0x1e000, CSLOTS = 3, SCRAMBLED_START = 0x18, HASHED = 0x1dfd8, HASH = 0x1dfec };
static int unscramble(const uint8_t* slot, uint8_t* plain)
{
    memcpy(plain, slot, CSLOT_SIZE);
    memset(plain + 0x0c, 0, 4);
    uint8_t key[20], next[20], hash[20];
    for (int i = 0; i < 20; i++) key[i] = slot[HASH + i] ^ 0xff;
    for (int at = SCRAMBLED_START; at < HASHED; at += 20) {
        sha1(slot + at, 20, next);
        for (int i = 0; i < 20; i++) plain[at + i] ^= key[i];
        memcpy(key, next, 20);
    }
    sha1(plain, HASHED, hash);
    return !memcmp(hash, slot + HASH, 20);
}

/* xd-save.js: two copies of XD's save, each enciphered with keys stepped every 4 halfwords, and four sums */
enum { XSLOT_A = 0x6000, XSLOT_B = 0x2e000, XSLOT_SIZE = 0x28000, XPACK = 8, XPACK_SIZE = 0x27fd0, XSUM_HALVES = 0x4ffa, XBODY = 0xa0 };
static void xd_step(unsigned k[4])
{
    unsigned v[4];
    static const unsigned add[4] = { 0x43, 0x29, 0x17, 0x13 };
    for (int j = 0; j < 4; j++) v[j] = (k[j] + add[j]) & 0xffff;
    k[0] = (v[0] & 0xf) | ((v[1] << 4) & 0xf0) | ((v[2] << 8) & 0xf00) | ((v[3] << 12) & 0xf000);
    k[1] = ((v[0] >> 4) & 0xf) | (v[1] & 0xf0) | ((v[2] << 4) & 0xf00) | ((v[3] << 8) & 0xf000);
    k[2] = ((v[0] & 0xf00) >> 8) | ((v[1] & 0xf00) >> 4) | (v[2] & 0xf00) | ((v[3] << 4) & 0xf000);
    k[3] = ((v[0] & 0xf000) >> 12) | ((v[1] & 0xf000) >> 8) | ((v[2] & 0xf000) >> 4) | (v[3] & 0xf000);
}
static int xd_decipher(const uint8_t* pack, uint8_t* plain)
{
    memcpy(plain, pack, XPACK_SIZE);
    unsigned keys[4];
    for (int j = 0; j < 4; j++) keys[j] = be16(plain + j * 2);
    for (int i = 4; i < XPACK_SIZE / 2; i += 4) {
        for (int j = 0; j < 4; j++) put16(plain + (i + j) * 2, (be16(plain + (i + j) * 2) - keys[j]) & 0xffff);
        xd_step(keys);
    }
    static const int stored_at[4] = { 10, 8, 6, 4 };
    for (int part = 0; part < 4; part++) {
        uint32_t sum = 0;
        for (int i = part * XSUM_HALVES; i < (part + 1) * XSUM_HALVES; i++) if (i < 4 || i >= 12) sum += be16(plain + i * 2);
        const uint32_t stored = be16(plain + stored_at[part] * 2) | (uint32_t)be16(plain + (stored_at[part] + 1) * 2) << 16;
        if (sum != stored) return 0;
    }
    return 1;
}
static uint32_t xd_section(const uint8_t* plain, int at) { return XBODY + ((uint32_t)be16(plain + at + 2) << 16 | be16(plain + at)); }

/* story-party.js: whether a Pokémon of a Pokémon pack's own (the other player's game wouldn't have it) */
static int pack_species(int id) { return (id >= 252 && id <= 276) || id >= 1100; }

/* one member that can battle, from its values (Colosseum's numbers) */
static void story_add(TbStory* s, int species, uint32_t rnd, uint32_t trainer, int ball, int ability, int item, int friendship,
                      const int moves[4][2], const int ivs[6], const int evs[6], const uint16_t* nick, int nnick, int level, int variant)
{
    const int k = s->n++;
    TbSet* t = &s->sets[k];
    memset(t, 0, sizeof *t);
    t->species = (int16_t)species; t->item = (int16_t)item; t->ability = (int16_t)ability; t->nature = (int16_t)(rnd % 25);
    t->friendship = (int16_t)friendship; t->ball = (int16_t)ball;
    t->shiny = (((trainer >> 16) ^ (trainer & 0xffff) ^ (rnd >> 16) ^ (rnd & 0xffff)) < 8);
    for (int m = 0; m < 4; m++) t->moves[m] = (int16_t)moves[m][0];
    for (int v = 0; v < 6; v++) { t->ivs[v] = (int16_t)ivs[v]; t->evs[v] = (int16_t)(evs[v] > 252 ? 252 : evs[v]); }
    for (int c = 0; c < nnick && c < TB_NICK; c++) t->nick[t->nnick++] = nick[c];
    s->level[k] = level;
    s->variant[k] = variant;
    /* wireMember: the room's numbers, each EV at most 252 (X and Y's most), the nickname in hex */
    long long* w = s->num[k];
    w[0] = species; w[1] = rnd; w[2] = trainer; w[3] = ball; w[4] = ability; w[5] = item; w[6] = friendship;
    for (int m = 0; m < 4; m++) { w[7 + 2 * m] = moves[m][0]; w[8 + 2 * m] = moves[m][1]; }
    for (int v = 0; v < 6; v++) { w[15 + v] = ivs[v]; w[21 + v] = evs[v] > 252 ? 252 : evs[v]; }
    char* o = s->wire[k];
    const size_t on = sizeof s->wire[k];
    size_t at = (size_t)snprintf(o, on, "[");
    for (int i = 0; i < TB_WIRE_NUMBERS; i++) at += (size_t)snprintf(o + at, on - at, "%lld,", w[i]);
    at += (size_t)snprintf(o + at, on - at, "\"%s", nnick ? "" : "-");
    for (int c = 0; c < nnick; c++) at += (size_t)snprintf(o + at, on - at, "%04x", nick[c]);
    snprintf(o + at, on - at, "\"]");
}

static int read_colosseum(const uint8_t* data, size_t len, TbStory* s, char* why, size_t why_n)
{
    if (len != 0x60000) { snprintf(why, why_n, "it isn't the size the game writes"); return -1; }
    int order[CSLOTS], n = 0;
    for (int i = 0; i < CSLOTS; i++) {   /* (newestPlain: every header must hold, then the newest copy whose hash holds) */
        const uint8_t* slot = data + CSLOT_START + i * CSLOT_SIZE;
        uint32_t sum = 0;
        for (int w = 0; w < 8; w++) sum += be32(slot + 4 * w);
        if (sum || slot[0] != 1 || slot[1] != 1) { snprintf(why, why_n, "the game would not open it"); return -1; }
        if ((int32_t)be32(slot + 4) > 0) order[n++] = i;
    }
    if (!n) return 0;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && (int32_t)be32(data + CSLOT_START + order[j] * CSLOT_SIZE + 4) > (int32_t)be32(data + CSLOT_START + order[j - 1] * CSLOT_SIZE + 4); j--) {
            const int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
        }
    uint8_t* plain = malloc(CSLOT_SIZE);
    if (!plain) { snprintf(why, why_n, "out of memory"); return -1; }
    int found = 0;
    for (int i = 0; i < n && !found; i++) found = unscramble(data + CSLOT_START + order[i] * CSLOT_SIZE, plain);
    if (!found) { free(plain); snprintf(why, why_n, "none of its three copies can be read"); return -1; }
    for (int i = 0; i < TB_PARTY; i++) {   /* readMember (the decomp's PokemonBios) */
        uint8_t p[0x138];
        memcpy(p, plain + 0xa8 + i * 0x138, sizeof p);
        if (!be16(p)) continue;
        to_row(p, 0);
        if (p[0xcb]) continue;
        if (be16(p + 0xd8) && (int32_t)be32(p + 0xdc) >= 0) { s->left_out++; continue; }
        const int species = (int)be16(p);
        if (pack_species(species)) { s->packs_left_out++; continue; }
        int moves[4][2], ivs[6], evs[6];
        uint16_t nick[TB_NICK]; int nn = 0;
        for (int m = 0; m < 4; m++) { moves[m][0] = (int)be16(p + 0x78 + 4 * m); moves[m][1] = p[0x78 + 4 * m + 3]; }
        for (int v = 0; v < 6; v++) { ivs[v] = (int)be16(p + 0xa4 + 2 * v); evs[v] = (int)be16(p + 0x98 + 2 * v); }
        while (nn < TB_NICK && be16(p + 0x2e + 2 * nn)) { nick[nn] = (uint16_t)be16(p + 0x2e + 2 * nn); nn++; }
        story_add(s, species, be32(p + 0x04), be32(p + 0x14), p[0x0f], p[0xcc], (int)be16(p + 0x88), (int)be16(p + 0xb0), moves, ivs, evs,
                  nick, nn, p[0x60], p[0x135] == 0x46 && p[0x136] == 0x56 ? p[0x137] : -1);
    }
    free(plain);
    return 1;
}

static int read_xd(const uint8_t* data, size_t len, TbStory* s, char* why, size_t why_n)
{
    uint8_t* plain = malloc(XPACK_SIZE), *best = malloc(XPACK_SIZE);
    if (!plain || !best) { free(plain); free(best); snprintf(why, why_n, "out of memory"); return -1; }
    int found = 0; int32_t count = 0;
    static const uint32_t slots[2] = { XSLOT_A, XSLOT_B };
    for (int i = 0; i < 2; i++) {   /* newestPack: the newest copy whose sums hold */
        const uint32_t at = slots[i];
        if (len < at + XSLOT_SIZE || data[at] != 1 || data[at + 1] != 1 || data[at + 2] != 1) continue;
        const int32_t c = (int32_t)be32(data + at + 4);
        if (found && c <= count) continue;
        if (xd_decipher(data + at + XPACK, plain)) { memcpy(best, plain, XPACK_SIZE); count = c; found = 1; }
    }
    free(plain);
    if (!found) {
        int written = 0;
        for (size_t i = 0x6000; i < len && !written; i++) written = data[i] != 0;
        free(best);
        if (written) { snprintf(why, why_n, "neither of its two copies can be read"); return -1; }
        return 0;
    }
    const uint32_t hero = xd_section(best, 0x3c), dark = xd_section(best, 0x54);
    for (int i = 0; i < TB_PARTY; i++) {   /* xd-save.js readPokemon, story-party.js readXdParty */
        const uint32_t at = hero + 0x30 + (uint32_t)i * 0xc4;
        if (at + 0xc4 > XPACK_SIZE || !be16(best + at)) continue;
        uint8_t p[0xc4];
        memcpy(p, best + at, sizeof p);
        const unsigned shadow_id = be16(p + 0xba);
        const uint32_t record = dark + shadow_id * 0x48;
        const int purified = shadow_id < 128 && record < XPACK_SIZE && (best[record] >> 5) == 4;
        to_row(p, 1);
        if (p[0x1d] & 0x80) continue;
        if (shadow_id && !purified) { s->left_out++; continue; }
        int species = (int)be16(p);   /* in Colosseum's numbers (trade-convert.js speciesToColosseum) */
        species = species == 413 ? 464 : species == 414 ? 472 : species >= 415 && species <= 889 ? species - 2 : species;
        if (pack_species(species)) { s->packs_left_out++; continue; }
        int moves[4][2], ivs[6], evs[6];
        for (int m = 0; m < 4; m++) {   /* xdMove: a Shadow move is none, later ones 17 back */
            int mv = (int)be16(p + 0x80 + 4 * m);
            mv = mv >= 355 && mv <= 374 ? 0 : mv > 374 ? mv - 17 : mv;
            moves[m][0] = mv; moves[m][1] = mv ? p[0x80 + 4 * m + 3] : 0;
        }
        for (int v = 0; v < 6; v++) { ivs[v] = p[0xa8 + v]; evs[v] = (int)be16(p + 0x9c + 2 * v); }
        int item = (int)be16(p + 0x02);   /* xdItem: XD's key items are none, Diamond and Pearl's 0x2e back */
        item = item < 0x224 ? item : item >= 0x252 ? item - 0x2e : 0;
        uint16_t nick[TB_NICK]; int nn = 0;
        while (nn < TB_NICK && be16(p + 0x4e + 2 * nn)) { nick[nn] = (uint16_t)be16(p + 0x4e + 2 * nn); nn++; }
        story_add(s, species, be32(p + 0x28), be32(p + 0x24), p[0x0f], (p[0x1d] & 0x40) ? 1 : 0, item, (int)be16(p + 0x06), moves, ivs, evs,
                  nick, nn, p[0x11], p[0xc1] == 0x46 && p[0xc2] == 0x56 ? p[0xc3] : -1);
    }
    free(best);
    return 1;
}

int tb_story_read(const char* dat_path, int xd, TbStory* s, char* why, size_t why_n)
{
    memset(s, 0, sizeof *s);
    size_t len = 0;
    uint8_t* data = read_whole(dat_path, &len);
    if (!data) return 0;
    const int r = xd ? read_xd(data, len, s, why, why_n) : read_colosseum(data, len, s, why, why_n);
    free(data);
    return r;
}

/* crossplay.js: what both games make alike (host/crossplay.c) */
static const int16_t CROSS_ITEMS[][2] = { {1, 51}, {63, 71}, {73, 81}, {83, 86}, {93, 98}, {103, 104}, {106, 111}, {133, 174}, {179, 225}, {254, 258} };
static const int16_t SECOND_ABILITY[] = {
  19, 20, 23, 24, 50, 51, 54, 55, 58, 59, 60, 61, 62, 63, 64, 65, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84,
  85, 88, 89, 95, 98, 99, 100, 101, 104, 105, 108, 111, 112, 113, 118, 119, 120, 121, 131, 138, 139, 140, 141, 142,
  143, 161, 162, 163, 164, 165, 166, 167, 168, 170, 171, 175, 176, 177, 178, 183, 184, 185, 186, 190, 193, 194, 195,
  199, 203, 206, 207, 208, 209, 210, 211, 214, 215, 218, 219, 222, 225, 226, 227, 228, 229, 242, 295, 296, 297, 298,
  299, 300, 313, 314, 320, 326, 327, 332, 333, 334, 335, 336, 337, 338, 350, 351, 352, 355, 363, 367, 368, 381, 382,
  383, 384, 386, 392, 393, 394 };
static int cross_letter(int c) { return (c >= 0x20 && c <= 0x7e) || (c >= 0xa0 && c <= 0x17f) || c == 0x2640 || c == 0x2642 || (c >= 0x3041 && c <= 0x30fe); }
static int species_has_slot(const TbData* d, int g, int species, int slot)
{
    const TbSpecies* sp = tb_species(d, g, species);
    for (int a = 0; sp && a < sp->nab; a++) if (sp->ab[a].slot == slot) return 1;
    return 0;
}

/* memberProblems' first reason, or 0 when it can go as it is */
static int cross_problem(const TbData* d, const TbRules* r, const TbStory* s, int k, char* out, size_t n)
{
    const long long* w = s->num[k];
    const int species = (int)w[0];
    /* the options: crossLater's under later battle rules, none under Colosseum's (main.js battleParty) */
    const int later = r->rules >= 4, gen6 = r->rules >= 6, gen7 = r->rules >= 7, fairy = later && r->fairy;
    const int g6items = later && gen6_items_on(r), megas = later && mega_on(r), zs = later && z_on(r), g7items = later && gen7_items_on(r),
              hiddens = later && hidden_on(r), g = gen7 ? 7 : gen6 ? 6 : 4;
    const TbSpecies* sp = tb_species(d, 7, species);
    if (!sp) sp = tb_species(d, 3, species);
    char name[48];
    if (sp) snprintf(name, sizeof name, "%s", sp->name); else snprintf(name, sizeof name, "Pokémon #%d", species);
#define MOVE_NAME(id) (tb_move(d, 7, id) ? tb_move(d, 7, id)->name : tb_move(d, 3, id) ? tb_move(d, 3, id)->name : "a move")
    const int base = (species >= 1 && species <= 251) || (species >= 277 && species <= 411);
    if (!base && !(later && laterSpecies(species)) && !(gen6 && gen6Species(species)) && !(gen7 && gen7Species(species))) {
        snprintf(out, n, "%s isn't a Pokémon both games have.", name); return 1;
    }
    int seen[4], nseen = 0;
    for (int m = 0; m < 4; m++) {
        const int mv = (int)w[7 + 2 * m];
        if (!mv) continue;
        const int ok_later = (later && laterMove(mv)) || (gen6 && mv >= 471 && mv <= 624) || (gen7 && gen7Move(mv)) || (fairy && fairy_move(mv));
        if (mv >= 355 && mv <= 374 && !ok_later) { snprintf(out, n, "%s knows a Shadow move (%s): rooms for both games have none.", name, MOVE_NAME(mv)); return 1; }
        if (!(mv >= 1 && mv <= 354) && !ok_later) { snprintf(out, n, "%s knows %s, which the other game doesn't have.", name, MOVE_NAME(mv)); return 1; }
        for (int q = 0; q < nseen; q++) if (seen[q] == mv) { snprintf(out, n, "%s knows %s twice.", name, MOVE_NAME(mv)); return 1; }
        seen[nseen++] = mv;
    }
#undef MOVE_NAME
    const int item = (int)w[5];
    int item_ok = !item;
    for (size_t i = 0; i < sizeof CROSS_ITEMS / sizeof *CROSS_ITEMS && !item_ok; i++) item_ok = item >= CROSS_ITEMS[i][0] && item <= CROSS_ITEMS[i][1];
    item_ok = item_ok || (later && (item == 175 || (item >= 0x224 && item <= 0x289))) || ((gen6 || g6items) && gen6Item(item))
           || (megas && item >= 0x2a5 && item <= 0x2d5) || (zs && item >= 0x2d6 && item <= 0x2eb) || (zs && item >= 0x2ec && item <= 0x2f7)
           || (g7items && item >= 0x2f8 && item <= 0x30f);
    if (!item_ok) {
        const TbItem* it = tb_item(d, 7, item);
        snprintf(out, n, "%s holds %s, which the other game doesn't have as a held item.", name, it ? it->name : "an item"); return 1;
    }
    const int ability = (int)w[4];
    int second = 0;
    if (later) second = species_has_slot(d, g, species, 1);
    else for (size_t i = 0; i < sizeof SECOND_ABILITY / sizeof *SECOND_ABILITY; i++) second |= SECOND_ABILITY[i] == species;
    const int hidden = hiddens && species_has_slot(d, g, species, 2);
    if (ability && !(ability == 1 && second) && !(ability == 2 && hidden)) {
        snprintf(out, n, ability == 2 ? "%s doesn't have that hidden ability in this room." : "%s has a second ability its species doesn't have.", name); return 1;
    }
    if (!(w[3] >= 1 && w[3] <= 12)) { snprintf(out, n, "%s is in a ball the other game doesn't have.", name); return 1; }
    long long total = 0; int ev_bad = 0, iv_bad = 0, ups_bad = 0;
    for (int v = 0; v < 6; v++) { total += w[21 + v]; ev_bad |= w[21 + v] < 0 || w[21 + v] > 255; iv_bad |= w[15 + v] < 0 || w[15 + v] > 31; }
    if (ev_bad || total > 510) { snprintf(out, n, "%s has more EVs than a Pokémon can have (255 in a stat, 510 in all).", name); return 1; }
    if (iv_bad) { snprintf(out, n, "%s has an IV above 31.", name); return 1; }
    for (int m = 0; m < 4; m++) ups_bad |= w[8 + 2 * m] < 0 || w[8 + 2 * m] > 3;
    if (ups_bad) { snprintf(out, n, "%s has more than 3 PP Ups on a move.", name); return 1; }
    if (w[6] < 0 || w[6] > 255) { snprintf(out, n, "%s's friendship is more than 255.", name); return 1; }
    for (int c = 0; c < s->sets[k].nnick; c++) if (!cross_letter(s->sets[k].nick[c])) { snprintf(out, n, "%s's nickname has a letter the games can't show.", name); return 1; }
    return 0;
}

int tb_story_cross(const TbData* d, const TbRules* r, const TbStory* s, int keep[TB_PARTY], char why[][160], int max, int* nwhy)
{
    int kept = 0;
    *nwhy = 0;
    for (int k = 0; k < s->n; k++) {
        char line[160];
        keep[k] = !cross_problem(d, r, s, k, line, sizeof line);
        if (keep[k]) kept++;
        else if (*nwhy < max) snprintf(why[(*nwhy)++], 160, "%s", line);
    }
    return kept;
}
