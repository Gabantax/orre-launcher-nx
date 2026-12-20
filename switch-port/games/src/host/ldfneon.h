/* n big-endian floats (n a multiple of 4) to native ones, four at a time with NEON, for host/gx_wrap.cpp (port patch 99zk).
 * Bytes only, no arithmetic: every bit pattern comes through as rdf32 gives it. Test: games/tests/opt/ldfneon_test.c. */
#ifndef COLO_LDFNEON_H
#define COLO_LDFNEON_H
#include <arm_neon.h>
#include <stdint.h>

static inline void colo_ldf4(const uint8_t* p, float* o, int n)
{
    for (int i = 0; i < n; i += 4) vst1q_u8((uint8_t*)(o + i), vrev32q_u8(vld1q_u8(p + 4 * i)));
}
#endif
