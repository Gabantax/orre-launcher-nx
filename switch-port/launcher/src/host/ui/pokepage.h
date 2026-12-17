/* The Pokémon page (the PC launcher's src/pokemon-page.js, stage 1: looking): the party and every box of the save the game
 * would load, and the chosen Pokémon's stats, moves and facts. The save is read by teambuild.c (tb_save_read, checked against
 * save-pokemon.js by launcher/test/savepokemon-test.sh); names, types and sprites are the Pokédex's (the disc) and the team
 * builder's (battle/data.txt), the widgets are ui.h's. Read when the page opens: a save changes only in a game, whose exit
 * ends the process. One translation unit with launcher.c, after teampage.h. */

/* ---------------------------------------------------------------- state
 * What the page knows: the saves read, which view is open (trade, online, import, e-Reader, Shadowtrade), the focused slot. */
static int pk_national(int species);
static void pk_utf8(const TbMon* m, char* out, size_t n);
static TbSave pks, pks2;           /* this game's save, and the other game's (the trade) */
static int pk_state, pk2_state;               /* 1 read, 0 no save, -1 damaged (pk_why) */
static char pk_why[160];
static int pk_box;                 /* the box shown */
static int pk_trade;               /* 0 no trade, 1 choosing from this save, 2 from the other game's, 3 asking, 4 choosing what to offer online */
static void pk_online_action(int what);
static void pk_import_close(void);
static int pk_sh;                  /* [Shadowtrade] 0 not shown, 1 the Shadowtrade page, 2 choosing the Shadow Pokémon to send */
static int pk_online;              /* Online Trades: 0 none, 1 the menu, 2 in a trade room (swonline.c) */
static TbMon pk_omine;             /* what this player offers there */
static int pk_ec;                  /* the e-Reader cards list is shown (Colosseum only) */
static int pk_ec_page;
static int pk_import;              /* import from a GBA save: 0 none, 1 choosing the file, 2 looking through it, 3 asking */
static TbSave pksi;                /* the file as a save */
static TbSave* pkv(void) { return pk_import >= 2 ? &pksi : pk_trade == 2 ? &pks2 : &pks; }
static int pkv_state(void) { return pk_import >= 2 ? 1 : pk_trade == 2 ? pk2_state : pk_state; }
/* pk_sel (declared in launcher.c): the focused slot: 0-5 the party, 100 + n the shown box's */

/* a view changed: the focus goes back to the first item (the items are new) */
static void pk_refocus(void) { focused_kind = -1; focus[page] = 0; }
/* a trade step (0 none, 1-4 as pk_trade) with the first box and slot shown */
static void pk_goto(int trade) { pk_trade = trade; pk_box = 0; pk_sel = 0; pk_refocus(); }

static int pk_xd_of(const LGameCtx* g) { return !strcmp(g->id, "xd"); }

/* a game's save as a card to write (NULL and why when it can't be opened); the callers close it */
static TbCard* pk_open(LGameCtx* g, char* why, size_t n)
{
    char path[460];
    save_dat_path_of(g, path, sizeof path);
    return tb_card_open(path, pk_xd_of(g), why, n);
}

/* the backup every write is preceded by, of game g's saves (backup_saves reads the current game) */
static int pk_backup_of(LGameCtx* g, const char* reason)
{
    LGameCtx* was = gm;
    gm = g;
    const int r = backup_saves(reason);
    gm = was;
    return r;
}

static const TbMon* pk_mon(int sel)
{
    if (pkv_state() != 1) return NULL;
    TbSave* v = pkv();
    if (sel < 100) return sel < TB_PARTY ? &v->party[sel] : NULL;
    return pk_box < v->nbox && sel - 100 < TB_BOX ? &v->box[pk_box].mon[sel - 100] : NULL;
}

static void pk_read(void)
{
    char path[460];
    save_dat_path(path, sizeof path);
    tb_save_free(&pks);
    pk_state = tb_save_read(path, this_xd(), &pks, pk_why, sizeof pk_why);
    colo_log("launcher: pokémon page: %s: %d (%d boxes)\n", path, pk_state, pks.nbox);
}

static int pk_sync(void);
static void pk_enter(void)
{
    if (pk_online) { colo_trade_leave(); pk_online = 0; }
    if (pk_import) pk_import_close();
    pk_ec = 0;
    pk_sh = 0;   /* [Shadowtrade] */
    pk_sync();   /* (an online trade cut short is finished first) */
    pk_read();
    pk_box = 0;
    pk_sel = 0;
    pk_trade = 0;
    tp_ready();   /* (names and moves: battle/data.txt) */
    dx_load();
}

/* the page left: the trade room too (a trade under way is in the journal and finished at the next visit) */
static void pk_leave(void) { if (pk_online) { colo_trade_leave(); pk_online = 0; pk_trade = 0; } if (pk_import) pk_import_close(); }

static void pk_box_step(int d)
{
    if (pk_ec) { pk_ec_page += d; return; }
    if (pkv_state() == 1 && pkv()->nbox > 0) pk_box = (pk_box + d + pkv()->nbox) % pkv()->nbox;
}

static int tp_here(void) { return (page == P_ONLINE && online_mode == 1) || (page == P_POKEMON && tp_virtual); }

/* ---------------------------------------------------------------- editing
 * The team builder's editor (teampage.h) on this one Pokémon, then written to the save (teambuild.c tb_card_edit) */
static TbMon pk_vmon;
static int pk_vplace[3];

/* what the game takes, from the launcher's settings (main.js tradeReceiver, saveEditCatalog) */
static void pk_receiver(TbReceiver* r)
{
    const int rules = atoi(row_value("battleRules"));
    const int g4 = row_on("generation4Pokemon"), g6 = row_on("generation6Pokemon"), g7 = row_on("generation7Pokemon");
    memset(r, 0, sizeof *r);
    r->later_species = g4; r->later_moves = g4 || rules >= 4; r->later_items = rules >= 4;
    r->gen6_species = g6; r->gen6_moves = g6 || rules >= 6; r->gen6_items = rules >= 6;
    r->gen7_species = g7; r->gen7_moves = g7 || rules >= 7; r->gen7_items = rules >= 7;
    r->mega_items = rules >= 6; r->z_items = rules >= 7; r->hidden_abilities = rules >= 6;
    r->fairy_type = row_on("fairyType") || rules >= 6;
}

static void pk_edit_open(int sel)
{
    const TbMon* m = pk_mon(sel);
    if (!m || !m->species) return;
    if (m->egg) { say("Eggs can't be edited."); return; }
    if (!tp_ready()) { say("%s", tp_why); return; }
    TbReceiver r;
    pk_receiver(&r);
    memset(&tp_vparty, 0, sizeof tp_vparty);
    tp_vparty.gen = r.gen7_species || r.gen7_moves ? 7 : r.gen6_species || r.gen6_moves ? 6 : r.later_species || r.later_moves ? 4 : 3;
    while (tp_vparty.gen > 3 && !tb_gen(&tp, tp_vparty.gen)) tp_vparty.gen = tp_vparty.gen == 7 ? 6 : tp_vparty.gen == 6 ? 4 : 3;
    tp_vparty.n = 1;
    TbSet* s = &tp_vparty.sets[0];
    memset(s, 0, sizeof *s);
    s->species = (int16_t)m->species; s->item = (int16_t)m->item; s->ability = (int16_t)m->ability; s->nature = (int16_t)(m->rnd % 25);
    s->friendship = (int16_t)(m->friendship > 255 ? 255 : m->friendship); s->ball = (int16_t)m->ball; s->shiny = (uint8_t)m->shiny;
    for (int i = 0; i < 4; i++) s->moves[i] = (int16_t)m->moves[i];
    for (int i = 0; i < 6; i++) { s->evs[i] = (int16_t)m->evs[i]; s->ivs[i] = (int16_t)m->ivs[i]; }
    const TbSpecies* sp = tb_species_any(&tp, m->species);
    char g[2];
    const int ng = tb_genders(sp ? sp->gender : 255, g);
    s->gender = ng == 2 ? ((m->rnd & 0xff) < (uint32_t)sp->gender ? 'F' : 'M') : ng == 1 ? g[0] : 0;
    s->nnick = (uint8_t)m->nnick;
    memcpy(s->nick, m->nick, sizeof s->nick);
    tp_vlevel = m->level;
    pk_vmon = *m;
    pk_vplace[0] = sel < 100 ? 0 : 1; pk_vplace[1] = sel < 100 ? 0 : pk_box; pk_vplace[2] = sel < 100 ? sel : sel - 100;
    tp_virtual = 1;
    tp_slot = 0;
    tp_open(1);
}

static void pk_save_edit(void)
{
    const TbSet* s = &tp_vparty.sets[0];
    const TbMon* m = &pk_vmon;
    TbEdit e;
    tb_edit_none(&e);
    int any = 0;
    if (s->species != m->species) { e.species = s->species; any = 1; }
    if (tp_vlevel != m->level) { e.level = tp_vlevel; any = 1; }
    if (s->nature != (int)(m->rnd % 25)) { e.nature = s->nature; any = 1; }
    const TbSpecies* sp = tb_species_any(&tp, m->species);
    char g[2];
    const int ng = tb_genders(sp ? sp->gender : 255, g);
    const int was_gender = ng == 2 ? ((m->rnd & 0xff) < (uint32_t)sp->gender ? 'F' : 'M') : ng == 1 ? g[0] : 0;
    if (s->gender && s->gender != was_gender) { e.gender = s->gender; any = 1; }
    if (s->shiny != m->shiny) { e.shiny = s->shiny; any = 1; }
    if (s->ball != m->ball) { e.ball = s->ball; any = 1; }
    if (s->friendship != (m->friendship > 255 ? 255 : m->friendship)) { e.friendship = s->friendship; any = 1; }
    if (s->ability != m->ability) { e.ability = s->ability; any = 1; }
    if (s->item != m->item) { e.item = s->item; e.clear_item = !s->item; any = 1; }
    if (s->nnick != m->nnick || memcmp(s->nick, m->nick, (size_t)m->nnick * 2)) { e.nick_set = 1; e.nnick = s->nnick; memcpy(e.nick, s->nick, sizeof e.nick); any = 1; }
    int mv_diff = 0, ev_diff = 0, iv_diff = 0;
    for (int i = 0; i < 4; i++) mv_diff |= s->moves[i] != m->moves[i];
    for (int i = 0; i < 6; i++) { ev_diff |= s->evs[i] != m->evs[i]; iv_diff |= s->ivs[i] != m->ivs[i]; }
    if (mv_diff) { e.moves_set = 1; for (int i = 0; i < 4; i++) { e.move[i] = s->moves[i]; e.ups[i] = -1; } any = 1; }
    if (ev_diff) { e.evs_set = 1; for (int i = 0; i < 6; i++) e.evs[i] = s->evs[i]; any = 1; }
    if (iv_diff) { e.ivs_set = 1; for (int i = 0; i < 6; i++) e.ivs[i] = s->ivs[i]; any = 1; }
    if (!any) { say("Nothing changed."); tp_virtual = 0; tp_modal = 0; focused_kind = -1; return; }
    char why[240], err[240] = "";
    TbCard* c = pk_open(gm, why, sizeof why);
    if (!c) { say("%s", why); return; }
    TbReceiver r;
    pk_receiver(&r);
    int changed = 0;
    const char* bad = tb_card_edit(c, &tp, &r, pk_vplace[0], pk_vplace[1], pk_vplace[2], tb_species_in_game(this_xd(), m->species), m->rnd, m->trainer,
                                   &e, &changed, err, sizeof err);
    if (bad) { tb_card_close(c); say("%s", bad); return; }   /* (nothing written: the editor stays open) */
    if (backup_saves("before-edit") < 0) { tb_card_close(c); say("The backup of your save failed: nothing was changed."); return; }
    if (!tb_card_commit(c, why, sizeof why)) { tb_card_close(c); say("%s", why); return; }
    tb_card_close(c);
    colo_log("launcher: pokémon page: edited %s box %d slot %d\n", pk_vplace[0] ? "box" : "party", pk_vplace[1], pk_vplace[2]);
    const int box = pk_box, sel = pk_sel;
    tp_virtual = 0; tp_modal = 0; focused_kind = -1;
    tps_for = NULL;   /* (the Story party reads the save again) */
    pk_enter();
    pk_box = box < pks.nbox ? box : 0; pk_sel = sel;
    say("Saved to your save.");
}

/* ---------------------------------------------------------------- trading between your own games' saves
 * The PC launcher's local-trades.js: a Pokémon of this save for one of the other's, the cards written one step at a time so
 * that nothing is ever lost (a Pokémon is in two places before it leaves the first): the other save is given yours, this one
 * takes yours and is given the other's, then the other takes its own. */
typedef struct { int sel, box, area, slot, xd; TbMon mon; uint8_t row[0x138]; } PkPick;
static PkPick pk_pick[2];     /* [0] from this game's save, [1] from the other's */
static LGameCtx* pk_other(void) { return ngctx == 2 ? &gctx[gm == &gctx[0] ? 1 : 0] : NULL; }

static void pk_trade_cancel(void) { pk_goto(0); tb_save_free(&pks2); pk2_state = 0; }

static void pk_trade_start(void)
{
    LGameCtx* o = pk_other();
    if (!o) { say("Trading needs both games in the Orre Launcher."); return; }
    if (pk_state != 1) { say("Your save has to exist first: play and save the game once."); return; }
    if (!tp_ready()) { say("%s", tp_why); return; }
    char path[460], why[200];
    save_dat_path_of(o, path, sizeof path);
    tb_save_free(&pks2);
    pk2_state = tb_save_read(path, pk_xd_of(o), &pks2, why, sizeof why);
    if (pk2_state != 1) { say(pk2_state < 0 ? "%s's save can't be read. Restore a backup from the Saves tab." : "%s has no save with progress yet.", o->name); pk2_state = 0; return; }
    pk_goto(1);
}

static int pk_trade_back(void)
{
    if (pk_ec) { pk_ec = 0; pk_refocus(); return 1; }
    if (pk_import == 3) { pk_import = 2; pk_refocus(); return 1; }
    if (pk_import) { pk_import_close(); return 1; }
    if (pk_trade == 4) { pk_goto(0); return 1; }
    if (pk_online == 1 || (pk_online == 2 && !pk_trade)) { pk_online_action(15); return 1; }
    if (!pk_trade) return 0;
    if (pk_trade == 1) pk_trade_cancel();
    else { pk_trade--; pk_box = pk_pick[pk_trade - 1].box; pk_sel = pk_pick[pk_trade - 1].sel; pk_refocus(); }
    return 1;
}

/* a pick: why it can't go (the PC's tradeProblem and the other game's problems), or it is kept */
static void pk_trade_pick(int sel)
{
    const int online = pk_trade == 4, mine = pk_trade == 1 || online;
    const TbMon* m = pk_mon(sel);
    LGameCtx* g = mine ? gm : pk_other(), *to = mine ? pk_other() : gm;
    if (!m || !m->species) return;
    if (m->egg) { say("Eggs can't be traded."); return; }
    if (m->shadow) { say("A Shadow Pokémon can't be traded until it's purified."); return; }
    const TbSave* v = pkv();
    const int area = sel < 100 ? 0 : 1, slot = sel < 100 ? sel : sel - 100;
    if (area == 0) {
        int others = 0;
        for (int i = 0; i < TB_PARTY; i++) if (i != slot && v->party[i].species && !v->party[i].egg && v->party[i].hp > 0) others++;
        if (!others) { say("You can't trade your last Pokémon that can battle: keep one in your party."); return; }
    }
    char why[200];
    TbCard* c = pk_open(g, why, sizeof why);
    if (!c) { say("%s", why); return; }
    PkPick* k = &pk_pick[mine ? 0 : 1];
    memset(k, 0, sizeof *k);
    const int got = tb_card_get(c, area, pk_box, slot, k->row);
    tb_card_close(c);
    if (!got) { say("That Pokémon isn't in the save any more."); return; }
    if (online) {
        char why2[160];
        if (!colo_trade_offer(k->row, got, area, pk_box, slot, why2, sizeof why2)) { say("%s", why2); return; }
        pk_omine = *m; pk_goto(0);
        return;
    }
    TbReceiver r; pk_receiver(&r);
    uint8_t out[0x138]; char problems[8][160];
    if (tb_trade_convert(pk_xd_of(g), k->row, &r, pk_xd_of(to), out, problems, 8)) { say("%s can't take it: %s", to->name, problems[0]); return; }
    k->sel = sel; k->box = pk_box; k->area = area; k->slot = slot; k->xd = pk_xd_of(g); k->mon = *m;
    pk_goto(pk_trade + 1);
}

static void pk_ident(const uint8_t* row, int xd, int* species, uint32_t* rnd, uint32_t* trainer)
{
    *species = (row[0] << 8) | row[1];
    const uint8_t* r = row + (xd ? 0x28 : 0x04), *t = row + (xd ? 0x24 : 0x14);
    *rnd = (uint32_t)r[0] << 24 | (uint32_t)r[1] << 16 | (uint32_t)r[2] << 8 | r[3];
    *trainer = (uint32_t)t[0] << 24 | (uint32_t)t[1] << 16 | (uint32_t)t[2] << 8 | t[3];
}

/* what a game shows when it starts next: the arrival of the Pokémon it got (a file the game reads: games/port-patches 99i) */
static void pk_arrival_add(const LGameCtx* g, const uint8_t* bytes, int area, int box, int slot, const char* from, const uint8_t* partner)
{
    u32 r[2];
    randomGet(r, sizeof r);
    char id[17], path[360];
    snprintf(id, sizeof id, "%08x%08x", r[0], r[1]);
    static char text[8192];
    tb_arrival_command(&tp, id, pk_xd_of(g), bytes, area, box, slot, from, partner, text, sizeof text);
    snprintf(path, sizeof path, "%s/arrivals.txt", g->dir);
    FILE* f = fopen(path, "ab");
    if (!f) { colo_log("launcher: arrival: can't write %s\n", path); return; }
    fputs(text, f);
    fputs("%%\n", f);
    fclose(f);
}

/* the trade itself; NULL when done, else why it stopped (and what is where then) */
static const char* pk_trade_do(void)
{
    static char msg[300];
    LGameCtx* A = gm, *B = pk_other();
    const int xa = pk_xd_of(A), xb = pk_xd_of(B);
    char why[240], err[240];
    TbReceiver r; pk_receiver(&r);
    uint8_t for_b[0x138], for_a[0x138];
    char problems[8][160];
    if (tb_trade_convert(xa, pk_pick[0].row, &r, xb, for_b, problems, 8)) { snprintf(msg, sizeof msg, "%s can't take it: %s", B->name, problems[0]); return msg; }
    if (tb_trade_convert(xb, pk_pick[1].row, &r, xa, for_a, problems, 8)) { snprintf(msg, sizeof msg, "%s can't take it: %s", A->name, problems[0]); return msg; }
    int sa, sb; uint32_t ra, rb, ta, tb_;
    pk_ident(pk_pick[0].row, xa, &sa, &ra, &ta);
    pk_ident(pk_pick[1].row, xb, &sb, &rb, &tb_);
    int a, b, s, a_b = 0, b_a = 0, b_b = 0, b_s = 0, a_a = 0, a_s = 0;
    /* both saves are saved first (a backup of each, as the PC makes one before a trade) */
    if (pk_backup_of(A, "before-trade") < 0) return "The backup of your save failed: nothing was traded.";
    if (pk_backup_of(B, "before-trade") < 0) return "The backup of the other save failed: nothing was traded.";
    /* 1: the other save is given yours (it still has its own too) */
    TbCard* cb = pk_open(B, why, sizeof why);
    if (!cb) { snprintf(msg, sizeof msg, "%s", why); return msg; }
    int g = tb_card_give(cb, for_b, &a, &b, &s);
    b_a = a; b_b = b; b_s = s;
    if (g != 1) { tb_card_close(cb); snprintf(msg, sizeof msg, g == 2 ? "%s has that Pokémon already." : "%s's party and PC boxes are full.", B->name); return msg; }
    if (!tb_card_commit(cb, why, sizeof why)) { tb_card_close(cb); snprintf(msg, sizeof msg, "%s", why); return msg; }
    tb_card_close(cb);
    /* 2: this save lets its Pokémon go and is given the other's */
    int ok = 1;
    TbCard* ca = pk_open(A, why, sizeof why);
    uint8_t gone[0x138];
    if (!ca) ok = 0;
    else if (!tb_card_take(ca, pk_pick[0].area, pk_pick[0].box, pk_pick[0].slot, sa, ra, ta, gone, err, sizeof err)) { ok = 0; snprintf(why, sizeof why, "%s", err); }
    else if (tb_card_give(ca, for_a, &a, &b, &s) != 1) { ok = 0; snprintf(why, sizeof why, "%s is full.", A->name); }
    else { a_a = a; a_b = b; a_s = s; if (!tb_card_commit(ca, why, sizeof why)) ok = 0; }
    if (ca) tb_card_close(ca);
    if (!ok) {   /* (this save is as it was: the copy given to the other one goes back out) */
        int s2; uint32_t r2, t2; pk_ident(for_b, xb, &s2, &r2, &t2);
        TbCard* c2 = pk_open(B, err, sizeof err);
        uint8_t o2[0x138];
        const int undone = c2 && tb_card_take(c2, 0, 0, 0, s2, r2, t2, o2, err, sizeof err) && tb_card_commit(c2, err, sizeof err);
        if (c2) tb_card_close(c2);
        snprintf(msg, sizeof msg, "%s Nothing was traded%s.", why, undone ? "" : " (the other save keeps a copy: nothing is lost)");
        return msg;
    }
    /* 3: the other save lets its own go */
    cb = pk_open(B, why, sizeof why);
    uint8_t gone2[0x138];
    const int done = cb && tb_card_take(cb, pk_pick[1].area, pk_pick[1].box, pk_pick[1].slot, sb, rb, tb_, gone2, err, sizeof err) && tb_card_commit(cb, why, sizeof why);
    if (cb) tb_card_close(cb);
    if (done) {   /* each game shows what it got when it starts next (the trade evolution too) */
        char from_a[48], from_b[48];
        snprintf(from_a, sizeof from_a, "your %s save", xa ? "XD" : "Colosseum"); snprintf(from_b, sizeof from_b, "your %s save", xb ? "XD" : "Colosseum");
        pk_arrival_add(B, for_b, b_a, b_b, b_s, from_a, pk_pick[1].row);
        pk_arrival_add(A, for_a, a_a, a_b, a_s, from_b, pk_pick[0].row);
    }
    if (!done) { snprintf(msg, sizeof msg, "Both saves have both Pokémon now: the other one couldn't let its own go (%s). Nothing is lost; trade again or release it.", err[0] ? err : why); return msg; }
    return NULL;
}

static void pk_trade_confirm(void)
{
    char a[48], b[48];
    TbSet t; memset(&t, 0, sizeof t);
    const TbSpecies* sa = tb_species_any(&tp, pk_pick[0].mon.species), *sb = tb_species_any(&tp, pk_pick[1].mon.species);
    snprintf(a, sizeof a, "%s", sa ? sa->name : "?"); snprintf(b, sizeof b, "%s", sb ? sb->name : "?");
    const char* bad = pk_trade_do();
    if (bad) { say("%s", bad); pk_trade_cancel(); pk_enter(); return; }
    colo_log("launcher: pokémon page: traded %s for %s\n", a, b);
    pk_trade_cancel();
    tps_for = NULL;
    pk_enter();
    say("Traded %s for %s.", a, b);
}

/* what is traded, side by side: the sprite, the name, level, item and moves */
static void pk_brief(float x, float y, float w, const char* owner, const TbMon* m)
{
    group_box(x, y, w, 250);
    text(F_TINY, x + 16, y + 12, C->muted, 255, LEFT, owner);
    const TbSpecies* sp = tb_species_any(&tp, m->species);
    SDL_Texture* t = pk_national(m->species) <= 386 ? dx_sprite(pk_national(m->species)) : NULL;
    if (t) SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){x + 16, y + 36, 72, 72});
    char nick[64]; pk_utf8(m, nick, sizeof nick);
    text(F_H2, x + 100, y + 38, C->text, 255, LEFT, fit(F_H2, nick[0] ? nick : sp ? sp->name : "?", w - 116));
    char line[96]; snprintf(line, sizeof line, "%s  ·  Level %d", sp ? sp->name : "?", m->level);
    text(F_SMALL, x + 100, y + 78, C->muted, 255, LEFT, line);
    const TbItem* it = m->item ? tb_item_any(&tp, m->item) : NULL;
    snprintf(line, sizeof line, "Holds %s", m->item ? (it ? it->name : "an item") : "nothing");
    text(F_SMALL, x + 16, y + 122, C->label, 255, LEFT, line);
    for (int k = 0; k < 4; k++) {
        const TbMove* mv = m->moves[k] ? tb_move_any(&tp, m->moves[k]) : NULL;
        text(F_SMALL, x + 16 + (k % 2) * (w / 2 - 8), y + 156 + (k / 2) * 30, m->moves[k] ? C->label : C->muted, 255, LEFT, m->moves[k] ? (mv ? mv->name : "?") : "—");
    }
}

/* ---------------------------------------------------------------- Online Trades
 * src/online-trades.js; the room and the journal are swonline.c's, the save is this page's: the hooks below. */
static LGameCtx* pkh_ctx(int xd) { for (int i = 0; i < ngctx; i++) if (pk_xd_of(&gctx[i]) == xd) return &gctx[i]; return gm; }

/* where a Pokémon is in a card (a party slot or a box), by who it is: 1 and its place */
static int pkh_find(TbCard* c, int xd, const uint8_t* row, int* area, int* box, int* slot)
{
    int s0; uint32_t r0, t0;
    pk_ident(row, xd, &s0, &r0, &t0);
    uint8_t cur[0x138];
    for (int a = 0; a < 2; a++)
        for (int b = 0; b < (a ? tb_card_nbox(c) : 1); b++)
            for (int i = 0; i < (a ? TB_BOX : TB_PARTY); i++) {
                if (!tb_card_get(c, a, b, i, cur)) continue;
                int s1; uint32_t r1, t1;
                pk_ident(cur, xd, &s1, &r1, &t1);
                if (s1 == s0 && r1 == r0 && t1 == t0) { *area = a; *box = b; *slot = i; return 1; }
            }
    return 0;
}

static int pkh_take(int xd, const uint8_t* row, int area, int box, int slot, char* err, size_t n)
{
    LGameCtx* g = pkh_ctx(xd);
    char why[200];
    TbCard* c = pk_open(g, why, sizeof why);
    if (!c) { snprintf(err, n, "%s", why); return 0; }
    uint8_t cur[0x138];
    const int len = tb_card_get(c, area, box, slot, cur);
    if (len != (xd ? 0xc4 : 0x138) || memcmp(cur, row, (size_t)len)) { tb_card_close(c); return -1; }   /* changed since it was offered */
    if (pk_backup_of(g, "before-trade") < 0) { tb_card_close(c); snprintf(err, n, "The backup of your save failed: nothing was traded."); return 0; }
    int s; uint32_t r, t;
    pk_ident(row, xd, &s, &r, &t);
    uint8_t gone[0x138];
    err[0] = 0;
    int ok = tb_card_take(c, area, box, slot, s, r, t, gone, err, n);
    if (ok) ok = tb_card_commit(c, err, n);
    tb_card_close(c);
    return ok;
}

static int pkh_has(int xd, const uint8_t* row)
{
    char why[200];
    TbCard* c = pk_open(pkh_ctx(xd), why, sizeof why);
    if (!c) return -1;
    int a, b, s;
    const int found = pkh_find(c, xd, row, &a, &b, &s);
    tb_card_close(c);
    return found;
}

static int pkh_give(int xd, const uint8_t* row, int* area, int* box, int* slot, char* err, size_t n)
{
    LGameCtx* g = pkh_ctx(xd);
    char why[200];
    TbCard* c = pk_open(g, why, sizeof why);
    if (!c) { snprintf(err, n, "%s", why); return 0; }
    if (pk_backup_of(g, "before-trade") < 0) { tb_card_close(c); snprintf(err, n, "The backup of your save failed: nothing was traded."); return 0; }
    int g1 = tb_card_give(c, row, area, box, slot);
    if (g1 == 1 && !tb_card_commit(c, err, n)) g1 = 0;
    else if (!g1) snprintf(err, n, "Your party and PC boxes are full: make room for the Pokémon you're getting.");
    tb_card_close(c);
    return g1;
}

static int pkh_convert(int to_xd, int from_xd, const uint8_t* row, uint8_t* out, char* problem, size_t n)
{
    TbReceiver r; pk_receiver(&r);   /* (this game's settings: the other game's are the Online page's, once it is chosen) */
    char problems[8][160];
    if (!tb_trade_convert(from_xd, row, &r, to_xd, out, problems, 8)) return 0;
    snprintf(problem, n, "%s", problems[0]);
    return 1;
}

static void pkh_arrive(int xd, const uint8_t* row, int area, int box, int slot, const char* from, const uint8_t* partner)
{
    pk_arrival_add(pkh_ctx(xd), row, area, box, slot, from, partner);
}

static const ColoTradeHooks pk_hooks = { pkh_take, pkh_has, pkh_give, pkh_convert, pkh_arrive };

static int pk_sync(void)
{
    const int left = colo_trade_sync(&pk_hooks);
    if (left) say("%d online trade%s not finished yet: it's kept safe and finished when the server can be reached.", left, left == 1 ? " is" : "s are");
    return left;
}

/* the room: its messages read, a finished trade shown, a closed room left */
static void pk_online_tick(void)
{
    static char was[16], shown[200];
    colo_trade_poll();
    const ColoTrade* v = colo_trade_view();
    if (!v->open) {
        pk_online = 0; pk_trade = 0; was[0] = 0;
        if (v->notice[0]) say("%s", v->notice);
        return;
    }
    if (!v->mine_offered) memset(&pk_omine, 0, sizeof pk_omine);
    if (was[0] && !v->stage[0]) { pk_read(); say("Trade finished. The game shows what came when it starts."); }
    snprintf(was, sizeof was, "%s", v->stage);
    if (v->notice[0] && strcmp(shown, v->notice)) { snprintf(shown, sizeof shown, "%s", v->notice); say("%s", v->notice); }
}

static void pk_online_action(int what)
{
    char why[200];
    const ColoTrade* v = colo_trade_view();
    switch (what) {
    case 10:
        if (pk_state != 1) { say("Your save has to exist first: play and save the game once."); return; }
        if (!tp_ready()) { say("%s", tp_why); return; }
        pk_online = 1; pk_refocus();
        break;
    case 11: case 12: {
        char in[32] = "", code[8];
        if (what == 12) {
            if (!keyboard("A trade code", "The code the other player's launcher shows: six letters and digits, the dash is added for you", "KQ7-M2D", "", 7, in, sizeof in)) return;
            if (!colo_online_code(in, code)) { say("\"%s\" isn't a trade code: one is six letters and digits, like KQ7-M2D.", in); return; }
        }
        if (!colo_trade_open(&pk_hooks, this_xd(), online_name, what == 12 ? code : NULL, why, sizeof why)) { say("%s", why); return; }
        pk_online = 2; pk_trade = 0; memset(&pk_omine, 0, sizeof pk_omine); pk_refocus();
        break;
    }
    case 13: pk_goto(4); break;
    case 14:
        if (v->you_ready) colo_trade_unready();
        else if (!colo_trade_ready(why, sizeof why)) say("%s", why);
        break;
    case 15:
        if (v->stage[0]) { say("A trade is under way: it can't be left now."); return; }
        colo_trade_leave(); pk_online = 0; pk_trade = 0; pk_refocus();
        break;
    case 16: colo_trade_unoffer(); memset(&pk_omine, 0, sizeof pk_omine); break;
    }
}

/* ---------------------------------------------------------------- drawing: pieces the views share */

/* the button at the page's top right corner (Back, Cancel, Trade ...): the views' way out */
static void pk_corner(float sx, float sw, float top, int arg, const char* label)
{
    button(I_PK_TRADE, arg, sx + sw - 32 - 150, top - 4, 150, 38, label, 1);
}

/* a row of the e-Reader's and Shadowtrade's lists (52 high, sw - 64 wide): title at its left, sub (or NULL: the title
 * centred) under it, and a 180 wide button at its right when label is given (a tap on it is arg); texts come cut to fit (fit()) */
static void pk_list_row(float x, float y, float w, unsigned fillc, unsigned tcol, const char* title, const char* sub, int arg, const char* label)
{
    fill_round(x, y, w, 52, 12, fillc, 255);
    text(F_BODY, x + 16, y + (sub ? 4 : 14), tcol, 255, LEFT, title);
    if (sub) text(F_TINY, x + 16, y + 32, C->muted, 255, LEFT, sub);
    if (label) button(I_PK_TRADE, arg, x + w - 190, y + 6, 180, 40, label, 1);
}

/* the "<" and ">" chips of a paged view (the boxes, the e-Reader's pages): kind with arg -1 and 1 */
static void pk_prev_next(int kind, float xl, float xr, float y)
{
    tab(kind, -1, xl, y, 44, 34, 9, F_BODY, 4, "<", 0);
    tab(kind, 1, xr, y, 44, 34, 9, F_BODY, 4, ">", 0);
}

static void pk_online_draw(float x, float top, float sw)
{
    if (pk_online == 1) {
        text_wrap(F_BODY, x, top + 52, sw - 64, C->label, 255,
                  "Trade with a friend over the internet, Colosseum with XD too. One of you makes a trade code and shares it, the other joins with it. "
                  "Each picks a Pokémon from this save, you see each other's, and once both are ready the two swap.", 1);
        button(I_PK_TRADE, 11, x, top + 190, 300, 54, "Make a trade code", 1);
        button(I_PK_TRADE, 12, x + 330, top + 190, 300, 54, "Join with a code", 1);
        button(I_PK_TRADE, 15, x + 660, top + 190, 160, 54, "Back", 1);
        text_wrap(F_TINY, x, top + 270, sw - 64, C->muted, 255, "The trade is written down before your save changes, so a Pokémon is never lost: a trade cut short is finished at the next start of this page. Your save is backed up first.", 1);
        return;
    }
    const ColoTrade* v = colo_trade_view();
    char line[160];
    snprintf(line, sizeof line, "Trade code  %.3s-%.3s", v->code, v->code[0] ? v->code + 3 : "");
    text(F_H2, x + 190, top, C->text, 255, LEFT, line);
    if (v->lost) snprintf(line, sizeof line, "Connection lost, trying to get back in…");
    else if (!v->peer_present) snprintf(line, sizeof line, v->host ? "Share the code. Waiting for the other player…" : "Waiting for the other player…");
    else snprintf(line, sizeof line, "%s%s%s", v->peer_name, v->peer_xd ? " (XD)" : " (Colosseum)", v->peer_ready ? " is ready" : "");
    text(F_SMALL, x, top + 44, C->muted, 255, LEFT, line);
    const float w = (sw - 64 - 40) / 2, by = top + 76;
    if (v->mine_offered && pk_omine.species) pk_brief(x, by, w, "You offer", &pk_omine);
    else { group_box(x, by, w, 250); text(F_BODY, x + 20, by + 100, C->muted, 255, LEFT, v->mine_offered ? "Your Pokémon is offered." : "Choose a Pokémon to offer."); }
    char owner[64];
    snprintf(owner, sizeof owner, "%s offers", v->peer_name[0] ? v->peer_name : "The other player");
    if (v->peer_offer && v->peer_made_len) {
        TbMon m;
        tb_mon_from_row(&m, this_xd(), v->peer_made);
        pk_brief(x + w + 40, by, w, owner, &m);
    } else {
        group_box(x + w + 40, by, w, 250);
        text_wrap(F_BODY, x + w + 60, by + 90, w - 40, v->peer_offer ? C->label : C->muted, 255, v->peer_offer ? v->peer_problem : "Waiting for their offer.", 1);
    }
    float bx = x;
    const int busy = v->stage[0] != 0;
    if (!busy) {
        button(I_PK_TRADE, 13, bx, by + 270, 260, 50, v->mine_offered ? "Change my Pokémon" : "Choose a Pokémon", 1); bx += 280;
        if (v->mine_offered) { button(I_PK_TRADE, 16, bx, by + 270, 200, 50, "Take it back", 1); bx += 220; }
        if (v->can_ready || v->you_ready) { button(I_PK_TRADE, 14, bx, by + 270, 200, 50, v->you_ready ? "Not ready" : "Ready", 1); bx += 220; }
        button(I_PK_TRADE, 15, bx, by + 270, 160, 50, "Leave", 1);
    }
    const char* info = busy ? "The trade is under way. Don't close the launcher." : v->accepted == 0 ? v->refused : v->message;
    if (busy || v->accepted == 0 || v->message[0]) text_wrap(F_SMALL, x, by + 336, sw - 64, C->label, 255, info[0] ? info : "The other player's game can't take it.", 1);
}

/* ---------------------------------------------------------------- import from a GBA, DS or 3DS save
 * The PC launcher's save-import.js, teambuild.c tb_import_*: the file is only read; one Pokémon is copied over. */
static TbImport* pk_im;      /* a GBA save, or */
static DsImport* pk_dim;     /* a DS or 3DS save (importds.c) */
static DsTables* pk_dt;      /* what those are read against (battle/later-import.txt) */
static char pk_files[16][64];
static int pk_nfiles, pk_ipick[3];
static char pk_inotes[8][DS_NOTE];
static int pk_nnotes;
static uint8_t pk_ibytes[0x138];

/* the file closed (a GBA or a DS save, whichever was open) */
static void pk_import_free(void)
{
    tb_import_free(pk_im); pk_im = NULL;
    ds_import_free(pk_dim); pk_dim = NULL;
}

static void pk_import_close(void)
{
    pk_import_free();
    tb_save_free(&pksi);
    pk_import = 0; pk_goto(pk_trade);
}

static void pk_import_list(void)
{
    mkdir(ORRE_DIR "/import", 0755);
    pk_nfiles = 0;
    DIR* d = opendir(ORRE_DIR "/import");
    struct dirent* e;
    while (d && (e = readdir(d)) && pk_nfiles < 16) if (e->d_name[0] != '.') snprintf(pk_files[pk_nfiles++], sizeof pk_files[0], "%s", e->d_name);
    if (d) closedir(d);
    pk_import = 1; pk_refocus();
}

static void pk_import_file(int k)
{
    char path[160], why[200];
    snprintf(path, sizeof path, ORRE_DIR "/import/%s", pk_files[k]);
    if (!tp_ready()) { say("%s", tp_why); return; }
    pk_import_free();
    struct stat st;
    if (stat(path, &st) == 0 && ds_import_handles((size_t)st.st_size)) {   /* a DS or 3DS save, by its size */
        if (!pk_dt) pk_dt = ds_tables_load(ORRE_DIR "/battle/later-import.txt", why, sizeof why);
        if (!pk_dt) { say("%s: run sd-extras.js to put battle/later-import.txt on the SD card.", why); return; }
        pk_dim = ds_import_open(pk_dt, path, why, sizeof why);
        if (!pk_dim) { say("%s", why); return; }
        tb_save_free(&pksi);
        ds_import_save(pk_dim, &pksi);
    } else {
        pk_im = tb_import_open(&tp, path, why, sizeof why);
        if (!pk_im) { say("%s", why); return; }
        tb_save_free(&pksi);
        tb_import_save(pk_im, &pksi);
    }
    pk_import = 2; pk_goto(pk_trade);
}

static void pk_import_pick(int sel)
{
    const int area = sel < 100 ? 0 : 1, slot = sel < 100 ? sel : sel - 100;
    TbReceiver r; pk_receiver(&r);
    char problems[8][160];
    if (!pk_mon(sel) || !pk_mon(sel)->species) return;
    int np;
    if (pk_dim) {
        const DsEntry* e = ds_import_entry(pk_dim, area, pk_box, slot);
        if (!e) return;
        np = tb_ds_judge(pk_dt, e, &r, this_xd(), pk_ibytes, problems, 8, pk_inotes, &pk_nnotes);
    } else {
        char gn[4][160];
        np = tb_import_judge(&tp, pk_im, area, pk_box, slot, &r, this_xd(), pk_ibytes, problems, 8, gn, &pk_nnotes);
        for (int k = 0; k < pk_nnotes; k++) snprintf(pk_inotes[k], DS_NOTE, "%s", gn[k]);
    }
    if (np) { say("%s", problems[0]); return; }
    pk_ipick[0] = area; pk_ipick[1] = pk_box; pk_ipick[2] = slot;
    pk_import = 3; pk_refocus();
}

static void pk_import_do(void)
{
    char why[200];
    TbCard* c = pk_open(gm, why, sizeof why);
    if (!c) { say("%s", why); return; }
    if (backup_saves("before-import") < 0) { tb_card_close(c); say("The backup of your save failed: nothing was imported."); return; }
    int a, b, s;
    const int g = tb_card_give(c, pk_ibytes, &a, &b, &s);
    if (g == 1 && !tb_card_commit(c, why, sizeof why)) { tb_card_close(c); say("%s", why); return; }
    tb_card_close(c);
    if (g == 2) say("That Pokémon is already in your save.");
    else if (!g) say("Your party and PC boxes are full: make room first.");
    else { say("Imported. It is in %s.", a == 0 ? "your party" : "a PC box"); tps_for = NULL; pk_read(); }
    pk_import = 2; pk_refocus();
}

/* ---------------------------------------------------------------- e-Reader cards
 * ecards.js; the game reads them itself, host/ecard.c: the dumps in orre-launcher/ecards, with each level the save has won,
 * and the card the next scan in the game gives, picked here. */
static TbEcard pk_cards[48];
static int pk_ncards;
static char pk_ec_next[64];
static void pk_ec_paths(char* dir, char* next, size_t n) { snprintf(dir, n, ORRE_DIR "/ecards"); snprintf(next, n, ORRE_DIR "/ecard-next.txt"); }   /* (one folder for both games, as generations/) */

static void pk_ec_load(void)
{
    char dir[360], next[360], dat[460];
    pk_ec_paths(dir, next, sizeof dir);
    mkdir(dir, 0755);
    save_dat_path(dat, sizeof dat);
    static TbEcard all[48];
    const int n = tb_ecard_list(dir, dat, all, 48);
    pk_ncards = 0;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) if (all[i].stadium == pass) pk_cards[pk_ncards++] = all[i];   /* (trainers, then stadiums) */
    pk_ec_next[0] = 0;
    FILE* f = fopen(next, "rb");
    if (f) {
        char line[400] = "";
        if (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            const char* base = strrchr(line, '/');
            snprintf(pk_ec_next, sizeof pk_ec_next, "%s", base ? base + 1 : line);
        }
        fclose(f);
    }
}

static void pk_ec_open(void)
{
    if (this_xd()) { say("The e-Reader cards are Colosseum's: XD has none."); return; }
    pk_ec_load();
    pk_ec = 1; pk_ec_page = 0; pk_refocus();
}

static void pk_ec_pick(int k)
{
    char dir[360], next[360];
    pk_ec_paths(dir, next, sizeof dir);
    const int chosen = !strcmp(pk_ec_next, pk_cards[k].file);
    if (chosen) unlink(next);
    else {
        FILE* f = fopen(next, "wb");
        if (!f) { say("Can't write the choice."); return; }
        fprintf(f, "%s/%s", dir, pk_cards[k].file);
        fclose(f);
    }
    pk_ec_load();
}

static void pk_ec_draw(float x, float top, float sw)
{
    char dir[360], next[360];
    pk_ec_paths(dir, next, sizeof dir);
    text_wrap(F_SMALL, x, top + 44, sw - 64, C->muted, 255, "The game reads your Colosseum-e card dumps (.raw) from the folder below. Pick the card the next scan behind Phenac Stadium's left door gives.", 1);
    text(F_TINY, x, top + 80, C->muted, 255, LEFT, dir);
    if (!pk_ncards) { text(F_BODY, x, top + 120, C->muted, 255, LEFT, "No card dumps (.raw) in that folder yet."); return; }
    const int per = 7, pages = (pk_ncards + per - 1) / per;
    if (pk_ec_page < 0) pk_ec_page = pages - 1;
    if (pk_ec_page >= pages) pk_ec_page = 0;
    for (int r = 0; r < per; r++) {
        const int k = pk_ec_page * per + r;
        if (k >= pk_ncards) break;
        const TbEcard* c = &pk_cards[k];
        const float y = top + 108 + r * 60;
        const int chosen = !strcmp(pk_ec_next, c->file);
        char label[120], sub[120];
        if (c->stadium) { snprintf(label, sizeof label, "%s", c->name); snprintf(sub, sizeof sub, "Sets where the battles are"); }
        else {
            snprintf(label, sizeof label, "%03d %s", c->number, c->trainer);
            if (c->next < 0) snprintf(sub, sizeof sub, "Every level won"); else snprintf(sub, sizeof sub, "Next: %s", c->level_names[c->next]);
        }
        pk_list_row(x, y, sw - 64, chosen ? C->group_line : C->group, C->text, fit(F_BODY, label, 420), sub, 50 + r, chosen ? "Next scan" : "Scan next");
        if (!c->stadium) for (int l = 0; l < c->levels; l++) {
            char m[2] = {c->level_names[l][0] ? c->level_names[l][0] : '?', 0};
            text(F_BODY, x + 520 + l * 28, y + 12, c->won[l] ? C->text : C->muted, c->won[l] ? 255 : 140, LEFT, m);
        }
    }
    if (pages > 1) {
        pk_prev_next(I_PK_BOX, x, x + 60, top + 108 + per * 60 + 6);
        char pg[32]; snprintf(pg, sizeof pg, "%d / %d", pk_ec_page + 1, pages);
        text(F_SMALL, x + 120, top + 108 + per * 60 + 11, C->muted, 255, LEFT, pg);
    }
}

static void pk_sh_action(int arg);   /* [Shadowtrade] */
static void pk_activate(int kind, int arg, int dir)
{
    (void)dir;
    if (kind == I_PK_BOX) pk_box_step(arg);
    else if (kind == I_PK_SLOT) { if (pk_import == 2) pk_import_pick(arg); else if (pk_trade) pk_trade_pick(arg); else pk_edit_open(arg); }
    else if (kind == I_PK_TRADE) {
        if (arg >= 60) pk_sh_action(arg);   /* [Shadowtrade] */
        else if (arg == 40) pk_ec_open();
        else if (arg == 41) { pk_ec = 0; pk_refocus(); }
        else if (arg >= 50 && arg < 60) pk_ec_pick(pk_ec_page * 7 + arg - 50);
        else if (arg == 20) pk_import_list();
        else if (arg == 22) pk_import_close();
        else if (arg == 23) pk_import_do();
        else if (arg == 24) { pk_import = 2; pk_refocus(); }
        else if (arg >= 30 && arg < 46) pk_import_file(arg - 30);
        else if (arg >= 10) pk_online_action(arg);
        else if (arg == 1) pk_trade_confirm();
        else if (pk_trade) pk_trade_cancel();
        else pk_trade_start();
    }
}

static int pk_national(int species)
{
    const TbSpecies* s = tb_species_any(&tp, species);
    if (s) return s->national;
    return species <= 251 ? species : species == 410 ? 386 : species >= 277 && species <= 411 ? species - 26 : 0;
}


/* what the slot shows: the sprite, the level, a mark for an egg, a Shadow or a shiny Pokémon */
static void pk_cell(float x, float y, int arg, const TbMon* m)
{
    const float s = 60;
    const int on = is_focused(I_PK_SLOT, arg);
    if (on) fill_round(x, y, s, s, 10, C->tab_active_bg, 255);
    else framed(x, y, s, s, 10, 1.5f, C->group_line, C->group);
    if (m && m->species) {
        if (m->egg) text(F_SMALL, x + s / 2, y + 17, C->muted, 255, CENTER, "Egg");
        else {
            const int national = pk_national(m->species);
            SDL_Texture* t = national <= 386 ? dx_sprite(national) : NULL;
            if (t) SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){x + 6, y + 2, 48, 48});
            else text(F_TINY, x + s / 2, y + 14, C->label, 255, CENTER, tb_species_any(&tp, m->species) ? tb_species_any(&tp, m->species)->name : "?");
            char lv[8]; snprintf(lv, sizeof lv, "L%d", m->level);
            text(F_TINY, x + 6, y + 40, C->muted, 255, LEFT, lv);
        }
        if (m->shiny) fill_round(x + s - 14, y + 7, 8, 8, 4, 0xe8c040, 255);
        if (m->shadow) fill_round(x + s - 14, y + 19, 8, 8, 4, 0x8a58d0, 255);
    }
    hit(I_PK_SLOT, arg, x, y, s, s);
}

static void pk_utf8(const TbMon* m, char* out, size_t n)
{
    TbSet t; memset(&t, 0, sizeof t);
    t.nnick = (uint8_t)m->nnick;
    memcpy(t.nick, m->nick, sizeof t.nick);
    tb_nick_utf8(&t, out, n);
}

static void pk_detail(const TbMon* m, float x, float y, float w)
{
    if (!m || !m->species) { text(F_BODY, x, y + 8, C->muted, 255, LEFT, "Nothing in this slot."); return; }
    const TbSpecies* sp = tb_species_any(&tp, m->species);
    const int national = pk_national(m->species);
    const DexMon* dm = dx_mon(national);
    char nick[64]; pk_utf8(m, nick, sizeof nick);
    const char* species = sp ? sp->name : "?";
    /* the heading: sprite, the nickname (or the species), then the species and level, the types, the marks */
    SDL_Texture* t = national <= 386 && !m->egg ? dx_sprite(national) : NULL;
    if (t) SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){x, y, 96, 96});
    const float hx = x + 108;
    text(F_H2, hx, y + 2, C->text, 255, LEFT, m->egg ? "Egg" : nick[0] ? nick : species);
    char line[96];
    snprintf(line, sizeof line, "%s  ·  Level %d", species, m->level);
    text(F_SMALL, hx, y + 40, C->muted, 255, LEFT, m->egg ? "" : line);
    float tx = hx;
    for (int k = 0; dm && k < 2; k++) if (dm->types[k][0]) {
        tx += type_pill(tx, y + 66, dm->types[k]);
    }
    float py = y + 2;
    if (m->shiny) { pill(x + w, py, "Shiny"); py += 30; }
    if (m->shadow) { pill(x + w, py, "Shadow"); py += 30; }
    if (m->edited) pill(x + w, py, "Edited");
    if (m->egg) return;

    /* the stats (the Pokédex's bars): what the Pokémon has, with its IVs and EVs beside */
    static const char* const STAT[6] = {"HP", "Attack", "Defense", "Sp. Atk", "Sp. Def", "Speed"};
    const float half = (w - 24) / 2, sy = y + 112;
    TbSet set; memset(&set, 0, sizeof set);
    set.species = (int16_t)m->species; set.nature = (int16_t)(m->rnd % 25);
    for (int v = 0; v < 6; v++) { set.ivs[v] = (int16_t)m->ivs[v]; set.evs[v] = (int16_t)m->evs[v]; }
    int have[6] = {0};
    if (sp) tb_stats(sp->stats, &set, m->level, have);
    group_title(x, sy, "Stats");
    for (int k = 0; k < 6; k++) {
        const float r = sy + 20 + k * 22;
        stat_bar(x, r, x + 76, half - 76 - 120, STAT[k], have[k], 400, ld->pal->play);
        char iv[24]; snprintf(iv, sizeof iv, "IV %d  EV %d", m->ivs[k], m->evs[k]);
        text(F_TINY, x + half, r + 1, C->muted, 255, RIGHT, iv);
    }
    char hp[32]; snprintf(hp, sizeof hp, "HP %d / %d", m->hp, m->max_hp);
    text(F_TINY, x, sy + 20 + 6 * 22 + 4, C->label, 255, LEFT, hp);

    /* the moves, then the facts */
    const float mx = x + half + 24;
    group_title(mx, sy, "Moves");
    for (int k = 0; k < 4; k++) {
        const float r = sy + 20 + k * 30;
        const TbMove* mv = m->moves[k] ? tb_move_any(&tp, m->moves[k]) : NULL;
        framed(mx, r, half, 26, 13, 1, C->group_line, C->group);
        if (!m->moves[k]) { text(F_SMALL, mx + 14, r + 3, C->muted, 255, LEFT, "—"); continue; }
        const unsigned col = mv && mv->type[0] ? dx_type_color(mv->type) : C->muted;
        fill_round(mx + 6, r + 6, 14, 14, 7, col, 255);
        char name[48];
        if (mv) snprintf(name, sizeof name, "%s", mv->name); else snprintf(name, sizeof name, "Move #%d", m->moves[k]);
        text(F_SMALL, mx + 28, r + 3, C->label, 255, LEFT, name);
        if (mv && mv->pp) {
            char pp[16]; snprintf(pp, sizeof pp, "PP %d", mv->pp + mv->pp * m->ups[k] / 5);
            text(F_TINY, mx + half - 12, r + 6, C->muted, 255, RIGHT, pp);
        }
    }
    const TbItem* it = m->item ? tb_item_any(&tp, m->item) : NULL;
    const char* ability = "—";
    for (int a = 0; sp && a < sp->nab; a++) if (sp->ab[a].slot == m->ability) ability = sp->ab[a].name;
    char nature[64]; tb_nature_label((int)(m->rnd % 25), nature, sizeof nature);
    const char* ball = "—";
    for (int b = 0; b < tp.nballs; b++) if (tp.balls[b].id == m->ball) ball = tp.balls[b].name;
    char fr[16]; snprintf(fr, sizeof fr, "%d", m->friendship);
    const char* const FACT_L[5] = {"Item", "Ability", "Nature", "Friendship", "Ball"};
    const char* const FACT[5] = {m->item ? (it ? it->name : "?") : "None", ability, nature, fr, ball};
    float fy = sy + 20 + 4 * 30 + 10;
    for (int k = 0; k < 5; k++) {
        text(F_TINY, mx, fy + k * 20 + 1, C->muted, 255, LEFT, FACT_L[k]);
        text(F_TINY, mx + 92, fy + k * 20 + 1, C->label, 255, LEFT, FACT[k]);
    }
}

/* ---------------------------------------------------------------- [Shadowtrade]
 * The PC's src/shadowtrade.js: a Wonder Trade for Shadow Pokémon. The journal and the server are
 * shadowtrade_client.c's, the save is shadowtrade_card.c's (the card, with a backup first), the rules and the conversion between
 * the games are shadowtrade_pool.c's and shadowtrade_convert.c's: all checked against the PC's code by launcher/test/shadowtrade-*.sh.
 * This page only asks. The server is spoken to through swonline.c's https connection (the certificate is checked: colo_post_json),
 * and nothing is sent to an address that isn't https. The journal is ORRE_DIR/shadowtrade/state.json, shared by both games; a
 * game's trades are finished while that game's page is open, so the other game's wait (nothing is lost: a Pokémon is in the
 * journal before it leaves the save, and comes back if the server never confirmed it). The network calls wait on this thread. */
#include "shadowtrade_card.h"

static ShClient pk_shc;
static int pk_shc_ok;
static ShCard pk_shcard[2];        /* by game: 0 Colosseum, 1 XD */
static int pk_shcard_ok[2];
static struct { int area, box, slot; const char* problem; char label[96]; } pk_sh_list[40];
static int pk_sh_nlist;

static int pk_sh_backup(void* user, const char* reason) { return pk_backup_of(user, reason); }
static int pk_sh_http(void* user, const char* url, const char* body, int* status, char** reply, char* why, size_t n)
{
    (void)user;
    const char* path = strstr(url, "/v1/shadowtrade/");
    if (!path) { snprintf(why, n, "The Shadowtrade address is wrong."); return 0; }
    *reply = colo_post_json(path, body, status, why, n);
    return *reply != NULL;
}
static void pk_sh_log(void* env, const char* line) { (void)env; colo_log("launcher: %s\n", line); }
/* what the game takes: the chosen game's settings (the other game's wait until its page is open, and tell the server it takes none) */
static int pk_sh_takes(void* env, int xd, int what)
{
    (void)env;
    if (xd != (this_xd() ? 1 : 0)) return 0;
    return what == 0 ? row_on("generation4Pokemon") : what == 1 ? row_on("generation6Pokemon") : row_on("generation7Pokemon");
}
static void pk_sh_rand(void* env, uint8_t* out, size_t n) { (void)env; randomGet(out, n); }
static int64_t pk_sh_now(void* env) { (void)env; return (int64_t)time(NULL) * 1000; }
static ShAccess* pk_sh_access_for(void* user, int xd) { (void)user; return xd == (this_xd() ? 1 : 0) && pk_shcard_ok[xd] ? &pk_shcard[xd].access : NULL; }

/* this game's card and the journal, made when the page is opened */
static void pk_sh_prepare(void)
{
    const int xd = this_xd() ? 1 : 0;
    char path[460];
    if (pk_shcard_ok[xd]) sh_card_close(&pk_shcard[xd]);
    save_dat_path(path, sizeof path);
    sh_card_open(&pk_shcard[xd], path, xd, pk_sh_backup, gm);
    pk_shcard_ok[xd] = 1;
    if (pk_shc_ok) return;
    memset(&pk_shc, 0, sizeof pk_shc);
    mkdir(ORRE_DIR "/shadowtrade", 0755);
    snprintf(pk_shc.folder, sizeof pk_shc.folder, "%s", ORRE_DIR "/shadowtrade");
    colo_online_server_url(pk_shc.url, sizeof pk_shc.url);
    pk_shc.http = (ShHttp){ NULL, pk_sh_http };
    pk_shc.log = pk_sh_log; pk_shc.takes = pk_sh_takes; pk_shc.rand_bytes = pk_sh_rand; pk_shc.now_ms = pk_sh_now;
    sh_client_open(&pk_shc);
    pk_shc_ok = 1;
}

static void pk_sh_sync(void)
{
    colo_online_net(1);
    sh_client_sync(&pk_shc, pk_sh_access_for, NULL);
    pk_read();   /* (what arrived is in the save now) */
}

/* the Shadow Pokémon of this game's save: the ones that can go first, then why the others can't */
static void pk_sh_build_list(void)
{
    pk_sh_nlist = 0;
    ShAccess* a = pk_sh_access_for(NULL, this_xd() ? 1 : 0);
    ShCtx* ctx = a ? a->read(a->user) : NULL;
    if (!ctx) return;
    for (int pass = 0; pass < 2; pass++)
        for (int area = 0; area < 2; area++)
            for (int box = 0; box < (area ? pks.nbox : 1); box++)
                for (int slot = 0; slot < (area ? TB_BOX : TB_PARTY); slot++) {
                    const TbMon* m = area ? &pks.box[box].mon[slot] : &pks.party[slot];
                    if (!m->species || !m->shadow || pk_sh_nlist >= 40) continue;
                    const char* problem = sh_offer_problem(ctx, area ? SH_AREA_BOX : SH_AREA_PARTY, box, slot);
                    if ((problem != NULL) != pass) continue;
                    char nick[40];
                    pk_utf8(m, nick, sizeof nick);
                    const TbSpecies* sp = tb_species_any(&tp, m->species);
                    char where[24];
                    if (area) snprintf(where, sizeof where, "box %d", box + 1); else snprintf(where, sizeof where, "party");
                    snprintf(pk_sh_list[pk_sh_nlist].label, sizeof pk_sh_list[0].label, "%s (%s)  L%d  %s", nick[0] ? nick : sp ? sp->name : "?", sp ? sp->name : "?", m->level, where);
                    pk_sh_list[pk_sh_nlist].area = area ? SH_AREA_BOX : SH_AREA_PARTY; pk_sh_list[pk_sh_nlist].box = box; pk_sh_list[pk_sh_nlist].slot = slot;
                    pk_sh_list[pk_sh_nlist++].problem = problem;
                }
}

static void pk_sh_action(int arg)
{
    if (arg == 60) {
        if (pk_state != 1) { say("Your save has to exist first: play and save the game once."); return; }
        if (!tp_ready()) { say("%s", tp_why); return; }
        pk_sh_prepare();
        pk_sh = 1; pk_refocus();
        pk_sh_sync();
    } else if (arg == 61) { pk_sh_sync(); say("Checked the Shadowtrade server."); }
    else if (arg == 62) { pk_sh_build_list(); pk_sh = 2; pk_refocus(); }
    else if (arg == 63) { pk_sh = 1; pk_refocus(); }
    else if (arg == 64) { pk_sh = 0; pk_refocus(); pk_read(); }
    else if (arg >= 70 && arg < 100) {
        const Json* journal = j_get(pk_shc.state, "journal");
        char err[400];
        if (!journal || arg - 70 >= journal->n) return;
        colo_online_net(1);
        if (sh_client_cancel(&pk_shc, j_text(journal->v[arg - 70], "tradeId", ""), pk_sh_access_for, NULL, err, sizeof err)) say("Cancelled: the Pokémon comes back to your save.");
        else say("%s", err);
        pk_read();
    } else if (arg >= 100 && arg < 140) {
        const int k = arg - 100;
        char err[400];
        if (k >= pk_sh_nlist) return;
        if (pk_sh_list[k].problem) { say("%s", pk_sh_list[k].problem); return; }
        ShAccess* a = pk_sh_access_for(NULL, this_xd() ? 1 : 0);
        if (!a) return;
        colo_online_net(1);
        if (sh_client_offer(&pk_shc, a, pk_sh_list[k].area, pk_sh_list[k].box, pk_sh_list[k].slot, err, sizeof err)) say("Sent: it is in the pool now, and what another trainer sends comes back to you.");
        else say("%s", err);
        pk_read();
        pk_sh = 1; pk_refocus();
    }
}

static void pk_sh_draw(float sx, float sy, float sw)
{
    const float x = sx + 32, top = sy + 20;   /* (the title is draw_pokemon's) */
    if (pk_sh == 2) {
        pk_corner(sx, sw, top, 63, "Back");
        text_wrap(F_SMALL, x, top + 46, sw - 64, C->muted, 255,
                  "Choose the Shadow Pokémon to send. It leaves your save for the pool, and the one another trainer sent comes back in its place. One that was traded in to you can go on; one that was edited can't. Your save is backed up first.", 1);
        if (!pk_sh_nlist) text(F_BODY, x, top + 130, C->muted, 255, LEFT, "There is no Shadow Pokémon in this save.");
        for (int k = 0; k < pk_sh_nlist && k < 7; k++) {
            const float y = top + 110 + k * 60;
            const char* problem = pk_sh_list[k].problem;
            pk_list_row(x, y, sw - 64, C->group, problem ? C->muted : C->text, fit(F_BODY, pk_sh_list[k].label, 560),
                        problem ? fit(F_TINY, problem, sw - 64 - 32) : NULL, 100 + k, problem ? NULL : "Send");
        }
        return;
    }
    pk_corner(sx, sw, top, 64, "Back");
    button(I_PK_TRADE, 62, sx + sw - 32 - 150 - 250, top - 4, 230, 38, "Send a Shadow Pokémon", 1);
    button(I_PK_TRADE, 61, sx + sw - 32 - 150 - 250 - 190, top - 4, 170, 38, "Check again", 1);
    text_wrap(F_SMALL, x, top + 46, sw - 64, C->muted, 255,
              "Swap a Shadow Pokémon with another trainer's, from either game. Yours is written into a journal before it leaves your save, and comes back if the server never confirms it: it is never in two places or lost on the way. The server is reached over https only.", 1);
    const Json* journal = pk_shc_ok ? j_get(pk_shc.state, "journal") : NULL;
    if (!journal || !journal->n) { text(F_BODY, x, top + 130, C->muted, 255, LEFT, "No trade under way."); return; }
    static const struct { const char* stage; const char* text; } STAGES[] = {
        { "taking", "being taken out of your save" }, { "taken", "out of your save, not sent yet" }, { "waiting", "waiting for another trainer" },
        { "received", "arrived, going into your save" }, { "giving", "going into your save" }, { "given", "in your save, telling the server" } };
    for (int i = 0; i < journal->n && i < 7; i++) {
        const Json* e = journal->v[i];
        const char* stage = j_text(e, "stage", "");
        const Json* sm = j_get(j_get(e, "sent"), "summary");
        char label[160], state[100] = "";
        const TbSpecies* sp = tb_species_any(&tp, (int)j_number(sm, "species", 0));
        snprintf(label, sizeof label, "%s  %s  L%d  (%s)", j_text(e, "game", "") [0] == 'x' ? "XD" : "Colosseum", j_text(sm, "nickname", sp ? sp->name : "?"), (int)j_number(sm, "level", 0), sp ? sp->name : "?");
        for (size_t k = 0; k < sizeof STAGES / sizeof *STAGES; k++) if (!strcmp(STAGES[k].stage, stage)) snprintf(state, sizeof state, "%s", STAGES[k].text);
        const float y = top + 110 + i * 60;
        pk_list_row(x, y, sw - 64, C->group, C->text, fit(F_BODY, label, 560), fit(F_TINY, j_truthy(e, "message") ? j_text(e, "message", "") : state, sw - 64 - 32 - 200),
                    70 + i, !strcmp(stage, "taken") || !strcmp(stage, "waiting") ? "Cancel" : NULL);
    }
}

static void draw_pokemon(void)
{
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    const float x = sx + 32, top = sy + 20;
    if (pk_online == 2) pk_online_tick();
    page_title(x, top, pk_sh ? "Shadowtrade" : pk_online ? "Online trade" : pk_import ? "Import" : pk_trade ? "Trade" : "Pokémon", NULL);   /* [Shadowtrade] */
    if (pk_state != 1) {
        text_wrap(F_BODY, x, top + 52, sw - 64, C->muted, 255,
                  pk_state < 0 ? "Your save can't be read. Restore a backup from the Saves tab."
                               : "There is no save with progress yet. Play and save the game first.", 1);
        return;
    }
    LGameCtx* other = pk_other();
    if (pk_ec) {
        text(F_H2, x + 190, top, C->text, 255, LEFT, "e-Reader cards");
        pk_corner(sx, sw, top, 41, "Back");
        pk_ec_draw(x, top, sw);
        return;
    }
    if (pk_sh) { pk_sh_draw(sx, sy, sw); return; }   /* [Shadowtrade] */
    if (pk_import == 1) {
        text_wrap(F_BODY, x, top + 52, sw - 64, C->label, 255,
                  "Pick a save to copy a Pokémon from: a GBA (Ruby, Sapphire, Emerald, FireRed, LeafGreen), DS (Diamond, Pearl, Platinum, Black, White and the second ones) or decrypted 3DS save (X, Y, Omega Ruby, Alpha Sapphire, Sun, Moon, Ultra Sun, Ultra Moon). Copy it into sdmc:/switch/orre-launcher/import/ first. "
                  "The file is only read: the Pokémon stays in the other game too.", 1);
        if (!pk_nfiles) text(F_BODY, x, top + 150, C->muted, 255, LEFT, "No files there yet.");
        for (int k = 0; k < pk_nfiles; k++) button(I_PK_TRADE, 30 + k, x + (k % 2) * 400, top + 150 + (k / 2) * 60, 380, 48, pk_files[k], 1);
        pk_corner(sx, sw, top, 22, "Cancel");
        return;
    }
    if (pk_import == 3) {
        text(F_BODY, x, top + 50, C->label, 255, LEFT, "Copy this Pokémon into your save? Your save is backed up first.");
        pk_brief(x, top + 90, (sw - 64 - 40) / 2, "From the file", pk_mon(pk_ipick[0] == 0 ? pk_ipick[2] : 100 + pk_ipick[2]));
        for (int k = 0; k < pk_nnotes; k++) text_wrap(F_SMALL, x + (sw - 64) / 2 + 20, top + 100 + k * 56, (sw - 64) / 2 - 20, C->label, 255, pk_inotes[k], 1);
        solid(I_PK_TRADE, 23, x, top + 370, 260, 48, "Import");
        button(I_PK_TRADE, 24, x + 280, top + 370, 140, 48, "Back", 1);
        return;
    }
    if (pk_online == 1 || (pk_online == 2 && pk_trade != 4)) { pk_online_draw(x, top, sw); return; }
    if (pk_trade == 3) {   /* both are picked: asking */
        text(F_BODY, x, top + 50, C->label, 255, LEFT, "Swap these two? Each save is backed up first.");
        const float w = (sw - 64 - 40) / 2;
        pk_brief(x, top + 90, w, gm->name, &pk_pick[0].mon);
        pk_brief(x + w + 40, top + 90, w, other->name, &pk_pick[1].mon);
        solid(I_PK_TRADE, 1, x + sw / 2 - 64 - 130, top + 370, 260, 48, "Trade");
        button(I_PK_TRADE, 0, x + sw / 2 - 64 - 130 + 280, top + 370, 140, 48, "Cancel", 1);
        text_wrap(F_TINY, x, top + 440, sw - 64, C->muted, 255, "A Pokémon that evolves by trade evolves in the game that got it, with the game's own scene, when that game starts.", 1);
        return;
    }
    TbSave* v = pkv();
    char who[96];
    if (pk_trade == 4) snprintf(who, sizeof who, "Choose the Pokémon to offer.  B: back");
    else if (pk_import) snprintf(who, sizeof who, "%s, %s: choose a Pokémon.  B: back", pk_dim ? ds_import_game(pk_dim) : tb_import_game(pk_im), pk_dim ? ds_import_trainer(pk_dim) : tb_import_trainer(pk_im));
    else if (pk_trade) snprintf(who, sizeof who, "Choose a Pokémon from %s's save.  B: back", pk_trade == 1 ? gm->name : other->name);
    else snprintf(who, sizeof who, "%s", pks.trainer);
    text(F_SMALL, x + (pk_trade ? 120 : 140), top + 9, C->muted, 255, LEFT, who);
    if (pk_import) pk_corner(sx, sw, top, 22, "Cancel");
    else if (pk_trade) pk_corner(sx, sw, top, 0, "Cancel");
    else {   /* the ways into the other views, from the right edge to the left, 170 apart */
        const struct { int arg; const char* label; int shown; } ways[] = {
            {0, "Trade", other != NULL}, {10, "Online", 1}, {20, "Import", 1}, {60, "Shadowtrade", 1}, {40, "e-Reader", !this_xd()}};   /* [Shadowtrade] */
        float bx = sx + sw - 32 - 150;
        for (int k = 0; k < 5; k++) if (ways[k].shown) { button(I_PK_TRADE, ways[k].arg, bx, top - 4, 150, 38, ways[k].label, 1); bx -= 170; }
    }

    const float lw = 420, by = top + 48;
    group_title(x, by, "PARTY");
    for (int i = 0; i < TB_PARTY; i++) pk_cell(x + i * 68, by + 18, i, &v->party[i]);

    const float hy = by + 96;
    pk_prev_next(I_PK_BOX, x, x + lw - 44, hy);
    char box[64]; snprintf(box, sizeof box, "%s   %d / %d", v->box[pk_box].name, pk_box + 1, v->nbox);
    text(F_BODY, x + lw / 2, hy + 5, C->text, 255, CENTER, box);
    const float gy = hy + 44;
    group_box(x, gy, lw, 5 * 64 + 12);
    for (int k = 0; k < TB_BOX; k++) pk_cell(x + 20 + (k % 6) * 64, gy + 10 + (k / 6) * 64, 100 + k, &v->box[pk_box].mon[k]);

    pk_detail(pk_mon(pk_sel), x + lw + 28, by, sx + sw - 32 - (x + lw + 28));
    if (tp_state != 1) text(F_TINY, x, sy + sh - 28, C->muted, 255, LEFT, "Names and moves come from battle/data.txt (the team builder's data).");
    if (tp_modal) tp_draw_modal();   /* (the editor) */
}
