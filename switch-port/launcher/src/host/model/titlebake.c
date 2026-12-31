/* What the title keeps of the disc and of the generations file (titlebake.h): the part of mapbg.c without a screen. */
#include "titlebake.h"
#include "colo.h"
#include "dexdisc.h"
#include "dexhsd.h"
#include "titlemodels.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define POKEDEX_FILE "pokedex.bin"   /* species to National numbers, and each one's height */
#define POKEDEX_V 1

/* each Pokémon's height in metres from the Pokédex text (dexdisc_text: its sixth field, feet and inches, or metres) */
static void heights_of(const char* text, float* tall, int n)
{
    for (const char* l = text; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        if (strncmp(l, "P\t", 2)) continue;
        const int national = atoi(l + 2);
        if (national <= 0 || national >= n) continue;
        const char* f = l;
        for (int i = 0; i < 5 && f; i++) { f = strchr(f, '\t'); if (f) f++; }
        if (!f) continue;
        int ft = 0, in = 0;
        tall[national] = sscanf(f, "%d'%d", &ft, &in) == 2 ? (ft * 12 + in) * 0.0254f : (float)atof(f);
    }
}
/* The Pokédex's index (species number to National number, National number to height): from the cache, else from the
 * opened disc (*dx opened when it isn't, kept for the caller) and then kept. Parts: int32[DEX_IDS], float[DEX_IDS]. */
int mapbg_pokedex_index(const char* iso, const char* dir, uint64_t disc, DexDisc** dx, BakeSet* out, char* why, size_t ws)
{
    if (bake_read(dir, POKEDEX_FILE, POKEDEX_V, disc, out) && out->n == 2 && out->size[0] == DEX_IDS * 4 && out->size[1] == DEX_IDS * 4) return 1;
    bake_free(out);
    if (!*dx && !(*dx = dexdisc_open(iso, why, ws))) return 0;
    int32_t* nat = calloc(DEX_IDS, 4);
    float* tall = calloc(DEX_IDS, 4);
    char* text = dexdisc_text(*dx);
    if (!nat || !tall) { free(nat); free(tall); free(text); snprintf(why, ws, "out of memory"); return 0; }
    for (int i = 1; i < DEX_IDS; i++) nat[i] = dexdisc_national(*dx, i);
    heights_of(text, tall, DEX_IDS);
    free(text);
    out->data[0] = (unsigned char*)nat; out->size[0] = DEX_IDS * 4;
    out->data[1] = (unsigned char*)tall; out->size[1] = DEX_IDS * 4;
    out->n = 2;
    bake_write(dir, POKEDEX_FILE, POKEDEX_V, disc, out);
    return 1;
}
/* A Pokémon's model (dexdisc_model's payload), from cache/pokemon/<national>.bin, else made (*dx opened when it isn't)
 * and kept there. NULL with why. */
unsigned char* mapbg_pokemon_model(const char* iso, const char* dir, uint64_t disc, DexDisc** dx, int national, size_t* size, char* why, size_t ws)
{
    char name[40];
    snprintf(name, sizeof name, "pokemon/%d.bin", national);
    BakeSet b;
    if (bake_read(dir, name, POKEMON_V, disc, &b) && b.n == 1) { *size = b.size[0]; return b.data[0]; }
    bake_free(&b);
    if (!*dx && !(*dx = dexdisc_open(iso, why, ws))) return NULL;
    unsigned char* p = dexdisc_model(*dx, national, size, why, ws);
    if (p) {
        b.data[0] = p; b.size[0] = *size; b.n = 1;
        bake_write(dir, name, POKEMON_V, disc, &b);
    }
    return p;
}
/* what the background keeps of the disc, into dir's cache (launcher/export on a PC): the title's own cast (titlemodels.c), the Pokédex's index and every Pokémon's model of 1 to `last`. What is there already for this
 * disc is kept. Returns how many files are now there for it; why: the first that failed. */
int mapbg_export(int xd, const char* iso, const char* dir, int last, char* why, size_t ws)
{
    xd = xd != 0;
    why[0] = 0;
    const uint64_t disc = bake_disc_key(iso);
    if (!disc) { snprintf(why, ws, "can't read %s", iso); return 0; }
    int files = 0;
    BakeSet set;
    TitleSet ts;
    char w[160];
    if (titlemodels_load(xd, iso, dir, &ts, NULL, w, sizeof w)) files++;
    else if (!why[0]) snprintf(why, ws, "the title's models: %s", w);
    titlemodels_free(&ts);
    DexDisc* dx = NULL;
    if (mapbg_pokedex_index(iso, dir, disc, &dx, &set, w, sizeof w)) files++;
    else if (!why[0]) snprintf(why, ws, "the Pokédex: %s", w);
    bake_free(&set);
    for (int n = 1; n <= last; n++) {
        size_t size = 0;
        unsigned char* p = mapbg_pokemon_model(iso, dir, disc, &dx, n, &size, w, sizeof w);
        if (p) files++;
        else colo_log("export: #%d: %s\n", n, w);
        free(p);
    }
    if (dx) dexdisc_close(dx);
    return files;
}

/* ---- the generations file's index */
#define PACKS_INDEX_FILE "packs-index.bin"
#define LOOKS_INDEX_FILE "looks-index.bin"   /* (own-3ds.bin's or own-pbr.bin's: beside the other, or each cast would make both again) */
#define PACKS_INDEX_V 2   /* (2: told apart by its first and last bytes, not its time: a PC's index is taken on the console) */
enum { PACKS_PROBE = 64 << 10 };
static uint64_t packs_key(const char* path)
{
    struct stat st;
    const char* name = strrchr(path, '/');
    name = name ? name + 1 : path;
    if (stat(path, &st)) return 0;
    const long long size = (long long)st.st_size;
    uint64_t key = bake_fnv(bake_fnv(BAKE_FNV, name, strlen(name)), &size, sizeof size);
    const size_t n = size < PACKS_PROBE ? (size_t)size : PACKS_PROBE;
    unsigned char* b = malloc(PACKS_PROBE);
    FILE* f = b ? fopen(path, "rb") : NULL;
    int ok = f != NULL;
    for (int end = 0; ok && end < 2; end++) {
        ok = fseeko(f, end ? (off_t)(size - (long long)n) : 0, SEEK_SET) == 0 && fread(b, 1, n, f) == n;
        if (ok) key = bake_fnv(key, b, n);
    }
    if (f) fclose(f);
    free(b);
    return !ok ? 0 : key ? key : 1;
}
int mapbg_packs_index(const char* path, const char* dir, const volatile int* quit, DexPackSpec** s, int* n, int* reads, int* kept, char* why, size_t ws)
{
    const uint64_t key = packs_key(path);
    const char* slash = strrchr(path, '/');
    const char* file = strncmp(slash ? slash + 1 : path, "own-", 4) ? PACKS_INDEX_FILE : LOOKS_INDEX_FILE;
    BakeSet b;
    *reads = 0; *kept = 1;
    if (bake_read(dir, file, PACKS_INDEX_V, key, &b) && b.n == 1 && b.size[0] % sizeof **s == 0) {
        *s = (DexPackSpec*)b.data[0]; *n = (int)(b.size[0] / sizeof **s);
        return 1;
    }
    bake_free(&b);
    if (!dexpacks_species(path, quit, s, n, reads, why, ws)) return 0;
    b.data[0] = (unsigned char*)*s; b.size[0] = (size_t)*n * sizeof **s; b.n = 1;
    *kept = bake_write(dir, file, PACKS_INDEX_V, key, &b);
    return 1;
}
int mapbg_packs_pick(const char* folder, char* best, size_t bs)
{
    char f[600];
    long long most = 0;
    best[0] = 0;
    DIR* d = folder[0] ? opendir(folder) : NULL;
    for (struct dirent* e; d && (e = readdir(d));) {
        const size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".bin") || (strncmp(e->d_name, "rules", 5) && strncmp(e->d_name, "pokemon", 7))) continue;
        snprintf(f, sizeof f, "%s/%s", folder, e->d_name);
        struct stat st;
        if (stat(f, &st) || st.st_size < most || (st.st_size == most && best[0] && strcmp(f, best) > 0)) continue;
        most = st.st_size;
        snprintf(best, bs, "%s", f);
    }
    if (d) closedir(d);
    return best[0] != 0;
}
