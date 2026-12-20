// The next display-list call in a FIFO stretch, for GXPC_DlSnapRefresh (port patch 99zj): the first q' >= q, q' + 9 <= end,
// with q'[0] == 0x40 and q'[1] & 0xF0 == 0xE0 (0: none). Both bytes are looked at together, 16 places at a time:
// memchr for 0x40 alone stopped at every float of 2.0 to 4.0 in the stretch. Test: games/tests/opt/dlfind_test.c.
#pragma once
#include <arm_neon.h>
#include <stddef.h>
#include <stdint.h>

static inline uint8x16_t dlFindHit16(const uint8_t* q) {
    return vandq_u8(vceqq_u8(vld1q_u8(q), vdupq_n_u8(0x40)),
                    vceqq_u8(vandq_u8(vld1q_u8(q + 1), vdupq_n_u8(0xF0)), vdupq_n_u8(0xE0)));
}

static inline const uint8_t* dlFindCall(const uint8_t* q, const uint8_t* end) {
    // 64 places a round while none of them is a call (most of a stretch: vertex data and matrices), one test for all
    // four (Gateon Port profile 2026-12-20: GXPC_DlSnapRefresh 2.75 % of the game thread). A round with a call leaves
    // its 64 places to the 16-place loop below, which finds the first. (64 places need the bytes up to q + 64.)
    for (; end - q >= 72; q += 64) {
        const uint8x16_t any = vorrq_u8(vorrq_u8(dlFindHit16(q), dlFindHit16(q + 16)),
                                        vorrq_u8(dlFindHit16(q + 32), dlFindHit16(q + 48)));
        if (vmaxvq_u8(any)) break;
    }
    // (16 places q .. q + 15 need the bytes up to q + 16: inside the stretch while q + 15 + 9 <= end)
    for (; end - q >= 24; q += 16) {
        const uint8x16_t hit = vandq_u8(vceqq_u8(vld1q_u8(q), vdupq_n_u8(0x40)),
                                        vceqq_u8(vandq_u8(vld1q_u8(q + 1), vdupq_n_u8(0xF0)), vdupq_n_u8(0xE0)));
        const uint64_t m = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(hit), 4)), 0);
        if (m) return q + (__builtin_ctzll(m) >> 2);
    }
    for (; end - q >= 9; q++)
        if (q[0] == 0x40 && (q[1] & 0xF0) == 0xE0) return q;
    return 0;   // (the header builds as C too: the test)
}
