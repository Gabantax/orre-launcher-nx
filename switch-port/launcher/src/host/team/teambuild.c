/* The save's Pokémon and what can be done with them (teambuild.h): the PC launcher's save code in C. */
#include "teambuild.h"
#ifdef __SWITCH__
#include "launcher_text.h"   /* (LNC_GAME_*: what the pinned game can do, gen.js) */
#else                        /* (the PC tests: everything on) */
#define LNC_GAME_BALLS 16
#endif
#include "bytes.h"
#include "words.h"   /* (its messages in the menu language) */
#include "fsutil.h"
#include "gamenums.h"
#include "launcher_tables.h"   /* the PC launcher's lists, made by gen.js (tables.js): FORMS, GROWTH_NAMES, G3_ORDERS, GBA_*... */
#include "colo_sha1.h"   /* sha1 (shared with save/gciimport.c) */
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
    if (!d->text) { snprintf(why, why_n, words("no team builder data (%s): make it on a PC with switch-port/sd-extras.js"), path); return 0; }
    if (strncmp(d->text, "TB\t1", 4)) { snprintf(why, why_n, words("%s is from another sd-extras.js: make it again"), path); free(d->text); d->text = NULL; return 0; }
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
            gi = !strcmp(w[1], "fairy") ? TB_GFAIRY : !strcmp(w[1], "save") ? TB_GSAVE : tb_gen_index(atoi(w[1]));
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
    if (!d->g[TB_G3].nsp) { snprintf(why, why_n, words("%s has no Pokémon: make it again with switch-port/sd-extras.js"), path); tb_free(d); return 0; }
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
    if (d->g[TB_GSAVE].it_index[id] >= 0) return &d->g[TB_GSAVE].it[d->g[TB_GSAVE].it_index[id]];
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
/* (PKNAME: the menu language's names come from the player's language pack, ui/dexlang.h, not from launcher/i18n-template.js) */
#ifndef PKNAME
#define PKNAME(s) (s)
#endif
const char* const TB_NATURES[25] = {PKNAME("Hardy"), PKNAME("Lonely"), PKNAME("Brave"), PKNAME("Adamant"), PKNAME("Naughty"), PKNAME("Bold"), PKNAME("Docile"), PKNAME("Relaxed"), PKNAME("Impish"), PKNAME("Lax"),
    PKNAME("Timid"), PKNAME("Hasty"), PKNAME("Serious"), PKNAME("Jolly"), PKNAME("Naive"), PKNAME("Modest"), PKNAME("Mild"), PKNAME("Quiet"), PKNAME("Bashful"), PKNAME("Rash"),
    PKNAME("Calm"), PKNAME("Gentle"), PKNAME("Sassy"), PKNAME("Careful"), PKNAME("Quirky")};
static const int NATURE_STATS[5] = {1, 2, 5, 3, 4};
#define EV_MAX 252
#define EV_TOTAL 510
#define IV_MAX 31
#define MOVE_LAST 0x162
#define BALLS LNC_GAME_BALLS
#define BALL 4
#define HIDDEN_ABILITY 2
static const int FAIRY_MOVES[7] = {577, 580, 586, 587, 588, 608, 611};
static int fairy_move(int id) { for (int i = 0; i < 7; i++) if (FAIRY_MOVES[i] == id) return 1; return 0; }

int tb_valid_species(int id, int generation)
{
    return (id >= 1 && id <= 251) || (id >= 277 && id <= 411) || (generation >= 4 && id >= 413 && id <= 519)
        || (generation >= 6 && id >= 520 && id <= 791) || (generation >= 7 && id >= 792 && id <= 887);
}
int tb_last_move(int generation) { return generation >= 7 ? 745 : generation >= 6 ? 624 : generation >= 4 ? 470 : MOVE_LAST; }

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

/* ------------------------------------------------------------------ a Pokémon's size (pokemon-size.js; the game's host/pokemonsize.c)
 * Kept in a Pokémon as 'S' 'Z' and the hundredths, just before the forced variant's three bytes; without them its personality
 * gives it: mixed (murmur3's finaliser), it picks a size at SIZE_ODDS and a place in it, SIZE_START where each hundredth's
 * places begin. The tables are the PC's (it doesn't export them: launcher/test/pokemon-test.sh compares every result). */
static const int SIZE_FIRST[8] = {TB_SIZE_MIN, 49, 67, 85, 116, 144, 172, TB_SIZE_MAX + 1};
static const int SIZE_ODDS[7] = {10, 30, 110, 700, 110, 30, 10};
static const int32_t SIZE_START[TB_SIZE_MAX + 1 - TB_SIZE_MIN] = {
    0, 1000, 1220, 1460, 1723, 2010, 2325, 2668, 3042, 3450, 3893, 4376, 4899, 5468, 6084, 6751, 7472, 8252,
    9093, 0, 879, 1814, 2808, 3866, 4992, 6194, 7478, 8850, 10321, 11898, 13594, 15420, 17390, 19518, 21824, 24324,
    27042, 0, 3176, 6539, 10107, 13898, 17936, 22247, 26860, 31806, 37124, 42852, 49037, 55729, 62982, 70857, 79422, 88747,
    98912, 0, 12314, 26139, 41542, 58572, 77262, 97621, 119629, 143236, 168357, 194870, 222619, 251411, 281026, 311217, 341721, 372263,
    402570, 432372, 461421, 489485, 516367, 541899, 565950, 588424, 609260, 628429, 645931, 661789, 676047, 688762, 0, 9991, 18990, 27100,
    34418, 41028, 47009, 52431, 57358, 61847, 65948, 69709, 73170, 76371, 79344, 82120, 84728, 87192, 89536, 91780, 93943, 96042,
    98092, 100107, 102098, 104075, 106047, 108020, 0, 1931, 3759, 5490, 7131, 8687, 10164, 11568, 12902, 14172, 15380, 16532,
    17631, 18679, 19680, 20637, 21552, 22428, 23267, 24071, 24842, 25581, 26291, 26972, 27627, 28256, 28860, 29442, 0, 592,
    1155, 1691, 2202, 2688, 3151, 3590, 4008, 4405, 4783, 5141, 5480, 5802, 6108, 6397, 6671, 6931, 7177, 7409,
    7629, 7837, 8033, 8219, 8394, 8559, 8715, 8862, 9000,
};
int tb_size_own(uint32_t rnd)
{
    uint32_t h = rnd;
    h ^= h >> 16; h *= 0x85ebca6bu;
    h ^= h >> 13; h *= 0xc2b2ae35u;
    h ^= h >> 16;
    int roll = (int)(h % 1000), size = 0;
    while (roll >= SIZE_ODDS[size]) roll -= SIZE_ODDS[size++];
    const int k = roll * 1000 + (int)(h / 1000 % 1000);
    int v = SIZE_FIRST[size];
    while (v + 1 < SIZE_FIRST[size + 1] && k >= SIZE_START[v + 1 - TB_SIZE_MIN]) v++;
    return v;
}
const char* tb_size_name(int hundredths)
{
    static const char* const NAMES[7] = {"Minuscule", "Tiny", "Small", "Normal", "Big", "Humongous", "Gigantic"};
    if (hundredths <= TB_SIZE_MIN) return "Microscopic";
    if (hundredths >= TB_SIZE_MAX) return "Gargantuan";
    int size = 0;
    while (hundredths >= SIZE_FIRST[size + 1]) size++;
    return NAMES[size];
}
static int size_stored(const uint8_t* b, int xd)   /* -1: none, its personality's */
{
    const uint8_t* p = b + (xd ? 0xbe : 0x132);
    return p[0] == 'S' && p[1] == 'Z' && in_range(p[2], TB_SIZE_MIN, TB_SIZE_MAX) ? p[2] : -1;
}
static void size_store(uint8_t* b, int xd, int hundredths)
{
    uint8_t* p = b + (xd ? 0xbe : 0x132);
    const int has = in_range(hundredths, TB_SIZE_MIN, TB_SIZE_MAX);
    p[0] = has ? 'S' : 0; p[1] = has ? 'Z' : 0; p[2] = (uint8_t)(has ? hundredths : 0);
}

/* ---------------------------------------------------------------- reading a save's party (gci-save.js, xd-save.js, story-party.js) */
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
    m->variant = m->size = -1;
    memcpy(p, src, xd ? 0xc4 : 0x138);
    if (!be16(p)) return;
    to_row(p, xd);
    int species = m->raw = (int)be16(p);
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
    m->size = size_stored(p, xd);
    m->nature = nature_of(m->rnd, be16(p + mint_at(xd)));
    m->shiny = (((m->trainer >> 16) ^ (m->trainer & 0xffff) ^ (m->rnd >> 16) ^ (m->rnd & 0xffff)) < 8);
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

/* a party member that can battle counted, and the party's level range with it (no egg, no Shadow, no Pokémon pack's) */
static void party_add(const TbMon* m, int* n, int* lo, int* hi)
{
    if (!m->species || m->egg || m->shadow || pack_species(m->species)) return;
    if (!*n || m->level < *lo) *lo = m->level;
    if (!*n || m->level > *hi) *hi = m->level;
    ++*n;
}

int tb_party_levels(const char* dat_path, int xd, int* lo, int* hi)
{
    size_t len = 0;
    uint8_t* data = read_whole(dat_path, &len);
    if (!data) return 0;
    char why[160];
    uint8_t* plain = NULL;
    int n = 0;
    if ((xd ? xd_plain(data, len, &plain, why, sizeof why) : colosseum_plain(data, len, &plain, why, sizeof why)) > 0) {
        const uint32_t hero = xd ? xd_section(plain, 0x3c) : 0, dark = xd ? xd_section(plain, 0x54) : 0;
        for (int i = 0; i < TB_PARTY; i++) {
            const uint32_t at = xd ? hero + 0x30 + (uint32_t)i * 0xc4 : 0xa8 + (uint32_t)i * 0x138;
            if (xd && at + 0xc4 > XPACK_SIZE) continue;
            TbMon m;
            mon_read(&m, plain + at, xd, xd ? plain : NULL, dark);
            party_add(&m, &n, lo, hi);
        }
        free(plain);
    }
    free(data);
    return n;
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
    fs_recover(path);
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

/* randomizer.js runOf: the save is a randomizer run (its stamp in Colosseum's body, in XD's reserve 1) */
static int randomizer_stamp(const uint8_t* plain, int xd)
{
    const uint32_t at = xd ? xd_section(plain, 0x60) : 8 + 0x1df80;
    if (at + 16 > (xd ? XPACK_SIZE : CSLOT_SIZE) || be32(plain + at) != 0x43524e44 || plain[at + 4] != 1) return 0;
    return be32(plain + at + 12) == (be32(plain + at + 8) ^ 0x5eedc01d ^ (uint32_t)plain[at + 5] << 8 ^ plain[at + 6] ^ (uint32_t)plain[at + 7] << 16);
}

int tb_save_read(const char* dat_path, int xd, TbSave* s, char* why, size_t why_n)
{
    memset(s, 0, sizeof *s);
    s->xd = xd;
    size_t len = 0;
    fs_recover(dat_path);   /* (a write cut short left the save as .old: fsutil.c) */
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
    s->randomized = randomizer_stamp(plain, xd);
    s->hero = tb_hero_stamp(plain, xd ? XPACK_SIZE : CSLOT_SIZE, xd);
    free(plain);
    for (int i = 0; i < nb; i++) free(part[i]);
    return 1;
}

void tb_save_free(TbSave* s) { free(s->box); s->box = NULL; s->nbox = 0; }

int tb_hero_stamp(const uint8_t* plain, size_t n, int xd)
{
    enum { MAGIC = 0x43504852, VERSION = 1, CHECK = 0x4e20c0de, HEROES = 5, MICHAEL = 5 };
    const int none = xd ? MICHAEL : 0;
    if (!plain) return none;
    size_t at = 8 + 0x1dfc0;   /* (Colosseum: in the save body, after its 8-byte head) */
    if (xd) {
        if (n < 0x64) return none;
        at = xd_section(plain, 0x60) + 0x20;   /* (XD: in the reserve1 section) */
    }
    if (at > n || n - at < 16 || be32(plain + at) != MAGIC || plain[at + 4] != VERSION) return none;
    uint32_t check = CHECK;
    for (int i = 0; i < 12; i += 4) check = (check ^ be32(plain + at + i)) * 0x01000193u;
    if (check != be32(plain + at + 12) || plain[at + 5] >= HEROES) return none;
    return plain[at + 5];
}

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
int tb_by_national(const TbData* d, int xd, uint16_t* out, int n)
{
    int found = 0;
    memset(out, 0, (size_t)n * sizeof *out);
    for (int id = 1; id < TB_IDS; id++) {
        const TbSpecies* s = tb_species_any(d, id);
        if (!s || s->national <= 0 || s->national >= n || out[s->national]) continue;
        out[s->national] = (uint16_t)tb_species_in_game(xd, id);
        found++;
    }
    return found;
}

/* what applyEdit gives back (the PC's result object, less what the page doesn't use) */
static void put_units(uint8_t* b, int at, const uint16_t* u, int n, int slots)
{
    memset(b + at, 0, (size_t)slots * 2);
    for (int i = 0; i < n && i < slots - 1; i++) put16(b + at + 2 * i, u[i]);
}
/* a species' own name: a form's is its base's ("HOOPA" for Hoopa Unbound) */
static const char* name_of_species(const TbData* d, const TbSpecies* s)
{
    for (size_t i = 0; i < sizeof FORMS / sizeof *FORMS; i++)
        if (FORMS[i][0] == s->id) { const TbSpecies* base = tb_species_any(d, game_of_national(FORMS[i][1])); return base ? base->name : s->name; }
    return s->name;
}
/* its entry with the abilities the game's rules give it (battle-data.js rulesSpecies) */
static const TbSpecies* species_by_rules(const TbData* d, const TbReceiver* r, int id)
{
    static const int GENS[4] = {3, 4, 6, 7};
    const int k = r->gen7_moves ? 3 : r->gen6_moves || r->hidden_abilities ? 2 : r->later_moves ? 1 : 0;
    for (int i = k; i < 4; i++) { const TbGen* g = tb_gen(d, GENS[i]); if (g && g->sp_index[id] >= 0) return &g->sp[g->sp_index[id]]; }
    return tb_species_any(d, id);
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

const char* tb_hold_problem(const TbData* d, const TbReceiver* r, int id)
{
    enum { ENIGMA = 0xaf, CAPSULE = 0x310, PATCH = 0x311 };
    if (id <= 0 || id >= TB_IDS || (d->g[TB_GSAVE].present && d->g[TB_GSAVE].it_index[id] < 0)) return "Invalid held item.";
    if ((id == ENIGMA || in_range(id, 0x224, 0x289)) && !r->later_items) return "Turn on Generation 4 battle rules under Settings → Later generations to hold a Generation 4 item.";
    if (in_range(id, 0x2a5, 0x2d5)) return r->gen6_items || r->mega_items ? NULL : "Turn on Gen 6 items or Mega Evolution under Settings → Later generations to hold a Mega Stone or orb.";
    if (in_range(id, 0x2d6, 0x2f7)) return r->z_items ? NULL : "Turn on Z-Moves under Settings → Later generations to hold a Z-Crystal.";
    if ((in_range(id, 0x28a, 0x2eb) || id == CAPSULE || id == PATCH) && !r->gen6_items) return "Turn on Gen 6 items under Settings → Later generations to hold this item.";
    if (id == PATCH && !r->hidden_abilities) return "Turn on Hidden abilities under Settings → Later generations to hold an Ability Patch.";
    if (in_range(id, 0x2ec, 0x30f) && !r->gen7_items) return "Turn on Gen 7 items under Settings → Later generations to hold a Generation 7 item.";
    return NULL;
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
    const int minted = minted_nature(be16(b + mint_at(xd)));   /* (-1: none) */
    const int cur_nature = nature_of(orig_rnd, be16(b + mint_at(xd))), cur_shiny = is_shiny_of(ot, orig_rnd), cur_gender = gender_of(orig_rnd, cur_ratio);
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
    uint16_t cur_default[TB_NICK]; int ncd = cur_sp ? upper_name(name_of_species(d, cur_sp), cur_default) : 0;
    const int cur_nick_is_default = ncd && nraw == ncd && !memcmp(raw_nick, cur_default, (size_t)ncd * 2);
    uint16_t cur_nick[TB_NICK]; int ncn = 0;
    if (!cur_nick_is_default) { memcpy(cur_nick, raw_nick, sizeof raw_nick); ncn = nraw; }

    /* the species */
    int next_species = species;
    if (e->species >= 0 && e->species != species) {
        const int w = e->species;
        const int ok = w == species || (w >= 1 && w <= 251) || (w >= 277 && w <= 411) || (xd && w == COLO_BONSLY)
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
    /* (a mint's nature is its own word, which a new nature changes: its personality keeps the nature it has) */
    const uint32_t next_rnd = personality_for(ot, orig_rnd, next_species, minted >= 0 ? (int)(orig_rnd % 25) : nature, gender, shiny, ratio);
    const int mint_changed = minted >= 0 && nature != minted;

    /* the nickname */
    uint16_t def[TB_NICK]; const int ndef = upper_name(name_of_species(d, sp), def);
    uint16_t cleaned[TB_NICK]; int ncl;
    if (e->nick_set) { memcpy(cleaned, e->nick, sizeof cleaned); ncl = e->nnick; } else { memcpy(cleaned, cur_nick, sizeof cleaned); ncl = ncn; }
    uint16_t stored[TB_NICK]; int nst;
    if (ncl) { memcpy(stored, cleaned, sizeof stored); nst = ncl; }
    else if (ndef) { memcpy(stored, def, sizeof stored); nst = ndef; }
    else { memcpy(stored, raw_nick, sizeof stored); nst = nraw; }

    const int ball = e->ball >= 0 ? int_or(e->ball, 1, 12, cur_ball) : cur_ball;
    const int friendship = e->friendship >= 0 ? int_or(e->friendship, 0, 255, cur_friend) : cur_friend;
    const TbSpecies* by_rules = species_by_rules(d, r, next_species);
    int regular = 0, hidden = 0;
    for (int a = 0; a < by_rules->nab; a++) regular += by_rules->ab[a].slot < 2;
    for (int a = 0; a < sp->nab; a++) hidden |= sp->ab[a].slot == 2;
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
            const char* no = tb_hold_problem(d, r, w);
            if (no) FAIL("%s", no);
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
    int base[6], new_stats[6];
    memcpy(base, sp->stats, sizeof base);
    if (r->gen6_stats)   /* (the ones generation 6 raised: Pikachu's Defense) */
        for (size_t i = 0; i < sizeof GEN6_STATS / sizeof *GEN6_STATS; i++) if (GEN6_STATS[i][0] == next_species) for (int k = 0; k < 6; k++) base[k] = GEN6_STATS[i][1 + k];
    tb_stats(base, &set, level, new_stats);
    const int next_hp = (cur_stats[0] == 0 || cur_hp >= cur_stats[0] || cur_hp > new_stats[0]) ? new_stats[0] : cur_hp;

    /* the size: one of its personality's keeps the size it has when the personality changes, and isn't written down when it is that */
    const int cur_size = size_stored(b, xd);
    int size = e->size >= 0 ? int_or(e->size, TB_SIZE_MIN, TB_SIZE_MAX, cur_size) : cur_size;
    if (cur_size < 0) {
        const int own = tb_size_own(orig_rnd), kept = next_rnd == orig_rnd;
        if (size < 0 && !kept) size = own;
        else if (size == own && kept) size = -1;
    }

    int moves_changed = nnm != ncm;
    for (int i = 0; !moves_changed && i < nnm; i++) moves_changed = nm[i].raw != cm[i].raw || nm[i].ups != cm[i].ups;
    int stats_diff = mint_changed;
    for (int i = 0; i < 6; i++) stats_diff |= evs[i] != cur_evs[i] || ivs[i] != cur_ivs[i];
    const int nick_changed = nst != nraw || memcmp(stored, raw_nick, (size_t)nst * 2);
    /* (a Munchlax on XD's empty row moves to its fourth-generation one, while the game has those rows) */
    const int next_raw = xd && !species_changed && raw_species == XD_MUNCHLAX && !r->later_species ? raw_species : species_from_colosseum(xd, next_species);
    const int any = species_changed || next_raw != raw_species || nick_changed || level != cur_level || next_rnd != orig_rnd || ball != cur_ball || friendship != cur_friend
        || next_raw_item != raw_item || ability != cur_ability || moves_changed || stats_diff || size != cur_size;
    if (!any) return NULL;
    *changed = 1;

    put16(b + sp_at, (unsigned)next_raw);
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
    if (size != cur_size) size_store(b, xd, size);
    if (mint_changed) put16(b + mint_at(xd), mint_word(nature));
    b[flag_at] |= 0x80;
    return NULL;
#undef FAIL
}

void tb_edit_none(TbEdit* e)
{
    memset(e, 0, sizeof *e);
    e->species = e->level = e->nature = e->ball = e->friendship = e->ability = e->item = e->shiny = e->size = -1;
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
    fs_recover(dat_path);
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

/* ------------------------------------------------------------------ the randomizer's run (src/randomizer.js) */
enum { RUN_MAGIC = 0x43524e44, RUN_VERSION = 1, RUN_CHECK = 0x5eedc01d, RUN_PARTS = 15 | 2048 | 4096 | 8192 /* (the item boxes, through Gen 3, 4 or 6) */, RUN_SHADOW = 2, RUN_GENS = 0x7f, RUN_FROZEN = 0xd2, RUN_PACK = 0x10000 };
static uint8_t* run_stamp(uint8_t* plain, int xd)   /* where a save's stamp is; NULL past its end (a damaged table) */
{
    const uint32_t at = xd ? xd_section(plain, 0x60) : 8 + 0x1df80;
    return at <= (uint32_t)(xd ? XPACK_SIZE : CSLOT_SIZE) - 0x20 ? plain + at : NULL;
}
static uint32_t run_check(uint32_t seed, int options, int gens) { return seed ^ RUN_CHECK ^ (uint32_t)(options & 0xff) << 8 ^ (uint32_t)gens ^ (uint32_t)(options >> 8 & 0xff) << 16; }
static TbRun run_of(uint8_t* plain, int xd)
{
    const TbRun none = {0, 0, 0};
    const uint8_t* b = run_stamp(plain, xd);
    if (!b || be32(b) != RUN_MAGIC || b[4] != RUN_VERSION) return none;
    const TbRun run = {be32(b + 8), b[5] | b[7] << 8, b[6]};
    return be32(b + 12) == run_check(run.seed, run.options, run.gens) ? run : none;
}
int tb_run_read(const char* dat_path, int xd, TbRun* run)
{
    size_t len = 0;
    fs_recover(dat_path);
    uint8_t* data = read_whole(dat_path, &len), *plain = NULL;
    char why[160];
    memset(run, 0, sizeof *run);
    const int ok = data && (xd ? xd_plain(data, len, &plain, why, sizeof why) : colosseum_plain(data, len, &plain, why, sizeof why)) > 0;
    if (ok) *run = run_of(plain, xd);
    free(plain); free(data);
    return ok;
}
int tb_spoiler_matches(const char* spoiler, const TbRun* run)
{
    unsigned seed;
    int options, gens;
    const int n = spoiler ? sscanf(spoiler, "seed %8X options %d generations %d", &seed, &options, &gens) : 0;
    return n >= 1 && run->options && seed == run->seed && (n < 3 || (options == run->options && gens == run->gens));
}
/* the species of the Pokémon in the save with this Shadow id (ownedShadowSpecies): party, boxes, day care, Purify Chamber; 0 none */
static int run_owned(TbCard* c, TbCopy* k, int id)
{
    const int size = c->xd ? 0xc4 : 0x138, shadow_at = c->xd ? 0xba : 0xd8, end = c->xd ? XPACK_SIZE : CSLOT_SIZE;
    int boxes = c->xd ? 8 : 3;
    for (int b = 0; b < c->nbank; b++) boxes += c->banks[b].count;
    const uint32_t care = c->xd ? xd_section(k->plain, 0x48) + 8 : 0x8178, chamber = c->xd ? xd_section(k->plain, 0x70) : 0;
    const int elsewhere = c->xd ? 1 + 9 * 5 : 1;
    for (int i = 0; i < TB_PARTY + boxes * TB_BOX + elsewhere; i++) {
        const uint8_t* p;
        const int e = i - TB_PARTY - boxes * TB_BOX;
        if (i < TB_PARTY) p = card_slot(c, k, 0, 0, i);
        else if (e < 0) p = card_slot(c, k, 1, (i - TB_PARTY) / TB_BOX, (i - TB_PARTY) % TB_BOX);
        else {
            const uint32_t at = !e ? care : chamber + (uint32_t)((e - 1) / 5 * 0x3d8 + (e - 1) % 5 * size);
            p = at <= (uint32_t)(end - size) ? k->plain + at : NULL;
        }
        if (!p || !be16(p) || be16(p + shadow_at) != id) continue;
        uint8_t mon[0x138];
        memcpy(mon, p, (size_t)size);
        to_row(mon, c->xd);
        return be16(mon);
    }
    return 0;
}
static int run_flag(const uint8_t* plain, int bit) { return (be32(plain + 0x1be64 + 4 * (bit >> 5)) >> (bit & 31)) & 1; }
int tb_card_apply_run(TbCard* c, const TbRun* run, const char* spoiler, const uint16_t* by_national, int nnational, char* why, size_t why_n)
{
    static const uint8_t LATE[4] = {0x37, 0x38, 0x39, 0x43};   /* (Colosseum's story ids: 1-44 and these) */
    int kept = 0;
    for (int i = 0; i < c->ncopy; i++) {
        TbCopy* k = &c->copy[i];
        uint8_t* stamp = run_stamp(k->plain, c->xd);
        if (!stamp) { if (i) continue; snprintf(why, why_n, "The save on the memory card is damaged."); return -1; }
        const TbRun old = run_of(k->plain, c->xd);
        const char* log = tb_spoiler_matches(spoiler, &old) ? spoiler : NULL;
        const uint32_t dark = c->xd ? xd_section(k->plain, 0x54) : 0;
        /* the snagged ones that aren't kept yet (snaggedToFreeze) */
        for (int n = 0; n < (c->xd ? 83 : 48); n++) {
            const int id = c->xd || n < 44 ? n + 1 : LATE[n - 44];
            uint8_t* species_at, *mark;
            if (c->xd) {
                if (dark + (uint32_t)(id + 1) * 0x48 > XPACK_SIZE) continue;
                uint8_t* r = k->plain + dark + id * 0x48;
                if (r[0] >> 5 < 3) continue;
                species_at = r + 0x1a; mark = r + 0x43;
            } else {
                if (!run_flag(k->plain, 4307 + id) && !run_flag(k->plain, 1139 + id)) continue;
                species_at = k->plain + 0x1b4ac + 0x18 * id + 0x10; mark = species_at + 3;
            }
            if (*mark == RUN_FROZEN) continue;
            if (old.options & RUN_SHADOW) {   /* (else the record's species is the disc's, which is right) */
                int species = 0, logged = 0;
                for (const char* l = log; l && *l;) {   /* (the last line of an id, as the PC's map keeps it) */
                    int lid, was, now;
                    if (sscanf(l, "shadow %d %d %d", &lid, &was, &now) == 3 && lid == id && now > 0) logged = now;
                    l = strchr(l, '\n');
                    if (l) l++;
                }
                if (logged >= RUN_PACK) species = logged - RUN_PACK;
                else if (logged > 0 && logged < nnational) species = by_national[logged];
                if (!species) species = run_owned(c, k, id);
                if (!species) {
                    if (i) continue;   /* (an older copy's: left as it is, as the PC does) */
                    snprintf(why, why_n, "The launcher can't tell which Pokémon some of your snagged Shadow Pokémon are, so changing the settings would put them back to the original ones in your Snag List. Open your save in the game once (Continue), close the game, then apply again.");
                    return -1;
                }
                put16(species_at, (uint32_t)species);
            }
            *mark = RUN_FROZEN;
            if (!i) kept++;
        }
        memset(stamp, 0, 0x10);   /* (the second half is the starters chosen in the game: kept) */
        if ((run->options & RUN_PARTS) && (run->gens & RUN_GENS)) {
            put32(stamp, RUN_MAGIC); stamp[4] = RUN_VERSION; stamp[5] = (uint8_t)run->options; stamp[6] = (uint8_t)run->gens; stamp[7] = (uint8_t)(run->options >> 8);
            put32(stamp + 8, run->seed); put32(stamp + 12, run_check(run->seed, run->options, run->gens));
        }
        k->changed = 1;
    }
    return kept;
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
    int size;   /* the Pokémon editor's (size_store); below TB_SIZE_MIN: its personality's. Last: importds.h's DsMon is the rest */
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
    p->size = size_stored(b, xd);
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
    else if (in_range(s, 413, 519) && !(to_xd && s == COLO_BONSLY) && !r->later_species) SAY("later-species", "The other player's game doesn't have Generation 4 Pokémon turned on.");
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
    size_store(b, xd, p->size);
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

/* ------------------------------------------------------------------ changing a form (forms.js changeForm, by launcher_tables.h's FORM_CHANGERS)
 * Numbers are Colosseum's rows. A form's own move goes in as the game's own number: the PC's writes Colosseum's into XD's saves
 * too, where moves after the third generation's are 17 on (its Rotom-Mow gets another move there). */
int tb_form_choices(int species, const char** by, int out[TB_FORMS])
{
    for (size_t i = 0; i < sizeof FORM_CHANGERS / sizeof *FORM_CHANGERS; i++)
        for (int k = 0; k < FORM_CHANGERS[i].n; k++) {
            if (FORM_CHANGERS[i].forms[k] != species) continue;
            if (by) *by = FORM_CHANGERS[i].by;
            for (int q = 0; out && q < FORM_CHANGERS[i].n; q++) out[q] = FORM_CHANGERS[i].forms[q];
            return FORM_CHANGERS[i].n;
        }
    return 0;
}
static int move_slot(const int m[4], int id) { for (int i = 0; i < 4; i++) if (m[i] == id) return i; return -1; }
static void form_moves(int from, int to, int m[4])   /* newMoves */
{
    int from_own = 0, to_own = 0;   /* (Rotom's: a move the form adds) */
    for (int pass = 0; pass < 2; pass++)
        for (size_t i = 0; i < sizeof FORM_MOVES / sizeof *FORM_MOVES; i++) {
            if (FORM_MOVES[i][0] != (pass ? to : from)) continue;
            const int its = FORM_MOVES[i][1], base = FORM_MOVES[i][2];
            if (!base) { *(pass ? &to_own : &from_own) = its; continue; }
            const int at = move_slot(m, pass ? base : its);
            if (at >= 0) m[at] = pass ? its : base;
        }
    const int at = from_own ? move_slot(m, from_own) : -1;
    if (to_own) {
        const int free_at = move_slot(m, 0);
        m[at >= 0 ? at : free_at >= 0 ? free_at : 3] = to_own;
    } else if (at >= 0) {
        for (int i = at; i < 3; i++) m[i] = m[i + 1];
        m[3] = 0;
        if (!m[0] && !m[1] && !m[2]) m[0] = FORM_LEFT_WITH;
    }
}
/* one Pokémon's bytes (row form) made the form `to`; NULL when done */
static const char* form_apply(const TbData* d, uint8_t* b, int xd, int to)
{
    const int from = species_to_colosseum(xd, (int)be16(b)), at_moves = xd ? 0x80 : 0x78;
    int forms[TB_FORMS], can = 0;
    const int n = tb_form_choices(from, NULL, forms);
    for (int i = 0; i < n; i++) can |= forms[i] == to;
    if (!can || to == from) return "That Pokémon can't change into that form.";
    const TbGen* g = tb_gen(d, 6);
    if (!g || g->sp_index[to] < 0) return "The game has no such form.";
    const TbSpecies* sp = &g->sp[g->sp_index[to]];
    TbSet set; memset(&set, 0, sizeof set);
    set.species = (int16_t)to;
    set.nature = (int16_t)nature_of(be32(b + (xd ? 0x28 : 0x04)), be16(b + mint_at(xd)));
    for (int i = 0; i < 6; i++) {
        set.ivs[i] = (int16_t)((xd ? b[0xa8 + i] : be16(b + 0xa4 + 2 * i)) & 0x1f);
        const int ev = (int)be16(b + (xd ? 0x9c : 0x98) + 2 * i);
        set.evs[i] = (int16_t)(ev > 0x7fff ? 0x7fff : ev);
    }
    int stats[6];
    tb_stats(sp->stats, &set, b[xd ? 0x11 : 0x60], stats);
    const long long hp = be16(b + (xd ? 0x04 : 0x8a)), max_hp = be16(b + (xd ? 0x90 : 0x8c));
    const long long now = hp && max_hp ? (2 * hp * stats[0] + max_hp) / (2 * max_hp) : 0;   /* (in proportion, rounded, 1 at least) */
    put16(b, (unsigned)species_from_colosseum(xd, to));
    for (int i = 0; i < 6; i++) put16(b + (xd ? 0x90 : 0x8c) + 2 * i, (unsigned)stats[i]);
    put16(b + (xd ? 0x04 : 0x8a), (unsigned)(hp && max_hp && now < 1 ? 1 : now));
    uint8_t slots[4][4];
    int known[4], moves[4];
    memcpy(slots, b + at_moves, sizeof slots);
    for (int i = 0; i < 4; i++) {
        const int raw = (int)be16(slots[i]);
        moves[i] = known[i] = shadow_move(xd, raw) ? -raw : move_to_colosseum(xd, raw);   /* (a Shadow move: no form's) */
    }
    form_moves(from, to, moves);
    for (int i = 0; i < 4; i++) {
        uint8_t* s = b + at_moves + 4 * i;
        const int was = move_slot(known, moves[i]);
        memset(s, 0, 4);
        if (moves[i] && was >= 0) memcpy(s, slots[was], 4);
        else if (moves[i]) { put16(s, (unsigned)move_from_colosseum(xd, moves[i])); s[2] = 5; }   /* (a new one: 5 PP, filled at a Pokémon Center) */
    }
    if (!xd) {
        int regular = 0, hidden = 0;
        for (int a = 0; a < sp->nab; a++) { if (sp->ab[a].slot < 2) regular++; else hidden = 1; }
        if ((b[0xcc] == 1 && regular < 2) || (b[0xcc] == 2 && !hidden)) b[0xcc] = 0;
    }
    return NULL;
}
const char* tb_card_form(TbCard* c, const TbData* d, int area, int box, int slot, int species, uint32_t rnd, uint32_t trainer, int to)
{
    const int xd = c->xd, size = xd ? 0xc4 : 0x138;
    for (int i = 0; i < c->ncopy; i++) {
        TbCopy* k = &c->copy[i];
        int fa, fb, fs;
        uint8_t* p = card_find(c, k, area, box, slot, species, rnd, trainer, &fa, &fb, &fs);
        if (!p) { if (!i) return "That Pokémon isn't in your save any more: refresh the page."; continue; }
        uint8_t b[0x138];
        memcpy(b, p, (size_t)size);
        to_row(b, xd);
        const char* bad = form_apply(d, b, xd, to);
        if (bad) return bad;
        to_stored(b, xd);
        memcpy(p, b, (size_t)size);
        k->changed = 1;
    }
    return NULL;
}

/* ------------------------------------------------------------------ a trade's arrival (online-trades.js tradeEvolution, arrival-show.js arrivalLines)
 * What the PC launcher sends the running game when a traded Pokémon is in the save, as the text of the game's "arrive" command
 * (games/port-patches 107): its place, who it is, whether it evolves by this trade, and the lines the notice and the card show. On
 * the Switch it is put in a file the game reads at its start (patch 107). Checked against the PC's by launcher/test/arrival-test.sh. */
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
    const int nature = nature_of(p.rnd, (unsigned)p.amari);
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
    const int eff = nature_effect(nature_of(p->rnd, (unsigned)p->amari), &up, &down);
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

/* one GBA Pokémon (80 bytes in a box, 100 in the party) as TradeMon; 0: a cleared slot that kept its IDs (bad eggs and wrong checksums stay, to be seen) */
static int import_gba(const TbData* d, const uint8_t* raw, int len, TradeMon* p)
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
    if (!species && !(flags & 7) && sum == le16(raw + 0x1c)) return 0;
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
    return 1;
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
    if (!import_gba(d, raw, len, &m->p)) return;
    m->present = 1;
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
        import_fill(d, &im->party[im->nparty], raw, 100);
        im->nparty += im->party[im->nparty].present;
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
    m->variant = m->size = -1;
    if (!im->present) return;
    const TradeMon* p = &im->p;
    m->species = p->species; m->level = p->level; m->item = p->item; m->friendship = p->friendship; m->ball = p->ball; m->ability = p->ability_slot;
    m->hp = p->hp; m->max_hp = p->stats[0]; m->egg = p->egg; m->rnd = p->rnd; m->trainer = p->ot;
    m->nature = nature_of(p->rnd, (unsigned)p->amari);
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

/* ------------------------------------------------------------------ WISHMAKER Jirachi (wishmaker.js make with bonus-disc.js builtIn's gift)
 * The GBA Pokémon the Bonus Disc's program makes, from the disc's random numbers seeded by the save's trainer ID (colosseumSeed),
 * brought in as an imported one. */
int tb_wishmaker(const TbData* d, const TbReceiver* r, uint32_t trainer_id, uint8_t out[0x138], TbMon* shown, char* why, size_t why_n)
{
    static const uint8_t NICK[10] = {0xc4, 0xc3, 0xcc, 0xbb, 0xbd, 0xc2, 0xc3, 0xff, 0xff, 0xff}, OT[7] = {0xd1, 0xc3, 0xcd, 0xc2, 0xc7, 0xc5, 0xcc};   /* JIRACHI, WISHMKR */
    enum { JIRACHI = 409, OT_ID = 20043, LEVEL = 5, EXP = 156, WISH = 273, CONFUSION = 93, REST = 156, GANLON = 169, SALAC = 170 };
    uint32_t state = ((trainer_id >> 16) ^ trainer_id) & 0xffff, draw[5];
    for (int i = 0; i < 5; i++) { state = state * 0x41c64e6du + 0x6073; draw[i] = state >> 16; }
    const uint32_t pers = draw[0] << 16 | draw[1];
    const int item = (draw[4] / 3) & 1 ? GANLON : SALAC;
    uint8_t part[4][12] = {{0}}, raw[100] = {0};   /* G A E M */
#define LE16(p, v) ((p)[0] = (uint8_t)(v), (p)[1] = (uint8_t)((v) >> 8))
#define LE32(p, v) (LE16(p, v), LE16((p) + 2, (v) >> 16))
    LE16(part[0], JIRACHI); LE16(part[0] + 2, item); LE32(part[0] + 4, EXP); part[0][9] = 100;   /* (the friendship) */
    static const int MOVE[3][2] = {{WISH, 10}, {CONFUSION, 25}, {REST, 10}};
    for (int i = 0; i < 3; i++) { LE16(part[1] + 2 * i, MOVE[i][0]); part[1][8 + i] = (uint8_t)MOVE[i][1]; }
    part[3][1] = 255;   /* (met in a fateful encounter, in Ruby, in a Poké Ball) */
    LE16(part[3] + 2, LEVEL | 2 << 7 | 4 << 11);
    LE32(part[3] + 4, (draw[2] & 0x7fff) | (draw[3] & 0x7fff) << 15);
    unsigned sum = 0;
    for (int i = 0; i < 48; i += 2) sum += le16(part[0] + i);
    LE32(raw, pers); LE32(raw + 4, OT_ID);
    memcpy(raw + 8, NICK, sizeof NICK); memcpy(raw + 0x14, OT, sizeof OT);
    raw[0x12] = 2; raw[0x13] = 2;   /* (English; it has its species) */
    LE16(raw + 0x1c, sum);
    for (int k = 0; k < 4; k++) {
        const uint8_t* from = part[strchr("GAEM", G3_ORDERS[pers % 24][k]) - "GAEM"];
        for (int i = 0; i < 12; i += 4) { const uint32_t v = le32(from + i) ^ pers ^ OT_ID; LE32(raw + 0x20 + 12 * k + i, v); }
    }
    raw[0x54] = LEVEL;
#undef LE32
#undef LE16
    TbImportMon m = {.present = 1};
    import_gba(d, raw, sizeof raw, &m.p);
    char code[8][16], text[8][160];
    if (trade_problems(&m.p, r, 0, code, text, 8)) { snprintf(why, why_n, "%s", text[0]); return 0; }
    trade_write(0, &m.p, out);
    import_mon(shown, &m);
    return 1;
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
    _Static_assert(offsetof(TradeMon, size) == sizeof(DsMon), "DsMon is TradeMon without its size");
    memcpy(&p, &prepared, sizeof prepared);
    p.size = -1;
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
