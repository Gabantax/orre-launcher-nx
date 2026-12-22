# XD moves: where the GPU time goes (as of 2026-12-21)

Console, Switch Lite handheld, GPU 460.8 MHz, deko3d backend, build b7e0040c.

## Measurement

- Move frames are GPU-bound. Profile `xd-p.profile.bin` t=60-70 s (moves, bn verdict=GPU): game thread 61 %
  `svcSleepThread`, GL thread 82 % `svcWaitSynchronization` (waits on GPU fences), GX thread 79 % idle. So `gxwait` and
  `ring` in the bn lines are backlog from the GPU, not serial FIFO playback on the CPU.
- Battle base load per frame at 1.5x (`xd-p.log` lines 477, 522, 669): RGBA8 copy of the 1281x720 EFB 1.30 ms + its
  clear 0.25-0.32 ms, B8 copy 1.25 ms, full-screen quad (1 stage, indirect, 2 textures) 1.25 ms. Doubled in some
  frames: copies together 7.3 ms (line 522). Stadium floor (3-4 stages) 1.7-2.1 ms.
- Particles: `xd-p.log` line 669: one program, 114 batches, 4.08 ms (2 stages). 2x (`xd-n2.log` line 1082): one
  3-stage program, 15 batches, 7.94 ms, 5.24 M blended fragments, ~1.5 ns per fragment. That matches
  ~172 instructions / 256 lanes / 460.8 MHz: the particles are ALU-bound.
- Full-screen copies and the full-screen quad both cost ~1.35 ns per pixel, the display copy (2D engine, no shader)
  ~0.67 ns including the clear. Whether the copies are ALU-bound or bandwidth-bound is not certain.

## Patches

- `99zzzzzq-sms-gx-switch-tev-ranges` (gx_shader.cpp genFS): value ranges per register and argument; `& 255` and
  clamps that cannot change a value are not written. Bit-identical. uam, XD 2218 programs:
  353408 -> 279803 instructions (-21 %; 1 stage -18 %, 3 stages -21 %, 4 stages -22 %). `SMS_GX_TEV_RANGES=0`: old.
- `99zzzzzr-sms-gx-switch-copy-program-per-mode` (gx_render.cpp copyEfb): one copy program per mode (u_mode as a
  constant): 324 -> 35-43 instructions, no branches. All modes built in rendererInit. Bit-identical.
  `SMS_GX_COPY_PER_MODE=0`: old.
- Both change shader sources of both games: the first start after the update recompiles everything (deko3d/uam on the
  console ~4-5 min for XD).

## Test

`games/tests/tevranges/run.sh [TREE]` (~1 min): all programs of both seeds old/new on host GL (llvmpipe), random
inputs with edge values, every output float equal; negative control (a clamp at 254) must be caught; the
copy programs of all 64 modes against the shared one. Not a gate test (needs host GL).

Citron is no good as a pixel comparison here: the hydro-lab run with `COLO_DETERMINISTIC=1` differs between two runs
of the same NRO (different camera position at the same frame number).

## Next candidates (not built)

- Drop `proj()` (division by z) for non-projective texgens: ~8 instructions per texture, but only nearly
  bit-identical (z from interpolation is not guaranteed to be exactly 1.0).
- Uniform expressions (`creg & 255`, c2 from konst) once on the CPU: ~3 % per program, changes the uniform layout.
- The indirect full-screen quad (117 instructions, integer matrix): the matrix product in float is exact.
