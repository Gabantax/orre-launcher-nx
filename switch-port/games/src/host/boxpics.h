/* An fsys archive's LZSS entries unpacked from the whole archive in memory (host/boxpics.c; header only: tested on the
 * PC by tests/boxpics). Nothing read is trusted: an offset or a size outside the archive finds nothing. */
#ifndef COLO_BOXPICS_H
#define COLO_BOXPICS_H
#include <stdint.h>
#include <string.h>

static inline uint32_t bp_be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* the entry list's place, 0: not an archive */
static inline uint32_t bp_list(const uint8_t* f, uint32_t n)
{
    if (n < 0x60 || memcmp(f, "FSYS", 4)) return 0;
    const uint32_t t = bp_be32(f + 0x18);
    if (t > n - 4) return 0;
    const uint32_t list = bp_be32(f + t);
    return list && list <= n && bp_be32(f + 0xC) <= (n - list) / 4 ? list : 0;
}
static inline int bp_ok(const uint8_t* f, uint32_t n) { return bp_list(f, n) != 0; }

/* an entry's size unpacked and its stored bytes, 0: none, or not LZSS */
static inline uint32_t bp_find(const uint8_t* f, uint32_t n, uint32_t id, const uint8_t** data, uint32_t* stored)
{
    const uint32_t list = bp_list(f, n), count = list ? bp_be32(f + 0xC) : 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t r = bp_be32(f + list + i * 4);
        if (r > n - 0x28 || bp_be32(f + r) != id) continue;
        const uint32_t at = bp_be32(f + r + 4), size = bp_be32(f + r + 8), st = bp_be32(f + r + 0x14);
        if (!(bp_be32(f + r + 0xC) & 0x80000000u) || at > n || st > n - at || st < 16) return 0;
        if (memcmp(f + at, "LZSS", 4) || bp_be32(f + at + 4) != size || !size || size > 0x1000000) return 0;
        *data = f + at; *stored = st;
        return size;
    }
    return 0;
}

/* Okumura's LZSS (4096-byte window written from 0xFEE, zeros before it, flag bits low first, 1 a literal), its window
 * the output itself. 1 when all `want` bytes came. */
static inline int bp_unpack(const uint8_t* p, uint32_t stored, uint8_t* out, uint32_t want)
{
    uint32_t i = 16, o = 0, flags = 0;
    while (o < want) {
        if (!((flags >>= 1) & 0x100)) { if (i >= stored) return 0; flags = p[i++] | 0xFF00u; }
        if (flags & 1) { if (i >= stored) return 0; out[o++] = p[i++]; continue; }
        if (i + 1 >= stored) return 0;
        const uint32_t off = p[i] | (uint32_t)(p[i + 1] & 0xF0) << 4;
        uint32_t len = (p[i + 1] & 0xFu) + 3, back = (0xFEE + o - off) & 0xFFF;
        i += 2;
        if (!back) back = 0x1000;
        if (len > want - o) len = want - o;
        for (; len; len--, o++) out[o] = o >= back ? out[o - back] : 0;
    }
    return 1;
}
#endif
