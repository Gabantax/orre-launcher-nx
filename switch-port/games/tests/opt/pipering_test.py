#!/usr/bin/env python3
"""Gate test of port patch 99zm (XD's FIFO ring writes stored at once): takes setPipeRedirect, setPipeRedirectRing and
pipePut out of the patched gx_fifo.cpp (argv[1]) and prints a C++ program that runs them, SMS_GX_PIPE_STORE on and
off, against the pipePut without the patch: same ring bytes, write pointer and wrap count."""
import re, sys

src = open(sys.argv[1]).read()


def func(head):
    i = src.index(head)
    return src[i:src.index('\n}\n', i) + 3]


assert 's_ringFast' in src, sys.argv[1] + ': port patch 99zm is not in it (build first, or give a patched file)'
decl = re.search(r'static uint8_t\* s_ringFast = nullptr;', src).group(0)
new = [func('void setPipeRedirect(uint8_t* dest) {'), func('void setPipeRedirectRing(uint8_t* dest'),
       func('static inline void pipePut(const uint8_t* bytes, uint32_t n) {')]

print(r'''
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define __SWITCH__ 1
static void memoryWritten(const void*, size_t) {}
static void pipeFastUpdate() {}
static void pipeGrow(uint32_t) { abort(); }
static void pipeRun() {}
static uint8_t s_pipeBuf[64];
static uint32_t s_pipeLen, s_pipeCap = 64, s_pipeNeed = 1000;
static uint8_t* s_redirect;
static uint8_t* s_redirectStart;
static uint8_t* s_ringBase;
static uint8_t* s_ringEnd;
static uint32_t s_ringWraps;
''')
print(decl)
print('\n'.join(new))
print(r'''
// the pipePut without the patch
static uint8_t* r_at;
static uint32_t r_wraps;
static void oldPut(uint8_t* base, uint8_t* end, const uint8_t* bytes, uint32_t n) {
    while (n > 0) {
        uint32_t space = r_at < end ? uint32_t(end - r_at) : 0;
        if (n < space) {
            memcpy(r_at, bytes, n);
            r_at += n;
            return;
        }
        if (space > 0) {
            memcpy(r_at, bytes, space);
            bytes += space;
            n -= space;
        }
        r_at = base;
        r_wraps++;
    }
}
template <int N> static void constPut(const uint8_t* b) { pipePut(b, N); }   // as GXPC_Write8/16/32
int main() {
    enum { R = 64, G = 16 };
    static uint8_t a[G + R + G], b[G + R + G];
    uint8_t src[200];
    srand(1);
    long cases = 0, fits = 0, exact = 0, past = 0;
    for (int it = 0; it < 200000; it++) {
        int start = rand() % (R + 1);   // (R: a write pointer already at the end)
        memset(a, 0xAA, sizeof a);
        memset(b, 0xAA, sizeof b);
        setPipeRedirectRing(a + G + start, a + G, a + G + R);
        r_at = b + G + start;
        r_wraps = s_ringWraps = 0;
        for (int w = 0; w < 40; w++) {
            const int k = rand() % 6;
            uint32_t n = k == 0 ? 1 : k == 1 ? 2 : k == 2 ? 4 : k == 3 ? uint32_t(rand() % 20) : uint32_t(rand() % 200);
            if (rand() % 8 == 0 && s_redirect < a + G + R) n = uint32_t(a + G + R - s_redirect);   // ends at the end
            for (uint32_t i = 0; i < n; i++) src[i] = uint8_t(rand());
            const uint32_t space = s_redirect < a + G + R ? uint32_t(a + G + R - s_redirect) : 0;
            fits += n < space;
            exact += n == space;
            past += n > space;
            if (n == 1) constPut<1>(src);
            else if (n == 2) constPut<2>(src);
            else if (n == 4) constPut<4>(src);
            else pipePut(src, n);
            oldPut(b + G, b + G + R, src, n);
            cases++;
            if (memcmp(a, b, sizeof a) || s_redirect - a != r_at - b || s_ringWraps != r_wraps) {
                printf("FAIL: iteration %d write %d n %u\n", it, w, n);
                return 1;
            }
        }
    }
    // a redirect without a ring after a ring: no fast path left, the linear write
    setPipeRedirect(a);
    if (s_ringFast) return puts("FAIL: fast end kept after setPipeRedirect"), 1;
    constPut<4>(src);
    if (memcmp(a, src, 4) || s_redirect != a + 4) return puts("FAIL: linear write"), 1;
    setPipeRedirectRing(a, a, a + R);
    const char* e = getenv("SMS_GX_PIPE_STORE");
    if (!s_ringFast != (e && !strcmp(e, "0"))) return puts("FAIL: SMS_GX_PIPE_STORE"), 1;
    printf("PASS pipering (%s): %ld writes, %ld before the end, %ld ending at it, %ld past it\n", s_ringFast ? "store" : "loop", cases,
           fits, exact, past);
    return 0;
}
''')
