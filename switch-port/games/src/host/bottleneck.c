/* The bottleneck counter (bottleneck.h says what and who feeds it; bottleneck_line.h has the verdict and the text).
 * Frames are judged 8 frames late: the GPU's time of a picture is known only when its command list's memory comes
 * round again. The other threads only add to atomic totals; the game's thread takes their difference each frame, so
 * the GL thread's work (at most about a frame behind the game) can land in the next frame. */
#include "bottleneck.h"
#include "bottleneck_line.h"
#include "colo.h"
#include <stdlib.h>
#include <string.h>
#include <switch.h>

int colo_bn_on;
static int asked;                /* COLO_BOTTLENECK was read */
static uint64_t total[BN_N];     /* (atomic) */

/* ---- threads: their CPU time (svcGetInfo ThreadTickCount: time running, not sleeping or waiting; a spinning wait
 * counts) */
enum { TH_GAME, TH_GX, TH_GL, TH_KINDS, TH_SLOTS = 16 };
static struct { uint64_t handle, last; int kind; } th[TH_SLOTS];   /* handle 0: free; kind set before handle */
static Mutex th_lock;
static __thread int is_game;

static void read_setting(void)
{
    if (asked) return;
    const char* e = getenv("COLO_BOTTLENECK");
    colo_bn_on = e && atoi(e) > 0;
    asked = 1;
}

void colo_bn_thread(const char* name)
{
    const int kind = !strcmp(name, "gx") ? TH_GX : !strcmp(name, "gl") ? TH_GL : TH_GAME;
    const Handle h = threadGetCurHandle();
    if (kind == TH_GAME) is_game = 1;
    mutexLock(&th_lock);
    int at = -1;
    for (int i = 0; i < TH_SLOTS; i++) {
        if (th[i].handle == h) { at = i; break; }
        if (at < 0 && !th[i].handle) at = i;
    }
    if (at >= 0) { th[at].kind = kind; th[at].handle = h; th[at].last = 0; }
    mutexUnlock(&th_lock);
}

/* ms each kind ran since the last call, -1 where no thread of it is known or the console won't say */
static void thread_times(double out[TH_KINDS])
{
    out[0] = out[1] = out[2] = -1;
    static int refused;
    mutexLock(&th_lock);
    for (int i = 0; i < TH_SLOTS; i++) {
        if (!th[i].handle) continue;
        u64 t = 0;
        const Result rc = svcGetInfo(&t, InfoType_ThreadTickCount, (Handle)th[i].handle, (u64)-1);
        if (R_FAILED(rc)) {
            if (!refused++) colo_log("bn: no CPU time for a thread (rc %#x): it shows as na or is left out\n", rc);
            th[i].handle = 0;   /* (a thread that ended: its handle is closed) */
            continue;
        }
        const int k = th[i].kind;
        if (out[k] < 0) out[k] = 0;
        if (th[i].last) out[k] += armTicksToNs(t - th[i].last) / 1e6;
        th[i].last = t;
    }
    mutexUnlock(&th_lock);
}

/* ---- counters */
uint64_t colo_bn_tick(void) { return colo_bn_on ? armGetSystemTick() : 0; }
void colo_bn_add(int c, uint64_t v) { if (colo_bn_on) __atomic_fetch_add(&total[c], v, __ATOMIC_RELAXED); }
void colo_bn_since(int c, uint64_t t0) { if (t0) colo_bn_add(c, armGetSystemTick() - t0); }

void colo_bn_decomp(int begin)
{
    static __thread uint64_t t0;
    if (begin) { t0 = colo_bn_tick(); return; }
    if (!t0) return;
    colo_bn_since(BN_DECOMP, t0);
    colo_bn_add(BN_DECOMP_N, 1);
    t0 = 0;
}

/* every file read (the disc image, the texture pack, saves, stdio's): libnx's fsFileRead, wrapped */
Result __real_fsFileRead(FsFile* f, s64 off, void* buf, u64 read_size, u32 option, u64* bytes_read);
Result __wrap_fsFileRead(FsFile* f, s64 off, void* buf, u64 read_size, u32 option, u64* bytes_read)
{
    const uint64_t t0 = colo_bn_tick();
    const Result rc = __real_fsFileRead(f, off, buf, read_size, option, bytes_read);
    if (t0) {
        const int c = is_game ? BN_FILE : BN_BG;
        colo_bn_since(c, t0);
        colo_bn_add(c + 1, R_SUCCEEDED(rc) && bytes_read ? *bytes_read : 0);
        colo_bn_add(c + 2, 1);
    }
    return rc;
}

/* ---- the GPU's time, by picture */
enum { PICS = 64 };
static struct { uint32_t tag; uint64_t ticks; } pic[PICS];   /* ticks of the GPU's timer */
static Mutex pic_lock;
static uint32_t presented;      /* (atomic) gldk's count of pictures, the same count that tags a command list */
static uint64_t cpu0, gpu0;
static double ns_per_gpu_tick = 625.0 / 384.0 * 31.25 / 19.2;   /* a first guess; measured against the CPU below */
static uint64_t gpu_samples;

/* the cadence: the time between two presents (the GL thread's), in fields of 1/60 s: [0] under half a field, [1] one,
 * [2] two, [3] three or more; and each game frame's step in retraces (colo_bn_frame) */
static uint32_t gaps[4];         /* (atomic) */
static uint64_t last_present;
/* why: the start's timeline across the two NROs: the Orre Launcher logs its Play, fade and exit in ms since the console's
 * start (launcher/src/host/ui/playfade.h, the same clock in every process); this is when this process began and when
 * its first picture was presented (gldk's present, every backend frame passes here), so Play -> the game's first
 * picture is one subtraction. One line, always (not only with COLO_BOTTLENECK). */
static uint64_t start_tick;
__attribute__((constructor)) static void start_mark(void) { start_tick = armGetSystemTick(); }
static void start_first_picture(void)
{
    static int said;
    if (said || __atomic_exchange_n(&said, 1, __ATOMIC_ACQ_REL)) return;
    const uint64_t now = armGetSystemTick();
    colo_log("start: process at boot+%llu ms, first picture at boot+%llu ms (%llu ms after the process start)\n",
             (unsigned long long)(armTicksToNs(start_tick) / 1000000), (unsigned long long)(armTicksToNs(now) / 1000000),
             (unsigned long long)(armTicksToNs(now - start_tick) / 1000000));
}

void colo_bn_presented(uint32_t pictures)
{
    start_first_picture();
    if (!colo_bn_on) return;
    __atomic_store_n(&presented, pictures, __ATOMIC_RELEASE);
    const uint64_t now = armGetSystemTick();
    if (last_present) {
        const double fields = (double)armTicksToNs(now - last_present) / 16666667.0;
        const int k = fields < 0.5 ? 0 : fields < 1.5 ? 1 : fields < 2.5 ? 2 : 3;
        __atomic_fetch_add(&gaps[k], 1, __ATOMIC_RELAXED);
    }
    last_present = now;
}

void colo_bn_gpu(uint32_t tag, uint64_t cpu, uint64_t start, uint64_t end)
{
    if (!colo_bn_on) return;
    if (!gpu_samples) colo_log("bn: first GPU timestamps %llu -> %llu\n", (unsigned long long)start, (unsigned long long)end);
    if (!start || end < start) return;
    mutexLock(&pic_lock);
    if (!gpu0) { gpu0 = start; cpu0 = cpu; }
    else if (start > gpu0 && armTicksToNs(cpu - cpu0) > 4000000000ull) {
        const double m = (double)armTicksToNs(cpu - cpu0) / (double)(start - gpu0);
        if (m > 0.5 && m < 8.0) ns_per_gpu_tick = m;
        static int told;
        if (!told && armTicksToNs(cpu - cpu0) > 30000000000ull) { told = 1; colo_log("bn: a GPU timer tick is %.4f ns (measured against the CPU's clock)\n", m); }
    }
    if ((double)(end - start) * ns_per_gpu_tick < 1e9) {   /* (a second in one list is no measurement) */
        if (pic[tag % PICS].tag != tag) { pic[tag % PICS].tag = tag; pic[tag % PICS].ticks = 0; }
        pic[tag % PICS].ticks += end - start;
        gpu_samples++;
    }
    mutexUnlock(&pic_lock);
}

/* the slowest of the pictures [from, to], -1 when none of them was timed */
static double gpu_of(uint32_t from, uint32_t to)
{
    double best = -1;
    mutexLock(&pic_lock);
    for (uint32_t t = from; t <= to && t - from < PICS; t++)
        if (gpu_samples && pic[t % PICS].tag == t && pic[t % PICS].ticks) {
            const double ms = (double)pic[t % PICS].ticks * ns_per_gpu_tick / 1e6;
            if (ms > best) best = ms;
        }
    mutexUnlock(&pic_lock);
    return best;
}

/* ---- the frame */
enum { LATE = 8 };
static struct { BnFrame f; uint32_t from, to; double t; } late[LATE];

static double tick_ms(uint64_t ticks) { return (double)armTicksToNs(ticks) / 1e6; }

static void add_frame(BnFrame* sum, const BnFrame* f)
{
    double* s = (double*)sum;
    const double* v = (const double*)f;
    for (unsigned i = 0; i < sizeof *sum / sizeof *s; i++) s[i] += v[i] > 0 ? v[i] : 0;
}

static void judge(BnFrame* f, double t)
{
    static BnFrame sum;
    static double max, window_t, hitch_t = -1;
    static unsigned n, count[BNV_N], with[4], skipped;
    static char line[2048];   /* (colo_log's own) */
    const int v = bn_verdict(f);
    if (f->frame > 25.0 && v != BNV_OK) {
        if (t - hitch_t >= 0.5) {   /* (a slow place makes one a frame: the log holds 1 MiB) */
            bn_hitch_line(line, sizeof line, t, f, skipped);
            colo_log("%s\n", line);
            hitch_t = t; skipped = 0;
        } else skipped++;
    }
    {   /* a load's line (bottleneck_line.h bn_span_step); colo_fsys_cuts: XD's decompression slices cut off
         * (host/horizon.c colo_fsys_slice_over), 0 in Colosseum */
        extern volatile unsigned colo_fsys_cuts;
        extern volatile unsigned colo_fsys_turns;   /* the file task's extra turns (colo_fsys_turn_again) */
        static BnSpan span;
        static unsigned turns0;
        if (!span.on) turns0 = colo_fsys_turns;
        if (bn_span_step(&span, f, t, colo_fsys_cuts, line, sizeof line)) colo_log("%s turns=%u\n", line, colo_fsys_turns - turns0);
    }
    add_frame(&sum, f);
    with[0] += f->game >= 0; with[1] += f->gx >= 0; with[2] += f->gl >= 0; with[3] += f->gpu >= 0;
    if (f->frame > max) max = f->frame;
    count[v]++; n++;
    if (t - window_t < 5.0) return;
    double* s = (double*)&sum;
    for (unsigned i = 0; i < sizeof sum / sizeof *s; i++) s[i] /= n;
    /* a value not every frame had: averaged over those that had it */
    double* opt[4] = {&sum.game, &sum.gx, &sum.gl, &sum.gpu};
    for (int i = 0; i < 4; i++) *opt[i] = with[i] ? *opt[i] * n / with[i] : -1;
    bn_window_line(line, sizeof line, t, n, &sum, max, count);
    colo_log("%s\n", line);
    memset(&sum, 0, sizeof sum); memset(count, 0, sizeof count); memset(with, 0, sizeof with);
    n = 0; max = 0; window_t = t;
}

void colo_bn_frame(void)
{
    extern volatile u64 colo_retrace_waited_ns;   /* (host/sdk.c) */
    static uint64_t last_tick, start_tick, last[BN_N], last_retrace;
    static uint32_t last_pic, frame;
    read_setting();
    if (!colo_bn_on) return;
    if (!is_game) colo_bn_thread("game");
    const uint64_t now = armGetSystemTick(), retrace = colo_retrace_waited_ns;
    const uint32_t p = __atomic_load_n(&presented, __ATOMIC_ACQUIRE);
    double cpu[TH_KINDS], d[BN_N];
    thread_times(cpu);
    for (int i = 0; i < BN_N; i++) {
        const uint64_t v = __atomic_load_n(&total[i], __ATOMIC_RELAXED);
        d[i] = (double)(v - last[i]);
        last[i] = v;
    }
    if (last_tick) {
        BnFrame f = {0};
        f.frame = tick_ms(now - last_tick);
        f.game = cpu[TH_GAME]; f.gx = cpu[TH_GX]; f.gl = cpu[TH_GL];
        f.gpu = -1;
        f.present = tick_ms(d[BN_PRESENT]); f.ring = tick_ms(d[BN_RING]); f.sync = tick_ms(d[BN_SYNC]);
        f.retrace = (retrace - last_retrace) / 1e6;
        f.gamewait = tick_ms(d[BN_GAMEWAIT]); f.gxwait = d[BN_GXWAIT_NS] / 1e6;
        f.filems = tick_ms(d[BN_FILE]); f.fileKiB = d[BN_FILE_B] / 1024; f.files = d[BN_FILE_N];
        f.bgms = tick_ms(d[BN_BG]); f.bgKiB = d[BN_BG_B] / 1024; f.bgfiles = d[BN_BG_N];
        f.decompms = tick_ms(d[BN_DECOMP]); f.decomps = d[BN_DECOMP_N];
        f.upms = tick_ms(d[BN_UPLOAD]); f.upKiB = d[BN_UPLOAD_B] / 1024; f.ups = d[BN_UPLOAD_N];
        f.compms = tick_ms(d[BN_COMPILE]); f.comps = d[BN_COMPILE_N];
        f.draws = d[BN_DRAW]; f.blends = d[BN_DRAW_BLEND]; f.barriers = d[BN_BARRIER]; f.fullbarriers = d[BN_BARRIER_FULL];
        f.blits = d[BN_BLIT]; f.blitfull = d[BN_BLIT_FULL]; f.reads = d[BN_READBACK];
        const unsigned at = frame % LATE;
        if (frame >= LATE) {
            late[at].f.gpu = gpu_of(late[at].from, late[at].to);
            judge(&late[at].f, late[at].t);
        }
        late[at].f = f; late[at].from = last_pic; late[at].to = p; late[at].t = tick_ms(now - start_tick) / 1e3;
        frame++;
    } else {
        start_tick = now;
        colo_log("bn: on (COLO_BOTTLENECK): a line every 5 s and one per frame over 25 ms; ms per frame\n");
    }
    {   /* the cadence line: steps per game frame (retraces since the last) and the presents' gaps, every 5 s */
        static uint32_t last_count, steps[5];
        static uint64_t cad_t;
        extern uint32_t colo_retrace_count(void);
        const uint32_t rc = colo_retrace_count();
        if (last_tick) { const uint32_t d = rc - last_count; steps[d < 4 ? d : 4]++; }
        last_count = rc;
        if (!cad_t) cad_t = now;
        if (armTicksToNs(now - cad_t) >= 5000000000ull) {
            uint32_t g[4];
            for (int i = 0; i < 4; i++) g[i] = __atomic_exchange_n(&gaps[i], 0, __ATOMIC_RELAXED);
            extern int colo_clock_tenths(void);
            colo_log("bn: cadence t=%.1f speed=%.1fx steps 0:%u 1:%u 2:%u 3:%u 4+:%u presents <0.5:%u 1:%u 2:%u 3+:%u fields\n",
                     tick_ms(now - start_tick) / 1e3, colo_clock_tenths() / 10.0, steps[0], steps[1], steps[2], steps[3], steps[4],
                     g[0], g[1], g[2], g[3]);
            memset(steps, 0, sizeof steps);
            cad_t = now;
        }
    }
    last_tick = now; last_retrace = retrace; last_pic = p;
}
