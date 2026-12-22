/* The randomizer's seed as the launcher keeps it (src/randomizer.js normalizeSeed): blanks around it dropped, upper case,
 * 1 to 8 hex digits padded with 0s to 8. Anything else is no seed: out is "" and 0 comes back. launcher.txt's
 * randomizerSeed is this form on the PC and the Switch alike, so each reads the other's.
 * Test: launcher/test/randseed-test.sh (against the PC's normalizeSeed). */
#ifndef COLO_RANDSEED_H
#define COLO_RANDSEED_H
#include <stddef.h>
#include <string.h>

/* the length of the blank JS's trim() drops at s (UTF-8: its WhiteSpace and LineTerminator characters, the system
 * keyboard's wide space too), 0 when s holds none */
static inline size_t rand_seed_blank(const unsigned char* s, size_t n)
{
    if (!n) return 0;
    if (s[0] == ' ' || (s[0] >= '\t' && s[0] <= '\r')) return 1;
    if (n >= 2 && s[0] == 0xc2 && s[1] == 0xa0) return 2;   /* U+00A0 */
    if (n < 3) return 0;
    const unsigned c = (unsigned)(s[0] & 0x0f) << 12 | (unsigned)(s[1] & 0x3f) << 6 | (s[2] & 0x3f);
    if ((s[0] & 0xf0) != 0xe0 || (s[1] & 0xc0) != 0x80 || (s[2] & 0xc0) != 0x80) return 0;
    return c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f ||
           c == 0x3000 || c == 0xfeff ? 3 : 0;
}

static inline int rand_seed_normalize(const char* in, char out[9])
{
    out[0] = 0;
    if (!in) return 0;
    const unsigned char* s = (const unsigned char*)in;
    size_t n = strlen(in), k;
    while ((k = rand_seed_blank(s, n))) s += k, n -= k;
    for (int moved = 1; moved;) {   /* (from the end: a blank is 1, 2 or 3 bytes long) */
        moved = 0;
        for (size_t len = 1; len <= 3 && len <= n; len++)
            if (rand_seed_blank(s + n - len, len) == len) { n -= len; moved = 1; break; }
    }
    if (n < 1 || n > 8) return 0;
    char t[8];
    for (size_t i = 0; i < n; i++) {
        char c = (char)s[i];
        if (c >= 'a' && c <= 'f') c = (char)(c - 'a' + 'A');
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return 0;
        t[i] = c;
    }
    memset(out, '0', 8 - n);
    memcpy(out + 8 - n, t, n);
    out[8] = 0;
    return 1;
}
#endif
