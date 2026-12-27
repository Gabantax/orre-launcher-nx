/* Switch only: the in-game Settings screen (host/settingsmenu.c) in the Orre Launcher's look, as its Settings page draws
 * (launcher/src/host/ui/home.h nui_settings): the game dimmed behind, the page's name at the top left under a small
 * "Settings · 1 / 3", the rows across the screen (white and a gold line when chosen, the value at the right end between
 * thin arrows), what the chosen row does under them, the buttons in the foot line. settingsmenu.c includes this in place
 * of its own draw_row and draw (port patch 142-switch-orre-look-settings): it reads that file's state (page, sel,
 * first, note, PAGES_SHOWN ...), so it compiles against it and nothing else. */
#include "orrepanel.h"

static void draw(int pic_w, int pic_h)
{
    static OrreCanvas c;
    static int shown_before;   /* (the log names the first drawing, and any slow one) */
    const double t0 = orre_ms();
    if (!orre_canvas_shaded(&c, pic_w, pic_h)) return;
    const OrreScreen s = orre_screen(&c);

    /* the top: which page (L / R) and whether a change is kept */
    char caption[160];
    snprintf(caption, sizeof caption, "%s  \xC2\xB7  %d / %d", i18n_tr("Settings"), page + 1, (int)PAGES_SHOWN);
    orre_header(&s, caption, i18n_tr(colo_settings_page_name(page)));
    const float cw = orre_text_width_raw(&s, ORRE_F_BODY, caption);
    orre_chevron(&s, ORRE_LIST_X + cw + 22, ORRE_CAPTION_MID, -1, ORRE_GREY, 255);
    orre_chevron(&s, ORRE_LIST_X + cw + 48, ORRE_CAPTION_MID, 1, ORRE_GREY, 255);
    orre_text(&s, ORRE_LIST_X + ORRE_LIST_W, ORRE_CAPTION_MID, ORRE_F_BODY, ORRE_DIM, 255, ORRE_RIGHT,
              colo_settings_kept() ? "Changes are kept for next time." : "Changes last until the game closes.");

    /* the rows */
    const int n = row_count();
    if (n == 0)
        orre_text(&s, ORRE_LIST_X, ORRE_LIST_Y + ORRE_LIST_ROW / 2, ORRE_F_LABEL, ORRE_GREY, 255, ORRE_LEFT,
                  "Nothing here can be changed on this computer.");
    for (int i = first[page]; i < n && i < first[page] + VISIBLE_ROWS; i++) {
        const ColoSettingRow* r = colo_settings_row(page, i);
        const PortSetting* ps = r->s;
        char value[64];
        if (!strcmp(ps->id, SHADERPAGE_PACK)) snprintf(value, sizeof value, "%s", ps->valueName(ps->get()));
        else shown_name(ps->valueName(ps->get()), value, sizeof value);
        const float y = ORRE_LIST_Y + (i - first[page]) * ORRE_LIST_ROW;
        const int on = i == sel[page];
        const float mid = orre_row(&s, ORRE_LIST_X, ORRE_LIST_W, y, ORRE_LIST_ROW, r->label, value, on, 0, r->kind != COLO_ROW_ACTION);
        if (r->kind == COLO_ROW_SLIDER) {   /* (a slider's place too: a short line before its value, gold up to it) */
            const int count = ps->count();
            const float vw = orre_text_width_raw(&s, ORRE_F_BODY, value), end = ORRE_LIST_X + ORRE_LIST_W - (on ? 26 : 0) - vw - (on ? 34 : 18);
            orre_progress(&s, end - 160, mid - 1, 160, count > 1 ? (double)ps->get() / (count - 1) : 0);
        }
    }
    orre_scroll(&s, ORRE_LIST_X + ORRE_LIST_W + 24, ORRE_LIST_Y + 8, VISIBLE_ROWS * ORRE_LIST_ROW - 16, first[page], VISIBLE_ROWS, n);

    /* under the rows: a note (gold), and what the chosen row does */
    const ColoSettingRow* r = n ? colo_settings_row(page, sel[page]) : NULL;
    if (note) orre_text(&s, ORRE_LIST_X, ORRE_WHERE_Y, ORRE_F_BODY, ORRE_GOLD_LIGHT, 255, ORRE_LEFT, note);
    char lines[3][256];
    const int nl = r ? orre_wrap(&s, ORRE_F_BODY, ORRE_LIST_W, r->hint, lines, 3) : 0;
    for (int i = 0; i < nl; i++) orre_text_raw(&s, ORRE_LIST_X, ORRE_HELP_Y + 12 + i * 25, ORRE_F_BODY, ORRE_HELP, 255, ORRE_LEFT, lines[i]);

    /* the foot line */
    char hints[160];
    const char* verb = r && r->kind == COLO_ROW_ACTION ? "Select" : "Change";
    if (page == COLO_SETTINGS_SHADERS) snprintf(hints, sizeof hints, "A  %s   B  Back   Y  Look   L / R  Pages", verb);   /* (Y: settingsmenu.c) */
    else snprintf(hints, sizeof hints, "A  %s   B  Back   L / R  Pages", verb);
    orre_hints(&s, hints);

    GXPC_GamePanelLeft(-1);
    GXPC_GamePanelTop(-1);
    GXPC_GamePanel(c.px, c.w, c.h, ORRE_VEIL);
    orre_drawn("settings", t0, !shown_before);
    shown_before = 1;
}
