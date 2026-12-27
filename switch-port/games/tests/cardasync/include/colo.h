/* Stand-in for host/colo.h in the card test (tests/cardasync): guest memory is a buffer of the test's, interrupts
 * (colo_defer) a queue the test delivers, game callbacks (colo_call) recorded. */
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
typedef u32 gptr;
#define CT_MEM_BASE 0x80000000u
#define CT_MEM_SIZE 0x00400000u
extern u8 ct_mem[CT_MEM_SIZE];
static inline void* G(gptr a) { return a ? ct_mem + (a - CT_MEM_BASE) : NULL; }
static inline u32 rd32(gptr a) { u32 v; memcpy(&v, G(a), 4); return __builtin_bswap32(v); }
static inline void wr8(gptr a, u8 v) { *(u8*)G(a) = v; }
static inline void wr16(gptr a, u16 v) { v = __builtin_bswap16(v); memcpy(G(a), &v, 2); }
static inline void wr32(gptr a, u32 v) { v = __builtin_bswap32(v); memcpy(G(a), &v, 4); }
void colo_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void colo_defer(void (*fn)(void*), void* arg);
u32 colo_call(gptr fn, u32 a, u32 b, u32 c, u32 d);
extern int colo_det;
#endif
