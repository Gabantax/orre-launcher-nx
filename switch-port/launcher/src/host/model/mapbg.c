/* The menus' live background (mapbg.h).
 *
 * What it costs, and why it is drawn as it is: a place is a few hundred meshes (the Outskirt Stand ~160, the HQ Lab ~330),
 * each one GL draw. dexhsd.c makes it as any model (DEXHSD_MAP: no motion, shared texels once), one model per model set of
 * the map's scene; dexmodel.c moves a still model's vertices once and shares the GL programs of equal shaders (276
 * materials, 17 programs), so a frame is only the draws. They go into a texture 1.5 times the screen's size (scaled
 * down: smoothed edges), textures mipmapped with trilinear and anisotropic filtering; the menus get a light veil for their
 * text. "still" draws it once (and again only while the camera moves between title and menus) and pans the picture.
 *
 * What the title keeps in <game folder>/cache/ (bake.h files, each game in its own folder):
 * - pokedex.bin: the Pokédex's index (species to National number, heights). One file, kept.
 * - title-hero.bin: the last hero made (mapbg_hero). One file, overwritten.
 * - title-models.bin: the game's own title cast (titlemodels.c). One file, kept.
 * - packs-index.bin: the generations file's Pokémon, heights and model places (dexpacks_species), keyed by that file's
 *   name, size and time: indexing it again costs 951 reads (25 MB) on the SD card. One file, overwritten when the file changes.
 * - title/<national>.bin: a party Pokémon's model (and the stand-in's, Ditto), made from the disc. After each new cast of a
 *   save's party (on the cast's thread, once its models are all made and written) every title/<n>.bin of this disc that
 *   is not in that cast is removed (title_cache_clean), so the folder holds the shown party only, not every Pokémon ever
 *   carried. Not when the save has no party or can't be read just then (a save being written must not empty it).
 * - pokemon/<national>.bin: launcher/export's models (orre-export.sh ALL_POKEMON=1, all 386, put on the SD card on
 *   purpose) and those an older launcher made for the title. Read before making a model, never written or removed here.
 *   (Which of them an older title made can't be told apart: they stay.) */
#include "mapbg.h"
#include "colo.h"
#include "dexhsd.h"
#include "dexmodel.h"
#include "disc.h"
#include "titlemodels.h"
#include "dexdisc.h"
#include "teambuild.h"
#include "bake.h"
#include "dexpacks.h"
#include <dirent.h>
#include <sys/stat.h>
#ifdef __SWITCH__
#include <switch.h>
#endif
#include <math.h>
#include <stdint.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* where the camera stands: it looks at (tx, ty, tz) from `dist` away on the ground, `high` above it, from angle `turn`
 * (radians about the up axis, 0 along +x). The title's ty is above the ground at (tx, tz), and its high may be below 0
 * (a low camera looking up, as the title screens from Black and White on). */
typedef struct { float tx, ty, tz, dist, high, turn, sway, rise; } Shot;   /* sway: how far it swings round and back, slowly (radians; - moves the camera to the player's right), rising by `rise` at the far end */
/* one of the title's cast: titlemodels.c's actor, its feet `right` and `ahead` of the title's (tx, tz) as its camera
 * sees it (before its sway), on the map's ground (`lift` above it: a hovering one, which bobs), so tall, turned from
 * facing that camera by `face` (radians, + to its left) */
typedef struct { int actor; float right, ahead, tall, lift, face; } Star;
typedef struct {
    const char* file; uint32_t id;      /* the map's model (type 1) in its archive */
    Shot menu, title;
    Star star[3]; int nstars;
    int hero;                           /* which titlemodels.c actor is the hero (stands with a save's party) */
    float hero_right;                   /* where the hero stands with a party */
} Place;
static const Place PLACES[2] = {
    {"S1_out.fsys", 0x00e20200,                                  /* the Outskirt Stand: the locomotive diner, its ramp, the desert */
     {-18, 8, -28, 150, 75, 1.72f, -0.1f}, {22, 14, 30, 46, -7, 2.2f, -0.22f, 0},   /* (the menus look down from the upper right on the diner's front; the title swings right and up round the cast, the diner behind them: always on its front side) */
     {{0, -5, 0, 18, 0, 0.25f}, {1, -13, -3, 8.5f, 0, -1.3f}, {2, 3.5f, -3.5f, 9, 0, 0.8f}}, 3,   /* Wes a little left, Umbreon and Espeon close at his sides */
     0, 3},   /* (right of the ramp, on the open sand) */
    {"M5_out.fsys", 0x153b0200,                                  /* the Pokémon HQ Lab and its grounds */
     {13, 8, -9, 165, 80, 3.0f, 0.13f}, {20.0f, 13, 20.0f, 42, -5, 2.9f, 0.03f, 0},
     {{1, -9, 0, 18, 0, 0.45f}, {0, 126, 170, 84, 0, -0.75f}}, 2,   /* Michael in front to the left, Shadow Lugia hovering big behind, the lab beside it */
     1, -3},
};
enum { MAX_SETS = 32 };
#define SLICE_MS 4.0   /* a frame's share of the mesh buffers made (dexmodel_upload): the screen keeps moving while a place comes */
double mapbg_slice_ms = SLICE_MS;   /* (the PC test makes it tiny: one mesh a frame) */
/* (the shown title still black, waiting for its reveal: nothing moves to keep smooth, so its buffers are made at once) */
static double slice_ms(void);
#define SUPER 1.5f   /* the title's shot: the place at 1.5 times the screen's size, scaled down (edges smoothed: GLES2 has no multisampled target) */
#define SUPER_MENU 1.0f   /* the menus' view: 1.5 took 11-12 ms of the 16.7 on the console (8-9 of it the flush), so lower there */

enum { BG_OFF, BG_LIVE, BG_STILL };
enum { S_IDLE, S_READING, S_UPLOAD, S_UP, S_FAILED };
typedef struct {
    int state, xd, mode;
    char iso[512], dir[320];
    /* the reader's */
    pthread_t thread; int thread_on, quit, done;
    unsigned char* payload[MAX_SETS]; size_t size[MAX_SETS]; int nsets;
    char why[160];
    /* the drawing's */
    DexModel* model[MAX_SETS]; int nmodels, next;
    float cground;   /* the ground under the title's (tx, tz) */
    SDL_Texture* tex, * fg;   /* the place and the cast (SUPER times the screen) */
    int tw, th, fw, fh, still_made;
    long drawn30;   /* (the 30 Hz step last drawn behind a page: mapbg_draw; -1 none) */
    double since, last;
    int revealed; double up_at;   /* (the fade-in waits for the Pokémon, so none pops up in it) */
    double shown;   /* when it was revealed: its fade-in (its clock, `since`, runs from when it was up: moving when first seen) */
    int warm;       /* frames drawn off the screen since it was revealed (mapbg_prepare) */
    int seen;       /* drawn on the screen once: a place made off the screen starts its clock then, half a second in */
    float title, title_to;   /* 1 the title shot, 0 the menus' (eased between) */
    int want_title;
    double cost; int costs;  /* the place's draw (the main thread's ms), summed over `costs` frames, for the log */
} Scene;
/* Two scenes, one a game's: the shown one and the other game's, kept (mapbg_park) or made beside it (mapbg_prepare). `bg`
 * and `cast` name the shown one's on the main thread, and on a reader's thread the one it was started for. */
static Scene scene_[2] = {{.mode = -1, .drawn30 = -1}, {.mode = -1, .drawn30 = -1}};
static int shown_slot;
static __thread int thread_slot = -1;   /* (a reader's: its scene) */
#define SLOT (thread_slot >= 0 ? thread_slot : shown_slot)
#define bg (scene_[SLOT])

/* ---- the title's cast: the hero with the save's party (or the place's own Pokémon), made on a thread of its own and
 * swapped in whole when it is ready (made again when the save changes) */
enum { CAST_MAX = 7 };
typedef struct { DexModel* m; float lo[3], hi[3], rlo[3], rhi[3], right, ahead, tall, lift, face, x, z, ground, metres; int what; } Member;   /* what: as Cast's */
typedef struct {
    Member now[CAST_MAX]; int n;                     /* drawn */
    Member next[CAST_MAX]; int nnext, loading;       /* being uploaded (one a frame) */
    pthread_t thread; int on, done, quit;
    char save[460]; long long stamp; int checked;   /* the save it shows, its size and time */
    int forced[TB_PARTY], nforced;                  /* (the PC test's party: national numbers; -1 none) */
    unsigned char* payload[CAST_MAX]; size_t size[CAST_MAX]; int what[CAST_MAX], np, party; float metres[CAST_MAX];   /* what: -1 the hero, else a star's index or a national number */
    int now_party;                                   /* (the shown cast's party) */
    int kept[CAST_MAX];                              /* the shown cast's models taken over by the one being uploaded */
    /* the hero (mapbg_hero): wanted, the one the last job was started with (the job's own copy), and what it made */
    MapbgHeroMaker hero_mk, job_mk;
    size_t hero_n, job_n;
    unsigned char hero_spec[MAPBG_HERO_SPEC], job_spec[MAPBG_HERO_SPEC];
    unsigned long long hero_key, key_now;            /* the job's hero (0: the game's own), the shown cast's */
    unsigned char* hero_alt; size_t alt_size;        /* the game's own hero, for when the one made doesn't load */
    /* a later generation's Pokémon (what PACK_WHAT + its species): its model from the generations file; the stand-in's
     * model (malloc'd, copied for each use) for one whose model can't be made or doesn't load */
    char job_gens[300];                              /* (the job's copy of mapbg_generations') */
    unsigned char* stand; size_t stand_size; int stand_what;
} Cast;
static Cast cast_[2] = {{.nforced = -1}, {.nforced = -1}};
#define cast (cast_[SLOT])

static int offscreen;   /* mapbg_prepare's draw: into the place's own picture only */
/* why: the console's title had 71-248 ms and one 1002 ms frame inside mapbg_draw (run X1, launcher.c's "a slow frame"),
 * and its one "place" step could not say whether the warm-up, the cast or the render took it. The caller's step clock
 * (mapbg_step_hook) gets the parts by name; none set (the tests): nothing. Log only. */
static void (*step_hook)(const char*);
void mapbg_step_hook(void (*f)(const char*)) { step_hook = f; }
static void part_step(const char* what) { if (step_hook) step_hook(what); }
static int quitting(void) { return __atomic_load_n(&bg.quit, __ATOMIC_ACQUIRE); }
static int showing_black, hold_reveal;   /* the shown scene still black (both are then made at full speed), and held for the other's */
static double slice_ms(void) { return showing_black ? 1e6 : mapbg_slice_ms; }
void mapbg_hold(int on) { hold_reveal = on; }

static float pull_[2][2] = {{1, 1}, {1, 1}};   /* how much further off the title stands for a big party: wanted, shown */
#define title_pull (pull_[SLOT][0])
#define title_pulled (pull_[SLOT][1])

/* ---- the reader (its own thread): the map's model sets as dexmodel payloads, and the title's Pokémon */

/* What is kept in <game folder>/cache/ (bake.h; launcher/export makes the same files on a PC). Raise a version when what
 * it holds changes: BAKE_MODELS_V for dexhsd.c's payload. The place itself is not kept: made from the disc in 200-370 ms
 * on the console (beside the drawing), it would be 19-25 MB of RGBA to read back from the SD card instead. */
#define BAKE_MODELS_V 1
#define POKEDEX_FILE "pokedex.bin"   /* species to National numbers, and each one's height */
#define POKEDEX_V 1
#define POKEMON_V (BAKE_MODELS_V * 100 + 1)   /* cache/pokemon/<national>.bin: dexdisc_model's payload */
enum { DEX_IDS = 2048 };

static int mapbg_make_place(int xd, const char* iso, BakeSet* out, const int* quit, char* why, size_t ws)
{
    memset(out, 0, sizeof *out);
    const Place* pl = &PLACES[xd != 0];
    Disc d;
    unsigned char* pkx = NULL; size_t n = 0;
    if (!disc_open(&d, iso, why, ws)) return 0;
    {
        Fsys a;
        if (fsys_open(&d, &a, pl->file)) {
            const FEntry* e = fsys_id(&a, pl->id);
            uint32_t got = 0;
            uint8_t* dat = e ? fsys_data(&d, &a, e, &got) : NULL;
            if (dat && (pkx = calloc(1, 0x40 + (size_t)got))) {   /* (as dexdisc_model_pkx wraps a bare .dat) */
                pkx[0] = (unsigned char)(got >> 24); pkx[1] = (unsigned char)(got >> 16); pkx[2] = (unsigned char)(got >> 8); pkx[3] = (unsigned char)got;
                memcpy(pkx + 0x40, dat, got);
                n = 0x40 + (size_t)got;
            }
            free(dat);
        }
        fsys_close(&a);
    }
    disc_close(&d);
    if (!pkx) { snprintf(why, ws, "%s isn't on this disc", pl->file); return 0; }
    const int was_clip = dexhsd_force_clip, was_set = dexhsd_scene_set;
    dexhsd_force_clip = DEXHSD_MAP;
    int sets = 1;
    for (int s = 0; s < sets && s < MAX_SETS && !(quit && __atomic_load_n(quit, __ATOMIC_ACQUIRE)); s++) {
        char w[160] = "";
        dexhsd_scene_set = s;
        dexhsd_map_motion = xd && s == 6 ? 0 : -1;   /* (the lab's part with the great Poke Ball: its own animation) */
        unsigned char* p = dexhsd_payload(pkx, n, &out->size[out->n], w, sizeof w);
        if (dexhsd_scene_sets > sets) sets = dexhsd_scene_sets;
        if (p) out->data[out->n++] = p;
        else colo_log("mapbg: part %d left out: %s\n", s, w);
    }
    dexhsd_force_clip = was_clip; dexhsd_scene_set = was_set; dexhsd_map_motion = -1;
    free(pkx);
    if (quit && __atomic_load_n(quit, __ATOMIC_ACQUIRE)) { bake_free(out); snprintf(why, ws, "stopped"); return 0; }
    if (!out->n) { snprintf(why, ws, "the place has nothing to draw"); return 0; }
    return 1;
}

/* what the background keeps of the disc, into dir's cache (launcher/export on a PC): the title's own cast (titlemodels.c), the Pokédex's index and every Pokémon's model of 1 to `last`. What is there already for this
 * disc is kept. Returns how many files are now there for it; why: the first that failed. */
int mapbg_export(int xd, const char* iso, const char* dir, int last, char* why, size_t ws)
{
    xd = xd != 0;
    why[0] = 0;
    const uint64_t disc = bake_disc_key(iso);
    if (!disc) { snprintf(why, ws, "can't read %s", iso); return 0; }
    int files = 0;
    BakeSet set;
    TitleSet ts;
    char w[160];
    if (titlemodels_load(xd, iso, dir, &ts, NULL, w, sizeof w)) files++;
    else if (!why[0]) snprintf(why, ws, "the title's models: %s", w);
    titlemodels_free(&ts);
    DexDisc* dx = NULL;
    if (mapbg_pokedex_index(iso, dir, disc, &dx, &set, w, sizeof w)) files++;
    else if (!why[0]) snprintf(why, ws, "the Pokédex: %s", w);
    bake_free(&set);
    for (int n = 1; n <= last; n++) {
        size_t size = 0;
        unsigned char* p = mapbg_pokemon_model(iso, dir, disc, &dx, n, &size, w, sizeof w);
        if (p) files++;
        else colo_log("export: #%d: %s\n", n, w);
        free(p);
    }
    if (dx) dexdisc_close(dx);
    return files;
}

static void* reader(void* arg)
{
    thread_slot = (int)(intptr_t)arg;
#ifdef __SWITCH__
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1u << 1);   /* (beside the launcher, below it: as titlestage.h's reader) */
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x30);
#endif
    const Uint64 from = SDL_GetTicks64();
    const Place* pl = &PLACES[bg.xd];
    BakeSet set;
    if (!mapbg_make_place(bg.xd, bg.iso, &set, &bg.quit, bg.why, sizeof bg.why)) goto out;
    size_t bytes = 0;
    for (int i = 0; i < set.n; i++) bytes += set.size[i];
    colo_log("mapbg: %s made in %d ms (%d parts, %.1f MB: kept in RAM, and as textures and buffers on the GPU)\n", pl->file, (int)(SDL_GetTicks64() - from), set.n, bytes / 1048576.0);
    for (int i = 0; i < set.n; i++) { bg.payload[i] = set.data[i]; bg.size[i] = set.size[i]; }
    bg.nsets = set.n;
out:
    __atomic_store_n(&bg.done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static void drop_payloads(void)
{
    for (int i = 0; i < bg.nsets; i++) free(bg.payload[i]);
    memset(bg.payload, 0, sizeof bg.payload);
    bg.nsets = 0;
}

static int cast_quitting(void) { return __atomic_load_n(&cast.quit, __ATOMIC_ACQUIRE); }
/* the save's party (eggs and empty slots left out): a disc Pokémon as its national number, one of a later generation (not
 * on the disc: the generations file's, sd-extras.js) as minus its species (Colosseum's numbers, as tb_save_read gives
 * both games', and as the generations files have them); how many. *hero: the hero it is stamped with (tb_hero_stamp),
 * -1 when there is no save */
static int party_of(const char* save, int xd, const int32_t* national_of, int* out, int* hero)
{
    TbSave sv;
    char why[160];
    int n = 0;
    memset(&sv, 0, sizeof sv);
    *hero = -1;
    if (tb_save_read(save, xd, &sv, why, sizeof why) == 1) {
        *hero = sv.hero;
        for (int i = 0; i < TB_PARTY; i++) {
            const TbMon* m = &sv.party[i];
            if (!m->species || m->egg) continue;
            const int own = tb_species_in_game(xd, m->species);   /* (the disc's index has the game's own numbers: XD's are two on from 413) */
            const int national = own > 0 && own < DEX_IDS ? national_of[own] : 0;
            out[n++] = national > 0 ? national : -m->species;
        }
    }
    tb_save_free(&sv);
    return n;
}
/* each Pokémon's height in metres from the Pokédex text (dexdisc_text: its sixth field, feet and inches, or metres) */
static void heights_of(const char* text, float* tall, int n)
{
    for (const char* l = text; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        if (strncmp(l, "P\t", 2)) continue;
        const int national = atoi(l + 2);
        if (national <= 0 || national >= n) continue;
        const char* f = l;
        for (int i = 0; i < 5 && f; i++) { f = strchr(f, '\t'); if (f) f++; }
        if (!f) continue;
        int ft = 0, in = 0;
        tall[national] = sscanf(f, "%d'%d", &ft, &in) == 2 ? (ft * 12 + in) * 0.0254f : (float)atof(f);
    }
}

/* The Pokédex's index (species number to National number, National number to height): from the cache, else from the
 * opened disc (*dx opened when it isn't, kept for the caller) and then kept. Parts: int32[DEX_IDS], float[DEX_IDS]. */
int mapbg_pokedex_index(const char* iso, const char* dir, uint64_t disc, DexDisc** dx, BakeSet* out, char* why, size_t ws)
{
    if (bake_read(dir, POKEDEX_FILE, POKEDEX_V, disc, out) && out->n == 2 && out->size[0] == DEX_IDS * 4 && out->size[1] == DEX_IDS * 4) return 1;
    bake_free(out);
    if (!*dx && !(*dx = dexdisc_open(iso, why, ws))) return 0;
    int32_t* nat = calloc(DEX_IDS, 4);
    float* tall = calloc(DEX_IDS, 4);
    char* text = dexdisc_text(*dx);
    if (!nat || !tall) { free(nat); free(tall); free(text); snprintf(why, ws, "out of memory"); return 0; }
    for (int i = 1; i < DEX_IDS; i++) nat[i] = dexdisc_national(*dx, i);
    heights_of(text, tall, DEX_IDS);
    free(text);
    out->data[0] = (unsigned char*)nat; out->size[0] = DEX_IDS * 4;
    out->data[1] = (unsigned char*)tall; out->size[1] = DEX_IDS * 4;
    out->n = 2;
    bake_write(dir, POKEDEX_FILE, POKEDEX_V, disc, out);
    return 1;
}
/* A Pokémon's model (dexdisc_model's payload), from cache/pokemon/<national>.bin, else made (*dx opened when it isn't)
 * and kept there. NULL with why. */
unsigned char* mapbg_pokemon_model(const char* iso, const char* dir, uint64_t disc, DexDisc** dx, int national, size_t* size, char* why, size_t ws)
{
    char name[40];
    snprintf(name, sizeof name, "pokemon/%d.bin", national);
    BakeSet b;
    if (bake_read(dir, name, POKEMON_V, disc, &b) && b.n == 1) { *size = b.size[0]; return b.data[0]; }
    bake_free(&b);
    if (!*dx && !(*dx = dexdisc_open(iso, why, ws))) return NULL;
    unsigned char* p = dexdisc_model(*dx, national, size, why, ws);
    if (p) {
        b.data[0] = p; b.size[0] = *size; b.n = 1;
        bake_write(dir, name, POKEMON_V, disc, &b);
    }
    return p;
}
/* A Pokémon's model for the title: cache/title/<national>.bin, else launcher/export's cache/pokemon/<national>.bin, else
 * made from the disc (*dx opened when it isn't) and kept in title/ (title_cache_clean removes it when it leaves the
 * title). NULL with why. */
#define TITLE_DIR "title"
static unsigned char* title_model(uint64_t disc, DexDisc** dx, int national, size_t* size, char* why, size_t ws)
{
    char name[40];
    BakeSet b;
    for (int k = 0; k < 2; k++) {
        snprintf(name, sizeof name, "%s/%d.bin", k ? "pokemon" : TITLE_DIR, national);
        if (bake_read(bg.dir, name, POKEMON_V, disc, &b) && b.n == 1) { *size = b.size[0]; return b.data[0]; }
        bake_free(&b);
    }
    if (!*dx && !(*dx = dexdisc_open(bg.iso, why, ws))) return NULL;
    unsigned char* p = dexdisc_model(*dx, national, size, why, ws);
    if (p) {
        snprintf(name, sizeof name, "%s/%d.bin", TITLE_DIR, national);
        b.data[0] = p; b.size[0] = *size; b.n = 1;
        if (!bake_write(bg.dir, name, POKEMON_V, disc, &b)) colo_log("mapbg: #%d's model isn't kept (the SD card?)\n", national);
    }
    return p;
}
/* Removes cache/title/<n>.bin for every n not in keep: only names of that form (no .tmp or .old, nothing else), and only
 * files this disc's title made (bake.h's head: ORBK and this disc's key; another game in the same folder keeps its own).
 * How many it removed. */
static int title_cache_clean(const char* dir, uint64_t disc, const int* keep, int nkeep)
{
    char folder[400], f[700];
    snprintf(folder, sizeof folder, "%s/cache/" TITLE_DIR, dir);
    DIR* d = opendir(folder);
    int removed = 0;
    for (struct dirent* e; d && (e = readdir(d));) {
        const char* s = e->d_name;
        size_t digits = 0;
        while (s[digits] >= '0' && s[digits] <= '9') digits++;
        if (!digits || digits > 6 || strcmp(s + digits, ".bin")) continue;
        const int n = atoi(s);
        int kept = 0;
        for (int i = 0; i < nkeep && !kept; i++) kept = keep[i] == n;
        if (kept) continue;
        snprintf(f, sizeof f, "%s/%s", folder, s);
        unsigned char head[24];   /* (bake.c's Head: "ORBK", layout, version, parts, then the u64 disc key) */
        FILE* h = fopen(f, "rb");
        const int ours = h && fread(head, 1, sizeof head, h) == sizeof head && !memcmp(head, "ORBK", 4) && !memcmp(head + 16, &disc, 8);
        if (h) fclose(h);
        if (ours && !remove(f)) removed++;
    }
    if (d) closedir(d);
    return removed;
}

static char gens_dir[300];   /* mapbg_generations' folder ("" none) */
enum { PACK_WHAT = 100000 };   /* a member's `what` for species s of a generations file: PACK_WHAT + s (a form is a species of its own there) */
#define STAND_IN 132           /* Ditto, the stand-in; Pikachu when its model can't be made */
#define STAND_IN2 25

static const char* file_name(const char* path) { const char* b = strrchr(path, '/'); return b ? b + 1 : path; }
/* The fullest generations file in `folder` (the Pokédex's rule, ui/dexpage.h dp_files: the one with the 3D models when
 * any has them). A species keeps its number in every file (sd-extras.js: Turtwig 413, Victini 520, whichever generations
 * a file holds), so the save's number finds its model in it whatever the game's settings chose. 1, or 0 with why. */
/* The file's Pokémon as the title needs them (dexpacks_species), kept in cache/packs-index.bin: on the console's SD card
 * indexing the 3DS file with dexpacks_open (its forms, faces, cries too) is ~4150 small reads, up to ~4 s;
 * dexpacks_species is 951 reads (25 MB: an estimated 1-2 s there, the log's "indexed in" line says); read back from the
 * cache it is one small read. Keyed by the file's name, size and time (bake.h's "disc" key: another file, or
 * this one made again, is indexed again). */
#define PACKS_INDEX_FILE "packs-index.bin"
#define PACKS_INDEX_V 1
typedef struct { DexPacks file; DexPackSpec* s; int n; } PackIdx;   /* (file: only its path, for dexpacks_blob) */
static int packs_index(PackIdx* pk, const char* path, const struct stat* st, char* why, size_t ws)
{
    const Uint64 at = SDL_GetTicks64();
    const char* name = file_name(path);
    const long long size = (long long)st->st_size, time = (long long)st->st_mtime;
    uint64_t key = bake_fnv(BAKE_FNV, name, strlen(name));
    key = bake_fnv(key, &size, sizeof size);
    key = bake_fnv(key, &time, sizeof time);
    if (!key) key = 1;
    if (strlen(path) >= sizeof pk->file.path) { snprintf(why, ws, "%.80s: its path is too long", name); return 0; }
    memcpy(pk->file.path, path, strlen(path) + 1);
    BakeSet b;
    if (bake_read(bg.dir, PACKS_INDEX_FILE, PACKS_INDEX_V, key, &b) && b.n == 1 && b.size[0] % sizeof *pk->s == 0) {
        pk->s = (DexPackSpec*)b.data[0]; pk->n = (int)(b.size[0] / sizeof *pk->s);
        colo_log("mapbg: %s's index from the cache (%d Pokémon, %d ms)\n", name, pk->n, (int)(SDL_GetTicks64() - at));
        return 1;
    }
    bake_free(&b);
    char w[160];
    int reads = 0;
    if (!dexpacks_species(path, &cast.quit, &pk->s, &pk->n, &reads, w, sizeof w)) { snprintf(why, ws, "%.80s: %.60s", name, w); return 0; }
    b.data[0] = (unsigned char*)pk->s; b.size[0] = (size_t)pk->n * sizeof *pk->s; b.n = 1;
    const int kept = bake_write(bg.dir, PACKS_INDEX_FILE, PACKS_INDEX_V, key, &b);
    colo_log("mapbg: %s indexed in %d ms (%d Pokémon, %d reads)%s\n", name, (int)(SDL_GetTicks64() - at), pk->n, reads, kept ? "" : ", not kept (the SD card?)");
    return 1;
}
static int packs_open(PackIdx* pk, const char* folder, char* why, size_t ws)
{
    char best[600] = "", f[600];
    struct stat best_st;
    off_t most = 0;
    DIR* d = folder[0] ? opendir(folder) : NULL;
    for (struct dirent* e; d && (e = readdir(d));) {
        const size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".bin") || (strncmp(e->d_name, "rules", 5) && strncmp(e->d_name, "pokemon", 7))) continue;
        snprintf(f, sizeof f, "%s/%s", folder, e->d_name);
        struct stat st;
        if (stat(f, &st) || st.st_size < most || (st.st_size == most && best[0] && strcmp(f, best) > 0)) continue;
        most = st.st_size;
        best_st = st;
        snprintf(best, sizeof best, "%s", f);
    }
    if (d) closedir(d);
    if (!best[0]) { snprintf(why, ws, "no generations file in %.120s", folder[0] ? folder : "(none set)"); return 0; }
    return packs_index(pk, best, &best_st, why, ws);
}
/* species s's model of the generations file (a dexmodel payload, malloc'd) and its Pokédex height (*metres, 0 unknown):
 * NULL with why. *state: 0 the file not opened yet, 1 open (pk), -1 none (*fail says why). */
static unsigned char* pack_model(PackIdx* pk, int* state, char* fail, size_t fs, int s, float* metres, size_t* size, char* why, size_t ws)
{
    *metres = 0;
    if (!*state) *state = packs_open(pk, cast.job_gens, fail, fs) ? 1 : -1;
    if (*state < 0) { snprintf(why, ws, "%.150s", fail); return NULL; }
    const DexPackSpec* m = NULL;
    for (int i = 0; i < pk->n && !m; i++) if (pk->s[i].id == s) m = &pk->s[i];
    const char* file = file_name(pk->file.path);
    if (!m) { snprintf(why, ws, "species %d isn't in %.80s", s, file); return NULL; }
    if (m->height) *metres = ((m->height / 100) * 12 + m->height % 100) * 0.0254f;
    if (!m->model.len) { snprintf(why, ws, "%.80s has no 3D models (sd-extras.js --models)", file); return NULL; }
    unsigned char* raw = dexpacks_blob(&pk->file, m->model);
    if (!raw) { snprintf(why, ws, "species %d's model (%u bytes) can't be read from %.60s", s, m->model.len, file); return NULL; }
    char w[160] = "";
    unsigned char* p = dexhsd_payload(raw, m->model.len, size, w, sizeof w);
    free(raw);
    if (!p) snprintf(why, ws, "species %d's model doesn't convert: %.100s", s, w[0] ? w : "no reason given");
    return p;
}
static unsigned char* copy_of(const unsigned char* p, size_t n)
{
    unsigned char* c = p ? malloc(n) : NULL;
    if (c) memcpy(c, p, n);
    return c;
}

/* The title's hero that cast.job_spec asks for: from cache/title-hero.bin when it holds this key, else made (and kept
 * there). NULL: the game's own. */
#define TITLE_HERO_FILE "title-hero.bin"
#define TITLE_HERO_V (BAKE_MODELS_V * 100 + 1)
static unsigned char* hero_model(unsigned long long key, int save_hero, uint64_t disc, const unsigned char* own, size_t own_size, size_t* size, int* cached)
{
    BakeSet b;
    *cached = 0;
    if (bake_read(bg.dir, TITLE_HERO_FILE, TITLE_HERO_V, disc, &b) && b.n == 2 && b.size[0] == sizeof key && !memcmp(b.data[0], &key, sizeof key)) {
        unsigned char* p = b.data[1];
        *size = b.size[1];
        b.data[1] = NULL;
        bake_free(&b);
        *cached = 1;
        return p;
    }
    bake_free(&b);
    char why[160] = "";
    unsigned char* p = cast.job_mk.make(cast.job_spec, save_hero, bg.xd, bg.iso, own, own_size, size, why, sizeof why);
    if (!p) { colo_log("mapbg: the title's hero can't be made (the game's own instead): %s\n", why[0] ? why : "no reason given"); return NULL; }
    unsigned long long k = key;
    BakeSet w = {.n = 2};
    w.data[0] = (unsigned char*)&k; w.size[0] = sizeof k;
    w.data[1] = p; w.size[1] = *size;
    if (!bake_write(bg.dir, TITLE_HERO_FILE, TITLE_HERO_V, disc, &w)) colo_log("mapbg: the title's hero isn't kept (the SD card?)\n");
    return p;
}

static void* cast_reader(void* arg)
{
    thread_slot = (int)(intptr_t)arg;
#ifdef __SWITCH__
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1u << 1);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x30);
#endif
    const Uint64 from = SDL_GetTicks64();
    const Place* pl = &PLACES[bg.xd];
    TitleSet set;
    char why[160] = "";
    if (!titlemodels_load(bg.xd, bg.iso, bg.dir, &set, &cast.quit, why, sizeof why)) { colo_log("mapbg: no cast on the title: %s\n", why); goto out; }
    int party[TB_PARTY], n = 0, save_hero = -1;
    DexDisc* dx = NULL;   /* (opened only for what the cache doesn't have) */
    const uint64_t disc = bake_disc_key(bg.iso);
    BakeSet index = {0};
    if (cast.nforced >= 0 || cast.save[0]) {
        if (!mapbg_pokedex_index(bg.iso, bg.dir, disc, &dx, &index, why, sizeof why)) colo_log("mapbg: no party on the title: %s\n", why);
        else if (cast.nforced >= 0) { n = cast.nforced; memcpy(party, cast.forced, sizeof party); }
        else n = party_of(cast.save, bg.xd, (const int32_t*)index.data[0], party, &save_hero);
    }
    cast.party = n > 0;
    /* the hero Customize says the story is played as, in its colours (the game's own when it is that one, as it is) */
    unsigned char* hero = NULL;
    size_t hero_size = 0;
    cast.hero_key = 0;
    if (cast.job_mk.key && cast.job_mk.make) {
        const Uint64 at = SDL_GetTicks64();
        const unsigned long long key = cast.job_mk.key(cast.job_spec, save_hero, bg.xd);
        int cached = 0;
        if (key && set.payload[pl->hero] && (hero = hero_model(key, save_hero, disc, set.payload[pl->hero], set.size[pl->hero], &hero_size, &cached))) cast.hero_key = key;
        colo_log("mapbg: the title's hero: %s (the save's: %d, key %016llx, %d ms)\n", !key ? "the game's own" : !hero ? "the game's own (no other)" : cached ? "from the cache" : "made",
                 save_hero, key, (int)(SDL_GetTicks64() - at));
    }
    if (hero) {   /* (the game's own kept for when it doesn't load) */
        cast.hero_alt = set.payload[pl->hero]; cast.alt_size = set.size[pl->hero];
        set.payload[pl->hero] = hero; set.size[pl->hero] = hero_size;
    }
    if (cast.party) {   /* the hero, then each of the party (one whose model can't be made is left out) */
        cast.payload[0] = set.payload[pl->hero]; cast.size[0] = set.size[pl->hero]; cast.what[0] = -1;
        set.payload[pl->hero] = NULL;
        cast.np = 1;
        const float* tall = (const float*)index.data[1];
        PackIdx pk;   /* (the generations file's index: read at the first later Pokémon) */
        int pk_state = 0, packs = 0;
        char pk_fail[160] = "";
        memset(&pk, 0, sizeof pk);
        for (int i = 0; i < n && !cast_quitting(); i++) {
            size_t size = 0;
            if (party[i] > 0) {   /* the disc's own */
                unsigned char* p = title_model(disc, &dx, party[i], &size, why, sizeof why);
                if (!p) { colo_log("mapbg: #%d left off the title: %s\n", party[i], why); continue; }
                cast.metres[cast.np] = party[i] < DEX_IDS ? tall[party[i]] : 0;
                cast.payload[cast.np] = p; cast.size[cast.np] = size; cast.what[cast.np++] = party[i];
                continue;
            }
            /* a later generation's: its model from the file; else the stand-in, where it would stand (its height) */
            const int species = -party[i];
            float metres = 0;
            const Uint64 at = SDL_GetTicks64();
            unsigned char* p = pack_model(&pk, &pk_state, pk_fail, sizeof pk_fail, species, &metres, &size, why, sizeof why);
            const int took = (int)(SDL_GetTicks64() - at);   /* (the file's index the first time, then the model read and converted) */
            if (!cast.stand) {   /* (kept for a model that doesn't load on the GPU, too) */
                const Uint64 st = SDL_GetTicks64();
                for (int k = 0; k < 2 && !cast.stand; k++) {
                    char w[160] = "";
                    const int who = k ? STAND_IN2 : STAND_IN;
                    if ((cast.stand = title_model(disc, &dx, who, &cast.stand_size, w, sizeof w))) cast.stand_what = who;
                    else colo_log("mapbg: #%d can't be the title's stand-in: %s\n", who, w);
                }
                if (cast.stand) colo_log("mapbg: the stand-in (#%d) ready in %d ms\n", cast.stand_what, (int)(SDL_GetTicks64() - st));
            }
            if (p) {
                packs++;
                colo_log("mapbg: species %d on the title from %s (%.1f MB, %d ms)\n", species, pk.file.path, size / 1048576.0, took);
                cast.what[cast.np] = PACK_WHAT + species;
            } else {
                if (!cast.stand || !(p = copy_of(cast.stand, cast.stand_size))) { colo_log("mapbg: species %d left off the title (no stand-in either): %s\n", species, why); continue; }
                size = cast.stand_size;
                colo_log("mapbg: species %d on the title as a stand-in (#%d): %s\n", species, cast.stand_what, why);
                cast.what[cast.np] = cast.stand_what;
            }
            cast.metres[cast.np] = metres > 0 ? metres : cast.what[cast.np] < PACK_WHAT ? tall[cast.stand_what] : 0;   /* (0: the model's own size) */
            cast.payload[cast.np] = p; cast.size[cast.np++] = size;
        }
        if (pk_state > 0) free(pk.s);
        if (packs) colo_log("mapbg: %d of the title's party from the generations file\n", packs);
    } else
        for (int s = 0; s < pl->nstars; s++) {
            const int a = pl->star[s].actor;
            if (!set.payload[a]) continue;
            cast.payload[cast.np] = set.payload[a]; cast.size[cast.np] = set.size[a]; cast.what[cast.np++] = s;
            set.payload[a] = NULL;
        }
    size_t bytes = 0;
    for (int i = 0; i < cast.np; i++) bytes += cast.size[i];
    colo_log("mapbg: the title's cast (%s, %d) made in %d ms (%s, %.1f MB)\n", cast.party ? "the save's party" : "the game's own", cast.np,
             (int)(SDL_GetTicks64() - from), dx ? "the disc read" : "all from the cache", bytes / 1048576.0);
    if (cast.party && !cast_quitting()) {   /* the models of Pokémon no longer on the title go (all of this cast's are written now) */
        int keep[TB_PARTY + 1], nkeep = 0;
        for (int i = 0; i < n; i++) if (party[i] > 0) keep[nkeep++] = party[i];
        if (cast.stand) keep[nkeep++] = cast.stand_what;
        const Uint64 at = SDL_GetTicks64();
        const int gone = title_cache_clean(bg.dir, disc, keep, nkeep);
        if (gone) colo_log("mapbg: %d model%s of Pokémon no longer on the title removed from cache/" TITLE_DIR " (%d ms)\n", gone, gone == 1 ? "" : "s", (int)(SDL_GetTicks64() - at));
    }
    if (dx) dexdisc_close(dx);
    bake_free(&index);
    titlemodels_free(&set);
out:
    __atomic_store_n(&cast.done, 1, __ATOMIC_RELEASE);
    return NULL;
}
/* Frees the members' models but those `keep` (n of them) has too: an upload takes over the shown cast's models of the
 * Pokémon it has as well, so the two share them until it is swapped in */
static void cast_drop_but(Member* m, int* n, const Member* keep, int nkeep)
{
    for (int i = 0; i < *n; i++) {
        int shared = 0;
        for (int j = 0; j < nkeep && !shared; j++) shared = keep[j].m == m[i].m;
        if (!shared) dexmodel_free(m[i].m);
    }
    memset(m, 0, sizeof *m * CAST_MAX); *n = 0;
}
static void cast_drop(Member* m, int* n) { cast_drop_but(m, n, NULL, 0); }
static void cast_stop(void)
{
    if (cast.on) { __atomic_store_n(&cast.quit, 1, __ATOMIC_RELEASE); pthread_join(cast.thread, NULL); cast.on = 0; }
    for (int i = 0; i < cast.np; i++) free(cast.payload[i]);
    cast.np = 0;
    free(cast.hero_alt); cast.hero_alt = NULL;
    free(cast.stand); cast.stand = NULL;
    cast_drop_but(cast.next, &cast.nnext, cast.now, cast.n);
    memset(cast.kept, 0, sizeof cast.kept);
    cast.loading = 0;
}
static void cast_start(void)
{
    cast_stop();
    cast.job_mk = cast.hero_mk; cast.job_n = cast.hero_n;   /* (the job's own copy: the launcher may say another meanwhile) */
    snprintf(cast.job_gens, sizeof cast.job_gens, "%s", gens_dir);
    memcpy(cast.job_spec, cast.hero_spec, cast.hero_n);
    cast.quit = 0; cast.done = 0;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);
    cast.on = pthread_create(&cast.thread, &a, cast_reader, (void*)(intptr_t)shown_slot) == 0;
    pthread_attr_destroy(&a);
}

static void free_current(void)
{
    if (bg.thread_on) {
        __atomic_store_n(&bg.quit, 1, __ATOMIC_RELEASE);
        pthread_join(bg.thread, NULL);
        bg.thread_on = 0;
    }
    drop_payloads();
    cast_stop();
    cast_drop(cast.now, &cast.n);
    cast.key_now = 0;
    for (int i = 0; i < bg.nmodels; i++) dexmodel_free(bg.model[i]);
    if (bg.tex) SDL_DestroyTexture(bg.tex);
    if (bg.fg) SDL_DestroyTexture(bg.fg);
    title_pull = title_pulled = 1;
    cast.stamp = -1; cast.checked = 0;
    const int mode = bg.mode;
    memset(&bg, 0, sizeof bg);
    bg.mode = mode; bg.drawn30 = -1;
}

static int read_mode(const char* dir);
/* The other game's place and cast, kept while this one is shown, so Y is back at once. Only one that is all up is kept
 * (nothing still being read or uploaded); its screen-sized pictures go (made again when it is drawn). The other's comes
 * back as it is: kept, made beside this one (mapbg_prepare), or still on its way. */
static void other_slot_ready(void)   /* (an unused slot takes the shown one's mode and test party) */
{
    const int o = shown_slot ^ 1;
    if (scene_[o].mode < 0) { scene_[o].mode = bg.mode; cast_[o].nforced = cast.nforced; cast_[o].stamp = -1; }
}
void mapbg_park(void)
{
    const int keep = bg.state == S_UP && !bg.thread_on && !cast.on && !cast.loading;
    if (!keep) free_current();
    else {
        if (bg.tex) SDL_DestroyTexture(bg.tex);
        if (bg.fg) SDL_DestroyTexture(bg.fg);
        bg.tex = bg.fg = NULL; bg.tw = bg.th = bg.fw = bg.fh = 0; bg.still_made = 0; bg.drawn30 = -1;
    }
    other_slot_ready();
    shown_slot ^= 1;
    bg.last = 0;   /* (the time away isn't a late frame) */
}
/* The other game's place made beside the shown one (in its slot), drawn off the screen each frame so its programs
 * compile: 1 once it is up, revealed and a few frames old (or can't be: off, no disc, failed). */
static int prepared(int xd) { return bg.state == S_UP && bg.xd == xd && bg.revealed && bg.warm >= 3; }
int mapbg_prepare(SDL_Renderer* ren, int xd, const char* iso, const char* dir, const char* save, int title, const MapbgHeroMaker* hero,
                 const void* spec, size_t n, double now, float px)
{
    xd = xd != 0;
    if (bg.mode < 0) bg.mode = read_mode(dir);
    if (bg.mode == BG_OFF || !iso || !iso[0]) return 1;
    other_slot_ready();
    shown_slot ^= 1;
    int ready = prepared(xd) || bg.state == S_FAILED;
    if (!ready) {
        if (save) mapbg_party(save);
        if (hero) mapbg_hero(hero, spec, n);   /* (its own hero, as it will be asked for once shown: its cast is not made again then) */
        if (title) bg.want_title = 1;
        offscreen = 1;
        mapbg_draw(ren, xd, iso, dir, now, 1, px);
        offscreen = 0;
        ready = prepared(xd) || bg.state == S_FAILED;
    }
    shown_slot ^= 1;
    return ready;
}
double mapbg_seconds(double now) { return bg.state == S_UP ? now - bg.since : -1; }

void mapbg_free(void)
{
    free_current();
    shown_slot ^= 1; free_current(); shown_slot ^= 1;
}

/* COLO_LAUNCHER_BG from the game's settings.txt */
static int read_mode(const char* dir)
{
    char path[400], l[256];
    snprintf(path, sizeof path, "%s/settings.txt", dir);
    int mode = BG_LIVE;
    FILE* f = fopen(path, "r");
    if (!f) return mode;
    while (fgets(l, sizeof l, f)) {
        if (strncmp(l, "COLO_LAUNCHER_BG=", 17)) continue;
        if (!strncmp(l + 17, "off", 3)) mode = BG_OFF;
        else if (!strncmp(l + 17, "still", 5)) mode = BG_STILL;
        else mode = BG_LIVE;
    }
    fclose(f);
    return mode;
}

/* ---- the camera */
/* why (test aid): COLO_TITLE_SUPER=<1.0-2.0> (launcher-env.txt) draws the title's shot at that size instead of SUPER, for a
 * measurement of what the GPU's time owes to pixels (a console A/B run); never set in a release, the default is SUPER */
static float title_super(void)
{
    static float v = -1;
    if (v < 0) {
        const char* e = getenv("COLO_TITLE_SUPER");
        const float f = e ? (float)atof(e) : 0;
        v = f >= 1.0f && f <= 2.0f ? f : SUPER;
        if (v != SUPER) colo_log("mapbg: the title's shot at %.2f times the screen (COLO_TITLE_SUPER, a test)\n", v);
    }
    return v;
}
static void look_at(float* v, const float* e, const float* t)
{
    float f[3] = {t[0] - e[0], t[1] - e[1], t[2] - e[2]};
    float l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int k = 0; k < 3; k++) f[k] /= l;
    float s[3] = {f[1] * 0 - f[2] * 1, f[2] * 0 - f[0] * 0, f[0] * 1 - f[1] * 0};   /* f x up */
    l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    for (int k = 0; k < 3; k++) s[k] /= l;
    const float u[3] = {s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};
    const float m[16] = {s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0,
                         -(s[0] * e[0] + s[1] * e[1] + s[2] * e[2]), -(u[0] * e[0] + u[1] * e[1] + u[2] * e[2]), f[0] * e[0] + f[1] * e[1] + f[2] * e[2], 1};
    memcpy(v, m, sizeof m);
}
static float ease(float x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
static float mixf(float a, float b, float k) { return a + (b - a) * k; }

/* the shot `k` of the way from the menus' (0) to the title's (1), drifting slowly with time t */
static void camera(const Place* pl, float k, double t, float eye[3], float at[3])
{
    const Shot *a = &pl->menu, *b = &pl->title;
    const float swing = 0.5f - 0.5f * cosf((float)fmod(t * 6.2831853 / 36, 6.2831853));   /* 0 to 1 and back, in 36 s */
    const float turn = mixf(a->turn, b->turn, k) + mixf(a->sway, b->sway, k) * swing;
    const float pull = 1 + (title_pulled - 1) * k;
    const float breathe = pl == &PLACES[0] ? 1 - k : 1;   /* (Colosseum's title does not zoom) */
    const float dist = pull * mixf(a->dist, b->dist, k) * (1 + breathe * 0.07f * sinf((float)fmod(t * 6.2831853 / 29, 6.2831853)));
    const float high = pull * mixf(a->high, b->high, k) * (1 + breathe * 0.06f * sinf((float)fmod(t * 6.2831853 / 37, 6.2831853)))
                     + 0.45f * fmaxf(a->high, b->high) * sinf(3.14159265f * k)   /* (over the place on the way, not through its crates) */
                     + k * b->rise * swing;   /* (the title's camera rises as it swings) */
    at[0] = mixf(a->tx, b->tx, k); at[1] = mixf(a->ty, b->ty + bg.cground, k); at[2] = mixf(a->tz, b->tz, k);
    eye[0] = at[0] + dist * cosf(turn); eye[1] = at[1] + high; eye[2] = at[2] + dist * sinf(turn);
}
static void projection(float* p, float dist)
{
    /* 50 degrees up and down, 16:9; the sky lies at 10000. The depth buffer has 16 bits (dexmodel.c): the near plane as far
     * out as the shot allows (nothing stands nearer than a tenth of the way to what it looks at), or the lab's grass
     * layers fight (a green flicker in the middle at a near plane of 4) */
    const float f = 1 / tanf(25 * 3.14159265f / 180), nz = fmaxf(4, dist * 0.1f), fz = 24000;
    memset(p, 0, 16 * sizeof *p);
    p[0] = f * 9 / 16; p[5] = f; p[10] = (fz + nz) / (nz - fz); p[11] = -1; p[14] = 2 * fz * nz / (nz - fz);
}
static void mul(float* o, const float* a, const float* b)
{
    float r[16];
    for (int c = 0; c < 4; c++) for (int y = 0; y < 4; y++)
        r[c * 4 + y] = a[y] * b[c * 4] + a[4 + y] * b[c * 4 + 1] + a[8 + y] * b[c * 4 + 2] + a[12 + y] * b[c * 4 + 3];
    memcpy(o, r, sizeof r);
}
static SDL_FPoint on_screen(const float* vp, float x, float y, float z)
{
    const float w = vp[3] * x + vp[7] * y + vp[11] * z + vp[15];
    return (SDL_FPoint){((vp[0] * x + vp[4] * y + vp[8] * z + vp[12]) / w + 1) * 640, (1 - (vp[1] * x + vp[5] * y + vp[9] * z + vp[13]) / w) * 360};
}

static SDL_Texture* target(SDL_Renderer* ren, SDL_Texture** t, int* tw, int* th, int w, int h)
{
    if (*t && *tw == w && *th == h) return *t;
    if (*t) SDL_DestroyTexture(*t);
    *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if (*t) { SDL_SetTextureBlendMode(*t, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(*t, SDL_ScaleModeLinear); }
    *tw = w; *th = h;
    return *t;
}

/* The title's cast as actors of the place's own pass (one depth buffer, nothing composited twice: a separate cast
 * texture went unseen after some casts on Mesa, cause not found). Returns how many. */
static float cast_floor[CAST_MAX];   /* the ground under each, for its shadow */
static int cast_actors(const Place* pl, double now, DexActor* act)
{
    int n = 0;
    const float ex = pl->title.tx + pl->title.dist * cosf(pl->title.turn), ez = pl->title.tz + pl->title.dist * sinf(pl->title.turn);
    for (int i = 0; i < cast.n; i++) {
        const Member* s = &cast.now[i];
        const float tall = s->hi[1] - s->lo[1], k = tall > 0 ? s->tall / tall : 0;
        const float turn = atan2f(ex - s->x, ez - s->z) + s->face;   /* (from facing the title camera, unswayed) */
        const float c = cosf(turn) * k, q = sinf(turn) * k, mx = (s->lo[0] + s->hi[0]) / 2, mz = (s->lo[2] + s->hi[2]) / 2;
        const float y = s->ground + s->lift + (s->lift > 0 ? s->tall * 0.04f * sinf((float)fmod(now * 1.1, 6.2831853)) : 0);
        float* p = act[n].place;
        memset(p, 0, sizeof act[n].place);
        p[0] = c; p[2] = -q; p[5] = k; p[8] = q; p[10] = c; p[15] = 1;
        p[12] = s->x - (c * mx + q * mz); p[13] = y - k * s->lo[1]; p[14] = s->z - (-q * mx + c * mz);
        act[n].m = s->m; act[n].seconds = now + i * 0.6;
        cast_floor[n] = s->ground;
        n++;
    }
    return n;
}

/* the map's ground at (x, z): its highest solid surface below 40 above the title's look point (not a treetop or a roof) */
static float ground_at(float x, float z)
{
    float y = 0, best = -1e9f;
    for (int p = 0; p < bg.nmodels; p++) if (dexmodel_ground(bg.model[p], x, z, 40, &y) && y > best) best = y;
    return best > -1e8f ? best : 0;
}

/* A standing member as the title camera sees it at three points of its swing: its screen box, x0 y0 x1 y1. 0 when it
 * leaves the screen or its head is under the logo (the top 215 pixels between x 330 and 950). */
static int cast_box(const float vp[3][16], float rx, float rz, float x, float y, float z, float half, float tall, float box[3][4])
{
    for (int v = 0; v < 3; v++) {
        const SDL_FPoint top = on_screen(vp[v], x, y + tall, z), foot = on_screen(vp[v], x, y, z), mid = on_screen(vp[v], x, y + tall * 0.5f, z);
        const SDL_FPoint side = on_screen(vp[v], x + rx * half, y + tall * 0.5f, z + rz * half);   /* (half along the camera's right) */
        const float w = hypotf(side.x - mid.x, side.y - mid.y);
        float* r = box[v];
        r[0] = mid.x - w; r[1] = top.y; r[2] = mid.x + w; r[3] = foot.y;
        if (r[0] < w * 0.25f || r[2] > 1280 - w * 0.25f ||   /* (the whole span, 1.25 w each way, all but a tip on the screen) */
            top.y < 8 || foot.y > 718 || (top.y < 215 && r[2] > 345 && r[0] < 935)) return 0;
    }
    return 1;
}
/* where the cast stands. The place's own Pokémon: as PLACES says. A party, by size: the two smallest right beside the
 * hero, the next two beside those, the largest behind them all; each as tall as its Pokédex height beside the hero. The
 * title camera steps back until everybody is on the screen and under the logo: nobody is shrunk or left out. */
/* How a party Pokémon's height beside the hero's 1.75 m (18 units) is eased: tall = 18 * (metres / 1.75)^SIZE_CURVE. 1 is
 * true to scale (Pikachu at 0.4 m a quarter of the hero, hard to see); 0.6 keeps the order of sizes but lifts the small
 * and holds back the big: Pikachu 41 % of the hero, a 0.6 m one 53 %, Lucario (1.2 m) 80 %, the hero's own height
 * unchanged, Tyranitar (2.0 m) 108 % instead of 114 %, a 5 m giant 188 % instead of 286 % (and never past its model). */
#define SIZE_CURVE 0.6f
static void cast_arrange(Member* m, int n, int party, const Place* pl)
{
    const Shot* ts = &pl->title;
    const float fx = -cosf(ts->turn), fz = -sinf(ts->turn);   /* the title camera's look along the ground; its right: (-fz, fx) */
    title_pull = 1;   /* (a party sets it further below) */
    if (!party) {
        for (int i = 0; i < n; i++) {
            const Star* st = &pl->star[(int)m[i].right];   /* (the star's index, put there by the upload) */
            m[i].right = st->right; m[i].ahead = st->ahead; m[i].tall = st->tall; m[i].lift = st->lift; m[i].face = st->face;
            m[i].x = ts->tx - fz * m[i].right + fx * m[i].ahead;
            m[i].z = ts->tz + fx * m[i].right + fz * m[i].ahead;
            m[i].ground = ground_at(m[i].x, m[i].z);
        }
        return;
    }
    if (n <= 0) return;
    Member* hero = &m[0];
    hero->right = pl->hero_right; hero->ahead = 0; hero->tall = 18; hero->lift = 0; hero->face = 0.2f;
    const float hero_raw = hero->hi[1] - hero->lo[1], to = hero_raw > 0 ? 18 / hero_raw : 1;   /* (model units to the scene's) */
    const float hero_half = fmaxf(hero->hi[0] - hero->lo[0], hero->hi[2] - hero->lo[2]) * to * 0.4f;
    int order[CAST_MAX], k = 0;   /* (smallest first) */
    float half[CAST_MAX];         /* the body's room to each side (wings and tails are thin: 0.34 of the widest span) */
    for (int i = 1; i < n; i++) {
        /* its Pokédex height beside the hero's 1.75 m (the game's models are not to scale: Houndoom stands knee high),
         * eased by SIZE_CURVE; a giant's figure there is often its length (so no taller than its model), and without one
         * the model's own size */
        const float raw = m[i].hi[1] - m[i].lo[1], model = raw * to, dex = m[i].metres > 0 ? 18 * powf(m[i].metres / 1.75f, SIZE_CURVE) : 0;
        m[i].tall = fmaxf(6, dex <= 0 ? model : m[i].metres > 3.5f ? fminf(dex, model) : dex);
        half[i] = raw > 0 ? fmaxf(m[i].rhi[0] - m[i].rlo[0], m[i].rhi[2] - m[i].rlo[2]) * m[i].tall / raw * 0.34f : 4;
        int at = k++;
        while (at > 0 && m[order[at - 1]].tall > m[i].tall) { order[at] = order[at - 1]; at--; }
        order[at] = i;
    }
    const int front = k > 4 ? 4 : k;
    float edge[2] = {hero_half, hero_half}, deep = hero_half;
    for (int o = 0; o < front; o++) {   /* left and right by turns, outward */
        const int i = order[o], side = o & 1;
        m[i].right = pl->hero_right + (side ? 1 : -1) * (edge[side] + half[i] + 1);
        m[i].ahead = o < 2 ? 0 : 2;
        edge[side] += 2 * half[i] + 1;
        deep = fmaxf(deep, m[i].ahead + half[i]);
    }
    for (int o = front; o < k; o++) {   /* behind them all, one each side of the hero */
        const int i = order[o], side = (o - front) & 1;
        m[i].right = pl->hero_right + (side ? 1 : -1) * (half[i] + 4);
        m[i].ahead = fmaxf(22, deep * 0.6f + half[i]) + (m[i].metres > 3.5f ? m[i].tall * 0.68f : 0);   /* (a giant further back, by its size: 36 for Lugia's 53 to scale, 24 for its 35 eased) */
    }
    for (int i = 1; i < n; i++) {
        m[i].lift = 0;
        m[i].face = fmaxf(-0.65f, fminf(0.65f, (m[i].right - pl->hero_right) * 0.04f));
    }
    for (int i = 0; i < n; i++) {
        m[i].x = ts->tx - fz * m[i].right + fx * m[i].ahead;
        m[i].z = ts->tz + fx * m[i].right + fz * m[i].ahead;
        m[i].ground = ground_at(m[i].x, m[i].z);
    }
    int seen = 0, step = 0;
    for (; step < 12 && !seen; step++) {   /* the camera steps back until all are seen */
        title_pull = title_pulled = 1 + 0.08f * step;   /* (the check's camera) */
        float vp[3][16], box[3][4];
        for (int v = 0; v < 3; v++) {   /* (the swing's start, middle and far end) */
            float eye[3], at[3], view[16], proj[16];
            camera(pl, 1, v * 9, eye, at);
            look_at(view, eye, at);
            projection(proj, ts->dist);
            mul(vp[v], proj, view);
        }
        seen = 1;
        for (int i = 1; i < n && seen; i++) {
            const float raw = m[i].hi[1] - m[i].lo[1];
            seen = cast_box(vp, -fz, fx, m[i].x, m[i].ground, m[i].z, half[i], raw > 0 ? (m[i].rhi[1] - m[i].lo[1]) * m[i].tall / raw : m[i].tall, box);
        }
    }
    colo_log("mapbg: the title's party of %d stands %.2f times as far off%s\n", n - 1, title_pull, seen ? "" : ", not all on the screen even so");
    title_pulled = 1;   /* (shown: eased there from where it stands) */
}

/* the cast's job, polled each frame once the place is up, whether the place is drawn live or still: a changed save
 * starts it again; its models are uploaded one a frame; then it replaces the one shown. Returns 1 when it uploaded or
 * changed the cast this frame (that frame's time is not the place's cost; a still place is drawn again). */
/* where dexmodel_warm draws a model's first draws (the place's target, its camera): NULL while the place itself is warmed */
typedef struct { SDL_Texture* tex; int w, h; const float *view, *proj; } WarmTo;
static int cast_poll(SDL_Renderer* ren, const Place* pl, const WarmTo* wt)
{
    if (cast.save[0] && cast.nforced < 0 && cast.checked++ % 120 == 0) {   /* (the save's time every two seconds) */
        struct stat st;
        const long long stamp = stat(cast.save, &st) ? 0 : (long long)st.st_mtime * 1000003 + st.st_size;
        if (stamp != cast.stamp) { cast.stamp = stamp; cast_start(); return 1; }
    }
    /* another hero (or its colours) asked for: the cast again, once the one being made is up (never a job joined here) */
    if (!cast.on && !cast.loading && (cast.hero_n != cast.job_n || cast.hero_mk.key != cast.job_mk.key || cast.hero_mk.make != cast.job_mk.make ||
                                      memcmp(cast.hero_spec, cast.job_spec, cast.hero_n))) {
        cast_start();
        return 1;
    }
    if (cast.on && __atomic_load_n(&cast.done, __ATOMIC_ACQUIRE)) { pthread_join(cast.thread, NULL); cast.on = 0; cast.loading = 1; }
    if (!cast.loading) return 0;
    if (cast.nnext > 0 && cast.next[cast.nnext - 1].m && !dexmodel_upload(cast.next[cast.nnext - 1].m, slice_ms())) return 1;   /* (its buffers, a share a frame) */
    /* its first draws (textures made, vertices sent), a share a frame, before the cast is swapped in: the new members all
     * drawn first in the frame they came on the screen took up to 98 ms of it on the console (dexmodel_warm) */
    if (cast.nnext > 0 && cast.next[cast.nnext - 1].m && dexmodel_cold(cast.next[cast.nnext - 1].m) > 0 &&
        (!wt || !dexmodel_warm(ren, wt->tex, wt->w, wt->h, wt->view, wt->proj, cast.next[cast.nnext - 1].m, slice_ms()))) return 1;
    if (cast.nnext < cast.np) {
        const int i = cast.nnext;
        char why[160] = "";
        Member* m = &cast.next[i];
        memset(m, 0, sizeof *m);
        const int hero = cast.party ? cast.what[i] == -1 : pl->star[cast.what[i]].actor == pl->hero;
        /* the shown cast's model of the same Pokémon (or the same hero: only another's colours changed), taken over, not
         * uploaded again (tens of ms on the console) */
        int j = -1;
        if (cast.party == cast.now_party && (!hero || cast.hero_key == cast.key_now))
            for (int k = 0; k < cast.n && j < 0; k++)
                if (!cast.kept[k] && cast.now[k].m && cast.now[k].what == cast.what[i]) j = k;
        if (j >= 0) {
            cast.kept[j] = 1;
            m->m = cast.now[j].m;
            free(cast.payload[i]);
            cast.payload[i] = NULL;
            dexmodel_bounds(m->m, m->lo, m->hi); dexmodel_reach(m->m, m->rlo, m->rhi); m->right = (float)cast.what[i]; m->metres = cast.metres[i]; m->what = cast.what[i];
            cast.nnext++;
            return 0;   /* (nothing uploaded: this frame's time is the place's as any other) */
        }
        const Uint64 up = SDL_GetTicks64();
        dexmodel_defer_meshes = 1;   /* (its mesh buffers in the next frames) */
        m->m = dexmodel_load(ren, cast.payload[i], cast.size[i], why, sizeof why);
        cast.payload[i] = NULL;
        if (!m->m && hero && cast.hero_alt) {   /* (the hero made doesn't load: the game's own) */
            colo_log("mapbg: the title's hero doesn't load (%s): the game's own\n", why);
            m->m = dexmodel_load(ren, cast.hero_alt, cast.alt_size, why, sizeof why);
            cast.hero_alt = NULL;
            cast.hero_key = 0;
        }
        if (!m->m && cast.what[i] >= PACK_WHAT && cast.stand) {   /* (a later Pokémon's model doesn't load: the stand-in) */
            colo_log("mapbg: species %d on the title as a stand-in (#%d): its model doesn't load: %s\n", cast.what[i] - PACK_WHAT, cast.stand_what, why);
            unsigned char* c = copy_of(cast.stand, cast.stand_size);
            if (c) { cast.what[i] = cast.stand_what; m->m = dexmodel_load(ren, c, cast.stand_size, why, sizeof why); }
        }
        dexmodel_defer_meshes = 0;
        {
            DexLoadStats ls;
            dexmodel_load_stats(&ls);
            colo_log("mapbg: the title's cast: %d up in %d ms (textures %d in %.0f ms, programs %d of %d compiled in %.0f ms)\n", i,
                     (int)(SDL_GetTicks64() - up), ls.textures, ls.tex_ms, ls.compiled, ls.programs, ls.prog_ms);
        }
        if (m->m) { dexmodel_bounds(m->m, m->lo, m->hi); dexmodel_reach(m->m, m->rlo, m->rhi); m->right = (float)cast.what[i]; m->metres = cast.metres[i]; m->what = cast.what[i]; }
        else colo_log("mapbg: the title's cast: %s\n", why);
        cast.nnext++;
        return 1;
    }
    int kept = 0;   /* (one that didn't load is left out) */
    for (int i = 0; i < cast.nnext; i++) if (cast.next[i].m) cast.next[kept++] = cast.next[i];
    const int hero_ok = cast.nnext > 0 && cast.next[0].m && cast.next[0].right == -1;
    cast.nnext = kept; cast.np = 0; cast.loading = 0;
    free(cast.hero_alt); cast.hero_alt = NULL;
    free(cast.stand); cast.stand = NULL;
    memset(cast.kept, 0, sizeof cast.kept);
    if (cast.party && !hero_ok) { cast_drop_but(cast.next, &cast.nnext, cast.now, cast.n); return 1; }
    cast_arrange(cast.next, kept, cast.party, pl);
    cast_drop_but(cast.now, &cast.n, cast.next, kept);
    memcpy(cast.now, cast.next, sizeof cast.now); cast.n = kept;
    memset(cast.next, 0, sizeof cast.next); cast.nnext = 0;
    cast.now_party = cast.party;
    cast.key_now = cast.hero_key;
    colo_log("mapbg: the title's cast is up (%d)%s\n", kept, bg.mode == BG_STILL ? ", on a still place" : "");
    return 1;
}

void mapbg_party(const char* save)
{
    if (!save || !strcmp(save, cast.save)) return;
    snprintf(cast.save, sizeof cast.save, "%s", save);
    cast.stamp = -1; cast.checked = 0;   /* (read at the next poll) */
}
void mapbg_generations(const char* folder)
{
    if (!folder) folder = "";
    if (!strcmp(folder, gens_dir)) return;
    snprintf(gens_dir, sizeof gens_dir, "%s", folder);
    for (int k = 0; k < 2; k++) { cast_[k].stamp = -1; cast_[k].checked = 0; }   /* (a save's cast made again at its next poll) */
}
int mapbg_cast_members(int* what, int max)
{
    if (cast.on || cast.loading) return -1;
    for (int i = 0; i < cast.n && i < max; i++) what[i] = cast.now[i].what;
    return cast.n;
}
void mapbg_party_test(const int* national, int n)
{
    cast.nforced = n;
    if (n > 0) memcpy(cast.forced, national, sizeof(int) * (size_t)(n < TB_PARTY ? n : TB_PARTY));
    if (bg.state == S_UP) cast_start();
}

void mapbg_hero(const MapbgHeroMaker* make, const void* spec, size_t n)
{
    if (!make || n > MAPBG_HERO_SPEC) { memset(&cast.hero_mk, 0, sizeof cast.hero_mk); cast.hero_n = 0; return; }
    cast.hero_mk = *make;
    if (n != cast.hero_n || memcmp(spec, cast.hero_spec, n)) { memcpy(cast.hero_spec, spec, n); cast.hero_n = n; }
}
int mapbg_hero_shown(unsigned long long* key)
{
    if (key) *key = cast.key_now;
    return !cast.on && !cast.loading && cast.n > 0;
}

void mapbg_title(void) { bg.want_title = 1; }
int mapbg_cast(void) { return !cast.on && !cast.loading && cast.n > 0; }
int mapbg_revealed(void) { return bg.mode == BG_OFF || bg.state == S_FAILED || (bg.state == S_UP && bg.revealed); }
int mapbg_coming(void) { return bg.mode != BG_OFF && bg.state != S_FAILED; }
int mapbg_up(int xd) { return bg.mode != BG_OFF && bg.state == S_UP && bg.xd == (xd != 0); }

int mapbg_draw(SDL_Renderer* ren, int xd, const char* iso, const char* dir, double now, int dark, float px)
{
    part_step(offscreen ? "other: before" : "place: before");   /* (the caller's work up to here: the other's party and hero, mapbg_prepare) */
    xd = xd != 0;
    const int title = bg.want_title;
    bg.want_title = 0;
    if (!offscreen) showing_black = !bg.revealed;
    if (bg.mode < 0) bg.mode = read_mode(dir);
    if (bg.mode == BG_OFF || !iso || !iso[0]) return 0;
    if (bg.state != S_IDLE && (bg.xd != xd || strcmp(bg.iso, iso))) free_current();   /* (another game shown) */
    if (bg.state == S_IDLE) {
        bg.xd = xd; bg.quit = 0; bg.done = 0; bg.revealed = 0;
        snprintf(bg.iso, sizeof bg.iso, "%s", iso);
        snprintf(bg.dir, sizeof bg.dir, "%s", dir);
        bg.title = bg.title_to = title ? 1.0f : 0.0f;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 512 * 1024);
        bg.thread_on = pthread_create(&bg.thread, &a, reader, (void*)(intptr_t)shown_slot) == 0;
        pthread_attr_destroy(&a);
        bg.state = bg.thread_on ? S_READING : S_FAILED;
        return 0;
    }
    if (bg.state == S_READING) {
        if (!__atomic_load_n(&bg.done, __ATOMIC_ACQUIRE)) return 0;
        pthread_join(bg.thread, NULL);
        bg.thread_on = 0;
        bg.state = bg.nsets ? S_UPLOAD : S_FAILED;
        if (!bg.nsets) colo_log("mapbg: no background: %s\n", bg.why);
        return 0;
    }
    if (bg.state == S_UPLOAD) {   /* one part a frame (its textures and shaders need this thread), its mesh buffers a share a frame, then the Pokémon */
        char why[160] = "";
        const Uint64 from = SDL_GetTicks64();
        if (bg.nmodels > 0 && !dexmodel_upload(bg.model[bg.nmodels - 1], slice_ms())) return 0;
        if (bg.next < bg.nsets) {
            const int i = bg.next++;
            dexmodel_sharp = 1;   /* (mipmaps, trilinear, anisotropic: the ground is seen flat) */
            dexmodel_defer_meshes = 1;
            DexModel* m = dexmodel_load(ren, bg.payload[i], bg.size[i], why, sizeof why);
            dexmodel_sharp = 0; dexmodel_defer_meshes = 0;
            bg.payload[i] = NULL;   /* (the model's now, or freed) */
            /* the fence before the lab (two meshes of the map's seventh part) and its shadow (two of the fifth) */
            if (xd && i == 4) { dexmodel_hide(m, 2); dexmodel_hide(m, 3); }
            if (xd && i == 6) { dexmodel_hide(m, 234); dexmodel_hide(m, 239); }
            if (m) bg.model[bg.nmodels++] = m;
            else colo_log("mapbg: part %d: %s\n", i, why);
        } else {
            bg.cground = ground_at(PLACES[xd].title.tx, PLACES[xd].title.tz);
            drop_payloads();
            if (!cast.save[0] || cast.nforced >= 0) cast_start();   /* (with a save: the first poll starts it) */
            bg.state = bg.nmodels ? S_UP : S_FAILED;
            bg.since = bg.up_at = now; bg.revealed = 0; bg.warm = 0;
        }
        if (bg.state == S_UPLOAD) {
            DexLoadStats ls;
            dexmodel_load_stats(&ls);
            colo_log("mapbg: part %d up in %d ms (textures %d in %.0f ms, programs %d of %d compiled in %.0f ms, meshes %.0f ms)\n", bg.next - 1,
                     (int)(SDL_GetTicks64() - from), ls.textures, ls.tex_ms, ls.compiled, ls.programs, ls.prog_ms, ls.mesh_ms);
        }
        return 0;
    }
    if (bg.state != S_UP) return 0;

    /* ---- the camera: eased over to the title's shot or back */
    const Place* pl = &PLACES[xd];
    if (!offscreen && !bg.seen) { bg.seen = 1; bg.since = now - 0.5; }   /* (first on the screen: moving, but from its start) */
    const float dt = bg.last > 0 ? (float)fmin(0.1, now - bg.last) : 0;
    bg.last = now;
    if (!offscreen) {   /* the screen's real rate with the place up, and where a frame's time went, every 600 frames */
        static float sum, worst; static int frames, late;
        if (dt > 0) { sum += dt; frames++; late += dt > 0.020f; if (dt > worst) worst = dt; }
        /* why: which frames are late, with their time, so a slow one lines up with what the log says beside it (a game
         * switch, a load) instead of only the count every 600 frames */
        static int told;
        if (dt > 0.034f && told < 8) { told++; colo_log("mapbg: a late frame: %.0f ms (%.1f s after the place came up)\n", dt * 1000, now - bg.since); }
        if (frames == 600) {
            DexStats ds;
            dexmodel_stats(&ds);
            const int r = ds.renders > 0 ? ds.renders : 1;
            char gpu[160] = "not measured";
            if (ds.gpu_n) snprintf(gpu, sizeof gpu, "%.2f ms (clear %.2f, depth pre-pass %.2f, solid %.2f, see-through %.2f, shadows %.2f)", ds.gpu_ms / ds.gpu_n,
                                   ds.gpu_part_ms[0] / ds.gpu_n, ds.gpu_part_ms[1] / ds.gpu_n, ds.gpu_part_ms[2] / ds.gpu_n, ds.gpu_part_ms[3] / ds.gpu_n,
                                   ds.gpu_part_ms[4] / ds.gpu_n);
            colo_log("mapbg: %.1f fps, %d of 600 frames late, worst %.0f ms\n", frames / sum, late, worst * 1000);
            /* the main thread per drawn place: SDL's queue before it, moving vertices, the meshes' GL calls, the shadows'; the
             * GPU's time for it (timer query) */
            colo_log("mapbg: a frame: place %dx%d, %.2f ms (flush %.2f, skin %.2f, draw %.2f, shadows %.2f; %d draws, %lld vertices moved), gpu %s\n",
                     bg.tw, bg.th, bg.costs ? bg.cost / bg.costs : 0.0, ds.flush_ms / r, ds.skin_ms / r, ds.draw_ms / r, ds.shadow_ms / r, ds.draws / r, ds.verts / r,
                     gpu);
            /* why: the moved meshes' buffer uploads (dexmodel.c send_moved: how many took a new gldk memory block), the meshes
             * culled off the view (dexmodel.c box_outside) and the whole
             * frame's 2D side (lgfx: flushes, draw calls, vertices over these 600 frames), so the title's cost can be split
             * on the console. Log only. */
            char twod[160] = "";
#ifdef LGFX_REMAP_H
            const LgfxStats ls = lgfx_TakeStats(ren);
            if (ls.frames) snprintf(twod, sizeof twod, ", lgfx %.1f flushes, %.1f draws, %.0f vertices a frame over %u frames", ls.flushes / (double)ls.frames, ls.draws / (double)ls.frames, ls.vertices / (double)ls.frames, ls.frames);
            else snprintf(twod, sizeof twod, ", lgfx %u flushes, %u draws, %u vertices (no present)", ls.flushes, ls.draws, ls.vertices);   /* (the PC test) */
#endif
            colo_log("mapbg: uploads %.1f a render (%.1f KiB, %.1f new blocks), %.1f meshes culled, %.1f depth pre-pass draws%s\n", ds.uploads / (double)r, ds.upload_bytes / 1024.0 / r, ds.fresh / (double)r, ds.culled / (double)r, ds.zdraws / (double)r, twod);
            bg.cost = 0; bg.costs = 0;
            sum = worst = 0; frames = late = 0; told = 0;
        }
    }
    bg.title_to = title ? 1.0f : 0.0f;
    title_pulled += (title_pull - title_pulled) * fminf(1, dt * 3);
    const float step = dt / 2.4f;   /* 2.4 s for the move */
    bg.title = bg.title < bg.title_to ? fminf(bg.title_to, bg.title + step) : fmaxf(bg.title_to, bg.title - step);
    const float k = ease(bg.title);
    float eye[3], at[3], view[16], proj[16];
    camera(pl, k, bg.mode == BG_STILL ? 0 : now - bg.since, eye, at);
    look_at(view, eye, at);
    projection(proj, sqrtf((eye[0] - at[0]) * (eye[0] - at[0]) + (eye[1] - at[1]) * (eye[1] - at[1]) + (eye[2] - at[2]) * (eye[2] - at[2])));

    /* ---- the place */
    DexActor parts[MAX_SETS + CAST_MAX];
    for (int i = 0; i < bg.nmodels; i++) {
        memset(&parts[i], 0, sizeof parts[i]);
        parts[i].m = bg.model[i];
        parts[i].place[0] = parts[i].place[5] = parts[i].place[10] = parts[i].place[15] = 1;
        parts[i].seconds = fmod(now - bg.since, 119.0 / 30);   /* (the ball's clip: one of its three waves, without the rests between) */
    }
    const int moving = bg.title != bg.title_to;
    const int still = bg.mode == BG_STILL;
    /* The cast's uploads (one model a frame, tens of ms each on the console) were polled only in frames the place was
     * drawn, and their time counted as the place's: the first 240 frames' average went over 24 ms on the console with
     * Colosseum, the place turned still, a still place never polled again, so the title stayed without its Pokémon
     * (and unmoving) until the camera moved to the menu. Now: polled every frame, a frame that uploaded is not
     * measured, and a new cast is drawn even on a still place. */
    const float super = bg.title_to >= 0.5f ? title_super() : SUPER_MENU;
    const int w = (int)(1280 * px * super), h = (int)(720 * px * super);
    if (bg.tw != w || bg.th != h) bg.drawn30 = -1;   /* (a new picture: drawn before it is kept) */
    if (!target(ren, &bg.tex, &bg.tw, &bg.th, w, h)) return 0;
    /* why: the place's first render made every texture image and sent every mesh in one frame: the other game's title took
     * 229 ms of a frame on the console (2026-12-22, run A2). Its meshes are drawn once beforehand, a frame's share at a time
     * (dexmodel_warm; all at once while the screen is black, slice_ms), and the place is drawn for real (and revealed) once
     * all are warm. Then the cast's members the same way (cast_poll). */
    part_step(offscreen ? "other: setup" : "place: setup");
    int place_cold = 0;
    {
        const Uint64 w0 = SDL_GetPerformanceCounter();
        const double budget = slice_ms();
        for (int i = 0; i < bg.nmodels && !place_cold; i++) {
            if (dexmodel_cold(bg.model[i]) <= 0) continue;
            const double used = (SDL_GetPerformanceCounter() - w0) * 1000.0 / SDL_GetPerformanceFrequency();
            if (used >= budget || !dexmodel_warm(ren, bg.tex, w, h, view, proj, bg.model[i], budget - used)) place_cold = 1;
        }
    }
    part_step(offscreen ? "other: warm" : "place: warm");
    const WarmTo wt = {bg.tex, w, h, view, proj};
    const int cast_busy = cast_poll(ren, pl, place_cold ? NULL : &wt);
    part_step(offscreen ? "other: cast" : "place: cast");
    if (cast_busy || place_cold) bg.still_made = 0;
    const int offscreen_idle = offscreen && (cast.on || cast.loading);   /* (made off the screen: drawn only once its cast is in, to compile) */
    /* why: behind a menu page (dexmodel_lerp 0, home.h) the place moves at its motion's own 30 fps, so it is drawn only
     * when that step changes and the picture kept in bg.tex is shown in between: half its render cost while a page is open
     * (console 2026-12-23: "place: render" 5-67 ms a frame behind the Pokédex). The camera's move is drawn every frame. */
    const long step30 = (long)floor((now - bg.since) * 30);
    const int same30 = !dexmodel_lerp && !moving && bg.revealed && bg.drawn30 == step30;
    if (!same30 && (!place_cold || bg.revealed) && !offscreen_idle && (!still || !bg.still_made || moving)) {   /* (revealed by its 6 s limit: drawn whole) */   /* (live: every frame, never frozen; still only as settings.txt asks) */
        const Uint64 from = SDL_GetPerformanceCounter();
        const int nc = cast_actors(pl, now - bg.since, parts + bg.nmodels);   /* (in the menus too) */
        {   /* the shadows fall towards the title camera and to its left, where they show (fixed in the room, so they
             * don't turn as the camera moves) */
            float te[3], ta[3];
            camera(pl, 1, 0, te, ta);
            const float fx = te[0] - ta[0], fz = te[2] - ta[2], l = fmaxf(1e-3f, sqrtf(fx * fx + fz * fz));
            const float bx = fx / l, bz = fz / l, rx = bz, rz = -bx;   /* towards the camera, and its right */
            dexmodel_shadows(bg.nmodels, cast_floor, bx * 0.45f - rx * 0.55f, bz * 0.45f - rz * 0.55f);
        }
        const int drew = dexmodel_draw_scene(ren, bg.tex, w, h, view, proj, parts, bg.nmodels + nc);
        bg.drawn30 = drew ? step30 : -1;
        part_step(offscreen ? "other: render" : "place: render");
        if (!drew) return 0;
        bg.still_made = !moving && !dexmodel_waiting();   /* (a part still compiling: drawn again until it is in) */
        if (!cast_busy) { bg.cost += (SDL_GetPerformanceCounter() - from) * 1000.0 / SDL_GetPerformanceFrequency(); bg.costs++; }
        /* (It used to turn to every second frame over 6 ms, and to a frozen picture over 24: the console's title froze. Its
         * cost is now in the log above, part by part, and goes down at its causes.) */
    }
    if (!bg.revealed) {   /* (unseen until the cast is read, loaded and compiled; 6 s at most. Its clock runs meanwhile: the
                           * camera's swing and the Pokémon move already when it fades in; it used to start at the reveal) */
        if (!((cast.on || cast.loading || place_cold || dexmodel_waiting() || (hold_reveal && !offscreen)) && now - bg.up_at < (hold_reveal ? 9 : 6))) { bg.revealed = 1; bg.shown = now; if (!offscreen) showing_black = 0; }
    } else if (bg.warm < 1000) bg.warm++;
    if (offscreen) return 1;   /* (mapbg_prepare: made and moving, not shown) */
    const float in = bg.revealed ? ease((float)(now - bg.shown) / 0.8f) : 0;
    SDL_SetTextureAlphaMod(bg.tex, (Uint8)(255 * in));
    if (still && !moving) {   /* the picture pans and breathes a little instead */
        const float t = (float)fmod((now - bg.since) * 6.2831853 / 40, 6.2831853), z = 1.04f + 0.03f * sinf(t);
        const float ww = 1280 * z, hh = 720 * z;
        SDL_RenderCopyF(ren, bg.tex, NULL, &(SDL_FRect){640 - ww / 2 + 18 * sinf(t * 0.5f), 360 - hh / 2, ww, hh});
    } else SDL_RenderCopyF(ren, bg.tex, NULL, &(SDL_FRect){0, 0, 1280, 720});

    /* ---- the title's Pokémon, faded with the move */


    /* ---- the tint: the menus' text reads over it in both skins; the title keeps it clear but for its foot */
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    const Uint8 c = dark ? 8 : 250, menu = (Uint8)((dark ? 105 : 120) * (1 - k) * in);   /* (the menus' cards carry the text; this only quiets the place) */
    if (menu) { SDL_SetRenderDrawColor(ren, c, c, dark ? 16 : 252, menu); SDL_RenderFillRectF(ren, &(SDL_FRect){0, 0, 1280, 720}); }
    if (k > 0.01f) {   /* the title: darker toward its top (the logo) and its foot (the prompt) */
        SDL_Vertex v[8];
        const Uint8 a = (Uint8)(90 * k * in);
        const SDL_Color e = {0, 0, 0, a}, z = {0, 0, 0, 0};
        v[0] = (SDL_Vertex){{0, 0}, e, {0, 0}}; v[1] = (SDL_Vertex){{1280, 0}, e, {0, 0}};
        v[2] = (SDL_Vertex){{0, 200}, z, {0, 0}}; v[3] = (SDL_Vertex){{1280, 200}, z, {0, 0}};
        v[4] = (SDL_Vertex){{0, 560}, z, {0, 0}}; v[5] = (SDL_Vertex){{1280, 560}, z, {0, 0}};
        v[6] = (SDL_Vertex){{0, 720}, e, {0, 0}}; v[7] = (SDL_Vertex){{1280, 720}, e, {0, 0}};
        const int idx[12] = {0, 1, 2, 1, 3, 2, 4, 5, 6, 5, 7, 6};
        SDL_RenderGeometry(ren, NULL, v, 8, idx, 12);
    }
    return 1;
}
