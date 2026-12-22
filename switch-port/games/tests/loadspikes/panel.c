/* Gate test of port patch 99zzzzzzx-host-switch-orre-gradient-same (tests/loadspikes/run.sh builds it twice, orrepanel.c
 * as patched and as it was). orre_canvas_shaded's background at several sizes, and gradients both ways at fractional
 * places over pixels of every kind (empty, opaque, see-through, the same over runs); every picture to stdout. */
#include "orrepanel.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void colo_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); }
const char* i18n_tr(const char* s) { return s; }
static unsigned rng = 99;
static unsigned rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }

int main(void)
{
    static const int sizes[][2] = {{1280, 720}, {1920, 1080}, {1281, 721}, {2560, 1080}, {640, 360}, {1024, 768}};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        OrreCanvas c = {0};
        if (!orre_canvas_shaded(&c, sizes[i][0], sizes[i][1])) return 1;
        fwrite(c.px, 1, (size_t)c.w * c.h * 4, stdout);
        /* over something: runs of one pixel, noise, see-through ones */
        for (size_t p = 0; p < (size_t)c.w * c.h; p++) {
            const unsigned r = rnd(), kind = (unsigned)(p / 97) % 4;
            unsigned char* d = c.px + p * 4;
            if (kind == 0) { d[0] = 10; d[1] = 20; d[2] = 30; d[3] = 255; }
            else if (kind == 1) { d[0] = (unsigned char)r; d[1] = (unsigned char)(r >> 8); d[2] = (unsigned char)(r >> 16); d[3] = (unsigned char)(r >> 4); }
            else if (kind == 2) { d[0] = d[1] = d[2] = 200; d[3] = 90; }
        }
        OrreScreen s = orre_screen(&c);
        orre_gradient(&s, 100.3f, 50.7f, 300.25f, 80.5f, 0x123456, 0, 225, 0);
        orre_gradient(&s, 900.6f, 200.2f, 120.1f, 333.3f, ORRE_BLACK, 225, 0, 1);
        orre_gradient(&s, -40.5f, 600.5f, 2000.0f, 200.0f, 0xFFFFFF, 30, 255, 1);
        orre_gradient(&s, 10, 10, 0.4f, 0.4f, 0xABCDEF, 255, 255, 0);
        orre_shades(&s);
        fwrite(c.px, 1, (size_t)c.w * c.h * 4, stdout);
        free(c.px);
    }
    return 0;
}
