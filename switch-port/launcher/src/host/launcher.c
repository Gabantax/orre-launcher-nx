/* The launcher on the Switch: the launcher (src/ of this repository) built for the console. Its pages, settings,
 * texts, choices and pictures come from the launcher itself through switch-port/launcher/gen.js
 * (launcher_data.c, made at each build); this file only shows them: the Play screen, Saves, Settings and What's
 * new, as the launcher lays them out, worked with the Joy-Con or the touch screen.
 *
 * On a PC the launcher starts the game with the variables its settings make (port.js buildEnvironment). Here it
 * writes them to COLO_SWITCH_DIR/launcher.env, which main.c's switch_settings reads before settings.txt (so a line
 * there still wins, for tests); the choices themselves are kept in launcher.txt (id=value, the launcher's ids).
 * Save backups are the launcher's (saves.js): backups/<id>/files and a manifest.json with each file's SHA-256, made
 * before playing unless Back up automatically is off, and before a restore. Drawn with SDL's renderer and Inter (the
 * launcher's typeface, built in for hdfont.c), all of it gone again before the game opens its own window. */
/* How the pieces fit.
 * Pages: state.h declares the P_ ids, the open page's globals and the PAGES table (one Page row per page: name, draw, input);
 * this file holds the shared parts (games, choices, backups, drawing, input, Play) and includes the page headers late,
 * once the helpers they use exist: ui.h (widgets, tabs, 3D stage), storypage.h, managepage.h, pkedit.h, pokepage.h.
 * Build: gen.js makes launcher_data.c (rows, texts, pictures; per game) and launcher_text.h (T_<id>) from the launcher's own
 * src/; launcher/orre/build.sh compiles this file into the Orre Launcher with -DORRE_LAUNCHER and both games'
 * launcher_data.c (a game's NRO has no launcher). A page that is not in the PC launcher does not belong here, it goes in a *page.h. */
#ifdef __SWITCH__
#include "colo.h"
#include "launcher.h"
#include "words.h"     /* (the model code's messages) */
#include "i18n.h"      /* the menu language (ORRE_DIR/lang): text(), its measures and say() translate */
#define TR(s) i18n_tr(s)     /* a word put into a line */
#define TRF(s) i18n_trf(s)   /* a printf format: translated only when its conversions match */
#include "launcher_text.h"   /* T_<id>: the launcher's index.html texts (gen.js) */
#include "fsutil.h"
#include "shadowanim.h"
#include "jukebox.h"
#include "soundtrack.h"
#include "dexdisc.h"
#include "dexhsd.h"
#include "heroretarget.h"
#include "herocolor.h"
#include "dexmodel.h"
#include "mapbg.h"     /* the menus' 3D background */
#include "dexwalk.h"
#include "storyedit.h"
#include "teambuild.h"
#include "hero-colors-data.h"
#include <pthread.h>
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
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>
#define STBTT_STATIC   /* (hdfont.c has its own copy, static too) */
#define STB_TRUETYPE_IMPLEMENTATION
#include "ext/stb/stb_truetype.h"
#include "state.h"   /* the page table's struct, the open page's globals, the pages' prototypes: first, so the pages' prototypes before any header */

extern const unsigned char colo_inter_ttf[];
/* ---------------------------------------------------------------- the game shown
 * Its folder, disc and memory card, and the launcher's data for it (launcher_data.c, by gen.js). A game's NRO has
 * its own one; the Orre Launcher (ORRE_LAUNCHER: switch-port/orre) both games', the game picker choosing between them
 * (each data file's names prefixed colo_ and xd_ there). */
typedef struct {
    const LRow* rows; const LTab* tabs; int ntabs, nrows; const char* override_id; const char* locked_note; const short* env_order;
    const LStrings* str; const LPalette* pal; const char* autobackup_label; const char* autobackup_help;
    const LRandBit* rand; int nrand, rand_parts, rand_game_gens, generations; const unsigned char* relearner_bin; int relearner_len; const LPromptStrip* prompts; int nprompts; const char* prompts_stamp;
    const LGame* games; int ngames; const char* switch_label; const LReason* reasons; int nreasons; const int* extra_cp; int nextra;
    const unsigned char *mark_rgba; int mark_w, mark_h; const float *stage, *stage_headline; const LStage* stage_info;
    const unsigned char *bg_colosseum_z, *bg_xd_z; unsigned int bg_colosseum_z_size, bg_colosseum_rgba_size, bg_xd_z_size, bg_xd_rgba_size;
    int bg_colosseum_w, bg_colosseum_h, bg_xd_w, bg_xd_h;
} LData;
/* gen.js writes a game's data as globals named lnc_*. In the Orre build both games' sets are linked with colo_ / xd_ prefixed
 * names (objcopy --prefix-symbols); LDATA_DECL declares one set, LDATA_FILL gathers it into an LData. A game's own NRO has one set, no prefix. */
#define LDATA_DECL(p) extern const LRow p##lnc_rows[]; extern const LTab p##lnc_tabs[]; extern const int p##lnc_ntabs, p##lnc_nrows; \
    extern const char* const p##lnc_override_id; extern const char* const p##lnc_locked_note; extern const short p##lnc_env_order[]; \
    extern const LStrings p##lnc_str; extern const LPalette p##lnc_pal; \
    extern const char* const p##lnc_autobackup_label; extern const char* const p##lnc_autobackup_help; extern const LRandBit p##lnc_rand[]; \
    extern const int p##lnc_nrand, p##lnc_rand_parts, p##lnc_rand_game_gens, p##lnc_generations; extern const LPromptStrip p##lnc_prompts[]; \
    extern const unsigned char p##lnc_relearner_bin[]; extern const int p##lnc_relearner_len; \
    extern const int p##lnc_nprompts; extern const char* const p##lnc_prompts_stamp; extern const LGame p##lnc_games[]; extern const int p##lnc_ngames; \
    extern const char* const p##lnc_switch_label; extern const LReason p##lnc_reasons[]; extern const int p##lnc_nreasons; \
    extern const int p##lnc_extra_cp[]; extern const int p##lnc_nextra; extern const unsigned char p##lnc_mark_rgba[]; \
    extern const int p##lnc_mark_w, p##lnc_mark_h; extern const float p##lnc_stage[], p##lnc_stage_headline[]; extern const LStage p##lnc_stage_info; \
    extern const unsigned char p##lnc_bg_colosseum_z[], p##lnc_bg_xd_z[]; \
    extern const unsigned int p##lnc_bg_colosseum_z_size, p##lnc_bg_colosseum_rgba_size, p##lnc_bg_xd_z_size, p##lnc_bg_xd_rgba_size; \
    extern const int p##lnc_bg_colosseum_w, p##lnc_bg_colosseum_h, p##lnc_bg_xd_w, p##lnc_bg_xd_h;
#define LDATA_FILL(d, p) do { LData* d_ = (d); \
    d_->rows = p##lnc_rows; d_->tabs = p##lnc_tabs; d_->ntabs = p##lnc_ntabs; d_->nrows = p##lnc_nrows; d_->override_id = p##lnc_override_id; \
    d_->locked_note = p##lnc_locked_note; d_->env_order = p##lnc_env_order; \
    d_->str = &p##lnc_str; d_->pal = &p##lnc_pal; d_->autobackup_label = p##lnc_autobackup_label; d_->autobackup_help = p##lnc_autobackup_help; \
    d_->rand = p##lnc_rand; d_->nrand = p##lnc_nrand; d_->rand_parts = p##lnc_rand_parts; d_->rand_game_gens = p##lnc_rand_game_gens; \
    d_->generations = p##lnc_generations; d_->relearner_bin = p##lnc_relearner_bin; d_->relearner_len = p##lnc_relearner_len; d_->prompts = p##lnc_prompts; d_->nprompts = p##lnc_nprompts; d_->prompts_stamp = p##lnc_prompts_stamp; \
    d_->games = p##lnc_games; d_->ngames = p##lnc_ngames; d_->switch_label = p##lnc_switch_label; d_->reasons = p##lnc_reasons; \
    d_->nreasons = p##lnc_nreasons; d_->extra_cp = p##lnc_extra_cp; d_->nextra = p##lnc_nextra; \
    d_->mark_rgba = p##lnc_mark_rgba; d_->mark_w = p##lnc_mark_w; d_->mark_h = p##lnc_mark_h; \
    d_->stage = p##lnc_stage; d_->stage_headline = p##lnc_stage_headline; d_->stage_info = &p##lnc_stage_info; \
    d_->bg_colosseum_z = p##lnc_bg_colosseum_z; d_->bg_colosseum_z_size = p##lnc_bg_colosseum_z_size; d_->bg_colosseum_rgba_size = p##lnc_bg_colosseum_rgba_size; \
    d_->bg_colosseum_w = p##lnc_bg_colosseum_w; d_->bg_colosseum_h = p##lnc_bg_colosseum_h; \
    d_->bg_xd_z = p##lnc_bg_xd_z; d_->bg_xd_z_size = p##lnc_bg_xd_z_size; d_->bg_xd_rgba_size = p##lnc_bg_xd_rgba_size; \
    d_->bg_xd_w = p##lnc_bg_xd_w; d_->bg_xd_h = p##lnc_bg_xd_h; } while (0)
typedef struct { const char* id; const char* name; const char* disc_id; const char* dir; const char* saves; LData d; } LGameCtx;
static LGameCtx gctx[2];
static int ngctx;
static LGameCtx* gm;     /* the game shown */
static const LData* ld;  /* its launcher data */
#ifdef ORRE_LAUNCHER
LDATA_DECL(colo_)
LDATA_DECL(xd_)
#endif
/* Fills gctx, gm and ld once: one game for a game's NRO, both for the Orre Launcher (select_game moves gm and ld between them). */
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
/* a path in the game's folder (a few at a time: rotating buffers, each thread its own: why: Play's worker (playfade.h)
 * makes the backup and the hero paint while the main thread draws, and both take paths here) */
static const char* gpath(const char* rest)
{
    static __thread char b[8][320]; static __thread int k;
    k = (k + 1) & 7;
    snprintf(b[k], sizeof b[k], "%s%s", gm->dir, rest);
    return b[k];
}
#define DIR_ (gm->dir)
#define CHOICES gpath("/launcher.txt")
#define ENVFILE gpath("/launcher.env")
/* The memory cards (saves.js, host/card.c): slot 1 is card-a, slot N card-a-N beside it, and card-slot names the one in use.
 * SAVES is the card in use, as the PC's currentSaveDirectory; the Saves tab lists them all. */
static void cards_dir(char* out, size_t n)   /* the folder the cards are in */
{
    snprintf(out, n, "%s", gpath(gm->saves));
    char* cut = strrchr(out, '/');
    if (cut) *cut = 0;
}
static const char* slot_path(int slot)
{
    static __thread char b[4][360]; static __thread int k;   /* (each thread its own, as gpath's) */
    char d[320];
    k = (k + 1) & 3;
    cards_dir(d, sizeof d);
    if (slot > 1) snprintf(b[k], sizeof b[k], "%s/card-a-%d", d, slot); else snprintf(b[k], sizeof b[k], "%s/card-a", d);
    return b[k];
}
/* the number in card-slot (1 when missing or odd); read each time, the game's own title may have changed it */
static int slot_in_use(void)
{
    char f[360]; int n = 1;
    cards_dir(f, sizeof f);
    strncat(f, "/card-slot", sizeof f - strlen(f) - 1);
    FILE* fp = fopen(f, "r");
    if (fp) { if (fscanf(fp, "%d", &n) != 1 || n < 1 || n > 99) n = 1; fclose(fp); }
    return n;
}
#define SAVES slot_path(slot_in_use())
#define BACKUPS gpath("/backups")
#define PROMPTS gpath("/prompts")   /* the button prompts' strips (prompts_make) */
#define HERO_COLORS_FILE gpath("/hero-colors.txt")
static int prompts_ready;

/* ---------------------------------------------------------------- the choices */
static short* choice;        /* per row: its option */
static int auto_backups = 1;

static int option_of(const LRow* r, const char* v)
{
    for (int i = 0; i < r->nopts; i++) if (!strcmp(r->opts[i].value, v)) return i;
    return -1;
}

/* ---------------------------------------------------------------- rows that choose a file from a folder on the SD card
 * A PC launcher's Choose file opens a file dialog; a Switch has none, so (no switch.json row uses this now)
 * gen.js (switch.json switchRows, files) makes a select row whose first option carries "@FILES:dir:exts:KEY:check@".
 * Here that row gets a copy of its game's rows with the options listed from ORRE_DIR/dir (None first, then each file
 * the check accepts, by name), each setting KEY to the file's path: env_save writes it as it does any option's lines.
 * Listed again at the start, when the game changes and when Settings opens (files copied by FTP show up). */
#define FILES_MAX 40
typedef struct {
    int row; char dir[48], exts[48], key[40], check[8], none[64];
    int n; LOpt opt[FILES_MAX + 1]; char name[FILES_MAX][96]; char env[FILES_MAX][280];
    char shown[FILES_MAX][64];   /* what the list shows: a menu language file's own name (lang_name), else the file's */
} FileRow;
/* A menu language file's name for the list ("Deutsch"): its "# name: ..." line among the first lines (i18n.c reads it
 * as a comment, so an older launcher takes the file as before); none: "" and the file's name shows. */
static void lang_name(const char* path, char* out, size_t n)
{
    out[0] = 0;
    FILE* f = fopen(path, "r");
    char line[256];
    for (int k = 0; f && k < 30 && fgets(line, sizeof line, f); k++) {
        const char* s = line + (k == 0 && !strncmp(line, "\xEF\xBB\xBF", 3) ? 3 : 0);   /* (a UTF-8 mark) */
        if (strncmp(s, "# name:", 7)) continue;
        s += 7;
        while (*s == ' ' || *s == '\t') s++;
        size_t len = strcspn(s, "\r\n");
        while (len && (s[len - 1] == ' ' || s[len - 1] == '\t')) len--;
        if (len) snprintf(out, n, "%.*s", (int)len, s);
        break;
    }
    if (f) fclose(f);
}
typedef struct { LRow* rows; FileRow* files; int nfiles; } FileSet;
static FileSet fsets[2];

static int ext_in(const char* name, const char* exts)   /* ".sav" in "sav,srm", any case */
{
    const char* dot = strrchr(name, '.');
    if (!dot || !dot[1]) return 0;
    dot++;
    for (const char* e = exts; *e;) {
        size_t len = strcspn(e, ",");
        if (strlen(dot) == len && !strncasecmp(dot, e, len)) return 1;
        e += len + (e[len] == ',');
    }
    return 0;
}
/* what the PC launcher checks when a file is chosen (src/gba.js checkBios, checkGamePak; gen3-save.js reads the save): a
 * BIOS is 16 KB, a Game Pak has the GBA header's fixed byte, a save has a Gen 3 save's size (the game reads it for real) */
static int file_ok(const char* check, const char* path, const struct stat* st)
{
    if (!S_ISREG(st->st_mode)) return 0;
    if (!strcmp(check, "lang")) return st->st_size <= I18N_MAX_FILE && strcmp(strrchr(path, '/') + 1, "template.txt");
    if (!strcmp(check, "bios")) return st->st_size == 16384;
    if (!strcmp(check, "save")) return st->st_size >= 0x8000 && st->st_size <= 0x40000;
    if (!strcmp(check, "rom")) {
        unsigned char h[0xB3];
        FILE* f = fopen(path, "rb");
        if (!f) return 0;
        int ok = fread(h, 1, sizeof h, f) == sizeof h && h[0xB2] == 0x96;
        fclose(f);
        return ok;
    }
    return 1;
}
static void files_make_dirs(const char* dir)   /* ORRE_DIR/gba/saves: each level, so the player sees where to copy to */
{
    char p[160];
    snprintf(p, sizeof p, ORRE_DIR "/%s", dir);
    for (char* s = p + sizeof ORRE_DIR; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
}
static void file_row_scan(FileRow* f, LRow* row)
{
    f->n = 0;
    files_make_dirs(f->dir);
    char dir[160];
    snprintf(dir, sizeof dir, ORRE_DIR "/%s", f->dir);
    DIR* d = opendir(dir);
    struct dirent* e;
    while (d && (e = readdir(d))) {
        char path[320];
        struct stat st;
        if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof f->name[0] || !ext_in(e->d_name, f->exts)) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (stat(path, &st) != 0 || !file_ok(f->check, path, &st)) continue;
        int at = f->n;
        if (at >= FILES_MAX) break;
        while (at > 0 && strcasecmp(f->name[at - 1], e->d_name) > 0) { memcpy(f->name[at], f->name[at - 1], sizeof f->name[0]); at--; }   /* sorted by name */
        snprintf(f->name[at], sizeof f->name[0], "%s", e->d_name);
        f->n++;
    }
    if (d) closedir(d);
    f->opt[0] = (LOpt){ "", f->none, "" };
    for (int i = 0; i < f->n; i++) {
        snprintf(f->env[i], sizeof f->env[0], "%s=%s/%s/%s", f->key, ORRE_DIR, f->dir, f->name[i]);
        f->shown[i][0] = 0;
        if (!strcmp(f->check, "lang")) { char path[320]; snprintf(path, sizeof path, "%s/%s", dir, f->name[i]); lang_name(path, f->shown[i], sizeof f->shown[i]); }
        f->opt[i + 1] = (LOpt){ f->name[i], f->shown[i][0] ? f->shown[i] : f->name[i], f->env[i] };
    }
    row->opts = f->opt;
    row->nopts = (short)(f->n + 1);
}
/* the game's file rows listed (and its rows made its own, once); keep: the choices to keep by value across the listing */
static void files_scan(LGameCtx* g, short* keep)
{
    FileSet* fs = &fsets[g - gctx];
    if (!fs->rows) {
        const LData* d = &g->d;
        fs->rows = malloc(sizeof *fs->rows * (d->nrows ? d->nrows : 1));
        memcpy(fs->rows, d->rows, sizeof *fs->rows * d->nrows);
        for (int i = 0; i < d->nrows; i++) {
            const char* tag = d->rows[i].nopts > 0 ? d->rows[i].opts[0].env : "";
            char spec[240];
            if (strncmp(tag, "@FILES:", 7) || strlen(tag) >= sizeof spec) continue;
            snprintf(spec, sizeof spec, "%s", tag + 7);
            spec[strcspn(spec, "@")] = 0;
            fs->files = realloc(fs->files, sizeof *fs->files * (fs->nfiles + 1));
            FileRow* f = &fs->files[fs->nfiles++];
            memset(f, 0, sizeof *f);
            f->row = i;
            snprintf(f->none, sizeof f->none, "%s", d->rows[i].opts[0].label);
            char* part[4] = { f->dir, f->exts, f->key, f->check };
            const size_t cap[4] = { sizeof f->dir, sizeof f->exts, sizeof f->key, sizeof f->check };
            const char* s = spec;
            for (int k = 0; k < 4; k++) {
                size_t len = strcspn(s, ":");
                snprintf(part[k], cap[k], "%.*s", (int)len, s);
                s += len + (s[len] == ':');
            }
        }
        g->d.rows = fs->rows;
    }
    for (int k = 0; k < fs->nfiles; k++) {
        FileRow* f = &fs->files[k];
        char had[sizeof f->name[0]] = "";
        if (keep && keep[f->row] > 0 && keep[f->row] <= f->n) snprintf(had, sizeof had, "%s", f->name[keep[f->row] - 1]);
        file_row_scan(f, &fs->rows[f->row]);
        if (keep) { int o = had[0] ? option_of(&fs->rows[f->row], had) : 0; keep[f->row] = o < 0 ? 0 : (short)o; }
    }
}

/* the randomizer's seed (the launcher's randomizerSeed): eight hex digits, made when the randomizer is first turned on;
 * the Randomizer tab shows it, the keyboard sets it (Seed) and New seed makes another (rand_type, rand_reroll) */
#include "randseed.h"
static char rand_seed[9];
static void rand_new_seed(void) { u32 v = 0; randomGet(&v, sizeof v); snprintf(rand_seed, sizeof rand_seed, "%08X", v); }

/* The menu language is one choice for both games, not each game's: ORRE_DIR/ui-language.txt, a file name or nothing */
#define UI_LANGUAGE_FILE ORRE_DIR "/ui-language.txt"
static void choices_language(void)
{
    char v[128] = "";
    FILE* f = fopen(UI_LANGUAGE_FILE, "r");
    if (!f) return;
    if (fgets(v, sizeof v, f)) v[strcspn(v, "\r\n")] = 0;
    fclose(f);
    for (int i = 0; i < ld->nrows; i++)
        if (!strcmp(ld->rows[i].id, "switch.uiLanguage")) { const int o = option_of(&ld->rows[i], v); choice[i] = o < 0 ? ld->rows[i].def : (short)o; }
}

#include "gamesettings.h"   /* graphics settings shared by both games, each game's in-game values */

/* Defaults first, then launcher.txt over them, then the shared graphics settings; unknown ids and values are skipped so an older file stays readable. */
static void choices_text_kept(void);   /* (below) */
static void choices_load(void)
{
    files_scan(gm, NULL);   /* (file rows: this game's rows made, their folders listed) */
    rand_seed[0] = 0;   /* (each game's launcher.txt has its own seed: the other game's isn't carried over at a switch) */
    choice = malloc(sizeof *choice * (ld->nrows ? ld->nrows : 1));
    for (int i = 0; i < ld->nrows; i++) choice[i] = ld->rows[i].def;
    FILE* f = fopen(CHOICES, "r");
    if (!f) { shared_load(); choices_language(); return; }
    char l[512];
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        char* e = strchr(l, '=');
        if (l[0] == '#' || !e) continue;
        *e = 0;
        if (!strcmp(l, "autoBackups")) { auto_backups = strcmp(e + 1, "false") != 0; continue; }
        if (!strcmp(l, "randomizerSeed")) {   /* (as the PC reads it: normalizeSeed; none, and the next turn-on makes one) */
            char v[9];
            if (rand_seed_normalize(e + 1, v)) memcpy(rand_seed, v, sizeof v);
            continue;
        }
        for (int i = 0; i < ld->nrows; i++)
            if (!strcmp(ld->rows[i].id, l)) { int o = option_of(&ld->rows[i], e + 1); if (o >= 0) choice[i] = o; }
    }
    fclose(f);
    shared_load();
    choices_language();
    choices_text_kept();   /* (as read: a switch with nothing changed writes nothing) */
}


/* Writes the text so a crash can't lose the old file (fsutil: <path>.tmp, then the old one steps aside). */
static int write_file(const char* path, const char* text)
{
    /* why: Play's leaving wrote the same files again each time (launcher.env, ui-language), each a .tmp, a rename and a
     * remove on the SD card (~40 ms apiece on the console): a file that already holds exactly these bytes is left as it is */
    size_t had = 0;
    char* old = fs_read_all(path, &had);
    const size_t n = strlen(text);
    const int same = old && had == n && !memcmp(old, text, n);
    free(old);
    return same || fs_write_atomic(path, text, n);
}

/* ---------------------------------------------------------------- Customize: the heroes' colours
 * One choice per hero and region, kept in hero-colors.txt ("hero region RRGGBB" lines). */
typedef struct { uint8_t rgb[3]; uint8_t set; } HeroColorChoice;
static HeroColorChoice hero_color_choice[COLO_HERO_COLOR_HERO_COUNT][COLO_HERO_COLOR_MAX_REGIONS];
static int hero_color_hero, hero_color_region;
/* Rui and the motorcycle (never played as; herocolor.c repaints them), and their disc colours as the preview found them */
static int hero_appearance(int h) { return colo_hero_colors[h].companion || colo_hero_colors[h].vehicle; }
static HcRef hc_shown[HC_REGIONS];
static int hc_shown_hero = -1;
static int hero_preview_recolor_texture(int player, uint8_t* rgba, uint32_t w, uint32_t h, const uint8_t* rgb, const uint8_t* set);
static void hero_preview_invalidate(int source_changed);
static void hero_preview_stop(void);
static void hero_customize_reset(void);   /* (heroload.h) */
static void hc_flush(int now);

static int hero_color_game_mask(void) { return !strcmp(gm->id, "xd") ? 2 : 1; }
static int hero_color_available(int hero) { return hero >= 0 && hero < COLO_HERO_COLOR_HERO_COUNT && (colo_hero_colors[hero].games & hero_color_game_mask()); }
/* the switch.storyHero row: the hero the story is played as ("auto" = the game's own) */
static int hero_story_row(void)
{
    for (int i = 0; i < ld->nrows; i++) if (!strcmp(ld->rows[i].id, "switch.storyHero")) return i;
    return -1;
}
static int hero_story_option(int hero)
{
    const int row = hero_story_row();
    if (row < 0 || (hero >= 0 && !hero_color_available(hero))) return -1;
    return option_of(&ld->rows[row], hero < 0 ? "auto" : colo_hero_colors[hero].id);
}
static int hero_story_selected(void)
{
    const int row = hero_story_row();
    if (row < 0 || !choice) return -1;
    const char* id = ld->rows[row].opts[choice[row]].value;
    for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++)
        if (hero_color_available(h) && !strcmp(id, colo_hero_colors[h].id)) return h;
    return -1;
}
static void hero_color_select(int hero)
{
    if (!hero_color_available(hero)) return;
    if (hero_color_hero != hero) hero_preview_invalidate(1);
    hero_color_hero = hero;
    hero_color_region = 0;
}

static void hero_colors_load(void)
{
    hero_preview_invalidate(1);
    memset(hero_color_choice, 0, sizeof hero_color_choice);
    FILE* f = fopen(HERO_COLORS_FILE, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        char hero_id[32], region_id[32], hex[16];
        const int fields = sscanf(line, "%31s %31s %15s", hero_id, region_id, hex);
        if (fields != 3 || strlen(hex) != 6 ||
            strspn(hex, "0123456789abcdefABCDEF") != 6) continue;
        unsigned long value = strtoul(hex, NULL, 16);
        for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++) {
            if (!hero_color_available(h) || strcmp(hero_id, colo_hero_colors[h].id)) continue;
            for (int r = 0; r < (int)colo_hero_colors[h].nregions; r++) {
                if (strcmp(region_id, colo_hero_colors[h].regions[r].id)) continue;
                HeroColorChoice* c = &hero_color_choice[h][r];
                c->rgb[0] = (uint8_t)(value >> 16);
                c->rgb[1] = (uint8_t)(value >> 8);
                c->rgb[2] = (uint8_t)value;
                c->set = 1;
            }
        }
    }
    fclose(f);
    if (!hero_color_available(hero_color_hero)) hero_color_select(0);
    if (hero_color_region >= (int)colo_hero_colors[hero_color_hero].nregions) hero_color_region = 0;
}

static int hero_colors_save(void)
{
    static char text[8192];
    size_t n = 0;
    text[0] = 0;
    for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT && n < sizeof text; h++) {
        if (!hero_color_available(h)) continue;
        for (int r = 0; r < (int)colo_hero_colors[h].nregions && n < sizeof text; r++) {
            const HeroColorChoice* c = &hero_color_choice[h][r];
            if (c->set) n += (size_t)snprintf(text + n, sizeof text - n, "%s %s %02X%02X%02X\n",
                colo_hero_colors[h].id, colo_hero_colors[h].regions[r].id, c->rgb[0], c->rgb[1], c->rgb[2]);
        }
    }
    return write_file(HERO_COLORS_FILE, text);
}

static int hero_color_count(void)
{
    int n = 0;
    for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++) n += hero_color_available(h);
    return n;
}

/* the next hero in direction `step` that this game has, wrapping around */
static int hero_color_step(int current, int step)
{
    for (int tries = 0; tries < COLO_HERO_COLOR_HERO_COUNT; tries++) {
        current = (current + step + COLO_HERO_COLOR_HERO_COUNT) % COLO_HERO_COLOR_HERO_COUNT;
        if (hero_color_available(current)) return current;
    }
    return hero_color_hero;
}

/* the colour shown for the region: the player's, else its first seed, else its parent part's seed, else grey */
static const uint8_t* hero_color_current(void)
{
    const ColoHeroColorRegion* region = &colo_hero_colors[hero_color_hero].regions[hero_color_region];
    HeroColorChoice* c = &hero_color_choice[hero_color_hero][hero_color_region];
    if (c->set) return c->rgb;
    if (hc_shown_hero == hero_color_hero && hc_shown[hero_color_region].has) return hc_shown[hero_color_region].rgb;
    if (region->nseeds) return region->seeds[0];
    if (region->part[0]) for (size_t r = 0; r < colo_hero_colors[hero_color_hero].nregions; r++)
        if (!strcmp(region->part, colo_hero_colors[hero_color_hero].regions[r].id) &&
            colo_hero_colors[hero_color_hero].regions[r].nseeds)
            return colo_hero_colors[hero_color_hero].regions[r].seeds[0];
    static const uint8_t fallback[] = {128, 128, 128};
    return fallback;
}

/* launcher.txt: every row's value, autoBackups and the randomizer seed (made at the first save with the randomizer on, then kept) */
static int row_on(const char* id);
static char choices_kept[2][16384];   /* what each game's launcher.txt holds (read or written): written again only when changed */
static size_t choices_text(char* t, size_t cap)
{
    size_t n = snprintf(t, cap, "# The launcher's settings (its ids and values), kept by the launcher on the Switch.\nautoBackups=%s\n",
                        auto_backups ? "true" : "false");
    for (int i = 0; i < ld->nrows && n < cap; i++)
        if (ld->rows[i].kind != LK_TEXT && ld->rows[i].kind != LK_BUTTON)   /* (the seed: its own line below; a button keeps nothing) */
            n += snprintf(t + n, cap - n, "%s=%s\n", ld->rows[i].id, ld->rows[i].opts[choice[i]].value);
    if (rand_seed[0] && n < cap) n += snprintf(t + n, cap - n, "randomizerSeed=%s\n", rand_seed);
    return n;
}
static void choices_text_kept(void) { choices_text(choices_kept[(gm - gctx) & 1], sizeof choices_kept[0]); }
static void choices_save(void)
{
    static char t[16384];
    if (!rand_seed[0] && row_on("randomizer")) rand_new_seed();   /* (kept from the first Play on: a new save takes it) */
    choices_text(t, sizeof t);
    char* last = choices_kept[(gm - gctx) & 1];
    if (strcmp(last, t)) {
        if (!write_file(CHOICES, t)) colo_log("launcher: cannot write %s\n", CHOICES);
        else snprintf(last, sizeof choices_kept[0], "%s", t);
    }
    for (int i = 0; i < ld->nrows; i++)
        if (!strcmp(ld->rows[i].id, "switch.uiLanguage") && !write_file(UI_LANGUAGE_FILE, ld->rows[i].opts[choice[i]].value))
            colo_log("launcher: cannot write %s\n", UI_LANGUAGE_FILE);
    shared_save();
}

static int effective(int i);   /* (below) */
static void ui_language(void);   /* (at draw) */
static int dep_on(int i);

/* A variable of fields several rows set (COLO_DIFFICULTY): each row's line has its own fields and '*' for the others
 * (gen.js); they are put together here, 0 where no row says, and written as one line. */
typedef struct { char key[40]; int n; char f[8][24]; } Merge;
/* Folds one "KEY=a:*:c" line into its Merge (4 keys, 8 fields at most). 0 for a line without a '*': it is written as it is. */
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
/* a number that is another one once a row or the seed changed: what is worked out from them is kept until then */
static uint32_t choices_stamp(void)
{
    uint32_t h = 2166136261u ^ (uint32_t)(gm - gctx);
    for (int i = 0; i < ld->nrows; i++) h = (h ^ (uint32_t)choice[i]) * 16777619u;
    for (const char* p = rand_seed; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    return h ? h : 1;
}
static int file_there(const char* path) { struct stat st; return stat(path, &st) == 0; }

/* The later generations' file for the battle rules, the later generations' Pokémon and the Gen 6 types chosen, and
 * Colosseum's Move Relearner, as switch-port/sd-extras.js names it (its fileName): rules4.bin, pokemon4-pokemon7.bin,
 * rules4-pokemon6-fairy-relearner.bin (-fairy only below generation 6's rules, which have the types). The Move
 * Relearner's alone (relearner.bin) is the launcher's own, written here; an SD card from before the relearner's files
 * gets the generations without it. 0: none chosen; -1: chosen, but not on the SD card. */
static int generations_file(char* out, size_t n)
{
    if (!ld->generations) return 0;
    const int rules = atoi(row_value("battleRules")), relearner = row_on("moveRelearner");
    char name[64] = "";
    if (rules > 3) snprintf(name, sizeof name, "rules%d", rules);
    for (int g = 4; g <= 7; g++) {
        char id[24];
        snprintf(id, sizeof id, "generation%dPokemon", g);
        if (row_on(id)) snprintf(name + strlen(name), sizeof name - strlen(name), "%spokemon%d", name[0] ? "-" : "", g);
    }
    if (rules < 6 && row_on("fairyType")) snprintf(name + strlen(name), sizeof name - strlen(name), "%sfairy", name[0] ? "-" : "");
    const size_t gens = strlen(name);
    if (relearner) snprintf(name + gens, sizeof name - gens, "%srelearner", gens ? "-" : "");
    if (!name[0]) return 0;
    snprintf(out, n, ORRE_DIR "/generations/%s.bin", name);
    if (file_there(out)) return 1;
    if (relearner && !gens) {
        char d[300];
        snprintf(d, sizeof d, ORRE_DIR "/generations");
        mkdir(d, 0755);
        FILE* f = fopen(out, "wb");
        if (f) { int ok = fwrite(ld->relearner_bin, 1, ld->relearner_len, f) == (size_t)ld->relearner_len; if (fclose(f) || !ok) remove(out); }
        return file_there(out) ? 1 : -1;
    }
    if (relearner) {
        name[gens] = 0;
        snprintf(out, n, ORRE_DIR "/generations/%s.bin", name);
        if (file_there(out)) { colo_log("launcher: %s has no Move Relearner version (sd-extras.js makes it): played without it\n", out); return 1; }
    }
    return -1;
}
/* The packs file for Play: that one, or the same choice with the player's own Pokemon packs where the card has it (sd-extras.js:
 * rules4-packs-relearner.bin; packs.bin for no choice), as the PC loads them whenever there are any. As generations_file. */
static int packs_file(char* out, size_t n)
{
    const int r = generations_file(out, n);
    if (!ld->generations || r < 0) return r;
    const char* at = r ? strrchr(out, '/') + 1 : "";
    int len = (int)strcspn(at, ".");
    char name[64], f[300];
    if (len >= 9 && !strncmp(at + len - 9, "relearner", 9)) len -= len > 9 ? 10 : 9;
    snprintf(name, sizeof name, "%.*s%spacks", len, at, len ? "-" : "");
    for (int relearner = row_on("moveRelearner"); relearner >= 0; relearner--) {
        snprintf(f, sizeof f, ORRE_DIR "/generations/%s%s.bin", name, relearner ? "-relearner" : "");
        if (file_there(f)) { snprintf(out, n, "%s", f); return 1; }
    }
    return r;
}
/* The files whose models, pictures and cries the game takes over the packs file's (COLO_POKEMON_LOOKS, games/src/host/packsd.c:
 * the first that has a Pokemon counts), by the Pokemon models rows (src/model-sources.js resolve): the game's own Pokemon's,
 * Generation 4's Battle Revolution ones, the player's packs' and, with later Pokemon or Mega Evolutions chosen, the one
 * generations file with the 3DS models. `packs`: the packs file (packs_file), "" none. 0: none; -1: chosen, but not on the SD card. */
#define MODELS_FILE ORRE_DIR "/generations/rules7-pokemon4-pokemon6-pokemon7.bin"   /* (sd-extras.js --models) */
#define MODELS_MIN (64ll << 20)   /* (made without --models it is under 1 MB) */
static int looks_files(const char* packs, char* out, size_t n)
{
    out[0] = 0;
    if (!ld->generations) return 0;
    const char *own = row_value("ownModels"), *gen4 = row_value("gen4Models");
    struct stat st;
    const int g4 = row_on("generation4Pokemon"), later = g4 || row_on("generation6Pokemon") || row_on("generation7Pokemon");
    const int models = stat(MODELS_FILE, &st) == 0 && (long long)st.st_size >= MODELS_MIN;
    char f[300];
    size_t at = 0;
#define LOOKS_ADD(path) at += (size_t)snprintf(out + at, at < n ? n - at : 0, "%s%s", at ? ";" : "", path)
    if (!strcmp(own, "pbr") || !strcmp(own, "3ds")) {
        snprintf(f, sizeof f, ORRE_DIR "/generations/own-%s.bin", own);
        if (!file_there(f)) return -1;
        LOOKS_ADD(f);
    }
    if (g4 && strcmp(gen4, "3ds")) {
        snprintf(f, sizeof f, ORRE_DIR "/generations/gen4-pbr.bin");
        if (file_there(f)) LOOKS_ADD(f);
        else if (!strcmp(gen4, "pbr")) return -1;
    }
    if (g4 && !strcmp(gen4, "3ds") && !models) return -1;
    if (strstr(packs, "packs")) {
        snprintf(f, sizeof f, ORRE_DIR "/generations/packs-looks-pbr.bin");   /* (one based on a Generation 4 Pokemon looks as those do) */
        if (!strcmp(gen4, "3ds") || !file_there(f)) snprintf(f, sizeof f, ORRE_DIR "/generations/packs-looks.bin");
        if (file_there(f)) LOOKS_ADD(f);
    }
    if (models && strcmp(packs, MODELS_FILE) && (later || atoi(row_value("battleRules")) >= 6)) LOOKS_ADD(MODELS_FILE);
#undef LOOKS_ADD
    return at > 0;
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
static int rand_run(unsigned* options_, unsigned* gens_)
{
    unsigned options = 0, gens = 0;
    for (int i = 0; i < ld->nrand; i++)
        if (ld->rand[i].value ? !strcmp(row_value(ld->rand[i].id), ld->rand[i].value) : row_on(ld->rand[i].id)) {
            if (ld->rand[i].generation >= 4) {   /* a later one: only with its generation's Pokémon in the game */
                char f[300], id[24];
                snprintf(id, sizeof id, "generation%dPokemon", ld->rand[i].generation);
                if (row_on(id) && generations_file(f, sizeof f) == 1) gens |= ld->rand[i].bit;
            } else if (ld->rand[i].generation) gens |= ld->rand[i].bit;
            else options |= ld->rand[i].bit;
        }
    if (!(options & (unsigned)ld->rand_parts)) return 0;
    if (!gens) gens = (unsigned)ld->rand_game_gens;
    if (!rand_seed[0]) rand_new_seed();
    *options_ = options; *gens_ = gens;
    return 1;
}
static int randomizer_env(char* out, size_t n)
{
    unsigned options, gens;
    if (!rand_run(&options, &gens)) return 0;
    snprintf(out, n, "COLO_RANDOMIZER=%s:%u:%u", rand_seed, options, gens);
    return 1;
}

static void play(void);
static int this_xd(void);
/* The hero's pronouns (switch.pronouns, the PC's src/language-packs.js playEnvironment): a text pack of the English dialogue,
 * made from the disc by sd-extras.js (src/hero-pronouns.js). Only with the game in English. 0: not wanted; 1: there; -1: wanted, but not on the SD card. */
static int pronouns_folder(char* out, size_t n)
{
    const char *p = row_value("switch.pronouns"), *lang = row_value("language");
    if ((strcmp(p, "she") && strcmp(p, "they")) || (*lang && strcmp(lang, "en"))) return 0;
    snprintf(out, n, ORRE_DIR "/pronouns/%s/%s", gm->id, p);
    char f[600];
    snprintf(f, sizeof f, "%s/text.txt", out);
    return file_there(f) ? 1 : -1;
}

static int disc_in(const char* dir, char* out, size_t n);
/* XD's Shadow moves in Colosseum with their own animations (the rows xdShadowMoves and xdShadowAnimations): the pack in the game's cache
 * folder, made there once from the XD disc in its folder (model/shadowanim.c). 0: not wanted, or it can't be made (logged): the
 * game then plays its own Shadow animations. Behind Play's fade (ui/playfade.h's worker); env_save then finds it there. */
static int shadow_animations(void)
{
    if (strcmp(gm->id, "colosseum") || strcmp(row_value("xdShadowMoves"), "true") || strcmp(row_value("xdShadowAnimations"), "true")) return 0;
    const char* out = gpath("/cache/xd-shadow-animations.bin");
    if (shadowanim_there(out)) return 1;
    char iso[512], why[200] = "no XD disc in the pokemon-xd folder";
    const u64 t0 = armGetSystemTick();
    mkdir(gpath("/cache"), 0755);
    const int ok = disc_in(ORRE_DIR "/pokemon-xd", iso, sizeof iso) && shadowanim_make(iso, out, why, sizeof why);
    colo_log("launcher: XD's Shadow animations %s in %llu ms%s%s\n", ok ? "made" : "not made", (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000), ok ? "" : ": ", ok ? "" : why);
    return ok;
}

/* ---------------------------------------------------------------- launcher.env: the game's variables */
/* what the game reads: as the launcher starts it */
static int hero_paint_make(const char* path);
static int hero_paint_for_play(const char* path);   /* (ui/playfade.h: Play's worker's, or kept: ui/heropaintkeep.h) */
/* Order: each row's env lines in env_order, merged keys, then the fixed paths (prompts, packs, models).
 * Every append checks n < sizeof t, so a too long list is cut, not overrun. The game reads settings.txt after this file: a line there wins. */
/* Customize's own characters (importpage.h, included further down) */
static int imp_open_;
static char imp_selected_[64];
static size_t imp_env(char* out, size_t n);
static void imp_selected_load(void);
static void imp_select(const char* folder);
static void imp_close(void);
static void imp_draw(void);
/* the Story editor's run of the save (storypage.h): the file the game writes, and what it was written under */
static void story_teams_key(char out[17]);
static void imp_activate(int kind, int arg, int dir);
static int imp_play_pending(void);
static void env_save(void)
{
    static char t[16384];
    size_t n = snprintf(t, sizeof t, "# Written by the launcher at each Play, from launcher.txt: the game's variables, as the launcher sets them on a PC.\n"
                                     "# (settings.txt is read after this file: a line there wins.)\n");
    Merge merged[4];
    int nmerged = 0;
    for (int k = 0; k < ld->nrows && n < sizeof t; k++) {
        int i = ld->env_order[k];
        const char* own = own_env(i);   /* the game's in-game value beats the shared one and the Switch's tuning */
        const char* e = own ? own : ld->rows[i].opts[effective(i)].env;
        char rz[600];
        if (!strcmp(e, "COLO_RANDOMIZER=@RANDOMIZER@")) e = randomizer_env(rz, sizeof rz) ? rz : "";
        else if (!strcmp(e, "COLO_LANGUAGE=@LANGUAGE@")) {
            char d[512];
            if (language_folder(d, sizeof d) == 1) { snprintf(rz, sizeof rz, "COLO_LANGUAGE=%s", d); e = rz; } else e = "";
        }
        if (ld->rows[i].launcher_only || !*e || (!own && !dep_on(i))) continue;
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
    {
        char d[512];
        if (pronouns_folder(d, sizeof d) == 1 && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_LANGUAGE=%s\n", d);
    }
    if (prompts_ready && n < sizeof t) n += snprintf(t + n, sizeof t - n, "SMS_BUTTON_PROMPT_DIR=%s\n", PROMPTS);   /* (prompts_make) */
    {   /* a trade's arrivals waiting for this game (the Pokémon page's trade): the game shows them, with their trade evolution (patch 107) */
        struct stat st;
        if (stat(gpath("/arrivals.txt"), &st) == 0 && st.st_size > 0 && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_ARRIVALS=%s\n", gpath("/arrivals.txt"));
        if (!this_xd() && n < sizeof t && stat(ORRE_DIR "/ecards", &st) == 0) n += snprintf(t + n, sizeof t - n, "COLO_ECARD=%s\nCOLO_ECARD_NEXT=%s\n", ORRE_DIR "/ecards", ORRE_DIR "/ecard-next.txt");   /* (host/ecard.c: the cards the player put there) */
    }
    {   /* the later generations' file (the battle rules', later generations' Pokémon and Gen 6 types rows) */
        char g[300];
        char looks[1200];
        if (packs_file(g, sizeof g) != 1) g[0] = 0;
        if (looks_files(g, looks, sizeof looks) == 1 && n < sizeof t) {
            /* (no generation chosen: the first of them is the packs file itself, as main.js prepareOwnModels makes one) */
            const char* rest = g[0] ? looks : looks + strcspn(looks, ";");
            if (*rest == ';') rest++;
            if (!g[0]) snprintf(g, sizeof g, "%.*s", (int)strcspn(looks, ";"), looks);
            if (*rest) n += snprintf(t + n, sizeof t - n, "COLO_POKEMON_LOOKS=%s\n", rest);
        }
        if (g[0] && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_POKEMON_PACKS=%s\n", g);
        /* the 3DS games' Mega Evolution effect, put beside them with the 3DS models (sd-extras.js --models); main.js
         * passes it on every play */
        snprintf(g, sizeof g, ORRE_DIR "/generations/mega-evolution.bin");
        if (file_there(g) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_MEGA_EFFECT=%s\n", g);
        /* the following Pokémon's walks and the bag's item pictures, both games' too (sd-extras.js): without them it plays its idle, and
         * the bag has none ("0": none looked for, as main.js) */
        snprintf(g, sizeof g, ORRE_DIR "/generations/pokemon-walks.bin");
        if (file_there(g) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_POKEMON_WALKS=%s\n", g);
        snprintf(g, sizeof g, ORRE_DIR "/generations/item-pictures.bin");
        if (n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_ITEM_SPRITES=%s\n", file_there(g) ? g : "0");
    }
    {   /* the Story editor's version played (the Story editor page), compiled for these settings as main.js
         * prepareStoryEdits does. */
        char s[300];
        snprintf(s, sizeof s, "%s/story-edits.txt", DIR_);
        if (story_for_play() && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_STORY_EDITS=%s\n", s);
    }
    {   /* what the game writes back: the randomized run's spoiler list (ui/randpage.h), and the trainers' teams as it battles
         * them (the Story editor's Your run) */
        char key[17];
        story_teams_key(key);
        mkdir(gpath("/cache"), 0755);
        if (n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_RANDOMIZER_LOG=%s\nCOLO_STORY_TEAMS=%s\nCOLO_STORY_TEAMS_KEY=%s\n",
                                        gpath("/randomizer-spoiler.txt"), gpath("/cache/story-teams.txt"), key);
    }
    {   /* XD's heroes' field models (choosing the hero, Play the story as), as the launcher on a PC makes them from the
         * disc (src/hero-field-worker.js): switch-port/sd-extras.js --xd puts them in hero-field/. Without them XD plays
         * as Michael and asks nothing (host/xd/player.c). */
        char h[300];
        snprintf(h, sizeof h, "%s/hero-field", DIR_);
        char made[320];
        snprintf(made, sizeof made, "%s/made.json", h);
        if (!strcmp(gm->id, "xd") && file_there(made) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_HERO_FIELD=%s\n", h);
    }
    {   /* Colosseum's: the Game Boy Advance heroes' battle models with Wes's Snag Machine motions (the same worker, sd-extras.js) */
        char h[300], made[320];
        snprintf(h, sizeof h, "%s/hero-snag", DIR_);
        snprintf(made, sizeof made, "%s/made.json", h);
        if (!strcmp(gm->id, "colosseum") && file_there(made) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_HERO_SNAG=%s\n", h);
    }
    if (shadow_animations() && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_XD_SHADOW_ANIMATIONS=%s\n", gpath("/cache/xd-shadow-animations.bin"));
    if (file_there(gpath("/cache/miror-icon.rgba")) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_MIROR_ICON=%s\n", gpath("/cache/miror-icon.rgba"));   /* (ui/mirorface.h) */
    {   /* the world map's ride with the hero played on it (main.js makeVehicles, src/hero-vehicle-worker.js):
         * switch-port/sd-extras.js puts them in hero-vehicles/. Without them the hero rides as Wes or Michael. */
        char h[300], made[320];
        snprintf(h, sizeof h, "%s/hero-vehicles", DIR_);
        snprintf(made, sizeof made, "%s/made.json", h);
        if (file_there(made) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_HERO_VEHICLES=%s\n", h);
    }
    {   /* the player's own music in place of some of its songs (the Jukebox page; soundtrack.h) */
        StFile* f;
        if (st_list(gpath("/music"), &f) > 0 && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_SOUNDTRACK=%s\n", gpath("/music"));
        free(f);
    }
    {   /* the Customize colours: the story's textures repainted here, which the game puts in the disc's place
         * (games/port-patches/83-host-switch-hero-paint.patch) */
        char paint[320];
        snprintf(paint, sizeof paint, "%s", gpath("/cache/hero-paint.bin"));
        if (hero_paint_for_play(paint) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_HERO_PAINT=%s\n", paint);
    }
    if (n < sizeof t) n += imp_env(t + n, sizeof t - n);   /* an imported character (importpage.h): after the story hero row's line */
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
static const char* rz_row_value(void);   /* (ui/randpage.h: Your save) */
/* the value a row shows: its option's, the seed for Seed (- before there is one), nothing for a button (New seed) */
static const char* row_shown(int i)
{
    const LRow* r = &ld->rows[i];
    if (r->kind == LK_TEXT) return !strcmp(r->id, "randomizer-apply") ? rz_row_value() : rand_seed[0] ? rand_seed : "-";
    if (r->kind == LK_BUTTON) return "";
    return r->opts[effective(i)].label;
}
/* a row that only matters with another one on (Exp All's share, the difficulty's Higher than): on as the launcher has it
 * enabled, greyed out and not written otherwise */
static int dep_on(int i) { const LRow* r = &ld->rows[i]; return r->dep < 0 || ((r->dep_mask >> effective(r->dep)) & 1); }

/* ---------------------------------------------------------------- files */
/* copies through a static 64 KiB buffer (UI thread only); 0 on any short read or write */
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

/* deletes a folder with everything in it, or a plain file; errors are ignored */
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

/* lowercase hex SHA-256 as manifest.json stores it (static buffer: UI thread only) */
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
/* the strip: PCELLS icons, each PCELL x PCELL pixels, side by side (the game cuts them by this size) */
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
/* a stroke of width w with round ends (a capsule round the segment) */
static void pline(float ax, float ay, float bx, float by, float w, unsigned c)
{
    Seg s = {ax, ay, bx, by, w / 2};
    prim(in_seg, &s, fminf(ax, bx) - w, fminf(ay, by) - w, fmaxf(ax, bx) + w, fmaxf(ay, by) + w, c, 1);
}
typedef struct { float x[24], y[24]; int n; } Poly;   /* convex */
/* inside a convex polygon: the point is on one side of every edge (the cross products don't differ in sign) */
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
/* the icons' outline and neutral body colours, as prompts.js draws them */
#define STROKE 0x0b0d10
#define GREY 0x3a4049
/* One icon at x by kind: 1 face button, 2 shoulder, 3 trigger, 4 pill, 5 stick, 6 d-pad, else an unbound GameCube letter.
 * The sizes (64 px cell, 3 px outline, radius 25.5 inside 28.5) are prompts.js drawIcon's. */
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
/* An RGBA8 PNG from premultiplied floats: one zlib stream, filter 0, chunks written by hand (no libpng). Un-premultiplies per pixel. */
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

/* The heroes' story textures (hero-story.js STORY_MODELS) in the chosen colours, written to `path` for the game: "COLOPNT1",
 * then for each repainted one its hash (u64, the game's name for the disc's texture), width and height (u32) and RGBA
 * pixels. How many; none: no file. Rui and the motorcycle are sorted as the PC does it, over each model's textures. */
static int hero_paint_make(const char* path)
{
    enum { MAX_TEX = 256, MAX_DONE = 1024 };
    char why[200] = "", tmp[340];
    int any = 0, count = 0, ndone = 0;
    for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++)
        for (int r = 0; hero_color_available(h) && r < (int)colo_hero_colors[h].nregions; r++) any |= hero_color_choice[h][r].set;
    remove(path);
    if (!any || disc_problem || !disc[0]) return 0;
    const u64 t0 = armGetSystemTick();
    DexDisc* d = dexdisc_open(disc, why, sizeof why);
    if (!d) { colo_log("launcher: hero colors: %s\n", why); return 0; }
    mkdir(gpath("/cache"), 0755);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "wb");
    int ok = f && fwrite("COLOPNT1", 1, 8, f) == 8;
    static uint64_t done[MAX_DONE];
    static DexTexture tex[MAX_TEX];
    static HcTexture sorted[MAX_TEX];
    const int g = !strcmp(gm->id, "xd");
    for (int h = 0; ok && h < COLO_HERO_COLOR_HERO_COUNT; h++) {
        uint8_t rgb[COLO_HERO_COLOR_MAX_REGIONS * 3] = {0}, set[COLO_HERO_COLOR_MAX_REGIONS] = {0};
        int chosen = 0;
        for (int r = 0; hero_color_available(h) && r < (int)colo_hero_colors[h].nregions; r++) {
            set[r] = hero_color_choice[h][r].set;
            chosen |= set[r];
            memcpy(rgb + r * 3, hero_color_choice[h][r].rgb, 3);
        }
        uint64_t before[32];   /* each model's textures, as one number: another with the same ones repaints nothing new */
        int nbefore = 0;
        for (size_t s = 0; chosen && ok && s < colo_hero_colors[h].nstory[g]; s++) {
            const ColoHeroStoryModel* m = &colo_hero_colors[h].story[g][s];
            size_t size = 0;
            unsigned char* pkx = dexdisc_model_pkx(d, m->file, m->entry, m->has_entry, &size, why, sizeof why);
            const int nt = pkx ? dexhsd_textures(pkx, size, tex, MAX_TEX) : -1;
            if (nt < 0) colo_log("launcher: hero colors: %s's %s: %s\n", colo_hero_colors[h].id, m->file, pkx ? "its model can't be read" : why);
            free(pkx);
            int n = 0, pick[MAX_TEX];
            for (int i = 0; i < (m->indices ? (int)m->nindices : nt); i++) {   /* (indices: a scene's model, this hero's images) */
                const int at = m->indices ? m->indices[i] : i;
                if (at >= nt || n >= MAX_TEX) continue;
                pick[n] = at;
                sorted[n++] = (HcTexture){ .w = tex[at].w, .h = tex[at].h, .rgba = tex[at].rgba };
            }
            uint64_t set_of = (uint64_t)n;
            for (int k = 0; k < n; k++) set_of = set_of * 0x100000001b3ull ^ tex[pick[k]].hash;
            for (int i = 0; i < nbefore; i++) if (before[i] == set_of) { n = 0; break; }
            if (n && nbefore < 32) before[nbefore++] = set_of;
            HcRef refs[HC_REGIONS];
            const int exact = hero_appearance(h);
            if (exact && n && !hc_prepare(h, sorted, n, refs)) { colo_log("launcher: hero colors: out of memory for %s\n", colo_hero_colors[h].id); n = 0; }
            for (int k = 0; ok && k < n; k++) {
                const DexTexture* t = &tex[pick[k]];
                const size_t bytes = (size_t)t->w * t->h * 4;
                int known = !t->hash;
                for (int i = 0; i < ndone && !known; i++) known = done[i] == t->hash;
                if (known) continue;
                uint8_t* out = malloc(bytes);
                if (!out) { ok = 0; break; }
                memcpy(out, t->rgba, bytes);
                if (exact) hc_recolor(h, &sorted[k], refs, rgb, set, out);
                else hero_preview_recolor_texture(h, out, (uint32_t)t->w, (uint32_t)t->h, rgb, set);
                if (memcmp(out, t->rgba, bytes)) {   /* (one the colours leave as it is stays the disc's) */
                    const uint32_t dim[2] = {(uint32_t)t->w, (uint32_t)t->h};
                    ok = fwrite(&t->hash, 8, 1, f) == 1 && fwrite(dim, 4, 2, f) == 2 && fwrite(out, 1, bytes, f) == bytes;
                    if (ndone < MAX_DONE) done[ndone++] = t->hash;
                    count++;
                }
                free(out);
            }
            if (exact) hc_free(sorted, n);
            for (int i = 0; i < nt; i++) free(tex[i].rgba);
        }
    }
    dexdisc_close(d);
    if (f && fclose(f)) ok = 0;
    if (!ok || !count || !fs_replace(tmp, path)) {
        if (!ok || count) colo_log("launcher: hero colors: can't write %s\n", path);
        remove(tmp);
        return 0;
    }
    colo_log("launcher: hero colors: %d textures repainted in %llu ms\n", count, (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
    return count;
}
static char disc_why[256];

/* the first .iso or .gcm in a game's folder */
static int disc_in(const char* dir, char* out, size_t n)
{
    DIR* d = opendir(dir);
    out[0] = 0;
    if (d) {
        struct dirent* e;
        while ((e = readdir(d))) {
            const char* x = strrchr(e->d_name, '.');
            if (x && (!strcasecmp(x, ".iso") || !strcasecmp(x, ".gcm"))) { snprintf(out, n, "%s/%s", dir, e->d_name); break; }
        }
        closedir(d);
    }
    return out[0] != 0;
}

#include "discheck.h"   /* is the disc the original release (disc-check.js) */
/* The disc's checked files that aren't the retail disc's ("main.dol, common.fsys"), "" for an original or unread one. Read once
 * for each disc file (its size and time), then from cache/disc-check.txt: "<size> <time> <told 0/1> <files>". disc_notice_due:
 * not told yet (main.js discNotice: said once, logged on each run); playing isn't refused. */
static char disc_changed[96];
static int disc_notice_due;
static void disc_notice_write(long long size, long long mtime, int told)
{
    char t[200];
    mkdir(gpath("/cache"), 0755);
    snprintf(t, sizeof t, "%lld %lld %d %s\n", size, mtime, told, disc_changed);
    write_file(gpath("/cache/disc-check.txt"), t);
}
/* Fills disc_changed from the cache, or by reading the disc once (dchk_changed). Only sets disc_notice_due: it never stops Play. */
static void disc_check_original(void)
{
    struct stat st;
    disc_changed[0] = 0; disc_notice_due = 0;
    if (!disc[0] || stat(disc, &st)) return;
    long long size = 0, mtime = 0; int told = 0, known = 0;
    char line[200] = "";
    FILE* f = fopen(gpath("/cache/disc-check.txt"), "r");
    if (f) { if (fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; char c[96] = ""; known = sscanf(line, "%lld %lld %d %95[^\n]", &size, &mtime, &told, c) >= 3 && size == st.st_size && mtime == st.st_mtime; if (known) snprintf(disc_changed, sizeof disc_changed, "%s", c); } fclose(f); }
    if (!known) {
        told = 0;
        if (dchk_changed(disc, !strcmp(gm->id, "xd"), disc_changed, sizeof disc_changed) < 0) { disc_changed[0] = 0; colo_log("launcher: couldn't check whether the %s disc is the original\n", gm->name); return; }
        disc_notice_write(st.st_size, st.st_mtime, 0);
    }
    if (!disc_changed[0]) return;
    colo_log("launcher: your %s disc (%s) isn't the original: its %s aren't the retail disc's. It looks modified, as a fan hack is.\n", gm->name, disc, disc_changed);
    disc_notice_due = !told;
}
static void disc_notice_told(void)   /* said now: not again for this disc */
{
    struct stat st;
    disc_notice_due = 0;
    if (disc[0] && !stat(disc, &st)) disc_notice_write(st.st_size, st.st_mtime, 1);
}

/* Sets disc_problem (shown on Play, Play refuses) for a missing, short, compressed, other-game or other-revision disc:
 * the header holds the game id in bytes 0-5 and the revision in byte 7. */
static void check_disc(void)
{
    disc_in(DIR_, disc, sizeof disc);
    if (!disc[0]) {
        snprintf(disc_why, sizeof disc_why, TRF("Put a copy of your own North American %s disc (%s) as an ISO or GCM file in %s/."), gm->name, gm->disc_id, gm->dir);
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
        snprintf(disc_why, sizeof disc_why, TRF("This is %.6s, not %s (%s)."), (const char*)h, gm->name, gm->disc_id);
        disc_problem = disc_why;
    } else if (h[7]) {
        snprintf(disc_why, sizeof disc_why, TRF("This is revision %d of %s; the game needs the original release (%s, revision 0)."), h[7], gm->name, gm->disc_id);
        disc_problem = disc_why;
    } else disc_check_original();
}

#include "bgload.h"   /* the pages' data read on a thread of its own as the launcher starts */

/* ---------------------------------------------------------------- save backups (the launcher's saves.js) */
typedef struct { char id[64]; char reason[40]; char created[32]; int count; } Backup;
static Backup backups[64];
/* b into a list of the 64 newest (their ids are their times): the folder can hold more, in any order */
static void bk_add(Backup* list, int* n, const Backup* b)
{
    if (*n < 64) { list[(*n)++] = *b; return; }
    int old = 0;
    for (int i = 1; i < 64; i++) if (strcmp(list[i].id, list[old].id) < 0) old = i;
    if (strcmp(b->id, list[old].id) > 0) list[old] = *b;
}
static int nbackups, backup_pick;
static int save_files, save_bytes;

static int is_card_file(const char* n)
{
    size_t l = strlen(n);
    /* (saves.js isCardFile: the card's files, the packs' rows its saves rely on, and the PC boxes beside the save) */
    return !strcmp(n, "index.txt") || !strcmp(n, "pokemon-packs.json") || (l > 4 && !strcmp(n + l - 4, ".dat")) || (l > 5 && !strcmp(n + l - 5, ".stat"))
        || (l > 6 && !strcmp(n + l - 6, ".boxes")) || (l > 7 && !strcmp(n + l - 7, ".boxes2"));
}

/* A small reader for "key": "value" in a manifest (ours or the PC launcher's, the same fixed layout): out is empty when absent. */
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

/* why: each visit of the Saves tab read every backup's manifest again: ~146 folders on the console's SD, 212-220 ms of one
 * frame, 464 once (HW log 2026-12-22). A backup's folder is written once and never changed (saves.js: a new backup is a
 * new folder, a deletion removes it), so a manifest read once is known by its path for the rest of the run; the folder
 * is still listed every time, so new and deleted backups show as before. A manifest not there yet is not kept. */
static char bk_listed[320], sl_listed[320];   /* (enter_saves: the game the lists were made for) */
static unsigned pk_opens;          /* (pokepage.h pk_open: each card opened to be written) */
static unsigned sl_opens = ~0u;    /* (pk_opens when the saves were listed) */
#define BK_KNOWN 1024
static struct { char path[200]; Backup b; } bk_cache[BK_KNOWN];
static int bk_n;
/* (bgload.h's thread fills it as well: under bk_mu; 1 with *out the manifest's backup, its count -1 when not one) */
static int bk_known(const char* path, Backup* out)
{
    pthread_mutex_lock(&bk_mu);
    int found = 0;
    for (int i = 0; i < bk_n && !found; i++) if (!strcmp(bk_cache[i].path, path)) { *out = bk_cache[i].b; found = 1; }
    pthread_mutex_unlock(&bk_mu);
    return found;
}
static void bk_keep(const char* path, const Backup* b)
{
    pthread_mutex_lock(&bk_mu);
    int there = 0;
    for (int i = 0; i < bk_n && !there; i++) there = !strcmp(bk_cache[i].path, path);
    if (!there && bk_n < BK_KNOWN && strlen(path) < sizeof bk_cache[0].path) {   /* (full: read each time, as before) */
        snprintf(bk_cache[bk_n].path, sizeof bk_cache[0].path, "%s", path);
        bk_cache[bk_n++].b = *b;
    }
    pthread_mutex_unlock(&bk_mu);
}
/* a backup's manifest read (0: none there yet); j: a buffer of jn bytes */
static int bk_parse(const char* path, const char* id, Backup* got, char* j, size_t jn)
{
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(j, 1, jn - 1, f); j[n] = 0;
    fclose(f);
    memset(got, 0, sizeof *got);
    got->count = -1;   /* (not ours, or another version: kept as such, left out) */
    if (strstr(j, "\"version\": 1")) {
        snprintf(got->id, sizeof got->id, "%s", id);
        json_str(j, "reason", got->reason, sizeof got->reason);
        json_str(j, "createdAt", got->created, sizeof got->created);
        got->count = 0;
        for (const char* q = j; (q = strstr(q, "\"hash\"")); q++) got->count++;
    }
    return 1;
}
/* bgload.h's thread: a game's backups' manifests into bk_cache ahead of the Saves tab */
static void bk_read_dir(const char* dir, const int* quit)
{
    static char j[64 << 10];   /* (the thread's own: list_backups has its own) */
    DIR* d = dir[0] ? opendir(dir) : NULL;
    char p[512];
    for (struct dirent* e; d && (e = readdir(d)) && !__atomic_load_n(quit, __ATOMIC_ACQUIRE);) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s/manifest.json", dir, e->d_name);
        Backup b, got;
        if (bk_known(p, &b)) continue;
        if (bk_parse(p, e->d_name, &got, j, sizeof j)) bk_keep(p, &got);
    }
    if (d) closedir(d);
}

/* why: the Saves tab's first visit of a game listed its backups (readdir of ~146 folders) and counted the card's files
 * on the UI thread, 51-60 ms in Colosseum (HW log 2026-12-23, run5), and each slot's party line decoded the save (SHA-1,
 * 52-65 ms). bgload.h's thread makes both games' lists ahead (bl_lists): list_backups takes them when no backup was made
 * and no card written since the thread began (bk_writes, card_changes), and slot_info takes a save's party levels by
 * the save's path, size and time (lv_known). Otherwise each is made here as before. */
static unsigned bk_writes;      /* (backup_dir: each backup made) */
static unsigned bk_listed_w;    /* (bk_writes when the backups were listed: enter_saves lists again after a backup) */
static unsigned card_changes;   /* (defined below, with restore_backup) */
static struct { Backup b[64]; int n, files, bytes, done, taken; unsigned w0, c0; char backups[320], saves[460]; } bl_list[2];
#define LV_KNOWN 200
static struct { char path[420]; long long size, mtime; int party, lo, hi; } lv_cache[LV_KNOWN];
static int lv_n;
static pthread_mutex_t lv_mu = PTHREAD_MUTEX_INITIALIZER;
static int lv_known(const char* path, long long size, long long mtime, int* party, int* lo, int* hi)
{
    int found = 0;
    pthread_mutex_lock(&lv_mu);
    for (int i = 0; i < lv_n && !found; i++)
        if (lv_cache[i].size == size && lv_cache[i].mtime == mtime && !strcmp(lv_cache[i].path, path)) { *party = lv_cache[i].party; *lo = lv_cache[i].lo; *hi = lv_cache[i].hi; found = 1; }
    pthread_mutex_unlock(&lv_mu);
    return found;
}
static void lv_keep(const char* path, long long size, long long mtime, int party, int lo, int hi)
{
    pthread_mutex_lock(&lv_mu);
    int at = -1;
    for (int i = 0; i < lv_n && at < 0; i++) if (!strcmp(lv_cache[i].path, path)) at = i;   /* (the save written since: its new line) */
    if (at < 0 && lv_n < LV_KNOWN && strlen(path) < sizeof lv_cache[0].path) at = lv_n++;
    if (at >= 0) {
        snprintf(lv_cache[at].path, sizeof lv_cache[0].path, "%s", path);
        lv_cache[at].size = size; lv_cache[at].mtime = mtime; lv_cache[at].party = party; lv_cache[at].lo = lo; lv_cache[at].hi = hi;
    }
    pthread_mutex_unlock(&lv_mu);
}
/* bgload.h's thread: game gi's backups listed as list_backups lists them, its card's files counted as cards_count, and
 * the party levels of its card folders' saves (the first 16, as slots_list) */
static void bl_lists(int gi, const char* backups_dir, const char* save, int xd, const int* quit)
{
    if (gi < 0 || gi > 1) return;
    typeof(bl_list[0])* L = &bl_list[gi];
    L->w0 = __atomic_load_n(&bk_writes, __ATOMIC_ACQUIRE); L->c0 = __atomic_load_n(&card_changes, __ATOMIC_ACQUIRE);
    snprintf(L->backups, sizeof L->backups, "%s", backups_dir);
    snprintf(L->saves, sizeof L->saves, "%s", save);
    char* cut = strrchr(L->saves, '/');
    if (cut) *cut = 0;   /* (the card in use: SAVES) */
    L->n = L->files = L->bytes = 0;
    char p[512];
    DIR* d = opendir(backups_dir);
    for (struct dirent* e; d && (e = readdir(d)) && !__atomic_load_n(quit, __ATOMIC_ACQUIRE);) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s/manifest.json", backups_dir, e->d_name);
        Backup got;
        if (bk_known(p, &got)) { if (got.count >= 0) bk_add(L->b, &L->n, &got); }
    }
    if (d) closedir(d);
    for (int i = 1; i < L->n; i++)   /* newest first */
        for (int k = i; k > 0 && strcmp(L->b[k - 1].id, L->b[k].id) < 0; k--) { Backup t = L->b[k]; L->b[k] = L->b[k - 1]; L->b[k - 1] = t; }
    if ((d = opendir(L->saves))) {
        for (struct dirent* e; (e = readdir(d));) {
            if (!is_card_file(e->d_name)) continue;
            snprintf(p, sizeof p, "%s/%s", L->saves, e->d_name);
            struct stat st;
            if (!stat(p, &st)) { L->files++; L->bytes += st.st_size; }
        }
        closedir(d);
    }
    if (!__atomic_load_n(quit, __ATOMIC_ACQUIRE)) bl_set(&L->done);
    /* the saves' party lines */
    char cards[460];
    snprintf(cards, sizeof cards, "%s", L->saves);
    if ((cut = strrchr(cards, '/'))) *cut = 0;
    const char* file = xd ? "PokemonXD.dat" : "pokemon_colosseum.dat";
    int made = 0;
    d = opendir(cards);
    for (struct dirent* e; d && (e = readdir(d)) && made < 16 && !__atomic_load_n(quit, __ATOMIC_ACQUIRE);) {
        int n = 0, end = 0;
        if (strcmp(e->d_name, "card-a") && (sscanf(e->d_name, "card-a-%d%n", &n, &end) != 1 || e->d_name[end] || n < 2 || n > 99)) continue;
        snprintf(p, sizeof p, "%s/%s/%s", cards, e->d_name, file);
        struct stat st;
        int party, lo = 0, hi = 0;
        if (stat(p, &st) || st.st_size <= 0 || st.st_size % 8192) continue;
        made++;
        if (lv_known(p, (long long)st.st_size, (long long)st.st_mtime, &party, &lo, &hi)) continue;
        party = tb_party_levels(p, xd, &lo, &hi);
        lv_keep(p, (long long)st.st_size, (long long)st.st_mtime, party, lo, hi);
    }
    if (d) closedir(d);
}
/* list_backups: the thread's list of this game when nothing was written since it was made (1: backups and counts set) */
static int bl_take_lists(void)
{
    for (int gi = 0; gi < 2; gi++) {
        typeof(bl_list[0])* L = &bl_list[gi];
        if (!bl_done(&L->done) || L->taken || strcmp(L->backups, BACKUPS)) continue;
        L->taken = 1;   /* (once: later lists are made here, after writes) */
        if (L->w0 != bk_writes || L->c0 != card_changes || strcmp(L->saves, SAVES)) return 0;
        memcpy(backups, L->b, sizeof backups);
        nbackups = L->n; save_files = L->files; save_bytes = L->bytes;
        return 1;
    }
    return 0;
}

/* The manifests in BACKUPS (newest first, 64 at most) and the card's file count and size for the Saves tab. */
static void cards_count(void);
static void list_backups(void)
{
    if (bl_take_lists()) {
        if (backup_pick >= nbackups) backup_pick = 0;
        snprintf(bk_listed, sizeof bk_listed, "%s", BACKUPS); bk_listed_w = bk_writes;
        return;
    }
    nbackups = 0;
    DIR* d = opendir(BACKUPS);
    if (d) {
        struct dirent* e;
        char p[512];
        static char j[64 << 10];
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            snprintf(p, sizeof p, "%s/%s/manifest.json", BACKUPS, e->d_name);
            Backup got;
            if (bk_known(p, &got)) { if (got.count >= 0) bk_add(backups, &nbackups, &got); continue; }
            if (!bk_parse(p, e->d_name, &got, j, sizeof j)) continue;   /* (none yet, or one being written: read again next time) */
            bk_keep(p, &got);
            if (got.count >= 0) bk_add(backups, &nbackups, &got);
        }
        closedir(d);
    }
    for (int i = 1; i < nbackups; i++)   /* newest first */
        for (int k = i; k > 0 && strcmp(backups[k - 1].id, backups[k].id) < 0; k--) { Backup t = backups[k]; backups[k] = backups[k - 1]; backups[k - 1] = t; }
    if (backup_pick >= nbackups) backup_pick = 0;
    cards_count();
    snprintf(bk_listed, sizeof bk_listed, "%s", BACKUPS); bk_listed_w = bk_writes;
}
/* the card's file count and size (the menus say whether there is a save to back up) */
static void cards_count(void)
{
    DIR* d;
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

/* a card folder's files copied, 0 when there are none, -1 on an error */
/* why: Play's backup took 2098 ms on the console for 16 files (2026-12-22), every Play, mostly the same bytes again (the
 * other card slots, a save not played since): writing 4 folders, 16 files and 4 manifests on the SD card. A card
 * folder whose files are, by SHA-256, exactly those of its last "before-play" backup (that backup's manifest still on the
 * card) is not copied again: that backup already holds those bytes, verified when it was made. Its index:
 * BACKUPS/.last-<FNV-1a of the folder>, the backup's id then "name hash" per file. Any other reason (before-restore)
 * always copies. */
static void backup_last_path(const char* src, char* out, size_t n)
{
    uint32_t h = 2166136261u;
    for (const char* c = src; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
    snprintf(out, n, "%s/.last-%08x", BACKUPS, (unsigned)h);
}
static int backup_names_cmp(const void* a, const void* b) { return strcmp(a, b); }
/* the id of the last backup when the files (sorted names, their hashes) are the same as then, else NULL */
static const char* backup_unchanged(const char* src, char names[][128], char hashes[][65], int n)
{
    static __thread char id[96];
    char p[512], l[256];
    backup_last_path(src, p, sizeof p);
    FILE* f = fopen(p, "r");
    if (!f) return NULL;
    int same = fgets(l, sizeof l, f) != NULL, k = 0;
    if (same) { l[strcspn(l, "\r\n")] = 0; snprintf(id, sizeof id, "%s", l); }
    while (same && fgets(l, sizeof l, f)) {
        char name[128], hash[65];
        if (sscanf(l, "%127s %64s", name, hash) != 2) continue;
        same = k < n && !strcmp(name, names[k]) && !strcmp(hash, hashes[k]);
        k++;
    }
    fclose(f);
    if (!same || k != n || !id[0] || strchr(id, '/')) return NULL;
    struct stat st;
    snprintf(p, sizeof p, "%s/%s/manifest.json", BACKUPS, id);
    return stat(p, &st) == 0 ? id : NULL;
}
static void backup_last_write(const char* src, const char* id, char names[][128], char hashes[][65], int n)
{
    char p[512], t[560];
    backup_last_path(src, p, sizeof p);
    snprintf(t, sizeof t, "%s.tmp", p);
    FILE* f = fopen(t, "w");
    if (!f) return;
    int ok = fprintf(f, "%s\n", id) > 0;
    for (int i = 0; ok && i < n; i++) ok = fprintf(f, "%s %s\n", names[i], hashes[i]) > 0;
    if (fclose(f) || !ok || !fs_replace(t, p)) remove(t);
}

static int backup_dir(const char* src, const char* reason)
{
    __atomic_add_fetch(&bk_writes, 1, __ATOMIC_RELEASE);   /* (bl_take_lists: the thread's list is older now) */
    char names[64][128]; int n = 0;
    DIR* d = opendir(src);
    if (!d) return 0;
    struct dirent* e;
    while ((e = readdir(d)) && n < 64) if (is_card_file(e->d_name)) snprintf(names[n++], sizeof names[0], "%s", e->d_name);
    closedir(d);
    if (!n) return 0;
    qsort(names, (size_t)n, sizeof names[0], backup_names_cmp);   /* (one order for the index's comparison) */
    static __thread char hashes[64][65];   /* (each file's, read once: the copy is checked against it) */
    for (int i = 0; i < n; i++) {
        char p[512];
        snprintf(p, sizeof p, "%s/%s", src, names[i]);
        if (!sha256_file(p, hashes[i])) return -1;
    }
    const int play = !strcmp(reason, "before-play");
    const char* last = play ? backup_unchanged(src, names, hashes, n) : NULL;
    if (last) { colo_log("launcher: %s unchanged since backup %s: not copied again\n", src, last); return n; }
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
    size_t m = snprintf(man, sizeof man, "{\n  \"version\": 1,\n  \"reason\": \"%s\",\n  \"createdAt\": \"%s\",\n  \"source\": \"%s\",\n  \"files\": [", reason, created, src);
    for (int i = 0; i < n; i++) {
        snprintf(p, sizeof p, "%s/%s", src, names[i]);
        snprintf(q, sizeof q, "%s/files/%s", dir, names[i]);
        char h2[65];
        snprintf(hash, sizeof hash, "%s", hashes[i]);
        if (!copy_file(p, q) || !sha256_file(q, h2) || strcmp(hash, h2)) { remove_tree(dir); return -1; }
        m += snprintf(man + m, sizeof man - m, "%s\n    {\n      \"name\": \"%s\",\n      \"hash\": \"%s\"\n    }", i ? "," : "", names[i], hash);
    }
    snprintf(man + m, sizeof man - m, "\n  ]\n}");
    snprintf(p, sizeof p, "%s/manifest.json", dir);
    FILE* f = fopen(p, "w");   /* last: a folder without a manifest isn't a backup */
    if (!f || fputs(man, f) < 0) { if (f) fclose(f); remove_tree(dir); return -1; }
    if (fclose(f)) { remove_tree(dir); return -1; }
    if (play) backup_last_write(src, id, names, hashes, n);   /* (the next Play's comparison) */
    return n;
}

/* every save of the game (makeSaveBackup: the game's New Game starts over on any of them): the files copied, 0 when there are none, -1 on an error */
/* a card folder's files whose replacing was cut short (power, HOME): the game and a backup know nothing of .old */
static void card_recover(const char* dir)
{
    char again;
    do {
        again = 0;
        DIR* d = opendir(dir);
        for (struct dirent* e; d && !again && (e = readdir(d));) {
            char name[128], p[600];
            const size_t l = strlen(e->d_name);
            if (l < 5 || l - 4 >= sizeof name || strcmp(e->d_name + l - 4, ".old")) continue;
            snprintf(name, sizeof name, "%.*s", (int)(l - 4), e->d_name);
            snprintf(p, sizeof p, "%s/%s", dir, name);
            if (!is_card_file(name) || access(p, F_OK) == 0) continue;
            fs_recover(p);
            again = access(p, F_OK) == 0;   /* (the folder changed: from its start) */
            colo_log("launcher: %s %s\n", p, again ? "put back: its writing was cut short" : "can't be put back");
        }
        if (d) closedir(d);
    } while (again);
}
static int backup_saves(const char* reason)
{
    int total = 0;
    for (int slot = 1; slot <= 99; slot++) {
        struct stat st;
        if (stat(slot_path(slot), &st) || !S_ISDIR(st.st_mode)) continue;
        card_recover(slot_path(slot));
        const int n = backup_dir(slot_path(slot), reason);
        if (n < 0) return -1;
        total += n;
    }
    return total;
}

/* Every file is checked against its SHA-256 first, the current saves are backed up (before-restore), then each file is copied over
 * through a .restore temp file. NULL on success, else the message to show. */
static unsigned card_changes;   /* (bumped by the Saves tab's writes to a card: pokepage.h's cache of the save) */
static const char* restore_backup(const Backup* b)
{
    card_changes++;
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
        if (!fs_replace(q, to)) return "Restoring failed.";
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

/* ---------------------------------------------------------------- save slots (saves.js listSlots, useSlot, newSlot, deleteSlot)
 * A game keeps more than one save, each on a card of its own (host/saveslots.c: its title asks too). Here: which one is
 * played next, a new one for the next New Game, delete one (backed up first). Each save's trainer and party are what
 * save-info.txt says (the game's list shows them too): made here from the save itself (teambuild.c's story party reader). */
static void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
typedef struct { int n, active, has_save; long long saved; char trainer[48], detail[160]; } SaveSlot;
static SaveSlot sslots[100];
static int nsslots, sslot_first, saves_view, slot_asked;   /* saves_view: 0 Your saves, 1 Backups, 2 Import / Export */
#define SLOT_ROWS 4
static const char* card_save_file(void) { return !strcmp(gm->id, "xd") ? "PokemonXD.dat" : "pokemon_colosseum.dat"; }

/* A slot's trainer and party line: from save-info.txt unless the save is newer, else read from the save itself and written back for the game's list. */
static void slot_info(const char* dir, SaveSlot* s)
{
    char p[420], line[256];
    s->trainer[0] = s->detail[0] = 0;
    snprintf(p, sizeof p, "%s/save-info.txt", dir);
    FILE* f = fopen(p, "rb");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "trainer=", 8)) snprintf(s->trainer, sizeof s->trainer, "%s", line + 8);
            else if (!strncmp(line, "detail=", 7)) snprintf(s->detail, sizeof s->detail, "%s", line + 7);
        }
        fclose(f);
    }
    struct stat is;
    if (stat(p, &is) || (long long)is.st_mtime < s->saved) s->trainer[0] = s->detail[0] = 0;   /* (older than the save: the game saved since) */
    if (s->detail[0]) return;   /* (the PC launcher's, or the one made here before) */
    snprintf(p, sizeof p, "%s/%s", dir, card_save_file());
    int lo = 0, hi = 0, party = 0;
    struct stat ss;   /* (bl_lists: the thread's levels of this very file, else decoded here) */
    const int known = !stat(p, &ss) && lv_known(p, (long long)ss.st_size, (long long)ss.st_mtime, &party, &lo, &hi);
    if (!known) party = tb_party_levels(p, this_xd(), &lo, &hi);
    if (!known && !stat(p, &ss)) lv_keep(p, (long long)ss.st_size, (long long)ss.st_mtime, party, lo, hi);
    if (party < 1) return;
    if (lo == hi) snprintf(s->detail, sizeof s->detail, TRF("%d Pokémon in the party, Lv. %d"), party, lo);
    else snprintf(s->detail, sizeof s->detail, TRF("%d Pokémon in the party, Lv. %d-%d"), party, lo, hi);
    snprintf(p, sizeof p, "%s/save-info.txt", dir);   /* (the game's list of saves reads it) */
    snprintf(line, sizeof line, "trainer=%s\ndetail=%s\n", s->trainer, s->detail);
    write_file(p, line);
}

/* Every card folder with a save, plus the one in use even when empty; only the first 16 get a summary (each decodes a save). */
static void slots_list(void)
{
    nsslots = 0;
    const int active = slot_in_use();
    int summaries = 0;
    char have[100] = {0};   /* (the cards' folder listed once, not 99 stats of card-a-<n>: each a call into the SD card's file system) */
    {
        char cd[320];
        cards_dir(cd, sizeof cd);
        DIR* d = opendir(cd);
        for (struct dirent* e; d && (e = readdir(d)); ) {
            int n = 0, end = 0;
            if (!strcmp(e->d_name, "card-a")) n = 1;
            else if (sscanf(e->d_name, "card-a-%d%n", &n, &end) != 1 || e->d_name[end] || n < 2 || n > 99) n = 0;
            have[n] = n > 0;   /* (another name is checked below as before: its save file under slot_path(n)) */
        }
        if (d) closedir(d);
    }
    for (int n = 1; n <= 99; n++) {
        struct stat st;
        char dir[360], f[420];
        snprintf(dir, sizeof dir, "%s", slot_path(n));
        if (!have[n] && n != active) continue;
        snprintf(f, sizeof f, "%s/%s", dir, card_save_file());
        const int has = !stat(f, &st) && st.st_size > 0 && st.st_size % 8192 == 0;
        if (!has && n != active) continue;
        SaveSlot* s = &sslots[nsslots++];
        memset(s, 0, sizeof *s);
        s->n = n; s->active = n == active; s->has_save = has; s->saved = has ? (long long)st.st_mtime : 0;
        if (has && summaries++ < 16) slot_info(dir, s);
    }
    if (sslot_first > nsslots - SLOT_ROWS) sslot_first = nsslots - SLOT_ROWS;
    if (sslot_first < 0) sslot_first = 0;
    snprintf(sl_listed, sizeof sl_listed, "%s", DIR_); sl_opens = pk_opens;
}

static unsigned card_slot_writes;   /* (slot_use: home.h nui_place reads card-slot again only after one) */
static int slot_use(int n)   /* played from the next start: card-slot names it (the game's own title writes it too) */
{
    card_slot_writes++;
    char f[360], t[16];
    mkdir(gpath("/data"), 0755); mkdir(gpath("/data/colo-port"), 0755);
    if (strstr(gm->saves, "/xd/")) mkdir(gpath("/data/colo-port/xd"), 0755);
    cards_dir(f, sizeof f);
    strncat(f, "/card-slot", sizeof f - strlen(f) - 1);
    snprintf(t, sizeof t, "%d\n", n);
    return write_file(f, t);
}

static void slot_new(void)   /* the slot in use if it has no save yet, else a card of its own */
{
    const int active = slot_in_use();
    struct stat st;
    char f[420];
    snprintf(f, sizeof f, "%s/%s", slot_path(active), card_save_file());
    int slot = active;
    if (!stat(f, &st) && st.st_size > 0) {
        slot = 0;
        for (int n = 2; n <= 99 && !slot; n++) if (stat(slot_path(n), &st)) slot = n;
        if (!slot) { say("There are already 99 saves."); return; }
    }
    if (!slot_use(slot)) { say("Couldn't write the save to use. Check the SD card."); return; }
    slots_list();
    say("The next New Game starts save %d. Your other saves stay as they are.", slot);
}

/* Backs the slot up, removes its card files, and when it was the one in use moves card-slot to the newest save left. NULL or an error text. */
static const char* slot_delete(int n)
{
    card_changes++;
    char dir[360];
    snprintf(dir, sizeof dir, "%s", slot_path(n));
    if (backup_dir(dir, "before-delete") < 0) return "The backup failed, so nothing was deleted: is the SD card full?";
    DIR* d = opendir(dir);
    if (d) {
        struct dirent* e;
        char p[480];
        while ((e = readdir(d))) {
            if (!is_card_file(e->d_name) && strcmp(e->d_name, "save-info.txt")) continue;
            snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
            remove(p);
        }
        closedir(d);
    }
    if (n > 1) rmdir(dir);   /* (something else in it: it stays) */
    if (slot_in_use() == n) {   /* the newest save left (or slot 1) */
        slots_list();
        int to = 1; long long newest = 0;
        for (int i = 0; i < nsslots; i++) if (sslots[i].has_save && sslots[i].n != n && sslots[i].saved >= newest) { newest = sslots[i].saved; to = sslots[i].n; }
        slot_use(to);
    }
    slots_list();
    list_backups();
    return NULL;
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

static int ui_soft;   /* the new look (ui/skin.h): round corners with soft edges */
/* a rectangle with round corners, as rows of output pixels */
static void fill_round(float x, float y, float w, float h, float rad, unsigned c, int a)
{
    color(c, a);
    if (rad * 2 > h) rad = h / 2;
    if (rad * 2 > w) rad = w / 2;
    if (ui_soft && rad > 1) {
        SDL_FPoint p[68];
        SDL_Vertex v[137];
        int idx[612], n = 0, k = 0;
        for (int i = 0; i < 4; i++) {
            const float ix = i == 0 || i == 3 ? 1 : -1, iy = i < 2 ? 1 : -1;
            const float cx = i == 0 || i == 3 ? x + rad : x + w - rad, cy = i < 2 ? y + rad : y + h - rad;
            (void)ix; (void)iy;
            for (int s = 0; s <= 16; s++) {
                const float t = (float)M_PI * (1 + i * 0.5f + s / 32.0f);
                p[n++] = (SDL_FPoint){cx + rad * cosf(t), cy + rad * sinf(t)};
            }
        }
        for (int i = 0; i < n; i++) {
            const float dx = p[i].x - (x + w / 2), dy = p[i].y - (y + h / 2), l = fmaxf(1, hypotf(dx, dy));
            v[i] = (SDL_Vertex){p[i], rgba(c, a), {0, 0}};
            v[n + i] = (SDL_Vertex){{p[i].x + dx / l / px, p[i].y + dy / l / px}, rgba(c, 0), {0, 0}};
        }
        v[2 * n] = (SDL_Vertex){{x + w / 2, y + h / 2}, rgba(c, a), {0, 0}};
        for (int i = 0; i < n; i++) {
            const int j = (i + 1) % n, t[9] = {2 * n, i, j, i, n + i, n + j, i, n + j, j};
            memcpy(idx + k, t, sizeof t); k += 9;
        }
        SDL_RenderGeometry(ren, NULL, v, 2 * n + 1, idx, k);
        return;
    }
    SDL_FRect mid = {x, y + rad, w, h - 2 * rad};
    SDL_RenderFillRectF(ren, &mid);
    float step = 1 / px;
    for (float dy = 0; dy < rad; dy += step) {
        /* (the last strip stops at the middle rectangle: where a strip reached into it, a see-through colour lay twice, a line) */
        const float sh = fminf(step, rad - dy);
        float t = rad - dy - sh / 2, in = rad - sqrtf(fmaxf(0, rad * rad - t * t));
        SDL_FRect top = {x + in, y + dy, w - 2 * in, sh}, bot = {x + in, y + h - dy - sh, w - 2 * in, sh};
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
/* RGBA pixels as a blended, linear-filtered texture; the caller keeps the pixels */
static SDL_Texture* image(const unsigned char* px_, int w, int h)
{
    SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return NULL;
    SDL_UpdateTexture(t, NULL, px_, w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    return t;
}

/* ---------------------------------------------------------------- each game's pictures, from the player's disc
 * Nothing of the games is in the NRO: each game's logo (title_logo.cpp) is read from the
 * disc in its folder, once, and kept in <folder>/cache/launcher-art.bin until that disc changes (model/logobake.c).
 * The launcher's CSS fades the game not chosen with filters (grayscale, brightness) and shadows the logos
 * (drop-shadow), which SDL has not: faded copies and the shadow are made here, and crossfaded as the line moves. */
#include "title_logo.h"
#include "logobake.h"
typedef struct { SDL_Texture *logo, *logo_dim, *logo_shadow, *bg, *bg_dim; float aspect; int logo_w, bg_w, bg_h; } Art;
static Art art[2];

/* CSS grayscale(g) brightness(b), in place */
static void art_fade(unsigned char* p, int n, float g, float b)
{
    for (int i = 0; i < n; i++, p += 4) {
        const float lum = 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
        for (int c = 0; c < 3; c++) { float v = (lum * g + p[c] * (1 - g)) * b; p[c] = (unsigned char)(v > 255 ? 255 : v); }
    }
}

/* CSS drop-shadow(0 3px 12px #12051add): the logo's alpha blurred (three box passes each way, about a 12 px blur),
 * in the shadow's colour, with a 12 px margin for the blur on each side */
static unsigned char* art_shadow(const unsigned char* px_, int w, int h, int* sw, int* sh)
{
    enum { M = 12, R = 4 };
    const int W = w + 2 * M, H = h + 2 * M;
    float* a = calloc((size_t)W * H, sizeof *a), * t = malloc((size_t)(W > H ? W : H) * sizeof *t);
    unsigned char* out = malloc((size_t)W * H * 4);
    if (!a || !t || !out) { free(a); free(t); free(out); return NULL; }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) a[(y + M) * W + x + M] = px_[(y * w + x) * 4 + 3];
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < H; y++) {   /* across */
            float s = 0;
            for (int x = -R; x <= R; x++) s += x >= 0 && x < W ? a[y * W + x] : 0;
            for (int x = 0; x < W; x++) {
                t[x] = s / (2 * R + 1);
                s += (x + R + 1 < W ? a[y * W + x + R + 1] : 0) - (x - R >= 0 ? a[y * W + x - R] : 0);
            }
            memcpy(a + y * W, t, W * sizeof *t);
        }
        for (int x = 0; x < W; x++) {   /* down */
            float s = 0;
            for (int y = -R; y <= R; y++) s += y >= 0 && y < H ? a[y * W + x] : 0;
            for (int y = 0; y < H; y++) {
                t[y] = s / (2 * R + 1);
                s += (y + R + 1 < H ? a[(y + R + 1) * W + x] : 0) - (y - R >= 0 ? a[(y - R) * W + x] : 0);
            }
            for (int y = 0; y < H; y++) a[y * W + x] = t[y];
        }
    }
    for (int i = 0; i < W * H; i++) {
        out[i * 4] = 0x12; out[i * 4 + 1] = 0x05; out[i * 4 + 2] = 0x1a;
        out[i * 4 + 3] = (unsigned char)(a[i] * 0xdd / 255);
    }
    free(a); free(t);
    *sw = W; *sh = H;
    return out;
}

/* The launcher's own backdrop picture, built in by gen.js as zlib'd RGBA; sizes are checked and capped at 32 MiB. */
static int launcher_backdrop(int xd, unsigned char** pixels, int* width, int* height)
{
    const unsigned char* compressed = xd ? ld->bg_xd_z : ld->bg_colosseum_z;
    const unsigned int compressed_size = xd ? ld->bg_xd_z_size : ld->bg_colosseum_z_size;
    const unsigned int rgba_size = xd ? ld->bg_xd_rgba_size : ld->bg_colosseum_rgba_size;
    const int w = xd ? ld->bg_xd_w : ld->bg_colosseum_w;
    const int h = xd ? ld->bg_xd_h : ld->bg_colosseum_h;
    const uint64_t expected = (uint64_t)w * h * 4;
    if (!compressed || !compressed_size || !w || !h || expected != rgba_size || expected > 32u * 1024 * 1024) return 0;
    unsigned char* out = malloc((size_t)expected);
    if (!out) return 0;
    uLongf out_size = (uLongf)expected;
    if (uncompress(out, &out_size, compressed, compressed_size) != Z_OK || out_size != expected) {
        free(out);
        return 0;
    }
    *pixels = out;
    *width = w;
    *height = h;
    return 1;
}

/* game i of the launcher's list: its disc logo and its launcher backdrop, as textures */
static void art_load(int i)
{
    Art* a = &art[i];
    memset(a, 0, sizeof *a);
    const LGame* g = &ld->games[i];
    char dir[320], iso[512];
    snprintf(dir, sizeof dir, "%s", g->nro);
    char* slash = strrchr(dir, '/');
    if (!slash) return;
    *slash = 0;
    const int xd = !strcmp(g->id, "xd");
    unsigned char* pic[2] = {NULL, NULL}; int w[2] = {0, 0}, h[2] = {0, 0};
    const u64 t0 = armGetSystemTick();
    int made = 0;
    char why[160] = "";
    if (disc_in(dir, iso, sizeof iso) && !logo_load(iso, g->disc_id, xd, dir, &pic[0], &w[0], &h[0], &made, why, sizeof why))
        colo_log("launcher: %s logo: %s\n", g->id, why);
    if (!launcher_backdrop(xd, &pic[1], &w[1], &h[1]))
        colo_log("launcher: %s launcher background could not be loaded\n", g->id);
    colo_log("launcher: %s logo %s and launcher background ready in %d ms (%dx%d, %dx%d)\n", g->id, made ? "made" : "read",
             (int)(armTicksToNs(armGetSystemTick() - t0) / 1000000), w[0], h[0], w[1], h[1]);
    if (pic[0]) {
        int sw, sh;
        unsigned char* shadow = art_shadow(pic[0], w[0], h[0], &sw, &sh);
        if (shadow) { a->logo_shadow = image(shadow, sw, sh); free(shadow); }
        a->logo = image(pic[0], w[0], h[0]);
        art_fade(pic[0], w[0] * h[0], 0.5f, 0.75f);   /* .game-tab.has-logo[aria-pressed="false"] .game-tab-logo */
        a->logo_dim = image(pic[0], w[0], h[0]);
        a->aspect = (float)w[0] / h[0];
        a->logo_w = w[0];
    }
    if (pic[1]) {
        a->bg = image(pic[1], w[1], h[1]);
        a->bg_w = w[1]; a->bg_h = h[1];
        /* .game-art[data-active=...] .game-art-side: Colosseum's grayscale(.6) brightness(.55), XD's grayscale(.5) brightness(.72) */
        art_fade(pic[1], w[1] * h[1], xd ? 0.5f : 0.6f, xd ? 0.72f : 0.55f);
        a->bg_dim = image(pic[1], w[1], h[1]);
    }
    free(pic[0]); free(pic[1]);
}

static void art_free(void)
{
    for (int i = 0; i < 2; i++) {
        SDL_Texture* t[] = {art[i].logo, art[i].logo_dim, art[i].logo_shadow, art[i].bg, art[i].bg_dim};
        for (int k = 0; k < 5; k++) if (t[k]) SDL_DestroyTexture(t[k]);
        memset(&art[i], 0, sizeof art[i]);
    }
}

/* ---------------------------------------------------------------- fonts and text */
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
/* the signs past Latin-1 in the atlases: the game's texts' and the menu language's */
static int font_cp[512], font_ncp;
/* a text cut to fit (ui.h fit()) is translated already: not looked up again (a German word can be an English key: Gift) */
static char fit_buf[4][200];
#include "dexlang.h"   /* Pokémon, move, item, ability and nature names in the menu language, from the player's Colosseum language pack */
static const char* shown(const char* s)
{
    if (s >= fit_buf[0] && s < fit_buf[0] + sizeof fit_buf) return s;
    const char* t = TR(s);
    if (t == s && dl_n) { const char* d = dl_any(s); if (d) return d; }   /* (no menu text for it: a name the pack has) */
    return t;
}
/* model/words.h's game_name(): the pack's name (an evolution's item, the Pokémon it evolves from, a gift's giver) */
static const char* names_shown(const char* s) { const char* t = dl_word(s); return t ? t : s; }
static void font_codepoints(void)
{
    static int lang[400];
    const int nl = i18n_codepoints(lang, 400);
    for (font_ncp = 0; font_ncp < ld->nextra && font_ncp < 112; font_ncp++) font_cp[font_ncp] = ld->extra_cp[font_ncp];
    for (int i = 0; i < nl && font_ncp < 512; i++) {
        int k = 0;
        while (k < font_ncp && font_cp[k] != lang[i]) k++;
        if (k == font_ncp) font_cp[font_ncp++] = lang[i];
    }
}

/* Packs Latin-1 and the launcher's extra signs into one alpha atlas at the output's size (size * px), so text stays sharp at the
 * screen's scale. The atlas is white with the glyphs' alpha: text() tints it with the texture's colour mod. */
static int font_bake(Font* f, float size)
{
    f->size = size;
    float s = size * px;
    f->aw = s > 40 ? 2048 : 1024; f->ah = s > 28 ? 1024 : 512;
    u8* alpha = calloc(f->aw, f->ah);
    font_codepoints();
    if (font_ncp > 150) f->ah *= 2;   /* (a language in another script: more glyphs) */
    f->extra = calloc(font_ncp ? font_ncp : 1, sizeof *f->extra);
    if (!alpha || !f->extra) { free(alpha); return 0; }
    stbtt_pack_context pc;
    stbtt_PackBegin(&pc, alpha, f->aw, f->ah, 0, 1, NULL);
    stbtt_pack_range r[2] = {{s, 32, NULL, 224, f->latin, 0, 0}, {s, 0, font_cp, font_ncp, f->extra, 0, 0}};
    /* a call for each: in one, stb keeps the first range's missing-glyph place for the second, and a sign Inter lacks
     * there took its metrics from whatever lies at that index past f->extra */
    stbtt_PackFontRanges(&pc, colo_inter_ttf, 0, &r[0], 1);
    if (font_ncp && !stbtt_PackFontRanges(&pc, colo_inter_ttf, 0, &r[1], 1)) colo_log("launcher: font %d: not every sign past Latin-1 is there\n", (int)size);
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

/* the next code point, advancing *s; a cut or bad sequence gives its lead byte */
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

/* a code point's glyph; one that was not baked draws as '?' */
static const stbtt_packedchar* glyph(const Font* f, int cp)
{
    if (cp >= 32 && cp < 256) return &f->latin[cp - 32];
    for (int i = 0; i < font_ncp; i++) if (font_cp[i] == cp) return &f->extra[i];
    return &f->latin['?' - 32];
}

static float spacing;   /* extra space after each letter (letter-spacing) */
static int upper;       /* text-transform: uppercase */
static int up(int c) { return upper && ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) ? c - 32 : c; }

/* the width in layout pixels, with letter-spacing and the uppercase flag as text() will use them */
static float text_width_raw(int fi, const char* s)
{
    float w = 0;
    while (*s) w += glyph(&fonts[fi], up(utf8_next(&s)))->xadvance / px + spacing;
    return w;
}

static float text_width(int fi, const char* s) { return text_width_raw(fi, shown(s)); }

enum { LEFT, CENTER, RIGHT };
/* y is the line's top; returns the width */
static float text_raw(int fi, float x, float y, unsigned c, int a, int align, const char* s)
{
    Font* f = &fonts[fi];
    float w = text_width_raw(fi, s);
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

static float text(int fi, float x, float y, unsigned c, int a, int align, const char* s) { return text_raw(fi, x, y, c, a, align, shown(s)); }

/* wrapped at spaces to width w (draw 0: only measured); returns the height */
static int wrap_center;   /* text_wrap's lines centred in its width */
static float wrap_leading = 1.38f;   /* text_wrap's line height, in font sizes (a large title sets it closer, then back) */
static float text_wrap(int fi, float x, float y, float w, unsigned c, int a, const char* s, int draw)
{
    float lh = fonts[fi].size * wrap_leading, top = y;
    char line[1024];
    s = shown(s);
    while (*s) {
        int n = 0;
        while (s[n] && s[n] != '\n' && n < (int)sizeof line - 2) n++;
        memcpy(line, s, n); line[n] = 0;
        while (text_width_raw(fi, line) > w) {   /* back to the last space that fits */
            int k = n - 1;
            while (k > 0 && line[k] != ' ') k--;
            if (k <= 0) break;
            n = k; line[n] = 0;
        }
        if (draw) text_raw(fi, wrap_center ? x + w / 2 : x, y, c, a, wrap_center ? CENTER : LEFT, line);
        y += lh;
        s += n;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return y - top;
}

/* ---------------------------------------------------------------- what can be chosen: built while drawing */
static const char* page_name(int p) { return p >= 0 && p < NPAGES ? PAGES[p].name() : ""; }   /* (PAGES, "the pages", below; out of range: "", never a call through what lies beside the table) */
enum { I_NAV, I_SUBTAB, I_ROW, I_PLAY, I_BACKUP, I_PICK, I_RESTORE, I_AUTOBK, I_YES, I_NO, I_GAME, I_TRACK, I_JBPLAY, I_JBSTOP, I_JBLOOP, I_JBTAB, I_JBFAV, I_DEX, I_DEXTAB, I_JBPREV, I_JBNEXT, I_JBVIZ, I_HERO_COLOR_HERO, I_HERO_COLOR_REGION, I_HERO_COLOR_EDIT, I_HERO_COLOR_RESET, I_HERO_COLOR_RESET_ALL, I_HERO_COLOR_STORY, I_HERO_COLOR_STORY_CLEAR, I_HERO_COLOR_SLIDER, I_HERO_ANIM, I_HERO_MOTION, I_HERO_MOTION_OPEN, I_HERO_MOTION_PICK, I_DEX_MOTION, I_DEX_FORM, I_DEX_ZOOM, I_DEX_CRY,
       /* the Story editor's (storypage.h) */
       I_SE_VERSION, I_SE_VBUTTON, I_SE_PLAY, I_SE_VIEW, I_SE_SEARCH, I_SE_NAV, I_SE_CARD, I_SE_STAGE, I_SE_AFTER, I_SE_UNLINK, I_SE_RESET, I_SE_TILE, I_SE_ADD,
       I_SE_FIELD, I_SE_PICK, I_SE_PSEARCH, I_SE_SHOPROW, I_SE_SHOPMENU, I_SE_SHOPADD, I_SE_SHOPRESET, I_SE_BULK, I_SE_SHOW,
       /* the Pokémon editor's (pkedit.h) */
       I_TB_F, I_TB_PICK, I_TB_PSEARCH,
       I_PK_SLOT, I_PK_BOX, I_PK_TRADE,
       /* Settings search, the Saves tab's slots, the Customize clipboard */
       I_SET_SEARCH, I_SLOT_USE, I_SLOT_DEL, I_SLOT_NEW, I_SAVES_VIEW, I_GCI_ROW, I_GCI_EXPORT, I_HC_COPY, I_HC_PASTE,
       /* the Manage game section's of the Settings (managepage.h) */
       I_MN_DELETE, I_MN_CLEAN,
       /* Customize's own characters (importpage.h) */
       I_IMP_OPEN, I_IMP_ROW, I_IMP_ROLE, I_IMP_REMOVE, I_IMP_CLOSE,
       /* the Randomizer tab's save and spoiler list (randpage.h) */
       I_RZ_APPLY, I_RZ_ROW, I_RZ_SEARCH, I_RZ_HIDE,
       I_DEX_SEARCH,   /* the Pokédex's search panel (dexpage.h) */
       I_DEX_SHINY, I_DEX_SAVE };
static Item items[256];
static int nitems;
/* the top bar's tabs in order; L and R step through them (page_adjacent) */
static const int TOPBAR_ORDER[] = {P_PLAY, P_SAVES, P_POKEMON, P_POKEDEX, P_CUSTOMIZE, P_STORY, P_JUKEBOX, P_SETTINGS};
#define NTABS ((int)(sizeof TOPBAR_ORDER / sizeof *TOPBAR_ORDER))
static int page_adjacent(int current, int direction)
{
    for (int i = 0; i < NTABS; i++)
        if (TOPBAR_ORDER[i] == current)
            return TOPBAR_ORDER[(i + (direction < 0 ? NTABS - 1 : 1)) % NTABS];
    return P_PLAY;
}
/* The top bar is one strip of every page (TOPBAR_ORDER), the way game menus with shoulder-button tabs do it: it scrolls so the open
 * tab is always in view, a tap on a tab goes there. */
static float tab_scroll;
static int in_nav;   /* Settings: the focus is in the list of sections (left), not on the settings */
/* The Settings' sections: the generated tabs (ld->tabs), then "Manage game" last (managepage.h; no generated rows), subtab == ld->ntabs */
static int nsections(void) { return ld->ntabs + 1; }
static float settings_scroll, detail_scroll;
static char toast[300];
static u64 toast_until;
static int applet_mode;

/* registers a hit box for this frame; the input code reads the list the next frame (256 at most) */
static void item(int kind, int arg, float x, float y, float w, float h, int touch_only)
{
    if (nitems < 256) items[nitems++] = (Item){{x, y, w, h}, kind, arg, touch_only};
}
/* the top bar, the section tabs and touch-only items are not stops of the focus cursor */
static int focusable(const Item* it) { return it->kind != I_NAV && it->kind != I_SUBTAB && !it->touch_only; }
static int focused_kind = -1, focused_arg = -1;   /* the focused item (last frame's) */
#include "focuskeep.h"   /* the focus stays on its control when the page's items change */
#include "touch.h"       /* a tap or a drag, the main menu's swipe */
static int is_focused(int kind, int arg) { return !asking && !(page == P_SETTINGS && in_nav) && focused_kind == kind && focused_arg == arg; }   /* (in the Settings' section list nothing of the pane has the ring) */
static void hero_preview_draw(float x, float y, float w, float h);
static void hc_draw(float x, float y, float w);
static DexModel* hero_preview_model;

static void say(const char* fmt, ...)
{
    va_list a; va_start(a, fmt); vsnprintf(toast, sizeof toast, TRF(fmt), a); va_end(a);
    toast_until = armGetSystemTick() + armNsToTicks(4500000000ull);
}

#include "ui.h"   /* the building blocks: widgets, the 3D stage */
static ModelStage hero_stage = MODEL_STAGE;   /* Customize's */
/* the motions of the PC's Motion list (hero-colors.js MOTIONS) a hero's own model has a clip for: by battle slot, the first being the model's own standing */
static const struct { const char* label; int slot; } HERO_MOTIONS[] = {{"Standing", -1}, {"Walking", -2}, {"Running", -3}, {"Battle stance", 0}, {"Poké Ball throw", 1}, {"Snag Ball throw", 7},
    {"Snag Machine ready", 6}, {"Wide stance", 2}, {"Leaning stance", 3}, {"Guard stance", 4}, {"Standing tall", 5}, {"Quick turn", 8}, {"Head down", 10}};
#define NHERO_MOTIONS ((int)(sizeof HERO_MOTIONS / sizeof *HERO_MOTIONS))
static int hero_motion_menu;   /* the Motion menu (every motion the hero has, to pick one) is open */
static int hero_motion, hero_avail[16];   /* hero_avail: each battle slot's: 1 the hero's own clip, 2 Wes's moved onto its skeleton (heroretarget.c), 0 none */
static int hero_stand_has(void)   /* the hero has a standing model in this game: walking and running are its clips */
{
    const ColoHeroColorHero* h = &colo_hero_colors[hero_color_hero];
    return (gm->id[0] == 'x' ? h->stand_xd.file : h->stand_colosseum.file)[0] != 0;
}
static int hero_motion_has(int k)
{
    const int s = HERO_MOTIONS[k].slot;
    if (hero_appearance(hero_color_hero)) return k == 0;
    if (s <= -2) return 1;   /* (a hero with no standing model walks and runs as the field hero's clips moved onto it) */
    return s < 0 || (s < 16 && hero_avail[s]);
}


/* ---------------------------------------------------------------- the top bar (the launcher's .topbar) */
static void nui_pagebar(void);   /* (ui/home.h) */
static void draw_topbar(void)
{
    if (skin) { nui_pagebar(); return; }
    /* layout 1280x720: the bar is 64 px high, the brand at x 74, the tabs 36 px pills at y 14 with a 3 px underline; the tab strip scrolls
     * (tab_scroll eases 35% a frame) so the open tab stays in view */
    fill(0, 0, 1280, 64, ld->pal->topbar, page == P_PLAY ? 0xbb : 0xff);
    fill(0, 64, 1280, 1, 0xffffff, 0x2a);
    if (mark_tex) SDL_RenderCopyF(ren, mark_tex, NULL, &(SDL_FRect){22, 12, 40, 40});
    text(F_LABEL, 74, 20, 0xffffff, 255, LEFT, ld->str->brand);
    const float vx0 = 74 + text_width(F_LABEL, ld->str->brand) + 24, vx1 = 1258, pad = 32;   /* the strip's window */
    float w[NTABS], at[NTABS], all = 0;
    for (int i = 0; i < NTABS; i++) { w[i] = text_width(F_BODY, page_name(TOPBAR_ORDER[i])) + pad; at[i] = all; all += w[i] + 6; }
    float want = tab_scroll;
    for (int i = 0; i < NTABS; i++) if (TOPBAR_ORDER[i] == page) {
        if (at[i] < want) want = at[i];
        if (at[i] + w[i] > want + (vx1 - vx0)) want = at[i] + w[i] - (vx1 - vx0);
    }
    want = fmaxf(0, fminf(want, fmaxf(0, all - 6 - (vx1 - vx0))));
    tab_scroll += (want - tab_scroll) * 0.35f;
    if (fabsf(want - tab_scroll) < 0.5f) tab_scroll = want;
    const float left = all - 6 <= vx1 - vx0 ? vx1 - (all - 6) : vx0;   /* (all of them fit: right-aligned as before) */
    SDL_Rect clip = {(int)vx0, 0, (int)(vx1 - vx0), 64};
    SDL_RenderSetClipRect(ren, &clip);
    for (int i = 0; i < NTABS; i++) {
        const int t = TOPBAR_ORDER[i], here = t == page;
        const float x = left + at[i] - (all - 6 <= vx1 - vx0 ? 0 : tab_scroll);
        if (x + w[i] < vx0 || x > vx1) continue;
        if (here) { fill_round(x, 14, w[i], 36, 9, 0xffffff, 0x2c); fill(x + 14, 50, w[i] - 28, 3, ld->pal->play, 255); }
        text(F_BODY, x + w[i] / 2, 20, here ? 0xffffff : 0xd4d4d8, 255, CENTER, page_name(t));
        const float cx = fmaxf(x, vx0), cw = fminf(x + w[i], vx1) - cx;
        item(I_NAV, t, cx, 8, cw, 50, 0);
    }
    SDL_RenderSetClipRect(ren, NULL);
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
static void nui_keep_place(int f);   /* (ui/home.h) */
static float game_split, game_split_from, game_split_to;
static u64 game_transition_since;
#include "gameswitch.h"   /* the switch between the games as one short move */
static GameSwitch gsw;
static int gsw_other_ready;   /* the other game's title is made and can be shown at once (home.h nui_prepare_other) */
static double gsw_clock(void) { return armTicksToNs(armGetSystemTick()) / 1e9; }

/* The start's CPU boost: the stock top clock (1785 MHz) from the launcher's start until its title is up and the other game's is made, then the console's own 1020 MHz again. Also back before a game starts (a clock set stays
 * after the NRO ends). An emulator answering no rate is left alone. */
static struct { int state; double since, t0; } cpu_boost;   /* state: 0 not yet, 1 raised, 2 done */
/* One clock read (*hz) or set (set, not 0): the clock service opened for it and closed again. A session left open stays with the
 * process, the game after us included, and the system's pcv has few of them for everybody: used up, it takes the console down
 * (horizon.c clk_do, 2026-12-29). A clock that was set stays. */
static int launcher_clock(PcvModuleId module, u32 set, u32* hz)
{
    ClkrstSession c;
    int ok = 0;
    if (hosversionBefore(8, 0, 0) || R_FAILED(clkrstInitialize())) return 0;
    if (R_SUCCEEDED(clkrstOpenSession(&c, module, 3))) {
        ok = R_SUCCEEDED(set ? clkrstSetClockRate(&c, set) : clkrstGetClockRate(&c, hz));
        clkrstCloseSession(&c);
    }
    clkrstExit();
    return ok;
}
static void cpu_boost_tick(double now, int revealed)
{
    if (cpu_boost.state == 2) return;
    if (cpu_boost.state == 0) {
        u32 hz = 0;
        cpu_boost.state = 2;
        if (!launcher_clock(PcvModuleId_CpuBus, 0, &hz) || !hz) return;
        launcher_clock(PcvModuleId_CpuBus, 1785000000, NULL);
        cpu_boost.state = 1; cpu_boost.since = -1;
        colo_log("launcher: start clocks: CPU %u MHz up to 1785\n", hz / 1000000);
        return;
    }
    if (revealed && cpu_boost.since < 0) cpu_boost.since = now;
    if (cpu_boost.t0 == 0) cpu_boost.t0 = now;
    if (now - cpu_boost.t0 < 20 && (!revealed || now - cpu_boost.since < 0.5)) return;   /* (revealed: the title and the other game's up; 20 s at most) */
    launcher_clock(PcvModuleId_CpuBus, 1020000000, NULL);
    cpu_boost.state = 2;
    colo_log("launcher: start clocks: CPU back to 1020 MHz\n");
}
static void cpu_boost_end(void)   /* (any exit: the clock goes back before a game or Homebrew starts) */
{
    if (cpu_boost.state != 1) return;
    launcher_clock(PcvModuleId_CpuBus, 1020000000, NULL);
    cpu_boost.state = 2;
}

/* The GPU at the dock's 768 MHz in the dock or with Switch Frame Tap on, as the games have it (horizon.c), looked at every
 * 2 s; not while the CPU is up at the start. What it was comes back when that ends and at any exit. */
static struct { u32 orig; double at; } gpu_dock;   /* orig: 0 not raised */
static void gpu_dock_end(void)
{
    u32 hz = 0;
    if (gpu_dock.orig && launcher_clock(PcvModuleId_GPU, 0, &hz) && hz == 768000000) {
        launcher_clock(PcvModuleId_GPU, gpu_dock.orig, NULL);
        colo_log("launcher: GPU back to %.1f MHz\n", gpu_dock.orig / 1e6);
    }
    gpu_dock.orig = 0;
}
static void gpu_dock_tick(double now)
{
    if (cpu_boost.state != 2 || now - gpu_dock.at < 2) return;
    gpu_dock.at = now;
    const int tap = colo_horizon_tap_on();
    if (!tap && appletGetOperationMode() != AppletOperationMode_Console) { gpu_dock_end(); return; }
    u32 hz = 0;
    if (!launcher_clock(PcvModuleId_GPU, 0, &hz) || !hz || hz >= 768000000) return;
    if (!gpu_dock.orig) { gpu_dock.orig = hz; colo_log("launcher: GPU 768 MHz%s (it was %.1f)\n", tap ? " with Switch Frame Tap" : " docked", hz / 1e6); }
    launcher_clock(PcvModuleId_GPU, 768000000, NULL);
}

/* the dividing line goes to 30 (second game chosen) or 70 (first) percent, over 0.5 s (game_split_now) */
static void game_transition_start(int target)
{
    game_split_from = game_split;
    game_split_to = target == 1 ? 30.0f : 70.0f;
    game_transition_since = armGetSystemTick();
}

/* the line's place now: smoothstep from game_split_from to game_split_to */
static float game_split_now(void)
{
    if (!game_transition_since) return game_split;
    float t = (float)armTicksToNs(armGetSystemTick() - game_transition_since) / 500000000.0f;
    if (t >= 1.0f) { game_split = game_split_to; game_transition_since = 0; return game_split; }
    t = t * t * (3.0f - 2.0f * t);
    game_split = game_split_from + (game_split_to - game_split_from) * t;
    return game_split;
}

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
    game_split_now();   /* a transition that is over ends here: only the classic Play page draws it (and ended it) */
    if (game_transition_since) return;
    if (gsw_begin(&gsw, i, gsw_clock())) colo_log("launcher: switching to %s (its title %s)\n", g->name, gsw_other_ready ? "ready" : "still being made");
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
/* ---------------------------------------------------------------- the Play page's stage (style.css #game-art, .game-tab)
 * Both games over the screen, split by a line that leans 7% of the width either way from top to bottom; the chosen
 * game's side takes 70% (Colosseum, the first game, on the left), the other is faded. t: 0 with the first game chosen,
 * 1 with the second, in between while the line moves (game_split). */
static float stage_t(float split) { float t = (70.0f - split) / 40.0f; return t < 0 ? 0 : t > 1 ? 1 : t; }

/* where game i's logo goes ({cx, cy, w, h}) and the headline ({cx, top, max width}), as play-stage.js placed them
 * for each chosen game, between the two as the line moves */
static void stage_logo(int i, float t, float* box)
{
    const LStage* s = ld->stage_info;
    const float a = art[i].aspect > 0 ? art[i].aspect : 2.4f;   /* (2.4: the name's box, as play-stage.js) */
    int k = (int)lroundf((a - s->a0) * s->steps);
    k = k < 0 ? 0 : k >= s->n ? s->n - 1 : k;
    for (int c = 0; c < 4; c++) {
        const float v0 = ld->stage[((0 * s->n + k) * ld->ngames + i) * 4 + c], v1 = ld->stage[((1 * s->n + k) * ld->ngames + i) * 4 + c];
        box[c] = v0 + (v1 - v0) * t;
    }
}
static void stage_headline(float t, float* h)
{
    const LStage* s = ld->stage_info;
    int k[2];
    for (int g = 0; g < 2; g++) {
        const float a = art[g].aspect > 0 ? art[g].aspect : 2.4f;
        k[g] = (int)lroundf((a - s->a0) * s->steps);
        k[g] = k[g] < 0 ? 0 : k[g] >= s->n ? s->n - 1 : k[g];
    }
    for (int c = 0; c < 3; c++) {
        const float v0 = ld->stage_headline[(0 * s->n + k[0]) * 3 + c], v1 = ld->stage_headline[(1 * s->n + k[1]) * 3 + c];
        h[c] = v0 + (v1 - v0) * t;
    }
}

/* Convex polygons (x, y pairs) drawn as triangles: each side of the art is one, its edge on the line exact. */
enum { PMAX = 12 };
/* the part of polygon p (n corners) where lo <= x (axis 0) or y (axis 1) <= hi */
static int poly_clip(const float* p, int n, float* out, int axis, float lo, float hi)
{
    float tmp[2 * PMAX];
    const float* in = p; float* dst = tmp; int m = n;
    for (int edge = 0; edge < 2; edge++) {   /* lo, then hi (Sutherland-Hodgman) */
        int k = 0;
        for (int i = 0; i < m && k < PMAX - 1; i++) {
            const float* a = in + 2 * i, * b = in + 2 * ((i + 1) % m);
            const float da = edge ? hi - a[axis] : a[axis] - lo, db = edge ? hi - b[axis] : b[axis] - lo;
            if (da >= 0) { dst[2 * k] = a[0]; dst[2 * k + 1] = a[1]; k++; }
            if ((da >= 0) != (db >= 0)) {
                const float f = da / (da - db);
                dst[2 * k] = a[0] + (b[0] - a[0]) * f; dst[2 * k + 1] = a[1] + (b[1] - a[1]) * f; k++;
            }
        }
        m = k; in = dst; dst = out;   /* (the first pass wrote tmp, the second writes out) */
    }
    return m;
}
/* polygon p in a colour per corner (col: the colour at a point), or textured (tex over rectangle r) */
static void poly_draw(const float* p, int n, SDL_Texture* tex, SDL_FRect r, SDL_Color (*col)(const void*, float, float), const void* arg)
{
    if (n < 3) return;
    SDL_Vertex v[PMAX]; int idx[3 * PMAX], ni = 0;
    for (int i = 0; i < n; i++) {
        v[i].position = (SDL_FPoint){p[2 * i], p[2 * i + 1]};
        v[i].color = col(arg, p[2 * i], p[2 * i + 1]);
        v[i].tex_coord = (SDL_FPoint){(p[2 * i] - r.x) / r.w, (p[2 * i + 1] - r.y) / r.h};
    }
    for (int i = 1; i + 1 < n; i++) { idx[ni++] = 0; idx[ni++] = i; idx[ni++] = i + 1; }
    SDL_RenderGeometry(ren, tex, v, n, idx, ni);
}
/* a linear gradient's piece from `at0` to `at1` across axis (0 x, 1 y): colours c0 to c1 */
typedef struct { int axis; float at0, at1; SDL_Color c0, c1; } Ramp;
static SDL_Color ramp_at(const void* p, float x, float y)
{
    const Ramp* g = p;
    float f = ((g->axis ? y : x) - g->at0) / (g->at1 - g->at0);
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    return (SDL_Color){(u8)(g->c0.r + (g->c1.r - g->c0.r) * f), (u8)(g->c0.g + (g->c1.g - g->c0.g) * f),
                       (u8)(g->c0.b + (g->c1.b - g->c0.b) * f), (u8)(g->c0.a + (g->c1.a - g->c0.a) * f)};
}
static void poly_ramp(const float* p, int n, int axis, float at0, float at1, SDL_Color c0, SDL_Color c1)
{
    float q[2 * PMAX];
    const Ramp g = {axis, at0, at1, c0, c1};
    poly_draw(q, poly_clip(p, n, q, axis, fminf(at0, at1), fmaxf(at0, at1)), NULL, (SDL_FRect){0, 0, 1, 1}, ramp_at, &g);
}
static SDL_Color flat_at(const void* p, float x, float y) { (void)x; (void)y; return *(const SDL_Color*)p; }

/* a game's side of the art (polygon p): its backdrop (cover, sliding with the line), faded by `dim`, and the CSS's
 * gradients */
static void stage_scene(int i, float split, float dim, const float* p, int n)
{
    const SDL_Color base = rgba(0x121214, 255);   /* .game-art's background */
    poly_draw(p, n, NULL, (SDL_FRect){0, 0, 1, 1}, flat_at, &base);
    const Art* a = &art[i];
    if (a->bg) {
        /* cover and position as the PC launcher's CSS; it slides with the split */
        const float slide = i == 0 ? (split - 70.0f) * 0.0055f * 1280 : (split - 30.0f) * 0.0025f * 1280;
        const float s = fmaxf(1280.0f / a->bg_w, 720.0f / a->bg_h);
        const float rw = a->bg_w * s, rh = a->bg_h * s;
        const SDL_FRect r = {slide + (1280 - rw) * (i == 0 ? 0.4f : 0.5f),
                             (720 - rh) * (i == 0 ? 0.5f : 1.0f), rw, rh};
        float q[2 * PMAX], q2[2 * PMAX];
        const int m = poly_clip(q, poly_clip(p, n, q, 0, r.x, r.x + r.w), q2, 1, r.y, r.y + r.h);
        const SDL_Color white = {255, 255, 255, 255}, faded = {255, 255, 255, (u8)(dim * 255)};
        poly_draw(q2, m, a->bg, r, flat_at, &white);
        if (dim > 0 && a->bg_dim) poly_draw(q2, m, a->bg_dim, r, flat_at, &faded);
    }
    if (i == 0) {   /* Colosseum's: 180deg #480a2d70 0%, #480a2d05 31%, #3f0926aa 100%; 90deg #420a28ac 0%, #420a282e 47%, transparent 80% */
        poly_ramp(p, n, 1, 0, 223, rgba(0x000000, 0x70), rgba(0x000000, 0x05));
        poly_ramp(p, n, 1, 223, 720, rgba(0x000000, 0x05), rgba(0x000000, 0xaa));
        poly_ramp(p, n, 0, 0, 602, rgba(0x000000, 0xac), rgba(0x000000, 0x2e));
        poly_ramp(p, n, 0, 602, 1024, rgba(0x000000, 0x2e), rgba(0x000000, 0x00));
    } else {        /* XD's: 180deg #0a0f2a80 0%, #0a0f2a05 31%, #080b22a8 100%; 270deg #0a0f2a70 0%, #0a0f2a1a 40%, transparent 70% */
        poly_ramp(p, n, 1, 0, 223, rgba(0x000000, 0x80), rgba(0x000000, 0x05));
        poly_ramp(p, n, 1, 223, 720, rgba(0x000000, 0x05), rgba(0x000000, 0xa8));
        poly_ramp(p, n, 0, 1280, 768, rgba(0x000000, 0x70), rgba(0x000000, 0x1a));
        poly_ramp(p, n, 0, 768, 384, rgba(0x000000, 0x1a), rgba(0x000000, 0x00));
    }
}

/* both games' scenes and the line between them, which leans 7% of the width each way (xt at the top, xb at the foot) */
static void stage_backdrop(float split)
{
    const float t = stage_t(split);
    const float xt = 1280.0f * (split + 7.0f) / 100.0f, xb = 1280.0f * (split - 7.0f) / 100.0f;   /* the line at the top, the foot */
    const float left[] = {0, 0, xt, 0, xb, 720, 0, 720}, right[] = {xt, 0, 1280, 0, 1280, 720, xb, 720};
    stage_scene(0, split, t, left, 4);
    stage_scene(1, split, 1 - t, right, 4);
    /* .game-art-edge: 2 px of light, #fff3d6 to #e4dcff, faded in over the top 22% and out over the last 22%, and its
     * drop-shadow(0 0 6px #ffe7b0aa) as a wider, fainter band under it */
    const float stop[] = {0, 0.22f, 0.78f, 1}, alpha[] = {0, 0xd0, 0xd0, 0};
    const unsigned colour[] = {0xfff3d6, 0xfff3d6, 0xe4e4e8, 0xe4e4e8};
    const float dx = xb - xt, len = hypotf(dx, 720), nx = 720 / len, ny = -dx / len;
    for (int pass = 0; pass < 2; pass++) {
        const float half = pass ? 1.0f : 7.0f;
        for (int s = 0; s < 3; s++) {
            const float y0 = 720 * stop[s], y1 = 720 * stop[s + 1], x0 = xt + dx * stop[s], x1 = xt + dx * stop[s + 1];
            const unsigned c0 = pass ? colour[s] : 0xffe7b0, c1 = pass ? colour[s + 1] : 0xffe7b0;
            const float a0 = pass ? alpha[s] : alpha[s] * 0.3f, a1 = pass ? alpha[s + 1] : alpha[s + 1] * 0.3f;
            SDL_Vertex v[4] = {
                {{x0 - nx * half, y0 - ny * half}, rgba(c0, (int)a0), {0, 0}}, {{x0 + nx * half, y0 + ny * half}, rgba(c0, (int)a0), {0, 0}},
                {{x1 + nx * half, y1 + ny * half}, rgba(c1, (int)a1), {0, 0}}, {{x1 - nx * half, y1 - ny * half}, rgba(c1, (int)a1), {0, 0}},
            };
            const int idx[6] = {0, 1, 2, 0, 2, 3};
            SDL_RenderGeometry(ren, NULL, v, 4, idx, 6);
        }
    }
}

/* the games over their sides: each one's logo from the disc (or its name), the gold bar under the chosen one and the
 * Switch pill under the other (.game-tab-state), the chosen one's headline under it */
static void stage_games(float split)
{
    const float t = stage_t(split);
    const int cur = this_game();
    for (int i = 0; i < ld->ngames && i < 2; i++) {
        const LGame* g = &ld->games[i];
        const Art* a = &art[i];
        const float dim = i == 0 ? t : 1 - t;            /* 0 chosen, 1 the other */
        const int alpha = (int)(255 * (1 - 0.22f * dim)); /* .game-tab[aria-pressed="false"] { opacity: .78 } */
        float box[4];
        stage_logo(i, t, box);
        const float cx = box[0], w = box[2], h = box[3], top = box[1] - h / 2;
        if (a->logo) {
            SDL_FRect r = {cx - w / 2, top, w, h};
            if (a->logo_shadow) {
                const float m = 12.0f * w / a->logo_w;   /* (art_shadow's margin, scaled as the logo is) */
                SDL_SetTextureAlphaMod(a->logo_shadow, (Uint8)alpha);
                SDL_RenderCopyF(ren, a->logo_shadow, NULL, &(SDL_FRect){r.x - m, r.y - m + 3, r.w + 2 * m, r.h + 2 * m});
            }
            SDL_SetTextureAlphaMod(a->logo, (Uint8)alpha);
            SDL_RenderCopyF(ren, a->logo, NULL, &r);
            if (dim > 0 && a->logo_dim) { SDL_SetTextureAlphaMod(a->logo_dim, (Uint8)(alpha * dim)); SDL_RenderCopyF(ren, a->logo_dim, NULL, &r); }
            SDL_SetTextureAlphaMod(a->logo, 255);
        } else {   /* .game-tab-art: its name, sized by its box (small, strong, subtitle) */
            spacing = 2.2f; upper = 1;
            text(F_TINY, cx, top + h * 0.12f, 0xffffff, alpha * 85 / 100, CENTER, g->tab_small);
            spacing = 0.6f;
            text(text_width(F_H1, g->tab_strong) <= w ? F_H1 : F_H2, cx, top + h * 0.28f, 0xffffff, alpha, CENTER, g->tab_strong);
            spacing = 1.6f;
            if (g->tab_subtitle[0]) text(F_TINY, cx, top + h * 0.72f, 0xffffff, alpha * 80 / 100, CENTER, g->tab_subtitle);
            spacing = 0; upper = 0;
        }
        /* under it (24 px, 6 px down): the gold bar fading out as the pill fades in */
        const float sy = top + h + 6;
        if (dim < 1) {
            fill_round(cx - 19, sy + 10.5f - 6, 38, 12, 6, 0xffc75a, (int)(0x30 * (1 - dim)));   /* (its glow) */
            fill_round(cx - 19, sy + 10.5f, 38, 3, 1.5f, 0xffc75a, (int)(255 * (1 - dim)));
        }
        if (dim > 0) {
            const float pw = text_width(F_TINY, ld->switch_label) + 22;
            fill_round(cx - pw / 2, sy, pw, 24, 12, 0xffffff, (int)(0x5c * dim));
            fill_round(cx - pw / 2 + 1, sy + 1, pw - 2, 22, 11, 0x28282c, (int)(0x60 * dim));
            fill_round(cx - pw / 2 + 1, sy + 1, pw - 2, 22, 11, 0xffffff, (int)(0x1a * dim));
            text(F_TINY, cx, sy + 3, 0xffffff, (int)(255 * dim), CENTER, ld->switch_label);
        }
        if (i != cur) hit(I_GAME, i, cx - w / 2 - 12, top - 6, w + 24, h + 40);
    }
    /* the headline: only the status line, the logo names the game (#page-home.ready-mode #home-headline) */
    float hl[3];
    stage_headline(t, hl);
    const char* desc = applet_mode ? "Started from the Album: there isn't enough memory for the game. Hold R while starting a game to open the Homebrew Menu, and start the port from there."
                     : disc_problem ? disc_problem : ld->str->ready;
    wrap_center = 1;
    text_wrap(F_BODY, hl[0] - hl[2] / 2, hl[1], hl[2], applet_mode || disc_problem ? 0xffd894 : 0xf4f4f5, 255, desc, 1);
    wrap_center = 0;
}

/* the picker of a launcher with one game: its name, a gold bar under it */
static void draw_games(float x, float y, float split)
{
    const int cur = this_game();
    (void)split;
    for (int i = 0; i < ld->ngames; i++) {
        const LGame* g = &ld->games[i];
        const float w = 230, h = 112, gx = x + i * (w + 14);
        const int on = i == cur;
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
            hit(I_GAME, i, gx, y, w, h);
        }
    }
}

#include "titlepage.h"   /* the start screen with the 3D actors (model/titlemodels.c) */

/* ---------------------------------------------------------------- Play (the launcher's home page) */
static void draw_play(void)
{
    const float split = game_split_now();
    if (draw_title(split)) return;
    if (ld->ngames > 1) stage_backdrop(split);
    else {
        static const float screen[] = {0, 0, 1280, 0, 1280, 720, 0, 720};
        if (art[0].bg) stage_scene(0, 70, 0, screen, 4);
        else fill(0, 0, 1280, 720, ld->pal->backdrop, 255);
    }

    if (ld->ngames <= 1) {
        spacing = 1.7f;
        text(F_SMALL, 40, 96, 0xe4e4e7, 255, LEFT, ld->games[this_game()].title);
        spacing = 0;
        text(F_H1, 38, 120, 0xffffff, 255, LEFT, ld->games[this_game()].name);
        const char* desc = applet_mode ? "Started from the Album: there isn't enough memory for the game. Hold R while starting a game to open the Homebrew Menu, and start the port from there."
                         : disc_problem ? disc_problem : ld->str->ready;
        text_wrap(F_BODY, 40, 184, 640, applet_mode || disc_problem ? 0xffd894 : 0xf4f4f5, 255, desc, 1);
    }

    /* .launch-panel (where switch.json's stage put it for play-stage.js) */
    const LStage* stg = ld->stage_info;
    float pw = stg->play_right - stg->play_left, ph = stg->play_height, x = stg->play_left, y = stg->play_top;
    fill_round(x, y, pw, ph, 14, 0x9a9aa2, 0x7d);
    gradient(x + 1, y + 1, pw - 2, ph - 2, rgba(ld->pal->launch_from, 0xf2), rgba(ld->pal->launch_to, 0xf0), 0);
    float bx = x + 19, by = y + 18, bw = pw - 38, bh = 72;
    int can = !disc_problem && !applet_mode;
    fill_round(bx, by + 4, bw, bh, 11, ld->pal->play_shadow, can ? 255 : 160);
    fill_round(bx, by, bw, bh, 11, ld->pal->play, can ? 255 : 190);
    char label[64]; snprintf(label, sizeof label, "▶  %s", ld->str->play);
    text(F_PLAY, bx + bw / 2, by + 15, ld->pal->play_text, can ? 255 : 170, CENTER, label);
    item(I_PLAY, 0, bx, by, bw, bh, 0);
    if (is_focused(I_PLAY, 0)) focus_ring(bx, by, bw, bh + 4);
    /* (after Play: Play keeps the first focus) */
    if (ld->ngames > 1) stage_games(split);
    else draw_games(1240 - ld->ngames * 244 + 14, 84, split);
    text(F_TINY, 640, y + ph - 26, 0xd4d4d8, 255, CENTER,
         save_files ? (auto_backups ? "Your saves are backed up before each start." : "Back up automatically is off (Saves).") : "No saved game yet.");
}

/* ---------------------------------------------------------------- the sheet pages */


/* a slider's bar, filled to f (0 to 1), its knob there */
static void slider_bar(float x, float cy, float w, float f)
{
    fill_round(x, cy - 3, w, 6, 3, C->toggle_off, 255);
    fill_round(x, cy - 3, w * f, 6, 3, C->toggle_on, 255);
    fill_round(x + w * f - 11, cy - 11, 22, 22, 11, C->toggle_on, 255);
    fill_round(x + w * f - 7, cy - 7, 14, 14, 7, 0xffffff, 255);
}

/* a settings row's control at the right */
#define CTRL_W 300
static void draw_control(const LRow* r, int i, float x, float y, float h, int on)
{
    const LOpt* o = &r->opts[effective(i)];
    float cy = y + h / 2;
    if (r->kind == LK_SWITCH) toggle(x + CTRL_W - 58, cy - 17, !strcmp(o->value, "true"));
    else if (r->kind == LK_TEXT) text_mid(F_LABEL, x + CTRL_W - 8, cy, C->title, 255, RIGHT, row_shown(i));
    else if (r->kind == LK_BUTTON) return;
    else if (r->kind == LK_SELECT) {
        stepper(-1, 0, x, cy - 22, CTRL_W, 44, F_BODY, 16, C->label, o->label, 1, on);
    } else {
        slider_bar(x + 8, cy, CTRL_W - 16, r->nopts > 1 ? (float)effective(i) / (r->nopts - 1) : 0);
    }
}

/* 70 px at least; the wrapped help text sets the height */
static float row_height(const LRow* r, float help_w)
{
    float h = 30 + (r->help[0] ? text_wrap(F_SMALL, 0, 0, help_w, 0, 0, r->help, 0) + 4 : 0);
    const char* note = own_note((int)(r - ld->rows));
    if (note[0]) h += text_wrap(F_SMALL, 0, 0, help_w, 0, 0, note, 0) + 4;
    return fmaxf(70, h + 22);
}

/* ---------------------------------------------------------------- Settings */
/* Search (renderer.js searchSettings): the words typed all have to be in a row's text (its label, help and choices), or in
 * its group's title or its section's name, which keeps the group whole. Every section at once, as on the PC. */
static char set_search[64];
static int keyboard(const char* header, const char* sub, const char* guide, const char* initial, int max, char* out, size_t size);
static int ci_has(const char* hay, const char* word)
{
    const size_t n = strlen(word);
    for (; *hay; hay++) if (!strncasecmp(hay, word, n)) return 1;
    return !n;
}
static int ci_words(const char* text, const char* query)   /* every word of query is in text */
{
    char w[64];
    for (const char* q = query; *q;) {
        while (*q == ' ') q++;
        size_t n = strcspn(q, " ");
        if (!n) break;
        snprintf(w, sizeof w, "%.*s", (int)(n < sizeof w ? n : sizeof w - 1), q);
        if (!ci_has(text, w)) return 0;
        q += n;
    }
    return 1;
}
static int search_hit(int tab, int i)
{
    const LRow* r = &ld->rows[i];
    if (ci_words(TR(ld->tabs[tab].name), set_search) || ci_words(TR(r->group), set_search)) return 1;
    char t[4096];
    size_t n = snprintf(t, sizeof t, "%s %s", TR(r->label), TR(r->help));
    for (int o = 0; o < r->nopts && r->kind != LK_RANGE && n < sizeof t; o++) n += snprintf(t + n, sizeof t - n, " %s", TR(r->opts[o].label));
    return ci_words(t, set_search);
}
static void search_set(const char* q)
{
    snprintf(set_search, sizeof set_search, "%s", q);
    settings_scroll = 0; focus[P_SETTINGS] = 0; in_nav = !set_search[0];
}
static void search_edit(void)
{
    char t[64];
    if (keyboard("Search settings", "Words from a setting's name or text, like shiny, speed or seed", "Search", set_search, 40, t, sizeof t)) search_set(t);
}

/* Sections at the left (230 px), the chosen section's groups and rows at the right, or every row the search keeps (scrolled by
 * settings_scroll). A row held at the Switch's value, or turned off by its parent row, is greyed out but still shown. */
static void draw_settings(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    /* .settings-nav */
    nav_panel(sx, sy, sh, 230);
    text(F_H2, sx + 24, sy + 14, C->text, 255, LEFT, ld->str->settings);
    {   /* the search box (-) */
        const float bx = sx + 12, by = sy + 54, bw = 206, bh = 34;
        framed(bx, by, bw, bh, 9, 1.5f, C->group_line, C->group);
        text(F_SMALL, bx + 12, by + 7, set_search[0] ? C->text : C->muted, 255, LEFT, set_search[0] ? set_search : "Search settings");
        item(I_SET_SEARCH, 0, bx, by, bw, bh, 1);   /* (touch_only: hit() would make it focusable) */
        if (is_focused(I_SET_SEARCH, 0)) focus_ring(bx, by, bw, bh);
    }
    {   /* the sections scroll (nav_first follows the chosen one, a row of the next showing); the hints below have a strip of their own */
        static int nav_first;
        const float list_top = sy + 98, strip = sy + sh - 84;
        const int rows = list_fit(strip - list_top + 8, 49), n = nsections();
        nav_first = list_first(nav_first, subtab, rows, n, 1);
        LIST_EACH(t, nav_first, rows, n)
            nav_entry(I_SUBTAB, t, sx + 12, list_top + (t - nav_first) * 49, 206, 41, t < ld->ntabs ? ld->tabs[t].name : T_tab_manage, NULL, !set_search[0] && t == subtab, !set_search[0] && t == subtab && in_nav && !asking);
        fill(sx + 12, strip, 206, 1, C->row_line, 255);
        text(F_TINY, sx + 26, sy + sh - 78, C->muted, 255, LEFT, "ZL / ZR: sections");
        text(F_TINY, sx + 26, sy + sh - 56, C->muted, 255, LEFT, "-: search settings");
        text(F_TINY, sx + 26, sy + sh - 34, C->muted, 255, LEFT, "Changes count at the next Play.");
    }

    /* the pane: its groups and rows */
    float x = sx + 262, pw = sw - 262 - 28, top = sy + 18, bottom = sy + sh - 14;
    SDL_Rect clip = {(int)(x - 8), (int)top, (int)(pw + 16), (int)(bottom - top)};
    SDL_RenderSetClipRect(ren, &clip);
    /* the rows shown: the section's, or every one the search keeps (list[k]: a row, tab_of[k]: its section) */
    static short list[1024], tab_of[1024];
    int nl = 0;
    static int man_shown;   /* the Manage game section scans again each time it is arrived at */
    if (!set_search[0] && subtab == ld->ntabs) {
        if (!man_shown) man_enter();
        man_shown = 1;
        draw_manage(x, top, pw);
        SDL_RenderSetClipRect(ren, NULL);
        return;
    }
    man_shown = 0;
    if (set_search[0]) {
        for (int t = 0; t < ld->ntabs; t++)
            for (int k = 0; k < ld->tabs[t].n && nl < 1024; k++)
                if (search_hit(t, ld->tabs[t].first + k)) { list[nl] = (short)(ld->tabs[t].first + k); tab_of[nl++] = (short)t; }
    } else {
        for (int k = 0; k < ld->tabs[subtab].n && nl < 1024; k++) { list[nl] = (short)(ld->tabs[subtab].first + k); tab_of[nl++] = (short)subtab; }
    }
    float y = top + 8 - settings_scroll, help_w = pw - CTRL_W - 72;
    const char* group = NULL;
    int group_tab = -1;
    float gy = 0;
    if (!nl) text(F_BODY, x + 20, y + 20, C->muted, 255, LEFT, "No settings match. Try another word, like \"shiny\", \"speed\" or \"seed\".");
    for (int k = 0; k < nl; k++) {
        int i = list[k];
        const LRow* r = &ld->rows[i];
        if (!group || group_tab != tab_of[k] || strcmp(group, r->group)) {
            if (group) y += 10;
            group = r->group; group_tab = tab_of[k];
            char gt[200];
            if (set_search[0]) snprintf(gt, sizeof gt, "%s  /  %s", TR(ld->tabs[tab_of[k]].name), TR(group)); else snprintf(gt, sizeof gt, "%s", group);
            group_title(x, y + 10, gt);
            y += 36;
            float gh = 0;   /* the group's card: as tall as its rows */
            for (int m = k; m < nl && tab_of[m] == group_tab && !strcmp(ld->rows[list[m]].group, group); m++) gh += row_height(&ld->rows[list[m]], help_w);
            group_box(x, y, pw, gh);
            gy = y;
        }
        float h = row_height(r, help_w);
        if (y > gy + 1) fill(x + 18, y, pw - 36, 1, C->row_line, 255);
        int on = !in_nav && is_focused(I_ROW, i);
        if (on) fill_round(x + 4, y + 3, pw - 8, h - 6, 9, C->nav, 255);
        text(F_LABEL, x + 20, y + 13, C->label, 255, LEFT, r->label);
        if (r->kind == LK_RANGE) text(F_LABEL, x + 30 + text_width(F_LABEL, r->label), y + 13, C->title, 255, LEFT, r->opts[effective(i)].label);
        if (r->help[0]) text_wrap(F_SMALL, x + 20, y + 43, help_w, C->muted, 255, r->help, 1);
        const char* note = own_note(i);
        if (note[0]) text_wrap(F_SMALL, x + 20, y + 43 + (r->help[0] ? text_wrap(F_SMALL, 0, 0, help_w, 0, 0, r->help, 0) + 4 : 0),
                               help_w, C->title, 255, note, 1);
        draw_control(r, i, x + pw - CTRL_W - 20, y, h, on);
        if (held(i) || !dep_on(i)) fill(x + 2, y + 1, pw - 4, h - 2, C->group, 150);   /* greyed out: the Switch's value, or a row its parent turns off */
        item(I_ROW, i, x, y, pw, h, 0);
        if (on) focus_ring(x + 4, y + 3, pw - 8, h - 6);
        y += h;
    }
    SDL_RenderSetClipRect(ren, NULL);
    rz_draw();   /* (randpage.h: the spoiler list over it) */
}

/* ---------------------------------------------------------------- Customize
 * The model on the left (42% of the sheet, hero_preview_draw); at the right the story hero buttons, the hero and region
 * steppers, the colour and Reset / Copy / Paste. Every change is flushed by hc_flush at the end of the frame. */
static void draw_customize(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    float stage_x = sx + 24, stage_y = sy + 22, stage_w = (sw - 64) * 0.42f, stage_h = sh - 44;
    hero_preview_draw(stage_x, stage_y, stage_w, stage_h);
    text(F_TINY, stage_x + stage_w / 2, stage_y + stage_h - 24, C->muted, 255, CENTER,
         "Right stick turns the model · press it to reset");

    float x = stage_x + stage_w + 36, w = sx + sw - 32 - x, y = sy + 22;
    text(F_H2, x, y, C->text, 255, LEFT, "Player colors");
    static int imp_loaded;
    if (!imp_loaded) { imp_selected_load(); imp_loaded = 1; }
    button(I_IMP_OPEN, 0, x + w - 290, y - 4, 290, 40, imp_selected_[0] ? "Playing: your own" : "Your own characters", 1);
    y += 44;
    const int story_row = hero_story_row();
    const int story_selected = imp_selected_[0] ? -1 : hero_story_selected();   /* (an imported character plays then) */
    const int story_option = hero_story_option(hero_color_hero);
    char story_label[96];
    if (story_option >= 0)
        snprintf(story_label, sizeof story_label, TRF("%s the story as %s"),
                 story_selected == hero_color_hero ? TR("You play") : TR("Play"), TR(colo_hero_colors[hero_color_hero].label));
    else
        snprintf(story_label, sizeof story_label, TRF("Story hero selection unavailable"));
    const float clear_w = 220;
    const float story_w = story_selected >= 0 ? w - clear_w - 10 : w;
    if (hero_appearance(hero_color_hero))   /* (never played as: the PC page's note in the story buttons' place) */
        text_wrap(F_SMALL, x, y, w, C->muted, 255, colo_hero_colors[hero_color_hero].vehicle
            ? "The motorcycle's colours apply the next time you launch the game. Reset restores its original colours."
            : "Rui's colours apply the next time you launch the game. Reset restores her original colours.", 1);
    else
        button(I_HERO_COLOR_STORY, 0, x, y, story_w, 44, story_label,
               story_row >= 0 && story_option >= 0 && story_selected != hero_color_hero);
    if (story_selected >= 0 && !hero_appearance(hero_color_hero))
        button(I_HERO_COLOR_STORY_CLEAR, 0, x + w - clear_w, y, clear_w, 44, T_customize_story_clear,
               hero_story_option(-1) >= 0);
    y += 60;
    group_title(x, y, "Hero");
    y += 24;
    button(I_HERO_COLOR_HERO, -1, x, y, 56, 44, "<", hero_color_count() > 1);
    text(F_LABEL, x + w / 2, y + 10, C->label, 255, CENTER, colo_hero_colors[hero_color_hero].label);
    button(I_HERO_COLOR_HERO, 1, x + w - 56, y, 56, 44, ">", hero_color_count() > 1);
    y += 56;
    group_title(x, y, "Color region");
    y += 24;
    const ColoHeroColorHero* hero = &colo_hero_colors[hero_color_hero];
    button(I_HERO_COLOR_REGION, -1, x, y, 56, 44, "<", hero->nregions > 1);
    text(F_LABEL, x + w / 2, y + 10, C->label, 255, CENTER, hero->regions[hero_color_region].label);
    button(I_HERO_COLOR_REGION, 1, x + w - 56, y, 56, 44, ">", hero->nregions > 1);
    y += 60;
    const uint8_t* rgb = hero_color_current();
    char hex[16];
    snprintf(hex, sizeof hex, "#%02X%02X%02X", rgb[0], rgb[1], rgb[2]);
    fill_round(x + 60, y, 62, 50, 10, (unsigned)rgb[0] << 16 | (unsigned)rgb[1] << 8 | rgb[2], 255);
    text(F_LABEL, x + 144, y + 12, C->label, 255, LEFT, hex);
    button(I_HERO_COLOR_EDIT, 0, x + w - 254, y, 254, 50, "Type a hex color", 1);
    y += 62;
    hc_draw(x, y, w);
    y += 108;
    button(I_HERO_COLOR_RESET, 0, x + w - 400, y, 190, 42, "Reset region", hero_color_choice[hero_color_hero][hero_color_region].set);
    int has_custom = 0;
    for (int r = 0; r < (int)hero->nregions; r++) has_custom |= hero_color_choice[hero_color_hero][r].set;
    button(I_HERO_COLOR_RESET_ALL, 0, x + w - 200, y, 200, 42, "Reset this hero", has_custom);
    button(I_HC_COPY, 0, x, y, 110, 42, "Copy", has_custom);   /* (the PC's Copy and Paste, through a file: hero-colors-preset.txt) */
    button(I_HC_PASTE, 0, x + 120, y, 110, 42, "Paste", 1);
    if (!colo_hero_colors[hero_color_hero].vehicle)
        button(I_HERO_ANIM, 0, stage_x + 14, stage_y + 14, 130, 40, hero_stage.paused ? "Play" : T_customize_play, hero_preview_model != NULL);
    if (!colo_hero_colors[hero_color_hero].vehicle) {   /* the Motion list: the motions the hero's own model has clips for */
        int more = 0;
        for (int k = 1; k < NHERO_MOTIONS; k++) more += hero_motion_has(k);
        const float my = stage_y + stage_h - 66;
        button(I_HERO_MOTION, -1, stage_x + 14, my, 50, 40, "<", more > 0);
        stepper(I_HERO_MOTION_OPEN, 0, stage_x + 70, my, stage_w - 140, 40, F_SMALL, 12, C->label, HERO_MOTIONS[hero_motion].label, 0, 0);   /* (A or a tap opens the menu) */
        button(I_HERO_MOTION, 1, stage_x + stage_w - 64, my, 50, 40, ">", more > 0);
    }
    if (hero_motion_menu) {   /* the menu: every motion this hero has, the current one filled */
        nitems = 0;
        const float mw = 420, mh = 70 + NHERO_MOTIONS * 36, mx = (1280 - mw) / 2, my0 = (720 - mh) / 2;
        modal(mx, my0, mw, mh);
        text(F_H2, mx + 28, my0 + 18, C->text, 255, LEFT, "Animation");
        int row = 0;
        for (int k = 0; k < NHERO_MOTIONS; k++) {
            if (!hero_motion_has(k)) continue;
            const float ry = list_row(I_HERO_MOTION_PICK, k, mx + 14, my0 + 56, mw - 28, 36, row++, 0, k == hero_motion, 0);
            text(F_LABEL, mx + 40, ry + 6, C->label, 255, LEFT, HERO_MOTIONS[k].label);
        }
    }
    if (imp_open_) imp_draw();
    hc_flush(0);
}

#include "gcipage.h"   /* the Saves page's Import / Export tab (a Dolphin .gci) */

/* ---------------------------------------------------------------- Saves */
/* a save's time as the game's list shows it (the card's file time, read as the game's list reads it) */
static void slot_time(long long t, char* out, size_t n)
{
    time_t tt = (time_t)t; struct tm tm;
    if (t > 0 && gmtime_r(&tt, &tm) && strftime(out, n, "%Y-%m-%d %H:%M", &tm)) return;
    snprintf(out, n, "%s", "");
}

/* the PC's Your saves group: the saves, which one plays next, Play this save, Delete, Start a new save */
static void draw_slots(float x, float y, float w, float bottom)
{
    group_title(x, y, "Your saves");
    y += 26;
    const float rh = 74, gh = 66 + SLOT_ROWS * rh + 6;
    group_box(x, y, w, gh);
    text_wrap(F_SMALL, x + 20, y + 14, w - 40, C->muted, 255,
              "Keep more than one game. In the game, New Game asks where to save the new game, and Continue asks which save to play.", 1);
    if (sslot_first > nsslots - SLOT_ROWS) sslot_first = nsslots - SLOT_ROWS;
    if (sslot_first < 0) sslot_first = 0;
    for (int k = 0; k < SLOT_ROWS && sslot_first + k < nsslots; k++) {
        const int i = sslot_first + k;
        const SaveSlot* s = &sslots[i];
        const float ry = y + 66 + k * rh;
        if (k) fill(x + 18, ry, w - 36, 1, C->row_line, 255);
        if (s->active) fill_round(x + 6, ry + 3, w - 12, rh - 6, 9, C->tab_active_bg, 255);
        char num[8], line[400], when[40];
        snprintf(num, sizeof num, "%d", s->n);
        fill_round(x + 22, ry + 17, 40, 40, 20, s->active ? C->toggle_on : C->group_line, 255);
        text(F_LABEL, x + 42, ry + 24, s->active ? 0xffffff : C->label, 255, CENTER, num);
        if (s->trainer[0]) snprintf(line, sizeof line, "%s", s->trainer); else snprintf(line, sizeof line, TRF("Save %d"), s->n);
        const char* name = s->has_save ? line : "New save";
        const char* badge = s->has_save ? "Plays next" : "Next New Game";
        text(F_LABEL, x + 78, ry + 12, C->label, 255, LEFT, name);
        if (s->active) pill(x + 78 + text_width(F_LABEL, name) + 22 + text_width(F_TINY, badge) + 22, ry + 12, badge);
        slot_time(s->saved, when, sizeof when);
        if (s->has_save) snprintf(line, sizeof line, TRF("Save %d%s%s%s%s"), s->n, when[0] ? TR(" · saved ") : "", when, s->detail[0] ? " · " : "", s->detail);
        else snprintf(line, sizeof line, TRF("Save %d · empty: the next New Game saves here"), s->n);
        text(F_SMALL, x + 78, ry + 44, C->muted, 255, LEFT, line);
        if (s->has_save) button(I_SLOT_DEL, i, x + w - 20 - 120, ry + 14, 120, 46, "Delete", 1);
        if (!s->active && s->has_save) button(I_SLOT_USE, i, x + w - 20 - 120 - 10 - 170, ry + 14, 170, 46, "Play this save", 1);
    }
    if (nsslots > SLOT_ROWS) {
        char more[80];
        snprintf(more, sizeof more, TRF("%d-%d of %d"), sslot_first + 1, sslot_first + SLOT_ROWS > nsslots ? nsslots : sslot_first + SLOT_ROWS, nsslots);
        text(F_TINY, x + w - 20, y + 20, C->muted, 255, RIGHT, more);
    }
    y += gh + 14;
    int can_new = 1;
    for (int i = 0; i < nsslots; i++) if (sslots[i].active && !sslots[i].has_save) can_new = 0;   /* (the next New Game already saves on an empty one) */
    button(I_SLOT_NEW, 0, x, y, 250, 46, "Start a new save", can_new);
    (void)bottom;
}

/* Your saves / Backups tabs. Backups: the card, Back up saves, the restore picker and the automatic-backup switch, in one group box. */
static void draw_saves(void)
{
    float sx, sy, sw, sh;
    page_head(&sx, &sy, &sw, &sh, ld->str->saves_title, ld->str->saves_intro);
    float x = sx + 40, w = sw - 80, y = sy + 26;
    tabs(I_SAVES_VIEW, (const char* const[]){"Your saves", "Backups", "Import / Export"}, 3, saves_view, x + w, y - 4, 160, 1, 20, 7);
    y += 92;
    if (saves_view == 0) { draw_slots(x, y, w, sy + sh); return; }
    if (saves_view == 2) { draw_gci(x, y, w, sy + sh); return; }
    group_title(x, y, ld->str->saved_games);
    y += 26;
    float gh = 92 + 86 + 110;
    group_box(x, y, w, gh);
    /* the card, and Back up saves */
    char v[200];
    text(F_SMALL, x + 20, y + 16, C->muted, 255, LEFT, SAVES);
    if (save_files) snprintf(v, sizeof v, TRF("%d memory card file%s, %d KB"), save_files, save_files == 1 ? "" : "s", (save_bytes + 1023) / 1024);
    else snprintf(v, sizeof v, TRF("No memory card files yet."));
    text(F_BODY, x + 20, y + 46, C->label, 255, LEFT, v);
    button(I_BACKUP, 0, x + w - 20 - 220, y + 22, 220, 46, ld->str->backup_saves, 1);
    fill(x + 18, y + 92, w - 36, 1, C->row_line, 255);
    /* Restore a backup: the list, and Restore backup */
    float ry = y + 92;
    text(F_LABEL, x + 20, ry + 30, C->label, 255, LEFT, ld->str->restore_pick);
    float lx = x + 260, lw = w - 260 - 20 - 220 - 16;
    if (!nbackups) framed(lx, ry + 20, lw, 46, 9, 1.5f, C->group_line, C->nav);
    if (nbackups) {
        const Backup* b = &backups[backup_pick];
        char t[64]; backup_time(b, t, sizeof t);
        snprintf(v, sizeof v, TRF("%s · %s · %d files"), t, reason_label(b->reason), b->count);
        stepper(I_PICK, 0, lx, ry + 20, lw, 46, F_BODY, 14, C->label, v, 1, 0);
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
    snprintf(backups_line, sizeof backups_line, TRF("Backups: %s/backups, in the launcher's own format (they restore on a PC too)."), DIR_);
    text(F_SMALL, x, sy + sh - 40, C->muted, 255, LEFT, backups_line);
}

/* ---------------------------------------------------------------- Jukebox (the launcher's Jukebox page)
 * The game's songs from the disc (jukebox.c), made on a thread of their own (a Colosseum song takes a moment) and played
 * through SDL's audio. The list is read once the page is first opened; a song is made when it is picked. */
static pthread_t jb_thread;
static pthread_mutex_t jb_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t jb_cv = PTHREAD_COND_INITIALIZER;
static int jb_thread_on, jb_quit;
static int jb_state;              /* 0 not read, 1 reading, 2 ready, -1 failed (jb_why) */
static char jb_why[200], jb_iso[512];
static const JbTrack* jb_list; static int jb_n;
static int jb_want = -1;          /* the track asked for, until the thread takes it */
static int jb_making = -1;        /* the track being made */
static JbSong jb_song;            /* the one playing (the audio callback's, under SDL_LockAudioDevice) */
static int jb_playing = -1, jb_paused, jb_loop = 1, jb_ended;
static long long jb_pos, jb_seek_to = -1;   /* jb_seek_to: the frame asked for in the playing song (jb_audio goes there) */
static double jb_start_at = -1;   /* the next song made starts at that second (jb_seek), -1: its start */
static float jb_gain = 1;         /* the callback's: down and up again around a seek, so it doesn't click */
static int jb_volume = 100;       /* the Jukebox's own, 0 to 100 (jukeboxpage.h keeps it) */
static SDL_AudioDeviceID jb_dev;
static int jb_dev_rate, jb_audio_up;
static int jb_sel, jb_first, jb_rows = 1, jb_autoplay = -1;   /* jb_sel, jb_first: places in the tab's list (jb_view) */
/* The page's three tabs, as the PC's (jukebox-page.js): Music, Sound effects, Favorites; the tab's tracks are jb_view
 * (indexes into jb_list). The favorites are the player's, each game's own (jukebox-favorites.txt: a sound id a line). */
static int jb_tab;
static int* jb_view; static int jb_vn, jb_vcap;
static const char** jb_vname;     /* each one's shown name, in the launcher's language */
static int jb_stale = 1;          /* the tab's list must be made again: what it shows or its order changed */
static char jb_query[48];         /* the search, jb_plain'ed when compared; "" none */
static int jb_sort;               /* JB_SORT_* (jukebox.h) */
static int jb_fav[512], jb_nfav, jb_fav_loaded;
static int jb_visual_on = 1;
enum { JB_VIS_BANDS = 24 };
static float jb_visual_bands[JB_VIS_BANDS];
/* the album: whose disc the page plays (-1: the launcher's own game; the favorites are that game's too) */
static int jb_album = -1, jb_album_want = -1;
static int jb_shuffle, jb_advance;   /* jb_advance: on to the next song at the end (jb_loop off) */
enum { JB_HIST = 32 };
static int jb_hist[JB_HIST], jb_nhist;   /* shuffle's way back: track indexes */
static int jb_album_shown(void) { return jb_album < 0 ? this_game() : jb_album; }
/* game i's folder: its NRO's (as art_load) */
static void jb_album_dir(int i, char* out, size_t n)
{
    snprintf(out, n, "%s", ld->games[i].nro);
    char* slash = strrchr(out, '/');
    if (slash) *slash = 0;
}
static const char* jb_favfile(void)
{
    static char file[400];
    if (jb_album_shown() == this_game()) return gpath("/jukebox-favorites.txt");
    char dir[320];
    jb_album_dir(jb_album_shown(), dir, sizeof dir);
    snprintf(file, sizeof file, "%s/jukebox-favorites.txt", dir);
    return file;
}

static int jb_is_fav(int sound) { for (int i = 0; i < jb_nfav; i++) if (jb_fav[i] == sound) return 1; return 0; }
static void jb_fav_load(void)
{
    jb_nfav = 0; jb_fav_loaded = 1;
    FILE* f = fopen(jb_favfile(), "r");
    jb_stale = 1;
    if (!f) return;
    char l[32];
    while (jb_nfav < 512 && fgets(l, sizeof l, f)) { const int v = atoi(l); if (v > 0 && !jb_is_fav(v)) jb_fav[jb_nfav++] = v; }
    fclose(f);
}
static void jb_fav_toggle(int index)
{
    if (index < 0 || index >= jb_n) return;
    const int sound = jb_list[index].sound;
    int k = -1;
    for (int i = 0; i < jb_nfav; i++) if (jb_fav[i] == sound) k = i;
    if (k >= 0) { memmove(jb_fav + k, jb_fav + k + 1, sizeof *jb_fav * (size_t)(jb_nfav - k - 1)); jb_nfav--; }
    else if (jb_nfav < 512) jb_fav[jb_nfav++] = sound;
    jb_stale = 1;
    char t[512 * 8] = ""; size_t n = 0;
    for (int i = 0; i < jb_nfav; i++) n += (size_t)snprintf(t + n, sizeof t - n, "%d\n", jb_fav[i]);
    if (!write_file(jb_favfile(), t)) colo_log("launcher: cannot write the jukebox favorites\n");
    say(k >= 0 ? "%s: taken out of the favorites." : "%s: added to the favorites.", jb_list[index].name);
}
/* the tab's tracks that the search keeps, in the order chosen (each frame; made again only when something changed) */
/* every word of the search (jb_plain'ed) is in the name; a space the keyboard left at the end doesn't count */
static int jb_has_words(const char* name, const char* want)
{
    char plain[256];
    jb_plain(name, plain, sizeof plain);
    for (const char* w = want; *w;) {
        char word[96];
        const size_t n = strcspn(w, " ");
        snprintf(word, sizeof word, "%.*s", (int)n, w);
        if (n && !strstr(plain, word)) return 0;
        w += n + (w[n] == ' ');
    }
    return 1;
}
static void jb_view_make(void)
{
    if (!jb_fav_loaded) jb_fav_load();
    if (!jb_stale) return;
    if (jb_vcap < jb_n) {
        int* v = realloc(jb_view, sizeof *v * (size_t)jb_n); if (v) jb_view = v;
        const char** m = realloc(jb_vname, sizeof *m * (size_t)jb_n); if (m) jb_vname = m;
        if (!v || !m) { jb_vn = 0; return; }
        jb_vcap = jb_n;
    }
    char want[96];
    jb_plain(jb_query, want, sizeof want);
    jb_stale = jb_vn = 0;
    for (int i = 0; i < jb_n; i++) {
        const JbTrack* t = &jb_list[i];
        if (!(jb_tab == 2 ? jb_is_fav(t->sound) : jb_tab == 1 ? t->is_sfx : !t->is_sfx)) continue;
        const char* name = TR(t->name);
        if (!jb_has_words(name, want) && !jb_has_words(t->name, want)) continue;   /* (its English name finds it too) */
        jb_vname[jb_vn] = name; jb_view[jb_vn++] = i;
    }
    jb_sort_view(jb_list, jb_view, jb_vname, jb_vn, jb_sort);
}
static int jb_at(int place) { return place >= 0 && place < jb_vn ? jb_view[place] : -1; }   /* a place's track */
static void jb_tab_set(int tab)
{
    if (tab == jb_tab) return;
    jb_tab = tab; jb_sel = jb_first = 0; jb_stale = 1;
}
/* the song being made is given up: another was picked, or it was stopped (jb_mu held) */
static void jb_give_up(void) { if (jb_making >= 0) __atomic_store_n(&jb_cancel, 1, __ATOMIC_RELEASE); }

/* SDL's audio thread: copies the song's 16-bit stereo PCM, loops between loop_start and loop_end when asked, plays silence when
 * paused or ended. jb_pos and jb_song are shared with the UI thread under SDL_LockAudioDevice. */
#include "audiothread.h"
#include "playfade.h"   /* Play's fade: picture and sound down together, the leaving's work behind it */
#include "crymix.h"   /* the Pokédex's cries, mixed into the Jukebox's sound */

static void jb_audio(void* user, Uint8* stream, int len)
{
    audio_thread_settle();   /* (ui/audiothread.h) */
    (void)user;
    int16_t* out = (int16_t*)stream;
    const int frames = len / 4;
    const float step = 1.f / (0.025f * (jb_dev_rate > 0 ? jb_dev_rate : 32000)), volume = jb_volume / 100.f;
    for (int i = 0; i < frames; i++) {
        if (!jb_song.pcm || jb_paused || jb_ended) { out[i * 2] = out[i * 2 + 1] = 0; continue; }
        if (jb_seek_to >= 0) { jb_gain -= step; if (jb_gain <= 0 || jb_pos >= jb_song.frames) { jb_gain = 0; jb_pos = jb_seek_to; jb_seek_to = -1; } }
        else if (jb_gain < 1) jb_gain = fminf(1, jb_gain + step);
        if (jb_loop && jb_song.loop_end > 0 && jb_pos >= jb_song.loop_end) jb_pos = jb_song.loop_start;
        if (jb_pos >= jb_song.frames) { jb_ended = 1; out[i * 2] = out[i * 2 + 1] = 0; continue; }
        const float g = jb_gain * volume;
        out[i * 2] = (int16_t)(jb_song.pcm[jb_pos * 2] * g); out[i * 2 + 1] = (int16_t)(jb_song.pcm[jb_pos * 2 + 1] * g);
        jb_pos++;
    }
    cry_mix(out, frames, jb_dev_rate);
    pf_audio(out, frames, jb_dev_rate);   /* (Play's fade) */
}

static void title_music_yield(void);   /* (ui/titlemusic.h: one audio device at a time) */

/* a song made: played from its start (the device opened again at its rate when that differs) */
static void jb_start(JbSong* song, int index)
{
    title_music_yield();
    cry_release();
    if (!jb_audio_up) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { say("No sound: %s", SDL_GetError()); free(song->pcm); return; }
        jb_audio_up = 1;
    }
    if (jb_dev && jb_dev_rate != song->rate) { SDL_CloseAudioDevice(jb_dev); jb_dev = 0; }
    if (!jb_dev) {
        SDL_AudioSpec want = {0}, have;
        want.freq = song->rate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512; want.callback = jb_audio;
        jb_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
        if (!jb_dev) { say("No sound: %s", SDL_GetError()); free(song->pcm); return; }
        jb_dev_rate = song->rate;
    }
    SDL_LockAudioDevice(jb_dev);
    free(jb_song.pcm);
    jb_song = *song; jb_pos = 0; jb_seek_to = -1; jb_gain = 1; jb_paused = 0; jb_ended = 0; jb_playing = index;
    if (jb_start_at >= 0) { jb_pos = (long long)(jb_start_at * song->rate); jb_start_at = -1; }
    SDL_UnlockAudioDevice(jb_dev);
    SDL_PauseAudioDevice(jb_dev, 0);
}

/* locks the device so the audio callback never reads PCM that is being freed */
static void jb_stop(void)
{
    pthread_mutex_lock(&jb_mu);
    if (jb_making == jb_playing) jb_give_up();   /* (the rest of it isn't wanted) */
    pthread_mutex_unlock(&jb_mu);
    if (jb_dev) SDL_LockAudioDevice(jb_dev);
    free(jb_song.pcm); memset(&jb_song, 0, sizeof jb_song);
    jb_playing = -1; jb_pos = 0; jb_seek_to = -1;
    if (jb_dev) SDL_UnlockAudioDevice(jb_dev);
}


/* ---- Jukebox: worker thread and transport ---- */
/* A song's part, or the whole of it, made by the worker: the first is started, each longer one takes over where the song is.
 * Nothing when another was picked meanwhile, or this one was stopped. The song's pcm is the player's now, or freed. */
typedef struct { int index, started; u64 t0; double heard; } JbMaking;
static void jb_made(void* user, JbSong* song)
{
    JbMaking* m = user;
    pthread_mutex_lock(&jb_mu);
    const int unwanted = jb_cancel || (jb_want >= 0 && jb_want != m->index);
    pthread_mutex_unlock(&jb_mu);
    if (unwanted || (m->started && jb_playing != m->index)) { free(song->pcm); return; }
    if (!m->started) {
        m->started = 1;
        m->heard = armTicksToNs(armGetSystemTick() - m->t0) / 1e9;
        jb_start(song, m->index);
        return;
    }
    SDL_LockAudioDevice(jb_dev);
    free(jb_song.pcm);
    jb_song = *song;
    if (jb_ended) { jb_ended = 0; }   /* (the part before ran out) */
    SDL_UnlockAudioDevice(jb_dev);
}
/* The jukebox worker (state guarded by jb_mu): reads the disc's song list, then renders the wanted song off the UI thread.
 * A long song plays its first seconds at once; longer parts, then the whole song take over as they are made. */
static void* jb_worker(void* arg)
{
    (void)arg;
#ifdef __SWITCH__
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);   /* (made beside the drawing, not on its core: ui/audiothread.h) */
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x30);
#endif
    pthread_mutex_lock(&jb_mu);
    while (!jb_quit) {
        if (jb_state == 1) {
            char iso[512]; snprintf(iso, sizeof iso, "%s", jb_iso);
            pthread_mutex_unlock(&jb_mu);
            char why[200] = "";
            const u64 t0 = armGetSystemTick();
            const int n = jb_load(iso, why, sizeof why);
            int count = 0; const JbTrack* list = jb_tracks(&count);
            colo_log("launcher: jukebox: %d songs from %s in %.1f s%s%s\n", n, iso, armTicksToNs(armGetSystemTick() - t0) / 1e9, n < 0 ? ": " : "", n < 0 ? why : "");
            pthread_mutex_lock(&jb_mu);
            if (n < 0) { jb_state = -1; snprintf(jb_why, sizeof jb_why, "%s", why); }
            else { jb_state = 2; jb_list = list; jb_n = count; }
            continue;
        }
        if (jb_state == 2 && jb_want >= 0 && jb_want < jb_n && jb_making < 0) {
            const int index = jb_want;
            jb_want = -1; jb_making = index;
            __atomic_store_n(&jb_cancel, 0, __ATOMIC_RELEASE);
            const JbTrack t = jb_list[index];
            pthread_mutex_unlock(&jb_mu);
            JbMaking m = { .index = index, .t0 = armGetSystemTick() };
            JbSong song; char why[200] = "";
            const int ok = jb_render_parts(t.sound, jb_made, &m, &song, why, sizeof why);
            const double took = armTicksToNs(armGetSystemTick() - m.t0) / 1e9;
            if (ok) jb_made(&m, &song);
            pthread_mutex_lock(&jb_mu);
            const int stopped = jb_cancel;
            if (!ok && !stopped) snprintf(jb_why, sizeof jb_why, "%s: %s", t.name, why);
            pthread_mutex_unlock(&jb_mu);
            if (ok) colo_log("launcher: jukebox: %s (sound %d) heard after %.2f s, made in %.2f s, %d frames at %d Hz\n", t.name, t.sound, m.heard, took, song.frames, song.rate);
            else colo_log("launcher: jukebox: %s (sound %d) %s after %.2f s%s%s\n", t.name, t.sound, stopped ? "given up" : "failed", took, stopped ? "" : ": ", stopped ? "" : why);
            pthread_mutex_lock(&jb_mu);
            jb_making = -1;
            continue;
        }
        pthread_cond_wait(&jb_cv, &jb_mu);
    }
    pthread_mutex_unlock(&jb_mu);
    return NULL;
}

static void jb_wake(void) { pthread_cond_signal(&jb_cv); }

/* the page opened: the disc's list read, once (again after a game switch) */
static void jb_open(void)
{
    pthread_mutex_lock(&jb_mu);
    jb_stale = 1;   /* (another disc, or the names in another language) */
    if (!jb_thread_on) { jb_quit = 0; jb_thread_on = pthread_create(&jb_thread, NULL, jb_worker, NULL) == 0; }
    if (jb_state == 0) {
        const char* bad = NULL;
        if (jb_album_shown() == this_game()) {
            if (disc_problem || !disc[0]) bad = disc_problem ? disc_problem : "No game disc in the game's folder.";
            else snprintf(jb_iso, sizeof jb_iso, "%s", disc);
        } else {
            char dir[320];
            jb_album_dir(jb_album_shown(), dir, sizeof dir);
            if (!disc_in(dir, jb_iso, sizeof jb_iso)) bad = "No game disc in that game's folder.";
        }
        if (bad) { jb_state = -1; snprintf(jb_why, sizeof jb_why, "%s", bad); }
        else { jb_state = 1; jb_why[0] = 0; }
    }
    pthread_mutex_unlock(&jb_mu);
    jb_wake();
}

/* A on a song: starts it, or pauses / restarts it when it is the one playing; the worker makes the sound. */
static void jb_pick(int index)
{
    pthread_mutex_lock(&jb_mu);
    if (jb_state == 2 && index >= 0 && index < jb_n) {
        /* (the device may have gone to the title music since the song ended: then it is made and started anew) */
        if (index == jb_playing && jb_song.pcm && jb_dev) { if (jb_ended) { jb_pos = 0; jb_ended = 0; jb_paused = 0; } else jb_paused = !jb_paused; }
        else { jb_want = index; jb_start_at = -1; jb_why[0] = 0; if (jb_making != index) jb_give_up(); }
    }
    pthread_mutex_unlock(&jb_mu);
    jb_wake();
}

/* everything let go: the launcher closing (the game wants the audio), or the other game chosen (its own disc) */
static void jb_close(int keep_thread)
{
    pthread_mutex_lock(&jb_mu);
    jb_want = -1; jb_give_up();
    if (!keep_thread) jb_quit = 1;
    pthread_mutex_unlock(&jb_mu);
    jb_wake();
    if (!keep_thread && jb_thread_on) { pthread_join(jb_thread, NULL); jb_thread_on = 0; }
    else while (1) { pthread_mutex_lock(&jb_mu); const int busy = jb_making >= 0 || jb_state == 1; pthread_mutex_unlock(&jb_mu); if (!busy) break; svcSleepThread(10000000); }
    jb_stop();
    if (jb_dev) { SDL_CloseAudioDevice(jb_dev); jb_dev = 0; jb_dev_rate = 0; }
    if (!keep_thread && jb_audio_up) { SDL_QuitSubSystem(SDL_INIT_AUDIO); jb_audio_up = 0; }
    pthread_mutex_lock(&jb_mu);
    jb_unload(); jb_list = NULL; jb_n = 0; jb_state = 0; jb_sel = 0; jb_first = 0; jb_why[0] = 0; jb_vn = 0; jb_fav_loaded = 0;
    jb_album = jb_album_want = -1; jb_nhist = 0;
    pthread_mutex_unlock(&jb_mu);
}

/* why: on the console (2026-12-22, A/B runs) the title had 35-100 ms frames in its first ~1.2 s, one main-thread stall of
 * ~300 ms between two frames (gldk's present times), and mapbg's late-frame line could not say what the frame did. Each
 * turn of the main loop is now cut into steps (frame_step: the time since the step before), and a frame that took over
 * 34 ms says which of them took 2 ms or more ("launcher: a slow frame"), at most 32 lines a run. Log only. */
static Uint64 fstep_at;
static int fstep_n, fstep_told;
static struct { const char* what; float ms; } fstep[40];   /* (mapbg_draw adds 5 parts for each place, the loop 6) */
static void frame_step(const char* what)
{
    const Uint64 t = SDL_GetPerformanceCounter();
    if (fstep_at && fstep_n < 40) { fstep[fstep_n].what = what; fstep[fstep_n].ms = (float)((t - fstep_at) * 1000.0 / SDL_GetPerformanceFrequency()); fstep_n++; }
    fstep_at = t;
}
/* after the present: the frame's steps said when it was slow, then a new frame */
static void frame_done(void)
{
    frame_step("present");
    float total = 0;
    for (int i = 0; i < fstep_n; i++) total += fstep[i].ms;
    if (total > 34 && fstep_told < 160) {   /* (160: the title's start alone took 30, the pages after it went unlogged) */
        fstep_told++;
        char l[700]; int o = snprintf(l, sizeof l, "launcher: a slow frame: %.0f ms (", total), any = 0;
        for (int i = 0; i < fstep_n && o < (int)sizeof l - 40; i++)
            if (fstep[i].ms >= 2) o += snprintf(l + o, sizeof l - (size_t)o, "%s%s %.0f", any++ ? ", " : "", fstep[i].what, fstep[i].ms);
        colo_log("%s)\n", l);
    }
    fstep_n = 0;
}
/* why: a page's first visit took 150-350 ms of one frame on the console (2026-12-22 log: Saves, Pokémon, Pokédex) and the
 * frame line could only say "loop". go() times a page's leave and enter by pieces (piece(): the time since the piece
 * before) and logs the visit when it took 10 ms or more ("launcher: page ... entered in"). Outside a visit piece() does
 * nothing. Log only. */
static const char* pc_job;
static Uint64 pc_t0, pc_t;
static int pc_o, pc_told;
static char pc_line[400];
static void piece(const char* what)
{
    if (!pc_job) return;
    const Uint64 t = SDL_GetPerformanceCounter();
    const int ms = (int)((t - pc_t) * 1000 / SDL_GetPerformanceFrequency());
    if (ms >= 2 && pc_o < (int)sizeof pc_line - 60) pc_o += snprintf(pc_line + pc_o, sizeof pc_line - (size_t)pc_o, "%s%s %d", pc_o ? ", " : "", what, ms);
    pc_t = t;
}
static void piece_begin(const char* job) { pc_job = job; pc_t0 = pc_t = SDL_GetPerformanceCounter(); pc_o = 0; pc_line[0] = 0; }
static void piece_end(const char* last)
{
    if (!pc_job) return;
    piece(last);
    const int ms = (int)((pc_t - pc_t0) * 1000 / SDL_GetPerformanceFrequency());
    if (ms >= 10 && pc_told++ < 64) colo_log("launcher: page %s entered in %d ms (%s)\n", pc_job, ms, pc_line);
    pc_job = NULL;
}

#include "jukeboxpage.h"   /* the Jukebox page: queue, drawing, touch */
#include "titlemusic.h"    /* the start screen's music (model/titlejuke.c) */
#include "titlemusicpage.h"
#include "dexcry.h"
#include "uisound.h"      /* the menus' cursor, confirm and cancel, from the player's disc */

/* ---------------------------------------------------------------- the Pokédex (src/pokedex-page.js)
 * Every Pokémon on the disc, read here from the player's own disc image as the launcher on a PC reads it (dexdisc.c:
 * src/pokedex.js readPokedex), and this page shows it: the list at the left (the PC's filters, ZL / ZR), the chosen
 * Pokémon at the right, its 3D model turning (dexhsd.c makes it from the disc, dexmodel.c draws it), its stats, traits,
 * how it can be had and its evolutions. Nothing of it is made on a PC or kept on the SD card. The PC's cries aren't
 * here. Read once a game, when the page opens; each model when the list rests on its Pokémon. */
typedef struct {
    int national, locked, evo, nevo;   /* evo: its first in dx_evo */
    char name[24], types[2][12], height[12], weight[16], abilities[48], kind[12], label[24], note[220];
    short stats[6];
} DexMon;
typedef struct { int into; char text[72], note[200]; } DexEvo;
static DexMon* dx;
static DexEvo* dx_evo;
static DexDisc* dx_disc;                  /* the disc, open while the page has it */
static int dx_n = -1, dx_nevo;            /* dx_n: -1 not read, 0 the disc couldn't be read (dx_why) */
static char dx_dir[300], dx_why[200];
static SDL_Texture* dx_tex[512];          /* by National Pokédex number, made as they're shown */

static void dx_textures_free(void)
{
    for (int i = 0; i < 512; i++) if (dx_tex[i]) { SDL_DestroyTexture(dx_tex[i]); dx_tex[i] = NULL; }
}
/* the Pokédex's Walking and Running (dexwalk.c): <game folder>/walks.bin, made by sd-extras.js; opened when the stage first wants it */
static DexWalk* dx_walks;
static int dx_walks_tried;
static void dx_model_free(void);
/* Gives the Pokédex back (disc, sprites, model, walks): when the game changes or the launcher closes. */
static void dx_free(void)
{
    dexwalk_close(dx_walks);
    dx_walks = NULL; dx_walks_tried = 0;
    hero_preview_stop();
    dx_textures_free();
    dx_model_free();
    free(dx); free(dx_evo);
    dexdisc_close(dx_disc);
    dx = NULL; dx_evo = NULL; dx_disc = NULL;
    dx_n = -1; dx_nevo = 0;
}
/* a line's next tab-separated field (empty ones too), copied into out */
static char* dx_field(char* s, char* out, size_t n)
{
    char* tab = s ? strchr(s, '\t') : NULL;
    if (tab) *tab = 0;
    snprintf(out, n, "%s", s ? s : "");
    return tab ? tab + 1 : NULL;
}
/* the menu language's Colosseum pack text (both games' Pokédex take their names from it), or "" for English */
static const char* dx_lang_path(void)
{
    static char path[600];
    const char* v = row_value("switch.uiLanguage");   /* ("de.txt": ORRE_DIR/lang's file) */
    path[0] = 0;
    if (!*v) return path;
    for (int i = 0; i < ngctx; i++)
        if (!strcmp(gctx[i].id, "colosseum")) snprintf(path, sizeof path, "%s/languages/%.*s/text.txt", gctx[i].dir, (int)strcspn(v, "."), v);
    return path;
}
/* the menu language's later-generation names made from the player's 3DS ROM (switch-port/rom-names.py), or "" for English */
static const char* dx_names_path(void)
{
    static char path[600];
    const char* v = row_value("switch.uiLanguage");
    path[0] = 0;
    if (*v) snprintf(path, sizeof path, ORRE_DIR "/generations/names/%.*s.txt", (int)strcspn(v, "."), v);
    return path;
}
/* Reads the Pokédex once for the shown game (and menu language) from the disc's text: "P" lines are Pokémon, "E" lines
 * the evolutions of the Pokémon above them. dx_n stays 0 with dx_why set when the disc can't be read. */
static void dx_load(void)
{
    static char dx_lang[600];
    const char* lang = dx_lang_path();
    if (dx_n >= 0 && !strcmp(dx_dir, gm->dir) && !strcmp(dx_lang, lang)) return;
    dx_free();
    snprintf(dx_dir, sizeof dx_dir, "%s", gm->dir);
    snprintf(dx_lang, sizeof dx_lang, "%s", lang);
    if (*lang && !dl_load(lang, dx_names_path())) colo_log("launcher: the Pokédex: no language pack at %s nor names at %s: the disc's names\n", lang, dx_names_path());
    if (!*lang) dl_load(NULL, NULL);
    dx_n = 0;
    dx_why[0] = 0;
    if (disc_problem || !disc[0]) { snprintf(dx_why, sizeof dx_why, "%s", disc_problem ? disc_problem : TR("There's no game disc.")); return; }
    const u64 t0 = armGetSystemTick();
    if (!bl_take_disc(disc, &dx_disc)) dx_disc = dexdisc_open(disc, dx_why, sizeof dx_why);   /* (bgload.h: read on its thread at the start, else here) */
    char* all = dx_disc ? dexdisc_text(dx_disc) : NULL;
    if (!all) { colo_log("launcher: the Pokédex: the disc can't be read: %s\n", dx_why); return; }
    int cap = 0, ecap = 0;
    char line[1024], tmp[64];
    for (const char* at = all; *at;) {
        const size_t len = strcspn(at, "\n");
        snprintf(line, sizeof line, "%.*s", (int)len, at);
        at += len + (at[len] == '\n');
        char* s = line;
        if (!strncmp(s, "P\t", 2) && dx_n < 511) {
            if (dx_n == cap) { cap = cap ? cap * 2 : 400; DexMon* m = realloc(dx, cap * sizeof *dx); if (!m) break; dx = m; }
            DexMon* m = &dx[dx_n];
            memset(m, 0, sizeof *m);
            s += 2;
            s = dx_field(s, tmp, sizeof tmp); m->national = atoi(tmp);
            s = dx_field(s, m->name, sizeof m->name);
            char types[32]; s = dx_field(s, types, sizeof types);
            char* comma = strchr(types, ',');
            if (comma) { *comma = 0; snprintf(m->types[1], sizeof m->types[1], "%s", comma + 1); }
            snprintf(m->types[0], sizeof m->types[0], "%s", types);
            char stats[48]; s = dx_field(s, stats, sizeof stats);
            char* p = stats;
            for (int i = 0; i < 6 && p; i++) { m->stats[i] = (short)atoi(p); p = strchr(p, ','); if (p) p++; }
            s = dx_field(s, m->height, sizeof m->height);
            s = dx_field(s, m->weight, sizeof m->weight);
            s = dx_field(s, m->abilities, sizeof m->abilities);
            for (char* c = m->abilities; *c; c++) if (*c == ',') *c = '/';
            s = dx_field(s, m->kind, sizeof m->kind);
            s = dx_field(s, m->label, sizeof m->label);
            s = dx_field(s, tmp, sizeof tmp); m->locked = atoi(tmp);
            dx_field(s, m->note, sizeof m->note);
            dl_apply(DL_NAME, m->name, sizeof m->name);   /* (the menu language's, when its pack is there) */
            dl_apply(DL_ABILITY, m->abilities, sizeof m->abilities);
            m->evo = dx_nevo;
            if (m->national > 0 && m->national < 512) dx_n++;
        } else if (!strncmp(s, "E\t", 2) && dx_n > 0) {
            if (dx_nevo == ecap) { ecap = ecap ? ecap * 2 : 256; DexEvo* e = realloc(dx_evo, ecap * sizeof *dx_evo); if (!e) break; dx_evo = e; }
            DexEvo* e = &dx_evo[dx_nevo++];
            s += 2;
            s = dx_field(s, tmp, sizeof tmp); e->into = atoi(tmp);
            s = dx_field(s, e->text, sizeof e->text);
            dx_field(s, e->note, sizeof e->note);
            dx[dx_n - 1].nevo++;
        }
    }
    free(all);
    colo_log("launcher: the Pokédex: %d Pokémon, %d evolutions, read from the disc in %llu ms\n", dx_n, dx_nevo,
             (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
}
/* A Pokémon by National number (dx is in disc order, not indexed by it). */
static const DexMon* dx_mon(int national)
{
    for (int i = 0; i < dx_n; i++) if (dx[i].national == national) return &dx[i];
    return NULL;
}
/* The list sprite, decoded and uploaded on first use (at most 512x512) and kept in dx_tex. */
/* why: the Pokédex's first frame made every shown row's sprite (a read of the disc and a texture each), 29-34 ms of one
 * frame on the console (HW log 2026-12-23, "dex: rows"), and the Story editor's rows the same. A frame makes sprites for
 * 4 ms at most (dx_frame: draw()'s count); a row without its sprite yet shows as before one is made, and gets it a frame
 * or two later. */
static unsigned dx_frame;
static SDL_Texture* dx_sprite(int national)
{
    if (national <= 0 || national >= 512) return NULL;
    if (dx_tex[national] || !dx_disc) return dx_tex[national];
    static unsigned frame = ~0u;
    static u64 used;   /* (ticks spent on sprites in this frame) */
    if (frame != dx_frame) { frame = dx_frame; used = 0; }
    if (armTicksToNs(used) > 4000000ull) return NULL;
    const u64 t0 = armGetSystemTick();
    int w, h; unsigned char* px_;
    if (dexdisc_sprite(dx_disc, national, &w, &h, &px_) && w <= 512 && h <= 512) dx_tex[national] = image(px_, w, h);
    free(px_);
    used += armGetSystemTick() - t0;
    return dx_tex[national];
}
/* A type's pill colour (the PC launcher's palette). */
static unsigned dx_type_color(const char* t)
{
    static const struct { const char* name; unsigned c; } T[] = {
        {"Normal", 0x9a9a72}, {"Fighting", 0xc03028}, {"Flying", 0x8f78d8}, {"Poison", 0xa040a0}, {"Ground", 0xc8a850},
        {"Rock", 0xb8a038}, {"Bug", 0x98a820}, {"Ghost", 0x705898}, {"Steel", 0x9898b8}, {"Fire", 0xe87028},
        {"Water", 0x5880e8}, {"Grass", 0x58a840}, {"Electric", 0xd8b018}, {"Psychic", 0xe85080}, {"Ice", 0x70b8b8},
        {"Dragon", 0x7038f8}, {"Dark", 0x705848}, {"Fairy", 0xe888b0}};
    for (u32 i = 0; i < sizeof T / sizeof T[0]; i++) if (!strcmp(T[i].name, t)) return T[i].c;
    return 0x68a090;
}
/* a type's pill (the Pokédex's heading): at x, y; the width it took, the gap after it included */
static float type_pill(float x, float y, const char* type)
{
    const float tw = text_width(F_SMALL, type) + 26;
    fill_round(x, y, tw, 26, 13, dx_type_color(type), 255);
    text(F_SMALL, x + tw / 2, y + 3, 0xffffff, 255, CENTER, type);
    return tw + 6;
}
/* walks.bin (Walking and Running clips) is opened on the first ask; without it idle is the only motion. */
static int dx_has_walk(int national)
{
    if (!dx_walks && !dx_walks_tried) {
        char path[400], why[160] = "";
        snprintf(path, sizeof path, "%s/walks.bin", gm->dir);
        dx_walks = dexwalk_open(path, why, sizeof why);
        dx_walks_tried = 1;
        if (!dx_walks) colo_log("launcher: the Pokédex: no Walking and Running: %s\n", why);
    }
    return dexwalk_has(dx_walks, national);
}

static DexModel* hero_preview_model;
static int hero_preview_revision = 1;
static char hero_preview_why[160];

static uint16_t hero_preview_le16(const unsigned char* p)
{
    return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static uint32_t hero_preview_le32(const unsigned char* p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The smallest squared RGB distance from a pixel to any seed colour. */
static int hero_preview_seed_distance(const uint8_t* pixel, const uint8_t (*seeds)[3], size_t count)
{
    int best = INT_MAX;
    for (size_t i = 0; i < count; i++) {
        int dr = (int)pixel[0] - seeds[i][0], dg = (int)pixel[1] - seeds[i][1], db = (int)pixel[2] - seeds[i][2];
        int distance = dr * dr + dg * dg + db * db;
        if (distance < best) best = distance;
    }
    return best;
}

/* HSL helpers for recolouring: hue and saturation come from the chosen colour, the lightness stays the texel's own so
 * the model's shading survives (hero-colors.js). */
static void hero_preview_rgb_to_hsl(const uint8_t* rgb, double* hue, double* saturation, double* lightness)
{
    double r = rgb[0] / 255.0, g = rgb[1] / 255.0, b = rgb[2] / 255.0;
    double hi = fmax(r, fmax(g, b)), lo = fmin(r, fmin(g, b)), delta = hi - lo;
    *lightness = (hi + lo) / 2.0;
    *saturation = delta == 0.0 ? 0.0 : delta / (1.0 - fabs(2.0 * *lightness - 1.0));
    if (delta == 0.0) *hue = 0.0;
    else if (hi == r) *hue = fmod((g - b) / delta, 6.0);
    else if (hi == g) *hue = (b - r) / delta + 2.0;
    else *hue = (r - g) / delta + 4.0;
    *hue /= 6.0;
    if (*hue < 0.0) *hue += 1.0;
}

static double hero_preview_hue_channel(double p, double q, double t)
{
    if (t < 0.0) t += 1.0;
    if (t > 1.0) t -= 1.0;
    if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
    if (t < 1.0 / 2.0) return q;
    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    return p;
}

static double hero_preview_rgb_lightness(const uint8_t* rgb)
{
    double r = rgb[0] / 255.0, g = rgb[1] / 255.0, b = rgb[2] / 255.0;
    return (fmax(r, fmax(g, b)) + fmin(r, fmin(g, b))) / 2.0;
}

static void hero_preview_hsl_to_rgb(double hue, double saturation, double lightness, uint8_t* rgb)
{
    double r, g, b;
    if (saturation == 0.0) r = g = b = lightness;
    else {
        double q = lightness < 0.5 ? lightness * (1.0 + saturation) : lightness + saturation - lightness * saturation;
        double p = 2.0 * lightness - q;
        r = hero_preview_hue_channel(p, q, hue + 1.0 / 3.0);
        g = hero_preview_hue_channel(p, q, hue);
        b = hero_preview_hue_channel(p, q, hue - 1.0 / 3.0);
    }
    rgb[0] = (uint8_t)lround(r * 255.0);
    rgb[1] = (uint8_t)lround(g * 255.0);
    rgb[2] = (uint8_t)lround(b * 255.0);
}

/* Recolours one RGBA texture in place as the PC's hero-colors.js: a texel joins the nearest region seed (within 52 per
 * channel, squared in max_distance) unless a keep colour is nearer; a region with fewer than texels/80 texels (min 12) is
 * left alone. 0 on bad input. */
static int hero_preview_recolor_texture(int player, uint8_t* rgba, uint32_t w, uint32_t h,
                                        const uint8_t* rgb, const uint8_t* set)
{
    if (!rgba || !rgb || !set || !w || !h || player < 0 || player >= COLO_HERO_COLOR_HERO_COUNT) return 0;
    const ColoHeroColorHero* hero = &colo_hero_colors[player];
    if (hero->nregions > COLO_HERO_COLOR_MAX_REGIONS || (size_t)w > SIZE_MAX / h) return 0;
    const size_t texels = (size_t)w * h;
    if (texels > SIZE_MAX / 4 || texels > SIZE_MAX / sizeof(int16_t)) return 0;
    int has_custom_color = 0;
    for (size_t r = 0; r < hero->nregions; r++) has_custom_color |= set[r] != 0;
    if (!has_custom_color) return 1;

    int16_t* pixel_regions = malloc(texels * sizeof *pixel_regions);
    if (!pixel_regions) return 0;
    for (size_t i = 0; i < texels; i++) pixel_regions[i] = -1;
    size_t region_counts[COLO_HERO_COLOR_MAX_REGIONS] = {0};
    int part_sources[COLO_HERO_COLOR_MAX_REGIONS];
    uint8_t active_parts[COLO_HERO_COLOR_MAX_REGIONS] = {0};
    uint8_t suppressed_regions[COLO_HERO_COLOR_MAX_REGIONS] = {0};
    for (size_t r = 0; r < COLO_HERO_COLOR_MAX_REGIONS; r++) part_sources[r] = -1;
    const int max_distance = 3 * 52 * 52;

    for (size_t r = 0; r < hero->nregions; r++) {
        const ColoHeroColorRegion* region = &hero->regions[r];
        if (!region->part[0] || !region->nkeep) continue;
        size_t keep_pixels = 0;
        for (size_t i = 0; i < texels && keep_pixels < 2; i++) {
            const uint8_t* pixel = rgba + i * 4;
            if (pixel[3] < 32) continue;
            if (hero_preview_seed_distance(pixel, region->keep, region->nkeep) <= max_distance) keep_pixels++;
        }
        if (keep_pixels < 2) continue;
        for (size_t source = 0; source < hero->nregions; source++) {
            if (!strcmp(region->part, hero->regions[source].id) && hero->regions[source].nseeds) {
                part_sources[r] = (int)source;
                active_parts[r] = 1;
                suppressed_regions[source] = 1;
                break;
            }
        }
    }

    for (size_t i = 0; i < texels; i++) {
        const uint8_t* pixel = rgba + i * 4;
        if (pixel[3] < 32) continue;
        int best_distance = max_distance + 1, best_region = -1;
        for (size_t r = 0; r < hero->nregions; r++) {
            if (suppressed_regions[r]) continue;
            const ColoHeroColorRegion* region = &hero->regions[r];
            const uint8_t (*seeds)[3] = region->seeds;
            size_t nseeds = region->nseeds;
            if (!nseeds && active_parts[r]) {
                const ColoHeroColorRegion* source = &hero->regions[part_sources[r]];
                seeds = source->seeds;
                nseeds = source->nseeds;
            }
            int distance = hero_preview_seed_distance(pixel, seeds, nseeds);
            if (distance < best_distance) { best_distance = distance; best_region = (int)r; }
        }
        if (best_region < 0 || best_distance > max_distance) continue;
        int keep_distance = hero_preview_seed_distance(pixel, hero->keep, hero->nkeep);
        int region_keep_distance = hero_preview_seed_distance(pixel, hero->regions[best_region].keep,
                                                               hero->regions[best_region].nkeep);
        if (region_keep_distance < keep_distance) keep_distance = region_keep_distance;
        if (keep_distance <= best_distance) continue;
        pixel_regions[i] = (int16_t)best_region;
        region_counts[best_region]++;
    }

    const size_t min_region_pixels = texels / 80 > 12 ? texels / 80 : 12;
    for (size_t r = 0; r < hero->nregions; r++) {
        if (!set[r] || region_counts[r] < min_region_pixels) continue;
        double hue, saturation, lightness;
        hero_preview_rgb_to_hsl(rgb + r * 3, &hue, &saturation, &lightness);
        (void)lightness;
        for (size_t i = 0; i < texels; i++) {
            if (pixel_regions[i] != (int16_t)r) continue;
            uint8_t* pixel = rgba + i * 4;
            hero_preview_hsl_to_rgb(hue, saturation, hero_preview_rgb_lightness(pixel), pixel);
        }
    }
    free(pixel_regions);
    return 1;
}

/* Walks the model payload's texture table (version 2, texture count at byte 20, tables from byte 24, each texture an
 * 8-byte header then RGBA, 4-aligned) and recolours each; every size is checked against the payload first. */
static int hero_preview_recolor(unsigned char* payload, size_t size, int player, const uint8_t* rgb, const uint8_t* set, HcRef* shown_refs)
{
    const ColoHeroColorHero* hero = &colo_hero_colors[player];
    if (size < 24 || hero_preview_le32(payload) != 2) return 0;
    const uint32_t ntextures = hero_preview_le32(payload + 20);
    if (ntextures > 256) return 0;
    size_t at = 24;
    /* Rui and the motorcycle are sorted over all the model's textures at once (the motorcycle's: those it is drawn with) */
    const int exact = hero_appearance(player);
    const uint64_t shown = hero->preview_textures;
    static HcTexture sorted[256];
    static uint8_t* pixels[256];
    int nsorted = 0;
    for (uint32_t i = 0; i < ntextures; i++) {
        if (at > size || size - at < 8) return 0;
        const uint32_t w = hero_preview_le16(payload + at), h = hero_preview_le16(payload + at + 2);
        at += 8;
        at = (at + 3) & ~(size_t)3;
        if (!w || !h || (size_t)w > SIZE_MAX / 4 / h) return 0;
        const size_t bytes = (size_t)w * h * 4;
        if (at > size || bytes > size - at) return 0;
        if (exact) {
            if (!shown || (i < 64 && (shown >> i & 1))) {
                pixels[nsorted] = payload + at;
                sorted[nsorted++] = (HcTexture){ .w = (int)w, .h = (int)h, .rgba = payload + at };
            }
        } else if (!hero_preview_recolor_texture(player, payload + at, w, h, rgb, set)) return 0;
        at += bytes;
    }
    if (exact) {
        HcRef refs[HC_REGIONS];
        if (!hc_prepare(player, sorted, nsorted, refs)) return 0;
        memcpy(shown_refs, refs, sizeof refs);
        for (int k = 0; k < nsorted; k++) hc_recolor(player, &sorted[k], refs, rgb, set, pixels[k]);
        hc_free(sorted, nsorted);
    }
    return 1;
}

/* The next (d = 1) or previous motion this hero has; the model is made again with that clip. */
static void hero_motion_step(int d)
{
    int k = hero_motion;
    for (int i = 0; i < NHERO_MOTIONS; i++) { k = (k + d + NHERO_MOTIONS) % NHERO_MOTIONS; if (hero_motion_has(k)) break; }
    if (k == hero_motion) return;
    hero_motion = k;
}

#include "heroload.h"

static void hero_preview_draw(float x, float y, float w, float h)
{
    hero_preview_prepare();
    if (stage_draw(&hero_stage, hero_preview_model, x, y, w, h)) return;
    text_wrap(F_SMALL, x + 24, y + h / 2 - 30, w - 48, C->muted, 255,
              hero_preview_why[0] ? hero_preview_why : "Making the model from your disc…", 1);
}

#include "mirorface.h"   /* Miror B.'s face for the Game Corner */
#include "dexpage.h"   /* the Pokédex page: the list, the 3D stage, the later generations */


/* ---- Frame: hints, question, draw, page changes ---- */
static void draw_toast(void);
static void nui_apply(void);   /* (ui/home.h) */
static void nui_fade(void);
static int nui_here(void);
static void nui_pagebar(void);
static void nui_page_foot(const char* hints);
static void nui_draw(void);
/* The hint line (right edge at x 1256, y 688, 1280x720 logical) and the toast above it (y 616); a page's own hints replace the
 * default line, and an open question replaces both. */
static void draw_hints(void)
{
    const char* h = asking ? "A  Yes     B  Cancel" : PAGES[page].hints ? PAGES[page].hints()
                  : "←→↑↓  Move     A  Select     B  Back     L / R  Pages     +  Start game";
    if (skin) { nui_page_foot(h); return; }
    float w = text_width(F_TINY, h) + 28;
    fill_round(1256 - w, 688, w, 26, 13, 0x000000, 0x66);
    text(F_TINY, 1256 - w / 2, 692, 0xffffff, 235, CENTER, h);
    draw_toast();
}
static void draw_toast(void)
{
    if (toast[0] && armGetSystemTick() < toast_until) {
        float tw = fminf(1180, text_width(F_BODY, toast) + 48);
        fill_round(640 - tw / 2, 616, tw, 50, 12, C->text, 245);
        text(F_BODY, 640, 628, C->sheet, 255, CENTER, toast);
    }
}

/* The yes / no box over the page; while it shows only I_YES and I_NO take touches (tap). */
static void draw_question(void)
{
    if (skin) return;   /* (drawn after the foot bar: nui_page_foot) */
    const float up = fmaxf(0, text_wrap(F_LABEL, 0, 0, 620, 0, 0, asking, 0) - 126);   /* (a long one: the box grows up) */
    modal(290, 220 - up, 700, 260 + up);
    text_wrap(F_LABEL, 330, 258 - up, 620, C->text, 255, asking, 1);
    fill_round(330, 398, 280, 52, 11, ld->pal->play, 255);
    text(F_LABEL, 470, 410, ld->pal->play_text, 255, CENTER, "A  Yes");
    item(I_YES, 0, 330, 398, 280, 52, 1);
    fill_round(670, 398, 280, 52, 11, C->group_line, 255);
    text(F_LABEL, 810, 410, C->text, 255, CENTER, "B  Cancel");
    item(I_NO, 0, 670, 398, 280, 52, 1);
}

/* One frame: the palette, the item list rebuilt (the draw functions register items as they draw, which
 * is what focus and touch use), page, top bar, question, hints. */
static const LData* fonts_of;   /* whose signs the atlases hold; NULL: to be made again */
/* The Menu language row's file, loaded when it changes (also read before the first page is drawn) */
static void ui_language(void)
{
    static char now[400] = "?";
    dl_load(dx_lang_path(), dx_names_path());   /* (the names' pack and ROM names with it: a path compare while they stay) */
    const char* v = row_value("switch.uiLanguage");
    char path[400] = "";
    if (*v) snprintf(path, sizeof path, ORRE_DIR "/lang/%s", v);
    if (!strcmp(path, now)) return;
    snprintf(now, sizeof now, "%s", path);
    colo_words = i18n_trf;
    colo_names = names_shown;
    const I18nStats st = i18n_load(path);
    if (*path) colo_log("launcher: language %s: %d texts, %d lines not understood, %d rejected\n", v, st.entries, st.bad_lines, st.rejected);
    fonts_of = NULL;
}
static void ui_fonts(void)
{
    ui_language();
    if (fonts_of == ld || !ren) return;
    static int baked[512], nbaked;
    const int changed = !fonts_of;   /* (another language: the same signs perhaps, but cheap and rare) */
    font_codepoints();
    if (!changed && font_ncp == nbaked && !memcmp(baked, font_cp, sizeof *baked * (size_t)nbaked)) { fonts_of = ld; return; }
    nbaked = font_ncp;
    memcpy(baked, font_cp, sizeof *baked * (size_t)nbaked);
    for (int i = 0; i < NFONTS; i++) {
        if (fonts[i].tex) SDL_DestroyTexture(fonts[i].tex);
        free(fonts[i].extra);
        fonts[i].tex = NULL; fonts[i].extra = NULL;
        if (!font_bake(&fonts[i], font_size[i])) colo_log("launcher: no font texture\n");
    }
    fonts_of = ld;
}

/* a test aid's shot of this frame, written by draw() before it is shown (shot_write: launcher-shot<tag>.ppm) */
static int shot_due;
static char shot_tag[16];
static void shot_write(const char* tag);
static void draw(void)
{
    ui_fonts();
    nui_apply();
    skin_dialog = 0;
    C = &ld->pal->dark;   /* (one look: the light mode is gone with the Dark mode row) */
    nitems = 0;
    dx_frame++;   /* (dx_sprite's budget a frame) */
    color(ld->pal->backdrop, 255);
    SDL_RenderClear(ren);
    mi_frame();     /* (mirorface.h: made once a game, beside the pages) */
    se_preload();   /* (storypage.h: the Story editor's data read beside the pages) */
    frame_step("clear and story");   /* (the slow-frame line: the frame's start apart from the page's drawing) */
    if (nui_here()) {   /* the new home screen and Settings (ui/home.h) */
        nui_draw();   /* (its own question and toast) */
    } else {
        PAGES[page].draw();
        if (skin) nui_fade();
        draw_topbar();
        if (asking) draw_question();
        draw_hints();
    }
    {   /* the game switch's dip through black (gameswitch.h) */
        const float b = gsw_black(&gsw, gsw_clock());
        if (b > 0) fill(0, 0, 1280, 720, 0x000000, (int)(255 * b + 0.5f));
    }
    pf_draw();   /* (Play's fade to black: playfade.h) */
    if (shot_due) { shot_write(shot_tag); shot_due = 0; }   /* (before the present: lgfx on deko3d shows the image, and the next one is another) */
    frame_step("page");
    SDL_RenderPresent(ren);
    frame_done();
}

/* ---------------------------------------------------------------- doing things */
#ifdef ORRE_LAUNCHER
/* The Orre Launcher's picker: the other game's settings, saves and disc, shown in place (its tab, or Y). The game
 * last shown opens next time (ORRE_DIR/orre.txt). */
static void select_game(const char* id)
{
    for (int i = 0; i < ngctx; i++) {
        if (strcmp(gctx[i].id, id) || &gctx[i] == gm) continue;
        /* (each step timed for the log: the whole runs in one black frame of the switch, gameswitch.h) */
        Uint64 at = SDL_GetPerformanceCounter();
        int ms[8], k_ = 0;
#define STEP_DONE() do { const Uint64 n_ = SDL_GetPerformanceCounter(); ms[k_++] = (int)((n_ - at) * 1000 / SDL_GetPerformanceFrequency()); at = n_; } while (0)
        const Uint64 switched = SDL_GetTicks64();
        story_close();   /* (the other game's own story) */
        mapbg_park();
        STEP_DONE();
        if (choice) { choices_save(); free(choice); choice = NULL; }
        STEP_DONE();
        const int was = this_game();
        gm = &gctx[i]; ld = &gm->d;
        bg_tex = art[i].bg;
        mkdir(DIR_, 0755);
        /* A Jukebox song playing (or being made) goes on: the Jukebox keeps that game's album until another song or album
         * is picked. Else it lets go of the other disc's list. */
        pthread_mutex_lock(&jb_mu);
        const int jb_busy = jb_want >= 0 || jb_making >= 0 || (jb_playing >= 0 && !jb_ended);
        pthread_mutex_unlock(&jb_mu);
        if (jb_busy) { if (jb_album < 0) jb_album = was; }
        else jb_close(1);
        STEP_DONE();
        disc[0] = 0; disc_problem = NULL; prompts_ready = 0; rand_seed[0] = 0; auto_backups = 1;
        choices_load(); hero_customize_reset(); hero_colors_load();
        STEP_DONE();
        prompts_make(); check_disc();
        STEP_DONE();
        cards_count(); nbackups = 0;   /* (the backups' manifests: read when the Saves page opens, enter_saves) */
        slots_list(); set_search[0] = 0;
        STEP_DONE();
        subtab = 0; settings_scroll = 0; detail_scroll = 0; focused_kind = -1;
        const int menu_place = focus[P_PLAY];   /* (the main menu stays where it was: both games have the same places) */
        for (int k = 0; k < NPAGES; k++) focus[k] = 0;
        focus[P_PLAY] = menu_place;
        for (int k = 0; k < NPAGES; k++) if (k != P_PLAY) page_left[k].kind = 0;   /* (the other game's lists: state.h page_left) */
        page_back = -1;
        nui_keep_place(menu_place);
        FILE* f = fopen(ORRE_DIR "/orre.txt", "w");
        if (f) { fprintf(f, "game=%s\n", gm->id); fclose(f); }
        colo_log("launcher: %s shown\n", gm->name);
        STEP_DONE();
        colo_log("launcher: switched in %d ms (story and place %d, settings saved %d, jukebox %d, settings read %d, prompts and disc %d, saves %d, rest %d)\n",
                 (int)(SDL_GetTicks64() - switched), ms[0], ms[1], ms[2], ms[3], ms[4], ms[5], ms[6]);
#undef STEP_DONE
        return;
    }
}
#else
static void select_game(const char* id) { (void)id; }
#endif

/* Changes page: runs the old page's leave and the new one's enter, focus back on its first item. */
static void go(int p)
{
    piece_begin(page_name(p));
    if (page != p && PAGES[page].leave) PAGES[page].leave();
    piece("the page left");
    if (page != p && page_drawn)   /* (state.h: the item at the page's focus, from its last frame's items: a tap this turn moved it already) */
        for (int j = 0, at = 0; j < nitems; j++) if (focusable(&items[j]) && at++ == focus[page]) { page_left[page].kind = items[j].kind; page_left[page].arg = items[j].arg; page_left[page].place = focus[page]; break; }
    page_back = page != p && page_left[p].kind > 0 ? p : -1;
    page = p; focus[p] = page_back == p ? page_left[p].place : 0; focused_kind = -1;
    page_drawn = 0;
    rz_forget();   /* (the save's run: read again when it is asked for, ui/randpage.h) */
    if (PAGES[p].enter) PAGES[p].enter();
    piece_end("the rest");
}

#include "langdl.h"   /* Play's download of a missing language pack */

/* X or Play: checks what the start needs (generations file, the game's NRO; a missing language pack is downloaded),
 * then result = 1 ends the launcher and its caller starts the game; otherwise says why not. */
static void play(void)
{
    if (applet_mode || disc_problem) { say("%s", applet_mode ? "Not enough memory in the Album: start the Homebrew Menu by holding R while starting a game." : disc_problem); return; }
    char f[512];
    hc_flush(1);   /* a colour still being picked goes into hero-colors.txt first */
    if (pronouns_folder(f, sizeof f) < 0) { say("The dialogue for your pronouns isn't on the SD card: make it with switch-port/sd-extras.js on a PC from your disc."); return; }
    if (generations_file(f, sizeof f) < 0) { say("Those later generations aren't on the SD card: make them with switch-port/sd-extras.js on a PC from your disc."); return; }
    char looks[1200];
    if (packs_file(f, sizeof f) != 1) f[0] = 0;
    if (looks_files(f, looks, sizeof looks) < 0) { say("Those Pokémon models aren't on the SD card: make them with switch-port/sd-extras.js on a PC (Settings → Later generations → Pokémon models)."); return; }
    if (imp_play_pending()) return;   /* (an imported character without this game's files yet: made first, behind a note) */
#ifdef ORRE_LAUNCHER
    {   /* the game's NRO, started by the Homebrew loader as this one exits */
        const LGame* g = &ld->games[this_game()];
        struct stat st;
        if (stat(g->nro, &st) != 0) { say("%s isn't on the SD card: put its NRO at %s.", g->name, g->nro); return; }
        if (!envHasNextLoad()) { say("Starting a game needs the Homebrew Menu's loader, which this emulator doesn't have: open %s here.", g->nro); return; }
    }
#endif
    if (!language_ensure()) return;   /* (last: nothing is downloaded for a start that would be refused) */
    pf_begin();   /* (playfade.h: the fade, then result = 1; COLO_PLAY_FADE=0: result = 1 at once) */
}

static int this_xd(void) { return !strcmp(ld->games[this_game()].id, "xd"); }

/* The system keyboard (swkbd applet): 1 when the player typed something. */
static int keyboard(const char* header, const char* sub, const char* guide, const char* initial, int max, char* out, size_t size)
{
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) { say("The keyboard couldn't open."); return 0; }
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetHeaderText(&kbd, TR(header));
    if (sub) swkbdConfigSetSubText(&kbd, TR(sub));
    swkbdConfigSetGuideText(&kbd, TR(guide));
    if (initial) swkbdConfigSetInitialText(&kbd, initial);
    swkbdConfigSetStringLenMax(&kbd, (u32)max);
    out[0] = 0;
    const Result rc = swkbdShow(&kbd, out, size);
    swkbdClose(&kbd);
    return R_SUCCEEDED(rc) && out[0];
}

/* Seed (A): the keyboard, with the seed in it; what comes back is taken as the PC takes it (normalizeSeed), else the old one stays */
static void rand_type(void)
{
    char t[64], v[9];
    if (!keyboard("Seed", NULL, "Up to 8 of 0-9 and A-F", rand_seed, 8, t, sizeof t)) return;
    if (!rand_seed_normalize(t, v)) {
        if (rand_seed[0]) say("\"%s\" isn't a seed: use up to 8 of 0-9 and A-F. The seed stays %s.", t, rand_seed);
        else say("\"%s\" isn't a seed: use up to 8 of 0-9 and A-F.", t);
        return;
    }
    memcpy(rand_seed, v, sizeof v);
    say("Seed %s: your next New Game takes it. A save you already started keeps its own.", rand_seed);
}
/* New seed: another one at random, as the PC's randomizerNewSeed */
static void rand_reroll(void)
{
    rand_new_seed();
    say("Seed %s: your next New Game takes it. A save you already started keeps its own.", rand_seed);
}

#include "storypage.h"   /* the Story editor page */
#include "importpage.h"   /* Customize's own characters: a .glb from the SD card played as the hero */
#include "titlehero.h"   /* the title's hero: the one Customize says the story is played as, in its colours */
#include "managepage.h"   /* the Settings' Manage game section: disk space, crash reports */


/* ---- Customize: colour picker, presets, edit ---- */
/* RRGGBB, six hex digits, no #. */
static int hero_color_parse(const char* text, uint8_t rgb[3])
{
    if (strlen(text) != 6 || strspn(text, "0123456789abcdefABCDEF") != 6) return 0;
    unsigned long value = strtoul(text, NULL, 16);
    rgb[0] = (uint8_t)(value >> 16);
    rgb[1] = (uint8_t)(value >> 8);
    rgb[2] = (uint8_t)value;
    return 1;
}

/* the colour picker: hue, saturation and brightness bars, as the PC's <input type=color> (none on the Switch) */
static float hc_hsv[3];
static int hc_hero = -1, hc_region = -1;
static u64 hc_dirty;   /* changed and not saved yet: saved, and the preview made again, once it rests 150 ms */
static SDL_Texture* hc_bar[3];
static SDL_FRect hc_bar_at[3];

static void hsv_rgb(const float* hsv, uint8_t* rgb)
{
    const float h = hsv[0] * 6, s = hsv[1], v = hsv[2], f = h - floorf(h);
    const int i = (int)h % 6;
    const float p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    const float r[6] = {v, q, p, p, t, v}, g[6] = {t, v, v, q, p, p}, b[6] = {p, p, t, v, v, q};
    rgb[0] = (uint8_t)lroundf(r[i] * 255); rgb[1] = (uint8_t)lroundf(g[i] * 255); rgb[2] = (uint8_t)lroundf(b[i] * 255);
}

static void rgb_hsv(const uint8_t* rgb, float* hsv)
{
    const float r = rgb[0] / 255.0f, g = rgb[1] / 255.0f, b = rgb[2] / 255.0f;
    const float hi = fmaxf(r, fmaxf(g, b)), d = hi - fminf(r, fminf(g, b));
    float h = 0;
    if (d > 0) h = hi == r ? (g - b) / d : hi == g ? (b - r) / d + 2 : (r - g) / d + 4;
    hsv[0] = h / 6 - floorf(h / 6);
    hsv[1] = hi > 0 ? d / hi : 0;
    hsv[2] = hi;
}

/* the bars follow the region's colour; the hue is kept while it can't be read back (grey, black) */
static void hc_sync(void)
{
    const uint8_t* rgb = hero_color_current();
    uint8_t shown[3];
    hsv_rgb(hc_hsv, shown);
    if (hc_hero == hero_color_hero && hc_region == hero_color_region && !memcmp(shown, rgb, 3)) return;
    rgb_hsv(rgb, hc_hsv);
    hc_hero = hero_color_hero;
    hc_region = hero_color_region;
}

/* Sets one bar (hue wraps, the others clamp) and marks the colour dirty; hc_flush saves it. */
static void hc_set(int bar, float value)
{
    hc_sync();
    hc_hsv[bar] = bar ? fminf(1, fmaxf(0, value)) : value - floorf(value);
    HeroColorChoice* c = &hero_color_choice[hero_color_hero][hero_color_region];
    hsv_rgb(hc_hsv, c->rgb);
    c->set = 1;
    hc_dirty = armGetSystemTick() | 1;
}

/* Saves and refreshes the preview once the slider has rested 150 ms (or at once with now), not on every step. */
static void hc_flush(int now)
{
    if (!hc_dirty || (!now && armTicksToNs(armGetSystemTick() - hc_dirty) < 150000000ull)) return;
    hc_dirty = 0;
    hero_preview_invalidate(0);
    if (!hero_colors_save()) say("Couldn't save player colors. Check the SD card.");
}

/* The three bars: a 256x1 gradient texture each, 24 px high, 36 px apart, labels in a 130 px column; the hit box is 12 px
 * taller than the bar for fingers. */
static void hc_draw(float x, float y, float w)
{
    static const char* const names[3] = {"Hue", "Saturation", "Brightness"};
    hc_sync();
    for (int b = 0; b < 3; b++, y += 36) {
        if (!hc_bar[b]) hc_bar[b] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, 256, 1);
        uint8_t line[256 * 4];
        for (int i = 0; i < 256; i++) {
            float hsv[3] = {hc_hsv[0], hc_hsv[1], hc_hsv[2]};
            if (!b) hsv[1] = hsv[2] = 1;
            hsv[b] = b ? i / 255.0f : i / 256.0f;
            hsv_rgb(hsv, line + i * 4);
            line[i * 4 + 3] = 255;
        }
        const float bx = x + 130, bw = w - 130, by = y + 4, bh = 24;
        text(F_SMALL, x, y + 4, C->muted, 255, LEFT, names[b]);
        if (hc_bar[b] && !SDL_UpdateTexture(hc_bar[b], NULL, line, sizeof line))
            SDL_RenderCopyF(ren, hc_bar[b], NULL, &(SDL_FRect){bx, by, bw, bh});
        const float kx = bx + hc_hsv[b] * bw;
        fill(kx - 5, by - 5, 10, bh + 10, C->text, 255);
        fill(kx - 3, by - 3, 6, bh + 6, 0xffffff, 255);
        hc_bar_at[b] = (SDL_FRect){bx, by - 6, bw, bh + 12};
        hit(I_HERO_COLOR_SLIDER, b, bx, by - 6, bw, bh + 12);
    }
}

/* a touch that starts on a bar drags its knob */
static int hc_touch(float x0, float y0, float x, float y)
{
    static int on = -1;
    if (x0 > -999) {
        on = -1;
        for (int b = 0; b < 3; b++) {
            const SDL_FRect r = hc_bar_at[b];
            if (x0 >= r.x && x0 < r.x + r.w && y0 >= r.y && y0 < r.y + r.h) on = b;
        }
    }
    if (on < 0) return 0;
    hc_set(on, fminf(on ? 1 : 0.999f, fmaxf(0, (x - hc_bar_at[on].x) / hc_bar_at[on].w)));
    return 1;
}

/* Copy and Paste (customize-page.js share, hero-colors.js presetText / readPreset): the Switch has no clipboard, so a preset
 * is the file the PC's Save file... makes. Copy writes the shown hero's colours to it, Paste takes it in (every hero in it
 * this game has); a preset saved on a PC and put there as hero-colors-preset.txt works the same, in both games. */
#ifdef ORRE_LAUNCHER
#define HC_PRESET_FILE ORRE_DIR "/hero-colors-preset.txt"
#else
#define HC_PRESET_FILE gpath("/hero-colors-preset.txt")
#endif
static int hc_preset_copy_text(char* out, size_t n)
{
    const ColoHeroColorHero* hero = &colo_hero_colors[hero_color_hero];
    size_t o = (size_t)snprintf(out, n, "{\"type\":\"orre-hero-colors\",\"version\":1,\"heroes\":{\"%s\":{", hero->id);
    int any = 0;
    for (int r = 0; r < (int)hero->nregions && o < n; r++) {
        const HeroColorChoice* c = &hero_color_choice[hero_color_hero][r];
        if (!c->set) continue;
        o += (size_t)snprintf(out + o, n - o, "%s\"%s\":\"#%02x%02x%02x\"", any++ ? "," : "", hero->regions[r].id, c->rgb[0], c->rgb[1], c->rgb[2]);
    }
    if (o < n) snprintf(out + o, n - o, "}}}\n");
    return any;
}
static void hc_preset_copy(void)
{
    char t[2048];
    if (!hc_preset_copy_text(t, sizeof t)) { say("%s has no colours of its own to copy.", TR(colo_hero_colors[hero_color_hero].label)); return; }
    if (!write_file(HC_PRESET_FILE, t)) { say("Couldn't write the preset. Check the SD card."); return; }
    say("Copied %s's colors to hero-colors-preset.txt. Paste takes them back in, here or in the other game.", TR(colo_hero_colors[hero_color_hero].label));
}
/* the preset's text: how many heroes (here) and regions it set, -1: not a preset, -2: no colors for these heroes */
static int hc_preset_use(const char* text, int* heroes_away)
{
    if (!strstr(text, "\"orre-hero-colors\"")) return -1;
    const char* top = strstr(text, "\"heroes\"");
    if (!top) return -1;
    top += 8;
    int regions = 0, here = 0;
    *heroes_away = 0;
    for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++) {
        char key[64];
        snprintf(key, sizeof key, "\"%s\"", colo_hero_colors[h].id);
        const char* b = strstr(top, key);
        if (!b) continue;
        b += strlen(key);
        while (*b == ' ' || *b == '\n' || *b == '\r' || *b == '\t') b++;
        if (*b++ != ':') continue;
        while (*b == ' ' || *b == '\n' || *b == '\r' || *b == '\t') b++;
        if (*b != '{') continue;
        const char* e = strchr(b, '}');
        if (!e) continue;
        if (!hero_color_available(h)) { (*heroes_away)++; continue; }
        int got = 0;
        for (int r = 0; r < (int)colo_hero_colors[h].nregions; r++) {
            snprintf(key, sizeof key, "\"%s\"", colo_hero_colors[h].regions[r].id);
            const char* v = b;
            while ((v = strstr(v, key)) && v < e) {
                v += strlen(key);
                while (v < e && (*v == ' ' || *v == '\n' || *v == '\r' || *v == '\t')) v++;
                if (v >= e || *v++ != ':') continue;
                while (v < e && (*v == ' ' || *v == '\n' || *v == '\r' || *v == '\t')) v++;
                uint8_t rgb[3];
                char hex[8] = "";
                if (v < e && *v++ == '"' && *v == '#') { snprintf(hex, sizeof hex, "%.6s", v + 1); }
                if (hero_color_parse(hex, rgb)) {
                    HeroColorChoice* c = &hero_color_choice[h][r];
                    memcpy(c->rgb, rgb, 3); c->set = 1; got++;
                }
                break;
            }
        }
        if (got) { here++; regions += got; }
    }
    return here ? regions : -2;
}
static void hc_preset_paste(void)
{
    static char t[65536];
    FILE* f = fopen(HC_PRESET_FILE, "r");
    if (!f) { say("Nothing copied yet. Copy a hero's colors first, or put a preset saved on a PC here as hero-colors-preset.txt."); return; }
    size_t n = fread(t, 1, sizeof t - 1, f); t[n] = 0;
    fclose(f);
    HeroColorChoice keep[COLO_HERO_COLOR_HERO_COUNT][COLO_HERO_COLOR_MAX_REGIONS];
    memcpy(keep, hero_color_choice, sizeof keep);
    int away = 0;
    const int got = n < sizeof t - 1 ? hc_preset_use(t, &away) : -1;
    if (got == -1) { say("That isn't a hero color preset. Copy or save one from Customize first."); return; }
    if (got == -2) { say("That preset has no colors for these heroes."); return; }
    if (!hero_colors_save()) { memcpy(hero_color_choice, keep, sizeof keep); say("Couldn't save player colors. Check the SD card."); return; }
    hero_preview_invalidate(0);
    say("%d color%s set from the preset.%s", got, got == 1 ? "" : "s", away ? TR(" A hero this game hasn't was left out.") : "");
}

/* Edit a region's colour as RRGGBB with the system keyboard; undone when the save fails. */
static void hero_color_edit(void)
{
    const uint8_t* current = hero_color_current();
    char initial[7], input[16];
    snprintf(initial, sizeof initial, "%02X%02X%02X", current[0], current[1], current[2]);
    if (!keyboard("Edit player color", "Enter a six-digit RGB color. Do not include #.", "RRGGBB", initial, 6, input, sizeof input)) return;
    uint8_t rgb[3];
    if (!hero_color_parse(input, rgb)) { say("Enter exactly six hexadecimal digits, such as 3A7AD8."); return; }
    HeroColorChoice* color = &hero_color_choice[hero_color_hero][hero_color_region];
    HeroColorChoice previous = *color;
    memcpy(color->rgb, rgb, sizeof rgb);
    color->set = 1;
    if (!hero_colors_save()) { *color = previous; say("Couldn't save player colors. Check the SD card."); return; }
    hero_preview_invalidate(0);
    say("%s · %s saved.", TR(colo_hero_colors[hero_color_hero].label),
        TR(colo_hero_colors[hero_color_hero].regions[hero_color_region].label));
}

#include "pkedit.h"   /* the Pokémon page's editor */
#include "importds.h"   /* (the DS and 3DS saves' import) */
#include "pokepage.h"   /* the Pokémon page: the save's party and boxes */
#include "randpage.h"   /* the Randomizer tab's Your save: its run, applying the settings, the spoiler list */

/* bgload.h's thread started, with both games' discs, saves and backups folders (the shown game first) */
static void bl_start(void)
{
    if (bl.on) return;
    bl.ng = 0;
    for (int k = 0; k < 2; k++) {
        LGameCtx* g = k == 0 ? gm : NULL;
        if (k == 1) for (int i = 0; i < ngctx; i++) if (&gctx[i] != gm) g = &gctx[i];
        if (!g) continue;
        BlGame* b = &bl.g[bl.ng++];
        memset(b, 0, sizeof *b);
        b->save_state = -100;
        if (g == gm) snprintf(b->iso, sizeof b->iso, "%s", disc[0] && !disc_problem ? disc : "");
        else if (!disc_in(g->dir, b->iso, sizeof b->iso)) b->iso[0] = 0;
        save_dat_path_of(g, b->save, sizeof b->save);
        b->xd = pk_xd_of(g);
        snprintf(b->backups, sizeof b->backups, "%s/backups", g->dir);
    }
    bl_launch();
}

/* ---------------------------------------------------------------- the pages
 * One row each in PAGES: what launcher.c asks of a page (draw, go, the A button, a question, the focus, the hint line) is
 * answered here, not by a chain of "if (page == ...)" in each place. A page that needs a little glue of its own (what it
 * does on arriving, which of its hints) has it just above the table. */
#define PAGE_NAME(id, expr) static const char* name_##id(void) { return expr; }
PAGE_NAME(play, ld->str->play)
PAGE_NAME(saves, ld->str->saves_title)
PAGE_NAME(pokedex, T_nav_pokedex)
PAGE_NAME(jukebox, T_nav_jukebox)
PAGE_NAME(settings, ld->str->settings)
PAGE_NAME(customize, T_nav_customize)
PAGE_NAME(story, T_story_title)
PAGE_NAME(pokemon, "Pokémon")

/* the hint line (bottom right) of each page that has its own: the buttons its page does something with */
static const char* hints_play(void) { return "A  Select     Y  Switch game     -  Music on/off     L / R  Pages     +  Start game"; }
static const char* hints_customize(void) { if (imp_open_) return "A  Choose     ← →  Animation     B  Close"; if (hero_motion_menu) return "A  Choose     B  Close"; return "A  Select / edit     Y  Pause     B  Back     L / R  Pages     +  Start game"; }
static const char* hints_pokedex(void)
{
    return dex_modal() ? "↑↓  Choose     ←→  Change     A  Select     Y  Reset     B  Done     +  Start game"
         : "↑↓  Pokémon     A  Model / Cry     Y  Form     -  Search     ZL / ZR  Filters     R-stick  Turn     B  Back     L / R  Pages     +  Start game";
}
static const char* hints_jukebox(void) { return ld->ngames > 1 ? "A  Play / Pause     X  Colosseum / XD     -  Stop     Y  Repeat     L-stick  Shuffle     R-stick  Prev / Next / Favorite     ZL / ZR  Tabs     L / R  Pages     +  Start game" : "A  Play / Pause     -  Stop     Y  Repeat     L-stick  Press: Shuffle     R-stick  ← → Prev / Next, press: Favorite     ZL / ZR  Tabs     L / R  Pages     +  Start game"; }
static const char* hints_pokemon(void) { return "←→↑↓  Pokémon     ZL / ZR  Box     B  Back     L / R  Pages     +  Start game"; }
static const char* hints_story(void) { return "←→  Change / columns     A  Select     -  Search     ZL / ZR  Views     B  Back     X  Play     L / R  Pages"; }
static const char* hints_settings(void)
{
    return set_search[0] ? "↑↓  Results     ←→  Change     -  Search again     B  Clear search     X  Play     L / R  Pages"
         : in_nav ? "↑↓  Sections     A / →  Open     -  Search     B  Back     L / R  Pages     +  Start game"
         : "↑↓  Settings     ←→  Change     -  Search     B  Sections     L / R  Pages     +  Start game";
}

/* arriving on a page (go(): also when it is the open one) and leaving it for another */
static void enter_settings(void) { in_nav = 1; man_enter(); files_scan(gm, choice); }   /* (files copied to the SD card since show up) */
/* why: each visit listed the backups' folder and the saves again, 41-44 ms of one frame on the console (HW log
 * 2026-12-22) though nothing had changed: while the launcher runs only the launcher writes them, and each of its own
 * writes lists them again where it writes (backup, restore, delete, import, a slot chosen). So a visit lists them only
 * when the shown game's lists aren't made yet (start, game switch), or a Pokémon page write changed a save (its
 * party's line). */
static void enter_saves(void)
{
    if (strcmp(bk_listed, BACKUPS) || bk_listed_w != bk_writes) list_backups();   /* (a backup made since: pokepage.h's before an edit) */
    piece("backups");
    if (strcmp(sl_listed, DIR_) || sl_opens != pk_opens) slots_list();
    piece("saves");
    if (saves_view == 2) { gci_result[0] = 0; gci_scan(); }
    piece("GameCube saves");
}
static void leave_pokemon(void) { tp_modal = 0; pk_leave(); }

/* A or a touch on a kind of item activate() doesn't know (the page's own: its header's functions) */
static void activate_pokemon(int kind, int arg, int dir)
{
    if (kind >= I_PK_SLOT && kind <= I_PK_TRADE) pk_activate(kind, arg, dir);
    else tp_activate(kind, arg);   /* (the editor over the page: pkedit.h) */
}

/* A on a question the page asked (answer() knows only that it was yes; asking_kind says which) */
static void answer_saves(void)
{
    if (asking_kind == I_SLOT_DEL) {
        const char* err = slot_delete(slot_asked);
        if (err) say("%s", err); else say("Deleted save %d. It is in a new backup.", slot_asked);
    } else if (asking_kind == I_RESTORE && nbackups) {
        const char* err = restore_backup(&backups[backup_pick]);
        list_backups();
        if (err) say("%s", err); else say("Restored. Your saves from before are in a new backup.");
    } else if (asking_kind == I_GCI_ROW) gci_do_import();
}
/* the focus is on an item (resolve_focus): what the page keeps in step with it */
static void focus_settings(const Item* it)
{
    static int last = -1, last_tab = -1;
    if (it->kind != I_ROW || (focus[page] == last && subtab == last_tab)) return;
    last = focus[page]; last_tab = subtab;   /* kept in view, when it moves */
    if (focus[page] == 0) settings_scroll = 0;
    else if (it->r.y < 110) settings_scroll -= 110 - it->r.y;
    else if (it->r.y + it->r.h > 666) settings_scroll += it->r.y + it->r.h - 666;
}
static void focus_jukebox(const Item* it) { if (it->kind == I_TRACK) jb_sel = it->arg; }
static void focus_pokedex(const Item* it) { if (it->kind == I_DEX) dp_select(it->arg); }
static void focus_story(const Item* it) { se_focus_moved(it->kind, it->arg); }
static void focus_pokemon(const Item* it) { if (it->kind == I_PK_SLOT) pk_sel = it->arg; }

enum { D_NONE, D_UP, D_DOWN, D_LEFT, D_RIGHT };
#include "home.h"   /* the new title screen, main menu and Settings */

static const Page PAGES[NPAGES] = {
    [P_PLAY]      = {name_play,      draw_play,      nui_activate_home,             NULL,          NULL,           hints_play,      NULL,           NULL},
    [P_SAVES]     = {name_saves,     draw_saves,     NULL,             answer_saves,  NULL,           NULL,            enter_saves,    NULL},
    [P_POKEDEX]   = {name_pokedex,   draw_pokedex,   dex_activate,     NULL,          focus_pokedex,  hints_pokedex,   dex_enter,      dex_cry_stop},
    [P_JUKEBOX]   = {name_jukebox,   draw_jukebox,   NULL,             NULL,          focus_jukebox,  hints_jukebox,   jb_open,        jb_leave},
    [P_SETTINGS]  = {name_settings,  draw_settings,  activate_settings, answer_settings,    focus_settings, hints_settings,  enter_settings, NULL},
    [P_CUSTOMIZE] = {name_customize, draw_customize, NULL,             NULL,          NULL,           hints_customize, NULL,           NULL},
    [P_STORY]     = {name_story,     draw_story,     se_activate,      se_answer,     focus_story,    hints_story,     NULL,           se_leave},
    [P_POKEMON]   = {name_pokemon,   draw_pokemon,   activate_pokemon, NULL,          focus_pokemon,  hints_pokemon,   pk_enter,       leave_pokemon},
};


/* ---- Input: activating items, touch, focus ---- */
/* Left / right / A on a settings row: refused when the Switch holds it or its dependency is off; a range clamps, a select wraps. */
static void rand_type(void);
static void rand_reroll(void);
static void change_row(int i, int dir)
{
    const LRow* r = &ld->rows[i];
    if (r->kind == LK_TEXT || r->kind == LK_BUTTON) {   /* the randomizer's Seed and New seed, its Your save (the only ones gen.js makes) */
        if (!strcmp(r->id, "randomizerSeed")) rand_type();
        else if (!strcmp(r->id, "randomizer-reroll")) rand_reroll();
        else if (!strcmp(r->id, "randomizer-apply")) rz_apply_ask();
        else if (!strcmp(r->id, "randomizer-spoilers")) rz_spoilers_open();
        (void)dir;
        return;
    }
    if (!strcmp(r->id, "switch.storyHero")) imp_select(NULL);   /* (an imported character would win over the row: importpage.h) */
    if (held(i) && own_entry(r->id) >= 0) {   /* held: the in-game value goes, the Switch's tuning applies again */
        shared_user_changed(i);
        say("The in-game value is removed: the Switch's value applies again.");
        return;
    }
    if (held(i)) { say("%s", ld->locked_note); return; }
    if (!dep_on(i)) { say("This only matters with %s set.", TR(ld->rows[r->dep].label)); return; }
    int c = choice[i] + dir;
    if (r->kind == LK_RANGE) c = c < 0 ? 0 : c >= r->nopts ? r->nopts - 1 : c;
    else c = (c + r->nopts) % r->nopts;
    choice[i] = c;
    shared_user_changed(i);
    if (!strcmp(r->id, "randomizer") && !strcmp(r->opts[c].value, "true")) {   /* the run's seed, shown as it is made */
        if (!rand_seed[0]) rand_new_seed();
        say("Randomizer seed %s: a new save takes it.", rand_seed);
    }
}

/* A or B on the question: only a yes reaches the page's answer(), which knows from asking_kind what was asked. */
static void answer(int yes)
{
    const char* q = asking;
    asking = NULL;
    if (!yes || !q) return;
    if (PAGES[page].answer) PAGES[page].answer();
}

/* How input becomes action. Each frame's draw functions register Items (kind, arg, rectangle); the focus is an index among
 * the focusable ones (resolve_focus), and A, left / right and a touch all end here with the focused or touched item:
 * kind says which control, arg which one, dir -1 / 1 for left / right (A and touch give 1). Kinds not handled here go to
 * the page's own activate in PAGES. */
static void activate(int kind, int arg, int dir)
{
    switch (kind) {
    case I_NAV: go(arg); break;
    case I_SET_SEARCH: search_edit(); break;
    case I_SUBTAB: set_search[0] = 0; subtab = arg; settings_scroll = 0; focus[P_SETTINGS] = 0; in_nav = 1; break;
    case I_PLAY: play(); break;
    case I_ROW: change_row(arg, dir); break;
    case I_BACKUP: {
        int n = backup_saves("manual");
        list_backups();
        if (n > 0) say("Saved %d memory card file%s to the backup folder.", n, n == 1 ? "" : "s");
        else if (!n) say("No memory card files to back up yet.");
        else say("The backup failed: is the SD card full?");
        break;
    }
    case I_SAVES_VIEW: saves_view = arg; focus[P_SAVES] = 0; if (!arg) slots_list(); if (arg == 2) { gci_result[0] = 0; gci_scan(); } break;
    case I_GCI_ROW: gci_ask(arg); break;
    case I_GCI_EXPORT: gci_do_export(); break;
    case I_SLOT_NEW: slot_new(); break;
    case I_SLOT_USE:
        if (arg < nsslots) {
            if (slot_use(sslots[arg].n)) { slots_list(); say("%s plays save %d from now on.", gm->name, sslots[arg].n); }
            else say("Couldn't write the save to use. Check the SD card.");
        }
        break;
    case I_SLOT_DEL:
        if (arg < nsslots) { slot_asked = sslots[arg].n; asking = "Delete this save? It is backed up first: Restore a backup brings it back, after choosing this save again."; asking_kind = I_SLOT_DEL; }
        break;
    case I_PICK: if (nbackups) backup_pick = (backup_pick + (dir < 0 ? 1 : nbackups - 1)) % nbackups; break;
    case I_RESTORE: if (nbackups) { asking = "Restore this backup? Your current saves are backed up first."; asking_kind = I_RESTORE; } break;
    case I_AUTOBK: auto_backups = !auto_backups; break;
    case I_YES: answer(1); break;
    case I_NO: answer(0); break;
    case I_GAME: switch_game(arg); break;
    case I_TRACK: jb_sel = arg; jb_pick(jb_at(arg)); break;
    case I_JBPLAY: jb_pick(jb_playing >= 0 ? jb_playing : jb_at(jb_sel)); break;
    case I_JBPREV: jb_step(-1); break;
    case I_JBNEXT: jb_step(1); break;
    case I_JBTAB: jb_tab_set(arg); break;
    case I_JBVIZ: jb_visual_on = !jb_visual_on; break;
    case I_JBFAV: jb_fav_toggle(jb_playing >= 0 ? jb_playing : jb_at(jb_sel)); break;
    case I_JBSTOP: jb_stop(); break;
    case I_JBLOOP: jb_repeat_next(); break;
    case I_JB_SHUFFLE: jb_shuffle_toggle(); break;
    case I_JB_ALBUM: jb_album_pick(arg); break;
    case I_JB_SEARCH: case I_JB_SORT: case I_JB_SEEK: case I_JB_VOLUME: case I_JB_OWN: case I_JB_OWN_SEARCH: case I_JB_OWN_PICK: jb_activate(kind, arg); break;
    case I_HERO_COLOR_HERO: hero_color_select(hero_color_step(hero_color_hero, arg)); break;
    case I_HERO_COLOR_REGION: {
        int n = (int)colo_hero_colors[hero_color_hero].nregions;
        if (n > 0) hero_color_region = (hero_color_region + arg + n) % n;
        break;
    }
    case I_HERO_COLOR_STORY: {
        const int row = hero_story_row(), option = hero_story_option(hero_color_hero);
        if (row < 0 || option < 0) { say("Story hero selection is unavailable."); break; }
        choice[row] = option;
        imp_select(NULL);
        say("You play the story as %s.", TR(colo_hero_colors[hero_color_hero].label));
        break;
    }
    case I_HERO_COLOR_STORY_CLEAR: {
        const int row = hero_story_row(), option = hero_story_option(-1);
        if (row < 0 || option < 0) { say("The save's own hero option is unavailable."); break; }
        choice[row] = option;
        imp_select(NULL);
        say("Each save will use its own hero.");
        break;
    }
    case I_HERO_COLOR_EDIT: hero_color_edit(); break;
    case I_IMP_OPEN: case I_IMP_ROW: case I_IMP_ROLE: case I_IMP_REMOVE: case I_IMP_CLOSE: imp_activate(kind, arg, dir); break;
    case I_HC_COPY: hc_preset_copy(); break;
    case I_HC_PASTE: hc_preset_paste(); break;
    case I_HERO_COLOR_SLIDER: break;   /* moved with left/right or a touch */
    case I_HERO_ANIM: stage_pause(&hero_stage); break;
    case I_HERO_MOTION: hero_motion_step(arg); break;
    case I_HERO_MOTION_OPEN: {   /* the focus starts on the current motion: its place among the rows */
        hero_motion_menu = 1; focus[P_CUSTOMIZE] = 0;
        for (int k = 0; k < hero_motion; k++) focus[P_CUSTOMIZE] += hero_motion_has(k);
        focus_want(-1, -1);
        break;
    }
    case I_HERO_MOTION_PICK:
        hero_motion = arg;   /* (heroload.h makes the model with that clip) */
        hero_motion_menu = 0;
        focus_want(I_HERO_MOTION_OPEN, 0);
        break;
    default:   /* the page's own (its row in PAGES) */
        if (PAGES[page].activate) PAGES[page].activate(kind, arg, dir);
        break;
    case I_HERO_COLOR_RESET: {
        HeroColorChoice previous = hero_color_choice[hero_color_hero][hero_color_region];
        memset(&hero_color_choice[hero_color_hero][hero_color_region], 0, sizeof previous);
        if (!hero_colors_save()) { hero_color_choice[hero_color_hero][hero_color_region] = previous; say("Couldn't save player colors. Check the SD card."); }
        else { hero_preview_invalidate(0); say("Region reset to its original color."); }
        break;
    }
    case I_HERO_COLOR_RESET_ALL: {
        HeroColorChoice previous[COLO_HERO_COLOR_MAX_REGIONS];
        memcpy(previous, hero_color_choice[hero_color_hero], sizeof previous);
        memset(hero_color_choice[hero_color_hero], 0, sizeof previous);
        if (!hero_colors_save()) { memcpy(hero_color_choice[hero_color_hero], previous, sizeof previous); say("Couldn't save player colors. Check the SD card."); }
        else { hero_preview_invalidate(0); say("%s reset to its original colors.", TR(colo_hero_colors[hero_color_hero].label)); }
        break;
    }
    }
}

/* A touch released near where it began: the topmost item under it (items drawn last are checked first). The focus moves
 * there; sliders and select rows read where on the control the finger landed. With a question open only Yes / No count.
 * Returns the menus' sound of the button the tap stands for (-1: it hit nothing): B's for No and for the page's name
 * (back to the main menu), ZL / ZR's and L / R's for a section's arrow and another page's tab, A's for the rest. */
static int tap(float x, float y)
{
    for (int i = nitems - 1; i >= 0; i--) {
        Item* it = &items[i];
        if (asking && it->kind != I_YES && it->kind != I_NO) continue;
        if (x < it->r.x || x >= it->r.x + it->r.w || y < it->r.y || y >= it->r.y + it->r.h) continue;
        const int se = it->kind == I_NO || (it->kind == I_NAV && it->arg == P_PLAY && page != P_PLAY) ? UI_SE_BACK
                     : it->kind == I_SUBTAB || it->kind == I_NAV ? UI_SE_MOVE : UI_SE_OK;
        /* the focus follows the touch */
        int k = 0;
        for (int j = 0; j < nitems; j++) if (focusable(&items[j])) { if (j == i) { focus[page] = k; break; } k++; }
        if (focusable(it) && PAGES[page].focus_moved) PAGES[page].focus_moved(it);   /* (as resolve_focus: what the page keeps of it) */
        if (it->kind == I_ROW) {
            const LRow* r = &ld->rows[it->arg];
            in_nav = 0;
            float cx = it->r.x + it->r.w - CTRL_W - 20;
            if (r->kind == LK_RANGE && x >= cx && !held(it->arg) && dep_on(it->arg)) {   /* the slider: where it was touched */
                float f = (x - cx - 8) / (CTRL_W - 16);
                choice[it->arg] = (short)fminf(r->nopts - 1, fmaxf(0, roundf(f * (r->nopts - 1))));
                shared_user_changed(it->arg);
            } else activate(I_ROW, it->arg, r->kind == LK_SELECT && x >= cx && x < cx + CTRL_W / 2 ? -1 : 1);
        } else if (it->kind == I_TB_F && it->arg == TF_SCALE) tp_size_touch(x - it->r.x, it->r.w);
        else if (it->kind == I_PICK) activate(I_PICK, 0, x < it->r.x + it->r.w / 2 ? 1 : -1);
        else activate(it->kind, it->arg, 1);
        return se;
    }
    return -1;
}

static const Item* j_focused(void)
{
    int k = 0;
    for (int j = 0; j < nitems; j++) if (focusable(&items[j]) && k++ == focus[page]) return &items[j];
    return NULL;
}

/* the focus: an index among this frame's focusable items */
static void resolve_focus(void)
{
    if (!asking && (page == P_CUSTOMIZE || page == P_JUKEBOX || page == P_POKEMON)) focus_keep();
    int k = 0, n = 0;
    page_drawn = 1;
    if (page_back == page) {   /* the item the page had the focus on when it was left (go, state.h) */
        page_back = -1;
        int found = 0;
        for (int j = 0, at = 0; j < nitems && !found; j++) {
            if (!focusable(&items[j])) continue;
            if (items[j].kind == page_left[page].kind && items[j].arg == page_left[page].arg) { focus[page] = at; found = 1; }
            at++;
        }
        if (!found) focus[page] = 0;   /* (gone: the first, as before) */
    }
    for (int j = 0; j < nitems; j++) if (focusable(&items[j])) n++;
    if (focus[page] >= n) focus[page] = n ? n - 1 : 0;
    if (focus[page] < 0) focus[page] = 0;
    focused_kind = focused_arg = -1;
    for (int j = 0; j < nitems; j++) {
        if (!focusable(&items[j]) || k++ != focus[page]) continue;
        focused_kind = items[j].kind; focused_arg = items[j].arg;
        if (PAGES[page].focus_moved) PAGES[page].focus_moved(&items[j]);
    }
    focus_kept(j_focused());
}

/* ---------------------------------------------------------------- the directions
 * The d-pad, or the left stick read as a position: a direction counts from 60% of the way out and lets go below
 * 35% (libnx's stick "buttons" flicker at their edge), only along the axis the stick is clearly pushed along.
 * Each repeats while held: after 420 ms, then every 140 ms. */
static int stick_dir;
static int dir_stick;
static int dir_accel = 1;   /* how many steps a repeat of a held direction takes: more the longer it is held (sliders) */   /* the direction is the stick's: it moves the focus, and never changes a value (only the d-pad does) */
static int read_dir(PadState* pad)
{
    u64 b = padGetButtons(pad);
    dir_stick = 0;
    if (b & HidNpadButton_Up) return D_UP;
    if (b & HidNpadButton_Down) return D_DOWN;
    if (b & HidNpadButton_Left) return D_LEFT;
    if (b & HidNpadButton_Right) return D_RIGHT;
    dir_stick = 1;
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

/* Up or down (d -1 or 1): along a list, its next row (the list's keep-in-view scrolls it); else the nearest item that
 * way on the screen, one overlapping it from side to side first (a row of buttons: down went to the next button of the
 * row, to its right, the user, 2026-12-09); nothing that way: the next item, as before. */
static int list_kind(int kind) { return kind == I_HERO_MOTION_PICK || kind == I_TRACK || kind == I_DEX || kind == I_ROW
                                       || kind == I_SE_NAV || kind == I_SE_CARD || kind == I_SE_PICK || kind == I_SE_SHOPROW
                                       || kind == I_TB_PICK || kind == I_RZ_ROW; }
static void move_vertical(int d)
{
    int idx[256], n = 0;
    for (int j = 0; j < nitems; j++) if (focusable(&items[j])) idx[n++] = j;
    const int from = focus[page];
    if (from < 0 || from >= n) { if (d > 0) focus[page]++; else if (focus[page] > 0) focus[page]--; return; }
    const Item* f = &items[idx[from]];
    const int next = from + d;
    if (list_kind(f->kind) && next >= 0 && next < n && items[idx[next]].kind == f->kind) { focus[page] = next; return; }
    const float fy = f->r.y + f->r.h / 2, fx0 = f->r.x, fx1 = f->r.x + f->r.w;
    float best = 1e9f;
    int pick = -1;
    for (int k = 0; k < n; k++) {
        if (k == from) continue;
        const Item* it = &items[idx[k]];
        const float dy = (it->r.y + it->r.h / 2 - fy) * d;
        if (dy <= 10) continue;
        const float gap = it->r.x > fx1 ? it->r.x - fx1 : fx0 > it->r.x + it->r.w ? fx0 - (it->r.x + it->r.w) : 0;
        const float score = dy + 3 * gap + (gap > 0 ? 200 : 0);
        if (score < best) { best = score; pick = k; }
    }
    if (pick >= 0) focus[page] = pick;
    else if (next >= 0 && next < n) focus[page] = next;
}

static int dir_repeat;   /* the direction is held (a repeat), not just pressed */
/* One direction step (d-pad or stick, repeats included). Special cases first (lists that go round, the saves and settings
 * lists, pages with their own left / right); then up / down move the focus and left / right change a value (d-pad only:
 * the stick never changes values) or move sideways; in the Settings left out of a section goes back to the list. */
static void direction(int d)
{
    if (asking) return;
    if (rz_open) { if (d == D_UP || d == D_DOWN) move_vertical(d == D_DOWN ? 1 : -1); else move_sideways(d == D_LEFT ? -1 : 1); return; }   /* (the spoiler list) */
    if (nui_direction(d)) return;   /* (ui/home.h: the main menu) */
    if (page == P_POKEDEX && dex_search_dir(d == D_UP ? -1 : d == D_DOWN, d == D_LEFT ? -1 : d == D_RIGHT)) return;   /* (the Pokédex's search panel: its rows) */
    /* The songs go round: down on the last to the first, up on the first to the last (a press; held, the list stops at
     * its end). The focus is a place among the rows drawn: the song's, once the list shows that end. */
    if (page == P_JUKEBOX && focused_kind == I_TRACK && jb_vn > 0 &&
        ((d == D_UP && jb_sel == 0) || (d == D_DOWN && jb_sel == jb_vn - 1))) {
        if (dir_repeat) return;
        const int to = d == D_UP ? jb_vn - 1 : 0, first = d == D_UP ? (jb_vn > jb_rows ? jb_vn - jb_rows : 0) : 0;
        focus[page] += (to - first) - (jb_sel - jb_first);
        jb_first = first; jb_sel = to;
        return;
    }
    if (page == P_JUKEBOX && dir_stick && (d == D_LEFT || d == D_RIGHT) && (focused_kind == I_JB_SEEK || focused_kind == I_JB_VOLUME)) return;
    if (page == P_JUKEBOX && jb_direction((d == D_RIGHT) - (d == D_LEFT), (d == D_DOWN) - (d == D_UP))) return;   /* (jukeboxpage.h) */
    if (page == P_POKEDEX && (d == D_UP || d == D_DOWN) && dex_wrap(d == D_UP ? -1 : 1, dir_repeat)) return;
    if (page == P_SAVES && saves_view == 0 && (focused_kind == I_SLOT_USE || focused_kind == I_SLOT_DEL)) {   /* the saves go on past the rows shown */
        if (d == D_DOWN && focused_arg == sslot_first + SLOT_ROWS - 1 && focused_arg + 1 < nsslots) { sslot_first++; return; }
        if (d == D_UP && focused_arg == sslot_first && sslot_first > 0) { sslot_first--; return; }
    }
    if (page == P_SAVES && saves_view == 2 && focused_kind == I_GCI_ROW) {   /* the .gci files go on past the rows shown */
        if (d == D_DOWN && focused_arg == gci_first + GCI_ROWS - 1 && focused_arg + 1 < gci_n) { gci_first++; return; }
        if (d == D_UP && focused_arg == gci_first && gci_first > 0) { gci_first--; return; }
    }
    if (page == P_SETTINGS && in_nav) {   /* the sections: up and down choose one, right goes into it */
        if (d == D_UP || d == D_DOWN) { subtab = (subtab + (d == D_DOWN ? 1 : nsections() - 1)) % nsections(); settings_scroll = 0; focus[P_SETTINGS] = 0; }
        else if (d == D_RIGHT) { in_nav = 0; focus[P_SETTINGS] = 0; }
        return;
    }
    /* in a section: the stick (and the d-pad off a value row) going left with nothing to its left goes back to the section list */
    if (page == P_SETTINGS && !in_nav && d == D_LEFT && (dir_stick || !(focused_kind == I_ROW || focused_kind == I_PICK))) {
        const int was = focus[page];
        move_sideways(-1);
        if (focus[page] == was) in_nav = 1;
        return;
    }
    if (page == P_STORY && (d == D_LEFT || d == D_RIGHT) && !dir_stick && se_direction(d == D_LEFT ? -1 : 1)) return;
    if (tp_here() && (d == D_LEFT || d == D_RIGHT) && !dir_stick && tp_direction(d == D_LEFT ? -1 : 1)) return;
    if (d == D_UP || d == D_DOWN) move_vertical(d == D_DOWN ? 1 : -1);
    else if (!dir_stick && (focused_kind == I_ROW || focused_kind == I_PICK || focused_kind == I_IMP_ROLE)) {
        if (focused_kind != I_ROW || ld->rows[focused_arg].kind < LK_TEXT) activate(focused_kind, focused_arg, d == D_LEFT ? -1 : 1);   /* (Seed, New seed: A only) */
    }
    else if (!dir_stick && focused_kind == I_HERO_COLOR_SLIDER) hc_set(focused_arg, hc_hsv[focused_arg] + (d == D_LEFT ? -1 : 1) * dir_accel * (focused_arg ? 0.02f : 1 / 180.0f));
    else if (!dir_stick && focused_kind == I_HERO_COLOR_HERO) hero_color_select(hero_color_step(hero_color_hero, d == D_LEFT ? -1 : 1));
    else if (!dir_stick && focused_kind == I_HERO_COLOR_REGION) {
        int n = (int)colo_hero_colors[hero_color_hero].nregions;
        if (n > 0) hero_color_region = (hero_color_region + (d == D_LEFT ? n - 1 : 1)) % n;
    }
    else move_sideways(d == D_LEFT ? -1 : 1);
}

/* ---------------------------------------------------------------- start */

static int video_docked;   /* the mode the screen was made for */
#ifdef LGFX_REMAP_H
/* the deko3d build's GPU: gldk's shader cache (its dk-shaders.bin, one folder level under ORRE_DIR: gldk makes only the last)
 * and its image memory: the fonts, both games' art, the 3D place's target (1920x1080 x SUPER docked) with its depth, a map's
 * and the cast's textures, the Pokédex's and Customize's stages */
#define LAUNCHER_DK_CACHE ORRE_DIR "/cache"
#define LAUNCHER_DK_HEAP_MIB 256
#endif
/* The launcher follows its own Output size and Frame Tap rows, as the game it starts does (frametap.h reads these
 * variables): without them a Frame Tap sysmodule made the launcher 1080p with the row off. */
static void output_env(void)
{
    setenv("COLO_FRAME_TAP", !strcmp(row_value("switch.frameTap"), "0") ? "0" : "1", 1);
    const char* size = row_value("switch.outputSize");
    if (!strcmp(size, "720") || !strcmp(size, "1080")) setenv("COLO_OUTPUT", size, 1);
    else unsetenv("COLO_OUTPUT");
}
/* Opens the window at the mode's size (1920x1080 docked, 1280x720 handheld), draws at a fixed 1280x720 logical size, bakes
 * the fonts and loads both games' art. 0: no screen (the caller starts the game with the saved choices). */
/* why (test aid, for A/B runs on the console without a new NRO): KEY=VALUE lines of ORRE_DIR/launcher-env.txt go into the
 * launcher's environment before its renderer starts, over the defaults above it (gldk's SMS_GX_DK_* switches, dexmodel's
 * COLO_DX_ALPHA0, mapbg's COLO_TITLE_SUPER). No file: nothing changes. Each line taken is logged. */
static void launcher_env_file(void)
{
    FILE* f = fopen(ORRE_DIR "/launcher-env.txt", "r");
    if (!f) return;
    char l[256];
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        char* eq = strchr(l, '=');
        if (l[0] == '#' || !eq || eq == l) continue;
        *eq = 0;
        setenv(l, eq + 1, 1);
        colo_log("launcher: launcher-env.txt: %s=%s\n", l, eq + 1);
    }
    fclose(f);
}
static int video_up(void)
{
    SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { colo_log("launcher: SDL_Init: %s\n", SDL_GetError()); return 0; }
    output_env();
    int docked = video_docked = colo_horizon_docked();
    /* (flags 0: SDL makes no GL surface on the console's window. The OpenGL NRO's SDL renderer makes its own; the deko3d one,
     * lgfx on gldk, takes the window itself, with its own shader cache: ORRE_DIR/cache, beside the games' folders, the
     * games' dk-shaders.bin untouched) */
    win = SDL_CreateWindow(ld->str->brand, 0, 0, docked ? 1920 : 1280, docked ? 1080 : 720, 0);
    launcher_env_file();   /* (first: the defaults below keep a value it set) */
#ifdef LGFX_REMAP_H
    /* why: gldk now comes from the game's patched tree (orre/build.sh), whose patch 178 keeps 8 command lists in rotation by
     * default: 16 MiB of upload memory each plus 8 MiB of command memory once used, 120 MiB more than 3. The launcher draws
     * a few hundred draws a frame (mapbg: 180-370, plus the 2D side): two lists a frame at kSubmitDraws 256, which 3 lists
     * cover (the park that needs more comes at 3+ lists a frame, game battles with 500-870 draws). 3 is the count the launcher
     * had before, so its memory stays as it was. A value already in the environment is kept. */
    setenv("SMS_GX_DK_SEGMENTS", "3", 0);
    /* why: measurement only (patch 184, four GPU timestamps a frame, a "gldk: present times" line every 600 frames): how long
     * the GPU waits for the display's image and how long the present takes, beside mapbg's "a frame" lines. Draws nothing. */
    setenv("SMS_GX_DK_PRESENT_TIMES", "1", 0);
    /* why: gldk's render target compression (99zp) for the title's 1920x1080 target, its depth and the window: console A/B
     * 2026-12-22 (title idle 40 s, same place): GPU 5.67 -> 4.82 ms a frame (clear 1.04 -> 0.22), present pass 1.76 -> 1.58,
     * the same picture, no late frames past the first second either way. SMS_GX_DK_COMPRESS=0 in launcher-env.txt: off. */
    setenv("SMS_GX_DK_COMPRESS", "1", 0);
    lgfx_SetDeviceOptions(LAUNCHER_DK_CACHE, LAUNCHER_DK_HEAP_MIB);
#endif
    if (win) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) { colo_log("launcher: no renderer: %s\n", SDL_GetError()); return 0; }
    int ow = 1280, oh = 720;
    SDL_GetRendererOutputSize(ren, &ow, &oh);
    px = ow / 1280.0f;
    SDL_RenderSetLogicalSize(ren, 1280, 720);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    for (int i = 0; i < NFONTS; i++) if (!font_bake(&fonts[i], font_size[i])) { colo_log("launcher: no font texture\n"); return 0; }
    fonts_of = ld;
    for (int i = 0; i < ld->ngames && i < 2; i++) art_load(i);   /* (both games: a game's NRO shows the other too) */
    bg_tex = art[this_game()].bg;
    mark_tex = image(ld->mark_rgba, ld->mark_w, ld->mark_h);
    game_split = this_game() == 1 ? 30.0f : 70.0f;
    game_split_from = game_split_to = game_split;
    game_transition_since = 0;
    colo_log("launcher: %s, %dx%d, %d settings in %d sections, drawn with %s\n", ld->str->brand, ow, oh, ld->nrows, ld->ntabs,
#ifdef LGFX_REMAP_H
             "deko3d (lgfx, gldk)"
#else
             "OpenGL (SDL, Mesa)"
#endif
             );
    return 1;
}

/* Gives back everything video_up made, so the game can have the GPU and the memory. */
/* Every background thread the launcher has, stopped and joined: the one place to add a page's worker. Called once, before the
 * NRO ends (the game next, or back to the Homebrew Menu): the Homebrew loader reuses this process, and a thread still running
 * there (the Manage page's scan of cache/mesa takes minutes) is gone with its stack and code under it. */
static void launcher_stop_workers(void)
{
    bl_stop();     /* (bgload.h: the pages' data reader) */
    mn_stop();     /* (managepage.h: the disk scan / delete) */
    jb_prefs_save();
    jb_close(0);   /* (the jukebox: its worker, the audio device; the game wants the audio) */
    title_stop();  /* (titlestage.h: the start screen's model reader) */
    title_music_free();   /* (titlemusic.h: its decoder, its device) */
    dp_stop();     /* (dexpage.h: the later generations' reader) */
    dex_cry_stop();
    hero_preview_stop();   /* (heroload.h) */
    mi_stop();   /* (mirorface.h: its reader; video_down has stopped it but for a launcher without a screen) */
    pf_stop();   /* (playfade.h: Play's backup and hero paint) */
    colo_log("launcher: workers stopped\n");
}

static void video_down(void)
{
    pf_part(NULL);   /* (playfade.h: after a Play, the parts' times) */
    for (int i = 0; i < NFONTS; i++) { if (fonts[i].tex) SDL_DestroyTexture(fonts[i].tex); fonts[i].tex = NULL; free(fonts[i].extra); fonts[i].extra = NULL; }
    ui_sound_free();
    pf_part("fonts, menu sounds");
    title_free();   /* (the start screen: its reader joined, its models and textures) */
    pf_part("title");
    mapbg_free();   /* (the menus' 3D place: the same) */
    pf_part("place");
    title_music_free();   /* (before SDL_Quit; decoded again after a screen change) */
    pf_part("title music");
    art_free();   /* (bg_tex is one of art's) */
    if (mark_tex) SDL_DestroyTexture(mark_tex);
    bg_tex = mark_tex = NULL;
    dx_textures_free();
    dx_model_free();
    stage_free(&dx_stage);
    hero_preview_invalidate(1);
    stage_free(&hero_stage);
    tf_free();   /* (the Story editor's portraits) */
    mi_stop();   /* (mirorface.h) */
    for (int i = 0; i < 2; i++) { if (jb_tiles[i].tex) SDL_DestroyTexture(jb_tiles[i].tex); jb_tiles[i].tex = NULL; jb_tiles[i].tried = 0; }
    for (int i = 0; i < 3; i++) { if (hc_bar[i]) SDL_DestroyTexture(hc_bar[i]); hc_bar[i] = NULL; }
    pf_part("art, Pokedex, hero, portraits");
    /* (every texture above is gone before the renderer: with lgfx a texture kept past it is freed memory, not an SDL
     * texture SDL would refuse; the models' GL programs and framebuffer next, then the renderer, which stops gldk) */
    dexmodel_shutdown();
    pf_part("models' programs");
    if (ren) SDL_DestroyRenderer(ren);
    pf_part("renderer");
    if (win) SDL_DestroyWindow(win);
    ren = NULL; win = NULL;
    SDL_Quit();
    pf_part("window, SDL");
}

/* the screen as launcher-shot<tag>.ppm in the game's folder (the test aids below) */
static void shot_write(const char* tag)
{
    int w = 0, h = 0; SDL_GetRendererOutputSize(ren, &w, &h);
    u8* p = malloc((size_t)w * h * 4);
    SDL_RenderSetLogicalSize(ren, 0, 0);
    if (p && SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_RGBA32, p, w * 4) == 0) {
        char name[64];
        snprintf(name, sizeof name, "/launcher-shot%s.ppm", tag);
        FILE* f = fopen(gpath(name), "wb");
        if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); for (int i = 0; i < w * h; i++) fwrite(p + 4 * i, 1, 3, f); fclose(f); }
        colo_log("launcher: shot%s %dx%d\n", tag, w, h);
    }
    free(p);
    SDL_RenderSetLogicalSize(ren, 1280, 720);
}

/* test aid: COLO_LAUNCHER_SCRIPT=<frames>:<what> ... in settings.txt drives the launcher without a controller: after
 * that many frames, a button (A B X Y L R ZL ZR PLUS MINUS UP DOWN LEFT RIGHT), shot (launcher-shot-<n>.ppm), say (a
 * toast) or end (exit). 1 when a step is due: *button and *dir then hold its press. */
typedef struct { char text[1024]; int at, wait, shots; } Script;
static int script_step(Script* sc, u64* button, int* dir)
{
    static const struct { const char* name; u64 button; int dir; } KEY[] = {
        {"A", HidNpadButton_A, 0}, {"B", HidNpadButton_B, 0}, {"X", HidNpadButton_X, 0}, {"Y", HidNpadButton_Y, 0},
        {"L", HidNpadButton_L, 0}, {"R", HidNpadButton_R, 0}, {"ZL", HidNpadButton_ZL, 0}, {"ZR", HidNpadButton_ZR, 0},
        {"PLUS", HidNpadButton_Plus, 0}, {"MINUS", HidNpadButton_Minus, 0},
        {"UP", 0, D_UP}, {"DOWN", 0, D_DOWN}, {"LEFT", 0, D_LEFT}, {"RIGHT", 0, D_RIGHT}};
    int frames = 0, len = 0;
    char what[16];
    *button = 0; *dir = 0;
    if (sscanf(sc->text + sc->at, " %d:%15s%n", &frames, what, &len) != 2 || ++sc->wait < frames) return 0;
    sc->at += len; sc->wait = 0;
    colo_log("launcher: script %s at %llu ms\n", what, (unsigned long long)(armTicksToNs(armGetSystemTick()) / 1000000));
    for (size_t i = 0; i < sizeof KEY / sizeof *KEY; i++) if (!strcmp(what, KEY[i].name)) { *button = KEY[i].button; *dir = KEY[i].dir; }
    if (!strcmp(what, "shot")) { snprintf(shot_tag, sizeof shot_tag, "-%d", sc->shots++); shot_due = 1; }   /* (this turn's frame: draw()) */
    if (!strcmp(what, "say")) say("A toast over the page, as a long message of the launcher would show it.");
    if (!strcmp(what, "end")) result = 0;
    return 1;
}

/* The launcher's whole run, called before the game starts (1: start the game, 0: exit to the Homebrew menu). Order: game
 * context and saved choices, test aids from settings.txt, then the loop below (input, draw, repeat), and last what the
 * start needs (story, env file, backup, the next NRO). */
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
#endif
    mkdir(DIR_, 0755);
    choices_load();
    hero_colors_load();
    prompts_make();
    ui_language();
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
    int switch_after_video = 0;
    char switch_to[32] = "";
    int shot_after = 30; char open_page[32] = "";
    static Script script;
    int shot = 0;   /* test aid: COLO_LAUNCHER_SHOT=1 writes the Play page to launcher-shot.ppm and exits */   /* test aid: COLO_LAUNCHER_SWITCH=<game> chooses that game at once, as its tab */
    FILE* sf = fopen(gpath("/settings.txt"), "r");
    if (sf) {
        char l[1024];   /* (a COLO_LAUNCHER_SCRIPT line is long) */
        while (fgets(l, sizeof l, sf)) {
            if (!strncmp(l, "COLO_LAUNCHER_AUTOPLAY=1", 24)) autoplay = 1;
            if (!strncmp(l, "COLO_LAUNCHER_SWITCH=", 21)) sscanf(l + 21, "%31s", switch_to);
            if (!strncmp(l, "COLO_LAUNCHER_SHOT=", 19)) { shot_after = atoi(l + 19); shot = shot_after > 0; if (shot_after == 1) shot_after = 30; }
            /* test aids: COLO_LAUNCHER_PAGE=<jukebox|saves|settings|news> opens that page; COLO_LAUNCHER_JUKEBOX=<n> plays the
             * nth song once the list is read (COLO_LAUNCHER_SHOT=<frames> then waits that many frames for the shot) */
            if (!strncmp(l, "COLO_LAUNCHER_PAGE=", 19)) sscanf(l + 19, "%31[^\r\n]", open_page);
            if (!strncmp(l, "COLO_LAUNCHER_JUKEBOX=", 22)) jb_autoplay = atoi(l + 22);
            if (!strncmp(l, "COLO_TITLE_SONG=", 16)) title_music_song = atoi(l + 16);
            if (!strncmp(l, "COLO_LAUNCHER_SCRIPT=", 21)) snprintf(script.text, sizeof script.text, "%s", l + 21);
        }
        fclose(sf);
    }
    result = -1;
    if (switch_to[0]) {
        colo_log("launcher: COLO_LAUNCHER_SWITCH: %s\n", switch_to);
#ifdef ORRE_LAUNCHER
        switch_after_video = 1;
#else
        for (int i = 0; i < ld->ngames; i++) if (!strcmp(ld->games[i].id, switch_to)) switch_game(i);
        if (result < 0) colo_log("launcher: no switch: %s\n", toast);
#endif
    }
    if (result >= 0) {}
    else if (autoplay) { colo_log("launcher: COLO_LAUNCHER_AUTOPLAY: Play\n"); result = 1; }
    else if (!video_up()) { video_down(); result = 1; }   /* no screen: the game as before, with the choices saved last time */
    else {
        if (switch_after_video) for (int i = 0; i < ld->ngames; i++)
            if (!strcmp(ld->games[i].id, switch_to)) switch_game(i);
        u64 held_since = 0, last_repeat = 0, zheld_since = 0, zlast = 0, last_z = 0;
        int last_dir = D_NONE;
        int touching = 0; float tx0 = 0, ty0 = 0, tx = 0, ty = 0, sx0 = 0, sy0 = 0;   /* (sx0, sy0: where it went down, kept for the swipe) */
        Swipe swipe = {0};
        for (int p = 0; p < NPAGES && open_page[0]; p++) if (!strcasecmp(open_page, page_name(p))) { colo_log("launcher: COLO_LAUNCHER_PAGE: %s\n", open_page); go(p); }
        bl_start();   /* (bgload.h: the pages' data on its own thread) */
        draw(); resolve_focus();
        while (result < 0) {
            if (disc_notice_due) {   /* (a disc that isn't the original: told once for each disc file, as the PC's message) */
                say("Your disc isn't the original (it looks modified). Later generations' features may crash with it.");
                disc_notice_told();
            }
            frame_step("focus");   /* (resolve_focus after the last frame's present) */
            if (!appletMainLoop()) { result = 0; break; }
            /* docked or handheld: the screen made again at the mode's resolution */
            output_env();
            if (colo_horizon_docked() != video_docked) {
                colo_log("launcher: %s now\n", video_docked ? "handheld" : "docked");
                video_down();
                if (!video_up()) { video_down(); result = 1; break; }
            }
            /* One loop turn: directions with hold-repeat (and ZL / ZR repeat), then ONE button action per turn, in this priority
             * order (a question first, then page changes, then page-specific buttons, then A on the focused item, then a direction
             * step), then touch (touch.h: a tap or a swipe, which the menus' sound then has as a button's), the sound, the right
             * stick, then draw. */
            frame_step("applet");
            padUpdate(&pad);
            u64 down = padGetButtonsDown(&pad), held = padGetButtons(&pad), now = armGetSystemTick();
            int d = read_dir(&pad), step = D_NONE;
            u64 sbutton = 0; int sdir = 0;
            if (script.text[0]) script_step(&script, &sbutton, &sdir);
            down |= sbutton;
            /* the songs' list goes faster the longer it is held: every 140 ms, from 1.5 s every 60, from 3 s every 25 */
            const u64 held_ns = armTicksToNs(now - held_since);
            const u64 every = (page == P_JUKEBOX && focused_kind == I_TRACK) || (page == P_POKEDEX && focused_kind == I_DEX)
                || rz_open || (page == P_STORY && (list_kind(focused_kind) || focused_kind == I_SE_FIELD))
                ? (held_ns > 3000000000ull ? 25000000ull : held_ns > 1500000000ull ? 60000000ull : 140000000ull) : 140000000ull;
            /* a colour's or a Pokémon's size's slider: slow at first, then quicker the longer it is held (every 90 ms, from 1.5 s every 40 and 3 steps at a time, from 3 s every 25 and 8) */
            const int on_slider = (page == P_CUSTOMIZE && focused_kind == I_HERO_COLOR_SLIDER) || (tp_here() && focused_kind == I_TB_F && focused_arg == TF_SCALE);
            dir_accel = on_slider ? (held_ns > 3000000000ull ? 8 : held_ns > 1500000000ull ? 3 : 1) : 1;
            const u64 every_now = on_slider ? (held_ns > 3000000000ull ? 25000000ull : held_ns > 1500000000ull ? 40000000ull : 90000000ull) : every;
            dir_repeat = 0;
            if (d != last_dir) { step = d; held_since = last_repeat = now; }
            else if (d && held_ns > 420000000ull && armTicksToNs(now - last_repeat) > every_now) { step = d; last_repeat = now; dir_repeat = 1; }
            last_dir = d;
            u64 z = held & (HidNpadButton_ZL | HidNpadButton_ZR);   /* ZL/ZR repeat too */
            if (z != last_z) zheld_since = zlast = now;
            else if (z && armTicksToNs(now - zheld_since) > 420000000ull && armTicksToNs(now - zlast) > 140000000ull) { down |= z; zlast = now; }
            last_z = z;

            if (sdir) step = sdir;
            if (gsw_busy(&gsw) || pf_busy()) { down = 0; step = D_NONE; }   /* (the game switch, Play's fade: a moment without buttons) */

            /* Minus has another job on these pages: there a short press does it, a held one switches the music */
            static u64 minus_since;
            static int minus_taken;
            if (page == P_JUKEBOX || page == P_STORY || page == P_SETTINGS || page == P_POKEDEX) {
                if (down & HidNpadButton_Minus && !sbutton) { minus_since = now; minus_taken = 1; down &= ~(u64)HidNpadButton_Minus; }
                if (minus_taken && !(held & HidNpadButton_Minus)) { minus_taken = 0; down |= HidNpadButton_Minus; }
                else if (minus_taken && armTicksToNs(now - minus_since) > 700000000ull) { minus_taken = 0; title_music_toggle(); }
            } else minus_taken = 0;

            /* (the menus' sound: which one, from what was pressed and whether it moved anything) */
            const int at_page = page, at_focus = focus[page], at_subtab = subtab, at_menu = nui.menu, at_asking = asking != NULL;

            if (asking) {
                if (down & HidNpadButton_A) answer(1);
                else if (down & HidNpadButton_B) answer(0);
            } else if (page == P_CUSTOMIZE && hero_motion_menu && (down & HidNpadButton_B)) { hero_motion_menu = 0; focus_want(I_HERO_MOTION_OPEN, 0); }   /* (the Motion menu: A picks, B closes) */
            else if (page == P_CUSTOMIZE && hero_motion_menu && (down & (HidNpadButton_L | HidNpadButton_R))) {}
            else if (page == P_CUSTOMIZE && imp_open_ && (down & HidNpadButton_B)) imp_close();
            else if (page == P_CUSTOMIZE && imp_open_ && (down & (HidNpadButton_L | HidNpadButton_R | HidNpadButton_Y))) {}
            else if (rz_buttons(down)) {}   /* (the spoiler list: it takes every button but A) */
            else if (page == P_POKEDEX && dex_modal() && (down & (HidNpadButton_L | HidNpadButton_R | HidNpadButton_X))) {}   /* (the search panel: B closes it first) */
            else if (page == P_JUKEBOX && jb_own_on && (down & (HidNpadButton_B | HidNpadButton_X | HidNpadButton_Y | HidNpadButton_L | HidNpadButton_R | HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Plus | HidNpadButton_Minus | HidNpadButton_StickL | HidNpadButton_StickR | HidNpadButton_StickRLeft | HidNpadButton_StickRRight))) { if (down & HidNpadButton_B) jb_own_close(); else if (down & HidNpadButton_Minus) jb_activate(I_JB_OWN_SEARCH, 0); }   /* (the list of the player's music) */
            else if (page == P_PLAY && nui.on && !nui.menu && (down & (HidNpadButton_L | HidNpadButton_R))) {}   /* (the title screen: A first) */
            else if (page == P_PLAY && nui.on && nui.menu && (down & HidNpadButton_B)) nui.menu = 0;
            else if (down & HidNpadButton_L) go(page_adjacent(page, -1));
            else if (down & HidNpadButton_R) go(page_adjacent(page, 1));
            else if (down & HidNpadButton_Plus) { if (!(tp_here() && tp_modal) && !(page == P_POKEDEX && dex_modal())) play(); }   /* (starts the shown game; HOME leaves) */
            else if (tp_here() && tp_modal && (down & HidNpadButton_B)) tp_back();
            else if (tp_here() && tp_modal && (down & HidNpadButton_Minus)) tp_minus();
            else if (tp_here() && tp_modal && (down & (HidNpadButton_X | HidNpadButton_Y | HidNpadButton_L | HidNpadButton_R))) {}
            else if (page == P_JUKEBOX && ld->ngames > 1 && (down & HidNpadButton_X)) jb_album_pick(1 - jb_album_shown());   /* (the other game's album: jukeboxpage.h) */
            else if (down & HidNpadButton_X) play();
            else if (page == P_JUKEBOX && (down & HidNpadButton_Minus)) jb_stop();
            else if (page == P_JUKEBOX && (down & HidNpadButton_Y)) jb_repeat_next();
            else if (page == P_JUKEBOX && (down & HidNpadButton_StickL)) jb_shuffle_toggle();
            else if (page == P_JUKEBOX && (down & HidNpadButton_StickR)) jb_fav_toggle(jb_playing >= 0 ? jb_playing : jb_at(jb_sel));
            else if (page == P_JUKEBOX && (down & (HidNpadButton_StickRLeft | HidNpadButton_StickRRight))) jb_step(down & HidNpadButton_StickRRight ? 1 : -1);
            else if (page == P_JUKEBOX && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {
                const int was = jb_tab;
                jb_tab_set((jb_tab + (down & HidNpadButton_ZR ? 1 : 2)) % 3);
                if (jb_tab != was) focus[P_JUKEBOX] = jb_list_focus();   /* the list's first row */
            }
            else if (page == P_POKEDEX && dex_buttons(down)) {}
            else if (page == P_POKEMON && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) pk_box_step(down & HidNpadButton_ZR ? 1 : -1);
            else if (page == P_POKEMON && !tp_modal && (down & HidNpadButton_B) && pk_trade_back()) {}
            else if (page == P_CUSTOMIZE && (down & HidNpadButton_Y)) stage_pause(&hero_stage);
            else if (page == P_STORY && (down & HidNpadButton_B) && se_back()) {}
            else if (page == P_STORY && (down & HidNpadButton_Minus)) se_search();
            else if (page == P_STORY && !se_modal && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) se_set_view(se_view_step(down & HidNpadButton_ZR ? 1 : -1));
            else if (page == P_PLAY && (down & HidNpadButton_Y)) switch_game((this_game() + 1) % ld->ngames);
            else if (page == P_SETTINGS && (down & HidNpadButton_Minus)) search_edit();
            else if (down & HidNpadButton_Minus) title_music_toggle();   /* (after every page's own use of it) */
            else if (down & HidNpadButton_B) { if (page == P_SETTINGS && set_search[0]) search_set(""); else if (page == P_SETTINGS && !in_nav && !nui.on) in_nav = 1; else if (page != P_PLAY) go(P_PLAY); }
            else if (page == P_SETTINGS && set_search[0] && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {}
            else if (page == P_SETTINGS && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {
                subtab = (subtab + (down & HidNpadButton_ZR ? 1 : nsections() - 1)) % nsections();
                settings_scroll = 0; focus[P_SETTINGS] = 0;
            } else if (down & HidNpadButton_A) {
                if (page == P_SETTINGS && in_nav) { in_nav = 0; focus[P_SETTINGS] = 0; }
                else if (focused_kind >= 0) activate(focused_kind, focused_arg, 1);
            } else if (step) direction(step);

            frame_step("buttons");   /* (one button's action: a page's enter, an activate) */
            /* Touch: a drag scrolls a list, turns a model or swipes the main menu (direction(), as the d-pad: its steps and
             * their sound), a short press-and-release is a tap (touch.h); tx0 is set to -1000 once a drag has taken over so
             * the release isn't a tap. Before the sound below, which a tap's and a swipe's step have as the buttons' do. */
            int tapped = -1, listed = 0;   /* listed: a finger drags a list */
            HidTouchScreenState ts = {0};
            if (hidGetTouchScreenStates(&ts, 1) && ts.count > 0) {
                tx = ts.touches[0].x; ty = ts.touches[0].y;   /* (1280x720, as the layout) */
                if (!touching) { touching = 1; tx0 = sx0 = tx; ty0 = sy0 = ty; swipe_down(&swipe); }
                else if (page == P_PLAY && nui.on && nui.menu && !asking) {   /* (half a tile of All-Stars' row, 248 apart, an entry) */
                    const int k = swipe_step(&swipe, sx0, sy0, tx, ty, 124);
                    if (swipe.on) tx0 = -1000;
                    const int was = focus[P_PLAY];
                    if (k) { direction(k > 0 ? D_RIGHT : D_LEFT); if (focus[P_PLAY] == was) swipe_refused(&swipe, k); }
                }
                else if (page == P_SETTINGS && tx > 280 && fabsf(ty - ty0) > TOUCH_SLOP) { settings_scroll = fmaxf(0, settings_scroll - (ty - ty0)); ty0 = ty; tx0 = -1000; listed = 1; }
                else if (page == P_JUKEBOX && jb_touch(tx0, ty0, tx, ty)) { tx0 = -1000; listed = 1; }
                else if (page == P_POKEDEX && dex_pinch(ts.count, tx, ty, ts.touches[1].x, ts.touches[1].y)) { tx0 = -1000; }
                else if (page == P_POKEDEX && stage_touch(&dx_stage, tx0, ty0, tx, ty)) { tx0 = -1000; }
                else if (page == P_CUSTOMIZE && !imp_open_ && (hc_touch(tx0, ty0, tx, ty) || stage_touch(&hero_stage, tx0, ty0, tx, ty))) { tx0 = -1000; }
            } else if (touching) {
                touching = 0;
                dex_pinch(0, 0, 0, 0, 0);
                if (touch_tap(tx0, ty0, tx, ty) && !gsw_busy(&gsw) && !pf_busy() &&
                    !(page == P_JUKEBOX && jb_touch(tx0, ty0, tx, ty)))   /* (a tap on the song's place or the volume: there) */
                    tapped = tap(tx, ty);
            }

            frame_step("touch");
            static ScrollTick scrolled;
            const int ticked = scroll_tick(&scrolled, page == P_JUKEBOX ? jb_first : page == P_SETTINGS ? focus[page] : 0, listed, SDL_GetTicks64());
            if (result < 0) {
                const int moved = page != at_page || focus[page] != at_focus || subtab != at_subtab || nui.menu != at_menu;
                const int se = tapped >= 0 ? tapped
                    : down & HidNpadButton_B && (moved || at_asking) ? UI_SE_BACK
                    : down & HidNpadButton_A ? UI_SE_OK
                    : moved || ticked || (step && (step == D_LEFT || step == D_RIGHT) && (focused_kind == I_ROW || focused_kind == I_PICK)) ? UI_SE_MOVE : -1;
                if (se >= 0) {
                    const int volume = atoi(row_value("volumeMaster")) * atoi(row_value("volumeEffects")) / 100;
                    ui_sound_load(ld, disc, gm->id[0] == 'x', *row_value("volumeMaster") ? volume : 100);
                    ui_sound(se, jb_dev ? jb_dev : title_music_device());
                }
            }

            if (page == P_POKEDEX || page == P_CUSTOMIZE) {
                const HidAnalogStickState rs = padGetStickPos(&pad, 1);
                const float rx = rs.x / (float)JOYSTICK_MAX, ry = rs.y / (float)JOYSTICK_MAX;
                stage_stick(page == P_POKEDEX ? &dx_stage : &hero_stage, rx, ry, !!(down & HidNpadButton_StickR));
            }
            frame_step("sound");
            jb_tick();   /* (the next song, on any page) */
            frame_step("jukebox");
            const int shot_now = shot && result < 0 && ++shot > shot_after;
            if (shot_now) { shot_tag[0] = 0; shot_due = 1; }   /* (written by draw(), before the frame is shown) */
#ifdef ORRE_LAUNCHER
            {   /* the game switch: the other game chosen in its black frame */
                const int to = gsw_step(&gsw, gsw_clock(), gsw_other_ready || !nui_here() || disc_problem || !disc[0] || applet_mode);
                if (to >= 0 && to < ld->ngames) {
                    select_game(ld->games[to].id); game_transition_start(to); gsw_other_ready = 0;
                    nui.last = gsw_clock();   /* (the choosing's time isn't a pause: home.h's own fade between screens stays out) */
                    const u64 t0 = armGetSystemTick();
                    title_music_frame(); draw(); resolve_focus();   /* (its first frame: fonts, its place's screen-sized picture) */
                    colo_log("launcher: the switch's first frame drawn in %d ms\n", (int)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
                    continue;
                }
            }
#endif
            cpu_boost_tick(gsw_clock(), mapbg_revealed() && (gsw_other_ready || ngctx < 2));
            gpu_dock_tick(gsw_clock());
            if (result < 0 && pf_tick()) result = 1;   /* (Play's fade is over: playfade.h) */
            if (result < 0) { title_music_frame(); draw(); resolve_focus(); }
            if (shot_now) result = 0;
        }
        cpu_boost_end(); gpu_dock_end();
        pf_exit_lean();   /* (playfade.h: gldk's lean exit, this last teardown only) */
        video_down();
        pf_step("the screen taken down");
        pf_heap_check();   /* (playfade.h: the leaving's timeline, after a Play) */
    }

    se_flush();           /* (the Story editor's versions: story_for_play compiled the one played) */
    launcher_stop_workers();
    pf_step("workers stopped");
    choices_save();
    shared_env_sync();   /* (both games' launcher.env: Frame Tap, output size, menu language) */
    pf_step("settings saved");
    if (result == 1) {
        env_save();
        pf_step("launcher.env written");
        int n = 0;
        if (pf_backups_taken(&n)) {   /* (made behind the fade) */
            if (n < 0) colo_log("launcher: the save backup before playing failed\n");
            else if (n) colo_log("launcher: %d memory card files backed up before playing\n", n);
        } else if (auto_backups) {
            n = backup_saves("before-play");
            if (n < 0) colo_log("launcher: the save backup before playing failed\n");
            else if (n) colo_log("launcher: %d memory card files backed up before playing\n", n);
        }
        pf_step("saves backed up");
    }
#ifdef ORRE_LAUNCHER
    if (result == 1) {   /* the game's NRO next, told not to show a launcher of its own */
        const LGame* g = &ld->games[this_game()];
        FILE* f = fopen(gpath("/launcher.go"), "w");
        if (f) { fputs("1\n", f); fclose(f); }
        Result rc = next_load(g->nro);
        colo_log("launcher: starting %s (%s): %#x\n", g->name, g->nro, rc);
        pf_step("the game's NRO set as the next");
    }
#endif
    story_close();
    free(choice); choice = NULL;
    colo_log("launcher: %s\n", result == 1 ? "play" : switching >= 0 ? "exit, for the other game" : "exit");
#ifndef ORRE_LAUNCHER
    if (result != 1) colo_horizon_release();   /* (no game ran: the next NRO needs its memory) */
#endif
    return result == 1;
}

#endif
