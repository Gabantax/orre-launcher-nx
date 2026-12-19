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

namespace {

// ------------------------------------------------------------------ uam on its own thread

struct Job {
    uam::Stage stage;
    const std::string* src;
    uam::Result res;
};
Thread g_thr;
Mutex g_mu;
CondVar g_cvJob, g_cvDone;
Job* g_job;
bool g_thrUp, g_quit, g_haveJob, g_jobDone;

void worker(void*) {
    uam::init(true);
    mutexLock(&g_mu);
    for (;;) {
        while (!g_haveJob && !g_quit) condvarWait(&g_cvJob, &g_mu);
        if (g_quit) break;
        Job* j = g_job;
        mutexUnlock(&g_mu);
        j->res = uam::compile(j->stage, j->src->c_str());
        mutexLock(&g_mu);
        g_haveJob = false;
        g_jobDone = true;
        condvarWakeAll(&g_cvDone);
    }
    mutexUnlock(&g_mu);
    uam::shutdown();
}

bool startWorker() {
    if (g_thrUp) return true;
    mutexInit(&g_mu);
    condvarInit(&g_cvJob);
    condvarInit(&g_cvDone);
    g_quit = g_haveJob = g_jobDone = false;
    // uam's GLSL front end recurses deeply: 8 MiB of stack
    if (R_FAILED(threadCreate(&g_thr, worker, nullptr, nullptr, 8 << 20, 0x2C, -2))) return false;
    threadStart(&g_thr);
    g_thrUp = true;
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

bool compileStage(uint32_t st, const std::string& glsl, std::vector<uint8_t>& dksh, std::string& log) {
    const uint64_t h = hashOf(st, glsl);
    auto it = g_cache.find(h);
    if (it != g_cache.end()) {
        dksh = it->second;
        g_stats.programsCached++;
        return true;
    }
    if (!startWorker()) {
        log = "no compile thread";
        return false;
    }
    Job job;
    job.stage = st == DkStage_Vertex ? uam::Stage::Vertex : st == DkStage_Geometry ? uam::Stage::Geometry : uam::Stage::Fragment;
    job.src = &glsl;
    const uint64_t t0 = armGetSystemTick();
    mutexLock(&g_mu);
    g_job = &job;
    g_haveJob = true;
    g_jobDone = false;
    condvarWakeOne(&g_cvJob);
    while (!g_jobDone) condvarWait(&g_cvDone, &g_mu);
    mutexUnlock(&g_mu);
    g_stats.compileSeconds += armTicksToNs(armGetSystemTick() - t0) / 1e9;
    if (colo_bn_on) {
        colo_bn_add(BN_COMPILE, armGetSystemTick() - t0);
        colo_bn_add(BN_COMPILE_N, 1);
    }
    if (!job.res.ok) logmsg("gldk: compile failed: %s", job.res.log.c_str());
    if (!job.res.ok || job.res.dksh.empty()) {
        log = job.res.log;
        return false;
    }
    dksh = std::move(job.res.dksh);
    g_cache[h] = dksh;
    if (g_cacheFile) {
        const uint32_t len = uint32_t(dksh.size());
        fwrite(&h, 8, 1, g_cacheFile);
        fwrite(&len, 4, 1, g_cacheFile);
        fwrite(dksh.data(), 1, dksh.size(), g_cacheFile);
    }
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
        condvarWakeOne(&g_cvJob);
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
    p.linked = p.ok = false;
    p.log.clear();
    p.locs.clear();
    p.uniformLoc.clear();
    p.blockNames.clear();
    p.nsh = p.stageMask = 0;
    std::vector<rw::StageSrc> in;
    for (GLuint sn : p.shaders) {
        Shader* s = g_shaders.get(sn);
        if (!s) continue;
        const uint32_t st = s->type == GL_VERTEX_SHADER ? DkStage_Vertex : s->type == GL_GEOMETRY_SHADER ? DkStage_Geometry : DkStage_Fragment;
        in.push_back({st, s->source});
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
            l.off = it.kind == 1 ? it.off + e : it.off + e * 16;
            l.comps = it.comps;
            l.remaining = it.count - e;
            p.locs[base + GLint(e)] = l;
        }
        base += GLint(it.count);
    }
    p.uniformNames.clear();
    for (const rw::Item& it : rwp.items)
        if (it.name != "gldk_clip") p.uniformNames[it.name] = it.n ? it.n : 1;
    std::vector<std::vector<uint8_t>> dksh;
    for (const rw::StageSrc& s : rwp.stages) {
        std::vector<uint8_t> d;
        std::string log;
        if (!compileStage(s.st, s.src, d, log)) {
            p.log = "stage " + std::to_string(s.st) + " does not compile: " + log;
            g_stats.programsFailed++;
            return false;
        }
        dksh.push_back(std::move(d));
    }
    for (size_t k = 0; k < rwp.stages.size() && k < 3; k++) {
        if (!codeTake(dksh[k], p.sh[p.nsh])) {
            p.log = "deko3d takes no shader from stage " + std::to_string(rwp.stages[k].st);
            g_stats.programsFailed++;
            return false;
        }
        p.stageMask |= 1u << rwp.stages[k].st;
        p.shp[p.nsh] = &p.sh[p.nsh];
        p.nsh++;
    }
    p.linked = p.ok = true;
    g_stats.programs++;
    (void)name;
    return true;
}

}  // namespace gldk
