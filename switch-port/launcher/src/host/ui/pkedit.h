/* The Pokémon page's editor: one Pokémon's species, level, moves, EVs, IVs and the rest, in a dialog over the page,
 * with a picker for species, moves and items (the PC launcher's team-builder.js editor). pokepage.h fills tp_vparty,
 * opens it (tp_open(1)) and writes the result to the save (pk_save_edit). What can be chosen is ORRE_DIR/battle/data.txt
 * (switch-port/sd-extras.js, from the player's Colosseum disc), read by teambuild.c.
 * One translation unit with launcher.c (after ui.h and storypage.h: se_match, se_number).
 *
 * Sections: state, the data, drawing (the editor, the picker), doing things (A, left/right, B). */

/* ---------------------------------------------------------------- state */
#define TP_DATA ORRE_DIR "/battle/data.txt"

static TbData tp;
static int tp_state;               /* 0 not read, 1 ready, -1 no data (tp_why) */
static char tp_why[320];
static TbParty tp_vparty;          /* the Pokémon edited, as a party of one */
static int tp_vlevel;
static int tp_vsize, tp_vsize_was, tp_vsize_own;     /* its size in hundredths, as the save has it (-1: its personality's), and that one's */
static int tp_forms[TB_FORMS], tp_nforms, tp_form;   /* the forms it can be changed into (0: none), and the one it is */
static const char* tp_form_by;
static void pk_save_edit(void);
static void pk_change_form(int to);
static int dir_accel;   /* (launcher.c: the steps of a held direction) */
static void pk_receiver(TbReceiver* r);
static int tp_focus_back[2];
static int tp_pick_kind, tp_pick_slot, tp_pick_sel, tp_pick_first, tp_pick_n;
static int* tp_pick_list;
static char tp_pick_query[48];
enum { TPK_SPECIES, TPK_MOVE, TPK_ITEM, TPK_FORM };
/* the editor's fields (I_TB_F) */
enum { TF_DONE, TF_SPECIES, TF_NICK, TF_ITEM, TF_ABILITY, TF_NATURE, TF_GENDER, TF_SHINY, TF_BALL, TF_FRIEND, TF_HPTYPE, TF_HPSPREAD,
       TF_MOVE, TF_EV = TF_MOVE + 4, TF_IV = TF_EV + 6, TF_LEVEL = TF_IV + 6, TF_FORM, TF_SCALE };

/* ---------------------------------------------------------------- the data */
static int tp_ready(void)
{
    if (tp_state) return tp_state == 1;
    if (bl_take_tp(&tp)) { tp_state = 1; return 1; }   /* (bgload.h: read on its thread at the start) */
    char why[240];
    if (!tb_load(&tp, TP_DATA, why, sizeof why)) {
        snprintf(tp_why, sizeof tp_why, TRF("The Pokémon editor reads what a Pokémon can be from your Colosseum disc: switch-port/sd-extras.js "
                 "makes it on a PC (battle/data.txt in the Orre Launcher's folder). %s."), TR(why));
        tp_state = -1;
        colo_log("launcher: pokémon data: %s\n", why);
        return 0;
    }
    tp_state = 1;
    return 1;
}

static TbSet* tp_set(void) { return &tp_vparty.sets[0]; }
static const TbSpecies* tp_species_of(const TbParty* p, int id) { return tb_species(&tp, p ? p->gen : 3, id); }
/* the names as shown: the menu language's from the player's language pack (dexlang.h), else the data's English. The
 * data keeps its English: a save's default nickname and the Showdown text are made from it (teambuild.c). */
static const char* tp_sname(const TbParty* p, int id) { const TbSpecies* s = tp_species_of(p, id); return s ? dl_show_as(DL_NAME, s->name) : "?"; }
static const char* tp_mname(const TbParty* p, int id) { const TbMove* m = tb_move(&tp, p ? p->gen : 3, id); return !id ? "—" : m ? dl_show_as(DL_MOVE, m->name) : "?"; }
static const char* tp_iname(const TbParty* p, int id) { const TbItem* i = tb_item(&tp, p ? p->gen : 3, id); return !id ? "No item" : i ? dl_show_as(DL_ITEM, i->name) : "?"; }
/* the data file's own words (battle/data.txt: types, move kinds, how a move is learnt) in the menu language; the list
 * is here so launcher/i18n-template.js finds them for the translators */
static const char* tp_word(const char* w)
{
    static const char* const WORDS[] = {"Physical", "Special", "Status", "Tutor", "Earlier form", "Egg", "Normal", "Fighting", "Flying",
        "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel", "Fire", "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark", "Fairy"};
    for (size_t i = 0; i < sizeof WORDS / sizeof *WORDS; i++) if (!strcmp(w, WORDS[i])) return TR(WORDS[i]);
    return TR(w);
}
/* "Adamant (+Atk, -SpA)" (tb_nature_label) in the menu language: the nature's from the pack, the stats' from the menu file */
static const char* tp_nature(int nature, char* out, size_t n)
{
    char label[64], word[32] = "", up[16] = "", down[16] = "";
    tb_nature_label(nature, label, sizeof label);
    const char* name = dl_show_as(DL_NATURE, nature >= 0 && nature < 25 ? TB_NATURES[nature] : "");
    if (sscanf(label, "%31[^ ] (+%15[^,], -%15[^)])", word, up, down) == 3) snprintf(out, n, "%s (+%s, -%s)", name, TR(up), TR(down));
    else snprintf(out, n, "%s", name);
    return out;
}
/* a name the search finds: by the shown one or the English one */
static int tp_found(const char* en, const char* shown_name, const char* q) { return se_match(en, q) || (shown_name != en && se_match(shown_name, q)); }

/* ---------------------------------------------------------------- drawing: pieces */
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

/* ---------------------------------------------------------------- drawing: the editor
 * A dialog over the page: the Pokémon at the left, its fields, moves and Hidden Power, EVs and IVs across. */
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
        snprintf(t, sizeof t, "%s %d", TR(TB_STATS[i]), v[i]);
        tp_value(I_TB_F, kind + i, x + i * (cw + 12), y, cw, 36, NULL, t, 0);
    }
}

/* its size as the settings rows draw a slider, framed as the fields */
static void lg_slider_draw(const UiSlider* s);   /* (home_letsgo.h) */
#define TP_SIZE_EDGE 48   /* (the slider's bar ends this far in, as lg_slider_draw's) */
static int tp_size(void) { return tp_vsize < 0 ? tp_vsize_own : tp_vsize; }
static void tp_size_set(int v)
{
    v = v < TB_SIZE_MIN ? TB_SIZE_MIN : v > TB_SIZE_MAX ? TB_SIZE_MAX : v;
    tp_vsize = tp_vsize_was < 0 && v == tp_vsize_own ? -1 : v;   /* (back at its own: nothing to write) */
}
static float tp_size_row(float x, float y, float w)
{
    const float h = 56, f = (float)(tp_size() - TB_SIZE_MIN) / (TB_SIZE_MAX - TB_SIZE_MIN);
    char v[64];
    snprintf(v, sizeof v, TRF("Size: %s, %d.%02dx"), TR(tb_size_name(tp_size())), tp_size() / 100, tp_size() % 100);
    framed(x, y, w, h, 9, 1.5f, C->group_line, is_focused(I_TB_F, TF_SCALE) ? C->nav : C->group);
    if (skin) lg_slider_draw(&(UiSlider){{x, y, w, h - 4}, f, v, 255});
    else { text_box(F_SMALL, x, y + 2, w, h - 24, C->text, 255, v); slider_bar(x + TP_SIZE_EDGE, y + h - 16, w - 2 * TP_SIZE_EDGE, f); }
    hit(I_TB_F, TF_SCALE, x, y, w, h);
    return h;
}

static void tp_draw_editor(void)
{
    const TbParty* p = &tp_vparty;
    TbSet* s = tp_set();
    const float px0 = 50, py0 = 16, pw = 1180, ph = 644;   /* (ends clear of the foot line) */
    modal_s(px0, py0, pw, ph, 0x88);   /* (darker than the other dialogs) */
    char v[200];
    text(F_H2, px0 + 24, py0 + 18, C->text, 255, LEFT, "Edit Pokémon");
    button(I_TB_F, TF_DONE, px0 + pw - 24 - 110, py0 + 16, 110, 44, "Save", 1);
    /* the Pokémon and its level, at the left */
    const float lx = px0 + 24, lw = 280, ly = py0 + 76;
    group_box(lx, ly, lw, 160);
    tp_sprite(p, s->species, lx + 12, ly + 10, 64);
    {
        char nick[48];
        tb_nick_utf8(s, nick, sizeof nick);
        text(F_BODY, lx + 88, ly + 14, C->text, 255, LEFT, fit(F_BODY, nick[0] ? nick : tp_sname(p, s->species), lw - 100));
        text(F_TINY, lx + 88, ly + 44, C->muted, 255, LEFT, fit(F_TINY, tp_sname(p, s->species), lw - 100));
        char lv[16]; snprintf(lv, sizeof lv, "%d", tp_vlevel);
        tp_value(I_TB_F, TF_LEVEL, lx + 12, ly + 96, lw - 24, 40, "Level", lv, 1);
        float fy = ly + 176;
        if (tp_nforms) {
            tp_row(I_TB_F, TF_FORM, lx, &fy, lw, 40, 6, "Form", tp_sname(p, tp_form), 0);
            snprintf(v, sizeof v, TRF("In the 3DS and DS games, the %s does this. Its stats, type and ability change with it, and its own move too."), dl_show_as(DL_ITEM, tp_form_by));
            fy += text_wrap(F_TINY, lx, fy, lw, C->muted, 255, v, 1) + 12;
        }
        if (row_on("pokemonSizes")) fy += tp_size_row(lx, fy, lw) + 12;
        text_wrap(F_TINY, lx, fy, lw, C->muted, 255, "Save writes it into your save, after a backup of it. B leaves without saving.", 1);
    }
    const float ax = lx + lw + 30, aw = 380, bx = ax + aw + 30, bw = px0 + pw - 24 - bx, h = 38, g = 7;
    const TbSpecies* sp = tp_species_of(p, s->species);
    float y = ly;
    tp_row(I_TB_F, TF_SPECIES, ax, &y, aw, h, g, "Pokémon", tp_sname(p, s->species), 0);
    char nick[48];
    tb_nick_utf8(s, nick, sizeof nick);
    tp_row(I_TB_F, TF_NICK, ax, &y, aw, h, g, "Nickname", nick[0] ? nick : "(none)", 0);
    tp_row(I_TB_F, TF_ITEM, ax, &y, aw, h, g, "Held item", tp_iname(p, s->item), 0);
    const char* ab = "?";
    for (int a = 0; sp && a < sp->nab; a++) if (sp->ab[a].slot == s->ability) ab = dl_show_as(DL_ABILITY, sp->ab[a].name);
    snprintf(v, sizeof v, "%s%s", ab, s->ability == 2 ? TR(" (hidden)") : "");
    tp_row(I_TB_F, TF_ABILITY, ax, &y, aw, h, g, "Ability", v, 1);
    tp_row(I_TB_F, TF_NATURE, ax, &y, aw, h, g, "Nature", tp_nature(s->nature, v, sizeof v), 1);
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
    text(F_TINY, bx, qy - 22 + 6, C->title, 255, LEFT, "Moves");
    for (int m = 0; m < 4; m++) {
        const int mv = s->moves[m];
        const char* how = mv ? tb_learns(&tp, p->gen, 0, s->species, mv) : "";
        if (mv && !how) how = tb_learns(&tp, p->gen, 1, s->species, mv);
        snprintf(v, sizeof v, "%s%s", tp_mname(p, mv), mv && !how ? TR(" (can't learn)") : "");
        tp_row(I_TB_F, TF_MOVE + m, bx, &qy, bw, h, g, NULL, v, 0);
    }
    qy += 6;
    int st[6], base[6] = {0};
    for (int i = 0; sp && i < 6; i++) base[i] = sp->stats[i];
    tb_stats(base, s, tp_vlevel, st);
    snprintf(v, sizeof v, TRF("At level %d: %d HP · %d Atk · %d Def · %d SpA · %d SpD · %d Spe"), tp_vlevel, st[0], st[1], st[2], st[3], st[4], st[5]);
    text_wrap(F_TINY, bx, qy, bw, C->label, 255, v, 1);
    {   /* Hidden Power: the type to look through, the spread to apply (the type's own are listed) */
        const int ty = tp_hp_type_of(p, s), fx = tp_hp_fixed(p);
        const char* hp_type; int hp_power;
        tb_hidden_power_fixed(s->ivs, fx, &hp_type, &hp_power);
        static int16_t spreads[4 * TB_HP_MAX][6];
        int n, grp = 0;
        const int at = tp_hp_list(p, s, spreads, &n, &grp);
        snprintf(v, sizeof v, "%s%s", tp_word(tb_hp_type_name(ty)), strcmp(tb_hp_type_name(ty), hp_type) ? TR(" (look)") : "");
        tp_value(I_TB_F, TF_HPTYPE, bx, qy + 38, bw * 0.4f - 4, 36, "Type", v, 1);
        if (at >= 0) snprintf(v, sizeof v, "%d/%d/%d/%d/%d/%d", s->ivs[0], s->ivs[1], s->ivs[2], s->ivs[3], s->ivs[4], s->ivs[5]);
        else snprintf(v, sizeof v, "%s", tp_hp_browse >= 0 ? TR("Choose a spread") : TR("Custom"));
        tp_value(I_TB_F, TF_HPSPREAD, bx + bw * 0.4f + 4, qy + 38, bw * 0.6f - 4, 36, NULL, v, 1);
        snprintf(v, sizeof v, TRF("Hidden Power %s, %d%s%s · %s%s%s"), tp_word(hp_type), hp_power, at >= 0 ? " · " : "", at >= 0 ? TR(TB_HP_GROUPS[grp]) : "",
                 sp ? tp_word(sp->types[0]) : "", sp && sp->types[1][0] ? " / " : "", sp && sp->types[1][0] ? tp_word(sp->types[1]) : "");
        text(F_TINY, bx, qy + 80, C->muted, 255, LEFT, v);
    }
    /* EVs and IVs, across */
    const float ey = py0 + ph - 104;
    const float cw = (pw - 48 - 60) / 6;
    int total = 0;
    for (int i = 0; i < 6; i++) total += s->evs[i];
    snprintf(v, sizeof v, TRF("EVs (%d of 510)"), total);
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
    const TbParty* p = &tp_vparty;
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
    const TbParty* p = &tp_vparty;
    const TbGen* g = tb_gen(&tp, p->gen);
    free(tp_pick_list);
    tp_pick_list = NULL;
    tp_pick_n = 0;
    if (!g) return;
    const TbGen* fairy = &tp.g[TB_GFAIRY];
    tp_pick_list = malloc(sizeof(int) * (size_t)(g->nsp + g->nmv + g->nit + fairy->nmv + tp.g[TB_GSAVE].nit + 2));
    if (!tp_pick_list) return;
    if (tp_pick_kind == TPK_FORM) {   /* (as the item lists them, its base first) */
        for (int i = 0; i < tp_nforms; i++) if (tp_found(tp_species_of(p, tp_forms[i]) ? tp_species_of(p, tp_forms[i])->name : "?", tp_sname(p, tp_forms[i]), tp_pick_query)) tp_pick_list[tp_pick_n++] = tp_forms[i];
    } else if (tp_pick_kind == TPK_SPECIES) {
        for (int i = 0; i < g->nsp; i++)
            if (tb_valid_species(g->sp[i].id, p->gen) && tp_found(g->sp[i].name, dl_show_as(DL_NAME, g->sp[i].name), tp_pick_query)) tp_pick_list[tp_pick_n++] = g->sp[i].id;
    } else if (tp_pick_kind == TPK_MOVE) {
        if (!tp_pick_query[0]) tp_pick_list[tp_pick_n++] = 0;
        for (int i = 0; i < g->nmv; i++) if (g->mv[i].id <= tb_last_move(p->gen) && tp_found(g->mv[i].name, dl_show_as(DL_MOVE, g->mv[i].name), tp_pick_query)) tp_pick_list[tp_pick_n++] = g->mv[i].id;
        for (int i = 0; fairy->present && i < fairy->nmv; i++)   /* the Fairy type's (they play with Gen 6 types) */
            if (g->mv_index[fairy->mv[i].id] < 0 && tp_found(fairy->mv[i].name, dl_show_as(DL_MOVE, fairy->mv[i].name), tp_pick_query)) tp_pick_list[tp_pick_n++] = fairy->mv[i].id;
    } else {
        /* what a Pokémon of a save can carry with these settings (main.js saveEditCatalog); battle/data.txt from before it had them: the battle items */
        const TbGen* all = tp.g[TB_GSAVE].present ? &tp.g[TB_GSAVE] : NULL;
        TbReceiver r;
        pk_receiver(&r);
        if (!tp_pick_query[0]) tp_pick_list[tp_pick_n++] = 0;
        for (int i = 0; all && i < all->nit; i++)
            if (!tb_hold_problem(&tp, &r, all->it[i].id) && tp_found(all->it[i].name, dl_show_as(DL_ITEM, all->it[i].name), tp_pick_query)) tp_pick_list[tp_pick_n++] = all->it[i].id;
        for (int i = 0; !all && i < g->nit; i++) if (tp_found(g->it[i].name, dl_show_as(DL_ITEM, g->it[i].name), tp_pick_query)) tp_pick_list[tp_pick_n++] = g->it[i].id;
    }
    if (tp_pick_kind == TPK_MOVE) {
        const TbSet* ps = tp_set();
        for (int i = 0; i < tp_pick_n; i++) {
            const int m = tp_pick_list[i];
            if (m) tp_pick_learns[m & 4095] = tb_learns(&tp, p->gen, 1, ps->species, m) != NULL;
        }
    }
    if (tp_pick_kind != TPK_FORM) qsort(tp_pick_list, (size_t)tp_pick_n, sizeof(int), tp_pick_name_cmp);
    if (tp_pick_sel >= tp_pick_n) tp_pick_sel = tp_pick_n ? tp_pick_n - 1 : 0;
}

static void tp_open(int level)
{
    tp_focus_back[level - 1] = focus[page];
    tp_modal = level;
    focus[page] = 0;
    focused_kind = -1;
    focus_want(-1, -1);   /* (the focus put on purpose: focuskeep.h follows nothing of the view before) */
}
/* B, or done: the picker goes back to the editor, the editor to the page */
static void tp_close(void)
{
    if (!tp_modal) return;
    focus[page] = tp_focus_back[--tp_modal];
    focused_kind = -1;
    focus_want(-1, -1);
}

static void tp_pick_open(int kind, int slot)
{
    const TbSet* s = tp_set();
    tp_pick_kind = kind; tp_pick_slot = slot; tp_pick_sel = tp_pick_first = 0; tp_pick_query[0] = 0;
    tp_pick_make();
    const int now = kind == TPK_SPECIES ? s->species : kind == TPK_MOVE ? s->moves[slot] : kind == TPK_FORM ? tp_form : s->item;
    tp_open(2);
    for (int i = 0; i < tp_pick_n; i++) if (tp_pick_list[i] == now) { tp_pick_sel = i; tp_pick_first = i > 3 ? i - 3 : 0; focus[page] = 1 + (i - tp_pick_first); }
}

/* one row of the picker: its picture or name, and what it comes to at the right */
static void tp_pick_row(int i, float ry, float lx, float lw)
{
    const TbParty* p = &tp_vparty;
    const TbSet* s = tp_set();
    const int id = tp_pick_list[i];
    char d[160];
    d[0] = 0;
    if (tp_pick_kind == TPK_SPECIES || tp_pick_kind == TPK_FORM) {
        tp_sprite(p, id, lx + 10, ry + 1, 38);
        text(F_BODY, lx + 58, ry + 7, C->text, 255, LEFT, fit(F_BODY, tp_sname(p, id), lw - 330));
        const TbSpecies* sp = tp_species_of(p, id);
        if (sp) snprintf(d, sizeof d, "%s%s%s · %d %d %d %d %d %d", tp_word(sp->types[0]), sp->types[1][0] ? " / " : "", sp->types[1][0] ? tp_word(sp->types[1]) : "",
                         sp->stats[0], sp->stats[1], sp->stats[2], sp->stats[3], sp->stats[4], sp->stats[5]);
    } else if (tp_pick_kind == TPK_MOVE) {
        text(F_BODY, lx + 18, ry + 7, C->text, 255, LEFT, fit(F_BODY, tp_mname(p, id), lw - 360));
        const TbMove* m = tb_move(&tp, p->gen, id);
        const char* how = s && id ? tb_learns(&tp, p->gen, 1, s->species, id) : NULL;
        if (m) snprintf(d, sizeof d, "%s · %s · %s", tp_word(m->type), tp_word(m->cat), how ? tp_word(how) : TR("can't learn"));
    } else {
        text(F_BODY, lx + 18, ry + 7, C->text, 255, LEFT, fit(F_BODY, tp_iname(p, id), lw - 200));
        const TbItem* it = tb_item(&tp, p->gen, id);
        if (it && it->gen > 3) snprintf(d, sizeof d, TRF("Generation %d"), it->gen);
    }
    text(F_TINY, lx + lw - 18, ry + 11, C->muted, 255, RIGHT, fit(F_TINY, d, 320));
}

static void tp_draw_picker(void)
{
    static const char* const T[4] = {"Choose a Pokémon", "Choose a move", "Choose a held item", "Change form"};
    if (focused_kind == I_TB_PICK) tp_pick_sel = focused_arg;
    picker(600, T[tp_pick_kind], I_TB_PSEARCH, tp_pick_query, I_TB_PICK, &tp_pick_first, tp_pick_sel, tp_pick_n, tp_pick_row,
           "A  Choose     -  Search     B  Cancel");
}

/* the editor over the page, the picker over it (draw_pokemon, after the page) */
static void tp_draw_modal(void)
{
    if (!tp_modal) return;
    nitems = 0;   /* (only the dialog's items take the focus) */
    tp_draw_editor();
    if (tp_modal == 2) { nitems = 0; tp_draw_picker(); }
}

/* ---------------------------------------------------------------- doing things
 * A or a tap (tp_activate), left and right (tp_direction), B, -; the steps below change a field of the Pokémon. */

/* Hidden Power's IV spreads (team-builder.js: a type to look through, then a spread to apply; looking never changes the IVs) */
static int tp_hp_browse = -1;      /* the type looked at, -1 the set's own */
static const TbSet* tp_hp_for;
static int tp_hp_fixed(const TbParty* p) { return p->gen >= 6; }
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
    tb_clean_set(tp_set(), tp_vparty.gen);
}

static int tp_step_field(int f, int dir)
{
    TbParty* p = &tp_vparty;
    if (f == TF_SCALE) { tp_size_set(tp_size() + dir * dir_accel); return 1; }
    if (f == TF_LEVEL) { tp_vlevel = (tp_vlevel - 1 + dir + 100) % 100 + 1; return 1; }
    TbSet* s = tp_set();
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
    TbSet* s = tp_set();
    char typed[64];
    int n;
    switch (f) {
    case TF_DONE: pk_save_edit(); return;
    case TF_LEVEL: if (se_number("Level (1 to 100)", tp_vlevel, 100, &n) && n >= 1) tp_vlevel = n; return;
    case TF_FORM: tp_pick_open(TPK_FORM, 0); return;
    case TF_SCALE: if (se_number("Size in percent (30 to 200)", tp_size(), TB_SIZE_MAX, &n)) tp_size_set(n); return;
    case TF_SPECIES: tp_pick_open(TPK_SPECIES, 0); return;
    case TF_ITEM: tp_pick_open(TPK_ITEM, 0); return;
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
    case TF_ABILITY: case TF_NATURE: case TF_GENDER: case TF_BALL: case TF_HPTYPE: case TF_HPSPREAD: tp_step_field(f, 1); return;
    }
    if (f >= TF_MOVE && f < TF_MOVE + 4) tp_pick_open(TPK_MOVE, f - TF_MOVE);
    else if (f >= TF_EV && f < TF_IV + 6) {
        const int ev = f < TF_IV, i = ev ? f - TF_EV : f - TF_IV;
        char h[48];
        snprintf(h, sizeof h, TRF("%s %s (0 to %d)"), ev ? TR("EV") : TR("IV"), i == 5 ? TR("Speed ") : TR(TB_STAT_NAMES[i]), ev ? 252 : 31);   /* (the stat: "Speed " is Initiative, "Speed" the settings' Tempo; teambuild.c's names stay English, the PC's data) */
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
    const TbParty* p = &tp_vparty;
    TbSet* s = tp_set();
    if (tp_pick_kind == TPK_FORM) { tp_close(); pk_change_form(id); return; }
    if (tp_pick_kind == TPK_SPECIES) {
        const TbSet was = *s;
        tb_default_set(s, id);
        s->item = was.item; s->nature = was.nature; s->ball = was.ball; s->shiny = was.shiny; s->friendship = was.friendship;
        memcpy(s->evs, was.evs, sizeof s->evs); memcpy(s->ivs, was.ivs, sizeof s->ivs);
        for (int m = 0; m < 4; m++) if (tb_learns(&tp, p->gen, 1, id, was.moves[m])) s->moves[m] = was.moves[m];
        const TbSpecies* sp = tp_species_of(p, id);
        char gs[2];
        const int ng = tb_genders(sp ? sp->gender : 255, gs);
        s->gender = ng == 2 && (was.gender == 'M' || was.gender == 'F') ? was.gender : ng ? gs[0] : 0;
    } else if (tp_pick_kind == TPK_MOVE) {
        for (int m = 0; m < 4; m++) if (id && m != tp_pick_slot && s->moves[m] == id) { say("It knows that move already."); return; }
        s->moves[tp_pick_slot] = (int16_t)id;
    } else s->item = (int16_t)id;
    tp_set_done();
    tp_close();
}

/* A or a tap on one of the editor's items */
static void tp_activate(int kind, int arg)
{
    switch (kind) {
    case I_TB_F: tp_field(arg); return;
    case I_TB_PICK: if (arg < tp_pick_n) tp_picked(tp_pick_list[arg]); return;
    case I_TB_PSEARCH: {
        char s[48];
        keyboard("Search", NULL, "A name, or part of one", tp_pick_query, 30, s, sizeof s);
        snprintf(tp_pick_query, sizeof tp_pick_query, "%s", s);
        tp_pick_sel = tp_pick_first = 0;
        tp_pick_make();
        return;
    }
    }
}

/* a touch on the size's slider (w wide), x from its left */
static void tp_size_touch(float x, float w)
{
    const float at = (x - TP_SIZE_EDGE) / (w - 2 * TP_SIZE_EDGE);
    tp_size_set(TB_SIZE_MIN + (int)roundf(fminf(1, fmaxf(0, at)) * (TB_SIZE_MAX - TB_SIZE_MIN)));
}

/* left or right on a field: 1 when it changed something */
static int tp_direction(int dir) { return focused_kind == I_TB_F && tp_step_field(focused_arg, dir); }

/* B: a dialog closes */
static void tp_back(void) { tp_close(); }

/* -: the picker's search */
static void tp_minus(void) { if (tp_modal == 2) tp_activate(I_TB_PSEARCH, 0); }
