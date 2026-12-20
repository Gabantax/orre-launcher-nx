/* HSD_MtxScaledAdd (skinning: dst = b + scale * a, 3x4 matrices of big-endian floats) a row at a time with NEON, for
 * host/mtx.c (port patch 99zg). The products and sums are the game's own, operand for operand, unfused. Test: games/tests/opt/mtxneon_test.c. */
#ifndef COLO_MTXNEON_H
#define COLO_MTXNEON_H
#include <arm_neon.h>
#include <stdint.h>

static inline float32x4_t colo_ldrow(const uint8_t* p) { return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }
static inline void colo_strow(uint8_t* p, float32x4_t v) { vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v))); }

/* dst may be a or b (the game adds into b); it may not overlap them in part */
static inline void colo_mtx_scaled_add(const uint8_t* a, const uint8_t* b, uint8_t* dst, float scale)
{
    float32x4_t r[3];
    for (int i = 0; i < 3; i++)   /* (in asm: a compiler may swap the operands, which decides whose NaN comes out) */
        __asm__("fmul %0.4s, %1.4s, %2.s[0]\n\tfadd %0.4s, %0.4s, %3.4s"
                : "=&w"(r[i]) : "w"(colo_ldrow(a + 16 * i)), "w"(scale), "w"(colo_ldrow(b + 16 * i)));
    for (int i = 0; i < 3; i++) colo_strow(dst + 16 * i, r[i]);
}
#endif
