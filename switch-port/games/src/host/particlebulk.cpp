// (Switch) COLO_PARTICLE_BULK: the particles' vertices into the write-gather pipe as one block per primitive.
//
// The game's particle writers (decomp patch 9981-switch-particle-bulk-vertices, include/sysdolphin/baselib/psbulk.h)
// gather a primitive's vertex bytes on the game's stack in the pipe's byte order and pass them here with one call,
// where each byte used to be part of a store to 0xCC008000, i.e. a call of its own (colo_wgpipe_*, then GXPC_Write*).
// colo_wgpipe_bulk does with the n bytes what those calls did with theirs: into the GX thread's queue
// (__wrap_GXPC_Write*: gxt::pipeBytes), or, with no GX thread or while Pokemon XD records a FIFO, into the pipe itself
// (__real_GXPC_Write*: gx_fifo.cpp pipePut, which gx::pipeWrite is). The stream is the same bytes in the same order;
// only where the queue's pipe chunks end can move, and the GX thread joins chunks before it parses (pipeConsume).
//
// COLO_PARTICLE_BULK unset or 1 (the default): the block path. =0: the game writes every value as before.
//
// Why (console, Phenac battle, idle, build 56027084): __wrap_GXPC_Write32 1.7 % of the game thread, 74 % of it from
// psDispSubMakePolygon (a textured trail quad is 32 pipe calls), plus GXPC_Write8, colo_wgpipe_* and pipeBytes.
#ifdef __SWITCH__
#include <stdint.h>
#include <stdlib.h>

#include "colo.h"
#include "gx_gxthread.h"

namespace gx {
void pipeWrite(const uint8_t* bytes, uint32_t n);  // gx_fifo.cpp: pipePut, what __real_GXPC_Write* do
}

extern "C" s32 colo_particle_bulk(void) {
    static int mode = -1;
    if (mode < 0) {
        const char* e = getenv("COLO_PARTICLE_BULK");
        mode = e && e[0] == '0' ? 0 : 1;
        colo_log("particle bulk: COLO_PARTICLE_BULK=%d (%s)\n", mode,
                 mode ? "a particle's vertices to the pipe in one call" : "every vertex value its own pipe call");
    }
    return mode;
}

extern "C" void colo_wgpipe_bulk(gptr bytes, u32 n) {
    if (!n) return;
    const uint8_t* p = static_cast<const uint8_t*>(G(bytes));
    if (gx::gxt::forwardPipe()) gx::gxt::pipeBytes(p, n);
    else gx::pipeWrite(p, n);
}
#endif
