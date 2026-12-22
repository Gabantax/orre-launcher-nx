/* COLO_PARTICLE_BULK gate test (run.sh): the game's psdisp.c (PSDISP_C) driven with the same random particles; the
 * pipe's bytes and the GX calls between them go to a log (argv[1]). run.sh builds this once with psdisp.c before
 * decomp patch 9981 and once with it (bulk on and off) and compares the logs byte for byte. Pipe bytes are joined
 * between GX calls: where one call's bytes end is not part of the stream (the GX thread joins its chunks too).
 * argv[2]: bulk mode for the patched build (1 on, 0 off). stderr: pipe calls made. */
/* (first: the game's crt/math_ppc.h defines what the system's math.h declares) */
#include PSDISP_C

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE* s_log;
static unsigned char s_pend[1 << 16];
static unsigned s_pendN, s_pipeCalls, s_maxBlock;

void pb_pipe(const void* bytes, unsigned n)
{
    if (s_pendN + n > sizeof s_pend) { fprintf(stderr, "FAIL: pending pipe bytes overflow\n"); exit(1); }
    memcpy(s_pend + s_pendN, bytes, n);
    s_pendN += n;
    s_pipeCalls++;
    if (n > s_maxBlock) s_maxBlock = n;
}
static void pend_out(void)
{
    if (!s_pendN) return;
    fprintf(s_log, "P %u ", s_pendN);
    for (unsigned i = 0; i < s_pendN; i++) fprintf(s_log, "%02x", s_pend[i]);
    fputc('\n', s_log);
    s_pendN = 0;
}
void pb_call(const char* name, int a, int b, int c)
{
    pend_out();
    fprintf(s_log, "C %s %d %d %d\n", name, a, b, c);
}

/* the patched build's host side (host/particlebulk.cpp): the block goes to the pipe as it is */
#ifdef PB_PATCHED
static int s_mode;
s32 colo_particle_bulk(void) { return s_mode; }
void colo_wgpipe_bulk(const void* bytes, u32 n)
{
    if (n > PS_BULK_CAP) { fprintf(stderr, "FAIL: block of %u bytes > PS_BULK_CAP\n", n); exit(1); }
    pb_pipe(bytes, n);
}
#endif

/* the GX calls between the vertices: logged in order */
void GXClearVtxDesc(void) { pb_call("GXClearVtxDesc", 0, 0, 0); }
void GXSetVtxDesc(s32 attr, s32 type) { pb_call("GXSetVtxDesc", attr, type, 0); }
void GXBegin(s32 type, s32 vtxfmt, u16 nverts)
{
    /* GXBegin's own 3 bytes go to the pipe through its own call (the GX thread's wrapper), before the vertices */
    u8 b[3] = {(u8) (type | vtxfmt), (u8) (nverts >> 8), (u8) nverts};
    pb_call("GXBegin", type, vtxfmt, nverts);
    pb_pipe(b, 3);
}
void GXSetLineWidth(u8 width, s32 off) { pb_call("GXSetLineWidth", width, off, 0); }
void GXSetCurrentMtx(u32 id) { pb_call("GXSetCurrentMtx", (int) id, 0, 0); }
void GXSetPointSize(u8 size, s32 off) { pb_call("GXSetPointSize", size, off, 0); }

/* matrix helpers the trail and app-SRT paths call: plain, deterministic */
void PSMTXCopy(const Mtx src, Mtx dst) { memmove(dst, src, sizeof(Mtx)); }
void HSD_MtxSRT(Mtx m, Vec* s, Vec* r, Vec* t, Vec* s2)
{
    (void) s2;
    memset(m, 0, sizeof(Mtx));
    m[0][0] = s->x * cosf(r->z); m[0][1] = -sinf(r->z); m[0][3] = t->x;
    m[1][0] = sinf(r->z);        m[1][1] = s->y * cosf(r->z); m[1][3] = t->y;
    m[2][2] = s->z;              m[2][3] = t->z;
}
void PSMTXMultVec(const Mtx m, const Vec* a, Vec* b)
{
    Vec v = *a;
    b->x = m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3];
    b->y = m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3];
    b->z = m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3];
}
u8 lbl_80478C30; /* psFrameNum */

static unsigned s_rng = 12345;
static unsigned rnd(void) { s_rng = s_rng * 1103515245u + 12345u; return s_rng >> 8; }
static float rf(float lo, float hi) { return lo + (hi - lo) * (float) (rnd() & 0xFFFF) / 65535.0f; }

/* a texture form: u32 count, then per primitive u8 type, u8 vertex count, 2 bytes, count x (f32 s, f32 t) */
static u32 s_form[4096];
static u8* make_form(int big)
{
    u8* p = (u8*) s_form;
    u32 num = 1 + rnd() % 3;
    *(u32*) p = num;
    p += 4;
    for (u32 k = 0; k < num; k++) {
        static const u8 prims[] = {0x80, 0x90, 0x98, 0xA0};
        u8 count = big && k == 0 ? 255 : (u8) (1 + rnd() % 40);
        p[0] = prims[rnd() % 4];
        p[1] = count;
        p[2] = p[3] = 0;
        p += 4;
        for (u32 i = 0; i < count; i++) {
            *(f32*) p = rf(0, 1);
            *(f32*) (p + 4) = rf(0, 1);
            p += 8;
        }
    }
    return (u8*) s_form;
}

int main(int argc, char** argv)
{
    static HSD_Particle pp;
    static HSD_Generator gen;
    static HSD_psAppSRT app;
    if (argc < 2) return 2;
    s_log = fopen(argv[1], "w");
    if (!s_log) return 2;
#ifdef PB_PATCHED
    s_mode = argc > 2 ? atoi(argv[2]) : 1;
#endif
    const u32 bits[] = {Trail, Tornado, DispTexture, TexFlipS, TexFlipT, DispLighting, PrimEnv};
    for (int it = 0; it < 6000; it++) {
        memset(&pp, 0, sizeof pp);
        for (unsigned b = 0; b < sizeof bits / sizeof bits[0]; b++)
            if (rnd() & 1) pp.kind |= bits[b];
        pp.kind |= (rnd() & 0xF) << 16;    /* the texture-coordinate index base ((kind >> 16) & 0xC) */
        pp.trail = rf(0, 1.5f);            /* past 1 too: the trail alpha's float-to-u8 conversion overflows */
        pp.size = rf(0, 60);
        pp.pos.x = rf(-100, 100); pp.pos.y = rf(-100, 100); pp.pos.z = rf(-100, 100);
        pp.vel.x = rf(-5, 5); pp.vel.y = rf(-5, 5); pp.vel.z = rf(-5, 5);
        pp.grav = rf(-3, 3); pp.fric = rf(-3, 3);
        pp.primColCount = rnd() % 3; pp.primColRemain = rnd() % 3; pp.envColCount = rnd() % 3;
        pp.primCol.r = rnd(); pp.primCol.g = rnd(); pp.primCol.b = rnd(); pp.primCol.a = rnd();
        pp.primColTarget.r = rnd(); pp.primColTarget.a = rnd();
        pp.gen = (rnd() & 3) ? &gen : NULL;
        gen.radius = rf(-10, 10); gen.angle = rf(-1, 1); gen.grav = rf(-1, 1); gen.aux.tornado.vel = rf(-1, 1);
        gen.pos.x = rf(-50, 50); gen.pos.y = rf(-50, 50); gen.pos.z = rf(-50, 50);
        pp.appsrt = (rnd() & 3) == 0 ? &app : NULL;
        app.translate.x = rf(-9, 9); app.rot.z = rf(-3, 3); app.scale.x = app.scale.y = app.scale.z = rf(0.5f, 2);
        app.status = rnd() % 3; app.x72 = rnd() & 1; app.frameNum = rnd();
        lbl_80478C30 = rnd();
        switch (rnd() % 4) {
        case 0:
        case 1: {
            u8* form = (rnd() % 3) ? NULL : make_form(it % 50 == 0);
            psDispSubMakePolygon(&pp, form, rf(-100, 100), rf(-100, 100), rf(-100, 100), rf(-5, 5), rf(-5, 5),
                                 rf(-5, 5), rf(-9, 9), rf(-9, 9), rf(-9, 9), rf(-9, 9), rf(-9, 9),
                                 (rnd() % 20) ? rf(-9, 9) : 0.0f);
            break;
        }
        case 2:
            if (pp.appsrt) psDispSubAPPSRTPoint(&pp);
            else psDispSubPointTrail(&pp);
            break;
        case 3:
            psDispSubPointTrail(&pp);
            break;
        }
        pb_call("next", it, 0, 0);
    }
    pend_out();
    fclose(s_log);
    fprintf(stderr, "pipe calls %u, largest %u bytes\n", s_pipeCalls, s_maxBlock);
    return 0;
}
