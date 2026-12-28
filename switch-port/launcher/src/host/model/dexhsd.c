/* The Pokédex's 3D models, made on the Switch from the player's own disc: nothing is made on a PC first.
 *
 * This is the PC launcher's model pipeline (src/hsd-model.js parseModel and parseClip, src/model-rig.js pose,
 * src/hsd-material.js createMaterial and src/gx-texture.js, at the launcher's pinned release) in C. What it gives is
 * the payload dexmodel.c draws (its format is written at the top of dexmodel.c): the model's meshes and textures, its
 * materials as GLSL ES shaders, and its opening motion as each frame's draw matrices.
 *
 * Numbers are worked out as the PC does them (doubles, stored as floats where it keeps a Float32Array), so the payload
 * matches the PC's own (tests/dexdisc_check in switch-port compares them for every model of both discs). */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("fp-contract=off")   /* a*b+c as two roundings, as JavaScript does them */
#endif
#include "dexhsd.h"
#include "bytes.h"
#include "words.h"   /* (its messages in the menu language) */
#include "vec3.h"
#include "heroretarget.h"
#include "dexhr.h"   /* (Customize: Wes's motions on another hero's model, at the end of this file) */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef uint16_t u16;
typedef uint32_t u32;

/* ------------------------------------------------------------------ bytes, read safely (big-endian) */

static float bef(const u8* p, size_t n, size_t o) { u32 v = be32_at(p, n, o); float f; memcpy(&f, &v, 4); return f; }

/* ------------------------------------------------------------------ GameCube textures (gx-texture.js) */

static const int TILE_W[15] = {8, 8, 8, 4, 4, 4, 4, 0, 8, 8, 4, 0, 0, 0, 8};
static const int TILE_H[15] = {8, 4, 4, 4, 4, 4, 4, 0, 8, 4, 4, 0, 0, 0, 8};

static void rgb565(u32 v, u8* o)
{
    const u32 r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    o[0] = (u8)(r << 3 | r >> 2); o[1] = (u8)(g << 2 | g >> 4); o[2] = (u8)(b << 3 | b >> 2); o[3] = 255;
}
static void rgb5a3(u32 v, u8* o)
{
    if (v & 0x8000) {
        const u32 r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31;
        o[0] = (u8)(r << 3 | r >> 2); o[1] = (u8)(g << 3 | g >> 2); o[2] = (u8)(b << 3 | b >> 2); o[3] = 255;
        return;
    }
    const u32 a = (v >> 12) & 7;
    o[0] = (u8)(((v >> 8) & 15) * 17); o[1] = (u8)(((v >> 4) & 15) * 17); o[2] = (u8)((v & 15) * 17);
    o[3] = (u8)(a << 5 | a << 2 | a >> 1);
}
static void palette_color(const u8* pal, size_t np, int format, u32 index, u8* o)
{
    const u32 v = pal && index * 2 + 1 < np ? be16_at(pal, np, index * 2) : 0;
    if (format == 1) rgb565(v, o);
    else if (format == 2) rgb5a3(v, o);
    else { o[0] = o[1] = o[2] = (u8)(v & 255); o[3] = (u8)(v >> 8); }
}

static size_t texture_size(int format, int w, int h)
{
    if (format < 0 || format > 14 || !TILE_W[format]) return 0;
    const size_t bytes = format == 6 ? 64 : 32;
    return (size_t)((w + TILE_W[format] - 1) / TILE_W[format]) * (size_t)((h + TILE_H[format] - 1) / TILE_H[format]) * bytes;
}

static void cmpr_block(const u8* s, size_t n, size_t from, int w, int h, int left, int top, u8* out)
{
    const u32 first = be16_at(s, n, from), second = be16_at(s, n, from + 2);
    u8 c[16];
    rgb565(first, c); rgb565(second, c + 4);
    for (int k = 0; k < 3; k++) {
        if (first > second) { c[8 + k] = (u8)((2 * c[k] + c[4 + k]) / 3); c[12 + k] = (u8)((c[k] + 2 * c[4 + k]) / 3); }
        else { c[8 + k] = (u8)((c[k] + c[4 + k]) / 2); c[12 + k] = 0; }
    }
    c[11] = 255; c[15] = first > second ? 255 : 0;
    for (int y = 0; y < 4; y++) {
        const u32 row = from + 4 + y < n ? s[from + 4 + y] : 0;
        for (int x = 0; x < 4; x++) {
            const int px = left + x, py = top + y;
            if (px >= w || py >= h) continue;
            const int ci = (int)((row >> (6 - x * 2)) & 3) * 4;
            memcpy(out + ((size_t)py * w + px) * 4, c + ci, 4);
        }
    }
}

unsigned char* dexgx_decode(int format, int w, int h, const unsigned char* s, size_t n, const unsigned char* pal, size_t np, int pf)
{
    if (format < 0 || format > 14 || !TILE_W[format] || w <= 0 || h <= 0 || n < texture_size(format, w, h)) return NULL;
    const int tw = TILE_W[format], th = TILE_H[format];
    u8* out = calloc((size_t)w * h, 4);
    if (!out) return NULL;
    size_t from = 0;
    u8 px4[4] = {0};
    for (int top = 0; top < h; top += th)
        for (int left = 0; left < w; left += tw) {
            if (format == 14) {
                for (int b = 0; b < 4; b++, from += 8) cmpr_block(s, n, from, w, h, left + (b & 1) * 4, top + (b >> 1) * 4, out);
                continue;
            }
            if (format == 6) {
                for (int i = 0; i < 16; i++) {
                    const int px = left + (i & 3), py = top + (i >> 2);
                    if (px >= w || py >= h) continue;
                    u8* o = out + ((size_t)py * w + px) * 4;
                    o[3] = s[from + i * 2]; o[0] = s[from + i * 2 + 1]; o[1] = s[from + 32 + i * 2]; o[2] = s[from + 33 + i * 2];
                }
                from += 64;
                continue;
            }
            for (int y = 0; y < th; y++)
                for (int x = 0; x < tw; x++) {
                    const int i = y * tw + x;
                    switch (format) {
                    case 0: px4[0] = px4[1] = px4[2] = px4[3] = (u8)(((s[from + (i >> 1)] >> (i & 1 ? 0 : 4)) & 15) * 17); break;
                    case 1: px4[0] = px4[1] = px4[2] = px4[3] = s[from + i]; break;
                    case 2: px4[0] = px4[1] = px4[2] = (u8)((s[from + i] & 15) * 17); px4[3] = (u8)((s[from + i] >> 4) * 17); break;
                    case 3: px4[0] = px4[1] = px4[2] = s[from + i * 2 + 1]; px4[3] = s[from + i * 2]; break;
                    case 4: rgb565(be16_at(s, n, from + i * 2), px4); break;
                    case 5: rgb5a3(be16_at(s, n, from + i * 2), px4); break;
                    case 8: palette_color(pal, np, pf, (s[from + (i >> 1)] >> (i & 1 ? 0 : 4)) & 15, px4); break;
                    case 9: palette_color(pal, np, pf, s[from + i], px4); break;
                    default: palette_color(pal, np, pf, be16_at(s, n, from + i * 2) & 0x3fff, px4);
                    }
                    const int px = left + x, py = top + y;
                    if (px < w && py < h) memcpy(out + ((size_t)py * w + px) * 4, px4, 4);
                }
            from += 32;
        }
    return out;
}

unsigned char* dexgx_standalone(const unsigned char* f, size_t n, int* width, int* height)
{
    if (n < 0x80) return NULL;
    const int w = (int)be16_at(f, n, 0), h = (int)be16_at(f, n, 2);
    int format;
    switch (f[0x0b]) {
    case 0x90: format = 5; break;  case 0x45: format = 6; break;  case 0xb0: format = 14; break; case 0x44: format = 3; break;
    case 0x40: format = 0; break;  case 0x41: format = 2; break;  case 0x42: format = 1; break;  case 0x43: format = 3; break;
    case 0x00: format = 8; break;  case 0x01: format = 9; break;  case 0x30: format = 10; break;
    default: return NULL;
    }
    if (!w || !h) return NULL;
    const u8* pal = NULL; size_t np = 0; int pf = 0;
    const size_t entries = format == 8 ? 16 : format == 9 ? 256 : format == 10 ? 16384 : 0;
    if (entries) {
        const u32 from = be32_at(f, n, 0x48), kind = f[0x0f];
        if (kind < 1 || kind > 3 || !from || from >= n) return NULL;
        pal = f + from; np = n - from < entries * 2 ? n - from : entries * 2;
        pf = (int)kind - 1;
    }
    u8* rgba = dexgx_decode(format, w, h, f + 0x80, n - 0x80, pal, np, pf);
    if (rgba) { *width = w; *height = h; }
    return rgba;
}

/* ------------------------------------------------------------------ growing buffers */

typedef struct { u8* p; size_t n, cap; int bad; } Out;
static void out_put(Out* o, const void* src, size_t n)
{
    if (o->bad) return;
    if (o->n + n > o->cap) {
        size_t cap = o->cap ? o->cap : 4096;
        while (cap < o->n + n) cap *= 2;
        u8* p = realloc(o->p, cap);
        if (!p) { o->bad = 1; return; }
        o->p = p; o->cap = cap;
    }
    memcpy(o->p + o->n, src, n);
    o->n += n;
}
static void out_u8(Out* o, u32 v) { u8 b = (u8)v; out_put(o, &b, 1); }
static void out_u16(Out* o, u32 v) { u8 b[2] = {(u8)v, (u8)(v >> 8)}; out_put(o, b, 2); }
static void out_u32(Out* o, u32 v) { u8 b[4] = {(u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24)}; out_put(o, b, 4); }
static void out_f32(Out* o, double v) { float f = (float)v; u32 u; memcpy(&u, &f, 4); out_u32(o, u); }
static void out_align(Out* o) { static const u8 z[4] = {0}; if (o->n % 4) out_put(o, z, 4 - o->n % 4); }
static void out_f32s(Out* o, const float* a, size_t n) { out_align(o); for (size_t i = 0; i < n; i++) out_f32(o, a[i]); }
static void out_str(Out* o, const char* s) { const size_t n = strlen(s); out_u32(o, (u32)n); out_put(o, s, n); }

/* text, for the shaders */
typedef struct { char* p; size_t n, cap; } Str;
static void s_add(Str* s, const char* t)
{
    const size_t n = strlen(t);
    if (s->n + n + 1 > s->cap) {
        size_t cap = s->cap ? s->cap : 1024;
        while (cap < s->n + n + 1) cap *= 2;
        char* p = realloc(s->p, cap);
        if (!p) return;
        s->p = p; s->cap = cap;
    }
    memcpy(s->p + s->n, t, n + 1);
    s->n += n;
}
static void s_fmt(Str* s, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void s_fmt(Str* s, const char* fmt, ...)
{
    char buf[1024];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    s_add(s, buf);
}
static const char* s_get(const Str* s) { return s->p ? s->p : ""; }

/* A list of strings, joined later (the JS's arrays of lines) */
typedef struct { char** v; int n, cap; } Lines;
static void l_add(Lines* l, const char* t)
{
    if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 16; l->v = realloc(l->v, sizeof *l->v * (size_t)l->cap); }
    l->v[l->n++] = strdup(t ? t : "");
}
static void l_join(const Lines* l, const char* sep, Str* out, int skip_empty)
{
    int first = 1;
    for (int i = 0; i < l->n; i++) {
        if (skip_empty && !l->v[i][0]) continue;
        if (!first) s_add(out, sep);
        s_add(out, l->v[i]);
        first = 0;
    }
}
static void l_free(Lines* l) { for (int i = 0; i < l->n; i++) free(l->v[i]); free(l->v); memset(l, 0, sizeof *l); }

/* A number as JavaScript's String(n) gives it, with ".0" when it has no point (hsd-material.js float) */
static void js_float(double v, char* out, size_t n)
{
    char t[40];
    for (int p = 1; p <= 17; p++) { snprintf(t, sizeof t, "%.*g", p, v); if (strtod(t, NULL) == v) break; }
    if (!strcmp(t, "-0")) strcpy(t, "0");
    snprintf(out, n, "%s%s", t, strpbrk(t, ".e") ? "" : ".0");
}

/* ------------------------------------------------------------------ the HSD file (hsd-model.js Dat) */

typedef struct { const u8* d; u32 n; u32* rel; u32 nrel; } Dat;
static u32 d_u8(const Dat* t, u32 at) { return at < t->n ? t->d[at] : 0; }
static u32 d_u16(const Dat* t, u32 at) { return be16_at(t->d, t->n, at); }
static u32 d_u32(const Dat* t, u32 at) { return be32_at(t->d, t->n, at); }
static float d_f32(const Dat* t, u32 at) { return bef(t->d, t->n, at); }
/* a pointer: only words in the relocation table are */
static u32 d_ptr(const Dat* t, u32 at)
{
    u32 lo = 0, hi = t->nrel;
    while (lo < hi) { const u32 mid = (lo + hi) / 2; if (t->rel[mid] < at) lo = mid + 1; else hi = mid; }
    return lo < t->nrel && t->rel[lo] == at ? d_u32(t, at) : 0;
}
/* the pointers of a null-ended list */
static int d_list(const Dat* t, u32 at, u32* out, int most)
{
    int n = 0;
    if (at) for (u32 item; n < most && (item = d_ptr(t, at + (u32)n * 4)); ) out[n++] = item;
    return n;
}
static int cmp_u32(const void* a, const void* b) { const u32 x = *(const u32*)a, y = *(const u32*)b; return x < y ? -1 : x > y; }

/* ------------------------------------------------------------------ the model's parts */

enum { SKELETON = 1, SKELETON_ROOT = 2, CLASSICAL_SCALE = 8, HIDDEN = 16, PARTICLE = 32, SPLINE = 1 << 14 };
enum { VA_PNMTXIDX = 0, VA_TEX7MTXIDX = 8, VA_POS = 9, VA_NRM = 10, VA_CLR0 = 11, VA_CLR1 = 12, VA_TEX0 = 13, VA_NBT = 25, VA_NULL = 0xff };
enum { DIRECT = 1, INDEX8 = 2, INDEX16 = 3 };
#define MAX_REFS 16
#define MAX_LAYERS 8
#define FRAME_LIMIT 300
#define MAX_FRAMES 1200
#define MIN_SCALE 0.001

typedef struct {
    u32 offset, flags; int parent;
    float scale[3], rot[3], tr[3];
    int has_ib; double ib[16];
    int has_c, limb, nrefs, has_hint, flip;
    struct { u32 type; int joint; } refs[MAX_REFS];
    float hlen, hturn;
} Joint;

typedef struct { int w, h; u8* rgba; u32 wrapS, wrapT, mipmap; uint64_t hash; u32 pixels; int paletted; } Tex;
typedef struct { u32 key[4]; int index; } TexKey;

typedef struct {
    u32 colorOp, alphaOp, colorBias, alphaBias, colorScale, alphaScale, colorClamp, alphaClamp, colorIn[4], alphaIn[4], active;
    double konst[4], tev0[4], tev1[4];
} Tev;

typedef struct {
    int texture; u32 id; int source, coord; u32 lightmap; int colorOp, alphaOp, bump; double blending;
    float translate[2], scale[2]; int repeat[2], mirrorT, has_tev; Tev tev;
} Layer;

typedef struct { u32 flags, ref0, ref1, blendType, srcFactor, dstFactor, zCompare, alphaCompare0, alphaOp, alphaCompare1; } Pe;

typedef struct {
    int lit, diffuseSource, alphaSource, specular, xlu, zUpdate, zAlways;
    double ambient[3], diffuse[3], specularColor[3], alpha, shininess;
    int has_pe; Pe pe;
    Layer layers[MAX_LAYERS]; int nlayers;
    u32 at;   /* its MObj */
} Material;

typedef HrPart Part;   /* (heroretarget.h) */
typedef struct { Part* parts; int nparts; int has_node, owner, skeleton, kind; /* kind 0 bind, 1 root, 2 skeleton */ } Draw;

typedef struct {
    int n, nidx, material, doubleSided;
    float *pos, *nrm, *color;
    int nsrc, src[MAX_LAYERS]; float* uv[MAX_LAYERS];   /* in the order its material's layers name them */
    u16* draw; u32* index;
} Shape;

typedef struct {
    Dat dat; u32 set, first_joint;
    Joint* joints; int nj;
    Tex* tex; int ntex;
    TexKey* keys; int nkeys;   /* readTexture's cache: -1 for one it couldn't read */
    Material* mats; int nmat;
    Draw* draws; int ndraw;
    Shape* shapes; int nshape;
    u32* clips; int nclips;   /* each animation's root */
    int* lengths;
    int motion;               /* the opening motion, or -1 */
    const u8* pkx; size_t npkx;
} Model;

static int joint_at(const Model* m, u32 offset) { for (int i = 0; i < m->nj; i++) if (m->joints[i].offset == offset) return i; return -1; }

/* --- joints */

static void matrix_at(const Dat* t, u32 at, double* m)
{
    memset(m, 0, sizeof(double) * 16);
    for (int row = 0; row < 3; row++) for (int col = 0; col < 4; col++) m[col * 4 + row] = d_f32(t, at + (u32)(row * 4 + col) * 4);
    m[15] = 1;
}

static int walk_joints(Model* m, u32 start, int parent, int depth)
{
    if (depth > (dexhsd_force_clip == DEXHSD_MAP ? 4096 : 256)) return 0;   /* (a map's pieces can hang one under the other) */
    for (u32 at = start; at; at = d_ptr(&m->dat, at + 0x0c)) {
        if (m->nj >= (dexhsd_force_clip == DEXHSD_MAP ? 16384 : 4096)) return 0;   /* (a map: a joint per piece) */
        if (dexhsd_force_clip == DEXHSD_MAP && joint_at(m, at) >= 0) break;   /* (XD's lab: a list that runs back into itself) */
        Joint* nj = realloc(m->joints, sizeof *nj * (size_t)(m->nj + 1));
        if (!nj) return 0;
        m->joints = nj;
        Joint* j = &m->joints[m->nj];
        memset(j, 0, sizeof *j);
        const Dat* t = &m->dat;
        j->offset = at; j->parent = parent; j->flags = d_u32(t, at + 4);
        for (int k = 0; k < 3; k++) {
            j->scale[k] = d_f32(t, at + 0x20 + k * 4); j->rot[k] = d_f32(t, at + 0x14 + k * 4); j->tr[k] = d_f32(t, at + 0x2c + k * 4);
        }
        const u32 inv = d_ptr(t, at + 0x38);
        if (inv) { j->has_ib = 1; matrix_at(t, inv, j->ib); }
        const int index = m->nj++;
        if (!walk_joints(m, d_ptr(t, at + 0x08), index, depth + 1)) return 0;
    }
    return 1;
}

static void read_constraints(Model* m)
{
    const Dat* t = &m->dat;
    for (int i = 0; i < m->nj; i++) {
        Joint* j = &m->joints[i];
        int guard = 0;
        for (u32 robj = d_ptr(t, j->offset + 0x3c); robj && guard < 256; robj = d_ptr(t, robj), guard++) {
            const u32 flags = d_u32(t, robj + 4), target = d_ptr(t, robj + 8);
            if (!(flags & 0x80000000u)) continue;
            const int ref = target ? joint_at(m, target) : -1;
            if ((flags & 0x70000000u) == 0x10000000u && ref >= 0) {
                if (j->nrefs < MAX_REFS) { j->refs[j->nrefs].type = flags & 0xfffffff; j->refs[j->nrefs].joint = ref; j->nrefs++; }
            } else if ((flags & 0x70000000u) == 0x40000000u && !j->has_hint) {
                j->has_hint = 1;
                j->hlen = target ? d_f32(t, target) : 0; j->hturn = target ? d_f32(t, target + 4) : 0;
                j->flip = (flags & 4) != 0;
            }
        }
        j->limb = (int)((j->flags & 0x600000) >> 21);
        if (j->limb || j->nrefs || j->has_hint) j->has_c = 1;
    }
}

static int find_skeleton(const Model* m, int index)
{
    for (int j = index; j >= 0; j = m->joints[j].parent) if (m->joints[j].flags & (SKELETON | SKELETON_ROOT)) return j;
    return -1;
}

/* --- textures and materials */

/* XXH64 (seed 0), the hash the game names a texture by: its first level's data (texture-pack-lookup.js xxh64) */
static uint64_t xxh_round(uint64_t acc, uint64_t v) { acc += v * 0xC2B2AE3D27D4EB4Full; acc = acc << 31 | acc >> 33; return acc * 0x9E3779B185EBCA87ull; }
static uint64_t xxh_merge(uint64_t h, uint64_t v) { h ^= xxh_round(0, v); return h * 0x9E3779B185EBCA87ull + 0x85EBCA77C2B2AE63ull; }
static uint64_t le64(const u8* p) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }
static uint64_t xxh64(const u8* p, size_t n)
{
    const uint64_t P1 = 0x9E3779B185EBCA87ull, P2 = 0xC2B2AE3D27D4EB4Full, P3 = 0x165667B19E3779F9ull, P4 = 0x85EBCA77C2B2AE63ull, P5 = 0x27D4EB2F165667C5ull;
    const u8* const end = p + n;
    uint64_t h;
    if (n >= 32) {
        uint64_t v[4] = {P1 + P2, P2, 0, -P1};
        for (; p + 32 <= end; p += 32) for (int i = 0; i < 4; i++) v[i] = xxh_round(v[i], le64(p + i * 8));
        h = (v[0] << 1 | v[0] >> 63) + (v[1] << 7 | v[1] >> 57) + (v[2] << 12 | v[2] >> 52) + (v[3] << 18 | v[3] >> 46);
        for (int i = 0; i < 4; i++) h = xxh_merge(h, v[i]);
    } else h = P5;
    h += (uint64_t)n;
    for (; p + 8 <= end; p += 8) { h ^= xxh_round(0, le64(p)); h = (h << 27 | h >> 37) * P1 + P4; }
    if (p + 4 <= end) { h ^= (uint64_t)(p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24) * P1; h = (h << 23 | h >> 41) * P2 + P3; p += 4; }
    for (; p < end; p++) { h ^= *p * P5; h = (h << 11 | h >> 53) * P1; }
    h ^= h >> 33; h *= P2; h ^= h >> 29; h *= P3; h ^= h >> 32;
    return h;
}

static int read_texture(Model* m, u32 at)
{
    const Dat* t = &m->dat;
    const u32 image = d_ptr(t, at + 0x4c), tlut = d_ptr(t, at + 0x50);
    if (!image) return -1;
    const u32 key[4] = {image, tlut, d_u32(t, at + 0x34), d_u32(t, at + 0x38)};
    for (int i = 0; i < m->nkeys; i++) if (!memcmp(m->keys[i].key, key, sizeof key)) return m->keys[i].index;
    const u32 pixels = d_ptr(t, image), w = d_u16(t, image + 4), h = d_u16(t, image + 6), format = d_u32(t, image + 8);
    const u8* pal = NULL; size_t np = 0; int pf = 0;
    if (tlut) {
        const u32 table = d_ptr(t, tlut), count = d_u16(t, tlut + 12);
        pf = (int)d_u32(t, tlut + 4);
        if (table <= t->n) { pal = t->d + table; np = t->n - table < count * 2 ? t->n - table : count * 2; }
    }
    const size_t want = texture_size((int)format, (int)w, (int)h), have = pixels <= t->n ? t->n - pixels : 0;
    /* another image header over the same texels (a map's ground: 66 headers, 2 pictures, 250 MB decoded): that texture */
    for (int i = 0; dexhsd_force_clip == DEXHSD_MAP && !tlut && i < m->ntex; i++)
        if (m->tex[i].pixels == pixels && m->tex[i].w == (int)w && m->tex[i].h == (int)h && m->tex[i].wrapS == key[2] && m->tex[i].wrapT == key[3]
            && m->tex[i].mipmap == (d_u32(t, image + 0x0c) != 0) && !m->tex[i].paletted) {
            TexKey* nk = realloc(m->keys, sizeof *nk * (size_t)(m->nkeys + 1));
            if (nk) { m->keys = nk; memcpy(m->keys[m->nkeys].key, key, sizeof key); m->keys[m->nkeys++].index = i; }
            return i;
        }
    u8* rgba = format <= 14 ? dexgx_decode((int)format, (int)w, (int)h, t->d + (pixels <= t->n ? pixels : t->n), want < have ? want : have, pal, np, pf) : NULL;
    int index = -1;
    if (rgba) {
        Tex* nt = realloc(m->tex, sizeof *nt * (size_t)(m->ntex + 1));
        if (!nt) { free(rgba); return -1; }
        m->tex = nt;
        m->tex[m->ntex] = (Tex){ (int)w, (int)h, rgba, key[2], key[3], d_u32(t, image + 0x0c) != 0, want <= have ? xxh64(t->d + pixels, want) : 0, pixels, tlut != 0 };
        index = m->ntex++;
    }
    TexKey* nk = realloc(m->keys, sizeof *nk * (size_t)(m->nkeys + 1));
    if (nk) { m->keys = nk; memcpy(m->keys[m->nkeys].key, key, sizeof key); m->keys[m->nkeys++].index = index; }
    return index;
}

/* the texture layers a material draws with (layerObjects) */
static int layer_objects(const Dat* t, u32 material, u32* out)
{
    int n = 0, guard = 0;
    for (u32 at = d_ptr(t, material + 8); at && guard < 64; at = d_ptr(t, at + 4), guard++)
        if ((d_u32(t, at + 0x40) & 0x0f) <= 2 && d_ptr(t, at + 0x4c) && n < MAX_LAYERS) out[n++] = at;
    return n;
}

static void read_material(Model* m, u32 at, Material* mt)
{
    const Dat* t = &m->dat;
    memset(mt, 0, sizeof *mt);
    mt->at = at;
    mt->diffuseSource = mt->alphaSource = 1; mt->zUpdate = 1;
    for (int k = 0; k < 3; k++) { mt->ambient[k] = 0.5; mt->diffuse[k] = 1; mt->specularColor[k] = 1; }
    mt->alpha = 1; mt->shininess = 50;
    if (!at) return;
    const u32 mode = d_u32(t, at + 4), colors = d_ptr(t, at + 0x0c), ds = (mode & 3) ? (mode & 3) : 1;
    mt->lit = (mode & 4) != 0; mt->diffuseSource = (int)ds;
    mt->alphaSource = ((mode >> 13) & 3) ? (int)((mode >> 13) & 3) : (int)ds;
    mt->specular = (mode & 8) != 0; mt->xlu = (mode & (1u << 30)) != 0; mt->zUpdate = !(mode & (1u << 29)); mt->zAlways = (mode & (1u << 27)) != 0;
    const u32 pe = d_ptr(t, at + 0x14);
    if (pe) {
        mt->has_pe = 1;
        Pe* p = &mt->pe;
        p->flags = d_u8(t, pe); p->ref0 = d_u8(t, pe + 1); p->ref1 = d_u8(t, pe + 2); p->blendType = d_u8(t, pe + 4);
        p->srcFactor = d_u8(t, pe + 5); p->dstFactor = d_u8(t, pe + 6); p->zCompare = d_u8(t, pe + 8);
        p->alphaCompare0 = d_u8(t, pe + 9); p->alphaOp = d_u8(t, pe + 10); p->alphaCompare1 = d_u8(t, pe + 11);
    }
    u32 objs[MAX_LAYERS];
    const int n = layer_objects(t, at, objs);
    for (int i = 0; i < n; i++) {
        const u32 lo = objs[i], flags = d_u32(t, lo + 0x40), tev = d_ptr(t, lo + 0x58);
        Layer* l = &mt->layers[mt->nlayers++];
        l->texture = read_texture(m, lo);
        l->id = d_u32(t, lo + 8);
        const u32 src = d_u32(t, lo + 0x0c);
        l->source = src > 4 ? (int)(src - 4) : 0;
        l->coord = (int)(flags & 0x0f); l->lightmap = flags & 0x1f0;
        l->colorOp = (int)((flags >> 16) & 0x0f); l->alphaOp = (int)((flags >> 20) & 0x0f); l->bump = (flags & (1u << 24)) != 0;
        const double b = d_f32(t, lo + 0x44);
        l->blending = fmin(fmax(b, 0), 1);
        l->translate[0] = d_f32(t, lo + 0x28); l->translate[1] = d_f32(t, lo + 0x2c);
        l->scale[0] = d_f32(t, lo + 0x1c); l->scale[1] = d_f32(t, lo + 0x20);
        l->repeat[0] = d_u8(t, lo + 0x3c) ? (int)d_u8(t, lo + 0x3c) : 1; l->repeat[1] = d_u8(t, lo + 0x3d) ? (int)d_u8(t, lo + 0x3d) : 1;
        l->mirrorT = d_u32(t, lo + 0x38) == 2;
        if (tev) {
            l->has_tev = 1;
            Tev* v = &l->tev;
            v->colorOp = d_u8(t, tev); v->alphaOp = d_u8(t, tev + 1); v->colorBias = d_u8(t, tev + 2); v->alphaBias = d_u8(t, tev + 3);
            v->colorScale = d_u8(t, tev + 4); v->alphaScale = d_u8(t, tev + 5); v->colorClamp = d_u8(t, tev + 6); v->alphaClamp = d_u8(t, tev + 7);
            for (int k = 0; k < 4; k++) {
                v->colorIn[k] = d_u8(t, tev + 8 + k); v->alphaIn[k] = d_u8(t, tev + 12 + k);
                v->konst[k] = d_u8(t, tev + 16 + k) / 255.0; v->tev0[k] = d_u8(t, tev + 20 + k) / 255.0; v->tev1[k] = d_u8(t, tev + 24 + k) / 255.0;
            }
            v->active = d_u32(t, tev + 28);
        }
    }
    if (colors) {
        for (int k = 0; k < 3; k++) {
            mt->ambient[k] = d_u8(t, colors + k) / 255.0; mt->diffuse[k] = d_u8(t, colors + 4 + k) / 255.0;
            mt->specularColor[k] = d_u8(t, colors + 8 + k) / 255.0;
        }
        const double a = d_f32(t, colors + 0x0c);
        mt->alpha = fmin(1, fmax(0, a));
        mt->shininess = d_f32(t, colors + 0x10);
    }
}

/* --- meshes (readShape) */

typedef struct { u32 name, kind, comps, type, stride, base; double scale; } Attr;
static const int COMPONENT_SIZE[5] = {1, 1, 2, 2, 4};
static int comp_size(u32 type) { return type < 5 ? COMPONENT_SIZE[type] : 4; }

static double component(const Dat* t, u32 at, u32 type, double scale)
{
    switch (type) {
    case 0: return d_u8(t, at) * scale;
    case 1: return (int8_t)d_u8(t, at) * scale;
    case 2: return d_u16(t, at) * scale;
    case 3: return (int16_t)d_u16(t, at) * scale;
    default: return d_f32(t, at);
    }
}

static void read_color(const Dat* t, u32 at, u32 type, double* c)
{
    u32 v;
    switch (type) {
    case 0: v = d_u16(t, at); c[0] = (v >> 11) / 31.0; c[1] = ((v >> 5) & 63) / 63.0; c[2] = (v & 31) / 31.0; c[3] = 1; break;
    case 1: case 2: c[0] = d_u8(t, at) / 255.0; c[1] = d_u8(t, at + 1) / 255.0; c[2] = d_u8(t, at + 2) / 255.0; c[3] = 1; break;
    case 3: v = d_u16(t, at); c[0] = (v >> 12) / 15.0; c[1] = ((v >> 8) & 15) / 15.0; c[2] = ((v >> 4) & 15) / 15.0; c[3] = (v & 15) / 15.0; break;
    case 4: v = d_u8(t, at) << 16 | d_u8(t, at + 1) << 8 | d_u8(t, at + 2);
        c[0] = (v >> 18) / 63.0; c[1] = ((v >> 12) & 63) / 63.0; c[2] = ((v >> 6) & 63) / 63.0; c[3] = (v & 63) / 63.0; break;
    default: for (int k = 0; k < 4; k++) c[k] = d_u8(t, at + (u32)k) / 255.0;
    }
}

static int position_count(const Attr* a)
{
    if (a->name == VA_POS) return a->comps == 0 ? 2 : 3;
    if (a->name == VA_NRM || a->name == VA_NBT) return a->comps == 0 ? 3 : 9;
    return a->comps == 0 ? 1 : 2;
}
static u32 direct_size(const Attr* a)
{
    static const int COLOR_SIZE[6] = {2, 3, 4, 2, 3, 4};
    if (a->name <= VA_TEX7MTXIDX) return 1;
    if (a->name == VA_CLR0 || a->name == VA_CLR1) return a->type < 6 ? (u32)COLOR_SIZE[a->type] : 4;
    return (u32)(position_count(a) * comp_size(a->type));
}

/* the draw table: each distinct way a vertex is placed (makeDrawTable) */
static int draw_add(Model* m, const Part* parts, int nparts, int has_node, int owner, int skeleton, int kind)
{
    for (int d = 0; d < m->ndraw; d++) {
        const Draw* x = &m->draws[d];
        if (x->nparts != nparts || x->has_node != has_node || (has_node && x->owner != owner)) continue;
        int same = 1;
        for (int k = 0; k < nparts && same; k++)
            same = x->parts[k].joint == parts[k].joint && x->parts[k].weight == parts[k].weight && x->parts[k].inverse == parts[k].inverse;
        if (same) return d;
    }
    Draw* nd = realloc(m->draws, sizeof *nd * (size_t)(m->ndraw + 1));
    if (!nd) return 0;
    m->draws = nd;
    Draw* x = &m->draws[m->ndraw];
    x->parts = malloc(sizeof *parts * (size_t)(nparts ? nparts : 1));
    if (x->parts) memcpy(x->parts, parts, sizeof *parts * (size_t)nparts);
    x->nparts = nparts; x->has_node = has_node; x->owner = owner; x->skeleton = skeleton; x->kind = kind;
    return m->ndraw++;
}

/* vertices, deduplicated by every attribute's value (the JS's vertex.join(',') key) */
typedef struct { int32_t* keys; int* ids; size_t cap; int nattr; } VMap;
static uint64_t vhash(const int32_t* v, int n) { uint64_t h = 1469598103934665603ull; for (int i = 0; i < n; i++) { h ^= (uint32_t)v[i]; h *= 1099511628211ull; } return h; }

typedef struct { Part* p; int n; } Envelope;

static int read_shape(Model* m, u32 pobj, int owner, const Material* mt, int mindex)
{
    const Dat* t = &m->dat;
    Attr attrs[32]; int na = 0;
    for (u32 item = d_ptr(t, pobj + 8); item && d_u32(t, item) != VA_NULL && na < 32; item += 0x18) {
        Attr* a = &attrs[na++];
        a->name = d_u32(t, item); a->kind = d_u32(t, item + 4); a->comps = d_u32(t, item + 8); a->type = d_u32(t, item + 12);
        a->scale = ldexp(1.0, -(int)d_u8(t, item + 0x10)); a->stride = d_u16(t, item + 0x12); a->base = d_ptr(t, item + 0x14);
    }
    if (!d_ptr(t, pobj + 8)) na = 0;
    const u32 flags = d_u16(t, pobj + 0x0c), list = d_ptr(t, pobj + 0x10), end = list + d_u16(t, pobj + 0x0e) * 32;
    int find[32]; for (int i = 0; i < 32; i++) find[i] = -1;
    #define FIND(nm) ({ int r_ = -1; for (int i_ = 0; i_ < na; i_++) if (attrs[i_].name == (u32)(nm)) { r_ = i_; break; } r_; })
    const int position = FIND(VA_POS), matrix = FIND(VA_PNMTXIDX), color = FIND(VA_CLR0);
    const int nbt = FIND(VA_NRM) < 0 ? FIND(VA_NBT) : -1, normal = nbt >= 0 ? nbt : FIND(VA_NRM);
    (void)find;

    /* the display list's vertices, three to a triangle */
    int32_t* verts = NULL; size_t nverts = 0, capv = 0;   /* vertex values, na each */
    uint32_t* tris = NULL; size_t ntris = 0, capt = 0;    /* corner -> vertex number */
    u32 at = list;
    while (at + 3 <= end) {
        const u32 prim = d_u8(t, at) & 0xf8;
        if (!prim) break;
        const u32 count = d_u16(t, at + 1);
        at += 3;
        const size_t first = nverts;
        for (u32 v = 0; v < count; v++) {
            if (nverts == capv) { capv = capv ? capv * 2 : 1024; verts = realloc(verts, sizeof *verts * capv * (size_t)(na ? na : 1)); if (!verts) return 0; }
            int32_t* vv = verts + nverts * (size_t)na;
            for (int i = 0; i < na; i++) {
                const Attr* a = &attrs[i];
                if (a->kind == DIRECT) { vv[i] = a->name <= VA_TEX7MTXIDX ? (int32_t)d_u8(t, at) : (int32_t)at; at += direct_size(a); }
                else if (a->kind == INDEX8) { vv[i] = (int32_t)(a->base + d_u8(t, at) * a->stride); at += 1; }
                else if (a->kind == INDEX16) { vv[i] = (int32_t)(a->base + d_u16(t, at) * a->stride); at += 2; }
                else vv[i] = -1;
            }
            nverts++;
        }
        #define TRI(a_, b_, c_) do { if (ntris + 3 > capt) { capt = capt ? capt * 2 : 3072; tris = realloc(tris, sizeof *tris * capt); if (!tris) { free(verts); return 0; } } \
            tris[ntris++] = (uint32_t)(first + (a_)); tris[ntris++] = (uint32_t)(first + (b_)); tris[ntris++] = (uint32_t)(first + (c_)); } while (0)
        if (prim == 0x90) for (u32 i = 0; i + 2 < count; i += 3) TRI(i, i + 1, i + 2);
        else if (prim == 0x98) for (u32 i = 0; i + 2 < count; i++) { if (i & 1) TRI(i + 1, i, i + 2); else TRI(i, i + 1, i + 2); }
        else if (prim == 0xa0) for (u32 i = 1; i + 1 < count; i++) TRI(0, i, i + 1);
        else if (prim == 0x80) for (u32 i = 0; i + 3 < count; i += 4) { TRI(i, i + 1, i + 2); TRI(i, i + 2, i + 3); }
    }
    if (!ntris || position < 0) { free(verts); free(tris); return 1; }

    /* how each vertex is placed */
    const int enveloped = (flags & 0x3000) == 0x2000;
    int has_node = 0, nskel = -1, nkind = 0;
    if (enveloped && !(m->joints[owner].flags & SKELETON_ROOT)) {
        const int sk = find_skeleton(m, owner);
        if (sk >= 0) { has_node = 1; nskel = sk; nkind = sk == owner ? 0 : (m->joints[sk].flags & SKELETON_ROOT) ? 1 : 2; }
    }
    Envelope* env = NULL; int nenv = 0;
    if (enveloped) {
        u32 items[256];
        nenv = d_list(t, d_ptr(t, pobj + 0x14), items, 256);
        env = calloc((size_t)(nenv ? nenv : 1), sizeof *env);
        for (int e = 0; e < nenv && env; e++) {
            for (u32 item = items[e]; d_ptr(t, item) && env[e].n < 64; item += 8) {
                const int j = joint_at(m, d_ptr(t, item));
                if (j < 0) continue;
                Part* np = realloc(env[e].p, sizeof *np * (size_t)(env[e].n + 1));
                if (!np) break;
                env[e].p = np;
                env[e].p[env[e].n++] = (Part){ j, 0, d_f32(t, item + 4) };
            }
        }
    }

    /* the texture coordinate sets its material's layers read */
    Shape s; memset(&s, 0, sizeof s);
    for (int i = 0; i < mt->nlayers; i++) {
        if (mt->layers[i].coord != 0) continue;
        int known = 0;
        for (int k = 0; k < s.nsrc; k++) known |= s.src[k] == mt->layers[i].source;
        if (!known && s.nsrc < MAX_LAYERS) s.src[s.nsrc++] = mt->layers[i].source;
    }
    int uva[MAX_LAYERS];
    for (int k = 0; k < s.nsrc; k++) uva[k] = FIND(VA_TEX0 + s.src[k]);
    const Attr* pa = &attrs[position];
    const Attr* na_ = normal >= 0 ? &attrs[normal] : NULL;
    const Attr* ca = color >= 0 ? &attrs[color] : NULL;
    const int psize = comp_size(pa->type), nsize = na_ ? comp_size(na_->type) : 0;
    const int uses_vertices = (mt->diffuseSource | mt->alphaSource) & 2;

    /* vertices made as the corners reach them, each once */
    VMap vm = { NULL, NULL, 0, na };
    vm.cap = 1; while (vm.cap < ntris * 2) vm.cap *= 2;
    vm.keys = malloc(sizeof *vm.keys * vm.cap * (size_t)(na ? na : 1)); vm.ids = malloc(sizeof *vm.ids * vm.cap);
    size_t capn = 256;
    s.pos = malloc(sizeof(float) * 3 * capn); s.nrm = malloc(sizeof(float) * 3 * capn); s.draw = malloc(sizeof(u16) * capn);
    s.color = ca && uses_vertices ? malloc(sizeof(float) * 4 * capn) : NULL;
    for (int k = 0; k < s.nsrc; k++) s.uv[k] = malloc(sizeof(float) * 2 * capn);
    s.index = malloc(sizeof(u32) * ntris);
    int ok = vm.keys && vm.ids && s.pos && s.nrm && s.draw && s.index && (!ca || !uses_vertices || s.color);
    for (int k = 0; k < s.nsrc; k++) ok = ok && s.uv[k];
    if (ok) for (size_t i = 0; i < vm.cap; i++) vm.ids[i] = -1;
    for (size_t c = 0; ok && c < ntris; c++) {
        /* the GameCube's triangles wind the other way round: a, c, b */
        const size_t corner = (c % 3 == 0) ? c : (c % 3 == 1) ? c + 1 : c - 1;
        const int32_t* v = verts + (size_t)tris[corner] * (size_t)na;
        size_t slot = (size_t)vhash(v, na) & (vm.cap - 1);
        int id = -1;
        while (vm.ids[slot] >= 0) {
            if (!memcmp(vm.keys + slot * (size_t)na, v, sizeof *v * (size_t)na)) { id = vm.ids[slot]; break; }
            slot = (slot + 1) & (vm.cap - 1);
        }
        if (id < 0) {
            id = s.n;
            if ((size_t)s.n == capn) {
                capn *= 2;
                s.pos = realloc(s.pos, sizeof(float) * 3 * capn); s.nrm = realloc(s.nrm, sizeof(float) * 3 * capn); s.draw = realloc(s.draw, sizeof(u16) * capn);
                if (s.color) s.color = realloc(s.color, sizeof(float) * 4 * capn);
                for (int k = 0; k < s.nsrc; k++) s.uv[k] = realloc(s.uv[k], sizeof(float) * 2 * capn);
                ok = s.pos && s.nrm && s.draw && (!ca || !uses_vertices || s.color);
                for (int k = 0; k < s.nsrc; k++) ok = ok && s.uv[k];
                if (!ok) break;
            }
            const u32 pat = (u32)v[position];
            for (int k = 0; k < 3; k++) s.pos[id * 3 + k] = (float)(k < position_count(pa) ? component(t, pat + (u32)(k * psize), pa->type, pa->scale) : 0);
            if (na_) for (int k = 0; k < 3; k++) s.nrm[id * 3 + k] = (float)component(t, (u32)v[normal] + (u32)(k * nsize), na_->type, na_->scale);
            else { s.nrm[id * 3] = 0; s.nrm[id * 3 + 1] = 1; s.nrm[id * 3 + 2] = 0; }
            for (int k = 0; k < s.nsrc; k++) {
                if (uva[k] < 0) { s.uv[k][id * 2] = 0; s.uv[k][id * 2 + 1] = 0; continue; }
                const Attr* ua = &attrs[uva[k]];
                const u32 uat = (u32)v[uva[k]];
                s.uv[k][id * 2] = (float)component(t, uat, ua->type, ua->scale);
                s.uv[k][id * 2 + 1] = ua->comps ? (float)component(t, uat + (u32)comp_size(ua->type), ua->type, ua->scale) : 0;
            }
            if (s.color) { double cc[4]; read_color(t, (u32)v[color], ca->type, cc); for (int k = 0; k < 4; k++) s.color[id * 4 + k] = (float)cc[k]; }
            /* its draw matrix (drawOf) */
            Part own = { owner, 0, 1 };
            int d;
            if (!enveloped) d = draw_add(m, &own, 1, 0, 0, 0, 0);
            else {
                const int pn = matrix >= 0 ? v[matrix] : 0, e = pn / 3;
                const Envelope* ev = e >= 0 && e < nenv ? &env[e] : NULL;
                if (!ev || !ev->n) d = draw_add(m, &own, 1, 0, 0, 0, 0);
                else {
                    const int single = ev->p[0].weight >= 1, np = single ? 1 : ev->n;
                    Part parts[64];
                    for (int k = 0; k < np; k++) parts[k] = (Part){ ev->p[k].joint, !(single && !has_node), single ? 1 : ev->p[k].weight };
                    d = draw_add(m, parts, np, has_node, owner, nskel, nkind);
                }
            }
            s.draw[id] = (u16)d;
            memcpy(vm.keys + slot * (size_t)na, v, sizeof *v * (size_t)na);
            vm.ids[slot] = id;
            s.n++;
        }
        s.index[s.nidx++] = (u32)id;
    }
    for (int e = 0; e < nenv && env; e++) free(env[e].p);
    free(env); free(verts); free(tris); free(vm.keys); free(vm.ids);
    #undef FIND
    #undef TRI
    if (!ok) { free(s.pos); free(s.nrm); free(s.draw); free(s.color); free(s.index); for (int k = 0; k < s.nsrc; k++) free(s.uv[k]); return 0; }
    s.material = mindex;
    s.doubleSided = !(flags & (0x4000 | 0x8000));
    Shape* ns = realloc(m->shapes, sizeof *ns * (size_t)(m->nshape + 1));
    if (!ns) return 0;
    m->shapes = ns;
    m->shapes[m->nshape++] = s;
    return 1;
}

/* every drawn joint's display objects in file order, with each one's material's index (eachDisplayObject) */
typedef struct { u32 dobj, mat; int owner, index; } DObj;
static int display_objects(Model* m, DObj** out)
{
    const Dat* t = &m->dat;
    u32* mats = NULL; int nm = 0, n = 0;
    *out = NULL;
    for (int j = 0; j < m->nj; j++) {
        if (m->joints[j].flags & (SPLINE | PARTICLE | HIDDEN)) continue;
        int guard = 0;
        for (u32 dobj = d_ptr(t, m->joints[j].offset + 0x10); dobj && guard < 1024; dobj = d_ptr(t, dobj + 4), guard++) {
            const u32 mat = d_ptr(t, dobj + 8);
            int index = -1;
            for (int k = 0; k < nm; k++) if (mats[k] == mat) { index = k; break; }
            if (index < 0) { u32* nmats = realloc(mats, sizeof *mats * (size_t)(nm + 1)); if (!nmats) break; mats = nmats; mats[nm] = mat; index = nm++; }
            DObj* no = realloc(*out, sizeof **out * (size_t)(n + 1));
            if (!no) break;
            *out = no;
            (*out)[n++] = (DObj){ dobj, mat, j, index };
        }
    }
    free(mats);
    return n;
}

/* --- the opening motion (pokedex-page.js openingMotion, over hsd-model.js readHeader) */

static double clip_length_walk(const Dat* t, u32 start, int depth)
{
    double length = 0;
    if (depth > 256) return 0;
    for (u32 at = start; at; at = d_ptr(t, at + 4)) {
        const u32 aobj = d_ptr(t, at + 8);
        if (aobj) length = fmax(length, d_f32(t, aobj + 4));
        length = fmax(length, clip_length_walk(t, d_ptr(t, at), depth + 1));
    }
    return length;
}

static int opening_motion(const Model* m)
{
    const u8* p = m->pkx; const size_t n = m->npkx;
    if (n >= 0x40 && be32_at(p, n, 0x10) == 5) {
        const int count = (int)be32_at(p, n, 8);
        const u32 slots = 0x40 + ((be32_at(p, n, 0) + 31) & ~31u) + ((be32_at(p, n, 4) + 31) & ~31u);
        if (count <= 32 && slots + (size_t)count * 0xd0 <= n) {
            int overlay[3];
            for (int k = 0; k < 3; k++) { const int32_t v = (int32_t)be32_at(p, n, 0x18 + k * 4); overlay[k] = v >= 0 && v < m->nclips ? v : -1; }
            static const int ORDER[11] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 9};
            for (int i = 0; i < count; i++) {
                const int slot = i < 11 ? ORDER[i] : i;
                const u32 at = slots + (u32)slot * 0xd0, k_n = be32_at(p, n, at + 4) < 8 ? be32_at(p, n, at + 4) : 8;
                for (u32 k = 0; k < k_n; k++) {
                    const u32 type = be32_at(p, n, at + 0x8c + k * 8), index = be32_at(p, n, at + 0x8c + k * 8 + 4);
                    if (type || index >= (u32)m->nclips || (int)index == overlay[0] || (int)index == overlay[1] || (int)index == overlay[2]) continue;
                    return (int)index;   /* the first motion named */
                }
            }
        }
    }
    for (int i = 0; i < m->nclips; i++) if (m->lengths[i] >= 20) return i;
    return -1;
}

/* --- animation tracks (hsd-model.js Track: the game's HSD_FObjInterpretAnim) */

typedef struct {
    const Dat* t; u32 ad, head, length, fracValue, fracSlope;
    double time, p0, p1, d0, d1, term;
    int state, op, interpolation, pack, keyPending, keyHit, slopeDirty;
    float* target; int mode;   /* 0 a value, 1 a joint's scale (kept above MIN_SCALE), 2 an alpha (1 - value) */
} Track;

static void track_init(Track* k, const Dat* t, u32 at, u32 length, double start, u32 fv, u32 fs, float* target, int mode)
{
    memset(k, 0, sizeof *k);
    k->t = t; k->ad = k->head = at; k->length = length; k->fracValue = fv; k->fracSlope = fs; k->target = target; k->mode = mode;
    k->time = trunc(start);
    k->state = 1;
}
static u32 tk_byte(Track* k) { return d_u8(k->t, k->ad++); }
static double tk_float(Track* k, u32 frac)
{
    const Dat* t = k->t;
    if (frac == 0) { u32 v = k->ad + 4 <= t->n ? (u32)t->d[k->ad] | (u32)t->d[k->ad + 1] << 8 | (u32)t->d[k->ad + 2] << 16 | (u32)t->d[k->ad + 3] << 24 : 0;
        float f; memcpy(&f, &v, 4); k->ad += 4; return f; }
    const double den = ldexp(1.0, (int)(frac & 0x1f));
    const u32 lo = d_u8(t, k->ad), hi = d_u8(t, k->ad + 1);
    switch (frac & 0xe0) {
    case 0x20: k->ad += 2; return (int16_t)(lo | hi << 8) / den;
    case 0x40: k->ad += 2; return (lo | hi << 8) / den;
    case 0x60: k->ad += 1; return (int8_t)lo / den;
    case 0x80: k->ad += 1; return lo / den;
    default: return 0;
    }
}
static int tk_pack(Track* k)
{
    u32 byte = tk_byte(k);
    double count = ((byte >> 4) & 7) + 1, shift = 3;
    if (!(byte & 0x80)) return (int)count;
    int guard = 0;
    do { byte = tk_byte(k); count += (byte & 0x7f) * ldexp(1.0, (int)shift); shift += 7; } while ((byte & 0x80) && ++guard < 8);
    return (int)count;
}
static double tk_wait(Track* k)
{
    double value = 0; int shift = 0, guard = 0; u32 byte;
    do { byte = tk_byte(k); value += (byte & 0x7f) * ldexp(1.0, shift); shift += 7; } while ((byte & 0x80) && ++guard < 8);
    return value;
}
static void tk_launch(Track* k)
{
    if (!k->keyPending) return;
    k->interpolation = k->op; k->keyPending = 0; k->keyHit = 1; k->p0 = k->p1;
}
static int tk_load(Track* k)
{
    if (k->ad - k->head >= k->length) return 6;
    k->interpolation = k->op;
    if (!k->pack) { k->op = (int)(d_u8(k->t, k->ad) & 0x0f); k->pack = tk_pack(k); }
    k->pack--;
    const int next = k->state == 1 ? 3 : 4;
    switch (k->op) {
    case 1: case 2:
        k->p0 = k->p1; k->p1 = tk_float(k, k->fracValue);
        if (k->interpolation != 5) { k->d0 = k->d1; k->d1 = 0; }
        return k->state = next;
    case 3: k->p0 = k->p1; k->d0 = k->d1; k->p1 = tk_float(k, k->fracValue); k->d1 = 0; return k->state = next;
    case 4: k->p0 = k->p1; k->p1 = tk_float(k, k->fracValue); k->d0 = k->d1; k->d1 = tk_float(k, k->fracSlope); return k->state = next;
    case 5: k->d0 = k->d1; k->d1 = tk_float(k, k->fracSlope); return k->state;
    case 6: tk_launch(k); k->p1 = tk_float(k, k->fracValue); k->keyPending = 1; return k->state = next;
    default: return 0;
    }
}
static double hermite(double inverse, double time, double p0, double p1, double d0, double d1)
{
    const double squared = time * time, inverse2 = inverse * inverse;
    const double a = squared * inverse, b = inverse2 * (squared * time), c = 2 * b * inverse, d = 3 * squared * inverse2;
    return d1 * (b - a) + d0 * (time + (b - a) - a) + p0 * (1 + (c - d)) + p1 * (-c + d);
}
static void tk_update(Track* k, double v)
{
    if (k->mode == 1) *k->target = (float)(fabs(v) < MIN_SCALE ? MIN_SCALE : v);
    else if (k->mode == 2) *k->target = (float)fmin(1, fmax(0, 1 - v));
    else *k->target = (float)v;
}
static void tk_emit(Track* k)
{
    switch (k->interpolation) {
    case 6: if (!k->keyHit) return; k->keyHit = 0; tk_update(k, k->p0); return;
    case 1: tk_update(k, k->time >= k->term ? k->p1 : k->p0); return;
    case 2:
        if (k->slopeDirty) { k->slopeDirty = 0; if (k->term) k->d0 = (k->p1 - k->p0) / k->term; else { k->d0 = 0; k->p0 = k->p1; } }
        tk_update(k, k->d0 * k->time + k->p0);
        return;
    case 3: case 4: case 5: tk_update(k, k->term ? hermite(1 / k->term, k->time, k->p0, k->p1, k->d0, k->d1) : k->p1); return;
    default: return;
    }
}
static void tk_advance(Track* k, double rate)
{
    if (!k->state) return;
    k->time += rate;
    if (k->time < 0) return;
    int state = k->state; double carry = 0;
    for (int guard = 0; guard < 100000; guard++) {
        switch (state) {
        case 6: k->time += carry; tk_launch(k); tk_emit(k); k->state = 6; return;
        case 1: case 2: state = tk_load(k); break;
        case 3:
            if (k->keyHit) tk_emit(k);
            if (k->ad - k->head >= k->length) state = 6;
            else { k->term = tk_wait(k); k->slopeDirty = 1; state = k->state = 2; }
            break;
        case 4:
            if (k->term <= k->time) { state = k->state = 3; carry = k->term; k->time -= k->term; break; }
            tk_emit(k); k->state = 5; return;
        case 5: state = k->state = 4; break;
        default: k->state = 0; return;
        }
    }
    k->state = 0;
}

/* --- one animation, baked to frames (bakeClip, bakeTextureTracks) */

typedef struct { int material, layer; float current[4]; float* values; } TexTrack;
typedef struct { int material; float current; float* values; } AlphaTrack;
typedef struct {
    int frames;           /* kept: no more than FRAME_LIMIT */
    float* values;        /* frames x joints x 9 */
    TexTrack* tex; int ntex;
    AlphaTrack* alpha; int nalpha;
} Clip;

static void clip_free(Clip* c)
{
    free(c->values);
    for (int i = 0; i < c->ntex; i++) free(c->tex[i].values);
    for (int i = 0; i < c->nalpha; i++) free(c->alpha[i].values);
    free(c->tex); free(c->alpha);
    memset(c, 0, sizeof *c);
}

typedef struct { Track* v; int n, cap; } Tracks;
static Track* tracks_add(Tracks* ts)
{
    if (ts->n == ts->cap) { ts->cap = ts->cap ? ts->cap * 2 : 64; Track* nv = realloc(ts->v, sizeof *nv * (size_t)ts->cap); if (!nv) return NULL; ts->v = nv; }
    return &ts->v[ts->n++];
}

static const int TRACK_CHANNEL[11] = {-1, 3, 4, 5, -1, 6, 7, 8, 0, 1, 2};

typedef struct { Model* m; Tracks* ts; float* current; int next; } JWalk;
static void joint_anim_walk(JWalk* w, u32 start, u32 jstart, int depth)
{
    const Dat* t = &w->m->dat;
    if (depth > 256) return;
    for (u32 anim = start, joint = jstart; anim && joint; anim = d_ptr(t, anim + 4), joint = d_ptr(t, joint + 0x0c)) {
        const int j = w->next++;
        const u32 aobj = d_ptr(t, anim + 8);
        if (aobj && j < w->m->nj)
            for (u32 at = d_ptr(t, aobj + 8); at; at = d_ptr(t, at)) {
                const u32 type = d_u8(t, at + 0x0c), data = d_ptr(t, at + 0x10);
                const int channel = type < 11 ? TRACK_CHANNEL[type] : -1;
                if (channel < 0 || !data) continue;
                Track* k = tracks_add(w->ts);
                if (!k) return;
                track_init(k, t, data, d_u32(t, at + 4), d_f32(t, at + 8), d_u8(t, at + 0x0d), d_u8(t, at + 0x0e), &w->current[j * 9 + channel], channel < 3);
            }
        joint_anim_walk(w, d_ptr(t, anim), d_ptr(t, joint + 8), depth + 1);
    }
}

typedef struct { Model* m; Tracks* ts; DObj* dobjs; int ndobj; Clip* c; int frames; } TWalk;
static const DObj* dobj_of(const TWalk* w, u32 dobj) { for (int i = 0; i < w->ndobj; i++) if (w->dobjs[i].dobj == dobj) return &w->dobjs[i]; return NULL; }
static void tex_anim_walk(TWalk* w, u32 start, u32 jstart, int depth)
{
    const Dat* t = &w->m->dat;
    if (depth > 256) return;
    for (u32 anim = start, joint = jstart; anim && joint; anim = d_ptr(t, anim + 4), joint = d_ptr(t, joint + 0x0c)) {
        for (u32 item = d_ptr(t, anim + 8), dobj = d_ptr(t, joint + 0x10); item && dobj; item = d_ptr(t, item), dobj = d_ptr(t, dobj + 4)) {
            const DObj* known = dobj_of(w, dobj);
            for (u32 tex = d_ptr(t, item + 8); tex; tex = d_ptr(t, tex)) {
                const u32 aobj = d_ptr(t, tex + 8);
                if (!known || !aobj) continue;
                u32 objs[MAX_LAYERS];
                const int nl = layer_objects(t, known->mat, objs);
                int li = -1;
                for (int i = 0; i < nl; i++) if (d_u32(t, objs[i] + 8) == d_u32(t, tex + 4)) { li = i; break; }
                if (li < 0) continue;
                TexTrack* tt = NULL;
                for (int i = 0; i < w->c->ntex; i++) if (w->c->tex[i].material == known->index && w->c->tex[i].layer == li) tt = &w->c->tex[i];
                if (!tt) {
                    TexTrack* nt = realloc(w->c->tex, sizeof *nt * (size_t)(w->c->ntex + 1));
                    if (!nt) return;
                    w->c->tex = nt;
                    tt = &w->c->tex[w->c->ntex++];
                    const u32 lo = objs[li];
                    tt->material = known->index; tt->layer = li;
                    tt->current[0] = d_f32(t, lo + 0x28); tt->current[1] = d_f32(t, lo + 0x2c); tt->current[2] = d_f32(t, lo + 0x1c); tt->current[3] = d_f32(t, lo + 0x20);
                    tt->values = calloc((size_t)w->frames * 4, sizeof(float));
                }
                const int ti = (int)(tt - w->c->tex);
                for (u32 at = d_ptr(t, aobj + 8); at; at = d_ptr(t, at)) {
                    const u32 type = d_u8(t, at + 0x0c), data = d_ptr(t, at + 0x10);
                    const int slot = type >= 2 && type <= 5 ? (int)type - 2 : -1;
                    if (slot < 0 || !data) continue;
                    Track* k = tracks_add(w->ts);
                    if (!k) return;
                    /* (the track's target is fixed up once all are made: the list moves as it grows) */
                    track_init(k, t, data, d_u32(t, at + 4), d_f32(t, at + 8), d_u8(t, at + 0x0d), d_u8(t, at + 0x0e), NULL, 0);
                    k->target = (float*)(intptr_t)(1 + ti * 8 + slot);   /* tex track ti, slot */
                }
            }
            /* the material's own tracks: its alpha */
            const u32 aobj = d_ptr(t, item + 4);
            if (known && aobj)
                for (u32 at = d_ptr(t, aobj + 8); at; at = d_ptr(t, at)) {
                    const u32 data = d_ptr(t, at + 0x10);
                    if (d_u8(t, at + 0x0c) != 10 || !data) continue;
                    int ai = -1;
                    for (int i = 0; i < w->c->nalpha; i++) if (w->c->alpha[i].material == known->index) ai = i;
                    if (ai < 0) {
                        AlphaTrack* na = realloc(w->c->alpha, sizeof *na * (size_t)(w->c->nalpha + 1));
                        if (!na) return;
                        w->c->alpha = na;
                        ai = w->c->nalpha++;
                        w->c->alpha[ai].material = known->index; w->c->alpha[ai].current = 1;
                        w->c->alpha[ai].values = malloc(sizeof(float) * (size_t)w->frames);
                        for (int f = 0; w->c->alpha[ai].values && f < w->frames; f++) w->c->alpha[ai].values[f] = 1;
                    }
                    Track* k = tracks_add(w->ts);
                    if (!k) return;
                    track_init(k, t, data, d_u32(t, at + 4), d_f32(t, at + 8), d_u8(t, at + 0x0d), d_u8(t, at + 0x0e), NULL, 2);
                    k->target = (float*)(intptr_t)(-1 - ai);   /* alpha track ai */
                }
        }
        tex_anim_walk(w, d_ptr(t, anim), d_ptr(t, joint + 8), depth + 1);
    }
}

static __thread int frame_limit = FRAME_LIMIT;   /* (MAX_FRAMES for dexhsd_hr_clip, which needs a clip whole) */
static int bake_clip(Model* m, int index, Clip* c)
{
    memset(c, 0, sizeof *c);
    const Dat* t = &m->dat;
    const u32 root = m->clips[index];
    int full = m->lengths[index];
    if (full > MAX_FRAMES) full = MAX_FRAMES;
    if (full < 1) full = 1;
    const int frames = full < frame_limit ? full : frame_limit, nj = m->nj;
    c->frames = frames;
    c->values = malloc(sizeof(float) * (size_t)frames * (size_t)nj * 9);
    float* current = malloc(sizeof(float) * (size_t)nj * 9);
    if (!c->values || !current) { free(current); return 0; }
    for (int j = 0; j < nj; j++) {
        const Joint* jt = &m->joints[j];
        for (int k = 0; k < 3; k++) { current[j * 9 + k] = jt->scale[k]; current[j * 9 + 3 + k] = jt->rot[k]; current[j * 9 + 6 + k] = jt->tr[k]; }
    }
    Tracks joint = {0}, tex = {0};
    JWalk jw = { m, &joint, current, 0 };
    joint_anim_walk(&jw, root, m->first_joint, 0);
    u32 troots[512];
    const int ntr = d_list(t, d_ptr(t, m->set + 8), troots, 512);
    const u32 troot = index < ntr ? troots[index] : 0;
    if (troot) {
        DObj* dobjs; const int nd = display_objects(m, &dobjs);
        TWalk tw = { m, &tex, dobjs, nd, c, frames };
        tex_anim_walk(&tw, troot, m->first_joint, 0);
        free(dobjs);
        for (int i = 0; i < tex.n; i++) {
            const intptr_t code = (intptr_t)tex.v[i].target;
            if (code > 0) { const int ti = (int)((code - 1) / 8), slot = (int)((code - 1) % 8); tex.v[i].target = &c->tex[ti].current[slot]; }
            else tex.v[i].target = &c->alpha[-1 - code].current;
        }
    }
    for (int f = 0; f < frames; f++) {
        for (int i = 0; i < joint.n; i++) tk_advance(&joint.v[i], f ? 1 : 0);
        memcpy(c->values + (size_t)f * nj * 9, current, sizeof(float) * (size_t)nj * 9);
        for (int i = 0; i < tex.n; i++) tk_advance(&tex.v[i], f ? 1 : 0);
        for (int i = 0; i < c->ntex; i++) if (c->tex[i].values) memcpy(c->tex[i].values + f * 4, c->tex[i].current, sizeof(float) * 4);
        for (int i = 0; i < c->nalpha; i++) if (c->alpha[i].values) c->alpha[i].values[f] = c->alpha[i].current;
    }
    free(joint.v); free(tex.v); free(current);
    return 1;
}

/* ------------------------------------------------------------------ posing (model-rig.js; three.js's Matrix4 math) */

typedef double M4[16];   /* column-major, as three.js keeps a Matrix4's elements */

static void m_identity(double* m) { memset(m, 0, sizeof(M4)); m[0] = m[5] = m[10] = m[15] = 1; }
static void m_mul(double* te, const double* ae, const double* be)   /* three.js multiplyMatrices */
{
    const double a11 = ae[0], a12 = ae[4], a13 = ae[8], a14 = ae[12], a21 = ae[1], a22 = ae[5], a23 = ae[9], a24 = ae[13];
    const double a31 = ae[2], a32 = ae[6], a33 = ae[10], a34 = ae[14], a41 = ae[3], a42 = ae[7], a43 = ae[11], a44 = ae[15];
    const double b11 = be[0], b12 = be[4], b13 = be[8], b14 = be[12], b21 = be[1], b22 = be[5], b23 = be[9], b24 = be[13];
    const double b31 = be[2], b32 = be[6], b33 = be[10], b34 = be[14], b41 = be[3], b42 = be[7], b43 = be[11], b44 = be[15];
    te[0] = a11 * b11 + a12 * b21 + a13 * b31 + a14 * b41; te[4] = a11 * b12 + a12 * b22 + a13 * b32 + a14 * b42;
    te[8] = a11 * b13 + a12 * b23 + a13 * b33 + a14 * b43; te[12] = a11 * b14 + a12 * b24 + a13 * b34 + a14 * b44;
    te[1] = a21 * b11 + a22 * b21 + a23 * b31 + a24 * b41; te[5] = a21 * b12 + a22 * b22 + a23 * b32 + a24 * b42;
    te[9] = a21 * b13 + a22 * b23 + a23 * b33 + a24 * b43; te[13] = a21 * b14 + a22 * b24 + a23 * b34 + a24 * b44;
    te[2] = a31 * b11 + a32 * b21 + a33 * b31 + a34 * b41; te[6] = a31 * b12 + a32 * b22 + a33 * b32 + a34 * b42;
    te[10] = a31 * b13 + a32 * b23 + a33 * b33 + a34 * b43; te[14] = a31 * b14 + a32 * b24 + a33 * b34 + a34 * b44;
    te[3] = a41 * b11 + a42 * b21 + a43 * b31 + a44 * b41; te[7] = a41 * b12 + a42 * b22 + a43 * b32 + a44 * b42;
    te[11] = a41 * b13 + a42 * b23 + a43 * b33 + a44 * b43; te[15] = a41 * b14 + a42 * b24 + a43 * b34 + a44 * b44;
}
static void m_invert(double* te)   /* three.js invert */
{
    const double n11 = te[0], n21 = te[1], n31 = te[2], n41 = te[3], n12 = te[4], n22 = te[5], n32 = te[6], n42 = te[7];
    const double n13 = te[8], n23 = te[9], n33 = te[10], n43 = te[11], n14 = te[12], n24 = te[13], n34 = te[14], n44 = te[15];
    const double t1 = n11 * n22 - n21 * n12, t2 = n11 * n32 - n31 * n12, t3 = n11 * n42 - n41 * n12, t4 = n21 * n32 - n31 * n22;
    const double t5 = n21 * n42 - n41 * n22, t6 = n31 * n42 - n41 * n32, t7 = n13 * n24 - n23 * n14, t8 = n13 * n34 - n33 * n14;
    const double t9 = n13 * n44 - n43 * n14, t10 = n23 * n34 - n33 * n24, t11 = n23 * n44 - n43 * n24, t12 = n33 * n44 - n43 * n34;
    const double det = t1 * t12 - t2 * t11 + t3 * t10 + t4 * t9 - t5 * t8 + t6 * t7;
    if (det == 0) { memset(te, 0, sizeof(M4)); return; }
    const double di = 1 / det;
    te[0] = (n22 * t12 - n32 * t11 + n42 * t10) * di; te[1] = (n31 * t11 - n21 * t12 - n41 * t10) * di;
    te[2] = (n24 * t6 - n34 * t5 + n44 * t4) * di;    te[3] = (n33 * t5 - n23 * t6 - n43 * t4) * di;
    te[4] = (n32 * t9 - n12 * t12 - n42 * t8) * di;   te[5] = (n11 * t12 - n31 * t9 + n41 * t8) * di;
    te[6] = (n34 * t3 - n14 * t6 - n44 * t2) * di;    te[7] = (n13 * t6 - n33 * t3 + n43 * t2) * di;
    te[8] = (n12 * t11 - n22 * t9 + n42 * t7) * di;   te[9] = (n21 * t9 - n11 * t11 - n41 * t7) * di;
    te[10] = (n14 * t5 - n24 * t3 + n44 * t1) * di;   te[11] = (n23 * t3 - n13 * t5 - n43 * t1) * di;
    te[12] = (n22 * t8 - n12 * t10 - n32 * t7) * di;  te[13] = (n11 * t10 - n21 * t8 + n31 * t7) * di;
    te[14] = (n24 * t2 - n14 * t4 - n34 * t1) * di;   te[15] = (n13 * t4 - n23 * t2 + n33 * t1) * di;
}

/* a joint's local matrix (jointMatrix: HSD_MtxSRT) */
static void joint_matrix(const float* scale, const float* rot, const float* tr, const double* ps, double* e)
{
    const double sinX = sin(rot[0]), cosX = cos(rot[0]), sinY = sin(rot[1]), cosY = cos(rot[1]), sinZ = sin(rot[2]), cosZ = cos(rot[2]);
    double sx0 = scale[0], sy0 = scale[1], sz0 = scale[2], sx1 = sx0, sy1 = sy0, sz1 = sz0, sx2 = sx0, sy2 = sy0, sz2 = sz0;
    if (ps) {
        const double px = ps[0], py = ps[1], pz = ps[2], ix = 1 / px, iy = 1 / py, iz = 1 / pz;
        sy2 *= py * ix; sz2 *= pz * ix; sx1 *= px * iy; sz1 *= pz * iy; sx0 *= px * iz; sy0 *= py * iz;
    }
    e[0] = cosZ * sx2 * cosY; e[1] = sinZ * sx1 * cosY; e[2] = -sx0 * sinY; e[3] = 0;
    e[4] = sy2 * (cosZ * sinX * sinY - cosX * sinZ); e[5] = sy1 * (sinZ * sinX * sinY + cosX * cosZ); e[6] = cosY * sy0 * sinX; e[7] = 0;
    e[8] = sz2 * (cosZ * cosX * sinY + sinX * sinZ); e[9] = sz1 * (sinZ * cosX * sinY - sinX * cosZ); e[10] = cosY * sz0 * cosX; e[11] = 0;
    e[12] = tr[0]; e[13] = tr[1]; e[14] = tr[2]; e[15] = 1;
}

typedef struct {
    Model* m;
    M4* world; M4* ib;
    double (*scales)[3]; u8* has_scale;
    double (*plain)[3];        /* followed joints' places, as first posed */
    double (*targets)[3]; u8* has_target;
    int* constrained; int ncon;
    int* followed; int nfol;
    int* joint2; int* effector;  /* each JOINT1 limb's */
} Rig;

static int child_of(const Model* m, int j, int limb)
{
    for (int k = 0; k < m->nj; k++) if (m->joints[k].parent == j && m->joints[k].has_c && m->joints[k].limb == limb) return k;
    return -1;
}

static void rig_free(Rig* r)
{
    free(r->world); free(r->ib); free(r->scales); free(r->has_scale); free(r->plain); free(r->targets); free(r->has_target);
    free(r->constrained); free(r->followed); free(r->joint2); free(r->effector);
    memset(r, 0, sizeof *r);
}

static int rig_init(Rig* r, Model* m)
{
    memset(r, 0, sizeof *r);
    const int n = m->nj ? m->nj : 1;
    r->m = m;
    r->world = calloc((size_t)n, sizeof(M4)); r->ib = calloc((size_t)n, sizeof(M4));
    r->scales = calloc((size_t)n, sizeof *r->scales); r->has_scale = calloc((size_t)n, 1);
    r->plain = calloc((size_t)n, sizeof *r->plain); r->targets = calloc((size_t)n, sizeof *r->targets); r->has_target = calloc((size_t)n, 1);
    r->constrained = calloc((size_t)n, sizeof(int)); r->followed = calloc((size_t)n, sizeof(int));
    r->joint2 = calloc((size_t)n, sizeof(int)); r->effector = calloc((size_t)n, sizeof(int));
    if (!r->world || !r->ib || !r->scales || !r->has_scale || !r->plain || !r->targets || !r->has_target || !r->constrained || !r->followed || !r->joint2 || !r->effector) { rig_free(r); return 0; }
    for (int j = 0; j < m->nj; j++) {
        if (m->joints[j].has_ib) memcpy(r->ib[j], m->joints[j].ib, sizeof(M4)); else m_identity(r->ib[j]);
        r->scales[j][0] = r->scales[j][1] = r->scales[j][2] = 1;
        if (m->joints[j].has_c) r->constrained[r->ncon++] = j;
    }
    for (int i = 0; i < r->ncon; i++) {
        const Joint* jt = &m->joints[r->constrained[i]];
        for (int k = 0; k < jt->nrefs; k++) {
            int known = 0;
            for (int f = 0; f < r->nfol; f++) known |= r->followed[f] == jt->refs[k].joint;
            if (!known) r->followed[r->nfol++] = jt->refs[k].joint;
        }
    }
    for (int j = 0; j < m->nj; j++) {
        r->joint2[j] = r->effector[j] = -1;
        if (m->joints[j].has_c && m->joints[j].limb == 1 && m->joints[j].has_hint) {
            r->joint2[j] = child_of(m, j, 2);
            r->effector[j] = r->joint2[j] >= 0 ? child_of(m, r->joint2[j], 3) : child_of(m, j, 3);
        }
    }
    return 1;
}

static void m_place(const double* m, double* o) { o[0] = m[12]; o[1] = m[13]; o[2] = m[14]; }
static void m_axis(const double* m, int c, double* o) { o[0] = m[c * 4]; o[1] = m[c * 4 + 1]; o[2] = m[c * 4 + 2]; }
static void m_set(double* e, const double* x, const double* y, const double* z, const double* p)
{
    e[0] = x[0]; e[1] = x[1]; e[2] = x[2]; e[4] = y[0]; e[5] = y[1]; e[6] = y[2]; e[8] = z[0]; e[9] = z[1]; e[10] = z[2];
    e[12] = p[0]; e[13] = p[1]; e[14] = p[2]; e[3] = e[7] = e[11] = 0; e[15] = 1;
}
static void turn_about(const double* axis, double angle, const double* v, double* o)
{
    V3 u; v_unit(axis, u);
    const double x = u[0], y = u[1], z = u[2], c = cos(angle), s = sin(angle), t = 1 - c;
    V3 r = { (t * x * x + c) * v[0] + (t * x * y - s * z) * v[1] + (t * x * z + s * y) * v[2],
             (t * x * y + s * z) * v[0] + (t * y * y + c) * v[1] + (t * y * z - s * x) * v[2],
             (t * x * z - s * y) * v[0] + (t * y * z + s * x) * v[1] + (t * z * z + c) * v[2] };
    memcpy(o, r, sizeof r);
}

/* the average place of a joint's references of one type (a followed joint before this one as constrained, else as first posed) */
static int refs_average(Rig* r, int j, int owner_j, u32 type, double* out)
{
    const Joint* jt = &r->m->joints[j];
    V3 sum = {0, 0, 0};
    int n = 0;
    for (int k = 0; k < jt->nrefs; k++) {
        if (jt->refs[k].type != type) continue;
        const int f = jt->refs[k].joint;
        V3 p;
        if (f < owner_j) m_place(r->world[f], p); else memcpy(p, r->plain[f], sizeof p);
        v_add(sum, p, sum);
        n++;
    }
    if (n) v_scale(sum, 1.0 / n, out);
    return n;
}
static const double* world_scale(Rig* r, int k) { static const double one[3] = {1, 1, 1}; return r->has_scale[k] ? r->scales[k] : one; }

static void apply_constraint(Rig* r, int j, const float* values)
{
    const Model* m = r->m;
    const Joint* jt = &m->joints[j];
    const int parent = jt->parent, limb = jt->limb;
    const Joint* pj = parent >= 0 ? &m->joints[parent] : NULL;
    if (limb == 1 && jt->has_hint) {
        const int joint2 = r->joint2[j], effector = r->effector[j];
        if (effector < 0) return;
        V3 target;
        if (!refs_average(r, effector, j, 1, target)) return;
        const Joint* h2 = joint2 >= 0 && m->joints[joint2].has_hint ? &m->joints[joint2] : NULL;
        const double* s = world_scale(r, j);
        const double a = jt->hlen * s[0], b = h2 ? h2->hlen * values[joint2 * 9] * s[0] : 0;
        V3 base = {0, 0, 0};
        if (parent >= 0) m_place(r->world[parent], base);
        memcpy(r->targets[effector], target, sizeof target); r->has_target[effector] = 1;
        V3 toward; v_sub(target, base, toward);
        const double d2 = v_dot(toward, toward);
        if (d2 <= 1e-8) return;
        V3 normal, side, pole;
        if (refs_average(r, j, j, 3, pole)) {
            v_sub(pole, base, side);
            if (jt->hturn) turn_about(toward, jt->hturn, side, side);
            v_cross(toward, side, normal);
            v_cross(normal, toward, side);
        } else {
            m_axis(r->world[j], 2, normal);
            v_cross(normal, toward, side);
            v_cross(toward, side, normal);
        }
        v_unit(normal, normal); v_unit(side, side);
        const double a2 = a * a, b2 = b * b, t = a2 - b2, h2v = fmax(0, 0.25 * (2 * (a2 + b2) - d2 - (t * t) / d2));
        const double along = sqrt(fmax(0, (a2 - h2v) / d2)), height = sqrt(h2v) * (h2 && h2->flip ? -1 : 1);
        V3 x, p1, p2, y, z;
        v_scale(toward, b2 - h2v < d2 ? along : -along, p1); v_scale(side, height, p2); v_add(p1, p2, x); v_unit(x, x);
        v_cross(normal, x, y);
        V3 xs, ys, zs;
        v_scale(x, s[0], xs); v_scale(y, s[1], ys); v_scale(normal, s[2], zs); (void)z;
        m_set(r->world[j], xs, ys, zs, base);
    } else if (limb == 2 && pj && pj->has_c && pj->has_hint) {
        const int effector = child_of(m, j, 3);
        if (effector < 0 || !r->has_target[effector]) return;
        const double* s = world_scale(r, j);
        V3 px, ax, elbow, x, y, z, a3, t1;
        m_place(r->world[parent], px); m_axis(r->world[parent], 0, ax); v_unit(ax, ax);
        v_scale(ax, pj->hlen * world_scale(r, parent)[0], t1); v_add(px, t1, elbow);
        v_sub(r->targets[effector], elbow, x); v_unit(x, x);
        m_axis(r->world[parent], 2, a3); v_cross(a3, x, y); v_unit(y, y);
        v_cross(x, y, z);
        V3 xs, ys, zs;
        v_scale(x, s[0], xs); v_scale(y, s[1], ys); v_scale(z, s[2], zs);
        m_set(r->world[j], xs, ys, zs, elbow);
    } else if (limb == 3 && pj && pj->has_c && pj->has_hint) {
        V3 px, ax, end, t1;
        m_place(r->world[parent], px); m_axis(r->world[parent], 0, ax); v_unit(ax, ax);
        v_scale(ax, pj->hlen * world_scale(r, parent)[0], t1); v_add(px, t1, end);
        r->world[j][12] = end[0]; r->world[j][13] = end[1]; r->world[j][14] = end[2];
    } else if (!limb) {
        V3 place;
        if (refs_average(r, j, j, 1, place)) { r->world[j][12] = place[0]; r->world[j][13] = place[1]; r->world[j][14] = place[2]; }
    }
}

static void pose_plain(Rig* r, const float* values, int constrain)
{
    const Model* m = r->m;
    M4 local;
    for (int j = 0; j < m->nj; j++) {
        const Joint* jt = &m->joints[j];
        const int parent = jt->parent, o = j * 9;
        double* scale = r->scales[j];
        const double* ps = parent >= 0 && r->has_scale[parent] ? r->scales[parent] : NULL;
        if (jt->flags & CLASSICAL_SCALE) {
            r->has_scale[j] = ps ? 1 : 0;
            if (ps) { scale[0] = ps[0]; scale[1] = ps[1]; scale[2] = ps[2]; }
        } else {
            r->has_scale[j] = 1;
            scale[0] = values[o] * (ps ? ps[0] : 1); scale[1] = values[o + 1] * (ps ? ps[1] : 1); scale[2] = values[o + 2] * (ps ? ps[2] : 1);
        }
        joint_matrix(values + o, values + o + 3, values + o + 6, ps, local);
        if (parent >= 0) m_mul(r->world[j], r->world[parent], local);
        else memcpy(r->world[j], local, sizeof local);
        if (constrain && jt->has_c) apply_constraint(r, j, values);
    }
}

static void rig_pose(Rig* r, const float* values)
{
    if (r->ncon) {
        pose_plain(r, values, 0);
        for (int i = 0; i < r->nfol; i++) m_place(r->world[r->followed[i]], r->plain[r->followed[i]]);
    }
    pose_plain(r, values, r->ncon > 0);
}

/* each draw matrix for the pose (sd-models.mjs drawMatrices, as model-rig.js makes them), 12 a matrix */
static void draw_matrices(Rig* r, double* out)
{
    const Model* m = r->m;
    M4 mm, product, right, skeleton;
    for (int d = 0; d < m->ndraw; d++) {
        const Draw* dr = &m->draws[d];
        if (dr->nparts == 1 && dr->parts[0].weight == 1) {
            if (dr->parts[0].inverse) m_mul(mm, r->world[dr->parts[0].joint], r->ib[dr->parts[0].joint]);
            else memcpy(mm, r->world[dr->parts[0].joint], sizeof mm);
        } else {
            memset(mm, 0, sizeof mm);
            for (int k = 0; k < dr->nparts; k++) {
                const Part* p = &dr->parts[k];
                if (p->inverse) m_mul(product, r->world[p->joint], r->ib[p->joint]); else memcpy(product, r->world[p->joint], sizeof product);
                for (int e = 0; e < 16; e++) mm[e] += product[e] * p->weight;
            }
        }
        if (dr->has_node) {
            if (dr->kind == 0) { memcpy(right, r->ib[dr->skeleton], sizeof right); m_invert(right); }
            else {
                if (dr->kind == 1) memcpy(skeleton, r->world[dr->skeleton], sizeof skeleton);
                else m_mul(skeleton, r->world[dr->skeleton], r->ib[dr->skeleton]);
                memcpy(right, skeleton, sizeof right); m_invert(right);
                M4 t; m_mul(t, right, r->world[dr->owner]); memcpy(right, t, sizeof t);
            }
            M4 t; m_mul(t, mm, right); memcpy(mm, t, sizeof t);
        }
        double* o = out + (size_t)d * 12;
        o[0] = mm[0]; o[1] = mm[1]; o[2] = mm[2]; o[3] = mm[4]; o[4] = mm[5]; o[5] = mm[6];
        o[6] = mm[8]; o[7] = mm[9]; o[8] = mm[10]; o[9] = mm[12]; o[10] = mm[13]; o[11] = mm[14];
    }
}

/* ------------------------------------------------------------------ materials as shaders (hsd-material.js createMaterial) */

static const char* tev_color_input(u32 in, int i, char* buf, size_t n)
{
    switch (in) {
    case 15: return "vec3(0.0)"; case 12: return "vec3(1.0)"; case 13: return "vec3(0.5)";
    case 8: snprintf(buf, n, "t%d.rgb", i); return buf;       case 9: snprintf(buf, n, "vec3(t%d.a)", i); return buf;
    case 0x80: snprintf(buf, n, "k%d.rgb", i); return buf;    case 0x81: snprintf(buf, n, "vec3(k%d.r)", i); return buf;
    case 0x82: snprintf(buf, n, "vec3(k%d.g)", i); return buf; case 0x83: snprintf(buf, n, "vec3(k%d.b)", i); return buf;
    case 0x84: snprintf(buf, n, "vec3(k%d.a)", i); return buf; case 0x85: snprintf(buf, n, "r%da.rgb", i); return buf;
    case 0x86: snprintf(buf, n, "vec3(r%da.a)", i); return buf; case 0x87: snprintf(buf, n, "r%db.rgb", i); return buf;
    case 0x88: snprintf(buf, n, "vec3(r%db.a)", i); return buf;
    default: return "vec3(0.0)";
    }
}
static const char* tev_alpha_input(u32 in, int i, char* buf, size_t n)
{
    switch (in) {
    case 7: return "0.0";
    case 4: snprintf(buf, n, "t%d.a", i); return buf;
    case 0x40: snprintf(buf, n, "k%d.r", i); return buf; case 0x41: snprintf(buf, n, "k%d.g", i); return buf;
    case 0x42: snprintf(buf, n, "k%d.b", i); return buf; case 0x43: snprintf(buf, n, "k%d.a", i); return buf;
    case 0x44: snprintf(buf, n, "r%da.a", i); return buf; case 0x45: snprintf(buf, n, "r%db.a", i); return buf;
    default: return "0.0";
    }
}
/* one stage of a layer's own colour stage (tevInputs stage) */
static void tev_stage(const char* in[4], u32 op, u32 bias, u32 scale, u32 clamp, int vec, Str* out)
{
    static const double BIAS[3] = {0, 0.5, -0.5}, SCALE[4] = {1, 2, 4, 0.5};
    const char* one = vec ? "vec3(1.0)" : "1.0";
    char b[32], s[32];
    js_float(bias < 3 ? BIAS[bias] : 0, b, sizeof b);
    js_float(scale < 4 ? SCALE[scale] : 1, s, sizeof s);
    Str v = {0};
    s_fmt(&v, "((%s) %s (%s) * (%s - (%s)) + (%s) * (%s) + %s) * %s", in[3], op == 1 ? "-" : "+", in[0], one, in[2], in[1], in[2], b, s);
    if (clamp) s_fmt(out, "clamp(%s, 0.0, 1.0)", s_get(&v)); else s_add(out, s_get(&v));
    free(v.p);
}

/* one layer mixed into c and a (mixLayer) */
static void mix_layer(const Layer* l, int i, int repeat, Str* out)
{
    Str tc = {0}, ta = {0};
    const int active = l->has_tev && (l->tev.active & (0x40000000u | 0x80000000u));
    char bufs[8][24];
    if (active && (l->tev.active & 0x40000000u)) {
        const char* in[4]; for (int k = 0; k < 4; k++) in[k] = tev_color_input(l->tev.colorIn[k], i, bufs[k], sizeof bufs[k]);
        tev_stage(in, l->tev.colorOp, l->tev.colorBias, l->tev.colorScale, l->tev.colorClamp, 1, &tc);
    } else s_fmt(&tc, "t%d.rgb", i);
    if (active && (l->tev.active & 0x80000000u)) {
        const char* in[4]; for (int k = 0; k < 4; k++) in[k] = tev_alpha_input(l->tev.alphaIn[k], i, bufs[4 + k], sizeof bufs[4 + k]);
        tev_stage(in, l->tev.alphaOp, l->tev.alphaBias, l->tev.alphaScale, l->tev.alphaClamp, 0, &ta);
    } else s_fmt(&ta, "t%d.a", i);
    const char *c = s_get(&tc), *a = s_get(&ta);
    Lines lines = {0};
    Str x = {0};
    switch (l->colorOp) {
    case 1: s_fmt(&x, "c = mix(c, %s, %s);", c, a); break;
    case 2: s_fmt(&x, "c = mix(c, %s, %s);", c, c); break;
    case 3: s_fmt(&x, "c = mix(c, %s, blend%d);", c, i); break;
    case 4: s_fmt(&x, "c = c * %s;", c); break;
    case 5: s_fmt(&x, "c = %s;", c); break;
    case 7: s_fmt(&x, "c = clamp(c + %s, 0.0, 1.0);", c); break;
    case 8: s_fmt(&x, "c = clamp(c - %s, 0.0, 1.0);", c); break;
    default: break;
    }
    if (x.n) l_add(&lines, x.p);
    free(x.p); memset(&x, 0, sizeof x);
    if (!repeat) {
        switch (l->alphaOp) {
        case 1: s_fmt(&x, "a = mix(a, %s, %s);", a, a); break;
        case 2: s_fmt(&x, "a = mix(a, %s, blend%d);", a, i); break;
        case 3: s_fmt(&x, "a = a * %s;", a); break;
        case 4: s_fmt(&x, "a = %s;", a); break;
        case 6: s_fmt(&x, "a = clamp(a + %s, 0.0, 1.0);", a); break;
        case 7: s_fmt(&x, "a = clamp(a - %s, 0.0, 1.0);", a); break;
        default: break;
        }
        if (x.n) l_add(&lines, x.p);
        free(x.p);
    }
    l_join(&lines, "\n  ", out, 0);
    l_free(&lines); free(tc.p); free(ta.p);
}

/* the layers of one lightmap pass, each mixed in (pass) */
static void pass(const Material* mt, const int* used, int nused, u32 bits, u32 done, Str* out)
{
    Lines parts = {0};
    for (int u = 0; u < nused; u++) {
        const Layer* l = &mt->layers[used[u]];
        if (!(l->lightmap & bits)) continue;
        Str one = {0};
        mix_layer(l, used[u], (l->lightmap & done) != 0, &one);
        l_add(&parts, s_get(&one));
        free(one.p);
    }
    l_join(&parts, "\n  ", out, 0);
    l_free(&parts);
}

static void alpha_compare(u32 kind, u32 ref, char* out, size_t n)
{
    char v[32]; js_float(ref / 255.0, v, sizeof v);
    switch (kind) {
    case 0: snprintf(out, n, "false"); break;
    case 1: snprintf(out, n, "alpha < %s", v); break;
    case 2: snprintf(out, n, "abs(alpha - %s) < 0.002", v); break;
    case 3: snprintf(out, n, "alpha <= %s", v); break;
    case 4: snprintf(out, n, "alpha > %s", v); break;
    case 5: snprintf(out, n, "abs(alpha - %s) >= 0.002", v); break;
    case 6: snprintf(out, n, "alpha >= %s", v); break;
    default: snprintf(out, n, "true");
    }
}
static void alpha_test(const Material* mt, Str* out)
{
    char test[256];
    if (mt->has_pe) {
        char a[80], b[80];
        alpha_compare(mt->pe.alphaCompare0, mt->pe.ref0, a, sizeof a);
        alpha_compare(mt->pe.alphaCompare1, mt->pe.ref1, b, sizeof b);
        static const char* const OPS[4] = {"&&", "||", "!=", "=="};
        snprintf(test, sizeof test, "(%s) %s (%s)", a, mt->pe.alphaOp < 4 ? OPS[mt->pe.alphaOp] : "&&", b);
        if (!strcmp(test, "(true) && (true)")) return;
    } else if (mt->xlu && mt->zUpdate) snprintf(test, sizeof test, "alpha > 0.0");
    else return;
    s_fmt(out, "float alpha = floor(gl_FragColor.a * 255.0 + 0.5) / 255.0;\n  if (!(%s)) discard;", test);
}

/* the layers a material draws (an image that could be read), and the coordinate sets they read, in order */
static int used_layers(const Material* mt, int* used, int* sources, int* nsources)
{
    int n = 0; *nsources = 0;
    for (int i = 0; i < mt->nlayers; i++) {
        if (mt->layers[i].texture < 0) continue;
        used[n++] = i;
        if (mt->layers[i].coord != 0) continue;
        int known = 0;
        for (int k = 0; k < *nsources; k++) known |= sources[k] == mt->layers[i].source;
        if (!known) sources[(*nsources)++] = mt->layers[i].source;
    }
    return n;
}

static void vertex_shader(const Material* mt, int vertex_colors, Str* out)
{
    int used[MAX_LAYERS], src[MAX_LAYERS], ns;
    used_layers(mt, used, src, &ns);
    Lines a = {0}, d = {0};
    char t[128];
    for (int k = 0; k < ns; k++) { snprintf(t, sizeof t, "attribute vec2 hsdUv%d;\nvarying vec2 vUv%d;", src[k], src[k]); l_add(&a, t); }
    for (int k = 0; k < ns; k++) { snprintf(t, sizeof t, "vUv%d = hsdUv%d;", src[k], src[k]); l_add(&d, t); }
    s_add(out, "\n"); l_join(&a, "\n", out, 0);
    s_add(out, "\n"); s_add(out, vertex_colors ? "attribute vec4 hsdColor;\nvarying vec4 vColor;" : "");
    s_add(out, "\n\nvarying vec3 vNormal;\nvoid main() {\n  ");
    l_join(&d, "\n  ", out, 0);
    s_add(out, "\n  "); s_add(out, vertex_colors ? "vColor = hsdColor;" : "");
    s_add(out, "\n  \n  vNormal = normalize(normalMatrix * normal);\n  gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);\n}");
    l_free(&a); l_free(&d);
}

/* a colour read through the shiny filter's channels (swap: "bgra"; "": the filter leaves them, or there is none) */
static const char* swapped(const char* value, const char* swap, char* out, size_t n)
{
    if (!swap[0]) return value;
    snprintf(out, n, "(%s).%s", value, swap);
    return out;
}
/* shiny: the filter's brightness is applied too (hsd-material.js) */
static void fragment_shader(const Material* mt, int vertex_colors, int shiny, const char* swap, Str* out)
{
    int used[MAX_LAYERS], src[MAX_LAYERS], ns;
    const int nused = used_layers(mt, used, src, &ns);
    const int dv = mt->diffuseSource & 2, av = mt->alphaSource & 2;
    Lines lines = {0};
    Str x = {0};
    char t[512], v[256], w[256];
    l_add(&lines, "vec3 N = normalize(vNormal) * (gl_FrontFacing ? 1.0 : -1.0);");
    snprintf(t, sizeof t, "vec4 vtx = %s;", vertex_colors ? "vColor" : "vec4(1.0)"); l_add(&lines, t);
    l_add(&lines, "vec3 light = ambient * ambientLight;\n  vec3 shine = vec3(0.0);");
    l_add(&lines, "for (int l = 0; l < 2; l++) {\n    float d = max(dot(N, lightDir[l]), 0.0);\n    light += lightColor[l] * d;\n"
                  "    if (d > 0.0) shine += lightColor[l] * pow(max(dot(N, normalize(lightDir[l] + vec3(0.0, 0.0, 1.0))), 0.0), max(shininess, 1.0));\n  }");
    if (mt->lit) snprintf(v, sizeof v, "vec4(clamp(%s * clamp(light, 0.0, 1.0), 0.0, 1.0), 1.0)", dv ? "vtx.rgb" : "vec3(1.0)");
    else snprintf(v, sizeof v, "%s", dv ? "vtx" : "vec4(1.0)");
    snprintf(t, sizeof t, "vec3 ras = %s.rgb;", swapped(v, swap, w, sizeof w));
    l_add(&lines, t);
    for (int u = 0; u < nused; u++) {
        const int i = used[u];
        const Layer* l = &mt->layers[i];
        if (l->coord == 1) snprintf(t, sizeof t, "vec2 uv%d = vec2(0.5 + 0.5 * N.x, 0.5 - 0.5 * N.y) * xform%d.xy + xform%d.zw;", i, i, i);
        else if (l->coord == 2) snprintf(t, sizeof t, "vec2 uv%d = vec2(xform%d.x * (0.5 + 0.5 * dot(normalize(lightDir[0] + vec3(0.0, 0.0, 1.0)), N)) + xform%d.z, xform%d.w);", i, i, i, i);
        else snprintf(t, sizeof t, "vec2 uv%d = vUv%d * xform%d.xy + xform%d.zw;", i, l->source, i, i);
        l_add(&lines, t);
        snprintf(v, sizeof v, "texture2D(map%d, uv%d)", i, i);
        snprintf(t, sizeof t, "vec4 t%d = %s;", i, swapped(v, swap, w, sizeof w)); l_add(&lines, t);
    }
    if (mt->lit) {
        snprintf(t, sizeof t, "vec3 c = %s;", mt->diffuseSource == 2 ? "vec3(1.0)" : "diffuse"); l_add(&lines, t);
        snprintf(t, sizeof t, "float a = %s;", mt->alphaSource == 2 ? "1.0" : "alpha"); l_add(&lines, t);
    } else {
        snprintf(t, sizeof t, "vec3 c = %s;", mt->diffuseSource == 1 ? "diffuse" : mt->diffuseSource == 2 ? "ras" : "diffuse * ras"); l_add(&lines, t);
        snprintf(t, sizeof t, "float a = %s;", mt->alphaSource == 1 ? "alpha" : mt->alphaSource == 2 ? "vtx.a" : "alpha * vtx.a"); l_add(&lines, t);
    }
    pass(mt, used, nused, 0x10 | 0x40, 0, &x); l_add(&lines, s_get(&x)); free(x.p); memset(&x, 0, sizeof x);
    if (mt->lit) { if (av) l_add(&lines, "a *= vtx.a;"); l_add(&lines, "c = c * ras;"); }
    if (mt->specular) {
        l_add(&lines, "vec3 c0 = c;\n  c = specular;");
        pass(mt, used, nused, 0x20, 0x10 | 0x40, &x); l_add(&lines, s_get(&x)); free(x.p); memset(&x, 0, sizeof x);
        snprintf(t, sizeof t, "c = clamp(c0 + c * %s.rgb, 0.0, 1.0);", swapped("vec4(clamp(shine, 0.0, 1.0), 1.0)", swap, w, sizeof w)); l_add(&lines, t);
    }
    pass(mt, used, nused, 0x80, 0x10 | 0x40 | 0x20, &x); l_add(&lines, s_get(&x)); free(x.p); memset(&x, 0, sizeof x);
    if (shiny) l_add(&lines, "c = clamp(c * shinyScale, 0.0, 1.0);");
    l_add(&lines, "gl_FragColor = vec4(clamp(c, 0.0, 1.0), clamp(a, 0.0, 1.0));");
    alpha_test(mt, &x); l_add(&lines, s_get(&x)); free(x.p); memset(&x, 0, sizeof x);

    s_add(out, "uniform vec3 diffuse;\nuniform vec3 ambient;\nuniform vec3 specular;\nuniform float alpha;\nuniform float shininess;\n"
               "uniform vec3 ambientLight;\nuniform vec3 lightDir[2];\nuniform vec3 lightColor[2];\nuniform vec3 shinyScale;");
    for (int u = 0; u < nused; u++) {
        const int i = used[u];
        s_fmt(out, "\nuniform sampler2D map%d;\nuniform vec4 xform%d;\nuniform float blend%d;", i, i, i);
        if (mt->layers[i].has_tev) s_fmt(out, "\nuniform vec4 k%d;\nuniform vec4 r%da;\nuniform vec4 r%db;", i, i, i);
    }
    s_add(out, "\n");
    for (int k = 0; k < ns; k++) s_fmt(out, "%svarying vec2 vUv%d;", k ? "\n" : "", src[k]);
    s_add(out, "\n"); s_add(out, vertex_colors ? "varying vec4 vColor;" : "");
    s_add(out, "\n\nvarying vec3 vNormal;\nvoid main() {\n  ");
    l_join(&lines, "\n  ", out, 1);
    s_add(out, "\n}");
    l_free(&lines);
}

/* ------------------------------------------------------------------ the model, read and written out */

static void model_free(Model* m)
{
    free(m->dat.rel); free(m->joints);
    for (int i = 0; i < m->ntex; i++) free(m->tex[i].rgba);
    free(m->tex); free(m->keys); free(m->mats);
    for (int i = 0; i < m->ndraw; i++) free(m->draws[i].parts);
    free(m->draws);
    for (int i = 0; i < m->nshape; i++) {
        Shape* s = &m->shapes[i];
        free(s->pos); free(s->nrm); free(s->color); free(s->draw); free(s->index);
        for (int k = 0; k < s->nsrc; k++) free(s->uv[k]);
    }
    free(m->shapes); free(m->clips); free(m->lengths);
    memset(m, 0, sizeof *m);
}

__thread int dexhsd_scene_set, dexhsd_scene_sets;
__thread int dexhsd_map_motion = -1;   /* (dexhsd.h: a map's scene holds many model sets) */

/* hsd-model.js open, readJoints, readShapes and the animations' lengths */
static int model_read(Model* m, const u8* pkx, size_t n, char* why, size_t ws)
{
    memset(m, 0, sizeof *m);
    m->pkx = pkx; m->npkx = n;
    const u32 size = be32_at(pkx, n, 0);
    if (n < 0x40 + 0x20 || 0x40 + (size_t)size > n) { snprintf(why, ws, "its model file is damaged"); return 0; }
    const u8* f = pkx + 0x40;
    const u32 fsize = be32_at(f, size, 0), dsize = be32_at(f, size, 4), nrel = be32_at(f, size, 8), roots = be32_at(f, size, 12), refs = be32_at(f, size, 16);
    const size_t table = 0x20 + (size_t)dsize + (size_t)nrel * 4;
    if (size < 0x20 || fsize > size || table + ((size_t)roots + refs) * 8 > size) { snprintf(why, ws, "its model file is damaged"); return 0; }
    m->dat.d = f + 0x20; m->dat.n = dsize;
    m->dat.rel = malloc(sizeof(u32) * (nrel ? nrel : 1));
    if (!m->dat.rel) { snprintf(why, ws, "out of memory"); return 0; }
    for (u32 i = 0; i < nrel; i++) m->dat.rel[i] = be32_at(f, size, 0x20 + dsize + i * 4);
    qsort(m->dat.rel, nrel, sizeof(u32), cmp_u32);
    m->dat.nrel = nrel;
    const size_t strings = table + ((size_t)roots + refs) * 8;
    int found = 0; u32 scene = 0;
    for (u32 i = 0; i < roots; i++) {
        const size_t name = strings + be32_at(f, size, table + i * 8 + 4);
        if (name < size && !strncmp((const char*)f + name, "scene_data", size - name) && memchr(f + name, 0, size - name)) { scene = be32_at(f, size, table + i * 8); found = 1; }
    }
    if (!found) { snprintf(why, ws, "its model file has no scene"); return 0; }
    u32 sets[256];
    const int nsets = d_list(&m->dat, d_ptr(&m->dat, scene), sets, 256);
    dexhsd_scene_sets = nsets;
    if (dexhsd_scene_set < 0 || dexhsd_scene_set >= nsets) { snprintf(why, ws, "its model file has no model"); return 0; }
    m->set = sets[dexhsd_scene_set];
    m->first_joint = d_ptr(&m->dat, m->set);
    if (!walk_joints(m, m->first_joint, -1, 0)) { snprintf(why, ws, "its model's joints can't be read"); return 0; }
    read_constraints(m);

    DObj* dobjs; const int nd = display_objects(m, &dobjs);
    int nmat = 0;
    for (int i = 0; i < nd; i++) if (dobjs[i].index + 1 > nmat) nmat = dobjs[i].index + 1;
    m->mats = calloc((size_t)(nmat ? nmat : 1), sizeof *m->mats);
    u8* made = calloc((size_t)(nmat ? nmat : 1), 1);
    if (!m->mats || !made) { free(dobjs); free(made); snprintf(why, ws, "out of memory"); return 0; }
    m->nmat = nmat;
    for (int i = 0; i < nd; i++) {
        const DObj* o = &dobjs[i];
        if (!made[o->index]) { read_material(m, o->mat, &m->mats[o->index]); made[o->index] = 1; }
        int guard = 0;
        for (u32 pobj = d_ptr(&m->dat, o->dobj + 0x0c); pobj && guard < 4096; pobj = d_ptr(&m->dat, pobj + 4), guard++)
            if (!read_shape(m, pobj, o->owner, &m->mats[o->index], o->index)) { free(dobjs); free(made); snprintf(why, ws, "out of memory"); return 0; }
    }
    free(dobjs); free(made);
    if (!m->nshape) { snprintf(why, ws, "its model has nothing to draw"); return 0; }

    u32 clips[512];
    m->nclips = d_list(&m->dat, d_ptr(&m->dat, m->set + 4), clips, 512);
    m->clips = malloc(sizeof(u32) * (size_t)(m->nclips ? m->nclips : 1));
    m->lengths = malloc(sizeof(int) * (size_t)(m->nclips ? m->nclips : 1));
    if (!m->clips || !m->lengths) { snprintf(why, ws, "out of memory"); return 0; }
    for (int i = 0; i < m->nclips; i++) { m->clips[i] = clips[i]; m->lengths[i] = (int)ceil(clip_length_walk(&m->dat, clips[i], 0)); }
    m->motion = opening_motion(m);
    return 1;
}

/* where a texture layer sits (placeTexture) */
static void place_texture(const Layer* l, double tu, double tv, double su, double sv, double* out)
{
    const double eps = 2.220446049250313e-16;
    const double s = fabs(su) < eps ? 0 : l->repeat[0] / su, t = fabs(sv) < eps ? 0 : l->repeat[1] / sv;
    out[0] = s; out[1] = t; out[2] = -tu * s; out[3] = -(tv + (l->mirrorT && t ? 1 / t : 0)) * t;
}

typedef struct { int material, color, doubleSided; char *vertex, *fragment; u8 state[9]; } Program;

static void program_state(const Material* mt, int double_sided, u8* st)
{
    static const u8 SOURCE[8] = {0, 1, 8, 9, 4, 5, 6, 7};
    int depthTest = 1, depthWrite = 1, depthFunc = mt->zAlways ? 7 : 3, blend = 0, src = 4, dst = 5, srcA = -1, dstA = -1;
    if (mt->has_pe) {
        const Pe* p = &mt->pe;
        depthTest = (p->flags & 0x10) != 0; depthWrite = (p->flags & 0x20) != 0; depthFunc = p->zCompare < 8 ? (int)p->zCompare : 3;
        if (p->blendType == 1 || p->blendType == 3) {
            blend = p->blendType == 3 ? 2 : 1;
            src = p->srcFactor < 8 ? SOURCE[p->srcFactor] : 4; dst = p->dstFactor < 8 ? (int)p->dstFactor : 5;
            if (p->blendType == 3) src = dst = 1;
            if (dst == 1) { srcA = 0; dstA = 1; }
        }
    } else if (mt->xlu) { blend = 1; depthWrite = mt->zUpdate; }
    const u8 v[9] = { (u8)double_sided, (u8)depthTest, (u8)depthWrite, (u8)depthFunc, (u8)blend, (u8)src, (u8)dst,
                      (u8)(srcA >= 0 ? srcA : src), (u8)(dstA >= 0 ? dstA : dst) };
    memcpy(st, v, 9);
}

static void write_uniform(Out* o, const char* name, int kind, const double* v, int n)
{
    out_str(o, name); out_u8(o, (u32)kind);
    for (int i = 0; i < n; i++) out_f32(o, v[i]);
}

/* Customize's motions: the clip each battle motion slot plays first (hero-look.js slotClips), -1 for none, of the model made last; and the
 * clip to bake in place of the model's opening motion (-1: the opening motion) */
__thread int dexhsd_slot_clip[32], dexhsd_slot_count, dexhsd_force_clip = -1;
__thread uint64_t dexhsd_keep_textures;
static void note_slots(const Model* m)
{
    const u8* p = m->pkx; const size_t n = m->npkx;
    dexhsd_slot_count = 0;
    if (n < 0x40 || be32_at(p, n, 0x10) != 5) return;
    const int count = (int)be32_at(p, n, 8);
    const u32 slots = 0x40 + ((be32_at(p, n, 0) + 31) & ~31u) + ((be32_at(p, n, 4) + 31) & ~31u);
    if (count > 32 || slots + (size_t)count * 0xd0 > n) return;
    for (int s = 0; s < count; s++) {
        const u32 at = slots + (u32)s * 0xd0, k_n = be32_at(p, n, at + 4) < 8 ? be32_at(p, n, at + 4) : 8;
        dexhsd_slot_clip[s] = -1;
        for (u32 k = 0; k < k_n; k++) {
            const u32 type = be32_at(p, n, at + 0x8c + k * 8), index = be32_at(p, n, at + 0x8c + k * 8 + 4);
            if (!type && index < (u32)m->nclips) { dexhsd_slot_clip[s] = (int)index; break; }
        }
    }
    dexhsd_slot_count = count;
}

/* The shiny filter behind the slots (hsd-model.js readHeader): which channel each of red, green, blue and alpha reads (swap,
 * "" as they are) and its brightness (scale). 0: the file has none, or one that changes nothing. */
__thread int dexhsd_shiny, dexhsd_shiny_plain;
static int shiny_filter(const Model* m, char swap[5], double scale[3])
{
    const u8* p = m->pkx; const size_t n = m->npkx;
    swap[0] = 0; scale[0] = scale[1] = scale[2] = 1;
    if (n < 0x40 || be32_at(p, n, 0x10) != 5 || !(be32_at(p, n, 0x14) & 0x80000000u)) return 0;
    const u32 count = be32_at(p, n, 8);
    const size_t slots = 0x40 + (size_t)((be32_at(p, n, 0) + 31) & ~31u) + ((be32_at(p, n, 4) + 31) & ~31u);
    if (count > 32 || slots + (size_t)count * 0xd0 > n) return 0;
    const size_t at = slots + ((count * 0xd0 + 31) & ~31u);
    if (at + 0x14 > n) return 0;
    const u32 word = be32_at(p, n, at + 0x10);
    int plain = 1, same = 1;
    for (int i = 0; i < 4; i++) { const int from = (int)(be32_at(p, n, at + (size_t)i * 4) & 3); swap[i] = "rgba"[from]; same &= from == i; }
    swap[4] = 0;
    if (same) swap[0] = 0;
    for (int i = 0; i < 3; i++) { const u32 v = (word >> (8 * i)) & 0xff; scale[i] = v / 255.0 * 2; plain &= v == 0x7f; }
    return !(plain && same);
}

int dexhsd_joint_count(const unsigned char* pkx, size_t n, int* joints)
{
    Model m;
    char why[96];
    if (!model_read(&m, pkx, n, why, sizeof why)) { model_free(&m); return 0; }
    *joints = m.nj;
    model_free(&m);
    return 1;
}

static __thread const float* given_values; static __thread int given_frames, given_nj;   /* (heroretarget: set around a dexhsd_payload call) */
/* hero-look.js previewTextures: the meshes drawn only with textures in dexhsd_keep_textures, moved to the front */
static void keep_shapes(Model* m)
{
    int kept = 0;
    for (int i = 0; i < m->nshape; i++) {
        const Material* mt = &m->mats[m->shapes[i].material];
        int ok = mt->nlayers > 0;
        for (int l = 0; l < mt->nlayers; l++) {
            const int t = mt->layers[l].texture;
            ok &= t >= 0 && t < 64 && (dexhsd_keep_textures >> t & 1);
        }
        if (!ok) continue;
        const Shape s = m->shapes[kept]; m->shapes[kept] = m->shapes[i]; m->shapes[i] = s;
        kept++;
    }
    m->nshape = kept;
}

extern __thread int dexhsd_map_motion;
unsigned char* dexhsd_payload(const unsigned char* pkx, size_t n, size_t* size, char* why, size_t ws)
{
    Model m;
    int nshape_all = 0;
    Program* progs = NULL; int nprog = 0;
    int* mesh_prog = NULL;
    double* matrices = NULL;
    Clip clip; memset(&clip, 0, sizeof clip);
    Rig rig; memset(&rig, 0, sizeof rig);
    Out o = {0};
    u8* result = NULL;
    if (!model_read(&m, pkx, n, why, ws)) goto done;
    nshape_all = m.nshape;
    if (dexhsd_keep_textures) keep_shapes(&m);
    note_slots(&m);
    if (dexhsd_force_clip >= 0 && dexhsd_force_clip < m.nclips) m.motion = dexhsd_force_clip;
    if (dexhsd_force_clip == DEXHSD_MAP) m.motion = dexhsd_map_motion < m.nclips ? dexhsd_map_motion : -1;   /* (a map: held still unless asked) */

    /* its opening motion */
    int have_clip;
    if (given_values) {   /* (heroretarget: a retargeted clip in place of a baked one) */
        if (given_nj && given_nj != m.nj) { snprintf(why, ws, words("this motion is for a model of %d joints, not %d"), given_nj, m.nj); goto done; }
        const size_t count = (size_t)given_frames * (size_t)m.nj * 9;
        clip.values = malloc(sizeof(float) * count);
        if (clip.values) { memcpy(clip.values, given_values, sizeof(float) * count); clip.frames = given_frames; }
        have_clip = clip.values != NULL;
    } else {
        if (dexhsd_force_clip == DEXHSD_MAP) frame_limit = MAX_FRAMES;   /* (the lab's ball loops after 8 s, whole) */
        have_clip = m.motion >= 0 && bake_clip(&m, m.motion, &clip);
        frame_limit = FRAME_LIMIT;
    }
    const int frames = have_clip ? clip.frames : 1;

    char swap[5] = "";
    double shiny_scale[3] = {1, 1, 1};
    const int shiny = dexhsd_shiny && shiny_filter(&m, swap, shiny_scale);
    dexhsd_shiny_plain = dexhsd_shiny && !shiny;

    /* the materials as programs: one for each kind of mesh a material is drawn on */
    mesh_prog = malloc(sizeof(int) * (size_t)m.nshape);
    if (!mesh_prog) { snprintf(why, ws, "out of memory"); goto done; }
    for (int s = 0; s < m.nshape; s++) {
        const Shape* sh = &m.shapes[s];
        const int color = sh->color != NULL;
        int p = -1;
        for (int k = 0; k < nprog; k++) if (progs[k].material == sh->material && progs[k].color == color && progs[k].doubleSided == sh->doubleSided) { p = k; break; }
        if (p < 0) {
            Program* np = realloc(progs, sizeof *np * (size_t)(nprog + 1));
            if (!np) { snprintf(why, ws, "out of memory"); goto done; }
            progs = np;
            Program* pr = &progs[nprog];
            memset(pr, 0, sizeof *pr);
            pr->material = sh->material; pr->color = color; pr->doubleSided = sh->doubleSided;
            Str vs = {0}, fs = {0};
            vertex_shader(&m.mats[sh->material], color, &vs);
            fragment_shader(&m.mats[sh->material], color, shiny, swap, &fs);
            pr->vertex = vs.p ? vs.p : strdup(""); pr->fragment = fs.p ? fs.p : strdup("");
            program_state(&m.mats[sh->material], sh->doubleSided, pr->state);
            p = nprog++;
        }
        mesh_prog[s] = p;
    }

    /* each frame's draw matrices, and where the first pose's seen meshes are */
    if (!rig_init(&rig, &m)) { snprintf(why, ws, "out of memory"); goto done; }
    matrices = malloc(sizeof(double) * (size_t)frames * (size_t)(m.ndraw ? m.ndraw : 1) * 12);
    float* rest = malloc(sizeof(float) * (size_t)(m.nj ? m.nj : 1) * 9);
    if (!matrices || !rest) { free(rest); snprintf(why, ws, "out of memory"); goto done; }
    for (int j = 0; j < m.nj; j++) for (int k = 0; k < 3; k++) {
        rest[j * 9 + k] = m.joints[j].scale[k]; rest[j * 9 + 3 + k] = m.joints[j].rot[k]; rest[j * 9 + 6 + k] = m.joints[j].tr[k];
    }
    double lo[3] = {INFINITY, INFINITY, INFINITY}, hi[3] = {-INFINITY, -INFINITY, -INFINITY};
    for (int f = 0; f < frames; f++) {
        rig_pose(&rig, have_clip ? clip.values + (size_t)f * m.nj * 9 : rest);
        draw_matrices(&rig, matrices + (size_t)f * m.ndraw * 12);
        if (f) continue;
        for (int pass_ = 0; pass_ < 2; pass_++) {   /* the seen meshes; when none are, every mesh */
            for (int s = 0; s < m.nshape; s++) {
                const Shape* sh = &m.shapes[s];
                const Material* mt = &m.mats[sh->material];
                int seen = mt->alpha > 0.01;
                for (int l = 0; l < mt->nlayers && !seen; l++)
                    seen = mt->layers[l].alphaOp == 4 || mt->layers[l].alphaOp == 6 || (mt->layers[l].alphaOp == 2 && mt->layers[l].blending > 0.01);
                if (!seen && !pass_) continue;
                for (int i = 0; i < sh->n; i++) {
                    const double* e = matrices + (size_t)sh->draw[i] * 12;
                    const double x = sh->pos[i * 3], y = sh->pos[i * 3 + 1], z = sh->pos[i * 3 + 2];
                    const float q[3] = { (float)(e[0] * x + e[3] * y + e[6] * z + e[9]), (float)(e[1] * x + e[4] * y + e[7] * z + e[10]),
                                         (float)(e[2] * x + e[5] * y + e[8] * z + e[11]) };
                    for (int k = 0; k < 3; k++) { lo[k] = fmin(lo[k], q[k]); hi[k] = fmax(hi[k], q[k]); }
                }
            }
            if (isfinite(lo[0])) break;
        }
    }
    free(rest);
    double center[3], radius = 0;
    for (int k = 0; k < 3; k++) { center[k] = (lo[k] + hi[k]) / 2; radius = fmax(radius, hi[k] - lo[k]); }
    radius /= 2;

    /* ---- written out (dexmodel.c reads it) */
    out_u32(&o, 2); out_f32(&o, center[0]); out_f32(&o, center[1]); out_f32(&o, center[2]); out_f32(&o, radius > 0 ? radius : 1);
    out_u32(&o, (u32)m.ntex);
    for (int i = 0; i < m.ntex; i++) {
        const Tex* t = &m.tex[i];
        out_u16(&o, (u32)t->w); out_u16(&o, (u32)t->h); out_u8(&o, t->wrapS); out_u8(&o, t->wrapT); out_u8(&o, t->mipmap ? 1 : 0); out_u8(&o, 0);
        out_align(&o); out_put(&o, t->rgba, (size_t)t->w * t->h * 4);
    }
    out_u32(&o, (u32)nprog);
    for (int p = 0; p < nprog; p++) {
        const Program* pr = &progs[p];
        const Material* mt = &m.mats[pr->material];
        out_str(&o, pr->vertex); out_str(&o, pr->fragment);
        for (int k = 0; k < 9; k++) out_u8(&o, pr->state[k]);
        int used[MAX_LAYERS], src[MAX_LAYERS], ns;
        const int nused = used_layers(mt, used, src, &ns);
        int nu = 6;
        for (int u = 0; u < nused; u++) nu += 3 + (mt->layers[used[u]].has_tev ? 3 : 0);
        out_u32(&o, (u32)nu);
        write_uniform(&o, "diffuse", 1, mt->diffuse, 3); write_uniform(&o, "ambient", 1, mt->ambient, 3);
        write_uniform(&o, "specular", 1, mt->specularColor, 3); write_uniform(&o, "alpha", 0, &mt->alpha, 1);
        write_uniform(&o, "shininess", 0, &mt->shininess, 1); write_uniform(&o, "shinyScale", 1, shiny_scale, 3);
        for (int u = 0; u < nused; u++) {
            const int i = used[u];
            const Layer* l = &mt->layers[i];
            char name[16]; double v[4];
            snprintf(name, sizeof name, "map%d", i); v[0] = l->texture; write_uniform(&o, name, 3, v, 1);
            snprintf(name, sizeof name, "xform%d", i); place_texture(l, l->translate[0], l->translate[1], l->scale[0], l->scale[1], v); write_uniform(&o, name, 2, v, 4);
            snprintf(name, sizeof name, "blend%d", i); write_uniform(&o, name, 0, &l->blending, 1);
            if (l->has_tev) {
                snprintf(name, sizeof name, "k%d", i); write_uniform(&o, name, 2, l->tev.konst, 4);
                snprintf(name, sizeof name, "r%da", i); write_uniform(&o, name, 2, l->tev.tev0, 4);
                snprintf(name, sizeof name, "r%db", i); write_uniform(&o, name, 2, l->tev.tev1, 4);
            }
        }
    }
    out_u32(&o, (u32)m.nshape);
    for (int s = 0; s < m.nshape; s++) {
        const Shape* sh = &m.shapes[s];
        const int wide = sh->n > 0xffff;
        int order[MAX_LAYERS];   /* its coordinate sets by number (the JS's Object.keys order) */
        for (int k = 0; k < sh->nsrc; k++) order[k] = k;
        for (int a = 1; a < sh->nsrc; a++) for (int b = a; b > 0 && sh->src[order[b]] < sh->src[order[b - 1]]; b--) { const int t = order[b]; order[b] = order[b - 1]; order[b - 1] = t; }
        out_u32(&o, (u32)mesh_prog[s]); out_u32(&o, (u32)sh->n); out_u32(&o, (u32)sh->nidx);
        out_u8(&o, (sh->color ? 1u : 0u) | (wide ? 2u : 0u)); out_u8(&o, (u32)sh->nsrc);
        for (int k = 0; k < sh->nsrc; k++) out_u8(&o, (u32)sh->src[order[k]]);
        out_f32s(&o, sh->pos, (size_t)sh->n * 3); out_f32s(&o, sh->nrm, (size_t)sh->n * 3);
        for (int k = 0; k < sh->nsrc; k++) out_f32s(&o, sh->uv[order[k]], (size_t)sh->n * 2);
        if (sh->color) out_f32s(&o, sh->color, (size_t)sh->n * 4);
        out_align(&o); for (int i = 0; i < sh->n; i++) out_u16(&o, sh->draw[i]);
        out_align(&o); for (int i = 0; i < sh->nidx; i++) { if (wide) out_u32(&o, sh->index[i]); else out_u16(&o, sh->index[i]); }
    }
    out_u32(&o, (u32)m.ndraw); out_u32(&o, (u32)frames); out_f32(&o, 30);
    out_align(&o);
    for (size_t i = 0; i < (size_t)frames * m.ndraw * 12; i++) out_f32(&o, matrices[i]);

    /* the clip's texture and alpha tracks, for the programs of each one's material */
    int ntt = 0, nat = 0;
    for (int i = 0; i < clip.ntex; i++) for (int p = 0; p < nprog; p++) if (progs[p].material == clip.tex[i].material) { ntt++; break; }
    for (int i = 0; i < clip.nalpha; i++) for (int p = 0; p < nprog; p++) if (progs[p].material == clip.alpha[i].material) { nat++; break; }
    out_u32(&o, (u32)ntt);
    for (int i = 0; i < clip.ntex; i++) {
        const TexTrack* tt = &clip.tex[i];
        int np = 0;
        for (int p = 0; p < nprog; p++) np += progs[p].material == tt->material;
        if (!np) continue;
        out_u32(&o, (u32)np);
        for (int p = 0; p < nprog; p++) if (progs[p].material == tt->material) out_u32(&o, (u32)p);
        out_u8(&o, (u32)tt->layer);
        out_align(&o);
        const Layer* l = &m.mats[tt->material].layers[tt->layer];
        for (int f = 0; f < frames; f++) {
            double v[4];
            const float* c = tt->values + f * 4;
            place_texture(l, c[0], c[1], c[2], c[3], v);
            for (int k = 0; k < 4; k++) out_f32(&o, v[k]);
        }
    }
    out_u32(&o, (u32)nat);
    for (int i = 0; i < clip.nalpha; i++) {
        const AlphaTrack* at = &clip.alpha[i];
        int np = 0;
        for (int p = 0; p < nprog; p++) np += progs[p].material == at->material;
        if (!np) continue;
        out_u32(&o, (u32)np);
        for (int p = 0; p < nprog; p++) if (progs[p].material == at->material) out_u32(&o, (u32)p);
        out_f32s(&o, at->values, (size_t)frames);
    }
    if (o.bad) { snprintf(why, ws, "out of memory"); free(o.p); goto done; }
    result = o.p; *size = o.n;

done:
    for (int p = 0; p < nprog; p++) { free(progs[p].vertex); free(progs[p].fragment); }
    free(progs); free(mesh_prog); free(matrices);
    if (nshape_all) m.nshape = nshape_all;   /* (the hidden meshes are freed with the rest) */
    clip_free(&clip); rig_free(&rig); model_free(&m);
    return result;
}

/* the images a model's texture animations swap in (a face as it blinks: hsd-model.js readAnimatedImages), each once by
 * its texels, after the model's own */
static void anim_images(const Dat* t, u32 start, DexTexture* out, u32* pix, int* count, int max, int depth)
{
    if (depth > 256) return;
    for (u32 anim = start; anim; anim = d_ptr(t, anim + 4)) {
        for (u32 item = d_ptr(t, anim + 8); item; item = d_ptr(t, item))
            for (u32 tex = d_ptr(t, item + 8); tex; tex = d_ptr(t, tex)) {
                const u32 table = d_ptr(t, tex + 0x0c), n = d_u16(t, tex + 0x14);
                if (!table || d_u32(t, tex + 0x10)) continue;   /* (a palette swap: no image of its own) */
                for (u32 k = 0; k < n && *count < max; k++) {
                    const u32 image = d_ptr(t, table + k * 4), pixels = image ? d_ptr(t, image) : 0;
                    const int w = image ? d_u16(t, image + 4) : 0, h = image ? d_u16(t, image + 6) : 0, format = image ? (int)d_u32(t, image + 8) : 0;
                    if (!pixels || !w || !h) continue;
                    int known = 0;
                    for (int i = 0; i < *count && !known; i++) known = pix[i] == pixels;
                    const size_t size = texture_size(format, w, h);
                    if (known || pixels > t->n || size > t->n - pixels) continue;
                    u8* rgba = format <= 14 ? dexgx_decode(format, w, h, t->d + pixels, size, NULL, 0, 0) : NULL;
                    if (!rgba) continue;
                    pix[*count] = pixels;
                    out[(*count)++] = (DexTexture){ w, h, xxh64(t->d + pixels, size), rgba };
                }
            }
        anim_images(t, d_ptr(t, anim), out, pix, count, max, depth + 1);
    }
}

int dexhsd_textures(const unsigned char* pkx, size_t n, DexTexture* out, int max)
{
    Model m;
    char why[8];
    int count = -1;
    u32* pix = malloc(sizeof(u32) * (size_t)(max > 0 ? max : 1));
    if (!pix) return -1;
    if (model_read(&m, pkx, n, why, sizeof why)) {
        count = m.ntex < max ? m.ntex : max;
        for (int i = 0; i < count; i++) {
            out[i] = (DexTexture){ m.tex[i].w, m.tex[i].h, m.tex[i].hash, m.tex[i].rgba }; pix[i] = m.tex[i].pixels;
            m.tex[i].rgba = NULL;   /* (the caller's now) */
        }
        u32 roots[512];
        const int nr = d_list(&m.dat, d_ptr(&m.dat, m.set + 8), roots, 512);
        for (int r = 0; r < nr; r++) anim_images(&m.dat, roots[r], out, pix, &count, max, 0);
    }
    model_free(&m);
    free(pix);
    return count;
}

/* ------------------------------------------------------------------ Customize: Wes's motions on another hero's model (heroretarget.c) */

int dexhsd_slots_of(const unsigned char* pkx, size_t n, int out[16])
{
    Model m; char why[8];
    for (int s = 0; s < 16; s++) out[s] = -1;
    if (!model_read(&m, pkx, n, why, sizeof why)) { model_free(&m); return -1; }
    const int count0 = dexhsd_slot_count;
    int saved[sizeof dexhsd_slot_clip / sizeof *dexhsd_slot_clip]; memcpy(saved, dexhsd_slot_clip, sizeof saved);
    note_slots(&m);
    const int count = dexhsd_slot_count;
    for (int s = 0; s < count && s < 16; s++) out[s] = dexhsd_slot_clip[s];   /* (the slots Customize plays: up to 15) */
    dexhsd_slot_count = count0; memcpy(dexhsd_slot_clip, saved, sizeof saved);
    model_free(&m);
    return count;
}

/* what heroretarget.c's matching and moving see of a model: its joints, constraints, draws and meshes (pointers into the Model) */
static int hr_view(const Model* m, HrModel* v)
{
    memset(v, 0, sizeof *v);
    v->nj = m->nj; v->ndraw = m->ndraw; v->nshape = m->nshape;
    v->joints = calloc((size_t)(m->nj ? m->nj : 1), sizeof *v->joints);
    v->draws = calloc((size_t)(m->ndraw ? m->ndraw : 1), sizeof *v->draws);
    v->shapes = calloc((size_t)(m->nshape ? m->nshape : 1), sizeof *v->shapes);
    if (!v->joints || !v->draws || !v->shapes) { free(v->joints); free(v->draws); free(v->shapes); memset(v, 0, sizeof *v); return 0; }
    for (int j = 0; j < m->nj; j++) {
        const Joint* s = &m->joints[j];
        HrJoint* h = &v->joints[j];
        h->parent = s->parent; h->classical = (s->flags & CLASSICAL_SCALE) != 0;
        for (int k = 0; k < 3; k++) { h->v[k] = s->scale[k]; h->v[3 + k] = s->rot[k]; h->v[6 + k] = s->tr[k]; }
        h->has_ib = s->has_ib; if (s->has_ib) memcpy(h->ib, s->ib, sizeof h->ib);
        h->limb = s->limb; h->nrefs = s->nrefs;
        for (int k = 0; k < s->nrefs && k < HR_REFS; k++) { h->ref_type[k] = s->refs[k].type; h->ref_joint[k] = s->refs[k].joint; }
        h->has_hint = s->has_hint; h->flip = s->flip; h->hlen = s->hlen; h->hturn = s->hturn;
    }
    for (int d = 0; d < m->ndraw; d++) { v->draws[d].nparts = m->draws[d].nparts; v->draws[d].parts = m->draws[d].parts; }
    for (int s = 0; s < m->nshape; s++) { v->shapes[s].n = m->shapes[s].n; v->shapes[s].pos = m->shapes[s].pos; v->shapes[s].draw = m->shapes[s].draw; }
    return 1;
}
static void hr_view_free(HrModel* v) { free(v->joints); free(v->draws); free(v->shapes); memset(v, 0, sizeof *v); }

float* dexhsd_retargeted_values(const unsigned char* hero, size_t hn, const unsigned char* src, size_t sn, int src_clip, int* frames, char* why, size_t ws)
{
    Model hm, sm; Clip clip;
    HrModel hv, sv;
    float* values = NULL;
    memset(&clip, 0, sizeof clip); memset(&hv, 0, sizeof hv); memset(&sv, 0, sizeof sv);
    if (!model_read(&sm, src, sn, why, ws)) { model_free(&sm); return NULL; }
    if (!model_read(&hm, hero, hn, why, ws)) { model_free(&hm); model_free(&sm); return NULL; }
    if (src_clip < 0 || src_clip >= sm.nclips) { snprintf(why, ws, "this motion isn't in the model"); goto done; }
    if (!bake_clip(&sm, src_clip, &clip)) { snprintf(why, ws, "out of memory"); goto done; }
    if (!hr_view(&sm, &sv) || !hr_view(&hm, &hv)) { snprintf(why, ws, "out of memory"); goto done; }
    values = hr_retarget_clip(&sv, clip.values, clip.frames, &hv, why, ws);
    if (values) *frames = clip.frames;
done:
    clip_free(&clip); hr_view_free(&hv); hr_view_free(&sv); model_free(&hm); model_free(&sm);
    return values;
}

unsigned char* dexhsd_payload_with_values_nj(const unsigned char* hero, size_t hn, const float* values, int frames, int joints, size_t* size, char* why, size_t ws)
{
    given_values = values; given_frames = frames; given_nj = joints;
    unsigned char* result = dexhsd_payload(hero, hn, size, why, ws);
    given_values = NULL; given_frames = 0; given_nj = 0;
    return result;
}
unsigned char* dexhsd_payload_with_values(const unsigned char* hero, size_t hn, const float* values, int frames, size_t* size, char* why, size_t ws)
{
    return dexhsd_payload_with_values_nj(hero, hn, values, frames, 0, size, why, ws);
}

/* ---- herofiles.c (dexhr.h) */
struct DexHr { Model m; HrModel v; unsigned char* pkx; };
DexHr* dexhsd_hr_open(const unsigned char* pkx, size_t n, char* why, size_t ws)
{
    DexHr* h = calloc(1, sizeof *h);
    if (!h || !(h->pkx = malloc(n ? n : 1))) { free(h); snprintf(why, ws, "out of memory"); return NULL; }
    memcpy(h->pkx, pkx, n);
    if (!model_read(&h->m, h->pkx, n, why, ws)) { dexhsd_hr_close(h); return NULL; }
    if (!hr_view(&h->m, &h->v)) { dexhsd_hr_close(h); snprintf(why, ws, "out of memory"); return NULL; }
    return h;
}
void dexhsd_hr_close(DexHr* h)
{
    if (!h) return;
    hr_view_free(&h->v); model_free(&h->m); free(h->pkx); free(h);
}
const HrModel* dexhsd_hr_model(const DexHr* h) { return &h->v; }
int dexhsd_hr_clips(const DexHr* h) { return h->m.nclips; }
float* dexhsd_hr_clip(DexHr* h, int index, int* frames)
{
    Clip clip; memset(&clip, 0, sizeof clip);
    if (index < 0 || index >= h->m.nclips) return NULL;
    frame_limit = MAX_FRAMES;
    const int ok = bake_clip(&h->m, index, &clip);
    frame_limit = FRAME_LIMIT;
    float* values = NULL;
    if (ok) { values = clip.values; clip.values = NULL; *frames = clip.frames; }
    clip_free(&clip);
    return values;
}
