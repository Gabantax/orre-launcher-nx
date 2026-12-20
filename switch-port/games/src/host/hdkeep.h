/* What each HD text picture holds (host/hdtext.c, port patch 99zh): the game lays its text out again every frame, mostly
 * the same glyphs at the same places, and each was composed and compared again. A glyph is recorded as long as nothing
 * has been written over it, so one found in the record is in the picture as it would be written now.
 * A write of a w x h cell at x, y (1x texels) puts zeros over x-2 .. x+w+2, y-1 .. y+h+1 and the glyph in the cell.
 * This holds only while host/hdtext.c is the one writer of the live pictures: nothing else calls GXPC_SetTextureOverride,
 * GXPC_SetTexturePlain or GXPC_ClearTextureOverrides (checked 2026-12-20); a port update that did would leave glyphs
 * blank until their text moves (COLO_HD_TEXT_KEEP=0 then).
 * Test: games/tests/opt/hdkeep_test.c. */
#ifndef COLO_HDKEEP_H
#define COLO_HDKEEP_H
#include <stdint.h>
#include <string.h>

#define HD_CELLS 512
typedef struct { uint64_t sig; int x, y, w, h; } HdCell;
typedef struct { int n; HdCell c[HD_CELLS]; } HdKeep;

/* all that a cell's texels are made of */
static inline uint64_t hd_sig(uint64_t h, const uint8_t* p, size_t n)
{
    uint64_t w;
    for (; n >= 8; p += 8, n -= 8) { memcpy(&w, p, 8); h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    w = 0; memcpy(&w, p, n);
    h = (h ^ w ^ ((uint64_t)n << 56)) * 0x9E3779B97F4A7C15ull;
    return h ^ h >> 29;
}

/* does a's whole written area reach into b's cell */
static inline int hd_reaches(const HdCell* a, const HdCell* b)
{
    return a->x - 2 < b->x + b->w && b->x < a->x + a->w + 2 && a->y - 1 < b->y + b->h && b->y < a->y + a->h + 1;
}

/* 1: the picture holds exactly this, nothing to write. 0: write it (and it is recorded) */
static inline int hd_keep(HdKeep* k, int x, int y, int w, int h, uint64_t sig)
{
    const HdCell now = { sig, x, y, w, h };
    for (int i = 0; i < k->n; i++)
        if (k->c[i].x == x && k->c[i].y == y && k->c[i].w == w && k->c[i].h == h && k->c[i].sig == sig) return 1;
    for (int i = 0; i < k->n;)   /* forgotten: what this one's zeros or glyph change */
        if (hd_reaches(&now, &k->c[i]) || hd_reaches(&k->c[i], &now)) k->c[i] = k->c[--k->n];
        else i++;
    if (k->n == HD_CELLS) k->n = 0;
    k->c[k->n++] = now;
    return 0;
}
#endif
