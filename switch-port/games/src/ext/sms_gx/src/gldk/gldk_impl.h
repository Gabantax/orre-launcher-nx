// gldk internals: the deko3d device, the GL objects and the GL state. See gldk.h.
#ifndef SMS_GX_GLDK_IMPL_H
#define SMS_GX_GLDK_IMPL_H

#include <GL/glcorearb.h>
#include <deko3d.h>
#include <stdint.h>
#include <string.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "gldk.h"
#include "../../../../host/bottleneck.h"   // COLO_BOTTLENECK

namespace gx {
void logmsg(const char* fmt, ...);
}

namespace gldk {

using gx::logmsg;

constexpr uint32_t kAttribs = 16;       // vertex attributes
constexpr uint32_t kUnits = 32;         // texture units
constexpr uint32_t kGlUbos = 14;        // GL uniform buffer bindings (0-13); 14 is the loose uniforms' (shader.cpp)
constexpr uint32_t kLooseBinding = 14;
constexpr uint32_t kSegments = 3;       // command buffers in rotation
constexpr uint32_t kImgDescs = 8192, kSmpDescs = 2048;
constexpr uint32_t kUniSlab = 4u << 20, kStageSlab = 12u << 20;  // host memory per segment
constexpr uint32_t kCpuGpu = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
constexpr uint32_t kCpuRead = DkMemBlockFlags_CpuCached | DkMemBlockFlags_GpuCached;  // the CPU reads what the GPU wrote
constexpr GLenum kDXT1 = 0x83F0, kDXT1A = 0x83F1, kDXT3 = 0x83F2, kDXT5 = 0x83F3, kBPTC = 0x8E8C, kMaxAniso = 0x84FE, kMaxAnisoLimit = 0x84FF;

inline uint32_t alignUp(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }
inline uint64_t alignUp64(uint64_t v, uint64_t a) { return (v + a - 1) & ~(a - 1); }

struct Mem {
    DkMemBlock b = nullptr;
    uint8_t* cpu = nullptr;
    DkGpuAddr gpu = 0;
    uint32_t size = 0;
};
Mem newMem(uint64_t size, uint32_t flags);
void freeMem(Mem& m);   // now
void deferMem(Mem m);   // when the GPU is done with what has been recorded so far

// host memory handed out per segment: one slab, then chunks for what does not fit
struct Arena {
    Mem slab;
    uint32_t off = 0, chunkOff = 0;
    std::vector<Mem> chunks;  // the last one is the one being filled
    DkGpuAddr take(uint32_t n, uint32_t align, uint8_t*& cpu);
    void reset();
};

struct Segment {
    DkCmdBuf cmd = nullptr;
    DkFence fence;
    uint64_t serial = 0;  // the serial this segment's submission signals (0: never used)
    bool submitted = false;
    uint32_t draws = 0;
    uint32_t splits = 0;  // full barriers recorded: each is its own gpfifo entry in deko3d (see kMaxSplits)
    Arena uni, stage;
    // COLO_BOTTLENECK: a GPU timestamp at the list's start and end (host/bottleneck.h)
    bool bnOpen = false, bnArmed = false;
    uint32_t bnTag = 0;  // the picture it was recorded for (presents before it)
    uint64_t bnCpu = 0;
    std::vector<Mem> cmdMem;  // the command buffer's own memory, kept and added again after a reset
};

struct Garbage {
    uint64_t serial;
    std::function<void()> fn;
};

struct Device {
    DkDevice dev = nullptr;
    DkQueue queue = nullptr;
    DkSwapchain swapchain = nullptr;
    Segment seg[kSegments];
    uint32_t cur = 0;               // the segment being recorded
    uint64_t serialNext = 1;        // the serial the segment being recorded will signal
    uint64_t completed = 0;         // the last serial known finished
    std::vector<Garbage> garbage;
    Mem heap;                       // images
    std::map<uint32_t, uint32_t> heapFree;  // offset -> size
    uint32_t heapUsed = 0;
    uint32_t heapMiB = 1024;        // its size (InitInfo::heapMiB)
    Mem desc;                       // image and sampler descriptors
    DkImageDescriptor* imgDesc = nullptr;
    DkSamplerDescriptor* smpDesc = nullptr;
    std::vector<int> imgFree, smpFree;
    int imgNext = 0, smpNext = 0;
    bool descDirty = false;
    char name[64] = "deko3d";
    std::string failure;
    bool headless = false, ready = false;
    int vsync = 1;
    uint32_t winW = 1280, winH = 720;
    uint32_t swapW = 0, swapH = 0;
    DkImage swapImg[3];
    Mem swapMem;
    int swapSlot = -1;              // the image framebuffer 0 draws into this frame (-1: not acquired yet)
    bool swapFrameBegun = false;
};
extern Device D;
extern Stats g_stats;

// Garbage the GPU may still read: freed once the serial it was recorded under has finished.
void deferDelete(std::function<void()> fn);
void collectGarbage();
uint64_t currentSerial();          // the serial of the segment being recorded
bool serialDone(uint64_t serial);  // 0 is always done
void waitSerial(uint64_t serial);  // submits first when it is the one being recorded
void submit();                     // ends the recorded segment, begins the next
void waitIdle();                   // everything submitted has finished
inline DkCmdBuf cmd() { return D.seg[D.cur].cmd; }
// a full barrier splits deko3d's command list (one more gpfifo entry or two); the console's gpfifo ring takes about 2000 entries across the
// segments in flight, a kickoff of 987 failed behind one of 1125 (KickoffPb: IoctlFailed), so a segment is sent after this many
constexpr uint32_t kMaxSplits = 120;
bool tiledCache();  // (99zt) SMS_GX_DK_TILED=1: Maxwell's tiled cache (binning), off by default (gldk_device.cpp)
inline void barrier(DkBarrier b, uint32_t flags) {
    // (99zt) binned primitives are drawn out before a barrier orders them: deko3d flushes the tiled cache only at its fences
    if (b != DkBarrier_None && tiledCache()) dkCmdBufTiledCacheOp(cmd(), DkTiledCacheOp_Flush);
    if (b == DkBarrier_Full) D.seg[D.cur].splits++;
    if (colo_bn_on) { colo_bn_add(BN_BARRIER, 1); colo_bn_add(BN_BARRIER_FULL, b == DkBarrier_Full); }
    dkCmdBufBarrier(cmd(), b, flags);
}
// Host memory for the segment being recorded
DkGpuAddr uniTake(uint32_t n, uint32_t align, uint8_t*& cpu);
DkGpuAddr stageTake(uint32_t n, uint32_t align, uint8_t*& cpu);
void noteDraw();  // after a draw: submits the segment once it is long enough (the GPU starts while the CPU records)

// the image heap
bool heapAlloc(uint64_t size, uint32_t align, uint32_t& off);
void heapFree(uint32_t off, uint64_t size);  // now: the caller defers

// descriptors (frees are deferred inside)
int allocImageDesc();
int allocSamplerDesc();
void freeImageDesc(int i);

// ------------------------------------------------------------------ GL objects

struct Buffer {
    Mem m;
    uint32_t size = 0;
    bool readback = false;          // CPU-cached memory (a pixel pack buffer: *_READ usage)
    uint64_t lastUse = 0, lastWrite = 0;  // serials: the GPU reads it / writes it (a readback into it)
    uint64_t mapOff = 0, mapLen = 0;
    GLbitfield mapAccess = 0;
    struct Conv { uint32_t off, count; bool d24; };
    std::vector<Conv> conv;         // depth rows the GPU wrote in its own format, turned at map time
};

struct Level {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> data;  // until the image is made: what the game gave
    bool set = false;
};

struct SamplerParams {
    GLenum minF = GL_NEAREST_MIPMAP_LINEAR, magF = GL_LINEAR, wrapS = GL_REPEAT, wrapT = GL_REPEAT;
    float minLod = -1000, maxLod = 1000, bias = 0, aniso = 1;
};

struct Texture {
    GLenum ifmt = 0;
    std::vector<Level> lv;
    SamplerParams p;
    int baseLevel = 0, maxLevel = 1000;
    bool made = false, failed = false, depth = false, compressed = false, rb = false, window = false, genMips = false;
    bool rt = false;  // (99zp) attached to a framebuffer before its image was made
    // (patch 127) GL_TEXTURE_SWIZZLE_*: what sampling returns per channel (a single-channel EFB copy reads R in all four)
    DkImageSwizzle swz[4] = {DkImageSwizzle_Red, DkImageSwizzle_Green, DkImageSwizzle_Blue, DkImageSwizzle_Alpha};
    DkImage img;
    DkImageView view;
    DkImageFormat fmt = DkImageFormat_None;
    uint32_t w = 0, h = 0, levels = 0, bpp = 4;
    uint32_t heapOff = 0;
    uint64_t heapSize = 0;
    bool inHeap = false;
    std::map<uint32_t, int> descs;  // base << 16 | count -> image descriptor
};

struct Sampler {
    SamplerParams p;
};

struct Attr {
    bool on = false, norm = false, integer = false;
    GLuint buf = 0;
    uint32_t size = 4, stride = 0;
    GLenum type = GL_FLOAT;
    uint64_t off = 0;
};
struct Vao {
    Attr a[kAttribs];
    GLuint elem = 0;
};

struct Fbo {
    GLuint color = 0, depth = 0;  // texture or renderbuffer names (both live in the texture table)
    // GL_STENCIL_ATTACHMENT: kept for the record only. Every depth image is Z24S8 (dkFormat), so the stencil a draw tests is the
    // depth attachment's; GL ES code attaches one packed depth-stencil renderbuffer to both points (or 0 to the stencil one).
    GLuint stencil = 0;
};

struct Query {
    uint32_t slot = 0;  // a 16-byte report in the query memory
    bool haveSlot = false, active = false, issued = false;
    // (99zn) glQueryCounter: GL_TIMESTAMP reads the report's GPU timer, in ns; any other target (gx_gputime.cpp passes
    // GL_FRAGMENT_SHADER_INVOCATIONS_ARB) the fragment shader invocations counter
    bool timestamp = false;
    uint64_t serial = 0;
};

struct Sync {
    uint64_t serial = 0;
};

// loose uniforms and program
struct Loc {
    uint32_t kind = 0, off = 0, comps = 0, remaining = 0;  // kind 1: a sampler slot (off = slot)
    uint32_t cols = 0, stride = 16;  // a matrix: its columns (each a vec4 in std140); stride: bytes from one array element to the next
};

struct Shader {
    GLenum type = 0;
    std::string source;
};

struct LinkJob;  // shader.cpp
struct Program {
    std::vector<GLuint> shaders;  // attached
    std::map<std::string, GLint> attribLoc, fragLoc, uniformLoc;
    std::map<std::string, GLint> attribOut;  // after a link: every vertex input and the location it got (glGetAttribLocation)
    std::map<GLuint, GLuint> blockBinding;  // GL block index -> binding (glUniformBlockBinding)
    std::vector<std::string> blockNames;    // by block index
    std::map<std::string, GLint> uniformNames;
    DkShader sh[3];
    const DkShader* shp[3] = {};
    uint32_t nsh = 0, stageMask = 0;
    const DkShader* vs = nullptr;  // the vertex stage, for the depth pre-pass (draw.cpp)
    bool fsPlain = false;          // the fragment stage neither discards nor writes depth: its depth is the geometry's
    Mem code;
    uint32_t looseBytes = 0, slots = 0;
    int32_t clipOff = -1;
    bool linked = false, ok = false;
    std::map<int32_t, Loc> locs;
    std::vector<uint8_t> shadow;
    uint32_t unit[32] = {};  // sampler slot -> texture unit
    bool dirty = true;       // the shadow changed since its last upload
    DkGpuAddr looseAddr = 0;
    uint64_t looseSerial = 0;
    std::string log;
    // SMS_GX_DK_ASYNC_LINK: uam still compiles stages of it on its own thread (shader.cpp). Any look at the
    // program through g_programs.get waits for that; only GL_COMPLETION_STATUS_KHR asks without waiting.
    std::shared_ptr<LinkJob> pending;
};
void linkWait(Program& p);  // shader.cpp: the program's compile finished and taken in (GL thread)
inline void tableGot(Program* p) {
    if (p->pending) linkWait(*p);
}
template <typename T> inline void tableGot(T*) {}

struct Range {
    GLuint buf = 0;
    uint64_t off = 0, size = 0;
};

struct State {
    bool cull = false, depthTest = false, blend = false, scissor = false, depthClamp = false, depthMask = true;
    bool logicOp = false, stencil = false;
    // stencil and polygon offset (the launcher's shadows, model/dexmodel.c): a draw records them only while switched on, so
    // the games' command stream is the same as before they existed
    bool polyFill = false, polyLine = false, polyPoint = false;
    float polyFactor = 0, polyUnits = 0;
    GLenum stencilFunc = GL_ALWAYS, stencilFail = GL_KEEP, stencilZFail = GL_KEEP, stencilZPass = GL_KEEP;
    GLint stencilRef = 0, clearStencil = 0;
    GLuint stencilValueMask = 0xFF, stencilWriteMask = 0xFF;
    uint32_t clip = 0, colorMask = 0xF;
    GLenum cullFace = GL_BACK, frontFace = GL_CCW, depthFunc = GL_LESS;
    GLenum bsrc = GL_ONE, bdst = GL_ZERO, bsrcA = GL_ONE, bdstA = GL_ZERO, beq = GL_FUNC_ADD, beqA = GL_FUNC_ADD;
    float blendColor[4] = {0, 0, 0, 0};
    float clearColor[4] = {0, 0, 0, 0};
    double clearDepth = 1;
    float depthRange[2] = {0, 1};
    int32_t vp[4] = {}, sc[4] = {};
    float lineWidth = 1, pointSize = 1;
    GLuint prog = 0, activeUnit = 0, vao = 0, arrayBuf = 0, uniformBuf = 0, packBuf = 0, unpackBuf = 0;
    GLuint drawFbo = 0, readFbo = 0, rbo = 0;
    int unpackAlign = 4, unpackRow = 0, packAlign = 4, packRow = 0;
    GLuint unitTex[kUnits] = {}, unitSmp[kUnits] = {};
    Range ubo[kGlUbos];
    uint32_t attrConst[kAttribs][4] = {};
    bool attrConstInt[kAttribs] = {};
};
extern State S;

template <typename T> struct Table {
    std::unordered_map<GLuint, std::unique_ptr<T>> m;
    GLuint next = 1;
    GLuint gen() { return next++; }  // a name; its object exists from the first use
    T* get(GLuint n) {
        T* r = peek(n);
        if (r) tableGot(r);
        return r;
    }
    T* peek(GLuint n) {  // as get, without waiting for a program's compile
        auto it = m.find(n);
        return it == m.end() ? nullptr : it->second.get();
    }
    T* make(GLuint n) {
        auto it = m.find(n);
        if (it != m.end()) return it->second.get();
        return (m[n] = std::make_unique<T>()).get();
    }
    void erase(GLuint n) { m.erase(n); }
};

extern Table<Buffer> g_buffers;
extern Table<Texture> g_textures;
extern Table<Sampler> g_samplers;
extern Table<Vao> g_vaos;
extern Table<Fbo> g_fbos;
extern Table<Query> g_queries;
extern Table<Program> g_programs;
extern Table<Shader> g_shaders;
extern Texture g_fb0, g_fb0z;  // the window

// device.cpp
bool deviceInit(const InitInfo& info);
void deviceShutdown();
const char* failureText();
bool makeImage(Texture& t, DkImageFormat fmt, uint32_t w, uint32_t h, uint32_t levels, uint32_t flags);
void releaseImage(Texture& t);  // gives the heap bytes and descriptors back (deferred)
uint32_t imageDescriptor(Texture& t);
uint32_t samplerDescriptor(const SamplerParams& p);
bool acquireDefaultFramebuffer();  // fb0's image for this frame (swapchain slot), once per frame
void presentFrame();
void recreateWindowTargets();
void startList();                  // descriptor sets and the state a new command list begins with
extern bool g_rtDirty;
extern const Program* g_boundProg;
extern bool g_codeDirty, g_dead;
void gpuDied(const char* where);
extern bool g_imagesDirty;         // uploads or draws since the last image barrier
uint32_t queryAlloc();
void queryFree(uint32_t slot);
uint8_t* queryCpu(uint32_t slot);
DkGpuAddr queryGpu(uint32_t slot);
void queryInvalidate(uint32_t slot);

// shader.cpp
bool linkProgram(Program& p, GLuint name);
const DkShader* prepassFs();  // a fragment stage that shades nothing (compiled once, then from the cache); null: none
bool linkDone(Program& p);  // no compile left (one that ended is taken in now): GL_COMPLETION_STATUS_KHR
void shaderCacheOpen(const char* dir);
void shaderCacheClose();
void shaderShutdown();
void shaderFlush();

// gl.cpp
void glInit();
void glShutdown();
void* procAddress(const char* name);

}  // namespace gldk

#endif
