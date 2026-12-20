/* The launcher's building blocks (Switch only): the widgets every page draws, the 3D stage. One translation unit with
 * launcher.c, which includes this once its drawing (fill, text), items and focus are there: a page is these calls plus
 * what it does. A widget draws, adds its item (touch, focus) and its focus ring itself. */

#include "skin.h"   /* the new look: where skin is set, each widget below draws itself flat and leaning */

/* ---------------------------------------------------------------- primitives
 * The pieces the widgets below are made of. A page that needs a box, a tap area or a dialog calls these, it does not
 * fill_round / item / focus_ring by hand (why: one place for radius, border and focus look). */

/* A box with a border: line colour outside, fillc inside, bw wide (1 or 1.5); the inner corner is rad - 1.
 * framed(x, y, 200, 44, 9, 1.5f, C->group_line, C->group); */
static void framed(float x, float y, float w, float h, float rad, float bw, unsigned line, unsigned fillc)
{
    if (skin) {   /* no boxes: a control gets a thin line at its foot, a panel nothing (the page is one piece) */
        (void)rad; (void)bw; (void)line; (void)fillc;
        if (h <= 72) nui_hair(x, y + h - 1, w, skin->line, 255);
        return;
    }
    fill_round(x, y, w, h, rad, line, 255);
    fill_round(x + bw, y + bw, w - 2 * bw, h - 2 * bw, rad - 1, fillc, 255);
}

static void focus_ring(float x, float y, float w, float h)
{
    if (skin) { nui_focus(x, y, w, h, focus_r >= 0 ? focus_r : nui_round(h)); focus_r = -1; return; }
    color(ld->pal->play, 255);
    for (float i = 0; i < 3; i += 1 / px) {
        SDL_FRect r[4] = {{x - 4 - i, y - 4 - i, w + 8 + 2 * i, 1 / px}, {x - 4 - i, y + h + 4 + i - 1 / px, w + 8 + 2 * i, 1 / px},
                          {x - 4 - i, y - 4 - i, 1 / px, h + 8 + 2 * i}, {x + w + 4 + i - 1 / px, y - 4 - i, 1 / px, h + 8 + 2 * i}};
        SDL_RenderFillRectsF(ren, r, 4);
    }
}

/* A tap / focus area: adds the item and, if it is the focused one, its ring. Returns 1 when focused.
 * Draw the area's look first, call this last (a tap takes the last item drawn).
 * if (hit(I_SAVES_VIEW, 0, x, y, w, h)) ...; */
static int hit(int kind, int arg, float x, float y, float w, float h)
{
    item(kind, arg, x, y, w, h, 0);
    const int on = is_focused(kind, arg);
    if (on) focus_ring(x, y, w, h);
    return on;
}

static const char* fit(int font, const char* s, float w);
#include "widgets.h"   /* the new look's elements */

/* the launcher's .subtle button */
static void button(int kind, int arg, float x, float y, float w, float h, const char* label, int enabled)
{
    if (skin) {
        ui_button_draw(&(UiButton){{x, y, w, h}, label, F_BODY, 0, enabled, is_focused(kind, arg)});
        if (enabled) hit(kind, arg, x, y, w, h);
        return;
    }
    framed(x, y, w, h, 10, 1.5f, C->group_line, enabled ? C->group : C->nav);
    text(F_BODY, x + w / 2, y + (h - 24) / 2, enabled ? C->tab_active : C->muted, 255, CENTER, label);
    if (enabled) hit(kind, arg, x, y, w, h);
}

static void toggle(float x, float y, int on)
{
    float tw = 58, th = 34;
    if (skin) {   /* the word: On white, Off dim */
        text_box(F_BODY, x, y, tw, th, on ? 0xffffff : 0x8a8a90, 255, on ? "On" : "Off");
        return;
    }
    fill_round(x, y, tw, th, th / 2, on ? C->toggle_on : C->toggle_off, 255);
    fill_round(x + (on ? tw - th + 5 : 5), y + 5, th - 10, th - 10, (th - 10) / 2, 0xffffff, 255);
}

static void sheet(float* x, float* y, float* w, float* h)
{
    if (skin) { *x = 24; *y = 80; *w = 1232; *h = 580; nui_window(*x, *y, *w, *h); return; }   /* (580: above the foot line) */
    fill(0, 0, 1280, 720, ld->pal->backdrop, 255);
    if (bg_tex) { SDL_SetTextureAlphaMod(bg_tex, 70); SDL_RenderCopyF(ren, bg_tex, NULL, &(SDL_FRect){0, 0, 1280, 720}); SDL_SetTextureAlphaMod(bg_tex, 255); }
    *x = 24; *y = 80; *w = 1232; *h = 600;
    fill_round(*x, *y, *w, *h, 16, C->group_line, 255);
    fill_round(*x + 1, *y + 1, *w - 2, *h - 2, 15, C->sheet, 255);
}

static void group_title(float x, float y, const char* t)
{
    if (skin) { text(F_SMALL, x + 2, y - 2, NUI_DIM, 255, LEFT, t); return; }
    spacing = 1.6f; upper = 1;
    text(F_TINY, x + 2, y, C->title, 255, LEFT, t);
    spacing = 0; upper = 0;
}

/* pieces as the PC's (src/index.html: coop-card, coop-pill, solid buttons, online-check) */
/* a box of rows (the PC's .settings-group, a list's box) */
static void group_box(float x, float y, float w, float h)
{
    framed(x, y, w, h, 12, 1, C->group_line, C->group);
}

/* the side column of sections (the PC's .settings-nav, the changelog's list): w wide, at the sheet's left */
static void nav_panel(float sx, float sy, float sh, float w)
{
    if (skin) { fill(sx + w, sy, 1, sh, skin->line, 255); return; }
    fill_round(sx + 1, sy + 1, w, sh - 2, 15, C->nav, 255);
    fill(sx + w - 14, sy + 1, 15, sh - 2, C->nav, 255);
}

/* one of its entries: a label, a smaller line under it (sub, or NULL), the chosen one filled; ring: its focus ring */
static void nav_entry(int kind, int arg, float x, float y, float w, float h, const char* label, const char* sub, int on, int ring)
{
    const int lit = skin && on;
    if (on && !skin) fill_round(x, y, w, h, 9, C->tab_active_bg, 255);
    if (ring) focus_ring(x, y, w, h);
    text(F_BODY, x + 14, y + (sub ? 3 : 9), lit ? 0xffffff : on ? C->tab_active : C->tab, 255, LEFT, label);
    if (sub) text(F_TINY, x + 14, y + 26, C->muted, 255, LEFT, sub);
    item(kind, arg, x, y, w, h, 0);
}

static void card(float x, float y, float w, float h)
{
    framed(x, y, w, h, 14, 1, C->group_line, C->group);
}

/* the PC's .solid button; kind -1: drawn only (a row's own button, the row picks it) */
static void solid(int kind, int arg, float x, float y, float w, float h, const char* label)
{
    if (skin) ui_button_draw(&(UiButton){{x, y, w, h}, label, F_BODY, 1, 1, kind >= 0 && is_focused(kind, arg)});
    else {
        fill_round(x, y, w, h, 10, ld->pal->play, 255);
        text_box(F_BODY, x, y, w, h, ld->pal->play_text, 255, label);
    }
    if (kind < 0) return;
    hit(kind, arg, x, y, w, h);
}

static void field(int kind, int arg, float x, float y, float w, float h, const char* value, const char* placeholder)
{
    framed(x, y, w, h, 10, 1.5f, C->group_line, C->sheet);
    text_mid(F_BODY, x + 16, y + h / 2, value && *value ? C->text : C->muted, 255, LEFT, value && *value ? value : placeholder);
    hit(kind, arg, x, y, w, h);
}

static void check(int kind, int arg, float x, float y, const char* label, int on)
{
    const float b = 26, w = b + 12 + text_width(F_BODY, label);
    if (skin) {   /* a small square outline, ticked when on */
        fill(x + 3, y + 3, b - 6, 1.5f, on ? 0xffffff : NUI_DIM, 255); fill(x + 3, y + b - 4.5f, b - 6, 1.5f, on ? 0xffffff : NUI_DIM, 255);
        fill(x + 3, y + 3, 1.5f, b - 6, on ? 0xffffff : NUI_DIM, 255); fill(x + b - 4.5f, y + 3, 1.5f, b - 6, on ? 0xffffff : NUI_DIM, 255);
        if (on) text_box(F_BODY, x, y, b, b, 0xffffff, 255, "✓");
        text_mid(F_BODY, x + b + 12, y + b / 2, on ? 0xffffff : NUI_GREY, 255, LEFT, label);
        hit(kind, arg, x - 6, y - 6, w + 12, b + 12);
        return;
    }
    fill_round(x, y, b, b, 6, on ? C->toggle_on : C->group_line, 255);
    if (!on) fill_round(x + 1.5f, y + 1.5f, b - 3, b - 3, 5, C->sheet, 255);
    else text_box(F_BODY, x, y, b, b, 0xffffff, 255, "✓");
    text_mid(F_BODY, x + b + 12, y + b / 2, C->label, 255, LEFT, label);
    hit(kind, arg, x - 6, y - 6, w + 12, b + 12);
}

static void pill(float x, float y, const char* label)   /* at its right edge */
{
    const float w = text_width(F_TINY, label) + 22;
    if (skin) { ui_badge_draw(&(UiBadge){x - w, y - 1, w, label, F_TINY, C->tab_active_bg, C->tab_active}); return; }
    fill_round(x - w, y, w, 24, 12, C->tab_active_bg, 255);
    text_box(F_TINY, x - w, y, w, 24, C->tab_active, 255, label);
}

/* a tab or filter chip (the PC's .tab, .pokedex-filters button), the chosen one filled; ty: its text's offset down */
static void tab(int kind, int arg, float x, float y, float w, float h, float rad, int font, float ty, const char* label, int on)
{
    if (skin) ui_button_draw(&(UiButton){{x, y, w, h}, label, font, on, 1, is_focused(kind, arg)});
    else {
        if (on) fill_round(x, y, w, h, rad, C->tab_active_bg, 255);
        else framed(x, y, w, h, rad, 1.5f, C->group_line, C->group);
        text(font, x + w / 2, y + ty, on ? C->tab_active : C->label, 255, CENTER, label);
    }
    hit(kind, arg, x, y, w, h);
}

/* How a row of chips looks (tabs_s): h height, font, gap between chips, pad added to a label's width when the chips have no
 * width of their own, vgap between wrapped rows, wrap the right edge a chip must not cross (0: never wrap), wrap_x the left
 * edge wrapped rows start at (0: the row's x). TAB_STYLE() gives the defaults (a 40 high F_BODY row), you name what differs:
 * TAB_STYLE(.h = 32, .font = F_TINY, .gap = 4, .pad = 16, .wrap = x + w, .wrap_x = x) */
typedef struct { float h; int font; float gap, pad, vgap, wrap, wrap_x; } TabStyle;
#define TAB_STYLE(...) ((TabStyle){.h = 40, .font = F_BODY, .gap = 10, .pad = 40, .vgap = 6, __VA_ARGS__})

/* A row of n chips (tab) side by side, the chosen one (sel) filled, looking as st says. Each is tw wide, or as wide as its
 * label + st.pad when tw is 0; right 1: x is the row's right edge (the row grows to the left, no wrapping), else its left.
 * rad: corner, ty: text offset down. Returns the top of the last row (it is below y when the chips wrapped).
 * tabs_s(I_SE_STAGE, labels, n, sel, x + 60, y, 0, 0, 9, 7, TAB_STYLE(.h = 32, .font = F_TINY, .gap = 4, .pad = 16, .wrap = x + w, .wrap_x = x)); */
static float tabs_s(int kind, const char* const* labels, int n, int sel, float x, float y, float tw, int right, float rad, float ty, TabStyle st)
{
    float total = 0;
    for (int i = 0; i < n; i++) total += (tw > 0 ? tw : text_width(st.font, labels[i]) + st.pad) + (i ? st.gap : 0);
    if (right) x -= total;
    const float left = st.wrap_x > 0 ? st.wrap_x : x;
    float cx = x, row0 = x;   /* (row0: where this row began; a chip never wraps at its row's start) */
    for (int i = 0; i < n; i++) {
        const float w = tw > 0 ? tw : text_width(st.font, labels[i]) + st.pad;
        if (st.wrap > 0 && !right && cx + w > st.wrap && cx > row0) { cx = row0 = left; y += st.h + st.vgap; }
        tab(kind, i, cx, y, w, st.h, rad, st.font, ty, labels[i], sel == i);
        cx += w + st.gap;
    }
    return y;
}

/* tabs_s with the default look (40 high, F_BODY, 10 apart, label + 40 wide)
 * tabs(I_DEXTAB, name, 4, filter, x + w, y, 160, 1, 10, 8);   (why: 4 pages laid these out by hand) */
static void tabs(int kind, const char* const* labels, int n, int sel, float x, float y, float tw, int right, float rad, float ty)
{
    tabs_s(kind, labels, n, sel, x, y, tw, right, rad, ty, TAB_STYLE());
}

/* ---------------------------------------------------------------- dialogs and lists */

/* text cut to w with "...", on whole UTF-8 letters: the result lives until 4 more calls
 * text(F_BODY, x, y, C->text, 255, LEFT, fit(F_BODY, name, lw - 330)); */
static const char* fit(int font, const char* s, float w)
{
    static int i;
    i = (i + 1) & 3;
    char (*out)[200] = fit_buf;   /* (launcher.c: text() draws these as they are) */
    s = shown(s);   /* (cut the translation, not the English it is found by) */
    snprintf(out[i], sizeof out[i], "%s", s);
    if (text_width(font, out[i]) <= w) return out[i];
    for (size_t l = strlen(out[i]); l > 0;) {
        l--;
        while (l > 0 && ((unsigned char)s[l] & 0xc0) == 0x80) l--;
        snprintf(out[i], sizeof out[i], "%.*s...", (int)l, s);
        if (text_width(font, out[i]) <= w) break;
    }
    return out[i];
}

/* A dialog: the screen dimmed (one shade for every dialog), a framed panel over it. The page draws its content on the
 * panel after. modal(290, 220, 700, 260); (why: seven dialogs had 0x66, 0x88 and 0x99 by chance;
 * modal_s(..., 0x88) names a shade of its own) */
#define MODAL_SHADE 0x66
static void modal_s(float x, float y, float w, float h, int shade)
{
    fill(0, 0, 1280, 720, 0x000000, skin ? 248 : shade);   /* (the look: the page behind all but gone, its text never through the dialog's) */
    if (skin) {   /* no box: the screen darkened, the dialog's words on it, a thin line over and under */
        skin_dialog = 1;
        nui_focused.on = 0;   /* (what is under a dialog has no mark) */
        nui_hair(x, y, w, skin->line, 255);
        nui_hair(x, y + h - 1, w, skin->line, 255);
        return;
    }
    framed(x, y, w, h, 18, 1, C->group_line, C->sheet);
}
static void modal(float x, float y, float w, float h) { modal_s(x, y, w, h, MODAL_SHADE); }

/* A Pokémon's picture s square at (x, y): the texture t, or when the caller has none a round grey stand-in with the name's
 * first two letters (font, text offset dy from the middle; F_TINY / -9 on the team pages, F_SMALL / -10 in the story editor).
 * The caller finds t and name for its species. sprite(dx_sprite(national), sp ? sp->name : "?", x, y, 48, F_SMALL, -10); */
static void sprite(SDL_Texture* t, const char* name, float x, float y, float s, int font, float dy)
{
    if (t) { SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){x, y, s, s}); return; }
    fill_round(x + 2, y + 2, s - 4, s - 4, (s - 4) / 2, C->group_line, 255);
    char two[8];
    snprintf(two, sizeof two, "%.2s", name);
    text(font, x + s / 2, y + s / 2 + dy, C->label, 255, CENTER, two);
}

/* A value box with ← → at its ends (the PC's select): value centred in font, margin from the edge to an arrow,
 * vcol its colour (give a fit()ed text). kind >= 0 makes it an item with its ring, and its own focus fills it (C->nav);
 * kind -1: drawn only, a row owns the tap (then row_on, the row's focus, only colours the arrows).
 * stepper(I_SE_FIELD, i, x, y, 300, 44, F_SMALL, 12, C->text, fit(F_SMALL, v, 244), 1, 0); */
static void stepper(int kind, int arg, float x, float y, float w, float h, int font, float margin, unsigned vcol, const char* value, int arrows, int row_on)
{
    const int own = kind >= 0 && is_focused(kind, arg), on = own || row_on;
    const float mid = y + h / 2;
    framed(x, y, w, h, 9, 1.5f, C->group_line, own ? C->nav : C->group);
    if (skin) {
        text_mid(font, x + w / 2, mid, on ? 0xffffff : vcol, 255, CENTER, value);
        if (arrows && on) { ui_chevron(x + margin + 4, mid, -1, 0xffffff, 255); ui_chevron(x + w - margin - 4, mid, 1, 0xffffff, 255); }
        if (kind >= 0) hit(kind, arg, x, y, w, h);
        return;
    }
    text_mid(font, x + w / 2, mid, vcol, 255, CENTER, value);
    if (arrows) {
        text_mid(font, x + margin, mid, on ? C->tab_active : C->muted, 255, LEFT, "←");
        text_mid(font, x + w - margin - text_width(font, "→"), mid, on ? C->tab_active : C->muted, 255, LEFT, "→");
    }
    if (kind >= 0) hit(kind, arg, x, y, w, h);
}

/* Rows that fit a list box h high with rows rh high (the box's 4 px top and bottom left out) */
static int list_fit(float h, float rh) { return (int)((h - 8) / rh); }

/* the rows shown of a list: for (i in first .. first + rows - 1, but under n); declares i */
#define LIST_EACH(i, first, rows, n) for (int i = (first); i < (n) && i < (first) + (rows); i++)

/* a stat row (the Pokédex's base stats, the Pokémon page's): its label at x, a bar of v out of max from sbx (sbw wide) in col, the value
 * right of it (the text after the bar is the page's) */
static void stat_bar(float x, float y, float sbx, float sbw, const char* label, int v, int max, unsigned col)
{
    text(F_TINY, x, y + 1, C->muted, 255, LEFT, label);
    if (skin) ui_meter_draw(&(UiMeter){sbx, y + 6, sbw, max > 0 ? (float)v / max : 0, col, 255});
    else {
        fill_round(sbx, y + 6, sbw, 8, 4, C->group_line, 255);
        fill_round(sbx, y + 6, fmaxf(8, sbw * fminf(1, max > 0 ? (float)v / max : 0)), 8, 4, col, 255);
    }
    char n[12]; snprintf(n, sizeof n, "%d", v);
    text(F_TINY, sbx + sbw + 36, y + 1, C->label, 255, RIGHT, n);
}

/* A list's first row shown, from the one shown now, so that row sel stays in view: rows fit, n in all; peek 1 keeps a
 * row of the next (or the last) ones showing beside it. The list draws rows first .. first + rows - 1. */
static int list_first(int first, int sel, int rows, int n, int peek)
{
    if (sel >= first + rows - peek) first = sel - rows + 1 + peek;
    if (sel < first + peek) first = sel - peek;
    if (first > n - rows) first = n - rows;
    return first < 0 ? 0 : first;
}

/* Row i of a list whose rows are rh high from y, first the top one shown: its top. The chosen one (on) is filled, or
 * lines part the rows (lines); kind >= 0 makes the row an item (A or a tap picks it) with its focus ring. What the row
 * shows the page draws after, buttons in it too (a tap takes the last item drawn). */
static float list_row(int kind, int arg, float x, float y, float w, float rh, int i, int first, int on, int lines)
{
    const float ry = y + 4 + (i - first) * rh;
    if (skin) {   /* a thin line under each row; the chosen one's words are the page's (white), the focus its gold line */
        nui_hair(x + 18, ry + rh - 1, w - 36, skin->line, 255);
        if (on) fill(x + 6, ry + 6, 2, rh - 12, 0xffffff, 200);
        if (kind >= 0) {
            item(kind, arg, x + 4, ry, w - 8, rh, 0);
            if (is_focused(kind, arg)) nui_focus(x + 18, ry, w - 36, rh, 0);
        }
        return ry;
    }
    if (on) fill_round(x + 6, ry + 2, w - 12, rh - 4, 8, C->tab_active_bg, 255);
    if (lines && i > first) fill(x + 18, ry, w - 36, 1, C->row_line, 255);
    if (kind >= 0) {
        item(kind, arg, x + 4, ry, w - 8, rh, 0);
        if (is_focused(kind, arg)) { focus_r = 8; focus_ring(x + 6, ry + 2, w - 12, rh - 4); }
    }
    return ry;
}

/* Keeps a focused list's row sel in view (list_first, a row of the next ones showing) and the focus with its row.
 * The focus is a place among the items drawn, so when first moves it must move back with them (else the focus ran on
 * to the list's end once, each frame taking the next row). Call it each frame before drawing, kind: the list's item kind.
 * list_follow(I_DEX, &dx_first, dx_sel, rows, n); */
static void list_follow_p(int kind, int* first, int sel, int rows, int n, int peek)
{
    if (focused_kind != kind) return;
    const int f = list_first(*first, sel, rows, n, peek);
    focus[page] -= f - *first;
    *first = f;
}
/* list_follow_p with a row of the next ones showing (peek 1); peek 0 scrolls only when sel leaves the view */
static void list_follow(int kind, int* first, int sel, int rows, int n) { list_follow_p(kind, first, sel, rows, n, 1); }

/* A picker dialog (a long list to choose from, searchable): panel 800 wide at (240, 84), ph high, title, search field
 * (search_kind item, shows query), the list in a box, "Nothing matches.", hint at the foot. row(i, ry, lx, lw) draws
 * row i (its top ry, the box's left lx and width lw; rows are 40 high): its own text, sprite, right-hand note.
 * sel: the focused row (the page tracks it), first: kept in view. Returns the rows that fit (for page up / down).
 * static void my_row(int i, float ry, float lx, float lw) { text(F_BODY, lx + 18, ry + 7, ...); }
 * rows = picker(600, "Choose a move", I_PSEARCH, query, I_PICK, &first, sel, n, my_row, "A  Choose     B  Cancel"); */
static int picker(float ph, const char* title, int search_kind, const char* query, int pick_kind, int* first, int sel, int n,
                  void (*row)(int i, float ry, float lx, float lw), const char* hint)
{
    const float px0 = 240, py0 = 84, pw = 800, rh = 40;
    modal(px0, py0, pw, ph);
    text(F_H2, px0 + 28, py0 + 20, C->text, 255, LEFT, title);
    field(search_kind, 0, px0 + 28, py0 + 66, pw - 56, 44, query, "Search (A or -)");
    const float lx = px0 + 28, ly = py0 + 124, lw = pw - 56, lh = ph - 124 - 50;
    group_box(lx, ly, lw, lh);
    const int rows = list_fit(lh, rh);
    list_follow(pick_kind, first, sel, rows, n);
    LIST_EACH(i, *first, rows, n) row(i, list_row(pick_kind, i, lx, ly, lw, rh, i, *first, 0, 1), lx, lw);
    if (!n) text(F_BODY, lx + 20, ly + 20, C->muted, 255, LEFT, "Nothing matches.");
    if (skin) nui_hint_override = hint;   /* (the foot line names the buttons) */
    else text(F_TINY, px0 + 28, py0 + ph - 38, C->muted, 255, LEFT, hint);
    return rows;
}

/* A page's title (F_H2) at (x, y) with a line under it (sub, or NULL), as every sheet page begins */
static void page_title(float x, float y, const char* title, const char* sub)
{
    if (skin) {   /* the top bar names the page: only the line under it */
        if (sub) text(F_BODY, x, y + 8, C->muted, 255, LEFT, sub);
        else text(F_H2, x, y, C->text, 255, LEFT, title);
        return;
    }
    text(F_H2, x, y, C->text, 255, LEFT, title);
    if (sub) text(F_BODY, x, y + 42, C->muted, 255, LEFT, sub);
}

/* A sheet page's start: the sheet, then its title and line at the content's corner (sx + 40, sy + 26).
 * float sx, sy, sw, sh; page_head(&sx, &sy, &sw, &sh, "Saves", "Your saves are kept safe."); */
static void page_head(float* sx, float* sy, float* sw, float* sh, const char* title, const char* sub)
{
    sheet(sx, sy, sw, sh);
    page_title(*sx + 40, *sy + 26, title, sub);
}

/* ---------------------------------------------------------------- the 3D stage (the PC's model-viewer.js)
 * A model drawn into its own texture in a framed box. A drag that begins on it, or the right stick, turns it; a press on
 * the stick puts it back; its motion runs on its own clock, paused or going. */
typedef struct {
    SDL_Texture* tex; int tw, th;
    SDL_FRect at;                 /* where it was drawn last (touches) */
    float yaw, pitch;
    u64 since; int paused; double held;   /* the motion's clock: since its start, or held at a time */
    int drag; float lx, ly;
} ModelStage;
#define MODEL_STAGE {.yaw = -0.45f, .pitch = 0.12f}   /* model-viewer.js VIEW */

static double stage_time(const ModelStage* s) { return s->paused ? s->held : armTicksToNs(armGetSystemTick() - s->since) / 1e9; }
static void stage_start(ModelStage* s, double t) { s->held = t; s->since = armGetSystemTick() - armNsToTicks((u64)(t * 1e9)); }
static void stage_pause(ModelStage* s) { const double t = stage_time(s); s->paused = !s->paused; stage_start(s, t); }
static void stage_turn(ModelStage* s, float yaw, float pitch) { s->yaw += yaw; s->pitch = fmaxf(-0.7f, fminf(1.1f, s->pitch + pitch)); }
static void stage_reset(ModelStage* s) { s->yaw = -0.45f; s->pitch = 0.12f; }
static void stage_free(ModelStage* s) { if (s->tex) SDL_DestroyTexture(s->tex); s->tex = NULL; s->tw = s->th = 0; }

/* the frame, and the model in it when there is one: 1 if it was drawn (else the page says why) */
static int stage_draw(ModelStage* s, DexModel* m, float x, float y, float w, float h)
{
    card(x, y, w, h);
    s->at = (SDL_FRect){x, y, w, h};
    if (!m) return 0;
    const int tw = (int)(w * px), th = (int)(h * px);
    if (!s->tex || s->tw != tw || s->th != th) {
        stage_free(s);
        s->tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, tw, th);
        if (s->tex) { SDL_SetTextureBlendMode(s->tex, SDL_BLENDMODE_BLEND); s->tw = tw; s->th = th; }
    }
    if (!s->tex || !dexmodel_draw(ren, m, s->tex, tw, th, s->yaw, s->pitch, 1.0f, stage_time(s))) return 0;
    SDL_RenderCopyF(ren, s->tex, NULL, &(SDL_FRect){x, y, w, h});
    return 1;
}

/* a touch from (x0, y0), now at (x, y); x0 -1000 once it was taken: 1 while it turns the model. One that begins on an
 * item over the stage (its Pause button) is left to that item's tap. */
static int stage_touch(ModelStage* s, float x0, float y0, float x, float y)
{
    if (x0 > -999) {
        const SDL_FRect r = s->at;
        s->drag = 0;
        if (!(x0 >= r.x && x0 < r.x + r.w && y0 >= r.y && y0 < r.y + r.h)) return 0;
        for (int i = 0; i < nitems; i++)
            if (x0 >= items[i].r.x && x0 < items[i].r.x + items[i].r.w && y0 >= items[i].r.y && y0 < items[i].r.y + items[i].r.h) return 0;
        s->lx = x0; s->ly = y0; s->drag = 1;
    }
    if (!s->drag) return 0;
    stage_turn(s, (x - s->lx) * 0.01f, (y - s->ly) * 0.006f);
    s->lx = x; s->ly = y;
    return 1;
}

/* the right stick (rx, ry from -1 to 1) turns it, a press puts it back */
static void stage_stick(ModelStage* s, float rx, float ry, int pressed)
{
    if (fabsf(rx) > 0.2f || fabsf(ry) > 0.2f) stage_turn(s, fabsf(rx) > 0.2f ? rx * 0.06f : 0, fabsf(ry) > 0.2f ? -ry * 0.03f : 0);
    if (pressed) stage_reset(s);
}
