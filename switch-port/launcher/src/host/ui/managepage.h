/* The Manage game category, the last one of the Settings (draw_settings calls draw_manage): the PC launcher's "Manage game" tab (src/index.html pane-manage) as far as it makes sense on the console.
 * Kept: Your disc file, Disk space (see what takes room on the SD card, Free up space), and the Launcher tab's Crash reports
 * (how many, the newest one's name, delete). Left out, as on the switch.json panes line: Update/Rebuild game, Setup files,
 * Build tools and Game source (the Switch gets a finished NRO, nothing is built here), the clipboard and folder buttons of
 * Crash reports (no clipboard, no file manager), Send logs (nothing is sent), Auto-update (a new NRO). The saves' backups
 * are the Saves page. The category has no page of its own: its buttons' activate / answer go through the Settings page's entries in PAGES. One translation unit with launcher.c, after storypage.h: its widgets (ui.h), say(), asking. */
#include <sys/statvfs.h>

/* the folders/files whose size is shown and that can be deleted: logs, crash reports, the shader cache (cache/mesa), the launcher art cache */
enum { MN_LOGS, MN_CRASH, MN_SHADER, MN_ART, MN_N };
static struct { long long bytes; int files; } mn[MN_N];
static long long mn_backups, mn_disc, mn_free = -1, mn_total;
static char mn_newest[96];
static const void* mn_for;   /* the game the numbers are of (a switch of game scans again) */
/* The scan walks the Shader cache's thousands of files (a stat each, slow on the SD card), and so does deleting it: both run on
 * one worker thread, the page shows "counting..." / "deleting..." (buttons grey) until it is done. The worker uses a private
 * copy of the paths (gpath() is not thread safe) and hands the numbers over under mn_mu; drawing and say() stay on the main
 * thread (the worker leaves its verdict in mn_verdict, the next draw says it). A delete is always followed by a new scan. */
static pthread_mutex_t mn_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t mn_thread; static int mn_thread_on;   /* the worker is joined, never detached: the launcher must have no thread left when its NRO ends (mn_stop) */
static volatile int mn_quit;   /* set by mn_stop: scan and delete stop at the next entry */
static int mn_busy, mn_dirty = 1;   /* working now; the numbers are stale (a switch of game) */
static int mn_del_mask, mn_deleting, mn_verdict;   /* what to delete (bit per MN_*), doing so now, 1 all went / 2 some did not / 0 nothing to say */
static int mn_asked;   /* the delete mask the open question is about */
static struct { char path[MN_N][768], backups[768], disc[768]; } mn_job;

/* the size of everything below path (a file too), and how many files */
static void mn_walk(const char* path, long long* bytes, int* files)
{
    struct stat st;
    if (mn_quit || stat(path, &st)) return;
    if (!S_ISDIR(st.st_mode)) { *bytes += st.st_size; (*files)++; return; }
    DIR* d = opendir(path);
    if (!d) return;
    struct dirent* e;
    char p[768];
    while (!mn_quit && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        mn_walk(p, bytes, files);
    }
    closedir(d);
}

static const char* mn_path(int c)
{
    return c == MN_LOGS ? gpath("/logs") : c == MN_CRASH ? gpath("/crashes") : c == MN_SHADER ? gpath("/cache/mesa") : gpath("/cache/launcher-art.bin");
}

static int mn_delete(int c);

static void* mn_worker(void* arg)
{
    (void)arg;
    int del_ok = 1;
    for (int c = 0; c < MN_N; c++) if (mn_del_mask & 1 << c) del_ok &= mn_delete(c);
    long long bytes[MN_N] = {0}, backups = 0, discsz = 0, fr = -1, tot = 0;
    int files[MN_N] = {0}, n = 0;
    char newest[96] = "";
    for (int c = 0; c < MN_N; c++) mn_walk(mn_job.path[c], &bytes[c], &files[c]);
    mn_walk(mn_job.backups, &backups, &n);
    struct stat st;
    if (mn_job.disc[0] && !stat(mn_job.disc, &st)) discsz = st.st_size;
    DIR* d = opendir(mn_job.path[MN_CRASH]);   /* the newest report: the names carry the time, so the greatest is it */
    if (d) {
        struct dirent* e;
        while ((e = readdir(d))) if (strstr(e->d_name, "crash") && strcmp(e->d_name, newest) > 0) snprintf(newest, sizeof newest, "%s", e->d_name);
        closedir(d);
    }
    struct statvfs sv;
    if (!statvfs("sdmc:/", &sv)) { fr = (long long)sv.f_bavail * sv.f_frsize; tot = (long long)sv.f_blocks * sv.f_frsize; }
    pthread_mutex_lock(&mn_mu);
    for (int c = 0; c < MN_N; c++) { mn[c].bytes = bytes[c]; mn[c].files = files[c]; }
    mn_backups = backups; mn_disc = discsz; mn_free = fr; mn_total = tot;
    snprintf(mn_newest, sizeof mn_newest, "%s", newest);
    if (mn_del_mask) mn_verdict = del_ok ? 1 : 2;
    mn_del_mask = 0; mn_deleting = 0; mn_busy = 0;
    pthread_mutex_unlock(&mn_mu);
    return NULL;
}

/* main thread only: starts the worker (first deleting the categories in `del`, a bit each) unless it runs; 1 when it started.
 * A dirty page is picked up again by the next draw. */
static int mn_start(int del)
{
    pthread_mutex_lock(&mn_mu);
    const int run = !mn_busy;
    if (run) { mn_busy = 1; mn_deleting = del != 0; mn_del_mask = del; }
    pthread_mutex_unlock(&mn_mu);
    if (!run) return 0;
    for (int c = 0; c < MN_N; c++) snprintf(mn_job.path[c], sizeof mn_job.path[c], "%s", mn_path(c));
    snprintf(mn_job.backups, sizeof mn_job.backups, "%s", BACKUPS);
    snprintf(mn_job.disc, sizeof mn_job.disc, "%s", disc);
    mn_for = gm; mn_dirty = 0;
    if (mn_thread_on) { pthread_join(mn_thread, NULL); mn_thread_on = 0; }   /* (the last run has ended: mn_busy was clear) */
    if (pthread_create(&mn_thread, NULL, mn_worker, NULL)) { pthread_mutex_lock(&mn_mu); mn_busy = mn_deleting = mn_del_mask = 0; pthread_mutex_unlock(&mn_mu); return 0; }
    mn_thread_on = 1;
    return 1;
}

/* the launcher closing: the worker stops at its next entry and is joined (a scan of cache/mesa takes minutes; a thread still
 * running when the NRO returns to the Homebrew loader leaves it with a dead thread's stack and code) */
static void mn_stop(void)
{
    mn_quit = 1;
    if (mn_thread_on) { pthread_join(mn_thread, NULL); mn_thread_on = 0; }
    mn_busy = mn_deleting = mn_del_mask = 0;
    mn_quit = 0;
}

static void mn_fmt(long long b, char* out, size_t n)
{
    if (b >= 1 << 30) snprintf(out, n, "%.1f GB", b / 1073741824.0);
    else if (b >= 1 << 20) snprintf(out, n, "%.1f MB", b / 1048576.0);
    else snprintf(out, n, "%lld KB", (b + 1023) / 1024);
}

/* everything in a folder, the folder stays; `keep` (a name's start, or NULL) stays too */
static int mn_empty(const char* dir, const char* keep)
{
    DIR* d = opendir(dir);
    if (!d) return 1;
    int ok = 1;
    struct dirent* e;
    char p[768];
    while (!mn_quit && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (keep && !strncmp(e->d_name, keep, strlen(keep))) continue;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        remove_tree(p);
        struct stat st;
        if (!stat(p, &st)) ok = 0;
    }
    closedir(d);
    return ok;
}

/* worker thread: deletes category c from the job's paths; returns 1 when it all went */
static int mn_delete(int c)
{
    const char* path = mn_job.path[c];
    if (c == MN_ART) return !remove(path) || errno == ENOENT;
    char keep[128] = "";
    if (c == MN_LOGS) {   /* this run's log is open and being written: the newest log (and its profile) stay */
        DIR* d = opendir(path);
        if (d) {
            struct dirent* e;
            char newest[128] = "";
            while ((e = readdir(d))) { const size_t l = strlen(e->d_name); if (l > 4 && !strcmp(e->d_name + l - 4, ".log") && strcmp(e->d_name, newest) > 0) snprintf(newest, sizeof newest, "%s", e->d_name); }
            closedir(d);
            if (newest[0]) snprintf(keep, sizeof keep, "%.*s", (int)strlen(newest) - 4, newest);
        }
    }
    return mn_empty(path, keep[0] ? keep : NULL);
}

static void man_enter(void) { mn_dirty = 1; }   /* the category scans again when it draws (draw_settings calls this on arriving at it) */

/* a delete is the worker's; the question first for what is costly to get back (the shader cache) or reaches several folders */
static void mn_delete_start(int mask)
{
    if (!mn_start(mask)) say("Busy, try again in a moment.");
}

static void man_activate(int kind, int arg)
{
    if (kind == I_MN_CLEAN) { mn_asked = 1 << MN_LOGS | 1 << MN_CRASH | 1 << MN_ART; asking = "Free up space? The logs, the crash reports and the launcher's picture cache are deleted. Your disc file, saves, mods and backups stay."; asking_kind = I_MN_CLEAN; return; }
    mn_asked = 1 << arg;
    if (arg == MN_SHADER) { asking = "Delete the shader cache? The next start of the game prepares every shader again: the first start takes a few minutes."; asking_kind = I_MN_DELETE; return; }
    mn_delete_start(mn_asked);
}

static void man_answer(void) { mn_delete_start(mn_asked); }

/* one row of a box: title, the line under it, the size at the right, a Delete button (c >= 0); ry from list_row */
static void mn_row(float x, float ry, float w, const char* title, const char* detail, const char* right, int c, int enabled)
{
    text(F_LABEL, x + 20, ry + 6, C->label, 255, LEFT, title);
    text(F_SMALL, x + 20, ry + 32, C->muted, 255, LEFT, detail);
    if (right) text(F_BODY, x + w - 20 - 150 - 14, ry + 16, C->label, 255, RIGHT, right);
    if (c >= 0) button(I_MN_DELETE, c, x + w - 20 - 150, ry + 6, 150, 42, "Delete", enabled);
}

#define MN_RH 52.0f   /* the rows' height */
/* the category's content in the Settings' pane (x, w: the pane; top: its first y). It is about 460 px high, the pane 570: no scrolling. */
static void draw_manage(float x, float top, float w)
{
    if (mn_for != gm || mn_dirty) mn_start(0);
    pthread_mutex_lock(&mn_mu);
    const int busy = mn_busy, deleting = mn_deleting, verdict = mn_verdict;
    mn_verdict = 0;
    pthread_mutex_unlock(&mn_mu);   /* the numbers are only read while idle: the worker writes them just before clearing mn_busy */
    if (verdict) say(verdict == 1 ? "Deleted." : "Some files could not be deleted.");
    const char* const wait = deleting ? "deleting..." : "counting...";
    float y = top + 8;
    char v[256], s[32];
    group_title(x, y + 10, "Files");
    y += 36;
    group_box(x, y, w, 2 * MN_RH + 8);
    mn_fmt(mn_disc, s, sizeof s);
    snprintf(v, sizeof v, "%s", disc[0] ? disc : TR("No disc file found."));
    mn_row(x, list_row(-1, 0, x, y, w, MN_RH, 0, 0, 0, 1), w, "Your disc file", v, !disc[0] ? NULL : busy ? wait : s, -1, 0);
    char fr[32], tot[32];
    if (busy) snprintf(v, sizeof v, TRF("Counting the SD card..."));
    else if (mn_free >= 0) { mn_fmt(mn_free, fr, sizeof fr); mn_fmt(mn_total, tot, sizeof tot); snprintf(v, sizeof v, TRF("%s free of %s on the SD card"), fr, tot); }
    else snprintf(v, sizeof v, TRF("The SD card's size could not be read."));
    mn_row(x, list_row(-1, 0, x, y, w, MN_RH, 1, 0, 0, 1), w, "SD card", v, NULL, -1, 0);
    y += 2 * MN_RH + 8 + 10;
    group_title(x, y + 10, "Disk space");
    y += 36;
    static const char* const title[MN_N] = {"Logs", "Crash reports", "Shader cache", "Launcher pictures"};
    static const char* const note[MN_N] = {
        "What each start of the game wrote. The newest log stays.",
        "Written when the game crashes.",
        "The prepared shaders. The first start after deleting takes a few minutes.",
        "The game's logo and backdrop, read from your disc again at the next start."};
    group_box(x, y, w, (MN_N + 1) * MN_RH + 10);
    for (int c = 0; c < MN_N; c++) {
        mn_fmt(mn[c].bytes, s, sizeof s);
        if (c == MN_CRASH && mn[c].files && !busy) snprintf(v, sizeof v, TRF("Newest: %s"), mn_newest);
        else snprintf(v, sizeof v, "%s", note[c]);
        char right[48]; snprintf(right, sizeof right, "%s", busy ? wait : mn[c].files ? s : TR("none"));
        mn_row(x, list_row(-1, 0, x, y, w, MN_RH, c, 0, 0, 1), w, title[c], v, right, c, !busy && mn[c].files > 0);
    }
    const float ry = list_row(-1, 0, x, y, w, MN_RH, MN_N, 0, 0, 1);
    mn_fmt(mn_backups, s, sizeof s);
    if (busy) snprintf(v, sizeof v, TRF("Save backups: %s"), wait);
    else snprintf(v, sizeof v, TRF("Save backups take %s (Saves page). They are never deleted here."), s);
    text(F_SMALL, x + 20, ry + 20, C->muted, 255, LEFT, v);
    button(I_MN_CLEAN, 0, x + w - 20 - 220, ry + 4, 220, 42, T_clean, !busy && mn[MN_LOGS].files + mn[MN_CRASH].files + mn[MN_ART].files > 0);
}
