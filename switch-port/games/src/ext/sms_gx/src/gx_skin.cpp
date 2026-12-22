// Native skin (port, Switch; port patch 99zzzzzk, docs/native-skin.md 2.4): skinned (envelope) models drawn from meshes
// the GX thread keeps, with one palette of matrices per draw, instead of a batch per part with ten matrix loads each.
//
// The game's side (host/nativeskin.c) calls the GXSkin_* functions of gx_skin.h on the game's thread. They write commands
// into the GX stream, opcode 0x50, as pipe bytes: queued for the GX thread (Colosseum), into the FIFO Pokemon XD is
// recording (its ring in game memory, as GXPC_Write*; GXPC_FifoRun later plays the stretch on the GX thread), or into
// the pipe itself without the thread. So they run in order with the game's own GX work, where they stand. A 0x50 in a
// display list is never one (gx_fifo.cpp parse(): an unknown opcode there, the list's rest left out).
//
//   0x50 | sub u8 | 0 u8 | 0 u8 | len BE32 (bytes after this 8-byte header, a multiple of 4) | payload (native endian)
//   sub 1 BUILD   id u32, npobj u32, npobj * GXSkinPObj (28 bytes, padded to 32)
//   sub 2 PALETTE id u32, first_env u16, nenv u16 (<= 40), nenv * 24 f32
//   sub 3 DRAW    id u32, first u16, count u16
//   sub 4 FREE    id u32
//
// On the thread that parses (skinCommand):
// - BUILD takes the parts' runs from the display-list cache (gx_fifo.cpp dlEntryRuns), just used by the game's own draw
//   of them: decoded by the real loader. They are copied; each vertex's position matrix index (3k, slot k) becomes its
//   palette entry (slot_env[k]) in matrix index bytes 9-10. A part missing there is left out of the mesh's `present`.
// - PALETTE fills the palette (entries of 3 position rows, 3 normal rows, vec4 each) the next skinned batch draws with.
// - DRAW appends the parts' runs to the batch as format fmt | VF_SKIN, from the arena; it changes no GX state.
// - FREE deletes the mesh three display frames later, at the frame's end; until then DRAW still draws it (XD plays its
//   layers' FIFOs in their own order: a FIFO recorded before the FREE may be played after it).
// Nothing here is special to Pokemon: a mesh is display-list runs with a matrix palette (a rigid model is a palette of one).
#include "gx_skin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <vector>

#include "gx_gxthread.h"
#include "gx_internal.h"

namespace gx {
FILE* traceFile();   // gx_trace.cpp

namespace {

enum : uint32_t { kSlots = 1024, kChunk = 40, kFreeDelay = 3, kPObjBytes = 32, kMaxMeshBytes = 64u << 20 };
// a FIFO ring the game's side may write into (XD's layers): a model's DObj sends up to ~44 KB of palette (453 entries),
// a command up to 8 + kSkinMaxPayload bytes; XD's model layers are 256 KiB to 1.5 MiB (host/xd/gxfifo.c
// colo_xd_layer_fifo_size); a smaller ring keeps the old way (palettes there could lap what is not played yet)
enum : uint32_t { kMinRing = 128u << 10 };
enum : uint8_t { SUB_BUILD = 1, SUB_PALETTE = 2, SUB_DRAW = 3, SUB_FREE = 4 };
static_assert(sizeof(GXSkinPObj) == 28, "GXSkinPObj is 28 bytes in the stream");
static_assert(8 + uint32_t(GXSKIN_MAX_POBJ) * kPObjBytes <= kSkinMaxPayload, "a BUILD fits a command");
static_assert(kSkinBlockBytes == GXSKIN_MAX_ENV * GXSKIN_ENV_FLOATS * 4, "the palette is SkinBlock");

// ---- the register: written by the parsing thread (release), read by the game's thread (acquire); the game's thread
// writes a slot only from FREE to PENDING (GXSkin_MeshNew), after which the parsing thread sees the slot's commands
std::atomic<uint32_t> s_state[kSlots];        // generation << 16 | GXSKIN_*
std::atomic<uint32_t> s_present[kSlots][4];   // the parts a READY mesh has (bit i: GXSkinPObj i)
uint32_t s_newAt = 0;                         // (game thread) where GXSkin_MeshNew looks first
bool s_listRec = false;                       // (game thread) a display list is being made

// ---- the meshes: the parsing thread's alone
struct Run {
    uint32_t fmt, stride, nverts;
    std::vector<uint8_t> verts;
    std::vector<uint32_t> idx;
    ArenaRef arena;
};
struct Part {
    bool present = false;
    uint32_t matA = 0, matB = 0;   // the matrix index registers its texture matrix indices (bytes 1-8) were set from
    std::vector<Run> runs;
};
struct Mesh {
    uint32_t id = 0;         // 0: none
    bool freeing = false;
    uint32_t freeAt = 0;     // g_displayFrames it goes at
    uint32_t envEnd = 0;     // 1 + its highest palette entry
    size_t bytes = 0;
    std::vector<Part> parts;
};
Mesh s_mesh[kSlots];
std::vector<uint32_t> s_freeing;   // slots
size_t s_meshBytes = 0;

alignas(16) float s_pal[GXSKIN_MAX_ENV * GXSKIN_ENV_FLOATS];
uint32_t s_palId = 0, s_palN = 0;
const float kZeroMtx[12] = {};

// ---- counts for the "gx skin:" line (parsing thread)
struct Stats {
    uint32_t ready, failed, freed;
    uint32_t partsOk, noEntry, stale, size, state, notTris, badSlot, texMtx, full;
    uint32_t draws, runs, palBytes, skipPal, skipId, skipEnv, badCmd;
} s_st;
uint32_t s_statFrames = 0;

inline uint32_t rd32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
inline uint16_t rd16(const uint8_t* p) { uint16_t v; memcpy(&v, p, 2); return v; }
inline uint32_t slotOf(uint32_t id) { return id & 0xFFFF; }

// the texture matrix indices a vertex without its own gets (as the loader's defaults, gx_fifo.cpp buildSetup)
void texDefaults(uint32_t matA, uint32_t matB, uint8_t out[8]) {
    out[0] = uint8_t((matA >> 6) & 63); out[1] = uint8_t((matA >> 12) & 63); out[2] = uint8_t((matA >> 18) & 63);
    out[3] = uint8_t((matA >> 24) & 63); out[4] = uint8_t(matB & 63); out[5] = uint8_t((matB >> 6) & 63);
    out[6] = uint8_t((matB >> 12) & 63); out[7] = uint8_t((matB >> 18) & 63);
}
// texture matrix index t (0-7) of the registers, as texDefaults puts it into byte 1 + t
inline uint32_t texIdx(uint32_t matA, uint32_t matB, uint32_t t) { return (t < 4 ? matA >> (6 * (t + 1)) : matB >> (6 * (t - 4))) & 63; }
// the indices the vertex shader reads: texgen t reads byte 1 + t only for t < the texgens on (gx_shader.cpp genVS, its
// loop to numTexGens), so the others may differ (a shadow pass sets no texgens and leaves MATIDX as the last draw's)
inline bool sameTexIdx(uint32_t a0, uint32_t b0, uint32_t a1, uint32_t b1, uint32_t ntex) {
    for (uint32_t t = 0; t < ntex; t++)
        if (texIdx(a0, b0, t) != texIdx(a1, b1, t)) return false;
    return true;
}

// ---------------------------------------------------------------- BUILD
struct Collect {
    std::vector<DlRunView> runs;
};
void collectRun(void* user, const DlRunView& r) { static_cast<Collect*>(user)->runs.push_back(r); }

// one part from its list's cache entry; false (with the count of why) if it can't be
bool buildPart(const GXSkinPObj& in, Part& out, uint32_t& envEnd, size_t& bytes) {
    Collect c;
    uint32_t matA = 0, matB = 0;
    const int why = dlEntryRuns(physToPtr(in.dl_phys), in.dl_size, &matA, &matB, &collectRun, &c);
    if (why != DLRUNS_OK) {
        (why == DLRUNS_NONE ? s_st.noEntry : why == DLRUNS_STALE ? s_st.stale : why == DLRUNS_SIZE ? s_st.size : s_st.state)++;
        return false;
    }
    size_t need = 0;
    for (const DlRunView& r : c.runs) {
        if (r.cls != PRIM_TRIS || !(r.fmt & VF_MTX) || (r.fmt & VF_SKIN) || r.stride != vtxFmtLayout(r.fmt).stride || !r.nidx) {
            s_st.notTris++;
            return false;
        }
        need += size_t(r.nverts) * r.stride + size_t(r.nidx) * 4;
    }
    if (s_meshBytes + bytes + need > kMaxMeshBytes) {
        s_st.full++;
        return false;
    }
    uint8_t def[8];
    texDefaults(matA, matB, def);
    Part p;
    p.matA = matA;
    p.matB = matB;
    uint32_t end = 0;
    for (const DlRunView& r : c.runs) {
        Run run;
        run.fmt = r.fmt;
        run.stride = r.stride;
        run.nverts = r.nverts;
        run.verts.assign(r.verts, r.verts + size_t(r.nverts) * r.stride);
        run.idx.assign(r.idx, r.idx + r.nidx);
        const uint32_t mo = vtxFmtLayout(r.fmt).mtx;
        for (uint32_t v = 0; v < r.nverts; v++) {
            uint8_t* m = run.verts.data() + size_t(v) * r.stride + mo;
            const uint32_t k = m[0] / 3;
            if (m[0] % 3 || k >= GXSKIN_SLOTS || in.slot_env[k] == 0xFFFF || in.slot_env[k] >= GXSKIN_MAX_ENV) {
                s_st.badSlot++;
                return false;
            }
            if (memcmp(m + 1, def, 8) != 0) {   // a texture matrix index of its own (the game's side never sends those)
                s_st.texMtx++;
                return false;
            }
            const uint16_t e = in.slot_env[k];
            m[9] = uint8_t(e);
            m[10] = uint8_t(e >> 8);
            end = std::max(end, uint32_t(e) + 1);
        }
        p.runs.push_back(std::move(run));
    }
    p.present = true;
    out = std::move(p);
    envEnd = std::max(envEnd, end);
    bytes += need;
    return true;
}

void cmdBuild(const uint8_t* q, uint32_t n) {
    if (n < 8) { s_st.badCmd++; return; }
    const uint32_t id = rd32(q), np = std::min<uint32_t>(rd32(q + 4), GXSKIN_MAX_POBJ);
    const uint32_t slot = slotOf(id);
    if (slot >= kSlots || 8 + size_t(np) * kPObjBytes > n) { s_st.badCmd++; return; }
    const uint32_t s = s_state[slot].load(std::memory_order_acquire);
    Mesh& m = s_mesh[slot];
    if ((s >> 16) != (id >> 16) || (s & 0xFFFF) != GXSKIN_PENDING || m.freeing) return;   // (a replay's second BUILD, or stale)
    m = Mesh();
    m.id = id;
    m.parts.resize(np);
    uint32_t present[4] = {0, 0, 0, 0};
    for (uint32_t i = 0; i < np; i++) {
        GXSkinPObj in;
        memcpy(&in, q + 8 + size_t(i) * kPObjBytes, sizeof in);
        if (buildPart(in, m.parts[i], m.envEnd, m.bytes)) {
            present[i >> 5] |= 1u << (i & 31);
            s_st.partsOk++;
        }
    }
    s_meshBytes += m.bytes;
    for (int w = 0; w < 4; w++) s_present[slot][w].store(present[w], std::memory_order_relaxed);
    const bool any = present[0] | present[1] | present[2] | present[3];
    (any ? s_st.ready : s_st.failed)++;
    s_state[slot].store((id & 0xFFFF0000u) | (any ? GXSKIN_READY : GXSKIN_FAILED), std::memory_order_release);
}

// ---------------------------------------------------------------- PALETTE, DRAW, FREE
void cmdPalette(const uint8_t* q, uint32_t n) {
    if (n < 8) { s_st.badCmd++; return; }
    const uint32_t id = rd32(q), first = rd16(q + 4), cnt = rd16(q + 6);
    if (cnt > kChunk || 8 + cnt * GXSKIN_ENV_FLOATS * 4 > n || first + cnt > GXSKIN_MAX_ENV) { s_st.badCmd++; return; }
    if (batchIsSkin()) flushBatch();   // the open skinned batch draws with the palette as it is
    if (first == 0) {
        s_palId = id;
        s_palN = 0;
    } else if (id != s_palId) {
        static int logged;
        if (logged++ < 10) logmsg("gx skin: a palette piece of mesh %08x left out (the palette is %08x's)", id, s_palId);
        s_st.skipPal++;
        return;
    }
    memcpy(&s_pal[first * GXSKIN_ENV_FLOATS], q + 8, size_t(cnt) * GXSKIN_ENV_FLOATS * 4);
    s_palN = std::max(s_palN, first + cnt);
    s_st.palBytes += cnt * GXSKIN_ENV_FLOATS * 4;
}

void cmdDraw(const uint8_t* q, uint32_t n) {
    if (n < 8) { s_st.badCmd++; return; }
    const uint32_t id = rd32(q), first = rd16(q + 4), count = rd16(q + 6);
    const uint32_t slot = slotOf(id);
    if (slot >= kSlots || s_mesh[slot].id != id) {   // (a freeing mesh is still there: see FREE above)
        static int logged;
        if (logged++ < 10) logmsg("gx skin: a draw of mesh %08x, which is not there", id);
        s_st.skipId++;
        return;
    }
    Mesh& m = s_mesh[slot];
    if (id != s_palId || m.envEnd > s_palN) {
        static int logged;
        if (logged++ < 10)
            logmsg("gx skin: a draw of mesh %08x without its palette (palette %08x, %u of %u entries)", id, s_palId, s_palN, m.envEnd);
        (id != s_palId ? s_st.skipPal : s_st.skipEnv)++;
        return;
    }
    const uint32_t matA = g.xfReg[XFR_MATIDX_A], matB = g.xfReg[XFR_MATIDX_B];
    const uint32_t ntex = std::min<uint32_t>(g.xfReg[XFR_NUMTEXGENS] & 15, 8);   // (as buildKey's numTexGens)
    const bool arena = arenaEnabled() && !traceFile();   // (traces list the batch's own vertices, as the DL cache)
    const uint32_t end = std::min<uint32_t>(first + count, uint32_t(m.parts.size()));
    for (uint32_t i = first; i < end; i++) {
        Part& p = m.parts[i];
        if (!p.present) continue;
        if (!sameTexIdx(p.matA, p.matB, matA, matB, ntex)) {   // the texgens' indices from other registers now: all 8 set again
            // (so p.matA/matB always say what the bytes hold)
            if (batchUsesArena()) flushBatch();   // (the open batch may still read these vertices)
            uint8_t def[8];
            texDefaults(matA, matB, def);
            for (Run& r : p.runs) {
                const uint32_t mo = vtxFmtLayout(r.fmt).mtx;
                for (uint32_t v = 0; v < r.nverts; v++) memcpy(r.verts.data() + size_t(v) * r.stride + mo + 1, def, 8);
                r.arena = ArenaRef();   // stored again
            }
            p.matA = matA;
            p.matB = matB;
        }
        for (Run& r : p.runs) {
            const uint32_t nidx = uint32_t(r.idx.size());
            if (arena && (r.arena.gen == arenaGeneration() ||
                          arenaUpload(r.verts.data(), r.nverts, r.stride, r.idx.data(), nidx, r.arena)))
                appendArena(PRIM_TRIS, r.fmt | VF_SKIN, r.stride, r.arena, r.nverts, nidx, r.verts.data(), r.idx.data());
            else
                appendDecoded(PRIM_TRIS, r.fmt | VF_SKIN, r.stride, r.verts.data(), r.nverts, r.idx.data(), nidx);
            s_st.runs++;
        }
    }
    s_st.draws++;
}

void cmdFree(const uint8_t* q, uint32_t n) {
    if (n < 4) { s_st.badCmd++; return; }
    const uint32_t id = rd32(q), slot = slotOf(id);
    if (slot >= kSlots) { s_st.badCmd++; return; }
    Mesh& m = s_mesh[slot];
    const uint32_t s = s_state[slot].load(std::memory_order_acquire);
    if ((s >> 16) != (id >> 16) || (s & 0xFFFF) == GXSKIN_FREE || m.freeing) return;   // (a replay's second FREE)
    m.id = id;
    m.freeing = true;
    m.freeAt = g_displayFrames + kFreeDelay;
    s_freeing.push_back(slot);
}

// ---------------------------------------------------------------- the game's side
uint8_t s_out[8 + kSkinMaxPayload];   // (game thread) the command being written

void send(uint8_t sub, uint32_t payload) {
    s_out[0] = 0x50;
    s_out[1] = sub;
    s_out[2] = s_out[3] = 0;
    s_out[4] = uint8_t(payload >> 24); s_out[5] = uint8_t(payload >> 16); s_out[6] = uint8_t(payload >> 8); s_out[7] = uint8_t(payload);
    const uint32_t n = 8 + payload;
    if (gxt::forwardPipe()) {
        gxt::pipeBytes(s_out, n);
        return;
    }
    // the pipe on this thread; a ring (a FIFO being recorded) is first filled with NOPs to its end when the command
    // would wrap, so that no command is split at the wrap
    uint8_t *base = nullptr, *ringEnd = nullptr;
    getPipeRing(&base, &ringEnd);
    uint8_t* at = getPipeRedirect();
    if (at && base && ringEnd > base && at < ringEnd && uint32_t(ringEnd - at) < n) {
        static const uint8_t kNops[256] = {};
        for (uint32_t left = uint32_t(ringEnd - at); left;) {
            const uint32_t k = std::min<uint32_t>(left, sizeof kNops);
            pipeWrite(kNops, k);
            left -= k;
        }
    }
    pipeWrite(s_out, n);
}
void put32(uint8_t*& w, uint32_t v) { memcpy(w, &v, 4); w += 4; }
void put16(uint8_t*& w, uint16_t v) { memcpy(w, &v, 2); w += 2; }

}  // namespace

void skinCommand(const uint8_t* p, uint32_t len) {
    const uint8_t* q = p + 8;
    const uint32_t n = len - 8;
    switch (p[1]) {
    case SUB_BUILD: cmdBuild(q, n); break;
    case SUB_PALETTE: cmdPalette(q, n); break;
    case SUB_DRAW: cmdDraw(q, n); break;
    case SUB_FREE: cmdFree(q, n); break;
    default: {   // (a later version's command: skipped by its length)
        static int logged;
        if (logged++ < 10) logmsg("gx skin: unknown command %u (%u bytes) skipped", unsigned(p[1]), len);
        s_st.badCmd++;
        break;
    }
    }
}

const float* skinPalette() { return s_pal; }
size_t skinPaletteBytes() { return s_palN ? size_t(s_palN) * GXSKIN_ENV_FLOATS * 4 : 16; }
const float* skinVertexMtx(const uint8_t* mtx) {
    const uint32_t e = uint32_t(mtx[9]) | uint32_t(mtx[10]) << 8;
    return e < s_palN ? &s_pal[e * GXSKIN_ENV_FLOATS] : kZeroMtx;
}

void skinFrameDone() {
    for (size_t i = 0; i < s_freeing.size();) {
        const uint32_t slot = s_freeing[i];
        Mesh& m = s_mesh[slot];
        if (int32_t(g_displayFrames - m.freeAt) < 0) { i++; continue; }
        const uint32_t id = m.id;
        s_meshBytes -= m.bytes;
        m = Mesh();   // (its vectors' memory goes with it)
        if (s_palId == id) s_palId = s_palN = 0;
        s_st.freed++;
        s_state[slot].store((id & 0xFFFF0000u) | GXSKIN_FREE, std::memory_order_release);
        s_freeing[i] = s_freeing.back();
        s_freeing.pop_back();
    }
    if (++s_statFrames < 600) return;
    const Stats& t = s_st;
    if (t.ready | t.failed | t.freed | t.draws | t.badCmd | t.skipPal | t.skipId | t.skipEnv) {
        uint32_t live = 0;
        for (const Mesh& m : s_mesh) live += m.id && !m.freeing;
        const double f = double(s_statFrames);
        logmsg("gx skin: meshes %u live (%.1f MB), %u ready, %u failed, %u freed; parts %u built, missing: %u no entry, %u stale,"
               " %u size, %u state only, %u not triangles, %u bad slot, %u texture matrix, %u full; per frame %.1f draws, %.1f runs,"
               " %.1f KB palette; skipped: %u palette, %u mesh, %u entries, %u bad commands",
               live, double(s_meshBytes) / 1048576.0, t.ready, t.failed, t.freed, t.partsOk, t.noEntry, t.stale, t.size, t.state,
               t.notTris, t.badSlot, t.texMtx, t.full, t.draws / f, t.runs / f, t.palBytes / f / 1024.0, t.skipPal, t.skipId,
               t.skipEnv, t.badCmd);
    }
    s_st = Stats();
    s_statFrames = 0;
}

void skinListRecording(bool on) { s_listRec = on; }

}  // namespace gx

using namespace gx;

extern "C" {

int GXSkin_CanEmit(void) {
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("SMS_GX_SKIN");
        const char* gen = getenv("SMS_GX_GENERIC_SHADERS");   // (its fixed vertex shader has no palette)
        const char* dl = getenv("SMS_GX_DL_CACHE");           // (BUILD takes the meshes from the cache)
        on = !(e && e[0] == '0') && !(gen && atoi(gen)) && !(dl && dl[0] == '0');
    }
    if (!on || !rendererReady() || s_listRec) return 0;
    if (gxt::g_fifoRec.load(std::memory_order_relaxed)) {   // Pokemon XD records a FIFO: the commands go into its ring
        uint8_t *base = nullptr, *end = nullptr;
        getPipeRing(&base, &end);
        if (!getPipeRedirect() || (base && end > base && uint32_t(end - base) < kMinRing)) return 0;
    }
    return 1;
}

uint32_t GXSkin_MeshNew(void) {
    for (uint32_t k = 0; k < kSlots; k++) {
        const uint32_t slot = (s_newAt + k) % kSlots;
        const uint32_t s = s_state[slot].load(std::memory_order_acquire);
        if ((s & 0xFFFF) != GXSKIN_FREE) continue;
        uint32_t gen = ((s >> 16) + 1) & 0xFFFF;
        if (!gen) gen = 1;   // (an id is never 0)
        s_state[slot].store(gen << 16 | GXSKIN_PENDING, std::memory_order_release);
        s_newAt = (slot + 1) % kSlots;
        return gen << 16 | slot;
    }
    return 0;
}

uint32_t GXSkin_MeshState(uint32_t id, uint32_t present[4]) {
    const uint32_t slot = slotOf(id);
    if (slot >= kSlots) return GXSKIN_FREE;
    const uint32_t s = s_state[slot].load(std::memory_order_acquire);
    if ((s >> 16) != (id >> 16)) return GXSKIN_FREE;
    const uint32_t st = s & 0xFFFF;
    if (st == GXSKIN_READY && present)
        for (int w = 0; w < 4; w++) present[w] = s_present[slot][w].load(std::memory_order_relaxed);
    return st;
}

void GXSkin_Build(uint32_t id, uint32_t npobj, const GXSkinPObj* p) {
    if (npobj > GXSKIN_MAX_POBJ) npobj = GXSKIN_MAX_POBJ;
    uint8_t* w = s_out + 8;
    put32(w, id);
    put32(w, npobj);
    for (uint32_t i = 0; i < npobj; i++) {
        memcpy(w, &p[i], sizeof(GXSkinPObj));
        memset(w + sizeof(GXSkinPObj), 0, kPObjBytes - sizeof(GXSkinPObj));
        w += kPObjBytes;
    }
    send(SUB_BUILD, uint32_t(w - (s_out + 8)));
}

void GXSkin_Palette(uint32_t id, uint32_t first_env, uint32_t nenv, const float* rows) {
    if (first_env >= GXSKIN_MAX_ENV) return;
    if (nenv > GXSKIN_MAX_ENV - first_env) nenv = GXSKIN_MAX_ENV - first_env;
    for (uint32_t done = 0; done < nenv;) {
        const uint32_t k = std::min<uint32_t>(nenv - done, kChunk);
        uint8_t* w = s_out + 8;
        put32(w, id);
        put16(w, uint16_t(first_env + done));
        put16(w, uint16_t(k));
        memcpy(w, rows + size_t(done) * GXSKIN_ENV_FLOATS, size_t(k) * GXSKIN_ENV_FLOATS * 4);
        w += size_t(k) * GXSKIN_ENV_FLOATS * 4;
        send(SUB_PALETTE, uint32_t(w - (s_out + 8)));
        done += k;
    }
}

void GXSkin_Draw(uint32_t id, uint32_t first, uint32_t count) {
    uint8_t* w = s_out + 8;
    put32(w, id);
    put16(w, uint16_t(std::min<uint32_t>(first, 0xFFFF)));
    put16(w, uint16_t(std::min<uint32_t>(count, 0xFFFF)));
    send(SUB_DRAW, 8);
}

void GXSkin_Free(uint32_t id) {
    uint8_t* w = s_out + 8;
    put32(w, id);
    send(SUB_FREE, 4);
}

}  // extern "C"
