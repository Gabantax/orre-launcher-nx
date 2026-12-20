/* The rides between places with an imported character on them: the PC launcher's src/hero-vehicle.js (buildVehicles) in C.
 * Colosseum's world map rides Wes on his motorcycle, XD's Michael on his scooter: one model with the rider in it. The
 * rider's meshes are taken off, the character's battle model added under the joint the rider sits on, seated as the rider
 * sits and moved by the vehicle's clips. host/player.c and host/xd/player.c serve COLO_HERO_MODEL/vehicles/... */
#include "herofiles_int.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void hf_set_world_turn(const HrModel* m, float* frame, const M4* posed, int j, const double* world);

typedef struct { uint32_t id; const char* name; const char* archives[3]; int rider, joints; } Vehicle;
static const Vehicle COLOSSEUM[] = {
    {0x0c6b0400u, "bike_hizuki", {"world_map.fsys"}, 93, 54},
    {0x0c6b0400u, "bike_hizuki", {"people_archive.fsys"}, 102, 54},
    {0x0c6c0400u, "bike_pokemon", {"world_map.fsys", "s1_out.fsys", "people_archive.fsys"}, 115, 54},
};
static const Vehicle XD[] = {
    {0x206d0400u, "scooter_0100", {"worldmap_char.fsys"}, 2, 77},
    {0x206e0400u, "scooter_1100", {"worldmap_char.fsys"}, 85, 79},
    {0x206f0400u, "scooter_2100", {"worldmap_char.fsys", "d3_out.fsys", "people_archive.fsys"}, 2, 82},
    {0x20700400u, "scooter_3100", {"worldmap_char.fsys"}, 85, 83},
    {0x20710400u, "scooter_4100", {"worldmap_char.fsys"}, 2, 77},
    {0x20720400u, "scooter_5100", {"worldmap_char.fsys"}, 2, 81},
    {0x20730400u, "scooter_6100", {"worldmap_char.fsys"}, 2, 84},
};

/* ------------------------------------------------------------------ matrices (hero-vehicle.js) */

static void mul4(const double* a, const double* b, double* out)
{
    double o[16];
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++)
        o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
    memcpy(out, o, sizeof o);
}
static void invert_affine(const double* m, double* out)
{
    const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    double det = a * (e * i - f * h) - d * (b * i - c * h) + g * (b * f - c * e);
    if (det == 0 || det != det) det = 1;
    double r[16] = {(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det, 0, (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det, 0,
        (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det, 0, 0, 0, 0, 1};
    for (int k = 0; k < 3; k++) r[12 + k] = -(r[k] * m[12] + r[4 + k] * m[13] + r[8 + k] * m[14]);
    memcpy(out, r, sizeof r);
}
static void sub3(const double* a, const double* b, double* o) { for (int k = 0; k < 3; k++) o[k] = a[k] - b[k]; }
static double dot3(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static double len3(const double* a) { return js_hypot3(a[0], a[1], a[2]); }
static void rotation_of(const double* m, double* out)
{
    for (int c = 0; c < 3; c++) {
        double l = js_hypot3(m[c * 4], m[c * 4 + 1], m[c * 4 + 2]);
        if (l == 0 || l != l) l = 1;
        for (int r = 0; r < 3; r++) out[c * 3 + r] = m[c * 4 + r] / l;
    }
}
static void euler_of(const double* r, double* out)
{
    const double sy = fmax(-1, fmin(1, -r[2]));
    if (fabs(sy) < 0.99999) { out[0] = atan2(r[5], r[8]); out[1] = asin(sy); out[2] = atan2(r[1], r[0]); }
    else { out[0] = atan2(-r[7], r[4]); out[1] = asin(sy); out[2] = 0; }
}
static void turn_about(const double* axis, double angle, double* out)
{
    const double x = axis[0], y = axis[1], z = axis[2], c = cos(angle), s = sin(angle), t = 1 - c;
    const double o[9] = {t * x * x + c, t * x * y + s * z, t * x * z - s * y, t * x * y - s * z, t * y * y + c, t * y * z + s * x, t * x * z + s * y, t * y * z - s * x, t * z * z + c};
    memcpy(out, o, sizeof o);
}
static void mul3(const double* a, const double* b, double* out)
{
    double o[9];
    for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) o[c * 3 + r] = a[r] * b[c * 3] + a[3 + r] * b[c * 3 + 1] + a[6 + r] * b[c * 3 + 2];
    memcpy(out, o, sizeof o);
}

/* ------------------------------------------------------------------ the rider */

/* the joints of the subtree at `root` (a joint's subtree is numbered straight after it): how many */
static int subtree(const HrModel* m, int root)
{
    int n = 1;
    for (int j = root + 1; j < m->nj; j++, n++) {
        int k = m->joints[j].parent;
        while (k > root) k = m->joints[k].parent;
        if (k != root) break;
    }
    return n;
}

typedef struct {
    HrModel m;                  /* the rider as a model of its own, standing as its skin was bound */
    double* rest;               /* its joints' values in doubles */
    int* joints;                /* each of its joints in the vehicle */
    HrPart* parts; HrDraw* draws; HrShape* shapes; HrJoint* list;
} Rider;
static void rider_free(Rider* r) { free(r->rest); free(r->joints); free(r->parts); free(r->draws); free(r->shapes); free(r->list); memset(r, 0, sizeof *r); }

static void vehicle_world(const HrModel* v, int j, double* out)
{
    double local[16];
    const float* p = v->joints[j].v;
    const double s[3] = {p[0], p[1], p[2]}, r[3] = {p[3], p[4], p[5]}, t[3] = {p[6], p[7], p[8]};
    joint_local(s, r, t, local);
    if (v->joints[j].parent >= 0) { vehicle_world(v, v->joints[j].parent, out); mul4(out, local, out); }
    else memcpy(out, local, sizeof local);
}

/* hero-vehicle.js riderModel */
static int rider_model(const HrModel* v, int root, int count, Rider* out)
{
    const int mine = count + 1, seat = v->joints[root].parent;
    int* index = malloc(sizeof(int) * ((size_t)v->nj + 1));
    M4* bound = malloc(sizeof(M4) * (size_t)mine);
    int nparts = 0, ok = 0;
    memset(out, 0, sizeof *out);
    for (int d = 0; d < v->ndraw; d++) nparts += v->draws[d].nparts;
    out->rest = calloc((size_t)mine, 9 * sizeof(double));
    out->joints = malloc(sizeof(int) * (size_t)mine);
    out->list = calloc((size_t)mine, sizeof *out->list);
    out->parts = malloc(sizeof *out->parts * ((size_t)nparts + 1));
    out->draws = calloc((size_t)v->ndraw + 1, sizeof *out->draws);
    out->shapes = calloc((size_t)v->nshape + 1, sizeof *out->shapes);
    if (!index || !bound || !out->rest || !out->joints || !out->list || !out->parts || !out->draws || !out->shapes) goto done;
    for (int j = 0; j < v->nj; j++) index[j] = -1;
    out->joints[0] = seat;
    for (int k = 1; k < mine; k++) out->joints[k] = root + k - 1;
    for (int k = 0; k < mine; k++) index[out->joints[k]] = k;
    for (int k = 0; k < mine; k++) {
        const int j = out->joints[k];
        if (k && v->joints[j].has_ib) invert_affine(v->joints[j].ib, bound[k]);
        else if (k) {
            const int parent = index[v->joints[j].parent];
            if (parent < 0 || parent >= k) goto done;
            double local[16];
            const float* p = v->joints[j].v;
            const double s[3] = {p[0], p[1], p[2]}, r[3] = {p[3], p[4], p[5]}, t[3] = {p[6], p[7], p[8]};
            joint_local(s, r, t, local);
            mul4(bound[parent], local, bound[k]);
        } else vehicle_world(v, j, bound[0]);
    }
    for (int k = 0; k < mine; k++) {
        const int j = out->joints[k];
        HrJoint* h = &out->list[k];
        double* rest = out->rest + k * 9;
        if (!k) { h->parent = -1; rest[0] = rest[1] = rest[2] = 1; }
        else {
            const int parent = index[v->joints[j].parent];
            if (parent < 0 || parent >= k) goto done;
            double inverse[16], local[16], turn[9];
            invert_affine(bound[parent], inverse);
            mul4(inverse, bound[k], local);
            rotation_of(local, turn);
            h->parent = parent;
            for (int q = 0; q < 3; q++) rest[q] = v->joints[j].v[q];
            euler_of(turn, rest + 3);
            memcpy(rest + 6, local + 12, sizeof(double) * 3);
            if (v->joints[j].has_ib) { h->has_ib = 1; memcpy(h->ib, v->joints[j].ib, sizeof h->ib); }
        }
        for (int q = 0; q < 9; q++) h->v[q] = (float)rest[q];
    }
    int at = 0;
    for (int d = 0; d < v->ndraw; d++) {
        const HrDraw* from = &v->draws[d];
        int all = 1;
        for (int p = 0; p < from->nparts; p++) all &= index[from->parts[p].joint] >= 0;
        if (!all) continue;
        out->draws[d].parts = out->parts + at;
        out->draws[d].nparts = from->nparts;
        for (int p = 0; p < from->nparts; p++) { out->parts[at] = from->parts[p]; out->parts[at++].joint = index[from->parts[p].joint]; }
    }
    int ns = 0;
    for (int s = 0; s < v->nshape; s++) {
        const HrShape* sh = &v->shapes[s];
        int all = 1;
        for (int i = 0; i < sh->n; i++) all &= sh->draw[i] < v->ndraw && out->draws[sh->draw[i]].nparts > 0;
        if (all) out->shapes[ns++] = *sh;
    }
    out->m.nj = mine; out->m.joints = out->list;
    out->m.ndraw = v->ndraw; out->m.draws = out->draws;
    out->m.nshape = ns; out->m.shapes = out->shapes;
    out->m.rest_d = out->rest;
    ok = 1;
done:
    free(index); free(bound);
    if (!ok) rider_free(out);
    return ok;
}

/* The rider's pose on each frame of a clip of the vehicle's (changed in place), in the rider's own model's joints */
static float* rider_pose(const HrModel* v, const Rider* r, float* clip, int frames)
{
    const int count = v->nj, mine = r->m.nj;
    float* values = calloc((size_t)frames * (size_t)mine, 9 * sizeof(float));
    if (!values || !hr_limbs_set(v, clip, frames, 1)) { free(values); return NULL; }
    for (int f = 0; f < frames; f++) for (int k = 0; k < mine; k++) {
        float* at = values + ((size_t)f * mine + k) * 9;
        if (!k) at[0] = at[1] = at[2] = 1;
        else memcpy(at, clip + ((size_t)f * count + r->joints[k]) * 9, sizeof(float) * 9);
    }
    return values;
}

/* ------------------------------------------------------------------ the hero on it */

typedef struct { int shoulder, elbow, wrist, goal; } Arm;
typedef struct { HfRig rig; Arm arms[2]; int narms; } Ride;

/* hero-vehicle.js rideRig */
static int ride_rig(const HrModel* rider, const HrModel* hero, Ride* out, char* why, size_t ws)
{
    memset(out, 0, sizeof *out);
    if (!hf_rig_for(rider, hero, &out->rig, why, ws)) return 0;
    HrLimbs* limbs = calloc(1, sizeof *limbs);
    M4* world = malloc(sizeof(M4) * ((size_t)hero->nj + 1));
    double height = 0;
    int ok = 0;
    if (!limbs || !world || !hr_skeleton(hero, limbs, &height, why, ws)) goto done;
    hf_world_of(hero, world);
    for (int i = 0; i < 2; i++) {
        /* placeGroups: the joints by place; the shoulder, elbow and wrist are the last at the second to fourth places */
        const HrList* chain = &limbs->arms[i];
        int groups = 0, first = -1, last[4] = {-1, -1, -1, -1};
        for (int k = 0; k < chain->n; k++) {
            const int j = chain->v[k];
            double d[3];
            if (first >= 0) sub3(world[j] + 12, world[first] + 12, d);
            if (first < 0 || !(len3(d) < height * 1e-3)) { first = j; groups++; }
            if (groups <= 4) last[groups - 1] = j;
        }
        if (groups < 4) continue;
        const int goal = hr_match_map(out->rig.pair, last[3]);
        if (goal >= 0) out->arms[out->narms++] = (Arm){last[1], last[2], last[3], goal};
    }
    /* the hips' middle and the ankles where the rider's are rather than scaled about the hero's own; no feet on the ground */
    out->rig.leg_scale = 1;
    memcpy(out->rig.hero_centre, out->rig.michael_centre, sizeof out->rig.hero_centre);
    memcpy(out->rig.h_ankles, out->rig.m_ankles, sizeof out->rig.h_ankles);
    out->rig.h_feet.ground = 0;
    out->rig.h_feet.n[0] = out->rig.h_feet.n[1] = 0;
    ok = 1;
done:
    free(limbs); free(world);
    if (!ok) hf_rig_free(&out->rig);
    return ok;
}

/* hero-vehicle.js heroPose: the field clip, then each arm turned to put its wrist where the rider's is */
static float* hero_pose(const HrModel* hero, const HrModel* rider, const Ride* ride, const float* pose, int frames)
{
    float* values = hf_field_clip(rider, hero, &ride->rig, pose, frames);
    M4* goals = malloc(sizeof(M4) * ((size_t)rider->nj + 1)), *world = malloc(sizeof(M4) * ((size_t)hero->nj + 1));
    if (!values || !goals || !world) { free(values); values = NULL; goto done; }
    for (int f = 0; f < frames; f++) {
        float* v = values + (size_t)f * hero->nj * 9;
        worlds(rider, pose + (size_t)f * rider->nj * 9, goals);
        worlds(hero, v, world);
        for (int i = 0; i < ride->narms; i++) {
            const Arm* arm = &ride->arms[i];
            double goal[3], held[9];
            memcpy(goal, goals[arm->goal] + 12, sizeof goal);
            rotation_of(world[arm->wrist], held);
            for (int pass = 0; pass < 8; pass++) for (int q = 0; q < 2; q++) {
                const int j = q ? arm->shoulder : arm->elbow;
                double from[3], to[3], axis[3], turn[9], now[9];
                sub3(world[arm->wrist] + 12, world[j] + 12, from);
                sub3(goal, world[j] + 12, to);
                axis[0] = from[1] * to[2] - from[2] * to[1]; axis[1] = from[2] * to[0] - from[0] * to[2]; axis[2] = from[0] * to[1] - from[1] * to[0];
                double both = len3(from) * len3(to);
                if (both == 0 || both != both) both = 1;
                const double sine = len3(axis) / both;
                if (sine < 1e-6) continue;
                const double angle = atan2(sine, dot3(from, to) / both), length = len3(axis);
                const double unit[3] = {axis[0] / length, axis[1] / length, axis[2] / length};
                turn_about(unit, angle, turn);
                rotation_of(world[j], now);
                mul3(turn, now, turn);
                hf_set_world_turn(hero, v, world, j, turn);
                worlds(hero, v, world);
            }
            hf_set_world_turn(hero, v, world, arm->wrist, held);
            worlds(hero, v, world);
        }
    }
done:
    free(goals); free(world);
    return values;
}

/* ------------------------------------------------------------------ the file */

static uint32_t list_at(const Dat* t, uint32_t list, int index)
{
    if (!list) return 0;
    for (int i = 0; i < index; i++) if (!dat_pointer(t, list + i * 4)) return 0;
    return dat_pointer(t, list + index * 4);
}
/* hero-vehicle.js slotMoves: whether the clip keys any joint of [from, to) */
static void moves_walk(const Dat* t, uint32_t joint, uint32_t anim, int from, int to, int* next, int* moves, int depth)
{
    if (depth > 256) return;
    for (; joint && *next < 4096; joint = dat_pointer(t, joint + 0x0c), anim = anim ? dat_pointer(t, anim + 4) : 0) {
        const int mine = (*next)++;
        if (anim && dat_pointer(t, anim + 8) && mine >= from && mine < to) *moves = 1;
        moves_walk(t, dat_pointer(t, joint + 8), anim ? dat_pointer(t, anim) : 0, from, to, next, moves, depth + 1);
    }
}
/* hero-vehicle.js animNodes: the node of each joint of a clip's tree, paired as the game pairs them */
static void nodes_walk(const Dat* t, uint32_t joint, uint32_t anim, uint32_t* out, int* n, int depth)
{
    if (depth > 256) return;
    for (; joint && *n < 4096; joint = dat_pointer(t, joint + 0x0c), anim = anim ? dat_pointer(t, anim + 4) : 0) {
        out[(*n)++] = anim;
        nodes_walk(t, dat_pointer(t, joint + 8), anim ? dat_pointer(t, anim) : 0, out, n, depth + 1);
    }
}
/* target written at `at`, which becomes a pointer */
static int link_to(Dat* t, uint32_t at, uint32_t target)
{
    if ((size_t)at + 4 > t->n) return 0;
    wr(t->data + at, target);
    if (t->has[at]) return 1;
    uint32_t* grown = realloc(t->pointers, 4 * (t->np + 1));
    if (!grown) return 0;
    t->pointers = grown;
    t->pointers[t->np++] = at;
    t->has[at] = 1;
    return 1;
}

/* hero-vehicle.js buildVehicle: the vehicle (a bare .dat) with the character (`pkx`, a battle model) in the rider's place */
static uint8_t* build_vehicle(const uint8_t* bytes, size_t nb, const uint8_t* pkx, size_t npkx, const Vehicle* spec, size_t* size, char* why, size_t ws)
{
    DexHr* vehicle_hr = NULL, *hero_hr = NULL, *longer_hr = NULL;
    Rider rider = {0};
    Ride ride;
    int rigged = 0, nslots = 0;
    uint8_t* vehicle_pkx = as_pkx(bytes, nb), *longer = malloc(nb + 1), *longer_pkx = NULL, *result = NULL, *data = NULL, *file = NULL;
    uint8_t* original = NULL, *edits = NULL, *goes = NULL;
    Slot* slots = NULL;
    OutClip* clips = NULL;
    float* hero_rest = NULL, *seated = NULL, *rest = NULL;
    uint16_t* keyed = NULL;
    Dat dat = {{0}}, h = {{0}}, made = {{0}};
    Added added = {0};
    Objects objects = {0};
    uint32_t* joints = malloc(4 * 4096), *rel = NULL, *removable = NULL;
    uint32_t meshes[512];
    int nmeshes = 0;
    snprintf(why, ws, "out of memory");
    if (!vehicle_pkx || !longer || !joints || !dat_of(pkx, npkx)) goto done;
    if (!(vehicle_hr = dexhsd_hr_open(vehicle_pkx, PKX_HEADER + nb, why, ws)) || !(hero_hr = dexhsd_hr_open(pkx, npkx, why, ws))) goto done;
    const HrModel* vehicle = dexhsd_hr_model(vehicle_hr), *hero = dexhsd_hr_model(hero_hr);
    const int nj = hero->nj, vj = vehicle->nj;
    snprintf(why, ws, "%s isn't as expected.", spec->name);
    if (spec->rider >= vj || subtree(vehicle, spec->rider) != spec->joints) goto done;
    const int seat = vehicle->joints[spec->rider].parent;
    /* the hero goes after every joint the vehicle has: the seat's subtree must run to the last */
    if (seat < 0 || subtree(vehicle, seat) != vj - seat) goto done;
    if (!rider_model(vehicle, spec->rider, spec->joints, &rider)) goto done;
    if (!ride_rig(&rider.m, hero, &ride, why, ws)) goto done;
    rigged = 1;
    snprintf(why, ws, "out of memory");
    if (!(hero_rest = rest_values(hero))) goto done;
    {   /* the rider's rest pose moved onto the hero: the hero sits with no clip playing */
        float* pose = rest_values(vehicle), *sat = pose ? rider_pose(vehicle, &rider, pose, 1) : NULL;
        seated = sat ? hero_pose(hero, &rider.m, &ride, sat, 1) : NULL;
        free(pose); free(sat);
        if (!seated) goto done;
    }
    steady_turns(seated, 1, hero_rest, nj);
    rest = seated;
    if (!(slots = clip_slots(bytes, nb, &nslots, NULL))) goto done;
    {
        int n = 0;
        memcpy(longer, bytes, nb);
        Slot* again = clip_slots(bytes, nb, &n, longer);
        free(again);
        if (!again || !(longer_pkx = as_pkx(longer, nb)) || !(longer_hr = dexhsd_hr_open(longer_pkx, PKX_HEADER + nb, why, ws))) goto done;
    }
    if (!dat_read(&dat, bytes, nb) || !(original = malloc(dat.n + 1))) goto done;
    memcpy(original, dat.has, dat.n + 1);   /* (which words were pointers before anything is changed) */
    const uint32_t set = scene_set(&dat);
    if (!set || joint_offsets(&dat, dat_pointer(&dat, set), joints, 0, 0) != vj) goto done;
    clips = calloc((size_t)nslots + 1, sizeof *clips);
    keyed = calloc((size_t)nj + 1, 2);
    if (!clips || !keyed) goto done;
    for (int i = 0; i < nslots; i++) {
        if (!slots[i].used) continue;
        const uint32_t root = list_at(&dat, dat_pointer(&dat, set + 4), i);
        int next = 0, moves = 0;
        moves_walk(&dat, dat_pointer(&dat, set), root, spec->rider, spec->rider + spec->joints, &next, &moves, 0);
        if (!moves) continue;
        int frames = 0;
        float* raw = dexhsd_hr_clip(longer_hr, i, &frames);
        float* pose = NULL;
        if (raw && frames == (int)ceilf(slots[i].end) + 1) pose = rider_pose(vehicle, &rider, raw, frames);
        free(raw);
        if (!pose) { snprintf(why, ws, "%s isn't as expected.", spec->name); goto done; }
        clips[i].values = hero_pose(hero, &rider.m, &ride, pose, frames);
        free(pose);
        if (!clips[i].values) goto done;
        steady_turns(clips[i].values, frames, rest, nj);
        clips[i].samples = frames; clips[i].end = slots[i].end; clips[i].flags = slots[i].flags;
    }
    hf_moved_channels(clips, nslots, rest, nj, keyed);
    const double tolerances[3] = {1e-4, PI / 3600, ride.rig.height * 1e-4};
    /* the rider's meshes off its joints */
    for (int j = spec->rider; j < spec->rider + spec->joints && nmeshes < 512; j++) {
        const uint32_t at = joints[j] + 0x10;
        if (!dat_pointer(&dat, at)) continue;
        meshes[nmeshes++] = rd(dat.data + at);
        wr(dat.data + at, 0);
        size_t np = 0;
        for (size_t i = 0; i < dat.np; i++) if (dat.pointers[i] != at) dat.pointers[np++] = dat.pointers[i];
        dat.np = np;
        dat.has[at] = 0;
    }
    /* the hero's .dat after it: its legs made plain joints, its pins taken off, its rest pose the seated one */
    if (!dat_read(&h, pkx + PKX_HEADER, dat_of(pkx, npkx))) goto done;
    const uint32_t hset = scene_set(&h);
    {
        uint32_t* offsets = malloc(4 * 4096);
        edits = calloc((size_t)nj + 1, 1);
        const int found = offsets && hset ? joint_offsets(&h, dat_pointer(&h, hset), offsets, 0, 0) : -1;
        if (!edits || found != nj) { free(offsets); goto done; }
        for (int j = 0; j < nj; j++) {
            if (dat_u32(&h, offsets[j] + 4) & 0x600000u) edits[j] = 1;
            else if (dat_pointer(&h, offsets[j] + 0x3c) && hr_match_map(ride.rig.pair, j) >= 0) edits[j] = 2;
        }
        rig_apply(&h, offsets, nj, edits);
        for (int j = 1; j < nj; j++) for (int k = 0; k < 3; k++) {
            if ((size_t)offsets[j] + 0x38 > h.n) { free(offsets); goto done; }
            wrf(h.data + offsets[j] + 0x14 + k * 4, rest[j * 9 + 3 + k]);
            wrf(h.data + offsets[j] + 0x2c + k * 4, rest[j * 9 + 6 + k]);
        }
        free(offsets);
    }
    const uint32_t hero_root = dat_pointer(&h, hset);
    added.base = align32(dat.n);
    const size_t lead = added.base - dat.n;
    const size_t hero_base = add_alloc(&added, h.n, 32);
    if (added.bad) goto done;
    memcpy(added.d + (hero_base - added.base), h.data, h.n);
    for (size_t i = 0; i < h.np; i++)
        if ((size_t)h.pointers[i] + 4 <= h.n) add_pointer(&added, hero_base + h.pointers[i], rd(h.data + h.pointers[i]) + hero_base);
#define ORIGINAL(at_) ((size_t)(at_) + 4 <= dat.n && original[at_] ? rd(dat.data + (at_)) : 0)
    {   /* ...as the seat joint's last child */
        uint32_t last = ORIGINAL(joints[seat] + 8), at = joints[seat] + 8;
        for (int k = 0; last && k < 4096; k++) {
            at = last + 0x0c;
            last = ORIGINAL(at);
        }
        if (!link_to(&dat, at, (uint32_t)(hero_base + hero_root))) goto done;
    }
    {   /* each clip that moves the rider moves the hero */
        const uint32_t list = ORIGINAL(set + 4);
        uint32_t* nodes = malloc(4 * 4096), *linked = malloc(4 * ((size_t)nslots + 1));
        int nlinked = 0, ok = nodes && linked;
        for (int i = 0; ok && i < nslots; i++) {
            if (!clips[i].values) continue;
            int n = 0;
            nodes_walk(&dat, dat_pointer(&dat, set), list_at(&dat, list, i), nodes, &n, 0);
            const uint32_t seat_node = seat < n ? nodes[seat] : 0;
            if (!seat_node) continue;
            const size_t first = add_clip(&added, &h, hset, &clips[i], nj, keyed, tolerances, 0);
            uint32_t at = seat_node;
            if (ORIGINAL(at)) {
                at = ORIGINAL(at);
                for (int k = 0; ORIGINAL(at + 4) && k < 4096; k++) at = ORIGINAL(at + 4);
            }
            const uint32_t place = at == seat_node ? seat_node : at + 4;
            for (int q = 0; q < nlinked; q++) ok &= linked[q] != place;   /* (two clips sharing the seat's nodes would share the hero's) */
            linked[nlinked++] = place;
            ok = ok && !added.bad && link_to(&dat, place, (uint32_t)first);
        }
        free(nodes); free(linked);
        if (!ok) { snprintf(why, ws, "%s isn't as expected.", spec->name); goto done; }
    }
    if (added.bad) goto done;
    rel = malloc(4 * (dat.np + added.np + 1));
    data = calloc(1, dat.n + lead + added.n);
    if (!rel || !data) goto done;
    size_t nrel = 0, nfile = 0;
    for (size_t i = 0; i < dat.np; i++) rel[nrel++] = dat.pointers[i];
    for (size_t i = 0; i < added.np; i++) rel[nrel++] = (uint32_t)(dat.n + lead + added.pointers[i]);
    memcpy(data, dat.data, dat.n);
    memcpy(data + dat.n + lead, added.d, added.n);
    if (!(file = dat_write(&dat, data, dat.n + lead + added.n, rel, nrel, &nfile))) goto done;
    /* what's left out: the rider's meshes and the hero's file but its joints, where nothing kept points to them */
    if (!dat_read(&made, file, nfile) || !objects_of(&made, NULL, 0, &objects)) goto done;
    goes = calloc((size_t)objects.n, 1);
    removable = malloc(4 * (size_t)objects.n);
    if (!goes || !removable || !reach(&made, &objects, meshes, nmeshes, goes)) goto done;
    int nremovable = 0;
    for (int r = 0; r < objects.n; r++)
        if (goes[r] || (objects.starts[r] >= hero_base && objects.starts[r] < hero_base + h.n)) removable[nremovable++] = objects.starts[r];
    result = compact_dat(file, nfile, objects.starts, objects.n, removable, nremovable, size);
done:
    if (rigged) hf_rig_free(&ride.rig);
    rider_free(&rider);
    for (int i = 0; clips && i < nslots; i++) free(clips[i].values);
    free(clips); free(slots); free(hero_rest); free(seated); free(keyed); free(vehicle_pkx); free(longer); free(longer_pkx);
    free(original); free(edits); free(goes); free(joints); free(rel); free(removable); free(data); free(file); free(objects.starts);
    free(added.d); free(added.pointers); dat_free(&dat); dat_free(&h); dat_free(&made);
    dexhsd_hr_close(vehicle_hr); dexhsd_hr_close(hero_hr); dexhsd_hr_close(longer_hr);
    return result;
}

void hf_build_rides(Disc* d, int xd, const uint8_t* battle, size_t n, HeroOut* out)
{
    const Vehicle* list = xd ? XD : COLOSSEUM;
    const int count = xd ? (int)(sizeof XD / sizeof *XD) : (int)(sizeof COLOSSEUM / sizeof *COLOSSEUM);
    struct { uint8_t* bytes; uint32_t n; int rider; int file; } made[16];
    int nmade = 0;
    for (int s = 0; s < count; s++) for (int a = 0; a < 3 && list[s].archives[a]; a++) {
        const Vehicle* spec = &list[s];
        const char* archive = spec->archives[a];
        uint32_t size = 0;
        uint8_t* bytes = disc_entry(d, archive, spec->id, &size);
        if (!bytes) continue;
        HeroBuf file = {0};
        char why[128] = "";
        int same = -1;
        for (int i = 0; i < nmade && same < 0; i++)
            if (made[i].rider == spec->rider && made[i].n == size && !memcmp(made[i].bytes, bytes, size)) same = i;
        if (same >= 0) {
            const HeroBuf* first = &out->file[made[same].file].data;
            if ((file.data = malloc(first->size))) { memcpy(file.data, first->data, first->size); file.size = first->size; }
        } else file.data = build_vehicle(bytes, size, battle, n, spec, &file.size, why, sizeof why);
        char path[64];
        const char* dot = strrchr(archive, '.');
        snprintf(path, sizeof path, "vehicles/%.*s/%08x.dat", (int)(dot ? dot - archive : (long)strlen(archive)), archive, spec->id);
        const int at = out->n;
        if (!file.data || !herofiles_add(out, path, file)) {
            const size_t len = strlen(out->rides_failed);
            snprintf(out->rides_failed + len, sizeof out->rides_failed - len, "%s (%s): %s; ", spec->name, archive, why[0] ? why : "not made");
            free(bytes);
            continue;
        }
        if (same < 0 && nmade < 16) { made[nmade].bytes = bytes; made[nmade].n = size; made[nmade].rider = spec->rider; made[nmade++].file = at; }
        else free(bytes);
    }
    for (int i = 0; i < nmade; i++) free(made[i].bytes);
}
