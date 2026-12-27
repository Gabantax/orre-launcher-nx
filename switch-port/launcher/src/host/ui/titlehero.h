/* The title's hero (model/mapbg.c's cast) as Customize says the story is played: your own character when one is picked
 * (importpage.h), else the Play the story as row (switch.storyHero), else the hero the save is stamped with, and in the
 * colours chosen for that hero (hero-colors.txt). The game's own (Wes, XD's Michael) in its own colours stays
 * titlemodels.c's actor; any other is made as Customize makes its preview (heroload.h: the hero's battle stance, its
 * model repainted by hero_preview_recolor) on the cast's thread, and kept in cache/title-hero.bin.
 *
 * What the title shows is said in a TitleHeroSpec, built on the UI thread from what is in memory (no file is read for it
 * but your own character's roles, when that changes) and handed to mapbg_hero(); mapbg.c makes the cast again when it
 * changes. Not while Customize is open: a colour being dragged would remake the cast many times; it is taken when the
 * page is left.
 *
 * Included by launcher.c after importpage.h; the part above TITLEHERO_TEST also by launcher/test/mapbg_test.c (with
 * hero_preview_recolor cut out of launcher.c). */
#include "mapbg.h"

typedef struct {
    int story;                    /* the Play the story as row's hero (colo_hero_colors), -1: the save's */
    int idle;                     /* your own character's standing clip (-1: its first) */
    char imported[160];           /* its model.pkx, "" for none */
    long long imported_stamp;     /* (its size and time: a character imported again under the same name is made again) */
    uint8_t rgb[COLO_HERO_COLOR_HERO_COUNT][COLO_HERO_COLOR_MAX_REGIONS * 3];
    uint8_t set[COLO_HERO_COLOR_HERO_COUNT][COLO_HERO_COLOR_MAX_REGIONS];
} TitleHeroSpec;
_Static_assert(sizeof(TitleHeroSpec) <= MAPBG_HERO_SPEC, "the title's hero spec is bigger than mapbg keeps");

static int th_index(const char* id)
{
    for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++) if (!strcmp(colo_hero_colors[h].id, id)) return h;
    return -1;
}
static int th_plays(int h, int xd)   /* a hero the story can be played as in this game (not Rui, not the motorcycle) */
{
    return h >= 0 && h < COLO_HERO_COLOR_HERO_COUNT && (colo_hero_colors[h].games & (xd ? 2u : 1u)) &&
           !colo_hero_colors[h].companion && !colo_hero_colors[h].vehicle;
}
/* the hero the story is played as (colo_hero_colors), as host/player.c picks it: COLO_PLAYER (the row), else the save's
 * stamp (tb_hero_stamp's numbers, -1 no save), else the game's own */
static int th_hero(const TitleHeroSpec* s, int save_hero, int xd)
{
    static const char* const ids[] = {"wes", "brendan", "may", "red", "leaf", "michael"};   /* (teambuild.h TB_HERO_IDS) */
    int h = s->story;
    if (!th_plays(h, xd) && save_hero >= 0 && save_hero < (int)(sizeof ids / sizeof *ids)) h = th_index(ids[save_hero]);
    return th_plays(h, xd) ? h : th_index(xd ? "michael" : "wes");
}
static int th_coloured(const TitleHeroSpec* s, int h)
{
    for (int r = 0; r < (int)colo_hero_colors[h].nregions && r < COLO_HERO_COLOR_MAX_REGIONS; r++) if (s->set[h][r]) return 1;
    return 0;
}

#define TITLE_HERO_KEY_V 2   /* raise when th_make makes another model for the same choice */
static unsigned long long th_key(const void* spec, int save_hero, int xd)
{
    const TitleHeroSpec* s = spec;
    uint64_t k = bake_fnv(BAKE_FNV, "title hero", 10);
    const int v = TITLE_HERO_KEY_V;
    k = bake_fnv(k, &v, sizeof v);
    k = bake_fnv(k, &xd, sizeof xd);
    if (s->imported[0]) {
        k = bake_fnv(k, s->imported, strlen(s->imported));
        k = bake_fnv(k, &s->idle, sizeof s->idle);
        k = bake_fnv(k, &s->imported_stamp, sizeof s->imported_stamp);
        return k ? k : 1;
    }
    const int h = th_hero(s, save_hero, xd);
    if (h < 0 || (h == th_index(xd ? "michael" : "wes") && !th_coloured(s, h))) return 0;   /* (the game's own, as it is) */
    k = bake_fnv(k, colo_hero_colors[h].id, strlen(colo_hero_colors[h].id));
    for (int r = 0; r < (int)colo_hero_colors[h].nregions && r < COLO_HERO_COLOR_MAX_REGIONS; r++)
        if (s->set[h][r]) { k = bake_fnv(k, &r, sizeof r); k = bake_fnv(k, s->rgb[h] + r * 3, 3); }
    return k ? k : 1;
}

static unsigned char* th_make(const void* spec, int save_hero, int xd, const char* iso, const unsigned char* own, size_t own_size,
                              size_t* size, char* why, size_t ws)
{
    const TitleHeroSpec* s = spec;
    if (s->imported[0]) {   /* your own character's model, standing */
        FILE* f = fopen(s->imported, "rb");
        if (!f) { snprintf(why, ws, "your character's model.pkx can't be read"); return NULL; }
        long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
        unsigned char* pkx = n > 0 && n <= (64l << 20) && !fseek(f, 0, SEEK_SET) ? malloc((size_t)n) : NULL;
        if (pkx && fread(pkx, 1, (size_t)n, f) != (size_t)n) { free(pkx); pkx = NULL; }
        fclose(f);
        if (!pkx) { snprintf(why, ws, "your character's model.pkx can't be read"); return NULL; }
        dexhsd_force_clip = s->idle;
        unsigned char* p = dexhsd_payload(pkx, (size_t)n, size, why, ws);
        dexhsd_force_clip = -1;
        free(pkx);
        return p;
    }
    const int h = th_hero(s, save_hero, xd);
    unsigned char* p = NULL;
    if (h == th_index(xd ? "michael" : "wes")) {   /* the game's own in other colours: the title's own model of it, repainted */
        if ((p = own && own_size ? malloc(own_size) : NULL)) { memcpy(p, own, own_size); *size = own_size; }
        else { snprintf(why, ws, "the game's own hero isn't there"); return NULL; }
    } else {   /* another: its battle stance (slot 0), as titlemodels.c's Wes stands: its own clip, or Wes's moved over (heroretarget.c) */
        DexDisc* dx = dexdisc_open(iso, why, ws);
        if (!dx) return NULL;
        p = heroretarget_model(dx, xd, h, 0, size, why, ws);
        if (!p) p = dexdisc_hero_model(dx, h, 0, size, why, ws);
        dexdisc_close(dx);
    }
    if (p && th_coloured(s, h)) {
        uint8_t set[COLO_HERO_COLOR_MAX_REGIONS];
        HcRef refs[HC_REGIONS];
        for (int r = 0; r < COLO_HERO_COLOR_MAX_REGIONS; r++) set[r] = r < (int)colo_hero_colors[h].nregions && s->set[h][r];
        if (!hero_preview_recolor(p, *size, h, s->rgb[h], set, refs)) { free(p); p = NULL; snprintf(why, ws, "the hero model data is damaged"); }
    }
    return p;
}
static const MapbgHeroMaker TITLE_HERO = {th_key, th_make};

#ifndef TITLEHERO_TEST
/* Each frame the title's place is drawn (home.h nui_place): what Customize says now, to mapbg. */
static TitleHeroSpec th_shown;   /* the shown game's, as last pushed (its imported character is the other's too: one folder) */
static void title_hero_push(void)
{
    static TitleHeroSpec s;
    static int imp_read_once, last_page = -1, idle = -1;
    static long long stamp;
    static char last_folder[64], pkx[160];
    if (page == P_CUSTOMIZE) { last_page = page; return; }   /* (the one from before stays until the page is left) */
    if (!imp_read_once) { imp_selected_load(); imp_read_once = 1; }   /* (selected.txt, once: imp_select keeps it after) */
    /* why: it read the imported character's info.txt and stat'ed its model at every page change (two SD calls on the UI
     * thread, the frame a page is entered or left: 2026-12-23 HW log, the Story editor's in and out). Its roles change only
     * on Customize, so it reads them again only when Customize is left, the game is switched or another character chosen. */
    static const void* last_game;   /* (and after a game switch, as before) */
    if (last_page == -1 || last_page == P_CUSTOMIZE || last_game != (const void*)gm || strcmp(last_folder, imp_selected_)) {
        last_game = gm;
        snprintf(last_folder, sizeof last_folder, "%s", imp_selected_);
        idle = -2;
        ImpEntry* e = imp_selected_[0] ? malloc(sizeof *e) : NULL;
        struct stat st;
        imp_path(pkx, sizeof pkx, imp_selected_, "model.pkx");
        if (e && imp_info(imp_selected_, e) && !stat(pkx, &st)) { idle = e->roles[HERO_IDLE]; stamp = (long long)st.st_mtime * 1000003 + st.st_size; }
        free(e);
    }
    last_page = page;
    memset(&s, 0, sizeof s);
    s.story = hero_story_selected();
    if (idle != -2) {
        s.idle = idle;
        s.imported_stamp = stamp;
        snprintf(s.imported, sizeof s.imported, "%s", pkx);
    }
    for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++)
        for (int r = 0; r < COLO_HERO_COLOR_MAX_REGIONS; r++) {
            s.set[h][r] = hero_color_choice[h][r].set;
            if (s.set[h][r]) memcpy(s.rgb[h] + r * 3, hero_color_choice[h][r].rgb, 3);   /* (an unset one's old value is no change) */
        }
    memcpy(&th_shown, &s, sizeof s);   /* (bytes as they are: mapbg compares them) */
    mapbg_hero(&TITLE_HERO, &s, sizeof s);
}
#ifdef ORRE_LAUNCHER
/* The other game's, as title_hero_push will say it once that game is shown (so its title, made beside this one, needs
 * no other hero after the switch): its story hero from its launcher.txt, its colours from its hero-colors.txt, the
 * imported character as the shown game's. */
static void title_hero_other(const LGameCtx* g, TitleHeroSpec* s)
{
    char path[400], line[256];
    const int mask = !strcmp(g->id, "xd") ? 2 : 1;
    memcpy(s, &th_shown, sizeof *s);
    s->story = -1;
    snprintf(path, sizeof path, "%s/launcher.txt", g->dir);
    FILE* f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (strncmp(line, "switch.storyHero=", 17)) continue;
        for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++)
            if ((colo_hero_colors[h].games & mask) && !strcmp(line + 17, colo_hero_colors[h].id)) s->story = h;
    }
    if (f) fclose(f);
    memset(s->set, 0, sizeof s->set);
    memset(s->rgb, 0, sizeof s->rgb);
    snprintf(path, sizeof path, "%s/hero-colors.txt", g->dir);   /* (as hero_colors_load reads it) */
    f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) {
        char hero_id[32], region_id[32], hex[16];
        if (sscanf(line, "%31s %31s %15s", hero_id, region_id, hex) != 3 || strlen(hex) != 6 || strspn(hex, "0123456789abcdefABCDEF") != 6) continue;
        const unsigned long v = strtoul(hex, NULL, 16);
        for (int h = 0; h < COLO_HERO_COLOR_HERO_COUNT; h++) {
            if (!(colo_hero_colors[h].games & mask) || strcmp(hero_id, colo_hero_colors[h].id)) continue;
            for (int r = 0; r < (int)colo_hero_colors[h].nregions; r++)
                if (!strcmp(region_id, colo_hero_colors[h].regions[r].id)) {
                    s->set[h][r] = 1;
                    s->rgb[h][r * 3] = (uint8_t)(v >> 16); s->rgb[h][r * 3 + 1] = (uint8_t)(v >> 8); s->rgb[h][r * 3 + 2] = (uint8_t)v;
                }
        }
    }
    if (f) fclose(f);
}
#endif
#endif
