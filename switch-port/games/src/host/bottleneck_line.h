/* The bottleneck counter's arithmetic, with nothing of the console in it: the verdict of a frame and the text of the
 * log's two lines. host/bottleneck.c fills the numbers; games/tests/bottleneck.sh compiles this file on the PC and
 * feeds what it prints to games/bottleneck_summary.py. */
#ifndef COLO_BOTTLENECK_LINE_H
#define COLO_BOTTLENECK_LINE_H
#include <stdio.h>

enum { BNV_OK, BNV_GPU, BNV_GAME, BNV_GX, BNV_DRIVER, BNV_LOADING, BNV_UNCLEAR, BNV_N };
static const char* const bn_verdict_name[BNV_N] = {"vsync-ok", "GPU", "game", "GX", "driver", "loading", "unclear"};

/* One frame (or the average of many): milliseconds; -1 = not measured. */
typedef struct {
    double frame;
    double game, gx, gl;       /* CPU time of the threads */
    double gpu;                /* GPU time of the frame's pictures */
    double present;            /* GL thread in dkQueueAcquireImage + dkQueuePresentImage */
    double ring, sync;         /* GL thread waiting for a GPU fence: a free command list / a result read back */
    double retrace;            /* the game waiting for its vertical retrace */
    double gamewait, gxwait;   /* the game waiting for the GX thread, the GX thread for the GL thread */
    double filems, fileKiB, files;   /* reads on the game's threads */
    double bgms, bgKiB, bgfiles;     /* reads on other threads (beside the game) */
    double decompms, decomps;
    double upms, upKiB, ups;
    double compms, comps;
    /* GPU commands: draws (of them blended), barriers, image copies/blits (of them over the whole
     * destination), readbacks to memory */
    double draws, blends, barriers, fullbarriers, blits, blitfull, reads;
} BnFrame;

static inline double bn_max0(double v) { return v > 0 ? v : 0; }

/* A frame of 60 fps is 16.7 ms. Slow is over 17.7. Order matters: loading first (a shader compile or a read stops
 * everything else, whatever the threads did meanwhile), then the console's own 30 fps pacing, then the busiest of the
 * four, if busy enough to explain the frame. */
static inline int bn_verdict(const BnFrame* f)
{
    if (f->frame <= 17.7) return BNV_OK;
    const double load = bn_max0(f->compms) + bn_max0(f->filems) + bn_max0(f->decompms);
    if (load >= 4.0 && load >= 0.35 * f->frame) return BNV_LOADING;
    const double v[4] = {f->gpu, f->game, f->gx, f->gl};
    const int name[4] = {BNV_GPU, BNV_GAME, BNV_GX, BNV_DRIVER};
    int best = 0;
    for (int i = 1; i < 4; i++) if (v[i] > v[best]) best = i;
    /* paced at 30 on purpose (XD's lock, movies, split-screen): two retraces, nobody near a whole one */
    if (f->frame >= 31.0 && f->frame <= 35.5 && f->retrace >= 6.0 && v[best] < 15.0) return BNV_OK;
    if (v[best] >= 11.7) return name[best];
    /* no GPU time, but the GL thread stood for a free command list: the GPU is behind */
    if (f->gpu < 0 && f->ring >= 4.0) return BNV_GPU;
    return BNV_UNCLEAR;
}

static inline int bn_put(char* b, int cap, int at, const char* key, double v)
{
    if (at >= cap) return at;
    return at + (v < 0 ? snprintf(b + at, (size_t)(cap - at), " %s=na", key) : snprintf(b + at, (size_t)(cap - at), " %s=%.1f", key, v));
}

/* the numbers both lines share */
static inline int bn_numbers(char* b, int cap, int at, const BnFrame* f)
{
    at = bn_put(b, cap, at, "game", f->game);
    at = bn_put(b, cap, at, "gx", f->gx);
    at = bn_put(b, cap, at, "gl", f->gl);
    at = bn_put(b, cap, at, "gpu", f->gpu);
    at = bn_put(b, cap, at, "present", f->present);
    at = bn_put(b, cap, at, "ring", f->ring);
    at = bn_put(b, cap, at, "sync", f->sync);
    at = bn_put(b, cap, at, "retrace", f->retrace);
    at = bn_put(b, cap, at, "gamewait", f->gamewait);
    at = bn_put(b, cap, at, "gxwait", f->gxwait);
    return at;
}

/* count/KiB/ms */
static inline int bn_cause(char* b, int cap, int at, const char* key, double n, double kib, double ms)
{
    if (at >= cap) return at;
    return at + snprintf(b + at, (size_t)(cap - at), " %s=%.0f/%.0f/%.1f", key, n, kib, ms);
}

static inline int bn_causes(char* b, int cap, int at, const BnFrame* f)
{
    at = bn_cause(b, cap, at, "file", f->files, f->fileKiB, f->filems);
    at = bn_cause(b, cap, at, "bgfile", f->bgfiles, f->bgKiB, f->bgms);
    at = bn_cause(b, cap, at, "decomp", f->decomps, 0, f->decompms);
    at = bn_cause(b, cap, at, "upload", f->ups, f->upKiB, f->upms);
    at = bn_cause(b, cap, at, "compile", f->comps, 0, f->compms);
    return at;
}

static inline int bn_work(char* b, int cap, int at, const BnFrame* f)
{
    const char* const key[] = {"draws", "blend", "barriers", "fullbarriers", "blits", "blitfull", "readbacks"};
    const double v[] = {f->draws, f->blends, f->barriers, f->fullbarriers, f->blits, f->blitfull, f->reads};
    for (unsigned i = 0; i < sizeof v / sizeof *v; i++) at = bn_put(b, cap, at, key[i], v[i]);
    return at;
}

/* a frame over 25 ms: `t` seconds since the counter started, `skipped` hitches not printed since the last one */
static inline void bn_hitch_line(char* b, int cap, double t, const BnFrame* f, unsigned skipped)
{
    int at = snprintf(b, (size_t)cap, "bn: hitch t=%.1f ms=%.1f verdict=%s", t, f->frame, bn_verdict_name[bn_verdict(f)]);
    at = bn_numbers(b, cap, at, f);
    at = bn_causes(b, cap, at, f);
    at = bn_work(b, cap, at, f);
    /* what the game thread computed besides decompressing (reads sleep: not in its CPU time) */
    at = bn_put(b, cap, at, "other", f->game < 0 ? -1 : bn_max0(f->game - f->decompms));
    if (at < cap) snprintf(b + at, (size_t)(cap - at), " skipped=%u", skipped);
}

/* every few seconds: per frame averages, and how many frames got which verdict. The line's own verdict is the one most
 * slow frames got, vsync-ok when none was slow. */
static inline void bn_window_line(char* b, int cap, double t, unsigned n, const BnFrame* avg, double max, const unsigned count[BNV_N])
{
    unsigned slow = 0;
    int top = BNV_OK;
    for (int i = 1; i < BNV_N; i++) { slow += count[i]; if (count[i] && (top == BNV_OK || count[i] > count[top])) top = i; }
    int at = snprintf(b, (size_t)cap, "bn: window t=%.1f n=%u avg=%.1f max=%.1f slow=%u verdict=%s", t, n, avg->frame, max, slow, bn_verdict_name[top]);
    at = bn_numbers(b, cap, at, avg);
    at = bn_causes(b, cap, at, avg);
    at = bn_work(b, cap, at, avg);
    for (int i = 0; i < BNV_N && at < cap; i++) at += snprintf(b + at, (size_t)(cap - at), " v_%s=%u", bn_verdict_name[i], count[i]);
}

/* A load, from the first frame that read or decompressed a file to the last one, closed by BN_SPAN_QUIET frames with
 * neither ("bn: load ..."): how long it took on the clock, in how many frames, how many of them were slow, and how
 * much of it was reading and decompressing. Frames at 60 fps with little load time in them mean the game's own steps
 * (fades, window animations, XD's decompression cut into slices, `cuts`) set the length, not the console. */
enum { BN_SPAN_QUIET = 30 };
typedef struct {
    int on;
    double t0, tlast;                  /* seconds: the first frame's start, the last load frame's end */
    unsigned frames, slow, quiet, slowq; /* frames up to the last load frame, of them over 17.7 ms; quiet frames since
                                          * (slowq: of those, slow) */
    double filems, files, KiB, bgms, bgfiles, decompms, decomps, upms;
    unsigned cuts0, cuts;              /* XD's slice counter at the start, and at the last load frame */
} BnSpan;

/* One judged frame `f` that ended at `t` s; `cuts` is XD's running count of decompression slices cut off (0 in
 * Colosseum). Returns 1 with the line in `b` when a load just closed. */
static inline int bn_span_step(BnSpan* s, const BnFrame* f, double t, unsigned cuts, char* b, int cap)
{
    const int load = f->files > 0 || f->bgfiles > 0 || f->decomps > 0;
    if (load && !s->on) {
        const BnSpan z = {0};
        *s = z;
        s->on = 1;
        s->t0 = t - f->frame / 1e3;
        s->cuts0 = s->cuts = cuts;
    }
    if (!s->on) return 0;
    if (!load) {
        s->slowq += f->frame > 17.7;
        if (++s->quiet < BN_SPAN_QUIET) return 0;
        s->on = 0;
        const double secs = s->tlast - s->t0;
        snprintf(b, (size_t)cap,
                 "bn: load t=%.1f s=%.2f frames=%u slow=%u file=%.0f/%.0f/%.1f bgfile=%.0f/%.1f decomp=%.0f/%.1f "
                 "slices-cut=%u upload=%.1f other=%.2f",
                 s->t0, secs, s->frames, s->slow, s->files, s->KiB, s->filems, s->bgfiles, s->bgms, s->decomps,
                 s->decompms, s->cuts - s->cuts0, s->upms, secs - (s->filems + s->decompms) / 1e3);
        return 1;
    }
    /* quiet frames between two load frames belong to the load */
    s->frames += s->quiet + 1;
    s->quiet = 0;
    s->slow += s->slowq + (f->frame > 17.7);
    s->slowq = 0;
    s->tlast = t;
    s->filems += bn_max0(f->filems); s->files += bn_max0(f->files); s->KiB += bn_max0(f->fileKiB) + bn_max0(f->bgKiB);
    s->bgms += bn_max0(f->bgms); s->bgfiles += bn_max0(f->bgfiles);
    s->decompms += bn_max0(f->decompms); s->decomps += bn_max0(f->decomps);
    s->upms += bn_max0(f->upms);
    s->cuts = cuts;
    return 0;
}

#endif
