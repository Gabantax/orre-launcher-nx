/* Force-included before the game's psdisp.c (tests/particlebulk/run.sh): the write-gather pipe and the GX calls the
 * particle writers sit between, as a log. GXVert.h's guard is taken first, so its 0xCC008000 stores become
 * pb_pipe() calls, one per store as on the console (the port makes each a host call). */
#ifndef PB_MOCK_GX_H
#define PB_MOCK_GX_H
#define DOLPHIN_GX_GXVERT_H 1
/* dolphin/types.h with the console's 32-bit long (the game reads a texture form's count as a u32) */
#define DOLPHIN_TYPES_H 1
typedef signed char s8;
typedef signed short s16;
typedef signed int s32;
typedef signed long long s64;
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef float f32;
typedef double f64;
typedef int BOOL;
#define TRUE 1
#define FALSE 0
#define NULL ((void*)0)
typedef s64 OSTime;
typedef s32 OSHeapHandle;

void pb_pipe(const void* bytes, unsigned n); /* one pipe call of n bytes, in the pipe's order */
void pb_call(const char* name, int a, int b, int c);

static inline void pb_be32(u32 v) { u8 b[4] = {(u8) (v >> 24), (u8) (v >> 16), (u8) (v >> 8), (u8) v}; pb_pipe(b, 4); }
static inline void pb_f32(f32 f) { union { f32 f; u32 u; } c; c.f = f; pb_be32(c.u); }
static inline void pb_u8(u8 v) { pb_pipe(&v, 1); }

/* GXVert.h's writers, store for store (const parameters as there) */
static inline void GXPosition3f32(const f32 x, const f32 y, const f32 z) { pb_f32(x); pb_f32(y); pb_f32(z); }
static inline void GXColor4u8(const u8 r, const u8 g, const u8 b, const u8 a) { pb_u8(r); pb_u8(g); pb_u8(b); pb_u8(a); }
static inline void GXTexCoord1x8(const u8 x) { pb_u8(x); }
static inline void GXTexCoord2f32(const f32 s, const f32 t) { pb_f32(s); pb_f32(t); }
static inline void GXEnd(void) {}
#endif
