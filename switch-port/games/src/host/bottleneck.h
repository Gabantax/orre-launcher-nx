/* COLO_BOTTLENECK=1 (settings.txt): what a frame's time went into. One log line every 5 s ("bn: window ...") and one
 * for a frame over 25 ms that was not the console's own 30 fps pacing ("bn: hitch ..."); games/bottleneck_summary.py
 * makes a table of a log. Off (no line in settings.txt, or =0): no log line, no timing, no GPU timestamps, no counters; each hook is one load and
 * a branch. Only the list of the game's thread handles below is filled either way (no system call).
 * Who feeds it: host/horizon.c (threads "gx", "gl"), port patch 114 (the frame, the game's threads), decomp patches
 * switch-bottleneck-decomp, ext/sms_gx gx_gxthread.cpp (the GX thread's waits) and gldk (GPU, fences, present,
 * uploads, compiles). File reads: fsFileRead, wrapped by tools/link_switch.py. */
#ifndef COLO_BOTTLENECK_H
#define COLO_BOTTLENECK_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* running totals: times in system ticks (19.2 MHz), counts, bytes */
enum {
    BN_GAMEWAIT, BN_GXWAIT_NS, BN_PRESENT, BN_RING, BN_SYNC, BN_FILE, BN_FILE_B, BN_FILE_N, BN_BG, BN_BG_B, BN_BG_N,
    BN_DECOMP, BN_DECOMP_N, BN_UPLOAD, BN_UPLOAD_B, BN_UPLOAD_N, BN_COMPILE, BN_COMPILE_N,
    /* what the frame drew and copied (gldk: GPU commands) */
    BN_DRAW, BN_DRAW_BLEND, BN_BARRIER, BN_BARRIER_FULL, BN_BLIT, BN_BLIT_FULL, BN_READBACK, BN_N
};

extern int colo_bn_on;                 /* 1 while counting */
uint64_t colo_bn_tick(void);           /* 0 when off */
void colo_bn_add(int counter, uint64_t v);
void colo_bn_since(int counter, uint64_t t0);   /* adds the ticks since t0 (of colo_bn_tick; 0: nothing) */
void colo_bn_thread(const char* name);          /* the calling thread is "game", "gx" or "gl" */
void colo_bn_frame(void);                       /* the game's frame begins */
void colo_bn_decomp(int begin);                 /* (game code) */
void colo_bn_presented(uint32_t pictures);      /* gldk: a picture was handed to the display; how many so far */
/* gldk: the GPU's timestamps at the start and end of a command list recorded for picture `tag` at CPU tick `cpu` */
void colo_bn_gpu(uint32_t tag, uint64_t cpu, uint64_t start, uint64_t end);

#ifdef __cplusplus
}
#endif
#endif
