// gldk: programs. GL links GLSL at runtime; deko3d takes DKSH, which uam (deko3d's GLSL compiler, as a library)
// makes from GLSL that is written for it. This file rewrites sms_gx's GLSL 3.30 into that (checked against
// all 4426 shipped programs), compiles it on a
// worker thread with a big stack, and keeps the compiled code in a cache file.
//
// What the rewrite does:
//  - #version 460; uniform blocks get deko3d binding = their index in the program (the GL binding the game gives
//    them with glUniformBlockBinding is looked up at each draw).
//  - samplers get layout(binding = slot), slots 0.. in declaration order (arrays: one slot per element);
//    glUniform1i on a sampler sets which texture unit feeds the slot.
//  - every other uniform (uam refuses them) goes into one std140 block, binding kLooseBinding, in all stages,
//    with explicit offsets; glUniform* writes a copy, each draw uploads it.
//  - inputs and outputs get locations: vertex inputs from glBindAttribLocation, fragment outputs from
//    glBindFragDataLocation, varyings by name in the order the vertex shader declares them (vl_x and v_x are one).
//  - gl_ClipDistance[i] = e becomes ((gldk_clip & (1 << i)) != 0) ? (e) : 1.0 (deko3d turns all eight on; GL only
//    the ones glEnable'd), and every vertex stage writes all eight (deko3d has no way to turn the rest off, and a
//    stage that wrote two left the other six as register leftovers: long draws lost a sixth of their triangles).
#include <switch.h>

#include <algorithm>
#include <mutex>
#include <unordered_map>

#include "../../../../host/bottleneck.h"
#include "gldk_impl.h"
#include "gldk_rewrite.h"
#include "uam_api.h"

namespace gldk {

// ------------------------------------------------------------------ uam on its own thread
// A program's stages that the cache lacks go to the worker as one job. SMS_GX_DK_ASYNC_LINK (default 1):
// glLinkProgram returns at once and GL_COMPLETION_STATUS_KHR stays false till uam is done, so sms_gx's
// background compiles (SMS_GX_ASYNC_SHADERS) no longer hold the GL thread, and with it the frame, for
// uam's 80-330 ms; anything else that looks at the program (link status, a draw) waits as before.
// 0: every link waits for its compile, as before. The worker runs on SMS_GX_DK_COMPILE_CORE (default 2,
// the audio core, which idles most of a frame) below every other thread; -1: the process's default core.

struct LinkJob {
    std::vector<rw::StageSrc> stages;  // the rewritten program
    std::vector<uint64_t> hash;
    std::vector<char> need;            // stage not in the cache: compiled by the worker
    std::vector<uam::Result> res;
    bool done = false, started = false;  // (under g_mu)
};

namespace {

Thread g_thr;
Mutex g_mu;
CondVar g_cvJob, g_cvDone;
std::vector<std::shared_ptr<LinkJob>> g_queue;  // oldest first (under g_mu)
bool g_thrUp, g_quit;

void worker(void*) {
    uam::init(true);
    mutexLock(&g_mu);
    for (;;) {
        while (g_queue.empty() && !g_quit) condvarWait(&g_cvJob, &g_mu);
        if (g_quit) break;
        std::shared_ptr<LinkJob> j = g_queue.front();
        g_queue.erase(g_queue.begin());
        j->started = true;
        mutexUnlock(&g_mu);
        for (size_t k = 0; k < j->stages.size(); k++) {
            if (!j->need[k]) continue;
            const uint32_t st = j->stages[k].st;
            const uam::Stage us = st == DkStage_Vertex ? uam::Stage::Vertex : st == DkStage_Geometry ? uam::Stage::Geometry : uam::Stage::Fragment;
            j->res[k] = uam::compile(us, j->stages[k].src.c_str());
        }
        mutexLock(&g_mu);
        j->done = true;
        condvarWakeAll(&g_cvDone);
    }
    mutexUnlock(&g_mu);
    uam::shutdown();
}

int envInt(const char* name, int def) {
    const char* e = getenv(name);
    return e && *e ? atoi(e) : def;
}

bool startWorker() {
    if (g_thrUp) return true;
    mutexInit(&g_mu);
    condvarInit(&g_cvJob);
    condvarInit(&g_cvDone);
    g_quit = false;
    const int core = envInt("SMS_GX_DK_COMPILE_CORE", 2);
    // uam's GLSL front end recurses deeply: 8 MiB of stack
    if (R_FAILED(threadCreate(&g_thr, worker, nullptr, nullptr, 8 << 20, core >= 0 ? 0x3B : 0x2C, core >= 0 ? core : -2)) &&
        R_FAILED(threadCreate(&g_thr, worker, nullptr, nullptr, 8 << 20, 0x2C, -2)))
        return false;
    threadStart(&g_thr);
    g_thrUp = true;
    logmsg("gldk: shader compiles on %s%s", core >= 0 ? "core " : "the default core", core >= 0 ? std::to_string(core).c_str() : "");
    return true;
}

// ------------------------------------------------------------------ the cache

std::unordered_map<uint64_t, std::vector<uint8_t>> g_cache;
FILE* g_cacheFile;
std::string g_cachePath;
const char kCacheMagic[8] = {'G', 'L', 'D', 'K', 'S', 'H', '0', '1'};

uint64_t hashOf(uint32_t st, const std::string& s) {
    uint64_t h = 1469598103934665603ull ^ st;
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
}

// code memory: DKSH blobs one after the other in big blocks
std::vector<Mem> g_codeBlocks;
uint32_t g_codeOff;

bool codeTake(const std::vector<uint8_t>& dksh, DkShader& out) {
    const uint32_t need = alignUp(uint32_t(dksh.size()), DK_SHADER_CODE_ALIGNMENT);
    // deko3d: code must not sit in the last DK_SHADER_CODE_UNUSABLE_SIZE bytes of a block (the GPU prefetches past a program's end)
    const uint32_t tail = DK_SHADER_CODE_UNUSABLE_SIZE;
    if (g_codeBlocks.empty() || uint64_t(g_codeOff) + need + tail > g_codeBlocks.back().size) {
        Mem m = newMem(std::max<uint32_t>(4u << 20, need + tail), kCpuGpu | DkMemBlockFlags_Code);
        if (!m.b) return false;
        g_codeBlocks.push_back(m);
        g_codeOff = 0;
    }
    Mem& m = g_codeBlocks.back();
    memcpy(m.cpu + g_codeOff, dksh.data(), dksh.size());
    g_codeDirty = true;  // the GPU's instruction cache may still hold what this memory held before
    DkShaderMaker sm;
    dkShaderMakerDefaults(&sm, m.b, g_codeOff);
    dkShaderInitialize(&out, &sm);
    g_codeOff += need;
    return dkShaderIsValid(&out);
}

void cacheAdd(uint64_t h, const std::vector<uint8_t>& dksh) {
    if (g_cache.count(h)) return;  // (two programs in flight with one stage: the first one done keeps it)
    g_cache[h] = dksh;
    if (g_cacheFile) {
        const uint32_t len = uint32_t(dksh.size());
        fwrite(&h, 8, 1, g_cacheFile);
        fwrite(&len, 4, 1, g_cacheFile);
        fwrite(dksh.data(), 1, dksh.size(), g_cacheFile);
    }
}

// GL thread: the job's code into the program; the program is linked (or failed) after it
bool finishLink(Program& p, LinkJob& j) {
    std::vector<std::vector<uint8_t>> dksh(j.stages.size());
    for (size_t k = 0; k < j.stages.size(); k++) {
        if (!j.need[k]) {
            dksh[k] = g_cache[j.hash[k]];
            continue;
        }
        if (colo_bn_on) colo_bn_add(BN_COMPILE_N, 1);
        uam::Result& r = j.res[k];
        if (!r.ok) logmsg("gldk: compile failed: %s", r.log.c_str());
        if (!r.ok || r.dksh.empty()) {
            p.log = "stage " + std::to_string(j.stages[k].st) + " does not compile: " + r.log;
            g_stats.programsFailed++;
            return false;
        }
        cacheAdd(j.hash[k], r.dksh);
        dksh[k] = std::move(r.dksh);
    }
    for (size_t k = 0; k < j.stages.size() && k < 3; k++) {
        if (!codeTake(dksh[k], p.sh[p.nsh])) {
            p.log = "deko3d takes no shader from stage " + std::to_string(j.stages[k].st);
            g_stats.programsFailed++;
            return false;
        }
        p.stageMask |= 1u << j.stages[k].st;
        if (j.stages[k].st == DkStage_Vertex) p.vs = &p.sh[p.nsh];
        p.shp[p.nsh] = &p.sh[p.nsh];
        p.nsh++;
    }
    p.linked = p.ok = true;
    g_stats.programs++;
    return true;
}

}  // namespace

void shaderCacheOpen(const char* dir) {
    if (!dir || !*dir) return;
    g_cachePath = std::string(dir) + "/dk-shaders.bin";
    std::vector<uint8_t> d;
    if (FILE* f = fopen(g_cachePath.c_str(), "rb")) {
        fseek(f, 0, SEEK_END);
        d.resize(size_t(ftell(f)));
        fseek(f, 0, SEEK_SET);
        if (fread(d.data(), 1, d.size(), f) != d.size()) d.clear();
        fclose(f);
    }
    size_t p = 8;
    bool ok = d.size() >= 8 && !memcmp(d.data(), kCacheMagic, 8);
    size_t valid = ok ? 8 : 0;
    while (ok && p + 12 <= d.size()) {
        uint64_t h;
        uint32_t len;
        memcpy(&h, &d[p], 8);
        memcpy(&len, &d[p + 8], 4);
        if (p + 12 + len > d.size()) break;
        g_cache[h].assign(d.begin() + long(p + 12), d.begin() + long(p + 12 + len));
        p += 12 + len;
        valid = p;
    }
    if (ok && valid == d.size()) {
        g_cacheFile = fopen(g_cachePath.c_str(), "ab");
    } else {
        // new or damaged (a write cut short): start again with what read fine
        g_cacheFile = fopen(g_cachePath.c_str(), "wb");
        if (g_cacheFile) {
            fwrite(kCacheMagic, 8, 1, g_cacheFile);
            for (auto& [h, v] : g_cache) {
                const uint32_t len = uint32_t(v.size());
                fwrite(&h, 8, 1, g_cacheFile);
                fwrite(&len, 4, 1, g_cacheFile);
                fwrite(v.data(), 1, v.size(), g_cacheFile);
            }
        }
    }
    logmsg("gldk: %zu compiled shaders in %s", g_cache.size(), g_cachePath.c_str());
}

void shaderCacheClose() {
    if (g_cacheFile) fclose(g_cacheFile);
    g_cacheFile = nullptr;
    g_cache.clear();
}

void shaderShutdown() {
    if (g_thrUp) {
        mutexLock(&g_mu);
        g_quit = true;
        g_queue.clear();
        condvarWakeOne(&g_cvJob);
        condvarWakeAll(&g_cvDone);
        mutexUnlock(&g_mu);
        threadWaitForExit(&g_thr);
        threadClose(&g_thr);
        g_thrUp = false;
    }
    for (Mem& m : g_codeBlocks) freeMem(m);
    g_codeBlocks.clear();
    g_codeOff = 0;
    shaderCacheClose();
}

void shaderFlush() {
    if (g_cacheFile) fflush(g_cacheFile);
}

bool linkProgram(Program& p, GLuint name) {
    p.pending.reset();
    p.linked = p.ok = false;
    p.log.clear();
    p.locs.clear();
    p.attribOut.clear();
    p.uniformLoc.clear();
    p.blockNames.clear();
    p.nsh = p.stageMask = 0;
    p.vs = nullptr;
    p.fsPlain = true;
    std::vector<rw::StageSrc> in;
    for (GLuint sn : p.shaders) {
        Shader* s = g_shaders.get(sn);
        if (!s) continue;
        const uint32_t st = s->type == GL_VERTEX_SHADER ? DkStage_Vertex : s->type == GL_GEOMETRY_SHADER ? DkStage_Geometry : DkStage_Fragment;
        in.push_back({st, s->source});
        if (st == DkStage_Fragment && (s->source.find("discard") != std::string::npos || s->source.find("gl_FragDepth") != std::string::npos))
            p.fsPlain = false;
    }
    if (in.empty()) {
        p.log = "no shaders attached";
        return false;
    }
    rw::Rewritten rwp;
    if (!rw::rewriteProgram(p.attribLoc, p.fragLoc, in, rwp)) {
        p.log = rwp.error;
        g_stats.programsFailed++;
        return false;
    }
    p.blockNames = rwp.blocks;
    for (const auto& a : rwp.attribs) p.attribOut[a.first] = a.second;
    p.looseBytes = rwp.looseBytes;
    p.slots = rwp.slots;
    p.clipOff = rwp.clipOff;
    p.shadow.assign(rwp.looseBytes, 0);
    p.dirty = true;
    memset(p.unit, 0, sizeof p.unit);
    // the locations glGetUniformLocation hands out: one per element
    GLint base = 0;
    for (const rw::Item& it : rwp.items) {
        if (it.name == "gldk_clip") continue;
        p.uniformLoc[it.name] = base;
        for (uint32_t e = 0; e < it.count; e++) {
            Loc l;
            l.kind = it.kind;
            l.off = it.kind == 1 ? it.off + e : it.off + e * it.stride;
            l.comps = it.comps;
            l.cols = it.cols;
            l.stride = it.stride;
            l.remaining = it.count - e;
            p.locs[base + GLint(e)] = l;
        }
        base += GLint(it.count);
    }
    p.uniformNames.clear();
    for (const rw::Item& it : rwp.items)
        if (it.name != "gldk_clip") p.uniformNames[it.name] = it.n ? it.n : 1;
    auto j = std::make_shared<LinkJob>();
    j->stages = std::move(rwp.stages);
    size_t need = 0;
    for (const rw::StageSrc& s : j->stages) {
        const uint64_t h = hashOf(s.st, s.src);
        const bool have = g_cache.count(h) != 0;
        if (have) g_stats.programsCached++;
        j->hash.push_back(h);
        j->need.push_back(!have);
        need += !have;
    }
    j->res.resize(j->stages.size());
    (void)name;
    if (!need) return finishLink(p, *j);
    if (!startWorker()) {
        p.log = "no compile thread";
        g_stats.programsFailed++;
        return false;
    }
    mutexLock(&g_mu);
    g_queue.push_back(j);
    condvarWakeOne(&g_cvJob);
    mutexUnlock(&g_mu);
    p.pending = j;
    static const bool async = envInt("SMS_GX_DK_ASYNC_LINK", 1) != 0;
    if (!async) {
        linkWait(p);
        return p.ok;
    }
    return true;  // (link status and draws wait for it: linkWait through g_programs.get)
}

void linkWait(Program& p) {
    std::shared_ptr<LinkJob> j = std::move(p.pending);
    p.pending.reset();
    if (!j) return;
    mutexLock(&g_mu);
    if (!j->done) {
        const uint64_t t0 = armGetSystemTick();
        if (!j->started) {  // the one waited for goes first
            auto it = std::find(g_queue.begin(), g_queue.end(), j);
            if (it != g_queue.end()) {
                g_queue.erase(it);
                g_queue.insert(g_queue.begin(), j);
            }
        }
        while (!j->done && !g_quit) condvarWait(&g_cvDone, &g_mu);
        const uint64_t dt = armGetSystemTick() - t0;
        g_stats.compileSeconds += armTicksToNs(dt) / 1e9;
        if (colo_bn_on) colo_bn_add(BN_COMPILE, dt);  // (only what a thread waited: the frame's cost)
    }
    const bool done = j->done;
    mutexUnlock(&g_mu);
    if (!done) {  // (shut down meanwhile)
        p.log = "the compile thread ended";
        return;
    }
    if (!finishLink(p, *j)) logmsg("gldk: program does not link: %.400s", p.log.c_str());
}

// why (SMS_GX_DK_PREPASS): the depth pre-pass draws a batch's depth with this stage instead of the batch's own
// costly one. Compiled by the worker the first time (waited for, ~100 ms once), then read from dk-shaders.bin.
const DkShader* prepassFs() {
    static DkShader sh;
    static int state;  // 0 not tried, 1 there, -1 failed
    if (state) return state > 0 ? &sh : nullptr;
    state = -1;
    Program tmp;
    auto j = std::make_shared<LinkJob>();
    j->stages.push_back({DkStage_Fragment, "#version 460\nlayout (location = 0) out vec4 o;\nvoid main() { o = vec4(0.0); }\n"});
    j->hash.push_back(hashOf(DkStage_Fragment, j->stages[0].src));
    j->need.push_back(!g_cache.count(j->hash[0]));
    j->res.resize(1);
    if (j->need[0]) {
        if (!startWorker()) return nullptr;
        mutexLock(&g_mu);
        g_queue.insert(g_queue.begin(), j);
        condvarWakeOne(&g_cvJob);
        while (!j->done && !g_quit) condvarWait(&g_cvDone, &g_mu);
        const bool done = j->done;
        mutexUnlock(&g_mu);
        if (!done) return nullptr;
    }
    if (!finishLink(tmp, *j)) {
        logmsg("gldk: no depth pre-pass: its fragment stage failed: %.200s", tmp.log.c_str());
        return nullptr;
    }
    sh = tmp.sh[0];
    state = 1;
    return &sh;
}

bool linkDone(Program& p) {
    if (!p.pending) return true;
    mutexLock(&g_mu);
    const bool done = p.pending->done;
    mutexUnlock(&g_mu);
    if (done) linkWait(p);
    return done;
}

}  // namespace gldk

// (port patch 194-sms-gx-switch-dk-shaders-background) how many compiled stages dk-shaders.bin holds, -1 when the
// deko3d backend is not the one drawing: gx_shader.cpp loads the known programs behind the game only with a cache to
// load them from. GL thread, like everything in gldk (gx_shader.cpp asks through glt::sync).
extern "C" long sms_gx_dk_cached_stages() {
    return gldk::active() ? long(gldk::g_cache.size()) : -1;
}
