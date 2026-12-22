/* Gate test of port patch 99zzzzzp-host-switch-mega-effect-prefetch (run.sh builds it twice: with the patch and with it
 * taken back out). Stand-ins for the game's memory: a low region handed out the way host/os.c's colo_low_alloc does,
 * big-endian reads and writes, colo_log to stdout. One case a run (g6m_fx's state is static): the prefetch is started as
 * host/dvd.c starts it (MEGA_PATCHED: the build with the patch), then g6m_fx is asked twice. Prints what it returned, every log line, how
 * far the low region was handed out and a hash of all of it: the two builds must print the same. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32; typedef float f32; typedef u32 gptr;
#define ARENA (64u << 20)
static u8* arena;
#define G(a) ((void*)(arena + (u32)(a)))
static u32 rd32(gptr a) { const u8* p = G(a); return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void wr32(gptr a, u32 v) { u8* p = G(a); p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static gptr low_next = 0x10000, xd_next = 0x2000000;
gptr colo_low_alloc(u32 size)
{
    size = (size + 0xFFFF) & ~0xFFFFu;
    gptr a = low_next; low_next += size + 0x10000;
    if (low_next > 0x2000000) { fprintf(stderr, "megaprefetch: low region full\n"); abort(); }
    return a;
}
gptr colo_xd_texture_alloc(u32 size)
{
    if (getenv("MEGA_XD_NO_ROOM")) return 0;
    gptr a = xd_next; xd_next += (size + 31) & ~31u;
    if (xd_next > ARENA) abort();
    return a;
}
static void colo_log(const char* fmt, ...) { va_list v; va_start(v, fmt); vprintf(fmt, v); va_end(v); }
#include <pthread.h>
/* fopen on the game thread (main) counted: a good file must come by the prefetch thread alone */
static pthread_t main_thread;
static int main_opens;
static FILE* harness_fopen(const char* path, const char* mode) { if (pthread_equal(pthread_self(), main_thread)) main_opens++; return fopen(path, mode); }
#define fopen harness_fopen
#include "chunk.inc"   /* host/gen6_mega.inc's Mega Evolution effect file part (run.sh cuts it out) */
int main(void)
{
    main_thread = pthread_self();
    arena = calloc(1, ARENA);
    if (!arena) return 1;
#ifdef MEGA_PATCHED
    colo_switch_mega_prefetch();
    if (getenv("MEGA_GONE")) unlink(getenv("COLO_MEGA_EFFECT"));   /* (the thread has it open or read it already, or never will) */
#endif
    gptr a = g6m_fx(), b = g6m_fx();
#ifdef MEGA_PATCHED
    fprintf(stderr, "prefetched %ld bytes, %d opens on the game thread\n", g6m_pre_size, main_opens);   /* (run.sh: the good files came by the thread) */
#endif
    uint64_t h = 1469598103934665603ull;
    for (u32 i = 0; i < ARENA; i++) h = (h ^ arena[i]) * 1099511628211ull;
    printf("file %s, again %s, low region to %x, XD textures to %x, memory %016llx\n", a ? "there" : "none", a == b ? "same" : "OTHER",
           low_next, xd_next, (unsigned long long)h);
    free(arena);
    return 0;
}
