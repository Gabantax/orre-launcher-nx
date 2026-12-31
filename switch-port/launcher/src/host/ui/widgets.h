/* The look's elements, each a struct with its data and a function that draws it (hit()/item() makes it touchable and
 * focusable, nui_focus marks it): pages are built from these and draw no look of their own for them. The look is a
 * console music player's: no boxes, cards or pills; words, thin lines, a gold line under the chosen thing. The theme is
 * skin.h's NuiSkin and UI_STYLE's sizes; the focus mark (nui_focus), the foot line with the controller's symbols
 * (nui_hints) and a word centred in a box (text_box) are there too. The two halves every big screen is made of are here
 * as well: the column on the left (ui_cover_draw, ui_column_draw) and the numbered list on the right (ui_list_row_draw).
 * Included by ui.h after skin.h. */
static const struct { float row_r, panel_r, dialog_r, badge_h; } UI_STYLE = {0, 0, 0, 26};
typedef struct { float x, y, w, h; } UiRect;

/* the colour a control's words have: chosen or lit (its focus) white, else grey, a disabled one dim */
static unsigned ui_ink(int chosen, int enabled) { return !enabled ? NUI_DIM : chosen ? 0xffffff : NUI_GREY; }

/* a button: its word, a faint line under it (the focus draws the gold one there); chosen: white (the one in effect,
 * the page's main action) */
typedef struct { UiRect at; const char* label; int font, chosen, enabled, lit; } UiButton;
static void ui_button_draw(const UiButton* b)
{
    const UiRect r = b->at;
    text_box(b->font, r.x, r.y, r.w, r.h, ui_ink(b->chosen || b->lit, b->enabled), b->enabled ? 255 : 150, b->label);
    nui_hair(r.x, r.y + r.h - 1, r.w, 0xffffff, b->enabled ? 46 : 20);
}
/* a small tag with a word (a type, "Plays next"): a dot of its colour, the word light */
typedef struct { float x, y, w; const char* label; int font; unsigned colour, ink; } UiBadge;
static void ui_badge_draw(const UiBadge* b)
{
    const float mid = b->y + UI_STYLE.badge_h / 2;
    const unsigned c = b->colour;
    const int lum = (int)(0.3f * (c >> 16 & 255) + 0.59f * (c >> 8 & 255) + 0.11f * (c & 255));
    float x = b->x + 2;
    if (lum > 48) { nui_box(x, mid - 4, 8, 8, 4, c, 255); x += 14; }
    text_mid(b->font, x, mid, 0xe8e8ea, 255, LEFT, b->label);
}
/* a list's or the settings' row: a thin line at its foot (the focus's gold one takes its place) */
typedef struct { UiRect at; float r; int chosen, card; } UiRow;
static void ui_row_draw(const UiRow* row)
{
    const UiRect a = row->at;
    nui_hair(a.x, a.y + a.h - 1, a.w, skin->line, 255);
}
/* a panel of data: no ground of its own; lid: a thin line of that colour along its top, or 0 */
typedef struct { UiRect at; unsigned lid; } UiPanel;
static void ui_panel_draw(const UiPanel* p)
{
    if (p->lid) fill(p->at.x, p->at.y, p->at.w, 2, p->lid, 255);
}
/* two or three choices side by side (the on / off of a setting too): the one in effect white, the others dim */
typedef struct { UiRect at; const char* const* labels; int n, chosen, alpha; } UiChoice;
static void ui_choice_draw(const UiChoice* c)
{
    const UiRect a = c->at;
    const float w = a.w / c->n;
    for (int i = 0; i < c->n; i++)
        text_box(F_BODY, a.x + i * w, a.y, w, a.h, i == c->chosen ? 0xffffff : 0x6c6c72, c->alpha, c->labels[i]);
}
/* a thin chevron pointing left (dir -1) or right, its point at (x, mid) */
static void ui_chevron(float x, float mid, int dir, unsigned c, int a)
{
    const float d = 7.0f * dir, t = 1.6f;
    nui_tri(x - d, mid - 8, x, mid, x - d - t * dir, mid - 8 + t, c, a);
    nui_tri(x - d, mid - 8, x + t * dir, mid, x, mid, c, a);
    nui_tri(x - d, mid + 8, x, mid, x - d - t * dir, mid + 8 - t, c, a);
    nui_tri(x - d, mid + 8, x + t * dir, mid, x, mid, c, a);
}
/* one value of many, a thin arrow at each side (lit: the row it is in has the focus, the arrows show) */
typedef struct { UiRect at; const char* value; int lit, alpha; } UiPicker;
static void ui_picker_draw(const UiPicker* p)
{
    const UiRect a = p->at;
    const float mid = a.y + a.h / 2;
    if (p->lit) {
        ui_chevron(a.x + 10, mid, -1, 0xffffff, p->alpha);
        ui_chevron(a.x + a.w - 10, mid, 1, 0xffffff, p->alpha);
    }
    text_box(F_LABEL, a.x, a.y, a.w, a.h, p->lit ? 0xffffff : NUI_GREY, p->alpha, p->value);
}
/* a thin bar filled to f (0 to 1): a stat, a level */
typedef struct { float x, y, w, f; unsigned colour; int alpha; } UiMeter;
static void ui_meter_draw(const UiMeter* m)
{
    fill(m->x, m->y + 3, m->w, 2, 0xffffff, m->alpha * 50 / 255);
    fill(m->x, m->y + 2, fmaxf(2, m->w * fminf(1, fmaxf(0, m->f))), 4, m->colour, m->alpha);
}
/* a slider: its value over a thin bar, a small knob at its place */
typedef struct { UiRect at; float f; const char* value; int alpha; } UiSlider;
static void ui_slider_draw(const UiSlider* s)
{
    const UiRect a = s->at;
    const float tx = a.x + 24, tw = a.w - 48, ty = a.y + a.h - 12;
    text_box(F_LABEL, a.x, a.y, a.w, a.h - 18, C->text, s->alpha, s->value);
    ui_meter_draw(&(UiMeter){tx, ty, tw, s->f, 0xffffff, s->alpha});
    nui_box(tx + tw * s->f - 6, ty - 2, 12, 12, 6, 0xffffff, s->alpha);
}
/* the question over a darkened screen, its two answers as words under it (A and B: the foot line names them); yes and
 * no: where they are, for item() */
typedef struct { const char* text; UiRect yes, no; } UiDialog;
static void ui_dialog_draw(const UiDialog* d)
{
    fill(0, 0, 1280, 720, 0x000000, 225);
    wrap_center = 1;
    float h = text_wrap(F_H2, 0, 0, 840, 0, 0, d->text, 0);
    const int font = h > d->yes.y - 60 ? F_LABEL : F_H2;   /* (a long one, the randomizer's: smaller, so it stays on the screen) */
    if (font != F_H2) h = text_wrap(font, 0, 0, 840, 0, 0, d->text, 0);
    text_wrap(font, 220, d->yes.y - 40 - h, 840, C->text, 255, d->text, 1);
    wrap_center = 0;
    static const char* const word[2] = {"Yes", "Cancel"};
    for (int i = 0; i < 2; i++) {
        const UiRect r = i ? d->no : d->yes;
        text_box(F_LABEL, r.x, r.y, r.w, r.h, i ? NUI_GREY : 0xffffff, 255, word[i]);
        nui_hair(r.x, r.y + r.h - 1, r.w, skin->line, 255);
    }
}
/* a short message over the page: a dark band, the words white */
typedef struct { const char* text; float y; } UiToast;
static void ui_toast_draw(const UiToast* t)
{
    const float w = fminf(1100, text_width(F_LABEL, t->text) + 120), x = 640 - w / 2;
    gradient(x - 120, t->y, 120, 60, rgba(0x000000, 0), rgba(0x000000, 225), 0);
    fill(x, t->y, w, 60, 0x000000, 225);
    gradient(x + w, t->y, 120, 60, rgba(0x000000, 225), rgba(0x000000, 0), 0);
    fill(x + 40, t->y + 59, w - 80, 1, skin->accent, 255);
    text_box(F_LABEL, x, t->y, w, 60, C->text, 255, fit(F_LABEL, t->text, w - 60));
}

/* ---------------------------------------------------------------- the column and the list */
/* A cover: the game's backdrop picture (pic, pw x ph: the launcher's art, launcher.c art_load), its middle cut square, a
 * shade over it so the logo reads, the logo from the player's disc on top; without a picture a square of the game's own
 * two colours. A thin light edge. logo NULL: the game's name instead. alpha: dimmed when it is not the one shown. */
typedef struct { float x, y, s; SDL_Texture* logo; float aspect; unsigned c0, c1; const char* name; int alpha; SDL_Texture* pic; int pw, ph; } UiCover;
static void ui_cover_draw(const UiCover* c)
{
    const float x = c->x, y = c->y, s = c->s;
    if (c->pic && c->pw > 0 && c->ph > 0) {
        const int side = c->pw < c->ph ? c->pw : c->ph;
        const SDL_Rect src = {(c->pw - side) / 2, (c->ph - side) / 2, side, side};
        SDL_SetTextureAlphaMod(c->pic, (Uint8)c->alpha);
        SDL_RenderCopyF(ren, c->pic, &src, &(SDL_FRect){x, y, s, s});
        SDL_SetTextureAlphaMod(c->pic, 255);
        fill(x, y, s, s, 0x000000, c->alpha * 70 / 255);
        gradient(x, y + s * 0.5f, s, s * 0.5f, rgba(0x000000, 0), rgba(0x000000, c->alpha * 110 / 255), 1);
    } else {
        gradient(x, y, s, s, rgba(c->c0, c->alpha), rgba(c->c1, c->alpha), 1);
        gradient(x, y + s * 0.55f, s, s * 0.45f, rgba(0x000000, 0), rgba(0x000000, c->alpha * 70 / 255), 1);
    }
    if (c->logo && c->aspect > 0) {
        const float w = fminf(s * 0.86f, s * 0.6f * c->aspect), h = w / c->aspect;
        SDL_SetTextureAlphaMod(c->logo, (Uint8)c->alpha);
        SDL_RenderCopyF(ren, c->logo, NULL, &(SDL_FRect){x + (s - w) / 2, y + (s - h) / 2, w, h});
        SDL_SetTextureAlphaMod(c->logo, 255);
    } else if (c->name) {
        wrap_center = 1;
        const float h = text_wrap(F_BODY, 0, 0, s - 16, 0, 0, c->name, 0);
        text_wrap(F_BODY, x + 8, y + (s - h) / 2, s - 16, 0xffffff, c->alpha, c->name, 1);
        wrap_center = 0;
    }
    const int edge = c->alpha * 90 / 255;
    fill(x, y, s, 1, 0xffffff, edge); fill(x, y + s - 1, s, 1, 0xffffff, edge);
    fill(x, y + 1, 1, s - 2, 0xffffff, edge); fill(x + s - 1, y + 1, 1, s - 2, 0xffffff, edge);
}
/* The column's words under the cover: the title (large, two lines at most), a bold line (the count, the length), and the
 * description in grey (lines at most; 0: as many as it needs). w: the column's width. Returns the y under it. */
typedef struct { float x, y, w; const char* title; const char* meta; const char* desc; int lines; } UiColumn;
#define UI_COLUMN_X 54.0f
#define UI_TITLE_LEADING 1.2f   /* the title's two lines, close as a heading's */
#define UI_COLUMN_W 380.0f
static float ui_column_draw(const UiColumn* c)
{
    float y = c->y;
    if (c->title) {
        const char* t = c->title;
        wrap_leading = UI_TITLE_LEADING;
        int font = F_PLAY;
        if (text_wrap(F_PLAY, 0, 0, c->w, 0, 0, t, 0) > 2 * fonts[F_PLAY].size * UI_TITLE_LEADING + 1) font = F_H2;   /* (three lines would not fit) */
        y += text_wrap(font, c->x, y, c->w, C->text, 255, t, 1) + 6;
        wrap_leading = 1.38f;
    }
    if (c->meta && *c->meta) { text(F_BODY, c->x, y + 4, C->text, 255, LEFT, fit(F_BODY, c->meta, c->w)); y += 34; }
    if (c->desc && *c->desc) {
        const float lh = fonts[F_BODY].size * 1.38f;
        const float full = text_wrap(F_BODY, 0, 0, c->w, 0, 0, c->desc, 0), most = c->lines > 0 ? c->lines * lh : full;
        const SDL_Rect clip = {(int)c->x, (int)y, (int)c->w + 8, (int)(fminf(full, most) + 4)};   /* (in layout pixels, as every clip: SDL scales it) */
        SDL_RenderSetClipRect(ren, &clip);
        text_wrap(F_BODY, c->x, y, c->w, 0xb9b9be, 255, c->desc, 1);
        SDL_RenderSetClipRect(ren, NULL);
        y += fminf(full, most);
    }
    return y;
}
/* The list's numbers sit at UI_LIST_NUM (their middle), its words from UI_LIST_X, its lines to UI_LIST_X + UI_LIST_W;
 * rows are UI_LIST_ROW high, the first one's top at UI_LIST_Y. UI_LIST_PLAYER: the music player's (the right half);
 * a page with a list of its own geometry sets ui_list while it draws it and puts UI_LIST_PLAYER back. */
typedef struct { float num, x, w, y, row; } UiListPlace;
#define UI_LIST_PLAYER ((UiListPlace){558, 586, 601, 47, 57})
static UiListPlace ui_list = {558, 586, 601, 47, 57};
#define UI_LIST_NUM ui_list.num
#define UI_LIST_X ui_list.x
#define UI_LIST_W ui_list.w
#define UI_LIST_Y ui_list.y
#define UI_LIST_ROW ui_list.row
/* One row of the list at its top y: the number ("01", or NULL), the words (white when on: the chosen or playing one,
 * grey else, dim when off), a value at the right end (or NULL), and the thin line at its foot. icon 1: three bars
 * moving instead of the number (the song playing), 2: the same still (paused). Returns the words' middle. */
typedef struct { float y; const char* num; int icon; const char* label; const char* value; int on, off; } UiListRow;
static float ui_list_row_draw(const UiListRow* r)
{
    const float mid = r->y + UI_LIST_ROW / 2 - 2;
    const unsigned ink = r->off ? 0x6c6c72 : r->on ? 0xffffff : NUI_GREY;
    if (r->icon) {
        const double now = nui_clock();
        for (int k = 0; k < 3; k++) {
            const float bh = r->icon == 1 ? 6 + 8 * fabsf(sinf((float)fmod(now * (5 + k), 6.2831853) + k)) : 7;
            fill(UI_LIST_NUM - 9 + k * 7, mid + 7 - bh, 4, bh, skin->accent, 255);
        }
    } else if (r->num) text_mid(F_SMALL, UI_LIST_NUM, mid, r->on ? 0xffffff : NUI_DIM, 255, CENTER, r->num);
    float room = UI_LIST_W - 8;
    if (r->value && *r->value) {
        room -= text_width(F_BODY, r->value) + 28;
        text_mid(F_BODY, UI_LIST_X + UI_LIST_W, mid, r->on ? 0xffffff : NUI_GREY, 255, RIGHT, r->value);
    }
    text_mid(F_LABEL, UI_LIST_X, mid, ink, 255, LEFT, fit(F_LABEL, r->label, room));
    nui_hair(UI_LIST_X, r->y + UI_LIST_ROW - 1, UI_LIST_W, skin->line, 255);
    return mid;
}
/* the list's row i (first: the top one shown) as an item, its gold line when focused; returns 1 when focused */
static int ui_list_row_item(int kind, int arg, int i, int first)
{
    const float y = UI_LIST_Y + (i - first) * UI_LIST_ROW;
    item(kind, arg, UI_LIST_X - 50, y, UI_LIST_W + 50, UI_LIST_ROW, 0);
    const int on = is_focused(kind, arg);
    if (on) nui_focus(UI_LIST_X, y, UI_LIST_W, UI_LIST_ROW, 0);
    return on;
}
/* where in a list (n rows, rows shown from first): a thin line at the list's right edge */
static void ui_list_scroll(int first, int rows, int n, float top, float h)
{
    if (n <= rows) return;
    const float knob = fmaxf(30, h * rows / n);
    fill(UI_LIST_X + UI_LIST_W + 24, top, 2, h, 0xffffff, 40);
    fill(UI_LIST_X + UI_LIST_W + 23, top + (h - knob) * first / (n - rows), 4, knob, 0xffffff, 170);
}
