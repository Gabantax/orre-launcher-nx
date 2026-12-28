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
/* while set, dexmodel_load makes no mesh buffers (on the console ~1 ms a mesh: a map's part took 300 ms in one frame);
 * dexmodel_upload then makes them, a frame's share at a time: at least one, more until budget_ms is spent. 1 when all
 * are made; until then the model is not drawn (dexmodel_ready 0). */
extern int dexmodel_defer_meshes;
extern int dexmodel_lerp;   /* 1 (default): motion between its frames, 60 fps; 0: its own fps (dexmodel.c lerp_on) */
int dexmodel_upload(DexModel* m, double budget_ms);
/* Draws it into `target` (an SDL_TEXTUREACCESS_TARGET texture, w by h pixels), turned by yaw and pitch (radians, as
 * model-viewer.js's view), at `zoom` times its framed distance, posed at `seconds` into its motion. 0 if it couldn't. */
int dexmodel_draw(SDL_Renderer* ren, DexModel* m, SDL_Texture* target, int w, int h, float yaw, float pitch, float zoom, double seconds);
/* one model of a scene: where it stands (a column-major model matrix: rotation, an even scale, a move) and its time */
typedef struct { DexModel* m; float place[16]; double seconds; } DexActor;
/* Several models into `target` under one camera and depth buffer (column-major GL view and projection). 0 if it couldn't. */
int dexmodel_draw_scene(SDL_Renderer* ren, SDL_Texture* target, int w, int h, const float view[16], const float proj[16], const DexActor* actor, int n);
/* The meshes of m not drawn yet, drawn once into target (seen by view and proj, none culled) until budget_ms is spent, at least
 * one: their first draw's work (gldk makes a texture's image at its first draw; the first vertices sent) a frame's share at a
 * time, before m is shown. Draw the real picture after it. 1 once all are drawn; dexmodel_cold: how many are not yet. */
int dexmodel_warm(SDL_Renderer* ren, SDL_Texture* target, int w, int h, const float view[16], const float proj[16], DexModel* m, double budget_ms);
int dexmodel_cold(const DexModel* m);
/* shadows in the next scene: actor[first..] each drop one onto the ground at floor[i - first], (dx, dz) away per unit of height */
void dexmodel_shadows(int first, const float* floor, float dx, float dz);
#define DEXMODEL_YAW (-0.45f)   /* the view a model first shows (model-viewer.js VIEW) */
#define DEXMODEL_PITCH 0.12f
/* Frames the model for dexmodel_draw by its own vertices (its pose now), instead of the radius its payload came with (a
 * part far out, an odd pose: Groudon ended up smaller than a Caterpie): at zoom 1, seen as it first is, its larger side
 * takes `share` of 0.78 of the view's height, and turned it still fits. Once a model, before it is drawn. */
void dexmodel_fit(DexModel* m, float aspect, float share);
int dexmodel_fit_step(DexModel* m, float aspect, float share, double budget_ms);   /* the same a frame's share at a time: 1 when framed */
/* dexmodel_fit's result made from a model's payload alone (no model, no GL: any thread), and given to the model made
 * from that payload: it is framed at once. why: the framing was 20-35 ms of the UI thread over 2-4 frames after each
 * Pokédex model came in (console 2026-12-23); the page's worker now does it with the read. 0 when the payload can't be
 * read (the model is then framed as before). */
typedef struct { float center[3], radius, back[16], aspect, share; int ok; } DexFit;
int dexmodel_fit_payload(const unsigned char* payload, size_t size, float aspect, float share, DexFit* out);
void dexmodel_fit_set(DexModel* m, const DexFit* f);
/* the box of the model's first pose (lo > hi when it has no vertices) */
void dexmodel_reach(const DexModel* m, float lo[3], float hi[3]);   /* bounds over the animation */
void dexmodel_hide(DexModel* m, int mesh);                          /* that mesh is not drawn */
void dexmodel_bounds(const DexModel* m, float lo[3], float hi[3]);
/* the height of its highest solid surface at (x, z) that lies at or below `below`, in its first pose (model/mapbg.c: where a
 * Pokémon's feet go on a map's ground). 0 when there is none. */
int dexmodel_ground(const DexModel* m, float x, float z, float below, float* y);
/* the frames of its motion (1: it stands still) */
int dexmodel_frames(const DexModel* m);
/* while set, dexmodel_load gives every power-of-two texture mipmaps, trilinear and 8x anisotropic filtering (model/mapbg.c:
 * a map's ground seen flat; the game's own mip flags are for its own camera) */
extern int dexmodel_sharp;
/* What drawing cost since the last call (then counted again from 0), every dexmodel_draw and dexmodel_draw_scene: the main
 * thread's ms in SDL's own queued drawing (flushed first), moving vertices (skin), the GL calls of the meshes (draw) and
 * of the shadows, over `renders` calls of `draws` draws and `verts` moved vertices; gpu_ms: the GPU's time for gpu_n of
 * them (a timer query, read a few frames later: GL_TIMESTAMP pairs on lgfx, EXT_disjoint_timer_query else; gpu_n 0 without). */
/* uploads / upload_bytes: the moved meshes' vertex buffers sent again and their bytes; fresh: of those (and the lgfx build's
 * ring buffers made) the ones that took a new GPU memory block (glBufferData); culled: meshes left out, wholly off the view */
/* gpu_part_ms: of gpu_ms (lgfx build): the clear, the depth pre-pass, the solid pass, the see-through pass, the shadows.
 * zdraws: the depth pre-pass's draws (COLO_DX_ZPREPASS) */
typedef struct { double flush_ms, skin_ms, draw_ms, shadow_ms, gpu_ms, gpu_part_ms[5]; int renders, draws, zdraws, gpu_n, uploads, fresh, culled; long long verts, upload_bytes; } DexStats;
void dexmodel_stats(DexStats* out);
/* what the last dexmodel_load took: its textures (uploaded, mipmapped), programs (compiled: those not shared), meshes */
typedef struct { double tex_ms, prog_ms, mesh_ms; int textures, programs, compiled; } DexLoadStats;
void dexmodel_load_stats(DexLoadStats* out);
/* 1 when every program of the model is done (compiled, or failed: those meshes are not drawn), 0 while one still compiles.
 * Only the lgfx build (deko3d on the console) compiles beside the drawing; until then dexmodel_draw gives 0 and a scene
 * leaves that model out. Asks without waiting. */
int dexmodel_ready(DexModel* m);
/* how many actors the last dexmodel_draw / dexmodel_draw_scene left out because their programs still compile (a picture
 * made once, as a still place, waits for 0) */
int dexmodel_waiting(void);
/* frees what dexmodel_draw keeps (its framebuffer), before the renderer goes */
void dexmodel_shutdown(void);
/* Frames a model on its head and shoulders (the Story editor's portraits); draw it with a zoom of 1.08 / 1.3. */
void dexmodel_portrait(DexModel* m);
/* A model framed on its head alone (the Game Corner's Miror B., ui/mirorface.h). meshes: the head's, a bit each; cut: of these
 * two meshes only the triangles above y; skip: indexes of one left out. Before its meshes are sent (dexmodel_defer_meshes);
 * place, view and proj are for dexmodel_draw_scene. 0 if it couldn't. */
typedef struct { unsigned meshes; struct { int mesh; float y; } cut[2]; int skip_mesh, skip_from, skip_to; float pitch, roll, face[3]; } DexHead;
int dexmodel_head(DexModel* m, const DexHead* h, float place[16], float view[16], float proj[16]);
/* the picture drawn last (dexmodel_draw or _draw_scene, w by h), read back: top row first, its colours times its alpha. Waits for the GPU. */
void dexmodel_read(int w, int h, unsigned char* rgba);
