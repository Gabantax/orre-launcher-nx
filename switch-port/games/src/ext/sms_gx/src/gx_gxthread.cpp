// The GX thread and its queue (see gx_gxthread.h). Nintendo Switch only, SMS_GX_THREAD=1.
#include "gx_gxthread.h"
#include "gx_internal.h"
#include "gx_settings_extra.h"
#include "gx_warp_menu.h"
#include "sms_gx/gx_pc.h"
#include "gx_glthread.h"
#include "../../../host/bottleneck.h"  // COLO_BOTTLENECK
#include "../../../host/frametrace.h"  // COLO_FT: DEBUG frame trace (host/frametrace.h)
namespace gx { uint64_t g_dbgItems; }  // COLO_FT: DEBUG, the GX thread's queue items (gx_render.cpp write stats)

#include <dolphin/gx.h>

#include <stdio.h>
#include <stdlib.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

// the platform's hooks: the GX thread's core and priority (port_thread_started("gx")), an interrupt for
// the game's thread (the console's GPU raises draw done and the draw sync token as interrupts), and the
// game's waits for the renderer (the sound goes on meanwhile: gx_glthread.cpp)
extern "C" void port_thread_started(const char* name);
extern "C" void port_wait_begin(void);
extern "C" void port_wait_end(void);
extern "C" void port_wait_poll(void);
extern "C" __attribute__((weak)) void port_gx_defer(void (*fn)(void*), void* arg) { fn(arg); }

namespace gx {
namespace gxt {

std::atomic<bool> g_running{false};
std::atomic<bool> g_fifoRec{false};
thread_local bool t_onGx = false;

namespace {

// As gx_glthread.cpp's ring: a 16-byte header, then the payload; a header with no function skips to
// the ring's start. The pipe's bytes are a command too, left open while the game writes into it.
struct Header {
    Thunk fn;
    uint32_t size;  // header and payload, a multiple of 16
};
static_assert(sizeof(Header) <= 16, "command headers take 16 bytes");

const size_t kRing = size_t(16) << 20;
const uint32_t kChunk = 64u << 10;  // an open pipe command's room
const uint64_t kWakeBytes = 16u << 10;
uint8_t* s_ring = nullptr;
// Each side's words on cache lines of their own: the game's thread writes s_head/s_published and the GX thread
// s_tail for every command, and side by side each write took the line from the other core (publish and reserveRaw
// were 5.7% of the game thread's samples in Phenac on the console).
alignas(64) uint64_t s_head = 0;
uint64_t s_reserved = 0, s_wokenAt = 0;
uint64_t s_tailSeen = 0;  // the game's thread's last read of s_tail (never ahead of it)
alignas(64) std::atomic<uint64_t> s_published{0};
alignas(64) std::atomic<uint64_t> s_tail{0};
alignas(64) std::atomic<bool> s_quit{false};
std::thread* s_thread = nullptr;
std::mutex s_mtx;
std::condition_variable s_gxCv, s_mainCv;
std::atomic<bool> s_gxSleeping{false}, s_mainSleeping{false};

// the open pipe command (game's thread)
uint8_t* s_pipePayload = nullptr;  // its payload: the byte count, then the bytes from 16 on
uint64_t s_pipeAt = 0;             // its header's place (s_head when it was opened)
uint32_t s_pipeLen = 0, s_pipeCap = 0;

// what SMS_GX_THREAD_LOG=1 reports every 600 display copies
const char* s_lastSync = nullptr;     // the last call the game's thread waited for (a hang's report)
std::atomic<uint64_t> s_busyNs{0};  // the GX thread running commands
double s_waited = 0;                // the game's thread waiting for it
struct SyncCount { const char* what; uint32_t n; };
SyncCount s_syncs[24];
bool s_log = false;

inline size_t align16(size_t n) { return (n + 15) & ~size_t(15); }
inline void relax() { __asm__ __volatile__("yield"); }
inline uint64_t nowNs() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

void wakeGx() {
    s_wokenAt = s_head;
    if (s_gxSleeping.load()) {
        std::lock_guard<std::mutex> l(s_mtx);
        s_gxCv.notify_one();
    }
}

void wakeMain() {
    if (s_mainSleeping.load()) {
        std::lock_guard<std::mutex> l(s_mtx);
        s_mainCv.notify_all();
    }
}

int s_ftWhy = FT_WHY_OTHER;  // COLO_FT: what the next wait is for (DEBUG frame trace)
// The game's thread waits until cond() holds; the sound's interrupts are taken meanwhile (port_wait_*).
template <class C> void mainWait(const C& cond) {
    if (cond()) return;
    COLO_FT(FT_G_WAIT_B, unsigned(s_ftWhy)); s_ftWhy = FT_WHY_OTHER;  // COLO_FT
    const double t0 = monoSeconds();
    wakeGx();
    for (int i = 0; i < 4000 && !cond(); i++) relax();
    if (!cond()) {
        port_wait_begin();
        {
            std::unique_lock<std::mutex> l(s_mtx);
            s_mainSleeping.store(true);
            bool told = false;
            while (!cond()) {
                s_mainCv.wait_for(l, std::chrono::milliseconds(1));
                if (cond()) break;
                if (!told && monoSeconds() - t0 > 5.0) {   // a wait that does not end: what for, and where the GX thread is
                    told = true;
                    logmsg("GX thread: the game's thread has waited 5 s (last sync: %s); queued %llu, run %llu, the GX thread %s",
                           s_lastSync ? s_lastSync : "none", (unsigned long long)s_published.load(), (unsigned long long)s_tail.load(),
                           s_gxSleeping.load() ? "asleep" : "busy");
                }
                l.unlock();
                port_wait_poll();
                l.lock();
            }
            s_mainSleeping.store(false);
        }
        port_wait_end();
    }
    COLO_FT(FT_G_WAIT_E, 0);  // COLO_FT
    s_waited += monoSeconds() - t0;
    if (colo_bn_on) colo_bn_add(BN_GAMEWAIT, uint64_t((monoSeconds() - t0) * 19200000.0));  // (ticks)
}

void* reserveRaw(Thunk fn, size_t bytes) {
    const size_t total = 16 + align16(bytes);
    if (total > kRing / 2) fatal("GX thread: a %zu-byte command does not fit its queue", bytes);
    size_t at = size_t(s_head % kRing);
    const size_t pad = at + total > kRing ? kRing - at : 0;
    if (s_head + pad + total - s_tailSeen > kRing)  // (the GX thread's word is read only when the ring looks full)
        s_ftWhy = FT_WHY_SPACE, mainWait([&] { return s_head + pad + total - (s_tailSeen = s_tail.load(std::memory_order_acquire)) <= kRing; });  // COLO_FT: s_ftWhy
    if (pad) {
        Header* w = reinterpret_cast<Header*>(s_ring + at);
        w->fn = nullptr;
        w->size = uint32_t(pad);
        s_head += pad;
        at = 0;
    }
    Header* h = reinterpret_cast<Header*>(s_ring + at);
    h->fn = fn;
    h->size = uint32_t(total);
    s_reserved = s_head + total;
    return s_ring + at + 16;
}

void pipeThunk(void* p) {
    uint32_t n;
    memcpy(&n, p, 4);
    pipeConsume(static_cast<const uint8_t*>(p) + 16, n);
}

void pipeClose() {
    if (!s_pipePayload) return;
    if (s_pipeLen) {
        memcpy(s_pipePayload, &s_pipeLen, 4);
        const uint32_t total = uint32_t(16 + 16 + align16(s_pipeLen));
        reinterpret_cast<Header*>(s_pipePayload - 16)->size = total;
        s_reserved = s_pipeAt + total;
        publish();
    } else {
        s_reserved = s_head;  // nothing written: given back
    }
    s_pipePayload = nullptr;
    s_pipeLen = s_pipeCap = 0;
}

void pipeOpen(uint32_t need) {
    const uint32_t cap = uint32_t(align16(need > kChunk ? need : kChunk));
    s_pipePayload = static_cast<uint8_t*>(reserveRaw(&pipeThunk, 16 + cap));
    s_pipeAt = s_head;
    s_pipeLen = 0;
    s_pipeCap = cap;
}

void threadMain(std::atomic<int>* ready) {
    t_onGx = true;
    port_thread_started("gx");
    signalFlag(*ready);
    uint64_t tail = s_tail.load();
    for (;;) {
        uint64_t pub = s_published.load(std::memory_order_acquire);
        if (tail == pub) {
            if (s_quit.load()) break;
            bool more = false;
            for (int i = 0; i < 256 && !more; i++) {
                relax();
                more = s_published.load(std::memory_order_acquire) != tail;
            }
            if (!more) {
                std::unique_lock<std::mutex> l(s_mtx);
                s_gxSleeping.store(true);
                COLO_FT(FT_X_IDLE_B, 0);  // COLO_FT
                while (s_published.load(std::memory_order_acquire) == tail && !s_quit.load())
                    s_gxCv.wait_for(l, std::chrono::milliseconds(2));
                COLO_FT(FT_X_IDLE_E, 0);  // COLO_FT
                s_gxSleeping.store(false);
            }
            continue;
        }
        const uint64_t t0 = nowNs();
        const double glWaited0 = colo_bn_on ? gx::glt::waitedSeconds() : 0;
        while (tail != pub) {
            Header* h = reinterpret_cast<Header*>(s_ring + tail % kRing);
            g_dbgItems++;  // COLO_FT: DEBUG, queue items (patch 59's write stats)
            if (h->fn) h->fn(reinterpret_cast<uint8_t*>(h) + 16);
            tail += h->size;
            s_tail.store(tail, std::memory_order_release);
        }
        s_busyNs.fetch_add(nowNs() - t0, std::memory_order_relaxed);
        // (the GL thread's only producer while this one runs: what it waited was for the GL thread)
        if (colo_bn_on) colo_bn_add(BN_GXWAIT_NS, uint64_t((gx::glt::waitedSeconds() - glWaited0) * 1e9));
        wakeMain();  // a producer may wait for space or for a command
    }
}

void stopAtExit();

}  // namespace

void publish() {
    s_head = s_reserved;
    s_published.store(s_head, std::memory_order_release);
    if (s_head - s_wokenAt >= kWakeBytes) wakeGx();
}

void* reserve(Thunk fn, size_t bytes) {
    pipeClose();
    return reserveRaw(fn, bytes);
}

void pipeBytes(const void* bytes, uint32_t n) {
    if (s_pipeLen + n > s_pipeCap) {
        pipeClose();
        pipeOpen(n);
    }
    memcpy(s_pipePayload + 16 + s_pipeLen, bytes, n);
    s_pipeLen += n;
}

void waitFlag(const std::atomic<int>& done) {
    s_ftWhy = FT_WHY_SYNC;  // COLO_FT
    mainWait([&] { return done.load(std::memory_order_acquire) != 0; });
}

void signalFlag(std::atomic<int>& done) {
    done.store(1, std::memory_order_release);
    wakeMain();
}

void wake() {
    // (only for work queued: the game polls in a loop, and a wake for nothing costs the GX thread a round trip)
    if (s_published.load(std::memory_order_relaxed) != s_tail.load(std::memory_order_relaxed)) wakeGx();
}

void finish() {
    if (!g_running.load() || t_onGx) return;
    pipeClose();
    const uint64_t upto = s_head;
    s_ftWhy = FT_WHY_FINISH;  // COLO_FT
    mainWait([&] { return s_tail.load(std::memory_order_acquire) >= upto; });
}

bool tokenSleep() {
    static int on = -1;
    if (on < 0) { const char* e = getenv("SMS_GX_TOKEN_SLEEP"); on = !(e && e[0] == '0'); }
    return on;
}

uint16_t waitToken(uint16_t last) {
    if (!g_running.load() || t_onGx) return gx::g.drawSyncToken;
    pipeClose();
    const uint64_t upto = s_head;
    s_ftWhy = FT_WHY_FINISH;  // COLO_FT
    mainWait([&] {
        return __atomic_load_n(&gx::g.drawSyncToken, __ATOMIC_ACQUIRE) != last || s_tail.load(std::memory_order_acquire) >= upto;
    });
    return __atomic_load_n(&gx::g.drawSyncToken, __ATOMIC_ACQUIRE);
}

void tokenPassed() {
    if (t_onGx) wakeMain();
}

void noteSync(const char* what) {
    s_lastSync = what;
    if (!s_log) return;
    for (SyncCount& s : s_syncs) {
        if (s.what == what) { s.n++; return; }
        if (!s.what) { s.what = what; s.n = 1; return; }
    }
}

void stray(const char* where, void* caller) {
    static std::mutex mu;
    static const char* seen[32];
    std::lock_guard<std::mutex> l(mu);
    for (const char*& s : seen) {
        if (s == where) return;
        if (!s) {
            s = where;
            logmsg("GX thread: %s called from another thread (caller %p): a call into sms_gx is not queued", where, caller);
            return;
        }
    }
}

namespace {
void stop() {
    if (!g_running.load() || t_onGx) return;
    finish();
    s_quit.store(true);
    wakeGx();
    s_thread->join();
    delete s_thread;
    s_thread = nullptr;
    g_running.store(false);
}
void stopAtExit() { stop(); }
}  // namespace

}  // namespace gxt
}  // namespace gx

using namespace gx;

// ================================================================== the wrappers (tools/link_switch.py)
namespace {

// the getters' values, as the game's thread last set them (the GX thread may not be there yet)
float s_projection[7], s_viewport[6];
uint16_t s_dispHt = 480;  // GXSetDispCopySrc's height, for GXSetDispCopyYScale's answer
// the callbacks, called on the game's thread
GXDrawDoneCallback s_drawDoneCb = nullptr;
GXDrawSyncCallback s_drawSyncCb = nullptr;
// display copies queued and done: the game's thread stays at most one frame ahead
uint32_t s_copiesPosted = 0, s_texCopiesPosted = 0;
std::atomic<uint32_t> s_copiesDone{0}, s_texCopiesDone{0};
uint32_t s_logFrames = 0;
double s_logWaited = 0;
uint64_t s_logBusy = 0;

void deliverDrawSync(void* token) {
    if (s_drawSyncCb) s_drawSyncCb(u16(uintptr_t(token)));
}
// sms_gx's draw sync callback while the GX thread runs (gx_fifo.cpp calls it there)
void gxDrawSync(u16 token) { port_gx_defer(deliverDrawSync, reinterpret_cast<void*>(uintptr_t(token))); }

bool enabled() {
    const char* e = getenv("SMS_GX_THREAD");
    return e && e[0] == '1';
}

void logFrame() {
    if (!gxt::s_log || ++s_logFrames < 600) return;
    const uint64_t busy = gxt::s_busyNs.load(std::memory_order_relaxed);
    char syncs[512];
    size_t at = 0;
    syncs[0] = 0;
    for (gxt::SyncCount& s : gxt::s_syncs) {
        if (!s.what) break;
        if (at < sizeof syncs) at += size_t(snprintf(syncs + at, sizeof syncs - at, " %s %.1f", s.what, s.n / 600.0));
        s.n = 0;
    }
    logmsg("gx thread: busy %.2f ms/frame, game waited %.2f ms/frame; per frame, waits for it:%s",
           double(busy - s_logBusy) / 1e6 / s_logFrames, (gxt::s_waited - s_logWaited) * 1e3 / s_logFrames, syncs);
    s_logBusy = busy;
    s_logWaited = gxt::s_waited;
    s_logFrames = 0;
}

extern "C" void colo_pad_shortcuts_start(void);   // host/horizon.c: L3+R3 menus, COLO_HD_TOGGLE
extern "C" int colo_warp_menu_open(void) { return gx::warpMenuVisible(); }   // (it reads the pad itself: horizon.c sends it no keys)
extern "C" int colo_hd_toggle_flip(void) {
    const bool on = !gx::hiresActive();
    gx::hiresSetActive(on);
    return on;
}

void start() {
    colo_pad_shortcuts_start();
    if (gxt::g_running.load() || !enabled()) return;
    gxt::s_ring = static_cast<uint8_t*>(malloc(gxt::kRing));
    if (!gxt::s_ring) {
        logmsg("GX thread: no memory for its queue, not started");
        return;
    }
    const char* l = getenv("SMS_GX_THREAD_LOG");
    gxt::s_log = l && l[0] == '1';
    memcpy(s_projection, g.projection, sizeof s_projection);
    memcpy(s_viewport, g.viewport, sizeof s_viewport);
    // the callbacks the game set so far: from now on called on its own thread
    s_drawDoneCb = GXSetDrawDoneCallback(nullptr);
    s_drawSyncCb = GXSetDrawSyncCallback(nullptr);
    if (s_drawSyncCb) GXSetDrawSyncCallback(gxDrawSync);
    pipeTakeOver();
    std::atomic<int> ready(0);
    gxt::s_thread = new std::thread(gxt::threadMain, &ready);
    // a real sleep, not a spin: the new thread moves itself onto this thread's core (port_thread_started), and newer
    // Atmosphere kernels move it at once, so a spin there (higher priority) starved it: black screen at start (user logs 2026-12-14)
    while (!ready.load(std::memory_order_acquire)) std::this_thread::sleep_for(std::chrono::microseconds(100));
    gxt::g_running.store(true);
    atexit(gxt::stopAtExit);
    logmsg("GX thread running");
}

struct Mtx34 { f32 m[3][4]; };
struct Mtx44 { f32 m[4][4]; };
struct Mtx23 { f32 m[2][3]; };

}  // namespace

// A call with only values: queued as it is.
#define GXT_ASYNC(name, params, args)                                  \
    extern "C" void __real_##name params;                              \
    extern "C" void __wrap_##name params {                             \
        if (gxt::alwaysQueued(#name) ? gxt::forwardAlways() : gxt::forward()) { \
            gxt::post([=] { __real_##name args; });                    \
            return;                                                    \
        }                                                              \
        __real_##name args;                                            \
    }
// A call whose answer (or effect on the caller's memory) is needed now: waits for the GX thread.
#define GXT_SYNC(name, params, args)                                   \
    extern "C" void __real_##name params;                              \
    extern "C" void __wrap_##name params {                             \
        if (gxt::alwaysQueued(#name) ? gxt::forwardAlways() : gxt::forward()) { \
            gxt::sync(#name, [&] { __real_##name args; });             \
            return;                                                    \
        }                                                              \
        __real_##name args;                                            \
    }
#define GXT_SYNC_RET(type, name, params, args)                         \
    extern "C" type __real_##name params;                              \
    extern "C" type __wrap_##name params {                             \
        if (gxt::alwaysQueued(#name) ? gxt::forwardAlways() : gxt::forward()) { \
            type r{};                                                  \
            gxt::sync(#name, [&] { r = __real_##name args; });         \
            return r;                                                  \
        }                                                              \
        return __real_##name args;                                     \
    }

extern "C" {

// ---------------------------------------------------------------- set-up
GXFifoObj* __real_GXInit(void* base, u32 size);
GXFifoObj* __wrap_GXInit(void* base, u32 size) {
    if (gxt::forward()) {
        GXFifoObj* r = nullptr;
        gxt::sync("GXInit", [&] { r = __real_GXInit(base, size); });
        return r;
    }
    GXFifoObj* r = __real_GXInit(base, size);
    start();
    return r;
}

// ---------------------------------------------------------------- the pipe
// (in the API's stream, a display list the game makes, or a FIFO it records, takes the bytes: gx_api.cpp)
void __real_GXPC_Write8(uint8_t v);
void __wrap_GXPC_Write8(uint8_t v) {
    if (gxt::forwardPipe()) {
        gxt::pipeBytes(&v, 1);
        return;
    }
    __real_GXPC_Write8(v);
}
void __real_GXPC_Write16(uint16_t v);
void __wrap_GXPC_Write16(uint16_t v) {
    if (gxt::forwardPipe()) {
        uint8_t b[2] = {uint8_t(v >> 8), uint8_t(v)};
        gxt::pipeBytes(b, 2);
        return;
    }
    __real_GXPC_Write16(v);
}
void __real_GXPC_Write32(uint32_t v);
void __wrap_GXPC_Write32(uint32_t v) {
    if (gxt::forwardPipe()) {
        uint8_t b[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
        gxt::pipeBytes(b, 4);
        return;
    }
    __real_GXPC_Write32(v);
}
void __real_GXPC_WriteF32(float f);
void __wrap_GXPC_WriteF32(float f) {
    uint32_t v;
    memcpy(&v, &f, 4);
    __wrap_GXPC_Write32(v);
}

// ---------------------------------------------------------------- FIFOs the GPU runs later (Pokémon XD)
// Recording starts from the GPU's state as the queue leaves it (the API's own copy is taken from it), and ends with
// the dirty vertex formats written to the GPU: the GX thread finishes what is queued first, then the game's thread
// switches (rarely: XD records from its first frame on). A run is queued with a copy of the stretch: the game reuses
// the FIFO once its breakpoint has come, which is at once here.
void __real_GXPC_FifoRecord(void* dest, void* base, unsigned int size);
void __wrap_GXPC_FifoRecord(void* dest, void* base, unsigned int size) {
    if (gxt::forwardAlways() && !gxt::g_fifoRec.load()) {
        gxt::noteSync("FIFO recording");
        gxt::finish();
    }
    __real_GXPC_FifoRecord(dest, base, size);
}
void __real_GXPC_FifoRecordEnd(void);
void __wrap_GXPC_FifoRecordEnd(void) {
    if (gxt::forwardAlways() && gxt::g_fifoRec.load()) {
        gxt::noteSync("FIFO recording's end");
        gxt::finish();
    }
    __real_GXPC_FifoRecordEnd();
}
unsigned int __real_GXPC_FifoRun(const void* data, unsigned int size);
unsigned int GXPC_FifoRunPlayback(const void* data, unsigned int size);   // gx_api.cpp: the run alone
unsigned int __wrap_GXPC_FifoRun(const void* data, unsigned int size) {
    if (!gxt::forwardAlways() || !data || !size) return __real_GXPC_FifoRun(data, size);
    void* copy = malloc(size);
    if (!copy) return __real_GXPC_FifoRun(data, size);
    memcpy(copy, data, size);
    COLO_FT(FT_G_RUN, size);  // COLO_FT
    gxt::post([=] {
        COLO_FT(FT_X_RUN_B, size);  // COLO_FT
        GXPC_FifoRunPlayback(copy, size);
        COLO_FT(FT_X_RUN_E, 0);  // COLO_FT
        free(copy);
    });
    // at once: a run is a command of a few bytes, and the GX thread wakes by itself only after 16 KiB of them; the
    // game waits for the draw sync tokens the run holds (GXReadDrawSync below)
    gxt::wake();
    return size;   // (what a stretch ending inside a command leaves is the GX thread's to log)
}

// XD's FIFO breakpoint (host/xd/gxfifo.c): fn(arg) on the GX thread once the runs queued before it have run, as the
// console's GPU reaches a breakpoint after the commands before it; at once without the thread
extern "C" void GXPC_FifoAfterRuns(void (*fn)(void*), void* arg) {
    if (!gxt::forwardAlways()) { fn(arg); return; }
    gxt::post([=] { fn(arg); });
    gxt::wake();
}

// ---------------------------------------------------------------- draw done and draw sync
void __real_GXSetDrawDone(void);
void __wrap_GXSetDrawDone(void) {
    if (gxt::forward()) {
        // Done for the game once the frame's texture copies are: the rest of the frame (draws, the display
        // copy) the GX thread finishes while the game goes on. A copy's write-back keys on the game's memory
        // at the copy (gx_render.cpp writeBackCopy), which the game may reuse once it goes on.
        const uint32_t n = s_texCopiesPosted;
        gxt::post([] { __real_GXSetDrawDone(); });
        if (s_texCopiesDone.load(std::memory_order_acquire) != n) {
            gxt::noteSync("texture copies");
            gxt::mainWait([&] { return s_texCopiesDone.load(std::memory_order_acquire) == n; });
        }
        if (s_drawDoneCb) s_drawDoneCb();
        return;
    }
    __real_GXSetDrawDone();
    // (a FIFO being recorded: the API encodes it, and the callback comes at once, as without the thread; the thread
    // keeps the game's callback itself)
    if (gxt::g_running.load() && gxt::g_fifoRec.load() && s_drawDoneCb) s_drawDoneCb();
}
void __real_GXDrawDone(void);
void __wrap_GXDrawDone(void) {
    if (gxt::forwardAlways()) {
        gxt::sync("GXDrawDone", [] { __real_GXDrawDone(); });
        if (s_drawDoneCb) s_drawDoneCb();
        return;
    }
    __real_GXDrawDone();
}
GXT_SYNC(GXWaitDrawDone, (void), ())
GXDrawDoneCallback __real_GXSetDrawDoneCallback(GXDrawDoneCallback cb);
GXDrawDoneCallback __wrap_GXSetDrawDoneCallback(GXDrawDoneCallback cb) {
    if (!gxt::g_running.load()) return __real_GXSetDrawDoneCallback(cb);
    GXDrawDoneCallback old = s_drawDoneCb;
    s_drawDoneCb = cb;
    return old;
}
GXDrawSyncCallback __real_GXSetDrawSyncCallback(GXDrawSyncCallback cb);
GXDrawSyncCallback __wrap_GXSetDrawSyncCallback(GXDrawSyncCallback cb) {
    if (!gxt::g_running.load()) return __real_GXSetDrawSyncCallback(cb);
    GXDrawSyncCallback old = s_drawSyncCb;
    s_drawSyncCb = cb;
    const bool on = cb != nullptr;
    gxt::post([=] { __real_GXSetDrawSyncCallback(on ? gxDrawSync : nullptr); });
    return old;
}
GXT_ASYNC(GXSetDrawSync, (u16 token), (token))
// The last draw sync token the GPU passed. While a FIFO is recorded (XD) the game polls it until a run it queued
// gets there: it sleeps until what is queued has run (finish), instead of polling on. Polling, the game's thread spun
// on its core for half of XD's field frame on the console (profile, 2026-11-22) while the GX thread waited for a
// turn on its own; asleep, its core is free for the GX thread (horizon.c: core 0, beside the game).
u16 __real_GXReadDrawSync(void);
u16 __wrap_GXReadDrawSync(void) {
    if (gxt::forward()) {
        u16 r = 0;
        gxt::sync("GXReadDrawSync", [&] { r = __real_GXReadDrawSync(); });
        return r;
    }
    if (gxt::forwardAlways()) {
        if (gxt::tokenSleep()) {   // (only while recording: forward() above takes the rest)
            static u16 last;
            return last = gxt::waitToken(last);
        }
        gxt::finish();
    }
    return __real_GXReadDrawSync();
}
GXT_SYNC_RET(BOOL, IsWriteGatherBufferEmpty, (void), ())
GXT_ASYNC(GXFlush, (void), ())
GXT_SYNC(GXPeekARGB, (u16 x, u16 y, u32* color), (x, y, color))
GXT_SYNC(GXPeekZ, (u16 x, u16 y, u32* z), (x, y, z))

// ---------------------------------------------------------------- display lists and copies
GXT_ASYNC(GXBeginDisplayList, (void* list, u32 size), (list, size))
GXT_SYNC_RET(u32, GXEndDisplayList, (void), ())
GXT_ASYNC(GXCallDisplayList, (void* list, u32 nbytes), (list, nbytes))
void __real_GXCopyTex(void* dest, GXBool clear);
void __wrap_GXCopyTex(void* dest, GXBool clear) {
    if (gxt::forward()) {
        s_texCopiesPosted++;
        gxt::post([=] {
            __real_GXCopyTex(dest, clear);
            s_texCopiesDone.fetch_add(1, std::memory_order_release);
        });
        return;
    }
    __real_GXCopyTex(dest, clear);
}
void __real_GXCopyDisp(void* dest, GXBool clear);
void __wrap_GXCopyDisp(void* dest, GXBool clear) {
    if (gxt::forward()) {
        // at most one frame ahead of the GX thread: the last display copy must be done
        const uint32_t n = ++s_copiesPosted;
        if (s_copiesDone.load(std::memory_order_acquire) + 1 < n) {
            gxt::noteSync("frame ahead");
            gxt::mainWait([&] { return s_copiesDone.load(std::memory_order_acquire) + 1 >= n; });
        }
        gxt::post([=] {
            __real_GXCopyDisp(dest, clear);
            s_copiesDone.fetch_add(1, std::memory_order_release);
        });
        logFrame();
        return;
    }
    __real_GXCopyDisp(dest, clear);
}
GXT_ASYNC(GXSetDispCopyDst, (u16 wd, u16 ht), (wd, ht))
GXT_ASYNC(GXSetDispCopyFrame2Field, (GXCopyMode mode), (mode))
GXT_ASYNC(GXSetDispCopyGamma, (GXGamma gamma), (gamma))
void __real_GXSetDispCopySrc(u16 left, u16 top, u16 wd, u16 ht);
void __wrap_GXSetDispCopySrc(u16 left, u16 top, u16 wd, u16 ht) {
    if (!gxt::onGxThread()) s_dispHt = u16(((ht - 1u) & 0x3FF) + 1);
    if (gxt::forward()) {
        gxt::post([=] { __real_GXSetDispCopySrc(left, top, wd, ht); });
        return;
    }
    __real_GXSetDispCopySrc(left, top, wd, ht);
}
u32 __real_GXSetDispCopyYScale(f32 vscale);
u32 __wrap_GXSetDispCopyYScale(f32 vscale) {
    if (gxt::forward()) {  // the answer from the height the game set (as the function computes it)
        gxt::post([=] { __real_GXSetDispCopyYScale(vscale); });
        return u32(GXGetNumXfbLines(s_dispHt, vscale));
    }
    return __real_GXSetDispCopyYScale(vscale);
}
GXT_ASYNC(GXSetTexCopyDst, (u16 wd, u16 ht, GXTexFmt fmt, GXBool mipmap), (wd, ht, fmt, mipmap))
GXT_ASYNC(GXSetTexCopySrc, (u16 left, u16 top, u16 wd, u16 ht), (left, top, wd, ht))
GXT_ASYNC(GXSetCopyClamp, (GXFBClamp clamp), (clamp))
GXT_ASYNC(GXSetCopyClear, (GXColor c, u32 z), (c, z))
void __real_GXSetCopyFilter(GXBool aa, const u8 pattern[12][2], GXBool vf, const u8 vfilter[7]);
void __wrap_GXSetCopyFilter(GXBool aa, const u8 pattern[12][2], GXBool vf, const u8 vfilter[7]) {
    if (gxt::forward()) {
        struct { u8 p[12][2]; u8 v[7]; bool hasP, hasV; } c = {};
        c.hasP = pattern != nullptr;
        c.hasV = vfilter != nullptr;
        if (pattern) memcpy(c.p, pattern, sizeof c.p);
        if (vfilter) memcpy(c.v, vfilter, sizeof c.v);
        gxt::post([=] { __real_GXSetCopyFilter(aa, c.hasP ? c.p : nullptr, vf, c.hasV ? c.v : nullptr); });
        return;
    }
    __real_GXSetCopyFilter(aa, pattern, vf, vfilter);
}

// ---------------------------------------------------------------- vertices
// (into the pipe on the game's thread, so that a primitive's bytes stay together for the parser;
// SMS_GX_TRACE_BT's note of the caller is left out)
extern GXBool __GXinBegin;
void __real_GXBegin(GXPrimitive type, GXVtxFmt fmt, u16 nverts);
void __wrap_GXBegin(GXPrimitive type, GXVtxFmt fmt, u16 nverts) {
    if (gxt::forward()) {
        __GXinBegin = GX_TRUE;
        const uint8_t b[3] = {uint8_t(type | fmt), uint8_t(nverts >> 8), uint8_t(nverts)};
        gxt::pipeBytes(b, 3);
        return;
    }
    __real_GXBegin(type, fmt, nverts);
}
GXT_ASYNC(GXClearVtxDesc, (void), ())
GXT_ASYNC(GXSetVtxDesc, (GXAttr attr, GXAttrType type), (attr, type))
void __real_GXSetVtxDescv(const GXVtxDescList* list);
void __wrap_GXSetVtxDescv(const GXVtxDescList* list) {
    if (gxt::forward()) {  // (as the function: each entry in turn)
        for (; list->attr != GX_VA_NULL; list++) {
            const GXAttr a = list->attr;
            const GXAttrType t = list->type;
            gxt::post([=] { GXSetVtxDesc(a, t); });
        }
        return;
    }
    __real_GXSetVtxDescv(list);
}
GXT_ASYNC(GXSetVtxAttrFmt, (GXVtxFmt fmt, GXAttr attr, GXCompCnt cnt, GXCompType type, u8 frac), (fmt, attr, cnt, type, frac))
void __real_GXSetVtxAttrFmtv(GXVtxFmt fmt, const GXVtxAttrFmtList* list);
void __wrap_GXSetVtxAttrFmtv(GXVtxFmt fmt, const GXVtxAttrFmtList* list) {
    if (gxt::forward()) {
        for (; list->attr != GX_VA_NULL; list++) {
            const GXVtxAttrFmtList e = *list;
            gxt::post([=] { GXSetVtxAttrFmt(fmt, e.attr, e.cnt, e.type, e.frac); });
        }
        return;
    }
    __real_GXSetVtxAttrFmtv(fmt, list);
}
GXT_ASYNC(GXSetArray, (GXAttr attr, const void* base, u8 stride), (attr, base, stride))
GXT_ASYNC(GXInvalidateVtxCache, (void), ())
GXT_SYNC(GXGetVtxDesc, (GXAttr attr, GXAttrType* type), (attr, type))
GXT_SYNC(GXGetVtxAttrFmt, (GXVtxFmt fmt, GXAttr attr, GXCompCnt* cnt, GXCompType* type, u8* frac), (fmt, attr, cnt, type, frac))

// ---------------------------------------------------------------- transform
void __real_GXLoadPosMtxImm(f32 mtx[3][4], u32 id);
void __wrap_GXLoadPosMtxImm(f32 mtx[3][4], u32 id) {
    if (gxt::forward()) {
        Mtx34 m;
        memcpy(m.m, mtx, sizeof m.m);
        gxt::post([=] { Mtx34 c = m; __real_GXLoadPosMtxImm(c.m, id); });
        return;
    }
    __real_GXLoadPosMtxImm(mtx, id);
}
void __real_GXLoadNrmMtxImm(f32 mtx[3][4], u32 id);
void __wrap_GXLoadNrmMtxImm(f32 mtx[3][4], u32 id) {
    if (gxt::forward()) {
        Mtx34 m;
        memcpy(m.m, mtx, sizeof m.m);
        gxt::post([=] { Mtx34 c = m; __real_GXLoadNrmMtxImm(c.m, id); });
        return;
    }
    __real_GXLoadNrmMtxImm(mtx, id);
}
void __real_GXLoadTexMtxImm(f32 mtx[][4], u32 id, GXTexMtxType type);
void __wrap_GXLoadTexMtxImm(f32 mtx[][4], u32 id, GXTexMtxType type) {
    if (gxt::forward()) {  // (a 2x4 matrix may have no third row)
        Mtx34 m = {};
        memcpy(m.m, mtx, type == GX_MTX2x4 ? sizeof(f32) * 8 : sizeof m.m);
        gxt::post([=] { Mtx34 c = m; __real_GXLoadTexMtxImm(c.m, id, type); });
        return;
    }
    __real_GXLoadTexMtxImm(mtx, id, type);
}
GXT_ASYNC(GXLoadPosMtxIndx, (u16 idx, u32 id), (idx, id))
GXT_ASYNC(GXLoadNrmMtxIndx3x3, (u16 idx, u32 id), (idx, id))
GXT_ASYNC(GXLoadTexMtxIndx, (u16 idx, u32 id, GXTexMtxType type), (idx, id, type))
GXT_ASYNC(GXSetCurrentMtx, (u32 id), (id))
void __real_GXSetProjection(f32 mtx[4][4], GXProjectionType type);
void __wrap_GXSetProjection(f32 mtx[4][4], GXProjectionType type) {
    if (!gxt::onGxThread()) {  // GXGetProjectionv's answer, as GXSetProjection makes it
        float* p = s_projection;
        p[0] = float(type);
        p[1] = mtx[0][0];
        p[3] = mtx[1][1];
        p[5] = mtx[2][2];
        p[6] = mtx[2][3];
        p[2] = type == GX_ORTHOGRAPHIC ? mtx[0][3] : mtx[0][2];
        p[4] = type == GX_ORTHOGRAPHIC ? mtx[1][3] : mtx[1][2];
    }
    if (gxt::forward()) {
        Mtx44 m;
        memcpy(m.m, mtx, sizeof m.m);
        gxt::post([=] { Mtx44 c = m; __real_GXSetProjection(c.m, type); });
        return;
    }
    __real_GXSetProjection(mtx, type);
}
void __real_GXSetProjectionv(f32* ptr);
void __wrap_GXSetProjectionv(f32* ptr) {
    if (!gxt::onGxThread()) memcpy(s_projection, ptr, sizeof s_projection);
    if (gxt::forward()) {
        struct { f32 p[7]; } c;
        memcpy(c.p, ptr, sizeof c.p);
        gxt::post([=] { auto d = c; __real_GXSetProjectionv(d.p); });
        return;
    }
    __real_GXSetProjectionv(ptr);
}
void __real_GXGetProjectionv(f32* ptr);
void __wrap_GXGetProjectionv(f32* ptr) {
    if (gxt::forward()) {
        memcpy(ptr, s_projection, sizeof s_projection);
        return;
    }
    __real_GXGetProjectionv(ptr);
}
void __real_GXSetViewportJitter(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz, u32 field);
void __wrap_GXSetViewportJitter(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz, u32 field) {
    if (!gxt::onGxThread()) {  // GXGetViewportv's answer, as GXSetViewportJitter keeps it
        s_viewport[0] = left;
        s_viewport[1] = field == 0 ? top - 0.5f : top;
        s_viewport[2] = wd;
        s_viewport[3] = ht;
        s_viewport[4] = nearz;
        s_viewport[5] = farz;
    }
    if (gxt::forward()) {
        gxt::post([=] { __real_GXSetViewportJitter(left, top, wd, ht, nearz, farz, field); });
        return;
    }
    __real_GXSetViewportJitter(left, top, wd, ht, nearz, farz, field);
}
void __wrap_GXSetViewport(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz) {
    __wrap_GXSetViewportJitter(left, top, wd, ht, nearz, farz, 1);  // (as GXSetViewport does)
}
void __real_GXGetViewportv(f32* vp);
void __wrap_GXGetViewportv(f32* vp) {
    if (gxt::forward()) {
        memcpy(vp, s_viewport, sizeof s_viewport);
        return;
    }
    __real_GXGetViewportv(vp);
}
GXT_ASYNC(GXSetScissor, (u32 left, u32 top, u32 wd, u32 ht), (left, top, wd, ht))
GXT_SYNC(GXGetScissor, (u32* left, u32* top, u32* wd, u32* ht), (left, top, wd, ht))
GXT_ASYNC(GXSetScissorBoxOffset, (s32 x, s32 y), (x, y))
GXT_ASYNC(GXSetClipMode, (GXClipMode mode), (mode))

// ---------------------------------------------------------------- geometry state
GXT_ASYNC(GXSetCullMode, (GXCullMode mode), (mode))
GXT_SYNC(GXGetCullMode, (GXCullMode* mode), (mode))
GXT_ASYNC(GXSetCoPlanar, (GXBool enable), (enable))
GXT_ASYNC(GXSetLineWidth, (u8 width, GXTexOffset off), (width, off))
GXT_ASYNC(GXSetPointSize, (u8 size, GXTexOffset off), (size, off))
GXT_ASYNC(GXEnableTexOffsets, (GXTexCoordID coord, u8 line, u8 point), (coord, line, point))
GXT_ASYNC(GXSetTexCoordGen2, (GXTexCoordID dst, GXTexGenType func, GXTexGenSrc src, u32 mtx, GXBool normalize, u32 pt),
          (dst, func, src, mtx, normalize, pt))
GXT_ASYNC(GXSetNumTexGens, (u8 n), (n))

// ---------------------------------------------------------------- lighting
void __real_GXLoadLightObjImm(GXLightObj* o, GXLightID light);
void __wrap_GXLoadLightObjImm(GXLightObj* o, GXLightID light) {
    if (gxt::forward()) {
        const GXLightObj c = *o;
        gxt::post([=] { GXLightObj d = c; __real_GXLoadLightObjImm(&d, light); });
        return;
    }
    __real_GXLoadLightObjImm(o, light);
}
GXT_ASYNC(GXLoadLightObjIndx, (u32 idx, GXLightID light), (idx, light))
GXT_ASYNC(GXSetChanAmbColor, (GXChannelID chan, GXColor c), (chan, c))
GXT_ASYNC(GXSetChanMatColor, (GXChannelID chan, GXColor c), (chan, c))
GXT_ASYNC(GXSetNumChans, (u8 n), (n))
GXT_ASYNC(GXSetChanCtrl, (GXChannelID chan, GXBool enable, GXColorSrc amb, GXColorSrc mat, u32 mask, GXDiffuseFn diff, GXAttnFn attn),
          (chan, enable, amb, mat, mask, diff, attn))

// ---------------------------------------------------------------- textures
void __real_GXLoadTexObjPreLoaded(GXTexObj* obj, GXTexRegion* region, GXTexMapID id);
void __wrap_GXLoadTexObjPreLoaded(GXTexObj* obj, GXTexRegion* region, GXTexMapID id) {
    if (gxt::forward()) {
        const GXTexObj c = *obj;
        gxt::post([=] { GXTexObj d = c; __real_GXLoadTexObjPreLoaded(&d, region, id); });
        return;
    }
    __real_GXLoadTexObjPreLoaded(obj, region, id);
}
void __real_GXLoadTexObj(GXTexObj* obj, GXTexMapID id);
void __wrap_GXLoadTexObj(GXTexObj* obj, GXTexMapID id) {
    if (gxt::forward()) {
        const GXTexObj c = *obj;
        gxt::post([=] { GXTexObj d = c; __real_GXLoadTexObj(&d, id); });
        return;
    }
    __real_GXLoadTexObj(obj, id);
}
void __real_GXLoadTlut(GXTlutObj* obj, u32 name);
void __wrap_GXLoadTlut(GXTlutObj* obj, u32 name) {
    if (gxt::forward()) {
        const GXTlutObj c = *obj;
        gxt::post([=] { GXTlutObj d = c; __real_GXLoadTlut(&d, name); });
        return;
    }
    __real_GXLoadTlut(obj, name);
}
GXT_ASYNC(GXInvalidateTexAll, (void), ())
GXT_ASYNC(GXInvalidateTexRegion, (GXTexRegion* region), (region))
GXT_ASYNC(GXSetTexCoordScaleManually, (GXTexCoordID coord, u8 enable, u16 ss, u16 ts), (coord, enable, ss, ts))
GXT_ASYNC(GXSetTexCoordCylWrap, (GXTexCoordID coord, u8 s, u8 t), (coord, s, t))
GXT_ASYNC(GXSetTexCoordBias, (GXTexCoordID coord, u8 s, u8 t), (coord, s, t))

// ---------------------------------------------------------------- TEV
GXT_ASYNC(GXSetTevOp, (GXTevStageID id, GXTevMode mode), (id, mode))
GXT_ASYNC(GXSetTevColorIn, (GXTevStageID s, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d), (s, a, b, c, d))
GXT_ASYNC(GXSetTevAlphaIn, (GXTevStageID s, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d), (s, a, b, c, d))
GXT_ASYNC(GXSetTevColorOp, (GXTevStageID s, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out),
          (s, op, bias, scale, clamp, out))
GXT_ASYNC(GXSetTevAlphaOp, (GXTevStageID s, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out),
          (s, op, bias, scale, clamp, out))
GXT_ASYNC(GXSetTevColor, (GXTevRegID id, GXColor c), (id, c))
GXT_ASYNC(GXSetTevColorS10, (GXTevRegID id, GXColorS10 c), (id, c))
GXT_ASYNC(GXSetTevKColor, (GXTevKColorID id, GXColor c), (id, c))
GXT_ASYNC(GXSetTevKColorSel, (GXTevStageID s, GXTevKColorSel sel), (s, sel))
GXT_ASYNC(GXSetTevKAlphaSel, (GXTevStageID s, GXTevKAlphaSel sel), (s, sel))
GXT_ASYNC(GXSetTevSwapMode, (GXTevStageID s, GXTevSwapSel ras, GXTevSwapSel tex), (s, ras, tex))
GXT_ASYNC(GXSetTevSwapModeTable, (GXTevSwapSel t, GXTevColorChan r, GXTevColorChan gch, GXTevColorChan b, GXTevColorChan a),
          (t, r, gch, b, a))
GXT_ASYNC(GXSetAlphaCompare, (GXCompare c0, u8 ref0, GXAlphaOp op, GXCompare c1, u8 ref1), (c0, ref0, op, c1, ref1))
GXT_ASYNC(GXSetZTexture, (GXZTexOp op, GXTexFmt fmt, u32 bias), (op, fmt, bias))
GXT_ASYNC(GXSetTevOrder, (GXTevStageID s, GXTexCoordID coord, GXTexMapID map, GXChannelID color), (s, coord, map, color))
GXT_ASYNC(GXSetNumTevStages, (u8 n), (n))
GXT_ASYNC(GXSetTevIndirect, (GXTevStageID s, GXIndTexStageID ind, GXIndTexFormat fmt, GXIndTexBiasSel bias, GXIndTexMtxID mtx,
                             GXIndTexWrap ws, GXIndTexWrap wt, GXBool addPrev, GXBool utcLod, GXIndTexAlphaSel alpha),
          (s, ind, fmt, bias, mtx, ws, wt, addPrev, utcLod, alpha))
void __real_GXSetIndTexMtx(GXIndTexMtxID id, f32 offset[2][3], s8 scaleExp);
void __wrap_GXSetIndTexMtx(GXIndTexMtxID id, f32 offset[2][3], s8 scaleExp) {
    if (gxt::forward()) {
        Mtx23 m;
        memcpy(m.m, offset, sizeof m.m);
        gxt::post([=] { Mtx23 c = m; __real_GXSetIndTexMtx(id, c.m, scaleExp); });
        return;
    }
    __real_GXSetIndTexMtx(id, offset, scaleExp);
}
GXT_ASYNC(GXSetIndTexCoordScale, (GXIndTexStageID ind, GXIndTexScale ss, GXIndTexScale ts), (ind, ss, ts))
GXT_ASYNC(GXSetIndTexOrder, (GXIndTexStageID ind, GXTexCoordID coord, GXTexMapID map), (ind, coord, map))
GXT_ASYNC(GXSetNumIndStages, (u8 n), (n))
GXT_ASYNC(GXSetTevDirect, (GXTevStageID s), (s))
GXT_ASYNC(GXSetTevIndWarp, (GXTevStageID s, GXIndTexStageID ind, u8 signedOffset, u8 replace, GXIndTexMtxID mtx),
          (s, ind, signedOffset, replace, mtx))
GXT_ASYNC(GXSetTevIndTile, (GXTevStageID s, GXIndTexStageID ind, u16 tileS, u16 tileT, u16 spS, u16 spT, GXIndTexFormat fmt,
                            GXIndTexMtxID mtx, GXIndTexBiasSel bias, GXIndTexAlphaSel alpha),
          (s, ind, tileS, tileT, spS, spT, fmt, mtx, bias, alpha))
GXT_ASYNC(GXSetTevIndBumpST, (GXTevStageID s, GXIndTexStageID ind, GXIndTexMtxID mtx), (s, ind, mtx))
GXT_ASYNC(GXSetTevIndBumpXYZ, (GXTevStageID s, GXIndTexStageID ind, GXIndTexMtxID mtx), (s, ind, mtx))
GXT_ASYNC(GXSetTevIndRepeat, (GXTevStageID s), (s))

// ---------------------------------------------------------------- pixel state
GXT_ASYNC(GXSetFog, (GXFogType type, f32 startz, f32 endz, f32 nearz, f32 farz, GXColor color), (type, startz, endz, nearz, farz, color))
void __real_GXSetFogRangeAdj(GXBool enable, u16 center, GXFogAdjTable* table);
void __wrap_GXSetFogRangeAdj(GXBool enable, u16 center, GXFogAdjTable* table) {
    if (gxt::forward()) {
        GXFogAdjTable c = {};
        const bool has = table != nullptr;
        if (table) c = *table;
        gxt::post([=] { GXFogAdjTable d = c; __real_GXSetFogRangeAdj(enable, center, has ? &d : nullptr); });
        return;
    }
    __real_GXSetFogRangeAdj(enable, center, table);
}
GXT_ASYNC(GXSetBlendMode, (GXBlendMode type, GXBlendFactor src, GXBlendFactor dst, GXLogicOp op), (type, src, dst, op))
GXT_ASYNC(GXSetColorUpdate, (GXBool e), (e))
GXT_ASYNC(GXSetAlphaUpdate, (GXBool e), (e))
GXT_ASYNC(GXSetDither, (GXBool e), (e))
GXT_ASYNC(GXSetZMode, (GXBool enable, GXCompare func, GXBool update), (enable, func, update))
GXT_ASYNC(GXSetZCompLoc, (GXBool before), (before))
GXT_ASYNC(GXSetPixelFmt, (GXPixelFmt pix, GXZFmt16 z), (pix, z))
GXT_ASYNC(GXSetDstAlpha, (GXBool enable, u8 alpha), (enable, alpha))
GXT_ASYNC(GXSetFieldMask, (GXBool odd, GXBool even), (odd, even))
GXT_ASYNC(GXSetFieldMode, (GXBool field, GXBool half), (field, half))

// ---------------------------------------------------------------- the port's own calls
GXT_ASYNC(GXPC_InvalidateRange, (const void* p, uint32_t size), (p, size))
GXT_ASYNC(GXPC_MemoryWritten, (const void* p, uint32_t size), (p, size))
GXT_ASYNC(GXPC_SetDefaultArrayBigEndian, (int bigEndian), (bigEndian))
GXT_ASYNC(GXPC_SetArrayBigEndian, (int attr, int bigEndian), (attr, bigEndian))
GXT_ASYNC(GXPC_AddBigEndianRange, (const void* p, uint32_t size), (p, size))
GXT_ASYNC(GXPC_RemoveBigEndianRange, (const void* p), (p))
GXT_ASYNC(GXPC_SetEdgeAnchor2D, (int on), (on))
GXT_ASYNC(GXPC_SetStretch2D, (int on), (on))
GXT_ASYNC(GXPC_SetWide2D, (int on), (on))
GXT_ASYNC(GXPC_SetHud, (int on), (on))
GXT_ASYNC(GXPC_SetWidescreen, (float widthOver43), (widthOver43))
GXT_ASYNC(GXPC_SetWidescreenAuto, (int on), (on))
GXT_ASYNC(GXPC_SkipNextPresent, (int skip), (skip))
GXT_SYNC(GXPC_SetWindowIcon, (const uint8_t* rgba, int w, int h), (rgba, w, h))
GXT_SYNC(GXPC_SetWindowTitle, (const char* title), (title))

}  // extern "C"
