/* The pose of a model's baked motion at a time: which frames and how far between them (model/dexmodel.c render).
 *
 * why: a model's motion is baked at its fps (dexhsd.c: 30) and was drawn at the frame below the time, no step between, so
 * the title's and the Pokédex's Pokémon moved at 30 fps on a 60 fps screen (user, 2026-12-23). With lerp the time is
 * taken on a grid of half frames (60 Hz for a 30 fps motion): frame f0, and halfway to the next (t 0.5) on an odd step.
 * Past the last frame the next is frame 0 when the motion loops (dexmodel's are drawn looping, fmod), else the last
 * (held). Without lerp: the frame below, as before. The key names the pose: a mesh moved for one key is not moved again
 * for it (Mesh moved_at). Plain C, no GL: test/dexpose-test.sh. */
#ifndef DEXPOSE_H
#define DEXPOSE_H
#include <math.h>

typedef struct { int f0, f1; float t; int key; } DexPose;

static inline DexPose dexpose_at(double seconds, float fps, int frames, int loop, int lerp)
{
    DexPose p = {0, 0, 0, 0};
    if (frames <= 1 || !(fps > 0) || !(seconds == seconds)) return p;
    double half = floor(seconds * fps * 2);   /* (half frames since the motion's start) */
    if (loop) { half = fmod(half, 2.0 * frames); if (half < 0) half += 2.0 * frames; }
    else if (half > 2.0 * (frames - 1)) half = 2.0 * (frames - 1);   /* (held on its last frame) */
    else if (half < 0) half = 0;
    int q = (int)half;
    if (!lerp) q &= ~1;   /* (whole frames only: the frame below, as before) */
    p.f0 = q / 2;
    p.t = (q & 1) ? 0.5f : 0.0f;
    p.f1 = p.t > 0 ? (p.f0 + 1 < frames ? p.f0 + 1 : loop ? 0 : p.f0) : p.f0;
    p.key = q;
    return p;
}
/* the draw matrices of pose p (12 floats each, draws of them) into out; or NULL when frame f0's own serve (t 0) */
static inline const float* dexpose_mats(const float* mats, int draws, DexPose p, float* out)
{
    const float* a = mats + (size_t)p.f0 * (size_t)draws * 12;
    if (p.t <= 0 || p.f1 == p.f0) return a;
    const float* b = mats + (size_t)p.f1 * (size_t)draws * 12;
    const float u = 1 - p.t, t = p.t;
    for (size_t i = 0, n = (size_t)draws * 12; i < n; i++) out[i] = a[i] * u + b[i] * t;
    return out;
}
#endif
