/* Gate test of decomp patch 45-switch-lzss-job-slices: the decode job's output with time slices is the unsliced one,
 * byte for byte, also when another file is decoded (window and header overwritten) between the job's turns. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define memcpy colo_test_memcpy   /* (the game's own declaration takes a u32 size) */
#include LZSS_C
#undef memcpy
void* colo_test_memcpy(void* d, const void* s, u32 n) { return memmove(d, s, n); }
u8 lbl_80452FC8[0x1000];
u32 lbl_80453FDC[4];
static int every, calls, cuts, starts, bn_depth, bn_bad;
void colo_bn_decomp(int begin) { bn_depth += begin ? 1 : -1; if (bn_depth < 0 || bn_depth > 1) bn_bad = 1; }
void colo_lzss_slice_start(void) { starts++; }
int colo_lzss_slice_over(void) { return every && ++calls % every == 0; }
/* the job's calls as fn_8018114C and fsysDecodeLZSS make them: the header and the window set up at each call, and
 * between two calls another file decoded (its window and header left behind) */
static void run(u8* out, u8* in, u32 inSize, u32 outSize, int job, int n)
{
    every = n; calls = 0;
    memset(out, 0xAA, outSize + 64);
    for (;;) {
        memset(lbl_80453FDC, 0, sizeof lbl_80453FDC); memcpy(lbl_80453FDC, in, 0x10);
        lbl_80453FDC[2] = inSize;   /* word 2: the compressed size (host order here) */
        for (int i = 0; i < 0xFEE; i++) lbl_80452FC8[i] = 0;
        colo_lzss_job = job;
        fn_8017F2C4(out, in, outSize);
        if (bn_depth) bn_bad = 1;
        if (colo_lzss_job != 2) break;
        cuts++;
        for (int i = 0; i < 0x1000; i++) lbl_80452FC8[i] = (u8)rand();
        for (int i = 0; i < 4; i++) lbl_80453FDC[i] = (u32)rand();
    }
    colo_lzss_job = 0;
}
int main(int argc, char** argv)
{
    int fails = 0, files = 0;
    for (int a = 1; a + 1 < argc; a += 2) {
        FILE* f = fopen(argv[a], "rb"); FILE* g = fopen(argv[a + 1], "rb");
        if (!f || !g) { printf("FAIL: cannot open %s\n", argv[a]); return 1; }
        static u8 in[8 << 20], want[8 << 20], ref[(8 << 20) + 64], got[(8 << 20) + 64];
        u32 inSize = (u32)fread(in, 1, sizeof in, f), outSize = (u32)fread(want, 1, sizeof want, g);
        fclose(f); fclose(g);
        run(ref, in, inSize, outSize, 0, 0);
        if (memcmp(ref, want, outSize) || ref[outSize] != 0xAA) { printf("FAIL: %s: the unsliced decode is not the original\n", argv[a]); fails++; }
        if (cuts) { printf("FAIL: cut outside the job\n"); fails++; }
        /* outside the job: never sliced, even with the slice always over */
        run(got, in, inSize, outSize, 0, 1);
        if (cuts || memcmp(got, ref, outSize + 64)) { printf("FAIL: %s: sliced outside the job\n", argv[a]); fails++; }
        static const int steps[] = {1, 2, 3, 7, 50, 1000};
        for (unsigned s = 0; s < sizeof steps / sizeof *steps; s++) {
            cuts = 0; starts = 0;
            run(got, in, inSize, outSize, 1, steps[s]);
            if (memcmp(got, ref, outSize + 64)) { printf("FAIL: %s: slices every %d checks differ\n", argv[a], steps[s]); fails++; }
            if (outSize > 4096 && steps[s] == 1 && !cuts) { printf("FAIL: %s: never cut\n", argv[a]); fails++; }
            if (starts != cuts + 1) { printf("FAIL: %s: %d slice starts for %d cuts\n", argv[a], starts, cuts); fails++; }
        }
        /* a job given up half way, then another file at the same addresses: decoded from its start */
        cuts = 0;
        every = 1; calls = 0;
        memset(lbl_80453FDC, 0, sizeof lbl_80453FDC); memcpy(lbl_80453FDC, in, 0x10); lbl_80453FDC[2] = inSize;
        for (int i = 0; i < 0xFEE; i++) lbl_80452FC8[i] = 0;
        colo_lzss_job = 1;
        fn_8017F2C4(got, in, outSize);
        if (colo_lzss_job == 2 && a + 3 < argc) {
            static u8 in2[8 << 20], want2[8 << 20];
            FILE* f2 = fopen(argv[a + 2], "rb"); FILE* g2 = fopen(argv[a + 3], "rb");
            u32 n2 = (u32)fread(in2, 1, sizeof in2, f2), o2 = (u32)fread(want2, 1, sizeof want2, g2);
            fclose(f2); fclose(g2);
            memcpy(in, in2, n2);
            run(got, in, n2, o2, 1, 0);
            if (memcmp(got, want2, o2)) { printf("FAIL: %s: a given-up job's state went into the next file\n", argv[a]); fails++; }
        }
        colo_lzss_job = 0;
        cuts = 0;
        files++;
    }
    if (bn_bad || bn_depth) { printf("FAIL: colo_bn_decomp not paired around the switch\n"); fails++; }
    printf("%s: %d files, %d failures\n", fails ? "FAIL" : "PASS", files, fails);
    return fails != 0;
}
