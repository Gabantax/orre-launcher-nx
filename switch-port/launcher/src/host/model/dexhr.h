/* A pkx's model as the retargeting sees it (heroretarget.h HrModel) with its clips baked whole, and heroretarget.c's steps one
 * at a time: what herofiles.c needs to put Wes's moves on an imported character (the PC's src/imported-hero.js movedClips). */
#ifndef DEXHR_H
#define DEXHR_H
#include "heroretarget.h"

/* V8's Math.hypot of three, which hero-field.js, hero-snag.js and hero-vehicle.js measure with */
static inline double js_hypot3(double a, double b, double c)
{
    const double v[3] = {__builtin_fabs(a), __builtin_fabs(b), __builtin_fabs(c)};
    double max = v[0] > v[1] ? v[0] : v[1], sum = 0, comp = 0;
    if (v[2] > max) max = v[2];
    if (max == 0) return 0;
    for (int i = 0; i < 3; i++) {
        const double x = v[i] / max, summand = x * x - comp, preliminary = sum + summand;
        comp = (preliminary - sum) - summand;
        sum = preliminary;
    }
    return __builtin_sqrt(sum) * max;
}

typedef struct DexHr DexHr;
DexHr* dexhsd_hr_open(const unsigned char* pkx, size_t n, char* why, size_t ws);   /* keeps its own copy of pkx */
void dexhsd_hr_close(DexHr* h);
const HrModel* dexhsd_hr_model(const DexHr* h);
int dexhsd_hr_clips(const DexHr* h);
/* hsd-model.js parseClip: frames x joints x 9 floats, all of its frames (malloc'd); NULL: no such clip, or out of memory */
float* dexhsd_hr_clip(DexHr* h, int index, int* frames);

/* heroretarget.c */
int hr_as_drawn(const HrModel* m, HrModel* out);                    /* shares all but out->joints (free it) with m */
int hr_limbs_set(const HrModel* m, float* values, int frames, int pins);   /* hero-snag.js withLimbsSet, in place */
typedef struct HrPair HrPair;
/* hero-retarget.js matchJoints of two models as drawn */
HrPair* hr_match(const HrModel* source, const HrModel* target, char* why, size_t ws);
void hr_match_free(HrPair* p);
int hr_match_map(const HrPair* p, int t);                           /* the source joint of target joint t, -1 */
const double* hr_match_source_at(const HrPair* p, int s);           /* joint places, the models made the same size */
const double* hr_match_target_at(const HrPair* p, int t);
double hr_match_target_height(const HrPair* p);                     /* max - min of the target's joint heights */
float* hr_match_retarget(const HrPair* p, const float* clip, int frames);   /* hero-retarget.js retarget: frames x target joints x 9 */
int hr_stands(const HrModel* m, char* why, size_t ws);              /* hero-retarget.js limbs: legs, arms and spine found */
int hr_hips(const HrModel* m);                                      /* limbs().hips, -1 when it does not stand */

/* hero-retarget.js limbs: each list a joint chain from the body outwards; height: the skeleton's (its vertices') */
typedef struct { int n, v[512]; } HrList;
typedef struct { int hips, chest; HrList root, legs[2], arms[2], spine; } HrLimbs;
int hr_skeleton(const HrModel* m, HrLimbs* out, double* height, char* why, size_t ws);
void hr_match_set_map(HrPair* p, int t, int s);
void hr_match_set_scale(HrPair* p, double scale);
int hr_posed(const HrModel* m, const float* values, double* out);             /* one frame: nj x 16, the limbs bent as the game bends them */
int hr_targets(const HrModel* m, float* values, int frames, const int* map);  /* hero-snag.js withTargets, in place */
#endif
