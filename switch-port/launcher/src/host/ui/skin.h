/* The look (Switch only), in the manner of a console's music player: a black column on the left fading into the live 3D
 * place behind it, typography and thin lines, nothing boxed. The chosen thing is white with a gold line under it; one gold
 * accent for both games; the controller's buttons (white, as the Switch draws them) only in the line at the foot. One look (the light and dark modes are
 * gone: the 3D place is the background). ui.h includes this: with skin == NULL (COLO_LAUNCHER_UI=classic, and the PC
 * page tests) the widgets draw as before. home.h holds the menu's own screens. */
#ifndef LAUNCHER_SKIN_H
#define LAUNCHER_SKIN_H

typedef struct {
    int xd;
    unsigned accent, light, line;   /* the gold, its brighter end, the thin lines */
    unsigned bg0, bg1;              /* the background without a place, top to foot */
    unsigned bar, barink;           /* a button's letter (dark), and its face (white, as the Switch draws them) in the foot line */
    unsigned tint0, tint1;          /* the game's own two colours: its cover's ground */
    LPalette pal;                   /* stands in for the generated one (ld->pal), so every C->x and ld->pal->x follows */
} NuiSkin;

#define NUI_GOLD 0xd6b26aU
#define NUI_GOLD_LIGHT 0xe9cd8eU
#define NUI_GREY 0xb4b4b8U    /* a row not chosen */
#define NUI_DIM 0x8a8a90U     /* a number, a second line */
/* sheet, group, group_line, row_line, text, label, muted, title, tab, tab_active, tab_active_bg, nav, toggle_on, toggle_off, focus */
#define NUI_COLS {0x0b0b0d, 0x151518, 0x3c3c42, 0x48484e, 0xffffff, NUI_GREY, NUI_DIM, NUI_GOLD, NUI_GREY, 0xffffff, 0x26262b, 0x111114, NUI_GOLD, 0x55555b, NUI_GOLD}
#define NUI_PAL {0x050506, 0x050506, 0x050506, 0x050506, NUI_GOLD, 0x111111, 0x6a5426, NUI_COLS, NUI_COLS}
static const NuiSkin NUI_SKINS[2] = {   /* [game] */
    {0, NUI_GOLD, NUI_GOLD_LIGHT, 0x4a4a50, 0x121214, 0x050506, 0x16161a, 0xf2f2f4, 0xb8691c, 0x2e1207, NUI_PAL},
    {1, NUI_GOLD, NUI_GOLD_LIGHT, 0x4a4a50, 0x111116, 0x050507, 0x16161a, 0xf2f2f4, 0x5a3db0, 0x140e2c, NUI_PAL},
};
static const NuiSkin* skin;   /* NULL: the classic look */
static int skin_dialog;       /* a dialog was drawn this frame: the top line stays away */
static const char* nui_hint_override;   /* a dialog's own line of buttons (picker): the foot line shows it this frame */

static double nui_clock(void) { return armTicksToNs(armGetSystemTick()) / 1e9; }
static float nui_ease(float t) { t = fminf(1, fmaxf(0, t)); return 1 - (1 - t) * (1 - t) * (1 - t); }

/* ---------------------------------------------------------------- shapes (round, their edges soft) */
#define NUI_PTS 68
/* a rounded box's outline, clockwise, each corner its own radius */
static int nui_outline(SDL_FPoint* p, float x, float y, float w, float h, float tl, float tr, float br, float bl)
{
    const float r[4] = {tl, tr, br, bl}, lim = fminf(w, h) / 2;
    const float qx[4] = {x, x + w, x + w, x}, qy[4] = {y, y, y + h, y + h};
    int n = 0;
    for (int i = 0; i < 4; i++) {
        const float c = fminf(r[i], lim), ix = i == 0 || i == 3 ? 1 : -1, iy = i < 2 ? 1 : -1;
        for (int s = 0; s <= 16; s++) {
            const float a = (float)M_PI * (1 + i * 0.5f + s / 32.0f);
            p[n++] = (SDL_FPoint){qx[i] + ix * c + c * cosf(a), qy[i] + iy * c + c * sinf(a)};
        }
    }
    return n;
}
static void nui_blob(float x, float y, float w, float h, float tl, float tr, float br, float bl, unsigned c, int alpha)
{
    SDL_FPoint p[NUI_PTS];
    const int n = nui_outline(p, x, y, w, h, tl, tr, br, bl);
    SDL_Vertex v[2 * NUI_PTS + 1];
    int idx[9 * NUI_PTS], k = 0;
    const float cx = x + w / 2, cy = y + h / 2;
    for (int i = 0; i < n; i++) {
        const float dx = p[i].x - cx, dy = p[i].y - cy, l = fmaxf(1, hypotf(dx, dy));
        v[i] = (SDL_Vertex){p[i], rgba(c, alpha), {0, 0}};
        v[n + i] = (SDL_Vertex){{p[i].x + dx / l / px, p[i].y + dy / l / px}, rgba(c, 0), {0, 0}};
    }
    v[2 * n] = (SDL_Vertex){{cx, cy}, rgba(c, alpha), {0, 0}};
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n, t[9] = {2 * n, i, j, i, n + i, n + j, i, n + j, j};
        memcpy(idx + k, t, sizeof t); k += 9;
    }
    SDL_RenderGeometry(ren, NULL, v, 2 * n + 1, idx, k);
}
static void nui_box(float x, float y, float w, float h, float r, unsigned c, int alpha) { nui_blob(x, y, w, h, r, r, r, r, c, alpha); }
/* a box's outline as a line t wide, inside (x, y, w, h) */
static void nui_ring(float x, float y, float w, float h, float r, float t, unsigned c, int alpha)
{
    SDL_FPoint o[NUI_PTS], in[NUI_PTS];
    const int n = nui_outline(o, x, y, w, h, r, r, r, r);
    nui_outline(in, x + t, y + t, w - 2 * t, h - 2 * t, r - t, r - t, r - t, r - t);
    SDL_Vertex v[4 * NUI_PTS];
    int idx[18 * NUI_PTS], k = 0;
    const float cx = x + w / 2, cy = y + h / 2;
    for (int i = 0; i < n; i++) {
        const float dx = o[i].x - cx, dy = o[i].y - cy, l = fmaxf(1, hypotf(dx, dy)), ex = dx / l / px, ey = dy / l / px;
        v[i] = (SDL_Vertex){{o[i].x + ex, o[i].y + ey}, rgba(c, 0), {0, 0}};
        v[n + i] = (SDL_Vertex){o[i], rgba(c, alpha), {0, 0}};
        v[2 * n + i] = (SDL_Vertex){in[i], rgba(c, alpha), {0, 0}};
        v[3 * n + i] = (SDL_Vertex){{in[i].x - ex, in[i].y - ey}, rgba(c, 0), {0, 0}};
    }
    for (int i = 0; i < n; i++)
        for (int b = 0; b < 3; b++) {
            const int a = b * n + i, a2 = b * n + (i + 1) % n, q[6] = {a, a2, a2 + n, a, a2 + n, a + n};
            memcpy(idx + k, q, sizeof q); k += 6;
        }
    SDL_RenderGeometry(ren, NULL, v, 4 * n, idx, k);
}
/* a plain plane, no shadow (the look has no cards; kept for the few places that need a ground under a picture) */
static void nui_card(float x, float y, float w, float h, float r, unsigned c, int alpha) { nui_box(x, y, w, h, r, c, alpha); }
/* The one mark of the focused element, on every page: a gold line under it, its width (the music player's chosen
 * track). Whole pixels, so it sits on the pixel grid. */
#define NUI_FOCUS_LINE 2
static struct { float x, y, w, h, r; int on; } nui_focused;
static void nui_focus(float x, float y, float w, float h, float r)
{
    nui_focused.x = x; nui_focused.y = y; nui_focused.w = w; nui_focused.h = h; nui_focused.r = r; nui_focused.on = 1;
}
/* a thin line at (x, y) w wide: the rows' separators, the progress line */
static void nui_hair(float x, float y, float w, unsigned c, int a) { fill(x, roundf(y * px) / px, w, 1, c, a); }
static unsigned nui_focus_ring;   /* this frame's mark is a ring of this colour round the element (the Let's Go menu); 0: the line */
/* drawn last (under the hint line and dialogs): what is drawn after the element can't cover it */
static void nui_focus_flush(void)
{
    if (!skin || !nui_focused.on) { nui_focus_ring = 0; return; }
    nui_focused.on = 0;
    if (nui_focus_ring) {   /* the same gap and width on all four sides, its corners following the element's */
        const float o = 6, r = nui_focused.r + o;
        const float x0 = roundf(nui_focused.x * px) / px - o, y0 = roundf(nui_focused.y * px) / px - o;
        const float x1 = roundf((nui_focused.x + nui_focused.w) * px) / px + o, y1 = roundf((nui_focused.y + nui_focused.h) * px) / px + o;
        nui_ring(x0, y0, x1 - x0, y1 - y0, r, 3, nui_focus_ring, 255);
        nui_focus_ring = 0;
        return;
    }
    const float x0 = roundf(nui_focused.x * px) / px, x1 = roundf((nui_focused.x + nui_focused.w) * px) / px;
    const float y = roundf((nui_focused.y + nui_focused.h) * px) / px;
    fill(x0, y - NUI_FOCUS_LINE + 1, x1 - x0, NUI_FOCUS_LINE, skin->accent, 255);
}
static float focus_r = -1;   /* the radius of the element about to be ringed; -1: a control's by its height */
/* a pill (controls) or card corner for the height */
static float nui_round(float h) { return h <= 48 ? h / 2 : fminf(18, h / 3); }
static void nui_tri(float ax, float ay, float bx, float by, float cx, float cy, unsigned c, int a)
{
    const SDL_Vertex v[3] = {{{ax, ay}, rgba(c, a), {0, 0}}, {{bx, by}, rgba(c, a), {0, 0}}, {{cx, cy}, rgba(c, a), {0, 0}}};
    SDL_RenderGeometry(ren, NULL, v, 3, NULL, 0);
}
static void nui_disc(float cx, float cy, float r, unsigned c, int a)   /* a glow, gone at its edge */
{
    SDL_Vertex v[34];
    int idx[96];
    v[0] = (SDL_Vertex){{cx, cy}, rgba(c, a), {0, 0}};
    for (int i = 0; i <= 32; i++) {
        v[1 + i] = (SDL_Vertex){{cx + r * cosf(i * 6.2831853f / 32), cy + r * sinf(i * 6.2831853f / 32)}, rgba(c, 0), {0, 0}};
        if (i < 32) { idx[3 * i] = 0; idx[3 * i + 1] = 1 + i; idx[3 * i + 2] = 2 + i; }
    }
    SDL_RenderGeometry(ren, NULL, v, 34, idx, 96);
}
static void nui_head(int font, float x, float y, unsigned c, int a, int align, const char* s, float gap)   /* spread */
{
    spacing = gap * 0.4f;
    text(font, x, y, c, a, align, s);
    spacing = 0;
}

static int (*nui_scene)(double t);   /* NULL (the PC page tests): none; returns 0 when there is none to show */
/* The place in 3D (home.h's nui_place) or, without one, a quiet dark shade; then a veil so text reads on it.
 * column 1: the music player's black column, solid to x 430, fading into the place by x 760 (the menu, Settings, the
 * Jukebox); 0: the whole screen dimmed evenly (the pages whose content spans the screen); 2: not dimmed (the title). */
static void nui_backdrop(int column)
{
    const NuiSkin* k = skin;
    gradient(0, 0, 1280, 720, rgba(k->bg0, 255), rgba(k->bg1, 255), 1);
    if (nui_scene) nui_scene(nui_clock());   /* the game's place in 3D behind it all (home.h sets this) */
    if (column == 2) return;   /* (the title screen: the place as it is) */
    if (column) {
        fill(0, 0, 430, 720, 0x000000, 255);
        gradient(430, 0, 330, 720, rgba(0x000000, 255), rgba(0x000000, 90), 0);
        fill(760, 0, 520, 720, 0x000000, 90);
    } else fill(0, 0, 1280, 720, 0x000000, 120);   /* (over mapbg_draw's own quieting veil of the menus, alpha 105) */
    gradient(0, 0, 1280, 64, rgba(0x000000, 150), rgba(0x000000, 0), 1);   /* (the top line reads on any sky) */
}
static void nui_background(void) { nui_backdrop(0); }
/* the foot: what is above fades out under the line of buttons */
static void nui_foot_shade(void) { gradient(0, 636, 1280, 84, rgba(0x000000, 0), rgba(0x000000, 235), 1); }

/* ---------------------------------------------------------------- the controller's buttons, drawn */
/* Text centred by its ink, not by its line box: across by its own letters, up and down by a capital's (so every word and
 * letter beside a button sits on one line). align LEFT: it starts at x; CENTER: its middle is x; RIGHT: it ends at x. */
static void nui_ink(int font, const char* s, float* x0, float* x1, float* y0, float* y1)
{
    const Font* f = &fonts[font];
    float cx = 0, cy = 0;
    *x0 = *y0 = 1e9f; *x1 = *y1 = -1e9f;
    while (*s) {
        stbtt_aligned_quad q;
        stbtt_GetPackedQuad(glyph(f, utf8_next(&s)), f->aw, f->ah, 0, &cx, &cy, &q, 0);
        if (q.x1 <= q.x0) continue;
        *x0 = fminf(*x0, q.x0 / px); *x1 = fmaxf(*x1, q.x1 / px); *y0 = fminf(*y0, q.y0 / px); *y1 = fmaxf(*y1, q.y1 / px);
    }
}
static void nui_mid_text(int font, float x, float mid, unsigned c, int a, int align, const char* s)
{
    float x0, x1, y0, y1, hx0, hx1;
    nui_ink(font, "H", &hx0, &hx1, &y0, &y1);
    if (align == CENTER) {
        float t0, t1;
        nui_ink(font, s, &x0, &x1, &t0, &t1);
        x -= (x0 + x1) / 2;
    } else if (align == RIGHT) x -= text_width_raw(font, s);
    text_raw(font, x, mid - (y0 + y1) / 2 - fonts[font].ascent, c, a, LEFT, s);
}
/* A word in its box, centred by the glyphs' own metrics (the line's top, as text() takes it, left words high or low):
 * every badge, pill, button and chip draws its word with this. text_mid: the same at a middle, from x or around it. */
static void text_mid(int font, float x, float mid, unsigned c, int a, int align, const char* s) { nui_mid_text(font, x, mid, c, a, align, shown(s)); }
static void text_box(int font, float x, float y, float w, float h, unsigned c, int a, const char* s) { text_mid(font, x + w / 2, y + h / 2, c, a, CENTER, s); }
#define NUI_BTN 24   /* every button drawn is this high */
/* One button named in a hint line (A B X Y, L R ZL ZR, + -, L-stick R-stick, the arrows: the D-pad with those lit) at
 * (x, mid). Returns its width; draw 0: only that. */
static float nui_glyph(const char* key, float x, float mid, int draw)
{
    const unsigned face = skin->barink, ink = skin->bar;
    const float h = NUI_BTN, top = mid - h / 2;
    if (!strcmp(key, "A") || !strcmp(key, "B") || !strcmp(key, "X") || !strcmp(key, "Y")) {
        if (draw) { nui_box(x, top, h, h, h / 2, face, 255); nui_mid_text(F_SMALL, x + h / 2, mid, ink, 255, CENTER, key); }
        return h;
    }
    if (!strcmp(key, "+") || !strcmp(key, "-")) {
        if (draw) {
            nui_box(x, top, h, h, h / 2, face, 255);
            fill(x + h / 2 - 6, mid - 1.5f, 12, 3, ink, 255);
            if (key[0] == '+') fill(x + h / 2 - 1.5f, mid - 6, 3, 12, ink, 255);
        }
        return h;
    }
    if (!strcmp(key, "L") || !strcmp(key, "R") || !strcmp(key, "ZL") || !strcmp(key, "ZR")) {
        const int left = key[key[0] == 'Z'] == 'L';
        const float w = 36, big = key[0] == 'Z' ? 13 : 9;
        if (draw) {   /* a shoulder button: its outer top corner round, a trigger's more so */
            nui_blob(x, top, w, h, left ? big : 6, left ? 6 : big, 6, 6, face, 255);
            nui_mid_text(F_SMALL, x + w / 2, mid, ink, 255, CENTER, key);
        }
        return w;
    }
    if (!strncasecmp(key, "L-stick", 7) || !strncasecmp(key, "R-stick", 7)) {   /* ("R-Stick" in a translation) */
        if (draw) {
            nui_ring(x, top, h, h, h / 2, 2, face, 255);
            nui_box(x + 4, top + 4, h - 8, h - 8, h / 2 - 4, face, 255);
            const char one[2] = {key[0], 0};
            nui_mid_text(F_SMALL, x + h / 2, mid, ink, 255, CENTER, one);
        }
        return h;
    }
    const int left = strstr(key, "←") != NULL, right = strstr(key, "→") != NULL, up = strstr(key, "↑") != NULL, down = strstr(key, "↓") != NULL;
    if (left || right || up || down) {
        if (draw) {
            const float arm = 9, off = (h - arm) / 2;
            nui_box(x + off, top, arm, h, 2.5f, face, 90);
            nui_box(x, top + off, h, arm, 2.5f, face, 90);
            fill(x + off, top + off, arm, arm, face, 90);
            if (up) nui_box(x + off, top, arm, 10, 2.5f, face, 255);
            if (down) nui_box(x + off, top + h - 10, arm, 10, 2.5f, face, 255);
            if (left) nui_box(x, top + off, 10, arm, 2.5f, face, 255);
            if (right) nui_box(x + h - 10, top + off, 10, arm, 2.5f, face, 255);
        }
        return h;
    }
    return -4;   /* ("/", "press": nothing of its own) */
}
/* a hint: its buttons and its word ("L / R", "Pages"); returns the width. Every place that names a button draws it here. */
static float nui_key(float x, float mid, const char* keys, const char* word, unsigned col, int draw)
{
    char line[80], *save = NULL;
    snprintf(line, sizeof line, "%s", keys);
    float at = x;
    for (char* t = strtok_r(line, " ", &save); t; t = strtok_r(NULL, " ", &save)) at += nui_glyph(t, at, mid, draw) + 4;
    at -= 4;
    if (!word) return at - x;
    at += 8;
    if (draw) nui_mid_text(F_BODY, at, mid, col, 255, LEFT, word);
    return at + text_width_raw(F_BODY, word) - x;
}
#define NUI_HINT_MID 690.0f   /* the foot line's middle, on every screen */
#define NUI_HINT_X 54.0f       /* where it starts: the column's left edge */
static int nui_no_pages;   /* 1: the line's "L / R" entry is left out */
/* "A  OK     B  Back" (entries by 3 or more spaces, buttons and word by 2), translated before it is cut; drawn from x
 * at its middle mid (white buttons, light words), no wider than room (the last entries go when it is too long) */
static void nui_hints_at(const char* hints, float x, float mid, float room)
{
    char line[700];
    snprintf(line, sizeof line, "%s", TR(hints));
    char* part[14];
    int n = 0;
    for (char* s = line; s && n < 14;) {
        char* next = strstr(s, "   ");
        if (next) { *next = 0; next += 3; while (*next == ' ') next++; }
        part[n++] = s;
        s = next;
    }
    float w[14], all = 0, gap = 30;
    char* word[14];
    int m = 0;
    for (int i = 0; i < n; i++) {
        char* v = strstr(part[i], "  ");
        if (!v) continue;
        *v = 0; v += 2; while (*v == ' ') v++;
        if (nui_no_pages && !strcmp(part[i], "L / R")) continue;
        part[m] = part[i]; word[m] = v; w[m] = nui_key(0, mid, part[m], v, 0, 0); all += w[m]; m++;
    }
    if (m > 1 && all + gap * (m - 1) > room) gap = fmaxf(14, (room - all) / (m - 1));
    while (m > 1 && all + gap * (m - 1) > room) all -= w[--m];   /* too long still: the last entries go */
    for (int i = 0; i < m; i++) {
        nui_key(x, mid, part[i], word[i], 0xe4e4e8, 1);
        x += w[i] + gap;
    }
}
/* the foot line: the shade, then the buttons (a dialog's own line instead, when it set one this frame) */
static void nui_hints(const char* hints)
{
    /* (over a dialog, whose panel reaches y 684: the line goes to the screen's foot on a black band, under the panel) */
    if (skin_dialog) fill(0, 688, 1280, 32, 0x000000, 255);
    else nui_foot_shade();
    nui_hints_at(nui_hint_override ? nui_hint_override : hints, NUI_HINT_X, skin_dialog ? 704 : NUI_HINT_MID, 1280 - 2 * NUI_HINT_X);
    nui_hint_override = NULL;
}

/* a page's content area: the place, dimmed evenly */
static void nui_window(float x, float y, float w, float h)
{
    (void)x; (void)y; (void)w; (void)h;
    nui_background();
}
/* the screen's name at the top left, small and white (the music player's has none: the column says what it is) */
static void nui_header(const char* title, float h)
{
    (void)h;
    text_mid(F_LABEL, NUI_HINT_X, 30, C->text, 255, LEFT, title);
}

#endif
