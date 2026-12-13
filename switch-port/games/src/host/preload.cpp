/* Switch only. A screen for what the game does before its window opens: a large file of Pokemon (the 3DS models,
 * hundreds of MB from sd-extras.js --models) is read and its models made ready at the disc's opening, a minute of
 * black screen otherwise. Drawn as the shader screen is (ext/sms_gx gx_shader.cpp prepareScreen, its font from
 * gx_overlay.cpp), into the console's framebuffer, since there is no GL yet. colo_preload_done gives the window back
 * before the renderer takes it. Patch 85-host-switch-packs-loading-screen calls these. */
#ifdef __SWITCH__
#include <switch.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vector>

namespace gx {
void overlayFillRect(std::vector<uint8_t>& px, int w, int h, int x0, int y0, int x1, int y1, const uint8_t c[4]);
void overlayText(std::vector<uint8_t>& px, int w, int h, int x, int y, const char* text, const uint8_t c[4], int scale);
int overlayTextWidth(const char* text);
}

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
    const int w = 640, h = 360;
    std::vector<uint8_t> px(size_t(w) * h * 4, 0);
    for (size_t i = 3; i < px.size(); i += 4) px[i] = 255;
    static const uint8_t white[4] = {255, 255, 255, 255}, grey[4] = {150, 150, 150, 255}, bar[4] = {90, 160, 255, 255},
                         frame[4] = {70, 70, 70, 255}, black[4] = {0, 0, 0, 255};
    auto centred = [&](const char* t, int y, const uint8_t* c, int sc) {
        gx::overlayText(px, w, h, (w - gx::overlayTextWidth(t) * sc) / 2, y, t, c, sc);
    };
    centred(title, 120, white, 3);
    centred(note, 165, grey, 1);
    const int bx0 = 120, bx1 = w - 120, by0 = 200, by1 = 214;
    gx::overlayFillRect(px, w, h, bx0 - 2, by0 - 2, bx1 + 2, by1 + 2, frame);
    gx::overlayFillRect(px, w, h, bx0, by0, bx1, by1, black);
    const int fill = total ? int(bx0 + (bx1 - bx0) * double(done) / double(total)) : bx1;
    if (fill > bx0) gx::overlayFillRect(px, w, h, bx0, by0, fill, by1, bar);
    char n[64];
    if (total > (64ull << 20)) snprintf(n, sizeof n, "%llu / %llu MB", done >> 20, total >> 20);
    else snprintf(n, sizeof n, "%llu / %llu", done, total);
    centred(n, 228, grey, 2);
    u32 stride = 0;
    u32* out = (u32*)framebufferBegin(&fb, &stride);
    for (int y = 0; y < 720; y++) {   /* (twice the size, as the shader screen's is shown) */
        const u32* row = (const u32*)&px[size_t(y / 2) * w * 4];
        u32* o = out + size_t(y) * (stride / 4);
        for (int x = 0; x < 1280; x++) o[x] = row[x / 2];
    }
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
