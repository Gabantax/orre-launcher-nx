// Shader packs the player puts on the SD card (docs/shader-packs.md). gx_shaderpack.cpp draws them; the in-game Settings
// page is host/shaderpage.c. Switch only.
#ifndef SMS_GX_SHADERPACK_H
#define SMS_GX_SHADERPACK_H

#ifdef __cplusplus
namespace gx {
struct PostSettings;
// Around the present pass, on the GL thread: takes over what the menu changed, and measures.
void shaderpackBegin();
void shaderpackEnd();
// The present pass with the pack in it; false: no pack is in force, the caller draws as always. vs/fs: the present
// pass's own shaders (kPostVs, kScaleFs); cc: its colour correction uniform; tex: the game's picture, w x h.
bool shaderpackDraw(const char* vs, const char* fs, unsigned tex, int w, int h, int ox, int oy, int vw, int vh,
                    unsigned vao, unsigned target, const PostSettings& post, const float cc[16]);
// The pack's world step: the 3D picture, before the game draws its menus over it. The GX thread asks whether one is wanted
// (one load), finds the place in the frame (gx_render.cpp) and hands this to the GL thread.
struct WorldJob {
    unsigned color, depth, read, target, vao;  // the EFB's textures, a framebuffer with both, where to draw (0: color)
    int w, h;                                  // their size
    float efbW, efbH;                          // the EFB in the game's pixels
    float proj[6], vp[6], up[3];               // gx_shaderpack_format.h lensOf; up: seen from the camera
};
bool shaderpackWantsWorld();
void shaderpackWorld(const WorldJob& j);
}  // namespace gx
extern "C" {
#endif

// The menu's side (any thread)
enum { SHADERPACK_OFF, SHADERPACK_LOADING, SHADERPACK_ON, SHADERPACK_AWAY, SHADERPACK_FAILED, SHADERPACK_STOPPED };
typedef struct {
    int state;           // SHADERPACK_*
    float ms;            // what the pack costs the GPU a frame; 0: not measured yet
    char error[256];     // SHADERPACK_FAILED: why; SHADERPACK_STOPPED (the game stopped while it was tried): the pack
} ShaderPackStatus;
void shaderpack_status(ShaderPackStatus* out);
int shaderpack_count(void);                 // the packs on the SD card, and "Off" as 0
const char* shaderpack_name(int i);
const char* shaderpack_author(int i);
const char* shaderpack_about(int i);
int shaderpack_chosen(void);
void shaderpack_choose(int i);
int shaderpack_last(void);                  // the pack chosen last, also while it is off (none yet: the first); 0: no packs
int shaderpack_strength(void);              // percent
void shaderpack_set_strength(int percent);
int shaderpack_guard(void);                 // 1: the frame rate comes first
void shaderpack_set_guard(int on);
int shaderpack_has_world(void);             // whether the chosen pack has a world step (reflections, shadows)
int shaderpack_world(void);                 // 1: it is drawn
void shaderpack_set_world(int on);
int shaderpack_options(void);               // of the chosen pack
const char* shaderpack_option_label(int o);
int shaderpack_option_count(int o);         // its values
int shaderpack_option_get(int o);
void shaderpack_option_set(int o, int value);
void shaderpack_option_name(int o, int value, char* out, int size);
void shaderpack_reload(void);               // the folder and the shaders again
void shaderpack_save(void);                 // writes the choices when they changed

// From the host (host/shaderpage.c): the packs' folder, this game's file of choices, and 0 Colosseum, 1 XD
void colo_shaderpack_paths(const char** packs, const char** choices, int* game);

#ifdef __cplusplus
}
#endif
#endif
