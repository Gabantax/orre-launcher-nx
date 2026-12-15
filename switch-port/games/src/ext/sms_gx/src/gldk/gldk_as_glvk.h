// gldk (GL on deko3d) with the interface gx_platform.cpp already has for glvk (Vulkan): the platform layer's Vulkan
// branches then start gldk, so the one patch (port-patches/100-sms-gx-deko3d-backend.patch) is small. SMS_GX_BACKEND=deko3d.
#ifndef SMS_GX_GLDK_AS_GLVK_H
#define SMS_GX_GLDK_AS_GLVK_H

#include <switch.h>
#include <sys/stat.h>

#include <string>

#include "../gx_internal.h"  // gx::userCacheDir
#include "gldk.h"

namespace glvk {

struct InitInfo {
    void* sdlWindow = nullptr;
    int vsync = 0;
};

inline bool init(const InitInfo& i) {
    gldk::InitInfo d;
    d.vsync = i.vsync;
    u32 w = 1280, h = 720;
    nwindowGetDimensions(nwindowGetDefault(), &w, &h);  // handheld 1280x720, docked 1920x1080
    d.width = w;
    d.height = h;
    static std::string dir = gx::userCacheDir();
    if (!dir.empty()) mkdir(dir.c_str(), 0777);
    d.cacheDir = dir.empty() ? nullptr : dir.c_str();
    return gldk::init(d);
}
inline void shutdown() { gldk::shutdown(); }
inline bool active() { return gldk::active(); }
inline void* getProc(const char* name) { return gldk::getProc(name); }
inline const char* failure() { return gldk::failure(); }
inline const char* libraryPath() { return nullptr; }  // no Vulkan loader to open
inline void setDefaultFramebufferSize(int w, int h) { gldk::setDefaultFramebufferSize(w, h); }
inline void present() { gldk::present(); }
inline void setSwapInterval(int mode) { gldk::setSwapInterval(mode); }
inline void savePipelineCacheSoon() {}  // gldk writes its shader cache as programs are made

}  // namespace glvk

#endif
