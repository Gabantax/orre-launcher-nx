// The Switch's GPU (Tegra X1, Mesa's nouveau) working beside the CPU instead of in turns with it.
//
// Measured on the console (SMS_GX_GPU_TIMES, Phenac): the GPU ran a frame's batches in ~10 ms and each CPU thread
// worked less than half the frame, yet frames took 30 ms. nouveau keeps commands in a 512 KiB push buffer and hands
// them to the GPU only at a flush (a fence, a read, the swap); a whole frame fits, so the GPU idled while the GL
// thread recorded, then the GL thread waited for it at each EFB copy's read (glReadPixels runs on the CPU on Tegra,
// after the GPU finished everything before it). Every SMS_GX_KICK_EVERY batches (64; 0: never) the GL thread now
// flushes, so the GPU starts on them at once and has little left to finish when a read comes.
#include "gx_internal.h"
#include "gx_glthread.h"

#include <SDL.h>
#include <stdlib.h>

namespace gx {

// after a batch's draws (gx_render.cpp flushBatch)
void tegraBatchDone() {
    typedef void (*FlushFn)(void);
    static FlushFn flush;  // (the GL thread's)
    static int every = -1, n = 0;
    if (every < 0) every = getenv("SMS_GX_KICK_EVERY") ? atoi(getenv("SMS_GX_KICK_EVERY")) : 64;
    if (every <= 0 || ++n < every) return;
    n = 0;
    glt::post([] {
        if (!flush) flush = reinterpret_cast<FlushFn>(SDL_GL_GetProcAddress("glFlush"));
        if (flush) flush();
    });
}

}  // namespace gx
