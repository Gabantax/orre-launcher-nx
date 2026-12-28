/* Switch only: the Orre Launcher's look for the games' own screens (host/orrepanel.h says what each piece is). Drawn in
 * software, as host/panelkit.h draws: each pixel's cover worked out from the shape's edge, so edges are smooth at any
 * scale. Text is Inter SemiBold (host/hdfont.c's colo_inter_ttf, the launcher's typeface) at the launcher's pixel heights
 * (stbtt_ScaleForPixelHeight, no kerning, as its baked atlases are), its glyphs kept once rasterised. */
#ifdef __SWITCH__
#include "orrepanel.h"
#include "i18n.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../ext/stb/stb_truetype.h"

extern const unsigned char colo_inter_ttf[];   /* host/hdfont.c */

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* ---------------------------------------------------------------- the picture */
int orre_canvas(OrreCanvas* c, int w, int h)
{
    if (w <= 0 || h <= 0) return 0;
    if (!c->px || c->w != w || c->h != h) {
        free(c->px);
        c->px = (unsigned char*)malloc((size_t)w * h * 4);
        c->w = c->px ? w : 0;
        c->h = c->px ? h : 0;
        if (!c->px) return 0;
    }
    memset(c->px, 0, (size_t)w * h * 4);
    return 1;
}

OrreScreen orre_screen(OrreCanvas* c)
{
    const float u = fminf(c->w / ORRE_W, c->h / ORRE_H);
    OrreScreen s = {c, u, (c->w - ORRE_W * u) / 2, (c->h - ORRE_H * u) / 2};
    return s;
}

OrreScreen orre_screen_u(OrreCanvas* c, float u)
{
    OrreScreen s = {c, u, 0, 0};
    return s;
}

/* rgb at cover a (0..1) over the pixel: straight alpha, as the renderer blends the picture */
static void put(OrreCanvas* c, int x, int y, unsigned rgb, float a)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h || a <= 0) return;
    unsigned char* d = c->px + ((size_t)y * c->w + x) * 4;
    if (a >= 1) { d[0] = (unsigned char)(rgb >> 16); d[1] = (unsigned char)(rgb >> 8); d[2] = (unsigned char)rgb; d[3] = 255; return; }
    const float da = d[3] / 255.0f, oa = a + da * (1 - a);
    if (oa <= 0) return;
    const float k = da * (1 - a);
    d[0] = (unsigned char)(((rgb >> 16 & 255) * a + d[0] * k) / oa + 0.5f);
    d[1] = (unsigned char)(((rgb >> 8 & 255) * a + d[1] * k) / oa + 0.5f);
    d[2] = (unsigned char)(((rgb & 255) * a + d[2] * k) / oa + 0.5f);
    d[3] = (unsigned char)(oa * 255 + 0.5f);
}

/* ---------------------------------------------------------------- shapes */
#define PX(s, x) ((s)->ox + (x) * (s)->u)
#define PY(s, y) ((s)->oy + (y) * (s)->u)

/* the box x0..x1, y0..y1 (picture pixels) with round corners, covered by a times alpha */
static void blob_px(OrreCanvas* c, float x0, float y0, float x1, float y1, const float r_in[4], unsigned rgb, float alpha)
{
    if (x1 <= x0 || y1 <= y0 || alpha <= 0) return;
    float r[4];
    const float lim = fminf(x1 - x0, y1 - y0) / 2;
    for (int i = 0; i < 4; i++) r[i] = fminf(fmaxf(r_in[i], 0), lim);
    const int iy0 = (int)floorf(y0) < 0 ? 0 : (int)floorf(y0), iy1 = (int)ceilf(y1) > c->h ? c->h : (int)ceilf(y1);
    const int ix0 = (int)floorf(x0) < 0 ? 0 : (int)floorf(x0), ix1 = (int)ceilf(x1) > c->w ? c->w : (int)ceilf(x1);
    uint32_t same_under = 0, same_out = 0;
    int same = 0;
    for (int y = iy0; y < iy1; y++) {
        const float py = y + 0.5f, vy = clamp01(py - y0 + 0.5f) * clamp01(y1 - py + 0.5f);
        same = 0;
        for (int x = ix0; x < ix1; x++) {
            const float px = x + 0.5f;
            float cover = vy * clamp01(px - x0 + 0.5f) * clamp01(x1 - px + 0.5f);
            /* the corner the pixel is in, if any: its circle's edge */
            const int left = px < (x0 + x1) / 2, top = py < (y0 + y1) / 2;
            const float rr = r[top ? (left ? 0 : 1) : (left ? 3 : 2)];
            if (rr > 0) {
                const float cx = left ? x0 + rr : x1 - rr, cy = top ? y0 + rr : y1 - rr;
                if ((left ? px < cx : px > cx) && (top ? py < cy : py > cy))
                    cover = clamp01(rr - sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy)) + 0.5f);
            }
            if (cover >= 1) {   /* (inside, over the same pixel as the last: the last one's sum again) */
                unsigned char* d = c->px + ((size_t)y * c->w + x) * 4;
                uint32_t under;
                memcpy(&under, d, 4);
                if (same && under == same_under) { memcpy(d, &same_out, 4); continue; }
                put(c, x, y, rgb, alpha);
                same_under = under;
                memcpy(&same_out, d, 4);
                same = 1;
                continue;
            }
            put(c, x, y, rgb, cover * alpha);
        }
    }
}

void orre_blob(const OrreScreen* s, float x, float y, float w, float h, float tl, float tr, float br, float bl, unsigned rgb, int a)
{
    const float r[4] = {tl * s->u, tr * s->u, br * s->u, bl * s->u};
    blob_px(s->c, PX(s, x), PY(s, y), PX(s, x + w), PY(s, y + h), r, rgb, a / 255.0f);
}

void orre_box(const OrreScreen* s, float x, float y, float w, float h, float r, unsigned rgb, int a)
{
    orre_blob(s, x, y, w, h, r, r, r, r, rgb, a);
}

void orre_fill(const OrreScreen* s, float x, float y, float w, float h, unsigned rgb, int a)
{
    orre_blob(s, x, y, w, h, 0, 0, 0, 0, rgb, a);
}

void orre_gradient(const OrreScreen* s, float x, float y, float w, float h, unsigned rgb, int a0, int a1, int vertical)
{
    OrreCanvas* c = s->c;
    const float X0 = PX(s, x), Y0 = PY(s, y), X1 = PX(s, x + w), Y1 = PY(s, y + h);
    const int iy0 = Y0 < 0 ? 0 : (int)floorf(Y0), iy1 = Y1 > c->h ? c->h : (int)ceilf(Y1);
    const int ix0 = X0 < 0 ? 0 : (int)floorf(X0), ix1 = X1 > c->w ? c->w : (int)ceilf(X1);
    for (int py = iy0; py < iy1; py++)
        for (int px = ix0; px < ix1; px++) {
            const float t = vertical ? clamp01((py + 0.5f - Y0) / (Y1 - Y0)) : clamp01((px + 0.5f - X0) / (X1 - X0));
            const float edge = clamp01(py + 1 - Y0) * clamp01(Y1 - py) * clamp01(px + 1 - X0) * clamp01(X1 - px);
            put(c, px, py, rgb, (a0 + (a1 - a0) * t) / 255.0f * edge);
        }
}

/* the signed distance from (fx, fy) to a round box's edge, outside > 0 */
static float rbox_dist(float fx, float fy, float x0, float y0, float x1, float y1, float r)
{
    r = fmaxf(0, fminf(r, fminf(x1 - x0, y1 - y0) / 2));
    const float qx = fabsf(fx - (x0 + x1) / 2) - ((x1 - x0) / 2 - r), qy = fabsf(fy - (y0 + y1) / 2) - ((y1 - y0) / 2 - r);
    const float ox = fmaxf(qx, 0), oy = fmaxf(qy, 0);
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
}

void orre_ring(const OrreScreen* s, float x, float y, float w, float h, float r, float t, unsigned rgb, int a)
{
    OrreCanvas* c = s->c;
    const float X0 = PX(s, x), Y0 = PY(s, y), X1 = PX(s, x + w), Y1 = PY(s, y + h), R = r * s->u, T = t * s->u;
    for (int py = (int)floorf(Y0); py < (int)ceilf(Y1); py++)
        for (int px = (int)floorf(X0); px < (int)ceilf(X1); px++) {
            const float fx = px + 0.5f, fy = py + 0.5f;
            const float outer = clamp01(0.5f - rbox_dist(fx, fy, X0, Y0, X1, Y1, R));
            const float inner = clamp01(0.5f - rbox_dist(fx, fy, X0 + T, Y0 + T, X1 - T, Y1 - T, R - T));
            put(c, px, py, rgb, (outer - inner) * a / 255.0f);
        }
}

void orre_hair(const OrreScreen* s, float x, float y, float w, unsigned rgb, int a)
{
    OrreCanvas* c = s->c;
    const int py = (int)roundf(PY(s, y));
    const float X0 = PX(s, x), X1 = PX(s, x + w);
    for (int px = (int)floorf(X0); px < (int)ceilf(X1); px++) put(c, px, py, rgb, clamp01(px + 1 - X0) * clamp01(X1 - px) * a / 255.0f);
}

void orre_line(const OrreScreen* s, float x0, float y0, float x1, float y1, float t, unsigned rgb, int a)
{
    OrreCanvas* c = s->c;
    const float ax = PX(s, x0), ay = PY(s, y0), bx = PX(s, x1), by = PY(s, y1), half = t * s->u / 2;
    const float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    for (int py = (int)floorf(fminf(ay, by) - half - 1); py <= (int)ceilf(fmaxf(ay, by) + half + 1); py++)
        for (int px = (int)floorf(fminf(ax, bx) - half - 1); px <= (int)ceilf(fmaxf(ax, bx) + half + 1); px++) {
            const float fx = px + 0.5f, fy = py + 0.5f;
            const float k = len2 > 0 ? clamp01(((fx - ax) * dx + (fy - ay) * dy) / len2) : 0;
            const float ex = fx - (ax + k * dx), ey = fy - (ay + k * dy);
            put(c, px, py, rgb, clamp01(half - sqrtf(ex * ex + ey * ey) + 0.5f) * a / 255.0f);
        }
}

void orre_chevron(const OrreScreen* s, float x, float mid, int dir, unsigned rgb, int a)
{
    /* ui_chevron: 7 across, 16 high, 1.6 thick */
    orre_line(s, x - 6.2f * dir, mid - 7.4f, x - 0.6f * dir, mid, 1.6f, rgb, a);
    orre_line(s, x - 6.2f * dir, mid + 7.4f, x - 0.6f * dir, mid, 1.6f, rgb, a);
}

/* ---------------------------------------------------------------- text */
static stbtt_fontinfo font;
static int font_ready;
static float cap_units;   /* a capital's height (H's ink), in font units */
static int font_init(void)
{
    if (!font_ready) {
        font_ready = stbtt_InitFont(&font, colo_inter_ttf, stbtt_GetFontOffsetForIndex(colo_inter_ttf, 0)) ? 1 : -1;
        if (font_ready > 0) {
            int x0, y0, x1, y1;
            stbtt_GetCodepointBox(&font, 'H', &x0, &y0, &x1, &y1);
            cap_units = (float)y1;
        }
    }
    return font_ready > 0;
}

static int utf8_next(const char** s)
{
    const unsigned char* p = (const unsigned char*)*s;
    int c = *p++;
    if (c >= 0xF0 && p[0] && p[1] && p[2]) { c = (c & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63); p += 3; }
    else if (c >= 0xE0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
    else if (c >= 0xC0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63); p += 1; }
    *s = (const char*)p;
    return c;
}

/* a glyph once rasterised: by code point, size (eighths of a pixel) and the pen's place within its pixel (quarters) */
typedef struct { int cp, size8, shift4, used; int x0, y0, w, h; unsigned char* bm; } Glyph;
enum { GLYPHS = 2048, GLYPHS_KEPT = 1536 };
static Glyph glyphs[GLYPHS];
static int nglyphs;

static const Glyph* glyph(int cp, float px_size, int shift4)
{
    const int size8 = (int)lrintf(px_size * 8);
    unsigned h = (unsigned)cp * 2654435761u ^ (unsigned)size8 * 40503u ^ (unsigned)shift4 * 97u;
    for (int i = 0; i < GLYPHS; i++) {
        Glyph* g = &glyphs[(h + i) % GLYPHS];
        if (g->used && g->cp == cp && g->size8 == size8 && g->shift4 == shift4) return g;
        if (!g->used) {
            if (nglyphs >= GLYPHS_KEPT) {   /* full: start again (a screen needs a few hundred) */
                for (int k = 0; k < GLYPHS; k++) { free(glyphs[k].bm); glyphs[k] = (Glyph){0}; }
                nglyphs = 0;
                return glyph(cp, px_size, shift4);
            }
            const float scale = stbtt_ScaleForPixelHeight(&font, size8 / 8.0f), shift = shift4 / 4.0f;
            int x0, y0, x1, y1;
            stbtt_GetCodepointBitmapBoxSubpixel(&font, cp, scale, scale, shift, 0, &x0, &y0, &x1, &y1);
            *g = (Glyph){cp, size8, shift4, 1, x0, y0, x1 - x0, y1 - y0, NULL};
            if (g->w > 0 && g->h > 0 && g->w <= 512 && g->h <= 512) {
                g->bm = (unsigned char*)malloc((size_t)g->w * g->h);
                if (g->bm) stbtt_MakeCodepointBitmapSubpixel(&font, g->bm, g->w, g->h, g->w, scale, scale, shift, 0, cp);
            }
            nglyphs++;
            return g;
        }
    }
    return NULL;
}

/* a code point Inter lacks shows as '?' */
static int known(int cp) { return stbtt_FindGlyphIndex(&font, cp) ? cp : '?'; }

/* the width of text at size (layout pixels) on s */
float orre_text_width_raw(const OrreScreen* s, float size, const char* text)
{
    if (!font_init() || !text) return 0;
    const float scale = stbtt_ScaleForPixelHeight(&font, size * s->u);
    float w = 0;
    while (*text) {
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&font, known(utf8_next(&text)), &adv, &lsb);
        w += adv * scale;
    }
    return w / s->u;
}

float orre_text_width(const OrreScreen* s, float size, const char* text) { return orre_text_width_raw(s, size, i18n_tr(text)); }

float orre_text_raw(const OrreScreen* s, float x, float mid, float size, unsigned rgb, int a, int align, const char* text)
{
    if (!font_init() || !text || !*text || a <= 0) return 0;
    const float w = orre_text_width_raw(s, size, text);
    if (align == ORRE_CENTER) x -= w / 2;
    else if (align == ORRE_RIGHT) x -= w;
    const float px_size = size * s->u, scale = stbtt_ScaleForPixelHeight(&font, px_size);
    float pen = PX(s, x);
    const int base = (int)lrintf(PY(s, mid) + cap_units * scale / 2);
    OrreCanvas* c = s->c;
    const float alpha = a / 255.0f;
    while (*text) {
        const int cp = known(utf8_next(&text));
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&font, cp, &adv, &lsb);
        const float ix = floorf(pen);
        const int shift4 = (int)((pen - ix) * 4) & 3;
        const Glyph* g = glyph(cp, px_size, shift4);
        if (g && g->bm) {
            const int ox = (int)ix + g->x0, oy = base + g->y0;
            for (int j = 0; j < g->h; j++) {
                const int y = oy + j;
                if (y < 0 || y >= c->h) continue;
                for (int i = 0; i < g->w; i++) {
                    const unsigned char v = g->bm[j * g->w + i];
                    if (v) put(c, ox + i, y, rgb, v / 255.0f * alpha);
                }
            }
        }
        pen += adv * scale;
    }
    return w;
}

float orre_text(const OrreScreen* s, float x, float mid, float size, unsigned rgb, int a, int align, const char* text)
{
    return orre_text_raw(s, x, mid, size, rgb, a, align, i18n_tr(text));
}

const char* orre_fit(const OrreScreen* s, float size, const char* text, float w)
{
    static char buf[4][256];
    static int at;
    char* out = buf[at++ & 3];
    snprintf(out, 256, "%s", i18n_tr(text));
    if (orre_text_width_raw(s, size, out) <= w) return out;
    size_t len = strlen(out);
    while (len > 0) {
        do len--; while (len > 0 && ((unsigned char)out[len] & 0xC0) == 0x80);   /* (whole UTF-8 characters) */
        char t[256];
        snprintf(t, sizeof t, "%.*s\xE2\x80\xA6", (int)len, out);
        if (orre_text_width_raw(s, size, t) <= w || !len) { snprintf(out, 256, "%s", t); break; }
    }
    return out;
}

int orre_wrap(const OrreScreen* s, float size, float width, const char* text, char lines[][256], int max)
{
    int n = 0;
    const char* p = i18n_tr(text ? text : "");
    while (*p && n < max) {
        while (*p == ' ') p++;
        if (!*p) break;
        const char* end = p;   /* the line: from p to end */
        for (const char* q = p;;) {
            const char* we = q;
            while (*we && *we != ' ' && *we != '\n') we++;
            char trial[256];
            snprintf(trial, sizeof trial, "%.*s", (int)(we - p), p);
            if (end != p && orre_text_width_raw(s, size, trial) > width) break;
            end = we;
            if (!*we || *we == '\n') break;
            q = we + 1;
        }
        snprintf(lines[n++], 256, "%.*s", (int)(end - p), p);
        p = end;
        if (*p == '\n') p++;
    }
    return n;
}

/* ---------------------------------------------------------------- the launcher's pieces */
void orre_shades(const OrreScreen* s)
{
    /* (across the whole picture: a wider one than 16:9 has them to its edges) */
    const float l = -s->ox / s->u, w = s->c->w / s->u, foot = ORRE_H - ORRE_FOOT_SHADE;
    orre_gradient(s, l, -s->oy / s->u, w, ORRE_TOP_SHADE + s->oy / s->u, ORRE_BLACK, 150, 0, 1);
    orre_gradient(s, l, foot, w, ORRE_FOOT_SHADE + s->oy / s->u, ORRE_BLACK, 0, 235, 1);
}

void orre_header(const OrreScreen* s, const char* caption, const char* title)
{
    if (caption && *caption) orre_text(s, ORRE_LIST_X, ORRE_CAPTION_MID, ORRE_F_BODY, ORRE_DIM, 255, ORRE_LEFT, caption);
    if (title && *title) orre_text_raw(s, ORRE_LIST_X, ORRE_TITLE_MID, ORRE_F_H1, ORRE_WHITE, 255, ORRE_LEFT, orre_fit(s, ORRE_F_H1, title, ORRE_LIST_W));
}

void orre_focus(const OrreScreen* s, float x, float y, float w, float h)
{
    /* whole pixels, as the launcher's (on the pixel grid) */
    OrreCanvas* c = s->c;
    const int x0 = (int)lrintf(PX(s, x)), x1 = (int)lrintf(PX(s, x + w)), y1 = (int)lrintf(PY(s, y + h));
    const int t = (int)fmaxf(1, lrintf(ORRE_FOCUS_LINE * s->u));
    for (int yy = y1 - t; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) put(c, xx, yy, ORRE_GOLD, 1);
}

float orre_row(const OrreScreen* s, float x, float w, float y, float h, const char* label, const char* value, int on, int off, int arrows)
{
    const float mid = y + h / 2 - 2;
    const unsigned ink = off ? ORRE_OFF : on ? ORRE_WHITE : ORRE_GREY;
    float room = w - 8;
    if (value && *value) {
        const float right = x + w, end = right - (on && arrows ? 26 : 0);
        const char* v = orre_fit(s, ORRE_F_BODY, value, 360);
        const float vw = orre_text_width_raw(s, ORRE_F_BODY, v);
        orre_text_raw(s, end, mid, ORRE_F_BODY, off ? ORRE_OFF : on ? ORRE_WHITE : ORRE_GREY, 255, ORRE_RIGHT, v);
        if (on && arrows && !off) {
            orre_chevron(s, right - 6, mid, 1, ORRE_WHITE, 255);
            orre_chevron(s, end - vw - 14, mid, -1, ORRE_WHITE, 255);
        }
        room -= vw + 28 + (on && arrows ? 26 : 0);
    }
    orre_text_raw(s, x, mid, ORRE_F_LABEL, ink, 255, ORRE_LEFT, orre_fit(s, ORRE_F_LABEL, label, room));
    orre_hair(s, x, y + h - 1, w, ORRE_LINE, 255);
    if (on) orre_focus(s, x, y, w, h);
    return mid;
}

void orre_scroll(const OrreScreen* s, float x, float top, float h, int first, int rows, int n)
{
    if (n <= rows) return;
    const float knob = fmaxf(30, h * rows / n);
    orre_fill(s, x, top, 2, h, ORRE_WHITE, 40);
    orre_fill(s, x - 1, top + (h - knob) * first / (n - rows), 4, knob, ORRE_WHITE, 170);
}

/* one button (nui_glyph): its width; draw 0: only that */
static float key_glyph(const OrreScreen* s, const char* key, float x, float mid, int draw)
{
    const unsigned face = ORRE_KEY_FACE, ink = ORRE_KEY_INK;
    const float h = ORRE_KEY_H, top = mid - h / 2;
    if (!strcmp(key, "A") || !strcmp(key, "B") || !strcmp(key, "X") || !strcmp(key, "Y")) {
        if (draw) { orre_box(s, x, top, h, h, h / 2, face, 255); orre_text_raw(s, x + h / 2, mid, ORRE_F_SMALL, ink, 255, ORRE_CENTER, key); }
        return h;
    }
    if (!strcmp(key, "+") || !strcmp(key, "-") || !strcmp(key, "\xE2\x88\x92")) {
        if (draw) {
            orre_box(s, x, top, h, h, h / 2, face, 255);
            orre_fill(s, x + h / 2 - 6, mid - 1.5f, 12, 3, ink, 255);
            if (key[0] == '+') orre_fill(s, x + h / 2 - 1.5f, mid - 6, 3, 12, ink, 255);
        }
        return h;
    }
    if (!strcmp(key, "L") || !strcmp(key, "R") || !strcmp(key, "ZL") || !strcmp(key, "ZR")) {
        const int left = key[key[0] == 'Z'] == 'L';
        const float w = 36, big = key[0] == 'Z' ? 13 : 9;
        if (draw) {   /* a shoulder button: its outer top corner round, a trigger's more so */
            orre_blob(s, x, top, w, h, left ? big : 6, left ? 6 : big, 6, 6, face, 255);
            orre_text_raw(s, x + w / 2, mid, ORRE_F_SMALL, ink, 255, ORRE_CENTER, key);
        }
        return w;
    }
    if (!strcmp(key, "LS") || !strcmp(key, "RS")) {   /* a stick pressed */
        if (draw) {
            orre_ring(s, x, top, h, h, h / 2, 2, face, 255);
            orre_box(s, x + 4, top + 4, h - 8, h - 8, h / 2 - 4, face, 255);
            const char one[2] = {key[0], 0};
            orre_text_raw(s, x + h / 2, mid, ORRE_F_TINY, ink, 255, ORRE_CENTER, one);
        }
        return h;
    }
    const int left = strstr(key, "\xE2\x86\x90") != NULL, right = strstr(key, "\xE2\x86\x92") != NULL;
    const int up = strstr(key, "\xE2\x86\x91") != NULL, down = strstr(key, "\xE2\x86\x93") != NULL;
    if (left || right || up || down) {   /* the D-pad, the arrows named lit */
        if (draw) {
            const float arm = 9, off = (h - arm) / 2;
            orre_box(s, x + off, top, arm, h, 2.5f, face, 90);
            orre_box(s, x, top + off, off, arm, 2.5f, face, 90);
            orre_box(s, x + off + arm, top + off, off, arm, 2.5f, face, 90);
            if (up) orre_box(s, x + off, top, arm, 10, 2.5f, face, 255);
            if (down) orre_box(s, x + off, top + h - 10, arm, 10, 2.5f, face, 255);
            if (left) orre_box(s, x, top + off, 10, arm, 2.5f, face, 255);
            if (right) orre_box(s, x + h - 10, top + off, 10, arm, 2.5f, face, 255);
        }
        return h;
    }
    if (!strcmp(key, "/")) {
        if (draw) orre_text_raw(s, x, mid, ORRE_F_BODY, ORRE_DIM, 255, ORRE_LEFT, "/");
        return orre_text_width_raw(s, ORRE_F_BODY, "/");
    }
    /* anything else (a key on a keyboard): its name in a box */
    const float w = orre_text_width_raw(s, ORRE_F_TINY, key) + 14;
    if (draw) { orre_box(s, x, top, w, h, 6, face, 255); orre_text_raw(s, x + w / 2, mid, ORRE_F_TINY, ink, 255, ORRE_CENTER, key); }
    return w;
}

static int keys_as_named;   /* orre_hints_switch: the keys are the Switch's already, not the game's */
float orre_key(const OrreScreen* s, float x, float mid, const char* keys, const char* word, unsigned rgb, int draw)
{
    char line[96], *save = NULL;
    snprintf(line, sizeof line, "%s", keys);
    float at = x;
    int any = 0;
    for (char* t = strtok_r(line, " ", &save); t; t = strtok_r(NULL, " ", &save)) {
        at += key_glyph(s, keys_as_named ? t : orre_button(t), at, mid, draw) + 4;
        any = 1;
    }
    if (any) at -= 4;
    if (!word || !*word) return at - x;
    at += 8;
    if (draw) orre_text(s, at, mid, ORRE_F_BODY, rgb, 255, ORRE_LEFT, word);
    return at + orre_text_width(s, ORRE_F_BODY, word) - x;
}

void orre_hints_at(const OrreScreen* s, const char* hints, float x, float mid, float room)
{
    char line[600];
    snprintf(line, sizeof line, "%s", hints ? hints : "");
    char* part[14];
    char* word[14];
    float w[14], all = 0, gap = 30;
    int n = 0;
    for (char* p = line; p && *p && n < 14;) {
        char* next = strstr(p, "   ");
        if (next) { *next = 0; next += 3; while (*next == ' ') next++; }
        char* v = strstr(p, "  ");
        if (v) { *v = 0; v += 2; while (*v == ' ') v++; }
        part[n] = p; word[n] = v ? v : (char*)"";
        w[n] = orre_key(s, 0, mid, part[n], word[n], 0, 0);
        all += w[n];
        n++;
        p = next;
    }
    if (n > 1 && all + gap * (n - 1) > room) gap = fmaxf(14, (room - all) / (n - 1));
    while (n > 1 && all + gap * (n - 1) > room) all -= w[--n];   /* too long still: the last entries go */
    for (int i = 0; i < n; i++) {
        orre_key(s, x, mid, part[i], word[i], ORRE_HINT_WORD, 1);
        x += w[i] + gap;
    }
}

void orre_hints(const OrreScreen* s, const char* hints)
{
    orre_hints_at(s, hints, ORRE_HINT_X, ORRE_HINT_MID, ORRE_W - 2 * ORRE_HINT_X);
}

void orre_hints_switch(const OrreScreen* s, const char* hints)
{
    keys_as_named = 1;
    orre_hints(s, hints);
    keys_as_named = 0;
}

void orre_dialog(const OrreScreen* s, const char* text, const char* first, const char* second, int which)
{
    orre_fill(s, -s->ox / s->u, -s->oy / s->u, s->c->w / s->u, s->c->h / s->u, ORRE_BLACK, ORRE_DIALOG_ALPHA);
    char lines[6][256];
    const int n = orre_wrap(s, ORRE_F_H2, 840, text, lines, 6);
    const float lh = ORRE_F_H2 * 1.38f, by = 420, top = by - 40 - n * lh;
    for (int i = 0; i < n; i++) orre_text_raw(s, 640, top + lh * (i + 0.5f), ORRE_F_H2, ORRE_WHITE, 255, ORRE_CENTER, lines[i]);
    const char* word[2] = {first, second};
    for (int i = 0; i < 2; i++) {
        const float bx = i ? 670 : 330, bw = 280, bh = 52;
        orre_text(s, bx + bw / 2, by + bh / 2, ORRE_F_LABEL, i == which ? ORRE_WHITE : ORRE_GREY, 255, ORRE_CENTER, word[i]);
        orre_hair(s, bx, by + bh - 1, bw, ORRE_LINE, 255);
        if (i == which) orre_focus(s, bx, by, bw, bh);
    }
}

void orre_toast(const OrreScreen* s, float y, const char* text)
{
    const float w = fminf(1100, orre_text_width(s, ORRE_F_LABEL, text) + 120), x = 640 - w / 2;
    orre_gradient(s, x - 120, y, 120, 60, ORRE_BLACK, 0, 225, 0);
    orre_fill(s, x, y, w, 60, ORRE_BLACK, 225);
    orre_gradient(s, x + w, y, 120, 60, ORRE_BLACK, 225, 0, 0);
    orre_fill(s, x + 40, y + 59, w - 80, 1, ORRE_GOLD, 255);
    orre_text_raw(s, 640, y + 30, ORRE_F_LABEL, ORRE_WHITE, 255, ORRE_CENTER, orre_fit(s, ORRE_F_LABEL, text, w - 60));
}

void orre_progress(const OrreScreen* s, float x, float y, float w, double done)
{
    done = done < 0 ? 0 : done > 1 ? 1 : done;
    orre_fill(s, x, y, w, 2, ORRE_WHITE, 46);
    if (done > 0) orre_fill(s, x, y, (float)(w * done), 2, ORRE_GOLD, 255);
}

void orre_loading(OrreCanvas* c, int w, int h, const char* title, const char* note, const char* count, double done)
{
    /* as the launcher's wait for a game (home.h): the words at the list's left, the line under them, the count at its end.
     * Shown ten times a second while the console works: the words are drawn once, then only the line and the count. */
    static const OrreCanvas* last;
    static char last_title[160], last_note[400];
    static float line_y;
    const int again = last == c && c->px && c->w == w && c->h == h && !strcmp(last_title, title ? title : "") && !strcmp(last_note, note ? note : "");
    OrreScreen s;
    if (!again) {
        if (!orre_canvas(c, w, h)) return;
        for (size_t i = 3; i < (size_t)w * h * 4; i += 4) c->px[i] = 255;   /* black, opaque */
        s = orre_screen(c);
        orre_text(&s, ORRE_LIST_X, 300, ORRE_F_H1, ORRE_WHITE, 255, ORRE_LEFT, title);
        char lines[3][256];
        const int n = orre_wrap(&s, ORRE_F_BODY, 900, note, lines, 3);
        for (int i = 0; i < n; i++) orre_text_raw(&s, ORRE_LIST_X, 352 + i * 25, ORRE_F_BODY, ORRE_HELP, 255, ORRE_LEFT, lines[i]);
        line_y = 352 + n * 25 + 22;
        last = c;
        snprintf(last_title, sizeof last_title, "%s", title ? title : "");
        snprintf(last_note, sizeof last_note, "%s", note ? note : "");
    } else {
        s = orre_screen(c);
        orre_fill(&s, ORRE_LIST_X - 4, line_y - 4, ORRE_LIST_W + 8, 50, ORRE_BLACK, 255);   /* (the line and the count again) */
    }
    orre_progress(&s, ORRE_LIST_X, line_y, ORRE_LIST_W, done);
    if (count && *count) orre_text_raw(&s, ORRE_LIST_X + ORRE_LIST_W, line_y + 26, ORRE_F_BODY, ORRE_DIM, 255, ORRE_RIGHT, count);
}

/* the screens over the game start from the same picture (the shades, nothing else): made once a size, then copied */
int orre_canvas_shaded(OrreCanvas* c, int w, int h)
{
    static OrreCanvas bg;
    static int bg_w, bg_h;
    if (!bg.px || bg_w != w || bg_h != h) {
        if (!orre_canvas(&bg, w, h)) return 0;
        const OrreScreen s = orre_screen(&bg);
        orre_shades(&s);
        bg_w = w; bg_h = h;
    }
    if (!orre_canvas(c, w, h)) return 0;
    memcpy(c->px, bg.px, (size_t)w * h * 4);
    return 1;
}

double orre_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

void orre_drawn(const char* what, double since, int first)
{
    extern void colo_log(const char* fmt, ...);
    const double ms = orre_ms() - since;
    if (first || ms > 16) colo_log("%s: drawn in %.1f ms%s\n", what, ms, first ? "" : " (slow)");
}

/* ---------------------------------------------------------------- the rest */
void orre_sound(int se)
{
    if (se < 0 || se > 2) return;
    /* the game's menu sounds, as host/saveslots.c plays them (and the launcher's: ui/uisound.h, the same ids) */
#if defined(COLO_XD) && COLO_XD
    extern void GSsndPlayNow(uint16_t sound);
    static const uint16_t ids[3] = {0x10, 0x11, 0x12};
    GSsndPlayNow(ids[se]);
#else
    extern void soundStartSE(uint32_t id);
    static const uint32_t ids[3] = {0x23, 0x24, 0x25};
    soundStartSE(ids[se]);
#endif
}

/* host/pad.cpp (port patch 140-host-switch-pad-button-labels); a build without it names the default bindings */
__attribute__((weak)) const char* colo_pad_button_label(const char* game_button)
{
    static const char* const map[][2] = {{"L", "ZL"}, {"R", "ZR"}, {"Z", "R"}, {"START", "+"}};
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(game_button, map[i][0])) return map[i][1];
    return NULL;
}

/* the Settings row "GameCube buttons" (gx_switchbuttons.cpp) */
__attribute__((weak)) int colo_original_buttons(void) { return 0; }

const char* orre_button(const char* game_button)
{
    if (colo_original_buttons()) return game_button;
    static const char* const game[] = {"A", "B", "X", "Y", "Z", "L", "R", "START"};
    for (size_t i = 0; i < sizeof game / sizeof game[0]; i++)
        if (!strcmp(game_button, game[i])) {
            const char* l = colo_pad_button_label(game_button);
            return l && *l ? l : game_button;
        }
    return game_button;
}
#endif
