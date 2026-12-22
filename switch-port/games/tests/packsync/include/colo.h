/* Stand-in for host/colo.h in the packs-sync test (tests/packsync): guest memory is a host buffer the test owns
 * (colo_test_mem holds guest 0x80000000 on), so the test runs on the PC with or without __SWITCH__ and under ASan. */
#ifndef COLO_H
#define COLO_H
#ifndef COLO_XD
#define COLO_XD 0
#endif
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef unsigned long long u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef long long s64;
typedef float f32; typedef double f64;
typedef u32 gptr;
#define COLO_GAME_VA
#define COLO_PACKS_FILE_MIB 2047
#define COLO_TEST_MEM_BASE 0x80000000u
#define COLO_TEST_MEM_SIZE 0x02000000u   /* 32 MiB of guest memory, as the port maps for Colosseum */
extern u8* colo_test_mem;
void colo_test_bad_address(gptr a);
static inline void* G(gptr a)
{
    if (!a) return NULL;
    if (a < COLO_TEST_MEM_BASE || a - COLO_TEST_MEM_BASE >= COLO_TEST_MEM_SIZE) colo_test_bad_address(a);
    return colo_test_mem + (a - COLO_TEST_MEM_BASE);
}
static inline u8 rd8(gptr a) { return *(volatile u8*)G(a); }
static inline u16 rd16(gptr a) { u16 v; memcpy(&v, G(a), 2); return __builtin_bswap16(v); }
static inline u32 rd32(gptr a) { u32 v; memcpy(&v, G(a), 4); return __builtin_bswap32(v); }
static inline void wr8(gptr a, u8 v) { *(u8*)G(a) = v; }
static inline void wr16(gptr a, u16 v) { v = __builtin_bswap16(v); memcpy(G(a), &v, 2); }
static inline void wr32(gptr a, u32 v) { v = __builtin_bswap32(v); memcpy(G(a), &v, 4); }
void colo_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
gptr colo_low_alloc(u32 size);
#endif
