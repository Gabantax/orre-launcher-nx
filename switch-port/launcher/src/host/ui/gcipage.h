/* The Saves page's Import / Export tab: the PC launcher's "Choose .gci file" and "Export .gci file" (save/gciimport.c). A Switch has no file dialog, so the
 * player copies the .gci to <orre-launcher>/gci on the SD card (one folder for both games) and picks it from this list. It
 * goes into the save in use (Your saves), which is backed up first. Export puts the save in use into the same folder, under a
 * name of its own. Part of launcher.c. */
#include "gciimport.h"

#define GCI_DIR ORRE_DIR "/gci"
#define GCI_FILES 32
#define GCI_ROWS 3
typedef struct { char name[96], why[GCI_WHY], sub[360], trainer[32]; int ok, damaged; } GciFile;
static GciFile gci_files[GCI_FILES];
static int gci_n, gci_first, gci_pick;
static char gci_result[700];   /* what the last export said (the PC's line under its button) */

static int gci_by_name(const void* a, const void* b) { return strcmp(((const GciFile*)a)->name, ((const GciFile*)b)->name); }

/* the folder's .gci files, each checked for this game (the folder is made, so it is there to copy into) */
static void gci_scan(void)
{
    gci_n = gci_first = 0;
    mkdir(GCI_DIR, 0755);
    DIR* d = opendir(GCI_DIR);
    if (!d) return;
    struct dirent* e;
    while (gci_n < GCI_FILES && (e = readdir(d))) {
        const size_t k = strlen(e->d_name);
        if (e->d_name[0] == '.' || k < 4 || k >= sizeof gci_files[0].name || strcasecmp(e->d_name + k - 4, ".gci")) continue;
        memset(&gci_files[gci_n], 0, sizeof *gci_files);
        snprintf(gci_files[gci_n++].name, sizeof gci_files[0].name, "%s", e->d_name);
    }
    closedir(d);
    qsort(gci_files, gci_n, sizeof *gci_files, gci_by_name);
    for (int i = 0; i < gci_n; i++) {
        GciFile* f = &gci_files[i];
        char path[400];
        GciSave s;
        snprintf(path, sizeof path, "%s/%s", GCI_DIR, f->name);
        if (!(f->ok = gci_read(path, this_xd(), &s, f->why))) continue;
        snprintf(f->trainer, sizeof f->trainer, "%s", s.trainer);
        f->damaged = s.damaged;
        size_t n = (size_t)snprintf(f->sub, sizeof f->sub, "%s", s.trainer[0] ? TR("Trainer ") : s.title);
        n += (size_t)snprintf(f->sub + n, sizeof f->sub - n, "%s", s.trainer);
        for (int p = 0; p < s.nparty; p++) n += (size_t)snprintf(f->sub + n, sizeof f->sub - n, "%s%s", p ? ", " : " · ", s.party[p]);
        gci_free(&s);
    }
}

static void gci_ask(int i)
{
    static char q[400];
    if (i < 0 || i >= gci_n) return;
    const GciFile* f = &gci_files[i];
    if (!f->ok) { say("%s", f->why); return; }
    char path[420];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", SAVES, card_save_file());
    snprintf(q, sizeof q, TRF("%s save %d with this Dolphin save%s%s?%s Your current save is backed up first."), !stat(path, &st) ? TR("Replace") : TR("Fill"), slot_in_use(),
             f->trainer[0] ? TR(" of ") : "", f->trainer,
             f->damaged ? TR(" Its newest copy can't be read, so your most recent progress may be missing.") : "");
    gci_pick = i;
    asking = q;
    asking_kind = I_GCI_ROW;
}

static void gci_do_import(void)
{
    char path[400], card[360], why[GCI_WHY];
    GciSave s;
    snprintf(path, sizeof path, "%s/%s", GCI_DIR, gci_files[gci_pick].name);
    snprintf(card, sizeof card, "%s", SAVES);
    if (!gci_read(path, this_xd(), &s, why)) { say("%s", why); return; }   /* (read again: the file as it is now) */
    card_changes++;   /* (launcher.c: the Pokémon page reads the save again) */
    if (!gci_import(&s, card, backup_dir, why)) say("%s", why);
    else {
        char info[520], line[80];
        snprintf(info, sizeof info, "%s/save-info.txt", card);   /* (slot_info makes the party line anew, under this trainer) */
        snprintf(line, sizeof line, "trainer=%s\ndetail=\n", s.trainer);
        write_file(info, line);
        say("Imported %s into save %d.", gci_files[gci_pick].name, slot_in_use());
    }
    gci_free(&s);
    list_backups();
    slots_list();
}

/* a file's time as the console's clock shows it, in seconds since 2000 began (a GameCube's clock has no time zone) */
static uint32_t gci_clock(time_t t)
{
    TimeCalendarTime cal; TimeCalendarAdditionalInfo info;
    if (R_SUCCEEDED(timeToCalendarTimeWithMyRule((u64)t, &cal, &info))) {
        struct tm tm = {.tm_year = cal.year - 1900, .tm_mon = cal.month - 1, .tm_mday = cal.day, .tm_hour = cal.hour, .tm_min = cal.minute, .tm_sec = cal.second};
        t = mktime(&tm);   /* (newlib's zone is UTC) */
    }
    return t > 946684800 ? (uint32_t)(t - 946684800) : 0;
}

static void gci_do_export(void)
{
    char card[360], dat[420], why[GCI_WHY];
    GciExport x;
    gci_result[0] = 0;
    snprintf(card, sizeof card, "%s", SAVES);
    if (!gci_export(card, this_xd(), gci_clock, GCI_DIR, &x, why)) { say("%s", why); return; }
    colo_log("launcher: exported %s as %s\n", card, x.file);
    /* what the PC says with it (renderer.js) */
    char* o = gci_result;
    size_t n = sizeof gci_result, k;
#define ADD(...) do { k = (size_t)snprintf(o, n, __VA_ARGS__); if (k >= n) k = n - 1; o += k; n -= k; } while (0)
    if (x.trainer[0]) ADD(TRF("Exported %s's save to %s."), x.trainer, x.file); else ADD(TRF("Exported the save to %s."), x.file);
    if (x.damaged) ADD(" %s", TR("Its newest progress could not be read, so the game will load the copy before it."));
    TbSave s;
    snprintf(dat, sizeof dat, "%s/%s", card, card_save_file());
    if (tb_save_read(dat, this_xd(), &s, why, sizeof why) == 1) {
        const int retail = this_xd() ? 8 : 3;
        int extra = 0;
        for (int b = retail; b < s.nbox; b++) for (int i = 0; i < TB_BOX; i++) extra += s.box[b].mon[i].species != 0;
        if (s.randomized) ADD(" %s", TR("This is a randomizer run: your team comes with it, but Dolphin plays the rest as the normal game."));
        if (extra) ADD(" ");
        if (extra == 1) ADD(TRF("Dolphin's game has %d PC boxes, so the Pokémon in boxes %d to 32 is not in this file."), retail, retail + 1);
        else if (extra) ADD(TRF("Dolphin's game has %d PC boxes, so the %d Pokémon in boxes %d to 32 are not in this file."), retail, extra, retail + 1);
        tb_save_free(&s);
    }
#undef ADD
    gci_scan();   /* (it is in the list now) */
}

static void draw_gci(float x, float y, float w, float bottom)
{
    group_title(x, y, "Import a Dolphin save");
    y += 26;
    const float rh = 62, gh = 74 + (gci_n ? (gci_n < GCI_ROWS ? gci_n : GCI_ROWS) : 1) * rh + 6;
    group_box(x, y, w, gh);
    char v[360];
    snprintf(v, sizeof v, TRF("Copy your North American %s .gci save to %s on the SD card. It goes into save %d (choose another under Your saves)."),
             gm->name, GCI_DIR, slot_in_use());
    text_wrap(F_SMALL, x + 20, y + 14, w - 40, C->muted, 255, v, 1);
    if (!gci_n) text(F_BODY, x + 20, y + 74 + 16, C->label, 255, LEFT, "No .gci files in the folder yet.");
    for (int k = 0; k < GCI_ROWS && gci_first + k < gci_n; k++) {
        const int i = gci_first + k;
        const GciFile* f = &gci_files[i];
        const float ry = y + 74 + k * rh;
        fill(x + 18, ry, w - 36, 1, C->row_line, 255);
        text(F_LABEL, x + 20, ry + 8, f->ok ? C->label : C->muted, 255, LEFT, fit(F_LABEL, f->name, w - 210));
        text(F_SMALL, x + 20, ry + 34, C->muted, 255, LEFT, fit(F_SMALL, f->ok ? f->sub : f->why, w - 210));
        button(I_GCI_ROW, i, x + w - 20 - 150, ry + 8, 150, 46, f->ok ? "Import" : "Why not?", 1);
    }
    if (gci_n > GCI_ROWS) {
        char more[80];
        snprintf(more, sizeof more, TRF("%d-%d of %d"), gci_first + 1, gci_first + GCI_ROWS, gci_n);
        text(F_TINY, x + w - 20, y - 26, C->muted, 255, RIGHT, more);
    }
    y += gh + 16;
    group_title(x, y, "Export to Dolphin");
    y += 26;
    group_box(x, y, w, fminf(116, bottom - 12 - y));
    text_wrap(F_SMALL, x + 20, y + 12, w - 280, C->muted, 255, "Saves your game as a .gci file to carry on in Dolphin. Your save here stays as it is.", 1);
    text_wrap(F_SMALL, x + 20, y + 40, w - 280, C->label, 255, gci_result, 1);
    button(I_GCI_EXPORT, 0, x + w - 20 - 220, y + 12, 220, 46, "Export .gci file", 1);
}
