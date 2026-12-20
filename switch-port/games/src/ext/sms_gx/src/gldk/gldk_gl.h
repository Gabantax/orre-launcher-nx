// gldk: what the GL entry points share (gldk_objects.cpp, gldk_draw.cpp).
#ifndef SMS_GX_GLDK_GL_H
#define SMS_GX_GLDK_GL_H

#include "gldk_impl.h"

namespace gldk {

// each message once
void note(const std::string& what);

Buffer* boundBuffer(GLenum target);
bool bufferBusy(const Buffer* b);

// textures
DkImageFormat dkFormat(GLenum ifmt, bool& compressed, bool& depth, uint32_t& bpp);
bool makeTexture(Texture& t, GLuint name);  // the image of a texture that has its levels defined; false: none
Texture* colorOf(GLuint fbo);
Texture* depthOf(GLuint fbo);
void imageBarrier();                         // before something reads what a copy or draw wrote
extern bool g_imagesDirty, g_zcullDirty;
bool leanBarriers();                         // (99zo) SMS_GX_DK_LEAN_BARRIERS, default on: no L2 flush between GPU units
extern DkGpuAddr g_lastColor, g_lastDepth;   // (99zo) the images the last barrier'd bind of render targets had
bool compressTargets();
bool leanClears();                           // (99zs) SMS_GX_DK_LEAN_CLEARS, default on: no full barrier after a clear                      // (99zp) SMS_GX_DK_COMPRESS=1: render targets with the GPU's compression

// draws (gldk_draw.cpp)
bool bindTargets();
void setViewScissor();
bool drawPrepare();
void doClear(GLbitfield mask);
void doBlit(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter);
void doReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void* pixels);
void drawArrays(GLenum mode, GLint first, GLsizei count);
void drawElements(GLenum mode, GLsizei count, GLenum type, uint64_t off, int32_t base);

// the entry points of gldk_objects.cpp that gldk_draw.cpp's table lists
struct ProcEntry {
    const char* name;
    void* fn;
};
extern const ProcEntry kObjectProcs[];
extern const size_t kObjectProcCount;

}  // namespace gldk

#endif
