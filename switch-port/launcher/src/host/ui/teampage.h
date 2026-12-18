/* The Online page's Battles tab on the Switch: the player's parties, the team builder, the room's settings and the
 * rooms (the PC launcher's online-page.js and team-builder.js). What they do is teambuild.c's (formats.js, team-sets.js,
 * parties.js in C, checked against the PC's own by switch-port/launcher/test/teambuild-test.sh); this draws it and takes
 * the buttons. What a party is built from is ORRE_DIR/battle/data.txt (switch-port/sd-extras.js, from the player's
 * Colosseum disc); the parties and the room settings are ORRE_DIR/battle/online.txt, both games' (as on a PC), with the
 * PC's own added from battle/import.txt at the next start. Showdown's text goes to and comes from battle/teams/*.txt.
 * One translation unit with launcher.c (after ui.h and storypage.h: se_match, se_number).
 *
 * Sections: state and files, loading and keeping, the Story party, the room's rules and files, the parties' actions,
 * drawing (shared pieces, the tab, the editor, the picker, the other dialogs), doing things (A, left/right, B). */

/* ---------------------------------------------------------------- state
 * What the tab keeps between frames: the loaded data, the parties, which dialog is open and what it is editing. */
#define TP_DATA ORRE_DIR "/battle/data.txt"
#define TP_STORE ORRE_DIR "/battle/online.txt"
#define TP_IMPORT ORRE_DIR "/battle/import.txt"
#define TP_TEAMS ORRE_DIR "/battle/teams"

static TbData tp;
static TbOnline tpo;
static int tp_state;               /* 0 not read, 1 ready, -1 no data (tp_why) */
static char tp_why[320];
/* the Pokémon page's edit (pokepage.h) runs in this editor: one Pokémon as a party of its own, outside the player's parties */
static int tp_virtual;
static TbParty tp_vparty;
static int tp_vlevel;
static void pk_save_edit(void);
static int tp_modal;               /* 1 the party editor, 2 the picker (over it), 3 a party's menu, 4 a format's rules, 5 Showdown files */
static int tp_focus_back[6];
static int tp_party = -1;          /* the party edited, or the menu's */
static int tp_slot;                /* the editor's Pokémon shown */
static int tp_party_first;
static int tp_pick_kind, tp_pick_slot, tp_pick_sel, tp_pick_first, tp_pick_n;
static int* tp_pick_list;
static char tp_pick_query[48];
static int tp_dirty;
static char tp_files[48][96];
static int tp_nfiles;
enum { TPK_SPECIES, TPK_MOVE, TPK_ITEM };
/* the room settings' rows (I_TB_SET) */
enum { RS_FORMAT, RS_BEST, RS_RULES, RS_FAIRY, RS_LEVEL, RS_SIZE, RS_CUSTOM, RS_TURN, RS_BATTLE, RS_LISTED, RS_CROSS, RS_PICK };
/* the editor's fields (I_TB_F) */
enum { TF_NAME, TF_GEN, TF_DONE, TF_SPECIES, TF_NICK, TF_ITEM, TF_ABILITY, TF_NATURE, TF_GENDER, TF_SHINY, TF_BALL, TF_FRIEND, TF_HPTYPE, TF_HPSPREAD,
       TF_UP, TF_REMOVE, TF_MOVE, TF_EV = TF_MOVE + 4, TF_IV = TF_EV + 6, TF_LEVEL = TF_IV + 6, TF_N };
/* a format's rules' rows (I_TB_RULE): formats.js's keys, then Back to the format's */
enum { TR_LEVEL, TR_BATTLE, TR_SIZE, TR_PREVIEW, TR_POOL, TR_SOULDEW, TR_SPECIES, TR_ITEM, TR_SLEEP, TR_FREEZE, TR_SELFKO,
       TR_LASTMON, TR_HIDEHP, TR_OHKO, TR_EVASION, TR_SMOGON, TR_LEGAL, TR_RESET, TR_N };

/* ---------------------------------------------------------------- keeping
 * Saving the parties when they changed, and a hash that tells the per-frame checks nothing did. */
static void tp_save(void)
{
    if (!tp_dirty || tp_state != 1) return;
    mkdir(ORRE_DIR "/battle", 0755);
    if (!tb_online_save(&tpo, TP_STORE)) { say("Your parties couldn't be saved: is the SD card full?"); return; }
    tp_dirty = 0;
}
/* FNV-1a over a struct's bytes: the key of the per-frame checks below (tb_problems, tb_story_cross) that only change when the
 * party, the story party or the room rules do. Padding bytes that differ only cost a recompute, never a wrong answer. */
static uint64_t tp_hash(uint64_t h, const void* data, size_t n)
{
    for (const unsigned char* b = data; n--; b++) h = (h ^ *b) * 1099511628211ull;
    return h;
}
static void tp_changed(void) { if (!tp_virtual) tp_dirty = 1; }   /* (the Pokémon page's edit isn't a party) */

/* ---------------------------------------------------------------- the Story party
 * story-party.js: the party in the chosen game's save, read when the tab opens for that game (a save changes only in a
 * game, whose exit ends the process) */
static TbStory tps;
static int tps_state;              /* 1 read, 0 no save, -1 damaged (tps_why) */
static char tps_why[160];
static const void* tps_for;
static int tps_keep[TB_PARTY];     /* the members that go to the room (a room for both games leaves some home) */
/* the save file a game uses: the slot its host/card.c card-slot names, beside the card folders (card-a, card-a-2...) */
static void save_dat_path_of(const LGameCtx* g, char* path, size_t n)
{
    char dir[400], slotf[420];
    snprintf(dir, sizeof dir, "%s%s", g->dir, g->saves);
    char* cut = strrchr(dir, '/');
    snprintf(slotf, sizeof slotf, "%.*s/card-slot", cut ? (int)(cut - dir) : 0, dir);
    int slot = 1;
    FILE* f = fopen(slotf, "r");
    if (f) { if (fscanf(f, "%d", &slot) != 1 || slot < 1 || slot > 99) slot = 1; fclose(f); }
    const char* file = !strcmp(g->id, "xd") ? "PokemonXD.dat" : "pokemon_colosseum.dat";
    if (slot > 1) snprintf(path, n, "%s-%d/%s", dir, slot, file);
    else snprintf(path, n, "%s/%s", dir, file);
}
static void save_dat_path(char* path, size_t n) { save_dat_path_of(gm, path, n); }
static int tp_story(void)
{
    if (tps_for == gm) return tps_state;
    tps_for = gm;
    char path[460];
    save_dat_path(path, sizeof path);
    tps_state = tb_story_read(path, this_xd(), &tps, tps_why, sizeof tps_why);
    for (int i = 0; i < TB_PARTY; i++) tps_keep[i] = 1;
    colo_log("launcher: story party: %s: %d (%d can battle, %d Shadow, %d packs')\n", path, tps_state, tps.n, tps.left_out, tps.packs_left_out);
    return tps_state;
}
static int tp_story_chosen(void) { return !strcmp(tpo.selected, TB_STORY); }
/* why the Story party can't battle in a room of size each (main.js storyBlocked), or NULL */
static const char* tp_story_blocked(int size, char* b, size_t n)
{
    const int st = tp_story();
    if (st < 0) { snprintf(b, n, "Your save can't be read: %s. Restore a backup from the Saves tab.", tps_why); return b; }
    if (!st) return "Your Story party is the one in your save. Play and save the game first.";
    if (tps.n < size) {
        char home[200];
        snprintf(home, sizeof home, "%s%s", tps.left_out ? " Shadow Pokémon stay home until they're purified." : "",
                 tps.packs_left_out ? " Pokémon from Pokémon packs stay home: the other player's game doesn't have them." : "");
        if (tps.n < 3) snprintf(b, n, "Your Story party needs at least 3 Pokémon that can battle.%s", home);
        else snprintf(b, n, "Your Story party has %d Pokémon that can battle, so it can only take 3 each.%s", tps.n, home);
        return b;
    }
    return NULL;
}
/* the members that go, as a party of the rules' generation, for a room's problems */
static void tp_story_party(const TbRules* r, TbParty* q)
{
    memset(q, 0, sizeof *q);
    snprintf(q->id, sizeof q->id, TB_STORY);
    snprintf(q->name, sizeof q->name, "Your Story party");
    q->gen = r->rules >= 7 ? 7 : r->rules >= 6 ? 6 : r->rules >= 4 ? 4 : 3;
    for (int i = 0; i < tps.n; i++) if (tps_keep[i] && q->n < TB_PARTY) q->sets[q->n++] = tps.sets[i];
}

/* ---------------------------------------------------------------- the data
 * What a party is made of (data.txt) and the stored parties, read once; the party being edited and what it knows. */
static int tp_ready(void)
{
    if (tp_state) return tp_state == 1;
    char why[240];
    if (!tb_load(&tp, TP_DATA, why, sizeof why)) {
        snprintf(tp_why, sizeof tp_why, "The team builder reads what parties are made of from your Colosseum disc: switch-port/sd-extras.js "
                 "makes it on a PC (battle/data.txt in the Orre Launcher's folder). %s.", why);
        tp_state = -1;
        colo_log("launcher: team builder: %s\n", why);
        return 0;
    }
    if (!tb_online_load(&tpo, TP_STORE)) tb_online_default(&tpo);
    if (file_there(TP_IMPORT)) {   /* the PC's parties (sd-extras.js --online), once */
        const int added = tb_online_merge(&tpo, TP_IMPORT);
        remove(TP_IMPORT);
        tp_dirty = 1;
        colo_log("launcher: team builder: %d parties from the PC's\n", added);
    }
    tp_state = 1;
    tp_save();
    colo_log("launcher: team builder: %d parties\n", tpo.n);
    return 1;
}

static TbParty* tp_edit(void) { return tp_virtual ? &tp_vparty : tp_party >= 0 && tp_party < tpo.n ? &tpo.parties[tp_party] : NULL; }
static TbSet* tp_set(void) { TbParty* p = tp_edit(); return p && tp_slot < p->n ? &p->sets[tp_slot] : NULL; }
static const TbSpecies* tp_species_of(const TbParty* p, int id) { return tb_species(&tp, p ? p->gen : 3, id); }
static const char* tp_sname(const TbParty* p, int id) { const TbSpecies* s = tp_species_of(p, id); return s ? s->name : "?"; }
static const char* tp_mname(const TbParty* p, int id) { const TbMove* m = tb_move(&tp, p ? p->gen : 3, id); return !id ? "—" : m ? m->name : "?"; }
static const char* tp_iname(const TbParty* p, int id) { const TbItem* i = tb_item(&tp, p ? p->gen : 3, id); return !id ? "No item" : i ? i->name : "?"; }
static int tp_ratio(const TbParty* p, int species) { const TbSpecies* s = tp_species_of(p, species); return s ? s->gender : 255; }

/* ---------------------------------------------------------------- the room's rules and what it needs
 * The settings as rules, the later-generation files a room plays with, and what the game's room part is told. */
static void tp_room_rules(TbRules* r) { tb_room_rules(&tpo, r); }   /* (parties.js roomRules) */

/* whether a room's mechanics need a file made for them (sd-extras.js roomFile): its base stats, hidden abilities or Gen 6 types differ from
 * the rules' file, or Colosseum's own rules play a mechanic (the file has the categories). The bits that are only features of the
 * game (COLO_MECHANICS_FEATURES) never need one. */
static int tp_mech_room(const TbRules* r, TbMech* now, TbMech* pre)
{
    tb_mech(r, now, pre);
    return now->stats != pre->stats || now->hidden != pre->hidden || (r->rules >= 6 && !now->fairy) || (r->rules == 3 && now->features);
}

/* the features the game plays a room with (COLO_MECHANICS_FEATURES), or -1: the file's own */
static long tp_mech_env(const TbRules* r)
{
    TbMech now, pre;
    return tp_mech_room(r, &now, &pre) || now.features != pre.features ? (long)now.features : -1;
}

/* the file of the later battle rules a room plays (src/main.js prepareBattleRules: the rules' generation's Pokémon and
 * each earlier one's, and Gen 6 types below X and Y's; a room-r<rules>-s<stats>-h<hidden>-f<types>.bin where its mechanics change
 * those), as switch-port/sd-extras.js names it. 0: none needed; 1: there (out); -1: not on the SD card. */
static int tp_packs_file(const TbRules* r, char* out, size_t n)
{
    TbMech now, pre;
    if (tp_mech_room(r, &now, &pre)) {
        snprintf(out, n, ORRE_DIR "/generations/room-r%d-s%d-h%d-f%d.bin", r->rules, now.stats, now.hidden, now.fairy);
        return file_there(out) ? 1 : -1;
    }
    if (r->rules <= 3 && !r->fairy) return 0;
    char name[64] = "";
    if (r->rules > 3) {
        snprintf(name, sizeof name, "rules%d-pokemon4", r->rules);
        if (r->rules >= 6) strncat(name, "-pokemon6", sizeof name - strlen(name) - 1);
        if (r->rules >= 7) strncat(name, "-pokemon7", sizeof name - strlen(name) - 1);
    }
    if (r->fairy && r->rules < 6) snprintf(name + strlen(name), sizeof name - strlen(name), "%sfairy", name[0] ? "-" : "");
    snprintf(out, n, ORRE_DIR "/generations/%s.bin", name);
    return file_there(out) ? 1 : -1;
}

/* appends printf text to t (size bytes, *n used); nothing once it is full */
static void tp_cat(char* t, size_t size, size_t* n, const char* fmt, ...)
{
    if (*n >= size) return;
    va_list a;
    va_start(a, fmt);
    *n += (size_t)vsnprintf(t + *n, size - *n, fmt, a);
    va_end(a);
}

/* the party battled with: the variables the game's room part reads (host/swonline.c), or 0 and why */
static int tp_party_env(char* t, size_t size, size_t* n)
{
    int c = 0;
    if (tp_story_chosen()) {   /* each that goes, whole, as on a PC (main.js battleParty) */
        if (tp_story() != 1) return 0;
        int looks = 0;
        tp_cat(t, size, n, "COLO_ONLINE_PARTY=");
        for (int i = 0; i < tps.n; i++) if (tps_keep[i]) tp_cat(t, size, n, "%s%d", c++ ? "," : "", tps.sets[i].species);
        tp_cat(t, size, n, "\nCOLO_ONLINE_MEMBERS=[");
        c = 0;
        for (int i = 0; i < tps.n; i++) if (tps_keep[i]) { tp_cat(t, size, n, "%s%s", c++ ? "," : "", tps.wire[i]); looks |= tps.variant[i] >= 0; }
        tp_cat(t, size, n, "]\n");
        if (looks) {   /* the looks its save forces (story-party.js wireVariants), only when one is */
            tp_cat(t, size, n, "COLO_ONLINE_VARIANTS=[");
            c = 0;
            for (int i = 0; i < tps.n; i++) if (tps_keep[i]) tp_cat(t, size, n, "%s%d", c++ ? "," : "", tps.variant[i]);
            tp_cat(t, size, n, "]\n");
        }
        return 1;
    }
    TbParty* p = tb_selected(&tpo);
    if (!p) return 0;
    tp_cat(t, size, n, "COLO_ONLINE_PARTY=");
    for (int i = 0; i < p->n; i++) tp_cat(t, size, n, "%s%d", i ? "," : "", p->sets[i].species);
    tp_cat(t, size, n, "\nCOLO_ONLINE_MEMBERS=[");
    for (int i = 0; i < p->n; i++) {
        char w[400];
        tb_wire(&p->sets[i], tp_ratio(p, p->sets[i].species), i, w, sizeof w);
        tp_cat(t, size, n, "%s%s", i ? "," : "", w);
    }
    tp_cat(t, size, n, "]\n");
    return 1;
}

/* the room's settings for the game's room part (host/swonline.c host_begin) */
static void tp_host_env(char* t, size_t size, size_t* n)
{
    TbRules r;
    char json[1024];
    tp_room_rules(&r);
    tb_rules_json(&r, json, sizeof json);
    tp_cat(t, size, n, "COLO_ONLINE_RULES=%s\nCOLO_ONLINE_BEST_OF=%d\nCOLO_ONLINE_LISTED=%d\nCOLO_ONLINE_CROSSPLAY=%d\n",
           json, colo_online_bestof_experimental() ? tpo.best_of : 1 /* (sets only with battle/bestof-experimental.txt: swonline.c room_from) */, tpo.listed, tpo.crossplay);
}

/* Why this party can't go into a room of these rules (formats.js problems), said; 0 when it can. Also the rules' file.
 * cross: a room for both games (-1: the room settings' Both games, hosting), where a Story party's Pokémon the other game wouldn't make the same stay home. */
static int tp_refuse(const TbRules* r, const char* what, int cross)
{
    if (!tp_ready()) { say("%s", tp_why); return 1; }
    if (cross < 0) cross = tpo.crossplay;
    static TbParty story;
    TbParty* p = tb_selected(&tpo);
    if (tp_story_chosen()) {
        char b[300]; const char* no = tp_story_blocked(r->size, b, sizeof b);
        if (no) { say("%s", no); return 1; }
        for (int i = 0; i < TB_PARTY; i++) tps_keep[i] = 1;
        if (cross) {   /* crossplay.js storyMembers */
            static char why[TB_PARTY][160];
            int nwhy = 0;
            const int kept = tb_story_cross(&tp, r, &tps, tps_keep, why, TB_PARTY, &nwhy);
            if (nwhy && kept < r->size) {
                char all[700]; size_t o = 0;
                for (int i = 0; i < nwhy && o < sizeof all; i++) o += (size_t)snprintf(all + o, sizeof all - o, " %s", why[i]);
                say("Your Story party has %d Pokémon a room for both games can take, and this room plays %d each.%s", kept, r->size, all);
                return 1;
            }
            for (int i = 0; i < nwhy; i++) colo_log("launcher: left out of the Story party for a room for both games: %s\n", why[i]);
        }
        tp_story_party(r, &story);
        p = &story;
    }
    if (!p) { say("Build a party of six under Your parties first: it's the one you battle with."); return 1; }
    static char lines[24][160];
    const int k = tb_problems(&tp, r, p, lines, 24);
    if (k) { say("%s can't %s: %s%s", p->name, what, lines[0], k > 1 ? " (and more: Edit shows them all)" : ""); return 1; }
    char f[320];
    if (tp_packs_file(r, f, sizeof f) < 0) {
        say("These battle rules need %s on the SD card: switch-port/sd-extras.js makes it on a PC.", strrchr(f, '/') + 1);
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- the parties' actions
 * Make, delete, export (Showdown's text) and import a party. */
static void tp_new_party(void)
{
    if (tpo.n >= TB_MAX_PARTIES) { say("32 parties is the most: delete one first."); return; }
    TbParty* p = &tpo.parties[tpo.n];
    memset(p, 0, sizeof *p);
    tb_new_party_id(&tpo, p->id, sizeof p->id);
    snprintf(p->name, sizeof p->name, "Party %d", tpo.n + 1);
    p->gen = 3;
    tp_party = tpo.n++;
    tp_slot = 0;
    tp_changed();
}

static void tp_delete_party(int i)
{
    if (i < 0 || i >= tpo.n) return;
    memmove(&tpo.parties[i], &tpo.parties[i + 1], (size_t)(tpo.n - i - 1) * sizeof tpo.parties[0]);
    tpo.n--;
    tp_party = -1;
    tp_changed();
    tp_save();
}

/* a name for a file: letters, digits, spaces, dashes */
static void tp_file_name(const char* in, char* out, size_t n)
{
    size_t o = 0;
    for (const char* p = in; *p && o + 1 < n; p++) out[o++] = isalnum((unsigned char)*p) || *p == ' ' || *p == '-' ? *p : '_';
    out[o] = 0;
    if (!o) snprintf(out, n, "party");
}

static void tp_export(int i)
{
    if (i < 0 || i >= tpo.n) return;
    const TbParty* p = &tpo.parties[i];
    TbRules r;
    tp_room_rules(&r);
    char* text = tb_showdown_text(&tp, p, r.level);
    if (!text) return;
    char name[64], path[320];
    tp_file_name(p->name, name, sizeof name);
    mkdir(ORRE_DIR "/battle", 0755);
    mkdir(TP_TEAMS, 0755);
    snprintf(path, sizeof path, TP_TEAMS "/%s.txt", name);
    const int ok = write_file(path, text);
    free(text);
    if (ok) say("Saved as Showdown's text: switch/orre-launcher/battle/teams/%s.txt", name);
    else say("The file couldn't be written: is the SD card full?");
}

static int tp_file_cmp(const void* a, const void* b) { return strcasecmp((const char*)a, (const char*)b); }
static void tp_files_list(void)
{
    tp_nfiles = 0;
    DIR* d = opendir(TP_TEAMS);
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) && tp_nfiles < 48) {
        const size_t l = strlen(e->d_name);
        if (l > 4 && l < sizeof tp_files[0] && !strcasecmp(e->d_name + l - 4, ".txt")) snprintf(tp_files[tp_nfiles++], sizeof tp_files[0], "%s", e->d_name);
    }
    closedir(d);
    qsort(tp_files, (size_t)tp_nfiles, sizeof tp_files[0], tp_file_cmp);
}

/* a Showdown file as a new party, of the lowest generation that has all of it (team-sets.js parseShowdown) */
static void tp_import(int f)
{
    if (f < 0 || f >= tp_nfiles) return;
    if (tpo.n >= TB_MAX_PARTIES) { say("32 parties is the most: delete one first."); return; }
    char path[320];
    snprintf(path, sizeof path, TP_TEAMS "/%s", tp_files[f]);
    FILE* fp = fopen(path, "rb");
    if (!fp) { say("%s couldn't be read.", tp_files[f]); return; }
    static char text[32768];
    const size_t len = fread(text, 1, sizeof text - 1, fp);
    fclose(fp);
    text[len] = 0;
    static TbParty p;
    static char problems[24][160];
    int np = 0, gen = 3;
    tb_showdown_parse(&tp, text, 7, &p, problems, 24, &np);
    for (int i = 0; i < p.n; i++) {
        const TbSet* s = &p.sets[i];
        int g = tb_species_generation(s->species);
        if (tb_item_generation(s->item) > g) g = tb_item_generation(s->item);
        for (int m = 0; m < 4; m++) if (tb_move_generation(s->moves[m]) > g) g = tb_move_generation(s->moves[m]);
        if (s->ability == 2 && g < 6) g = 6;
        if (g > gen) gen = g;
    }
    while (gen < 7 && !tb_gen(&tp, gen)) gen = gen < 4 ? 4 : gen < 6 ? 6 : 7;
    if (!tb_gen(&tp, gen)) gen = 3;
    np = 0;
    tb_showdown_parse(&tp, text, gen, &p, problems, 24, &np);
    if (!p.n) { say("No Pokémon in %s%s%s", tp_files[f], np ? ": " : ".", np ? problems[0] : ""); return; }
    tb_new_party_id(&tpo, p.id, sizeof p.id);
    char name[64];
    snprintf(name, sizeof name, "%s", tp_files[f]);
    name[strlen(name) - 4] = 0;
    snprintf(p.name, sizeof p.name, "%.24s", name);
    p.gen = gen;
    tpo.parties[tpo.n++] = p;
    tp_changed();
    tp_save();
    if (np) say("%s: %d Pokémon. Left out: %s%s", p.name, p.n, problems[0], np > 1 ? " (and more)" : "");
    else say("%s: %d Pokémon, generation %d.", p.name, p.n, gen);
}

/* ---------------------------------------------------------------- drawing: shared pieces
 * A Pokémon's picture, the labelled value box every setting uses, and the rows built from them. */
static void tp_sprite(const TbParty* p, int species, float x, float y, float s)
{
    const TbSpecies* sp = tp_species_of(p, species);
    sprite(sp && sp->national <= 386 ? dx_sprite(sp->national) : NULL, sp ? sp->name : "?", x, y, s, F_TINY, -9);
}

/* a value with its label at the left (label NULL: the whole width), ← → when it steps */
static void tp_value(int kind, int arg, float x, float y, float w, float h, const char* label, const char* value, int arrows)
{
    const float lw = label ? (w < 300 ? w * 0.34f : w * 0.38f) : 0;
    if (label) text(F_SMALL, x, y + (h - 20) / 2, C->label, 255, LEFT, label);
    stepper(kind, arg, x + lw, y, w - lw, h, F_SMALL, 10, C->text, fit(F_SMALL, value, w - lw - (arrows ? 50 : 16)), arrows, 0);
}

/* tp_value, then *y moves down past it and g of gap (a column of settings) */
static void tp_row(int kind, int arg, float x, float* y, float w, float h, float g, const char* label, const char* value, int arrows)
{
    tp_value(kind, arg, x, *y, w, h, label, value, arrows);
    *y += h + g;
}

/* the rules' names, and the timers as text */
static const char* const TP_RULES_NAMES[8] = {0, 0, 0, "Colosseum (Gen 3)", "Diamond and Pearl (Gen 4)", 0, "X and Y (Gen 6)", "Sun and Moon (Gen 7)"};
static const char* tp_minutes(int v, char* b, size_t n) { if (v) snprintf(b, n, "%d minutes", v); else snprintf(b, n, "None"); return b; }
static const char* tp_seconds(int v, char* b, size_t n) { if (v) snprintf(b, n, "%d s a choice", v); else snprintf(b, n, "None"); return b; }

/* ---------------------------------------------------------------- drawing: the tab
 * Left the parties, in the middle the room's settings, at the right a code and the open rooms. */

/* one row of the parties list at ry: name, a note at the right (notecol), then the sets' pictures or, with warn, why it
 * can't battle; "Battles" at the right when it is the party in use */
static void tp_party_row(float x, float w, float ry, const char* name, const char* note, unsigned notecol, const char* warn,
                         const TbParty* gen, const TbSet* sets, int n, int in_use)
{
    text(F_SMALL, x + 18, ry + 6, C->text, 255, LEFT, fit(F_SMALL, name, w - 110));
    text(F_TINY, x + w - 16, ry + 8, notecol, 255, RIGHT, note);
    if (warn) text(F_TINY, x + 18, ry + 36, C->muted, 255, LEFT, fit(F_TINY, warn, w - 36));
    else for (int k = 0; k < n; k++) tp_sprite(gen, sets[k].species, x + 16 + k * 34, ry + 30, 32);
    if (in_use) text(F_TINY, x + w - 16, ry + 38, ld->pal->play, 255, RIGHT, "Battles");
}

/* the left column: the parties */
static void tp_draw_parties(float x, float y, float w, float h)
{
    group_title(x, y + 8, "Parties");
    button(I_TB_PBTN, 0, x + w - 194, y, 106, 36, "New party", tpo.n < TB_MAX_PARTIES);
    button(I_TB_PBTN, 1, x + w - 82, y, 82, 36, "Import", 1);
    y += 46; h -= 46;
    group_box(x, y, w, h);
    /* row 0 is the Story party, then the parties (I_TB_PARTY's arg: the row) */
    const float rh = 64;
    const int rows = list_fit(h, rh), total = tpo.n + 1;
    list_follow_p(I_TB_PARTY, &tp_party_first, focused_arg, rows, total, 0);
    const TbParty* chosen = tb_selected(&tpo);
    LIST_EACH(r, tp_party_first, rows, total) {
        if (!r) {
            const int on = tp_story_chosen();
            const float ry = list_row(I_TB_PARTY, 0, x, y, w, rh, 0, tp_party_first, on, 1);
            char b[300]; const char* no = tp_story_blocked(3, b, sizeof b);
            /* (as the PC's Online page: who would stay home from a room for both games, by the room settings) */
            int home = 0;
            if (!no && tpo.crossplay) {
                TbRules rr; int keep[TB_PARTY], nwhy = 0; char why[TB_PARTY][160];
                tp_room_rules(&rr);
                static uint64_t home_key; static int home_kept;
                const uint64_t key = tp_hash(tp_hash(14695981039346656037ull, &rr, sizeof rr), &tps, sizeof tps);
                if (!home_key || key != home_key) { home_kept = tb_story_cross(&tp, &rr, &tps, keep, why, TB_PARTY, &nwhy); home_key = key; }
                home = tps.n - home_kept;
            }
            char right[64];
            if (home) snprintf(right, sizeof right, "%d stay home with Both games", home);
            static TbParty view = { .gen = 7 };
            tp_party_row(x, w, ry, "Story party", no ? "can't battle" : home ? right : "from your save", no || home ? 0xd08a3a : C->muted, no,
                         &view, tps.sets, tps.n, on);
            continue;
        }
        const TbParty* p = &tpo.parties[r - 1];
        const float ry = list_row(I_TB_PARTY, r, x, y, w, rh, r, tp_party_first, p == chosen, 1);
        char s[64];
        snprintf(s, sizeof s, "Gen %d%s", p->gen, p->n < TB_PARTY ? " · not six yet" : "");
        tp_party_row(x, w, ry, p->name, s, p->n < TB_PARTY ? 0xd08a3a : C->muted, NULL, p, p->sets, p->n, p == chosen);
    }
}

/* the middle column: the room's settings, and Create room (online-page.js's online-create) */
static void tp_draw_settings(float x, float y, float w)
{
    group_title(x, y + 8, "Host a room");
    y += 40;
    const float rh = 34, gap = 5;
    char v[96];
    TbRules r;
    tp_room_rules(&r);
    tp_row(I_TB_SET, RS_FORMAT, x, &y, w, rh, gap, "Format", TB_FORMAT_NAMES[tpo.format], 1);
    tp_row(I_TB_SET, RS_BEST, x, &y, w, rh, gap, "Games", "One battle (no sets on the Switch yet)", 1);
    tp_row(I_TB_SET, RS_RULES, x, &y, w, rh, gap, "Rules", TP_RULES_NAMES[tpo.rules], 1);
    check(I_TB_SET, RS_FAIRY, x + 4, y + 4, tpo.rules >= 6 ? "Gen 6 types (the rules' own)" : "Gen 6 types", tpo.fairy); y += rh + gap;
    if (tpo.format == TBF_CASUAL) {
        snprintf(v, sizeof v, "Level %d", tpo.level);
        tp_row(I_TB_SET, RS_LEVEL, x, &y, w, rh, gap, "Level", v, 1);
        snprintf(v, sizeof v, "%d Pokémon each", tpo.size);
        tp_row(I_TB_SET, RS_SIZE, x, &y, w, rh, gap, "Battle", v, 1);
    } else {
        char d[300];
        tb_describe(&r, d, sizeof d);
        tp_value(I_TB_SET, RS_CUSTOM, x, y, w, rh * 2 + gap, NULL, "", 0);
        text_wrap(F_TINY, x + 12, y + 6, w - 24, C->label, 255, fit(F_TINY, d, (w - 24) * 2.6f), 1);
        y += 2 * (rh + gap);
    }
    const int* turn = tpo.format == TBF_CASUAL ? &tpo.turn : &tpo.custom[tpo.format].turn;
    const int* battle = tpo.format == TBF_CASUAL ? &tpo.battle : &tpo.custom[tpo.format].battle;
    tp_row(I_TB_SET, RS_TURN, x, &y, w, rh, gap, "Turn timer", tp_seconds(*turn, v, sizeof v), 1);
    tp_row(I_TB_SET, RS_BATTLE, x, &y, w, rh, gap, "Battle timer", tp_minutes(*battle, v, sizeof v), 1);
    if (r.preview && LNC_GAME_PICKTIME) {   /* the time to choose (formats.js pickTime): only a room with team preview has one */
        const int pick = tpo.custom[tpo.format].pick;
        if (pick) snprintf(v, sizeof v, "%d s to choose", pick); else snprintf(v, sizeof v, "No limit");
        tp_row(I_TB_SET, RS_PICK, x, &y, w, rh, gap, "Team preview timer", v, 1);
    }
    check(I_TB_SET, RS_LISTED, x + 4, y + 4, "In the room list", tpo.listed);
    check(I_TB_SET, RS_CROSS, x + w / 2 + 4, y + 4, "Both games", tpo.crossplay);
    y += rh + gap + 4;
    solid(I_HOST, 0, x, y, w, 42, "Create room");
}

static void draw_battles(void)
{
    float sx, sy, sw, sh;
    page_head(&sx, &sy, &sw, &sh, T_online_title, "Battle a player on a PC or another Switch: host a room, or join one.");
    float x0 = sx + 40, w0 = sw - 80, y = sy + 26;
    online_tabs(x0 + w0, y);
    y += 82;
    const float bottom = sy + sh - 52;
    const float pw = 330, mw = 350, gap = 24;
    if (!tp_ready()) {
        card(x0, y, pw + mw + gap, bottom - y);
        text(F_LABEL, x0 + 22, y + 16, C->text, 255, LEFT, "Your parties");
        text_wrap(F_SMALL, x0 + 22, y + 56, pw + mw + gap - 44, C->muted, 255, tp_why, 1);
    } else {
        dx_load();   /* (the disc's sprites) */
        tp_draw_parties(x0, y, pw, bottom - y);
        tp_draw_settings(x0 + pw + gap, y, mw);
    }
    /* the right column: a code, and the open rooms */
    float x = x0 + pw + mw + 2 * gap, w = x0 + w0 - x;
    group_title(x, y + 8, "Open rooms");
    button(I_REFRESH, 0, x + w - 120, y, 120, 36, "Refresh", 1);
    y += 44;
    char code[16];
    if (battle_code[0]) snprintf(code, sizeof code, "%.3s-%.3s", battle_code, battle_code + 3); else code[0] = 0;
    field(I_CODE, 0, x, y, w - 200, 40, code, "Room code");
    button(I_CODE, 1, x + w - 192, y, 92, 40, "Join", 1);
    button(I_TB_WATCH, 0, x + w - 92, y, 92, 40, "Watch", 1);
    y += 50;
    const float rh = 66, list_h = bottom - y;
    group_box(x, y, w, list_h);
    const char* empty = rooms_fetch ? "Looking for rooms..."
                      : nrooms == -1 ? rooms_why
                      : nrooms <= 0 ? "No rooms are open. Create one and wait for a challenger." : NULL;
    if (empty) {
        if (nrooms == -1 && !rooms_fetch) {
            char t[220]; snprintf(t, sizeof t, "The room server couldn't be reached: %s.", rooms_why);
            text_wrap(F_SMALL, x + 18, y + 18, w - 36, 0xd06a3a, 255, t, 1);
        } else text_wrap(F_SMALL, x + 18, y + 18, w - 36, C->muted, 255, empty, 1);
    } else {
        const int fit_rows = list_fit(list_h, rh);
        list_follow_p(I_ROOM, &room_first, focused_arg, fit_rows, nrooms, 0);
        LIST_EACH(i, room_first, fit_rows, nrooms) {
            const ColoRoom* r = &rooms[i];
            const float ry = list_row(I_ROOM, i, x, y, w, rh, i, room_first, 0, 1);
            char why[200], line[300], head[120];
            const char* no = colo_online_fit(r, this_xd(), why, sizeof why);
            const int playing = !strcmp(r->status, "playing");
            snprintf(head, sizeof head, "%s's room", r->name);
            text(F_SMALL, x + 16, ry + 6, no && !playing ? C->muted : C->label, 255, LEFT, fit(F_SMALL, head, w - 130));
            snprintf(line, sizeof line, "%.3s-%.3s", r->code, r->code + 3);
            text(F_TINY, x + w - 16, ry + 8, C->muted, 255, RIGHT, line);
            if (no && !playing) text(F_TINY, x + 16, ry + 36, 0xd08a3a, 255, LEFT, fit(F_TINY, no, w - 32));
            else {
                room_rules(r, line, sizeof line);
                text(F_TINY, x + 16, ry + 36, C->muted, 255, LEFT, fit(F_TINY, line, w - 110));
                text(F_TINY, x + w - 16, ry + 36, playing ? C->muted : ld->pal->play, 255, RIGHT, playing ? "Watch" : "Join");
            }
        }
        if (nrooms > fit_rows) {
            char more[64]; snprintf(more, sizeof more, "%d rooms · ↑↓", nrooms);
            text(F_TINY, x + w, sy + sh - 34, C->muted, 255, RIGHT, more);
        }
    }
    name_strip(x0, sy + sh - 36, "Your name in rooms, as the other player sees it");
    if (rooms_fetch == 2) { fetch_rooms(); rooms_fetch = 0; }
    else if (rooms_fetch == 1) rooms_fetch = 2;   /* (this frame shows "Looking" first) */
}

/* ---------------------------------------------------------------- drawing: the party editor
 * A dialog over the tab: the party's six at the left, the chosen one's fields, moves and Hidden Power, EVs and IVs across. */
/* Hidden Power's spread picker, defined with the editor's keys below */
static int tp_hp_browse;
static int tp_hp_fixed(const TbParty* p);
static int tp_hp_type_of(const TbParty* p, const TbSet* s);
static int tp_hp_list(const TbParty* p, const TbSet* s, int16_t out[4 * TB_HP_MAX][6], int* count, int* group);

/* a row of the six stats' values under a title (the editor's EVs and IVs; kind + i is the stat's field) */
static void tp_six(float x, float y, float cw, const char* title, int kind, const int16_t* v)
{
    text(F_TINY, x, y - 20, C->title, 255, LEFT, title);
    for (int i = 0; i < 6; i++) {
        char t[32];
        snprintf(t, sizeof t, "%s %d", TB_STATS[i], v[i]);
        tp_value(I_TB_F, kind + i, x + i * (cw + 12), y, cw, 36, NULL, t, 0);
    }
}

static void tp_draw_editor(void)
{
    TbParty* p = tp_edit();
    if (!p) { tp_modal = 0; return; }
    const float px0 = 50, py0 = 84, pw = 1180, ph = 600;
    modal_s(px0, py0, pw, ph, 0x88);   /* (darker than the other dialogs, as before) */
    char v[200];
    if (tp_virtual) text(F_H2, px0 + 24, py0 + 18, C->text, 255, LEFT, "Edit Pokémon");   /* (the Pokémon page's: written to the save at Save) */
    else {
        tp_value(I_TB_F, TF_NAME, px0 + 24, py0 + 18, 360, 40, NULL, p->name, 0);
        snprintf(v, sizeof v, "Generation %d", p->gen);
        tp_value(I_TB_F, TF_GEN, px0 + 400, py0 + 18, 230, 40, NULL, v, 1);
    }
    button(I_TB_F, TF_DONE, px0 + pw - 24 - 110, py0 + 16, 110, 44, tp_virtual ? "Save" : "Done", 1);
    /* the party's six, at the left */
    const float lx = px0 + 24, lw = 280, ly = py0 + 76, rh = 56;
    TbRules r;
    tp_room_rules(&r);
    if (tp_virtual) {   /* the Pokémon page's: the one Pokémon, and its level */
        r.level = tp_vlevel;
        const TbSet* s0 = &p->sets[0];
        group_box(lx, ly, lw, 160);
        tp_sprite(p, s0->species, lx + 12, ly + 10, 64);
        char nick[48];
        tb_nick_utf8(s0, nick, sizeof nick);
        text(F_BODY, lx + 88, ly + 14, C->text, 255, LEFT, fit(F_BODY, nick[0] ? nick : tp_sname(p, s0->species), lw - 100));
        text(F_TINY, lx + 88, ly + 44, C->muted, 255, LEFT, fit(F_TINY, tp_sname(p, s0->species), lw - 100));
        char lv[16]; snprintf(lv, sizeof lv, "%d", tp_vlevel);
        tp_value(I_TB_F, TF_LEVEL, lx + 12, ly + 96, lw - 24, 40, "Level", lv, 1);
        text_wrap(F_TINY, lx, ly + 176, lw, C->muted, 255, "Save writes it into your save, after a backup of it. B leaves without saving.", 1);
    } else {
        group_box(lx, ly, lw, 6 * rh + 8);
        for (int k = 0; k < TB_PARTY; k++) {
            const float ry = list_row(I_TB_SLOT, k, lx, ly, lw, rh, k, 0, k == tp_slot && k < p->n, 1);
            if (k < p->n) {
                const TbSet* s = &p->sets[k];
                tp_sprite(p, s->species, lx + 12, ry + 6, 44);
                char nick[48];
                tb_nick_utf8(s, nick, sizeof nick);
                text(F_SMALL, lx + 64, ry + 6, C->text, 255, LEFT, fit(F_SMALL, nick[0] ? nick : tp_sname(p, s->species), lw - 80));
                text(F_TINY, lx + 64, ry + 30, C->muted, 255, LEFT, fit(F_TINY, s->item ? tp_iname(p, s->item) : tp_sname(p, s->species), lw - 80));
            } else if (k == p->n) text(F_SMALL, lx + 64, ry + 16, ld->pal->play, 255, LEFT, "+ Add a Pokémon");
            if (k > p->n) break;
        }
        /* what's wrong with it for the room's settings now */
        static char lines[8][160];
        static uint64_t prob_key; static int prob_k;
        const uint64_t key = tp_hash(tp_hash(14695981039346656037ull, &r, sizeof r), p, sizeof *p);
        if (!prob_key || key != prob_key) { prob_k = tb_problems(&tp, &r, p, lines, 8); prob_key = key; }
        const int k = prob_k;
        const float ny = ly + 6 * rh + 20;
        if (p->n < TB_PARTY) text_wrap(F_TINY, lx, ny, lw, 0xd08a3a, 255, "A party battles with six.", 1);
        else if (k) {
            snprintf(v, sizeof v, "For the room settings now: %s%s", lines[0], k > 1 ? " (and more)" : "");
            text_wrap(F_TINY, lx, ny, lw, 0xd08a3a, 255, v, 1);
        } else text_wrap(F_TINY, lx, ny, lw, C->muted, 255, "Plays under the room settings now.", 1);
    }
    TbSet* s = tp_set();
    const float ax = lx + lw + 30, aw = 380, bx = ax + aw + 30, bw = px0 + pw - 24 - bx, h = 38, g = 7;
    if (!s) {
        text_wrap(F_BODY, ax, ly + 20, bw + aw, C->muted, 255, "Choose + Add a Pokémon at the left.", 1);
        return;
    }
    const TbSpecies* sp = tp_species_of(p, s->species);
    float y = ly;
    tp_row(I_TB_F, TF_SPECIES, ax, &y, aw, h, g, "Pokémon", tp_sname(p, s->species), 0);
    char nick[48];
    tb_nick_utf8(s, nick, sizeof nick);
    tp_row(I_TB_F, TF_NICK, ax, &y, aw, h, g, "Nickname", nick[0] ? nick : "(none)", 0);
    tp_row(I_TB_F, TF_ITEM, ax, &y, aw, h, g, "Held item", tp_iname(p, s->item), 0);
    const char* ab = "?";
    for (int a = 0; sp && a < sp->nab; a++) if (sp->ab[a].slot == s->ability) ab = sp->ab[a].name;
    snprintf(v, sizeof v, "%s%s", ab, s->ability == 2 ? " (hidden)" : "");
    tp_row(I_TB_F, TF_ABILITY, ax, &y, aw, h, g, "Ability", v, 1);
    tp_row(I_TB_F, TF_NATURE, ax, &y, aw, h, g, "Nature", tb_nature_label(s->nature, v, sizeof v), 1);
    char gs[2];
    const int ng = tb_genders(sp ? sp->gender : 255, gs);
    tp_row(I_TB_F, TF_GENDER, ax, &y, aw, h, g, "Gender", !ng ? "Genderless" : s->gender == 'F' ? "Female" : "Male", ng > 1);
    const char* ball = "?";
    for (int b = 0; b < tp.nballs; b++) if (tp.balls[b].id == s->ball) ball = tp.balls[b].name;
    tp_row(I_TB_F, TF_BALL, ax, &y, aw, h, g, "Ball", ball, 1);
    snprintf(v, sizeof v, "%d", s->friendship);
    tp_row(I_TB_F, TF_FRIEND, ax, &y, aw, h, g, "Friendship", v, 1);
    check(I_TB_F, TF_SHINY, ax + 4, y + 6, "Shiny", s->shiny);
    /* its moves, and what it comes to */
    float qy = ly;
    text(F_TINY, bx, qy - 22 + 6, C->title, 255, LEFT, "MOVES");
    for (int m = 0; m < 4; m++) {
        const int mv = s->moves[m];
        const char* how = mv ? tb_learns(&tp, p->gen, 0, s->species, mv) : "";
        if (mv && !how) how = tb_learns(&tp, p->gen, 1, s->species, mv);
        snprintf(v, sizeof v, "%s%s", tp_mname(p, mv), mv && !how ? " (can't learn)" : "");
        tp_row(I_TB_F, TF_MOVE + m, bx, &qy, bw, h, g, NULL, v, 0);
    }
    qy += 6;
    int st[6], base[6] = {0};
    for (int i = 0; sp && i < 6; i++) base[i] = sp->stats[i];
    tb_stats(base, s, r.level, st);
    snprintf(v, sizeof v, "At level %d: %d HP · %d Atk · %d Def · %d SpA · %d SpD · %d Spe", r.level, st[0], st[1], st[2], st[3], st[4], st[5]);
    text_wrap(F_TINY, bx, qy, bw, C->label, 255, v, 1);
    {   /* Hidden Power: the type to look through, the spread to apply (the type's own are listed) */
        const int ty = tp_hp_type_of(p, s), fx = tp_hp_fixed(p);
        const char* hp_type; int hp_power;
        tb_hidden_power_fixed(s->ivs, fx, &hp_type, &hp_power);
        static int16_t spreads[4 * TB_HP_MAX][6];
        int n, grp = 0;
        const int at = tp_hp_list(p, s, spreads, &n, &grp);
        snprintf(v, sizeof v, "%s%s", tb_hp_type_name(ty), strcmp(tb_hp_type_name(ty), hp_type) ? " (look)" : "");
        tp_value(I_TB_F, TF_HPTYPE, bx, qy + 38, bw * 0.4f - 4, 36, "HP", v, 1);
        if (at >= 0) snprintf(v, sizeof v, "%d/%d/%d/%d/%d/%d", s->ivs[0], s->ivs[1], s->ivs[2], s->ivs[3], s->ivs[4], s->ivs[5]);
        else snprintf(v, sizeof v, "%s", tp_hp_browse >= 0 ? "Choose a spread" : "Custom");
        tp_value(I_TB_F, TF_HPSPREAD, bx + bw * 0.4f + 4, qy + 38, bw * 0.6f - 4, 36, NULL, v, 1);
        snprintf(v, sizeof v, "Hidden Power %s, %d%s%s · %s%s%s", hp_type, hp_power, at >= 0 ? " · " : "", at >= 0 ? TB_HP_GROUPS[grp] : "", sp ? sp->types[0] : "", sp && sp->types[1][0] ? " / " : "", sp ? sp->types[1] : "");
        text(F_TINY, bx, qy + 80, C->muted, 255, LEFT, v);
    }
    qy += 104;
    if (!tp_virtual) {
        button(I_TB_F, TF_UP, bx, qy, 150, 40, "Lead earlier", tp_slot > 0);
        button(I_TB_F, TF_REMOVE, bx + 160, qy, 120, 40, "Remove", 1);
    }
    /* EVs and IVs, across */
    const float ey = py0 + ph - 104;
    const float cw = (pw - 48 - 60) / 6;
    int total = 0;
    for (int i = 0; i < 6; i++) total += s->evs[i];
    snprintf(v, sizeof v, "EVs (%d of 510)", total);
    tp_six(lx, ey, cw, v, TF_EV, s->evs);
    tp_six(lx, ey + 62, cw, "IVs", TF_IV, s->ivs);
}

/* ---------------------------------------------------------------- dialogs and the picker
 * Opening and closing the dialogs (the focus goes back to where it was), and the picker's list: species, moves or
 * items to choose from, searchable, made when it opens or the search changes. */

/* tb_learns (a linear search) once per move before the sort, not twice per comparison: tp_pick_learns[move id] */
static unsigned char tp_pick_learns[4096];
static int tp_pick_name_cmp(const void* a, const void* b)
{
    const TbParty* p = tp_edit();
    const int x = *(const int*)a, y = *(const int*)b;
    if (!x || !y) return !y - !x;   /* (none first) */
    if (tp_pick_kind == TPK_MOVE) {   /* the ones it learns first */
        const int lx = tp_pick_learns[x & 4095], ly = tp_pick_learns[y & 4095];
        if (lx != ly) return ly - lx;
        return strcasecmp(tp_mname(p, x), tp_mname(p, y));
    }
    return strcasecmp(tp_pick_kind == TPK_SPECIES ? tp_sname(p, x) : tp_iname(p, x), tp_pick_kind == TPK_SPECIES ? tp_sname(p, y) : tp_iname(p, y));
}
static void tp_pick_make(void)
{
    const TbParty* p = tp_edit();
    const TbGen* g = p ? tb_gen(&tp, p->gen) : NULL;
    free(tp_pick_list);
    tp_pick_list = NULL;
    tp_pick_n = 0;
    if (!g) return;
    const TbGen* fairy = &tp.g[TB_GFAIRY];
    tp_pick_list = malloc(sizeof(int) * (size_t)(g->nsp + g->nmv + g->nit + fairy->nmv + 2));
    if (!tp_pick_list) return;
    if (tp_pick_kind == TPK_SPECIES) {
        for (int i = 0; i < g->nsp; i++)
            if (tb_valid_species(g->sp[i].id, p->gen) && se_match(g->sp[i].name, tp_pick_query)) tp_pick_list[tp_pick_n++] = g->sp[i].id;
    } else if (tp_pick_kind == TPK_MOVE) {
        if (!tp_pick_query[0]) tp_pick_list[tp_pick_n++] = 0;
        for (int i = 0; i < g->nmv; i++) if (g->mv[i].id <= tb_last_move(p->gen) && se_match(g->mv[i].name, tp_pick_query)) tp_pick_list[tp_pick_n++] = g->mv[i].id;
        for (int i = 0; fairy->present && i < fairy->nmv; i++)   /* the Fairy type's (they play in a room with Gen 6 types) */
            if (g->mv_index[fairy->mv[i].id] < 0 && se_match(fairy->mv[i].name, tp_pick_query)) tp_pick_list[tp_pick_n++] = fairy->mv[i].id;
    } else {
        if (!tp_pick_query[0]) tp_pick_list[tp_pick_n++] = 0;
        for (int i = 0; i < g->nit; i++) if (se_match(g->it[i].name, tp_pick_query)) tp_pick_list[tp_pick_n++] = g->it[i].id;
    }
    if (tp_pick_kind == TPK_MOVE) {
        const TbSet* ps = tp_set();
        for (int i = 0; i < tp_pick_n; i++) {
            const int m = tp_pick_list[i];
            if (m) tp_pick_learns[m & 4095] = ps && tb_learns(&tp, p->gen, 1, ps->species, m) != NULL;
        }
    }
    qsort(tp_pick_list, (size_t)tp_pick_n, sizeof(int), tp_pick_name_cmp);
    if (tp_pick_sel >= tp_pick_n) tp_pick_sel = tp_pick_n ? tp_pick_n - 1 : 0;
}

static void tp_open(int level)
{
    tp_focus_back[tp_modal % 6] = focus[page];
    tp_modal = level;
    focus[page] = 0;
    focused_kind = -1;
}
static void tp_close(void)
{
    if (!tp_modal) return;
    if (tp_virtual && tp_modal == 1) { tp_virtual = 0; tp_modal = 0; focus[page] = tp_focus_back[0]; focused_kind = -1; return; }   /* (the Pokémon page's edit: B leaves it) */
    const int back = tp_modal == 2;   /* (the picker goes back to the editor, any other dialog to the tab) */
    tp_modal = back;
    focus[page] = tp_focus_back[back];
    focused_kind = -1;
    if (!tp_modal) tp_save();
}

static void tp_pick_open(int kind, int slot)
{
    const TbSet* s = tp_set();
    if (!s && kind != TPK_SPECIES) return;
    tp_pick_kind = kind; tp_pick_slot = slot; tp_pick_sel = tp_pick_first = 0; tp_pick_query[0] = 0;
    tp_pick_make();
    const int now = !s ? -1 : kind == TPK_SPECIES ? s->species : kind == TPK_MOVE ? s->moves[slot] : s->item;
    tp_open(2);
    for (int i = 0; i < tp_pick_n; i++) if (tp_pick_list[i] == now) { tp_pick_sel = i; tp_pick_first = i > 3 ? i - 3 : 0; focus[page] = 1 + (i - tp_pick_first); }
}

/* one row of the picker: its picture or name, and what it comes to at the right */
static void tp_pick_row(int i, float ry, float lx, float lw)
{
    const TbParty* p = tp_edit();
    const TbSet* s = tp_set();
    const int id = tp_pick_list[i];
    char d[160];
    d[0] = 0;
    if (tp_pick_kind == TPK_SPECIES) {
        tp_sprite(p, id, lx + 10, ry + 1, 38);
        text(F_BODY, lx + 58, ry + 7, C->text, 255, LEFT, fit(F_BODY, tp_sname(p, id), lw - 330));
        const TbSpecies* sp = tp_species_of(p, id);
        if (sp) snprintf(d, sizeof d, "%s%s%s · %d %d %d %d %d %d", sp->types[0], sp->types[1][0] ? " / " : "", sp->types[1],
                         sp->stats[0], sp->stats[1], sp->stats[2], sp->stats[3], sp->stats[4], sp->stats[5]);
    } else if (tp_pick_kind == TPK_MOVE) {
        text(F_BODY, lx + 18, ry + 7, C->text, 255, LEFT, fit(F_BODY, tp_mname(p, id), lw - 360));
        const TbMove* m = tb_move(&tp, p->gen, id);
        const char* how = s && id ? tb_learns(&tp, p->gen, 1, s->species, id) : NULL;
        if (m) snprintf(d, sizeof d, "%s · %s · %s", m->type, m->cat, how ? how : "can't learn");
    } else {
        text(F_BODY, lx + 18, ry + 7, C->text, 255, LEFT, fit(F_BODY, tp_iname(p, id), lw - 200));
        const TbItem* it = tb_item(&tp, p->gen, id);
        if (it && it->gen > 3) snprintf(d, sizeof d, "Generation %d", it->gen);
    }
    text(F_TINY, lx + lw - 18, ry + 11, C->muted, 255, RIGHT, fit(F_TINY, d, 320));
}

static void tp_draw_picker(void)
{
    static const char* const T[3] = {"Choose a Pokémon", "Choose a move", "Choose a held item"};
    if (focused_kind == I_TB_PICK) tp_pick_sel = focused_arg;
    picker(600, T[tp_pick_kind], I_TB_PSEARCH, tp_pick_query, I_TB_PICK, &tp_pick_first, tp_pick_sel, tp_pick_n, tp_pick_row,
           "A  Choose     -  Search     B  Cancel");
}

/* ---------------------------------------------------------------- drawing: the other dialogs
 * A party's menu, a format's rules, the Showdown files to import; draw_modal picks the one that is open. */
static void tp_draw_menu(void)
{
    if (tp_party < 0 || tp_party >= tpo.n) { tp_close(); return; }
    const TbParty* p = &tpo.parties[tp_party];
    const float px0 = 400, py0 = 150, pw = 480, ph = 400;
    modal(px0, py0, pw, ph);
    text(F_LABEL, px0 + 28, py0 + 22, C->text, 255, LEFT, fit(F_LABEL, p->name, pw - 56));
    static const char* const B[5] = {"Battle with this party", "Edit", "Copy", "Save as Showdown's text", "Delete"};
    for (int i = 0; i < 5; i++) button(I_TB_MENU, i, px0 + 28, py0 + 70 + i * 62, pw - 56, 50, B[i], i != 0 || p->n == TB_PARTY);
}

static int tp_rule_value(const TbRules* r, int k)
{
    switch (k) {
    case TR_LEVEL: return r->level; case TR_BATTLE: return r->dbl; case TR_SIZE: return r->size; case TR_PREVIEW: return r->preview;
    case TR_POOL: return r->pool; case TR_SOULDEW: return r->soul_dew; case TR_SPECIES: return r->species_clause; case TR_ITEM: return r->item_clause;
    case TR_SLEEP: return r->sleep; case TR_FREEZE: return r->freeze; case TR_SELFKO: return r->self_ko; case TR_LASTMON: return r->last_mon;
    case TR_HIDEHP: return r->hide_hp; case TR_OHKO: return r->ohko; case TR_EVASION: return r->evasion; case TR_SMOGON: return r->smogon_bans;
    case TR_LEGAL: return r->legal;
    }
    return 0;
}
static void tp_draw_rules(void)
{
    const float px0 = 120, py0 = 84, pw = 1040, ph = 600;
    modal(px0, py0, pw, ph);
    TbRules* r = &tpo.custom[tpo.format];
    char t[120];
    snprintf(t, sizeof t, "%s's rules", TB_FORMAT_NAMES[tpo.format]);
    text(F_H2, px0 + 28, py0 + 20, C->text, 255, LEFT, t);
    static const char* const L[TR_RESET] = {"Level", "Battle", "Pokémon each", "Team preview", "Pokémon allowed", "Soul Dew", "Species clause",
        "Item clause", "Sleep clause", "Freeze clause", "Self-KO clause", "Last Pokémon", "Hide HP", "OHKO clause", "Evasion clause",
        "Smogon's bans", "Only legal Pokémon"};
    static const char* const POOL[4] = {"All", "No box legendaries", "No legendaries", "No Ubers"};
    static const char* const SLEEP[3] = {"Off", "Stadium's", "Smogon's"};
    const float cw = (pw - 56 - 40) / 2, h = 38, g = 8;
    for (int k = 0; k < TR_RESET; k++) {
        const float x = px0 + 28 + (k < 9 ? 0 : cw + 40), y = py0 + 80 + (k % 9) * (h + g);
        const int v = tp_rule_value(r, k);
        char s[64];
        if (k == TR_LEVEL || k == TR_SIZE) snprintf(s, sizeof s, "%d", v);
        else if (k == TR_BATTLE) snprintf(s, sizeof s, "%s", v ? "Double" : "Single");
        else if (k == TR_POOL) snprintf(s, sizeof s, "%s", POOL[v & 3]);
        else if (k == TR_SLEEP) snprintf(s, sizeof s, "%s", SLEEP[v % 3]);
        else snprintf(s, sizeof s, "%s", v ? "On" : "Off");
        tp_value(I_TB_RULE, k, x, y, cw, h, L[k], s, 1);
    }
    button(I_TB_RULE, TR_RESET, px0 + 28, py0 + ph - 70, 300, 44, "Back to the format's rules", 1);
    button(I_TB_RULE, TR_N, px0 + pw - 28 - 120, py0 + ph - 70, 120, 44, "Done", 1);
}

static void tp_draw_files(void)
{
    const float px0 = 300, py0 = 110, pw = 680, ph = 540;
    modal(px0, py0, pw, ph);
    text(F_H2, px0 + 28, py0 + 20, C->text, 255, LEFT, "Import Showdown's text");
    text_wrap(F_TINY, px0 + 28, py0 + 62, pw - 56, C->muted, 255, "Files in switch/orre-launcher/battle/teams on the SD card (a .txt of a team, as Showdown exports it).", 1);
    const float lx = px0 + 28, ly = py0 + 100, lw = pw - 56, lh = ph - 160, rh = 42;
    group_box(lx, ly, lw, lh);
    const int rows = list_fit(lh, rh);
    static int first;
    list_follow_p(I_TB_FILE, &first, focused_arg, rows, tp_nfiles, 0);
    LIST_EACH(i, first, rows, tp_nfiles) {
        const float ry = list_row(I_TB_FILE, i, lx, ly, lw, rh, i, first, 0, 1);
        text(F_BODY, lx + 18, ry + 8, C->text, 255, LEFT, fit(F_BODY, tp_files[i], lw - 36));
    }
    if (!tp_nfiles) text_wrap(F_BODY, lx + 18, ly + 18, lw - 36, C->muted, 255, "No .txt files there yet.", 1);
    text(F_TINY, px0 + 28, py0 + ph - 40, C->muted, 255, LEFT, "A  Import     B  Back");
}

/* the dialog that is open, over the tab (draw_online, after the tab) */
static void tp_draw_modal(void)
{
    if (!tp_modal) return;
    nitems = 0;   /* (only the dialog's items take the focus) */
    if (tp_modal == 1 || tp_modal == 2) tp_draw_editor();
    if (tp_modal == 2) { nitems = 0; tp_draw_picker(); }
    if (tp_modal == 3) tp_draw_menu();
    if (tp_modal == 4) tp_draw_rules();
    if (tp_modal == 5) tp_draw_files();
}

/* ---------------------------------------------------------------- doing things
 * A or a tap (tp_activate), left and right (tp_direction), B, -, and the answer to Delete; the steps below change a
 * setting, a rule or a field of the Pokémon being edited. */

static void tp_step_settings(int field, int dir)
{
    TbRules* c = &tpo.custom[tpo.format];
    switch (field) {
    case RS_FORMAT: tpo.format = (tpo.format + dir + TBF_N) % TBF_N; break;
    case RS_BEST: break;   /* (one battle only: swonline.c room_from) */
    case RS_RULES: {
        int opts[4], n = 0, at = 0;
        for (int g = 3; g <= 7; g++) {
            if (g == 5) continue;
            TbRules t = {0}; t.rules = g; t.fairy = 0;
            char f[320];
            if (g == 3 || tp_packs_file(&t, f, sizeof f) == 1) { if (g == tpo.rules) at = n; opts[n++] = g; }
        }
        const int before = tpo.rules;
        tpo.rules = opts[(at + dir + n) % n];
        if (tpo.rules >= 6 && before < 6) tpo.fairy = 1;   /* (online-page.js: X and Y's rules have the Gen 6 types) */
        else if (tpo.rules < 6 && before >= 6) tpo.fairy = 0;
        if (n == 1) say("Later battle rules need their files on the SD card: switch-port/sd-extras.js makes them on a PC.");
        break;
    }
    case RS_FAIRY: {
        TbRules t = {0}; t.rules = tpo.rules; t.fairy = !tpo.fairy;
        char f[320];
        if (t.fairy && tp_packs_file(&t, f, sizeof f) < 0) { say("Gen 6 types need %s on the SD card: switch-port/sd-extras.js makes it.", strrchr(f, '/') + 1); return; }
        tpo.fairy = !tpo.fairy;
        break;
    }
    case RS_LEVEL: tpo.level = tpo.level == 50 ? 100 : 50; break;
    case RS_SIZE: tpo.size = tpo.size == 6 ? 3 : 6; break;
    case RS_TURN: case RS_BATTLE: {
        const int* list = field == RS_TURN ? TB_TURN_TIMES : TB_BATTLE_TIMES;
        int* v = tpo.format == TBF_CASUAL ? (field == RS_TURN ? &tpo.turn : &tpo.battle) : (field == RS_TURN ? &c->turn : &c->battle);
        int i = 0;
        for (int k = 0; k < 8; k++) if (list[k] == *v) i = k;
        *v = list[(i + dir + 8) % 8];
        break;
    }
    case RS_PICK: {
        int i = 0;
        for (int k = 0; k < 8; k++) if (TB_PICK_TIMES[k] == c->pick) i = k;
        c->pick = TB_PICK_TIMES[(i + dir + 8) % 8];
        break;
    }
    case RS_LISTED: tpo.listed = !tpo.listed; break;
    case RS_CROSS: tpo.crossplay = !tpo.crossplay; break;
    case RS_CUSTOM: tp_open(4); return;
    default: return;
    }
    tp_changed();
    tp_save();
}

static void tp_step_rule(int k, int dir)
{
    TbRules* r = &tpo.custom[tpo.format];
    switch (k) {
    case TR_LEVEL: r->level = r->level == 50 ? 100 : 50; break;
    case TR_BATTLE: r->dbl = !r->dbl; break;
    case TR_SIZE: {
        static const int S[2][3] = {{3, 6, 6}, {4, 6, 6}};
        const int n = 2, i = r->size == S[r->dbl][0] ? 0 : 1;
        r->size = S[r->dbl][(i + dir + n) % n];
        break;
    }
    case TR_POOL: r->pool = (r->pool + dir + 4) % 4; break;
    case TR_SLEEP: r->sleep = (r->sleep + dir + 3) % 3; break;
    case TR_PREVIEW: r->preview = !r->preview; break;
    case TR_SOULDEW: r->soul_dew = !r->soul_dew; break;
    case TR_SPECIES: r->species_clause = !r->species_clause; break;
    case TR_ITEM: r->item_clause = !r->item_clause; break;
    case TR_FREEZE: r->freeze = !r->freeze; break;
    case TR_SELFKO: r->self_ko = !r->self_ko; break;
    case TR_LASTMON: r->last_mon = !r->last_mon; break;
    case TR_HIDEHP: r->hide_hp = !r->hide_hp; break;
    case TR_OHKO: r->ohko = !r->ohko; break;
    case TR_EVASION: r->evasion = !r->evasion; break;
    case TR_SMOGON: r->smogon_bans = !r->smogon_bans; break;
    case TR_LEGAL: r->legal = !r->legal; break;
    case TR_RESET: { const int turn = r->turn, battle = r->battle, pick = r->pick; tb_format_base(tpo.format, r); r->turn = turn; r->battle = battle; r->pick = pick; break; }
    case TR_N: tp_close(); return;
    }
    r->format = tpo.format;
    const int rules = r->rules, fairy = r->fairy;
    tb_rules_normalize(r);
    r->rules = rules; r->fairy = fairy;   /* (the room's own, tb_room_rules) */
    tp_changed();
}

/* Hidden Power's IV spreads (team-builder.js: a type to look through, then a spread to apply; looking never changes the IVs) */
static int tp_hp_browse = -1;      /* the type looked at, -1 the set's own */
static const TbSet* tp_hp_for;
static int tp_hp_fixed(const TbParty* p)
{
    TbRules r;
    tp_room_rules(&r);
    return r.rules >= 6 || (p->gen >= 6 && r.rules < p->gen);
}
static int tp_hp_type_of(const TbParty* p, const TbSet* s)
{
    if (tp_hp_for != s) { tp_hp_for = s; tp_hp_browse = -1; }
    if (tp_hp_browse >= 0) return tp_hp_browse;
    const char* t; int pw;
    tb_hidden_power_fixed(s->ivs, tp_hp_fixed(p), &t, &pw);
    for (int i = 0; i < 16; i++) if (!strcmp(tb_hp_type_name(i), t)) return i;
    return 0;
}
/* all of the type's spreads, the four groups one after the other (*count of them); the index of the one the set has (-1: none) */
static int tp_hp_list(const TbParty* p, const TbSet* s, int16_t out[4 * TB_HP_MAX][6], int* count, int* group)
{
    int n = 0, at = -1;
    for (int g = 0; g < TB_HP_GROUP_N; g++) {
        const int k = tb_hp_spreads(tb_hp_type_name(tp_hp_type_of(p, s)), tp_hp_fixed(p), g, &out[n]);
        for (int i = 0; i < k; i++) if (at < 0 && !memcmp(out[n + i], s->ivs, sizeof s->ivs)) { at = n + i; if (group) *group = g; }
        n += k;
    }
    *count = n;
    return at;
}

/* a set changed: kept to what the game takes (team-sets.js normalizeSet) */
static void tp_set_done(void)
{
    tp_hp_browse = -1;
    TbParty* p = tp_edit();
    TbSet* s = tp_set();
    if (p && s) tb_clean_set(s, p->gen);
    tp_changed();
}

static int tp_step_field(int f, int dir)
{
    TbParty* p = tp_edit();
    if (!p) return 0;
    if (f == TF_LEVEL) { tp_vlevel = (tp_vlevel - 1 + dir + 100) % 100 + 1; return 1; }
    if (f == TF_GEN && !tp_virtual) {
        int opts[4], n = 0, at = 0;
        for (int g = 3; g <= 7; g++) if (g != 5 && tb_gen(&tp, g)) { if (g == p->gen) at = n; opts[n++] = g; }
        const int to = opts[(at + dir + n) % n];
        if (to < p->gen) {   /* (what the lower generation hasn't goes: parties.js normalizeParty) */
            int kept = 0;
            for (int i = 0; i < p->n; i++) if (tb_valid_species(p->sets[i].species, to)) { p->sets[kept] = p->sets[i]; tb_clean_set(&p->sets[kept], to); kept++; }
            if (kept < p->n) say("%d Pokémon of a later generation left the party.", p->n - kept);
            p->n = kept;
            if (tp_slot >= p->n) tp_slot = p->n ? p->n - 1 : 0;
        }
        p->gen = to;
        tp_changed();
        return 1;
    }
    TbSet* s = tp_set();
    if (!s) return 0;
    const TbSpecies* sp = tp_species_of(p, s->species);
    switch (f) {
    case TF_ABILITY: {
        int slots[3], n = 0, at = 0;
        for (int a = 0; sp && a < sp->nab; a++) if (sp->ab[a].slot < 2 || p->gen >= 6) { if (sp->ab[a].slot == s->ability) at = n; slots[n++] = sp->ab[a].slot; }
        if (n) s->ability = (int16_t)slots[(at + dir + n) % n];
        break;
    }
    case TF_NATURE: s->nature = (int16_t)((s->nature + dir + 25) % 25); break;
    case TF_GENDER: {
        char gs[2];
        const int n = tb_genders(sp ? sp->gender : 255, gs);
        if (n > 1) s->gender = s->gender == 'F' ? 'M' : 'F';
        break;
    }
    case TF_BALL: {
        int at = 0;
        for (int b = 0; b < tp.nballs; b++) if (tp.balls[b].id == s->ball) at = b;
        if (tp.nballs) s->ball = (int16_t)tp.balls[(at + dir + tp.nballs) % tp.nballs].id;
        break;
    }
    case TF_HPTYPE: tp_hp_browse = (tp_hp_type_of(p, s) + dir + 16) % 16; return 1;   /* (looking: the IVs stay) */
    case TF_HPSPREAD: {
        static int16_t spreads[4 * TB_HP_MAX][6];
        int n;
        const int at = tp_hp_list(p, s, spreads, &n, NULL);
        if (n < 1) return 1;
        memcpy(s->ivs, spreads[at < 0 ? (dir > 0 ? 0 : n - 1) : (at + dir + n) % n], sizeof s->ivs);
        break;
    }
    case TF_FRIEND: s->friendship = (int16_t)(((s->friendship + dir * 5) % 256 + 256) % 256); break;
    default:
        if (f >= TF_EV && f < TF_EV + 6) { int e = s->evs[f - TF_EV] + dir * 4; s->evs[f - TF_EV] = (int16_t)(e < 0 ? 252 : e > 252 ? 0 : e); break; }
        if (f >= TF_IV && f < TF_IV + 6) { s->ivs[f - TF_IV] = (int16_t)((s->ivs[f - TF_IV] + dir + 32) % 32); break; }
        return 0;
    }
    tp_set_done();
    return 1;
}

static void tp_field(int f)
{
    TbParty* p = tp_edit();
    if (!p) return;
    TbSet* s = tp_set();
    char typed[64];
    int n;
    switch (f) {
    case TF_DONE: if (tp_virtual) pk_save_edit(); else tp_close(); return;
    case TF_LEVEL: if (se_number("Level (1 to 100)", tp_vlevel, 100, &n) && n >= 1) tp_vlevel = n; return;
    case TF_NAME:
        if (!tp_virtual && keyboard("Party name", NULL, "Its name", p->name, 24, typed, sizeof typed)) { snprintf(p->name, sizeof p->name, "%s", typed); tp_changed(); }
        return;
    case TF_GEN: if (!tp_virtual) tp_step_field(f, 1); return;
    case TF_SPECIES: tp_pick_open(TPK_SPECIES, 0); return;
    case TF_ITEM: tp_pick_open(TPK_ITEM, 0); return;
    }
    if (!s) return;
    switch (f) {
    case TF_NICK: {
        char now[48];
        tb_nick_utf8(s, now, sizeof now);
        if (!keyboard("Nickname", "Up to 10 letters. Empty: the Pokémon's own name.", "Nickname", now, 10, typed, sizeof typed)) {
            if (now[0]) { tb_nick_set(s, ""); tp_set_done(); }   /* (an emptied keyboard: no nickname) */
            return;
        }
        tb_nick_set(s, typed);
        tp_set_done();
        return;
    }
    case TF_SHINY: s->shiny = !s->shiny; tp_set_done(); return;
    case TF_FRIEND: if (se_number("Friendship (0 to 255)", s->friendship, 255, &n)) { s->friendship = (int16_t)n; tp_set_done(); } return;
    case TF_UP:
        if (tp_slot > 0) { const TbSet t = p->sets[tp_slot - 1]; p->sets[tp_slot - 1] = p->sets[tp_slot]; p->sets[tp_slot] = t; tp_slot--; tp_changed(); }
        return;
    case TF_REMOVE:
        memmove(&p->sets[tp_slot], &p->sets[tp_slot + 1], (size_t)(p->n - tp_slot - 1) * sizeof p->sets[0]);
        p->n--;
        if (tp_slot >= p->n && tp_slot) tp_slot--;
        tp_changed();
        return;
    case TF_ABILITY: case TF_NATURE: case TF_GENDER: case TF_BALL: case TF_HPTYPE: case TF_HPSPREAD: tp_step_field(f, 1); return;
    }
    if (f >= TF_MOVE && f < TF_MOVE + 4) tp_pick_open(TPK_MOVE, f - TF_MOVE);
    else if (f >= TF_EV && f < TF_IV + 6) {
        const int ev = f < TF_IV, i = ev ? f - TF_EV : f - TF_IV;
        char h[48];
        snprintf(h, sizeof h, "%s %s (0 to %d)", ev ? "EV" : "IV", TB_STAT_NAMES[i], ev ? 252 : 31);
        if (!se_number(h, ev ? s->evs[i] : s->ivs[i], ev ? 252 : 31, &n)) return;
        if (ev) {   /* (510 in all: what's over comes off this one) */
            int others = 0;
            for (int k = 0; k < 6; k++) if (k != i) others += s->evs[k];
            if (n > 510 - others) { n = 510 - others; say("510 EVs in all: this one gets %d.", n); }
            s->evs[i] = (int16_t)n;
        } else s->ivs[i] = (int16_t)n;
        tp_set_done();
    }
}

static void tp_picked(int id)
{
    TbParty* p = tp_edit();
    if (!p) return;
    if (tp_pick_kind == TPK_SPECIES) {
        if (tp_slot >= p->n) {   /* a new one */
            if (p->n >= TB_PARTY) return;
            tp_slot = p->n++;
            tb_default_set(&p->sets[tp_slot], id);
            /* its moves: the last four it learns by level up to 50, as the game's own Pokémon of that level know them */
            const TbSpecies* sp = tp_species_of(p, id);
            int16_t* mv = p->sets[tp_slot].moves;
            for (int i = 0; sp && i < sp->nlearn; i++) if (sp->learn[i].how && !strncmp(sp->learn[i].how, "Lv ", 3) && atoi(sp->learn[i].how + 3) <= 50) {
                int dup = 0;
                for (int j = 0; j < 4; j++) dup |= mv[j] == sp->learn[i].move;
                if (dup) continue;
                memmove(mv, mv + 1, 3 * sizeof *mv);   /* (the oldest goes) */
                mv[3] = sp->learn[i].move;
            }
            int k = 0;
            for (int j = 0; j < 4; j++) if (mv[j]) mv[k++] = mv[j];
            while (k < 4) mv[k++] = 0;
            char gs[2];
            if (tb_genders(sp ? sp->gender : 255, gs)) p->sets[tp_slot].gender = gs[0];
        } else {
            TbSet* s = &p->sets[tp_slot];
            const TbSet was = *s;
            tb_default_set(s, id);
            s->item = was.item; s->nature = was.nature; s->ball = was.ball; s->shiny = was.shiny; s->friendship = was.friendship;
            memcpy(s->evs, was.evs, sizeof s->evs); memcpy(s->ivs, was.ivs, sizeof s->ivs);
            for (int m = 0; m < 4; m++) if (tb_learns(&tp, p->gen, 1, id, was.moves[m])) s->moves[m] = was.moves[m];
            const TbSpecies* sp = tp_species_of(p, id);
            char gs[2];
            const int ng = tb_genders(sp ? sp->gender : 255, gs);
            s->gender = ng == 2 && (was.gender == 'M' || was.gender == 'F') ? was.gender : ng ? gs[0] : 0;
        }
    } else if (tp_pick_kind == TPK_MOVE) {
        TbSet* s = tp_set();
        if (!s) return;
        for (int m = 0; m < 4; m++) if (id && m != tp_pick_slot && s->moves[m] == id) { say("It knows that move already."); return; }
        s->moves[tp_pick_slot] = (int16_t)id;
    } else {
        TbSet* s = tp_set();
        if (!s) return;
        s->item = (int16_t)id;
    }
    tp_set_done();
    tp_close();
}

static void tp_menu(int i)
{
    const int at = tp_party;
    if (at < 0 || at >= tpo.n) { tp_close(); return; }
    tp_close();
    switch (i) {
    case 0: snprintf(tpo.selected, sizeof tpo.selected, "%s", tpo.parties[at].id); tp_changed(); tp_save(); say("You battle with %s.", tpo.parties[at].name); break;
    case 1: tp_party = at; tp_slot = 0; tp_open(1); break;
    case 2:
        if (tpo.n >= TB_MAX_PARTIES) { say("32 parties is the most: delete one first."); break; }
        tpo.parties[tpo.n] = tpo.parties[at];
        tb_new_party_id(&tpo, tpo.parties[tpo.n].id, sizeof tpo.parties[tpo.n].id);
        snprintf(tpo.parties[tpo.n].name, sizeof tpo.parties[tpo.n].name, "%.19s copy", tpo.parties[at].name);
        tpo.n++;
        tp_changed(); tp_save();
        say("Copied.");
        break;
    case 3: tp_export(at); break;
    case 4: tp_party = at; asking = "Delete this party? It can't be brought back."; asking_kind = I_TB_MENU; break;
    }
}

/* A or a tap on one of the tab's items; 1 when it was the tab's */
static int tp_activate(int kind, int arg, int dir)
{
    switch (kind) {
    case I_TB_PARTY:
        if (!arg) {
            char b[300]; const char* no = tp_story_blocked(3, b, sizeof b);
            if (no) { say("%s", no); return 1; }
            snprintf(tpo.selected, sizeof tpo.selected, TB_STORY); tp_changed(); tp_save();
            say("You battle with your Story party: %d Pokémon from your save.", tps.n);
        } else if (arg - 1 < tpo.n) { tp_party = arg - 1; tp_open(3); }
        return 1;
    case I_TB_PBTN:
        if (arg == 0) { tp_new_party(); tp_open(1); tp_pick_open(TPK_SPECIES, 0); }
        else { tp_files_list(); tp_open(5); }
        return 1;
    case I_TB_SET: tp_step_settings(arg, dir); return 1;
    case I_TB_F: tp_field(arg); return 1;
    case I_TB_SLOT: {
        TbParty* p = tp_edit();
        if (!p || tp_virtual) return 1;
        if (arg < p->n) tp_slot = arg;
        else if (p->n < TB_PARTY) { tp_slot = p->n; tp_pick_open(TPK_SPECIES, 0); }
        return 1;
    }
    case I_TB_PICK: if (arg < tp_pick_n) tp_picked(tp_pick_list[arg]); return 1;
    case I_TB_PSEARCH: {
        char s[48];
        keyboard("Search", NULL, "A name, or part of one", tp_pick_query, 30, s, sizeof s);
        snprintf(tp_pick_query, sizeof tp_pick_query, "%s", s);
        tp_pick_sel = tp_pick_first = 0;
        tp_pick_make();
        return 1;
    }
    case I_TB_MENU: tp_menu(arg); return 1;
    case I_TB_RULE: tp_step_rule(arg, dir); return 1;
    case I_TB_FILE: { const int f = arg; tp_close(); tp_import(f); return 1; }
    }
    return 0;
}

/* left or right on the tab's item: 1 when it changed something */
static int tp_direction(int dir)
{
    if (focused_kind == I_TB_SET && focused_arg != RS_CUSTOM) { tp_step_settings(focused_arg, dir); return 1; }
    if (focused_kind == I_TB_F && tp_step_field(focused_arg, dir)) return 1;
    if (focused_kind == I_TB_RULE && focused_arg < TR_RESET) { tp_step_rule(focused_arg, dir); return 1; }
    return 0;
}

/* B: a dialog closes */
static int tp_back(void)
{
    if (!tp_modal) return 0;
    tp_close();
    return 1;
}

/* -: the picker's search */
static int tp_minus(void)
{
    if (tp_modal != 2) return 0;
    tp_activate(I_TB_PSEARCH, 0, 1);
    return 1;
}

/* the question's yes (Delete) */
static void tp_answer(void) { tp_delete_party(tp_party); say("Deleted."); }
