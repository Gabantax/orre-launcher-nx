# Particle vertices as a block (COLO_PARTICLE_BULK)

As of 2026-12-21, Colosseum. Not built, not tested on the console.

## Problem (measured)

Phenac battle, idle, build 56027084 (`c-idle.profile.bin`, 188-226 s): every value the particles write into the
write-gather pipe (`GXPosition3f32`, `GXColor4u8`, `GXTexCoord*`) is a store to 0xCC008000, and in the port
a host call: `colo_wgpipe_i32/i8` -> `__wrap_GXPC_Write32/8` -> `gxt::pipeBytes`. A textured trail quad is
32 calls. Game thread: `__wrap_GXPC_Write32` 1.72 % (74 % of it from `psDispSubMakePolygon`), `__wrap_GXPC_Write8`
0.63 %, `pipeBytes` 0.87 %, `colo_wgpipe_i32` 0.38 %.

## Solution

- Decomp patch `games/decomp-patches/9981-switch-particle-bulk-vertices.patch`: new header
  `include/sysdolphin/baselib/psbulk.h` (writers `psPos3f32`, `psClr4u8`, `psTex1x8`, `psTex2f32`). In psdisp.c
  they replace the GXVert.h calls in `psDispSubMakePolygon` (all four branches), `psDispSubPointTrail`,
  `psDispSubAPPSRTPoint` and the points in `psDispMain`. They collect a primitive's bytes on the stack in
  pipe order (big-endian, byte by byte) and hand them over in one call before the next GX call
  (`psBulkEnd`). Buffer 256 bytes, longer shapes go in pieces. Without `COLO_SWITCH` (PC) the writers are the
  GXVert.h calls.
- `games/src/host/particlebulk.cpp`: `colo_wgpipe_bulk` passes the bytes to `gxt::pipeBytes` (GX thread running) or to
  `gx::pipeWrite` (= `pipePut`, which is what `__real_GXPC_Write*` does). `colo_particle_bulk` reads the switch once.

`COLO_PARTICLE_BULK=0`: the old stores. Unset or 1: block. In the log: `particle bulk: COLO_PARTICLE_BULK=1 (...)`.

## Image

Bit-identical: the same bytes in the same order, the same GX calls in between. Only the boundaries of the pipe pieces
in the queue move; the GX thread joins them before parsing (`pipeConsume`).

Test: `games/tests/particlebulk/run.sh [mirror]` (after a build). Builds psdisp.c without 9981 (reversed from the
patch), with 9981 on/off and without `COLO_SWITCH`, runs 6000 random particles through all branches (shapes up to 255
vertices, trail alpha above 1) and compares pipe bytes plus GX calls: all equal. Pipe calls 383527 -> 16598.
Plus `host_test.cpp` for particlebulk.cpp. A deliberately removed `psBulkEnd` makes the test fail.

## Expectation

Upper bound from the profile ~2.8 % of the game thread, ~0.45 ms/frame; after the cost of packing more like 0.2-0.4 ms.
On its own this does not bring 12.8 ms below 10.

Test on the console (Phenac battle, same clocks, A/B):

    COLO_PROFILE=1
    COLO_PARTICLE_BULK=0   (then 1)

Expected: fewer samples in `__wrap_GXPC_Write32/8`, `pipeBytes`, `colo_wgpipe_*`; `psDispSubMakePolygon` may rise
slightly (it now packs itself).

## XD

XD's `psdisp.cpp` writes the same way (s16 positions, u16 colour), but in the XD profile (`xd-p.profile.bin`) it sits at
~0.1 % of the game thread; XD's battle effects run through peParticle/GSgfx. No XD patch.
