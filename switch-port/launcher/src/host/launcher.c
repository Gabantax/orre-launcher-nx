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
/* How the pieces fit.
 * Pages: state.h declares the P_ ids, the open page's globals and the PAGES table (one Page row per page: name, draw, input);
 * this file holds the shared parts (games, choices, backups, drawing, input, Play) and includes the page headers late,
 * once the helpers they use exist: ui.h (widgets, tabs, 3D stage), storypage.h, managepage.h, teampage.h, pokepage.h.
 * Build: gen.js makes launcher_data.c (rows, texts, pictures; per game) and launcher_text.h (T_<id>) from the launcher's own
 * src/; setup.sh compiles this file into each game's NRO, launcher/orre/build.sh into the Orre Launcher with -DORRE_LAUNCHER
 * and both games' launcher_data.c. A page that is not in the PC launcher does not belong here, it goes in a *page.h. */
#ifdef __SWITCH__
#include "colo.h"
#include "launcher.h"
#include "launcher_text.h"   /* T_<id>: the launcher's index.html texts (gen.js) */
#include "swonline.h"
#include "fsutil.h"
#include "jukebox.h"
#include "dexdisc.h"
#include "dexhsd.h"
#include "heroretarget.h"
#include "dexmodel.h"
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
    const LRelease* releases; int nreleases; const LStrings* str; const LPalette* pal; const char* autobackup_label; const char* autobackup_help;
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
    extern const LRelease p##lnc_releases[]; extern const int p##lnc_nreleases; extern const LStrings p##lnc_str; extern const LPalette p##lnc_pal; \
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
    d_->locked_note = p##lnc_locked_note; d_->env_order = p##lnc_env_order; d_->releases = p##lnc_releases; d_->nreleases = p##lnc_nreleases; \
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
    static char b[4][360]; static int k;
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
 * The PC launcher's Choose save / Game Pak / BIOS (the Game Boy Advance tab) open a file dialog; a Switch has none, so
 * gen.js (switch.json switchRows, files) makes a select row whose first option carries "@FILES:dir:exts:KEY:check@".
 * Here that row gets a copy of its game's rows with the options listed from ORRE_DIR/dir (None first, then each file
 * the check accepts, by name), each setting KEY to the file's path: env_save writes it as it does any option's lines.
 * Listed again at the start, when the game changes and when Settings opens (files copied by FTP show up). */
#define FILES_MAX 40
typedef struct {
    int row; char dir[48], exts[48], key[40], check[8], none[64];
    int n; LOpt opt[FILES_MAX + 1]; char name[FILES_MAX][96]; char env[FILES_MAX][280];
} FileRow;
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
        f->opt[i + 1] = (LOpt){ f->name[i], f->name[i], f->env[i] };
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

/* the randomizer's seed (the launcher's randomizerSeed): eight hex digits, made when the randomizer is first turned on */
static char rand_seed[9];
static void rand_new_seed(void) { u32 v = 0; randomGet(&v, sizeof v); snprintf(rand_seed, sizeof rand_seed, "%08X", v); }

/* Defaults first, then launcher.txt over them; unknown ids and values are skipped so an older file stays readable. */
static void choices_load(void)
{
    files_scan(gm, NULL);   /* (the GBA tab's files: this game's rows made, their folders listed) */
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

/* Writes the text so a crash can't lose the old file (fsutil: <path>.tmp, then the old one steps aside). */
static int write_file(const char* path, const char* text)
{
    return fs_write_atomic(path, text, strlen(text));
}

/* ---------------------------------------------------------------- Customize: the heroes' colours
 * One choice per hero and region, kept in hero-colors.txt ("hero region RRGGBB" lines, plus "online <hero>" for rooms). */
typedef struct { uint8_t rgb[3]; uint8_t set; } HeroColorChoice;
static HeroColorChoice hero_color_choice[COLO_HERO_COLOR_HERO_COUNT][COLO_HERO_COLOR_MAX_REGIONS];
static int hero_color_hero, hero_color_region, hero_online = -1;
static void hero_preview_invalidate(int source_changed);
static void hc_flush(int now);

static int hero_color_game_mask(void) { return !strcmp(gm->id, "xd") ? 2 : 1; }
static int hero_color_available(int hero) { return hero >= 0 && hero < COLO_HERO_COLOR_HERO_COUNT && (colo_hero_colors[hero].games & hero_color_game_mask()); }
/* the hero's number in the rooms' wire format (its place in ids[]), -1 for a hero rooms can't carry */
static int hero_color_online_number(int hero)
{
    static const char* const ids[] = {"wes", "brendan", "may", "red", "leaf"};
    for (int i = 0; hero >= 0 && hero < COLO_HERO_COLOR_HERO_COUNT && i < (int)(sizeof ids / sizeof ids[0]); i++)
        if (!strcmp(colo_hero_colors[hero].id, ids[i])) return i;
    return -1;
}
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
    hero_online = -1;
    FILE* f = fopen(HERO_COLORS_FILE, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        char hero_id[32], region_id[32], hex[16];
        const int fields = sscanf(line, "%31s %31s %15s", hero_id, region_id, hex);
        if (fields == 2 && !strcmp(hero_id, "online")) {
            for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++)
                if (hero_color_available(h) && hero_color_online_number(h) >= 0 && !strcmp(region_id, colo_hero_colors[h].id))
                    hero_online = h;
            continue;
        }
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
    if (hero_online >= 0 && n < sizeof text)
        n += (size_t)snprintf(text + n, sizeof text - n, "online %s\n", colo_hero_colors[hero_online].id);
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
    snprintf(out, n, "COLO_RANDOMIZER=%s:%u:%u", rand_seed, options, gens);
    return 1;
}

/* the online room to join at this Play (- on the Play page, join_room), as "KQ7-M2D"; never kept for the next Play */
static char join_code[8];
/* the player's name in rooms (COLO_ONLINE_NAME), kept in online-name.txt */
static char online_name[24] = "Switch";
#define NAMEFILE gpath("/online-name.txt")
static int nrooms = -2;          /* the Online page's rooms: -2 not looked yet, -1 the server couldn't be reached */
static int lang_stage;           /* a language pack to download: 1: this frame says so, 2: now (launcher_langs.h's entry lang_want) */
static const void* lang_want;
static void lang_tick(void);
static void play(void);
static int this_xd(void);
static int rooms_fetch;          /* 1: look at the next frame (this one shows "Looking"), 2: now */
/* the friend's co-op story to join at this Play (COLO_COOP_JOIN, host/swonline.c coop_join), as "KQ7-M2D"; never kept */
static char coop_code[8];
static int battle_hosting;   /* this console hosts a battle room (host/swonline.c host_begin), with the Battles tab's settings */
static char watch_code[8];         /* the room to watch at this Play (COLO_ONLINE_WATCH, "KQ7-M2D"); never kept */
static int resuming;                /* (the Orre Launcher) a game left launcher.go: it starts again, its launcher.env as it is */
static char battle_code[8];        /* the room code typed on the Battles tab, "KQ7M2D" ("" none) */
static char online_packs[320];     /* the room's later battle rules' file (COLO_ONLINE_PACKS), "" none */
static long online_mech = -1;      /* the room's mechanics as the game's features (COLO_MECHANICS_FEATURES), -1 the file's */
/* (teampage.h, the Battles tab) */
static int coop_hosting, coop_listed;   /* this console hosts its story (host/swonline.c coop_host); in the public lobby */
static int online_mode;          /* the Online page's tab, as the PC's: 0 Co-op Story, 1 Battles, 2 Replays */
static char replay_file[320];    /* the replay to watch at this Play (COLO_REPLAY, host/swonline.c replay_play); never kept */
static int ncoops = -2, coops_fetch;   /* the public co-op rooms, as nrooms and rooms_fetch */

/* The hero's pronouns (switch.pronouns, the PC's src/language-packs.js playEnvironment): a text pack of the English dialogue,
 * made from the disc by sd-extras.js (src/hero-pronouns.js). Only with the game in English and not in an online battle or a
 * replay. 0: not wanted; 1: there; -1: wanted, but not on the SD card. */
static int pronouns_folder(char* out, size_t n)
{
    const char *p = row_value("switch.pronouns"), *lang = row_value("language");
    if ((strcmp(p, "she") && strcmp(p, "they")) || (*lang && strcmp(lang, "en"))) return 0;
    if (join_code[0] || battle_hosting || watch_code[0] || replay_file[0]) return 0;
    snprintf(out, n, ORRE_DIR "/pronouns/%s/%s", gm->id, p);
    char f[600];
    snprintf(f, sizeof f, "%s/text.txt", out);
    return file_there(f) ? 1 : -1;
}

/* ---------------------------------------------------------------- launcher.env: the game's variables */
/* what the game reads: as the launcher starts it */
static void hero_textures_make(char* path, size_t n);
/* Order: each row's env lines in env_order, merged keys, then the fixed paths (prompts, packs, models) and the room/co-op lines of this Play.
 * Every append checks n < sizeof t, so a too long list is cut, not overrun. The game reads settings.txt after this file: a line there wins. */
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
    {
        char d[512];
        if (pronouns_folder(d, sizeof d) == 1 && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_LANGUAGE=%s\n", d);
    }
    if (prompts_ready && n < sizeof t) n += snprintf(t + n, sizeof t - n, "SMS_BUTTON_PROMPT_DIR=%s\n", PROMPTS);   /* (prompts_make) */
    {   /* a trade's arrivals waiting for this game (the Pokémon page's trade): the game shows them, with their trade evolution (patch 99i) */
        struct stat st;
        if (stat(gpath("/arrivals.txt"), &st) == 0 && st.st_size > 0 && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_ARRIVALS=%s\n", gpath("/arrivals.txt"));
        if (!this_xd() && n < sizeof t && stat(ORRE_DIR "/ecards", &st) == 0) n += snprintf(t + n, sizeof t - n, "COLO_ECARD=%s\nCOLO_ECARD_NEXT=%s\n", ORRE_DIR "/ecards", ORRE_DIR "/ecard-next.txt");   /* (host/ecard.c: the cards the player put there) */
    }
    /* the Game Boy Advance tab's save backups (host/gba.c: a copy before the GBA first starts, the newest 20 kept); its saves,
     * Game Pak and BIOS are the rows' own lines (files_scan) */
    if (n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_GBA_BACKUPS=" ORRE_DIR "/gba/backups\n");
    {   /* the later generations' file (the battle rules', later generations' Pokémon and Gen 6 types rows) */
        char g[300];
        if (generations_file(g, sizeof g) == 1 && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_POKEMON_PACKS=%s\n", g);
        /* the 3DS games' Mega Evolution effect, put beside them with the 3DS models (sd-extras.js --models); main.js
         * passes it on every play */
        snprintf(g, sizeof g, ORRE_DIR "/generations/mega-evolution.bin");
        if (file_there(g) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_MEGA_EFFECT=%s\n", g);
    }
    {   /* the Story editor's version played (the Story editor page), compiled for these settings as main.js
         * prepareStoryEdits does. Not in online co-op (the other game can't be given the same trainers: host/netcoop.c) nor
         * in an online battle or a replay, as on the PC. */
        char s[300];
        snprintf(s, sizeof s, "%s/story-edits.txt", DIR_);
        if (story_for_play() && !coop_code[0] && !coop_hosting && !battle_hosting && !join_code[0] && !replay_file[0] && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_STORY_EDITS=%s\n", s);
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
    {   /* the world map's ride with the hero played on it (main.js makeVehicles, src/hero-vehicle-worker.js):
         * switch-port/sd-extras.js puts them in hero-vehicles/. Without them the hero rides as Wes or Michael. */
        char h[300], made[320];
        snprintf(h, sizeof h, "%s/hero-vehicles", DIR_);
        snprintf(made, sizeof made, "%s/made.json", h);
        if (file_there(made) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_HERO_VEHICLES=%s\n", h);
    }
    if (file_there(HERO_COLORS_FILE) && n < sizeof t) {
        n += snprintf(t + n, sizeof t - n, "COLO_HERO_COLORS=%s\n", HERO_COLORS_FILE);
        char list[320];
        hero_textures_make(list, sizeof list);
        if (file_there(list) && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_HERO_TEXTURES=%s\n", list);
    }
    remove(gpath("/online-resume.txt"));   /* (a room's battle left by a game that didn't come back: host/swonline.c) */
    if ((join_code[0] || battle_hosting || watch_code[0]) && n < sizeof t) { /* (host/swonline.c) */
        if (hero_online >= 0 && hero_color_online_number(hero_online) >= 0 && n < sizeof t)
            n += snprintf(t + n, sizeof t - n, "COLO_ONLINE_HERO=%s\n", colo_hero_colors[hero_online].id);
        if (battle_hosting) { n += snprintf(t + n, sizeof t - n, "COLO_ONLINE_HOST=1\nCOLO_ONLINE_NAME=%s\n", online_name); tp_host_env(t, sizeof t, &n); }
        else if (watch_code[0]) n += snprintf(t + n, sizeof t - n, "COLO_ONLINE_WATCH=%s\nCOLO_ONLINE_NAME=%s\n", watch_code, online_name);
        else n += snprintf(t + n, sizeof t - n, "COLO_ONLINE_JOIN=%s\nCOLO_ONLINE_NAME=%s\n", join_code, online_name);
        if (!watch_code[0] && n < sizeof t) tp_party_env(t, sizeof t, &n);
        if (online_packs[0] && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_ONLINE_PACKS=%s\n", online_packs);
        if (online_packs[0] && online_mech >= 0 && n < sizeof t) n += snprintf(t + n, sizeof t - n, "COLO_MECHANICS_FEATURES=%ld\n", online_mech);
    }
    else if (coop_code[0] && n < sizeof t)   /* (host/swonline.c coop_join) */
        n += snprintf(t + n, sizeof t - n, "COLO_COOP_JOIN=%s\nCOLO_ONLINE_NAME=%s\n", coop_code, online_name);
    else if (replay_file[0] && n < sizeof t)   /* (host/swonline.c replay_play) */
        n += snprintf(t + n, sizeof t - n, "COLO_REPLAY=%s\n", replay_file);
    else if (coop_hosting && n < sizeof t)   /* (host/swonline.c coop_host) */
        n += snprintf(t + n, sizeof t - n, "COLO_COOP_HOST=1\nCOLO_COOP_LISTED=%d\nCOLO_ONLINE_NAME=%s\n", coop_listed, online_name);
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

/* The disc textures of the heroes' story models (hero-story.js STORY_MODELS), by the hash the game names a texture by:
 * the game repaints only these in the chosen colours (gx_hires.cpp). Made once per disc (its size and time head the
 * file), into `path`. */
static void hero_textures_make(char* path, size_t pn)
{
    snprintf(path, pn, "%s", gpath("/cache/hero-textures.txt"));
    struct stat st;
    char stamp[80], line[80] = "", why[200] = "", tmp[340];
    if (disc_problem || !disc[0] || stat(disc, &st)) return;
    snprintf(stamp, sizeof stamp, "# disc %lld %lld\n", (long long)st.st_size, (long long)st.st_mtime);
    FILE* f = fopen(path, "r");
    if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    if (!strcmp(line, stamp)) return;
    const u64 t0 = armGetSystemTick();
    DexDisc* d = dexdisc_open(disc, why, sizeof why);
    if (!d) { colo_log("launcher: hero textures: %s\n", why); return; }
    mkdir(gpath("/cache"), 0755);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, "w");
    if (f) fputs(stamp, f);
    const int g = !strcmp(gm->id, "xd");
    int count = 0;
    for (int h = 0; f && h < COLO_HERO_COLOR_HERO_COUNT; h++)
        for (size_t s = 0; s < colo_hero_colors[h].nstory[g]; s++) {
            const ColoHeroStoryModel* m = &colo_hero_colors[h].story[g][s];
            uint64_t hash[256];
            size_t size = 0;
            unsigned char* pkx = dexdisc_model_pkx(d, m->file, m->entry, m->has_entry, &size, why, sizeof why);
            const int nt = pkx ? dexhsd_texture_hashes(pkx, size, hash, 256) : -1;
            if (nt < 0) colo_log("launcher: hero textures: %s's %s: %s\n", colo_hero_colors[h].id, m->file, pkx ? "its model can't be read" : why);
            free(pkx);
            for (int i = 0; i < (m->indices ? (int)m->nindices : nt); i++) {   /* (indices: a scene's model, this hero's images) */
                const int at = m->indices ? m->indices[i] : i;
                if (at < nt && hash[at]) { fprintf(f, "%s %016llx\n", colo_hero_colors[h].id, (unsigned long long)hash[at]); count++; }
            }
        }
    dexdisc_close(d);
    if (!f || fclose(f) || !fs_replace(tmp, path)) { colo_log("launcher: hero textures: can't write %s\n", path); remove(tmp); return; }
    colo_log("launcher: hero textures: %d from the disc in %llu ms\n", count, (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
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
    } else disc_check_original();
}

/* ---------------------------------------------------------------- save backups (the launcher's saves.js) */
typedef struct { char id[64]; char reason[40]; char created[32]; int count; } Backup;
static Backup backups[64];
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

/* The manifests in BACKUPS (newest first, 64 at most) and the card's file count and size for the Saves tab. */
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

/* a card folder's files copied, 0 when there are none, -1 on an error */
static int backup_dir(const char* src, const char* reason)
{
    char names[64][128]; int n = 0;
    DIR* d = opendir(src);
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
    size_t m = snprintf(man, sizeof man, "{\n  \"version\": 1,\n  \"reason\": \"%s\",\n  \"createdAt\": \"%s\",\n  \"source\": \"%s\",\n  \"files\": [", reason, created, src);
    for (int i = 0; i < n; i++) {
        snprintf(p, sizeof p, "%s/%s", src, names[i]);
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

/* every save of the game (makeSaveBackup: the game's New Game starts over on any of them): the files copied, 0 when there are none, -1 on an error */
static int backup_saves(const char* reason)
{
    int total = 0;
    for (int slot = 1; slot <= 99; slot++) {
        struct stat st;
        if (stat(slot_path(slot), &st) || !S_ISDIR(st.st_mode)) continue;
        const int n = backup_dir(slot_path(slot), reason);
        if (n < 0) return -1;
        total += n;
    }
    return total;
}

/* Every file is checked against its SHA-256 first, the current saves are backed up (before-restore), then each file is copied over
 * through a .restore temp file. NULL on success, else the message to show. */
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
static int nsslots, sslot_first, saves_view, slot_asked;   /* saves_view: 0 Your saves, 1 Backups */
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
    static TbStory st;
    char why[160];
    snprintf(p, sizeof p, "%s/%s", dir, card_save_file());
    if (tb_story_read(p, this_xd(), &st, why, sizeof why) != 1 || st.n < 1) return;
    int lo = 100, hi = 0;
    for (int i = 0; i < st.n; i++) { if (st.level[i] < lo) lo = st.level[i]; if (st.level[i] > hi) hi = st.level[i]; }
    if (lo == hi) snprintf(s->detail, sizeof s->detail, "%d Pokémon in the party, Lv. %d", st.n, lo);
    else snprintf(s->detail, sizeof s->detail, "%d Pokémon in the party, Lv. %d-%d", st.n, lo, hi);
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
    for (int n = 1; n <= 99; n++) {
        struct stat st;
        char dir[360], f[420];
        snprintf(dir, sizeof dir, "%s", slot_path(n));
        if ((stat(dir, &st) || !S_ISDIR(st.st_mode)) && n != active) continue;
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
}

static int slot_use(int n)   /* played from the next start: card-slot names it (the game's own title writes it too) */
{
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
 * Nothing of the games is in the NRO: each game's logo and a frame of its movie (title_logo.cpp) are read from the
 * disc in its folder, once, and kept in <folder>/cache/launcher-art.bin until that disc file changes (size, time).
 * The launcher's CSS fades the game not chosen with filters (grayscale, brightness) and shadows the logos
 * (drop-shadow), which SDL has not: faded copies and the shadow are made here, and crossfaded as the line moves. */
#include "title_logo.h"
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

/* the cache: "LART" 2, the disc's size and time, then the ISO logo and launcher background (width, height, RGBA) */
static int art_cache_read(const char* file, const struct stat* st, unsigned char** pic, int* w, int* h)
{
    FILE* f = fopen(file, "rb");
    if (!f) return 0;
    char magic[4]; uint32_t version; int64_t size, time;
    int ok = fread(magic, 4, 1, f) == 1 && !memcmp(magic, "LART", 4) && fread(&version, 4, 1, f) == 1 && version == 2 &&
             fread(&size, 8, 1, f) == 1 && fread(&time, 8, 1, f) == 1 && size == (int64_t)st->st_size && time == (int64_t)st->st_mtime;
    for (int i = 0; ok && i < 2; i++) {
        ok = fread(&w[i], 4, 1, f) == 1 && fread(&h[i], 4, 1, f) == 1 && w[i] >= 0 && h[i] >= 0 && w[i] <= 2048 && h[i] <= 2048;
        if (ok && w[i] && h[i]) ok = (pic[i] = malloc((size_t)w[i] * h[i] * 4)) && fread(pic[i], (size_t)w[i] * h[i] * 4, 1, f) == 1;
    }
    fclose(f);
    if (!ok) for (int i = 0; i < 2; i++) { free(pic[i]); pic[i] = NULL; w[i] = h[i] = 0; }
    return ok;
}

static void art_cache_write(const char* dir, const char* file, const struct stat* st, unsigned char** pic, const int* w, const int* h)
{
    char cache[320];
    snprintf(cache, sizeof cache, "%s/cache", dir);
    mkdir(cache, 0755);
    FILE* f = fopen(file, "wb");
    if (!f) return;
    const uint32_t version = 2; const int64_t size = st->st_size, time = st->st_mtime;
    int ok = fwrite("LART", 4, 1, f) == 1 && fwrite(&version, 4, 1, f) == 1 && fwrite(&size, 8, 1, f) == 1 && fwrite(&time, 8, 1, f) == 1;
    for (int i = 0; ok && i < 2; i++) {
        ok = fwrite(&w[i], 4, 1, f) == 1 && fwrite(&h[i], 4, 1, f) == 1;
        if (ok && pic[i]) ok = fwrite(pic[i], (size_t)w[i] * h[i] * 4, 1, f) == 1;
    }
    if (fclose(f) != 0 || !ok) remove(file);   /* (half a cache is read again next time, not shown wrong) */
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
    char dir[320], iso[512], file[400];
    snprintf(dir, sizeof dir, "%s", g->nro);
    char* slash = strrchr(dir, '/');
    if (!slash) return;
    *slash = 0;
    struct stat st;
    const int have_disc = disc_in(dir, iso, sizeof iso) && stat(iso, &st) == 0;
    if (have_disc) snprintf(file, sizeof file, "%s/cache/launcher-art.bin", dir);
    const int xd = !strcmp(g->id, "xd");
    unsigned char* pic[2] = {NULL, NULL}; int w[2] = {0, 0}, h[2] = {0, 0};
    const u64 t0 = armGetSystemTick();
    const int cached = have_disc && art_cache_read(file, &st, pic, w, h);
    if (!cached) {
        if (have_disc) {
            char why[160];
            if (!title_logo_extract(iso, g->disc_id, xd, &pic[0], &w[0], &h[0], why, sizeof why))
                colo_log("launcher: %s logo: %s\n", g->id, why);
        }
        if (!launcher_backdrop(xd, &pic[1], &w[1], &h[1]))
            colo_log("launcher: %s launcher background could not be loaded\n", g->id);
        if (have_disc && pic[1]) {
            art_cache_write(dir, file, &st, pic, w, h);
            colo_log("launcher: %s logo and launcher background ready in %d ms (%dx%d, %dx%d)\n", g->id,
                     (int)(armTicksToNs(armGetSystemTick() - t0) / 1000000), w[0], h[0], w[1], h[1]);
        }
    }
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

/* Packs Latin-1 and the launcher's extra signs into one alpha atlas at the output's size (size * px), so text stays sharp at the
 * screen's scale. The atlas is white with the glyphs' alpha: text() tints it with the texture's colour mod. */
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
    for (int i = 0; i < ld->nextra; i++) if (ld->extra_cp[i] == cp) return &f->extra[i];
    return &f->latin['?' - 32];
}

static float spacing;   /* extra space after each letter (letter-spacing) */
static int upper;       /* text-transform: uppercase */
static int up(int c) { return upper && ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) ? c - 32 : c; }

/* the width in layout pixels, with letter-spacing and the uppercase flag as text() will use them */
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
static int wrap_center;   /* text_wrap's lines centred in its width */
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
        if (draw) text(fi, wrap_center ? x + w / 2 : x, y, c, a, wrap_center ? CENTER : LEFT, line);
        y += lh;
        s += n;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return y - top;
}

/* ---------------------------------------------------------------- what can be chosen: built while drawing */
static const char* page_name(int p) { return PAGES[p].name(); }   /* (PAGES, "the pages", below) */
enum { I_NAV, I_SUBTAB, I_ROW, I_PLAY, I_BACKUP, I_PICK, I_RESTORE, I_AUTOBK, I_RELEASE, I_YES, I_NO, I_GAME, I_ROOM, I_REFRESH, I_CODE, I_NAME, I_TRACK, I_JBPLAY, I_JBSTOP, I_JBLOOP, I_OMODE, I_COOPCODE, I_COOPROOM, I_COOPREFRESH, I_COOPHOST, I_COOPLIST, I_JBTAB, I_JBFAV, I_REPLAY, I_RPKEEP, I_RPDEL, I_DEX, I_DEXTAB, I_JBPREV, I_JBNEXT, I_JBVIZ, I_HERO_COLOR_HERO, I_HERO_COLOR_REGION, I_HERO_COLOR_EDIT, I_HERO_COLOR_RESET, I_HERO_COLOR_RESET_ALL, I_HERO_COLOR_ONLINE, I_HERO_COLOR_STORY, I_HERO_COLOR_STORY_CLEAR, I_HERO_COLOR_SLIDER, I_HERO_ANIM, I_HERO_MOTION, I_HERO_MOTION_OPEN, I_HERO_MOTION_PICK, I_WHATSNEW, I_DEX_MOTION,
       /* the Story editor's (storypage.h) */
       I_SE_VERSION, I_SE_VBUTTON, I_SE_PLAY, I_SE_VIEW, I_SE_SEARCH, I_SE_NAV, I_SE_CARD, I_SE_STAGE, I_SE_AFTER, I_SE_UNLINK, I_SE_RESET, I_SE_TILE, I_SE_ADD,
       I_SE_FIELD, I_SE_PICK, I_SE_PSEARCH, I_SE_SHOPROW, I_SE_SHOPMENU, I_SE_SHOPADD, I_SE_SHOPRESET, I_HOST, I_HOSTLIST,
       I_TB_PARTY, I_TB_PBTN, I_TB_SET, I_TB_F, I_TB_SLOT, I_TB_PICK, I_TB_PSEARCH, I_TB_MENU, I_TB_RULE, I_TB_FILE, I_TB_WATCH,
       I_PK_SLOT, I_PK_BOX, I_PK_TRADE,
       /* Settings search, the Saves tab's slots, the Customize clipboard */
       I_SET_SEARCH, I_SLOT_USE, I_SLOT_DEL, I_SLOT_NEW, I_SAVES_VIEW, I_HC_COPY, I_HC_PASTE,
       /* the Manage game section's of the Settings (managepage.h) */
       I_MN_DELETE, I_MN_CLEAN };
static Item items[256];
static int nitems;
/* the top bar's tabs in order; L and R step through them (page_adjacent) */
/* (What's new is not a tab: its button is on the Play page, top right under the bar) */
static const int TOPBAR_ORDER[] = {P_PLAY, P_SAVES, P_POKEMON, P_POKEDEX, P_CUSTOMIZE, P_STORY, P_JUKEBOX, P_ONLINE, P_SETTINGS};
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
static int is_focused(int kind, int arg) { return !asking && !(page == P_SETTINGS && in_nav) && focused_kind == kind && focused_arg == arg; }   /* (in the Settings' section list nothing of the pane has the ring) */
static void hero_preview_draw(float x, float y, float w, float h);
static void hc_draw(float x, float y, float w);
static DexModel* hero_preview_model;

static void say(const char* fmt, ...)
{
    va_list a; va_start(a, fmt); vsnprintf(toast, sizeof toast, fmt, a); va_end(a);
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
    if (s <= -2) return 1;   /* (a hero with no standing model walks and runs as the field hero's clips moved onto it) */
    return s < 0 || (s < 16 && hero_avail[s]);
}


/* ---------------------------------------------------------------- the top bar (the launcher's .topbar) */
static void draw_topbar(void)
{
    /* layout 1280x720: the bar is 64 px high, the brand at x 74, the tabs 36 px pills at y 14 with a 3 px underline; the tab strip scrolls
     * (tab_scroll eases 35% a frame) so the open tab stays in view */
    fill(0, 0, 1280, 64, ld->pal->topbar, page == P_PLAY ? 0xbb : 0xff);
    fill(0, 64, 1280, 1, 0xffffff, 0x2a);
    if (mark_tex) SDL_RenderCopyF(ren, mark_tex, NULL, &(SDL_FRect){22, 12, 40, 40});
    text(F_LABEL, 74, 10, 0xffffff, 255, LEFT, ld->str->brand);
    const float vx0 = 74 + text_width(F_LABEL, ld->str->brand) + 24, vx1 = 1258, pad = 32;   /* the strip's window */
    char v[128]; snprintf(v, sizeof v, "%s · Game %s", ld->str->shown_version, ld->str->game_pin);
    text(F_TINY, 75, 38, 0xeacbe2, 255, LEFT, fit(F_TINY, v, vx0 - 75 - 8));   /* (never under the tabs) */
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
        text(F_BODY, x + w[i] / 2, 20, here ? 0xffffff : 0xeacbe2, 255, CENTER, page_name(t));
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
static float game_split, game_split_from, game_split_to;
static u64 game_transition_since;

/* the dividing line goes to 30 (second game chosen) or 70 (first) percent, over 0.75 s (game_split_now) */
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
    float t = (float)armTicksToNs(armGetSystemTick() - game_transition_since) / 750000000.0f;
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
    if (game_transition_since) return;
    select_game(g->id);
    game_transition_start(i);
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
    const SDL_Color base = rgba(0x1a0f2c, 255);   /* .game-art's background */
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
        poly_ramp(p, n, 1, 0, 223, rgba(0x480a2d, 0x70), rgba(0x480a2d, 0x05));
        poly_ramp(p, n, 1, 223, 720, rgba(0x480a2d, 0x05), rgba(0x3f0926, 0xaa));
        poly_ramp(p, n, 0, 0, 602, rgba(0x420a28, 0xac), rgba(0x420a28, 0x2e));
        poly_ramp(p, n, 0, 602, 1024, rgba(0x420a28, 0x2e), rgba(0x420a28, 0x00));
    } else {        /* XD's: 180deg #0a0f2a80 0%, #0a0f2a05 31%, #080b22a8 100%; 270deg #0a0f2a70 0%, #0a0f2a1a 40%, transparent 70% */
        poly_ramp(p, n, 1, 0, 223, rgba(0x0a0f2a, 0x80), rgba(0x0a0f2a, 0x05));
        poly_ramp(p, n, 1, 223, 720, rgba(0x0a0f2a, 0x05), rgba(0x080b22, 0xa8));
        poly_ramp(p, n, 0, 1280, 768, rgba(0x0a0f2a, 0x70), rgba(0x0a0f2a, 0x1a));
        poly_ramp(p, n, 0, 768, 384, rgba(0x0a0f2a, 0x1a), rgba(0x0a0f2a, 0x00));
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
    const unsigned colour[] = {0xfff3d6, 0xfff3d6, 0xe4dcff, 0xe4dcff};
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
            fill_round(cx - pw / 2 + 1, sy + 1, pw - 2, 22, 11, 0x3a1830, (int)(0x60 * dim));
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
    text_wrap(F_BODY, hl[0] - hl[2] / 2, hl[1], hl[2], applet_mode || disc_problem ? 0xffd894 : 0xfef1fa, 255, desc, 1);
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

/* ---------------------------------------------------------------- Play (the launcher's home page) */
static void draw_play(void)
{
    const float split = game_split_now();
    if (ld->ngames > 1) stage_backdrop(split);
    else {
        static const float screen[] = {0, 0, 1280, 0, 1280, 720, 0, 720};
        if (art[0].bg) stage_scene(0, 70, 0, screen, 4);
        else fill(0, 0, 1280, 720, ld->pal->backdrop, 255);
    }

    if (ld->ngames <= 1) {
        spacing = 1.7f;
        text(F_SMALL, 40, 96, 0xf6ddf0, 255, LEFT, ld->games[this_game()].title);
        spacing = 0;
        text(F_H1, 38, 120, 0xffffff, 255, LEFT, ld->games[this_game()].name);
        const char* desc = applet_mode ? "Started from the Album: there isn't enough memory for the game. Hold R while starting a game to open the Homebrew Menu, and start the port from there."
                         : disc_problem ? disc_problem : ld->str->ready;
        text_wrap(F_BODY, 40, 184, 640, applet_mode || disc_problem ? 0xffd894 : 0xfef1fa, 255, desc, 1);
    }

    /* .launch-panel (where switch.json's stage put it for play-stage.js) */
    const LStage* stg = ld->stage_info;
    float pw = stg->play_right - stg->play_left, ph = stg->play_height, x = stg->play_left, y = stg->play_top;
    fill_round(x, y, pw, ph, 14, 0xe1a8d9, 0x7d);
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
    text(F_TINY, 640, y + ph - 26, 0xecd1e6, 255, CENTER,
         save_files ? (auto_backups ? "Your saves are backed up before each start." : "Back up automatically is off (Saves).") : "No saved game yet.");
    button(I_WHATSNEW, 0, 1280 - 16 - 190, 76, 190, 40, page_name(P_NEWS), 1);   /* (last: Play keeps the first focus) */
}

/* ---------------------------------------------------------------- the sheet pages */


/* a settings row's control at the right */
#define CTRL_W 300
static void draw_control(const LRow* r, int i, float x, float y, float h, int on)
{
    const LOpt* o = &r->opts[effective(i)];
    float cy = y + h / 2;
    if (r->kind == LK_SWITCH) toggle(x + CTRL_W - 58, cy - 17, !strcmp(o->value, "true"));
    else if (r->kind == LK_SELECT) {
        stepper(-1, 0, x, cy - 22, CTRL_W, 44, F_BODY, 16, C->label, o->label, 1, on);
    } else {
        float tx = x + 8, tw = CTRL_W - 16, f = r->nopts > 1 ? (float)effective(i) / (r->nopts - 1) : 0;
        fill_round(tx, cy - 3, tw, 6, 3, C->toggle_off, 255);
        fill_round(tx, cy - 3, tw * f, 6, 3, C->toggle_on, 255);
        fill_round(tx + tw * f - 11, cy - 11, 22, 22, 11, C->toggle_on, 255);
        fill_round(tx + tw * f - 7, cy - 7, 14, 14, 7, 0xffffff, 255);
    }
}

/* 70 px at least; the wrapped help text sets the height */
static float row_height(const LRow* r, float help_w)
{
    float h = 30 + (r->help[0] ? text_wrap(F_SMALL, 0, 0, help_w, 0, 0, r->help, 0) + 4 : 0);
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
    if (ci_words(ld->tabs[tab].name, set_search) || ci_words(r->group, set_search)) return 1;
    char t[2048];
    size_t n = snprintf(t, sizeof t, "%s %s", r->label, r->help);
    for (int o = 0; o < r->nopts && r->kind != LK_RANGE && n < sizeof t; o++) n += snprintf(t + n, sizeof t - n, " %s", r->opts[o].label);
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
            if (set_search[0]) snprintf(gt, sizeof gt, "%s  /  %s", ld->tabs[tab_of[k]].name, group); else snprintf(gt, sizeof gt, "%s", group);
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
        draw_control(r, i, x + pw - CTRL_W - 20, y, h, on);
        if (held(i) || !dep_on(i)) fill(x + 2, y + 1, pw - 4, h - 2, C->group, 150);   /* greyed out: the Switch's value, or a row its parent turns off */
        item(I_ROW, i, x, y, pw, h, 0);
        if (on) focus_ring(x + 4, y + 3, pw - 8, h - 6);
        y += h;
    }
    SDL_RenderSetClipRect(ren, NULL);
}

/* ---------------------------------------------------------------- Customize
 * The model on the left (42% of the sheet, hero_preview_draw); at the right the online/story hero buttons, the hero and region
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
    y += 44;
    char online_label[96];
    const int online_supported = hero_color_online_number(hero_color_hero) >= 0;
    if (online_supported)
        snprintf(online_label, sizeof online_label, "%s battle online as %s",
                 hero_online == hero_color_hero ? "You" : "Battle", colo_hero_colors[hero_color_hero].label);
    else
        snprintf(online_label, sizeof online_label, "Online battles unavailable for %s", colo_hero_colors[hero_color_hero].label);
    button(I_HERO_COLOR_ONLINE, 0, x, y, w, 44, online_label,
           online_supported && hero_online != hero_color_hero);
    y += 56;
    const int story_row = hero_story_row();
    const int story_selected = hero_story_selected();
    const int story_option = hero_story_option(hero_color_hero);
    char story_label[96];
    if (story_option >= 0)
        snprintf(story_label, sizeof story_label, "%s the story as %s",
                 story_selected == hero_color_hero ? "You play" : "Play", colo_hero_colors[hero_color_hero].label);
    else
        snprintf(story_label, sizeof story_label, "Story hero selection unavailable");
    const float clear_w = 220;
    const float story_w = story_selected >= 0 ? w - clear_w - 10 : w;
    button(I_HERO_COLOR_STORY, 0, x, y, story_w, 44, story_label,
           story_row >= 0 && story_option >= 0 && story_selected != hero_color_hero);
    if (story_selected >= 0)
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
    button(I_HERO_ANIM, 0, stage_x + 14, stage_y + 14, 130, 40, hero_stage.paused ? "Play" : T_customize_play, hero_preview_model != NULL);
    {   /* the Motion list: the motions the hero's own model has clips for */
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
    hc_flush(0);
}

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
        if (s->trainer[0]) snprintf(line, sizeof line, "%s", s->trainer); else snprintf(line, sizeof line, "Save %d", s->n);
        const char* name = s->has_save ? line : "New save";
        const char* badge = s->has_save ? "Plays next" : "Next New Game";
        text(F_LABEL, x + 78, ry + 12, C->label, 255, LEFT, name);
        if (s->active) pill(x + 78 + text_width(F_LABEL, name) + 22 + text_width(F_TINY, badge) + 22, ry + 12, badge);
        slot_time(s->saved, when, sizeof when);
        if (s->has_save) snprintf(line, sizeof line, "Save %d%s%s%s%s", s->n, when[0] ? " · saved " : "", when, s->detail[0] ? " · " : "", s->detail);
        else snprintf(line, sizeof line, "Save %d · empty: the next New Game saves here", s->n);
        text(F_SMALL, x + 78, ry + 44, C->muted, 255, LEFT, line);
        if (s->has_save) button(I_SLOT_DEL, i, x + w - 20 - 120, ry + 14, 120, 46, "Delete", 1);
        if (!s->active && s->has_save) button(I_SLOT_USE, i, x + w - 20 - 120 - 10 - 170, ry + 14, 170, 46, "Play this save", 1);
    }
    if (nsslots > SLOT_ROWS) {
        char more[80];
        snprintf(more, sizeof more, "%d-%d of %d", sslot_first + 1, sslot_first + SLOT_ROWS > nsslots ? nsslots : sslot_first + SLOT_ROWS, nsslots);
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
    tabs(I_SAVES_VIEW, (const char* const[]){"Your saves", "Backups"}, 2, saves_view, x + w, y - 4, 160, 1, 20, 7);
    y += 92;
    if (saves_view == 0) { draw_slots(x, y, w, sy + sh); return; }
    group_title(x, y, ld->str->saved_games);
    y += 26;
    float gh = 92 + 86 + 110;
    group_box(x, y, w, gh);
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
    if (!nbackups) framed(lx, ry + 20, lw, 46, 9, 1.5f, C->group_line, C->nav);
    if (nbackups) {
        const Backup* b = &backups[backup_pick];
        char t[64]; backup_time(b, t, sizeof t);
        snprintf(v, sizeof v, "%s · %s · %d files", t, reason_label(b->reason), b->count);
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
    snprintf(backups_line, sizeof backups_line, "Backups: %s/backups, in the launcher's own format (they restore on a PC too).", DIR_);
    text(F_SMALL, x, sy + sh - 40, C->muted, 255, LEFT, backups_line);
}

/* ---------------------------------------------------------------- What's new
 * The releases at the left (ten at a time, scrolled to the chosen one), the chosen release's Launcher and Game notes at the right as bullets. */
static void draw_news(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    nav_panel(sx, sy, sh, 250);
    text(F_H2, sx + 22, sy + 20, C->text, 255, LEFT, ld->str->changelog_title);
    text(F_TINY, sx + 23, sy + 58, C->muted, 255, LEFT, ld->str->changelog_subtitle);
    int first = release_sel > 8 ? release_sel - 8 : 0;
    for (int i = first; i < ld->nreleases && i < first + 10; i++) {
        float y = sy + 92 + (i - first) * 49;
        nav_entry(I_RELEASE, i, sx + 12, y, 226, 44, ld->releases[i].version, ld->releases[i].date, i == release_sel,
                  is_focused(I_RELEASE, i));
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

static void draw_online(void);   /* (the Online page: with play, below) */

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
static long long jb_pos;
static SDL_AudioDeviceID jb_dev;
static int jb_dev_rate, jb_audio_up;
static int jb_sel, jb_first, jb_rows = 1, jb_autoplay = -1;   /* jb_sel, jb_first: places in the tab's list (jb_view) */
/* The page's three tabs, as the PC's (jukebox-page.js): Music, Sound effects, Favorites; the tab's tracks are jb_view
 * (indexes into jb_list). The favorites are the player's, each game's own (jukebox-favorites.txt: a sound id a line). */
static int jb_tab;
static int* jb_view; static int jb_vn, jb_vcap;
static int jb_fav[512], jb_nfav, jb_fav_loaded;
static int jb_visual_on = 1;
enum { JB_VIS_BANDS = 24 };
static float jb_visual_bands[JB_VIS_BANDS];
#define JB_FAVFILE gpath("/jukebox-favorites.txt")

static int jb_is_fav(int sound) { for (int i = 0; i < jb_nfav; i++) if (jb_fav[i] == sound) return 1; return 0; }
static void jb_fav_load(void)
{
    jb_nfav = 0; jb_fav_loaded = 1;
    FILE* f = fopen(JB_FAVFILE, "r");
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
    char t[512 * 8] = ""; size_t n = 0;
    for (int i = 0; i < jb_nfav; i++) n += (size_t)snprintf(t + n, sizeof t - n, "%d\n", jb_fav[i]);
    if (!write_file(JB_FAVFILE, t)) colo_log("launcher: cannot write the jukebox favorites\n");
    say(k >= 0 ? "%s: taken out of the favorites." : "%s: added to the favorites.", jb_list[index].name);
}
/* the tab's tracks (each frame: the favorites change) */
static void jb_view_make(void)
{
    if (jb_vcap < jb_n) { int* v = realloc(jb_view, sizeof *v * (size_t)jb_n); if (!v) { jb_vn = 0; return; } jb_view = v; jb_vcap = jb_n; }
    jb_vn = 0;
    if (!jb_fav_loaded) jb_fav_load();
    for (int i = 0; i < jb_n; i++) {
        const JbTrack* t = &jb_list[i];
        if (jb_tab == 2 ? jb_is_fav(t->sound) : jb_tab == 1 ? t->is_sfx : !t->is_sfx) jb_view[jb_vn++] = i;
    }
}
static int jb_at(int place) { return place >= 0 && place < jb_vn ? jb_view[place] : -1; }   /* a place's track */
static void jb_tab_set(int tab)
{
    if (tab == jb_tab) return;
    jb_tab = tab; jb_sel = jb_first = 0;
}
#define HEAD 15.0       /* seconds made first of a song at least HEAD_MIN long */
#define HEAD_MIN 45.0

/* SDL's audio thread: copies the song's 16-bit stereo PCM, loops between loop_start and loop_end when asked, plays silence when
 * paused or ended. jb_pos and jb_song are shared with the UI thread under SDL_LockAudioDevice. */
static void jb_audio(void* user, Uint8* stream, int len)
{
    (void)user;
    int16_t* out = (int16_t*)stream;
    const int frames = len / 4;
    for (int i = 0; i < frames; i++) {
        if (!jb_song.pcm || jb_paused || jb_ended) { out[i * 2] = out[i * 2 + 1] = 0; continue; }
        if (jb_loop && jb_song.loop_end > 0 && jb_pos >= jb_song.loop_end) jb_pos = jb_song.loop_start;
        if (jb_pos >= jb_song.frames) { jb_ended = 1; out[i * 2] = out[i * 2 + 1] = 0; continue; }
        out[i * 2] = jb_song.pcm[jb_pos * 2]; out[i * 2 + 1] = jb_song.pcm[jb_pos * 2 + 1];
        jb_pos++;
    }
}

/* a song made: played from its start (the device opened again at its rate when that differs) */
static void jb_start(JbSong* song, int index)
{
    if (!jb_audio_up) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { say("No sound: %s", SDL_GetError()); free(song->pcm); return; }
        jb_audio_up = 1;
    }
    if (jb_dev && jb_dev_rate != song->rate) { SDL_CloseAudioDevice(jb_dev); jb_dev = 0; }
    if (!jb_dev) {
        SDL_AudioSpec want = {0}, have;
        want.freq = song->rate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 2048; want.callback = jb_audio;
        jb_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
        if (!jb_dev) { say("No sound: %s", SDL_GetError()); free(song->pcm); return; }
        jb_dev_rate = song->rate;
    }
    SDL_LockAudioDevice(jb_dev);
    free(jb_song.pcm);
    jb_song = *song; jb_pos = 0; jb_paused = 0; jb_ended = 0; jb_playing = index;
    SDL_UnlockAudioDevice(jb_dev);
    SDL_PauseAudioDevice(jb_dev, 0);
}

/* locks the device so the audio callback never reads PCM that is being freed */
static void jb_stop(void)
{
    if (jb_dev) SDL_LockAudioDevice(jb_dev);
    free(jb_song.pcm); memset(&jb_song, 0, sizeof jb_song);
    jb_playing = -1; jb_pos = 0;
    if (jb_dev) SDL_UnlockAudioDevice(jb_dev);
}


/* ---- Jukebox: worker thread and transport ---- */
/* The jukebox worker (state guarded by jb_mu): reads the disc's song list, then renders the wanted song off the UI thread.
 * A long song plays its first seconds at once and the whole song takes over when it is made. */
static void* jb_worker(void* arg)
{
    (void)arg;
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
            const JbTrack t = jb_list[index];
            pthread_mutex_unlock(&jb_mu);
            /* a long song: its first HEAD seconds first, played at once, then the whole song in its place (jukebox-page.js) */
            const int head = t.seconds >= HEAD_MIN;
            int ok = 1;
            for (int pass = head ? 0 : 1; pass < 2 && ok; pass++) {
                JbSong song; char why[200] = "";
                const u64 t0 = armGetSystemTick();
                ok = jb_render(t.sound, pass ? 0 : HEAD, &song, why, sizeof why);
                colo_log("launcher: jukebox: %s (sound %d)%s %s in %.1f s, %d frames at %d Hz%s%s\n", t.name, t.sound, pass ? "" : " head",
                         ok ? "made" : "failed", armTicksToNs(armGetSystemTick() - t0) / 1e9, ok ? song.frames : 0, ok ? song.rate : 0,
                         ok ? "" : ": ", ok ? "" : why);
                pthread_mutex_lock(&jb_mu);
                const int other = jb_want >= 0 && jb_want != index;
                if (!ok) snprintf(jb_why, sizeof jb_why, "%s: %s", t.name, why);
                pthread_mutex_unlock(&jb_mu);
                if (!ok) break;
                if (other || (pass == 1 && head && jb_playing != index)) { free(song.pcm); break; }   /* another was picked, or this one stopped */
                if (pass == 0) jb_start(&song, index);
                else if (head) {   /* the whole song takes over where the head is */
                    SDL_LockAudioDevice(jb_dev);
                    free(jb_song.pcm);
                    jb_song = song;
                    if (jb_ended) { jb_ended = 0; }   /* (the head ran out before the rest came) */
                    SDL_UnlockAudioDevice(jb_dev);
                } else jb_start(&song, index);
            }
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
    if (!jb_thread_on) { jb_quit = 0; jb_thread_on = pthread_create(&jb_thread, NULL, jb_worker, NULL) == 0; }
    if (jb_state == 0) {
        if (disc_problem || !disc[0]) { jb_state = -1; snprintf(jb_why, sizeof jb_why, "%s", disc_problem ? disc_problem : "No game disc in the game's folder."); }
        else { snprintf(jb_iso, sizeof jb_iso, "%s", disc); jb_state = 1; jb_why[0] = 0; }
    }
    pthread_mutex_unlock(&jb_mu);
    jb_wake();
}

/* A on a song: starts it, or pauses / restarts it when it is the one playing; the worker makes the sound. */
static void jb_pick(int index)
{
    pthread_mutex_lock(&jb_mu);
    if (jb_state == 2 && index >= 0 && index < jb_n) {
        if (index == jb_playing && jb_song.pcm) { if (jb_ended) { jb_pos = 0; jb_ended = 0; jb_paused = 0; } else jb_paused = !jb_paused; }
        else { jb_want = index; jb_why[0] = 0; }
    }
    pthread_mutex_unlock(&jb_mu);
    jb_wake();
}

/* Prev / Next: moves through the shown (tab-filtered) list, wrapping, from the playing song. */
static void jb_step(int direction)
{
    pthread_mutex_lock(&jb_mu);
    if (jb_state != 2 || jb_vn <= 0) { pthread_mutex_unlock(&jb_mu); return; }
    int from = -1;
    for (int i = 0; i < jb_vn; i++) if (jb_view[i] == jb_playing) { from = i; break; }
    if (from < 0) from = jb_sel;
    const int next = (from + direction + jb_vn) % jb_vn;
    const int index = jb_view[next];
    jb_sel = next;
    pthread_mutex_unlock(&jb_mu);
    jb_pick(index);
}

/* everything let go: the launcher closing (the game wants the audio), or the other game chosen (its own disc) */
static void jb_close(int keep_thread)
{
    pthread_mutex_lock(&jb_mu);
    jb_want = -1;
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
    pthread_mutex_unlock(&jb_mu);
}


/* ---- Jukebox: page drawing (disc, visualizer, track list) ---- */
static void clock_text(double seconds, char* out, size_t size)
{
    const int whole = seconds > 0 ? (int)(seconds + 0.5) : 0;
    snprintf(out, size, "%d:%02d", whole / 60, whole % 60);
}

/* Visualizer bands: RMS of the PCM at the playback position (read under the audio lock), fast attack, slow decay. */
static void jb_visual_update(void)
{
    SDL_AudioDeviceID device = jb_dev;
    if (device) SDL_LockAudioDevice(device);
    if (jb_song.pcm && jb_song.frames > 0 && !jb_paused && !jb_ended) {
        const int window = jb_dev_rate > 0 ? jb_dev_rate / 120 : 256;
        for (int band = 0; band < JB_VIS_BANDS; band++) {
            double energy = 0;
            for (int sample = 0; sample < window; sample++) {
                const long long frame = (jb_pos + (long long)band * window + sample) % jb_song.frames;
                const float left = jb_song.pcm[frame * 2] / 32768.f;
                const float right = jb_song.pcm[frame * 2 + 1] / 32768.f;
                energy += (left * left + right * right) * 0.5;
            }
            const float rms = sqrtf((float)(energy / window));
            const float target = fminf(1.f, rms * 4.5f);
            jb_visual_bands[band] = target > jb_visual_bands[band]
                ? jb_visual_bands[band] + (target - jb_visual_bands[band]) * 0.7f
                : jb_visual_bands[band] * 0.88f;
        }
    } else {
        for (int band = 0; band < JB_VIS_BANDS; band++) jb_visual_bands[band] *= 0.9f;
    }
    if (device) SDL_UnlockAudioDevice(device);
}

/* Case-insensitive substring test, used to sort track names into kinds. */
static int jb_disc_has(const char* text, const char* word)
{
    if (!text || !word || !*word) return 0;
    for (size_t i = 0; text[i]; i++) {
        size_t j = 0;
        while (word[j] && text[i + j] && tolower((unsigned char)text[i + j]) == tolower((unsigned char)word[j])) j++;
        if (!word[j]) return 1;
    }
    return 0;
}

/* HSL (hue in degrees) to 0xRRGGBB. */
static unsigned jb_disc_hsl(float hue, float sat, float light)
{
    hue = fmodf(hue, 360.f);
    if (hue < 0) hue += 360.f;
    const float c = (1.f - fabsf(2.f * light - 1.f)) * sat;
    const float h = hue / 60.f, x = c * (1.f - fabsf(fmodf(h, 2.f) - 1.f)), m = light - c * 0.5f;
    float r = 0, g = 0, b = 0;
    if (h < 1) { r = c; g = x; }
    else if (h < 2) { r = x; g = c; }
    else if (h < 3) { g = c; b = x; }
    else if (h < 4) { g = x; b = c; }
    else if (h < 5) { r = x; b = c; }
    else { r = c; b = x; }
    return ((unsigned)((r + m) * 255.f + 0.5f) << 16)
         | ((unsigned)((g + m) * 255.f + 0.5f) << 8)
         | (unsigned)((b + m) * 255.f + 0.5f);
}

/* A track's disc colours: the hue is stable (FNV-1a of its name), the kind (battle, jingle, effect, music, unused) picks
 * saturation, brightness and emblem, as the PC page does. */
static void jb_disc_palette(const JbTrack* track, unsigned* light, unsigned* mid, unsigned* dark, const char** emblem)
{
    *light = 0xe4e1ea; *mid = 0xb9b2c8; *dark = 0x1c1a22; *emblem = "";
    if (!track) return;
    uint32_t hash = 0x811c9dc5u;
    for (const unsigned char* p = (const unsigned char*)track->name; *p; p++) hash = (hash ^ *p) * 0x01000193u;
    const int battle = !track->is_short && (jb_disc_has(track->name, "battle") || jb_disc_has(track->name, "vs. mode")
        || jb_disc_has(track->name, "admin") || jb_disc_has(track->name, "peon") || jb_disc_has(track->name, "final fight"))
        && !jb_disc_has(track->name, "mt. battle") && !jb_disc_has(track->name, "battle mode menu")
        && !jb_disc_has(track->name, "battle bingo") && !jb_disc_has(track->name, "'s theme");
    const int kind = track->is_sfx ? 3 : jb_disc_has(track->name, "silence") ? 5
        : jb_disc_has(track->name, "(unused)") ? 4 : battle ? 1 : track->is_short ? 2 : 0;
    float hue, sat, value;
    if (kind == 1) { hue = (float)((350 + hash % 45) % 360); sat = 0.72f; value = 0.56f; *emblem = "★"; }
    else if (kind == 3) { hue = 150.f + hash % 50; sat = 0.55f; value = 0.52f; *emblem = "♪"; }
    else if (kind == 2) { hue = 185.f + hash % 85; sat = 0.62f; value = 0.62f; *emblem = "★"; }
    else if (kind == 0) { hue = 28.f + hash % 290; sat = 0.58f; value = 0.55f; *emblem = "♪"; }
    else if (kind == 4) { hue = 250.f; sat = 0.06f; value = 0.55f; *emblem = "—"; }
    else { hue = 250.f; sat = 0.06f; value = 0.55f; }
    *light = jb_disc_hsl(hue, sat, fminf(0.8f, value + 0.14f));
    *mid = jb_disc_hsl(hue, sat, value);
    *dark = jb_disc_hsl(hue + 28.f, sat, fmaxf(0.14f, value - 0.3f));
}

/* Half a disc face as a triangle fan of 128 segments, centre colour to edge colour (SDL_RenderGeometry has no arcs). */
static void jb_disc_half(float cx, float cy, float radius, float angle, unsigned center, unsigned edge)
{
    enum { SEGMENTS = 128 };
    SDL_Vertex vertices[SEGMENTS + 2];
    int indices[SEGMENTS * 3];
    vertices[0] = (SDL_Vertex){{cx, cy}, rgba(center, 255), {0, 0}};
    for (int i = 0; i <= SEGMENTS; i++) {
        const float a = angle + 3.14159265f + 3.14159265f * i / SEGMENTS;
        vertices[i + 1] = (SDL_Vertex){{cx + cosf(a) * radius, cy + sinf(a) * radius}, rgba(edge, 255), {0, 0}};
    }
    for (int i = 0; i < SEGMENTS; i++) {
        indices[i * 3] = 0; indices[i * 3 + 1] = i + 1; indices[i * 3 + 2] = i + 2;
    }
    SDL_RenderGeometry(ren, NULL, vertices, SEGMENTS + 2, indices, SEGMENTS * 3);
}

/* A filled circle, 128-segment fan. */
static void jb_disc_circle(float cx, float cy, float radius, unsigned c)
{
    enum { SEGMENTS = 128 };
    SDL_Vertex vertices[SEGMENTS + 2];
    int indices[SEGMENTS * 3];
    const SDL_Color ink = rgba(c, 255);
    vertices[0] = (SDL_Vertex){{cx, cy}, ink, {0, 0}};
    for (int i = 0; i <= SEGMENTS; i++) {
        const float a = i * 6.28318531f / SEGMENTS;
        vertices[i + 1] = (SDL_Vertex){{cx + cosf(a) * radius, cy + sinf(a) * radius}, ink, {0, 0}};
    }
    for (int i = 0; i < SEGMENTS; i++) {
        indices[i * 3] = 0; indices[i * 3 + 1] = i + 1; indices[i * 3 + 2] = i + 2;
    }
    SDL_RenderGeometry(ren, NULL, vertices, SEGMENTS + 2, indices, SEGMENTS * 3);
}

/* A ring of the given width centred on radius, 128 segments, drawn as a triangle strip. */
static void jb_disc_ring(float cx, float cy, float radius, float width, unsigned c, int alpha)
{
    enum { SEGMENTS = 128 };
    SDL_Vertex vertices[(SEGMENTS + 1) * 2];
    int indices[SEGMENTS * 6];
    const SDL_Color ink = rgba(c, alpha);
    for (int i = 0; i <= SEGMENTS; i++) {
        const float a = i * 6.28318531f / SEGMENTS, cs = cosf(a), sn = sinf(a);
        vertices[i * 2] = (SDL_Vertex){{cx + cs * (radius + width * 0.5f), cy + sn * (radius + width * 0.5f)}, ink, {0, 0}};
        vertices[i * 2 + 1] = (SDL_Vertex){{cx + cs * (radius - width * 0.5f), cy + sn * (radius - width * 0.5f)}, ink, {0, 0}};
    }
    for (int i = 0; i < SEGMENTS; i++) {
        const int at = i * 6;
        indices[at] = i * 2; indices[at + 1] = i * 2 + 1; indices[at + 2] = i * 2 + 2;
        indices[at + 3] = i * 2 + 2; indices[at + 4] = i * 2 + 1; indices[at + 5] = i * 2 + 3;
    }
    SDL_RenderGeometry(ren, NULL, vertices, (SEGMENTS + 1) * 2, indices, SEGMENTS * 6);
}

/* The disc: rim, tinted half face, grooves at 73, 55 and 40 % of the radius, emblem, hub; the angle spins it. */
static void draw_jb_disc(float x, float y, float size, const JbTrack* track, float angle)
{
    unsigned light, mid, dark;
    const char* emblem;
    jb_disc_palette(track, &light, &mid, &dark, &emblem);
    const float radius = size * 0.5f, cx = x + radius, cy = y + radius;
    jb_disc_circle(cx, cy, radius, 0xc9c3d6);
    jb_disc_circle(cx, cy, radius * 0.95f, 0xe4e1ea);
    if (track) {
        const float face = radius * 0.95f;
        jb_disc_half(cx, cy, face, angle, light, dark);
        jb_disc_ring(cx, cy, radius * 0.73f, fmaxf(0.7f, size * 0.007f), 0x000000, 20);
        jb_disc_ring(cx, cy, radius * 0.55f, fmaxf(0.7f, size * 0.007f), 0x000000, 15);
        jb_disc_ring(cx, cy, radius * 0.40f, fmaxf(0.7f, size * 0.007f), 0x000000, 30);
        color(mid, 230);
        SDL_RenderDrawLineF(ren, cx + cosf(angle) * face, cy + sinf(angle) * face,
                            cx - cosf(angle) * face, cy - sinf(angle) * face);
        if (*emblem) {
            const float icon_x = cx + sinf(angle) * radius * 0.45f;
            const float icon_y = cy - cosf(angle) * radius * 0.45f;
            const int font = size > 90 ? F_H2 : F_SMALL;
            text(font, icon_x, icon_y - (size > 90 ? 12 : 6), 0xffffff, 230, CENTER, emblem);
        }
    }
    const float hub = radius * 0.31f;
    jb_disc_circle(cx, cy, hub, 0xebe8f1);
    jb_disc_ring(cx, cy, hub, fmaxf(0.8f, size * 0.012f), 0xb9b2c8, 255);
    jb_disc_ring(cx, cy, radius * 0.21f, fmaxf(0.8f, size * 0.015f), 0xc9c3d6, 255);
    jb_disc_circle(cx, cy, radius * 0.105f, C->group);
}

/* The spin angle from the frame clock (one turn per 3.2 s, only while playing); a frame gap is capped at 0.1 s so a hitch doesn't jump. */
static float jb_disc_animation_angle(void)
{
    static uint64_t last_tick;
    static double angle;
    const uint64_t now = armGetSystemTick();
    /* Audio position advances in callback-sized chunks; use the frame clock to keep the spin smooth. */
    if (last_tick) {
        double elapsed = (double)armTicksToNs(now - last_tick) / 1e9;
        if (elapsed > 0.1) elapsed = 0.1;
        if (jb_playing >= 0 && !jb_paused && !jb_ended) angle += elapsed * 6.28318530718 / 3.2;
    }
    last_tick = now;
    angle = fmod(angle, 6.28318530718);
    return (float)angle;
}

/* The visualizer box: the disc in the middle, the bands as bars along the foot (at most 72 px high). */
static void draw_jb_visualizer(float x, float y, float w, float h, const JbTrack* track, float angle)
{
    jb_visual_update();
    group_box(x, y, w, h);
    text(F_SMALL, x + 18, y + 14, C->text, 255, LEFT, "AUDIO VISUALIZER");
    text(F_TINY, x + 18, y + 34, C->muted, 255, LEFT,
         jb_playing < 0 ? "Pick a track to begin" : jb_paused ? "Playback paused" : "Reacting to the music");
    const float cx = x + w * 0.5f, cy = y + h * 0.48f;
    const float disc_size = fminf(w * 0.62f, h * 0.38f);
    draw_jb_disc(cx - disc_size * 0.5f, cy - disc_size * 0.5f, disc_size, track, angle);
    const unsigned glow = 0x2ee6c8;
    const float gap = (w - 28) / JB_VIS_BANDS;
    for (int i = 0; i < JB_VIS_BANDS; i++) {
        const float bar_h = 4.f + jb_visual_bands[i] * fminf(72.f, h * 0.16f);
        fill_round(x + 14 + i * gap, y + h - 18 - bar_h, fmaxf(2, gap - 2), bar_h, 2,
                   i % 4 ? glow : ld->pal->play, 235);
    }
}

/* The Jukebox page. The state is copied under jb_mu, then drawn from the copy. Layout numbers are the PC page's at 1280x720:
 * rows 38 px, the player dock 104 px at the foot, the visualizer 270 px wide at the right. */
static void draw_jukebox(void)
{
    float sx, sy, sw, sh;
    page_head(&sx, &sy, &sw, &sh, T_jukebox_title, "The game's music and sound effects, played from your disc. Nothing of it is copied anywhere.");
    float x = sx + 40, y = sy + 26;
    pthread_mutex_lock(&jb_mu);
    const int state = jb_state, all = jb_n, making = jb_making, wanted = jb_want;
    if (state == 2) jb_view_make();
    const int n = state == 2 ? jb_vn : 0;
    char why[200]; snprintf(why, sizeof why, "%s", jb_why);
    pthread_mutex_unlock(&jb_mu);
    /* the list, at the left */
    {   /* the tabs (jukebox-page.js's), over the list; ZL / ZR change them too */
        static const char* const tab_name[3] = {T_jukebox_tab_music, T_jukebox_tab_sfx, T_jukebox_tab_favorites};
        tabs(I_JBTAB, tab_name, 3, jb_tab, x, y + 88, 0, 0, 10, 8);
        if (state == 2) {
            char cnt[48]; snprintf(cnt, sizeof cnt, jb_tab == 1 ? "%d sound effects" : jb_tab == 2 ? "%d favorites" : "%d songs", n);
            text(F_SMALL, sx + sw - 40, y + 100, C->muted, 255, RIGHT, cnt);
        }
        const float vx = x + 500;
        tab(I_JBVIZ, 0, vx, y + 88, 150, 40, 10, F_SMALL, 12, jb_visual_on ? "Visualizer: on" : "Visualizer: off", jb_visual_on);
    }
    const float lx = x, ly = y + 140, lw = sw - 80, rh = 38;
    const float dock_y = sy + sh - 122, list_y = ly + 24, list_h = dock_y - list_y - 10;
    const float visual_w = jb_visual_on ? 270.f : 0.f, visual_gap = jb_visual_on ? 14.f : 0.f;
    const float track_w = lw - visual_w - visual_gap;
    const int playing = jb_playing, selected = state == 2 ? jb_at(jb_sel) : -1;
    const JbTrack* disc_track = playing >= 0 && playing < all ? &jb_list[playing]
        : selected >= 0 && selected < all ? &jb_list[selected] : NULL;
    const float disc_angle = jb_disc_animation_angle();
    if (jb_visual_on) draw_jb_visualizer(lx + track_w + visual_gap, ly, visual_w,
                                          dock_y - ly - 10, disc_track, disc_angle);
    group_box(lx, ly, track_w, dock_y - ly - 10);
    text(F_TINY, lx + 18, ly + 7, C->muted, 255, LEFT, "TRACK");
    text(F_TINY, lx + track_w - 205, ly + 7, C->muted, 255, LEFT, "TYPE");
    text(F_TINY, lx + track_w - 24, ly + 7, C->muted, 255, RIGHT, "LENGTH");
    if (state == 1 || state == 0) text(F_BODY, lx + 24, list_y + 24, C->muted, 255, LEFT, "Reading the songs on your disc...");
    else if (state < 0) text_wrap(F_BODY, lx + 24, list_y + 24, track_w - 48, 0xd06a3a, 255, why, 1);
    else if (!n) text_wrap(F_BODY, lx + 24, list_y + 24, track_w - 48, C->muted, 255, jb_tab == 2
             ? "No favorites yet. Pick a song or a sound effect and press Favorite beside the player to add it here."
             : jb_tab == 1 ? "This disc has no sound effects the Jukebox can play." : "This disc has no songs.", 1);
    else {
        const int rows = list_fit(list_h, rh);
        jb_rows = rows;
        /* The focused song kept in view, a row of the next ones showing. The focus is a place among the rows drawn,
         * so when they move it moves back with them: kept on the same song (it ran on to the end of the list once,
         * each frame's scroll taking the next song) */
        list_follow(I_TRACK, &jb_first, jb_sel, rows, n);
        const int first = jb_first;
        LIST_EACH(i, first, rows, n) {
            const int at = jb_view[i];
            const JbTrack* t = &jb_list[at];
            const int on = at == jb_playing;
            const float ry = list_row(I_TRACK, i, lx, list_y, track_w, rh, i, first, on, 0);
            char len[16] = ""; if (t->seconds > 0) clock_text(t->seconds, len, sizeof len);
            fill_round(lx + 18, ry + 6, 26, 26, 13, on ? ld->pal->play : C->tab_active_bg, 220);
            fill_round(lx + 22, ry + 10, 18, 18, 9, C->group, 255);
            fill_round(lx + 26, ry + 14, 10, 10, 5, on ? ld->pal->play : C->muted, 255);
            if (on) text(F_SMALL, lx + 31, ry + 8, C->tab_active, 255, CENTER, jb_paused ? "Ⅱ" : "♪");
            else if (at == making || at == wanted) text(F_TINY, lx + 31, ry + 11, C->tab_active, 255, CENTER, "…");
            text(F_BODY, lx + 56, ry + 8, on ? C->tab_active : (t->is_short ? C->muted : C->label), 255, LEFT, t->name);
            text(F_SMALL, lx + track_w - 205, ry + 11, C->muted, 255, LEFT, t->is_sfx ? "Sound effect" : t->is_short ? "Jingle" : "Music");
            if (jb_tab != 2 && jb_is_fav(t->sound)) text(F_BODY, lx + track_w - 105, ry + 8, 0xe0a020, 255, CENTER, "★");
            text(F_SMALL, lx + track_w - 24, ry + 11, C->muted, 255, RIGHT, len);
        }
    }
    group_box(lx, dock_y, lw, 104);
    draw_jb_disc(lx + 12, dock_y + 25, 54, disc_track, disc_angle);
    if (playing >= 0 && playing < all) {
        const JbTrack* t = &jb_list[playing];
        text_wrap(F_LABEL, lx + 76, dock_y + 16, 280, C->text, 255, t->name, 1);
        const double rate = jb_song.rate > 0 ? jb_song.rate : 1, at = jb_pos / rate, total = fmax(jb_song.frames / rate, t->seconds); /* the head is shorter than the song */
        const float progress_x = lx + 370, progress_w = lw - 370 - 500, by = dock_y + 42;
        fill_round(progress_x, by, progress_w, 8, 4, C->group_line, 255);
        if (total > 0) fill_round(progress_x, by, progress_w * (float)fmin(1, at / total), 8, 4, ld->pal->play, 255);
        char a[16], b[16]; clock_text(at, a, sizeof a); clock_text(total, b, sizeof b);
        text(F_SMALL, progress_x, by + 14, C->muted, 255, LEFT, a);
        text(F_SMALL, progress_x + progress_w, by + 14, C->muted, 255, RIGHT, b);
        text(F_SMALL, lx + 76, dock_y + 48, C->muted, 255, LEFT, jb_ended ? "Played to its end." : jb_paused ? "Paused." :
             jb_song.loop_end > 0 ? (jb_loop ? "Its loop repeats while Loop is on." : "Plays to its end.") : "Plays once.");
    } else {
        text_wrap(F_LABEL, lx + 76, dock_y + 16, 280, C->muted, 255, T_jukebox_now, 1);
        text(F_SMALL, lx + 76, dock_y + 48, C->muted, 255, LEFT, making >= 0 || wanted >= 0 ? "Preparing the song..." : "Pick a song");
        fill_round(lx + 370, dock_y + 42, lw - 370 - 500, 8, 4, C->group_line, 255);
    }
    const float cy = dock_y + 31;
    float bx = lx + lw - 474;
    button(I_JBPREV, 0, bx, cy, 64, 42, "Prev", state == 2 && n > 0); bx += 70;
    button(I_JBPLAY, 0, bx, cy, 74, 42, playing >= 0 && !jb_paused && !jb_ended ? "Pause" : "Play", state == 2); bx += 80;
    button(I_JBSTOP, 0, bx, cy, 64, 42, "Stop", playing >= 0); bx += 70;
    button(I_JBNEXT, 0, bx, cy, 64, 42, "Next", state == 2 && n > 0); bx += 70;
    {   /* the star: the playing track's, else the focused one's (jukebox-page.js's star in the player) */
        const int which = playing >= 0 ? playing : jb_at(jb_sel);
        const int fav = which >= 0 && jb_is_fav(jb_list[which].sound);
        button(I_JBFAV, 0, bx, cy, 88, 42, fav ? "★ Fav" : "☆ Fav", state == 2 && which >= 0); bx += 94;
    }
    button(I_JBLOOP, 0, bx, cy, 90, 42, jb_loop ? "Loop: on" : "Loop: off", 1);
    if (state < 0) text_wrap(F_TINY, lx + 76, dock_y + 73, lw - 550, 0xd06a3a, 255, why, 1);
    else if (state == 2 && why[0]) text_wrap(F_TINY, lx + 76, dock_y + 73, lw - 550, 0xd06a3a, 255, why, 1);
    if (jb_autoplay >= 0 && state == 2) { jb_sel = jb_autoplay < n ? jb_autoplay : 0; jb_pick(jb_at(jb_sel)); jb_autoplay = -1; }
}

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
static int dx_filter, dx_view[512], dx_vn, dx_sel, dx_first, dx_rows;
static const char* const DX_FILTER[4] = {"All", "Obtainable", "Battle only", "Hidden on disc"};

static void dx_textures_free(void)
{
    for (int i = 0; i < 512; i++) if (dx_tex[i]) { SDL_DestroyTexture(dx_tex[i]); dx_tex[i] = NULL; }
}
/* the Pokédex's Walking and Running (dexwalk.c): <game folder>/walks.bin, made by sd-extras.js; opened when the stage first wants it */
static DexWalk* dx_walks;
static int dx_walks_tried, dx_motion, dx_motion_nat = -1;   /* dx_motion (0 idle, 1 walk, 2 run) is the one chosen Pokémon's, dx_motion_nat */
static void dx_model_free(void);
/* Gives the Pokédex back (disc, sprites, model, walks): when the game changes or the launcher closes. */
static void dx_free(void)
{
    dexwalk_close(dx_walks);
    dx_walks = NULL; dx_walks_tried = 0; dx_motion_nat = -1;
    hero_preview_invalidate(1);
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
/* Reads the Pokédex once for the shown game from the disc's text: "P" lines are Pokémon, "E" lines the evolutions of the
 * Pokémon above them. dx_n stays 0 with dx_why set when the disc can't be read. */
static void dx_load(void)
{
    if (dx_n >= 0 && !strcmp(dx_dir, gm->dir)) return;
    dx_free();
    snprintf(dx_dir, sizeof dx_dir, "%s", gm->dir);
    dx_n = 0;
    dx_sel = dx_first = 0;
    dx_why[0] = 0;
    if (disc_problem || !disc[0]) { snprintf(dx_why, sizeof dx_why, "%s", disc_problem ? disc_problem : "There's no game disc."); return; }
    const u64 t0 = armGetSystemTick();
    dx_disc = dexdisc_open(disc, dx_why, sizeof dx_why);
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
static SDL_Texture* dx_sprite(int national)
{
    if (national <= 0 || national >= 512) return NULL;
    if (dx_tex[national] || !dx_disc) return dx_tex[national];
    int w, h; unsigned char* px_;
    if (dexdisc_sprite(dx_disc, national, &w, &h, &px_) && w <= 512 && h <= 512) dx_tex[national] = image(px_, w, h);
    free(px_);
    return dx_tex[national];
}
/* The filter tabs: All, Obtainable (not locked), Battle only, Hidden on disc. */
static int dx_matches(const DexMon* m)
{
    return dx_filter == 0 || (dx_filter == 1 && !m->locked) || (dx_filter == 2 && !strcmp(m->kind, "battle")) || (dx_filter == 3 && !strcmp(m->kind, "hidden"));
}
/* The rows the filter shows, as indexes into dx; the selection stays inside them. */
static void dx_view_make(void)
{
    dx_vn = 0;
    for (int i = 0; i < dx_n && dx_vn < 512; i++) if (dx_matches(&dx[i])) dx_view[dx_vn++] = i;
    if (dx_sel >= dx_vn) dx_sel = dx_vn ? dx_vn - 1 : 0;
}
static void dx_filter_set(int f)
{
    if (f == dx_filter) return;
    dx_filter = f; dx_sel = dx_first = 0;
}
/* A type's pill colour (the PC launcher's palette). */
static unsigned dx_type_color(const char* t)
{
    static const struct { const char* name; unsigned c; } T[] = {
        {"Normal", 0x9a9a72}, {"Fighting", 0xc03028}, {"Flying", 0x8f78d8}, {"Poison", 0xa040a0}, {"Ground", 0xc8a850},
        {"Rock", 0xb8a038}, {"Bug", 0x98a820}, {"Ghost", 0x705898}, {"Steel", 0x9898b8}, {"Fire", 0xe87028},
        {"Water", 0x5880e8}, {"Grass", 0x58a840}, {"Electric", 0xd8b018}, {"Psychic", 0xe85080}, {"Ice", 0x70b8b8},
        {"Dragon", 0x7038f8}, {"Dark", 0x705848}};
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
/* the Pokémon that evolves into this one, or NULL */
static const DexMon* dx_from(int national)
{
    for (int i = 0; i < dx_n; i++) for (int k = 0; k < dx[i].nevo; k++) if (dx_evo[dx[i].evo + k].into == national) return &dx[i];
    return NULL;
}
/* its family's evolutions, one line a path from the first ("Bulbasaur → Ivysaur (Level 16) → Venusaur (Level 32)"),
 * and the notes of those into and out of this one */
static int dx_paths(const DexMon* m, int depth, const char* prefix, char lines[][240], int nl, int max)
{
    if (nl >= max || depth > 6) return nl;
    if (!m->nevo) { snprintf(lines[nl], 240, "%s", prefix); return nl + 1; }
    for (int k = 0; k < m->nevo && nl < max; k++) {
        const DexEvo* e = &dx_evo[m->evo + k];
        const DexMon* to = dx_mon(e->into);
        if (!to) continue;
        char next[240];
        snprintf(next, sizeof next, "%s  →  %s%s%s%s", prefix, to->name, e->text[0] ? " (" : "", e->text, e->text[0] ? ")" : "");
        nl = dx_paths(to, depth + 1, next, lines, nl, max);
    }
    return nl;
}

/* the 3D model of the chosen Pokémon (dexmodel.c): loaded once the list rests on it a moment, drawn into a texture */
static DexModel* dx_model;
static int dx_model_for = -1, dx_model_failed;
static char dx_model_why[160];
static ModelStage dx_stage = MODEL_STAGE;
static int dx_model_want = -1, dx_model_asked;   /* the Pokémon whose model A (or a tap) asked for */
static void dx_model_free(void)
{
    if (dx_model) dexmodel_free(dx_model);
    dx_model = NULL; dx_model_for = -1; dx_model_failed = 0;
}

static const char* const DX_MOTION[3] = {"Idle", "Walking", "Running"};
static int dx_motion_of(const DexMon* m) { return dx_motion_nat == m->national ? dx_motion : 0; }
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
/* the chosen Pokémon's motion, the next or the one before: its model is made again playing it */
static void dx_motion_step(int d)
{
    if (dx_vn <= 0) return;
    const DexMon* m = &dx[dx_view[dx_sel < dx_vn ? dx_sel : 0]];
    if (!dx_has_walk(m->national)) return;
    dx_motion = (dx_motion_of(m) + d + 3) % 3;
    dx_motion_nat = m->national;
    dx_model_want = m->national; dx_model_for = -1; dx_model_asked = 1;
}

static DexModel* hero_preview_model;
static unsigned char* hero_preview_base;
static size_t hero_preview_base_size;
static int hero_preview_base_hero = -1, hero_preview_revision = 1, hero_preview_drawn_revision = -1;
static char hero_preview_game[16], hero_preview_why[160];   /* ("colosseum" must fit, or it never matches gm->id) */


/* ---- Customize: hero model preview (recoloured in memory) ---- */
/* The preview model is made again at the next draw; source_changed also drops the base model read from the disc
 * (another hero or game). */
static void hero_preview_invalidate(int source_changed)
{
    if (hero_preview_model) dexmodel_free(hero_preview_model);
    hero_preview_model = NULL;
    hero_preview_drawn_revision = -1;
    hero_preview_revision++;
    hero_preview_why[0] = 0;
    if (source_changed) {
        free(hero_preview_base);
        hero_preview_base = NULL;
        hero_preview_base_size = 0;
        hero_preview_base_hero = -1;
        hero_preview_game[0] = 0;
    }
}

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
static int hero_preview_recolor(unsigned char* payload, size_t size)
{
    uint8_t rgb[COLO_HERO_COLOR_MAX_REGIONS * 3] = {0};
    uint8_t set[COLO_HERO_COLOR_MAX_REGIONS] = {0};
    const ColoHeroColorHero* hero = &colo_hero_colors[hero_color_hero];
    for (size_t r = 0; r < hero->nregions; r++) {
        const HeroColorChoice* choice = &hero_color_choice[hero_color_hero][r];
        set[r] = choice->set;
        memcpy(rgb + r * 3, choice->rgb, 3);
    }
    if (size < 24 || hero_preview_le32(payload) != 2) return 0;
    const uint32_t ntextures = hero_preview_le32(payload + 20);
    if (ntextures > 256) return 0;
    size_t at = 24;
    for (uint32_t i = 0; i < ntextures; i++) {
        if (at > size || size - at < 8) return 0;
        const uint32_t w = hero_preview_le16(payload + at), h = hero_preview_le16(payload + at + 2);
        at += 8;
        at = (at + 3) & ~(size_t)3;
        if (!w || !h || (size_t)w > SIZE_MAX / 4 / h) return 0;
        const size_t bytes = (size_t)w * h * 4;
        if (at > size || bytes > size - at) return 0;
        if (!hero_preview_recolor_texture(hero_color_hero, payload + at, w, h, rgb, set)) return 0;
        at += bytes;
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
    hero_preview_base_hero = -1;   /* the model is made again with that clip */
}

/* Makes the preview when something changed: the hero's base model is read from the disc (after a hero or game change),
 * then a recoloured copy is loaded, each cached by revision so an unchanged frame does nothing. Runs on the UI thread. */
static void hero_preview_prepare(void)
{
    if (hero_preview_base_hero != hero_color_hero || strcmp(hero_preview_game, gm->id)) {
        static int last_hero = -1;
        const int new_hero = last_hero != hero_color_hero || strcmp(hero_preview_game, gm->id);
        if (last_hero != hero_color_hero) hero_motion = 0;
        last_hero = hero_color_hero;
        hero_preview_invalidate(1);
        dx_load();
        if (new_hero) { memset(hero_avail, 0, sizeof hero_avail); if (dx_disc) heroretarget_slots(dx_disc, gm->id[0] == 'x', hero_color_hero, hero_avail); }
        const int ms = HERO_MOTIONS[hero_motion].slot;
        dexhsd_force_clip = ms <= -2 ? colo_hero_field_clip[gm->id[0] == 'x'][-2 - ms] : -1;
        if (!dx_disc) snprintf(hero_preview_why, sizeof hero_preview_why, "%s", dx_why[0] ? dx_why : "The game disc can't be read.");
        else {
            /* walking and running on the hero's own standing model, else the field hero's moved onto its battle model; a battle slot on its
             * battle model, with its own clip or Wes's moved over (heroretarget.c, hero-look.js fromWes) */
            if (ms >= 0 || (ms <= -2 && !hero_stand_has()))
                hero_preview_base = heroretarget_model(dx_disc, gm->id[0] == 'x', hero_color_hero, ms, &hero_preview_base_size, hero_preview_why, sizeof hero_preview_why);
            else
                hero_preview_base = dexdisc_hero_model(dx_disc, hero_color_hero, ms <= -2, &hero_preview_base_size, hero_preview_why, sizeof hero_preview_why);
            if (!hero_preview_base && !hero_preview_why[0]) snprintf(hero_preview_why, sizeof hero_preview_why, "The hero model can't be read.");
        }
        dexhsd_force_clip = -1;
        colo_log("launcher: hero %d model: %d motion slots (clips %d %d %d %d %d %d %d %d), motion %d\n", hero_color_hero, dexhsd_slot_count, dexhsd_slot_clip[0], dexhsd_slot_clip[1], dexhsd_slot_clip[2], dexhsd_slot_clip[3], dexhsd_slot_clip[4], dexhsd_slot_clip[5], dexhsd_slot_clip[6], dexhsd_slot_clip[7], hero_motion);
        hero_preview_base_hero = hero_color_hero;
        snprintf(hero_preview_game, sizeof hero_preview_game, "%s", gm->id);
        if (!hero_preview_base) {
            hero_preview_drawn_revision = hero_preview_revision;
            return;
        }
    }
    if (hero_preview_drawn_revision == hero_preview_revision) return;
    if (hero_preview_model) dexmodel_free(hero_preview_model);
    hero_preview_model = NULL;
    unsigned char* payload = malloc(hero_preview_base_size);
    if (!payload) snprintf(hero_preview_why, sizeof hero_preview_why, "There's not enough memory to show the model.");
    else {
        memcpy(payload, hero_preview_base, hero_preview_base_size);
        if (!hero_preview_recolor(payload, hero_preview_base_size))
            snprintf(hero_preview_why, sizeof hero_preview_why, "The hero model data is damaged.");
        else {
            hero_preview_model = dexmodel_load(ren, payload, hero_preview_base_size, hero_preview_why, sizeof hero_preview_why);
            payload = NULL;
            if (hero_preview_model) stage_start(&hero_stage, hero_stage.held);
        }
        free(payload);
    }
    hero_preview_drawn_revision = hero_preview_revision;
}


static void hero_preview_draw(float x, float y, float w, float h)
{
    hero_preview_prepare();
    if (stage_draw(&hero_stage, hero_preview_model, x, y, w, h)) return;
    text_wrap(F_SMALL, x + 24, y + h / 2 - 30, w - 48, C->muted, 255,
              hero_preview_why[0] ? hero_preview_why : "Making the model from your disc…", 1);
}

/* the stage: the model when it's there, else why not, over the sheet's group colour */
static void dx_draw_stage(const DexMon* m, float x, float y, float w, float h)
{
    const u64 now = armGetSystemTick();
    /* a model is read only when asked for (a disc read takes ~2 s on the Switch: going through the list never waits);
     * the frame that asked shows "Making…" first */
    if (dx_model_for != m->national && dx_model_want == m->national && dx_model_asked++) {
        dx_model_free();
        size_t size = 0;
        const int motion = dx_motion_of(m);
        unsigned char* payload = !dx_disc ? NULL : motion && dx_has_walk(m->national)
            ? dexdisc_model_walk(dx_disc, m->national, dx_walks, motion == 2, &size, dx_model_why, sizeof dx_model_why)
            : dexdisc_model(dx_disc, m->national, &size, dx_model_why, sizeof dx_model_why);
        const u64 made = armGetSystemTick();
        dx_model = payload ? dexmodel_load(ren, payload, size, dx_model_why, sizeof dx_model_why) : NULL;
        dx_model_for = m->national; dx_model_failed = !dx_model;
        stage_start(&dx_stage, 0);
        const u64 loaded = armGetSystemTick();
        if (!dx_model) colo_log("launcher: the Pokédex: no model for %d: %s\n", m->national, dx_model_why);
        else colo_log("launcher: the Pokédex: %s's model made from the disc in %llu ms, loaded in %llu ms\n", m->name,
                      (unsigned long long)(armTicksToNs(made - now) / 1000000), (unsigned long long)(armTicksToNs(loaded - made) / 1000000));
    }
    {   /* the motion row (pokedex-page.js's Motion list: Idle, Walking, Running) */
        const int has = dx_has_walk(m->national);
        const float mx = x + w - 290, my = y + h + 10;   /* under the box, right of the heading (name, types), 290 wide */
        const int shown = stage_draw(&dx_stage, dx_model_for == m->national ? dx_model : NULL, x, y, w, h);
        button(I_DEX_MOTION, -1, mx, my, 40, 32, "<", has);
        text(F_SMALL, mx + 145, my + 6, has ? C->label : C->muted, 255, CENTER, has ? DX_MOTION[dx_motion_of(m)] : "No walks.bin: idle only");
        button(I_DEX_MOTION, 1, mx + 250, my, 40, 32, ">", has);
        if (shown) {
            text(F_TINY, x + 14, y + h - 24, C->muted, 255, LEFT, "Right stick turns it  ·  press it to put it back");
            return;
        }
    }
    /* no model (yet): its sprite, as the list has it, and what's happening */
    SDL_Texture* s = dx_sprite(m->national);
    if (s) { SDL_SetTextureAlphaMod(s, 150); SDL_RenderCopyF(ren, s, NULL, &(SDL_FRect){x + w / 2 - 64, y + h / 2 - 72, 128, 128}); SDL_SetTextureAlphaMod(s, 255); }
    text(F_SMALL, x + w / 2, y + h - 34, C->muted, 255, CENTER,
         dx_model_for == m->national && dx_model_failed ? dx_model_why
         : dx_model_want == m->national ? "Making the model from your disc..." : "A  Show the 3D model");
}

/* one Pokémon of an evolution chain: its sprite and name (pokedex-page.js stage) */
static float dx_chain_stage(const DexMon* m, float x, float y, int chosen)
{
    SDL_Texture* s = dx_sprite(m->national);
    const float nw = text_width(F_SMALL, m->name), w = 36 + nw + 18;
    if (chosen) fill_round(x, y, w, 40, 10, C->tab_active_bg, 255);
    else framed(x, y, w, 40, 10, 1, C->group_line, C->group);
    if (s) SDL_RenderCopyF(ren, s, NULL, &(SDL_FRect){x + 4, y + 4, 32, 32});
    text(F_SMALL, x + 40, y + 10, chosen ? C->tab_active : C->label, 255, LEFT, m->name);
    return w;
}

/* The Pokédex page: filter tabs and list at the left, the chosen Pokémon (stage, stats, traits, evolutions) at the right. */
static void draw_pokedex(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    const float x = sx + 32, top = sy + 20, bottom = sy + sh - 20;
    dx_load();
    text(F_H2, x, top, C->text, 255, LEFT, T_pokedex_title);
    if (dx_n <= 0) {
        char why[300];
        snprintf(why, sizeof why, "The Pokédex is read from your game disc, and it can't be: %s", dx_why[0] ? dx_why : "the disc has no Pokémon data.");
        text_wrap(F_BODY, x, top + 52, sw - 64, C->muted, 255, why, 1);
        return;
    }
    int open = 0;
    for (int i = 0; i < dx_n; i++) open += !dx[i].locked;
    char sum[160];
    snprintf(sum, sizeof sum, "%d Pokémon on your disc. %d can be obtained in the game; the rest are locked away.", dx_n, open);
    text(F_SMALL, x + 140, top + 9, C->muted, 255, LEFT, sum);
    dx_view_make();

    /* ---- the browse column (pokedex-browse): the filters, then the list */
    const float bx = x, bw = 360, by = top + 50;
    char fl[4][48];
    const char* fp[4];
    for (int i = 0; i < 4; i++) {   /* the filters (pokedex-page.js FILTERS), two a row, each with how many it shows */
        int count = 0;
        for (int k = 0; k < dx_n; k++) { const int was = dx_filter; dx_filter = i; count += dx_matches(&dx[k]); dx_filter = was; }
        snprintf(fl[i], sizeof fl[i], "%s  %d", DX_FILTER[i], count);
        fp[i] = fl[i];
    }
    tabs_s(I_DEXTAB, fp, 4, dx_filter, bx, by, (bw - 8) / 2, 0, 17, 7, TAB_STYLE(.h = 34, .font = F_SMALL, .gap = 8, .wrap = bx + bw));
    const float lx = bx, ly = by + 86, lw = bw, rh = 46, lh = bottom - ly;
    group_box(lx, ly, lw, lh);
    const int n = dx_vn, rows = list_fit(lh, rh);
    dx_rows = rows;
    if (!n) text(F_BODY, lx + 24, ly + 24, C->muted, 255, LEFT, "No Pokémon match.");
    list_follow(I_DEX, &dx_first, dx_sel, rows, n);   /* kept in view, a row of the next ones showing (as the Jukebox's songs) */
    LIST_EACH(i, dx_first, rows, n) {
        const DexMon* m = &dx[dx_view[i]];
        const int on = i == dx_sel;
        const float ry = list_row(I_DEX, i, lx, ly, lw, rh, i, dx_first, on, 0);
        SDL_Texture* t = dx_sprite(m->national);
        if (t) { if (m->locked) SDL_SetTextureAlphaMod(t, 110); SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){lx + 12, ry + 3, 40, 40}); SDL_SetTextureAlphaMod(t, 255); }
        char num[8]; snprintf(num, sizeof num, "#%03d", m->national);
        text(F_TINY, lx + 60, ry + 14, C->muted, 255, LEFT, num);
        text(F_BODY, lx + 106, ry + 10, on ? C->tab_active : m->locked ? C->muted : C->label, 255, LEFT, m->name);
        if (m->locked) {   /* the lock (pokedex-entry-lock) */
            const float kx = lx + lw - 30, ky = ry + 15;
            fill_round(kx, ky + 6, 14, 11, 2, C->muted, 255);
            fill_round(kx + 3, ky, 8, 10, 4, C->muted, 255);
            fill_round(kx + 5, ky + 2, 4, 6, 2, on ? C->tab_active_bg : C->group, 255);
        }
    }
    if (!n) return;

    /* ---- the detail column (pokedex-detail): the stage, then the info */
    const DexMon* m = &dx[dx_view[dx_sel < n ? dx_sel : 0]];
    const float dx0 = bx + bw + 24, dw = sx + sw - 32 - dx0;
    dx_draw_stage(m, dx0, by, dw, 216);
    float y = by + 228;
    /* the heading: number, name, types */
    char num[8]; snprintf(num, sizeof num, "#%03d", m->national);
    text(F_BODY, dx0, y + 6, C->muted, 255, LEFT, num);
    text(F_H2, dx0 + 56, y, C->text, 255, LEFT, m->name);
    float tx = dx0 + 56 + text_width(F_H2, m->name) + 14;
    for (int k = 0; k < 2; k++) if (m->types[k][0]) {
        tx += type_pill(tx, y + 6, m->types[k]);
    }
    y += 42;
    {   /* the availability: the lock when it can't be had, the status's label and its note */
        const float ah = 50;
        fill_round(dx0, y, dw, ah, 10, m->locked ? 0xd06a3a : C->group_line, m->locked ? 60 : 255);
        if (!m->locked) fill_round(dx0 + 1, y + 1, dw - 2, ah - 2, 9, C->group, 255);
        float ax = dx0 + 14;
        if (m->locked) {
            fill_round(ax, y + 22, 16, 13, 2, 0xd06a3a, 255);
            fill_round(ax + 3, y + 14, 10, 12, 5, 0xd06a3a, 255);
            fill_round(ax + 6, y + 17, 4, 7, 2, C->sheet, 255);
            ax += 28;
        }
        text(F_SMALL, ax, y + 5, m->locked ? 0xd06a3a : C->title, 255, LEFT, m->label);
        char note[240]; snprintf(note, sizeof note, "%s", m->note);
        while (text_width(F_TINY, note) > dw - (ax - dx0) - 14 && strlen(note) > 4) strcpy(note + strlen(note) - 4, "...");
        text(F_TINY, ax, y + 27, C->label, 255, LEFT, note);
        y += ah + 10;
    }
    /* the facts: the base stats (each a bar of 255), and its height, weight and abilities */
    static const char* const STAT[6] = {"HP", "Attack", "Defense", "Sp. Atk", "Sp. Def", "Speed"};
    const float half = (dw - 24) / 2, sbx = dx0 + 76, sbw = half - 76 - 40, rowh = 20;
    int total = 0;
    for (int k = 0; k < 6; k++) {
        total += m->stats[k];
        const float r = y + k * rowh;
        stat_bar(dx0, r, sbx, sbw, STAT[k], m->stats[k], 255, m->stats[k] >= 100 ? 0x58a840 : m->stats[k] >= 60 ? ld->pal->play : 0xd06a3a);
    }
    const float qx = dx0 + half + 24;
    static const char* const TRAIT[4] = {"Height", "Weight", "Abilities", "Base total"};
    char tot[16]; snprintf(tot, sizeof tot, "%d", total);
    const char* trait[4] = {m->height, m->weight, m->abilities, tot};
    for (int k = 0; k < 4; k++) {
        text(F_TINY, qx, y + k * rowh + 1, C->muted, 255, LEFT, TRAIT[k]);
        text(F_TINY, qx + 92, y + k * rowh + 1, C->label, 255, LEFT, trait[k]);
    }
    y += 6 * rowh + 8;
    /* the evolution (pokedex-evolution-section): its family from the first, a row a path, the ways on the arrows */
    group_title(dx0, y, T_pokedex_evolution_title);
    y += 20;
    const DexMon* root = m;
    for (int guard = 0; guard < 6; guard++) { const DexMon* up = dx_from(root->national); if (!up) break; root = up; }
    if (!root->nevo) { text(F_SMALL, dx0, y + 6, C->muted, 255, LEFT, "It doesn't evolve."); return; }
    /* each path as its Pokémon: walked again from the root by the paths' choices */
    int paths = 0;
    const DexMon* path[16][4]; const DexEvo* way[16][4]; int len[16];
    {
        struct { const DexMon* m; int depth; const DexMon* trail[4]; const DexEvo* ways[4]; } stack[32];
        int sp = 0;
        stack[sp].m = root; stack[sp].depth = 0; stack[sp].trail[0] = root; sp++;
        while (sp > 0 && paths < 16) {
            sp--;
            const DexMon* at = stack[sp].m; const int d = stack[sp].depth;
            const DexMon* trail[4]; const DexEvo* ways[4];
            memcpy(trail, stack[sp].trail, sizeof trail); memcpy(ways, stack[sp].ways, sizeof ways);
            int kids = 0;
            for (int k = at->nevo - 1; k >= 0 && d < 3 && sp < 31; k--) {
                const DexEvo* e = &dx_evo[at->evo + k];
                const DexMon* to = dx_mon(e->into);
                if (!to) continue;
                kids++;
                stack[sp].m = to; stack[sp].depth = d + 1;
                memcpy(stack[sp].trail, trail, sizeof trail); memcpy(stack[sp].ways, ways, sizeof ways);
                stack[sp].trail[d + 1] = to; stack[sp].ways[d + 1] = e;
                sp++;
            }
            if (!kids) { memcpy(path[paths], trail, sizeof trail); memcpy(way[paths], ways, sizeof ways); len[paths] = d + 1; paths++; }
        }
    }
    const int shown_rows = (int)((bottom - y) / 46);
    for (int p = 0; p < paths && p < shown_rows; p++) {
        float cx = dx0;
        const float ry = y + p * 46;
        for (int k = 0; k < len[p]; k++) {
            if (k) {   /* the arrow, with how */
                const char* how = way[p][k] && way[p][k]->text[0] ? way[p][k]->text : "";
                const float aw = fmaxf(36, text_width(F_TINY, how) + 12);
                text(F_TINY, cx + aw / 2, ry + 1, C->muted, 255, CENTER, how);
                fill(cx + 4, ry + 24, aw - 12, 2, C->muted, 255);
                text(F_TINY, cx + aw - 10, ry + 15, C->muted, 255, LEFT, ">");
                cx += aw + 4;
            }
            if (cx > dx0 + dw - 60) break;
            cx += dx_chain_stage(path[p][k], cx, ry + 4, path[p][k] == m) + 6;
        }
    }
    if (paths > shown_rows && shown_rows > 0) {
        char more[48]; snprintf(more, sizeof more, "and %d more", paths - shown_rows);
        text(F_TINY, dx0 + dw, y - 20, C->muted, 255, RIGHT, more);
    }
}


/* ---- Frame: hints, question, draw, page changes ---- */
/* The hint line (right edge at x 1256, y 688, 1280x720 logical) and the toast above it (y 616); a page's own hints replace the
 * default line, and an open question replaces both. */
static void draw_hints(void)
{
    const char* h = asking ? "A  Yes     B  Cancel" : PAGES[page].hints ? PAGES[page].hints()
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

/* The yes / no box over the page; while it shows only I_YES and I_NO take touches (tap). */
static void draw_question(void)
{
    modal(290, 220, 700, 260);
    text_wrap(F_LABEL, 330, 258, 620, C->text, 255, asking, 1);
    fill_round(330, 398, 280, 52, 11, ld->pal->play, 255);
    text(F_LABEL, 470, 410, ld->pal->play_text, 255, CENTER, "A  Yes");
    item(I_YES, 0, 330, 398, 280, 52, 1);
    fill_round(670, 398, 280, 52, 11, C->group_line, 255);
    text(F_LABEL, 810, 410, C->text, 255, CENTER, "B  Cancel");
    item(I_NO, 0, 670, 398, 280, 52, 1);
}

/* One frame: palette from the dark mode row, the item list rebuilt (the draw functions register items as they draw, which
 * is what focus and touch use), page, top bar, question, hints. lang_tick runs after the present so "Downloading" is
 * already on screen. */
static void draw(void)
{
    C = row_on("darkMode") ? &ld->pal->dark : &ld->pal->light;
    nitems = 0;
    color(ld->pal->backdrop, 255);
    SDL_RenderClear(ren);
    PAGES[page].draw();
    draw_topbar();
    if (asking) draw_question();
    draw_hints();
    SDL_RenderPresent(ren);
    lang_tick();
}

/* ---------------------------------------------------------------- doing things */
#ifdef ORRE_LAUNCHER
/* The Orre Launcher's picker: the other game's settings, saves and disc, shown in place (its tab, or Y). The game
 * last shown opens next time (ORRE_DIR/orre.txt). */
static void select_game(const char* id)
{
    for (int i = 0; i < ngctx; i++) {
        if (strcmp(gctx[i].id, id) || &gctx[i] == gm) continue;
        story_close();   /* (the other game's own story) */
        if (choice) { choices_save(); free(choice); choice = NULL; }
        gm = &gctx[i]; ld = &gm->d;
        bg_tex = art[i].bg;
        mkdir(DIR_, 0755);
        jb_close(1);   /* (the other game's disc has its own songs) */
        disc[0] = 0; disc_problem = NULL; prompts_ready = 0; rand_seed[0] = 0; auto_backups = 1;
        choices_load(); hero_colors_load(); prompts_make(); check_disc(); list_backups(); slots_list(); set_search[0] = 0;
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

/* Changes page: runs the old page's leave and the new one's enter, focus back on its first item. */
static void go(int p)
{
    if (page != p && PAGES[page].leave) PAGES[page].leave();
    page = p; focus[p] = 0; focused_kind = -1;
    if (PAGES[p].enter) PAGES[p].enter();
}

/* ---- language packs: a chosen pack that isn't on the SD card is downloaded here, as the PC launcher does (src/language-packs.js
 * install; the catalog is launcher_langs.h). The download's hash is the catalog's, so its host isn't checked. */
#include "launcher_langs.h"

static const LangPack* lang_pack(const char* code)
{
    for (const LangPack* k = this_xd() ? LANG_PACKS_XD : LANG_PACKS; k->code; k++) if (!strcmp(k->code, code)) return k;
    return NULL;
}

/* Little-endian zip fields (a language pack is a zip file). */
static unsigned zu16(const u8* p) { return p[0] | p[1] << 8; }
static unsigned zu32(const u8* p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

/* the zip's files into folder dir, each under the pack's own folder name (code/...): 1, or 0 and why */
static int lang_unzip(const u8* z, size_t n, const char* code, const char* dir, char* why, size_t wn)
{
    size_t eocd = n;
    for (size_t i = n >= 22 ? n - 22 : 0; i > 0 && n - i <= 22 + 0xffff; i--) if (zu32(z + i) == 0x06054b50) { eocd = i; break; }
    if (eocd == n || eocd + 22 > n) { snprintf(why, wn, "the download isn't a zip file"); return 0; }
    unsigned count = zu16(z + eocd + 10);
    size_t at = zu32(z + eocd + 16);
    int text = 0;
    static u8 out[64 << 10];
    mkdir(dir, 0777);
    for (unsigned k = 0; k < count; k++) {
        if (at + 46 > n || zu32(z + at) != 0x02014b50) { snprintf(why, wn, "the zip is damaged"); return 0; }
        const unsigned method = zu16(z + at + 10), packed = zu32(z + at + 20), size = zu32(z + at + 24), nl = zu16(z + at + 28);
        const size_t local = zu32(z + at + 42), skip = 46 + nl + zu16(z + at + 30) + zu16(z + at + 32);
        char name[300];
        if (at + 46 + nl > n || nl == 0 || nl >= sizeof name) { snprintf(why, wn, "the zip is damaged"); return 0; }
        memcpy(name, z + at + 46, nl); name[nl] = 0;
        at += skip;
        if (name[nl - 1] == '/') continue;
        /* a path that leaves the pack's folder is refused, as language-packs.js packFiles does */
        const size_t cl = strlen(code);
        if (strncmp(name, code, cl) || name[cl] != '/' || !name[cl + 1] || strstr(name, "..") || strstr(name, "//") || strchr(name, '\\') || strchr(name, ':')) {
            snprintf(why, wn, "the pack has a file outside its folder (%s)", name); return 0;
        }
        if (local + 30 > n || zu32(z + local) != 0x04034b50) { snprintf(why, wn, "the zip is damaged"); return 0; }
        const size_t start = local + 30 + zu16(z + local + 26) + zu16(z + local + 28);
        if (start > n || packed > n - start || (method != 0 && method != 8)) { snprintf(why, wn, "the zip has an entry that can't be read"); return 0; }
        char path[900];
        snprintf(path, sizeof path, "%s/%s", dir, name + cl + 1);
        for (char* c = path + strlen(dir) + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(path, 0777); *c = '/'; }
        FILE* f = fopen(path, "wb");
        if (!f) { snprintf(why, wn, "can't write %s", path); return 0; }
        size_t done = 0; int ok = 1;
        if (method == 0) { ok = packed == size && fwrite(z + start, 1, packed, f) == packed; done = packed; }
        else {
            z_stream s; memset(&s, 0, sizeof s);
            ok = inflateInit2(&s, -15) == Z_OK;
            if (ok) {
                s.next_in = (Bytef*)(z + start); s.avail_in = packed;
                int r;
                do {
                    s.next_out = out; s.avail_out = sizeof out;
                    r = inflate(&s, Z_NO_FLUSH);
                    const size_t got = sizeof out - s.avail_out;
                    if (got && fwrite(out, 1, got, f) != got) ok = 0;
                    done += got;
                } while (ok && r == Z_OK);
                ok = ok && r == Z_STREAM_END;
                inflateEnd(&s);
            }
        }
        if (fclose(f)) ok = 0;
        if (!ok || done != size) { snprintf(why, wn, "the zip entry %s is damaged", name); return 0; }
        if (!strcmp(name + cl + 1, "text.txt")) text = 1;
    }
    if (!text) { snprintf(why, wn, "the pack has no text"); return 0; }
    return 1;
}

/* Downloads a pack (size and SHA-256 checked against the catalog), unpacks it into a hidden stage folder and renames that
 * into place, so a failed try never leaves a half pack that looks installed. */
static int lang_install(const LangPack* k, char* why, size_t wn)
{
    colo_online_net(1);
    size_t len = 0;
    u8* z = (u8*)colo_https_get(k->url, k->size, &len, why, wn);
    if (!z) return 0;
    Sha256Context c; sha256ContextCreate(&c); sha256ContextUpdate(&c, z, len);
    u8 h[32]; char hex[65];
    sha256ContextGetHash(&c, h);
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", h[i]);
    if (len != k->size || strcmp(hex, k->sha256)) { snprintf(why, wn, "the download was incomplete or changed: try again"); free(z); return 0; }
    char dir[600], stage[700], target[700], mark[800];
    snprintf(dir, sizeof dir, "%s/languages", DIR_);
    mkdir(dir, 0777);
    snprintf(stage, sizeof stage, "%s/.%s-new", dir, k->code);
    snprintf(target, sizeof target, "%s/%s", dir, k->code);
    remove_tree(stage);
    int ok = lang_unzip(z, len, k->code, stage, why, wn);
    free(z);
    if (ok) {   /* the marker the PC launcher reads to tell this download from another (language-packs.js installed) */
        snprintf(mark, sizeof mark, "%s/.release", stage);
        FILE* f = fopen(mark, "wb");
        ok = f != NULL;
        if (f) { fprintf(f, "{\"sha256\":\"%s\"}\n", k->sha256); ok = fclose(f) == 0; }
        if (!ok) snprintf(why, wn, "can't write to the SD card");
    }
    if (ok) {
        remove_tree(target);   /* (a broken folder of an earlier try) */
        if (rename(stage, target)) { ok = 0; snprintf(why, wn, "can't move the pack into place"); }
    }
    if (!ok) remove_tree(stage);
    return ok;
}

/* Runs a pending download one frame after its message was drawn (the download blocks the UI thread). */
static void lang_tick(void)
{
    if (lang_stage == 1) { lang_stage = 2; return; }   /* (the frame that says "Downloading" is shown first) */
    if (lang_stage != 2) return;
    lang_stage = 0;
    const LangPack* k = lang_want;
    char why[240];
    if (lang_install(k, why, sizeof why)) { colo_log("launcher: language pack %s downloaded\n", k->code); play(); }
    else { colo_log("launcher: language pack %s: %s\n", k->code, why); say("The %s language pack: %s", k->name, why); }
}

/* X or Play: checks what the start needs (language pack, generations file, the game's NRO), then result = 1 ends the
 * launcher and its caller starts the game; otherwise says why not. */
static void play(void)
{
    if (applet_mode || disc_problem) { say("%s", applet_mode ? "Not enough memory in the Album: start the Homebrew Menu by holding R while starting a game." : disc_problem); return; }
    char f[512];
    hc_flush(1);   /* a colour still being picked goes into hero-colors.txt first */
    if (language_folder(f, sizeof f) < 0) {
        const LangPack* k = lang_pack(row_value("language"));
        if (!k) { say("That language pack isn't on the SD card: put its folder in %s.", f); return; }
        lang_want = k; lang_stage = 1;
        say("Downloading the %s language pack (%.1f MB)...", k->name, k->size / 1048576.0);
        return;
    }
    if (pronouns_folder(f, sizeof f) < 0) { say("The dialogue for your pronouns isn't on the SD card: make it with switch-port/sd-extras.js on a PC from your disc."); return; }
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

/* ---------------------------------------------------------------- Online (the launcher's Online page, joining only)
 * The room server's open rooms, each with whether this game can join it (swonline.c colo_online_fit: the room server's
 * own checks, and what the Switch doesn't do yet); A on one, or a code typed in, starts the game in that room
 * (COLO_ONLINE_JOIN in launcher.env, host/swonline.c). */
static ColoRoom rooms[24];
static char rooms_why[160];
static int room_first;           /* the first room shown */

static int this_xd(void) { return !strcmp(ld->games[this_game()].id, "xd"); }

/* The system keyboard (swkbd applet): 1 when the player typed something. */
static int keyboard(const char* header, const char* sub, const char* guide, const char* initial, int max, char* out, size_t size)
{
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) { say("The keyboard couldn't open."); return 0; }
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetHeaderText(&kbd, header);
    if (sub) swkbdConfigSetSubText(&kbd, sub);
    swkbdConfigSetGuideText(&kbd, guide);
    if (initial) swkbdConfigSetInitialText(&kbd, initial);
    swkbdConfigSetStringLenMax(&kbd, (u32)max);
    out[0] = 0;
    const Result rc = swkbdShow(&kbd, out, size);
    swkbdClose(&kbd);
    return R_SUCCEEDED(rc) && out[0];
}

#include "storypage.h"   /* the Story editor page */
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
    if (!hc_preset_copy_text(t, sizeof t)) { say("%s has no colours of its own to copy.", colo_hero_colors[hero_color_hero].label); return; }
    if (!write_file(HC_PRESET_FILE, t)) { say("Couldn't write the preset. Check the SD card."); return; }
    say("Copied %s's colors to hero-colors-preset.txt. Paste takes them back in, here or in the other game.", colo_hero_colors[hero_color_hero].label);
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
    say("%d color%s set from the preset.%s", got, got == 1 ? "" : "s", away ? " A hero this game hasn't was left out." : "");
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
    say("%s · %s saved.", colo_hero_colors[hero_color_hero].label,
        colo_hero_colors[hero_color_hero].regions[hero_color_region].label);
}

/* a room's rules (teambuild.c), and its later battle rules' file for the game (online_packs) */

/* ---- Online: joining, watching and hosting rooms ---- */
static void room_rules_of(const ColoRoom* r, TbRules* rules)
{
    tb_rules_parse(r->rules_json[0] ? r->rules_json : "{}", rules);
    if (tp_packs_file(rules, online_packs, sizeof online_packs) != 1) online_packs[0] = 0;
    online_mech = online_packs[0] ? tp_mech_env(rules) : -1;
}

/* watching a room's battle (src/online.js Session watch): the game plays it as it goes, as a spectator */
static void watch_room(const ColoRoom* r)
{
    char why[200];
    ColoRoom c = *r;
    snprintf(c.status, sizeof c.status, "waiting");   /* (its battle having begun is what's watched) */
    const char* no = colo_online_fit(&c, this_xd(), why, sizeof why);
    if (no) { say("%s", no); return; }
    TbRules rules;
    room_rules_of(r, &rules);
    char f[320];
    if (tp_packs_file(&rules, f, sizeof f) < 0) { say("This room's battle rules need %s on the SD card: switch-port/sd-extras.js makes it on a PC.", strrchr(f, '/') + 1); return; }
    snprintf(watch_code, sizeof watch_code, "%.3s-%.3s", r->code, r->code + 3);
    colo_log("launcher: watching %s's room %s (%s, %s)\n", r->name, watch_code, r->build, r->version);
    play();
    if (result != 1) watch_code[0] = 0;
}

static void join(const ColoRoom* r)
{
    if (!strcmp(r->status, "playing")) { watch_room(r); return; }
    char why[200];
    const char* no = colo_online_fit(r, this_xd(), why, sizeof why);
    if (no) { say("%s", no); return; }
    TbRules rules;
    room_rules_of(r, &rules);
    if (tp_refuse(&rules, "join this room", r->cross)) return;
    snprintf(join_code, sizeof join_code, "%.3s-%.3s", r->code, r->code + 3);
    colo_log("launcher: joining %s's room %s (%s, %s)\n", r->name, join_code, r->build, r->version);
    play();
    if (result != 1) join_code[0] = 0;
}

/* a code typed in (any way: small letters, with or without the dash or spaces; it becomes KQ7M2D) */
static int code_typed(void)
{
    char in[32];
    if (!keyboard("A room's code", "The room code the host's launcher shows: six letters and digits, the dash is added for you",
                  "Room code, like KQ7M2D", NULL, 12, in, sizeof in)) return 0;
    char code[8];
    if (!colo_online_code(in, code)) { say("\"%s\" isn't a room code: one is six letters and digits, like KQ7-M2D.", in); return 0; }
    colo_log("launcher: room code %s typed as %.3s-%.3s\n", in, code, code + 3);
    snprintf(battle_code, sizeof battle_code, "%s", code);
    return 1;
}
/* the typed room, looked up first, so a wrong code is said here and not on the game's crash screen: joined or watched */
static void code_go(int watch)
{
    if (applet_mode || disc_problem) { play(); return; }   /* (play says why not) */
    if (!battle_code[0] && !code_typed()) return;
    char why[200];
    colo_online_net(1);
    ColoRoom r;
    if (!colo_online_room(battle_code, &r, why, sizeof why)) { say("Room %.3s-%.3s: %s.", battle_code, battle_code + 3, why); return; }
    if (watch) watch_room(&r); else join(&r);
}
static void join_code_typed(void) { if (code_typed()) code_go(0); }

/* hosting a battle room with the Battles tab's settings: the game opens it and waits in the stadium with its code
 * (src/main.js createRoom) */
static void host_battle(void)
{
    if (applet_mode || disc_problem) { play(); return; }   /* (play says why not) */
    TbRules rules;
    tp_room_rules(&rules);
    if (tp_refuse(&rules, "play these rules", -1)) return;   /* (-1: the room settings' Both games) */
    if (tp_packs_file(&rules, online_packs, sizeof online_packs) != 1) online_packs[0] = 0;
    online_mech = online_packs[0] ? tp_mech_env(&rules) : -1;
    colo_online_net(1);
    battle_hosting = 1;
    colo_log("launcher: hosting a battle room as %s\n", online_name);
    play();
    if (result != 1) battle_hosting = 0;
}

/* ---- the Co-op Story tab: joining a friend's story (src/together.js, src/coop-relay.js; host/swonline.c coop_join) */
static ColoCoopRoom coops[24];
static char coops_why[160];
static int coop_first;

static void coop_join_room(const ColoCoopRoom* r)
{
    char why[200];
    const char* no = colo_coop_fit(r, this_xd(), why, sizeof why);
    if (no) { say("%s", no); return; }
    snprintf(coop_code, sizeof coop_code, "%.3s-%.3s", r->code, r->code + 3);
    colo_log("launcher: joining %s's co-op story %s (%s, %s)\n", r->host, coop_code, r->build, r->version);
    play();
    if (result != 1) coop_code[0] = 0;
}

/* a co-op code typed in (any way, as the battle's): the room looked up first, so a wrong one is said here */
static void coop_code_typed(void)
{
    if (applet_mode || disc_problem) { play(); return; }   /* (play says why not) */
    char in[32], why[200];
    if (!keyboard(T_coop_join_title, "The co-op code your friend's game shows: six letters and digits, the dash is added for you",
                  "Co-op code, like KQ7M2D", NULL, 12, in, sizeof in)) return;
    char code[8];
    if (!colo_online_code(in, code)) { say("\"%s\" isn't a co-op code: one is six letters and digits, like KQ7-M2D.", in); return; }
    colo_log("launcher: co-op code %s typed as %.3s-%.3s\n", in, code, code + 3);
    colo_online_net(1);
    ColoCoopRoom r;
    if (!colo_coop_room(code, &r, why, sizeof why)) { say("Co-op %.3s-%.3s: %s.", code, code + 3, why); return; }
    coop_join_room(&r);
}

/* hosting this console's story: the game opens the room and shows its co-op code (src/together.js host) */
static void coop_host_story(void)
{
    if (applet_mode || disc_problem) { play(); return; }   /* (play says why not) */
    colo_online_net(1);
    coop_hosting = 1;
    colo_log("launcher: hosting the co-op story as %s%s\n", online_name, coop_listed ? ", in the public lobby" : "");
    play();
    if (result != 1) coop_hosting = 0;
}

static void fetch_coops(void)
{
    colo_online_net(1);
    ncoops = colo_coop_rooms(coops, 24, coops_why, sizeof coops_why);
    /* the ones this game can join first */
    char why[200];
    ColoCoopRoom tmp[24]; int k = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < ncoops; i++) if (!colo_coop_fit(&coops[i], this_xd(), why, sizeof why) == !pass) tmp[k++] = coops[i];
    if (ncoops > 0) memcpy(coops, tmp, sizeof(ColoCoopRoom) * (size_t)ncoops);
    coop_first = 0;
    colo_log("launcher: online: %d co-op rooms%s%s\n", ncoops < 0 ? 0 : ncoops, ncoops < 0 ? ": " : "", ncoops < 0 ? coops_why : "");
}

/* The player's online name: trimmed, at most 16 characters, kept in NAMEFILE. */
static void edit_name(void)
{
    char in[64];
    if (!keyboard("Your name in online battles", NULL, "Name", online_name, 16, in, sizeof in)) return;
    char* p = in;
    while (*p == ' ') p++;
    for (char* e = p + strlen(p); e > p && e[-1] == ' ';) *--e = 0;
    if (!*p) return;
    snprintf(online_name, sizeof online_name, "%s", p);
    char t[64];
    snprintf(t, sizeof t, "%s\n", online_name);
    if (!write_file(NAMEFILE, t)) colo_log("launcher: cannot write %s\n", NAMEFILE);
}

static void name_load(void)
{
    FILE* f = fopen(NAMEFILE, "r");
    if (!f) return;
    char t[64];
    if (fgets(t, sizeof t, f)) {
        t[strcspn(t, "\r\n")] = 0;
        if (t[0]) snprintf(online_name, sizeof online_name, "%s", t);
    }
    fclose(f);
}

/* Asks the room server (blocking, on the UI thread, after a frame has shown "Looking"). */
static void fetch_rooms(void)
{
    colo_online_net(1);
    nrooms = colo_online_rooms(rooms, 24, rooms_why, sizeof rooms_why);
    /* the ones this game can join first, then the rest, each as the server listed them */
    char why[200];
    ColoRoom tmp[24]; int k = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < nrooms; i++) if (!colo_online_fit(&rooms[i], this_xd(), why, sizeof why) == !pass) tmp[k++] = rooms[i];
    if (nrooms > 0) memcpy(rooms, tmp, sizeof(ColoRoom) * (size_t)nrooms);
    room_first = 0;
    colo_log("launcher: online: %d rooms%s%s\n", nrooms < 0 ? 0 : nrooms, nrooms < 0 ? ": " : "", nrooms < 0 ? rooms_why : "");
}

/* A room's one-line rules for its row: game, best of, then tb_describe. */
static void room_rules(const ColoRoom* r, char* out, size_t size)
{
    TbRules rules;
    char d[300];
    tb_rules_parse(r->rules_json[0] ? r->rules_json : "{}", &rules);
    tb_describe(&rules, d, sizeof d);
    snprintf(out, size, "%s · %s%s", r->cross ? "either game" : r->xd ? "Pokémon XD" : "Colosseum",
             r->best_of == 3 ? "best of 3 · " : r->best_of == 5 ? "best of 5 · " : "", d);
}

/* the Online page's two tabs, at the right of its title (src/index.html's online-mode tabs) */

/* ---- Online: page drawing ---- */
static void online_tabs(float right, float y)
{
    static const char* const name[3] = {"Co-op Story", T_online_mode_battles, T_online_mode_replays};
    tabs(I_OMODE, name, 3, online_mode, right, y, 160, 1, 10, 8);
}

static void online_head(float x, float w, float y, const char* sub)
{
    page_title(x, y, T_online_title, sub);
    online_tabs(x + w, y);
}
/* the name strip at the foot of both tabs */
static void name_strip(float x, float y, const char* note)
{
    char nm[64]; snprintf(nm, sizeof nm, "Name: %s", online_name);
    button(I_NAME, 0, x, y - 6, 260, 36, nm, 1);
    text(F_SMALL, x + 276, y + 2, C->muted, 255, LEFT, note);
}

/* The Co-op Story tab: the join card, the host card, then the public lobby. Sizes (cards 182 px, rows 66 px) follow the PC page. */
static void draw_online_coop(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    float x = sx + 40, w = sw - 80, y = sy + 26;
    online_head(x, w, y, T_online_subtitle);
    /* the two cards: join a friend's story, host yours */
    y += 82;
    const float cw = (w - 20) / 2, ch = 182;
    card(x, y, cw, ch);
    text(F_LABEL, x + 22, y + 16, C->text, 255, LEFT, T_coop_join_title);
    pill(x + cw - 20, y + 18, "Guest");
    text_wrap(F_SMALL, x + 22, y + 52, cw - 44, C->muted, 255, "Enter the 6-character code from your friend's screen. Your own saves stay untouched.", 1);
    field(I_COOPCODE, 0, x + 22, y + 92, cw - 44 - 140, 46, NULL, "KQ7-M2D");
    solid(I_COOPCODE, 1, x + cw - 22 - 126, y + 92, 126, 46, T_together_join);
    text(F_TINY, x + 22, y + 148, C->muted, 255, LEFT, "Matches your friend's game and version automatically, no port forwarding.");
    const float hx = x + cw + 20;
    card(hx, y, cw, ch);
    text(F_LABEL, hx + 22, y + 16, C->text, 255, LEFT, T_coop_host_title);
    text_wrap(F_SMALL, hx + 22, y + 52, cw - 44, C->muted, 255, "Share your save live with a friend. The game shows the co-op code to share once it starts.", 1);
    solid(I_COOPHOST, 0, hx + 22, y + 92, 200, 46, T_together_host);
    check(I_COOPLIST, 0, hx + 246, y + 102, T_together_listed_row, coop_listed);
    text(F_TINY, hx + 22, y + 148, C->muted, 255, LEFT, T_together_host_note);
    y += ch + 18;
    /* the lobby */
    group_title(x, y + 8, T_coop_lobby_title);
    button(I_COOPREFRESH, 0, x + w - 150, y, 150, 36, T_together_refresh, 1);
    y += 44;
    const float rh = 66, list_h = sy + sh - 52 - y;
    group_box(x, y, w, list_h);
    const char* empty = coops_fetch ? "Looking for co-op rooms..."
                      : ncoops == -1 ? coops_why
                      : ncoops <= 0 ? "No public co-op rooms are open right now. Host your story with \"Show in public lobby\" checked to list yours." : NULL;
    if (empty) {
        if (ncoops == -1 && !coops_fetch) {
            char t[220]; snprintf(t, sizeof t, "The room server couldn't be reached: %s.", coops_why);
            text_wrap(F_BODY, x + 24, y + 24, w - 48, 0xd06a3a, 255, t, 1);
        } else text(F_BODY, x + 24, y + 24, C->muted, 255, LEFT, empty);
    } else {
        const int fit_rows = list_fit(list_h, rh);
        if (focused_kind == I_COOPROOM) coop_first = list_first(coop_first, focused_arg, fit_rows, ncoops, 0);   /* the focused room kept in view */
        LIST_EACH(i, coop_first, fit_rows, ncoops) {
            const ColoCoopRoom* r = &coops[i];
            const float ry = list_row(I_COOPROOM, i, x, y, w, rh, i, coop_first, 0, 1);
            char why[200], line[200], head[120];
            const char* no = colo_coop_fit(r, this_xd(), why, sizeof why);
            snprintf(head, sizeof head, "%s's story", r->host);
            text(F_LABEL, x + 20, ry + 8, no ? C->muted : C->label, 255, LEFT, head);
            snprintf(line, sizeof line, "%.3s-%.3s", r->code, r->code + 3);
            text(F_SMALL, x + 30 + text_width(F_LABEL, head), ry + 12, C->muted, 255, LEFT, line);
            if (no) text(F_SMALL, x + 20, ry + 38, 0xd08a3a, 255, LEFT, no);
            else {
                snprintf(line, sizeof line, "%s · waiting for a player%s%s", !strcmp(r->game, "xd") ? "Pokémon XD" : "Pokémon Colosseum",
                         r->version[0] ? " · game " : "", r->version);
                text(F_SMALL, x + 20, ry + 38, C->muted, 255, LEFT, line);
            }
            const float bw = 150;
            if (!no) {
                solid(-1, 0, x + w - 20 - bw, ry + 12, bw, 42, "Join");
            } else text(F_SMALL, x + w - 20 - bw / 2, ry + 24, C->muted, 255, CENTER, !strcmp(r->status, "waiting") ? "Can't join" : "In game");
        }
        if (ncoops > fit_rows) {
            char more[64]; snprintf(more, sizeof more, "%d rooms · ↑↓ to see them all", ncoops);
            text(F_TINY, x + w, sy + sh - 34, C->muted, 255, RIGHT, more);
        }
    }
    name_strip(x, sy + sh - 36, this_xd() ? "Pokémon XD · both players need the very same build" : "Pokémon Colosseum · both players need the very same build");
    if (coops_fetch == 2) { fetch_coops(); coops_fetch = 0; }
    else if (coops_fetch == 1) coops_fetch = 2;   /* (this frame shows "Looking" first) */
}

/* ---- the Replays tab (src/index.html online-panel-replays, src/replays.js): the online battles this console played,
 * saved by the game (host/swonline.c rec_save), and any a PC saved that the player copied into the folder */
static ColoReplay replays[64];
static int nreplays, replays_fetch = 1, replay_first;

static void fetch_replays(void)
{
    nreplays = colo_replays_list(gpath("/replays"), this_xd(), replays, 64);
    replay_first = 0;
    colo_log("launcher: %d replays\n", nreplays);
}

static void replay_watch(int i)
{
    if (i < 0 || i >= nreplays) return;
    if (replays[i].why[0]) { say("%s", replays[i].why); return; }
    snprintf(replay_file, sizeof replay_file, "%s", replays[i].file);
    colo_log("launcher: watching the replay %s\n", replay_file);
    play();
    if (result != 1) replay_file[0] = 0;   /* (launcher.env is written as the launcher exits: env_save) */
}

static int replay_asked = -1;   /* the replay the question is about */

static void draw_online_replays(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    float x = sx + 40, w = sw - 80, y = sy + 26;
    online_head(x, w, y, "Watch your online battles again. The game plays them; left and right go a turn back or on.");
    if (replays_fetch) { fetch_replays(); replays_fetch = 0; }
    y += 82;
    group_title(x, y + 8, "Saved replays");
    char cnt[64]; snprintf(cnt, sizeof cnt, "%d replay%s", nreplays, nreplays == 1 ? "" : "s");
    text(F_SMALL, x + w, y + 4, C->muted, 255, RIGHT, cnt);
    y += 36;
    const float rh = 66, list_h = sy + sh - 52 - y;
    group_box(x, y, w, list_h);
    if (!nreplays) {
        text_wrap(F_BODY, x + 24, y + 24, w - 48, C->muted, 255,
                  "No replays yet. Each online battle is saved here as you play it: the last 50, and any you keep. "
                  "A replay someone sent you goes in the replays folder on the SD card.", 1);
    } else {
        const int fit_rows = list_fit(list_h, rh);
        if (focused_kind == I_REPLAY || focused_kind == I_RPKEEP || focused_kind == I_RPDEL)
            replay_first = list_first(replay_first, focused_arg, fit_rows, nreplays, 1);
        LIST_EACH(i, replay_first, fit_rows, nreplays) {
            const ColoReplay* r = &replays[i];
            const float ry = list_row(-1, i, x, y, w, rh, i, replay_first, 0, 1);
            char head[120], line[200];
            snprintf(head, sizeof head, "%s vs %s", r->players[0], r->players[1]);
            text(F_LABEL, x + 20, ry + 8, r->why[0] ? C->muted : C->label, 255, LEFT, head);
            if (r->kept) text(F_SMALL, x + 32 + text_width(F_LABEL, head), ry + 12, 0xe0a020, 255, LEFT, "★ Kept");
            if (r->why[0]) snprintf(line, sizeof line, "%s · %s", r->when, r->why);
            else snprintf(line, sizeof line, "%s · %d turn%s%s%s%s · %s", r->when, r->turns, r->turns == 1 ? "" : "s",
                          r->ended ? " · " : " · unfinished", r->ended ? (r->winner >= 0 ? r->players[r->winner] : "no winner") : "",
                          r->ended && r->winner >= 0 ? " won" : "", r->cross ? "either game" : r->xd ? "Pokémon XD" : "Pokémon Colosseum");
            text(F_SMALL, x + 20, ry + 38, r->why[0] ? 0xd08a3a : C->muted, 255, LEFT, line);
            const float bx = x + w - 20;
            button(I_RPDEL, i, bx - 110, ry + 12, 110, 42, "Delete", 1);
            button(I_RPKEEP, i, bx - 236, ry + 12, 116, 42, r->kept ? "Unkeep" : "Keep", 1);
            if (!r->why[0]) solid(I_REPLAY, i, bx - 382, ry + 12, 136, 42, "Watch");   /* (a button of its own: the focus reaches it) */
        }
    }
    text(F_SMALL, x, sy + sh - 34, C->muted, 255, LEFT, gpath("/replays"));
}

#include "teampage.h"   /* the Battles tab: parties, the team builder, the room settings */
#include "importds.h"   /* (the DS and 3DS saves' import) */
#include "pokepage.h"   /* the Pokémon page: the save's party and boxes */

static void draw_online(void)
{
    if (online_mode == 0) draw_online_coop();
    else if (online_mode == 2) draw_online_replays();
    else { draw_battles(); tp_draw_modal(); }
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
PAGE_NAME(online, T_nav_online)
PAGE_NAME(settings, ld->str->settings)
PAGE_NAME(customize, T_nav_customize)
PAGE_NAME(story, T_story_title)
PAGE_NAME(pokemon, "Pokémon")
PAGE_NAME(news, ld->str->changelog_title)

/* the hint line (bottom right) of each page that has its own: the buttons its page does something with */
static const char* hints_play(void) { return "A  Select     Y  Switch game     -  Join with a code     L / R  Pages     +  Exit"; }
static const char* hints_customize(void) { if (hero_motion_menu) return "A  Choose     B  Close"; return "A  Select / edit     Y  Pause     B  Back     L / R  Pages     +  Exit"; }
static const char* hints_pokedex(void) { return "↑↓  Pokémon     A  Model     ZL / ZR  Filters     R-stick  Turn     B  Back     L / R  Pages     +  Exit"; }
static const char* hints_jukebox(void) { return "↑↓  Songs / controls     A  Select / Play     -  Stop     Y  Loop     ZL / ZR  Tabs     L / R  Pages     +  Exit"; }
static const char* hints_online(void)
{
    return online_mode == 2 ? "A  Watch / Select     Y  Switch game     L / R  Pages     +  Exit"
                            : "A  Join / Select     Y  Switch game     -  Enter a code     L / R  Pages     +  Exit";
}
static const char* hints_pokemon(void) { return "←→↑↓  Pokémon     ZL / ZR  Box     B  Back     L / R  Pages     +  Exit"; }
static const char* hints_story(void) { return "←→  Change / columns     A  Select     -  Search     ZL / ZR  Views     B  Back     X  Play     L / R  Pages"; }
static const char* hints_news(void) { return "↑↓  Releases     ZL / ZR  Scroll     B  Back     L / R  Pages     +  Exit"; }
static const char* hints_settings(void)
{
    return set_search[0] ? "↑↓  Results     ←→  Change     -  Search again     B  Clear search     X  Play     L / R  Pages"
         : in_nav ? "↑↓  Sections     A / →  Open     -  Search     B  Back     X  Play     L / R  Pages     +  Exit"
         : "↑↓  Settings     ←→  Change     -  Search     B  Sections     X  Play     L / R  Pages     +  Exit";
}

/* arriving on a page (go(): also when it is the open one) and leaving it for another */
static void enter_settings(void) { in_nav = 1; man_enter(); files_scan(gm, choice); }   /* (files copied to the SD card since show up) */
static void enter_saves(void) { list_backups(); slots_list(); }
static void enter_online(void) { if (nrooms == -2) rooms_fetch = 1; if (ncoops == -2) coops_fetch = 1; }
static void leave_online(void) { tp_modal = 0; tp_save(); }
static void leave_pokemon(void) { tp_modal = 0; tp_virtual = 0; pk_leave(); }

/* A or a touch on a kind of item activate() doesn't know (the page's own: its header's functions) */
static void activate_online(int kind, int arg, int dir) { (void)tp_activate(kind, arg, dir); }   /* (the Battles tab) */
static void activate_pokemon(int kind, int arg, int dir)
{
    if (kind >= I_PK_SLOT && kind <= I_PK_TRADE) pk_activate(kind, arg, dir);
    else (void)tp_activate(kind, arg, dir);   /* (the editor over the page is the Battles tab's) */
}
static void activate_settings(int kind, int arg, int dir) { (void)dir; in_nav = 0; man_activate(kind, arg); }   /* (the Manage game section's buttons) */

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
    }
}
static void answer_online(void)
{
    if (asking_kind == I_TB_MENU) tp_answer();
    else if (asking_kind == I_RPDEL && replay_asked >= 0 && replay_asked < nreplays) {
        if (remove(replays[replay_asked].file)) say("The replay couldn't be deleted.");
        else say("Deleted.");
        replay_asked = -1;
        fetch_replays();
    }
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
static void focus_news(const Item* it) { if (it->kind == I_RELEASE && it->arg != release_sel) { release_sel = it->arg; detail_scroll = 0; } }
static void focus_jukebox(const Item* it) { if (it->kind == I_TRACK) jb_sel = it->arg; }
static void focus_pokedex(const Item* it) { if (it->kind == I_DEX) dx_sel = it->arg; }
static void focus_story(const Item* it) { se_focus_moved(it->kind, it->arg); }
static void focus_pokemon(const Item* it) { if (it->kind == I_PK_SLOT) pk_sel = it->arg; }

static const Page PAGES[NPAGES] = {
    [P_PLAY]      = {name_play,      draw_play,      NULL,             NULL,          NULL,           hints_play,      NULL,           NULL},
    [P_SAVES]     = {name_saves,     draw_saves,     NULL,             answer_saves,  NULL,           NULL,            enter_saves,    NULL},
    [P_POKEDEX]   = {name_pokedex,   draw_pokedex,   NULL,             NULL,          focus_pokedex,  hints_pokedex,   NULL,           NULL},
    [P_JUKEBOX]   = {name_jukebox,   draw_jukebox,   NULL,             NULL,          focus_jukebox,  hints_jukebox,   jb_open,        NULL},
    [P_ONLINE]    = {name_online,    draw_online,    activate_online,  answer_online, NULL,           hints_online,    enter_online,   leave_online},
    [P_SETTINGS]  = {name_settings,  draw_settings,  activate_settings, man_answer,    focus_settings, hints_settings,  enter_settings, NULL},
    [P_CUSTOMIZE] = {name_customize, draw_customize, NULL,             NULL,          NULL,           hints_customize, NULL,           NULL},
    [P_NEWS]      = {name_news,      draw_news,      NULL,             NULL,          focus_news,     hints_news,      NULL,           NULL},
    [P_STORY]     = {name_story,     draw_story,     se_activate,      se_answer,     focus_story,    hints_story,     NULL,           se_leave},
    [P_POKEMON]   = {name_pokemon,   draw_pokemon,   activate_pokemon, NULL,          focus_pokemon,  hints_pokemon,   pk_enter,       leave_pokemon},
};


/* ---- Input: activating items, touch, focus ---- */
/* Left / right / A on a settings row: refused when the Switch holds it or its dependency is off; a range clamps, a select wraps. */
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
    case I_WHATSNEW: go(P_NEWS); break;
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
    case I_SAVES_VIEW: saves_view = arg; focus[P_SAVES] = 0; if (!arg) slots_list(); break;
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
    case I_RELEASE: release_sel = arg; detail_scroll = 0; break;
    case I_YES: answer(1); break;
    case I_NO: answer(0); break;
    case I_GAME: switch_game(arg); break;
    case I_ROOM: if (arg < nrooms) join(&rooms[arg]); break;
    case I_REFRESH: rooms_fetch = 1; break;
    case I_CODE: if (arg) code_go(0); else code_typed(); break;
    case I_TB_WATCH: code_go(1); break;
    case I_OMODE: online_mode = arg; focus[P_ONLINE] = arg; if (arg == 2) replays_fetch = 1; break;
    case I_COOPCODE: coop_code_typed(); break;
    case I_COOPROOM: if (arg < ncoops) coop_join_room(&coops[arg]); break;
    case I_COOPREFRESH: coops_fetch = 1; break;
    case I_REPLAY: replay_watch(arg); break;
    case I_RPKEEP:
        if (arg < nreplays) {
            if (!colo_replay_set_kept(replays[arg].file, !replays[arg].kept)) say("The replay couldn't be changed.");
            else { const int keep = !replays[arg].kept; fetch_replays(); say(keep ? "Kept: it stays until you delete it." : "No longer kept: it goes once 50 newer ones are saved."); }
        }
        break;
    case I_RPDEL:
        if (arg < nreplays) { replay_asked = arg; asking = "Delete this replay? It can't be brought back."; asking_kind = I_RPDEL; }
        break;
    case I_COOPHOST: coop_host_story(); break;
    case I_HOST: host_battle(); break;
    case I_COOPLIST: coop_listed = !coop_listed; break;
    case I_NAME: edit_name(); break;
    case I_TRACK: jb_sel = arg; jb_pick(jb_at(arg)); break;
    case I_JBPLAY: jb_pick(jb_playing >= 0 ? jb_playing : jb_at(jb_sel)); break;
    case I_JBPREV: jb_step(-1); break;
    case I_JBNEXT: jb_step(1); break;
    case I_JBTAB: jb_tab_set(arg); break;
    case I_JBVIZ: jb_visual_on = !jb_visual_on; break;
    case I_DEX: dx_sel = arg; dx_model_want = dx[dx_view[arg]].national; dx_model_asked = 0; break;
    case I_DEXTAB: dx_filter_set(arg); break;
    case I_JBFAV: jb_fav_toggle(jb_playing >= 0 ? jb_playing : jb_at(jb_sel)); break;
    case I_JBSTOP: jb_stop(); break;
    case I_JBLOOP: jb_loop = !jb_loop; break;
    case I_HERO_COLOR_HERO: hero_color_select(hero_color_step(hero_color_hero, arg)); break;
    case I_HERO_COLOR_REGION: {
        int n = (int)colo_hero_colors[hero_color_hero].nregions;
        if (n > 0) hero_color_region = (hero_color_region + arg + n) % n;
        break;
    }
    case I_HERO_COLOR_ONLINE: {
        if (hero_color_online_number(hero_color_hero) < 0) break;
        const int previous = hero_online;
        hero_online = hero_color_hero;
        if (!hero_colors_save()) {
            hero_online = previous;
            say("Couldn't save the online hero. Check the SD card.");
        } else say("You battle online as %s.", colo_hero_colors[hero_online].label);
        break;
    }
    case I_HERO_COLOR_STORY: {
        const int row = hero_story_row(), option = hero_story_option(hero_color_hero);
        if (row < 0 || option < 0) { say("Story hero selection is unavailable."); break; }
        choice[row] = option;
        say("You play the story as %s.", colo_hero_colors[hero_color_hero].label);
        break;
    }
    case I_HERO_COLOR_STORY_CLEAR: {
        const int row = hero_story_row(), option = hero_story_option(-1);
        if (row < 0 || option < 0) { say("The save's own hero option is unavailable."); break; }
        choice[row] = option;
        say("Each save will use its own hero.");
        break;
    }
    case I_HERO_COLOR_EDIT: hero_color_edit(); break;
    case I_HC_COPY: hc_preset_copy(); break;
    case I_HC_PASTE: hc_preset_paste(); break;
    case I_HERO_COLOR_SLIDER: break;   /* moved with left/right or a touch */
    case I_HERO_ANIM: stage_pause(&hero_stage); break;
    case I_HERO_MOTION: hero_motion_step(arg); break;
    case I_HERO_MOTION_OPEN: {   /* the focus starts on the current motion: its place among the rows */
        hero_motion_menu = 1; focus[P_CUSTOMIZE] = 0;
        for (int k = 0; k < hero_motion; k++) focus[P_CUSTOMIZE] += hero_motion_has(k);
        break;
    }
    case I_HERO_MOTION_PICK:
        if (arg != hero_motion) { hero_motion = arg; hero_preview_base_hero = -1; }
        hero_motion_menu = 0;
        break;
    case I_DEX_MOTION: dx_motion_step(arg); break;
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
        else { hero_preview_invalidate(0); say("%s reset to its original colors.", colo_hero_colors[hero_color_hero].label); }
        break;
    }
    }
}

/* A touch released near where it began: the topmost item under it (items drawn last are checked first). The focus moves
 * there; sliders and select rows read where on the control the finger landed. With a question open only Yes / No count. */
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
        if (PAGES[page].focus_moved) PAGES[page].focus_moved(&items[j]);
    }
}

/* ---------------------------------------------------------------- the directions
 * The d-pad, or the left stick read as a position: a direction counts from 60% of the way out and lets go below
 * 35% (libnx's stick "buttons" flicker at their edge), only along the axis the stick is clearly pushed along.
 * Each repeats while held: after 420 ms, then every 140 ms. */
enum { D_NONE, D_UP, D_DOWN, D_LEFT, D_RIGHT };
static int stick_dir;
static int dir_stick;
static int dir_accel = 1;   /* how many steps a repeat of a held direction takes: more the longer it is held (colour sliders) */   /* the direction is the stick's: it moves the focus, and never changes a value (only the d-pad does) */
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
static int list_kind(int kind) { return kind == I_HERO_MOTION_PICK || kind == I_TRACK || kind == I_DEX || kind == I_ROW || kind == I_ROOM || kind == I_COOPROOM || kind == I_RELEASE
                                       || kind == I_SE_NAV || kind == I_SE_CARD || kind == I_SE_PICK || kind == I_SE_SHOPROW
                                       || kind == I_TB_PARTY || kind == I_TB_PICK || kind == I_TB_FILE; }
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
    if (page == P_POKEDEX && focused_kind == I_DEX && dx_vn > 0 &&   /* (the Pokémon go round, as the songs) */
        ((d == D_UP && dx_sel == 0) || (d == D_DOWN && dx_sel == dx_vn - 1))) {
        if (dir_repeat) return;
        const int to = d == D_UP ? dx_vn - 1 : 0, first = d == D_UP ? (dx_vn > dx_rows ? dx_vn - dx_rows : 0) : 0;
        focus[page] += (to - first) - (dx_sel - dx_first);
        dx_first = first; dx_sel = to;
        return;
    }
    if (page == P_SAVES && saves_view == 0 && (focused_kind == I_SLOT_USE || focused_kind == I_SLOT_DEL)) {   /* the saves go on past the rows shown */
        if (d == D_DOWN && focused_arg == sslot_first + SLOT_ROWS - 1 && focused_arg + 1 < nsslots) { sslot_first++; return; }
        if (d == D_UP && focused_arg == sslot_first && sslot_first > 0) { sslot_first--; return; }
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
    else if (!dir_stick && (focused_kind == I_ROW || focused_kind == I_PICK)) activate(focused_kind, focused_arg, d == D_LEFT ? -1 : 1);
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
/* Opens the window at the mode's size (1920x1080 docked, 1280x720 handheld), draws at a fixed 1280x720 logical size, bakes
 * the fonts and loads both games' art. 0: no screen (the caller starts the game with the saved choices). */
static int video_up(void)
{
    SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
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
    for (int i = 0; i < ld->ngames && i < 2; i++) art_load(i);   /* (both games: a game's NRO shows the other too) */
    bg_tex = art[this_game()].bg;
    mark_tex = image(ld->mark_rgba, ld->mark_w, ld->mark_h);
    game_split = this_game() == 1 ? 30.0f : 70.0f;
    game_split_from = game_split_to = game_split;
    game_transition_since = 0;
    colo_log("launcher: %s %s, %dx%d, %d settings in %d sections, %d releases\n", ld->str->brand, ld->str->launcher_version, ow, oh, ld->nrows, ld->ntabs, ld->nreleases);
    return 1;
}

/* Gives back everything video_up made, so the game can have the GPU and the memory. */
/* Every background thread the launcher has, stopped and joined: the one place to add a page's worker. Called once, before the
 * NRO ends (the game next, or back to the Homebrew Menu): the Homebrew loader reuses this process, and a thread still running
 * there (the Manage page's scan of cache/mesa takes minutes) is gone with its stack and code under it. The online relay and
 * the trade poll belong to the game process / the main thread and are not threads here. */
static void launcher_stop_workers(void)
{
    mn_stop();     /* (managepage.h: the disk scan / delete) */
    jb_close(0);   /* (the jukebox: its worker, the audio device; the game wants the audio) */
    colo_log("launcher: workers stopped\n");
}

static void video_down(void)
{
    for (int i = 0; i < NFONTS; i++) { if (fonts[i].tex) SDL_DestroyTexture(fonts[i].tex); fonts[i].tex = NULL; free(fonts[i].extra); fonts[i].extra = NULL; }
    art_free();   /* (bg_tex is one of art's) */
    if (mark_tex) SDL_DestroyTexture(mark_tex);
    bg_tex = mark_tex = NULL;
    dx_textures_free();
    dx_model_free();
    stage_free(&dx_stage);
    hero_preview_invalidate(1);
    stage_free(&hero_stage);
    dexmodel_shutdown();
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    ren = NULL; win = NULL;
    SDL_Quit();
}

int colo_switch_session;

/* The lines of launcher.env that are for one start: the room joined or hosted, the co-op, the replay. A game started on its own
 * (host/main.c switch_settings) leaves them out and plays the single player with the settings made so far. */
int colo_switch_session_key(const char* l)
{
    static const char* const keys[] = {"COLO_ONLINE_", "COLO_COOP_HOST=", "COLO_COOP_JOIN=", "COLO_COOP_LISTED=", "COLO_COOP_PACKS=", "COLO_REPLAY", "COLO_MECHANICS_FEATURES="};
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) if (!strncmp(l, keys[i], strlen(keys[i]))) return 1;
    return 0;
}

/* The launcher's whole run, called before the game starts (1: start the game, 0: exit to the Homebrew menu). Order: game
 * context and saved choices, test aids from settings.txt, then the loop below (input, draw, repeat), and last what the
 * start needs (story, parties, env file, backup, the next NRO). */
int colo_switch_launcher(void)
{
    games_init();
#ifndef ORRE_LAUNCHER
    /* A game's own NRO starts the game at once: the menu is the Orre Launcher's, which wrote this game's launcher.env (the
     * game reads it) and, when it started the game, launcher.go (taken away here: that start may play a room). */
    colo_switch_session = access(gpath("/launcher.go"), F_OK) == 0;
    remove(gpath("/launcher.go"));
    return 1;
#endif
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
    name_load();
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
    int switch_after_video = 0;
    char switch_to[32] = "";
    int shot_after = 30; char open_page[32] = "";
    int shot = 0;   /* test aid: COLO_LAUNCHER_SHOT=1 writes the Play page to launcher-shot.ppm and exits */   /* test aid: COLO_LAUNCHER_SWITCH=<game> chooses that game at once, as its tab */
    FILE* sf = fopen(gpath("/settings.txt"), "r");
    if (sf) {
        char l[256];
        while (fgets(l, sizeof l, sf)) {
            if (!strncmp(l, "COLO_LAUNCHER_AUTOPLAY=1", 24)) autoplay = 1;
            if (!strncmp(l, "COLO_LAUNCHER_SWITCH=", 21)) sscanf(l + 21, "%31s", switch_to);
            if (!strncmp(l, "COLO_LAUNCHER_SHOT=", 19)) { shot_after = atoi(l + 19); shot = shot_after > 0; if (shot_after == 1) shot_after = 30; }
            /* test aids: COLO_LAUNCHER_PAGE=<jukebox|online|saves|settings|news> opens that page; COLO_LAUNCHER_JUKEBOX=<n> plays the
             * nth song once the list is read (COLO_LAUNCHER_SHOT=<frames> then waits that many frames for the shot) */
            if (!strncmp(l, "COLO_LAUNCHER_PAGE=", 19)) sscanf(l + 19, "%31[^\r\n]", open_page);
            if (!strncmp(l, "COLO_LAUNCHER_JUKEBOX=", 22)) jb_autoplay = atoi(l + 22);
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
#ifdef ORRE_LAUNCHER
    /* A game that ended to be started again (a host's challenger, a set's next battle, co-op with the host's Pokemon:
     * host/swonline.c exit_to) left launcher.go: on the Switch its exit ends the whole process, so the player starts
     * this launcher again, and it starts that game at once with the launcher.env it has. */
    for (int i = 0; i < ngctx && result < 0; i++) {
        char go_file[320]; struct stat st;
        snprintf(go_file, sizeof go_file, "%s/launcher.go", gctx[i].dir);
        if (stat(go_file, &st)) continue;
        select_game(gctx[i].id);
        colo_log("launcher: %s asked to be started again\n", gm->name);
        resuming = 1; result = 1;
    }
#endif
    if (result >= 0) {}
    else if (autoplay) { colo_log("launcher: COLO_LAUNCHER_AUTOPLAY: Play\n"); result = 1; }
    else if (!video_up()) { video_down(); result = 1; }   /* no screen: the game as before, with the choices saved last time */
    else {
        if (switch_after_video) for (int i = 0; i < ld->ngames; i++)
            if (!strcmp(ld->games[i].id, switch_to)) switch_game(i);
        u64 held_since = 0, last_repeat = 0, zheld_since = 0, zlast = 0, last_z = 0;
        int last_dir = D_NONE;
        int touching = 0; float tx0 = 0, ty0 = 0, tx = 0, ty = 0;
        for (int p = 0; p < NPAGES && open_page[0]; p++) if (!strcasecmp(open_page, page_name(p))) { colo_log("launcher: COLO_LAUNCHER_PAGE: %s\n", open_page); go(p); }
        {   /* how the last online room went (host/swonline.c room_done), on the Battles tab */
            FILE* f = fopen(gpath("/online-result.txt"), "r");
            char t[200] = "";
            if (f) { if (!fgets(t, sizeof t, f)) t[0] = 0; fclose(f); remove(gpath("/online-result.txt")); }
            t[strcspn(t, "\r\n")] = 0;
            if (t[0]) { go(P_ONLINE); online_mode = 1; focus[P_ONLINE] = 1; say("%s", t); colo_log("launcher: online: %s\n", t); }
        }
        draw(); resolve_focus();
        while (result < 0) {
            if (disc_notice_due) {   /* (a disc that isn't the original: told once for each disc file, as the PC's message) */
                say("Your disc isn't the original (it looks modified). Later generations' features may crash with it.");
                disc_notice_told();
            }
            if (!appletMainLoop()) { result = 0; break; }
            /* docked or handheld: the screen made again at the mode's resolution */
            if (colo_horizon_docked() != video_docked) {
                colo_log("launcher: %s now\n", video_docked ? "handheld" : "docked");
                video_down();
                if (!video_up()) { video_down(); result = 1; break; }
            }
            /* One loop turn: directions with hold-repeat (and ZL / ZR repeat), then ONE button action per turn, in this priority
             * order (a question first, then page changes, then page-specific buttons, then A on the focused item, then a direction
             * step), then the right stick and touch, then draw. */
            padUpdate(&pad);
            u64 down = padGetButtonsDown(&pad), held = padGetButtons(&pad), now = armGetSystemTick();
            int d = read_dir(&pad), step = D_NONE;
            /* the songs' list goes faster the longer it is held: every 140 ms, from 1.5 s every 60, from 3 s every 25 */
            const u64 held_ns = armTicksToNs(now - held_since);
            const u64 every = (page == P_JUKEBOX && focused_kind == I_TRACK) || (page == P_POKEDEX && focused_kind == I_DEX)
                || (page == P_STORY && (list_kind(focused_kind) || focused_kind == I_SE_FIELD))
                ? (held_ns > 3000000000ull ? 25000000ull : held_ns > 1500000000ull ? 60000000ull : 140000000ull) : 140000000ull;
            /* a colour slider: slow at first, then quicker the longer it is held (every 90 ms, from 1.5 s every 40 and 3 steps at a time, from 3 s every 25 and 8) */
            const int on_slider = page == P_CUSTOMIZE && focused_kind == I_HERO_COLOR_SLIDER;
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

            if (asking) {
                if (down & HidNpadButton_A) answer(1);
                else if (down & HidNpadButton_B) answer(0);
            } else if (page == P_CUSTOMIZE && hero_motion_menu && (down & HidNpadButton_B)) hero_motion_menu = 0;   /* (the Motion menu: A picks, B closes) */
            else if (page == P_CUSTOMIZE && hero_motion_menu && (down & (HidNpadButton_L | HidNpadButton_R))) {}
            else if (down & HidNpadButton_L) go(page_adjacent(page, -1));
            else if (down & HidNpadButton_R) go(page_adjacent(page, 1));
            else if (down & HidNpadButton_Plus) result = 0;
            else if (tp_here() && tp_modal && (down & HidNpadButton_B)) tp_back();
            else if (tp_here() && tp_modal && (down & HidNpadButton_Minus)) tp_minus();
            else if (tp_here() && tp_modal && (down & (HidNpadButton_X | HidNpadButton_Y | HidNpadButton_L | HidNpadButton_R))) {}
            else if (down & HidNpadButton_X) play();
            else if (page == P_ONLINE && online_mode == 0 && (down & HidNpadButton_Minus)) coop_code_typed();
            else if (page == P_ONLINE && online_mode == 2 && (down & HidNpadButton_Minus)) {}
            else if ((page == P_PLAY || page == P_ONLINE) && (down & HidNpadButton_Minus)) join_code_typed();
            else if (page == P_JUKEBOX && (down & HidNpadButton_Minus)) jb_stop();
            else if (page == P_JUKEBOX && (down & HidNpadButton_Y)) jb_loop = !jb_loop;
            else if (page == P_JUKEBOX && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {
                const int was = jb_tab;
                jb_tab_set((jb_tab + (down & HidNpadButton_ZR ? 1 : 2)) % 3);
                if (jb_tab != was) focus[P_JUKEBOX] = 4;   /* the list's first row (after the tabs and Visualizer toggle) */
            }
            else if (page == P_POKEDEX && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {
                const int was = dx_filter;
                dx_filter_set((dx_filter + (down & HidNpadButton_ZR ? 1 : 3)) % 4);
                if (dx_filter != was) focus[P_POKEDEX] = 4;   /* the list's first row (after the four filters) */
            }
            else if (page == P_POKEMON && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) pk_box_step(down & HidNpadButton_ZR ? 1 : -1);
            else if (page == P_POKEMON && !tp_modal && (down & HidNpadButton_B) && pk_trade_back()) {}
            else if (page == P_CUSTOMIZE && (down & HidNpadButton_Y)) stage_pause(&hero_stage);
            else if (page == P_STORY && (down & HidNpadButton_B) && se_back()) {}
            else if (page == P_STORY && (down & HidNpadButton_Minus)) se_search();
            else if (page == P_STORY && !se_modal && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) se_set_view(se_view_step(down & HidNpadButton_ZR ? 1 : -1));
            else if ((page == P_PLAY || page == P_ONLINE) && (down & HidNpadButton_Y)) { switch_game((this_game() + 1) % ld->ngames); if (page == P_ONLINE) rooms_fetch = coops_fetch = replays_fetch = 1; }
            else if (page == P_SETTINGS && (down & HidNpadButton_Minus)) search_edit();
            else if (down & HidNpadButton_B) { if (page == P_SETTINGS && set_search[0]) search_set(""); else if (page == P_SETTINGS && !in_nav) in_nav = 1; else if (page != P_PLAY) go(P_PLAY); }
            else if (page == P_SETTINGS && set_search[0] && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {}
            else if (page == P_SETTINGS && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {
                subtab = (subtab + (down & HidNpadButton_ZR ? 1 : nsections() - 1)) % nsections();
                settings_scroll = 0; focus[P_SETTINGS] = 0;
            } else if (page == P_NEWS && (down & (HidNpadButton_ZL | HidNpadButton_ZR))) {
                detail_scroll = fmaxf(0, detail_scroll + (down & HidNpadButton_ZR ? 60 : -60));
            } else if (down & HidNpadButton_A) {
                if (page == P_SETTINGS && in_nav) { in_nav = 0; focus[P_SETTINGS] = 0; }
                else if (focused_kind >= 0) activate(focused_kind, focused_arg, 1);
            } else if (step) direction(step);

            if (page == P_POKEDEX || page == P_CUSTOMIZE) {
                const HidAnalogStickState rs = padGetStickPos(&pad, 1);
                const float rx = rs.x / (float)JOYSTICK_MAX, ry = rs.y / (float)JOYSTICK_MAX;
                stage_stick(page == P_POKEDEX ? &dx_stage : &hero_stage, rx, ry, !!(down & HidNpadButton_StickR));
            }
            /* Touch: a drag scrolls a list or turns a model, a short press-and-release is a tap (under 24 px of movement); tx0 is set
             * to -1000 once a drag has taken over so the release isn't a tap. */
            HidTouchScreenState ts = {0};
            if (hidGetTouchScreenStates(&ts, 1) && ts.count > 0) {
                tx = ts.touches[0].x; ty = ts.touches[0].y;   /* (1280x720, as the layout) */
                if (!touching) { touching = 1; tx0 = tx; ty0 = ty; }
                else if (page == P_SETTINGS && tx > 280 && fabsf(ty - ty0) > 24) { settings_scroll = fmaxf(0, settings_scroll - (ty - ty0)); ty0 = ty; tx0 = -1000; }
                else if (page == P_NEWS && tx > 300 && fabsf(ty - ty0) > 24) { detail_scroll = fmaxf(0, detail_scroll - (ty - ty0)); ty0 = ty; tx0 = -1000; }
                else if (page == P_POKEDEX && stage_touch(&dx_stage, tx0, ty0, tx, ty)) { tx0 = -1000; }
                else if (page == P_CUSTOMIZE && (hc_touch(tx0, ty0, tx, ty) || stage_touch(&hero_stage, tx0, ty0, tx, ty))) { tx0 = -1000; }
            } else if (touching) {
                touching = 0;
                if (fabsf(tx - tx0) < 24 && fabsf(ty - ty0) < 24) tap(tx, ty);
            }
            if (result < 0) { draw(); resolve_focus(); }
            if (shot && result < 0 && ++shot > shot_after) {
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

    se_flush();           /* (the Story editor's versions: story_for_play compiled the one played) */
    tp_save();            /* (the parties and room settings) */
    colo_online_net(0);   /* (the game opens its own, to join a room) */
    launcher_stop_workers();
    choices_save();
    if (result == 1 && !resuming) {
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
    story_close();
    free(choice); choice = NULL;
    colo_log("launcher: %s\n", result == 1 ? "play" : switching >= 0 ? "exit, for the other game" : "exit");
#ifndef ORRE_LAUNCHER
    if (result != 1) colo_horizon_release();   /* (no game ran: the next NRO needs its memory) */
#endif
    return result == 1;
}

#endif
