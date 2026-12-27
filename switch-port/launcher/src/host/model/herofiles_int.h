/* herofiles.c, herofiles_xd.c, herorides.c: what they share (hero-field.js's .dat writing and clips) */
#ifndef HEROFILES_INT_H
#define HEROFILES_INT_H
#include "herofiles.h"
#include "dexhr.h"
#include "disc.h"
#include <stdint.h>

#define PI 3.141592653589793
#define PKX_HEADER 0x40
#define SLOT 0xd0
#define SLOT_JOINTS 0x4c

#define rd hf_rd
#define wr hf_wr
#define rdf hf_rdf
#define wrf hf_wrf
#define align32 hf_align32
#define dat_free hf_dat_free
#define dat_mark hf_dat_mark
#define dat_read hf_dat_read
#define dat_u32 hf_dat_u32
#define dat_pointer hf_dat_pointer
#define by_u32 hf_by_u32
#define dat_write hf_dat_write
#define add_alloc hf_add_alloc
#define add_u32 hf_add_u32
#define add_pointer hf_add_pointer
#define scene_set hf_scene_set
#define joint_count hf_joint_count
#define objects_of hf_objects_of
#define object_of hf_object_of
#define object_end hf_object_end
#define reach hf_reach
#define compact_dat hf_compact_dat
#define add_clip hf_add_clip
#define field_dat hf_field_dat
#define clip_slots hf_clip_slots
#define joint_local hf_joint_local
#define worlds hf_worlds
#define turn_of hf_turn_of
#define js_round hf_js_round
#define steady_turns hf_steady_turns
#define rest_values hf_rest_values
#define held_at_rest hf_held_at_rest
#define own_clips hf_own_clips
#define model_for hf_model_for
#define build_battle hf_build_battle
#define as_pkx hf_as_pkx
#define dat_of hf_dat_of
#define disc_entry hf_disc_entry
#define moved_clips hf_moved_clips
#define moved_free hf_moved_free
#define pair_open hf_pair_open
#define pair_close hf_pair_close
#define build_field hf_build_field
#define joint_offsets hf_joint_offsets
#define rig_apply hf_rig_apply

typedef struct {
    uint8_t header[0x20];
    uint8_t* data; size_t n;
    uint32_t* pointers; size_t np;
    uint8_t* has;                     /* a byte a data offset: a pointer is there */
    uint8_t* tables; size_t nt;
} Dat;
typedef struct { size_t base; uint8_t* d; size_t n, cap; uint32_t* pointers; size_t np, cp; int bad; } Added;
typedef struct { uint32_t* starts; int n; } Objects;
/* a clip to write: frames x joints x 9 floats; values NULL: an empty slot */
typedef struct { int samples; float* values; float end; uint32_t flags; } OutClip;
typedef struct { int used; float end; uint32_t flags; } Slot;
typedef double M4[16];
/* one animation made ready to stand in at a clip number; values NULL: none */
typedef struct { int slot, frames; float* values; } Own;
typedef struct {
    OutClip* clips; int nclips, njoints;
    uint16_t* keyed;              /* a bit a channel */
    double tolerances[3];
    int* joint_map;               /* each of Wes's joints -> the character's nearest (buildBattleModel) */
    int nsource;
} Moved;
typedef struct { DexHr *wes, *hero; HrModel source, target; HrPair* pair; } Pair;

uint32_t rd(const uint8_t* p);
void wr(uint8_t* p, uint32_t v);
float rdf(const uint8_t* p);
void wrf(uint8_t* p, float f);
size_t align32(size_t n);
void dat_free(Dat* t);
int dat_mark(Dat* t);
int dat_read(Dat* t, const uint8_t* file, size_t n);
uint32_t dat_u32(const Dat* t, size_t at);
uint32_t dat_pointer(const Dat* t, size_t at);
int by_u32(const void* a, const void* b);
uint8_t* dat_write(const Dat* t, const uint8_t* data, size_t nd, uint32_t* pointers, size_t np, size_t* size);
size_t add_alloc(Added* a, size_t bytes, size_t align);
void add_u32(Added* a, size_t at, uint32_t v);
void add_pointer(Added* a, size_t at, size_t target);
uint32_t scene_set(const Dat* t);
int joint_count(const Dat* t, uint32_t first, int depth, int count);
int objects_of(const Dat* t, const uint32_t* extra, int nextra, Objects* o);
int object_of(const Objects* o, uint32_t at);
size_t object_end(const Dat* t, const Objects* o, int r);
int reach(const Dat* t, const Objects* o, const uint32_t* from, int count, uint8_t* seen);
uint8_t* compact_dat(const uint8_t* file, size_t nfile, const uint32_t* starts, int nstarts, const uint32_t* removable, int nremovable, size_t* size);
size_t add_clip(Added* added, const Dat* t, uint32_t set, const OutClip* clip, int njoints, const uint16_t* keyed, const double* tolerances, uint32_t after);
uint8_t* field_dat(const uint8_t* hero_dat, size_t n, const OutClip* clips, int nclips, int njoints, const uint16_t* keyed, const double* tolerances, const uint8_t* rig, size_t* size);
Slot* clip_slots(const uint8_t* file, size_t n, int* nslots, uint8_t* longer);
void joint_local(const double* s, const double* r, const double* t, M4 m);
void worlds(const HrModel* m, const float* values, M4* out);
void turn_of(const double* r, double* out);
double js_round(double v);
void steady_turns(float* values, int samples, const float* rest, int count);
float* rest_values(const HrModel* m);
void held_at_rest(float* values, int frames, const float* rest, const uint8_t* held, int count);
int own_clips(DexHr* hero, const int roles[HERO_ROLES], const int AT[HERO_ROLES], const Slot* people, int npeople, Own own[HERO_ROLES], int* nown, char* why, size_t ws);
int model_for(const uint8_t* source, size_t ns, const uint8_t* glb, size_t nglb, const uint8_t* pkx, size_t npkx,
                     const Own* own, int nown, GlbModel* out, uint8_t** folded, char* why, size_t ws);
int build_battle(const uint8_t* wes, size_t nw, const uint8_t* glb, size_t nglb, const uint8_t* pkx, size_t npkx, HeroBuf* battle, char* why, size_t ws);
uint8_t* as_pkx(const uint8_t* dat, size_t n);
size_t dat_of(const uint8_t* pkx, size_t n);
uint8_t* disc_entry(Disc* d, const char* archive, uint32_t id, uint32_t* n);
int moved_clips(const uint8_t* wes, size_t nw, const uint8_t* model, size_t nm, const Own* own, int nown, const uint8_t* folded, Moved* out, char* why, size_t ws);
void moved_free(Moved* m);
int pair_open(Pair* p, const uint8_t* wes, size_t nw, const uint8_t* hero, size_t nh, char* why, size_t ws);
void pair_close(Pair* p);
int build_field(const uint8_t* wes, size_t nw, const uint8_t* glb, size_t nglb, const uint8_t* pkx, size_t npkx,
                       const int roles[HERO_ROLES], HeroBuf* field, char* why, size_t ws);
int joint_offsets(const Dat* t, uint32_t first, uint32_t* out, int count, int depth);
int rig_apply(Dat* t, const uint32_t* joints, int njoints, const uint8_t* rig);

/* ---- herofiles_xd.c */
typedef struct { int thigh, knee, ankle; } HfLeg;
typedef struct { double ground; double* v[2]; int n[2]; } HfFeet;
typedef struct {
    HrPair* pair;                 /* the matched joints (Michael's, or a ride's rider's, to the hero's) */
    double leg_scale, height, m_height;
    int hips, neck, chest;        /* neck, chest: the hero's joints for Michael's PeopleInfo row */
    HfLeg m_legs[2], h_legs[2];
    double michael_centre[3], hero_centre[3], centre_local[3], m_ankles[2][3], h_ankles[2][3], a[2], b[2], fronts[2][3], m_thighs[2];
    HfFeet m_feet, h_feet;
    int* at_rest; int n_at_rest;  /* joints turned from rest as Michael's */
    double* m_rest_turns, *h_rest_turns;
} HfRig;
/* hero-field.js rigFor; 0 with why (rig freed). The models must outlive the rig. */
int hf_rig_for(const HrModel* michael, const HrModel* hero, HfRig* rig, char* why, size_t ws);
void hf_rig_free(HfRig* rig);
/* hero-field.js fieldClip: Michael's frames on the hero's skeleton (frames x hero joints x 9, malloc'd; NULL: out of memory) */
float* hf_field_clip(const HrModel* michael, const HrModel* hero, const HfRig* rig, const float* clip, int frames);
/* hero-field.js movedChannels over clips (values NULL: empty): a bit a channel, never the root joint's */
void hf_moved_channels(const OutClip* clips, int nclips, const float* rest, int njoints, uint16_t* keyed);
void hf_world_of(const HrModel* m, double (*out)[16]);   /* the rest pose's matrices (the joints' doubles, when it has them) */

/* imported-hero.js buildXdModels' files */
int hf_build_xd(Disc* d, const unsigned char* glb, size_t nglb, const unsigned char* pkx, size_t npkx, const int roles[HERO_ROLES],
                HeroBuf* field, HeroBuf* battle, HeroBuf* fit, char* why, size_t ws);
/* ---- herorides.c: hero-vehicle.js buildVehicles, the rides with `battle` (Colosseum's pkx layout) on them, into out */
void hf_build_rides(Disc* d, int xd, const uint8_t* battle, size_t n, HeroOut* out);
#endif
