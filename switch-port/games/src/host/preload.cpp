/* Switch only. A screen for what the game does before its window opens: a large file of Pokemon (the 3DS models,
 * hundreds of MB from sd-extras.js --models) is read and its models made ready at the disc's opening, a minute of
 * black screen otherwise. Drawn as the shader screen is (the Orre Launcher's look, host/orrepanel.c orre_loading),
 * into the console's framebuffer, since there is no GL yet. colo_preload_done gives the window back
 * before the renderer takes it. Patch 85-host-switch-packs-loading-screen calls these. */
#ifdef __SWITCH__
#include <switch.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vector>

#include "orrepanel.h"

static Framebuffer fb;
static int fb_open;
static u64 shown_at;
static int boosted;
extern "C" void port_boost(int on);   /* (horizon.c: the shader screen's clocks, COLO_CLOCK_LOAD, boost by default) */

extern "C" void colo_preload_progress(const char* title, const char* note, unsigned long long done, unsigned long long total)
{
    /* reading and unpacking the models is CPU and memory work: the shader screen's clocks for it too (the screen or not) */
    if (!boosted) { boosted = 1; port_boost(1); }
    /* (a tenth of a second between pictures, and always the last) */
    static int off = -1;   /* COLO_PRELOAD_SCREEN=0: no screen (test aid: is a hang the screen's?) */
    if (off < 0) { const char* e = getenv("COLO_PRELOAD_SCREEN"); off = e && !strcmp(e, "0"); }
    if (off) return;
    const u64 now = armGetSystemTick();
    if (fb_open && done < total && armTicksToNs(now - shown_at) < 100000000ull) return;
    shown_at = now;
    if (!fb_open) {
        if (R_FAILED(framebufferCreate(&fb, nwindowGetDefault(), 1280, 720, PIXEL_FORMAT_RGBA_8888, 2))) return;
        framebufferMakeLinear(&fb);
        fb_open = 1;
    }
    /* the Orre Launcher's look, as the shader screen (games/src/host/orrepanel.c orre_loading), at the framebuffer's size */
    static OrreCanvas c = {nullptr, 0, 0};
    char n[64];
    if (total > (64ull << 20)) snprintf(n, sizeof n, "%llu / %llu MB", done >> 20, total >> 20);
    else snprintf(n, sizeof n, "%llu / %llu", done, total);
    orre_loading(&c, 1280, 720, title, note, n, total ? double(done) / double(total) : 1.0);
    if (!c.px) return;
    u32 stride = 0;
    u32* out = (u32*)framebufferBegin(&fb, &stride);
    for (int y = 0; y < 720; y++) memcpy(out + size_t(y) * (stride / 4), c.px + size_t(y) * 1280 * 4, 1280 * 4);
    framebufferEnd(&fb);
}

extern "C" void colo_preload_done(void)
{
    if (boosted) { boosted = 0; port_boost(0); }
    if (!fb_open) return;
    framebufferClose(&fb);
    fb_open = 0;
}
#endif
