// (Switch) COLO_NATIVE_FX: the game's particle pass marked in the GX thread's queue, so the renderer can draw the
// particles' large blended draws into a layer of the EFB's own size (port patch 99zzzzzo-sms-gx-switch-particle-fx-layer,
// stage 3 of 99zzzz). The game calls colo_fx_scope(1) as psDispMain starts drawing and colo_fx_scope(0) as it ends
// (decomp patch 9980-switch-particle-fx-scope); the mark goes into the queue in order with the draws between.
//
// COLO_NATIVE_FX unset or 0 (the default): nothing is queued, the GX stream and the picture are the game's as before.
// COLO_NATIVE_FX=1: particles drawn at 1x where they cover much of the screen (an attack's flames, smoke, water).
//
// Why (console, stadium battle, Flamethrower, 2026-12-21, scale 1.5, GPU 460.8 MHz): 64 blended particle batches of one
// program shaded 6.78 M fragments, 6.75 ms of a 19.65 ms GPU frame. At 1x they shade 1/2.25 of that.
#ifdef __SWITCH__
#include <stdlib.h>

#include "colo.h"
#include "gx_gxthread.h"
#include "sms_gx/gx_pc.h"  // (99zzzzzzzm) GXPC_RecordFxScope

namespace gx {
void gxFxScope(int on);  // gx_render.cpp (99zzzzzo): on the GX thread, in order with the draws
}

namespace {
struct FxScope {
    int on;
    void operator()() const { gx::gxFxScope(on); }
};
}  // namespace

static int fx_mode(void) {
    static int mode = -1;
    if (mode < 0) {
        const char* e = getenv("COLO_NATIVE_FX");
        mode = e && e[0] == '1' ? 1 : 0;
        // (99zzzzzzzm) SMS_GX_FX_LOWRES=1/2/9 (XD: decomp patch 9982 marks GSparticle's render module) needs the marks too
        const char* l = getenv("SMS_GX_FX_LOWRES");
        if (l && (l[0] == '1' || l[0] == '2' || l[0] == '9')) mode = 1;
        colo_log("native fx: COLO_NATIVE_FX=%d (%s)\n", mode,
                 mode ? "the particles' large blended draws at the EFB's own size" : "the particles as the game draws them");
    }
    return mode;
}

extern "C" void colo_fx_scope(int on) {
    if (!fx_mode()) return;
    static unsigned n[3];
    int how;
    if (gx::gxt::forward()) gx::gxt::post(FxScope{on}), how = 0;  // (after the pipe's bytes so far: post closes the pipe first)
    // (99zzzzzzzm) a FIFO being recorded (XD's layers, played later on the GX thread): the mark goes into it
    else if (gx::gxt::g_fifoRec.load(std::memory_order_relaxed)) GXPC_RecordFxScope(on), how = 1;
    else gx::gxFxScope(on), how = 2;
    n[how]++;
    if ((n[0] + n[1] + n[2]) % 6000 == 1)
        colo_log("native fx: marks so far: %u to the GX thread, %u into a recorded FIFO, %u at once\n", n[0], n[1], n[2]);
}
#endif
