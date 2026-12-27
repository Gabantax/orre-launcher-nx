// gldk: the OpenGL 3.3 subset sms_gx draws with, implemented on deko3d (the Nintendo Switch's own graphics API).
//
// sms_gx fetches every GL entry point through one get-proc function (gl_funcs.h, gl::load). With
// SMS_GX_BACKEND=deko3d the platform layer hands it gldk::getProc instead of Mesa's, so the renderer itself
// (the GX state, EFB copies, peeks, texture packs) is the same code on every backend, as with glvk (Vulkan)
// and glmtl (Metal). What this file set does differently from a GL driver:
//
//  - Commands go into one command buffer at a time (a segment), submitted at present and wherever the caller
//    needs a result (a synchronous read, a fence wait, a query result). Each submission has a serial; anything
//    a segment used is kept until its serial has passed (deferDelete).
//  - Shaders arrive as GLSL, are rewritten for uam (the GLSL compiler of deko3d, as a library) and compiled to
//    DKSH, kept in a cache file (see shader.cpp).
//  - deko3d switches all eight clip distances on and has no way to change it: every vertex stage writes all
//    of them (shader.cpp), or stale register contents clip triangles away.
//
// Everything here runs on the thread that makes the GL calls (the GL thread, gx_glthread.h); gldk keeps no
// locks, except around its own shader compile thread.
#ifndef SMS_GX_GLDK_H
#define SMS_GX_GLDK_H

#include <stdint.h>

namespace gldk {

struct InitInfo {
    int vsync = 1;               // 0 off, 1 on (swap interval), -1 adaptive (taken as on)
    const char* cacheDir = nullptr;  // where dk-shaders.bin lives (the game's cache folder); null: no cache
    uint32_t width = 1280, height = 720;  // the window's size at the start
    bool headless = false;       // no swapchain: framebuffer 0 is an image of the default size (tests, captures)
    // the image heap (textures, render targets). why 1024 for the games: the texture pack (SMS_TEXTURE_PACK_MB 640) + texture cache +
    // render targets; 384 filled up after 5 minutes (HW log 2026-12-17: black textures). The launcher needs far less.
    uint32_t heapMiB = 1024;
};

bool init(const InitInfo& info);
void shutdown();
bool active();

// The GL entry points (for gl::load).
void* getProc(const char* name);

// The window's drawable size, which framebuffer 0 follows (call before drawing a frame into it).
void setDefaultFramebufferSize(int w, int h);
// Shows framebuffer 0: submits the frame's commands and presents the image.
void present();
void setSwapInterval(int vsync);

// whether the GPU failed
bool gpuFailed();

const char* deviceName();
const char* failure();  // why init last returned false

// A program that does not compile gets this once, in the log; counters for SMS_GX_STATS.
struct Stats {
    uint32_t submits = 0, draws = 0, programs = 0, programsCached = 0, programsFailed = 0, frames = 0;
    double compileSeconds = 0, waitSeconds = 0;
};
const Stats& stats();

}  // namespace gldk

#endif
