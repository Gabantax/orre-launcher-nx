# Particles of moves at 1x (COLO_NATIVE_FX)

As of 2026-12-21, Colosseum. Not tested on the console.

## Problem (measured)

Stadium battle, Flamethrower, build 9e715e30 (`c-r3b.log`), scale 1.5, GPU 460.8 MHz, handheld:

- GPU frame 19.65 ms. Of that, 6.75 ms in program #212: 64 blended batches of 18 indices each (the flame particles),
  6.78 M fragments, ~0.5 M per batch. This is fill rate, not the number of draws.
- Without the effect the stadium already sits at 9-10 ms GPU (batch with 2094 indices, 5-6 stages, 3-5.6 ms; four
  948x720 copies plus four full-screen quads ~3.3 ms). Those are not particles.

Phenac (`c-m2.profile.bin`, build 17:48, `syms-d8d0713c`): particles cost ~9-12 % of the samples on the game thread,
about 1.5-2 ms per frame. About half is simulation (`psInterpretParticle0`, `psInterpretParticles`, `particleSort`,
`getColorPrimEnv`), the other half is encoding (`psDispMain`, `psDispSub`, `psDispSubMakePolygon` and their share of
`__wrap_GXPC_Write32` and `publish`). This is compiled game code with linear loops. A native rewrite saves at most the
encoding, ~0.5-1 ms, so it was not built.

## Solution

Stage 3 of patch 99zzzz (`SMS_GX_FX_NATIVE=3`) draws large blended 3D draws into a layer at EFB size
(854x528) and then lays it over the image as `frame*T + C` (or `frame - C`). Until now it only existed together with
stages 1 and 2, which soften the whole image during heat shimmer, and then for every large blended draw.

`COLO_NATIVE_FX=1` turns on stage 3 only for the game's particle pass:

- Decomp patch `games/decomp-patches/9980-switch-particle-fx-scope.patch`: `psDispMain` calls `colo_fx_scope(1)` at the
  start and `colo_fx_scope(0)` at the end.
- `games/src/host/nativefx.cpp`: `colo_fx_scope` queues the marker on the GX thread's queue, in draw order
  (`gxt::post`, closes the pipe first). Without `COLO_NATIVE_FX` it returns at once and nothing is queued.
- Port patch `games/port-patches/99zzzzzo-sms-gx-switch-particle-fx-layer.patch` (gx_render.cpp): `gxFxScope` ends
  the open batch at each boundary, and at the end it closes the layer (`fxEnd`). `fx3Kind` allows stage 3 inside the
  pass, whatever `SMS_GX_FX_NATIVE` says. Outside it nothing changes.

What goes into the layer is still decided by 99zzzz: blended, 3D, no depth or EFB alpha writes, blend modes 0-2
(mode 3 reads the image and stays out). A layer opens on a draw covering at least `SMS_GX_FX_AREA`
(0.25) screens of area, smaller ones of the same kind join it afterwards.

## Image

With `COLO_NATIVE_FX` off: bit-identical, nothing is queued (`games/tests/nativefx/scope_test.cpp` tests
`nativefx.cpp` itself: off = no marker, on = 1 then 0 in order, directly without a GX thread).

On: not bit-identical. `games/tests/nativefx/fx_test.cpp` is a software model of 99zzzz's layer (not the
patched gx_render.cpp), old and new on the same 36 draws:

- without a particle draw: every byte equal
- layer at image size (scale 1): additive only or subtractive only identical, blended only at most 3 steps
  off. Mixed (additive saturates, then blended): up to 45, mean 0.78. The frame clamps between the
  draws, the layer only at the end.
- Scale 1.5: under the particles PSNR 36.5 dB, largest difference 64 (edges in front of the foreground, saturation),
  the rest of the image equal except for layer edges. 2.25x fewer fragments.

## Expectation and test

Flamethrower frame: 6.75 ms become ~3.0 ms, plus reading depth (~0.15 ms) and composite (~0.3 ms) per layer. So
about 3 ms less, 19.65 to ~16.5 ms GPU. That alone is not enough for 11 ms, the stadium's base load stays.

Test on the console (settings.txt, stadium, Flamethrower, A/B):

    COLO_NATIVE_FX=1
    SMS_GX_GPU_TIMES=1
    COLO_BOTTLENECK=1

In the log: `native fx: COLO_NATIVE_FX=1`, every 600 frames `fx native: ... blended draws in N effect layers` and
`fx native: ... particle passes`. Many layers per frame mean that other draws close the layer, and then each
composite costs extra. `large ones drawn as usual (first: ...)` names the reason for rejected draws.
