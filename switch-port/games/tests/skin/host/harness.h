/* Shared by palette_test.c and validity_test.c: host/nativeskin.c built into the test, a big-endian game memory at a
 * fixed address (guest address = host address, as colo.h's G() is off the Switch), sms_gx's gx_skin.h replaced by a
 * stub that records each call, and builders for HSD DObjs / PObjs / envelopes / JObjs with Colosseum's layout
 * (include/hsd/hsd_pobj.h, hsd_jobj.h). */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

/* (low enough for ASan's shadow on x86-64; the real 0x80000000 is inside it) */
#define TMEM 0x10000000u
#define TMEM_SIZE (64u << 20)

static unsigned t_fails;
#define CHECK(c, ...) do { if (!(c)) { t_fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* ---------------------------------------------------------------- the host's world */
static uint32_t t_now = 1000;
static char t_lastlog[2048];
static unsigned t_logs;
uint32_t colo_retrace_count(void) { return t_now; }
void colo_log(const char* fmt, ...)
{
    va_list a; va_start(a, fmt); vsnprintf(t_lastlog, sizeof t_lastlog, fmt, a); va_end(a);
    t_logs++;
    if (getenv("SKIN_TEST_LOG")) fputs(t_lastlog, stderr);
}
void colo_fatal(const char* fmt, ...)
{
    va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a);
    abort();
}

/* ---------------------------------------------------------------- sms_gx stub */
#include "../../../src/ext/sms_gx/src/gx_skin.h"
static int t_can_emit = 1;
static uint32_t t_next_id = 0x10001, t_mesh_state = GXSKIN_READY, t_present[4] = {~0u, ~0u, ~0u, ~0u};
static int t_new_fails;
static unsigned t_n_new, t_n_state, t_n_build, t_n_pal, t_n_draw, t_n_free;
static uint32_t t_last_free, t_build_id, t_build_n, t_pal_id, t_pal_n, t_draw_id, t_draw_first, t_draw_count;
static GXSkinPObj t_build[GXSKIN_MAX_POBJ];
static float t_pal[GXSKIN_MAX_ENV * GXSKIN_ENV_FLOATS];
static unsigned t_gx_calls(void) { return t_n_new + t_n_state + t_n_build + t_n_pal + t_n_draw + t_n_free; }
int GXSkin_CanEmit(void) { return t_can_emit; }
uint32_t GXSkin_MeshNew(void) { t_n_new++; return t_new_fails ? 0 : t_next_id++; }
uint32_t GXSkin_MeshState(uint32_t id, uint32_t present[4])
{
    (void)id; t_n_state++;
    if (t_mesh_state == GXSKIN_READY) memcpy(present, t_present, sizeof t_present);
    return t_mesh_state;
}
void GXSkin_Build(uint32_t id, uint32_t npobj, const GXSkinPObj* p)
{
    t_n_build++; t_build_id = id; t_build_n = npobj;
    memcpy(t_build, p, npobj * sizeof *p);
}
void GXSkin_Palette(uint32_t id, uint32_t first_env, uint32_t nenv, const float* rows)
{
    t_n_pal++; t_pal_id = id; t_pal_n = nenv;
    memcpy(t_pal + first_env * GXSKIN_ENV_FLOATS, rows, nenv * GXSKIN_ENV_FLOATS * sizeof(float));
}
void GXSkin_Draw(uint32_t id, uint32_t first, uint32_t count) { t_n_draw++; t_draw_id = id; t_draw_first = first; t_draw_count = count; }
void GXSkin_Free(uint32_t id) { t_n_free++; t_last_free = id; }

#include "../../../src/host/nativeskin.c"

/* ---------------------------------------------------------------- game memory */
static uint32_t t_brk = TMEM + 0x100;
static void mem_init(void)
{
    if (mmap((void*)(uintptr_t)TMEM, TMEM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED) {
        perror("mmap"); exit(2);
    }
}
static uint32_t galloc(uint32_t n)
{
    const uint32_t a = (t_brk + 31) & ~31u;
    t_brk = a + n;
    if (t_brk > TMEM + TMEM_SIZE) { fprintf(stderr, "test memory full\n"); exit(2); }
    memset((void*)(uintptr_t)a, 0, n);
    return a;
}
static void w32(uint32_t a, uint32_t v) { wr32(a, v); }
static void w16(uint32_t a, uint16_t v) { wr16(a, v); }
static void wf(uint32_t a, float f) { wrf32(a, f); }
static uint32_t fbits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }

static uint64_t t_seed = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { t_seed ^= t_seed << 13; t_seed ^= t_seed >> 7; t_seed ^= t_seed << 17; return (uint32_t)t_seed; }
static float rndf(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() >> 8) / 16777216.0f; }

static uint32_t new_mtx(float scale)
{
    const uint32_t m = galloc(48);
    for (int i = 0; i < 12; i++) wf(m + 4 * i, (i % 4 == i / 4 ? scale : 0.0f) + rndf(-0.6f, 0.6f) * (i % 4 == 3 ? 40.0f : 1.0f));
    return m;
}
/* a JObj: mtx at +0x44, envelopemtx (a pointer) at +0x78 */
static uint32_t new_joint(float scale, int with_envmtx)
{
    const uint32_t j = galloc(0x88);
    for (int i = 0; i < 12; i++) wf(j + 0x44 + 4 * i, (i % 4 == i / 4 ? scale : 0.0f) + rndf(-0.6f, 0.6f) * (i % 4 == 3 ? 40.0f : 1.0f));
    if (with_envmtx) w32(j + 0x78, new_mtx(1.0f));
    return j;
}
/* an envelope chain: HSD_Envelope {next, jobj, weight} */
static uint32_t new_chain(int n, const uint32_t* joints, const float* w)
{
    uint32_t head = 0;
    for (int l = n - 1; l >= 0; l--) {
        const uint32_t e = galloc(12);
        w32(e, head); w32(e + 4, joints[l]); wf(e + 8, w[l]);
        head = e;
    }
    return head;
}
/* an HSD_SList {next, data} of chains */
static uint32_t new_slist(int n, const uint32_t* chains)
{
    uint32_t head = 0;
    for (int k = n - 1; k >= 0; k--) {
        const uint32_t s = galloc(8);
        w32(s, head); w32(s + 4, chains[k]);
        head = s;
    }
    return head;
}
/* a PObj (next +4, verts +8, flags +0xC, n_display +0xE, display +0x10, u +0x14), envelope type (2 << 12) */
static uint32_t new_pobj(uint32_t envl, uint16_t extra_flags)
{
    const uint32_t p = galloc(0x1C);
    const uint32_t verts = galloc(24 * 3), pos = galloc(64), n = 1 + rnd() % 6, dl = galloc(n << 5);
    w32(verts + 0, 0); w32(verts + 4, 1);                 /* GX_VA_PNMTXIDX, direct */
    w32(verts + 24, 9); w32(verts + 28, 3); w32(verts + 24 + 0x14, pos);   /* GX_VA_POS, index16 */
    w32(verts + 48, 0xFF);
    for (uint32_t i = 0; i < 16; i++) w32(pos + 4 * i, rnd());
    for (uint32_t i = 0; i < (n << 5) / 4; i++) w32(dl + 4 * i, rnd());
    w32(p + 8, verts); w16(p + 0xC, (uint16_t)((2u << 12) | extra_flags)); w16(p + 0xE, (uint16_t)n);
    w32(p + 0x10, dl); w32(p + 0x14, envl);
    return p;
}
/* a DObj (pobj at +0xC) of the PObjs given */
static uint32_t new_dobj(int n, const uint32_t* pobjs)
{
    const uint32_t d = galloc(0x10);
    w32(d + 0xC, n ? pobjs[0] : 0);
    for (int i = 0; i + 1 < n; i++) w32(pobjs[i] + 4, pobjs[i + 1]);
    if (n) w32(pobjs[n - 1] + 4, 0);
    return d;
}

/* ---------------------------------------------------------------- driving nativeskin.c as pobj.c does */
static void reset_skin(int mode)
{
    for (uint32_t i = 0; i < SKIN_TAB; i++) if (s_tab[i].dobj) { free(s_tab[i].p); free(s_tab[i].bc); }
    memset(s_tab, 0, sizeof s_tab);
    s_used = 0; s_nfrees = 0;   /* (jclass lies in p's block) */
    s_hooked = 0; s_epoch = 0; s_frames = 0; s_stat_frames = 0;   /* (no frames: every call on its own, until colo_skin_frame) */
    memset(s_jc, 0, sizeof s_jc);
    s_mode = mode;
    memset(&st, 0, sizeof st);
    s_stat_from = t_now;
    t_can_emit = 1; t_mesh_state = GXSKIN_READY; t_new_fails = 0;
    memset(t_present, 0xFF, sizeof t_present);
}
/* begin -> 1 -> record -> begin: the handle (or what the second begin said) */
static uint32_t to_ready(uint32_t dobj)
{
    uint32_t h = colo_skin_begin(dobj, 1);
    if (h == 1) { colo_skin_record(dobj); h = colo_skin_begin(dobj, 1); }
    return h;
}
