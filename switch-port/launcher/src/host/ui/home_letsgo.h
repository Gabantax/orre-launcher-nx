/* The menu's Let's Go look (COLO_LAUNCHER_MENU=letsgo in the game's settings.txt; home.h nui_style): the main menu and
 * Settings as they were before the music player look (2026-12-20): soft cards and pills, each game's own accent colour,
 * a ringed focus; dark only, the buttons in the foot line as everywhere (neutral). Its own widgets (lg_*: the cards and
 * pills of before) and colours, the rest shared. Included by home.h. */

/* the look's own colours: the old dark palette of each game */
static const NuiSkin LG_SKIN[2] = {
    {0, 0xe8871a, 0xffb347, 0xf3c55b, 0x1b1a1d, 0x232023, 0x16161a, 0xf2f2f4, 0xb8691c, 0x2e1207,
     {0, 0, 0, 0, 0xe8871a, 0xffffff, 0x7a3f04,
      {0x1d1c1f, 0x2e2c31, 0x3c393f, 0x38353b, 0xf1eee9, 0xdedad4, 0xa29d97, 0xffbd63, 0xc8c3bc, 0xffffff, 0x55401f, 0x262428, 0xe8871a, 0x55515a, 0xffb347},
      {0x1d1c1f, 0x2e2c31, 0x3c393f, 0x38353b, 0xf1eee9, 0xdedad4, 0xa29d97, 0xffbd63, 0xc8c3bc, 0xffffff, 0x55401f, 0x262428, 0xe8871a, 0x55515a, 0xffb347}}},
    {1, 0x7a5be6, 0xa48bff, 0x66d6e6, 0x1a1a20, 0x211f2a, 0x16161a, 0xf2f2f4, 0x5a3db0, 0x140e2c,
     {0, 0, 0, 0, 0x7a5be6, 0xffffff, 0x35247f,
      {0x1c1b23, 0x2c2b36, 0x3a3846, 0x363441, 0xf0eef7, 0xdcd9e8, 0x9f9cb0, 0xb9a5ff, 0xc5c2d6, 0xffffff, 0x3c3264, 0x25242e, 0x7a5be6, 0x514f61, 0xa48bff},
      {0x1c1b23, 0x2c2b36, 0x3a3846, 0x363441, 0xf0eef7, 0xdcd9e8, 0x9f9cb0, 0xb9a5ff, 0xc5c2d6, 0xffffff, 0x3c3264, 0x25242e, 0x7a5be6, 0x514f61, 0xa48bff}}},
};
#define skin (&LG_SKIN[nui.xd])        /* (in this file only: the look's own accent) */
#define C (&LG_SKIN[nui.xd].pal.dark)  /* (and its own colours) */

/* a card with its soft shadow */
static void lg_card(float x, float y, float w, float h, float r, unsigned c, int alpha)
{
    nui_box(x + 2, y + 7, w - 4, h, r, 0x000000, 16);
    nui_box(x, y + 3, w, h, r, 0x000000, 26);
    nui_box(x, y, w, h, r, c, alpha);
}
/* the focus: a ring round the element (skin.h nui_focus_flush draws it) */
static void lg_focus(float x, float y, float w, float h, float r) { nui_focus(x, y, w, h, r); nui_focus_ring = skin->light; }
static void lg_header(const char* title, float h) { text(F_H1, 30, h / 2 - 30, C->text, 255, LEFT, title); }

static void lg_button_draw(const UiButton* b)
{
    const UiRect r = b->at;
    nui_box(r.x, r.y, r.w, r.h, nui_round(r.h), b->chosen ? skin->accent : b->enabled ? C->group : C->nav, 255);
    text_box(b->font, r.x, r.y, r.w, r.h, b->chosen ? 0xffffff : b->enabled ? C->tab_active : C->muted, 255, b->label);
}
static void lg_row_draw(const UiRow* row)
{
    const UiRect a = row->at;
    const unsigned c = row->chosen ? C->tab_active_bg : C->group;
    if (row->card) lg_card(a.x, a.y, a.w, a.h, row->r, c, 255);
    else nui_box(a.x, a.y, a.w, a.h, row->r, c, 255);
}
static void lg_choice_draw(const UiChoice* c)
{
    const UiRect a = c->at;
    const float w = a.w / c->n;
    nui_box(a.x - 4, a.y - 4, a.w + 8, a.h + 8, (a.h + 8) / 2, C->nav, 255);
    for (int i = 0; i < c->n; i++) {
        if (i == c->chosen) nui_box(a.x + i * w, a.y, w, a.h, a.h / 2, skin->accent, c->alpha);
        text_box(F_BODY, a.x + i * w, a.y, w, a.h, i == c->chosen ? 0xffffff : C->muted, c->alpha, c->labels[i]);
    }
}
static void lg_picker_draw(const UiPicker* p)
{
    const UiRect a = p->at;
    const float mid = a.y + a.h / 2;
    const unsigned c = p->lit ? skin->accent : C->muted;
    nui_tri(a.x + 26, mid - 9, a.x + 12, mid, a.x + 26, mid + 9, c, p->lit ? p->alpha : p->alpha / 2);
    nui_tri(a.x + a.w - 26, mid - 9, a.x + a.w - 12, mid, a.x + a.w - 26, mid + 9, c, p->lit ? p->alpha : p->alpha / 2);
    text_box(F_LABEL, a.x, a.y, a.w, a.h, C->text, p->alpha, p->value);
}
static void lg_meter_draw(const UiMeter* m)
{
    nui_box(m->x, m->y, m->w, 8, 4, C->toggle_off, m->alpha * 6 / 10);
    nui_box(m->x, m->y, fmaxf(8, m->w * fminf(1, fmaxf(0, m->f))), 8, 4, m->colour, m->alpha);
}
static void lg_slider_draw(const UiSlider* s)
{
    const UiRect a = s->at;
    const float tx = a.x + 48, tw = a.w - 96, ty = a.y + a.h - 12;
    text_box(F_LABEL, a.x, a.y, a.w, a.h - 18, C->text, s->alpha, s->value);
    lg_meter_draw(&(UiMeter){tx, ty, tw, s->f, skin->accent, s->alpha});
    nui_box(tx + tw * s->f - 8, ty - 4, 16, 16, 8, 0xffffff, s->alpha);
}

static void lg_music_badge(float x, float y)
{
    if (title_music_enabled()) return;
    const int held = page == P_JUKEBOX || page == P_STORY || page == P_SETTINGS || page == P_POKEDEX;
    const char* t = held ? "Music off: hold" : "Music off";
    const float w = text_width(F_BODY, t) + 56;
    lg_card(x + 160 - w, y, w, 34, 17, skin->accent, 255);
    text_mid(F_BODY, x + 160 - w + 16, y + 17, 0xffffff, 255, LEFT, t);
    nui_box(x + 128, y + 7, 20, 20, 10, 0xffffff, 255);
    fill(x + 133, y + 15.5f, 10, 3, skin->accent, 255);
}
static void lg_bar(int n, int kind, int arg, float y, const char* label, float age)
{
    const int on = is_focused(kind, arg);
    nui.out[n] += ((on ? 1.0f : 0.0f) - nui.out[n]) * 0.3f;
    const float o = nui.out[n], x = 700 - 26 * o + 620 * (1 - nui_ease((age - n * 0.025f) / 0.28f)), w = 540 + 26 * o;
    lg_card(x, y, w, 62, 31, C->group, 255);
    nui_box(x + 8, y + 8, 46, 46, 23, skin->accent, 255);
    nui_icon_s(arg, x + 31, y + 31, 1, skin->accent);
    text_mid(F_H2, x + 72, y + 31, C->text, 255, LEFT, label);
    if (on) lg_focus(x, y, w, 62, 31);
    item(kind, arg, x, y, w, 62, 0);
}

static void lg_menu(float age)
{
    const NuiSkin* k = skin;
    const int cur = this_game();
    nui_backdrop(2);
    lg_header("Main menu", 84);
    text(F_LABEL, 1244, 52, C->muted, 255, RIGHT, ld->games[cur].name);
    if (!focus[P_PLAY] && nui.sel && age < 0.05f) focus[P_PLAY] = nui.sel;   /* back where it was */

    /* Play: the large panel, with the save that goes on */
    const int on = is_focused(I_PLAY, 0);
    const float in = nui_ease(age / 0.3f), x = 64 - 640 * (1 - in), y = 124, w = 548, h = 504;
    lg_card(x, y, w, h, 34, C->group, 255);
    const Art* a = &art[cur];
    if (a->logo && a->aspect > 0) {
        const float lw = fminf(440, 180 * a->aspect), lh = lw / a->aspect;
        SDL_RenderCopyF(ren, a->logo, NULL, &(SDL_FRect){x + w / 2 - lw / 2, y + 130 - lh / 2, lw, lh});
    }
    const SaveSlot* slot = NULL;
    for (int i = 0; i < nsslots; i++) if (sslots[i].active) slot = &sslots[i];
    nui_box(x + 32, y + 240, w - 64, 106, 22, C->nav, 255);
    char line[96];
    if (slot && slot->has_save) {
        if (slot->trainer[0]) snprintf(line, sizeof line, "%s", slot->trainer); else snprintf(line, sizeof line, TRF("Save %d"), slot->n);
        text(F_H2, x + w / 2, y + 256, C->text, 255, CENTER, fit(F_H2, line, w - 100));
        text(F_BODY, x + w / 2, y + 300, C->muted, 255, CENTER, fit(F_BODY, slot->detail, w - 90));
    } else text(F_H2, x + w / 2, y + 276, C->text, 255, CENTER, "No saved game yet.");
    text(F_SMALL, x + w / 2, y + 362, C->muted, 255, CENTER, fit(F_SMALL, !save_files ? "" : auto_backups ? "Your saves are backed up before each start." : "Back up automatically is off (Saves).", w - 60));
    nui_box(x + 60, y + h - 100, w - 120, 68, 34, k->accent, 255);
    text_box(F_PLAY, x + 60, y + h - 100, w - 120, 68, 0xffffff, 255, ld->str->play);
    if (on) lg_focus(x + 60, y + h - 100, w - 120, 68, 34);
    item(I_PLAY, 0, x, y, w, h, 0);

    static const int PLACE[] = {P_SAVES, P_POKEMON, P_POKEDEX, P_CUSTOMIZE, P_STORY, P_JUKEBOX, P_SETTINGS};
    for (int i = 0; i < 7; i++) lg_bar(i, I_TILE, PLACE[i], 116 + i * 75, page_name(PLACE[i]), age);
    if (focused_kind == I_TILE || focused_kind == I_PLAY) nui.sel = focus[P_PLAY];
    lg_music_badge(1056, 26);
}

/* ---------------------------------------------------------------- Settings */
/* a row's value in the CTRL_W at its right end (tap() takes a touch's left half there as "less") */
static void lg_value(const LRow* r, int i, float x, float y, int on, int off)
{
    const LOpt* o = &r->opts[effective(i)];
    const int a = off ? 100 : 255;
    float wide = 0;
    if (r->kind == LK_SELECT && r->nopts <= 3)
        for (int c = 0; c < r->nopts; c++) wide = fmaxf(wide, text_width(F_BODY, r->opts[c].label));
    if (r->kind == LK_SWITCH || (r->kind == LK_SELECT && r->nopts <= 3 && (wide + 22) * r->nopts <= CTRL_W)) {
        static const char* const onoff[2] = {"Off", "On"};
        const int n = r->kind == LK_SWITCH ? 2 : r->nopts;
        const char* labels[3];
        for (int c = 0; c < n; c++) labels[c] = r->kind == LK_SWITCH ? onoff[c] : r->opts[c].label;
        const float w = fminf(140, CTRL_W / n);
        lg_choice_draw(&(UiChoice){{x + CTRL_W - n * w, y + 13, n * w, 32}, labels, n, r->kind == LK_SWITCH ? !strcmp(o->value, "true") : effective(i), a});
    } else if (r->kind >= LK_TEXT) text_mid(F_BODY, x + CTRL_W - 12, y + 29, 0xffffff, a, RIGHT, row_shown(i));   /* (Seed: the seed; New seed: nothing) */
    else if (r->kind == LK_SELECT) lg_picker_draw(&(UiPicker){{x, y + 6, CTRL_W, 45}, fit(F_LABEL, o->label, CTRL_W - 70), on, a});
    else lg_slider_draw(&(UiSlider){{x, y + 4, CTRL_W, 50}, r->nopts > 1 ? (float)effective(i) / (r->nopts - 1) : 0, o->label, a});
}

/* one row: a soft pill, the chosen one ringed */
static float lg_row(int n, int on, float y, float age)
{
    const float x = 50 + 500 * (1 - nui_ease((age - n * 0.02f) / 0.25f));
    lg_row_draw(&(UiRow){{x, y, 1180, 57}, UI_STYLE.row_r, on, 1});
    if (on) lg_focus(x, y, 1180, 57, 20);
    return x;
}

static void lg_manage(float age, const char** help)
{
    if (mn_for != gm || mn_dirty) mn_start(0);
    pthread_mutex_lock(&mn_mu);
    const int busy = mn_busy, deleting = mn_deleting, verdict = mn_verdict;
    mn_verdict = 0;
    pthread_mutex_unlock(&mn_mu);
    if (verdict) say(verdict == 1 ? "Deleted." : "Some files could not be deleted.");
    static const char* const title[MN_N] = {"Logs", "Crash reports", "Shader cache", "Launcher pictures"};
    static const char* const note[MN_N] = {
        "What each start of the game wrote. The newest log stays.",
        "Written when the game crashes.",
        "The prepared shaders. The first start after deleting takes a few minutes.",
        "The game's logo and backdrop, read from your disc again at the next start."};
    const char* const wait = deleting ? "deleting..." : "counting...";
    float y = 110;
    char s[32], v[200];
    for (int c = 0; c < MN_N; c++, y += 62) {
        const int can = !busy && mn[c].files > 0, on = is_focused(I_MN_DELETE, c);
        const float x = lg_row(c, on, y, age);
        const unsigned ink = C->text;
        mn_fmt(mn[c].bytes, s, sizeof s);
        text(F_H2, x + 52, y + 13, ink, 255, LEFT, title[c]);
        text(F_LABEL, x + 900, y + 16, ink, 255, RIGHT, busy ? wait : mn[c].files ? s : TR("none"));
        lg_button_draw(&(UiButton){{x + 950, y + 10, 160, 38}, "Delete", F_BODY, can, can});
        item(I_MN_DELETE, c, x, y, 1180, 58, 0);
        if (on) *help = note[c];
    }
    {
        const int on = is_focused(I_MN_CLEAN, 0);
        const float x = lg_row(MN_N, on, y, age);
        text(F_H2, x + 52, y + 13, C->text, 255, LEFT, T_clean);
        item(I_MN_CLEAN, 0, x, y, 1180, 58, 0);
        if (on) *help = "The logs, the crash reports and the launcher's picture cache.";
    }
    y += 76;
    if (busy) snprintf(v, sizeof v, TRF("Counting the SD card..."));
    else {
        char fr[32], tot[32], bk[32];
        mn_fmt(mn_free, fr, sizeof fr); mn_fmt(mn_total, tot, sizeof tot); mn_fmt(mn_backups, bk, sizeof bk);
        if (mn_free >= 0) snprintf(v, sizeof v, TRF("%s free of %s on the SD card"), fr, tot);
        else snprintf(v, sizeof v, TRF("The SD card's size could not be read."));
        char l[200];
        snprintf(l, sizeof l, TRF("Save backups take %s (Saves page). They are never deleted here."), bk);
        text(F_BODY, 80, y + 26, C->muted, 255, LEFT, l);
    }
    text(F_BODY, 80, y, C->muted, 255, LEFT, v);
}

static void lg_settings(float age)
{
    const NuiSkin* k = skin;
    in_nav = 0;   /* (no list of sections to be in: ZL / ZR change them) */
    nui_backdrop(2);
    lg_header(ld->str->settings, 92);
    lg_music_badge(390, 30);

    const int n = nsections();
    if (set_search[0]) {
        char q[128];
        snprintf(q, sizeof q, TRF("Search: %s"), set_search);
        text(F_H2, 860, 30, k->line, 255, CENTER, q);
    } else {
        /* one section named, ZL and ZR beside it, a mark for each below */
        const char* name = subtab < ld->ntabs ? ld->tabs[subtab].name : T_tab_manage;
        lg_card(656, 22, 420, 48, 24, C->group, 255);
        text_box(F_H2, 656, 22, 420, 48, C->text, 255, name);
        ui_chevron(626, 46, -1, C->muted, 255);
        ui_chevron(1110, 46, 1, C->muted, 255);
        item(I_SUBTAB, (subtab + n - 1) % n, 570, 0, 70, 80, 0);
        item(I_SUBTAB, (subtab + 1) % n, 1090, 0, 80, 80, 0);
        for (int t = 0; t < n; t++) nui_box(866 - n * 8 + t * 16, 77, 8, 8, 4, t == subtab ? k->accent : C->muted, t == subtab ? 255 : 110);
    }

    static short list[1024], tab_of[1024];
    int nl = 0;
    static int man_shown;
    const char* help = NULL;
    char where[240] = "";
    if (!set_search[0] && subtab == ld->ntabs) {
        if (!man_shown) man_enter();
        man_shown = 1;
        lg_manage(age, &help);
    } else {
        man_shown = 0;
        if (set_search[0]) {
            for (int t = 0; t < ld->ntabs; t++)
                for (int j = 0; j < ld->tabs[t].n && nl < 1024; j++)
                    if (search_hit(t, ld->tabs[t].first + j)) { list[nl] = (short)(ld->tabs[t].first + j); tab_of[nl++] = (short)t; }
        } else
            for (int j = 0; j < ld->tabs[subtab].n && nl < 1024; j++) { list[nl] = (short)(ld->tabs[subtab].first + j); tab_of[nl++] = (short)subtab; }
        const int rows = 7;
        int sel = 0;
        for (int j = 0; j < nl; j++) if (focused_kind == I_ROW && list[j] == focused_arg) sel = j;
        static int of_tab = -1;
        if (of_tab != subtab) { of_tab = subtab; nui.first = 0; }
        /* a finger dragging the list: launcher.c moves settings_scroll, taken here as steps of the focus */
        if (fabsf(settings_scroll - nui.drag) < 600) {
            static float left;
            left += settings_scroll - nui.drag;
            while (left > 40) { focus[page]++; left -= 62; }
            while (left < -40 && focus[page] > 0) { focus[page]--; left += 62; }
        }
        settings_scroll = nui.drag = 1000;
        list_follow(I_ROW, &nui.first, sel, rows, nl);
        if (nui.first > nl - rows) nui.first = nl > rows ? nl - rows : 0;
        if (!nl) text(F_LABEL, 70, 130, C->text, 255, LEFT, "No settings match. Try another word, like \"shiny\", \"speed\" or \"seed\".");
        LIST_EACH(j, nui.first, rows, nl) {
            const int i = list[j];
            const LRow* r = &ld->rows[i];
            const float y = 110 + (j - nui.first) * 64;
            const int on = is_focused(I_ROW, i), off = held(i) || !dep_on(i);
            const float x = lg_row(j - nui.first, on, y, age);
            /* tap() looks for the value at the item's right end less CTRL_W + 20 */
            const float iw = 1180, vx = x + iw - CTRL_W - 20;
            text_mid(F_H2, x + 36, y + 29, C->text, off ? 110 : 255, LEFT, fit(F_H2, r->label, vx - x - 80));
            lg_value(r, i, vx, y, on, off);
            item(I_ROW, i, x, y, iw, 58, 0);
            if (on) {
                const char* note = own_note(i);
                help = note[0] ? note : held(i) ? ld->locked_note : r->help[0] ? r->help : "Changes count at the next Play.";
                if (!strcmp(ld->tabs[tab_of[j]].name, r->group)) snprintf(where, sizeof where, "%s", TR(r->group));
                else snprintf(where, sizeof where, "%s  /  %s", TR(ld->tabs[tab_of[j]].name), TR(r->group));
            }
        }
        if (nl > rows) {   /* where in the list */
            const float th = 440, knob = fmaxf(36, th * rows / nl);
            nui_box(1250, 112, 8, th, 4, C->group_line, 255);
            nui_box(1250, 112 + (th - knob) * nui.first / (nl - rows), 8, knob, 4, k->accent, 255);
        }
    }

    /* the message strip: what the chosen row does */
    lg_card(40, 562, 1200, 108, 24, C->sheet, 240);
    if (where[0]) nui_head(F_BODY, 64, 574, C->title, 255, LEFT, where, 0);
    if (help) {
        const float h = text_wrap(F_LABEL, 0, 0, 1150, 0, 0, help, 0);
        const int font = h <= 40 ? F_LABEL : F_BODY;
        SDL_Rect clip = {40, 598, 1200, 68};
        SDL_RenderSetClipRect(ren, &clip);
        text_wrap(font, 64, 600, 1150, C->text, 255, help, 1);
        SDL_RenderSetClipRect(ren, NULL);
    }
}


#undef skin
#undef C
