/* The Pokédex's 3D models, made on the Switch from the player's disc (see dexhsd.c). */
#ifndef DEXHSD_H
#define DEXHSD_H
#include <stddef.h>
#include <stdint.h>

/* A Colosseum-layout .pkx (XD's made Colosseum's first: dexdisc.c) as dexmodel.c's payload (its format is in
 * dexmodel.c): the model, its opening motion's frames, its materials' shaders. malloc'd; NULL with why on failure. */
extern __thread int dexhsd_slot_clip[32], dexhsd_slot_count, dexhsd_force_clip;   /* Customize: the model made last's motion slots, and a clip to bake instead of its opening one (per thread: the start screen makes its models beside the pages, titlemodels.c) */
unsigned char* dexhsd_payload(const unsigned char* pkx, size_t n, size_t* size, char* why, size_t ws);
/* The scene's model set the reads above take (0, a Pokémon's only one; a map's scene has one per part: model/mapbg.c),
 * and how many the file read last has (per thread). */
extern __thread int dexhsd_scene_set, dexhsd_scene_sets;
#define DEXHSD_MAP (-2)   /* dexhsd_force_clip for a map's part: no motion (it rests, one frame), and texels several image headers share made once */
extern __thread int dexhsd_map_motion;   /* DEXHSD_MAP: the set's animation to play (-1: held still) */

/* While set, dexhsd_payload draws the model with its file's shiny filter (hsd-model.js readHeader, hsd-material.js: channels
 * swapped, a brightness), and dexhsd_shiny_plain says whether the model made last had none, so looks the same shiny. */
extern __thread int dexhsd_shiny, dexhsd_shiny_plain;

/* Customize (heroretarget.c): a pkx's battle motion slots' first clips (-1 for none) in out[16], and how many slots it has (-1: unreadable). */
int dexhsd_slots_of(const unsigned char* pkx, size_t n, int out[16]);
/* `src`'s clip number src_clip moved onto `hero`'s skeleton (frames x joints x 9 floats, malloc'd; NULL with why), and `hero`'s payload (as
 * dexhsd_payload) playing such values in place of its opening motion. */
float* dexhsd_retargeted_values(const unsigned char* hero, size_t hn, const unsigned char* src, size_t sn, int src_clip, int* frames, char* why, size_t ws);
unsigned char* dexhsd_payload_with_values(const unsigned char* hero, size_t hn, const float* values, int frames, size_t* size, char* why, size_t ws);
/* How many joints a pkx's model has (the Pokédex's walks are made for a count); 0 when it can't be read. */
int dexhsd_joint_count(const unsigned char* pkx, size_t n, int* joints);
/* The same, with the joint count the values were made for: another count is another skeleton (NULL with why). The Pokédex's walks. */
unsigned char* dexhsd_payload_with_values_nj(const unsigned char* hero, size_t hn, const float* values, int frames, int joints, size_t* size, char* why, size_t ws);

/* Each of a model's textures (hsd-model.js parseModel's order, with { animated: true }: the images its texture
 * animations swap in after its own): its pixels (RGBA, the caller frees) and the hash the game names it by (XXH64 of its
 * first level's data, texture-pack-lookup.js; 0 for one whose data is cut short). How many (at most max), or -1. */
typedef struct { int w, h; uint64_t hash; unsigned char* rgba; } DexTexture;
int dexhsd_textures(const unsigned char* pkx, size_t n, DexTexture* out, int max);
/* Customize (the motorcycle): while set, dexhsd_payload draws only the meshes whose textures are all in this mask. */
extern __thread uint64_t dexhsd_keep_textures;   /* (per thread, as the slots above) */

/* A GameCube texture to RGBA (gx-texture.js decode): NULL for a format it can't read or data too short. */
unsigned char* dexgx_decode(int format, int width, int height, const unsigned char* src, size_t n,
                            const unsigned char* palette, size_t npalette, int palette_format);
/* The game's standalone texture (GStexture, gx-texture.js decodeStandalone): RGBA, malloc'd, or NULL. */
unsigned char* dexgx_standalone(const unsigned char* file, size_t n, int* width, int* height);

#endif
