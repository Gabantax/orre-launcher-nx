/* The Pokédex page: a handheld dex device (number list, a large 3D stage, info screen). Its Pokémon are the disc's (dx,
 * dx_load in launcher.c) and, when the SD card has the later generations (ORRE_DIR/generations/, sd-extras.js), theirs
 * and every form those files hold (dexpacks.c). One translation unit with launcher.c, included after dx_load / dx_sprite.
 *
 * Which file: the one the game's settings choose decides what a Pokémon is and whether it is in the game; the fullest one
 * on the card adds the rest and, when the chosen one has none, the 3D models. A worker indexes the files and reads each
 * later model and sprite from them, one job at a time, so no frame waits for the SD card. */
#include "dexpacks.h"
#include "dexsearch.h"   /* the search and sort (pure; model/) */

enum { DP_MAX = 1100, DP_LOOKS = 1600, DP_EVOS = 1600, DP_NATIONAL = 1200 };

/* one look of a Pokémon: itself or a form. pack: which file holds its model / sprite (-1: the disc's own) */
typedef struct {
    DexMon m;
    int form, next, pack, spack;
    DexBlob model, sprite, shiny_model, shiny_sprite;
    char label[40];
    unsigned char has_row, in_game, plain;   /* plain: its shiny filter changes nothing (known once its shiny model was made) */
} DpLook;
typedef struct { int look, evo, nevo; unsigned char later, bad; SDL_Texture* tex; int inches, tenths; } DpEnt;   /* look: its first; inches, tenths: the search's (dp_keys) */

static DpEnt dp[DP_MAX];
static DpLook* dp_look;
static DexEvo dp_evo[DP_EVOS];
static int dp_n, dp_nlook, dp_nevo, dp_later;
static int dp_of[DP_NATIONAL];            /* national -> entry + 1 */
static DexPacks dp_pk[2];                 /* 0: the fullest file, 1: the chosen one (when another) */
static int dp_chosen = -1;                /* which of dp_pk the settings choose; -1: none */
static char dp_path[2][300], dp_chosen_path[300], dp_why[200];
static int dp_state;                      /* 0 nothing built, 1 reading the files, 2 done */

static int dp_filter, dp_view[DP_MAX], dp_vn, dp_sel, dp_first, dp_rows, dp_form;   /* dp_form: the chosen entry's look, from 0 */
static int dp_sel_national, dp_nf_was;
static DexQuery dq;          /* the search (the panel: dq_open) */
static int dq_open, dq_row, dq_btn, dq_focus_was, dq_refind;   /* dq_refind: the National number to keep chosen (dq_changed) */
static DexModel* dp_model;
static int dp_model_key = -1, dp_model_failed, dp_want = -1, dp_asked, dp_motion, dp_motion_key = -1;
static char dp_model_why[160];
static int dp_shiny;         /* the Shiny switch: stays on from one Pokémon to the next, as the PC's */
static struct { int look; SDL_Texture* tex; } dp_shiny_pic;   /* the shiny look's sprite, the shown one's only (look: from 1; tex NULL: it has none) */
static ModelStage dx_stage = MODEL_STAGE;
static float dp_yaw = -0.45f, dp_pitch = 0.12f, dp_zoom = 1, dp_zoom_shown = 1, dp_pinch;

/* ---------------------------------------------------------------- the worker */
static struct {
    pthread_t th;
    int on, done, kind, quit, ok, key;    /* kind: 1 the files, 2 a model, 3 a sprite, 4 a model from the disc, 5 a model saved */
    int national, motion;                 /* (kind 4: which, and 0 standing, 1 walking, 2 running) */
    int shiny, plain;                     /* (kinds 4 and 5: the shiny look; made: its filter changes nothing) */
    char label[96], saved[160];           /* (kind 5: what the message calls it; the file's name) */
    double ms;                            /* (kinds 2 and 4: the read and the bake, on the worker) */
    char path[2][300], why[200];
    DexPacks pk[2];
    DexBlob blob;
    unsigned char* data; size_t size; int w, h;
    float aspect, share; DexFit fit;      /* (kinds 2 and 4: the model framed for this view too, dexmodel_fit_payload) */
} dp_job;

/* ---- Save model (the PC's src/model-file.js): a disc Pokémon's archive byte for byte under its own name, a generations
 * file's model as a .pkx named as the page calls it */
#define DP_SAVED ORRE_DIR "/saved-models"
/* madeModelName, without the .pkx: the characters a file name can't have as one space, 80 characters at most */
static void dp_file_name(const char* label, char* out, size_t n)
{
    size_t o = 0;
    int chars = 0, space = 0;
    for (const char* c = label; *c && chars < 80; c++) {
        const unsigned char u = (unsigned char)*c;
        if (u <= ' ' || strchr("\\/:*?\"<>|", u)) { space = o > 0; continue; }
        if ((u & 0xc0) != 0x80) {   /* (a character begins) */
            const size_t need = u < 0x80 ? 1 : u < 0xe0 ? 2 : u < 0xf0 ? 3 : 4;
            if (chars + space >= 80 || o + space + need >= n) break;
            if (space) { out[o++] = ' '; chars++; }
            space = 0; chars++;
        }
        out[o++] = (char)u;
    }
    out[o] = 0;
    if (!o) snprintf(out, n, "model");
}
/* writes the file under its name, or "name (2).ext" and so on when there is one already; name: the one it got */
static int dp_save_file(char* name, size_t nn, const unsigned char* data, size_t size)
{
    char base[160], path[400];
    mkdir(DP_SAVED, 0777);
    snprintf(base, sizeof base, "%s", name);
    char* ext = strrchr(base, '.');
    const char* tail = strrchr(name, '.');
    char kind[16]; snprintf(kind, sizeof kind, "%s", tail ? tail : "");
    if (ext) *ext = 0;
    struct stat st;
    for (int k = 1; k < 1000; k++) {
        if (k > 1) snprintf(name, nn, "%s (%d)%s", base, k, kind);
        snprintf(path, sizeof path, DP_SAVED "/%s", name);
        if (stat(path, &st)) return fs_write_atomic(path, data, size);
    }
    return 0;
}

static void* dp_worker(void* arg)
{
    (void)arg;
#ifdef __SWITCH__
    /* why: the worker started on the launcher's own core at its priority: a model's read and bake (28-643 ms, console
     * 2026-12-23) ran in turns with the drawing. On core 1 below it, as model/mapbg.c's reader. */
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1u << 1);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x30);
#endif
    dp_job.ok = 0;
    const Uint64 t0 = SDL_GetPerformanceCounter();
    if (dp_job.kind == 1) {
        for (int i = 0; i < 2; i++) if (dp_job.path[i][0]) {
            if (dexpacks_open(&dp_job.pk[i], dp_job.path[i], &dp_job.quit, dp_job.why, sizeof dp_job.why)) dp_job.ok = 1;
            else colo_log("launcher: the Pokédex: %s: %s\n", dp_job.path[i], dp_job.why);
        }
    } else if (dp_job.kind == 5) {
        unsigned char* d;
        size_t n = dp_job.blob.len;
        if (dp_job.path[0][0]) {
            DexPacks file;
            memset(&file, 0, sizeof file);
            snprintf(file.path, sizeof file.path, "%s", dp_job.path[0]);
            d = dexpacks_blob(&file, dp_job.blob);
            if (!d) snprintf(dp_job.why, sizeof dp_job.why, TRF("the generations file can't be read"));
            char name[140];
            dp_file_name(dp_job.label, name, sizeof name);
            snprintf(dp_job.saved, sizeof dp_job.saved, "%s.pkx", name);
        } else {
            dexdisc_shiny = dp_job.shiny;
            d = dexdisc_model_archive(dx_disc, dp_job.national, dp_job.saved, sizeof dp_job.saved, &n, dp_job.why, sizeof dp_job.why);
            dexdisc_shiny = 0;
        }
        if (d && !(dp_job.ok = dp_save_file(dp_job.saved, sizeof dp_job.saved, d, n))) snprintf(dp_job.why, sizeof dp_job.why, "%s", TR("is the SD card full?"));
        free(d);
    } else if (dp_job.kind == 4) {   /* (disc_read locks the file: the page reads sprites from it meanwhile) */
        dexdisc_shiny = dp_job.shiny;
        dp_job.data = dp_job.motion ? dexdisc_model_walk(dx_disc, dp_job.national, dx_walks, dp_job.motion == 2, &dp_job.size, dp_job.why, sizeof dp_job.why)
                                    : dexdisc_model(dx_disc, dp_job.national, &dp_job.size, dp_job.why, sizeof dp_job.why);
        dexdisc_shiny = 0;
        dp_job.plain = dexhsd_shiny_plain;
        dp_job.ok = dp_job.data != NULL;
    } else {
        DexPacks file;
        memset(&file, 0, sizeof file);
        snprintf(file.path, sizeof file.path, "%s", dp_job.path[0]);
        unsigned char* d = dexpacks_blob(&file, dp_job.blob);
        if (!d) snprintf(dp_job.why, sizeof dp_job.why, TRF("the generations file can't be read"));
        else if (dp_job.kind == 2) {
            dp_job.data = dexhsd_payload(d, dp_job.blob.len, &dp_job.size, dp_job.why, sizeof dp_job.why);
            dp_job.ok = dp_job.data != NULL;
        } else {
            dp_job.data = dexgx_standalone(d, dp_job.blob.len, &dp_job.w, &dp_job.h);
            dp_job.ok = dp_job.data != NULL;
        }
        free(d);
    }
    dp_job.fit.ok = 0;
    if ((dp_job.kind == 2 || dp_job.kind == 4) && dp_job.ok && dp_job.aspect > 0) dexmodel_fit_payload(dp_job.data, dp_job.size, dp_job.aspect, dp_job.share, &dp_job.fit);
    dp_job.ms = (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
    __atomic_store_n(&dp_job.done, 1, __ATOMIC_RELEASE);
    return NULL;
}
static int dp_start(int kind)
{
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);
    dp_job.kind = kind; dp_job.plain = 0; dp_job.done = 0; dp_job.quit = 0; dp_job.data = NULL;
    dp_job.on = pthread_create(&dp_job.th, &a, dp_worker, NULL) == 0;
    pthread_attr_destroy(&a);
    return dp_job.on;
}
/* Models read ahead: the worker's results for looks other than the shown one (the entries beside it, read while
 * nothing else is asked for, and one the player moved on from before it was done), kept as the worker made them (the
 * payload and its framing: main memory only, nothing on the GPU), so a step to one shows it in the same frame.
 * why: a model came 38-240 ms after its entry was chosen, 23-185 ms of it the worker's read and bake (console
 * 2026-12-23, build d6ab61c6). */
#define DP_PRE 4
#define DP_PRE_MOST (16u << 20)   /* (a payload larger than this is not kept) */
static struct { int key; unsigned char* data; size_t size; DexFit fit; unsigned used; } dp_pre[DP_PRE];
static unsigned dp_pre_clock;
static int dp_pre_bad[8], dp_pre_nbad;   /* looks whose model could not be read ahead: not asked for again */
static float dp_aspect;   /* the stage's shape (dp_draw_stage), for the worker's framing; 0 until the page was drawn */
static void dp_pre_clear(void)
{
    for (int i = 0; i < DP_PRE; i++) { free(dp_pre[i].data); dp_pre[i].data = NULL; }
    dp_pre_nbad = 0;
}
static int dp_pre_is_bad(int key)
{
    for (int i = 0; i < dp_pre_nbad && i < 8; i++) if (dp_pre_bad[i] == key) return 1;
    return 0;
}
static int dp_pre_find(int key)
{
    for (int i = 0; i < DP_PRE; i++) if (dp_pre[i].data && dp_pre[i].key == key) return i;
    return -1;
}
/* keeps a result (it is the cache's now), in place of the one used longest ago */
static void dp_pre_keep(int key, unsigned char* data, size_t size, const DexFit* fit)
{
    if (size > DP_PRE_MOST || dp_pre_find(key) >= 0) { free(data); return; }
    int at = 0;
    for (int i = 0; i < DP_PRE; i++) {
        if (!dp_pre[i].data) { at = i; break; }
        if (dp_pre[i].used < dp_pre[at].used) at = i;
    }
    free(dp_pre[at].data);
    dp_pre[at].key = key; dp_pre[at].data = data; dp_pre[at].size = size; dp_pre[at].fit = *fit; dp_pre[at].used = ++dp_pre_clock;
}

/* Stops and joins the worker, and drops what it made: launcher_stop_workers (the NRO's end) and every reset. */
static void dp_stop(void)
{
    dp_pre_clear();
    if (!dp_job.on) return;
    __atomic_store_n(&dp_job.quit, 1, __ATOMIC_RELEASE);
    pthread_join(dp_job.th, NULL);
    dp_job.on = 0;
    free(dp_job.data); dp_job.data = NULL;
    dexpacks_close(&dp_job.pk[0]); dexpacks_close(&dp_job.pk[1]);
}

static int dc_key;            /* the cry kept (crypage.h), 0: none */
static void dex_cry_stop(void);
static int dp_fitted;   /* the model is framed (dexmodel_fit) */
static Uint64 dp_model_asked;   /* when the shown model was asked for (0: its time logged) */
/* (the shown model's way to the screen, ms after it was asked for: taken from the worker, uploaded, framed, its programs
 * done; the frames that uploaded and the longest; logged with "shown": which part holds a model back) */
static struct { double taken, up, fit, ready, up_most; int up_frames; } dp_ph;
static double dp_since_asked(void) { return dp_model_asked ? (double)(SDL_GetPerformanceCounter() - dp_model_asked) * 1000.0 / (double)SDL_GetPerformanceFrequency() : 0; }
static DexFit dp_fit_from; static int dp_fit_given;   /* the shown model's framing came from the worker, made for that view */
static void dp_model_drop(void)
{
    dp_fitted = 0; dp_fit_given = 0;
    memset(&dp_ph, 0, sizeof dp_ph);
    if (dp_model) dexmodel_free(dp_model);
    dp_model = NULL; dp_model_key = -1; dp_model_failed = 0;
}
static struct { int on, national, shiny; char path[300], label[96]; DexBlob blob; } dp_save;   /* asked for: the worker's next job (dp_update) */
static void dp_shiny_pic_drop(void)
{
    if (dp_shiny_pic.tex) SDL_DestroyTexture(dp_shiny_pic.tex);
    dp_shiny_pic.tex = NULL; dp_shiny_pic.look = 0;
}
/* Gives the page's list back (dx_free: another game, the launcher's end). */
static void dx_model_free(void)
{
    dp_stop();
    dex_cry_stop();
    dp_model_drop();
    for (int i = 0; i < dp_n; i++) if (dp[i].tex) SDL_DestroyTexture(dp[i].tex);
    free(dp_look); dp_look = NULL;
    dexpacks_close(&dp_pk[0]); dexpacks_close(&dp_pk[1]);
    memset(dp, 0, sizeof dp);
    dp_n = dp_nlook = dp_nevo = dp_later = 0;
    dp_vn = dp_sel = dp_first = dp_form = dp_sel_national = dp_nf_was = 0;
    dp_shiny_pic_drop(); dp_save.on = 0;
    dp_state = 0; dp_chosen = -1; dp_want = -1; dp_path[0][0] = dp_path[1][0] = dp_chosen_path[0] = dp_why[0] = 0;
}

/* ---------------------------------------------------------------- the list, from the disc and the files */

/* the later abilities' names: the port's own tables (host/gen4.c's texts, by message number) */
#include "gen6_abilities.h"
static const struct { unsigned msg; const char* text; } DP_ABILITY[] = {
#include "gen4_abilities.h"
    G6_ABILITY_TEXTS
};
static void dp_ability(int a, char* out, size_t n)
{
    out[0] = 0;
    if (!a) return;
    if (a < 78) { snprintf(out, n, "%s", dexdisc_ability(dx_disc, a)); return; }
    const unsigned msg = (a >= 125 ? 0x700u : 0x100u) + (unsigned)a;
    for (size_t i = 0; i < sizeof DP_ABILITY / sizeof *DP_ABILITY; i++) if (DP_ABILITY[i].msg == msg) {
        int start = 1;
        size_t k = 0;
        for (const char* c = DP_ABILITY[i].text; *c && k + 1 < n; c++) {
            out[k++] = !start && *c >= 'A' && *c <= 'Z' ? (char)(*c + 32) : *c;
            start = *c == ' ' || *c == '-';
        }
        out[k] = 0;
        return;
    }
    snprintf(out, n, TRF("Ability %d"), a);
}

static const char* dp_type_name(int t)
{
    static const char* const T[19] = {"Normal", "Fighting", "Flying", "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel", "???", "Fire",
        "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark", "Fairy"};
    return t < 19 ? T[t] : "";
}
/* a file's row into a look */
static void dp_row(DexMon* m, const DexPackMon* p)
{
    snprintf(m->types[0], sizeof m->types[0], "%s", dp_type_name(p->types[0]));
    snprintf(m->types[1], sizeof m->types[1], "%s", p->types[1] == p->types[0] ? "" : dp_type_name(p->types[1]));
    for (int k = 0; k < 6; k++) m->stats[k] = (short)p->stats[k];
    if (p->height) snprintf(m->height, sizeof m->height, "%u'%02u\"", p->height / 100u, p->height % 100u); else strcpy(m->height, "—");
    if (p->weight) snprintf(m->weight, sizeof m->weight, TRF("%u.%u lbs"), p->weight / 10u, p->weight % 10u); else strcpy(m->weight, "—");
    char a[2][24];
    dp_ability(p->abilities[0], a[0], sizeof a[0]);
    dp_ability(p->abilities[1], a[1], sizeof a[1]);
    const int two = a[1][0] && strcmp(a[0], a[1]);
    snprintf(m->abilities, sizeof m->abilities, "%s%s%s", a[0][0] ? a[0] : "—", two ? "/" : "", two ? a[1] : "");
    dl_apply(DL_ABILITY, m->abilities, sizeof m->abilities);   /* (the menu language's, those the pack has: Gen 3's) */
}

static int dp_new_look(void)
{
    if (dp_nlook >= DP_LOOKS) return -1;
    memset(&dp_look[dp_nlook], 0, sizeof *dp_look);
    dp_look[dp_nlook].next = -1; dp_look[dp_nlook].pack = dp_look[dp_nlook].spack = -1;
    return dp_nlook++;
}
/* a new entry for a National number that isn't on the disc */
static DpEnt* dp_entry(int national, const char* name)
{
    if (national <= 0 || national >= DP_NATIONAL) return NULL;
    if (dp_of[national]) return &dp[dp_of[national] - 1];
    const int l = dp_n < DP_MAX ? dp_new_look() : -1;
    if (l < 0) return NULL;
    DpEnt* e = &dp[dp_n++];
    memset(e, 0, sizeof *e);
    e->look = l; e->later = 1;
    dp_of[national] = dp_n;
    DexMon* m = &dp_look[l].m;
    m->national = national; m->locked = 1;
    snprintf(m->name, sizeof m->name, "%s", name);
    dl_apply(DL_NAME, m->name, sizeof m->name);   /* (the pack has Gen 3's only: later ones stay as the file has them) */
    return e;
}
/* an entry's look of a form number, added at the end with the first look's facts when it hasn't one */
static DpLook* dp_form_look(DpEnt* e, int form)
{
    int l = e->look;
    for (;;) {
        if (dp_look[l].form == form) return &dp_look[l];
        if (dp_look[l].next < 0) break;
        l = dp_look[l].next;
    }
    const int k = dp_new_look();
    if (k < 0) return NULL;
    dp_look[l].next = k;
    dp_look[k].m = dp_look[e->look].m;
    dp_look[k].form = form; dp_look[k].in_game = 0;
    dp_look[k].sprite = dp_look[e->look].sprite; dp_look[k].shiny_sprite = dp_look[e->look].shiny_sprite; dp_look[k].spack = dp_look[e->look].spack;
    return &dp_look[k];
}
/* the game's species number to the National one, by a file's rows, else the disc's */
static int dp_national(const DexPacks* p, int id)
{
    for (int i = 0; i < p->n; i++) if (p->mon[i].has_row && p->mon[i].id == id) return p->mon[i].national;
    for (int k = 0; k < 2; k++) if (&dp_pk[k] != p) for (int i = 0; i < dp_pk[k].n; i++)
        if (dp_pk[k].mon[i].has_row && dp_pk[k].mon[i].id == id) return dp_pk[k].mon[i].national;
    return id < 413 ? dexdisc_national(dx_disc, id) : 0;
}
static void dp_evolutions(DpEnt* e, const DexPacks* p, const DexPackEvo* ev, int n)
{
    if (dp_nevo + n > DP_EVOS) return;
    e->evo = dp_nevo; e->nevo = 0;
    for (int k = 0; k < n; k++) {
        const int into = dp_national(p, ev[k].target);
        if (!into) continue;
        DexEvo* out = &dp_evo[dp_nevo++];
        const char* note;
        memset(out, 0, sizeof *out);
        out->into = into;
        dexdisc_evolution(ev[k].method, ev[k].cond, out->text, sizeof out->text, &note);
        if (note) snprintf(out->note, sizeof out->note, "%s", note);
        e->nevo++;
    }
}
/* one file into the list: chosen 1 when the game's settings play it */
static void dp_apply(int k, int chosen)
{
    const DexPacks* p = &dp_pk[k];
    for (int i = 0; i < p->n; i++) {   /* the Pokémon, then forms with rows of their own */
        const DexPackMon* s = &p->mon[i];
        if (!s->has_row || s->base) continue;
        DpEnt* e = dp_entry(s->national, s->name);
        if (!e || !e->later) continue;
        DpLook* l = &dp_look[e->look];
        dp_row(&l->m, s);
        l->has_row = 1; l->in_game |= chosen; if (chosen) l->m.locked = 0;
        if (s->model.len) { l->model = s->model; l->shiny_model = s->shiny_model; l->pack = k; }
        if (s->sprite.len) { l->sprite = s->sprite; l->shiny_sprite = s->shiny_sprite; l->spack = k; }
        dp_evolutions(e, p, s->evo, s->nevo);
    }
    for (int i = 0; i < p->n; i++) {
        const DexPackMon* s = &p->mon[i];
        if (s->has_row && !s->base) continue;
        const int national = s->has_row ? s->national : dp_national(p, s->id);
        DpEnt* e = national > 0 && national < DP_NATIONAL && dp_of[national] ? &dp[dp_of[national] - 1] : NULL;
        if (!e || !s->form) continue;
        DpLook* l = dp_form_look(e, s->form);
        if (!l) continue;
        if (s->has_row) { dp_row(&l->m, s); l->has_row = 1; }
        l->in_game |= chosen;
        if (s->model.len && (s->has_row || !l->model.len || l->pack != k)) { l->model = s->model; l->shiny_model = s->shiny_model; l->pack = k; }
        if (s->sprite.len) { l->sprite = s->sprite; l->shiny_sprite = s->shiny_sprite; l->spack = k; }
        if (s->label[0]) { snprintf(l->label, sizeof l->label, "%s", s->label); dl_apply(DL_FORM, l->label, sizeof l->label); }   /* (the ROM's names: dexlang.h) */
    }
    for (int i = 0; i < p->nrow; i++) {   /* the disc's own Pokémon's evolutions as these settings have them */
        const int national = dp_national(p, p->row[i].id);
        if (national > 0 && national < DP_NATIONAL && dp_of[national] && p->row[i].nevo) dp_evolutions(&dp[dp_of[national] - 1], p, p->row[i].evo, p->row[i].nevo);
    }
}
static int dp_by_national(const void* a, const void* b)
{
    return dp_look[((const DpEnt*)a)->look].m.national - dp_look[((const DpEnt*)b)->look].m.national;
}
/* the whole list again: the disc's, then what the files add */
static unsigned dp_gen;   /* (each dp_build: dp_view_make's and the filters' counts made again) */
static void dp_build(void)
{
    dp_gen++;
    dp_shiny_pic_drop();
    for (int i = 0; i < dp_n; i++) if (dp[i].tex) SDL_DestroyTexture(dp[i].tex);
    memset(dp, 0, sizeof dp);
    memset(dp_of, 0, sizeof dp_of);
    dp_n = dp_nlook = dp_nevo = dp_later = 0;
    if (!dp_look) dp_look = malloc(DP_LOOKS * sizeof *dp_look);
    if (!dp_look) return;
    for (int i = 0; i < dx_n && dp_n < DP_MAX; i++) {
        const int l = dp_new_look();
        if (l < 0) break;
        DpEnt* e = &dp[dp_n++];
        e->look = l; e->evo = dp_nevo;
        dp_look[l].m = dx[i]; dp_look[l].has_row = dp_look[l].in_game = 1;
        for (int k = 0; k < dx[i].nevo && dp_nevo < DP_EVOS; k++, e->nevo++) dp_evo[dp_nevo++] = dx_evo[dx[i].evo + k];
        if (dx[i].national > 0 && dx[i].national < DP_NATIONAL) dp_of[dx[i].national] = dp_n;
    }
    const int disc_n = dp_n;
    for (int k = 0; k < 2; k++) if (dp_pk[k].n || dp_pk[k].nrow) dp_apply(k, k == dp_chosen);
    for (int i = disc_n; i < dp_n;) {   /* only the generations switched on in Settings */
        const int national = dp_look[dp[i].look].m.national;
        if (row_on(national <= 493 ? "generation4Pokemon" : national <= 721 ? "generation6Pokemon" : "generation7Pokemon")) i++;
        else dp[i] = dp[--dp_n];
    }
    for (int i = 0; i < disc_n; i++)   /* and of the forms only those the game has */
        for (int* link = &dp_look[dp[i].look].next; dp_chosen >= 0 && *link >= 0;)
            if (dp_look[*link].in_game) link = &dp_look[*link].next; else *link = dp_look[*link].next;
    dp_later = dp_n - disc_n;
    for (int i = disc_n; i < dp_n; i++) {
        DexMon* m = &dp_look[dp[i].look].m;
        snprintf(m->kind, sizeof m->kind, "later");
        snprintf(m->label, sizeof m->label, TRF("Generation %d"), m->national <= 493 ? 4 : m->national <= 649 ? 5 : m->national <= 721 ? 6 : 7);
        m->locked = 0;   /* (only generations switched on are listed) */
        snprintf(m->note, sizeof m->note, "%s", TR("Not on your disc: your game has it from the later generations' file."));
    }
    qsort(dp, (size_t)dp_n, sizeof *dp, dp_by_national);
    for (int i = 0; i < dp_n; i++) {   /* the search's numbers, once */
        const DexMon* m = &dp_look[dp[i].look].m;
        dp[i].inches = dq_inches(m->height); dp[i].tenths = dq_tenths(m->weight);
    }
    for (int i = 0; i < dp_n; i++) {
        const int national = dp_look[dp[i].look].m.national;
        if (national > 0 && national < DP_NATIONAL) dp_of[national] = i + 1;
        for (int l = dp_look[dp[i].look].next, k = 2; l >= 0; l = dp_look[l].next, k++) {   /* the forms' names, and their lock */
            DpLook* f = &dp_look[l];
            memcpy(f->m.kind, dp_look[dp[i].look].m.kind, sizeof f->m.kind);
            memcpy(f->m.label, dp_look[dp[i].look].m.label, sizeof f->m.label);
            if (!f->label[0]) {
                if (f->form & 0x8000) snprintf(f->label, sizeof f->label, "%s", TR("Female"));
                else snprintf(f->label, sizeof f->label, TRF("Form %d"), k);
            }
        }
        if (dp_look[dp[i].look].m.national == dp_sel_national) dp_sel = -1 - i;   /* (found again below) */
    }
}

/* the fullest generations file on the card ("" none), and the one the settings choose ("" none) */
static int dp_files_looked;   /* (dp_files: the generations folder looked through; dp_files_forget: again) */
/* the SD card's generations changed under the running launcher: only the PC test does that (dexpage_test.c reset) */
static void dp_files_forget(void) { dp_files_looked = 0; }
static void dp_files(char* full, char* chosen, size_t n)
{
    full[0] = chosen[0] = 0;
    char f[300];
    /* (only with a generation or the Fairy type chosen: the Move Relearner alone has a file of its own, no Pokémon's, which
     * generations_file would write to the card) */
    if ((atoi(row_value("battleRules")) > 3 || row_on("generation4Pokemon") || row_on("generation5Pokemon") || row_on("generation6Pokemon")
         || row_on("generation7Pokemon") || row_on("fairyType")) && generations_file(f, sizeof f) == 1) snprintf(chosen, n, "%s", f);
    /* why: this folder holds every combination's file (sd-extras.js, ~94), and a stat of each on the SD card took 125-351 ms
     * of a frame at each visit of the Pokédex (HW log 2026-12-22). Only the PC (sd-extras.js) puts files there (the launcher
     * writes the Move Relearner's alone, which this scan leaves out), so the largest is looked for once a run. */
    static char largest[300];
    if (!dp_files_looked && bl_take_gens(largest, sizeof largest)) dp_files_looked = 1;   /* (bgload.h: looked for on its thread) */
    if (!dp_files_looked) {
        dp_files_looked = 1;
        largest[0] = 0;
        DIR* d = opendir(ORRE_DIR "/generations");
        off_t most = 0;
        for (struct dirent* e; d && (e = readdir(d));) {
            const size_t l = strlen(e->d_name);
            if (l < 5 || strcmp(e->d_name + l - 4, ".bin") || (strncmp(e->d_name, "rules", 5) && strncmp(e->d_name, "pokemon", 7)) || strstr(e->d_name, "-packs")) continue;
            snprintf(f, sizeof f, ORRE_DIR "/generations/%s", e->d_name);
            struct stat st;
            if (stat(f, &st) || st.st_size < most || (st.st_size == most && largest[0] && strcmp(f, largest) > 0)) continue;
            most = st.st_size;
            snprintf(largest, sizeof largest, "%s", f);
        }
        if (d) closedir(d);
    }
    snprintf(full, n, "%s", largest);
    /* no later generation switched on: its files aren't read for the list */
    if (!row_on("generation4Pokemon") && !row_on("generation6Pokemon") && !row_on("generation7Pokemon")) snprintf(full, n, "%s", chosen);
}
/* The shown look's model from what the worker made (the payload is the model's now, or freed): its buffers follow a
 * frame's share at a time (dp_draw_stage), its framing is the worker's when it was made for this view. */
static void dp_model_take(int key, unsigned char* data, size_t size, int ok, const DexFit* fit, const char* why_not, double worker_ms)
{
    char why[200];
    snprintf(why, sizeof why, "%s", why_not ? why_not : "");
    dp_model_drop();
    dexmodel_defer_meshes = 1;   /* (its mesh buffers a frame's share at a time: dp_draw_stage) */
    const Uint64 l0 = SDL_GetPerformanceCounter();
    if (ok) dp_model = dexmodel_load(ren, data, size, why, sizeof why);
    else free(data);
    dexmodel_defer_meshes = 0;   /* (the model's now, or freed) */
    if (dp_model) {   /* (where a model's time goes: the worker's read and bake, then this frame's part) */
        DexLoadStats ls; dexmodel_load_stats(&ls);
        colo_log("launcher: the Pokédex: model %d read and made in %.0f ms (worker%s), taken in %.1f ms (pictures %d in %.1f ms, programs %d, %d compiled in %.1f ms, meshes %.1f ms)\n",
                 key, worker_ms, worker_ms < 0 ? ": read ahead" : "", (double)(SDL_GetPerformanceCounter() - l0) * 1000.0 / (double)SDL_GetPerformanceFrequency(),
                 ls.textures, ls.tex_ms, ls.programs, ls.compiled, ls.prog_ms, ls.mesh_ms);
        if (fit && fit->ok) { dexmodel_fit_set(dp_model, fit); dp_fit_from = *fit; dp_fit_given = 1; }
    }
    dp_ph.taken = dp_since_asked();
    dp_model_key = key; dp_model_failed = !dp_model;
    if (!dp_model) { snprintf(dp_model_why, sizeof dp_model_why, "%s", why); colo_log("launcher: the Pokédex: no model: %s\n", why); }
    stage_start(&dx_stage, 0);
}
/* Each frame: the list made when it isn't, the files read when the settings choose others, the worker's results taken. */
static void dp_update(void)
{
    if (dp_job.on && __atomic_load_n(&dp_job.done, __ATOMIC_ACQUIRE)) {
        pthread_join(dp_job.th, NULL);
        dp_job.on = 0;
        if (dp_job.kind == 4 && dp_job.ok && dp_job.shiny && dp_job.key / 6 < dp_nlook) dp_look[dp_job.key / 6].plain = dp_job.plain != 0;
        if (dp_job.kind == 5) {
            if (dp_job.ok) say("Saved %s's model as %s in orre-launcher/saved-models, with all its motions.", dp_job.label, dp_job.saved);
            else say("Couldn't save the model: %s", TR(dp_job.why));
            colo_log("launcher: the Pokédex: model of %s %s %s\n", dp_job.label, dp_job.ok ? "saved as" : "not saved:", dp_job.ok ? dp_job.saved : dp_job.why);
        } else if (dp_job.kind == 1) {
            for (int i = 0; i < 2; i++) { dexpacks_close(&dp_pk[i]); dp_pk[i] = dp_job.pk[i]; memset(&dp_job.pk[i], 0, sizeof dp_job.pk[i]); }
            if (!dp_job.ok && dp_job.path[0][0]) snprintf(dp_why, sizeof dp_why, TRF("The later generations' file can't be read: %s"), TR(dp_job.why));
            dp_state = 2;
            dp_pre_clear();   /* (the looks are numbered anew) */
            dp_build();
            colo_log("launcher: the Pokédex: %d Pokémon from the later generations\n", dp_later);
        } else if ((dp_job.kind == 2 || dp_job.kind == 4) && dp_want == dp_job.key) {
            dp_model_take(dp_job.key, dp_job.data, dp_job.size, dp_job.ok, &dp_job.fit, dp_job.why, dp_job.ms);
            dp_job.data = NULL;
        } else if ((dp_job.kind == 2 || dp_job.kind == 4) && dp_job.ok) {   /* (not the shown one: read ahead, or moved on from) */
            dp_pre_keep(dp_job.key, dp_job.data, dp_job.size, &dp_job.fit);
            dp_job.data = NULL;
        } else if (dp_job.kind == 2 || dp_job.kind == 4) {
            dp_pre_bad[dp_pre_nbad++ % 8] = dp_job.key;
        } else if (dp_job.kind == 3 && dp_job.key >= DP_MAX) {   /* (a shiny look's: dp_stage_sprite) */
            if (dp_job.ok && dp_shiny_pic.look == dp_job.key - DP_MAX + 1 && !dp_shiny_pic.tex) dp_shiny_pic.tex = image(dp_job.data, dp_job.w, dp_job.h);
        } else if (dp_job.kind == 3 && dp_job.key < dp_n) {
            DpEnt* e = &dp[dp_job.key];
            if (dp_job.ok && !e->tex) e->tex = image(dp_job.data, dp_job.w, dp_job.h);
            e->bad = !e->tex;
        }
        free(dp_job.data); dp_job.data = NULL;
    }
    if (dp_state == 1) return;
    if (!dp_state) {
        char full[300], chosen[300];
        dp_files(full, chosen, sizeof full);
        snprintf(dp_chosen_path, sizeof dp_chosen_path, "%s", chosen);
        dp_chosen = !chosen[0] ? -1 : !strcmp(chosen, full) ? 0 : 1;
        snprintf(dp_path[0], sizeof dp_path[0], "%s", full);
        snprintf(dp_path[1], sizeof dp_path[1], "%s", dp_chosen == 1 ? chosen : "");
        dp_stop();
        dp_build();
        dp_state = 2;
        if (full[0]) {
            memcpy(dp_job.path, dp_path, sizeof dp_path);
            if (dp_start(1)) dp_state = 1;
        }
    }
    if (dp_save.on && !dp_job.on && dp_state == 2) {   /* (one job at a time) */
        dp_save.on = 0;
        memcpy(dp_job.path[0], dp_save.path, sizeof dp_job.path[0]);
        dp_job.blob = dp_save.blob; dp_job.national = dp_save.national; dp_job.shiny = dp_save.shiny;
        memcpy(dp_job.label, dp_save.label, sizeof dp_job.label);
        if (!dp_start(5)) say("Couldn't save the model: %s", TR("out of memory"));
    }
}
/* arriving on the page: the list again when the settings now choose another file */
static void dex_enter(void)
{
    dq_open = 0;   /* (the search panel never waits open on another visit; the search itself stays) */
    if (!dp_state) return;
    char full[300], chosen[300];
    dp_files(full, chosen, sizeof full);
    if (strcmp(chosen, dp_chosen_path) || strcmp(full, dp_path[0])) dx_model_free();
}

/* ---------------------------------------------------------------- what is shown */
static DqMon dp_dq(const DpEnt* e)
{
    const DexMon* m = &dp_look[e->look].m;
    return (DqMon){m->national, e->inches, e->tenths, m->name, {m->types[0], m->types[1]}};
}
/* in the filter (a pill: 0 all, ...) and what the search looks for */
static int dp_matches(const DpEnt* e, int filter)
{
    const DexMon* m = &dp_look[e->look].m;
    if (dq_on(&dq)) { const DqMon d = dp_dq(e); if (!dq_match(&dq, &d)) return 0; }
    return filter == 0 || (filter == 1 && !e->later && !m->locked) || (filter == 2 && !strcmp(m->kind, "battle"))
        || (filter == 3 && !strcmp(m->kind, "hidden")) || (filter == 4 && e->later);
}
static int dp_filters(void) { return dp_later ? 5 : 4; }
static int dp_view_cmp(const void* a, const void* b)
{
    const DqMon x = dp_dq(&dp[*(const int*)a]), y = dp_dq(&dp[*(const int*)b]);
    return dq_cmp(dq.order, &x, &y);
}
static void dp_view_make(void)
{
    if (dp_filter >= dp_filters()) dp_filter = 0;
    const int found = dp_sel < 0 ? -1 - dp_sel : -1;   /* (dp_build: the entry chosen before, at its new place) */
    /* why: the list was filtered and sorted again each frame, part of the Pokédex's 10 ms a frame on the console (HW log
     * 2026-12-22, frames of 35-39 ms there). It depends only on the entries (dp_build), the filter and the search (dq):
     * made again when one of them changed. */
    static DexQuery v_q;
    static int v_filter = -1, v_n = -1;
    static unsigned v_gen = ~0u;
    if (v_gen != dp_gen || v_filter != dp_filter || v_n != dp_n || memcmp(&v_q, &dq, sizeof dq)) {
        v_gen = dp_gen; v_filter = dp_filter; v_n = dp_n; memcpy(&v_q, &dq, sizeof dq);
        dp_vn = 0;
        for (int i = 0; i < dp_n; i++) if (dp_matches(&dp[i], dp_filter)) dp_view[dp_vn++] = i;
        if (dq.order) qsort(dp_view, (size_t)dp_vn, sizeof *dp_view, dp_view_cmp);
    }
    for (int v = 0; v < dp_vn; v++) if (dp_view[v] == found) dp_sel = v;
    if (dq_refind) {   /* the search changed: the Pokémon shown, at its new place, else the first */
        dp_sel = 0;
        for (int v = 0; v < dp_vn; v++) if (dp_look[dp[dp_view[v]].look].m.national == dq_refind) dp_sel = v;
        dq_refind = 0;
    }
    if (dp_sel >= dp_vn) dp_sel = dp_vn ? dp_vn - 1 : 0;
    if (dp_sel < 0) dp_sel = 0;
}
static DpEnt* dp_current(void) { return dp_vn ? &dp[dp_view[dp_sel < dp_vn ? dp_sel : 0]] : NULL; }
static DpLook* dp_current_look(void)
{
    DpEnt* e = dp_current();
    if (!e) return NULL;
    int l = e->look;
    for (int k = 0; k < dp_form && dp_look[l].next >= 0; k++) l = dp_look[l].next;
    return &dp_look[l];
}
static int dp_look_count(const DpEnt* e) { int n = 0; for (int l = e->look; l >= 0; l = dp_look[l].next) n++; return n; }
static int dp_on_disc(const DpLook* l) { return l->pack < 0 && !l->form && strcmp(l->m.kind, "later"); }   /* (its model is the disc's) */
/* the look has a shiny one: the disc's own all do (dexdisc_shiny), a generations file's when it holds one */
static int dp_has_shiny(const DpLook* l) { return dp_on_disc(l) || (l->pack >= 0 && l->shiny_model.len); }
static int dp_shiny_on(const DpLook* l) { return dp_shiny && dp_has_shiny(l); }
/* what a model is of: the look, whether shiny, and for the disc's own the motion: look * 6 + shiny * 3 + motion */
static int dp_key(const DpLook* l) { return (int)(l - dp_look) * 6 + dp_shiny_on(l) * 3 + (dp_motion_key == (int)(l - dp_look) ? dp_motion : 0); }

static void dp_select(int row)
{
    if (row < 0 || row >= dp_vn) return;
    if (dp_look[dp[dp_view[row]].look].m.national != dp_sel_national) { dp_form = 0; dp_zoom = 1; stage_reset(&dx_stage); }
    dp_sel = row;
    dp_sel_national = dp_look[dp[dp_view[row]].look].m.national;
}
static void dp_ask_model(void)
{
    const DpLook* l = dp_current_look();
    if (l) { dp_want = dp_key(l); dp_asked = 0; }
}
static void dp_form_step(int d)
{
    const DpEnt* e = dp_current();
    const int n = e ? dp_look_count(e) : 0;
    if (n < 2) return;
    const int shown = dp_model_key >= 0 && dp_model_key == dp_want;   /* (a shown model: the next form's too) */
    dp_form = (dp_form + d + n) % n;
    if (shown) dp_ask_model();
}
static void dp_zoom_step(int d) { dp_zoom = fmaxf(1, fminf(2.25f, d > 0 ? dp_zoom * 1.5f : dp_zoom / 1.5f)); }
static void dp_motion_step(int d)
{
    const DpLook* l = dp_current_look();
    if (!l || l->pack >= 0 || dp_current()->later || !dx_has_walk(l->m.national)) return;
    const int i = (int)(l - dp_look);
    dp_motion = ((dp_motion_key == i ? dp_motion : 0) + d + 3) % 3;
    dp_motion_key = i;
    dp_ask_model();
}
static void dp_shiny_toggle(void)
{
    const DpLook* l = dp_current_look();
    const int shown = l && dp_model_key >= 0 && dp_model_key == dp_want;   /* (a shown model: in the other colours too) */
    dp_shiny = !dp_shiny;
    if (shown) dp_ask_model();
}
/* what a save's message and file call the look (pokedex-page.js): "Name", "Name (Shiny)", "Name (Shiny Mega X)" */
static void dp_look_name(const DpLook* l, char* out, size_t n)
{
    const int shiny = dp_shiny_on(l);
    snprintf(out, n, "%s", l->m.name);
    if (shiny || l->label[0])
        snprintf(out + strlen(out), n - strlen(out), " (%s%s%s)", shiny ? TR("Shiny") : "", shiny && l->label[0] ? " " : "", l->label);
}
static void dp_save_model(void)
{
    const DpLook* l = dp_current_look();
    if (!l || dp_save.on || (l->pack < 0 && !dp_on_disc(l))) return;
    dp_look_name(l, dp_save.label, sizeof dp_save.label);
    dp_save.shiny = dp_shiny_on(l); dp_save.national = l->m.national;
    dp_save.blob = dp_save.shiny ? l->shiny_model : l->model;
    snprintf(dp_save.path, sizeof dp_save.path, "%s", l->pack >= 0 ? dp_path[l->pack] : "");
    dp_save.on = 1;
}
static void dx_filter_set(int f)
{
    if (f == dp_filter || f >= dp_filters()) return;
    dp_filter = f; dp_sel = dp_first = dp_form = 0; dp_sel_national = 0;
}

#include "crypage.h"     /* the Cry button */

/* ---------------------------------------------------------------- the search panel (Minus): in the info column's place,
 * the list changing behind it as each choice changes. Rows: order, first letters, a part of the name (the keyboard), two
 * types, colour, shape, then Reset and Done. The panel takes the pad while open (dex_modal, dex_search_dir). */
enum { DQ_ROW_ORDER, DQ_ROW_GROUP, DQ_ROW_NAME, DQ_ROW_TYPE1, DQ_ROW_TYPE2, DQ_ROW_COLOUR, DQ_ROW_SHAPE, DQ_ROW_BUTTONS, DQ_ROWS };
static int keyboard(const char* header, const char* sub, const char* guide, const char* initial, int max, char* out, size_t size);
static int dq_count(int row)   /* a picker row's choices, "Any" (0) among them */
{
    return row == DQ_ROW_ORDER ? DQ_ORDERS : row == DQ_ROW_GROUP ? DQ_GROUPS + 1 : row == DQ_ROW_TYPE1 || row == DQ_ROW_TYPE2 ? DQ_TYPES + 1
         : row == DQ_ROW_COLOUR ? 11 : row == DQ_ROW_SHAPE ? 15 : 0;
}
static int* dq_field(int row)
{
    return row == DQ_ROW_ORDER ? &dq.order : row == DQ_ROW_GROUP ? &dq.group : row == DQ_ROW_TYPE1 ? &dq.type[0] : row == DQ_ROW_TYPE2 ? &dq.type[1]
         : row == DQ_ROW_COLOUR ? &dq.colour : row == DQ_ROW_SHAPE ? &dq.shape : NULL;
}
static const char* dq_value(int row)
{
    const int v = dq_field(row) ? *dq_field(row) : 0;
    if (row == DQ_ROW_ORDER) return TR(DQ_ORDER_NAME[v]);
    if (row == DQ_ROW_NAME) return dq.name[0] ? dq.name : TR("Any");
    if (!v) return TR("Any");
    return TR(row == DQ_ROW_GROUP ? DQ_GROUP_NAME[v - 1] : row == DQ_ROW_COLOUR ? DEX_COLOURS[v - 1] : row == DQ_ROW_SHAPE ? DEX_SHAPES[v - 1]
              : DQ_TYPE_NAME[v - 1]);
}
/* after a change: the Pokémon shown stays chosen when it is still listed (dp_view_make finds it), else the first */
static void dq_changed(void)
{
    const DpEnt* e = dp_current();
    if (e) dq_refind = dp_look[e->look].m.national;
    dp_first = 0;
}
static void dq_step(int row, int d)
{
    int* f = dq_field(row);
    const int n = dq_count(row);
    if (!f || n < 2) return;
    *f = (*f + d + n) % n;
    dq_changed();
}
static void dq_reset(void) { memset(&dq, 0, sizeof dq); dq_changed(); }
static void dq_type_name(void)
{
    char t[sizeof dq.name];
    if (keyboard("Search the Pokédex", NULL, "A part of the name", dq.name, (int)sizeof dq.name - 1, t, sizeof t)) snprintf(dq.name, sizeof dq.name, "%s", t);
    else dq.name[0] = 0;   /* (left empty: any name) */
    dq_changed();
}
static void dq_show(int open)
{
    if (open == dq_open) return;
    dq_open = open;
    if (open) { dq_focus_was = focus[P_POKEDEX]; dq_row = 0; dq_btn = 1; return; }
    /* back to the list, at the Pokémon shown: its row is the focus (the rows come after the filters) */
    const int rows = dp_rows > 0 ? dp_rows : 1;
    dp_first = dp_sel - rows / 2;
    if (dp_first > dp_vn - rows) dp_first = dp_vn - rows;
    if (dp_first < 0) dp_first = 0;
    focus[P_POKEDEX] = dp_vn ? dp_filters() + dp_sel - dp_first : dq_focus_was;
}
static int dex_modal(void) { return dq_open; }
/* the pad's directions while the panel is open (dy: -1 up, 1 down; else dx: -1 left, 1 right); 1: taken */
static int dex_search_dir(int dy, int dx)
{
    if (!dq_open) return 0;
    if (dy) dq_row = (dq_row + dy + DQ_ROWS) % DQ_ROWS;
    else if (dq_row == DQ_ROW_BUTTONS) dq_btn = dx > 0;
    else if (dx) dq_step(dq_row, dx);
    return 1;
}
static void dq_press(int row)
{
    dq_row = row;
    if (row == DQ_ROW_NAME) dq_type_name();
    else if (row == DQ_ROW_BUTTONS) { if (dq_btn) dq_show(0); else dq_reset(); }
    else dq_step(row, 1);
}

/* ---------------------------------------------------------------- input (launcher.c's hooks) */
static void dex_activate(int kind, int arg, int dir)
{
    (void)dir;
    if (kind == I_DEX) {
        const DpLook* l = arg == dp_sel ? dp_current_look() : NULL;
        const int key = l ? dp_key(l) : 0;
        /* A again on the Pokémon asked for (its model there, coming, or none to be had): its cry */
        if (l && dp_want == key && (dp_model_key == key || dp_job.on || (l->pack < 0 && (dp_current()->later || l->form)))) dex_cry_get(1);
        else { dp_select(arg); dp_ask_model(); dex_cry_get(0); }
    }
    else if (kind == I_DEXTAB) dx_filter_set(arg);
    else if (kind == I_DEX_MOTION) dp_motion_step(arg);
    else if (kind == I_DEX_FORM) dp_form_step(arg);
    else if (kind == I_DEX_ZOOM) dp_zoom_step(arg);
    else if (kind == I_DEX_SHINY) dp_shiny_toggle();
    else if (kind == I_DEX_SAVE) dp_save_model();
    else if (kind == I_DEX_SEARCH && arg >= 0) {   /* a tap in the panel: row * 4 + 0 left half, 1 right half, 2 the name */
        const int row = arg / 4, part = arg % 4;
        dq_row = row;
        if (row == DQ_ROW_BUTTONS) { dq_btn = part; dq_press(row); }
        else if (row == DQ_ROW_NAME) dq_type_name();
        else dq_step(row, part ? 1 : -1);
    }
}
/* the page's own buttons; 1: taken */
static int dex_buttons(u64 down)
{
    if (dq_open) {   /* the panel: A chooses, Y resets, B or Minus closes; the rest waits */
        if (down & HidNpadButton_A) dq_press(dq_row);
        else if (down & HidNpadButton_Y) dq_reset();
        else if (down & (HidNpadButton_B | HidNpadButton_Minus)) dq_show(0);
        return (down & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_Y | HidNpadButton_Minus | HidNpadButton_ZL | HidNpadButton_ZR
                        | HidNpadButton_StickL | HidNpadButton_StickR)) != 0;
    }
    if (down & HidNpadButton_StickR) dp_zoom = 1;   /* (stage_stick turns it back) */
    if (down & (HidNpadButton_ZL | HidNpadButton_ZR)) {
        const int was = dp_filter, n = dp_filters();
        dx_filter_set((dp_filter + (down & HidNpadButton_ZR ? 1 : n - 1)) % n);
        if (dp_filter != was) focus[P_POKEDEX] = n;   /* the list's first row (after the filters) */
        return 1;
    }
    if (down & HidNpadButton_Y) { dp_form_step(1); return 1; }
    if (down & HidNpadButton_Minus) { dq_show(1); return 1; }   /* the search, as on the Settings' and the Story editor's pages */
    if (down & HidNpadButton_StickL) { if (dp_zoom > 2) dp_zoom = 1; else dp_zoom_step(1); return 1; }   /* (zoom: also the stage's - / +) */
    return 0;
}
/* the Pokémon go round, as the songs: 1 when this step did that */
static int dex_wrap(int d, int repeat)
{
    if (focused_kind != I_DEX || dp_vn <= 0 || !((d < 0 && dp_sel == 0) || (d > 0 && dp_sel == dp_vn - 1))) return 0;
    if (repeat) return 1;
    const int to = d < 0 ? dp_vn - 1 : 0, first = d < 0 ? (dp_vn > dp_rows ? dp_vn - dp_rows : 0) : 0;
    focus[page] += (to - first) - (dp_sel - dp_first);
    dp_first = first; dp_select(to);
    return 1;
}
/* two fingers on the stage: apart for nearer; 1 while they are */
static int dex_pinch(int fingers, float x0, float y0, float x1, float y1)
{
    if (fingers < 2) { dp_pinch = 0; return 0; }
    const float d = hypotf(x1 - x0, y1 - y0);
    if (dp_pinch > 0) dp_zoom = fmaxf(1, fminf(2.25f, dp_zoom * d / dp_pinch));
    dp_pinch = d;
    dx_stage.drag = 0;
    return 1;
}

/* ---------------------------------------------------------------- drawing: the device */
/* the launcher's own colours (C: light or dark), by what they are for here */
#define DP_SHELL (C->sheet)
#define DP_SCREEN (C->group)
#define DP_LINE (C->group_line)
#define DP_MINT (C->title)          /* numbers and headings */
#define DP_AMBER (C->toggle_on)     /* notes: locked, borrowed, no model */
#define DP_TEXT (C->text)
#define DP_DIM (C->muted)
#define DP_PICK (C->tab_active_bg)

static const unsigned DP_STAT_COLOUR[6] = {0x5fc46a, 0xf0714a, 0xf2b63c, 0x4f9cf0, 0x45c2b4, 0xe878b8};

static void dp_screen(float x, float y, float w, float h)
{
    group_box(x, y, w, h);
}
static void dp_dot(float cx, float cy, float r, unsigned c, int a) { fill_round(cx - r, cy - r, 2 * r, 2 * r, r, c, a); }
static void dp_button(int kind, int arg, float x, float y, float w, float h, const char* label, int enabled)
{
    if (skin) {   /* the shared button, its sign drawn (a glyph's own box would sit it off the middle) */
        button(kind, arg, x, y, w, h, "", enabled);
        const float cx = x + w / 2, cy = y + h / 2;
        const unsigned c = enabled ? C->tab_active : C->muted;
        if (*label == '<' || *label == '>') {
            const float s = *label == '<' ? -1 : 1;
            nui_tri(cx + 4.5f * s, cy, cx - 4.5f * s, cy - 7, cx - 4.5f * s, cy + 7, c, 255);
        } else {
            fill(cx - 7, cy - 1.25f, 14, 2.5f, c, 255);
            if (*label == '+') fill(cx - 1.25f, cy - 7, 2.5f, 14, c, 255);
        }
        return;
    }
    framed(x, y, w, h, h / 2, 1.5f, DP_LINE, enabled ? DP_SCREEN : C->nav);
    text(F_BODY, x + w / 2, y + (h - 24) / 2, enabled ? C->tab_active : DP_DIM, 255, CENTER, label);
    if (enabled) hit(kind, arg, x, y, w, h);
}
/* a small button with a word, as the filters' (on: a switch that is) */
static void dp_pill(int kind, float x, float y, float w, float h, const char* label, int on, int enabled)
{
    if (enabled) { tab(kind, 0, x, y, w, h, h / 2, F_SMALL, 6, label, on); return; }
    if (skin) { ui_button_draw(&(UiButton){{x, y, w, h}, label, F_SMALL, 0, 0}); return; }
    framed(x, y, w, h, h / 2, 1.5f, DP_LINE, C->nav);
    text(F_SMALL, x + w / 2, y + 6, DP_DIM, 255, CENTER, label);
}
static void dp_heading(float x, float y, const char* t)
{
    spacing = 1.6f; upper = 1;
    text(F_TINY, x, y, DP_MINT, 255, LEFT, t);
    spacing = 0; upper = 0;
}
static float dp_type_pill(float x, float y, const char* type)
{
    const float tw = text_width(F_SMALL, type) + 26;
    if (skin) { ui_badge_draw(&(UiBadge){x, y, tw, type, F_SMALL, dx_type_color(type), 0xffffff}); return tw + 6; }
    fill_round(x, y, tw, 26, 13, dx_type_color(type), 255);
    text_box(F_SMALL, x, y, tw, 26, 0xffffff, 255, type);
    return tw + 6;
}
/* an entry's sprite: the disc's at once, a later one once the worker has read it (NULL until then) */
static SDL_Texture* dp_sprite(int i)
{
    DpEnt* e = &dp[i];
    const DpLook* l = &dp_look[e->look];
    if (!e->later) return dx_sprite(l->m.national);
    const DpLook* c = dp_current_look();
    const int model_waits = c && c->pack >= 0 && dp_want == dp_key(c) && dp_model_key != dp_want;   /* (it goes first) */
    if (!e->tex && !e->bad && !dp_job.on && !model_waits && dp_state == 2 && l->sprite.len && l->spack >= 0) {
        memcpy(dp_job.path[0], dp_path[l->spack], sizeof dp_job.path[0]);
        dp_job.blob = l->sprite; dp_job.key = i;
        dp_start(3);
    }
    return e->tex;
}
/* the chosen entry's sprite on the stage while its model isn't there: its shiny one with the switch on */
static SDL_Texture* dp_stage_sprite(const DpEnt* e, const DpLook* l)
{
    SDL_Texture* usual = e->later ? e->tex : dx_sprite(l->m.national);
    if (!dp_shiny_on(l)) return usual;
    const int k = (int)(l - dp_look);
    if (dp_shiny_pic.look != k + 1) {
        if (e->later && (dp_job.on || dp_state != 2)) return usual;   /* (asked for once the worker is free) */
        dp_shiny_pic_drop();
        dp_shiny_pic.look = k + 1;
        if (!e->later) {
            int w, h; unsigned char* p;
            dexdisc_shiny = 1;
            if (dexdisc_sprite(dx_disc, l->m.national, &w, &h, &p) && w <= 512 && h <= 512) dp_shiny_pic.tex = image(p, w, h);
            dexdisc_shiny = 0;
            free(p);
        } else if (l->shiny_sprite.len && l->spack >= 0) {
            memcpy(dp_job.path[0], dp_path[l->spack], sizeof dp_job.path[0]);
            dp_job.blob = l->shiny_sprite; dp_job.key = DP_MAX + k;
            dp_start(3);
        }
    }
    return dp_shiny_pic.tex ? dp_shiny_pic.tex : usual;
}
static void dp_lock(float x, float y, unsigned c, unsigned hole)
{
    fill_round(x, y + 6, 14, 11, 2, c, 255);
    fill_round(x + 3, y, 8, 10, 4, c, 255);
    fill_round(x + 5, y + 2, 4, 6, 2, hole, 255);
}

static void dp_floor(float cx, float cy, float rx)
{
    for (int ring = 0; ring < 4; ring++) {
        SDL_FPoint p[49];
        const float r = rx * (1 - ring * 0.23f);
        for (int i = 0; i <= 48; i++) p[i] = (SDL_FPoint){cx + r * cosf(i * 6.2831853f / 48), cy + r * 0.24f * sinf(i * 6.2831853f / 48)};
        color(ring ? C->row_line : DP_LINE, 255);
        SDL_RenderDrawLinesF(ren, p, 49);
    }
}

/* the model of the chosen look: the disc's made here once asked for (its reads take ~2 s: the frame that asked shows
 * "Making" first), a later one by the worker */
static float dp_size(const char* height);
/* Starts the worker on a look's model (0: it has none, or the worker can't start now). */
static int dp_model_job(const DpEnt* e, const DpLook* l, int key)
{
    if (dp_job.on || dp_state != 2) return 0;
    dp_job.aspect = dp_aspect; dp_job.share = dp_size(l->m.height);
    if (l->pack >= 0) {
        memcpy(dp_job.path[0], dp_path[l->pack], sizeof dp_job.path[0]);
        dp_job.blob = dp_shiny_on(l) ? l->shiny_model : l->model; dp_job.key = key;
        return dp_start(2);
    }
    if (e->later || l->form || !dx_disc) return 0;   /* (no model for it) */
    /* why: the disc's model was read and baked on the UI thread: 17-202 ms of a frame at each Pokémon and 1242 ms at
     * the first (console 2026-12-23, "dex: stage"); on the page's worker as the later generations' are */
    const int motion = key % 3;
    dp_job.shiny = dp_shiny_on(l);
    dp_job.national = l->m.national; dp_job.motion = motion && dx_has_walk(l->m.national) ? motion : 0; dp_job.key = key;
    return dp_start(4);
}
/* While the shown model is there and the worker idle: the entries beside the chosen one read ahead (dp_pre), the next
 * ones first. One job at a time; a sprite the list waits for goes first (dp_sprite starts it when the worker is free). */
static void dp_read_ahead(void)
{
    if (dp_job.on || dp_state != 2 || dp_model_key != dp_want || dp_aspect <= 0) return;
    static const int STEP[4] = {1, -1, 2, -2};
    for (int k = 0; k < 4; k++) {
        const int row = dp_sel + STEP[k];
        if (row < 0 || row >= dp_vn) continue;
        const DpEnt* e = &dp[dp_view[row]];
        const DpLook* l = &dp_look[e->look];
        const int key = dp_key(l);
        if (key == dp_model_key || dp_pre_find(key) >= 0 || dp_pre_is_bad(key)) continue;
        if (dp_model_job(e, l, key)) return;
    }
}
static void dp_model_update(const DpEnt* e, const DpLook* l)
{
    const int key = dp_key(l);
    if (dp_model_key == key) { dp_read_ahead(); return; }
    if (dp_want != key) return;
    static int asked_key = -1;
    const int pre = dp_pre_find(key);
    if (pre >= 0) {   /* (read ahead: shown from this frame on) */
        if (asked_key != key) { asked_key = key; dp_model_asked = SDL_GetPerformanceCounter(); }
        unsigned char* data = dp_pre[pre].data;
        dp_pre[pre].data = NULL;
        dp_model_take(key, data, dp_pre[pre].size, 1, &dp_pre[pre].fit, "", -1);
        return;
    }
    if (!dp_asked++) return;
    if (asked_key != key) { asked_key = key; dp_model_asked = SDL_GetPerformanceCounter(); }
    if (l->pack < 0 && (e->later || l->form)) { dp_model_drop(); return; }   /* (no model for it) */
    if (dp_job.on || dp_state != 2) return;   /* (one at a time: asked again next frame) */
    dp_model_drop();
    dp_model_why[0] = 0;
    if (!dp_model_job(e, l, key)) { dp_model_key = key; dp_model_failed = 1; snprintf(dp_model_why, sizeof dp_model_why, "%s", l->pack < 0 && !dx_disc ? dx_why : TRF("out of memory")); }
}

/* How large a Pokémon stands on the stage, by its height ("2'04\"") as listed: 0.45 for the smallest to 1 for the
 * largest, so a larger one is never shown smaller than a smaller one, and every one can be seen. */
static float dp_size(const char* height)
{
    int feet = 0, inches = 0;
    if (sscanf(height, "%d'%d", &feet, &inches) < 1) return 0.7f;
    const float m = (feet * 12 + inches) * 0.0254f;
    return 0.45f + 0.55f * fminf(1, fmaxf(0, logf(fmaxf(m, 0.01f) / 0.2f) / logf(10.0f / 0.2f)));
}

/* ---- the new look: the Pokédex as a device on one screen: the entries at the left, the scanner the model stands on in
 * the middle, its data at the right */

/* what the model stands in: no box, a faint gold glow and two thin rings round its middle */
static void dp_scanner(float x, float y, float w, float h)
{
    const float cx = x + w / 2, cy = y + h / 2, r = fminf(w, h) / 2 - 14;
    nui_disc(cx, cy, r * 1.15f, skin->accent, 30);
    for (int i = 0; i < 2; i++) { const float q = r * (1 - 0.3f * i); nui_ring(cx - q, cy - q, 2 * q, 2 * q, q, 1.5f, skin->light, 45); }
}
/* the mark of the ones this game gives: a little ball, drawn here */
static void dp_ball(float cx, float cy)
{
    nui_ring(cx - 9, cy - 9, 18, 18, 9, 2.5f, skin->accent, 255);
    fill(cx - 8, cy - 1, 16, 2, skin->accent, 255);
    nui_box(cx - 3.5f, cy - 3.5f, 7, 7, 3.5f, skin->accent, 255);
}

/* the middle: name plate, the stage, motion / form / zoom */
static void dp_draw_stage(const DpEnt* e, DpLook* l, float x, float y, float w, float h)
{
    const DexMon* base = &dp_look[e->look].m;
    char num[16]; snprintf(num, sizeof num, TRF("No. %03d"), base->national);
    if (skin) {
        dp_scanner(x, y + 80, w, h - 140);
        text_mid(F_BODY, x, y + 17, skin->accent, 255, LEFT, num);
        text(F_H1, x, y + 30, DP_TEXT, 255, LEFT, fit(F_H1, base->name, w - 200));
    } else {
        dp_screen(x, y, w, h);
        text(F_SMALL, x + 20, y + 12, DP_MINT, 255, LEFT, num);
        text(F_H2, x + 20, y + 32, DP_TEXT, 255, LEFT, fit(F_H2, base->name, w - 250));
    }
    float tx = x + w - 16;
    for (int k = 1; k >= 0; k--) if (l->m.types[k][0]) tx -= text_width(F_SMALL, l->m.types[k]) + 32;
    for (int k = 0; k < 2; k++) if (l->m.types[k][0]) tx += dp_type_pill(tx, y + (skin ? 36 : 24), l->m.types[k]);
    if (!skin && !l->has_row && !(l->form & 0x8000)) fill(x + w - 240, y + 20, 228, 34, DP_SCREEN, 150);   /* (the species' types, not the form's) */
    if (!skin) fill(x + 16, y + 72, w - 32, 1, DP_LINE, 255);

    const float mx = x + 8, my = y + (skin ? 84 : 78), mw = w - 16, mh = h - (skin ? 148 : 134);
    if (!skin) dp_floor(x + w / 2, my + mh - 34, mw * 0.4f);
    dp_aspect = mw / mh;
    dp_model_update(e, l);
    dx_stage.at = (SDL_FRect){mx, my, mw, mh};
    const int key = dp_key(l), mine = dp_model && dp_model_key == key;
    /* turning and zoom ease to where the stick, a finger or a button put them */
    dp_yaw += (dx_stage.yaw - dp_yaw) * 0.3f; dp_pitch += (dx_stage.pitch - dp_pitch) * 0.3f; dp_zoom_shown += (dp_zoom - dp_zoom_shown) * 0.25f;
    int drawn = 0;
    frame_step("dex: ask");
    /* (sent and framed a frame's share at a time, side by side (neither needs the other), one 8 ms budget for both: the
     * page's own ~6 ms beside it stays inside a 60 Hz frame; drawn once both are done, the sprite until then. The fit
     * waited for nothing but took the whole budget, so the upload began only after it: console run17, "dex: fit 8/9") */
    const Uint64 b0 = SDL_GetPerformanceCounter();
    if (mine && !dp_ph.up) {
        const int done = dexmodel_upload(dp_model, 5);
        const double t = (double)(SDL_GetPerformanceCounter() - b0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
        dp_ph.up_frames++; if (t > dp_ph.up_most) dp_ph.up_most = t;
        if (done) dp_ph.up = fmax(dp_since_asked(), 0.001);
    }
    frame_step("dex: upload");
    const double left = 8 - (double)(SDL_GetPerformanceCounter() - b0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
    if (mine && !dp_fitted && dp_fit_given && (fabsf(dp_fit_from.aspect - mw / mh) > 1e-4f || fabsf(dp_fit_from.share - dp_size(l->m.height)) > 1e-4f)) {
        dp_fit_given = 0;   /* (framed by the worker for another view: once more, here) */
        dexmodel_fit(dp_model, mw / mh, dp_size(l->m.height));
    }
    if (mine && !dp_fitted && (dp_fitted = dexmodel_fit_step(dp_model, mw / mh, dp_size(l->m.height), fmax(left, 0.5)))) dp_ph.fit = fmax(dp_since_asked(), 0.001);
    frame_step("dex: fit");
    if (mine && dp_ph.up && !dp_ph.ready && dexmodel_ready(dp_model)) dp_ph.ready = dp_since_asked();
    if (mine && dp_fitted && dp_ph.up) {
        const int tw = (int)(mw * px), th = (int)(mh * px);
        if (!dx_stage.tex || dx_stage.tw != tw || dx_stage.th != th) {
            stage_free(&dx_stage);
            dx_stage.tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, tw, th);
            if (dx_stage.tex) { SDL_SetTextureBlendMode(dx_stage.tex, SDL_BLENDMODE_BLEND); dx_stage.tw = tw; dx_stage.th = th; }
        }
        if (dx_stage.tex && dexmodel_draw(ren, dp_model, dx_stage.tex, tw, th, dp_yaw, dp_pitch, 1 / dp_zoom_shown, stage_time(&dx_stage))) {
            SDL_RenderCopyF(ren, dx_stage.tex, NULL, &(SDL_FRect){mx, my, mw, mh});
            drawn = 1;
            if (dp_model_asked) {
                colo_log("launcher: the Pokédex: model %d shown %.0f ms after it was asked for (taken %.0f, uploaded %.0f in %d frames, most %.1f ms a frame, framed %.0f, programs done %.0f)\n",
                         key, dp_since_asked(), dp_ph.taken, dp_ph.up, dp_ph.up_frames, dp_ph.up_most, dp_ph.fit, dp_ph.ready);
                dp_model_asked = 0;
            }
        }
        frame_step("dex: draw");
    }
    if (!drawn) {
        const int none = l->pack < 0 && (e->later || l->form);
        SDL_Texture* s = dp_stage_sprite(e, l);
        if (s) { SDL_SetTextureAlphaMod(s, none ? 110 : 170); SDL_RenderCopyF(ren, s, NULL, &(SDL_FRect){x + w / 2 - 64, my + mh / 2 - 90, 128, 128}); SDL_SetTextureAlphaMod(s, 255); }
        const char* say_ = none ? "No 3D model" : dp_model_key == key && dp_model_failed ? dp_model_why
            : dp_want == key ? (l->pack < 0 ? "Making the model from your disc..." : "Reading the model from the SD card...") : "A  Show the 3D model";
        const float say_y = my + mh / 2 + (s ? 50 : -40);
        if (skin && !strcmp(say_, "A  Show the 3D model")) text(F_BODY, x + w / 2, say_y, DP_DIM, 255, CENTER, TR("Show the 3D model"));   /* (the button's symbol: the hint line's only) */
        else text(none ? F_H2 : F_BODY, x + w / 2, say_y, none ? DP_AMBER : DP_DIM, 255, CENTER, say_);
        if (none) {
            wrap_center = 1;
            text_wrap(F_SMALL, x + 40, say_y + 40, w - 80, DP_DIM, 255, l->form && !e->later ? "This form has none in the generations files."
                      : "The generations files on your SD card hold none for it. sd-extras.js --models adds the 3DS models.", 1);
            wrap_center = 0;
        }
    }

    /* Shiny and Save model: over the types at the name's right; the classic look has no room there: the stage's upper corners */
    if (l->pack >= 0 || dp_on_disc(l)) {
        const float bh = 32, sw = text_width(F_SMALL, "Shiny") + 36, vw = text_width(F_SMALL, "Save model") + 36;
        const float sy = skin ? y : y + 82, vx = x + w - vw - (skin ? 0 : 12), sx = skin ? vx - sw - 12 : x + 12;
        dp_pill(I_DEX_SHINY, sx, sy, sw, bh, "Shiny", dp_shiny_on(l), dp_has_shiny(l));   /* (off for a look with no shiny one of its own) */
        dp_pill(I_DEX_SAVE, vx, sy, vw, bh, "Save model", 0, !dp_save.on && !(dp_job.on && dp_job.kind == 5));
        if (dp_shiny_on(l) && l->plain) {
            char same[96]; snprintf(same, sizeof same, TRF("%s looks the same when shiny."), base->name);
            text(F_TINY, x + w / 2, y + h - 74, DP_DIM, 255, CENTER, fit(F_TINY, same, w - 40));
        }
    }

    /* the controls under the stage */
    const float by = y + h - 46;
    const int can_walk = !e->later && l->pack < 0 && !l->form && dx_has_walk(base->national), motion = key % 3;
    if (skin) {   /* the motion's picker at the left (when it can walk), the zoom's as wide at the right, the form's between
                   * them in the middle, or in the motion's place and to the zoom's when there is no motion */
        const float b = 34, gap = 24;
        const float side = 2 * b + 14 + fmaxf(text_width(F_SMALL, "Walking"), text_width(F_SMALL, "Running"));
        if (can_walk) {
            dp_button(I_DEX_MOTION, -1, x, by, b, b, "<", 1);
            text_mid(F_SMALL, x + side / 2, by + b / 2, DP_TEXT, 255, CENTER, motion == 1 ? "Walking" : motion == 2 ? "Running" : "Idle");
            dp_button(I_DEX_MOTION, 1, x + side - b, by, b, b, ">", 1);
        }
        const int looks = dp_look_count(e);
        if (looks > 1) {
            const float fx = can_walk ? x + side + gap : x, fw = can_walk ? w - 2 * side - 2 * gap : w - side - gap, mid = fx + fw / 2;
            dp_button(I_DEX_FORM, -1, fx, by, b, b, "<", 1);
            text(F_SMALL, mid, by - 1, DP_TEXT, 255, CENTER, fit(F_SMALL, l->label[0] ? l->label : "Normal", fw - 2 * b - 8));
            char of[16]; snprintf(of, sizeof of, "%d / %d", dp_form + 1, looks);
            text(F_TINY, mid, by + 19, DP_DIM, 255, CENTER, of);
            dp_button(I_DEX_FORM, 1, fx + fw - b, by, b, b, ">", 1);
        }
        dp_button(I_DEX_ZOOM, -1, x + w - side, by, b, b, "-", dp_zoom > 1.01f);
        char z[8]; snprintf(z, sizeof z, "%.1fx", dp_zoom);
        text_mid(F_SMALL, x + w - side / 2, by + b / 2, DP_TEXT, 255, CENTER, z);
        dp_button(I_DEX_ZOOM, 1, x + w - b, by, b, b, "+", dp_zoom < 2.2f);
        return;
    }
    dp_button(I_DEX_MOTION, -1, x + 10, by, 34, 34, "<", can_walk);
    text(F_SMALL, x + 82, by + 7, can_walk ? DP_TEXT : DP_DIM, 255, CENTER, motion == 1 ? "Walking" : motion == 2 ? "Running" : "Idle");
    dp_button(I_DEX_MOTION, 1, x + 120, by, 34, 34, ">", can_walk);
    const int looks = dp_look_count(e);
    if (looks > 1) {
        dp_button(I_DEX_FORM, -1, x + 164, by, 34, 34, "<", 1);
        text(F_SMALL, x + 278, by - 1, DP_TEXT, 255, CENTER, fit(F_SMALL, l->label[0] ? l->label : "Normal", 150));
        char of[16]; snprintf(of, sizeof of, "%d / %d", dp_form + 1, looks);
        text(F_TINY, x + 278, by + 19, DP_DIM, 255, CENTER, of);
        dp_button(I_DEX_FORM, 1, x + 358, by, 34, 34, ">", 1);
    }
    dp_button(I_DEX_ZOOM, -1, x + w - 118, by, 34, 34, "-", dp_zoom > 1.01f);
    char z[8]; snprintf(z, sizeof z, "%.1fx", dp_zoom);
    text(F_SMALL, x + w - 66, by + 7, DP_TEXT, 255, CENTER, z);
    dp_button(I_DEX_ZOOM, 1, x + w - 48, by, 34, 34, "+", dp_zoom < 2.2f);
}

/* the right screen: how to get it, its traits, base stats and evolutions */
static void dp_draw_info(const DpEnt* e, const DpLook* l, float x, float y, float w, float h)
{
    const DexMon* m = &dp_look[e->look].m;
    if (skin) ui_panel_draw(&(UiPanel){{x, y, w, h}, 0});   /* the data screen */
    else dp_screen(x, y, w, h);
    const float cx = x + 18, cw = w - 36;
    float ty = y + 14;
    if (m->locked) dp_lock(cx, ty - 1, DP_AMBER, DP_SCREEN);
    dp_heading(cx + (m->locked ? 22 : 0), ty, m->label);
    const int borrowed = !l->has_row && !(l->form & 0x8000);   /* (a female look is the species in all but looks) */
    text_wrap(F_TINY, cx, ty + 22, cw, borrowed ? DP_AMBER : DP_TEXT, 255,
              borrowed ? "The files hold no types, stats or traits for this form: those below are the species' own." : fit(F_TINY, m->note, cw * 2.8f), 1);
    const unsigned value = borrowed ? DP_DIM : DP_TEXT;
    ty += 82;
    char hm[48], wm[48];   /* height and weight in both systems */
    dq_with_metric(l->m.height, 0, hm, sizeof hm);
    dq_with_metric(l->m.weight, 1, wm, sizeof wm);
    const char* const trait[3][2] = {{"Height", hm}, {"Weight", wm}, {"Abilities", l->m.abilities}};
    if (skin) {   /* height and weight as two readouts, the abilities under them */
        for (int k = 0; k < 2; k++) {
            const float bx = cx + k * (cw / 2 + 4), bw = cw / 2 - 4;
            nui_hair(bx, ty + 44, bw, skin->line, 255);
            text_box(F_TINY, bx, ty - 1, bw, 18, DP_DIM, 255, trait[k][0]);
            text_box(F_BODY, bx, ty + 19, bw, 22, value, 255, fit(F_BODY, trait[k][1], bw - 16));
        }
        text(F_TINY, cx, ty + 52, DP_DIM, 255, LEFT, trait[2][0]);
        text(F_SMALL, cx + 90, ty + 50, value, 255, LEFT, fit(F_SMALL, trait[2][1], cw - 90));
        ty += 76;
    } else for (int k = 0; k < 3; k++, ty += 20) {
        text(F_TINY, cx, ty, DP_DIM, 255, LEFT, trait[k][0]);
        text(F_TINY, cx + 90, ty, value, 255, LEFT, fit(F_TINY, trait[k][1], cw - 90));
    }
    ty += 8;
    static const char* const STAT[6] = {"HP", "Attack", "Defense", "Sp. Atk", "Sp. Def", "Speed "};   /* (a space after: its own line in the language file, the stat is Initiative, not the settings' Speed = Tempo) */
    int total = 0;
    for (int k = 0; k < 6; k++, ty += skin ? 21 : 18) {
        const int v = l->m.stats[k];
        total += v;
        text(F_TINY, cx, ty, DP_DIM, 255, LEFT, STAT[k]);
        if (skin) ui_meter_draw(&(UiMeter){cx + 90, ty + 5, cw - 140, v / 255.0f, borrowed ? C->toggle_off : DP_STAT_COLOUR[k], 255});
        else fill_round(cx + 90, ty + 5, cw - 140, 8, 4, DP_LINE, 255);
        if (!skin) fill_round(cx + 90, ty + 5, fmaxf(8, (cw - 140) * fminf(1, v / 255.0f)), 8, 4, borrowed ? C->toggle_off : v >= 100 ? ld->pal->play : v >= 60 ? C->toggle_on : DP_DIM, 255);
        char n[8]; snprintf(n, sizeof n, "%d", v);
        text(F_TINY, cx + cw, ty, value, 255, RIGHT, n);
    }
    char tot[16]; snprintf(tot, sizeof tot, "%d", total);
    text(F_TINY, cx, ty, DP_DIM, 255, LEFT, "Base total");
    text(F_TINY, cx + cw, ty, borrowed ? DP_DIM : DP_MINT, 255, RIGHT, tot);
    ty += 26;

    /* the evolution: the family from its first, a row each, indented by the stage */
    fill(cx, ty - 8, cw, 1, DP_LINE, 255);
    dp_heading(cx, ty, T_pokedex_evolution_title);
    ty += 20;
    int root = (int)(e - dp);
    for (int guard = 0; guard < 4; guard++) {
        const int national = dp_look[dp[root].look].m.national;
        int up = -1;
        for (int i = 0; i < dp_n && up < 0; i++) for (int k = 0; k < dp[i].nevo; k++) if (dp_evo[dp[i].evo + k].into == national) { up = i; break; }
        if (up < 0 || up == root) break;
        root = up;
    }
    if (!dp[root].nevo) { text(F_SMALL, cx, ty, DP_DIM, 255, LEFT, "It doesn't evolve."); return; }
    struct { int ent, depth; const DexEvo* way; } row[16], stack[32];
    int nrow = 0, sp = 0;
    stack[sp].ent = root; stack[sp].depth = 0; stack[sp].way = NULL; sp++;
    while (sp > 0 && nrow < 16) {
        sp--;
        row[nrow].ent = stack[sp].ent; row[nrow].depth = stack[sp].depth; row[nrow].way = stack[sp].way;
        const DpEnt* at = &dp[row[nrow].ent];
        const int depth = row[nrow].depth;
        nrow++;
        for (int k = at->nevo - 1; k >= 0 && depth < 3 && sp < 32; k--) {
            const DexEvo* ev = &dp_evo[at->evo + k];
            if (ev->into <= 0 || ev->into >= DP_NATIONAL || !dp_of[ev->into]) continue;
            stack[sp].ent = dp_of[ev->into] - 1; stack[sp].depth = depth + 1; stack[sp].way = ev; sp++;
        }
    }
    const float room = y + h - 8 - ty;
    const float rh = nrow * 36 <= room - 26 ? 36 : fmaxf(17, fminf(22, room / nrow));   /* (a big family: closer rows) */
    const char* note = NULL;
    int shown = 0;
    for (; shown < nrow && (shown + 1) * rh <= room + 0.5f; shown++) {
        const float ry = ty + shown * rh, ix = cx + row[shown].depth * 16;
        const DpEnt* at = &dp[row[shown].ent];
        const int here = at == e;
        if (here) fill_round(ix - 4, ry, cx + cw - ix + 8, rh - 2, 7, DP_PICK, 255);
        float nx = ix + 2;
        if (rh > 30) {
            SDL_Texture* s = dp_sprite(row[shown].ent);
            if (s) SDL_RenderCopyF(ren, s, NULL, &(SDL_FRect){ix, ry + 1, 32, 32});
            nx = ix + 36;
        }
        const float ly = ry + (rh > 30 ? 8 : 2);
        const float nw = text(F_TINY, nx, ly, here ? DP_MINT : DP_TEXT, 255, LEFT, dp_look[at->look].m.name);
        if (row[shown].way) {
            text(F_TINY, cx + cw, ly, DP_DIM, 255, RIGHT, fit(F_TINY, row[shown].way->text, cx + cw - nx - nw - 10));
            if (here && row[shown].way->note[0]) note = row[shown].way->note;
        }
    }
    if (shown < nrow) { char more[48]; snprintf(more, sizeof more, TRF("and %d more"), nrow - shown); text(F_TINY, cx + cw, ty - 22, DP_DIM, 255, RIGHT, more); }
    else if (note && shown * rh <= room - 26) text(F_TINY, cx, y + h - 24, DP_DIM, 255, LEFT, fit(F_TINY, note, cw));
}

/* ---- the search panel's look (its input: above) */
static void dq_summary(char* out, size_t n)   /* what is looked for, in one line */
{
    out[0] = 0;
    for (int r = DQ_ROW_GROUP; r < DQ_ROW_BUTTONS; r++) {
        const int on = r == DQ_ROW_NAME ? dq.name[0] != 0 : *dq_field(r) != 0;
        if (on) snprintf(out + strlen(out), n - strlen(out), "%s%s", out[0] ? ", " : "", dq_value(r));
    }
    if (dq.order) snprintf(out + strlen(out), n - strlen(out), "%s%s", out[0] ? " · " : "", dq_value(DQ_ROW_ORDER));
}
static void dq_draw(float x, float y, float w, float h)
{
    static const char* const LABEL[DQ_ROWS - 1] = {"Order", "Name starts with", "Name contains", "Type", "Second type", "Colour", "Shape"};
    if (skin) ui_panel_draw(&(UiPanel){{x, y, w, h}, 0}); else dp_screen(x, y, w, h);
    item(I_DEX_SEARCH, -1, x, y, w, h, 0);   /* (a tap on the panel's empty parts: taken here, not by what is under it) */
    const float cx = x + 18, cw = w - 36;
    dp_heading(cx, y + 16, "Search");
    char n[48]; snprintf(n, sizeof n, TRF("%d found"), dp_vn);
    text(F_TINY, cx + cw, y + 14, dp_vn ? DP_DIM : DP_AMBER, 255, RIGHT, n);
    float ry = y + 44;
    const float rh = 62;
    for (int r = 0; r < DQ_ROWS - 1; r++, ry += rh) {
        text(F_TINY, cx, ry, DP_DIM, 255, LEFT, LABEL[r]);
        const float py = ry + 20, ph = 36;
        const char* v = fit(F_LABEL, dq_value(r), cw - 80);
        if (skin) {
            nui_hair(cx, py + ph - 1, cw, skin->line, 255);
            if (r == DQ_ROW_NAME) text_box(F_LABEL, cx, py, cw, ph, dq.name[0] ? C->text : C->muted, 255, v);
            else ui_picker_draw(&(UiPicker){{cx, py, cw, ph}, v, dq_row == r, 255});
        } else {
            framed(cx, py, cw, ph, ph / 2, 1.5f, DP_LINE, DP_SCREEN);
            text(F_SMALL, cx + cw / 2, py + 7, DP_TEXT, 255, CENTER, r == DQ_ROW_NAME ? v : fit(F_SMALL, dq_value(r), cw - 80));
            if (r != DQ_ROW_NAME) { text(F_SMALL, cx + 16, py + 7, DP_DIM, 255, LEFT, "<"); text(F_SMALL, cx + cw - 16, py + 7, DP_DIM, 255, RIGHT, ">"); }
        }
        if (r != DQ_ROW_NAME) {   /* a tap on an arrow's half steps that way */
            item(I_DEX_SEARCH, r * 4 + 0, cx, py, cw / 2, ph, 0);
            item(I_DEX_SEARCH, r * 4 + 1, cx + cw / 2, py, cw / 2, ph, 0);
        } else item(I_DEX_SEARCH, r * 4 + 2, cx, py, cw, ph, 0);
        if (dq_row == r) { if (skin) nui_focus(cx, py, cw, ph, 0); else { focus_r = ph / 2; focus_ring(cx, py, cw, ph); } }
    }
    /* Reset and Done side by side, the same as the page's other buttons */
    const float bw = (cw - 12) / 2, by = y + h - 58, bh = 42;
    char done[48]; snprintf(done, sizeof done, TRF("Show %d"), dp_vn);
    for (int b = 0; b < 2; b++) {
        const float bx = cx + b * (bw + 12);
        if (skin) ui_button_draw(&(UiButton){{bx, by, bw, bh}, b ? done : TR("Reset"), F_BODY, b == 1, 1});
        else { framed(bx, by, bw, bh, bh / 2, 1.5f, DP_LINE, DP_SCREEN); text(F_BODY, bx + bw / 2, by + 9, DP_TEXT, 255, CENTER, b ? done : "Reset"); }
        item(I_DEX_SEARCH, DQ_ROW_BUTTONS * 4 + b, bx, by, bw, bh, 0);
        if (dq_row == DQ_ROW_BUTTONS && dq_btn == b) { if (skin) nui_focus(bx, by, bw, bh, bh / 2); else { focus_r = bh / 2; focus_ring(bx, by, bw, bh); } }
    }
}

static void draw_pokedex(void)
{
    if (skin) {
        nui_background();
    }
    else {
        fill(0, 0, 1280, 720, ld->pal->backdrop, 255);
        if (bg_tex) { SDL_SetTextureAlphaMod(bg_tex, 70); SDL_RenderCopyF(ren, bg_tex, NULL, &(SDL_FRect){0, 0, 1280, 720}); SDL_SetTextureAlphaMod(bg_tex, 255); }
        /* the launcher's sheet, a title line over the three screens */
        fill_round(16, 74, 1248, 608, 16, C->group_line, 255);
        fill_round(17, 75, 1246, 606, 15, DP_SHELL, 255);
    }
    if (!skin) {   /* (the new look's top bar names the page) */
        fill(34, 124, 1212, 1, C->row_line, 255);
        text(F_H2, 40, 86, DP_TEXT, 255, LEFT, T_pokedex_title);
    }
    frame_step("page");   /* (why: its first draw took 165 ms of a frame on the console: the parts named in the slow-frame line) */
    dx_load();
    frame_step("dex: the disc");
    if (dx_n <= 0) {
        char why[300];
        snprintf(why, sizeof why, TRF("The Pokédex is read from your game disc, and it can't be: %s"), dx_why[0] ? TR(dx_why) : TR("the disc has no Pokémon data."));
        dp_screen(32, 140, 1216, 524);
        text_wrap(F_BODY, 60, 170, 1160, DP_DIM, 255, why, 1);
        return;
    }
    dp_update();
    frame_step("dex: later generations");
    dp_view_make();
    frame_step("dex: the list");
    dex_cry_tick();
    /* (loading and errors only: quiet, at the title line's right end; the new look: in the stage's foot, over it) */
    if (!skin && dp_state == 1) text(F_TINY, 1240, 96, DP_DIM, 255, RIGHT, "Reading the later generations...");
    else if (!skin && dp_why[0]) text(F_TINY, 1240, 96, DP_DIM, 255, RIGHT, fit(F_TINY, dp_why, 900));

    /* ---- the left side: filters, then the number list */
    const float lx = skin ? 24 : 32, lw = skin ? 356 : 296, top = skin ? 86 : 140, bottom = skin ? 680 : 666;
    static const char* const FILTER[5] = {"All", "Obtainable", "Battle only", "Hidden on disc", "Later generations"};
    const int nf = dp_filters();
    /* "Later generations" comes when the files are read: the list's rows are one place further in the focus then */
    if (dp_nf_was && nf != dp_nf_was && focused_kind == I_DEX) focus[page] += nf - dp_nf_was;
    dp_nf_was = nf;
    static int counts[5];   /* (the filters' counts: made again as dp_view_make's list is, its same reasons) */
    static DexQuery c_q;
    static int c_n = -1;
    static unsigned c_gen = ~0u;
    if (c_gen != dp_gen || c_n != dp_n || memcmp(&c_q, &dq, sizeof dq)) {
        c_gen = dp_gen; c_n = dp_n; memcpy(&c_q, &dq, sizeof dq);
        for (int i = 0; i < 5; i++) { counts[i] = 0; if (i < nf) for (int k = 0; k < dp_n; k++) counts[i] += dp_matches(&dp[k], i); }
    }
    for (int i = 0; i < nf; i++) {
        const int count = counts[i];
        const float w = i == 4 ? lw : (lw - 6) / 2, fx = lx + (i & 1) * (w + 6), fy = top + (i / 2) * 34;
        char l[64]; snprintf(l, sizeof l, "%s  %d", TR(FILTER[i]), count);
        if (skin) { tab(I_DEXTAB, i, fx, top + (i / 2) * 42, w, 36, 10, F_SMALL, 8, l, i == dp_filter); continue; }
        framed(fx, fy, w, 30, 15, 1.5f, i == dp_filter ? DP_PICK : DP_LINE, i == dp_filter ? DP_PICK : DP_SCREEN);
        text(F_TINY, fx + w / 2, fy + 7, i == dp_filter ? C->tab_active : C->label, 255, CENTER, l);
        hit(I_DEXTAB, i, fx, fy, w, 30);
    }
    float ly = top + ((nf + 1) / 2) * (skin ? 42 : 34) + (skin ? 2 : 8);
    if (dq_on(&dq) || dq.order) {   /* the search in effect, one line over the list (not focusable: the rows' places stay) */
        char sum[200]; dq_summary(sum, sizeof sum);
        char cnt[32]; snprintf(cnt, sizeof cnt, TRF("%d found"), dp_vn);
        const float sw = text_width(F_TINY, cnt);
        if (skin) nui_hair(lx + 6, ly + 33, lw - 12, skin->line, 255); else framed(lx + 6, ly + 2, lw - 12, 32, 16, 1.5f, DP_LINE, DP_SCREEN);
        text_mid(F_TINY, lx + 22, ly + 18, DP_TEXT, 255, LEFT, fit(F_TINY, sum, lw - 60 - sw));
        text_mid(F_TINY, lx + lw - 22, ly + 18, DP_MINT, 255, RIGHT, cnt);
        ly += 40;
    }
    const float lh = bottom - ly, rh = skin ? 46 : 40;
    if (!skin) dp_screen(lx, ly, lw, lh);
    const int rows = list_fit(lh, rh), n = dp_vn;
    dp_rows = rows;
    if (!n) {   /* nothing listed: say why, centred in the list's place */
        wrap_center = 1;
        text_wrap(F_BODY, lx + 20, ly + 40, lw - 40, DP_TEXT, 255, "No Pokémon match.", 1);
        if (dq_on(&dq)) text_wrap(F_SMALL, lx + 20, ly + 76, lw - 40, DP_DIM, 255, "Change the search or reset it.", 1);
        wrap_center = 0;
    }
    list_follow(I_DEX, &dp_first, dp_sel, rows, n);   /* kept in view, a row of the next ones showing (as the Jukebox's songs) */
    LIST_EACH(i, dp_first, rows, n) {
        const DpEnt* e = &dp[dp_view[i]];
        const DexMon* m = &dp_look[e->look].m;
        const int on = i == dp_sel;
        const float ry = ly + 4 + (i - dp_first) * rh;
        if (skin) {   /* each entry its own strip */
            ui_row_draw(&(UiRow){{lx + 6, ry + 2, lw - 12, rh - 4}, 14, on, 0});
        }
        else if (on) { fill_round(lx + 6, ry + 1, lw - 12, rh - 2, 9, DP_PICK, 255); fill_round(lx + 6, ry + 9, 4, rh - 18, 2, DP_MINT, 255); }
        item(I_DEX, i, lx + 4, ry, lw - 8, rh, 0);
        if (is_focused(I_DEX, i)) { focus_r = 14; focus_ring(lx + 6, ry + 2, lw - 12, rh - 4); }   /* (the strip's own rect) */
        char num[8]; snprintf(num, sizeof num, "%03d", m->national);
        text_mid(F_SMALL, lx + 18, ry + rh / 2, DP_MINT, 255, LEFT, num);
        SDL_Texture* t = dp_sprite(dp_view[i]);
        if (t) { if (m->locked) SDL_SetTextureAlphaMod(t, 120); SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){lx + 56, ry + (rh - 36) / 2, 36, 36}); SDL_SetTextureAlphaMod(t, 255); }
        else if (!skin) dp_dot(lx + 74, ry + 20, 8, DP_LINE, 255);   /* (the new look: the row stays empty until it comes) */
        text_mid(F_BODY, lx + 100, ry + rh / 2, m->locked && !on ? DP_DIM : DP_TEXT, 255, LEFT, fit(F_BODY, m->name, lw - 140));
        if (m->locked) dp_lock(lx + lw - 34, ry + rh / 2 - 9, DP_DIM, on ? DP_PICK : skin ? C->group : DP_SCREEN);
        else if (skin) dp_ball(lx + lw - 27, ry + rh / 2);
    }
    if (!n) { if (dq_open) dq_draw(skin ? 904 : 880, top, skin ? 352 : 368, bottom - top); return; }

    frame_step("dex: rows");
    const DpEnt* e = dp_current();
    if (dp_form >= dp_look_count(e)) dp_form = 0;
    dp_sel_national = dp_look[e->look].m.national;
    DpLook* l = dp_current_look();
    dp_draw_stage(e, l, skin ? 400 : 344, top, skin ? 484 : 520, bottom - top);
    frame_step("dex: stage");
    if (dq_open) dq_draw(skin ? 904 : 880, top, skin ? 352 : 368, bottom - top);   /* (the search in the data's place) */
    else dp_draw_info(e, l, skin ? 904 : 880, top, skin ? 352 : 368, bottom - top);
    frame_step("dex: info");
    if (skin && (dp_state == 1 || dp_why[0]))
        text_mid(F_TINY, 642, top + (bottom - top) - 78, DP_DIM, 255, CENTER, dp_state == 1 ? "Reading the later generations..." : fit(F_TINY, dp_why, 450));
}
