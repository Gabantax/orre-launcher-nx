/* Online battles' parties and rooms (teambuild.h): src/team-sets.js, src/parties.js and src/formats.js in C. */
#include "teambuild.h"
#ifdef __SWITCH__
#include "launcher_text.h"   /* (LNC_GAME_*: what the pinned game can do, gen.js) */
#else                        /* (the PC tests: everything on) */
#define LNC_GAME_BALLS 16
#define LNC_GAME_PICKTIME 1
#define LNC_GAME_MOVECOMBOS 1
#endif
#include "bytes.h"
#include "fsutil.h"
#include "gamenums.h"
#include "launcher_tables.h"   /* the PC launcher's lists, made by gen.js (tables.js): RESTRICTED, MECH, FORMS, GROWTH_NAMES, G3_ORDERS, GBA_*... */
#include <dirent.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* (problem lines and names are cut at their buffers: a long one shows cut short) */
#pragma GCC diagnostic ignored "-Wformat-truncation"

/* ------------------------------------------------------------------ the data (battle/data.txt, team-data.js) */
int tb_gen_index(int g) { return g == 3 ? TB_G3 : g == 4 ? TB_G4 : g == 6 ? TB_G6 : g == 7 ? TB_G7 : -1; }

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
    d->text = fs_read_all(path, NULL);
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
            s->growth = -1;
            for (int k = 0; n >= 10 && k < 6; k++) if (!strcmp(w[9], GROWTH_NAMES[k])) s->growth = k;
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
        } else if (!strcmp(w[0], "B") && n >= 3 && d->nballs < 16 && atoi(w[1]) <= LNC_GAME_BALLS) {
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
const TbSpecies* tb_species_any(const TbData* d, int id) { const TbSpecies* s = tb_species(d, 7, id); return s ? s : tb_species(d, 3, id); }
const TbMove* tb_move_any(const TbData* d, int id) { const TbMove* m = tb_move(d, 7, id); return m ? m : tb_move(d, 3, id); }
const TbItem* tb_item_any(const TbData* d, int id) { const TbItem* i = tb_item(d, 7, id); return i ? i : tb_item(d, 3, id); }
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
#define BALLS LNC_GAME_BALLS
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
const char* tb_hp_type_name(int i) { return i >= 0 && i < 16 ? HP_TYPES[i] : ""; }
void tb_hidden_power_fixed(const int16_t ivs[6], int fixed_power, const char** type, int* power)
{
    static const int ORDER[6] = {0, 1, 2, 5, 3, 4};
    int t = 0, p = 0;
    for (int bit = 0; bit < 6; bit++) { t += (ivs[ORDER[bit]] & 1) << bit; p += ((ivs[ORDER[bit]] >> 1) & 1) << bit; }
    *type = HP_TYPES[t * 15 / 63];
    *power = fixed_power ? 60 : p * 40 / 63 + 30;
}
void tb_hidden_power(const int16_t ivs[6], const char** type, int* power) { tb_hidden_power_fixed(ivs, 0, type, power); }

/* team-sets.js hiddenPowerPatterns: every 30/31 spread that gives `type`, the ones with the fewest 30s first (a stable sort, so
 * ties stay in mask order) */
int tb_hp_patterns(const char* type, int16_t out[TB_HP_MAX][6])
{
    int n = 0, lowered[64];
    for (int mask = 0; mask < 64; mask++) {
        int16_t iv[6]; int low = 0;
        for (int i = 0; i < 6; i++) { iv[i] = (int16_t)((mask >> i) & 1 ? 30 : 31); low += iv[i] < 31; }
        const char* t; int pw;
        tb_hidden_power(iv, &t, &pw);
        if (strcmp(t, type)) continue;
        int at = n;
        while (at > 0 && lowered[at - 1] > low) { memcpy(out[at], out[at - 1], sizeof out[0]); lowered[at] = lowered[at - 1]; at--; }
        memcpy(out[at], iv, sizeof iv);
        lowered[at] = low;
        n++;
    }
    return n;
}

const char* const TB_HP_GROUPS[TB_HP_GROUP_N] = {"Max all", "Min Attack", "Min Speed", "Min Attack and Speed"};
/* team-sets.js hiddenPowerSpreads: the spreads of group `group` for `type`; -1 when the group is unknown */
int tb_hp_spreads(const char* type, int fixed_power, int group, int16_t out[TB_HP_MAX][6])
{
    const int n = tb_hp_patterns(type, out);
    if (group < 0 || group >= TB_HP_GROUP_N) return -1;
    const int lower[4] = {0, 1 << 1, 1 << 5, (1 << 1) | (1 << 5)};
    for (int k = 0; k < n; k++)
        for (int i = 0; i < 6; i++) if (lower[group] >> i & 1) out[k][i] = (int16_t)((fixed_power ? 0 : 2) + (out[k][i] & 1));
    return n;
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
const int TB_PICK_TIMES[8] = {0, 30, 45, 60, 90, 120, 180, 300};   /* formats.js PICK_TIMES */

void tb_format_base(int format, TbRules* r)
{
    memset(r, 0, sizeof *r);
    r->format = format; r->level = 50; r->size = 6; r->pool = TBP_ANY; r->soul_dew = 1; r->rules = 3; r->pick = TB_PICK_SECONDS;
    if (format == TBF_ORRE) { r->level = 100; r->dbl = 1; r->size = 4; r->preview = 1; r->pool = TBP_RESTRICTED; r->soul_dew = 0;
        r->species_clause = r->item_clause = 1; r->sleep = TBS_STADIUM; r->freeze = r->self_ko = r->last_mon = r->legal = 1; r->turn = 60; r->battle = 20; }
    else if (format == TBF_HOENN) { r->level = 100; r->size = 3; r->preview = 1; r->pool = TBP_RESTRICTED; r->soul_dew = 0;
        r->species_clause = r->item_clause = 1; r->sleep = TBS_STADIUM; r->freeze = r->self_ko = r->last_mon = r->legal = 1; r->turn = 60; r->battle = 20; }
    else if (format == TBF_GEN3OU) { r->level = 100; r->pool = TBP_OU; r->species_clause = 1; r->sleep = TBS_SMOGON;
        r->freeze = r->hide_hp = r->ohko = r->evasion = r->smogon_bans = r->legal = 1; r->turn = 60; r->battle = 30; }
}

static int timer_ok(int v, int lo, int hi) { return v == 0 || (v >= lo && v <= hi); }
/* ---- mechanics (MECH in launcher_tables.h, from src/mechanics.js MECHANICS in its order: a bit of the game's features (-1: none, the
 * launcher's own), the generation whose rules have it, whether the game's engine plays it (rules of generation 4 or later)) */
enum { MECH_N = sizeof MECH / sizeof MECH[0], M_GEN6TYPES = 2, M_GEN6STATS = 3, M_ITEMS = 16, M_HIDDEN = 17, M_MEGA = 18, M_ZMOVES = 19, M_GEN7STATS = 20, M_GEN7ITEMS = 26 };

/* mechanics.js choose: the rules' preset (generation 4 and later), the changes on top, Gen 6 types as `fairy` says */
_Static_assert(MECH_N == 28 && sizeof "x" == 2, "mechanics.js lists 28");
static unsigned mech_chosen(const TbRules* r, int with_changes)
{
    unsigned on = 0;
    for (int i = 0; i < MECH_N; i++) if (MECH[i].gen <= r->rules && r->rules >= 4) on |= 1u << i;
    if (with_changes) on = (on | r->mech_on) & ~r->mech_off;
    if (with_changes) on = r->fairy ? on | 1u << M_GEN6TYPES : on & ~(1u << M_GEN6TYPES);
    for (int i = 0; i < MECH_N; i++) if (MECH[i].engine && r->rules < 4) on &= ~(1u << i);
    return on;
}
static void mech_of(unsigned on, TbMech* m)
{
    m->features = 0;
    for (int i = 0; i < MECH_N; i++) if (on >> i & 1 && MECH[i].bit >= 0) m->features |= 1u << MECH[i].bit;
    m->stats = on >> M_GEN7STATS & 1 ? 7 : on >> M_GEN6STATS & 1 ? 6 : 0;
    m->hidden = on >> M_HIDDEN & 1;
    m->fairy = on >> M_GEN6TYPES & 1;
}
int tb_mech(const TbRules* r, TbMech* now, TbMech* preset)
{
    TbMech a, b;
    mech_of(mech_chosen(r, 1), &a);
    mech_of(mech_chosen(r, 0), &b);
    if (now) *now = a;
    if (preset) *preset = b;
    return a.features != b.features || a.stats != b.stats || a.hidden != b.hidden || a.fairy != b.fairy;
}
/* formats.js mechanicsText: ", "-less pieces, " · " apart; the room's changes by their names */
static size_t mech_text(const TbRules* r, char* out, size_t n, const char* sep, int first)
{
    size_t o = 0;
    for (int i = 0; i < MECH_N; i++) if (i != M_GEN6TYPES && ((r->mech_on | r->mech_off) >> i & 1) && o < n)
        o += (size_t)snprintf(out + o, n - o, "%s%s%s", first && !o ? "" : sep, r->mech_on >> i & 1 ? "" : "no ", MECH[i].name);
    return o;
}

void tb_rules_normalize(TbRules* r)
{
    TbRules base;
    if (r->format < 0 || r->format >= TBF_N) r->format = TBF_CASUAL;
    tb_format_base(r->format, &base);
    if (r->level != 50 && r->level != 100) r->level = base.level;
    if (r->format == TBF_CASUAL) {
        const int keep_level = r->level, size = r->size == 3 || r->size == 6 ? r->size : base.size;
        const int turn = r->turn, battle = r->battle, pick = r->pick, rules = r->rules, fairy = r->fairy, stage = r->stage;
        const unsigned mech_on = r->mech_on, mech_off = r->mech_off;
        *r = base; r->mech_on = mech_on; r->mech_off = mech_off; r->level = keep_level; r->size = size; r->turn = turn; r->battle = battle; r->pick = pick; r->rules = rules; r->fairy = fairy; r->stage = stage;
    } else {
        r->dbl = r->dbl ? 1 : 0;
        const int ok = r->dbl ? (r->size == 4 || r->size == 6) : (r->size == 3 || r->size == 6);
        if (!ok) r->size = (r->dbl ? (base.size == 4 || base.size == 6) : (base.size == 3 || base.size == 6)) ? base.size : r->dbl ? 4 : 3;
        if (r->pool < 0 || r->pool > TBP_OU) r->pool = base.pool;
        if (r->sleep < 0 || r->sleep > TBS_SMOGON) r->sleep = base.sleep;
    }
    if (!timer_ok(r->turn, 10, 99)) r->turn = base.turn;
    if (!timer_ok(r->battle, 1, 99)) r->battle = base.battle;
    if (!LNC_GAME_PICKTIME || !timer_ok(r->pick, 10, 600)) r->pick = base.pick;   /* (an older game always gives 90 s) */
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
                    "\"ohko\":%s,\"evasion\":%s,\"smogonBans\":%s,\"legal\":%s,\"turnTime\":%d,\"battleTime\":%d,\"pickTime\":%d,\"battleRules\":%d,"
                    "\"fairy\":%s,\"stage\":%d}",
                    TB_FORMAT_IDS[r->format], r->level, r->dbl ? "double" : "single", r->size, B(r->preview), POOL[r->pool], B(r->soul_dew),
                    B(r->species_clause), B(r->item_clause), SLEEP[r->sleep], B(r->freeze), B(r->self_ko), B(r->last_mon), B(r->hide_hp),
                    B(r->ohko), B(r->evasion), B(r->smogon_bans), B(r->legal), r->turn, r->battle, r->pick, r->rules, B(r->fairy), r->stage);
#undef B
}

int tb_rules_line(const TbRules* r, char* out, size_t n)
{
    if (!(r->preview || r->dbl || r->sleep || r->freeze || r->self_ko || r->last_mon || r->hide_hp || r->turn || r->battle)) { if (n) out[0] = 0; return 0; }
    const int o = snprintf(out, n, "rules double=%d sleep=%d freeze=%d selfko=%d lastmon=%d hp=%d turn=%d battle=%d", r->dbl, r->sleep, r->freeze,
                           r->self_ko, r->last_mon, r->hide_hp, r->turn, r->battle);
    /* with team preview, the seconds to choose (0: no limit; a game from before it gives 90) */
    if (r->preview && o > 0 && (size_t)o < n) snprintf(out + o, n - (size_t)o, " picktime=%d", r->pick);
    return 1;
}

int tb_to_win(int best_of) { return (best_of == 3 || best_of == 5 ? best_of : 1) / 2 + 1; }

static const char* const POOL_TEXT[4] = {"all Pokémon allowed", "no box legendaries or mythical Pokémon", "no legendary or mythical Pokémon", "no Ubers"};
static const char* const SLEEP_TEXT[3] = {"no sleep clause", "sleep clause", "sleep clause (Smogon's: Rest doesn't count)"};
static const char* const RULES_NAMES[8] = {0, 0, 0, 0, "Diamond and Pearl battle rules", 0, "X and Y battle rules", "Sun and Moon battle rules"};

/* one setting as the room list says it (DESCRIBE), by its place in SETTINGS */
enum { K_LEVEL, K_BATTLE, K_SIZE, K_PREVIEW, K_POOL, K_SOULDEW, K_SPECIES, K_ITEM, K_SLEEP, K_FREEZE, K_SELFKO, K_LASTMON, K_HIDEHP,
       K_OHKO, K_EVASION, K_SMOGON, K_LEGAL, K_TURN, K_BTIME, K_PICK, K_N };
static int setting(const TbRules* r, int k)
{
    const int v[K_N] = {r->level, r->dbl, r->size, r->preview, r->pool, r->soul_dew, r->species_clause, r->item_clause, r->sleep,
                        r->freeze, r->self_ko, r->last_mon, r->hide_hp, r->ohko, r->evasion, r->smogon_bans, r->legal, r->turn, r->battle, r->pick};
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
    case K_PICK: if (v) snprintf(out, n, "%d seconds to choose", v); else snprintf(out, n, "no time limit to choose"); break;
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
    if (o < n) o += mech_text(r, out + o, n - o, " · ", 0);
    if (o < n && r->fairy != (r->rules >= 6)) snprintf(out + o, n - o, " · %s", r->fairy ? "Gen 6 types" : "no Gen 6 types");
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
    else if (!strcmp(key, "pickTime")) r->pick = v;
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
        "freeze", "selfKO", "lastMon", "hideHp", "ohko", "evasion", "smogonBans", "legal", "turnTime", "battleTime", "pickTime"};
    char v[32];
    int format = TBF_CASUAL;
    if (json_value(json, "format", v, sizeof v) && format_of(v) >= 0) format = format_of(v);
    tb_format_base(format, r);   /* (what the JSON leaves out is the format's: formats.js normalize) */
    for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++) if (json_value(json, KEYS[i], v, sizeof v)) custom_set(r, KEYS[i], v);
    r->rules = json_value(json, "battleRules", v, sizeof v) ? atoi(v) : 3;
    r->fairy = json_value(json, "fairy", v, sizeof v) ? atoi(v) : -1;
    r->stage = json_value(json, "stage", v, sizeof v) ? atoi(v) : 0;
    tb_rules_normalize(r);
    r->mech_on = r->mech_off = 0;
    const char* m = strstr(json, "\"mechanics\":");   /* the room's own changes to its rules' mechanics: {"id":true|false, ...} */
    if (!m) return 1;
    m += 12;
    while (*m == ' ') m++;
    if (*m != '{') return 1;
    for (m++; *m && *m != '}'; m++) {
        if (*m != '"') continue;
        const char* e = strchr(m + 1, '"');
        if (!e) break;
        const char* v = e + 1;
        while (*v == ' ' || *v == ':') v++;
        const int on = !strncmp(v, "true", 4);
        if (on || !strncmp(v, "false", 5)) {
            for (int i = 0; i < MECH_N; i++)
                if (i != M_GEN6TYPES && strlen(MECH[i].id) == (size_t)(e - m - 1) && !strncmp(MECH[i].id, m + 1, (size_t)(e - m - 1))) { if (on) r->mech_on |= 1u << i; else r->mech_off |= 1u << i; }
            m = v;
        } else m = e;
    }
    return r->mech_on | r->mech_off ? 2 : 1;
}

static int read_store(TbOnline* o, const char* path, int only_parties)
{
    char* text = fs_read_all(path, NULL);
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
        "freeze", "selfKO", "lastMon", "hideHp", "ohko", "evasion", "smogonBans", "legal", "turnTime", "battleTime", "pickTime"};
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
    return fs_replace(tmp, path);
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
#include "movesources.h"      /* "Only legal Pokémon", the moves together (MS_LINES_*: the learnset files' sources) */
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
/* the mechanics the room plays (mechanics.js choose): the rules' preset and the room's changes */
static int gen6_items_on(const TbRules* r) { return mech_chosen(r, 1) >> M_ITEMS & 1; }
static int mega_on(const TbRules* r) { return mech_chosen(r, 1) >> M_MEGA & 1; }
static int z_on(const TbRules* r) { return mech_chosen(r, 1) >> M_ZMOVES & 1; }
static int gen7_items_on(const TbRules* r) { return mech_chosen(r, 1) >> M_GEN7ITEMS & 1; }
static int hidden_on(const TbRules* r) { return mech_chosen(r, 1) >> M_HIDDEN & 1; }

/* a sentence into a line of 160 bytes: cut there, not inside a letter (the moves together's can be long) */
static void tb_clip_line(char out[160], const char* in)
{
    size_t n = strlen(in);
    if (n > 159) { n = 159; while (n && ((unsigned char)in[n] & 0xc0) == 0x80) n--; }
    memcpy(out, in, n);
    out[n] = 0;
}

int tb_problems(const TbData* d, const TbRules* r, const TbParty* p, char out[][160], int max)
{
    int k = 0;
#define ADD(...) do { if (k < max) { char big_[700]; snprintf(big_, sizeof big_, __VA_ARGS__); tb_clip_line(out[k], big_); int dup_ = 0; for (int q_ = 0; q_ < k; q_++) dup_ |= !strcmp(out[q_], out[k]); if (!dup_) k++; } } while (0)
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
            /* the moves together, as Showdown's validator has them (a Fairy-type move under earlier rules is generation 6's) */
            if (tb_gen(d, lg)) {
                int all = 1, kept[4], nk = 0;
                for (int m = 0; m < 4; m++) {
                    const int mv = s->moves[m];
                    if (!mv) continue;
                    const int known = mv <= MOVE_LAST || (lg >= 4 && laterMove(mv)) || (lg >= 6 && gen6Move(mv)) || (lg >= 7 && gen7Move(mv)) || (r->fairy && fairy_move(mv));
                    int twice = 0;
                    for (int j = 0; j < m; j++) twice |= s->moves[j] == mv;
                    if (!known || twice || !tb_learns(d, lg, r->fairy && fairy_move(mv) && lg < 6, s->species, mv)) all = 0;
                    else if (!(r->fairy && fairy_move(mv) && lg < 6)) kept[nk++] = mv;
                }
                char text[300];
                MsNames names = {d, g};
                if (all && ms_problem(&names, lg, s->species, s->ability == 2, kept, nk, text, sizeof text)) ADD("%s", text);
            }
        }
    }
#undef ADD
    return k;
}

int tb_moves_together(const TbData* d, int rules, int species, int hidden, const int* moves, int n, char* out, size_t cap)
{
    const int lg = rules >= 7 ? 7 : rules >= 6 ? 6 : rules >= 4 ? 4 : 3;
    MsNames names = {d, 0};
    out[0] = 0;
    return ms_problem(&names, lg, species, hidden, moves, n, out, cap);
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
        if (hidden_type && !ivs_given) {   /* hiddenPowerIvs: the first pattern */
            int16_t pat[TB_HP_MAX][6];
            if (tb_hp_patterns(hidden_type, pat) > 0) memcpy(s->ivs, pat[0], sizeof s->ivs);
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


/* form-rows.js FORMS (in launcher_tables.h): the forms with a row of their own, kept in a save as their base species and form ('F' 'V' form in the
 * Pokémon's variant bytes) and read back as their row */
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

/* form-rows.js toStored: a form's row back to its base species and form, as the card keeps it */
static void to_stored(uint8_t* p, int xd)
{
    const int at = xd ? 0xc1 : 0x135;
    int species = (int)be16(p);
    if (xd && species >= 415) species -= 2;
    for (size_t i = 0; i < sizeof FORMS / sizeof *FORMS; i++) {
        if (FORMS[i][0] != species) continue;
        const int female = p[at] == 0x46 && p[at + 1] == 0x56 ? p[at + 2] & 0x80 : 0;
        const int base = game_of_national(FORMS[i][1]);
        put16(p, (unsigned)(xd && base >= 413 ? base + 2 : base));
        p[at] = 0x46; p[at + 1] = 0x56; p[at + 2] = (uint8_t)(FORMS[i][2] | female);
        return;
    }
}

/* a save file whole, 1 byte to 16 MiB (a bigger one is not a save); NULL otherwise */
static uint8_t* read_whole(const char* path, size_t* n)
{
    size_t len;
    char* d = fs_read_all(path, &len);
    if (d && (len == 0 || len >= (16u << 20))) { free(d); return NULL; }
    if (d) *n = len;
    return (uint8_t*)d;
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

/* one Pokémon's bytes as Colosseum's numbers (xd: XD's, whose dark records, at dark in plain, say whether a Shadow one is purified) */
static void mon_read(TbMon* m, const uint8_t* src, int xd, const uint8_t* plain, uint32_t dark)
{
    uint8_t p[0x138];
    memset(m, 0, sizeof *m);
    m->variant = -1;
    memcpy(p, src, xd ? 0xc4 : 0x138);
    if (!be16(p)) return;
    to_row(p, xd);
    int species = (int)be16(p);
    if (xd) species = species == 413 ? 464 : species == 414 ? 472 : species >= 415 && species <= 889 ? species - 2 : species;
    m->species = species;
    if (xd) {
        const int flags = p[0x1d];
        const unsigned shadow_id = be16(p + 0xba);
        const uint32_t record = dark + shadow_id * 0x48;
        const int purified = plain && shadow_id < 128 && record < XPACK_SIZE && (plain[record] >> 5) == 4;
        m->level = p[0x11]; m->item = (int)be16(p + 0x02); m->friendship = (int)be16(p + 0x06); m->ball = p[0x0f];
        m->hp = (int)be16(p + 0x04); m->max_hp = (int)be16(p + 0x90);
        m->ability = (flags & 0x40) ? 1 : 0; m->egg = (flags & 0x80) != 0; m->shadow = shadow_id && !purified;
        m->rnd = be32(p + 0x28); m->trainer = be32(p + 0x24); m->edited = (p[0x1a] & 0x80) != 0;
        for (int i = 0; i < 4; i++) {   /* xdMove: a Shadow move is none, later ones 17 back */
            int mv = (int)be16(p + 0x80 + 4 * i);
            mv = mv >= 355 && mv <= 374 ? 0 : mv > 374 ? mv - 17 : mv;
            m->moves[i] = mv; m->ups[i] = mv ? p[0x80 + 4 * i + 3] : 0;
        }
        for (int v = 0; v < 6; v++) { m->ivs[v] = p[0xa8 + v]; m->evs[v] = (int)be16(p + 0x9c + 2 * v); }
        m->item = m->item < 0x224 ? m->item : m->item >= 0x252 ? m->item - 0x2e : 0;   /* xdItem: XD's key items are none */
        while (m->nnick < TB_NICK && be16(p + 0x4e + 2 * m->nnick)) { m->nick[m->nnick] = (uint16_t)be16(p + 0x4e + 2 * m->nnick); m->nnick++; }
        if (p[0xc1] == 0x46 && p[0xc2] == 0x56) m->variant = p[0xc3];
    } else {
        m->level = p[0x60]; m->item = (int)be16(p + 0x88); m->friendship = (int)be16(p + 0xb0); m->ball = p[0x0f]; m->ability = p[0xcc];
        m->hp = (int)be16(p + 0x8a); m->max_hp = (int)be16(p + 0x8c); m->egg = p[0xcb] != 0;
        m->shadow = be16(p + 0xd8) && (int32_t)be32(p + 0xdc) >= 0;
        m->rnd = be32(p + 0x04); m->trainer = be32(p + 0x14); m->edited = (p[0xce] & 0x80) != 0;
        for (int i = 0; i < 4; i++) { m->moves[i] = (int)be16(p + 0x78 + 4 * i); m->ups[i] = p[0x78 + 4 * i + 3]; }
        for (int v = 0; v < 6; v++) { m->ivs[v] = (int)be16(p + 0xa4 + 2 * v); m->evs[v] = (int)be16(p + 0x98 + 2 * v); }
        while (m->nnick < TB_NICK && be16(p + 0x2e + 2 * m->nnick)) { m->nick[m->nnick] = (uint16_t)be16(p + 0x2e + 2 * m->nnick); m->nnick++; }
        if (p[0x135] == 0x46 && p[0x136] == 0x56) m->variant = p[0x137];
    }
    m->shiny = (((m->trainer >> 16) ^ (m->trainer & 0xffff) ^ (m->rnd >> 16) ^ (m->rnd & 0xffff)) < 8);
}

/* a Pokémon's row (what a trade carries: 0xC4 for XD, 0x138) as the page shows it */
void tb_mon_from_row(TbMon* m, int xd, const uint8_t* row)
{
    uint8_t p[0x138];
    memcpy(p, row, xd ? 0xc4 : 0x138);
    to_stored(p, xd);
    mon_read(m, p, xd, NULL, 0);
}

/* one member that can battle, from its values (Colosseum's numbers) */
static void story_add(TbStory* s, const TbMon* m)
{
    const int species = m->species, ball = m->ball, ability = m->ability, item = m->item, friendship = m->friendship, level = m->level, variant = m->variant;
    const uint32_t rnd = m->rnd, trainer = m->trainer;
    int moves[4][2], ivs[6], evs[6];
    for (int i = 0; i < 4; i++) { moves[i][0] = m->moves[i]; moves[i][1] = m->ups[i]; }
    for (int v = 0; v < 6; v++) { ivs[v] = m->ivs[v]; evs[v] = m->evs[v]; }
    const uint16_t* nick = m->nick; const int nnick = m->nnick;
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

/* the newest copy that reads, as plain bytes (malloc'd): 1, or 0 for a save with no progress, -1 damaged (why) */
static int colosseum_plain(const uint8_t* data, size_t len, uint8_t** out, char* why, size_t why_n)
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
    *out = plain;
    return 1;
}

static int read_colosseum(const uint8_t* data, size_t len, TbStory* s, char* why, size_t why_n)
{
    uint8_t* plain = NULL;
    const int got = colosseum_plain(data, len, &plain, why, why_n);
    if (got <= 0) return got;
    for (int i = 0; i < TB_PARTY; i++) {   /* readMember (the decomp's PokemonBios) */
        TbMon m;
        mon_read(&m, plain + 0xa8 + i * 0x138, 0, NULL, 0);
        if (!m.species || m.egg) continue;
        if (m.shadow) { s->left_out++; continue; }
        if (pack_species(m.species)) { s->packs_left_out++; continue; }
        story_add(s, &m);
    }
    free(plain);
    return 1;
}

static int xd_plain(const uint8_t* data, size_t len, uint8_t** out, char* why, size_t why_n)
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
    *out = best;
    return 1;
}

static int read_xd(const uint8_t* data, size_t len, TbStory* s, char* why, size_t why_n)
{
    uint8_t* best = NULL;
    const int got = xd_plain(data, len, &best, why, why_n);
    if (got <= 0) return got;
    const uint32_t hero = xd_section(best, 0x3c), dark = xd_section(best, 0x54);
    for (int i = 0; i < TB_PARTY; i++) {   /* xd-save.js readPokemon, story-party.js readXdParty */
        const uint32_t at = hero + 0x30 + (uint32_t)i * 0xc4;
        if (at + 0xc4 > XPACK_SIZE) continue;
        TbMon m;
        mon_read(&m, best + at, 1, best, dark);
        if (!m.species || m.egg) continue;
        if (m.shadow) { s->left_out++; continue; }
        if (pack_species(m.species)) { s->packs_left_out++; continue; }
        story_add(s, &m);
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

/* crossplay.js: what both games make alike (host/crossplay.c): CROSS_ITEMS and SECOND_ABILITY are in launcher_tables.h */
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
    const TbSpecies* sp = tb_species_any(d, species);
    char name[48];
    if (sp) snprintf(name, sizeof name, "%s", sp->name); else snprintf(name, sizeof name, "Pokémon #%d", species);
#define MOVE_NAME(id) (tb_move_any(d, id) ? tb_move_any(d, id)->name : "a move")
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
        const TbItem* it = tb_item_any(d, item);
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
    if (!(w[3] >= 1 && w[3] <= CROSS_BALLS && w[3] <= BALLS)) { snprintf(out, n, "%s is in a ball the other game doesn't have.", name); return 1; }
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

/* ------------------------------------------------------------------ the whole save */
static void units_to(char* out, size_t n, const uint8_t* at, int max)
{
    size_t o = 0;
    for (int i = 0; i < max && be16(at + 2 * i); i++) {   /* (UTF-16 to UTF-8) */
        const unsigned u = be16(at + 2 * i);
        if (u < 0x80) { if (o + 1 < n) out[o++] = (char)u; }
        else if (u < 0x800) { if (o + 2 < n) { out[o++] = (char)(0xc0 | u >> 6); out[o++] = (char)(0x80 | (u & 63)); } }
        else if (o + 3 < n) { out[o++] = (char)(0xe0 | u >> 12); out[o++] = (char)(0x80 | ((u >> 6) & 63)); out[o++] = (char)(0x80 | (u & 63)); }
    }
    out[o] = 0;
}

/* pc-boxes.js: the boxes past the game's own are in a file beside the save, found by the hash the save's stamp names */
static uint32_t fnv32(const uint8_t* p, size_t n) { uint32_t h = 0x811c9dc5u; while (n--) h = (h ^ *p++) * 0x01000193u; return h; }
static uint64_t fnv64(const uint8_t* p, size_t n) { uint64_t h = 0xcbf29ce484222325ull; while (n--) h = (h ^ *p++) * 0x100000001b3ull; return h; }
typedef struct { const char* file; int stamp_at, first, count, box_size, mon_size, version; } Bank;

/* pc-boxes.js BANKS: the game's banks of extra boxes, where the save's stamp for each is */
static int banks_of(int xd, const uint8_t* plain, Bank out[2])
{
    if (xd) { out[0] = (Bank){"PokemonXD.boxes", (int)xd_section(plain, 0x60) + 0x60, 8, 24, 0x170c, 0xc4, 2}; return 1; }
    out[0] = (Bank){"pokemon_colosseum.boxes", 8 + 0x1df60, 3, 7, 0x24a4, 0x138, 1};
    out[1] = (Bank){"pokemon_colosseum.boxes2", 8 + 0x1df40, 10, 22, 0x24a4, 0x138, 1};
    return 2;
}
/* the hash the save's stamp names a bank's boxes by (pc-boxes.js stampedHash), 1 when it has one */
static int bank_stamp(const uint8_t* plain, const Bank* b, uint64_t* hash)
{
    const uint8_t* st = plain + b->stamp_at;
    if (be32(st) != 0x43504258 || be32(st + 4) != (uint32_t)(b->version << 16 | b->count) || be32(st + 28) != fnv32(st, 28)) return 0;
    *hash = be64(st + 12);
    return 1;
}

/* the bank's boxes (count x box_size bytes, malloc'd), or NULL */
static uint8_t* bank_read(const char* dir, const uint8_t* plain, const Bank* b)
{
    const uint8_t* st = plain + b->stamp_at;
    if (be32(st) != 0x43504258 || be32(st + 4) != (uint32_t)(b->version << 16 | b->count) || be32(st + 28) != fnv32(st, 28)) return NULL;
    const uint64_t hash = be64(st + 12);
    char path[520];
    snprintf(path, sizeof path, "%s/%s", dir, b->file);
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    const size_t size = (size_t)b->count * b->box_size, entry = 0x20 + size;
    uint8_t* buf = malloc(entry), *out = NULL;
    for (int e = 0; buf && e < 6 && !out; e++) {
        if (fseek(f, (long)(e * entry), SEEK_SET) || fread(buf, 1, entry, f) != entry) break;
        if (be32(buf) != 0x43504245 || be32(buf + 4) != (uint32_t)b->version || be32(buf + 12) != size || be32(buf + 28) != fnv32(buf, 28) ||
            be64(buf + 16) != hash || fnv64(buf + 0x20, size) != hash) continue;
        out = malloc(size);
        if (out) memcpy(out, buf + 0x20, size);
    }
    free(buf);
    fclose(f);
    return out;
}

static void box_read(TbBox* b, const uint8_t* at, int xd, int number, const uint8_t* plain, uint32_t dark)
{
    memset(b, 0, sizeof *b);
    units_to(b->name, sizeof b->name, at, xd ? 9 : 10);
    if (!b->name[0]) snprintf(b->name, sizeof b->name, "BOX %d", number);
    for (int i = 0; i < TB_BOX; i++) mon_read(&b->mon[i], at + 0x14 + i * (xd ? 0xc4 : 0x138), xd, plain, dark);
}

int tb_save_read(const char* dat_path, int xd, TbSave* s, char* why, size_t why_n)
{
    memset(s, 0, sizeof *s);
    s->xd = xd;
    size_t len = 0;
    uint8_t* data = read_whole(dat_path, &len);
    if (!data) return 0;
    uint8_t* plain = NULL;
    const int got = xd ? xd_plain(data, len, &plain, why, why_n) : colosseum_plain(data, len, &plain, why, why_n);
    free(data);
    if (got <= 0) return got;
    char dir[460];
    snprintf(dir, sizeof dir, "%s", dat_path);
    char* cut = strrchr(dir, '/');
    if (cut) *cut = 0;
    const int own = xd ? 8 : 3, box_size = xd ? 0x170c : 0x24a4;
    Bank banks[2];
    const int nb = banks_of(xd, plain, banks);
    const uint32_t dark_all = xd ? xd_section(plain, 0x54) : 0;
    uint8_t* part[2] = {NULL, NULL};
    for (int i = 0; i < nb; i++) part[i] = bank_read(dir, plain, &banks[i]);
    int total = own;
    if (part[0]) for (int i = 0; i < nb; i++) total += banks[i].count;   /* (a save the port's boxes never touched has only the game's) */
    s->box = calloc((size_t)total, sizeof *s->box);
    if (!s->box) { free(plain); for (int i = 0; i < nb; i++) free(part[i]); snprintf(why, why_n, "out of memory"); return -1; }
    s->nbox = total;
    if (xd) {
        const uint32_t hero = xd_section(plain, 0x3c), pc = xd_section(plain, 0x40), dark = xd_section(plain, 0x54);
        units_to(s->trainer, sizeof s->trainer, plain + hero, 10);
        s->trainer_id = be32(plain + hero + 0x2c);
        for (int i = 0; i < TB_PARTY; i++) if (hero + 0x30 + (i + 1) * 0xc4 <= XPACK_SIZE) mon_read(&s->party[i], plain + hero + 0x30 + i * 0xc4, 1, plain, dark);
        for (int b = 0; b < own; b++) if (pc + (b + 1) * (uint32_t)box_size <= XPACK_SIZE) box_read(&s->box[b], plain + pc + b * box_size, 1, b + 1, plain, dark);
    } else {
        units_to(s->trainer, sizeof s->trainer, plain + 0x78, 10);
        s->trainer_id = be32(plain + 0xa4);
        for (int i = 0; i < TB_PARTY; i++) mon_read(&s->party[i], plain + 0xa8 + i * 0x138, 0, NULL, 0);
        for (int b = 0; b < own; b++) box_read(&s->box[b], plain + 0xb90 + b * box_size, 0, b + 1, NULL, 0);
    }
    for (int i = 0; i < nb && total > own; i++)
        for (int k = 0; k < banks[i].count; k++) {
            const int b = banks[i].first + k;
            if (part[i]) box_read(&s->box[b], part[i] + (size_t)k * box_size, xd, b + 1, xd ? plain : NULL, xd ? dark_all : 0);
            else snprintf(s->box[b].name, sizeof s->box[b].name, xd ? "BOX %d" : "BOX%d", b + 1);   /* (a bank that isn't there: empty, as the game shows it) */
        }
    free(plain);
    for (int i = 0; i < nb; i++) free(part[i]);
    return 1;
}

void tb_save_free(TbSave* s) { free(s->box); s->box = NULL; s->nbox = 0; }

/* ------------------------------------------------------------------ editing a Pokémon in the card save
 * save-pokemon-edit.js applyEdit and save-pokemon.js editCard in C (checked against them by launcher/test/saveedit-test.sh).
 * Left out here, and refused with a reason: Shadow Pokémon (their records beside the save), the forced look (variant). */
static int int_or(long long v, int lo, int hi, int fallback) { return v >= lo && v <= hi ? (int)v : fallback; }
static long long exp_at(int growth, int n)   /* save-import.js expAt (GROWTH_NAMES' order) */
{
    if (n <= 1) return 0;
    const long long cube = (long long)n * n * n;
    switch (growth) {
    case 4: return 4 * cube / 5;
    case 5: return 5 * cube / 4;
    case 3: return 6 * cube / 5 - 15LL * n * n + 100LL * n - 140;
    case 1:
        if (n <= 50) return cube * (100 - n) / 50;
        if (n <= 68) return cube * (150 - n) / 100;
        if (n <= 98) return cube * ((1911 - 10 * n) / 3) / 500;
        return cube * (160 - n) / 100;
    case 2:
        if (n <= 15) return cube * ((n + 1) / 3 + 24) / 50;
        if (n <= 36) return cube * (n + 14) / 50;
        return cube * (n / 2 + 32) / 50;
    default: return cube;
    }
}
static int gender_of(uint32_t pid, int ratio)   /* team-sets.js genderOf */
{
    char g[2];
    const int n = tb_genders(ratio, g);
    return n == 2 ? ((pid & 0xff) < (uint32_t)ratio ? 'F' : 'M') : n == 1 ? g[0] : 0;
}
static int is_shiny_of(uint32_t ot, uint32_t pid) { return (((ot >> 16) ^ (ot & 0xffff) ^ (pid >> 16) ^ (pid & 0xffff)) & 0xffffffffu) < 8; }

/* save-pokemon-edit.js personalityFor: a personality with the nature, gender and shine, the original kept when it already has them */
static uint32_t personality_for(uint32_t ot, uint32_t orig, int species, int nature, int gender, int shiny, int ratio)
{
    char opt[2];
    const int no = tb_genders(ratio, opt);
    const int wanted = no == 2 && (gender == 'M' || gender == 'F') ? gender : 0;
#define MATCH(pid) ((int)((pid) % 25) == nature && is_shiny_of(ot, pid) == (shiny != 0) && (!wanted || gender_of(pid, ratio) == wanted))
    if (MATCH(orig)) return orig;
    char seed[128];
    snprintf(seed, sizeof seed, "%u:%u:%d:%d:%s:%d", orig, ot, species, nature, wanted ? (wanted == 'M' ? "M" : "F") : "", shiny ? 1 : 0);
    uint32_t state = 2166136261u;
    for (const char* c = seed; *c; c++) state = (state ^ (uint32_t)(unsigned char)*c) * 16777619u;
    if (!state) state = 0x9e3779b9u;
#define NEXT() (state ^= state << 13, state ^= state >> 17, state ^= state << 5, state)
    const uint32_t ot_xor = ((ot >> 16) ^ (ot & 0xffff)) & 0xffff;
    for (int tries = 0; tries < 200000; tries++) {
        const uint32_t low = NEXT() & 0xffff;
        if (wanted && ((low & 0xff) < (uint32_t)ratio ? 'F' : 'M') != wanted) continue;
        const uint32_t high = shiny ? ((low ^ ot_xor ^ (NEXT() & 7)) & 0xffff) : (NEXT() >> 16);
        const uint32_t pid = (high << 16) | low;
        if (MATCH(pid)) return pid;
    }
    for (uint32_t low = 0; low <= 0xffff; low++) {
        if (wanted && ((low & 0xff) < (uint32_t)ratio ? 'F' : 'M') != wanted) continue;
        if (shiny) {
            for (uint32_t d = 0; d < 8; d++) { const uint32_t pid = (((low ^ ot_xor ^ d) & 0xffff) << 16) | low; if (MATCH(pid)) return pid; }
        } else for (uint32_t high = 0; high < 256; high++) { const uint32_t pid = (high << 16) | low; if (MATCH(pid)) return pid; }
    }
    return orig;
#undef NEXT
#undef MATCH
}

/* trade-convert.js's numbers, in each game's and back (XD: Bonsly and Munchlax, the later generations two on, moves 17, items 0x2e) */
int tb_species_in_game(int xd, int id) { return species_from_colosseum(xd, id); }

/* what applyEdit gives back (the PC's result object, less what the page doesn't use) */
static void put_units(uint8_t* b, int at, const uint16_t* u, int n, int slots)
{
    memset(b + at, 0, (size_t)slots * 2);
    for (int i = 0; i < n && i < slots - 1; i++) put16(b + at + 2 * i, u[i]);
}
static int upper_name(const char* in, uint16_t* out)   /* the species' name in capitals, ten letters at most, as the game names a Pokémon */
{
    int n = 0;
    for (const unsigned char* c = (const unsigned char*)in; *c && n < TB_NICK; ) {
        unsigned u = *c++;
        if (u >= 0xc0 && *c) { u = (u & 0x1f) << 6 | (*c++ & 0x3f); }   /* (the names have letters up to U+07FF: UTF-8 two bytes) */
        out[n++] = (uint16_t)(u >= 'a' && u <= 'z' ? u - 32 : u);
    }
    return n;
}

const char* tb_edit_apply(const TbData* d, const TbReceiver* r, uint8_t* b, int xd, int shadow, const TbEdit* e, int* changed, char* err, size_t en)
{
    *changed = 0;
#define FAIL(...) do { snprintf(err, en, __VA_ARGS__); return err; } while (0)
    const int sp_at = 0, nick_at = xd ? 0x4e : 0x2e, rnd_at = xd ? 0x28 : 0x04, ot_at = xd ? 0x24 : 0x14, flag_at = xd ? 0x1a : 0xce;
    const int raw_species = (int)be16(b + sp_at);
    const uint32_t orig_rnd = be32(b + rnd_at), ot = be32(b + ot_at);
    const int egg = xd ? (b[0x1d] & 0x80) != 0 : b[0xcb] != 0;
    if (egg) FAIL("Eggs can't be edited.");
    const int shadow_id = (int)be16(b + (xd ? 0xba : 0xd8));
    if (shadow) FAIL("Shadow Pokémon can't be edited here yet: their records are kept beside the save.");
    const int move_at = xd ? 0x80 : 0x78;
    for (int i = 0; i < 4; i++) if (shadow_move(xd, (int)be16(b + move_at + 4 * i))) FAIL("This Pokémon knows a Shadow move: it can't be edited here yet.");
    int species = raw_species;
    if (xd) species = raw_species == 413 ? 464 : raw_species == 414 ? 472 : raw_species >= 415 && raw_species <= 889 ? raw_species - 2 : raw_species;
    const TbSpecies* cur_sp = tb_species_any(d, species);
    const int cur_ratio = cur_sp ? cur_sp->gender : 255;
    const int cur_level = int_or(b[xd ? 0x11 : 0x60] ? b[xd ? 0x11 : 0x60] : 1, 1, 100, 1);
    const long long cur_exp = be32(b + (xd ? 0x20 : 0x5c));
    const int cur_nature = (int)(orig_rnd % 25), cur_shiny = is_shiny_of(ot, orig_rnd), cur_gender = gender_of(orig_rnd, cur_ratio);
    const int cur_ball = int_or(b[0x0f], 1, 12, 4);
    const int cur_friend = (int)be16(b + (xd ? 0x06 : 0xb0)) > 255 ? 255 : (int)be16(b + (xd ? 0x06 : 0xb0));
    const int raw_item = (int)be16(b + (xd ? 0x02 : 0x88)), item_c = item_to_colosseum(xd, raw_item);
    const int cur_item = item_c > 0 ? item_c : 0, key_item = item_c < 0;
    const int cur_ability = xd ? ((b[0x1d] & 0x10) ? 2 : ((b[0x1d] >> 6) & 1)) : (b[0xcc] == 2 ? 2 : (b[0xcc] & 1));
    struct { int id, raw, pp, ups; } cm[4]; int ncm = 0;
    for (int i = 0; i < 4; i++) {
        const int raw = (int)be16(b + move_at + 4 * i);
        if (!raw) continue;
        cm[ncm].raw = raw;
        cm[ncm].id = xd && raw >= 375 ? raw - 17 : raw;
        cm[ncm].pp = b[move_at + 4 * i + 2];
        cm[ncm].ups = b[move_at + 4 * i + 3] > 3 ? 3 : b[move_at + 4 * i + 3];
        ncm++;
    }
    int cur_evs[6], cur_ivs[6], cur_stats[6];
    for (int i = 0; i < 6; i++) {
        const int ev = (int)be16(b + (xd ? 0x9c : 0x98) + 2 * i), iv = xd ? b[0xa8 + i] : (int)be16(b + 0xa4 + 2 * i);
        cur_evs[i] = ev > 255 ? 255 : ev; cur_ivs[i] = iv > 31 ? 31 : iv;
        cur_stats[i] = (int)be16(b + (xd ? 0x90 : 0x8c) + 2 * i);
    }
    const int cur_hp = (int)be16(b + (xd ? 0x04 : 0x8a));
    uint16_t raw_nick[TB_NICK]; int nraw = 0;
    while (nraw < TB_NICK && be16(b + nick_at + 2 * nraw)) { raw_nick[nraw] = (uint16_t)be16(b + nick_at + 2 * nraw); nraw++; }
    uint16_t cur_default[TB_NICK]; int ncd = cur_sp ? upper_name(cur_sp->name, cur_default) : 0;
    const int cur_nick_is_default = ncd && nraw == ncd && !memcmp(raw_nick, cur_default, (size_t)ncd * 2);
    uint16_t cur_nick[TB_NICK]; int ncn = 0;
    if (!cur_nick_is_default) { memcpy(cur_nick, raw_nick, sizeof raw_nick); ncn = nraw; }

    /* the species */
    int next_species = species;
    if (e->species >= 0 && e->species != species) {
        const int w = e->species;
        const int ok = w == species || (w >= 1 && w <= 251) || (w >= 277 && w <= 411) || (xd && (w == 464 || w == 472))
            || (in_range(w, 413, 519) && r->later_species) || (in_range(w, 520, 791) && r->gen6_species) || (in_range(w, 792, 887) && r->gen7_species);
        if (!ok) FAIL("%s", in_range(w, 792, 887) ? "Turn on Generation 7 Pokémon under Settings → Later generations to use that Pokémon."
            : in_range(w, 520, 791) ? "Turn on Generation 5 and 6 Pokémon under Settings → Later generations to use that Pokémon."
            : in_range(w, 413, 519) ? "Turn on Generation 4 Pokémon under Settings → Later generations to use that Pokémon."
            : "That Pokémon isn't available in this game.");
        next_species = w;
    }
    const int species_changed = next_species != species;
    const TbSpecies* sp = tb_species_any(d, next_species);
    if (!sp) FAIL("Missing species data for Pokémon #%d.", next_species);

    /* level and experience */
    const int level = e->level >= 0 ? int_or(e->level, 1, 100, cur_level) : cur_level;
    long long exp = cur_exp;
    {
        const int growth = sp->growth >= 0 ? sp->growth : 0;
        if (sp->growth < 0 && (level != cur_level || species_changed)) FAIL("The team builder's data has no growth rates yet: make it again with sd-extras.js.");
        const long long min_exp = exp_at(growth, level), max_exp = level < 100 ? exp_at(growth, level + 1) : -1;
        if (level != cur_level || species_changed || cur_exp < min_exp || (max_exp >= 0 && cur_exp >= max_exp)) exp = min_exp;
    }

    /* nature, gender, shine: the personality */
    const int nature = e->nature >= 0 ? int_or(e->nature, 0, 24, cur_nature) : cur_nature;
    const int ratio = sp->gender;
    char gopt[2];
    const int ng = tb_genders(ratio, gopt);
    const int gender = ng == 2 && (e->gender == 'M' || e->gender == 'F') ? e->gender : ng == 1 ? gopt[0] : ng == 2 ? cur_gender : 0;
    const int shiny = e->shiny >= 0 ? e->shiny != 0 : cur_shiny;
    const uint32_t next_rnd = personality_for(ot, orig_rnd, next_species, nature, gender, shiny, ratio);

    /* the nickname */
    uint16_t def[TB_NICK]; const int ndef = upper_name(sp->name, def);
    uint16_t cleaned[TB_NICK]; int ncl;
    if (e->nick_set) { memcpy(cleaned, e->nick, sizeof cleaned); ncl = e->nnick; } else { memcpy(cleaned, cur_nick, sizeof cleaned); ncl = ncn; }
    uint16_t stored[TB_NICK]; int nst;
    if (ncl) { memcpy(stored, cleaned, sizeof stored); nst = ncl; }
    else if (ndef) { memcpy(stored, def, sizeof stored); nst = ndef; }
    else { memcpy(stored, raw_nick, sizeof stored); nst = nraw; }

    const int ball = e->ball >= 0 ? int_or(e->ball, 1, 12, cur_ball) : cur_ball;
    const int friendship = e->friendship >= 0 ? int_or(e->friendship, 0, 255, cur_friend) : cur_friend;
    int regular = 0, hidden = 0;
    for (int a = 0; a < sp->nab; a++) { if (sp->ab[a].slot < 2) regular++; else hidden = 1; }
    if (regular < 1) regular = 1;
    const int wanted_ability = e->ability >= 0 ? e->ability : cur_ability;
    const int can_hidden = hidden && (r->hidden_abilities || cur_ability == 2);
    const int ability = wanted_ability == 2 && can_hidden ? 2 : (regular < 2 ? 0 : (wanted_ability == 1 ? 1 : 0));

    /* the held item */
    int next_raw_item = raw_item;
    if (e->item >= 0) {
        const int w = e->item;
        if (w == 0 && (e->clear_item || !key_item)) next_raw_item = 0;
        else if (w != cur_item) {
            if (w > 0xffff) FAIL("Invalid held item.");
            if (w > 0 && in_range(w, 0x224, 0x289) && !r->later_items) FAIL("Turn on Generation 4 battle rules under Settings → Later generations to hold a Generation 4 item.");
            if (w > 0 && in_range(w, 0x2a5, 0x2d5) && !r->gen6_items && !r->mega_items) FAIL("Turn on X and Y battle rules (or Mega Evolution) under Settings → Later generations to hold a Mega Stone or orb.");
            if (w > 0 && in_range(w, 0x2d6, 0x2f7) && !r->gen6_items && !r->z_items) FAIL("Turn on Z-Moves under Settings → Later generations to hold a Z-Crystal.");
            if (w > 0 && in_range(w, 0x28a, 0x2eb) && !in_range(w, 0x2a5, 0x2d5) && !in_range(w, 0x2d6, 0x2f7) && !r->gen6_items)
                FAIL("Turn on X and Y battle rules (or Gen 6 items) under Settings → Later generations to hold a Generation 5 or 6 item.");
            if (w > 0 && in_range(w, 0x2f8, 0x30f) && !r->gen7_items) FAIL("Turn on Sun and Moon battle rules (or Gen 7 items) under Settings → Later generations to hold a Generation 7 item.");
            next_raw_item = w ? (xd && w >= 0x224 ? w + 0x2e : w) : 0;
        }
    }

    /* the moves */
    struct { int raw, pp, ups; } nm[4]; int nnm = 0;
    int ids[4], ups_in[4], nin = 0;
    if (e->moves_set) for (int i = 0; i < 4; i++) { if (e->move[i]) { ids[nin] = e->move[i]; ups_in[nin] = e->ups[i]; nin++; } else if (i < 4) { /* (a gap is a blank: dropped) */ } }
    else for (int i = 0; i < ncm; i++) { ids[nin] = cm[i].id; ups_in[nin] = -1; nin++; }
    for (int i = 0; i < nin && nnm < 4; i++) {
        const int id = ids[i];
        if (!id) continue;
        int orig_known = 0;
        for (int q = 0; q < ncm; q++) if (cm[q].id == id) orig_known = 1;
        const int fairy = id == 577 || id == 580 || id == 586 || id == 587 || id == 588 || id == 608 || id == 611;
        const int ok = orig_known || in_range(id, 1, 354) || (in_range(id, 358, 470) && (r->later_moves || r->gen6_moves)) || (fairy && (r->gen6_moves || r->fairy_type))
            || (in_range(id, 471, 624) && r->gen6_moves) || (in_range(id, 625, 745) && r->gen7_moves);
        if (!ok) FAIL("%s", fairy ? "Turn on Gen 6 types, Generation 5 and 6 Pokémon, or X and Y battle rules under Settings → Later generations to teach that move."
            : in_range(id, 625, 745) ? "Turn on Generation 7 Pokémon or Sun and Moon battle rules under Settings → Later generations to teach that move."
            : in_range(id, 471, 624) ? "Turn on Generation 5 and 6 Pokémon or X and Y battle rules under Settings → Later generations to teach that move."
            : in_range(id, 358, 470) ? "Turn on Generation 4 Pokémon or battle rules under Settings → Later generations to teach that move."
            : "That move isn't available in this game.");
        int dup = 0;
        for (int q = 0; q < nnm; q++) if (nm[q].raw == (xd && id >= 358 ? id + 17 : id)) dup = 1;
        if (dup) continue;
        int oq = -1;
        for (int q = 0; q < ncm; q++) if (cm[q].id == id) oq = q;
        const int ups = int_or(ups_in[i] >= 0 ? ups_in[i] : oq >= 0 ? cm[oq].ups : 0, 0, 3, 0);
        const TbMove* mv = tb_move_any(d, id);
        const int base_pp = mv ? mv->pp : 0;
        const int max_pp = base_pp ? base_pp * (5 + ups) / 5 : (oq >= 0 ? cm[oq].pp : 0);
        const int orig_max = oq >= 0 && base_pp ? base_pp * (5 + cm[oq].ups) / 5 : -1;
        const int pp = (oq < 0 || cm[oq].ups != ups || cm[oq].pp > max_pp || (orig_max >= 0 && cm[oq].pp == orig_max)) ? max_pp : cm[oq].pp;
        nm[nnm].raw = xd && id >= 358 ? id + 17 : id; nm[nnm].pp = pp; nm[nnm].ups = ups; nnm++;
    }
    if (!nnm) FAIL("Choose at least one move.");

    /* EVs (255 a stat, 510 in all) and IVs (31) */
    int evs[6], ivs[6];
    if (e->evs_set) { int left = 510; for (int i = 0; i < 6; i++) { int v = e->evs[i] < 0 ? 0 : e->evs[i] > 255 ? 255 : e->evs[i]; if (v > left) v = left; left -= v; evs[i] = v; } }
    else memcpy(evs, cur_evs, sizeof evs);
    for (int i = 0; i < 6; i++) ivs[i] = e->ivs_set ? int_or(e->ivs[i], 0, 31, cur_ivs[i]) : cur_ivs[i];

    /* stats and HP */
    TbSet set; memset(&set, 0, sizeof set);
    set.species = (int16_t)next_species; set.nature = (int16_t)nature;
    for (int i = 0; i < 6; i++) { set.ivs[i] = (int16_t)ivs[i]; set.evs[i] = (int16_t)evs[i]; }
    int new_stats[6];
    tb_stats(sp->stats, &set, level, new_stats);
    const int next_hp = (cur_stats[0] == 0 || cur_hp >= cur_stats[0] || cur_hp > new_stats[0]) ? new_stats[0] : cur_hp;

    int moves_changed = nnm != ncm;
    for (int i = 0; !moves_changed && i < nnm; i++) moves_changed = nm[i].raw != cm[i].raw || nm[i].ups != cm[i].ups;
    int stats_diff = 0;
    for (int i = 0; i < 6; i++) stats_diff |= evs[i] != cur_evs[i] || ivs[i] != cur_ivs[i];
    const int nick_changed = nst != nraw || memcmp(stored, raw_nick, (size_t)nst * 2);
    const int any = species_changed || nick_changed || level != cur_level || next_rnd != orig_rnd || ball != cur_ball || friendship != cur_friend
        || next_raw_item != raw_item || ability != cur_ability || moves_changed || stats_diff;
    if (!any) return NULL;
    *changed = 1;

    put16(b + sp_at, (unsigned)species_from_colosseum(xd, next_species));
    put16(b + rnd_at, next_rnd >> 16); put16(b + rnd_at + 2, next_rnd & 0xffff);
    b[0x0f] = (uint8_t)ball;
    put_units(b, nick_at, stored, nst, 11);
    if (species_changed) {
        put_units(b, xd ? 0x64 : 0x44, ndef ? def : stored, ndef ? ndef : nst, 11);
        if (shadow_id && !shadow) put16(b + (xd ? 0xba : 0xd8), 0);
    }
    put16(b + (xd ? 0x20 : 0x5c), (unsigned)((uint32_t)exp >> 16)); put16(b + (xd ? 0x20 : 0x5c) + 2, (unsigned)((uint32_t)exp & 0xffff));
    b[xd ? 0x11 : 0x60] = (uint8_t)level;
    for (int i = 0; i < 4; i++) {
        const int at = move_at + 4 * i;
        if (i < nnm) { put16(b + at, (unsigned)nm[i].raw); b[at + 2] = (uint8_t)(nm[i].pp > 255 ? 255 : nm[i].pp); b[at + 3] = (uint8_t)nm[i].ups; }
        else memset(b + at, 0, 4);
    }
    put16(b + (xd ? 0x02 : 0x88), (unsigned)next_raw_item);
    put16(b + (xd ? 0x04 : 0x8a), (unsigned)next_hp);
    for (int i = 0; i < 6; i++) {
        put16(b + (xd ? 0x90 : 0x8c) + 2 * i, (unsigned)new_stats[i]);
        put16(b + (xd ? 0x9c : 0x98) + 2 * i, (unsigned)evs[i]);
        if (xd) b[0xa8 + i] = (uint8_t)(ivs[i] & 0x1f); else put16(b + 0xa4 + 2 * i, (unsigned)(ivs[i] & 0x1f));
    }
    put16(b + (xd ? 0x06 : 0xb0), (unsigned)friendship);
    if (xd) b[0x1d] = ability == 2 ? (uint8_t)((b[0x1d] & ~0x40) | 0x10) : (uint8_t)((b[0x1d] & ~0x50) | (ability ? 0x40 : 0));
    else b[0xcc] = (uint8_t)ability;
    b[flag_at] |= 0x80;
    return NULL;
#undef FAIL
}

void tb_edit_none(TbEdit* e)
{
    memset(e, 0, sizeof *e);
    e->species = e->level = e->nature = e->ball = e->friendship = e->ability = e->item = e->shiny = -1;
}

/* ------------------------------------------------------------------ the card: every copy the game could load, written back
 * save-pokemon.js cardCopies / editCard, pc-boxes.js writeStamp / writeEntries, gci-save.js scramble, xd-save.js encipher. */

static void scramble(const uint8_t* plain, uint8_t* slot)
{
    memcpy(slot, plain, CSLOT_SIZE);
    memset(slot + 0x0c, 0, 4);
    uint8_t hash[20], key[20], next[20];
    sha1(slot, HASHED, hash);
    memcpy(slot + HASH, hash, 20);
    for (int i = 0; i < 20; i++) key[i] = hash[i] ^ 0xff;
    for (int at = SCRAMBLED_START; at < HASHED; at += 20) {
        for (int i = 0; i < 20; i++) slot[at + i] ^= key[i];
        sha1(slot + at, 20, next);
        memcpy(key, next, 20);
    }
    uint32_t sum = 0;
    for (int w = 0; w < 8; w++) if (w != 3) sum += be32(slot + 4 * w);
    put32(slot + 0x0c, 0u - sum);
}
static void xd_encipher(const uint8_t* plain, uint8_t* out)
{
    memcpy(out, plain, XPACK_SIZE);
    for (int i = 4; i < 12; i++) put16(out + i * 2, 0);
    static const int stored_at[4] = { 10, 8, 6, 4 };
    for (int part = 0; part < 4; part++) {
        uint32_t sum = 0;
        for (int i = part * XSUM_HALVES; i < (part + 1) * XSUM_HALVES; i++) sum += be16(out + i * 2);
        put16(out + stored_at[part] * 2, sum & 0xffff); put16(out + (stored_at[part] + 1) * 2, sum >> 16);
    }
    unsigned keys[4];
    for (int j = 0; j < 4; j++) keys[j] = be16(out + j * 2);
    for (int i = 4; i < XPACK_SIZE / 2; i += 4) {
        for (int j = 0; j < 4; j++) put16(out + (i + j) * 2, (be16(out + (i + j) * 2) + keys[j]) & 0xffff);
        xd_step(keys);
    }
}

typedef struct {
    int index; int32_t count;
    uint8_t* plain;
    uint8_t* part[2], *before[2];   /* the banks' boxes, and as they were read */
    uint64_t hash[2]; int hashed[2];
    Bank banks[2];   /* (XD's sections move from copy to copy: so does the stamp) */
    int changed;
} TbCopy;
struct TbCard {
    int xd, ncopy, nbank;
    char dir[460], path[480];
    uint8_t* data; size_t len;
    TbCopy copy[3];
    Bank banks[2];
};

void tb_card_close(TbCard* c)
{
    if (!c) return;
    for (int i = 0; i < c->ncopy; i++) {
        free(c->copy[i].plain);
        for (int k = 0; k < 2; k++) { free(c->copy[i].part[k]); free(c->copy[i].before[k]); }
    }
    free(c->data);
    free(c);
}

TbCard* tb_card_open(const char* dat_path, int xd, char* why, size_t why_n)
{
    TbCard* c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->xd = xd;
    snprintf(c->path, sizeof c->path, "%s", dat_path);
    snprintf(c->dir, sizeof c->dir, "%s", dat_path);
    char* cut = strrchr(c->dir, '/');
    if (cut) *cut = 0;
    c->data = read_whole(dat_path, &c->len);
    if (!c->data) { snprintf(why, why_n, "There is no save to change yet."); free(c); return NULL; }
    if (!xd && c->len != 0x60000) { snprintf(why, why_n, "This save is damaged: it isn't the size the game writes."); tb_card_close(c); return NULL; }
    const int slots = xd ? 2 : CSLOTS;
    for (int i = 0; i < slots; i++) {
        TbCopy* k = &c->copy[c->ncopy];
        uint8_t* plain = NULL;
        if (xd) {
            const uint32_t at = i ? XSLOT_B : XSLOT_A;
            if (c->len < at + XSLOT_SIZE || c->data[at] != 1 || c->data[at + 1] != 1 || c->data[at + 2] != 1) continue;
            plain = malloc(XPACK_SIZE);
            if (!plain || !xd_decipher(c->data + at + XPACK, plain)) { free(plain); continue; }
            k->count = (int32_t)be32(c->data + at + 4);
        } else {
            const uint8_t* slot = c->data + CSLOT_START + i * CSLOT_SIZE;
            uint32_t sum = 0;
            for (int w = 0; w < 8; w++) sum += be32(slot + 4 * w);
            if (sum || slot[0] != 1 || slot[1] != 1 || (int32_t)be32(slot + 4) <= 0) continue;
            plain = malloc(CSLOT_SIZE);
            if (!plain || !unscramble(slot, plain)) { free(plain); continue; }
            k->count = (int32_t)be32(slot + 4);
        }
        k->index = i; k->plain = plain;
        c->nbank = banks_of(xd, plain, k->banks);
        memcpy(c->banks, k->banks, sizeof c->banks);
        for (int b = 0; b < c->nbank; b++) {
            k->hashed[b] = bank_stamp(plain, &k->banks[b], &k->hash[b]);
            k->part[b] = k->hashed[b] ? bank_read(c->dir, plain, &k->banks[b]) : NULL;
            if (k->part[b]) { const size_t n = (size_t)c->banks[b].count * c->banks[b].box_size; k->before[b] = malloc(n); if (k->before[b]) memcpy(k->before[b], k->part[b], n); }
        }
        c->ncopy++;
    }
    if (!c->ncopy) { snprintf(why, why_n, "There is no save to change yet."); tb_card_close(c); return NULL; }
    for (int i = 1; i < c->ncopy; i++)   /* newest first */
        for (int j = i; j > 0 && c->copy[j].count > c->copy[j - 1].count; j--) { const TbCopy t = c->copy[j]; c->copy[j] = c->copy[j - 1]; c->copy[j - 1] = t; }
    return c;
}

/* where a slot is in a copy: the Pokémon's bytes, or NULL (a box of a bank the save has no file for) */
static uint8_t* card_slot(TbCard* c, TbCopy* k, int area, int box, int slot)
{
    const int size = c->xd ? 0xc4 : 0x138;
    if (slot < 0 || (area == 0 ? slot >= TB_PARTY : slot >= TB_BOX)) return NULL;
    if (area == 0) return c->xd ? k->plain + xd_section(k->plain, 0x3c) + 0x30 + slot * size : k->plain + 0xa8 + slot * size;
    const int own = c->xd ? 8 : 3, box_size = c->xd ? 0x170c : 0x24a4;
    if (box < own) return (c->xd ? k->plain + xd_section(k->plain, 0x40) : k->plain + 0xb90) + box * box_size + 0x14 + slot * size;
    for (int b = 0; b < c->nbank; b++) {
        const Bank* bk = &c->banks[b];
        if (box >= bk->first && box < bk->first + bk->count) return k->part[b] ? k->part[b] + (size_t)(box - bk->first) * box_size + 0x14 + slot * size : NULL;
    }
    return NULL;
}

/* pc-boxes.js writeStamp */
static void bank_write_stamp(uint8_t* plain, uint64_t hash, const Bank* b)
{
    uint8_t* at = plain + b->stamp_at;
    uint64_t old_hash;
    const int old = bank_stamp(plain, b, &old_hash);
    const uint32_t counter = old ? be32(at + 8) + 1 : 1;
    uint8_t kept[8] = {0};
    if (old) memcpy(kept, at + 20, 8);
    memset(at, 0, 0x20);
    memcpy(at + 20, kept, 8);
    put32(at, 0x43504258);
    put32(at + 4, (uint32_t)(b->version << 16 | b->count));
    put32(at + 8, counter);
    put64(at + 12, hash);
    put32(at + 28, fnv32(at, 28));
}

/* pc-boxes.js writeEntries: the bank's file again with the entries `keep` names that it has, and the new ones, six at most */
typedef struct { uint64_t hash; uint8_t* data; } BankEntry;
static int bank_write_entries(const char* dir, const BankEntry* added, int nadded, const uint64_t* keep, int nkeep, const Bank* b)
{
    const size_t size = (size_t)b->count * b->box_size, entry = 0x20 + size;
    BankEntry all[12]; int n = 0;
    uint8_t* owned[12]; int nown = 0;
    for (int i = 0; i < nkeep; i++) {
        int seen = 0, dup = 0;
        for (int q = 0; q < nadded; q++) seen |= added[q].hash == keep[i];
        for (int q = 0; q < i; q++) dup |= keep[q] == keep[i];
        if (seen || dup) continue;
        uint64_t h = keep[i];
        char path[520];
        snprintf(path, sizeof path, "%s/%s", dir, b->file);
        FILE* f = fopen(path, "rb");
        uint8_t* buf = f ? malloc(entry) : NULL, *data = NULL;
        for (int e = 0; buf && e < 6 && !data; e++) {
            if (fseek(f, (long)(e * entry), SEEK_SET) || fread(buf, 1, entry, f) != entry) break;
            if (be32(buf) == 0x43504245 && be32(buf + 4) == (uint32_t)b->version && be32(buf + 12) == size && be32(buf + 28) == fnv32(buf, 28) &&
                be64(buf + 16) == h && fnv64(buf + 0x20, size) == h) { data = malloc(size); if (data) memcpy(data, buf + 0x20, size); }
        }
        free(buf);
        if (f) fclose(f);
        if (data && n < 12) { all[n].hash = h; all[n++].data = data; owned[nown++] = data; }
    }
    uint32_t newest = 0;
    {
        char path[520];
        snprintf(path, sizeof path, "%s/%s", dir, b->file);
        size_t len = 0;
        uint8_t* old = NULL;
        FILE* f = fopen(path, "rb");
        if (f) { fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET); if (l > 0 && l < (64 << 20) && (old = malloc((size_t)l)) && fread(old, 1, (size_t)l, f) == (size_t)l) len = (size_t)l; fclose(f); }
        for (size_t at = 0; old && at + 0x20 <= len; at += entry) if (be32(old + at) == 0x43504245 && be32(old + at + 8) > newest) newest = be32(old + at + 8);
        free(old);
    }
    int nfresh = 0;
    BankEntry fresh[6];
    for (int i = 0; i < nadded; i++) { int dup = 0; for (int q = 0; q < nfresh; q++) dup |= fresh[q].hash == added[i].hash; if (!dup && nfresh < 6) fresh[nfresh++] = added[i]; }
    if (n + nfresh > 12) nfresh = 12 - n;
    for (int i = 0; i < nfresh; i++) all[n++] = fresh[i];
    const int first = n > 6 ? n - 6 : 0;
    const int count = n - first;
    uint8_t* out = malloc((size_t)count * entry);
    if (!out) { for (int i = 0; i < nown; i++) free(owned[i]); return 0; }
    for (int i = 0; i < count; i++) {
        uint8_t* head = out + (size_t)i * entry;
        memset(head, 0, 0x20);
        put32(head, 0x43504245); put32(head + 4, (uint32_t)b->version); put32(head + 8, newest + 1 + (uint32_t)i); put32(head + 12, (uint32_t)size);
        put64(head + 16, all[first + i].hash); put32(head + 28, fnv32(head, 28));
        memcpy(head + 0x20, all[first + i].data, size);
    }
    char path[520];
    snprintf(path, sizeof path, "%s/%s", dir, b->file);
    const int ok = fs_write_atomic(path, out, (size_t)count * entry);
    free(out);
    for (int i = 0; i < nown; i++) free(owned[i]);
    return ok;
}

/* the changes of every copy, written: banks that changed get a new entry the copy's stamp names, then the card */
int tb_card_commit(TbCard* c, char* why, size_t why_n)
{
    uint8_t* out = malloc(c->len);
    if (!out) { snprintf(why, why_n, "out of memory"); return 0; }
    memcpy(out, c->data, c->len);
    BankEntry added[2][3]; int nadded[2] = {0, 0};
    uint8_t* made[6]; int nmade = 0;
    for (int i = 0; i < c->ncopy; i++) {
        TbCopy* k = &c->copy[i];
        if (!k->changed) continue;
        for (int b = 0; b < c->nbank; b++) {
            const size_t n = (size_t)c->banks[b].count * c->banks[b].box_size;
            if (!k->part[b] || (k->before[b] && !memcmp(k->part[b], k->before[b], n))) continue;
            const uint64_t h = fnv64(k->part[b], n);
            bank_write_stamp(k->plain, h, &k->banks[b]);
            uint8_t* copy = malloc(n);
            if (!copy) continue;
            memcpy(copy, k->part[b], n);
            made[nmade++] = copy;
            added[b][nadded[b]].hash = h; added[b][nadded[b]++].data = copy;
        }
        if (c->xd) xd_encipher(k->plain, out + (k->index ? XSLOT_B : XSLOT_A) + XPACK);
        else scramble(k->plain, out + CSLOT_START + k->index * CSLOT_SIZE);
    }
    int ok = 1;
    for (int b = 0; b < c->nbank && ok; b++) {
        if (!nadded[b]) continue;
        uint64_t keep[3]; int nk = 0;
        for (int i = 0; i < c->ncopy; i++) if (c->copy[i].hashed[b]) keep[nk++] = c->copy[i].hash[b];
        ok = bank_write_entries(c->dir, added[b], nadded[b], keep, nk, &c->banks[b]);
    }
    if (ok) ok = fs_write_atomic(c->path, out, c->len);
    if (!ok) snprintf(why, why_n, "The save couldn't be written: is the SD card full?");
    for (int i = 0; i < nmade; i++) free(made[i]);
    free(out);
    return ok;
}

/* The newest copy only (main.js pokemonEditSave): the Pokémon at the place, which must still be the one the page showed
 * (species as a row, personality, trainer). Area 0 the party (slot 0-5), 1 a box (box, slot 0-29). NULL: done, else the reason. */
const char* tb_card_edit(TbCard* c, const TbData* d, const TbReceiver* r, int area, int box, int slot, int species, uint32_t rnd, uint32_t trainer,
                         const TbEdit* e, int* changed, char* err, size_t en)
{
    *changed = 0;
    TbCopy* k = &c->copy[0];
    uint8_t* p = card_slot(c, k, area, box, slot);
    const int xd = c->xd, size = xd ? 0xc4 : 0x138;
    if (!p) { snprintf(err, en, "That slot doesn't exist in this save."); return err; }
    uint8_t b[0x138];
    memcpy(b, p, (size_t)size);
    to_row(b, xd);
    if (!be16(b) || (int)be16(b) != species || be32(b + (xd ? 0x28 : 0x04)) != rnd || be32(b + (xd ? 0x24 : 0x14)) != trainer) {
        snprintf(err, en, "That Pokémon is no longer in that slot. Refresh and try again.");
        return err;
    }
    const unsigned shadow_id = be16(b + (xd ? 0xba : 0xd8));
    int shadow = 0;
    if (shadow_id) {
        if (xd) {
            const uint32_t dark = xd_section(k->plain, 0x54), record = dark + shadow_id * 0x48;
            shadow = !(shadow_id < 128 && record < XPACK_SIZE && (k->plain[record] >> 5) == 4);
        } else shadow = (int32_t)be32(b + 0xdc) >= 0;
    }
    const char* bad = tb_edit_apply(d, r, b, xd, shadow, e, changed, err, en);
    if (bad) return bad;
    k->changed = 1;   /* (the PC writes the card even when nothing moved) */
    if (*changed) {
        uint8_t stored[0x138];
        memcpy(stored, b, (size_t)size);
        to_stored(stored, xd);
        memcpy(p, stored, (size_t)size);
    }
    return NULL;
}

/* ------------------------------------------------------------------ trading between the games' saves (trade-convert.js)
 * A Pokémon of one game made the other's: read into one form (Colosseum's numbers), what the receiver can't take, and written
 * afresh from the fields (what no field is never travels, and no Shadow id). Checked against trade-convert.js by
 * launcher/test/trade-test.sh. */
typedef struct {
    int xd, species; uint32_t rnd, ot;
    uint8_t attest[4]; int met_location, met_level, ball, ot_gender;
    uint16_t ot_name[11], nick[11], nick_org[11];
    uint32_t exp; int level; uint32_t condition;
    struct { int id, pp, ups, shadow; } moves[4]; int nmoves;
    int item, hp, stats[6], evs[6], ivs[6], friendship;
    uint8_t contest[5], ranks[5]; int sheen, ribbon_spare, pokerus, egg, ability_slot, invalid, flag, markings, para1, amari, event, shadow_id, shadow_now;
    int ribbons[12];
} TradeMon;
static int move_to_colo(int xd, int id, int* shadow) { *shadow = shadow_move(xd, id); return *shadow ? 0 : move_to_colosseum(xd, id); }
static void units11(uint16_t* out, const uint8_t* b, int at) { for (int i = 0; i < 11; i++) out[i] = (uint16_t)be16(b + at + 2 * i); }

static void trade_read(int xd, const uint8_t* b, TradeMon* p)
{
    memset(p, 0, sizeof *p);
    p->xd = xd;
    int s = (int)be16(b);
    p->species = !xd ? s : s == 413 ? 464 : s == 414 ? 472 : s >= 415 && s <= 889 ? s - 2 : s;
    p->rnd = be32(b + (xd ? 0x28 : 0x04));
    memcpy(p->attest, b + (xd ? 0x34 : 0x08), 4);
    p->met_location = (int)be16(b + (xd ? 0x08 : 0x0c)); p->met_level = b[0x0e]; p->ball = b[0x0f]; p->ot_gender = b[0x10];
    p->ot = be32(b + (xd ? 0x24 : 0x14));
    units11(p->ot_name, b, xd ? 0x38 : 0x18); units11(p->nick, b, xd ? 0x4e : 0x2e); units11(p->nick_org, b, xd ? 0x64 : 0x44);
    p->exp = be32(b + (xd ? 0x20 : 0x5c)); p->level = b[xd ? 0x11 : 0x60]; p->condition = be32(b + (xd ? 0x2c : 0x74));
    const int move_at = xd ? 0x80 : 0x78;
    for (int i = 0; i < 4; i++) {
        const int id = (int)be16(b + move_at + 4 * i);
        if (!id) continue;
        int sh;
        p->moves[p->nmoves].id = move_to_colo(xd, id, &sh); p->moves[p->nmoves].shadow = sh;
        p->moves[p->nmoves].pp = b[move_at + 4 * i + 2]; p->moves[p->nmoves].ups = b[move_at + 4 * i + 3];
        p->nmoves++;
    }
    const uint32_t ribbons_word = xd ? be32(b + 0x7c) : 0;
    p->item = item_to_colosseum(xd, (int)be16(b + (xd ? 0x02 : 0x88)));
    p->hp = (int)be16(b + (xd ? 0x04 : 0x8a));
    for (int i = 0; i < 6; i++) {
        p->stats[i] = (int)be16(b + (xd ? 0x90 : 0x8c) + 2 * i); p->evs[i] = (int)be16(b + (xd ? 0x9c : 0x98) + 2 * i);
        p->ivs[i] = xd ? b[0xa8 + i] : (int)be16(b + 0xa4 + 2 * i);
    }
    p->friendship = (int)be16(b + (xd ? 0x06 : 0xb0));
    memcpy(p->contest, b + (xd ? 0xae : 0xb2), 5); memcpy(p->ranks, b + (xd ? 0xb3 : 0xb7), 5);
    p->sheen = b[xd ? 0x12 : 0xbc];
    for (int i = 0; i < 12; i++) p->ribbons[i] = xd ? (ribbons_word >> (31 - i)) & 1 : b[0xbd + i] != 0;
    p->ribbon_spare = xd ? (int)((ribbons_word >> 12) & 0xff) : b[0xc9];
    p->pokerus = b[xd ? 0x13 : 0xca];
    p->egg = xd ? (b[0x1d] & 0x80) != 0 : b[0xcb] != 0;
    p->ability_slot = xd ? (b[0x1d] >> 6) & 1 : b[0xcc] & 1;
    p->invalid = xd ? (b[0x1d] & 0x20) != 0 : b[0xcd] == 1;
    p->flag = b[xd ? 0x1a : 0xce]; p->markings = b[xd ? 0x14 : 0xcf];
    p->para1 = (int)be16(b + (xd ? 0x0c : 0xd2)); p->amari = (int)be16(b + (xd ? 0x0a : 0xd4));
    p->event = xd ? be32(b + 0x30) != 0 : b[0xfb] != 0;
    p->shadow_id = (int)be16(b + (xd ? 0xba : 0xd8));
    p->shadow_now = !xd && be16(b + 0xd8) != 0 && (int32_t)be32(b + 0xdc) >= 0;
}

/* what the receiver can't take: (code, text) lines, each code once */
static int trade_problems(const TradeMon* p, const TbReceiver* r, int to_xd, char code[][16], char text[][160], int max)
{
    int n = 0;
#define SAY(c, ...) do { int dup = 0; for (int q = 0; q < n; q++) dup |= !strcmp(code[q], c); if (!dup && n < max) { snprintf(code[n], 16, "%s", c); snprintf(text[n], 160, __VA_ARGS__); n++; } } while (0)
    if (p->egg) SAY("egg", "An egg can't be traded.");
    int zero = 0;
    for (int i = 0; i < 4; i++) zero |= !p->attest[i];
    if (p->invalid || zero) SAY("invalid", "This Pokémon's data is damaged.");
    if (p->shadow_now) SAY("shadow", "A Shadow Pokémon can't be traded until it's purified.");
    const int s = p->species;
    if (!s || s == 412) SAY("invalid", "This Pokémon's data is damaged.");
    else if ((s >= 252 && s <= 276) || s > 887) SAY("pack", "Pokémon from a Pokémon pack can't be traded: each launcher numbers them its own way.");
    else if (in_range(s, 792, 887) && !r->gen7_species) SAY("later-species", "The other player's game doesn't have Generation 7 Pokémon turned on.");
    else if (in_range(s, 520, 791) && !r->gen6_species) SAY("later-species", "The other player's game doesn't have Generation 5 and 6 Pokémon turned on.");
    else if (in_range(s, 413, 519) && !(to_xd && (s == 464 || s == 472)) && !r->later_species) SAY("later-species", "The other player's game doesn't have Generation 4 Pokémon turned on.");
    int nk = 0, later = 0, fairy = 0, gen6 = 0, gen7 = 0, odd = 0;
    for (int i = 0; i < p->nmoves; i++) {
        if (p->moves[i].shadow) continue;
        const int id = p->moves[i].id;
        nk++;
        later |= in_range(id, 358, 470); fairy |= id == 577 || id == 580 || id == 586 || id == 587 || id == 588 || id == 608 || id == 611;
        gen6 |= in_range(id, 471, 624); gen7 |= in_range(id, 625, 745); odd |= id > 745 || id < 1;
    }
    if (later && !r->later_moves) SAY("later-move", "It knows a Generation 4 move the other player's game doesn't have turned on.");
    if (fairy && !r->gen6_moves) SAY("move", "It knows a Fairy-type move, which trades don't carry: make it forget the move first.");
    else if (gen6 && !r->gen6_moves) SAY("later-move", "It knows a Generation 5 or 6 move the other player's game doesn't have turned on.");
    else if (gen7 && !r->gen7_moves) SAY("later-move", "It knows a Generation 7 move the other player's game doesn't have turned on.");
    else if (odd) SAY("move", "It knows a move the other game doesn't have.");
    if (!nk) SAY("no-moves", "It knows only Shadow moves: teach it another move first.");
    static const int HOLD[][2] = {{1, 51}, {63, 71}, {73, 81}, {83, 86}, {93, 98}, {103, 104}, {106, 111}, {133, 174}, {179, 225}, {254, 258}};
    int holdable = 0;
    for (size_t i = 0; i < sizeof HOLD / sizeof *HOLD; i++) holdable |= in_range(p->item, HOLD[i][0], HOLD[i][1]);
    if (p->item < 0) SAY("key-item", "It holds an item that can't be traded: take it off first.");
    else if (p->item && in_range(p->item, 0x224, 0x289)) { if (!r->later_items) SAY("later-item", "It holds a Generation 4 item the other player's game can't have: take it off first."); }
    else if (p->item && in_range(p->item, 0x2ec, 0x30f)) { if (!r->gen7_items) SAY("later-item", "It holds a Generation 7 item the other player's game can't have: take it off first."); }
    else if (p->item && in_range(p->item, 0x28a, 0x2eb)) { if (!r->gen6_items) SAY("later-item", "It holds a Generation 5 or 6 item the other player's game can't have: take it off first."); }
    else if (p->item && !holdable) SAY("item", "It holds an item the other game doesn't have: take it off first.");
    int evsum = 0, bad = 0;
    for (int i = 0; i < 6; i++) { evsum += p->evs[i]; bad |= p->ivs[i] > 31 || p->evs[i] > 255; }
    if (bad || evsum > 510) SAY("invalid", "This Pokémon's data is damaged.");
#undef SAY
    return n;
}

static void put_codes(uint8_t* b, int at, const uint16_t* codes, int count)
{
    int end = 0;
    while (end < 11 && codes[end]) end++;
    if (end > count - 1) end = count - 1;
    for (int i = 0; i < end; i++) put16(b + at + 2 * i, codes[i]);
}

static void trade_write(int xd, const TradeMon* p, uint8_t* b)
{
    memset(b, 0, xd ? 0xc4 : 0x138);
    put16(b, (unsigned)species_from_colosseum(xd, p->species));
    put32(b + (xd ? 0x28 : 0x04), p->rnd);
    memcpy(b + (xd ? 0x34 : 0x08), p->attest, 4);
    put16(b + (xd ? 0x08 : 0x0c), (unsigned)p->met_location);
    b[0x0e] = (uint8_t)p->met_level; b[0x0f] = (uint8_t)(p->ball >= 1 && p->ball <= BALLS ? p->ball : 4);
    b[0x10] = (uint8_t)p->ot_gender;
    put32(b + (xd ? 0x24 : 0x14), p->ot);
    put_codes(b, xd ? 0x38 : 0x18, p->ot_name, 11); put_codes(b, xd ? 0x4e : 0x2e, p->nick, 11); put_codes(b, xd ? 0x64 : 0x44, p->nick_org, 11);
    put32(b + (xd ? 0x20 : 0x5c), p->exp);
    b[xd ? 0x11 : 0x60] = (uint8_t)(p->level > 100 ? 100 : p->level);
    put32(b + (xd ? 0x2c : 0x74), p->condition);
    int k = 0;
    for (int i = 0; i < p->nmoves && k < 4; i++) {
        if (p->moves[i].shadow) continue;
        const int at = (xd ? 0x80 : 0x78) + 4 * k++;
        put16(b + at, (unsigned)(xd && p->moves[i].id >= 358 ? p->moves[i].id + 17 : p->moves[i].id));
        b[at + 2] = (uint8_t)p->moves[i].pp; b[at + 3] = (uint8_t)(p->moves[i].ups > 3 ? 3 : p->moves[i].ups);
    }
    const int item = p->item > 0 ? p->item : 0;
    put16(b + (xd ? 0x02 : 0x88), (unsigned)(xd && item >= 0x224 ? item + 0x2e : item));
    put16(b + (xd ? 0x04 : 0x8a), (unsigned)(p->hp < p->stats[0] ? p->hp : p->stats[0]));
    for (int i = 0; i < 6; i++) {
        put16(b + (xd ? 0x90 : 0x8c) + 2 * i, (unsigned)p->stats[i]); put16(b + (xd ? 0x9c : 0x98) + 2 * i, (unsigned)p->evs[i]);
        if (xd) b[0xa8 + i] = (uint8_t)(p->ivs[i] & 0x1f); else put16(b + 0xa4 + 2 * i, (unsigned)(p->ivs[i] & 0x1f));
    }
    put16(b + (xd ? 0x06 : 0xb0), (unsigned)(p->friendship > 255 ? 255 : p->friendship));
    memcpy(b + (xd ? 0xae : 0xb2), p->contest, 5); memcpy(b + (xd ? 0xb3 : 0xb7), p->ranks, 5);
    b[xd ? 0x12 : 0xbc] = (uint8_t)p->sheen;
    if (xd) {
        uint32_t word = (uint32_t)(p->ribbon_spare & 0xff) << 12;
        for (int i = 0; i < 12; i++) if (p->ribbons[i]) word |= 1u << (31 - i);
        put32(b + 0x7c, word);
    } else {
        for (int i = 0; i < 12; i++) b[0xbd + i] = p->ribbons[i] ? 1 : 0;
        b[0xc9] = (uint8_t)p->ribbon_spare;
    }
    b[xd ? 0x13 : 0xca] = (uint8_t)p->pokerus;
    if (xd) b[0x1d] = p->ability_slot ? 0x40 : 0; else b[0xcc] = p->ability_slot ? 1 : 0;
    b[xd ? 0x1a : 0xce] = (uint8_t)p->flag;
    b[xd ? 0x14 : 0xcf] = (uint8_t)p->markings;
    b[xd ? 0x15 : 0xd0] = 0xff;
    put16(b + (xd ? 0x0c : 0xd2), (unsigned)p->para1); put16(b + (xd ? 0x0a : 0xd4), (unsigned)p->amari);
    if (!xd) put32(b + 0xdc, (uint32_t)-100);
    put32(b + (xd ? 0x30 : 0xf8), p->event ? 1 : 0);
}

int tb_trade_convert(int from_xd, const uint8_t* bytes, const TbReceiver* r, int to_xd, uint8_t* out, char problems[][160], int max)
{
    TradeMon p;
    trade_read(from_xd, bytes, &p);
    char code[8][16], text[8][160];
    const int n = trade_problems(&p, r, to_xd, code, text, 8);
    for (int i = 0; i < n && i < max; i++) snprintf(problems[i], 160, "%s", text[i]);
    if (n) return n;
    trade_write(to_xd, &p, out);
    return 0;
}

/* the Pokémon at a place of the newest copy, as a row (0xC4 / 0x138 bytes, forms as their rows): its size, 0 for an empty slot or none */
int tb_card_get(TbCard* c, int area, int box, int slot, uint8_t* out)
{
    const uint8_t* p = card_slot(c, &c->copy[0], area, box, slot);
    const int size = c->xd ? 0xc4 : 0x138;
    if (!p || !be16(p)) return 0;
    memcpy(out, p, (size_t)size);
    to_row(out, c->xd);
    return size;
}
int tb_card_nbox(const TbCard* c) { return c->banks[c->nbank - 1].first + c->banks[c->nbank - 1].count; }

/* ------------------------------------------------------------------ taking a Pokémon out of a save and giving one (save-pokemon.js takeFrom, restoreTo, firstFree) */
/* the place that holds this Pokémon in a copy (the given one first, else the first that does): 1 and where */
static uint8_t* card_find(TbCard* c, TbCopy* k, int area, int box, int slot, int species, uint32_t rnd, uint32_t trainer, int* fa, int* fb, int* fs)
{
    const int xd = c->xd, size = xd ? 0xc4 : 0x138, boxes = c->banks[c->nbank - 1].first + c->banks[c->nbank - 1].count;
    for (int pass = 0; pass < 2; pass++)
        for (int a = 0; a < 2; a++)
            for (int b = 0; b < (a ? boxes : 1); b++)
                for (int s = 0; s < (a ? TB_BOX : TB_PARTY); s++) {
                    if (!pass && !(a == area && (a == 0 || b == box) && s == slot)) continue;
                    uint8_t* p = card_slot(c, k, a, b, s);
                    if (!p) continue;
                    uint8_t t[0x138];
                    memcpy(t, p, (size_t)size);
                    to_row(t, xd);
                    if ((int)be16(t) == species && be32(t + (xd ? 0x28 : 0x04)) == rnd && be32(t + (xd ? 0x24 : 0x14)) == trainer) { *fa = a; *fb = b; *fs = s; return p; }
                }
    return NULL;
}

/* Out of every copy that has it (a party's later members move up, a box's slot is left empty; XD's record for a purified Shadow says it
 * is traded away). 1: taken from the newest copy too, with its bytes as a row; 0: not there (err says why) */
int tb_card_take(TbCard* c, int area, int box, int slot, int species, uint32_t rnd, uint32_t trainer, uint8_t* out, char* err, size_t en)
{
    const int xd = c->xd, size = xd ? 0xc4 : 0x138;
    int newest = 0;
    for (int i = 0; i < c->ncopy; i++) {
        TbCopy* k = &c->copy[i];
        int fa, fb, fs;
        uint8_t* p = card_find(c, k, area, box, slot, species, rnd, trainer, &fa, &fb, &fs);
        if (!p) continue;
        const unsigned shadow_id = be16(p + (xd ? 0xba : 0xd8));
        if (shadow_id && !(xd ? shadow_id <= 0x53 : (shadow_id >= 1 && shadow_id <= 0x60))) {
            snprintf(err, en, "This Pokémon came in as a Shadow Pokémon of another save: it can't be traded here yet.");
            return 0;
        }
        if (i == 0) { memcpy(out, p, (size_t)size); to_row(out, xd); newest = 1; }
        if (fa == 0) {
            uint8_t* first = card_slot(c, k, 0, 0, 0);
            memmove(p, p + size, (size_t)(first + TB_PARTY * size - (p + size)));
            memset(first + (TB_PARTY - 1) * size, 0, (size_t)size);
        } else memset(p, 0, (size_t)size);
        if (xd && shadow_id) {
            uint8_t* rec = k->plain + xd_section(k->plain, 0x54) + shadow_id * 0x48;
            const uint32_t word = (be32(rec) & ~(7u << 15)) | (5u << 15);
            put32(rec, word);
            rec[0x11] = 0;
        }
        k->changed = 1;
    }
    if (!newest) snprintf(err, en, "That Pokémon isn't in the save any more.");
    return newest;
}

/* Into every copy, in its first free place (the party first, then the boxes in order). 1: given (where, from the newest copy);
 * 2: the newest copy has it already; 0: no room (or no copy has a free place) */
int tb_card_give(TbCard* c, const uint8_t* bytes, int* area, int* box, int* slot)
{
    const int xd = c->xd, size = xd ? 0xc4 : 0x138, boxes = c->banks[c->nbank - 1].first + c->banks[c->nbank - 1].count;
    uint8_t row[0x138];
    memcpy(row, bytes, (size_t)size);
    const int species = (int)be16(row);
    const uint32_t rnd = be32(row + (xd ? 0x28 : 0x04)), trainer = be32(row + (xd ? 0x24 : 0x14));
    int result = 0;
    for (int i = 0; i < c->ncopy; i++) {
        TbCopy* k = &c->copy[i];
        int fa, fb, fs;
        if (card_find(c, k, 0, 0, 0, species, rnd, trainer, &fa, &fb, &fs)) { if (i == 0) return 2; continue; }
        uint8_t* free_at = NULL;
        int ga = 0, gb = 0, gs = 0;
        for (int a = 0; a < 2 && !free_at; a++)
            for (int b = 0; b < (a ? boxes : 1) && !free_at; b++)
                for (int s = 0; s < (a ? TB_BOX : TB_PARTY) && !free_at; s++) {
                    uint8_t* p = card_slot(c, k, a, b, s);
                    if (p && !be16(p)) { free_at = p; ga = a; gb = b; gs = s; }
                }
        if (!free_at) { if (i == 0) return 0; continue; }
        uint8_t stored[0x138];
        memcpy(stored, row, (size_t)size);
        to_stored(stored, xd);
        memcpy(free_at, stored, (size_t)size);
        k->changed = 1;
        if (i == 0) { *area = ga; *box = gb; *slot = gs; result = 1; }
    }
    return result;
}

/* ------------------------------------------------------------------ a trade's arrival (online-trades.js tradeEvolution, arrival-show.js arrivalLines)
 * What the PC launcher sends the running game when a traded Pokémon is in the save, as the text of the game's "arrive" command
 * (host/shadowtrade.c): its place, who it is, whether it evolves by this trade, and the lines the notice and the card show. On
 * the Switch it is put in a file the game reads at its start (patch 99i). Checked against the PC's by launcher/test/arrival-test.sh. */
/* the trade evolutions by Colosseum's species: item (0 any), into, and the species it must be traded for (0 any) */
static const int TRADE_EVO[][4] = {
    {61, 187, 186, 0}, {64, 0, 65, 0}, {67, 0, 68, 0}, {75, 0, 76, 0}, {79, 187, 199, 0}, {93, 0, 94, 0}, {95, 199, 208, 0}, {117, 201, 230, 0},
    {123, 199, 212, 0}, {137, 218, 233, 0}, {328, 0x2a2, 329, 0}, {373, 192, 374, 0}, {373, 193, 375, 0},
    {112, 617, 490, 0}, {125, 570, 492, 0}, {126, 597, 493, 0}, {233, 567, 500, 0}, {362, 623, 503, 0},
    {551, 0, 552, 0}, {559, 0, 560, 0}, {614, 0, 615, 642}, {642, 0, 643, 614}, {708, 0x2a4, 709, 0}, {710, 0x2a3, 711, 0},
    {734, 0, 735, 0}, {736, 0, 737, 0}, {767, 0, 770, 0}, {768, 0, 771, 0}, {769, 0, 772, 0}, {786, 0, 787, 0} };

/* what the bytes (game from_xd's) evolve into by a trade for the Pokémon `partner` (the same game's bytes, or NULL): Colosseum's number, or 0 */
int tb_trade_evolution(int xd, const uint8_t* bytes, const uint8_t* partner)
{
    TradeMon p;
    trade_read(xd, bytes, &p);
    if (p.item == 195 || p.egg || p.shadow_now) return 0;
    int with = 0;
    if (partner) { TradeMon q; trade_read(xd, partner, &q); with = q.species; }
    for (size_t i = 0; i < sizeof TRADE_EVO / sizeof *TRADE_EVO; i++) {
        if (TRADE_EVO[i][0] != p.species) continue;
        if ((!TRADE_EVO[i][1] || TRADE_EVO[i][1] == p.item) && (!TRADE_EVO[i][3] || TRADE_EVO[i][3] == with)) return TRADE_EVO[i][2];
    }
    return 0;
}

static void show_put(char* out, size_t n, const char* key, const char* value)
{
    char v[96];
    size_t k = 0;
    for (const char* c = value; *c && k < 80; c++) v[k++] = *c == '\r' || *c == '\n' ? ' ' : *c;
    v[k] = 0;
    while (k && v[k - 1] == ' ') v[--k] = 0;
    const char* s = v;
    while (*s == ' ') s++;
    const size_t at = strlen(out);
    snprintf(out + at, n - at, "show %s %s\n", key, s);
}
static void show_int(char* out, size_t n, const char* key, long long v) { char b[24]; snprintf(b, sizeof b, "%lld", v); show_put(out, n, key, b); }
static void show_list(char* out, size_t n, const char* key, const int* v, int count)
{
    char b[96]; size_t at = 0;
    for (int i = 0; i < count; i++) at += (size_t)snprintf(b + at, sizeof b - at, "%s%d", i ? " " : "", v[i]);
    show_put(out, n, key, b);
}
static const char* ability_name(const TbSpecies* sp, int slot)
{
    const char* name = NULL;
    for (int a = 0; sp && a < sp->nab; a++) { if (sp->ab[a].slot == slot) return sp->ab[a].name; if (!name) name = sp->ab[a].name; }
    return name;
}
static void utf8_of(const uint16_t* u, char* out, size_t n)
{
    size_t o = 0;
    for (int i = 0; i < 11 && u[i]; i++) {
        const unsigned c = u[i];
        if (c < 0x80) { if (o + 1 < n) out[o++] = (char)c; }
        else if (c < 0x800) { if (o + 2 < n) { out[o++] = (char)(0xc0 | c >> 6); out[o++] = (char)(0x80 | (c & 63)); } }
        else if (o + 3 < n) { out[o++] = (char)(0xe0 | c >> 12); out[o++] = (char)(0x80 | ((c >> 6) & 63)); out[o++] = (char)(0x80 | (c & 63)); }
    }
    out[o] = 0;
}

/* The command's whole text for the Pokémon `bytes` (as the game that got it keeps it, row form), now at the place: ends with a newline.
 * from: "your XD save"; partner: what it was traded for (that game's bytes, row), or NULL. kind is "local". */
void tb_arrival_command(const TbData* d, const char id_hex[17], int xd, const uint8_t* bytes, int area, int box, int slot, const char* from,
                        const uint8_t* partner, char* out, size_t n)
{
    TradeMon p;
    trade_read(xd, bytes, &p);
    const int into_c = tb_trade_evolution(xd, bytes, partner);
    const int into_g = into_c ? species_from_colosseum(xd, into_c) : 0;
    uint32_t partner_raw = partner ? be16(partner) : 0;
    snprintf(out, n, "id %s\narrive %s %d %d %x %x %x %d\n", id_hex, area ? "box" : "party", box, slot, be16(bytes), p.rnd, p.ot, into_g ? 1 : 0);
    if (into_g && partner_raw) { const size_t at = strlen(out); snprintf(out + at, n - at, "partner %x\n", partner_raw); }
    const TbSpecies* sp = tb_species_any(d, p.species);
    char name[80], nick[64], text[96];
    if (sp) snprintf(name, sizeof name, "%s", sp->name); else snprintf(name, sizeof name, "#%d", p.species);
    utf8_of(p.nick, nick, sizeof nick);
    show_put(out, n, "kind", "local");
    show_put(out, n, "from", from[0] ? from : "Trainer");
    show_put(out, n, "nickname", nick[0] ? nick : name);
    show_put(out, n, "species", name);
    show_int(out, n, "level", p.level);
    const int ratio = sp ? sp->gender : -1;
    show_put(out, n, "gender", ratio < 0 ? "-" : gender_of(p.rnd, ratio) ? (gender_of(p.rnd, ratio) == 'F' ? "F" : gender_of(p.rnd, ratio) == 'M' ? "M" : "-") : "-");
    show_int(out, n, "shiny", is_shiny_of(p.ot, p.rnd));
    if (p.shadow_now) show_int(out, n, "shadow", 1);
    const int nature = (int)(p.rnd % 25);
    show_put(out, n, "nature", TB_NATURES[nature]);
    int up, down;
    if (nature_effect(nature, &up, &down)) snprintf(text, sizeof text, "%d %d", up, down); else snprintf(text, sizeof text, "0 0");
    show_put(out, n, "nature-effect", text);
    const char* ab = ability_name(sp, p.ability_slot);
    show_put(out, n, "ability", ab ? ab : "?");
    const TbItem* it = p.item > 0 ? tb_item_any(d, p.item) : NULL;
    if (p.item < 0) snprintf(text, sizeof text, "A key item");
    else if (p.item) snprintf(text, sizeof text, "%s", it ? it->name : "Item #?");
    else snprintf(text, sizeof text, "Nothing");
    if (p.item > 0 && !it) snprintf(text, sizeof text, "Item #%d", p.item);
    show_put(out, n, "item", text);
    snprintf(text, sizeof text, "%s%s%s", sp ? sp->types[0] : "", sp && sp->types[1][0] ? " " : "", sp ? sp->types[1] : "");
    show_put(out, n, "types", text);
    show_int(out, n, "hp", p.hp);
    show_list(out, n, "stats", p.stats, 6); show_list(out, n, "ivs", p.ivs, 6); show_list(out, n, "evs", p.evs, 6);
    char ot[40];
    utf8_of(p.ot_name, ot, sizeof ot);
    snprintf(text, sizeof text, "%s %05u", ot[0] ? ot : "?", p.ot & 0xffff);
    show_put(out, n, "ot", text);
    int shown = 0;
    for (int i = 0; i < p.nmoves && shown < 4; i++) {
        if (p.moves[i].shadow) continue;
        const TbMove* mv = tb_move_any(d, p.moves[i].id);
        const int most = mv && mv->pp ? mv->pp * (5 + p.moves[i].ups) / 5 : p.moves[i].pp;
        char nm[40]; snprintf(nm, sizeof nm, "%.24s", mv ? mv->name : "");
        if (!mv) snprintf(nm, sizeof nm, "Move #%d", p.moves[i].id);
        const size_t at = strlen(out);
        snprintf(out + at, n - at, "show move %s|%.12s|%d|%d\n", nm, mv && mv->type[0] ? mv->type : "Normal", p.moves[i].pp, most);
        shown++;
    }
    if (into_c) {
        const TbSpecies* to = tb_species_any(d, into_c);
        char nm[80];
        if (to) snprintf(nm, sizeof nm, "%s", to->name); else snprintf(nm, sizeof nm, "#%d", into_c);
        show_put(out, n, "evolved-species", nm);
        const TbSpecies* ts = to && to->types[0][0] ? to : sp;
        snprintf(text, sizeof text, "%s%s%s", ts ? ts->types[0] : "", ts && ts->types[1][0] ? " " : "", ts ? ts->types[1] : "");
        show_put(out, n, "evolved-types", text);
        if (to) {
            TbSet s; memset(&s, 0, sizeof s);
            s.nature = (int16_t)nature;
            for (int i = 0; i < 6; i++) { s.ivs[i] = (int16_t)p.ivs[i]; s.evs[i] = (int16_t)p.evs[i]; }
            int st[6];
            tb_stats(to->stats, &s, p.level, st);
            show_list(out, n, "evolved-stats", st, 6);
            int hp = p.hp + st[0] - p.stats[0];
            hp = hp > st[0] ? st[0] : hp;
            show_int(out, n, "evolved-hp", hp < 1 ? 1 : hp);
            const char* ta = ability_name(to, p.ability_slot);
            if (ta) show_put(out, n, "evolved-ability", ta);
        }
    }
}

/* ------------------------------------------------------------------ import from a GBA save (save-import.js, gen3-save.js)
 * A Ruby, Sapphire, Emerald, FireRed or LeafGreen save is read (never written), its party and PC boxes shown, and one Pokémon picked
 * is made the game's as a trade makes one (trade_write). The Pokémon read is TradeMon's form, as save-import.js's fromGba makes it. Checked
 * against save-import.js by launcher/test/import-test.sh. */
#define G3_SAVE 0x20000
#define G3_SLOT 0xE000
#define G3_SECTION 0x1000
static const int G3_SIZES[14] = {3884, 3968, 3968, 3968, 3848, 3968, 3968, 3968, 3968, 3968, 3968, 3968, 3968, 2000};

static unsigned g3_checksum(const uint8_t* d, int size)
{
    uint32_t sum = 0;
    for (int i = 0; i + 3 < size; i += 4) sum += le32(d + i);
    return ((sum >> 16) + sum) & 0xffff;
}
/* a slot's sections by id (offsets into the file) and its counter; 0 unless every section is there and intact */
static int g3_slot(const uint8_t* f, int slot, int at[14], uint32_t* counter)
{
    for (int k = 0; k < 14; k++) at[k] = -1;
    int have_counter = 0;
    for (int k = 0; k < 14; k++) {
        const int base = slot * G3_SLOT + k * G3_SECTION;
        const unsigned id = le16(f + base + 0xff4);
        if (le32(f + base + 0xff8) != 0x08012025 || id >= 14 || at[id] >= 0) return 0;
        if (g3_checksum(f + base, G3_SIZES[id]) != le16(f + base + 0xff6)) return 0;
        const uint32_t c = le32(f + base + 0xffc);
        if (!have_counter) { *counter = c; have_counter = 1; } else if (c != *counter) return 0;
        at[id] = base;
    }
    return 1;
}
static void g3_name(const uint8_t* b, int n, char* out)   /* gen3-save.js text: letters, digits and a few marks */
{
    int o = 0;
    for (int i = 0; i < n && b[i] != 0xff; i++) {
        const int c = b[i];
        out[o++] = c >= 0xbb && c <= 0xd4 ? (char)(65 + c - 0xbb) : c >= 0xd5 && c <= 0xee ? (char)(97 + c - 0xd5) : c >= 0xa1 && c <= 0xaa ? (char)(48 + c - 0xa1)
            : c == 0 ? ' ' : c == 0xad ? '.' : c == 0xae ? '-' : c == 0xb4 ? '\'' : '?';
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
}

static void gba_text(uint16_t* out, const uint8_t* b, int count, int language)
{
    const uint16_t* t = language == 1 ? GBA_JAPANESE : GBA_WESTERN;
    memset(out, 0, 11 * sizeof *out);
    for (int i = 0; i < count && i < 10 && b[i] != 0xff; i++) out[i] = t[b[i]];
}

/* save-import.js judge's cap on effort values (a cheat, or Diamond and Pearl's Pomeg glitch): over 510 in all, each is scaled down in proportion.
 * One copy for every import (GBA here, DS and 3DS in save/importds.c); the caller recomputes the stats and words the note. */
int tb_cap_evs(int evs[6])
{
    int total = 0;
    for (int i = 0; i < 6; i++) total += evs[i];
    if (total <= 510) return 0;
    for (int i = 0; i < 6; i++) evs[i] = (int)((long long)evs[i] * 510 / total);
    return total;
}

/* what a Pokémon read has worked out afresh (save-import.js finish): its level from its experience, its stats, full HP, its PP kept in bounds */
static void import_finish(const TbData* d, TradeMon* p)
{
    const TbSpecies* sp = tb_species_any(d, p->species);
    if (!sp || sp->growth < 0) return;
    int level = 1;
    while (level < 100 && exp_at(sp->growth, level + 1) <= p->exp) level++;
    p->level = level;
    int up, down;
    const int eff = nature_effect((int)(p->rnd % 25), &up, &down);
    for (int i = 0; i < 6; i++) {
        const int core = (2 * sp->stats[i] + p->ivs[i] + p->evs[i] / 4) * level / 100;
        if (i == 0) { p->stats[0] = sp->national == 292 ? 1 : core + level + 10; continue; }
        const int v = core + 5;
        p->stats[i] = eff && up == i ? v * 11 / 10 : eff && down == i ? v * 9 / 10 : v;
    }
    p->hp = p->stats[0];
    for (int i = 0; i < p->nmoves; i++) {
        const TbMove* mv = tb_move_any(d, p->moves[i].id);
        const int max = mv ? mv->pp * (5 + p->moves[i].ups) / 5 : 0;
        if (p->moves[i].pp > max) p->moves[i].pp = max;
    }
}

/* one GBA Pokémon (80 bytes in a box, 100 in the party) as TradeMon; 0 when it can't be read at all */
static void import_gba(const TbData* d, const uint8_t* raw, int len, TradeMon* p)
{
    memset(p, 0, sizeof *p);
    const uint32_t pers = le32(raw), ot = le32(raw + 4), key = pers ^ ot;
    const char* order = G3_ORDERS[pers % 24];
    uint8_t plain[48];
    for (int i = 0; i < 48; i += 4) { const uint32_t v = le32(raw + 0x20 + i) ^ key; plain[i] = (uint8_t)v; plain[i + 1] = (uint8_t)(v >> 8); plain[i + 2] = (uint8_t)(v >> 16); plain[i + 3] = (uint8_t)(v >> 24); }
    const uint8_t *g = plain + (strchr(order, 'G') - order) * 12, *a = plain + (strchr(order, 'A') - order) * 12,
                  *e = plain + (strchr(order, 'E') - order) * 12, *m = plain + (strchr(order, 'M') - order) * 12;
    unsigned sum = 0;
    for (int i = 0; i < 48; i += 2) sum = (sum + le16(plain + i)) & 0xffff;
    const int flags = raw[0x13], language = raw[0x12];
    const unsigned origins = le16(m + 2);
    const uint32_t iv_word = le32(m + 4), ribbons = le32(m + 8);
    static const int LANG[9][2] = {{0, 0}, {1, 1}, {2, 2}, {3, 4}, {3, 5}, {3, 3}, {0, 0}, {3, 6}, {2, 8}};
    static const int VERSION[16] = {0, 8, 9, 10, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11};
    const int region = language <= 8 ? LANG[language][0] : 0, lang = language <= 8 ? LANG[language][1] : 0;
    const int species = (int)le16(g), pp_bonuses = g[8];
    p->xd = 0; p->species = species; p->rnd = pers;
    p->attest[0] = (uint8_t)VERSION[(origins >> 7) & 15]; p->attest[1] = 3; p->attest[2] = (uint8_t)region; p->attest[3] = (uint8_t)lang;
    p->met_location = m[1]; p->met_level = (int)(origins & 0x7f); p->ball = (int)((origins >> 11) & 15); p->ot_gender = (int)(origins >> 15); p->ot = ot;
    gba_text(p->ot_name, raw + 0x14, 7, lang); gba_text(p->nick, raw + 8, 10, lang);
    memcpy(p->nick_org, p->nick, sizeof p->nick_org);
    p->exp = le32(g + 4);
    p->level = len >= 100 ? raw[0x54] : 0;
    p->condition = len >= 100 ? le32(raw + 0x50) & 0xfffff000u : 0;
    for (int i = 0; i < 4; i++) {
        const int id = (int)le16(a + 2 * i);
        if (!id) continue;
        p->moves[p->nmoves].id = id; p->moves[p->nmoves].pp = a[8 + i]; p->moves[p->nmoves].ups = (pp_bonuses >> (2 * i)) & 3; p->moves[p->nmoves].shadow = 0;
        p->nmoves++;
    }
    p->item = (int)le16(g + 2);
    const int ev_at[6] = {0, 1, 2, 4, 5, 3}, iv_shift[6] = {0, 5, 10, 20, 25, 15};
    for (int i = 0; i < 6; i++) { p->evs[i] = e[ev_at[i]]; p->ivs[i] = (int)((iv_word >> iv_shift[i]) & 31); }
    p->friendship = g[9];
    for (int i = 0; i < 5; i++) { p->contest[i] = e[6 + i]; p->ranks[i] = (uint8_t)((ribbons >> (3 * i)) & 7); }
    p->sheen = e[11];
    for (int i = 0; i < 12; i++) p->ribbons[i] = (int)((ribbons >> (15 + i)) & 1);
    p->ribbon_spare = (int)((ribbons >> 27) & 15);
    p->pokerus = m[0];
    p->egg = ((iv_word >> 30) & 1) || (flags & 4) || species == 412;
    p->ability_slot = (int)(iv_word >> 31);
    p->invalid = (flags & 1) || sum != le16(raw + 0x1c);
    p->flag = flags >> 3; p->markings = raw[0x1b]; p->para1 = (int)le16(g + 10); p->amari = (int)le16(raw + 0x1e);
    p->event = (int)(ribbons >> 31);
    if (!in_range(species, 1, 251) && !in_range(species, 277, 411) && species != 412) p->invalid = 1;
    import_finish(d, p);
}

/* ---- the file */
#define IMP_MAX_BOX 14
typedef struct TbImportMon TbImportMon;
struct TbImportMon { int present, species, level, egg, damaged; char name[12]; TradeMon p; };
struct TbImport {
    int kind;                       /* 0 GBA */
    char game[32], trainer[16], boxname[IMP_MAX_BOX][12];
    int nparty, nbox;
    TbImportMon party[6], box[IMP_MAX_BOX][30];
};

static void import_fill(const TbData* d, TbImportMon* m, const uint8_t* raw, int len)
{
    memset(m, 0, sizeof *m);
    if (!(le32(raw) || le32(raw + 4))) return;
    m->present = 1;
    import_gba(d, raw, len, &m->p);
    m->species = m->p.species; m->level = m->p.level; m->egg = m->p.egg; m->damaged = m->p.invalid;
    int n = 0;
    for (int i = 0; i < 10 && m->p.nick[i]; i++) m->name[n++] = m->p.nick[i] < 0x7f ? (char)m->p.nick[i] : '?';
    m->name[n] = 0;
}

TbImport* tb_import_open(const TbData* d, const char* file, char* why, size_t why_n)
{
    FILE* f = fopen(file, "rb");
    if (!f) { snprintf(why, why_n, "Can't read the file."); return NULL; }
    uint8_t* buf = malloc(G3_SAVE + 0x200);
    const size_t len = buf ? fread(buf, 1, G3_SAVE + 0x200, f) : 0;
    fclose(f);
    if (!buf || len < G3_SAVE || len > G3_SAVE + 0x100) { free(buf); snprintf(why, why_n, "That isn't a GBA save (Ruby, Sapphire, Emerald, FireRed, LeafGreen): it's the wrong size."); return NULL; }
    int at[2][14], ok[2];
    uint32_t cnt[2] = {0, 0};
    for (int s = 0; s < 2; s++) ok[s] = g3_slot(buf, s, at[s], &cnt[s]);
    if (!ok[0] && !ok[1]) { free(buf); snprintf(why, why_n, "That isn't a Pokémon Ruby, Sapphire, Emerald, FireRed or LeafGreen save, or it's damaged."); return NULL; }
    const int live = ok[0] && ok[1] ? (cnt[1] > cnt[0] ? 1 : 0) : ok[1] ? 1 : 0;
    const uint8_t* sb2 = buf + at[live][0];
    uint8_t* sb1 = malloc(0xf80 * 4);
    for (int k = 0; k < 4; k++) memcpy(sb1 + k * 0xf80, buf + at[live][1 + k], 0xf80);
    uint8_t* storage = malloc(0x20000);
    int sl = 0;
    for (int id = 5; id <= 13; id++) { memcpy(storage + sl, buf + at[live][id], (size_t)G3_SIZES[id]); sl += G3_SIZES[id]; }
    /* which game (gen3-save.js gameOf) */
    const uint32_t code = le32(sb2 + 0xac), money = le32(sb1 + 0x490);
    const int frlg = code == 1, rs = code == 0 || (code != 1 && money <= 999999 && (money ^ code) > 999999);
    const int party_count_at = frlg ? 0x34 : 0x234, party_at = frlg ? 0x38 : 0x238;
    TbImport* im = calloc(1, sizeof *im);
    snprintf(im->game, sizeof im->game, "%s", frlg ? "FireRed/LeafGreen" : rs ? "Ruby/Sapphire" : "Emerald");
    g3_name(sb2, 8, im->trainer);
    const int count = sb1[party_count_at] < 6 ? sb1[party_count_at] : 6;
    for (int i = 0; i < count; i++) {
        const uint8_t* raw = sb1 + party_at + i * 100;
        if (le32(raw) || le32(raw + 4)) import_fill(d, &im->party[im->nparty++], raw, 100);
    }
    im->nbox = IMP_MAX_BOX;
    for (int b = 0; b < IMP_MAX_BOX; b++) {
        g3_name(storage + 4 + 14 * 30 * 80 + b * 9, 9, im->boxname[b]);
        for (int i = 0; i < 30; i++) import_fill(d, &im->box[b][i], storage + 4 + (b * 30 + i) * 80, 80);
    }
    free(sb1); free(storage); free(buf);
    return im;
}
void tb_import_free(TbImport* im) { free(im); }

/* ---- what a file shows, and what a game can take of it */
const char* tb_import_game(const TbImport* im) { return im->game; }
const char* tb_import_trainer(const TbImport* im) { return im->trainer; }
int tb_import_nparty(const TbImport* im) { return im->nparty; }
int tb_import_nbox(const TbImport* im) { return im->nbox; }
const char* tb_import_boxname(const TbImport* im, int b) { return im->boxname[b]; }
int tb_import_peek(const TbImport* im, int area, int box, int slot, TbImportInfo* out)
{
    const TbImportMon* m = area == 0 ? (slot < im->nparty ? &im->party[slot] : NULL) : (box < im->nbox && slot < 30 ? &im->box[box][slot] : NULL);
    if (!m || !m->present) return 0;
    out->species = m->species; out->level = m->level; out->egg = m->egg; out->damaged = m->damaged;
    snprintf(out->name, sizeof out->name, "%s", m->name);
    return 1;
}

static const char* import_problem_text(const char* code, const char* fallback)
{
    static const struct { const char* code; const char* text; } T[] = {
        {"egg", "Eggs can't come over: hatch it first."}, {"invalid", "This Pokémon's data is damaged."},
        {"later-species", "It's a Generation 4 Pokémon: turn on Generation 4 Pokémon to bring it."},
        {"later-move", "It knows a Generation 4 move: turn on Generation 4 Pokémon to bring it."},
        {"move", "It knows a move the game doesn't have."}, {"no-moves", "It knows no moves."}, {"pack", "This Pokémon's data is damaged."}};
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(code, T[i].code)) return T[i].text;
    return fallback;
}

/* The Pokémon as the receiving game would take it (save-import.js judge): the number of problems (0: out holds its bytes, 0xC4 for XD, 0x138),
 * and what comes with a changed Pokémon as notes. */
int tb_import_judge(const TbData* d, const TbImport* im, int area, int box, int slot, const TbReceiver* r, int to_xd, uint8_t* out,
                    char problems[][160], int max, char notes[][160], int* nnotes)
{
    TbImportInfo info;
    *nnotes = 0;
    if (!tb_import_peek(im, area, box, slot, &info)) return 0;
    TradeMon p = (area == 0 ? &im->party[slot] : &im->box[box][slot])->p;
    int n = 0;
#define NOTE(...) do { if (*nnotes < 4) snprintf(notes[(*nnotes)++], 160, __VA_ARGS__); } while (0)
    const int total = tb_cap_evs(p.evs);
    if (total) {
        import_finish(d, &p);
        NOTE("Its effort values add up to %d, more than the 510 the games allow: they're lowered to 510, and its stats with them.", total);
    }
    char code[8][16], text[8][160];
    const int found = trade_problems(&p, r, to_xd, code, text, 8);
    int item_gone = 0;
    for (int i = 0; i < found; i++) {
        if (!strcmp(code[i], "item") || !strcmp(code[i], "key-item") || !strcmp(code[i], "later-item")) {
            item_gone = 1;
            if (strcmp(code[i], "later-item")) NOTE("It comes without its held item: the game doesn't have it.");
            else NOTE(p.item >= 0x2ec ? "It comes without its held item: a Generation 7 item needs Sun and Moon battle rules."
                    : p.item >= 0x28a ? "It comes without its held item: a Generation 5 or 6 item needs X and Y battle rules."
                    : "It comes without its held item: a Generation 4 item needs Diamond and Pearl battle rules.");
            continue;
        }
        /* the Generation 5 to 7 Pokémon and moves say which setting brings them */
        const char* says[3] = {NULL, NULL, NULL};
        int ns = 0;
        if (!strcmp(code[i], "later-species") && in_range(p.species, 792, 887)) says[ns++] = "It's a Generation 7 Pokémon: turn on Generation 7 Pokémon to bring it.";
        else if (!strcmp(code[i], "later-species") && in_range(p.species, 494 + 26, 721 + 26)) says[ns++] = "It's a Generation 5 or 6 Pokémon: turn on Generation 5 and 6 Pokémon to bring it.";
        else if (!strcmp(code[i], "later-move")) {
            int g4 = 0, g6 = 0, g7 = 0;
            for (int k = 0; k < p.nmoves; k++) { const int id = p.moves[k].id; g4 |= id >= 358 && id < 471; g6 |= in_range(id, 471, 624); g7 |= in_range(id, 625, 745); }
            if (g4 && !r->later_moves) says[ns++] = "It knows a Generation 4 move: turn on Generation 4 Pokémon to bring it.";
            if (g6 && !r->gen6_moves) says[ns++] = "It knows a Generation 5 or 6 move: turn on Generation 5 and 6 Pokémon to bring it.";
            if (g7 && !r->gen7_moves) says[ns++] = "It knows a Generation 7 move: turn on Generation 7 Pokémon to bring it.";
        } else says[ns++] = import_problem_text(code[i], text[i]);
        for (int q = 0; q < ns; q++) {
            int dup = 0;
            for (int k = 0; k < n; k++) dup |= !strcmp(problems[k], says[q]);
            if (!dup && n < max) snprintf(problems[n++], 160, "%s", says[q]);
        }
    }
    if (item_gone) p.item = 0;
    if (!n) trade_write(to_xd, &p, out);
#undef NOTE
    return n;
}

/* the file as the Pokémon page shows a save (its party and boxes), to look through before one is picked */
static void import_mon(TbMon* m, const TbImportMon* im)
{
    memset(m, 0, sizeof *m);
    m->variant = -1;
    if (!im->present) return;
    const TradeMon* p = &im->p;
    m->species = p->species; m->level = p->level; m->item = p->item; m->friendship = p->friendship; m->ball = p->ball; m->ability = p->ability_slot;
    m->hp = p->hp; m->max_hp = p->stats[0]; m->egg = p->egg; m->rnd = p->rnd; m->trainer = p->ot;
    m->shiny = (((p->ot >> 16) ^ (p->ot & 0xffff) ^ (p->rnd >> 16) ^ (p->rnd & 0xffff)) < 8);
    for (int i = 0; i < p->nmoves; i++) { m->moves[i] = p->moves[i].id; m->ups[i] = p->moves[i].ups; }
    for (int i = 0; i < 6; i++) { m->ivs[i] = p->ivs[i]; m->evs[i] = p->evs[i]; }
    while (m->nnick < TB_NICK && p->nick[m->nnick]) { m->nick[m->nnick] = p->nick[m->nnick]; m->nnick++; }
}
void tb_import_save(const TbImport* im, TbSave* s)
{
    memset(s, 0, sizeof *s);
    snprintf(s->trainer, sizeof s->trainer, "%s", im->trainer);
    for (int i = 0; i < TB_PARTY; i++) import_mon(&s->party[i], i < im->nparty ? &im->party[i] : &(TbImportMon){0});
    s->nbox = im->nbox;
    s->box = calloc((size_t)im->nbox, sizeof *s->box);
    for (int b = 0; b < im->nbox; b++) {
        snprintf(s->box[b].name, sizeof s->box[b].name, "%s", im->boxname[b][0] ? im->boxname[b] : "BOX");
        for (int i = 0; i < TB_BOX; i++) import_mon(&s->box[b].mon[i], &im->box[b][i]);
    }
}

/* ------------------------------------------------------------------ e-Reader cards (ecards.js): the card dumps (.raw) in a folder, with which of each card's levels the save has won.
 * The game reads them itself (host/ecard.c, COLO_ECARD and COLO_ECARD_NEXT). Checked against ecards.js by launcher/test/ecard-test.sh. */
typedef struct { const uint8_t* b; size_t at; } EcBits;
static unsigned ec_bits(EcBits* r, int n)
{
    unsigned v = 0;
    for (int i = 0; i < n; i++, r->at++) v = v * 2 + ((r->b[r->at >> 3] >> (7 - (r->at & 7))) & 1);
    return v;
}
static void ec_put(char** o, char* end, unsigned c)
{
    char t[4]; int k;
    if (c < 0x80) { t[0] = (char)c; k = 1; }
    else if (c < 0x800) { t[0] = (char)(0xc0 | c >> 6); t[1] = (char)(0x80 | (c & 0x3f)); k = 2; }
    else { t[0] = (char)(0xe0 | c >> 12); t[1] = (char)(0x80 | ((c >> 6) & 0x3f)); t[2] = (char)(0x80 | (c & 0x3f)); k = 3; }
    for (int i = 0; i < k && *o < end; i++) *(*o)++ = t[i];
}
/* the game's characters, 16 bits each, to the first 0; its e-Reader mark (0x337C) as e+ (then trimmed) */
static void ec_text(EcBits* r, int width, char* out, size_t n)
{
    char* o = out; char* end = out + n - 1;
    int ended = 0;
    for (int used = 0; used < width; used += 16) {
        const unsigned c = ec_bits(r, width - used < 16 ? width - used : 16);
        if (!c) ended = 1;
        if (ended) continue;
        if (c == 0x337c) { ec_put(&o, end, 'e'); ec_put(&o, end, '+'); }
        else if (c >= 0x20 && c < 0xffff) ec_put(&o, end, c);
    }
    *o = 0;
    while (o > out && (o[-1] == ' ' || o[-1] == '\t' || o[-1] == '\n' || o[-1] == '\r')) *--o = 0;
    char* s = out;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    if (s != out) memmove(out, s, strlen(s) + 1);
}

typedef struct { int levels, rows, columns, base, stride; } EcSeries;
static int ec_won(const uint8_t* plain, size_t len, const EcSeries* s, int level, int row, int col)
{
    if (row < 0 || row >= s->rows || col < 0 || col >= s->columns) return 0;
    const size_t at = (size_t)s->base + 0x24 + (size_t)level * s->stride + 0x76 + (size_t)(row * s->columns + col) * 0x10 + 0xc;
    return at >= len || plain[at] != 0;   /* (a byte past the end is "not 0" in ecards.js too) */
}

/* the cards of a folder as the page shows them, in name order; plain: a save copy's body (NULL: no save yet) */
int tb_ecard_list_plain(const char* folder, const uint8_t* plain, size_t plain_len, TbEcard* out, int max)
{
    enum { GRID = 0x9a24, GRID_SIZE = 0x4000 };
    EcSeries series[256];
    int have[256] = {0};
    if (plain && plain_len >= GRID + GRID_SIZE)
        for (size_t at = GRID; at + 0x24 <= GRID + GRID_SIZE && be16(plain + at);) {
            const int levels = plain[at + 0x1b], rows = plain[at + 0x1c], columns = plain[at + 0x1d];
            if (levels > 3 || rows > 6 || columns > 5) break;
            const int stride = 0x76 + rows * columns * 0x10;
            series[plain[at + 0x1a]] = (EcSeries){levels, rows, columns, (int)at, stride};
            have[plain[at + 0x1a]] = 1;
            at += 0x24 + (size_t)levels * stride;
        }
    DIR* d = opendir(folder);
    if (!d) return 0;
    static char names[64][64];
    int nn = 0;
    struct dirent* e;
    while ((e = readdir(d)) && nn < 64) {
        const size_t l = strlen(e->d_name);
        if (e->d_name[0] != '.' && l > 4 && l < 64 && !strcasecmp(e->d_name + l - 4, ".raw")) snprintf(names[nn++], 64, "%s", e->d_name);
    }
    closedir(d);
    for (int i = 1; i < nn; i++) for (int j = i; j > 0 && strcmp(names[j - 1], names[j]) > 0; j--) { char t[64]; memcpy(t, names[j], 64); memcpy(names[j], names[j - 1], 64); memcpy(names[j - 1], t, 64); }
    int n = 0;
    for (int f = 0; f < nn && n < max; f++) {
        char path[460];
        snprintf(path, sizeof path, "%s/%s", folder, names[f]);
        size_t len = 0;
        uint8_t* raw = read_whole(path, &len);
        if (!raw) continue;
        if (len != 28 * 104) { free(raw); continue; }
        static uint8_t data[28 * 102], card[44 * 48];
        for (int b = 0; b < 28; b++) memcpy(data + b * 102, raw + b * 104 + 2, 102);
        free(raw);
        for (int k = 0; k < 44; k++) for (int j = 0; j < 48; j++) card[k * 48 + j] = data[k + 44 * j];
        if (memcmp(card + 0x1a, "NINTENDO", 8)) continue;
        EcBits r = { card + 0x51, 0 };
        TbEcard* c = &out[n];
        memset(c, 0, sizeof *c);
        snprintf(c->file, sizeof c->file, "%s", names[f]);
        const unsigned kind = ec_bits(&r, 4);
        if (kind == 1) { r.at += 6; c->stadium = 1; ec_text(&r, 240, c->name, sizeof c->name); n++; continue; }
        if (kind != 0) continue;
        r.at += 3 + 2 + 4 + 4;
        const int sr = (int)ec_bits(&r, 8);
        char title[96];
        ec_text(&r, 192, title, sizeof title);
        const int row = (int)ec_bits(&r, 3) - 1;
        ec_bits(&r, 3);
        const int col = (int)ec_bits(&r, 3) - 1;
        for (int k = 0; k < 3; k++) ec_text(&r, 112, c->level_names[k], sizeof c->level_names[k]);
        c->levels = (int)ec_bits(&r, 2);
        const int rows = (int)ec_bits(&r, 3), columns = (int)ec_bits(&r, 3);
        (void)rows;
        r.at += 9 * 4 + 3 * 10 + 3 * 7 + 9 * 720;
        ec_text(&r, 80, c->trainer, sizeof c->trainer);
        c->series = sr; c->number = row * columns + col + 1;
        c->next = -1;
        for (int l = 0; l < c->levels && l < 3; l++) {
            c->won[l] = have[sr] && ec_won(plain, plain_len, &series[sr], l, row, col);
            if (!c->won[l] && c->next < 0) c->next = l;
        }
        n++;
    }
    return n;
}

int tb_ecard_list(const char* folder, const char* dat_path, TbEcard* out, int max)
{
    size_t len = 0;
    uint8_t* data = read_whole(dat_path, &len), *plain = NULL;
    char why[100];
    if (data && colosseum_plain(data, len, &plain, why, sizeof why) <= 0) plain = NULL;
    free(data);
    const int n = tb_ecard_list_plain(folder, plain, plain ? CSLOT_SIZE : 0, out, max);
    free(plain);
    return n;
}

/* ---- what the game takes of an entry of a DS or 3DS save (importds.c does the form, the hidden ability, the notes and the effort values' cap;
 * the rest is tb_import_judge's, as save-import.js judge runs them: launcher/test/importds_test.c judge_ds is the reference) */
#include "importds.h"
/* (weak: the tests that link teambuild.c alone have no importds.c; the launcher always has it) */
extern int ds_import_prepare(const DsTables* t, const DsEntry* e, const TbReceiver* r, int to_xd, DsMon* out, char problems[][160], int max,
                             char notes[][DS_NOTE], int max_notes, int* nnotes, int* mark_hidden) __attribute__((weak));
int tb_ds_judge(const DsTables* t, const DsEntry* e, const TbReceiver* r, int to_xd, uint8_t* out, char problems[][160], int max, char notes[][DS_NOTE], int* nnotes)
{
    DsMon prepared;
    int mark_hidden = 0;
    if (!ds_import_prepare) { *nnotes = 0; snprintf(problems[0], 160, "This build can't read DS saves."); return 1; }
    int n = ds_import_prepare(t, e, r, to_xd, &prepared, problems, max, notes, 6, nnotes, &mark_hidden);
    TradeMon p;
    memcpy(&p, &prepared, sizeof p);
#define NOTE(...) do { if (*nnotes < 8) snprintf(notes[(*nnotes)++], DS_NOTE, __VA_ARGS__); } while (0)
    char code[8][16], text[8][160];
    const int found = trade_problems(&p, r, to_xd, code, text, 8);
    int item_gone = 0;
    for (int i = 0; i < found; i++) {
        if (!strcmp(code[i], "item") || !strcmp(code[i], "key-item") || !strcmp(code[i], "later-item")) {
            item_gone = 1;
            if (strcmp(code[i], "later-item")) NOTE("It comes without its held item: the game doesn't have it.");
            else NOTE(p.item >= 0x2ec ? "It comes without its held item: a Generation 7 item needs Sun and Moon battle rules."
                    : p.item >= 0x28a ? "It comes without its held item: a Generation 5 or 6 item needs X and Y battle rules."
                    : "It comes without its held item: a Generation 4 item needs Diamond and Pearl battle rules.");
            continue;
        }
        const char* says[3] = {NULL, NULL, NULL};
        int ns = 0;
        if (!strcmp(code[i], "later-species") && in_range(p.species, 792, 887)) says[ns++] = "It's a Generation 7 Pokémon: turn on Generation 7 Pokémon to bring it.";
        else if (!strcmp(code[i], "later-species") && in_range(p.species, 494 + 26, 721 + 26)) says[ns++] = "It's a Generation 5 or 6 Pokémon: turn on Generation 5 and 6 Pokémon to bring it.";
        else if (!strcmp(code[i], "later-move")) {
            int g4 = 0, g6 = 0, g7 = 0;
            for (int k = 0; k < p.nmoves; k++) { const int id = p.moves[k].id; g4 |= id >= 358 && id < 471; g6 |= in_range(id, 471, 624); g7 |= in_range(id, 625, 745); }
            if (g4 && !r->later_moves) says[ns++] = "It knows a Generation 4 move: turn on Generation 4 Pokémon to bring it.";
            if (g6 && !r->gen6_moves) says[ns++] = "It knows a Generation 5 or 6 move: turn on Generation 5 and 6 Pokémon to bring it.";
            if (g7 && !r->gen7_moves) says[ns++] = "It knows a Generation 7 move: turn on Generation 7 Pokémon to bring it.";
        } else says[ns++] = import_problem_text(code[i], text[i]);
        for (int q = 0; q < ns; q++) {
            int dup = 0;
            for (int k = 0; k < n; k++) dup |= !strcmp(problems[k], says[q]);
            if (!dup && n < max) snprintf(problems[n++], 160, "%s", says[q]);
        }
    }
    if (item_gone) p.item = 0;
    if (!n) {
        trade_write(to_xd, &p, out);
        if (mark_hidden && to_xd) out[0x1d] |= 0x10;
        else if (mark_hidden) out[0xcc] = 2;
    }
#undef NOTE
    return n;
}

/* ------------------------------------------------------------------ [Shadowtrade] accessors for shadowtrade_card.c */
int tb_card_ncopy(const TbCard* c) { return c->ncopy; }
int tb_card_is_xd(const TbCard* c) { return c->xd; }
const char* tb_card_dir(const TbCard* c) { return c->dir; }
uint8_t* tb_card_plain(TbCard* c, int copy, size_t* n) { *n = c->xd ? XPACK_SIZE : CSLOT_SIZE; return c->copy[copy].plain; }
int tb_card_nbanks(const TbCard* c) { return c->nbank; }
uint8_t* tb_card_bank(TbCard* c, int copy, int bank, size_t* n) { *n = (size_t)c->banks[bank].count * c->banks[bank].box_size; return c->copy[copy].part[bank]; }
void tb_card_mark(TbCard* c, int copy) { c->copy[copy].changed = 1; }
uint32_t tb_xd_section_at(const uint8_t* plain, int at) { return xd_section(plain, at); }
void tb_mon_form(uint8_t* bytes, int xd, int to_stored_form) { if (to_stored_form) to_stored(bytes, xd); else to_row(bytes, xd); }
