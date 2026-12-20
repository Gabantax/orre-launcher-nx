// SMS_GX_GPU_TIMES=1 (Nintendo Switch): where the GPU's time goes. Every 10 s one frame gets a GL timestamp
// (ARB_timer_query, core since GL 3.3) after each batch and EFB copy, with the GL thread's own clock beside each;
// the results are read four frames later, when the GPU is long past them, so nothing waits for it. The log then
// gives the frame's span on the GPU, how far the GPU trailed the GL thread (about 0: the GPU waits for the CPU;
// growing over the frame: the CPU waits for the GPU), the time of blended and opaque batches and of copies, the
// programs that took most, and the costliest batches. A batch's time is from the mark before it to its own, so
// the first one of a frame also holds the previous frame's present.
//
// why (99zn): under deko3d (SMS_GX_BACKEND=deko3d) the timestamps came from SDL's getProc, i.e. Mesa's functions with no
// context, and every line read 0.00 ms. They come from gldk now, and each mark also reads the GPU's fragment shader
// invocations counter: a batch's fragments say how much of its time is pixels (overdraw of blended effects) and
// the frame's total against the EFB's pixels is its overdraw.
#include "gx_internal.h"
#include "gx_glthread.h"
#include "gl_funcs.h"

#include <SDL.h>
#include <stdlib.h>
#include <algorithm>
#include <chrono>
#include <string>
#include <vector>
#ifdef SMS_GX_DEKO3D
#include "gldk/gldk.h"
#endif

namespace gx {
namespace {

enum Kind : uint8_t { START, BATCH, COPY, DISPLAY, CLEAR };  // (99zw) CLEAR: a texture copy's clear, timed apart
struct Mark {
    Kind kind;
    bool blend;
    uint8_t stages, textures;
    int8_t texFmt;  // the first texture's GX format (14: CMPR), -1 without one
    unsigned prog;  // the GL program
    uint32_t indices;
    uint16_t texW, texH;
    uint8_t alpha = 0;  // (99zu) the batch's alpha test: 0 none (ALWAYS), 1 can reject, 2 passes every alpha by its references
    bool zwrite = false;
};
enum { kMarks = 2048 };
struct Sample {
    Mark mark[kMarks];
    int64_t cpu[kMarks];  // the GL thread's clock (ns) as it asked for each timestamp
    uint32_t sub[kMarks]; // (99zr, deko3d) gldk's submits so far at each mark: an interval across one may hold GPU idle
    int n = 0;
    int efbPixels = 0;    // the scaled EFB's pixels (overdraw = fragments / this)
};

typedef void(APIENTRY* QueryCounterFn)(GLuint, GLenum);
typedef void(APIENTRY* GetQuery64Fn)(GLuint, GLenum, GLuint64*);
QueryCounterFn s_queryCounter;  // (the GL thread's)
GetQuery64Fn s_getQuery64;
GLuint s_query[kMarks];
GLuint s_frag[kMarks];  // (99zn, deko3d) the fragment shader invocations counter at each mark
bool s_haveFrag = false;
constexpr GLenum kFragInvocations = 0x82F4;  // GL_FRAGMENT_SHADER_INVOCATIONS_ARB, as gldk's glQueryCounter takes it

void* procOf(const char* name) {
#ifdef SMS_GX_DEKO3D
    if (gldk::active()) return gldk::getProc(name);
#endif
    return SDL_GL_GetProcAddress(name);
}

int s_on = -1;
int s_state = 0;  // 0: waiting for the next frame to measure, 1: measuring one, 2: waiting to read it
uint32_t s_frames = 0, s_at = 600;
Sample* s_cur = nullptr;

int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool on() {
    if (s_on < 0) s_on = getenv("SMS_GX_GPU_TIMES") && atoi(getenv("SMS_GX_GPU_TIMES")) ? 1 : 0;
    return s_on != 0;
}

void mark(const Mark& m) {
    if (s_state != 1 || s_cur->n >= kMarks) return;
    const int i = s_cur->n++;
    s_cur->mark[i] = m;
    Sample* s = s_cur;
    glt::post([s, i] {
        if (!s_queryCounter) {
            s_queryCounter = reinterpret_cast<QueryCounterFn>(procOf("glQueryCounter"));
            s_getQuery64 = reinterpret_cast<GetQuery64Fn>(procOf("glGetQueryObjectui64v"));
            glGenQueries(kMarks, s_query);
#ifdef SMS_GX_DEKO3D
            s_haveFrag = gldk::active();
            if (s_haveFrag) glGenQueries(kMarks, s_frag);
#endif
        }
        s->cpu[i] = nowNs();
        s->sub[i] = 0;
#ifdef SMS_GX_DEKO3D
        if (s_haveFrag) s->sub[i] = gldk::stats().submits;
#endif
        if (s_queryCounter) s_queryCounter(s_query[i], GL_TIMESTAMP);
        if (s_queryCounter && s_haveFrag) s_queryCounter(s_frag[i], kFragInvocations);
    });
}

void report(Sample* s) {  // on the GL thread
    if (!s_getQuery64 || s->n < 2) {
        delete s;
        return;
    }
    const int n = s->n;
    std::vector<uint64_t> t(size_t(n), 0), fr(size_t(n), 0);
    for (int i = 0; i < n; i++) s_getQuery64(s_query[i], GL_QUERY_RESULT, &t[size_t(i)]);
    if (s_haveFrag)
        for (int i = 0; i < n; i++) s_getQuery64(s_frag[i], GL_QUERY_RESULT, &fr[size_t(i)]);
    auto frags = [&](int i) { return fr[size_t(i)] >= fr[size_t(i - 1)] ? fr[size_t(i)] - fr[size_t(i - 1)] : 0; };
    // the GPU's lag behind the GL thread: its clock less the GL thread's, less the least of that difference
    int64_t base = INT64_MAX;
    for (int i = 0; i < n; i++) base = std::min(base, int64_t(t[size_t(i)]) - s->cpu[i]);
    auto lag = [&](int i) { return double(int64_t(t[size_t(i)]) - s->cpu[i] - base) / 1e6; };
    auto ms = [&](int i) { return double(t[size_t(i)] - t[size_t(i - 1)]) / 1e6; };
    double batches = 0, blended = 0, copies = 0, mostLag = 0;
    double clears = 0;  // (99zw) of copies: the texture copies' clears
    int ncl = 0;
    double zeroMs = 0;  // batches that shaded no fragment (off screen, back-facing or hidden by the depth test)
    int nzero = 0, nzeroOpaque = 0;
    uint64_t zeroIdx = 0;
    int nb = 0, nbl = 0, nc = 0;
    uint64_t fAll = 0, fBlend = 0, fCopies = 0;
    struct Prog {
        unsigned prog;
        int n;
        double ms;
    };
    std::vector<Prog> progs;
    std::vector<int> order, copyOrder;
    // why (99zr): under deko3d an interval that crosses a submit also holds what the GPU did not do: waiting for the
    // next list (the CPU behind), the present and the swapchain's image (the first interval of every frame, 6-17 ms on
    // the console). Those go apart, so the batch and program figures are the GPU's own work.
    double across = 0;
    int nAcross = 0;
    // (99zu) opaque batches whose shader has a discard: their hidden pixels are shaded before the depth test
    double aMs[3] = {0, 0, 0};
    int aN[3] = {0, 0, 0};
    uint64_t aFr[3] = {0, 0, 0};
    for (int i = 1; i < n; i++) {
        const Mark& m = s->mark[i];
        const double d = ms(i);
        mostLag = std::max(mostLag, lag(i));
        fAll += frags(i);
        if (s->sub[i] != s->sub[i - 1]) {
            across += d;
            nAcross++;
            if (m.kind != BATCH) fCopies += frags(i);
            else if (m.blend) fBlend += frags(i);
            continue;
        }
        if (m.kind != BATCH) {
            copyOrder.push_back(i);
            copies += d;
            nc++;
            if (m.kind == CLEAR) {
                clears += d;
                ncl++;
            }
            fCopies += frags(i);
            continue;
        }
        batches += d;
        nb++;
        if (s_haveFrag && frags(i) == 0) {
            zeroMs += d;
            nzero++;
            nzeroOpaque += !m.blend;
            zeroIdx += m.indices;
        }
        if (!m.blend && m.alpha) {
            aMs[m.alpha] += d;
            aN[m.alpha]++;
            aFr[m.alpha] += frags(i);
        }
        if (m.blend) {
            blended += d;
            nbl++;
            fBlend += frags(i);
        }
        auto it = std::find_if(progs.begin(), progs.end(), [&](const Prog& p) { return p.prog == m.prog; });
        if (it == progs.end()) progs.push_back(Prog{m.prog, 1, d});
        else {
            it->n++;
            it->ms += d;
        }
        order.push_back(i);
    }
    logmsg("gpu times: frame %.2f ms on the GPU: batches %.2f ms (%d; blended %.2f ms in %d), copies %.2f ms (%d); "
           "the GPU trailed the GL thread by %.2f ms at the end (most %.2f)",
           double(t[size_t(n - 1)] - t[0]) / 1e6, batches, nb, blended, nbl, copies, nc, lag(n - 1), mostLag);
    logmsg("gpu times: opaque batches with an alpha test (a discard): %d, %.2f ms, %.2f M fragments; of them %d (%.2f ms, "
           "%.2f M) pass every alpha by their references (SMS_GX_ALPHA_TRIVIAL=1 draws those without it)",
           aN[1] + aN[2], aMs[1] + aMs[2], double(aFr[1] + aFr[2]) / 1e6, aN[2], aMs[2], double(aFr[2]) / 1e6);
    if (s_haveFrag && nb)  // draws that changed nothing on screen this frame: what culling them could save at most
        logmsg("gpu times: batches that shaded no fragment: %d of %d (%d opaque), %.2f ms, %llu indices", nzero, nb,
               nzeroOpaque, zeroMs, (unsigned long long)zeroIdx);
    if (ncl)  // (99zw)
        logmsg("gpu times: of the copies, %.2f ms in %d clears after texture copies, %.2f ms the copies themselves",
               clears, ncl, copies - clears);
    if (nAcross)
        logmsg("gpu times: %.2f ms in %d intervals across a submit, left out above (GPU idle waiting for the CPU, the present and "
               "the swapchain's image, beside their own batch)", across, nAcross);
    if (s_haveFrag && fAll == 0)
        logmsg("gpu times: the fragment counter read 0 (the GPU's statistics counters are off): no overdraw figures");
    else if (s_haveFrag && s->efbPixels > 0)
        logmsg("gpu times: fragments %.2f M (%.2fx the EFB's %.2f M pixels): blended %.2f M, copies and clears %.2f M; "
               "the first interval (the frame before's present, then up to the first batch) %.2f ms",  // (99zr: also among the left-out ones)
               double(fAll) / 1e6, double(fAll) / double(s->efbPixels), double(s->efbPixels) / 1e6, double(fBlend) / 1e6,
               double(fCopies) / 1e6, n > 1 ? ms(1) : 0.0);
    std::sort(progs.begin(), progs.end(), [](const Prog& a, const Prog& b) { return a.ms > b.ms; });
    char line[512];
    int at = snprintf(line, sizeof line, "gpu times: programs:");
    for (size_t k = 0; k < progs.size() && k < 8 && at < int(sizeof line); k++)
        at += snprintf(line + at, sizeof line - size_t(at), " #%u %.2f ms (%d)", progs[k].prog, progs[k].ms, progs[k].n);
    logmsg("%s", line);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return ms(a) > ms(b); });
    for (size_t k = 0; k < order.size() && k < 8; k++) {
        const Mark& m = s->mark[order[k]];
        logmsg("gpu times: batch %d: %.2f ms, program #%u, %u indices, %s, %u stages, %u textures (first %ux%u, "
               "format %d), %.0f k fragments%s",
               order[k], ms(order[k]), m.prog, m.indices, m.blend ? "blended" : "opaque", m.stages, m.textures, m.texW,
               m.texH, m.texFmt, double(frags(order[k])) / 1e3,
               m.alpha == 1 ? ", alpha test" : m.alpha == 2 ? ", alpha test that passes all" : "");
    }
    std::sort(copyOrder.begin(), copyOrder.end(), [&](int a, int b) { return ms(a) > ms(b); });
    for (size_t k = 0; k < copyOrder.size() && k < 8; k++) {  // (99zr)
        const Mark& m = s->mark[copyOrder[k]];
        logmsg("gpu times: %s %d: %.2f ms, %ux%u, %s%s, %.0f k fragments", m.kind == CLEAR ? "clear after copy" : "copy",
               copyOrder[k], ms(copyOrder[k]), m.texW, m.texH,
               m.texFmt < 0 ? "display copy" : (std::string("format ") + std::to_string(m.texFmt & 15) +
                                                 (m.texFmt & 32 ? " (depth)" : m.texFmt & 16 ? " (intensity)" : "")).c_str(),
               m.kind == CLEAR ? "" : m.stages == 2 ? ", its clear timed apart" : m.stages ? ", with its clear" : "",
               double(frags(copyOrder[k])) / 1e3);
    }
    delete s;
}

}  // namespace

// (99zu) the GX alpha compare (BP 0xF3: refs in bits 0-15, two functions and their op in 16-23) over every alpha 0-255
static bool alphaPassesAll(uint32_t ac) {
    const int r0 = int(ac & 255), r1 = int((ac >> 8) & 255);
    const uint32_t f0 = (ac >> 16) & 7, f1 = (ac >> 19) & 7, op = (ac >> 22) & 3;
    auto cmp = [](uint32_t f, int a, int r) {
        switch (f) {
            case 0: return false;
            case 1: return a < r;
            case 2: return a == r;
            case 3: return a <= r;
            case 4: return a > r;
            case 5: return a != r;
            case 6: return a >= r;
            default: return true;
        }
    };
    for (int a = 0; a < 256; a++) {
        const bool x = cmp(f0, a, r0), y = cmp(f1, a, r1);
        const bool pass = op == 0 ? x && y : op == 1 ? x || y : op == 2 ? x != y : x == y;
        if (!pass) return false;
    }
    return true;
}
// whether genFS (gx_shader.cpp) puts a discard in: not for ALWAYS AND/OR ALWAYS
static bool alphaHasDiscard(uint32_t ac) {
    const uint32_t f0 = (ac >> 16) & 7, f1 = (ac >> 19) & 7, op = (ac >> 22) & 3;
    return !(f0 == 7 && f1 == 7 && op <= 1);
}
bool gxAlphaTestTrivial(uint32_t ac) {
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("SMS_GX_ALPHA_TRIVIAL");
        on = e && *e && atoi(e) != 0;
        logmsg("alpha tests that pass every alpha: %s (SMS_GX_ALPHA_TRIVIAL)", on ? "drawn without a discard" : "as the game sets them");
    }
    if (!on) return false;
    static uint32_t lastAc = ~0u;  // (buildKey runs on one thread, the GX thread: the last answer, without the 256 tries)
    static bool last = false;
    if (ac != lastAc) {
        lastAc = ac;
        last = alphaHasDiscard(ac) && alphaPassesAll(ac);
    }
    return last;
}

// after a batch's draws (gx_render.cpp flushBatch), on the thread that makes GL calls for the game
void gputimeBatch(unsigned prog, uint32_t indices, bool blend, int stages, int textures, int texW, int texH,
                  int texFmt) {
    if (!on()) return;
    Mark m{BATCH, blend, uint8_t(stages), uint8_t(textures), int8_t(texFmt), prog, indices, uint16_t(texW), uint16_t(texH)};
    const uint32_t ac = g.bp[BP_ALPHACOMPARE];  // (99zu) the batch's state: drawBatch calls this before anything changes it
    m.alpha = !alphaHasDiscard(ac) ? 0 : alphaPassesAll(ac) ? 2 : 1;
    m.zwrite = (g.bp[BP_ZMODE] & 0x11) == 0x11;
    mark(m);
}

static Mark s_copyInfo{COPY, false, 0, 0, -1, 0, 0, 0, 0};
// (99zr) gx_render.cpp copyEfb, before the copy's gputimeCopy: its size, format (-1 display) and clear
void gputimeCopyInfo(int w, int h, int mode, bool clear) {
    if (!on()) return;
    s_copyInfo = Mark{COPY, false, uint8_t(clear), 0, int8_t(mode), 0, 0, uint16_t(std::min(w, 65535)), uint16_t(std::min(h, 65535))};
}

// (99zw) gx_render.cpp copyEfb, after a texture copy's draw and before its clear: the copy is marked here without its
// clear, and the gputimeCopy after the clear marks the clear alone (on the console a 948x720 copy with its clear took
// 0.82 ms with RGBA8 and R8 targets alike, 2026-12-20: which half it is decides the next change)
void gputimeCopyDrawn() {
    if (!on()) return;
    Mark c = s_copyInfo;
    c.stages = 2;  // (the copy's clear: 0 none, 1 timed with it, 2 timed apart)
    mark(c);
    s_copyInfo.kind = CLEAR;
}

// after an EFB copy (gx_render.cpp executeCopy); the display copy ends a frame
void gputimeCopy(bool display) {
    if (!on()) return;
    if (!display) {
        mark(s_copyInfo);
        return;
    }
    if (s_state == 1) {
        Mark d = s_copyInfo;
        d.kind = DISPLAY;
        mark(d);
        s_state = 2;
        s_at = s_frames + 4;
    } else if (s_state == 2 && s_frames >= s_at) {
        Sample* s = s_cur;
        s_cur = nullptr;
        glt::post([s] { report(s); });
        s_state = 0;
        s_at = s_frames + 600;
    } else if (s_state == 0 && s_frames >= s_at) {
        s_cur = new Sample;
        int ew = 0, eh = 0;
        rendererEfbSize(&ew, &eh);
        s_cur->efbPixels = ew * eh;
        s_state = 1;
        mark(Mark{START, false, 0, 0, -1, 0, 0, 0, 0});
    }
    s_frames++;
}

}  // namespace gx
