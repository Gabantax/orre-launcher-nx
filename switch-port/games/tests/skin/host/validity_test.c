/* host/nativeskin.c's entry for a DObj: what makes it look again (the check each call), what does not (POBJ_HIDDEN),
 * the mesh's life (build, ready, missing PObjs, failures, retries, frees), the modes (2: the shadow pass as well), the
 * limits, the table. Built twice (run.sh): COLO_XD=0 and 1; XD also hashes one PObj's list a call (rr_same), and its
 * cases below say what that catches and Colosseum does not. Heap memory used again: the old model's lists made
 * unreadable (PROT_NONE) before the check, so a read through a kept pointer would end the test. */
#include "harness.h"
#include <unistd.h>

static uint32_t J[8];
static const float W2[2] = {0.6f, 0.4f}, W1[1] = {1.0f};

/* a model of 3 PObjs, 3 slots each, over J */
static uint32_t P[3];
static uint32_t model(void)
{
    for (int i = 0; i < 3; i++) {
        uint32_t ch[3];
        for (int k = 0; k < 3; k++) { const uint32_t js[2] = {J[(i + k) % 8], J[(i + k + 1) % 8]}; ch[k] = new_chain(k ? 2 : 1, js, k ? W2 : W1); }
        P[i] = new_pobj(new_slist(3, ch), 0x8000);
    }
    return new_dobj(3, P);
}
/* the n-th link's envelope of slot k of PObj i */
static uint32_t env_at(int i, int k, int link)
{
    uint32_t l = rd32(P[i] + 0x14);
    for (int s = 0; s < k; s++) l = rd32(l);
    uint32_t e = rd32(l + 4);
    for (int n = 0; n < link; n++) e = rd32(e);
    return e;
}

/* a fresh model at READY, then the change; begin must look again within `within` calls (1: at once; a change deep
 * in the envelope slots: 3, the model's PObjs, as same() walks one PObj's slots whole a call): the old mesh freed, a
 * new build (1) */
static void expect_rebuilt_in(const char* what, void (*change)(uint32_t dobj), int within)
{
    reset_skin(1);
    const uint32_t d = model();
    const uint32_t h = to_ready(d);
    CHECK(h > 1, "%s: not ready (%u)", what, h);
    const uint32_t mesh = of_handle(h) ? of_handle(h)->mesh : 0;
    const unsigned frees = t_n_free;
    change(d);
    uint32_t r = h;
    for (int k = 0; k < within && r == h; k++) r = colo_skin_begin(d, 1);
    CHECK(r == 1 || r == 0, "%s: still drawn natively after %d calls (%u)", what, within, r);
    CHECK(t_n_free == frees + 1 && t_last_free == mesh, "%s: old mesh %08x not freed (frees %u, last %08x)", what, mesh,
          t_n_free - frees, t_last_free);
    CHECK(st.changed == 1, "%s: changed %u", what, st.changed);
}
static void expect_rebuilt(const char* what, void (*change)(uint32_t dobj)) { expect_rebuilt_in(what, change, 1); }
static void c_dl0(uint32_t d) { (void)d; w32(rd32(P[1] + 0x10), rd32(rd32(P[1] + 0x10)) ^ 1); }
static void c_dl1(uint32_t d) { (void)d; const uint32_t dl = rd32(P[2] + 0x10); const uint32_t last = dl + ((uint32_t)rd16(P[2] + 0xE) << 5) - 4; w32(last, rd32(last) + 1); }
static void c_display(uint32_t d) { (void)d; const uint32_t n = (uint32_t)rd16(P[0] + 0xE) << 5, dl = galloc(n); memcpy((void*)(uintptr_t)dl, (void*)(uintptr_t)rd32(P[0] + 0x10), n); w32(P[0] + 0x10, dl); }
static void c_ndisplay(uint32_t d) { (void)d; w16(P[0] + 0xE, (uint16_t)(rd16(P[0] + 0xE) + 1)); }
static void c_verts(uint32_t d) { (void)d; const uint32_t v = galloc(72); memcpy((void*)(uintptr_t)v, (void*)(uintptr_t)rd32(P[1] + 8), 72); w32(P[1] + 8, v); }
static void c_envl(uint32_t d) { (void)d; const uint32_t s = galloc(8); w32(s, rd32(rd32(P[1] + 0x14))); w32(s + 4, rd32(rd32(P[1] + 0x14) + 4)); w32(P[1] + 0x14, s); }
static void c_pos0(uint32_t d) { (void)d; const uint32_t pos = rd32(rd32(P[2] + 8) + 24 + 0x14); w32(pos, rd32(pos) ^ 0x80); }
static void c_posaddr(uint32_t d) { (void)d; const uint32_t a = galloc(64); memcpy((void*)(uintptr_t)a, (void*)(uintptr_t)rd32(rd32(P[2] + 8) + 24 + 0x14), 64); w32(rd32(P[2] + 8) + 24 + 0x14, a); }
static void c_joint_deep(uint32_t d) { (void)d; w32(env_at(2, 2, 1) + 4, J[7] == rd32(env_at(2, 2, 1) + 4) ? J[6] : J[7]); }
static void c_weight(uint32_t d) { (void)d; wf(env_at(1, 1, 0) + 8, 0.55f); }
static void c_link_more(uint32_t d) { (void)d; const uint32_t e = galloc(12); w32(e + 4, J[3]); wf(e + 8, 0.1f); w32(env_at(0, 2, 1), e); }
static void c_slot_more(uint32_t d) { (void)d; uint32_t l = rd32(P[0] + 0x14); while (rd32(l)) l = rd32(l); const uint32_t s = galloc(8); w32(s + 4, new_chain(1, J, W1)); w32(l, s); }
static void c_pobj_more(uint32_t d) { (void)d; const uint32_t c = new_chain(1, J, W1); w32(P[2] + 4, new_pobj(new_slist(1, &c), 0)); }
static void c_pobj_less(uint32_t d) { (void)d; w32(P[1] + 4, 0); }
static void c_pobj_swap(uint32_t d) { w32(d + 0xC, P[1]); w32(P[1] + 4, P[0]); w32(P[0] + 4, P[2]); }
static void c_cull(uint32_t d) { (void)d; w16(P[0] + 0xC, (uint16_t)(rd16(P[0] + 0xC) ^ 0xC000)); }
/* freed, and the same bytes at the same addresses again, but over other joints (a new model of the same file) */
static void c_realloc_joints(uint32_t d)
{
    (void)d;
    uint32_t moved[8];
    for (int i = 0; i < 8; i++) { moved[i] = galloc(0x88); memcpy((void*)(uintptr_t)moved[i], (void*)(uintptr_t)J[i], 0x88); }
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            for (int l = 0; l < (k ? 2 : 1); l++) {
                const uint32_t e = env_at(i, k, l);
                for (int x = 0; x < 8; x++) if (rd32(e + 4) == J[x]) { w32(e + 4, moved[x]); break; }
            }
}
/* the same, but only the first joint of one PObj's first slot moved: seen at once (each PObj's first joint is checked
 * every call, not in turn) */
static void c_realloc_first(uint32_t d)
{
    (void)d;
    for (int i = 0; i < 3; i++) {
        const uint32_t e = env_at(i, 0, 0), m = galloc(0x88);
        memcpy((void*)(uintptr_t)m, (void*)(uintptr_t)rd32(e + 4), 0x88);
        if (i == (int)((find(d)->rs + 1) % 3)) { w32(e + 4, m); return; }   /* (a PObj the turn does not walk next) */
    }
}
/* the same, but a joint only in a deep slot is moved (env0_jobj does not see it, the slot check must) */
static void c_realloc_one_deep(uint32_t d)
{
    (void)d;
    const uint32_t e = env_at(1, 2, 1), m = galloc(0x88);
    memcpy((void*)(uintptr_t)m, (void*)(uintptr_t)rd32(e + 4), 0x88);
    w32(e + 4, m);
}

int main(void)
{
    mem_init();
    for (int i = 0; i < 8; i++) J[i] = new_joint(1.0f, 1);

    /* ---- the first sight: analysed, a build asked for, the record sends BUILD with the lists, then a handle */
    {
        reset_skin(1);
        const uint32_t d = model();
        const unsigned b0 = t_n_build;
        CHECK(colo_skin_begin(d, 1) == 1, "first sight is not a record frame");
        colo_skin_record(d);
        CHECK(t_n_build == b0 + 1 && t_build_n == 3, "BUILD %u of %u PObjs", t_n_build - b0, t_build_n);
        for (int i = 0; i < 3; i++) {
            CHECK(t_build[i].dl_phys == rd32(P[i] + 0x10) - 0x80000000u, "pobj %d dl_phys %08x", i, t_build[i].dl_phys);
            CHECK(t_build[i].dl_size == (uint32_t)rd16(P[i] + 0xE) << 5, "pobj %d dl_size %u", i, t_build[i].dl_size);
            for (int k = 3; k < GXSKIN_SLOTS; k++) CHECK(t_build[i].slot_env[k] == 0xFFFF, "pobj %d slot %d used", i, k);
        }
        const SkinEntry* e = find(d);
        const uint32_t h = colo_skin_begin(d, 1);
        CHECK(h > 1, "no handle after READY (%u)", h);
        /* the same again: the handle, no new build, no free */
        const unsigned f0 = t_n_free, n0 = t_n_new;
        CHECK(colo_skin_begin(d, 1) == h, "handle changed");
        CHECK(t_n_free == f0 && t_n_new == n0, "a free or new mesh on a plain call");
        colo_skin_draw(h, 1, 2);
        CHECK(t_draw_id == e->mesh && t_draw_first == 1 && t_draw_count == 2, "draw %08x %u %u", t_draw_id, t_draw_first, t_draw_count);
        const unsigned dr = t_n_draw;
        colo_skin_draw(h, 2, 2);
        colo_skin_draw(h, 3, 1);
        colo_skin_draw(h, 0, 0);
        colo_skin_draw(h + 1, 0, 1);
        colo_skin_draw(0, 0, 1);
        CHECK(t_n_draw == dr, "a draw past the PObjs or with a bad handle went through");
        /* dedup: slot sets equal by (joint, weight) in chain order */
        uint32_t sets[9]; int nsets = 0;
        for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) {
            int f = 0; for (int s = 0; s < nsets; s++) f |= sets[s] == t_build[i].slot_env[k];
            if (!f) sets[nsets++] = t_build[i].slot_env[k];
        }
        CHECK(nsets == e->nenv, "slots use %d sets, entry has %u", nsets, e->nenv);
    }

    /* ---- every change the check must see */
    expect_rebuilt("first word of a list", c_dl0);
    expect_rebuilt("last word of a list", c_dl1);
    expect_rebuilt("list moved (same bytes)", c_display);
    expect_rebuilt("list size", c_ndisplay);
    expect_rebuilt("vertex descriptors moved", c_verts);
    expect_rebuilt("envelope list moved", c_envl);
    expect_rebuilt("first word of the positions", c_pos0);
    expect_rebuilt("positions moved (same bytes)", c_posaddr);
    expect_rebuilt_in("joint of a deep link", c_joint_deep, 3);
    expect_rebuilt_in("weight", c_weight, 3);
    expect_rebuilt_in("a link more", c_link_more, 3);
    expect_rebuilt_in("a slot more", c_slot_more, 3);
    expect_rebuilt("a PObj more", c_pobj_more);
    expect_rebuilt("a PObj less", c_pobj_less);
    expect_rebuilt("PObjs in another order", c_pobj_swap);
    expect_rebuilt("cull bits", c_cull);
    expect_rebuilt("same bytes, other joints", c_realloc_joints);
    expect_rebuilt("same bytes, one PObj's first joint moved", c_realloc_first);
    expect_rebuilt_in("same bytes, one deep joint moved", c_realloc_one_deep, 3);

    /* ---- POBJ_HIDDEN changes nothing; a PObj the mesh lacks makes it build again (3 tries, then the game's way) */
    {
        reset_skin(1);
        const uint32_t d = model();
        const uint32_t h = to_ready(d);
        const unsigned f0 = t_n_free;
        w16(P[1] + 0xC, (uint16_t)(rd16(P[1] + 0xC) | 0x800));
        CHECK(colo_skin_begin(d, 1) == h && t_n_free == f0 && st.changed == 0, "hidden bit made it look again");
        w16(P[1] + 0xC, (uint16_t)(rd16(P[1] + 0xC) & ~0x800));
        CHECK(colo_skin_begin(d, 1) == h, "unhidden: handle lost");

        reset_skin(1);
        const uint32_t d2 = model();
        t_present[0] = 0x5;   /* PObj 1 not in the mesh */
        CHECK(colo_skin_begin(d2, 1) == 1, "first");
        colo_skin_record(d2);
        const unsigned f1 = t_n_free;
        CHECK(colo_skin_begin(d2, 1) == 1 && t_n_free == f1 + 1, "missing PObj: no rebuild");
        colo_skin_record(d2);
        CHECK(colo_skin_begin(d2, 1) == 1, "missing PObj: no third try");
        colo_skin_record(d2);
        CHECK(colo_skin_begin(d2, 1) == 0 && find(d2)->state == ST_REJECTED && find(d2)->reason == SR_INCOMPLETE,
              "missing PObj after 3 tries: not rejected");
        CHECK(colo_skin_begin(d2, 1) == 0, "rejected drawn");
        /* hidden while built: drawn natively while hidden, built again once shown */
        reset_skin(1);
        const uint32_t d3 = model();
        w16(P[2] + 0xC, (uint16_t)(rd16(P[2] + 0xC) | 0x800));
        t_present[0] = 0x3;
        const uint32_t h3 = to_ready(d3);
        CHECK(h3 > 1, "hidden PObj not built: no handle (%u)", h3);
        w16(P[2] + 0xC, (uint16_t)(rd16(P[2] + 0xC) & ~0x800));
        CHECK(colo_skin_begin(d3, 1) == 1, "shown PObj the mesh lacks: no rebuild");
        /* both cull bits: not drawn, so not needed in the mesh */
        reset_skin(1);
        const uint32_t d4 = model();
        w16(P[0] + 0xC, (uint16_t)(rd16(P[0] + 0xC) | 0xC000));
        t_present[0] = 0x6;
        CHECK(to_ready(d4) > 1, "a PObj with both culls held up the mesh");
    }

    /* ---- failures: FAILED from sms_gx, a lost build, no mesh free */
    {
        reset_skin(1);
        const uint32_t d = model();
        t_mesh_state = GXSKIN_FAILED;
        CHECK(colo_skin_begin(d, 1) == 1, "first");
        colo_skin_record(d);
        const unsigned f0 = t_n_free;
        CHECK(colo_skin_begin(d, 1) == 0 && t_n_free == f0 + 1, "FAILED: not freed");
        t_mesh_state = GXSKIN_READY;
        t_now += 100;
        CHECK(colo_skin_begin(d, 1) == 0, "retried before 300 retraces");
        t_now += 201;
        CHECK(colo_skin_begin(d, 1) == 1, "not retried after 300 retraces");
        colo_skin_record(d);
        CHECK(colo_skin_begin(d, 1) > 1, "retry did not make it ready");

        reset_skin(1);
        const uint32_t d2 = model();
        t_mesh_state = GXSKIN_PENDING;
        CHECK(colo_skin_begin(d2, 1) == 1, "first");   /* (no record: the BUILD is lost) */
        t_now += 10;
        CHECK(colo_skin_begin(d2, 1) == 0 && st.reason[SR_PENDING] == 1, "pending: not the game's way");
        const unsigned f1 = t_n_free;
        t_now += 300;
        CHECK(colo_skin_begin(d2, 1) == 0 && t_n_free == f1 + 1 && find(d2)->state == ST_FAILED, "pending forever: not failed");

        reset_skin(1);
        const uint32_t d3 = model();
        t_new_fails = 1;
        CHECK(colo_skin_begin(d3, 1) == 0 && st.reason[SR_NO_MESH] == 1, "no mesh free: not the game's way");
        t_new_fails = 0;
        t_now += 301;
        CHECK(colo_skin_begin(d3, 1) == 1, "no mesh free: not tried again later");
        /* sms_gx full: a stale DObj's mesh (gone without DObjRelease) is given back */
        reset_skin(1);
        const uint32_t ds = model();
        const uint32_t hs = to_ready(ds);
        const uint32_t ms = of_handle(hs)->mesh;
        t_now += SKIN_STALE + 1;
        t_new_fails = 1;
        const uint32_t d5 = model();
        CHECK(colo_skin_begin(d5, 1) == 0 && t_last_free == ms && find(ds) == NULL && find(d5) != NULL,
              "sms_gx full: stale mesh %08x not given back (last free %08x)", ms, t_last_free);
        t_new_fails = 0;
        /* three failures: the game's way for good */
        reset_skin(1);
        const uint32_t d4 = model();
        t_mesh_state = GXSKIN_FAILED;
        for (int k = 0; k < 3; k++) { colo_skin_begin(d4, 1); colo_skin_record(d4); colo_skin_begin(d4, 1); t_now += 301; }
        CHECK(find(d4)->state == ST_REJECTED && find(d4)->tries == 3, "3 failures: state %u tries %u", find(d4)->state, find(d4)->tries);
        CHECK(colo_skin_begin(d4, 1) == 0, "rejected after 3 failures drawn");
    }

    /* ---- the renderer can't take commands: nothing sent; frees wait for it */
    {
        reset_skin(1);
        const uint32_t d = model();
        const uint32_t h = to_ready(d);
        const uint32_t mesh = of_handle(h)->mesh;
        t_can_emit = 0;
        const unsigned g0 = t_gx_calls() - t_n_state;
        CHECK(colo_skin_begin(d, 1) == 0, "drawn while the renderer can't take it");
        colo_skin_forget(d);
        CHECK(t_n_free == 0 || t_last_free != mesh, "freed while the renderer can't take it");
        CHECK(t_gx_calls() - t_n_state == g0, "an sms_gx call while it can't take one");
        t_can_emit = 1;
        const uint32_t d2 = model();
        colo_skin_begin(d2, 1);
        CHECK(t_last_free == mesh, "waiting free not sent once it could be");
        CHECK(find(d) == NULL, "forgotten DObj still in the table");
    }

    /* ---- forget; the shadow pass; mode 0; mode 3 never calls sms_gx */
    {
        reset_skin(1);
        const uint32_t d = model();
        const uint32_t h = to_ready(d);
        const uint32_t mesh = of_handle(h)->mesh;
        colo_skin_forget(d);
        CHECK(t_last_free == mesh && find(d) == NULL, "forget: mesh %08x not freed", mesh);
        CHECK(colo_skin_begin(d, 1) == 1, "forgotten DObj seen again: no new build");
        colo_skin_record(d);
        CHECK(colo_skin_begin(d, 5) > 1 && colo_skin_begin(d, 2) == 0 && colo_skin_begin(d, 7) == 0, "shadow pass drawn natively");

        reset_skin(0);
        const unsigned g0 = t_gx_calls();
        CHECK(colo_skin_begin(model(), 1) == 0 && t_gx_calls() == g0 && s_used == 0, "mode 0 did something");

        reset_skin(3);
        const unsigned g1 = t_gx_calls();
        const uint32_t d3 = model();
        for (int k = 0; k < 5; k++) CHECK(colo_skin_begin(d3, 1) == 0, "mode 3 drew");
        colo_skin_record(d3);
        colo_skin_forget(d3);
        CHECK(t_gx_calls() == g1, "mode 3 called sms_gx %u times", t_gx_calls() - g1);
        CHECK(st.counted_dobjs == 5 && st.counted_pobjs == 15 && st.max_sets > 0, "mode 3 counts %u %u %u", st.counted_dobjs, st.counted_pobjs, st.max_sets);
        t_now += 600;
        const unsigned l0 = t_logs;
        colo_skin_reject(SR_NOT_ENVELOPE);
        colo_skin_begin(model(), 1);
        CHECK(t_logs == l0 + 1 && strstr(t_lastlog, "native skin: counted only") && strstr(t_lastlog, "not envelope"),
              "mode 3 line: %s", t_lastlog);
        reset_skin(1);
        to_ready(model());
        t_now += 600;
        colo_skin_begin(model(), 1);
        CHECK(strstr(t_lastlog, "native skin: a retrace (") && strstr(t_lastlog, "1 built"), "mode 1 line: %s", t_lastlog);
    }

    /* ---- the limits: the game's way with the reason */
    {
        reset_skin(1);
        const uint32_t js[5] = {J[0], J[1], J[2], J[3], J[4]};
        const float w5[5] = {0.2f, 0.2f, 0.2f, 0.2f, 0.2f};
        uint32_t c = new_chain(5, js, w5), p = new_pobj(new_slist(1, &c), 0), d = new_dobj(1, &p);
        CHECK(colo_skin_begin(d, 1) == 0 && find(d)->reason == SR_WEIGHTS, "5 weights: reason %u", find(d)->reason);
        CHECK(colo_skin_begin(d, 1) == 0 && st.reason[SR_WEIGHTS] == 2, "5 weights: counted %u", st.reason[SR_WEIGHTS]);
        const uint32_t nj = new_joint(1.0f, 0);
        const uint32_t js2[2] = {J[0], nj};
        c = new_chain(2, js2, W2); p = new_pobj(new_slist(1, &c), 0); d = new_dobj(1, &p);
        CHECK(colo_skin_begin(d, 1) == 0 && find(d)->reason == SR_NO_JOINT, "no envelopemtx: reason %u", find(d)->reason);
        const float wnan[2] = {0.5f, __builtin_nanf("")};
        c = new_chain(2, J, wnan); p = new_pobj(new_slist(1, &c), 0); d = new_dobj(1, &p);
        CHECK(colo_skin_begin(d, 1) == 0 && find(d)->reason == SR_BAD_WEIGHT, "NaN weight: reason %u", find(d)->reason);
        c = new_chain(1, J, W1); p = new_pobj(new_slist(1, &c), 0); w16(p + 0xE, 0); d = new_dobj(1, &p);
        CHECK(colo_skin_begin(d, 1) == 0 && find(d)->reason == SR_DISPLAY, "no list: reason %u", find(d)->reason);
        d = new_dobj(0, NULL);
        CHECK(colo_skin_begin(d, 1) == 0 && find(d)->reason == SR_EMPTY, "no PObjs: reason %u", find(d)->reason);
        /* a rejected DObj whose contents change is looked at again (and may now be fine) */
        c = new_chain(5, js, w5); p = new_pobj(new_slist(1, &c), 0); d = new_dobj(1, &p);
        colo_skin_begin(d, 1);
        w32(p + 0x14, new_slist(1, (uint32_t[]){new_chain(2, J, W2)}));
        CHECK(colo_skin_begin(d, 1) == 1, "rejected, then fixed: not built");
        /* 129 joints: over the limit */
        uint32_t chains[10], ps[13];
        for (int i = 0; i < 13; i++) {
            for (int k = 0; k < 10; k++) { const uint32_t jj = new_joint(1.0f, 1); chains[k] = new_chain(1, &jj, W1); }
            ps[i] = new_pobj(new_slist(10, chains), 0);
        }
        d = new_dobj(13, ps);
        CHECK(colo_skin_begin(d, 1) == 0 && find(d)->reason == SR_JOINTS, "130 joints: reason %u", find(d)->reason);
        /* 129 PObjs */
        uint32_t many[129];
        for (int i = 0; i < 129; i++) { const uint32_t ch = new_chain(1, J, W1); many[i] = new_pobj(new_slist(1, &ch), 0); }
        d = new_dobj(129, many);
        CHECK(colo_skin_begin(d, 1) == 0 && find(d)->reason == SR_MANY_POBJS, "129 PObjs: reason %u", find(d)->reason);
        d = new_dobj(128, many);
        CHECK(colo_skin_begin(d, 1) == 1, "128 PObjs refused");
    }

    /* ---- the table: 2300 DObjs, half forgotten, the rest still found; stale ones swept when it fills */
    {
        reset_skin(1);
        static uint32_t ds[2300];
        const uint32_t c = new_chain(1, J, W1);
        for (int i = 0; i < 2300; i++) { const uint32_t p = new_pobj(new_slist(1, &c), 0); ds[i] = new_dobj(1, &p); }
        for (int i = 0; i < 1500; i++) colo_skin_begin(ds[i], 1);
        CHECK(s_used == 1500, "used %u", s_used);
        for (int i = 0; i < 1500; i += 2) colo_skin_forget(ds[i]);
        int lost = 0;
        for (int i = 1; i < 1500; i += 2) lost += find(ds[i]) == NULL || find(ds[i])->dobj != ds[i];
        for (int i = 0; i < 1500; i += 2) lost += find(ds[i]) != NULL;
        CHECK(!lost && s_used == 750, "after forgetting half: %d wrong, used %u", lost, s_used);
        /* every slot's entry reachable from its home (no probe chain broken) */
        int broken = 0;
        for (uint32_t i = 0; i < SKIN_TAB; i++)
            if (s_tab[i].dobj) { for (uint32_t j = slot_of(s_tab[i].dobj); j != i; j = (j + 1) & (SKIN_TAB - 1)) broken += !s_tab[j].dobj; }
        CHECK(!broken, "%d holes in probe chains", broken);
        t_now += SKIN_STALE + 1;
        for (int i = 1500; i < 2300; i++) colo_skin_begin(ds[i], 1);
        CHECK(s_used <= 800, "stale entries not swept: used %u", s_used);
        lost = 0;
        for (int i = 1500; i < 2300; i++) lost += find(ds[i]) == NULL;
        CHECK(!lost, "%d fresh entries lost in the sweep", lost);
    }

    /* ---- mode 2: the shadow pass drawn natively too, the same entry and mesh; modes 1 and 3 still refuse it */
    {
        reset_skin(2);
        const uint32_t d = model();
        const uint32_t h = to_ready(d);
        CHECK(h > 1, "mode 2: main pass not ready (%u)", h);
        const unsigned n0 = t_n_new, f0 = t_n_free;
        CHECK(colo_skin_begin(d, 2) == h && colo_skin_begin(d, 3) == h && colo_skin_begin(d, 7) == h,
              "mode 2: shadow pass not native");
        CHECK(t_n_new == n0 && t_n_free == f0, "mode 2: the shadow pass made or freed a mesh");
        CHECK(st.native_shadow == 3 && st.reason[SR_SHADOW] == 0, "mode 2: shadow counts %u, refused %u", st.native_shadow,
              st.reason[SR_SHADOW]);
        /* each pass its own palette: two PALETTEs of the same mesh, then a draw each */
        const uint32_t gv = galloc(48), gs = galloc(48);
        for (int i = 0; i < 12; i++) { wf(gv + 4 * i, i % 5 == 0 ? 1.0f : 0.1f * i); wf(gs + 4 * i, i % 5 == 0 ? 2.0f : -0.2f * i); }
        const unsigned p0 = t_n_pal;
        colo_skin_palette(h, gv, 0);
        const float first = t_pal[3];
        colo_skin_draw(colo_skin_begin(d, 2), 0, 3);
        colo_skin_palette(colo_skin_begin(d, 2), gs, 0);
        CHECK(t_n_pal == p0 + 2 && t_pal_id == of_handle(h)->mesh && t_pal[3] != first, "mode 2: second palette not sent");
        /* the first sight in the shadow pass: its record builds the mesh the main pass then draws with */
        reset_skin(2);
        const uint32_t d2 = model();
        const unsigned b0 = t_n_build;
        CHECK(colo_skin_begin(d2, 2) == 1, "mode 2: first sight in the shadow pass is not a record frame");
        colo_skin_record(d2);
        CHECK(t_n_build == b0 + 1, "mode 2: no BUILD from the shadow pass");
        const uint32_t h2 = colo_skin_begin(d2, 1);
        CHECK(h2 > 1 && colo_skin_begin(d2, 2) == h2, "mode 2: shadow-built mesh not drawn (%u)", h2);
        /* mesh pending in the main pass: the shadow pass of the same frame goes the game's way, no second BUILD */
        reset_skin(2);
        const uint32_t d3 = model();
        t_mesh_state = GXSKIN_PENDING;
        CHECK(colo_skin_begin(d3, 1) == 1, "mode 2: first");
        colo_skin_record(d3);
        CHECK(colo_skin_begin(d3, 2) == 0 && st.reason[SR_PENDING] == 1 && t_n_build == b0 + 2, "mode 2: pending mesh");
        t_mesh_state = GXSKIN_READY;
        /* the line */
        t_now += 600;
        colo_skin_begin(model(), 1);
        CHECK(strstr(t_lastlog, "native skin: a retrace (") && strstr(t_lastlog, "in the shadow pass"), "mode 2 line: %s", t_lastlog);
        /* modes 1 and 3 refuse the shadow pass as before */
        for (int m = 1; m <= 3; m += 2) {
            reset_skin(m);
            const uint32_t d4 = model();
            if (m == 1) to_ready(d4);
            CHECK(colo_skin_begin(d4, 2) == 0 && st.reason[SR_SHADOW] == 1, "mode %d: shadow pass not refused", m);
        }
    }

    /* ---- heap used again (XD frees whole heaps without DObjRelease): the old lists, descriptors, envelopes made
     * unreadable, the PObjs (same addresses) now pointing at another model's: looked at again, nothing old read */
    {
        reset_skin(1);
        const long pg = sysconf(_SC_PAGESIZE);
        uint32_t hdr[3];
        for (int i = 0; i < 3; i++) hdr[i] = galloc(0x1C);
        const uint32_t d = new_dobj(3, hdr);
        t_brk = (t_brk + (uint32_t)pg - 1) & ~(uint32_t)(pg - 1);
        const uint32_t from = t_brk;
        for (int i = 0; i < 3; i++) {   /* (contents in the region, the PObj heads outside it) */
            uint32_t ch[3];
            for (int k = 0; k < 3; k++) { const uint32_t js[2] = {J[(i + k) % 8], J[(i + k + 1) % 8]}; ch[k] = new_chain(k ? 2 : 1, js, k ? W2 : W1); }
            const uint32_t t = new_pobj(new_slist(3, ch), 0x8000);
            memcpy((void*)(uintptr_t)(hdr[i] + 8), (void*)(uintptr_t)(t + 8), 0x14);
        }
        t_brk = (t_brk + (uint32_t)pg - 1) & ~(uint32_t)(pg - 1);
        const uint32_t to = t_brk;
        const uint32_t h = to_ready(d);
        CHECK(h > 1, "reused heap: not ready (%u)", h);
        for (int i = 0; i < 3; i++) {   /* another model's contents, outside the region */
            const uint32_t c = new_chain(1, &J[i], W1);
            const uint32_t t = new_pobj(new_slist(1, &c), 0);
            memcpy((void*)(uintptr_t)(hdr[i] + 8), (void*)(uintptr_t)(t + 8), 0x14);
        }
        CHECK(mprotect((void*)(uintptr_t)from, to - from, PROT_NONE) == 0, "mprotect");
        const unsigned f0 = t_n_free;
        const uint32_t r = colo_skin_begin(d, 1);
        CHECK(r == 1 && st.changed == 1 && t_n_free == f0 + 1, "reused heap: not looked at again (%u, changed %u)", r, st.changed);
        colo_skin_record(d);
        const uint32_t h2 = colo_skin_begin(d, 1);
        CHECK(h2 > 1 && of_handle(h2)->nenv == 3, "reused heap: the new model not ready (%u)", h2);
        mprotect((void*)(uintptr_t)from, to - from, PROT_READ | PROT_WRITE);
    }

    /* ---- in place: a word inside a list, a vertex descriptor's format; XD catches both within npobj calls, Colosseum
     * (no turn hash) does not; the same bytes written again change nothing */
    {
        reset_skin(1);
        const uint32_t d = model();
        const uint32_t h = to_ready(d);
        const uint32_t dl = rd32(P[1] + 0x10);
        w16(P[1] + 0xE, (uint16_t)rd16(P[1] + 0xE));   /* (same value) */
        { uint8_t copy[32]; memcpy(copy, (void*)(uintptr_t)dl, 32); memcpy((void*)(uintptr_t)dl, copy, 32); }
        int same_bytes = 1;
        for (int k = 0; k < 9; k++) same_bytes &= colo_skin_begin(d, 1) == h;
        CHECK(same_bytes && st.changed == 0, "same bytes written again: looked at again");
        w32(dl + 4, rd32(dl + 4) ^ 0x01000000);   /* (word 1: not the first, nor the last if the list is 1 block) */
        int caught = -1;
        for (int k = 0; k < 3 && caught < 0; k++) if (colo_skin_begin(d, 1) != h) caught = k;
        if (COLO_XD) CHECK(caught >= 0 && st.rehashed == 1, "XD: a word inside a list not seen in 3 calls");
        else CHECK(caught < 0 && st.rehashed == 0, "Colosseum: the turn hash ran");
        reset_skin(1);
        const uint32_t d2 = model();
        const uint32_t h2 = to_ready(d2);
        const uint32_t v = rd32(P[2] + 8);
        w32(v + 24 + 0xC, rd32(v + 24 + 0xC) ^ 1);   /* (POS's comp_type) */
        caught = -1;
        for (int k = 0; k < 3 && caught < 0; k++) if (colo_skin_begin(d2, 1) != h2) caught = k;
        if (COLO_XD) CHECK(caught >= 0, "XD: a vertex descriptor's format not seen in 3 calls");
        else CHECK(caught < 0, "Colosseum: the turn hash ran");
        /* mode 3 (XD): counted, and what the hash finds counted too */
        reset_skin(3);
        const uint32_t d3 = model();
        colo_skin_begin(d3, 1);
        w32(rd32(P[0] + 0x10) + 4, rd32(rd32(P[0] + 0x10) + 4) + 1);
        for (int k = 0; k < 3; k++) colo_skin_begin(d3, 1);
        CHECK(st.rehashed == (COLO_XD ? 1u : 0u), "mode 3: rehashed %u", st.rehashed);
    }

    /* ---- frames (colo_skin_frame): the check once a frame and retrace, from the second call on kept; looked at
     * again at the next frame, the next retrace, or another first PObj; the line per game frame */
    {
        reset_skin(2);
        const uint32_t d = model();
        const uint32_t h = to_ready(d);
        CHECK(st.checks_kept == 0, "kept before any frame: %u", st.checks_kept);
        colo_skin_frame();
        CHECK(colo_skin_begin(d, 2) == h && st.checks_kept == 0, "first call of a frame not checked");
        CHECK(colo_skin_begin(d, 1) == h && st.checks_kept == 1, "second call of a frame checked again");
        c_weight(d);   /* (within a frame no logic runs: not looked for) */
        CHECK(colo_skin_begin(d, 1) == h && st.checks_kept == 2 && st.changed == 0, "kept check: %u", st.checks_kept);
        c_dl0(d);
        colo_skin_frame();
        CHECK(colo_skin_begin(d, 2) <= 1 && st.changed == 1, "next frame: change not seen");
        reset_skin(2);
        const uint32_t d2 = model();
        const uint32_t h2 = to_ready(d2);
        colo_skin_frame();
        colo_skin_begin(d2, 1);
        c_dl0(d2);
        t_now++;   /* (a scene that draws without the frame call: one retrace at most) */
        CHECK(colo_skin_begin(d2, 2) <= 1 && st.changed == 1, "next retrace: change not seen");
        reset_skin(2);
        const uint32_t d3 = model();
        to_ready(d3);
        colo_skin_frame();
        colo_skin_begin(d3, 1);
        c_pobj_swap(d3);
        CHECK(colo_skin_begin(d3, 2) <= 1 && st.changed == 1, "another first PObj: not looked at again");
        (void)h2;
        /* the line: per game frame */
        reset_skin(2);
        const uint32_t d4 = model();
        to_ready(d4);
        for (int f = 0; f < 36; f++) { colo_skin_frame(); colo_skin_begin(d4, 1); colo_skin_begin(d4, 2); }
        t_now += 600;
        colo_skin_begin(d4, 1);
        CHECK(strstr(t_lastlog, "native skin: a game frame (36 frames, 600 retraces): 2.0 DObjs native (1.0 in the shadow pass"),
              "per frame line: %s", t_lastlog);
    }

    /* ---- the joints for HSD_JObjSetupMatrix: each once, in the order the chains first name them (a single set's
     * first link only); a joint whose first word (HSD class) changed left out, and the DObj looked at again */
    {
        reset_skin(1);
        const uint32_t d = model();
        const uint32_t h = to_ready(d);
        uint32_t want[64]; uint32_t nw = 0;
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 3; k++)
                for (int l = 0; l < (k ? 2 : 1); l++) {
                    const uint32_t j = rd32(env_at(i, k, l) + 4);
                    int f = 0; for (uint32_t x = 0; x < nw; x++) f |= want[x] == j;
                    if (!f) want[nw++] = j;
                }
        CHECK(colo_skin_njoint(h) == nw, "njoint %u, chains name %u", colo_skin_njoint(h), nw);
        for (uint32_t i = 0; i < nw; i++) CHECK(colo_skin_joint(h, i) == want[i], "joint %u: %08x, want %08x", i, colo_skin_joint(h, i), want[i]);
        CHECK(colo_skin_joint(h, nw) == 0 && colo_skin_joint(0, 0) == 0 && colo_skin_njoint(h + 1) == 0, "past the end or a bad handle");
        const uint32_t j1 = want[1], old = rd32(j1);
        w32(j1, old ^ 0x1234);   /* (freed and something else there) */
        CHECK(colo_skin_joint(h, 1) == 0 && colo_skin_joint(h, 0) == want[0], "a joint no longer one handed out");
        const unsigned c0 = st.changed;
        CHECK(colo_skin_begin(d, 1) <= 1 && st.changed == c0 + 1, "a joint no longer one: the DObj not looked at again");
        w32(j1, old);
    }

    /* ---- colo_skin_fit_kept: the shadow pass takes the main pass's fit check of this frame only */
    {
        reset_skin(2);
        const uint32_t d = model();
        const uint32_t h = to_ready(d);
        CHECK(!colo_skin_fit_kept(d), "kept without frames");
        colo_skin_frame();
        CHECK(!colo_skin_fit_kept(d), "kept before the frame's main pass");
        CHECK(colo_skin_begin(d, 1) == h && colo_skin_fit_kept(d), "not kept after the main pass");
        t_now++;
        CHECK(!colo_skin_fit_kept(d), "kept into the next retrace");
        colo_skin_frame();
        colo_skin_begin(d, 1);
        c_pobj_swap(d);
        CHECK(!colo_skin_fit_kept(d), "kept with another first PObj");
        CHECK(!colo_skin_fit_kept(model()), "kept for a DObj never seen");
        reset_skin(0);
        CHECK(!colo_skin_fit_kept(d), "kept in mode 0");
    }

    if (t_fails) { printf("FAIL validity%s: %u\n", COLO_XD ? " (XD)" : "", t_fails); return 1; }
    printf("PASS validity%s\n", COLO_XD ? " (XD)" : "");
    return 0;
}
