#!/usr/bin/env python3
"""Gate test of port patch 99zv (XD's BP/CP/XF API commands stored straight into its FIFO ring, SMS_GX_XF_DIRECT=1):
takes apiBP, apiCP, apiXF and their helpers out of the patched gx_api.cpp (argv[1]) and the ring writers out of the
patched gx_fifo.cpp (argv[2]), and prints a C++ program that records random commands into a ring at random places.
Run it with SMS_GX_XF_DIRECT=1 and without: the two outputs (ring bytes, write pointer, wraps, the CPU side's
shadow state, as one hash per case) must be the same (run.sh compares them)."""
import re, sys

api = open(sys.argv[1]).read()
fifo = open(sys.argv[2]).read()
assert 'pipeStoreAt' in fifo and 'storeAt(' in api, 'port patch 99zv is not in these files (build XD first)'


def func(src, head):
    i = src.index(head)
    return src[i:src.index('\n}\n', i) + 3]


fifo_parts = [func(fifo, 'void setPipeRedirect(uint8_t* dest) {'), func(fifo, 'void setPipeRedirectRing(uint8_t* dest'),
              func(fifo, 'static inline void pipePut(const uint8_t* bytes, uint32_t n) {'),
              'void pipeWrite(const uint8_t* bytes, uint32_t n) { pipePut(bytes, n); }\n',
              func(fifo, 'uint8_t* pipeStoreAt(uint32_t n) {')]
api_parts = [func(api, 'static inline uint8_t* putBE32('), func(api, 'static inline uint8_t* storeAt('),
             func(api, 'static void apiBP('), func(api, 'static void apiCP('), func(api, 'static void apiXF(')]

print(r'''
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define __SWITCH__ 1
enum { XF_MEM_WORDS = 0x680, XF_REG_BASE = 0x1000, XF_REG_COUNT = 0x58, BP_TEV_REG = 0xE0, BP_MASK = 0xFE,
       CP_MATIDX_A = 0x30, CP_MATIDX_B = 0x40, CP_VCD_LO = 0x50, CP_VCD_HI = 0x60, CP_VAT_A = 0x70, CP_VAT_B = 0x80,
       CP_VAT_C = 0x90, CP_ARRAY_STRIDE = 0xB0 };
struct State {
    uint32_t bp[256], kreg[8], bpMask = 0xFFFFFF, cpMatA, cpMatB, cpVcdLo, cpVcdHi, cpVatA[8], cpVatB[8], cpVatC[8];
    uint32_t arrayStride[16], xfReg[XF_REG_COUNT], xfMem[XF_MEM_WORDS];
};
static State g, s_shadow;
static State* s_api = &s_shadow;
#define ST (*s_api)
static bool s_recording = true;
static bool pipeDirect() { return true; }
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
static uint8_t* s_ringFast;
static void GXPC_Write8(uint8_t) { abort(); }   // (not reached: pipeDirect)
static void GXPC_Write32(uint32_t) { abort(); }
static void writeBP(uint32_t) { abort(); }
static void writeCP(uint8_t, uint32_t) { abort(); }
static void writeXF(uint16_t, uint32_t, const uint32_t*) { abort(); }
static void logmsg(const char*, ...) {}  // (storeAt's line saying which way it runs; the outputs compared stay the ring's)
''')
print('\n'.join(fifo_parts))
print('\n'.join(api_parts))
print(r'''
static uint64_t fnv(const void* p, size_t n, uint64_t h) {
    for (size_t i = 0; i < n; i++) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 1099511628211ull;
    return h;
}
int main() {
    enum { R = 4096, G = 64 };
    static uint8_t ring[G + R + G];
    srand(7);
    uint32_t w[64];
    long direct = 0;
    for (int it = 0; it < 3000; it++) {
        memset(ring, 0xAA, sizeof ring);
        s_shadow = State();
        s_ringWraps = 0;
        setPipeRedirectRing(ring + G + rand() % (R + 1), ring + G, ring + G + R);
        for (int c = 0; c < 300; c++) {
            const int k = rand() % 3;
            uint8_t* before = s_redirect;
            if (k == 0) apiBP(uint32_t(rand() % 256), uint32_t(rand()) * 2654435761u);
            else if (k == 1) apiCP(uint8_t(rand()), uint32_t(rand()) * 2246822519u);
            else {
                const uint32_t n = 1 + uint32_t(rand() % (rand() % 4 ? 16 : 64));
                for (uint32_t i = 0; i < n; i++) w[i] = uint32_t(rand()) * 3266489917u;
                const uint16_t a = uint16_t(rand() % 3 ? rand() % XF_MEM_WORDS : XF_REG_BASE + rand() % XF_REG_COUNT);
                apiXF(a, n, w);
            }
            direct += s_redirect > before;
        }
        uint64_t h = fnv(ring, sizeof ring, 1469598103934665603ull);
        h = fnv(&s_shadow, sizeof s_shadow, h);
        printf("%d %016llx %ld %u\n", it, (unsigned long long)h, long(s_redirect - ring), s_ringWraps);
    }
    fprintf(stderr, "xfdirect: %s, %ld commands not wrapping\n", getenv("SMS_GX_XF_DIRECT") ? "direct" : "staged", direct);
    return 0;
}
''')
