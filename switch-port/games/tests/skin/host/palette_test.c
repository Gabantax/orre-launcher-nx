/* host/nativeskin.c's palette against the game's own SetupEnvelopeModelMtx, copied line for line below (Colosseum
 * src/hsd/pobj.c, XD baselib/pobj.cpp: built with COLO_XD=1 the XD threshold 1.0f - FLT_EPSILON), on random skeletons.
 * PSMTXConcat as host/mtx.c's C version (the NEON one sums in the same order), HSD_MtxScaledAdd as mtxneon.h (fmul,
 * then fadd), HSD_MtxInverseTranspose as host/mtx.c's PSMTXInverse transposed. Built with -ffp-contract=off as the
 * Switch's host code is.
 * Positions: every slot's matrix bit for bit the game's (the bound of the plan, relative 1e-5, is checked as well).
 * Normals: the direction of the game's inverse transpose, cos >= 0.99999 (sms_gx normalises).
 * COLO_NATIVE_SKIN=2: the main and the shadow pass of one frame, each with its own vmtx (the shadow camera's), each
 * palette the game's for that pass; the first sight in either pass. */
#include "harness.h"
#include <float.h>
#include <math.h>

typedef float Mtx[3][4];
static void ldm_g(uint32_t a, Mtx m) { for (int i = 0; i < 12; i++) m[i / 4][i % 4] = rdf32(a + 4 * i); }

#ifdef __aarch64__
/* ---- host/mtx.c's NEON PSMTXConcat (what the console runs), on native floats */
#include <arm_neon.h>
static void PSMTXConcat(Mtx A_, Mtx B_, Mtx ab)
{
    const float32x4_t B0 = vld1q_f32(B_[0]), B1 = vld1q_f32(B_[1]), B2 = vld1q_f32(B_[2]);
    float32x4_t R[3];
    for (int i = 0; i < 3; i++) {
        const float32x4_t A = vld1q_f32(A_[i]);
        float32x4_t r = vaddq_f32(vmulq_n_f32(B0, vgetq_lane_f32(A, 0)), vmulq_n_f32(B1, vgetq_lane_f32(A, 1)));
        r = vaddq_f32(r, vmulq_n_f32(B2, vgetq_lane_f32(A, 2)));
        R[i] = vaddq_f32(r, vsetq_lane_f32(vgetq_lane_f32(A, 3), vdupq_n_f32(0.0f), 3));
    }
    vst1q_f32(ab[0], R[0]); vst1q_f32(ab[1], R[1]); vst1q_f32(ab[2], R[2]);
}
#define CONCAT_KIND "NEON"
#else
#define CONCAT_KIND "C"
/* ---- host/mtx.c (the #else branch: the NEON branch has the same order of operations) */
static void PSMTXConcat(Mtx A, Mtx B, Mtx ab)
{
    Mtx R;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++)
            R[i][j] = A[i][0] * B[0][j] + A[i][1] * B[1][j] + A[i][2] * B[2][j] + (j == 3 ? A[i][3] : 0.0f);
    }
    memcpy(ab, R, sizeof R);
}
#endif
/* ---- host/mtxneon.h colo_mtx_scaled_add: dst = a * scale, then + b */
static void HSD_MtxScaledAdd(Mtx a, Mtx b, Mtx dst, float scale)
{
    for (int i = 0; i < 12; i++) { float t = (&a[0][0])[i] * scale; (&dst[0][0])[i] = t + (&b[0][0])[i]; }
}
/* ---- host/mtx.c PSMTXInverse, then transposed (PSMTXInvXpose) */
static void HSD_MtxInverseTranspose(Mtx m, Mtx out)
{
    Mtx r;
    float det = m[0][0] * m[1][1] * m[2][2] + m[0][1] * m[1][2] * m[2][0] + m[0][2] * m[1][0] * m[2][1]
              - m[2][0] * m[1][1] * m[0][2] - m[1][0] * m[0][1] * m[2][2] - m[0][0] * m[2][1] * m[1][2];
    det = 1.0f / det;
    r[0][0] = (m[1][1] * m[2][2] - m[2][1] * m[1][2]) * det;
    r[0][1] = -(m[0][1] * m[2][2] - m[2][1] * m[0][2]) * det;
    r[0][2] = (m[0][1] * m[1][2] - m[1][1] * m[0][2]) * det;
    r[1][0] = -(m[1][0] * m[2][2] - m[2][0] * m[1][2]) * det;
    r[1][1] = (m[0][0] * m[2][2] - m[2][0] * m[0][2]) * det;
    r[1][2] = -(m[0][0] * m[1][2] - m[1][0] * m[0][2]) * det;
    r[2][0] = (m[1][0] * m[2][1] - m[2][0] * m[1][1]) * det;
    r[2][1] = -(m[0][0] * m[2][1] - m[2][0] * m[0][1]) * det;
    r[2][2] = (m[0][0] * m[1][1] - m[1][0] * m[0][1]) * det;
    for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) out[i][j] = r[j][i]; out[i][3] = 0.0f; }
}

/* ---- SetupEnvelopeModelMtx (Colosseum pobj.c), the loop as the game has it; game structs read from memory.
 * T[k], N[k]: what GXLoadPosMtxImm / GXLoadNrmMtxImm would get for slot k. Returns the slots. */
static int SetupEnvelopeModelMtx(uint32_t pobj, Mtx vmtx, Mtx* right, Mtx* T, Mtx* N)
{
    uint32_t list;
    int MtxIdx = 0;
    for (MtxIdx = 0, list = rd32(pobj + 0x14); MtxIdx < 10 && list; MtxIdx++, list = rd32(list)) {
        Mtx mtx, tmp, jm, em;
        float (*mtxp)[4];
        uint32_t envelope = rd32(list + 4);
        const float threshold = COLO_XD ? 1.0f - FLT_EPSILON : 1.0F;
        if (rdf32(envelope + 8) >= threshold) {
            const uint32_t j = rd32(envelope + 4);
            ldm_g(j + 0x44, jm);
            if (right) {
                ldm_g(rd32(j + 0x78), em);
                PSMTXConcat(jm, em, mtx);
                mtxp = mtx;
            } else {
                mtxp = jm;   /* (envelope->jobj->mtx) */
            }
        } else {
            mtx[0][0] = mtx[0][1] = mtx[0][2] = mtx[0][3] = mtx[1][0] =
                mtx[1][1] = mtx[1][2] = mtx[1][3] = mtx[2][0] = mtx[2][1] =
                    mtx[2][2] = mtx[2][3] = 0.0F;
            while (envelope) {
                const uint32_t jp = rd32(envelope + 4);
                ldm_g(jp + 0x44, jm);
                ldm_g(rd32(jp + 0x78), em);
                PSMTXConcat(jm, em, tmp);
                HSD_MtxScaledAdd(tmp, mtx, mtx, rdf32(envelope + 8));
                envelope = rd32(envelope);
            }
            mtxp = mtx;
        }
        if (right) {
            PSMTXConcat(mtxp, *right, mtx);
        }
        PSMTXConcat(vmtx, mtxp, tmp);
        memcpy(T[MtxIdx], tmp, sizeof tmp);            /* GXLoadPosMtxImm(tmp, mtx_no) */
        HSD_MtxInverseTranspose(tmp, mtx);
        memcpy(N[MtxIdx], mtx, sizeof mtx);            /* GXLoadNrmMtxImm(mtx, mtx_no) */
    }
    return MtxIdx;
}

static unsigned t_slots, t_exact, t_sets, t_shadow_slots, t_nrm, t_nrm_exact;
static uint32_t t_flags = 1;   /* colo_skin_begin's flags: 1 the main pass, 2 the shadow pass */
static int t_keep_right;       /* 1: right is t_right (one frame's passes share it), else new each call */
static Mtx t_right;
static double t_worst_rel, t_worst_cos = 1.0;

/* one DObj: nativeskin's palette for each PObj's slots against the game's */
static void check_dobj(uint32_t dobj, int np, const uint32_t* pobjs, int with_right, const char* what)
{
    Mtx vmtx, right, T[10], N[10];
    for (int i = 0; i < 12; i++) vmtx[i / 4][i % 4] = (i % 4 == i / 4 ? 1.0f : 0.0f) + rndf(-0.3f, 0.3f) * (i % 4 == 3 ? 100.0f : 1.0f);
    for (int i = 0; i < 12; i++) right[i / 4][i % 4] = (i % 4 == i / 4 ? 1.0f : 0.0f) + rndf(-0.2f, 0.2f) * (i % 4 == 3 ? 10.0f : 1.0f);
    if (t_keep_right) memcpy(right, t_right, sizeof right);
    const uint32_t gv = galloc(48), gr = galloc(48);   /* (as the game's stack has them, big-endian) */
    for (int i = 0; i < 12; i++) { wf(gv + 4 * i, vmtx[i / 4][i % 4]); wf(gr + 4 * i, right[i / 4][i % 4]); }
    uint32_t h = colo_skin_begin(dobj, t_flags);
    if (h == 1) { colo_skin_record(dobj); h = colo_skin_begin(dobj, t_flags); }
    CHECK(h > 1, "%s: no handle (%u)", what, h);
    if (h <= 1) return;
    const unsigned pal0 = t_n_pal;
    colo_skin_palette(h, gv, with_right ? gr : 0);
    CHECK(t_n_pal == pal0 + 1, "%s: no palette sent", what);
    const SkinEntry* e = of_handle(h);
    CHECK(t_pal_n == e->nenv, "%s: palette of %u sets, entry has %u", what, t_pal_n, e->nenv);
    t_sets += e->nenv;
    for (int i = 0; i < np; i++) {
        const int n = SetupEnvelopeModelMtx(pobjs[i], vmtx, with_right ? &right : NULL, T, N);
        CHECK(n == e->p[i].nslot, "%s: pobj %d has %d slots, entry %u", what, i, n, e->p[i].nslot);
        for (int k = 0; k < n; k++) {
            const uint16_t set = e->p[i].slot_env[k];
            CHECK(set < e->nenv, "%s: slot %d -> set %u", what, k, set);
            const float* row = t_pal + set * GXSKIN_ENV_FLOATS;
            t_slots++;
            t_shadow_slots += t_flags == 2;
            t_exact += !memcmp(row, T[k], 48);
            for (int c = 0; c < 12; c++) {
                const double ref = (&T[k][0][0])[c], got = row[c];
                const double rel = fabs(got - ref) / (fabs(ref) > 1.0 ? fabs(ref) : 1.0);
                if (rel > t_worst_rel) t_worst_rel = rel;
                CHECK(rel <= 1e-5, "%s: pobj %d slot %d pos[%d] %.9g vs game %.9g", what, i, k, c, got, ref);
            }
            {   /* the normal rows bit for bit the cofactors of the position rows (put_set's scalar formula; on AArch64
                 * this checks its NEON one) */
                const float* t = row;
#define T_(r, c) t[4 * (r) + (c)]
                const float c00 = T_(1, 1) * T_(2, 2) - T_(1, 2) * T_(2, 1), c01 = T_(1, 2) * T_(2, 0) - T_(1, 0) * T_(2, 2),
                            c02 = T_(1, 0) * T_(2, 1) - T_(1, 1) * T_(2, 0);
                const float c10 = T_(0, 2) * T_(2, 1) - T_(0, 1) * T_(2, 2), c11 = T_(0, 0) * T_(2, 2) - T_(0, 2) * T_(2, 0),
                            c12 = T_(0, 1) * T_(2, 0) - T_(0, 0) * T_(2, 1);
                const float c20 = T_(0, 1) * T_(1, 2) - T_(0, 2) * T_(1, 1), c21 = T_(0, 2) * T_(1, 0) - T_(0, 0) * T_(1, 2),
                            c22 = T_(0, 0) * T_(1, 1) - T_(0, 1) * T_(1, 0);
#undef T_
                const float det = row[0] * c00 + row[1] * c01 + row[2] * c02;
                const float sg = det < 0.0f ? -1.0f : 1.0f;
                const float n[12] = {sg * c00, sg * c01, sg * c02, 0.0f, sg * c10, sg * c11, sg * c12, 0.0f,
                                     sg * c20, sg * c21, sg * c22, 0.0f};
                t_nrm_exact += !memcmp(row + 12, n, sizeof n);
                t_nrm++;
            }
            double dot = 0, a2 = 0, b2 = 0;
            for (int r = 0; r < 3; r++) {
                CHECK(row[12 + 4 * r + 3] == 0.0f, "%s: normal row %d w not 0", what, r);
                for (int c = 0; c < 3; c++) { const double a = row[12 + 4 * r + c], b = N[k][r][c]; dot += a * b; a2 += a * a; b2 += b * b; }
            }
            const double cs = dot / sqrt(a2 * b2);
            if (cs < t_worst_cos) t_worst_cos = cs;
            CHECK(cs >= 0.99999, "%s: pobj %d slot %d normal cos %.9f", what, i, k, cs);
        }
    }
}

/* one PObj per chain list given, all in one DObj */
static uint32_t dobj_of_chains(int n, const uint32_t* chains, uint32_t* pobj_out)
{
    *pobj_out = new_pobj(new_slist(n, chains), 0);
    return new_dobj(1, pobj_out);
}

int main(void)
{
    mem_init();
    reset_skin(1);

    /* fixed cases */
    {
        uint32_t j[4], p;
        for (int i = 0; i < 4; i++) j[i] = new_joint(1.0f, 1);
        const float one[1] = {1.0f};
        uint32_t c = new_chain(1, j, one);
        uint32_t d = dobj_of_chains(1, &c, &p);
        check_dobj(d, 1, &p, 0, "one weight, no right (J.mtx without envelopemtx)");
        check_dobj(d, 1, &p, 1, "one weight, right");
        /* a weight of 1 first and more links: the game reads the first only */
        const float w2[2] = {1.0f, 0.5f};
        c = new_chain(2, j, w2);
        d = dobj_of_chains(1, &c, &p);
        check_dobj(d, 1, &p, 1, "weight 1 first, a link more");
        /* 0.99999994 (1 - FLT_EPSILON/2): one weight in XD (>= 1 - FLT_EPSILON), blended in Colosseum */
        const float wn[2] = {0.99999994f, 0.00000006f};
        c = new_chain(2, j, wn);
        d = dobj_of_chains(1, &c, &p);
        check_dobj(d, 1, &p, 0, "0.99999994 no right");
        check_dobj(d, 1, &p, 1, "0.99999994 right");
        const SkinEntry* e = find(d);
        CHECK(e && e->nenv == 1 && e->env[0].single == (COLO_XD ? 1 : 0), "0.99999994: single %d, want %d",
              e ? e->env[0].single : -1, COLO_XD);
        /* 1 - FLT_EPSILON exactly: single in XD, blended in Colosseum */
        const float we[2] = {1.0f - FLT_EPSILON, FLT_EPSILON};
        c = new_chain(2, j, we);
        d = dobj_of_chains(1, &c, &p);
        check_dobj(d, 1, &p, 1, "1 - FLT_EPSILON");
        /* four weights */
        const float w4[4] = {0.4f, 0.3f, 0.2f, 0.1f};
        c = new_chain(4, j, w4);
        d = dobj_of_chains(1, &c, &p);
        check_dobj(d, 1, &p, 1, "four weights, right");
        check_dobj(d, 1, &p, 0, "four weights, no right");
        /* a mirrored skeleton: negative determinant */
        uint32_t m[2] = {new_joint(-1.0f, 1), new_joint(-1.2f, 1)};
        const float w5[2] = {0.7f, 0.3f};
        uint32_t cs[2] = {new_chain(2, m, w5), new_chain(1, m, one)};
        d = dobj_of_chains(2, cs, &p);
        check_dobj(d, 1, &p, 0, "negative determinant");
        check_dobj(d, 1, &p, 1, "negative determinant, right");
        /* the same chain in many slots: one set */
        uint32_t same[10];
        for (int k = 0; k < 10; k++) same[k] = new_chain(2, j, w5);
        d = dobj_of_chains(10, same, &p);
        check_dobj(d, 1, &p, 1, "one set in 10 slots");
        e = find(d);
        CHECK(e && e->nenv == 1, "10 equal chains made %u sets", e ? e->nenv : 0);
    }

    /* random models: 3-40 joints, 1-24 PObjs of 1-10 slots, 1-4 weights, some mirrored joints */
    for (int model = 0; model < 300; model++) {
        uint32_t joints[40], pobjs[24];
        const int nj = 3 + rnd() % 38, np = 1 + rnd() % 24;
        for (int i = 0; i < nj; i++) joints[i] = new_joint(rnd() % 8 == 0 ? -rndf(0.5f, 2.0f) : rndf(0.5f, 2.0f), 1);
        /* a pool of chains, picked from so that slots share sets */
        uint32_t pool[64];
        const int npool = 1 + rnd() % 64;
        for (int c = 0; c < npool; c++) {
            const int n = 1 + rnd() % 4;
            uint32_t js[4];
            float w[4], sum = 0;
            for (int l = 0; l < n; l++) { js[l] = joints[rnd() % nj]; w[l] = rndf(0.05f, 1.0f); sum += w[l]; }
            for (int l = 0; l < n; l++) w[l] /= sum;
            if (n == 1 || rnd() % 10 == 0) w[0] = 1.0f;
            pool[c] = new_chain(n, js, w);
        }
        for (int i = 0; i < np; i++) {
            uint32_t ch[10];
            const int ns = 1 + rnd() % 10;
            for (int k = 0; k < ns; k++) ch[k] = pool[rnd() % npool];
            pobjs[i] = new_pobj(new_slist(ns, ch), (uint16_t)(rnd() % 3 == 0 ? 0x8000 : 0));
        }
        const uint32_t d = new_dobj(np, pobjs);
        char what[64];
        snprintf(what, sizeof what, "random model %d", model);
        check_dobj(d, np, pobjs, (int)(rnd() & 1), what);
        if (t_fails > 20) break;
        if (t_brk > TMEM + TMEM_SIZE - (4u << 20)) { t_brk = TMEM + 0x100; reset_skin(1); }   /* (memory used again) */
    }
    /* mode 2: each frame the shadow pass (shadow camera) and the main pass of the same DObjs, one mesh, a palette each;
     * half the models first seen in the shadow pass */
    reset_skin(2);
    for (int model = 0; model < 150 && t_fails <= 20; model++) {
        uint32_t joints[24], pobjs[12], pool[32];
        const int nj = 2 + rnd() % 22, np = 1 + rnd() % 12, npool = 1 + rnd() % 32;
        for (int i = 0; i < nj; i++) joints[i] = new_joint(rnd() % 8 == 0 ? -rndf(0.5f, 2.0f) : rndf(0.5f, 2.0f), 1);
        for (int c = 0; c < npool; c++) {
            const int n = 1 + rnd() % 4;
            uint32_t js[4];
            float w[4], sum = 0;
            for (int l = 0; l < n; l++) { js[l] = joints[rnd() % nj]; w[l] = rndf(0.05f, 1.0f); sum += w[l]; }
            for (int l = 0; l < n; l++) w[l] /= sum;
            if (n == 1) w[0] = 1.0f;
            pool[c] = new_chain(n, js, w);
        }
        for (int i = 0; i < np; i++) {
            uint32_t ch[10];
            const int ns = 1 + rnd() % 10;
            for (int k = 0; k < ns; k++) ch[k] = pool[rnd() % npool];
            pobjs[i] = new_pobj(new_slist(ns, ch), 0);
        }
        const uint32_t d = new_dobj(np, pobjs);
        const int with_right = (int)(rnd() & 1), shadow_first = model & 1;
        char what[80];
        /* (colo_skin_frame from the second model on: the first runs as before the call ever came) */
        for (int frame = 0; frame < 3; frame++) {
            if (model) colo_skin_frame();
            t_keep_right = 1;
            for (int i = 0; i < 12; i++) t_right[i / 4][i % 4] = (i % 4 == i / 4 ? 1.0f : 0.0f) + rndf(-0.2f, 0.2f) * (i % 4 == 3 ? 10.0f : 1.0f);
            for (int pass = 0; pass < 2; pass++) {
                t_flags = (pass == 0) == shadow_first ? 2 : 1;
                snprintf(what, sizeof what, "mode 2 model %d frame %d %s pass", model, frame, t_flags == 2 ? "shadow" : "main");
                check_dobj(d, np, pobjs, with_right, what);
                /* between the passes, now and then: a joint moved (the game may set one up between passes), or
                 * another right: the second pass must still be the game's */
                if (pass == 0 && model % 5 == 2) wf(joints[rnd() % nj] + 0x44 + 4 * (rnd() % 12), rndf(-2.0f, 2.0f));
                if (pass == 0 && model % 7 == 3)
                    for (int i = 0; i < 12; i++) t_right[i / 4][i % 4] += 0.01f;
            }
            /* a joint moved between frames (an animation): the next frame's palette from it */
            wf(joints[rnd() % nj] + 0x44 + 4 * (rnd() % 12), rndf(-2.0f, 2.0f));
        }
        t_keep_right = 0;
        CHECK(find(d) && find(d)->tries == 1, "mode 2 model %d: built %u times", model, find(d) ? find(d)->tries : 0);
    }
    t_flags = 1;
    CHECK(t_shadow_slots > 0, "no shadow-pass slots checked");
    CHECK(st.sets_kept > 0 && st.sets_kept < st.sets && st.joints_kept > 0 && st.joints_kept < st.joints &&
          st.checks_kept > 0, "mode 2: kept %u of %u sets, %u of %u joints, %u checks", st.sets_kept, st.sets,
          st.joints_kept, st.joints, st.checks_kept);
    printf("palette%s, mode 2 with frames: %u of %u sets and %u of %u joints kept from the other pass, %u checks kept\n",
           COLO_XD ? " (XD)" : "", st.sets_kept, st.sets, st.joints_kept, st.joints, st.checks_kept);
    /* a battle's scene (mode 2, Phenac 2026-12-21: ~47 DObjs a pass, ~320 joints): models of 30-48 joints, each
     * drawn as 6-9 DObjs sharing them, the shadow pass then the main pass of every DObj. Nothing moves between the
     * passes, so the second pass reads no joint again and makes no set again (each joint once a frame, wherever its
     * place in the joints' table falls). A crowd of 2400 joints a frame too: past the table's places the joints are
     * worked out each call (spill), the palette still the game's. Joints move between frames. */
    for (int scene = 0; scene < 2 && t_fails <= 20; scene++) {
        reset_skin(2);
        const int nmodel = scene == 0 ? 8 : 60;
        static uint32_t sj[60][48], sd[60][9], sp[60][9][4];
        static int snj[60], snd[60], snp[60][9];
        for (int m = 0; m < nmodel; m++) {
            snj[m] = 30 + rnd() % 19;
            for (int i = 0; i < snj[m]; i++) {   /* (at uneven places, as a heap gives them) */
                galloc(32 * (rnd() % 24));
                sj[m][i] = new_joint(rnd() % 8 == 0 ? -rndf(0.5f, 2.0f) : rndf(0.5f, 2.0f), 1);
            }
            snd[m] = 6 + rnd() % 4;
            for (int d = 0; d < snd[m]; d++) {
                snp[m][d] = 1 + rnd() % 4;
                for (int i = 0; i < snp[m][d]; i++) {
                    uint32_t ch[10];
                    const int ns = 1 + rnd() % 10;
                    for (int k = 0; k < ns; k++) {
                        const int n = 1 + rnd() % 4;
                        uint32_t js[4];
                        float w[4], sum = 0;
                        for (int l = 0; l < n; l++) { js[l] = sj[m][rnd() % snj[m]]; w[l] = rndf(0.05f, 1.0f); sum += w[l]; }
                        for (int l = 0; l < n; l++) w[l] /= sum;
                        if (n == 1) w[0] = 1.0f;
                        ch[k] = new_chain(n, js, w);
                    }
                    sp[m][d][i] = new_pobj(new_slist(ns, ch), 0);
                }
                sd[m][d] = new_dobj(snp[m][d], sp[m][d]);
            }
        }
        char what[96];
        for (int frame = 0; frame < 4 && t_fails <= 20; frame++) {
            colo_skin_frame();
            t_keep_right = 1;
            for (int i = 0; i < 12; i++) t_right[i / 4][i % 4] = (i % 4 == i / 4 ? 1.0f : 0.0f) + rndf(-0.2f, 0.2f) * (i % 4 == 3 ? 10.0f : 1.0f);
            for (int pass = 0; pass < 2; pass++) {
                t_flags = pass == 0 ? 2 : 1;
                const u32 sets0 = st.sets, kept0 = st.sets_kept, j0 = st.joints, jk0 = st.joints_kept;
                for (int m = 0; m < nmodel; m++)
                    for (int d = 0; d < snd[m]; d++) {
                        snprintf(what, sizeof what, "scene %d frame %d %s pass model %d dobj %d", scene, frame,
                                 pass ? "main" : "shadow", m, d);
                        check_dobj(sd[m][d], snp[m][d], sp[m][d], 1, what);
                    }
                const u32 sets = st.sets - sets0, kept = st.sets_kept - kept0, js = st.joints - j0, jk = st.joints_kept - jk0;
                if (scene == 0) CHECK(st.joints_spilled == 0, "scene: %u joints past the table", st.joints_spilled);
                else CHECK(frame == 0 || st.joints_spilled > 0, "crowd: no joint past the table");
                if (pass == 1 && frame > 0 && scene == 0)
                    CHECK(kept == sets && jk == js, "scene frame %d main pass: %u of %u sets, %u of %u joints kept", frame,
                          kept, sets, jk, js);
                if (pass == 1 && frame > 0 && scene == 1)   /* (2400 joints in 2048 places: most still kept) */
                    CHECK(kept > 0 && kept < sets && jk * 2 > js, "crowd frame %d main pass: %u of %u sets, %u of %u joints kept",
                          frame, kept, sets, jk, js);
                if (pass == 1 && frame == 3)
                    printf("palette%s, scene of %d models: main pass %u of %u sets and %u of %u joints kept\n",
                           COLO_XD ? " (XD)" : "", nmodel, kept, sets, jk, js);
            }
            for (int m = 0; m < nmodel; m++)   /* (an animation) */
                for (int i = 0; i < snj[m]; i += 3) wf(sj[m][i] + 0x44 + 4 * (rnd() % 12), rndf(-2.0f, 2.0f));
        }
        t_keep_right = 0;
        if (t_brk > TMEM + TMEM_SIZE - (8u << 20)) { t_brk = TMEM + 0x100; }
    }
    printf("palette%s (game's PSMTXConcat: " CONCAT_KIND "): %u slots in %u sets (%u in the shadow pass), %u bit for bit the game's, worst relative %.3g, worst normal cos %.9f\n",
           COLO_XD ? " (XD)" : "", t_slots, t_sets, t_shadow_slots, t_exact, t_worst_rel, t_worst_cos);
    CHECK(t_exact == t_slots, "%u of %u slots not bit for bit", t_slots - t_exact, t_slots);
    CHECK(t_nrm && t_nrm_exact == t_nrm, "%u of %u normal rows not the cofactors bit for bit", t_nrm - t_nrm_exact, t_nrm);
    if (t_fails) { printf("FAIL palette: %u\n", t_fails); return 1; }
    printf("PASS palette%s\n", COLO_XD ? " (XD)" : "");
    return 0;
}
