// SMS_GX_GPU_TIMES=1 (Nintendo Switch): where the GPU's time goes. Every 10 s one frame gets a GL timestamp
// (ARB_timer_query, core since GL 3.3) after each batch and EFB copy, with the GL thread's own clock beside each;
// the results are read four frames later, when the GPU is long past them, so nothing waits for it. The log then
// gives the frame's span on the GPU, how far the GPU trailed the GL thread (about 0: the GPU waits for the CPU;
// growing over the frame: the CPU waits for the GPU), the time of blended and opaque batches and of copies, the
// programs that took most, and the costliest batches. A batch's time is from the mark before it to its own, so
// the first one of a frame also holds the previous frame's present.
#include "gx_internal.h"
#include "gx_glthread.h"
#include "gl_funcs.h"

#include <SDL.h>
#include <stdlib.h>
#include <algorithm>
#include <chrono>
#include <vector>

namespace gx {
namespace {

enum Kind : uint8_t { START, BATCH, COPY, DISPLAY };
struct Mark {
    Kind kind;
    bool blend;
    uint8_t stages, textures;
    int8_t texFmt;  // the first texture's GX format (14: CMPR), -1 without one
    unsigned prog;  // the GL program
    uint32_t indices;
    uint16_t texW, texH;
};
enum { kMarks = 2048 };
struct Sample {
    Mark mark[kMarks];
    int64_t cpu[kMarks];  // the GL thread's clock (ns) as it asked for each timestamp
    int n = 0;
};

typedef void(APIENTRY* QueryCounterFn)(GLuint, GLenum);
typedef void(APIENTRY* GetQuery64Fn)(GLuint, GLenum, GLuint64*);
QueryCounterFn s_queryCounter;  // (the GL thread's)
GetQuery64Fn s_getQuery64;
GLuint s_query[kMarks];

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
            s_queryCounter = reinterpret_cast<QueryCounterFn>(SDL_GL_GetProcAddress("glQueryCounter"));
            s_getQuery64 = reinterpret_cast<GetQuery64Fn>(SDL_GL_GetProcAddress("glGetQueryObjectui64v"));
            glGenQueries(kMarks, s_query);
        }
        s->cpu[i] = nowNs();
        if (s_queryCounter) s_queryCounter(s_query[i], GL_TIMESTAMP);
    });
}

void report(Sample* s) {  // on the GL thread
    if (!s_getQuery64 || s->n < 2) {
        delete s;
        return;
    }
    const int n = s->n;
    std::vector<uint64_t> t(size_t(n), 0);
    for (int i = 0; i < n; i++) s_getQuery64(s_query[i], GL_QUERY_RESULT, &t[size_t(i)]);
    // the GPU's lag behind the GL thread: its clock less the GL thread's, less the least of that difference
    int64_t base = INT64_MAX;
    for (int i = 0; i < n; i++) base = std::min(base, int64_t(t[size_t(i)]) - s->cpu[i]);
    auto lag = [&](int i) { return double(int64_t(t[size_t(i)]) - s->cpu[i] - base) / 1e6; };
    auto ms = [&](int i) { return double(t[size_t(i)] - t[size_t(i - 1)]) / 1e6; };
    double batches = 0, blended = 0, copies = 0, mostLag = 0;
    int nb = 0, nbl = 0, nc = 0;
    struct Prog {
        unsigned prog;
        int n;
        double ms;
    };
    std::vector<Prog> progs;
    std::vector<int> order;
    for (int i = 1; i < n; i++) {
        const Mark& m = s->mark[i];
        const double d = ms(i);
        mostLag = std::max(mostLag, lag(i));
        if (m.kind != BATCH) {
            copies += d;
            nc++;
            continue;
        }
        batches += d;
        nb++;
        if (m.blend) {
            blended += d;
            nbl++;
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
               "format %d)",
               order[k], ms(order[k]), m.prog, m.indices, m.blend ? "blended" : "opaque", m.stages, m.textures, m.texW,
               m.texH, m.texFmt);
    }
    delete s;
}

}  // namespace

// after a batch's draws (gx_render.cpp flushBatch), on the thread that makes GL calls for the game
void gputimeBatch(unsigned prog, uint32_t indices, bool blend, int stages, int textures, int texW, int texH,
                  int texFmt) {
    if (!on()) return;
    mark(Mark{BATCH, blend, uint8_t(stages), uint8_t(textures), int8_t(texFmt), prog, indices, uint16_t(texW),
              uint16_t(texH)});
}

// after an EFB copy (gx_render.cpp executeCopy); the display copy ends a frame
void gputimeCopy(bool display) {
    if (!on()) return;
    if (!display) {
        mark(Mark{COPY, false, 0, 0, -1, 0, 0, 0, 0});
        return;
    }
    if (s_state == 1) {
        mark(Mark{DISPLAY, false, 0, 0, -1, 0, 0, 0, 0});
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
        s_state = 1;
        mark(Mark{START, false, 0, 0, -1, 0, 0, 0, 0});
    }
    s_frames++;
}

}  // namespace gx
