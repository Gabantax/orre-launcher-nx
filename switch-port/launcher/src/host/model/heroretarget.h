/* Customize: Wes's motions on another hero's skeleton (the PC launcher's src/hero-retarget.js matchJoints and retarget,
 * with hero-snag.js's posed, valuesFor, withLimbsSet and withTargets that hero-look.js fromWes puts around them). */
#ifndef HERORETARGET_H
#define HERORETARGET_H
#include <stddef.h>
#include "dexdisc.h"

/* ---- the model as the retargeting sees it (dexhsd.c fills it from its own Model) */
#define HR_REFS 16
typedef struct {
    int parent, classical;          /* classical: the joint's CLASSICAL_SCALE flag */
    float v[9];                     /* scale xyz, rotation xyz, translation xyz */
    int has_ib; double ib[16];      /* the inverse bind matrix, column-major */
    int limb, nrefs;                /* limb: 1 JOINT1, 2 JOINT2, 3 EFFECTOR */
    unsigned ref_type[HR_REFS]; int ref_joint[HR_REFS];   /* type 1 its place, 3 the way a limb bends */
    int has_hint, flip; float hlen, hturn;
} HrJoint;
typedef struct { int joint, inverse; double weight; } HrPart;
typedef struct { int nparts; const HrPart* parts; } HrDraw;
typedef struct { int n; const float* pos; const unsigned short* draw; } HrShape;
typedef struct { int nj; HrJoint* joints; int ndraw; HrDraw* draws; int nshape; HrShape* shapes; const double* rest_d; /* nj x 9 doubles in place of the joints' floats (a ride's rider), or NULL */ } HrModel;

/* hero-look.js fromWes: `clip` (frames x source joints x 9 values, a clip of `src`) on `hero`'s skeleton, with the hero's own
 * limb targets put where the moved limbs end. frames x hero joints x 9 floats, malloc'd; NULL with why (a model that
 * doesn't stand on two feet) on failure. */
float* hr_retarget_clip(const HrModel* src, const float* clip, int frames, const HrModel* hero, char* why, size_t ws);

/* ---- on the disc (xd: the disc is XD's; hero: an index of colo_hero_colors) */
/* How each battle motion slot of a hero is played: 1 its own clip on its battle model, 2 Wes's moved over, 0 none. */
void heroretarget_slots(DexDisc* d, int xd, int hero, int out[16]);
/* A hero's model (dexmodel.c's payload, malloc'd) playing a motion of Wes's moved over, or its own battle clip: slot 0 up a battle
 * slot, -2 walking, -3 running (the field hero's clip on the hero's battle model: for a hero with no standing model). NULL with why. */
unsigned char* heroretarget_model(DexDisc* d, int xd, int hero, int slot, size_t* size, char* why, size_t ws);

/* The values (frames x the hero's joints x 9 floats, malloc'd) of a motion of Wes's moved over, as heroretarget_model plays them; NULL with why
 * (also when the hero plays its own clip). For the tests. */
float* heroretarget_values(DexDisc* d, int xd, int hero, int slot, int* frames, char* why, size_t ws);

#endif
