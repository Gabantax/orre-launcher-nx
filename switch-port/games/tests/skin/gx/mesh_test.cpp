// Gate test of native skin's meshes (games/src/ext/sms_gx/src/gx_skin.cpp, port patch 99zzzzzk), linked with stubs of
// the renderer and the display-list cache it uses. The game's side calls GXSkin_*; the bytes they write are run through
// skinCommand as the parser would (NOPs skipped). Checks:
// - BUILD from a cache entry of 2 runs: matrix index bytes 9-10 = the slot's palette entry, bytes 0-8 and the rest of
//   each vertex unchanged; a part without an entry, a stale one, a bad slot or its own texture matrix index is left
//   out of `present`; none at all: FAILED; a second BUILD of a READY mesh changes nothing;
// - DRAW appends each run as fmt | VF_SKIN from the arena (or decoded without it), only with its own palette in full;
// - a change of the texture matrix indices (MATIDX_A/B) sets bytes 1-8 again and stores the runs anew; one of the
//   position index alone does not, nor one of an index no texgen on reads (XFR_NUMTEXGENS): a main pass with texgens and
//   a shadow pass with none (MATIDX left as the main pass's last part) in turn rebake nothing after the first;
// - PALETTE in pieces of 40, flushing an open skinned batch first; the CPU readers' matrix per vertex;
// - two passes of one mesh in a frame (main and shadow), each with its own palette under the same id: the batch drawn
//   with the first palette is flushed with it before the second overwrites it, and each batch gets its own palette;
// - FREE: the mesh is still drawn until it goes 3 display frames later (a FIFO recorded before the FREE may be played
//   after it), then its slot is reused under a new generation, ids never 0;
// - the emit paths: queued for the GX thread, or into the pipe, with NOPs to a ring's end so no command wraps; while
//   Pokemon XD records a FIFO, into its ring even with the GX thread running;
// - GXSkin_CanEmit while a display list is made, and while a FIFO is recorded: only into a ring of at least 128 KiB.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <vector>

#include "gx_gxthread.h"
#include "gx_internal.h"
#include "gx_skin.h"

// ---------------------------------------------------------------- stubs
namespace gx {
State g;
uint32_t g_displayFrames = 0;
bool rendererReady() { return true; }
static uint8_t s_mem[1 << 16];
void* physToPtr(uint32_t phys) { return phys ? s_mem + (phys & 0xFFFF) : nullptr; }
const VtxFmtLayout& vtxFmtLayout(uint32_t fmt) {   // (as gx_fifo.cpp's: the bits it knows)
    static std::map<uint32_t, VtxFmtLayout> cache;
    auto it = cache.find(fmt);
    if (it != cache.end()) return it->second;
    VtxFmtLayout l;
    memset(&l, 0, sizeof l);
    uint16_t o = 12;
    if (fmt & VF_NRM) { l.nrm = o; o += (fmt & VF_NBT) ? 36 : 12; }
    for (int c = 0; c < 2; c++) if (fmt & (VF_CLR0 << c)) { l.clr[c] = o; o += 4; }
    for (int t = 0; t < 8; t++) if (fmt & (VF_TEX0 << t)) { l.tex[t] = o; o += 8; }
    if (fmt & VF_MTX) { l.mtx = o; o += 12; }
    l.stride = o;
    return cache.emplace(fmt, l).first->second;
}
// the cache: an entry per list address
struct Entry { int why; uint32_t size, matA, matB; std::vector<std::vector<uint8_t>> verts; std::vector<std::vector<uint32_t>> idx; uint32_t fmt; };
static std::map<const void*, Entry> s_entries;
int dlEntryRuns(const void* key, uint32_t size, uint32_t* matA, uint32_t* matB, void (*cb)(void*, const DlRunView&), void* user) {
    auto it = s_entries.find(key);
    if (it == s_entries.end()) return DLRUNS_NONE;
    Entry& e = it->second;
    if (e.why != DLRUNS_OK) return e.why;
    if (e.size != size) return DLRUNS_SIZE;
    *matA = e.matA;
    *matB = e.matB;
    const uint32_t st = vtxFmtLayout(e.fmt).stride;
    for (size_t r = 0; r < e.verts.size(); r++)
        cb(user, DlRunView{PRIM_TRIS, e.fmt, st, uint32_t(e.verts[r].size() / st), e.verts[r].data(), e.idx[r].data(), uint32_t(e.idx[r].size())});
    return DLRUNS_OK;
}
static bool s_arenaOn = true;
static uint32_t s_arenaGen = 1, s_uploads = 0, s_flushes = 0;
static bool s_batchSkin = false, s_batchArena = false;
bool arenaEnabled() { return s_arenaOn; }
uint32_t arenaGeneration() { return s_arenaGen; }
bool arenaUpload(const uint8_t*, uint32_t, uint32_t, const uint32_t*, uint32_t, ArenaRef& out) {
    s_uploads++;
    out.gen = s_arenaGen;
    return true;
}
struct Appended { bool arena; uint32_t fmt, stride, n, nidx; std::vector<uint8_t> verts; };
static std::vector<Appended> s_app;
// the open batch as gx_render.cpp keeps it: skinned while it holds VF_SKIN vertices; a flush takes the palette as it is
// then (drawBatch copies skinPalette() into the stream)
struct Flushed { uint32_t runs; std::vector<float> pal; };
static std::vector<Flushed> s_flushed;
static uint32_t s_openRuns = 0;
static void opened(uint32_t fmt, bool arena) {
    s_batchSkin = (fmt & VF_SKIN) != 0;
    s_batchArena = arena;
    s_openRuns++;
}
void appendArena(PrimClass, uint32_t fmt, uint32_t stride, const ArenaRef&, uint32_t n, uint32_t nidx, const uint8_t* verts, const uint32_t*) {
    opened(fmt, true);
    s_app.push_back(Appended{true, fmt, stride, n, nidx, std::vector<uint8_t>(verts, verts + size_t(n) * stride)});
}
void appendDecoded(PrimClass, uint32_t fmt, uint32_t stride, const uint8_t* verts, uint32_t n, const uint32_t*, uint32_t nidx) {
    opened(fmt, false);
    s_app.push_back(Appended{false, fmt, stride, n, nidx, std::vector<uint8_t>(verts, verts + size_t(n) * stride)});
}
const float* skinPalette();
size_t skinPaletteBytes();
void flushBatch() {
    s_flushes++;
    if (s_batchSkin && s_openRuns) {
        const float* p = skinPalette();
        s_flushed.push_back(Flushed{s_openRuns, std::vector<float>(p, p + skinPaletteBytes() / 4)});
    }
    s_openRuns = 0;
    s_batchSkin = s_batchArena = false;
}
bool batchIsSkin() { return s_batchSkin; }
bool batchUsesArena() { return s_batchArena; }
FILE* traceFile() { return nullptr; }
void logmsg(const char*, ...) {}
// the pipe: a ring in s_ring, or plain
static std::vector<uint8_t> s_pipe;
static uint8_t s_ring[256];
static uint8_t* s_at = nullptr;   // the ring's write pointer (null: no redirect)
static size_t s_ringSays = 0;     // the ring's size as getPipeRing tells it (0: s_ring's)
void getPipeRing(uint8_t** base, uint8_t** end) {
    *base = s_at ? s_ring : nullptr;
    *end = s_at ? s_ring + (s_ringSays ? s_ringSays : sizeof s_ring) : nullptr;
}
uint8_t* getPipeRedirect() { return s_at; }
void pipeWrite(const uint8_t* b, uint32_t n) {
    if (!s_at) { s_pipe.insert(s_pipe.end(), b, b + n); return; }
    for (uint32_t i = 0; i < n; i++) {   // (as pipePut on a ring)
        *s_at++ = b[i];
        if (s_at == s_ring + sizeof s_ring) s_at = s_ring;
    }
}
namespace gxt {
std::atomic<bool> g_running{false}, g_fifoRec{false};
thread_local bool t_onGx = false;
static std::vector<uint8_t> s_queued;
void pipeBytes(const void* b, uint32_t n) { s_queued.insert(s_queued.end(), (const uint8_t*)b, (const uint8_t*)b + n); }
}  // namespace gxt
}  // namespace gx

using namespace gx;
static int s_fail = 0;
#define CHECK(c, ...)                      \
    do {                                   \
        if (!(c)) {                        \
            printf("FAIL %d: ", __LINE__); \
            printf(__VA_ARGS__);           \
            printf("\n");                  \
            s_fail++;                      \
        }                                  \
    } while (0)

// runs what the game's side wrote (the pipe or the queue) as the parser would; the number of commands
static int run(std::vector<uint8_t>& bytes) {
    int n = 0;
    size_t i = 0;
    while (i < bytes.size()) {
        if (!bytes[i]) { i++; continue; }
        if (bytes[i] != 0x50 || i + 8 > bytes.size() || !skinHeaderOk(&bytes[i])) { printf("FAIL: not a skin command at %zu\n", i); s_fail++; break; }
        const uint32_t len = 8 + (uint32_t(bytes[i + 4]) << 24 | uint32_t(bytes[i + 5]) << 16 | uint32_t(bytes[i + 6]) << 8 | bytes[i + 7]);
        if (i + len > bytes.size()) { printf("FAIL: a command past the end\n"); s_fail++; break; }
        skinCommand(&bytes[i], len);
        i += len;
        n++;
    }
    bytes.clear();
    return n;
}
static int runPipe() { return run(s_pipe); }

static const uint32_t kFmt = VF_MTX | VF_NRM | VF_TEX0;
// matA/matB with texture matrix indices t0.. (position index pm)
static uint32_t matA(uint32_t pm, uint32_t t) { return pm | (t & 63) << 6 | ((t + 1) & 63) << 12 | ((t + 2) & 63) << 18 | ((t + 3) & 63) << 24; }
static uint32_t matB(uint32_t t) { return ((t + 4) & 63) | ((t + 5) & 63) << 6 | ((t + 6) & 63) << 12 | ((t + 7) & 63) << 18; }
// a run of n vertices, position i, matrix index bytes: slot (3k), the defaults of matA/matB
static std::vector<uint8_t> makeRun(uint32_t n, const uint8_t* slots, uint32_t ma, uint32_t mb, float tag) {
    const VtxFmtLayout& l = vtxFmtLayout(kFmt);
    std::vector<uint8_t> v(size_t(n) * l.stride, 0xCD);
    for (uint32_t i = 0; i < n; i++) {
        uint8_t* p = &v[size_t(i) * l.stride];
        const float pos[3] = {tag, float(i), 1.0f};
        memcpy(p, pos, 12);
        uint8_t* m = p + l.mtx;
        m[0] = slots[i];
        const uint8_t d[8] = {uint8_t((ma >> 6) & 63), uint8_t((ma >> 12) & 63), uint8_t((ma >> 18) & 63), uint8_t((ma >> 24) & 63),
                              uint8_t(mb & 63), uint8_t((mb >> 6) & 63), uint8_t((mb >> 12) & 63), uint8_t((mb >> 18) & 63)};
        memcpy(m + 1, d, 8);
        m[9] = m[10] = m[11] = 0;
    }
    return v;
}
static GXSkinPObj part(uint32_t phys, uint32_t size) {
    GXSkinPObj p;
    memset(&p, 0, sizeof p);
    p.dl_phys = phys;
    p.dl_size = size;
    for (int k = 0; k < GXSKIN_SLOTS; k++) p.slot_env[k] = 0xFFFF;
    p.slot_env[0] = 5; p.slot_env[1] = 7; p.slot_env[2] = 2;
    return p;
}
static std::vector<float> rows(uint32_t n, float base) {
    std::vector<float> r(size_t(n) * GXSKIN_ENV_FLOATS);
    for (size_t i = 0; i < r.size(); i++) r[i] = base + float(i);
    return r;
}

int main() {
    const VtxFmtLayout& l = vtxFmtLayout(kFmt);
    const uint32_t MA = matA(0, 10), MB = matB(10);
    g.xfReg[XFR_MATIDX_A] = MA;
    g.xfReg[XFR_MATIDX_B] = MB;
    g.xfReg[XFR_NUMTEXGENS] = 8;   // (every index read; the texgen count's own cases below)
    const uint8_t slots0[6] = {0, 3, 6, 6, 3, 0}, slots1[3] = {3, 3, 0};
    s_entries[s_mem + 0x100] = Entry{DLRUNS_OK, 64, MA, MB, {makeRun(6, slots0, MA, MB, 1.0f), makeRun(3, slots1, MA, MB, 2.0f)},
                                     {{0, 1, 2, 3, 4, 5}, {0, 1, 2}}, kFmt};
    s_entries[s_mem + 0x300] = Entry{DLRUNS_STALE, 32, MA, MB, {}, {}, kFmt};
    const uint8_t bad0[3] = {0, 30, 3};   // slot 10: past the ten
    s_entries[s_mem + 0x400] = Entry{DLRUNS_OK, 32, MA, MB, {makeRun(3, bad0, MA, MB, 3.0f)}, {{0, 1, 2}}, kFmt};
    const uint8_t bad1[3] = {0, 9, 3};    // slot 3: not in slot_env
    s_entries[s_mem + 0x500] = Entry{DLRUNS_OK, 32, MA, MB, {makeRun(3, bad1, MA, MB, 4.0f)}, {{0, 1, 2}}, kFmt};
    {   // its own texture matrix index
        std::vector<uint8_t> r = makeRun(3, slots1, MA, MB, 5.0f);
        r[l.mtx + 4] ^= 1;
        s_entries[s_mem + 0x600] = Entry{DLRUNS_OK, 32, MA, MB, {r}, {{0, 1, 2}}, kFmt};
    }

    CHECK(GXSkin_CanEmit() == 1, "CanEmit");
    // ---- BUILD: part 0 good, 1 no entry, 2 stale, 3 bad slot, 4 slot unused, 5 texture matrix index, 6 wrong size
    const uint32_t id = GXSkin_MeshNew();
    CHECK(id > 1 && (id >> 16) == 1, "first id %08x", id);
    uint32_t pres[4] = {9, 9, 9, 9};
    CHECK(GXSkin_MeshState(id, pres) == GXSKIN_PENDING, "pending");
    const GXSkinPObj parts[7] = {part(0x100, 64), part(0x200, 64), part(0x300, 32), part(0x400, 32), part(0x500, 32), part(0x600, 32), part(0x100, 96)};
    GXSkin_Build(id, 7, parts);
    CHECK(s_pipe.size() == 8 + 8 + 7 * 32, "BUILD bytes %zu", s_pipe.size());
    CHECK(runPipe() == 1, "one command");
    CHECK(GXSkin_MeshState(id, pres) == GXSKIN_READY && pres[0] == 1 && !pres[1] && !pres[2] && !pres[3], "present %x", pres[0]);
    s_entries.erase(s_mem + 0x100);   // the mesh is a copy: the cache entry may go
    GXSkin_Build(id, 7, parts);       // (a replay's second BUILD)
    runPipe();
    CHECK(GXSkin_MeshState(id, pres) == GXSKIN_READY && pres[0] == 1, "second BUILD changed it");

    // ---- DRAW without its palette: nothing
    GXSkin_Draw(id, 0, 7);
    runPipe();
    CHECK(s_app.empty(), "drawn without a palette");
    // ---- PALETTE of 100 entries: 3 pieces; then DRAW
    const std::vector<float> pal = rows(100, 0.5f);
    s_batchSkin = true;   // an open skinned batch: flushed first
    s_flushes = 0;
    GXSkin_Palette(id, 0, 100, pal.data());
    CHECK(runPipe() == 3, "3 palette pieces");
    CHECK(s_flushes >= 1, "open skinned batch not flushed at the palette");
    CHECK(skinPaletteBytes() == 100 * 96 && !memcmp(skinPalette(), pal.data(), 100 * 96), "palette contents");
    uint8_t mtx[12] = {0};
    mtx[9] = 99;
    CHECK(skinVertexMtx(mtx) == skinPalette() + 99 * 24, "vertex matrix of entry 99");
    mtx[9] = 100;
    const float* z = skinVertexMtx(mtx);
    CHECK(z[0] == 0 && z[5] == 0 && z[11] == 0, "entry past the palette: zero");
    s_uploads = 0;
    GXSkin_Draw(id, 0, 7);
    runPipe();
    CHECK(s_app.size() == 2 && s_uploads == 2, "%zu runs appended, %u uploads", s_app.size(), s_uploads);
    {
        const std::vector<uint8_t> want0 = makeRun(6, slots0, MA, MB, 1.0f), want1 = makeRun(3, slots1, MA, MB, 2.0f);
        const std::vector<uint8_t>* want[2] = {&want0, &want1};
        const uint8_t* sl[2] = {slots0, slots1};
        const uint16_t env[3] = {5, 7, 2};
        for (int r = 0; r < 2 && r < int(s_app.size()); r++) {
            const Appended& a = s_app[r];
            CHECK(a.arena && a.fmt == (kFmt | VF_SKIN) && a.stride == l.stride && a.nidx == (r ? 3u : 6u), "run %d: fmt %x", r, a.fmt);
            for (uint32_t v = 0; v < a.n; v++) {
                const uint8_t* got = &a.verts[size_t(v) * l.stride];
                const uint8_t* exp = &(*want[r])[size_t(v) * l.stride];
                CHECK(!memcmp(got, exp, l.mtx + 9), "run %d vertex %u: bytes before 9 changed", r, v);
                const uint16_t e = uint16_t(got[l.mtx + 9] | got[l.mtx + 10] << 8);
                CHECK(e == env[sl[r][v] / 3] && got[l.mtx + 11] == 0, "run %d vertex %u: entry %u", r, v, e);
            }
        }
    }
    // ---- the arena kept: drawn again without uploads; another palette's id: nothing
    s_app.clear();
    s_uploads = 0;
    GXSkin_Draw(id, 0, 1);
    runPipe();
    CHECK(s_app.size() == 2 && s_uploads == 0, "again: %zu runs, %u uploads", s_app.size(), s_uploads);
    // ---- the position index alone changes: no rebake; a texture index changes: bytes 1-8 again, stored anew
    s_app.clear();
    g.xfReg[XFR_MATIDX_A] = matA(9, 10);
    GXSkin_Draw(id, 0, 1);
    runPipe();
    CHECK(s_app.size() == 2 && s_uploads == 0, "position index: %u uploads", s_uploads);
    s_app.clear();
    const uint32_t MA2 = matA(9, 20), MB2 = matB(20);
    g.xfReg[XFR_MATIDX_A] = MA2;
    g.xfReg[XFR_MATIDX_B] = MB2;
    s_batchArena = true;
    s_flushes = 0;
    GXSkin_Draw(id, 0, 1);
    runPipe();
    CHECK(s_app.size() == 2 && s_uploads == 2 && s_flushes == 1, "rebake: %zu runs, %u uploads, %u flushes", s_app.size(), s_uploads, s_flushes);
    if (s_app.size() == 2) {
        const std::vector<uint8_t> w = makeRun(6, slots0, MA2, MB2, 1.0f);
        for (uint32_t v = 0; v < 6; v++)
            CHECK(!memcmp(&s_app[0].verts[size_t(v) * l.stride], &w[size_t(v) * l.stride], l.mtx + 9), "rebake vertex %u", v);
    }
    // ---- only the indices of the texgens on count (baked now: MA2/MB2, indices 20..27)
    {
        s_uploads = 0;
        g.xfReg[XFR_NUMTEXGENS] = 2;
        g.xfReg[XFR_MATIDX_A] = MA2 ^ (5u << 18) ^ (7u << 24);   // indices 2 and 3 other: not read by 2 texgens
        g.xfReg[XFR_MATIDX_B] = MB2 ^ 0x3F;                      // index 4 other
        GXSkin_Draw(id, 0, 1);
        runPipe();
        CHECK(s_uploads == 0, "unread indices rebaked: %u uploads", s_uploads);
        g.xfReg[XFR_MATIDX_A] = MA2 ^ (1u << 12);   // index 1 other: read
        GXSkin_Draw(id, 0, 1);
        runPipe();
        CHECK(s_uploads == 2, "a read index not rebaked: %u uploads", s_uploads);
        // main pass (1 texgen, index 0 = 30) and shadow pass (0 texgens, MATIDX as another part left it) in turn
        const uint32_t mainA = matA(0, 30), mainB = matB(30);
        s_uploads = 0;
        uint32_t firstUploads = 0;
        for (int f = 0; f < 6; f++) {
            g.xfReg[XFR_NUMTEXGENS] = 1;
            g.xfReg[XFR_MATIDX_A] = mainA;
            g.xfReg[XFR_MATIDX_B] = mainB;
            GXSkin_Draw(id, 0, 1);
            runPipe();
            if (f == 0) firstUploads = s_uploads;
            g.xfReg[XFR_NUMTEXGENS] = 0;
            g.xfReg[XFR_MATIDX_A] = matA(0, 40 + f);
            g.xfReg[XFR_MATIDX_B] = matB(40 + f);
            GXSkin_Draw(id, 0, 1);
            runPipe();
        }
        CHECK(firstUploads == 2 && s_uploads == 2, "main + shadow in turn: %u uploads in the first frame, %u in 6", firstUploads, s_uploads);
        g.xfReg[XFR_NUMTEXGENS] = 8;
    }
    // ---- without the arena: decoded
    s_app.clear();
    s_arenaOn = false;
    GXSkin_Draw(id, 0, 1);
    runPipe();
    CHECK(s_app.size() == 2 && !s_app[0].arena && s_app[0].fmt == (kFmt | VF_SKIN), "decoded");
    s_arenaOn = true;
    // ---- a palette that is too short for the mesh (entries 2, 5, 7 used: 8 needed), and another mesh's palette
    s_app.clear();
    const std::vector<float> small = rows(5, 0.0f);
    GXSkin_Palette(id, 0, 5, small.data());
    GXSkin_Draw(id, 0, 1);
    runPipe();
    CHECK(s_app.empty(), "drawn with a palette too short");
    const uint32_t id2 = GXSkin_MeshNew();
    CHECK(id2 && id2 != id, "second id");
    GXSkin_Palette(id2, 0, 10, pal.data());
    GXSkin_Draw(id, 0, 1);
    runPipe();
    CHECK(s_app.empty(), "drawn with another mesh's palette");
    // ---- a mesh of no part: FAILED
    const GXSkinPObj none[1] = {part(0x200, 64)};
    GXSkin_Build(id2, 1, none);
    runPipe();
    CHECK(GXSkin_MeshState(id2, pres) == GXSKIN_FAILED, "failed");

    // ---- two passes in one frame, one id: main pass palette A, DRAW; shadow pass palette B (same id), DRAW
    {
        const std::vector<float> A = rows(10, 100.0f), B = rows(10, -500.0f);
        flushBatch();
        s_flushed.clear();
        s_app.clear();
        GXSkin_Palette(id, 0, 10, A.data());
        GXSkin_Draw(id, 0, 1);
        GXSkin_Palette(id, 0, 10, B.data());   // (no state change between: only the palette parts the batches)
        GXSkin_Draw(id, 0, 1);
        CHECK(runPipe() == 4, "two passes: 4 commands");
        flushBatch();   // (the frame's end)
        CHECK(s_app.size() == 4, "two passes: %zu runs drawn", s_app.size());
        CHECK(s_flushed.size() == 2, "two passes: %zu skinned batches flushed (the first not split off?)", s_flushed.size());
        if (s_flushed.size() == 2) {
            CHECK(s_flushed[0].runs == 2 && s_flushed[1].runs == 2, "runs per batch %u, %u", s_flushed[0].runs, s_flushed[1].runs);
            CHECK(s_flushed[0].pal == A, "the main pass's batch flushed without its own palette");
            CHECK(s_flushed[1].pal == B, "the shadow pass's batch flushed without its own palette");
        }
        // a palette in pieces (100 entries, 3 commands) between the passes: the open batch goes at the first piece, and
        // the second pass draws with the whole of the new one
        const std::vector<float> C = rows(100, 7.0f);
        s_flushed.clear();
        GXSkin_Palette(id, 0, 10, A.data());
        GXSkin_Draw(id, 0, 1);
        GXSkin_Palette(id, 0, 100, C.data());
        GXSkin_Draw(id, 0, 1);
        CHECK(runPipe() == 6, "pieces: 6 commands");
        flushBatch();
        CHECK(s_flushed.size() == 2 && s_flushed[0].pal == A && s_flushed[1].pal == C, "pieces: %zu batches", s_flushed.size());
        // the second pass's palette left out (another mesh's piece first): its draw is not made with the first's
        s_flushed.clear();
        s_app.clear();
        GXSkin_Palette(id, 0, 10, A.data());
        GXSkin_Draw(id, 0, 1);
        GXSkin_Palette(id2, 0, 10, B.data());
        GXSkin_Draw(id, 0, 1);
        runPipe();
        flushBatch();
        CHECK(s_app.size() == 2 && s_flushed.size() == 1 && s_flushed[0].pal == A, "foreign palette: %zu runs, %zu batches",
              s_app.size(), s_flushed.size());
    }

    // ---- FREE: 3 display frames later; drawn until then (a FIFO recorded before the FREE, played after it)
    GXSkin_Free(id);
    GXSkin_Free(id);   // (a replay's second)
    runPipe();
    for (int f = 0; f < 3; f++) {
        s_app.clear();
        GXSkin_Palette(id, 0, 10, pal.data());
        GXSkin_Draw(id, 0, 1);
        runPipe();
        CHECK(s_app.size() == 2, "not drawn %d frames after FREE (%zu runs)", f, s_app.size());
        skinFrameDone();
        CHECK(GXSkin_MeshState(id, pres) == GXSKIN_READY, "gone after %d frames", f);
        g_displayFrames++;
    }
    skinFrameDone();
    CHECK(GXSkin_MeshState(id, pres) == GXSKIN_FREE, "not gone after 3 frames");
    s_app.clear();
    GXSkin_Palette(id, 0, 10, pal.data());
    GXSkin_Draw(id, 0, 1);
    runPipe();
    CHECK(s_app.empty(), "drawn after the mesh went");
    // the slot again, a new generation; every slot taken: 0
    std::vector<uint32_t> ids;
    for (uint32_t i = 0; i < 1100; i++) {
        const uint32_t n = GXSkin_MeshNew();
        if (!n) break;
        CHECK((n & 0xFFFF) < 1024 && n > 1, "id %08x", n);
        if ((n & 0xFFFF) == (id & 0xFFFF)) CHECK((n >> 16) == 2, "reused slot's generation %u", n >> 16);
        ids.push_back(n);
    }
    CHECK(ids.size() == 1023, "%zu ids before full (1024 - 1 in use)", ids.size());
    CHECK(GXSkin_MeshNew() == 0, "full");

    // ---- emit paths: queued for the GX thread; a ring with NOPs to its end
    gxt::g_running = true;
    GXSkin_Free(ids[0]);
    CHECK(gxt::s_queued.size() == 12 && s_pipe.empty(), "queued: %zu", gxt::s_queued.size());
    CHECK(run(gxt::s_queued) == 1, "queued command");
    gxt::g_running = false;
    s_at = s_ring + sizeof s_ring - 10;   // 10 bytes to the end: a 16-byte DRAW starts at the ring's base
    memset(s_ring, 0xAA, sizeof s_ring);
    GXSkin_Draw(ids[1], 3, 4);
    CHECK(s_at == s_ring + 16, "after the wrap: %td", s_at - s_ring);
    bool nops = true;
    for (int i = 0; i < 10; i++) nops &= s_ring[sizeof s_ring - 10 + i] == 0;
    CHECK(nops && s_ring[0] == 0x50 && s_ring[1] == 3 && s_ring[7] == 8, "NOPs to the end, then the command");
    s_at = s_ring + 100;   // room: no NOPs
    GXSkin_Draw(ids[1], 3, 4);
    CHECK(s_at == s_ring + 116 && s_ring[100] == 0x50, "no NOPs with room");
    // ---- Pokemon XD records a FIFO with the GX thread running: into the ring, not the queue
    gxt::g_running = true;
    gxt::g_fifoRec = true;
    s_at = s_ring + 40;
    GXSkin_Free(ids[2]);
    CHECK(gxt::s_queued.empty() && s_pipe.empty() && s_at == s_ring + 52 && s_ring[40] == 0x50 && s_ring[41] == 4,
          "recorded: %zu queued, at %td", gxt::s_queued.size(), s_at - s_ring);
    gxt::g_running = false;
    gxt::g_fifoRec = false;
    s_at = nullptr;

    // ---- CanEmit
    skinListRecording(true);
    CHECK(GXSkin_CanEmit() == 0, "CanEmit while a list is made");
    skinListRecording(false);
    gxt::g_fifoRec = true;
    CHECK(GXSkin_CanEmit() == 0, "CanEmit while a FIFO is recorded with no redirect");
    s_at = s_ring;
    s_ringSays = 128u << 10;
    CHECK(GXSkin_CanEmit() == 1, "CanEmit while a FIFO of 128 KiB is recorded");
    s_ringSays = (128u << 10) - 32;
    CHECK(GXSkin_CanEmit() == 0, "CanEmit while a FIFO under 128 KiB is recorded");
    skinListRecording(true);
    s_ringSays = 1u << 20;
    CHECK(GXSkin_CanEmit() == 0, "CanEmit while a list is made during a FIFO recording");
    skinListRecording(false);
    s_at = nullptr;
    s_ringSays = 0;
    gxt::g_fifoRec = false;
    CHECK(GXSkin_CanEmit() == 1, "CanEmit after");

    if (s_fail) return printf("FAIL mesh_test: %d\n", s_fail), 1;
    printf("PASS mesh_test: build (7 parts, 1 kept), draw, rebake, palette pieces, two passes one id, rebake by texgen count, free after 3 frames (drawn till then), %zu ids,"
           " emit paths (XD's ring), CanEmit\n", ids.size() + 1);
    return 0;
}
