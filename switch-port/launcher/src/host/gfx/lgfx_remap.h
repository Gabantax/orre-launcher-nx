/* Force-included (-include gfx/lgfx_remap.h) into every launcher source of a build that draws with lgfx: the SDL 2D renderer
 * names the launcher calls become lgfx's (gfx/lgfx.h), so the call sites stay as they are. Only names: no SDL_* symbol is
 * defined anywhere, and SDL itself (audio, input, threads, hints) is untouched. A renderer call the launcher starts to use
 * that is missing here links against SDL's real renderer: launcher/test/lgfx-test.sh's remap check lists those. */
#ifndef LGFX_REMAP_H
#define LGFX_REMAP_H

#include <SDL.h>
#include "lgfx.h"

#define SDL_Renderer LgfxRenderer
#define SDL_Texture LgfxTexture

#define SDL_CreateRenderer lgfx_CreateRenderer
#define SDL_DestroyRenderer lgfx_DestroyRenderer
#define SDL_GetRendererOutputSize lgfx_GetRendererOutputSize
#define SDL_RenderSetLogicalSize lgfx_RenderSetLogicalSize
#define SDL_RenderSetClipRect lgfx_RenderSetClipRect
#define SDL_SetRenderDrawColor lgfx_SetRenderDrawColor
#define SDL_SetRenderDrawBlendMode lgfx_SetRenderDrawBlendMode
#define SDL_RenderClear lgfx_RenderClear
#define SDL_RenderFillRectF lgfx_RenderFillRectF
#define SDL_RenderFillRectsF lgfx_RenderFillRectsF
#define SDL_RenderDrawLinesF lgfx_RenderDrawLinesF
#define SDL_RenderCopyF lgfx_RenderCopyF
#define SDL_RenderCopyExF lgfx_RenderCopyExF
#define SDL_RenderGeometry lgfx_RenderGeometry
#define SDL_RenderFlush lgfx_RenderFlush
#define SDL_RenderPresent lgfx_RenderPresent
#define SDL_RenderReadPixels lgfx_RenderReadPixels

#define SDL_CreateTexture lgfx_CreateTexture
#define SDL_DestroyTexture lgfx_DestroyTexture
#define SDL_UpdateTexture lgfx_UpdateTexture
#define SDL_QueryTexture lgfx_QueryTexture
#define SDL_SetTextureAlphaMod lgfx_SetTextureAlphaMod
#define SDL_SetTextureColorMod lgfx_SetTextureColorMod
#define SDL_SetTextureBlendMode lgfx_SetTextureBlendMode
#define SDL_SetTextureScaleMode lgfx_SetTextureScaleMode

#define SDL_GL_BindTexture lgfx_GL_BindTexture
#define SDL_GL_UnbindTexture lgfx_GL_UnbindTexture
#define SDL_GL_GetProcAddress lgfx_GL_GetProcAddress
#define SDL_GL_ExtensionSupported lgfx_GL_ExtensionSupported

#endif
