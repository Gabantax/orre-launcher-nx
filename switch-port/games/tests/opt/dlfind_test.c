// gx_dlfind.h against the loop it replaces in GXPC_DlSnapRefresh (memchr for 0x40, then the second byte), on AArch64: the
// same calls in the same order, whether a call is then taken (9 bytes on) or not (1 on). The stretch ends at an unmapped
// page, so a read past it faults.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "gx_dlfind.h"

static uint64_t seed = 0x123456789ABCDEFull;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)seed; }

static size_t walk(const uint8_t* p, size_t size, int find, uint64_t takes, size_t* out) {
    size_t n = 0;
    uint64_t s = takes | 1;
    for (const uint8_t* q = p; q + 9 <= p + size;) {
        if (find) q = dlFindCall(q, p + size);
        else q = (const uint8_t*)memchr(q, 0x40, (size_t)(p + size - q) - 8);
        if (!q) break;
        const int call = q[0] == 0x40 && (q[1] & 0xF0) == 0xE0;   // (snapCallAt)
        if (call) { out[n++] = (size_t)(q - p); s ^= s << 13; s ^= s >> 7; s ^= s << 17; }   /* (drawn per call: both walks alike) */
        q += call && (s & 1) ? 9 : 1;   // (taken: its head pending)
    }
    return n;
}

int main() {
    const size_t page = (size_t)sysconf(_SC_PAGESIZE);
    uint8_t* m = (uint8_t*)mmap(0, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m == MAP_FAILED || mprotect(m + page, page, PROT_NONE)) return 2;
    size_t found = 0;
    for (int round = 0; round < 200000; round++) {
        const size_t size = 9 + rnd() % (round % 100 ? 120 : 2000);
        uint8_t* p = m + page - size;
        const int dense = rnd() % 4;
        for (size_t i = 0; i < size; i++) {
            const uint32_t r = rnd();
            p[i] = dense && (r & 0x100) ? ((r & 0x200) ? 0x40 : (uint8_t)(0xE0 | (r & 0x1F))) : (uint8_t)(r >> (dense == 0 ? 0 : 12));
        }
        const uint64_t takes = rnd();
        static size_t a[4096], b[4096];
        const size_t na = walk(p, size, 0, takes, a), nb = walk(p, size, 1, takes, b);
        if (na != nb || memcmp(a, b, na * sizeof *a)) { printf("dlfind: differs, round %d size %zu (%zu vs %zu)\n", round, size, na, nb); return 1; }
        found += na;
    }
    printf("dlfind: ok, 200000 stretches, %zu calls\n", found);
    return 0;
}
