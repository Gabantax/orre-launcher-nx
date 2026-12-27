/* host/mtxneon.h against the game's HSD_MtxScaledAdd, on AArch64: random bit patterns (denormals, infinities, NaNs),
 * dst apart, = a, = b, with and without flush-to-zero. The reference is the game's compiled form: fmul a, scale then
 * fadd product, b (aarch64-none-elf-objdump of game.elf), float by float on byte-swapped words. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mtxneon.h"

static float be(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); v = __builtin_bswap32(v); float f; memcpy(&f, &v, 4); return f; }
static void wbe(uint8_t* p, float f) { uint32_t v; memcpy(&v, &f, 4); v = __builtin_bswap32(v); memcpy(p, &v, 4); }

static void ref(const uint8_t* a, const uint8_t* b, uint8_t* d, float s)
{
    for (int i = 0; i < 12; i++) {
        float x = be(a + 4 * i), y = be(b + 4 * i), m, r;
        __asm__ volatile("fmul %s0, %s1, %s2" : "=w"(m) : "w"(x), "w"(s));
        __asm__ volatile("fadd %s0, %s1, %s2" : "=w"(r) : "w"(m), "w"(y));
        wbe(d + 4 * i, r);
    }
}

static uint64_t seed = 0x123456789ABCDEFull;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)seed; }
static uint32_t word(void)
{
    static const uint32_t edge[] = { 0, 0x80000000, 1, 0x80000001, 0x007FFFFF, 0x00800000, 0x3F800000, 0xBF800000, 0x7F7FFFFF,
                                     0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00000, 0x7FC00123, 0x7F800001, 0xFF812345 };
    switch (rnd() % 4) {
    case 0: return edge[rnd() % 16];
    case 1: return rnd() & 0x807FFFFF;                       /* denormal */
    case 2: return (rnd() & 0x80FFFFFF) | 0x3E000000;        /* about 1 */
    default: return rnd();
    }
}

int main(void)
{
    for (int mode = 0; mode < 2; mode++) {
        uint64_t fpcr = mode ? (1ull << 24) : 0;   /* FZ */
        __asm__ volatile("msr fpcr, %0" : : "r"(fpcr));
        for (int it = 0; it < 1000000; it++) {
            uint8_t m[3][48], n[3][48];
            for (int k = 0; k < 2; k++)
                for (int i = 0; i < 12; i++) { uint32_t v = __builtin_bswap32(word()); memcpy(m[k] + 4 * i, &v, 4); }
            memset(m[2], 0, 48);
            memcpy(n, m, sizeof m);
            float s; uint32_t sv = word(); memcpy(&s, &sv, 4);
            int d = it % 3 == 0 ? 2 : it % 3 == 1 ? 1 : 0;   /* apart, = b (the game's use), = a */
            ref(m[0], m[1], m[d], s);
            colo_mtx_scaled_add(n[0], n[1], n[d], s);
            if (memcmp(m, n, sizeof m)) {
                printf("mtxneon: FAIL mode %d it %d scale %08x dst %d\n", mode, it, sv, d);
                return 1;
            }
        }
    }
    printf("mtxneon: PASS (2000000 matrices, bytes identical, NaN payloads too)\n");
    return 0;
}
