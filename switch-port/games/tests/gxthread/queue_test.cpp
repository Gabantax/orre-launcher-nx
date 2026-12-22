// Gate test of the GX thread's queue (gx_gxthread.cpp, port patch 99zzzzzm), its code taken out by run.sh into
// queue_extract.inc and run with a real GX thread (threadMain) under ThreadSanitizer. Checks:
// - 300k commands of mixed sizes and pipe bytes between them, with syncs, run once each, in the order sent, and a
//   sync's work sees everything sent before it; the ring (16 MiB) wraps several times, its space waits included;
// - a store holds commands back: fewer stores than a fifth of the commands;
// - what is held back is never lost: a command smaller than a KiB is not run until a wait, wake() or publishNow()
//   makes it visible, and then it runs without anything more sent; finish() runs everything;
// - SMS_GX_PUBLISH_BYTES=0 (s_publishBytes 0): every command visible as it is sent, as before.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "gx_gxthread.h"
#include "bottleneck.h"

extern "C" {
int colo_bn_on = 0;
void colo_bn_add(int, uint64_t) {}
void port_thread_started(const char*) {}
void port_wait_begin(void) {}
void port_wait_end(void) {}
void port_wait_poll(void) {}
}

namespace gx {
struct { uint16_t drawSyncToken; } g;
double monoSeconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void logmsg(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    printf("\n");
}
[[noreturn]] void fatal(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    printf("\nFAIL: fatal\n");
    exit(1);
}
namespace glt { double waitedSeconds() { return 0; } }
// the GX thread's end of the pipe: 4-byte sequence numbers, checked in order (GX thread only)
static uint32_t s_next = 0;   // the next sequence number to run (GX thread)
static std::atomic<uint32_t> s_ran{0};
static int s_bad = 0;
static void seen(uint32_t seq) {
    if (seq != s_next && s_bad++ < 5) printf("FAIL: ran %u, expected %u\n", seq, s_next);
    s_next = seq + 1;
    s_ran.store(s_next, std::memory_order_release);
}
void pipeConsume(const uint8_t* bytes, uint32_t n) {
    if (n % 4 && s_bad++ < 5) printf("FAIL: pipe bytes not whole (%u)\n", n);
    for (uint32_t i = 0; i + 4 <= n; i += 4) {
        uint32_t v;
        memcpy(&v, bytes + i, 4);
        seen(v);
    }
}
namespace gxt {
#include "queue_extract.inc"
}  // namespace gxt
}  // namespace gx

using namespace gx;
static int s_fail = 0;
#define CHECK(c, ...)                      \
    do {                                   \
        if (!(c)) {                        \
            printf("FAIL %d: ", __LINE__); \
            printf(__VA_ARGS__);           \
            printf("\n");                  \
            s_fail++;                      \
        }                                  \
    } while (0)

struct Cmd {   // a command carrying its sequence number and some payload
    uint32_t seq;
    uint32_t pad[3];
    void operator()() const { seen(seq); }
};
struct Big {
    uint32_t seq;
    uint8_t pad[4092];
    void operator()() const { seen(seq); }
};
struct Flag {
    std::atomic<int>* f;
    void operator()() const { f->store(1, std::memory_order_release); }
};
static bool waitFor(const std::atomic<int>& f, int ms) {
    for (int i = 0; i < ms; i++) {
        if (f.load(std::memory_order_acquire)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return f.load(std::memory_order_acquire) != 0;
}

int main() {
    gxt::s_ring = static_cast<uint8_t*>(malloc(gxt::kRing));
    std::atomic<int> ready(0);
    gxt::s_thread = new std::thread(gxt::threadMain, &ready);   // (as start(): stop() joins it)
    while (!ready.load(std::memory_order_acquire)) std::this_thread::sleep_for(std::chrono::microseconds(100));
    gxt::g_running.store(true);

    // ---- order under load
    uint32_t seq = 0, cmds = 0, syncs = 0;
    uint64_t sent = 0;
    uint32_t rnd = 12345;
    auto next = [&] { rnd = rnd * 1103515245u + 12345u; return rnd >> 8; };
    const uint64_t stores0 = gxt::s_pubStores;
    for (int i = 0; i < 300000; i++) {
        const uint32_t r = next() % 1000;
        if (r < 600) {
            gxt::post(Cmd{seq++, {}});
            sent += 32;
        } else if (r < 950) {
            const int k = 1 + int(next() % 8);
            for (int j = 0; j < k; j++) { uint32_t v = seq++; gxt::pipeBytes(&v, 4); }
            sent += 4 * k;
        } else if (r < 997) {
            static Big b;
            b.seq = seq++;
            gxt::post(b);
            sent += 4096 + 16;
        } else {
            const uint32_t want = seq;
            uint32_t got = 0;
            gxt::sync("test", [&] { got = s_next; });
            CHECK(got == want, "sync saw %u of %u", got, want);
            syncs++;
        }
        cmds++;
    }
    gxt::finish();
    CHECK(s_ran.load() == seq, "finish: %u of %u ran", s_ran.load(), seq);
    const uint64_t stores = gxt::s_pubStores - stores0;
    CHECK(stores * 5 < cmds, "%llu stores for %u commands", (unsigned long long)stores, cmds);
    CHECK(sent > 3 * gxt::kRing, "the ring wrapped only %.1f times", double(sent) / double(gxt::kRing));

    // ---- what a store holds back: invisible until a wait, wake() or publishNow(); then run with nothing more sent
    {
        std::atomic<int> f1(0), f2(0), f3(0);
        gxt::post(Flag{&f1});
        CHECK(!waitFor(f1, 30), "a command held back ran");
        gxt::wake();
        CHECK(waitFor(f1, 2000), "wake(): not run");
        gxt::post(Flag{&f2});
        gxt::publishNow();
        CHECK(waitFor(f2, 2000), "publishNow(): not run");
        uint32_t v = seq++;
        gxt::pipeBytes(&v, 4);
        gxt::post(Flag{&f3});
        gxt::finish();
        CHECK(f3.load() && s_ran.load() == seq, "finish(): not run");
    }
    // ---- SMS_GX_PUBLISH_BYTES=0: every command at once
    {
        gxt::s_publishBytes = 0;
        std::atomic<int> f(0);
        gxt::post(Flag{&f});
        CHECK(waitFor(f, 2000), "publish bytes 0: not run");
        gxt::s_publishBytes = 1024;
    }

    gxt::stopAtExit();
    CHECK(s_bad == 0, "%d out of order", s_bad);
    if (s_fail) return printf("FAIL queue_test: %d\n", s_fail), 1;
    printf("PASS queue_test: %u commands (%u syncs) in order, %.1f ring laps, %llu stores, held-back commands run at wake/publishNow/finish\n",
           cmds, syncs, double(sent) / double(gxt::kRing), (unsigned long long)stores);
    return 0;
}
