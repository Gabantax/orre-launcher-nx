/* Byte and text helpers every save, disc and trade reader shares: big/little-endian reads and writes (the games are
 * big-endian, the DS and 3DS saves little), reads that stop at a buffer's end, and hex. Header-only: static inline. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
static inline uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static inline uint64_t be64(const uint8_t* p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static inline uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline uint32_t le32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static inline void put16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline void put32(uint8_t* p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v & 0xffff); }
static inline void put64(uint8_t* p, uint64_t v) { put32(p, (uint32_t)(v >> 32)); put32(p + 4, (uint32_t)v); }

/* the same reads from a buffer of n bytes at offset o: 0 past its end (a cut file reads as zeros instead of crashing) */
static inline uint32_t be16_at(const uint8_t* p, size_t n, size_t o) { return o + 2 <= n ? be16(p + o) : 0; }
static inline uint32_t be32_at(const uint8_t* p, size_t n, size_t o) { return o + 4 <= n ? be32(p + o) : 0; }
static inline uint32_t le16_at(const uint8_t* p, size_t n, size_t o) { return o + 2 <= n ? le16(p + o) : 0; }

/* hex: n bytes as 2n lowercase digits plus a NUL (out holds 2n+1); and back, up to max bytes (a stray last digit is left) */
static inline void hex_encode(char* out, const uint8_t* b, size_t n) { for (size_t i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", b[i]); }
static inline int hex_decode(const char* s, uint8_t* b, int max)
{
    int n = 0;
    while (s[0] && s[1] && n < max) {
        char two[3] = { s[0], s[1], 0 };
        b[n++] = (uint8_t)strtoul(two, NULL, 16);
        s += 2;
    }
    return n;
}
