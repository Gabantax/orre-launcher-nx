/* The launcher's building blocks (Switch only): the widgets every page draws, the 3D stage. One translation unit with
 * launcher.c, which includes this once its drawing (fill, text), items and focus are there: a page is these calls plus
 * what it does. A widget draws, adds its item (touch, focus) and its focus ring itself. */

/* ---------------------------------------------------------------- widgets */
static void focus_ring(float x, float y, float w, float h)
{
    color(ld->pal->play, 255);
    for (float i = 0; i < 3; i += 1 / px) {
        SDL_FRect r[4] = {{x - 4 - i, y - 4 - i, w + 8 + 2 * i, 1 / px}, {x - 4 - i, y + h + 4 + i - 1 / px, w + 8 + 2 * i, 1 / px},
                          {x - 4 - i, y - 4 - i, 1 / px, h + 8 + 2 * i}, {x + w + 4 + i - 1 / px, y - 4 - i, 1 / px, h + 8 + 2 * i}};
        SDL_RenderFillRectsF(ren, r, 4);
    }
}

/* the launcher's .subtle button */
static void button(int kind, int arg, float x, float y, float w, float h, const char* label, int enabled)
{
    fill_round(x, y, w, h, 10, C->group_line, 255);
    fill_round(x + 1.5f, y + 1.5f, w - 3, h - 3, 9, enabled ? C->group : C->nav, 255);
    text(F_BODY, x + w / 2, y + (h - 24) / 2, enabled ? C->tab_active : C->muted, 255, CENTER, label);
    if (enabled) item(kind, arg, x, y, w, h, 0);
    if (is_focused(kind, arg)) focus_ring(x, y, w, h);
}

static void toggle(float x, float y, int on)
{
    float tw = 58, th = 34;
    fill_round(x, y, tw, th, th / 2, on ? C->toggle_on : C->toggle_off, 255);
    fill_round(x + (on ? tw - th + 5 : 5), y + 5, th - 10, th - 10, (th - 10) / 2, 0xffffff, 255);
}

static void sheet(float* x, float* y, float* w, float* h)
{
    fill(0, 0, 1280, 720, ld->pal->backdrop, 255);
    if (bg_tex) { SDL_SetTextureAlphaMod(bg_tex, 70); SDL_RenderCopyF(ren, bg_tex, NULL, &(SDL_FRect){0, 0, 1280, 720}); SDL_SetTextureAlphaMod(bg_tex, 255); }
    *x = 24; *y = 80; *w = 1232; *h = 600;
    fill_round(*x, *y, *w, *h, 16, C->group_line, 255);
    fill_round(*x + 1, *y + 1, *w - 2, *h - 2, 15, C->sheet, 255);
}

static void group_title(float x, float y, const char* t)
{
    spacing = 1.6f; upper = 1;
    text(F_TINY, x + 2, y, C->title, 255, LEFT, t);
    spacing = 0; upper = 0;
}

/* the Online page's pieces, as the PC's (src/index.html: coop-card, coop-pill, solid buttons, online-check) */
/* a box of rows (the PC's .settings-group, a list's box) */
static void group_box(float x, float y, float w, float h)
{
    fill_round(x, y, w, h, 12, C->group_line, 255);
    fill_round(x + 1, y + 1, w - 2, h - 2, 11, C->group, 255);
}

/* the side column of sections (the PC's .settings-nav, the changelog's list): w wide, at the sheet's left */
static void nav_panel(float sx, float sy, float sh, float w)
{
    fill_round(sx + 1, sy + 1, w, sh - 2, 15, C->nav, 255);
    fill(sx + w - 14, sy + 1, 15, sh - 2, C->nav, 255);
}

/* one of its entries: a label, a smaller line under it (sub, or NULL), the chosen one filled; ring: its focus ring */
static void nav_entry(int kind, int arg, float x, float y, float w, float h, const char* label, const char* sub, int on, int ring)
{
    if (on) fill_round(x, y, w, h, 9, C->tab_active_bg, 255);
    if (ring) focus_ring(x, y, w, h);
    text(F_BODY, x + 14, y + (sub ? 3 : 9), on ? C->tab_active : C->tab, 255, LEFT, label);
    if (sub) text(F_TINY, x + 14, y + 26, C->muted, 255, LEFT, sub);
    item(kind, arg, x, y, w, h, 0);
}

static void card(float x, float y, float w, float h)
{
    fill_round(x, y, w, h, 14, C->group_line, 255);
    fill_round(x + 1, y + 1, w - 2, h - 2, 13, C->group, 255);
}

/* the PC's .solid button; kind -1: drawn only (a row's own button, the row picks it) */
static void solid(int kind, int arg, float x, float y, float w, float h, const char* label)
{
    fill_round(x, y, w, h, 10, ld->pal->play, 255);
    text(F_BODY, x + w / 2, y + (h - 24) / 2, ld->pal->play_text, 255, CENTER, label);
    if (kind < 0) return;
    item(kind, arg, x, y, w, h, 0);
    if (is_focused(kind, arg)) focus_ring(x, y, w, h);
}

static void field(int kind, int arg, float x, float y, float w, float h, const char* value, const char* placeholder)
{
    fill_round(x, y, w, h, 10, C->group_line, 255);
    fill_round(x + 1.5f, y + 1.5f, w - 3, h - 3, 9, C->sheet, 255);
    text(F_BODY, x + 16, y + (h - 24) / 2, value && *value ? C->text : C->muted, 255, LEFT, value && *value ? value : placeholder);
    item(kind, arg, x, y, w, h, 0);
    if (is_focused(kind, arg)) focus_ring(x, y, w, h);
}

static void check(int kind, int arg, float x, float y, const char* label, int on)
{
    const float b = 26, w = b + 12 + text_width(F_BODY, label);
    fill_round(x, y, b, b, 6, on ? C->toggle_on : C->group_line, 255);
    if (!on) fill_round(x + 1.5f, y + 1.5f, b - 3, b - 3, 5, C->sheet, 255);
    else text(F_BODY, x + b / 2, y + 1, 0xffffff, 255, CENTER, "✓");
    text(F_BODY, x + b + 12, y + 1, C->label, 255, LEFT, label);
    item(kind, arg, x - 6, y - 6, w + 12, b + 12, 0);
    if (is_focused(kind, arg)) focus_ring(x - 6, y - 6, w + 12, b + 12);
}

static void pill(float x, float y, const char* label)   /* at its right edge */
{
    const float w = text_width(F_TINY, label) + 22;
    fill_round(x - w, y, w, 24, 12, C->tab_active_bg, 255);
    text(F_TINY, x - w / 2, y + 4, C->tab_active, 255, CENTER, label);
}

/* a tab or filter chip (the PC's .tab, .pokedex-filters button), the chosen one filled; ty: its text's offset down */
static void tab(int kind, int arg, float x, float y, float w, float h, float rad, int font, float ty, const char* label, int on)
{
    fill_round(x, y, w, h, rad, on ? C->tab_active_bg : C->group_line, 255);
    if (!on) fill_round(x + 1.5f, y + 1.5f, w - 3, h - 3, rad - 1, C->group, 255);
    text(font, x + w / 2, y + ty, on ? C->tab_active : C->label, 255, CENTER, label);
    item(kind, arg, x, y, w, h, 0);
    if (is_focused(kind, arg)) focus_ring(x, y, w, h);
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
    if (on) fill_round(x + 6, ry + 2, w - 12, rh - 4, 8, C->tab_active_bg, 255);
    if (lines && i > first) fill(x + 18, ry, w - 36, 1, C->row_line, 255);
    if (kind >= 0) {
        item(kind, arg, x + 4, ry, w - 8, rh, 0);
        if (is_focused(kind, arg)) focus_ring(x + 6, ry + 2, w - 12, rh - 4);
    }
    return ry;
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
