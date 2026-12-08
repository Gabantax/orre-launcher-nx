/* The launcher on the Switch: the launcher (src/ of this repository) built for the console. Its pages, settings,
 * texts, choices, changelog and pictures come from the launcher itself through switch-port/launcher/gen.js
 * (launcher_data.c, made at each build); this file only shows them: the Play screen, Saves, Settings and What's
 * new, as the launcher lays them out, worked with the Joy-Con or the touch screen.
 *
 * On a PC the launcher starts the game with the variables its settings make (port.js buildEnvironment). Here it
 * writes them to COLO_SWITCH_DIR/launcher.env, which main.c's switch_settings reads before settings.txt (so a line
 * there still wins, for tests); the choices themselves are kept in launcher.txt (id=value, the launcher's ids).
 * Save backups are the launcher's (saves.js): backups/<id>/files and a manifest.json with each file's SHA-256, made
 * before playing unless Back up automatically is off, and before a restore. Drawn with SDL's renderer and Inter (the
 * launcher's typeface, built in for hdfont.c), all of it gone again before the game opens its own window. */
#ifdef __SWITCH__
#include "colo.h"
#include "launcher.h"
#ifndef COLO_XD
#define COLO_XD 0
#endif
#ifndef GAME_ID   /* (a PC port without game.h) */
#define GAME_ID "GC6E01"
#define GAME_NAME "Pokemon Colosseum"
#endif
#include <switch.h>
#include <SDL.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>
#define STBTT_STATIC   /* (hdfont.c has its own copy, static too) */
#define STB_TRUETYPE_IMPLEMENTATION
#include "../ext/stb/stb_truetype.h"

extern const unsigned char colo_inter_ttf[];

/* ---------------------------------------------------------------- the game shown
 * Its folder, disc and memory card, and the launcher's data for it (launcher_data.c, by gen.js). A game's NRO has
 * its own one; the Orre Launcher (ORRE_LAUNCHER: switch-port/orre) both games', the game picker choosing between them
 * (each data file's names prefixed colo_ and xd_ there). */
typedef struct {
    const LRow* rows; const LTab* tabs; int ntabs, nrows; const char* override_id; const char* locked_note; const short* env_order;
    const LRelease* releases; int nreleases; const LStrings* str; const LPalette* pal; const char* autobackup_label; const char* autobackup_help;
    const LRandBit* rand; int nrand, rand_parts, rand_game_gens, generations; const unsigned char* relearner_bin; int relearner_len; const LPromptStrip* prompts; int nprompts; const char* prompts_stamp;
    const LGame* games; int ngames; const char* switch_label; const LReason* reasons; int nreasons; const int* extra_cp; int nextra;
    const unsigned char *bg_rgba, *mark_rgba; int bg_w, bg_h, mark_w, mark_h;
} LData;
#define LDATA_DECL(p) extern const LRow p##lnc_rows[]; extern const LTab p##lnc_tabs[]; extern const int p##lnc_ntabs, p##lnc_nrows; \
    extern const char* const p##lnc_override_id; extern const char* const p##lnc_locked_note; extern const short p##lnc_env_order[]; \
    extern const LRelease p##lnc_releases[]; extern const int p##lnc_nreleases; extern const LStrings p##lnc_str; extern const LPalette p##lnc_pal; \
    extern const char* const p##lnc_autobackup_label; extern const char* const p##lnc_autobackup_help; extern const LRandBit p##lnc_rand[]; \
    extern const int p##lnc_nrand, p##lnc_rand_parts, p##lnc_rand_game_gens, p##lnc_generations; extern const LPromptStrip p##lnc_prompts[]; \
    extern const unsigned char p##lnc_relearner_bin[]; extern const int p##lnc_relearner_len; \
    extern const int p##lnc_nprompts; extern const char* const p##lnc_prompts_stamp; extern const LGame p##lnc_games[]; extern const int p##lnc_ngames; \
    extern const char* const p##lnc_switch_label; extern const LReason p##lnc_reasons[]; extern const int p##lnc_nreasons; \
    extern const int p##lnc_extra_cp[]; extern const int p##lnc_nextra; extern const unsigned char p##lnc_bg_rgba[], p##lnc_mark_rgba[]; \
    extern const int p##lnc_bg_w, p##lnc_bg_h, p##lnc_mark_w, p##lnc_mark_h;
#define LDATA_FILL(d, p) do { LData* d_ = (d); \
    d_->rows = p##lnc_rows; d_->tabs = p##lnc_tabs; d_->ntabs = p##lnc_ntabs; d_->nrows = p##lnc_nrows; d_->override_id = p##lnc_override_id; \
    d_->locked_note = p##lnc_locked_note; d_->env_order = p##lnc_env_order; d_->releases = p##lnc_releases; d_->nreleases = p##lnc_nreleases; \
    d_->str = &p##lnc_str; d_->pal = &p##lnc_pal; d_->autobackup_label = p##lnc_autobackup_label; d_->autobackup_help = p##lnc_autobackup_help; \
    d_->rand = p##lnc_rand; d_->nrand = p##lnc_nrand; d_->rand_parts = p##lnc_rand_parts; d_->rand_game_gens = p##lnc_rand_game_gens; \
    d_->generations = p##lnc_generations; d_->relearner_bin = p##lnc_relearner_bin; d_->relearner_len = p##lnc_relearner_len; d_->prompts = p##lnc_prompts; d_->nprompts = p##lnc_nprompts; d_->prompts_stamp = p##lnc_prompts_stamp; \
    d_->games = p##lnc_games; d_->ngames = p##lnc_ngames; d_->switch_label = p##lnc_switch_label; d_->reasons = p##lnc_reasons; \
    d_->nreasons = p##lnc_nreasons; d_->extra_cp = p##lnc_extra_cp; d_->nextra = p##lnc_nextra; d_->bg_rgba = p##lnc_bg_rgba; \
    d_->mark_rgba = p##lnc_mark_rgba; d_->bg_w = p##lnc_bg_w; d_->bg_h = p##lnc_bg_h; d_->mark_w = p##lnc_mark_w; d_->mark_h = p##lnc_mark_h; } while (0)
typedef struct { const char* id; const char* name; const char* disc_id; const char* dir; const char* saves; LData d; } LGameCtx;
static LGameCtx gctx[2];
static int ngctx;
static LGameCtx* gm;     /* the game shown */
static const LData* ld;  /* its launcher data */
#ifdef ORRE_LAUNCHER
LDATA_DECL(colo_)
LDATA_DECL(xd_)
#endif
static void games_init(void)
{
    if (ngctx) return;
#ifdef ORRE_LAUNCHER
    gctx[0] = (LGameCtx){ "colosseum", "Pokemon Colosseum", "GC6E01", ORRE_DIR "/colosseum", "/data/colo-port/card-a" };
    LDATA_FILL(&gctx[0].d, colo_);
    gctx[1] = (LGameCtx){ "xd", "Pokemon XD: Gale of Darkness", "GXXE01", ORRE_DIR "/pokemon-xd", "/data/colo-port/xd/card-a" };
    LDATA_FILL(&gctx[1].d, xd_);
    ngctx = 2;
#else
    /* (GAME_ID and GAME_NAME: the PC port's game.h, for the game this NRO is) */
    gctx[0] = (LGameCtx){ COLO_XD ? "xd" : "colosseum", GAME_NAME, GAME_ID, COLO_SWITCH_DIR, COLO_XD ? "/data/colo-port/xd/card-a" : "/data/colo-port/card-a" };
    LDATA_FILL(&gctx[0].d, );
    ngctx = 1;
#endif
    gm = &gctx[0]; ld = &gm->d;
}
/* a path in the game's folder (a few at a time: rotating buffers) */
static const char* gpath(const char* rest)
{
    static char b[8][320]; static int k;
    k = (k + 1) & 7;
    snprintf(b[k], sizeof b[k], "%s%s", gm->dir, rest);
    return b[k];
}
#define DIR_ (gm->dir)
#define CHOICES gpath("/launcher.txt")
#define ENVFILE gpath("/launcher.env")
#define SAVES gpath(gm->saves)
#define BACKUPS gpath("/backups")
#define PROMPTS gpath("/prompts")   /* the button prompts' strips (prompts_make) */
static int prompts_ready;

/* ---------------------------------------------------------------- the choices */
static short* choice;        /* per row: its option */
static int auto_backups = 1;

static int option_of(const LRow* r, const char* v)
{
    for (int i = 0; i < r->nopts; i++) if (!strcmp(r->opts[i].value, v)) return i;
    return -1;
}

/* the randomizer's seed (the launcher's randomizerSeed): eight hex digits, made when the randomizer is first turned on */
static char rand_seed[9];
static void rand_new_seed(void) { u32 v = 0; randomGet(&v, sizeof v); snprintf(rand_seed, sizeof rand_seed, "%08X", v); }

static void choices_load(void)
{
    choice = malloc(sizeof *choice * (ld->nrows ? ld->nrows : 1));
    for (int i = 0; i < ld->nrows; i++) choice[i] = ld->rows[i].def;
    FILE* f = fopen(CHOICES, "r");
    if (!f) return;
    char l[512];
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        char* e = strchr(l, '=');
        if (l[0] == '#' || !e) continue;
        *e = 0;
        if (!strcmp(l, "autoBackups")) { auto_backups = strcmp(e + 1, "false") != 0; continue; }
        if (!strcmp(l, "randomizerSeed")) {
            const char* v = e + 1; size_t n = strlen(v);
            if (n >= 1 && n <= 8 && strspn(v, "0123456789ABCDEFabcdef") == n) {
                snprintf(rand_seed, sizeof rand_seed, "%08lX", strtoul(v, NULL, 16));
            }
            continue;
        }
        for (int i = 0; i < ld->nrows; i++)
            if (!strcmp(ld->rows[i].id, l)) { int o = option_of(&ld->rows[i], e + 1); if (o >= 0) choice[i] = o; }
    }
    fclose(f);
}

static int write_file(const char* path, const char* text)
{
    char tmp[300]; snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE* f = fopen(tmp, "w");
    if (!f) return 0;
    fputs(text, f);
    if (fclose(f)) return 0;
    remove(path);
    return rename(tmp, path) == 0;
}

static int row_on(const char* id);
static void choices_save(void)
{
    static char t[16384];
    size_t n = snprintf(t, sizeof t, "# The launcher's settings (its ids and values), kept by the launcher on the Switch.\nautoBackups=%s\n",
                        auto_backups ? "true" : "false");
    for (int i = 0; i < ld->nrows && n < sizeof t; i++) n += snprintf(t + n, sizeof t - n, "%s=%s\n", ld->rows[i].id, ld->rows[i].opts[choice[i]].value);
    if (!rand_seed[0] && row_on("randomizer")) rand_new_seed();   /* (kept from the first Play on: a new save takes it) */
    if (rand_seed[0] && n < sizeof t) n += snprintf(t + n, sizeof t - n, "randomizerSeed=%s\n", rand_seed);
    if (!write_file(CHOICES, t)) colo_log("launcher: cannot write %s\n", CHOICES);
}

static int effective(int i);   /* (below) */
static int dep_on(int i);

/* A variable of fields several rows set (COLO_DIFFICULTY): each row's line has its own fields and '*' for the others
 * (gen.js); they are put together here, 0 where no row says, and written as one line. */
typedef struct { char key[40]; int n; char f[8][24]; } Merge;
static int merge_add(Merge* m, int* nm, const char* line)
{
    const char* eq = strchr(line, '=');
    if (!eq || !strchr(eq, '*') || eq - line >= (int)sizeof m->key) return 0;
    Merge* g = NULL;
    for (int i = 0; i < *nm; i++) if (!strncmp(m[i].key, line, eq - line) && !m[i].key[eq - line]) g = &m[i];
    if (!g) {
        if (*nm >= 4) return 0;
        g = &m[(*nm)++];
        memset(g, 0, sizeof *g);
        memcpy(g->key, line, eq - line);
    }
    int k = 0;
    for (const char* p = eq + 1; k < 8; k++) {
        size_t l = strcspn(p, ":");
        if (k >= g->n) { strcpy(g->f[k], "0"); g->n = k + 1; }
        if (!(l == 1 && *p == '*') && l < sizeof g->f[k]) { memcpy(g->f[k], p, l); g->f[k][l] = 0; }
        if (!p[l]) break;
        p += l + 1;
    }
    return 1;
}
static int row_on(const char* id);

static const char* row_value(const char* id)   /* a row's value in effect, or "" */
{
    for (int i = 0; i < ld->nrows; i++) if (!strcmp(ld->rows[i].id, id)) return ld->rows[i].opts[effective(i)].value;
    return "";
}
static int file_there(const char* path) { struct stat st; return stat(path, &st) == 0; }

/* The later generations' file for the battle rules and Generation 4 Pokémon chosen, and Colosseum's Move Relearner, as
 * switch-port/sd-extras.js names it (its fileName): rules4.bin, pokemon4.bin, rules4-pokemon4-relearner.bin. The Move
 * Relearner's alone (relearner.bin) is the launcher's own, written here; an SD card from before the relearner's files
 * gets the generations without it. 0: none chosen; -1: chosen, but not on the SD card. */
static int generations_file(char* out, size_t n)
{
    if (!ld->generations) return 0;
    const int rules = atoi(row_value("battleRules")), pokemon4 = row_on("generation4Pokemon"), relearner = row_on("moveRelearner");
    char name[64] = "";
    if (rules > 3) snprintf(name, sizeof name, "rules%d", rules);
    if (pokemon4) snprintf(name + strlen(name), sizeof name - strlen(name), "%spokemon4", name[0] ? "-" : "");
    const size_t gens = strlen(name);
    if (relearner) snprintf(name + gens, sizeof name - gens, "%srelearner", gens ? "-" : "");
    if (!name[0]) return 0;
    snprintf(out, n, "%s/generations/%s.bin", DIR_, name);
    if (file_there(out)) return 1;
    if (relearner && !gens) {
        char d[300];
        snprintf(d, sizeof d, "%s/generations", DIR_);
        mkdir(d, 0755);
        FILE* f = fopen(out, "wb");
        if (f) { int ok = fwrite(ld->relearner_bin, 1, ld->relearner_len, f) == (size_t)ld->relearner_len; if (fclose(f) || !ok) remove(out); }
        return file_there(out) ? 1 : -1;
    }
    if (relearner) {
        name[gens] = 0;
        snprintf(out, n, "%s/generations/%s.bin", DIR_, name);
        if (file_there(out)) { colo_log("launcher: %s has no Move Relearner version (sd-extras.js makes it): played without it\n", out); return 1; }
    }
    return -1;
}
/* The language pack chosen, in its folder on the SD card (sd-extras.js puts the launcher's there). 0: English;
 * -1: chosen, but not there. */
static int language_folder(char* out, size_t n)
{
    const char* code = row_value("language");
    if (!*code || !strcmp(code, "en")) return 0;
    snprintf(out, n, "%s/languages/%s", DIR_, code);
    char p[600];
    snprintf(p, sizeof p, "%s/pack.json", out);
    if (file_there(p)) return 1;
    snprintf(p, sizeof p, "%s/text.txt", out);
    return file_there(p) ? 1 : -1;
}

/* COLO_RANDOMIZER=SEED:OPTIONS:GENERATIONS, as the launcher's randomizer.js environmentValue makes it: none when no part
 * of the game is chosen to change (a new save is then the normal game), and the game's own three generations when none
 * is chosen */
static int randomizer_env(char* out, size_t n)
{
    unsigned options = 0, gens = 0;
    for (int i = 0; i < ld->nrand; i++)
        if (row_on(ld->rand[i].id)) {
            if (ld->rand[i].generation == 2) {   /* the fourth: only with Generation 4 Pokémon in the game */
                char f[300];
                if (row_on("generation4Pokemon") && generations_file(f, sizeof f) == 1) gens |= ld->rand[i].bit;
            } else if (ld->rand[i].generation) gens |= ld->rand[i].bit;
            else options |= ld->rand[i].bit;
        }
    if (!(options & (unsigned)ld->rand_parts)) return 0;
    if (!gens) gens = (unsigned)ld->rand_game_gens;
    if (!rand_seed[0]) rand_new_seed();
    snprintf(out, n, "COLO_RANDOMIZER=%s:%u:%u", rand_seed, options, gens);
    return 1;
}

/* what the game reads: as the launcher starts it */
static void env_save(void)
{
    static char t[16384];
    size_t n = snprintf(t, sizeof t, "# Written by the launcher at each Play, from launcher.txt: the game's variables, as the launcher sets them on a PC.\n"
                                     "# (settings.txt is read after this file: a line there wins.)\n");
    Merge merged[4];
    int nmerged = 0;
    for (int k = 0; k < ld->nrows && n < sizeof t; k++) {
        int i = ld->env_order[k];
        const char* e = ld->rows[i].opts[effective(i)].env;
        char rz[600];
        if (!strcmp(e, "COLO_RANDOMIZER=@RANDOMIZER@")) e = randomizer_env(rz, sizeof rz) ? rz : "";
        else if (!strcmp(e, "COLO_LANGUAGE=@LANGUAGE@")) {
            char d[512];
            if (language_folder(d, sizeof d) == 1) { snprintf(rz, sizeof rz, "COLO_LANGUAGE=%s", d); e = rz; } else e = "";
        }
        if (ld->rows[i].launcher_only || !*e || !dep_on(i)) continue;
        /* (an option's env may be several lines) */
        for (const char* l = e; *l && n < sizeof t;) {
            size_t len = strcspn(l, "\n");
            char line[600];
            snprintf(line, sizeof line, "%.*s", (int)len, l);
            if (!merge_add(merged, &nmerged, line)) n += snprintf(t + n, sizeof t - n, "%s\n", line);
            l += len + (l[len] == '\n');
        }
    }
    for (int m = 0; m < nmerged && n < sizeof t; m++) {
        n += snprintf(t + n, sizeof t - n, "%s=", merged[m].key);
        for (int k = 0; k < merged[m].n && n < sizeof t; k++) n += snprintf(t + n, sizeof t - n, "%s%s", k ? ":" : "", merged[m].f[k]);
        if (n < sizeof t) n += snprintf(t + n, sizeof t - n, "\n");
    }
    if (prompts_ready && n < sizeof t) n += snprintf(t + n, sizeof t - n, "SMS_BUTTON_PROMPT_DIR=%s\n", PROMPTS);   /* (prompts_make) */
    {   /* the later generations' file (the battle rules' and Generation 4 Pokémon rows) */
        char g[300];
        if (generations_file(g, sizeof g) == 1 && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_POKEMON_PACKS=%s\n", g);
    }
    if (!write_file(ENVFILE, t)) colo_log("launcher: cannot write %s\n", ENVFILE);
}

static int row_on(const char* id)   /* a switch row's state */
{
    for (int i = 0; i < ld->nrows; i++) if (!strcmp(ld->rows[i].id, id)) return !strcmp(ld->rows[i].opts[choice[i]].value, "true");
    return 0;
}

/* a row's option in effect: the Switch's value while the row is held (the override row off), else the player's */
static int held(int i) { return ld->rows[i].lock >= 0 && !(*ld->override_id && row_on(ld->override_id)); }
static int effective(int i) { return held(i) ? ld->rows[i].lock : choice[i]; }
/* a row that only matters with another one on (Exp All's share, the difficulty's Higher than): on as the launcher has it
 * enabled, greyed out and not written otherwise */
static int dep_on(int i) { const LRow* r = &ld->rows[i]; return r->dep < 0 || ((r->dep_mask >> effective(r->dep)) & 1); }

/* ---------------------------------------------------------------- files */
static int copy_file(const char* from, const char* to)
{
    FILE* a = fopen(from, "rb");
    if (!a) return 0;
    FILE* b = fopen(to, "wb");
    if (!b) { fclose(a); return 0; }
    static char buf[64 << 10];
    size_t n; int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) { ok = 0; break; }
    if (ferror(a)) ok = 0;
    fclose(a);
    if (fclose(b)) ok = 0;
    return ok;
}

static void remove_tree(const char* path)
{
    DIR* d = opendir(path);
    if (!d) { remove(path); return; }
    struct dirent* e;
    char p[768];
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        remove_tree(p);
    }
    closedir(d);
    rmdir(path);
}

static int sha256_file(const char* path, char hex[65])
{
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    Sha256Context c; sha256ContextCreate(&c);
    static u8 buf[64 << 10];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) sha256ContextUpdate(&c, buf, n);
    fclose(f);
    u8 h[32]; sha256ContextGetHash(&c, h);
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", h[i]);
    return 1;
}


/* ---------------------------------------------------------------- button prompts (the launcher's src/prompts.js)
 * The launcher draws one strip of 64x64 icons per style for the game's button prompts (SMS_BUTTON_PROMPT_DIR/<style>.png);
 * on the Switch they are drawn here, from the icons gen.js took from prompts.js (ld->prompts), with the shapes and
 * sizes of its drawIcon, in software: each pixel from 4x4 samples, onto a transparent strip, saved as PNG. Made again
 * when what they show changes (ld->prompts_stamp). */
#define PCELL 64
#define PCELLS 14
#define PW (PCELL * PCELLS)
static float* pbuf;   /* premultiplied RGBA */
typedef int (*Inside)(const void* sh, float x, float y);
/* a shape onto the strip in a colour, over the box it can reach */
static void prim(Inside in, const void* sh, float x0, float y0, float x1, float y1, unsigned rgb, float alpha)
{
    int ix0 = (int)floorf(fmaxf(0, x0)), iy0 = (int)floorf(fmaxf(0, y0)), ix1 = (int)ceilf(fminf(PW, x1)), iy1 = (int)ceilf(fminf(PCELL, y1));
    const float r = ((rgb >> 16) & 255) / 255.f, g = ((rgb >> 8) & 255) / 255.f, b = (rgb & 255) / 255.f;
    for (int y = iy0; y < iy1; y++)
        for (int x = ix0; x < ix1; x++) {
            int n = 0;
            for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) n += in(sh, x + (sx + .5f) / 4, y + (sy + .5f) / 4);
            if (!n) continue;
            float a = alpha * n / 16.f, *d = pbuf + 4 * (y * PW + x);
            d[0] = r * a + d[0] * (1 - a); d[1] = g * a + d[1] * (1 - a); d[2] = b * a + d[2] * (1 - a); d[3] = a + d[3] * (1 - a);
        }
}
typedef struct { float cx, cy, r0, r1; } Ring;   /* a disc (r0 0) or a ring */
static int in_ring(const void* p, float x, float y) { const Ring* s = p; float d = hypotf(x - s->cx, y - s->cy); return d <= s->r1 && d >= s->r0; }
static void pdisc(float cx, float cy, float r, unsigned c) { Ring s = {cx, cy, 0, r}; prim(in_ring, &s, cx - r, cy - r, cx + r, cy + r, c, 1); }
static void pring(float cx, float cy, float r, float w, unsigned c) { Ring s = {cx, cy, r - w / 2, r + w / 2}; prim(in_ring, &s, cx - r - w, cy - r - w, cx + r + w, cy + r + w, c, 1); }
typedef struct { float x, y, w, h, r; } RRect;
static int in_rrect(const void* p, float x, float y)
{
    const RRect* s = p;
    if (x < s->x || y < s->y || x > s->x + s->w || y > s->y + s->h) return 0;
    float r = fminf(s->r, fminf(s->w, s->h) / 2), cx = fminf(fmaxf(x, s->x + r), s->x + s->w - r), cy = fminf(fmaxf(y, s->y + r), s->y + s->h - r);
    return hypotf(x - cx, y - cy) <= r;
}
static void prrect(float x, float y, float w, float h, float r, unsigned c) { RRect s = {x, y, w, h, r}; prim(in_rrect, &s, x, y, x + w, y + h, c, 1); }
typedef struct { float ax, ay, bx, by, hw; } Seg;   /* a line with round ends */
static int in_seg(const void* p, float x, float y)
{
    const Seg* s = p;
    float dx = s->bx - s->ax, dy = s->by - s->ay, t = ((x - s->ax) * dx + (y - s->ay) * dy) / fmaxf(1e-6f, dx * dx + dy * dy);
    t = fminf(1, fmaxf(0, t));
    return hypotf(x - s->ax - t * dx, y - s->ay - t * dy) <= s->hw;
}
static void pline(float ax, float ay, float bx, float by, float w, unsigned c)
{
    Seg s = {ax, ay, bx, by, w / 2};
    prim(in_seg, &s, fminf(ax, bx) - w, fminf(ay, by) - w, fmaxf(ax, bx) + w, fmaxf(ay, by) + w, c, 1);
}
typedef struct { float x[24], y[24]; int n; } Poly;   /* convex */
static int in_poly(const void* p, float x, float y)
{
    const Poly* s = p; int pos = 0, neg = 0;
    for (int i = 0; i < s->n; i++) {
        int j = (i + 1) % s->n;
        float c = (s->x[j] - s->x[i]) * (y - s->y[i]) - (s->y[j] - s->y[i]) * (x - s->x[i]);
        if (c > 0) pos = 1; else if (c < 0) neg = 1;
    }
    return !(pos && neg);
}
static void ppoly(const Poly* s, unsigned c)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < s->n; i++) { x0 = fminf(x0, s->x[i]); x1 = fmaxf(x1, s->x[i]); y0 = fminf(y0, s->y[i]); y1 = fmaxf(y1, s->y[i]); }
    prim(in_poly, s, x0, y0, x1, y1, c, 1);
}
/* text centred at (cx, cy) in bold-ish Inter, shrunk until it fits width, as prompts.js label does */
static void plabel(const char* t, float cx, float cy, float size, float width, unsigned c)
{
    stbtt_fontinfo fi;
    stbtt_InitFont(&fi, colo_inter_ttf, stbtt_GetFontOffsetForIndex(colo_inter_ttf, 0));
    int cps[32], n = 0;
    for (const unsigned char* p = (const unsigned char*)t; *p && n < 32;) {   /* (UTF-8) */
        int cp = *p++;
        if (cp >= 0xE0) { cp = (cp & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
        else if (cp >= 0xC0) { cp = (cp & 31) << 6 | (p[0] & 63); p += 1; }
        cps[n++] = cp;
    }
    float px = size, scale = 0, w = 0;
    for (;; px--) {
        scale = stbtt_ScaleForPixelHeight(&fi, px * 1.21f);   /* (a CSS font size is the em, not ascent to descent) */
        w = 0;
        for (int i = 0; i < n; i++) { int adv, lsb; stbtt_GetCodepointHMetrics(&fi, cps[i], &adv, &lsb); w += adv * scale; if (i + 1 < n) w += stbtt_GetCodepointKernAdvance(&fi, cps[i], cps[i + 1]) * scale; }
        if (w <= width || px <= 9) break;
    }
    int asc, desc, gap; stbtt_GetFontVMetrics(&fi, &asc, &desc, &gap);
    const float base = cy + (asc + desc) * scale / 2 + px * 0.05f;
    float x = cx - w / 2;
    const float r = ((c >> 16) & 255) / 255.f, g = ((c >> 8) & 255) / 255.f, b = (c & 255) / 255.f;
    for (int i = 0; i < n; i++) {
        int bw, bh, ox, oy;
        float sx = x - floorf(x);
        unsigned char* bm = stbtt_GetCodepointBitmapSubpixel(&fi, scale * 1.06f, scale, sx, 0, cps[i], &bw, &bh, &ox, &oy);   /* (a little wider: the launcher's 700 weight) */
        for (int yy = 0; yy < bh; yy++)
            for (int xx = 0; xx < bw; xx++) {
                int X = (int)floorf(x) + ox + xx, Y = (int)floorf(base) + oy + yy;
                if (X < 0 || Y < 0 || X >= PW || Y >= PCELL || !bm[yy * bw + xx]) continue;
                float a = bm[yy * bw + xx] / 255.f, *d = pbuf + 4 * (Y * PW + X);
                d[0] = r * a + d[0] * (1 - a); d[1] = g * a + d[1] * (1 - a); d[2] = b * a + d[2] * (1 - a); d[3] = a + d[3] * (1 - a);
            }
        stbtt_FreeBitmap(bm, NULL);
        int adv, lsb; stbtt_GetCodepointHMetrics(&fi, cps[i], &adv, &lsb);
        x += adv * scale;
        if (i + 1 < n) x += stbtt_GetCodepointKernAdvance(&fi, cps[i], cps[i + 1]) * scale;
    }
}
/* the trigger's outline, inset by d: straight sides, a curved top (prompts.js: quadratic curves) */
static void trigger_poly(Poly* p, float x, float d)
{
    const float cx = x + PCELL / 2.f;
    p->n = 0;
    p->x[p->n] = x + 8 + d; p->y[p->n++] = 56 - d;
    for (int i = 0; i <= 8; i++) {   /* (x+8, 20) -> (cx, 6) through (x+8, 6), then on to (x+56, 20) through (x+56, 6) */
        float t = i / 8.f, u = 1 - t;
        p->x[p->n] = u * u * (x + 8 + d) + 2 * u * t * (x + 8 + d) + t * t * cx; p->y[p->n++] = u * u * 20 + 2 * u * t * (6 + d) + t * t * (6 + d);
    }
    for (int i = 1; i <= 8; i++) {
        float t = i / 8.f, u = 1 - t;
        p->x[p->n] = u * u * cx + 2 * u * t * (x + 56 - d) + t * t * (x + 56 - d); p->y[p->n++] = u * u * (6 + d) + 2 * u * t * (6 + d) + t * t * 20;
    }
    p->x[p->n] = x + 56 - d; p->y[p->n++] = 56 - d;
}
#define STROKE 0x0b0d10
#define GREY 0x3a4049
static void draw_prompt(const LPromptIcon* it, float x)
{
    const float cx = x + PCELL / 2.f, cy = PCELL / 2.f;
    /* (prompts.js outlined: a fill, then a 3 px stroke on the edge) */
    switch (it->kind) {
    case 0: break;
    case 1:   /* face */
        pdisc(cx, cy, 28.5f, STROKE); pdisc(cx, cy, 25.5f, (unsigned)it->fill);
        if (it->symbol) {
            const unsigned ink = (unsigned)it->ink; const float w = 4.5f;
            if (it->symbol == 1) { pline(cx - 10, cy - 10, cx + 10, cy + 10, w, ink); pline(cx + 10, cy - 10, cx - 10, cy + 10, w, ink); }
            if (it->symbol == 2) pring(cx, cy, 11, w, ink);
            if (it->symbol == 3) { pline(cx - 10, cy - 10, cx + 10, cy - 10, w, ink); pline(cx + 10, cy - 10, cx + 10, cy + 10, w, ink);
                                   pline(cx + 10, cy + 10, cx - 10, cy + 10, w, ink); pline(cx - 10, cy + 10, cx - 10, cy - 10, w, ink); }
            if (it->symbol == 4) { pline(cx, cy - 12, cx + 12, cy + 9, w, ink); pline(cx + 12, cy + 9, cx - 12, cy + 9, w, ink); pline(cx - 12, cy + 9, cx, cy - 12, w, ink); }
        } else plabel(it->text, cx, cy, 34, 40, 0xffffff);
        break;
    case 2:   /* shoulder */
        prrect(x + 2.5f, 12.5f, PCELL - 5, 39, 13.5f, STROKE); prrect(x + 5.5f, 15.5f, PCELL - 11, 33, 10.5f, it->fill >= 0 ? (unsigned)it->fill : GREY);
        plabel(it->text, cx, cy, 26, PCELL - 16, 0xffffff);
        break;
    case 3: {   /* trigger */
        Poly p; trigger_poly(&p, x, -1.5f); ppoly(&p, STROKE); trigger_poly(&p, x, 1.5f); ppoly(&p, GREY);
        plabel(it->text, cx, 34, 26, PCELL - 20, 0xffffff);
        break;
    }
    case 4:   /* pill */
        prrect(x + 1.5f, 14.5f, PCELL - 3, 35, 17.5f, STROKE); prrect(x + 4.5f, 17.5f, PCELL - 9, 29, 14.5f, GREY);
        plabel(it->text, cx, cy, 22, PCELL - 14, 0xffffff);
        break;
    case 5:   /* stick */
        pdisc(cx, cy, 28.5f, STROKE); pdisc(cx, cy, 25.5f, it->fill >= 0 ? (unsigned)it->fill : GREY);
        pdisc(cx, cy, 17, it->fill >= 0 ? 0xb8960f : 0x23272d);
        plabel(it->text, cx, cy, 22, 30, 0xffffff);
        break;
    case 6: {   /* d-pad, the direction's spot white */
        prrect(x + 22.5f, 4.5f, 19, 55, 0, STROKE); prrect(x + 4.5f, 22.5f, 55, 19, 0, STROKE);
        prrect(x + 25.5f, 7.5f, 13, 49, 0, GREY); prrect(x + 7.5f, 25.5f, 49, 13, 0, GREY);
        static const float at[4][2] = {{32, 15}, {32, 49}, {15, 32}, {49, 32}};
        pdisc(x + at[it->dir][0], at[it->dir][1], 6, 0xffffff);
        break;
    }
    default:   /* nothing bound: the GameCube's letter, grey */
        pdisc(cx, cy, 26.5f, STROKE); pdisc(cx, cy, 23.5f, 0x7b828c);
        plabel(it->text, cx, cy, 30, 40, 0xffffff);
    }
}
static int png_write(const char* path, const float* px, int w, int h)
{
    const size_t row = 1 + (size_t)w * 4;
    unsigned char* raw = malloc(row * h);
    if (!raw) return 0;
    for (int y = 0; y < h; y++) {
        raw[y * row] = 0;
        for (int x = 0; x < w; x++) {
            const float* p = px + 4 * (y * w + x); unsigned char* o = raw + y * row + 1 + 4 * x;
            float a = p[3];
            for (int c = 0; c < 3; c++) o[c] = (unsigned char)lroundf(a > 0 ? fminf(1, p[c] / a) * 255 : 0);
            o[3] = (unsigned char)lroundf(fminf(1, a) * 255);
        }
    }
    uLongf zn = compressBound(row * h);
    unsigned char* z = malloc(zn);
    int ok = z && compress2(z, &zn, raw, row * h, 9) == Z_OK;
    FILE* f = ok ? fopen(path, "wb") : NULL;
    if (f) {
        static const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
        fwrite(sig, 1, 8, f);
        unsigned char ihdr[13] = {w >> 24, w >> 16, w >> 8, w, h >> 24, h >> 16, h >> 8, h, 8, 6, 0, 0, 0};
        const struct { const char* t; const unsigned char* d; uLong n; } chunks[3] = {{"IHDR", ihdr, 13}, {"IDAT", z, zn}, {"IEND", NULL, 0}};
        for (int i = 0; i < 3; i++) {
            unsigned char len[4] = {chunks[i].n >> 24, chunks[i].n >> 16, chunks[i].n >> 8, chunks[i].n};
            fwrite(len, 1, 4, f); fwrite(chunks[i].t, 1, 4, f);
            if (chunks[i].n) fwrite(chunks[i].d, 1, chunks[i].n, f);
            uLong crc = crc32(crc32(0, (const Bytef*)chunks[i].t, 4), chunks[i].d, chunks[i].n);
            unsigned char cb[4] = {crc >> 24, crc >> 16, crc >> 8, crc};
            fwrite(cb, 1, 4, f);
        }
        ok = fclose(f) == 0;
    } else ok = 0;
    free(z); free(raw);
    return ok;
}
/* the strips, made once for what they show now */
static void prompts_make(void)
{
    char stamp[64] = "";
    FILE* f = fopen(gpath("/prompts/.made"), "r");
    if (f) { if (!fgets(stamp, sizeof stamp, f)) stamp[0] = 0; fclose(f); }
    stamp[strcspn(stamp, "\r\n")] = 0;
    if (!strcmp(stamp, ld->prompts_stamp)) { prompts_ready = 1; return; }
    mkdir(PROMPTS, 0755);
    pbuf = malloc(sizeof *pbuf * 4 * PW * PCELL);
    if (!pbuf) return;
    int ok = 1;
    for (int s = 0; s < ld->nprompts; s++) {
        memset(pbuf, 0, sizeof *pbuf * 4 * PW * PCELL);
        for (int i = 0; i < PCELLS; i++) draw_prompt(&ld->prompts[s].cells[i], (float)(i * PCELL));
        char p[300]; snprintf(p, sizeof p, "%s/%s.png", PROMPTS, ld->prompts[s].style);
        if (!png_write(p, pbuf, PW, PCELL)) { ok = 0; colo_log("launcher: cannot write %s\n", p); }
    }
    free(pbuf); pbuf = NULL;
    if (ok && (f = fopen(gpath("/prompts/.made"), "w"))) { fprintf(f, "%s\n", ld->prompts_stamp); fclose(f); }
    prompts_ready = ok;
    colo_log("launcher: button prompts drawn (%d styles)\n", ld->nprompts);
}

/* ---------------------------------------------------------------- the disc */
static char disc[512];
static const char* disc_problem;
static char disc_why[256];

static void check_disc(void)
{
    DIR* d = opendir(DIR_);
    if (d) {
        struct dirent* e;
        while ((e = readdir(d))) {
            const char* x = strrchr(e->d_name, '.');
            if (x && (!strcasecmp(x, ".iso") || !strcasecmp(x, ".gcm"))) { snprintf(disc, sizeof disc, "%s/%s", DIR_, e->d_name); break; }
        }
        closedir(d);
    }
    if (!disc[0]) {
        snprintf(disc_why, sizeof disc_why, "Put a copy of your own North American %s disc (%s) as an ISO or GCM file in %s/.", gm->name, gm->disc_id, gm->dir);
        disc_problem = disc_why; return;
    }
    FILE* f = fopen(disc, "rb");
    unsigned char h[0x40] = {0};
    size_t got = f ? fread(h, 1, sizeof h, f) : 0;
    if (f) fclose(f);
    if (got != sizeof h) disc_problem = "This game disc file is incomplete or damaged.";
    else if (!memcmp(h, "CISO", 4) || !memcmp(h, "RVZ", 3) || !memcmp(h, "WIA", 3))
        disc_problem = "This is a compressed disc file the game can't read. In Dolphin, right-click the game, choose Convert File, set the format to ISO, and use the .iso it makes.";
    else if (memcmp(h, gm->disc_id, 6)) {
        snprintf(disc_why, sizeof disc_why, "This is %.6s, not %s (%s).", (const char*)h, gm->name, gm->disc_id);
        disc_problem = disc_why;
    } else if (h[7]) {
        snprintf(disc_why, sizeof disc_why, "This is revision %d of %s; the game needs the original release (%s, revision 0).", h[7], gm->name, gm->disc_id);
        disc_problem = disc_why;
    }
}

/* ---------------------------------------------------------------- save backups (the launcher's saves.js) */
typedef struct { char id[64]; char reason[40]; char created[32]; int count; } Backup;
static Backup backups[64];
static int nbackups, backup_pick;
static int save_files, save_bytes;

static int is_card_file(const char* n)
{
    size_t l = strlen(n);
    return !strcmp(n, "index.txt") || (l > 4 && !strcmp(n + l - 4, ".dat")) || (l > 5 && !strcmp(n + l - 5, ".stat"));
}

static const char* json_str(const char* j, const char* key, char* out, size_t n)
{
    char k[48]; snprintf(k, sizeof k, "\"%s\"", key);
    const char* p = strstr(j, k);
    out[0] = 0;
    if (!p || !(p = strchr(p + strlen(k), '"'))) return out;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < n) out[i++] = *p++;
    out[i] = 0;
    return out;
}

static void list_backups(void)
{
    nbackups = 0;
    DIR* d = opendir(BACKUPS);
    if (d) {
        struct dirent* e;
        char p[512];
        static char j[64 << 10];
        while ((e = readdir(d)) && nbackups < 64) {
            if (e->d_name[0] == '.') continue;
            snprintf(p, sizeof p, "%s/%s/manifest.json", BACKUPS, e->d_name);
            FILE* f = fopen(p, "r");
            if (!f) continue;
            size_t n = fread(j, 1, sizeof j - 1, f); j[n] = 0;
            fclose(f);
            if (!strstr(j, "\"version\": 1")) continue;
            Backup* b = &backups[nbackups++];
            snprintf(b->id, sizeof b->id, "%s", e->d_name);
            json_str(j, "reason", b->reason, sizeof b->reason);
            json_str(j, "createdAt", b->created, sizeof b->created);
            b->count = 0;
            for (const char* q = j; (q = strstr(q, "\"hash\"")); q++) b->count++;
        }
        closedir(d);
    }
    for (int i = 1; i < nbackups; i++)   /* newest first */
        for (int k = i; k > 0 && strcmp(backups[k - 1].id, backups[k].id) < 0; k--) { Backup t = backups[k]; backups[k] = backups[k - 1]; backups[k - 1] = t; }
    if (backup_pick >= nbackups) backup_pick = 0;
    save_files = save_bytes = 0;
    if ((d = opendir(SAVES))) {
        struct dirent* e;
        char p[512];
        while ((e = readdir(d))) {
            if (!is_card_file(e->d_name)) continue;
            snprintf(p, sizeof p, "%s/%s", SAVES, e->d_name);
            struct stat st;
            if (!stat(p, &st)) { save_files++; save_bytes += st.st_size; }
        }
        closedir(d);
    }
}

/* returns the files copied, 0 when there are none, -1 on an error */
static int backup_saves(const char* reason)
{
    char names[64][128]; int n = 0;
    DIR* d = opendir(SAVES);
    if (!d) return 0;
    struct dirent* e;
    while ((e = readdir(d)) && n < 64) if (is_card_file(e->d_name)) snprintf(names[n++], sizeof names[0], "%s", e->d_name);
    closedir(d);
    if (!n) return 0;
    time_t now = time(NULL); struct tm tm; gmtime_r(&now, &tm);
    u32 rnd; randomGet(&rnd, sizeof rnd);
    char id[64], created[32], dir[256], p[512], q[512], hash[65];
    strftime(created, sizeof created, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
    strftime(id, sizeof id, "%Y-%m-%dT%H-%M-%S-000Z", &tm);
    snprintf(id + strlen(id), sizeof id - strlen(id), "-%06x", (unsigned)(rnd & 0xFFFFFF));
    mkdir(BACKUPS, 0755);
    snprintf(dir, sizeof dir, "%s/%s", BACKUPS, id);
    snprintf(p, sizeof p, "%s/files", dir);
    if (mkdir(dir, 0700) || mkdir(p, 0700)) return -1;
    static char man[32 << 10];
    size_t m = snprintf(man, sizeof man, "{\n  \"version\": 1,\n  \"reason\": \"%s\",\n  \"createdAt\": \"%s\",\n  \"source\": \"%s\",\n  \"files\": [", reason, created, SAVES);
    for (int i = 0; i < n; i++) {
        snprintf(p, sizeof p, "%s/%s", SAVES, names[i]);
        snprintf(q, sizeof q, "%s/files/%s", dir, names[i]);
        char h2[65];
        if (!copy_file(p, q) || !sha256_file(p, hash) || !sha256_file(q, h2) || strcmp(hash, h2)) { remove_tree(dir); return -1; }
        m += snprintf(man + m, sizeof man - m, "%s\n    {\n      \"name\": \"%s\",\n      \"hash\": \"%s\"\n    }", i ? "," : "", names[i], hash);
    }
    snprintf(man + m, sizeof man - m, "\n  ]\n}");
    snprintf(p, sizeof p, "%s/manifest.json", dir);
    FILE* f = fopen(p, "w");   /* last: a folder without a manifest isn't a backup */
    if (!f || fputs(man, f) < 0) { if (f) fclose(f); remove_tree(dir); return -1; }
    if (fclose(f)) { remove_tree(dir); return -1; }
    return n;
}

static const char* restore_backup(const Backup* b)
{
    char p[512], q[512], hash[65], man_path[512];
    static char j[64 << 10];
    snprintf(man_path, sizeof man_path, "%s/%s/manifest.json", BACKUPS, b->id);
    FILE* f = fopen(man_path, "r");
    if (!f) return "Backup manifest is invalid.";
    size_t n = fread(j, 1, sizeof j - 1, f); j[n] = 0;
    fclose(f);
    /* every file first checked, as the launcher does */
    static char names[64][128], hashes[64][65];
    int k = 0;
    for (const char* s = j; (s = strstr(s, "\"name\"")) && k < 64; s++) {
        json_str(s, "name", names[k], sizeof names[k]);
        json_str(s, "hash", hashes[k], sizeof hashes[k]);
        if (!is_card_file(names[k]) || strchr(names[k], '/')) return "Backup manifest is invalid.";
        snprintf(p, sizeof p, "%s/%s/files/%s", BACKUPS, b->id, names[k]);
        if (!sha256_file(p, hash) || strcmp(hash, hashes[k])) return "Backup verification failed.";
        k++;
    }
    if (!k) return "Backup manifest is invalid.";
    if (backup_saves("before-restore") < 0) return "Your current saves could not be backed up, so nothing was restored.";
    mkdir(gpath("/data"), 0755); mkdir(gpath("/data/colo-port"), 0755); if (strstr(gm->saves, "/xd/")) mkdir(gpath("/data/colo-port/xd"), 0755); mkdir(SAVES, 0755);
    for (int i = 0; i < k; i++) {
        char to[512];
        snprintf(p, sizeof p, "%s/%s/files/%s", BACKUPS, b->id, names[i]);
        snprintf(q, sizeof q, "%s/.%s.restore", SAVES, names[i]);
        snprintf(to, sizeof to, "%s/%s", SAVES, names[i]);
        if (!copy_file(p, q)) { remove(q); return "Restoring failed: is the SD card full?"; }
        remove(to);
        if (rename(q, to)) return "Restoring failed.";
    }
    return NULL;
}

static const char* reason_label(const char* id)
{
    for (int i = 0; i < ld->nreasons; i++) if (!strcmp(ld->reasons[i].id, id)) return ld->reasons[i].label;
    return id;
}

/* a backup's time in the console's own time zone */
static void backup_time(const Backup* b, char* out, size_t n)
{
    struct tm tm = {0};
    if (sscanf(b->created, "%d-%d-%dT%d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6) { snprintf(out, n, "%s", b->created); return; }
    tm.tm_year -= 1900; tm.tm_mon -= 1;
    time_t t = mktime(&tm);   /* (newlib's zone is UTC) */
    TimeCalendarTime cal; TimeCalendarAdditionalInfo info;
    if (R_SUCCEEDED(timeToCalendarTimeWithMyRule((u64)t, &cal, &info)))
        snprintf(out, n, "%04d-%02d-%02d %02d:%02d", cal.year, cal.month, cal.day, cal.hour, cal.minute);
    else snprintf(out, n, "%04d-%02d-%02d %02d:%02d UTC", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
}

/* ---------------------------------------------------------------- drawing */
static SDL_Window* win;
static SDL_Renderer* ren;
static float px = 1;   /* output pixels per layout pixel (the layout is 1280x720) */
static const LColors* C;   /* the sheet's colours: light, or dark mode */

static SDL_Color rgba(unsigned c, int a) { return (SDL_Color){(u8)(c >> 16), (u8)(c >> 8), (u8)c, (u8)a}; }
static void color(unsigned c, int a) { SDL_SetRenderDrawColor(ren, (u8)(c >> 16), (u8)(c >> 8), (u8)c, (u8)a); }

static void fill(float x, float y, float w, float h, unsigned c, int a)
{
    color(c, a);
    SDL_FRect r = {x, y, w, h};
    SDL_RenderFillRectF(ren, &r);
}

/* a rectangle with round corners, as rows of output pixels */
static void fill_round(float x, float y, float w, float h, float rad, unsigned c, int a)
{
    color(c, a);
    if (rad * 2 > h) rad = h / 2;
    if (rad * 2 > w) rad = w / 2;
    SDL_FRect mid = {x, y + rad, w, h - 2 * rad};
    SDL_RenderFillRectF(ren, &mid);
    float step = 1 / px;
    for (float dy = 0; dy < rad; dy += step) {
        float t = rad - dy - step / 2, in = rad - sqrtf(fmaxf(0, rad * rad - t * t));
        SDL_FRect top = {x + in, y + dy, w - 2 * in, step}, bot = {x + in, y + h - dy - step, w - 2 * in, step};
        SDL_RenderFillRectF(ren, &top);
        SDL_RenderFillRectF(ren, &bot);
    }
}

/* a gradient: c0 at one side, c1 at the other (vertical: top to bottom) */
static void gradient(float x, float y, float w, float h, SDL_Color c0, SDL_Color c1, int vertical)
{
    SDL_Vertex v[4] = {
        {{x, y}, c0, {0, 0}}, {{x + w, y}, vertical ? c0 : c1, {0, 0}},
        {{x + w, y + h}, c1, {0, 0}}, {{x, y + h}, vertical ? c1 : c0, {0, 0}},
    };
    int idx[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(ren, NULL, v, 4, idx, 6);
}

static SDL_Texture* bg_tex;
static SDL_Texture* mark_tex;
static SDL_Texture* image(const unsigned char* px_, int w, int h)
{
    SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return NULL;
    SDL_UpdateTexture(t, NULL, px_, w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    return t;
}

/* fonts: Latin-1 and the signs the launcher's texts use, baked at the output's size */
typedef struct {
    SDL_Texture* tex;
    stbtt_packedchar latin[224];
    stbtt_packedchar* extra;
    float size, ascent;
    int aw, ah;
} Font;
enum { F_TINY, F_SMALL, F_BODY, F_LABEL, F_H2, F_PLAY, F_H1, NFONTS };
static Font fonts[NFONTS];
static const float font_size[NFONTS] = {14, 16, 18, 21, 27, 34, 46};

static int font_bake(Font* f, float size)
{
    f->size = size;
    float s = size * px;
    f->aw = s > 40 ? 2048 : 1024; f->ah = s > 28 ? 1024 : 512;
    u8* alpha = calloc(f->aw, f->ah);
    f->extra = calloc(ld->nextra ? ld->nextra : 1, sizeof *f->extra);
    if (!alpha || !f->extra) { free(alpha); return 0; }
    stbtt_pack_context pc;
    stbtt_PackBegin(&pc, alpha, f->aw, f->ah, 0, 1, NULL);
    stbtt_pack_range r[2] = {{s, 32, NULL, 224, f->latin, 0, 0}, {s, 0, (int*)ld->extra_cp, ld->nextra, f->extra, 0, 0}};
    stbtt_PackFontRanges(&pc, colo_inter_ttf, 0, r, ld->nextra ? 2 : 1);
    stbtt_PackEnd(&pc);
    stbtt_fontinfo fi;
    stbtt_InitFont(&fi, colo_inter_ttf, stbtt_GetFontOffsetForIndex(colo_inter_ttf, 0));
    int asc, desc, gap; stbtt_GetFontVMetrics(&fi, &asc, &desc, &gap);
    f->ascent = asc * stbtt_ScaleForPixelHeight(&fi, s) / px;
    u32* buf = malloc((size_t)f->aw * f->ah * 4);
    if (!buf) { free(alpha); return 0; }
    for (int i = 0; i < f->aw * f->ah; i++) buf[i] = 0x00FFFFFFu | (u32)alpha[i] << 24;
    free(alpha);
    f->tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, f->aw, f->ah);
    if (f->tex) {
        SDL_UpdateTexture(f->tex, NULL, buf, f->aw * 4);
        SDL_SetTextureBlendMode(f->tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(f->tex, SDL_ScaleModeLinear);
    }
    free(buf);
    return f->tex != NULL;
}

static int utf8_next(const char** s)
{
    const unsigned char* p = (const unsigned char*)*s;
    int c = *p++;
    if (c >= 0xF0 && p[0] && p[1] && p[2]) { c = (c & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63); p += 3; }
    else if (c >= 0xE0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
    else if (c >= 0xC0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63); p += 1; }
    *s = (const char*)p;
    return c;
}

static const stbtt_packedchar* glyph(const Font* f, int cp)
{
    if (cp >= 32 && cp < 256) return &f->latin[cp - 32];
    for (int i = 0; i < ld->nextra; i++) if (ld->extra_cp[i] == cp) return &f->extra[i];
    return &f->latin['?' - 32];
}

static float spacing;   /* extra space after each letter (letter-spacing) */
static int upper;       /* text-transform: uppercase */
static int up(int c) { return upper && ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) ? c - 32 : c; }

static float text_width(int fi, const char* s)
{
    float w = 0;
    while (*s) w += glyph(&fonts[fi], up(utf8_next(&s)))->xadvance / px + spacing;
    return w;
}

enum { LEFT, CENTER, RIGHT };
/* y is the line's top; returns the width */
static float text(int fi, float x, float y, unsigned c, int a, int align, const char* s)
{
    Font* f = &fonts[fi];
    float w = text_width(fi, s);
    if (align == CENTER) x -= w / 2; else if (align == RIGHT) x -= w;
    SDL_SetTextureColorMod(f->tex, (u8)(c >> 16), (u8)(c >> 8), (u8)c);
    SDL_SetTextureAlphaMod(f->tex, (u8)a);
    float cx = x * px, cy = (y + f->ascent) * px;
    while (*s) {
        stbtt_aligned_quad q;
        stbtt_GetPackedQuad(glyph(f, up(utf8_next(&s))), f->aw, f->ah, 0, &cx, &cy, &q, 0);
        cx += spacing * px;
        if (q.x1 <= q.x0) continue;
        SDL_Rect src = {(int)(q.s0 * f->aw + 0.5f), (int)(q.t0 * f->ah + 0.5f), (int)((q.s1 - q.s0) * f->aw + 0.5f), (int)((q.t1 - q.t0) * f->ah + 0.5f)};
        SDL_FRect dst = {q.x0 / px, q.y0 / px, (q.x1 - q.x0) / px, (q.y1 - q.y0) / px};
        SDL_RenderCopyF(ren, f->tex, &src, &dst);
    }
    return w;
}

/* wrapped at spaces to width w (draw 0: only measured); returns the height */
static float text_wrap(int fi, float x, float y, float w, unsigned c, int a, const char* s, int draw)
{
    float lh = fonts[fi].size * 1.38f, top = y;
    char line[1024];
    while (*s) {
        int n = 0;
        while (s[n] && s[n] != '\n' && n < (int)sizeof line - 2) n++;
        memcpy(line, s, n); line[n] = 0;
        while (text_width(fi, line) > w) {   /* back to the last space that fits */
            int k = n - 1;
            while (k > 0 && line[k] != ' ') k--;
            if (k <= 0) break;
            n = k; line[n] = 0;
        }
        if (draw) text(fi, x, y, c, a, LEFT, line);
        y += lh;
        s += n;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return y - top;
}

/* ---------------------------------------------------------------- what can be chosen: built while drawing */
enum { P_PLAY, P_SAVES, P_SETTINGS, P_NEWS, NPAGES };
static const char* page_name(int p)
{
    return p == P_PLAY ? ld->str->play : p == P_SAVES ? ld->str->saves_title : p == P_SETTINGS ? ld->str->settings : ld->str->changelog_title;
}
enum { I_NAV, I_SUBTAB, I_ROW, I_PLAY, I_COG, I_BACKUP, I_PICK, I_RESTORE, I_AUTOBK, I_RELEASE, I_YES, I_NO, I_GAME };
typedef struct { SDL_FRect r; int kind, arg, touch_only; } Item;
static Item items[256];
static int nitems;
static int page, focus[NPAGES], subtab, release_sel;
static int in_nav;   /* Settings: the focus is in the list of sections (left), not on the settings */
static float settings_scroll, detail_scroll;
static const char* asking;
static int asking_kind;
static char toast[300];
static u64 toast_until;
static int applet_mode;

static void item(int kind, int arg, float x, float y, float w, float h, int touch_only)
{
    if (nitems < 256) items[nitems++] = (Item){{x, y, w, h}, kind, arg, touch_only};
}
static int focusable(const Item* it) { return it->kind != I_NAV && it->kind != I_SUBTAB && !it->touch_only; }
static int focused_kind = -1, focused_arg = -1;   /* the focused item (last frame's) */
static int is_focused(int kind, int arg) { return !asking && focused_kind == kind && focused_arg == arg; }

static void say(const char* fmt, ...)
{
    va_list a; va_start(a, fmt); vsnprintf(toast, sizeof toast, fmt, a); va_end(a);
    toast_until = armGetSystemTick() + armNsToTicks(4500000000ull);
}

static void focus_ring(float x, float y, float w, float h)
{
    color(ld->pal->play, 255);
    for (float i = 0; i < 3; i += 1 / px) {
        SDL_FRect r[4] = {{x - 4 - i, y - 4 - i, w + 8 + 2 * i, 1 / px}, {x - 4 - i, y + h + 4 + i - 1 / px, w + 8 + 2 * i, 1 / px},
                          {x - 4 - i, y - 4 - i, 1 / px, h + 8 + 2 * i}, {x + w + 4 + i - 1 / px, y - 4 - i, 1 / px, h + 8 + 2 * i}};
        SDL_RenderFillRectsF(ren, r, 4);
    }
}

/* the launcher's .subtle button */
static void button(int kind, int arg, float x, float y, float w, float h, const char* label, int enabled)
{
    fill_round(x, y, w, h, 10, C->group_line, 255);
    fill_round(x + 1.5f, y + 1.5f, w - 3, h - 3, 9, enabled ? C->group : C->nav, 255);
    text(F_BODY, x + w / 2, y + (h - 24) / 2, enabled ? C->tab_active : C->muted, 255, CENTER, label);
    if (enabled) item(kind, arg, x, y, w, h, 0);
    if (is_focused(kind, arg)) focus_ring(x, y, w, h);
}

static void toggle(float x, float y, int on)
{
    float tw = 58, th = 34;
    fill_round(x, y, tw, th, th / 2, on ? C->toggle_on : C->toggle_off, 255);
    fill_round(x + (on ? tw - th + 5 : 5), y + 5, th - 10, th - 10, (th - 10) / 2, 0xffffff, 255);
}

/* ---------------------------------------------------------------- the top bar (the launcher's .topbar) */
static void draw_topbar(void)
{
    fill(0, 0, 1280, 64, ld->pal->topbar, page == P_PLAY ? 0xbb : 0xff);
    fill(0, 64, 1280, 1, 0xffffff, 0x2a);
    if (mark_tex) SDL_RenderCopyF(ren, mark_tex, NULL, &(SDL_FRect){22, 12, 40, 40});
    text(F_LABEL, 74, 10, 0xffffff, 255, LEFT, ld->str->brand);
    char v[128]; snprintf(v, sizeof v, "Launcher %s · Game %s · Nintendo Switch", ld->str->launcher_version, ld->str->game_pin);
    text(F_TINY, 75, 38, 0xeacbe2, 255, LEFT, v);
    float x = 1258;
    for (int p = NPAGES - 1; p >= 0; p--) {
        float tw = text_width(F_BODY, page_name(p)) + 32;
        x -= tw;
        if (p == page) { fill_round(x, 14, tw, 36, 9, 0xffffff, 0x2c); fill(x + 14, 50, tw - 28, 3, ld->pal->play, 255); }
        text(F_BODY, x + tw / 2, 20, p == page ? 0xffffff : 0xeacbe2, 255, CENTER, page_name(p));
        item(I_NAV, p, x, 8, tw, 50, 0);
        x -= 6;
    }
}

/* ---------------------------------------------------------------- the games (the launcher's game picker)
 * Each game is an NRO of its own (this one is built for one: COLO_XD). Choosing the other has the Homebrew loader start
 * its NRO as this one exits (envSetNextLoad), where its own launcher opens, as the launcher's Play page shows the other
 * game once it is chosen. */
static int this_game(void)
{
    for (int i = 0; i < ld->ngames; i++) if (!strcmp(ld->games[i].id, gm->id)) return i;
    return 0;
}
static int switching = -1;   /* the game whose NRO comes next, when this one exits for it */
static int result;
static void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void select_game(const char* id);   /* (the Orre Launcher: both games here) */

/* The next NRO the Homebrew loader starts. A launcher nxlink started (its log on a PC, live) passes the PC on, as nxlink
 * does (libnx reads a last argument "<address in hex>_NXLINK_"): the game it starts logs there too. */
#include <arpa/inet.h>
#include <switch/runtime/nxlink.h>
static Result next_load(const char* nro)
{
    char args[300];
    if (__nxlink_host.s_addr) snprintf(args, sizeof args, "%s %08x_NXLINK_", nro, (unsigned)__nxlink_host.s_addr);
    else snprintf(args, sizeof args, "%s", nro);
    return envSetNextLoad(nro, args);
}

static void switch_game(int i)
{
    if (i < 0 || i >= ld->ngames || i == this_game()) return;
    const LGame* g = &ld->games[i];
#ifdef ORRE_LAUNCHER
    select_game(g->id);
    return;
#endif
    struct stat st;
    if (stat(g->nro, &st) != 0) { say("%s isn't on the SD card: put its NRO at %s.", g->name, g->nro); colo_log("launcher: %s: no %s\n", g->id, g->nro); return; }
    /* (an emulator that starts the NRO itself, as Citron does, has no Homebrew loader to start the next one) */
    if (!envHasNextLoad()) { say("Switching needs the Homebrew Menu's loader, which this emulator doesn't have: open %s here, on the Switch it starts.", g->nro); colo_log("launcher: %s: the loader has no next load\n", g->id); return; }
    Result rc = next_load(g->nro);
    if (R_FAILED(rc)) { say("Couldn't start %s (%#x).", g->name, rc); colo_log("launcher: envSetNextLoad %s: %#x\n", g->nro, rc); return; }
    colo_log("launcher: switching to %s (%s)\n", g->name, g->nro);
    switching = i;
    result = 0;
}
/* the picker: each game's name as its tab shows it, a gold bar under this one, the "Switch" pill under the other */
static void draw_games(float x, float y)
{
    const int cur = this_game();
    for (int i = 0; i < ld->ngames; i++) {
        const LGame* g = &ld->games[i];
        const float w = 230, h = 112, gx = x + i * (w + 14);
        const int on = i == cur;
        if (!on) fill_round(gx, y, w, h, 12, 0xffffff, 0x14);
        spacing = 2.2f; upper = 1;
        text(F_TINY, gx + w / 2, y + 8, 0xffffff, on ? 230 : 190, CENTER, g->tab_small);
        spacing = 0.6f;
        text(F_H2, gx + w / 2, y + 26, 0xffffff, on ? 255 : 200, CENTER, g->tab_strong);
        spacing = 1.6f;
        if (g->tab_subtitle[0]) text(F_TINY, gx + w / 2, y + 58, 0xffffff, on ? 210 : 170, CENTER, g->tab_subtitle);
        spacing = 0; upper = 0;
        if (on) fill_round(gx + w / 2 - 19, y + h - 12, 38, 3, 1.5f, 0xffc75a, 255);
        else {
            float pw = text_width(F_TINY, ld->switch_label) + 22;
            fill_round(gx + w / 2 - pw / 2, y + h - 28, pw, 22, 11, 0xffffff, 0x22);
            text(F_TINY, gx + w / 2, y + h - 27, 0xffffff, 255, CENTER, ld->switch_label);
            item(I_GAME, i, gx, y, w, h, 0);
            if (is_focused(I_GAME, i)) focus_ring(gx, y, w, h);
        }
    }
}

/* ---------------------------------------------------------------- Play (the launcher's home page) */
static void draw_play(void)
{
    if (bg_tex) SDL_RenderCopyF(ren, bg_tex, NULL, &(SDL_FRect){0, 0, 1280, 720});
    else fill(0, 0, 1280, 720, ld->pal->backdrop, 255);
    /* the launcher's .shell gradients over the painting */
    gradient(0, 0, 1280, 223, rgba(0x480a2d, 0x70), rgba(0x480a2d, 0x05), 1);
    gradient(0, 223, 1280, 497, rgba(0x480a2d, 0x05), rgba(0x3f0926, 0xaa), 1);
    gradient(0, 0, 602, 720, rgba(0x420a28, 0xac), rgba(0x420a28, 0x2e), 0);
    gradient(602, 0, 422, 720, rgba(0x420a28, 0x2e), rgba(0x420a28, 0x00), 0);

    spacing = 1.7f;
    text(F_SMALL, 40, 96, 0xf6ddf0, 255, LEFT, ld->games[this_game()].title);
    spacing = 0;
    text(F_H1, 38, 120, 0xffffff, 255, LEFT, ld->games[this_game()].name);
    const char* desc = applet_mode ? "Started from the Album: there isn't enough memory for the game. Hold R while starting a game to open the Homebrew Menu, and start the port from there."
                     : disc_problem ? disc_problem : ld->str->ready;
    text_wrap(F_BODY, 40, 184, 640, applet_mode || disc_problem ? 0xffd894 : 0xfef1fa, 255, desc, 1);

    /* .launch-panel */
    float pw = 620, ph = 126, x = 640 - pw / 2, y = 720 - 40 - ph;
    fill_round(x, y, pw, ph, 14, 0xe1a8d9, 0x7d);
    gradient(x + 1, y + 1, pw - 2, ph - 2, rgba(ld->pal->launch_from, 0xf2), rgba(ld->pal->launch_to, 0xf0), 0);
    float bx = x + 19, by = y + 18, bw = pw - 38 - 81, bh = 72;
    int can = !disc_problem && !applet_mode;
    fill_round(bx, by + 4, bw, bh, 11, ld->pal->play_shadow, can ? 255 : 160);
    fill_round(bx, by, bw, bh, 11, ld->pal->play, can ? 255 : 190);
    char label[64]; snprintf(label, sizeof label, "▶  %s", ld->str->play);
    text(F_PLAY, bx + bw / 2, by + 15, ld->pal->play_text, can ? 255 : 170, CENTER, label);
    item(I_PLAY, 0, bx, by, bw, bh, 0);
    if (is_focused(I_PLAY, 0)) focus_ring(bx, by, bw, bh + 4);
    /* .settings-cog: Settings */
    float cx = bx + bw + 9;
    fill_round(cx, by, 72, 72, 11, 0xebb8e0, 0x8c);
    fill_round(cx + 1, by + 1, 70, 70, 10, 0x6a1e4c, 255);
    text(F_TINY, cx + 36, by + 26, 0xffffff, 255, CENTER, ld->str->settings);
    item(I_COG, 0, cx, by, 72, 72, 0);
    if (is_focused(I_COG, 0)) focus_ring(cx, by, 72, 72);
    draw_games(1240 - ld->ngames * 244 + 14, 84);   /* (after Play: Play keeps the first focus) */
    text(F_TINY, 640, y + ph - 26, 0xecd1e6, 255, CENTER,
         save_files ? (auto_backups ? "Your saves are backed up before each start." : "Back up automatically is off (Saves).") : "No saved game yet.");
}

/* ---------------------------------------------------------------- the sheet pages */
static void sheet(float* x, float* y, float* w, float* h)
{
    fill(0, 0, 1280, 720, ld->pal->backdrop, 255);
    if (bg_tex) { SDL_SetTextureAlphaMod(bg_tex, 70); SDL_RenderCopyF(ren, bg_tex, NULL, &(SDL_FRect){0, 0, 1280, 720}); SDL_SetTextureAlphaMod(bg_tex, 255); }
    *x = 24; *y = 80; *w = 1232; *h = 600;
    fill_round(*x, *y, *w, *h, 16, C->group_line, 255);
    fill_round(*x + 1, *y + 1, *w - 2, *h - 2, 15, C->sheet, 255);
}

static void group_title(float x, float y, const char* t)
{
    spacing = 1.6f; upper = 1;
    text(F_TINY, x + 2, y, C->title, 255, LEFT, t);
    spacing = 0; upper = 0;
}

/* a settings row's control at the right */
#define CTRL_W 300
static void draw_control(const LRow* r, int i, float x, float y, float h, int on)
{
    const LOpt* o = &r->opts[effective(i)];
    float cy = y + h / 2;
    if (r->kind == LK_SWITCH) toggle(x + CTRL_W - 58, cy - 17, !strcmp(o->value, "true"));
    else if (r->kind == LK_SELECT) {
        fill_round(x, cy - 22, CTRL_W, 44, 9, C->group_line, 255);
        fill_round(x + 1.5f, cy - 20.5f, CTRL_W - 3, 41, 8, C->group, 255);
        text(F_BODY, x + CTRL_W / 2, cy - 12, C->label, 255, CENTER, o->label);
        text(F_BODY, x + 16, cy - 12, on ? C->tab_active : C->muted, 255, LEFT, "←");
        text(F_BODY, x + CTRL_W - 16, cy - 12, on ? C->tab_active : C->muted, 255, RIGHT, "→");
    } else {
        float tx = x + 8, tw = CTRL_W - 16, f = r->nopts > 1 ? (float)effective(i) / (r->nopts - 1) : 0;
        fill_round(tx, cy - 3, tw, 6, 3, C->toggle_off, 255);
        fill_round(tx, cy - 3, tw * f, 6, 3, C->toggle_on, 255);
        fill_round(tx + tw * f - 11, cy - 11, 22, 22, 11, C->toggle_on, 255);
        fill_round(tx + tw * f - 7, cy - 7, 14, 14, 7, 0xffffff, 255);
    }
}

static float row_height(const LRow* r, float help_w)
{
    float h = 30 + (r->help[0] ? text_wrap(F_SMALL, 0, 0, help_w, 0, 0, r->help, 0) + 4 : 0);
    return fmaxf(70, h + 22);
}

static void draw_settings(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    /* .settings-nav */
    fill_round(sx + 1, sy + 1, 230, sh - 2, 15, C->nav, 255);
    fill(sx + 216, sy + 1, 15, sh - 2, C->nav, 255);
    text(F_H2, sx + 24, sy + 22, C->text, 255, LEFT, ld->str->settings);
    for (int t = 0; t < ld->ntabs; t++) {
        float ty = sy + 80 + t * 50;
        if (t == subtab) fill_round(sx + 12, ty, 206, 42, 9, C->tab_active_bg, 255);
        if (t == subtab && in_nav && !asking) focus_ring(sx + 12, ty, 206, 42);
        text(F_BODY, sx + 26, ty + 9, t == subtab ? C->tab_active : C->tab, 255, LEFT, ld->tabs[t].name);
        item(I_SUBTAB, t, sx + 12, ty, 206, 42, 0);
    }
    text(F_TINY, sx + 26, sy + sh - 56, C->muted, 255, LEFT, "ZL / ZR: sections");
    text(F_TINY, sx + 26, sy + sh - 34, C->muted, 255, LEFT, "Changes count at the next Play.");

    /* the pane: its groups and rows */
    float x = sx + 262, pw = sw - 262 - 28, top = sy + 18, bottom = sy + sh - 14;
    SDL_Rect clip = {(int)(x - 8), (int)top, (int)(pw + 16), (int)(bottom - top)};
    SDL_RenderSetClipRect(ren, &clip);
    const LTab* tab = &ld->tabs[subtab];
    float y = top + 8 - settings_scroll, help_w = pw - CTRL_W - 72;
    const char* group = NULL;
    float gy = 0;
    for (int k = 0; k < tab->n; k++) {
        int i = tab->first + k;
        const LRow* r = &ld->rows[i];
        if (!group || strcmp(group, r->group)) {
            if (group) y += 10;
            group = r->group;
            group_title(x, y + 10, group);
            y += 36;
            float gh = 0;   /* the group's card: as tall as its rows */
            for (int m = k; m < tab->n && !strcmp(ld->rows[tab->first + m].group, group); m++) gh += row_height(&ld->rows[tab->first + m], help_w);
            fill_round(x, y, pw, gh, 12, C->group_line, 255);
            fill_round(x + 1, y + 1, pw - 2, gh - 2, 11, C->group, 255);
            gy = y;
        }
        float h = row_height(r, help_w);
        if (y > gy + 1) fill(x + 18, y, pw - 36, 1, C->row_line, 255);
        int on = !in_nav && is_focused(I_ROW, i);
        if (on) fill_round(x + 4, y + 3, pw - 8, h - 6, 9, C->nav, 255);
        text(F_LABEL, x + 20, y + 13, C->label, 255, LEFT, r->label);
        if (r->kind == LK_RANGE) text(F_LABEL, x + 30 + text_width(F_LABEL, r->label), y + 13, C->title, 255, LEFT, r->opts[effective(i)].label);
        if (r->help[0]) text_wrap(F_SMALL, x + 20, y + 43, help_w, C->muted, 255, r->help, 1);
        draw_control(r, i, x + pw - CTRL_W - 20, y, h, on);
        if (held(i) || !dep_on(i)) fill(x + 2, y + 1, pw - 4, h - 2, C->group, 150);   /* greyed out: the Switch's value, or a row its parent turns off */
        item(I_ROW, i, x, y, pw, h, 0);
        if (on) focus_ring(x + 4, y + 3, pw - 8, h - 6);
        y += h;
    }
    SDL_RenderSetClipRect(ren, NULL);
}

static void draw_saves(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    float x = sx + 40, w = sw - 80, y = sy + 26;
    text(F_H2, x, y, C->text, 255, LEFT, ld->str->saves_title);
    text(F_BODY, x, y + 42, C->muted, 255, LEFT, ld->str->saves_intro);
    y += 92;
    group_title(x, y, ld->str->saved_games);
    y += 26;
    float gh = 92 + 86 + 110;
    fill_round(x, y, w, gh, 12, C->group_line, 255);
    fill_round(x + 1, y + 1, w - 2, gh - 2, 11, C->group, 255);
    /* the card, and Back up saves */
    char v[200];
    text(F_SMALL, x + 20, y + 16, C->muted, 255, LEFT, SAVES);
    if (save_files) snprintf(v, sizeof v, "%d memory card file%s, %d KB", save_files, save_files == 1 ? "" : "s", (save_bytes + 1023) / 1024);
    else snprintf(v, sizeof v, "No memory card files yet.");
    text(F_BODY, x + 20, y + 46, C->label, 255, LEFT, v);
    button(I_BACKUP, 0, x + w - 20 - 220, y + 22, 220, 46, ld->str->backup_saves, 1);
    fill(x + 18, y + 92, w - 36, 1, C->row_line, 255);
    /* Restore a backup: the list, and Restore backup */
    float ry = y + 92;
    text(F_LABEL, x + 20, ry + 30, C->label, 255, LEFT, ld->str->restore_pick);
    float lx = x + 260, lw = w - 260 - 20 - 220 - 16;
    fill_round(lx, ry + 20, lw, 46, 9, C->group_line, 255);
    fill_round(lx + 1.5f, ry + 21.5f, lw - 3, 43, 8, nbackups ? C->group : C->nav, 255);
    if (nbackups) {
        const Backup* b = &backups[backup_pick];
        char t[64]; backup_time(b, t, sizeof t);
        snprintf(v, sizeof v, "%s · %s · %d files", t, reason_label(b->reason), b->count);
        text(F_BODY, lx + lw / 2, ry + 31, C->label, 255, CENTER, v);
        text(F_BODY, lx + 14, ry + 31, C->muted, 255, LEFT, "←");
        text(F_BODY, lx + lw - 14, ry + 31, C->muted, 255, RIGHT, "→");
        item(I_PICK, 0, lx, ry + 20, lw, 46, 0);
        if (is_focused(I_PICK, 0)) focus_ring(lx, ry + 20, lw, 46);
    } else text(F_BODY, lx + lw / 2, ry + 31, C->muted, 255, CENTER, "No backups yet");
    button(I_RESTORE, 0, x + w - 20 - 220, ry + 20, 220, 46, ld->str->restore_saves, nbackups > 0);
    fill(x + 18, ry + 86, w - 36, 1, C->row_line, 255);
    /* Back up automatically */
    float ay = ry + 86;
    text(F_LABEL, x + 20, ay + 14, C->label, 255, LEFT, ld->autobackup_label);
    text_wrap(F_SMALL, x + 20, ay + 44, w - 160, C->muted, 255, ld->autobackup_help, 1);
    toggle(x + w - 20 - 58, ay + 18, auto_backups);
    item(I_AUTOBK, 0, x, ay, w, 110, 0);
    if (is_focused(I_AUTOBK, 0)) focus_ring(x + 4, ay + 3, w - 8, 104);
    char backups_line[256];
    snprintf(backups_line, sizeof backups_line, "Backups: %s/backups, in the launcher's own format (they restore on a PC too).", DIR_);
    text(F_SMALL, x, sy + sh - 40, C->muted, 255, LEFT, backups_line);
}

static void draw_news(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    fill_round(sx + 1, sy + 1, 250, sh - 2, 15, C->nav, 255);
    fill(sx + 236, sy + 1, 15, sh - 2, C->nav, 255);
    text(F_H2, sx + 22, sy + 20, C->text, 255, LEFT, ld->str->changelog_title);
    text(F_TINY, sx + 23, sy + 58, C->muted, 255, LEFT, ld->str->changelog_subtitle);
    int first = release_sel > 8 ? release_sel - 8 : 0;
    for (int i = first; i < ld->nreleases && i < first + 10; i++) {
        float y = sy + 92 + (i - first) * 49;
        if (i == release_sel) fill_round(sx + 12, y, 226, 44, 9, C->tab_active_bg, 255);
        text(F_BODY, sx + 26, y + 3, i == release_sel ? C->tab_active : C->tab, 255, LEFT, ld->releases[i].version);
        text(F_TINY, sx + 26, y + 26, C->muted, 255, LEFT, ld->releases[i].date);
        item(I_RELEASE, i, sx + 12, y, 226, 44, 0);
        if (is_focused(I_RELEASE, i)) focus_ring(sx + 12, y, 226, 44);
    }
    if (!ld->nreleases) return;
    const LRelease* r = &ld->releases[release_sel];
    float x = sx + 284, w = sw - 284 - 36, top = sy + 18, bottom = sy + sh - 14;
    SDL_Rect clip = {(int)x - 4, (int)top, (int)w + 8, (int)(bottom - top)};
    SDL_RenderSetClipRect(ren, &clip);
    float y = top + 6 - detail_scroll;
    text(F_H2, x, y, C->text, 255, LEFT, r->title[0] ? r->title : r->version);
    char meta[160];
    snprintf(meta, sizeof meta, "%s%s%s", r->date, r->game_version[0] ? " · Game " : "", r->game_version);
    text(F_SMALL, x, y + 42, C->muted, 255, LEFT, meta);
    y += 82;
    const char* cols[2] = {r->launcher, r->game};
    const char* names[2] = {"Launcher", "Game"};
    for (int c = 0; c < 2; c++) {
        if (!cols[c][0]) continue;
        group_title(x, y, names[c]);
        y += 30;
        const char* s = cols[c];
        static char line[2048];
        while (*s) {
            size_t n = strcspn(s, "\n");
            snprintf(line, sizeof line, "%.*s", (int)n, s);
            text(F_BODY, x + 4, y, C->title, 255, LEFT, "·");
            y += text_wrap(F_BODY, x + 22, y, w - 26, C->label, 255, line, 1) + 8;
            s += n; if (*s) s++;
        }
        y += 12;
    }
    float total = y + detail_scroll - top;
    if (detail_scroll > total - (bottom - top) + 20) detail_scroll = fmaxf(0, total - (bottom - top) + 20);
    SDL_RenderSetClipRect(ren, NULL);
}

static void draw_hints(void)
{
    const char* h = asking ? "A  Yes     B  Cancel"
                  : page == P_PLAY ? "A  Select     Y  Switch game     L / R  Pages     +  Exit"
                  : page == P_NEWS ? "↑↓  Releases     ZL / ZR  Scroll     B  Back     L / R  Pages     +  Exit"
                  : page == P_SETTINGS && in_nav ? "↑↓  Sections     A / →  Open     B  Back     X  Play     L / R  Pages     +  Exit"
                  : page == P_SETTINGS ? "↑↓  Settings     ←→  Change     B  Sections     X  Play     L / R  Pages     +  Exit"
                  : "←→↑↓  Move     A  Select     B  Back     X  Play     L / R  Pages     +  Exit";
    float w = text_width(F_TINY, h) + 28;
    fill_round(1256 - w, 688, w, 26, 13, 0x000000, 0x66);
    text(F_TINY, 1256 - w / 2, 692, 0xffffff, 235, CENTER, h);
    if (toast[0] && armGetSystemTick() < toast_until) {
        float tw = fminf(1180, text_width(F_BODY, toast) + 48);
        fill_round(640 - tw / 2, 616, tw, 50, 12, C->text, 245);
        text(F_BODY, 640, 628, C->sheet, 255, CENTER, toast);
    }
}

static void draw_question(void)
{
    fill(0, 0, 1280, 720, 0x000000, 0x99);
    fill_round(290, 220, 700, 260, 18, C->group_line, 255);
    fill_round(291, 221, 698, 258, 17, C->sheet, 255);
    text_wrap(F_LABEL, 330, 258, 620, C->text, 255, asking, 1);
    fill_round(330, 398, 280, 52, 11, ld->pal->play, 255);
    text(F_LABEL, 470, 410, ld->pal->play_text, 255, CENTER, "A  Yes");
    item(I_YES, 0, 330, 398, 280, 52, 1);
    fill_round(670, 398, 280, 52, 11, C->group_line, 255);
    text(F_LABEL, 810, 410, C->text, 255, CENTER, "B  Cancel");
    item(I_NO, 0, 670, 398, 280, 52, 1);
}

static void draw(void)
{
    C = row_on("darkMode") ? &ld->pal->dark : &ld->pal->light;
    nitems = 0;
    color(ld->pal->backdrop, 255);
    SDL_RenderClear(ren);
    if (page == P_PLAY) draw_play();
    else if (page == P_SETTINGS) draw_settings();
    else if (page == P_SAVES) draw_saves();
    else draw_news();
    draw_topbar();
    if (asking) draw_question();
    draw_hints();
    SDL_RenderPresent(ren);
}

/* ---------------------------------------------------------------- doing things */
#ifdef ORRE_LAUNCHER
/* The Orre Launcher's picker: the other game's settings, saves and disc, shown in place (its tab, or Y). The game
 * last shown opens next time (ORRE_DIR/orre.txt). */
static void select_game(const char* id)
{
    for (int i = 0; i < ngctx; i++) {
        if (strcmp(gctx[i].id, id) || &gctx[i] == gm) continue;
        if (choice) { choices_save(); free(choice); choice = NULL; }
        gm = &gctx[i]; ld = &gm->d;
        mkdir(DIR_, 0755);
        disc[0] = 0; disc_problem = NULL; prompts_ready = 0; rand_seed[0] = 0; auto_backups = 1;
        choices_load(); prompts_make(); check_disc(); list_backups();
        subtab = 0; settings_scroll = 0; detail_scroll = 0; release_sel = 0; focused_kind = -1;
        for (int k = 0; k < NPAGES; k++) focus[k] = 0;
        FILE* f = fopen(ORRE_DIR "/orre.txt", "w");
        if (f) { fprintf(f, "game=%s\n", gm->id); fclose(f); }
        colo_log("launcher: %s shown\n", gm->name);
        return;
    }
}
#else
static void select_game(const char* id) { (void)id; }
#endif

static void go(int p)
{
    page = p; focus[p] = 0; focused_kind = -1;
    if (p == P_SETTINGS) in_nav = 1;
    if (p == P_SAVES) list_backups();
}

static void play(void)
{
    if (applet_mode || disc_problem) { say("%s", applet_mode ? "Not enough memory in the Album: start the Homebrew Menu by holding R while starting a game." : disc_problem); return; }
    char f[512];
    if (language_folder(f, sizeof f) < 0) { say("That language pack isn't on the SD card: make it with switch-port/sd-extras.js on a PC (it goes in %s).", f); return; }
    if (generations_file(f, sizeof f) < 0) { say("Those later generations aren't on the SD card: make them with switch-port/sd-extras.js on a PC from your disc."); return; }
#ifdef ORRE_LAUNCHER
    {   /* the game's NRO, started by the Homebrew loader as this one exits */
        const LGame* g = &ld->games[this_game()];
        struct stat st;
        if (stat(g->nro, &st) != 0) { say("%s isn't on the SD card: put its NRO at %s.", g->name, g->nro); return; }
        if (!envHasNextLoad()) { say("Starting a game needs the Homebrew Menu's loader, which this emulator doesn't have: open %s here.", g->nro); return; }
    }
#endif
    result = 1;
}

static void change_row(int i, int dir)
{
    const LRow* r = &ld->rows[i];
    if (held(i)) { say("%s", ld->locked_note); return; }
    if (!dep_on(i)) { say("This only matters with %s set.", ld->rows[r->dep].label); return; }
    int c = choice[i] + dir;
    if (r->kind == LK_RANGE) c = c < 0 ? 0 : c >= r->nopts ? r->nopts - 1 : c;
    else c = (c + r->nopts) % r->nopts;
    choice[i] = c;
    if (!strcmp(r->id, "randomizer") && !strcmp(r->opts[c].value, "true")) {   /* the run's seed, shown as it is made */
        if (!rand_seed[0]) rand_new_seed();
        say("Randomizer seed %s: a new save takes it.", rand_seed);
    }
}

static void answer(int yes)
{
    const char* q = asking;
    asking = NULL;
    if (!yes || !q) return;
    if (asking_kind == I_RESTORE && nbackups) {
        const char* err = restore_backup(&backups[backup_pick]);
        list_backups();
        if (err) say("%s", err); else say("Restored. Your saves from before are in a new backup.");
    }
}

static void activate(int kind, int arg, int dir)
{
    switch (kind) {
    case I_NAV: go(arg); break;
    case I_SUBTAB: subtab = arg; settings_scroll = 0; focus[P_SETTINGS] = 0; in_nav = 1; break;
    case I_PLAY: play(); break;
    case I_COG: go(P_SETTINGS); break;
    case I_ROW: change_row(arg, dir); break;
    case I_BACKUP: {
        int n = backup_saves("manual");
        list_backups();
        if (n > 0) say("Saved %d memory card file%s to the backup folder.", n, n == 1 ? "" : "s");
        else if (!n) say("No memory card files to back up yet.");
        else say("The backup failed: is the SD card full?");
        break;
    }
    case I_PICK: if (nbackups) backup_pick = (backup_pick + (dir < 0 ? 1 : nbackups - 1)) % nbackups; break;
    case I_RESTORE: if (nbackups) { asking = "Restore this backup? Your current saves are backed up first."; asking_kind = I_RESTORE; } break;
    case I_AUTOBK: auto_backups = !auto_backups; break;
    case I_RELEASE: release_sel = arg; detail_scroll = 0; break;
    case I_YES: answer(1); break;
    case I_NO: answer(0); break;
    case I_GAME: switch_game(arg); break;
    }
}

static void tap(float x, float y)
{
    for (int i = nitems - 1; i >= 0; i--) {
        Item* it = &items[i];
        if (asking && it->kind != I_YES && it->kind != I_NO) continue;
        if (x < it->r.x || x >= it->r.x + it->r.w || y < it->r.y || y >= it->r.y + it->r.h) continue;
        /* the focus follows the touch */
        int k = 0;
        for (int j = 0; j < nitems; j++) if (focusable(&items[j])) { if (j == i) { focus[page] = k; break; } k++; }
        if (it->kind == I_ROW) {
            const LRow* r = &ld->rows[it->arg];
            in_nav = 0;
            float cx = it->r.x + it->r.w - CTRL_W - 20;
            if (r->kind == LK_RANGE && x >= cx && !held(it->arg) && dep_on(it->arg)) {   /* the slider: where it was touched */
                float f = (x - cx - 8) / (CTRL_W - 16);
                choice[it->arg] = (short)fminf(r->nopts - 1, fmaxf(0, roundf(f * (r->nopts - 1))));
            } else activate(I_ROW, it->arg, r->kind == LK_SELECT && x >= cx && x < cx + CTRL_W / 2 ? -1 : 1);
        } else if (it->kind == I_PICK) activate(I_PICK, 0, x < it->r.x + it->r.w / 2 ? 1 : -1);
        else activate(it->kind, it->arg, 1);
        return;
    }
}

/* the focus: an index among this frame's focusable items */
static void resolve_focus(void)
{
    int k = 0, n = 0;
    for (int j = 0; j < nitems; j++) if (focusable(&items[j])) n++;
    if (focus[page] >= n) focus[page] = n ? n - 1 : 0;
    if (focus[page] < 0) focus[page] = 0;
    focused_kind = focused_arg = -1;
    for (int j = 0; j < nitems; j++) {
        if (!focusable(&items[j]) || k++ != focus[page]) continue;
        focused_kind = items[j].kind; focused_arg = items[j].arg;
        static int last = -1, last_tab = -1;
        if (page == P_SETTINGS && items[j].kind == I_ROW && (focus[page] != last || subtab != last_tab)) {   /* kept in view, when it moves */
            last = focus[page]; last_tab = subtab;
            if (focus[page] == 0) settings_scroll = 0;
            else if (items[j].r.y < 110) settings_scroll -= 110 - items[j].r.y;
            else if (items[j].r.y + items[j].r.h > 666) settings_scroll += items[j].r.y + items[j].r.h - 666;
        }
        if (page == P_NEWS && items[j].kind == I_RELEASE && items[j].arg != release_sel) { release_sel = items[j].arg; detail_scroll = 0; }
    }
}

/* ---------------------------------------------------------------- the directions
 * The d-pad, or the left stick read as a position: a direction counts from 60% of the way out and lets go below
 * 35% (libnx's stick "buttons" flicker at their edge), only along the axis the stick is clearly pushed along.
 * Each repeats while held: after 420 ms, then every 140 ms. */
enum { D_NONE, D_UP, D_DOWN, D_LEFT, D_RIGHT };
static int stick_dir;
static int read_dir(PadState* pad)
{
    u64 b = padGetButtons(pad);
    if (b & HidNpadButton_Up) return D_UP;
    if (b & HidNpadButton_Down) return D_DOWN;
    if (b & HidNpadButton_Left) return D_LEFT;
    if (b & HidNpadButton_Right) return D_RIGHT;
    HidAnalogStickState st = padGetStickPos(pad, 0);
    int ax = abs(st.x), ay = abs(st.y), m = ax > ay ? ax : ay;
    const int on = JOYSTICK_MAX * 6 / 10, off = JOYSTICK_MAX * 35 / 100;
    if (m < off) stick_dir = D_NONE;
    else if (m >= on) {
        int want = ax > ay ? (st.x < 0 ? D_LEFT : D_RIGHT) : (st.y > 0 ? D_UP : D_DOWN);
        /* another axis takes over only when it is clearly the one pushed */
        if (!stick_dir || (want != stick_dir && (ax > ay ? ax > ay * 3 / 2 : ay > ax * 3 / 2))) stick_dir = want;
    }
    return stick_dir;
}

/* left or right from the focused item to the nearest one that way */
static void move_sideways(int d)
{
    int k = 0, from = -1;
    for (int j = 0; j < nitems; j++) if (focusable(&items[j])) { if (k == focus[page]) from = j; k++; }
    if (from < 0) return;
    float fx = items[from].r.x + items[from].r.w / 2, fy = items[from].r.y + items[from].r.h / 2, best = 1e9f;
    int pick = -1;
    k = 0;
    for (int j = 0; j < nitems; j++) {
        if (!focusable(&items[j])) continue;
        float dx = items[j].r.x + items[j].r.w / 2 - fx, dy = items[j].r.y + items[j].r.h / 2 - fy;
        if (j != from && dx * d > 10) { float score = fabsf(dx) + 3 * fabsf(dy); if (score < best) { best = score; pick = k; } }
        k++;
    }
    if (pick >= 0) focus[page] = pick;
}

static void direction(int d)
{
    if (asking) return;
    if (page == P_SETTINGS && in_nav) {   /* the sections: up and down choose one, right goes into it */
        if (d == D_UP || d == D_DOWN) { subtab = (subtab + (d == D_DOWN ? 1 : ld->ntabs - 1)) % ld->ntabs; settings_scroll = 0; focus[P_SETTINGS] = 0; }
        else if (d == D_RIGHT) { in_nav = 0; focus[P_SETTINGS] = 0; }
        return;
    }
    if (d == D_UP) { if (focus[page] > 0) focus[page]--; }
    else if (d == D_DOWN) focus[page]++;
    else if (focused_kind == I_ROW || focused_kind == I_PICK) activate(focused_kind, focused_arg, d == D_LEFT ? -1 : 1);
    else move_sideways(d == D_LEFT ? -1 : 1);
}

/* ---------------------------------------------------------------- start */

static int video_docked;   /* the mode the screen was made for */
static int video_up(void)
{
    SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { colo_log("launcher: SDL_Init: %s\n", SDL_GetError()); return 0; }
    int docked = video_docked = colo_horizon_docked();
    win = SDL_CreateWindow(ld->str->brand, 0, 0, docked ? 1920 : 1280, docked ? 1080 : 720, 0);
    if (win) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) { colo_log("launcher: no renderer: %s\n", SDL_GetError()); return 0; }
    int ow = 1280, oh = 720;
    SDL_GetRendererOutputSize(ren, &ow, &oh);
    px = ow / 1280.0f;
    SDL_RenderSetLogicalSize(ren, 1280, 720);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    for (int i = 0; i < NFONTS; i++) if (!font_bake(&fonts[i], font_size[i])) { colo_log("launcher: no font texture\n"); return 0; }
    bg_tex = image(ld->bg_rgba, ld->bg_w, ld->bg_h);
    mark_tex = image(ld->mark_rgba, ld->mark_w, ld->mark_h);
    colo_log("launcher: %s %s, %dx%d, %d settings in %d sections, %d releases\n", ld->str->brand, ld->str->launcher_version, ow, oh, ld->nrows, ld->ntabs, ld->nreleases);
    return 1;
}

static void video_down(void)
{
    for (int i = 0; i < NFONTS; i++) { if (fonts[i].tex) SDL_DestroyTexture(fonts[i].tex); fonts[i].tex = NULL; free(fonts[i].extra); fonts[i].extra = NULL; }
    if (bg_tex) SDL_DestroyTexture(bg_tex);
    if (mark_tex) SDL_DestroyTexture(mark_tex);
    bg_tex = mark_tex = NULL;
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    ren = NULL; win = NULL;
    SDL_Quit();
}

int colo_switch_launcher(void)
{
    games_init();
#ifdef ORRE_LAUNCHER
    {   /* the game shown last time */
        char l[64] = "";
        FILE* f = fopen(ORRE_DIR "/orre.txt", "r");
        if (f) { if (!fgets(l, sizeof l, f)) l[0] = 0; fclose(f); }
        for (int i = 0; i < ngctx; i++) if (!strncmp(l, "game=", 5) && !strncmp(l + 5, gctx[i].id, strlen(gctx[i].id))) { gm = &gctx[i]; ld = &gm->d; }
    }
#else
    {   /* started by the Orre Launcher (switch-port/orre): it showed this game's settings and wrote its launcher.env */
        struct stat st;
        if (stat(gpath("/launcher.go"), &st) == 0) {
            remove(gpath("/launcher.go"));
            colo_log("launcher: started by the Orre Launcher\n");
            return 1;
        }
    }
#endif
    mkdir(DIR_, 0755);
    choices_load();
    prompts_make();
    check_disc();
    list_backups();
    AppletType at = appletGetAppletType();
    applet_mode = at != AppletType_Application && at != AppletType_SystemApplication;

    padConfigureInput(8, HidNpadStyleSet_NpadStandard);   /* (as SDL does for the game) */
    PadState pad;
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();

    /* test aid: COLO_LAUNCHER_AUTOPLAY=1 in settings.txt starts the game at once, as Play (automated test runs) */
    int autoplay = 0;
    char switch_to[32] = "";
    int shot = 0;   /* test aid: COLO_LAUNCHER_SHOT=1 writes the Play page to launcher-shot.ppm and exits */   /* test aid: COLO_LAUNCHER_SWITCH=<game> chooses that game at once, as its tab */
    FILE* sf = fopen(gpath("/settings.txt"), "r");
    if (sf) {
        char l[256];
        while (fgets(l, sizeof l, sf)) {
            if (!strncmp(l, "COLO_LAUNCHER_AUTOPLAY=1", 24)) autoplay = 1;
            if (!strncmp(l, "COLO_LAUNCHER_SWITCH=", 21)) sscanf(l + 21, "%31s", switch_to);
            if (!strncmp(l, "COLO_LAUNCHER_SHOT=1", 20)) shot = 1;
        }
        fclose(sf);
    }
    result = -1;
    if (switch_to[0]) {
        colo_log("launcher: COLO_LAUNCHER_SWITCH: %s\n", switch_to);
        for (int i = 0; i < ld->ngames; i++) if (!strcmp(ld->games[i].id, switch_to)) switch_game(i);
#ifndef ORRE_LAUNCHER
        if (result < 0) colo_log("launcher: no switch: %s\n", toast);
#endif
    }
    if (result >= 0) {}
    else if (autoplay) { colo_log("launcher: COLO_LAUNCHER_AUTOPLAY: Play\n"); result = 1; }
    else if (!video_up()) { video_down(); result = 1; }   /* no screen: the game as before, with the choices saved last time */
    else {
        u64 held_since = 0, last_repeat = 0, zheld_since = 0, zlast = 0, last_z = 0;
        int last_dir = D_NONE;
        int touching = 0; float tx0 = 0, ty0 = 0, tx = 0, ty = 0;
        draw(); resolve_focus();
        while (result < 0) {
            if (!appletMainLoop()) { result = 0; break; }
            /* docked or handheld: the screen made again at the mode's resolution */
            if (colo_horizon_docked() != video_docked) {
                colo_log("launcher: %s now\n", video_docked ? "handheld" : "docked");
                video_down();
                if (!video_up()) { video_down(); result = 1; break; }
            }
            padUpdate(&pad);
            u64 down = padGetButtonsDown(&pad), held = padGetButtons(&pad), now = armGetSystemTick();
            int d = read_dir(&pad), step = D_NONE;
            if (d != last_dir) { step = d; held_since = last_repeat = now; }
            else if (d && armTicksToNs(now - held_since) > 420000000ull && armTicksToNs(now - last_repeat) > 140000000ull) { step = d; last_repeat = now; }
            last_dir = d;
            u64 z = held & (HidNpadButton_ZL | HidNpadButton_ZR);   /* ZL/ZR repeat too */
            if (z != last_z) zheld_since = zlast = now;
            else if (z && armTicksToNs(now - zheld_since) > 420000000ull && armTicksToNs(now - zlast) > 140000000ull) { down |= z; zlast = now; }
            last_z = z;

            if (asking) {
                if (down & HidNpadButton_A) answer(1);
                else if (down & HidNpadButton_B) answer(0);
            } else if (down & HidNpadButton_L) go((page + NPAGES - 1) % NPAGES);
            else if (down & HidNpadButton_R) go((page + 1) % NPAGES);
            else if (down & HidNpadButton_Plus) result = 0;
            else if (down & HidNpadButton_X) play();
            else if (page == P_PLAY && (down & HidNpadButton_Y)) switch_game((this_game() + 1) % ld->ngames);   /* (the launcher: X) */
            else if (down & HidNpadButton_B) { if (page == P_SETTINGS && !in_nav) in_nav = 1; else if (page != P_PLAY) go(P_PLAY); }
            else if (page == P_SETTINGS && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {
                subtab = (subtab + (down & HidNpadButton_ZR ? 1 : ld->ntabs - 1)) % ld->ntabs;
                settings_scroll = 0; focus[P_SETTINGS] = 0;
            } else if (page == P_NEWS && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {
                detail_scroll = fmaxf(0, detail_scroll + (down & HidNpadButton_ZR ? 60 : -60));
            } else if (down & HidNpadButton_A) {
                if (page == P_SETTINGS && in_nav) { in_nav = 0; focus[P_SETTINGS] = 0; }
                else if (focused_kind >= 0) activate(focused_kind, focused_arg, 1);
            } else if (step) direction(step);

            HidTouchScreenState ts = {0};
            if (hidGetTouchScreenStates(&ts, 1) && ts.count > 0) {
                tx = ts.touches[0].x; ty = ts.touches[0].y;   /* (1280x720, as the layout) */
                if (!touching) { touching = 1; tx0 = tx; ty0 = ty; }
                else if (page == P_SETTINGS && tx > 280 && fabsf(ty - ty0) > 24) { settings_scroll = fmaxf(0, settings_scroll - (ty - ty0)); ty0 = ty; tx0 = -1000; }
                else if (page == P_NEWS && tx > 300 && fabsf(ty - ty0) > 24) { detail_scroll = fmaxf(0, detail_scroll - (ty - ty0)); ty0 = ty; tx0 = -1000; }
            } else if (touching) {
                touching = 0;
                if (fabsf(tx - tx0) < 24 && fabsf(ty - ty0) < 24) tap(tx, ty);
            }
            if (result < 0) { draw(); resolve_focus(); }
            if (shot && result < 0 && ++shot > 30) {
                int w = 0, h = 0; SDL_GetRendererOutputSize(ren, &w, &h);
                u8* px = malloc((size_t)w * h * 4);
                SDL_RenderSetLogicalSize(ren, 0, 0);
                if (px && SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_RGBA32, px, w * 4) == 0) {
                    FILE* f = fopen(gpath("/launcher-shot.ppm"), "wb");
                    if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); for (int i = 0; i < w * h; i++) fwrite(px + 4 * i, 1, 3, f); fclose(f); }
                    colo_log("launcher: shot %dx%d\n", w, h);
                }
                free(px);
                result = 0;
            }
        }
        video_down();
    }

    choices_save();
    if (result == 1) {
        env_save();
        if (auto_backups) {
            int n = backup_saves("before-play");
            if (n < 0) colo_log("launcher: the save backup before playing failed\n");
            else if (n) colo_log("launcher: %d memory card files backed up before playing\n", n);
        }
    }
#ifdef ORRE_LAUNCHER
    if (result == 1) {   /* the game's NRO next, told not to show a launcher of its own */
        const LGame* g = &ld->games[this_game()];
        FILE* f = fopen(gpath("/launcher.go"), "w");
        if (f) { fputs("1\n", f); fclose(f); }
        Result rc = next_load(g->nro);
        colo_log("launcher: starting %s (%s): %#x\n", g->name, g->nro, rc);
    }
#endif
    free(choice); choice = NULL;
    colo_log("launcher: %s\n", result == 1 ? "play" : switching >= 0 ? "exit, for the other game" : "exit");
#ifndef ORRE_LAUNCHER
    if (result != 1) colo_horizon_release();   /* (no game ran: the next NRO needs its memory) */
#endif
    return result == 1;
}

#endif
