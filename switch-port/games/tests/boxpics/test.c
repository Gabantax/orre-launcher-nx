/* host/boxpics.h: an archive's LZSS entries as the game's decoder unpacks them; broken archives find nothing. */
#include "../../src/host/boxpics.h"
#include <stdio.h>
#include <stdlib.h>
static void put(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void check(int ok, const char* what) { if (!ok) { printf("FAIL: %s\n", what); exit(1); } }

/* the reference: Okumura's with a window of its own, as host/xd/pokespot.c's lzss_read */
static int ref(const uint8_t* p, uint32_t stored, uint8_t* out, uint32_t want)
{
    uint8_t ring[4096] = {0};
    uint32_t i = 16, o = 0, r = 0xFEE, flags = 0;
    while (i < stored && o < want) {
        if (!((flags >>= 1) & 0x100)) { flags = p[i++] | 0xFF00u; if (i >= stored) break; }
        if (flags & 1) { uint8_t c = p[i++]; out[o++] = c; ring[r] = c; r = (r + 1) & 0xFFF; }
        else {
            if (i + 1 >= stored) break;
            uint32_t a = p[i], b = p[i + 1], off = a | (b & 0xF0) << 4, len = (b & 0xF) + 3;
            i += 2;
            for (uint32_t k = 0; k < len && o < want; k++) { uint8_t c = ring[(off + k) & 0xFFF]; out[o++] = c; ring[r] = c; r = (r + 1) & 0xFFF; }
        }
    }
    return o == want;
}

static uint32_t seed = 1;
static uint32_t rnd(void) { return seed = seed * 1103515245u + 12345u, seed >> 8; }

/* every entry of an archive: found, and the same bytes as the reference's */
static uint32_t compare(const uint8_t* f, uint32_t n)
{
    const uint32_t list = bp_list(f, n), count = bp_be32(f + 0xC);
    uint32_t done = 0;
    check(list != 0, "the archive's list");
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t* p; uint32_t st;
        const uint32_t size = bp_find(f, n, bp_be32(f + bp_be32(f + list + i * 4)), &p, &st);
        check(size != 0, "an entry is found");
        uint8_t *a = malloc(size), *b = malloc(size);   /* (exact sizes: ASan sees a byte too many) */
        const int ra = bp_unpack(p, st, a, size), rb = ref(p, st, b, size);
        check(ra && rb, "an entry unpacks");
        check(!memcmp(a, b, size), "the same bytes as the reference");
        free(a); free(b); done++;
    }
    return done;
}

int main(int argc, char** argv)
{
    /* random streams: every kind of back reference, also before the start and over itself */
    for (int t = 0; t < 3000; t++) {
        const uint32_t want = 1 + rnd() % 6000, cap = 16 + 2 * want + 64;
        uint8_t* s = malloc(cap); for (uint32_t i = 0; i < cap; i++) s[i] = (uint8_t)rnd();
        uint8_t *a = calloc(want, 1), *b = calloc(want, 1);
        check(bp_unpack(s, cap, a, want) == ref(s, cap, b, want) && !memcmp(a, b, want), "a random stream as the reference");
        bp_unpack(s, 16 + rnd() % 40, a, want);   /* cut short: no read past its end (ASan) */
        free(s); free(a); free(b);
    }
    /* a small archive, and the same with each field broken */
    uint8_t f[0x200] = "FSYS";
    put(f + 0xC, 2); put(f + 0x18, 0x40); put(f + 0x40, 0x60); put(f + 0x60, 0x80); put(f + 0x64, 0xB0);
    for (int k = 0; k < 2; k++) {
        uint8_t* r = f + (k ? 0xB0 : 0x80);
        put(r, 100 + k); put(r + 4, k ? 0x180 : 0x140); put(r + 8, 5); put(r + 0xC, k ? 0 : 0x80000000u); put(r + 0x14, 22);
        uint8_t* d = f + (k ? 0x180 : 0x140);
        memcpy(d, "LZSS", 4); put(d + 4, 5); put(d + 8, 22); d[16] = 0xFF; memcpy(d + 17, "hello", 5);
    }
    const uint8_t* p; uint32_t st; uint8_t out[5];
    check(bp_find(f, sizeof f, 100, &p, &st) == 5 && bp_unpack(p, st, out, 5) && !memcmp(out, "hello", 5), "the small archive's entry");
    check(!bp_find(f, sizeof f, 101, &p, &st), "an entry that isn't LZSS is left");
    check(!bp_find(f, sizeof f, 7, &p, &st), "an id it doesn't have");
    static const uint32_t bad[] = {0, 1, 0x7F, 0x1FD, 0x200, 0xFFFFFFFF, 0x80000000u, 0x7FFFFFFF};
    static const uint32_t at[] = {0xC, 0x18, 0x40, 0x60, 0x64, 0x84, 0x88, 0x94, 0x144};
    for (unsigned i = 0; i < sizeof at / 4; i++) for (unsigned k = 0; k < sizeof bad / 4; k++) {
        uint8_t* g = malloc(sizeof f); memcpy(g, f, sizeof f); put(g + at[i], bad[k]);
        const uint32_t size = bp_find(g, sizeof f, 100, &p, &st);
        if (size) { uint8_t* o = malloc(size); bp_unpack(p, st, o, size); free(o); }
        free(g);
    }
    uint32_t done = 0;
    for (int i = 1; i < argc; i++) {
        FILE* h = fopen(argv[i], "rb"); fseek(h, 0, SEEK_END); const uint32_t n = (uint32_t)ftell(h); rewind(h);
        uint8_t* d = malloc(n); check(fread(d, 1, n, h) == n, "the archive reads"); fclose(h);
        done += compare(d, n); free(d);
    }
    printf("PASS: streams and broken archives; %u pictures of the disc's archives\n", done);
    return 0;
}
