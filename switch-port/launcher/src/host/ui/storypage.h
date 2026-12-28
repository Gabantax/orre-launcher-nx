/* The Story editor page (Switch only): the PC launcher's Story editor (src/story-editor-page.js) with the Joy-Con. One
 * translation unit with launcher.c, included after its widgets (ui.h) and keyboard(). The data, versions and compiling
 * are storyedit.c's: every trainer of the story, place by place, the Shadow Pokémon and the shops, read from
 * story/data.txt (switch-port/sd-extras.js makes it from the disc on a PC); the versions in story/versions.txt; the one
 * played compiled at each Play into story-edits.txt (story_for_play), as the PC launcher does before a play.
 *
 * The trainers' portraits are trainerfaces.h's (made from the disc's models). Export and Import are the PC launcher's own
 * files (story/storyshare.c), in ORRE_DIR/story for both games; a PC's whole store comes over through sd-extras.js's
 * story/import.txt. "Your run" shows the teams the game last wrote for the save's randomized run and Difficulty
 * (COLO_STORY_TEAMS, launcher.c env_save). Left out from the PC's page: the abilities as later battle rules name them (the
 * disc's names, and "Hidden ability"). */

#include "trainerfaces.h"   /* the trainers' portraits (tf_draw, tf_free) */

/* (the last three, the field's: shown when the data has them: se_view_has) */
enum { SV_PLACES, SV_SHADOWS, SV_SHOPS, SV_CHESTS, SV_TMS, SV_SPOTS, SV_COUNT };
/* the member editor's fields (I_SE_FIELD's arg) */
enum { SF_SPECIES, SF_LEVEL, SF_ITEM, SF_ABILITY, SF_NATURE, SF_GENDER, SF_SHADOW, SF_IVRANDOM, SF_MOVE, SF_SM = SF_MOVE + 4,
       SF_IV = SF_SM + 4, SF_EV = SF_IV + 6, SF_LEARN = SF_EV + 6, SF_UNDO, SF_REMOVE, SF_DONE,
       SF_SHINY, SF_QUOTES, SF_Q, SF_QCLEAR = SF_Q + 3, SF_QDONE, SF_FV_ITEM, SF_FV_COUNT, SF_FV_MOVE, SF_FV_ADD, SF_FV_RESET, SF_SETS };
/* what the picker chooses */
enum { PK_SPECIES, PK_MOVE, PK_SM, PK_ITEM, PK_SHOP, PK_CHEST, PK_TM, PK_VISITOR, PK_IMPORT, PK_BULK };   /* (PK_IMPORT: a file of se_files; PK_BULK: several shop items, checked) */
#define SE_SHARE ORRE_DIR "/story"   /* the exported files' folder, where Import looks too */

static SeData se;
static int se_state;                 /* 0 not read, 1 ready, -1 couldn't be (se_why), 2 being read (se_job) */
static char se_game[16], se_why[400];
static SeStore se_store;
static int se_cur = -1;              /* the version shown: its place in se_store, -1 the disc as it is */
static int se_view, se_open_area = -1, se_room = -1;
static int se_nav_sel, se_nav_first, se_nav_rows = 1, se_nav_n;
static int se_card_sel, se_card_first, se_card_rows = 1;
static int se_stage_sel, se_after, se_stage_card = -1;   /* the card's battle shown, and its snagged side */
static int se_shadow_sel, se_shop_sel;
static char se_query[48];
static uint8_t* se_unlinked;         /* by trainer (the pair's first): its paired teams edited each on its own */
static int se_modal;                 /* 1 the member editor, 2 the picker (over the editor or a shop), 3 a shop item's menu, 4 a trainer's battle quotes */
static int se_fsel[3];               /* the chest, TM and Poké Spot chosen (its place in se.chests, tms, spots) */
static int se_focus_back[4];
static int se_edit_t = -1, se_edit_k;
static int se_pick_kind, se_pick_slot, se_pick_sel, se_pick_first, se_pick_rows = 1, se_pick_n, se_pick_from;
static int* se_pick_list;
static char se_pick_query[48];
static int se_shoprow;               /* the shop item the menu is for */
static int se_dirty;
static int se_first_match;           /* a search was typed: the focus goes onto its first match (draw_story), as the PC's Enter opens it */
static int se_shown;                 /* the page has been drawn since it was opened (draw_story) */
static u64 se_dirty_at;
static char (*se_files)[128];        /* Import's: the .json files in SE_SHARE */
static int se_nfiles;
static uint8_t se_bulk[65536 / 8];   /* the items checked, by id */
static int se_show_run;              /* "Your run" is chosen; se_run: read, se_run_shown: it is there and shown */
static SeRun* se_run;
static const SeRun* se_run_shown;
static SeAvail se_av;
static int se_av_key = -1;

/* (shown in the menu language from the player's language pack: shown(), ui/dexlang.h; PKNAME: model/words.h) */
static const char* const SE_NATURES[25] = {PKNAME("Hardy"), PKNAME("Lonely"), PKNAME("Brave"), PKNAME("Adamant"), PKNAME("Naughty"), PKNAME("Bold"), PKNAME("Docile"), PKNAME("Relaxed"), PKNAME("Impish"), PKNAME("Lax"), PKNAME("Timid"), PKNAME("Hasty"),
    PKNAME("Serious"), PKNAME("Jolly"), PKNAME("Naive"), PKNAME("Modest"), PKNAME("Mild"), PKNAME("Quiet"), PKNAME("Bashful"), PKNAME("Rash"), PKNAME("Calm"), PKNAME("Gentle"), PKNAME("Sassy"), PKNAME("Careful"), PKNAME("Quirky")};
static const char* const SE_GENDERS[3] = {"Male", "Female", "Genderless"};
static const char* const SE_STATS[6] = {"HP", "Atk", "Def", "SpA", "SpD", "Spe"};
static const char* const SE_PRICE_NOTE = "A price is the item's own: change it here and it costs that in every shop that sells it, and selling it pays half. An item at 0 is free.";

static const char* se_path(const char* file) { static char p[4][320]; static int i; i = (i + 1) & 3; snprintf(p[i], sizeof p[i], "%s/story/%s", DIR_, file); return p[i]; }
static SeVersion* se_v(void) { return se_cur >= 0 && se_cur < se_store.n ? se_store.v[se_cur] : NULL; }
/* the names as shown: the menu language's from the player's language pack (dexlang.h), else the data's English */
static const char* se_species_name(int id) { const SeSpecies* s = se_species(&se, id); return s ? dl_show_as(DL_NAME, s->name) : "?"; }
static const char* se_move_name(int id) { const SeMove* m = se_move(&se, id); return id ? m ? dl_show_as(DL_MOVE, m->name) : "?" : "—"; }
static const char* se_item_name(int id) { const SeItem* i = se_item(&se, id); return id ? i ? dl_show_as(DL_ITEM, i->name) : "?" : "No item"; }
/* the views: the field's (chests, TMs, Poké Spots) are there when the data has them (older data.txt, XD's spots only) and
 * the game build plays them (se.extras: LNC_GAME_STORYEXTRAS; without it se_compile leaves them out, so they aren't offered) */
static int se_view_has(int view)
{
    if (view >= SV_CHESTS && !se.extras) return 0;
    return view == SV_CHESTS ? se.nchests > 0 : view == SV_TMS ? se.ntms > 0 : view == SV_SPOTS ? se.nspots > 0 : 1;
}
/* what this game build doesn't play (shown where an edit of it would be lost at Play) */
#define SE_NO_EXTRAS "This game build does not play battle quotes, shiny opponents, chests, TMs or Poké Spots yet."
static int se_view_step(int dir)   /* ZL / ZR: the next view shown */
{
    int v = se_view;
    for (int i = 0; i < SV_COUNT; i++) { v = (v + dir + SV_COUNT) % SV_COUNT; if (se_view_has(v)) break; }
    return v;
}
/* what an item needs to be had (story-editor-page.js itemNeeds) */
static const char* se_item_needs(const SeItem* it)
{
    /* (the PC's "an update of the game (Play page)": the Switch has no such update; a build without the field edits shows no chests) */
    if (!se.extras) return "a game build that plays chests";
    if (!it) return "later battle rules";
    if (!strcmp(it->group, "machines")) return "the move's generation (Settings → Later generations)";
    if (!strcmp(it->group, "balls")) return "a game build that plays chests";
    if (!strcmp(it->group, "gen4")) return "Diamond and Pearl (Gen 4) battle rules or later";
    if (!strcmp(it->group, "gen6")) return "X and Y (Gen 6) battle rules or later, or the Gen 6 items rule";
    if (!strcmp(it->group, "mega")) return "X and Y (Gen 6) battle rules or later, or the Mega Evolution rule";
    if (!strcmp(it->group, "z")) return "Sun and Moon (Gen 7) battle rules, or the Z-Moves rule";
    if (!strcmp(it->group, "gen7")) return "Sun and Moon (Gen 7) battle rules, or the Gen 7 items rule";
    if (!strcmp(it->group, "mints")) return "the Nature mints switch (Settings → Gameplay)";
    return "later battle rules";
}
/* the field lists' rows (view SV_CHESTS..): the entry's title, and what it gives (the disc's, or the version's: edited says which) */
static const char* se_field_title(int view, int i)
{
    static char b[4][120];
    static int n;
    char* s = b[n = (n + 1) & 3];
    if (view == SV_CHESTS) snprintf(s, 120, "%s · #%d", se.chests[i].name, se.chests[i].id);
    else snprintf(s, 120, "%s", view == SV_TMS ? se.tms[i].name : se.spots[i].name);
    return s;
}
static const char* se_field_label(int view, int i, int original)
{
    static char b[4][400];
    static int n;
    char* s = b[n = (n + 1) & 3];
    const SeVersion* v = original ? NULL : se_v();
    if (view == SV_CHESTS) { int item, count; se_chest_get(&se, v, i, &item, &count); snprintf(s, 400, "%s × %d", se_item_name(item), count); }
    else if (view == SV_TMS) snprintf(s, 400, "%s", se_move_name(se_tm_get(&se, v, i)));
    else {
        const uint16_t* sp;
        const int n_ = se_spot_get(&se, v, i, &sp);
        if (!original && !se_spot_edited(v, se.spots[i].id)) return "Usual visitors";
        int l = 0;
        s[0] = 0;
        for (int k = 0; k < n_ && l < 360; k++) l += snprintf(s + l, 400 - (size_t)l, "%s%s", k ? ", " : "", se_species_name(sp[k]));
    }
    return s;
}
static int se_field_edited(int view, int i)
{
    const SeVersion* v = se_v();
    return view == SV_CHESTS ? se_chest_edited(v, se.chests[i].id) : view == SV_TMS ? se_tm_edited(v, se.tms[i].id) : se_spot_edited(v, se.spots[i].id);
}

/* ---------------------------------------------------------------- loading and keeping */
static void se_flush(void)
{
    if (se_state != 1 || !se_dirty) return;
    mkdir(se_path(""), 0755);
    if (!se_store_save(&se, &se_store, se_path("versions.txt"))) say("The Story editor's versions couldn't be saved: is the SD card full?");
    se_dirty = 0;
}
/* data.txt read on a thread of its own (se_load: no globals; ~100 ms on the console for Colosseum's 1.3 MB, on the page's
 * first frame before), started a moment after a game is shown (se_preload) or at the page's first frame; taken here */
static struct {
    pthread_t th;
    int on, done, ok;
    char path[320], why[400];
    SeData d;
    u64 ms;
} se_job;
static void* se_worker(void* arg)
{
    (void)arg;
    const u64 t0 = armGetSystemTick();
    memset(&se_job.d, 0, sizeof se_job.d);
    se_job.why[0] = 0;
    se_job.ok = se_load(&se_job.d, se_job.path, se_job.why, sizeof se_job.why);
    se_job.ms = armTicksToNs(armGetSystemTick() - t0) / 1000000;
    __atomic_store_n(&se_job.done, 1, __ATOMIC_RELEASE);
    return NULL;
}
static void se_job_start(void)   /* (for gm, se_game set: se_state 2) */
{
    snprintf(se_job.path, sizeof se_job.path, "%s", se_path("data.txt"));
    se_job.done = 0;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);   /* (as the other workers') */
    se_job.on = pthread_create(&se_job.th, &a, se_worker, NULL) == 0;
    pthread_attr_destroy(&a);
    if (!se_job.on) se_worker(NULL);   /* (no thread: read here, as it was) */
    se_state = 2;
}
static void se_job_stop(void)   /* waits for it and drops what it read */
{
    if (se_job.on) { pthread_join(se_job.th, NULL); se_job.on = 0; }
    se_free(&se_job.d);   /* (zeroed once the page took it: nothing then) */
}
static void se_close_modal(void);
static void story_close(void)   /* (another game shown, or the launcher's end) */
{
    se_job_stop();
    se_flush();
    se_modal = 0;
    se_store_free(&se_store);
    se_free(&se);
    se_avail_free(&se_av);
    se_av_key = -1;
    free(se_unlinked); se_unlinked = NULL;
    free(se_pick_list); se_pick_list = NULL;
    free(se_files); se_files = NULL; se_nfiles = 0;
    se_run_free(se_run); se_run = NULL; se_run_shown = NULL;
    tf_free();
    se_state = 0; se_game[0] = 0; se_cur = -1;
}
/* 1 ready, 0 not (se_why), 2 still being read (only when !wait) */
static int se_take(int wait)
{
    if (se_state && !strcmp(se_game, gm->id) && se_state != 2) return se_state == 1;
    if (se_state != 2 || strcmp(se_game, gm->id)) {
        story_close();
        snprintf(se_game, sizeof se_game, "%s", gm->id);
        se_job_start();
    }
    if (!wait && !__atomic_load_n(&se_job.done, __ATOMIC_ACQUIRE)) return 2;
    if (se_job.on) { pthread_join(se_job.th, NULL); se_job.on = 0; }
    se_state = -1;
    if (!se_job.ok) { snprintf(se_why, sizeof se_why, "%s", se_job.why); colo_log("launcher: the Story editor: %s\n", se_why); return 0; }
    se = se_job.d;   /* (the page's own now) */
    memset(&se_job.d, 0, sizeof se_job.d);
    const u64 t0 = armGetSystemTick();
    if (strcmp(se.game, gm->id)) {
        snprintf(se_why, sizeof se_why, TRF("The Story editor's data on the SD card is %s's, not this game's: make it again with switch-port/sd-extras.js."), se.game);
        se_free(&se);
        return 0;
    }
    se_unlinked = calloc((size_t)se.ntrainers + 1, 1);
    se_store_load(&se, &se_store, se_path("versions.txt"));
    if (file_there(se_path("import.txt"))) {   /* the PC launcher's versions (sd-extras.js --story) */
        const int added = se_store_merge(&se, &se_store, se_path("import.txt"));
        remove(se_path("import.txt"));
        se_dirty = 1;
        se_flush();
        if (added) say("%d Story editor version%s from the PC added or updated.", added, added == 1 ? "" : "s");
    }
    se_state = 1;
    if (!se_view_has(se_view)) se_view = SV_PLACES;   /* (another game's data has no chests, TMs or spots, or XD's no spots) */
    se_fsel[0] = se_fsel[1] = se_fsel[2] = 0;
    se_cur = -1;
    for (int i = 0; i < se_store.n; i++) if (!strcmp(se_store.v[i]->id, se_store.active)) se_cur = i;
    if (se_cur < 0 && se_store.n) se_cur = 0;
    se_room = se.nrooms ? 0 : -1;
    se_open_area = se.nareas ? 0 : -1;
    colo_log("launcher: the Story editor: %d trainers, %d Shadow Pokémon, %d shops, %d versions, read in %llu ms (its thread), taken in %llu ms\n", se.ntrainers,
             se.nshadows, se.nshops, se_store.n, (unsigned long long)se_job.ms, (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
    return 1;
}
static int se_ready(void) { return se_take(1) == 1; }
/* Each frame (draw): the shown game's data.txt read in the background 2 s after it is shown, so the page opens on it. */
static void se_preload(void)
{
    static char game[16];
    static Uint32 since;
    static int asked;   /* (once a game shown: a missing data.txt isn't asked for every frame) */
    if (se_state && !strcmp(se_game, gm->id)) return;
    if (strcmp(game, gm->id)) { snprintf(game, sizeof game, "%s", gm->id); since = SDL_GetTicks(); asked = 0; return; }
    if (asked || SDL_GetTicks() - since < 2000) return;
    asked = 1;
    if (file_there(se_path("data.txt"))) se_take(0);
}
static void se_changed(void)
{
    SeVersion* v = se_v();
    if (v) v->updated = (long long)time(NULL) * 1000;
    se_dirty = 1;
    se_dirty_at = armGetSystemTick();
}
/* the version to change: the one shown, or a new one for the first change (the first is the one played) */
static SeVersion* se_editable(void)
{
    SeVersion* v = se_v();
    if (v) return v;
    if (se_store.n >= SE_MAX_VERSIONS) { say("50 versions is the most: delete one first."); return NULL; }
    char name[SE_NAME];
    se_unique_name(&se_store, "My edits", name, sizeof name);
    v = se_version_new(&se, name);
    if (!v) return NULL;
    se_store.v[se_store.n] = v;
    se_cur = se_store.n++;
    if (!se_store_active(&se_store)) snprintf(se_store.active, sizeof se_store.active, "%s", v->id);
    return v;
}

/* what the settings give the game now (Settings → Later generations), as the next Play compiles for */
static void se_choice_now(int* rules, int* g4, int* g6, int* g7)
{
    /* generations_file stats the SD card (and logs): asked once per change of the rows it reads, not every frame */
    static char was[48] = "-";
    static int file;
    char now[48], f[300];
    snprintf(now, sizeof now, "%s %d%d%d%d%d", row_value("battleRules"), row_on("generation4Pokemon"), row_on("generation6Pokemon"),
             row_on("generation7Pokemon"), row_on("fairyType"), row_on("moveRelearner"));
    if (strcmp(now, was)) { file = generations_file(f, sizeof f) == 1; strcpy(was, now); }
    *rules = file ? atoi(row_value("battleRules")) : 3;
    if (*rules < 3) *rules = 3;
    *g4 = file && row_on("generation4Pokemon"); *g6 = file && row_on("generation6Pokemon"); *g7 = file && row_on("generation7Pokemon");
}
static const SeAvail* se_avail_now(void)
{
    int rules, g4, g6, g7;
    se_choice_now(&rules, &g4, &g6, &g7);
    se.mints = row_on("mints");
    const int key = rules * 16 + g4 + g6 * 2 + g7 * 4 + se.mints * 8;
    if (key != se_av_key) { se_avail_free(&se_av); if (!se_avail(&se, &se_av, rules, g4, g6, g7)) se_avail(&se, &se_av, 3, 0, 0, 0); se_av_key = key; }
    return &se_av;
}
static int se_species_on(int id) { return se_avail_now()->species[(uint16_t)id]; }

/* At a Play: the version played compiled into story-edits.txt for the game (or none): 1 when there is one */
static int story_for_play(void)
{
    char out[320];
    snprintf(out, sizeof out, "%s/story-edits.txt", DIR_);
    if (!file_there(se_path("versions.txt")) && !file_there(se_path("import.txt")) && !(se_state == 1 && !strcmp(se_game, gm->id))) { remove(out); return 0; }
    if (!se_ready()) { remove(out); return 0; }
    se_flush();
    SeVersion* v = se_store_active(&se_store);
    if (!v) { remove(out); return 0; }
    int changes = 0;
    char* text = se_compile(&se, v, se_avail_now(), &changes);
    const int ok = text && write_file(out, text);
    free(text);
    if (!ok) { remove(out); colo_log("launcher: story edits \"%s\" couldn't be written\n", v->name); return 0; }
    colo_log("launcher: story edits \"%s\": %d lines\n", v->name, changes);
    return 1;
}

/* ---------------------------------------------------------------- Your run (main.js storyTeamsDiffer, storyRunView) */
static const TbRun* rz_save_run(int* exists);   /* (randpage.h) */
/* Difficulty as env_save writes it (COLO_DIFFICULTY): 1 when it changes the teams ("from", its fifth field, is only where it begins) */
static int se_difficulty(char* out, size_t n)
{
    static char kept[160];
    static uint32_t of;
    static int on;
    if (of != choices_stamp()) {
        Merge m[4];
        int nm = 0;
        char line[600];
        for (int i = 0; i < ld->nrows; i++) {
            const char* own = own_env(i);
            if (ld->rows[i].launcher_only || (!own && !dep_on(i))) continue;
            for (const char* l = own ? own : ld->rows[i].opts[effective(i)].env; *l;) {
                const size_t len = strcspn(l, "\n");
                if (!strncmp(l, "COLO_DIFFICULTY=", 16)) { snprintf(line, sizeof line, "%.*s", (int)len, l); merge_add(m, &nm, line); }
                l += len + (l[len] == '\n');
            }
        }
        size_t k = 0;
        kept[0] = 0;
        on = 0;
        for (int f = 0; nm && f < m[0].n && k < sizeof kept; f++) {
            k += (size_t)snprintf(kept + k, sizeof kept - k, "%s%s", f ? ":" : "", m[0].f[f]);
            on |= f != 4 && strcmp(m[0].f[f], "0");
        }
        of = choices_stamp();
    }
    snprintf(out, n, "%s", on ? kept : "");
    return on;
}
/* what the teams the game writes were made with, beside the save's run: Difficulty and the later generations' file (main.js
 * storyTeamsKey). The game writes it into its file as it is given, so a file of other settings isn't taken for these */
static void story_teams_key(char out[17])
{
    static char kept[17];
    static uint32_t of;
    if (of != choices_stamp()) {
        char t[600], file[300] = "";
        struct stat st = {0};
        char diff[160];
        se_difficulty(diff, sizeof diff);
        if (generations_file(file, sizeof file) != 1 || stat(file, &st)) { file[0] = 0; st.st_size = 0; st.st_mtime = 0; }
        snprintf(t, sizeof t, "%s|%s|%lld|%lld", diff, file, (long long)st.st_size, (long long)st.st_mtime);
        uint64_t h = 14695981039346656037ull;
        for (const char* p = t; *p; p++) h = (h ^ (unsigned char)*p) * 1099511628211ull;
        snprintf(kept, sizeof kept, "%016llx", (unsigned long long)h);
        of = choices_stamp();
    }
    snprintf(out, 17, "%s", kept);
}
/* whether the game's teams are other than the disc's: 1 the save's run changes them, 2 Difficulty does */
static int se_teams_differ(void)
{
    char d[160];
    return (rz_save_run(NULL)->options & (2 | 4) ? 1 : 0) | (se_difficulty(d, sizeof d) ? 2 : 0);
}
/* each frame: the run's teams read when they are asked for, and again when the save's run or the settings are others */
static void se_run_now(void)
{
    static char of[64];
    se_run_shown = NULL;
    if (!se_show_run || !se_teams_differ()) return;
    TbRun run = *rz_save_run(NULL);
    if (!run.options) memset(&run, 0, sizeof run);   /* (Difficulty alone: the game's file says no run) */
    char key[17], seed[9], now[64];
    story_teams_key(key);
    snprintf(seed, sizeof seed, "%08X", (unsigned)run.seed);
    snprintf(now, sizeof now, "%s %d %d %s", seed, run.options, run.gens, key);
    if (!se_run || strcmp(now, of)) {
        se_run_free(se_run);
        se_run = se_run_read(&se, gpath("/cache/story-teams.txt"), seed, run.options, run.gens, key);
        snprintf(of, sizeof of, "%s", now);
        if (se_run) colo_log("launcher: the Story editor: your run (%s): %d files\n", now, se_run->files);
    }
    if (se_run && se_run->files) se_run_shown = se_run;
}
/* what a team shows at k: the run's, read-only, or the version's */
static const SeMember* se_member_shown(int t, int k)
{
    return se_run_shown && se_run_shown->has_team[t] ? se_run_member(se_run_shown, t, k) : se_member_of(&se, se_v(), t, k);
}
static const SeMember* se_shadow_shown(int id)
{
    if (se_run_shown && se_run_shown->has_shadow[id]) return &se_run_shown->shadows[id];
    if (se_v() && se_v()->has_shadow[id]) return &se_v()->shadows[id];
    const SeShadow* sh = se_shadow(&se, id);
    return sh ? &sh->member : NULL;
}
/* what is said above the teams, so they aren't taken for the game's (teamsNote); "" with nothing to say */
static const char* se_teams_note(void)
{
    static char s[700];
    const int why = se_teams_differ();
    if (!why) return "";
    if (se_show_run && !se_run_shown) return "Open your save in the game once, then come back: the game shows your run's teams here when it loads your save. These are the disc's until then.";
    if (se_show_run) {
        TimeCalendarTime cal; TimeCalendarAdditionalInfo info;   /* (the console's time zone: newlib's is UTC) */
        char day[32] = "", missing[96] = "";
        if (se_run_shown->when > 0 && R_SUCCEEDED(timeToCalendarTimeWithMyRule((u64)se_run_shown->when, &cal, &info)))
            snprintf(day, sizeof day, "%04d-%02d-%02d %02d:%02d", cal.year, cal.month, cal.day, cal.hour, cal.minute);
        const int mt = se.xd && !se_run_shown->decks[2], orre = se.xd && !se_run_shown->decks[6];
        snprintf(missing, sizeof missing, "%s", mt && orre ? TR("Mt. Battle and the Orre Colosseum show the disc's teams. ") : mt ? TR("Mt. Battle shows the disc's teams. ") : orre ? TR("The Orre Colosseum shows the disc's teams. ") : "");
        snprintf(s, sizeof s, TRF("Your run: each trainer's Pokémon as your game had them on %s, from your run, Difficulty and any version you played with. Marked ones differ from the disc. %sTo change one, switch to the disc's teams."), day, missing);
        return s;
    }
    return why == 3 ? "Your save is a randomized run and Difficulty is on, so trainers in your game don't have the Pokémon shown here: these are the teams as they are on the disc. A Pokémon you change or add here takes that place in your game; all the others stay as your run and Difficulty make them."
         : why == 1 ? "Your save is a randomized run, so trainers in your game don't have the Pokémon shown here: these are the teams as they are on the disc. A Pokémon you change or add here takes that place in your game; all the others stay as your run made them."
                    : "Difficulty is on, so trainers in your game don't have the Pokémon shown here: these are the teams as they are on the disc. A Pokémon you change or add here takes that place in your game; all the others stay as Difficulty makes them.";
}

/* ---------------------------------------------------------------- the lists */
/* the left column's rows: in Places, the areas and the open one's rooms (-1-area, room), or the search's cards; the
 * Shadow Pokémon's ids; the shops */
static int se_nav_row[1200];
static int se_match(const char* hay, const char* q)
{
    if (!*q) return 1;
    for (const char* h = hay; *h; h++) if (!strncasecmp(h, q, strlen(q))) return 1;
    return 0;
}
/* the search: by the shown name or the English one */
static int se_match_species(int id, const char* q) { const SeSpecies* s = se_species(&se, id); return s && (se_match(s->name, q) || se_match(se_species_name(id), q)); }
static int se_card_matches(int c)
{
    const SeCard* card = &se.cards[c];
    if (se_match(card->name, se_query) || se_match(card->cls, se_query) || se_match(se.rooms[card->room].name, se_query) || se_match(se.areas[card->area].name, se_query)) return 1;
    for (int g = card->stage; g < card->stage + card->nstage; g++)
        for (int k = 0; k < SE_TEAM; k++) { const SeMember* m = se_member_shown(se.stages[g].t[0], k); if (m && se_match_species(m->species, se_query)) return 1; }
    return 0;
}
static int se_shadow_holder(int id, int* k)   /* the first trainer met with it */
{
    for (int g = 0; g < se.nstages; g++) for (int j = 0; j < SE_TEAM; j++) { const SeMember* m = &se.trainers[se.stages[g].t[0]].team[j]; if (m->species && m->shadow == id) { *k = j; return se.stages[g].t[0]; } }
    for (int t = 0; t < se.ntrainers; t++) for (int j = 0; j < SE_TEAM; j++) { const SeMember* m = &se.trainers[t].team[j]; if (m->species && m->shadow == id) { *k = j; return t; } }
    return -1;
}
/* the first card with trainer t in one of its battles, or -1 */
static int se_card_of(int t)
{
    for (int c = 0; c < se.ncards; c++)
        for (int g = se.cards[c].stage; g < se.cards[c].stage + se.cards[c].nstage; g++) if (se.stages[g].t[0] == t || se.stages[g].t[1] == t) return c;
    return -1;
}
/* a Shadow Pokémon that isn't the story's, in the Shadows list: -1 - (t * SE_TEAM + k), its trainer and place there */
static int se_added_at(int r, int* k) { *k = (-1 - r) % SE_TEAM; return (-1 - r) / SE_TEAM; }
/* the ones the version adds, or with Your run those the run has and the disc hasn't (More Shadow Pokémon's, and added ones it
 * played), after the story's (shadowListHtml); only with a battle on the list */
static void se_nav_added(int max)
{
    for (int t = 0; t < se.ntrainers; t++) {
        if (se_run_shown ? !se_run_shown->has_team[t] : !(se_v() && se_v()->has_team[t])) continue;
        for (int k = 0; k < SE_TEAM && se_nav_n < max; k++) {
            const SeMember* m = se_member_shown(t, k);
            if (!m || !(se_run_shown ? m->shadow && !se_shadow(&se, m->shadow) : m->add_shadow)) continue;
            int twice = 0;   /* (a run's one is met again in its trainer's other battles: its first is enough) */
            for (int i = 0, j; se_run_shown && i < se_nav_n; i++) if (se_nav_row[i] < 0) { const int u = se_added_at(se_nav_row[i], &j); const SeMember* q = se_member_shown(u, j); twice |= q && q->shadow == m->shadow; }
            const int c = twice ? -1 : se_card_of(t);
            if (c >= 0 && (!se_query[0] || se_match_species(m->species, se_query) || se_match(se.cards[c].name, se_query))) se_nav_row[se_nav_n++] = -1 - (t * SE_TEAM + k);
        }
    }
}
static void se_nav_make(void)
{
    se_nav_n = 0;
    const int max = (int)(sizeof se_nav_row / sizeof se_nav_row[0]);
    if (se_view == SV_PLACES && se_query[0]) {
        for (int c = 0; c < se.ncards && se_nav_n < max; c++) if (se_card_matches(c)) se_nav_row[se_nav_n++] = c;
    } else if (se_view == SV_PLACES) {
        for (int a = 0; a < se.nareas && se_nav_n < max; a++) {
            se_nav_row[se_nav_n++] = -1 - a;
            if (a == se_open_area) for (int r = 0; r < se.areas[a].nroom && se_nav_n < max; r++) se_nav_row[se_nav_n++] = se.areas[a].room + r;
        }
    } else if (se_view == SV_SHADOWS) {
        for (int i = 0; i < se.nshadows && se_nav_n < max; i++) {
            const SeMember* m = se_shadow_shown(se.shadows[i].id);
            if (se_match_species(m->species, se_query)) se_nav_row[se_nav_n++] = se.shadows[i].id;
        }
        se_nav_added(max);
    } else if (se_view >= SV_CHESTS) {
        const int n = se_view == SV_CHESTS ? se.nchests : se_view == SV_TMS ? se.ntms : se.nspots;
        for (int i = 0; i < n && se_nav_n < max; i++)
            if (!se_query[0] || se_match(se_field_title(se_view, i), se_query) || se_match(se_field_label(se_view, i, 1), se_query) || se_match(se_field_label(se_view, i, 0), se_query)) se_nav_row[se_nav_n++] = i;
    } else {
        for (int s = 0; s < se.nshops && se_nav_n < max; s++) if (!se.shops[s].locked && se_match(se.shops[s].name, se_query)) se_nav_row[se_nav_n++] = s;
    }
    if (se_nav_sel >= se_nav_n) se_nav_sel = se_nav_n ? se_nav_n - 1 : 0;
}
static int se_room_edited(int r)
{
    if (se_run_shown) return 0;   /* (Your run's teams aren't the version's) */
    for (int c = se.rooms[r].card; c < se.rooms[r].card + se.rooms[r].ncard; c++)
        for (int g = se.cards[c].stage; g < se.cards[c].stage + se.cards[c].nstage; g++)
            for (int j = 0; j < 2; j++) if (se.stages[g].t[j] >= 0 && se_trainer_edited(&se, se_v(), se.stages[g].t[j])) return 1;
    return 0;
}
static int se_card_edited(int c)
{
    if (se_run_shown) return 0;
    for (int g = se.cards[c].stage; g < se.cards[c].stage + se.cards[c].nstage; g++)
        for (int j = 0; j < 2; j++) if (se.stages[g].t[j] >= 0 && se_trainer_edited(&se, se_v(), se.stages[g].t[j])) return 1;
    return 0;
}
static void se_dot(float x, float y) { fill_round(x, y, 9, 9, 4.5f, ld->pal->play, 255); }

/* the card shown in the middle column's place: the room's (or the search's) */
static int se_card_now(void)
{
    if (se_room < 0) return -1;
    const SeRoom* r = &se.rooms[se_room];
    if (!r->ncard) return -1;
    if (se_card_sel >= r->ncard) se_card_sel = r->ncard - 1;
    return r->card + se_card_sel;
}
/* the trainer the card shows: its battle chosen, and the snagged side */
static int se_card_trainer(int c)
{
    if (c != se_stage_card) { se_stage_card = c; se_stage_sel = 0; se_after = 0; }
    const SeCard* card = &se.cards[c];
    if (se_stage_sel >= card->nstage) se_stage_sel = 0;
    const SeStage* g = &se.stages[card->stage + se_stage_sel];
    return se_after && !se_run_shown && g->t[1] >= 0 ? g->t[1] : g->t[0];
}

/* ---------------------------------------------------------------- drawing */
static void se_sprite(int species, float x, float y, float s)
{
    const SeSpecies* sp = se_species(&se, species);
    sprite(sp && !sp->gen ? dx_sprite(sp->national) : NULL, sp ? sp->name : "?", x, y, s, F_SMALL, -10);
}
static void se_badge(float x, float y, const char* label, unsigned bg, unsigned fg)   /* at its left edge; gives its width */
{
    const float w = text_width(F_TINY, label) + 18;
    if (skin) ui_badge_draw(&(UiBadge){x, y - 2, w, label, F_TINY, bg, fg});
    else {
        fill_round(x, y, w, 22, 11, bg, 255);
        text(F_TINY, x + w / 2, y + 3, fg, 255, CENTER, label);
    }
}
#define SE_SHADOW_C 0x7a4fb5

static void se_tile(int t, int k, float x, float y, float w, float h)
{
    const SeMember* m = se_member_shown(t, k);
    const SeMember* o = se_original_of(&se, t, k);
    SeMember e; memset(&e, 0, sizeof e);
    /* (Your run's: marked by another Pokémon or level than the disc's, and never opened to change) */
    const int run = se_run_shown != NULL, was_other = o && o->species && m && o->species != m->species, was_level = o && o->species && m && o->level != m->level;
    const int edited = run ? !(o && o->species) || was_other || was_level : !se_same(o && o->species ? o : &e, m ? m : &e);
    const int shadow = (m && m->shadow && (run || se.trainers[t].team[k].species)) || (m && m->add_shadow);
    framed(x, y, w, h, 10, 1.5f, shadow ? SE_SHADOW_C : edited ? ld->pal->play : C->group_line, !run && is_focused(I_SE_TILE, k) ? C->nav : C->group);
    if (!run) hit(I_SE_TILE, k, x, y, w, h);
    se_sprite(m->species, x + 10, y + 10, 48);
    const int off = !run && !se_species_on(m->species);
    char line[160];
    snprintf(line, sizeof line, "%s", se_species_name(m->species));
    text(F_BODY, x + 66, y + 8, off ? C->muted : C->text, 255, LEFT, fit(F_BODY, line, w - 150));
    snprintf(line, sizeof line, TRF("Lv %d"), m->level);
    text(F_SMALL, x + w - 12, y + 10, C->label, 255, RIGHT, line);
    int l = 0;
    line[0] = 0;
    for (int i = 0; i < 4; i++) if (m->moves[i]) l += snprintf(line + l, sizeof line - l, "%s%s", l ? " · " : "", se_move_name(m->moves[i]));
    text(F_TINY, x + 66, y + 34, C->label, 255, LEFT, fit(F_TINY, l ? line : "No moves", w - 78));
    if (run && was_level && !was_other) snprintf(line, sizeof line, TRF("was Lv %d"), o->level);
    else if (edited && o && o->species) snprintf(line, sizeof line, TRF("was %s Lv %d"), se_species_name(o->species), o->level);
    else if (run && edited) snprintf(line, sizeof line, TRF("added to the team"));
    else snprintf(line, sizeof line, "%s", edited ? TR("added") : m->item ? se_item_name(m->item) : "");
    if (off) snprintf(line, sizeof line, TRF("its generation is off: the disc's plays"));
    text(F_TINY, x + 66, y + 54, edited || off ? ld->pal->play : C->muted, 255, LEFT, fit(F_TINY, line, w - 150));
    if (shadow) se_badge(x + w - 74, y + h - 30, "Shadow", SE_SHADOW_C, 0xffffff);
    else if (m->shiny) se_badge(x + w - 66, y + h - 30, "Shiny", ld->pal->play, 0xffffff);
}

/* the version box (← name →) and its buttons: New, Copy, Rename, Delete, and Play with this version */
static void se_version_bar(float x, float y)
{
    SeVersion* v = se_v();
    const float vw = 340;
    char name[SE_NAME + 40];
    snprintf(name, sizeof name, "%s%s", v ? v->name : TR("The disc as it is"), v && !strcmp(v->id, se_store.active) ? TR("  ▸ played") : "");
    stepper(I_SE_VERSION, 0, x, y, vw, 44, F_BODY, 16, C->label, fit(F_BODY, name, vw - 70), 1, 0);
    float bx = x + vw + 12;
    static const char* const B[4] = {"New", "Copy", "Rename", "Delete"};
    for (int i = 0; i < 4; i++) {
        const float bw = text_width(F_BODY, B[i]) + 36;
        button(I_SE_VBUTTON, i, bx, y, bw, 44, B[i], i == 0 || v != NULL);
        bx += bw + 8;
    }
    if (v) check(I_SE_PLAY, 0, bx + 12, y + 9, "Play with this version", !strcmp(v->id, se_store.active));
}
/* Export and Import at the right end (rx) of the status line; gives their left edge */
static float se_share_bar(float rx, float y)
{
    static const char* const B[2] = {"Import", "Export"};
    for (int i = 1; i >= 0; i--) {
        const float bw = text_width(F_BODY, B[i]) + 36;
        button(I_SE_VBUTTON, 4 + i, rx - bw, y, bw, 32, B[i], i == 0 || se_v() != NULL);
        rx -= bw + 8;
    }
    return rx;
}

/* the version has edits this game build doesn't play (from the PC: the Switch's editor doesn't offer them without se.extras) */
static int se_has_extras(const SeVersion* v)
{
    if (!v) return 0;
    const SeSummary m = se_summarize(&se, v);
    if (m.quotes || m.chests || m.tms || m.spots) return 1;
    for (int t = 0; t < se.ntrainers; t++) if (v->has_team[t]) for (int k = 0; k < SE_TEAM; k++) if (v->teams[t][k].species && v->teams[t][k].shiny) return 1;
    return 0;
}
static void se_status(float x, float y, float w)
{
    SeVersion* v = se_v();
    char s[400];
    if (!v) snprintf(s, sizeof s, TRF("Your first change starts a version of your own. Until then, the game plays as it does on the disc."));
    else if (!se.extras && se_has_extras(v)) snprintf(s, sizeof s, "%s %s", TR(SE_NO_EXTRAS), TR("This version's edits of them stay saved and play once it does."));
    else {
        const SeSummary m = se_summarize(&se, v);
        const SeVersion* a = se_store_active(&se_store);
        int l = snprintf(s, sizeof s, TRF("%d trainer%s, %d Shadow Pokémon, %d shop%s%s"), m.trainers, m.trainers == 1 ? "" : "s", m.shadows, m.shops, m.shops == 1 ? "" : "s",
                         m.prices ? TR(", prices") : "");
        if (m.quotes) l += snprintf(s + l, sizeof s - (size_t)l, TRF(", %d trainer%s with quotes"), m.quotes, m.quotes == 1 ? "" : "s");
        if (m.chests) l += snprintf(s + l, sizeof s - (size_t)l, TRF(", %d chest%s"), m.chests, m.chests == 1 ? "" : "s");
        if (m.tms) l += snprintf(s + l, sizeof s - (size_t)l, TRF(", %d TM%s"), m.tms, m.tms == 1 ? "" : "s");
        if (m.spots) l += snprintf(s + l, sizeof s - (size_t)l, TRF(", %d Poké Spot%s"), m.spots, m.spots == 1 ? "" : "s");
        snprintf(s + l, sizeof s - (size_t)l, TRF(" changed. %s"), a == v ? TR("You play with this version.")
                 : a ? TR("You play with another version.") : TR("You play without edits: turn on Play with this version to use it."));
    }
    text(F_SMALL, x, y, C->muted, 255, LEFT, fit(F_SMALL, s, w));
}

static void se_draw_nav(float x, float y, float w, float h)
{
    group_box(x, y, w, h);
    se_nav_make();
    const float rh = 44;
    const int rows = list_fit(h, rh);
    se_nav_rows = rows;
    list_follow(I_SE_NAV, &se_nav_first, se_nav_sel, rows, se_nav_n);
    if (!se_nav_n) text(F_BODY, x + 20, y + 20, C->muted, 255, LEFT, se_query[0] ? "Nothing matches." : "Nothing here.");
    char s[160];
    LIST_EACH(i, se_nav_first, rows, se_nav_n) {
        const int r = se_nav_row[i];
        int chosen = 0;
        if (se_view == SV_PLACES && !se_query[0]) chosen = r >= 0 && r == se_room;
        else if (se_view == SV_SHADOWS) chosen = r == se_shadow_sel;
        else if (se_view == SV_SHOPS) chosen = r == se_shop_sel;
        else if (se_view >= SV_CHESTS) chosen = r == se_fsel[se_view - SV_CHESTS];
        const float ry = list_row(I_SE_NAV, i, x, y, w, rh, i, se_nav_first, chosen, 0);
        if (se_view == SV_PLACES && se_query[0]) {
            const SeCard* c = &se.cards[r];
            text(F_BODY, x + 18, ry + 2, C->text, 255, LEFT, fit(F_BODY, c->name, w - 40));
            snprintf(s, sizeof s, "%s › %s", se.areas[c->area].name, se.rooms[c->room].name);
            text(F_TINY, x + 18, ry + 24, C->muted, 255, LEFT, fit(F_TINY, s, w - 40));
        } else if (se_view == SV_PLACES && r < 0) {
            const SeArea* a = &se.areas[-1 - r];
            int count = 0, edited = 0;
            for (int q = a->room; q < a->room + a->nroom; q++) { count += se.rooms[q].ncard; edited |= se_room_edited(q); }
            /* (no arrow glyph: the open place is told by its colour, the font's own signs measured wrong on the console) */
            text(F_BODY, x + 18, ry + 11, -1 - r == se_open_area ? C->tab_active : C->text, 255, LEFT, fit(F_BODY, a->name, w - 90));
            snprintf(s, sizeof s, "%d", count);
            text(F_TINY, x + w - 18, ry + 14, C->muted, 255, RIGHT, s);
            if (edited) se_dot(x + w - 50, ry + 18);
        } else if (se_view == SV_PLACES) {
            text(F_SMALL, x + 38, ry + 12, chosen ? C->tab_active : C->label, 255, LEFT, fit(F_SMALL, se.rooms[r].name, w - 100));
            snprintf(s, sizeof s, "%d", se.rooms[r].ncard);
            text(F_TINY, x + w - 18, ry + 14, C->muted, 255, RIGHT, s);
            if (se_room_edited(r)) se_dot(x + w - 50, ry + 18);
        } else if (se_view == SV_SHADOWS) {
            int k = 0;
            const int t = r < 0 ? se_added_at(r, &k) : se_shadow_holder(r, &k);
            const SeMember* m = r < 0 ? se_member_shown(t, k) : se_shadow_shown(r);
            se_sprite(m->species, x + 10, ry + 2, 40);
            snprintf(s, sizeof s, TRF("%s  Lv %d"), se_species_name(m->species), m->level);
            text(F_BODY, x + 58, ry + 2, C->text, 255, LEFT, fit(F_BODY, s, w - 90));
            if (r < 0) snprintf(s, sizeof s, TRF("Added · %s"), se.cards[se_card_of(t)].name);
            else snprintf(s, sizeof s, "#%d · %s", r, t >= 0 ? se.trainers[t].name : TR("Not in a battle"));
            text(F_TINY, x + 58, ry + 24, C->muted, 255, LEFT, fit(F_TINY, s, w - 90));
            if (!se_run_shown && (r < 0 || se_shadow_edited(&se, se_v(), r))) se_dot(x + w - 26, ry + 18);
        } else if (se_view >= SV_CHESTS) {
            text(F_BODY, x + 18, ry + 2, C->text, 255, LEFT, fit(F_BODY, se_field_title(se_view, r), w - 50));
            text(F_TINY, x + 18, ry + 24, C->muted, 255, LEFT, fit(F_TINY, se_field_label(se_view, r, 0), w - 50));
            if (se_field_edited(se_view, r)) se_dot(x + w - 26, ry + 18);
        } else {
            const SeShop* sh = &se.shops[r];
            const uint16_t* items;
            const int n = se_shop_items(&se, se_v(), r, &items);
            text(F_BODY, x + 18, ry + 2, C->text, 255, LEFT, fit(F_BODY, sh->name, w - 50));
            snprintf(s, sizeof s, TRF("%d item%s"), n, n == 1 ? "" : "s");
            text(F_TINY, x + 18, ry + 24, C->muted, 255, LEFT, s);
            if (se_shop_edited(&se, se_v(), r)) se_dot(x + w - 26, ry + 18);
        }
    }
}

/* a trainer's portrait model number when it can be shown (the disc is there and the data names a model), else 0 */
static int se_face(int t) { return t >= 0 && se.trainers[t].model > 0 && disc[0] && !disc_problem ? se.trainers[t].model : 0; }

static void se_draw_cards(float x, float y, float w, float h)
{
    if (se_room < 0) return;
    const SeRoom* r = &se.rooms[se_room];
    const SeArea* a = &se.areas[r->area];
    group_title(x, y, fit(F_TINY, a->name, w));
    text(F_LABEL, x, y + 18, C->text, 255, LEFT, fit(F_LABEL, !strcmp(r->name, "Trainers") ? "Trainers" : r->name, w));
    y += 54; h -= 54;
    group_box(x, y, w, h);
    const float rh = 50;
    const int rows = list_fit(h, rh);
    se_card_rows = rows;
    list_follow(I_SE_CARD, &se_card_first, se_card_sel, rows, r->ncard);
    char s[160];
    LIST_EACH(i, se_card_first, rows, r->ncard) {
        const SeCard* c = &se.cards[r->card + i];
        const float ry = list_row(I_SE_CARD, i, x, y, w, rh, i, se_card_first, i == se_card_sel, 0);
        const int face = se_face(se.stages[c->stage].t[0]), fx = face ? 48 : 0;   /* the trainer's portrait (trainerfaces.h) */
        if (face) tf_draw(face, x + 10, ry + 6, 38);
        text(F_BODY, x + 18 + fx, ry + 3, C->text, 255, LEFT, fit(F_BODY, c->name, w - 50 - fx));
        snprintf(s, sizeof s, "%s%s", c->cls, c->nstage > 1 ? TR(" · battled more than once") : "");
        text(F_TINY, x + 18 + fx, ry + 26, C->muted, 255, LEFT, fit(F_TINY, s, w - 50 - fx));
        if (se_card_edited(r->card + i)) se_dot(x + w - 26, ry + 20);
    }
}

static void se_draw_card(float x, float y, float w, float h)
{
    const int c = se_card_now();
    if (c < 0) { text(F_BODY, x, y + 10, C->muted, 255, LEFT, "Choose a place on the left."); return; }
    const SeCard* card = &se.cards[c];
    const int t = se_card_trainer(c);
    const SeStage* g = &se.stages[card->stage + se_stage_sel];
    const float y0 = y;
    const int run = se_run_shown != NULL;   /* (Your run: read-only) */
    char s[400];
    const int face = se_face(t);   /* the trainer's portrait (trainerfaces.h) */
    const float hx = face ? 76 : 0;
    if (face) tf_draw(face, x, y - 4, 64);
    text(F_LABEL, x + hx, y, C->text, 255, LEFT, fit(F_LABEL, card->name, w - 270 - hx));
    snprintf(s, sizeof s, "%s%s%s", card->cls, g->with[0] ? TR(" · with ") : "", g->with);
    text(F_SMALL, x + hx, y + 28, C->muted, 255, LEFT, fit(F_SMALL, s, w - 270 - hx));
    if (!run) button(I_SE_FIELD, SF_QUOTES, x + w - 262, y, 144, 40, se_quoted(se_v(), t) ? "Quotes ●" : "Quotes", se.extras);   /* the trainer's battle lines (a dialog; greyed: this game build plays none) */
    if (!run && se_trainer_edited(&se, se_v(), t)) button(I_SE_RESET, 0, x + w - 110, y, 110, 40, "Reset", 1);
    y += 58;
    if (card->nstage > 1) {
        text(F_TINY, x, y + 9, C->muted, 255, LEFT, "Battle");
        char lab[6][32];
        const char* lp[6];
        const int ns = card->nstage < 6 ? card->nstage : 6;
        for (int i = 0; i < ns; i++) {
            int lo = 101, hi = 0;
            for (int k = 0; k < SE_TEAM; k++) { const SeMember* m = se_member_shown(se.stages[card->stage + i].t[0], k); if (m) { lo = m->level < lo ? m->level : lo; hi = m->level > hi ? m->level : hi; } }
            if (hi) snprintf(lab[i], sizeof lab[i], TRF("%d%s  Lv %d%s"), i + 1, i == 0 ? TR("st") : i == 1 ? TR("nd") : i == 2 ? TR("rd") : TR("th"), lo, lo == hi ? "" : "+");
            else snprintf(lab[i], sizeof lab[i], "%d", i + 1);
            lp[i] = lab[i];
        }
        /* (a chip that would cross the card's edge starts the next row, back at the card's left) */
        y = tabs_s(I_SE_STAGE, lp, ns, se_stage_sel, x + 60, y, 0, 0, 9, 7, TAB_STYLE(.h = 32, .font = F_TINY, .gap = 4, .pad = 16, .wrap = x + w, .wrap_x = x));
        y += 42;
    }
    if (g->t[1] >= 0 && !run) {
        int sk = -1;
        for (int k = 0; k < SE_TEAM; k++) if (se.trainers[g->t[0]].team[k].species && se.trainers[g->t[0]].team[k].shadow) { sk = k; break; }
        const SeMember* sm = sk >= 0 ? se_member_of(&se, se_v(), g->t[0], sk) : NULL;
        snprintf(s, sizeof s, TRF("Shadow %s"), sm ? se_species_name(sm->species) : "");
        text(F_TINY, x, y + 9, C->muted, 255, LEFT, fit(F_TINY, s, 120));
        tabs_s(I_SE_AFTER, (const char* const[]){"Not snagged yet", "Already snagged"}, 2, se_after, x + 130, y, 150, 0, 9, 7, TAB_STYLE(.h = 32, .font = F_TINY, .gap = 6));
        y += 40;
        const int lo = g->t[0] < g->t[1] ? g->t[0] : g->t[1];
        const int together = !se_unlinked[lo] && se_teams_match(&se, se_v(), g->t[0], g->t[1]);
        const int differ = !se_teams_match(&se, NULL, g->t[0], g->t[1]);
        if (together) {
            text(F_TINY, x, y + 8, C->label, 255, LEFT, "A change goes to both teams.");
            button(I_SE_UNLINK, 0, x + 230, y, 190, 32, "Edit them separately", 1);
        } else text(F_TINY, x, y + 8, C->label, 255, LEFT, differ ? "The disc gives these two teams different Pokémon, so each is changed on its own." : "Each team is changed on its own.");
        y += 40;
    }
    if (se.trainers[t].shared[0] && !run) {
        snprintf(s, sizeof s, TRF("%s also battle%s with this same team on the disc, so a change here shows in their battles too."), se.trainers[t].shared, strchr(se.trainers[t].shared, ',') || strstr(se.trainers[t].shared, " and ") ? "" : "s");
        y += text_wrap(F_TINY, x, y, w, C->muted, 255, s, 1) + 8;
    }
    /* the six places, two a row */
    const float tw = (w - 12) / 2, tile_h = fmaxf(72, fminf(82, (y0 + h - y - 20) / 3));   /* (a little lower under the run's note) */
    int first_empty = -1;
    for (int k = 0; k < SE_TEAM; k++) {
        const float tx = x + (k % 2) * (tw + 12), ty = y + (k / 2) * (tile_h + 10);
        if (se_member_shown(t, k)) se_tile(t, k, tx, ty, tw, tile_h);
        else if (first_empty < 0 && !run) {
            first_empty = k;
            framed(tx, ty, tw, tile_h, 10, 1.5f, C->group_line, is_focused(I_SE_ADD, k) ? C->nav : C->sheet);
            text(F_BODY, tx + tw / 2, ty + tile_h / 2 - 12, C->tab_active, 255, CENTER, "+ Add a Pokémon");
            hit(I_SE_ADD, k, tx, ty, tw, tile_h);
        }
    }
}

static void se_draw_shadow(float x, float y, float w)
{
    const SeShadow* sh = se_shadow(&se, se_shadow_sel);
    char s[600];
    int k = 0;
    if (se_shadow_sel < 0) {   /* one the version adds, or the run has (addedShadowHtml): its trainer's place, edited here as in the battle */
        const int t = se_added_at(se_shadow_sel, &k), c = t < se.ntrainers ? se_card_of(t) : -1;
        const SeMember* m = c >= 0 ? se_member_shown(t, k) : NULL;
        if (m && (se_run_shown ? m->shadow && !se_shadow(&se, m->shadow) : m->add_shadow)) {
            snprintf(s, sizeof s, TRF("Added Shadow Pokémon · Slot %d"), k + 1);
            group_title(x, y, s);
            snprintf(s, sizeof s, TRF("%s  Lv %d"), se_species_name(m->species), m->level);
            text(F_H2, x, y + 20, C->text, 255, LEFT, s);
            snprintf(s, sizeof s, "%s%s (%s)", TR("Battled by: "), se.cards[c].name, se.areas[se.cards[c].area].name);
            y += 66 + text_wrap(F_SMALL, x, y + 66, w, C->label, 255, s, 1) + 14;
            se_tile(t, k, x, y, fminf(w, 520), 82);
            return;
        }
    }
    if (!sh) { 
        const float h = text_wrap(F_BODY, x, y + 10, w, C->muted, 255, se_run_shown ? "Choose a Shadow Pokémon to see it as your run has it." : "Choose a Shadow Pokémon to change it.", 1);
        if (se_run_shown) text_wrap(F_SMALL, x, y + 18 + h, w, C->muted, 255, "The ones More Shadow Pokémon adds to your run are listed after the story's: each opens its trainer's battle.", 1);
        return;
    }
    const int t = se_shadow_holder(sh->id, &k);
    const SeMember* m = se_shadow_shown(sh->id);
    snprintf(s, sizeof s, TRF("Shadow Pokémon #%d"), sh->id);
    group_title(x, y, s);
    snprintf(s, sizeof s, TRF("%s  Lv %d"), se_species_name(m->species), m->level);
    text(F_H2, x, y + 20, C->text, 255, LEFT, s);
    y += 66;
    text_wrap(F_SMALL, x, y, w, C->muted, 255, "A Shadow Pokémon is one Pokémon wherever it's met: a change to it shows in every battle it's in, and in the Snag List.", 1);
    y += 48;
    int l = snprintf(s, sizeof s, TRF("Battled by: "));
    int met = 0;
    for (int c = 0; c < se.ncards && l < (int)sizeof s - 80; c++) {
        int has = 0;
        for (int g = se.cards[c].stage; g < se.cards[c].stage + se.cards[c].nstage && !has; g++)
            for (int j = 0; j < SE_TEAM; j++) { const SeMember* q = &se.trainers[se.stages[g].t[0]].team[j]; if (q->species && q->shadow == sh->id) has = 1; }
        if (has) l += snprintf(s + l, sizeof s - l, "%s%s (%s)", met++ ? ", " : "", se.cards[c].name, se.areas[se.cards[c].area].name);
    }
    if (!met) snprintf(s, sizeof s, TRF("Not in a battle."));
    y += text_wrap(F_SMALL, x, y, w, C->label, 255, s, 1) + 14;
    if (sh->fixed && sh->note[0]) y += text_wrap(F_SMALL, x, y, w, ld->pal->play, 255, sh->note, 1) + 14;
    if (t >= 0) se_tile(t, k, x, y, fminf(w, 520), 82);
}

static void se_draw_shop(float x, float y, float w, float h)
{
    if (se_shop_sel < 0 || se_shop_sel >= se.nshops || se.shops[se_shop_sel].locked) { text(F_BODY, x, y + 10, C->muted, 255, LEFT, "Choose a shop to change what it sells and what each item costs."); return; }
    const SeShop* sh = &se.shops[se_shop_sel];
    const int coupons = sh->kind >= 2 && sh->kind <= 4;
    text(F_H2, x, y, C->text, 255, LEFT, fit(F_H2, sh->name, w));
    y += 40;
    y += text_wrap(F_TINY, x, y, w, C->muted, 255, SE_PRICE_NOTE, 1) + 10;
    const uint16_t* items;
    const int n = se_shop_items(&se, se_v(), se_shop_sel, &items);
    const float bottom = y + h - 150, rh = 42;
    group_box(x, y, w, bottom - y);
    const int rows = list_fit(bottom - y, rh);
    static int first;
    if (se_shoprow >= n) se_shoprow = n ? n - 1 : 0;
    list_follow(I_SE_SHOPROW, &first, se_shoprow, rows, n);
    char s[160];
    LIST_EACH(i, first, rows, n) {
        const float ry = list_row(I_SE_SHOPROW, i, x, y, w, rh, i, first, 0, 1);
        const SeItem* it = se_item(&se, items[i]);
        const int off = !se_avail_now()->items[items[i]];
        text(F_BODY, x + 18, ry + 9, off ? C->muted : C->text, 255, LEFT, fit(F_BODY, se_item_name(items[i]), w - 260));
        if (off) text(F_TINY, x + 18 + fminf(w - 260, text_width(F_BODY, se_item_name(items[i]))) + 12, ry + 12, C->muted, 255, LEFT, it && it->group[0] ? (!strcmp(it->group, "mints") ? "not sold with Nature mints off" : "not sold with these battle rules") : "");
        int price, cp;
        se_item_price(&se, se_v(), items[i], &price, &cp);
        const int value = coupons ? cp : price;
        if (coupons) snprintf(s, sizeof s, value ? TRF("%d coupons") : TRF("free"), value);
        else snprintf(s, sizeof s, value ? "₽%d" : TRF("free"), value);
        int edited = 0;
        if (se_v()) for (int k = 0; k < se_v()->nprices; k++) edited |= se_v()->prices[k].item == items[i];
        text(F_BODY, x + w - 70, ry + 9, edited ? ld->pal->play : C->label, 255, RIGHT, s);
        text(F_TINY, x + w - 20, ry + 12, C->muted, 255, RIGHT, "← →");
    }
    if (!n) text(F_BODY, x + 20, y + 20, C->muted, 255, LEFT, "It sells nothing.");
    const float by = bottom + 14;
    button(I_SE_SHOPADD, 0, x, by, 200, 44, "+ Add an item", 1);
    button(I_SE_SHOPADD, 1, x + 212, by, 240, 44, "Add multiple items…", n < SE_MAX_SHOP_ITEMS);
    if (se_shop_edited(&se, se_v(), se_shop_sel)) button(I_SE_SHOPRESET, 0, x + 464, by, 160, 44, "Reset shop", 1);
    text(F_TINY, x, by + 56, C->muted, 255, LEFT, "On an item: ← → change its price by 10, A to type it, move it or take it out.");
}

/* a member editor's field: its label at x, the value box (a stepper, I_SE_FIELD's field) in the right 62 % (all of w without a label) */
static void se_value(int field, float x, float y, float w, float h, const char* label, const char* value, int arrows)
{
    if (label) text(F_SMALL, x, y + (h - 20) / 2, C->label, 255, LEFT, label);
    const float vx = label ? x + w * 0.38f : x, vw = label ? w * 0.62f : w;
    stepper(I_SE_FIELD, field, vx, y, vw, h, F_SMALL, 12, C->text, fit(F_SMALL, value, vw - (arrows ? 56 : 20)), arrows, 0);
}

/* the chests, TMs and Poké Spots (story-editor-page.js fieldHtml): the chosen one's change */
static void se_draw_field(float x, float y, float w, float h)
{
    const int view = se_view - SV_CHESTS, i = se_fsel[view];
    const int n = view == 0 ? se.nchests : view == 1 ? se.ntms : se.nspots;
    static const char* const WHAT[3] = {"Choose a chest to change what is in it.", "Choose a TM to change the move it teaches.", "Choose a Poké Spot to change who visits it."};
    if (i < 0 || i >= n) { text(F_BODY, x, y + 10, C->muted, 255, LEFT, WHAT[view]); return; }
    const SeAvail* a = se_avail_now();
    SeVersion* ver = se_v();
    char s[600];
    text(F_H2, x, y, C->text, 255, LEFT, fit(F_H2, se_field_title(se_view, i), w - 150));
    if (se_field_edited(se_view, i)) button(I_SE_FIELD, SF_FV_RESET, x + w - 120, y - 2, 120, 40, "Reset", 1);
    y += 44;
    snprintf(s, sizeof s, TRF("On the disc · %s"), se_field_label(se_view, i, 1));
    text(F_SMALL, x, y, C->muted, 255, LEFT, fit(F_SMALL, s, w));
    y += 36;
    if (view == 0) {
        int item, count;
        se_chest_get(&se, ver, i, &item, &count);
        y += text_wrap(F_TINY, x, y, w, C->muted, 255, "Only unopened chests change. Story keys stay in their original places.", 1) + 10;
        se_value(SF_FV_ITEM, x, y, w, 44, "Item", se_item_name(item), 0); y += 52;
        snprintf(s, sizeof s, "%d", count);
        se_value(SF_FV_COUNT, x, y, w, 44, "Quantity", s, 1); y += 52;
        if (!a->items[(uint16_t)item]) {
            snprintf(s, sizeof s, TRF("This chest keeps its original contents until you have %s."), TR(se_item_needs(se_item(&se, item))));
            text_wrap(F_TINY, x, y, w, ld->pal->play, 255, s, 1);
        }
    } else if (view == 1) {
        const int move = se_tm_get(&se, ver, i);
        y += text_wrap(F_TINY, x, y, w, C->muted, 255, "Changing TM01–50 affects every copy and keeps the same learners. TM51–184 have fixed moves. Add them under Shops or Chests.", 1) + 10;
        snprintf(s, sizeof s, "%s%s", se_move_name(move), a->moves[(uint16_t)move] ? "" : TR(" (off)"));
        se_value(SF_FV_MOVE, x, y, w, 44, "Move taught", s, 0); y += 52;
        if (!a->moves[(uint16_t)move]) text_wrap(F_TINY, x, y, w, ld->pal->play, 255, "Enable this move's generation to replace the original move.", 1);
    } else {
        const uint16_t* sp;
        const int count = se_spot_get(&se, ver, i, &sp), edited = se_spot_edited(ver, se.spots[i].id);
        y += text_wrap(F_TINY, x, y, w, C->muted, 255, "Each Pokémon you add has an equal chance to visit, even with More Poké Spot Pokémon off. Bonsly and Munchlax keep their special visits. Changes apply to the next draw.", 1) + 10;
        const float bottom = y + h - 190, rh = 42;
        group_box(x, y, w, bottom - y);
        const int rows = list_fit(bottom - y, rh);
        static int first;
        if (se_shoprow >= count) se_shoprow = count ? count - 1 : 0;
        if (!edited) text(F_BODY, x + 18, y + 14, C->muted, 255, LEFT, "Usual visitors. Add a Pokémon to choose your own.");
        else {
            list_follow(I_SE_SHOPROW, &first, se_shoprow, rows, count);
            LIST_EACH(k, first, rows, count) {
                const float ry = list_row(I_SE_SHOPROW, k, x, y, w, rh, k, first, 0, 1);
                se_sprite(sp[k], x + 10, ry + 1, 38);
                snprintf(s, sizeof s, "%s%s", se_species_name(sp[k]), a->species[sp[k]] ? "" : TR(" (off)"));
                text(F_BODY, x + 58, ry + 7, a->species[sp[k]] ? C->text : C->muted, 255, LEFT, fit(F_BODY, s, w - 200));
                text(F_TINY, x + w - 20, ry + 12, C->muted, 255, RIGHT, "A  Remove");
            }
        }
        const float by = bottom + 14;
        button(I_SE_FIELD, SF_FV_ADD, x, by, 220, 44, "+ Add a visitor", edited ? count < SE_MAX_VISITORS : 1);
        snprintf(s, sizeof s, TRF("%d of %d visitors selected. Without an enabled visitor, this spot uses your usual settings."), edited ? count : 0, SE_MAX_VISITORS);
        text_wrap(F_TINY, x, by + 56, w, C->muted, 255, s, 1);
    }
}

/* ---------------------------------------------------------------- the member editor */
static int se_editing_shadow(void) { return se_edit_t >= 0 && se.trainers[se_edit_t].team[se_edit_k].species && se.trainers[se_edit_t].team[se_edit_k].shadow; }
static const SeMember* se_edit_member(void) { return se_edit_t >= 0 ? se_member_of(&se, se_v(), se_edit_t, se_edit_k) : NULL; }
static int se_can_add_shadow(void) { return !se_editing_shadow() && se.trainers[se_edit_t].story; }

static void se_draw_editor(void)
{
    const SeMember* m = se_edit_member();
    if (!m) { se_close_modal(); return; }
    const float px0 = 70, py0 = 84, pw = 1140, ph = 596;
    modal(px0, py0, pw, ph);
    const int shadow = se_editing_shadow(), added = m->add_shadow;
    const SeMember* o = se_original_of(&se, se_edit_t, se_edit_k);
    SeMember e; memset(&e, 0, sizeof e);
    const int edited = !se_same(o && o->species ? o : &e, m);
    char s[400], v[160];
    se_sprite(m->species, px0 + 24, py0 + 18, 64);
    snprintf(s, sizeof s, TRF("%s  Lv %d"), se_species_name(m->species), m->level);
    text(F_H2, px0 + 100, py0 + 20, C->text, 255, LEFT, s);
    if (shadow) {
        int battles = 0;
        for (int g = 0; g < se.nstages; g++) for (int j = 0; j < SE_TEAM; j++) { const SeMember* q = &se.trainers[se.stages[g].t[0]].team[j]; battles += q->species && q->shadow == o->shadow; }
        snprintf(s, sizeof s, TRF("Shadow Pokémon #%d · the same %s, and in the Snag List"), se.trainers[se_edit_t].team[se_edit_k].shadow, battles > 1 ? TR("in all its battles") : TR("wherever it's met"));
    } else snprintf(s, sizeof s, TRF("%s · slot %d%s"), se.trainers[se_edit_t].name, se_edit_k + 1, added ? TR(" · a Shadow Pokémon you added") : "");
    text(F_SMALL, px0 + 100, py0 + 56, C->muted, 255, LEFT, fit(F_SMALL, s, 620));
    float bx = px0 + pw - 24;
    bx -= 110; button(I_SE_FIELD, SF_DONE, bx, py0 + 24, 110, 44, "Done", 1);
    if (!shadow) { bx -= 122; button(I_SE_FIELD, SF_REMOVE, bx, py0 + 24, 114, 44, "Remove", 1); }
    if (edited) { bx -= 102; button(I_SE_FIELD, SF_UNDO, bx, py0 + 24, 94, 44, "Undo", 1); }

    /* the left column: what it is */
    const float lx = px0 + 30, lw = 520, rh = 44, gap = 8;
    float y = py0 + 104;
    const SeShadow* fixed = shadow ? se_shadow(&se, se.trainers[se_edit_t].team[se_edit_k].shadow) : NULL;
    if (fixed && fixed->fixed) { text(F_SMALL, lx, y + 12, C->label, 255, LEFT, "Pokémon"); text(F_SMALL, lx + lw * 0.38f + 14, y + 12, C->muted, 255, LEFT, se_species_name(m->species)); }
    else se_value(SF_SPECIES, lx, y, lw, rh, "Pokémon", se_species_name(m->species), 0);
    y += rh + gap;
    snprintf(v, sizeof v, "%d", m->level);
    se_value(SF_LEVEL, lx, y, lw, rh, "Level", v, 1); y += rh + gap;
    se_value(SF_ITEM, lx, y, lw, rh, "Held item", se_item_name(m->item), 0); y += rh + gap;
    const SeSpecies* sp = se_species(&se, m->species);
    if (m->ability < 0) snprintf(v, sizeof v, TRF("Random"));
    else if (m->ability == 2) snprintf(v, sizeof v, TRF("Hidden ability%s"), se_avail_now()->hidden ? "" : TR(" (off)"));
    else snprintf(v, sizeof v, "%s", sp && sp->abil[m->ability][0] ? sp->abil[m->ability] : m->ability ? TR("Ability 2") : TR("Ability 1"));
    se_value(SF_ABILITY, lx, y, lw, rh, "Ability", v, 1); y += rh + gap;
    se_value(SF_NATURE, lx, y, lw, rh, "Nature", m->nature < 0 ? "Random" : SE_NATURES[m->nature % 25], 1); y += rh + gap;
    if (se.xd && m->nature < 0) { text(F_SMALL, lx, y + 12, C->label, 255, LEFT, "Gender"); text(F_SMALL, lx + lw * 0.38f + 14, y + 12, C->muted, 255, LEFT, "rolled with the nature"); }
    else se_value(SF_GENDER, lx, y, lw, rh, "Gender", m->gender < 0 ? "Random" : SE_GENDERS[m->gender % 3], 1);
    y += rh + gap;
    if (se_can_add_shadow()) {
        const int used = se_added_shadows(&se, se_v()), full = !added && used >= se_added_limit(&se);
        snprintf(v, sizeof v, TRF("Shadow Pokémon (%d of %d added)"), used, se_added_limit(&se));
        if (full) text(F_SMALL, lx, y + 4, C->muted, 255, LEFT, fit(F_SMALL, "All the Shadow Pokémon the game has room for are in this version.", lw));
        else check(I_SE_FIELD, SF_SHADOW, lx, y + 4, v, added);
        y += rh + gap;
    }
    /* (beside the Shadow Pokémon's: a row of its own lay over the IVs) */
    if (se.iv_random) { check(I_SE_FIELD, SF_IVRANDOM, se_can_add_shadow() ? lx + lw - 24 - text_width(F_BODY, "Random IVs") - 16 : lx, se_can_add_shadow() ? y - rh - gap + 4 : y + 4, "Random IVs", !m->has_ivs); y += rh + gap; }

    /* the right column: its moves */
    const float qx = px0 + pw / 2 + 20, qw = pw / 2 - 50;
    float qy = py0 + 104;
    text(F_SMALL, qx, qy - 26, C->title, 255, LEFT, "MOVES");
    for (int i = 0; i < 4; i++) {
        const int moff = m->moves[i] && !se_avail_now()->moves[(uint16_t)m->moves[i]];
        snprintf(v, sizeof v, "%s%s", se_move_name(m->moves[i]), moff ? TR(" (off)") : "");
        se_value(SF_MOVE + i, qx, qy, qw, rh, NULL, v, 0);
        qy += rh + gap;
    }
    const int sets = se_has_set(&se, se_avail_now(), m->species);   /* (none from a data.txt before them: the button isn't there) */
    button(I_SE_FIELD, SF_LEARN, qx, qy, sets ? 184 : 240, 40, "Use level-up moves", 1);
    if (sets) button(I_SE_FIELD, SF_SETS, qx + 192, qy, 226, 40, "Use competitive moves", 1);
    if (!shadow && !added && se.extras) check(I_SE_FIELD, SF_SHINY, qx + (sets ? 432 : 262), qy + 6, "Shiny", m->shiny);   /* (a build without shiny opponents: not offered) */
    qy += 52;
    if (se.xd && (shadow || added) && m->has_sm) {
        text(F_SMALL, qx, qy, C->title, 255, LEFT, "SHADOW MOVES");
        qy += 26;
        for (int i = 0; i < 4; i++) {
            se_value(SF_SM + i, qx + (i % 2) * (qw / 2 + 4), qy + (i / 2) * (rh + gap), qw / 2 - 4, rh, NULL, se_move_name(m->sm[i]), 0);
        }
        qy += 2 * (rh + gap);
    }

    /* IVs and EVs, across */
    float sy = py0 + ph - 150;
    const float cw = (pw - 60 - 80) / 6;
    text(F_SMALL, lx, sy + 12, C->label, 255, LEFT, "IVs");
    if (!m->has_ivs) text(F_SMALL, lx + 80, sy + 12, C->muted, 255, LEFT, se.xd ? "Rolled by the game." : "Random, as the game rolls them.");
    else for (int i = 0; i < 6; i++) { snprintf(v, sizeof v, "%s %d", TR(SE_STATS[i]), m->ivs[i]); se_value(SF_IV + i, lx + 80 + i * cw, sy, cw - 8, 40, NULL, v, 0); }
    sy += 50;
    text(F_SMALL, lx, sy + 12, C->label, 255, LEFT, "EVs");
    if (se.xd && m->nature < 0) text(F_SMALL, lx + 80, sy + 12, C->muted, 255, LEFT, "With a random nature, XD rolls its gender, IVs and EVs too.");
    else for (int i = 0; i < 6; i++) { snprintf(v, sizeof v, "%s %d", TR(SE_STATS[i]), m->evs[i]); se_value(SF_EV + i, lx + 80 + i * cw, sy, cw - 8, 40, NULL, v, 0); }
    sy += 50;
    /* why something doesn't play as shown */
    s[0] = 0;
    if (!se_species_on(m->species)) snprintf(s, sizeof s, TRF("%s's generation is off under Settings → Later generations, so the disc's Pokémon battles in its place until you turn it on."), se_species_name(m->species));
    else if (m->item && !se_avail_now()->items[(uint16_t)m->item]) snprintf(s, sizeof s, TRF("%s is held in battle only with later battle rules (Settings → Later generations). Until then this Pokémon holds no item; the version keeps it."), se_item_name(m->item));
    else if (m->ability == 2 && !se_avail_now()->hidden) snprintf(s, sizeof s, TRF("It has its hidden ability with Hidden abilities on (battle rules of a later generation). Until then it has its first ability; the version keeps it."));
    else if (m->shiny && !se.extras) snprintf(s, sizeof s, "%s %s", TR(SE_NO_EXTRAS), TR("It plays as it is, not shiny; the version keeps it shiny."));
    else if (added) snprintf(s, sizeof s, TRF("A Shadow Pokémon you add can be snagged like the story's: once it is, this trainer battles with it as an ordinary Pokémon."));
    else if (fixed && fixed->fixed) snprintf(s, sizeof s, "%s", fixed->note);
    if (s[0]) text_wrap(F_TINY, lx, sy + 2, pw - 60, ld->pal->play, 255, s, 1);
    else text(F_TINY, lx, sy + 2, C->muted, 255, LEFT, "←→ change a value · A choose or type it · B done");
}

/* ---------------------------------------------------------------- the picker */
static int se_pick_cmp_species(const void* a, const void* b) { return strcasecmp(se_species_name(*(const int*)a), se_species_name(*(const int*)b)); }
static int se_pick_cmp_move(const void* a, const void* b) { return strcasecmp(se_move_name(*(const int*)a), se_move_name(*(const int*)b)); }
static int se_pick_cmp_item(const void* a, const void* b) { return strcasecmp(se_item_name(*(const int*)a), se_item_name(*(const int*)b)); }
static int se_item_rank(int id)
{
    const SeItem* it = se_item(&se, id);
    static const char* const G[8] = {"gen4", "gen6", "machines", "balls", "mega", "z", "gen7", "mints"};   /* (the PC's ITEM_GROUPS order) */
    if (!it || !it->group[0]) return 0;
    for (int i = 0; i < 8; i++) if (!strcmp(it->group, G[i])) return i + 1;
    return 9;
}
static int se_pick_cmp_grouped(const void* a, const void* b)
{
    const int x = *(const int*)a, y = *(const int*)b;
    if (se_pick_kind == PK_SPECIES || se_pick_kind == PK_VISITOR) {
        const SeSpecies* p = se_species(&se, x), *q = se_species(&se, y);
        if ((p ? p->gen : 0) != (q ? q->gen : 0)) return (p ? p->gen : 0) - (q ? q->gen : 0);
        return se_pick_cmp_species(a, b);
    }
    if (se_pick_kind == PK_IMPORT) return strcasecmp(se_files[x], se_files[y]);
    if (se_pick_kind == PK_ITEM || se_pick_kind == PK_SHOP || se_pick_kind == PK_CHEST || se_pick_kind == PK_BULK) {
        if (!x || !y) return !y - !x;
        if (se_item_rank(x) != se_item_rank(y)) return se_item_rank(x) - se_item_rank(y);
        return se_pick_cmp_item(a, b);
    }
    if (!x || !y) return !y - !x;
    return se_pick_cmp_move(a, b);
}
static void se_pick_make(void)
{
    free(se_pick_list);
    se_pick_list = malloc(sizeof(int) * (size_t)(se.nspecies + se.nmoves + se.nitems + se_nfiles + 2));
    se_pick_n = 0;
    if (!se_pick_list) return;
    const SeAvail* a = se_avail_now();
    const SeMember* m = se_edit_member();
    if (se_pick_kind == PK_SPECIES || se_pick_kind == PK_VISITOR) {
        for (int i = 0; i < se.nspecies; i++) {
            const SeSpecies* sp = &se.species[i];
            if (sp->gen && !a->species[sp->id]) continue;   /* (the later ones the settings give the game now, as the PC lists them) */
            if (se_pick_kind == PK_VISITOR && (sp->id == 413 || sp->id == 414)) continue;   /* (Bonsly and Munchlax keep their own visits) */
            if (se_match(sp->name, se_pick_query)) se_pick_list[se_pick_n++] = sp->id;
        }
    } else if (se_pick_kind == PK_MOVE || se_pick_kind == PK_SM || se_pick_kind == PK_TM) {
        int any_shadow = 0;
        for (int i = 0; m && i < 4; i++) { const SeMove* mv = se_move(&se, m->moves[i]); any_shadow |= mv && mv->shadow; }
        if (!se_pick_query[0] && se_pick_kind != PK_TM) se_pick_list[se_pick_n++] = 0;
        for (int i = 0; i < se.nmoves; i++) {
            const SeMove* mv = &se.moves[i];
            if (se_pick_kind == PK_SM ? !mv->shadow : (mv->shadow && (se_pick_kind == PK_TM || !any_shadow))) continue;   /* (a TM never teaches a Shadow move) */
            if (se_pick_kind != PK_SM && i >= se.ndisc_moves && !a->moves[mv->id]) continue;
            if (se_match(mv->name, se_pick_query)) se_pick_list[se_pick_n++] = mv->id;
        }
    } else if (se_pick_kind == PK_IMPORT) {
        for (int i = 0; i < se_nfiles; i++) if (se_match(se_files[i], se_pick_query)) se_pick_list[se_pick_n++] = i;
    } else {
        const uint16_t* sold = NULL;
        const int nsold = se_pick_kind == PK_BULK ? se_shop_items(&se, se_v(), se_shop_sel, &sold) : 0;
        if (se_pick_kind == PK_ITEM && !se_pick_query[0]) se_pick_list[se_pick_n++] = 0;
        for (int i = 0; i < se.nitems; i++) {
            if (se_pick_kind == PK_ITEM && se.items[i].bag) continue;                  /* (the Game Corner's are never held) */
            if (se_pick_kind == PK_CHEST && !se_chest_chestable(&se.items[i])) continue;   /* (a chest holds ordinary items) */
            int have = 0;   /* (several at once: only what the shop hasn't) */
            for (int k = 0; k < nsold; k++) have |= sold[k] == se.items[i].id;
            if (!have && se_match(se.items[i].name, se_pick_query)) se_pick_list[se_pick_n++] = se.items[i].id;
        }
    }
    qsort(se_pick_list, (size_t)se_pick_n, sizeof(int), se_pick_cmp_grouped);
    if (se_pick_sel >= se_pick_n) se_pick_sel = se_pick_n ? se_pick_n - 1 : 0;
}
static void se_open_modal(int level)
{
    se_focus_back[se_modal & 3] = focus[page];
    se_modal = level;
    focus[page] = 0;
    focused_kind = -1;
}
static void se_close_modal(void)
{
    if (!se_modal) return;
    const int back = se_modal == 2 ? se_pick_from : 0;
    se_modal = back;
    focus[page] = se_focus_back[back & 3];
    focused_kind = -1;
    if (!se_modal) se_flush();
}
static void se_pick_open(int kind, int slot)
{
    se_pick_kind = kind; se_pick_slot = slot; se_pick_sel = se_pick_first = 0; se_pick_query[0] = 0;
    se_pick_from = se_modal;
    se_pick_make();
    /* the current choice first in view */
    const SeMember* m = se_edit_member();
    int now = -1;
    if (m && kind == PK_SPECIES) now = m->species;
    if (m && kind == PK_MOVE) now = m->moves[slot];
    if (m && kind == PK_SM) now = m->sm[slot];
    if (m && kind == PK_ITEM) now = m->item;
    if (kind == PK_CHEST) { int c; se_chest_get(&se, se_v(), se_fsel[0], &now, &c); }
    if (kind == PK_TM) now = se_tm_get(&se, se_v(), se_fsel[1]);
    se_open_modal(2);
    for (int i = 0; i < se_pick_n; i++) if (se_pick_list[i] == now) { se_pick_sel = i; se_pick_first = i > 3 ? i - 3 : 0; focus[page] = 1 + (i - se_pick_first); }
}
/* one picker row (picker() calls it): the choice's sprite and name at the left, its note (generation, price, off) at the right */
static void se_pick_row(int i, float ry, float lx, float lw)
{
    const SeAvail* a = se_avail_now();
    const int id = se_pick_list[i];
    const int species_like = se_pick_kind == PK_SPECIES || se_pick_kind == PK_VISITOR, item_like = se_pick_kind == PK_ITEM || se_pick_kind == PK_SHOP || se_pick_kind == PK_CHEST || se_pick_kind == PK_BULK;
    if (se_pick_kind == PK_IMPORT) { text(F_BODY, lx + 18, ry + 7, C->text, 255, LEFT, fit(F_BODY, se_files[id], lw - 36)); return; }
    const char* name = species_like ? se_species_name(id) : se_pick_kind == PK_MOVE || se_pick_kind == PK_SM || se_pick_kind == PK_TM ? se_move_name(id) : se_item_name(id);
    char s[160] = "";
    if (species_like) se_sprite(id, lx + 10, ry + 1, 38);
    const int bulk = se_pick_kind == PK_BULK, checked = bulk && se_bulk[id >> 3] >> (id & 7) & 1;
    if (bulk) text(F_BODY, lx + 18, ry + 7, checked ? ld->pal->play : C->muted, 255, LEFT, checked ? "✓" : "·");
    text(F_BODY, lx + (species_like ? 58 : bulk ? 46 : 18), ry + 7, C->text, 255, LEFT, fit(F_BODY, name, lw - 280));
    if (species_like) { const SeSpecies* sp = se_species(&se, id); if (sp && sp->gen) snprintf(s, sizeof s, "%s", sp->gen == 4 ? TR("Generation 4") : sp->gen == 6 ? TR("Generations 5 and 6") : TR("Generation 7")); }
    else if (item_like) {
        const SeItem* it = se_item(&se, id);
        int l = 0;
        if (it && it->group[0]) l = snprintf(s, sizeof s, "%s%s", !strcmp(it->group, "mega") ? TR("Mega Stone") : !strcmp(it->group, "z") ? TR("Z-Crystal") : !strcmp(it->group, "machines") ? TR("Game Corner TM") : !strcmp(it->group, "balls") ? TR("Game Corner Poké Ball") : !strcmp(it->group, "gen4") ? TR("Generation 4") : !strcmp(it->group, "gen6") ? TR("Generations 5 and 6") : !strcmp(it->group, "mints") ? TR("Nature mint") : TR("Generation 7"), a->items[id] ? "" : TR(", off"));
        if ((se_pick_kind == PK_SHOP || bulk) && it) snprintf(s + l, sizeof s - l, "%s₽%d", l ? " · " : "", it->price);
    } else if (id && !a->moves[id]) snprintf(s, sizeof s, TRF("off"));
    text(F_TINY, lx + lw - 18, ry + 11, C->muted, 255, RIGHT, s);
}

/* a shop item's kind for the buttons that check many at once (shopBulkCategory; the Mega Stones by their group, as a name that
 * ends in "ite" is Eviolite too), numbered as SE_BULK's */
static const char* const SE_BULK[7] = {"All shown", "Mega Stones", "Z-Crystals", "TMs", "Poké Balls", "Evo items", "Clear"};
static int se_bulk_kind(const SeItem* it)
{
    static const char* const EVO[] = {"Stone", "Shard", "Metal Coat", "King's Rock", "Dragon Scale", "Up-Grade", "Dubious Disc", "Protector", "Electirizer", "Magmarizer",
        "Reaper Cloth", "Razor Claw", "Razor Fang", "Prism Scale", "Deep Sea", "Sachet", "Whipped Dream"};
    const size_t n = strlen(it->name);
#define ENDS(w) (n >= strlen(w) && !strcasecmp(it->name + n - strlen(w), w))
    if (!strcmp(it->group, "machines") || (!strncasecmp(it->name, "TM", 2) && it->name[2] >= '0' && it->name[2] <= '9')) return 3;
    if (ENDS("ium Z")) return 2;
    if (!strcmp(it->group, "mega")) return 1;
    if (ENDS("Ball")) return 4;
    for (size_t i = 0; i < sizeof EVO / sizeof *EVO; i++) if (ENDS(EVO[i])) return 5;
#undef ENDS
    return 0;
}
static int se_bulk_count(void)
{
    int n = 0;
    for (int i = 0; i < se.nitems; i++) n += se_bulk[se.items[i].id >> 3] >> (se.items[i].id & 7) & 1;
    return n;
}
/* under the list: the buttons that check a kind of item, how many are checked, and Add selected */
static void se_draw_bulk(float x, float y, float w)
{
    if (!skin) framed(x - 28, y - 14, w + 56, 106, 18, 1, C->group_line, C->sheet);
    tabs_s(I_SE_BULK, SE_BULK, 7, -1, x, y, 0, 0, 9, 7, TAB_STYLE(.h = 32, .font = F_TINY, .gap = 6, .pad = 24));
    char s[48];
    const int n = se_bulk_count();
    snprintf(s, sizeof s, TRF("%d selected"), n);
    text(F_BODY, x + w - 200 - 18, y + 48, C->muted, 255, RIGHT, s);
    button(I_SE_BULK, 7, x + w - 200, y + 40, 200, 40, "Add selected", n > 0);
}

static void se_draw_picker(void)
{
    static const char* const T[10] = {"Choose a Pokémon", "Choose a move", "Choose a Shadow move", "Choose a held item", "Add an item to the shop", "Choose what the chest holds", "Choose the move the TM teaches", "Add a visitor", "Import story edits", "Add multiple items"};
    const int bulk = se_pick_kind == PK_BULK;
    se_pick_rows = picker(bulk ? 480 : 596, T[se_pick_kind], I_SE_PSEARCH, se_pick_query, I_SE_PICK, &se_pick_first, se_pick_sel, se_pick_n, se_pick_row,
                          se_pick_kind == PK_SPECIES || se_pick_kind == PK_VISITOR
                          ? "A later generation's Pokémon is offered once it's on under Settings → Later generations.   B  Cancel"
                          : bulk ? "A  Check     ←→  Buttons     -  Search     B  Cancel" : "A  Choose     -  Search     B  Cancel");
    if (bulk) se_draw_bulk(268, 584, 744);
}

static void se_draw_shopmenu(void)
{
    const float px0 = 400, py0 = 200, pw = 480, ph = 330;
    modal(px0, py0, pw, ph);
    const uint16_t* items;
    const int n = se_shop_items(&se, se_v(), se_shop_sel, &items);
    if (se_shoprow >= n) { se_close_modal(); return; }
    text(F_LABEL, px0 + 28, py0 + 22, C->text, 255, LEFT, fit(F_LABEL, se_item_name(items[se_shoprow]), pw - 56));
    static const char* const B[4] = {"Type its price", "Move up", "Move down", "Take it out"};
    for (int i = 0; i < 4; i++) button(I_SE_SHOPMENU, i, px0 + 28, py0 + 70 + i * 56, pw - 56, 46, B[i], i == 0 || (i == 1 && se_shoprow > 0) || (i == 2 && se_shoprow < n - 1) || i == 3);
}

/* a trainer's battle quotes: three lines (A types one; blank is the original dialogue) */
static void se_draw_quotes(void)
{
    const float px0 = 260, py0 = 150, pw = 760, ph = 400;
    modal(px0, py0, pw, ph);
    if (se_edit_t < 0) { se_close_modal(); return; }
    char s[200];
    snprintf(s, sizeof s, TRF("Battle quotes · %s"), se.trainers[se_edit_t].name);
    text(F_LABEL, px0 + 28, py0 + 22, C->text, 255, LEFT, fit(F_LABEL, s, pw - 56));
    text_wrap(F_TINY, px0 + 28, py0 + 62, pw - 56, C->muted, 255, "Use up to 28 characters per line. Leave a line blank for the original dialogue. Some battles skip these scenes.", 1);
    static const char* const L[3] = {"Before battle", "Trainer wins", "Trainer loses"};
    for (int i = 0; i < 3; i++) {
        const char* q = se_quote_of(se_v(), se_edit_t, i);
        se_value(SF_Q + i, px0 + 28, py0 + 120 + i * 56, pw - 56, 46, L[i], q[0] ? q : "Original dialogue", 0);
    }
    button(I_SE_FIELD, SF_QCLEAR, px0 + 28, py0 + ph - 74, 190, 46, "Clear all", se_quoted(se_v(), se_edit_t));
    button(I_SE_FIELD, SF_QDONE, px0 + pw - 28 - 130, py0 + ph - 74, 130, 46, "Done", 1);
}

static void draw_story(void)
{
    float sx, sy, sw, sh;
    page_head(&sx, &sy, &sw, &sh, T_story_title, NULL);
    const float x = sx + 28, top = sy + 18, bottom = sy + sh - 16;
    frame_step("story: sheet");   /* (why: the slow-frame line names the page's parts, 2026-12-23 HW: its in and out) */
    const int ready = se_take(0);
    frame_step("story: data");
    if (ready != 1) {
        text_wrap(F_BODY, x, top + 56, sw - 64, C->muted, 255, ready == 2 ? TR("Reading the Story editor's data…") : se_why, 1);
        return;
    }
    /* the disc's sprites (and the menu language's names): not on the page's first frame, which shows without them */
    if (se_shown) {
        const u64 t0 = armGetSystemTick();
        dx_load();
        const u64 ms = armTicksToNs(armGetSystemTick() - t0) / 1000000;
        if (ms >= 5) colo_log("launcher: the Story editor: the disc's Pokédex and names read for its sprites in %llu ms\n", (unsigned long long)ms);
    }
    se_shown = 1;
    frame_step("story: pokédex");
    if (se_dirty && armTicksToNs(armGetSystemTick() - se_dirty_at) > 1500000000ull && !se_modal) se_flush();
    se_run_now();
    se_version_bar(x + 200, top);
    se_status(x, top + 56, se_share_bar(sx + sw - 28, top + 50) - x - 12);
    float note_h = 0;   /* the save's run or Difficulty changes the teams: said here, with the switch to the run's */
    const char* note = se_teams_note();
    if (note[0]) {
        static const char* const SHOW[2] = {"The disc's teams", "Your run"};
        tabs_s(I_SE_SHOW, SHOW, 2, se_show_run, x, top + 88, 162, 0, 9, 8, TAB_STYLE(.h = 34, .font = F_TINY, .gap = 6));
        note_h = fmaxf(34, text_wrap(F_TINY, x + 330 + 20, top + 86, sw - 56 - 350, C->muted, 255, note, 1)) + 10;
    }
    /* the left column: the views, the search, the list */
    const float lw = 330, ly = top + 88 + note_h;
    static const char* const V[SV_COUNT] = {"Places", "Shadows", "Shops", "Chests", "TMs", "Poké Spots"};
    const float vw = (lw - 12) / 3;
    const char* vl[3];
    for (int i = 0; i < 3; i++) vl[i] = fit(F_TINY, V[i], vw - 10);
    tabs_s(I_SE_VIEW, vl, 3, se_view, x, ly, vw, 0, 9, 8, TAB_STYLE(.h = 34, .font = F_TINY, .gap = 6));
    float ex = 0;   /* the field's views, a row of their own when the data has them */
    for (int i = SV_CHESTS, j = 0; i < SV_COUNT; i++) if (se_view_has(i)) { tab(I_SE_VIEW, i, x + j++ * (vw + 6), ly + 40, vw, 34, 9, F_TINY, 8, fit(F_TINY, V[i], vw - 10), se_view == i); ex = 40; }
    field(I_SE_SEARCH, 0, x, ly + 44 + ex, lw, 40, se_query, se_view == SV_PLACES ? "Search trainers or Pokémon (-)" : se_view == SV_SHADOWS ? "Search Shadow Pokémon (-)"
          : se_view == SV_CHESTS ? "Search places or items (-)" : se_view == SV_TMS ? "Search TMs or moves (-)" : se_view == SV_SPOTS ? "Search spots or Pokémon (-)" : "Search shops (-)");
    se_draw_nav(x, ly + 94 + ex, lw, bottom - ly - 94 - ex);
    const float mx = x + lw + 20;
    if (se_view == SV_PLACES) {
        const float cw = 300;
        se_draw_cards(mx, ly, cw, bottom - ly);
        se_draw_card(mx + cw + 20, ly, sx + sw - 28 - (mx + cw + 20), bottom - ly);
    } else if (se_view == SV_SHADOWS) se_draw_shadow(mx, ly, sx + sw - 28 - mx);
    else if (se_view >= SV_CHESTS) se_draw_field(mx, ly, sx + sw - 28 - mx, bottom - ly);
    else se_draw_shop(mx, ly, sx + sw - 28 - mx, bottom - ly);
    if (se_modal) {
        nitems = 0;   /* (only the dialog's items take the focus) */
        if (se_modal == 1 || (se_modal == 2 && se_pick_from == 1)) se_draw_editor();
        if (se_modal == 2) { nitems = 0; se_draw_picker(); }
        if (se_modal == 3) se_draw_shopmenu();
        if (se_modal == 4) se_draw_quotes();
    }
    if (se_first_match) {   /* (no match: the focus stays on the search) */
        se_first_match = 0;
        for (int j = 0, k = 0; j < nitems; j++) if (focusable(&items[j])) {
            if (items[j].kind == (se_modal == 2 ? I_SE_PICK : I_SE_NAV) && items[j].arg == 0) { focus[page] = k; break; }
            k++;
        }
    }
}

/* ---------------------------------------------------------------- doing things */
static int se_number(const char* header, int value, int max, int* out)
{
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) { say("The keyboard couldn't open."); return 0; }
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetType(&kbd, SwkbdType_NumPad);
    swkbdConfigSetHeaderText(&kbd, TR(header));
    char init[16], s[16] = "";
    snprintf(init, sizeof init, "%d", value);
    swkbdConfigSetInitialText(&kbd, init);
    swkbdConfigSetStringLenMax(&kbd, 5);
    const Result rc = swkbdShow(&kbd, s, sizeof s);
    swkbdClose(&kbd);
    if (R_FAILED(rc) || !s[0]) return 0;
    const int n = atoi(s);
    *out = n < 0 ? 0 : n > max ? max : n;
    return 1;
}
static void se_set_view(int view)
{
    if (view == se_view || view < 0 || view >= SV_COUNT || !se_view_has(view)) return;
    se_view = view; se_query[0] = 0; se_nav_sel = se_nav_first = 0;
}
static void se_search(void)
{
    char s[48];
    if (se_modal == 2) {
        keyboard("Search", NULL, "A name, or part of one", se_pick_query, 30, s, sizeof s);
        snprintf(se_pick_query, sizeof se_pick_query, "%s", s);
        se_pick_sel = se_pick_first = 0;
        se_pick_make();
        se_first_match = s[0] && se_pick_n;
        return;
    }
    keyboard("Search", NULL, se_view == SV_PLACES ? "A trainer, a place or a Pokémon" : "A name, or part of one", se_query, 30, s, sizeof s);
    snprintf(se_query, sizeof se_query, "%s", s);
    se_nav_sel = se_nav_first = 0;
    se_first_match = s[0] != 0;
}
/* a member changed through the editor: on the version's team (or its Shadow Pokémon), the paired team too */
static SeMember* se_change_begin(int* partner)
{
    SeVersion* v = se_editable();
    if (!v) return NULL;
    *partner = se_linked_partner(&se, v, se_edit_t, se_edit_k, se_unlinked);
    return se_member_to_change(&se, v, se_edit_t, se_edit_k);
}
static void se_change_end(int partner)
{
    if (!se_editing_shadow()) se_mirror(&se, se_v(), se_edit_t, partner, se_edit_k);
    se_changed();
}
static int se_first_shadow_move(void)
{
    int best = 0;
    for (int i = 0; i < se.ndisc_moves; i++) if (se.moves[i].shadow && (!best || se.moves[i].id < best)) best = se.moves[i].id;
    return best;
}
static void se_ability_step(SeMember* m, int dir)
{
    /* Random (Colosseum), the species' abilities, its hidden one */
    int opts[5], n = 0;
    const SeSpecies* sp = se_species(&se, m->species);
    if (se.ability_random) opts[n++] = -1;
    opts[n++] = 0;
    if (sp && sp->abil[1][0]) opts[n++] = 1;
    opts[n++] = 2;
    int at = 0;
    for (int i = 0; i < n; i++) if (opts[i] == m->ability) at = i;
    m->ability = (int16_t)opts[(at + dir + n) % n];
}
static int se_adjust(int field, int dir)
{
    if (field == SF_LEVEL || field == SF_ABILITY || field == SF_NATURE || field == SF_GENDER || (field >= SF_IV && field < SF_EV + 6)) {
        int partner;
        SeMember* m = se_change_begin(&partner);
        if (!m) return 1;
        if (field == SF_LEVEL) m->level = (int16_t)(((m->level - 1 + dir) % 100 + 100) % 100 + 1);
        else if (field == SF_ABILITY) se_ability_step(m, dir);
        else if (field == SF_NATURE) {
            m->nature = (int16_t)((m->nature + 1 + dir + 26) % 26 - 1);
            if (se.xd) {
                if (m->nature < 0) { m->gender = -1; m->has_ivs = 0; }
                else { if (m->gender < 0) m->gender = 0; if (!m->has_ivs) { m->has_ivs = 1; memset(m->ivs, 0, sizeof m->ivs); } }
            }
        } else if (field == SF_GENDER) m->gender = (int16_t)((m->gender + 1 + dir + 4) % 4 - 1);
        else if (field < SF_EV) { if (m->has_ivs) m->ivs[field - SF_IV] = (int16_t)((m->ivs[field - SF_IV] + dir + 32) % 32); }
        else { int e = m->evs[field - SF_EV] + dir * 4; m->evs[field - SF_EV] = (int16_t)(e < 0 ? se.ev_max : e > se.ev_max ? 0 : e); }
        se_change_end(partner);
        return 1;
    }
    if (field == SF_FV_COUNT && se_view == SV_CHESTS) {   /* a chest's quantity */
        SeVersion* v = se_editable();
        if (!v) return 1;
        int item, count;
        se_chest_get(&se, v, se_fsel[0], &item, &count);
        count += dir;
        se_chest_set(&se, v, se_fsel[0], item, count < 1 ? 1 : count > 99 ? 99 : count);
        se_changed();
        return 1;
    }
    return 0;
}
static void se_field(int field)
{
    int partner, n;
    SeMember* m;
    switch (field) {
    case SF_SPECIES: se_pick_open(PK_SPECIES, 0); return;
    case SF_ITEM: se_pick_open(PK_ITEM, 0); return;
    case SF_DONE: se_close_modal(); return;
    case SF_LEVEL:
        if (!se_edit_member() || !se_number("Level (1 to 100)", se_edit_member()->level, 100, &n)) return;
        if ((m = se_change_begin(&partner))) { m->level = (int16_t)(n < 1 ? 1 : n); se_change_end(partner); }
        return;
    case SF_ABILITY: case SF_NATURE: case SF_GENDER: se_adjust(field, 1); return;
    case SF_SHINY:
        if (!se.extras || !(m = se_change_begin(&partner))) return;
        if (!m->add_shadow && !se_editing_shadow()) m->shiny = !m->shiny;   /* (a Shadow Pokémon is never shiny) */
        se_change_end(partner);
        return;
    case SF_QUOTES:   /* a trainer's battle quotes: the card's */
        {
            const int c = se_card_now();
            if (c < 0 || !se.extras) return;
            se_edit_t = se_card_trainer(c);
            se_open_modal(4);
        }
        return;
    case SF_QCLEAR: case SF_QDONE:
        if (field == SF_QDONE) { se_close_modal(); return; }
        if (se_editable()) { for (int i = 0; i < 3; i++) se_quote_set(&se, se_v(), se_edit_t, i, ""); se_changed(); }
        return;
    case SF_FV_ITEM: se_edit_t = -1; se_pick_open(PK_CHEST, 0); return;
    case SF_FV_MOVE: se_edit_t = -1; se_pick_open(PK_TM, 0); return;
    case SF_FV_ADD: se_edit_t = -1; se_pick_open(PK_VISITOR, 0); return;
    case SF_FV_COUNT: {
        int item, count;
        se_chest_get(&se, se_v(), se_fsel[0], &item, &count);
        if (!se_number("Quantity (1 to 99)", count, 99, &n)) return;
        if (se_editable()) { se_chest_set(&se, se_v(), se_fsel[0], item, n < 1 ? 1 : n); se_changed(); }
        return;
    }
    case SF_FV_RESET:
        if (!se_editable()) return;
        if (se_view == SV_CHESTS) { const int id = se.chests[se_fsel[0]].id; se_v()->chest_item[id] = 0; se_v()->chest_count[id] = 0; }
        else if (se_view == SV_TMS) se_v()->tm_move[se.tms[se_fsel[1]].id] = 0;
        else se_spot_reset(&se, se_v(), se_fsel[2]);
        se_changed();
        return;
    case SF_SHADOW:
        if (!(m = se_change_begin(&partner))) return;
        if (!m->add_shadow && se_added_shadows(&se, se_v()) < se_added_limit(&se)) {
            m->add_shadow = 1;
            m->shiny = 0;   /* (a Shadow Pokémon is not shiny) */
            if (se.xd) { m->has_sm = 1; memset(m->sm, 0, sizeof m->sm); m->sm[0] = (int16_t)se_first_shadow_move(); }
        } else { m->add_shadow = 0; m->has_sm = 0; memset(m->sm, 0, sizeof m->sm); }
        se_change_end(partner);
        return;
    case SF_IVRANDOM:
        if (!(m = se_change_begin(&partner))) return;
        if (m->has_ivs) m->has_ivs = 0; else { m->has_ivs = 1; for (int i = 0; i < 6; i++) m->ivs[i] = 31; }
        se_change_end(partner);
        return;
    case SF_LEARN:
        if (!(m = se_change_begin(&partner))) return;
        se_level_up_moves(&se, m->species, m->level, m->moves);
        se_change_end(partner);
        return;
    case SF_SETS: {
        int16_t four[4];
        const SeMember* now = se_edit_member();
        if (!now) return;
        if (!se_competitive_moves(&se, se_v(), se_avail_now(), se_edit_t, now, four)) { say("%s has no competitive moves it can know at this level.", se_species_name(now->species)); return; }
        if (!(m = se_change_begin(&partner))) return;
        memcpy(m->moves, four, sizeof four);
        se_change_end(partner);
        return;
    }
    case SF_UNDO: {
        SeVersion* v = se_editable();
        if (!v) return;
        const SeMember* o = &se.trainers[se_edit_t].team[se_edit_k];
        if (o->species && o->shadow) v->has_shadow[o->shadow] = 0;
        else {
            partner = se_linked_partner(&se, v, se_edit_t, se_edit_k, se_unlinked);
            se_team_for(&se, v, se_edit_t)[se_edit_k] = *o;
            se_mirror(&se, v, se_edit_t, partner, se_edit_k);
            if (!o->species) { se_changed(); se_close_modal(); return; }
        }
        se_changed();
        return;
    }
    case SF_REMOVE: {
        SeVersion* v = se_editable();
        if (!v) return;
        SeMember* team = se_team_for(&se, v, se_edit_t);
        int others = 0;
        for (int k = 0; k < SE_TEAM; k++) others += k != se_edit_k && ((team[k].species && !team[k].shadow) || (se.trainers[se_edit_t].team[k].species && se.trainers[se_edit_t].team[k].shadow));
        if (!others) { say("A trainer needs at least one Pokémon."); return; }
        partner = se_linked_partner(&se, v, se_edit_t, se_edit_k, se_unlinked);
        memset(&team[se_edit_k], 0, sizeof team[se_edit_k]);
        team[se_edit_k].ability = team[se_edit_k].nature = team[se_edit_k].gender = -1;
        se_mirror(&se, v, se_edit_t, partner, se_edit_k);
        se_changed();
        se_close_modal();
        return;
    }
    }
    if (field >= SF_Q && field < SF_Q + 3 && se_edit_t >= 0) {   /* a battle quote's line: typed */
        char typed[SE_QUOTE * 2], now[SE_QUOTE];
        snprintf(now, sizeof now, "%s", se_quote_of(se_v(), se_edit_t, field - SF_Q));
        if (!keyboard("Battle quote", NULL, "Up to 28 characters", now, 28, typed, sizeof typed)) return;
        if (se_editable()) { se_quote_set(&se, se_v(), se_edit_t, field - SF_Q, typed); se_changed(); }
        return;
    }
    if (field >= SF_MOVE && field < SF_MOVE + 4) se_pick_open(PK_MOVE, field - SF_MOVE);
    else if (field >= SF_SM && field < SF_SM + 4) se_pick_open(PK_SM, field - SF_SM);
    else if ((field >= SF_IV && field < SF_EV + 6) && se_edit_member()) {
        const int iv = field < SF_EV, i = iv ? field - SF_IV : field - SF_EV;
        char h[48];
        snprintf(h, sizeof h, TRF("%s %s (0 to %d)"), iv ? TR("IV") : TR("EV"), TR(SE_STATS[i]), iv ? 31 : se.ev_max);
        if (!se_number(h, iv ? se_edit_member()->ivs[i] : se_edit_member()->evs[i], iv ? 31 : se.ev_max, &n)) return;
        if (!(m = se_change_begin(&partner))) return;
        if (iv) m->ivs[i] = (int16_t)n; else m->evs[i] = (int16_t)n;
        se_change_end(partner);
    }
}
/* ---- Export and Import: the PC launcher's own files (main.js story-editor-export, -import), in SE_SHARE */
static void se_export(void)
{
    const SeVersion* v = se_v();
    if (!v) return;
    char name[160], file[200], path[360];
    se_export_name(v->name, se.game, name, sizeof name);
    mkdir(SE_SHARE, 0755);
    /* (never over a file that is there: a number goes before the game's ending) */
    const char* end = strchr(name, '.');
    snprintf(file, sizeof file, "%s", name);
    for (int n = 2; snprintf(path, sizeof path, SE_SHARE "/%s", file), file_there(path); n++) snprintf(file, sizeof file, "%.*s-%d%s", (int)(end - name), name, n, end);
    char* text = se_export_text(&se, v, (long long)time(NULL) * 1000);
    const int ok = text && fs_write_atomic(path, text, strlen(text));
    free(text);
    if (!ok) { say("Couldn't export: is the SD card full?"); return; }
    colo_log("launcher: the Story editor: exported \"%s\" to %s\n", v->name, path);
    say("Exported \"%s\" as %s, in orre-launcher/story on the SD card.", v->name, file);
}
static void se_pick_open(int kind, int slot);
static void se_import_open(void)
{
    if (se_store.n >= SE_MAX_VERSIONS) { say("You can keep up to 50 versions. Delete one to import another."); return; }
    free(se_files); se_files = NULL; se_nfiles = 0;
    DIR* d = opendir(SE_SHARE);
    for (struct dirent* e; d && se_nfiles < 200 && (e = readdir(d));) {
        const size_t l = strlen(e->d_name);
        if (l < 6 || l >= sizeof *se_files || e->d_name[0] == '.' || strcasecmp(e->d_name + l - 5, ".json")) continue;
        void* more = realloc(se_files, sizeof *se_files * (size_t)(se_nfiles + 1));
        if (!more) break;
        se_files = more;
        memcpy(se_files[se_nfiles++], e->d_name, l + 1);
    }
    if (d) closedir(d);
    if (!se_nfiles) { say("No story edits to import: put the exported .json files in orre-launcher/story on the SD card."); return; }
    se_edit_t = -1;
    se_pick_open(PK_IMPORT, 0);
}
static void se_import(const char* file)
{
    char path[360], why[240] = "";
    struct stat st;
    snprintf(path, sizeof path, SE_SHARE "/%s", file);
    if (se_store.n >= SE_MAX_VERSIONS) { say("You can keep up to 50 versions. Delete one to import another."); return; }
    if (!stat(path, &st) && st.st_size > 8 << 20) { say("Couldn't import: %s is too big to be a set of story edits.", file); return; }
    size_t n = 0;
    char* text = fs_read_all(path, &n);
    SeVersion* v = text ? se_import_text(&se, &se_store, text, n, why, sizeof why) : NULL;
    free(text);
    if (!v) { say("Couldn't import: %s", why[0] ? why : TR("The file can't be read.")); return; }
    se_store.v[se_store.n] = v;   /* (always a version of its own: nothing here is written over) */
    se_cur = se_store.n++;
    se_dirty = 1;
    se_close_modal();
    colo_log("launcher: the Story editor: imported \"%s\" from %s\n", v->name, path);
    say("Imported \"%s\". Turn on Play with this version to play with it.", v->name);
}

/* the buttons under the shop's many items: a kind checked (0-5, 6 none), or 7 the checked ones added (onShopAction add-bulk) */
static void se_bulk_do(int what)
{
    if (what < 7) {
        if (what == 6) memset(se_bulk, 0, sizeof se_bulk);
        else if (!what) for (int i = 0; i < se_pick_n; i++) se_bulk[se_pick_list[i] >> 3] |= (uint8_t)(1 << (se_pick_list[i] & 7));
        char q[48];
        snprintf(q, sizeof q, "%s", se_pick_query);
        if (what > 0 && what < 6) {   /* (every one of the kind the shop hasn't, shown or not: as the PC) */
            se_pick_query[0] = 0; se_pick_make();
            for (int i = 0; i < se_pick_n; i++) if (se_bulk_kind(se_item(&se, se_pick_list[i])) == what) se_bulk[se_pick_list[i] >> 3] |= (uint8_t)(1 << (se_pick_list[i] & 7));
            snprintf(se_pick_query, sizeof se_pick_query, "%s", q); se_pick_make();
        }
        return;
    }
    SeVersion* v = se_editable();
    if (!v) return;
    se_pick_query[0] = 0; se_pick_make();   /* (in the list's order) */
    const uint16_t* items;
    uint16_t list[SE_MAX_SHOP_ITEMS];
    int n = se_shop_items(&se, v, se_shop_sel, &items), added = 0, picked = 0;
    memcpy(list, items, (size_t)n * sizeof *list);
    for (int i = 0; i < se_pick_n; i++) {
        const int id = se_pick_list[i];
        if (!(se_bulk[id >> 3] >> (id & 7) & 1)) continue;
        picked++;
        if (n < SE_MAX_SHOP_ITEMS) { list[n++] = (uint16_t)id; added++; }
    }
    if (!picked) return;
    se_shop_set(v, se_shop_sel, list, n);
    se_changed();
    se_close_modal();
    if (picked > added) say("Added %d items (shop limit is 100).", added);
}
static void se_picked(int id)
{
    if (se_pick_kind == PK_IMPORT) { se_import(se_files[id]); return; }
    if (se_pick_kind == PK_BULK) { se_bulk[id >> 3] ^= (uint8_t)(1 << (id & 7)); return; }   /* (checked, or not; the list stays) */
    if (se_pick_kind == PK_CHEST || se_pick_kind == PK_TM || se_pick_kind == PK_VISITOR) {   /* the field's */
        SeVersion* v = se_editable();
        if (!v) return;
        if (se_pick_kind == PK_CHEST) { int item, count; se_chest_get(&se, v, se_fsel[0], &item, &count); se_chest_set(&se, v, se_fsel[0], id, count); }
        else if (se_pick_kind == PK_TM) se_tm_set(&se, v, se_fsel[1], id);
        else if (!se_spot_add(&se, v, se_fsel[2], id)) { say("That Pokémon is already on the visitor list."); return; }
        se_changed();
        se_close_modal();
        return;
    }
    if (se_pick_kind == PK_SHOP) {
        SeVersion* v = se_editable();
        if (!v) return;
        const uint16_t* items;
        uint16_t list[SE_MAX_SHOP_ITEMS + 1];
        int n = se_shop_items(&se, v, se_shop_sel, &items);
        for (int k = 0; k < n; k++) if (items[k] == id) { say("The shop already sells that."); return; }
        if (n >= SE_MAX_SHOP_ITEMS) { say("A shop sells 100 items at most."); return; }
        memcpy(list, items, (size_t)n * sizeof *list);
        list[n++] = (uint16_t)id;
        se_shop_set(v, se_shop_sel, list, n);
        se_changed();
        se_close_modal();
        return;
    }
    int partner;
    SeMember* m = se_change_begin(&partner);
    if (!m) return;
    if (se_pick_kind == PK_SPECIES) {
        m->species = (int16_t)id;
        const SeSpecies* sp = se_species(&se, id);
        if (m->ability == 1 && !(sp && sp->abil[1][0])) m->ability = 0;   /* (an ability slot the new Pokémon hasn't is its first) */
    } else if (se_pick_kind == PK_MOVE) m->moves[se_pick_slot] = (int16_t)id;
    else if (se_pick_kind == PK_SM) m->sm[se_pick_slot] = (int16_t)id;
    else if (se_pick_kind == PK_ITEM) m->item = (int16_t)id;
    se_change_end(partner);
    se_close_modal();
}
static void se_shop_move(int from, int to)
{
    SeVersion* v = se_editable();
    if (!v) return;
    const uint16_t* items;
    uint16_t list[SE_MAX_SHOP_ITEMS];
    const int n = se_shop_items(&se, v, se_shop_sel, &items);
    if (from < 0 || from >= n) return;
    memcpy(list, items, (size_t)n * sizeof *list);
    if (to < 0) { memmove(list + from, list + from + 1, (size_t)(n - from - 1) * sizeof *list); se_shop_set(v, se_shop_sel, list, n - 1); }
    else if (to < n) { const uint16_t t = list[from]; list[from] = list[to]; list[to] = t; se_shop_set(v, se_shop_sel, list, n); se_shoprow = to; }
    se_changed();
}
static void se_price_step(int row, int dir)
{
    SeVersion* v = se_editable();
    if (!v) return;
    const uint16_t* items;
    const int n = se_shop_items(&se, v, se_shop_sel, &items);
    if (row < 0 || row >= n) return;
    const int coupons = se.shops[se_shop_sel].kind >= 2 && se.shops[se_shop_sel].kind <= 4;
    int price, cp;
    se_item_price(&se, v, items[row], &price, &cp);
    int* value = coupons ? &cp : &price;
    *value += dir * 10;
    if (*value < 0) *value = 0;
    if (*value > 65535) *value = 65535;
    se_set_price(&se, v, items[row], price, cp);
    se_changed();
}

static void se_activate(int kind, int arg, int dir)
{
    if (se_state != 1) return;
    SeVersion* v = se_v();
    switch (kind) {
    case I_SE_VERSION: {
        const int n = se_store.n + 1;   /* (and the disc as it is) */
        se_cur = ((se_cur + 1 + dir) % n + n) % n - 1;
        break;
    }
    case I_SE_VBUTTON: {
        char name[SE_NAME], typed[SE_NAME];
        if (arg == 0 || arg == 1) {
            if (se_store.n >= SE_MAX_VERSIONS) { say("50 versions is the most: delete one first."); break; }
            if (arg == 1 && !v) break;
            if (arg == 1) { char b[SE_NAME + 16], cut[SE_NAME]; se_name_cut(v->name, 35, cut, sizeof cut); snprintf(b, sizeof b, TRF("%s copy"), cut); se_unique_name(&se_store, b, name, sizeof name); }
            else se_unique_name(&se_store, "My edits", name, sizeof name);
            SeVersion* nv = arg == 1 ? se_version_copy(&se, v, name) : se_version_new(&se, name);
            if (!nv) break;
            se_store.v[se_store.n] = nv;
            se_cur = se_store.n++;
            se_changed();
            say("\"%s\" made.", name);
        } else if (arg == 2 && v) {
            if (keyboard("Version name", NULL, "Its name", v->name, SE_NAME_UNITS, typed, sizeof typed)) { se_name_cut(typed, SE_NAME_UNITS, v->name, sizeof v->name); se_changed(); }
        } else if (arg == 3 && v) { asking = "Delete this version of the story? It can't be brought back."; asking_kind = I_SE_VBUTTON; }
        else if (arg == 4) se_import_open();
        else if (arg == 5) se_export();
        break;
    }
    case I_SE_PLAY:
        if (!v) break;
        if (!strcmp(se_store.active, v->id)) se_store.active[0] = 0; else snprintf(se_store.active, sizeof se_store.active, "%s", v->id);
        se_changed();
        break;
    case I_SE_VIEW: se_set_view(arg); break;
    case I_SE_SEARCH: se_search(); break;
    case I_SE_NAV: {
        se_nav_make();
        if (arg >= se_nav_n) break;
        int r = se_nav_row[arg];
        if ((se_view == SV_PLACES && se_query[0]) || (se_view == SV_SHADOWS && r < 0 && se_run_shown)) {   /* a search's card, or a run's added Shadow Pokémon's trainer: its room, and it */
            int k;
            const int from = se_view == SV_SHADOWS, t = from ? se_added_at(r, &k) : -1;
            if (from) { r = se_card_of(t); se_view = SV_PLACES; }
            se_room = se.cards[r].room; se_open_area = se.cards[r].area; se_card_sel = r - se.rooms[se_room].card; se_card_first = 0;
            se_query[0] = 0; se_nav_sel = se_nav_first = 0;
            se_nav_make();
            for (int k = 0; k < se_nav_n; k++) if (se_nav_row[k] == se_room) { se_nav_sel = k; se_nav_first = k > 3 ? k - 3 : 0; }
        } else if (se_view == SV_PLACES && r < 0) {
            const int a = -1 - r;
            if (se_open_area == a) se_open_area = -1;
            else { se_open_area = a; if (se.areas[a].nroom && (se_room < 0 || se.rooms[se_room].area != a)) { se_room = se.areas[a].room; se_card_sel = se_card_first = 0; } }
        } else if (se_view == SV_PLACES) { if (se_room != r) { se_room = r; se_card_sel = se_card_first = 0; } }
        else if (se_view == SV_SHADOWS) se_shadow_sel = r;
        else if (se_view >= SV_CHESTS) { se_fsel[se_view - SV_CHESTS] = r; se_shoprow = 0; }
        else { se_shop_sel = r; se_shoprow = 0; }
        break;
    }
    case I_SE_CARD: se_card_sel = arg; break;
    case I_SE_STAGE: se_stage_sel = arg; se_after = 0; break;
    case I_SE_AFTER: se_after = arg; break;
    case I_SE_UNLINK: {
        const int c = se_card_now();
        if (c < 0) break;
        const SeStage* g = &se.stages[se.cards[c].stage + se_stage_sel];
        if (g->t[1] >= 0) se_unlinked[g->t[0] < g->t[1] ? g->t[0] : g->t[1]] = 1;
        break;
    }
    case I_SE_RESET: {
        const int c = se_card_now();
        if (c < 0 || !(v = se_editable())) break;
        const int t = se_card_trainer(c), p = se.pair[t];
        const int lo = p >= 0 ? (t < p ? t : p) : t;
        se_reset_trainer(&se, v, t, p >= 0 && !se_unlinked[lo] && se_teams_match(&se, v, t, p) ? p : -1);
        se_changed();
        break;
    }
    case I_SE_TILE: case I_SE_ADD: {
        int t, k = arg;
        if (se_view == SV_SHADOWS) { t = se_shadow_sel < 0 ? se_added_at(se_shadow_sel, &k) : se_shadow_holder(se_shadow_sel, &k); if (t < 0) break; }
        else { const int c = se_card_now(); if (c < 0) break; t = se_card_trainer(c); }
        se_edit_t = t; se_edit_k = k;
        if (kind == I_SE_ADD) {
            if (!(v = se_editable())) break;
            const int partner = se_linked_partner(&se, v, t, k, se_unlinked);
            SeMember m;
            se_new_member(&se, v, t, &m);
            se_team_for(&se, v, t)[k] = m;
            se_mirror(&se, v, t, partner, k);
            se_changed();
        }
        se_open_modal(1);
        break;
    }
    case I_SE_FIELD: se_field(arg); break;   /* (A: choose, type or switch it; left and right: se_direction) */
    case I_SE_PICK: if (arg < se_pick_n) se_picked(se_pick_list[arg]); break;
    case I_SE_PSEARCH: se_search(); break;
    case I_SE_SHOPROW:
        se_shoprow = arg;
        if (se_view == SV_SPOTS) {   /* (a Poké Spot's visitor: A takes it out) */
            if ((v = se_editable())) { se_spot_remove(&se, v, se_fsel[2], arg); se_changed(); }
        } else se_open_modal(3);
        break;
    case I_SE_SHOPMENU: {
        const int row = se_shoprow;
        se_close_modal();
        if (arg == 0) {
            const uint16_t* items;
            if (row >= se_shop_items(&se, v, se_shop_sel, &items)) break;
            const int coupons = se.shops[se_shop_sel].kind >= 2 && se.shops[se_shop_sel].kind <= 4;
            int price, cp, n;
            se_item_price(&se, v, items[row], &price, &cp);
            if (!se_number(coupons ? "Price in Poké Coupons" : "Price in Poké Dollars", coupons ? cp : price, 65535, &n) || !(v = se_editable())) break;
            se_set_price(&se, v, items[row], coupons ? price : n, coupons ? n : cp);
            se_changed();
        } else se_shop_move(row, arg == 1 ? row - 1 : arg == 2 ? row + 1 : -1);
        break;
    }
    case I_SE_SHOPADD:
        se_edit_t = -1;
        if (arg) memset(se_bulk, 0, sizeof se_bulk);
        se_pick_open(arg ? PK_BULK : PK_SHOP, 0);
        break;
    case I_SE_BULK: se_bulk_do(arg); break;
    case I_SE_SHOW: se_show_run = arg; se_nav_first = 0; break;
    case I_SE_SHOPRESET:
        if (!(v = se_editable())) break;
        for (int k = 0; k < se.shops[se_shop_sel].n; k++) { int p, c; se_item_price(&se, NULL, se.shops[se_shop_sel].items[k], &p, &c); se_set_price(&se, v, se.shops[se_shop_sel].items[k], p, c); }
        v->has_shop[se_shop_sel] = 0;
        se_changed();
        break;
    }
}
/* the focus moved onto a list's row: the row is the one chosen (as the Pokédex's) */
static void se_focus_moved(int kind, int arg)
{
    if (se_state != 1) return;
    if (kind == I_SE_NAV && arg < se_nav_n) {
        se_nav_sel = arg;
        const int r = se_nav_row[arg];
        if (se_view == SV_PLACES && !se_query[0] && r >= 0 && r != se_room) { se_room = r; se_card_sel = se_card_first = 0; }
        else if (se_view == SV_SHADOWS) se_shadow_sel = r;
        else if (se_view == SV_SHOPS && r != se_shop_sel) { se_shop_sel = r; se_shoprow = 0; }
        else if (se_view >= SV_CHESTS && r != se_fsel[se_view - SV_CHESTS]) { se_fsel[se_view - SV_CHESTS] = r; se_shoprow = 0; }
    } else if (kind == I_SE_CARD) se_card_sel = arg;
    else if (kind == I_SE_PICK) se_pick_sel = arg;
    else if (kind == I_SE_SHOPROW) se_shoprow = arg;
}
/* the question's yes (Delete) */
static void se_answer(void)
{
    SeVersion* v = se_v();
    if (!v) return;
    if (!strcmp(se_store.active, v->id)) se_store.active[0] = 0;
    se_version_free(v);
    memmove(&se_store.v[se_cur], &se_store.v[se_cur + 1], (size_t)(se_store.n - se_cur - 1) * sizeof se_store.v[0]);
    se_store.n--;
    se_cur = se_store.n ? 0 : -1;
    se_dirty = 1;
    se_flush();
    say("Deleted.");
}
/* left or right on an item of the page: 1 when it changed something there */
static int se_direction(int dir)
{
    if (focused_kind == I_SE_VERSION) {
        /* past the last version (or the disc's, the first) the focus moves on: to New, Copy, ... */
        if ((dir > 0 && se_cur == se_store.n - 1) || (dir < 0 && se_cur == -1)) return 0;
        se_activate(I_SE_VERSION, 0, dir);
        return 1;
    }
    if (focused_kind == I_SE_FIELD) return se_adjust(focused_arg, dir);
    if (se_modal == 2 && se_pick_kind == PK_BULK && focused_kind == I_SE_PICK) {   /* a long list's way down to its buttons */
        const int to = dir > 0 && se_bulk_count() ? 7 : 0;
        for (int j = 0, k = 0; j < nitems; j++) if (focusable(&items[j])) { if (items[j].kind == I_SE_BULK && items[j].arg == to) focus[page] = k; k++; }
        return 1;
    }
    if (focused_kind == I_SE_SHOPROW) { if (se_view == SV_SHOPS) se_price_step(focused_arg, dir); return 1; }
    return 0;
}
/* the page left (L / R, B): its dialogs closed, the versions kept */
static void se_leave(void) { se_modal = 0; se_shown = 0; se_flush(); }
/* B: a dialog closes, then the page */
static int se_back(void)
{
    if (!se_modal) return 0;
    se_close_modal();
    return 1;
}
