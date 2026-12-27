/* COLO_NATIVE_SKIN (Switch, docs/native-skin.md 2.2/2.3): skinned (envelope) models drawn a DObj at a time.
 *
 * HSD draws each envelope PObj on its own: up to 10 blended matrices worked out and loaded (SetupEnvelopeModelMtx),
 * the vertex format set, the display list called, and the renderer ends a batch at each PObj. A 3DS pack model is ~76
 * PObjs in ~8 DObjs. Here the game (decomp patch 49-switch-native-skin, pobj.c colo_skin_dobj) hands over the whole
 * DObj after its material is set up: this file keeps what each DObj's envelopes are (each different weight set once),
 * works out one camera-space matrix a set (the palette), and sms_gx (gx_skin.h) draws the DObj's PObjs from a mesh it
 * built once from its display-list cache, in one draw a cull run.
 *
 * COLO_NATIVE_SKIN: 0 (default) the game's own way; 1 native in the main pass; 2 native in the main and the shadow pass
 * (HSD_ShadowStartRender's HSD_JObjDispAll with RENDER_SHADOW: the same DObjs, the shadow camera's vmtx, so the same
 * mesh with a palette of its own each pass; the game sends the palette before each pass's draws); 3 counts only:
 * everything is looked at and counted, nothing drawn differently, sms_gx is never called.
 * A "native skin:" line every 10 s says how many DObjs went which way and why.
 *
 * Everything here runs on the game's thread. Game memory is read only during a call (the game's own stack holds vmtx
 * and right); only the DObj's address is kept, as the key. Each call checks that the DObj is still what was looked at
 * (its PObjs, their lists, every envelope of every PObj): XD frees whole heaps without DObjRelease, so the release
 * hook is a shortcut and the check is what is relied on. It reads a pointer it kept only after the live one equals
 * it, so a DObj whose memory went back to the heap and was used again is never read through its old pointers.
 * Pokemon XD also rewrites display lists in place (patches 79/97/99): the check each call sees a list's first and
 * last word only, and the mesh is a copy, so in XD each call also hashes one PObj's whole list and vertex
 * descriptors in turn against the hash taken when it was looked at (rr_same: every PObj of a DObj within npobj calls,
 * a pack model's ~9 PObjs a DObj in ~5 frames with both passes). The envelopes need no turn: every link of every
 * slot is checked each call. Not hashed: the vertex arrays past their first word (their length is in the lists).
 *
 * Once a frame: the game's frame loop calls colo_skin_frame (sdk.c colo_frame_wait_mode, both games). Between two of
 * its calls the game draws without running logic between its passes (both are layers of one GSgfx render), so a DObj
 * checked in the shadow pass is still that DObj in the main pass of the same frame: the check runs once a frame (and
 * only within one retrace, should a scene ever draw without the call), the joints' matrices are read once a frame
 * (each joint's mtx compared with what was read, so a joint the game moves between passes is read again), and a
 * DObj's blended matrices (all but vmtx) are worked out once a frame. Without the call: everything each call, as
 * before.
 *
 * The palette's sums are the game's, operation for operation (PSMTXConcat as host/mtx.c's NEON: ((a0*b0 + a1*b1) +
 * a2*b2) + a3; HSD_MtxScaledAdd as mtxneon.h: m = t*w, then + m), unfused (the host is built with -ffp-contract=off,
 * tools/link.py), so a native DObj's vertices land where the game's way puts them, bit for bit. The normal rows are
 * sign(det) * cofactors: the direction of the inverse transpose without a division (sms_gx normalises). On the
 * console (AArch64) with NEON, the same products and sums in the same order (mtx.c's concat, mtxneon.h's fmul then
 * fadd), so the same bits.
 * Test: games/tests/skin/host/run.sh. */
#include "colo.h"
#include "../ext/sms_gx/src/gx_skin.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__aarch64__)
#include "ldfneon.h"
#include "mtxneon.h"
#endif
#ifdef __SWITCH__
#include <switch/arm/counter.h>
static u64 skin_tick(void) { return armGetSystemTick(); }
#define SKIN_TICK_HZ 19200000.0
#else
#include <time.h>
static u64 skin_tick(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
#define SKIN_TICK_HZ 1e9
#endif
extern u32 colo_retrace_count(void);   /* (host/vi.c: retraces, no deterministic poll) */

/* why a DObj went the game's way. 1-9 are the game's (pobj.c colo_skin_dobj, same numbers there) */
enum {
    SR_NONE, SR_SHADOW, SR_NOT_ENVELOPE, SR_AOBJ, SR_METHOD, SR_NO_LIST, SR_TEXMTXIDX, SR_MANY_POBJS, SR_TEXGEN, SR_EMPTY,
    SR_WEIGHTS, SR_SETS, SR_JOINTS, SR_BAD_WEIGHT, SR_NO_JOINT, SR_DISPLAY, SR_RENDERER, SR_NO_MESH, SR_PENDING,
    SR_FAILED, SR_INCOMPLETE, SR_TABLE_FULL, SR_NO_MEMORY, SR_N
};
static const char* const sr_name[SR_N] = {
    "", "shadow pass", "not envelope", "animated PObj", "own PObj class", "no envelopes", "texture matrix index",
    "over 128 PObjs", "reflection or highlight", "no PObjs", "over 4 weights", "over 512 sets", "over 128 joints",
    "weight not finite", "joint or envelope matrix missing", "no display list", "renderer off", "no mesh free",
    "mesh being built", "mesh failed (waiting)", "mesh incomplete", "table full", "out of memory"};

enum { ST_NEW, ST_BUILDING, ST_READY, ST_REJECTED, ST_FAILED, ST_COUNTED };
enum { SKIN_TAB = 2048, SKIN_TAB_BITS = 11, SKIN_SWEEP_AT = 1536, SKIN_STALE = 600, SKIN_RETRY = 300, SKIN_TRIES = 3,
       SKIN_MAX_LINKS = 4, SKIN_MAX_JOINTS = 128 };

typedef struct {
    gptr pobj, display, verts, envl, pos, env0_jobj;
    u32 dl0, dl1, pos0;
    u16 n_display, flags;   /* (flags without POBJ_HIDDEN) */
    u32 hash;               /* (XD) the list and the vertex descriptors, for rr_same */
    u8 nslot, pos_at;       /* slots in the envelope list (<= 10); POS's place in verts (0xFF none) */
    u16 slot_env[GXSKIN_SLOTS];
} SkinPObj;
typedef struct { u8 n, single; u16 joint[SKIN_MAX_LINKS]; u32 w[SKIN_MAX_LINKS]; } SkinSet;   /* w: the weights' bits */
typedef struct {
    gptr dobj;              /* 0: slot empty */
    u32 mesh;               /* GXSkin id, 0 none */
    u8 state, tries, reason;
    u16 npobj, nenv, njoint;
    u16 rr;                 /* (XD) the PObj rr_same hashes next */
    u16 rs;                 /* the PObj whose envelope slots same() walks whole next */
    u32 since;              /* retrace the build was asked for / it failed */
    u32 seen;               /* retrace of the last call */
    u32 present[4];         /* PObjs the mesh has */
    u32 visible[4];         /* PObjs drawn this call (no POBJ_HIDDEN, not both culls), set by same() */
    u32 memo_epoch, memo_retrace;   /* the frame (colo_skin_frame) and retrace same() last said yes in */
    SkinPObj* p;            /* one block: p[npobj], env[nenv], joint[njoint], jclass[njoint] */
    SkinSet* env;
    gptr* joint;            /* (in the order the DObj's chains first name them) */
    u32* jclass;            /* each joint's first word (its HSD class) at the analysis, for colo_skin_joint */
    u8 stale;               /* colo_skin_joint found a joint that is no longer one: looked at again next call */
    f32* bc;                /* the sets' matrices without vmtx (12 floats each), made at bc_stamp in frame bc_key */
    u64 bc_key, bc_stamp;
    u32 bc_right[12];       /* (the right matrix's bits they were made with) */
    u8 bc_has_right;
} SkinEntry;

static SkinEntry s_tab[SKIN_TAB];
static u32 s_used;
static int s_mode = -1;
/* frames: colo_skin_frame counts them; while it never came, nothing is kept from one call to the next */
static u32 s_epoch, s_frames;
static int s_hooked;

/* counts since the last line */
static struct {
    u32 calls, native, native_shadow, recorded, draws, built, failed, freed, changed, rehashed, palettes;
    u32 checks_kept, joints, joints_kept, joints_spilled, sets, sets_kept;
    u32 counted_dobjs, counted_pobjs, counted_sets, max_sets, max_joints;
    u64 pal_bytes, ticks_b, ticks_p;   /* (every call timed: the counter is one register read) */
    u32 reason[SR_N];
} st;
static u32 s_stat_from, s_stat_frames;

int colo_skin_mode(void)
{
    if (s_mode < 0) {
        const char* e = getenv("COLO_NATIVE_SKIN");
        s_mode = e && *e ? atoi(e) : 0;
        if (s_mode < 0 || s_mode > 3) s_mode = 0;
        if (s_mode)
            colo_log("native skin: COLO_NATIVE_SKIN=%d (%s)\n", s_mode,
                     s_mode == 3 ? "counted only"
                     : s_mode == 2 ? "envelope DObjs drawn natively, main and shadow pass"
                                   : "envelope DObjs drawn natively, main pass");
        s_stat_from = colo_retrace_count();
    }
    return s_mode;
}

/* (sdk.c colo_frame_wait_mode: once a game frame, between frames) */
void colo_skin_frame(void)
{
    s_hooked = 1;
    if (++s_epoch == 0) s_epoch = 1;   /* (0: no frame) */
    s_frames++;
}

/* ---------------------------------------------------------------- frees sms_gx could not take at the time */
enum { SKIN_FREES = 256 };
static u32 s_frees[SKIN_FREES];
static u32 s_nfrees;
static void mesh_free(u32 id)
{
    if (!id) return;
    st.freed++;
    if (GXSkin_CanEmit()) { GXSkin_Free(id); return; }
    if (s_nfrees < SKIN_FREES) s_frees[s_nfrees++] = id;
    else colo_log("native skin: %u frees waiting, mesh %08x lost\n", s_nfrees, id);
}
static void frees_flush(void)
{
    if (!s_nfrees || !GXSkin_CanEmit()) return;
    for (u32 i = 0; i < s_nfrees; i++) GXSkin_Free(s_frees[i]);
    s_nfrees = 0;
}

/* ---------------------------------------------------------------- the table (linear probing, keyed by the DObj) */
static u32 slot_of(gptr dobj) { return (u32)(dobj >> 2) * 2654435761u >> (32 - SKIN_TAB_BITS); }
static SkinEntry* find(gptr dobj)
{
    for (u32 i = slot_of(dobj), k = 0; k < SKIN_TAB; k++, i = (i + 1) & (SKIN_TAB - 1)) {
        if (s_tab[i].dobj == dobj) return &s_tab[i];
        if (!s_tab[i].dobj) return NULL;
    }
    return NULL;
}
/* the entry's data and mesh gone, back to new */
static void drop(SkinEntry* e)
{
    if (s_mode != 3) mesh_free(e->mesh);
    e->mesh = 0;
    free(e->p);
    free(e->bc);
    e->p = NULL; e->env = NULL; e->joint = NULL; e->jclass = NULL; e->bc = NULL;
    e->npobj = e->nenv = e->njoint = 0;
    e->state = ST_NEW; e->tries = 0; e->reason = 0;
    e->memo_epoch = 0; e->rs = 0; e->stale = 0;
}
/* (backward shift: no tombstones, every chain stays unbroken) */
static void remove_at(u32 i)
{
    drop(&s_tab[i]);
    s_tab[i].dobj = 0;
    s_used--;
    for (u32 j = (i + 1) & (SKIN_TAB - 1); s_tab[j].dobj; j = (j + 1) & (SKIN_TAB - 1)) {
        const u32 h = slot_of(s_tab[j].dobj);
        /* j's entry may move to i when i lies on its probe path, from h to j (cyclically) */
        if (((j - h) & (SKIN_TAB - 1)) >= ((j - i) & (SKIN_TAB - 1))) {
            s_tab[i] = s_tab[j];
            memset(&s_tab[j], 0, sizeof s_tab[j]);
            i = j;
        }
    }
}
static void sweep(u32 now)
{
    /* (a removal may shift another entry into i, so i is looked at again; entries move only into holes at or after
     * i, or from before it around the table's end) */
    for (u32 i = 0; i < SKIN_TAB;)
        if (s_tab[i].dobj && now - s_tab[i].seen > SKIN_STALE) remove_at(i);
        else i++;
}
static SkinEntry* find_or_add(gptr dobj, u32 now)
{
    SkinEntry* e = find(dobj);
    if (e) return e;
    if (s_used >= SKIN_SWEEP_AT) sweep(now);
    if (s_used >= SKIN_TAB - 1) return NULL;
    u32 i = slot_of(dobj);
    while (s_tab[i].dobj) i = (i + 1) & (SKIN_TAB - 1);
    memset(&s_tab[i], 0, sizeof s_tab[i]);
    s_tab[i].dobj = dobj;
    s_used++;
    return &s_tab[i];
}

/* ---------------------------------------------------------------- what a DObj is */
static u32 rdbits(gptr a) { return rd32(a); }
/* n bytes at game address a lie in the memory the port maps from MEM1 (a pointer read from memory that may have been
 * given to something else since: an envelopemtx) */
#ifdef __SWITCH__
static int mapped(gptr a, u32 n) { return (u32)(a - MEM1_BASE) <= colo_mem_window - n; }
#else
static int mapped(gptr a, u32 n) { (void)a; (void)n; return 1; }   /* (the PC and the tests: all of it) */
#endif
static f32 bitsf(u32 v) { f32 f; memcpy(&f, &v, 4); return f; }
/* the game's test for "one joint": Colosseum weight >= 1.0F, XD >= 1.0f - FLT_EPSILON */
static int is_single(f32 w) { return COLO_XD ? w >= 1.0f - FLT_EPSILON : w >= 1.0F; }

/* analysis scratch (the game's thread only) */
static SkinPObj s_p[GXSKIN_MAX_POBJ];
static SkinSet s_env[GXSKIN_MAX_ENV];
static gptr s_joint[SKIN_MAX_JOINTS];
enum { SET_HASH = 1024 };
static u16 s_sethash[SET_HASH];   /* set index + 1, 0 empty */

static u32 set_hash(const SkinSet* s)
{
    u32 h = 2166136261u ^ s->n ^ (u32)s->single << 8;
    for (u32 l = 0; l < s->n; l++) h = (h ^ s->joint[l]) * 16777619u, h = (h ^ s->w[l]) * 16777619u;
    return h;
}
static int set_same(const SkinSet* a, const SkinSet* b)
{
    if (a->n != b->n || a->single != b->single) return 0;
    for (u32 l = 0; l < a->n; l++) if (a->joint[l] != b->joint[l] || a->w[l] != b->w[l]) return 0;
    return 1;
}

/* (XD) FNV-1a over a PObj's whole display list and its vertex descriptors up to GX_VA_NULL (at most 32) */
static u32 pobj_hash(gptr display, u32 n_display, gptr verts)
{
    u32 h = 2166136261u;
    if (display)
        for (u32 i = 0, n = n_display << 3; i < n; i++) h = (h ^ rd32(display + 4 * i)) * 16777619u;
    if (verts)
        for (u32 k = 0; k < 32; k++) {
            const gptr d = verts + 24 * k;
            if (rd32(d) == 0xFF) break;
            for (u32 w = 0; w < 6; w++) h = (h ^ rd32(d + 4 * w)) * 16777619u;
        }
    return h;
}

/* the PObj's fields the check compares, read from the game */
static void pobj_fields(gptr pobj, SkinPObj* q)
{
    memset(q, 0, sizeof *q);
    q->pobj = pobj;
    q->verts = rd32(pobj + 0x8);
    q->flags = (u16)(rd16(pobj + 0xC) & ~0x800u);
    q->n_display = rd16(pobj + 0xE);
    q->display = rd32(pobj + 0x10);
    q->envl = rd32(pobj + 0x14);
    q->pos_at = 0xFF;
    if (q->display && q->n_display) {
        q->dl0 = rd32(q->display);
        q->dl1 = rd32(q->display + ((u32)q->n_display << 5) - 4);
    }
    if (q->verts)
        for (u32 k = 0; k < 32; k++) {
            const u32 attr = rd32(q->verts + 24 * k);
            if (attr == 0xFF) break;
            if (attr == 9 /* GX_VA_POS */) { q->pos_at = (u8)k; q->pos = rd32(q->verts + 24 * k + 0x14); break; }
        }
    q->pos0 = q->pos ? rd32(q->pos) : 0;
    if (q->envl && rd32(q->envl + 4)) q->env0_jobj = rd32(rd32(q->envl + 4) + 4);
    if (COLO_XD) q->hash = pobj_hash(q->display, q->n_display, q->verts);
}

static u32 joint_index(gptr j, u32* nj)
{
    for (u32 i = 0; i < *nj; i++) if (s_joint[i] == j) return i;
    if (*nj == SKIN_MAX_JOINTS) return 0xFFFF;
    s_joint[*nj] = j;
    return (*nj)++;
}

/* reads the DObj into e; 0: not drawable natively (e->reason says why; e keeps the PObj fields so the check can
 * see when the DObj changes) */
static int analyze(SkinEntry* e, gptr dobj)
{
    u32 np = 0, nenv = 0, nj = 0, reason = 0;
    memset(s_sethash, 0, sizeof s_sethash);
    for (gptr p = rd32(dobj + 0xC); p; p = rd32(p + 4)) {
        if (np == GXSKIN_MAX_POBJ) { reason = SR_MANY_POBJS; break; }
        SkinPObj* q = &s_p[np++];
        pobj_fields(p, q);
        if (reason) continue;
        if (!q->display || q->n_display == 0) { reason = SR_DISPLAY; continue; }
        if (!q->envl) { reason = SR_NO_LIST; continue; }
        gptr list = q->envl;
        u32 k;
        for (k = 0; k < GXSKIN_SLOTS; k++) q->slot_env[k] = 0xFFFF;
        for (k = 0; k < GXSKIN_SLOTS && list && !reason; k++, list = rd32(list)) {
            SkinSet s;
            memset(&s, 0, sizeof s);
            gptr env = rd32(list + 4);
            if (!env) { reason = SR_NO_JOINT; break; }
            s.single = (u8)is_single(bitsf(rdbits(env + 8)));
            for (; env; env = rd32(env)) {
                if (s.n == SKIN_MAX_LINKS) { reason = SR_WEIGHTS; break; }
                const gptr j = rd32(env + 4);
                const u32 w = rdbits(env + 8);
                if (!j || !rd32(j + 0x78) || !mapped(rd32(j + 0x78), 48)) { reason = SR_NO_JOINT; break; }
                if (!isfinite(bitsf(w))) { reason = SR_BAD_WEIGHT; break; }
                const u32 ji = joint_index(j, &nj);
                if (ji == 0xFFFF) { reason = SR_JOINTS; break; }
                s.joint[s.n] = (u16)ji; s.w[s.n] = w; s.n++;
                if (s.single) break;   /* (the game reads only the first link then) */
            }
            if (reason) break;
            u32 h = set_hash(&s) & (SET_HASH - 1);
            while (s_sethash[h] && !set_same(&s_env[s_sethash[h] - 1], &s)) h = (h + 1) & (SET_HASH - 1);
            if (!s_sethash[h]) {
                if (nenv == GXSKIN_MAX_ENV) { reason = SR_SETS; break; }
                s_env[nenv] = s;
                s_sethash[h] = (u16)++nenv;
            }
            q->slot_env[k] = (u16)(s_sethash[h] - 1);
        }
        q->nslot = (u8)k;
    }
    if (!np && !reason) reason = SR_EMPTY;
    free(e->p);
    const size_t bytes = np * sizeof(SkinPObj) + (reason ? 0 : nenv * sizeof(SkinSet) + nj * (sizeof(gptr) + sizeof(u32)));
    e->p = (SkinPObj*)malloc(bytes ? bytes : 1);
    if (!e->p) {   /* (an opt-in speed-up does not end the game: the game's way, looked at again next call) */
        colo_log("native skin: no memory for a DObj's %u bytes\n", (unsigned)bytes);
        e->npobj = e->nenv = e->njoint = 0; e->env = NULL; e->joint = NULL; e->jclass = NULL;
        e->reason = SR_NO_MEMORY;
        return 0;
    }
    memcpy(e->p, s_p, np * sizeof(SkinPObj));
    e->npobj = (u16)np;
    e->env = NULL; e->joint = NULL; e->jclass = NULL; e->nenv = e->njoint = 0;
    if (reason) { e->reason = (u8)reason; return 0; }
    e->env = (SkinSet*)(e->p + np);
    memcpy(e->env, s_env, nenv * sizeof(SkinSet));
    e->joint = (gptr*)(e->env + nenv);
    memcpy(e->joint, s_joint, nj * sizeof(gptr));
    e->jclass = (u32*)(e->joint + nj);
    for (u32 i = 0; i < nj; i++) e->jclass[i] = rd32(s_joint[i]);
    e->nenv = (u16)nenv; e->njoint = (u16)nj;
    return 1;
}

/* the PObj's envelope list against the sets it was made of: every slot, every link the game reads */
static int slots_same(const SkinEntry* e, const SkinPObj* q)
{
    gptr list = q->envl;
    for (u32 k = 0; k < q->nslot; k++, list = rd32(list)) {
        if (!list) return 0;
        const SkinSet* s = &e->env[q->slot_env[k]];
        gptr env = rd32(list + 4);
        for (u32 l = 0; l < s->n; l++, env = rd32(env))
            if (!env || rd32(env + 4) != e->joint[s->joint[l]] || rdbits(env + 8) != s->w[l]) return 0;
        if (!s->single && env) return 0;   /* (a link more) */
    }
    return q->nslot == GXSKIN_SLOTS || !list;   /* (a slot more than seen would be drawn by the game) */
}
/* is the DObj still what e says? Fills e->visible. (POBJ_HIDDEN may change: it only says what is drawn.)
 * Every PObj's own fields and the first joint of its first slot each call; its envelope slots whole (slots_same: the
 * chains are scattered small blocks, ~22 us a DObj on the console) only for one PObj a call, in turn. Safe because a
 * PObj's envelope chains are written only while it is loaded (pobj.c loadEnvelopeDesc, resolveEnvelope from
 * HSD_JObjLoadJoint; XD pobj.cpp the same), before it is first drawn, and freed with it: a live PObj's chains never
 * change. What the turn is for is a PObj freed without DObjRelease (XD frees whole heaps) and another made at the same
 * addresses: list, descriptors, positions, envelope list and the first joint all where they were, but another joint
 * deeper in. The JObjs of a model are made in one go, so with the first joint where it was the others are too; if
 * not, the turn sees it within npobj full checks (one a frame with colo_skin_frame), and until then the palette reads
 * joints that are still in mapped memory (mapped() below). */
static int same(SkinEntry* e, gptr dobj)
{
    memset(e->visible, 0, sizeof e->visible);
    const u32 whole = e->rs < e->npobj ? e->rs : 0;
    gptr p = rd32(dobj + 0xC);
    for (u32 i = 0; i < e->npobj; i++, p = rd32(p + 4)) {
        const SkinPObj* q = &e->p[i];
        if (p != q->pobj) return 0;
        const u32 flags = rd16(p + 0xC);
        if (rd32(p + 0x8) != q->verts || (u16)(flags & ~0x800u) != q->flags || rd16(p + 0xE) != q->n_display ||
            rd32(p + 0x10) != q->display || rd32(p + 0x14) != q->envl)
            return 0;
        if (q->display && q->n_display &&
            (rd32(q->display) != q->dl0 || rd32(q->display + ((u32)q->n_display << 5) - 4) != q->dl1))
            return 0;
        if (q->pos_at != 0xFF && (rd32(q->verts + 24u * q->pos_at + 0x14) != q->pos || (q->pos && rd32(q->pos) != q->pos0)))
            return 0;
        if (q->envl && (!rd32(q->envl + 4) || rd32(rd32(q->envl + 4) + 4) != q->env0_jobj)) return 0;
        if (e->env && i == whole && !slots_same(e, q)) return 0;
        if (!(flags & 0x800) && (flags & 0xC000) != 0xC000) e->visible[i >> 5] |= 1u << (i & 31);
    }
    if (p) return 0;
    e->rs = (u16)(whole + 1);
    return 1;
}

/* same() said yes in this frame and retrace, and the DObj still starts with the same PObj: no logic ran since (see the
 * top), so it still would */
static int checked(const SkinEntry* e, gptr dobj, u32 now)
{
    return s_hooked && e->memo_epoch == s_epoch && e->memo_retrace == now && e->npobj && rd32(dobj + 0xC) == e->p[0].pobj;
}

/* (XD, after same() said yes) the next PObj's whole list and descriptors against their hash */
static int rr_same(SkinEntry* e)
{
    if (!COLO_XD || !e->npobj) return 1;
    if (e->rr >= e->npobj) e->rr = 0;
    const SkinPObj* q = &e->p[e->rr++];
    return pobj_hash(q->display, q->n_display, q->verts) == q->hash;
}

/* ---------------------------------------------------------------- the line every 10 s */
/* per game frame when colo_skin_frame counts them (the game's work is what a frame costs), else per retrace */
static void stats(u32 now)
{
    if (now - s_stat_from < 600) return;
    const u32 frames = s_frames - s_stat_frames;
    const int per_frame = s_hooked && frames;
    const double r = per_frame ? frames : now - s_stat_from;
    const char* unit = per_frame ? "game frame" : "retrace";
    char why[512];
    int at = 0;
    why[0] = 0;
    for (u32 k = 1; k < SR_N; k++)
        if (st.reason[k] && at < (int)sizeof why - 64)
            at += snprintf(why + at, sizeof why - at, "%s%s %.1f", at ? ", " : "", sr_name[k], st.reason[k] / r);
    const double ms_b = (double)st.ticks_b / SKIN_TICK_HZ * 1000.0 / r, ms_p = (double)st.ticks_p / SKIN_TICK_HZ * 1000.0 / r;
    if (s_mode == 3)
        colo_log("native skin: counted only, a %s (%u frames, %u retraces): %.1f DObjs looked at (%.1f checks kept from "
                 "the other pass), %.1f would be native (%.1f PObjs, %.1f weight sets; largest DObj %u sets, %u joints), "
                 "%.1f changed (%u by the list hash); the game's way because: %s; %u in the table; host %.3f ms a %s\n",
                 unit, frames, now - s_stat_from, st.calls / r, st.checks_kept / r, st.counted_dobjs / r,
                 st.counted_pobjs / r, st.counted_sets / r, st.max_sets, st.max_joints, st.changed / r, st.rehashed,
                 at ? why : "-", s_used, ms_b, unit);
    else
        colo_log("native skin: a %s (%u frames, %u retraces): %.1f DObjs native (%.1f in the shadow pass; %.1f draws), "
                 "%.1f recorded, %.1f the game's way, %.1f changed (%u by the list hash); meshes %u built, %u failed, %u "
                 "freed; palette %.1f KB a %s; host %.3f ms a %s (begin %.3f, palette %.3f; checks kept %.1f of %.1f, "
                 "joints read %.1f of %.1f (%.1f past the table), sets kept %.1f of %.1f); the game's way because: %s; %u in the "
                 "table\n",
                 unit, frames, now - s_stat_from, st.native / r, st.native_shadow / r, st.draws / r, st.recorded / r,
                 (st.calls - st.native - st.recorded) / r, st.changed / r, st.rehashed, st.built, st.failed, st.freed,
                 st.pal_bytes / r / 1024.0, unit, ms_b + ms_p, unit, ms_b, ms_p, st.checks_kept / r, st.calls / r,
                 (st.joints - st.joints_kept) / r, st.joints / r, st.joints_spilled / r, st.sets_kept / r, st.sets / r, at ? why : "-", s_used);
    memset(&st, 0, sizeof st);
    s_stat_from = now;
    s_stat_frames = s_frames;
}

/* (game, pobj.c) a DObj the game sends its own way before it gets here; the reasons are SR_* */
void colo_skin_reject(u32 reason)
{
    if (reason < SR_N) st.reason[reason]++;
}

static u32 fail(SkinEntry* e, u32 now)
{
    mesh_free(e->mesh);
    e->mesh = 0;
    st.failed++;
    if (e->tries >= SKIN_TRIES) { e->state = ST_REJECTED; e->reason = SR_FAILED; }
    else { e->state = ST_FAILED; e->since = now; }
    st.reason[SR_FAILED]++;
    return 0;
}
static u32 start_build(SkinEntry* e, u32 now)
{
    u32 id = GXSkin_MeshNew();
    if (!id) {   /* (sms_gx full: meshes of DObjs not seen for 10 s, gone without DObjRelease, given back first) */
        const gptr dobj = e->dobj;
        sweep(now);
        e = find(dobj);   /* (the sweep may have moved it) */
        id = GXSkin_MeshNew();
    }
    if (!id) { e->state = ST_FAILED; e->since = now; st.reason[SR_NO_MESH]++; return 0; }   /* (not a try) */
    e->mesh = id;
    e->tries++;
    e->state = ST_BUILDING;
    e->since = now;
    st.recorded++;
    return 1;
}

static u32 begin(gptr dobj, u32 flags)
{
    const u32 now = colo_retrace_count();
    stats(now);
    st.calls++;
    if ((flags & 2) && s_mode != 2) { st.reason[SR_SHADOW]++; return 0; }   /* (modes 1 and 3: the game's) */
    if (s_mode != 3) {
        if (!GXSkin_CanEmit()) { st.reason[SR_RENDERER]++; return 0; }
        frees_flush();
    }
    SkinEntry* e = find_or_add(dobj, now);
    if (!e) { st.reason[SR_TABLE_FULL]++; return 0; }
    e->seen = now;
    if (e->state != ST_NEW) {
        if (e->stale) { st.changed++; drop(e); }
        else if (checked(e, dobj, now)) st.checks_kept++;   /* (visible as then) */
        else if (!same(e, dobj)) { st.changed++; drop(e); }
        else if (e->state != ST_REJECTED && !rr_same(e)) { st.changed++; st.rehashed++; drop(e); }
        else { e->memo_epoch = s_epoch; e->memo_retrace = now; }
    }
    if (e->state == ST_NEW) {
        if (!analyze(e, dobj)) e->state = ST_REJECTED;
        else e->state = s_mode == 3 ? ST_COUNTED : ST_FAILED;   /* (FAILED with since 0 below: build now) */
        e->since = now - SKIN_RETRY;
        if (e->state != ST_REJECTED) same(e, dobj);   /* (visible) */
        e->memo_epoch = s_epoch; e->memo_retrace = now;   /* (just read whole: as checked) */
    }
    switch (e->state) {
    case ST_COUNTED:
        st.counted_dobjs++;
        st.counted_pobjs += e->npobj;
        st.counted_sets += e->nenv;
        if (e->nenv > st.max_sets) st.max_sets = e->nenv;
        if (e->njoint > st.max_joints) st.max_joints = e->njoint;
        return 0;
    case ST_REJECTED:
        st.reason[e->reason]++;
        return 0;
    case ST_FAILED:
        if (now - e->since < SKIN_RETRY) { st.reason[SR_FAILED]++; return 0; }
        return start_build(e, now);
    case ST_BUILDING: {
        u32 present[4] = {0, 0, 0, 0};
        const u32 s = GXSkin_MeshState(e->mesh, present);
        if (s == GXSKIN_PENDING) {
            if (now - e->since > SKIN_RETRY) return fail(e, now);   /* (its BUILD never came) */
            st.reason[SR_PENDING]++;
            return 0;
        }
        if (s != GXSKIN_READY) return fail(e, now);
        memcpy(e->present, present, sizeof present);
        e->state = ST_READY;
        st.built++;
    }   /* fall through */
    case ST_READY:
        for (u32 w = 0; w < 4; w++)
            if (e->visible[w] & ~e->present[w]) {   /* a PObj the mesh lacks (hidden as it was built, or not cached) */
                mesh_free(e->mesh);
                e->mesh = 0;
                if (e->tries >= SKIN_TRIES) { e->state = ST_REJECTED; e->reason = SR_INCOMPLETE; st.reason[SR_INCOMPLETE]++; return 0; }
                return start_build(e, now);
            }
        st.native++;
        if (flags & 2) st.native_shadow++;
        return (u32)(e - s_tab) + 2;
    }
    return 0;
}

/* (game, pobj.c) the start of a DObj, after its material. flags: bit0 normals (SETUP_NORMAL), bit1 the shadow pass,
 * bit2 the JObj is lit. 0: the game's way; 1: the game's way, then colo_skin_record; > 1: a handle for palette/draw */
u32 colo_skin_begin(gptr dobj, u32 flags)
{
    if (colo_skin_mode() == 0 || !dobj) return 0;
    const u64 t0 = skin_tick();
    const u32 r = begin(dobj, flags);
    st.ticks_b += skin_tick() - t0;   /* (a stats line in begin is in it: once in 10 s) */
    return r;
}

static SkinEntry* of_handle(u32 h)
{
    if (h < 2 || h - 2 >= SKIN_TAB) return NULL;
    SkinEntry* e = &s_tab[h - 2];
    return e->dobj && e->state == ST_READY && e->mesh ? e : NULL;
}

/* (game, pobj.c) after the game's own loop of a DObj begin said 1 to: the mesh is built from the lists just drawn */
void colo_skin_record(gptr dobj)
{
    static GXSkinPObj bp[GXSKIN_MAX_POBJ];
    if (s_mode != 1 && s_mode != 2) return;
    SkinEntry* e = find(dobj);
    if (!e || e->state != ST_BUILDING || !e->mesh || !GXSkin_CanEmit()) return;   /* (a lost BUILD times out) */
    for (u32 i = 0; i < e->npobj; i++) {
        const SkinPObj* q = &e->p[i];
        bp[i].dl_phys = q->display - MEM1_BASE;   /* (ptrToPhys(G(display)): sms_gx's view of memory is G(MEM1_BASE)) */
        bp[i].dl_size = (u32)q->n_display << 5;
        memcpy(bp[i].slot_env, q->slot_env, sizeof bp[i].slot_env);
    }
    GXSkin_Build(e->mesh, e->npobj, bp);
}

/* ---------------------------------------------------------------- the palette */
typedef f32 M34[3][4];
static void ldm(gptr a, M34 m) { for (u32 i = 0; i < 12; i++) m[i >> 2][i & 3] = rdf32(a + 4 * i); }
#if defined(__aarch64__)
/* PSMTXConcat as host/mtx.c's NEON one, on native floats: ab = a b, each row ((B0*a0 + B1*a1) + B2*a2) + (0, 0, 0, a3);
 * ab may be a or b */
static void concat(const M34 a, const M34 b, M34 ab)
{
    const float32x4_t B0 = vld1q_f32(b[0]), B1 = vld1q_f32(b[1]), B2 = vld1q_f32(b[2]);
    float32x4_t R[3];
    for (int i = 0; i < 3; i++) {   /* (all read before any is stored) */
        const float32x4_t A = vld1q_f32(a[i]);
        float32x4_t r = vaddq_f32(vmulq_n_f32(B0, vgetq_lane_f32(A, 0)), vmulq_n_f32(B1, vgetq_lane_f32(A, 1)));
        r = vaddq_f32(r, vmulq_n_f32(B2, vgetq_lane_f32(A, 2)));
        R[i] = vaddq_f32(r, vsetq_lane_f32(vgetq_lane_f32(A, 3), vdupq_n_f32(0.0f), 3));
    }
    vst1q_f32(ab[0], R[0]); vst1q_f32(ab[1], R[1]); vst1q_f32(ab[2], R[2]);
}
/* HSD_MtxScaledAdd(je, m, m, w) as mtxneon.h: m = je * w, then + m, a row at a time */
static void scaled_add(const M34 je, f32 w, M34 m)
{
    for (int i = 0; i < 3; i++) {
        float32x4_t r;
        __asm__("fmul %0.4s, %1.4s, %2.s[0]\n\tfadd %0.4s, %0.4s, %3.4s"
                : "=&w"(r) : "w"(vld1q_f32(je[i])), "w"(w), "w"(vld1q_f32(m[i])));
        vst1q_f32(m[i], r);
    }
}
/* 12 big-endian words to native floats (bytes only) */
static void ldm_raw(const u32* raw, M34 m) { colo_ldf4((const u8*)raw, &m[0][0], 12); }
#else
/* PSMTXConcat as host/mtx.c's NEON one: ab = a b, each row ((a0*B0 + a1*B1) + a2*B2) + (0, 0, 0, a3); ab may be a or b */
static void concat(const M34 a, const M34 b, M34 ab)
{
    M34 r;
    for (u32 i = 0; i < 3; i++)
        for (u32 j = 0; j < 4; j++) {
            f32 x = a[i][0] * b[0][j];
            const f32 y = a[i][1] * b[1][j];
            x = x + y;
            const f32 z = a[i][2] * b[2][j];
            x = x + z;
            r[i][j] = x + (j == 3 ? a[i][3] : 0.0f);
        }
    memcpy(ab, r, sizeof r);
}
static void scaled_add(const M34 je, f32 w, M34 m)
{
    for (u32 i = 0; i < 3; i++)
        for (u32 j = 0; j < 4; j++) { const f32 t = je[i][j] * w; m[i][j] = t + m[i][j]; }
}
static void ldm_raw(const u32* raw, M34 m) { for (u32 i = 0; i < 12; i++) { const u32 v = __builtin_bswap32(raw[i]); memcpy(&m[i >> 2][i & 3], &v, 4); } }
#endif
/* the palette row of camera-space matrix t: 3 position rows, 3 normal rows (w 0). t is the row's own first 12 floats
 * (the concat writes them there) or another matrix. */
#if defined(__aarch64__)
/* The same products and differences as the scalar one below, lane for lane: normal row r is the cross product of the
 * rows after it (row 0 = t1 x t2, row 1 = t2 x t0, row 2 = t0 x t1), a.y*b.z - a.z*b.y and so on, each product an fmul,
 * then an fsub (unfused: -ffp-contract=off); det = (t00*c00 + t01*c01) + t02*c02; the sign flipped as fneg would. */
static inline float32x4_t yzx(float32x4_t a) { return vcopyq_laneq_f32(vextq_f32(a, a, 1), 2, a, 0); }
static inline float32x4_t zxy(float32x4_t a)
{
    return vcopyq_laneq_f32(vcopyq_laneq_f32(vextq_f32(a, a, 2), 1, a, 0), 2, a, 1);
}
static void put_set(f32* o, const M34 t)
{
    const float32x4_t r0 = vld1q_f32(t[0]), r1 = vld1q_f32(t[1]), r2 = vld1q_f32(t[2]);
    if (o != &t[0][0]) { vst1q_f32(o, r0); vst1q_f32(o + 4, r1); vst1q_f32(o + 8, r2); }
    const float32x4_t a0 = yzx(r0), b0 = zxy(r0), a1 = yzx(r1), b1 = zxy(r1), a2 = yzx(r2), b2 = zxy(r2);
    float32x4_t c0 = vsubq_f32(vmulq_f32(a1, b2), vmulq_f32(b1, a2));
    float32x4_t c1 = vsubq_f32(vmulq_f32(a2, b0), vmulq_f32(b2, a0));
    float32x4_t c2 = vsubq_f32(vmulq_f32(a0, b1), vmulq_f32(b0, a1));
    const float32x4_t p = vmulq_f32(r0, c0);
    const f32 det = (vgetq_lane_f32(p, 0) + vgetq_lane_f32(p, 1)) + vgetq_lane_f32(p, 2);
    const uint32x4_t flip = vdupq_n_u32(det < 0.0f ? 0x80000000u : 0u);
    c0 = vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(c0), flip));
    c1 = vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(c1), flip));
    c2 = vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(c2), flip));
    vst1q_f32(o + 12, vsetq_lane_f32(0.0f, c0, 3));
    vst1q_f32(o + 16, vsetq_lane_f32(0.0f, c1, 3));
    vst1q_f32(o + 20, vsetq_lane_f32(0.0f, c2, 3));
}
#else
static void put_set(f32* o, const M34 t)
{
    if (o != &t[0][0]) memcpy(o, t, 12 * sizeof(f32));
    const f32 c00 = t[1][1] * t[2][2] - t[1][2] * t[2][1], c01 = t[1][2] * t[2][0] - t[1][0] * t[2][2],
              c02 = t[1][0] * t[2][1] - t[1][1] * t[2][0];
    const f32 c10 = t[0][2] * t[2][1] - t[0][1] * t[2][2], c11 = t[0][0] * t[2][2] - t[0][2] * t[2][0],
              c12 = t[0][1] * t[2][0] - t[0][0] * t[2][1];
    const f32 c20 = t[0][1] * t[1][2] - t[0][2] * t[1][1], c21 = t[0][2] * t[1][0] - t[0][0] * t[1][2],
              c22 = t[0][0] * t[1][1] - t[0][1] * t[1][0];
    const f32 det = t[0][0] * c00 + t[0][1] * c01 + t[0][2] * c02;
    const f32 s = det < 0.0f ? -1.0f : 1.0f;
    const f32 n[12] = {s * c00, s * c01, s * c02, 0.0f, s * c10, s * c11, s * c12, 0.0f, s * c20, s * c21, s * c22, 0.0f};
    memcpy(o + 12, n, sizeof n);
}
#endif

/* The joints' matrices of this frame (s_jkey: the frame, or this call alone without colo_skin_frame): a joint's mtx
 * as read and mtx * envelopemtx, kept while its mtx's bits and its envelopemtx pointer stay the same. stamp: when it
 * was worked out (a set made before it is out of date). The DObjs of a model share its joints, its passes all.
 * Open addressing within a frame: an entry of an older key is free, nothing of this key is ever put out, so a joint
 * stays found for the whole frame and every pointer handed out stays good for the call. (It was one place a joint:
 * with ~300 joints in 1024 places a quarter shared theirs, and a DObj of 30 joints nearly always had one put out
 * between the passes, so the other pass made its sets again: Phenac battle, mode 2, 174 of 1806 sets kept.) A joint
 * that finds no free place within JC_PROBES is worked out for the call alone (spill, per joint index). */
enum { JC_BITS = 11, JC_N = 1 << JC_BITS, JC_PROBES = 32 };
typedef struct { gptr j, em; u64 key, stamp; u32 raw[12]; M34 jm, je; } JointMtx;
static JointMtx s_jc[JC_N];
static JointMtx s_jspill[SKIN_MAX_JOINTS];
static u64 s_jkey, s_calls, s_stamp;

static void joint_fill(JointMtx* c, gptr jo, gptr em, const u32* raw)
{
    c->j = jo; c->key = s_jkey; c->em = em;
    memcpy(c->raw, raw, sizeof c->raw);
    ldm_raw(raw, c->jm);
    if (em && mapped(em, 48)) { M34 m; ldm(em, m); concat(c->jm, m, c->je); }
    else memcpy(c->je, c->jm, sizeof(M34));   /* (checked at the analysis; the game would read address 0) */
    c->stamp = ++s_stamp;
}
/* the joint's matrices of this frame (index: its place in the DObj's joints, for the spill) */
static const JointMtx* joint_mtx(gptr jo, u32 index)
{
    u32 raw[12];
    memcpy(raw, (const void*)G(jo + 0x44), sizeof raw);   /* (as stored: compared, then swapped) */
    const gptr em = rd32(jo + 0x78);
    st.joints++;
    const u32 h = (u32)(jo >> 2) * 2654435761u >> (32 - JC_BITS);
    for (u32 k = 0; k < JC_PROBES; k++) {
        JointMtx* c = &s_jc[(h + k) & (JC_N - 1)];
        if (c->key != s_jkey) { joint_fill(c, jo, em, raw); return c; }   /* (free: not found before it) */
        if (c->j != jo) continue;
        if (c->em != em || memcmp(c->raw, raw, sizeof raw) != 0) joint_fill(c, jo, em, raw);   /* (moved since) */
        else st.joints_kept++;
        return c;
    }
    JointMtx* c = &s_jspill[index];
    joint_fill(c, jo, em, raw);
    st.joints_spilled++;
    return c;
}

static f32 s_rows[GXSKIN_MAX_ENV * GXSKIN_ENV_FLOATS] __attribute__((aligned(16)));
static const JointMtx* s_jp[SKIN_MAX_JOINTS];
static M34 s_b[GXSKIN_MAX_ENV];   /* (the sets' matrices when e->bc can't be had) */

/* the palette of e into rows (also the test's way in). The sets' matrices without vmtx (B = blend of J.mtx *
 * envelopemtx, times right) are kept in e->bc for the frame: another pass's palette (its own vmtx) takes them while
 * none of the DObj's joints was worked out again since and right is the same */
static void palette_rows(SkinEntry* e, gptr vmtx, gptr right, f32* rows)
{
    M34 v, rt;
    u32 rraw[12];
    s_jkey = s_hooked ? s_epoch : (1ull << 63) | ++s_calls;
    ldm(vmtx, v);
    if (right) { memcpy(rraw, (const void*)G(right), sizeof rraw); ldm_raw(rraw, rt); }
    u64 newest = 0;
    for (u32 j = 0; j < e->njoint; j++) {
        s_jp[j] = joint_mtx(e->joint[j], j);
        if (s_jp[j]->stamp > newest) newest = s_jp[j]->stamp;
    }
    st.sets += e->nenv;
    M34* b = e->bc ? (M34*)e->bc : NULL;
    if (b && e->bc_key == s_jkey && newest <= e->bc_stamp && e->bc_has_right == (right != 0) &&
        (!right || memcmp(e->bc_right, rraw, sizeof rraw) == 0)) {
        st.sets_kept += e->nenv;
    } else {
        if (!b && s_hooked) b = (M34*)(e->bc = (f32*)malloc(e->nenv * sizeof(M34)));
        if (!b) b = s_b;
        for (u32 k = 0; k < e->nenv; k++) {
            const SkinSet* s = &e->env[k];
            if (s->single) {
                if (!right) { memcpy(b[k], s_jp[s->joint[0]]->jm, sizeof(M34)); continue; }   /* (J.mtx alone) */
                memcpy(b[k], s_jp[s->joint[0]]->je, sizeof(M34));
            } else {
                memset(b[k], 0, sizeof(M34));   /* (+0.0f each: the game's 0.0F) */
                for (u32 l = 0; l < s->n; l++) scaled_add(s_jp[s->joint[l]]->je, bitsf(s->w[l]), b[k]);
            }
            if (right) concat(b[k], rt, b[k]);
        }
        if (b != s_b) {
            e->bc_key = s_jkey; e->bc_stamp = s_stamp; e->bc_has_right = right != 0;
            if (right) memcpy(e->bc_right, rraw, sizeof rraw);
        }
    }
    for (u32 k = 0; k < e->nenv; k++) {   /* (the position rows made in place: no copy) */
        f32* o = rows + k * GXSKIN_ENV_FLOATS;
        concat(v, b[k], *(M34*)o);
        put_set(o, *(const M34*)o);
    }
}

/* (game, pobj.c) vmtx as HSD_DObjDisp has it; right: _HSD_mkEnvelopeModelNodeMtx's, 0 for none */
void colo_skin_palette(u32 handle, gptr vmtx, gptr right)
{
    SkinEntry* e = of_handle(handle);
    if (!e || !vmtx) return;
    const u64 t0 = skin_tick();
    palette_rows(e, vmtx, right, s_rows);
    GXSkin_Palette(e->mesh, 0, e->nenv, s_rows);
    st.palettes++;
    st.pal_bytes += (u64)e->nenv * GXSKIN_ENV_FLOATS * 4;
    st.ticks_p += skin_tick() - t0;
}

/* (game, pobj.c) the DObj's joints, for HSD_JObjSetupMatrix before the palette: each once, in the order its chains
 * first name them (the game's loop over every link of every slot sets up the same joints; a joint set up once is
 * clean, and a matrix depends only on the tree, not on the order joints are brought up to date). A joint whose first
 * word is no longer the HSD class it had (freed and given to something else: see same()) is left out, 0, and the
 * DObj is looked at again at its next call; the palette reads it only (mapped). */
u32 colo_skin_njoint(u32 handle)
{
    const SkinEntry* e = of_handle(handle);
    return e ? e->njoint : 0;
}
gptr colo_skin_joint(u32 handle, u32 i)
{
    SkinEntry* e = of_handle(handle);
    if (!e || i >= e->njoint) return 0;
    const gptr j = e->joint[i];
    if (rd32(j) != e->jclass[i]) { e->stale = 1; e->memo_epoch = 0; return 0; }
    return j;
}

/* (game, pobj.c) in the shadow pass: the main pass of this frame found the DObj fit (colo_skin_unfit) and the host
 * drew it; nothing ran between the passes, so it still is */
int colo_skin_fit_kept(gptr dobj)
{
    const SkinEntry* e = s_mode == 1 || s_mode == 2 ? find(dobj) : NULL;
    return e && e->state == ST_READY && !e->stale && checked(e, dobj, colo_retrace_count());
}

/* (game, pobj.c) PObjs first .. first + count - 1 of the DObj, with the cull mode the game just set */
void colo_skin_draw(u32 handle, u32 first, u32 count)
{
    SkinEntry* e = of_handle(handle);
    if (!e || !count || first >= e->npobj || count > e->npobj - first) return;
    GXSkin_Draw(e->mesh, first, count);
    st.draws++;
}

/* (game, dobj_exact_80198F7C.c DObjRelease) the DObj is going away */
void colo_skin_forget(gptr dobj)
{
    if (s_mode <= 0 || !dobj) return;
    SkinEntry* e = find(dobj);
    if (e) remove_at((u32)(e - s_tab));
}
