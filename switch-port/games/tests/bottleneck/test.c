/* The bottleneck counter's verdicts, and sample log lines as the console prints them (for the summary's test). */
#include "../../src/host/bottleneck_line.h"
#include <assert.h>
#include <string.h>

static BnFrame frame(double ms, double game, double gx, double gl, double gpu)
{
    BnFrame f = {0};
    f.frame = ms; f.game = game; f.gx = gx; f.gl = gl; f.gpu = gpu;
    return f;
}

int main(void)
{
    BnFrame ok = frame(16.7, 8, 6, 7, 9);
    assert(bn_verdict(&ok) == BNV_OK);
    BnFrame gpu = frame(27, 6, 5, 7, 24);
    assert(bn_verdict(&gpu) == BNV_GPU);
    BnFrame game = frame(30, 26, 5, 7, 9);
    assert(bn_verdict(&game) == BNV_GAME);
    BnFrame gx = frame(22, 6, 19, 7, 9);
    assert(bn_verdict(&gx) == BNV_GX);
    BnFrame drv = frame(22, 6, 7, 18, 9);
    assert(bn_verdict(&drv) == BNV_DRIVER);
    /* 30 fps on purpose: not a hitch; the same length with a busy GPU is one */
    BnFrame paced = frame(33.4, 9, 6, 8, 12);
    paced.retrace = 20;
    assert(bn_verdict(&paced) == BNV_OK);
    BnFrame gpu30 = frame(33.4, 9, 6, 8, 31);
    gpu30.retrace = 8;
    assert(bn_verdict(&gpu30) == BNV_GPU);
    /* a compile wins over whatever the threads did */
    BnFrame comp = frame(140, 20, 5, 7, 9);
    comp.comps = 1; comp.compms = 118;
    assert(bn_verdict(&comp) == BNV_LOADING);
    BnFrame read = frame(48, 12, 4, 5, 8);
    read.files = 3; read.fileKiB = 2048; read.filems = 31; read.decomps = 2; read.decompms = 6;
    assert(bn_verdict(&read) == BNV_LOADING);
    /* reads beside the game do not make a frame "loading" */
    BnFrame bg = frame(30, 26, 5, 7, 9);
    bg.bgfiles = 4; bg.bgms = 28;
    assert(bn_verdict(&bg) == BNV_GAME);
    BnFrame nobody = frame(28, 6, 5, 7, 8);
    assert(bn_verdict(&nobody) == BNV_UNCLEAR);
    BnFrame ring = frame(28, 6, 5, 7, -1);
    ring.ring = 12;
    assert(bn_verdict(&ring) == BNV_GPU);

    char line[1024];
    unsigned count[BNV_N] = {0};
    count[BNV_OK] = 240; count[BNV_GPU] = 45; count[BNV_GAME] = 10; count[BNV_LOADING] = 5;
    BnFrame avg = frame(17.9, 8.1, 6.2, 7.3, 13.4);
    avg.draws = 600; avg.blends = 150; avg.barriers = 12; avg.fullbarriers = 4; avg.blits = 5; avg.blitfull = 2; avg.reads = 1;
    bn_window_line(line, sizeof line, 5.0, 300, &avg, 140.0, count);
    assert(strstr(line, "slow=60 verdict=GPU") && strlen(line) < sizeof line - 1);
    printf("[123] %s\n", line);
    memset(count, 0, sizeof count);
    count[BNV_OK] = 300;
    BnFrame na = frame(16.7, 8, -1, 7, -1);
    bn_window_line(line, sizeof line, 10.0, 300, &na, 16.9, count);
    assert(strstr(line, "verdict=vsync-ok") && strstr(line, " gpu=na") && strstr(line, " gx=na"));
    printf("[123] %s\n", line);
    bn_hitch_line(line, sizeof line, 3.2, &comp, 0);
    printf("[123] %s\n", line);
    bn_hitch_line(line, sizeof line, 4.7, &gpu30, 3);
    printf("[123] %s\n", line);
    bn_hitch_line(line, sizeof line, 8.1, &read, 0);
    assert(strlen(line) < sizeof line - 1);
    printf("[123] %s\n", line);
    /* a small buffer is cut, not overrun */
    char small[40];
    memset(small, 7, sizeof small);
    bn_hitch_line(small, 32, 1.0, &read, 0);
    assert(strlen(small) < 32 && small[32] == 7 && small[39] == 7);

    /* a load: two reading frames 10 frames apart, one slow decompressing frame, then quiet; closed after
     * BN_SPAN_QUIET quiet frames, the trailing quiet frames left out of its length */
    BnSpan sp = {0};
    double t = 1.0;
    unsigned cuts = 5;
    int closed = 0;
    for (int i = 0; i < 60 && !closed; i++) {
        BnFrame f = frame(i == 4 ? 33.4 : 16.7, 5, 3, 3, 6);
        if (i == 0 || i == 10) { f.files = 2; f.fileKiB = 512; f.filems = 8; }
        if (i == 4) { f.decomps = 3; f.decompms = 9; cuts += 3; }
        t += f.frame / 1e3;
        closed = bn_span_step(&sp, &f, t, cuts, line, sizeof line);
        if (closed) assert(i == 10 + BN_SPAN_QUIET);
    }
    assert(closed);
    printf("[123] %s\n", line);
    assert(strstr(line, "bn: load t=1.0 ") && strstr(line, " frames=11 slow=1 ") && strstr(line, " file=4/1024/16.0 "));
    assert(strstr(line, " decomp=3/9.0 slices-cut=3 ") && strstr(line, " s=0.20 "));
    /* nothing loading: no line, no span */
    BnSpan idle = {0};
    BnFrame calm = frame(16.7, 5, 3, 3, 6);
    for (int i = 0; i < 100; i++) assert(!bn_span_step(&idle, &calm, 2.0 + i / 60.0, 0, line, sizeof line));
    assert(!idle.on);
    return 0;
}
