/* Gate test of port patch 99zzzzzzw-host-switch-fairy-picture-runs (tests/loadspikes/run.sh builds it twice, types.c as
 * patched and as it was, for Colosseum and for XD, with the real Inter font, host/hdfont.c). Every name of the Fairy
 * type, big and small, at picture()'s sizes (FAIRY_NOISE: random ink instead of the font, to its edges); each texture (header and texels) goes to stdout for run.sh to compare. */
#include "types.c"
#include <stdarg.h>
#include <sys/mman.h>

void colo_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); }
const char* colo_language_code(void) { return ""; }
static u8* low; static u32 low_used;
gptr colo_low_alloc(u32 size)
{
    if (!low) low = mmap((void*)0x70000000, 0x1000000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (low == MAP_FAILED || low_used + size > 0x1000000) { fprintf(stderr, "fairy: no low memory\n"); exit(1); }
    gptr a = (gptr)(uintptr_t)(low + low_used);
    low_used += (size + 31) & ~31u;
    return a;
}
gptr colo_xd_texture_alloc(u32 size) { return colo_low_alloc(size); }
static u32 tex_size;
gptr GStextureLoad(gptr t) { fwrite(G(t), 1, tex_size, stdout); return t; }
#ifdef FAIRY_NOISE
/* (FAIRY_NOISE: instead of the font, ink anywhere, the picture's edges too, which a name never reaches) */
int colo_hdfont_text(const char* utf8, float height, u8* out, int w, int h, int max_w)
{
    (void)height; (void)max_w;
    u32 r = (u32)strlen(utf8) * 2654435761u + (u32)w;
    for (int i = 0; i < w * h; i++) { r = r * 1103515245u + 12345u; out[i] = (r >> 24) < 40 ? (u8)(r >> 8) : 0; }
    return w;
}
#endif

int main(void)
{
    for (size_t k = 0; k < sizeof NAMES / sizeof NAMES[0]; k++)
        for (int small = 0; small < 2; small++) {
            u16 w, h;
            picture_size(small, &w, &h);
            tex_size = TEX_HEAD + ((w + 3) & ~3u) * ((h + 3) & ~3u) * 4;
#if COLO_XD
            gptr t = small ? make_picture(w, h, 4.0f, NAMES[k].small, 11.0f) : make_picture(w, h, 7.0f, NAMES[k].label, 11.0f);
#else
            gptr t = small ? make_picture(w, h, 4.0f, NAMES[k].small, 10.0f) : make_picture(w, h, 12.0f, NAMES[k].label, 15.0f);
#endif
            if (!t) { fprintf(stderr, "fairy: no picture\n"); return 1; }
            /* (a picture with no ink at all would pass for any change: the name must have been drawn) */
            const u8* p = (const u8*)G(t + TEX_HEAD);
            u32 dark = 0;
            for (u32 i = 0; i + 64 <= tex_size - TEX_HEAD; i += 64) for (int j = 0; j < 16; j++) dark += p[i + 32 + j * 2] < 60;
            if (!dark) { fprintf(stderr, "fairy: %s has no dark texels\n", NAMES[k].label); return 1; }
        }
    return 0;
}
