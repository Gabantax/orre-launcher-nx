// gldk: the deko3d device, command buffer segments, memory, descriptors and the window. See gldk.h.
#include <set>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <switch.h>

#include <algorithm>

#include "../../../../host/bottleneck.h"
#include "gldk_impl.h"
#include "gldk_gl.h"

namespace gldk {

Device D;
Stats g_stats;
bool g_rtDirty = true;
const Program* g_boundProg = nullptr;
bool g_imagesDirty = false;
bool g_codeDirty = false, g_dead = false;
Texture g_fb0, g_fb0z;

void gpuDied(const char* where);

namespace {

int g_dkMsgs;
std::string g_failure;
Texture g_black;
Mem g_qmem;
Mem g_bnmem;  // COLO_BOTTLENECK: two 16-byte reports per segment (null: off)
std::vector<uint32_t> g_qfree;
std::map<std::string, int> g_smpIds;
constexpr uint32_t kQueries = 8192;  // (99zn: SMS_GX_GPU_TIMES takes up to 2 x 2048 of them for one frame)
constexpr uint32_t kSubmitDraws = 256;  // a segment is sent after this many draws or kMaxSplits full barriers (400 and 150 failed when uploads piled up gpfifo entries)

void onDebug(void*, const char* ctx, DkResult r, const char* msg) {
    if (msg && strstr(msg, "error state") && !g_dead) gpuDied("deko3d reports an error state");
    if (g_dkMsgs++ < 40) {
        logmsg("gldk: deko3d reports (%s, result %d): %s", ctx ? ctx : "", int(r), msg ? msg : "");
    }
}

double nowSec() { return armTicksToNs(armGetSystemTick()) / 1e9; }

void addCmdMem(void* user, DkCmdBuf cb, size_t need) {
    Segment* s = static_cast<Segment*>(user);
    // (8 MiB: a list that outgrows its first memory block and goes on in a second one is where the GPU failed, at about 160 draws)
    Mem m = newMem(std::max<size_t>(need, 8u << 20), kCpuGpu);
    if (!m.b) return;
    s->cmdMem.push_back(m);
    dkCmdBufAddMemory(cb, m.b, 0, m.size);
}

void waitFence(Segment& s, int bnCounter) {
    if (!s.submitted) return;
    if (g_dead) {
        s.submitted = false;
        return;
    }
    const double t0 = nowSec();
    const uint64_t bn0 = colo_bn_tick();
    if (dkFenceWait(&s.fence, -1) != DkResult_Success) gpuDied("a fence wait");
    colo_bn_since(bnCounter, bn0);
    const double waited = nowSec() - t0;
    g_stats.waitSeconds += waited;
    // why: the launcher's title had a 1 s frame that stood before its first draw (present times: 984 ms from a present
    // to the next frame's first draw) with nothing to load: this names a long wait on the GPU when one is the cause
    static int s_slowWaits;
    if (waited > 0.05 && s_slowWaits < 32) {
        s_slowWaits++;
        logmsg("gldk: waited %.0f ms for the GPU (%s)", waited * 1000.0, bnCounter == BN_RING ? "a command list came round" : "a sync");
    }
    D.completed = std::max(D.completed, s.serial);
    s.submitted = false;
}

void beginSegment(uint32_t i) {
    Segment& s = D.seg[i];
    waitFence(s, BN_RING);
    // the list's memory came round: the GPU is past both its timestamps, so reading them waits for nothing
    if (s.bnArmed && !g_dead) {
        dkMemBlockFlushCpuCache(g_bnmem.b, i * 32, 32);
        uint64_t start, end;  // (a report is 16 bytes: a value, then the GPU timer)
        memcpy(&start, g_bnmem.cpu + i * 32 + 8, 8);
        memcpy(&end, g_bnmem.cpu + i * 32 + 24, 8);
        colo_bn_gpu(s.bnTag, s.bnCpu, start, end);
    }
    s.bnArmed = false;
    dkCmdBufClear(s.cmd);
    for (const Mem& m : s.cmdMem) dkCmdBufAddMemory(s.cmd, m.b, 0, m.size);
    s.uni.reset();
    s.stage.reset();
    s.draws = 0;
    s.splits = 0;
    collectGarbage();
    startList();
}

}  // namespace

// ------------------------------------------------------------------ memory

Mem newMem(uint64_t size, uint32_t flags) {
    Mem m;
    if (size == 0 || size > 0xF0000000ull) return m;
    DkMemBlockMaker mm;
    dkMemBlockMakerDefaults(&mm, D.dev, alignUp(uint32_t(size), DK_MEMBLOCK_ALIGNMENT));
    mm.flags = flags;
    const double t0 = nowSec();
    m.b = dkMemBlockCreate(&mm);
    // why: as at waitFence, a memory block taking long (the kernel maps it) would also stall a frame: logged by name
    static int s_slowBlocks;
    if (nowSec() - t0 > 0.05 && s_slowBlocks < 32) {
        s_slowBlocks++;
        logmsg("gldk: a memory block of %u KiB took %.0f ms", mm.size >> 10, (nowSec() - t0) * 1000.0);
    }
    if (!m.b) {
        logmsg("gldk: no memory block of %u KiB", mm.size >> 10);
        return m;
    }
    m.cpu = static_cast<uint8_t*>(dkMemBlockGetCpuAddr(m.b));
    m.gpu = dkMemBlockGetGpuAddr(m.b);
    m.size = mm.size;
    return m;
}

void freeMem(Mem& m) {
    if (m.b) dkMemBlockDestroy(m.b);
    m = Mem{};
}

void deferMem(Mem m) {
    if (m.b) deferDelete([m]() mutable { freeMem(m); });
}

DkGpuAddr Arena::take(uint32_t n, uint32_t align, uint8_t*& cpu) {
    if (slab.b) {
        const uint32_t at = alignUp(off, align);
        if (uint64_t(at) + n <= slab.size) {
            off = at + n;
            cpu = slab.cpu + at;
            return slab.gpu + at;
        }
    }
    if (!chunks.empty()) {
        Mem& c = chunks.back();
        const uint32_t at = alignUp(chunkOff, align);
        if (uint64_t(at) + n <= c.size) {
            chunkOff = at + n;
            cpu = c.cpu + at;
            return c.gpu + at;
        }
    }
    Mem c = newMem(std::max<uint64_t>(uint64_t(n) + align, 4u << 20), kCpuGpu);
    if (!c.b) return 0;
    chunks.push_back(c);
    chunkOff = n;
    cpu = c.cpu;
    return c.gpu;
}

void Arena::reset() {
    off = 0;
    chunkOff = 0;
    for (Mem& c : chunks) freeMem(c);
    chunks.clear();
}

DkGpuAddr uniTake(uint32_t n, uint32_t align, uint8_t*& cpu) { return D.seg[D.cur].uni.take(n, align, cpu); }
DkGpuAddr stageTake(uint32_t n, uint32_t align, uint8_t*& cpu) { return D.seg[D.cur].stage.take(n, align, cpu); }

// ------------------------------------------------------------------ serials and segments

void deferDelete(std::function<void()> fn) { D.garbage.push_back({D.serialNext, std::move(fn)}); }

// why: a frame of ~0.5 s behind the Orre Launcher's Pokédex (console 2026-12-23, "place: render 526") with no slow fence wait
// logged: a large run of deferred frees (dkMemBlockDestroy) is named here when one is the cause. Log only.
void collectGarbage() {
    if (D.garbage.empty()) return;
    const double t0 = nowSec();
    std::vector<Garbage> keep, run;
    for (Garbage& g : D.garbage) (g.serial <= D.completed ? run : keep).push_back(std::move(g));
    D.garbage = std::move(keep);
    for (Garbage& g : run) g.fn();
    static int s_slowRuns;
    if (nowSec() - t0 > 0.02 && s_slowRuns < 32) {
        s_slowRuns++;
        logmsg("gldk: %u deferred frees took %.0f ms", unsigned(run.size()), (nowSec() - t0) * 1000.0);
    }
}

uint64_t currentSerial() { return D.serialNext; }

bool serialDone(uint64_t serial) {
    if (serial == 0 || serial <= D.completed || g_dead) return true;
    if (serial >= D.serialNext) return false;
    for (Segment& s : D.seg)
        if (s.submitted && s.serial > D.completed && dkFenceWait(&s.fence, 0) == DkResult_Success) D.completed = std::max(D.completed, s.serial);
    return serial <= D.completed;
}

void waitSerial(uint64_t serial) {
    if (serial == 0 || serial <= D.completed) return;
    if (serial >= D.serialNext) submit();
    if (serial <= D.completed) return;
    Segment* best = nullptr;
    for (Segment& s : D.seg)
        if (s.submitted && s.serial >= serial && (!best || s.serial < best->serial)) best = &s;
    if (best) waitFence(*best, BN_SYNC);
    collectGarbage();
}

extern "C" void colo_crash_message(const char* what);  // host/horizon.c: report, on-screen error, exit

void gpuDied(const char* where) {
    if (g_dead) return;
    g_dead = true;
    logmsg("gldk: the GPU failed (%s) at draw %u, program %u, framebuffer %u: nothing is sent to it from here", where,
           g_stats.draws, S.prog, S.drawFbo);
    // a frozen picture with no word is worse than a stop: the player restarts the game
    char msg[200];
    snprintf(msg, sizeof msg, "The graphics chip stopped answering (%s). Please start the game again.", where);
    colo_crash_message(msg);
}

void submit() {
    Segment& s = D.seg[D.cur];
    // a list the GPU rejected or faulted on leaves the queue in an error state without a word (deko3d's warnings are off in the
    // release library); the next flush then aborts the whole process: look first, and name the submit that did it
    if (!g_dead && dkQueueIsInErrorState(D.queue))
    {
        char why[160];
        snprintf(why, sizeof why, "the queue was in an error state at the submit after submit number %u", g_stats.submits);
        gpuDied(why);
    }
    if (g_dead) {  // nothing runs any more: the recorded commands are dropped
        dkCmdBufClear(s.cmd);
        for (const Mem& m : s.cmdMem) dkCmdBufAddMemory(s.cmd, m.b, 0, m.size);
        s.uni.reset();
        s.stage.reset();
        s.bnOpen = false;
        D.completed = D.serialNext;  // so that no wait and no garbage waits for it
        collectGarbage();
        startList();
        return;
    }
    if (s.bnOpen) {
        dkCmdBufReportCounter(s.cmd, DkCounter_Timestamp, g_bnmem.gpu + D.cur * 32 + 16);
        s.bnArmed = true;
        s.bnOpen = false;
    }
    dkCmdBufSignalFence(s.cmd, &s.fence, true);
    const DkCmdList l = dkCmdBufFinishList(s.cmd);
    const double q0 = nowSec();
    dkQueueSubmitCommands(D.queue, l);
    dkQueueFlush(D.queue);
    // why: as at collectGarbage: a submit that blocks (the queue's ring full while the GPU is behind) named. Log only.
    static int s_slowSubmits;
    if (nowSec() - q0 > 0.02 && s_slowSubmits < 32) {
        s_slowSubmits++;
        logmsg("gldk: a submit took %.0f ms", (nowSec() - q0) * 1000.0);
    }
    s.serial = D.serialNext++;
    s.submitted = true;
    g_stats.submits++;
    D.cur = (D.cur + 1) % kSegments;
    beginSegment(D.cur);
}

void waitIdle() {
    waitSerial(D.serialNext);  // submits the recorded segment and waits for the last one
    D.completed = std::max(D.completed, D.serialNext - 1);
    collectGarbage();
}

void noteDraw() {
    g_stats.draws++;
    if (++D.seg[D.cur].draws >= kSubmitDraws || D.seg[D.cur].splits >= kMaxSplits) submit();
}

// why (99zt, SMS_GX_DK_TILED=1 on, off by default until seen on the console): deko3d 0.5.0 sets the tiled cache up
// (128x128 tiles, gpu_3d_base.cpp) but never turns it on. With it the GPU bins a pass's primitives by screen tile and
// keeps a tile's colour and depth in the L2 while it draws all of them: the 5-8x overdraw of a battle frame (log
// 2026-12-20) then costs ROP/depth bandwidth about once per tile instead of once per layer (fragment shading stays the
// same). Every barrier flushes it first (barrier() in gldk_impl.h), deko3d itself at fences. SMS_GX_DK_TILE_SIZE=WxH
// (powers of two, 16-16384; default 128x128) for a sweep. SwitchWakerHD has the same switch (WWHD_DK_TILED_CACHE), also
// unmeasured.
bool tiledCache() {
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("SMS_GX_DK_TILED");
        on = e && *e && atoi(e) != 0;
        logmsg("gldk: tiled cache %s (SMS_GX_DK_TILED)", on ? "on" : "off");
    }
    return on != 0;
}
static void tiledCacheSetup() {
    static int w = 0, h = 0;
    if (!w) {
        w = h = 128;
        if (const char* e = getenv("SMS_GX_DK_TILE_SIZE")) {
            int a = 0, b = 0;
            const int n = sscanf(e, "%dx%d", &a, &b);
            if (n == 1) b = a;
            auto pow2 = [](int v) { return v >= 16 && v <= 16384 && !(v & (v - 1)); };
            if (n >= 1 && pow2(a) && pow2(b)) { w = a; h = b; }
            else logmsg("gldk: SMS_GX_DK_TILE_SIZE=%s left out (WxH, powers of two from 16 to 16384)", e);
        }
        if (tiledCache()) logmsg("gldk: tiled cache tiles %dx%d", w, h);
    }
    if (tiledCache()) {
        if (w != 128 || h != 128) dkCmdBufSetTileSize(cmd(), uint32_t(w), uint32_t(h));
        dkCmdBufTiledCacheOp(cmd(), DkTiledCacheOp_Enable);
    }
}

void startList() {
    Segment& bs = D.seg[D.cur];
    // (made at the first list after the counter came on: the setting is read at the game's first frame, after the device)
    if (colo_bn_on && !g_bnmem.b) g_bnmem = newMem(kSegments * 32, kCpuRead);
    bs.bnOpen = colo_bn_on && g_bnmem.b && !g_dead;
    if (bs.bnOpen) {
        bs.bnTag = g_stats.frames;
        bs.bnCpu = colo_bn_tick();
        dkCmdBufReportCounter(bs.cmd, DkCounter_Timestamp, g_bnmem.gpu + D.cur * 32);
    }
    tiledCacheSetup();  // (99zt)
    dkCmdBufBindImageDescriptorSet(cmd(), D.desc.gpu, kImgDescs);
    dkCmdBufBindSamplerDescriptorSet(cmd(), D.desc.gpu + kImgDescs * sizeof(DkImageDescriptor), kSmpDescs);
    D.descDirty = true;
    g_rtDirty = true;
    g_boundProg = nullptr;
}

// ------------------------------------------------------------------ the image heap and descriptors

bool heapAlloc(uint64_t size, uint32_t align, uint32_t& off) {
    align = std::max<uint32_t>(align, 256);
    size = alignUp64(size, 256);
    for (auto it = D.heapFree.begin(); it != D.heapFree.end(); ++it) {
        const uint64_t start = alignUp64(it->first, align), end = uint64_t(it->first) + it->second;
        if (start + size > end) continue;
        const uint32_t blockOff = it->first, blockSize = it->second;
        D.heapFree.erase(it);
        if (start > blockOff) D.heapFree[blockOff] = uint32_t(start - blockOff);
        if (start + size < end) D.heapFree[uint32_t(start + size)] = uint32_t(end - (start + size));
        (void)blockSize;
        off = uint32_t(start);
        D.heapUsed += uint32_t(size);
        return true;
    }
    return false;
}

void heapFree(uint32_t off, uint64_t size) {
    size = alignUp64(size, 256);
    D.heapUsed -= uint32_t(size);
    auto next = D.heapFree.lower_bound(off);
    if (next != D.heapFree.end() && off + size == next->first) {
        size += next->second;
        next = D.heapFree.erase(next);
    }
    if (next != D.heapFree.begin()) {
        auto prev = std::prev(next);
        if (prev->first + prev->second == off) {
            prev->second += uint32_t(size);
            return;
        }
    }
    D.heapFree[off] = uint32_t(size);
}

int allocImageDesc() {
    if (!D.imgFree.empty()) {
        const int i = D.imgFree.back();
        D.imgFree.pop_back();
        return i;
    }
    return D.imgNext < int(kImgDescs) ? D.imgNext++ : -1;
}

int allocSamplerDesc() {
    if (!D.smpFree.empty()) {
        const int i = D.smpFree.back();
        D.smpFree.pop_back();
        return i;
    }
    return D.smpNext < int(kSmpDescs) ? D.smpNext++ : -1;
}

void freeImageDesc(int i) {
    deferDelete([i] { D.imgFree.push_back(i); });
}

bool makeImage(Texture& t, DkImageFormat fmt, uint32_t w, uint32_t h, uint32_t levels, uint32_t flags) {
    DkImageLayoutMaker lm;
    dkImageLayoutMakerDefaults(&lm, D.dev);
    lm.flags = flags;
    lm.format = fmt;
    lm.dimensions[0] = w;
    lm.dimensions[1] = h;
    lm.mipLevels = levels;
    // why: a block-compressed image that is 8 block rows high or less must be one GOB tall: with the default tile size the copy engine
    // wrote the second GOB column 1024 bytes in while the image's size is 1024 (a 64x32 BC1 filled the next image's memory)
    if ((fmt == DkImageFormat_RGB_BC1 || fmt == DkImageFormat_RGBA_BC1 || fmt == DkImageFormat_RGBA_BC3 || fmt == DkImageFormat_RGBA_BC7_Unorm) &&
        (h + 3) / 4 <= 8) {
        lm.flags |= DkImageFlags_CustomTileSize;
        lm.tileSize = DkTileSize_OneGob;
    }
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &lm);
    const uint64_t size = dkImageLayoutGetSize(&layout);
    const uint32_t align = dkImageLayoutGetAlignment(&layout);
    uint32_t off;
    if (!heapAlloc(size, align, off)) {
        static int s_fullWaits;  // why: this wait drains the GPU in the middle of a frame (see waitFence's slow-wait line)
        if (s_fullWaits++ < 32) logmsg("gldk: the image memory is full (%u MiB of %u in use) for a %ux%u image: waiting for the GPU to free some", D.heapUsed >> 20, D.heapMiB, w, h);
        waitIdle();  // frees what the GPU was still using
        if (!heapAlloc(size, align, off)) {
            logmsg("gldk: the image memory is full (%u MiB of %u in use) for a %ux%u image", D.heapUsed >> 20, D.heapMiB, w, h);
            return false;
        }
    }
    dkImageInitialize(&t.img, &layout, D.heap.b, off);
    dkImageViewDefaults(&t.view, &t.img);
    t.fmt = fmt;
    t.w = w;
    t.h = h;
    t.levels = levels;
    t.heapOff = off;
    t.heapSize = size;
    t.inHeap = true;
    t.made = true;
    return true;
}

void releaseImage(Texture& t) {
    if (t.inHeap) {
        const uint32_t off = t.heapOff;
        const uint64_t size = t.heapSize;
        deferDelete([off, size] { heapFree(off, size); });
    }
    for (auto& d : t.descs) freeImageDesc(d.second);
    t.descs.clear();
    t.inHeap = false;
    t.made = false;
}

uint32_t imageDescriptor(Texture& t) {
    const int base = std::clamp(t.baseLevel, 0, int(t.levels) - 1);
    int count = std::max(1, std::min(int(t.levels) - base, t.maxLevel - base + 1));
    const uint32_t key = uint32_t(base) << 16 | uint32_t(count);
    auto it = t.descs.find(key);
    if (it != t.descs.end()) return uint32_t(it->second);
    const int i = allocImageDesc();
    if (i < 0) {
        logmsg("gldk: out of image descriptors");
        return 0;
    }
    DkImageView v = t.view;
    v.mipLevelOffset = uint8_t(base);
    v.mipLevelCount = uint8_t(count);
    for (int c = 0; c < 4; c++) v.swizzle[c] = t.swz[c];  // (patch 127) only for sampling: render targets bind t.view

    dkImageDescriptorInitialize(&D.imgDesc[i], &v, false, false);
    D.descDirty = true;
    t.descs[key] = i;
    return uint32_t(i);
}

static DkWrapMode wrapOf(GLenum w) {
    switch (w) {
        case GL_CLAMP_TO_EDGE: return DkWrapMode_ClampToEdge;
        case GL_MIRRORED_REPEAT: return DkWrapMode_MirroredRepeat;
        case GL_CLAMP_TO_BORDER: return DkWrapMode_ClampToBorder;
        case 0x2900: return DkWrapMode_Clamp;  // GL_CLAMP
        default: return DkWrapMode_Repeat;
    }
}

// why: this ran for every texture of every draw and built a DkSampler, a string key and a map lookup each time (a third of the GL
// thread's time while the game waits for it); the draws use a handful of samplers, so the last few are matched by their GL values
static uint32_t samplerDescriptorSlow(const SamplerParams& p);
static bool sameSampler(const SamplerParams& a, const SamplerParams& b) {
    return a.minF == b.minF && a.magF == b.magF && a.wrapS == b.wrapS && a.wrapT == b.wrapT && a.minLod == b.minLod && a.maxLod == b.maxLod &&
           a.bias == b.bias && a.aniso == b.aniso;
}

struct SmpHit {
    SamplerParams p;
    uint32_t id = 0;
    bool used = false;
};
static SmpHit g_smpHits[16];  // (cleared with g_smpIds: the ids belong to one device)
static uint32_t g_smpHitNext = 0;

uint32_t samplerDescriptor(const SamplerParams& p) {
    for (const SmpHit& h : g_smpHits)
        if (h.used && sameSampler(h.p, p)) return h.id;
    const uint32_t id = samplerDescriptorSlow(p);
    g_smpHits[g_smpHitNext++ % 16] = SmpHit{p, id, true};
    return id;
}

static uint32_t samplerDescriptorSlow(const SamplerParams& p) {
    DkSampler s;
    memset(&s, 0, sizeof s);  // the key below is the struct's bytes, padding included
    dkSamplerDefaults(&s);
    switch (p.minF) {
        case GL_NEAREST: s.minFilter = DkFilter_Nearest; s.mipFilter = DkMipFilter_None; break;
        case GL_LINEAR: s.minFilter = DkFilter_Linear; s.mipFilter = DkMipFilter_None; break;
        case GL_NEAREST_MIPMAP_NEAREST: s.minFilter = DkFilter_Nearest; s.mipFilter = DkMipFilter_Nearest; break;
        case GL_LINEAR_MIPMAP_NEAREST: s.minFilter = DkFilter_Linear; s.mipFilter = DkMipFilter_Nearest; break;
        case GL_NEAREST_MIPMAP_LINEAR: s.minFilter = DkFilter_Nearest; s.mipFilter = DkMipFilter_Linear; break;
        default: s.minFilter = DkFilter_Linear; s.mipFilter = DkMipFilter_Linear; break;
    }
    s.magFilter = p.magF == GL_NEAREST ? DkFilter_Nearest : DkFilter_Linear;
    s.wrapMode[0] = wrapOf(p.wrapS);
    s.wrapMode[1] = wrapOf(p.wrapT);
    s.wrapMode[2] = DkWrapMode_Repeat;
    s.lodClampMin = std::max(0.0f, p.minLod);
    s.lodClampMax = std::max(s.lodClampMin, p.maxLod);
    s.lodBias = p.bias;
    s.maxAnisotropy = std::max(1.0f, p.aniso);
    const std::string key(reinterpret_cast<const char*>(&s), sizeof s);
    auto it = g_smpIds.find(key);
    if (it != g_smpIds.end()) return uint32_t(it->second);
    const int i = allocSamplerDesc();
    if (i < 0) {
        logmsg("gldk: out of sampler descriptors");
        return 0;
    }
    dkSamplerDescriptorInitialize(&D.smpDesc[i], &s);
    D.descDirty = true;
    g_smpIds[key] = i;
    return uint32_t(i);
}

// ------------------------------------------------------------------ query reports

uint32_t queryAlloc() {
    if (g_qfree.empty()) return ~0u;
    const uint32_t s = g_qfree.back();
    g_qfree.pop_back();
    return s;
}
void queryFree(uint32_t slot) {
    if (slot != ~0u) g_qfree.push_back(slot);
}
uint8_t* queryCpu(uint32_t slot) { return g_qmem.cpu + size_t(slot) * 16; }
DkGpuAddr queryGpu(uint32_t slot) { return g_qmem.gpu + size_t(slot) * 16; }
void queryInvalidate(uint32_t slot) { dkMemBlockFlushCpuCache(g_qmem.b, slot * 16, 16); }

// ------------------------------------------------------------------ the window

void recreateWindowTargets() {
    releaseImage(g_fb0z);
    g_fb0z = Texture{};
    g_fb0z.depth = true;
    g_fb0z.window = true;
    g_fb0z.ifmt = GL_DEPTH_COMPONENT24;
    makeImage(g_fb0z, DkImageFormat_Z24S8, D.winW, D.winH, 1, DkImageFlags_UsageRender);
    if (D.headless) {
        releaseImage(g_fb0);
        g_fb0 = Texture{};
        g_fb0.window = true;
        g_fb0.ifmt = GL_RGBA8;
        makeImage(g_fb0, DkImageFormat_RGBA8_Unorm, D.winW, D.winH, 1, DkImageFlags_UsageRender | DkImageFlags_Usage2DEngine);
    }
    g_rtDirty = true;
}

static bool makeSwapchain() {
    if (D.swapchain) {
        waitIdle();
        dkSwapchainDestroy(D.swapchain);
        D.swapchain = nullptr;
        freeMem(D.swapMem);
    }
    NWindow* win = nwindowGetDefault();
    // what SDL (the launcher's window surface) or the shader screen left on the window: deko3d configures its own buffers
    // and fails, by aborting, when the window still holds earlier ones
    nwindowReleaseBuffers(win);
    nwindowSetDimensions(win, D.winW, D.winH);
    DkImageLayoutMaker lm;
    dkImageLayoutMakerDefaults(&lm, D.dev);
    lm.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine;
    lm.format = DkImageFormat_RGBA8_Unorm;
    lm.dimensions[0] = D.winW;
    lm.dimensions[1] = D.winH;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &lm);
    const uint32_t align = std::max<uint32_t>(dkImageLayoutGetAlignment(&layout), DK_MEMBLOCK_ALIGNMENT);
    const uint32_t stride = alignUp(uint32_t(dkImageLayoutGetSize(&layout)), align);
    D.swapMem = newMem(uint64_t(stride) * 3, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    if (!D.swapMem.b) return false;
    const DkImage* ptrs[3];
    for (int i = 0; i < 3; i++) {
        dkImageInitialize(&D.swapImg[i], &layout, D.swapMem.b, uint32_t(i) * stride);
        ptrs[i] = &D.swapImg[i];
    }
    DkSwapchainMaker sm;
    dkSwapchainMakerDefaults(&sm, D.dev, win, ptrs, 3);
    D.swapchain = dkSwapchainCreate(&sm);
    if (!D.swapchain) return false;
    dkSwapchainSetSwapInterval(D.swapchain, D.vsync ? 1 : 0);
    D.swapW = D.winW;
    D.swapH = D.winH;
    D.swapFrameBegun = false;
    return true;
}

bool acquireDefaultFramebuffer() {
    if (D.headless || D.swapFrameBegun) return true;
    if (!D.swapchain || D.swapW != D.winW || D.swapH != D.winH) {
        if (!makeSwapchain()) {
            logmsg("gldk: no swapchain for the window");
            return false;
        }
    }
    // what is recorded goes first: the acquire sits between it and what follows in the queue
    submit();
    const uint64_t bn0 = colo_bn_tick();
    D.swapSlot = dkQueueAcquireImage(D.queue, D.swapchain);
    colo_bn_since(BN_PRESENT, bn0);
    g_fb0.img = D.swapImg[D.swapSlot];
    dkImageViewDefaults(&g_fb0.view, &g_fb0.img);
    g_fb0.w = D.winW;
    g_fb0.h = D.winH;
    g_fb0.levels = 1;
    g_fb0.made = true;
    g_rtDirty = true;
    D.swapFrameBegun = true;
    return true;
}


void presentFrame() {
    g_stats.frames++;
    if (D.headless) {
        submit();
        return;
    }
    if (!D.swapFrameBegun) {
        submit();  // a frame that drew nothing into the window shows nothing new
        return;
    }
    submit();
    const uint64_t bn0 = colo_bn_tick();
    dkQueuePresentImage(D.queue, D.swapchain, D.swapSlot);
    colo_bn_since(BN_PRESENT, bn0);
    colo_bn_presented(g_stats.frames);
    D.swapFrameBegun = false;
    D.swapSlot = -1;
    g_rtDirty = true;
}

// ------------------------------------------------------------------ start and stop

namespace {

bool fail(const char* why) {
    g_failure = why;
    logmsg("gldk: %s", why);
    return false;
}

}  // namespace

// ------------------------------------------------------------------ SMS_GX_DK_CITRON (emulator only)

// why: test aid for the emulator Citron (citron-neo 7040a2cf65), default off; the console never needs it.
// deko3d uploads all its MME macros as one block (instruction pointer 0, MmeMacro_SetupCmds in
// dkQueueCreate) and binds each macro's start inside it. Citron keeps uploaded code by the pointer
// written before the upload (maxwell_3d.cpp:424-426), so the first call of every macro but the first
// takes the "mid method" path of MacroEngine::Execute (src/video_core/macro.cpp:1655-1658): it keeps a
// reference into uploaded_macro_code, an ankerl::unordered_dense::map (values in one std::vector),
// then inserts the new key. The insert grows that vector, the reference dangles and code.resize() gets
// a garbage size: std::length_error / std::bad_alloc on Citron's GPU thread ("Stopping GPU execution
// after resource failure"), at the first macro setup3DEngine calls. Mesa uploads each macro at its own
// pointer, so the GL path never goes there.
// Workaround: the channel deko3d's queue makes gets one GPFIFO entry of ours in front of deko3d's
// first one. It inserts keys 1..kCitronMacroKeys into that map (pointer k, one instruction word) and
// erases them again (pointer k once more): erasing keeps the vector's capacity, so the inserts of the
// later macro starts (at most 128, the start address table) never reallocate. deko3d then binds the
// 3D class and uploads its macros over all of it, as without this entry.
namespace {

constexpr uint32_t kCitronMacroKeys = 256;
thread_local bool t_primeChannel = false;  // set on our thread only while dkQueueCreate runs
Mem g_citronMem;
uint32_t g_citronWords = 0;
bool g_citronPrimed = false;

// the entry's words: Maxwell 3D on subchannel 0, then load_mme writes (method 0x45 instruction
// pointer, 0x46 instruction), each as a one-word increasing-method header
bool citronMakeEntry() {
    if (g_citronMem.b) return true;
    g_citronMem = newMem(4096 * 2, kCpuGpu);
    if (!g_citronMem.b) return false;
    uint32_t* w = reinterpret_cast<uint32_t*>(g_citronMem.cpu);
    uint32_t n = 0;
    auto put = [&](uint32_t method, uint32_t value) {
        w[n++] = 0x20000000u | (1u << 16) | (0u << 13) | method;  // increasing, 1 word, subchannel 0
        w[n++] = value;
    };
    put(0x0, 0xB197);  // bind object: MAXWELL_B (3D)
    for (uint32_t k = 1; k <= kCitronMacroKeys; k++) {
        put(0x45, k);  // instruction pointer k (Citron: ClearCode(k), nothing there)
        put(0x46, 0);  // one word at k (Citron: AddCode(k): the map grows)
    }
    for (uint32_t k = 1; k <= kCitronMacroKeys; k++) put(0x45, k);  // ClearCode(k): erased, capacity kept
    put(0x45, 0);
    g_citronWords = n;
    return n * 4 <= g_citronMem.size;
}

}  // namespace

}  // namespace gldk

extern "C" Result __real_nvGpuChannelCreate(NvGpuChannel* c, struct NvAddressSpace* as, NvChannelPriority prio);
// (every __wrap_<name> in libsms_gx.a is linked with --wrap=<name>: tools/link_switch.py; deko3d's
// Queue::initialize calls it, Mesa's channel is made before and never while t_primeChannel is set)
extern "C" Result __wrap_nvGpuChannelCreate(NvGpuChannel* c, struct NvAddressSpace* as, NvChannelPriority prio) {
    const Result rc = __real_nvGpuChannelCreate(c, as, prio);
    if (R_SUCCEEDED(rc) && gldk::t_primeChannel) {
        gldk::t_primeChannel = false;
        const Result r2 = nvGpuChannelAppendEntry(c, gldk::g_citronMem.gpu, gldk::g_citronWords, 0, 0);
        gldk::g_citronPrimed = R_SUCCEEDED(r2);
        if (!gldk::g_citronPrimed) gldk::logmsg("gldk: SMS_GX_DK_CITRON: no GPFIFO entry (rc 0x%x)", unsigned(r2));
    }
    return rc;
}

namespace gldk {

bool deviceInit(const InitInfo& info) {
    D = Device{};
    g_dkMsgs = 0;
    g_dead = false;
    g_stats = Stats{};
    g_smpIds.clear();
    for (SmpHit& h : g_smpHits) h.used = false;
    D.headless = info.headless;
    D.vsync = info.vsync;
    D.winW = std::max<uint32_t>(info.width, 16);
    D.winH = std::max<uint32_t>(info.height, 16);
    D.heapMiB = info.heapMiB ? info.heapMiB : 1024;
    DkDeviceMaker dm;
    dkDeviceMakerDefaults(&dm);
    dm.cbDebug = onDebug;
    dm.flags = DkDeviceFlags_OriginLowerLeft | DkDeviceFlags_DepthMinusOneToOne;
    D.dev = dkDeviceCreate(&dm);
    if (!D.dev) return fail("no deko3d device");
    DkQueueMaker qm;
    dkQueueMakerDefaults(&qm, D.dev);
    qm.flags = DkQueueFlags_Graphics;
    const char* citronEnv = getenv("SMS_GX_DK_CITRON");
    const bool citron = citronEnv && *citronEnv && strcmp(citronEnv, "0");
    if (citron) {  // (emulator only, see SMS_GX_DK_CITRON above)
        g_citronPrimed = false;
        if (citronMakeEntry()) t_primeChannel = true;
        else logmsg("gldk: SMS_GX_DK_CITRON: no memory for the entry");
    }
    D.queue = dkQueueCreate(&qm);
    if (citron)
        logmsg("gldk: SMS_GX_DK_CITRON: macro map primed (%u keys, %u words): %s", kCitronMacroKeys, g_citronWords,
               g_citronPrimed ? "yes" : "no");
    t_primeChannel = false;
    if (!D.queue) return fail("no queue");
    for (Segment& s : D.seg) {
        DkCmdBufMaker cm;
        dkCmdBufMakerDefaults(&cm, D.dev);
        cm.userData = &s;
        cm.cbAddMem = addCmdMem;
        s.cmd = dkCmdBufCreate(&cm);
        s.uni.slab = newMem(kUniSlab, kCpuGpu);
        s.stage.slab = newMem(kStageSlab, kCpuGpu);
        if (!s.cmd || !s.uni.slab.b || !s.stage.slab.b) return fail("no command buffer memory");
    }
    D.heap = newMem(uint64_t(D.heapMiB) << 20, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    if (!D.heap.b) return fail("no image memory");
    D.heapFree[0] = D.heap.size;
    D.desc = newMem(kImgDescs * sizeof(DkImageDescriptor) + kSmpDescs * sizeof(DkSamplerDescriptor), kCpuGpu);
    g_qmem = newMem(kQueries * 16, kCpuRead);
    if (!D.desc.b || !g_qmem.b) return fail("no descriptor memory");
    D.imgDesc = reinterpret_cast<DkImageDescriptor*>(D.desc.cpu);
    D.smpDesc = reinterpret_cast<DkSamplerDescriptor*>(D.desc.cpu + kImgDescs * sizeof(DkImageDescriptor));
    g_qfree.clear();  // (a second init in one process: the launcher makes its screen again on a dock change)
    for (uint32_t i = kQueries; i-- > 0;) g_qfree.push_back(i);
    snprintf(D.name, sizeof D.name, "NVIDIA Tegra X1 (deko3d)");
    D.cur = 0;
    startList();
    D.ready = true;
    recreateWindowTargets();
    // descriptor 0: a black texture for slots without one (GL samples (0,0,0,1) there); sampler 0: the defaults
    g_black = Texture{};
    if (!makeImage(g_black, DkImageFormat_RGBA8_Unorm, 1, 1, 1, DkImageFlags_UsageRender | DkImageFlags_Usage2DEngine))
        return fail("no black texture");
    {
        uint8_t* cpu;
        const DkGpuAddr a = stageTake(4, 256, cpu);
        const uint8_t px[4] = {0, 0, 0, 255};
        memcpy(cpu, px, 4);
        const DkImageRect r = {0, 0, 0, 1, 1, 1};
        const DkCopyBuf src = {a, 0, 0};
        dkCmdBufCopyBufferToImage(cmd(), &src, &g_black.view, &r, 0);
        g_imagesDirty = true;
    }
    g_black.maxLevel = 0;
    imageDescriptor(g_black);
    samplerDescriptor(SamplerParams{});
    submit();
    waitIdle();
    return true;
}

void deviceShutdown() {
    if (!D.dev) return;
    if (D.ready) waitIdle();
    g_failure.clear();
    for (Garbage& g : D.garbage) g.fn();  // memory the GPU was still to read: it is not any more
    D.garbage.clear();
    releaseImage(g_fb0);
    releaseImage(g_fb0z);
    if (D.swapchain) dkSwapchainDestroy(D.swapchain);
    for (Segment& s : D.seg) {
        if (s.cmd) dkCmdBufDestroy(s.cmd);
        s.uni.reset();
        s.stage.reset();
        freeMem(s.uni.slab);
        freeMem(s.stage.slab);
        for (Mem& m : s.cmdMem) freeMem(m);
    }
    freeMem(D.swapMem);
    freeMem(D.heap);
    freeMem(D.desc);
    freeMem(g_qmem);
    freeMem(g_bnmem);
    if (D.queue) dkQueueDestroy(D.queue);
    freeMem(g_citronMem);  // (after the queue: its first entry read it)
    dkDeviceDestroy(D.dev);
    D = Device{};
}

const char* failureText() { return g_failure.c_str(); }

}  // namespace gldk
