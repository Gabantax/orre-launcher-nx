/* The Pokédex's 3D models, made on the Switch from the player's disc (see dexhsd.c). */
#ifndef DEXHSD_H
#define DEXHSD_H
#include <stddef.h>
#include <stdint.h>

/* A Colosseum-layout .pkx (XD's made Colosseum's first: dexdisc.c) as dexmodel.c's payload (its format is in
 * dexmodel.c): the model, its opening motion's frames, its materials' shaders. malloc'd; NULL with why on failure. */
extern int dexhsd_slot_clip[32], dexhsd_slot_count, dexhsd_force_clip;   /* Customize: the model made last's motion slots, and a clip to bake instead of its opening one */
unsigned char* dexhsd_payload(const unsigned char* pkx, size_t n, size_t* size, char* why, size_t ws);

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
 * animations swap in after its own) by the hash the game names it by (XXH64 of its first level's data,
 * texture-pack-lookup.js); 0 for one whose data is cut short. How many (at most max), or -1. */
int dexhsd_texture_hashes(const unsigned char* pkx, size_t n, uint64_t* out, int max);

/* A GameCube texture to RGBA (gx-texture.js decode): NULL for a format it can't read or data too short. */
unsigned char* dexgx_decode(int format, int width, int height, const unsigned char* src, size_t n,
                            const unsigned char* palette, size_t npalette, int palette_format);
/* The game's standalone texture (GStexture, gx-texture.js decodeStandalone): RGBA, malloc'd, or NULL. */
unsigned char* dexgx_standalone(const unsigned char* file, size_t n, int* width, int* height);

#endif
