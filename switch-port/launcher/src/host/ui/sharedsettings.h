/* One set of graphics settings for both games, and each game's own in-game changes (host/ingame.h) over them.
 * - The rows of the Display and Graphics tabs are shared: kept in <Orre folder>/graphics.txt, over each game's launcher.txt.
 *   So are ss_console_rows (the console's and the launcher's own: Frame Tap, output size, menu language), never a game's own.
 * - A change on a game's Settings screen holds for that game (its ingame.txt), also over a row the Switch's tuning holds.
 * - A change of a row here drops that setting's in-game value: in both games for a shared row, else in the game shown.
 * - First start with this (no graphics.txt): the game last shown gives the shared values; where the other game played with
 *   something else, that stays as its in-game value. Nothing a game plays with changes.
 * No libnx and no launcher globals: launcher/test/sharedsettings-test.sh runs it on the PC. */
#ifndef COLO_SHAREDSETTINGS_H
#define COLO_SHAREDSETTINGS_H
#include <sys/stat.h>
#include "ingame.h"

typedef struct { const LRow* rows; int nrows; const LTab* tabs; int ntabs; const char* override_id; const char* dir; const char* name; } SsGame;

static inline int ss_row(const SsGame* g, const char* id)
{
    for (int i = 0; i < g->nrows; i++) if (!strcmp(g->rows[i].id, id)) return i;
    return -1;
}
static inline int ss_option(const LRow* r, const char* value)
{
    for (int i = 0; i < r->nopts; i++) if (!strcmp(r->opts[i].value, value)) return i;
    return -1;
}
/* Rows about the console or the launcher, not about a game: shared like the Display and Graphics tabs (here, not by tab,
 * so the Launcher tab's language is one), and copied into every game's launcher.env at each save (ss_env_patch), so a
 * game NRO started directly from the Homebrew menu plays with them too. One line per row. */
static const char* const ss_console_rows[] = {
    "switch.uiLanguage",   /* the menu language: also the games' Settings and Quit screens (COLO_UI_LANGUAGE) */
    "switch.frameTap",     /* Switch Frame Tap: a sysmodule on the console */
    "switch.outputSize",   /* the picture sent to the screen */
};
static inline int ss_console(const char* id)
{
    for (size_t i = 0; i < sizeof ss_console_rows / sizeof ss_console_rows[0]; i++) if (!strcmp(ss_console_rows[i], id)) return 1;
    return 0;
}
static inline int ss_shared(const SsGame* g, int row)
{
    if (ss_console(g->rows[row].id)) return 1;
    for (int t = 0; t < g->ntabs; t++)
        if (row >= g->tabs[t].first && row < g->tabs[t].first + g->tabs[t].n)
            return !strcmp(g->tabs[t].name, "Display") || !strcmp(g->tabs[t].name, "Graphics");
    return 0;
}
static inline const char* ss_ingame_path(const SsGame* g, char out[320]) { snprintf(out, 320, "%s/ingame.txt", g->dir); return out; }
static inline const char* ss_shared_path(const char* orre, char out[320]) { snprintf(out, 320, "%s/graphics.txt", orre); return out; }

/* the shared values over a game's choices (a value the game doesn't offer is left out) */
static inline void ss_apply(const SsGame* g, const IgList* shared, short* choice)
{
    for (int i = 0; i < g->nrows; i++) {
        const int k = ss_shared(g, i) ? ig_find(shared, g->rows[i].id) : -1;
        const int o = k < 0 ? -1 : ss_option(&g->rows[i], shared->e[k].value);
        if (o >= 0) choice[i] = (short)o;
    }
}
/* graphics.txt from the game's choices; rows this game lacks stay as they were */
static inline void ss_store(const SsGame* g, const char* orre, const short* choice)
{
    static IgList l;
    char path[320];
    const int had = ig_load(ss_shared_path(orre, path), &l);
    int changed = !had;   /* (why: not written again when every value is as it was: the same SD writes at each Play) */
    for (int i = 0; i < g->nrows; i++)
        if (ss_shared(g, i)) {
            const int k = ig_find(&l, g->rows[i].id);
            if (k < 0 || strcmp(l.e[k].value, g->rows[i].opts[choice[i]].value) || l.e[k].env[0]) changed = 1;
            ig_put(&l, g->rows[i].id, g->rows[i].opts[choice[i]].value, "");
        }
    if (changed && !ig_save(path, &l)) fprintf(stderr, "cannot write %s\n", path);
}

/* the player changed row i here: the games' in-game values of that setting are dropped. 1 when one was. */
static inline int ss_changed(const SsGame* games, int ngames, int cur, int row)
{
    const char* id = games[cur].rows[row].id;
    const int shared = ss_shared(&games[cur], row);
    int dropped = 0;
    for (int g = 0; g < ngames; g++) {
        static IgList l;
        char path[320];
        if ((!shared && g != cur) || !ig_load(ss_ingame_path(&games[g], path), &l)) continue;
        if (!ig_del(&l, id)) continue;
        ig_save(path, &l);
        dropped = 1;
    }
    return dropped;
}

/* a game's launcher.txt over the defaults; 0 when it has none */
static inline int ss_read_choices(const SsGame* g, short* choice)
{
    for (int i = 0; i < g->nrows; i++) choice[i] = g->rows[i].def;
    char path[320], l[512];
    snprintf(path, sizeof path, "%s/launcher.txt", g->dir);
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        char* v = strchr(l, '=');
        if (l[0] == '#' || !v) continue;
        *v++ = 0;
        const int i = ss_row(g, l), o = i < 0 ? -1 : ss_option(&g->rows[i], v);
        if (o >= 0) choice[i] = (short)o;
    }
    fclose(f);
    return 1;
}
/* the option a game plays with: the Switch's while the row is held */
static inline int ss_effective(const SsGame* g, const short* choice, int i)
{
    const int o = g->override_id[0] ? ss_row(g, g->override_id) : -1;
    const int free_ = o >= 0 && !strcmp(g->rows[o].opts[choice[o]].value, "true");
    return g->rows[i].lock >= 0 && !free_ ? g->rows[i].lock : choice[i];
}
/* Once, before the first graphics.txt. last: the game shown last. Returns the number of values kept as a game's own. */
static inline int ss_migrate(const SsGame* games, int ngames, int last, const char* orre)
{
    static IgList shared;
    static short base[1024], mine[1024], after[1024];
    char path[320];
    if (ig_load(ss_shared_path(orre, path), &shared)) return 0;
    int from = -1;
    for (int k = 0; k < ngames && from < 0; k++) {
        const int g = (last + k) % ngames;
        if (games[g].nrows <= 1024 && ss_read_choices(&games[g], base)) from = g;
    }
    if (from < 0) return 0;   /* (a new card: nothing chosen yet) */
    shared.n = 0;
    for (int i = 0; i < games[from].nrows; i++)
        if (ss_shared(&games[from], i)) ig_put(&shared, games[from].rows[i].id, games[from].rows[i].opts[base[i]].value, "");
    int kept = 0;
    for (int g = 0; g < ngames; g++) {
        const SsGame* G = &games[g];
        if (g == from || G->nrows > 1024 || !ss_read_choices(G, mine)) continue;
        static IgList own;
        char own_path[320];
        ig_load(ss_ingame_path(G, own_path), &own);
        memcpy(after, mine, sizeof *mine * (size_t)G->nrows);
        ss_apply(G, &shared, after);
        int n = 0;
        for (int i = 0; i < G->nrows; i++) {
            if (!ss_shared(G, i) || ss_console(G->rows[i].id) || !strcmp(G->rows[i].id, G->override_id) || ig_find(&own, G->rows[i].id) >= 0) continue;
            const int was = ss_effective(G, mine, i);
            if (was == ss_effective(G, after, i)) continue;
            ig_put(&own, G->rows[i].id, G->rows[i].opts[was].value, G->rows[i].opts[was].env);
            n++;
        }
        if (n && !ig_save(own_path, &own)) return kept;   /* (graphics.txt not written: tried again next start) */
        kept += n;
    }
    ig_save(path, &shared);
    return kept;
}

/* A console row is never a game's own: an entry an older first start kept in ingame.txt (Frame Tap, output size) goes,
 * else the game (ig_apply) plays with it over the shared value. Returns the number dropped. */
static inline int ss_forget_console(const SsGame* g)
{
    static IgList l;
    char path[320];
    if (!ig_load(ss_ingame_path(g, path), &l)) return 0;
    int n = 0;
    for (size_t i = 0; i < sizeof ss_console_rows / sizeof ss_console_rows[0]; i++) n += ig_del(&l, ss_console_rows[i]);
    if (n && !ig_save(path, &l)) return 0;
    return n;
}

/* A game's launcher.env with row r at option o: the lines of every variable an option of r sets go, then o's lines. A
 * game never played (no file) is left alone. 1 when written. */
static inline int ss_env_patch(const char* path, const LRow* r, int o)
{
    static char in[65536], out[65536 + 1024];
    char keys[16][64];
    int nkeys = 0;
    for (int k = 0; k < r->nopts; k++)
        for (const char* l = r->opts[k].env; *l;) {
            const size_t len = strcspn(l, "\n"), eq = strcspn(l, "=");
            if (eq < len && eq < sizeof keys[0] && nkeys < 16) { memcpy(keys[nkeys], l, eq); keys[nkeys++][eq] = 0; }
            l += len + (l[len] == '\n');
        }
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    const size_t got = fread(in, 1, sizeof in - 1, f);
    fclose(f);
    in[got] = 0;
    size_t n = 0;
    static char dropped[4096];   /* (the row's lines the file has, in its order) */
    size_t nd = 0;
    for (const char* l = in; *l;) {
        const size_t len = strcspn(l, "\n");
        int drop = 0;
        for (int k = 0; k < nkeys && !drop; k++) drop = !strncmp(l, keys[k], strlen(keys[k])) && l[strlen(keys[k])] == '=';
        if (!drop) { memcpy(out + n, l, len); n += len; out[n++] = '\n'; }
        else if (nd + len + 1 < sizeof dropped) { memcpy(dropped + nd, l, len); nd += len; dropped[nd++] = '\n'; }
        else nd = sizeof dropped;   /* (too many to compare: written) */
        l += len + (l[len] == '\n');
    }
    const char* e = r->opts[o].env;
    /* why: at each Play this ran for 3 rows x 2 games and rewrote every file (141-283 ms on the console for the leaving's
     * settings step): env_save writes the row's lines in its own place, this moved them to the end, so the bytes never
     * matched. A file whose lines of the row are already exactly the option's (wherever they stand) stays (1: it holds
     * the row's option; 2: not written). */
    {
        const size_t el = strlen(e), want = el + (el && e[el - 1] != '\n');
        if (nd == want && !memcmp(dropped, e, el) && (want == el || dropped[el] == '\n')) return 2;
    }
    if (*e) n += (size_t)snprintf(out + n, sizeof out - n, "%s%s", e, e[strlen(e) - 1] == '\n' ? "" : "\n");
    char tmp[340];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, "w");
    if (!f) return 0;
    const int ok = fwrite(out, 1, n, f) == n;
    if (fclose(f) || !ok) { remove(tmp); return 0; }
    remove(path);   /* (the Switch's rename doesn't replace a file) */
    return rename(tmp, path) == 0;
}

/* the row's note where a game has its own in-game value: "Set in-game: Colosseum 4x. ..." ("" without one). A row that
 * isn't shared only names the game shown (cur): changing it here drops only that one. */
static inline const char* ss_note(const SsGame* games, int ngames, int cur, const IgList* own, const char* id, const char* lead, const char* tail)
{
    static char t[256];
    size_t n = 0;
    t[0] = 0;
    const int row = ss_row(&games[cur], id), shared = row >= 0 && ss_shared(&games[cur], row);
    for (int g = 0; g < ngames; g++) {
        if (!shared && g != cur) continue;
        const int k = ig_find(&own[g], id), i = k < 0 ? -1 : ss_row(&games[g], id);
        const int o = i < 0 ? -1 : ss_option(&games[g].rows[i], own[g].e[k].value);
        if (o < 0 || n >= sizeof t) continue;
        n += (size_t)snprintf(t + n, sizeof t - n, "%s %s %s", n ? "," : lead, games[g].name, games[g].rows[i].opts[o].label);
    }
    if (n && n < sizeof t) snprintf(t + n, sizeof t - n, ". %s", tail);
    return t;
}
#endif
