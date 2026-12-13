/* DEBUG (2026-11-22, removable; frametrace.h says how): COLO_FRAME_TRACE=1 records what the game's, the GX and the GL
 * thread do around each frame (events with a time, in a ring) and logs a slow frame's timeline: a summary per thread
 * (how long each waited, on what, and worked) and the events themselves, as +ms from the frame's start. */
#include "colo.h"
#include "frametrace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int colo_ft_on = 0;   /* 0 until the first frame reads COLO_FRAME_TRACE, -1 off for good, 1 on */

typedef struct { u64 t; u32 ev, arg; } FtEvent;
enum { FT_RING = 16384 };
static FtEvent ring[FT_RING];
static u32 ring_head;   /* (atomic) */

static u64 ft_now(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec;
}

void colo_ft_event(unsigned ev, unsigned arg)
{
    const u32 i = __atomic_fetch_add(&ring_head, 1, __ATOMIC_RELAXED);
    FtEvent* e = &ring[i % FT_RING];
    e->ev = ev; e->arg = arg;
    __atomic_store_n(&e->t, ft_now(), __ATOMIC_RELEASE);
}

static const char* const ft_name[FT_N_EVENTS] = {
    "?", "F", "gRun", "gW>", "gW<", "xR>", "xR<", "xI>", "xI<", "xG>", "xG<", "lI>", "lI<", "lS>", "lS<",
    "xSync", "xFin", "xRoom",
};

/* the time between a begin and its end inside [t0, t1) (a begin before t0 counts from t0, one never ended until t1) */
typedef struct { u64 at; int open; double ms; } FtSpan;
static void span_b(FtSpan* s, u64 t) { s->at = t; s->open = 1; }
static void span_e(FtSpan* s, u64 t, u64 t0) { s->ms += (double)(t - (s->open ? s->at : t0)) / 1e6; s->open = 0; }
static void span_close(FtSpan* s, u64 t1) { if (s->open) s->ms += (double)(t1 - s->at) / 1e6; s->open = 0; }

static void dump(u32 from, u32 to, u64 t0, u64 t1)
{
    if (to - from > FT_RING) from = to - FT_RING;
    FtSpan gwait = {0}, xrun = {0}, xidle = {0}, xgl = {0}, lidle = {0}, lswap = {0};
    double why[5] = {0};
    u32 cur_why = 0, runs = 0, run_bytes = 0;
    char line[600]; size_t at = 0; int n = 0;
    for (u32 i = from; i != to; i++) {
        const FtEvent e = ring[i % FT_RING];
        if (e.t < t0 || e.t > t1 || e.ev >= FT_N_EVENTS) continue;
        switch (e.ev) {
        case FT_G_RUN: runs++; run_bytes += e.arg; break;
        case FT_G_WAIT_B: span_b(&gwait, e.t); cur_why = e.arg < 5 ? e.arg : 4; break;
        case FT_G_WAIT_E: { const double before = gwait.ms; span_e(&gwait, e.t, t0); why[cur_why] += gwait.ms - before; break; }
        case FT_X_RUN_B: span_b(&xrun, e.t); break;
        case FT_X_RUN_E: span_e(&xrun, e.t, t0); break;
        case FT_X_IDLE_B: span_b(&xidle, e.t); break;
        case FT_X_IDLE_E: span_e(&xidle, e.t, t0); break;
        case FT_X_GLWAIT_B: span_b(&xgl, e.t); break;
        case FT_X_GLWAIT_E: span_e(&xgl, e.t, t0); break;
        case FT_L_IDLE_B: span_b(&lidle, e.t); break;
        case FT_L_IDLE_E: span_e(&lidle, e.t, t0); break;
        case FT_L_SWAP_B: span_b(&lswap, e.t); break;
        case FT_L_SWAP_E: span_e(&lswap, e.t, t0); break;
        }
        /* the timeline: 16 events a line */
        at += (size_t)snprintf(line + at, sizeof line - at, " +%.2f %s", (double)(e.t - t0) / 1e6, ft_name[e.ev]);
        if ((e.ev == FT_G_RUN || e.ev == FT_X_RUN_B) && at < sizeof line) at += (size_t)snprintf(line + at, sizeof line - at, "(%u)", e.arg);
        if ((e.ev == FT_X_GLSYNC || e.ev == FT_X_GLFIN) && at < sizeof line) at += (size_t)snprintf(line + at, sizeof line - at, "(%x)", e.arg);
        if (e.ev == FT_G_WAIT_B && at < sizeof line) at += (size_t)snprintf(line + at, sizeof line - at, "(%c)", "?fssso"[e.arg < 5 ? e.arg : 4]);
        if (++n == 16 || at > sizeof line - 40) { colo_log("frametrace: %s\n", line); at = 0; n = 0; }
    }
    if (at) colo_log("frametrace: %s\n", line);
    span_close(&gwait, t1); span_close(&xrun, t1); span_close(&xidle, t1); span_close(&xgl, t1);
    span_close(&lidle, t1); span_close(&lswap, t1);
    colo_log("frametrace: frame %.1f ms | game waited %.1f (finish %.1f, queue room %.1f, sync %.1f, other %.1f), %u runs %u KiB"
             " | GX playing %.1f, asleep %.1f, waiting for GL %.1f | GL asleep %.1f, presenting %.1f\n",
             (double)(t1 - t0) / 1e6, gwait.ms, why[FT_WHY_FINISH], why[FT_WHY_SPACE], why[FT_WHY_SYNC], why[FT_WHY_OTHER],
             runs, run_bytes >> 10, xrun.ms, xidle.ms, xgl.ms, lidle.ms, lswap.ms);
}

void colo_ft_frame(void)
{
    static u64 last_t, last_dump_t;
    static u32 last_head, dumps;
    static double limit_ms = 20.0;
    if (colo_ft_on == 0) {
        const char* e = getenv("COLO_FRAME_TRACE");
        colo_ft_on = e && atoi(e) > 0 ? 1 : -1;
        if (colo_ft_on < 0) return;
        const char* m = getenv("COLO_FRAME_TRACE_MS");
        if (m && atof(m) > 0) limit_ms = atof(m);
        colo_log("frametrace: on (DEBUG), frames over %.1f ms are logged (callers: offsets from colo_ft_event %p)\n", limit_ms, (void*)&colo_ft_event);
    }
    if (colo_ft_on < 0) return;
    const u64 now = ft_now();
    const u32 head = __atomic_load_n(&ring_head, __ATOMIC_ACQUIRE);
    if (last_t && (double)(now - last_t) / 1e6 > limit_ms && (double)(now - last_t) / 1e6 < 200.0 && dumps < 40 &&
        now - last_dump_t > 3000000000ull) {
        dumps++; last_dump_t = now;
        dump(last_head, head, last_t, now);
    }
    colo_ft_event(FT_FRAME, 0);
    last_t = now; last_head = head;
}
