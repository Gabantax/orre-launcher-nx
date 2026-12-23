/* lgfx: the part of SDL2's 2D renderer the launcher draws with, on OpenGL 3.3 (core) through one get-proc function.
 *
 * Why: on the console the launcher is to draw with deko3d, as the games do (gldk, games/src/ext/sms_gx/src/gldk: GL 3.3 on
 * deko3d). SDL's renderer needs Mesa's GLES2 there. lgfx draws the same pictures with the GL that gldk offers, so the launcher's
 * code keeps calling SDL_RenderCopyF and friends: gfx/lgfx_remap.h (force-included) turns those names into the lgfx_ ones below.
 *
 * What it does as SDL2 does (SDL_render.c 2.x, its GL renderers):
 *  - a texture's memory row 0 is the top of what RenderCopy draws, for uploaded and GL-drawn (TARGET) textures alike: code
 *    that draws into a TARGET texture with GL (model/dexmodel.c) draws upside down, as it did under SDL's GLES2 renderer;
 *  - a new texture has SDL_BLENDMODE_NONE and the scale mode SDL_HINT_RENDER_SCALE_QUALITY names;
 *  - RenderCopy takes the texture's colour and alpha mod; RenderGeometry ignores them (per-vertex colour only);
 *  - a logical size scales and letterboxes, and clips to its viewport; the clip rect is in logical coordinates;
 *  - RenderClear fills the whole output, clip rect and viewport ignored;
 *  - RenderReadPixels with no rect reads the viewport, top row first.
 * Drawing is queued on the CPU and sent at RenderFlush, RenderPresent, ReadPixels, GL_BindTexture, or when a texture the queue
 * reads changes. All vertices of one flush go up as one buffer; after a flush every GL state lgfx needs is set again, so code
 * that draws with GL between two flushes (dexmodel) may leave any state behind.
 *
 * Not here (the launcher does not use them): SDL_SetRenderTarget, the integer-coordinate calls (SDL_RenderCopy, ...),
 * viewport and scale setters, YUV and locked textures. */
#ifndef LGFX_H
#define LGFX_H

#include <SDL.h>   /* the plain types: SDL_FRect, SDL_Vertex, SDL_Color, SDL_BlendMode, SDL_ScaleMode, ... */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LgfxRenderer LgfxRenderer;
typedef struct LgfxTexture LgfxTexture;

/* What lgfx draws on. lgfx_CreateRenderer fills it for the console (gldk) or an SDL GL window; tests give their own. */
typedef struct LgfxPlatform {
    void* (*getProc)(const char* name);          /* GL entry points */
    void (*present)(void* user);                 /* shows the frame (NULL: nothing) */
    void (*shutdown)(void* user);                /* at lgfx_DestroyRenderer, after lgfx's GL objects are gone (NULL: nothing) */
    int (*extension)(void* user, const char* name);  /* lgfx_GL_ExtensionSupported (NULL: no extensions) */
    void* user;
    int width, height;                           /* the output, in pixels */
    unsigned fbo;                                /* the GL framebuffer that is the window (0, or a test's own) */
} LgfxPlatform;

LgfxRenderer* lgfx_CreateRendererOn(const LgfxPlatform* platform);
/* the platform of this build: gldk on the console (gfx/gldk_glue.cpp; the window's size, SDL_RENDERER_PRESENTVSYNC or
 * SDL_HINT_RENDER_VSYNC for vsync), else a GL 3.3 core context on the window (made with SDL_WINDOW_OPENGL) */
LgfxRenderer* lgfx_CreateRenderer(SDL_Window* window, int index, Uint32 flags);
/* (console) before lgfx_CreateRenderer: gldk's shader cache folder (made if missing; NULL: no cache, every start compiles
 * the programs again) and the size of its image memory in MiB (0: 256) */
void lgfx_SetDeviceOptions(const char* cacheDir, unsigned heapMiB);
void lgfx_DestroyRenderer(LgfxRenderer* r);
int lgfx_GetRendererOutputSize(LgfxRenderer* r, int* w, int* h);
int lgfx_RenderSetLogicalSize(LgfxRenderer* r, int w, int h);
int lgfx_RenderSetClipRect(LgfxRenderer* r, const SDL_Rect* rect);
int lgfx_SetRenderDrawColor(LgfxRenderer* r, Uint8 red, Uint8 green, Uint8 blue, Uint8 alpha);
int lgfx_SetRenderDrawBlendMode(LgfxRenderer* r, SDL_BlendMode mode);
int lgfx_RenderClear(LgfxRenderer* r);
int lgfx_RenderFillRectF(LgfxRenderer* r, const SDL_FRect* rect);
int lgfx_RenderFillRectsF(LgfxRenderer* r, const SDL_FRect* rects, int count);
int lgfx_RenderDrawLinesF(LgfxRenderer* r, const SDL_FPoint* points, int count);
int lgfx_RenderCopyF(LgfxRenderer* r, LgfxTexture* t, const SDL_Rect* src, const SDL_FRect* dst);
int lgfx_RenderCopyExF(LgfxRenderer* r, LgfxTexture* t, const SDL_Rect* src, const SDL_FRect* dst, double angle,
                       const SDL_FPoint* center, SDL_RendererFlip flip);
int lgfx_RenderGeometry(LgfxRenderer* r, LgfxTexture* t, const SDL_Vertex* vertices, int nvertices, const int* indices, int nindices);
int lgfx_RenderFlush(LgfxRenderer* r);
void lgfx_RenderPresent(LgfxRenderer* r);
int lgfx_RenderReadPixels(LgfxRenderer* r, const SDL_Rect* rect, Uint32 format, void* pixels, int pitch);

/* formats: SDL_PIXELFORMAT_ABGR8888 (= RGBA32 here), ARGB8888, XRGB8888 / XBGR8888 (alpha 255) */
LgfxTexture* lgfx_CreateTexture(LgfxRenderer* r, Uint32 format, int access, int w, int h);
void lgfx_DestroyTexture(LgfxTexture* t);
int lgfx_UpdateTexture(LgfxTexture* t, const SDL_Rect* rect, const void* pixels, int pitch);
int lgfx_QueryTexture(LgfxTexture* t, Uint32* format, int* access, int* w, int* h);
int lgfx_SetTextureAlphaMod(LgfxTexture* t, Uint8 alpha);
int lgfx_SetTextureColorMod(LgfxTexture* t, Uint8 r, Uint8 g, Uint8 b);
int lgfx_SetTextureBlendMode(LgfxTexture* t, SDL_BlendMode mode);
int lgfx_SetTextureScaleMode(LgfxTexture* t, SDL_ScaleMode mode);

/* GL access as SDL_GL_*: BindTexture binds the texture's GL name on the active unit (texture coordinates run 0-1: *tw = *th = 1) */
int lgfx_GL_BindTexture(LgfxTexture* t, float* tw, float* th);
int lgfx_GL_UnbindTexture(LgfxTexture* t);
void* lgfx_GL_GetProcAddress(const char* name);   /* the current renderer's GL (NULL before one exists) */
SDL_bool lgfx_GL_ExtensionSupported(const char* name);
unsigned lgfx_GL_TextureName(LgfxTexture* t);     /* its GL name, without binding it */
/* 1 while a queued draw reads t: GL drawing into t must flush first (lgfx_RenderFlush); drawing into a texture nothing
 * queued reads needs no flush (model/dexmodel.c render) */
int lgfx_TextureQueued(const LgfxTexture* t);

/* What the last frames cost (for a log line): flushes, draw calls, vertices, since the last call */
typedef struct LgfxStats { unsigned flushes, draws, vertices, frames; } LgfxStats;
LgfxStats lgfx_TakeStats(LgfxRenderer* r);

#ifdef __cplusplus
}
#endif
#endif
