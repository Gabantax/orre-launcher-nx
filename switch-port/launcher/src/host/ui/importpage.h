/* Customize's own characters (the PC page's Import a model): a rigged .glb copied to IMP_DIR on the SD card is imported
 * (model/glbimport.c), picked, and played as Wes, in either game: model/herofiles.c makes the files the game reads
 * (COLO_HERO_MODEL, host/player.c, host/xd/player.c), made for a game the first time it is played or picked there.
 * One translation unit with launcher.c.
 *
 * IMP_DIR/<name>.glb                 the player's files
 * IMP_DIR/<folder>/source.glb        a copy of an imported one, model.pkx its converted model
 *                  info.txt          "file\t<name>\t<size>", then "clip\t<frames>\t<name>" a line
 *                  roles.txt         the animations it stands, walks and runs with ("0 1 -1"), when the player picked
 *                  game-colosseum/, game-xd/   field.dat, battle.pkx, (XD) fit.txt, vehicles/, made.txt
 * IMP_DIR/selected.txt               the folder played */
#include "glbimport.h"
#include "herofiles.h"

#define IMP_DIR ORRE_DIR "/imported-models"
#define IMP_VERSION 2              /* raise when herofiles.c or glbimport.c make something else: the game's files are made again */
#define IMP_MAX 24
#define IMP_CLIPS 64
#define IMP_SHOWN 6

typedef struct { char folder[64], file[128]; long size; int imported, nclips, frames[IMP_CLIPS], roles[HERO_ROLES]; char clip[IMP_CLIPS][64]; } ImpEntry;
static ImpEntry* imps;             /* imported ones, then the files not yet imported */
static int nimps, imp_first, imp_busy, imp_busy_row;   /* (imp_open_, imp_selected_: launcher.c) */

static int imp_name_ok(const char* s)   /* a folder of ours: nothing outside IMP_DIR is ever touched */
{
    size_t n = strlen(s);
    return n && n < 60 && strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789-") == n;
}
static void imp_path(char* out, size_t n, const char* folder, const char* file) { snprintf(out, n, IMP_DIR "/%s%s%s", folder, file[0] ? "/" : "", file); }

static unsigned char* imp_read(const char* path, size_t limit, size_t* size)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    unsigned char* d = n > 0 && (size_t)n <= limit && !fseek(f, 0, SEEK_SET) ? malloc((size_t)n) : NULL;
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = NULL; }
    fclose(f);
    if (d) *size = (size_t)n;
    return d;
}
static int imp_write(const char* path, const void* data, size_t n)
{
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    const int ok = fwrite(data, 1, n, f) == n;
    return !fclose(f) && ok;
}

static void imp_selected_load(void)
{
    char line[96] = "";
    FILE* f = fopen(IMP_DIR "/selected.txt", "r");
    if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    line[strcspn(line, "\r\n")] = 0;
    snprintf(imp_selected_, sizeof imp_selected_, "%s", imp_name_ok(line) ? line : "");
}
/* folder "" or NULL: the game's own hero again */
static void imp_select(const char* folder)
{
    snprintf(imp_selected_, sizeof imp_selected_, "%s", folder ? folder : "");
    if (!imp_selected_[0]) { remove(IMP_DIR "/selected.txt"); return; }
    if (!imp_write(IMP_DIR "/selected.txt", imp_selected_, strlen(imp_selected_))) say("Couldn't save the choice. Check the SD card.");
}

static int imp_info(const char* folder, ImpEntry* e)
{
    char path[512], line[256];
    memset(e, 0, sizeof *e);
    imp_path(path, sizeof path, folder, "info.txt");
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    snprintf(e->folder, sizeof e->folder, "%s", folder);
    e->imported = 1;
    GlbClip clips[IMP_CLIPS];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char* a = strchr(line, '\t');
        char* b = a ? strchr(a + 1, '\t') : NULL;
        if (!b) continue;
        *a++ = 0; *b++ = 0;
        if (!strcmp(line, "file")) { snprintf(e->file, sizeof e->file, "%s", a); e->size = atol(b); }
        else if (!strcmp(line, "clip") && e->nclips < IMP_CLIPS) {
            e->frames[e->nclips] = atoi(a);
            snprintf(e->clip[e->nclips], sizeof e->clip[0], "%.63s", b);
            clips[e->nclips].frames = e->frames[e->nclips];
            snprintf(clips[e->nclips].name, sizeof clips[0].name, "%s", b);
            e->nclips++;
        }
    }
    fclose(f);
    herofiles_default_roles(clips, e->nclips, e->roles);
    imp_path(path, sizeof path, folder, "roles.txt");
    if ((f = fopen(path, "r"))) {
        int r[HERO_ROLES];
        if (fscanf(f, "%d %d %d", &r[0], &r[1], &r[2]) == 3)
            for (int i = 0; i < HERO_ROLES; i++) e->roles[i] = r[i] >= 0 && r[i] < e->nclips ? r[i] : -1;
        fclose(f);
    }
    return e->file[0] != 0;
}

static void imp_scan(void)
{
    if (!imps && !(imps = calloc(IMP_MAX * 2, sizeof *imps))) return;
    nimps = 0;
    mkdir(ORRE_DIR, 0755); mkdir(IMP_DIR, 0755);
    DIR* d = opendir(IMP_DIR);
    if (!d) return;
    struct dirent* f;
    while ((f = readdir(d)) && nimps < IMP_MAX) if (imp_name_ok(f->d_name) && imp_info(f->d_name, &imps[nimps])) nimps++;
    const int made = nimps;
    rewinddir(d);
    while ((f = readdir(d)) && nimps < IMP_MAX * 2) {
        const size_t n = strlen(f->d_name);
        if (n < 5 || n >= sizeof imps->file || strcasecmp(f->d_name + n - 4, ".glb") || f->d_name[0] == '.') continue;
        char path[512];
        struct stat st;
        snprintf(path, sizeof path, IMP_DIR "/%s", f->d_name);
        if (stat(path, &st) || !S_ISREG(st.st_mode)) continue;
        int known = 0;
        for (int i = 0; i < made; i++) known |= !strcmp(imps[i].file, f->d_name) && imps[i].size == (long)st.st_size;
        if (known) continue;
        ImpEntry* e = &imps[nimps++];
        memset(e, 0, sizeof *e);
        snprintf(e->file, sizeof e->file, "%s", f->d_name);
        e->size = (long)st.st_size;
    }
    closedir(d);
}

static void imp_import(const ImpEntry* e)
{
    char from[512], path[512], folder[64], why[256] = "";
    snprintf(from, sizeof from, IMP_DIR "/%s", e->file);
    size_t n = 0;
    unsigned char* glb = imp_read(from, GLB_MAX_FILE, &n);
    if (!glb) { say("%s can't be read, or is over %u MB.", e->file, GLB_MAX_FILE >> 20); return; }
    GlbModel m;
    if (!glb_convert(glb, n, NULL, &m, why, sizeof why)) { say("%s", why); free(glb); return; }
    if (m.joints && !herofiles_stands(m.pkx, m.size, why, sizeof why)) { say("The game's moves can't be put on this model: %s", TR(why)); goto done; }
    if (!m.joints) { say("This model has no skeleton, so it can't be played. Rig it (Mixamo does this for free), then import it again."); goto done; }
    size_t k = 0;
    for (const char* p = e->file; *p && p < e->file + strlen(e->file) - 4 && k < 36; p++) {
        const char c = (char)tolower((unsigned char)*p);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) folder[k++] = c;
        else if (k && folder[k - 1] != '-') folder[k++] = '-';
    }
    while (k && folder[k - 1] == '-') k--;
    if (!k) k = (size_t)snprintf(folder, sizeof folder, "model");
    folder[k] = 0;
    struct stat st;
    imp_path(path, sizeof path, folder, "");
    for (int i = 2; !stat(path, &st) && i < 100; i++) { snprintf(folder + k, sizeof folder - k, "-%d", i); imp_path(path, sizeof path, folder, ""); }
    if (mkdir(path, 0755)) { say("Couldn't keep the model. Check the SD card."); goto done; }
    static char info[IMP_CLIPS * 96 + 256];
    size_t at = (size_t)snprintf(info, sizeof info, "file\t%s\t%ld\n", e->file, e->size);
    for (int i = 0; i < m.nclips && i < IMP_CLIPS && at < sizeof info - 96; i++) {
        char name[64];
        snprintf(name, sizeof name, "%.63s", m.clips[i].name);
        for (char* p = name; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
        at += (size_t)snprintf(info + at, sizeof info - at, "clip\t%d\t%s\n", m.clips[i].frames, name);
    }
    imp_path(path, sizeof path, folder, "source.glb");
    int ok = imp_write(path, glb, n);
    imp_path(path, sizeof path, folder, "model.pkx");
    ok = ok && imp_write(path, m.pkx, m.size);
    imp_path(path, sizeof path, folder, "info.txt");
    ok = ok && imp_write(path, info, at);   /* (last: a folder without it is left out of the list) */
    if (!ok) { imp_path(path, sizeof path, folder, ""); remove_tree(path); say("Couldn't keep the model. Is the SD card full?"); goto done; }
    imp_select(folder);
    if (m.warnings[0]) { m.warnings[strcspn(m.warnings, "\n")] = 0; say("Imported. %s", TR(m.warnings)); }
    else say("Imported %s: you play the story as it.", e->file);
done:
    glb_model_free(&m);
    free(glb);
}

/* this game's folder of a character's files */
static const char* imp_game_dir(void) { return this_xd() ? "game-xd" : "game-colosseum"; }
/* made.txt's line for these animations; 1 when this game's files were made for it */
static int imp_made(const ImpEntry* e, char* want, size_t n)
{
    char path[512], file[64], have[64] = "";
    snprintf(want, n, "%d %d %d %d\n", IMP_VERSION, e->roles[0], e->roles[1], e->roles[2]);
    snprintf(file, sizeof file, "%s/made.txt", imp_game_dir());
    imp_path(path, sizeof path, e->folder, file);
    FILE* f = fopen(path, "r");
    if (f) { if (!fgets(have, sizeof have, f)) have[0] = 0; fclose(f); }
    return !strcmp(have, want);
}

/* each file of `out` into the game's folder (vehicles/<archive>/ made on the way) */
static int imp_write_files(const char* folder, const HeroOut* out)
{
    for (int i = 0; i < out->n; i++) {
        char file[128], path[512];
        snprintf(file, sizeof file, "%s/%s", imp_game_dir(), out->file[i].path);
        imp_path(path, sizeof path, folder, file);
        for (char* p = path + strlen(IMP_DIR) + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(path, 0755); *p = '/'; }
        if (!imp_write(path, out->file[i].data.data, out->file[i].data.size)) return 0;
    }
    return 1;
}

/* The game's files for `folder`, made when they aren't there or were made for other animations. 1 when they are there. */
static int imp_make(const char* folder, char* why, size_t ws)
{
    ImpEntry* e = malloc(sizeof *e);
    if (!e || !imp_info(folder, e)) { free(e); snprintf(why, ws, TRF("the imported model is missing")); return 0; }
    char path[512], file[64], want[64];
    if (imp_made(e, want, sizeof want)) { free(e); return 1; }
    snprintf(file, sizeof file, "%s/made.txt", imp_game_dir());
    imp_path(path, sizeof path, folder, file);
    remove(path);
    imp_path(path, sizeof path, folder, imp_game_dir());
    remove_tree(path);
    unsigned char* glb = NULL;
    size_t nglb = 0;
    GlbModel m = {0};   /* (converted anew from the copy of the .glb: model.pkx on the card is only for looking at) */
    static HeroOut out;
    char iso[768];
    int ok = 0;
    imp_path(path, sizeof path, folder, "source.glb");
    glb = imp_read(path, GLB_MAX_FILE, &nglb);
    if (!glb) snprintf(why, ws, TRF("the imported model's files are missing"));
    else if (!disc_in(this_xd() ? ORRE_DIR "/pokemon-xd" : ORRE_DIR "/colosseum", iso, sizeof iso)) snprintf(why, ws, TRF("the game's disc is missing"));
    else if (glb_convert(glb, nglb, NULL, &m, why, ws)) ok = herofiles_build(iso, this_xd(), glb, nglb, m.pkx, m.size, e->roles, &out, why, ws);
    if (ok) {
        if (out.rides_failed[0]) colo_log("launcher: imported character %s: rides: %s\n", folder, out.rides_failed);
        imp_path(path, sizeof path, folder, imp_game_dir());
        mkdir(path, 0755);
        ok = imp_write_files(folder, &out);
        imp_path(path, sizeof path, folder, file);
        ok = ok && imp_write(path, want, strlen(want));
        if (!ok) snprintf(why, ws, TRF("the SD card is full or failing"));
        herofiles_free(&out);
    }
    free(glb); glb_model_free(&m); free(e);
    return ok;
}

/* env_save's lines for the picked character (they come after the Play the story as row's, so they win): the story as Wes
 * with its models. Returns how many characters were written. */
static size_t imp_env(char* out, size_t n)
{
    imp_selected_load();
    if (!imp_selected_[0]) return 0;
    char why[256] = "", folder[512];
    if (!imp_make(imp_selected_, why, sizeof why)) {
        colo_log("launcher: imported character %s: %s\n", imp_selected_, why);
        say("Your character can't be used: %s", TR(why));
        return 0;
    }
    imp_path(folder, sizeof folder, imp_selected_, imp_game_dir());
    const int k = snprintf(out, n, "COLO_PLAYER=wes\nCOLO_HERO_MODEL=%s\n", folder);
    return k > 0 && (size_t)k < n ? (size_t)k : 0;
}

/* ---------------------------------------------------------------- the dialog */

static void imp_show(void)
{
    imp_selected_load();
    imp_scan();
    imp_open_ = 1; imp_first = 0; focus[P_CUSTOMIZE] = 0;
}
/* (with the picked character's files not made yet, or for other animations: made now, behind the note, so Play doesn't) */
static void imp_close(void)
{
    char want[64];
    int i = 0;
    while (i < nimps && !(imps[i].imported && !strcmp(imps[i].folder, imp_selected_))) i++;
    if (imp_busy_row != -2 && i < nimps && !imp_made(&imps[i], want, sizeof want)) { imp_busy = 1; imp_busy_row = -2; return; }
    imp_busy_row = -1;
    imp_open_ = 0; focus_want(I_IMP_OPEN, 0);
}

/* Play with a character picked for which this game's files aren't made (picked in the other game): the dialog, closing,
 * makes them, and Play is pressed again. After a failure Play goes on (env_save says why and leaves the game's hero). */
static char imp_failed_[72];
static int imp_play_pending(void)
{
    char key[72], want[64], iso[768];
    imp_selected_load();
    if (!imp_selected_[0]) return 0;
    snprintf(key, sizeof key, "%d%s", this_xd(), imp_selected_);
    ImpEntry* e = malloc(sizeof *e);
    const int pending = e && strcmp(key, imp_failed_) && imp_info(imp_selected_, e) && !imp_made(e, want, sizeof want)
        && disc_in(this_xd() ? ORRE_DIR "/pokemon-xd" : ORRE_DIR "/colosseum", iso, sizeof iso);
    free(e);
    if (!pending) return 0;
    go(P_CUSTOMIZE);
    imp_show();
    imp_busy = 1; imp_busy_row = -2;
    return 1;
}

/* the entry in the selection, or -1 */
static int imp_current(void)
{
    for (int i = 0; i < nimps; i++) if (imps[i].imported && !strcmp(imps[i].folder, imp_selected_)) return i;
    return -1;
}

static void imp_draw(void)
{
    if (imp_busy == 2) {   /* (the note below has been shown: now the work) */
        if (imp_busy_row >= 0 && imp_busy_row < nimps) {
            if (imps[imp_busy_row].imported) {
                char why[256] = "";
                if (imp_make(imps[imp_busy_row].folder, why, sizeof why)) say("Ready: you play the story as it.");
                else say("Picked, but not ready yet: %s", TR(why));
            } else imp_import(&imps[imp_busy_row]);
        }
        imp_busy = 0;
        imp_scan();
        if (imp_busy_row == -2) {   /* closing */
            char why[256] = "";
            if (imp_selected_[0] && !imp_make(imp_selected_, why, sizeof why)) {
                snprintf(imp_failed_, sizeof imp_failed_, "%d%s", this_xd(), imp_selected_);
                say("Your character can't be used: %s", TR(why));
            }
            imp_close();
            return;
        }
    }
    nitems = 0;
    const float mw = 760, mh = 640, mx = (1280 - mw) / 2, my = (720 - mh) / 2;
    modal(mx, my, mw, mh);
    text(F_H2, mx + 28, my + 16, C->text, 255, LEFT, "Your own characters");
    text(F_TINY, mx + 28, my + 50, C->muted, 255, LEFT, "Copy rigged .glb files to switch/orre-launcher/imported-models on the SD card.");
    if (imp_busy) {
        imp_busy = 2;
        text(F_LABEL, mx + mw / 2, my + mh / 2, C->label, 255, CENTER, "Working on it, this takes a moment…");
        return;
    }
    const int rows = nimps + 1;
    if (focused_kind == I_IMP_ROW) {   /* keep the focused row in view, the next one showing */
        if (focused_arg - 1 < imp_first) imp_first = focused_arg - 1;
        if (focused_arg + 2 > imp_first + IMP_SHOWN) imp_first = focused_arg + 2 - IMP_SHOWN;
    }
    if (imp_first > rows - IMP_SHOWN) imp_first = rows - IMP_SHOWN;
    if (imp_first < 0) imp_first = 0;
    group_box(mx + 24, my + 76, mw - 48, IMP_SHOWN * 40 + 8);
    for (int r = imp_first; r < rows && r < imp_first + IMP_SHOWN; r++) {
        const int i = r - 1;
        const int on = i < 0 ? !imp_selected_[0] : imps[i].imported && !strcmp(imps[i].folder, imp_selected_);
        const float y = list_row(I_IMP_ROW, r, mx + 24, my + 76, mw - 48, 40, r, imp_first, on, 1);
        char label[180];
        if (i < 0) snprintf(label, sizeof label, TRF("The save's own hero"));
        else if (imps[i].imported) snprintf(label, sizeof label, "%.120s", imps[i].file);
        else snprintf(label, sizeof label, TRF("Import %.120s"), imps[i].file);
        text(F_LABEL, mx + 48, y + 8, C->label, 255, LEFT, fit(F_LABEL, label, (int)mw - 96));
    }
    float y = my + 76 + IMP_SHOWN * 40 + 22;
    const int cur = imp_current();
    if (cur >= 0) {
        static const char* const NAMES[HERO_ROLES] = {"Standing", "Walking", "Running"};
        for (int r = 0; r < HERO_ROLES; r++, y += 46) {
            const int clip = imps[cur].roles[r];
            text(F_LABEL, mx + 28, y + 8, C->label, 255, LEFT, NAMES[r]);
            stepper(I_IMP_ROLE, r, mx + 200, y, mw - 228, 40, F_SMALL, 12, C->text, clip >= 0 ? fit(F_SMALL, imps[cur].clip[clip], (int)mw - 320) : "Wes's", imps[cur].nclips > 0, 0);
        }
        button(I_IMP_REMOVE, 0, mx + 24, my + mh - 58, 220, 42, "Remove this one", 1);
    }
    button(I_IMP_CLOSE, 0, mx + mw - 244, my + mh - 58, 220, 42, "Close", 1);
}

static void imp_activate(int kind, int arg, int dir)
{
    const int cur = imp_current();
    if (kind == I_IMP_OPEN) imp_show();
    else if (kind == I_IMP_CLOSE) imp_close();
    else if (kind == I_IMP_ROW) {
        const int i = arg - 1;
        if (i < 0) { imp_select(NULL); say("Each save will use its own hero."); }
        else if (i < nimps) {
            if (imps[i].imported) imp_select(imps[i].folder);
            imp_busy = 1; imp_busy_row = i;
        }
    } else if (kind == I_IMP_ROLE && cur >= 0 && arg >= 0 && arg < HERO_ROLES) {
        ImpEntry* e = &imps[cur];
        /* -1 (Wes's), then each animation */
        e->roles[arg] = (e->roles[arg] + 1 + (dir < 0 ? e->nclips : 1)) % (e->nclips + 1) - 1;
        char path[512], line[64];
        imp_path(path, sizeof path, e->folder, "roles.txt");
        const int n = snprintf(line, sizeof line, "%d %d %d\n", e->roles[0], e->roles[1], e->roles[2]);
        if (!imp_write(path, line, (size_t)n)) say("Couldn't save the choice. Check the SD card.");
    } else if (kind == I_IMP_REMOVE && cur >= 0 && imp_name_ok(imps[cur].folder)) {
        char path[512];
        imp_path(path, sizeof path, imps[cur].folder, "");
        remove_tree(path);
        imp_select(NULL);
        imp_scan();
        say("Removed.");
    }
}
