/* Gate test of host/packsd.c and port patches 197 (disc overlay swap) and patch 198 (pack models on the
 * SD card): host/dvd.c, host/pokemonpacks.c (or host/xd/packs.c), host/packlooks.c and host/packanims.c as the Switch
 * builds them, run on the PC against the real disc and generations file. The disc is opened (which reads the file and
 * adds the models' files, colo_pokemon_packs_init), then every pkx_pack_N.fsys is opened as DVDFastOpen opens it (the
 * packs' open hook) and read through the disc's overlays; each archive's header and its model's bytes (unpacked) are
 * printed with a hash. run.sh compares the lines with the build from before the patches, which made every archive at
 * the start. PACKSD_TEST_CYCLE=1 opens them all again (each let go and made again into its place under a small cache)
 * while a second thread reads the files all the while, as the DVD thread can (ASan: no read of freed bytes). */
#include "colo.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

u8* colo_test_mem;
void colo_test_bad_address(gptr a) { fprintf(stderr, "packsd: address %08x outside the test's memory\n", a); abort(); }
static int quiet = 1;
void colo_log(const char* fmt, ...)
{
    if (quiet && !strstr(fmt, "read in") && !strstr(fmt, "let go") && !strstr(fmt, "index")) return;
    va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
}
static u32 low_next = 0x81000000u;
gptr colo_low_alloc(u32 size) { gptr a = low_next; low_next += (size + 31) & ~31u; return a; }

/* the start's other readers of the file: not this test's */
#define NOP(name) void name(const u8* d, u32 n) { (void)d; (void)n; }
NOP(colo_mechanics_load) NOP(colo_types_load) NOP(colo_species_load) NOP(colo_species_exp_load) NOP(colo_form_rows_load)
NOP(colo_eggs_load) NOP(colo_more_load) NOP(colo_evolutions_load) NOP(colo_pack_cries_load) NOP(colo_xd_cries_load)
void colo_xd_cries_init(void) {}
void colo_pokespot_init(void) {}
u8* colo_xd_own_model(u32 species, u32* n) { (void)species; (void)n; return NULL; }
u32 colo_xd_species(u32 s) { return s; }
u32 colo_xd_move(u32 m) { return m; }
void colo_xd_evolution(u8* e) { (void)e; }
const char* colo_language_code(void) { return ""; }
void colo_hd_models_open(int entry) { (void)entry; }
void colo_preload_progress(const char* t, const char* n, unsigned long long d, unsigned long long a) { (void)t; (void)n; (void)d; (void)a; }
void colo_preload_done(void) {}
void colo_switch_mega_prefetch(void) {}
void port_boost(int on) { (void)on; }

static u32 be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u64 fnv(const u8* p, u32 n) { u64 h = 1469598103934665603ull; for (u32 i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; } return h; }
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static long status_kb(const char* key)
{
    FILE* f = fopen("/proc/self/status", "r");
    char l[256]; long v = -1;
    while (f && fgets(l, sizeof l, f)) if (!strncmp(l, key, strlen(key))) v = atol(l + strlen(key));
    if (f) fclose(f);
    return v;
}
/* the game's LZSS (host/hdmodels.c lzss_read) */
static u8* unlzss(const u8* p, u32 stored, u32* out_n)
{
    enum { RING = 4096, RING_START = 0xFEE, MATCH_MIN = 3 };
    if (stored < 16 || memcmp(p, "LZSS", 4)) return NULL;
    u32 want = be32(p + 4), i = 16, o = 0, r = RING_START, flags = 0;
    u8 ring[RING]; memset(ring, 0, sizeof ring);
    u8* out = malloc(want ? want : 1);
    while (out && i < stored && o < want) {
        if (!((flags >>= 1) & 0x100)) { flags = p[i++] | 0xFF00u; if (i >= stored) break; }
        if (flags & 1) { u8 c = p[i++]; out[o++] = c; ring[r] = c; r = (r + 1) & (RING - 1); }
        else {
            if (i + 1 >= stored) break;
            u32 a = p[i], b = p[i + 1], off = a | (b & 0xF0) << 4, len = (b & 0xF) + MATCH_MIN;
            i += 2;
            for (u32 k = 0; k < len && o < want; k++) { u8 c = ring[(off + k) & (RING - 1)]; out[o++] = c; ring[r] = c; r = (r + 1) & (RING - 1); }
        }
    }
    if (out && o != want) { free(out); return NULL; }
    *out_n = want;
    return out;
}

/* one model file as the game reads it after DVDFastOpen: its line, or 0 if it isn't there */
extern void colo_pokemon_packs_open(int entry);
static int show(u32 k, FILE* out, double* make_ms)
{
    char name[40];
    snprintf(name, sizeof name, "/pkx_pack_%u.fsys", k);
    u32 off, n;
    int e = colo_fst_find(name, &off, &n);
    if (e < 0) return 0;
    double t0 = ms();
    colo_pokemon_packs_open(e);
    if (make_ms) *make_ms = ms() - t0;
    int dir;
    colo_fst_entry(e, &off, &n, &dir);
    u8* f = malloc(n ? n : 1);
    if (!f || colo_disc_read(f, off, n) != (s64)n) { fprintf(out, "%u unreadable\n", k); free(f); return 1; }
    if (n < 0xC0 || memcmp(f, "FSYS", 4)) { fprintf(out, "%u not an archive (%u bytes)\n", k, n); free(f); return 1; }
    const u8* r = f + 0x80;
    u32 at = be32(r + 4), size = be32(r + 8), packed = be32(r + 0xC) & 0x80000000u, stored = be32(r + 0x14);
    u32 got = 0;
    u8* m = NULL;
    if (packed) m = at <= n && stored <= n - at ? unlzss(f + at, stored, &got) : NULL;
    else if (at <= n && size <= n - at) { m = malloc(size ? size : 1); memcpy(m, f + at, size); got = size; }
    fprintf(out, "%u handle %x id %08x type %x size %u model %016llx\n", k, be32(f + 8), be32(r), be32(r + 0x20), size,
            m && got == size ? (unsigned long long)fnv(m, got) : 0ull);
    free(m); free(f);
    return 1;
}

static volatile int reading = 1;
static u32 nfiles;
static void* reader(void* arg)
{
    (void)arg;
    u8* buf = malloc(8 << 20);
    u64 reads = 0;
    while (reading) for (u32 k = 0; k < nfiles && reading; k++) {
        char name[40];
        snprintf(name, sizeof name, "/pkx_pack_%u.fsys", k);
        u32 off, n;
        if (colo_fst_find(name, &off, &n) < 0 || n > (8u << 20)) continue;
        colo_disc_read(buf, off, n);
        reads++;
    }
    free(buf);
    fprintf(stderr, "packsd: the reader thread read %llu files\n", (unsigned long long)reads);
    return NULL;
}

int main(int argc, char** argv)
{
    if (argc < 4) { fprintf(stderr, "usage: harness <disc> <generations file> <out.txt>\n"); return 2; }
    quiet = !getenv("PACKSD_TEST_LOG");
    colo_test_mem = calloc(1, COLO_TEST_MEM_SIZE);
    setenv("COLO_POKEMON_PACKS", argv[2], 1);
    const long rss0 = status_kb("VmRSS:");
    double t0 = ms();
    if (!colo_disc_open(argv[1])) { fprintf(stderr, "packsd: %s can't be opened\n", argv[1]); return 1; }
    double t1 = ms();
    const long rss1 = status_kb("VmRSS:");
    FILE* out = fopen(argv[3], "w");
    double worst = 0, sum = 0;
    u32 k = 0;
    for (;; k++) { double m = 0; if (!show(k, out, &m)) break; sum += m; if (m > worst) worst = m; }
    nfiles = k;
    const long rss2 = status_kb("VmRSS:");
    fprintf(stderr, "packsd: start %.0f ms, memory %ld MiB after it (%ld MiB more), %u models' files; opening each the first time %.2f ms on average, %.2f ms the longest; "
            "after all were opened %ld MiB, peak %ld MiB\n", t1 - t0, rss1 >> 10, (rss1 - rss0) >> 10, k, k ? sum / k : 0, worst, rss2 >> 10, status_kb("VmHWM:") >> 10);
    if (getenv("PACKSD_TEST_CYCLE")) {   /* (each let go and made again, the files read beside it) */
        pthread_t th;
        pthread_create(&th, NULL, reader, NULL);
        fclose(out);
        out = fopen(argv[3], "w");
        for (u32 i = 0; i < k; i++) show(k - 1 - i, out, NULL);   /* (backwards: the cache lets the first ones go) */
        reading = 0;
        pthread_join(th, NULL);
    }
    fclose(out);
    return 0;
}
