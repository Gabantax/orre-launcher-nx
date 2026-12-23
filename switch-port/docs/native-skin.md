# Native skin: draw Pokémon envelope models in one go (draft, "variant 2")

As of 2026-12-21. Pins: PC port `bcd34e4` (Colosseum and XD), decomp Colosseum `c2684d5`, XD `919b713`.
Line numbers refer to the built work tree with all of today's patches:
Colosseum `games/work/colosseum/tree/...`, XD `games/work/xd/tree/...`. The game sources live in
`build/mirror/src/hsd/` (Colosseum) and `build/xd-game/mirror/src/game/maximum/GSAPI/baselib/` (XD), sms_gx in
`ext/sms_gx/src/`. Lines shift with every patch: function names are always given too.

Goal: Gen 7 battle with pack models (`rules7-pokemon4-pokemon6-pokemon7.bin`, e.g. Lucario against Frogadier) at a
steady 60 fps at stock clocks. Today 44-57 fps, game thread 12-17 ms, GX thread 20-23 ms, ~540 draws, ~100k vertices.
Metrics: batches per frame (`SMS_GX_STATS`), ms per thread (`COLO_TASK_TIMES`, `COLO_PROFILE`), fps.

---

## 1. The current path

### 1.1 Game side (HSD, built the same way in both games)

`HSD_JObjDispAll` -> `HSD_JObjDispSub` -> per DObj `HSD_DObjDisp`:

| Step | Colosseum | XD |
| --- | --- | --- |
| `HSD_DObjDisp` | `dobj_exact_80198F7C.c:132` | `dobj.cpp:324` (before it already `colo_dobj_culled` from 999) |
| Material: `HSD_MObjSetCurrent` + `mobj->setup` (only without `RENDER_SHADOW` = `1<<26`) | `:136-139` | `:335-338` (constant `0x4000000`) |
| Loop `for p in dobj->pobj: p->disp(...)` | `:140-142` | `:339-341` |
| `mobj->unset`, `HSD_MObjSetCurrent(NULL)` | `:143-147` | `:342-345` |
| `DObjRelease` (frees MObj, all PObjs, AObj) | `:150` | `:348` |

So material, TEV, textures, the TObjs' texture matrices and channels are set **once per DObj before the PObj loop**.
The loop itself only sets cull mode, matrices, vertex format and calls the display list.

`HSD_PObjDisp` (Colosseum `pobj.c:1519`, XD `pobj.cpp:1434`):
1. `POBJ_HIDDEN` (`1 << 11` = `0x800`, Colosseum `pobj.c:42`, XD as a number) -> out.
2. Cull from `pobj->flags` (`POBJ_CULLFRONT` `1<<14`, `POBJ_CULLBACK` `1<<15`), both -> out; otherwise
   `HSD_StateSetCullMode` (cache in `state.c:254`, writes only on a change).
3. `setup_mtx` = `PObjSetupMtx` (C `:1483`, XD `:1415`) -> for envelope PObjs `SetupEnvelopeModelMtx`.
4. `PObjDispSimplePrimitive` (C `:1502`, XD `:522`): `setupArrayDesc` (GXSetArray per indexed attribute list, cached
   through `prev_vtxdesclist_array`), `setupVtxDesc` (GXClearVtxDesc/SetVtxDesc/SetVtxAttrFmt, cached through
   `prev_vtxdesc`), then `GXCallDisplayList(pobj->display, pobj->n_display << 5)`.

`SetupEnvelopeModelMtx` (Colosseum `pobj.c:1407-1481`, XD `pobj.cpp:1345-1413`):
- `jobj = HSD_JObjGetCurrent()`, `HSD_PObjClearMtxMark(NULL, HSD_MTX_ENVELOPE)`, `flags = GetSetupFlags(jobj)`
  (C `:1279`, XD `:464`: `SETUP_NORMAL` with JObj flag `0x80` LIGHTING, `SETUP_REFLECTION`/`SETUP_HIGHLIGHT` when a
  current TObj has a reflection/gradation/highlight texgen).
- `right = _HSD_mkEnvelopeModelNodeMtx(jobj, mtx)` (XD `displayfunc.cpp:339`): NULL when the JObj is the skeleton root,
  otherwise the inverse of the skeleton matrix times `jobj->mtx`.
- For slot `k = 0..9` of `pobj->u.envelope_list` (HSD_SList, each `data` an HSD_Envelope chain):
  - **one weight** (Colosseum `weight >= 1.0F`, XD `weight >= 1.0f - FLT_EPSILON`): `HSD_JObjSetupMatrix(J)`;
    `M = right ? J.mtx · J.envelopemtx : J.mtx` (careful: without `right` **without** envelopemtx).
  - **several**: `M = 0`; per link `HSD_JObjSetupMatrix(J)`, `tmp = J.mtx · J.envelopemtx`,
    `HSD_MtxScaledAdd(tmp, M, M, w)` = `M = tmp·w + M` (NEON in patch 119, `host/mtxneon.h:12`, fmul then fadd).
  - `if (right) M = M · right`; `T = vmtx · M`; `GXLoadPosMtxImm(T, 3k)`.
  - if `SETUP_NORMAL` (XD additionally only without `0x4000000`): `N = InverseTranspose(T)`, `GXLoadNrmMtxImm(N, 3k)`
    only with LIGHTING; with `SETUP_NORMAL_PROJECTION` also `GXLoadTexMtxImm(N, HSD_Index2TexMtx(k))`.
- Every vertex carries `GX_VA_PNMTXIDX` (direct, u8, value `3k`) and picks one of the 10 slots with it.

Pack model (median): 73 PObjs, ~690 slots, 271 distinct weight sets, 33-75 joints, <= 4 weights, UV only.
So per model and pass ~690 slot computations and ~1380 matrix loads (53 + 41 bytes of pipe each), ~2760 slots per frame
with 2 models and 2 passes.

Shadow pass: Colosseum `shadow.c:438-441` `HSD_JObjDispAll(..., RENDER_SHADOW)`, XD `GSmodel/shadow.cpp:645`
`modelShadowRender` (+ `HSD_ShadowRender`, model token waits patch 98, `COLO_SHADOW_WAIT` default 3). Same
`HSD_DObjDisp`, without material setup.

Differences Colosseum/XD in this code: threshold for "one weight"; XD leaves out normals in the shadow pass; XD already
has the frustum cull before the material (999, rigid PObjs only, envelope DObjs always pass there); XD reads fields of
the file structures through `GC_BES32`/`GC_PTR` (`include/game/gcdata.h`), Colosseum reads directly. In memory both are
all big-endian, pointers 32 bit (befix). Struct layout is the same (Colosseum `include/hsd/hsd_pobj.h:31`,
`hsd_jobj.h:116`; XD `include/hsd_ref/sysdolphin/baselib/pobj.h:19`, `jobj.h`):
- DObj: `next +4, mobj +8, pobj +0xC`
- PObj: `next +4, verts +8, flags +0xC (u16), n_display +0xE (u16), display +0x10, u +0x14, aobj +0x18`
- HSD_SList: `next +0, data +4`; HSD_Envelope: `next +0, jobj +4, weight +8 (f32)`
- JObj: `flags +0x14, mtx +0x44 (3x4 f32), envelopemtx +0x78 (pointer)`
- HSD_VtxDescList (24 bytes): `attr +0, attr_type +4, comp_cnt +8, comp_type +0xC, frac +0x10, stride +0x12, vertex +0x14`

### 1.2 How GX calls reach sms_gx

- The recompiled game calls `colo_GX*` (tools/link.py renames them). `host/gx_wrap.cpp:27-28` reads the matrix BE from
  game memory (`ldf`, NEON patch 123) and calls sms_gx `GXLoadPosMtxImm` and so on.
- These names are redirected with `--wrap` (`gx_gxthread.cpp`, macros `GXT_ASYNC/GXT_SYNC` `:420-450`): if the
  GX thread is on (`forward()`, `gx_gxthread.h:41-46`), the call is copied as a command and queued (`gxt::post`).
  Pipe bytes (`GXPC_Write8/16/32`, `:470-500`) go in order into the same queue through `gxt::pipeBytes` (`:241`).
- **XD records FIFOs** (`host/xd/gxfifo.c`, header comment lines 1-16): while the CPU FIFO is not the GP FIFO,
  `gxt::g_fifoRec` is set. API calls then run **on the game thread** and only encode bytes into the FIFO ring
  in game memory (`pipePut` with `s_redirect`, `gx_fifo.cpp:1898`, ring wrap there). Only `GXPC_FifoRun` copies the
  stretch into the GX queue (patch 129, `__wrap_GXPC_FifoRun`) and the GX thread plays it with `GXPC_FifoRunPlayback`.
  `GXCallDisplayList` makes a copy of the list along the way (`GXPC_DlSnapRecord`, handle with nibble `0xE` in the
  address field of the `0x40` command; `GXPC_DlSnapRefresh` finds the handles with `dlFindCall`, `gx_dlfind.h`).
- **Trap:** `alwaysQueued()` (`gx_gxthread.h:51-54`) always puts every `GXPC_*` name straight into the queue, even
  while XD records. A new command with a `GXPC_` name ended up in XD before the FIFO it belongs in.
- GX thread: `parse()` (`gx_fifo.cpp:1269-1398`) runs opcodes: CP `0x08`, XF `0x10`, indexed XF `0x20-0x38`,
  call `0x40`, BP `0x61`, primitives `0x80-0xBF`. Unknown opcode: in a whole stretch (`s_whole`, patch 99) the
  rest is dropped (`:1358-1375`). Incomplete commands: length in `*need` (`:1379-1396`).
- Display list cache (`gx_fifo.cpp:1434-1802`): `callDisplayListAt` decodes a list once into `DlRun`s
  (packed vertices + indices, format `fmt` with `VF_MTX` for a per-vertex matrix index), uploads them to the arena
  (`arenaUpload`, `ArenaRef`) and after that draws them with `appendArena` (`gx_render.cpp:1748`) without decoding again.
  `dlReusable` (`:1569`) checks VCD/VAT, `matA/matB` with `usesMtx`, array bases, write stamps, a hash every 30 frames.
- Batches: every XF matrix load into a used slot calls `mergeMatrixWrite` (`gx_render.cpp:3320`), which may do
  nothing with `VF_MTX` (`mergeAllowed` `:3259-3263`) -> `onStateChange` -> `flushBatch` (`:4352`). **Every envelope PObj
  is its own batch** with an XF block (2.9 KB, `:3870-3887`), program choice and GL draw.

### 1.3 Where the state lives in sms_gx

`gx_internal.h:79` `struct State g`: `bp[256]` (TEV, blend, Z, cull in GENMODE, alpha), `xfReg[]` (channels, texgens,
`MATIDX_A/B`, projection, viewport), `xfMem[]` (pos matrices words 0-255, normals from `0x400`, post-tex `0x500`,
lights `0x600`), `cpVcdLo/Hi`, `cpVatA/B/C[8]`, `arrayBase/arrayStride/arrayBigEndian[16]`. Shader key from this
state: `buildKey` (`gx_shader.cpp:86`), `struct ShaderKey` (`:41-49`, 468 bytes, in the seed and in
`cache/shader-keys.bin`). Uniform blocks: `XFBlock` binding 0, `GenBlock` 1, `MtxBlock` 2 (64 slots, patch 57),
`TexMtxBlock` 3 (`gx_shader.cpp:704-709`, `gx_render.cpp:3922-3935`). Vertex shader: `genVS` (`gx_shader.cpp:228`),
`pm < 64` reads XF, `pm >= 64` reads `mx[(pm-64)*6 ..]` (3 pos rows, 3 normal rows).

gldk (deko3d, patch 100): uniform buffers only (`gldk_objects.cpp:143-165` rejects other targets), block max 64 KiB
(`gldk_draw.cpp:151`), 14 bindings (`gldk_impl.h:30`), 16 vertex attributes of which 15 are used
(`gldk_impl.h:28`, `gx_shader.cpp:686-689`), no instancing, no SSBO. Consequence: **palette as a UBO in binding 4, no
new vertex attribute.**

---

## 2. The interface (binding)

### 2.1 Basic decisions

1. **Hook in `HSD_DObjDisp` after the material setup, before the PObj loop.** Material/TEV/light/textures/blend
   stay as today (the game still calls `mobj->setup`/`unset`), only the matrix and geometry part of the loop is
   replaced. Only there is `GetSetupFlags` correct (it reads the current TObjs).
2. **The host computes the palette, per envelope, in camera space:** `P_e = vmtx · (Σ w_i · B_i) · right`, where `B_i`
   is the form from 1.1 (mind the one-weight special case). The vertex shader reads **one** matrix per vertex, exactly
   as today (`mx` path). Reason: the vertex shader was the limit on the console once before (58j), with
   GPU blending of 4 joints it would be 12 instead of 6 vec4 loads per vertex. Host cost: ~300-400 envelopes per model and
   pass, each <= 4 blends plus 2 products, under 50 µs per model pass (NEON, game memory only read).
   Normals: `sign(det T) · cof(T)` (cofactor matrix of the 3x3 of `T`), same direction as InverseTranspose, no
   division; sms_gx normalises N anyway (`gx_shader.cpp:250`).
3. **The game brings the joint matrices up to date:** it still walks the live envelope chains and calls
   `HSD_JObjSetupMatrix` (lazy, checks the dirty flag), but computes nothing. The host then reads `J.mtx` and
   `*J.envelopemtx` directly (BE). This way the palette always uses the live joints.
4. **Mesh build without a second decoder:** the first time, the game draws the DObj the old way. Right after that
   the host sends a BUILD command; the GX thread takes the display list cache entries it just used
   (`DlEntry.runs`, already decoded with the real decoder) and builds the mesh from them. Same
   vertex data as the old path, no reading of foreign lists on the game thread.
5. **All commands go as pipe bytes** (opcode `0x50`), never as a `GXPC_*` call. That way in Colosseum they run in the
   GX queue and in XD in the recorded FIFO, at the right place. The palette is inline in the command:
   no lifetime outside the stream.
6. **Freeing only delayed:** FREE marks a mesh, the GX thread deletes it 3 displayed frames later. In XD a
   DObj can be freed while a FIFO with its draws has not been played yet.

### 2.2 Game -> host (package 1 implemented in `games/src/host/nativeskin.c`)

Declared on the game side with game types (Colosseum `pobj.c`, XD `pobj.cpp`; the XD baselib `.cpp` files are compiled
as C (`build.ninja` uflags `-x c -std=gnu99`), so `extern "C"` sits behind `#ifdef __cplusplus`; model:
`colo_dobj_culled` in XD-999), on the host side **with `gptr`** (model: patch 119 `__wrap_HSD_MtxScaledAdd(gptr, ...)`). The host reads through `G()`/`rd32`/`rdf32` or `colo_ldf4` and only
during the call; only `dobj` is stored, as the key. `vmtx` and `right` often live on the game's stack
(like `tmp` in `colo_GXLoadPosMtxImm`): read them only during the call, never keep them.

Host side (`nativeskin.c`), binding:

```c
int  colo_skin_mode(void);
u32  colo_skin_begin(gptr dobj, u32 flags);
void colo_skin_record(gptr dobj);
void colo_skin_palette(u32 handle, gptr vmtx, gptr right);   /* right 0 = NULL */
void colo_skin_draw(u32 handle, u32 first, u32 count);
void colo_skin_forget(gptr dobj);
```

Game side, with meaning:

```c
/* COLO_NATIVE_SKIN: 0 old path (default in the first cut), 1 native main pass only, 2 native with shadow pass,
 * 3 count only (old path, statistics). Read once. */
int  colo_skin_mode(void);

/* At the start of a DObj, after mobj->setup. flags: bit0 normals wanted (SETUP_NORMAL), bit1 shadow pass
 * (RENDER_SHADOW), bit2 JObj lighting (jobj->flags & 0x80). Result:
 *   0  old path
 *   1  old path, then call colo_skin_record(dobj) (mesh gets built)
 *   >1 native: handle for colo_skin_palette/colo_skin_draw */
u32  colo_skin_begin(HSD_DObj* dobj, u32 flags);

/* after the old loop of a recording frame (result 1): sends BUILD */
void colo_skin_record(HSD_DObj* dobj);

/* vmtx as HSD_DObjDisp gets it; right = _HSD_mkEnvelopeModelNodeMtx(...) or NULL. Computes the palette and
 * sends PALETTE. */
void colo_skin_palette(u32 handle, MtxPtr vmtx, MtxPtr right);

/* draws PObjs first .. first+count-1 (index in dobj->pobj) with the GX state just set */
void colo_skin_draw(u32 handle, u32 first, u32 count);

/* DObjRelease: entry gone, FREE for its mesh */
void colo_skin_forget(HSD_DObj* dobj);
```

Game side (new at the end of `pobj.c` or `pobj.cpp`, because `GetSetupFlags`, `PObjSetupMtx` and `HSD_PObjDisp` are
static or visible there):

```c
#ifdef COLO_SWITCH
/* 1: drawn (native), 0: take the old path; *rec = 1: call colo_skin_record after the old loop */
int colo_skin_dobj(HSD_DObj* dobj, Mtx vmtx, Mtx pmtx, u32 rendermode, int* rec)
{
    /* Game-side conditions, all PObjs: pobj_type == POBJ_ENVELOPE, aobj == NULL,
     * HSD_POBJ_METHOD(p)->disp == HSD_PObjDisp, ->setup_mtx == PObjSetupMtx, u.envelope_list != NULL,
     * no GX_VA_TEX0MTXIDX..TEX7MTXIDX in p->verts, at most 128 PObjs.
     * flags = GetSetupFlags(jobj[, rendermode]); SETUP_REFLECTION or SETUP_HIGHLIGHT -> 0. */
    /* h = colo_skin_begin(dobj, bits); 0 -> return 0; 1 -> *rec = 1, return 0 */
    /* for each PObj, each slot (up to 10), each link: HSD_JObjSetupMatrix(env->jobj) */
    /* HSD_PObjClearMtxMark(NULL, HSD_MTX_ENVELOPE); right = _HSD_mkEnvelopeModelNodeMtx(jobj, rmtx); */
    /* colo_skin_palette(h, vmtx, right); */
    /* Runs: consecutive PObjs without POBJ_HIDDEN and with the same cull mode (both cull bits: skipped,
     * splits the run). Per run HSD_StateSetCullMode(mode); colo_skin_draw(h, first, n); */
    return 1;
}
#endif
```

And in `HSD_DObjDisp` after `mobj->setup` (XD after the cull hook):

```c
#ifdef COLO_SWITCH
    {   int rec = 0;
        if (colo_skin_dobj(dobj, vmtx, pmtx, rendermode, &rec)) goto colo_unset;   /* (loop skipped) */
        for (p = dobj->pobj; p != NULL; p = p->next) HSD_POBJ_METHOD(p)->disp(p, vmtx, pmtx, rendermode);
        if (rec) colo_skin_record(dobj);
    }
colo_unset:
#else
    ... old loop ...
#endif
```

In `DObjRelease` as the first line `colo_skin_forget(dobj);`. The end condition of the state is then the same as
today: matrix mark cleared, cull cache = mode of the last drawn PObj, `prev_vtxdesc*` unchanged (the
native draw changes no CP/XF state in sms_gx, see 2.4).

### 2.3 Host side of the game (`nativeskin.c`): cache, validity, palette

Entry per DObj (table 2048, hash over the DObj address like `colo_box_of` in XD-999), game thread only:

```c
typedef struct {
    gptr dobj;
    u32 mesh;                 /* GXSkin id, 0 none */
    u8  state;                /* 0 new, 1 BUILD in flight, 2 ready, 3 rejected (with reason), 4 build failed */
    u8  tries; u16 npobj;
    u32 retry_frame;          /* (failed: next try after 300 retraces, at most 3 tries) */
    u32 present[4];           /* PObjs the mesh has (bitmask, reported by the GX thread) */
    struct { gptr pobj, display, verts, envl, pos; u16 n_display, flags; u32 dl0, dl1, pos0; gptr env0_jobj; } p[128];
    u16 nenv, njoint;
    struct { u8 n, single; u16 joint[4]; f32 w[4]; } env[512];   /* distinct weight sets */
    gptr joint[128];
    struct { u16 pobj; u8 slot; } rep[512];   /* where each set lives (for reading the live chain) */
    u16 slot_env[128][10];    /* PObj, slot -> set */
} SkinEntry;
```

- **Key:** DObj address. **Validity on every call** (XD-999 `colo_box_same` as the model): chain
  `dobj->pobj..next` the same length and the same addresses; per PObj `display`, `n_display`, `verts`, `u.envelope_list`,
  `flags & ~0x800` (hidden is ignored), first and last word of the list, address and first word of the
  position array, `jobj` of the first link of slot 0. Costs ~8 BE loads per PObj.
- **Once per game frame (implemented):** `colo_skin_frame()` counts up a frame epoch. A DObj that was already fully
  checked in this epoch and in the same retrace, and whose first PObj (`dobj->pobj`) is still the same,
  skips `same()` (counter "checks kept"). Safe, because main and shadow pass are layers of the same GSgfx render
  (XD `GSmodel.cpp` `_modelRender` -> `modelShadowRender`, Colosseum `modelShadowRender__FP10GSgfxLayer`): between the
  passes no game logic, no loading, no freeing runs. Without the hook (`colo_skin_frame` never called) every
  call is fully checked as before. `same()` compares `env0_jobj` only when no envelope chain is stored (otherwise
  the slot compare covers it).
- **Round-robin full check (XD only, `COLO_XD`, implemented as `rr_same`):** per full check one PObj completely: FNV over the
  whole list and the vertex descriptors against the value stored at build time. Catches XD lists that are
  rewritten at the same address (the XD flicker issue). With the frame rule it runs once per DObj and frame, so
  one PObj per DObj and frame. Colosseum does not need it (no list reuse seen).
- **When computing the palette** the host reads the live chain at `rep[]` for each set and compares weights and
  joints with `env[]`: mismatch -> entry gone (FREE), and this frame still does not draw natively: so `colo_skin_begin`
  already checks the weights itself and returns 0 (see order below).
- Any mismatch: send FREE, entry back to "new" (next call rebuilds). Count the reason (statistics).
- XD frees whole heaps without `DObjRelease`: the release hook is a shortcut, **the check is the safeguard**.
  Remaining risk: a new model with exactly the same bytes at exactly the same addresses with other joints is caught through
  `env0_jobj`; with the same joint addresses it is the same model.

Flow of `colo_skin_begin`:
1. `mode == 0` or shadow pass with `mode != 2` -> 0. `GXSkin_CanEmit()` false -> 0 (also while XD records a
   FIFO: that is why XD stays on the old path in modes 1 and 2 today).
2. Look up the entry; check validity; invalid -> FREE, new.
3. "new": read envelope chains, make sets distinct (key: sorted (jobj, weight bits)), check limits
   (<= 4 links, <= 512 sets, <= 128 joints, weights finite, `envelopemtx != 0`); violated -> state 3, 0.
   Otherwise `mesh = GXSkin_MeshNew()` (0 = full -> 0), state 1, **return 1** (recording frame).
4. state 1: read `GXSkin_MeshState(mesh)`: not done yet -> 0; failed -> state 4, FREE; done ->
   take over `present[]`, state 2.
5. state 2: are all PObjs visible now in `present`? no -> rebuild (return 1). Yes -> handle.

Palette (`colo_skin_palette`), per set `e`, joint matrices read once per joint (`J.mtx`, `JE = J.mtx · E`):
- `single` and `right == NULL`: `B = J.mtx`; `single` with `right`: `B = JE · right`;
  otherwise `B = (Σ w_i · JE_i)` in chain order (`M = JE·w + M`, fmul then fadd like mtxneon), then `· right`
  if present. `single` = Colosseum `w >= 1.0F`, XD (`COLO_XD`) `w >= 1.0f - FLT_EPSILON`.
- `T = vmtx · B`; palette rows `T[0..2]` (vec4) and `n[0..2] = sign(det)·cof(T)` as vec4 with w = 0.
  Layout the same as the `s_mtxSlots` slot (`gx_render.cpp:3247`): 24 floats, 96 bytes per set, native float.
- Without bit0 (no normals): write the normal rows anyway (cheap, the shader reads them, lighting is off then).

Statistics every 10 s (`colo_log`): DObjs native/old per retrace, rejection reasons, meshes built/failed/free,
palette bytes per frame, host time. Since 2026-12-21 every call of begin and palette is timed (ticks summed,
no longer 1 of 64) and, with the frame hook, printed per game frame, otherwise per retrace:
`native skin: a game frame (N frames, M retraces): ... host X ms a game frame (begin, palette; checks kept a of b,
joints read c of d, sets kept e of f)`. This is the trace the first cut is measured by.

Faster palette (2026-12-21): `concat` and `scaled_add` on aarch64 with NEON in the same order as
`host/mtx.c`/`mtxneon.h` (Concat ((B0·a0+B1·a1)+B2·a2)+(0,0,0,a3), ScaledAdd fmul then fadd), all
`-ffp-contract=off`: bit-identical to the old path (tested under qemu). Joint matrices once per joint per frame
(cache `s_jc`, a hit only with the same joint, the same `envelopemtx` and the same raw bits of the matrix: a joint moved
between the passes is recomputed). `B` per set stays stored per DObj (`e->bc`) and stays valid as long as
no involved joint was recomputed and the right matrix is bit-identical; only `T = vmtx · B` is recomputed in the shadow
pass.

### 2.4 Host -> sms_gx (package 2 implemented, header `games/src/ext/sms_gx/src/gx_skin.h`)

This header is the contract. Package 2 creates it on day one exactly like this, package 1 includes it
(`#include "../ext/sms_gx/src/gx_skin.h"`). No `GXPC_` names (see 1.2 trap), no `__wrap_`: the functions
run on the game thread and write pipe bytes.

```c
/* gx_skin.h: native drawing of skinned models (port, Switch). Everything here on the game's thread. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { GXSKIN_MAX_ENV = 512, GXSKIN_MAX_POBJ = 128, GXSKIN_SLOTS = 10, GXSKIN_ENV_FLOATS = 24 };
enum { GXSKIN_FREE = 0, GXSKIN_PENDING = 1, GXSKIN_READY = 2, GXSKIN_FAILED = 3 };

typedef struct {
    uint32_t dl_phys;                       /* ptrToPhys(G(pobj->display)): as the 0x40 command carries it; the GX thread
                                               takes physToPtr(dl_phys) (gx_fifo.cpp:151, masks 0x3FFFFFFF) as the
                                               DL cache key, the same pointer that callDisplayListAt uses in Colosseum
                                               (list) and in the XD snapshot path (physToPtr(h.phys)) */
    uint32_t dl_size;                       /* n_display << 5 */
    uint16_t slot_env[GXSKIN_SLOTS];        /* vertex matrix index 3k -> set; 0xFFFF unused */
} GXSkinPObj;

int      GXSkin_CanEmit(void);              /* 0: SMS_GX_SKIN=0, renderer not ready, a display list is being recorded */
uint32_t GXSkin_MeshNew(void);              /* free id (generation << 16 | slot), state PENDING; 0: none free */
uint32_t GXSkin_MeshState(uint32_t id, uint32_t present[4]);   /* state; on READY the mask of the built PObjs */
void     GXSkin_Build(uint32_t id, uint32_t npobj, const GXSkinPObj* p);
/* sets first_env .. first_env+nenv-1 (24 floats each); split internally into pieces of at most 40 sets (3840 bytes),
 * each its own PALETTE command */
void     GXSkin_Palette(uint32_t id, uint32_t first_env, uint32_t nenv, const float* rows);
void     GXSkin_Draw(uint32_t id, uint32_t first, uint32_t count);
void     GXSkin_Free(uint32_t id);
#ifdef __cplusplus
}
#endif
```

Stream format (opcode `0x50`, not used by any other GX command):

```
0x50 | sub u8 | 0 u8 | 0 u8 | len BE32 (bytes after this 8-byte header, multiple of 4) | payload (native endian)
sub 1 BUILD   id u32, npobj u32, npobj * GXSkinPObj (28 bytes, padded to 32)
sub 2 PALETTE id u32, first_env u16, nenv u16 (<= 40), nenv * 24 f32   (one piece; command <= 3856 bytes)
sub 3 DRAW    id u32, first u16, count u16
sub 4 FREE    id u32
```

Writing (`gx_skin.cpp`, game thread): `gxt::forwardPipe()` -> `gxt::pipeBytes`, otherwise `gx::pipeWrite` (FIFO ring in
XD, or immediate parsing without a GX thread). If a command no longer fits before `s_ringEnd`, first pad up to the ring end with
`0x00` (NOP), so that no command is split across the wrap (new accessor in `gx_fifo.cpp`).
`GXSkin_CanEmit` needs a game-thread flag for `GXBeginDisplayList`/`GXEndDisplayList` (in their wrappers in
`gx_gxthread.cpp`, the recording itself runs on the GX thread).

GX thread (`gx_skin.cpp`, called from `parse()`):
- **Registry:** 1024 slots, `std::atomic<uint32_t> state[]` (generation, state) and `present[][4]`, written by the GX thread
  (release), read by the game thread (acquire). Mesh data belongs to the GX thread only.
- **BUILD:** per PObj `dlLookup(physToPtr(dl_phys))` (new narrow export from `gx_fifo.cpp`, e.g.
  `bool dlEntryRuns(const void* key, uint32_t size, void (*cb)(void*, const DlRun&), void*)`). The entry must be valid,
  not `stateOnly`, the same size, all runs `PRIM_TRIS` with `VF_MTX`, otherwise this PObj is missing from `present`.
  Copy the runs (do not reference them: the entry is re-recorded later), map byte 0 of the matrix indices (`3k`,
  `readMtx` `gx_fifo.cpp:848`) through `slot_env` to a set, write it into **bytes 9-10** (u16 LE); keep bytes 1-8
  (texture matrix indices from the entry's `matA/matB`) and store `matA/matB` on the mesh. Then
  publish `present`, state READY (or FAILED if no PObj came). A second BUILD on a READY mesh (co-op replay)
  is ignored.
- **PALETTE:** on the first piece of a palette (`first_env == 0`): if the open batch is a skin batch,
  `flushBatch()`, then `s_skinPalId = id`, `s_skinPalN = 0`. Each piece: rows to `s_skinPal + first_env * 24`
  (static, 512 x 96 bytes), `s_skinPalN = max(s_skinPalN, first_env + nenv)`. Piece with a foreign id: drop, log.
- **DRAW:** get the mesh (check generation, wrong id: log once, draw nothing); `id != s_skinPalId` -> log,
  nothing. If the texture matrix fields of `MATIDX_A/B` differ from the mesh: reset bytes 1-8 of all vertices, upload
  again. Per PObj in the range and run: check the arena generation, otherwise `arenaUpload` (like the DL cache,
  `gx_fifo.cpp:1703-1710`), then `appendArena(PRIM_TRIS, run.fmt | VF_SKIN, ...)`. Without an arena `appendDecoded`.
  **No** writes to `g.cp*`, `arrayBase`, `xfMem`, `xfReg`.
- **FREE:** mark the mesh as "free from frame `g_displayFrames + 3`"; delete it at the frame end, then state FREE.

Batch and shader (port patch, package 2):
- `gx_internal.h`: `VF_SKIN = 1u << 13` (together with `VF_MTX`; `vtxFmtLayout` ignores the bit, layout the same).
  Check that no code packs `fmt` into 13 bits.
- `flushBatch` (`gx_render.cpp:3842-3935`): with `s_bfmt & VF_SKIN`, like `mtxPiece`, a `skinPiece` with
  `s_skinPalN * 96` bytes, `glBindBufferRange(GL_UNIFORM_BUFFER, 4, ..., min(48 KiB, s_stream.size - at))`,
  `worst += 48 KiB + s_uboAlign`. The XF block stays clean (no more matrix loads): it is not rewritten.
- Batch merging: `mergeAllowed` already excludes `VF_MTX`.
- CPU readers of batch vertices that compute `xfMem[(s_bfmt & VF_MTX) ? (vx[l.mtx] & 63) : defIdx]` must
  skip skin batches: `gx_render.cpp:2749` (`screenExtent`), `:2975` (`extendLinesToSides`), `:3084` and `:3134`
  (`extendToSides`), `:3416` (`fx3Area`, for skin area 0 = no effect; matters with `SMS_GX_FX_NATIVE=3` and
  translucent model parts), `:4105` (`extendSheet`). Also check `gx_gputime.cpp` (debug only).
- Shader key: **no new field** (`gx_shader.cpp:830/1080` would otherwise reject every seed file, 1768/2213
  keys). Instead `k.dualTex` bit 1 (`buildKey` sets `|= 2` with `VF_SKIN`, the caller passes the flag through);
  switch the two readers `gx_shader.cpp:95` and `:355` to `& 1`. `kShaderKeyLayout` stays 1, old keys stay valid.
- `genVS`: with `k.dualTex & 2` additionally `layout(std140) uniform SkinBlock { vec4 sk[3072]; };` and

  ```glsl
  int e = int((a_mtx.z >> 8) & 0xFFFFu) * 6;
  vpos = vec3(dot(sk[e], p), dot(sk[e + 1], p), dot(sk[e + 2], p));
  N = vec3(dot(sk[e + 3].xyz, a_nrm), dot(sk[e + 4].xyz, a_nrm), dot(sk[e + 5].xyz, a_nrm));
  ```

  instead of the `pm` branch. Texgens still read their matrix indices from `a_mtx.x >> 8 ...` (bytes 1-8).
  Program link: `glGetUniformBlockIndex(p, "SkinBlock")` -> `glUniformBlockBinding(p, blk, 4)` next to `:704-709`.
- **Generic programs** (`gx_shader_generic.inc`, `SMS_GX_GENERIC_SHADERS=1` and `SMS_GX_GENERIC_FALLBACK=1`,
  both default off): their vertex shader is fixed and reads `a_mtx.x` as an XF index (`gx_shader_generic.inc:33`); a
  skin batch with it would give torn geometry. In `shaderForCurrentState` (`gx_shader.cpp:1788-1833`) skip both
  generic branches for skin keys (fallback: leave the draw out like with `SMS_GX_ASYNC_SHADERS` until the program is
  there), and `GXSkin_CanEmit` returns 0 while `SMS_GX_GENERIC_SHADERS=1` holds.
- `parse()`: opcode `0x50` (length `8 + be32(p + 4)`), also in the `need` branch (`:1379-1396`). `dlCompileState` already
  rejects it (unknown -> false), which is correct: it should never be in a display list.
- `CMakeLists.txt` (`ext/sms_gx/CMakeLists.txt:89-93`): `gx_skin.cpp` in the `__SWITCH__` block.

Batching result: one GL draw per (DObj, cull run, vertex format) instead of one per PObj.

---

## 3. Split for two developers

The boundary is `gx_skin.h`: package 1 knows HSD and game memory, package 2 knows sms_gx. No file belongs to both.

**Package 1: game side and host bridge**
- `games/decomp-patches/49-switch-native-skin.patch` (Colosseum): `src/hsd/pobj.c` (`colo_skin_dobj` at the end),
  `src/hsd/dobj_exact_80198F7C.c` (`HSD_DObjDisp`, `DObjRelease`). No other series patch touches the two
  files (checked).
- `games/decomp-patches-xd/9990-switch-native-skin.patch` (XD): `baselib/pobj.cpp`, `baselib/dobj.cpp`. Name with the number
  9990: `decomp_patch.py` sorts by number, then name (`order()`), so it comes after `999-switch-dobj-frustum-cull`,
  which changes the same file ("99d" would come before and break 999).
- To do: edit `build/mirror/...`, `COLO_PORT=<tree> DECOMP=<deps/...> python3 tools/decomp_patch.py save NAME`,
  move the patch to `games/decomp-patches*/`, `# why` header. Guard `#ifdef COLO_SWITCH` (cflags.py:73 sets it
  for both games).
- `games/src/host/nativeskin.c` (new, Switch-only, both games; `tools/link.py:93` takes `host/*.c` by glob):
  everything from 2.2/2.3. XD difference through `COLO_XD`.
- Tests `games/tests/skin/host/` (see below).

**Package 2: sms_gx**
- `games/src/ext/sms_gx/src/gx_skin.h` (contract, day 1), `gx_skin.cpp` (emit, registry, BUILD/PALETTE/DRAW/FREE).
- `games/port-patches/156-sms-gx-switch-native-skin.patch`: `ext/sms_gx/CMakeLists.txt`, `src/gx_fifo.cpp`
  (opcode, `need`, DL cache export, ring accessor), `src/gx_render.cpp` (skin palette in the flush, CPU readers),
  `src/gx_shader.cpp` (key bit, SkinBlock, VS), `src/gx_internal.h` (`VF_SKIN`, declarations),
  `src/gx_gxthread.cpp` (flag for display list recording). Check with `COLO_STRICT_PATCHES=1 ./setup.sh build`.
- Tests `games/tests/skin/gx/`.

**Test package (each side its own part, gate < 2 s, ASan/UBSan, model: `games/tests/opt/run.sh`)**
- `tests/skin/host/palette_test.c` (package 1): palette from `nativeskin.c` against a literal transcription of
  `SetupEnvelopeModelMtx` of both games, on random skeletons in a simulated BE memory. Cases: one
  weight with/without `right`, XD threshold `1 - FLT_EPSILON` against `0.99999994`, negative determinant, 4 weights.
  Bound: relative 1e-5 for positions, normal direction cos >= 0.99999. NEON part in the aarch64 container like
  `mtxneon_test.c`.
- `tests/skin/host/validity_test.c` (package 1): the entry detects changed list words, pointers, envelope joints,
  "freed and reused with the same bytes, other joints"; the hidden bit changes nothing.
- `tests/skin/gx/stream_test.cpp` (package 2, taken from the patched tree like `pipering_test.py`): every command parsed at
  every split point (`need` lengths); NOP padding at the ring end; a palette float `7.0f` (`0x40E00000`)
  makes no DL snapshot; an unknown sub-type is skipped, not the rest of the stretch.
- `tests/skin/gx/mesh_test.cpp` (package 2): BUILD from a `DlEntry` with 2 runs: bytes 9-10 = set, bytes 1-8
  unchanged; missing entry -> PObj not in `present`; rebake on changed `MATIDX`.
- Citron A/B (smoke, not a substitute for HW): `COLO_DETERMINISTIC=1`, the same battle with `COLO_NATIVE_SKIN=0` and `=1`, compare
  images (expected: at most rounding differences, max. 2 steps per channel at edges), as with patch 57.

---

## 4. First cut

Colosseum, main pass only, `COLO_NATIVE_SKIN=1` in `settings.txt`, default 0 = old path (nothing changes for the
player until the console confirms it). XD patch and shadow pass after that.

0. **Measure first** (console, stock clocks, Lucario against Frogadier, handheld): `COLO_PROFILE=1`,
   `COLO_TASK_TIMES=1`, `SMS_GX_STATS=600`. With `COLO_NATIVE_SKIN=3`, `nativeskin.c` counts DObjs, PObjs, sets per
   pack model and rejection reasons, without changing anything. **Open assumption this must settle first: how many
   DObjs does a pack model have?** The converter (`scripts/3ds2pkx/convert.py` in the fork, `_draw_order` `:561`) makes
   parts from 3DS submeshes with one material each, weighted parts hang on the root joint; visibility goes through
   material alpha, not through `POBJ_HIDDEN` (`is_hidden=False` `:2166`, `:2815`). Expectation from that: one DObj per
   submesh, roughly 5-20 per model, so ~4-15 PObjs per DObj. Not checked how the addon (compose) forms DObjs:
   step 0 counts it. If every PObj had its own DObj, almost nothing of the GX/GL gain would remain, then plan B (5.12).
1. Package 1: Colosseum patch + `nativeskin.c` (modes 0, 1, 3). Package 2: everything from 2.4 (XD path built too, but
   not used yet).
2. Measurable on the console:
   - The log line `native skin:` shows natively drawn DObjs per retrace > 0 and build errors 0.
   - `SMS_GX_STATS` batches per frame: expected about -105 to -135 (2 models x ~73 PObjs in the main pass -> 5-20 DObjs
     per model).
   - GX thread ms and game thread ms in `COLO_TASK_TIMES`/profile against step 0.
   - No new `unknown FIFO opcode` and no `display list` error in the log.
   - Image: the player's view on the console the same (light, textures, see-through parts, cull).
3. After that: mode 2 (shadow), then XD patch 9990 (FIFO check: `unknown FIFO opcode` counter 0, Gateon/battle),
   then default 2 and new seeds (see 5.8). As of 2026-12-21: mode 2 and 9990 written and tested locally,
   see section 7.

---

## 5. Risks and open questions

1. **DL cache as the mesh source.** BUILD needs valid entries in the same frame. Fails when `SMS_GX_DL_CACHE=0`,
   the cache goes over 96 MiB and drops everything (`gx_fifo.cpp:1727`), an entry currently has `skip`, or a
   PObj was hidden. Result: old path, new try after 300 retraces, at most 3 times. No image error, just no
   gain. To be measured through the statistics.
2. **Hidden PObjs.** A PObj that was hidden in the recording frame is missing from the mesh (`present`). When it becomes visible,
   the host rebuilds. Rare with pack models: the converter hides through material alpha (see 4.0); for disc
   and HD models unknown.
3. **Rounding.** Host palette and game maths round differently (FMA/order, byteswap code). If native and old DObjs mix
   in one model, seams can flicker at subpixel level. Remedy, if visible: the host reproduces exactly the game's
   order (PSMTXConcat, fmul+fadd), test 3 measures the distance.
4. **XD FIFO.** Palette inline: ~300-400 sets x 96 bytes = ~30-40 KB per model and pass, today ~65 KB XF loads:
   fewer bytes. Check FIFO overflow (`gxfifo.c` logs "overflowed") in the test; the ring size of XD's
   layer FIFOs has not been looked up. Commands never cross the ring end (NOP padding); because PALETTE goes in pieces of
   <= 3856 bytes, this wastes at most that much per wrap. `GXPC_DlSnapRefresh` scans palette bytes for `0x40 0xEx`: false hits are rejected by
   `snapPendingAt`, as with matrix data today.
5. **Use-after-free (XD).** Mesh data lives with the GX thread as a copy, not in game memory; freeing delayed by 3 frames;
   validity per call (2.3). The old wound (patches 79/97/99: lists that XD overwrites) does not affect
   pack model lists as far as we know today; otherwise the round-robin check catches it after at most ~0.6 s.
6. **CPU vertex readers** (2.4 list). If one misses `VF_SKIN`, it computes with wrong matrices: wrong
   widescreen extent or wrong FX native path. When unsure, "skin -> not responsible" there.
7. **Texture matrices.** Per-vertex `TEXnMTXIDX` and reflection/highlight texgens -> old path (the game side checks). UV
   animation through `TObj` texture matrices stays correct, because the matrices stay in XF and only the indices
   (bytes 1-8) are baked (rebake on change).
8. **Shader keys.** Skin programs are new: the first battle compiles them (uam 108-140 ms per program, with 10-30
   programs a 1-4 s stutter at battle start). Remedy: a showcase run in Citron with `COLO_NATIVE_SKIN=2`
   (showcase script outside the repo) and merging the seeds (`shader-seed.py`).
9. **Arena space.** Meshes (~1-1.5 MB per model) share the arena with the DL cache. On an arena restart they are
   uploaded again (like DlRuns). The old DL entries of the pack PObjs go stale instead.
10. **First draw.** BUILD costs ~1 ms once per model on the GX thread (copy + mapping of ~25k vertices), in the
    frame of the switch-in.
11. **Render mode special cases** that only measurement shows: billboard JObjs, JObjs with `JOBJ_SPECULAR`
    (`HSD_LObjSetupSpecularInit` runs before the DObj, unchanged), split-screen replay (`GXPC_SetReplay`: commands
    run twice; the second BUILD is ignored, palette/draw are repeatable).
12. **If variant 2 does not hold up**:
    - If BUILD from the DL cache is unreliable: building the mesh with a decoder of its own is the alternative,
      pointing to `launcher/src/host/model/dexhsd.c` (reads the same HSD lists), but with a parity risk for
      colour formats and normal frac.
    - If the batch gain does not appear (e.g. one DObj per PObj): **plan B, game/host only:** replace `SetupEnvelopeModelMtx`
      with a host call that computes all 10 slots with NEON and writes them as **two** XF commands
      (pos 120 words from 0, normals 90 from `0x400`) instead of 20, joint matrices once per model and pass. Gain: game
      thread and parse time, no renderer rework, but still one batch per PObj.
    - Rejected: merging across PObjs in the renderer with rewriting the vertex indices every frame (no arena any more,
      a CPU copy every frame).

---

## 6. Expected gain (estimate, the measurement in steps 0 and 2 decides)

Assumption: 2 pack models x ~73 PObjs x 2 passes = ~290 of the ~540 draws per frame; after variant 2 one draw per DObj and
cull run, with 5-20 DObjs per model that is ~20-80 skin draws (main pass alone: half of that).

| Thread | today (Pokémon share, estimated) | after | Reason |
| --- | --- | --- | --- |
| Game | 2.5-4 ms (Colosseum), XD more | -2 to -3.5 ms | ~2760 slot computations per frame (Concat, ScaledAdd, InverseTranspose in byteswap code, 2 matrix loads each through `ldf` and the queue) go away; in exchange ~4 x 50 µs palette and ~4 x 10 µs envelope walk. XD in addition: no DL snapshot copies (`GXPC_DlSnapRecord`) and fewer FIFO bytes for `GXPC_DlSnapRefresh` to scan (that area was once 13 % of the game thread). |
| GX | 6-9 ms | -5 to -8 ms | per PObj today: parse ~20 XF commands (`writeXF`, `mergeMatrixWrite`), CP writes for VCD/VAT/arrays, `dlLookup`+`dlReusable` (stamps, a hash of the list and arrays every 30 frames), `flushBatch` with a 2.9 KB XF block and program choice. After: per DObj one palette copy (~4-10 KB) and one flush. |
| GL | 2-4 ms | -2 to -3.5 ms | ~280 fewer draws, XF UBO binds and program switches in the gldk command buffer. |
| GPU | unchanged in vertex work | 0 to -1 ms | same vertex count, same cost per vertex (one matrix, as today); fewer draws and UBO switches. Check with `SMS_GX_GPU_TIMES=1`. |

That would put the GX thread at ~13-16 ms and the game thread at ~9-14 ms: 60 fps in battle become possible, but are
not certain as long as the Pokémon share of today's 20-23 ms is not measured (step 0). The biggest uncertainty
is the DObj count per pack model.

---

## 7. State as of 2026-12-21 and console result

**Modes** (`COLO_NATIVE_SKIN`, default 0 = old path):
- 1: main pass native, shadow pass old.
- 2: main and shadow pass native (`RENDER_SHADOW` = `1<<26`). In the shadow pass the game sets the camera matrix
  of the shadow CObj (`fn_80197784`); the host gets bit1 = shadow and computes the palette with this `vmtx`. XD
  skips normals and texture matrices in the shadow pass: the hook passes no normals there and does not reject TEXGEN.
  The `SETUP_NORMAL_PROJECTION` rejection stays in the shadow pass too.
- 3: count only, change nothing.

**XD** (`games/decomp-patches-xd/9990-switch-native-skin.patch`): hook in `dobj.cpp` after `mobj->setup` behind
`#ifdef COLO_SWITCH` (otherwise the old loop), `colo_skin_forget` in `DObjRelease`, view struct at the end of
`pobj.cpp`. While XD records a FIFO, `GXSkin_CanEmit` returns 0: XD still draws the old way in modes 1 and 2 today.
For XD, validity also includes the round-robin check `rr_same` (2.2).

**Console, Colosseum mode 1** (Gen 7 battle, handheld): GX thread 20 -> 7 ms per frame. The frame still stays at
~22 ms, because the battle runs at battle speed 1.5x.

**Battle speed finding:** at 1.5x the game clock ticks every 11.1 ms (16.7 / 1.5). For 60 fps the game work of one
game frame must stay under ~11 ms; today it is 12-14 ms. So the GX thread is no longer the limit, the
game thread is. Before the 2026-12-21 rework the native path cost 0.54-0.65 ms of host time per retrace (begin/same
0.34-0.45, palette 0.2; extrapolated from 1 of 64 calls), twice that in mode 2.

**Rework 2026-12-21 against these costs** (image unchanged in all modes):
- `same()` once per DObj and game frame (2.2), the shadow pass uses the main pass's result.
- Palette with NEON, bit-identical; joint matrices once per joint per frame; `B` per set kept across the passes (2.3).
- Host time: every call timed, log line per game frame.
- **Requirement:** `colo_skin_frame()` must be called once per game frame, at the start of `sdk.c`
  `colo_frame_wait_mode` (next to `colo_bn_frame`, both games pass through there once per frame) as a port patch.
  Without the hook everything stays correct, but nothing is kept between the calls: no gain.

Console numbers of the rework: not measured yet. To read in the log line: "checks kept" (mode 2 expects about
half), "joints read", "sets kept" and the host ms per game frame.

Tests: `sh games/tests/skin/host/run.sh` (x86 with ASan/UBSan, aarch64 under qemu; `SKIN_NO_A64=1` without qemu):
palette bit-identical against the old path in both games, and mode 2 over several frames with joints moved between
the passes and a changed right matrix; validity with heap reuse (PROT_NONE), lists changed in place
(XD catches it, Colosseum does not), frame rule (next frame, next retrace, a different first PObj force
the check).

**Second rework 2026-12-21 (profile mode 2, Phenac battle, old state: nativeskin 2.66 ms per frame, of which `same`
1.35, mostly `slots_same` at ~22 µs per call, `colo_skin_dobj` 0.40, concat 0.30, palette 0.29, unfit 0.12,
put_set 0.11). Target under 1 ms.**
- Frame hook as port patch `games/port-patches/157-host-switch-native-skin-frame.patch` (sdk.c
  `colo_frame_wait_mode`, Switch only).
- `same()` checks every PObj cheaply (pointers, list words, positions, first joint of the first slot) and only
  **one PObj completely per full check** (`slots_same`, cursor `rs`). Safe, because a PObj's envelope chains are only
  written at load time (Colosseum `pobj.c` `loadEnvelopeDesc`/`resolveEnvelope` from `HSD_JObjLoadJoint`, XD
  `pobj.cpp` the same) and freed with it: the chains of a live PObj never change. The round-robin walk is there for the
  case where a PObj freed without `DObjRelease` reappears at the same place; until it finds it (at most
  npobj frames) the palette only reads joints in mapped memory (`mapped()` for `envelopemtx`).
- For `HSD_JObjSetupMatrix` the game no longer walks all links of all slots (a second walk through the same
  scattered blocks), but takes the joints from the host, each once (`colo_skin_njoint`, `colo_skin_joint`).
  Equivalent: a joint set up once is clean, the matrix depends only on the tree, not on the order.
  A joint whose first word (HSD class) is no longer the one from the analysis is skipped (no writes into
  foreign memory) and the DObj is looked at again on the next call.
- In the shadow pass `colo_skin_fit_kept` takes over the `colo_skin_unfit` check of the main pass of the same frame.
- Tests: changes deep in the slots are found within 3 calls, the first joint of every PObj at once;
  joint list (order, once per joint, class change), `fit_kept` only in the same frame and retrace.

**Third rework 2026-12-21 (palette; profile mode 2, Phenac battle: `colo_skin_palette` 2.3 % of the game thread, log
"sets kept 174 of 1806").**
- Finding: the joint table had one place per joint (1024 places, ~300 joints per frame). If a joint shares its
  place with another one, that one evicts it between the passes; a DObj with ~30 joints almost always had an
  evicted one, and the second pass recomputed all sets. Test with unevenly spread joints (as on the heap):
  old state kept 4 of 746 sets, the same pattern as on the console.
- Now open addressing within the frame (2048 places, up to 32 probes): an entry with an older key is
  free, nothing is evicted within the current frame. A joint without a free place is computed only for the call
  ("past the table" in the log line). The palette takes pointers to the entries instead of copies.
- Normal rows (cofactors) on AArch64 with NEON, product by product like the scalar formula; position rows are
  computed directly into the palette (no copy).
- Result in the test (8 models, main and shadow pass): second pass kept 746 of 746 sets and all joints;
  x86 measurement of the palette 138 -> 97 µs per frame. Console number still open: in the log line "sets kept" (expected about
  half) and "palette" ms.
- New tests: scene with joints at uneven addresses (second pass keeps everything), crowd with 2400 joints
  (beyond the table, palette still bit-identical), normal rows bit-identical to the scalar cofactor formula (checks
  the NEON path under qemu). Mutants (old table, one probe, eviction, missed movement, NEON sign,
  order, w) all fail.
- `colo_skin_unfit` (0.5 %) unchanged: a good half of its samples is the first read of the
  vertex description (cache miss), which `same()` would pay otherwise.
