/* Switch only: the in-game Quit screen (host/quitmenu.c) in the Orre Launcher's look: the game dimmed behind, "Quit"
 * at the top left, the four choices as the launcher's rows (a choice that can't be had dim, its reason at the right end),
 * what the chosen one does under them, and "Are you sure?" as the launcher asks a question (ui_dialog_draw: the page
 * darker, the question in the middle, Cancel and the choice side by side, the chosen one white with the gold line).
 * quitmenu.c includes this in place of its own draw (port patch 99zzzzn-switch-orre-look-quit) and its state is read
 * here: stage, sel, note, pending_opt, confirm_yes, OPT_LABELS, option_enabled, option_hint, confirm_body. */
#include "orrepanel.h"

static void draw(int pic_w, int pic_h)
{
    static OrreCanvas c;
    static int shown_before;
    const double t0 = orre_ms();
    if (!orre_canvas_shaded(&c, pic_w, pic_h)) return;
    const OrreScreen s = orre_screen(&c);

    orre_header(&s, "Choose how you want to leave this session.", i18n_tr("Quit"));
    for (int i = 0; i < OPT_COUNT; i++) {
        const int enabled = option_enabled(i, NULL);
        const char* tag = enabled ? NULL : (i == OPT_RELOAD && !colo_netcoop_guest()) ? "No Save" : "Unavailable";
        orre_row(&s, ORRE_LIST_X, ORRE_LIST_W, ORRE_LIST_Y + i * ORRE_LIST_ROW, ORRE_LIST_ROW, i18n_tr(OPT_LABELS[i]),
                 tag ? i18n_tr(tag) : NULL, stage == STAGE_MENU && i == sel, !enabled, 0);
    }
    const float below = ORRE_LIST_Y + OPT_COUNT * ORRE_LIST_ROW + 40;
    if (stage == STAGE_MENU) {
        if (note) orre_text(&s, ORRE_LIST_X, below, ORRE_F_BODY, ORRE_GOLD_LIGHT, 255, ORRE_LEFT, note);
        else {
            char lines[2][256];
            const int nl = orre_wrap(&s, ORRE_F_BODY, ORRE_LIST_W, option_hint(sel), lines, 2);
            for (int i = 0; i < nl; i++) orre_text_raw(&s, ORRE_LIST_X, below + i * 25, ORRE_F_BODY, ORRE_HELP, 255, ORRE_LEFT, lines[i]);
        }
        orre_hints(&s, "A  Select   B  Back");
    } else {
        orre_dialog(&s, confirm_body(pending_opt), "Cancel", OPT_LABELS[pending_opt], confirm_yes ? 1 : 0);
        orre_hints(&s, "A  Confirm   B  Back");
    }

    GXPC_GamePanelLeft(-1);
    GXPC_GamePanelTop(-1);
    GXPC_GamePanel(c.px, c.w, c.h, ORRE_VEIL);
    orre_drawn("quit menu", t0, !shown_before);
    shown_before = 1;
}
