/* The Randomizer tab's "Your save" rows (the PC's index.html randomizer-save, renderer.js renderRandomizer): what the save on
 * the memory card is, the settings applied to it (or taken out of it), and its spoiler list, a dialog over the Settings.
 * The save's part is teambuild.c's (tb_run_read, tb_card_apply_run), the log is the game's (COLO_RANDOMIZER_LOG, env_save).
 * One translation unit with launcher.c, after pokepage.h: its save helpers, pkedit.h's battle data (the names). */

#define RZ_LOG gpath("/randomizer-spoiler.txt")

/* ---------------------------------------------------------------- the save's run, and the one the settings make */
static struct { const LGameCtx* of; int known, exists; TbRun run; unsigned opens, changes; } rz_save;
static char rz_problem[420];   /* why the last apply changed nothing: too long for a toast, shown under Your save */

/* why: read once for each visit and after each write to the card (as pk_read_as), never each frame */
static const TbRun* rz_save_run(int* exists)
{
    if (!rz_save.known || rz_save.of != gm || rz_save.opens != pk_opens || rz_save.changes != card_changes) {
        char path[460];
        save_dat_path(path, sizeof path);
        rz_save.of = gm; rz_save.known = 1; rz_save.opens = pk_opens; rz_save.changes = card_changes;
        if (!bl_run(path, this_xd(), &rz_save.exists, &rz_save.run)) rz_save.exists = tb_run_read(path, this_xd(), &rz_save.run);
    }
    if (exists) *exists = rz_save.exists;
    return &rz_save.run;
}
/* a page is arrived at (launcher.c go): the save may be another one now (a slot chosen) */
static void rz_forget(void) { rz_save.known = 0; rz_problem[0] = 0; }

/* the run a New Game would take (options 0: the normal game). Asked each frame: made again only when a row or the seed changed
 * (a later generation looks for its file on the SD card) */
static const TbRun* rz_planned(void)
{
    static TbRun run;
    static uint32_t made_of;
    if (made_of == choices_stamp()) return &run;
    unsigned options = 0, gens = 0;
    memset(&run, 0, sizeof run);
    if (row_on("randomizer") && rand_run(&options, &gens)) {
        run.seed = (uint32_t)strtoul(rand_seed, NULL, 16);
        run.options = (int)options; run.gens = (int)gens;
    }
    made_of = choices_stamp();
    return &run;
}
/* the same run (randomizer.js runsEqual: how Similar strength picks, 512 and 1024, isn't the player's to choose) */
static int rz_same(const TbRun* a, const TbRun* b)
{
    if (!a->options || !b->options) return !a->options && !b->options;
    return a->seed == b->seed && !((a->options ^ b->options) & ~(512 | 1024)) && a->gens == b->gens;
}
static int rz_can_apply(void)
{
    int exists;
    const TbRun* run = rz_save_run(&exists);
    return exists && !rz_same(run, rz_planned());
}
/* a run in one line (randomizer.js runSummary) */
static void rz_summary(const TbRun* r, char* out, size_t n)
{
    static const struct { int bit; const char* name; } OPT[] = {{1, "Starters"}, {2, "Shadow Pokémon"}, {4, "Trainers' Pokémon"}, {8, "Gifts"},
        {16, "Similar strength"}, {32, "No legendaries"}, {128, "No repeats"}, {256, "First forms only"},
        {2048, "Item boxes through Gen 3"}, {4096, "Item boxes through Gen 4"}, {8192, "Item boxes through Gen 6"}, {64, "Pokémon packs"}};
    if (!r->options) { snprintf(out, n, "%s", TR("Normal game")); return; }
    size_t k = (size_t)snprintf(out, n, TRF("Seed %08X"), (unsigned)r->seed);
    const char* sep = " · ";
    for (size_t i = 0; i < sizeof OPT / sizeof *OPT && k < n; i++)
        if (r->options & OPT[i].bit) { k += (size_t)snprintf(out + k, n - k, "%s%s", sep, OPT[i].bit == 1 && this_xd() ? TR("Starter") : TR(OPT[i].name)); sep = ", "; }
    sep = " · ";
    for (int g = 0; g < 7 && k < n; g++)
        if (r->gens >> g & 1) { k += (size_t)snprintf(out + k, n - k, "%s", sep); if (k < n) k += (size_t)snprintf(out + k, n - k, TRF("Gen %d"), g + 1); sep = ", "; }
}

/* ---------------------------------------------------------------- the rows (row_shown, own_note, change_row) */
static const char* rz_row_value(void)
{
    static char v[16];
    int exists;
    const TbRun* run = rz_save_run(&exists);
    if (rz_can_apply()) return !rz_planned()->options ? "Remove from save" : run->options ? "Update current save" : "Apply to current save";
    if (!exists) return "-";
    if (!run->options) return "Normal game";
    snprintf(v, sizeof v, "%08X", (unsigned)run->seed);
    return v;
}
static const char* rz_row_note(void)
{
    static char t[300];
    if (rz_problem[0]) return rz_problem;
    int exists;
    const TbRun* r = rz_save_run(&exists);
    if (!r->options) return exists ? "The normal game. It stays that way: settings here start with your next New Game." : "No save yet. A New Game uses the settings above.";
    const char* f = r->options & 64 ? "A randomized run with your Pokémon packs' Pokémon, seed %08X. Keep the packs it started with to play it as it was made; a New Game uses the settings above."
        : r->gens & 64 && !row_on("generation7Pokemon") ? "A randomized run with Gen 7 Pokémon, seed %08X. Turn on Generation 7 Pokémon, under Later generations, to play it as it was made."
        : r->gens & 48 && !row_on("generation6Pokemon") ? "A randomized run with Gen 5 or 6 Pokémon, seed %08X. Turn on Generation 5 and 6 Pokémon, under Later generations, to play it as it was made."
        : r->gens & 8 && !row_on("generation4Pokemon") ? "A randomized run with Gen 4 Pokémon, seed %08X. Turn on Generation 4 Pokémon, under Later generations, to play it as it was made."
        : "A randomized run, seed %08X. It keeps this seed whatever is set here; a New Game uses the settings above.";
    snprintf(t, sizeof t, TRF(f), (unsigned)r->seed);
    return t;
}

/* ---------------------------------------------------------------- applying (randomizer.js applyRunToSave) */
static void rz_apply_ask(void)
{
    static char q[1400];
    if (!rz_can_apply()) { say("%s", rz_row_note()); return; }
    const TbRun* to = rz_planned();
    char was[260], now[260], lead[500];
    rz_summary(rz_save_run(NULL), was, sizeof was);
    rz_summary(to, now, sizeof now);
    snprintf(lead, sizeof lead, TRF(to->options
        ? "Pokémon you already have stay as they are, and Shadow Pokémon you already snagged keep their names in the %s. Future battles, unmet Shadow Pokémon and unclaimed gifts will use these settings."
        : "Pokémon you already have stay as they are, and Shadow Pokémon you already snagged keep their names in the %s. Future battles, unmet Shadow Pokémon and unclaimed gifts will play as the normal game."),
        this_xd() ? TR("Shadow Monitor") : TR("Snag List"));
    snprintf(q, sizeof q, "%s\n%s: %s\n%s: %s\n%s\n%s", to->options ? TR("Apply randomizer settings to your save?") : TR("Remove randomizer from your save?"),
             TR("Current save"), was, TR("After applying"), now, lead, TR("Your save is backed up first, so you can undo this from the Saves tab."));
    asking = q;
    asking_kind = I_RZ_APPLY;
}
static void rz_apply(void)
{
    const TbRun to = *rz_planned();
    char why[400], path[460];
    rz_problem[0] = 0;
    static uint16_t by_national[TB_IDS];
    memset(by_national, 0, sizeof by_national);
    if (tp_ready()) tb_by_national(&tp, this_xd(), by_national, TB_IDS);   /* (without it only what the save itself holds is known) */
    TbCard* c = pk_open(gm, why, sizeof why);
    if (!c) { say("%s", why); return; }
    char* log = fs_read_all(RZ_LOG, NULL);
    const int kept = tb_card_apply_run(c, &to, log, by_national, TB_IDS, why, sizeof why);
    free(log);
    if (kept < 0) {
        tb_card_close(c);
        snprintf(rz_problem, sizeof rz_problem, "%s", TR(why));
        say("Your save was not changed: Your save says why.");
        return;
    }
    if (backup_saves("before-randomizer-apply") < 0) { tb_card_close(c); say("The backup of your save failed: nothing was changed."); return; }
    const int done = tb_card_commit(c, why, sizeof why);
    tb_card_close(c);
    card_changes++;
    if (!done) { say("%s", why); return; }
    TbRun got;
    save_dat_path(path, sizeof path);
    if (!tb_run_read(path, this_xd(), &got) || got.options != to.options || (to.options && (got.seed != to.seed || got.gens != to.gens))) {
        colo_log("launcher: randomizer: %s doesn't read back as written\n", path);
        say("The save doesn't read back as it was written: restore the backup from the Saves tab.");
        return;
    }
    remove(RZ_LOG);   /* (the next load writes a fresh one) */
    colo_log("launcher: randomizer: options %d, generations %d in %s, %d snagged Shadow Pokémon kept\n", to.options, to.gens, path, kept);
    if (to.options) say("Applied randomizer settings to your save. A backup was saved first.");
    else say("Removed randomizer settings from your save. A backup was saved first.");
}
static void answer_settings(void) { if (asking_kind == I_RZ_APPLY) rz_apply(); else man_answer(); }

/* ---------------------------------------------------------------- the spoiler list (randomizer.js spoilerData, renderer.js renderSpoilerModal) */
enum { RZ_STARTERS, RZ_GIFTS, RZ_SHADOWS, RZ_EXTRA, RZ_NSEC };
static struct { int sec, was, now, snagged; } rz_item[1024];
static int rz_nitem, rz_open, rz_hide, rz_sel, rz_first, rz_back;
static short rz_row[1024 + RZ_NSEC];   /* the rows shown: an item, or -1 - section for its heading */
static int rz_nrow;
static char rz_query[48], rz_seed[9];
static uint16_t rz_colo[TB_IDS];       /* Colosseum's species of a National number (battle/data.txt's names) */

static const char* rz_name(int number, const char** english)
{
    static char b[4][16];
    static int k;
    const TbSpecies* s = number > 0 && number < TB_IDS && rz_colo[number] ? tb_species_any(&tp, rz_colo[number]) : NULL;
    if (s) { *english = s->name; return dl_show_as(DL_NAME, s->name); }
    if (number >= 0x10000) return *english = "a Pokémon of a pack that isn't here now";
    k = (k + 1) & 3;
    snprintf(b[k], sizeof b[k], "#%d", number);
    return *english = b[k];
}
static int rz_found(int number)
{
    const char *en, *shown_name = rz_name(number, &en);
    return tp_found(en, shown_name, rz_query);
}
static void rz_rows(void)
{
    rz_nrow = 0;
    for (int sec = 0; sec < RZ_NSEC; sec++) {
        int head = 0;
        for (int i = 0; i < rz_nitem; i++) {
            if (rz_item[i].sec != sec || (rz_hide && rz_item[i].snagged) || !(rz_found(rz_item[i].was) || rz_found(rz_item[i].now))) continue;
            if (!head) { rz_row[rz_nrow++] = (short)(-1 - sec); head = 1; }
            rz_row[rz_nrow++] = (short)i;
        }
    }
    rz_sel = rz_first = 0;
}
static void rz_spoilers_open(void)
{
    int exists;
    const TbRun* run = rz_save_run(&exists);
    if (!run->options) { say("Your save isn't a randomized run, so there are no spoilers to show."); return; }
    char* log = fs_read_all(RZ_LOG, NULL);
    if (!tb_spoiler_matches(log, run)) { free(log); say("Open your save in the game once first: the spoiler log is written when it loads."); return; }
    memset(rz_colo, 0, sizeof rz_colo);
    if (tp_ready()) tb_by_national(&tp, 0, rz_colo, TB_IDS);
    rz_nitem = 0;
    for (const char* l = log; *l && rz_nitem < (int)(sizeof rz_item / sizeof *rz_item); l += strcspn(l, "\n"), l += *l == '\n') {
        int id, was, now, sec = -1;
        char mark[12] = "", kind[8] = "";
        if (sscanf(l, "starter %d %d", &was, &now) == 2) sec = RZ_STARTERS;
        else if (sscanf(l, "gift %d %d", &was, &now) == 2) sec = RZ_GIFTS;
        else if (sscanf(l, "%7[a-z] %d %d %d%*1[ ]%11[a-z]", kind, &id, &was, &now, mark) >= 4)
            sec = !strcmp(kind, "shadow") ? RZ_SHADOWS : !strcmp(kind, "extra") ? RZ_EXTRA : -1;
        if (sec < 0) continue;   /* (the trainers' teams: each battle's turn to surprise) */
        rz_item[rz_nitem].sec = sec; rz_item[rz_nitem].was = was; rz_item[rz_nitem].now = now;
        rz_item[rz_nitem++].snagged = !strcmp(mark, "snagged");
    }
    free(log);
    snprintf(rz_seed, sizeof rz_seed, "%08X", (unsigned)run->seed);
    rz_query[0] = 0; rz_hide = 0;
    rz_rows();
    rz_open = 1;
    rz_back = focus[page];
    in_nav = 0;
    focus[page] = 0; focused_kind = -1;
}
static void rz_close(void) { rz_open = 0; focused_kind = -1; focus[page] = rz_back; }
static void rz_hide_toggle(void) { rz_hide = !rz_hide; rz_rows(); }
static void rz_search(void)
{
    char s[48] = "";
    keyboard("Search", NULL, "Filter Pokémon…", rz_query, 30, s, sizeof s);
    snprintf(rz_query, sizeof rz_query, "%s", s);
    rz_rows();
}
static void rz_draw_row(int i, float ry, float lx, float lw)
{
    const int at = rz_row[i];
    if (at < 0) {   /* a section: its name, and how many of its Shadow Pokémon are snagged */
        const int sec = -1 - at;
        text(F_LABEL, lx + 18, ry + 6, C->title, 255, LEFT, sec == RZ_STARTERS ? (this_xd() ? "Starter" : "Starters")
             : sec == RZ_GIFTS ? (this_xd() ? "Gifts and trades" : "Gifts") : sec == RZ_SHADOWS ? "Shadow Pokémon" : "Extra Shadow Pokémon");
        if (sec < RZ_SHADOWS) return;
        int n = 0, got = 0;
        for (int k = 0; k < rz_nitem; k++) if (rz_item[k].sec == sec) { n++; got += rz_item[k].snagged; }
        char t[48];
        snprintf(t, sizeof t, TRF("%d / %d snagged"), got, n);
        text(F_SMALL, lx + lw - 18, ry + 9, C->muted, 255, RIGHT, t);
        return;
    }
    const int was = rz_item[at].was, now = rz_item[at].now;
    const char* en;
    const char* name = rz_name(now, &en);
    sprite(now <= 386 ? dx_sprite(now) : NULL, name, lx + 10, ry + 1, 38, F_TINY, -9);
    float x = lx + 58;
    if (rz_item[at].sec != RZ_EXTRA || was != now) {
        const char* old = fit(F_BODY, rz_name(was, &en), 230);
        text(F_BODY, x, ry + 7, C->muted, 255, LEFT, old);
        x += text_width(F_BODY, old) + 12;
        text(F_BODY, x, ry + 7, C->muted, 255, LEFT, "→");
        x += text_width(F_BODY, "→") + 12;
    }
    text(F_BODY, x, ry + 7, C->text, 255, LEFT, fit(F_BODY, name, lx + lw - 130 - x));
    if (rz_item[at].snagged) pill(lx + lw - 18, ry + 8, "Snagged");
}
/* over the Settings, in every look (nui_draw, draw_settings) */
static void rz_draw(void)
{
    if (!rz_open) return;
    nitems = 0;   /* (only the dialog's items take the focus) */
    if (focused_kind == I_RZ_ROW) rz_sel = focused_arg;
    picker(600, "Spoiler list", I_RZ_SEARCH, rz_query, I_RZ_ROW, &rz_first, rz_sel, rz_nrow, rz_draw_row, "-  Search     Y  Hide snagged     B  Close");
    char t[32];
    snprintf(t, sizeof t, TRF("Seed %s"), rz_seed);
    text(F_BODY, 268 + text_width(F_H2, "Spoiler list") + 18, 110, C->muted, 255, LEFT, t);
    const float w = 38 + text_width(F_BODY, "Hide snagged");
    check(I_RZ_HIDE, 0, 1012 - w, 108, "Hide snagged", rz_hide);
}

/* the dialog's own items; the rest are the Manage game section's (managepage.h) */
static void activate_settings(int kind, int arg, int dir)
{
    (void)dir;
    in_nav = 0;
    if (kind == I_RZ_SEARCH) rz_search();
    else if (kind == I_RZ_HIDE) rz_hide_toggle();
    else if (kind != I_RZ_ROW) man_activate(kind, arg);
}
/* a button while the list is open: 1 taken (everything but A and the directions; nothing starts or changes behind it) */
static int rz_buttons(u64 down)
{
    if (!rz_open) return 0;
    if (down & HidNpadButton_B) rz_close();
    else if (down & HidNpadButton_Minus) rz_search();
    else if (down & HidNpadButton_Y) rz_hide_toggle();
    else return !!(down & (HidNpadButton_X | HidNpadButton_L | HidNpadButton_R | HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Plus));
    return 1;
}
