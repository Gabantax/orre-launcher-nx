/* host/ldfneon.h against rdf32 float by float (host/gx_wrap.cpp's loop), on AArch64: random bit patterns (NaNs keep their
 * payloads), every multiple of 4 up to 16, unaligned sources, nothing written past n. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ldfneon.h"

static uint64_t seed = 0x123456789ABCDEFull;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)seed; }

int main(void)
{
    static uint8_t src[96];
    for (int round = 0; round < 300000; round++) {
        for (int i = 0; i < 96; i++) src[i] = (uint8_t)rnd();
        if (round & 1) for (int i = 0; i < 96; i += 4) memcpy(src + i, "\x7f\x80\x00\x01", 4);   /* signalling NaN */
        const int n = 4 * (1 + rnd() % 4), off = rnd() % 16;
        uint32_t want[20], got[20];
        memset(want, 0xA5, sizeof want); memset(got, 0xA5, sizeof got);
        for (int i = 0; i < n; i++) { uint32_t v; memcpy(&v, src + off + 4 * i, 4); want[i] = __builtin_bswap32(v); }
        colo_ldf4(src + off, (float*)got, n);
        if (memcmp(want, got, sizeof want)) { printf("ldfneon: differs, round %d n %d\n", round, n); return 1; }
    }
    puts("ldfneon: ok, 300000 rounds");
    return 0;
}
