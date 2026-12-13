/* The Story editor page (Switch only): the PC launcher's Story editor (src/story-editor-page.js) with the Joy-Con. One
 * translation unit with launcher.c, included after its widgets (ui.h) and keyboard(). The data, versions and compiling
 * are storyedit.c's: every trainer of the story, place by place, the Shadow Pokémon and the shops, read from
 * story/data.txt (switch-port/sd-extras.js makes it from the disc on a PC); the versions in story/versions.txt; the one
 * played compiled at each Play into story-edits.txt (story_for_play), as the PC launcher does before a play.
 *
 * Left out from the PC's page: the trainers' portraits, Export and Import of files (a PC's versions come over through
 * sd-extras.js's story/import.txt), "Your run" (the save's randomized teams), competitive movesets, and the abilities as
 * later battle rules name them (the disc's names, and "Hidden ability"). */

enum { SV_PLACES, SV_SHADOWS, SV_SHOPS };
/* the member editor's fields (I_SE_FIELD's arg) */
enum { SF_SPECIES, SF_LEVEL, SF_ITEM, SF_ABILITY, SF_NATURE, SF_GENDER, SF_SHADOW, SF_IVRANDOM, SF_MOVE, SF_SM = SF_MOVE + 4,
       SF_IV = SF_SM + 4, SF_EV = SF_IV + 6, SF_LEARN = SF_EV + 6, SF_UNDO, SF_REMOVE, SF_DONE };
/* what the picker chooses */
enum { PK_SPECIES, PK_MOVE, PK_SM, PK_ITEM, PK_SHOP };

static SeData se;
static int se_state;                 /* 0 not read, 1 ready, -1 couldn't be (se_why) */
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
static int se_modal;                 /* 1 the member editor, 2 the picker (over the editor or a shop), 3 a shop item's menu */
static int se_focus_back[4];
static int se_edit_t = -1, se_edit_k;
static int se_pick_kind, se_pick_slot, se_pick_sel, se_pick_first, se_pick_rows = 1, se_pick_n, se_pick_from;
static int* se_pick_list;
static char se_pick_query[48];
static int se_shoprow;               /* the shop item the menu is for */
static int se_dirty;
static u64 se_dirty_at;
static SeAvail se_av;
static int se_av_key = -1;

static const char* const SE_NATURES[25] = {"Hardy", "Lonely", "Brave", "Adamant", "Naughty", "Bold", "Docile", "Relaxed", "Impish", "Lax", "Timid", "Hasty",
    "Serious", "Jolly", "Naive", "Modest", "Mild", "Quiet", "Bashful", "Rash", "Calm", "Gentle", "Sassy", "Careful", "Quirky"};
static const char* const SE_GENDERS[3] = {"Male", "Female", "Genderless"};
static const char* const SE_STATS[6] = {"HP", "Atk", "Def", "SpA", "SpD", "Spe"};
static const char* const SE_PRICE_NOTE = "A price is the item's own: change it here and it costs that in every shop that sells it, and selling it pays half. An item at 0 is free.";

static const char* se_path(const char* file) { static char p[4][320]; static int i; i = (i + 1) & 3; snprintf(p[i], sizeof p[i], "%s/story/%s", DIR_, file); return p[i]; }
static SeVersion* se_v(void) { return se_cur >= 0 && se_cur < se_store.n ? se_store.v[se_cur] : NULL; }
static const char* se_species_name(int id) { const SeSpecies* s = se_species(&se, id); return s ? s->name : "?"; }
static const char* se_move_name(int id) { const SeMove* m = se_move(&se, id); return id ? m ? m->name : "?" : "—"; }
static const char* se_item_name(int id) { const SeItem* i = se_item(&se, id); return id ? i ? i->name : "?" : "No item"; }

/* text cut to w, with ... */
static const char* se_fit(int fi, const char* s, float w)
{
    static char out[4][200];
    static int i;
    i = (i + 1) & 3;
    snprintf(out[i], sizeof out[i], "%s", s);
    if (text_width(fi, out[i]) <= w) return out[i];
    for (size_t l = strlen(out[i]); l > 0;) {
        l--;
        while (l > 0 && ((unsigned char)s[l] & 0xc0) == 0x80) l--;   /* (whole UTF-8 letters) */
        snprintf(out[i], sizeof out[i], "%.*s...", (int)l, s);
        if (text_width(fi, out[i]) <= w) break;
    }
    return out[i];
}

/* ---------------------------------------------------------------- loading and keeping */
static void se_flush(void)
{
    if (se_state != 1 || !se_dirty) return;
    mkdir(se_path(""), 0755);
    if (!se_store_save(&se, &se_store, se_path("versions.txt"))) say("The Story editor's versions couldn't be saved: is the SD card full?");
    se_dirty = 0;
}
static void se_close_modal(void);
static void story_close(void)   /* (another game shown, or the launcher's end) */
{
    se_flush();
    se_modal = 0;
    se_store_free(&se_store);
    se_free(&se);
    se_avail_free(&se_av);
    se_av_key = -1;
    free(se_unlinked); se_unlinked = NULL;
    free(se_pick_list); se_pick_list = NULL;
    se_state = 0; se_game[0] = 0; se_cur = -1;
}
static int se_ready(void)
{
    if (se_state && !strcmp(se_game, gm->id)) return se_state == 1;
    story_close();
    snprintf(se_game, sizeof se_game, "%s", gm->id);
    se_state = -1;
    const u64 t0 = armGetSystemTick();
    if (!se_load(&se, se_path("data.txt"), se_why, sizeof se_why)) { colo_log("launcher: the Story editor: %s\n", se_why); return 0; }
    if (strcmp(se.game, gm->id)) {
        snprintf(se_why, sizeof se_why, "The Story editor's data on the SD card is %s's, not this game's: make it again with switch-port/sd-extras.js.", se.game);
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
        if (added) say("%d Story editor version%s from the PC added.", added, added == 1 ? "" : "s");
    }
    se_state = 1;
    se_cur = -1;
    for (int i = 0; i < se_store.n; i++) if (!strcmp(se_store.v[i]->id, se_store.active)) se_cur = i;
    if (se_cur < 0 && se_store.n) se_cur = 0;
    se_room = se.nrooms ? 0 : -1;
    se_open_area = se.nareas ? 0 : -1;
    colo_log("launcher: the Story editor: %d trainers, %d Shadow Pokémon, %d shops, %d versions, read in %llu ms\n", se.ntrainers, se.nshadows, se.nshops,
             se_store.n, (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
    return 1;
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
    const int key = rules * 8 + g4 + g6 * 2 + g7 * 4;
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
static int se_card_matches(int c)
{
    const SeCard* card = &se.cards[c];
    if (se_match(card->name, se_query) || se_match(card->cls, se_query) || se_match(se.rooms[card->room].name, se_query) || se_match(se.areas[card->area].name, se_query)) return 1;
    for (int g = card->stage; g < card->stage + card->nstage; g++)
        for (int k = 0; k < SE_TEAM; k++) { const SeMember* m = se_member_of(&se, se_v(), se.stages[g].t[0], k); if (m && se_match(se_species_name(m->species), se_query)) return 1; }
    return 0;
}
static int se_shadow_holder(int id, int* k)   /* the first trainer met with it */
{
    for (int g = 0; g < se.nstages; g++) for (int j = 0; j < SE_TEAM; j++) { const SeMember* m = &se.trainers[se.stages[g].t[0]].team[j]; if (m->species && m->shadow == id) { *k = j; return se.stages[g].t[0]; } }
    for (int t = 0; t < se.ntrainers; t++) for (int j = 0; j < SE_TEAM; j++) { const SeMember* m = &se.trainers[t].team[j]; if (m->species && m->shadow == id) { *k = j; return t; } }
    return -1;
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
            const SeMember* m = se_v() && se_v()->has_shadow[se.shadows[i].id] ? &se_v()->shadows[se.shadows[i].id] : &se.shadows[i].member;
            if (se_match(se_species_name(m->species), se_query)) se_nav_row[se_nav_n++] = se.shadows[i].id;
        }
    } else {
        for (int s = 0; s < se.nshops && se_nav_n < max; s++) if (!se.shops[s].locked && se_match(se.shops[s].name, se_query)) se_nav_row[se_nav_n++] = s;
    }
    if (se_nav_sel >= se_nav_n) se_nav_sel = se_nav_n ? se_nav_n - 1 : 0;
}
static int se_room_edited(int r)
{
    for (int c = se.rooms[r].card; c < se.rooms[r].card + se.rooms[r].ncard; c++)
        for (int g = se.cards[c].stage; g < se.cards[c].stage + se.cards[c].nstage; g++)
            for (int j = 0; j < 2; j++) if (se.stages[g].t[j] >= 0 && se_trainer_edited(&se, se_v(), se.stages[g].t[j])) return 1;
    return 0;
}
static int se_card_edited(int c)
{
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
    return se_after && g->t[1] >= 0 ? g->t[1] : g->t[0];
}

/* ---------------------------------------------------------------- drawing */
static void se_sprite(int species, float x, float y, float s)
{
    const SeSpecies* sp = se_species(&se, species);
    SDL_Texture* t = sp && !sp->gen ? dx_sprite(sp->national) : NULL;
    if (t) { SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){x, y, s, s}); return; }
    fill_round(x + 2, y + 2, s - 4, s - 4, (s - 4) / 2, C->group_line, 255);
    char two[8] = "";
    const char* n = sp ? sp->name : "?";
    snprintf(two, sizeof two, "%.2s", n);
    text(F_SMALL, x + s / 2, y + s / 2 - 10, C->label, 255, CENTER, two);
}
static void se_badge(float x, float y, const char* label, unsigned bg, unsigned fg)   /* at its left edge; gives its width */
{
    const float w = text_width(F_TINY, label) + 18;
    fill_round(x, y, w, 22, 11, bg, 255);
    text(F_TINY, x + w / 2, y + 3, fg, 255, CENTER, label);
}
#define SE_SHADOW_C 0x7a4fb5

static void se_tile(int t, int k, float x, float y, float w, float h)
{
    const SeMember* m = se_member_of(&se, se_v(), t, k);
    const SeMember* o = se_original_of(&se, t, k);
    const int on = is_focused(I_SE_TILE, k);
    SeMember e; memset(&e, 0, sizeof e);
    const int edited = !se_same(o && o->species ? o : &e, m ? m : &e);
    const int shadow = (m && m->shadow && se.trainers[t].team[k].species) || (m && m->add_shadow);
    fill_round(x, y, w, h, 10, shadow ? SE_SHADOW_C : edited ? ld->pal->play : C->group_line, 255);
    fill_round(x + 1.5f, y + 1.5f, w - 3, h - 3, 9, on ? C->nav : C->group, 255);
    item(I_SE_TILE, k, x, y, w, h, 0);
    if (on) focus_ring(x, y, w, h);
    se_sprite(m->species, x + 10, y + 10, 48);
    const int off = !se_species_on(m->species);
    char line[160];
    snprintf(line, sizeof line, "%s", se_species_name(m->species));
    text(F_BODY, x + 66, y + 8, off ? C->muted : C->text, 255, LEFT, se_fit(F_BODY, line, w - 150));
    snprintf(line, sizeof line, "Lv %d", m->level);
    text(F_SMALL, x + w - 12, y + 10, C->label, 255, RIGHT, line);
    int l = 0;
    line[0] = 0;
    for (int i = 0; i < 4; i++) if (m->moves[i]) l += snprintf(line + l, sizeof line - l, "%s%s", l ? " · " : "", se_move_name(m->moves[i]));
    text(F_TINY, x + 66, y + 34, C->label, 255, LEFT, se_fit(F_TINY, l ? line : "No moves", w - 78));
    if (edited && o && o->species) snprintf(line, sizeof line, "was %s Lv %d", se_species_name(o->species), o->level);
    else snprintf(line, sizeof line, "%s", edited ? "added" : m->item ? se_item_name(m->item) : "");
    if (off) snprintf(line, sizeof line, "its generation is off: the disc's plays");
    text(F_TINY, x + 66, y + 54, edited || off ? ld->pal->play : C->muted, 255, LEFT, se_fit(F_TINY, line, w - 150));
    if (shadow) se_badge(x + w - 74, y + h - 30, "Shadow", SE_SHADOW_C, 0xffffff);
}

static void se_version_bar(float x, float y, float w)
{
    SeVersion* v = se_v();
    const float vw = 340;
    const int on = is_focused(I_SE_VERSION, 0);
    fill_round(x, y, vw, 44, 9, C->group_line, 255);
    fill_round(x + 1.5f, y + 1.5f, vw - 3, 41, 8, on ? C->nav : C->group, 255);
    char name[80];
    snprintf(name, sizeof name, "%s%s", v ? v->name : "The disc as it is", v && !strcmp(v->id, se_store.active) ? "  ▸ played" : "");
    text(F_BODY, x + vw / 2, y + 10, C->label, 255, CENTER, se_fit(F_BODY, name, vw - 70));
    text(F_BODY, x + 16, y + 10, on ? C->tab_active : C->muted, 255, LEFT, "←");
    text(F_BODY, x + vw - 16, y + 10, on ? C->tab_active : C->muted, 255, RIGHT, "→");
    item(I_SE_VERSION, 0, x, y, vw, 44, 0);
    if (on) focus_ring(x, y, vw, 44);
    float bx = x + vw + 12;
    static const char* const B[4] = {"New", "Copy", "Rename", "Delete"};
    for (int i = 0; i < 4; i++) {
        const float bw = text_width(F_BODY, B[i]) + 36;
        button(I_SE_VBUTTON, i, bx, y, bw, 44, B[i], i == 0 || v != NULL);
        bx += bw + 8;
    }
    (void)w;
    if (v) check(I_SE_PLAY, 0, bx + 12, y + 9, "Play with this version", !strcmp(v->id, se_store.active));
}

static void se_status(float x, float y, float w)
{
    SeVersion* v = se_v();
    char s[400];
    if (!v) snprintf(s, sizeof s, "Change any trainer's Pokémon or any shop to start a version of your own. The game plays as the disc has it until then.");
    else {
        const SeSummary m = se_summarize(&se, v);
        const SeVersion* a = se_store_active(&se_store);
        snprintf(s, sizeof s, "%d trainer%s, %d Shadow Pokémon, %d shop%s%s changed. %s", m.trainers, m.trainers == 1 ? "" : "s", m.shadows, m.shops, m.shops == 1 ? "" : "s",
                 m.prices ? ", prices" : "", a == v ? "You play with this version, except in online co-op, which plays the disc as it is."
                 : a ? "You play with another version." : "You play without edits: turn on Play with this version to use it.");
    }
    text(F_SMALL, x, y, C->muted, 255, LEFT, se_fit(F_SMALL, s, w));
}

static void se_list_scroll(int kind, int* first, int sel, int rows, int n)
{
    if (focused_kind != kind) return;
    const int f = list_first(*first, sel, rows, n, 1);
    focus[page] -= f - *first;
    *first = f;
}

static void se_draw_nav(float x, float y, float w, float h)
{
    group_box(x, y, w, h);
    se_nav_make();
    const float rh = 44;
    const int rows = (int)((h - 8) / rh);
    se_nav_rows = rows;
    se_list_scroll(I_SE_NAV, &se_nav_first, se_nav_sel, rows, se_nav_n);
    if (!se_nav_n) text(F_BODY, x + 20, y + 20, C->muted, 255, LEFT, se_query[0] ? "Nothing matches." : "Nothing here.");
    char s[160];
    for (int i = se_nav_first; i < se_nav_n && i < se_nav_first + rows; i++) {
        const int r = se_nav_row[i];
        int chosen = 0;
        if (se_view == SV_PLACES && !se_query[0]) chosen = r >= 0 && r == se_room;
        else if (se_view == SV_SHADOWS) chosen = r == se_shadow_sel;
        else if (se_view == SV_SHOPS) chosen = r == se_shop_sel;
        const float ry = list_row(I_SE_NAV, i, x, y, w, rh, i, se_nav_first, chosen, 0);
        if (se_view == SV_PLACES && se_query[0]) {
            const SeCard* c = &se.cards[r];
            text(F_BODY, x + 18, ry + 2, C->text, 255, LEFT, se_fit(F_BODY, c->name, w - 40));
            snprintf(s, sizeof s, "%s › %s", se.areas[c->area].name, se.rooms[c->room].name);
            text(F_TINY, x + 18, ry + 24, C->muted, 255, LEFT, se_fit(F_TINY, s, w - 40));
        } else if (se_view == SV_PLACES && r < 0) {
            const SeArea* a = &se.areas[-1 - r];
            int count = 0, edited = 0;
            for (int q = a->room; q < a->room + a->nroom; q++) { count += se.rooms[q].ncard; edited |= se_room_edited(q); }
            snprintf(s, sizeof s, "%s %s", -1 - r == se_open_area ? "▾" : "▸", a->name);
            text(F_BODY, x + 14, ry + 11, C->text, 255, LEFT, se_fit(F_BODY, s, w - 80));
            snprintf(s, sizeof s, "%d", count);
            text(F_TINY, x + w - 18, ry + 14, C->muted, 255, RIGHT, s);
            if (edited) se_dot(x + w - 50, ry + 18);
        } else if (se_view == SV_PLACES) {
            text(F_SMALL, x + 38, ry + 12, chosen ? C->tab_active : C->label, 255, LEFT, se_fit(F_SMALL, se.rooms[r].name, w - 100));
            snprintf(s, sizeof s, "%d", se.rooms[r].ncard);
            text(F_TINY, x + w - 18, ry + 14, C->muted, 255, RIGHT, s);
            if (se_room_edited(r)) se_dot(x + w - 50, ry + 18);
        } else if (se_view == SV_SHADOWS) {
            const SeMember* m = se_v() && se_v()->has_shadow[r] ? &se_v()->shadows[r] : &se_shadow(&se, r)->member;
            se_sprite(m->species, x + 10, ry + 2, 40);
            snprintf(s, sizeof s, "%s  Lv %d", se_species_name(m->species), m->level);
            text(F_BODY, x + 58, ry + 2, C->text, 255, LEFT, se_fit(F_BODY, s, w - 90));
            int k = 0;
            const int t = se_shadow_holder(r, &k);
            snprintf(s, sizeof s, "#%d · %s", r, t >= 0 ? se.trainers[t].name : "Not in a battle");
            text(F_TINY, x + 58, ry + 24, C->muted, 255, LEFT, se_fit(F_TINY, s, w - 90));
            if (se_shadow_edited(&se, se_v(), r)) se_dot(x + w - 26, ry + 18);
        } else {
            const SeShop* sh = &se.shops[r];
            const uint16_t* items;
            const int n = se_shop_items(&se, se_v(), r, &items);
            text(F_BODY, x + 18, ry + 2, C->text, 255, LEFT, se_fit(F_BODY, sh->name, w - 50));
            snprintf(s, sizeof s, "%d item%s", n, n == 1 ? "" : "s");
            text(F_TINY, x + 18, ry + 24, C->muted, 255, LEFT, s);
            if (se_shop_edited(&se, se_v(), r)) se_dot(x + w - 26, ry + 18);
        }
    }
}

static void se_draw_cards(float x, float y, float w, float h)
{
    if (se_room < 0) return;
    const SeRoom* r = &se.rooms[se_room];
    const SeArea* a = &se.areas[r->area];
    group_title(x, y, se_fit(F_TINY, a->name, w));
    text(F_LABEL, x, y + 18, C->text, 255, LEFT, se_fit(F_LABEL, !strcmp(r->name, "Trainers") ? "Trainers" : r->name, w));
    y += 54; h -= 54;
    group_box(x, y, w, h);
    const float rh = 50;
    const int rows = (int)((h - 8) / rh);
    se_card_rows = rows;
    se_list_scroll(I_SE_CARD, &se_card_first, se_card_sel, rows, r->ncard);
    char s[160];
    for (int i = se_card_first; i < r->ncard && i < se_card_first + rows; i++) {
        const SeCard* c = &se.cards[r->card + i];
        const float ry = list_row(I_SE_CARD, i, x, y, w, rh, i, se_card_first, i == se_card_sel, 0);
        text(F_BODY, x + 18, ry + 3, C->text, 255, LEFT, se_fit(F_BODY, c->name, w - 50));
        snprintf(s, sizeof s, "%s%s", c->cls, c->nstage > 1 ? " · battled more than once" : "");
        text(F_TINY, x + 18, ry + 26, C->muted, 255, LEFT, se_fit(F_TINY, s, w - 50));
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
    char s[400];
    text(F_LABEL, x, y, C->text, 255, LEFT, se_fit(F_LABEL, card->name, w - 130));
    snprintf(s, sizeof s, "%s%s%s", card->cls, g->with[0] ? " · with " : "", g->with);
    text(F_SMALL, x, y + 28, C->muted, 255, LEFT, se_fit(F_SMALL, s, w - 130));
    if (se_trainer_edited(&se, se_v(), t)) button(I_SE_RESET, 0, x + w - 110, y, 110, 40, "Reset", 1);
    y += 58;
    if (card->nstage > 1) {
        text(F_TINY, x, y + 9, C->muted, 255, LEFT, "Battle");
        float bx = x + 60;
        for (int i = 0; i < card->nstage && i < 6; i++) {
            int lo = 101, hi = 0;
            for (int k = 0; k < SE_TEAM; k++) { const SeMember* m = se_member_of(&se, se_v(), se.stages[card->stage + i].t[0], k); if (m) { lo = m->level < lo ? m->level : lo; hi = m->level > hi ? m->level : hi; } }
            if (hi) snprintf(s, sizeof s, "%d%s  Lv %d%s", i + 1, i == 0 ? "st" : i == 1 ? "nd" : i == 2 ? "rd" : "th", lo, lo == hi ? "" : "+");
            else snprintf(s, sizeof s, "%d", i + 1);
            const float bw = text_width(F_TINY, s) + 26;
            tab(I_SE_STAGE, i, bx, y, bw, 32, 9, F_TINY, 7, s, i == se_stage_sel);
            bx += bw + 6;
        }
        y += 42;
    }
    if (g->t[1] >= 0) {
        int sk = -1;
        for (int k = 0; k < SE_TEAM; k++) if (se.trainers[g->t[0]].team[k].species && se.trainers[g->t[0]].team[k].shadow) { sk = k; break; }
        const SeMember* sm = sk >= 0 ? se_member_of(&se, se_v(), g->t[0], sk) : NULL;
        snprintf(s, sizeof s, "Shadow %s", sm ? se_species_name(sm->species) : "");
        text(F_TINY, x, y + 9, C->muted, 255, LEFT, se_fit(F_TINY, s, 120));
        tab(I_SE_AFTER, 0, x + 130, y, 150, 32, 9, F_TINY, 7, "Not snagged yet", !se_after);
        tab(I_SE_AFTER, 1, x + 286, y, 150, 32, 9, F_TINY, 7, "Already snagged", se_after);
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
    if (se.trainers[t].shared[0]) {
        snprintf(s, sizeof s, "%s also battle%s with this same team on the disc, so a change here shows in their battles too.", se.trainers[t].shared, strchr(se.trainers[t].shared, ',') || strstr(se.trainers[t].shared, " and ") ? "" : "s");
        y += text_wrap(F_TINY, x, y, w, C->muted, 255, s, 1) + 8;
    }
    /* the six places, two a row */
    const float tw = (w - 12) / 2, tile_h = 82;
    (void)h;
    int first_empty = -1;
    for (int k = 0; k < SE_TEAM; k++) {
        const float tx = x + (k % 2) * (tw + 12), ty = y + (k / 2) * (tile_h + 10);
        if (se_member_of(&se, se_v(), t, k)) se_tile(t, k, tx, ty, tw, tile_h);
        else if (first_empty < 0) {
            first_empty = k;
            fill_round(tx, ty, tw, tile_h, 10, C->group_line, 255);
            fill_round(tx + 1.5f, ty + 1.5f, tw - 3, tile_h - 3, 9, is_focused(I_SE_ADD, k) ? C->nav : C->sheet, 255);
            text(F_BODY, tx + tw / 2, ty + tile_h / 2 - 12, C->tab_active, 255, CENTER, "+ Add a Pokémon");
            item(I_SE_ADD, k, tx, ty, tw, tile_h, 0);
            if (is_focused(I_SE_ADD, k)) focus_ring(tx, ty, tw, tile_h);
        }
    }
}

static void se_draw_shadow(float x, float y, float w)
{
    const SeShadow* sh = se_shadow(&se, se_shadow_sel);
    if (!sh) { text(F_BODY, x, y + 10, C->muted, 255, LEFT, "Choose a Shadow Pokémon to change it."); return; }
    int k = 0;
    const int t = se_shadow_holder(sh->id, &k);
    const SeMember* m = se_v() && se_v()->has_shadow[sh->id] ? &se_v()->shadows[sh->id] : &sh->member;
    char s[600];
    snprintf(s, sizeof s, "Shadow Pokémon #%d", sh->id);
    group_title(x, y, s);
    snprintf(s, sizeof s, "%s  Lv %d", se_species_name(m->species), m->level);
    text(F_H2, x, y + 20, C->text, 255, LEFT, s);
    y += 66;
    text_wrap(F_SMALL, x, y, w, C->muted, 255, "A Shadow Pokémon is one Pokémon wherever it's met: a change to it shows in every battle it's in, and in the Snag List.", 1);
    y += 48;
    int l = snprintf(s, sizeof s, "Battled by: ");
    int met = 0;
    for (int c = 0; c < se.ncards && l < (int)sizeof s - 80; c++) {
        int has = 0;
        for (int g = se.cards[c].stage; g < se.cards[c].stage + se.cards[c].nstage && !has; g++)
            for (int j = 0; j < SE_TEAM; j++) { const SeMember* q = &se.trainers[se.stages[g].t[0]].team[j]; if (q->species && q->shadow == sh->id) has = 1; }
        if (has) l += snprintf(s + l, sizeof s - l, "%s%s (%s)", met++ ? ", " : "", se.cards[c].name, se.areas[se.cards[c].area].name);
    }
    if (!met) snprintf(s, sizeof s, "Not in a battle.");
    y += text_wrap(F_SMALL, x, y, w, C->label, 255, s, 1) + 14;
    if (sh->fixed && sh->note[0]) y += text_wrap(F_SMALL, x, y, w, ld->pal->play, 255, sh->note, 1) + 14;
    if (t >= 0) se_tile(t, k, x, y, fminf(w, 520), 82);
}

static void se_draw_shop(float x, float y, float w, float h)
{
    if (se_shop_sel < 0 || se_shop_sel >= se.nshops || se.shops[se_shop_sel].locked) { text(F_BODY, x, y + 10, C->muted, 255, LEFT, "Choose a shop to change what it sells and what each item costs."); return; }
    const SeShop* sh = &se.shops[se_shop_sel];
    const int coupons = sh->kind >= 2 && sh->kind <= 4;
    text(F_H2, x, y, C->text, 255, LEFT, se_fit(F_H2, sh->name, w));
    y += 40;
    y += text_wrap(F_TINY, x, y, w, C->muted, 255, SE_PRICE_NOTE, 1) + 10;
    const uint16_t* items;
    const int n = se_shop_items(&se, se_v(), se_shop_sel, &items);
    const float bottom = y + h - 150, rh = 42;
    group_box(x, y, w, bottom - y);
    const int rows = (int)((bottom - y - 8) / rh);
    static int first;
    if (se_shoprow >= n) se_shoprow = n ? n - 1 : 0;
    se_list_scroll(I_SE_SHOPROW, &first, se_shoprow, rows, n);
    char s[160];
    for (int i = first; i < n && i < first + rows; i++) {
        const float ry = list_row(I_SE_SHOPROW, i, x, y, w, rh, i, first, 0, 1);
        const SeItem* it = se_item(&se, items[i]);
        const int off = !se_avail_now()->items[items[i]];
        text(F_BODY, x + 18, ry + 9, off ? C->muted : C->text, 255, LEFT, se_fit(F_BODY, se_item_name(items[i]), w - 260));
        if (off) text(F_TINY, x + 18 + fminf(w - 260, text_width(F_BODY, se_item_name(items[i]))) + 12, ry + 12, C->muted, 255, LEFT, it && it->group[0] ? "not sold with these battle rules" : "");
        int price, cp;
        se_item_price(&se, se_v(), items[i], &price, &cp);
        const int value = coupons ? cp : price;
        if (coupons) snprintf(s, sizeof s, value ? "%d coupons" : "free", value);
        else snprintf(s, sizeof s, value ? "₽%d" : "free", value);
        int edited = 0;
        if (se_v()) for (int k = 0; k < se_v()->nprices; k++) edited |= se_v()->prices[k].item == items[i];
        text(F_BODY, x + w - 70, ry + 9, edited ? ld->pal->play : C->label, 255, RIGHT, s);
        text(F_TINY, x + w - 20, ry + 12, C->muted, 255, RIGHT, "← →");
    }
    if (!n) text(F_BODY, x + 20, y + 20, C->muted, 255, LEFT, "It sells nothing.");
    const float by = bottom + 14;
    button(I_SE_SHOPADD, 0, x, by, 200, 44, "+ Add an item", 1);
    if (se_shop_edited(&se, se_v(), se_shop_sel)) button(I_SE_SHOPRESET, 0, x + 212, by, 160, 44, "Reset shop", 1);
    text(F_TINY, x, by + 56, C->muted, 255, LEFT, "On an item: ← → change its price by 10, A to type it, move it or take it out.");
}

/* ---------------------------------------------------------------- the member editor */
static int se_editing_shadow(void) { return se_edit_t >= 0 && se.trainers[se_edit_t].team[se_edit_k].species && se.trainers[se_edit_t].team[se_edit_k].shadow; }
static const SeMember* se_edit_member(void) { return se_edit_t >= 0 ? se_member_of(&se, se_v(), se_edit_t, se_edit_k) : NULL; }
static int se_can_add_shadow(void) { return !se_editing_shadow() && se.trainers[se_edit_t].story; }

static void se_value(int field, float x, float y, float w, float h, const char* label, const char* value, int arrows)
{
    const int on = is_focused(I_SE_FIELD, field);
    if (label) text(F_SMALL, x, y + (h - 20) / 2, C->label, 255, LEFT, label);
    const float vx = label ? x + w * 0.38f : x, vw = label ? w * 0.62f : w;
    fill_round(vx, y, vw, h, 9, C->group_line, 255);
    fill_round(vx + 1.5f, y + 1.5f, vw - 3, h - 3, 8, on ? C->nav : C->group, 255);
    text(F_SMALL, vx + vw / 2, y + (h - 20) / 2, C->text, 255, CENTER, se_fit(F_SMALL, value, vw - (arrows ? 56 : 20)));
    if (arrows) {
        text(F_SMALL, vx + 12, y + (h - 20) / 2, on ? C->tab_active : C->muted, 255, LEFT, "←");
        text(F_SMALL, vx + vw - 12, y + (h - 20) / 2, on ? C->tab_active : C->muted, 255, RIGHT, "→");
    }
    item(I_SE_FIELD, field, vx, y, vw, h, 0);
    if (on) focus_ring(vx, y, vw, h);
}

static void se_draw_editor(void)
{
    const SeMember* m = se_edit_member();
    if (!m) { se_close_modal(); return; }
    fill(0, 0, 1280, 720, 0x000000, 0x88);
    const float px0 = 70, py0 = 84, pw = 1140, ph = 596;
    fill_round(px0, py0, pw, ph, 18, C->group_line, 255);
    fill_round(px0 + 1, py0 + 1, pw - 2, ph - 2, 17, C->sheet, 255);
    const int shadow = se_editing_shadow(), added = m->add_shadow;
    const SeMember* o = se_original_of(&se, se_edit_t, se_edit_k);
    SeMember e; memset(&e, 0, sizeof e);
    const int edited = !se_same(o && o->species ? o : &e, m);
    char s[400], v[160];
    se_sprite(m->species, px0 + 24, py0 + 18, 64);
    snprintf(s, sizeof s, "%s  Lv %d", se_species_name(m->species), m->level);
    text(F_H2, px0 + 100, py0 + 20, C->text, 255, LEFT, s);
    if (shadow) {
        int battles = 0;
        for (int g = 0; g < se.nstages; g++) for (int j = 0; j < SE_TEAM; j++) { const SeMember* q = &se.trainers[se.stages[g].t[0]].team[j]; battles += q->species && q->shadow == o->shadow; }
        snprintf(s, sizeof s, "Shadow Pokémon #%d · the same %s, and in the Snag List", se.trainers[se_edit_t].team[se_edit_k].shadow, battles > 1 ? "in all its battles" : "wherever it's met");
    } else snprintf(s, sizeof s, "%s · slot %d%s", se.trainers[se_edit_t].name, se_edit_k + 1, added ? " · a Shadow Pokémon you added" : "");
    text(F_SMALL, px0 + 100, py0 + 56, C->muted, 255, LEFT, se_fit(F_SMALL, s, 620));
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
    if (m->ability < 0) snprintf(v, sizeof v, "Random");
    else if (m->ability == 2) snprintf(v, sizeof v, "Hidden ability%s", se_avail_now()->hidden ? "" : " (off)");
    else snprintf(v, sizeof v, "%s", sp && sp->abil[m->ability][0] ? sp->abil[m->ability] : m->ability ? "Ability 2" : "Ability 1");
    se_value(SF_ABILITY, lx, y, lw, rh, "Ability", v, 1); y += rh + gap;
    se_value(SF_NATURE, lx, y, lw, rh, "Nature", m->nature < 0 ? "Random" : SE_NATURES[m->nature % 25], 1); y += rh + gap;
    if (se.xd && m->nature < 0) { text(F_SMALL, lx, y + 12, C->label, 255, LEFT, "Gender"); text(F_SMALL, lx + lw * 0.38f + 14, y + 12, C->muted, 255, LEFT, "rolled with the nature"); }
    else se_value(SF_GENDER, lx, y, lw, rh, "Gender", m->gender < 0 ? "Random" : SE_GENDERS[m->gender % 3], 1);
    y += rh + gap;
    if (se_can_add_shadow()) {
        const int used = se_added_shadows(&se, se_v()), full = !added && used >= se_added_limit(&se);
        snprintf(v, sizeof v, "Shadow Pokémon (%d of %d added)", used, se_added_limit(&se));
        if (full) text(F_SMALL, lx, y + 4, C->muted, 255, LEFT, se_fit(F_SMALL, "All the Shadow Pokémon the game has room for are in this version.", lw));
        else check(I_SE_FIELD, SF_SHADOW, lx, y + 4, v, added);
        y += rh + gap;
    }
    if (se.iv_random) { check(I_SE_FIELD, SF_IVRANDOM, lx, y + 4, "Random IVs", !m->has_ivs); y += rh + gap; }

    /* the right column: its moves */
    const float qx = px0 + pw / 2 + 20, qw = pw / 2 - 50;
    float qy = py0 + 104;
    text(F_SMALL, qx, qy - 26, C->title, 255, LEFT, "MOVES");
    for (int i = 0; i < 4; i++) {
        const int moff = m->moves[i] && !se_avail_now()->moves[(uint16_t)m->moves[i]];
        snprintf(v, sizeof v, "%s%s", se_move_name(m->moves[i]), moff ? " (off)" : "");
        se_value(SF_MOVE + i, qx, qy, qw, rh, NULL, v, 0);
        qy += rh + gap;
    }
    button(I_SE_FIELD, SF_LEARN, qx, qy, 240, 40, "Use level-up moves", 1);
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
    else for (int i = 0; i < 6; i++) { snprintf(v, sizeof v, "%s %d", SE_STATS[i], m->ivs[i]); se_value(SF_IV + i, lx + 80 + i * cw, sy, cw - 8, 40, NULL, v, 0); }
    sy += 50;
    text(F_SMALL, lx, sy + 12, C->label, 255, LEFT, "EVs");
    if (se.xd && m->nature < 0) text(F_SMALL, lx + 80, sy + 12, C->muted, 255, LEFT, "With a random nature, XD rolls its gender, IVs and EVs too.");
    else for (int i = 0; i < 6; i++) { snprintf(v, sizeof v, "%s %d", SE_STATS[i], m->evs[i]); se_value(SF_EV + i, lx + 80 + i * cw, sy, cw - 8, 40, NULL, v, 0); }
    sy += 50;
    /* why something doesn't play as shown */
    s[0] = 0;
    if (!se_species_on(m->species)) snprintf(s, sizeof s, "%s's generation is off under Settings → Later generations, so the disc's Pokémon battles in its place until you turn it on.", se_species_name(m->species));
    else if (m->item && !se_avail_now()->items[(uint16_t)m->item]) snprintf(s, sizeof s, "%s is held in battle only with later battle rules (Settings → Later generations). Until then this Pokémon holds no item; the version keeps it.", se_item_name(m->item));
    else if (m->ability == 2 && !se_avail_now()->hidden) snprintf(s, sizeof s, "It has its hidden ability with Hidden abilities on (battle rules of a later generation). Until then it has its first ability; the version keeps it.");
    else if (added) snprintf(s, sizeof s, "A Shadow Pokémon you add can be snagged like the story's: once it is, this trainer battles with it as an ordinary Pokémon.");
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
    static const char* const G[5] = {"gen4", "gen6", "mega", "z", "gen7"};
    if (!it || !it->group[0]) return 0;
    for (int i = 0; i < 5; i++) if (!strcmp(it->group, G[i])) return i + 1;
    return 6;
}
static int se_pick_cmp_grouped(const void* a, const void* b)
{
    const int x = *(const int*)a, y = *(const int*)b;
    if (se_pick_kind == PK_SPECIES) {
        const SeSpecies* p = se_species(&se, x), *q = se_species(&se, y);
        if ((p ? p->gen : 0) != (q ? q->gen : 0)) return (p ? p->gen : 0) - (q ? q->gen : 0);
        return se_pick_cmp_species(a, b);
    }
    if (se_pick_kind == PK_ITEM || se_pick_kind == PK_SHOP) {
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
    se_pick_list = malloc(sizeof(int) * (size_t)(se.nspecies + se.nmoves + se.nitems + 2));
    se_pick_n = 0;
    if (!se_pick_list) return;
    const SeAvail* a = se_avail_now();
    const SeMember* m = se_edit_member();
    if (se_pick_kind == PK_SPECIES) {
        for (int i = 0; i < se.nspecies; i++) {
            const SeSpecies* sp = &se.species[i];
            if (sp->gen && !a->species[sp->id]) continue;   /* (the later ones the settings give the game now, as the PC lists them) */
            if (se_match(sp->name, se_pick_query)) se_pick_list[se_pick_n++] = sp->id;
        }
    } else if (se_pick_kind == PK_MOVE || se_pick_kind == PK_SM) {
        int any_shadow = 0;
        for (int i = 0; m && i < 4; i++) { const SeMove* mv = se_move(&se, m->moves[i]); any_shadow |= mv && mv->shadow; }
        if (!se_pick_query[0]) se_pick_list[se_pick_n++] = 0;
        for (int i = 0; i < se.nmoves; i++) {
            const SeMove* mv = &se.moves[i];
            if (se_pick_kind == PK_SM ? !mv->shadow : (mv->shadow && !any_shadow)) continue;
            if (se_pick_kind == PK_MOVE && i >= se.ndisc_moves && !a->moves[mv->id]) continue;
            if (se_match(mv->name, se_pick_query)) se_pick_list[se_pick_n++] = mv->id;
        }
    } else {
        if (se_pick_kind == PK_ITEM && !se_pick_query[0]) se_pick_list[se_pick_n++] = 0;
        for (int i = 0; i < se.nitems; i++) if (se_match(se.items[i].name, se_pick_query)) se_pick_list[se_pick_n++] = se.items[i].id;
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
    se_open_modal(2);
    for (int i = 0; i < se_pick_n; i++) if (se_pick_list[i] == now) { se_pick_sel = i; se_pick_first = i > 3 ? i - 3 : 0; focus[page] = 1 + (i - se_pick_first); }
}
static void se_draw_picker(void)
{
    fill(0, 0, 1280, 720, 0x000000, 0x66);
    const float px0 = 240, py0 = 84, pw = 800, ph = 596;
    fill_round(px0, py0, pw, ph, 18, C->group_line, 255);
    fill_round(px0 + 1, py0 + 1, pw - 2, ph - 2, 17, C->sheet, 255);
    static const char* const T[5] = {"Choose a Pokémon", "Choose a move", "Choose a Shadow move", "Choose a held item", "Add an item to the shop"};
    text(F_H2, px0 + 28, py0 + 20, C->text, 255, LEFT, T[se_pick_kind]);
    char q[80];
    snprintf(q, sizeof q, "%s", se_pick_query);
    field(I_SE_PSEARCH, 0, px0 + 28, py0 + 66, pw - 56, 44, q, "Search (A or -)");
    const float lx = px0 + 28, ly = py0 + 124, lw = pw - 56, lh = ph - 124 - 50, rh = 40;
    group_box(lx, ly, lw, lh);
    const int rows = (int)((lh - 8) / rh);
    se_pick_rows = rows;
    se_list_scroll(I_SE_PICK, &se_pick_first, se_pick_sel, rows, se_pick_n);
    const SeAvail* a = se_avail_now();
    char s[160];
    for (int i = se_pick_first; i < se_pick_n && i < se_pick_first + rows; i++) {
        const int id = se_pick_list[i];
        const float ry = list_row(I_SE_PICK, i, lx, ly, lw, rh, i, se_pick_first, 0, 1);
        const char* name = se_pick_kind == PK_SPECIES ? se_species_name(id) : se_pick_kind == PK_MOVE || se_pick_kind == PK_SM ? se_move_name(id) : se_item_name(id);
        if (se_pick_kind == PK_SPECIES) se_sprite(id, lx + 10, ry + 1, 38);
        text(F_BODY, lx + (se_pick_kind == PK_SPECIES ? 58 : 18), ry + 7, C->text, 255, LEFT, se_fit(F_BODY, name, lw - 280));
        s[0] = 0;
        if (se_pick_kind == PK_SPECIES) { const SeSpecies* sp = se_species(&se, id); if (sp && sp->gen) snprintf(s, sizeof s, "%s", sp->gen == 4 ? "Generation 4" : sp->gen == 6 ? "Generations 5 and 6" : "Generation 7"); }
        else if (se_pick_kind == PK_ITEM || se_pick_kind == PK_SHOP) {
            const SeItem* it = se_item(&se, id);
            int l = 0;
            if (it && it->group[0]) l = snprintf(s, sizeof s, "%s%s", !strcmp(it->group, "mega") ? "Mega Stone" : !strcmp(it->group, "z") ? "Z-Crystal" : !strcmp(it->group, "gen4") ? "Generation 4" : !strcmp(it->group, "gen6") ? "Generations 5 and 6" : "Generation 7", a->items[id] ? "" : ", off");
            if (se_pick_kind == PK_SHOP && it) snprintf(s + l, sizeof s - l, "%s₽%d", l ? " · " : "", it->price);
        } else if (id && !a->moves[id]) snprintf(s, sizeof s, "off");
        text(F_TINY, lx + lw - 18, ry + 11, C->muted, 255, RIGHT, s);
    }
    if (!se_pick_n) text(F_BODY, lx + 20, ly + 20, C->muted, 255, LEFT, "Nothing matches.");
    text(F_TINY, px0 + 28, py0 + ph - 38, C->muted, 255, LEFT, se_pick_kind == PK_SPECIES
         ? "A later generation's Pokémon is offered once it's on under Settings → Later generations.   B  Cancel"
         : "A  Choose     -  Search     B  Cancel");
}

static void se_draw_shopmenu(void)
{
    fill(0, 0, 1280, 720, 0x000000, 0x66);
    const float px0 = 400, py0 = 200, pw = 480, ph = 330;
    fill_round(px0, py0, pw, ph, 18, C->group_line, 255);
    fill_round(px0 + 1, py0 + 1, pw - 2, ph - 2, 17, C->sheet, 255);
    const uint16_t* items;
    const int n = se_shop_items(&se, se_v(), se_shop_sel, &items);
    if (se_shoprow >= n) { se_close_modal(); return; }
    text(F_LABEL, px0 + 28, py0 + 22, C->text, 255, LEFT, se_fit(F_LABEL, se_item_name(items[se_shoprow]), pw - 56));
    static const char* const B[4] = {"Type its price", "Move up", "Move down", "Take it out"};
    for (int i = 0; i < 4; i++) button(I_SE_SHOPMENU, i, px0 + 28, py0 + 70 + i * 56, pw - 56, 46, B[i], i == 0 || (i == 1 && se_shoprow > 0) || (i == 2 && se_shoprow < n - 1) || i == 3);
}

static void draw_story(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    const float x = sx + 28, top = sy + 18, bottom = sy + sh - 16;
    if (!se_ready()) {
        text(F_H2, x, top, C->text, 255, LEFT, T_story_title);
        text_wrap(F_BODY, x, top + 56, sw - 64, C->muted, 255, se_why, 1);
        return;
    }
    dx_load();   /* (the disc's sprites) */
    if (se_dirty && armTicksToNs(armGetSystemTick() - se_dirty_at) > 1500000000ull && !se_modal) se_flush();
    text(F_H2, x, top + 4, C->text, 255, LEFT, T_story_title);
    se_version_bar(x + 200, top, sw - 260);
    se_status(x, top + 56, sw - 60);
    /* the left column: the views, the search, the list */
    const float lw = 330, ly = top + 88;
    static const char* const V[3] = {"Places", "Shadow Pokémon", "Shops"};
    const float vw = (lw - 12) / 3;
    for (int i = 0; i < 3; i++) tab(I_SE_VIEW, i, x + i * (vw + 6), ly, vw, 34, 9, F_TINY, 8, se_fit(F_TINY, V[i], vw - 10), se_view == i);
    field(I_SE_SEARCH, 0, x, ly + 44, lw, 40, se_query, se_view == SV_PLACES ? "Search trainers or Pokémon (-)" : se_view == SV_SHADOWS ? "Search Shadow Pokémon (-)" : "Search shops (-)");
    se_draw_nav(x, ly + 94, lw, bottom - ly - 94);
    const float mx = x + lw + 20;
    if (se_view == SV_PLACES) {
        const float cw = 300;
        se_draw_cards(mx, ly, cw, bottom - ly);
        se_draw_card(mx + cw + 20, ly, sx + sw - 28 - (mx + cw + 20), bottom - ly);
    } else if (se_view == SV_SHADOWS) se_draw_shadow(mx, ly, sx + sw - 28 - mx);
    else se_draw_shop(mx, ly, sx + sw - 28 - mx, bottom - ly);
    if (se_modal) {
        nitems = 0;   /* (only the dialog's items take the focus) */
        if (se_modal == 1 || (se_modal == 2 && se_pick_from == 1)) se_draw_editor();
        if (se_modal == 2) { nitems = 0; se_draw_picker(); }
        if (se_modal == 3) se_draw_shopmenu();
    }
}

/* ---------------------------------------------------------------- doing things */
static int se_number(const char* header, int value, int max, int* out)
{
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) { say("The keyboard couldn't open."); return 0; }
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetType(&kbd, SwkbdType_NumPad);
    swkbdConfigSetHeaderText(&kbd, header);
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
    if (view == se_view) return;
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
        return;
    }
    keyboard("Search", NULL, se_view == SV_PLACES ? "A trainer, a place or a Pokémon" : "A name, or part of one", se_query, 30, s, sizeof s);
    snprintf(se_query, sizeof se_query, "%s", s);
    se_nav_sel = se_nav_first = 0;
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
    case SF_SHADOW:
        if (!(m = se_change_begin(&partner))) return;
        if (!m->add_shadow && se_added_shadows(&se, se_v()) < se_added_limit(&se)) {
            m->add_shadow = 1;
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
    if (field >= SF_MOVE && field < SF_MOVE + 4) se_pick_open(PK_MOVE, field - SF_MOVE);
    else if (field >= SF_SM && field < SF_SM + 4) se_pick_open(PK_SM, field - SF_SM);
    else if ((field >= SF_IV && field < SF_EV + 6) && se_edit_member()) {
        const int iv = field < SF_EV, i = iv ? field - SF_IV : field - SF_EV;
        char h[48];
        snprintf(h, sizeof h, "%s %s (0 to %d)", iv ? "IV" : "EV", SE_STATS[i], iv ? 31 : se.ev_max);
        if (!se_number(h, iv ? se_edit_member()->ivs[i] : se_edit_member()->evs[i], iv ? 31 : se.ev_max, &n)) return;
        if (!(m = se_change_begin(&partner))) return;
        if (iv) m->ivs[i] = (int16_t)n; else m->evs[i] = (int16_t)n;
        se_change_end(partner);
    }
}
static void se_picked(int id)
{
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
            if (arg == 1) { char b[SE_NAME + 8]; snprintf(b, sizeof b, "%.35s copy", v->name); se_unique_name(&se_store, b, name, sizeof name); }
            else se_unique_name(&se_store, "My edits", name, sizeof name);
            SeVersion* nv = arg == 1 ? se_version_copy(&se, v, name) : se_version_new(&se, name);
            if (!nv) break;
            se_store.v[se_store.n] = nv;
            se_cur = se_store.n++;
            se_changed();
            say("\"%s\" made.", name);
        } else if (arg == 2 && v) {
            if (keyboard("Version name", NULL, "Its name", v->name, SE_NAME - 1, typed, sizeof typed)) { snprintf(v->name, sizeof v->name, "%s", typed); se_changed(); }
        } else if (arg == 3 && v) { asking = "Delete this version of the story? It can't be brought back."; asking_kind = I_SE_VBUTTON; }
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
        const int r = se_nav_row[arg];
        if (se_view == SV_PLACES && se_query[0]) {   /* a search's card: its room, and it */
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
        if (se_view == SV_SHADOWS) { t = se_shadow_holder(se_shadow_sel, &k); if (t < 0) break; }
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
    case I_SE_SHOPROW: se_shoprow = arg; se_open_modal(3); break;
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
    case I_SE_SHOPADD: se_pick_open(PK_SHOP, 0); break;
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
    if (focused_kind == I_SE_SHOPROW) { se_price_step(focused_arg, dir); return 1; }
    return 0;
}
/* the page left (L / R, B): its dialogs closed, the versions kept */
static void se_leave(void) { se_modal = 0; se_flush(); }
/* B: a dialog closes, then the page */
static int se_back(void)
{
    if (!se_modal) return 0;
    se_close_modal();
    return 1;
}
