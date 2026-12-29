/* export.sh: a generations file read as the console reads it, its image written to a file */
#include "colo.h"
#include "packsd.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
void colo_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); }
void port_boost(int on) { (void)on; }
int colo_disc_swap(int e, const u8* h, u32 n) { (void)e; (void)h; (void)n; abort(); }
/* (the models' part of packsd.c: not this test's) */
int colo_fst_entry(int e, u32* o, u32* l, int* d) { (void)e; (void)o; (void)l; (void)d; abort(); }
int colo_disc_rebuild(int e, const u8* h, u32 hn, u32 from, const u8* t, u32 tn) { (void)e; (void)h; (void)hn; (void)from; (void)t; (void)tn; abort(); }
gptr heroBiosGetPokemonPtr(gptr h, u16 i) { (void)h; (void)i; abort(); }
u16 pokemonBiosGetPokemonDataId(gptr p) { (void)p; abort(); }
void colo_pokemon_packs_prefetch_species(u32 s) { (void)s; abort(); }
gptr savedataGetStatus(u32 i, u32 t) { (void)i; (void)t; abort(); }

int main(int argc, char** argv)   /* <generations file> <out> */
{
    if (argc != 3) return 2;
    FILE* f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END);
    const long long n = ftell(f);
    rewind(f);
    u32 m = 0;
    u8* d = colo_packsd_read(argv[1], f, n, &m);
    FILE* o = d ? fopen(argv[2], "wb") : NULL;
    if (!o) { fprintf(stderr, "export: not read\n"); return 1; }
    fwrite(d, 1, m, o);
    fclose(o);
    free(d);
    return 0;
}
