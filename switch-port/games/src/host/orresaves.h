/* Switch only: the title's save list (host/saveslots.c: New Game asks where, Continue which) in the Orre Launcher's look,
 * as its numbered lists are drawn (launcher/src/host/ui/widgets.h ui_list_row_draw): the game dimmed behind, the
 * question at the top left under a small NEW GAME or CONTINUE, a row each with its number, the trainer and what the
 * save holds, when it was saved at the right end; the chosen one white with the gold line. saveslots.c includes this in
 * place of its own draw (port patch 99zzzzo-switch-orre-look-save-list) and its state is read here: rows, nrows, first,
 * sel, mode, current, is_new, row_text, when, VISIBLE. */
#include "orrepanel.h"

static void draw(int pw, int ph)
{
    static OrreCanvas c;
    static int shown_before;
    const double t0 = orre_ms();
    if (!orre_canvas_shaded(&c, pw, ph)) return;
    const OrreScreen s = orre_screen(&c);

    orre_header(&s, mode == MODE_NEW ? "NEW GAME" : "CONTINUE",
                i18n_tr(mode == MODE_NEW ? "Where should the new game be saved?" : "Which save do you want to play?"));
    const float row_h = 74, num_x = ORRE_LIST_X + 14, x = ORRE_LIST_X + 44, w = ORRE_LIST_W - 44, right = x + w;
    const int shown = nrows < VISIBLE ? nrows : VISIBLE;
    for (int k = 0; k < shown; k++) {
        const int i = first + k, on = i == sel, new_save = is_new(i);
        const ColoCardSlot* r = &rows[i];
        const float y = ORRE_LIST_Y + 8 + k * row_h, mid = y + row_h / 2;
        char title[96], sub[200], stamp[48], num[8];
        row_text(r, i, title, sizeof title, sub, sizeof sub);
        /* the number (or a + for a new save), as the launcher's lists number their rows */
        if (new_save) {
            orre_fill(&s, num_x - 7, mid - 1, 14, 2, on ? ORRE_WHITE : ORRE_GOLD, 255);
            orre_fill(&s, num_x - 1, mid - 7, 2, 14, on ? ORRE_WHITE : ORRE_GOLD, 255);
        } else {
            snprintf(num, sizeof num, "%02d", r->n);
            orre_text_raw(&s, num_x, mid, ORRE_F_SMALL, on ? ORRE_WHITE : ORRE_DIM, 255, ORRE_CENTER, num);
        }
        /* the right end: when it was saved, and its slot */
        float room = w - 8;
        if (!new_save && r->has_save) {
            when(stamp, sizeof stamp, r->saved);
            room -= orre_text_width_raw(&s, ORRE_F_BODY, stamp) + 28;
            orre_text_raw(&s, right, mid - 11, ORRE_F_BODY, on ? ORRE_WHITE : ORRE_GREY, 255, ORRE_RIGHT, stamp);
        }
        char slot[24];
        snprintf(slot, sizeof slot, i18n_trf("Save %d"), r->n);
        orre_text_raw(&s, right, mid + 14, ORRE_F_SMALL, ORRE_DIM, 255, ORRE_RIGHT, slot);
        /* the name, a word about it (in use, last played; overwritten, gold), and what is in it */
        const char* tag = NULL;
        unsigned tag_ink = ORRE_DIM;
        if (!new_save && r->n == current) tag = mode == MODE_NEW ? "IN USE" : "LAST PLAYED";
        if (mode == MODE_NEW && !new_save && on) { tag = "OVERWRITE"; tag_ink = ORRE_GOLD_LIGHT; }
        const float tag_w = tag ? orre_text_width(&s, ORRE_F_TINY, tag) + 16 : 0;
        const char* name = orre_fit(&s, ORRE_F_LABEL, title, room - tag_w);
        const float nw = orre_text_raw(&s, x, mid - 11, ORRE_F_LABEL, new_save ? (on ? ORRE_WHITE : ORRE_GOLD) : on ? ORRE_WHITE : ORRE_GREY,
                                       255, ORRE_LEFT, name);
        if (tag) orre_text(&s, x + nw + 16, mid - 10, ORRE_F_TINY, tag_ink, 255, ORRE_LEFT, tag);
        orre_text_raw(&s, x, mid + 14, ORRE_F_SMALL, on ? ORRE_HELP : ORRE_DIM, 255, ORRE_LEFT, orre_fit(&s, ORRE_F_SMALL, sub, w - 140));
        orre_hair(&s, x, y + row_h - 1, w, ORRE_LINE, 255);
        if (on) orre_focus(&s, x, y, w, row_h);
    }
    orre_scroll(&s, right + 24, ORRE_LIST_Y + 16, VISIBLE * row_h - 16, first, VISIBLE, nrows);

    char hints[160];
    snprintf(hints, sizeof hints, "A  %s   B  Back",
             mode == MODE_CONTINUE ? "Play this save" : is_new(sel) ? "Start a new save" : "Start over on this save");
    orre_hints(&s, hints);

    GXPC_GamePanelLeft(-1);
    GXPC_GamePanelTop(-1);
    GXPC_GamePanel(c.px, c.w, c.h, ORRE_VEIL);
    orre_drawn("saves", t0, !shown_before);
    shown_before = 1;
}
