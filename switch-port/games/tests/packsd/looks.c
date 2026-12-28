/* looks.sh: host/packsd.c's image of a generations file with the looks files over it (COLO_POKEMON_LOOKS), written out
 * whole: each model's stub replaced by the model it names, as host/pokemonpacks.c gets it when the game opens it. */
#include "colo.h"
#include "packsd.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void colo_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); }
void port_boost(int on) { (void)on; }
int colo_disc_swap(int e, const u8* h, u32 n) { (void)e; (void)h; (void)n; abort(); }
int colo_fst_entry(int e, u32* o, u32* l, int* d) { (void)e; (void)o; (void)l; (void)d; abort(); }
int colo_disc_rebuild(int e, const u8* h, u32 hn, u32 from, const u8* t, u32 tn) { (void)e; (void)h; (void)hn; (void)from; (void)t; (void)tn; abort(); }
gptr heroBiosGetPokemonPtr(gptr h, u16 i) { (void)h; (void)i; abort(); }
u16 pokemonBiosGetPokemonDataId(gptr p) { (void)p; abort(); }
void colo_pokemon_packs_prefetch_species(u32 s) { (void)s; abort(); }
gptr savedataGetStatus(u32 i, u32 t) { (void)i; (void)t; abort(); }

static u32 be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u32 al(u32 v) { return (v + 3) & ~3u; }
static void w32(FILE* f, u32 v) { u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v }; fwrite(b, 1, 4, f); }

int main(int argc, char** argv)   /* <packs file> <out>; COLO_POKEMON_LOOKS */
{
    if (argc != 3) return 2;
    FILE* f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END);
    const long long n = ftell(f);
    rewind(f);
    u32 m = 0, models = 0;
    u8* d = colo_packsd_read(argv[1], f, n, &m);
    if (!d) { fprintf(stderr, "looks: not read\n"); return 1; }
    FILE* o = fopen(argv[2], "wb");
    fwrite(d, 1, 16, o);
    u32 at = 16;
    for (u32 c = 0; c < be32(d + 8); c++) {
        const u32 size = be32(d + at + 4), end = at + 8 + size;
        const int k = !memcmp(d + at, "SPEC", 4) ? 6 : !memcmp(d + at, "FORM", 4) || !memcmp(d + at, "LOOK", 4) ? 2 : 0;
        const long head = ftell(o);
        fwrite(d + at, 1, 8, o);
        if (!k) fwrite(d + at + 8, 1, al(size), o);
        else {
            u32 p = at + 12;
            fwrite(d + at + 8, 1, 4, o);
            for (u32 i = 0; i < be32(d + at + 8); i++) {
                const u32 h = k == 6 ? al(8 + 0x11C + (d[p + 4] << 8 | d[p + 5]) * 2u) : 4;
                fwrite(d + p, 1, h, o); p += h;
                for (int b = 0; b < k; b++) {
                    const u32 bn = be32(d + p);
                    u32 got = bn;
                    u8* model = NULL;
                    if (colo_packsd_is_stub(d + p + 4, bn)) {
                        model = colo_packsd_fetch(d + p + 4, bn, &got);
                        if (!model || memcmp(model, colo_packsd_head(d + p + 4, bn), 16)) { fprintf(stderr, "looks: a model can't be read, or isn't the one its stub names\n"); return 1; }
                        models++;
                    }
                    w32(o, got);
                    fwrite(model ? model : d + p + 4, 1, got, o);
                    for (u32 z = got; z < al(got); z++) fputc(0, o);
                    free(model);
                    p += 4 + al(bn);
                }
            }
            if (p != end) { fprintf(stderr, "looks: a chunk isn't its entries' size\n"); return 1; }
            const long now = ftell(o);
            fseek(o, head + 4, SEEK_SET); w32(o, (u32)(now - head - 8)); fseek(o, now, SEEK_SET);
        }
        at = al(end);
    }
    fclose(o);
    if (at != m) { fprintf(stderr, "looks: %u bytes after the last chunk\n", m - at); return 1; }
    fprintf(stderr, "looks: %u models read back, %.1f MiB in memory\n", models, m / 1048576.0);
    free(d);
    return 0;
}
