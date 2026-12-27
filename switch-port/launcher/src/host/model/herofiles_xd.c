/* XD's files of an imported character, in C: the parts of the PC launcher's src/hero-field.js (rigFor, fieldClip,
 * buildFieldModel) and src/hero-snag.js (buildSnagModel, xdOf) that imported-hero.js buildXdModels uses
 * (launcher/test/glbimport-test.sh compares the files with the PC's, byte for byte). The sums are done in the PC's order. */
#include "herofiles_int.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ small matrices, column-major */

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
static void apply_point(const double* m, const double* v, double* o)
{
    const double x = v[0], y = v[1], z = v[2];
    for (int k = 0; k < 3; k++) o[k] = m[k] * x + m[4 + k] * y + m[8 + k] * z + m[12 + k];
}
static void sub3(const double* a, const double* b, double* o) { for (int k = 0; k < 3; k++) o[k] = a[k] - b[k]; }
static void add3(const double* a, const double* b, double* o) { for (int k = 0; k < 3; k++) o[k] = a[k] + b[k]; }
static void scale3(const double* a, double s, double* o) { for (int k = 0; k < 3; k++) o[k] = a[k] * s; }
static double dot3(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross3(const double* a, const double* b, double* o)
{
    const double r[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    memcpy(o, r, sizeof r);
}
static double len3(const double* a) { return js_hypot3(a[0], a[1], a[2]); }
static void unit3(const double* a, double* o) { double l = len3(a); if (l == 0 || l != l) l = 1; scale3(a, 1 / l, o); }          /* hero-field.js */
static void snag_unit(const double* a, double* o) { scale3(a, sqrt(1 / (1e-10 + dot3(a, a))), o); }                              /* hero-snag.js */
static void rotation_of(const double* m, double* out)
{
    for (int c = 0; c < 3; c++) {
        double l = js_hypot3(m[c * 4], m[c * 4 + 1], m[c * 4 + 2]);
        if (l == 0 || l != l) l = 1;
        for (int r = 0; r < 3; r++) out[c * 3 + r] = m[c * 4 + r] / l;
    }
}
static void mul3(const double* a, const double* b, double* out)
{
    double o[9];
    for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) o[c * 3 + r] = a[r] * b[c * 3] + a[3 + r] * b[c * 3 + 1] + a[6 + r] * b[c * 3 + 2];
    memcpy(out, o, sizeof o);
}
static void transpose3(const double* m, double* out)
{
    const double o[9] = {m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8]};
    memcpy(out, o, sizeof o);
}
static void apply3(const double* m, const double* v, double* o)
{
    const double x = v[0], y = v[1], z = v[2];
    for (int k = 0; k < 3; k++) o[k] = m[k] * x + m[3 + k] * y + m[6 + k] * z;
}
static void euler_of(const double* r, double* out)
{
    const double sy = fmax(-1, fmin(1, -r[2]));
    if (fabs(sy) < 0.99999) { out[0] = atan2(r[5], r[8]); out[1] = asin(sy); out[2] = atan2(r[1], r[0]); }
    else { out[0] = atan2(-r[7], r[4]); out[1] = asin(sy); out[2] = 0; }
}
static void local_of(const float* v, double* m)
{
    const double s[3] = {v[0], v[1], v[2]}, r[3] = {v[3], v[4], v[5]}, t[3] = {v[6], v[7], v[8]};
    joint_local(s, r, t, m);
}
static void turn_about(const double* axis, double angle, double* out)
{
    const double x = axis[0], y = axis[1], z = axis[2], c = cos(angle), s = sin(angle), t = 1 - c;
    const double o[9] = {t * x * x + c, t * x * y + s * z, t * x * z - s * y, t * x * y - s * z, t * y * y + c, t * y * z + s * x, t * x * z + s * y, t * y * z - s * x, t * z * z + c};
    memcpy(out, o, sizeof o);
}
static void turn_between(const double* from, const double* to, double* out)
{
    double axis[3];
    cross3(from, to, axis);
    const double s = len3(axis), c = dot3(from, to);
    if (s < 1e-9) {
        if (c > 0) { const double one[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; memcpy(out, one, sizeof one); return; }
        const double x[3] = {1, 0, 0}, y[3] = {0, 1, 0};
        double other[3];
        cross3(from, fabs(from[0]) < 0.9 ? x : y, other);
        unit3(other, other);
        turn_about(other, PI, out);
        return;
    }
    scale3(axis, 1 / s, axis);
    turn_about(axis, atan2(s, c), out);
}

/* hero-field.js setWorldTurn: joint j's rotation on a frame so its turn in the model's space is `world` */
void hf_set_world_turn(const HrModel* m, float* frame, const M4* posed, int j, const double* world);
void hf_set_world_turn(const HrModel* m, float* frame, const M4* posed, int j, const double* world)
{
    const int parent = m->joints[j].parent;
    double local[9], e[3];
    memcpy(local, world, sizeof local);
    if (parent >= 0) {
        double r[9];
        rotation_of(posed[parent], r);
        transpose3(r, r);
        mul3(r, world, local);
    }
    euler_of(local, e);
    for (int k = 0; k < 3; k++) frame[j * 9 + 3 + k] = (float)e[k];
}

void hf_world_of(const HrModel* m, double (*out)[16])
{
    for (int j = 0; j < m->nj; j++) {
        double local[16];
        if (m->rest_d) joint_local(m->rest_d + j * 9, m->rest_d + j * 9 + 3, m->rest_d + j * 9 + 6, local);
        else local_of(m->joints[j].v, local);
        const int p = m->joints[j].parent;
        if (p >= 0) mul4(out[p], local, out[j]); else memcpy(out[j], local, sizeof local);
    }
}

/* ------------------------------------------------------------------ hero-field.js: the limbs matched place by place */

typedef struct { int n, start[520], len[520], j[520]; } Groups;
/* a chain's joints by place, from the body outwards */
static void place_groups(const M4* world, const int* chain, int n, double height, Groups* g)
{
    g->n = 0;
    int at = 0;
    for (int i = 0; i < n && at < 520; i++) {
        const int j = chain[i];
        if (g->n) {
            double d[3];
            sub3(world[j] + 12, world[g->j[g->start[g->n - 1]]] + 12, d);
            if (len3(d) < height * 1e-3) { g->j[at++] = j; g->len[g->n - 1]++; continue; }
        }
        g->start[g->n] = at; g->len[g->n] = 1; g->n++;
        g->j[at++] = j;
    }
}
/* a leg's joints by place, from the hips down; 0: not a thigh, knee and ankle */
static int leg_groups(const M4* world, int hips, const HrList* chain, double height, Groups* g)
{
    int with[520], n = 0;
    with[n++] = hips;
    for (int i = 0; i < chain->n && n < 520; i++) with[n++] = chain->v[i];
    place_groups(world, with, n, height, g);
    if (g->n > 3 && g->len[0] == 1 && g->j[g->start[0]] == hips) {
        memmove(g->start, g->start + 1, sizeof(int) * (size_t)(g->n - 1));
        memmove(g->len, g->len + 1, sizeof(int) * (size_t)(g->n - 1));
        g->n--;
    }
    return g->n >= 3;
}
static int group_last(const Groups* g, int k) { return g->j[g->start[k] + g->len[k] - 1]; }
/* two chains matched place by place; `skip` left out of both (the hips) */
static void match_places(HrPair* pair, const Groups* mine, const Groups* his, int skip)
{
    int hk[520], nh = 0, k = 0;
    for (int i = 0; i < his->n; i++) {
        int any = 0;
        for (int q = 0; q < his->len[i]; q++) any |= his->j[his->start[i] + q] != skip;
        if (any) hk[nh++] = i;
    }
    for (int i = 0; i < mine->n; i++) {
        int group[520], ng = 0, at[520], na = 0;
        for (int q = 0; q < mine->len[i]; q++) if (mine->j[mine->start[i] + q] != skip) group[ng++] = mine->j[mine->start[i] + q];
        if (!ng) continue;
        if (!nh) return;
        const int h = hk[k < nh - 1 ? k : nh - 1];
        k++;
        for (int q = 0; q < his->len[h]; q++) if (his->j[his->start[h] + q] != skip) at[na++] = his->j[his->start[h] + q];
        for (int n = 0; n < ng; n++) { const int from = na - ng + n; hr_match_set_map(pair, group[n], at[from > 0 ? from : 0]); }
    }
}
/* hero-field.js torsoOf: the chest (the joint both arms hang from), and the joints up the spine from it */
typedef struct { int chest, neck, head, at; } Torso;
static int torso_of(const HrModel* m, const HrLimbs* l, Torso* t)
{
    if (!l->spine.n) return 0;
    int chest = -1;
    for (int i = 0; i < 2 && chest < 0; i++) {
        if (!l->arms[i].n) continue;
        const int root = m->joints[l->arms[i].v[0]].parent;
        for (int k = 0; k < l->spine.n; k++) if (l->spine.v[k] == root) { chest = root; break; }
    }
    if (chest < 0) chest = l->spine.v[0];
    int at = 0;
    while (at < l->spine.n - 1 && l->spine.v[at] != chest) at++;
    t->chest = chest; t->at = at;
    t->neck = l->spine.v[at + 1 < l->spine.n ? at + 1 : l->spine.n - 1];
    t->head = l->spine.v[at + 2 < l->spine.n ? at + 2 : l->spine.n - 1];
    return 1;
}
/* hero-field.js feetOf: each leg's foot vertices in the ankle's own frame at rest, and the ground */
static int feet_of(const HrModel* m, const M4* world, const HrLimbs* limbs, double height, const HfLeg* legs, HfFeet* out)
{
    M4* draw = calloc((size_t)m->ndraw + 1, sizeof(M4));
    int* joint = malloc(sizeof(int) * ((size_t)m->ndraw + 1));
    Groups* g = malloc(sizeof *g);
    uint8_t* in = malloc((size_t)m->nj + 1);
    int ok = 0, total = 0;
    if (!draw || !joint || !g || !in) goto done;
    for (int d = 0; d < m->ndraw; d++) {
        const HrDraw* dr = &m->draws[d];
        joint[d] = -1;
        double best = 0;
        for (int p = 0; p < dr->nparts; p++) {
            const HrPart* part = &dr->parts[p];
            double pm[16];
            if (part->inverse && m->joints[part->joint].has_ib) mul4(world[part->joint], m->joints[part->joint].ib, pm);
            else memcpy(pm, world[part->joint], sizeof pm);
            for (int e = 0; e < 16; e++) draw[d][e] += pm[e] * part->weight;
            if (joint[d] < 0 || part->weight > best) { joint[d] = part->joint; best = part->weight; }
        }
    }
    for (int s = 0; s < m->nshape; s++) total += m->shapes[s].n;
    out->ground = INFINITY;
    for (int i = 0; i < 2; i++) if (!(out->v[i] = malloc(sizeof(double) * 3 * ((size_t)total + 1)))) goto done;
    for (int i = 0; i < 2; i++) {
        if (!leg_groups(world, limbs->hips, &limbs->legs[i], height, g)) goto done;
        memset(in, 0, (size_t)m->nj);
        for (int k = 2; k < g->n; k++) for (int q = 0; q < g->len[k]; q++) in[g->j[g->start[k] + q]] = 1;
        double undo[16];
        invert_affine(world[legs[i].ankle], undo);
        out->n[i] = 0;
        for (int s = 0; s < m->nshape; s++) {
            const HrShape* sh = &m->shapes[s];
            for (int v = 0; v < sh->n; v++) {
                const int d = sh->draw[v];
                if (d >= m->ndraw || joint[d] < 0) continue;
                const double p[3] = {sh->pos[v * 3], sh->pos[v * 3 + 1], sh->pos[v * 3 + 2]};
                double at[3];
                apply_point(draw[d], p, at);
                if (at[1] < out->ground) out->ground = at[1];
                if (in[joint[d]]) apply_point(undo, at, out->v[i] + out->n[i]++ * 3);
            }
        }
    }
    ok = 1;
done:
    free(draw); free(joint); free(g); free(in);
    return ok;
}

void hf_rig_free(HfRig* r)
{
    hr_match_free(r->pair);
    for (int i = 0; i < 2; i++) { free(r->m_feet.v[i]); free(r->h_feet.v[i]); }
    free(r->at_rest); free(r->m_rest_turns); free(r->h_rest_turns);
    memset(r, 0, sizeof *r);
}

static int by_int(const void* a, const void* b) { return *(const int*)a - *(const int*)b; }

int hf_rig_for(const HrModel* michael, const HrModel* hero, HfRig* r, char* why, size_t ws)
{
    typedef struct { HrLimbs ml, hl; Groups a, b; } Work;
    Work* w = calloc(1, sizeof *w);
    M4* mw = malloc(sizeof(M4) * ((size_t)michael->nj + 1)), *hw = malloc(sizeof(M4) * ((size_t)hero->nj + 1));
    double mheight = 0, hheight = 0;
    int ok = 0;
    memset(r, 0, sizeof *r);
    snprintf(why, ws, "out of memory");
    if (!w || !mw || !hw) goto done;
    if (!(r->pair = hr_match(michael, hero, why, ws))) goto done;
    if (!hr_skeleton(michael, &w->ml, &mheight, why, ws) || !hr_skeleton(hero, &w->hl, &hheight, why, ws)) goto done;
    hf_world_of(michael, mw); hf_world_of(hero, hw);
    Torso mt, ht;
    snprintf(why, ws, "this model has no spine the game's moves can be put on");
    if (!torso_of(michael, &w->ml, &mt) || !torso_of(hero, &w->hl, &ht)) goto done;
    for (int i = 0; i < w->hl.spine.n; i++) hr_match_set_map(r->pair, w->hl.spine.v[i], i <= ht.at ? mt.chest : i == ht.at + 1 ? mt.neck : mt.head);
    /* matchLimbs */
    const int hips = w->hl.hips;
    hr_match_set_map(r->pair, hips, w->ml.hips);
    snprintf(why, ws, "A hero's leg isn't a thigh, knee and ankle.");
    for (int i = 0; i < 2; i++) {
        /* (legOf: the places of the leg without the hips joint) */
        if (!leg_groups(hw, hips, &w->hl.legs[i], hheight, &w->a) || !leg_groups(mw, w->ml.hips, &w->ml.legs[i], mheight, &w->b)) goto done;
        Groups* a = &w->a, *b = &w->b;
        int hk[520], nh = 0, k = 0;
        for (int q = 0; q < b->n; q++) {
            int any = 0;
            for (int z = 0; z < b->len[q]; z++) any |= b->j[b->start[q] + z] != w->ml.hips;
            if (any) hk[nh++] = q;
        }
        for (int q = 0; q < a->n; q++) {
            int group[520], ng = 0, at[520], na = 0;
            for (int z = 0; z < a->len[q]; z++) if (a->j[a->start[q] + z] != hips) group[ng++] = a->j[a->start[q] + z];
            if (!ng || !nh) continue;
            const int h = hk[k < nh - 1 ? k : nh - 1];
            k++;
            for (int z = 0; z < b->len[h]; z++) if (b->j[b->start[h] + z] != w->ml.hips) at[na++] = b->j[b->start[h] + z];
            for (int n = 0; n < ng; n++) { const int from = na - ng + n; hr_match_set_map(r->pair, group[n], at[from > 0 ? from : 0]); }
        }
    }
    for (int i = 0; i < 2; i++) if (w->hl.arms[i].n && w->ml.arms[i].n) {
        place_groups(hw, w->hl.arms[i].v, w->hl.arms[i].n, hheight, &w->a);
        place_groups(mw, w->ml.arms[i].v, w->ml.arms[i].n, mheight, &w->b);
        match_places(r->pair, &w->a, &w->b, -1);
    }
    /* legJoints */
    for (int i = 0; i < 2; i++) {
        if (!leg_groups(mw, w->ml.hips, &w->ml.legs[i], mheight, &w->a)) goto done;
        r->m_legs[i] = (HfLeg){group_last(&w->a, 0), group_last(&w->a, 1), group_last(&w->a, 2)};
        if (!leg_groups(hw, hips, &w->hl.legs[i], hheight, &w->a)) goto done;
        r->h_legs[i] = (HfLeg){group_last(&w->a, 0), group_last(&w->a, 1), group_last(&w->a, 2)};
    }
#define DROP(at_, leg_) ((at_)[(leg_).thigh][13] - (at_)[(leg_).ankle][13])
    r->leg_scale = (DROP(hw, r->h_legs[0]) + DROP(hw, r->h_legs[1])) / (DROP(mw, r->m_legs[0]) + DROP(mw, r->m_legs[1]));
    snprintf(why, ws, "A hero's legs don't match Michael's.");
    if (!(r->leg_scale > 0.2 && r->leg_scale < 5)) goto done;
    hr_match_set_scale(r->pair, r->leg_scale);
    r->hips = hips; r->neck = ht.head; r->chest = ht.chest;
    r->height = hheight; r->m_height = mheight;
    for (int k = 0; k < 3; k++) {
        r->hero_centre[k] = (hw[r->h_legs[0].thigh][12 + k] + hw[r->h_legs[1].thigh][12 + k]) * 0.5;
        r->michael_centre[k] = (mw[r->m_legs[0].thigh][12 + k] + mw[r->m_legs[1].thigh][12 + k]) * 0.5;
    }
    double inverse[16];
    invert_affine(hw[hips], inverse);
    apply_point(inverse, r->hero_centre, r->centre_local);
    for (int i = 0; i < 2; i++) {
        memcpy(r->m_ankles[i], mw[r->m_legs[i].ankle] + 12, sizeof r->m_ankles[i]);
        r->h_ankles[i][0] = hw[r->h_legs[i].ankle][12];
        r->h_ankles[i][1] = hw[r->h_legs[i].ankle][13];
        r->h_ankles[i][2] = r->hero_centre[2] + (mw[r->m_legs[i].ankle][14] - r->michael_centre[2]) * r->leg_scale;
        double d[3], turn[9];
        const double front[3] = {0, 0, 1};
        sub3(hw[r->h_legs[i].knee] + 12, hw[r->h_legs[i].thigh] + 12, d); r->a[i] = len3(d);
        sub3(hw[r->h_legs[i].ankle] + 12, hw[r->h_legs[i].knee] + 12, d); r->b[i] = len3(d);
        rotation_of(hw[r->h_legs[i].thigh], turn);
        transpose3(turn, turn);
        apply3(turn, front, r->fronts[i]);
        sub3(mw[r->m_legs[i].knee] + 12, mw[r->m_legs[i].thigh] + 12, d); r->m_thighs[i] = len3(d);
    }
    snprintf(why, ws, "out of memory");
    if (!feet_of(michael, mw, &w->ml, mheight, r->m_legs, &r->m_feet) || !feet_of(hero, hw, &w->hl, hheight, r->h_legs, &r->h_feet)) goto done;
    if (!(r->at_rest = malloc(sizeof(int) * (1 + 512 + 2 * 520)))) goto done;
    {
        int n = 0;
#define AT_REST(j_) do { const int q_ = (j_); if (hr_match_map(r->pair, q_) >= 0 && n < 1 + 512 + 2 * 520) r->at_rest[n++] = q_; } while (0)
        AT_REST(hips);
        for (int i = 0; i < w->hl.spine.n; i++) AT_REST(w->hl.spine.v[i]);
        for (int i = 0; i < 2; i++) {
            if (!leg_groups(hw, hips, &w->hl.legs[i], hheight, &w->a)) goto done;
            for (int k = 2; k < w->a.n; k++) for (int q = 0; q < w->a.len[k]; q++) AT_REST(w->a.j[w->a.start[k] + q]);
        }
        qsort(r->at_rest, (size_t)n, sizeof(int), by_int);
        r->n_at_rest = n;
    }
    r->m_rest_turns = malloc(sizeof(double) * 9 * ((size_t)michael->nj + 1));
    r->h_rest_turns = malloc(sizeof(double) * 9 * ((size_t)hero->nj + 1));
    if (!r->m_rest_turns || !r->h_rest_turns) goto done;
    for (int j = 0; j < michael->nj; j++) { rotation_of(mw[j], r->m_rest_turns + j * 9); transpose3(r->m_rest_turns + j * 9, r->m_rest_turns + j * 9); }
    for (int j = 0; j < hero->nj; j++) rotation_of(hw[j], r->h_rest_turns + j * 9);
    ok = 1;
done:
    free(w); free(mw); free(hw);
    if (!ok) hf_rig_free(r);
    return ok;
}

/* ------------------------------------------------------------------ hero-field.js fieldClip */

static double lowest(const double* m, const double* sole, int n, int vector)
{
    double low = INFINITY;
    for (int i = 0; i < n; i++) {
        double o[3];
        const double* v = sole + i * 3;
        if (vector) o[1] = m[1] * v[0] + m[5] * v[1] + m[9] * v[2]; else apply_point(m, v, o);
        if (o[1] < low) low = o[1];
    }
    return low;
}
static double soft_reach(double distance, double a, double b)
{
    const double most = a + b, soft = most * 0.97, least = fabs(a - b) + 1e-4 * most;
    if (distance <= soft) return least > distance ? least : distance;
    return soft + (most - soft) * tanh((distance - soft) / (most - soft)) * (1 - 1e-4);
}

float* hf_field_clip(const HrModel* michael, const HrModel* hero, const HfRig* r, const float* clip, int frames)
{
    const int count = hero->nj, mc = michael->nj;
    float* values = hr_match_retarget(r->pair, clip, frames);
    M4* mw = malloc(sizeof(M4) * ((size_t)mc + 1)), *hw = malloc(sizeof(M4) * ((size_t)count + 1));
    double* turns = malloc(sizeof(double) * 9 * ((size_t)count + 1));
    uint8_t* own = calloc((size_t)count + 1, 1);
    if (!values || !mw || !hw || !turns || !own) { free(values); values = NULL; goto done; }
    for (int i = 0; i < r->n_at_rest; i++) own[r->at_rest[i]] = 1;
    const int hips_parent = hero->joints[r->hips].parent;
    for (int f = 0; f < frames; f++) {
        float* v = values + (size_t)f * count * 9;
        worlds(michael, clip + (size_t)f * mc * 9, mw);
        worlds(hero, v, hw);
        for (int j = 0; j < count; j++) rotation_of(hw[j], turns + j * 9);
        for (int i = 0; i < r->n_at_rest; i++) {
            const int j = r->at_rest[i], s = hr_match_map(r->pair, j);
            double t[9];
            rotation_of(mw[s], t);
            mul3(t, r->m_rest_turns + s * 9, t);
            mul3(t, r->h_rest_turns + j * 9, turns + j * 9);
        }
        for (int j = 0; j < count; j++) {
            const int parent = hero->joints[j].parent;
            if (!own[j] && !(hr_match_map(r->pair, j) >= 0 && parent >= 0 && own[parent])) continue;
            hf_set_world_turn(hero, v, hw, j, turns + j * 9);
            worlds(hero, v, hw);
        }
        /* the hips: their middle where Michael's is, scaled from rest */
        double centre[3], place[3], offset[3];
        for (int k = 0; k < 3; k++) {
            const double middle = (mw[r->m_legs[0].thigh][12 + k] + mw[r->m_legs[1].thigh][12 + k]) * 0.5;
            centre[k] = r->hero_centre[k] + (middle - r->michael_centre[k]) * r->leg_scale;
        }
        {
            const double* m = hw[r->hips];
            const double x = r->centre_local[0], y = r->centre_local[1], z = r->centre_local[2];
            for (int k = 0; k < 3; k++) offset[k] = m[k] * x + m[4 + k] * y + m[8 + k] * z;
        }
        sub3(centre, offset, place);
        if (hips_parent >= 0) {
            double inverse[16];
            invert_affine(hw[hips_parent], inverse);
            apply_point(inverse, place, place);
        }
        for (int k = 0; k < 3; k++) v[r->hips * 9 + 6 + k] = (float)place[k];
        worlds(hero, v, hw);
        /* each leg bent to put its ankle where Michael's is, scaled from rest */
        for (int i = 0; i < 2; i++) {
            const HfLeg leg = r->h_legs[i], his_leg = r->m_legs[i];
            double goal[3], d[3];
            sub3(mw[his_leg.ankle] + 12, r->m_ankles[i], d);
            scale3(d, r->leg_scale, d);
            add3(r->h_ankles[i], d, goal);
            if (r->h_feet.n[i] && r->m_feet.n[i]) {
                const double lift = fmax(0, lowest(mw[his_leg.ankle], r->m_feet.v[i], r->m_feet.n[i], 0) - r->m_feet.ground);
                const double near = 1 - fmin(1, fmax(0, (lift / r->m_height - 0.005) / 0.01));
                const double planted = r->h_feet.ground + lift * r->leg_scale - lowest(hw[leg.ankle], r->h_feet.v[i], r->h_feet.n[i], 1);
                goal[1] += (planted - goal[1]) * near * near * (3 - 2 * near);
            }
            double hip[3], knee0[3], toward[3], u[3], m_hip[3], m_line[3], m_knee[3], his[3], front[3], pole[3], knee[3], ankle[3], turn[9], t[3];
            memcpy(hip, hw[leg.thigh] + 12, sizeof hip);
            memcpy(knee0, hw[leg.knee] + 12, sizeof knee0);
            const double a = r->a[i], b = r->b[i];
            sub3(goal, hip, toward);
            const double reach_ = soft_reach(len3(toward), a, b);
            unit3(toward, u);
#define PERPENDICULAR(v_, o_) do { double s_[3]; scale3(u, dot3((v_), u), s_); sub3((v_), s_, (o_)); } while (0)
            memcpy(m_hip, mw[his_leg.thigh] + 12, sizeof m_hip);
            sub3(mw[his_leg.ankle] + 12, m_hip, t); unit3(t, m_line);
            sub3(mw[his_leg.knee] + 12, m_hip, m_knee);
            scale3(m_line, dot3(m_knee, m_line), t); sub3(m_knee, t, his);
            rotation_of(hw[leg.thigh], turn);
            apply3(turn, r->fronts[i], t);
            PERPENDICULAR(t, front); unit3(front, front);
            PERPENDICULAR(his, pole); scale3(pole, 1 / r->m_thighs[i], pole);
            scale3(front, 0.05, t); add3(pole, t, pole);
            if (len3(pole) < 1e-6) { sub3(knee0, hip, t); PERPENDICULAR(t, pole); }
            unit3(pole, pole);
            const double cosine = fmax(-1, fmin(1, (a * a + reach_ * reach_ - b * b) / (2 * a * reach_)));
            double cu[3], sp[3];
            scale3(u, cosine, cu); scale3(pole, sqrt(1 - cosine * cosine), sp); add3(cu, sp, t); scale3(t, a, t); add3(hip, t, knee);
            scale3(u, reach_, t); add3(hip, t, ankle);
            double ankle_turn[9], swing[9], from[3], to[3];
            rotation_of(hw[leg.ankle], ankle_turn);
            sub3(knee0, hip, from); unit3(from, from); sub3(knee, hip, to); unit3(to, to);
            turn_between(from, to, swing);
            rotation_of(hw[leg.thigh], turn); mul3(swing, turn, turn);
            hf_set_world_turn(hero, v, hw, leg.thigh, turn);
            worlds(hero, v, hw);
            sub3(hw[leg.ankle] + 12, hw[leg.knee] + 12, from); unit3(from, from); sub3(ankle, knee, to); unit3(to, to);
            turn_between(from, to, swing);
            rotation_of(hw[leg.knee], turn); mul3(swing, turn, turn);
            hf_set_world_turn(hero, v, hw, leg.knee, turn);
            worlds(hero, v, hw);
            hf_set_world_turn(hero, v, hw, leg.ankle, ankle_turn);
            worlds(hero, v, hw);
        }
    }
done:
    free(mw); free(hw); free(turns); free(own);
    return values;
}

void hf_moved_channels(const OutClip* clips, int nclips, const float* rest, int njoints, uint16_t* keyed)
{
    for (int i = 0; i < nclips; i++) {
        const OutClip* clip = &clips[i];
        for (int f = 0; clip->values && f < clip->samples; f++) for (int j = 1; j < njoints; j++) for (int channel = 3; channel < 9; channel++) {
            const double value = clip->values[((size_t)f * njoints + j) * 9 + channel], at = rest[j * 9 + channel];
            if (fabs(value - at) > 1e-6) keyed[j] |= channel < 6 ? 0x38 : 0x1c0;
        }
    }
}

/* hero-field.js rigEdits, as rig_apply takes them: 1 a leg made plain joints, 2 a pin taken off */
void hf_rig_edits(const uint8_t* dat, size_t n, const HrPair* pair, int njoints, uint8_t* rig);
void hf_rig_edits(const uint8_t* dat, size_t n, const HrPair* pair, int njoints, uint8_t* rig)
{
    Dat t;
    uint32_t* joints = malloc(4 * (size_t)njoints + 4 + 4 * 4096);
    memset(rig, 0, (size_t)njoints);
    if (joints && dat_read(&t, dat, n)) {
        const uint32_t set = scene_set(&t);
        const int found = set ? joint_offsets(&t, dat_pointer(&t, set), joints, 0, 0) : 0;
        for (int j = 0; j < found && j < njoints; j++) {
            if (dat_u32(&t, joints[j] + 4) & 0x600000u) rig[j] = 1;
            else if (dat_pointer(&t, joints[j] + 0x3c) && hr_match_map(pair, j) >= 0) rig[j] = 2;
        }
        dat_free(&t);
    }
    free(joints);
}

/* ------------------------------------------------------------------ hero-field.js buildFieldModel */

#define CLIP_SLOTS 155
#define MORE 6
typedef struct { DexHr* body, *longer; Slot* slots; HfRig rig; int made; } Source;

/* `model` (a pkx): the character's; people[0] rinto_0000, then his other field models; own: the character's animations */
static uint8_t* build_field_model(const uint8_t* model, size_t nm, uint8_t* const* people, const uint32_t* np, const Own* own, int nown,
                                  int* neck, int* chest, double* leg_scale, size_t* size, char* why, size_t ws)
{
    Source src[1 + MORE];
    memset(src, 0, sizeof src);
    DexHr* hero = NULL;
    OutClip* clips = NULL;
    float* rest = NULL;
    uint16_t* keyed = NULL;
    uint8_t* rig = NULL, *result = NULL;
    int from[CLIP_SLOTS], used[1 + MORE] = {1};   /* (rinto_0000 gives the rig) */
    const size_t nd = dat_of(model, nm);
    if (!nd || !(hero = dexhsd_hr_open(model, nm, why, ws))) goto done;
    const HrModel* h = dexhsd_hr_model(hero);
    const int nj = h->nj;
    for (int k = 0; k <= MORE; k++) {
        int n = 0;
        src[k].slots = clip_slots(people[k], np[k], &n, NULL);
        snprintf(why, ws, "Michael's field model isn't as expected.");
        if (!src[k].slots || n != CLIP_SLOTS) goto done;
    }
    for (int i = 0; i < CLIP_SLOTS; i++) {
        from[i] = -1;
        for (int k = 0; k <= MORE && from[i] < 0; k++) if (src[k].slots[i].used) from[i] = k;
        if (from[i] >= 0) used[from[i]] = 1;
    }
    /* only a model a clip comes from is fitted */
    for (int k = 0; k <= MORE; k++) {
        if (!used[k]) continue;
        uint8_t* pkx = as_pkx(people[k], np[k]), *longer = malloc(np[k]), *longer_pkx = NULL;
        int n = 0;
        Slot* again = NULL;
        if (longer) { memcpy(longer, people[k], np[k]); again = clip_slots(people[k], np[k], &n, longer); longer_pkx = as_pkx(longer, np[k]); }
        snprintf(why, ws, "out of memory");
        if (pkx && again && longer_pkx) {
            src[k].body = dexhsd_hr_open(pkx, PKX_HEADER + np[k], why, ws);
            src[k].longer = src[k].body ? dexhsd_hr_open(longer_pkx, PKX_HEADER + np[k], why, ws) : NULL;
        }
        free(pkx); free(longer); free(longer_pkx); free(again);
        if (!src[k].body || !src[k].longer || !hf_rig_for(dexhsd_hr_model(src[k].body), h, &src[k].rig, why, ws)) goto done;
        src[k].made = 1;
    }
    snprintf(why, ws, "out of memory");
    rest = rest_values(h);
    clips = calloc(CLIP_SLOTS, sizeof *clips);
    keyed = calloc((size_t)nj + 1, sizeof *keyed);
    rig = malloc((size_t)nj + 1);
    if (!rest || !clips || !keyed || !rig) goto done;
    for (int i = 0; i < CLIP_SLOTS; i++) {
        const int k = from[i];
        if (k < 0) continue;
        const Slot* slot = &src[k].slots[i];
        OutClip* clip = &clips[i];
        clip->flags = slot->flags;
        const Own* mine = NULL;
        for (int q = 0; q < nown; q++) if (own[q].slot == i) mine = &own[q];
        if (mine) {
            const size_t count = (size_t)mine->frames * (size_t)nj * 9;
            if (!(clip->values = malloc(sizeof(float) * count))) goto done;
            memcpy(clip->values, mine->values, sizeof(float) * count);
            steady_turns(clip->values, mine->frames, rest, nj);
            clip->samples = mine->frames;
            clip->end = mine->frames == (int)ceilf(slot->end) + 1 ? slot->end : (float)(mine->frames - 1);
            continue;
        }
        int frames = 0;
        float* his = dexhsd_hr_clip(src[k].longer, i, &frames);
        const HrModel* body = dexhsd_hr_model(src[k].body);
        if (!his || !hr_limbs_set(body, his, frames, 0) || frames != (int)ceilf(slot->end) + 1) {
            free(his);
            snprintf(why, ws, "Michael's field model isn't as expected.");
            goto done;
        }
        clip->values = hf_field_clip(body, h, &src[k].rig, his, frames);
        free(his);
        if (!clip->values) goto done;
        steady_turns(clip->values, frames, rest, nj);
        clip->samples = frames; clip->end = slot->end;
    }
    hf_moved_channels(clips, CLIP_SLOTS, rest, nj, keyed);
    const double tolerances[3] = {1e-4, PI / 3600, src[0].rig.height * 1e-4};
    hf_rig_edits(model + PKX_HEADER, nd, src[0].rig.pair, nj, rig);
    result = field_dat(model + PKX_HEADER, nd, clips, CLIP_SLOTS, nj, keyed, tolerances, rig, size);
    if (!result) snprintf(why, ws, "the character's field model can't be made");
    *neck = src[0].rig.neck; *chest = src[0].rig.chest; *leg_scale = src[0].rig.leg_scale;
done:
    for (int k = 0; k <= MORE; k++) {
        if (src[k].made) hf_rig_free(&src[k].rig);
        dexhsd_hr_close(src[k].body); dexhsd_hr_close(src[k].longer); free(src[k].slots);
    }
    for (int i = 0; clips && i < CLIP_SLOTS; i++) free(clips[i].values);
    free(clips); free(rest); free(keyed); free(rig); dexhsd_hr_close(hero);
    return result;
}

/* ------------------------------------------------------------------ hero-snag.js */

#define X_HEAD 0x84
#define MOTIONS 8
#define SLOT_MOTIONS 0x8c
#define BALL 6
#define THROWN_BALL 7
#define SECONDS 60

typedef struct { int count; size_t model_at, size; } XdLayout;
static int xd_layout(const uint8_t* p, size_t n, XdLayout* l)
{
    if (n < X_HEAD) return 0;
    const uint32_t count = rd(p + 0x10);
    if (count > 32) return 0;
    l->count = (int)count;
    l->model_at = align32(X_HEAD + (size_t)count * SLOT) + align32(rd(p + 8));
    l->size = rd(p);
    return l->model_at <= n && l->size <= n - l->model_at;
}
/* a slot's first motion in use: its animation, or -1 (the caller has checked the slot is there) */
static int slot_clip(const uint8_t* p, int slot)
{
    const size_t at = X_HEAD + (size_t)slot * SLOT;
    const uint32_t n = rd(p + at + 4) < MOTIONS ? rd(p + at + 4) : MOTIONS;
    for (uint32_t k = 0; k < n; k++) if (rd(p + at + SLOT_MOTIONS + k * 8)) return (int)rd(p + at + SLOT_MOTIONS + k * 8 + 4);
    return -1;
}
static void slot_joints(const uint8_t* p, int slot, int* out)
{
    for (int k = 0; k < 16; k++) out[k] = (int32_t)rd(p + X_HEAD + (size_t)slot * SLOT + SLOT_JOINTS + k * 4);
}

/* hero-snag.js xdOf: Colosseum's pkx as XD's, as far as buildSnagModel reads one */
static uint8_t* xd_of(const uint8_t* p, size_t n, size_t* size)
{
    if (n < 0x40 || rd(p + 0x10) != 5) return NULL;
    const size_t dat = rd(p), gpt = rd(p + 4), count = rd(p + 8);
    if (count > 32 || dat > n || gpt > n) return NULL;
    const size_t slots = 0x40 + align32(dat) + align32(gpt);
    if (slots + count * SLOT > n) return NULL;
    const size_t head = align32(X_HEAD + count * SLOT);
    uint8_t* out = calloc(1, head + align32(gpt) + dat);
    if (!out) return NULL;
    wr(out, (uint32_t)dat); wr(out + 8, (uint32_t)gpt); wr(out + 0x10, (uint32_t)count);
    memcpy(out + 0x14, p + 0x0c, 4);
    for (size_t i = 0; i < count; i++) {
        const uint8_t* from = p + slots + i * SLOT;
        uint8_t* to = out + X_HEAD + i * SLOT;
        memcpy(to, from, SLOT);
        for (int t = 0; t < 4; t++) wrf(to + 0x10 + t * 4, (float)((double)rd(from + 0x10 + t * 4) / SECONDS));
        for (int k = 0; k < MOTIONS; k++) wr(to + SLOT_MOTIONS + k * 8, rd(from + SLOT_MOTIONS + k * 8) ? 0 : 1);
    }
    memcpy(out + head, p + 0x40 + align32(dat), gpt);
    memcpy(out + head + align32(gpt), p + 0x40, dat);
    *size = head + align32(gpt) + dat;
    return out;
}

static int refs_of(const HrModel* m, int j, unsigned type, int* out)
{
    int n = 0;
    for (int i = 0; i < m->joints[j].nrefs; i++) if (m->joints[j].ref_type[i] == type) out[n++] = m->joints[j].ref_joint[i];
    return n;
}

/* The joint's values (its own scale kept) that put it at `world` under its parent posed as `parent` (NULL: none) */
static void values_for(float* v, const double* parent, const double* world)
{
    double mine[16], turn[9], e[3];
    if (parent) { double inverse[16]; invert_affine(parent, inverse); mul4(inverse, world, mine); }
    else memcpy(mine, world, sizeof mine);
    for (int c = 0; c < 3; c++) {
        double l = js_hypot3(mine[c * 4], mine[c * 4 + 1], mine[c * 4 + 2]);
        if (l == 0 || l != l) l = 1;
        for (int r = 0; r < 3; r++) turn[c * 3 + r] = mine[c * 4 + r] / l;
    }
    euler_of(turn, e);
    for (int k = 0; k < 3; k++) { v[3 + k] = (float)e[k]; v[6 + k] = (float)mine[12 + k]; }
}
static void snag_turn_about(const double* axis, double angle, const double* v, double* o)
{
    double a[3];
    snag_unit(axis, a);
    const double x = a[0], y = a[1], z = a[2], c = cos(angle), s = sin(angle), t = 1 - c;
    const double r[3] = {(t * x * x + c) * v[0] + (t * x * y - s * z) * v[1] + (t * x * z + s * y) * v[2],
        (t * x * y + s * z) * v[0] + (t * y * y + c) * v[1] + (t * y * z - s * x) * v[2],
        (t * x * z - s * y) * v[0] + (t * y * z + s * x) * v[1] + (t * z * z + c) * v[2]};
    memcpy(o, r, sizeof r);
}

/* where a hero holds the ball, on a pose: the wrist's matrix applied to `offset`, or a joint's place */
typedef struct { int joint, offset_used; double offset[3]; } Held;
static void held_point(const M4* world, const Held* h, double* out)
{
    if (!h->offset_used) { memcpy(out, world[h->joint] + 12, sizeof(double) * 3); return; }
    apply_point(world[h->joint], h->offset, out);
}

/* hero-snag.js withHandAt: the arm's shoulder and elbow turned to bring `point` to the goals by the weights */
static int with_hand_at(const HrModel* m, float* values, int samples, const HrList* arm, const Held* point, const double* goals, double (*weight)(int))
{
    const int count = m->nj, turning[2] = {arm->v[2], arm->v[1]};
    M4* world = malloc(sizeof(M4) * ((size_t)count + 1));
    if (!world) return 0;
    for (int f = 0; f < samples; f++) {
        const double w = weight(f);
        if (!(w > 0)) continue;
        float* v = values + (size_t)f * count * 9;
        worlds(m, v, world);
        double p[3], goal[3], d[3];
        held_point(world, point, p);
        sub3(goals + f * 3, p, d); scale3(d, w, d); add3(p, d, goal);
        for (int pass = 0; pass < 8; pass++) for (int i = 0; i < 2; i++) {
            const int j = turning[i];
            double at[3], from[3], to[3], axis[3], now[3];
            memcpy(at, world[j] + 12, sizeof at);
            held_point(world, point, now);
            sub3(now, at, from); snag_unit(from, from);
            sub3(goal, at, to); snag_unit(to, to);
            cross3(from, to, axis);
            const double sine = len3(axis);
            if (sine < 1e-6) continue;
            const double angle = atan2(sine, dot3(from, to));
            double turned[16] = {0};
            for (int c = 0; c < 3; c++) snag_turn_about(axis, angle, world[j] + c * 4, turned + c * 4);
            memcpy(turned + 12, at, sizeof at);
            turned[15] = 1;
            const int parent = m->joints[j].parent;
            values_for(v + j * 9, parent >= 0 ? world[parent] : NULL, turned);
            worlds(m, v, world);
        }
    }
    free(world);
    return 1;
}

static double ease(double t) { return t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t); }
static double weigh_ready(int f) { return ease((double)f / 40); }
static double weigh_snag(int f) { return 1 - ease((double)(f - 80) / (100 - 80)); }
static double weigh_all(int f) { (void)f; return 1; }

static void turn_part(const double* m, double* o) { const double r[9] = {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]}; memcpy(o, r, sizeof r); }
static void turn_of_angles(const double* angles, double* out)
{
    static const double one[3] = {1, 1, 1}, zero[3] = {0, 0, 0};
    double m[16];
    joint_local(one, angles, zero, m);
    turn_part(m, out);
}
static double turn_apart(const double* a, const double* b)
{
    double t = 0;
    for (int k = 0; k < 9; k++) t += a[k] * b[k];
    return acos(fmax(-1, fmin(1, (t - 1) / 2)));
}

/* hero-snag.js fitToKeys: only the keyed channels move; each joint takes the turn and place that put it where the clip has it */
static float* fit_to_keys(const HrModel* m, const float* clip, int samples, const uint16_t* keyed, const uint8_t* pinned)
{
    const int count = m->nj;
    float* values = calloc((size_t)samples * (size_t)count + 1, 9 * sizeof(float));
    M4* wanted = malloc(sizeof(M4) * ((size_t)count + 1)), *actual = malloc(sizeof(M4) * ((size_t)count + 1));
    if (!values || !wanted || !actual) { free(values); values = NULL; goto done; }
    for (int f = 0; f < samples; f++) {
        const size_t o = (size_t)f * count * 9;
        for (int j = 0; j < count; j++) {
            const int parent = m->joints[j].parent;
            double local[16], under[16], want[9], out[9], rest[9];
            for (int k = 0; k < 9; k++) rest[k] = m->joints[j].v[k];
            local_of(clip + o + j * 9, local);
            if (parent >= 0) mul4(wanted[parent], local, wanted[j]); else memcpy(wanted[j], local, sizeof local);
            if (parent >= 0) { double inverse[16]; invert_affine(actual[parent], inverse); mul4(inverse, wanted[j], under); }
            else memcpy(under, wanted[j], sizeof under);
            turn_part(under, want);
            for (int k = 0; k < 9; k++) want[k] /= (rest[k / 3] == 0 || rest[k / 3] != rest[k / 3]) ? 1 : rest[k / 3];
            memcpy(out, rest, sizeof out);
            int axes[3], na = 0;
            for (int k = 0; k < 3; k++) if (keyed[j] >> (3 + k) & 1) axes[na++] = k;
            if (na == 3) euler_of(want, out + 3);
            else if (na) {
                double start[3], angles[3] = {rest[3], rest[4], rest[5]}, turn[9];
                euler_of(want, start);
                for (int i = 0; i < na; i++) angles[axes[i]] = start[axes[i]];
                double step = 0.5;
                for (int pass = 0; pass < 24; pass++, step *= 0.6) for (int i = 0; i < na; i++) {
                    const int k = axes[i];
                    turn_of_angles(angles, turn);
                    double best = turn_apart(turn, want);
                    for (int s = 0; s < 2; s++) {
                        double tried[3] = {angles[0], angles[1], angles[2]};
                        tried[k] += s ? step : -step;
                        turn_of_angles(tried, turn);
                        const double apart = turn_apart(turn, want);
                        if (apart < best) { best = apart; angles[k] = tried[k]; }
                    }
                }
                memcpy(out + 3, angles, sizeof angles);
            }
            for (int k = 0; k < 3; k++) if (keyed[j] >> (6 + k) & 1) out[6 + k] = under[12 + k];
            int finite = 1;
            for (int k = 0; k < 9; k++) finite &= isfinite(out[k]) != 0;
            if (!finite) memcpy(out, rest, sizeof out);
            for (int k = 0; k < 9; k++) values[o + j * 9 + k] = (float)out[k];
            local_of(values + o + j * 9, local);
            if (parent >= 0) mul4(actual[parent], local, actual[j]); else memcpy(actual[j], local, sizeof local);
            if (pinned[j]) { memcpy(actual[j] + 12, wanted[j] + 12, sizeof(double) * 3); actual[j][15] = 1; }
        }
    }
done:
    free(wanted); free(actual);
    return values;
}

/* hero-snag.js withBallJoint: one more joint after the hero's, the ball's, under the root */
static float* with_ball_joint(const HrModel* hero, const float* clip, int samples, const Held* held, const HrModel* michael,
                              const float* raw, int raw_frames, int m_ball, int flies)
{
    const int count = hero->nj, wide = count + 1, mc = michael->nj;
    float* values = calloc((size_t)samples * (size_t)wide + 1, 9 * sizeof(float)), *rest = calloc((size_t)wide + 1, 9 * sizeof(float));
    M4* world = malloc(sizeof(M4) * ((size_t)count + 1)), *mw = malloc(sizeof(M4) * ((size_t)mc + 1));
    int ok = 0, release = 0x7fffffff;
    if (!values || !rest || !world || !mw) goto done;
    if (flies) {
        worlds(michael, raw, mw);
        double still[3];
        memcpy(still, mw[m_ball] + 12, sizeof still);
        release = -1;
        for (int f = 1; f < raw_frames && release < 0; f++) {
            worlds(michael, raw + (size_t)f * mc * 9, mw);
            double d[3];
            sub3(mw[m_ball] + 12, still, d);
            if (len3(d) > 1e-3) release = f;
        }
        if (release < 0) goto done;
    }
    for (int f = 0; f < samples; f++) {
        float* out = values + (size_t)f * wide * 9;
        const float* from = clip + (size_t)f * count * 9;
        memcpy(out, from, sizeof(float) * (size_t)count * 9);
        worlds(hero, from, world);
        worlds(michael, raw + (size_t)(f < raw_frames - 1 ? f : raw_frames - 1) * mc * 9, mw);
        double place[3], m[16], inverse[16], mine[16], scale[3], turn[9], e[3];
        if (f < release) held_point(world, held, place); else memcpy(place, mw[m_ball] + 12, sizeof place);
        memcpy(m, mw[m_ball], sizeof m);
        memcpy(m + 12, place, sizeof place);
        m[15] = 1;
        invert_affine(world[0], inverse);
        mul4(inverse, m, mine);
        for (int c = 0; c < 3; c++) {
            scale[c] = js_hypot3(mine[c * 4], mine[c * 4 + 1], mine[c * 4 + 2]);
            if (scale[c] == 0 || scale[c] != scale[c]) scale[c] = 1;
            for (int k = 0; k < 3; k++) turn[c * 3 + k] = mine[c * 4 + k] / scale[c];
        }
        euler_of(turn, e);
        float* ball = out + count * 9;
        for (int k = 0; k < 3; k++) { ball[k] = (float)scale[k]; ball[3 + k] = (float)e[k]; ball[6 + k] = (float)mine[12 + k]; }
    }
    for (int j = 0; j < count; j++) memcpy(rest + j * 9, hero->joints[j].v, sizeof(float) * 9);
    rest[count * 9] = rest[count * 9 + 1] = rest[count * 9 + 2] = 1;
    steady_turns(values, samples, rest, wide);
    ok = 1;
done:
    free(rest); free(world); free(mw);
    if (!ok) { free(values); values = NULL; }
    return values;
}

/* hero-snag.js keyedChannels: the channels the hero's own clips key on each joint */
static void keyed_walk(const Dat* t, uint32_t anim, uint32_t joint, uint16_t* keyed, int count, int* next, int depth, int* budget)
{
    static const uint8_t TYPE[9] = {8, 9, 10, 1, 2, 3, 5, 6, 7};
    if (depth > 256) return;
    for (; anim && joint && --*budget > 0; anim = dat_pointer(t, anim + 4), joint = dat_pointer(t, joint + 0x0c)) {
        const int j = (*next)++;
        const uint32_t aobj = dat_pointer(t, anim + 8);
        if (aobj && j < count) for (uint32_t fobj = dat_pointer(t, aobj + 8); fobj && --*budget > 0; fobj = dat_pointer(t, fobj))
            for (int c = 0; c < 9; c++) if ((size_t)fobj + 0x0c < t->n && t->data[fobj + 0x0c] == TYPE[c]) keyed[j] |= 1u << c;
        keyed_walk(t, dat_pointer(t, anim), dat_pointer(t, joint + 8), keyed, count, next, depth + 1, budget);
    }
}
static int list_of(const Dat* t, uint32_t at, uint32_t* out, int most)
{
    int n = 0;
    for (uint32_t item; at && n < most && (item = dat_pointer(t, at + n * 4));) out[n++] = item;
    return n;
}
static void timing_walk(const Dat* t, uint32_t first, int* seen, uint32_t* flags, float* end, int depth, int* budget)
{
    if (depth > 256) return;
    for (uint32_t at = first; at && --*budget > 0; at = dat_pointer(t, at + 4)) {
        const uint32_t aobj = dat_pointer(t, at + 8);
        if (aobj && (size_t)aobj + 8 <= t->n) {
            if (!*seen) { *seen = 1; *flags = dat_u32(t, aobj); }
            const float e = rdf(t->data + aobj + 4);
            if (e > *end) *end = e;
        }
        timing_walk(t, dat_pointer(t, at), seen, flags, end, depth + 1, budget);
    }
}

typedef struct { const uint8_t* xd; size_t n; uint8_t* pkx; size_t npkx; DexHr* model; Dat dat; HfRig rig; int rigged; } From;
static void from_free(From* f)
{
    if (f->rigged) hf_rig_free(&f->rig);
    dexhsd_hr_close(f->model); free(f->pkx); dat_free(&f->dat);
    memset(f, 0, sizeof *f);
}
static int from_open(From* f, const uint8_t* xd, size_t n, const HrModel* hero, char* why, size_t ws)
{
    XdLayout l;
    memset(f, 0, sizeof *f);
    f->xd = xd; f->n = n;
    snprintf(why, ws, "A battle model file isn't as expected.");
    if (!(f->pkx = dexdisc_colosseum_pkx(xd, n, &f->npkx)) || !xd_layout(xd, n, &l) || l.count <= 7 || !dat_of(f->pkx, f->npkx)) return 0;
    if (!(f->model = dexhsd_hr_open(f->pkx, f->npkx, why, ws))) return 0;
    if (!dat_read(&f->dat, f->pkx + PKX_HEADER, dat_of(f->pkx, f->npkx))) return 0;
    if (!hf_rig_for(dexhsd_hr_model(f->model), hero, &f->rig, why, ws)) return 0;
    f->rigged = 1;
    return 1;
}

/* hero-snag.js buildSnagModel: the hero's XD battle model with Michael's snag clips in slots 6 and 7 and his Poke Ball
 * throw in slot 1, and the height `camera` the game films them by at its end */
static uint8_t* build_snag(const uint8_t* hero_xd, size_t nx, const uint8_t* snag_xd, size_t ns, const uint8_t* throw_xd, size_t nt, double camera,
                           size_t* size, char* why, size_t ws)
{
    XdLayout hl;
    uint8_t* hero_pkx = NULL, *result = NULL, *data = NULL, *model = NULL;
    size_t npkx = 0;
    DexHr* hero_hr = NULL;
    Dat dat = {{0}};
    From from[2];
    Added added = {0};
    uint16_t* own_keys = NULL, *snag_keys = NULL, *keyed = NULL;
    float* clips[3] = {0}, *rest = NULL;
    OutClip timing[3];
    HrLimbs* limbs = NULL;
    uint8_t* pinned = NULL;
    memset(from, 0, sizeof from);
    memset(timing, 0, sizeof timing);
    snprintf(why, ws, "A battle model file isn't as expected.");
    if (!xd_layout(hero_xd, nx, &hl) || hl.count <= 7) return NULL;
    if (!(camera > 0.5 && camera < 2.5)) { snprintf(why, ws, "A hero's height isn't as expected."); return NULL; }
    if (!(hero_pkx = dexdisc_colosseum_pkx(hero_xd, nx, &npkx)) || !dat_of(hero_pkx, npkx)) goto done;
    if (!(hero_hr = dexhsd_hr_open(hero_pkx, npkx, why, ws))) goto done;
    const HrModel* hero = dexhsd_hr_model(hero_hr);
    const int nj = hero->nj;
    snprintf(why, ws, "out of memory");
    if (!dat_read(&dat, hero_pkx + PKX_HEADER, dat_of(hero_pkx, npkx))) goto done;
    const uint32_t set = scene_set(&dat);
    own_keys = calloc((size_t)nj + 2, 2); snag_keys = calloc((size_t)nj + 2, 2); keyed = calloc((size_t)nj + 2, 2);
    limbs = calloc(1, sizeof *limbs);
    pinned = malloc((size_t)nj + 1);
    rest = rest_values(hero);
    if (!set || !own_keys || !snag_keys || !keyed || !limbs || !pinned || !rest) goto done;
    {
        uint32_t roots[512];
        const int nr = list_of(&dat, dat_pointer(&dat, set + 4), roots, 512);
        int budget = 2000000;
        for (int i = 0; i < nr; i++) {
            int next = 0;
            keyed_walk(&dat, roots[i], dat_pointer(&dat, set), own_keys, nj, &next, 0, &budget);
        }
        memcpy(snag_keys, own_keys, (size_t)nj * 2);
    }
    double height = 0;
    if (!hr_skeleton(hero, limbs, &height, why, ws)) goto done;
    int balls[2], joints16[16];
    {
        M4* world = malloc(sizeof(M4) * ((size_t)nj + 1));
        if (!world) goto done;
        hf_world_of(hero, world);
        int fingers = 0;
        for (int j = 0; j < nj; j++) if (world[j][12] > world[fingers][12]) fingers = j;
        free(world);
        for (int i = 0; i < 2; i++) {
            if (slot_clip(hero_xd, 6 + i) >= 0) { slot_joints(hero_xd, 6 + i, joints16); balls[i] = joints16[BALL]; }
            else balls[i] = fingers;
        }
    }
    if (!from_open(&from[0], snag_xd, ns, hero, why, ws) || !from_open(&from[1], throw_xd, nt, hero, why, ws)) goto done;
    slot_joints(hero_xd, 1, joints16);
    const struct { From* source; int slot, ball, held; double scale; double (*weight)(int); int face; uint16_t* keyed; int own; } specs[3] = {
        {&from[0], 6, balls[0], BALL, camera, weigh_ready, 0, snag_keys, 0},
        {&from[0], 7, balls[1], BALL, camera, weigh_snag, 1, snag_keys, 0},
        {&from[1], 1, joints16[THROWN_BALL], THROWN_BALL, 1, weigh_all, 1, own_keys, 1},
    };
    snprintf(why, ws, "Michael's Snag Machine motions aren't on this disc.");
    for (int i = 0; i < 3; i++) {
        const int index = slot_clip(specs[i].source->xd, specs[i].slot);
        if (index < 0 || index >= dexhsd_hr_clips(specs[i].source->model) || specs[i].ball < 0 || specs[i].ball >= nj) goto done;
    }
    for (int i = 0; i < 3; i++) {
        From* src = specs[i].source;
        const HrModel* michael = dexhsd_hr_model(src->model);
        const int index = slot_clip(src->xd, specs[i].slot);
        float* raw = NULL, *source = NULL, *moved = NULL, *fitted = NULL;
        double* goals = NULL;
        M4* mw = NULL;
        int frames = 0, ok = 0;
        {
            uint32_t roots[512];
            const uint32_t mset = scene_set(&src->dat);
            const int nr = mset ? list_of(&src->dat, dat_pointer(&src->dat, mset + 4), roots, 512) : 0;
            int seen = 0, budget = 200000;
            if (index >= nr) goto step;
            timing_walk(&src->dat, roots[index], &seen, &timing[i].flags, &timing[i].end, 0, &budget);
        }
        raw = dexhsd_hr_clip(src->model, index, &frames);
        if (!raw || frames < 1 || !(source = malloc(sizeof(float) * (size_t)frames * michael->nj * 9))) goto step;
        memcpy(source, raw, sizeof(float) * (size_t)frames * michael->nj * 9);
        if (!hr_limbs_set(michael, source, frames, 0)) goto step;
        if (!(moved = hf_field_clip(michael, hero, &src->rig, source, frames))) goto step;
        /* the ball hand: where Michael's ball is (scaled as the camera is) */
        int refs[HR_REFS], reach_ = specs[i].ball;
        if (!hero->joints[reach_].limb && refs_of(hero, reach_, 1, refs)) reach_ = refs[0];
        slot_joints(src->xd, specs[i].slot, joints16);
        const int m_ball = joints16[specs[i].held];
        if (m_ball < 0 || m_ball >= michael->nj) goto step;
        Held point = {reach_, 0, {0, 0, 0}};
        if (!specs[i].own) {
            /* palmPoint: as far from the wrist as Michael's palm is from his */
            const int palm = refs_of(michael, m_ball, 1, refs) ? refs[0] : -1;
            const int m_wrist = palm >= 0 ? michael->joints[palm].parent : -1, wrist = hero->joints[reach_].parent;
            if (m_wrist < 0 || wrist < 0) goto step;
            M4* his = malloc(sizeof(M4) * ((size_t)michael->nj + 1)), *mine = malloc(sizeof(M4) * ((size_t)nj + 1));
            if (!his || !mine) { free(his); free(mine); goto step; }
            hf_world_of(michael, his); hf_world_of(hero, mine);
            double inverse[16], apart[3];
            invert_affine(mine[wrist], inverse);
            sub3(his[palm] + 12, his[m_wrist] + 12, apart);
            for (int k = 0; k < 3; k++) point.offset[k] = inverse[k] * apart[0] + inverse[4 + k] * apart[1] + inverse[8 + k] * apart[2];
            point.joint = wrist; point.offset_used = 1;
            free(his); free(mine);
        }
        const HrList* arm = NULL;
        for (int a = 0; a < 2 && !arm; a++) {
            const HrList* chain = &limbs->arms[a];
            if (chain->n < 4) continue;
            int in = 0;
            for (int k = 0; k < chain->n; k++) in |= chain->v[k] == reach_;
            for (int k = hero->joints[reach_].parent; k >= 0 && !in; k = hero->joints[k].parent) in = k == chain->v[3];
            if (in) arm = chain;
        }
        if (arm) {
            goals = malloc(sizeof(double) * 3 * (size_t)frames);
            mw = malloc(sizeof(M4) * ((size_t)michael->nj + 1));
            if (!goals || !mw) goto step;
            for (int f = 0; f < frames; f++) {
                if (!hr_posed(michael, source + (size_t)f * michael->nj * 9, mw[0])) goto step;
                scale3(mw[m_ball] + 12, specs[i].scale, goals + f * 3);
            }
            if (!with_hand_at(hero, moved, frames, arm, &point, goals, specs[i].weight)) goto step;
        }
        /* withTargets */
        {
            int* map = malloc(sizeof(int) * ((size_t)nj + 1));
            if (!map) goto step;
            for (int j = 0; j < nj; j++) map[j] = hr_match_map(src->rig.pair, j);
            const int done = hr_targets(hero, moved, frames, map);
            if (done && !specs[i].own) {
                memset(pinned, 0, (size_t)nj);
                for (int j = 0; j < nj; j++) {
                    const int nr = refs_of(hero, j, 1, refs);
                    for (int q = 0; q < nr; q++) {
                        const int target = refs[q];
                        if (hero->joints[j].limb == 3) specs[i].keyed[target] |= 0x1c0;
                        else if (!hero->joints[j].limb && map[j] >= 0 && !(map[target] >= 0)) specs[i].keyed[target] |= 0x1c0;
                    }
                }
                specs[i].keyed[src->rig.hips] |= 0x1f8;
            }
            memset(pinned, 0, (size_t)nj);
            for (int j = 0; j < nj; j++) {
                const int nr = refs_of(hero, j, 1, refs);
                for (int q = 0; q < nr; q++) if (!hero->joints[j].limb && map[j] >= 0 && !(map[refs[q]] >= 0)) pinned[j] = 1;
            }
            free(map);
            if (!done) goto step;
        }
        if (!(fitted = fit_to_keys(hero, moved, frames, specs[i].keyed, pinned))) goto step;
        steady_turns(fitted, frames, rest, nj);
        snprintf(why, ws, "Michael's Poke Ball throw isn't as expected.");
        clips[i] = with_ball_joint(hero, fitted, frames, &point, michael, raw, frames, m_ball, specs[i].slot == 1);
        if (!clips[i]) goto step;
        timing[i].samples = frames; timing[i].values = clips[i];
        ok = 1;
        snprintf(why, ws, "Michael's Snag Machine motions aren't on this disc.");
    step:
        free(raw); free(source); free(moved); free(fitted); free(goals); free(mw);
        if (!ok) goto done;
    }
    /* the model: the hero's own, its animation lists longer by the clips */
    {
        const uint32_t anim_list = dat_pointer(&dat, set + 4), material_list = dat_pointer(&dat, set + 8);
        uint32_t anims[512], materials[512], roots[3], new_materials = 0;
        const int na = list_of(&dat, anim_list, anims, 512), nm = material_list ? list_of(&dat, material_list, materials, 512) : 0;
        snprintf(why, ws, "A battle model file isn't as expected.");
        if (na != dexhsd_hr_clips(hero_hr)) goto done;
        added.base = align32(dat.n);
        const size_t lead = added.base - dat.n;
        const double tolerances[3] = {1e-4, PI / 3600, from[0].rig.height * 1e-4};
        const size_t carrier = add_alloc(&added, 0x40, 4);
        const uint32_t root = dat_pointer(&dat, set);
        uint32_t last = dat_pointer(&dat, root + 8);
        for (int k = 0; last && dat_pointer(&dat, last + 0x0c) && k < 4096; k++) last = dat_pointer(&dat, last + 0x0c);
        if (!last || dat_pointer(&dat, root + 0x0c)) goto done;
        for (int i = 0; i < 3; i++) {
            memcpy(keyed, specs[i].keyed, (size_t)nj * 2);
            keyed[nj] = 0x1ff;
            roots[i] = (uint32_t)add_clip(&added, &dat, set, &timing[i], nj + 1, keyed, tolerances, last);
        }
        {
            uint32_t* offsets = malloc(4 * 4096);
            const int found = offsets ? joint_offsets(&dat, root, offsets, 0, 0) : 0;
            slot_joints(hero_xd, 1, joints16);
            const int held = joints16[THROWN_BALL];
            if (held < 0 || held >= found || added.bad) { free(offsets); goto done; }
            add_u32(&added, carrier + 4, dat_u32(&dat, offsets[held] + 4) & ~0x600000u);
            for (int k = 0; k < 3; k++) add_u32(&added, carrier + 0x20 + k * 4, 0x3f800000u);
            free(offsets);
        }
        const size_t new_anims = add_alloc(&added, ((size_t)na + 4) * 4, 4);
        for (int i = 0; i < na; i++) add_pointer(&added, new_anims + i * 4, anims[i]);
        for (int i = 0; i < 3; i++) add_pointer(&added, new_anims + (na + i) * 4, roots[i]);
        if (nm == na) {
            new_materials = (uint32_t)add_alloc(&added, ((size_t)nm + 4) * 4, 4);
            for (int i = 0; i < nm; i++) add_pointer(&added, new_materials + i * 4, materials[i]);
            for (int i = 0; i < 3; i++) {
                const int face = slot_clip(hero_xd, specs[i].face);
                if (face < nm) add_pointer(&added, new_materials + (nm + i) * 4, materials[face > 0 ? face : 0]);
            }
        }
        if (added.bad) goto done;
        /* the ball's joint, the root's last child; the lists moved */
        wr(dat.data + last + 0x0c, (uint32_t)carrier);
        uint32_t* rel = malloc(4 * (dat.np + added.np + 2));
        data = calloc(1, dat.n + lead + added.n);
        if (!rel || !data) { free(rel); goto done; }
        size_t n = 0;
        for (size_t i = 0; i < dat.np; i++) rel[n++] = dat.pointers[i];
        rel[n++] = last + 0x0c;
        for (size_t i = 0; i < n; i++) {
            const uint32_t at = rel[i];
            if ((size_t)at + 4 > dat.n) continue;
            const uint32_t target = rd(dat.data + at);
            if (target == anim_list) wr(dat.data + at, (uint32_t)new_anims);
            else if (new_materials && target == material_list) wr(dat.data + at, new_materials);
        }
        for (size_t i = 0; i < added.np; i++) rel[n++] = (uint32_t)(dat.n + lead + added.pointers[i]);
        memcpy(data, dat.data, dat.n);
        memcpy(data + dat.n + lead, added.d, added.n);
        size_t nmodel = 0;
        model = dat_write(&dat, data, dat.n + lead + added.n, rel, n, &nmodel);
        free(rel);
        if (!model) goto done;

        /* the slots: Michael's (his timings), at the hero's own joints */
        const size_t tail = nx - (hl.model_at + hl.size), total = hl.model_at + nmodel + tail + 16;
        if (!(result = calloc(1, total))) goto done;
        memcpy(result, hero_xd, hl.model_at);
        for (int i = 0; i < 3; i++) {
            const From* src = specs[i].source;
            const int slot = specs[i].slot, own = slot_clip(hero_xd, slot) >= 0;
            const size_t at = X_HEAD + (size_t)slot * SLOT;
            int j16[16], his[16];
            slot_joints(hero_xd, own ? slot : 1, j16);
            slot_joints(src->xd, slot, his);
            j16[specs[i].held] = nj;
            for (int k = 0; k < 16; k++) {
                if (j16[k] >= 0 || his[k] < 0) continue;
                for (int j = nj - 1; j >= 0; j--) if (hr_match_map(src->rig.pair, j) == his[k]) { j16[k] = j; break; }
            }
            memcpy(result + at, src->xd + at, SLOT);
            for (int k = 0; k < 16; k++) wr(result + at + SLOT_JOINTS + k * 4, (uint32_t)j16[k]);
            memset(result + at + SLOT_MOTIONS, 0, MOTIONS * 8);
            wr(result + at + 4, 1);
            wr(result + at + SLOT_MOTIONS, 1);
            wr(result + at + SLOT_MOTIONS + 4, (uint32_t)(na + i));
        }
        wr(result, (uint32_t)nmodel);
        memcpy(result + hl.model_at, model, nmodel);
        memcpy(result + hl.model_at + nmodel, hero_xd + hl.model_at + hl.size, tail);
        uint8_t* end = result + hl.model_at + nmodel + tail;
        memcpy(end, "CHCS", 4);
        wrf(end + 4, (float)camera);
        *size = total;
    }
done:
    for (int i = 0; i < 3; i++) free(clips[i]);
    from_free(&from[0]); from_free(&from[1]);
    free(hero_pkx); free(data); free(model); free(added.d); free(added.pointers); free(own_keys); free(snag_keys); free(keyed);
    free(limbs); free(pinned); free(rest); dat_free(&dat); dexhsd_hr_close(hero_hr);
    return result;
}

/* ------------------------------------------------------------------ imported-hero.js buildXdModels */

#define MICHAEL_FIELD 0x16c90400u
#define MICHAEL_NECK_Y 10.27

/* XD's head past what xd_of carries over: Wes's, with no eye or mouth animations and the head joint the character's nearest */
static int finish_head(uint8_t* hero_xd, const uint8_t* wes_xd, const uint8_t* wes_pkx, size_t nw, const uint8_t* colosseum, size_t nc, char* why, size_t ws)
{
    memcpy(hero_xd + 0x18, wes_xd + 0x18, X_HEAD - 0x18);
    for (int k = 0; k < 4; k++) {
        uint8_t* part = hero_xd + 0x1c + k * 19;
        part[0] = 0;
        memset(part + 2, 0xff, 16);
        part[18] = 0;
    }
    Pair p = {0};
    int ok = 0;
    if (pair_open(&p, wes_pkx, nw, colosseum, nc, why, ws)) {
        const HrModel* wes = dexhsd_hr_model(p.wes), *mine = dexhsd_hr_model(p.hero);
        const int head = hero_xd[0x6e] << 8 | hero_xd[0x6f];
        if (head < wes->nj) {
            const double* from = hr_match_source_at(p.pair, head);
            int best = -1;
            double best_d = INFINITY;
            for (int t = 2; t < mine->nj; t++) {
                const double* to = hr_match_target_at(p.pair, t);
                const double d = js_hypot3(from[0] - to[0], from[1] - to[1], from[2] - to[2]);
                if (d < best_d) { best_d = d; best = t; }
            }
            if (best >= 0) { hero_xd[0x6e] = (uint8_t)(best >> 8); hero_xd[0x6f] = (uint8_t)best; }
        }
        ok = 1;
    }
    pair_close(&p);
    return ok;
}

int hf_build_xd(Disc* d, const unsigned char* glb, size_t nglb, const unsigned char* pkx, size_t npkx, const int roles[HERO_ROLES],
                HeroBuf* field, HeroBuf* battle, HeroBuf* fit, char* why, size_t ws)
{
    static const uint32_t MORE_IDS[MORE] = {0x169f0400u, 0x20250400u, 0x169e0400u, 0x16a00400u, 0x1edf0400u, 0x1ee20400u};
    uint8_t* people[1 + MORE] = {0}, *wes_xd = NULL, *snag_xd = NULL, *throw_xd = NULL, *wes_pkx = NULL, *hero_xd = NULL, *folded = NULL;
    uint32_t np[1 + MORE] = {0}, nw = 0, ns = 0, nt = 0;
    size_t nwes = 0, nxd = 0;
    GlbModel model = {0};
    HeroBuf colosseum = {0};
    Own own[HERO_ROLES];
    int nown = 0, ok = 0, nslots = 0;
    DexHr* hero = NULL;
    Slot* slots = NULL;
    float* rest = NULL;
    for (int k = 0; k <= MORE; k++) people[k] = disc_entry(d, "people_archive.fsys", k ? MORE_IDS[k - 1] : MICHAEL_FIELD, &np[k]);
    wes_xd = disc_entry(d, "pkx_ken_a1.fsys", 0, &nw);
    snag_xd = disc_entry(d, "pkx_rinto_1102.fsys", 0, &ns);
    throw_xd = disc_entry(d, "pkx_rinto_1101.fsys", 0, &nt);
    snprintf(why, ws, "The hero's models aren't on this disc.");
    for (int k = 0; k <= MORE; k++) if (!people[k]) goto done;
    if (!wes_xd || !snag_xd || !throw_xd || !(wes_pkx = dexdisc_colosseum_pkx(wes_xd, nw, &nwes)) || nw < X_HEAD) goto done;
    /* his own animations, then the model made again with the joints Michael's moves don't turn folded in */
    if (!(hero = dexhsd_hr_open(pkx, npkx, why, ws))) goto done;
    if (!(slots = clip_slots(people[0], np[0], &nslots, NULL))) goto done;
    {
        static const int AT[HERO_ROLES] = {3, 5, 8};
        if (!own_clips(hero, roles, AT, slots, nslots, own, &nown, why, ws)) goto done;
    }
    if (!model_for(people[0], np[0], glb, nglb, pkx, npkx, own, nown, &model, &folded, why, ws)) goto done;
    if (nown) {
        DexHr* made = dexhsd_hr_open(model.pkx, model.size, why, ws);
        if (!made) goto done;
        const HrModel* m = dexhsd_hr_model(made);
        if ((rest = rest_values(m))) for (int i = 0; i < nown; i++) held_at_rest(own[i].values, own[i].frames, rest, folded, m->nj);
        dexhsd_hr_close(made);
        if (!rest) goto done;
    }
    int neck = 0, chest = 0;
    double leg_scale = 1;
    field->data = build_field_model(model.pkx, model.size, people, np, own, nown, &neck, &chest, &leg_scale, &field->size, why, ws);
    if (!field->data) goto done;
    double neck_y = 0;
    {
        DexHr* made = dexhsd_hr_open(model.pkx, model.size, why, ws);
        if (!made) goto done;
        const HrModel* m = dexhsd_hr_model(made);
        M4* world = malloc(sizeof(M4) * ((size_t)m->nj + 1));
        if (world) { hf_world_of(m, world); neck_y = world[neck][13]; }
        dexhsd_hr_close(made);
        if (!world) goto done;
        free(world);
    }
    const double camera = fmin(2.4, fmax(0.6, neck_y / MICHAEL_NECK_Y));
    /* the battle model: Colosseum's, with Wes's battle clips and slots, in XD's layout, with Michael's snag clips */
    if (!build_battle(wes_pkx, nwes, glb, nglb, pkx, npkx, &colosseum, why, ws)) goto done;
    snprintf(why, ws, "the character's battle model can't be made");
    if (!(hero_xd = xd_of(colosseum.data, colosseum.size, &nxd))) goto done;
    if (!finish_head(hero_xd, wes_xd, wes_pkx, nwes, colosseum.data, colosseum.size, why, ws)) goto done;
    battle->data = build_snag(hero_xd, nxd, snag_xd, ns, throw_xd, nt, camera, &battle->size, why, ws);
    if (!battle->data) goto done;
    char text[96];
    const int length = snprintf(text, sizeof text, "%d %d %.4f %.3f\n", neck, chest, leg_scale, neck_y);
    snprintf(why, ws, "out of memory");
    if (length <= 0 || !(fit->data = malloc((size_t)length))) goto done;
    memcpy(fit->data, text, (size_t)length);
    fit->size = (size_t)length;
    ok = 1;
done:
    for (int k = 0; k <= MORE; k++) free(people[k]);
    for (int i = 0; i < nown; i++) free(own[i].values);
    free(wes_xd); free(snag_xd); free(throw_xd); free(wes_pkx); free(hero_xd); free(folded); free(colosseum.data); free(slots); free(rest);
    dexhsd_hr_close(hero); glb_model_free(&model);
    return ok;
}
