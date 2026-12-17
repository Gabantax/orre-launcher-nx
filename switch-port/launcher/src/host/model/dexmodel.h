/* The Pokédex's 3D models on the Switch (dexmodel.c): dexhsd.c's, made from the disc, drawn with OpenGL ES 2 into an
 * SDL texture the launcher shows, as the PC launcher's model-viewer.js draws them on its turntable. */
#pragma once
#include <SDL.h>
#include <stddef.h>

typedef struct DexModel DexModel;

/* a model from dexdisc_model's payload (which it keeps, and frees), its textures and shaders made: NULL and why when
 * it can't be (the payload freed too) */
DexModel* dexmodel_load(SDL_Renderer* ren, unsigned char* payload, size_t size, char* why, size_t why_size);
void dexmodel_free(DexModel* m);
/* Draws it into `target` (an SDL_TEXTUREACCESS_TARGET texture, w by h pixels), turned by yaw and pitch (radians, as
 * model-viewer.js's view), at `zoom` times its framed distance, posed at `seconds` into its motion. 0 if it couldn't. */
int dexmodel_draw(SDL_Renderer* ren, DexModel* m, SDL_Texture* target, int w, int h, float yaw, float pitch, float zoom, double seconds);
/* frees what dexmodel_draw keeps (its framebuffer), before the renderer goes */
void dexmodel_shutdown(void);
/* Frames a model on its head and shoulders (the Story editor's portraits); draw it with a zoom of 1.08 / 1.3. */
void dexmodel_portrait(DexModel* m);
