// The launcher's side of gldk (GL 3.3 on deko3d, games/src/ext/sms_gx/src/gldk): what gldk expects from the game's host code,
// for a launcher that has none of it, and the C functions lgfx.c's console platform calls.
//  - gx::logmsg: sms_gx's log, here the launcher's colo_log (one line each)
//  - colo_bn_*: COLO_BOTTLENECK's counters (games/src/host/bottleneck.h), off: gldk only checks colo_bn_on
//  - colo_crash_message: a GPU that failed (gldk's gpuDied); the game ends there, the launcher logs it and gldk stops drawing
// All of these are weak: a binary that also links the game's host code (horizon.c, the bottleneck counters) keeps that one.
#ifdef __SWITCH__
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <string>

#include "../../../../games/src/ext/sms_gx/src/gldk/gldk.h"

extern "C" void colo_log(const char* fmt, ...);

namespace gx {
__attribute__((weak)) void logmsg(const char* fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    colo_log("%s\n", line);
}
}  // namespace gx

extern "C" {
__attribute__((weak)) int colo_bn_on = 0;
__attribute__((weak)) uint64_t colo_bn_tick(void) { return 0; }
__attribute__((weak)) void colo_bn_add(int, uint64_t) {}
__attribute__((weak)) void colo_bn_since(int, uint64_t) {}
__attribute__((weak)) void colo_bn_thread(const char*) {}
__attribute__((weak)) void colo_bn_frame(void) {}
__attribute__((weak)) void colo_bn_decomp(int) {}
__attribute__((weak)) void colo_bn_presented(uint32_t) {}
__attribute__((weak)) void colo_bn_gpu(uint32_t, uint64_t, uint64_t, uint64_t) {}
__attribute__((weak)) void colo_crash_message(const char* what) { colo_log("gldk: %s\n", what ? what : "the GPU failed"); }

// lgfx.c (lgfx_CreateRenderer on the console)
int lgfx_gldk_init(int w, int h, int vsync, unsigned heapMiB, const char* cacheDir) {
    static std::string dir;  // gldk keeps the pointer
    dir = cacheDir ? cacheDir : "";
    if (!dir.empty()) mkdir(dir.c_str(), 0777);
    gldk::InitInfo info;
    info.vsync = vsync;
    info.width = uint32_t(w);
    info.height = uint32_t(h);
    info.heapMiB = heapMiB;
    info.cacheDir = dir.empty() ? nullptr : dir.c_str();
    if (gldk::init(info)) return 1;
    colo_log("lgfx: gldk did not start: %s\n", gldk::failure());
    return 0;
}
void* lgfx_gldk_get_proc(const char* name) { return gldk::getProc(name); }
void lgfx_gldk_present(void*) { gldk::present(); }
void lgfx_gldk_shutdown(void*) { gldk::shutdown(); }
// The GL ES extensions model/dexmodel.c asks for, by what gldk does: every depth buffer is Z24S8 (depth24, packed
// depth-stencil), anisotropy is a sampler parameter; it has no *EXT timer queries. Anything else: gldk's own list.
int lgfx_gldk_extension(void*, const char* name) {
    if (!name) return 0;
    if (!strcmp(name, "GL_OES_depth24") || !strcmp(name, "GL_OES_packed_depth_stencil") || !strcmp(name, "GL_EXT_texture_filter_anisotropic"))
        return 1;
    typedef const unsigned char* (*GetStringi)(unsigned, unsigned);
    typedef void (*GetIntegerv)(unsigned, int*);
    GetStringi gs = reinterpret_cast<GetStringi>(gldk::getProc("glGetStringi"));
    GetIntegerv gi = reinterpret_cast<GetIntegerv>(gldk::getProc("glGetIntegerv"));
    if (!gs || !gi) return 0;
    int n = 0;
    gi(0x821D /* GL_NUM_EXTENSIONS */, &n);
    for (int i = 0; i < n; i++) {
        const unsigned char* e = gs(0x1F03 /* GL_EXTENSIONS */, unsigned(i));
        if (e && !strcmp(reinterpret_cast<const char*>(e), name)) return 1;
    }
    return 0;
}
}
#endif
