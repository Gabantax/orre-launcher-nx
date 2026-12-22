// Gate test of the in-game settings menu's renderer rows (ext/sms_gx/src/gx_settings.cpp as port patch 99zzzzzr leaves
// it, built with __SWITCH__), against stubs of the renderer and with a real GX thread and a GL queue that counts its
// producers:
//  - while the GX thread runs, every GL command the rows queue comes from the GX thread (the GL queue's one producer;
//    from the game's thread it tore the queue: XD's crash at 0x43210000, console, 2026-12-21), and the game's thread gets
//    its answer back; without the GX thread they run where they are called
//  - Resolution lists 1.5x (the Switch's 720 lines), names it "1.5x" as ingame.h ig_convert reads it, keeps it after
//    another scale was picked, and a scale outside the list (FSR's 1.27) is listed in its place
//  - get() never gives an index outside the list, valueName() and set() refuse one
#include "gx_internal.h"
#include "gx_glthread.h"
#include "gx_gxthread.h"
#include "sms_gx/gx_pc.h"
#include "port_settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <condition_variable>
#include <mutex>
#include <thread>

static int g_fails;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); g_fails++; } \
    } while (0)

// ---- the renderer's state, as stubs
static float s_scale = 1.5f;
static int s_msaa = 0;
static float s_aniso = 4.0f;
static gx::PostSettings s_post;
static std::thread::id s_gameThread;

namespace gx {
float efbScale() { return s_scale; }
bool rendererReady() { return true; }
int rendererMsaa() { return s_msaa; }
int rendererMaxSamples() { return 4; }
float textureAniso() { return s_aniso; }
float textureMaxAniso() { return 16.0f; }
void textureResetSamplers(float a) { s_aniso = a; }
bool rendererResize(float scale, int msaa) { s_scale = scale; s_msaa = msaa; return true; }
void rendererEfbSize(int* w, int* h) { *w = int(640 * s_scale); *h = int(528 * s_scale); }
PostSettings postSettings() { return s_post; }
void postApply(const PostSettings& p) { s_post = p; }
bool hdrActive() { return false; }
int platformVsync() { return 1; }
bool platformSetVsync(int) { return true; }
int platformDisplay() { return 0; }
int platformDisplayCount() { return 1; }
bool platformHasWindow() { return true; }
bool platformExclusive() { return false; }
bool platformFullscreen() { return true; }
bool platformMouseLook() { return false; }
bool platformRawMouse() { return false; }
bool platformRawMouseMatters() { return false; }
float platformFsrScale(int) { return 1.27f; }
int platformFsrModeAtStart() { return -1; }
void platformFullscreenSize(int* w, int* h) { *w = *h = 0; }
std::vector<DisplaySize> platformFullscreenSizes(int) { return {}; }
void platformRequestDisplay(int) {}
void platformRequestRawMouse(bool) {}
void platformRequestExclusive(bool) {}
void platformRequestMouseLook(bool) {}
void platformRequestFullscreen(bool) {}
void platformRequestFullscreenSize(int, int) {}
}  // namespace gx
extern "C" void GXPC_OverlayToggle(void) {}
extern "C" int GXPC_OverlayVisible(void) { return 0; }

// ---- the GL queue: runs each command at once (as the GL thread would), counting who queued it
static int s_glFromGx, s_glFromGame, s_glFromOther;
namespace gx {
namespace glt {
alignas(16) static unsigned char s_cmd[4096];
static Thunk s_fn;
static thread_local bool t_onGl;
bool onGlThread() { return t_onGl; }
void* reserve(Thunk fn, size_t bytes) {
    if (bytes > sizeof s_cmd) abort();
    if (gxt::g_running.load() && gxt::t_onGx) s_glFromGx++;
    else if (std::this_thread::get_id() == s_gameThread) s_glFromGame++;
    else s_glFromOther++;
    s_fn = fn;
    return s_cmd;
}
void publish() {
    t_onGl = true;
    s_fn(s_cmd);
    t_onGl = false;
}
void waitFlag(const std::atomic<int>& done) { while (!done.load()) std::this_thread::yield(); }
void signalFlag(std::atomic<int>& done) { done.store(1); }
}  // namespace glt

// ---- the GX thread: one command at a time (each a sync here), run on a thread of its own
namespace gxt {
std::atomic<bool> g_running{false};
std::atomic<bool> g_fifoRec{false};
thread_local bool t_onGx = false;
#if defined(__SWITCH__) && defined(__aarch64__)
std::atomic<uintptr_t> g_gxTls{0};
#endif
alignas(16) static unsigned char s_cmd[4096];
static Thunk s_fn;
static std::mutex s_mu;
static std::condition_variable s_cv;
static bool s_pending, s_quit;
static int s_syncs;
void* reserve(Thunk fn, size_t bytes) {
    if (bytes > sizeof s_cmd) abort();
    std::unique_lock<std::mutex> l(s_mu);
    s_fn = fn;
    return s_cmd;
}
void publish() {
    std::lock_guard<std::mutex> l(s_mu);
    s_pending = true;
    s_cv.notify_all();
}
void publishNow() { publish(); }
void waitFlag(const std::atomic<int>& done) { while (!done.load()) std::this_thread::yield(); }
void signalFlag(std::atomic<int>& done) { done.store(1); }
void noteSync(const char* what) { if (!strcmp(what, "settings")) s_syncs++; }
void stray(const char*, void*) {}
static void gxMain() {
    t_onGx = true;
    std::unique_lock<std::mutex> l(s_mu);
    for (;;) {
        s_cv.wait(l, [] { return s_pending || s_quit; });
        if (s_pending) {
            s_pending = false;
            Thunk fn = s_fn;
            l.unlock();
            fn(s_cmd);
            l.lock();
        } else return;
    }
}
}  // namespace gxt
}  // namespace gx

// ---- the rows
static const PortSetting* rowById(const char* id) {
    int n = 0;
    const PortSetting* t = gx_port_settings(&n);
    for (int i = 0; i < n; i++)
        if (!strcmp(t[i].id, id)) return &t[i];
    return nullptr;
}
static int indexOf(const PortSetting* s, const char* name) {
    for (int i = 0; i < s->count(); i++)
        if (!strcmp(s->valueName(i), name)) return i;
    return -1;
}

int main() {
    s_gameThread = std::this_thread::get_id();
    std::thread gx(gx::gxt::gxMain);
    gx::gxt::g_running.store(true);

    const PortSetting* res = rowById("resolution");
    CHECK(res != nullptr);
    if (!res) return 1;

    // the menu's first open (build: the driver's limits through the GL queue), the GX thread running
    CHECK(res->available());
    const int n = res->count();
    CHECK(n == 7);   // Native 1.5x 2x 3x 4x 5x 6x
    CHECK(s_glFromGame == 0 && s_glFromOther == 0);
    CHECK(s_glFromGx >= 1);
    CHECK(gx::gxt::s_syncs >= 1);
    // the GX thread's answer reached the game's thread (Anisotropic lists up to the driver's 16x)
    const PortSetting* an = rowById("anisotropic");
    CHECK(an && indexOf(an, "16x") >= 0);

    // 1.5 in force: listed, named as ig_convert reads it, and the one get() gives
    const int i15 = indexOf(res, "1.5x");
    CHECK(i15 == 1);
    CHECK(res->get() == i15);
    CHECK(!strcmp(res->valueName(0), "Native"));

    // picking 2x from the menu: the resize on the GL thread, queued by the GX thread; 1.5x stays listed
    const int gxBefore = s_glFromGx;
    CHECK(res->set(indexOf(res, "2x")) == 1);
    CHECK(s_scale == 2.0f);
    CHECK(s_glFromGame == 0 && s_glFromOther == 0 && s_glFromGx > gxBefore);
    CHECK(res->count() == 7 && indexOf(res, "1.5x") == 1);
    CHECK(res->get() == indexOf(res, "2x"));
    // and back to 1.5x
    CHECK(res->set(1) == 1 && s_scale == 1.5f);

    // a scale outside the list (FSR's) is listed in its place, the one in force
    s_scale = 1.27f;
    CHECK(res->count() == 8);
    CHECK(res->get() == 1 && !strcmp(res->valueName(1), "1.27x"));

    // indexes outside the list: no name, refused, nothing changed
    CHECK(!strcmp(res->valueName(-1), "") && !strcmp(res->valueName(res->count()), ""));
    CHECK(res->set(-1) == 0 && res->set(res->count()) == 0 && s_scale == 1.27f);
    for (float sc : {0.5f, 1.0f, 1.49f, 1.51f, 2.6f, 7.0f, 9.0f}) {
        s_scale = sc;
        const int g = res->get();
        CHECK(g >= 0 && g < res->count());
    }

    // other rows that queue GL (post-processing, MSAA's resize) the same way
    s_scale = 1.5f;
    const PortSetting* sh = rowById("sharpen");
    CHECK(sh && sh->set(2) == 1 && fabsf(s_post.sharpen - 0.5f) < 1e-6f);
    const PortSetting* ms = rowById("msaa");
    CHECK(ms && ms->set(indexOf(ms, "2x")) == 1 && s_msaa == 2);
    CHECK(s_glFromGame == 0 && s_glFromOther == 0);

    // without the GX thread: run where called (the PC's way)
    gx::gxt::g_running.store(false);
    const int syncs = gx::gxt::s_syncs;
    CHECK(res->set(indexOf(res, "3x")) == 1 && s_scale == 3.0f);
    CHECK(gx::gxt::s_syncs == syncs && s_glFromGame >= 1);

    {
        std::lock_guard<std::mutex> l(gx::gxt::s_mu);
        gx::gxt::s_quit = true;
        gx::gxt::s_cv.notify_all();
    }
    gx.join();
    if (g_fails) { fprintf(stderr, "settings_test: %d failed\n", g_fails); return 1; }
    printf("settings_test: ok\n");
    return 0;
}
