/* DEBUG (2026-11-22, removable): a timeline of each slow frame across the game's, the GX and the GL thread.
 * COLO_FRAME_TRACE=1 in settings.txt turns it on (off: one load and a branch per hook). COLO_FRAME_TRACE_MS=n: frames
 * longer than n ms are dumped (default 20), at most one every 3 s, 40 in all.
 * To take it out: delete host/frametrace.c and this file, port-patches/59-debug-frame-trace.patch, and the COLO_FT
 * lines in src/ext/sms_gx/src/gx_gxthread.cpp (grep COLO_FT). */
#ifndef COLO_FRAMETRACE_H
#define COLO_FRAMETRACE_H
#ifdef __cplusplus
extern "C" {
#endif

enum {
    FT_FRAME = 1,      /* game: a frame begins (colo_frame_wait_mode) */
    FT_G_RUN,          /* game: a recorded FIFO run queued for the GX thread (arg: bytes) */
    FT_G_WAIT_B,       /* game: waits for the GX thread (arg: why, FT_WHY_*) */
    FT_G_WAIT_E,
    FT_X_RUN_B,        /* GX thread: plays a FIFO run (arg: bytes) */
    FT_X_RUN_E,
    FT_X_IDLE_B,       /* GX thread: nothing queued, asleep */
    FT_X_IDLE_E,
    FT_X_GLWAIT_B,     /* GX thread: waits for room in the GL thread's queue, or for it to finish */
    FT_X_GLWAIT_E,
    FT_L_IDLE_B,       /* GL thread: nothing queued, asleep */
    FT_L_IDLE_E,
    FT_L_SWAP_B,       /* GL thread: presents the frame (SDL_GL_SwapWindow) */
    FT_L_SWAP_E,
    FT_X_GLSYNC,       /* GX thread: a GL call it must wait for (arg: its caller, as an offset from colo_ft_event) */
    FT_X_GLFIN,        /* GX thread: waits for all the GL thread has queued (arg: caller, as above) */
    FT_X_GLROOM,       /* GX thread: the GL thread's queue is full */
    FT_N_EVENTS
};
enum { FT_WHY_FINISH = 1, FT_WHY_SPACE, FT_WHY_SYNC, FT_WHY_OTHER };

extern int colo_ft_on;
void colo_ft_event(unsigned ev, unsigned arg);
void colo_ft_frame(void);

#ifdef __cplusplus
}
#endif
#define COLO_FT(ev, arg) do { if (colo_ft_on > 0) colo_ft_event((ev), (arg)); } while (0)
#endif
