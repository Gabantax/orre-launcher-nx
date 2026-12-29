/* A game's logo, kept (logobake.h). */
#include "logobake.h"
#include "bake.h"
#include "title_logo.h"
#include <stdint.h>
#include <string.h>

#define LOGO_FILE "launcher-art.bin"
#define LOGO_V 3   /* raise it when title_logo.cpp's picture changes. Parts: int32 width and height, then the RGBA */

int logo_load(const char* iso, const char* disc_id, int xd, const char* dir, unsigned char** rgba, int* w, int* h, int* made, char* why, size_t ws)
{
    const uint64_t disc = bake_disc_key(iso);
    BakeSet b;
    int32_t dim[2];
    *made = 0;
    if (bake_read(dir, LOGO_FILE, LOGO_V, disc, &b)) {
        if (b.n == 2 && b.size[0] == sizeof dim) {
            memcpy(dim, b.data[0], sizeof dim);
            if (dim[0] > 0 && dim[1] > 0 && dim[0] <= 2048 && dim[1] <= 2048 && b.size[1] == (size_t)dim[0] * (size_t)dim[1] * 4) {
                *rgba = b.data[1]; *w = dim[0]; *h = dim[1];
                b.n = 1;   /* (the picture is the caller's) */
                bake_free(&b);
                return 1;
            }
        }
        bake_free(&b);
    }
    if (!title_logo_extract(iso, disc_id, xd, rgba, w, h, why, ws)) return 0;
    *made = 1;
    dim[0] = *w; dim[1] = *h;
    b = (BakeSet){{(unsigned char*)dim, *rgba}, {sizeof dim, (size_t)*w * (size_t)*h * 4}, 2};
    bake_write(dir, LOGO_FILE, LOGO_V, disc, &b);
    return 1;
}
