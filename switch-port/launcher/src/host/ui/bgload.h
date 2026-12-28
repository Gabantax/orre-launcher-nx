/* bgload.h: what the pages read from the SD card and the discs, read once on a thread of its own as the launcher starts.
 *
 * why: the first visit of a page read it on the UI thread, in one frame (HW logs 2026-12-22, console handheld): the
 * Pokédex's disc text 59-99 ms, battle/data.txt 74 ms, the generations folder 125-351 ms, a save 38-67 ms, the other
 * game's ~146 backup manifests 438 ms. The player goes to a page at once after the start or a game switch, so the work
 * can't wait for a quiet moment on the UI thread. This thread reads it for both games, in the order the pages are
 * likely asked for; each page takes the result when it is there (bl_take_*), and reads it itself as before when it is
 * not there yet (the thread's copy is then dropped at bl_stop). Nothing here touches the UI's own data: every result is
 * the thread's own until the UI thread takes it, after the job's done flag (release/acquire).
 *
 * Included in launcher.c after disc_in and before the backups (list_backups uses bl_backups_known). */
#include <pthread.h>
#define TP_DATA ORRE_DIR "/battle/data.txt"   /* (as pkedit.h's) */

typedef struct {
    char iso[512];
    DexDisc* disc;               /* dexdisc_open: the Pokédex's disc tables (dx_load; dexdisc_text stays on the UI thread:
                                  * its evolution lines are worded in the menu language, which only that thread sets) */
    char save[460]; int xd;      /* the save, as the Pokémon page reads it (pk_read) */
    long long save_size, save_mtime; int save_state; TbSave save_read; char save_why[200];
    TbRun run; int run_ok;       /* its randomizer run (randpage.h rz_save_run) */
    char backups[320];           /* the game's backups folder: the manifests go into bk_cache */
    int disc_done, save_done;
} BlGame;
static struct {
    pthread_t th; int on, quit;
    BlGame g[2]; int ng;
    TbData tp; int tp_ok, tp_done, tp_taken; char tp_why[240];
    char gens[300]; int gens_done;   /* dexpage.h dp_files: the generations folder's largest file */
} bl;

/* the backups' manifests, read once (launcher.c list_backups): the thread fills it too, so under a lock */
static pthread_mutex_t bk_mu = PTHREAD_MUTEX_INITIALIZER;
static void bk_read_dir(const char* dir, const int* quit);
static void bl_lists(int gi, const char* backups_dir, const char* save, int xd, const int* quit);   /* (launcher.c: the Saves tab's lists) */

static int bl_done(const int* flag) { return __atomic_load_n(flag, __ATOMIC_ACQUIRE); }
static void bl_set(int* flag) { __atomic_store_n(flag, 1, __ATOMIC_RELEASE); }
static int bl_quit(void) { return __atomic_load_n(&bl.quit, __ATOMIC_ACQUIRE); }

static void bl_disc(BlGame* g)
{
    char why[200];
    if (g->iso[0] && !bl_quit()) {
        g->disc = dexdisc_open(g->iso, why, sizeof why);
    }
    bl_set(&g->disc_done);
}
static void bl_save(BlGame* g)
{
    struct stat st;
    if (g->save[0] && !bl_quit() && !stat(g->save, &st)) {
        g->save_size = (long long)st.st_size; g->save_mtime = (long long)st.st_mtime;
        g->save_state = tb_save_read(g->save, g->xd, &g->save_read, g->save_why, sizeof g->save_why);
        g->run_ok = tb_run_read(g->save, g->xd, &g->run) ? 1 : -1;
    } else g->save_state = -100;   /* (not read: the page reads it) */
    bl_set(&g->save_done);
}
static void bl_gens(void)
{
    off_t most = 0;
    char f[300];
    DIR* d = bl_quit() ? NULL : opendir(ORRE_DIR "/generations");
    for (struct dirent* e; d && (e = readdir(d));) {   /* (dexpage.h dp_files' rule) */
        const size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".bin") || (strncmp(e->d_name, "rules", 5) && strncmp(e->d_name, "pokemon", 7)) || strstr(e->d_name, "-packs")) continue;
        snprintf(f, sizeof f, ORRE_DIR "/generations/%s", e->d_name);
        struct stat st;
        if (stat(f, &st) || st.st_size < most || (st.st_size == most && bl.gens[0] && strcmp(f, bl.gens) > 0)) continue;
        most = st.st_size;
        snprintf(bl.gens, sizeof bl.gens, "%s", f);
    }
    if (d) closedir(d);
    bl_set(&bl.gens_done);
}
static void* bl_worker(void* arg)
{
    (void)arg;
    /* the shown game first (g[0]), page by page in the top bar's order: Saves, Pokémon (save, battle data, Pokédex),
     * Pokédex (generations); then the other game's */
    bk_read_dir(bl.g[0].backups, &bl.quit);
    bl_lists(0, bl.g[0].backups, bl.g[0].save, bl.g[0].xd, &bl.quit);
    bl_save(&bl.g[0]);
    if (!bl_quit()) { bl.tp_ok = tb_load(&bl.tp, TP_DATA, bl.tp_why, sizeof bl.tp_why); }
    bl_set(&bl.tp_done);
    bl_disc(&bl.g[0]);
    bl_gens();
    for (int i = 1; i < bl.ng; i++) {
        bk_read_dir(bl.g[i].backups, &bl.quit);
        bl_lists(i, bl.g[i].backups, bl.g[i].save, bl.g[i].xd, &bl.quit);
        bl_save(&bl.g[i]);
        bl_disc(&bl.g[i]);
    }
    return NULL;
}
static void bl_launch(void)
{
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 * 1024);
    bl.on = pthread_create(&bl.th, &a, bl_worker, NULL) == 0;
    pthread_attr_destroy(&a);
    colo_log("launcher: the pages' data: read on a thread of its own (%d games)%s\n", bl.ng, bl.on ? "" : ": no thread, each page reads its own");
}
/* the end of the launcher (launcher_stop_workers): joined, and what no page took freed */
static void bl_stop(void)
{
    if (!bl.on) return;
    __atomic_store_n(&bl.quit, 1, __ATOMIC_RELEASE);
    pthread_join(bl.th, NULL);
    bl.on = 0;
    for (int i = 0; i < bl.ng; i++) {
        BlGame* g = &bl.g[i];
        if (g->disc) dexdisc_close(g->disc);
        g->disc = NULL;
        if (g->save_state != -100 && g->save_done) tb_save_free(&g->save_read);
        g->save_state = -100;
    }
    if (bl.tp_done && bl.tp_ok && !bl.tp_taken) tb_free(&bl.tp);
    bl.tp_taken = 1;
}

/* dx_load: the disc's Pokédex tables for this iso, read by the thread (1: *disc is the caller's now) */
static int bl_take_disc(const char* iso, DexDisc** disc)
{
    for (int i = 0; i < bl.ng; i++) {
        BlGame* g = &bl.g[i];
        if (!bl_done(&g->disc_done) || !g->disc || strcmp(g->iso, iso)) continue;
        *disc = g->disc;
        g->disc = NULL;
        return 1;
    }
    return 0;
}
/* tp_ready: battle/data.txt read by the thread (1: *out is it, the caller's now; 0: not there, read it as before) */
static int bl_take_tp(TbData* out)
{
    if (!bl_done(&bl.tp_done) || bl.tp_taken || !bl.tp_ok) return 0;
    *out = bl.tp;
    bl.tp_taken = 1;
    return 1;
}
/* pk_read: the save at this path as the thread read it, when it is still the same file (size, time) */
static int bl_take_save(const char* path, int xd, long long size, long long mtime, TbSave* out, int* state, char* why, size_t wn)
{
    for (int i = 0; i < bl.ng; i++) {
        BlGame* g = &bl.g[i];
        if (!bl_done(&g->save_done) || g->save_state == -100 || g->xd != xd || strcmp(g->save, path)) continue;
        /* (another file now, or not read: the page reads it, its message then in the menu language) */
        if (g->save_size != size || g->save_mtime != mtime || g->save_state != 1) { tb_save_free(&g->save_read); g->save_state = -100; return 0; }
        *out = g->save_read; *state = g->save_state;
        snprintf(why, wn, "%s", g->save_why);
        g->save_state = -100;   /* (taken) */
        return 1;
    }
    return 0;
}
/* rz_save_run: the save's randomizer run as the thread read it, while it is still the same file (0: the caller reads it) */
static int bl_run(const char* path, int xd, int* exists, TbRun* run)
{
    struct stat st;
    for (int i = 0; i < bl.ng; i++) {
        const BlGame* g = &bl.g[i];
        if (!bl_done(&g->save_done) || !g->run_ok || g->xd != xd || strcmp(g->save, path)) continue;
        if (stat(path, &st) || (long long)st.st_size != g->save_size || (long long)st.st_mtime != g->save_mtime) return 0;
        *exists = g->run_ok == 1; *run = g->run;
        return 1;
    }
    return 0;
}
/* dp_files: the generations folder's largest file, looked for by the thread */
static int bl_take_gens(char* out, size_t n)
{
    if (!bl_done(&bl.gens_done)) return 0;
    snprintf(out, n, "%s", bl.gens);
    return 1;
}
