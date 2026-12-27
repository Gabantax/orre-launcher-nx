/* A character model of the player's own (a .glb) made into the game's format, a sysdolphin .dat in a pkx: the PC launcher's
 * src/model-import.js in C (launcher/test/glbimport-test.sh compares the two byte for byte). The .glb is untrusted. */
#ifndef GLBIMPORT_H
#define GLBIMPORT_H
#include <stddef.h>
#include <stdint.h>

/* The Switch's limits (the PC's: 150000 triangles, 60 s clips, any file size) */
#define GLB_MAX_FILE (48u << 20)
#define GLB_MAX_TRIANGLES 150000
#define GLB_MAX_JOINTS 512
#define GLB_MAX_PKX (24u << 20)      /* host/player.c MODEL_LIMIT: the game reads no bigger model */

typedef struct { char name[64]; int frames; } GlbClip;
typedef struct {
    unsigned char* pkx; size_t size;
    int triangles, meshes, vertices, joints, nclips;
    double height;
    GlbClip* clips;
    char warnings[1024];               /* one a line */
} GlbModel;
/* still[j] non-zero: joint j's vertices go to the joint above (convert's `still`); NULL for none. steps/per_vertex: the weights
 * a vertex is cut to (10 and 3; the game's files 5 and 2). */
typedef struct { const uint8_t* still; int nstill, steps, per_vertex; } GlbOptions;

/* 1, or 0 with why (nothing to free then). opt may be NULL. */
int glb_convert(const unsigned char* glb, size_t n, const GlbOptions* opt, GlbModel* out, char* why, size_t ws);
void glb_model_free(GlbModel* m);

/* hero-field.js encodeTrack: one track's linear keys, malloc'd (NULL: out of memory). n >= 1. */
unsigned char* glb_encode_track(const float* values, int n, double tolerance, size_t* len);

#endif
