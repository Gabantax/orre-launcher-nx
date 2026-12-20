/* Port patch 99zi (colo_wbase declared 4 GiB-aligned) on real game code: HSD's JObjForeachAnim (with its D/M/T/P/RObj
 * walkers) and HSD_JObjWalkTree0, built from the port's IR without and with the alignment (tests/opt/wbase.sh), walk the
 * same random trees in a window at a 4 GiB boundary. Each build prints a hash of the callbacks it made; they must match. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#define WBASE 0x100000000ull   /* (colo_wbase, by --defsym) */
#define NODES 40
#define NSIZE 0x100u
extern void foreach_anim(uint32_t obj, uint32_t mask, uint32_t func, uint32_t arg_type, uint32_t arg) __asm__("colo.hsd_aobj.JObjForeachAnim");
extern void walk_tree(uint32_t jobj, uint32_t cb, uint32_t args) __asm__("HSD_JObjWalkTree0");

static uint64_t seed = 0x123456789ABCDEFull, hash = 1469598103934665603ull, calls;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)seed; }
static void mix(uint64_t v) { hash = (hash ^ v) * 1099511628211ull; }
static void cb(uint64_t a, uint64_t b, uint64_t c) { calls++; mix((uint32_t)a); mix((uint32_t)b); mix((uint32_t)c); }
static void* host(uint32_t f) { (void)f; return (void*)cb; }
void* colo_fn(uint32_t f) { return host(f); }

static void be32(uint32_t at, uint32_t v) { v = __builtin_bswap32(v); memcpy((void*)(uintptr_t)(WBASE + at), &v, 4); }

int main(void)
{
    if (mmap((void*)(uintptr_t)WBASE, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED) return 2;
    for (int round = 0; round < 20000; round++) {
        /* every word of node i is null or a later node: any field may be followed, no walk goes round */
        for (uint32_t i = 1; i <= NODES; i++)
            for (uint32_t w = 0; w < NSIZE; w += 4) {
                uint32_t to = i < NODES && rnd() % 100 < 45 ? i + 1 + rnd() % (NODES - i < 6 ? NODES - i : 6) : 0;
                be32(i * NSIZE + w, to * NSIZE);
            }
        for (uint32_t i = 1; i <= NODES; i++) {
            be32(i * NSIZE + 0x14, rnd() & rnd() & 0x7FFF);              /* JObj flags (INSTANCE, PTCL, SPLINE) */
            be32(i * NSIZE + 0x0C, (i > 1 ? i - 1 : NODES) * NSIZE);     /* parent: never null (asserted) */
        }
        foreach_anim(NSIZE, rnd() & 0xFFFF, 0x80001000u, 8 /* AOBJ_ARG_AOT */, 0);
        mix(0xF0F0);
        if (round % 4 == 0) walk_tree(NSIZE, 0x80001000u, rnd() & 1 ? 0x200 : 0);
    }
    printf("%llu calls, %016llx\n", (unsigned long long)calls, (unsigned long long)hash);
    return calls ? 0 : 1;
}
