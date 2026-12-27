/* SHA-1 (Colosseum's card save is scrambled with it: gci-save.js unscramble). Header-only, shared by teambuild.c and gciimport.c. */
#pragma once
#include <stddef.h>
#include <stdint.h>

static inline void sha1(const uint8_t* m, size_t len, uint8_t out[20])
{
    uint32_t h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
#define ROL(x, k) (((x) << (k)) | ((x) >> (32 - (k))))
    const size_t total = ((len + 8) / 64 + 1) * 64;
    for (size_t at = 0; at < total; at += 64) {
        uint8_t b[64];
        for (int i = 0; i < 64; i++) {
            const size_t k = at + (size_t)i;
            b[i] = k < len ? m[k] : k == len ? 0x80 : 0;
        }
        if (at + 64 == total) for (int i = 0; i < 8; i++) b[56 + i] = (uint8_t)(((uint64_t)len * 8) >> (56 - 8 * i));
        uint32_t w[80];
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)b[4 * i] << 24 | (uint32_t)b[4 * i + 1] << 16 | (uint32_t)b[4 * i + 2] << 8 | b[4 * i + 3];
        for (int i = 16; i < 80; i++) w[i] = ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            const uint32_t f = i < 20 ? ((bb & c) | (~bb & d)) + 0x5a827999 : i < 40 ? (bb ^ c ^ d) + 0x6ed9eba1
                             : i < 60 ? ((bb & c) | (bb & d) | (c & d)) + 0x8f1bbcdc : (bb ^ c ^ d) + 0xca62c1d6;
            const uint32_t t = ROL(a, 5) + f + e + w[i];
            e = d; d = c; c = ROL(bb, 30); bb = a; a = t;
        }
        h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e;
    }
#undef ROL
    for (int i = 0; i < 20; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}
