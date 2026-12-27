/* host/hdkeep.h against writing every glyph: the picture must be the same texel for texel after every glyph, whatever is
 * laid out (the game's way: a cursor reset each frame, two pictures in turn, text that changes; and anywhere at all) */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "hdkeep.h"

#define N 128
typedef struct { uint32_t want[N * N], got[N * N]; HdKeep keep; } Pic;
static Pic pic[2];
static long glyphs, skipped;

/* as hdtext.c writes: zeros over the area, the glyph (its texels a function of sig; some of them zero) in the cell */
static void compose(uint32_t* img, int x, int y, int w, int h, uint64_t sig)
{
    for (int yy = y - 1; yy < y + h + 1; yy++)
        for (int xx = x - 2; xx < x + w + 2; xx++) {
            if (xx < 0 || yy < 0 || xx >= N || yy >= N) continue;
            int in = xx >= x && xx < x + w && yy >= y && yy < y + h;
            img[yy * N + xx] = in ? (uint32_t)(sig * 31 + (uint64_t)((yy - y) * 97 + xx - x)) % 5 * (uint32_t)(sig | 1) : 0;
        }
}

static void glyph(Pic* p, int x, int y, int w, int h, uint64_t sig)
{
    glyphs++;
    compose(p->want, x, y, w, h, sig);
    if (hd_keep(&p->keep, x, y, w, h, sig)) skipped++;
    else compose(p->got, x, y, w, h, sig);
    assert(!memcmp(p->want, p->got, sizeof p->want));
}

int main(void)
{
    uint8_t a[64] = { 0 }, b[64] = { 0 };
    for (int n = 1; n <= 64; n++)   /* one changed byte, at any place and length, is another glyph */
        for (int i = 0; i < n; i++) { b[i] = 1; assert(hd_sig(0, a, (size_t)n) != hd_sig(0, b, (size_t)n)); b[i] = 0; }

    srand(1);
    /* text as the game lays it out: cursor from 2,1; advance = the width made even, plus 2; rows; wrap */
    int text[200], len = 60;
    for (int i = 0; i < 200; i++) text[i] = rand() % 40;
    for (int frame = 0; frame < 4000; frame++) {
        if (frame % 7 == 0) text[rand() % 200] = rand() % 40;
        if (frame % 50 == 0) len = 1 + rand() % 199;
        Pic* p = &pic[frame & 1];
        int x = 2, y = 1, rowh = 14;
        for (int i = 0; i < len; i++) {
            int c = text[i], w = 3 + c % 11, h = c & 1 ? 12 : 14;   /* a glyph's size is its own */
            if (x + w + 2 >= N) { x = 2; y += rowh + 2; if (y + rowh >= N) y = 1; }
            glyph(p, x, y, w, h, (uint64_t)c + 100);
            x += ((w + 1) & ~1) + 2;
        }
    }
    long laid = glyphs, hit = skipped;
    /* the same text on screen: after each picture's first frame, nothing is written */
    for (int frame = 0; frame < 20; frame++) {
        long before = skipped;
        int x = 2, y = 1;
        for (int i = 0; i < 40; i++) {
            int w = 3 + i % 9;
            if (x + w + 2 >= N) { x = 2; y += 16; }
            glyph(&pic[frame & 1], x, y, w, 14, (uint64_t)i + 900);
            x += ((w + 1) & ~1) + 2;
        }
        assert(frame < 2 || skipped - before == 40);
    }
    /* anywhere, overlapping, over the edges */
    for (int i = 0; i < 300000; i++)
        glyph(&pic[rand() & 1], rand() % N - 1, rand() % N - 1, 1 + rand() % 12, 1 + rand() % 12, (uint64_t)(rand() % 6));
    /* a few places, the same again and again (skips between other writes) */
    for (int i = 0; i < 300000; i++) {
        int k = rand() % 12;
        glyph(&pic[0], k * 9 % 40, k * 7 % 30, 6 + k % 4, 8, (uint64_t)(k + (rand() % 40 == 0)));
    }
    /* more cells than the record holds */
    for (int i = 0; i < 3 * HD_CELLS; i++) {
        static uint32_t dummy[1];
        (void)dummy;
        hd_keep(&pic[1].keep, i % 40 * 20, i / 40 * 20, 8, 8, 1);
        assert(pic[1].keep.n >= 1 && pic[1].keep.n <= HD_CELLS);
    }
    printf("hdkeep: PASS (%ld glyphs, %ld skipped; laid-out text: %.0f %% skipped)\n", glyphs, skipped, 100.0 * hit / laid);
    return 0;
}
