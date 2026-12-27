/* Customize: Wes's motions on another hero's skeleton, in C.
 *
 * The PC launcher's src/hero-retarget.js (matchJoints, retarget) with the pieces of src/hero-snag.js that hero-look.js fromWes
 * uses (rigOfModel, posed, valuesFor, withLimbsSet with pins, withTargets), in the same order and with the same numbers
 * (doubles, floats where the JS keeps a Float32Array). The comments are the JS's where the C only repeats it.
 * launcher/test/heroretarget-test.sh compares the values with the PC's for every hero and motion of both discs. */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("fp-contract=off")   /* a*b+c as two roundings, as JavaScript does them */
#endif
#include "heroretarget.h"
#include "dexhr.h"
#include "dexhsd.h"
#include "vec3.h"
#include "hero-colors-data.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef double M3[9];
typedef double M4[16];

/* ------------------------------------------------------------------ vectors, 3x3 turns and 4x4 matrices (column-major) */

static double v_len(const double* a) { return js_hypot3(a[0], a[1], a[2]); }
static void v_norm(const double* a, double* o) { const double l = v_len(a) ? v_len(a) : 1; o[0] = a[0] / l; o[1] = a[1] / l; o[2] = a[2] / l; }
static double v_dist(const double* a, const double* b) { V3 d; v_sub(a, b, d); return v_len(d); }

/* hero-retarget.js jointLocal: scale, rotation (about X, then Y, then Z), translation */
static void h_local(const double* scale, const double* rotation, const double* translation, double* m)
{
    const double sx = sin(rotation[0]), cx = cos(rotation[0]), sy = sin(rotation[1]), cy = cos(rotation[1]), sz = sin(rotation[2]), cz = cos(rotation[2]);
    const double a = scale[0], b = scale[1], c = scale[2];
    const M4 r = { cz * cy * a, sz * cy * a, -sy * a, 0,
        (cz * sx * sy - cx * sz) * b, (sz * sx * sy + cx * cz) * b, cy * sx * b, 0,
        (cz * cx * sy + sx * sz) * c, (sz * cx * sy - sx * cz) * c, cy * cx * c, 0,
        translation[0], translation[1], translation[2], 1 };
    memcpy(m, r, sizeof r);
}
static void h_local_f(const float* v, double* m)
{
    const V3 s = { v[0], v[1], v[2] }, r = { v[3], v[4], v[5] }, t = { v[6], v[7], v[8] };
    h_local(s, r, t, m);
}
static void h_mul4(const double* a, const double* b, double* out)
{
    M4 r;
    for (int c = 0; c < 4; c++) for (int k = 0; k < 4; k++)
        r[c * 4 + k] = a[k] * b[c * 4] + a[4 + k] * b[c * 4 + 1] + a[8 + k] * b[c * 4 + 2] + a[12 + k] * b[c * 4 + 3];
    memcpy(out, r, sizeof r);
}
static void h_place(const double* m, double* o) { o[0] = m[12]; o[1] = m[13]; o[2] = m[14]; }
static void h_column(const double* m, int c, double* o) { o[0] = m[c * 4]; o[1] = m[c * 4 + 1]; o[2] = m[c * 4 + 2]; }
static void h_matrix(const double* x, const double* y, const double* z, const double* p, double* m)
{
    const M4 r = { x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, z[0], z[1], z[2], 0, p[0], p[1], p[2], 1 };
    memcpy(m, r, sizeof r);
}
/* hero-snag.js invertAffine */
static void h_invert(const double* m, double* out)
{
    const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    double det = a * (e * i - f * h) - d * (b * i - c * h) + g * (b * f - c * e);
    if (det == 0) det = 1;
    M4 r = { (e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det, 0, (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det, 0,
        (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det, 0, 0, 0, 0, 1 };
    for (int k = 0; k < 3; k++) r[12 + k] = -(r[k] * m[12] + r[4 + k] * m[13] + r[8 + k] * m[14]);
    memcpy(out, r, sizeof r);
}
/* A matrix's rotation, without its scale: three columns, each of length 1 (r[c * 3 + row]) */
static void h_rot_of(const double* m, double* out)
{
    M3 r;
    for (int c = 0; c < 3; c++) {
        double length = js_hypot3(m[c * 4], m[c * 4 + 1], m[c * 4 + 2]);
        if (length == 0) length = 1;
        for (int k = 0; k < 3; k++) r[c * 3 + k] = m[c * 4 + k] / length;
    }
    memcpy(out, r, sizeof r);
}
static void h_mul3(const double* a, const double* b, double* out)
{
    M3 r;
    for (int c = 0; c < 3; c++) for (int k = 0; k < 3; k++) r[c * 3 + k] = a[k] * b[c * 3] + a[3 + k] * b[c * 3 + 1] + a[6 + k] * b[c * 3 + 2];
    memcpy(out, r, sizeof r);
}
static void h_tr3(const double* m, double* out)
{
    const M3 r = { m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8] };
    memcpy(out, r, sizeof r);
}
static void h_apply3(const double* m, const double* v, double* o)
{
    const V3 r = { m[0] * v[0] + m[3] * v[1] + m[6] * v[2], m[1] * v[0] + m[4] * v[1] + m[7] * v[2], m[2] * v[0] + m[5] * v[1] + m[8] * v[2] };
    memcpy(o, r, sizeof r);
}
static const M3 IDENTITY3 = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };

/* A turn by `angle` about an axis (perpendicular to `from`, when the axis is to be made from it: `from` non-NULL) */
static void h_turn_about(const double* axis, const double* from, double angle, double* out)
{
    double x = axis[0], y = axis[1], z = axis[2];
    if (from) {
        const double fx = from[0], fy = from[1], fz = from[2], cx_ = y * fz - z * fy, cy_ = z * fx - x * fz, cz_ = x * fy - y * fx, l = js_hypot3(cx_, cy_, cz_);
        x = cx_ / l; y = cy_ / l; z = cz_ / l;
    }
    const double c = cos(angle), s = sin(angle), t = 1 - c;
    const M3 r = { t * x * x + c, t * x * y + s * z, t * x * z - s * y, t * x * y - s * z, t * y * y + c, t * y * z + s * x, t * x * z + s * y, t * y * z - s * x, t * z * z + c };
    memcpy(out, r, sizeof r);
}
/* The shortest turn taking direction `from` to direction `to` (both of length 1) */
static void h_turn_between(const double* from, const double* to, double* out)
{
    V3 cr; v_cross(from, to, cr);
    const double dot = v_dot(from, to), s = v_len(cr);
    if (s < 1e-6) {
        if (dot > 0) memcpy(out, IDENTITY3, sizeof(M3));
        else { const V3 axis = { 1, 0, 0 }, other = { 0, 1, 0 }; h_turn_about(fabs(from[0]) < 0.9 ? axis : other, from, M_PI, out); }
        return;
    }
    V3 axis = { cr[0] / s, cr[1] / s, cr[2] / s };
    h_turn_about(axis, NULL, atan2(s, dot), out);
}
/* The rotation as h_local takes it: about X, then Y, then Z */
static void h_euler(const double* r, double* out)
{
    const double sy = fmax(-1, fmin(1, -r[2]));
    if (fabs(sy) < 0.99999) { out[0] = atan2(r[5], r[8]); out[1] = asin(sy); out[2] = atan2(r[1], r[0]); }
    else { out[0] = atan2(-r[7], r[4]); out[1] = asin(sy); out[2] = 0; }
}

/* ------------------------------------------------------------------ small lists of joints */

#define IL_MAX 512
typedef struct { int n; int v[IL_MAX]; } IL;
static void il_push(IL* l, int v) { if (l->n < IL_MAX) l->v[l->n++] = v; }
static int il_index(const IL* l, int v) { for (int i = 0; i < l->n; i++) if (l->v[i] == v) return i; return -1; }
/* Array.prototype.slice */
static void il_slice(const IL* l, int start, int end, IL* out)
{
    const int n = l->n;
    if (start < 0) start = start + n < 0 ? 0 : start + n; else if (start > n) start = n;
    if (end < 0) end = end + n < 0 ? 0 : end + n; else if (end > n) end = n;
    out->n = 0;
    for (int i = start; i < end; i++) il_push(out, l->v[i]);
}

/* ------------------------------------------------------------------ a model at a pose */

/* Each joint's matrix in the model's space from nine values a joint (hero-retarget.js worlds). `values` has nj x 9 floats. */
static void h_worlds(const HrModel* m, const float* values, double* out)
{
    for (int j = 0; j < m->nj; j++) {
        M4 local;
        h_local_f(values + j * 9, local);
        const int parent = m->joints[j].parent;
        if (parent >= 0) h_mul4(out + parent * 16, local, out + j * 16); else memcpy(out + j * 16, local, sizeof local);
    }
}
static void h_rest_values(const HrModel* m, float* out) { for (int j = 0; j < m->nj; j++) memcpy(out + j * 9, m->joints[j].v, sizeof(float) * 9); }

/* ---- hero-snag.js: a joint's constraints as a rig */
#define JOINT1 0x200000u
#define JOINT2 0x400000u
#define EFFECTOR 0x600000u
#define PLACE 1u
#define POLE 3u
static unsigned rig_type(const HrModel* m, int j) { return (unsigned)m->joints[j].limb << 21; }
/* the joint's references of a type, as joints */
static int refs_of(const HrModel* m, int j, unsigned type, int* out)
{
    int n = 0;
    for (int i = 0; i < m->joints[j].nrefs; i++) if (m->joints[j].ref_type[i] == type) out[n++] = m->joints[j].ref_joint[i];
    return n;
}
static int child_of(const HrModel* m, int j, unsigned type)
{
    for (int k = 0; k < m->nj; k++) if (m->joints[k].parent == j && rig_type(m, k) == type) return k;
    return -1;
}

/* Each joint's matrix in the model's space on one frame, with the limbs bent as the game bends them (jobj.c
 * HSD_JObjSetupMatrixSub). `values`: this frame's nj x 9 floats; `out`: nj x 16. 0 when out of memory. */
static int h_posed(const HrModel* m, const float* values, double* out)
{
    const int nj = m->nj;
    double* plain = malloc(sizeof(double) * 16 * (size_t)(nj ? nj : 1));
    double* scales = malloc(sizeof(double) * 3 * (size_t)(nj ? nj : 1));
    double* target = malloc(sizeof(double) * 3 * (size_t)(nj ? nj : 1));
    uint8_t* flags = calloc((size_t)(nj ? nj : 1), 3);   /* has_scale, out set, has_target */
    if (!plain || !scales || !target || !flags) { free(plain); free(scales); free(target); free(flags); return 0; }
    uint8_t *has_scale = flags, *out_set = flags + nj, *has_target = flags + 2 * nj;
    for (int j = 0; j < nj; j++) {
        M4 mine; h_local_f(values + j * 9, mine);
        const int parent = m->joints[j].parent;
        if (parent >= 0) h_mul4(plain + parent * 16, mine, plain + j * 16); else memcpy(plain + j * 16, mine, sizeof mine);
        scales[j * 3] = scales[j * 3 + 1] = scales[j * 3 + 2] = 1;
    }
    for (int j = 0; j < nj; j++) {
        const HrJoint* joint = &m->joints[j];
        const int parent = joint->parent;
        M4 mine; h_local_f(values + j * 9, mine);
        const double* parent_scale = parent >= 0 && has_scale[parent] ? scales + parent * 3 : NULL;
        if (joint->classical) {
            has_scale[j] = parent_scale ? 1 : 0;
            if (parent_scale) memcpy(scales + j * 3, parent_scale, sizeof(V3));
        } else {
            has_scale[j] = 1;
            for (int k = 0; k < 3; k++) scales[j * 3 + k] = (double)values[j * 9 + k] * (parent_scale ? parent_scale[k] : 1);
        }
        if (parent >= 0) h_mul4(out + parent * 16, mine, out + j * 16); else memcpy(out + j * 16, mine, sizeof mine);
        out_set[j] = 1;
        const unsigned type = rig_type(m, j);
        const V3 one = { 1, 1, 1 };
#define WORLD_SCALE(k) (has_scale[k] ? scales + (k) * 3 : one)
        int refs[HR_REFS];
        if (type == JOINT1 && joint->has_hint) {
            const double* scale = WORLD_SCALE(j);
            const int joint2 = child_of(m, j, JOINT2), effector = joint2 >= 0 ? child_of(m, joint2, EFFECTOR) : child_of(m, j, EFFECTOR);
            if (effector < 0 || !refs_of(m, effector, PLACE, refs)) continue;
            const int h2 = joint2 >= 0 && m->joints[joint2].has_hint;
            const double a = joint->hlen * scale[0], b = h2 ? m->joints[joint2].hlen * (double)values[joint2 * 9] * scale[0] : 0;
            const int flip = h2 ? m->joints[joint2].flip : 0;
            V3 base = { 0, 0, 0 };
            if (parent >= 0) h_place(out + parent * 16, base);
            /* the average of the joints' places (a joint not yet posed is where it plain is) */
            V3 avg = { 0, 0, 0 };
            const int nr = refs_of(m, effector, PLACE, refs);
            for (int i = 0; i < nr; i++) { V3 p; h_place(out_set[refs[i]] ? out + refs[i] * 16 : plain + refs[i] * 16, p); v_add(avg, p, avg); }
            v_scale(avg, 1.0 / nr, target + effector * 3);
            has_target[effector] = 1;
            V3 toward; v_sub(target + effector * 3, base, toward);
            const double d2 = v_dot(toward, toward);
            if (d2 <= 1e-8) continue;
            V3 normal, side;
            const int np = refs_of(m, j, POLE, refs);
            if (np) {
                V3 sum = { 0, 0, 0 }, pole;
                for (int i = 0; i < np; i++) { V3 p; h_place(out_set[refs[i]] ? out + refs[i] * 16 : plain + refs[i] * 16, p); v_add(sum, p, sum); }
                v_scale(sum, 1.0 / np, pole);
                v_sub(pole, base, side);
                if (joint->hturn) {   /* turnAbout(toward, hint.turn, side): the vector turned about the axis */
                    V3 axis; v_unit(toward, axis);
                    const double c = cos(joint->hturn), s = sin(joint->hturn), t = 1 - c, x = axis[0], y = axis[1], z = axis[2];
                    const V3 v = { side[0], side[1], side[2] };
                    side[0] = (t * x * x + c) * v[0] + (t * x * y - s * z) * v[1] + (t * x * z + s * y) * v[2];
                    side[1] = (t * x * y + s * z) * v[0] + (t * y * y + c) * v[1] + (t * y * z - s * x) * v[2];
                    side[2] = (t * x * z - s * y) * v[0] + (t * y * z + s * x) * v[1] + (t * z * z + c) * v[2];
                }
                v_cross(toward, side, normal);
                v_cross(normal, toward, side);
            } else {
                h_column(out + j * 16, 2, normal);
                v_cross(normal, toward, side);
                v_cross(toward, side, normal);
            }
            v_unit(normal, normal); v_unit(side, side);
            const double a2 = a * a, b2 = b * b, t = a2 - b2;
            const double h2v = fmax(0, 0.25 * (2 * (a2 + b2) - d2 - (t * t) / d2));
            const double along = sqrt(fmax(0, (a2 - h2v) / d2)), height = sqrt(h2v) * (flip ? -1 : 1);
            V3 p1, p2, x, y, xs, ys, zs;
            v_scale(toward, b2 - h2v < d2 ? along : -along, p1); v_scale(side, height, p2); v_add(p1, p2, x); v_unit(x, x);
            v_cross(normal, x, y);
            v_scale(x, scale[0], xs); v_scale(y, scale[1], ys); v_scale(normal, scale[2], zs);
            h_matrix(xs, ys, zs, base, out + j * 16);
        } else if (type == JOINT2 && parent >= 0 && m->joints[parent].has_hint) {
            const int effector = child_of(m, j, EFFECTOR);
            if (effector < 0 || !has_target[effector]) continue;
            const double* scale = WORLD_SCALE(j);
            V3 ax, elbow, x, y, z, a3, t1;
            h_column(out + parent * 16, 0, ax); v_unit(ax, ax);
            v_scale(ax, m->joints[parent].hlen * WORLD_SCALE(parent)[0], t1);
            h_place(out + parent * 16, elbow); v_add(elbow, t1, elbow);
            v_sub(target + effector * 3, elbow, x); v_unit(x, x);
            h_column(out + parent * 16, 2, a3); v_cross(a3, x, y); v_unit(y, y);
            v_cross(x, y, z);
            V3 xs, ys, zs;
            v_scale(x, scale[0], xs); v_scale(y, scale[1], ys); v_scale(z, scale[2], zs);
            h_matrix(xs, ys, zs, elbow, out + j * 16);
        } else if (type == EFFECTOR && parent >= 0 && m->joints[parent].has_hint) {
            V3 ax, end, t1;
            h_column(out + parent * 16, 0, ax); v_unit(ax, ax);
            v_scale(ax, m->joints[parent].hlen * WORLD_SCALE(parent)[0], t1);
            h_place(out + parent * 16, end); v_add(end, t1, end);
            out[j * 16 + 12] = end[0]; out[j * 16 + 13] = end[1]; out[j * 16 + 14] = end[2];
        } else if (!type) {
            const int nr = refs_of(m, j, PLACE, refs);
            if (nr) {   /* pinned to another joint's place (HSD_RObjUpdateAll) */
                V3 sum = { 0, 0, 0 }, p;
                for (int i = 0; i < nr; i++) { V3 q; h_place(out_set[refs[i]] ? out + refs[i] * 16 : plain + refs[i] * 16, q); v_add(sum, q, sum); }
                v_scale(sum, 1.0 / nr, p);
                out[j * 16 + 12] = p[0]; out[j * 16 + 13] = p[1]; out[j * 16 + 14] = p[2];
            }
        }
#undef WORLD_SCALE
    }
    free(plain); free(scales); free(target); free(flags);
    return 1;
}

/* The joint's values (its own scale kept) that put it at `world` under its parent posed as `parent_world` (NULL: none) */
static void h_values_for(float* values, int o, const double* parent_world, const double* world)
{
    M4 mine;
    if (parent_world) { M4 inv; h_invert(parent_world, inv); h_mul4(inv, world, mine); } else memcpy(mine, world, sizeof mine);
    M3 turn;
    for (int c = 0; c < 3; c++) {
        double l = js_hypot3(mine[c * 4], mine[c * 4 + 1], mine[c * 4 + 2]);
        if (l == 0) l = 1;
        for (int k = 0; k < 3; k++) turn[c * 3 + k] = mine[c * 4 + k] / l;
    }
    V3 e; h_euler(turn, e);
    for (int k = 0; k < 3; k++) { values[o + 3 + k] = (float)e[k]; values[o + 6 + k] = (float)mine[12 + k]; }
}

/* The clip (frames x nj x 9, changed in place) with its bent limbs' joints set to where the game draws them, so the clip says
 * what's seen without them (with `pins`, a joint pinned to another's place too, as Wes's pelvis is) */
static int h_limbs_set(const HrModel* m, float* values, int frames, int pins)
{
    const int nj = m->nj;
    uint8_t* bent = calloc((size_t)(nj ? nj : 1), 1);
    double* world = malloc(sizeof(double) * 16 * (size_t)(nj ? nj : 1));
    if (!bent || !world) { free(bent); free(world); return 0; }
    int refs[HR_REFS];
    for (int j = 0; j < nj; j++) {
        const unsigned type = rig_type(m, j);
        bent[j] = type != 0 ? (type != JOINT1 || m->joints[j].has_hint) : (pins && refs_of(m, j, PLACE, refs) > 0);
    }
    for (int frame = 0; frame < frames; frame++) {
        float* f = values + (size_t)frame * nj * 9;
        if (!h_posed(m, f, world)) { free(bent); free(world); return 0; }
        for (int j = 0; j < nj; j++) {
            if (!bent[j]) continue;
            const int parent = m->joints[j].parent;
            h_values_for(f, j * 9, parent >= 0 ? world + parent * 16 : NULL, world + j * 16);
        }
    }
    free(bent); free(world);
    return 1;
}

/* A model at rest as the game draws it (hero-look.js asDrawn): the joints' bent limbs and pinned pelvis set to where the game puts them.
 * Shares everything but the joints with `m`. */
static int h_as_drawn(const HrModel* m, HrModel* out)
{
    *out = *m;
    out->joints = malloc(sizeof(HrJoint) * (size_t)(m->nj ? m->nj : 1));
    float* rest = malloc(sizeof(float) * 9 * (size_t)(m->nj ? m->nj : 1));
    if (!out->joints || !rest) { free(out->joints); free(rest); out->joints = NULL; return 0; }
    memcpy(out->joints, m->joints, sizeof(HrJoint) * (size_t)m->nj);
    h_rest_values(m, rest);
    if (!h_limbs_set(m, rest, 1, 1)) { free(out->joints); free(rest); out->joints = NULL; return 0; }
    for (int j = 0; j < m->nj; j++) memcpy(out->joints[j].v, rest + j * 9, sizeof(float) * 9);
    free(rest);
    return 1;
}

/* The hero's foot targets where the clip has each leg's ankle (the end of its lower leg, as the game's effector is), and a joint
 * another is pinned to (Wes's pelvis, pinned to a joint his own clips lower) where that other one is, when the clip moves the
 * pinned joint: the game then bends the legs, and moves the pinned joint, as the clip has them. `moved[j]` (non-zero) for a joint of the
 * hero's that a joint of Wes's moves. Changes `values` (frames x nj x 9) in place. */
static int h_targets(const HrModel* m, float* values, int frames, const int* map)
{
    const int nj = m->nj;
    double* world = malloc(sizeof(double) * 16 * (size_t)(nj ? nj : 1));
    int* pair = malloc(sizeof(int) * 2 * (size_t)(2 * nj + 2));   /* { effector, target } feet, then { joint, target } pins */
    if (!world || !pair) { free(world); free(pair); return 0; }
    int nfeet = 0, npins = 0;
    int refs[HR_REFS];
    int* feet = pair;
    int* pins = pair + 2 * (nj * 1 + 1);
    for (int j = 0; j < nj; j++) {
        const int nr = refs_of(m, j, PLACE, refs);
        for (int i = 0; i < nr; i++) {
            const int target = refs[i];
            if (rig_type(m, j) == EFFECTOR) { if (nfeet < nj) { feet[nfeet * 2] = j; feet[nfeet * 2 + 1] = target; nfeet++; } }
            else if (!rig_type(m, j) && map[j] >= 0 && !(map[target] >= 0)) { if (npins < nj) { pins[npins * 2] = j; pins[npins * 2 + 1] = target; npins++; } }
        }
    }
    for (int frame = 0; frame < frames; frame++) {
        float* f = values + (size_t)frame * nj * 9;
        h_worlds(m, f, world);
#define PUT(j_, place_) do { \
        const int pj_ = (j_), parent_ = m->joints[pj_].parent; V3 at_; \
        if (parent_ >= 0) { M4 inv_; h_invert(world + parent_ * 16, inv_); \
            for (int k_ = 0; k_ < 3; k_++) at_[k_] = inv_[k_] * (place_)[0] + inv_[4 + k_] * (place_)[1] + inv_[8 + k_] * (place_)[2] + inv_[12 + k_]; } \
        else memcpy(at_, (place_), sizeof at_); \
        for (int k_ = 0; k_ < 3; k_++) f[pj_ * 9 + 6 + k_] = (float)at_[k_]; \
        h_worlds(m, f, world); } while (0)
        for (int i = 0; i < nfeet; i++) {
            const int effector = feet[i * 2], target = feet[i * 2 + 1], joint2 = m->joints[effector].parent;
            if (joint2 < 0 || !m->joints[joint2].has_hint || rig_type(m, joint2) != JOINT2 || child_of(m, joint2, EFFECTOR) != effector) continue;
            const double scale = f[joint2 * 9];
            V3 ax, place, t1;
            h_column(world + joint2 * 16, 0, ax); v_unit(ax, ax);
            v_scale(ax, m->joints[joint2].hlen * scale, t1);
            h_place(world + joint2 * 16, place); v_add(place, t1, place);
            PUT(target, place);
        }
        for (int i = 0; i < npins; i++) {
            V3 place; h_place(world + pins[i * 2] * 16, place);
            PUT(pins[i * 2 + 1], place);
        }
#undef PUT
    }
    free(world); free(pair);
    return 1;
}

/* ------------------------------------------------------------------ matching the joints (hero-retarget.js) */

typedef struct {
    int nj;
    double* world;     /* nj x 16 */
    double height;
    int* parent;
    double* at;        /* nj x 3: each joint's place, the model made the same size */
    double* middle;    /* nj x 3: the middle of the vertices it moves */
    uint8_t* has_mid;
} Sk;
static void sk_free(Sk* s) { free(s->world); free(s->parent); free(s->at); free(s->middle); free(s->has_mid); memset(s, 0, sizeof *s); }

/* A model at rest as the matching sees it: each joint's place and the middle of the vertices it moves, made the same size as any
 * other model's (hero-retarget.js restVertices, framer and skeletonOf) */
static int sk_of(const HrModel* m, Sk* sk)
{
    memset(sk, 0, sizeof *sk);
    const int nj = m->nj;
    sk->nj = nj;
    sk->world = malloc(sizeof(double) * 16 * (size_t)(nj ? nj : 1));
    sk->parent = malloc(sizeof(int) * (size_t)(nj ? nj : 1));
    sk->at = malloc(sizeof(double) * 3 * (size_t)(nj ? nj : 1));
    sk->middle = calloc((size_t)(nj ? nj : 1), sizeof(double) * 3);
    sk->has_mid = calloc((size_t)(nj ? nj : 1), 1);
    float* rest = malloc(sizeof(float) * 9 * (size_t)(nj ? nj : 1));
    double* draw = malloc(sizeof(double) * 16 * (size_t)(m->ndraw ? m->ndraw : 1));
    int* main_joint = malloc(sizeof(int) * (size_t)(m->ndraw ? m->ndraw : 1));
    double* count = calloc((size_t)(nj ? nj : 1), sizeof(double));
    if (!sk->world || !sk->parent || !sk->at || !sk->middle || !sk->has_mid || !rest || !draw || !main_joint || !count) goto fail;
    h_rest_values(m, rest);
    h_worlds(m, rest, sk->world);
    for (int j = 0; m->rest_d && j < nj; j++) {
        const double* v = m->rest_d + j * 9;
        M4 local;
        h_local(v, v + 3, v + 6, local);
        const int parent = m->joints[j].parent;
        if (parent >= 0) h_mul4(sk->world + parent * 16, local, sk->world + j * 16); else memcpy(sk->world + j * 16, local, sizeof local);
    }
    for (int d = 0; d < m->ndraw; d++) {
        double* dm = draw + d * 16;
        memset(dm, 0, sizeof(M4));
        const HrDraw* dr = &m->draws[d];
        for (int p = 0; p < dr->nparts; p++) {
            const HrPart* part = &dr->parts[p];
            M4 pm;
            if (part->inverse && m->joints[part->joint].has_ib) h_mul4(sk->world + part->joint * 16, m->joints[part->joint].ib, pm);
            else memcpy(pm, sk->world + part->joint * 16, sizeof pm);
            for (int e = 0; e < 16; e++) dm[e] += pm[e] * part->weight;
        }
        main_joint[d] = -1;
        if (dr->nparts) {
            const HrPart* best = &dr->parts[0];
            for (int p = 1; p < dr->nparts; p++) if (dr->parts[p].weight > best->weight) best = &dr->parts[p];
            main_joint[d] = best->joint;
        }
    }
    double lo[3] = { INFINITY, INFINITY, INFINITY }, hi[3] = { -INFINITY, -INFINITY, -INFINITY };
    for (int pass = 0; pass < 2; pass++) {
        for (int s = 0; s < m->nshape; s++) {
            const HrShape* sh = &m->shapes[s];
            for (int i = 0; i < sh->n; i++) {
                const int d = sh->draw[i];
                if (d >= m->ndraw || main_joint[d] < 0) continue;
                const double* e = draw + d * 16;
                const double x = sh->pos[i * 3], y = sh->pos[i * 3 + 1], z = sh->pos[i * 3 + 2];
                const V3 at = { e[0] * x + e[4] * y + e[8] * z + e[12], e[1] * x + e[5] * y + e[9] * z + e[13], e[2] * x + e[6] * y + e[10] * z + e[14] };
                if (!pass) { for (int k = 0; k < 3; k++) { lo[k] = fmin(lo[k], at[k]); hi[k] = fmax(hi[k], at[k]); } }
                else {
                    const double height = hi[1] - lo[1] ? hi[1] - lo[1] : 1;
                    const V3 centre = { (lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2 };
                    double* sum = sk->middle + main_joint[d] * 3;
                    for (int k = 0; k < 3; k++) sum[k] += (at[k] - centre[k]) / height;
                    count[main_joint[d]]++;
                }
            }
        }
        if (!pass) sk->height = hi[1] - lo[1] ? hi[1] - lo[1] : 1;
    }
    {
        const V3 centre = { (lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2 };
        for (int j = 0; j < nj; j++) {
            sk->parent[j] = m->joints[j].parent;
            const double* w = sk->world + j * 16;
            for (int k = 0; k < 3; k++) sk->at[j * 3 + k] = (w[12 + k] - centre[k]) / sk->height;
            sk->has_mid[j] = count[j] > 0;
            if (count[j] > 0) for (int k = 0; k < 3; k++) sk->middle[j * 3 + k] /= count[j];
        }
    }
    free(rest); free(draw); free(main_joint); free(count);
    return 1;
fail:
    free(rest); free(draw); free(main_joint); free(count);
    sk_free(sk);
    return 0;
}

static void ancestry(const Sk* sk, int j, IL* out) { out->n = 0; for (int k = j; k >= 0; k = sk->parent[k]) il_push(out, k); }
/* The joints from `from` (not included) down to `to` */
static void path_down(const Sk* sk, int from, int to, IL* out)
{
    IL up; ancestry(sk, to, &up);
    const int i = il_index(&up, from);
    out->n = 0;
    if (i < 0) { il_push(out, to); return; }
    for (int k = i - 1; k >= 0; k--) il_push(out, up.v[k]);
}
static int common_ancestor(const Sk* sk, int a, int b)
{
    IL up, other; ancestry(sk, a, &up); ancestry(sk, b, &other);
    for (int i = 0; i < other.n; i++) if (il_index(&up, other.v[i]) >= 0) return other.v[i];
    return 0;
}

typedef struct { int hips, chest; IL root, legs[2], arms[2], spine; } Limbs;

/* The chains of a skeleton: hips, root (hips' ancestors, hips first), legs, arms, spine, chest: each limb a list of joints from the
 * body outwards. The chest is the joint of the spine the arms hang from (the higher, when they hang from two), -1 when they hang
 * from none above the hips. 0 with why for a model that doesn't stand on two feet. */
static int limbs_of(const Sk* sk, Limbs* L, char* why, size_t ws)
{
    memset(L, 0, sizeof *L);
    IL skinned = {0};
    for (int j = 0; j < sk->nj; j++) if (sk->has_mid[j]) il_push(&skinned, j);
    IL side[2] = {{0}};   /* [0] the joints at -x, [1] +x */
    for (int i = 0; i < skinned.n; i++) {
        const double x = sk->middle[skinned.v[i] * 3];
        if (x < 0) il_push(&side[0], skinned.v[i]); else if (x > 0) il_push(&side[1], skinned.v[i]);
    }
    int feet[2];
    for (int s = 0; s < 2; s++) {
        feet[s] = -1;
        for (int i = 0; i < side[s].n; i++) {
            const int j = side[s].v[i];
            if (feet[s] < 0 || -sk->middle[j * 3 + 1] > -sk->middle[feet[s] * 3 + 1]) feet[s] = j;
        }
    }
    if (feet[0] < 0 || feet[1] < 0) {
        snprintf(why, ws, "This model doesn't stand on two feet: the game's moves are put on a character by its legs, and no leg with the mesh on it was found on each side of its body.");
        return 0;
    }
    L->hips = common_ancestor(sk, feet[0], feet[1]);
    IL on_legs = {0};
    for (int s = 0; s < 2; s++) { path_down(sk, L->hips, feet[s], &L->legs[s]); for (int i = 0; i < L->legs[s].n; i++) il_push(&on_legs, L->legs[s].v[i]); }
    int head = -1;
    for (int i = 0; i < skinned.n; i++) {
        const int j = skinned.v[i];
        if (il_index(&on_legs, j) >= 0) continue;
        if (head < 0 || sk->middle[j * 3 + 1] > sk->middle[head * 3 + 1]) head = j;
    }
    if (head < 0) { snprintf(why, ws, "This model has no head."); return 0; }
    path_down(sk, L->hips, head, &L->spine);
    IL on_spine = {0};
    il_push(&on_spine, L->hips);
    for (int i = 0; i < L->spine.n; i++) il_push(&on_spine, L->spine.v[i]);
    L->chest = -1;
    ancestry(sk, L->hips, &L->root);
    for (int s = 0; s < 2; s++) {
        int hand = -1;
        for (int i = 0; i < side[s].n; i++) {
            const int j = side[s].v[i];
            if (il_index(&on_legs, j) >= 0 || il_index(&on_spine, j) >= 0) continue;
            if (hand < 0 || fabs(sk->middle[j * 3]) > fabs(sk->middle[hand * 3])) hand = j;
        }
        L->arms[s].n = 0;
        if (hand < 0) continue;
        IL up; ancestry(sk, hand, &up);
        int shoulder = -1;
        for (int i = 0; i < up.n && shoulder < 0; i++) if (il_index(&on_spine, up.v[i]) >= 0) shoulder = up.v[i];
        if (shoulder < 0) { il_push(&L->arms[s], hand); continue; }
        if (il_index(&L->spine, shoulder) > il_index(&L->spine, L->chest)) L->chest = shoulder;
        path_down(sk, shoulder, hand, &L->arms[s]);
    }
    return 1;
}

typedef struct {
    int* map; int* next; int* source_next;   /* the hero's joint -> Wes's; the chains' next joints, the hero's and Wes's (-1: none) */
    int hips; double scale;
    double *source_rest, *target_rest, *source_at, *target_at;   /* not owned: the skeletons' */
} Match;

typedef struct { const Sk *ss, *ts; const Limbs *sl, *tl; Match* mt; int pinned_t, pinned_s; } Matcher;
static double m_dist(const Matcher* c, int s, int t) { return v_dist(c->ss->at + s * 3, c->ts->at + t * 3); }

/* One chain of the hero's (t) with a chain of Wes's (s): each joint of it to the nearest joint of Wes's chain; the spare joints of
 * Wes's chain (with none of the hero's) to the hero's joints before the one on his */
static void m_pair(Matcher* c, const IL* t_chain, const IL* s_chain, int before)
{
    Match* mt = c->mt;
    if (!t_chain->n || !s_chain->n) return;
    for (int i = 0; i < t_chain->n; i++) {
        const int j = t_chain->v[i];
        if (j == c->pinned_t) mt->map[j] = c->pinned_s;
        else {
            IL open = {0};
            for (int k = 0; k < s_chain->n; k++) if (s_chain->v[k] != c->pinned_s) il_push(&open, s_chain->v[k]);
            int best = open.n ? open.v[0] : s_chain->v[0];
            for (int k = 0; k < open.n; k++) if (m_dist(c, open.v[k], j) <= m_dist(c, best, j) + 1e-6) best = open.v[k];
            mt->map[j] = best;
        }
        if (i + 1 < t_chain->n) mt->next[j] = t_chain->v[i + 1];
    }
    int free_ = il_index(s_chain, before) + 1;   /* Wes's joints from here on have none of the hero's before this run */
    for (int start = 0, end; start < t_chain->n; start = end) {
        const int s = mt->map[t_chain->v[start]], previous = free_;
        for (end = start + 1; end < t_chain->n && mt->map[t_chain->v[end]] == s; end++);
        free_ = il_index(s_chain, s) + 1;
        /* (on Wes's last joint, the hero's chain runs on past his, a foot's ankle into its toe: they all turn as his last) */
        if (free_ == s_chain->n) continue;
        int pivot = -1;
        for (int i = start; i < end && pivot < 0; i++) if (t_chain->v[i] == c->pinned_t) pivot = t_chain->v[i];
        if (pivot < 0) {
            pivot = t_chain->v[start];
            for (int i = start + 1; i < end; i++) if (m_dist(c, s, t_chain->v[i]) <= m_dist(c, s, pivot) + 1e-6) pivot = t_chain->v[i];
        }
        IL spare; il_slice(s_chain, previous, free_ - 1, &spare);
        int pivot_at = 0;
        for (int i = start; i < end; i++) if (t_chain->v[i] == pivot) { pivot_at = i - start; break; }
        for (int i = start + pivot_at - 1; i >= start; i--) {
            const int j = t_chain->v[i];
            if (v_dist(c->ts->at + j * 3, c->ts->at + pivot * 3) <= 1e-4) continue;
            mt->map[j] = spare.n ? spare.v[--spare.n] : -1;
        }
    }
    for (int i = 0; i + 1 < s_chain->n; i++) mt->source_next[s_chain->v[i]] = s_chain->v[i + 1];
}

static void il_with(const IL* tail, int head, IL* out) { out->n = 0; il_push(out, head); for (int i = 0; i < tail->n; i++) il_push(out, tail->v[i]); }

static int match_joints(const HrModel* source, const HrModel* target, Sk* ss, Sk* ts, Match* mt, char* why, size_t ws)
{
    Limbs sl, tl;
    memset(mt, 0, sizeof *mt);
    if (!sk_of(source, ss)) { snprintf(why, ws, "out of memory"); return 0; }
    if (!sk_of(target, ts)) { sk_free(ss); snprintf(why, ws, "out of memory"); return 0; }
    if (!limbs_of(ss, &sl, why, ws) || !limbs_of(ts, &tl, why, ws)) { sk_free(ss); sk_free(ts); return 0; }
    mt->map = malloc(sizeof(int) * (size_t)(target->nj ? target->nj : 1)); mt->next = malloc(sizeof(int) * (size_t)(target->nj ? target->nj : 1));
    mt->source_next = malloc(sizeof(int) * (size_t)(source->nj ? source->nj : 1));
    if (!mt->map || !mt->next || !mt->source_next) { free(mt->map); free(mt->next); free(mt->source_next); sk_free(ss); sk_free(ts); snprintf(why, ws, "out of memory"); return 0; }
    for (int j = 0; j < target->nj; j++) mt->map[j] = mt->next[j] = -1;
    for (int j = 0; j < source->nj; j++) mt->source_next[j] = -1;
    Matcher c = { ss, ts, &sl, &tl, mt, tl.hips, sl.hips };
    /* The hips stay his hips (each leg's chain starts there, and would give them the leg's root), and no other joint of the hero's
     * turns as his hips: Wes's hips joint sits on the ground between his feet, nearer a toe than his ankle is, and a toe on it turned
     * the foot in. */
    for (int i = 0; i < tl.root.n; i++) mt->map[tl.root.v[i]] = sl.root.v[i < sl.root.n - 1 ? i : sl.root.n - 1];
    IL a, b, t_rest, s_rest;
    if (tl.chest >= 0 && sl.chest >= 0) {
        const int t = il_index(&tl.spine, tl.chest) + 1, s = il_index(&sl.spine, sl.chest) + 1;
        IL head_t, head_s;
        il_slice(&tl.spine, 0, t, &head_t); il_slice(&sl.spine, 0, s, &head_s);
        il_with(&head_t, tl.hips, &a); il_with(&head_s, sl.hips, &b);
        m_pair(&c, &a, &b, -1);
        il_slice(&tl.spine, t, tl.spine.n, &t_rest); il_slice(&sl.spine, s - 1, sl.spine.n, &s_rest);
        m_pair(&c, &t_rest, &s_rest, mt->map[tl.chest]);
        if (t < tl.spine.n) mt->next[tl.chest] = tl.spine.v[t];
    } else {
        il_with(&tl.spine, tl.hips, &a); il_with(&sl.spine, sl.hips, &b);
        m_pair(&c, &a, &b, -1);
    }
    for (int i = 0; i < 2; i++) { il_with(&tl.legs[i], tl.hips, &a); il_with(&sl.legs[i], sl.hips, &b); m_pair(&c, &a, &b, -1); }
    for (int i = 0; i < 2; i++) m_pair(&c, &tl.arms[i], &sl.arms[i], -1);
    /* the hips point up the spine, on both (each leg's chain started there too) */
    mt->next[tl.hips] = tl.spine.n ? tl.spine.v[0] : -1;
    if (sl.spine.n) mt->source_next[sl.hips] = sl.spine.v[0];
    mt->hips = tl.hips; mt->scale = ts->height / ss->height;
    mt->source_rest = ss->world; mt->target_rest = ts->world; mt->source_at = ss->at; mt->target_at = ts->at;
    return 1;
}
static void match_free(Match* mt) { free(mt->map); free(mt->next); free(mt->source_next); memset(mt, 0, sizeof *mt); }

/* ------------------------------------------------------------------ the animation (hero-retarget.js retarget) */

static int apart(const double* at, int a, int b) { return v_dist(at + a * 3, at + b * 3) > 1e-4; }

/* the next joint of the hero's chain that has one of Wes's (skipping those with none), or -1 */
static int step_target(const Match* mt, int k) { int m = mt->next[k]; while (m >= 0 && mt->map[m] < 0) m = mt->next[m]; return m; }
/* The first joint on from `from` along `chain_next` (the hero's chain: step_target, Wes's: its next) that sits somewhere else (a thigh is two joints in one place) */
static int onward(const Match* mt, int from, int source, const double* at)
{
    int guard = 0, k = source ? mt->source_next[from] : step_target(mt, from);
    while (k >= 0 && !apart(at, from, k) && guard++ < 4096) k = source ? mt->source_next[k] : step_target(mt, k);
    return k;
}

/* Wes's clip (`clip`: frames x source joints x 9, hsd-model.js parseClip's, with its limbs set) for the target's skeleton: frames x target joints x 9 */
static float* h_retarget(const HrModel* source, const float* clip, int frames, const HrModel* target, const Match* mt)
{
    const int nt = target->nj, ns = source->nj;
    const int* map = mt->map;
    M3* rest_turn = malloc(sizeof(M3) * (size_t)(nt ? nt : 1));
    M3* source_rest_rot = malloc(sizeof(M3) * (size_t)(ns ? ns : 1));
    M3* target_rest_rot = malloc(sizeof(M3) * (size_t)(nt ? nt : 1));
    M3* turned = malloc(sizeof(M3) * (size_t)(nt ? nt : 1));
    V3* placed = malloc(sizeof(V3) * (size_t)(nt ? nt : 1));
    double* source_world = malloc(sizeof(double) * 16 * (size_t)(ns ? ns : 1));
    float* rest = malloc(sizeof(float) * 9 * (size_t)(nt ? nt : 1));
    float* values = malloc(sizeof(float) * (size_t)(frames > 0 ? frames : 1) * (size_t)(nt ? nt : 1) * 9);
    if (!rest_turn || !source_rest_rot || !target_rest_rot || !turned || !placed || !source_world || !rest || !values) {
        free(rest_turn); free(source_rest_rot); free(target_rest_rot); free(turned); free(placed); free(source_world); free(rest); free(values);
        return NULL;
    }
    /* At rest, each chain joint of the hero turned to point along its joint of Wes's: the hero in Wes's rest pose. A joint points at the
     * next of its chain that sits somewhere else (a thigh is two joints in one place); a chain's last joint turns as the one before it. */
    for (int j = 0; j < nt; j++) {
        memcpy(rest_turn[j], IDENTITY3, sizeof(M3));
        if (map[j] < 0) continue;
        const int s = map[j], n = onward(mt, j, 0, mt->target_at);
        int sn = -1;
        if (n >= 0) {
            /* Wes's joint for the hero's next one, or along Wes's own chain when both are on the same joint of his */
            sn = map[n] != s && apart(mt->source_at, s, map[n]) ? map[n] : onward(mt, s, 1, mt->source_at);
        }
        if (n >= 0 && sn >= 0) {
            V3 a, b, d1, d2;
            v_sub(mt->target_at + n * 3, mt->target_at + j * 3, d1); v_norm(d1, a);
            v_sub(mt->source_at + sn * 3, mt->source_at + s * 3, d2); v_norm(d2, b);
            h_turn_between(a, b, rest_turn[j]);
        } else if (target->joints[j].parent >= 0 && map[target->joints[j].parent] >= 0) memcpy(rest_turn[j], rest_turn[target->joints[j].parent], sizeof(M3));
    }
    for (int j = 0; j < ns; j++) h_rot_of(mt->source_rest + j * 16, source_rest_rot[j]);
    for (int j = 0; j < nt; j++) h_rot_of(mt->target_rest + j * 16, target_rest_rot[j]);
    h_rest_values(target, rest);
    for (int frame = 0; frame < frames; frame++) {
        h_worlds(source, clip + (size_t)frame * ns * 9, source_world);
        const size_t o = (size_t)frame * nt * 9;
        for (int j = 0; j < nt; j++) {
            const HrJoint* joint = &target->joints[j];
            const int s = map[j], parent = joint->parent;
            const double* parent_rot = parent >= 0 ? turned[parent] : IDENTITY3;
            V3 zero = { 0, 0, 0 };
            const double* parent_at = parent >= 0 ? placed[parent] : zero;
            V3 rest_local = { rest[j * 9 + 3], rest[j * 9 + 4], rest[j * 9 + 5] }, translation = { rest[j * 9 + 6], rest[j * 9 + 7], rest[j * 9 + 8] };
            M3 local, world;
            const V3 unit_scale = { 1, 1, 1 };
            if (s < 0) {
                /* On no chain: as at rest, on its parent */
                M4 lm; h_local(unit_scale, rest_local, zero, lm);
                h_rot_of(lm, local);
                h_mul3(parent_rot, local, world);
            } else {
                /* How Wes's joint turned from rest, in the world, applied to the hero's joint as it would stand in Wes's rest */
                M3 delta, t, srt, inner;
                h_rot_of(source_world + s * 16, t);
                h_tr3(source_rest_rot[s], srt);
                h_mul3(t, srt, delta);
                h_mul3(rest_turn[j], target_rest_rot[j], inner);
                h_mul3(delta, inner, world);
                h_tr3(parent_rot, t);
                h_mul3(t, world, local);
            }
            V3 parent_scale = { 1, 1, 1 };
            if (parent >= 0) for (int k = 0; k < 3; k++) parent_scale[k] = target->joints[parent].v[k];
            V3 at;
            if (j == mt->hips && s >= 0) {
                V3 moved = { source_world[s * 16 + 12] - mt->source_rest[s * 16 + 12], source_world[s * 16 + 13] - mt->source_rest[s * 16 + 13],
                    source_world[s * 16 + 14] - mt->source_rest[s * 16 + 14] };
                at[0] = mt->target_rest[j * 16 + 12] + moved[0] * mt->scale; at[1] = mt->target_rest[j * 16 + 13] + moved[1] * mt->scale; at[2] = mt->target_rest[j * 16 + 14] + moved[2] * mt->scale;
                M3 t; V3 d, r;
                h_tr3(parent_rot, t);
                v_sub(at, parent_at, d);
                h_apply3(t, d, r);
                for (int k = 0; k < 3; k++) translation[k] = r[k] / (parent_scale[k] ? parent_scale[k] : 1);
            } else {
                V3 scaled_t = { translation[0] * parent_scale[0], translation[1] * parent_scale[1], translation[2] * parent_scale[2] }, offset;
                h_apply3(parent_rot, scaled_t, offset);
                v_add(parent_at, offset, at);
            }
            memcpy(turned[j], world, sizeof(M3));
            memcpy(placed[j], at, sizeof(V3));
            /* A joint whose turn can't be worked out (it never should) stays as at rest, rather than vanishing */
            V3 rotation;
            if (s < 0) memcpy(rotation, rest_local, sizeof rotation); else h_euler(local, rotation);
            int ok = 1;
            for (int k = 0; k < 3; k++) ok &= isfinite(rotation[k]) && isfinite(translation[k]);
            for (int k = 0; k < 3; k++) {
                values[o + j * 9 + k] = rest[j * 9 + k];
                values[o + j * 9 + 3 + k] = (float)(ok ? rotation[k] : rest_local[k]);
                values[o + j * 9 + 6 + k] = ok ? (float)translation[k] : rest[j * 9 + 6 + k];
            }
            if (!ok) {
                M4 lm; h_local(unit_scale, rest_local, zero, lm);
                M3 r; h_rot_of(lm, r);
                h_mul3(parent_rot, r, turned[j]);
                memcpy(placed[j], parent_at, sizeof(V3));
            }
        }
    }
    free(rest_turn); free(source_rest_rot); free(target_rest_rot); free(turned); free(placed); free(source_world); free(rest);
    return values;
}

float* hr_retarget_clip(const HrModel* src, const float* clip, int frames, const HrModel* hero, char* why, size_t ws)
{
    HrModel source, target;
    Sk ss, ts;
    Match mt;
    float *moved = NULL, *wes = NULL;
    memset(&source, 0, sizeof source); memset(&target, 0, sizeof target);
    /* Both models matched and moved as the game draws them: their bent limbs' joints (and Wes's pinned pelvis) set to where the game
     * puts them, at rest and in Wes's clip, since a bent limb's own values aren't what's seen without them */
    if (!h_as_drawn(src, &source) || !h_as_drawn(hero, &target)) { snprintf(why, ws, "out of memory"); goto done; }
    if (!match_joints(&source, &target, &ss, &ts, &mt, why, ws)) goto done;
    wes = malloc(sizeof(float) * (size_t)frames * (size_t)src->nj * 9);
    if (!wes) { snprintf(why, ws, "out of memory"); goto matched; }
    memcpy(wes, clip, sizeof(float) * (size_t)frames * (size_t)src->nj * 9);
    if (!h_limbs_set(src, wes, frames, 1)) { snprintf(why, ws, "out of memory"); goto matched; }
    moved = h_retarget(&source, wes, frames, &target, &mt);
    if (!moved) { snprintf(why, ws, "out of memory"); goto matched; }
    /* then the hero's own limb targets put where the moved limbs end, so the game's way of bending them bends them there */
    if (!h_targets(hero, moved, frames, mt.map)) { free(moved); moved = NULL; snprintf(why, ws, "out of memory"); }
matched:
    match_free(&mt); sk_free(&ss); sk_free(&ts);
done:
    free(wes); free(source.joints); free(target.joints);
    return moved;
}

/* ------------------------------------------------------------------ on the disc */

static const char* WES = "wes";
static int hero_index(const char* id)
{
    for (int i = 0; i < COLO_HERO_COLOR_HERO_COUNT; i++) if (!strcmp(colo_hero_colors[i].id, id)) return i;
    return -1;
}
static unsigned char* model_pkx(DexDisc* d, const ColoHeroColorModel* model, size_t* n, char* why, size_t ws)
{
    if (!model->file[0]) { snprintf(why, ws, "this hero has no model on this disc"); return NULL; }
    return dexdisc_model_pkx(d, model->file, model->entry, model->has_entry, n, why, ws);
}

/* Wes's battle model's slots, read once for each game's disc */
static int wes_slots(DexDisc* d, int xd, int out[16])
{
    static int known[2], slots[2][16];
    if (!known[xd]) {
        char why[200] = "";
        size_t n = 0;
        const int wes = hero_index(WES);
        unsigned char* pkx = wes >= 0 ? model_pkx(d, &colo_hero_battle[wes][xd], &n, why, sizeof why) : NULL;
        for (int s = 0; s < 16; s++) slots[xd][s] = -1;
        if (pkx) { dexhsd_slots_of(pkx, n, slots[xd]); known[xd] = 1; }
        free(pkx);
    }
    memcpy(out, slots[xd], sizeof(int) * 16);
    return known[xd];
}

void heroretarget_slots(DexDisc* d, int xd, int hero, int out[16])
{
    int own[16], wes[16];
    xd = xd != 0;
    for (int s = 0; s < 16; s++) { own[s] = wes[s] = -1; out[s] = 0; }
    if (!d || hero < 0 || hero >= COLO_HERO_COLOR_HERO_COUNT) return;
    char why[200] = "";
    size_t n = 0;
    unsigned char* pkx = model_pkx(d, &colo_hero_battle[hero][xd], &n, why, sizeof why);
    if (pkx) { dexhsd_slots_of(pkx, n, own); free(pkx); }
    const int has_wes = strcmp(colo_hero_colors[hero].id, WES) && wes_slots(d, xd, wes);
    for (int s = 0; s < 16; s++) out[s] = own[s] >= 0 ? 1 : has_wes && wes[s] >= 0 ? 2 : 0;
}

/* What a hero's motion is: the hero's own model's pkx, and (when Wes's is moved over) the model and clip it comes from; `own` the clip
 * the hero's own model plays instead. 0 with why. */
typedef struct { unsigned char *hero, *src; size_t hn, sn; int clip, own; } Plan;
static void plan_free(Plan* p) { free(p->hero); free(p->src); memset(p, 0, sizeof *p); }
static int plan_of(DexDisc* d, int xd, int hero, int slot, Plan* p, char* why, size_t ws)
{
    memset(p, 0, sizeof *p);
    p->clip = p->own = -1;
    if (!d || hero < 0 || hero >= COLO_HERO_COLOR_HERO_COUNT || slot == -1 || slot > 15 || slot < -3) { snprintf(why, ws, "the hero model can't be selected"); return 0; }
    p->hero = model_pkx(d, &colo_hero_battle[hero][xd], &p->hn, why, ws);
    if (!p->hero) return 0;
    if (slot <= -2) {
        /* walking and running: the field hero's standing model's clips (hero-colors.js MOTIONS' field) */
        p->clip = colo_hero_field_clip[xd][-2 - slot];
        p->src = model_pkx(d, &colo_hero_source_stand[xd], &p->sn, why, ws);
        if (!p->src) { plan_free(p); return 0; }
        return 1;
    }
    int own[16], wes[16];
    for (int s = 0; s < 16; s++) own[s] = wes[s] = -1;
    dexhsd_slots_of(p->hero, p->hn, own);
    if (own[slot] >= 0) { p->own = own[slot]; return 1; }
    if (!strcmp(colo_hero_colors[hero].id, WES) || !wes_slots(d, xd, wes) || wes[slot] < 0) { snprintf(why, ws, "this hero has no such motion"); plan_free(p); return 0; }
    p->clip = wes[slot];
    const int wi = hero_index(WES);
    p->src = wi >= 0 ? model_pkx(d, &colo_hero_battle[wi][xd], &p->sn, why, ws) : NULL;
    if (!p->src) { plan_free(p); return 0; }
    return 1;
}

float* heroretarget_values(DexDisc* d, int xd, int hero, int slot, int* frames, char* why, size_t ws)
{
    Plan p;
    xd = xd != 0;
    if (!plan_of(d, xd, hero, slot, &p, why, ws)) return NULL;
    float* values = NULL;
    if (p.own >= 0) snprintf(why, ws, "this hero plays its own clip");
    else values = dexhsd_retargeted_values(p.hero, p.hn, p.src, p.sn, p.clip, frames, why, ws);
    plan_free(&p);
    return values;
}

unsigned char* heroretarget_model(DexDisc* d, int xd, int hero, int slot, size_t* size, char* why, size_t ws)
{
    Plan p;
    xd = xd != 0;
    if (!plan_of(d, xd, hero, slot, &p, why, ws)) return NULL;
    unsigned char* payload = NULL;
    if (p.own >= 0) {   /* the hero's own clip */
        const int before = dexhsd_force_clip;
        dexhsd_force_clip = p.own;
        payload = dexhsd_payload(p.hero, p.hn, size, why, ws);
        dexhsd_force_clip = before;
    } else {
        int frames = 0;
        float* values = dexhsd_retargeted_values(p.hero, p.hn, p.src, p.sn, p.clip, &frames, why, ws);
        if (values) payload = dexhsd_payload_with_values(p.hero, p.hn, values, frames, size, why, ws);
        free(values);
    }
    plan_free(&p);
    return payload;
}

/* ------------------------------------------------------------------ one step at a time (dexhr.h: herofiles.c) */
int hr_as_drawn(const HrModel* m, HrModel* out) { return h_as_drawn(m, out); }
int hr_limbs_set(const HrModel* m, float* values, int frames, int pins) { return h_limbs_set(m, values, frames, pins); }
struct HrPair { Sk ss, ts; Match mt; const HrModel *source, *target; };
HrPair* hr_match(const HrModel* source, const HrModel* target, char* why, size_t ws)
{
    HrPair* p = calloc(1, sizeof *p);
    if (!p) { snprintf(why, ws, "out of memory"); return NULL; }
    if (!match_joints(source, target, &p->ss, &p->ts, &p->mt, why, ws)) { free(p); return NULL; }
    p->source = source; p->target = target;
    return p;
}
void hr_match_free(HrPair* p)
{
    if (!p) return;
    match_free(&p->mt); sk_free(&p->ss); sk_free(&p->ts); free(p);
}
int hr_match_map(const HrPair* p, int t) { return p->mt.map[t]; }
const double* hr_match_source_at(const HrPair* p, int s) { return p->ss.at + s * 3; }
const double* hr_match_target_at(const HrPair* p, int t) { return p->ts.at + t * 3; }
double hr_match_target_height(const HrPair* p)
{
    double lo = INFINITY, hi = -INFINITY;
    for (int j = 0; j < p->ts.nj; j++) { lo = fmin(lo, p->ts.world[j * 16 + 13]); hi = fmax(hi, p->ts.world[j * 16 + 13]); }
    return hi - lo;
}
float* hr_match_retarget(const HrPair* p, const float* clip, int frames) { return h_retarget(p->source, clip, frames, p->target, &p->mt); }
int hr_stands(const HrModel* m, char* why, size_t ws)
{
    Sk sk;
    Limbs limbs;
    if (!sk_of(m, &sk)) { snprintf(why, ws, "out of memory"); return 0; }
    const int ok = limbs_of(&sk, &limbs, why, ws);
    sk_free(&sk);
    return ok;
}
int hr_hips(const HrModel* m)
{
    Sk sk;
    Limbs limbs;
    char why[64];
    if (!sk_of(m, &sk)) return -1;
    const int hips = limbs_of(&sk, &limbs, why, sizeof why) ? limbs.hips : -1;
    sk_free(&sk);
    return hips;
}
int hr_skeleton(const HrModel* m, HrLimbs* out, double* height, char* why, size_t ws)
{
    Sk sk;
    Limbs* l = malloc(sizeof *l);
    if (!l || !sk_of(m, &sk)) { free(l); snprintf(why, ws, "out of memory"); return 0; }
    const int ok = limbs_of(&sk, l, why, ws);
    if (ok) {
#define LIST(to_, from_) do { (to_).n = (from_).n; memcpy((to_).v, (from_).v, sizeof(int) * (size_t)(from_).n); } while (0)
        out->hips = l->hips; out->chest = l->chest;
        LIST(out->root, l->root); LIST(out->spine, l->spine);
        for (int i = 0; i < 2; i++) { LIST(out->legs[i], l->legs[i]); LIST(out->arms[i], l->arms[i]); }
#undef LIST
        *height = sk.height;
    }
    sk_free(&sk); free(l);
    return ok;
}
void hr_match_set_map(HrPair* p, int t, int s) { p->mt.map[t] = s; }
void hr_match_set_scale(HrPair* p, double scale) { p->mt.scale = scale; }
int hr_posed(const HrModel* m, const float* values, double* out) { return h_posed(m, values, out); }
int hr_targets(const HrModel* m, float* values, int frames, const int* map) { return h_targets(m, values, frames, map); }
